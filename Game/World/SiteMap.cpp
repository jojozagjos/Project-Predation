#include "Game/World/SiteMap.h"

#include "Game/Creature/CreatureSkin.h"
#include "Game/World/CaveWorks.h"
#include "Game/World/SiteRoad.h"
#include "Game/World/Spoor.h"

#include "Game/Mission/Mission.h"
#include "Game/World/FacilityOutside.h"
#include "Game/World/Lettering.h"
#include "Game/World/Outpost.h"
#include "Game/World/OutpostAreas.h"
#include "Game/World/PropKit.h"

#include "Engine/Debug/FrameStats.h"
#include "Engine/Core/Loading.h"
#include "Engine/Core/ParallelFor.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Sdf.h"
#include "Engine/Render/MeshSimplify.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/SurfaceNets.h"
#include "Game/World/Cargo.h"
#include "Game/World/Foliage.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/ShipMap.h"
#include "Game/World/SeaFloor.h"
#include "Game/World/Meadow.h"
#include "Game/World/SiteScatter.h"
#include "Game/World/SiteStanding.h"
#include "Game/World/SiteStructures.h"
#include "Game/World/SiteTubes.h"
#include "Game/World/Surfaces.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <array>
#include <cmath>
#include <future>
#include <map>
#include <tuple>
#include <unordered_map>
#include <set>
#include <string>

namespace pred
{
namespace
{
using Kind = SitePlan::BlockKind;

// The ground, the rock round it and the boulders on it take the world's own colours (SiteMap::Look)
const Material kHullDebrisPlain = Material::Metal({0.27f, 0.28f, 0.3f}, 0.55f);
const Material kHullDebrisLightPlain = Material::Diffuse({0.56f, 0.56f, 0.54f}, 0.7f);
const Material kPadPlain = Material::Diffuse({0.3f, 0.3f, 0.29f}, 0.85f);
const Material kPipePlain = Material::Metal({0.34f, 0.35f, 0.36f}, 0.5f);
const Material kSupportPlain = Material::Metal({0.22f, 0.22f, 0.23f}, 0.6f);
const Material kTankPlain = Material::Diffuse({0.6f, 0.6f, 0.56f}, 0.55f);
const Material kPolePlain = Material::Metal({0.25f, 0.25f, 0.26f}, 0.55f);
// Freight containers come in the colours they always do, faded
const glm::vec3 kContainerColours[] = {{0.32f, 0.12f, 0.08f}, {0.1f, 0.18f, 0.27f}, {0.23f, 0.25f, 0.14f}, {0.36f, 0.35f, 0.33f}};

// On the sea's floor
constexpr float kSeabedLift = SitePlan::kSeabedLift;
constexpr float kPontoonHalf = 12.5f; // half that deck, each way
constexpr float kPontoonDeck = 6.0f; // the pad's deck over the sea, on its legs

const char* NameOf(Kind kind)
{
    switch (kind)
    {
    case Kind::Rock: return "site_rock";
    case Kind::Container: return "site_container";
    case Kind::Pad: return "site_pad";
    case Kind::PipeX:
    case Kind::PipeZ: return "site_pipe";
    case Kind::Support: return "site_support";
    case Kind::Elbow:
    case Kind::Collar: return "site_pipe_fitting";
    case Kind::Tank: return "site_tank";
    case Kind::Mast: return "site_mast";
    case Kind::Debris: return "site_debris";
    default: break; // What SiteStructures builds names itself
    }
    return "site";
}

LightMood MoodOf(FacilityLayout::LampMood mood)
{
    switch (mood)
    {
    case FacilityLayout::LampMood::Flicker: return LightMood::Flicker;
    case FacilityLayout::LampMood::Failing: return LightMood::Failing;
    case FacilityLayout::LampMood::Dead: return LightMood::Dead;
    case FacilityLayout::LampMood::Emergency: return LightMood::Pulse;
    case FacilityLayout::LampMood::Steady: break;
    }
    return LightMood::Steady;
}

uint32_t Mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u);
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return h;
}

// A colour for a vertex
uint32_t PaintVertex(const glm::vec3& c);

MeshData SockShape(const glm::vec3& pivot, float angle, float strength, float seconds)
{
    constexpr int kRings = 20; // four to each band
    constexpr int kSides = 16;
    constexpr float kLength = 2.3f;
    constexpr float kMouth = 0.3f;
    constexpr float kTail = 0.11f;
    constexpr float kArm = 0.42f;
    const float filled = std::clamp(strength, 0.0f, 1.0f);
    const glm::vec3 out{std::cos(angle), 0.0f, std::sin(angle)};
    const glm::vec3 side{-out.z, 0.0f, out.x};
    MeshData mesh;
    const auto add = [&](const glm::vec3& p, const glm::vec3& n, uint32_t colour, const glm::vec2& cloth = glm::vec2(0.0f))
    {
        MeshVertex v;
        v.position = p;
        v.normal = n;
        v.color = colour;
        v.uv = cloth;
        mesh.vertices.push_back(v);
        return static_cast<uint32_t>(mesh.vertices.size() - 1);
    };
    const uint32_t steel = PaintVertex(glm::vec3(0.16f, 0.17f, 0.18f));
    const glm::vec3 mouth = pivot + out * kArm - glm::vec3(0.0f, kMouth * 0.15f, 0.0f);
    // The spine of the sock
    std::vector<glm::vec3> spine(static_cast<size_t>(kRings + 1));
    std::vector<glm::vec3> along(static_cast<size_t>(kRings + 1));
    spine[0] = mouth;
    const float sag = glm::mix(1.45f, 0.06f, std::sqrt(filled));
    for (int i = 0; i <= kRings; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(kRings);
        const float down = sag * (0.15f + 0.85f * t * t) + 0.05f * filled * std::sin(seconds * 6.1f - t * 5.0f) * t;
        const float swing = (0.08f + 0.12f * (1.0f - filled)) * std::sin(seconds * 1.9f + t * 2.0f) * t + 0.06f * filled * std::sin(seconds * 8.3f - t * 7.0f) * t;
        const glm::vec3 way = glm::normalize(out * std::cos(down) * std::cos(swing) + side * std::sin(swing) - glm::vec3(0.0f, std::sin(down), 0.0f));
        along[static_cast<size_t>(i)] = way;
        if (i > 0)
        {
            spine[static_cast<size_t>(i)] = spine[static_cast<size_t>(i - 1)] + way * (kLength / static_cast<float>(kRings));
        }
    }
    // Its rings round the spine
    std::vector<glm::vec3> ring(static_cast<size_t>((kRings + 1) * kSides));
    std::vector<glm::vec3> normal(ring.size());
    for (int i = 0; i <= kRings; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(kRings);
        const glm::vec3 way = along[static_cast<size_t>(i)];
        const glm::vec3 u = glm::normalize(glm::cross(way, side));
        const glm::vec3 v = glm::normalize(glm::cross(u, way));
        const float ripple = i == 0 ? 1.0f : 1.0f + 0.06f * filled * std::sin(t * 11.0f - seconds * 10.0f);
        const float open = i == 0 ? 1.0f : glm::mix(0.35f, 1.0f, std::sqrt(filled));
        const float radius = glm::mix(kMouth, kTail, t) * ripple;
        for (int s = 0; s < kSides; ++s)
        {
            const float a = glm::two_pi<float>() * static_cast<float>(s) / static_cast<float>(kSides);
            const glm::vec3 radial = u * (std::cos(a) * radius * open) + v * (std::sin(a) * radius);
            ring[static_cast<size_t>(i * kSides + s)] = spine[static_cast<size_t>(i)] + radial;
            normal[static_cast<size_t>(i * kSides + s)] = glm::normalize(radial);
        }
    }
    // Its steel: a collar that turns on the pole, a hoop its mouth is sewn to, and four stays from the one to the other
    const auto bar = [&](const std::vector<glm::vec3>& line, float thick, bool closed)
    {
        constexpr uint32_t kRound = 6;
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        const size_t count = line.size();
        for (size_t i = 0; i < count; ++i)
        {
            const glm::vec3& before = line[i > 0 ? i - 1 : closed ? count - 1 : 0];
            const glm::vec3& after = line[i + 1 < count ? i + 1 : closed ? 0 : i];
            const glm::vec3 way = glm::normalize(after - before);
            const glm::vec3 u = glm::normalize(glm::cross(way, std::abs(way.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : out));
            const glm::vec3 w = glm::cross(way, u);
            for (uint32_t k = 0; k < kRound; ++k)
            {
                const float a = glm::two_pi<float>() * static_cast<float>(k) / static_cast<float>(kRound);
                const glm::vec3 n = u * std::cos(a) + w * std::sin(a);
                add(line[i] + n * thick, n, steel);
            }
        }
        const auto rings = static_cast<uint32_t>(count);
        for (uint32_t i = 0; i < (closed ? rings : rings - 1); ++i)
        {
            const uint32_t next = (i + 1) % rings;
            for (uint32_t k = 0; k < kRound; ++k)
            {
                const uint32_t n = (k + 1) % kRound;
                mesh.indices.insert(mesh.indices.end(), {base + i * kRound + k, base + i * kRound + n, base + next * kRound + k,
                                                         base + next * kRound + k, base + i * kRound + n, base + next * kRound + n});
            }
        }
    };
    const size_t steelFrom = mesh.indices.size();
    bar(std::vector<glm::vec3>(ring.begin(), ring.begin() + kSides), 0.016f, true);
    const glm::vec3 collar = pivot + glm::vec3(0.0f, -0.1f, 0.0f);
    for (const size_t s : {size_t{0}, size_t{4}, size_t{8}, size_t{12}})
    {
        const glm::vec3 from = collar + glm::vec3(0.0f, s == 0 ? -0.07f : s == 8 ? 0.07f : 0.0f, 0.0f) + out * 0.05f;
        bar({from, ring[s]}, 0.013f, false);
    }
    {
        // Round the pole, its two ends closed
        constexpr uint32_t kRound = 14;
        constexpr float kWide = 0.088f;
        constexpr float kHigh = 0.13f;
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        for (uint32_t k = 0; k < kRound; ++k)
        {
            const float a = glm::two_pi<float>() * static_cast<float>(k) / static_cast<float>(kRound);
            const glm::vec3 n = out * std::cos(a) + side * std::sin(a);
            add(collar + n * kWide - up * kHigh, n, steel);
            add(collar + n * kWide + up * kHigh, n, steel);
            add(collar + n * kWide - up * kHigh, -up, steel);
            add(collar + n * kWide + up * kHigh, up, steel);
        }
        const uint32_t under = add(collar - up * kHigh, -up, steel);
        const uint32_t over = add(collar + up * kHigh, up, steel);
        for (uint32_t k = 0; k < kRound; ++k)
        {
            const uint32_t p = base + k * 4;
            const uint32_t q = base + (k + 1) % kRound * 4;
            mesh.indices.insert(mesh.indices.end(), {p, p + 1, q, q, p + 1, q + 1, under, p + 2, q + 2, over, q + 3, p + 3});
        }
    }
    for (size_t i = steelFrom; i < mesh.indices.size(); i += 3)
    {
        // Wound to face the way its normals do
        const MeshVertex& a = mesh.vertices[mesh.indices[i]];
        const MeshVertex& b = mesh.vertices[mesh.indices[i + 1]];
        const MeshVertex& c = mesh.vertices[mesh.indices[i + 2]];
        if (glm::dot(glm::cross(b.position - a.position, c.position - a.position), a.normal + b.normal + c.normal) < 0.0f)
        {
            std::swap(mesh.indices[i + 1], mesh.indices[i + 2]);
        }
    }
    // Five bands, orange and white, each its own run of rings so the colours meet in a clean line, a dark hem round the mouth
    constexpr int kBand = kRings / 5;
    for (int band = 0; band < 5; ++band)
    {
        const uint32_t colour = PaintVertex(band % 2 == 0 ? glm::vec3(0.95f, 0.36f, 0.06f) : glm::vec3(0.93f));
        for (int face = 0; face < 2; ++face)
        {
            const float sign = face == 0 ? 1.0f : -1.0f;
            const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
            for (int i = band * kBand; i <= (band + 1) * kBand; ++i)
            {
                for (int s = 0; s <= kSides; ++s)
                {
                    const size_t at = static_cast<size_t>(i * kSides + s % kSides);
                    add(ring[at], normal[at] * sign, colour, {static_cast<float>(s) / static_cast<float>(kSides), static_cast<float>(i) / static_cast<float>(kRings) * 1.8f});
                }
            }
            for (int i = 0; i < kBand; ++i)
            {
                for (int s = 0; s < kSides; ++s)
                {
                    const uint32_t a = base + static_cast<uint32_t>(i * (kSides + 1) + s);
                    const uint32_t b = a + 1;
                    const uint32_t c = a + kSides + 1;
                    const uint32_t d = b + kSides + 1;
                    if (face == 0)
                    {
                        mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
                    }
                    else
                    {
                        mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
                    }
                }
            }
        }
    }
    return mesh;
}

uint32_t PaintVertex(const glm::vec3& c)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (255u << 24);
}

// A flat four-cornered face onto a mesh, wound to face `facing`, lit as flat
void AddQuad(MeshData& mesh, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, const glm::vec3& facing)
{
    glm::vec3 normal = glm::cross(b - a, c - a);
    const float length = glm::length(normal);
    if (length < 1.0e-8f)
    {
        return;
    }
    normal /= length;
    const bool flip = glm::dot(normal, facing) < 0.0f;
    if (flip)
    {
        normal = -normal;
    }
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 u = glm::normalize(b - a);
    const glm::vec3 v = glm::cross(normal, u);
    for (const glm::vec3& p : {a, b, c, d})
    {
        MeshVertex vertex;
        vertex.position = p;
        vertex.normal = normal;
        vertex.uv = {glm::dot(p - a, u), glm::dot(p - a, v)};
        vertex.color = PaintVertex(glm::vec3(1.0f));
        mesh.vertices.push_back(vertex);
    }
    if (flip)
    {
        mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
    }
    else
    {
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
}

// 0 to 1 from a few numbers, the same everywhere
float Hash01(uint32_t a, uint32_t b, uint32_t c)
{
    return static_cast<float>(Mix(Mix(a, b), c) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

// A stone about a unit across: worn round, with a broken face or two. `fine` for one big enough to look at
MeshData Pebble(uint32_t seed, bool fine)
{
    const auto r = [&](uint32_t n, float low, float high) { return low + (high - low) * Hash01(seed, n, 0x9EBBu); };
    constexpr float kGolden = 1.618034f;
    std::vector<glm::vec3> points{{-1, kGolden, 0}, {1, kGolden, 0}, {-1, -kGolden, 0}, {1, -kGolden, 0}, {0, -1, kGolden}, {0, 1, kGolden},
                                  {0, -1, -kGolden}, {0, 1, -kGolden}, {kGolden, 0, -1}, {kGolden, 0, 1}, {-kGolden, 0, -1}, {-kGolden, 0, 1}};
    std::vector<uint32_t> faces{0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                                3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    if (fine)
    {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> halves;
        const auto half = [&](uint32_t a, uint32_t b)
        {
            const auto [found, fresh] = halves.try_emplace({std::min(a, b), std::max(a, b)}, static_cast<uint32_t>(points.size()));
            if (fresh)
            {
                points.push_back(points[a] + points[b]);
            }
            return found->second;
        };
        std::vector<uint32_t> split;
        for (size_t f = 0; f + 2 < faces.size(); f += 3)
        {
            const uint32_t a = faces[f];
            const uint32_t b = faces[f + 1];
            const uint32_t c = faces[f + 2];
            const uint32_t ab = half(a, b);
            const uint32_t bc = half(b, c);
            const uint32_t ca = half(c, a);
            split.insert(split.end(), {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca});
        }
        faces = std::move(split);
    }
    const glm::vec3 across{r(1, 0.42f, 0.55f), r(2, 0.22f, 0.38f), r(3, 0.32f, 0.5f)};
    std::array<glm::vec4, 4> broken;
    for (uint32_t k = 0; k < broken.size(); ++k)
    {
        const float a = r(10 + k, 0.0f, glm::two_pi<float>());
        const float up = r(20 + k, -0.2f, 0.9f);
        broken[k] = glm::vec4(glm::normalize(glm::vec3(std::cos(a), up, std::sin(a))), r(30 + k, 0.62f, 0.95f));
    }
    MeshData mesh;
    for (uint32_t k = 0; k < points.size(); ++k)
    {
        glm::vec3 at = glm::normalize(points[k]) * r(40 + k, 0.92f, 1.06f);
        for (const glm::vec4& face : broken)
        {
            const float past = glm::dot(at, glm::vec3(face)) - face.w;
            at -= glm::vec3(face) * std::max(past, 0.0f);
        }
        MeshVertex vertex;
        vertex.position = at * across;
        vertex.normal = glm::vec3(0.0f);
        vertex.uv = {vertex.position.x, vertex.position.z};
        mesh.vertices.push_back(vertex);
    }
    for (size_t f = 0; f + 2 < faces.size(); f += 3)
    {
        const glm::vec3 a = mesh.vertices[faces[f]].position;
        const glm::vec3 out = glm::cross(mesh.vertices[faces[f + 1]].position - a, mesh.vertices[faces[f + 2]].position - a);
        for (size_t c = 0; c < 3; ++c)
        {
            mesh.vertices[faces[f + c]].normal += out;
        }
    }
    for (MeshVertex& vertex : mesh.vertices)
    {
        vertex.normal = glm::normalize(vertex.normal);
    }
    mesh.indices = std::move(faces);
    return mesh;
}

void Append(WorldObjects::Placements& into, const WorldObjects::Placements& from)
{
    const int shift = static_cast<int>(into.doors.size());
    for (WorldObjects::PlacedDoor door : from.doors)
    {
        if (door.partner >= 0)
        {
            door.partner += shift;
        }
        into.doors.push_back(door);
    }
    into.lockers.insert(into.lockers.end(), from.lockers.begin(), from.lockers.end());
    into.ammoCrates.insert(into.ammoCrates.end(), from.ammoCrates.begin(), from.ammoCrates.end());
    into.items.insert(into.items.end(), from.items.begin(), from.items.end());
}

struct TunnelLamp
{
    glm::vec3 at{0.0f};
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};
    glm::vec3 direction{0.0f, -1.0f, 0.0f};
    bool wall = false;
};

// Whether a world grows grass, and the colour of its ground grown over far off
bool Grassy(const SiteMap::Look& look)
{
    return look.biome == "jungle" || look.biome == "temperate" || look.biome == "oceanic";
}
glm::vec3 Growing(const SiteMap::Look& look)
{
    return glm::mix(look.ground, look.biome == "jungle" ? glm::vec3(0.05f, 0.13f, 0.03f) : glm::vec3(0.08f, 0.16f, 0.04f), 0.65f);
}

MeshData RoofSnow(const FacilityLayout& building, float deep, uint32_t seed)
{
    MeshData mesh;
    constexpr float kCell = FacilityLayout::kCell;
    constexpr int kSteps = 6;
    const glm::vec2 origin{building.origin.x, building.origin.z};
    const auto roof = [&](int x, int z) { return building.Height(x, z); };
    const auto margin = [&](int h, int beside)
    {
        return beside == h ? 0.0f : beside < h ? FacilitySpec::kHalfWall + 0.01f : FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall + 0.01f;
    };
    const glm::ivec2 steps[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    const auto fromWall = [&](glm::vec2 p, int h)
    {
        const glm::vec2 local = (p - origin) / kCell;
        const int cx = static_cast<int>(std::floor(local.x));
        const int cz = static_cast<int>(std::floor(local.y));
        float nearest = 2.0f;
        for (int dz = -1; dz <= 1; ++dz)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                const int x = cx + dx;
                const int z = cz + dz;
                if (roof(x, z) != h)
                {
                    continue;
                }
                const glm::vec2 lo = origin + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * kCell;
                for (int e = 0; e < 4; ++e)
                {
                    const int beside = roof(x + steps[e].x, z + steps[e].y);
                    if (beside == h)
                    {
                        continue;
                    }
                    const float line = e == 0 ? lo.x : e == 1 ? lo.x + kCell : e == 2 ? lo.y : lo.y + kCell;
                    const float along = e < 2 ? p.y : p.x;
                    const float a = e < 2 ? lo.y : lo.x;
                    const float off = std::max(std::max(a - along, along - (a + kCell)), 0.0f);
                    const float across = std::abs((e < 2 ? p.x : p.y) - line) - margin(h, beside);
                    nearest = std::min(nearest, std::sqrt(off * off + std::max(across, 0.0f) * std::max(across, 0.0f)));
                }
            }
        }
        return nearest;
    };
    // Uneven: a value every metre and a half, eased between
    const auto uneven = [&](glm::vec2 p)
    {
        const glm::vec2 q = p / 1.5f + glm::vec2(4096.0f);
        const auto ix = static_cast<uint32_t>(q.x);
        const auto iz = static_cast<uint32_t>(q.y);
        const float fx = glm::smoothstep(0.0f, 1.0f, q.x - std::floor(q.x));
        const float fz = glm::smoothstep(0.0f, 1.0f, q.y - std::floor(q.y));
        const auto at = [&](uint32_t i, uint32_t k) { return Hash01(seed, i, k); };
        return glm::mix(glm::mix(at(ix, iz), at(ix + 1u, iz), fx), glm::mix(at(ix, iz + 1u), at(ix + 1u, iz + 1u), fx), fz);
    };
    const auto height = [&](glm::vec2 p, int h)
    {
        const float drift = 1.0f - glm::smoothstep(0.0f, 2.0f, fromWall(p, h));
        // Never over the parapet
        return std::min(deep * (0.55f + 0.45f * uneven(p)) + deep * 1.1f * drift * drift, FacilitySpec::kParapet - 0.15f);
    };
    for (int z = 0; z < building.depth; ++z)
    {
        for (int x = 0; x < building.width; ++x)
        {
            const int h = roof(x, z);
            // Not a buried part's roof
            if (h <= building.ground)
            {
                continue;
            }
            const float top = building.origin.y + static_cast<float>(h) * FacilityLayout::kStorey;
            const glm::vec2 lo = origin + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * kCell +
                                 glm::vec2(margin(h, roof(x - 1, z)), margin(h, roof(x, z - 1)));
            const glm::vec2 hi = origin + glm::vec2(static_cast<float>(x + 1), static_cast<float>(z + 1)) * kCell -
                                 glm::vec2(margin(h, roof(x + 1, z)), margin(h, roof(x, z + 1)));
            const auto base = static_cast<uint32_t>(mesh.vertices.size());
            for (int k = 0; k <= kSteps; ++k)
            {
                for (int i = 0; i <= kSteps; ++i)
                {
                    const glm::vec2 p = glm::mix(lo, hi, glm::vec2(static_cast<float>(i), static_cast<float>(k)) / static_cast<float>(kSteps));
                    MeshVertex vertex;
                    vertex.position = {p.x, top + height(p, h), p.y};
                    const float e = 0.2f;
                    const float dx = height(p + glm::vec2(e, 0.0f), h) - height(p - glm::vec2(e, 0.0f), h);
                    const float dz = height(p + glm::vec2(0.0f, e), h) - height(p - glm::vec2(0.0f, e), h);
                    vertex.normal = glm::normalize(glm::vec3(-dx, 2.0f * e, -dz));
                    vertex.uv = p;
                    mesh.vertices.push_back(vertex);
                }
            }
            for (int k = 0; k < kSteps; ++k)
            {
                for (int i = 0; i < kSteps; ++i)
                {
                    const uint32_t a = base + static_cast<uint32_t>(k * (kSteps + 1) + i);
                    const uint32_t c = a + static_cast<uint32_t>(kSteps + 1);
                    mesh.indices.insert(mesh.indices.end(), {a, c, a + 1, a + 1, c, c + 1});
                }
            }
        }
    }
    return mesh;
}

// Sets a building into a hillside if it can be (FacilityLayout::Bank)
bool SetIntoHillside(SitePlan& plan, size_t index, uint32_t roll)
{
    FacilityLayout& building = plan.buildings[index];
    glm::vec2 min;
    glm::vec2 max;
    SitePlan::Footprint(building, 0.0f, min, max);
    constexpr float kCell = FacilityLayout::kCell;
    for (int k = 0; k < 4; ++k)
    {
        const int side = static_cast<int>(((roll >> 8) + static_cast<uint32_t>(k)) % 4u);
        const int across = side < 2 ? building.depth : building.width;
        const int deep = side < 2 ? building.width : building.depth;
        const auto cell = [&](int along, int in)
        {
            return side == 0 ? glm::ivec2(in, along) : side == 1 ? glm::ivec2(building.width - 1 - in, along) : side == 2 ? glm::ivec2(along, in)
                                                                                                                     : glm::ivec2(along, building.depth - 1 - in);
        };
        int lowest = building.floors;
        for (int i = 0; i < across; ++i)
        {
            const glm::ivec2 c = cell(i, 0);
            lowest = std::min(lowest, building.Height(c.x, c.y));
        }
        if (lowest <= building.ground)
        {
            continue;
        }
        FacilityLayout::Bank bank;
        bank.side = side;
        bank.height = lowest - building.ground >= 2 ? FacilityLayout::kStorey + 0.35f : FacilityLayout::kStorey - 0.55f;
        bank.run = bank.height * (2.0f + 0.15f * static_cast<float>((roll >> 16) % 4u));
        bank.hold = static_cast<float>(deep) * kCell * (0.2f + 0.05f * static_cast<float>((roll >> 20) % 4u));
        bool open = true;
        for (const FacilityLayout::Exit& exit : building.exits)
        {
            if (exit.side == side)
            {
                open = false;
                break;
            }
            if (exit.side / 2 != side / 2)
            {
                const glm::vec2 mid = glm::vec2(building.origin.x, building.origin.z) + (glm::vec2(exit.cell) + 0.5f) * kCell;
                const float forward = side == 0 ? mid.x - min.x : side == 1 ? max.x - mid.x : side == 2 ? mid.y - min.y : max.y - mid.y;
                bank.hold = std::min(bank.hold, forward - bank.run - 2.0f);
            }
        }
        if (!open || bank.hold < 0.0f)
        {
            continue;
        }
        for (int in = 0; open && static_cast<float>(in) * kCell < bank.hold + bank.run; ++in)
        {
            for (const int along : {0, across - 1})
            {
                const glm::ivec2 c = cell(along, in);
                open = open && building.Height(c.x, c.y) > building.ground;
            }
        }
        // Where the land rises
        glm::vec2 lo = min - glm::vec2(12.0f);
        glm::vec2 hi = max + glm::vec2(12.0f);
        const float reach = bank.hold + bank.run + 4.0f;
        switch (side)
        {
        case 0: lo.x = min.x - 30.0f; hi.x = min.x + reach; break;
        case 1: hi.x = max.x + 30.0f; lo.x = max.x - reach; break;
        case 2: lo.y = min.y - 30.0f; hi.y = min.y + reach; break;
        default: hi.y = max.y + 30.0f; lo.y = max.y - reach; break;
        }
        const auto in = [&](glm::vec2 a, glm::vec2 b) { return a.x < hi.x && b.x > lo.x && a.y < hi.y && b.y > lo.y; };
        for (size_t b = 0; open && b < plan.buildings.size(); ++b)
        {
            glm::vec2 a0;
            glm::vec2 a1;
            SitePlan::Footprint(plan.buildings[b], 2.0f, a0, a1);
            open = b == index || !in(a0, a1);
        }
        for (const SitePlan::Block& block : plan.blocks)
        {
            const float half = std::max(block.size.x, block.size.z) * 0.5f;
            const glm::vec2 at{block.centre.x, block.centre.z};
            open = open && !in(at - glm::vec2(half), at + glm::vec2(half));
        }
        for (const glm::vec3& at : {plan.landing, plan.rampFoot.position})
        {
            open = open && !in(glm::vec2(at.x, at.z) - glm::vec2(8.0f), glm::vec2(at.x, at.z) + glm::vec2(8.0f));
        }
        if (open)
        {
            building.bank = bank;
            return true;
        }
    }
    return false;
}

// A building raised on stilts (SiteMap::m_stilts)
void BuildSeaLadder(const glm::vec3& foot, const glm::vec3& out, float down, MapBuilder& builder, const Material& steel, std::vector<Ladder>& ladders)
{
    constexpr float kStile = 0.27f;
    constexpr float kHead = 0.85f;
    const glm::vec3 across{-out.z, 0.0f, out.x};
    for (const float s : {-kStile, kStile})
    {
        Transform stile;
        stile.position = foot + across * s + out * Ladder::kRungOut + glm::vec3(0.0f, (down - kHead) * 0.5f, 0.0f);
        builder.AddMesh("site_pontoon_ladder", stile, Primitives::Cylinder(0.026f, down - kHead, 12), steel, false);
    }
    Transform head;
    head.position = foot + glm::vec3(0.0f, down, 0.0f);
    head.rotation = glm::angleAxis(std::atan2(-out.x, -out.z), glm::vec3(0.0f, 1.0f, 0.0f));
    for (const PropKit::Part& part : PropKit::Find("sea_ladder_head"))
    {
        builder.AddMesh("site_pontoon_ladder", head, part.mesh, steel, false);
    }
    for (float y = Ladder::kRungSpacing; y < down; y += Ladder::kRungSpacing)
    {
        Transform rung;
        rung.position = foot + out * Ladder::kRungOut + glm::vec3(0.0f, y, 0.0f);
        rung.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), across);
        builder.AddMesh("site_pontoon_ladder", rung, Primitives::Cylinder(0.018f, kStile * 2.0f, 8), steel, false);
    }
    Ladder ladder;
    ladder.foot = foot;
    ladder.out = out;
    ladder.height = down;
    ladder.width = kStile * 2.0f + 0.05f;
    ladders.push_back(ladder);
}

// The pad of a site on the sea's floor
struct PontoonLamp
{
    glm::vec3 at;
    glm::vec3 direction;
    bool beacon;
};
void BuildPontoon(const glm::vec3& middle, const glm::vec2& along, float deckTop, float level, float bottom, MapBuilder& builder, const Material& deck,
                  const Material& floats, const Material& steel, const Material& hazard, std::vector<Ladder>& ladders, std::vector<PontoonLamp>& lamps,
                  std::vector<glm::vec3>& posts)
{
    constexpr float kHalf = kPontoonHalf;
    const glm::vec3 fwd = glm::normalize(glm::vec3(along.x, 0.0f, along.y));
    const glm::vec3 right{-fwd.z, 0.0f, fwd.x};
    const glm::quat turn = glm::angleAxis(std::atan2(fwd.x, fwd.z), glm::vec3(0.0f, 1.0f, 0.0f));
    // A point in its own terms
    const auto at = [&](float x, float y, float z) { return glm::vec3(middle.x, deckTop, middle.z) + right * x + fwd * z + glm::vec3(0.0f, y, 0.0f); };
    const auto box = [&](const char* name, glm::vec3 lo, glm::vec3 hi, const Material& material, bool felt)
    {
        Transform where;
        where.position = at((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f);
        where.rotation = turn;
        const glm::vec3 size = glm::abs(hi - lo);
        if (felt)
        {
            builder.AddBox(name, where, size, material);
        }
        else
        {
            builder.AddMesh(name, where, Primitives::Box(size), material, false);
        }
    };
    // The deck: plate over a frame of beams
    box("site_pontoon_deck", {-kHalf, -0.25f, -kHalf}, {kHalf, 0.0f, kHalf}, deck, true);
    for (const float z : {-kHalf + 0.3f, -9.0f, -3.0f, 3.0f, 9.0f, kHalf - 0.3f})
    {
        box("site_pontoon_beam", {-kHalf + 0.2f, -0.75f, z - 0.15f}, {kHalf - 0.2f, -0.25f, z + 0.15f}, steel, false);
    }
    for (const float x : {-kHalf + 0.36f, -9.0f, 9.0f, kHalf - 0.36f})
    {
        box("site_pontoon_beam", {x - 0.15f, -0.65f, -kHalf + 0.5f}, {x + 0.15f, -0.24f, kHalf - 0.5f}, steel, false);
    }
    for (int side = 0; side < 4; ++side)
    {
        for (float s = -kHalf; s < kHalf - 0.01f; s += 1.0f)
        {
            if (static_cast<int>(std::floor(s)) % 2 != 0)
            {
                continue;
            }
            const float e0 = kHalf - 0.45f;
            const glm::vec3 lo = side < 2 ? glm::vec3((side == 0 ? -1.0f : 1.0f) * e0, 0.0f, s) : glm::vec3(s, 0.0f, (side == 2 ? -1.0f : 1.0f) * e0);
            const glm::vec3 hi = side < 2 ? glm::vec3((side == 0 ? -1.0f : 1.0f) * kHalf, 0.006f, s + 1.0f) : glm::vec3(s + 1.0f, 0.006f, (side == 2 ? -1.0f : 1.0f) * kHalf);
            box("site_pontoon_stripe", lo, hi, hazard, false);
        }
    }
    for (const glm::vec4& strip : {glm::vec4(-8.0f, -8.0f, 8.0f, -7.75f), glm::vec4(-8.0f, 7.75f, 8.0f, 8.0f), glm::vec4(-8.0f, -7.75f, -7.75f, 7.75f),
                                   glm::vec4(7.75f, -7.75f, 8.0f, 7.75f)})
    {
        box("site_pontoon_mark", {strip.x, 0.0f, strip.y}, {strip.z, 0.005f, strip.w}, hazard, false);
    }
    for (const float x : {-9.0f, 9.0f})
    {
        for (const float z : {-9.0f, 9.0f})
        {
            // Up to the underside of the deck, a head on it under the plate
            constexpr float kUnder = 0.24f;
            const float tall = deckTop - kUnder - bottom;
            Transform leg;
            leg.position = at(x, (bottom - deckTop - kUnder) * 0.5f, z);
            Transform head;
            head.position = at(x, -kUnder - 0.02f - 0.08f, z);
            builder.AddMesh("site_pontoon_float", head, Primitives::Cylinder(1.05f, 0.16f, 48), steel, false);
            builder.AddMesh("site_pontoon_float", leg, Primitives::Cylinder(0.75f, tall, 48), floats, true);
            // A wider collar where the sea rises and falls on it
            Transform collar;
            collar.position = at(x, level - deckTop, z);
            builder.AddMesh("site_pontoon_float", collar, Primitives::Cylinder(0.9f, 3.2f, 48), floats, false);
            posts.emplace_back(collar.position.x, collar.position.z, 0.9f);
        }
    }
    for (const float y : {-1.2f, level + 1.6f - deckTop, level - 4.0f - deckTop})
    {
        if (y < bottom - deckTop + 0.5f)
        {
            continue;
        }
        for (const float s : {-9.0f, 9.0f})
        {
            box("site_pontoon_brace", {-9.0f, y - 0.2f, s - 0.2f}, {9.0f, y + 0.2f, s + 0.2f}, steel, y > level - deckTop);
            box("site_pontoon_brace", {s - 0.2f, y - 0.2f, -9.0f}, {s + 0.2f, y + 0.2f, 9.0f}, steel, y > level - deckTop);
        }
    }
    // The ladders up out of the water
    struct Way
    {
        glm::vec3 edge;
        glm::vec3 out;  // outwards, in its own terms
    };
    const Way ways[3] = {{{-kHalf, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}}, {{kHalf, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, {{0.0f, 0.0f, -kHalf}, {0.0f, 0.0f, -1.0f}}};
    const float down = deckTop - (level - 2.2f);
    for (const Way& way : ways)
    {
        BuildSeaLadder(at(way.edge.x, -down, way.edge.z), right * way.out.x + fwd * way.out.z, down, builder, steel, ladders);
    }
    for (const float x : {-kHalf + 0.5f, kHalf - 0.5f})
    {
        for (const float z : {-kHalf + 0.5f, kHalf - 0.5f})
        {
            box("site_pontoon_post", {x - 0.06f, 0.0f, z - 0.06f}, {x + 0.06f, 0.9f, z + 0.06f}, steel, true);
            lamps.push_back({at(x, 0.98f, z), {0.0f, 1.0f, 0.0f}, true});
        }
        const float z = -kHalf + 0.6f;
        box("site_pontoon_pole", {x - 0.08f, 0.0f, z - 0.08f}, {x + 0.08f, 6.0f, z + 0.08f}, steel, true);
        // Its lamp on an arm out over the deck from the pole's top
        box("site_pontoon_pole", {std::min(x, x * 0.93f) - 0.04f, 5.94f, z - 0.04f}, {std::max(x, x * 0.93f) + 0.04f, 6.02f, z + 0.54f}, steel, false);
        box("site_pontoon_lamp", {x * 0.93f - 0.22f, 5.8f, z + 0.32f}, {x * 0.93f + 0.22f, 6.0f, z + 0.68f}, steel, false);
        const glm::vec3 head = at(x * 0.93f, 5.78f, z + 0.5f);
        lamps.push_back({head, glm::normalize(at(0.0f, 0.0f, 0.0f) - head), false});
    }
}

void BuildStilts(const FacilityLayout& building, float lift, MapBuilder& builder, const Material& steel, const Material& tread, bool landings = true)
{
    const float floor = building.origin.y;           // its ground floor, raised
    const float ground = floor - lift;                // the ground under it
    const float under = floor - FacilityLayout::kSlab; // its underside
    const auto block = [&](const char* name, const glm::vec3& lo, const glm::vec3& hi, const Material& material, bool solid)
    {
        Transform where;
        where.position = (lo + hi) * 0.5f;
        const glm::vec3 size = glm::abs(hi - lo);
        if (solid)
        {
            builder.AddBox(name, where, size, material);
        }
        else
        {
            builder.AddMesh(name, where, Primitives::Box(size), material, false);
        }
    };
    constexpr float kPile = 0.18f; // half a pile across
    for (int z = 0; z <= building.depth; z += 2)
    {
        for (int x = 0; x <= building.width; x += 2)
        {
            if (building.Height(x, z) <= 0 && building.Height(x - 1, z) <= 0 && building.Height(x, z - 1) <= 0 && building.Height(x - 1, z - 1) <= 0)
            {
                continue;
            }
            const glm::vec3 at = FacilityMap::ToWorld(building, 0, glm::vec2(static_cast<float>(x), static_cast<float>(z)));
            block("site_stilt", {at.x - kPile, ground - 0.4f, at.z - kPile}, {at.x + kPile, under, at.z + kPile}, steel, true);
        }
    }
    constexpr float kLanding = 1.6f; // out from the wall
    constexpr float kHalf = 0.95f;
    constexpr float kRun = 0.3f;
    // None on the sea's floor
    for (const FacilityLayout::Exit& exit : landings ? building.exits : std::vector<FacilityLayout::Exit>{})
    {
        const glm::vec2 out2 = exit.side == 0 ? glm::vec2(-1.0f, 0.0f) : exit.side == 1 ? glm::vec2(1.0f, 0.0f) : exit.side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
        const glm::vec3 out{out2.x, 0.0f, out2.y};
        const glm::vec3 along{std::abs(out.z), 0.0f, std::abs(out.x)};
        const glm::vec3 face = FacilityMap::ToWorld(building, building.ground, glm::vec2(exit.cell) + glm::vec2(0.5f) + out2 * 0.5f) +
                               out * (FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall);
        const auto span = [&](float o0, float o1, float a0, float a1, float y0, float y1)
        {
            const glm::vec3 p = face + out * o0 + along * a0;
            const glm::vec3 q = face + out * o1 + along * a1;
            return std::make_pair(glm::vec3(std::min(p.x, q.x), y0, std::min(p.z, q.z)), glm::vec3(std::max(p.x, q.x), y1, std::max(p.z, q.z)));
        };
        // The landing, a hair off the wall, on its two posts
        {
            const auto [lo, hi] = span(0.01f, kLanding, -kHalf, kHalf, floor - 0.12f, floor);
            block("site_stilt_landing", lo, hi, tread, true);
        }
        for (const float s : {-1.0f, 1.0f})
        {
            const auto [lo, hi] = span(kLanding - 0.14f, kLanding - 0.02f, s * kHalf - 0.06f, s * kHalf + 0.06f, ground - 0.3f, floor - 0.12f);
            block("site_stilt", lo, hi, steel, true);
        }
        // The stairs down from it, tread by tread, a stringer either side
        const int steps = std::max(2, static_cast<int>(std::ceil(lift / 0.19f)));
        const float rise = lift / static_cast<float>(steps);
        for (int k = 1; k < steps; ++k)
        {
            const float o = kLanding + kRun * static_cast<float>(k - 1);
            const auto [lo, hi] = span(o, o + kRun, -kHalf + 0.15f, kHalf - 0.15f, floor - rise * static_cast<float>(k) - 0.05f, floor - rise * static_cast<float>(k));
            block("site_stilt_tread", lo, hi, tread, true);
        }
        const float foot = kLanding + kRun * static_cast<float>(steps - 1);
        for (const float s : {-1.0f, 1.0f})
        {
            // A stringer down each side under the treads' ends
            for (int k = 1; k < steps; ++k)
            {
                const float o = kLanding + kRun * static_cast<float>(k - 1);
                const float top = floor - rise * static_cast<float>(k);
                const auto [lo, hi] = span(o, o + kRun, s * (kHalf - 0.15f) - (s > 0.0f ? 0.0f : 0.06f), s * (kHalf - 0.15f) + (s > 0.0f ? 0.06f : 0.0f),
                                           top - 0.22f, top - 0.051f);
                block("site_stilt_stringer", lo, hi, steel, false);
            }
            const float a = s * (kHalf - 0.12f);
            for (const float o : {kLanding, foot})
            {
                const float base = o == kLanding ? floor : ground + rise;
                const auto [lo, hi] = span(o - 0.03f, o + 0.03f, a - 0.03f, a + 0.03f, base, base + 1.0f);
                block("site_stilt_rail", lo, hi, steel, false);
            }
            // The rail down the stairs between them
            {
                const glm::vec3 p0 = face + out * kLanding + along * a + glm::vec3(0.0f, 1.0f, 0.0f);
                const glm::vec3 p1 = face + out * foot + along * a + glm::vec3(0.0f, ground + rise + 1.0f - floor, 0.0f);
                Transform where;
                where.position = (p0 + p1) * 0.5f;
                where.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(p1 - p0));
                builder.AddMesh("site_stilt_rail", where, Primitives::Box({0.05f, glm::length(p1 - p0), 0.05f}), steel, false);
            }
            // The landing's own rail along its side, from the wall to the stairs
            const auto [lo, hi] = span(0.05f, kLanding, s * kHalf - 0.03f, s * kHalf + 0.03f, floor + 0.97f, floor + 1.03f);
            block("site_stilt_rail", lo, hi, steel, false);
            for (const float o : {0.05f, kLanding * 0.5f})
            {
                const auto [plo, phi] = span(o - 0.03f, o + 0.03f, s * kHalf - 0.03f, s * kHalf + 0.03f, floor, floor + 0.97f);
                block("site_stilt_rail", plo, phi, steel, false);
            }
        }
    }
}

// What was left down a cave by whoever worked it (SiteMap::BuildFrom)
void CaveCaches(const SitePlan::Cave& cave, const CaveWorks& works, WorldObjects::Placements& placements)
{
    for (size_t c = 0; c < cave.chambers.size(); ++c)
    {
        const glm::vec4& chamber = cave.chambers[c];
        const float floor = chamber.y - chamber.w * 0.45f;
        const uint32_t roll = Mix(cave.seed, 0xCAC4Eu + static_cast<uint32_t>(c));
        const bool last = c + 1 == cave.chambers.size();
        if (floor < cave.water + 0.3f || (!last && roll % 100u >= 55u))
        {
            continue;
        }
        // Its floor reaches about 0.57 of it out; clear of a cart standing there
        glm::vec3 out{0.0f};
        glm::vec3 at{0.0f};
        for (int turn = 0; turn < 6; ++turn)
        {
            const float angle = static_cast<float>((roll + static_cast<uint32_t>(turn) * 60u) % 360u) * glm::pi<float>() / 180.0f;
            out = {std::cos(angle), 0.0f, std::sin(angle)};
            at = glm::vec3(chamber.x, floor, chamber.z) + out * (chamber.w * 0.38f);
            if (std::none_of(works.carts.begin(), works.carts.end(), [&](const CaveWorks::Cart& cart) { return glm::distance(glm::vec2(cart.at.x, cart.at.z), glm::vec2(at.x, at.z)) < 2.2f; }))
            {
                break;
            }
        }
        const glm::vec3 across{-out.z, 0.0f, out.x};
        const auto onFloor = [&cave](glm::vec3 p)
        {
            p.y = cave.FloorUnder(p);
            return p;
        };
        const int count = last ? 4 : 2 + static_cast<int>((roll >> 8) % 2u);
        for (int k = 0; k < count; ++k)
        {
            const uint32_t pick = (Mix(roll, static_cast<uint32_t>(k)) % 100u);
            const char* key = pick < 40 ? "battery" : pick < 75 ? "flare" : "medkit";
            placements.items.push_back({key, 1, onFloor(at + across * (static_cast<float>(k) - static_cast<float>(count - 1) * 0.5f) * 0.45f) + glm::vec3(0.0f, 0.02f, 0.0f)});
        }
        if (last || (roll >> 12) % 3u == 0u)
        {
            placements.ammoCrates.push_back({onFloor(at - out * 0.6f), std::atan2(-out.x, -out.z)});
        }
    }
}

// What is left at a yard out at a valley's end: a crate of rounds and a few things by it, where the ground is clear
void YardCache(PhysicsWorld& physics, const SitePlan::Yard& yard, const OutpostAreas::Size& size, float ground, WorldObjects::Placements& placements)
{
    const float yaw = glm::radians(yard.yaw);
    const glm::vec2 in{std::sin(yaw), std::cos(yaw)};
    const glm::vec2 across{in.y, -in.x};
    const auto at = [&](const glm::vec2& p) { return glm::vec3(yard.at.x, ground, yard.at.y) + glm::vec3(across.x * p.x + in.x * p.y, 0.0f, across.y * p.x + in.y * p.y); };
    const auto clear = [&](const glm::vec2& p)
    {
        for (int k = 0; k < 9; ++k)
        {
            const glm::vec3 from = at(p + glm::vec2(static_cast<float>(k % 3 - 1), static_cast<float>(k / 3 - 1)) * 0.75f) + glm::vec3(0.0f, 2.4f, 0.0f);
            const RayHit hit = physics.RayCastStatic(from, glm::vec3(0.0f, -1.0f, 0.0f), 4.0f);
            if (!hit || std::abs(hit.position.y - ground) > 0.06f)
            {
                return false;
            }
        }
        return true;
    };
    uint32_t roll = Mix(yard.seed, 0xCAC4Eu);
    for (int attempt = 0; attempt < 80; ++attempt)
    {
        roll = Mix(roll, static_cast<uint32_t>(attempt));
        const glm::vec2 p{(static_cast<float>(roll & 0xFFFFu) / 65535.0f - 0.5f) * (size.wide - 4.0f), 2.0f + static_cast<float>(roll >> 16) / 65535.0f * (size.deep - 4.0f)};
        if (!clear(p))
        {
            continue;
        }
        placements.ammoCrates.push_back({at(p), std::atan2(-in.x, -in.y)});
        const int count = 3 + static_cast<int>(Mix(roll, 3u) % 2u);
        for (int k = 0; k < count; ++k)
        {
            const uint32_t pick = Mix(roll, 10u + static_cast<uint32_t>(k)) % 100u;
            const char* key = pick < 35 ? "battery" : pick < 65 ? "flare" : "medkit";
            placements.items.push_back({key, 1, at(p + glm::vec2((static_cast<float>(k) - 1.5f) * 0.42f, -0.68f)) + glm::vec3(0.0f, 0.02f, 0.0f)});
        }
        return;
    }
}

// The colour of the rock of a cave the site stands in, on this world
glm::vec3 CavernRock(const SiteMap::Look& look)
{
    return glm::clamp(look.rock * 1.6f, glm::vec3(0.1f), glm::vec3(0.55f));
}

// A cave the whole site stands in (SiteCavern), in blocks each drawn on its own
void BuildCavern(const SiteCavern& cavern, const SiteTerrain& terrain, const SiteMap::Look& look, uint32_t seed, MapBuilder& builder, const Material& landMaterial,
                 const glm::vec3* grown, const glm::vec3& cliff, const std::vector<Entity>& entities, std::vector<Entity>& over)
{
    const auto started = std::chrono::steady_clock::now();
    SiteCavern::Rock rock = LoadingAside([&] { return cavern.Build([&](float x, float z) { return terrain.LandOver(x, z); }); });
    LoadingAside([&]
                 {
                     ParallelFor(rock.inside.vertices.size(), [&](size_t from, size_t to)
                                 {
                                     for (size_t v = from; v < to; ++v)
                                     {
                                         MeshVertex& vertex = rock.inside.vertices[v];
                                         const glm::vec3 p = vertex.position;
                                         const float side = 1.0f - std::abs(vertex.normal.y);
                                         // In beds, darker where it hangs over, stained down the walls by what seeps
                                         const float bed = 0.5f + 0.5f * std::sin(p.y * 0.8f + 8.0f * Sdf::Fbm(p * 0.03f, seed + 13u, 2));
                                         float shade = 0.72f + 0.42f * Sdf::Fbm(p * 0.09f, seed + 21u, 3);
                                         shade *= glm::mix(1.0f, 0.82f + 0.25f * bed, side) * glm::mix(1.0f, 0.8f, glm::smoothstep(0.3f, 0.9f, -vertex.normal.y));
                                         glm::vec3 colour(shade);
                                         const float seep = side * glm::smoothstep(0.58f, 0.76f, Sdf::Fbm({p.x * 0.16f, p.y * 0.025f, p.z * 0.16f}, seed + 31u, 3));
                                         colour *= glm::mix(glm::vec3(1.0f), glm::vec3(0.72f, 0.6f, 0.48f), seep * 0.8f);
                                         // Moss round the hole where the world is green
                                         if (grown != nullptr)
                                         {
                                             const float moss = cavern.Lit(p.x, p.z) * glm::smoothstep(0.35f, 0.7f, Sdf::Fbm(p * 0.2f, seed + 41u, 2));
                                             colour = glm::mix(colour, *grown * 2.2f, moss * 0.7f);
                                         }
                                         vertex.color = (PaintVertex(glm::clamp(colour, glm::vec3(0.0f), glm::vec3(1.0f))) & 0x00FFFFFFu) |
                                                        (static_cast<uint32_t>(glm::mix(1.0f, 0.55f, seep) * 255.0f) << 24);
                                     }
                                 }, 512);
                     ParallelFor(rock.over.vertices.size(), [&](size_t from, size_t to)
                                 {
                                     for (size_t v = from; v < to; ++v)
                                     {
                                         MeshVertex& vertex = rock.over.vertices[v];
                                         vertex.color = PaintVertex(glm::clamp(terrain.Colour(vertex.position.x, vertex.position.z, vertex.normal, look.ground, cliff, grown), glm::vec3(0.0f), glm::vec3(1.0f)));
                                         vertex.uv = {terrain.SecondLean(vertex.position.x, vertex.position.z), SiteTerrain::kLeanKnown};
                                     }
                                 }, 512);
                 });
    Material stone = Surfaces::Apply(Material::Diffuse(CavernRock(look) * 1.25f, 0.85f), "rock_cliff", 9.0f, 0.4f, true);
    stone = Surfaces::ApplyBlend(stone, "basalt", 5.0f, CavernRock(look) * 0.8f, 0.5f, 0.0f);
    // Cut up by where each triangle is
    constexpr float kBlock = 64.0f;
    const auto blocks = [&](const MeshData& whole, const char* name, const Material& material, bool solid)
    {
        std::map<std::pair<int, int>, MeshData> cut;
        std::map<std::pair<int, int>, std::unordered_map<uint32_t, uint32_t>> placed;
        for (size_t t = 0; t + 2 < whole.indices.size(); t += 3)
        {
            const glm::vec3& first = whole.vertices[whole.indices[t]].position;
            const std::pair<int, int> key{static_cast<int>(std::floor(first.x / kBlock)), static_cast<int>(std::floor(first.z / kBlock))};
            MeshData& block = cut[key];
            std::unordered_map<uint32_t, uint32_t>& to = placed[key];
            for (size_t k = 0; k < 3; ++k)
            {
                const uint32_t from = whole.indices[t + k];
                const auto [found, fresh] = to.emplace(from, static_cast<uint32_t>(block.vertices.size()));
                if (fresh)
                {
                    block.vertices.push_back(whole.vertices[from]);
                }
                block.indices.push_back(found->second);
            }
        }
        for (const auto& [key, block] : cut)
        {
            builder.AddMesh(name, Transform{}, block, material, solid);
            LoadingRest();
        }
    };
    blocks(rock.inside, "site_cavern", stone, true);
    builder.FlushBatches();
    const size_t before = entities.size();
    blocks(rock.over, "site_cavern_over", landMaterial, false);
    builder.FlushBatches();
    over.assign(entities.begin() + static_cast<std::ptrdiff_t>(before), entities.end());
    PRED_LOG_INFO(Gameplay, "Site cavern: {} triangles inside and {} over it, {} pillars, in {:.0f} ms", rock.inside.indices.size() / 3, rock.over.indices.size() / 3,
                  cavern.Pillars().size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

// A cave (SitePlan::Cave)
void BuildCave(const SitePlan::Cave& cave, const SiteTerrain& terrain, const std::pair<glm::vec2, glm::vec2>& opening, MapBuilder& builder, const Material& rock,
               MeshData& mouthGround)
{
    // Each adit's lining
    std::vector<SitePlan::Cave::Adit> adits{cave.First()};
    adits.insert(adits.end(), cave.joins.begin(), cave.joins.end());
    constexpr float kHalf = SitePlan::Cave::kAditHalf;
    constexpr float kHigh = SitePlan::Cave::kAditHigh;
    for (const SitePlan::Cave::Adit& adit : adits)
    {
        // A model standing `along` the adit from its mouth
        const auto stand = [&](const char* model, float along, float stretch, bool solid)
        {
            Transform where;
            where.position = adit.mouth + adit.out * along;
            where.rotation = glm::angleAxis(std::atan2(adit.out.x, adit.out.z), glm::vec3(0.0f, 1.0f, 0.0f));
            where.scale = glm::vec3(1.0f, 1.0f, stretch);
            for (const PropKit::Part& part : PropKit::Find(model))
            {
                builder.AddMesh(model, where, part.mesh, part.kind == FacilityMap::Piece::Kind::Own ? rock : FacilityMap::PartMaterial(part.kind), solid);
            }
        };
        const int bays = std::max(1, static_cast<int>(std::lround(adit.length)));
        const float bay = adit.length / static_cast<float>(bays);
        const auto line = [&](const char* lining, const char* set, float every)
        {
            for (int k = 0; k < bays; ++k)
            {
                stand(lining, static_cast<float>(k) * bay, bay, true);
            }
            const int sets = std::max(1, static_cast<int>(std::lround(adit.length / every)));
            for (int k = 0; k <= sets; ++k)
            {
                stand(set, 0.2f + (adit.length - 0.35f) * static_cast<float>(k) / static_cast<float>(sets), 1.0f, true);
            }
            stand("adit_head", 0.0f, 1.0f, true);
            stand("adit_collar", adit.length, 1.0f, false);
        };
        switch (cave.LiningOf(adit))
        {
        case SitePlan::Cave::Lining::Timber: line("adit_timber_bay", "adit_timber_set", 1.2f); break;
        case SitePlan::Cave::Lining::Steel: line("adit_steel_bay", "adit_steel_set", 1.0f); break;
        case SitePlan::Cave::Lining::Concrete: line("adit_concrete_bay", "adit_concrete_rib", 2.0f); break;
        case SitePlan::Cave::Lining::None:
            stand("adit_breach", 0.0f, 1.0f, false);
            for (int k = 0; k < bays; ++k)
            {
                stand("adit_spoil", static_cast<float>(k) * bay, bay, false);
            }
            break;
        }
    }

    // The cave: the open space of it outside "the shape"
    const auto started = std::chrono::steady_clock::now();
    // Over its mouth in the open, the ground left out there made here instead
    const bool opens = opening.second.x > opening.first.x;
    const auto inOpening = [&](const glm::vec3& at, float pad)
    {
        return opens && at.x > opening.first.x - pad && at.x < opening.second.x + pad && at.z > opening.first.y - pad && at.z < opening.second.y + pad;
    };
    constexpr float kApron = 2.5f;
    const auto open = [&](const glm::vec3& at)
    {
        const float ground = terrain.Height(at.x, at.z);
        if (!opens)
        {
            return -std::max(cave.Distance(at), at.y - (ground - 2.5f));
        }
        const float face = ground - (inOpening(at, 0.0f) ? 0.0f : 0.04f);
        // The cave's roof let up to the ground over the mouth
        float outside = 0.0f;
        if (opens)
        {
            const float dx = std::max({opening.first.x - at.x, at.x - opening.second.x, 0.0f});
            const float dz = std::max({opening.first.y - at.z, at.z - opening.second.y, 0.0f});
            outside = std::sqrt(dx * dx + dz * dz);
        }
        const float roof = glm::mix(face, ground - 2.5f, glm::smoothstep(0.0f, kApron, outside));
        constexpr float kLip = 1.6f;
        const float below = std::min(-cave.Distance(at), roof - at.y); // open: in the cave and under the ground
        return -Sdf::SmoothUnion(-below, face - at.y, kLip);
    };
    const auto field = [&](const glm::vec3& at)
    {
        float value = open(at);
        for (const SitePlan::Cave::Adit& adit : adits)
        {
            const glm::vec3 local = at - adit.mouth;
            const float along = glm::dot(local, adit.out);
            const float side = std::abs(local.x * adit.out.z - local.z * adit.out.x);
            if (along < 1.5f && along > -12.0f && side < kHalf + 9.0f && local.y > -5.0f && local.y < kHigh + 7.0f && at.y < terrain.Height(at.x, at.z) - 0.4f)
            {
                const float doorway = std::min({kHalf + 0.5f - side, local.y + 0.9f, kHigh + 0.45f - local.y});
                value = std::min(value, std::max(along - 0.06f, doorway)); // A little out from the wall
            }
        }
        return value;
    };
    constexpr float kCellSize = 0.7f;
    // Taken out over all of its mouth's ground, and up past it
    glm::vec3 low = cave.min;
    glm::vec3 high = cave.max;
    if (opens)
    {
        float top = -1.0e9f;
        float bottom = 1.0e9f;
        for (float x = opening.first.x - 2.0f; x <= opening.second.x + 2.0f; x += 1.0f)
        {
            for (float z = opening.first.y - 2.0f; z <= opening.second.y + 2.0f; z += 1.0f)
            {
                top = std::max(top, terrain.Height(x, z));
                bottom = std::min(bottom, terrain.Height(x, z));
            }
        }
        low = glm::min(low, glm::vec3(opening.first.x - 2.0f, bottom - 3.0f, opening.first.y - 2.0f));
        high = glm::max(high, glm::vec3(opening.second.x + 2.0f, top + 2.0f, opening.second.y + 2.0f));
    }
    MeshData surface = LoadingAside([&] { return SurfaceNets(SampleDistance(low, high, kCellSize, field)); });
    const auto everyVertex = [&surface](const auto& each)
    {
        ParallelFor(surface.vertices.size(), [&](size_t from, size_t to)
                    {
                        for (size_t v = from; v < to; ++v)
                        {
                            each(surface.vertices[v]);
                        }
                    }, 512);
    };
    const auto settle = [&](MeshVertex& vertex)
    {
        const auto gradient = [&](const glm::vec3& at)
        {
            const float e = kCellSize * 0.35f;
            const glm::vec3 g{field(at + glm::vec3(e, 0.0f, 0.0f)) - field(at - glm::vec3(e, 0.0f, 0.0f)), field(at + glm::vec3(0.0f, e, 0.0f)) - field(at - glm::vec3(0.0f, e, 0.0f)),
                              field(at + glm::vec3(0.0f, 0.0f, e)) - field(at - glm::vec3(0.0f, 0.0f, e))};
            const float length = glm::length(g);
            return length > 1.0e-8f ? g / length : glm::vec3(0.0f, 1.0f, 0.0f);
        };
        glm::vec3 p = vertex.position;
        p -= gradient(p) * field(p);
        vertex.position = p;
        vertex.normal = gradient(p);
    };
    LoadingAside([&] { everyVertex(settle); });
    // Rock, not a smooth tube in one colour
    {
        const bool flooded = cave.water > cave.bottom;
        const auto inAdit = [&](const glm::vec3& p)
        {
            for (const SitePlan::Cave::Adit& adit : adits)
            {
                const glm::vec3 local = p - adit.mouth;
                const float along = glm::dot(local, adit.out);
                const float side = std::abs(local.x * adit.out.z - local.z * adit.out.x);
                if (along > -2.0f && along < adit.length + 1.5f && side < kHalf + 1.2f && local.y > -1.0f && local.y < kHigh + 1.2f)
                {
                    return true;
                }
            }
            return false;
        };
        const auto shape = [&](MeshVertex& vertex)
        {
            glm::vec3 p = vertex.position;
            const glm::vec3 n = vertex.normal; // Out of the rock, into the cave
            float keep = inAdit(p) ? 0.0f : 1.0f;
            const float ground = terrain.Height(p.x, p.z);
            if (opens)
            {
                keep *= glm::smoothstep(0.3f, 1.4f, ground - p.y);
            }
            const float floor = glm::smoothstep(0.45f, 0.85f, n.y);
            const float wall = 1.0f - std::abs(n.y);
            if (flooded)
            {
                keep *= glm::mix(0.25f, 1.0f, glm::smoothstep(0.15f, 0.9f, std::abs(p.y - cave.water))); // The waterline where the water's edge fades
            }
            const float lumps = glm::smoothstep(0.35f, 0.75f, Sdf::Fbm(p * 0.45f, cave.seed + 3u, 3));
            const float knobs = Sdf::Fbm(p * 1.4f, cave.seed + 7u, 2);
            const float bed = 0.5f + 0.5f * std::sin(p.y * 2.7f + Sdf::Fbm(p * 0.2f, cave.seed + 13u, 2) * 9.0f);
            const float out = 0.32f * lumps + 0.12f * knobs + 0.12f * wall * bed * bed;
            p += n * (out * keep * (1.0f - floor));
            if (opens)
            {
                p.y = std::min(p.y, ground - (inOpening(p, 0.0f) ? 0.0f : 0.05f));
            }
            vertex.position = p;

            float shade = 0.6f + 0.4f * Sdf::Fbm(p * 0.28f, cave.seed + 21u, 3);
            shade *= 0.8f + 0.2f * lumps;                                     // The hollows between the lumps darker
            shade *= glm::mix(1.0f, 0.78f, glm::smoothstep(0.3f, 0.9f, -n.y)); // And the roof
            glm::vec3 colour(shade);
            const float seep = glm::smoothstep(0.6f, 0.78f, Sdf::Fbm(glm::vec3(p.x * 0.9f, p.y * 0.12f, p.z * 0.9f), cave.seed + 31u, 3)) * wall;
            colour *= glm::mix(glm::vec3(1.0f), glm::vec3(0.95f, 0.62f, 0.38f), seep * 0.85f);
            float rough = 1.0f;
            if (flooded)
            {
                const float wet = 1.0f - glm::smoothstep(0.05f, 0.9f, p.y - cave.water);
                colour *= glm::mix(1.0f, 0.6f, wet);
                rough = glm::mix(1.0f, 0.45f, wet);
            }
            vertex.color = (PaintVertex(colour) & 0x00FFFFFFu) | (static_cast<uint32_t>(rough * 255.0f + 0.5f) << 24);
        };
        LoadingAside([&] { everyVertex(shape); });
        std::vector<glm::vec3> normals(surface.vertices.size(), glm::vec3(0.0f));
        for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
        {
            const uint32_t a = surface.indices[t];
            const uint32_t b = surface.indices[t + 1];
            const uint32_t c = surface.indices[t + 2];
            glm::vec3 face = glm::cross(surface.vertices[b].position - surface.vertices[a].position, surface.vertices[c].position - surface.vertices[a].position);
            if (glm::dot(face, surface.vertices[a].normal + surface.vertices[b].normal + surface.vertices[c].normal) < 0.0f)
            {
                face = -face;
            }
            normals[a] += face;
            normals[b] += face;
            normals[c] += face;
        }
        for (size_t v = 0; v < surface.vertices.size(); ++v)
        {
            if (glm::length(normals[v]) > 1.0e-10f)
            {
                surface.vertices[v].normal = glm::normalize(normals[v]);
            }
        }
    }
    if (opens)
    {
        std::vector<uint32_t> kept;
        kept.reserve(surface.indices.size());
        for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
        {
            const glm::vec3 c = (surface.vertices[surface.indices[t]].position + surface.vertices[surface.indices[t + 1]].position +
                                 surface.vertices[surface.indices[t + 2]].position) / 3.0f;
            const float overGround = c.y - terrain.Height(c.x, c.z);
            if (!inOpening(c, kApron) && std::abs(overGround + 0.04f) < 0.25f)
            {
                continue;
            }
            const glm::vec3 a = surface.vertices[surface.indices[t]].position;
            const glm::vec3 up = glm::cross(surface.vertices[surface.indices[t + 1]].position - a, surface.vertices[surface.indices[t + 2]].position - a);
            const bool fallen = cave.sink.w > 0.0f && std::abs(c.y - cave.HeapAt(c.x, c.z)) < 0.45f;
            if ((std::abs(overGround) < 0.3f || fallen) && glm::length(up) > 1.0e-8f && std::abs(glm::normalize(up).y) > 0.6f)
            {
                const uint32_t first = static_cast<uint32_t>(mouthGround.vertices.size());
                for (int k = 0; k < 3; ++k)
                {
                    mouthGround.vertices.push_back(surface.vertices[surface.indices[t + static_cast<size_t>(k)]]);
                }
                mouthGround.indices.insert(mouthGround.indices.end(), {first, first + 1, first + 2});
                continue;
            }
            kept.insert(kept.end(), {surface.indices[t], surface.indices[t + 1], surface.indices[t + 2]});
        }
        surface.indices = std::move(kept);
    }
    // Open at each adit's mouth, flush with the building's wall
    {
        const auto behind = [&](const glm::vec3& p, glm::vec3& onto)
        {
            for (const SitePlan::Cave::Adit& adit : adits)
            {
                const glm::vec3 local = p - adit.mouth;
                const float along = glm::dot(local, adit.out);
                const float side = std::abs(local.x * adit.out.z - local.z * adit.out.x);
                if (along < 0.0f && along > -2.5f && side < kHalf + 1.6f && local.y > -1.0f && local.y < kHigh + 1.2f)
                {
                    onto = p - adit.out * along;
                    return true;
                }
            }
            return false;
        };
        std::vector<uint8_t> back(surface.vertices.size(), 0);
        std::vector<glm::vec3> onto(surface.vertices.size());
        for (size_t v = 0; v < surface.vertices.size(); ++v)
        {
            back[v] = behind(surface.vertices[v].position, onto[v]) ? 1 : 0;
        }
        std::vector<uint32_t> kept;
        kept.reserve(surface.indices.size());
        for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
        {
            const uint32_t a = surface.indices[t];
            const uint32_t b = surface.indices[t + 1];
            const uint32_t c = surface.indices[t + 2];
            if (back[a] != 0 && back[b] != 0 && back[c] != 0)
            {
                continue;
            }
            kept.insert(kept.end(), {a, b, c});
        }
        for (size_t v = 0; v < surface.vertices.size(); ++v)
        {
            if (back[v] != 0)
            {
                surface.vertices[v].position = onto[v];
            }
        }
        surface.indices = std::move(kept);
    }
    constexpr size_t kMostTriangles = 140000;
    if (surface.indices.size() / 3 > kMostTriangles)
    {
        std::vector<uint32_t> kept;
        surface = LoadingAside([&] { return SimplifyMesh(surface, kMostTriangles, 0.05f, kept); });
    }
    // In blocks, each lit by the lamps near it
    {
        constexpr float kBlock = 12.0f;
        std::map<std::tuple<int, int, int>, MeshData> blocks;
        std::map<std::tuple<int, int, int>, std::unordered_map<uint32_t, uint32_t>> remap;
        for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
        {
            const glm::vec3 middle = (surface.vertices[surface.indices[t]].position + surface.vertices[surface.indices[t + 1]].position +
                                      surface.vertices[surface.indices[t + 2]].position) / (3.0f * kBlock);
            const std::tuple<int, int, int> key{static_cast<int>(std::floor(middle.x)), static_cast<int>(std::floor(middle.y)), static_cast<int>(std::floor(middle.z))};
            MeshData& block = blocks[key];
            std::unordered_map<uint32_t, uint32_t>& to = remap[key];
            for (size_t k = 0; k < 3; ++k)
            {
                const uint32_t from = surface.indices[t + k];
                const auto [found, fresh] = to.emplace(from, static_cast<uint32_t>(block.vertices.size()));
                if (fresh)
                {
                    block.vertices.push_back(surface.vertices[from]);
                }
                block.indices.push_back(found->second);
            }
        }
        for (const auto& [key, block] : blocks)
        {
            LoadingPulse();
            builder.AddMesh("site_cave", Transform{}, block, rock, true);
        }
    }
    if (opens)
    {
        PRED_LOG_INFO(Gameplay, "Site cave: its mouth in the open at {:.0f} {:.0f} (the ground left out from {:.0f} {:.0f} to {:.0f} {:.0f})",
                      (opening.first.x + opening.second.x) * 0.5f, (opening.first.y + opening.second.y) * 0.5f, opening.first.x, opening.first.y, opening.second.x,
                      opening.second.y);
    }
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    PRED_LOG_INFO(Gameplay, "Site cave: from {:.0f} {:.0f} {:.0f}, {} passages, {} chambers, {} triangles, in {} ms", cave.mouth.x, cave.mouth.y, cave.mouth.z,
                  cave.passages.size(), cave.chambers.size(), surface.indices.size() / 3, took);
}

// What stands in the dug part of a cave (CaveWorks)
void BuildCaveWorks(const SitePlan::Cave& cave, const CaveWorks& works, MapBuilder& builder)
{
    const char* model = cave.LiningOf(cave.First()) == SitePlan::Cave::Lining::Steel ? "adit_steel_set" : "adit_timber_set";
    for (const CaveWorks::Set& set : works.sets)
    {
        Transform where;
        where.position = set.at;
        where.rotation = glm::angleAxis(std::atan2(set.way.x, set.way.z), glm::vec3(0.0f, 1.0f, 0.0f));
        where.scale = glm::vec3(set.wide, set.high, 1.0f);
        for (const PropKit::Part& part : PropKit::Find(model))
        {
            builder.AddMesh(model, where, part.mesh, FacilityMap::PartMaterial(part.kind), true);
        }
    }
    for (const CaveWorks::Cart& cart : works.carts)
    {
        const auto stand = [&](const char* name, const glm::vec3& at, const glm::quat& turn, bool solid)
        {
            Transform where;
            where.position = at;
            where.rotation = turn;
            for (const PropKit::Part& part : PropKit::Find(name))
            {
                builder.AddMesh(name, where, part.mesh, FacilityMap::PartMaterial(part.kind), solid);
            }
        };
        const glm::quat along = glm::angleAxis(std::atan2(cart.way.x, cart.way.z), glm::vec3(0.0f, 1.0f, 0.0f));
        if (cart.over != 0.0f)
        {
            // On its rim and its wheels
            const float lean = -cart.over * 1.6296f;
            const glm::quat turn = along * glm::angleAxis(lean, glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::vec3 lift = glm::angleAxis(lean, glm::vec3(0.0f, 0.0f, 1.0f)) * glm::vec3(cart.over * 0.41f, 0.15f, 0.0f);
            stand("mine_cart", cart.at - glm::vec3(0.0f, lift.y, 0.0f), turn, true);
            const glm::vec3 aside = along * glm::vec3(cart.over, 0.0f, 0.0f);
            stand("mine_cart_spill", cart.at + aside * 1.0f, along * glm::angleAxis(cart.over > 0.0f ? 0.0f : glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f)), false);
        }
        else
        {
            const glm::quat turn = along * glm::angleAxis(-std::atan2(cart.way.y, std::hypot(cart.way.x, cart.way.z)), glm::vec3(1.0f, 0.0f, 0.0f));
            stand("mine_cart", cart.at, turn, true);
            if (cart.loaded)
            {
                stand("mine_cart_load", cart.at, turn, true);
            }
        }
        PRED_LOG_DEBUG(Gameplay, "Site cart at {:.1f} {:.1f} {:.1f}, way {:.2f} {:.2f}, over {:.0f}", cart.at.x, cart.at.y, cart.at.z, cart.way.x, cart.way.z, cart.over);
    }
    for (const CaveWorks::Stretch& stretch : works.stretches)
    {
        builder.AddMesh("cave_rails", Transform{}, stretch.rails, FacilityMap::PartMaterial(FacilityMap::Piece::Kind::Steel), false);
        if (!stretch.sleepers.indices.empty())
        {
            builder.AddMesh("cave_sleepers", Transform{}, stretch.sleepers, FacilityMap::PartMaterial(FacilityMap::Piece::Kind::Wood), false);
        }
        if (!stretch.cable.indices.empty())
        {
            builder.AddMesh("cave_cable", Transform{}, stretch.cable, FacilityMap::PartMaterial(FacilityMap::Piece::Kind::DarkSteel), false);
        }
    }
}

// How high a passage under the ground is inside, floor to roof (BuildTunnel)
constexpr float kTunnelClear = 2.7f;

std::vector<TunnelLamp> BuildTunnel(const SitePlan& plan, const SitePlan::Tunnel& tunnel, MapBuilder& builder, const Material& wall,
                                    const Material& floor, const Material& roof)
{
    constexpr float kCell = FacilityLayout::kCell;
    constexpr float kClear = kTunnelClear;
    constexpr float kRoof = 0.3f;
    constexpr float kHalf = 0.1f;
    // How far a building's cladding stands out past the edge of its cells
    constexpr float kSkin = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
    const glm::vec2 origin{plan.origin.x, plan.origin.z};
    const float base = tunnel.floor;
    const auto X = [&](int i) { return origin.x + static_cast<float>(i) * kCell; };
    const auto Z = [&](int j) { return origin.y + static_cast<float>(j) * kCell; };
    const auto in = [&](glm::ivec2 c) { return std::find(tunnel.cells.begin(), tunnel.cells.end(), c) != tunnel.cells.end(); };
    // Which way each end's building is from it
    const auto towards = [&](glm::ivec2 cell, int index)
    {
        const FacilityLayout& building = plan.buildings[static_cast<size_t>(index)];
        const glm::ivec2 corner = glm::ivec2(glm::round((glm::vec2(building.origin.x, building.origin.z) - origin) / kCell));
        for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
        {
            const glm::ivec2 local = cell + step - corner;
            if (building.Height(local.x, local.y) > 0)
            {
                return step;
            }
        }
        return glm::ivec2(0);
    };
    struct End
    {
        glm::ivec2 cell;
        glm::ivec2 building;
    };
    const End ends[2] = {{tunnel.cells.front(), towards(tunnel.cells.front(), tunnel.from)}, {tunnel.cells.back(), towards(tunnel.cells.back(), tunnel.to)}};
    const auto box = [&](const std::string& name, const Material& material, glm::vec3 lo, glm::vec3 hi)
    {
        Transform transform;
        transform.position = (lo + hi) * 0.5f;
        builder.AddBox(name, transform, hi - lo, material);
    };

    // Floor and roof, a straight stretch at a time
    std::vector<std::pair<size_t, size_t>> stretches;
    size_t start = 0;
    for (size_t i = 2; i < tunnel.cells.size(); ++i)
    {
        if (tunnel.cells[i] - tunnel.cells[i - 1] != tunnel.cells[i - 1] - tunnel.cells[i - 2])
        {
            stretches.push_back({start, i});
            start = i;
        }
    }
    stretches.push_back({start, tunnel.cells.size()});
    for (const auto& [first, last] : stretches)
    {
        glm::vec2 lo{1.0e9f};
        glm::vec2 hi{-1.0e9f};
        for (size_t k = first; k < last; ++k)
        {
            const glm::ivec2 c = tunnel.cells[k];
            glm::vec2 cellLo{X(c.x), Z(c.y)};
            glm::vec2 cellHi{X(c.x + 1), Z(c.y + 1)};
            for (const End& end : ends)
            {
                if (end.cell == c)
                {
                    cellLo += glm::max(-glm::vec2(end.building), glm::vec2(0.0f)) * kSkin;
                    cellHi -= glm::max(glm::vec2(end.building), glm::vec2(0.0f)) * kSkin;
                }
            }
            lo = glm::min(lo, cellLo);
            hi = glm::max(hi, cellHi);
        }
        box("tunnel_floor", floor, {lo.x, base - FacilityLayout::kSlab, lo.y}, {hi.x, base, hi.y});
        box("tunnel_roof", roof, {lo.x, base + kClear, lo.y}, {hi.x, base + kClear + kRoof, hi.y});
    }

    // The walls: every side of a cell of it with no more of it beyond
    std::map<int, std::vector<int>> rowsX;
    std::map<int, std::vector<int>> rowsZ;
    for (const glm::ivec2 c : tunnel.cells)
    {
        for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
        {
            const bool door = std::any_of(std::begin(ends), std::end(ends), [&](const End& end) { return end.cell == c && end.building == step; });
            if (in(c + step) || door)
            {
                continue;
            }
            if (step.y != 0)
            {
                rowsX[step.y > 0 ? c.y + 1 : c.y].push_back(c.x);
            }
            else
            {
                rowsZ[step.x > 0 ? c.x + 1 : c.x].push_back(c.y);
            }
        }
    }
    // A run's end at a building's doorway
    const auto atBuilding = [&](bool runAlongX, int line, int lattice, int outward)
    {
        for (const End& end : ends)
        {
            const int along = runAlongX ? end.building.x : end.building.y;
            const glm::ivec2 c = end.cell;
            const int sideLine0 = runAlongX ? c.y : c.x;
            const int cellAlong = runAlongX ? c.x : c.y;
            if (along == outward && (line == sideLine0 || line == sideLine0 + 1) && lattice == (outward < 0 ? cellAlong : cellAlong + 1))
            {
                return true;
            }
        }
        return false;
    };
    // The lattice points the walls along x pass through, ends and all
    std::set<std::pair<int, int>> crossed;
    const float y0 = base - 0.02f;
    const float y1 = base + kClear + 0.02f;
    for (auto& [line, xs] : rowsX)
    {
        std::sort(xs.begin(), xs.end());
        size_t k = 0;
        while (k < xs.size())
        {
            size_t e = k;
            while (e + 1 < xs.size() && xs[e + 1] == xs[e] + 1)
            {
                ++e;
            }
            const int a = xs[k];
            const int b = xs[e] + 1;
            const float from = atBuilding(true, line, a, -1) ? X(a) + kSkin : X(a) - kHalf;
            const float to = atBuilding(true, line, b, 1) ? X(b) - kSkin : X(b) + kHalf;
            box("tunnel_wall", wall, {from, y0, Z(line) - kHalf}, {to, y1, Z(line) + kHalf});
            for (int p = a; p <= b; ++p)
            {
                crossed.insert({p, line});
            }
            k = e + 1;
        }
    }
    for (auto& [line, zs] : rowsZ)
    {
        std::sort(zs.begin(), zs.end());
        size_t k = 0;
        while (k < zs.size())
        {
            size_t e = k;
            while (e + 1 < zs.size() && zs[e + 1] == zs[e] + 1)
            {
                ++e;
            }
            const int a = zs[k];
            const int b = zs[e] + 1;
            const float from = atBuilding(false, line, a, -1) ? Z(a) + kSkin : crossed.count({line, a}) != 0 ? Z(a) + kHalf : Z(a) - kHalf;
            const float to = atBuilding(false, line, b, 1) ? Z(b) - kSkin : crossed.count({line, b}) != 0 ? Z(b) - kHalf : Z(b) + kHalf;
            box("tunnel_wall", wall, {X(line) - kHalf, y0, from}, {X(line) + kHalf, y1, to});
            k = e + 1;
        }
    }

    // A lamp to every third cell, lighting the cells either side of it
    std::vector<TunnelLamp> lamps;
    for (size_t i = 1; i < tunnel.cells.size(); i += 3)
    {
        const glm::ivec2 c = tunnel.cells[i];
        TunnelLamp lamp;
        lamp.at = {X(c.x) + kCell * 0.5f, base + kClear - 0.05f, Z(c.y) + kCell * 0.5f};
        glm::vec2 lo{1.0e9f};
        glm::vec2 hi{-1.0e9f};
        for (size_t k = i > 0 ? i - 1 : 0; k <= std::min(i + 1, tunnel.cells.size() - 1); ++k)
        {
            lo = glm::min(lo, glm::vec2(X(tunnel.cells[k].x), Z(tunnel.cells[k].y)) + glm::vec2(kHalf));
            hi = glm::max(hi, glm::vec2(X(tunnel.cells[k].x + 1), Z(tunnel.cells[k].y + 1)) - glm::vec2(kHalf));
        }
        lamp.low = {lo.x, base - 0.02f, lo.y};
        lamp.high = {hi.x, base + kClear + 0.02f, hi.y};
        lamps.push_back(lamp);
    }
    // At each end, a caged lamp on the wall over the building's door
    for (const End& end : ends)
    {
        const glm::vec2 cellMiddle = glm::vec2(X(end.cell.x), Z(end.cell.y)) + glm::vec2(kCell * 0.5f);
        const glm::vec2 face = cellMiddle + glm::vec2(end.building) * (kCell * 0.5f - kSkin - 0.15f);
        TunnelLamp lamp;
        lamp.wall = true;
        lamp.at = {face.x, base + FacilitySpec::kDoorHeight + 0.45f, face.y};
        lamp.direction = glm::normalize(glm::vec3(-static_cast<float>(end.building.x), -1.2f, -static_cast<float>(end.building.y)));
        lamp.low = {X(end.cell.x) + kHalf, base - 0.02f, Z(end.cell.y) + kHalf};
        lamp.high = {X(end.cell.x + 1) - kHalf, base + kClear + 0.02f, Z(end.cell.y + 1) - kHalf};
        lamps.push_back(lamp);
    }
    return lamps;
}
} // namespace

glm::vec3 SiteMap::Look::Dust() const
{
    const float most = std::max({ground.r, ground.g, ground.b, 1.0e-3f});
    const float green = glm::smoothstep(-0.02f, 0.05f, (ground.g - std::max(ground.r, ground.b)) / most);
    return glm::mix(ground, glm::vec3(0.44f, 0.35f, 0.24f), green);
}

void SiteMap::Build(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights)
{
    const bool seabed = m_look.water == SiteTerrain::Water::Seabed;
    const SitePlan plan = LoadingAside(
        [seed, seabed]
        {
            SitePlan made = SitePlan::Generate(seed, seabed);
            if (made.InSpace() && made.hull.ship == nullptr)
            {
                auto station = std::make_shared<StationPlan>(*made.hull.station);
                station->Unstick();
                made.hull.station = std::move(station);
            }
            return made;
        });
    BuildFrom(plan, seed, false, scene, meshes, physics, lights);
}

void SiteMap::BuildFrom(const SitePlan& plan, uint16_t seed, bool groundOnly, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights)
{
    Clear(scene, physics, lights);
    m_seed = seed;
    // How long each part of it takes, in the log at debug level
    auto previous = std::chrono::steady_clock::now();
    std::string timings;
    const auto mark = [&](const char* what, std::source_location where = std::source_location::current())
    {
        const auto now = std::chrono::steady_clock::now();
        timings += fmt::format(" {} {:.0f}", what, std::chrono::duration<double, std::milli>(now - previous).count());
        LoadingRest(false, where);
        previous = std::chrono::steady_clock::now();
    };
    m_plan = plan;
    if (m_plan.InSpace())
    {
        BuildHull(seed, scene, meshes, physics, lights);
        return;
    }
    const bool caverned = m_plan.cavern.There();
    if (caverned)
    {
        m_look.water = SiteTerrain::Water::None;
    }
    // What lives here, and so where its signs are (SiteFauna)
    m_fauna = groundOnly ? SiteFauna{} : SiteFauna::Plan(m_plan, m_look.biome, m_look.signs, seed, m_look.fauna);
    m_signStrength = !m_fauna.Any() ? 0.0f
                     : m_fauna.presence == SiteFauna::Presence::Lives ? std::clamp(0.45f + 0.55f * m_look.signs, 0.0f, 1.0f)
                                                                     : std::clamp(0.2f + 0.3f * m_look.signs, 0.0f, 1.0f);
    PRED_LOG_INFO(Gameplay, "Site fauna: {}", m_fauna.Describe());
    LoadingRest();
    m_groundOnly = groundOnly;
    const bool shipDown = m_plan.ShipDown();
    const bool stationDown = m_plan.StationDown();
    // Its meshes by names of its own
    m_tag = groundOnly ? "outpost_ground" : "site";
    // On stilts: on a frozen world
    m_stilts.assign(m_plan.buildings.size(), 0.0f);
    // On the sea's floor, every one of them
    const bool submerged = !groundOnly && m_look.water == SiteTerrain::Water::Seabed;
    const bool stilted = !groundOnly && !shipDown && !stationDown && !caverned && !m_look.airless && m_look.biome != "toxic" &&
                         (m_look.biome == "frozen" || m_look.biome == "jungle" || m_look.biome == "oceanic" || submerged);
    for (size_t b = 0; stilted && b < m_plan.buildings.size(); ++b)
    {
        FacilityLayout& building = m_plan.buildings[b];
        const bool bay = std::any_of(building.exits.begin(), building.exits.end(), [](const FacilityLayout::Exit& exit) { return exit.bay; });
        const uint32_t roll = Mix(seed, 0x57117u + static_cast<uint32_t>(b));
        if (!submerged && (building.ground > 0 || bay || building.ruin.Has() || roll % 100u >= 70u))
        {
            continue;
        }
        const float lift = submerged ? kSeabedLift : 1.2f + static_cast<float>((roll >> 8) % 7u) * 0.1f;
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 3.0f, min, max);
        for (SitePlan::Lamp& lamp : m_plan.lamps)
        {
            if (lamp.kind == SitePlan::LampKind::Flood && lamp.position.x > min.x && lamp.position.x < max.x && lamp.position.z > min.y && lamp.position.z < max.y)
            {
                lamp.position.y += lift;
            }
        }
        building.origin.y += lift;
        m_stilts[b] = lift;
    }
    // Set into a hillside
    {
        using Shape = SiteTerrain::Shape;
        const Shape shape = m_look.terrain;
        const bool hilly = shape == Shape::Rolling || shape == Shape::Mountainous || shape == Shape::Canyons || shape == Shape::Glacial ||
                           shape == Shape::Karst || shape == Shape::Highlands || shape == Shape::Mesas || shape == Shape::Pillars ||
                           shape == Shape::Cratered;
        int banked = 0;
        for (size_t b = 0; hilly && !shipDown && !stationDown && !groundOnly && !caverned && b < m_plan.buildings.size() && banked < 2; ++b)
        {
            LoadingRest();
            const uint32_t roll = Mix(seed, 0xBA4Cu + static_cast<uint32_t>(b));
            if (m_stilts[b] <= 0.0f && roll % 100u < 45u && SetIntoHillside(m_plan, b, roll))
            {
                const FacilityLayout& building = m_plan.buildings[b];
                PRED_LOG_INFO(Gameplay, "Site: building {} set into a hillside on its side {} ({:.1f} m high), its corner at {:.0f} {:.0f}, {}x{} cells", b,
                              building.bank.side, building.bank.height, building.origin.x, building.origin.z, building.width, building.depth);
                ++banked;
            }
        }
    }
    LoadingRest();
    // Its world's own sets begun reading at once, side by side
    for (const std::string& set : {m_look.surface, m_look.steep, m_look.blend, std::string("rock_cliff"), std::string("ice_cliff"), std::string("basalt"),
                                   std::string("soil_cliff")})
    {
        if (!set.empty())
        {
            Surfaces::Prefetch(set);
        }
    }
    LoadingRest();
    // A stream across it, where the world's water runs over the ground
    const bool wet = m_look.liquid == Look::Liquid::Water || m_look.liquid == Look::Liquid::Ice;
    // Never without air
    const bool stream = wet && !m_look.airless && (m_look.water == SiteTerrain::Water::Lakes || m_look.biome == "temperate" || m_look.biome == "jungle" ||
                                                    m_look.biome == "oceanic" || m_look.biome == "frozen");
    m_plan.tubes.clear();
    const bool closedWays = submerged || (!m_look.airless && (m_look.biome == "frozen" || m_look.weather == "snow"));
    const bool openWays = !closedWays && !m_look.airless && m_look.biome != "toxic" && Mix(seed, 0xC07E4u) % 100u < 65u;
    if (!groundOnly && !caverned && (closedWays || openWays))
    {
        const auto outOf = [](int side) { return side == 0 ? glm::vec2(-1.0f, 0.0f) : side == 1 ? glm::vec2(1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f); };
        const glm::vec2 pad{m_plan.landing.x, m_plan.landing.z};
        const auto clear = [&](glm::vec2 a, glm::vec2 b, float skipA, float skipB)
        {
            const float length = glm::distance(a, b);
            for (float d = skipA; d <= length - skipB; d += 0.75f)
            {
                const glm::vec2 p = a + (b - a) * (d / std::max(length, 1.0e-3f));
                if (m_plan.InBuilding(p, 1.6f) || glm::distance(p, pad) < 18.0f)
                {
                    return false;
                }
                for (const SitePlan::Block& block : m_plan.blocks)
                {
                    // A boulder or a piece of wreckage in its way cleared off it
                    const bool loose = block.kind == SitePlan::BlockKind::Rock || block.kind == SitePlan::BlockKind::Debris;
                    const glm::vec2 off = p - glm::vec2(block.centre.x, block.centre.z);
                    const glm::vec2 own{std::cos(block.yaw) * off.x - std::sin(block.yaw) * off.y, std::sin(block.yaw) * off.x + std::cos(block.yaw) * off.y};
                    if (!loose && glm::length(glm::max(glm::abs(own) - glm::vec2(block.size.x, block.size.z) * 0.5f, glm::vec2(0.0f))) < 1.9f)
                    {
                        return false;
                    }
                }
                for (const SitePlan::Tube& made : m_plan.tubes)
                {
                    for (size_t w = 0; openWays && w + 1 < made.points.size(); ++w)
                    {
                        const glm::vec2 from{made.points[w].x, made.points[w].z};
                        const glm::vec2 run = glm::vec2(made.points[w + 1].x, made.points[w + 1].z) - from;
                        const float t = glm::clamp(glm::dot(p - from, run) / std::max(glm::dot(run, run), 1.0e-4f), 0.0f, 1.0f);
                        if (glm::distance(p, from + run * t) < 4.0f)
                        {
                            return false;
                        }
                    }
                }
                // Nothing on wheels gets past the posts of an open one
                for (size_t r = 0; openWays && r < m_plan.roads.size(); ++r)
                {
                    const SitePlan::Road& road = m_plan.roads[r];
                    for (size_t k = 0; k + 1 < road.line.size(); ++k)
                    {
                        const glm::vec2 run = road.line[k + 1] - road.line[k];
                        const float t = glm::clamp(glm::dot(p - road.line[k], run) / std::max(glm::dot(run, run), 1.0e-4f), 0.0f, 1.0f);
                        if (glm::distance(p, road.line[k] + run * t) < road.width * 0.5f + 1.6f)
                        {
                            return false;
                        }
                    }
                }
            }
            return true;
        };
        // One after another, or for the open ones any two, nearest first, no two ways crossing
        std::vector<std::pair<size_t, size_t>> pairs;
        for (size_t b = 0; b + 1 < m_plan.buildings.size(); ++b)
        {
            for (size_t c = b + 1; c < (openWays ? m_plan.buildings.size() : b + 2); ++c)
            {
                pairs.emplace_back(b, c);
            }
        }
        if (openWays)
        {
            const auto apart = [&](const std::pair<size_t, size_t>& pair)
            {
                const auto middle = [&](size_t which)
                {
                    const FacilityLayout& building = m_plan.buildings[which];
                    return glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * (FacilityLayout::kCell * 0.5f);
                };
                return glm::distance(middle(pair.first), middle(pair.second));
            };
            std::stable_sort(pairs.begin(), pairs.end(), [&](const auto& x, const auto& y) { return apart(x) < apart(y); });
        }
        for (const auto& [b, other] : pairs)
        {
            const FacilityLayout& one = m_plan.buildings[b];
            const FacilityLayout& two = m_plan.buildings[other];
            float best = openWays ? 75.0f : 220.0f; // Long ones too
            SitePlan::Tube chosen;
            if (submerged && (one.exits.size() < 2 || two.exits.size() < 2 || std::abs(one.GroundLevel() - two.GroundLevel()) > 0.3f))
            {
                continue;
            }
            if (openWays && std::abs(one.GroundLevel() - two.GroundLevel()) > 0.05f)
            {
                continue;
            }
            for (size_t i = (b == 0 ? 1u : 0u); i < one.exits.size(); ++i)
            {
                for (size_t k = 0; k < two.exits.size(); ++k)
                {
                    LoadingRest();
                    // A bay's door is wider than a tube
                    if (one.exits[i].bay || two.exits[k].bay || one.exits[i].covered || two.exits[k].covered)
                    {
                        continue;
                    }
                    const glm::vec3 a3 = FacilityMap::ExitOutside(one, one.exits[i], 0.05f);
                    const glm::vec3 b3 = FacilityMap::ExitOutside(two, two.exits[k], 0.05f);
                    const glm::vec2 a{a3.x, a3.z};
                    const glm::vec2 c{b3.x, b3.z};
                    const glm::vec2 outA = outOf(one.exits[i].side);
                    const glm::vec2 outB = outOf(two.exits[k].side);
                    std::vector<glm::vec2> way{a};
                    const float facing = glm::dot(outA, outB);
                    if (std::abs(facing) < 0.5f)
                    {
                        way.push_back(std::abs(outA.x) > 0.5f ? glm::vec2(c.x, a.y) : glm::vec2(a.x, c.y));
                    }
                    else
                    {
                        const glm::vec2 axis = glm::abs(outA);
                        const float aAlong = glm::dot(a, axis);
                        const float cAlong = glm::dot(c, axis);
                        // Where along the doors' way the run across lies
                        const float sign = glm::dot(outA, axis);
                        const float turn = facing < 0.0f ? (aAlong + cAlong) * 0.5f : (sign > 0.0f ? std::max(aAlong, cAlong) + 4.0f : std::min(aAlong, cAlong) - 4.0f);
                        const glm::vec2 crosswise{axis.y, axis.x};
                        const glm::vec2 p = axis * turn + crosswise * glm::dot(a, crosswise);
                        const glm::vec2 q = axis * turn + crosswise * glm::dot(c, crosswise);
                        // Lined up, straight from the one to the other
                        if (glm::distance(p, q) > 0.05f)
                        {
                            way.push_back(p);
                            way.push_back(q);
                        }
                    }
                    way.push_back(c);
                    std::vector<std::vector<glm::vec2>> ways{way};
                    // An open one also some way out from each door before it turns
                    for (const float d : {4.5f, 9.0f, 15.0f})
                    {
                        for (const float e : {4.5f, 9.0f, 15.0f})
                        {
                            const glm::vec2 p = a + outA * d;
                            const glm::vec2 q = c + outB * e;
                            if (openWays && std::min(std::abs(p.x - q.x), std::abs(p.y - q.y)) > 0.05f)
                            {
                                ways.push_back({a, p, glm::vec2(p.x, q.y), q, c});
                                ways.push_back({a, p, glm::vec2(q.x, p.y), q, c});
                            }
                        }
                    }
                    for (const std::vector<glm::vec2>& tried : ways)
                    {
                        // Out of the one and into the other far enough to turn
                        const float outOfA = glm::dot(tried[1] - a, outA);
                        const float intoB = glm::dot(tried[tried.size() - 2] - c, outB);
                        float length = 0.0f;
                        for (size_t w = 0; w + 1 < tried.size(); ++w)
                        {
                            length += glm::distance(tried[w], tried[w + 1]);
                        }
                        bool fits = outOfA >= 3.0f && intoB >= 3.0f && length < best;
                        for (size_t w = 0; w + 1 < tried.size() && fits; ++w)
                        {
                            // Never back on itself
                            const bool turns = w == 0 || std::abs(glm::dot(tried[w] - tried[w - 1], tried[w + 1] - tried[w])) < 0.05f;
                            fits = turns && (glm::distance(tried[w], tried[w + 1]) >= SiteTubes::kBend * 2.0f + 0.4f || tried.size() == 2) &&
                                   clear(tried[w], tried[w + 1], w == 0 ? 2.0f : 0.0f, w + 2 == tried.size() ? 2.0f : 0.0f);
                        }
                        if (!fits)
                        {
                            continue;
                        }
                        best = length;
                        chosen.points.clear();
                        for (const glm::vec2& p : tried)
                        {
                            chosen.points.emplace_back(p.x, a3.y, p.y);
                        }
                        chosen.buildingA = static_cast<int>(b);
                        chosen.exitA = static_cast<int>(i);
                        chosen.buildingB = static_cast<int>(other);
                        chosen.exitB = static_cast<int>(k);
                    }
                }
            }
            if (chosen.buildingA < 0)
            {
                continue;
            }
            chosen.open = openWays;
            m_plan.tubes.push_back(chosen);
            for (FacilityLayout::Exit* exit : {&m_plan.buildings[b].exits[static_cast<size_t>(chosen.exitA)], &m_plan.buildings[other].exits[static_cast<size_t>(chosen.exitB)]})
            {
                (openWays ? exit->covered : exit->tubed) = true;
            }
            // What lay loose on its way cleared off it
            const auto onWay = [&](glm::vec2 at, float reach)
            {
                for (size_t w = 0; w + 1 < chosen.points.size(); ++w)
                {
                    const glm::vec2 p{chosen.points[w].x, chosen.points[w].z};
                    const glm::vec2 q{chosen.points[w + 1].x, chosen.points[w + 1].z};
                    const glm::vec2 d = q - p;
                    const float t = glm::clamp(glm::dot(at - p, d) / std::max(glm::dot(d, d), 1.0e-4f), 0.0f, 1.0f);
                    if (glm::distance(at, p + d * t) < reach)
                    {
                        return true;
                    }
                }
                return false;
            };
            {
                std::vector<SitePlan::Block> kept;
                for (const SitePlan::Block& block : m_plan.blocks)
                {
                    if ((block.kind == SitePlan::BlockKind::Rock || block.kind == SitePlan::BlockKind::Debris) &&
                        onWay(glm::vec2(block.centre.x, block.centre.z), std::max(block.size.x, block.size.z) * 0.5f + 2.0f))
                    {
                        continue;
                    }
                    kept.push_back(block);
                }
                m_plan.blocks = std::move(kept);
            }
            for (size_t w = 0; w + 1 < chosen.points.size(); ++w)
            {
                const glm::vec3& p = chosen.points[w];
                const glm::vec3& q = chosen.points[w + 1];
                const glm::vec2 lo = glm::min(glm::vec2(p.x, p.z), glm::vec2(q.x, q.z)) - glm::vec2(2.2f);
                const glm::vec2 hi = glm::max(glm::vec2(p.x, p.z), glm::vec2(q.x, q.z)) + glm::vec2(2.2f);
                if (!submerged) // On the sea's floor, up off it on legs
                {
                    m_plan.levelled.emplace_back(lo.x, lo.y, hi.x, hi.y);
                }
            }
            PRED_LOG_INFO(Gameplay, "Site {}: building {} way out {} to building {} way out {}, {:.0f} m in {} runs, from {:.1f} {:.1f}", openWays ? "covered way" : "tube", b, chosen.exitA, other,
                          chosen.exitB, best, chosen.points.size() - 1, chosen.points.front().x, chosen.points.front().z);
        }
    }
    if (m_look.water == SiteTerrain::Water::Island || submerged)
    {
        m_plan.ClearValleys();
    }
    m_standing.clear();
    if (!groundOnly && !submerged)
    {
        m_standing = SiteStanding::About(m_plan, seed);
        for (const Outpost::Standing& thing : m_standing)
        {
            m_plan.levelled.emplace_back(thing.at.x - 1.0f, thing.at.z - 1.0f, thing.at.x + 1.0f, thing.at.z + 1.0f);
        }
    }
    LoadingAside([&] { m_terrain.Plan(m_plan, m_look.terrain, m_look.dunes, m_look.water, stream && !submerged); });
    // On the sea's floor, the pad stands in the sea on its legs
    if (submerged)
    {
        const float deck = m_terrain.WaterLevel() + kPontoonDeck;
        m_plan.landing.y = deck + 0.5f;
        m_plan.rampFoot.position.y = deck;
    }
    for (const SiteTerrain::Stream& each : m_terrain.Streams())
    {
        const size_t mid = each.line.size() / 2;
        // Where it falls furthest in one length
        size_t fall = 0;
        for (size_t k = 1; k < each.line.size(); ++k)
        {
            fall = each.surface[k - 1] - each.surface[k] > each.surface[fall > 0 ? fall - 1 : 0] - each.surface[fall] ? k : fall;
        }
        PRED_LOG_INFO(Gameplay, "Site {}: from {:.0f} {:.0f} to {:.0f} {:.0f}{}, {} lengths; its middle at {:.0f} {:.1f} {:.0f}; falling {:.1f} m at {:.0f} {:.1f} {:.0f}",
                      each.water > 1.0f ? "river" : "stream",
                      each.line.front().x, each.line.front().y, each.line.back().x, each.line.back().y, each.downstream.empty() ? " (into the water there)" : "",
                      each.line.size(), each.line[mid].x, each.surface[mid],
                      each.line[mid].y, fall > 0 ? each.surface[fall - 1] - each.surface[fall] : 0.0f, each.line[fall].x, each.surface[fall], each.line[fall].y);
    }
    if (lights != nullptr)
    {
        m_firstLight = lights->Count();
        m_hasLights = true;
    }

    mark("plan");
    const uint32_t ground = physics.NewOverlapGroup();
    const Material rockMaterial = Surfaces::Apply(Material::Diffuse(m_look.rock, 0.95f), "rock_cliff", 4.0f, 0.35f, true);
    // What people left
    const Material hullDebris = Surfaces::Apply(kHullDebrisPlain, "hull_weathered", 2.0f, 0.3f);
    const Material hullDebrisLight = Surfaces::Apply(kHullDebrisLightPlain, "cut_metal", 2.0f, 0.3f);
    const Material padMaterial = Surfaces::Apply(kPadPlain, "concrete_slab", 6.0f, 0.3f);
    // The low lamps round it, lit
    const Material padLens = [] {
        Material lens = Material::Diffuse({0.9f, 0.62f, 0.25f}, 0.4f);
        lens.emissive = {2.6f, 1.5f, 0.45f};
        return lens;
    }();
    const Material pipeMaterial = Surfaces::Apply(kPipePlain, "pipe_steel", 1.0f, 0.3f);
    const Material supportMaterial = Surfaces::Apply(kSupportPlain, "pipe_steel", 1.0f, 0.3f);
    // Painted steel, the paint worn through here and there
    const Material tankMaterial = Surfaces::Apply(kTankPlain, "helmet_composite", 2.0f, 0.0f);
    const Material poleMaterial = Surfaces::Apply(kPolePlain, "pipe_steel", 1.0f, 0.3f);
    // The field generator's housing, painted a dull green and worn
    const Material gensetMaterial = Surfaces::Apply(Material::Diffuse({0.22f, 0.28f, 0.22f}, 0.55f), "helmet_composite", 1.5f, 0.0f);
    const Material grilleMaterial = Material::Diffuse({0.05f, 0.05f, 0.055f}, 0.6f);
    // What stands round the buildings by what the place is (SiteStructures)
    const Material hazardMaterial = Surfaces::Apply(Material::Diffuse({0.78f, 0.6f, 0.12f}, 0.5f), "helmet_composite", 2.0f, 0.0f);
    const Material flameMaterial = [] {
        Material flame = Material::Diffuse({1.0f, 0.55f, 0.15f}, 1.0f);
        flame.emissive = {6.0f, 2.6f, 0.6f};
        return flame;
    }();
    const SiteStructures::Materials structureMaterials{padMaterial, supportMaterial, tankMaterial, hazardMaterial, pipeMaterial, rockMaterial,
                                                       grilleMaterial, flameMaterial};
    // Where something stands on the ground
    const auto lift = [&](glm::vec2 at, float reach)
    {
        return SitePlan::Foot([this](float x, float z) { return m_terrain.Height(x, z); }, at, reach) - m_plan.origin.y;
    };

    mark("props");
    PRED_LOG_INFO(Gameplay, "Site type: {}, {} buildings, the pad at {:.0f} {:.0f}", SitePlan::TypeName(m_plan.type), m_plan.buildings.size(), m_plan.landing.x,
                  m_plan.landing.z);
    // How high the water stands in each building (FloodTops)
    const bool coldSite = m_look.biome == "frozen" || m_look.weather == "snow" || m_look.liquid == Look::Liquid::Ice || m_look.airless;
    std::vector<float> floodTops = shipDown || stationDown ? std::vector<float>(m_plan.buildings.size(), -1.0e9f) : FloodTops(seed, coldSite);
    // A cave joined to a building is one with it, water and all
    for (SitePlan::Cave& cave : m_plan.caves)
    {
        if (cave.sink.w > 0.0f)
        {
            cave.sink.y = m_terrain.Height(cave.sink.x, cave.sink.z) - SitePlan::Cave::kSinkDrop;
            PRED_LOG_INFO(Gameplay, "Site sinkhole: {:.1f} {:.1f}, {:.1f} wide, down {:.1f} m to a cave", cave.sink.x, cave.sink.z, cave.sink.w * 2.0f,
                          cave.sink.y + SitePlan::Cave::kSinkDrop - (cave.chambers.back().y - cave.chambers.back().w * 0.45f));
        }
        std::vector<std::pair<int, float>> ways{{cave.building, cave.mouth.y}};
        for (const SitePlan::Cave::Adit& join : cave.joins)
        {
            ways.emplace_back(join.building, join.mouth.y);
        }
        for (const auto& [b, sill] : ways)
        {
            if (b < 0 || static_cast<size_t>(b) >= floodTops.size())
            {
                continue;
            }
            const float top = floodTops[static_cast<size_t>(b)];
            if (top > sill + 0.02f && top > cave.water)
            {
                cave.water = top;
            }
        }
        for (const auto& [b, sill] : ways)
        {
            if (b >= 0 && static_cast<size_t>(b) < floodTops.size() && cave.water > sill + 0.02f)
            {
                const FacilityLayout& building = m_plan.buildings[static_cast<size_t>(b)];
                floodTops[static_cast<size_t>(b)] = std::max(floodTops[static_cast<size_t>(b)], std::min(cave.water, building.GroundLevel() - 0.02f));
            }
        }
    }
    const glm::vec2 siteMiddle = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(m_plan.size * 0.5f);
    const glm::vec3 grown = Growing(m_look) * 0.78f;
    const glm::vec3 tint = m_terrain.DrawnColour(siteMiddle.x, siteMiddle.y, m_look.ground, m_look.rock * 0.88f, Grassy(m_look) ? &grown : nullptr) * SiteTerrain::Paint(m_look.ground, m_look.rock * 0.88f);
    const Material earth = Surfaces::Apply(Material::Diffuse(tint, 1.0f), m_look.surface, 2.5f, 0.6f, true);
    // Each of them settled, and drawn up on a thread of its own
    struct Drawn
    {
        FacilityLayout layout;
        std::future<std::shared_ptr<FacilityMap::Prepared>> prepared;
    };
    std::vector<Drawn> drawings;
    drawings.reserve(m_plan.buildings.size());
    if (shipDown)
    {
        m_floods.assign(m_plan.buildings.size(), {-1, 0.0f});
        BuildWreck(seed, scene, meshes, physics, lights, ground);
    }
    if (stationDown)
    {
        BuildStationWreck(seed, scene, meshes, physics, ground);
    }
    for (size_t b = 0; !shipDown && b < m_plan.buildings.size(); ++b)
    {
        // Its windows as the world it stands on would have them
        FacilityLayout made = m_plan.buildings[b];
        const bool cold = m_look.biome == "frozen" || m_look.weather == "snow" || m_look.liquid == Look::Liquid::Ice || m_look.airless;
        if (cold || m_look.biome == "desert")
        {
            FacilityLayout::Outside& look = made.outside;
            if (look.windows != FacilityLayout::Outside::Windows::None)
            {
                look.windows = FacilityLayout::Outside::Windows::Punched;
                look.windowEvery = cold ? std::max(look.windowEvery, 2) : look.windowEvery;
                look.windowSize = cold ? 0.7f : 0.8f;
            }
        }
        made.outside.snowed = m_look.biome == "frozen" || m_look.weather == "snow";
        const bool neglected = made.condition != FacilityLayout::Condition::Kept && made.condition != FacilityLayout::Condition::Hurried;
        made.frozen = neglected && cold && !m_look.airless;
        m_plan.buildings[b].frozen = made.frozen;
        // Snowed under, left to the cold on a frozen world
        if (made.frozen && m_look.biome == "frozen" && m_stilts[b] <= 0.0f)
        {
            const float windAngle = WindAngle(seed);
            const glm::vec2 wind{std::cos(windAngle), std::sin(windAngle)};
            const glm::vec2 outs[4] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}};
            for (size_t side = 0; side < 4; ++side)
            {
                made.outside.drifted[side] = 3.0f * glm::mix(0.5f, 1.0f, glm::smoothstep(-0.3f, 0.8f, glm::dot(outs[side], wind)));
            }
            m_plan.buildings[b].outside.drifted = made.outside.drifted;
            PRED_LOG_INFO(Gameplay, "Site: building {} snowed under, its corner at {:.0f} {:.0f}, {}x{} cells", b, made.origin.x, made.origin.z, made.width,
                          made.depth);
        }
        // Its ways out through airlocks, where there is no air outside to breathe
        made.outside.airlocks = (m_look.airless || m_look.biome == "toxic" || m_terrain.Submerged()) && !made.ruin.Has() &&
                                (made.condition != FacilityLayout::Condition::Burnt || m_terrain.Submerged()) && !stationDown;
        made.outside.sealed = m_look.airless || m_look.biome == "toxic" || m_terrain.Submerged();
        m_plan.buildings[b].outside.sealed = made.outside.sealed;
        made.outside.canopies = made.outside.canopies && !made.outside.airlocks;
        m_plan.buildings[b].outside.airlocks = made.outside.airlocks; // Kept with the plan
        m_plan.buildings[b].outside.canopies = made.outside.canopies;
        // Not sealed on the sea's floor
        made.overgrown = neglected && !cold && !stationDown && !m_terrain.Submerged() && (m_look.biome == "temperate" || m_look.biome == "jungle" || m_look.biome == "oceanic");
        // Flooded, where the water stands in it (FloodTops)
        if (b < floodTops.size() && floodTops[b] > made.origin.y + 0.02f)
        {
            // Under the ground floor, in its basements
            made.flooded = std::clamp(static_cast<int>((floodTops[b] - made.origin.y) / FacilityLayout::kStorey), 0, m_terrain.Submerged() ? made.floors - 1 : std::max(made.ground - 1, 0)); // On the sea's floor, any of them
            made.floodDepth = std::min(floodTops[b] - (made.origin.y + static_cast<float>(made.flooded) * FacilityLayout::kStorey),
                                       FacilityLayout::kClearHeight - 0.08f);
            m_plan.buildings[b].flooded = made.flooded;
            m_plan.buildings[b].floodDepth = made.floodDepth;
            for (FacilityLayout::Lamp& lamp : made.lamps)
            {
                // A lamp at the ceiling
                if (lamp.floor < made.flooded || (lamp.floor == made.flooded && made.floodDepth > FacilityLayout::kClearHeight - 0.3f))
                {
                    lamp.mood = FacilityLayout::LampMood::Dead;
                }
            }
        }
        m_floods.emplace_back(made.flooded, made.floodDepth);
        Drawn& drawing = drawings.emplace_back();
        drawing.layout = std::move(made);
        drawing.prepared = LoadingThread( [&drawing] { return FacilityMap::Prepare(drawing.layout); });
    }
    for (size_t b = 0; b < drawings.size(); ++b)
    {
        const std::shared_ptr<FacilityMap::Prepared> prepared = LoadingAwait(drawings[b].prepared);
        AddBuilding(b, std::move(drawings[b].layout), earth, prepared, ground, scene, meshes, physics, lights);
    }

    ++m_seatsMade;
    mark("buildings");
    // What grows on the sea's floor, worked out meanwhile
    std::future<std::vector<SeaFloor::Cell>> seaGrowth;
    if (!groundOnly && m_terrain.Submerged())
    {
        seaGrowth = LoadingThread(
                               [this, seed]
                               {
                                   SeaFloor::Ground bed;
                                   bed.middle = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(m_plan.size * 0.5f);
                                   bed.reach = m_plan.size * 0.5f + 25.0f;
                                   bed.surface = m_terrain.WaterLevel();
                                   for (const FacilityLayout& building : m_plan.buildings)
                                   {
                                       const glm::vec2 half = glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * (FacilityLayout::kCell * 0.5f);
                                       bed.round.emplace_back(building.origin.x + half.x, building.origin.z + half.y, glm::length(half));
                                   }
                                   bed.round.emplace_back(m_plan.landing.x, m_plan.landing.z, 14.0f);
                                   bed.height = [this](float x, float z) { return m_terrain.Height(x, z); };
                                   const std::vector<Landmark::Placed> landmarks = Landmark::Scatter(seed, m_look.biome, m_look.terrain, m_plan, m_terrain);
                                   bed.clear = [this, &landmarks](const glm::vec2& at, float reach)
                                   {
                                       // Off whatever stands on the floor: tanks, pipes, masts, containers
                                       for (const SitePlan::Block& block : m_plan.blocks)
                                       {
                                           const glm::vec2 off = at - glm::vec2(block.centre.x, block.centre.z);
                                           const float c = std::cos(block.yaw);
                                           const float s = std::sin(block.yaw);
                                           const glm::vec2 own = glm::abs(glm::vec2(off.x * c - off.y * s, off.x * s + off.y * c)) - glm::vec2(block.size.x, block.size.z) * 0.5f;
                                           if (glm::length(glm::max(own, glm::vec2(0.0f))) < reach + 0.5f)
                                           {
                                               return false;
                                           }
                                       }
                                       for (const Landmark::Placed& landmark : landmarks)
                                       {
                                           if (glm::distance(at, glm::vec2(landmark.at.x, landmark.at.z)) < landmark.radius + reach)
                                           {
                                               return false;
                                           }
                                       }
                                       if (m_plan.OnBuilding(at, 1.5f) || glm::distance(at, glm::vec2(m_plan.landing.x, m_plan.landing.z)) < 14.0f)
                                       {
                                           return false;
                                       }
                                       // Nor over an airlock, or before its door
                                       for (const Lockout& airlock : m_airlocks)
                                       {
                                           const glm::vec2 before = airlock.inward * -3.0f;
                                           const glm::vec2 low = glm::vec2(airlock.min.x, airlock.min.z) + glm::min(before, glm::vec2(0.0f));
                                           const glm::vec2 high = glm::vec2(airlock.max.x, airlock.max.z) + glm::max(before, glm::vec2(0.0f));
                                           if (glm::distance(at, glm::clamp(at, low, high)) < reach + 0.6f)
                                           {
                                               return false;
                                           }
                                       }
                                       // Nor where a tube runs between the buildings
                                       for (const SitePlan::Tube& tube : m_plan.tubes)
                                       {
                                           for (size_t w = 0; w + 1 < tube.points.size(); ++w)
                                           {
                                               const glm::vec2 a{tube.points[w].x, tube.points[w].z};
                                               const glm::vec2 d = glm::vec2(tube.points[w + 1].x, tube.points[w + 1].z) - a;
                                               const float t = glm::clamp(glm::dot(at - a, d) / std::max(glm::dot(d, d), 1.0e-4f), 0.0f, 1.0f);
                                               if (glm::distance(at, a + d * t) < 4.0f)
                                               {
                                                   return false;
                                               }
                                           }
                                       }
                                       return true;
                                   };
                                   return SeaFloor::Grow(seed, bed);
                               });
    }
    // Outside
    MapBuilder builder(scene, meshes, &physics, m_tag + "_");
    m_meshLibrary = &meshes;
    builder.Track(&m_entities, &m_bodies, &m_meshHandles);
    // The ground, in pieces each drawn on its own
    builder.SetStructure(ground);
    // The passages joining buildings under the ground, if there are any
    if (!m_plan.tunnels.empty())
    {
        const Material wall = Surfaces::Apply(Material::Diffuse({0.42f, 0.44f, 0.42f}, 0.9f), "facility_wall", 3.0f, 0.3f);
        const Material floor = Surfaces::Apply(Material::Diffuse({0.22f, 0.23f, 0.24f}, 0.9f), "facility_floor", 3.0f, 0.3f);
        const Material roof = Surfaces::Apply(Material::Diffuse({0.30f, 0.30f, 0.31f}, 0.95f), "facility_ceiling", 3.0f, 0.3f);
        for (size_t t = 0; t < m_plan.tunnels.size(); ++t)
        {
            const SitePlan::Tunnel& tunnel = m_plan.tunnels[t];
            const std::vector<TunnelLamp> lamps = BuildTunnel(m_plan, tunnel, builder, wall, floor, roof);
            const float high = std::max(tunnel.from >= 0 && static_cast<size_t>(tunnel.from) < floodTops.size() ? floodTops[static_cast<size_t>(tunnel.from)] : -1.0e9f,
                                        tunnel.to >= 0 && static_cast<size_t>(tunnel.to) < floodTops.size() ? floodTops[static_cast<size_t>(tunnel.to)] : -1.0e9f);
            m_tunnelFloods.push_back(high > tunnel.floor + 0.02f ? high : -1.0e9f);
            PRED_LOG_INFO(Gameplay, "Site tunnel: building {} to {}, {} cells, from {} {} to {} {} (world {:.1f} {:.1f} to {:.1f} {:.1f}), its floor at {:.1f}", tunnel.from, tunnel.to,
                          tunnel.cells.size(), tunnel.cells.front().x, tunnel.cells.front().y, tunnel.cells.back().x, tunnel.cells.back().y,
                          m_plan.origin.x + (static_cast<float>(tunnel.cells.front().x) + 0.5f) * FacilityLayout::kCell,
                          m_plan.origin.z + (static_cast<float>(tunnel.cells.front().y) + 0.5f) * FacilityLayout::kCell,
                          m_plan.origin.x + (static_cast<float>(tunnel.cells.back().x) + 0.5f) * FacilityLayout::kCell,
                          m_plan.origin.z + (static_cast<float>(tunnel.cells.back().y) + 0.5f) * FacilityLayout::kCell, tunnel.floor);
            if (lights == nullptr)
            {
                continue;
            }
            const int circuit = 100 * (tunnel.from + 1);
            for (size_t i = 0; i < lamps.size(); ++i)
            {
                const uint32_t roll = Mix(seed, 0x7A44u + static_cast<uint32_t>(t * 64 + i));
                // Out, under the water standing in it
                const bool drowned = m_tunnelFloods[t] > lamps[i].at.y - 0.1f;
                const LightMood mood = drowned ? LightMood::Dead : roll % 29u == 0u ? LightMood::Flicker : LightMood::Steady;
                const int lamp = lamps[i].wall ? lights->Add(scene, meshes, LightKind::Wall, mood, lamps[i].at, lamps[i].direction, circuit, roll | 1u, 6.0f)
                                               : lights->Add(scene, meshes, LightKind::Ceiling, mood, lamps[i].at, glm::vec3(0.0f, -1.0f, 0.0f), circuit, roll | 1u, 5.0f);
                lights->Bound(lamp, lamps[i].low, lamps[i].high);
            }
        }
    }
    // The piles under any building raised on stilts
    {
        const Material grate = Surfaces::Apply(Material::Diffuse({0.38f, 0.39f, 0.4f}, 0.6f), "metal_grate", 1.0f, 0.4f);
        for (size_t b = 0; b < m_plan.buildings.size() && b < m_stilts.size(); ++b)
        {
            if (m_stilts[b] > 0.0f)
            {
                BuildStilts(m_plan.buildings[b], m_stilts[b], builder, supportMaterial, grate, !m_terrain.Submerged());
            }
        }
    }
    // The caves (SitePlan::Cave)
    MeshData caveMouthGround;
    if (!m_plan.caves.empty())
    {
        // The cave's own rock
        const Material caveRock = Surfaces::Apply(Material::Diffuse(glm::clamp(m_look.rock * 3.2f, glm::vec3(0.35f), glm::vec3(1.0f)), 0.8f), "basalt", 3.0f, 0.5f, true);
        for (size_t c = 0; c < m_plan.caves.size(); ++c)
        {
            const SitePlan::Cave& cave = m_plan.caves[c];
            BuildCave(cave, m_terrain, c < m_terrain.CaveOpenings().size() ? m_terrain.CaveOpenings()[c] : std::pair<glm::vec2, glm::vec2>{}, builder, caveRock,
                      caveMouthGround);
            const CaveWorks works = CaveWorks::Of(cave);
            CaveCaches(cave, works, m_placements);
            BuildCaveWorks(cave, works, builder);
            if (lights == nullptr)
            {
                continue;
            }
            for (size_t i = 0; i < works.lamps.size(); ++i)
            {
                const CaveWorks::Lamp& lamp = works.lamps[i];
                // The further in, the fewer still going
                const uint32_t roll = Mix(cave.seed, 0x1A3Eu + static_cast<uint32_t>(i));
                const uint32_t out = 8u + static_cast<uint32_t>(lamp.along * 30.0f);
                const LightMood mood = lamp.drowned || roll % 100u < out ? LightMood::Dead
                                     : roll % 100u < out + 10u           ? LightMood::Flicker
                                     : roll % 100u < out + 16u           ? LightMood::Failing
                                                                         : LightMood::Steady;
                lights->Add(scene, meshes, LightKind::Wall, mood, lamp.at, glm::vec3(0.0f, -1.0f, 0.0f), 100 * (cave.building + 1), roll | 1u, 8.5f);
            }
        }
    }
    const glm::vec3 cliffColour = m_look.rock * 0.88f;
    Material terrainMaterial = Surfaces::Apply(Material::Diffuse(SiteTerrain::Paint(m_look.ground, cliffColour), 1.0f), m_look.surface, 2.5f, 0.6f, true);
    terrainMaterial = Surfaces::ApplySteep(terrainMaterial, m_look.steep, 11.0f);
    if (!m_look.blend.empty())
    {
        terrainMaterial = Surfaces::ApplyBlend(terrainMaterial, m_look.blend, 3.0f, m_look.blendColour, m_look.blendShare,
                                               m_terrain.HasWater() ? m_look.blendShore : 0.0f);
    }
    terrainMaterial.soft = true;
    m_terrain.SetSecondLow(Surfaces::GathersLow(m_look.blend));
    m_terrain.SetCrusted(m_look.liquid == Look::Liquid::Acid);
    m_groundMaterial = terrainMaterial;
    m_cliffColour = cliffColour;
    // Made side by side, a row of pieces a thread
    struct Piece
    {
        MeshData mesh;
        PhysicsWorld::PreparedMesh shape;
    };
    const int chunks = m_terrain.Chunks();
    const bool grassy = Grassy(m_look);
    const glm::vec3 growing = Growing(m_look);
    const glm::vec3 grassColour = glm::mix(growing, m_look.ground, 0.3f) * 1.05f;
    // The ground under it a deeper green
    const glm::vec3 grownOver = growing * 0.78f;
    m_grownOver = grownOver;
    m_grassy = grassy;
    std::vector<Piece> pieces(static_cast<size_t>(chunks * chunks));
    {
        std::vector<std::future<void>> rows;
        for (int cz = 0; cz < chunks; ++cz)
        {
            rows.push_back(LoadingThread( [&, cz]
                                      {
                                          for (int cx = 0; cx < chunks; ++cx)
                                          {
                                              Piece& piece = pieces[static_cast<size_t>(cz * chunks + cx)];
                                              piece.mesh = m_terrain.Mesh(cx, cz, m_look.ground, cliffColour, grassy ? &grownOver : nullptr);
                                              if (!piece.mesh.indices.empty() && m_terrain.InReach(cx, cz))
                                              {
                                                  piece.shape = PhysicsWorld::PrepareMesh(piece.mesh);
                                              }
                                          }
                                      }));
        }
        for (std::future<void>& row : rows)
        {
            LoadingAwait(row);
        }
    }
    // The floor of a cave is its own rock and grit, the land's ground lying only where the day gets in
    Material cavernFloor = Surfaces::Apply(Material::Diffuse(glm::vec3(1.0f), 1.0f), "rock_ground", 3.0f, 0.5f, true);
    cavernFloor = Surfaces::ApplySteep(cavernFloor, "basalt", 9.0f);
    for (Piece& piece : pieces)
    {
        if (piece.mesh.indices.empty())
        {
            continue;
        }
        if (caverned)
        {
            MeshData inside;
            MeshData outside;
            std::vector<int> in(piece.mesh.vertices.size(), -1);
            std::vector<int> out(piece.mesh.vertices.size(), -1);
            for (size_t t = 0; t + 2 < piece.mesh.indices.size(); t += 3)
            {
                const glm::vec3 middle = (piece.mesh.vertices[piece.mesh.indices[t]].position + piece.mesh.vertices[piece.mesh.indices[t + 1]].position +
                                          piece.mesh.vertices[piece.mesh.indices[t + 2]].position) / 3.0f;
                const float wall = m_plan.cavern.Wall(middle.x, middle.z);
                // Inside the rock itself it is never seen
                if (wall > 6.0f && wall < 11.0f)
                {
                    continue;
                }
                MeshData& into = wall <= 6.0f ? inside : outside;
                std::vector<int>& placed = wall <= 6.0f ? in : out;
                for (size_t k = 0; k < 3; ++k)
                {
                    const uint32_t index = piece.mesh.indices[t + k];
                    if (placed[index] < 0)
                    {
                        placed[index] = static_cast<int>(into.vertices.size());
                        into.vertices.push_back(piece.mesh.vertices[index]);
                    }
                    into.indices.push_back(static_cast<uint32_t>(placed[index]));
                }
            }
            for (MeshVertex& vertex : inside.vertices)
            {
                const glm::vec3 p = vertex.position;
                const float tone = 0.72f + 0.45f * Sdf::Fbm({p.x * 0.08f, 0.0f, p.z * 0.08f}, seed + 71u, 3);
                const float worn = m_terrain.Worn(p.x, p.z);
                const glm::vec3 grit = CavernRock(m_look) * tone * glm::mix(1.0f, 0.75f, worn);
                const glm::vec3 soil = grassy ? grownOver : m_look.ground;
                vertex.color = PaintVertex(glm::clamp(glm::mix(grit, soil, 0.7f * m_plan.cavern.Lit(p.x, p.z) * (1.0f - worn)), glm::vec3(0.0f), glm::vec3(1.0f)));
            }
            if (!inside.indices.empty())
            {
                builder.AddMesh("site_cavern_floor", Transform{}, inside, cavernFloor, false);
            }
            if (!outside.indices.empty())
            {
                builder.AddMesh("site_ground", Transform{}, outside, terrainMaterial, false);
            }
            if (piece.shape.Valid())
            {
                m_bodies.push_back(physics.CreateMeshBody(piece.shape, Transform{}));
            }
            continue;
        }
        builder.AddMesh("site_ground", Transform{}, piece.mesh, terrainMaterial, piece.shape);
    }
    m_cavernOver.clear();
    if (caverned)
    {
        BuildCavern(m_plan.cavern, m_terrain, m_look, seed, builder, terrainMaterial, grassy ? &grownOver : nullptr, cliffColour, m_entities, m_cavernOver);
    }
    if (!caveMouthGround.indices.empty())
    {
        for (MeshVertex& vertex : caveMouthGround.vertices)
        {
            const glm::vec3 c = glm::clamp(m_terrain.Colour(vertex.position.x, vertex.position.z, vertex.normal, m_look.ground, cliffColour, grassy ? &grownOver : nullptr),
                                           glm::vec3(0.0f), glm::vec3(1.0f));
            const auto channel = [](float v) { return static_cast<uint32_t>(v * 255.0f + 0.5f); };
            vertex.color = channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (255u << 24);
            vertex.uv = {m_terrain.SecondLean(vertex.position.x, vertex.position.z), SiteTerrain::kLeanKnown};
        }
        builder.AddMesh("site_ground_mouth", Transform{}, caveMouthGround, terrainMaterial, true);
    }
    for (const SitePlan::Road& road : m_plan.roads)
    {
        if (road.rutted)
        {
            const MeshData laid = LoadingAside([&] { return m_terrain.RoadMesh(road, m_look.ground, cliffColour, grassy ? &grownOver : nullptr); });
            builder.AddMesh("site_road", Transform{}, laid, Surfaces::Apply(Material::Diffuse(glm::vec3(1.0f), 1.0f), "regolith", 3.0f, 0.5f, true), false);
        }
    }
    // The earth banked against any building set into a hillside
    for (const FacilityLayout& building : m_plan.buildings)
    {
        const MeshData bank = LoadingAside([&] { return m_terrain.Bank(building, m_look.ground, cliffColour, grassy ? &grownOver : nullptr); });
        if (!bank.indices.empty())
        {
            builder.AddMesh("site_bank", Transform{}, bank, terrainMaterial, true);
        }
    }
    mark("ground");
    m_farLand.clear();
    const auto layFar = [&](const MeshData& whole, const char* name, const char* called, const Material& material)
    {
        const std::vector<MeshData> squares = LoadingAside([&] { return SiteTerrain::InSquares(whole); });
        for (size_t i = 0; i < squares.size(); ++i)
        {
            const MeshHandle mesh = meshes.Upload(squares[i], m_tag + called + "#" + std::to_string(i));
            m_meshHandles.push_back(mesh);
            const Entity entity = scene.CreateMeshEntity(name, Transform{}, mesh, material);
            if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
            {
                renderer->castsShadow = false;
                renderer->blocksSky = false;
                renderer->farVisible = true;
                renderer->ignoresHiddenRegions = true; // ShowFarLand hides it
            }
            m_entities.push_back(entity);
            m_farLand.push_back(entity);
        }
    };
    // The land round it to the horizon (SiteTerrain::FarMesh)
    {
        const MeshData far = LoadingAside([&] { return m_terrain.FarMesh(m_look.ground, cliffColour, grassy ? &grownOver : nullptr); });
        // Its edge: the ground's height along it on average
        m_farRimHeight = m_plan.origin.y;
        m_farRimReach = 0.0f;
        {
            const glm::vec2 middle = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(m_plan.size * 0.5f);
            float outermost = 0.0f;
            for (const MeshVertex& vertex : far.vertices)
            {
                const glm::vec2 off = glm::abs(glm::vec2(vertex.position.x, vertex.position.z) - middle);
                outermost = std::max(outermost, std::max(off.x, off.y));
            }
            // Its colour on average, too
            glm::dvec3 colours{0.0};
            for (const MeshVertex& vertex : far.vertices)
            {
                colours += glm::dvec3(static_cast<double>(vertex.color & 0xffu), static_cast<double>((vertex.color >> 8) & 0xffu),
                                      static_cast<double>((vertex.color >> 16) & 0xffu)) / 255.0;
            }
            if (!far.vertices.empty())
            {
                m_farAverage = glm::vec3(colours / static_cast<double>(far.vertices.size()));
            }
            double height = 0.0;
            double reach = 0.0;
            int count = 0;
            for (const MeshVertex& vertex : far.vertices)
            {
                const glm::vec2 off = glm::vec2(vertex.position.x, vertex.position.z) - middle;
                if (std::max(std::abs(off.x), std::abs(off.y)) > outermost * 0.98f)
                {
                    height += vertex.position.y;
                    reach += glm::length(off);
                    ++count;
                }
            }
            if (count > 0)
            {
                m_farRimHeight = static_cast<float>(height / count);
                m_farRimReach = static_cast<float>(reach / count);
            }
        }
        layFar(far, "site_far_land", "_far_land", terrainMaterial);
    }
    // The high ground on its skyline
    {
        // Snow from its foot up where it freezes, higher the warmer it is
        const bool snows = !m_look.airless && m_look.temperature < 24.0f && m_look.liquid != Look::Liquid::Lava && m_look.liquid != Look::Liquid::Acid;
        const float snowLine = snows ? std::max(m_look.temperature, 0.0f) * 45.0f + 40.0f : 1.0e6f;
        const MeshData range = LoadingAside([&] { return m_terrain.RangeMesh(m_look.ground, cliffColour, grassy ? &grownOver : nullptr, snowLine); });
        Material high = terrainMaterial;
        high.baseColor = SiteTerrain::RangePaint(m_look.ground, cliffColour);
        layFar(range, "site_far_range", "_far_range", high);
    }
    mark("far land");
    // The water standing in its flooded buildings (FacilityLayout::flooded)
    m_indoorWater = MeshHandle{};
    {
        MeshData indoor;
        m_pools.clear();
        for (size_t b = 0; m_terrain.Submerged() && b < m_plan.buildings.size(); ++b)
        {
            const FacilityLayout& building = m_plan.buildings[b];
            if (!building.HasMoonPool())
            {
                continue;
            }
            const glm::vec3 middle = FacilityMap::ToWorld(building, 0, glm::vec2(building.moonPool) + glm::vec2(0.5f));
            Pool pool;
            pool.min = glm::vec2(middle.x, middle.z) - glm::vec2(FacilityMap::kPoolHalf);
            pool.max = glm::vec2(middle.x, middle.z) + glm::vec2(FacilityMap::kPoolHalf);
            pool.surface = building.origin.y - FacilityMap::kPoolWater;
            pool.building = static_cast<int>(b);
            const bool flooded = b < m_floods.size() && m_floods[b].first == 0;
            if (flooded)
            {
                pool.surface = building.origin.y + m_floods[b].second;
            }
            m_pools.push_back(pool);
            if (flooded)
            {
                continue;
            }
            const auto first = static_cast<uint32_t>(indoor.vertices.size());
            const float deep = pool.surface - m_terrain.Height(middle.x, middle.z);
            for (const glm::vec2 corner : {pool.min, glm::vec2(pool.max.x, pool.min.y), glm::vec2(pool.min.x, pool.max.y), pool.max})
            {
                MeshVertex vertex;
                vertex.position = {corner.x, pool.surface, corner.y};
                vertex.normal = {0.0f, 1.0f, 0.0f};
                vertex.uv = {deep, 0.0f};
                indoor.vertices.push_back(vertex);
            }
            indoor.indices.insert(indoor.indices.end(), {first, first + 2, first + 1, first + 1, first + 2, first + 3});
            glm::vec2 lo;
            glm::vec2 hi;
            SitePlan::Footprint(building, 0.0f, lo, hi);
            PRED_LOG_INFO(Gameplay, "Site building {} (from {:.0f} {:.0f} to {:.0f} {:.0f}): its moon pool at {:.1f} {:.1f} {:.1f}, {:.1f} m over the floor of the sea, the sea {:.1f} m over that", b, lo.x, lo.y, hi.x, hi.y, middle.x, pool.surface, middle.z, deep, m_terrain.WaterLevel() - pool.surface);
        }
        for (size_t b = 0; b < m_plan.buildings.size() && b < m_floods.size(); ++b)
        {
            const auto [storey, depth] = m_floods[b];
            if (storey < 0)
            {
                continue;
            }
            const FacilityLayout& building = m_plan.buildings[b];
            const float level = FacilityMap::ToWorld(building, storey, glm::vec2(0.0f)).y + depth;
            const float deep = std::min(level - FacilityMap::ToWorld(building, 0, glm::vec2(0.0f)).y, 80.0f);
            for (int z = 0; z < building.depth; ++z)
            {
                for (int x = 0; x < building.width; ++x)
                {
                    const FacilityLayout::Cell cell = building.At(storey, x, z);
                    if (cell == FacilityLayout::Cell::Solid || cell == FacilityLayout::Cell::Outside)
                    {
                        continue;
                    }
                    const glm::vec3 lo = FacilityMap::ToWorld(building, storey, glm::vec2(static_cast<float>(x), static_cast<float>(z)));
                    const glm::vec3 hi = FacilityMap::ToWorld(building, storey, glm::vec2(static_cast<float>(x + 1), static_cast<float>(z + 1)));
                    const auto first = static_cast<uint32_t>(indoor.vertices.size());
                    for (const glm::vec2 corner : {glm::vec2(lo.x, lo.z), glm::vec2(hi.x, lo.z), glm::vec2(lo.x, hi.z), glm::vec2(hi.x, hi.z)})
                    {
                        MeshVertex vertex;
                        vertex.position = {corner.x, level, corner.y};
                        vertex.normal = {0.0f, 1.0f, 0.0f};
                        vertex.uv = {deep, 0.0f};
                        indoor.vertices.push_back(vertex);
                    }
                    indoor.indices.insert(indoor.indices.end(), {first, first + 2, first + 1, first + 1, first + 2, first + 3});
                }
            }
            PRED_LOG_INFO(Gameplay, "Site building {} flooded: storey {} under {:.2f} m, its surface at {:.2f}", b, storey, depth, level);
        }
        // In the passages it has run through (FloodTops)
        for (size_t t = 0; t < m_plan.tunnels.size() && t < m_tunnelFloods.size(); ++t)
        {
            const SitePlan::Tunnel& tunnel = m_plan.tunnels[t];
            if (m_tunnelFloods[t] <= tunnel.floor)
            {
                continue;
            }
            const float level = std::min(m_tunnelFloods[t], tunnel.floor + kTunnelClear - 0.05f);
            for (const glm::ivec2 c : tunnel.cells)
            {
                const glm::vec2 lo = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(c) * FacilityLayout::kCell;
                const glm::vec2 hi = lo + glm::vec2(FacilityLayout::kCell);
                const auto first = static_cast<uint32_t>(indoor.vertices.size());
                for (const glm::vec2 corner : {glm::vec2(lo.x, lo.y), glm::vec2(hi.x, lo.y), glm::vec2(lo.x, hi.y), glm::vec2(hi.x, hi.y)})
                {
                    MeshVertex vertex;
                    vertex.position = {corner.x, level, corner.y};
                    vertex.normal = {0.0f, 1.0f, 0.0f};
                    vertex.uv = {level - tunnel.floor, 0.0f};
                    indoor.vertices.push_back(vertex);
                }
                indoor.indices.insert(indoor.indices.end(), {first, first + 2, first + 1, first + 1, first + 2, first + 3});
            }
            PRED_LOG_INFO(Gameplay, "Site tunnel {} flooded: its surface at {:.2f}, {:.2f} over its floor", t, level, level - tunnel.floor);
        }
        // In its flooded caves (SitePlan::Cave::water)
        for (size_t c = 0; c < m_plan.caves.size(); ++c)
        {
            const SitePlan::Cave& cave = m_plan.caves[c];
            if (cave.water < cave.bottom)
            {
                continue;
            }
            constexpr float kStep = 0.5f;
            const auto open = [&](float x, float z) { return cave.Distance({x, cave.water - 0.02f, z}) < 0.0f; };
            size_t squares = 0;
            const auto fill = [&]
            {
                for (float z = cave.min.z; z < cave.max.z; z += kStep)
                {
                    for (float x = cave.min.x; x < cave.max.x; x += kStep)
                    {
                        if (!open(x, z) && !open(x + kStep, z) && !open(x, z + kStep) && !open(x + kStep, z + kStep))
                        {
                            continue;
                        }
                        const auto first = static_cast<uint32_t>(indoor.vertices.size());
                        for (const glm::vec2 corner : {glm::vec2(x, z), glm::vec2(x + kStep, z), glm::vec2(x, z + kStep), glm::vec2(x + kStep, z + kStep)})
                        {
                            MeshVertex vertex;
                            vertex.position = {corner.x, cave.water, corner.y};
                            vertex.normal = {0.0f, 1.0f, 0.0f};
                            vertex.uv = {std::clamp(-cave.Distance({corner.x, cave.water - 0.02f, corner.y}), 0.0f, cave.water - cave.bottom), 0.0f};
                            indoor.vertices.push_back(vertex);
                        }
                        indoor.indices.insert(indoor.indices.end(), {first, first + 2, first + 1, first + 1, first + 2, first + 3});
                        ++squares;
                    }
                }
            };
            LoadingAside(fill);
            PRED_LOG_INFO(Gameplay, "Site cave {} flooded: its surface at {:.2f}, {:.2f} over its lowest floor, {} squares", c, cave.water,
                          cave.water - cave.bottom, squares);
        }
        if (!indoor.indices.empty())
        {
            m_indoorWater = meshes.Upload(indoor, m_tag + "_indoor_water");
            m_meshHandles.push_back(m_indoorWater);
        }
        // Each lockout's own surface
        for (size_t k = 0; k < m_lockouts.size(); ++k)
        {
            Lockout& lockout = m_lockouts[k];
            MeshData sheet;
            for (const glm::vec2 corner : {glm::vec2(lockout.min.x, lockout.min.z), glm::vec2(lockout.max.x, lockout.min.z), glm::vec2(lockout.min.x, lockout.max.z),
                                           glm::vec2(lockout.max.x, lockout.max.z)})
            {
                MeshVertex vertex;
                vertex.position = {corner.x, lockout.min.y, corner.y};
                vertex.normal = {0.0f, 1.0f, 0.0f};
                vertex.uv = {2.0f, 0.0f};
                sheet.vertices.push_back(vertex);
            }
            sheet.indices = {0, 2, 1, 1, 2, 3};
            lockout.water = meshes.Upload(sheet, m_tag + "_lockout_water_" + std::to_string(k));
            m_meshHandles.push_back(lockout.water);
            PRED_LOG_INFO(Gameplay, "Site lockout {}: from {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}, its doors {} and {}", k, lockout.min.x, lockout.min.y, lockout.min.z,
                          lockout.max.x, lockout.max.y, lockout.max.z, lockout.inner, lockout.outer);
        }
    }
    // Its water, if it has any (SiteTerrain::WaterMesh)
    m_waterMesh = MeshHandle{};
    if (m_terrain.HasWater() || m_terrain.HasStreams())
    {
        m_terrain.FindFalls();
        m_terrain.FreezeFalls(m_look.liquid == Look::Liquid::Ice);
        const MeshData water = LoadingAside([this] { return m_terrain.WaterMesh(); });
        if (!water.indices.empty())
        {
            m_waterMesh = meshes.Upload(water, m_tag + "_water");
            m_meshHandles.push_back(m_waterMesh);
            PRED_LOG_INFO(Gameplay, "Site water: {} at {:.1f}", m_look.liquid == Look::Liquid::Lava ? "lava" : m_look.liquid == Look::Liquid::Acid ? "acid" : m_look.liquid == Look::Liquid::Ice ? "ice" : "water",
                          m_terrain.WaterLevel());
            // Frozen, it is ground
            if (m_look.liquid == Look::Liquid::Ice)
            {
                // Only as far out as anybody can go, a margin past it
                MeshData walked;
                m_iceSheet = water;
                MeshData sound;
                if (!groundOnly)
                {
                    std::vector<MeshData> cutOut;
                    const std::vector<ThinIce> thin = ThinIce::Plan(m_plan, m_terrain, seed);
                    ThinIce::Cut(water, thin, sound, cutOut);
                    for (size_t k = 0; k < thin.size(); ++k)
                    {
                        if (cutOut[k].indices.empty())
                        {
                            continue;
                        }
                        IcePlace place;
                        place.ice = thin[k];
                        place.body = physics.CreateMeshBody(cutOut[k], Transform{});
                        physics.SetTag(place.body, Surfaces::StepOfSet("ice_cliff", false));
                        m_bodies.push_back(place.body);
                        m_ice.push_back(std::move(place));
                    }
                    PRED_LOG_INFO(Gameplay, "Site ice: thin in {} places", m_ice.size());
                }
                const MeshData& sheet = groundOnly ? water : sound;
                const glm::vec2 middle = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(m_plan.size * 0.5f);
                const float reach = m_terrain.Extent() * 0.5f + 100.0f;
                const auto within = [&](uint32_t index)
                {
                    const glm::vec3& at = sheet.vertices[index].position;
                    return std::abs(at.x - middle.x) < reach && std::abs(at.z - middle.y) < reach;
                };
                std::vector<uint32_t> remap(sheet.vertices.size(), UINT32_MAX);
                for (size_t t = 0; t + 2 < sheet.indices.size(); t += 3)
                {
                    if (!within(sheet.indices[t]) || !within(sheet.indices[t + 1]) || !within(sheet.indices[t + 2]))
                    {
                        continue;
                    }
                    for (size_t k = 0; k < 3; ++k)
                    {
                        const uint32_t index = sheet.indices[t + k];
                        if (remap[index] == UINT32_MAX)
                        {
                            remap[index] = static_cast<uint32_t>(walked.vertices.size());
                            walked.vertices.push_back(sheet.vertices[index]);
                        }
                        walked.indices.push_back(remap[index]);
                    }
                }
                if (!walked.indices.empty())
                {
                    m_iceBody = physics.CreateMeshBody(walked, Transform{});
                    physics.SetTag(m_iceBody, Surfaces::StepOfSet("ice_cliff", false));
                    m_bodies.push_back(m_iceBody);
                    m_iceWalked = std::move(walked);
                }
            }
        }
        // Lava lights what is round it
        if (m_look.liquid == Look::Liquid::Lava && lights != nullptr)
        {
            constexpr float kCell = 14.0f;
            constexpr size_t kMostGlows = 56;
            const glm::vec2 from = m_terrain.Min() - glm::vec2(40.0f);
            const int cells = static_cast<int>((m_terrain.Extent() + 80.0f) / kCell);
            std::vector<glm::vec2> shores;
            for (int j = 0; j < cells; ++j)
            {
                for (int i = 0; i < cells; ++i)
                {
                    const glm::vec2 at = from + (glm::vec2(static_cast<float>(i), static_cast<float>(j)) + 0.5f) * kCell;
                    if (m_terrain.WaterDepth(at.x, at.y) < 0.2f)
                    {
                        continue;
                    }
                    // Dry ground somewhere within a cell of it
                    bool shore = false;
                    for (int k = 0; k < 8 && !shore; ++k)
                    {
                        const float angle = static_cast<float>(k) * 0.785398f;
                        const glm::vec2 out = at + glm::vec2(std::cos(angle), std::sin(angle)) * kCell;
                        shore = m_terrain.WaterDepth(out.x, out.y) < 0.0f;
                    }
                    if (shore)
                    {
                        shores.push_back(at);
                    }
                }
            }
            const glm::vec2 middle{m_plan.origin.x + m_plan.size * 0.5f, m_plan.origin.z + m_plan.size * 0.5f};
            std::sort(shores.begin(), shores.end(), [&](const glm::vec2& a, const glm::vec2& b) { return glm::distance(a, middle) < glm::distance(b, middle); });
            shores.resize(std::min(shores.size(), kMostGlows));
            for (const glm::vec2& at : shores)
            {
                lights->AddLamp({at.x, m_terrain.WaterLevel() + 1.5f, at.y}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.4f, 0.09f}, 90.0f, 24.0f, 180.0f, 180.0f);
            }
            if (!shores.empty())
            {
                PRED_LOG_INFO(Gameplay, "Site lava: {} glows along its shores, the nearest at {:.0f} {:.0f} {:.0f}", shores.size(), shores[0].x,
                              m_terrain.WaterLevel(), shores[0].y);
            }
        }
    }
    builder.BeginBatching(24.0f);
    int containers = 0;
    uint32_t rocks = 0;
    for (const SitePlan::Block& block : m_plan.blocks)
    {
        // An outpost's own things are its own
        if (groundOnly)
        {
            break;
        }
        Transform transform;
        transform.position = block.centre;
        if (block.kind == Kind::Rock || block.kind == Kind::Debris || block.kind == Kind::SpoilHeap)
        {
            // From the lowest of the ground under its corners, however it is turned
            transform.position.y += lift({block.centre.x, block.centre.z}, std::max(block.size.x, block.size.z) * 0.5f);
        }
        transform.rotation = glm::angleAxis(block.yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(block.tip, glm::vec3(1.0f, 0.0f, 0.0f));
        // The pipework too, which runs into the side of each building it joins
        const bool terrain = block.kind == Kind::Rock || block.kind == Kind::Pad ||
                             block.kind == Kind::PipeX || block.kind == Kind::PipeZ || block.kind == Kind::Support || block.kind == Kind::Elbow ||
                             block.kind == Kind::Collar || block.kind == Kind::Debris;
        builder.SetStructure(terrain ? ground : 0);
        // Pipes in the air are no roof to the ground under them
        builder.SetBlocksSky(block.kind != Kind::PipeX && block.kind != Kind::PipeZ && block.kind != Kind::Elbow && block.kind != Kind::Support && block.kind != Kind::Collar);
        if (SiteStructures::Is(block.kind))
        {
            builder.SetStructure(ground);
            SiteStructures::House house;
            const uint32_t own = Mix(seed, 0x57AC7u + static_cast<uint32_t>(&block - m_plan.blocks.data()));
            SiteStructures::Build(block, transform.position - glm::vec3(0.0f, block.size.y * 0.5f, 0.0f), builder, structureMaterials, own, &house);
            for (const Ladder& ladder : house.ladders)
            {
                m_ladders.push_back(ladder);
                PRED_LOG_INFO(Gameplay, "Site structure's ladder site_ladder {}", m_ladders.size() - 1);
            }
            if (block.kind == Kind::Headframe)
            {
                m_sheds.emplace_back(house.low, house.high);
                m_placements.items.insert(m_placements.items.end(), house.items.begin(), house.items.end());
                m_placements.ammoCrates.insert(m_placements.ammoCrates.end(), house.crates.begin(), house.crates.end());
                for (size_t k = 0; lights != nullptr && k < house.lamps.size(); ++k)
                {
                    lights->Add(scene, meshes, LightKind::Ceiling, house.mood, house.lamps[k], glm::vec3(0.0f, -1.0f, 0.0f), 0, Mix(own, static_cast<uint32_t>(k)) | 1u, 8.0f);
                }
                PRED_LOG_INFO(Gameplay, "Site winder house at {:.0f} {:.0f} {:.0f}, {} things in it", (house.low.x + house.high.x) * 0.5f, house.low.y, (house.low.z + house.high.z) * 0.5f,
                              house.items.size() + house.crates.size());
            }
            PRED_LOG_INFO(Gameplay, "Site structure {} at {:.0f} {:.0f} {:.0f}, {:.0f} m high", static_cast<int>(block.kind), block.centre.x, block.centre.y - block.size.y * 0.5f, block.centre.z, block.size.y);
            builder.SetStructure(0);
            continue;
        }
        switch (block.kind)
        {
        case Kind::Rock:
        {
            // A boulder (SiteScatter's)
            MeshData rock = SiteScatter::Shape(SiteScatter::Kind::Boulder, static_cast<int>(rocks % 8u), Mix(seed, 0xB0u + rocks));
            ++rocks;
            const AABB bounds = rock.ComputeBounds();
            const glm::vec3 fit = block.size / glm::max(bounds.max - bounds.min, glm::vec3(0.01f));
            const glm::vec3 middle{(bounds.min.x + bounds.max.x) * 0.5f, bounds.min.y, (bounds.min.z + bounds.max.z) * 0.5f};
            for (MeshVertex& vertex : rock.vertices)
            {
                vertex.position = (vertex.position - middle) * fit;
                vertex.normal = glm::normalize(vertex.normal / fit);
            }
            Transform foot = transform;
            foot.position.y -= block.size.y * 0.5f + 0.1f;
            builder.AddMesh(NameOf(block.kind), foot, rock, rockMaterial);
            break;
        }
        case Kind::Container:
        {
            // A freight container (Cargo) the size of the block
            const bool alongZ = block.size.z >= block.size.x;
            const glm::vec3 colour = kContainerColours[static_cast<size_t>(Mix(seed, static_cast<uint32_t>(containers++)) % std::size(kContainerColours))];
            Transform foot = transform;
            foot.position.y -= block.size.y * 0.5f;
            foot.rotation = transform.rotation * glm::angleAxis(alongZ ? 0.0f : glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
            for (const auto& [material, mesh] : Cargo::Drawn(Cargo::ShippingContainer(alongZ ? block.size.z : block.size.x, colour)))
            {
                builder.AddMesh(NameOf(block.kind), foot, mesh, material, false);
            }
            m_bodies.push_back(physics.CreateBox(block.size * 0.5f, transform, BodyMotion::Static));
            break;
        }
        case Kind::Pad:
            if (m_terrain.Submerged())
            {
                // Floating on the sea over a site on its floor
                const glm::vec2 along = glm::vec2(m_plan.rampFoot.position.x - m_plan.landing.x, m_plan.rampFoot.position.z - m_plan.landing.z);
                const Material deckMaterial = Surfaces::ApplyWorn(Material::Diffuse({0.3f, 0.31f, 0.32f}, 0.55f), "deck_plate", 2.0f, 0.4f);
                const Material floatMaterial = Surfaces::Apply(Material::Diffuse({0.72f, 0.36f, 0.08f}, 0.5f), "helmet_composite", 2.0f, 0.0f);
                std::vector<PontoonLamp> padLamps;
                m_haveDeck = true;
                m_deckMiddle = m_plan.landing;
                m_deckAlong = glm::normalize(glm::length(along) > 0.1f ? along : glm::vec2(0.0f, 1.0f));
                m_deckTop = m_plan.landing.y - 0.5f;
                builder.SetStructure(ground);
                BuildPontoon(m_plan.landing, glm::length(along) > 0.1f ? along : glm::vec2(0.0f, 1.0f), m_plan.landing.y - 0.5f, m_terrain.WaterLevel(),
                             m_terrain.Height(m_plan.landing.x, m_plan.landing.z) - 1.5f, builder,
                             deckMaterial, floatMaterial, supportMaterial, hazardMaterial, m_ladders, padLamps, m_seaPosts);
                for (size_t k = 0; lights != nullptr && k < padLamps.size(); ++k)
                {
                    const PontoonLamp& lamp = padLamps[k];
                    if (lamp.beacon)
                    {
                        lights->Add(scene, meshes, LightKind::Emergency, LightMood::Pulse, lamp.at, lamp.direction, 0, Mix(seed, 0x9A0D0u + static_cast<uint32_t>(k)) | 1u, 6.0f);
                    }
                    else
                    {
                        lights->Add(scene, meshes, LightKind::Area, LightMood::Steady, lamp.at, lamp.direction, 0, Mix(seed, 0x9A0D1u + static_cast<uint32_t>(k)) | 1u, 22.0f);
                    }
                }
                // What is built on to it
                const SitePads::Layout onto = SitePads::PlanAtSea(Mix(seed, 0x9AD5Eu), kPontoonHalf, kPontoonDeck);
                for (const SitePads::Climb& climb : onto.climbs)
                {
                    const glm::vec2 fwd2 = m_deckAlong;
                    const glm::vec2 right2{fwd2.y, -fwd2.x};
                    const glm::vec2 edge = glm::vec2(m_plan.landing.x, m_plan.landing.z) + right2 * climb.edge.x + fwd2 * climb.edge.y;
                    const glm::vec2 out = right2 * climb.out.x + fwd2 * climb.out.y;
                    const float down = kPontoonDeck + climb.top + 2.2f;
                    BuildSeaLadder({edge.x, m_deckTop + climb.top - down, edge.y}, {out.x, 0.0f, out.y}, down, builder, supportMaterial, m_ladders);
                }
                SitePads::Build(onto, glm::vec3(m_plan.landing.x, m_deckTop, m_plan.landing.z), m_deckAlong,
                                m_deckTop - m_terrain.Height(m_plan.landing.x, m_plan.landing.z) + 1.5f, builder,
                                {padMaterial, deckMaterial, supportMaterial, hazardMaterial, padLens});
                builder.SetStructure(0);
                break;
            }
            SitePads::Build(m_plan.pad, glm::vec3(block.centre.x, m_plan.origin.y, block.centre.z), m_plan.PadWay(), 0.5f, builder,
                            {padMaterial, padMaterial, supportMaterial, hazardMaterial, padLens});
            break;
        case Kind::Support:
        {
            // A post on a foot plate, and a saddle across its top the pipe lies in
            const float high = block.size.y;
            const float across = block.size.z;
            const glm::vec3 foot = transform.position - glm::vec3(0.0f, high * 0.5f, 0.0f);
            Transform part = transform;
            // Standing on its plate
            part.position = foot + glm::vec3(0.0f, (high + 0.06f) * 0.5f, 0.0f);
            builder.AddBox(NameOf(block.kind), part, {0.22f, high - 0.06f, 0.22f}, supportMaterial);
            part.position = foot + glm::vec3(0.0f, 0.03f, 0.0f);
            builder.AddBox(NameOf(block.kind), part, {0.5f, 0.06f, 0.5f}, supportMaterial);
            // The saddle a little up round the pipe's underside
            part.position = foot + glm::vec3(0.0f, high + 0.09f, 0.0f);
            builder.AddBox(NameOf(block.kind), part, {0.24f, 0.18f, across}, supportMaterial);
            // A cheek up either side of the pipe from it
            for (const float s : {-1.0f, 1.0f})
            {
                part.position = foot + glm::vec3(0.0f, high + 0.275f, 0.0f) + transform.rotation * glm::vec3(0.0f, 0.0f, s * (across * 0.5f - 0.05f));
                builder.AddBox(NameOf(block.kind), part, {0.2f, 0.45f, 0.05f}, supportMaterial);
            }
            for (const float s : {-1.0f, 1.0f})
            {
                // From partway up the post out to under the saddle's end
                const glm::vec3 low = foot + glm::vec3(0.0f, high - 0.7f, 0.0f);
                // Up into the saddle
                const glm::vec3 up = foot + glm::vec3(0.0f, high + 0.08f, 0.0f) + transform.rotation * glm::vec3(0.0f, 0.0f, s * (across * 0.5f - 0.1f));
                const glm::vec3 run = up - low;
                Transform brace;
                brace.position = (low + up) * 0.5f;
                brace.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run));
                builder.AddMesh(NameOf(block.kind), brace, Primitives::Box({0.08f, glm::length(run), 0.08f}), supportMaterial, false);
            }
            break;
        }
        case Kind::PipeX:
        case Kind::PipeZ:
        {
            // A cylinder stands along y
            const bool alongX = block.kind == Kind::PipeX;
            const float length = alongX ? block.size.x : block.size.z;
            const float radius = block.size.y * 0.5f;
            transform.rotation = alongX ? glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f))
                                        : glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
            builder.AddMesh(NameOf(block.kind), transform, Primitives::Cylinder(radius, length, Primitives::Sides(radius)), pipeMaterial);
            const int joints = static_cast<int>(length / 6.0f);
            for (int k = 1; k <= joints; ++k)
            {
                const float along = -length * 0.5f + length * static_cast<float>(k) / static_cast<float>(joints + 1);
                Transform joint = transform;
                joint.position = block.centre + (alongX ? glm::vec3(along, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, along));
                builder.AddMesh(NameOf(block.kind), joint, Primitives::Cylinder(radius + 0.05f, 0.1f, Primitives::Sides(radius)), pipeMaterial, false);
            }
            break;
        }
        case Kind::Elbow:
            // A bend, not a ball
            transform.rotation = glm::angleAxis(block.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            builder.AddMesh(NameOf(block.kind), transform, FacilityOutside::PipeBend(block.size.x, block.size.y, block.tip), pipeMaterial);
            PRED_LOG_INFO(Gameplay, "Site pipe bends at {:.0f} {:.1f} {:.0f}", block.centre.x, block.centre.y, block.centre.z);
            break;
        case Kind::Collar:
        {
            // A ring round the pipe along the block's x
            Transform ring = transform;
            ring.rotation = transform.rotation * glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
            builder.AddMesh(NameOf(block.kind), ring, Primitives::Cylinder(block.size.y * 0.5f, block.size.x, Primitives::Sides(block.size.y * 0.5f)), supportMaterial, false);
            break;
        }
        case Kind::Tank:
        {
            // A storage tank: its model (tank_ in structures.py) on a slab
            builder.SetStructure(ground);
            const float r = block.size.x * 0.5f;
            const float high = block.size.y;
            const glm::vec3 foot = transform.position - glm::vec3(0.0f, high * 0.5f, 0.0f);
            const glm::quat turn = glm::angleAxis(block.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            const auto placed = [&](const glm::vec3& local, float yaw = 0.0f)
            {
                Transform where;
                where.position = foot + turn * local;
                where.rotation = turn * glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                return where;
            };
            const bool big = high > 4.0f;
            const std::string model = high > 6.0f ? "tank_c" : big ? "tank_b" : "tank_a";
            builder.AddMesh(NameOf(block.kind), placed({0.0f, -0.15f, 0.0f}), Primitives::Cylinder(r + 0.45f, 0.7f, 32), padMaterial, true);
            for (const PropKit::Part& part : PropKit::Find(model))
            {
                builder.AddMesh(NameOf(block.kind), placed({}), part.mesh, FacilityMap::PartMaterial(part.kind), false);
            }
            const float shell = high - 0.2f - r * 0.24f;
            const float eave = 0.2f + shell;
            builder.AddSolid(placed({0.0f, 0.2f + shell * 0.5f, 0.0f}), Primitives::Cylinder(r, shell, 28));
            builder.AddSolid(placed({0.0f, eave + r * 0.12f, 0.0f}), Primitives::Frustum(r, r * 0.12f, r * 0.24f, 28));
            // The outlet's valve, and the pipe that fills it
            builder.AddSolid(placed(glm::angleAxis(glm::radians(34.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(0.0f, 0.6f, r + 0.52f), glm::radians(34.0f)),
                             {0.3f, 0.85f, 1.04f});
            builder.AddSolid(placed(glm::angleAxis(glm::radians(118.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(0.0f, eave * 0.5f, r + 0.13f), glm::radians(118.0f)),
                             {0.14f, eave, 0.24f});
            if (big)
            {
                // The guard rail, open where the ladder comes up
                const float gap = std::asin(std::min(0.9f, 0.42f / r));
                constexpr int kSides = 14;
                const float step = (glm::two_pi<float>() - 2.0f * gap) / static_cast<float>(kSides);
                for (int k = 0; k < kSides; ++k)
                {
                    const float a = gap + (static_cast<float>(k) + 0.5f) * step;
                    builder.AddSolid(placed(glm::vec3(std::sin(a) * (r - 0.03f), eave + 0.53f, std::cos(a) * (r - 0.03f)), a),
                                     {2.0f * r * std::sin(step * 0.5f), 1.06f, 0.05f});
                }
            }
            // Climbed
            const float out = r + 0.22f;
            Ladder climb;
            climb.out = turn * glm::vec3(0.0f, 0.0f, 1.0f);
            climb.foot = foot + turn * glm::vec3(0.0f, 0.2f, out - Ladder::kRungOut);
            climb.height = eave + 0.3f - 0.2f;
            climb.width = 0.44f;
            m_ladders.push_back(climb);
            PRED_LOG_INFO(Gameplay, "Site tank at {:.0f} {:.0f}, its ladder site_ladder {}", foot.x, foot.z, m_ladders.size() - 1);
            builder.SetStructure(0);
            break;
        }
        case Kind::Mast:
        {
            // A radio mast as one is built
            const float high = block.size.y;
            const glm::vec3 base = transform.position - glm::vec3(0.0f, high * 0.5f, 0.0f);
            const glm::quat turn = glm::angleAxis(block.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            const float wide = block.size.x * 0.7f;
            PRED_LOG_INFO(Gameplay, "Site mast {:.0f} m at {:.0f} {:.0f} {:.0f}", high, base.x, base.y, base.z);
            const auto leg = [&](int k, float y)
            {
                const float a = static_cast<float>(k) * glm::two_pi<float>() / 3.0f;
                const float spread = glm::mix(wide, wide * 0.55f, y / high);
                return base + turn * glm::vec3(std::cos(a) * spread, y, std::sin(a) * spread);
            };
            const auto rod = [&](const glm::vec3& from, const glm::vec3& to, float radius, const Material& material, bool solid)
            {
                const glm::vec3 run = to - from;
                Transform where;
                where.position = (from + to) * 0.5f;
                where.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run));
                builder.AddMesh(NameOf(block.kind), where, Primitives::Cylinder(radius, glm::length(run), 8), material, solid);
            };
            const auto footing = [&](const glm::vec3& at, float half, float proud, const glm::quat& turned)
            {
                float lowest = 1.0e9f;
                float highest = -1.0e9f;
                for (const glm::vec2 corner : {glm::vec2(0.0f), glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
                {
                    const glm::vec3 c = turned * glm::vec3(corner.x * half, 0.0f, corner.y * half);
                    const float ground = m_terrain.Height(at.x + c.x, at.z + c.z);
                    lowest = std::min(lowest, ground);
                    highest = std::max(highest, ground);
                }
                const float bottom = std::min(lowest, at.y) - 0.3f;
                const float top = std::max(highest, at.y) + proud;
                Transform where;
                where.position = glm::vec3(at.x, (bottom + top) * 0.5f, at.z);
                where.rotation = turned;
                builder.AddMesh(NameOf(block.kind), where, Primitives::Box({half * 2.0f, top - bottom, half * 2.0f}), padMaterial);
                return top;
            };
            const int panels = std::max(4, static_cast<int>(high / 1.6f));
            const float step = high / static_cast<float>(panels);
            for (int k = 0; k < 3; ++k)
            {
                for (int p = 0; p < panels; ++p)
                {
                    const float y0 = static_cast<float>(p) * step;
                    const float y1 = y0 + step;
                    rod(leg(k, y0), leg(k, y1), 0.055f, supportMaterial, true);
                    rod(leg(k, y1), leg((k + 1) % 3, y1), 0.025f, supportMaterial, false);
                    // The zig-zag
                    if (p % 2 == 0)
                    {
                        rod(leg(k, y0), leg((k + 1) % 3, y1), 0.02f, supportMaterial, false);
                    }
                    else
                    {
                        rod(leg((k + 1) % 3, y0), leg(k, y1), 0.02f, supportMaterial, false);
                    }
                }
                // A footing under each leg
                footing(leg(k, 0.0f), 0.225f, 0.3f, turn);
            }
            // Guyed from two heights to three anchors, out between its legs
            const auto clear = [&](const glm::vec3& from, const glm::vec3& to)
            {
                for (int s = 0; s <= 24; ++s)
                {
                    const glm::vec3 p = glm::mix(from, to, static_cast<float>(s) / 24.0f);
                    if (m_plan.Indoors(p, 1.0f))
                    {
                        return false;
                    }
                    for (const SitePlan::Tube& tube : m_plan.tubes)
                    {
                        const float floorAt = tube.points.empty() ? 0.0f : tube.points.front().y;
                        for (size_t w = 0; w + 1 < tube.points.size(); ++w)
                        {
                            const glm::vec2 a2{tube.points[w].x, tube.points[w].z};
                            const glm::vec2 b2{tube.points[w + 1].x, tube.points[w + 1].z};
                            const glm::vec2 ab = b2 - a2;
                            const float t = std::clamp(glm::dot(glm::vec2(p.x, p.z) - a2, ab) / std::max(glm::dot(ab, ab), 1e-4f), 0.0f, 1.0f);
                            if (glm::distance(glm::vec2(p.x, p.z), a2 + ab * t) < 2.8f && p.y < floorAt + 4.5f)
                            {
                                return false;
                            }
                        }
                    }
                }
                return true;
            };
            for (int k = 0; k < 3; ++k)
            {
                const glm::vec3 low = (leg(k, high * 0.45f) + leg((k + 1) % 3, high * 0.45f)) * 0.5f;
                const glm::vec3 upper = (leg(k, high * 0.85f) + leg((k + 1) % 3, high * 0.85f)) * 0.5f;
                bool found = false;
                glm::vec3 anchor{0.0f};
                for (const float out : {0.55f, 0.45f, 0.36f})
                {
                    for (const float swing : {0.0f, 0.25f, -0.25f, 0.5f, -0.5f})
                    {
                        const float a = (static_cast<float>(k) + 0.5f) * glm::two_pi<float>() / 3.0f + swing;
                        anchor = base + turn * glm::vec3(std::cos(a), 0.0f, std::sin(a)) * (high * out);
                        anchor.y = m_terrain.Height(anchor.x, anchor.z);
                        if (clear(low, anchor) && clear(upper, anchor))
                        {
                            found = true;
                            break;
                        }
                    }
                    if (found)
                    {
                        break;
                    }
                }
                if (!found)
                {
                    continue;
                }
                anchor.y = footing(anchor, 0.4f, 0.25f, turn);
                for (const glm::vec3& top : {low, upper})
                {
                    rod(top, anchor - glm::vec3(0.0f, 0.05f, 0.0f), 0.012f, poleMaterial, false);
                }
            }
            // At its top
            const glm::vec3 crown = base + glm::vec3(0.0f, high, 0.0f);
            // A plate across the legs' tops, the whip stood on it
            {
                Transform plate;
                plate.position = crown + glm::vec3(0.0f, 0.04f, 0.0f);
                plate.rotation = turn;
                const float span = wide * 0.55f * 2.0f;
                builder.AddMesh(NameOf(block.kind), plate, Primitives::Cylinder(span * 0.5f + 0.1f, 0.08f, Primitives::Sides(span * 0.5f + 0.1f)), supportMaterial, false);
            }
            rod(crown + glm::vec3(0.0f, 0.08f, 0.0f), crown + glm::vec3(0.0f, 3.2f, 0.0f), 0.035f, supportMaterial, false);
            for (int k = 0; k < 2; ++k)
            {
                const glm::vec3 at = leg(k, high - 1.2f);
                const glm::vec3 out = glm::normalize(at - glm::vec3(crown.x, at.y, crown.z));
                Transform panel;
                panel.position = at + out * 0.15f;
                panel.rotation = glm::angleAxis(std::atan2(out.x, out.z), glm::vec3(0.0f, 1.0f, 0.0f));
                builder.AddMesh(NameOf(block.kind), panel, Primitives::Box({0.3f, 1.3f, 0.12f}), tankMaterial, false);
            }
            Material beacon = Material::Diffuse({0.3f, 0.02f, 0.02f}, 0.4f);
            beacon.emissive = {3.0f, 0.15f, 0.1f};
            Transform top;
            top.position = crown + glm::vec3(0.0f, 3.2f + 0.12f, 0.0f);
            builder.AddMesh("site_mast_light", top, Primitives::Sphere(0.16f, 12, 8), beacon, false);
            break;
        }
        case Kind::Debris:
            if (shipDown || stationDown)
            {
                break;
            }
            builder.AddBox(NameOf(block.kind), transform, block.size, Mix(seed, static_cast<uint32_t>(block.centre.x * 7.0f)) % 3u == 0 ? hullDebrisLight : hullDebris);
            break;
        default:
            break;
        }
    }
    builder.SetBlocksSky(true);
    builder.SetStructure(ground);

    // Over open ground, in larger cells and not split by height
    builder.BeginBatching(96.0f, true);
    mark("water etc");
    // What lies about on the ground, by the world it is on
    {
        // The landmarks first, and the organism's signs
        m_landmarks = Landmark::Scatter(seed, m_look.biome, m_look.terrain, m_plan, m_terrain);
        // Without air nothing is carved by the weather
        if (m_look.airless)
        {
            m_landmarks.erase(std::remove_if(m_landmarks.begin(), m_landmarks.end(),
                                             [](const Landmark::Placed& placed)
                                             {
                                                 return placed.kind == Landmark::Kind::Arch || placed.kind == Landmark::Kind::Spire ||
                                                        placed.kind == Landmark::Kind::Butte || placed.kind == Landmark::Kind::BalancedRock;
                                             }),
                              m_landmarks.end());
        }
        // Nor in a cave, nor in the rock of its rim
        if (caverned)
        {
            std::erase_if(m_landmarks, [&](const Landmark::Placed& placed) { return m_plan.cavern.Wall(placed.at.x, placed.at.z) < 24.0f + placed.radius; });
        }
        std::vector<glm::vec3> clearings;
        for (const SitePlan::Block& block : m_plan.blocks)
        {
            if (SiteStructures::Is(block.kind))
            {
                const float back = block.kind == SitePlan::BlockKind::Headframe ? SiteStructures::HouseBack(block.size) : 0.0f;
                const glm::vec2 at = glm::vec2(block.centre.x, block.centre.z) - glm::vec2(std::sin(block.yaw), std::cos(block.yaw)) * (back * 0.5f);
                clearings.emplace_back(at.x, at.y, std::max(block.size.x, block.size.z) * 0.6f + back * 0.5f + 3.0f);
            }
        }
        for (const Landmark::Placed& landmark : m_landmarks)
        {
            clearings.emplace_back(landmark.at.x, landmark.at.z, landmark.radius);
        }
        // Room to work where the job outside is
        if (const MissionPlan::Kind job = MissionPlan::KindFor(seed, m_plan.submerged);
            job == MissionPlan::Kind::Samples || job == MissionPlan::Kind::Survey || job == MissionPlan::Kind::Beacon)
        {
            for (const glm::vec3& at : MissionPlan::Generate(m_plan, seed).markers)
            {
                clearings.emplace_back(at.x, at.z, 3.5f);
            }
        }
        for (const Signs::Formation& formation : Signs::Make(seed, m_signStrength, m_plan, m_terrain, m_fauna))
        {
            clearings.emplace_back(formation.at.x, formation.at.z, formation.size * 1.1f);
        }
        const bool lush = m_look.biome == "jungle";
        const glm::vec3 growth = glm::mix(m_look.ground, lush ? glm::vec3(0.12f, 0.3f, 0.08f) : glm::vec3(0.2f, 0.34f, 0.12f), 0.65f);
        // The trees of the land round it, past the height field, made meanwhile, in blocks of ground three hundred metres across
        using FarBlocks = std::map<std::pair<int, int>, MeshData>;
        std::future<FarBlocks> farTrees = LoadingThread( [&, growth]
                                                     {
                                                         constexpr float kBlock = 300.0f;
                                                         const MeshData far = SiteScatter::FarTrees(seed, m_look.biome, m_plan, m_terrain, growth * 0.5f, clearings);
                                                         FarBlocks blocks;
                                                         std::map<std::pair<int, int>, std::unordered_map<uint32_t, uint32_t>> remap;
                                                         for (size_t t = 0; t + 2 < far.indices.size(); t += 3)
                                                         {
                                                             const glm::vec3& first = far.vertices[far.indices[t]].position;
                                                             const std::pair<int, int> key{static_cast<int>(std::floor(first.x / kBlock)), static_cast<int>(std::floor(first.z / kBlock))};
                                                             MeshData& block = blocks[key];
                                                             std::unordered_map<uint32_t, uint32_t>& to = remap[key];
                                                             for (size_t k = 0; k < 3; ++k)
                                                             {
                                                                 const uint32_t from = far.indices[t + k];
                                                                 const auto [found, fresh] = to.emplace(from, static_cast<uint32_t>(block.vertices.size()));
                                                                 if (fresh)
                                                                 {
                                                                     block.vertices.push_back(far.vertices[from]);
                                                                 }
                                                                 block.indices.push_back(found->second);
                                                             }
                                                         }
                                                         return blocks;
                                                     });
        std::vector<SiteScatter::Item> scattered = SiteScatter::Plan(seed, m_look.biome, m_plan, m_terrain, clearings);
        // On airless ground, a third as much lying about, and no spires
        if (m_look.airless)
        {
            size_t kept = 0;
            for (size_t i = 0; i < scattered.size(); ++i)
            {
                if (scattered[i].kind != SiteScatter::Kind::Spire && Hash01(seed ^ 0xA1B1E55u, static_cast<uint32_t>(i), 7u) < 0.33f)
                {
                    scattered[kept++] = scattered[i];
                }
            }
            scattered.resize(kept);
        }
        mark("plan scatter");
        const bool mossy = m_look.biome == "jungle" || m_look.biome == "temperate" || m_look.biome == "oceanic";
        Material plain = Material::Diffuse(glm::vec3(1.0f), 0.85f);
        Material ice = Surfaces::Apply(Material::Diffuse({0.7f, 0.8f, 0.9f}, 0.35f), "ice_cliff", 3.0f, 0.4f, true);
        // A frozen fall glossier and paler, its ice laid on larger
        Material icefall = Surfaces::Apply(Material::Diffuse({0.78f, 0.87f, 0.96f}, 0.18f), "ice_cliff", 9.0f, 0.25f, true);
        if (m_look.liquid == Look::Liquid::Ice)
        {
            for (const Fall& fall : m_terrain.Falls())
            {
                MeshData hung = LoadingAside([&fall, seed] { return fall.Frozen(seed); });
                for (MeshVertex& vertex : hung.vertices)
                {
                    vertex.position -= fall.foot;
                }
                builder.AddMesh("site_frozen_fall", Transform{fall.foot}, hung, icefall, true);
                PRED_LOG_INFO(Gameplay, "Site frozen fall {:.1f} m high at {:.0f} {:.0f} {:.0f}", fall.Drop(), fall.foot.x, fall.foot.y, fall.foot.z);
            }
        }
        // Crystal catches the light
        Material crystal = Material::Diffuse({0.62f, 0.72f, 0.95f}, 0.08f);
        crystal.metallic = 0.1f;
        Material basalt = Surfaces::Apply(Material::Diffuse(m_look.rock * 0.55f, 0.9f), "basalt", 3.0f, 0.3f, true);
        // Bark, painted on each trunk's vertices
        Material wood = Surfaces::Apply(Material::Diffuse({0.75f, 0.7f, 0.65f}, 0.9f), "soil_cliff", 1.2f, 0.25f);
        wood.bends = true;
        Material leaves = Material::Diffuse(glm::vec3(1.0f), 0.7f);
        leaves.baseColorTexture = Surfaces::FoliageAtlas();
        leaves.cutout = true;
        const auto materialOf = [&](SiteScatter::Kind kind) -> const Material&
        {
            switch (kind)
            {
            case SiteScatter::Kind::Boulder:
            case SiteScatter::Kind::Spire: return rockMaterial;
            case SiteScatter::Kind::IceShard: return ice;
            case SiteScatter::Kind::Crystal: return crystal;
            case SiteScatter::Kind::Basalt: return basalt;
            case SiteScatter::Kind::DeadTree:
            case SiteScatter::Kind::Tree: return wood;
            default: return plain;
            }
        };
        std::vector<MeshData> shapes(static_cast<size_t>(SiteScatter::Kind::Count) * SiteScatter::kVariants);
        std::vector<MeshData> foliage(shapes.size());
        std::vector<bool> made(shapes.size(), false);
        // The shapes of each kind and variant there are first (a few dozen)
        for (const SiteScatter::Item& item : scattered)
        {
            const size_t which = static_cast<size_t>(item.kind) * SiteScatter::kVariants + static_cast<size_t>(item.variant);
            if (!made[which])
            {
                shapes[which] = SiteScatter::Shape(item.kind, item.variant, seed);
                foliage[which] = SiteScatter::Leaves(item.kind, item.variant, seed, growth);
                made[which] = true;
            }
        }
        struct Ready
        {
            bool skip = false;
            MeshData placed;
            MeshData leafy;
        };
        const auto prepare = [&](const SiteScatter::Item& item, Ready& ready)
        {
            ready = Ready{};
            // Nothing that grows standing in the water
            const bool grows = item.kind == SiteScatter::Kind::Tree || item.kind == SiteScatter::Kind::Shrub || item.kind == SiteScatter::Kind::Grass ||
                               item.kind == SiteScatter::Kind::DeadTree;
            if (grows && m_terrain.WaterDepth(item.at.x, item.at.z) > -0.3f)
            {
                ready.skip = true;
                return;
            }
            const size_t which = static_cast<size_t>(item.kind) * SiteScatter::kVariants + static_cast<size_t>(item.variant);
            const glm::quat turn = glm::angleAxis(item.yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(item.tip, glm::vec3(1.0f, 0.0f, 0.0f));
            ready.placed = shapes[which];
            // One lying on the ground doesn't sway
            const float sways = std::abs(item.tip) > 1.0f ? 0.0f : item.scale.y;
            SiteScatter::Bends(ready.placed, item.kind, sways);
            for (MeshVertex& vertex : ready.placed.vertices)
            {
                vertex.position = turn * (vertex.position * item.scale);
                vertex.normal = glm::normalize(turn * (vertex.normal / item.scale));
                // Moss on the tops of the rocks where things grow, as it lies on them
                if (mossy && (item.kind == SiteScatter::Kind::Boulder || item.kind == SiteScatter::Kind::Spire))
                {
                    const float moss = glm::smoothstep(0.35f, 0.85f, vertex.normal.y) * 0.85f;
                    vertex.color = PaintVertex(glm::mix(glm::vec3(1.0f), growth * 2.2f, moss));
                }
            }
            ready.leafy = foliage[which];
            SiteScatter::Bends(ready.leafy, item.kind, sways);
            for (MeshVertex& vertex : ready.leafy.vertices)
            {
                vertex.position = turn * (vertex.position * item.scale);
                vertex.normal = glm::normalize(turn * (vertex.normal / item.scale));
            }
        };
        constexpr size_t kBatch = 512;
        constexpr size_t kSlices = 8;
        std::vector<Ready> ready(kBatch);
        size_t beforeOver = 0;
        for (size_t first = 0; first < scattered.size(); first += kBatch)
        {
            const size_t count = std::min(kBatch, scattered.size() - first);
            std::vector<std::future<void>> work;
            for (size_t slice = 0; slice < kSlices; ++slice)
            {
                work.push_back(LoadingThread( [&, slice, first, count]
                {
                    for (size_t i = slice; i < count; i += kSlices)
                    {
                        prepare(scattered[first + i], ready[i]);
                    }
                }));
            }
            for (std::future<void>& done : work)
            {
                LoadingAwait(done);
            }
            for (size_t i = 0; i < count; ++i)
            {
                const SiteScatter::Item& item = scattered[first + i];
                if (item.over && beforeOver == 0)
                {
                    builder.FlushBatches();
                    beforeOver = m_entities.size();
                }
                if (ready[i].skip)
                {
                    continue;
                }
                // Small things cast no shadow worth its cost
                const bool small = item.kind == SiteScatter::Kind::Grass || item.kind == SiteScatter::Kind::Shrub ||
                                   (item.kind == SiteScatter::Kind::Boulder && item.scale.y < 0.6f);
                // None past the height field, where they are too far off to need one
                const bool shaded = m_terrain.OnField(item.at.x, item.at.z);
                builder.SetShadows(!small && shaded);
                if (!ready[i].placed.vertices.empty())
                {
                    // Solid only where anybody could walk into it
                    const bool reachable = !item.over && WithinRoam(item.at) == item.at;
                    builder.AddMesh("site_scatter", Transform{item.at}, ready[i].placed, materialOf(item.kind),
                                    reachable && SiteScatter::Solid(item.kind, item.scale));
                }
                if (!ready[i].leafy.vertices.empty())
                {
                    builder.SetShadows(item.kind == SiteScatter::Kind::Tree && shaded);
                    builder.AddMesh("site_foliage", Transform{item.at}, ready[i].leafy, leaves, false);
                }
            }
        }
        if (beforeOver > 0)
        {
            builder.FlushBatches();
            m_cavernOver.insert(m_cavernOver.end(), m_entities.begin() + static_cast<std::ptrdiff_t>(beforeOver), m_entities.end());
        }
        mark("near scatter");
        // What grows on the sea's floor
        if (seaGrowth.valid())
        {
            builder.SetShadows(false);
            const std::vector<SeaFloor::Cell> bed = LoadingAwait(seaGrowth);
            mark("sea floor grown");
            for (const SeaFloor::Cell& cell : bed)
            {
                for (size_t k = 0; k < SeaFloor::kStuffs; ++k)
                {
                    if (!cell.meshes[k].vertices.empty())
                    {
                        builder.AddMesh("site_seafloor", Transform{cell.at}, cell.meshes[k], SeaFloor::Look(static_cast<SeaFloor::Stuff>(k)), false);
                    }
                }
                for (const glm::vec4& ball : cell.solid)
                {
                    m_bodies.push_back(physics.CreateSphere(ball.w, Transform{glm::vec3(ball)}, BodyMotion::Static));
                }
            }
            builder.SetShadows(true);
        }
        mark("sea floor");
        // On a cold sea, ice
        if (!groundOnly && m_look.liquid == Look::Liquid::Water && m_look.temperature < 5.0f &&
            (m_look.water == SiteTerrain::Water::Seabed || m_look.water == SiteTerrain::Water::Coast || m_look.water == SiteTerrain::Water::Island))
        {
            const float cold = glm::clamp((5.0f - m_look.temperature) / 15.0f, 0.0f, 1.0f); // 0 just cold enough, 1 bitter
            uint32_t draws = 0;
            const auto range = [&](float low, float high) { return low + (high - low) * Hash01(seed, 0x1CEF1u, draws++); };
            const float sea = m_terrain.WaterLevel();
            const glm::vec2 origin{m_plan.origin.x, m_plan.origin.z};
            const glm::vec2 landing{m_plan.landing.x, m_plan.landing.z};
            MeshData seaIce;
            // Faceted, each face its own normal (broken ice)
            const auto face = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
            {
                const glm::vec3 n = glm::normalize(glm::cross(b - a, c - a) + glm::vec3(0.0f, 1.0e-6f, 0.0f));
                const uint32_t first = static_cast<uint32_t>(seaIce.vertices.size());
                for (const glm::vec3& p : {a, b, c})
                {
                    MeshVertex v;
                    v.position = p;
                    v.normal = n;
                    v.uv = glm::vec2(p.x, p.z) * 0.25f;
                    seaIce.vertices.push_back(v);
                }
                seaIce.indices.insert(seaIce.indices.end(), {first, first + 1, first + 2});
            };
            // One piece: a jagged outline of so many corners round its middle
            const auto piece = [&](const glm::vec2& at, float radius, float over, float under, bool berg)
            {
                const int corners = berg ? 11 : 9;
                const int rings = berg ? 6 : 2;
                std::vector<float> reach(static_cast<size_t>(corners));
                for (float& r : reach)
                {
                    r = radius * range(berg ? 0.55f : 0.6f, 1.0f);
                }
                const float turn = range(0.0f, glm::two_pi<float>());
                // A berg flat-topped
                const bool table = berg && range(0.0f, 1.0f) < 0.5f;
                std::vector<std::vector<glm::vec3>> ring(static_cast<size_t>(rings + 1));
                for (int k = 0; k <= rings; ++k)
                {
                    const float t = static_cast<float>(k) / static_cast<float>(rings);
                    const float y = sea + over - (over + under) * t;
                    const float out = table ? glm::mix(0.88f, 1.08f, t) : berg ? glm::mix(0.45f, 1.15f, std::sqrt(t)) : (k == 0 ? 0.96f : 1.0f);
                    for (int c = 0; c < corners; ++c)
                    {
                        const float a = turn + glm::two_pi<float>() * (static_cast<float>(c) + range(-0.25f, 0.25f) * (berg ? 1.0f : 0.5f)) / static_cast<float>(corners);
                        const float wobble = berg && k > 0 && k < rings ? range(0.85f, 1.15f) : 1.0f;
                        const float r = reach[static_cast<size_t>(c)] * out * wobble;
                        ring[static_cast<size_t>(k)].push_back(glm::vec3(at.x + std::cos(a) * r, y, at.y + std::sin(a) * r));
                    }
                }
                const glm::vec3 peak = table  ? glm::vec3(at.x + range(-0.2f, 0.2f) * radius, sea + over * range(1.0f, 1.08f), at.y + range(-0.2f, 0.2f) * radius)
                                       : berg ? glm::vec3(at.x + range(-0.3f, 0.3f) * radius, sea + over * range(1.15f, 1.4f), at.y + range(-0.3f, 0.3f) * radius)
                                            : glm::vec3(at.x, sea + over, at.y);
                for (int c = 0; c < corners; ++c)
                {
                    face(peak, ring[0][static_cast<size_t>((c + 1) % corners)], ring[0][static_cast<size_t>(c)]);
                }
                for (int k = 0; k < rings; ++k)
                {
                    for (int c = 0; c < corners; ++c)
                    {
                        const glm::vec3& a = ring[static_cast<size_t>(k)][static_cast<size_t>(c)];
                        const glm::vec3& b = ring[static_cast<size_t>(k)][static_cast<size_t>((c + 1) % corners)];
                        const glm::vec3& d = ring[static_cast<size_t>(k + 1)][static_cast<size_t>(c)];
                        const glm::vec3& e = ring[static_cast<size_t>(k + 1)][static_cast<size_t>((c + 1) % corners)];
                        face(a, b, d);
                        face(b, e, d);
                    }
                }
                const glm::vec3 foot{at.x, sea - under, at.y};
                for (int c = 0; c < corners; ++c)
                {
                    face(foot, ring[static_cast<size_t>(rings)][static_cast<size_t>(c)], ring[static_cast<size_t>(rings)][static_cast<size_t>((c + 1) % corners)]);
                }
            };
            // Where none of it may lie
            const auto clear = [&](const glm::vec2& p, float radius)
            {
                bool deep = sea - m_terrain.Height(p.x, p.y) > 2.0f;
                for (const glm::vec2 way : {glm::vec2(1.0f, 0.0f), glm::vec2(-1.0f, 0.0f), glm::vec2(0.0f, 1.0f), glm::vec2(0.0f, -1.0f)})
                {
                    const glm::vec2 q = p + way * radius;
                    deep = deep && sea - m_terrain.Height(q.x, q.y) > 1.0f;
                }
                return deep && glm::distance(p, landing) > 30.0f + radius && !m_plan.InBuilding(p, radius + 6.0f);
            };
            int floes = 0;
            int bergs = 0;
            // Floes, in loose drifts
            const int drifts = 3 + static_cast<int>(cold * 5.0f);
            for (int d = 0; d < drifts; ++d)
            {
                const glm::vec2 drift = origin + glm::vec2(range(0.05f, 0.95f), range(0.05f, 0.95f)) * m_plan.size;
                const int many = static_cast<int>(range(4.0f, 9.0f + cold * 10.0f));
                for (int f = 0; f < many; ++f)
                {
                    const float radius = range(1.2f, 4.5f + cold * 3.0f);
                    const glm::vec2 at = drift + glm::vec2(range(-1.0f, 1.0f), range(-1.0f, 1.0f)) * (14.0f + cold * 12.0f);
                    if (!clear(at, radius))
                    {
                        continue;
                    }
                    const float thick = range(0.35f, 0.9f);
                    piece(at, radius, thick * 0.12f + 0.05f, thick * 0.88f, false);
                    ++floes;
                }
            }
            // Bergs, the colder the more
            const int wanted = cold > 0.25f ? 1 + static_cast<int>(cold * 3.0f) : 0;
            for (int attempt = 0; attempt < 40 && bergs < wanted; ++attempt)
            {
                const glm::vec2 at = origin + glm::vec2(range(0.0f, 1.0f), range(0.0f, 1.0f)) * m_plan.size;
                const float radius = range(10.0f, 24.0f);
                if (glm::distance(at, landing) < 70.0f || !clear(at, radius))
                {
                    continue;
                }
                const float over = range(4.0f, 10.0f) * (0.7f + cold * 0.6f);
                piece(at, radius, over, std::min(over * 2.5f, std::max(sea - m_terrain.Height(at.x, at.y) - 0.5f, 1.0f)), true);
                ++bergs;
            }
            if (!seaIce.indices.empty())
            {
                const Material frozen = Surfaces::Apply(Material::Diffuse(glm::vec3(0.86f, 0.93f, 0.98f), 0.3f), "ice_cliff", 6.0f, 0.15f);
                builder.AddMesh("site_sea_ice", Transform{}, seaIce, frozen, true);
            }
            PRED_LOG_INFO(Gameplay, "Site sea ice ({:.0f} degrees): {} floes, {} bergs", m_look.temperature, floes, bergs);
        }
        // Its rocks there, the same way (SiteScatter::FarScatter)
        {
            const MeshData far = SiteScatter::FarScatter(seed, m_look.biome, m_plan, m_terrain, m_look.rock, clearings, m_look.airless);
            if (!far.indices.empty())
            {
                const MeshHandle mesh = meshes.Upload(far, m_tag + "_far_scatter");
                m_meshHandles.push_back(mesh);
                const Entity entity = scene.CreateMeshEntity("site_far_scatter", Transform{}, mesh, Material::Diffuse(glm::vec3(1.0f), 0.9f));
                if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
                {
                    renderer->castsShadow = false;
                    renderer->blocksSky = false;
                    renderer->farVisible = true;
                    renderer->ignoresHiddenRegions = true; // ShowFarLand hides it
                }
                m_entities.push_back(entity);
                m_farScatter = entity;
                PRED_LOG_INFO(Gameplay, "Site far scatter: {} vertices", far.vertices.size());
            }
        }
        mark("far scatter");
        // The landmarks
        builder.FlushBatches();
        const size_t beforeLandmarks = m_entities.size();
        {
            const glm::vec2 middle{m_plan.origin.x + m_plan.size * 0.5f, m_plan.origin.z + m_plan.size * 0.5f};
            for (const Landmark::Placed& landmark : m_landmarks)
            {
                builder.SetShadows(glm::distance(glm::vec2(landmark.at.x, landmark.at.z), middle) < 1300.0f);
                if (landmark.kind == Landmark::Kind::GreatTree)
                {
                    const glm::vec3 scale(landmark.size);
                    const glm::quat turn = glm::angleAxis(landmark.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                    const int variant = static_cast<int>(landmark.seed % 2u) * 2;
                    MeshData trunk = SiteScatter::Shape(SiteScatter::Kind::Tree, variant, landmark.seed);
                    MeshData crown = SiteScatter::Leaves(SiteScatter::Kind::Tree, variant, landmark.seed, growth);
                    for (MeshData* part : {&trunk, &crown})
                    {
                        SiteScatter::Bends(*part, SiteScatter::Kind::Tree, landmark.size);
                        for (MeshVertex& vertex : part->vertices)
                        {
                            vertex.position = turn * (vertex.position * scale);
                            vertex.normal = glm::normalize(turn * vertex.normal);
                        }
                    }
                    builder.AddMesh("site_landmark", Transform{landmark.at - glm::vec3(0.0f, 0.5f, 0.0f)}, trunk, wood, false);
                    builder.AddMesh("site_landmark_leaves", Transform{landmark.at - glm::vec3(0.0f, 0.5f, 0.0f)}, crown, leaves, false);
                }
                else
                {
                    const Material& stone = landmark.kind == Landmark::Kind::Icefall    ? icefall
                                           : landmark.kind == Landmark::Kind::IceTower ? ice
                                           : landmark.kind == Landmark::Kind::Crystals ? crystal
                                           : landmark.kind == Landmark::Kind::Mast ? hullDebris
                                                                                   : rockMaterial;
                    MeshData shape = Landmark::Shape(landmark, &m_terrain);
                    for (MeshVertex& vertex : shape.vertices)
                    {
                        vertex.position -= landmark.at;
                    }
                    builder.AddMesh("site_landmark", Transform{landmark.at}, shape, stone, false);
                }
                PRED_LOG_INFO(Gameplay, "Site landmark: {} {:.0f} m at {:.0f} {:.0f} {:.0f}", Landmark::Name(landmark.kind), landmark.size, landmark.at.x,
                              landmark.at.y, landmark.at.z);
            }
        }
        builder.FlushBatches();
        m_farParts.insert(m_farParts.end(), m_entities.begin() + static_cast<std::ptrdiff_t>(beforeLandmarks), m_entities.end());
        mark("landmarks");
        // The rock left over its ravine
        if (const SiteTerrain::Ravine& ravine = m_terrain.GetRavine(); !ravine.line.empty())
        {
            builder.SetBlocksSky(false); // Open to it on both sides
            for (size_t k = 0; k < ravine.spans.size(); ++k)
            {
                const MeshData arch = LoadingAside([&] { return m_terrain.SpanMesh(k, m_look.ground, m_cliffColour, m_grassy ? &m_grownOver : nullptr); });
                builder.AddMesh("ravine_span_" + std::to_string(k), Transform{}, arch, m_groundMaterial, true);
                // What has come off it, lying under it
                const SiteTerrain::Span& span = ravine.spans[k];
                const glm::vec2 over = glm::normalize(span.b - span.a);
                const auto unit = [&](uint32_t n) { return static_cast<float>(Mix(seed, 0x5BA0u + static_cast<uint32_t>(k) * 97u + n) % 10000u) / 10000.0f; };
                for (uint32_t n = 0; n < 9u; ++n)
                {
                    const glm::vec2 at = (span.a + span.b) * 0.5f + over * (9.0f * (unit(n * 6u) - 0.5f)) + glm::vec2(-over.y, over.x) * ((span.half + 1.6f) * 2.0f * (unit(n * 6u + 1u) - 0.5f));
                    const float size = 0.35f + 1.5f * unit(n * 6u + 2u) * unit(n * 6u + 3u);
                    Transform lies;
                    lies.position = {at.x, m_terrain.Height(at.x, at.y) - 0.16f * size, at.y};
                    lies.rotation = glm::angleAxis(unit(n * 6u + 4u) * 6.2831853f, glm::vec3(0.0f, 1.0f, 0.0f));
                    lies.scale = glm::vec3(size, size * (0.55f + 0.4f * unit(n * 6u + 5u)), size);
                    builder.AddMesh("ravine_rubble", lies, SiteScatter::Shape(SiteScatter::Kind::Boulder, static_cast<int>(n % 4u), seed), rockMaterial, size > 0.6f);
                }
            }
            builder.SetBlocksSky(true);
            const glm::vec2 middle = ravine.line[ravine.line.size() / 2];
            PRED_LOG_INFO(Gameplay, "Site ravine: {:.0f} m long, {:.0f} deep, by {:.0f} {:.0f}, {} ways over", static_cast<float>(ravine.line.size() - 1) * 5.0f,
                          *std::max_element(ravine.depth.begin(), ravine.depth.end()), middle.x, middle.y, ravine.spans.size());
        }
        // Its vents, where the world is still alive under it
        m_vents = Vents::Plan(seed, m_look.biome, m_plan, m_terrain);
        SetAlight(static_cast<uint16_t>(seed));
        m_signs.clear();
        if (m_signStrength > 0.0f)
        {
            const CreatureAnatomy kind = CreatureAnatomy::FromSeed(m_fauna.SeedOf(0));
            const float clear = glm::smoothstep(0.15f, 0.9f, m_signStrength);
            // In the skin of what lives there, alive
            Material stone = SkinMaterial(kind, 1.1f);
            stone.surfaceOnRest = false;
            stone.organic = {1.0f, 1.0e6f, -1.0e6f, 0.0f};
            struct Made
            {
                MeshData data;
                PhysicsWorld::PreparedMesh shape;
            };
            // Each made on a thread of its own
            const auto make = [&](const Signs::Formation& formation)
            {
                Made sign;
                MeshData& data = sign.data;
                data = Signs::Rock(formation, m_signStrength, m_terrain, m_plan);
                for (MeshVertex& vertex : data.vertices)
                {
                    const float marked = SkinMarkingAt(kind, vertex.position - formation.at, vertex.normal, 0.14f * kind.patternScale * std::max(formation.size * 0.35f, 1.0f));
                    const float out = std::clamp(glm::distance(glm::vec2(vertex.position.x, vertex.position.z), glm::vec2(formation.at.x, formation.at.z)) /
                                                     std::max(formation.size, 0.5f), 0.0f, 1.0f);
                    glm::vec3 colour = glm::mix(glm::mix(kind.underside, kind.skin, glm::smoothstep(-0.4f, 0.5f, vertex.normal.y)), kind.markings, marked);
                    // Darker out at the ends of it and down at its foot, as theirs is
                    colour *= 1.0f - 0.4f * glm::smoothstep(0.55f, 1.0f, out);
                    colour *= glm::mix(0.6f, 1.0f, glm::smoothstep(0.0f, 0.25f, vertex.position.y - m_terrain.GroundHeight(vertex.position.x, vertex.position.z)));
                    colour = glm::mix(colour * 0.8f + m_look.rock * 0.2f, colour, clear);
                    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
                    vertex.color = channel(colour.r) | (channel(colour.g) << 8) | (channel(colour.b) << 16) | (channel(glm::mix(1.0f, 0.6f, clear)) << 24);
                }
                if (!data.indices.empty())
                {
                    sign.shape = PhysicsWorld::PrepareMesh(data);
                }
                return sign;
            };
            const std::vector<Signs::Formation> formations = LoadingAside([&] { return Signs::Make(seed, m_signStrength, m_plan, m_terrain, m_fauna); });
            std::vector<std::future<Made>> making;
            for (const Signs::Formation& formation : formations)
            {
                making.push_back(LoadingThread([&make, &formation] { return make(formation); }));
            }
            for (size_t i = 0; i < formations.size(); ++i)
            {
                const Signs::Formation& formation = formations[i];
                const Made sign = LoadingAwait(making[i]);
                const MeshData& data = sign.data;
                PRED_LOG_INFO(Gameplay, "Site sign at {:.0f} {:.0f} {:.0f}, {:.0f} m across", formation.at.x, formation.at.y, formation.at.z, formation.size);
                if (data.indices.empty())
                {
                    continue;
                }
                // Each its own name
                const MeshHandle mesh = meshes.Upload(data, m_tag + "_sign_rock#" + std::to_string(m_signs.size()));
                m_meshHandles.push_back(mesh);
                const Entity entity = scene.CreateMeshEntity("site_sign_rock", Transform{}, mesh, stone);
                m_entities.push_back(entity);
                m_signs.push_back(entity);
                // Solid: walked over and round, stood on, stopping rounds
                const BodyHandle body = physics.CreateMeshBody(sign.shape, Transform{});
                physics.SetTag(body, Surfaces::StepOfSet("rock_cliff", false));
                m_bodies.push_back(body);
            }
            PRED_LOG_INFO(Gameplay, "Site signs: {:.2f}, {} pieces, {}", m_signStrength, m_signs.size(), ColourFamilyName(kind.family));
        }
        mark("signs");
        // On a storm world, glass where lightning has struck
        {
            Material glass = Material::Diffuse({0.05f, 0.05f, 0.06f}, 0.08f);
            glass.metallic = 0.15f;
            const std::vector<glm::vec3> strikes = Landmark::Strikes(seed, m_look.biome, m_plan, m_terrain);
            if (!strikes.empty())
            {
                PRED_LOG_INFO(Gameplay, "Site glass: {} lightning strikes, the first at {:.0f} {:.0f} {:.0f}", strikes.size(), strikes[0].x, strikes[0].y, strikes[0].z);
            }
            for (const glm::vec3& strike : strikes)
            {
                builder.AddMesh("site_strike", Transform{}, Landmark::Strike(strike, seed, m_terrain), glass, false);
            }
        }
        PRED_LOG_INFO(Gameplay, "Site vents: {}{}", m_vents.size(), m_vents.empty() ? std::string() : fmt::format(", the first at {:.0f} {:.0f} {:.0f}", m_vents[0].at.x, m_vents[0].at.y, m_vents[0].at.z));
        builder.SetShadows(false);
        // On ice it is ice, built up out of the same snow it stands in
        Material mound = m_look.biome == "frozen" ? Surfaces::Apply(Material::Diffuse(m_look.ground, 0.7f), m_look.surface, 3.0f, 0.35f, true) : rockMaterial;
        mound.weathering = 0.0f; // no snow lies on it
        for (const Vents::Vent& vent : m_vents)
        {
            builder.AddMesh("site_vent", Transform{}, Vents::Mound(vent, m_look.biome, seed, m_terrain), mound);
        }
        mark("glass");
        builder.SetShadows(false);
        {
            MeshData litter;
            uint32_t n = 0;
            for (const SiteScatter::Item& item : scattered)
            {
                if (item.kind != SiteScatter::Kind::Tree)
                {
                    continue;
                }
                const float crown = std::max(item.scale.x, item.scale.z) * 0.9f;
                const bool conifer = item.variant % 2 != 0;
                const glm::vec4 cell = Foliage::Cell(conifer ? Foliage::kNeedles : Foliage::kBroad);
                const int count = 6 + static_cast<int>(Hash01(seed, n, 0x11u) * 8.0f);
                for (int i = 0; i < count; ++i, ++n)
                {
                    const float angle = Hash01(seed, n, 0x21u) * glm::two_pi<float>();
                    const float out = crown * std::sqrt(Hash01(seed, n, 0x22u));
                    const glm::vec2 at = glm::vec2(item.at.x, item.at.z) + glm::vec2(std::cos(angle), std::sin(angle)) * out;
                    if (m_plan.OnBuilding(at, 0.5f) || m_terrain.WaterDepth(at.x, at.y) > 0.0f || m_terrain.NearOpening(at.x, at.y, 0.5f))
                    {
                        continue;
                    }
                    const float size = 0.35f + 0.35f * Hash01(seed, n, 0x23u);
                    const float yaw = Hash01(seed, n, 0x24u) * glm::two_pi<float>();
                    const glm::vec3 up = m_terrain.GroundNormal(at.x, at.y);
                    const glm::vec3 across = glm::normalize(glm::cross(up, glm::vec3(std::sin(yaw), 0.0f, std::cos(yaw)))) * (size * 0.5f);
                    const glm::vec3 along = glm::normalize(glm::cross(across, up)) * (size * 0.5f);
                    const glm::vec3 middle{at.x, m_terrain.GroundHeight(at.x, at.y) + 0.012f + 0.004f * static_cast<float>(i % 3), at.y};
                    const glm::vec3 dried = conifer ? glm::mix(glm::vec3(0.4f, 0.22f, 0.1f), glm::vec3(0.5f, 0.32f, 0.15f), Hash01(seed, n, 0x25u))
                                                    : glm::mix(glm::vec3(0.42f, 0.3f, 0.14f), glm::vec3(0.55f, 0.46f, 0.18f), Hash01(seed, n, 0x25u));
                    const uint32_t colour = PaintVertex(dried *
                                                        glm::mix(0.6f, 1.0f, Hash01(seed, n, 0x26u)));
                    const auto base = static_cast<uint32_t>(litter.vertices.size());
                    const glm::vec3 corners[4] = {middle - across - along, middle + across - along, middle + across + along, middle - across + along};
                    const glm::vec2 uvs[4] = {{cell.x, cell.w}, {cell.z, cell.w}, {cell.z, cell.y}, {cell.x, cell.y}};
                    for (int c = 0; c < 4; ++c)
                    {
                        MeshVertex vertex;
                        vertex.position = corners[c];
                        vertex.normal = up;
                        vertex.uv = uvs[c];
                        vertex.color = colour;
                        litter.vertices.push_back(vertex);
                    }
                    litter.indices.insert(litter.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                }
            }
            if (!litter.vertices.empty())
            {
                builder.AddMesh("site_litter", Transform{}, litter, leaves, false);
            }
        }
        mark("leaf litter");
        // Pebbles
        {
            // The last half of them the big ones
            std::array<MeshData, 12> stones;
            for (size_t i = 0; i < stones.size(); ++i)
            {
                stones[i] = Pebble(Mix(seed, static_cast<uint32_t>(i) + 0x5EB1u), i >= stones.size() / 2);
            }
            constexpr float kCell = 1.5f;
            constexpr int kBlockCells = 24;
            // On a frozen world most are under the snow
            const bool snowedOver = m_look.biome == "frozen";
            const float lying = snowedOver ? 0.06f : 0.38f;
            const float sunk = snowedOver ? 0.15f : 0.05f;
            constexpr float kOut = SiteTerrain::kMargin - 10.0f;
            const int cells = static_cast<int>((m_plan.size + kOut * 2.0f) / kCell);
            // Each row of blocks made on a thread of its own
            const int rows = (cells + kBlockCells - 1) / kBlockCells;
            std::vector<std::vector<MeshData>> blocks(static_cast<size_t>(rows));
            std::vector<std::future<void>> work;
            for (int row = 0; row < rows; ++row)
            {
                work.push_back(LoadingThread( [&, row]
                {
                    const int bz = row * kBlockCells;
                    for (int bx = 0; bx < cells; bx += kBlockCells)
                    {
                        MeshData block;
                        for (int cz = bz; cz < std::min(bz + kBlockCells, cells); ++cz)
                        {
                            for (int cx = bx; cx < std::min(bx + kBlockCells, cells); ++cx)
                            {
                                const auto ux = static_cast<uint32_t>(cx);
                                const auto uz = static_cast<uint32_t>(cz);
                                if (Hash01(seed ^ 0x9EBB1Eu, ux, uz) > lying)
                                {
                                    continue;
                                }
                                const int count = 1 + static_cast<int>(Hash01(seed, ux * 7u + 1u, uz) * 3.0f);
                                for (int p = 0; p < count; ++p)
                                {
                                    const auto k = static_cast<uint32_t>(p) * 31u;
                                    const float x = m_plan.origin.x - kOut + (static_cast<float>(cx) + Hash01(seed, ux + k, uz * 3u + 1u)) * kCell;
                                    const float z = m_plan.origin.z - kOut + (static_cast<float>(cz) + Hash01(seed, ux + k, uz * 3u + 2u)) * kCell;
                                    if (m_terrain.PastRoam(x, z) > 6.0f || m_terrain.Normal(x, z).y < 0.8f || m_plan.OnBuilding({x, z}, 0.5f) ||
                                        m_terrain.NearOpening(x, z, 0.5f)) // The ground left out over a cave's mouth
                                    {
                                        continue;
                                    }
                                    // Mostly small, now and then a stone a hand across
                                    const float pick = Hash01(seed, ux + k, uz * 3u + 3u);
                                    const float size = pick > 0.9f ? 0.2f + 0.15f * Hash01(seed, ux + k, uz * 5u) : 0.06f + 0.12f * pick;
                                    const float yaw = Hash01(seed, ux + k, uz * 5u + 1u) * glm::two_pi<float>();
                                    const glm::quat turn = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                                    const glm::vec3 foot{x, m_terrain.Height(x, z) - size * sunk, z};
                                    const size_t half = stones.size() / 2;
                                    const MeshData& stone = stones[(pick > 0.9f ? half : 0) + static_cast<size_t>(ux * 5u + uz * 3u + static_cast<uint32_t>(p)) % half];
                                    const uint32_t shade = PaintVertex(glm::vec3(0.7f + 0.5f * Hash01(seed, ux + k, uz * 5u + 2u)));
                                    const auto base = static_cast<uint32_t>(block.vertices.size());
                                    for (MeshVertex vertex : stone.vertices)
                                    {
                                        vertex.position = foot + turn * (vertex.position * glm::vec3(size, size * 0.8f, size));
                                        vertex.normal = turn * vertex.normal;
                                        vertex.color = shade;
                                        block.vertices.push_back(vertex);
                                    }
                                    for (const uint32_t index : stone.indices)
                                    {
                                        block.indices.push_back(base + index);
                                    }
                                }
                            }
                        }
                        blocks[static_cast<size_t>(row)].push_back(std::move(block));
                    }
                }));
            }
            for (std::future<void>& done : work)
            {
                LoadingAwait(done);
            }
            builder.BeginBatching(kCell * kBlockCells, true);
            builder.SetDrawDistance(60.0f);
            for (const std::vector<MeshData>& row : blocks)
            {
                for (const MeshData& block : row)
                {
                    if (!block.vertices.empty())
                    {
                        builder.AddMesh("site_pebbles", Transform{}, block, rockMaterial, false);
                    }
                }
            }
            builder.SetDrawDistance(0.0f);
            builder.BeginBatching(96.0f, true);
        }
        mark("pebbles");
        // Drifts against the buildings on a snow or sand world
        if (m_look.biome == "frozen" || m_look.surface == "sand")
        {
            const float deepest = m_look.biome == "frozen" ? 0.9f : 0.55f;
            const float windAngle = WindAngle(seed);
            const glm::vec2 wind{std::cos(windAngle), std::sin(windAngle)};
            MeshData drifts;
            MeshData buried;
            // What stands on the ground about the buildings
            std::vector<std::pair<glm::vec2, float>> standing;
            for (const SitePlan::Block& block : m_plan.blocks)
            {
                standing.emplace_back(glm::vec2(block.centre.x, block.centre.z), std::max(block.size.x, block.size.z) * 0.5f);
            }
            for (const SitePlan::Lamp& lamp : m_plan.lamps)
            {
                if (lamp.kind != SitePlan::LampKind::Flood)
                {
                    standing.emplace_back(glm::vec2(lamp.position.x, lamp.position.z), 0.3f);
                }
            }
            for (const SitePlan::Signpost& sign : m_plan.signposts)
            {
                standing.emplace_back(glm::vec2(sign.foot.x, sign.foot.z), 0.6f);
            }
            for (const Outpost::Standing& thing : m_standing)
            {
                standing.emplace_back(glm::vec2(thing.at.x, thing.at.z), 1.0f);
            }
            for (size_t b = 0; b < m_plan.buildings.size(); ++b)
            {
                // None against one standing on stilts
                if (b < m_stilts.size() && m_stilts[b] > 0.0f)
                {
                    continue;
                }
                const FacilityLayout& building = m_plan.buildings[b];
                const bool under = building.outside.drifted[0] > 0.0f;
                MeshData& into = under ? buried : drifts;
                std::vector<glm::vec2> doors;
                for (const FacilityLayout::Exit& exit : building.exits)
                {
                    const glm::vec3 at = FacilityMap::ExitOutside(building, exit, 0.5f);
                    doors.emplace_back(at.x, at.z);
                }
                const auto deepAt = [&](int side, glm::vec2 out)
                {
                    return under ? building.outside.drifted[static_cast<size_t>(side)]
                                 : deepest * glm::mix(0.3f, 1.0f, glm::smoothstep(-0.3f, 0.8f, glm::dot(out, wind)));
                };
                const auto reachOf = [&](float h) { return 0.4f + h * (under ? 3.0f : 2.4f); };
                const auto byDoors = [&](glm::vec2 at, float deep)
                {
                    float keep = 1.0f;
                    for (const glm::vec2& door : doors)
                    {
                        keep *= glm::smoothstep(1.4f, 1.4f + std::max(1.2f, deep * 1.2f), glm::distance(door, at));
                    }
                    return keep;
                };
                // Snowed under, scooped out round anything standing in it
                const auto byThings = [&](glm::vec2 p)
                {
                    float keep = 1.0f;
                    for (const auto& [at, radius] : standing)
                    {
                        keep *= under ? glm::smoothstep(radius + 1.5f, radius + 3.5f, glm::distance(at, p)) : 1.0f;
                    }
                    return keep;
                };
                // Its outside corners on the ground, and how deep the snow is in each
                struct Corner
                {
                    glm::vec2 at;
                    glm::vec2 out;
                    float deep;
                };
                std::vector<Corner> corners;
                const glm::vec2 origin{building.origin.x, building.origin.z};
                for (const FacilityLayout::OuterCorner& corner : building.OuterCorners())
                {
                    // Nor round a corner onto a ruin
                    const glm::ivec2 cell = corner.at + glm::ivec2(corner.out.x > 0 ? -1 : 0, corner.out.y > 0 ? -1 : 0);
                    const FacilityLayout::Ruin& ruin = building.ruin;
                    // Nor round a buried part's corner
                    if (corner.low != 0 || corner.high <= building.ground || ruin.Height(cell.x + corner.out.x, cell.y) > 0 || ruin.Height(cell.x, cell.y + corner.out.y) > 0 ||
                        ruin.Height(cell.x + corner.out.x, cell.y + corner.out.y) > 0)
                    {
                        continue;
                    }
                    const glm::vec2 out{static_cast<float>(corner.out.x), static_cast<float>(corner.out.y)};
                    const float deep = 0.8f * std::min(deepAt(out.x < 0.0f ? 0 : 1, {out.x, 0.0f}), deepAt(out.y < 0.0f ? 2 : 3, {0.0f, out.y}));
                    corners.push_back({origin + glm::vec2(corner.at) * FacilityLayout::kCell, out, deep});
                }
                const auto cornerAt = [&](glm::vec2 at)
                {
                    for (const Corner& corner : corners)
                    {
                        if (glm::distance(corner.at, at) < 0.01f)
                        {
                            return corner.deep;
                        }
                    }
                    return -1.0f;
                };
                constexpr int kAcross = 6;
                for (const FacilityLayout::OuterWall& wall : building.OuterWalls())
                {
                    // Not the wall left standing where a building half fallen in broke
                    const int past = wall.side == 0 || wall.side == 2 ? wall.line - 1 : wall.line;
                    const int mid = (wall.from + wall.to) / 2;
                    // Nor a buried part's wall, its top under the ground
                    if (wall.low != 0 || wall.high <= building.ground || (wall.side < 2 ? building.ruin.Height(past, mid) : building.ruin.Height(mid, past)) > 0)
                    {
                        continue;
                    }
                    const float line = static_cast<float>(wall.line) * FacilityLayout::kCell;
                    const float a = static_cast<float>(wall.from) * FacilityLayout::kCell;
                    const float c = static_cast<float>(wall.to) * FacilityLayout::kCell;
                    glm::vec2 from;
                    glm::vec2 to;
                    glm::vec2 out;
                    switch (wall.side)
                    {
                    case 0: from = origin + glm::vec2(line, a); to = origin + glm::vec2(line, c); out = {-1.0f, 0.0f}; break;
                    case 1: from = origin + glm::vec2(line, c); to = origin + glm::vec2(line, a); out = {1.0f, 0.0f}; break;
                    case 2: from = origin + glm::vec2(c, line); to = origin + glm::vec2(a, line); out = {0.0f, -1.0f}; break;
                    default: from = origin + glm::vec2(a, line); to = origin + glm::vec2(c, line); out = {0.0f, 1.0f}; break;
                    }
                    const float height = deepAt(wall.side, out);
                    // At each end
                    const float ends[2] = {cornerAt(from), cornerAt(to)};
                    const float taper = 2.5f + (under ? height * 0.8f : 0.0f);
                    const float length = glm::distance(from, to);
                    const int along = std::max(static_cast<int>(length / 0.5f), 2);
                    const auto base = static_cast<uint32_t>(into.vertices.size());
                    for (int i = 0; i <= along; ++i)
                    {
                        const float t = static_cast<float>(i) / static_cast<float>(along);
                        const glm::vec2 at = glm::mix(from, to, t) + out * 0.03f;
                        // Uneven along it, smoothly
                        const float knot = t * length / 2.0f;
                        const auto k0 = static_cast<uint32_t>(knot);
                        const float f = glm::smoothstep(0.0f, 1.0f, knot - static_cast<float>(k0));
                        const float uneven = glm::mix(Hash01(seed, static_cast<uint32_t>(b * 64u + static_cast<size_t>(wall.side) * 16u + static_cast<size_t>(wall.line)), k0),
                                                      Hash01(seed, static_cast<uint32_t>(b * 64u + static_cast<size_t>(wall.side) * 16u + static_cast<size_t>(wall.line)), k0 + 1u), f);
                        float h = height * (0.6f + 0.4f * uneven);
                        const float end = t < 0.5f ? ends[0] : ends[1];
                        h = glm::mix(std::max(end, 0.0f), h, glm::smoothstep(0.0f, taper, std::min(t, 1.0f - t) * length));
                        h *= byDoors(at, height);
                        const float reach = reachOf(h);
                        for (int k = 0; k <= kAcross; ++k)
                        {
                            const float u = static_cast<float>(k) / static_cast<float>(kAcross);
                            const glm::vec2 p = at + out * (reach * u);
                            MeshVertex vertex;
                            // Highest at the wall, falling away in a curve to nothing
                            vertex.position = {p.x, m_terrain.Height(p.x, p.y) + h * std::pow(1.0f - u, 1.6f) * byThings(p) - 0.02f, p.y};
                            vertex.uv = p;
                            into.vertices.push_back(vertex);
                        }
                    }
                    for (int i = 0; i < along; ++i)
                    {
                        for (int k = 0; k < kAcross; ++k)
                        {
                            const auto a0 = base + static_cast<uint32_t>(i * (kAcross + 1) + k);
                            const auto c0 = a0 + static_cast<uint32_t>(kAcross + 1);
                            // Wound to face up
                            into.indices.insert(into.indices.end(), {a0, a0 + 1, c0, a0 + 1, c0 + 1, c0});
                        }
                    }
                }
                for (const Corner& corner : corners)
                {
                    constexpr int kArc = 6;
                    const auto base = static_cast<uint32_t>(into.vertices.size());
                    // From the side along x's way out round to the side along z's
                    const bool turn = corner.out.x * corner.out.y > 0.0f;
                    for (int i = 0; i <= kArc; ++i)
                    {
                        const float angle = glm::half_pi<float>() * static_cast<float>(turn ? kArc - i : i) / static_cast<float>(kArc);
                        const glm::vec2 dir{corner.out.x * std::cos(angle), corner.out.y * std::sin(angle)};
                        const glm::vec2 at = corner.at + dir * 0.03f;
                        const float h = corner.deep * byDoors(at, corner.deep);
                        const float reach = reachOf(h);
                        for (int k = 0; k <= kAcross; ++k)
                        {
                            const float u = static_cast<float>(k) / static_cast<float>(kAcross);
                            const glm::vec2 p = at + dir * (reach * u);
                            MeshVertex vertex;
                            vertex.position = {p.x, m_terrain.Height(p.x, p.y) + h * std::pow(1.0f - u, 1.6f) * byThings(p) - 0.02f, p.y};
                            vertex.uv = p;
                            into.vertices.push_back(vertex);
                        }
                    }
                    for (int i = 0; i < kArc; ++i)
                    {
                        for (int k = 0; k < kAcross; ++k)
                        {
                            const auto a0 = base + static_cast<uint32_t>(i * (kAcross + 1) + k);
                            const auto c0 = a0 + static_cast<uint32_t>(kAcross + 1);
                            into.indices.insert(into.indices.end(), {a0, a0 + 1, c0, a0 + 1, c0 + 1, c0});
                        }
                    }
                }
            }
            // Lit by its own shape
            for (MeshData* mesh : {&drifts, &buried})
            {
                std::vector<glm::vec3> normals(mesh->vertices.size(), glm::vec3(0.0f));
                for (size_t i = 0; i + 2 < mesh->indices.size(); i += 3)
                {
                    const uint32_t a = mesh->indices[i];
                    const uint32_t b = mesh->indices[i + 1];
                    const uint32_t c = mesh->indices[i + 2];
                    const glm::vec3 n = glm::cross(mesh->vertices[b].position - mesh->vertices[a].position, mesh->vertices[c].position - mesh->vertices[a].position);
                    normals[a] += n;
                    normals[b] += n;
                    normals[c] += n;
                }
                for (size_t i = 0; i < normals.size(); ++i)
                {
                    mesh->vertices[i].normal = glm::length(normals[i]) > 1.0e-9f ? glm::normalize(normals[i]) : glm::vec3(0.0f, 1.0f, 0.0f);
                }
            }
            if (!drifts.vertices.empty())
            {
                builder.AddMesh("site_drifts", Transform{}, drifts, m_groundMaterial, false);
            }
            // A building snowed under
            if (!buried.vertices.empty())
            {
                builder.AddMesh("site_drifts", Transform{}, buried, m_groundMaterial, true);
            }
            // On a frozen world the snow on their roofs (RoofSnow)
            if (m_look.biome == "frozen")
            {
                MeshData roofs;
                for (size_t b = 0; b < m_plan.buildings.size(); ++b)
                {
                    const FacilityLayout& building = m_plan.buildings[b];
                    const MeshData snow = RoofSnow(building, building.outside.drifted[0] > 0.0f ? 0.45f : 0.15f, Mix(seed, 0x5A0Fu + static_cast<uint32_t>(b)));
                    const auto base = static_cast<uint32_t>(roofs.vertices.size());
                    roofs.vertices.insert(roofs.vertices.end(), snow.vertices.begin(), snow.vertices.end());
                    for (const uint32_t index : snow.indices)
                    {
                        roofs.indices.push_back(base + index);
                    }
                }
                if (!roofs.indices.empty())
                {
                    builder.AddMesh("site_roof_snow", Transform{}, roofs, m_groundMaterial, false);
                }
            }
        }
        builder.SetShadows(true);
        mark("drifts");
        // The far trees, made by now
        const FarBlocks farBlocks = LoadingAwait(farTrees);
        m_farTrees.clear();
        for (const auto& [key, block] : farBlocks)
        {
            const MeshHandle mesh = meshes.Upload(block, m_tag + "_far_trees_" + std::to_string(key.first) + "_" + std::to_string(key.second));
            m_meshHandles.push_back(mesh);
            const Entity entity = scene.CreateMeshEntity("site_far_trees", Transform{}, mesh, Material::Diffuse(glm::vec3(1.0f), 0.85f));
            if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
            {
                renderer->castsShadow = false;
                renderer->blocksSky = false;
                renderer->farVisible = true;
                renderer->ignoresHiddenRegions = true; // ShowFarLand hides it
            }
            m_entities.push_back(entity);
            m_farTrees.push_back(entity);
        }
        mark("far trees");
        // The grass all over where the world grows it (UpdateCover)
        m_coverDensity = m_look.biome == "jungle" ? 6.5f : m_look.biome == "temperate" ? 5.2f : m_look.biome == "oceanic" ? 3.8f : 0.0f;
        m_tufts.clear();
        for (int variant = 0; variant < SiteScatter::kVariants; ++variant)
        {
            m_tufts.push_back(SiteScatter::Leaves(SiteScatter::Kind::Grass, variant, seed, grassColour));
        }
        m_coverMaterial = leaves;
        m_coverMaterial.cover = true;
        m_coverMaterial.soft = true;
        m_coverMaterial.baseColor = grassColour * 2.4f;
        m_coverDetail = -1.0f; // Every square of it made anew
        m_bloomMaterial = leaves;
        m_bloomMaterial.baseColor = glm::vec3(1.0f);
        m_bloomMaterial.baseColorTexture = Surfaces::Card("flowers");
        m_bloomMaterial.cover = true;
        m_bloomMaterial.bloom = true;
        m_bloomMaterial.soft = true;
        m_bladeMaterial = m_coverMaterial;
        m_bladeMaterial.baseColorTexture = TextureHandle{};
        m_bladeMaterial.baseColor = grassColour * glm::vec3(0.95f, 1.02f, 0.8f);
        m_bladeMaterial.shaped = true;
        m_flowerMaterial = m_bladeMaterial;
        m_flowerMaterial.baseColor = glm::vec3(1.0f);
        m_flowerMaterial.bloom = true;
        m_bladeTufts.clear();
        m_flowerShapes.clear();
        for (uint32_t variant = 0; variant < 8; ++variant)
        {
            m_bladeTufts.push_back(Meadow::Tuft(variant + 1u));
        }
        for (uint32_t variant = 0; variant < 4; ++variant)
        {
            for (int kind = 0; kind < Meadow::kFlowerKinds; ++kind)
            {
                m_flowerShapes.push_back(Meadow::Flower(kind, variant + 1u));
            }
        }
        m_bladeDetail = -1.0f;
        PRED_LOG_INFO(Gameplay, "Site scatter: {} things on the ground ({})", scattered.size(), m_look.biome);
    }

    builder.SetStructure(0);

    mark("scatter");
    // The shuttle on the pad, standing on it and part of the site's structure
    if (!groundOnly)
    {
        m_shuttle.Build(scene, meshes, &physics, Vehicles::Load("shuttle"), ShuttleHome(), ground, "site_shuttle_");
        PlaceShuttleLamp(scene, lights);
    }

    mark("shuttle");
    const Material housingMaterial = Surfaces::Apply(Material::Diffuse({0.16f, 0.17f, 0.18f}, 0.5f), "helmet_composite", 1.0f, 0.0f);
    const auto between = [&](const std::string& name, glm::vec3 from, glm::vec3 to, float radius, const Material& material)
    {
        // A rod from one point to another
        const glm::vec3 run = to - from;
        Transform rod;
        rod.position = (from + to) * 0.5f;
        rod.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run));
        builder.AddMesh(name, rod, Primitives::Cylinder(radius, glm::length(run), 12), material);
    };
    // A lamp's head round its lens at `at`
    const auto head = [&](const glm::vec3& at, const glm::vec3& direction)
    {
        const glm::vec3 down{0.0f, -1.0f, 0.0f};
        const glm::vec3 shine = glm::normalize(direction);
        const glm::quat turn = glm::dot(down, shine) > 0.999f ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f) : glm::rotation(down, shine);
        Transform housing;
        housing.rotation = turn;
        housing.position = at + turn * glm::vec3(0.0f, 0.085f, 0.0f);
        builder.AddMesh("site_lamp_head", housing, Primitives::Box({0.56f, 0.15f, 0.32f}), housingMaterial, false);
        housing.position = at + turn * glm::vec3(0.0f, 0.18f, 0.0f);
        builder.AddMesh("site_lamp_head", housing, Primitives::Box({0.4f, 0.05f, 0.12f}), housingMaterial, false);
        return at + turn * glm::vec3(0.0f, 0.2f, 0.0f);
    };
    for (SitePlan::Lamp& lamp : m_plan.lamps)
    {
        if (lamp.kind != SitePlan::LampKind::Flood)
        {
            continue;
        }
        for (const SitePlan::Tube& tube : m_plan.tubes)
        {
            for (const glm::vec3& end : {tube.points.front(), tube.points.back()})
            {
                // Up over the tube built onto that door, or in under a covered way's roof
                if (glm::distance(glm::vec2(lamp.position.x, lamp.position.z), glm::vec2(end.x, end.z)) < 2.2f)
                {
                    if (tube.open)
                    {
                        lamp.position.y = tube.points.front().y + 2.6f;
                        continue;
                    }
                    lamp.position.y = std::max(lamp.position.y, tube.points.front().y + SiteTubes::kTop + 0.75f);
                }
            }
        }
        for (const FacilityLayout& building : m_plan.buildings)
        {
            if (!building.outside.airlocks)
            {
                continue;
            }
            for (const FacilityLayout::Exit& exit : building.exits)
            {
                if (exit.tubed || (exit.roomy && !exit.bay))
                {
                    continue;
                }
                const glm::vec3 door = FacilityMap::ExitOutside(building, exit, 0.0f);
                const glm::vec2 out = exit.side == 0 ? glm::vec2(-1.0f, 0.0f) : exit.side == 1 ? glm::vec2(1.0f, 0.0f)
                                    : exit.side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
                if (glm::distance(glm::vec2(lamp.position.x, lamp.position.z), glm::vec2(door.x, door.z) + out * 0.75f) < 1.0f)
                {
                    // On the edge of its roof, over the AIRLOCK lettered over its door
                    const float past = FacilitySpec::kAirlockDepth + FacilitySpec::kAirlockWall;
                    const glm::vec2 at = glm::vec2(door.x, door.z) + out * (0.75f + past);
                    lamp.position = glm::vec3(at.x, lamp.position.y, at.y);
                    lamp.position.y = building.GroundLevel() + FacilitySpec::kAirlockHeight + (exit.bay ? 0.4f : 0.0f) + 0.12f;
                }
            }
        }
    }
    for (size_t i = 0; i < m_plan.lamps.size(); ++i)
    {
        const SitePlan::Lamp& lamp = m_plan.lamps[i];
        const float raise = lift({lamp.position.x, lamp.position.z}, lamp.kind == SitePlan::LampKind::Beacon ? 0.3f : 0.5f);
        const glm::vec3 at = lamp.position + glm::vec3(0.0f, lamp.kind == SitePlan::LampKind::Flood ? 0.0f : raise, 0.0f);
        glm::vec3 back{-lamp.direction.x, 0.0f, -lamp.direction.z};
        back = glm::length(back) > 0.05f ? glm::normalize(back) : glm::vec3(1.0f, 0.0f, 0.0f);
        builder.SetStructure(physics.NewOverlapGroup());
        if (lamp.kind == SitePlan::LampKind::Pole)
        {
            // Set back from over where it shines, holding its head out on the arm
            const glm::vec3 foot = glm::vec3(lamp.position.x, m_plan.origin.y + raise, lamp.position.z) + back * 0.9f;
            const glm::vec3 hang = head(at, lamp.direction);
            const float top = hang.y + 0.35f;
            Transform plinth;
            plinth.position = foot + glm::vec3(0.0f, 0.1f, 0.0f);
            builder.AddMesh("site_pole_plinth", plinth, Primitives::Cylinder(0.26f, 0.5f, 16), padMaterial);
            Transform pole;
            pole.position = glm::vec3(foot.x, (foot.y + 0.35f + top) * 0.5f, foot.z);
            builder.AddMesh("site_pole", pole, Primitives::Frustum(0.09f, 0.06f, top - foot.y - 0.35f, 12), poleMaterial);
            // The arm out level from just under its top to over the head
            const glm::vec3 elbow{hang.x, top - 0.08f, hang.z};
            between("site_pole_arm", glm::vec3(foot.x, top - 0.08f, foot.z) + back * 0.05f, elbow + back * 0.04f, 0.045f, poleMaterial);
            between("site_pole_arm", elbow + glm::vec3(0.0f, 0.04f, 0.0f), hang - glm::vec3(0.0f, 0.02f, 0.0f), 0.04f, poleMaterial);
        }
        else if (lamp.kind == SitePlan::LampKind::Flood)
        {
            // Over a door
            const glm::vec3 hang = head(at, lamp.direction);
            const float toWall = 0.75f - (FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall) - glm::dot(hang - at, back);
            const glm::vec3 wall = hang + back * toWall;
            between("site_lamp_bracket", hang - glm::vec3(0.0f, 0.02f, 0.0f) + glm::vec3(0.0f, 0.06f, 0.0f), wall + glm::vec3(0.0f, 0.04f, 0.0f), 0.035f, poleMaterial);
            Transform plate;
            plate.position = wall + glm::vec3(0.0f, 0.04f, 0.0f) + back * 0.005f;
            plate.rotation = glm::angleAxis(std::atan2(back.x, back.z), glm::vec3(0.0f, 1.0f, 0.0f));
            builder.AddMesh("site_lamp_bracket", plate, Primitives::Box({0.22f, 0.3f, 0.04f}), poleMaterial, false);
        }
        else if (lamp.kind == SitePlan::LampKind::Mast)
        {
            // The way in's beacon
            const glm::vec3 foot{lamp.position.x, m_plan.origin.y + raise, lamp.position.z};
            Transform footing;
            footing.position = foot + glm::vec3(0.0f, 0.05f, 0.0f);
            builder.AddMesh("site_mast_footing", footing, Primitives::Box({0.9f, 0.6f, 0.9f}), padMaterial);
            Transform mast;
            mast.position = glm::vec3(foot.x, (foot.y + 0.35f + at.y - 0.08f) * 0.5f, foot.z);
            builder.AddMesh("site_mast", mast, Primitives::Frustum(0.12f, 0.05f, at.y - 0.08f - foot.y - 0.35f, 12), poleMaterial);
        }
        else
        {
            const glm::vec3 foot{lamp.position.x, m_plan.origin.y + raise, lamp.position.z};
            Transform base;
            base.position = foot + glm::vec3(0.0f, 0.03f, 0.0f);
            builder.AddMesh("site_beacon_post", base, Primitives::Cylinder(0.16f, 0.06f, 14), poleMaterial);
            Transform post;
            post.position = foot + glm::vec3(0.0f, 0.06f + 0.42f, 0.0f);
            builder.AddMesh("site_beacon_post", post, Primitives::Cylinder(0.06f, 0.84f, 12), poleMaterial);
        }
        builder.SetStructure(0);
        if (lights != nullptr)
        {
            if (lamp.kind == SitePlan::LampKind::Beacon || lamp.kind == SitePlan::LampKind::Mast)
            {
                // Red, pulsing slowly, on its own
                lights->Add(scene, meshes, LightKind::Emergency, LightMood::Pulse, at, glm::vec3(0.0f, 1.0f, 0.0f), 0, Mix(seed, 0xBEAC0u + static_cast<uint32_t>(i)) | 1u, lamp.range);
                continue;
            }
            lights->Add(scene, meshes, LightKind::Area, MoodOf(lamp.mood), at, lamp.direction, 0, Mix(seed, 0x1A3Bu + static_cast<uint32_t>(i)) | 1u,
                        lamp.range);
        }
    }
    // The covered ways between its buildings (SitePlan::Tube)
    builder.SetShadows(true);
    SiteTubes::Build({scene, meshes, physics, builder, lights}, m_plan.tubes, seed, [this](float x, float z) { return m_terrain.Height(x, z); }, m_tubeInsides);
    // The signs: one by each building's main door with its name on it
    {
        const Material letterMaterial = Material::Diffuse({0.8f, 0.8f, 0.76f}, 0.7f);
        for (const SitePlan::Signpost& sign : m_plan.signposts)
        {
            const float raise = lift({sign.foot.x, sign.foot.z}, 0.15f);
            const glm::vec3 foot{sign.foot.x, m_plan.origin.y + raise, sign.foot.z};
            const glm::quat turn = glm::angleAxis(sign.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            builder.SetStructure(physics.NewOverlapGroup());
            Transform stand;
            stand.position = foot;
            stand.rotation = turn;
            for (const PropKit::Part& part : PropKit::Find("site_sign"))
            {
                builder.AddMesh("site_sign", stand, part.mesh, FacilityMap::PartMaterial(part.kind), false);
            }
            Transform solid;
            solid.position = foot + glm::vec3(0.0f, 0.85f, 0.0f);
            solid.rotation = turn;
            m_bodies.push_back(physics.CreateBox({0.62f, 0.85f, 0.04f}, solid, BodyMotion::Static));
            builder.SetStructure(0);
            Transform words;
            words.position = foot + glm::vec3(0.0f, 1.36f, 0.0f) + turn * glm::vec3(0.0f, 0.0f, -0.0305f);
            words.rotation = turn;
            builder.AddMesh("site_sign_words", words, Lettering::Mesh(sign.text, 0.17f), letterMaterial, false);
        }
    }
    physics.OptimizeBroadPhase();
    // The windsock by the pad
    m_windsock = Entity{};
    m_windsockPivot = glm::vec3(0.0f);
    if (glm::length(m_plan.windsock) > 0.0f && !m_terrain.Submerged())
    {
        const float raise = lift({m_plan.windsock.x, m_plan.windsock.z}, 0.3f);
        const glm::vec3 foot{m_plan.windsock.x, m_plan.origin.y + raise, m_plan.windsock.z};
        Transform pole;
        pole.position = foot + glm::vec3(0.0f, 2.75f, 0.0f);
        builder.SetStructure(physics.NewOverlapGroup());
        builder.AddBox("site_windsock_pole", pole, {0.1f, 5.5f, 0.1f}, poleMaterial);
        builder.SetStructure(0);
        m_windsockPivot = foot + glm::vec3(0.0f, 5.45f, 0.0f);
        PRED_LOG_DEBUG(Gameplay, "Site windsock at {:.1f} {:.1f} {:.1f}", foot.x, foot.y, foot.z);
        const MeshHandle mesh = meshes.CreateDynamic(SockShape(m_windsockPivot, 0.0f, 0.0f, 0.0f), m_tag + "_windsock");
        m_meshHandles.push_back(mesh);
        m_windsockMesh = mesh;
        // Coarse cloth, laid by the sock's own length and girth so that it moves with it
        Material cloth = Material::Diffuse(glm::vec3(1.0f), 0.85f);
        cloth.normalTexture = Surfaces::Apply(cloth, "fabric_cushion", 1.0f).normalTexture;
        cloth.normalByUV = true;
        cloth.weave = 48.0f;
        m_windsock = scene.CreateMeshEntity("site_windsock", Transform{}, mesh, cloth);
        m_entities.push_back(m_windsock);
    }
    // Fences over the land, each bay sloped with the ground it crosses
    constexpr float kFenceFittingsSeen = 60.0f;
    for (const SitePlan::Fence& fence : m_plan.fences)
    {
        const float tall = fence.kind == "fence_low_" ? 1.2f : fence.kind == "fence_mid_" ? 2.2f : 3.0f;
        const std::vector<glm::vec2>& line = fence.line;
        std::vector<float> stands;
        for (const glm::vec2& at : line)
        {
            stands.push_back(lift(at, 0.12f) - 0.02f);
        }
        // Over any hump between two posts
        std::vector<float> tops = stands;
        for (size_t i = 0; i + 1 < line.size(); ++i)
        {
            float over = 0.0f;
            for (int k = 1; k < 8; ++k)
            {
                const float t = static_cast<float>(k) / 8.0f;
                const glm::vec2 at = glm::mix(line[i], line[i + 1], t);
                over = std::max(over, m_terrain.Height(at.x, at.y) - m_plan.origin.y - glm::mix(stands[i], stands[i + 1], t));
            }
            tops[i] = std::max(tops[i], stands[i] + over);
            tops[i + 1] = std::max(tops[i + 1], stands[i + 1] + over);
        }
        const auto steep = [&](size_t i) { return std::abs(tops[i + 1] - tops[i]) > 1.7f; };
        builder.SetStructure(ground);
        for (size_t i = 0; i < line.size(); ++i)
        {
            const bool ends = i + 1 == line.size();
            const glm::vec2 way = glm::normalize(ends ? line[i] - line[i - 1] : line[i + 1] - line[i]);
            Transform where;
            where.position = {line[i].x, m_plan.origin.y + stands[i], line[i].y};
            where.rotation = glm::angleAxis(std::atan2(-way.y, way.x), glm::vec3(0.0f, 1.0f, 0.0f));
            const bool alone = (i == 0 || steep(i - 1)) && (ends || steep(i));
            if (!alone)
            {
                Transform post = where;
                post.scale.y = 1.0f + (tops[i] - stands[i]) / tall;
                for (const PropKit::Part& part : PropKit::Find(fence.kind + "post"))
                {
                    const bool fittings = part.kind == FacilityMap::Piece::Kind::Steel || part.kind == FacilityMap::Piece::Kind::DarkSteel;
                    builder.SetDrawDistance(fittings ? kFenceFittingsSeen : 0.0f);
                    builder.SetShadows(!fittings);
                    builder.AddMesh("site_fence_post", post, part.mesh, FacilityMap::PartMaterial(part.kind), false);
                }
                builder.SetDrawDistance(0.0f);
                builder.SetShadows(true);
            }
            if (ends || steep(i))
            {
                continue;
            }
            const float length = glm::distance(line[i], line[i + 1]);
            const float rise = tops[i + 1] - tops[i];
            where.position.y = m_plan.origin.y + tops[i];
            const auto laid = [&](MeshData mesh)
            {
                for (MeshVertex& vertex : mesh.vertices)
                {
                    const float along = vertex.position.x / 2.5f;
                    vertex.position.y += along * rise + 0.03f;
                    vertex.position.x = along * length;
                }
                return mesh;
            };
            builder.SetShade(MapBuilder::Shade::Fine);
            for (const PropKit::Part& part : PropKit::Find(fence.kind + "panel"))
            {
                const bool fittings = part.kind == FacilityMap::Piece::Kind::Steel || part.kind == FacilityMap::Piece::Kind::DarkSteel;
                builder.SetDrawDistance(fittings ? kFenceFittingsSeen : 0.0f);
                builder.SetShadows(!fittings && part.kind != FacilityMap::Piece::Kind::Glass);
                builder.AddMesh("site_fence_panel", where, laid(part.mesh), FacilityMap::PartMaterial(part.kind), false);
            }
            builder.SetDrawDistance(0.0f);
            builder.SetShadows(true);
            builder.SetShade(MapBuilder::Shade::Coarse);
            builder.AddMesh("site_fence_shade", where, laid(PropKit::FenceShade(fence.kind + "panel")), Material::Diffuse(glm::vec3(0.5f), 1.0f), false);
            builder.SetShade(MapBuilder::Shade::All);
            builder.SetShadows(true);
            Transform solid;
            solid.position = glm::vec3((line[i].x + line[i + 1].x) * 0.5f, m_plan.origin.y + (tops[i] + tops[i + 1]) * 0.5f + tall * 0.5f, (line[i].y + line[i + 1].y) * 0.5f);
            solid.rotation = where.rotation * glm::angleAxis(std::atan2(rise, length), glm::vec3(0.0f, 0.0f, 1.0f));
            builder.AddSolid(solid, {std::hypot(length, rise), tall, 0.08f});
        }
        builder.SetStructure(0);
    }
    for (const SitePlan::Yard& place : m_plan.yards)
    {
        const auto kind = static_cast<OutpostAreas::Kind>(place.kind);
        const std::shared_ptr<Outpost::Layout> made = LoadingAside([kind, place] { return OutpostAreas::Alone(kind, place.seed, place.yaw); });
        const CinePose home{glm::vec3(place.at.x, m_plan.origin.y, place.at.y), glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
        auto yard = std::make_unique<Yard>();
        const std::string tag = m_tag + "_yard" + std::to_string(m_yards.size()); // each its own: meshes are kept by name
        yard->solid.SetMerged(true);
        yard->dressing.SetMerged(true);
        yard->solid.Build(scene, meshes, &physics, std::make_shared<ModelAsset>(std::move(made->solid)), home, ground, tag + "_");
        yard->solid.SetLevel(scene);
        yard->dressing.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(made->dressing)), home, 0, tag + "_dressing_");
        yard->things.Build(scene, meshes, &physics, made->props, glm::vec3(0.2f, 0.29f, 0.12f), Outpost::Trees::None, home.position, ground);
        m_yards.push_back(std::move(yard));
        if (place.valley)
        {
            YardCache(physics, place, OutpostAreas::SizeOf(kind), m_plan.origin.y + OutpostAreas::kAloneTop, m_placements);
        }
        PRED_LOG_INFO(Gameplay, "Site yard {} at {:.0f} {:.0f}, turned {:.0f}", OutpostAreas::NameOf(kind), place.at.x, place.at.y, place.yaw);
        LoadingRest();
    }
    // What is kept against its buildings, where the ground is as it was made
    std::erase_if(m_standing,
                  [&](Outpost::Standing& thing)
                  {
                      float low = m_terrain.Height(thing.at.x, thing.at.z);
                      float high = low;
                      for (const glm::vec2& off : {glm::vec2(0.6f, 0.6f), glm::vec2(-0.6f, 0.6f), glm::vec2(0.6f, -0.6f), glm::vec2(-0.6f, -0.6f)})
                      {
                          const float here = m_terrain.Height(thing.at.x + off.x, thing.at.z + off.y);
                          low = std::min(low, here);
                          high = std::max(high, here);
                      }
                      thing.at.y = low;
                      return high - low > 0.12f || std::abs(low - m_plan.origin.y) > 0.5f || !m_terrain.Dry(thing.at.x, thing.at.z);
                  });
    if (!m_standing.empty())
    {
        m_standingProps.Build(scene, meshes, &physics, m_standing, glm::vec3(0.2f, 0.29f, 0.12f), Outpost::Trees::None, glm::vec3(0.0f), ground);
        for (const Outpost::Standing& thing : m_standing)
        {
            PRED_LOG_INFO(Gameplay, "Kept by a wall: {} at {:.1f} {:.1f}, turned {:.0f}", thing.name, thing.at.x, thing.at.z, thing.yaw);
        }
    }
    // What stands out on the land round it (an outpost's)
    if (!m_plan.outlying.empty())
    {
        ModelAsset solid;
        solid.name = "site_outlying";
        ModelAsset dressing;
        dressing.name = "site_outlying_dressing";
        for (const SitePlan::Outlying& piece : m_plan.outlying)
        {
            // Not out in the sea
            if (!m_terrain.Dry(piece.at.x, piece.at.y))
            {
                continue;
            }
            const glm::vec3 foot{piece.at.x, m_plan.origin.y + lift(piece.at, piece.reach), piece.at.y};
            for (ModelPart part : piece.solid)
            {
                part.position += foot;
                solid.parts.push_back(std::move(part));
            }
            for (ModelPart part : piece.dressing)
            {
                part.position += foot;
                dressing.parts.push_back(std::move(part));
            }
        }
        const CinePose home{glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
        m_outlying.SetMerged(true);
        m_outlyingDressing.SetMerged(true);
        m_outlying.Build(scene, meshes, &physics, std::make_shared<ModelAsset>(std::move(solid)), home, ground, m_tag + "_outlying_");
        m_outlyingDressing.Build(scene, meshes, nullptr, std::make_shared<ModelAsset>(std::move(dressing)), home, 0, m_tag + "_outlying_dressing_");
    }
    mark("lamps");

    // Whether anything stands on the ground at a place
    const auto covered = [this, &physics](float x, float z)
    {
        const float ground = m_terrain.Height(x, z);
        const RayHit hit = physics.RayCastStatic(glm::vec3(x, ground + 30.0f, z), glm::vec3(0.0f, -1.0f, 0.0f), 30.5f);
        return hit && hit.position.y > ground + 0.12f;
    };
    // The marks what lives here has left (Spoor)
    m_oldSteps.clear();
    if (!groundOnly && m_fauna.Any())
    {
        const Spoor::Marks marks = Spoor::Make(seed, m_plan, m_terrain, m_fauna, [this](float x, float z) { return GroundTint(x, z); }, covered);
        m_oldSteps = marks.steps;
        for (const bool stains : {true, false})
        {
            const MeshData& shape = stains ? marks.stains : marks.solid;
            if (shape.indices.empty())
            {
                continue;
            }
            const MeshHandle mesh = meshes.Upload(shape, m_tag + (stains ? "_spoor" : "_spoor_things"));
            m_meshHandles.push_back(mesh);
            Material marked = Material::Diffuse(glm::vec3(1.0f), 0.9f);
            marked.weathering = 0.0f; // Pressed into the snow
            marked.decal = stains;
            const Entity entity = scene.CreateMeshEntity(stains ? "site_spoor" : "site_spoor_things", Transform{}, mesh, marked);
            if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
            {
                renderer->castsShadow = false;
                renderer->blocksSky = false;
                renderer->ignoresHiddenRegions = true; // Spread over the site
            }
            m_entities.push_back(entity);
            m_farParts.push_back(entity);
        }
        PRED_LOG_INFO(Gameplay, "Site spoor: {} vertices of marks, {} of things", marks.stains.vertices.size(), marks.solid.vertices.size());
    }
    // Its birds and fish (Wildlife)
    {
        Wildlife::Setup animals;
        animals.seed = seed;
        animals.biome = m_look.biome;
        animals.air = !m_look.airless && !caverned;
        animals.water = m_terrain.HasWater() && m_look.liquid == Look::Liquid::Water;
        animals.middle = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(m_plan.size * 0.5f);
        animals.size = m_plan.size;
        animals.ground = [this](float x, float z) { return m_terrain.GroundHeight(x, z); };
        animals.top = [this](float x, float z)
        {
            const float ground = m_terrain.GroundHeight(x, z);
            return m_terrain.HasWater() ? std::max(ground, m_terrain.WaterLevel()) : ground;
        };
        // The open water only
        animals.depth = [this](const glm::vec3& at, float& surface)
        {
            bool standing = false;
            const float depth = WaterAt(at, surface, &standing);
            return standing || Sealed(at) ? 0.0f : depth;
        };
        m_wildlife.Build(scene, meshes, animals);
        for (const Entity entity : m_wildlife.Entities())
        {
            m_entities.push_back(entity);
            m_farParts.push_back(entity);
        }
        for (const MeshHandle mesh : m_wildlife.Meshes())
        {
            m_meshHandles.push_back(mesh);
        }
        PRED_LOG_INFO(Gameplay, "{} wildlife: {}", groundOnly ? "Outpost" : "Site", m_wildlife.Describe());
    }
    m_built = true;
    PRED_LOG_INFO(Gameplay, "Site {}: {} buildings, {} pieces outside, {} lamps outside, {} doors in all", seed,
                  m_plan.buildings.size(), m_plan.blocks.size(), m_plan.lamps.size(), m_placements.doors.size());
    // Where its covered ways or dry tubes run, for finding them
    for (const SitePlan::Tube& tube : m_plan.tubes)
    {
        PRED_LOG_INFO(Gameplay, "Site {}: a {} from building {} to {}, by {:.1f} {:.1f} {:.1f}", seed, tube.open ? "covered way" : "tube", tube.buildingA, tube.buildingB, tube.points[1].x,
                      tube.points[1].y, tube.points[1].z);
    }
    PRED_LOG_INFO(Gameplay, "Site {} made, in ms:{}", seed, timings);
}

void SiteMap::AddBuilding(size_t b, FacilityLayout layout, const Material& earth, const std::shared_ptr<FacilityMap::Prepared>& prepared, uint32_t ground, Scene& scene, MeshLibrary& meshes,
                          PhysicsWorld& physics, LevelLights* lights)
{
    auto building = std::make_unique<FacilityMap>();
    building->SetEarth(earth);
    building->Build(std::move(layout), Mix(m_seed, static_cast<uint32_t>(b) + 1u), scene, meshes, physics, lights,
                    "site" + std::to_string(b) + "_", ground, prepared);
    const size_t doorsBefore = m_placements.doors.size();
    Append(m_placements, building->Placements());
    m_mirrors.insert(m_mirrors.end(), building->Mirrors().begin(), building->Mirrors().end());
    // Its airlocks
    for (const FacilityMap::Blueprint::Vestibule& room : building->Vestibules())
    {
        Lockout lockout;
        lockout.min = room.min;
        lockout.max = room.max;
        lockout.inner = doorsBefore + room.inner;
        lockout.outer = doorsBefore + room.outer;
        lockout.inward = room.inward;
        m_airlocks.push_back(lockout);
        if (m_terrain.Submerged())
        {
            m_lockouts.push_back(lockout);
        }
    }
    for (const FacilityLayout::Exit& exit : m_plan.buildings[b].exits)
    {
        const glm::vec3 at = FacilityMap::ExitOutside(m_plan.buildings[b], exit, 2.0f);
        PRED_LOG_INFO(Gameplay, "Site building {} ({:.0f} {:.0f} to {:.0f} {:.0f}, {} floors): a way in at {:.1f} {:.1f} {:.1f}, facing {}", b,
                      m_plan.buildings[b].origin.x, m_plan.buildings[b].origin.z, m_plan.buildings[b].origin.x + m_plan.buildings[b].width * FacilityLayout::kCell,
                      m_plan.buildings[b].origin.z + m_plan.buildings[b].depth * FacilityLayout::kCell, m_plan.buildings[b].floors, at.x, at.y, at.z,
                      exit.side == 0 ? "west" : exit.side == 1 ? "east" : exit.side == 2 ? "north" : "south");
    }
    m_ladders.insert(m_ladders.end(), building->Ladders().begin(), building->Ladders().end());
    m_seats.insert(m_seats.end(), building->Seats().begin(), building->Seats().end());
    for (FacilityMap::Lift shaft : building->Lifts())
    {
        shaft.building = static_cast<int>(b);
        shaft.lamp = AddLiftLamp(shaft, lights);
        m_lifts.push_back(shaft);
    }
    m_buildings.push_back(std::move(building));
}

void SiteMap::PlaceShuttleLamp(Scene& scene, LevelLights* lights)
{
    m_shuttleLamp = -1;
    CinePose cabinLamp;
    if (lights != nullptr && m_shuttle.Socket("lamp", cabinLamp))
    {
        const int lamp = ShipSpec::AddShuttleLamp(*lights, cabinLamp.position);
        lights->Place(scene, lamp, cabinLamp.position, glm::vec3(0.0f, -1.0f, 0.0f));
        glm::vec3 low;
        glm::vec3 high;
        ShipSpec::ShuttleCabinBounds(cabinLamp, low, high);
        lights->Bound(lamp, low, high);
        m_shuttleLamp = lamp;
    }
}

CinePose SiteMap::ShuttleHome() const
{
    // Its nose away from the site
    return {m_plan.ShuttleBase(), TurnFromDegrees({0.0f, glm::degrees(m_plan.landingYaw) + 180.0f, 0.0f})};
}

int SiteMap::AddLiftLamp(const FacilityMap::Lift& shaft, LevelLights* lights)
{
    if (lights == nullptr)
    {
        return -1;
    }
    const glm::vec3 car = shaft.centre + glm::vec3(0.0f, FacilitySpec::kLiftCarHeight - 0.05f, 0.0f);
    const int lamp = lights->AddLamp(car, {0.0f, -1.0f, 0.0f}, {1.0f, 0.95f, 0.86f}, 2.5f, 4.0f, 70.0f, 160.0f, 0);
    const float inside = FacilityLayout::kCell * 0.5f - FacilitySpec::kHalfWall; // the shaft, inside its walls
    const glm::vec3 reach{inside, 0.0f, inside};
    lights->Bound(lamp, shaft.centre - reach - glm::vec3(0.0f, 0.05f, 0.0f), shaft.centre + reach + glm::vec3(0.0f, FacilitySpec::kLiftCarHeight + 0.1f, 0.0f));
    return lamp;
}

void SiteMap::FillOccluders(OcclusionBuffer& into, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye) const
{
    std::vector<const FacilityMap*> buildings;
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        buildings.push_back(building.get());
    }
    FillOccludersOf(buildings, into, view, projection, eye);
}

void SiteMap::FillOccludersOf(const std::vector<const FacilityMap*>& buildings, OcclusionBuffer& into, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye)
{
    constexpr size_t kMost = 280;
    constexpr float kLeast = 0.0012f;
    into.Begin(view, projection);
    const glm::vec3 ahead = -glm::vec3(glm::transpose(glm::mat3(view))[2]);
    thread_local std::vector<std::pair<float, const AABB*>> best;
    best.clear();
    for (const FacilityMap* building : buildings)
    {
        for (const AABB& box : building->Occluders())
        {
            const glm::vec3 size = box.max - box.min;
            const glm::vec3 from = glm::clamp(eye, box.min, box.max) - eye;
            const glm::vec3 middle = (box.min + box.max) * 0.5f - eye;
            if (glm::dot(middle, ahead) + glm::length(size) * 0.5f < 0.0f)
            {
                continue;
            }
            const glm::vec3 way = glm::abs(middle) / std::max(glm::length(middle), 0.01f);
            const float face = size.y * size.z * way.x + size.x * size.z * way.y + size.x * size.y * way.z;
            const float share = face / std::max(glm::dot(from, from), 1.0f);
            if (share > kLeast)
            {
                best.emplace_back(share, &box);
            }
        }
    }
    const size_t many = std::min(best.size(), kMost);
    std::partial_sort(best.begin(), best.begin() + static_cast<std::ptrdiff_t>(many), best.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 0; i < many; ++i)
    {
        into.Add(best[i].second->min, best[i].second->max);
    }
    for (const FacilityMap* building : buildings)
    {
        for (const FacilityMap::Glass& glass : building->Windows())
        {
            if (glm::dot(glass.centre - eye, ahead) > 0.0f)
            {
                into.Open(glass.centre - glass.size * 0.5f, glass.centre + glass.size * 0.5f);
            }
        }
    }
}

void SiteMap::Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights)
{
    // The grass being made on another thread reads the ground
    if (m_coverBuild.valid())
    {
        m_coverBuild.wait();
        m_coverBuild = {};
    }
    ClearBlades(scene);
    m_coverOff.clear();
    m_shuttle.Clear(scene, &physics);
    m_hull.Clear(scene);
    m_gate.Clear(scene);
    m_adrift.Clear(scene, physics);
    m_shuttleLamp = -1;
    m_outlying.Clear(scene, &physics);
    m_outlyingDressing.Clear(scene, nullptr);
    for (const std::unique_ptr<Yard>& yard : m_yards)
    {
        yard->solid.Clear(scene, &physics);
        yard->dressing.Clear(scene, nullptr);
        yard->things.Clear(scene, &physics);
    }
    m_yards.clear();
    m_standingProps.Clear(scene, &physics);
    for (CoverTile& tile : m_coverTiles)
    {
        DropCoverTile(scene, tile);
    }
    m_coverTiles.clear();
    m_coverSettledAt = glm::vec2(1.0e9f);
    m_coverReady.clear();
    m_coverDensity = 0.0f;
    for (const Entity entity : m_entities)
    {
        scene.Destroy(entity);
    }
    if (m_meshLibrary != nullptr)
    {
        for (const MeshHandle mesh : m_meshHandles)
        {
            m_meshLibrary->Release(mesh);
        }
    }
    m_meshHandles.clear();
    for (const BodyHandle body : m_bodies)
    {
        physics.DestroyBody(body);
    }
    m_entities.clear();
    m_farParts.clear();
    m_bodies.clear();
    // The buildings' own, without their lights
    for (auto it = m_buildings.rbegin(); it != m_buildings.rend(); ++it)
    {
        (*it)->Clear(scene, physics, nullptr);
    }
    m_buildings.clear();
    m_ladders.clear();
    m_floods.clear();
    m_pools.clear();
    m_lockouts.clear();
    m_airlocks.clear();
    m_seaPosts.clear();
    m_ice.clear();
    if (m_iceCut.valid())
    {
        m_iceCut.wait();
        m_iceCut = {};
    }
    m_iceSheet = MeshData{};
    m_iceWalked = MeshData{};
    m_iceBody = BodyHandle{};
    m_iceHoles = MeshHandle{};
    m_mirrors.clear();
    m_tubeInsides.clear();
    m_sheds.clear();
    m_haveDeck = false;
    m_tunnelFloods.clear();
    m_stilts.clear();
    m_indoorWater = MeshHandle{};
    m_lifts.clear();
    m_seats.clear();
    ++m_seatsMade;
    if (lights != nullptr && m_hasLights)
    {
        lights->RemoveFrom(scene, m_firstLight);
    }
    m_hasLights = false;
    m_placements = {};
    m_built = false;
}

void SiteMap::Bounds(glm::vec3& min, glm::vec3& max) const
{
    constexpr float kRock = SiteTerrain::kMargin;
    min = m_plan.origin - glm::vec3(kRock, 20.0f, kRock);
    max = m_plan.origin + glm::vec3(m_plan.size + kRock, 150.0f, m_plan.size + kRock);
    // Under it as much as over it, round a ship
    min.y -= m_plan.InSpace() && m_plan.hull.ship != nullptr ? 130.0f : 0.0f;
}

float SiteMap::InCavern(const glm::vec3& at) const
{
    if (!m_built || !m_plan.cavern.There())
    {
        return 0.0f;
    }
    const float up = at.y - m_plan.cavern.Floor();
    return (1.0f - glm::smoothstep(SiteCavern::kHigh - 6.0f, SiteCavern::kLand + 4.0f, up)) * (1.0f - glm::smoothstep(-2.0f, 8.0f, m_plan.cavern.Wall(at.x, at.z)));
}

bool SiteMap::InReach(const glm::vec3& at) const
{
    return InReachOf(m_plan.origin, m_plan.size, at);
}

bool SiteMap::InReachOf(const glm::vec3& origin, float size, const glm::vec3& at)
{
    constexpr float kFoot = 14.0f;
    const glm::vec3 local = at - origin;
    return local.x > -kFoot && local.z > -kFoot && local.x < size + kFoot && local.z < size + kFoot;
}

void SiteMap::ShowFarLand(Scene& scene, const glm::vec3& eye, bool there)
{
    const bool over = m_built && there && Overhead(eye);
    std::vector<Entity> far = m_farLand;
    far.push_back(m_farScatter);
    far.insert(far.end(), m_farTrees.begin(), m_farTrees.end());
    // Nothing of the land is seen from in the cave
    const bool shut = over && InCavern(eye) > 0.99f;
    for (const Entity each : far)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(each))
        {
            renderer->visible = over && !shut;
        }
    }
    // Still in the way of the sun and the sky
    for (const Entity each : m_cavernOver)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(each))
        {
            renderer->hiddenFromCamera = shut;
        }
    }
    far.clear();
    far.insert(far.end(), m_farParts.begin(), m_farParts.end());
    for (const Entity each : far)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(each))
        {
            renderer->visible = over;
        }
    }
}

void SiteMap::ShowPower(Scene& scene, const LevelLights& lights)
{
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        building->ShowPower(scene, lights);
    }
}

void SiteMap::PoseWindsock(Scene& scene, MeshLibrary& meshes, float angle, float strength, float seconds)
{
    if (!m_windsock.IsValid() || scene.GetTransform(m_windsock) == nullptr)
    {
        return;
    }
    // Swung round on its swivel to point downwind, slowly
    const float filled = std::clamp(strength, 0.0f, 1.0f);
    m_windsockTurn += std::remainder(angle - m_windsockTurn, glm::two_pi<float>()) * 0.04f;
    const MeshData sock = SockShape(m_windsockPivot, m_windsockTurn + 0.06f * filled * std::sin(seconds * 3.7f), filled, seconds);
    AABB bounds;
    for (const MeshVertex& vertex : sock.vertices)
    {
        bounds.Expand(vertex.position);
    }
    meshes.UpdateDynamic(m_windsockMesh, sock.vertices, bounds);
}

glm::vec3 SiteMap::WithinRoam(const glm::vec3& at) const
{
    if (m_plan.InSpace() && m_plan.hull.ship != nullptr)
    {
        constexpr float kRound = 45.0f;
        const glm::vec3 low = glm::min(m_plan.hull.at + m_plan.hull.ship->low, m_plan.landing) - kRound;
        const glm::vec3 high = glm::max(m_plan.hull.at + m_plan.hull.ship->high, m_plan.landing) + kRound;
        return glm::clamp(at, low, high);
    }
    // Back inside where anybody may go (SiteTerrain::PastRoam)
    glm::vec2 p{at.x, at.z};
    for (int step = 0; step < 4; ++step)
    {
        const float past = m_terrain.PastRoam(p.x, p.y);
        if (past <= 0.0f)
        {
            break;
        }
        constexpr float e = 0.25f;
        const glm::vec2 slope{m_terrain.PastRoam(p.x + e, p.y) - m_terrain.PastRoam(p.x - e, p.y),
                              m_terrain.PastRoam(p.x, p.y + e) - m_terrain.PastRoam(p.x, p.y - e)};
        if (glm::length(slope) < 1.0e-5f)
        {
            break;
        }
        p -= glm::normalize(slope) * (past + 0.01f);
    }
    return {p.x, at.y, p.y};
}

bool SiteMap::Contains(const glm::vec3& at) const
{
    glm::vec3 min;
    glm::vec3 max;
    Bounds(min, max);
    return at.x >= min.x && at.y >= min.y && at.z >= min.z && at.x <= max.x && at.y <= max.y && at.z <= max.z;
}

bool SiteMap::UnderDeck(const glm::vec3& at, float margin) const
{
    if (!m_haveDeck || at.y > m_deckTop + margin)
    {
        return false;
    }
    // Twenty-five metres across, square on to its way along
    constexpr float kHalf = 12.5f;
    const glm::vec2 off{at.x - m_deckMiddle.x, at.z - m_deckMiddle.z};
    const glm::vec2 side{-m_deckAlong.y, m_deckAlong.x};
    return std::abs(glm::dot(off, m_deckAlong)) < kHalf + margin && std::abs(glm::dot(off, side)) < kHalf + margin;
}

int SiteMap::WindowCount() const
{
    int count = 0;
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        count += building ? static_cast<int>(building->Windows().size()) : 0;
    }
    return count;
}

const FacilityMap::Glass* SiteMap::Window(int window) const
{
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        const int here = building ? static_cast<int>(building->Windows().size()) : 0;
        if (window >= 0 && window < here)
        {
            return &building->Windows()[static_cast<size_t>(window)];
        }
        window -= here;
    }
    return nullptr;
}

int SiteMap::WindowOf(BodyHandle body) const
{
    if (!body.IsValid())
    {
        return -1;
    }
    int before = 0;
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        if (!building)
        {
            continue;
        }
        if (const int found = building->WindowOf(body); found >= 0)
        {
            return before + found;
        }
        before += static_cast<int>(building->Windows().size());
    }
    return -1;
}

bool SiteMap::BreakWindow(Scene& scene, PhysicsWorld& physics, int window, const glm::vec3& push)
{
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        const int here = building ? static_cast<int>(building->Windows().size()) : 0;
        if (window >= 0 && window < here)
        {
            return building->BreakWindow(scene, physics, window, push);
        }
        window -= here;
    }
    return false;
}

const FacilityMap::Machine* SiteMap::MachineNear(const glm::vec3& at, float reach, const std::function<bool(int building)>& powered) const
{
    const FacilityMap::Machine* nearest = nullptr;
    for (size_t b = 0; b < m_buildings.size(); ++b)
    {
        if (m_buildings[b] == nullptr || m_buildings[b]->Machines().empty() || !powered(static_cast<int>(b)))
        {
            continue;
        }
        for (const FacilityMap::Machine& machine : m_buildings[b]->Machines())
        {
            // One on another floor hardly at all
            const glm::vec3 off = (machine.at - at) * glm::vec3(1.0f, 3.0f, 1.0f);
            if (glm::length(off) < reach)
            {
                reach = glm::length(off);
                nearest = &machine;
            }
        }
    }
    return nearest;
}

void SiteMap::ShowGlassDown(Scene& scene, int window, float share, bool teeth)
{
    for (const std::unique_ptr<FacilityMap>& building : m_buildings)
    {
        const int here = building ? static_cast<int>(building->Windows().size()) : 0;
        if (window >= 0 && window < here)
        {
            building->ShowGlassDown(scene, window, share, teeth);
            return;
        }
        window -= here;
    }
}

bool SiteMap::InShed(const glm::vec3& at, float margin) const
{
    return std::any_of(m_sheds.begin(), m_sheds.end(), [&](const auto& shed) { return glm::all(glm::greaterThan(at, shed.first - margin)) && glm::all(glm::lessThan(at, shed.second + margin)); });
}

bool SiteMap::Indoors(const glm::vec3& at, float margin) const
{
    if (m_plan.Indoors(at, margin))
    {
        return true;
    }
    for (const auto& [low, high] : m_tubeInsides)
    {
        if (at.x > low.x - margin && at.x < high.x + margin && at.z > low.z - margin && at.z < high.z + margin && at.y > low.y - 0.5f - margin &&
            at.y < high.y + 0.5f + margin)
        {
            return true;
        }
    }
    if (InShed(at, margin))
    {
        return true;
    }
    // The rain fell in the airlocks
    for (const std::vector<Lockout>* set : {&m_airlocks, &m_lockouts})
    {
        for (const Lockout& lock : *set)
        {
            if (at.x > lock.min.x - margin && at.x < lock.max.x + margin && at.z > lock.min.z - margin && at.z < lock.max.z + margin &&
                at.y > lock.min.y - 0.5f - margin && at.y < lock.max.y + margin)
            {
                return true;
            }
        }
    }
    return false;
}

bool SiteMap::Overhead(const glm::vec3& at) const
{
    const glm::vec2 middle = glm::vec2(m_plan.origin.x, m_plan.origin.z) + glm::vec2(m_plan.size * 0.5f);
    const glm::vec2 off = glm::abs(glm::vec2(at.x, at.z) - middle);
    // Out to well past the land
    constexpr float kOut = 80000.0f;
    return m_built && off.x < kOut && off.y < kOut && at.y > m_plan.origin.y - 200.0f && at.y < 60000.0f;
}

void SiteMap::DropCoverTile(Scene& scene, CoverTile& tile)
{
    for (Entity* entity : {&tile.entity, &tile.blooms})
    {
        if (entity->IsValid())
        {
            scene.Destroy(*entity);
            *entity = Entity{};
        }
    }
    for (MeshHandle* mesh : {&tile.mesh, &tile.bloomMesh})
    {
        if (mesh->IsValid() && m_meshLibrary != nullptr)
        {
            m_meshLibrary->Release(*mesh);
        }
        *mesh = MeshHandle{};
    }
}

void SiteMap::UpdateCover(Scene& scene, MeshLibrary& meshes, const glm::vec3& eye, float detail)
{
    if (!m_built || m_coverDensity <= 0.0f || m_tufts.empty())
    {
        return;
    }
    PRED_PROFILE_SCOPE("Update: grass");
    constexpr float kReach = 128.0f;
    const glm::vec2 here{eye.x, eye.z};
    UpdateBlades(scene, meshes, here, detail);
    if (detail == m_coverDetail && glm::distance(here, m_coverSettledAt) < 1.0f)
    {
        return;
    }
    m_coverSettledAt = glm::vec2(1.0e9f);
    const auto find = [this](glm::ivec2 key) -> CoverTile*
    {
        for (CoverTile& tile : m_coverTiles)
        {
            if (tile.key == key)
            {
                return &tile;
            }
        }
        return nullptr;
    };
    // How near the eye is to a square's nearest edge
    const auto nearest = [&here](glm::ivec2 key)
    {
        const glm::vec2 low = glm::vec2(key) * kCoverTile;
        return glm::distance(here, glm::clamp(here, low, low + kCoverTile));
    };
    // Made on another thread
    if (m_coverBuild.valid() && m_coverBuild.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        std::vector<CoverPiece> made = m_coverBuild.get();
        for (CoverPiece& piece : made)
        {
            m_coverReady.push_back(std::move(piece));
        }
    }
    for (int sent = 0; sent < 2 && !m_coverReady.empty(); ++sent)
    {
        CoverPiece piece = std::move(m_coverReady.front());
        m_coverReady.erase(m_coverReady.begin());
        CoverTile* tile = find(piece.key);
        if (tile == nullptr)
        {
            continue; // Gone out of reach while it was made
        }
        if (piece.blooms.vertices.empty())
        {
            if (tile->blooms.IsValid())
            {
                scene.Destroy(std::exchange(tile->blooms, Entity{}));
            }
        }
        else
        {
            tile->bloomMesh = tile->bloomMesh.IsValid() ? meshes.Replace(tile->bloomMesh, piece.blooms)
                                                        : meshes.Upload(piece.blooms, m_tag + "_flowers_" + std::to_string(piece.key.x) + "_" + std::to_string(piece.key.y));
            if (!tile->blooms.IsValid() && tile->bloomMesh.IsValid())
            {
                tile->blooms = scene.CreateMeshEntity("site_flowers", Transform{}, tile->bloomMesh, m_bloomMaterial);
                if (MeshRenderer* renderer = scene.GetMeshRenderer(tile->blooms))
                {
                    renderer->castsShadow = false;
                    renderer->blocksSky = false;
                }
            }
        }
        // None at all on it (bare ground, water, buildings)
        if (piece.mesh.vertices.empty())
        {
            DropCoverTile(scene, *tile);
            continue;
        }
        tile->mesh = tile->mesh.IsValid() ? meshes.Replace(tile->mesh, piece.mesh)
                                          : meshes.Upload(piece.mesh, m_tag + "_grass_cover_" + std::to_string(piece.key.x) + "_" + std::to_string(piece.key.y));
        if (!tile->entity.IsValid() && tile->mesh.IsValid())
        {
            tile->entity = scene.CreateMeshEntity("site_grass_cover", Transform{}, tile->mesh, m_coverMaterial);
            if (MeshRenderer* renderer = scene.GetMeshRenderer(tile->entity))
            {
                renderer->castsShadow = false;
                renderer->blocksSky = false;
            }
        }
    }
    // Squares gone out of reach, given back
    for (size_t t = 0; t < m_coverTiles.size();)
    {
        if (nearest(m_coverTiles[t].key) > kReach + kCoverTile * 0.5f)
        {
            DropCoverTile(scene, m_coverTiles[t]);
            m_coverTiles[t] = m_coverTiles.back();
            m_coverTiles.pop_back();
            continue;
        }
        ++t;
    }
    // The setting changed
    if (detail != m_coverDetail)
    {
        m_coverDetail = detail;
        for (CoverTile& tile : m_coverTiles)
        {
            tile.margin = 0.0f;
        }
    }
    if (m_coverBuild.valid() || !m_coverReady.empty())
    {
        return;
    }
    // Which want making (again)
    struct Job
    {
        glm::ivec2 key;
        float distance;
        float margin;
    };
    std::vector<Job> jobs;
    const glm::ivec2 middle{static_cast<int>(std::floor(here.x / kCoverTile)), static_cast<int>(std::floor(here.y / kCoverTile))};
    const int reach = static_cast<int>(std::ceil(kReach / kCoverTile));
    for (int z = middle.y - reach; z <= middle.y + reach; ++z)
    {
        for (int x = middle.x - reach; x <= middle.x + reach; ++x)
        {
            const glm::ivec2 key{x, z};
            const float distance = nearest(key);
            if (distance > kReach)
            {
                continue;
            }
            const CoverTile* tile = find(key);
            if (tile != nullptr && glm::distance(here, tile->madeAt) < tile->margin * 0.7f)
            {
                continue;
            }
            jobs.push_back({key, distance, std::max(8.0f, distance * 0.25f)});
        }
    }
    if (jobs.empty())
    {
        m_coverSettledAt = here;
        return;
    }
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.distance < b.distance; });
    jobs.resize(std::min<size_t>(jobs.size(), 6));
    for (const Job& job : jobs)
    {
        CoverTile* tile = find(job.key);
        if (tile == nullptr)
        {
            m_coverTiles.push_back(CoverTile{});
            tile = &m_coverTiles.back();
            tile->key = job.key;
        }
        tile->madeAt = here;
        tile->margin = job.margin;
    }
    m_coverBuild = std::async(std::launch::async, [this, jobs, here, detail]
    {
        std::vector<CoverPiece> made;
        for (const Job& job : jobs)
        {
            made.push_back({job.key, CoverTileAround(job.key, here, job.margin, detail), BloomsAround(job.key, here, job.margin, detail)});
        }
        return made;
    });
}

void SiteMap::KeepCoverOff(std::vector<glm::vec3> places)
{
    if (m_coverBuild.valid())
    {
        m_coverBuild.wait();
        m_coverBuild = {};
    }
    m_coverReady.clear();
    if (m_bladeBuild.valid())
    {
        m_bladeBuild.wait();
        m_bladeBuild = {};
    }
    m_bladeReady.clear();
    m_bladeDetail = -1.0f; // Every square of it made anew
    m_coverOff = std::move(places);
    m_coverSettledAt = glm::vec2(1.0e9f);
    for (CoverTile& tile : m_coverTiles)
    {
        tile.madeAt = glm::vec2(-1.0e9f);
    }
}

bool SiteMap::CoverOff(float x, float z, float reach) const
{
    return std::any_of(m_coverOff.begin(), m_coverOff.end(), [&](const glm::vec3& at) { return glm::distance(glm::vec2(at.x, at.z), glm::vec2(x, z)) < reach; });
}

bool SiteMap::GrassAt(float x, float z, glm::vec3& foot) const
{
    Tuft tuft;
    if (!m_built || m_coverDensity <= 0.0f || m_tufts.empty() || !TuftAt(static_cast<int>(std::floor(x * 0.5f)), static_cast<int>(std::floor(z * 0.5f)), 0, 1.0f, tuft))
    {
        return false;
    }
    foot = tuft.foot;
    return true;
}

bool SiteMap::TuftAt(int px, int pz, int i, float spread, Tuft& out) const
{
    constexpr float kPatch = 2.0f;
    const auto hash = [](int x, int z, uint32_t n)
    {
        uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(z) * 0xD8163841u ^ n * 0xCB1AB31Fu;
        h ^= h >> 13;
        h *= 0x5BD1E995u;
        h ^= h >> 15;
        return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    };
    const float x = (static_cast<float>(px) + hash(px, pz, static_cast<uint32_t>(i * 4))) * kPatch;
    const float z = (static_cast<float>(pz) + hash(px, pz, static_cast<uint32_t>(i * 4 + 1))) * kPatch;
    // On an arch over the ravine, thinner than on the land
    if (float top = 0.0f; m_terrain.OnSpan(x, z, top))
    {
        const float grows = hash(px, pz, static_cast<uint32_t>(i * 4 + 900));
        if (grows < 0.35f || m_terrain.Worn(x, z) > 0.15f + 0.45f * grows)
        {
            return false;
        }
        out.size = 0.26f + 0.26f * hash(px, pz, static_cast<uint32_t>(i * 4 + 2));
        out.yaw = hash(px, pz, static_cast<uint32_t>(i * 4 + 3)) * 6.2831853f;
        out.pick = static_cast<size_t>(px * 7 + pz * 13 + i);
        out.foot = {x, top - 0.05f, z};
        return true;
    }
    // On the site, on ground it could grow on (not too steep)
    if (m_terrain.WaterDepth(x, z) > -0.1f || m_terrain.BedAt(x, z) > 0.4f || m_terrain.NearOpening(x, z, 2.0f) || m_terrain.InRock(x, z) ||
        m_terrain.Daylight(x, z) < 0.25f + 0.5f * hash(px, pz, static_cast<uint32_t>(i * 4 + 902)))
    {
        return false;
    }
    const float wild = m_terrain.Wildness(x, z);
    const float cut = 0.15f + 0.45f * hash(px, pz, static_cast<uint32_t>(i * 4 + 900));
    // Nor on a trail worn bare
    if (!m_terrain.OnField(x, z) || wild < cut || m_terrain.Normal(x, z).y < 0.85f || m_terrain.Worn(x, z) > cut + 0.25f)
    {
        return false;
    }
    if (hash(px, pz, static_cast<uint32_t>(i * 4 + 901)) < SiteScatter::Woodland(m_seed, m_look.biome, x, z) * 0.6f)
    {
        return false;
    }
    if (!m_look.blend.empty() && Surfaces::StepName(Surfaces::StepOfSet(m_look.blend, false)) != std::string_view("grass") &&
        Surfaces::BlendAt(x, z, m_terrain.Height(x, z), m_look.blendShare, m_terrain.WaterLevel(), m_terrain.HasWater() ? m_look.blendShore : 0.0f,
                          m_terrain.SecondLean(x, z)))
    {
        return false;
    }
    out.size = (0.3f + 0.35f * hash(px, pz, static_cast<uint32_t>(i * 4 + 2))) * glm::mix(0.4f, 1.0f, glm::smoothstep(cut, cut + 0.3f, wild));
    out.yaw = hash(px, pz, static_cast<uint32_t>(i * 4 + 3)) * 6.2831853f;
    out.pick = static_cast<size_t>(px * 7 + pz * 13 + i);
    out.foot = {x, m_terrain.Height(x, z) - 0.04f, z};
    // None standing into a building's wall
    return !CoverOff(x, z, 0.5f + out.size * 0.5f) && !m_plan.Indoors(out.foot + glm::vec3(0.0f, 0.34f, 0.0f), out.size * 1.15f * spread * 0.5f + 0.1f);
}

MeshData SiteMap::CoverTileAround(glm::ivec2 key, const glm::vec2& eye, float margin, float detail) const
{
    constexpr float kPatch = 2.0f;
    constexpr float kReach = 128.0f;
    MeshData mesh;
    const int across = static_cast<int>(kCoverTile / kPatch);
    const int x0 = key.x * across;
    const int z0 = key.y * across;
    const float density = m_coverDensity * detail;
    const int most = static_cast<int>(std::ceil(density * kPatch * kPatch)) + 1;
    for (int pz = z0; pz < z0 + across; ++pz)
    {
        for (int px = x0; px < x0 + across; ++px)
        {
            const glm::vec2 middle{(static_cast<float>(px) + 0.5f) * kPatch, (static_cast<float>(pz) + 0.5f) * kPatch};
            const float distance = glm::length(middle - eye);
            if (distance > kReach)
            {
                continue;
            }
            // How many of its tufts could be up by the time this is made again
            const float near = std::max(distance - margin, 0.0f);
            const float share = near > 122.0f ? 0.0f : std::clamp(900.0f / std::max(near * near, 1.0f), 0.0f, 1.0f);
            const float all = density * kPatch * kPatch;
            for (int i = 0; i < most; ++i)
            {
                // Which go first
                const float rank = (static_cast<float>(i) + 0.5f) / std::max(all, 1.0f);
                if (rank >= share || static_cast<float>(i) >= all)
                {
                    break;
                }
                const float spread = std::clamp(std::sqrt(std::max(distance, 30.0f) / 30.0f), 1.0f, 2.0f);
                const float rise = std::sqrt(spread);
                Tuft grows;
                if (!TuftAt(px, pz, i, spread, grows))
                {
                    continue;
                }
                const float size = grows.size;
                const MeshData& tuft = m_tufts[grows.pick % m_tufts.size()];
                const glm::quat turn = glm::angleAxis(grows.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                const glm::vec3 foot = grows.foot;
                const auto base = static_cast<uint32_t>(mesh.vertices.size());
                const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
                // Two of its four crossed cards are enough further off, a little wider
                const bool half = near > 34.0f;
                for (size_t v = 0; v < tuft.vertices.size(); ++v)
                {
                    if (half && (v / 4) % 2 != 0)
                    {
                        continue;
                    }
                    MeshVertex vertex = tuft.vertices[v];
                    const float over = std::max(vertex.position.y * size * 0.9f * rise + 0.04f, 0.0f);
                    vertex.position = foot + turn * (vertex.position * glm::vec3(size * 1.15f * spread, size * 0.9f * rise, size * 1.15f * spread));
                    vertex.normal = glm::normalize(glm::mix(turn * vertex.normal, glm::vec3(0.0f, 1.0f, 0.0f), 0.5f));
                    const float shade = static_cast<float>((vertex.color >> 8) & 0xFFu) / 255.0f / std::max(m_coverMaterial.baseColor.g, 0.01f);
                    vertex.color = channel(rank) | (channel(over / 1.5f) << 8) | (channel((shade - 0.6f) / 0.8f) << 16) | (255u << 24);
                    mesh.vertices.push_back(vertex);
                }
                for (const uint32_t index : tuft.indices)
                {
                    const uint32_t card = index / 4;
                    if (!half || card % 2 == 0)
                    {
                        mesh.indices.push_back(base + (half ? card / 2 * 4 + index % 4 : index));
                    }
                }
            }
        }
    }
    return mesh;
}

bool SiteMap::BloomAt(int px, int pz, uint32_t k, float detail, Bloom& out) const
{
    const auto unit = [this](int x, int z, uint32_t n)
    { return static_cast<float>(Mix(Mix(m_seed ^ n, static_cast<uint32_t>(x) * 0x8DA6B343u), static_cast<uint32_t>(z) * 0xD8163841u) & 0xFFFFFFu) / static_cast<float>(0x1000000u); };
    // Drifts of each kind, some metres across
    const auto drift = [&](const glm::vec2& at, uint32_t n)
    {
        const glm::vec2 p = at / 9.0f;
        const glm::vec2 cell = glm::floor(p);
        const glm::vec2 f = glm::smoothstep(glm::vec2(0.0f), glm::vec2(1.0f), p - cell);
        const int x = static_cast<int>(cell.x);
        const int z = static_cast<int>(cell.y);
        return glm::mix(glm::mix(unit(x, z, n), unit(x + 1, z, n), f.x), glm::mix(unit(x, z + 1, n), unit(x + 1, z + 1, n), f.x), f.y);
    };
    const glm::vec2 at{static_cast<float>(px) + unit(px, pz, 0x11u + k), static_cast<float>(pz) + unit(px, pz, 0x21u + k)};
    const float here = glm::smoothstep(0.6f, 0.85f, drift(at, 0x31u + k)) * 0.42f + 0.01f;
    if (unit(px, pz, 0x41u + k) > here * detail)
    {
        return false;
    }
    const float y = m_terrain.Height(at.x, at.y);
    if (!m_terrain.OnField(at.x, at.y) || m_terrain.WaterDepth(at.x, at.y) > -0.15f || m_terrain.BedAt(at.x, at.y) > 0.3f || m_terrain.NearOpening(at.x, at.y, 2.0f) ||
        m_terrain.Wildness(at.x, at.y) < 0.45f || m_terrain.Worn(at.x, at.y) > 0.3f || m_terrain.Normal(at.x, at.y).y < 0.88f ||
        m_terrain.InRock(at.x, at.y) || m_terrain.Daylight(at.x, at.y) < 0.6f || CoverOff(at.x, at.y, 0.7f) || m_plan.Indoors(glm::vec3(at.x, y + 0.3f, at.y), 0.4f))
    {
        return false;
    }
    // Two kinds to a world
    const int first = static_cast<int>(Mix(m_seed, 0xF10AE5u) % 4u);
    out.kind = k == 0 ? first : (first + 1 + static_cast<int>(Mix(m_seed, 0xF10AE6u) % 3u)) % 4;
    out.foot = {at.x, y - 0.03f, at.y};
    out.size = 0.34f + 0.2f * unit(px, pz, 0x51u + k);
    out.turn = unit(px, pz, 0x61u + k) * glm::two_pi<float>();
    out.shade = 0.78f + 0.22f * unit(px, pz, 0x71u + k);
    out.pick = static_cast<uint32_t>(px * 5 + pz * 11);
    return true;
}

MeshData SiteMap::BloomsAround(glm::ivec2 key, const glm::vec2& eye, float margin, float detail) const
{
    constexpr float kReach = 46.0f;
    MeshData mesh;
    const glm::vec2 low = glm::vec2(key) * kCoverTile;
    if (glm::distance(eye, glm::clamp(eye, low, low + kCoverTile)) - margin > kReach)
    {
        return mesh;
    }
    const int across = static_cast<int>(kCoverTile);
    for (int pz = key.y * across; pz < (key.y + 1) * across; ++pz)
    {
        for (int px = key.x * across; px < (key.x + 1) * across; ++px)
        {
            for (uint32_t k = 0; k < 2; ++k)
            {
                Bloom bloom;
                if (glm::distance(glm::vec2(px, pz), eye) - margin > kReach + 1.5f || !BloomAt(px, pz, k, detail, bloom))
                {
                    continue;
                }
                const auto shade = static_cast<uint32_t>(bloom.shade * 255.0f);
                const uint32_t colour = shade | (shade << 8) | (shade << 16) | 0xFF000000u;
                const glm::vec2 corner{static_cast<float>(bloom.kind % 2) * 0.5f, static_cast<float>(bloom.kind / 2) * 0.5f};
                for (int card = 0; card < 2; ++card)
                {
                    const float a = bloom.turn + static_cast<float>(card) * glm::half_pi<float>();
                    const glm::vec3 side = glm::vec3(std::cos(a), 0.0f, std::sin(a)) * (bloom.size * 0.5f);
                    const glm::vec3 up{0.0f, bloom.size, 0.0f};
                    const auto base = static_cast<uint32_t>(mesh.vertices.size());
                    const glm::vec3 normal = glm::normalize(glm::vec3(-std::sin(a) * 0.35f, 1.0f, std::cos(a) * 0.35f));
                    constexpr float kIn = 0.004f;
                    mesh.vertices.push_back(MeshVertex{bloom.foot - side, normal, corner + glm::vec2(kIn, 0.5f - kIn), colour});
                    mesh.vertices.push_back(MeshVertex{bloom.foot + side, normal, corner + glm::vec2(0.5f - kIn, 0.5f - kIn), colour});
                    mesh.vertices.push_back(MeshVertex{bloom.foot + side + up, normal, corner + glm::vec2(0.5f - kIn, kIn), colour});
                    mesh.vertices.push_back(MeshVertex{bloom.foot - side + up, normal, corner + glm::vec2(kIn, kIn), colour});
                    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                }
            }
        }
    }
    return mesh;
}

SiteMap::BladePiece SiteMap::BladesIn(glm::ivec2 key, float detail) const
{
    BladePiece piece;
    piece.key = key;
    const auto lay = [](MeshData& into, const MeshData& shape, const glm::vec3& foot, float turn, const glm::vec3& size, auto&& colour)
    {
        const auto base = static_cast<uint32_t>(into.vertices.size());
        const float c = std::cos(turn);
        const float s = std::sin(turn);
        const auto turned = [&](const glm::vec3& v) { return glm::vec3(v.x * c + v.z * s, v.y, v.z * c - v.x * s); };
        for (const MeshVertex& from : shape.vertices)
        {
            MeshVertex vertex = from;
            vertex.position = foot + turned(from.position) * size;
            vertex.normal = turned(from.normal);
            vertex.color = colour(from.color);
            into.vertices.push_back(vertex);
        }
        for (const uint32_t index : shape.indices)
        {
            into.indices.push_back(base + index);
        }
    };
    constexpr float kPatch = 2.0f;
    const int across = static_cast<int>(kBladeTile / kPatch);
    const int most = static_cast<int>(std::ceil(m_coverDensity * detail * kPatch * kPatch));
    for (int pz = key.y * across; pz < (key.y + 1) * across; ++pz)
    {
        for (int px = key.x * across; px < (key.x + 1) * across; ++px)
        {
            for (int i = 0; i < most; ++i)
            {
                Tuft tuft;
                if (TuftAt(px, pz, i, 1.0f, tuft))
                {
                    lay(piece.mesh, m_bladeTufts[tuft.pick % m_bladeTufts.size()], tuft.foot - glm::vec3(0.0f, 0.03f, 0.0f), tuft.yaw,
                        glm::vec3(tuft.size * 1.3f, tuft.size * 0.9f, tuft.size * 1.3f), [](uint32_t colour) { return colour; });
                }
            }
        }
    }
    const int metres = static_cast<int>(kBladeTile);
    for (int pz = key.y * metres; pz < (key.y + 1) * metres; ++pz)
    {
        for (int px = key.x * metres; px < (key.x + 1) * metres; ++px)
        {
            for (uint32_t k = 0; k < 2; ++k)
            {
                Bloom bloom;
                if (BloomAt(px, pz, k, detail, bloom))
                {
                    const size_t shape = static_cast<size_t>(bloom.pick % 4u) * Meadow::kFlowerKinds + static_cast<size_t>(bloom.kind);
                    lay(piece.blooms, m_flowerShapes[shape], bloom.foot - glm::vec3(0.0f, 0.02f, 0.0f), bloom.turn, glm::vec3(bloom.size), [&](uint32_t colour)
                    {
                        const auto channel = [&](int shift) { return static_cast<uint32_t>(static_cast<float>((colour >> shift) & 0xFFu) * bloom.shade) << shift; };
                        return channel(0) | channel(8) | channel(16) | 0xFF000000u;
                    });
                }
            }
        }
    }
    return piece;
}

void SiteMap::DropBlades(Scene& scene, BladeTile& tile)
{
    for (Entity* entity : {&tile.entity, &tile.blooms})
    {
        if (entity->IsValid())
        {
            scene.Destroy(*entity);
            *entity = Entity{};
        }
    }
    for (MeshHandle* mesh : {&tile.mesh, &tile.bloomMesh})
    {
        if (mesh->IsValid() && m_meshLibrary != nullptr)
        {
            m_meshLibrary->Release(*mesh);
        }
        *mesh = MeshHandle{};
    }
}

void SiteMap::ClearBlades(Scene& scene)
{
    if (m_bladeBuild.valid())
    {
        m_bladeBuild.wait();
        m_bladeBuild = {};
    }
    m_bladeReady.clear();
    for (BladeTile& tile : m_bladeTiles)
    {
        DropBlades(scene, tile);
    }
    m_bladeTiles.clear();
}

void SiteMap::UpdateBlades(Scene& scene, MeshLibrary& meshes, const glm::vec2& here, float detail)
{
    constexpr float kReach = 15.0f; // as far as vs_mesh.sc draws them
    if (detail != m_bladeDetail)
    {
        ClearBlades(scene);
        m_bladeDetail = detail;
    }
    if (detail <= 0.0f)
    {
        return;
    }
    const auto nearest = [&here](glm::ivec2 key)
    {
        const glm::vec2 low = glm::vec2(key) * kBladeTile;
        return glm::distance(here, glm::clamp(here, low, low + kBladeTile));
    };
    if (m_bladeBuild.valid() && m_bladeBuild.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        m_bladeReady = m_bladeBuild.get();
    }
    if (!m_bladeReady.empty())
    {
        const BladePiece piece = std::move(m_bladeReady.back());
        m_bladeReady.pop_back();
        const auto found = std::find_if(m_bladeTiles.begin(), m_bladeTiles.end(), [&](const BladeTile& tile) { return tile.key == piece.key; });
        if (found != m_bladeTiles.end())
        {
            const std::string name = std::to_string(piece.key.x) + "_" + std::to_string(piece.key.y);
            const auto show = [&](const MeshData& data, const char* what, const Material& material, MeshHandle& mesh, Entity& entity)
            {
                if (data.vertices.empty())
                {
                    return;
                }
                mesh = meshes.Upload(data, m_tag + what + name);
                entity = scene.CreateMeshEntity(what, Transform{}, mesh, material);
                if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
                {
                    renderer->castsShadow = false;
                    renderer->blocksSky = false;
                }
            };
            show(piece.mesh, "site_blades_", m_bladeMaterial, found->mesh, found->entity);
            show(piece.blooms, "site_blooms_", m_flowerMaterial, found->bloomMesh, found->blooms);
        }
    }
    for (size_t t = 0; t < m_bladeTiles.size();)
    {
        if (nearest(m_bladeTiles[t].key) > kReach + kBladeTile * 0.75f)
        {
            DropBlades(scene, m_bladeTiles[t]);
            m_bladeTiles[t] = m_bladeTiles.back();
            m_bladeTiles.pop_back();
            continue;
        }
        ++t;
    }
    if (m_bladeBuild.valid() || !m_bladeReady.empty())
    {
        return;
    }
    // A little ahead of where they are drawn
    std::vector<std::pair<float, glm::ivec2>> wanted;
    const glm::ivec2 middle{static_cast<int>(std::floor(here.x / kBladeTile)), static_cast<int>(std::floor(here.y / kBladeTile))};
    for (int z = middle.y - 3; z <= middle.y + 3; ++z)
    {
        for (int x = middle.x - 3; x <= middle.x + 3; ++x)
        {
            const glm::ivec2 key{x, z};
            const float away = nearest(key);
            if (away < kReach + 3.0f && std::none_of(m_bladeTiles.begin(), m_bladeTiles.end(), [&](const BladeTile& tile) { return tile.key == key; }))
            {
                wanted.emplace_back(away, key);
            }
        }
    }
    if (wanted.empty())
    {
        return;
    }
    std::sort(wanted.begin(), wanted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    wanted.erase(wanted.begin(), wanted.end() - static_cast<std::ptrdiff_t>(std::min<size_t>(wanted.size(), 6)));
    for (const auto& [away, key] : wanted)
    {
        BladeTile tile;
        tile.key = key;
        m_bladeTiles.push_back(tile);
    }
    m_bladeBuild = std::async(std::launch::async, [this, wanted, detail]
    {
        std::vector<BladePiece> made;
        for (const auto& [away, key] : wanted)
        {
            made.push_back(BladesIn(key, detail));
        }
        return made;
    });
}

float SiteMap::WindAngle(uint32_t seed)
{
    return static_cast<float>((seed * 2654435761u) >> 20) / 4096.0f * 6.2831853f;
}

std::vector<float> SiteMap::FloodTops(uint32_t seed, bool cold) const
{
    std::vector<float> tops(m_plan.buildings.size(), -1.0e9f);
    const bool watery = m_look.liquid == Look::Liquid::Water && !cold && !m_look.airless && m_look.water != SiteTerrain::Water::None;
    const bool seabed = m_look.water == SiteTerrain::Water::Seabed;
    bool forcedYet = false;
    std::vector<bool> breached(m_plan.buildings.size(), false); // Full of the sea to its roof
    for (size_t b = 0; b < m_plan.buildings.size(); ++b)
    {
        const FacilityLayout& building = m_plan.buildings[b];
        const bool pooled = seabed && building.HasMoonPool();
        // On the sea's floor, a building wrecked
        if (seabed && building.ruin.Has() && !m_look.flood)
        {
            tops[b] = building.origin.y + static_cast<float>(building.floors) * FacilityLayout::kStorey - 0.1f;
            breached[b] = true;
            continue;
        }
        if (building.ground <= 0 && !pooled)
        {
            continue;
        }
        const bool forced = m_look.flood && !forcedYet;
        forcedYet = forcedYet || forced;
        const bool neglected = building.condition != FacilityLayout::Condition::Kept && building.condition != FacilityLayout::Condition::Hurried;
        const uint32_t chance = pooled ? (neglected ? 50u : 15u) : 12u; // A basement
        if (!forced && !((neglected || pooled) && watery && Mix(seed, 0xF100Du + static_cast<uint32_t>(b)) % 100u < chance))
        {
            continue;
        }
        const uint32_t pick = Mix(seed, 0xF100Eu + static_cast<uint32_t>(b));
        constexpr float kDepths[] = {0.18f, 0.32f, 0.55f, 1.0f, 1.4f, FacilityLayout::kClearHeight - 0.08f};
        const int storey = pooled ? 0 : static_cast<int>(pick % static_cast<uint32_t>(building.ground));
        tops[b] = forced && m_look.floodLevel >= 0.0f ? building.origin.y + m_look.floodLevel
                                                      : building.origin.y + static_cast<float>(storey) * FacilityLayout::kStorey + kDepths[(pick / 7u) % 6u];
    }
    // Through the passages joining buildings under the ground
    const auto cap = [&](size_t b)
    {
        const FacilityLayout& building = m_plan.buildings[b];
        return seabed && building.HasMoonPool() ? building.origin.y + FacilityLayout::kClearHeight - 0.08f : building.GroundLevel() - 0.02f;
    };
    for (size_t b = 0; b < tops.size(); ++b)
    {
        tops[b] = breached[b] ? tops[b] : std::min(tops[b], cap(b));
    }
    for (int round = 0; round < 4; ++round)
    {
        for (const SitePlan::Tunnel& tunnel : m_plan.tunnels)
        {
            const size_t a = static_cast<size_t>(tunnel.from);
            const size_t c = static_cast<size_t>(tunnel.to);
            if (a >= tops.size() || c >= tops.size())
            {
                continue;
            }
            const float high = std::max(tops[a], tops[c]);
            if (high <= tunnel.floor + 0.02f)
            {
                continue;
            }
            tops[a] = std::max(tops[a], std::min(high, cap(a)));
            tops[c] = std::max(tops[c], std::min(high, cap(c)));
        }
    }
    // Never in one plane with a step's top
    const float rise = FacilityLayout::kStorey / static_cast<float>(FacilityMap::kSteps);
    for (size_t b = 0; b < tops.size(); ++b)
    {
        if (tops[b] < -1.0e8f)
        {
            continue;
        }
        const float over = tops[b] - m_plan.buildings[b].origin.y;
        const float plane = tops[b] - (over - std::round(over / rise) * rise);
        if (std::abs(tops[b] - plane) < 0.02f)
        {
            // Under it instead where over it would be up on the ground floor
            tops[b] = plane + 0.04f <= cap(b) ? plane + 0.04f : plane - 0.04f;
        }
    }
    return tops;
}

bool SiteMap::UnderBuilding(float x, float z) const
{
    if (!m_built || !m_terrain.Submerged())
    {
        return false;
    }
    for (const FacilityLayout& building : m_plan.buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 0.0f, min, max);
        if (x > min.x && x < max.x && z > min.y && z < max.y)
        {
            return true;
        }
    }
    return false;
}

bool SiteMap::InRuin(const glm::vec3& at) const
{
    if (!m_built)
    {
        return false;
    }
    if (m_plan.ShipDown() || m_plan.StationDown())
    {
        return m_plan.Indoors(at, 0.5f);
    }
    for (const FacilityLayout& building : m_plan.buildings)
    {
        if (!building.ruin.Has())
        {
            continue;
        }
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 0.0f, min, max);
        if (at.x > min.x && at.x < max.x && at.z > min.y && at.z < max.y && at.y > building.origin.y - FacilityLayout::kSlab - 0.5f &&
            at.y < building.origin.y + static_cast<float>(building.floors) * FacilityLayout::kStorey + 1.0f)
        {
            return true;
        }
    }
    return false;
}

bool SiteMap::Sealed(const glm::vec3& at) const
{
    if (!m_built || !m_terrain.Submerged())
    {
        return false;
    }
    for (const FacilityLayout& building : m_plan.buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 0.0f, min, max);
        // From the underside of its lowest floor to over its roof
        if (at.x <= min.x || at.x >= max.x || at.z <= min.y || at.z >= max.y || at.y < building.origin.y - FacilityLayout::kSlab - 0.02f)
        {
            continue;
        }
        const glm::ivec2 cell{static_cast<int>(std::floor((at.x - building.origin.x) / FacilityLayout::kCell)),
                              static_cast<int>(std::floor((at.z - building.origin.z) / FacilityLayout::kCell))};
        const int high = building.Height(cell.x, cell.y);
        if (high > 0 && at.y < building.origin.y + static_cast<float>(high) * FacilityLayout::kStorey + 0.3f)
        {
            return true;
        }
    }
    // Or in a dry tube between two of them
    return std::any_of(m_tubeInsides.begin(), m_tubeInsides.end(), [&](const auto& box) { return glm::all(glm::greaterThan(at, box.first)) && glm::all(glm::lessThan(at, box.second)); });
}

float SiteMap::WaterAt(const glm::vec3& at, float& surface, bool* standing) const
{
    if (standing != nullptr)
    {
        *standing = false;
    }
    if (!m_built)
    {
        return -1.0f;
    }
    if (m_terrain.Submerged())
    {
        // In a lockout, as full of the sea as it is now (Lockout::level)
        for (const Lockout& lockout : m_lockouts)
        {
            // Through its inner doorway too, to the wall's inside face
            const glm::vec2 across = glm::abs(lockout.inward) * 0.45f;
            const glm::vec2 lo = glm::vec2(lockout.min.x, lockout.min.z) - across;
            const glm::vec2 hi = glm::vec2(lockout.max.x, lockout.max.z) + across;
            if (at.x > lo.x && at.x < hi.x && at.z > lo.y && at.z < hi.y && at.y > lockout.min.y - 0.3f && at.y < lockout.max.y + 0.2f)
            {
                const float top = lockout.min.y + lockout.level * (lockout.max.y - lockout.min.y);
                if (lockout.level < 0.01f)
                {
                    return -1.0f;
                }
                surface = top;
                if (standing != nullptr)
                {
                    *standing = true;
                }
                return top - lockout.min.y;
            }
        }
        for (const Pool& pool : m_pools)
        {
            if (at.x > pool.min.x && at.x < pool.max.x && at.z > pool.min.y && at.z < pool.max.y && at.y < pool.surface + 2.5f)
            {
                surface = pool.surface;
                if (standing != nullptr)
                {
                    *standing = true;
                }
                return pool.surface - m_terrain.Height(at.x, at.z);
            }
        }
        if (Sealed(at))
        {
            // Dry, but where the sea has come up into it over its lowest floor
            const float flood = Flood(at.x, at.z, surface);
            if (flood > 0.0f && standing != nullptr)
            {
                *standing = true;
            }
            return flood > 0.0f ? flood : -1.0f;
        }
        // Anywhere else, the sea
        surface = m_terrain.WaterSurface(at.x, at.z);
        return m_terrain.WaterDepth(at.x, at.z);
    }
    const float flood = Flood(at.x, at.z, surface, &at.y);
    if (flood > 0.0f)
    {
        if (standing != nullptr)
        {
            *standing = true;
        }
        return flood;
    }
    if (!m_terrain.HasWater() && !m_terrain.HasStreams())
    {
        return -1.0f;
    }
    surface = m_terrain.WaterSurface(at.x, at.z);
    const float depth = m_terrain.WaterDepth(at.x, at.z);
    // Frozen over it is ground, but in a hole through it and under it
    if (m_look.liquid == Look::Liquid::Ice && depth > 0.0f)
    {
        const bool under = at.y < surface - ThinIce::kThick * 0.5f && at.y > surface - depth - 0.6f;
        const glm::vec2 p{at.x, at.z};
        if (!under && std::none_of(m_ice.begin(), m_ice.end(), [&](const IcePlace& place) { return place.ice.Open() && place.ice.Inside(p, -0.1f); }))
        {
            return -1.0f;
        }
    }
    return depth;
}

int SiteMap::ShootIce(const glm::vec2& at, float reach)
{
    // As many as can be told of (WorldEventKind::IceCracked)
    constexpr size_t kMost = 60;
    if (!m_iceBody.IsValid() || m_ice.size() >= kMost)
    {
        return -1;
    }
    IcePlace place;
    place.ice = ThinIce::Shot(at, reach);
    place.shot = true;
    m_ice.push_back(std::move(place));
    return static_cast<int>(m_ice.size()) - 1;
}

bool SiteMap::IsIce(BodyHandle body) const
{
    return body.IsValid() && (body == m_iceBody || std::any_of(m_ice.begin(), m_ice.end(), [&](const IcePlace& place) { return place.body == body; }));
}

struct SiteMap::IceCut
{
    int index = 0;
    bool settled = false;
    bool walked = false;
    PhysicsWorld::PreparedMesh stands;
    MeshData left;
    MeshData holes;
    MeshData rim;
    std::vector<ThinIce::Slab> slabs;
};

void SiteMap::OpenIce(Scene& scene, PhysicsWorld& physics, int index, bool settled, bool aside)
{
    FinishIce(scene);
    if (index < 0 || index >= static_cast<int>(m_ice.size()))
    {
        return;
    }
    IcePlace& place = m_ice[static_cast<size_t>(index)];
    if (place.shot ? !place.slabs.empty() : !place.body.IsValid())
    {
        return;
    }
    place.ice.strain = 1.0f;
    place.shown = 1.0f;
    place.since = settled ? 60.0f : 0.0f;
    if (!place.shot)
    {
        std::erase(m_bodies, place.body);
        physics.DestroyBody(place.body);
        place.body = BodyHandle{};
    }
    // Out of the sound ice itself where it was shot, and the sheet drawn with its holes
    std::vector<ThinIce> gone;
    std::vector<ThinIce> open;
    for (const IcePlace& each : m_ice)
    {
        if (each.ice.Open())
        {
            open.push_back(each.ice);
            if (each.shot)
            {
                gone.push_back(each.ice);
            }
        }
    }
    const auto work = [this, index, settled, walked = place.shot, own = place.ice, level = m_terrain.WaterLevel(), gone = std::move(gone), open = std::move(open)]
    {
        auto made = std::make_shared<IceCut>();
        made->index = index;
        made->settled = settled;
        made->walked = walked;
        std::vector<MeshData> pieces;
        if (walked)
        {
            MeshData stands;
            std::vector<MeshData> out;
            ThinIce::Cut(m_iceWalked, gone, stands, out);
            made->stands = PhysicsWorld::PrepareMesh(stands);
        }
        ThinIce::Cut(m_iceSheet, open, made->left, pieces);
        for (const ThinIce& each : open)
        {
            each.Fringe(made->left);
        }
        for (const MeshData& piece : pieces)
        {
            const auto first = static_cast<uint32_t>(made->holes.vertices.size());
            made->holes.vertices.insert(made->holes.vertices.end(), piece.vertices.begin(), piece.vertices.end());
            for (size_t v = first; v < made->holes.vertices.size(); ++v)
            {
                made->holes.vertices[v].position.y -= ThinIce::kFreeboard;
            }
            for (const uint32_t i : piece.indices)
            {
                made->holes.indices.push_back(first + i);
            }
        }
        made->rim = own.Rim(level);
        made->slabs = own.Slabs(level);
        return made;
    };
    m_iceCutFor = &physics;
    m_iceCut = std::async(aside ? std::launch::async : std::launch::deferred, work);
    if (!aside)
    {
        FinishIce(scene);
    }
}

void SiteMap::FinishIce(Scene& scene)
{
    if (!m_iceCut.valid())
    {
        return;
    }
    const std::shared_ptr<IceCut> cut = m_iceCut.get();
    PhysicsWorld& physics = *m_iceCutFor;
    const int index = cut->index;
    IcePlace& place = m_ice[static_cast<size_t>(index)];
    if (cut->walked)
    {
        const BodyHandle whole = m_iceBody;
        m_iceBody = physics.CreateMeshBody(cut->stands, Transform{});
        physics.SetTag(m_iceBody, Surfaces::StepOfSet("ice_cliff", false));
        std::replace(m_bodies.begin(), m_bodies.end(), whole, m_iceBody);
        physics.DestroyBody(whole);
    }
    const auto swap = [this](MeshHandle& mesh, const MeshData& data)
    {
        const MeshHandle made = m_meshLibrary->Replace(mesh, data);
        std::replace(m_meshHandles.begin(), m_meshHandles.end(), mesh, made);
        mesh = made;
    };
    swap(m_waterMesh, cut->left);
    if (m_iceHoles.IsValid())
    {
        swap(m_iceHoles, cut->holes);
    }
    else
    {
        m_iceHoles = m_meshLibrary->Upload(cut->holes, m_tag + "_ice_holes");
        m_meshHandles.push_back(m_iceHoles);
    }
    Material broken = Material::Diffuse(glm::vec3(1.0f), 0.3f);
    broken.weathering = 0.0f; // No snow lying on it
    // What floats is seen into
    Material clear = Material::Diffuse(glm::vec3(1.0f), 0.08f);
    clear.glass = 0.5f;
    clear.glassDepth = true; // the water behind it, not over it
    clear.weathering = 0.0f;
    int pieceCount = 0;
    const auto stand = [&](const MeshData& data, const Transform& at, const Material& made)
    {
        const MeshHandle mesh = m_meshLibrary->Upload(data, m_tag + "_broken_ice_" + std::to_string(index) + "_" + std::to_string(++pieceCount));
        m_meshHandles.push_back(mesh);
        const Entity entity = scene.CreateMeshEntity("site_broken_ice", at, mesh, made);
        m_entities.push_back(entity);
        return entity;
    };
    stand(cut->rim, Transform{}, broken);
    for (ThinIce::Slab& slab : cut->slabs)
    {
        if (cut->settled && slab.sinks)
        {
            continue;
        }
        Transform at;
        at.position = slab.at;
        place.slabs.push_back(stand(slab.mesh, at, clear));
        slab.mesh = MeshData{};
        place.afloat.push_back(std::move(slab));
    }
    place.adrift.assign(place.slabs.size(), IcePlace::Adrift{});
    // Their tops, drawn as the sheet they broke out of is
    MeshData tops;
    for (const ThinIce::Slab& slab : place.afloat)
    {
        const auto first = static_cast<uint32_t>(tops.vertices.size());
        for (const glm::vec3& corner : slab.face)
        {
            MeshVertex vertex;
            vertex.position = slab.at + corner;
            tops.vertices.push_back(vertex);
        }
        for (uint32_t k = 1; k < static_cast<uint32_t>(slab.face.size()); ++k)
        {
            const uint32_t n = k + 1 < static_cast<uint32_t>(slab.face.size()) ? k + 1 : 1;
            tops.indices.insert(tops.indices.end(), {first, first + k, first + n});
        }
    }
    if (!tops.indices.empty())
    {
        place.topMesh = m_meshLibrary->CreateDynamic(tops, m_tag + "_ice_tops_" + std::to_string(index));
        m_meshHandles.push_back(place.topMesh);
    }
    UpdateIce(scene, 0.0f, {});
}

void SiteMap::ShoveIce(const glm::vec3& at, const glm::vec2& way, float hard)
{
    for (IcePlace& place : m_ice)
    {
        if (!place.ice.Open() || glm::distance(place.ice.at, glm::vec2(at.x, at.z)) > place.ice.reach + 0.5f || std::abs(at.y - m_terrain.WaterLevel()) > 0.6f)
        {
            continue;
        }
        for (size_t k = 0; k < place.adrift.size(); ++k)
        {
            const ThinIce::Slab& slab = place.afloat[k];
            IcePlace::Adrift& one = place.adrift[k];
            const glm::vec2 from = glm::vec2(at.x, at.z) - glm::vec2(slab.at.x, slab.at.z) - one.off;
            const float off = glm::length(from);
            if (slab.sinks || off > slab.across + 0.25f)
            {
                continue;
            }
            // The small ones thrown further; hit off its middle it tips and turns
            const float light = hard / (0.35f + 2.2f * slab.across * slab.across);
            const glm::vec2 aside = off > 0.02f ? -from / off : way;
            one.vel += (glm::length(way) > 0.01f ? glm::normalize(way) * 0.7f + aside * 0.3f : aside) * std::min(light * 0.6f, 1.6f);
            one.spin += (from.x * way.y - from.y * way.x) * std::min(light, 3.0f);
            one.tip += glm::vec2(from.y, -from.x) * std::min(light * 0.9f, 0.7f) / std::max(slab.across, 0.15f);
            one.loose = true;
        }
    }
}

void SiteMap::DriftIce(IcePlace& place, float dt, const std::vector<glm::vec3>& feet)
{
    const float water = m_terrain.WaterLevel() - ThinIce::kFreeboard;
    const auto at = [&](size_t k) { return glm::vec2(place.afloat[k].at.x, place.afloat[k].at.z) + place.adrift[k].off; };
    // Pushed aside by whoever is in the water with it
    for (const glm::vec3& foot : feet)
    {
        if (foot.y > water + 0.15f || foot.y < water - 1.9f || glm::distance(glm::vec2(foot.x, foot.z), place.ice.at) > place.ice.reach + 1.0f)
        {
            continue;
        }
        for (size_t k = 0; k < place.adrift.size(); ++k)
        {
            const ThinIce::Slab& slab = place.afloat[k];
            IcePlace::Adrift& one = place.adrift[k];
            const glm::vec2 from = at(k) - glm::vec2(foot.x, foot.z);
            const float off = glm::length(from);
            const float over = slab.across * 0.75f + 0.34f - off;
            if (slab.sinks || over <= 0.0f)
            {
                continue;
            }
            const glm::vec2 way = off > 0.01f ? from / off : glm::vec2(1.0f, 0.0f);
            const float heavy = 1.0f / (0.5f + 1.5f * slab.across * slab.across);
            one.vel += way * std::min(over * 14.0f * heavy, 9.0f) * dt;
            one.off += way * over * std::min(dt * 5.0f, 1.0f);
            one.tip += glm::vec2(way.y, -way.x) * (over * dt * 1.6f * heavy);
            one.spin += (way.x * 0.3f + way.y * 0.2f) * dt;
            one.loose = true;
        }
    }
    for (size_t k = 0; k < place.adrift.size(); ++k)
    {
        IcePlace::Adrift& one = place.adrift[k];
        const float across = place.afloat[k].across;
        if (!one.loose || place.afloat[k].sinks)
        {
            continue;
        }
        // Against the others, which it sets going
        for (size_t n = 0; n < place.adrift.size(); ++n)
        {
            if (n == k || place.afloat[n].sinks)
            {
                continue;
            }
            const glm::vec2 from = at(n) - at(k);
            const float off = glm::length(from);
            const float over = (across + place.afloat[n].across) * 0.7f - off;
            if (over > 0.0f && off > 0.01f && glm::length(one.vel) > 0.03f)
            {
                const float share = across * across / (across * across + place.afloat[n].across * place.afloat[n].across + 1.0e-4f);
                const glm::vec2 push = from / off * (over * std::min(dt * 3.0f, 1.0f));
                place.adrift[n].off += push * share;
                place.adrift[n].vel += push * share * 1.5f;
                place.adrift[n].loose = true;
                one.vel -= push * (1.0f - share) * 1.5f;
            }
        }
        one.off += one.vel * dt;
        one.turn += one.spin * dt;
        one.vel *= std::exp(-dt * 1.1f);
        one.spin *= std::exp(-dt * 0.9f);
        // Rocking back level
        one.tipping += (-one.tip * 16.0f - one.tipping * 2.2f) * dt;
        one.tip = glm::clamp(one.tip + one.tipping * dt, glm::vec2(-0.6f), glm::vec2(0.6f));
        // Kept in its hole
        const glm::vec2 out = at(k) - place.ice.at;
        const float far = glm::length(out);
        const float most = std::max(place.ice.reach * 0.92f - across * 0.8f, glm::distance(glm::vec2(place.afloat[k].at.x, place.afloat[k].at.z), place.ice.at));
        if (far > most && far > 0.01f)
        {
            one.off -= out / far * (far - most);
            one.vel -= out / far * std::max(glm::dot(one.vel, out / far), 0.0f) * 1.3f;
        }
    }
}

void SiteMap::UpdateIce(Scene& scene, float dt, const std::vector<glm::vec3>& feet)
{
    if (m_iceCut.valid() && m_iceCut.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        FinishIce(scene);
    }
    for (IcePlace& place : m_ice)
    {
        // Fast, but seen to run
        place.drawn = place.ice.Open() || place.shown < place.drawn ? place.shown : std::min(place.drawn + dt * 0.9f, place.shown);
        if (place.drawn != place.cracked)
        {
            place.cracked = place.drawn;
            const bool first = !place.crackMesh.IsValid();
            if (first)
            {
                place.shatter = place.ice.Broken();
            }
            const MeshData cracks = place.ice.Cracks(place.shatter, place.drawn, m_terrain.WaterLevel());
            if (first)
            {
                place.crackMesh = m_meshLibrary->CreateDynamic(cracks, m_tag + "_ice_cracks_" + std::to_string(&place - m_ice.data()));
                m_meshHandles.push_back(place.crackMesh);
                Material white = Material::Diffuse({0.8f, 0.87f, 0.92f}, 0.5f);
                white.weathering = 0.0f;
                const Entity entity = scene.CreateMeshEntity("site_ice_cracks", Transform{}, place.crackMesh, white);
                m_entities.push_back(entity);
                if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
                {
                    renderer->castsShadow = false;
                }
            }
            else
            {
                m_meshLibrary->UpdateDynamic(place.crackMesh, cracks.vertices, cracks.ComputeBounds());
            }
        }
        if (place.slabs.empty())
        {
            continue;
        }
        place.since += dt;
        DriftIce(place, std::min(dt, 0.05f), feet);
        std::vector<MeshVertex> tops;
        for (size_t k = 0; k < place.slabs.size(); ++k)
        {
            Transform* at = scene.GetTransform(place.slabs[k]);
            if (at == nullptr)
            {
                continue;
            }
            const ThinIce::Slab& slab = place.afloat[k];
            const float own = static_cast<float>(k) * 1.7f;
            // Where it was in the sheet until it comes loose
            const float t = std::max(place.since - slab.lets, 0.0f);
            const float lies = slab.whole * (1.0f - glm::smoothstep(0.0f, 0.3f, t));
            // Dropped, thrown about and settling, then only the water's own slow lift
            const float loose = std::exp(-t * 0.7f);
            const float swing = std::sin(t * 3.1f + own) * loose * 0.5f + std::sin(t * 0.9f + own) * 0.012f;
            const float bob = -0.35f * loose * std::abs(std::cos(t * 2.6f + own * 0.3f)) * std::min(t * 5.0f, 1.0f) + 0.012f * std::sin(t * 1.1f + own);
            const float over = slab.sinks ? 1.0f + t * 0.8f : 1.0f;
            const float settledLean = glm::smoothstep(0.0f, 0.5f, t);
            const IcePlace::Adrift& adrift = place.adrift[k];
            at->position = slab.at + glm::vec3(adrift.off.x, lies + bob - (slab.sinks ? 0.32f * t * std::min(t, 3.0f) : 0.0f), adrift.off.y);
            at->rotation = glm::angleAxis((slab.lean.x * over + swing) * settledLean + adrift.tip.x, glm::vec3(1.0f, 0.0f, 0.0f)) *
                           glm::angleAxis((slab.lean.y * over - swing * 0.7f) * settledLean + adrift.tip.y, glm::vec3(0.0f, 0.0f, 1.0f)) *
                           glm::angleAxis(adrift.turn, glm::vec3(0.0f, 1.0f, 0.0f));
            for (const glm::vec3& corner : slab.face)
            {
                MeshVertex vertex;
                vertex.position = at->position + at->rotation * corner;
                // Where in the sheet it was
                vertex.normal = {-1.0f, slab.at.x + corner.x, slab.at.z + corner.z};
                vertex.uv = {4.0f, 0.0f};
                tops.push_back(vertex);
            }
        }
        if (place.topMesh.IsValid())
        {
            AABB bounds{place.slabs.empty() ? glm::vec3(0.0f) : tops.front().position, tops.front().position};
            for (const MeshVertex& vertex : tops)
            {
                bounds.min = glm::min(bounds.min, vertex.position);
                bounds.max = glm::max(bounds.max, vertex.position);
            }
            m_meshLibrary->UpdateDynamic(place.topMesh, tops, bounds);
        }
    }
}

float SiteMap::Flood(float x, float z, float& surface, const float* y) const
{
    for (size_t b = 0; b < m_plan.buildings.size() && b < m_floods.size(); ++b)
    {
        const auto [storey, depth] = m_floods[b];
        if (storey < 0)
        {
            continue;
        }
        // Anywhere the building stands
        const FacilityLayout& building = m_plan.buildings[b];
        const glm::vec3 low = FacilityMap::ToWorld(building, 0, glm::vec2(0.0f));
        const int cx = static_cast<int>(std::floor((x - low.x) / FacilityLayout::kCell));
        const int cz = static_cast<int>(std::floor((z - low.z) / FacilityLayout::kCell));
        if (cx < 0 || cz < 0 || cx >= building.width || cz >= building.depth || building.Height(cx, cz) <= 0)
        {
            continue;
        }
        surface = FacilityMap::ToWorld(building, storey, glm::vec2(0.0f)).y + depth;
        return surface - low.y;
    }
    // Or in a passage under the ground it has run through (FloodTops)
    const glm::ivec2 cell{static_cast<int>(std::floor((x - m_plan.origin.x) / FacilityLayout::kCell)),
                          static_cast<int>(std::floor((z - m_plan.origin.z) / FacilityLayout::kCell))};
    for (size_t t = 0; t < m_plan.tunnels.size() && t < m_tunnelFloods.size(); ++t)
    {
        const SitePlan::Tunnel& tunnel = m_plan.tunnels[t];
        if (m_tunnelFloods[t] > tunnel.floor && std::find(tunnel.cells.begin(), tunnel.cells.end(), cell) != tunnel.cells.end())
        {
            surface = std::min(m_tunnelFloods[t], tunnel.floor + kTunnelClear - 0.05f);
            return surface - tunnel.floor;
        }
    }
    // Or in a flooded cave (SitePlan::Cave::water)
    for (const SitePlan::Cave& cave : m_plan.caves)
    {
        if (cave.water <= cave.bottom || x <= cave.min.x || x >= cave.max.x || z <= cave.min.z || z >= cave.max.z || m_terrain.WaterDepth(x, z) > 0.0f)
        {
            continue;
        }
        if (y != nullptr ? *y < cave.water + 0.6f && cave.Distance({x, *y, z}) < 0.6f : cave.Distance({x, cave.water - 0.02f, z}) < 0.0f)
        {
            surface = cave.water;
            return cave.water - cave.bottom;
        }
    }
    return -1.0f;
}

} // namespace pred
