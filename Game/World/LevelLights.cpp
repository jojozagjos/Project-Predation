#include "Game/World/LevelLights.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/WorldObjects.h"

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{

// A number from 0 to 1 that is the same for the same seed and step on every machine.
float Hash01(uint32_t seed, int32_t step)
{
    uint32_t h = seed * 0x9E3779B1u ^ static_cast<uint32_t>(step) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu);
}

struct KindLook
{
    glm::vec3 color;
    float intensity;
    float range;
    float inner;
    float outer;
    float sourceRadius;
    glm::vec3 fittingSize;
    glm::vec3 housing; // the fitting's own colour
};

KindLook LookOf(LightKind kind)
{
    switch (kind)
    {
    case LightKind::Ceiling:
        // A strip light: cold, a little green, as old fluorescent tubes are. Thrown mostly down, as a
        // fitting with a reflector over it does: wide enough to wash the walls, but little of it sideways,
        // or the top of every wall beside a lamp -- the nearest thing to it, square on to it -- was the
        // brightest thing in the room, lit flat white right up to the ceiling.
        return {{0.86f, 0.95f, 1.0f}, 7.0f, 9.0f, 45.0f, 100.0f, 0.55f, {0.9f, 0.07f, 0.22f}, {0.55f, 0.56f, 0.58f}};
    case LightKind::Wall:
        // A caged bulb: warm and low, lighting a doorway rather than a room.
        return {{1.0f, 0.74f, 0.46f}, 4.0f, 6.5f, 70.0f, 125.0f, 0.3f, {0.22f, 0.26f, 0.14f}, {0.3f, 0.3f, 0.28f}};
    case LightKind::Emergency:
        return {{1.0f, 0.1f, 0.06f}, 7.0f, 11.0f, 180.0f, 180.0f, 0.25f, {0.18f, 0.12f, 0.18f}, {0.22f, 0.05f, 0.05f}};
    case LightKind::Flood:
        return {{0.95f, 0.97f, 1.0f}, 55.0f, 32.0f, 22.0f, 42.0f, 0.6f, {0.55f, 0.35f, 0.3f}, {0.25f, 0.26f, 0.27f}};
    case LightKind::Area:
        // As a floodlight, a little wider; only its lens drawn here, a flat panel the housing over it frames.
        return {{0.95f, 0.96f, 0.98f}, 55.0f, 32.0f, 30.0f, 55.0f, 0.4f, {0.46f, 0.03f, 0.24f}, {0.85f, 0.86f, 0.88f}};
    }
    return {{1.0f, 1.0f, 1.0f}, 6.0f, 8.0f, 180.0f, 180.0f, 0.4f, {0.3f, 0.3f, 0.3f}, {0.4f, 0.4f, 0.4f}};
}

// A part of a fitting into `mesh`: `part` moved to `at`.
void AppendPart(MeshData& mesh, MeshData part, const glm::vec3& at)
{
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (MeshVertex& vertex : part.vertices)
    {
        vertex.position += at;
        mesh.vertices.push_back(vertex);
    }
    for (const uint32_t index : part.indices)
    {
        mesh.indices.push_back(base + index);
    }
}

// A light's fitting, in two: what glows (lit by the light, LevelLights::Update) and what holds it, which does not -- in the fitting's
// own frame, its light thrown along -y, its back (the ceiling, the wall) towards +y, inside the box of `size` it always took.
// A ceiling's strip light: a lit diffuser in a steel frame, louvres across it. A caged bulb: the bulb in its wire cage on a plate.
// An emergency light: a red dome on its base. A floodlight: its lens in a finned body. A site lamp's lens, only that: its housing
// is the lamp head round it (SiteMap).
std::pair<MeshData, MeshData> FittingParts(LightKind kind, const glm::vec3& size)
{
    MeshData glow;
    MeshData housing;
    const float w = size.x;
    const float h = size.y;
    const float d = size.z;
    switch (kind)
    {
    case LightKind::Ceiling:
        AppendPart(housing, Primitives::Box({w + 0.06f, h * 0.7f, d + 0.06f}), {0.0f, h * 0.15f, 0.0f});
        AppendPart(glow, Primitives::Box({w, h * 0.3f, d}), {0.0f, -h * 0.32f, 0.0f});
        for (int i = 1; i < 6; ++i)
        {
            const float x = -w * 0.5f + w * static_cast<float>(i) / 6.0f;
            AppendPart(housing, Primitives::Box({0.012f, 0.012f, d}), {x, -h * 0.5f - 0.004f, 0.0f});
        }
        AppendPart(housing, Primitives::Box({w, 0.012f, 0.012f}), {0.0f, -h * 0.5f - 0.004f, 0.0f});
        break;
    case LightKind::Wall:
    {
        // (Its back plate against the wall, the cage out from it round the bulb.)
        AppendPart(housing, Primitives::Box({w * 0.7f, 0.03f, d * 0.9f}), {0.0f, h * 0.5f - 0.015f, 0.0f});
        AppendPart(glow, Primitives::Ellipsoid({w * 0.22f, h * 0.3f, w * 0.22f}, 14, 9), {0.0f, -0.01f, 0.0f});
        const float r = w * 0.32f;
        for (int i = 0; i < 6; ++i)
        {
            const float a = glm::two_pi<float>() * static_cast<float>(i) / 6.0f;
            AppendPart(housing, Primitives::Box({0.008f, h * 0.85f, 0.008f}), {std::cos(a) * r, 0.0f, std::sin(a) * r * 0.8f});
        }
        for (const float y : {-h * 0.42f, 0.0f})
        {
            AppendPart(housing, Primitives::Box({r * 2.0f, 0.01f, 0.01f}), {0.0f, y, -r * 0.8f});
            AppendPart(housing, Primitives::Box({r * 2.0f, 0.01f, 0.01f}), {0.0f, y, r * 0.8f});
            AppendPart(housing, Primitives::Box({0.01f, 0.01f, r * 1.6f}), {-r, y, 0.0f});
            AppendPart(housing, Primitives::Box({0.01f, 0.01f, r * 1.6f}), {r, y, 0.0f});
        }
        break;
    }
    case LightKind::Emergency:
        AppendPart(housing, Primitives::Box({w, h * 0.35f, d}), {0.0f, h * 0.32f, 0.0f});
        AppendPart(glow, Primitives::Ellipsoid({w * 0.38f, h * 0.5f, d * 0.38f}, 14, 9), {0.0f, -h * 0.1f, 0.0f});
        break;
    case LightKind::Flood:
        AppendPart(housing, Primitives::Box({w, h * 0.8f, d}), {0.0f, h * 0.1f, 0.0f});
        for (int i = 0; i < 5; ++i)
        {
            AppendPart(housing, Primitives::Box({0.015f, h * 0.25f, d * 0.9f}), {-w * 0.4f + w * 0.2f * static_cast<float>(i), h * 0.5f - h * 0.125f, 0.0f});
        }
        AppendPart(glow, Primitives::Box({w * 0.86f, 0.02f, d * 0.8f}), {0.0f, -h * 0.3f - 0.01f, 0.0f});
        break;
    case LightKind::Area:
        AppendPart(glow, Primitives::Box(size), glm::vec3(0.0f));
        break;
    }
    return {std::move(glow), std::move(housing)};
}

} // namespace

const char* LightKindName(LightKind kind)
{
    switch (kind)
    {
    case LightKind::Ceiling: return "ceiling";
    case LightKind::Wall: return "wall";
    case LightKind::Emergency: return "emergency";
    case LightKind::Flood: return "flood";
    case LightKind::Area: return "area";
    }
    return "?";
}

const char* LightMoodName(LightMood mood)
{
    switch (mood)
    {
    case LightMood::Steady: return "steady";
    case LightMood::Flicker: return "flicker";
    case LightMood::Failing: return "failing";
    case LightMood::Dead: return "dead";
    case LightMood::Pulse: return "pulse";
    }
    return "?";
}

float LevelLights::MoodLevel(LightMood mood, uint32_t seed, float time)
{
    switch (mood)
    {
    case LightMood::Steady:
        return 1.0f;
    case LightMood::Dead:
        return 0.0f;
    case LightMood::Pulse:
    {
        // A slow swell, never quite out, offset per light so a row of them does not breathe as one.
        const float phase = time / 1.7f + Hash01(seed, 0);
        const float wave = 0.5f + 0.5f * std::sin(phase * 6.2831853f);
        return 0.3f + 0.7f * wave * wave;
    }
    case LightMood::Flicker:
    {
        // Steady, and every several seconds a stutter: a third of a second or so of it catching and dropping. It dipped
        // about once a second and shimmered in between, which was too much to stand under; and then three times in four every seven
        // seconds, still too much (you, 2026-11-02): now and then, in a fortnight of seconds.
        constexpr float kEvery = 14.0f;
        const int32_t slot = static_cast<int32_t>(std::floor(time / kEvery));
        if (Hash01(seed + 5u, slot) > 0.4f)
        {
            return 1.0f; // not this time
        }
        const float start = Hash01(seed + 6u, slot) * (kEvery - 0.8f);
        const float length = 0.2f + 0.4f * Hash01(seed + 8u, slot);
        const float into = time - static_cast<float>(slot) * kEvery - start;
        if (into < 0.0f || into > length)
        {
            return 1.0f;
        }
        const int32_t step = static_cast<int32_t>(std::floor(time * 18.0f));
        return Hash01(seed, step) < 0.5f ? 0.15f + 0.35f * Hash01(seed + 1u, step) : 1.0f;
    }
    case LightMood::Failing:
    {
        // Off for a few seconds at a time; then back for a moment, stuttering, and gone again. The
        // time is cut into spans of uneven length, each either dark or a burst.
        const float span = 2.4f;
        const int32_t slot = static_cast<int32_t>(std::floor(time / span));
        const float into = time - static_cast<float>(slot) * span;
        const float burst = 0.35f + 0.9f * Hash01(seed, slot);
        if (Hash01(seed + 7u, slot) < 0.55f || into > burst)
        {
            return 0.0f;
        }
        const int32_t step = static_cast<int32_t>(std::floor(time * 24.0f));
        return Hash01(seed + 3u, step) < 0.45f ? 0.0f : 0.6f + 0.4f * Hash01(seed + 4u, step);
    }
    }
    return 1.0f;
}

int LevelLights::Add(Scene& scene, MeshLibrary& meshes, LightKind kind, LightMood mood, const glm::vec3& at,
                     const glm::vec3& direction, int circuit, uint32_t seed, float range)
{
    const KindLook look = LookOf(kind);
    Light light;
    light.kind = kind;
    light.mood = mood;
    light.direction = glm::length(direction) > 1e-4f ? glm::normalize(direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    light.color = look.color;
    light.intensity = look.intensity;
    light.range = range > 0.0f ? range : look.range;
    light.innerAngle = look.inner;
    light.outerAngle = look.outer;
    light.sourceRadius = look.sourceRadius;
    // (A site's lamps are out of doors: nothing round them to bounce their light back.)
    light.bounce = kind == LightKind::Area ? 0.0f : 0.05f;
    light.circuit = circuit;
    light.seed = seed != 0 ? seed : static_cast<uint32_t>(m_lights.size() * 2654435761u + 17u);
    light.glow = look.color * (kind == LightKind::Emergency ? 2.5f : 1.8f);
    // The light itself sits a hand's width in front of the fitting, so the fitting is not inside the
    // brightest part of its own light.
    light.position = at + light.direction * 0.12f;

    // The fitting: one mesh per kind, shared.
    const size_t which = static_cast<size_t>(kind);
    if (!m_fittingMeshes[which].IsValid())
    {
        // In two: what glows and what holds it (FittingParts).
        auto [glowing, holding] = FittingParts(kind, look.fittingSize);
        m_fittingMeshes[which] = meshes.Upload(glowing, std::string("light_fitting_") + LightKindName(kind));
        if (!holding.vertices.empty())
        {
            m_housingMeshes[which] = meshes.Upload(holding, std::string("light_housing_") + LightKindName(kind));
        }
    }
    Transform where;
    where.position = at;
    // Turned so its face is towards where it shines: its local -Y along the direction.
    const glm::vec3 down(0.0f, -1.0f, 0.0f);
    const float along = glm::dot(down, light.direction);
    if (along < 0.999f)
    {
        where.rotation = along < -0.999f ? glm::angleAxis(3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f))
                                         : glm::rotation(down, light.direction);
    }
    // What glows pale, lit by the light (Update); what holds it the fitting's own colour, a little darker, never lit.
    Material material = Material::Diffuse(glm::vec3(0.9f), 0.4f);
    material.emissive = light.glow;
    light.fitting = scene.CreateMeshEntity(std::string("light_") + LightKindName(kind), where,
                                           m_fittingMeshes[which], material);
    if (MeshRenderer* renderer = scene.GetMeshRenderer(light.fitting))
    {
        // A lamp does not shadow the room it lights.
        renderer->castsShadow = false;
    }
    if (m_housingMeshes[which].IsValid())
    {
        light.housing = scene.CreateMeshEntity(std::string("light_housing_") + LightKindName(kind), where, m_housingMeshes[which],
                                               Material::Diffuse(look.housing * 0.75f, 0.5f));
        if (MeshRenderer* renderer = scene.GetMeshRenderer(light.housing))
        {
            renderer->castsShadow = false;
            // A dark shell round the lamp, under its glow: past a few rooms off nobody sees it, and a building's lamps were
            // hundreds of draws each, seen through its windows from out on the site.
            renderer->drawDistance = 35.0f;
        }
    }
    m_lights.push_back(light);
    return static_cast<int>(m_lights.size()) - 1;
}

int LevelLights::AddLamp(const glm::vec3& at, const glm::vec3& direction, const glm::vec3& colour, float intensity, float range, float inner,
                         float outer, int circuit)
{
    Light light;
    light.kind = LightKind::Flood;
    light.direction = glm::length(direction) > 1e-4f ? glm::normalize(direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    light.position = at;
    light.color = colour;
    light.intensity = intensity;
    light.range = range;
    light.innerAngle = inner;
    light.outerAngle = outer;
    light.sourceRadius = 0.5f;
    light.circuit = circuit;
    light.seed = static_cast<uint32_t>(m_lights.size() * 2654435761u + 17u);
    m_lights.push_back(light);
    return static_cast<int>(m_lights.size()) - 1;
}

void LevelLights::Retune(int index, const glm::vec3& at, const glm::vec3& direction, const glm::vec3& colour, float intensity, float range, float inner,
                         float outer, int circuit)
{
    if (index < 0 || static_cast<size_t>(index) >= m_lights.size())
    {
        return;
    }
    Light& light = m_lights[static_cast<size_t>(index)];
    light.direction = glm::length(direction) > 1e-4f ? glm::normalize(direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    light.position = at;
    light.color = colour;
    light.intensity = intensity;
    light.range = range;
    light.innerAngle = inner;
    light.outerAngle = outer;
    light.circuit = circuit;
    // Its shadow was of where it was: none kept is any good now.
    ++m_generation;
}

void LevelLights::Refit(Scene& scene, int index, const glm::vec3& at, const glm::vec3& direction, float range, const glm::vec3& tint, float bright,
                        int circuit)
{
    if (index < 0 || static_cast<size_t>(index) >= m_lights.size())
    {
        return;
    }
    Light& light = m_lights[static_cast<size_t>(index)];
    const KindLook look = LookOf(light.kind);
    light.direction = glm::length(direction) > 1e-4f ? glm::normalize(direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    light.position = at + light.direction * 0.12f;
    light.color = look.color * tint;
    light.intensity = look.intensity * bright;
    light.range = range > 0.0f ? range : look.range;
    light.glow = light.color * (light.kind == LightKind::Emergency ? 2.5f : 1.8f);
    light.circuit = circuit;
    light.bounded = false;
    for (const Entity part : {light.fitting, light.housing})
    {
        if (Transform* transform = scene.GetTransform(part))
        {
            transform->position = at;
            const glm::vec3 down(0.0f, -1.0f, 0.0f);
            const float along = glm::dot(down, light.direction);
            transform->rotation = along > 0.999f  ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                                  : along < -0.999f ? glm::angleAxis(3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f))
                                                    : glm::rotation(down, light.direction);
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->visible = true;
        }
    }
    // Its shadow was of where it was: none kept is any good now.
    ++m_generation;
}

void LevelLights::Park(Scene& scene, int index, int circuit)
{
    if (index < 0 || static_cast<size_t>(index) >= m_lights.size())
    {
        return;
    }
    Light& light = m_lights[static_cast<size_t>(index)];
    light.circuit = circuit;
    for (const Entity part : {light.fitting, light.housing})
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->visible = false;
        }
    }
    ++m_generation;
}

void LevelLights::SetIntensity(int index, float intensity)
{
    if (index >= 0 && static_cast<size_t>(index) < m_lights.size())
    {
        m_lights[static_cast<size_t>(index)].intensity = intensity;
    }
}

void LevelLights::Clear(Scene& scene)
{
    for (const Light& light : m_lights)
    {
        if (light.housing.IsValid())
        {
            scene.Destroy(light.housing);
        }
        if (light.fitting.IsValid())
        {
            scene.Destroy(light.fitting);
        }
    }
    m_lights.clear();
    ++m_generation;
    m_unpowered.clear();
}

void LevelLights::RemoveFrom(Scene& scene, size_t first)
{
    for (size_t i = first; i < m_lights.size(); ++i)
    {
        if (m_lights[i].housing.IsValid())
        {
            scene.Destroy(m_lights[i].housing);
        }
        if (m_lights[i].fitting.IsValid())
        {
            scene.Destroy(m_lights[i].fitting);
        }
    }
    if (first < m_lights.size())
    {
        m_lights.resize(first);
        ++m_generation;
    }
}

int LevelLights::AddSpill(int source, const glm::vec3& at, const glm::vec3& direction, const glm::vec3& min,
                          const glm::vec3& max, float share)
{
    if (source < 0 || static_cast<size_t>(source) >= m_lights.size())
    {
        return -1;
    }
    Light spill = m_lights[static_cast<size_t>(source)];
    spill.fitting = Entity{};
    spill.housing = Entity{};
    spill.direction = glm::length(direction) > 1e-4f ? glm::normalize(direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    // Just through the doorway on the far side, not behind it: from behind, with a source as big as it
    // had, it lit the door and the wall round the doorway from inside them, and a shut door glowed.
    glm::vec3 flat{spill.direction.x, 0.0f, spill.direction.z};
    flat = glm::length(flat) > 1e-4f ? glm::normalize(flat) : glm::vec3(0.0f);
    spill.doorway = at;
    spill.position = at + flat * 0.35f;
    spill.spill = true;
    spill.parent = source;
    spill.intensity *= share;
    spill.range = std::min(spill.range, 5.5f);
    spill.innerAngle = 40.0f;
    spill.outerAngle = 85.0f;
    spill.sourceRadius = 0.12f;
    m_lights.push_back(spill);
    const int index = static_cast<int>(m_lights.size()) - 1;
    Bound(index, min, max);
    return index;
}

void LevelLights::Bound(int index, const glm::vec3& min, const glm::vec3& max)
{
    if (index < 0 || static_cast<size_t>(index) >= m_lights.size())
    {
        return;
    }
    Light& light = m_lights[static_cast<size_t>(index)];
    light.bounded = true;
    // A little bigger than asked: a wall face lying exactly on the edge of the box flickers in and out of
    // it from one pixel to the next, in stripes. Five centimetres is still well inside any wall.
    light.boundsMin = glm::min(min, max) - glm::vec3(m_boundsMargin);
    light.boundsMax = glm::max(min, max) + glm::vec3(m_boundsMargin);
}

void LevelLights::Place(Scene& scene, int index, const glm::vec3& at, const glm::vec3& direction)
{
    if (index < 0 || static_cast<size_t>(index) >= m_lights.size())
    {
        return;
    }
    Light& light = m_lights[static_cast<size_t>(index)];
    light.direction = glm::length(direction) > 1e-4f ? glm::normalize(direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    light.position = at + light.direction * 0.12f;
    light.moving = true;
    if (Transform* fitting = scene.GetTransform(light.fitting))
    {
        fitting->position = at;
        const glm::vec3 down(0.0f, -1.0f, 0.0f);
        const float along = glm::dot(down, light.direction);
        fitting->rotation = along > 0.999f  ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                            : along < -0.999f ? glm::angleAxis(3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f))
                                              : glm::rotation(down, light.direction);
    }
    if (Transform* housing = scene.GetTransform(light.housing))
    {
        if (const Transform* fitting = scene.GetTransform(light.fitting))
        {
            *housing = *fitting;
        }
    }
}

void LevelLights::SetPowered(int circuit, bool powered)
{
    const auto found = std::find(m_unpowered.begin(), m_unpowered.end(), circuit);
    if (powered && found != m_unpowered.end())
    {
        m_unpowered.erase(found);
    }
    else if (!powered && found == m_unpowered.end())
    {
        m_unpowered.push_back(circuit);
    }
}

bool LevelLights::Powered(int circuit) const
{
    return std::find(m_unpowered.begin(), m_unpowered.end(), circuit) == m_unpowered.end();
}

void LevelLights::Update(Scene& scene, float time)
{
    for (Light& light : m_lights)
    {
        // On a battery, an emergency light does not care about the circuit.
        const bool powered = light.kind == LightKind::Emergency || Powered(light.circuit);
        light.level = powered ? MoodLevel(light.mood, light.seed, time) : 0.0f;
        // Something creeping near it: the lamp stutters -- dropping nearly out in short irregular bursts, more often the nearer.
        if (light.level > 0.0f && m_disturbRadius > 0.0f)
        {
            float nearest = m_disturbRadius;
            for (const glm::vec3& at : m_disturb)
            {
                nearest = std::min(nearest, glm::distance(at, light.position));
            }
            if (nearest < m_disturbRadius)
            {
                const float closeness = 1.0f - nearest / m_disturbRadius;
                const float tick = std::floor(time * 16.0f);
                const float roll = std::fmod(std::sin(static_cast<float>(light.seed % 9973u) * 12.9898f + tick * 78.233f) * 43758.5453f, 1.0f);
                const float chance = 0.15f + 0.55f * closeness;
                if (std::abs(roll) < chance)
                {
                    light.level *= 0.08f + 0.3f * std::abs(std::sin(tick * 3.1f));
                }
            }
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(light.fitting))
        {
            renderer->material.emissive = light.glow * light.level;
        }
    }
}

int LevelLights::AddCopy(int source, const glm::vec3& min, const glm::vec3& max)
{
    if (source < 0 || static_cast<size_t>(source) >= m_lights.size())
    {
        return -1;
    }
    Light copy = m_lights[static_cast<size_t>(source)];
    copy.fitting = Entity{};
    copy.housing = Entity{};
    copy.parent = source;
    m_lights.push_back(copy);
    const int index = static_cast<int>(m_lights.size()) - 1;
    Bound(index, min, max);
    return index;
}

void LevelLights::UpdateDoorways(const WorldObjects& world)
{
    const std::vector<WorldObjects::Door>& doors = world.Doors();
    const bool recount = doors.size() != m_doorsSeen;
    m_doorsSeen = doors.size();
    for (Light& light : m_lights)
    {
        if (!light.spill)
        {
            continue;
        }
        if (recount || light.door == -2)
        {
            // The door whose panel, shut, has its middle nearest the middle of the doorway.
            light.door = -1;
            float nearest = 0.8f;
            for (size_t d = 0; d < doors.size(); ++d)
            {
                const WorldObjects::Door& door = doors[d];
                const glm::vec3 middle = door.hinge + glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f)) *
                                                          glm::vec3(door.panelOffset.x, 0.0f, door.panelOffset.z);
                const float gap = glm::length(glm::vec2(middle.x - light.doorway.x, middle.z - light.doorway.z));
                if (gap < nearest && std::abs(door.hinge.y - light.doorway.y) < 2.6f)
                {
                    nearest = gap;
                    light.door = static_cast<int>(d);
                }
            }
        }
        light.gate = 1.0f;
        if (light.door >= 0 && static_cast<size_t>(light.door) < doors.size())
        {
            const WorldObjects::Door& door = doors[static_cast<size_t>(light.door)];
            const float swing = std::abs(door.openYaw - door.closedYaw);
            light.gate = swing > 1e-3f ? std::clamp(std::abs(door.angle - door.closedYaw) / (swing * 0.6f), 0.0f, 1.0f) : 1.0f;
        }
    }
}

void LevelLights::Gather(std::vector<PunctualLight>& out) const
{
    for (const Light& light : m_lights)
    {
        // A failing or flickering lamp dark for the moment, its power on, is still gathered, giving no light: so it keeps its
        // shadow (LampShadows), and does not come back on without one. Left out, it gave its shadow's slot away each time it went
        // dark and came back lit as if nothing stood in its way -- through a shut door -- until its shadow was drawn again. (A
        // dead lamp, or one with no power, is out for good: not gathered.)
        const bool unsteady = light.mood == LightMood::Failing || light.mood == LightMood::Flicker;
        const bool darkForNow = unsteady && light.parent < 0 && !light.moving && (light.kind == LightKind::Emergency || Powered(light.circuit));
        if (light.level * light.gate <= 0.01f && !darkForNow)
        {
            continue;
        }
        PunctualLight punctual;
        punctual.position = light.position;
        punctual.direction = light.direction;
        punctual.color = light.color;
        punctual.intensity = light.intensity * light.level * light.gate * m_dim;
        punctual.range = light.range;
        punctual.innerAngle = light.innerAngle;
        punctual.outerAngle = light.outerAngle;
        punctual.sourceRadius = light.sourceRadius;
        punctual.bounce = light.bounce;
        punctual.bounded = light.bounded;
        punctual.boundsMin = light.boundsMin;
        punctual.boundsMax = light.boundsMax;
        // A lamp of its own has a shadow of its own; what stands in for part of one gives way to it.
        const auto keyOf = [this](size_t index) { return (m_generation << 12) + static_cast<uint32_t>(index) + 1u; };
        const size_t index = static_cast<size_t>(&light - m_lights.data());
        if (light.parent < 0 && !light.moving)
        {
            punctual.shadowKey = keyOf(index);
        }
        else
        {
            punctual.fallbackFor = keyOf(static_cast<size_t>(light.parent));
        }
        out.push_back(punctual);
    }
}

} // namespace pred
