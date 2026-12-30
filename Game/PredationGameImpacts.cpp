// What a round does where it lands, and what leaves the barrel with it

#include "Game/PredationGame.h"

#include "Game/PredationGameShared.h"
#include "Game/Weapons/BulletHole.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace pred
{
namespace
{
// Blood on a surface: what it lets through of the light, nothing at its edge
uint32_t Stained(float amount)
{
    const auto channel = [&](float thick) { return static_cast<uint32_t>(std::lround(255.0f * glm::mix(1.0f, thick, amount))); };
    return channel(0.3f) | (channel(0.035f) << 8) | (channel(0.03f) << 16) | (255u << 24);
}

// One blot about `middle`, as wide each way as `edge` says
template <typename Edge>
void Blot(MeshData& mesh, const glm::vec3& middle, int sides, Edge edge)
{
    const auto put = [&](const glm::vec3& at, float amount)
    {
        MeshVertex vertex;
        vertex.position = at;
        vertex.normal = {0.0f, 1.0f, 0.0f};
        vertex.color = Stained(amount);
        mesh.vertices.push_back(vertex);
    };
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    put(middle, 0.92f);
    for (int s = 0; s < sides; ++s)
    {
        const float angle = glm::two_pi<float>() * static_cast<float>(s) / static_cast<float>(sides);
        const glm::vec3 way{std::cos(angle), 0.0f, std::sin(angle)};
        const float far = edge(angle, s);
        put(middle + way * (far * 0.86f), 1.0f);
        put(middle + way * far, 0.0f);
    }
    for (int s = 0; s < sides; ++s)
    {
        const uint32_t a = first + 1u + static_cast<uint32_t>(s) * 2u;
        const uint32_t b = first + 1u + static_cast<uint32_t>((s + 1) % sides) * 2u;
        mesh.indices.insert(mesh.indices.end(), {first, b, a, a, b, a + 1u, a + 1u, b, b + 1u});
    }
}

// A splash of it a metre across, flung toward +Z, and what fell round it
MeshData SplashShape(uint32_t seed)
{
    uint32_t state = seed * 2654435761u + 77u;
    const auto random = [&state]
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    };
    MeshData mesh;
    const float phase = random() * 6.0f;
    // Runs out of it, narrow and round at their ends, longer the way it was going
    struct Run
    {
        float angle;
        float far;
        float half;
    };
    std::array<Run, 9> runs{};
    for (Run& run : runs)
    {
        run.angle = random() * glm::two_pi<float>();
        const float onward = 0.5f + 0.5f * std::sin(run.angle);
        run.far = 0.15f + random() * (0.03f + 0.15f * onward);
        run.half = 0.008f + 0.013f * random();
    }
    Blot(mesh, glm::vec3(0.0f), 132,
         [&](float angle, int)
         {
             float out = 0.1f + 0.02f * std::sin(angle * 3.0f + phase) + 0.01f * std::sin(angle * 7.0f + phase * 2.0f) + 0.005f * std::sin(angle * 17.0f + phase);
             for (const Run& run : runs)
             {
                 const float off = std::remainder(angle - run.angle, glm::two_pi<float>());
                 const float across = std::abs(std::sin(off)) * run.far / run.half;
                 if (std::abs(off) < 1.2f && across < 1.0f)
                 {
                     out = std::max(out, run.far - run.half * (1.0f - std::sqrt(1.0f - across * across)));
                 }
                 // Flaring into the body of it
                 out += 0.02f * std::exp(-off * off * 60.0f);
             }
             return out;
         });
    for (int i = 0; i < 13; ++i)
    {
        const float angle = glm::half_pi<float>() + (random() + random() - 1.0f) * 1.7f;
        const float far = 0.2f + 0.3f * random();
        const float size = 0.006f + 0.026f * random() * random();
        // Drawn out along the way it was going
        Blot(mesh, glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * far, 13,
             [&](float way, int) { return size * (1.0f + 1.1f * std::pow(std::abs(std::cos(way - angle)), 3.0f)); });
    }
    return mesh;
}

MeshData DropShape()
{
    MeshData mesh;
    Blot(mesh, glm::vec3(0.0f), 20, [](float angle, int) { return 0.5f * (0.9f + 0.12f * std::sin(angle * 2.0f) + 0.05f * std::sin(angle * 5.0f + 1.0f)); });
    return mesh;
}

// What drips off something as it walks, a metre from end to end
MeshData DripsShape(uint32_t seed)
{
    uint32_t state = seed * 2654435761u + 131u;
    const auto random = [&state]
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    };
    MeshData mesh;
    for (int i = 0; i < 7; ++i)
    {
        const float size = 0.018f + 0.06f * random() * random();
        const float bend = random() * 6.0f;
        Blot(mesh, glm::vec3((random() + random() - 1.0f) * 0.22f, 0.0f, (random() - 0.5f) * 0.9f), 16,
             [&](float angle, int) { return size * (0.95f + 0.1f * std::sin(angle * 2.0f + bend) + 0.05f * std::sin(angle * 5.0f + bend)); });
    }
    return mesh;
}

// What runs out and lies, a metre across
MeshData PoolShape()
{
    MeshData mesh;
    const auto edge = [](float angle)
    { return 0.36f + 0.07f * std::sin(angle * 2.0f + 0.7f) + 0.045f * std::sin(angle * 3.0f + 2.0f) + 0.022f * std::sin(angle * 7.0f + 1.0f) + 0.012f * std::sin(angle * 13.0f); };
    constexpr int kSides = 128;
    constexpr int kRings = 7;
    for (int r = 0; r <= kRings; ++r)
    {
        // The last two close together, its edge
        const float out = r < kRings ? 0.96f * static_cast<float>(r) / (kRings - 1) : 1.0f;
        for (int s = 0; s < kSides; ++s)
        {
            const float angle = glm::two_pi<float>() * static_cast<float>(s) / kSides;
            MeshVertex vertex;
            vertex.position = glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * (edge(angle) * out);
            vertex.normal = {0.0f, 1.0f, 0.0f};
            vertex.color = Stained(r < kRings ? 1.0f : 0.0f);
            mesh.vertices.push_back(vertex);
        }
    }
    for (uint32_t r = 0; r < kRings; ++r)
    {
        for (uint32_t s = 0; s < kSides; ++s)
        {
            const uint32_t a = r * kSides + s;
            const uint32_t b = r * kSides + (s + 1) % kSides;
            mesh.indices.insert(mesh.indices.end(), {a, b, a + kSides, a + kSides, b, b + kSides});
        }
    }
    return mesh;
}

struct Struck
{
    const char* step;
    glm::vec3 colour;
    int sparks;
    int chips;
    float dust;
};
constexpr Struck kStruck[] = {
    {"concrete", {0.42f, 0.41f, 0.39f}, 2, 11, 0.55f}, {"stone", {0.36f, 0.34f, 0.31f}, 4, 11, 0.45f}, {"metal", {0.2f, 0.2f, 0.21f}, 16, 1, 0.2f},
    {"gravel", {0.31f, 0.28f, 0.25f}, 1, 14, 0.6f},    {"wood", {0.4f, 0.28f, 0.16f}, 0, 13, 0.25f},   {"snow", {0.85f, 0.88f, 0.92f}, 0, 6, 0.8f},
    {"sand", {0.56f, 0.46f, 0.31f}, 0, 7, 0.85f},      {"grass", {0.13f, 0.1f, 0.06f}, 0, 15, 0.45f},  {"dirt", {0.19f, 0.13f, 0.08f}, 0, 15, 0.6f},
    {"ice", {0.7f, 0.78f, 0.82f}, 0, 14, 0.35f},
};

constexpr size_t kMostStains = 150;
constexpr uint32_t kSplashes = 6;
constexpr uint32_t kDrips = 4;
} // namespace

glm::vec3 PredationGame::AirLight(const glm::vec3& at) const
{
    const Environment& air = m_scene.GetEnvironment();
    const bool under = m_map == MapChoice::Ship && OutpostStanding() ? UnderOutpostRoof(at, 0.0f) : m_facility.Built() ? m_facility.Indoors(at) : m_eyeOutdoors < 0.5f;
    glm::vec3 light = (air.ambientSky * 0.6f + air.ambientGround * 0.4f) * (under ? 0.45f : 1.0f);
    if (!under)
    {
        light += air.sunColor * std::max(air.sunIntensity, 0.0f) * 0.3f;
    }
    for (const PunctualLight& lamp : air.lights)
    {
        if (lamp.intensity <= 0.0f)
        {
            continue;
        }
        const glm::vec3 to = at - lamp.position;
        const float away = glm::length(to);
        if (away >= lamp.range)
        {
            continue;
        }
        float cone = 1.0f;
        if (lamp.outerAngle < 179.0f)
        {
            const float outer = std::cos(glm::radians(lamp.outerAngle));
            const float inner = std::cos(glm::radians(lamp.innerAngle));
            cone = glm::smoothstep(outer, std::max(inner, outer + 0.001f), glm::dot(to / std::max(away, 0.01f), glm::normalize(lamp.direction)));
        }
        const float end = 1.0f - away / lamp.range;
        light += lamp.color * (lamp.intensity * 0.3f * cone * end * end / (std::max(lamp.sourceRadius, 0.4f) + away * away));
    }
    return glm::min(light, glm::vec3(6.0f));
}

bool PredationGame::DroneNear(const glm::vec3& at) const
{
    constexpr float kReach = 0.45f;
    return (m_supportDrone.Active() && glm::distance(m_supportDrone.Position(), at) < kReach) ||
           std::any_of(m_remoteDrones.begin(), m_remoteDrones.end(), [&](const auto& each) { return glm::distance(each.second.Position(), at) < kReach; });
}

void PredationGame::PlayImpact(const Tracer& tracer)
{
    ShootStandingGlass(tracer.origin, tracer.to);
    if (!tracer.hit)
    {
        return;
    }
    const glm::vec3 way = glm::normalize(tracer.to - tracer.origin + glm::vec3(1.0e-5f));
    const glm::vec3 off = glm::length(tracer.normal) > 0.5f ? glm::normalize(tracer.normal) : -way;
    const PhysicsWorld& physics = m_app->GetPhysics();
    PlayNamed(tracer.surface ? "Weapons/impact_hard" : "Weapons/impact_flesh", tracer.to, tracer.surface ? 0.65f : 0.9f, 0.92f + 0.16f * Random01());
    if (!tracer.surface && DroneNear(tracer.to))
    {
        PlayNamed("Weapons/impact_hard", tracer.to, 0.7f, 1.2f);
        Burst(tracer.to, glm::normalize(off - way * 0.3f), 18, Particles::Sparks());
        return;
    }
    if (!tracer.surface)
    {
        Bleed(tracer.to, way, off);
        return;
    }
    // Nothing for a surface of no particular kind
    const char* named = physics.IsValid(tracer.body) ? Surfaces::StepName(physics.Tag(tracer.body)) : nullptr;
    const std::string step = named != nullptr ? named : "concrete";
    const Struck* struck = std::find_if(std::begin(kStruck), std::end(kStruck), [&](const Struck& each) { return step == each.step; });
    struck = struck == std::end(kStruck) ? kStruck : struck;
    const glm::vec3 at = tracer.to + off * 0.015f;
    // Back the way it glanced
    const glm::vec3 back = glm::normalize(off * 1.2f + (way - off * (2.0f * glm::dot(way, off))) * 0.5f);
    Burst(at, back, struck->sparks, Particles::Sparks());
    ParticleLook chips = Particles::Chips(struck->colour);
    if (step == "wood")
    {
        // Splinters
        chips.smear = 0.004f;
        chips.look = Sprite::Look::Chip;
    }
    Burst(at, back, struck->chips, chips);
    ParticleLook dust = Particles::Dust(struck->colour * 1.1f, struck->dust);
    Burst(at, off, 2, dust);
    dust.speed *= 3.0f;
    dust.endSize *= 0.6f;
    dust.life *= 0.6f;
    Burst(at, off, 2, dust);
}

void PredationGame::Bleed(const glm::vec3& at, const glm::vec3& way, const glm::vec3& off)
{
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    // Back out of the hole it made, and more of it out of the far side
    const glm::vec3 back = glm::normalize(off - way * 0.4f + up * 0.25f);
    m_particles.Lay(at, back, 0.34f + 0.2f * Random01(), Particles::Blood());
    m_particles.Lay(at + way * 0.1f, glm::normalize(way + up * 0.12f), 0.7f + 0.4f * Random01(), Particles::Blood());
    Burst(at + off * 0.03f, back, 3, Particles::BloodMist());
    Burst(at, back, 14, Particles::BloodDrops());
    Burst(at + way * 0.15f, glm::normalize(way + up * 0.3f), 22, Particles::BloodDrops());
    // On the wall behind it and the ground under it
    const PhysicsWorld& physics = m_app->GetPhysics();
    if (const RayHit wall = physics.RayCastStatic(at + way * 0.2f, glm::normalize(way + up * -0.08f), 2.6f))
    {
        Stain(wall.position, wall.normal, way, (0.65f + 0.6f * Random01()) * (1.0f - 0.2f * wall.distance), Splash::Splat);
    }
    if (const RayHit ground = physics.RayCastStatic(at + way * (0.2f + 0.5f * Random01()), {0.0f, -1.0f, 0.0f}, 3.0f); ground && Random01() < 0.8f)
    {
        Stain(ground.position, ground.normal, way, 0.4f + 0.45f * Random01(), Splash::Splat);
    }
}

void PredationGame::DisturbWildlife(float dt, float daylight, float storm)
{
    // What the fish keep away from
    std::vector<glm::vec4> threats;
    if (m_player.State().alive)
    {
        threats.emplace_back(m_player.State().position + glm::vec3(0.0f, 0.9f, 0.0f), 3.6f);
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        threats.emplace_back(remote.position + glm::vec3(0.0f, 0.9f, 0.0f), 3.6f);
    }
    if (m_supportDrone.Active())
    {
        threats.emplace_back(m_supportDrone.Position(), 1.8f);
    }
    for (const auto& [owner, drone] : m_remoteDrones)
    {
        threats.emplace_back(drone.Position(), 1.8f);
    }
    if (m_giant && m_giant->Kind() == GiantKind::Swimmer)
    {
        threats.emplace_back(m_giant->Head(), 16.0f);
        const std::vector<glm::vec3>& spine = m_giant->Spine();
        for (size_t k = 0; k < spine.size(); k += 4)
        {
            threats.emplace_back(spine[k], 8.0f);
        }
    }
    m_facility.UpdateWildlife(m_scene, m_app->GetMeshes(), m_campaign.clock, dt, m_renderEye, daylight, storm, m_shotsHeard, threats);
    std::vector<Wildlife::Struck> hit = m_facility.TakeWildlifeStruck();
    if (OutpostStanding())
    {
        // A ship coming down near them puts them up as a shot does
        std::vector<Wildlife::Shot> loud = m_shotsHeard;
        for (const OutpostLife::Blast& blast : m_outpostLife.Blasts())
        {
            if (blast.force > 0.3f)
            {
                loud.push_back({blast.at, blast.at + glm::vec3(0.0f, 1.0f, 0.0f)});
            }
        }
        m_outpostGround.UpdateWildlife(m_scene, m_app->GetMeshes(), m_campaign.clock, dt, m_renderEye, daylight, storm, loud, {});
        for (const Wildlife::Struck& struck : m_outpostGround.TakeWildlifeStruck())
        {
            hit.push_back(struck);
        }
    }
    for (const Wildlife::Struck& struck : hit)
    {
        if (struck.fish)
        {
            // A little blood hanging in the water, and a few scales
            ParticleLook blood = Particles::BloodMist();
            blood.life = 5.0f;
            blood.speed = 0.35f;
            blood.gravity = 0.0f;
            blood.size = struck.size * 0.2f;
            blood.endSize = struck.size * 1.3f;
            Burst(struck.at, struck.way, 3, blood);
            ParticleLook scales = Particles::Chips(struck.colour);
            scales.size = 0.006f;
            scales.endSize = 0.006f;
            scales.gravity = 0.3f;
            scales.drag = 4.0f;
            scales.life = 3.0f;
            Burst(struck.at, struck.way, 8, scales);
        }
        else
        {
            Burst(struck.at, struck.way, 16, Particles::Feathers(struck.colour, 0.012f + 0.016f * struck.size));
            Burst(struck.at, struck.way, 2, Particles::BloodMist());
        }
    }
}

void PredationGame::Stain(const glm::vec3& at, const glm::vec3& normal, const glm::vec3& way, float size, Splash kind)
{
    MeshLibrary& meshes = m_app->GetMeshes();
    if (m_stainShapes.empty())
    {
        for (uint32_t s = 0; s < kSplashes; ++s)
        {
            m_stainShapes.push_back(SplashShape(s + 1u));
        }
        m_stainShapes.push_back(DropShape());
        for (uint32_t s = 0; s < kDrips; ++s)
        {
            m_stainShapes.push_back(DripsShape(s + 1u));
        }
    }
    const size_t first = kind == Splash::Splat ? 0 : kind == Splash::Drop ? kSplashes : kSplashes + 1;
    const size_t many = kind == Splash::Splat ? kSplashes : kind == Splash::Drop ? 1 : kDrips;
    const MeshData& shape = m_stainShapes[first + static_cast<size_t>(Random01() * 0.999f * static_cast<float>(many))];
    // Its far end the way it was going
    const glm::vec3 out = glm::normalize(normal);
    const glm::quat face = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), out);
    const glm::vec3 local = glm::inverse(face) * way;
    const float spin = kind == Splash::Drop ? Random01() * glm::two_pi<float>() : std::atan2(local.x, local.z);
    const BulletHolePlacement placed = LayMark(shape, at, out, spin, size);
    if (m_stains.size() < kMostStains)
    {
        Material blood;
        blood.decal = true;
        const std::string name = "blood_" + std::to_string(m_stains.size());
        const MeshHandle mesh = meshes.Upload(placed.mesh, name);
        const Entity entity = m_scene.CreateMeshEntity("blood", Transform{}, mesh, blood);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->castsShadow = false;
            renderer->blocksSky = false;
        }
        m_stains.push_back({entity, mesh, 0.0f});
        m_nextStain = m_stains.size() - 1;
    }
    else
    {
        m_nextStain = (m_nextStain + 1) % m_stains.size();
        m_stains[m_nextStain].mesh = meshes.Replace(m_stains[m_nextStain].mesh, placed.mesh);
    }
    BloodStain& stain = m_stains[m_nextStain];
    stain.age = 0.0f;
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(stain.entity))
    {
        renderer->material.mark = {kind == Splash::Splat ? 1.0f : kind == Splash::Drop ? 2.0f : 3.0f, std::floor(Random01() * 97.0f), size, 0.0f};
        renderer->mesh = stain.mesh;
        renderer->visible = true;
    }
    if (Transform* transform = m_scene.GetTransform(stain.entity))
    {
        transform->position = placed.position;
        transform->rotation = placed.rotation;
    }
}

BulletHolePlacement PredationGame::LayMark(const MeshData& shape, const glm::vec3& at, const glm::vec3& out, float spin, float size) const
{
    if (!m_app->GetSceneRenderer().ThrowsMarks())
    {
        return ConformBulletHole(shape, m_app->GetPhysics(), at, out, spin, size);
    }
    BulletHolePlacement placed;
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    placed.rotation = (glm::dot(up, out) < -0.9999f ? glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)) : glm::rotation(up, out)) * glm::angleAxis(spin, up);
    placed.position = at;
    // Its bounds, for what is out of sight
    for (const glm::vec3& corner : {glm::vec3(-0.5f, -0.2f, -0.5f), glm::vec3(0.5f, 0.2f, -0.5f), glm::vec3(0.5f, -0.2f, 0.5f), glm::vec3(-0.5f, 0.2f, 0.5f)})
    {
        MeshVertex vertex;
        vertex.position = corner * size;
        vertex.normal = up;
        placed.mesh.vertices.push_back(vertex);
    }
    placed.mesh.indices = {0, 2, 1, 0, 3, 2};
    return placed;
}

void PredationGame::Pool(Corpse& corpse, const glm::vec3& at)
{
    const RayHit ground = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.3f, 0.0f), {0.0f, -1.0f, 0.0f}, 2.5f);
    if (!ground)
    {
        return;
    }
    if (m_poolShape.vertices.empty())
    {
        m_poolShape = PoolShape();
    }
    if (corpse.pools.empty() || glm::distance(corpse.pools.back().at, ground.position) > 1.2f)
    {
        corpse.pools.push_back({});
        corpse.pools.back().at = ground.position;
    }
    Corpse::Pool& pool = corpse.pools.back();
    ++pool.bites;
    pool.size = 0.7f + 1.3f * (1.0f - std::exp(-static_cast<float>(pool.bites) / 6.0f));
    const BulletHolePlacement placed = LayMark(m_poolShape, pool.at, glm::normalize(ground.normal), static_cast<float>(corpse.id) * 2.1f, pool.size);
    MeshLibrary& meshes = m_app->GetMeshes();
    Transform where;
    where.position = placed.position;
    where.rotation = placed.rotation;
    const float spread = pool.shown / pool.size;
    where.scale = {spread, 1.0f, spread};
    if (!pool.mesh.IsValid())
    {
        static int s_pools = 0;
        pool.mesh = meshes.Upload(placed.mesh, "corpse_pool_" + std::to_string(s_pools++));
        Material blood;
        blood.decal = true;
        pool.entity = m_scene.CreateMeshEntity("corpse_pool", where, pool.mesh, blood);
    }
    else
    {
        pool.mesh = meshes.Replace(pool.mesh, placed.mesh);
        if (Transform* transform = m_scene.GetTransform(pool.entity))
        {
            *transform = where;
        }
    }
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(pool.entity))
    {
        renderer->mesh = pool.mesh;
        renderer->material.mark = {4.0f, std::fmod(static_cast<float>(corpse.id) * 7.0f + static_cast<float>(corpse.pools.size()), 97.0f), std::max(pool.shown, 0.02f), pool.age};
        renderer->castsShadow = false;
        renderer->blocksSky = false;
    }
}

void PredationGame::ClearStains()
{
    for (const BloodStain& stain : m_stains)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(stain.entity))
        {
            renderer->visible = false;
        }
    }
}

void PredationGame::UpdateParticles(float dt)
{
    m_particles.Update(dt,
                       [this](const glm::vec3& at)
                       {
                           const RayHit ground = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.05f, 0.0f), {0.0f, -1.0f, 0.0f}, 40.0f);
                           return ground ? ground.position.y + 0.005f : -1.0e9f;
                       });
    for (BloodStain& stain : m_stains)
    {
        stain.age += dt;
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(stain.entity))
        {
            renderer->material.mark.w = stain.age;
        }
    }
    for (const glm::vec3& at : m_particles.TakeStains())
    {
        if (const RayHit ground = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.1f, 0.0f), {0.0f, -1.0f, 0.0f}, 0.4f); ground && Random01() < 0.4f)
        {
            Stain(ground.position, ground.normal, {0.0f, 0.0f, 1.0f}, 0.018f + 0.04f * Random01(), Splash::Drop);
        }
    }
}

void PredationGame::MuzzleSmoke(const glm::vec3& at, const glm::vec3& way)
{
    Burst(at + way * 0.06f, way, 2, Particles::GunSmoke());
}

void PredationGame::ShotSprites(std::vector<Sprite>& out) const
{
    // A flare's fire: a hard white heart, red tongues off it leaning up, and its glare
    const float clock = static_cast<float>(m_time);
    FlareEnds([&](const Transform& end, float strength)
    {
        const glm::vec3 along = end.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        for (int i = 0; i < 4; ++i)
        {
            const float own = static_cast<float>(i) * 2.4f;
            const float flicker = 0.75f + 0.25f * std::sin(clock * (23.0f + 5.0f * static_cast<float>(i)) + own);
            const glm::vec3 lean{std::sin(clock * 7.0f + own) * 0.28f, 0.0f, std::cos(clock * 6.1f + own * 1.7f) * 0.28f};
            Sprite tongue;
            tongue.look = Sprite::Look::Flame;
            tongue.along = glm::normalize(along * 0.8f + glm::vec3(0.0f, 0.6f, 0.0f) + lean);
            tongue.length = (0.1f + 0.05f * static_cast<float>(i % 2)) * flicker * (0.4f + 0.6f * strength);
            tongue.size = tongue.length * 0.6f;
            tongue.at = end.position + tongue.along * (tongue.length * 0.42f);
            tongue.frame = glm::fract(clock * 1.7f + static_cast<float>(i) * 0.27f);
            tongue.colour = {2.4f, 0.75f, 0.55f};
            tongue.alpha = 0.9f;
            out.push_back(tongue);
        }
        Sprite heart;
        heart.at = end.position + along * 0.01f;
        heart.size = 0.035f;
        heart.glow = 1.0f;
        heart.colour = glm::vec3(1.0f, 0.72f, 0.52f) * 2.6f * strength;
        heart.alpha = 0.9f;
        out.push_back(heart);
        Sprite glare = heart;
        glare.size = 0.3f;
        glare.colour = glm::vec3(1.0f, 0.24f, 0.12f) * 0.8f * strength;
        glare.alpha = 0.1f + 0.02f * std::sin(clock * 31.0f);
        out.push_back(glare);
    });

    // The gas alight at the barrel's end, for a frame or two
    const auto flash = [&](const PlayerBody& body)
    {
        const float strength = body.HasWeapon() ? body.MuzzleFlashStrength() : 0.0f;
        if (strength <= 0.004f)
        {
            return;
        }
        const glm::vec3 at = body.MuzzlePoint();
        // Under water the gas is out before it has burned
        if (Drowned(at))
        {
            return;
        }
        const glm::quat hold = body.WeaponRotation();
        const glm::vec3 along = hold * glm::vec3(0.0f, 0.0f, 1.0f);
        const float roll = body.MuzzleFlashRoll();
        const float seen = std::min(strength * 2.2f, 1.0f);
        Sprite ball;
        ball.look = Sprite::Look::Fireball;
        ball.at = at + along * 0.05f;
        ball.size = 0.2f + 0.08f * std::sin(roll * 5.0f);
        ball.frame = 0.06f + 0.16f * (1.0f - seen);
        ball.turn = roll;
        ball.colour = {1.5f, 1.35f, 1.2f};
        ball.alpha = seen;
        out.push_back(ball);
        for (int i = 0; i < 4; ++i)
        {
            // One long tongue ahead, the rest out of its sides
            const float round = roll + glm::two_pi<float>() * static_cast<float>(i) / 3.0f;
            const glm::vec3 side = hold * glm::vec3(std::cos(round), std::sin(round), 0.0f);
            const float vary = 0.75f + 0.5f * glm::fract(roll * (3.7f + static_cast<float>(i)));
            Sprite tongue;
            tongue.look = Sprite::Look::Flame;
            tongue.along = i == 0 ? along : glm::normalize(along * 0.75f + side);
            tongue.length = (i == 0 ? 0.42f : 0.2f) * vary * (0.6f + 0.4f * seen);
            tongue.size = tongue.length * (i == 0 ? 0.55f : 0.7f);
            tongue.at = at + tongue.along * (tongue.length * 0.4f);
            tongue.frame = glm::fract(roll * (1.3f + static_cast<float>(i)));
            tongue.colour = {1.3f, 1.15f, 1.0f};
            tongue.alpha = seen;
            out.push_back(tongue);
        }
        Sprite glow;
        glow.at = at + along * 0.04f;
        glow.size = 0.6f;
        glow.glow = 1.0f;
        glow.colour = glm::vec3(1.0f, 0.5f, 0.18f) * 1.1f;
        glow.alpha = 0.12f * seen;
        out.push_back(glow);
    };
    if (m_player.State().alive && !m_body.Tuning().scoped)
    {
        flash(m_body);
    }
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar != nullptr && avatar->built && avatar->state.alive)
        {
            flash(avatar->body);
        }
    }
    // The rounds on their way
    for (const Tracer& tracer : m_tracers)
    {
        const glm::vec3 travel = tracer.to - tracer.from;
        const float distance = glm::length(travel);
        const float head = tracer.age * kTracerSpeed;
        if (distance < 1.0e-3f || head >= distance)
        {
            continue;
        }
        const float tail = std::max(head - kTracerLength, 0.0f);
        Sprite streak;
        streak.look = Sprite::Look::Spark;
        streak.along = travel / distance;
        streak.length = head - tail;
        streak.at = tracer.from + streak.along * ((head + tail) * 0.5f);
        streak.size = 0.014f;
        streak.colour = glm::vec3(1.0f, 0.72f, 0.36f) * 7.0f;
        out.push_back(streak);
    }
}

} // namespace pred
