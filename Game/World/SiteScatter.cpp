#include "Game/World/SiteScatter.h"

#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"
#include "Game/World/Foliage.h"

#include "Engine/Render/Sdf.h"

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <unordered_map>
#include <utility>
#include <vector>

namespace pred
{
namespace SiteScatter
{
namespace
{
constexpr float kTau = 6.28318530718f;

struct Random
{
    uint64_t state;
    explicit Random(uint64_t seed) : state(seed) {}
    uint64_t Next()
    {
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float Unit() { return static_cast<float>(Next() >> 40) / static_cast<float>(1ull << 24); }
    float Range(float a, float b) { return a + (b - a) * Unit(); }
    int Int(int a, int b) { return a + static_cast<int>(Unit() * static_cast<float>(b - a + 1) * 0.99999f); }
    bool Chance(float p) { return Unit() < p; }
    // About normal, mean 0 and spread 1
    float Normal() { return (Unit() + Unit() + Unit() + Unit() - 2.0f) * 1.7f; }
};

// Shapes

// A flat triangle, its face's own way out
void Triangle(MeshData& mesh, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, uint32_t colour = 0xffffffffu)
{
    glm::vec3 n = glm::cross(b - a, c - a);
    const float length = glm::length(n);
    if (length < 1.0e-9f)
    {
        return;
    }
    n /= length;
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& p : {a, b, c})
    {
        MeshVertex vertex;
        vertex.position = p;
        vertex.normal = n;
        vertex.color = colour;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2});
}

// A skin over points, smooth but for where two faces meet at more than some 40 degrees
void Skin(MeshData& mesh, const std::vector<glm::vec3>& points, const std::vector<std::array<int, 3>>& faces, uint32_t colour)
{
    std::vector<glm::vec3> flat(faces.size());
    std::vector<std::vector<int>> round(points.size());
    for (size_t i = 0; i < faces.size(); ++i)
    {
        const glm::vec3& a = points[static_cast<size_t>(faces[i][0])];
        flat[i] = glm::cross(points[static_cast<size_t>(faces[i][1])] - a, points[static_cast<size_t>(faces[i][2])] - a);
        for (const int corner : faces[i])
        {
            round[static_cast<size_t>(corner)].push_back(static_cast<int>(i));
        }
    }
    std::vector<std::vector<std::pair<glm::vec3, uint32_t>>> made(points.size());
    for (size_t i = 0; i < faces.size(); ++i)
    {
        const float area = glm::length(flat[i]);
        if (area < 1.0e-9f)
        {
            continue;
        }
        const glm::vec3 own = flat[i] / area;
        for (const int corner : faces[i])
        {
            const auto at = static_cast<size_t>(corner);
            glm::vec3 sum{0.0f};
            for (const int other : round[at])
            {
                const glm::vec3& n = flat[static_cast<size_t>(other)];
                const float size = glm::length(n);
                if (size > 1.0e-9f && glm::dot(n / size, own) > 0.76f)
                {
                    sum += n;
                }
            }
            const glm::vec3 normal = glm::normalize(sum);
            uint32_t index = UINT32_MAX;
            for (const auto& [there, vertex] : made[at])
            {
                index = glm::dot(there, normal) > 0.9999f ? vertex : index;
            }
            if (index == UINT32_MAX)
            {
                index = static_cast<uint32_t>(mesh.vertices.size());
                MeshVertex vertex;
                vertex.position = points[at];
                vertex.normal = normal;
                vertex.color = colour;
                mesh.vertices.push_back(vertex);
                made[at].emplace_back(normal, index);
            }
            mesh.indices.push_back(index);
        }
    }
}

// A lump: a rough sphere of radius about 1 round `centre`, squashed by `squash`
void Lump(MeshData& mesh, Random& random, const glm::vec3& centre, const glm::vec3& squash, float rough, float floor = -2.0f, uint32_t colour = 0xffffffffu)
{
    // An icosahedron
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    std::vector<glm::vec3> points = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t},
                                     {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    std::vector<std::array<int, 3>> faces = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4},
                                              {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8},
                                              {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    for (glm::vec3& p : points)
    {
        p = glm::normalize(p);
    }
    // Each face split in four, twice, the points between shared
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<std::array<int, 3>> finer;
        std::map<std::pair<int, int>, int> halves;
        const auto middle = [&](int a, int b)
        {
            const auto [found, fresh] = halves.try_emplace(std::minmax(a, b), static_cast<int>(points.size()));
            if (fresh)
            {
                points.push_back(glm::normalize(points[static_cast<size_t>(a)] + points[static_cast<size_t>(b)]));
            }
            return found->second;
        };
        for (const auto& f : faces)
        {
            const int ab = middle(f[0], f[1]);
            const int bc = middle(f[1], f[2]);
            const int ca = middle(f[2], f[0]);
            finer.push_back({f[0], ab, ca});
            finer.push_back({f[1], bc, ab});
            finer.push_back({f[2], ca, bc});
            finer.push_back({ab, bc, ca});
        }
        faces.swap(finer);
    }
    // Each point pushed by how far it is along a few random directions
    std::array<glm::vec4, 5> pushes;
    for (glm::vec4& push : pushes)
    {
        push = glm::vec4(glm::normalize(glm::vec3(random.Normal(), random.Normal(), random.Normal()) + glm::vec3(0.0f, 1.0e-3f, 0.0f)), random.Range(-1.0f, 1.0f));
    }
    // Broken off flat along a few planes, and rough all over
    std::array<glm::vec4, 7> breaks;
    for (glm::vec4& flat : breaks)
    {
        flat = glm::vec4(glm::normalize(glm::vec3(random.Normal(), random.Normal() * 0.8f, random.Normal()) + glm::vec3(0.0f, 1.0e-3f, 0.0f)), random.Range(0.62f, 0.95f));
    }
    const uint32_t grain = static_cast<uint32_t>(random.Next());
    const auto shaped = [&](const glm::vec3& p)
    {
        float r = 1.0f;
        for (const glm::vec4& push : pushes)
        {
            r += rough * push.w * std::max(glm::dot(p, glm::vec3(push)), 0.0f);
        }
        glm::vec3 q = p * std::max(r, 0.4f);
        for (const glm::vec4& flat : breaks)
        {
            const float past = glm::dot(q, glm::vec3(flat)) - flat.w * std::max(r, 0.4f);
            q -= glm::vec3(flat) * std::max(past, 0.0f) * 0.92f;
        }
        q *= 1.0f + 0.07f * Sdf::Fbm(p * 2.6f, grain, 3);
        q.y = std::max(q.y, floor);
        return centre + q * squash;
    };
    // One skin, a crease kept wherever it turns sharply
    std::vector<glm::vec3> placed;
    for (const glm::vec3& p : points)
    {
        placed.push_back(shaped(p));
    }
    Skin(mesh, placed, faces, colour);
}

// A column of rock from `foot` along `up` (unit), `length` long: many-sided, ledged and rough, its head broken off
void Stack(MeshData& mesh, Random& random, const glm::vec3& foot, const glm::vec3& up, float length, float r0, float r1, int sides, float turn, uint32_t colour = 0xffffffffu)
{
    const glm::vec3 across0 = glm::normalize(glm::cross(up, std::abs(up.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::vec3 across1 = glm::cross(up, across0);
    constexpr int kRound = 20;
    constexpr int kRings = 13;
    const auto grain = static_cast<uint32_t>(random.Next());
    const float half = kTau * 0.5f / static_cast<float>(sides);
    std::vector<glm::vec3> points;
    for (int ring = 0; ring <= kRings; ++ring)
    {
        const float t = static_cast<float>(ring) / static_cast<float>(kRings);
        // A ledge here and there, and drawn in at the very top
        const float ledge = 1.0f + 0.13f * (Sdf::Fbm({t * 5.0f, 3.7f, 0.0f}, grain + 3u, 2));
        const float head = t > 0.86f ? std::sqrt(std::max(1.0f - (t - 0.86f) * (t - 0.86f) / 0.0225f, 0.05f)) : 1.0f;
        for (int k = 0; k < kRound; ++k)
        {
            const float a = kTau * static_cast<float>(k) / static_cast<float>(kRound);
            // Between a many-sided prism and a round one
            const float in = std::fmod(a + turn + kTau, half * 2.0f) - half;
            const float flat = glm::mix(1.0f, std::cos(half) / std::cos(in), 0.8f);
            const glm::vec3 d = across0 * std::cos(a) + across1 * std::sin(a);
            const float rough = 1.0f + 0.16f * Sdf::Fbm(d * 1.4f + glm::vec3(0.0f, t * 4.0f, 0.0f), grain, 3);
            points.push_back(foot + up * (length * t * (1.0f + (t > 0.7f ? 0.08f * Sdf::Fbm(d * 1.2f, grain + 9u, 2) : 0.0f))) + d * (glm::mix(r0, r1, t) * ledge * head * flat * rough));
        }
    }
    std::vector<std::array<int, 3>> faces;
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int k = 0; k < kRound; ++k)
        {
            const int a = ring * kRound + k;
            const int b = ring * kRound + (k + 1) % kRound;
            faces.push_back({a, b, b + kRound});
            faces.push_back({a, b + kRound, a + kRound});
        }
    }
    glm::vec3 top{0.0f};
    for (int k = 0; k < kRound; ++k)
    {
        top += points[static_cast<size_t>(kRings * kRound + k)] / static_cast<float>(kRound);
    }
    points.push_back(top + up * (length * 0.012f));
    for (int k = 0; k < kRound; ++k)
    {
        faces.push_back({kRings * kRound + k, kRings * kRound + (k + 1) % kRound, static_cast<int>(points.size()) - 1});
    }
    Skin(mesh, points, faces, colour);
}

// A prism of `sides` from `foot` along `up` (unit), `length` long
void Prism(MeshData& mesh, const glm::vec3& foot, const glm::vec3& up, float length, float r0, float r1, int sides, float point, float turn,
           uint32_t colour = 0xffffffffu)
{
    const glm::vec3 across0 = glm::normalize(glm::cross(up, std::abs(up.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::vec3 across1 = glm::cross(up, across0);
    const glm::vec3 top = foot + up * length;
    std::vector<glm::vec3> low;
    std::vector<glm::vec3> high;
    for (int i = 0; i < sides; ++i)
    {
        const float a = turn + kTau * static_cast<float>(i) / static_cast<float>(sides);
        const glm::vec3 d = across0 * std::cos(a) + across1 * std::sin(a);
        low.push_back(foot + d * r0);
        high.push_back(top + d * r1);
    }
    for (int i = 0; i < sides; ++i)
    {
        const int j = (i + 1) % sides;
        Triangle(mesh, low[static_cast<size_t>(i)], low[static_cast<size_t>(j)], high[static_cast<size_t>(j)], colour);
        Triangle(mesh, low[static_cast<size_t>(i)], high[static_cast<size_t>(j)], high[static_cast<size_t>(i)], colour);
        if (point > 0.0f)
        {
            Triangle(mesh, high[static_cast<size_t>(i)], high[static_cast<size_t>(j)], top + up * point, colour);
        }
        else
        {
            Triangle(mesh, high[static_cast<size_t>(i)], high[static_cast<size_t>(j)], top, colour);
        }
        Triangle(mesh, low[static_cast<size_t>(j)], low[static_cast<size_t>(i)], foot, colour);
    }
}

// Colours painted on a shape's vertices, in linear space, multiplied into its material's
uint32_t Paint(const glm::vec3& c)
{
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(c.r) | (byte(c.g) << 8) | (byte(c.b) << 16) | (0xffu << 24);
}

// A tube through `points`, its radius at each, `sides` round, smooth-shaded
void Tube(MeshData& mesh, const std::vector<glm::vec3>& points, const std::vector<float>& radii, int sides, uint32_t colour = 0xffffffffu)
{
    if (points.size() < 2)
    {
        return;
    }
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    glm::vec3 lastSide{0.0f};
    for (size_t i = 0; i < points.size(); ++i)
    {
        const glm::vec3 way = glm::normalize(i + 1 < points.size() ? points[i + 1] - points[i] : points[i] - points[i - 1]);
        // A frame carried along it
        glm::vec3 side = i == 0 ? glm::cross(way, std::abs(way.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)) : lastSide;
        side = glm::normalize(side - way * glm::dot(side, way));
        lastSide = side;
        const glm::vec3 other = glm::cross(way, side);
        for (int k = 0; k <= sides; ++k)
        {
            const float a = kTau * static_cast<float>(k) / static_cast<float>(sides);
            const glm::vec3 out = side * std::cos(a) + other * std::sin(a);
            MeshVertex vertex;
            vertex.position = points[i] + out * radii[i];
            vertex.normal = out;
            vertex.color = colour;
            vertex.uv = {static_cast<float>(k) / static_cast<float>(sides), static_cast<float>(i)};
            mesh.vertices.push_back(vertex);
        }
    }
    const auto ring = static_cast<uint32_t>(sides + 1);
    for (uint32_t i = 0; i + 1 < points.size(); ++i)
    {
        for (uint32_t k = 0; k < static_cast<uint32_t>(sides); ++k)
        {
            const uint32_t a = base + i * ring + k;
            const uint32_t b = a + ring;
            mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
}

// A bough from `from` going `way`, `length` long, from radius `r0` to `r1`
void Bough(MeshData& mesh, glm::vec3 from, glm::vec3 way, float length, float r0, float r1, const glm::vec3& bend, uint32_t colour,
           std::vector<glm::vec3>* ends = nullptr)
{
    std::vector<glm::vec3> points{from};
    std::vector<float> radii{r0};
    const int steps = 5;
    for (int i = 1; i <= steps; ++i)
    {
        way = glm::normalize(way + bend * (length / static_cast<float>(steps)));
        from += way * (length / static_cast<float>(steps));
        points.push_back(from);
        radii.push_back(r0 + (r1 - r0) * static_cast<float>(i) / static_cast<float>(steps));
    }
    Tube(mesh, points, radii, 6, colour);
    if (ends != nullptr)
    {
        ends->push_back(from);
    }
}

// A card: a flat quad round `centre`, `right` and `up` its half-sides, showing the atlas's `cell`
void Card(MeshData& mesh, const glm::vec3& centre, const glm::vec3& right, const glm::vec3& up, int cell, uint32_t colour)
{
    const glm::vec4 uv = Foliage::Cell(cell);
    const glm::vec3 normal = glm::normalize(glm::cross(right, up));
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 corners[4] = {centre - right - up, centre + right - up, centre + right + up, centre - right + up};
    const glm::vec2 uvs[4] = {{uv.x, uv.w}, {uv.z, uv.w}, {uv.z, uv.y}, {uv.x, uv.y}};
    for (int i = 0; i < 4; ++i)
    {
        MeshVertex vertex;
        vertex.position = corners[i];
        vertex.normal = normal;
        vertex.uv = uvs[i];
        vertex.color = colour;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

// A random way, as a unit vector
glm::vec3 Somewhere(Random& random)
{
    return glm::normalize(glm::vec3(random.Normal(), random.Normal(), random.Normal()) + glm::vec3(0.0f, 1.0e-3f, 0.0f));
}

// How much of each kind a world has, per hectare, in clusters of about so many
struct Share
{
    Kind kind;
    float perHectare;
    int cluster;
    float grow = 1.0f;
};

std::vector<Share> BiomeShares(const std::string& biome)
{
    if (biome == "frozen")
    {
        return {{Kind::IceShard, 22.0f, 8}, {Kind::Boulder, 22.0f, 6}, {Kind::Spire, 2.5f, 3}};
    }
    if (biome == "crystalline")
    {
        return {{Kind::Crystal, 26.0f, 7}, {Kind::Boulder, 18.0f, 5}, {Kind::Spire, 4.0f, 3}};
    }
    if (biome == "volcanic")
    {
        return {{Kind::Basalt, 12.0f, 4}, {Kind::Boulder, 28.0f, 7}, {Kind::Spire, 4.0f, 3}};
    }
    if (biome == "temperate")
    {
        // Woods: groves of trees, close together, with open ground between
        return {{Kind::Tree, 26.0f, 16}, {Kind::Shrub, 30.0f, 8}, {Kind::Boulder, 5.0f, 3}};
    }
    if (biome == "jungle")
    {
        // Dense forest
        return {{Kind::Tree, 55.0f, 24}, {Kind::Shrub, 60.0f, 12}, {Kind::Boulder, 3.0f, 2}};
    }
    if (biome == "oceanic")
    {
        return {{Kind::Shrub, 16.0f, 7}, {Kind::Boulder, 8.0f, 4}, {Kind::Tree, 8.0f, 6}};
    }
    if (biome == "desert")
    {
        return {{Kind::Boulder, 18.0f, 5}, {Kind::DeadTree, 4.0f, 2}, {Kind::Shrub, 8.0f, 4}, {Kind::Spire, 3.0f, 2}};
    }
    if (biome == "toxic")
    {
        return {{Kind::Spire, 9.0f, 5}, {Kind::DeadTree, 7.0f, 4}, {Kind::Boulder, 18.0f, 5}};
    }
    if (biome == "stormworld")
    {
        return {{Kind::Boulder, 34.0f, 7}, {Kind::Spire, 5.0f, 3}};
    }
    if (biome == "barren")
    {
        return {{Kind::Boulder, 40.0f, 8}, {Kind::Spire, 1.5f, 2}};
    }
    // Rocky, and anything not known
    return {{Kind::Boulder, 34.0f, 7}, {Kind::Spire, 4.0f, 3}};
}

// By the shape of its land
std::vector<Share> SharesOf(const std::string& biome, SiteTerrain::Shape shape)
{
    std::vector<Share> shares = BiomeShares(biome);
    if (shape == SiteTerrain::Shape::Pillars)
    {
        shares.push_back({Kind::Spire, 16.0f, 6, 1.9f});
    }
    if (shape == SiteTerrain::Shape::Crystals)
    {
        shares.push_back({Kind::Crystal, 24.0f, 9, 1.6f});
    }
    return shares;
}

// How big one is (metres), and how much it may vary
glm::vec3 SizeOf(Kind kind, Random& random)
{
    switch (kind)
    {
    case Kind::Boulder:
    {
        // Mostly stones and rocks, now and then something to hide behind
        const float s = random.Chance(0.22f) ? random.Range(2.0f, 5.0f) : random.Range(0.5f, 1.8f);
        return {s * random.Range(0.8f, 1.3f), s * random.Range(0.55f, 0.95f), s * random.Range(0.8f, 1.3f)};
    }
    case Kind::Spire:
    {
        const float h = random.Range(3.0f, 9.0f);
        return {h * 0.35f, h, h * 0.35f};
    }
    case Kind::IceShard:
    {
        const float h = random.Range(1.2f, 6.0f);
        return {h * 0.4f, h, h * 0.4f};
    }
    case Kind::Crystal:
    {
        const float h = random.Range(1.0f, 4.0f);
        return glm::vec3(h);
    }
    case Kind::Basalt:
    {
        const float h = random.Range(1.5f, 4.5f);
        return {random.Range(2.0f, 3.5f), h, random.Range(2.0f, 3.5f)};
    }
    case Kind::Shrub:
    {
        const float s = random.Range(0.5f, 1.4f);
        return {s, s * random.Range(0.6f, 0.9f), s};
    }
    case Kind::Tree:
    {
        const float h = random.Range(5.0f, 12.0f);
        return {h, h, h};
    }
    case Kind::DeadTree:
    {
        const float h = random.Range(4.5f, 9.0f);
        return {h, h, h};
    }
    case Kind::Grass:
    {
        const float s = random.Range(0.3f, 0.7f);
        return {s, s * random.Range(0.8f, 1.3f), s};
    }
    default: return glm::vec3(1.0f);
    }
}

// How steep a slope it can stand on
float SteepestFor(Kind kind)
{
    switch (kind)
    {
    case Kind::Tree:
    case Kind::Grass:
    case Kind::Shrub: return 0.85f;
    case Kind::Basalt:
    case Kind::Crystal: return 0.8f;
    default: return 0.7f;
    }
}

// A value at each whole point from a hash of it, eased between
float Lattice(int x, int z, uint32_t seed)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(z) * 0xD8163841u ^ seed * 0xCB1AB31Fu;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

float Smooth(float x, float z, uint32_t seed)
{
    const float fx = std::floor(x);
    const float fz = std::floor(z);
    const int ix = static_cast<int>(fx);
    const int iz = static_cast<int>(fz);
    float tx = x - fx;
    float tz = z - fz;
    tx = tx * tx * (3.0f - 2.0f * tx);
    tz = tz * tz * (3.0f - 2.0f * tz);
    const float a = Lattice(ix, iz, seed);
    const float b = Lattice(ix + 1, iz, seed);
    const float c = Lattice(ix, iz + 1, seed);
    const float d = Lattice(ix + 1, iz + 1, seed);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
}

// How much of a world's ground is wooded
struct Woods
{
    float cover = 0.0f;
    float spacing = 9.0f;
    float broadleaf = 0.5f;
};

Woods WoodsOf(const std::string& biome)
{
    if (biome == "temperate")
    {
        return {0.42f, 8.0f, 0.5f};
    }
    if (biome == "jungle")
    {
        return {0.85f, 6.5f, 1.0f};
    }
    if (biome == "oceanic")
    {
        return {0.16f, 9.0f, 0.75f};
    }
    return {};
}

} // namespace

float Woodland(uint32_t seed, const std::string& biome, float x, float z)
{
    const Woods woods = WoodsOf(biome);
    if (woods.cover <= 0.0f)
    {
        return 0.0f;
    }
    // Woods some hundreds of metres across and the clearings between
    const uint32_t s = seed * 2246822519u + 0x900Du;
    const float n = Smooth(x / 260.0f, z / 260.0f, s) * 0.55f + Smooth(x / 80.0f, z / 80.0f, s + 1u) * 0.3f + Smooth(x / 26.0f, z / 26.0f, s + 2u) * 0.15f;
    // The sum is about a half, mostly within a third of it
    const float line = 0.5f + (0.5f - woods.cover) * 0.55f;
    const float t = std::clamp((n - line + 0.05f) / 0.1f, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

namespace
{
// Whether a tree could grow at a place
bool TreeGround(const SiteTerrain& terrain, float x, float z, float up)
{
    return terrain.WaterDepth(x, z) < -1.2f && up >= 0.85f;
}

// Whether a place is in a landmark's clearing
bool Cleared(const std::vector<glm::vec3>& clearings, const glm::vec2& at)
{
    for (const glm::vec3& clearing : clearings)
    {
        if (glm::distance(at, glm::vec2(clearing.x, clearing.y)) < clearing.z)
        {
            return true;
        }
    }
    return false;
}

} // namespace

void FoliageCard(MeshData& mesh, const glm::vec3& centre, const glm::vec3& right, const glm::vec3& up, int cell, uint32_t colour)
{
    Card(mesh, centre, right, up, cell, colour);
}

namespace
{
// Nothing up through anything else: the larger stay, what stands in them goes
void KeepApart(std::vector<Item>& items, const SitePlan& plan)
{
    constexpr float kCell = 12.0f; // wider than any two rooms together
    const auto rock = [](Kind kind) { return kind < Kind::Shrub; };
    struct Held
    {
        glm::vec2 at;
        float room;
        bool rock;
        bool over;
    };
    std::unordered_map<uint64_t, std::vector<Held>> cells;
    const auto cell = [](float x, float z)
    { return (static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int>(std::floor(x / kCell)))) << 32) | static_cast<uint32_t>(static_cast<int>(std::floor(z / kCell))); };
    for (const SitePlan::Block& block : plan.blocks)
    {
        if (block.kind == SitePlan::BlockKind::Rock)
        {
            cells[cell(block.centre.x, block.centre.z)].push_back({{block.centre.x, block.centre.z}, std::max(block.size.x, block.size.z) * 0.55f, true, false});
        }
    }
    std::vector<size_t> order(items.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b)
                     {
                         const bool first = rock(items[a].kind);
                         return first != rock(items[b].kind) ? first : Room(items[a]) > Room(items[b]);
                     });
    std::vector<char> goes(items.size(), 0);
    for (const size_t index : order)
    {
        const Item& item = items[index];
        const glm::vec2 at{item.at.x, item.at.z};
        const float room = Room(item);
        for (int k = 0; k < 9 && goes[index] == 0; ++k)
        {
            const auto found = cells.find(cell(at.x + static_cast<float>(k % 3 - 1) * kCell, at.y + static_cast<float>(k / 3 - 1) * kCell));
            if (found == cells.end())
            {
                continue;
            }
            goes[index] = std::any_of(found->second.begin(), found->second.end(),
                                      [&](const Held& held) { return held.over == item.over && (held.rock || item.kind != Kind::Grass) && glm::distance(held.at, at) < held.room + room; });
        }
        if (goes[index] == 0 && item.kind != Kind::Grass)
        {
            cells[cell(at.x, at.y)].push_back({at, room, rock(item.kind), item.over});
        }
    }
    size_t kept = 0;
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (goes[i] == 0)
        {
            items[kept++] = items[i];
        }
    }
    items.resize(kept);
}

// A tree where something came down: pushed over beside its furrow, or burnt
void Knock(Item& tree, const SitePlan& plan, const SiteTerrain& terrain, Random& random)
{
    const glm::vec2 at{tree.at.x, tree.at.z};
    if (terrain.Burnt(at.x, at.y) > 0.08f)
    {
        tree.kind = Kind::DeadTree;
        tree.scale *= random.Range(0.6f, 0.85f);
    }
    glm::vec2 pushed;
    const float past = terrain.PastFurrow(at, pushed);
    if (past > 13.0f || random.Chance(past / 26.0f))
    {
        return;
    }
    const float turn = random.Range(-0.35f, 0.35f);
    const glm::vec2 way{pushed.x * std::cos(turn) - pushed.y * std::sin(turn), pushed.x * std::sin(turn) + pushed.y * std::cos(turn)};
    // Not onto the hull, nor over the way to it
    for (float t = 0.25f; t <= 1.01f; t += 0.25f)
    {
        const glm::vec2 over = at + way * (tree.scale.y * t);
        if (plan.OnBuilding(over, 3.5f, true) || (plan.ShipDown() && plan.hull.Over(over, 1.5f)) || glm::distance(over, glm::vec2(plan.hull.dockLow.x, plan.hull.dockLow.z)) < 9.0f ||
            glm::distance(over, glm::vec2(plan.landing.x, plan.landing.z)) < 20.0f)
        {
            return;
        }
    }
    tree.yaw = std::atan2(way.x, way.y);
    if (past < 7.0f)
    {
        // Down along the ground as it lies
        const float reach = tree.scale.y * 0.7f;
        const glm::vec2 end = at + way * reach;
        const float rise = std::atan2(terrain.GroundHeight(end.x, end.y) - terrain.GroundHeight(at.x, at.y), reach);
        tree.tip = glm::half_pi<float>() - std::clamp(rise, -0.3f, 0.5f) - random.Range(0.04f, 0.12f);
        tree.at.y += 0.25f;
    }
    else
    {
        tree.tip = random.Range(0.2f, 0.75f);
    }
}
} // namespace

std::vector<Item> Plan(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain, const std::vector<glm::vec3>& clearings)
{
    std::vector<Item> items;
    Random random((static_cast<uint64_t>(seed) << 17) ^ 0x5CA77E2ull);
    // Over the site and the ground round it
    const float reach = SiteTerrain::kMargin - 6.0f;
    // Whether it was placed
    const auto place = [&](Kind kind, const glm::vec2& at, float grow = 1.0f)
    {
        // Only where anybody may go and some way round it
        if (Cleared(clearings, at) || terrain.PastRoam(at.x, at.y) > 60.0f || terrain.BedAt(at.x, at.y) > 0.4f || (!terrain.Submerged() && terrain.WaterDepth(at.x, at.y) > -0.25f) ||
            terrain.NearOpening(at.x, at.y, 3.0f))
        {
            return false;
        }
        if (terrain.Worn(at.x, at.y) > 0.15f || terrain.Road(at.x, at.y) > 0.15f || terrain.InRock(at.x, at.y))
        {
            return false;
        }
        // What grows, only where the day gets in
        const bool grows = kind == Kind::Tree || kind == Kind::DeadTree || kind == Kind::Shrub || kind == Kind::Grass;
        const bool inside = terrain.Cavern().There() && terrain.Cavern().Wall(at.x, at.y) < 0.0f;
        if (grows && (terrain.Daylight(at.x, at.y) < 0.4f || (inside && kind == Kind::Tree)))
        {
            return false;
        }
        // Nor over a building's rooms, its roots down through their ceilings
        if (kind != Kind::Grass && kind != Kind::Shrub && plan.OnBuilding(at, 1.5f, true))
        {
            return false;
        }
        // Nothing standing up in the way a ship comes in to an outpost
        if (kind != Kind::Grass && kind != Kind::Shrub && !inside &&
            std::any_of(plan.keepLow.begin(), plan.keepLow.end(), [&](const glm::vec4& r) { return at.x > r.x && at.x < r.z && at.y > r.y && at.y < r.w; }))
        {
            return false;
        }
        Item item;
        item.kind = kind;
        item.variant = random.Int(0, kVariants - 1);
        item.scale = SizeOf(kind, random) * grow;
        item.yaw = random.Range(0.0f, kTau);
        item.tip = kind == Kind::IceShard || kind == Kind::Spire ? random.Range(-0.25f, 0.25f) : 0.0f;
        // Sunk a little, so it sits in the ground rather than on it
        const float half = std::max(item.scale.x, item.scale.z) * 0.45f;
        float under = terrain.GroundHeight(at.x, at.y);
        for (const glm::vec2 corner : {glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
        {
            under = std::min(under, terrain.GroundHeight(at.x + corner.x * half, at.y + corner.y * half));
        }
        const float sink = kind == Kind::Boulder ? item.scale.y * 0.18f : 0.08f;
        item.at = {at.x, under - sink, at.y};
        items.push_back(item);
        return true;
    };
    // Trees in woods, close together, with clearings between (Woodland)
    const Woods woods = WoodsOf(biome);
    if (woods.cover > 0.0f)
    {
        const glm::vec2 from{plan.origin.x - kTreeReach, plan.origin.z - kTreeReach};
        const int cells = static_cast<int>((plan.size + kTreeReach * 2.0f) / woods.spacing);
        for (int j = 0; j < cells; ++j)
        {
            for (int i = 0; i < cells; ++i)
            {
                const glm::vec2 at = from + (glm::vec2(static_cast<float>(i), static_cast<float>(j)) + glm::vec2(random.Range(0.1f, 0.9f), random.Range(0.1f, 0.9f))) * woods.spacing;
                const float chance = Woodland(seed, biome, at.x, at.y) * 0.85f;
                if (!random.Chance(chance) || terrain.Wildness(at.x, at.y) < 0.6f || !TreeGround(terrain, at.x, at.y, terrain.GroundNormal(at.x, at.y).y))
                {
                    continue;
                }
                if (!place(Kind::Tree, at))
                {
                    continue;
                }
                items.back().variant = (random.Int(0, 1) * 2) + (random.Chance(woods.broadleaf) ? 0 : 1);
                Knock(items.back(), plan, terrain, random);
            }
        }
    }
    for (const Share& share : SharesOf(biome, terrain.GetShape()))
    {
        if (share.kind == Kind::Tree && woods.cover > 0.0f)
        {
            continue;
        }
        // Grass clumps and shrubs over the height field
        const bool lowGrowing = share.kind == Kind::Grass || share.kind == Kind::Shrub;
        const float out = lowGrowing ? reach : kTreeReach;
        const glm::vec2 corner{plan.origin.x - out, plan.origin.z - out};
        const float across = plan.size + out * 2.0f;
        const int total = static_cast<int>(share.perHectare * (across * across / 10000.0f) * random.Range(0.75f, 1.25f));
        const int clusters = std::max(1, total / std::max(share.cluster, 1));
        // The spread of a cluster
        const float spread = share.kind == Kind::Grass ? 2.5f : share.kind == Kind::Tree ? 13.0f : share.kind == Kind::Boulder ? 6.0f : 4.0f;
        for (int c = 0; c < clusters; ++c)
        {
            const glm::vec2 centre = corner + glm::vec2(random.Range(0.0f, across), random.Range(0.0f, across));
            // Shrubs thickest at the woods' edges and in their gaps
            if (share.kind == Kind::Shrub && woods.cover > 0.0f)
            {
                const float wood = Woodland(seed, biome, centre.x, centre.y);
                if (!random.Chance(0.35f + 0.65f * (1.0f - std::abs(wood - 0.5f) * 2.0f)))
                {
                    continue;
                }
            }
            const int count = std::max(1, static_cast<int>(static_cast<float>(share.cluster) * random.Range(0.5f, 1.5f)));
            for (int i = 0; i < count; ++i)
            {
                const glm::vec2 at = centre + glm::vec2(random.Normal(), random.Normal()) * spread;
                // On the world's own ground, well clear of anything levelled
                if (at.x < corner.x || at.y < corner.y || at.x > corner.x + across || at.y > corner.y + across || terrain.Wildness(at.x, at.y) < 0.6f ||
                    terrain.GroundNormal(at.x, at.y).y < SteepestFor(share.kind))
                {
                    continue;
                }
                place(share.kind, at, share.grow);
            }
        }
    }
    // Round the hole into a cavern, on the land over it
    if (const SiteCavern& cavern = terrain.Cavern(); cavern.There() && woods.cover > 0.0f)
    {
        const float across = SiteCavern::kHoleAcross + kRimTrees + 6.0f;
        const int cells = static_cast<int>(across * 2.0f / woods.spacing);
        for (int j = 0; j < cells; ++j)
        {
            for (int i = 0; i < cells; ++i)
            {
                const glm::vec2 at = glm::vec2(plan.landing.x, plan.landing.z) - across +
                                     (glm::vec2(static_cast<float>(i), static_cast<float>(j)) + glm::vec2(random.Range(0.1f, 0.9f), random.Range(0.1f, 0.9f))) * woods.spacing;
                const float out = cavern.Hole(at.x, at.y);
                if (!random.Chance(Woodland(seed, biome, at.x, at.y) * 0.85f) || out < 9.0f || out > kRimTrees || cavern.Wall(at.x, at.y) > 13.0f)
                {
                    continue;
                }
                Item item;
                item.kind = Kind::Tree;
                item.variant = random.Int(0, 1) * 2 + (random.Chance(woods.broadleaf) ? 0 : 1);
                item.scale = SizeOf(Kind::Tree, random);
                item.yaw = random.Range(0.0f, kTau);
                item.at = {at.x, terrain.LandOver(at.x, at.y) - 0.4f, at.y};
                item.over = true;
                items.push_back(item);
            }
        }
    }
    KeepApart(items, plan);
    return items;
}

float Room(const Item& item)
{
    const float wide = std::max(item.scale.x, item.scale.z);
    switch (item.kind)
    {
    case Kind::Boulder: return wide * 0.55f;
    case Kind::Spire: return wide * 0.6f;
    case Kind::IceShard: return wide * 0.6f;
    case Kind::Crystal: return wide * 0.4f;
    case Kind::Basalt: return wide * 0.6f;
    case Kind::Tree:
    case Kind::DeadTree: return 0.35f + item.scale.y * 0.03f;
    case Kind::Shrub: return wide * 0.3f;
    default: return 0.1f;
    }
}

MeshData Shape(Kind kind, int variant, uint32_t seed)
{
    if (kind == Kind::DeadTree)
    {
        // A broadleaf with nothing on it, its smaller branches bare
        MeshData bare = Shape(Kind::Tree, variant * 2, seed);
        Random random((static_cast<uint64_t>(seed) << 9) ^ static_cast<uint64_t>(variant) ^ 0xDEAD7ull);
        const uint32_t bark = Paint({0.3f, 0.24f, 0.19f});
        const glm::vec3 straight(0.0f);
        Bough(bare, {0.0f, 0.42f, 0.0f}, {random.Range(-0.1f, 0.1f), 1.0f, random.Range(-0.1f, 0.1f)}, 0.5f, 0.025f, 0.003f, straight, bark);
        for (int i = 0; i < 7; ++i)
        {
            const float a = kTau * 0.382f * static_cast<float>(i) + random.Range(-0.3f, 0.3f);
            const float rise = static_cast<float>(i) / 6.0f;
            const glm::vec3 from{0.0f, glm::mix(0.27f, 0.72f, rise), 0.0f};
            const glm::vec3 way = glm::normalize(glm::vec3(std::cos(a), random.Range(0.6f, 1.0f), std::sin(a)));
            const float length = glm::mix(0.36f, 0.16f, rise) * random.Range(0.85f, 1.15f);
            const float thick = glm::mix(0.015f, 0.008f, rise);
            Bough(bare, from, way, length, thick, 0.003f, straight, bark);
            for (const float along : {0.35f, 0.55f, 0.75f, 0.9f})
            {
                const glm::vec3 side = glm::normalize(way * 0.8f + Somewhere(random) * 0.9f + glm::vec3(0.0f, 0.3f, 0.0f));
                Bough(bare, from + way * (length * along), side, length * random.Range(0.25f, 0.5f) * (1.2f - along * 0.5f), glm::mix(thick, 0.003f, along) * 0.8f, 0.0015f, straight, bark);
            }
        }
        return bare;
    }
    MeshData mesh;
    Random random((static_cast<uint64_t>(seed) << 9) ^ (static_cast<uint64_t>(kind) << 4) ^ static_cast<uint64_t>(variant) ^ 0x5A4E5ull);
    switch (kind)
    {
    case Kind::Boulder:
    {
        // About a metre across and as high as it is squashed (scale does the rest)
        Lump(mesh, random, {0.0f, 0.5f, 0.0f}, {0.5f, 0.5f, 0.5f}, random.Range(0.35f, 0.6f), -0.55f);
        float lowest = 1.0e9f;
        for (const MeshVertex& vertex : mesh.vertices)
        {
            lowest = std::min(lowest, vertex.position.y);
        }
        for (MeshVertex& vertex : mesh.vertices)
        {
            vertex.position.y -= lowest;
        }
        break;
    }
    case Kind::Spire:
    {
        // A column of rock, leaning a little, a broken shoulder on it
        const glm::vec3 lean = glm::normalize(glm::vec3(random.Range(-0.15f, 0.15f), 1.0f, random.Range(-0.15f, 0.15f)));
        Stack(mesh, random, {0.0f, -0.1f, 0.0f}, lean, random.Range(0.85f, 1.05f), 0.5f, random.Range(0.22f, 0.32f), random.Int(4, 7), random.Range(0.0f, kTau));
        Lump(mesh, random, glm::vec3(random.Range(-0.2f, 0.2f), 0.25f, random.Range(-0.2f, 0.2f)), {0.45f, 0.3f, 0.45f}, 0.5f, -1.0f);
        break;
    }
    case Kind::IceShard:
    {
        // A main blade and two or three smaller round it, all leaning out
        const int blades = random.Int(2, 4);
        for (int i = 0; i < blades; ++i)
        {
            const float a = random.Range(0.0f, kTau);
            const float out = i == 0 ? 0.08f : random.Range(0.25f, 0.55f);
            const glm::vec3 up = glm::normalize(glm::vec3(std::cos(a) * out, 1.0f, std::sin(a) * out));
            const float length = i == 0 ? 1.0f : random.Range(0.35f, 0.7f);
            const float r = length * random.Range(0.18f, 0.26f);
            Prism(mesh, {std::cos(a) * 0.1f * static_cast<float>(i), -0.1f, std::sin(a) * 0.1f * static_cast<float>(i)}, up, length * 0.8f, r, r * 0.55f, 4,
                  length * 0.3f, random.Range(0.0f, kTau));
        }
        break;
    }
    case Kind::Crystal:
    {
        // Six-sided, pointed, from one root, fanned out
        const int count = random.Int(4, 7);
        for (int i = 0; i < count; ++i)
        {
            const float a = random.Range(0.0f, kTau);
            const float out = i == 0 ? 0.1f : random.Range(0.3f, 0.9f);
            const glm::vec3 up = glm::normalize(glm::vec3(std::cos(a) * out, 1.0f, std::sin(a) * out));
            const float length = i == 0 ? 0.8f : random.Range(0.25f, 0.6f);
            const float r = length * random.Range(0.14f, 0.2f);
            Prism(mesh, {0.0f, -0.05f, 0.0f}, up, length, r, r, 6, r * 1.6f, random.Range(0.0f, kTau));
        }
        break;
    }
    case Kind::Basalt:
    {
        // Columns packed together, six-sided, flat-topped
        const float r = 0.17f;
        for (int q = -2; q <= 2; ++q)
        {
            for (int s = -2; s <= 2; ++s)
            {
                const glm::vec2 at{(static_cast<float>(q) + static_cast<float>(s) * 0.5f) * r * 1.73f, static_cast<float>(s) * r * 1.5f};
                if (glm::length(at) > 0.5f || random.Chance(0.15f))
                {
                    continue;
                }
                const float high = random.Range(0.35f, 1.0f) * (1.0f - glm::length(at) * 0.8f);
                Prism(mesh, {at.x, -0.2f, at.y}, {0.0f, 1.0f, 0.0f}, high + 0.2f, r, r, 6, 0.0f, 0.5236f);
            }
        }
        break;
    }
    case Kind::Shrub:
    case Kind::Grass:
        // All leaves
        break;
    case Kind::Tree:
    {
        const uint32_t bark = Paint({0.3f, 0.24f, 0.19f});
        if (variant % 2 == 0)
        {
            // A broadleaf
            Bough(mesh, {0.0f, -0.1f, 0.0f}, {random.Range(-0.05f, 0.05f), 1.0f, random.Range(-0.05f, 0.05f)}, 0.55f, 0.045f, 0.026f, {0.0f, 0.0f, 0.0f},
                  bark);
            const int boughs = random.Int(3, 4);
            for (int i = 0; i < boughs; ++i)
            {
                const float a = kTau * (static_cast<float>(i) + random.Range(0.0f, 0.6f)) / static_cast<float>(boughs);
                const glm::vec3 from{0.0f, random.Range(0.36f, 0.44f), 0.0f};
                const glm::vec3 way{std::cos(a) * 0.7f, 1.0f, std::sin(a) * 0.7f};
                std::vector<glm::vec3> ends;
                Bough(mesh, from, way, random.Range(0.3f, 0.4f), 0.022f, 0.007f, {0.0f, 0.4f, 0.0f}, bark, &ends);
                const glm::vec3 mid = from + glm::normalize(way) * 0.16f;
                Bough(mesh, mid, glm::vec3(std::cos(a + 1.2f), 0.8f, std::sin(a + 1.2f)), 0.18f, 0.01f, 0.004f, {0.0f, 0.3f, 0.0f}, bark);
            }
        }
        else
        {
            Bough(mesh, {0.0f, -0.1f, 0.0f}, {random.Range(-0.03f, 0.03f), 1.0f, random.Range(-0.03f, 0.03f)}, 1.05f, 0.032f, 0.004f, {0.0f, 0.0f, 0.0f},
                  bark);
            // Its depth is needles too
        }
        break;
    }
    default: break;
    }
    return mesh;
}

MeshData Leaves(Kind kind, int variant, uint32_t seed, const glm::vec3& growth)
{
    MeshData mesh;
    Random random((static_cast<uint64_t>(seed) << 11) ^ (static_cast<uint64_t>(kind) << 5) ^ static_cast<uint64_t>(variant) ^ 0x1EA7E5ull);
    // Each card a little apart in colour, round the world's own
    const auto tint = [&](float low, float high) { return Paint(growth * random.Range(low, high)); };
    switch (kind)
    {
    case Kind::Tree:
        if (variant % 2 == 0)
        {
            // A crown of sprays
            const glm::vec3 centre{0.0f, 0.68f, 0.0f};
            const glm::vec3 reach{0.3f, 0.22f, 0.3f};
            const int clusters = random.Int(26, 36);
            for (int i = 0; i < clusters; ++i)
            {
                glm::vec3 d = Somewhere(random);
                d.y = d.y * 0.8f + 0.15f;
                const glm::vec3 at = centre + glm::normalize(d) * reach * random.Range(0.55f, 1.0f);
                const float size = random.Range(0.11f, 0.16f);
                const glm::vec3 axis = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) + Somewhere(random) * 0.6f);
                const glm::vec3 first = glm::normalize(glm::cross(axis, Somewhere(random)));
                const uint32_t colour = tint(0.75f, 1.15f);
                const int cell = random.Unit() < 0.5f ? Foliage::kBroad : Foliage::kBroadDense;
                for (int c = 0; c < 3; ++c)
                {
                    const glm::vec3 right = glm::angleAxis(1.0472f * static_cast<float>(c), axis) * first;
                    Card(mesh, at, right * size, axis * size, cell, colour);
                }
            }
        }
        else
        {
            // Whorls of branches up the trunk, drooping, shorter as they go up
            for (float y = 0.14f; y < 0.96f; y += random.Range(0.042f, 0.06f))
            {
                const float up = (y - 0.14f) / 0.82f;
                const float length = 0.36f * (1.0f - up) + 0.05f;
                const int branches = random.Int(7, 9);
                const float turn = random.Range(0.0f, kTau);
                for (int i = 0; i < branches; ++i)
                {
                    const float a = turn + kTau * static_cast<float>(i) / static_cast<float>(branches);
                    const float droop = random.Range(0.25f, 0.45f);
                    const glm::vec3 out = glm::normalize(glm::vec3(std::cos(a), -droop, std::sin(a)));
                    const glm::vec3 across = glm::normalize(glm::cross(out, glm::vec3(0.0f, 1.0f, 0.0f)));
                    const glm::vec3 lift = glm::normalize(glm::cross(across, out));
                    const glm::vec3 middle = glm::vec3(0.0f, y, 0.0f) + out * length * 0.5f;
                    const uint32_t colour = tint(0.7f, 1.05f);
                    // The picture's foot at the trunk, its top out at the tip
                    Card(mesh, middle, across * length * 0.32f, out * length * 0.5f, Foliage::kNeedles, colour);
                    Card(mesh, middle, lift * length * 0.22f, out * length * 0.5f, Foliage::kNeedles, colour);
                    const float b = a + kTau * 0.5f / static_cast<float>(branches);
                    const glm::vec3 inOut = glm::normalize(glm::vec3(std::cos(b), -droop * 0.8f, std::sin(b)));
                    const glm::vec3 inAcross = glm::normalize(glm::cross(inOut, glm::vec3(0.0f, 1.0f, 0.0f)));
                    const float inner = length * 0.55f;
                    Card(mesh, glm::vec3(0.0f, y + 0.012f, 0.0f) + inOut * inner * 0.5f, inAcross * inner * 0.4f, inOut * inner * 0.5f, Foliage::kNeedles,
                         tint(0.38f, 0.55f));
                }
            }
            // The leader at the top
            Card(mesh, {0.0f, 0.98f, 0.0f}, {0.04f, 0.0f, 0.0f}, {0.0f, 0.07f, 0.0f}, Foliage::kNeedles, tint(0.8f, 1.0f));
            Card(mesh, {0.0f, 0.98f, 0.0f}, {0.0f, 0.0f, 0.04f}, {0.0f, 0.07f, 0.0f}, Foliage::kNeedles, tint(0.8f, 1.0f));
        }
        break;
    case Kind::Shrub:
    {
        // Sprays crossed round a low mound
        const int clusters = random.Int(6, 9);
        for (int i = 0; i < clusters; ++i)
        {
            glm::vec3 d = Somewhere(random);
            d.y = std::abs(d.y) * 0.6f + 0.2f;
            const glm::vec3 at = glm::vec3(0.0f, 0.3f, 0.0f) + glm::normalize(d) * glm::vec3(0.35f, 0.25f, 0.35f) * random.Range(0.3f, 1.0f);
            const float size = random.Range(0.28f, 0.4f);
            const glm::vec3 axis = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) + Somewhere(random) * 0.5f);
            const glm::vec3 first = glm::normalize(glm::cross(axis, Somewhere(random)));
            const uint32_t colour = tint(0.7f, 1.1f);
            for (int c = 0; c < 2; ++c)
            {
                const glm::vec3 right = glm::angleAxis(1.5708f * static_cast<float>(c), axis) * first;
                Card(mesh, at, right * size, axis * size, Foliage::kBroadDense, colour);
            }
        }
        break;
    }
    case Kind::Grass:
    {
        // Four tufts crossed from one root, each turned its own way, its own width
        const float turn = random.Range(0.0f, kTau);
        const uint32_t colour = tint(0.8f, 1.1f);
        for (int c = 0; c < 4; ++c)
        {
            const float a = turn + 0.7854f * static_cast<float>(c) + random.Range(-0.3f, 0.3f);
            const glm::vec3 across{std::cos(a), 0.0f, std::sin(a)};
            const glm::vec3 lean = glm::vec3(-across.z, 0.0f, across.x) * random.Range(-0.18f, 0.18f);
            const glm::vec3 up = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) + lean) * random.Range(0.42f, 0.55f);
            Card(mesh, up - glm::vec3(0.0f, 0.05f, 0.0f), across * random.Range(0.42f, 0.6f), up, Foliage::kGrass, colour);
        }
        break;
    }
    default: break;
    }
    // A crown lit as the one rounded mass it reads as from any way off
    if ((kind == Kind::Tree || kind == Kind::Shrub) && !mesh.vertices.empty())
    {
        glm::vec3 low = mesh.vertices.front().position;
        glm::vec3 high = low;
        for (const MeshVertex& vertex : mesh.vertices)
        {
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
        const glm::vec3 middle = (low + high) * 0.5f;
        const glm::vec3 reach = glm::max((high - low) * 0.5f, glm::vec3(0.01f));
        for (MeshVertex& vertex : mesh.vertices)
        {
            const glm::vec3 outward = (vertex.position - middle) / reach + glm::vec3(0.0f, 0.3f, 0.0f);
            vertex.normal = glm::normalize(glm::mix(vertex.normal, glm::normalize(outward + glm::vec3(0.0f, 1.0e-3f, 0.0f)), 0.75f));
        }
    }
    return mesh;
}

void Bends(MeshData& mesh, Kind kind, float metres)
{
    if (kind != Kind::Tree && kind != Kind::DeadTree)
    {
        return;
    }
    const float most = metres * (kind == Kind::DeadTree ? 0.04f : 0.085f);
    for (MeshVertex& vertex : mesh.vertices)
    {
        const float up = std::clamp(vertex.position.y, 0.0f, 1.1f);
        const float share = std::clamp(most * std::pow(up, 1.7f) / 1.5f, 0.0f, 1.0f);
        vertex.color = (vertex.color & 0x00ffffffu) | (static_cast<uint32_t>(255.5f - share * 255.0f) << 24);
    }
}

MeshData Sprig(uint32_t seed, const glm::vec3& growth)
{
    MeshData mesh;
    Random random((static_cast<uint64_t>(seed) << 13) ^ 0x5B219ull);
    // Two or three sprays crossed about a stalk that leans its own way
    const glm::vec3 axis = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) + Somewhere(random) * 0.5f);
    const glm::vec3 first = glm::normalize(glm::cross(axis, Somewhere(random)));
    const int sprays = random.Int(2, 3);
    for (int c = 0; c < sprays; ++c)
    {
        const glm::vec3 right = glm::angleAxis(3.14159265f / static_cast<float>(sprays) * static_cast<float>(c), axis) * first;
        Card(mesh, axis * 0.05f, right * 0.5f, axis * 0.5f, random.Unit() < 0.5f ? Foliage::kBroad : Foliage::kBroadDense, Paint(growth * random.Range(0.75f, 1.1f)));
    }
    return mesh;
}

bool Solid(Kind kind, const glm::vec3& scale)
{
    switch (kind)
    {
    case Kind::Boulder: return std::max(scale.x, scale.z) > 1.1f;
    case Kind::Spire:
    case Kind::Basalt: return true;
    case Kind::IceShard:
    case Kind::Crystal: return scale.y > 1.6f;
    case Kind::Tree:
    case Kind::DeadTree: return true;
    default: return false;
    }
}

MeshData FarTrees(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain, const glm::vec3& growth,
                  const std::vector<glm::vec3>& clearings)
{
    const glm::vec3 middle{plan.origin.x + plan.size * 0.5f, plan.origin.y, plan.origin.z + plan.size * 0.5f};
    const float nearest = plan.size * 0.5f + kTreeReach;
    MeshData mesh;
    const Woods woods = WoodsOf(biome);
    if (woods.cover <= 0.0f)
    {
        return mesh;
    }
    Random random((static_cast<uint64_t>(seed) << 21) ^ 0xFA77EE5ull);
    // Crowns of so many sides, smooth-shaded
    uint32_t sides = 8;
    const auto vertex = [&](const glm::vec3& at, const glm::vec3& normal, const glm::vec3& colour)
    {
        MeshVertex v;
        v.position = at;
        v.normal = glm::normalize(normal);
        v.color = Paint(colour);
        mesh.vertices.push_back(v);
        return static_cast<uint32_t>(mesh.vertices.size() - 1);
    };
    const auto ring = [&](uint32_t first, uint32_t second)
    {
        for (uint32_t s = 0; s < sides; ++s)
        {
            const uint32_t n = (s + 1) % sides;
            mesh.indices.insert(mesh.indices.end(), {first + s, second + s, first + n, first + n, second + s, second + n});
        }
    };
    const auto fan = [&](uint32_t centre, uint32_t first, bool up)
    {
        for (uint32_t s = 0; s < sides; ++s)
        {
            const uint32_t n = (s + 1) % sides;
            if (up)
            {
                mesh.indices.insert(mesh.indices.end(), {first + s, centre, first + n});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {first + s, first + n, centre});
            }
        }
    };
    // A trunk from under the ground up into the crown
    const auto trunk = [&](const glm::vec3& foot, float h, float up, float turn)
    {
        const glm::vec3 bark{0.13f, 0.1f, 0.08f};
        const float t = h * 0.035f;
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (int s = 0; s < 3; ++s)
        {
            const float a = turn + kTau * static_cast<float>(s) / 3.0f;
            const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
            vertex(foot + out * t - glm::vec3(0.0f, 0.3f, 0.0f), out, bark);
            vertex(foot + out * t * 0.7f + glm::vec3(0.0f, h * up, 0.0f), out, bark);
        }
        for (uint32_t s = 0; s < 3; ++s)
        {
            const uint32_t n = (s + 1) % 3;
            mesh.indices.insert(mesh.indices.end(), {base + s * 2, base + s * 2 + 1, base + n * 2, base + n * 2, base + s * 2 + 1, base + n * 2 + 1});
        }
    };
    // `full`: the near band's
    const auto tree = [&](const glm::vec3& foot, float h, bool broadleaf, bool full)
    {
        const float turn = random.Range(0.0f, kTau);
        sides = full ? 7 : 5;
        const glm::vec3 grey(glm::dot(growth, glm::vec3(0.2126f, 0.7152f, 0.0722f)));
        const glm::vec3 leaf = glm::mix(grey, growth, 0.85f) * random.Range(0.75f, 1.1f) * (broadleaf ? 1.0f : 0.7f);
        const auto speckle = [&](const glm::vec3& colour) { return colour * random.Range(0.85f, 1.12f); };
        const auto soft = [](const glm::vec3& out) { return glm::normalize(glm::normalize(out) + glm::vec3(0.0f, 0.45f, 0.0f)); };
        const auto round = [&](const glm::vec3& at, float y, float r, const glm::vec3& centre, const glm::vec3& colour)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (uint32_t s = 0; s < sides; ++s)
            {
                const float a = turn + kTau * static_cast<float>(s) / static_cast<float>(sides);
                // Uneven all round, as no crown is a round
                const float wobble = (1.0f + 0.12f * std::sin(a * 3.0f + turn)) * random.Range(0.78f, 1.2f);
                const glm::vec3 p = at + glm::vec3(std::cos(a) * r * wobble, y + random.Range(-0.06f, 0.06f) * r, std::sin(a) * r * wobble);
                vertex(p, soft(p - centre), speckle(colour));
            }
            return first;
        };
        // One lump of leaves
        const auto lump = [&](const glm::vec3& at, float r, float tall, bool whole)
        {
            const glm::vec3 centre = at + glm::vec3(0.0f, tall * 0.5f, 0.0f);
            const uint32_t bottom = whole ? vertex(at, {0.0f, -1.0f, 0.0f}, leaf * 0.4f) : 0;
            const uint32_t widest = round(at, tall * 0.42f, r, centre, leaf * 0.7f);
            const uint32_t upper = round(at, tall * 0.78f, r * 0.72f, centre, leaf * 0.95f);
            const uint32_t top = vertex(at + glm::vec3(0.0f, tall, 0.0f), {0.0f, 1.0f, 0.0f}, speckle(leaf * 1.08f));
            // No underside to one on a bigger one's side
            if (whole)
            {
                fan(bottom, widest, false);
            }
            ring(widest, upper);
            fan(top, upper, true);
        };
        if (broadleaf)
        {
            // A crown of a few lumps
            const float r = h * random.Range(0.26f, 0.34f);
            lump(foot + glm::vec3(0.0f, h * 0.36f, 0.0f), r, h * 0.62f, true);
            sides = 5;
            const int more = full ? 2 + static_cast<int>(random.Unit() * 1.99f) : 0;
            for (int i = 0; i < more; ++i)
            {
                const float a = turn + kTau * (static_cast<float>(i) + random.Range(0.0f, 0.5f)) / static_cast<float>(more);
                const float size = random.Range(0.55f, 0.75f);
                const glm::vec3 off{std::cos(a) * r * 0.75f, h * random.Range(0.3f, 0.48f), std::sin(a) * r * 0.75f};
                lump(foot + off, r * size, h * 0.62f * size, false);
            }
            trunk(foot, h, 0.45f, turn);
        }
        else
        {
            trunk(foot, h, 0.3f, turn);
            // A conifer: tiers of boughs, each a skirt narrower than the one under it
            const float r = h * random.Range(0.17f, 0.22f);
            const glm::vec3 centre = foot + glm::vec3(0.0f, h * 0.4f, 0.0f);
            const int tiers = full ? 3 : 2;
            for (int tier = 0; tier < tiers; ++tier)
            {
                const float t = static_cast<float>(tier) / static_cast<float>(tiers);
                const float low = h * (0.1f + 0.62f * t);
                const float high = tier + 1 == tiers ? h : h * (0.1f + 0.62f * t + 0.38f);
                const float spread = r * (1.0f - 0.68f * t);
                const uint32_t bottom = vertex(foot + glm::vec3(0.0f, low + (high - low) * 0.15f, 0.0f), {0.0f, -1.0f, 0.0f}, leaf * 0.35f);
                const uint32_t skirt = round(foot, low, spread, centre, leaf * (0.6f + 0.15f * t));
                const uint32_t tip = vertex(foot + glm::vec3(0.0f, high, 0.0f), {0.0f, 1.0f, 0.0f}, speckle(leaf));
                fan(bottom, skirt, false);
                fan(tip, skirt, true);
            }
        }
    };
    constexpr float kOut = 1800.0f;
    for (int band = 0; band < 2; ++band)
    {
        const float spacing = woods.spacing * (band == 0 ? 1.0f : 1.8f);
        const float from = band == 0 ? 0.0f : 650.0f;
        const float to = band == 0 ? 650.0f : kOut;
        const int cells = static_cast<int>(to * 2.0f / spacing);
        for (int j = 0; j < cells; ++j)
        {
            for (int i = 0; i < cells; ++i)
            {
                const float x = middle.x - to + (static_cast<float>(i) + random.Range(0.1f, 0.9f)) * spacing;
                const float z = middle.z - to + (static_cast<float>(j) + random.Range(0.1f, 0.9f)) * spacing;
                const float size = random.Range(0.0f, 1.0f);
                const bool broadleaf = random.Chance(woods.broadleaf);
                const float chance = random.Unit();
                const float out = std::max(std::abs(x - middle.x), std::abs(z - middle.z));
                // On the land over a cavern as well, its own ground and Plan's trees being under it
                const bool over = terrain.Cavern().There() && terrain.Cavern().Wall(x, z) < 19.0f;
                if (out < from || (over ? terrain.Cavern().Hole(x, z) < kRimTrees : out < nearest || Cleared(clearings, glm::vec2(x, z)) || terrain.PastRoam(x, z) < 15.0f))
                {
                    continue;
                }
                // As close as Plan's in the near band
                if (chance >= Woodland(seed, biome, x, z) * 0.85f)
                {
                    continue;
                }
                if (!over && !TreeGround(terrain, x, z, terrain.GroundNormal(x, z).y))
                {
                    continue;
                }
                const float h = (5.0f + 7.0f * size) * (band == 0 ? 1.0f : 1.25f);
                tree({x, (over ? terrain.LandOver(x, z) - 0.5f : terrain.GroundHeight(x, z)) - 0.2f, z}, h, broadleaf, band == 0);
            }
        }
    }
    return mesh;
}

MeshData FarScatter(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain, const glm::vec3& rock,
                    const std::vector<glm::vec3>& clearings, bool airless)
{
    // Only what can be seen from that far
    const glm::vec3 middle{plan.origin.x + plan.size * 0.5f, plan.origin.y, plan.origin.z + plan.size * 0.5f};
    const float nearest = plan.size * 0.5f + kTreeReach;
    constexpr float kOut = 900.0f;
    MeshData mesh;
    Random random((static_cast<uint64_t>(seed) << 23) ^ 0xFA5CA77ull);
    const auto colourOf = [&](Kind kind)
    {
        switch (kind)
        {
        case Kind::IceShard: return glm::vec3(0.62f, 0.72f, 0.82f);
        case Kind::Crystal: return glm::vec3(0.56f, 0.65f, 0.86f);
        case Kind::Basalt: return rock * 0.55f;
        default: return rock;
        }
    };
    for (const Share& share : SharesOf(biome, terrain.GetShape()))
    {
        if (share.kind != Kind::Boulder && share.kind != Kind::Spire && share.kind != Kind::IceShard && share.kind != Kind::Crystal &&
            share.kind != Kind::Basalt)
        {
            continue;
        }
        // On airless ground, a third as much, and no spires
        if (airless && share.kind == Kind::Spire)
        {
            continue;
        }
        const float across = kOut * 2.0f;
        const int total = static_cast<int>(share.perHectare / (airless ? 18.0f : 6.0f) * (across * across / 10000.0f));
        const int clusters = std::max(1, total / std::max(share.cluster, 1));
        const float spread = share.kind == Kind::Boulder ? 8.0f : 5.0f;
        for (int c = 0; c < clusters; ++c)
        {
            const glm::vec2 centre{middle.x - kOut + random.Range(0.0f, across), middle.z - kOut + random.Range(0.0f, across)};
            const int count = std::max(1, static_cast<int>(static_cast<float>(share.cluster) * random.Range(0.5f, 1.5f)));
            for (int i = 0; i < count; ++i)
            {
                const glm::vec2 at = centre + glm::vec2(random.Normal(), random.Normal()) * spread;
                glm::vec3 size = SizeOf(share.kind, random) * share.grow;
                const float turn = random.Range(0.0f, kTau);
                const float out = std::max(std::abs(at.x - middle.x), std::abs(at.y - middle.z));
                if (out < nearest || out > kOut || Cleared(clearings, at) || terrain.PastRoam(at.x, at.y) < 15.0f || terrain.GroundNormal(at.x, at.y).y < SteepestFor(share.kind) ||
                    terrain.WaterDepth(at.x, at.y) > -0.5f)
                {
                    continue;
                }
                // A boulder out there only if it is a big one
                if (share.kind == Kind::Boulder)
                {
                    size *= random.Range(1.6f, 2.6f);
                }
                const glm::vec3 colour = colourOf(share.kind) * random.Range(0.85f, 1.1f);
                const glm::vec3 foot{at.x, terrain.GroundHeight(at.x, at.y) - size.y * 0.15f, at.y};
                switch (share.kind)
                {
                case Kind::Boulder:
                    Prism(mesh, foot, {0.0f, 1.0f, 0.0f}, size.y, size.x * 0.55f, size.x * 0.32f, 6, size.y * 0.15f, turn, Paint(colour));
                    break;
                case Kind::IceShard:
                case Kind::Crystal:
                {
                    const glm::vec3 lean = glm::normalize(glm::vec3(random.Range(-0.3f, 0.3f), 1.0f, random.Range(-0.3f, 0.3f)));
                    Prism(mesh, foot, lean, size.y * 0.8f, size.x * 0.5f, size.x * 0.4f, 5, size.y * 0.3f, turn, Paint(colour));
                    break;
                }
                default:
                    Prism(mesh, foot, {0.0f, 1.0f, 0.0f}, size.y, size.x * 0.5f, size.x * 0.25f, 6, size.y * 0.08f, turn, Paint(colour));
                    break;
                }
            }
        }
    }
    return mesh;
}

} // namespace SiteScatter

} // namespace pred
