#include "Game/Creature/Creature.h"
#include "Game/Creature/CreatureEyes.h"

#include "Engine/Core/Log.h"
#include "Engine/Navigation/NavMesh.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <mutex>

namespace pred
{
namespace
{
constexpr float kTurnRate = 5.0f;

glm::quat YawRotation(float yaw)
{
    // Forward is -Z at yaw zero and yaw increases turning right
    return glm::angleAxis(-yaw, glm::vec3(0.0f, 1.0f, 0.0f));
}

float WrapAngle(float angle)
{
    while (angle > glm::pi<float>())
    {
        angle -= glm::two_pi<float>();
    }
    while (angle < -glm::pi<float>())
    {
        angle += glm::two_pi<float>();
    }
    return angle;
}

float Horizontal(const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 d = b - a;
    return std::sqrt(d.x * d.x + d.z * d.z);
}

glm::mat4 RootMatrix(const glm::vec3& position, float yaw)
{
    return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(YawRotation(yaw));
}

glm::mat4 Unscaled(const glm::mat4& m)
{
    glm::mat4 out = m;
    for (int c = 0; c < 3; ++c)
    {
        const float length = glm::length(glm::vec3(m[c]));
        if (length > 1e-6f)
        {
            out[c] = m[c] / length;
        }
    }
    return out;
}

// Skins by seed
std::shared_ptr<const CreatureSkin> SkinFor(const CreatureAnatomy& anatomy)
{
    using Made = std::shared_future<std::shared_ptr<const CreatureSkin>>;
    static std::mutex lock;
    static std::map<uint32_t, Made> made;
    static std::vector<uint32_t> order;
    std::promise<std::shared_ptr<const CreatureSkin>> promise;
    Made already;
    {
        const std::lock_guard<std::mutex> guard(lock);
        if (const auto found = made.find(anatomy.seed); found != made.end())
        {
            already = found->second;
        }
    }
    if (already.valid())
    {
        return already.get();
    }
    {
        const std::lock_guard<std::mutex> guard(lock);
        made[anatomy.seed] = promise.get_future().share();
        order.push_back(anatomy.seed);
        while (order.size() > 24)
        {
            made.erase(order.front());
            order.erase(order.begin());
        }
    }
    const auto start = std::chrono::steady_clock::now();
    auto skin = std::make_shared<const CreatureSkin>(CreatureSkin::Build(anatomy));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    PRED_LOG_INFO(AI, "Creature {} skin: {} vertices, {} triangles, {} bones, {:.0f} ms", anatomy.seed,
                  skin->mesh.vertices.size(), skin->mesh.TriangleCount(), skin->bones.size(), ms);
    promise.set_value(skin);
    return skin;
}

// How much a round counts for, by what it hit
float ScaleFor(BoneKind kind)
{
    switch (kind)
    {
    case BoneKind::Head:
    case BoneKind::Jaw:
        return 1.8f;
    case BoneKind::Neck:
        return 1.4f;
    case BoneKind::Chest:
    case BoneKind::Spine:
    case BoneKind::Pelvis:
        return 1.0f;
    case BoneKind::Upper:
        return 0.75f;
    case BoneKind::Lower:
        return 0.6f;
    case BoneKind::End:
    case BoneKind::Tail:
        return 0.45f;
    }
    return 1.0f;
}

} // namespace

CreatureTraits Creature::WithBody(CreatureTraits traits, const CreatureCapabilities& caps)
{
    // The temperament is the seed's
    traits.runSpeed = caps.runSpeed;
    traits.walkSpeed = caps.walkSpeed;
    traits.sight = caps.sight;
    traits.hearing = caps.hearing;
    traits.strikeReach = caps.strikeReach;
    traits.headAhead = std::max(-caps.eye.z, 0.3f);
    traits.mass = caps.mass;
    traits.large = caps.size == SizeClass::Large;
    traits.eyeHeight = caps.eye.y;
    traits.bodyMiddle = caps.bodyCentre.y;
    traits.fitsVents = caps.fitsVents;
    traits.climbs = caps.climbs;
    return traits;
}

Creature::Creature(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const NavMesh* nav,
                   const CreatureTraits& traits, const glm::vec3& spawn, float healthScale)
    : m_scene(scene), m_physics(physics), m_meshes(&meshes), m_nav(nav), m_anatomy(CreatureAnatomy::FromSeed(traits.seed)),
      m_caps(CreatureCapabilities::From(m_anatomy)), m_rest(m_anatomy.Rest()),
      m_brain(WithBody(traits, m_caps)), m_position(spawn)
{
    m_maxHealth = std::max(m_caps.health * std::max(healthScale, 0.01f), 1.0f);
    m_health = m_maxHealth;

    glm::vec3 onMesh;
    if (m_nav != nullptr && m_nav->NearestPoint(spawn, 3.0f, onMesh, static_cast<uint16_t>((m_caps.fitsVents ? NavMesh::kCrawl : 0) | (m_caps.outdoors ? NavMesh::kTall : 0))))
    {
        m_position = onMesh;
    }

    m_anchor = m_position;

    m_bodyHalfExtents = {std::max(m_anatomy.width * 0.38f, 0.12f), std::max(m_anatomy.depth * 0.42f, 0.12f),
                         std::max(m_anatomy.length * 0.42f, 0.2f)};
    m_bodyCentre = {0.0f, m_anatomy.hipHeight + m_anatomy.depth * 0.5f + m_anatomy.hunch * 0.5f, 0.0f};
    Transform body;
    body.position = m_position + YawRotation(m_yaw) * m_bodyCentre;
    body.rotation = YawRotation(m_yaw);
    m_body = m_physics.CreateBox(m_bodyHalfExtents, body, BodyMotion::Kinematic);
    BuildVisual(meshes);
    UpdateVisual(0.0f);
}

Creature::~Creature()
{
    Destroy();
}

void Creature::Destroy()
{
    m_ragdoll.Stop(m_physics);
    for (const Hitbox& hitbox : m_hitboxes)
    {
        m_physics.DestroyBody(hitbox.body);
    }
    m_hitboxes.clear();
    if (m_skinEntity.IsValid())
    {
        m_scene.Destroy(m_skinEntity);
        m_skinEntity = Entity{};
    }
    if (m_glintEntity.IsValid())
    {
        m_scene.Destroy(m_glintEntity);
        m_glintEntity = Entity{};
    }
    if (m_lidEntity.IsValid())
    {
        m_scene.Destroy(m_lidEntity);
        m_lidEntity = Entity{};
    }
    if (m_meshes != nullptr)
    {
        m_meshes->Release(m_skinMesh);
        m_meshes->Release(m_glintMesh);
        m_meshes->Release(m_lidMesh);
        m_lidMesh = MeshHandle{};
        m_skinMesh = MeshHandle{};
        m_glintMesh = MeshHandle{};
    }
    if (m_body.IsValid())
    {
        m_physics.DestroyBody(m_body);
        m_body = BodyHandle{};
    }
}

glm::vec3 Creature::Forward() const
{
    return {std::sin(m_yaw), 0.0f, -std::cos(m_yaw)};
}

glm::vec3 Creature::Eye() const
{
    glm::vec3 eye = m_caps.eye;
    if (m_cling == Cling::Floor)
    {
        eye.y = std::min(eye.y, m_eyeRoof);
    }
    return m_position + Orientation() * eye;
}

RayHit Creature::SolidRay(const glm::vec3& from, const glm::vec3& direction, float reach) const
{
    RayHit hit = m_physics.RayCastStatic(from, direction, reach);
    if (!m_isDoor)
    {
        return hit;
    }
    glm::vec3 start = from;
    float left = hit ? hit.distance : reach;
    float gone = 0.0f;
    for (int pass = 0; pass < 4 && left > 0.0f; ++pass)
    {
        RayHit any = m_physics.RayCast(start, direction, left, m_body);
        if (!any)
        {
            break;
        }
        if (m_isDoor(any.body))
        {
            any.distance += gone;
            any.position = from + direction * any.distance;
            return any;
        }
        const float past = any.distance + 0.05f;
        start += direction * past;
        left -= past;
        gone += past;
    }
    return hit;
}

float Creature::SurfaceYaw() const
{
    // Up a wall it faces up it
    const glm::vec3 forward = m_cling == Cling::Wall ? m_wallHeading : Forward();
    const glm::vec3 local = glm::inverse(m_surface) * forward;
    if (glm::length(glm::vec2(local.x, local.z)) > 1e-3f)
    {
        m_lastSurfaceYaw = std::atan2(local.x, -local.z);
    }
    return m_lastSurfaceYaw;
}

glm::quat Creature::Orientation() const
{
    return m_surface * YawRotation(SurfaceYaw());
}

void Creature::SetShownCling(Cling cling, float wallYaw)
{
    // Onto a wall from the floor it starts up it
    if (cling == Cling::Wall && m_cling != Cling::Wall)
    {
        m_wallHeading = m_cling == Cling::Ceiling ? glm::vec3(0.0f, -1.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    }
    m_cling = cling;
    m_wallNormal = {std::sin(wallYaw), 0.0f, -std::cos(wallYaw)};
    m_surfaceUp = cling == Cling::Wall      ? m_wallNormal
                  : cling == Cling::Ceiling ? glm::vec3(0.0f, -1.0f, 0.0f)
                                            : glm::vec3(0.0f, 1.0f, 0.0f);
}

float Creature::CeilingAbove(const glm::vec3& floor) const
{
    const RayHit roof = m_physics.RayCastStatic(floor + glm::vec3(0.0f, 0.3f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 6.0f);
    return roof ? roof.distance + 0.3f : 0.0f;
}

bool Creature::LevelFloorAt(const glm::vec3& at, const glm::vec3& across) const
{
    if (m_nav == nullptr)
    {
        return false;
    }
    for (const float side : {-0.6f, 0.6f})
    {
        glm::vec3 floor;
        if (m_nav->NearestPoint(at + across * side, 0.4f, floor) && std::abs(floor.y - at.y) > 0.12f)
        {
            return false;
        }
    }
    return true;
}

bool Creature::FindWall()
{
    const glm::vec3 from = m_position + glm::vec3(0.0f, 0.7f, 0.0f);
    float nearest = 1.0e9f;
    bool found = false;
    for (int i = 0; i < 16; ++i)
    {
        const float angle = static_cast<float>(i) * (glm::two_pi<float>() / 16.0f);
        const glm::vec3 direction{std::cos(angle), 0.0f, std::sin(angle)};
        // Out to seven metres
        const RayHit hit = m_physics.RayCastStatic(from, direction, 7.0f);
        if (!hit || std::abs(hit.normal.y) > 0.3f || hit.distance >= nearest || Horizontal(hit.position, glm::vec3(m_noClimb.x, hit.position.y, m_noClimb.z)) < m_noClimb.w)
        {
            continue;
        }
        const glm::vec3 normal = glm::normalize(glm::vec3(hit.normal.x, 0.0f, hit.normal.z));
        glm::vec3 foot = hit.position + normal * 0.45f;
        foot.y = m_position.y;
        glm::vec3 onMesh;
        if (m_nav == nullptr || !m_nav->NearestPoint(foot, 0.8f, onMesh) || Horizontal(onMesh, foot) > 0.7f)
        {
            continue;
        }
        const float top = CeilingAbove(onMesh);
        const float depth = glm::dot(onMesh - hit.position, normal);
        if (top < 2.2f || top > 5.0f || depth < 0.05f || depth > 1.2f)
        {
            continue;
        }
        // Not beside a flight of stairs
        if (!LevelFloorAt(onMesh, glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), normal))))
        {
            continue;
        }
        if (!m_physics.RayCastStatic(onMesh + glm::vec3(0.0f, top - 0.35f, 0.0f), -normal, depth + 0.5f))
        {
            continue; // no wall up by the ceiling
        }
        nearest = hit.distance;
        found = true;
        m_wallFoot = onMesh;
        m_wallNormal = normal;
        m_wallDepth = depth;
        m_wallTop = top;
    }
    return found;
}

bool Creature::DescendNearestWall()
{
    const glm::vec3 up = m_anchor + glm::vec3(0.0f, std::max(m_ceilingHeight - 0.4f, 0.5f), 0.0f);
    RayHit nearest;
    for (int i = 0; i < 16; ++i)
    {
        const float angle = static_cast<float>(i) * (glm::two_pi<float>() / 16.0f);
        const RayHit hit = m_physics.RayCastStatic(up, {std::cos(angle), 0.0f, std::sin(angle)}, 2.2f);
        if (hit && std::abs(hit.normal.y) < 0.3f && (!nearest || hit.distance < nearest.distance))
        {
            nearest = hit;
        }
    }
    glm::vec3 foot;
    if (!nearest || m_nav == nullptr)
    {
        return false;
    }
    const glm::vec3 normal = glm::normalize(glm::vec3(nearest.normal.x, 0.0f, nearest.normal.z));
    glm::vec3 wanted = nearest.position + normal * 0.45f;
    wanted.y = m_anchor.y;
    if (!m_nav->NearestPoint(wanted, 0.7f, foot) ||
        !LevelFloorAt(foot, glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), normal))) ||
        m_physics.RayCastStatic(m_anchor + glm::vec3(0.0f, 0.3f, 0.0f), glm::normalize(foot - m_anchor + glm::vec3(0.0f, 1e-4f, 0.0f)),
                                glm::distance(foot, m_anchor)))
    {
        return false;
    }
    m_cling = Cling::Wall;
    m_wallSince = m_time;
    m_wallNormal = normal;
    m_wallFoot = foot;
    m_wallDepth = std::max(glm::dot(foot - nearest.position, normal), 0.1f);
    m_wallTop = m_ceilingHeight;
    m_wallAlong = 0.0f;
    m_wallBack = false;
    m_climbT = 1.0f;
    m_wallHeading = glm::vec3(0.0f, -1.0f, 0.0f);
    m_route.clear();
    m_routeJumps.clear();
    const glm::vec3 wall = foot - normal * (m_wallDepth - 0.03f);
    TurnCorner(m_position, wall + glm::vec3(0.0f, m_ceilingHeight - 0.1f, 0.0f), wall + glm::vec3(0.0f, WallHighest(), 0.0f), {0.0f, -1.0f, 0.0f}, normal, Cling::Wall);
    return true;
}

void Creature::StartDrop(const glm::vec3& onto)
{
    glm::vec3 landing = m_anchor;
    if (m_nav != nullptr)
    {
        // Onto them, or as near as the floor allows
        glm::vec3 target{onto.x, m_anchor.y, onto.z};
        glm::vec3 back{m_anchor.x - onto.x, 0.0f, m_anchor.z - onto.z};
        if (glm::length(back) > 0.7f)
        {
            target += glm::normalize(back) * 0.7f;
        }
        if (Horizontal(target, m_anchor) > 3.5f)
        {
            target = m_anchor + glm::normalize(glm::vec3(target.x - m_anchor.x, 0.0f, target.z - m_anchor.z)) * 3.5f;
        }
        glm::vec3 floor;
        if (m_nav->NearestPoint(target, 1.5f, floor))
        {
            landing = floor;
        }
    }
    m_corner.active = false;
    m_dropFrom = m_position;
    m_dropTo = landing;
    m_climbT = 0.0f;
    m_dropDuration = std::clamp(std::sqrt(2.0f * std::max(m_dropFrom.y - landing.y, 0.3f) / 9.81f) + 0.1f, 0.3f, 0.9f);
    m_cling = Cling::Dropping;
    m_route.clear();
    m_routeJumps.clear();
    const glm::vec3 across{landing.x - m_dropFrom.x, 0.0f, landing.z - m_dropFrom.z};
    if (glm::length(across) > 0.3f)
    {
        m_yaw = std::atan2(across.x, -across.z);
    }
}

float Creature::WallLowest() const
{
    // Its back end clear of the floor, on a wall
    return std::min(m_caps.bodyHalfExtents.z + m_caps.bodyCentre.z + 0.15f, m_wallTop * 0.5f);
}

float Creature::WallHighest() const
{
    return std::max(m_wallTop - (m_caps.bodyHalfExtents.z - m_caps.bodyCentre.z) - 0.15f, WallLowest());
}

void Creature::TurnCorner(const glm::vec3& from, const glm::vec3& by, const glm::vec3& to, const glm::vec3& upFrom, const glm::vec3& upTo, Cling onto)
{
    m_corner.active = true;
    m_corner.from = from;
    m_corner.by = by;
    m_corner.to = to;
    m_corner.upFrom = upFrom;
    m_corner.upTo = upTo;
    m_corner.onto = onto;
    m_corner.t = 0.0f;
    const float length = (glm::distance(from, by) + glm::distance(by, to) + glm::distance(from, to)) * 0.5f;
    m_corner.seconds = std::clamp(length / 1.9f, 0.35f, 1.1f);
}

void Creature::StepCorner(float dt)
{
    m_corner.t = std::min(m_corner.t + dt / m_corner.seconds, 1.0f);
    const float t = m_corner.t;
    const glm::vec3 before = m_position;
    m_position = m_corner.from * ((1.0f - t) * (1.0f - t)) + m_corner.by * (2.0f * t * (1.0f - t)) + m_corner.to * (t * t);
    m_speed = dt > 0.0f ? glm::distance(before, m_position) / dt : 0.0f;
    // The way it heads turns with it round the corner
    const glm::vec3 along = (m_corner.by - m_corner.from) * (1.0f - t) + (m_corner.to - m_corner.by) * t;
    if (glm::length(along) > 1.0e-3f)
    {
        m_wallHeading = glm::normalize(along);
    }
    const float turned = glm::smoothstep(0.0f, 1.0f, t);
    m_surfaceUp = glm::normalize(m_corner.upFrom * std::cos(turned * glm::half_pi<float>()) + m_corner.upTo * std::sin(turned * glm::half_pi<float>()));
    if (t < 1.0f)
    {
        return;
    }
    m_corner.active = false;
    m_surfaceUp = m_corner.upTo;
    m_cling = m_corner.onto;
    if (m_corner.onto != Cling::Wall)
    {
        const glm::vec3 out = m_corner.to - m_corner.by;
        m_yaw = std::atan2(out.x, -out.z);
        m_yawRate = 0.0f;
        m_routeAge = 1.0e9f;
        m_anchor = m_corner.onto == Cling::Floor ? m_corner.to : glm::vec3(m_corner.to.x, m_anchor.y, m_corner.to.z);
    }
}

void Creature::MoveClinging(const CreatureIntent& intent, float dt)
{
    constexpr float kClimbSpeed = 2.6f;
    if (m_corner.active && m_cling == Cling::Wall)
    {
        StepCorner(dt);
        return;
    }
    switch (m_cling)
    {
    case Cling::Wall:
    {
        m_surfaceUp = m_wallNormal;
        if (intent.drop)
        {
            StartDrop(intent.dropAt);
            return;
        }
        // Across the wall as well as up it
        const glm::vec3 across = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), m_wallNormal));
        const float highest = WallHighest();
        const float lowest = WallLowest();
        // Too long on one wall is stuck on it
        if (m_time - m_wallSince > 12.0f && m_noClimbUntil < m_time)
        {
            m_noClimbUntil = m_time + 10.0f;
        }
        const bool down = !intent.climb || m_wallBack || m_time < m_noClimbUntil;
        float wantAlong = m_wallBack ? 0.0f : m_wallAlong;
        if (intent.move && !m_wallBack)
        {
            wantAlong = std::clamp(glm::dot(intent.destination - m_wallFoot, across), -5.0f, 5.0f);
        }
        const float wantHeight = down ? lowest : highest;
        const glm::vec2 now{m_wallAlong, glm::mix(lowest, highest, m_climbT)};
        if (std::abs(wantAlong - now.x) > 0.05f)
        {
            const float sign = wantAlong > now.x ? 1.0f : -1.0f;
            const float further = now.x + sign * 0.3f;
            const glm::vec3 probe = m_wallFoot + across * further + glm::vec3(0.0f, now.y + 0.3f, 0.0f);
            const RayHit still = m_physics.RayCastStatic(probe, -m_wallNormal, m_wallDepth + 0.4f);
            // Nothing standing across the way along the wall
            const glm::vec3 offWall = m_wallFoot - m_wallNormal * (m_wallDepth - 0.3f) + across * now.x + glm::vec3(0.0f, now.y + 0.3f, 0.0f);
            const RayHit blocked = m_physics.RayCastStatic(offWall, across * sign, 0.3f + m_anatomy.length * 0.5f);
            glm::vec3 floor;
            const glm::vec3 wantedFloor = m_wallFoot + across * further;
            if (!still || glm::dot(still.normal, m_wallNormal) < 0.9f || blocked || m_nav == nullptr ||
                !m_nav->NearestPoint(wantedFloor, 0.6f, floor) || Horizontal(floor, wantedFloor) > 0.3f ||
                std::abs(floor.y - m_wallFoot.y) > 0.12f)
            {
                wantAlong = now.x;
            }
        }
        // Up only while there is wall above to climb
        if (!down)
        {
            const glm::vec3 above = m_wallFoot + across * now.x + glm::vec3(0.0f, now.y + 0.7f, 0.0f);
            const RayHit wall = m_physics.RayCastStatic(above, -m_wallNormal, m_wallDepth + 0.4f);
            if (now.y + 0.7f < highest && (!wall || glm::dot(wall.normal, m_wallNormal) < 0.9f))
            {
                m_wallBack = true;
                m_noClimbUntil = m_time + 10.0f;
            }
        }
        const glm::vec2 goal{wantAlong, wantHeight};
        const glm::vec2 gap = goal - now;
        const float length = glm::length(gap);
        const float stride = kClimbSpeed * (down ? 0.8f : 1.0f) * dt;
        const glm::vec2 next = length > stride ? now + gap / length * stride : goal;
        const glm::vec2 went = next - now;
        if (glm::length(went) > 1e-4f)
        {
            m_wallHeading = glm::normalize(across * went.x + glm::vec3(0.0f, went.y, 0.0f));
        }
        m_wallAlong = next.x;
        m_climbT = std::clamp((next.y - lowest) / std::max(highest - lowest, 0.01f), 0.0f, 1.0f);
        const glm::vec3 wall = m_wallFoot - m_wallNormal * (m_wallDepth - 0.03f);
        m_position = wall + across * m_wallAlong + glm::vec3(0.0f, next.y, 0.0f);
        glm::vec3 below = m_wallFoot + across * m_wallAlong;
        if (m_nav != nullptr)
        {
            m_nav->NearestPoint(below, 0.6f, below);
        }
        m_anchor = below;
        m_speed = glm::length(went) / std::max(dt, 1e-4f);
        if (down && next.y <= lowest + 0.01f)
        {
            // Down: off the wall and out onto its feet
            m_wallBack = false;
            const glm::vec3 base = wall + across * m_wallAlong;
            glm::vec3 out = m_anchor;
            glm::vec3 floor;
            if (m_nav != nullptr && m_nav->NearestPoint(base + m_wallNormal * (m_caps.bodyHalfExtents.z + m_caps.bodyCentre.z + 0.2f), 0.3f, floor) && std::abs(floor.y - m_anchor.y) < 0.15f)
            {
                out = floor;
            }
            TurnCorner(m_position, base, out, m_wallNormal, {0.0f, 1.0f, 0.0f}, Cling::Floor);
            break;
        }
        const bool alongDone = std::abs(next.x - wantAlong) < 0.05f || std::abs(went.x) < 1e-4f;
        if (!down && next.y >= highest - 0.01f && alongDone)
        {
            // Over onto the ceiling, just out from the wall, heading away from it
            const float roof = CeilingAbove(m_anchor);
            if (roof < 2.0f || roof > 5.2f)
            {
                // Nothing to go over onto
                m_wallBack = true;
                m_noClimbUntil = m_time + 10.0f;
                break;
            }
            m_wallBack = false;
            m_ceilingHeight = roof;
            glm::vec3 out = m_anchor;
            glm::vec3 floor;
            if (m_nav != nullptr && m_nav->NearestPoint(m_anchor + m_wallNormal * (m_caps.bodyHalfExtents.z + m_caps.bodyCentre.z), 0.3f, floor) && std::abs(floor.y - m_anchor.y) < 0.15f &&
                std::abs(CeilingAbove(floor) - roof) < 0.1f)
            {
                out = floor;
            }
            const glm::vec3 top = wall + across * m_wallAlong + glm::vec3(0.0f, roof, 0.0f);
            TurnCorner(m_position, top, out + glm::vec3(0.0f, roof, 0.0f), m_wallNormal, {0.0f, -1.0f, 0.0f}, Cling::Ceiling);
        }
        break;
    }

    case Cling::Ceiling:
    {
        m_surfaceUp = glm::vec3(0.0f, -1.0f, 0.0f);
        if (intent.drop)
        {
            StartDrop(intent.dropAt);
            return;
        }
        if (!intent.climb)
        {
            if (!DescendNearestWall())
            {
                StartDrop(m_anchor);
            }
            return;
        }
        // Across the ceiling over the floor it would walk
        glm::vec3 heading{0.0f};
        float wanted = 0.0f;
        if (intent.move && m_nav != nullptr)
        {
            if (m_route.empty() || m_routeAge > 0.6f || Horizontal(m_routeGoal, intent.destination) > 0.8f)
            {
                m_nav->FindPath(m_anchor, intent.destination, m_route, &m_routeReached, &m_routeJumps, 0);
                m_routeAge = 0.0f;
                m_routeGoal = intent.destination;
            }
            while (!m_route.empty() && Horizontal(m_route.front(), m_anchor) < 0.35f)
            {
                m_route.erase(m_route.begin());
                if (!m_routeJumps.empty())
                {
                    m_routeJumps.erase(m_routeJumps.begin());
                }
            }
            const glm::vec3 next = m_route.empty() ? intent.destination : m_route.front();
            const glm::vec3 toward{next.x - m_anchor.x, 0.0f, next.z - m_anchor.z};
            if (glm::length(toward) > 0.05f)
            {
                heading = glm::normalize(toward);
                wanted = std::min(intent.speed, m_caps.walkSpeed * 1.4f);
            }
        }
        m_speed += std::clamp(wanted - m_speed, -8.0f * dt, 8.0f * dt);
        glm::vec3 look = heading;
        if (intent.face)
        {
            const glm::vec3 toFace{intent.facePoint.x - m_anchor.x, 0.0f, intent.facePoint.z - m_anchor.z};
            if (glm::length(toFace) > 0.6f)
            {
                look = toFace;
            }
        }
        if (glm::length(look) > 0.05f)
        {
            look = glm::normalize(look);
            const float target = std::atan2(look.x, -look.z);
            m_yaw = WrapAngle(m_yaw + std::clamp(WrapAngle(target - m_yaw), -3.0f * dt, 3.0f * dt));
        }
        if (m_speed > 0.01f && glm::length(heading) > 0.5f && m_nav != nullptr)
        {
            glm::vec3 moved;
            if (m_nav->MoveAlongSurface(m_anchor, m_anchor + heading * m_speed * dt, moved))
            {
                const float above = CeilingAbove(moved);
                if (above < 2.0f || above > 5.2f)
                {
                    if (!DescendNearestWall())
                    {
                        StartDrop(m_anchor);
                    }
                    return;
                }
                m_anchor = moved;
                m_ceilingHeight = above;
            }
        }
        m_ceilingCheck -= dt;
        if (m_ceilingCheck <= 0.0f)
        {
            m_ceilingCheck = 0.25f;
            const float above = CeilingAbove(m_anchor);
            if (above < 2.0f || above > 5.2f)
            {
                StartDrop(m_anchor);
                return;
            }
            m_ceilingHeight = above;
        }
        m_position = m_anchor + glm::vec3(0.0f, m_ceilingHeight, 0.0f);
        break;
    }

    case Cling::Dropping:
    {
        m_surfaceUp = glm::vec3(0.0f, 1.0f, 0.0f);
        m_climbT = std::min(m_climbT + dt / std::max(m_dropDuration, 0.1f), 1.0f);
        const float t = m_climbT;
        glm::vec3 at = glm::mix(m_dropFrom, m_dropTo, t);
        at.y = m_dropFrom.y + (m_dropTo.y - m_dropFrom.y) * t * t;
        m_position = at;
        m_airborne = t < 1.0f ? std::max(t, 0.01f) : 0.0f;
        m_speed = 0.0f;
        if (t >= 1.0f)
        {
            m_cling = Cling::Floor;
            m_position = m_dropTo;
            m_anchor = m_dropTo;
            m_airborne = 0.0f;
            m_routeAge = 1.0e9f;
        }
        break;
    }

    case Cling::Floor:
        break;
    }
}

std::future<void> Creature::MakeSkinAhead(uint32_t seed)
{
    return std::async(std::launch::async, [seed] { SkinFor(CreatureAnatomy::FromSeed(seed)); });
}

bool Creature::SkinReady(uint32_t seed)
{
    static std::map<uint32_t, std::future<void>> making;
    if (making.size() > 24)
    {
        std::erase_if(making, [&](const auto& one) { return one.first != seed && one.second.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    }
    auto found = making.find(seed);
    if (found == making.end())
    {
        found = making.emplace(seed, MakeSkinAhead(seed)).first;
    }
    return found->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void Creature::BuildVisual(MeshLibrary& meshes)
{
    m_skin = SkinFor(m_anatomy);
    const CreatureSkin& skin = *m_skin;

    const std::string prefix = "creature_" + std::to_string(m_anatomy.seed) + "_" + std::to_string(reinterpret_cast<uintptr_t>(this));
    m_skinMesh = meshes.CreateSkinned(skin.mesh, prefix + "_skin");
    // Its folds and scales sized to it
    const Material flesh = SkinMaterial(m_anatomy, std::clamp((m_anatomy.length + m_anatomy.depth * 2.0f) * 0.24f, 0.2f, 1.4f));
    m_skinEntity = m_scene.CreateMeshEntity(prefix + "_skin", Transform{}, m_skinMesh, flesh);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_skinEntity))
    {
        renderer->castsShadow = true;
        // A sun shadow and not a sky one (MeshRenderer::blocksSky)
        renderer->blocksSky = false;
    }

    MakeEyes(meshes, prefix);

    m_rig.Init(m_anatomy, skin, m_position, m_yaw);

    // What of the skin goes with each bone, as a solid
    for (size_t b = 0; b < skin.bones.size(); ++b)
    {
        std::vector<glm::vec3> solid = HitPieces(skin.mesh, skin.weights, static_cast<int>(b), 1).front();
        for (glm::vec3& at : solid)
        {
            at = glm::vec3(skin.bones[b].restInverse * glm::vec4(at, 1.0f));
        }
        Hitbox hitbox;
        hitbox.bone = static_cast<int>(b);
        hitbox.body = m_physics.CreateHull(solid, Transform{}, BodyMotion::Kinematic, 1000.0f, PhysicsLayer::Hitbox);
        m_solids.push_back(std::move(solid));
        if (hitbox.body.IsValid())
        {
            m_hitboxes.push_back(hitbox);
        }
    }
}

namespace
{
constexpr int kEyeAround = 32;
constexpr int kEyeRings = 12;
constexpr int kLidAcross = 12;
constexpr int kLidDeep = 5;
} // namespace

void Creature::MakeEyes(MeshLibrary& meshes, const std::string& prefix)
{
    const CreatureSkin& skin = *m_skin;
    m_eyes.clear();
    m_eyeShape = MeshData{};
    m_lidShape = MeshData{};
    if (skin.glints.empty())
    {
        return;
    }
    m_eyeRandom = m_anatomy.seed * 2654435761u + 77u;
    const uint32_t lidColour = SkinColour(glm::mix(m_anatomy.skin, m_anatomy.underside, 0.3f) * 0.62f, 0.75f);
    for (size_t e = 0; e < skin.glints.size(); ++e)
    {
        EyeBall eye;
        eye.facing = skin.glintFacing[e];
        eye.size = skin.glintSizes[e];
        eye.middle = skin.glints[e] - eye.facing * (eye.size * 0.93f);
        eye.across = glm::normalize(skin.glintAcross[e] - eye.facing * glm::dot(skin.glintAcross[e], eye.facing));
        eye.gaze = eye.facing;
        m_eyes.push_back(eye);
        const auto grid = [](MeshData& mesh, int rows, int columns, uint32_t colour, bool turned)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            MeshVertex vertex;
            vertex.color = colour;
            mesh.vertices.insert(mesh.vertices.end(), static_cast<size_t>((rows + 1) * (columns + 1)), vertex);
            for (int j = 0; j < rows; ++j)
            {
                for (int i = 0; i < columns; ++i)
                {
                    const uint32_t a = first + static_cast<uint32_t>(j * (columns + 1) + i);
                    const uint32_t b = a + static_cast<uint32_t>(columns + 1);
                    if (turned)
                    {
                        mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                    }
                    else
                    {
                        mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
                    }
                }
            }
        };
        grid(m_eyeShape, kEyeRings, kEyeAround, 0xFF000000u, true);
        grid(m_lidShape, kLidDeep, kLidAcross, lidColour, false);
        grid(m_lidShape, kLidDeep, kLidAcross, lidColour, true);
    }
    // Dark and wet, with only a low light in it
    Material glint = Material::Diffuse(glm::vec3(0.012f) + m_anatomy.eyeGlow * 0.05f, 0.12f);
    glint.emissiveByColour = true;
    glint.emissive = m_anatomy.eyeGlow * 0.4f;
    m_glow = m_anatomy.eyeGlow * 0.4f;
    LookAbout(glm::mat4(1.0f), false, 0.0f);
    m_glintMesh = meshes.CreateDynamic(m_eyeShape, prefix + "_glints");
    m_glintEntity = m_scene.CreateMeshEntity(prefix + "_glints", Transform{}, m_glintMesh, glint);
    Material lid = Material::Diffuse(glm::vec3(1.0f), std::clamp(m_anatomy.roughness, 0.4f, 0.9f));
    lid.weathering = 0.0f;
    m_lidMesh = meshes.CreateDynamic(m_lidShape, prefix + "_lids");
    m_lidEntity = m_scene.CreateMeshEntity(prefix + "_lids", Transform{}, m_lidMesh, lid);
    for (const Entity entity : {m_glintEntity, m_lidEntity})
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->castsShadow = false;
        }
    }
}

void Creature::LookAbout(const glm::mat4& head, bool dead, float dt)
{
    if (m_eyes.empty())
    {
        return;
    }
    const auto random = [this]
    {
        m_eyeRandom = m_eyeRandom * 1664525u + 1013904223u;
        return static_cast<float>(m_eyeRandom >> 8) / static_cast<float>(1u << 24);
    };
    const Behavior doing = Doing();
    const bool asleep = m_brain.Asleep() || (m_action.kind == RigAction::Sleep && m_action.phase >= 1.0f);
    const bool fixed = m_look && (m_windup > 0.0f || doing == Behavior::Stalk || doing == Behavior::Hunt || doing == Behavior::Attack || doing == Behavior::Observe);
    if (!dead)
    {
        if (m_shownTime >= m_glanceAt)
        {
            // A flick of the eyes: small ones on what it watches, wide ones about it when it watches nothing
            const float wide = fixed ? 0.06f : m_look ? 0.2f : 0.8f;
            m_glance = glm::normalize(glm::vec3((random() - 0.5f) * 2.0f * wide, (random() - 0.5f) * wide, -1.0f));
            // Sometimes several quick ones together
            m_glanceAt = m_shownTime + (random() < 0.35f ? 0.09f + 0.12f * random() : m_look ? 0.25f + 1.1f * random() : 0.4f + 1.9f * random());
        }
        if (m_shownTime >= m_blinkAt)
        {
            m_blink = 1.0f;
            // Hardly ever, with somebody in front of it; now and then twice
            m_blinkAt = m_shownTime + (random() < 0.15f ? 0.35f : (fixed ? 6.0f : 2.5f) + 5.0f * random());
        }
        if (m_shownTime >= m_filmAt && !asleep)
        {
            m_film = 1.0f;
            m_filmAt = m_shownTime + 2.0f + 6.0f * random();
        }
        if (m_look && !m_lookedLast)
        {
            m_startle = 1.0f;
        }
        m_lookedLast = m_look;
    }
    m_startle = std::max(m_startle - dt / 0.9f, 0.0f);
    m_film = dead ? 0.0f : std::max(m_film - dt / 0.42f, 0.0f);
    const float film = std::sin(m_film * glm::pi<float>());
    m_blink = std::max(m_blink - dt / 0.26f, 0.0f);
    // Shut quickly and opened slower
    const auto shutAt = [&](float blink) { return dead ? 0.35f : asleep ? 1.0f : blink > 0.65f ? (1.0f - blink) / 0.35f : blink / 0.65f; };
    // Narrowed on what it is about to go for, stretched wide as it sees somebody or runs from them
    const float narrowed = m_windup > 0.0f || doing == Behavior::Attack ? 0.26f : doing == Behavior::Stalk ? 0.2f : doing == Behavior::Observe ? 0.1f : doing == Behavior::Retreat ? -0.14f : 0.0f;
    const float squint = dead || asleep ? 0.0f : glm::mix(narrowed + 0.03f * std::sin(m_shownTime * 0.9f), -0.26f, m_startle);
    // Wide on what it is after, or in fright
    const float seen = m_startle > 0.7f ? 0.03f : m_startle > 0.0f ? 0.27f : -1.0f;
    const float wantedPupil = !dead && seen > 0.0f ? seen : dead ? 0.3f : doing == Behavior::Attack || doing == Behavior::Hunt ? 0.24f : doing == Behavior::Retreat ? 0.28f : doing == Behavior::Stalk ? 0.08f : 0.13f;
    // Never quite still
    const float living = dead || asleep ? 0.0f : 0.012f * std::sin(m_shownTime * 1.7f) + 0.008f * std::sin(m_shownTime * 4.3f + 1.0f);
    m_pupil += (std::max(wantedPupil + living, 0.02f) - m_pupil) * std::min(dt * (m_startle > 0.0f ? 14.0f : 4.0f), 1.0f);
    const bool repaint = std::abs(m_pupil - m_pupilDrawn) > 0.004f || m_film > 0.0f;
    const glm::vec3 target = glm::vec3(glm::inverse(head) * glm::vec4(m_lookAt, 1.0f));
    // The quick jump of an eye, not a swing
    const float follow = 1.0f - std::exp(-48.0f * dt);
    AABB eyeBounds;
    AABB lidBounds;
    size_t at = 0;
    size_t lidAt = 0;
    for (size_t e = 0; e < m_eyes.size(); ++e)
    {
        EyeBall& eye = m_eyes[e];
        // One a touch behind the other
        const float shut = shutAt(std::clamp(m_blink > 0.0f ? m_blink + 0.09f * static_cast<float>(e % 3) : 0.0f, 0.0f, 1.0f));
        const float closed = std::clamp(shut + squint * (1.0f - shut), -0.3f, 1.0f);
        if (!dead)
        {
            // Those past the first two look about on their own while nobody is there
            const float own = !m_look && e >= 2 ? 0.45f : 0.012f;
            const float turn = m_shownTime * (e >= 2 ? 1.1f : 9.0f) + static_cast<float>(e) * 2.4f;
            const glm::vec3 wander(own * std::sin(turn), own * 0.6f * std::sin(turn * 1.37f + 1.0f), 0.0f);
            const glm::quat glance = glm::rotation(glm::vec3(0.0f, 0.0f, -1.0f), glm::normalize(m_glance + wander));
            const glm::vec3 to = target - eye.middle;
            const glm::vec3 wanted = glance * (m_look && glm::length(to) > 1.0e-3f ? glm::normalize(to) : eye.facing);
            eye.gaze = glm::normalize(glm::mix(eye.gaze, TurnedEye(eye.facing, glm::normalize(wanted), 0.62f), follow));
        }
        // Drawn in behind its lids once they are shut
        const float size = eye.size * (1.0f - 0.14f * glm::smoothstep(0.85f, 1.0f, closed));
        const glm::vec3 g = eye.gaze;
        const glm::vec3 right = glm::normalize(glm::cross(std::abs(g.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f), g));
        const glm::vec3 up = glm::cross(g, right);
        for (int j = 0; j <= kEyeRings; ++j)
        {
            // From the middle of its front back round the side
            const float v = static_cast<float>(j) / kEyeRings * 1.75f;
            for (int i = 0; i <= kEyeAround; ++i)
            {
                const float u = static_cast<float>(i) / kEyeAround * glm::two_pi<float>();
                const glm::vec2 disc{std::cos(u) * std::sin(v), std::sin(u) * std::sin(v)};
                MeshVertex& vertex = m_eyeShape.vertices[at++];
                vertex.normal = right * disc.x + up * disc.y + g * std::cos(v);
                vertex.position = eye.middle + vertex.normal * size;
                if (repaint)
                {
                    const auto level = static_cast<uint32_t>((v < 1.5f ? EyeGlowLevel(disc.x * 1.12f, disc.y * 1.12f, m_pupil, m_shownTime * 1.3f, film) : 0.0f) * 255.0f + 0.5f);
                    vertex.color = level | (level << 8) | (level << 16) | (255u << 24);
                }
                eyeBounds.min = glm::min(eyeBounds.min, vertex.position);
                eyeBounds.max = glm::max(eyeBounds.max, vertex.position);
            }
        }
        // Its lids: each a slice of a shell hinged at the corners, drawn over it, and following its gaze a little
        const glm::vec3 above = glm::cross(eye.across, eye.facing).y >= 0.0f ? glm::cross(eye.across, eye.facing) : -glm::cross(eye.across, eye.facing);
        const float lift = std::asin(std::clamp(glm::dot(g, above), -1.0f, 1.0f));
        for (const float side : {1.0f, -1.0f})
        {
            const float open = side > 0.0f ? 0.62f + lift * 0.7f : -0.58f + lift * 0.4f;
            const float edge = glm::mix(open, -0.12f + lift * 0.3f, closed);
            for (int j = 0; j <= kLidDeep; ++j)
            {
                const float back = static_cast<float>(j) / kLidDeep;
                const float a = glm::mix(edge, side * 1.9f, back);
                // Rolled in at its edge
                // and spreading out behind it to the edge of the socket
                const float r = eye.size * (j == 0 ? 1.01f : 1.07f + 0.42f * back * back);
                for (int i = 0; i <= kLidAcross; ++i)
                {
                    const float b = static_cast<float>(i) / kLidAcross * glm::pi<float>();
                    MeshVertex& vertex = m_lidShape.vertices[lidAt++];
                    vertex.normal = eye.across * std::cos(b) + (eye.facing * std::cos(a) + above * std::sin(a)) * std::sin(b);
                    vertex.position = eye.middle + vertex.normal * r;
                    lidBounds.min = glm::min(lidBounds.min, vertex.position);
                    lidBounds.max = glm::max(lidBounds.max, vertex.position);
                }
            }
        }
    }
    if (repaint)
    {
        m_pupilDrawn = m_pupil;
    }
    if (m_meshes != nullptr && m_glintMesh.IsValid())
    {
        m_meshes->UpdateDynamic(m_glintMesh, m_eyeShape.vertices, eyeBounds);
        m_meshes->UpdateDynamic(m_lidMesh, m_lidShape.vertices, lidBounds);
    }
}

bool Creature::Owns(BodyHandle body) const
{
    if (!body.IsValid())
    {
        return false;
    }
    return body == m_body || BoneOf(body) >= 0;
}

int Creature::PartOf(BodyHandle body) const
{
    const auto found = std::find_if(m_hitboxes.begin(), m_hitboxes.end(), [&](const Hitbox& box) { return box.body == body; });
    return !body.IsValid() ? -1 : found != m_hitboxes.end() ? static_cast<int>(found - m_hitboxes.begin()) + 1 : body == m_body ? 0 : -1;
}

BodyHandle Creature::Part(int part) const
{
    return part == 0 ? m_body : part > 0 && part <= static_cast<int>(m_hitboxes.size()) ? m_hitboxes[static_cast<size_t>(part) - 1].body : BodyHandle{};
}

int Creature::BoneOf(BodyHandle body) const
{
    for (const Hitbox& hitbox : m_hitboxes)
    {
        if (hitbox.body == body)
        {
            return hitbox.bone;
        }
    }
    return m_ragdoll.BoneOf(body);
}

float Creature::DamageScale(BodyHandle body) const
{
    const int bone = BoneOf(body);
    if (bone < 0 || !m_skin)
    {
        return 1.0f;
    }
    return ScaleFor(m_skin->bones[static_cast<size_t>(bone)].kind);
}

void Creature::Reach(const glm::vec3& at)
{
    m_reach = Reaching::Coming;
    m_reachFrom = -1.0f;
    m_reachAt = at;
}

float Creature::Reached() const
{
    return m_reach == Reaching::No ? 1.0f : m_reach == Reaching::Coming ? 0.0f : std::clamp((m_time - m_reachFrom) / ReachSeconds(), 0.0f, 1.0f);
}

float Creature::ReachOut() const
{
    // Its neck stretched out and down to it, not folded under
    const float reach = m_anatomy.neckLength + m_anatomy.headLength;
    const float drop = m_anatomy.hipHeight * 0.65f;
    return m_anatomy.length * 0.5f + (Handed() ? 0.5f : std::sqrt(std::max(0.8f * reach * reach - drop * drop, 0.2f * reach * reach)));
}

void Creature::StandToReach(CreatureIntent& intent, float dt)
{
    const glm::vec3 to{m_reachAt.x - m_position.x, 0.0f, m_reachAt.z - m_position.z};
    const float away = glm::length(to);
    m_reachFrom = m_reachFrom < 0.0f ? m_time : m_reachFrom;
    if (m_reach == Reaching::Down ? m_time - m_reachFrom > ReachSeconds() : m_time - m_reachFrom > 5.0f || away > 5.0f)
    {
        m_reach = Reaching::No;
        return;
    }
    const float over = away - ReachOut();
    intent.face = away > 0.05f;
    intent.facePoint = m_reachAt;
    intent.look = true;
    intent.lookAt = m_reachAt;
    intent.move = m_reach == Reaching::Coming && over > 0.8f;
    intent.destination = m_reachAt;
    intent.speed = m_caps.walkSpeed;
    if (intent.move || away < 0.05f)
    {
        return;
    }
    // The last of it a step at a time, up to it or back from it
    m_position = StepOnFloor(to / away * std::clamp(over, -1.1f * dt, 1.1f * dt), m_jumps & (NavMesh::kCrawl | NavMesh::kTall));
    const float off = std::abs(WrapAngle(std::atan2(to.x, -to.z) - m_yaw));
    if (m_reach == Reaching::Coming && std::abs(over) < 0.08f && off < 0.12f)
    {
        m_reach = Reaching::Down;
        m_reachFrom = m_time;
    }
}

void Creature::Bear(float thick, bool has)
{
    m_bears = thick;
    m_has = has;
}

glm::vec3 Creature::Before() const { return m_position + Forward() * ReachOut(); }

float Creature::Mouthful() const { return m_rig.BiteAt() * 0.75f; }

Transform Creature::Held(const glm::vec3& size, const std::optional<glm::vec3>& handle) const
{
    const glm::mat4 frame = m_rig.Root() * (Handed() ? m_rig.Hand() : m_rig.Bite());
    // Across the jaws, and through the fist
    const int across = Handed() ? 2 : 0;
    // Its longest side across, its thinnest between the teeth
    int longest = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
    int thinnest = longest == 0 ? 1 : 0;
    for (int i = 0; i < 3; ++i)
    {
        thinnest = i != longest && size[i] < size[thinnest] ? i : thinnest;
    }
    const int other = 3 - longest - thinnest;
    glm::mat3 turn{0.0f};
    if (handle)
    {
        // Hung from it, the length of it across
        const glm::vec3 up = glm::normalize(Handed() ? -glm::vec3(frame[1]) : glm::mix(glm::vec3(frame[2]), glm::vec3(0.0f, 1.0f, 0.0f), 0.6f));
        glm::vec3 side = glm::vec3(frame[across]);
        side = glm::normalize(side - up * glm::dot(side, up));
        int top = 0;
        for (int i = 1; i < 3; ++i)
        {
            top = std::abs((*handle)[i]) / size[i] > std::abs((*handle)[top]) / size[top] ? i : top;
        }
        int along = top == 0 ? 1 : 0;
        for (int i = 0; i < 3; ++i)
        {
            along = i != top && size[i] > size[along] ? i : along;
        }
        const int third = 3 - top - along;
        turn[top] = (*handle)[top] < 0.0f ? -up : up;
        turn[along] = side;
        turn[third] = glm::cross(turn[top], turn[along]);
        if (glm::determinant(turn) < 0.0f)
        {
            turn[third] = -turn[third];
        }
        Transform at;
        at.rotation = glm::normalize(glm::quat_cast(turn));
        at.position = glm::vec3(frame[3]) - at.rotation * *handle;
        return at;
    }
    turn[longest] = glm::normalize(glm::vec3(frame[across]));
    turn[thinnest] = glm::normalize(glm::vec3(frame[2 - across]));
    turn[other] = glm::normalize(glm::vec3(frame[1]));
    if (glm::determinant(turn) < 0.0f)
    {
        turn[other] = -turn[other];
    }
    Transform at;
    at.position = glm::vec3(frame[3]);
    if (Handed())
    {
        at.position += glm::normalize(glm::vec3(frame[0])) * (size[thinnest] * 0.5f);
    }
    else
    {
        // Out of the front of its mouth, where there is more of it than its mouth holds
        at.position += turn[other] * (glm::dot(turn[other], glm::vec3(frame[1])) > 0.0f ? 1.0f : -1.0f) * std::max(size[other] * 0.5f - m_rig.BiteAt() * 0.4f, 0.0f);
    }
    at.rotation = glm::normalize(glm::quat_cast(turn));
    return at;
}

glm::mat4 Creature::BoneWorld(int bone) const
{
    if (bone < 0 || static_cast<size_t>(bone) >= m_pose.size())
    {
        return RootMatrix(m_position, m_yaw);
    }
    if (m_ragdoll.Active())
    {
        return m_ragdoll.World()[static_cast<size_t>(bone)];
    }
    return m_rig.Root() * m_pose[static_cast<size_t>(bone)];
}

glm::vec3 Creature::OnBody(float pick) const
{
    if (m_hitboxes.empty())
    {
        return m_position + glm::vec3(0.0f, m_anatomy.hipHeight, 0.0f);
    }
    const size_t index = std::min(static_cast<size_t>(pick * static_cast<float>(m_hitboxes.size())), m_hitboxes.size() - 1);
    return glm::vec3(BoneWorld(m_hitboxes[index].bone)[3]);
}

bool Creature::FitsWindows() const
{
    return m_caps.FitsThrough(1.25f, 1.05f);
}

uint16_t Creature::WindowsNow() const
{
    if (!FitsWindows())
    {
        return 0;
    }
    // Only after somebody does it go through the glass
    const Behavior doing = m_brain.Current();
    const bool after = doing == Behavior::Hunt || doing == Behavior::Attack;
    const bool small = m_caps.FitsThrough(0.7f, 0.7f);
    return static_cast<uint16_t>(NavMesh::kWindowWideOpen | (after ? NavMesh::kWindowWide : 0) | (small ? NavMesh::kWindowOpen : 0) | (small && after ? NavMesh::kWindow : 0));
}

void Creature::Plunge(const glm::vec3& bank)
{
    if (m_jumping || m_cling != Cling::Floor || !Alive())
    {
        return;
    }
    m_jumping = true;
    m_plunging = true;
    m_jumpClimbs = false;
    m_jumpWindow = false;
    m_windowAhead = false;
    m_jumpFrom = m_position;
    m_jumpTo = bank;
    m_jumpTime = 0.0f;
    m_jumpDuration = 2.8f;
    m_route.clear();
    m_routeJumps.clear();
}

bool Creature::TakeWindowLeap(glm::vec3& at, glm::vec3& way)
{
    if (!m_jumping || !m_windowAhead || m_jumpTime < m_jumpDuration * 0.24f)
    {
        return false;
    }
    m_windowAhead = false;
    const glm::vec3 along{m_jumpTo.x - m_jumpFrom.x, 0.0f, m_jumpTo.z - m_jumpFrom.z};
    way = glm::length(along) > 1.0e-3f ? glm::normalize(along) : Forward();
    at = (m_jumpFrom + m_jumpTo) * 0.5f + glm::vec3(0.0f, 1.6f, 0.0f);
    return true;
}

void Creature::TakeDamage(float amount, int byPlayer, const glm::vec3& from, float time, BodyHandle hit)
{
    if (!Alive())
    {
        const int bone = BoneOf(hit);
        if (bone >= 0 && m_ragdoll.Active())
        {
            glm::vec3 push = BoneWorld(bone)[3];
            push = glm::length(push - from) > 1e-3f ? glm::normalize(push - from) : Forward();
            m_ragdoll.Body().Push(m_physics, hit, push * 14.0f);
        }
        return;
    }
    const int bone = BoneOf(hit);
    if (bone >= 0)
    {
        amount *= ScaleFor(m_skin->bones[static_cast<size_t>(bone)].kind);
    }
    // Plates stop part of every round
    amount *= 1.0f - m_caps.armour;
    m_health = std::max(m_health - amount, 0.0f);
    m_brain.OnDamaged(amount, byPlayer, from, time, m_maxHealth);

    // A hurt leg slows it, and enough at once knocks it off its stride
    const float share = amount / std::max(m_maxHealth, 1.0f);
    const BoneKind struck = bone >= 0 ? m_skin->bones[static_cast<size_t>(bone)].kind : BoneKind::Chest;
    if (struck == BoneKind::Upper || struck == BoneKind::Lower || struck == BoneKind::End)
    {
        m_lame = std::min(m_lame + share * 1.6f, 0.35f);
    }
    m_burst += share;
    const bool staggers = m_burst > 0.11f && time >= m_nextStagger;
    if (staggers)
    {
        m_burst = 0.0f;
        m_staggerUntil = time + 0.55f;
        const glm::vec3 across{std::cos(m_yaw), 0.0f, std::sin(m_yaw)};
        m_staggerSide = glm::dot(m_position - from, across) >= 0.0f ? 1 : -1;
        m_nextStagger = time + 3.5f;
    }

    const glm::vec3 at = bone >= 0 ? glm::vec3(BoneWorld(bone)[3]) : m_position + glm::vec3(0.0f, m_bodyCentre.y, 0.0f);
    glm::vec3 direction = at - from;
    direction = glm::length(direction) > 1e-3f ? glm::normalize(direction) : Forward();
    m_rig.Flinch(bone, direction, staggers ? 1.0f : std::clamp(amount / std::max(m_maxHealth * 0.05f, 1.0f), 0.08f, 0.6f));
    m_lastHitBone = bone >= 0 ? bone : (m_skin ? m_skin->chest : -1);
    m_lastHitPush = direction * (12.0f + 30.0f * std::clamp(amount / std::max(m_maxHealth * 0.1f, 1.0f), 0.0f, 1.0f));

    if (!Alive())
    {
        // Dead for real
        m_brain.OnDied(time);
        m_speed = 0.0f;
        m_windup = 0.0f;
        m_crouchTarget = 0.0f;
        m_action = Action{};
    }
}

void Creature::SetShownState(const glm::vec3& position, float yaw, float speed, float windup, bool alive,
                             bool down, float crouch)
{
    m_position = position;
    m_yaw = yaw;
    m_speed = speed;
    m_windup = windup;
    m_down = down;
    m_crawling = down && alive && m_ragdoll.Active() && Horizontal(position, m_ragdoll.Centre()) > 0.5f;
    m_crawlTo = position;
    m_crouchTarget = crouch;
    if (!alive && Alive())
    {
        m_health = 0.0f;
    }
    SyncBody(0.0f);
}

void Creature::Receive(const glm::vec3& position, float yaw, float speed, float windup, float healthFraction,
                       bool alive, bool down, float crouch)
{
    m_received = {position, yaw, speed, windup, alive, down, crouch};
    m_receivedAge = 0.0f;
    m_hasReceived = true;
    // Health follows the host's, for anything that shows it
    if (alive)
    {
        m_health = std::max(healthFraction * m_maxHealth, 0.01f);
    }
}

void Creature::FollowReceived(float dt)
{
    if (!m_hasReceived)
    {
        return;
    }
    m_receivedAge += dt;
    const bool guessable = m_cling == Cling::Floor || m_cling == Cling::Ceiling;
    const float lead = m_received.alive && guessable ? std::min(m_receivedAge, 0.1f) : 0.0f;
    const glm::vec3 heading{std::sin(m_received.yaw), 0.0f, -std::cos(m_received.yaw)};
    const glm::vec3 goal = m_received.position + heading * (m_received.speed * lead);

    const float blend = 1.0f - std::exp(-15.0f * dt);
    glm::vec3 position = goal;
    float yaw = m_received.yaw;
    if (m_followedOnce && glm::distance(m_position, goal) < 3.0f)
    {
        position = m_position + (goal - m_position) * blend;
        yaw = m_yaw + std::remainder(m_received.yaw - m_yaw, glm::two_pi<float>()) * blend;
    }
    // On a wall, the way it is going across it is the way it faces
    if (m_cling == Cling::Wall)
    {
        glm::vec3 moved = position - m_position;
        moved -= m_wallNormal * glm::dot(moved, m_wallNormal);
        if (glm::length(moved) > 0.3f * dt)
        {
            const glm::vec3 wanted = glm::normalize(moved);
            const glm::vec3 eased = m_wallHeading + (wanted - m_wallHeading) * (1.0f - std::exp(-8.0f * dt));
            m_wallHeading = glm::length(eased) > 1e-3f ? glm::normalize(eased) : wanted;
        }
    }
    m_followedOnce = true;
    SetShownState(position, yaw, m_received.speed, m_received.windup, m_received.alive, m_received.down,
                  m_received.crouch);
}

void Creature::SetSettled(float settled)
{
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_skinEntity))
    {
        renderer->material.weathering = settled;
    }
}

void Creature::Update(CreatureSenses senses, float time, float dt)
{
    m_time = time;
    if (!Alive())
    {
        return;
    }
    if (m_caps.eye.y > 1.7f)
    {
        const RayHit over = m_physics.RayCastStatic(m_position + glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), m_caps.eye.y);
        m_eyeRoof = over && over.distance > 0.3f ? 1.0f + over.distance - 0.3f : 100.0f;
    }
    senses.time = time;
    senses.position = m_cling == Cling::Floor ? m_position : m_anchor;
    senses.onCeiling = m_cling != Cling::Floor;
    // Its eyes, but never on the far side of a wall
    {
        const glm::vec3 eye = Eye();
        const glm::vec3 chest = m_position + Orientation() * glm::vec3(0.0f, m_caps.eye.y * 0.8f, 0.0f);
        const glm::vec3 reach = eye - chest;
        const float length = glm::length(reach);
        senses.eye = eye;
        if (length > 0.05f)
        {
            // A door as much as a wall
            if (const RayHit wall = SolidRay(chest, reach / length, length))
            {
                senses.eye = chest + reach / length * std::max(wall.distance - 0.1f, 0.0f);
            }
        }
    }
    senses.forward = Forward();
    senses.healthFraction = m_health / m_maxHealth;
    senses.nav = m_nav;
    senses.crawl = m_caps.fitsVents ? NavMesh::kCrawl : 0;
    senses.tall = m_caps.outdoors ? NavMesh::kTall : 0;
    senses.routeReached = m_routeReached;
    senses.ways = m_jumps == 0 ? uint16_t{0} : static_cast<uint16_t>(m_jumps | WindowsNow());
    senses.selfId = m_netId;
    senses.verticalReach = m_caps.verticalReach;
    // Where it lives, if it lives here

    m_brain.Update(senses, dt);
    if (glm::vec3 from; m_brain.TakeStart(from, m_startled))
    {
        Start(from, m_startled);
    }
    // Standing up like a person (CreatureAnatomy::uprightLean)
    if (m_anatomy.uprightLean > 0.0f)
    {
        bool sees = false;
        for (const CreatureBrain::Track& track : m_brain.Tracks())
        {
            sees = sees || (track.visible && time - track.lastSeen < 1.0f);
        }
        const Behavior doing = m_brain.Current();
        const bool calm = doing != Behavior::Attack && doing != Behavior::Retreat && doing != Behavior::Drag && doing != Behavior::Feed;
        if (m_standIdleAt <= 0.0f)
        {
            m_standIdleAt = time + 40.0f + static_cast<float>(m_anatomy.seed % 60u);
        }
        bool idle = false;
        if (time >= m_standIdleAt)
        {
            idle = time < m_standIdleAt + 6.0f;
            if (!idle)
            {
                m_standIdleAt = time + 50.0f + static_cast<float>((m_anatomy.seed + static_cast<uint32_t>(time)) % 70u);
            }
        }
        m_standWanted = calm && (sees || idle);
    }
    const CreatureIntent& intent = m_brain.Intent();
    m_windup = intent.windup;
    m_down = intent.down;
    // Down and still wanting to go somewhere
    m_crawling = m_down && intent.move;
    if (m_crawling)
    {
        m_crawlTo = intent.destination;
    }
    if (m_down && m_ragdoll.Active() && m_nav != nullptr)
    {
        glm::vec3 onMesh;
        if (m_nav->NearestPoint(m_ragdoll.Centre(), 1.5f, onMesh))
        {
            const glm::vec3 from = m_position + glm::vec3(0.0f, 0.3f, 0.0f);
            const glm::vec3 to = onMesh + glm::vec3(0.0f, 0.3f, 0.0f);
            const float apart = glm::distance(from, to);
            if (apart < 0.05f || !m_physics.RayCastStatic(from, (to - from) / apart, apart))
            {
                m_position = onMesh;
                m_limpFrom = onMesh;
            }
        }
    }
    m_crouchTarget = intent.crouch;
    m_look = intent.look || m_reach != Reaching::No;
    m_lookAt = m_reach != Reaching::No ? m_reachAt : intent.lookAt;

    // What the body shows of what it is doing, beyond walking
    if (intent.roar || intent.display)
    {
        m_roarUntil = time + 1.3f;
        // At somebody, one on all fours goes up on its hind legs, where there is the room for it
        m_rears = intent.display && m_anatomy.plan != BodyPlan::Biped && m_anatomy.plan != BodyPlan::Crawler && m_anatomy.legs.size() >= 2 &&
                  m_cling == Cling::Floor && !SolidRay(Eye(), glm::vec3(0.0f, 1.0f, 0.0f), m_anatomy.length * 0.9f);
        m_roarFor = m_rears ? 2.1f : 1.3f;
        m_roarUntil = time + m_roarFor;
    }
    if (intent.bashing && m_bashStarted < 0.0f)
    {
        m_bashStarted = time;
    }
    else if (!intent.bashing)
    {
        m_bashStarted = -1.0f;
    }
    Action action;
    switch (intent.attack)
    {
    case AttackKind::Swipe:
        action.kind = RigAction::Swipe;
        break;
    case AttackKind::Bite:
        action.kind = RigAction::Bite;
        break;
    case AttackKind::Lunge:
        action.kind = RigAction::Lunge;
        break;
    case AttackKind::Grab:
        action.kind = RigAction::Grab;
        break;
    case AttackKind::None:
        break;
    }
    if (action.kind != RigAction::None)
    {
        action.phase = intent.attackPhase;
        action.side = intent.attackSide;
        action.target = intent.attackAt;
    }
    else if (intent.eat >= 0)
    {
        // Tearing at a body
        action.kind = RigAction::Feed;
        action.phase = std::fmod(time * 0.85f, 1.0f);
        action.target = intent.attackAt;
        action.side = intent.eatLifted ? -1 : 1;
    }
    else if (m_reach == Reaching::Down)
    {
        action.kind = RigAction::Take;
        action.phase = Reached();
        action.side = Handed() ? -1 : 1;
        action.target = m_reachAt;
    }
    else if (intent.carry >= 0)
    {
        // A body in its jaws, dragged along in front of it
        action.kind = RigAction::Carry;
        action.phase = 0.5f;
        action.target = m_position + Forward() * (m_anatomy.length * 0.6f) + glm::vec3(0.0f, m_anatomy.hipHeight * 0.4f, 0.0f);
    }
    else if (intent.holding >= 0)
    {
        action.kind = RigAction::Carry;
        action.phase = 0.5f;
        action.target = m_position + Forward() * (m_anatomy.length * 0.6f) + glm::vec3(0.0f, m_anatomy.hipHeight, 0.0f);
    }
    else if (m_bashStarted >= 0.0f)
    {
        action.kind = RigAction::Bash;
        action.phase = std::fmod((time - m_bashStarted) / 0.9f, 1.0f);
        action.target = m_position + Forward();
    }
    else if (time < m_staggerUntil)
    {
        action.kind = RigAction::Stagger;
        action.phase = 1.0f - (m_staggerUntil - time) / 0.55f;
        action.side = m_staggerSide;
        action.target = m_position + Forward();
    }
    else if (time < m_roarUntil)
    {
        action.kind = m_rears ? RigAction::Rear : RigAction::Roar;
        action.phase = 1.0f - (m_roarUntil - time) / m_roarFor;
        action.target = m_position + Forward();
    }
    else if (intent.sleep >= 0.0f)
    {
        // Asleep: shown on every machine
        action.kind = RigAction::Sleep;
        action.phase = std::min(intent.sleep, 1.0f);
        action.target = m_position + Forward();
    }
    else if (const RigAction fidget = Fidget(intent, time); fidget != RigAction::None)
    {
        action.kind = fidget;
        action.phase = std::clamp((time - m_fidgetFrom) / std::max(m_fidgetUntil - m_fidgetFrom, 0.1f), 0.0f, 1.0f);
        action.side = (m_fidgets & 1u) != 0u ? 1 : -1;
        action.target = m_position + Forward();
    }
    m_action = action;

    Move(intent, senses.others, senses.doors, dt);
    if (m_cling == Cling::Floor)
    {
        m_anchor = m_position;
    }
    SyncBody(dt);
}

void Creature::Start(const glm::vec3& from, float strength)
{
    if (!Alive() || m_down || m_skin == nullptr)
    {
        return;
    }
    glm::vec3 away = Eye() - from;
    away.y = 0.0f;
    away = glm::length(away) > 1e-3f ? glm::normalize(away) : -Forward();
    m_rig.Flinch(m_skin->chest, away, 0.4f * strength);
    m_startle = std::max(m_startle, std::min(0.4f + strength, 1.0f));
}

void Creature::Show(RigAction action)
{
    m_shown = true;
    m_fidget = action;
    m_fidgetFrom = m_time;
    m_fidgetUntil = m_time + (action == RigAction::Stagger ? 0.55f : 2.4f);
}

RigAction Creature::Fidget(const CreatureIntent& intent, float time)
{
    if (m_shown)
    {
        m_shown = time < m_fidgetUntil;
        return m_shown ? m_fidget : RigAction::None;
    }
    const Behavior doing = m_brain.Current();
    const bool standing = !intent.move && m_speed < 0.2f && !m_down && m_cling == Cling::Floor && !m_jumping && m_standWanted == false;
    // Got away and lying low, badly hurt
    const bool nursing = Hurt() > 0.15f && (doing == Behavior::Retreat || (doing == Behavior::Roam && !intent.look));
    const bool calm = doing == Behavior::Roam && !intent.look && intent.crouch < 0.3f;
    const bool warning = doing == Behavior::Warn;
    if (!standing || (!calm && !warning && !nursing) || (time < m_fidgetUntil && warning != (m_fidget == RigAction::Paw)))
    {
        m_fidgetUntil = -1.0f;
        return RigAction::None;
    }
    if (time < m_fidgetUntil)
    {
        return m_fidget;
    }
    // Got up from sleeping, it stretches
    const bool woke = calm && m_action.kind == RigAction::Sleep;
    if (!woke && time < m_nextFidget)
    {
        return RigAction::None;
    }
    ++m_fidgets;
    uint32_t h = (m_anatomy.seed + m_fidgets * 7919u) * 2654435761u;
    h ^= h >> 15;
    m_fidget = warning ? RigAction::Paw : nursing && !(calm && h % 3u == 0u) ? RigAction::Tend : woke ? RigAction::Stretch : h % 5u < 2u ? RigAction::Scratch : h % 5u < 4u ? RigAction::Shake : RigAction::Stretch;
    m_fidgetFrom = time;
    m_fidgetUntil = time + (m_fidget == RigAction::Paw ? 2.1f : m_fidget == RigAction::Tend ? 5.5f : m_fidget == RigAction::Shake ? 1.2f : m_fidget == RigAction::Scratch ? 2.4f : 2.9f);
    m_nextFidget = m_fidgetUntil + (warning ? 1.5f : nursing ? 3.0f : 9.0f) + static_cast<float>((h >> 8) % 100u) * (warning ? 0.03f : 0.2f);
    return m_fidget;
}

void Creature::Move(const CreatureIntent& asked, const std::vector<glm::vec3>& others, const std::vector<DoorSense>& doors, float dt)
{
    CreatureIntent intent = asked;
    if (m_climbOverride >= 0)
    {
        intent.climb = m_climbOverride == 1;
        intent.drop = false;
    }
    m_routeAge += dt;
    if (m_jumps == 0)
    {
        // The jumps its body can make, as the navigation mesh names them
        m_jumps = NavMesh::kDrop;
        if (m_caps.jump >= 0.9f)
        {
            m_jumps |= NavMesh::kJumpLow;
        }
        if (m_caps.jump >= 1.75f)
        {
            m_jumps |= NavMesh::kJumpMid;
        }
        if (m_caps.jump >= 2.6f)
        {
            m_jumps |= NavMesh::kJumpHigh;
        }
        // Along crawlspaces, when it is small enough to get into one
        if (m_caps.fitsVents)
        {
            m_jumps |= NavMesh::kCrawl;
        }
        if (m_caps.climbs && m_caps.size != SizeClass::Large)
        {
            m_jumps |= NavMesh::kLadder;
        }
        // Kept out of doorways, when it is too big for one
        if (m_caps.outdoors)
        {
            m_jumps |= NavMesh::kTall;
        }
        // Into a lift's car, when it fits through a door and in the car
        else if (m_caps.size != SizeClass::Large && m_time >= m_noLiftUntil)
        {
            m_jumps |= NavMesh::kLift;
        }
    }
    const uint16_t crawl = m_jumps & (NavMesh::kCrawl | NavMesh::kTall);

    if (m_cling != Cling::Floor)
    {
        MoveClinging(intent, dt);
        m_brain.Route() = m_route;
        return;
    }
    if (intent.climb && intent.move && m_time >= m_ceilingAheadCheck)
    {
        m_ceilingAheadCheck = m_time + 0.5f;
        const float above = CeilingAbove(intent.destination);
        m_ceilingAhead = above >= 2.0f && above <= 5.2f;
    }
    if (intent.climb && intent.move && !m_ceilingAhead && m_climbOverride < 0)
    {
        intent.climb = false;
    }
    if (intent.climb && m_caps.climbs && m_squeeze < 0.3f && !m_down && !m_jumping && m_time >= m_noClimbUntil)
    {
        if (!m_haveWall && m_time >= m_wallSearchAt)
        {
            m_haveWall = FindWall();
            m_wallSearchAt = m_time + 1.5f;
        }
        if (m_haveWall)
        {
            const float front = m_caps.bodyHalfExtents.z - m_caps.bodyCentre.z;
            const glm::vec3 toWall = m_wallFoot - m_wallNormal * m_wallDepth - m_position;
            const bool facing = glm::dot(Forward(), glm::normalize(glm::vec3(toWall.x, 0.0f, toWall.z) + glm::vec3(1.0e-5f))) > 0.8f;
            const float away = Horizontal(m_position, m_wallFoot);
            if (away > 0.4f && away > front + 0.2f)
            {
                intent.move = true;
                intent.destination = m_wallFoot;
                intent.speed = std::max(intent.speed, m_caps.walkSpeed * 1.3f);
                intent.face = false;
            }
            else if (!facing)
            {
                intent.move = false;
                intent.face = true;
                intent.facePoint = m_wallFoot - m_wallNormal * (m_wallDepth + 2.0f);
            }
            else
            {
                m_cling = Cling::Wall;
                m_wallSince = m_time;
                m_climbT = 0.0f;
                m_wallAlong = 0.0f;
                m_wallBack = false;
                m_wallHeading = glm::vec3(0.0f, 1.0f, 0.0f);
                m_anchor = m_wallFoot;
                m_haveWall = false;
                {
                    const glm::vec3 base = m_wallFoot - m_wallNormal * (m_wallDepth - 0.03f);
                    TurnCorner(m_position, base, base + glm::vec3(0.0f, WallLowest(), 0.0f), {0.0f, 1.0f, 0.0f}, m_wallNormal, Cling::Wall);
                }
                m_route.clear();
                m_routeJumps.clear();
                // Facing the wall, to go up it
                m_yaw = std::atan2(-m_wallNormal.x, m_wallNormal.z);
                m_brain.Route() = m_route;
                return;
            }
        }
    }
    else
    {
        m_haveWall = false;
    }

    // In the air
    if (m_jumping)
    {
        m_jumpTime += dt;
        const float t = std::clamp(m_jumpTime / m_jumpDuration, 0.0f, 1.0f);
        const glm::vec3 along{m_jumpTo.x - m_jumpFrom.x, 0.0f, m_jumpTo.z - m_jumpFrom.z};
        if (m_jumpClimbs)
        {
            // Up a ladder
            const bool up = m_jumpTo.y > m_jumpFrom.y;
            constexpr float kStepPart = 0.15f;
            const float vertical = up ? std::clamp(t / (1.0f - kStepPart), 0.0f, 1.0f) : std::clamp((t - kStepPart) / (1.0f - kStepPart), 0.0f, 1.0f);
            const float level = up ? std::clamp((t - (1.0f - kStepPart)) / kStepPart, 0.0f, 1.0f) : std::clamp(t / kStepPart, 0.0f, 1.0f);
            const glm::vec3 low = up ? m_jumpFrom : m_jumpTo;
            const glm::vec3 high = up ? m_jumpTo : m_jumpFrom;
            const float x = up ? glm::mix(low.x, high.x, level) : glm::mix(high.x, low.x, level);
            const float z = up ? glm::mix(low.z, high.z, level) : glm::mix(high.z, low.z, level);
            m_position = {x, up ? glm::mix(low.y, high.y, vertical) : glm::mix(high.y, low.y, vertical), z};
            const glm::vec3 toLadder = up ? -along : along;
            if (glm::length(toLadder) > 0.05f)
            {
                const float target = std::atan2(toLadder.x, -toLadder.z);
                m_yaw = WrapAngle(m_yaw + std::clamp(WrapAngle(target - m_yaw), -8.0f * dt, 8.0f * dt));
            }
            m_airborne = 0.0f;
        }
        else
        {
            const float rise = std::max(m_jumpTo.y - m_jumpFrom.y, 0.0f);
            // Over the sill, or over the ledge
            const float arc = m_jumpWindow ? 1.15f + std::abs(m_jumpTo.y - m_jumpFrom.y) * 0.5f : 0.35f + rise * 0.35f;
            m_position = glm::mix(m_jumpFrom, m_jumpTo, t) + glm::vec3(0.0f, arc * 4.0f * t * (1.0f - t), 0.0f);
            if (m_plunging)
            {
                // Straight in, then struggling out at the edge
                const float way = glm::smoothstep(0.25f, 0.95f, t);
                const float deep = m_caps.eye.y * 0.9f + 0.3f;
                m_position = glm::mix(m_jumpFrom, m_jumpTo, way) - glm::vec3(0.0f, deep * glm::smoothstep(0.0f, 0.12f, t) * (1.0f - glm::smoothstep(0.55f, 1.0f, t)), 0.0f);
            }
            if (glm::length(along) > 0.05f)
            {
                const float target = std::atan2(along.x, -along.z);
                m_yaw = WrapAngle(m_yaw + std::clamp(WrapAngle(target - m_yaw), -8.0f * dt, 8.0f * dt));
            }
            m_airborne = t < 1.0f ? std::max(t, 0.01f) : 0.0f;
        }
        if (t >= 1.0f)
        {
            m_jumping = false;
            m_plunging = false;
            m_position = m_jumpTo;
            m_routeAge = 1.0e9f; // a fresh route from the new floor
        }
        m_brain.Route() = m_route;
        return;
    }
    m_airborne = 0.0f;
    // Riding a lift
    if (m_lift.active)
    {
        m_lift.since += dt;
        m_brain.Route() = m_route;
        return;
    }

    if (m_reach != Reaching::No)
    {
        StandToReach(intent, dt);
    }
    glm::vec3 heading{0.0f};
    float wanted = 0.0f;
    if (intent.move && !m_down && m_nav != nullptr)
    {
        if (m_route.empty() || m_routeAge > 0.6f || Horizontal(m_routeGoal, intent.destination) > 0.8f)
        {
            m_nav->FindPath(m_position, intent.destination, m_route, &m_routeReached, &m_routeJumps, static_cast<uint16_t>(m_jumps | WindowsNow()));
            m_routeAge = 0.0f;
            m_routeGoal = intent.destination;
        }
        // Corners already reached are behind it, including the first
        while (!m_route.empty() && Horizontal(m_route.front(), m_position) < 0.35f && std::abs(m_route.front().y - m_position.y) < 1.2f)
        {
            const bool takeOff = !m_routeJumps.empty() && m_routeJumps.front() != 0 && m_route.size() >= 2;
            if (takeOff && m_routeJumps.front() == 3)
            {
                // A lift: the game calls it, puts it in, sends it
                m_lift = LiftRide{};
                m_lift.active = true;
                m_lift.from = m_position;
                m_lift.to = m_route[1];
                m_route.erase(m_route.begin(), m_route.begin() + 2);
                m_routeJumps.erase(m_routeJumps.begin(), m_routeJumps.begin() + std::min<size_t>(2, m_routeJumps.size()));
                m_brain.Route() = m_route;
                return;
            }
            if (takeOff)
            {
                m_jumping = true;
                m_jumpFrom = m_position;
                m_jumpTo = m_route[1];
                m_jumpTime = 0.0f;
                m_jumpClimbs = m_routeJumps.front() == 2;
                m_jumpWindow = m_routeJumps.front() == 4;
                m_windowAhead = m_jumpWindow;
                const float gap = glm::distance(m_jumpFrom, m_jumpTo);
                // A ladder at a climber's pace, a metre and a half a second
                m_jumpDuration = m_jumpClimbs ? 0.5f + std::abs(m_jumpTo.y - m_jumpFrom.y) / 1.5f
                                              : std::clamp(0.3f + gap * 0.12f + std::max(m_jumpTo.y - m_jumpFrom.y, 0.0f) * 0.08f, 0.35f, 0.9f);
                m_route.erase(m_route.begin(), m_route.begin() + 2);
                m_routeJumps.erase(m_routeJumps.begin(), m_routeJumps.begin() + std::min<size_t>(2, m_routeJumps.size()));
                m_brain.Route() = m_route;
                return;
            }
            m_route.erase(m_route.begin());
            if (!m_routeJumps.empty())
            {
                m_routeJumps.erase(m_routeJumps.begin());
            }
        }
        const glm::vec3 next = m_route.empty() ? intent.destination : m_route.front();
        const glm::vec3 toward{next.x - m_position.x, 0.0f, next.z - m_position.z};
        if (glm::length(toward) > 0.05f)
        {
            heading = glm::normalize(toward);
            wanted = intent.speed;
            // Coming up to a corner it starts round it early, the faster the earlier
            const bool takeOffNext = !m_routeJumps.empty() && m_routeJumps.front() != 0;
            if (m_route.size() >= 2 && !takeOffNext && m_stalled == 0)
            {
                const float ahead = 0.6f + m_speed * 0.35f;
                const float left = glm::length(toward);
                const glm::vec3 after{m_route[1].x - next.x, 0.0f, m_route[1].z - next.z};
                if (left < ahead && glm::length(after) > 0.05f)
                {
                    const float blend = (1.0f - left / ahead) * 0.6f;
                    const glm::vec3 rounded = glm::mix(heading, glm::normalize(after), blend);
                    if (glm::length(rounded) > 0.05f)
                    {
                        heading = glm::normalize(rounded);
                    }
                }
            }
        }
    }
    else
    {
        m_route.clear();
        m_routeJumps.clear();
    }
    m_brain.Route() = m_route;
    // Round open doors
    if (intent.move && m_time >= m_progressCheckAt)
    {
        if (Horizontal(m_position, m_progressFrom) < 0.4f && m_progressCheckAt > 0.0f)
        {
            m_ignoreDoorsUntil = m_time + 3.0f;
            ++m_stalled;
            if (m_stalled == 3 && m_nav != nullptr)
            {
                // Onto the walkable surface, wherever it has got itself
                glm::vec3 onFloor;
                if (m_nav->NearestPoint(m_position, 2.5f, onFloor))
                {
                    m_position = glm::vec3(onFloor.x, m_position.y, onFloor.z);
                }
                m_routeAge = 1.0e9f;
            }
            else if (m_stalled >= 6)
            {
                // Not getting there
                m_stalled = 0;
                m_brain.OnStuck(m_time);
            }
        }
        else
        {
            m_stalled = 0;
        }
        m_progressFrom = m_position;
        m_progressCheckAt = m_time + 1.0f;
    }
    if (glm::length(heading) > 0.5f && m_time >= m_ignoreDoorsUntil)
    {
        heading = AroundDoors(heading, doors);
    }

    m_burst *= std::exp(-dt * 0.9f);
    wanted *= (1.0f - m_lame) * (m_time < m_staggerUntil ? 0.12f : 1.0f);
    // Getting up to speed and stopping take a moment, longer the heavier it is
    const float heft = std::clamp(std::pow(80.0f / std::max(m_caps.mass, 1.0f), 0.3f), 0.5f, 1.15f);
    const float rate = intent.leap || m_speed > m_caps.runSpeed * 1.5f ? 140.0f : heft * (wanted > m_speed ? 9.0f : 13.0f);
    m_speed += std::clamp(wanted - m_speed, -rate * dt, rate * dt);

    // Turning: towards whatever it is looking at, or else the way it is going
    glm::vec3 lookAlong = heading;
    bool faceTarget = false;
    if (intent.face)
    {
        const glm::vec3 toFace{intent.facePoint.x - m_position.x, 0.0f, intent.facePoint.z - m_position.z};
        if (glm::length(toFace) > (m_reach == Reaching::No ? 0.6f : 0.05f))
        {
            lookAlong = toFace;
            faceTarget = true;
        }
    }
    if (glm::length(lookAlong) > 0.05f)
    {
        lookAlong = glm::normalize(lookAlong);
        const float target = std::atan2(lookAlong.x, -lookAlong.z);
        const float turn = WrapAngle(target - m_yaw);
        const bool standing = m_speed < 0.3f;
        // How fast it would like to be turning
        const float bulk = std::clamp(1.35f - 0.3f * m_anatomy.length, 0.55f, 1.2f);
        const float most = (standing ? 2.4f : kTurnRate * 0.8f) * bulk;
        float desired = std::clamp(turn * 3.5f, -most, most);
        if (standing && faceTarget && std::abs(turn) < 0.3f && m_reach == Reaching::No)
        {
            desired = 0.0f;
        }
        const float swing = 9.0f * bulk * dt;
        m_yawRate += std::clamp(desired - m_yawRate, -swing, swing);
    }
    else
    {
        m_yawRate += std::clamp(-m_yawRate, -9.0f * dt, 9.0f * dt);
    }
    m_yaw = WrapAngle(m_yaw + m_yawRate * dt);

    if (m_speed > 0.01f && glm::length(heading) > 0.5f)
    {
        // Slower while it is still turning to face the way it is going
        const float aligned = std::clamp(glm::dot(Forward(), heading), intent.face ? 0.65f : 0.3f, 1.0f);
        // On its belly it goes no faster than a crawl
        float crawling = m_squeeze > 0.5f ? std::min(m_speed, m_caps.walkSpeed * 1.2f) : m_speed;
        // Checked at a doorway it has yet to get down under
        crawling *= 1.0f - 0.75f * std::clamp((m_tooTall - 0.1f) / 0.4f, 0.0f, 1.0f);
        // It goes a little the way it faces as well as the way it wants
        glm::vec3 going = heading;
        if (glm::dot(Forward(), heading) > 0.2f)
        {
            going = glm::normalize(heading * 0.7f + Forward() * 0.3f);
        }
        const glm::vec3 step = going * crawling * aligned * dt;
        m_position = StepOnFloor(step, crawl);
    }

    // Its head up against something: a step back from it
    if (!intent.move && m_reach == Reaching::No && m_action.kind == RigAction::None && glm::length(m_rig.Shoved()) > 0.04f)
    {
        const glm::vec3 back = m_rig.Shoved();
        const float far = glm::length(back);
        m_position = StepOnFloor(back / far * std::min(far * 3.0f, 1.0f) * dt, crawl);
    }

    // Room for each other
    constexpr float kPersonalSpace = 1.8f;
    glm::vec3 push{0.0f};
    for (const glm::vec3& other : others)
    {
        glm::vec3 apart{m_position.x - other.x, 0.0f, m_position.z - other.z};
        const float distance = glm::length(apart);
        if (distance >= kPersonalSpace)
        {
            continue;
        }
        // Exactly on top of each other
        const float angle = static_cast<float>(m_netId) * 2.39996f;
        apart = distance > 1e-3f ? apart / distance : glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
        push += apart * (kPersonalSpace - distance);
    }
    if (glm::length(push) > 1e-4f)
    {
        const glm::vec3 step = push * std::min(6.0f * dt, 1.0f);
        m_position = StepOnFloor(step, crawl);
    }
}

float Creature::DoorRadius() const
{
    return std::clamp(m_anatomy.width * 0.6f, 0.22f, 0.5f);
}

glm::vec3 Creature::AroundDoors(const glm::vec3& heading, const std::vector<DoorSense>& doors) const
{
    // Its route goes through every doorway as if nothing stood in it
    const float radius = DoorRadius();
    const glm::vec2 here{m_position.x, m_position.z};
    const glm::vec2 going{heading.x, heading.z};
    for (const DoorSense& door : doors)
    {
        if (door.shut || door.swinging || std::abs(m_position.y - door.a.y) > 1.5f)
        {
            continue;
        }
        const glm::vec2 hinge{door.a.x, door.a.z};
        const glm::vec2 along = glm::vec2(door.tip.x, door.tip.z) - hinge;
        const float length = glm::length(along);
        if (length < 0.1f)
        {
            continue;
        }
        const glm::vec2 dir = along / length;
        const glm::vec2 normal{-dir.y, dir.x};
        const float t = glm::dot(here - hinge, dir);
        const float side = glm::dot(here - hinge, normal);
        if (t > length + radius * 0.5f || t < -0.5f || std::abs(side) > 2.5f)
        {
            continue;
        }
        const glm::vec2 probe = here + going * 1.5f;
        const float probeSide = glm::dot(probe - hinge, normal);
        const float probeT = glm::dot(probe - hinge, dir);
        float crossT = 1.0e9f;
        if (side * probeSide < 0.0f || std::abs(probeSide) < radius)
        {
            const float denominator = side - probeSide;
            const float f = std::abs(denominator) > 1e-4f ? std::clamp(side / denominator, 0.0f, 1.0f) : 0.0f;
            crossT = t + f * (probeT - t);
        }
        if (crossT < -0.1f || crossT > length + radius)
        {
            continue;
        }
        const float sign = side >= 0.0f ? 1.0f : -1.0f;
        const glm::vec2 detour = hinge + dir * (length + radius + 0.25f) + normal * (sign * (radius + 0.1f));
        const glm::vec2 toward = detour - here;
        if (glm::length(toward) > 0.05f)
        {
            const glm::vec2 bent = glm::normalize(toward);
            return {bent.x, 0.0f, bent.y};
        }
    }
    return heading;
}

glm::vec3 Creature::StepOnFloor(const glm::vec3& step, uint16_t crawl) const
{
    // Along the walkable floor, sliding along walls, never through them
    if (m_nav == nullptr)
    {
        return m_position + step;
    }
    glm::vec3 moved;
    if (m_nav->MoveAlongSurface(m_position, m_position + step, moved, crawl))
    {
        if (m_water)
        {
            float surface = 0.0f;
            const float deepThere = m_water(moved + glm::vec3(0.0f, 0.1f, 0.0f), surface);
            const float deepHere = m_water(m_position + glm::vec3(0.0f, 0.1f, 0.0f), surface);
            const float over = m_caps.eye.y * 0.5f;
            if (deepThere > over)
            {
                if (!m_caps.swims && deepThere > deepHere)
                {
                    return m_position;
                }
                if (m_caps.swims)
                {
                    moved = m_position + (moved - m_position) * 0.55f;
                }
            }
        }
        return KeptOffWalls(moved, crawl);
    }
    glm::vec3 floor;
    if (m_nav->NearestPoint(m_position, 2.5f, floor, crawl))
    {
        const glm::vec3 from = m_position + glm::vec3(0.0f, 0.4f, 0.0f);
        const glm::vec3 to = floor + glm::vec3(0.0f, 0.4f, 0.0f);
        const float apart = glm::distance(from, to);
        if (apart < 0.05f || !m_physics.RayCastStatic(from, (to - from) / apart, apart))
        {
            // Back on, a little at a time
            return m_position + (floor - m_position) * std::min(1.0f, glm::length(step) / std::max(apart, 1e-4f) + 0.1f);
        }
    }
    return m_position;
}

glm::vec3 Creature::KeptOffWalls(const glm::vec3& at, uint16_t crawl) const
{
    // The walkable floor is kept a person's width off the walls
    if (m_squeeze > 0.3f || m_nav == nullptr)
    {
        return at;
    }
    const glm::quat turn = YawRotation(m_yaw);
    const glm::vec3 middle = at + turn * m_bodyCentre;
    glm::vec3 push{0.0f};
    for (int i = 0; i < 8; ++i)
    {
        const float angle = static_cast<float>(i) * (glm::two_pi<float>() / 8.0f);
        const glm::vec3 local{std::sin(angle), 0.0f, std::cos(angle)};
        // Out to the edge of its body that way, a hand past it
        const float reach = 1.0f / std::sqrt(local.x * local.x / std::max(m_bodyHalfExtents.x * m_bodyHalfExtents.x, 1e-4f) +
                                             local.z * local.z / std::max(m_bodyHalfExtents.z * m_bodyHalfExtents.z, 1e-4f)) + 0.05f;
        const glm::vec3 way = turn * local;
        // Only walls along its flanks
        if (std::abs(local.x) < 0.5f)
        {
            continue;
        }
        if (const RayHit wall = m_physics.RayCastStatic(middle, way, reach);
            wall && std::abs(wall.normal.y) < 0.5f && std::abs(glm::dot(wall.normal, turn * glm::vec3(0.0f, 0.0f, -1.0f))) < 0.6f)
        {
            push -= way * (reach - wall.distance);
        }
    }
    const float most = 0.25f;
    if (glm::length(push) > most)
    {
        push *= most / glm::length(push);
    }
    push.y = 0.0f;
    glm::vec3 kept;
    if (glm::length(push) > 1e-3f && m_nav->MoveAlongSurface(at, at + push, kept, crawl))
    {
        return kept;
    }
    return at;
}

void Creature::SyncBody(float dt)
{
    if (!m_body.IsValid())
    {
        return;
    }
    Transform body;
    if (m_ragdoll.Active())
    {
        body.position = m_position + glm::vec3(0.0f, -500.0f, 0.0f);
        m_physics.SetTransform(m_body, body);
        return;
    }
    const glm::quat facing = Orientation();
    body.rotation = facing;
    body.position = m_position + facing * m_bodyCentre;
    if (dt > 0.0f)
    {
        m_physics.MoveKinematic(m_body, body, dt);
    }
    else
    {
        m_physics.SetTransform(m_body, body);
    }
}

void Creature::SetShownAction(const Action& action, float airborne, bool look, const glm::vec3& lookAt)
{
    m_action = action;
    m_airborne = airborne;
    m_look = look;
    m_lookAt = lookAt;
}

void Creature::PlaceHitboxes(const std::vector<glm::mat4>& local, bool away)
{
    const glm::mat4 root = m_rig.Root();
    for (size_t i = 0; i < m_hitboxes.size(); ++i)
    {
        const Hitbox& hitbox = m_hitboxes[i];
        Transform transform;
        if (away || static_cast<size_t>(hitbox.bone) >= local.size())
        {
            transform.position = m_position + glm::vec3(static_cast<float>(i), -500.0f, 0.0f);
        }
        else
        {
            const glm::mat4 world = Unscaled(root * local[static_cast<size_t>(hitbox.bone)]);
            transform.position = glm::vec3(world[3]);
            transform.rotation = glm::quat_cast(glm::mat3(world));
        }
        m_physics.SetTransform(hitbox.body, transform);
    }
}

void Creature::GoLimp()
{
    m_limpFrom = m_position;
    if (!m_skin)
    {
        return;
    }
    const size_t count = m_skin->bones.size();
    CreatureRagdoll::Fall fall;
    fall.world.resize(count);
    for (size_t b = 0; b < count; ++b)
    {
        fall.world[b] = m_rig.Root() * (b < m_pose.size() ? m_pose[b] : m_skin->bones[b].rest);
    }
    // Falling the way it was going, and the way the last round pushed it
    fall.before = m_worldBefore;
    fall.seconds = m_worldSeconds;
    fall.velocity = m_velocity;
    fall.pushedBone = m_lastHitBone;
    fall.push = m_lastHitPush;
    m_ragdoll.Start(m_physics, *m_skin, m_solids, fall);
    m_worldNow.clear();
    m_worldBefore.clear();
    m_fallen.clear();
    m_getUp = 0.0f;
    PlaceHitboxes(m_pose, true);
    SyncBody(0.0f);
}

void Creature::GetUp()
{
    // Out of the heap
    m_ragdoll.Update(m_physics, 0.0f);
    m_fallen = m_ragdoll.World();
    const glm::vec3 centre = m_skin ? glm::vec3(m_fallen[static_cast<size_t>(m_skin->pelvis)][3]) : m_position;
    if (!m_hasReceived)
    {
        glm::vec3 onMesh;
        if (m_nav != nullptr && m_nav->NearestPoint(centre, 1.5f, onMesh))
        {
            const glm::vec3 from = m_limpFrom + glm::vec3(0.0f, 0.3f, 0.0f);
            const glm::vec3 to = onMesh + glm::vec3(0.0f, 0.3f, 0.0f);
            const float apart = glm::distance(from, to);
            const bool blocked = apart > 0.05f && static_cast<bool>(m_physics.RayCastStatic(from, (to - from) / apart, apart));
            m_position = blocked || apart > 4.0f ? m_limpFrom : onMesh;
        }
        // Facing the way its spine lies
        if (m_skin)
        {
            const glm::vec3 along = glm::vec3(m_fallen[static_cast<size_t>(m_skin->pelvis)][1]);
            if (glm::length(glm::vec2(along.x, along.z)) > 0.1f)
            {
                m_yaw = std::atan2(along.x, -along.z);
            }
        }
    }
    m_ragdoll.Stop(m_physics);
    m_getUp = 1.0f;
    m_rig.Init(m_anatomy, *m_skin, m_position, m_yaw);
    SyncBody(0.0f);
}

void Creature::Speak(float loud, const glm::vec3& to)
{
    m_speakTo = std::clamp(loud, 0.0f, 1.0f);
    m_spokenFor = 0.8f;
    m_spokenTo = to;
}

void Creature::Duck(float dt)
{
    const bool can = m_cling == Cling::Floor && m_airborne <= 0.0f && m_floatLift < 0.2f && !m_caps.outdoors && !m_brain.Asleep();
    if (!can || dt <= 0.0f)
    {
        m_overhead.clear();
        m_tooTall = 0.0f;
        m_duck = std::max(m_duck - 2.0f * dt, 0.0f);
        return;
    }
    const std::array<glm::vec3, 3>& tops = m_rig.Tops();
    const glm::vec3 flat{m_velocity.x, 0.0f, m_velocity.z};
    const float speed = glm::length(flat);
    const glm::vec3 going = speed > 0.3f ? flat / speed : Forward();
    // What it is coming to in the next half second
    const float ahead = std::clamp(0.4f + speed * 0.55f, 0.55f, 3.0f);
    m_duckCheck -= dt;
    if (m_duckCheck <= 0.0f)
    {
        m_duckCheck = 0.05f;
        m_overhead.clear();
        const float tallest = m_anatomy.length + m_anatomy.hipHeight + m_anatomy.neckLength + m_anatomy.headDepth + m_anatomy.depth;
        constexpr float kFrom = 1.0f;
        if (tallest > 1.8f)
        {
            // Not through a wall to the far side of it
            const glm::vec3 waist = m_position + glm::vec3(0.0f, kFrom, 0.0f);
            const float front = std::max(glm::dot(tops[2] - m_position, going), 0.2f);
            const RayHit wall = m_physics.RayCastStatic(waist, going, front + ahead);
            const float most = wall ? wall.distance - 0.05f : front + ahead;
            const float back = -m_anatomy.length * 0.8f;
            for (float along = back; along < most; along += 0.14f)
            {
                const glm::vec3 from = waist + going * along;
                const RayHit over = m_physics.RayCastStatic(from, glm::vec3(0.0f, 1.0f, 0.0f), tallest);
                if (over && over.distance > 0.3f)
                {
                    m_overhead.push_back({from, over.position.y});
                }
            }
            // And round the next corner of its way, as far off as it is to walk
            glm::vec3 last = m_position;
            float walked = 0.0f;
            for (size_t k = 0; k < m_route.size() && walked < front + ahead; ++k)
            {
                const glm::vec3 leg = m_route[k] - last;
                const float length = glm::length(glm::vec2(leg.x, leg.z));
                for (float along = 0.07f; k > 0 && along < length && walked + along < front + ahead; along += 0.14f)
                {
                    const glm::vec3 from = last + leg * (along / length) + glm::vec3(0.0f, kFrom, 0.0f);
                    const RayHit over = m_physics.RayCastStatic(from, glm::vec3(0.0f, 1.0f, 0.0f), tallest);
                    if (over && over.distance > 0.3f)
                    {
                        m_overhead.push_back({waist + going * (walked + along), over.position.y});
                    }
                }
                walked += length;
                last = m_route[k];
            }
        }
    }
    // Each part of it under what is over it and what it is about to come to
    constexpr float kClear = 0.07f;
    float over = -10.0f;
    for (size_t k = 0; k < tops.size(); ++k)
    {
        const float its = glm::dot(tops[k] - m_position, going);
        const float reach = k == 0 ? 0.3f : k == 1 ? ahead * 0.7f : ahead;
        for (const Overhead& low : m_overhead)
        {
            const float where = glm::dot(low.at - m_position, going);
            if (where > its - 0.3f && where < its + reach)
            {
                over = std::max(over, tops[k].y + kClear - low.height);
            }
        }
    }
    m_tooTall = std::max(over, 0.0f);
    // Down as fast as it is coming to it, up again only as there is room
    const float rate = over > 0.0f ? std::min(over * (10.0f + 5.0f * speed), 11.0f) : -std::min((-over - 0.04f) * 3.0f, 1.8f) * (over < -0.04f ? 1.0f : 0.0f);
    m_duckWanted = std::clamp(m_duckWanted + rate * dt, 0.0f, 1.0f);
    m_duck += (m_duckWanted - m_duck) * (1.0f - std::exp(-22.0f * dt));
}

void Creature::UpdateVisual(float dt)
{
    if (!m_skin)
    {
        return;
    }
    const CreatureSkin& skin = *m_skin;
    m_shownTime += dt;
    if (!m_shownOnce)
    {
        m_lastShown = m_position;
        m_shownOnce = true;
    }
    if (dt > 0.0f)
    {
        glm::vec3 moved = (m_position - m_lastShown) / dt;
        // A jump across the map is being put somewhere
        if (glm::length(moved) > 25.0f)
        {
            moved = glm::vec3(0.0f);
        }
        m_velocity += (moved - m_velocity) * (1.0f - std::exp(-12.0f * dt));
    }
    m_lastShown = m_position;
    // Clinging to a wall or a ceiling it keeps its body flat to it
    const float crouchWanted = m_cling == Cling::Wall || m_cling == Cling::Ceiling ? std::max(m_crouchTarget, 0.85f) : m_crouchTarget;
    m_crouch += (crouchWanted - m_crouch) * (1.0f - std::exp(-6.0f * dt));

    const bool lying = Down();
    if (lying && !m_ragdoll.Active())
    {
        GoLimp();
    }
    else if (!lying && m_ragdoll.Active())
    {
        GetUp();
    }

    const size_t count = skin.bones.size();
    std::vector<glm::mat4> skinning(count);
    glm::mat4 placed(1.0f);
    if (m_ragdoll.Active() && Alive() && m_crawling && m_skin)
    {
        // A heave every so often
        m_crawlClock += dt;
        if (m_crawlClock > 0.8f)
        {
            m_crawlClock = 0.0f;
            glm::vec3 toward = m_crawlTo - m_ragdoll.Centre();
            toward.y = 0.0f;
            if (glm::length(toward) > 0.4f)
            {
                toward = glm::normalize(toward);
                m_ragdoll.Body().Pull(m_physics, m_skin->chest, toward * 1.1f + glm::vec3(0.0f, 0.35f, 0.0f));
                m_ragdoll.Body().Pull(m_physics, m_skin->head, toward * 0.9f + glm::vec3(0.0f, 0.2f, 0.0f));
            }
        }
    }
    if (m_ragdoll.Active())
    {
        // In water, it floats
        if (m_water && dt > 0.0f)
        {
            m_ragdoll.Body().Float(m_physics, [this](const glm::vec3& at, float& surface, glm::vec3&) { return m_water(at, surface); }, m_caps.armour > 0.15f, dt);
        }
        m_ragdoll.Update(m_physics, dt);
        const std::vector<glm::mat4>& world = m_ragdoll.World();
        const glm::mat4 rootInverse = glm::inverse(m_rig.Root());
        // Drawn from where it lies (its pelvis)
        placed = glm::translate(glm::mat4(1.0f), glm::vec3(world[static_cast<size_t>(skin.pelvis)][3]));
        const glm::mat4 fromPlaced = glm::inverse(placed);
        m_pose.resize(count);
        for (size_t b = 0; b < count; ++b)
        {
            skinning[b] = fromPlaced * world[b] * skin.bones[b].restInverse;
            m_pose[b] = rootInverse * world[b];
        }
    }
    else
    {
        RigInput input;
        // Its body turned towards the up of whatever it is on
        const glm::vec3 current = m_surface * glm::vec3(0.0f, 1.0f, 0.0f);
        const float agree = glm::dot(current, m_surfaceUp);
        if (agree < 0.9999f && dt > 0.0f)
        {
            const glm::quat turn = agree < -0.999f ? glm::angleAxis(glm::pi<float>(), Forward())
                                                   : glm::rotation(current, m_surfaceUp);
            // Over a good half second for a right angle
            const float rate = m_corner.active ? 16.0f : m_cling == Cling::Dropping ? 6.0f : 3.2f;
            m_surface = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), turn, std::min(rate * dt, 1.0f)) * m_surface);
        }
        // A jump in where it is between one drawn frame and the next
        {
            const glm::vec3 jumped = m_position - m_lastDrawn;
            const float leap = glm::length(jumped);
            if (m_haveDrawn && leap > 0.2f + m_speed * dt * 1.5f && leap < 3.0f)
            {
                m_drawOffset -= jumped;
            }
            m_lastDrawn = m_position;
            m_haveDrawn = true;
            m_drawOffset *= std::exp(-6.0f * dt);
        }
        // Swimming: floated up to the surface, its head out of the water
        {
            float lift = 0.0f;
            if (m_water && m_caps.swims)
            {
                float surface = 0.0f;
                const float deep = m_water(m_position + glm::vec3(0.0f, 0.1f, 0.0f), surface);
                lift = deep > 0.0f ? std::max(std::min(deep, surface - m_position.y) - m_caps.eye.y * 0.75f, 0.0f) : 0.0f;
            }
            m_floatLift += (lift - m_floatLift) * std::min(dt * 2.0f, 1.0f);
        }
        input.position = m_position + m_drawOffset + glm::vec3(0.0f, m_floatLift, 0.0f);
        input.yaw = SurfaceYaw();
        input.surface = m_surface;
        input.probe = [this](const glm::vec3& from, const glm::vec3& direction, float reach, glm::vec3& hit)
        {
            const RayHit found = m_physics.RayCastStatic(from, direction, reach);
            if (found)
            {
                hit = found.position;
            }
            return static_cast<bool>(found);
        };
        // Its head kept on this side of a door as of a wall
        input.headProbe = [this](const glm::vec3& from, const glm::vec3& direction, float reach, glm::vec3& hit)
        {
            const RayHit found = SolidRay(from, direction, reach);
            if (found)
            {
                hit = found.position;
            }
            return static_cast<bool>(found);
        };
        input.velocity = m_velocity;
        // In a crawlspace
        m_crawlCheck -= dt;
        if (m_caps.fitsVents && m_nav != nullptr && m_crawlCheck <= 0.0f)
        {
            m_crawlCheck = 0.2f;
            m_inCrawlspace = m_nav->InCrawlspace(m_position);
        }
        m_squeeze += ((m_inCrawlspace ? 1.0f : 0.0f) - m_squeeze) * std::min(6.0f * dt, 1.0f);
        input.crouch = m_crouch;
        input.squeeze = m_squeeze;
        input.windup = m_windup;
        {
            const RigAction doing = m_action.kind;
            const bool busyLow = doing == RigAction::Lunge || doing == RigAction::Bite || doing == RigAction::Feed || doing == RigAction::Bash;
            const float flatSpeed = glm::length(glm::vec2(m_velocity.x, m_velocity.z));
            const bool stands = m_anatomy.uprightLean > 0.0f && doing != RigAction::Take && m_standWanted && m_cling == Cling::Floor && m_airborne <= 0.0f && m_squeeze < 0.1f && m_crouch < 0.3f &&
                                m_windup < 0.3f && !busyLow && flatSpeed < m_caps.walkSpeed * 1.5f && m_floatLift < 0.1f;
            // A person's body bent forward as it runs or creeps, never down flat but to feed
            const bool stoops = doing == RigAction::Take;
            const float low = stoops ? 0.3f : m_anatomy.person && !busyLow ? glm::mix(0.72f, 0.45f, std::clamp(m_crouch, 0.0f, 1.0f)) * (1.0f - m_squeeze) : 0.0f;
            m_upright += ((stands || (m_anatomy.person && flatSpeed < 0.3f && m_crouch < 0.2f && !busyLow && !stoops && m_squeeze < 0.1f) ? 1.0f : low) - m_upright) * std::min((stands ? 1.6f : 5.0f) * dt, 1.0f);
        }
        input.upright = m_upright;
        Duck(dt);
        m_speaking += (m_speakTo - m_speaking) * std::min(dt * (m_speakTo > m_speaking ? 38.0f : 20.0f), 1.0f);
        m_speakTo *= std::exp(-14.0f * dt);
        m_spokenFor = std::max(m_spokenFor - dt, 0.0f);
        if (m_spokenFor > 0.0f && Alive())
        {
            m_look = true;
            m_lookAt = m_spokenTo;
        }
        input.speak = Alive() ? m_speaking : 0.0f;
        input.bite = Handed() ? 0.0f : m_bears;
        input.bitten = m_has;
        input.duck = m_duck;
        input.hurt = Hurt();
        input.action = m_action.kind;
        input.actionPhase = m_action.phase;
        input.actionSide = m_action.side;
        input.actionTarget = m_action.target;
        input.look = m_look;
        input.lookAt = m_lookAt;
        input.airborne = m_airborne;
        input.time = m_shownTime;
        input.dt = dt;
        input.ground = [this](const glm::vec3& from, float drop, float& height)
        {
            const RayHit hit = m_physics.RayCastStatic(from, glm::vec3(0.0f, -1.0f, 0.0f), drop);
            if (!hit)
            {
                return false;
            }
            height = hit.position.y;
            return true;
        };
        m_rig.Update(input);
        m_pose = m_rig.Bones();
        placed = m_rig.Root();

        if (m_getUp > 0.0f && m_fallen.size() == count)
        {
            // Easing out of where it fell
            const float t = 1.0f - m_getUp;
            const float s = t * t * (3.0f - 2.0f * t);
            const glm::mat4 rootInverse = glm::inverse(placed);
            for (size_t b = 0; b < count; ++b)
            {
                const glm::mat4 from = rootInverse * m_fallen[b];
                const glm::mat4& to = m_pose[b];
                const glm::quat qa = glm::quat_cast(glm::mat3(Unscaled(from)));
                const glm::quat qb = glm::quat_cast(glm::mat3(Unscaled(to)));
                glm::mat4 blended = glm::mat4_cast(glm::slerp(qa, qb, s));
                blended[3] = glm::vec4(glm::mix(glm::vec3(from[3]), glm::vec3(to[3]), s), 1.0f);
                m_pose[b] = blended;
            }
            m_getUp = std::max(m_getUp - dt / 1.1f, 0.0f);
        }
        for (size_t b = 0; b < count; ++b)
        {
            skinning[b] = m_pose[b] * skin.bones[b].restInverse;
        }
    }

    AABB bounds;
    SkinVertices(skin, skinning, m_skinned, bounds);
    if (m_meshes != nullptr)
    {
        m_meshes->UpdateDynamic(m_skinMesh, m_skinned, bounds);
    }
    if (Transform* transform = m_scene.GetTransform(m_skinEntity))
    {
        transform->position = glm::vec3(placed[3]);
        transform->rotation = glm::quat_cast(glm::mat3(placed));
    }
    if (m_glintEntity.IsValid())
    {
        // Carried by the head, and out as it goes down
        const glm::mat4 head = placed * skinning[static_cast<size_t>(skin.head)];
        for (const Entity entity : {m_glintEntity, m_lidEntity})
        {
            if (Transform* transform = m_scene.GetTransform(entity))
            {
                transform->position = glm::vec3(head[3]);
                transform->rotation = glm::quat_cast(glm::mat3(Unscaled(head)));
            }
        }
        glm::vec3 between{0.0f};
        for (const glm::vec3& eye : skin.glints)
        {
            between += eye / static_cast<float>(skin.glints.size());
        }
        m_headAt = glm::vec3(head * glm::vec4(between, 1.0f));
        m_mouthAt = glm::vec3(head * glm::vec4(0.0f, between.y - m_anatomy.headDepth * 0.55f, between.z - m_anatomy.headLength * 0.45f, 1.0f));
        LookAbout(head, lying, dt);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_glintEntity))
        {
            // Going out of them slowly as it lies there
            m_lit = lying ? std::max(m_lit - dt / 4.5f, 0.0f) : 1.0f - m_getUp;
            renderer->material.emissive = m_glow * (m_lit * (1.0f + 0.07f * std::sin(m_shownTime * 2.1f) + 0.7f * m_startle));
        }
    }
    if (!m_ragdoll.Active() && dt > 0.0f)
    {
        std::swap(m_worldBefore, m_worldNow);
        m_worldNow.resize(m_pose.size());
        const glm::mat4 root = m_rig.Root();
        std::transform(m_pose.begin(), m_pose.end(), m_worldNow.begin(), [&](const glm::mat4& bone) { return root * bone; });
        m_worldSeconds = dt;
    }
    PlaceHitboxes(m_pose, m_ragdoll.Active());
    SyncBody(0.0f);
}

std::string Creature::DescribePose() const
{
    glm::vec3 torso = m_position;
    if (m_skin)
    {
        torso = glm::vec3(BoneWorld(m_skin->chest)[3]);
    }
    char line[360];
    std::snprintf(line, sizeof(line),
                  "at %.2f %.2f %.2f yaw %.0f deg  %s%s  crouch %.2f  %s %.2f  torso drawn at %.2f %.2f %.2f  "
                  "(%s, %.0f of %.0f health)",
                  m_position.x, m_position.y, m_position.z, glm::degrees(m_yaw),
                  !Alive() ? "dead" : (m_down ? "lying still" : "up"), m_ragdoll.Active() ? " (limp)" : "", m_crouch,
                  RigActionName(m_action.kind), m_action.phase, torso.x, torso.y, torso.z, BodyPlanName(m_anatomy.plan),
                  m_health, m_maxHealth);
    return line;
}

void Creature::EndLift(bool arrived, float now)
{
    if (arrived)
    {
        m_position = m_lift.to;
    }
    else
    {
        m_noLiftUntil = now + 45.0f;
    }
    m_lift = LiftRide{};
    m_route.clear();
    m_routeJumps.clear();
    m_routeAge = 1.0e9f;
}

} // namespace pred
