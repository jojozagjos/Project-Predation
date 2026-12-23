#include "Game/Player/SupportDrone.h"

#include "Engine/Render/Material.h"
#include "Engine/Render/Primitives.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace pred
{
namespace
{
// The body the level stops
constexpr glm::vec3 kHalfExtents{0.2f, 0.09f, 0.26f};
constexpr float kMass = 12.0f;
constexpr float kDensity = kMass / (8.0f * kHalfExtents.x * kHalfExtents.y * kHalfExtents.z);

// Where the lens is on its head, from the pivot
constexpr glm::vec3 kLens{0.0f, 0.035f, -0.1f};

// How it drives
constexpr float kTopSpeed = 2.2f;
constexpr float kFastSpeed = 3.8f;
constexpr float kTurnSpeed = 3.2f;
constexpr float kGrip = 8.0f;
constexpr float kBrake = 10.0f;
// How much it grips
constexpr float kTrackFriction = 0.1f;
constexpr float kHullFriction = 0.7f;
// How long a blow flings it before its tracks bite again
constexpr float kShovedSeconds = 0.5f;
// How far the camera tips on its mast
constexpr float kMostPitch = glm::radians(SupportDrone::kMostPitchDegrees);
// How long on its back or side before it rights itself unasked, and how long between tries
constexpr float kRightsItselfAfter = 3.0f;
constexpr float kRightingEvery = 1.5f;
constexpr float kRightingSeconds = 0.9f;
// A hop: about a third of a metre up
constexpr float kHopSpeed = 3.4f;
constexpr float kHopEvery = 0.9f;
// For how long after a hop it is still driven, through the air
constexpr float kHopSteerSeconds = 0.75f;
// The highest step it rides up by itself, over its own height, and how fast it is lifted onto it
constexpr float kStepHeight = 0.2f;
constexpr float kStepClimbSpeed = 2.6f;
// Held against something it cannot ride up, for this long, it takes hold of it
constexpr float kTakesHoldAfter = 0.16f;
// Holding on: how far its middle is off the surface, and how fast it goes
constexpr float kStandoff = 0.17f;
constexpr float kCrawlSpeed = 1.3f;
constexpr float kCrawlFast = 1.9f;
// Off a wall
constexpr float kLeapSpeed = 5.0f;
// Under water, on its fans
constexpr float kSwimSpeed = 1.5f;
constexpr float kSwimFast = 2.3f;
constexpr float kSwimGrip = 2.5f;

float Wrap(float angle)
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

// Which way a rotation points on the flat, as a yaw the same way the player's look is measured
float HeadingOf(const glm::quat& rotation)
{
    const glm::vec3 forward = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    if (forward.x * forward.x + forward.z * forward.z < 1.0e-4f)
    {
        // Nose straight up or down
        const glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        return std::atan2(-up.x * glm::sign(forward.y), up.z * glm::sign(forward.y));
    }
    return std::atan2(forward.x, -forward.z);
}

float Ease(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// The shortest turn from one way to another
glm::quat Between(const glm::vec3& from, const glm::vec3& to)
{
    if (glm::dot(from, to) < -0.9999f)
    {
        const glm::vec3 side = std::abs(from.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        return glm::angleAxis(glm::pi<float>(), glm::normalize(glm::cross(from, side)));
    }
    return glm::normalize(glm::rotation(from, to));
}

// How to spin from one rotation to another, this fast
glm::vec3 SpinTo(const glm::quat& from, const glm::quat& to, float rate, float most)
{
    glm::quat apart = to * glm::inverse(from);
    if (apart.w < 0.0f)
    {
        apart = -apart;
    }
    const glm::vec3 axis{apart.x, apart.y, apart.z};
    const float length = glm::length(axis);
    if (length < 1.0e-5f)
    {
        return glm::vec3(0.0f);
    }
    return axis / length * std::min(2.0f * std::atan2(length, apart.w) * rate, most);
}

// Standing on `up`, facing as near `ahead` as that lets it
glm::quat Standing(const glm::vec3& up, const glm::vec3& ahead)
{
    glm::vec3 back = -(ahead - up * glm::dot(ahead, up));
    if (glm::dot(back, back) < 1.0e-6f)
    {
        back = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), up);
    }
    back = glm::normalize(back);
    return glm::normalize(glm::quat_cast(glm::mat3(glm::cross(up, back), up, back)));
}

} // namespace

float SupportDrone::HatchOpen(float at)
{
    return Ease((at - kHatchAt) / 1.3f) * (1.0f - Ease((at - kLetGoAt - 1.2f) / 0.9f));
}

float SupportDrone::CradleOut(float at)
{
    return Ease((at - kCradleAt) / 1.4f) * (1.0f - Ease((at - kLetGoAt - 0.5f) / 0.8f));
}

float SupportDrone::InsideShare() const
{
    return Ease((m_deployAt - (kAwakeAt - 1.5f)) / 1.4f);
}

void SupportDrone::Deploy(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const glm::vec3& at, float yaw)
{
    Remove(scene, physics);

    Transform transform;
    transform.position = at + glm::vec3(0.0f, kHalfExtents.y + 0.12f, 0.0f);
    transform.rotation = glm::angleAxis(-yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    m_body = physics.CreateBox(kHalfExtents, transform, BodyMotion::Dynamic, kDensity);
    if (!m_body.IsValid())
    {
        return;
    }
    m_proxy = false;
    m_dock = -1;
    Build(scene, meshes, transform);
    m_lookYaw = yaw;
    // Unfolding where it lies
    m_deployAt = kUnfoldAt - 0.5f;
    m_form = DroneForm::Folded;
    m_rig.Reset({m_position, m_rotation, m_form, false});
    Watch(physics, transform.rotation * glm::normalize(glm::vec3(0.75f, 0.0f, -1.0f)));
}

void SupportDrone::DeployFrom(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const glm::vec3& stowed, float yaw, const glm::vec3& out, int dock)
{
    Deploy(scene, meshes, physics, stowed, yaw);
    if (!m_active)
    {
        return;
    }
    m_dock = dock;
    m_stowed = stowed;
    m_out = out;
    m_deployAt = 0.0f;
    m_position = stowed;
    m_held = true;
    physics.SetHeld(m_body, true);
    physics.SetTransform(m_body, {m_position, m_rotation, glm::vec3(1.0f)});
    m_rig.Reset({m_position, m_rotation, m_form, false});
    Watch(physics, glm::normalize(out + m_rotation * glm::vec3(0.0f, 0.0f, -0.55f)));
}

void SupportDrone::Watch(const PhysicsWorld& physics, const glm::vec3& way)
{
    // As far off as there is room for
    const glm::vec3 from = m_position + m_out * kCradleReach + glm::vec3(0.0f, 0.12f, 0.0f);
    const glm::vec3 to = glm::normalize(way + glm::vec3(0.0f, 0.32f, 0.0f));
    const RayHit blocked = physics.RayCastStatic(from, to, 2.4f);
    m_watchFrom = from + to * (blocked.hit ? std::max(blocked.distance - 0.2f, 0.5f) : 2.2f);
}

void SupportDrone::DeployProxy(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const glm::vec3& at,
                               const glm::quat& rotation, DroneForm form)
{
    Remove(scene, physics);

    Transform transform;
    transform.position = at;
    transform.rotation = rotation;
    // Only somewhere for a round to find it
    m_body = physics.CreateBox(kHalfExtents, transform, BodyMotion::Kinematic, kDensity, PhysicsLayer::Hitbox);
    if (!m_body.IsValid())
    {
        return;
    }
    m_proxy = true;
    m_dock = -1;
    Build(scene, meshes, transform);
    m_deployAt = kAwakeAt;
    m_form = form;
    m_rig.Reset({m_position, m_rotation, m_form, false});
    m_sentPosition = transform.position;
    m_sentRotation = transform.rotation;
    m_sentHeadYaw = 0.0f;
    m_sentHeadPitch = 0.0f;
}

void SupportDrone::Build(Scene& scene, MeshLibrary& meshes, const Transform& transform)
{
    Material painted = Material::Diffuse(glm::vec3(1.0f), 0.8f);
    painted.metallic = 0.3f;
    painted.weathering = 0.0f;
    std::map<std::string, MeshHandle> made;
    for (int piece = 0; piece < DroneRig::kPieces; ++piece)
    {
        const std::string model = DroneRig::ModelOf(piece);
        const auto [found, first] = made.try_emplace(model);
        if (first)
        {
            found->second = meshes.Upload(DroneRig::MeshOf(model.c_str()), model);
        }
        const MeshHandle mesh = found->second;
        m_pieces.push_back(scene.CreateMeshEntity("support_drone", transform, mesh, painted));
    }
    const MeshHandle head = meshes.Upload(DroneRig::MeshOf("drone_head"), "drone_head");
    const MeshHandle lens = meshes.Upload(Primitives::Sphere(0.013f, 10, 8), "support_drone_lens");
    const MeshHandle lamp = meshes.Upload(Primitives::Box({0.026f, 0.018f, 0.006f}), "support_drone_lamp");

    m_headParts.push_back(scene.CreateMeshEntity("support_drone_head", transform, head, painted));
    m_headRest.push_back(glm::vec3(0.0f));
    m_headParts.push_back(scene.CreateMeshEntity("support_drone_lens", transform, lens,
                                                 Material::Emissive({0.55f, 0.85f, 1.0f}, 1.5f)));
    m_headRest.push_back(kLens + glm::vec3(0.0f, 0.0f, -0.004f));
    m_headParts.push_back(scene.CreateMeshEntity("support_drone_lamp", transform, lamp,
                                                 Material::Diffuse({0.6f, 0.6f, 0.55f}, 0.3f)));
    m_headRest.push_back({0.042f, 0.0545f, -0.0895f});
    // A sun shadow and not a sky one (MeshRenderer::blocksSky)
    for (const std::vector<Entity>* parts : {&m_pieces, &m_headParts})
    {
        for (const Entity part : *parts)
        {
            if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
            {
                renderer->blocksSky = false;
            }
        }
    }

    m_active = true;
    m_position = transform.position;
    m_rotation = transform.rotation;
    m_health = kMaxHealth;
    m_rebootLeft = 0.0f;
    m_upendedFor = 0.0f;
    m_rightingCooldown = 0.0f;
    m_trackSpeed = 0.0f;
    m_trackTurn = 0.0f;
    m_shovedFor = 0.0f;
    m_rightingFor = 0.0f;
    m_hopCooldown = 0.0f;
    m_hopFor = 0.0f;
    m_friction = -1.0f;
    m_lookYaw = 0.0f;
    m_lookPitch = 0.0f;
    m_headYaw = 0.0f;
    m_headPitch = 0.0f;
    m_swimming = false;
    m_clinging = false;
    m_carried = false;
    m_off = glm::vec3(0.0f, 1.0f, 0.0f);
    m_crawl = glm::vec3(0.0f);
    m_lastWay = glm::vec3(0.0f);
    m_airborneFor = 0.0f;
    m_pressedFor = 0.0f;
    m_noHoldFor = 0.0f;
    m_leapFor = 0.0f;
    m_level = 0.0f;
    m_held = false;
    m_out = glm::vec3(0.0f);
    m_form = DroneForm::Drive;
    lightOn = false;
}

void SupportDrone::SetHeadHidden(Scene& scene, bool hidden)
{
    for (const Entity part : m_headParts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->hiddenFromCamera = hidden;
        }
    }
}

void SupportDrone::Remove(Scene& scene, PhysicsWorld& physics)
{
    for (const Entity part : m_pieces)
    {
        scene.Destroy(part);
    }
    for (const Entity part : m_headParts)
    {
        scene.Destroy(part);
    }
    m_pieces.clear();
    m_headParts.clear();
    m_headRest.clear();
    if (m_body.IsValid() && physics.IsValid(m_body))
    {
        physics.DestroyBody(m_body);
    }
    m_body = BodyHandle{};
    m_active = false;
    m_proxy = false;
}

void SupportDrone::Step(PhysicsWorld& physics, const Controls& controls, float dt)
{
    if (!m_active || m_proxy || !physics.IsValid(m_body))
    {
        return;
    }
    const Transform transform = physics.GetTransform(m_body);
    m_position = transform.position;
    m_rotation = transform.rotation;
    m_lookYaw = controls.lookYaw;
    m_lookPitch = std::clamp(controls.lookPitch, -kMostPitch, kMostPitch);

    if (m_rebootLeft > 0.0f)
    {
        m_rebootLeft -= dt;
        if (m_rebootLeft <= 0.0f)
        {
            m_rebootLeft = 0.0f;
            m_health = kHealthAfterReboot;
        }
    }
    if (Deploying())
    {
        StepDeploying(physics, dt);
        return;
    }
    m_rightingCooldown = std::max(m_rightingCooldown - dt, 0.0f);
    m_hopCooldown = std::max(m_hopCooldown - dt, 0.0f);
    m_noHoldFor = std::max(m_noHoldFor - dt, 0.0f);

    const glm::vec3 worldUp{0.0f, 1.0f, 0.0f};
    const glm::vec3 up = m_rotation * worldUp;
    const bool upright = up.y > 0.7f;
    glm::vec3 velocity = physics.GetLinearVelocity(m_body);
    glm::vec3 spin = physics.GetAngularVelocity(m_body);

    // Under water
    m_swimming = controls.underBy > (m_swimming ? kHalfExtents.y : kHalfExtents.y + 0.25f);
    if (m_swimming)
    {
        m_clinging = false;
        m_leapFor = 0.0f;
        m_airborneFor = 0.0f;
        m_form = DroneForm::Swim;
        m_upendedFor = 0.0f;
        m_rightingFor = 0.0f;
        m_trackSpeed = 0.0f;
        m_trackTurn = 0.0f;
        Swim(physics, controls, velocity, spin, dt);
        return;
    }

    if (m_clinging)
    {
        m_shovedFor = std::max(m_shovedFor - dt, 0.0f);
        Cling(physics, controls, dt);
        return;
    }
    const RayHit ground = physics.RayCast(m_position, -worldUp, kHalfExtents.y + 0.08f, m_body);
    if (m_leapFor > 0.0f)
    {
        m_shovedFor = std::max(m_shovedFor - dt, 0.0f);
        if (!ground.hit || velocity.y > 0.6f)
        {
            Fly(physics, controls, velocity, spin, dt);
            return;
        }
        m_leapFor = 0.0f;
    }
    // Not in a hop, though
    bool underneath = ground.hit;
    for (int corner = 0; corner < 4 && !underneath && m_hopFor <= 0.0f; ++corner)
    {
        const glm::vec3 local{(corner & 1) ? kHalfExtents.x * 0.8f : -kHalfExtents.x * 0.8f, 0.0f,
                              (corner & 2) ? kHalfExtents.z * 0.85f : -kHalfExtents.z * 0.85f};
        underneath = physics.RayCast(m_position + m_rotation * local, -up, kHalfExtents.y + 0.12f, m_body).hit;
    }
    m_restingFor = upright && m_hopFor <= 0.0f && glm::length(velocity) < 0.25f ? m_restingFor + dt : 0.0f;
    const bool grounded = upright && (underneath || m_restingFor > 0.15f);
    m_airborneFor = underneath || m_restingFor > 0.15f ? 0.0f : m_airborneFor + dt;
    m_form = m_airborneFor > 0.1f && upright ? DroneForm::Leap : DroneForm::Drive;

    // On its back or side
    if (!upright && glm::length(velocity) < 0.6f)
    {
        m_upendedFor += dt;
    }
    else if (upright)
    {
        m_upendedFor = 0.0f;
    }
    if (Upended() && !Disabled() && m_rightingCooldown <= 0.0f &&
        (controls.rightItself || m_upendedFor > kRightsItselfAfter))
    {
        physics.SetLinearVelocity(m_body, velocity + worldUp * 2.0f);
        m_rightingFor = kRightingSeconds;
        m_rightingCooldown = kRightingEvery;
        m_upendedFor = 0.0f;
        return;
    }
    if (m_rightingFor > 0.0f)
    {
        // Rolled over the nearer way, as fast as it is far from upright
        m_rightingFor -= dt;
        const float over = std::acos(std::clamp(up.y, -1.0f, 1.0f));
        glm::vec3 axis = glm::cross(up, worldUp);
        if (glm::dot(axis, axis) < 1.0e-4f)
        {
            // Flat on its back
            axis = m_rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        }
        const glm::vec3 wantedTip = glm::normalize(axis) * std::min(over * 8.0f, 9.0f);
        const glm::vec3 about = up * glm::dot(spin, up);
        glm::vec3 tip = spin - about;
        tip += (wantedTip - tip) * (1.0f - std::exp(-20.0f * dt));
        physics.SetAngularVelocity(m_body, about * 0.9f + tip);
        if (over < 0.1f && ground.hit)
        {
            m_rightingFor = 0.0f;
        }
        return;
    }

    m_shovedFor = std::max(m_shovedFor - dt, 0.0f);
    m_hopFor = std::max(m_hopFor - dt, 0.0f);
    const bool driving = grounded && !Disabled() && m_shovedFor <= 0.0f;
    const bool hopping = !grounded && upright && m_hopFor > 0.0f && !Disabled() && m_shovedFor <= 0.0f;
    const bool driven = driving || hopping;
    // Hopping, no grip at all
    const float friction = driving ? kTrackFriction : hopping ? 0.0f : kHullFriction;
    if (friction != m_friction)
    {
        m_friction = friction;
        physics.SetFriction(m_body, friction);
    }
    if (!driven)
    {
        m_trackSpeed = 0.0f;
        m_trackTurn = 0.0f;
        m_hopFor = 0.0f;
        return;
    }

    // A hop, pushed off its tracks
    if (driving && controls.jump && m_hopCooldown <= 0.0f)
    {
        velocity += up * kHopSpeed;
        m_hopCooldown = kHopEvery;
        m_hopFor = kHopSteerSeconds;
    }

    // Driven the way the camera looks, as a person walks
    const float heading = HeadingOf(m_rotation);
    const glm::vec3 lookForward{std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)};
    const glm::vec3 lookRight{std::cos(m_lookYaw), 0.0f, std::sin(m_lookYaw)};
    const glm::vec3 wish = lookRight * controls.move.x + lookForward * controls.move.y;
    const float amount = std::min(glm::length(wish), 1.0f);

    float wantedSpeed = 0.0f;
    float wantedTurn = 0.0f;
    if (amount > 0.05f)
    {
        float wishHeading = std::atan2(wish.x, -wish.z);
        float direction = 1.0f;
        float off = Wrap(wishHeading - heading);
        if (std::abs(off) > glm::radians(115.0f))
        {
            direction = -1.0f;
            wishHeading = Wrap(wishHeading + glm::pi<float>());
            off = Wrap(wishHeading - heading);
        }
        wantedTurn = std::clamp(off * 5.0f, -kTurnSpeed, kTurnSpeed);
        const float aligned = std::clamp((std::cos(off) - 0.4f) / 0.6f, 0.0f, 1.0f);
        wantedSpeed = direction * (controls.fast && direction > 0.0f ? kFastSpeed : kTopSpeed) * amount * aligned;
    }
    // Held against what it cannot ride up, it goes up it on its feet
    bool pressed = false;
    if (amount > 0.3f && m_noHoldFor <= 0.0f && m_shovedFor <= 0.0f)
    {
        const glm::vec3 way = wish / glm::length(wish);
        const float side = std::abs(glm::dot(way, m_rotation * glm::vec3(1.0f, 0.0f, 0.0f)));
        const float reach = glm::mix(kHalfExtents.z, kHalfExtents.x, side) + 0.12f;
        const RayHit low = physics.RayCastStatic(m_position, way, reach);
        const RayHit high = low.hit ? physics.RayCastStatic(m_position + up * (kStepHeight + 0.05f), way, reach + 0.22f) : RayHit{};
        pressed = low.hit && high.hit && low.normal.y < 0.64f && low.normal.y > -0.3f && glm::dot(low.normal, way) < -0.5f;
    }
    m_pressedFor = pressed ? m_pressedFor + dt : 0.0f;
    if (m_pressedFor > (driving ? kTakesHoldAfter : 0.03f))
    {
        HoldOn(up);
        m_carry = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        m_carried = true;
        Cling(physics, controls, dt);
        return;
    }
    m_trackSpeed += (wantedSpeed - m_trackSpeed) * (1.0f - std::exp(-(amount > 0.05f ? kGrip : kBrake) * dt));
    m_trackTurn += (wantedTurn - m_trackTurn) * (1.0f - std::exp(-12.0f * dt));

    const glm::vec3 forward = m_rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    float along = glm::dot(velocity, up);
    // Up a step by itself
    if (driving && std::abs(m_trackSpeed) > 0.3f && m_hopCooldown <= 0.0f)
    {
        const glm::vec3 going = forward * (m_trackSpeed > 0.0f ? 1.0f : -1.0f);
        const float reach = kHalfExtents.z + 0.14f;
        const RayHit low = physics.RayCast(m_position - up * (kHalfExtents.y - 0.03f), going, reach, m_body);
        // Clear above the step it is against, onto its tread
        const RayHit high = low.hit ? physics.RayCast(m_position + up * kStepHeight, going, low.distance + 0.12f, m_body) : RayHit{};
        if (low.hit && low.normal.y < 0.5f && !high.hit)
        {
            along = std::max(along, kStepClimbSpeed);
            m_hopCooldown = 0.25f;
            m_hopFor = 0.35f;
            m_climbFor = 0.5f;
        }
    }
    // Riding up, it is held from pitching over
    m_climbFor = std::max(m_climbFor - dt, 0.0f);
    if (m_climbFor > 0.0f)
    {
        const glm::vec3 right = m_rotation * glm::vec3(1.0f, 0.0f, 0.0f);
        spin -= right * glm::dot(spin, right) * 0.85f;
    }
    physics.SetLinearVelocity(m_body, forward * m_trackSpeed + up * along);
    spin += up * (-m_trackTurn - glm::dot(spin, up));
    physics.SetAngularVelocity(m_body, spin);
}

void SupportDrone::StepDeploying(PhysicsWorld& physics, float dt)
{
    m_deployAt = std::min(m_deployAt + dt, kAwakeAt);
    m_form = m_deployAt < kUnfoldAt ? DroneForm::Folded : m_dock >= 0 && m_deployAt < kLetGoAt + 0.25f ? DroneForm::Leap : DroneForm::Drive;
    if (m_dock < 0)
    {
        return;
    }
    if (m_deployAt < kLetGoAt)
    {
        m_position = m_stowed + m_out * (kCradleReach * CradleOut(m_deployAt));
        physics.SetTransform(m_body, {m_position, m_rotation, glm::vec3(1.0f)});
    }
    else if (m_held)
    {
        m_held = false;
        physics.SetHeld(m_body, false);
        physics.SetLinearVelocity(m_body, m_out * 1.1f + glm::vec3(0.0f, 0.5f, 0.0f));
        physics.SetAngularVelocity(m_body, glm::vec3(0.0f));
    }
    else
    {
        // Level as it drops
        const glm::quat level = Standing(glm::vec3(0.0f, 1.0f, 0.0f), m_rotation * glm::vec3(0.0f, 0.0f, -1.0f));
        const glm::vec3 spin = physics.GetAngularVelocity(m_body);
        physics.SetAngularVelocity(m_body, spin + (SpinTo(m_rotation, level, 8.0f, 6.0f) - spin) * (1.0f - std::exp(-12.0f * dt)));
    }
}

void SupportDrone::HoldOn(const glm::vec3& up)
{
    m_clinging = true;
    m_off = glm::normalize(up);
    m_crawl = glm::vec3(0.0f);
    m_lastWay = glm::vec3(0.0f);
    m_pressedFor = 0.0f;
    m_lostFor = 0.0f;
    m_levelFor = 0.0f;
    m_leapFor = 0.0f;
    m_trackSpeed = 0.0f;
    m_trackTurn = 0.0f;
    m_upendedFor = 0.0f;
}

void SupportDrone::Cling(PhysicsWorld& physics, const Controls& controls, float dt)
{
    const glm::vec3 worldUp{0.0f, 1.0f, 0.0f};
    m_form = DroneForm::Crawl;
    m_upendedFor = 0.0f;
    m_airborneFor = 0.0f;
    const auto letGo = [&](float notAgainFor)
    {
        m_clinging = false;
        m_noHoldFor = notAgainFor;
        m_leapFor = 2.5f;
    };
    if (Disabled() || m_shovedFor > 0.0f)
    {
        letGo(0.8f);
        m_leapFor = 0.0f;
        return;
    }

    const glm::vec3 lookForward{std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)};
    const glm::vec3 lookRight{std::cos(m_lookYaw), 0.0f, std::sin(m_lookYaw)};
    if (controls.jump && m_hopCooldown <= 0.0f)
    {
        // Off it, and where its driver looks as far as that is away from it
        const glm::vec3 look{lookForward.x * std::cos(m_lookPitch), std::sin(m_lookPitch), lookForward.z * std::cos(m_lookPitch)};
        const glm::vec3 away = look - m_off * std::min(glm::dot(look, m_off), 0.0f);
        const glm::vec3 to = glm::normalize(m_off * 0.7f + away * 0.8f + worldUp * (m_off.y > -0.5f ? 0.45f : 0.0f));
        physics.SetLinearVelocity(m_body, to * kLeapSpeed);
        m_hopCooldown = kHopEvery;
        letGo(0.25f);
        return;
    }
    if (controls.sink)
    {
        physics.SetLinearVelocity(m_body, m_off * 0.6f);
        letGo(0.7f);
        return;
    }

    // What pushing it means along the surface, kept going the same way round corners while it is pushed
    const glm::vec3 flat = lookRight * controls.move.x + lookForward * controls.move.y;
    const float amount = std::min(glm::length(flat), 1.0f);
    if (amount < 0.05f)
    {
        m_carried = false;
    }
    else if (!m_carried)
    {
        m_carry = m_off.y > -0.5f ? Between(worldUp, m_off) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        m_carried = true;
    }
    glm::vec3 way{0.0f};
    if (amount >= 0.05f)
    {
        way = m_carry * flat;
        way -= m_off * glm::dot(way, m_off);
        way = glm::dot(way, way) > 1.0e-5f ? glm::normalize(way) : glm::vec3(0.0f);
    }
    const bool going = glm::dot(way, way) > 0.5f;
    if (going)
    {
        m_lastWay = way;
    }

    // What it comes up against, else what is under it, else round the edge it has gone over
    RayHit on = going ? physics.RayCastStatic(m_position, way, kHalfExtents.z + 0.1f) : RayHit{};
    if (!on.hit || glm::dot(on.normal, way) > -0.3f)
    {
        on = physics.RayCastStatic(m_position, -m_off, kStandoff + 0.2f);
    }
    if (!on.hit && glm::dot(m_lastWay, m_lastWay) > 0.5f)
    {
        const glm::vec3 back = m_lastWay - m_off * glm::dot(m_lastWay, m_off);
        on = physics.RayCastStatic(m_position - m_off * (kStandoff + 0.13f), -back, 0.8f);
    }
    if (!on.hit)
    {
        on = physics.RayCastStatic(m_position, -m_off, kStandoff + 0.45f);
    }
    glm::vec3 towards{0.0f};
    if (on.hit)
    {
        m_lostFor = 0.0f;
        const glm::quat turn = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), Between(m_off, on.normal), 1.0f - std::exp(-9.0f * dt));
        m_off = glm::normalize(turn * m_off);
        m_carry = glm::normalize(turn * m_carry);
        const float gap = glm::dot(m_position - on.position, on.normal) - kStandoff;
        towards = -on.normal * std::clamp(gap * 9.0f, -1.2f, 1.2f);
    }
    else
    {
        m_lostFor += dt;
        towards = -m_off * 0.6f;
        if (m_lostFor > 0.3f)
        {
            letGo(0.3f);
            return;
        }
    }

    // On the flat again, back on its wheels
    m_levelFor = on.hit && on.normal.y > 0.85f && m_off.y > 0.9f ? m_levelFor + dt : 0.0f;
    if (m_levelFor > 0.12f)
    {
        m_clinging = false;
        m_noHoldFor = 0.2f;
        m_trackSpeed = glm::dot(m_crawl, m_rotation * glm::vec3(0.0f, 0.0f, -1.0f));
        return;
    }

    way = going ? way - m_off * glm::dot(way, m_off) : glm::vec3(0.0f);
    m_crawl += (way * (amount * (controls.fast ? kCrawlFast : kCrawlSpeed)) - m_crawl) * (1.0f - std::exp(-(going ? kGrip : 18.0f) * dt));
    m_crawl -= m_off * glm::dot(m_crawl, m_off);
    if (m_friction != 0.0f)
    {
        m_friction = 0.0f;
        physics.SetFriction(m_body, 0.0f);
    }
    physics.SetLinearVelocity(m_body, m_crawl + towards - physics.GetGravity() * dt);
    // Nose the way it goes, or its tail when that is nearer
    glm::vec3 ahead = m_rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    if (going)
    {
        ahead = glm::dot(way, ahead) < -0.45f ? -way : way;
    }
    physics.SetAngularVelocity(m_body, SpinTo(m_rotation, Standing(m_off, ahead), 9.0f, 7.0f));
}

void SupportDrone::Fly(PhysicsWorld& physics, const Controls& controls, glm::vec3 velocity, glm::vec3 spin, float dt)
{
    m_leapFor -= dt;
    m_form = DroneForm::Leap;
    m_upendedFor = 0.0f;
    if (Disabled() || m_shovedFor > 0.0f)
    {
        m_leapFor = 0.0f;
        return;
    }
    // Feet under it, facing where it goes
    const glm::vec3 worldUp{0.0f, 1.0f, 0.0f};
    glm::vec3 level{velocity.x, 0.0f, velocity.z};
    const glm::vec3 ahead = glm::length(level) > 0.8f ? level : m_rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    spin += (SpinTo(m_rotation, Standing(worldUp, ahead), 7.0f, 9.0f) - spin) * (1.0f - std::exp(-14.0f * dt));
    physics.SetAngularVelocity(m_body, spin);
    // Taking hold of what it comes to
    const float speed = glm::length(velocity);
    if (m_noHoldFor <= 0.0f && speed > 0.5f && !controls.sink)
    {
        const RayHit met = physics.RayCastStatic(m_position, velocity / speed, kHalfExtents.z + 0.12f + speed * 0.03f);
        if (met.hit && met.normal.y < 0.64f)
        {
            HoldOn(m_rotation * worldUp);
            m_carried = false;
            m_off = glm::normalize(m_off * 0.4f + met.normal);
        }
    }
}

void SupportDrone::Swim(PhysicsWorld& physics, const Controls& controls, glm::vec3 velocity, glm::vec3 spin, float dt)
{
    // Where its driver looks, up and down as well, as somebody swims
    glm::vec3 wish{0.0f};
    if (!Disabled())
    {
        const glm::vec3 look{std::sin(m_lookYaw) * std::cos(m_lookPitch), std::sin(m_lookPitch), -std::cos(m_lookYaw) * std::cos(m_lookPitch)};
        const glm::vec3 right{std::cos(m_lookYaw), 0.0f, std::sin(m_lookYaw)};
        wish = look * controls.move.y + right * controls.move.x;
        if (glm::length(wish) > 1.0f)
        {
            wish = glm::normalize(wish);
        }
        wish *= controls.fast ? kSwimFast : kSwimSpeed;
        wish.y += ((controls.jump ? 1.0f : 0.0f) - (controls.sink ? 1.0f : 0.0f)) * kSwimSpeed * 0.8f;
    }
    else
    {
        wish.y = 0.15f;
    }
    // No higher than just under the surface
    const float room = controls.surface - kHalfExtents.y - 0.12f - m_position.y;
    if (wish.y > 0.0f)
    {
        wish.y = std::min(wish.y, std::max(room * 2.0f, 0.0f));
    }
    velocity += (wish - velocity) * (1.0f - std::exp(-kSwimGrip * dt));
    // Held up by the water
    velocity -= physics.GetGravity() * dt;
    physics.SetLinearVelocity(m_body, velocity);

    // Kept level, and turned the way its driver looks, slowly
    const glm::vec3 worldUp{0.0f, 1.0f, 0.0f};
    const glm::vec3 up = m_rotation * worldUp;
    glm::vec3 level{0.0f};
    const glm::vec3 axis = glm::cross(up, worldUp);
    if (glm::dot(axis, axis) > 1.0e-6f)
    {
        level = glm::normalize(axis) * std::acos(std::clamp(up.y, -1.0f, 1.0f)) * 4.0f;
    }
    const float turn = std::clamp(Wrap(m_lookYaw - HeadingOf(m_rotation)) * 3.0f, -kTurnSpeed * 0.6f, kTurnSpeed * 0.6f);
    const glm::vec3 wanted = level - worldUp * turn;
    spin += (wanted - spin) * (1.0f - std::exp(-6.0f * dt));
    physics.SetAngularVelocity(m_body, spin);
}

void SupportDrone::UpdateVisual(Scene& scene, PhysicsWorld& physics, float dt)
{
    if (!m_active || !physics.IsValid(m_body))
    {
        return;
    }
    if (m_proxy)
    {
        // Eased after where its owner last said, a snapshot at a time
        const float ease = 1.0f - std::exp(-14.0f * dt);
        m_position += (m_sentPosition - m_position) * ease;
        if (glm::distance(m_position, m_sentPosition) > 3.0f)
        {
            m_position = m_sentPosition;
        }
        m_rotation = glm::normalize(glm::slerp(m_rotation, m_sentRotation, ease));
        m_headYaw = Wrap(m_headYaw + Wrap(m_sentHeadYaw - m_headYaw) * ease);
        m_headPitch += (m_sentHeadPitch - m_headPitch) * ease;
        physics.SetTransform(m_body, Transform{m_position, glm::normalize(m_rotation), glm::vec3(1.0f)});
    }
    else
    {
        const Transform transform = physics.GetTransform(m_body);
        m_position = transform.position;
        m_rotation = transform.rotation;
    }

    // Hung level, whatever way up its body is
    const bool level = m_form == DroneForm::Crawl && !Disabled();
    m_level = std::clamp(m_level + (level ? 4.0f : -4.0f) * dt, 0.0f, 1.0f);
    m_rig.Update(&physics, {m_position, m_rotation, m_form, Disabled()}, dt);

    if (Deploying() && !m_proxy)
    {
        m_headYaw = 0.0f;
        m_headPitch = -0.5f * (1.0f - InsideShare());
    }
    else if (!m_proxy && Disabled())
    {
        m_headPitch += (-kMostPitch * 0.8f - m_headPitch) * (1.0f - std::exp(-3.0f * dt));
    }
    else if (!m_proxy)
    {
        // On a wall, the way it looks in the world
        m_headYaw = level ? Wrap(m_lookYaw) : Wrap(m_lookYaw - HeadingOf(m_rotation));
        m_headPitch = m_lookPitch;
    }

    for (size_t i = 0; i < m_pieces.size(); ++i)
    {
        if (Transform* part = scene.GetTransform(m_pieces[i]))
        {
            const glm::mat4& at = m_rig.Of(static_cast<int>(i));
            part->position = glm::vec3(at[3]);
            part->rotation = glm::normalize(glm::quat_cast(glm::mat3(at)));
        }
    }
    const glm::quat headRotation = HeadRotation();
    const glm::vec3 pivot = glm::vec3(m_rig.Of(DroneRig::Neck)[3]);
    for (size_t i = 0; i < m_headParts.size(); ++i)
    {
        if (Transform* part = scene.GetTransform(m_headParts[i]))
        {
            part->position = pivot + headRotation * m_headRest[i];
            part->rotation = headRotation;
        }
    }

    // Its eye glows while it sees, and goes out while it reboots
    if (m_headParts.size() >= 3)
    {
        if (MeshRenderer* lens = scene.GetMeshRenderer(m_headParts[1]))
        {
            const float blink = Disabled() ? (std::fmod(m_rebootLeft, 1.0f) < 0.15f ? 0.6f : 0.0f) : 1.5f;
            lens->material.emissive = glm::vec3(0.55f, 0.85f, 1.0f) * blink;
        }
        if (MeshRenderer* lamp = scene.GetMeshRenderer(m_headParts[2]))
        {
            lamp->material.emissive = lightOn && !Disabled() ? glm::vec3(1.0f, 0.95f, 0.85f) * 3.0f : glm::vec3(0.0f);
        }
    }
}

void SupportDrone::Hit(PhysicsWorld& physics, const glm::vec3& impulse, float damage)
{
    if (!m_active || !physics.IsValid(m_body))
    {
        return;
    }
    if (m_held)
    {
        return;
    }
    physics.AddImpulse(m_body, impulse);
    m_shovedFor = kShovedSeconds;
    // Struck on one side
    const float strength = glm::length(impulse);
    if (strength > 1.0e-3f)
    {
        const glm::vec3 axis = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), impulse / strength);
        physics.SetAngularVelocity(m_body, physics.GetAngularVelocity(m_body) +
                                               axis * std::min(strength / kMass * 3.0f, 14.0f));
    }
    if (Disabled() || damage <= 0.0f)
    {
        return;
    }
    m_health -= damage;
    if (m_health <= 0.0f)
    {
        m_health = 0.0f;
        m_rebootLeft = kRebootSeconds;
    }
}

void SupportDrone::SetPose(const glm::vec3& position, const glm::quat& rotation, float headYaw, float headPitch)
{
    m_sentPosition = position;
    m_sentRotation = rotation;
    m_sentHeadYaw = headYaw;
    m_sentHeadPitch = headPitch;
}

void SupportDrone::SetStatus(float health, float rebootLeft)
{
    m_health = health;
    m_rebootLeft = rebootLeft;
}

void SupportDrone::SetForm(DroneForm form, float deployAt, int dock)
{
    m_form = form;
    m_deployAt = deployAt;
    m_dock = dock;
}

glm::quat SupportDrone::HeadRotation() const
{
    const glm::quat nod = glm::angleAxis(m_headPitch, glm::vec3(1.0f, 0.0f, 0.0f));
    if (!m_proxy && !Disabled() && !Deploying())
    {
        // Its driver's look, turning from its body's up to the world's as it takes hold
        const glm::quat onBody = m_rotation * glm::angleAxis(-Wrap(m_lookYaw - HeadingOf(m_rotation)), glm::vec3(0.0f, 1.0f, 0.0f)) * nod;
        const glm::quat hung = glm::angleAxis(-m_lookYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * nod;
        return glm::normalize(glm::slerp(onBody, hung, Ease(m_level)));
    }
    const glm::quat turn = glm::angleAxis(-m_headYaw, glm::vec3(0.0f, 1.0f, 0.0f));
    return glm::normalize(glm::slerp(m_rotation * turn, turn, Ease(m_level))) * nod;
}

glm::vec3 SupportDrone::HeadPivot() const
{
    return m_position + m_rotation * glm::vec3(0.0f, m_rig.NeckHeight(), DroneRig::kHeadForward);
}

glm::vec3 SupportDrone::Eye() const
{
    return HeadPivot() + HeadRotation() * kLens;
}

glm::mat4 SupportDrone::ViewMatrix() const
{
    const glm::mat4 world = glm::translate(glm::mat4(1.0f), Eye()) * glm::mat4_cast(HeadRotation());
    return glm::inverse(world);
}

glm::mat4 SupportDrone::Picture(glm::vec3& eye) const
{
    eye = Eye();
    if (!Deploying())
    {
        return ViewMatrix();
    }
    const float inside = InsideShare();
    const glm::quat watching = glm::quat_cast(glm::transpose(glm::mat3(glm::lookAtRH(m_watchFrom, WatchedAt(), glm::vec3(0.0f, 1.0f, 0.0f)))));
    eye = glm::mix(m_watchFrom, eye, inside);
    const glm::quat turn = glm::normalize(glm::slerp(watching, HeadRotation(), inside));
    return glm::inverse(glm::translate(glm::mat4(1.0f), eye) * glm::mat4_cast(turn));
}

glm::vec3 SupportDrone::LookDirection() const
{
    return HeadRotation() * glm::vec3(0.0f, 0.0f, -1.0f);
}

} // namespace pred
