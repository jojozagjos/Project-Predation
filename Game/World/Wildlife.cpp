#include "Game/World/Wildlife.h"

#include "Engine/Core/Workers.h"
#include "Engine/Render/Material.h"
#include "Game/Creature/CreatureTraits.h"
#include "Game/World/Surfaces.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace pred
{
namespace
{
constexpr int kSides = 10;
// The fish there are at most at once, round the eye
constexpr int kMostFish = 240;
constexpr float kFishCell = 16.0f;
// How far off a school comes to be, and is let go: past what can be made out through the water
constexpr float kFishNear = 42.0f;
constexpr float kFishFar = 56.0f;
constexpr float kTau = 6.2831853f;

// A wave by the clock, kept fine however long the clock has run
float Wave(double clock, double rate, double phase)
{
    return static_cast<float>(std::sin(std::fmod(clock * rate + phase, glm::two_pi<double>())));
}

uint32_t Pack(const glm::vec3& c)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (255u << 24);
}

float Hash(int x, int y, int z, uint32_t salt)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(y) * 0xD8163841u ^ static_cast<uint32_t>(z) * 0xCB1AB31Fu ^
                 salt * 0x9E3779B9u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

void Vertex(MeshData& mesh, const glm::vec3& at, const glm::vec3& normal, const glm::vec2& uv, const glm::vec3& colour)
{
    MeshVertex vertex;
    vertex.position = at;
    vertex.normal = glm::length(normal) > 1e-5f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
    vertex.uv = uv;
    vertex.color = Pack(colour);
    mesh.vertices.push_back(vertex);
}

// Where on the picture each part is painted: its corner, and how far across and down
constexpr glm::vec4 kWing{0.0f, 0.0f, 0.5f, 0.5f};
constexpr glm::vec4 kTail{0.5f, 0.0f, 0.25f, 0.5f};
constexpr glm::vec4 kCoat{0.752f, 0.045f, 0.24f, 0.45f};
constexpr glm::vec2 kPlain{0.985f, 0.02f};
constexpr glm::vec4 kFlank{0.0f, 0.502f, 0.5f, 0.496f};
constexpr glm::vec4 kTailFin{0.502f, 0.502f, 0.247f, 0.496f};
constexpr glm::vec4 kFin{0.752f, 0.502f, 0.246f, 0.496f};
glm::vec2 On(const glm::vec4& part, float u, float v)
{
    return {part.x + part.z * u, part.y + part.w * v};
}

// A sheet of points, `across` by `down`, each made by a function; seen from both sides
template <typename Point>
void Sheet(MeshData& mesh, int across, int down, const Point& point, const glm::vec4& part, const std::function<glm::vec3(float, float)>& colour)
{
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (int j = 0; j <= down; ++j)
    {
        for (int i = 0; i <= across; ++i)
        {
            const float u = static_cast<float>(i) / static_cast<float>(across);
            const float v = static_cast<float>(j) / static_cast<float>(down);
            constexpr float kStep = 0.05f;
            const glm::vec3 over = point(std::min(u + kStep, 1.0f), v) - point(std::max(u - kStep, 0.0f), v);
            const glm::vec3 along = point(u, std::min(v + kStep, 1.0f)) - point(u, std::max(v - kStep, 0.0f));
            Vertex(mesh, point(u, v), glm::cross(along, over), On(part, u, v), colour(u, v));
        }
    }
    const auto row = static_cast<uint32_t>(across + 1);
    for (uint32_t j = 0; j < static_cast<uint32_t>(down); ++j)
    {
        for (uint32_t i = 0; i < static_cast<uint32_t>(across); ++i)
        {
            const uint32_t k = first + j * row + i;
            mesh.indices.insert(mesh.indices.end(), {k, k + row, k + 1, k + 1, k + row, k + row + 1});
        }
    }
}

struct Ring
{
    float z = 0.0f;
    float wide = 0.0f;
    float tall = 0.0f;
    float up = 0.0f;
    float side = 0.0f;
};
// A body round a line, from its back end to its front, closed at both
void Body(MeshData& mesh, const std::vector<Ring>& rings, const std::function<glm::vec2(size_t ring, float round, float up)>& uv,
          const std::function<glm::vec3(size_t ring, float up)>& colour)
{
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    constexpr auto kRow = static_cast<uint32_t>(kSides + 1);
    for (size_t r = 0; r < rings.size(); ++r)
    {
        const Ring& ring = rings[r];
        const Ring& behind = rings[r > 0 ? r - 1 : r];
        const Ring& ahead = rings[std::min(r + 1, rings.size() - 1)];
        const float run = std::max(behind.z - ahead.z, 1.0e-5f);
        const float slope = ((ahead.wide + ahead.tall) - (behind.wide + behind.tall)) * 0.5f / run;
        for (int k = 0; k <= kSides; ++k)
        {
            // From its back down each side
            const float a = kTau * (static_cast<float>(k) / static_cast<float>(kSides) + 0.25f);
            const glm::vec3 round{std::cos(a), std::sin(a), 0.0f};
            glm::vec3 normal = glm::normalize(glm::vec3(round.x / std::max(ring.wide, 1e-4f), round.y / std::max(ring.tall, 1e-4f), 0.0f));
            normal.z = slope;
            Vertex(mesh, {round.x * ring.wide + ring.side, round.y * ring.tall + ring.up, ring.z}, normal, uv(r, static_cast<float>(k) / static_cast<float>(kSides), round.y),
                   colour(r, round.y));
        }
    }
    for (uint32_t r = 0; r + 1 < rings.size(); ++r)
    {
        for (uint32_t k = 0; k < static_cast<uint32_t>(kSides); ++k)
        {
            const uint32_t at = first + r * kRow + k;
            mesh.indices.insert(mesh.indices.end(), {at, at + kRow, at + 1, at + 1, at + kRow, at + kRow + 1});
        }
    }
    for (const bool front : {false, true})
    {
        const Ring& ring = front ? rings.back() : rings.front();
        const uint32_t edge = first + (front ? static_cast<uint32_t>(rings.size() - 1) * kRow : 0u);
        const auto tip = static_cast<uint32_t>(mesh.vertices.size());
        const size_t which = front ? rings.size() - 1 : 0;
        Vertex(mesh, {ring.side, ring.up, ring.z + (front ? -0.5f : 0.5f) * std::max(ring.wide, ring.tall)}, {0.0f, 0.0f, front ? -1.0f : 1.0f}, uv(which, 0.5f, 0.0f), colour(which, 0.0f));
        for (uint32_t k = 0; k < static_cast<uint32_t>(kSides); ++k)
        {
            const uint32_t at = edge + k;
            if (front)
            {
                mesh.indices.insert(mesh.indices.end(), {tip, at + 1, at});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {tip, at, at + 1});
            }
        }
    }
}

struct Plumage
{
    glm::vec3 dark{0.2f};
    glm::vec3 light{0.6f};
    glm::vec3 tips{0.1f};
    glm::vec3 bill{0.1f};
    float broad = 0.0f; // its wings: 0 long and pointed, 1 broad and square
    float bar = 0.0f;   // barred across, or a pale stripe on them
};

// A bird, `span` across its wings, forward down -z
MeshData BirdShape(float span, float flap, float lag, float fold, const Plumage& plumage)
{
    MeshData mesh;
    const float L = span * 0.42f;
    const float r = span * 0.058f;
    const std::vector<Ring> rings{{0.5f * L, r * 0.22f, r * 0.16f, r * 0.12f},  {0.34f * L, r * 0.62f, r * 0.5f, 0.05f * r},
                                  {0.14f * L, r * 0.95f, r * 0.86f, 0.0f},       {-0.08f * L, r * 1.04f, r * 1.0f, -0.05f * r},
                                  {-0.24f * L, r * 0.84f, r * 0.84f, 0.06f * r}, {-0.34f * L, r * 0.56f, r * 0.58f, 0.26f * r},
                                  {-0.43f * L, r * 0.55f, r * 0.56f, 0.38f * r}, {-0.5f * L, r * 0.34f, r * 0.36f, 0.32f * r}};
    Body(
        mesh, rings,
        [&](size_t ring, float round, float) { return On(kCoat, round, 1.0f - static_cast<float>(ring) / static_cast<float>(rings.size() - 1)); },
        [&](size_t ring, float up)
        {
            // Dark over, light under and at the head of a pale one
            const float over = glm::smoothstep(-0.3f, 0.35f, up);
            const float head = ring >= 6 ? 0.6f * glm::smoothstep(0.4f, 0.8f, glm::length(plumage.light)) : 0.0f;
            return glm::mix(plumage.light, plumage.dark, over * (1.0f - head));
        });
    // Its bill, down at the end, and its eyes
    const glm::vec3 face{0.0f, 0.27f * r, -0.5f * L};
    const float bill = r * (1.1f - 0.35f * plumage.broad);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& p : {glm::vec3(-0.2f * r, 0.0f, 0.0f), glm::vec3(0.0f, 0.24f * r, 0.0f), glm::vec3(0.2f * r, 0.0f, 0.0f), glm::vec3(0.0f, -0.16f * r, 0.0f), glm::vec3(0.0f, -0.12f * r, -bill)})
    {
        Vertex(mesh, face + p, glm::vec3(p.x, p.y, 0.0f) + glm::vec3(0.0f, 0.02f * r, 0.0f), kPlain, plumage.bill);
    }
    for (uint32_t k = 0; k < 4; ++k)
    {
        mesh.indices.insert(mesh.indices.end(), {base + 4, base + (k + 1) % 4, base + k});
    }
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 eye{side * 0.53f * r, 0.5f * r, -0.44f * L};
        const auto at = static_cast<uint32_t>(mesh.vertices.size());
        for (int k = 0; k < 4; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 4.0f;
            Vertex(mesh, eye + glm::vec3(0.0f, std::cos(a), std::sin(a)) * (0.12f * r), {side, 0.3f, 0.0f}, kPlain, glm::vec3(0.012f));
        }
        mesh.indices.insert(mesh.indices.end(), {at, at + 1, at + 2, at, at + 2, at + 3});
    }
    // Its tail, spread as it slows
    const float spread = (0.75f + 0.35f * std::abs(flap)) * (1.0f - 0.5f * fold) * (1.0f + 0.35f * plumage.broad);
    Sheet(
        mesh, 2, 2,
        [&](float u, float v) { return glm::vec3((u - 0.5f) * r * 5.2f * spread, r * (0.16f - 0.25f * std::abs(u - 0.5f)), 0.42f * L + v * L * 0.5f); }, kTail,
        [&](float, float v) { return glm::mix(plumage.dark, plumage.bar > 0.0f ? plumage.tips : plumage.light, 0.65f * v); });
    // Its wings: the arm goes with the beat, the hand after it
    const float reach = span * 0.5f * (1.0f - 0.62f * fold);
    const float chord = span * glm::mix(0.17f, 0.25f, plumage.broad);
    for (const float side : {-1.0f, 1.0f})
    {
        std::array<glm::vec2, 11> line{};
        const float step = reach / 10.0f;
        for (size_t k = 1; k < line.size(); ++k)
        {
            const float s = static_cast<float>(k) / 10.0f;
            const float angle = glm::mix(flap, flap * 0.45f + lag * 1.15f, glm::smoothstep(0.3f, 0.85f, s));
            line[k] = line[k - 1] + glm::vec2(std::cos(angle), std::sin(angle)) * step;
        }
        const auto point = [&](float u, float v)
        {
            const float at = std::clamp(u, 0.0f, 1.0f) * 10.0f;
            const size_t k = std::min(static_cast<size_t>(at), size_t{9});
            const glm::vec2 out = glm::mix(line[k], line[k + 1], at - static_cast<float>(k));
            const float wide = chord * glm::mix(glm::mix(1.0f, 0.3f, glm::smoothstep(0.45f, 1.0f, u)), glm::mix(1.0f, 0.82f, u * u), plumage.broad);
            // Its front edge forward to the wrist and back again
            const float front = -0.55f * chord - span * 0.05f * std::sin(std::min(u / 0.45f, 1.0f) * glm::half_pi<float>()) +
                                span * (0.16f * (1.0f - 0.6f * plumage.broad) + 0.35f * fold) * glm::smoothstep(0.4f, 1.0f, u);
            const float camber = std::sin(glm::pi<float>() * std::pow(v, 0.6f)) * wide * 0.1f;
            return glm::vec3(side * (r * 0.55f + out.x), r * 0.4f + out.y + camber, front + wide * v);
        };
        const auto colour = [&](float u, float v)
        {
            glm::vec3 c = glm::mix(plumage.dark, plumage.tips, glm::smoothstep(0.72f, 0.92f, u) * glm::smoothstep(0.1f, 0.4f, v));
            if (plumage.bar > 0.0f)
            {
                c = glm::mix(c, plumage.light, plumage.bar * glm::smoothstep(0.3f, 0.6f, v) * (0.5f + 0.5f * std::cos(v * 20.0f)));
            }
            return c;
        };
        Sheet(mesh, 6, 3, point, kWing, colour);
    }
    return mesh;
}

// The shapes of fish there are: deep and forked, long and thin, tall and flat
struct FishBuild
{
    float tall;
    float wide;
    float tail;
    float fin;
    int bars;
};
constexpr std::array<FishBuild, 3> kFishBuilds{FishBuild{0.15f, 0.07f, 0.17f, 0.12f, 0}, FishBuild{0.085f, 0.055f, 0.12f, 0.07f, 0}, FishBuild{0.24f, 0.055f, 0.16f, 0.13f, 4}};

// A fish one metre long, forward down -z
MeshData FishShape(int kind, const glm::vec3& dark, const glm::vec3& light)
{
    MeshData mesh;
    const FishBuild& build = kFishBuilds[static_cast<size_t>(kind)];
    constexpr std::array<glm::vec3, 9> kLine{glm::vec3(0.36f, 0.2f, 0.17f), glm::vec3(0.27f, 0.32f, 0.36f), glm::vec3(0.14f, 0.62f, 0.72f),
                                             glm::vec3(0.0f, 0.9f, 0.95f),  glm::vec3(-0.13f, 1.0f, 1.0f),  glm::vec3(-0.25f, 0.98f, 0.9f),
                                             glm::vec3(-0.35f, 0.84f, 0.7f), glm::vec3(-0.43f, 0.56f, 0.44f), glm::vec3(-0.485f, 0.24f, 0.17f)};
    std::vector<Ring> rings;
    for (const glm::vec3& at : kLine)
    {
        rings.push_back({at.x, build.wide * at.y, build.tall * at.z, 0.0f, 0.0f});
    }
    const auto paint = [&](float z, float up)
    {
        glm::vec3 c = glm::mix(light, dark, glm::smoothstep(-0.25f, 0.6f, up));
        if (build.bars > 0)
        {
            c = glm::mix(c, dark * 0.5f, 0.8f * glm::smoothstep(0.35f, 0.75f, std::sin((z + 0.5f) * kTau * static_cast<float>(build.bars))));
        }
        return c;
    };
    Body(
        mesh, rings, [&](size_t ring, float, float up) { return On(kFlank, std::clamp((rings[ring].z + 0.5f) / 0.88f, 0.0f, 1.0f), 0.5f - 0.5f * up); },
        [&](size_t ring, float up) { return paint(rings[ring].z, up); });
    const glm::vec3 fins = glm::mix(dark, light, 0.35f);
    const auto of = [&](const glm::vec3& c) { return [c](float, float) { return c; }; };
    // Its tail, then a fin along its back and under it, and one each side
    Sheet(mesh, 3, 2, [&](float u, float v) { return glm::vec3(0.0f, (0.5f - v) * 2.0f * build.tail, 0.34f + 0.2f * u); }, kTailFin, of(fins));
    Sheet(mesh, 3, 1, [&](float u, float v) { return glm::vec3(0.0f, build.tall * (0.96f - 0.5f * u * u) - 0.012f + build.fin * (1.0f - v), -0.2f + 0.44f * u); }, kFin, of(fins));
    Sheet(mesh, 2, 1, [&](float u, float v) { return glm::vec3(0.0f, -build.tall * (0.8f - 0.35f * u) + 0.01f - build.fin * 0.7f * (1.0f - v), 0.06f + 0.2f * u); }, kFin, of(fins));
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 root{side * build.wide * 0.9f, -build.tall * 0.25f, -0.2f};
        Sheet(mesh, 2, 1, [&](float u, float v) { return root + glm::vec3(side * 0.07f * (1.0f - v), -0.05f * (1.0f - v) - 0.03f * u, 0.05f * (1.0f - v) + 0.1f * u); }, kFin, of(fins));
    }
    return mesh;
}

// Each bird's shape has as many vertices however it is posed
void Place(std::vector<MeshVertex>& out, size_t at, const MeshData& shape, const glm::mat4& placed, AABB& bounds)
{
    const glm::mat3 turn(placed);
    for (size_t k = 0; k < shape.vertices.size() && at + k < out.size(); ++k)
    {
        MeshVertex vertex = shape.vertices[k];
        vertex.position = glm::vec3(placed * glm::vec4(vertex.position, 1.0f));
        vertex.normal = glm::normalize(turn * vertex.normal);
        bounds.Expand(vertex.position);
        out[at + k] = vertex;
    }
}

float ToLine(const glm::vec3& p, const glm::vec3& from, const glm::vec3& to, glm::vec3& at)
{
    const glm::vec3 along = to - from;
    const float t = std::clamp(glm::dot(p - from, along) / std::max(glm::dot(along, along), 1.0e-4f), 0.0f, 1.0f);
    at = from + along * t;
    return glm::distance(p, at);
}

void Hide(std::vector<MeshVertex>& out, size_t at, size_t count, const glm::vec3& where)
{
    for (size_t k = 0; k < count && at + k < out.size(); ++k)
    {
        out[at + k].position = where;
    }
}

} // namespace

void Wildlife::Build(Scene& scene, MeshLibrary& meshes, const Setup& setup)
{
    Forget();
    m_setup = setup;
    SeededRandom random((static_cast<uint64_t>(setup.seed) << 11) ^ 0xB1D5F15Dull);
    const std::string& b = setup.biome;
    const float chance = !setup.air ? 0.0f
                         : b == "jungle" || b == "oceanic" ? 0.9f
                         : b == "temperate" ? 0.85f
                         : b == "rocky" ? 0.5f
                         : b == "desert" ? 0.4f
                         : b == "toxic" ? 0.25f
                                        : 0.0f;
    if (random.Unit() < chance)
    {
        const int flocks = 1 + static_cast<int>(random.Unit() * 2.6f);
        for (int f = 0; f < flocks; ++f)
        {
            Flock flock;
            const float pick = random.Unit();
            // Gulls over the sea and the shore
            if (setup.water && (b == "oceanic" || pick < 0.35f))
            {
                flock.kind = Kind::Gull;
            }
            else if (b == "desert" || b == "rocky")
            {
                flock.kind = pick < 0.5f ? Kind::Hawk : Kind::Crow;
            }
            else
            {
                flock.kind = pick < 0.4f ? Kind::Finch : pick < 0.8f ? Kind::Crow : Kind::Hawk;
            }
            int count = 1;
            switch (flock.kind)
            {
            case Kind::Gull:
                count = 6 + static_cast<int>(random.Unit() * 9.0f);
                flock.wingspan = random.Range(1.1f, 1.4f);
                flock.height = random.Range(20.0f, 45.0f);
                flock.radius = random.Range(60.0f, 120.0f);
                flock.speed = 9.0f;
                flock.spread = 14.0f;
                flock.dark = {0.42f, 0.44f, 0.47f};
                flock.light = {0.86f, 0.86f, 0.84f};
                break;
            case Kind::Crow:
                count = 4 + static_cast<int>(random.Unit() * 7.0f);
                flock.wingspan = random.Range(0.8f, 1.0f);
                flock.height = random.Range(14.0f, 35.0f);
                flock.radius = random.Range(40.0f, 90.0f);
                flock.speed = 10.0f;
                flock.spread = 9.0f;
                flock.dark = {0.04f, 0.04f, 0.05f};
                flock.light = {0.08f, 0.08f, 0.09f};
                break;
            case Kind::Finch:
                count = 10 + static_cast<int>(random.Unit() * 11.0f);
                flock.wingspan = random.Range(0.22f, 0.28f);
                flock.height = random.Range(6.0f, 14.0f);
                flock.radius = random.Range(20.0f, 40.0f);
                flock.speed = 8.0f;
                flock.spread = 3.5f;
                flock.dark = {0.3f, 0.22f, 0.15f};
                flock.light = {0.62f, 0.55f, 0.45f};
                break;
            case Kind::Hawk:
                count = random.Unit() < 0.7f ? 1 : 2;
                flock.wingspan = random.Range(1.6f, 2.0f);
                flock.height = random.Range(60.0f, 110.0f);
                flock.radius = random.Range(70.0f, 140.0f);
                flock.speed = 7.0f;
                flock.spread = 30.0f;
                flock.dark = {0.24f, 0.16f, 0.1f};
                flock.light = {0.6f, 0.5f, 0.38f};
                break;
            }
            const float angle = random.Range(0.0f, glm::two_pi<float>());
            flock.home = setup.middle + glm::vec2(std::cos(angle), std::sin(angle)) * (setup.size * random.Range(0.0f, 0.4f));
            flock.phase = random.Range(0.0f, glm::two_pi<float>()) * (random.Unit() < 0.5f ? 1.0f : -1.0f);
            for (int k = 0; k < count; ++k)
            {
                Bird bird;
                bird.offset = {random.Range(-1.0f, 1.0f), random.Range(-0.35f, 0.35f), random.Range(-1.0f, 1.0f)};
                bird.beat = random.Range(0.0f, glm::two_pi<float>());
                bird.burst = {random.Range(-1.0f, 1.0f), random.Range(-0.1f, 0.8f), random.Range(-1.0f, 1.0f)};
                bird.late = random.Range(0.0f, 0.35f);
                flock.birds.push_back(bird);
            }
            m_birdCount += count;
            m_flocks.push_back(std::move(flock));
        }
    }
    if (m_birdCount > 0)
    {
        MeshData all;
        for (const Flock& flock : m_flocks)
        {
            for (size_t k = 0; k < flock.birds.size(); ++k)
            {
                all.Append(BirdShape(flock.wingspan, 0.0f, 0.0f, 0.0f, Plumage{}), glm::mat4(1.0f));
            }
        }
        m_birdVertices = all.vertices;
        m_birdMesh = meshes.CreateDynamic(all, "wildlife_birds_" + std::to_string(setup.seed));
        m_birdEntity = scene.CreateMeshEntity("wildlife_birds", Transform{}, m_birdMesh, Coat());
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_birdEntity))
        {
            renderer->castsShadow = false;
            renderer->farVisible = true;
            // Spread over the whole site, its box's middle anywhere
            renderer->ignoresHiddenRegions = true;
        }
    }
    if (setup.water)
    {
        MeshData all;
        for (int k = 0; k < kMostFish; ++k)
        {
            all.Append(FishShape(0, glm::vec3(0.2f), glm::vec3(0.7f)), glm::mat4(1.0f));
        }
        m_fishVertices = all.vertices;
        m_fishMesh = meshes.CreateDynamic(all, "wildlife_fish_" + std::to_string(setup.seed));
        Material scales = Coat();
        scales.roughness = 0.38f;
        m_fishEntity = scene.CreateMeshEntity("wildlife_fish", Transform{}, m_fishMesh, scales);
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_fishEntity))
        {
            renderer->castsShadow = false;
            renderer->farVisible = true;
            renderer->ignoresHiddenRegions = true;
        }
    }
}

void Wildlife::Forget()
{
    m_birdEntity = Entity{};
    m_fishEntity = Entity{};
    m_birdMesh = MeshHandle{};
    m_fishMesh = MeshHandle{};
    m_setup = Setup{};
    m_flocks.clear();
    m_birdCount = 0;
    m_birdVertices.clear();
    m_fishVertices.clear();
    m_schools.clear();
    m_struck.clear();
}

Material Wildlife::Coat()
{
    Material coat = Material::Diffuse(glm::vec3(1.0f), 0.85f);
    coat.baseColorTexture = Surfaces::Card("wildlife");
    coat.cutout = coat.baseColorTexture.IsValid();
    coat.still = true;
    coat.weathering = 0.0f;
    return coat;
}

std::vector<Wildlife::Struck> Wildlife::TakeStruck()
{
    return std::exchange(m_struck, {});
}

std::vector<glm::vec3> Wildlife::BirdsOf(size_t flock) const
{
    std::vector<glm::vec3> out;
    for (const Bird& bird : m_flocks[flock].birds)
    {
        out.push_back(bird.at);
    }
    return out;
}

std::optional<Wildlife::Caller> Wildlife::CallFrom(size_t flock, float pick) const
{
    if (!m_out || flock >= m_flocks.size() || m_flocks[flock].kind == Kind::Hawk || m_flocks[flock].birds.empty())
    {
        return std::nullopt;
    }
    const Flock& in = m_flocks[flock];
    const Bird& bird = in.birds[std::min(static_cast<size_t>(pick * static_cast<float>(in.birds.size())), in.birds.size() - 1)];
    if (bird.shot)
    {
        return std::nullopt;
    }
    return Caller{in.kind == Kind::Gull ? "Wildlife/gull" : in.kind == Kind::Crow ? "Wildlife/crow" : "Wildlife/finch", bird.at, in.scare};
}

std::vector<glm::vec3> Wildlife::FishOf(size_t school) const
{
    std::vector<glm::vec3> out;
    for (const Swimmer& fish : m_schools[school].fish)
    {
        out.push_back(fish.at);
    }
    return out;
}

std::vector<Entity> Wildlife::Entities() const
{
    std::vector<Entity> out;
    for (const Entity entity : {m_birdEntity, m_fishEntity})
    {
        if (entity.IsValid())
        {
            out.push_back(entity);
        }
    }
    return out;
}

std::vector<MeshHandle> Wildlife::Meshes() const
{
    std::vector<MeshHandle> out;
    for (const MeshHandle mesh : {m_birdMesh, m_fishMesh})
    {
        if (mesh.IsValid())
        {
            out.push_back(mesh);
        }
    }
    return out;
}

std::string Wildlife::Describe() const
{
    static const char* const kNames[] = {"gulls", "crows", "finches", "hawks"};
    std::string line;
    for (const Flock& flock : m_flocks)
    {
        line += (line.empty() ? "" : ", ") + std::to_string(flock.birds.size()) + " " + kNames[static_cast<size_t>(flock.kind)];
    }
    if (m_setup.water)
    {
        line += line.empty() ? "fish" : ", fish";
    }
    return line.empty() ? "none" : line;
}

namespace
{
// Each kind of bird's feathers
Plumage Feathers(int kind, const glm::vec3& dark, const glm::vec3& light)
{
    Plumage plumage;
    plumage.dark = dark;
    plumage.light = light;
    switch (kind)
    {
    case 0: // gull
        plumage.tips = {0.05f, 0.05f, 0.055f};
        plumage.bill = {0.62f, 0.42f, 0.08f};
        plumage.broad = 0.1f;
        break;
    case 1: // crow
        plumage.tips = dark;
        plumage.bill = {0.03f, 0.03f, 0.035f};
        plumage.broad = 0.65f;
        break;
    case 2: // finch
        plumage.tips = dark * 0.55f;
        plumage.bill = {0.28f, 0.22f, 0.16f};
        plumage.broad = 0.45f;
        plumage.bar = 0.35f;
        break;
    default: // hawk
        plumage.tips = dark * 0.45f;
        plumage.bill = {0.09f, 0.08f, 0.07f};
        plumage.broad = 1.0f;
        plumage.bar = 0.3f;
        break;
    }
    return plumage;
}

struct Livery
{
    glm::vec3 dark;
    glm::vec3 light;
};
constexpr std::array<Livery, 5> kLiveries{Livery{{0.1f, 0.17f, 0.24f}, {0.74f, 0.78f, 0.8f}}, Livery{{0.2f, 0.21f, 0.11f}, {0.66f, 0.62f, 0.44f}},
                                          Livery{{0.32f, 0.12f, 0.07f}, {0.74f, 0.5f, 0.38f}}, Livery{{0.09f, 0.1f, 0.11f}, {0.5f, 0.53f, 0.55f}},
                                          Livery{{0.3f, 0.26f, 0.1f}, {0.8f, 0.74f, 0.5f}}};
} // namespace

std::vector<std::pair<std::string, MeshData>> Wildlife::Shapes()
{
    std::vector<std::pair<std::string, MeshData>> out;
    out.emplace_back("gull", BirdShape(1.3f, 0.15f, 0.05f, 0.0f, Feathers(0, {0.42f, 0.44f, 0.47f}, {0.86f, 0.86f, 0.84f})));
    out.emplace_back("crow", BirdShape(0.9f, 0.15f, 0.05f, 0.0f, Feathers(1, {0.04f, 0.04f, 0.05f}, {0.08f, 0.08f, 0.09f})));
    out.emplace_back("finch", BirdShape(0.26f, 0.15f, 0.05f, 0.0f, Feathers(2, {0.3f, 0.22f, 0.15f}, {0.62f, 0.55f, 0.45f})));
    out.emplace_back("hawk", BirdShape(1.8f, 0.15f, 0.05f, 0.0f, Feathers(3, {0.24f, 0.16f, 0.1f}, {0.6f, 0.5f, 0.38f})));
    for (int kind = 0; kind < static_cast<int>(kFishBuilds.size()); ++kind)
    {
        const Livery& livery = kLiveries[static_cast<size_t>(kind)];
        MeshData fish;
        fish.Append(FishShape(kind, livery.dark, livery.light), glm::scale(glm::mat4(1.0f), glm::vec3(0.5f)));
        out.emplace_back("fish " + std::to_string(kind + 1), std::move(fish));
    }
    return out;
}

void Wildlife::Update(Scene& scene, MeshLibrary& meshes, double clock, float dt, const glm::vec3& eye, float daylight, float storm,
                      const std::vector<Shot>& shots, const std::vector<glm::vec4>& threats)
{
    (void)scene;
    ++m_frame;
    if (m_birdMesh.IsValid())
    {
        UpdateBirds(meshes, clock, dt, daylight, storm, shots);
    }
    if (m_fishMesh.IsValid())
    {
        UpdateFish(meshes, std::min(dt, 0.1f), eye, shots, threats);
    }
}

// Out by day and not in a storm
void Wildlife::UpdateBirds(MeshLibrary& meshes, double clock, float dt, float daylight, float storm, const std::vector<Shot>& shots)
{
    const bool out = daylight > 0.15f && storm < 0.6f;
    const bool seen = out && m_out && !m_centres.empty();
    m_out = out;
    m_centres.clear();
    // Each bird's shape made after, on several threads
    struct Posed
    {
        float span;
        float flap;
        float lag;
        float fold;
        size_t plumage;
        glm::vec3 at;
        glm::quat turn;
        bool shown;
    };
    std::vector<Posed> posed;
    std::vector<Plumage> plumages;
    for (Flock& flock : m_flocks)
    {
        plumages.push_back(Feathers(static_cast<int>(flock.kind), flock.dark, flock.light));
        for (const Shot& shot : shots)
        {
            if (!seen)
            {
                break;
            }
            for (Bird& bird : flock.birds)
            {
                glm::vec3 hit{0.0f};
                if (!bird.shot && ToLine(bird.at, shot.from, shot.to, hit) < flock.wingspan * 0.16f + 0.05f)
                {
                    const glm::vec3 way = glm::normalize(shot.to - shot.from + glm::vec3(1.0e-5f, 0.0f, 0.0f));
                    bird.shot = true;
                    bird.velocity += way * 4.0f;
                    bird.spin = glm::vec3(bird.burst.z, bird.burst.x, bird.burst.y) * 9.0f;
                    m_struck.push_back({bird.at, way, glm::mix(flock.dark, flock.light, 0.4f), flock.wingspan, false});
                }
            }
            // Heard from far off, and worse going by them
            glm::vec3 passes{0.0f};
            const float near = ToLine(flock.centre, shot.from, shot.to, passes);
            if (glm::distance(shot.from, flock.centre) < 190.0f || near < 30.0f)
            {
                glm::vec3 away = flock.centre - (near < 30.0f ? passes : shot.from);
                away.y = 0.0f;
                away = glm::length(away) > 1.0f ? glm::normalize(away) : flock.fledWay;
                if (flock.fled < 0.05f)
                {
                    flock.fledWay = away;
                }
                flock.away = away;
                flock.scare = 1.0f;
            }
        }
        flock.scare = std::max(flock.scare - dt / 30.0f, 0.0f);
        // Off as fast as they can fly, then drifting back over a while
        const float wanted = glm::smoothstep(0.0f, 0.5f, flock.scare);
        const float pull = wanted > flock.fled ? 0.85f : 0.22f;
        const float step = std::min(dt, 0.1f);
        flock.fledSpeed += ((wanted - flock.fled) * pull * pull - flock.fledSpeed * 2.0f * pull) * step;
        flock.fled = std::clamp(flock.fled + flock.fledSpeed * step, 0.0f, 1.0f);
        flock.fledWay = glm::normalize(glm::mix(flock.fledWay, flock.away, 1.0f - std::exp(-dt * 0.8f)) + glm::vec3(1e-5f, 0.0f, 0.0f));
        const float scared = flock.fled;
        const float panic = glm::smoothstep(0.55f, 1.0f, flock.scare);
        // Round its own circle, drifting about the site, a little up and down
        const double way = flock.phase < 0.0f ? -1.0 : 1.0;
        const double turnRate = static_cast<double>(flock.speed / flock.radius) * way;
        const glm::vec2 drift = flock.home + glm::vec2(Wave(clock, 0.004, flock.phase), Wave(clock, 0.003, flock.phase * 1.7 + 1.5707963)) * (m_setup.size * 0.25f);
        const auto centreAt = [&](double when)
        {
            glm::vec3 c{drift.x + Wave(when, turnRate, flock.phase + 1.5707963) * flock.radius, 0.0f, drift.y + Wave(when, turnRate, flock.phase) * flock.radius};
            // Over the land's rise and fall, not every bump of it
            float ground = 0.0f;
            if (m_setup.top)
            {
                for (const glm::vec2& off : {glm::vec2(0.0f), glm::vec2(14.0f, 0.0f), glm::vec2(-14.0f, 0.0f), glm::vec2(0.0f, 14.0f), glm::vec2(0.0f, -14.0f)})
                {
                    ground += 0.2f * m_setup.top(c.x + off.x, c.z + off.y);
                }
            }
            c.y = ground + flock.height + 5.0f * Wave(when, 0.05, flock.phase);
            return c;
        };
        const glm::vec3 circling = centreAt(clock);
        flock.centre = circling + flock.fledWay * (80.0f * scared) + glm::vec3(0.0f, 22.0f * scared, 0.0f);
        m_centres.push_back(flock.centre);
        glm::vec3 going = (centreAt(clock + 0.5) - circling) / 0.5f + flock.fledWay * (80.0f * flock.fledSpeed);
        const glm::vec3 level{going.x, 0.0f, going.z};
        const glm::vec3 heading = glm::length(level) > 1e-3f ? glm::normalize(level) : glm::vec3(0.0f, 0.0f, -1.0f);
        const float wantedYaw = std::atan2(-heading.x, -heading.z);
        const float over = std::remainder(wantedYaw - flock.yaw, kTau);
        flock.yaw += seen ? std::clamp(over, -0.8f * step, 0.8f * step) : over;
        const glm::quat facing = glm::angleAxis(flock.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        for (size_t k = 0; k < flock.birds.size(); ++k)
        {
            Bird& bird = flock.birds[k];
            const double i = static_cast<double>(k);
            float flap = 0.0f;
            float lag = 0.0f;
            float fold = 0.0f;
            glm::quat turn = facing;
            if (bird.shot)
            {
                float surface = 0.0f;
                const float floor = m_setup.ground ? m_setup.ground(bird.at.x, bird.at.z) : 0.0f;
                if (!bird.down)
                {
                    bird.velocity += glm::vec3(0.0f, -9.8f, 0.0f) * step - bird.velocity * (0.7f * step);
                    bird.at += bird.velocity * step;
                    bird.turn = glm::normalize(glm::quat(0.0f, bird.spin.x * step * 0.5f, bird.spin.y * step * 0.5f, bird.spin.z * step * 0.5f) * bird.turn + bird.turn);
                    const bool wet = m_setup.depth && m_setup.depth(bird.at, surface) > 0.05f;
                    if (wet || bird.at.y < floor + flock.wingspan * 0.05f)
                    {
                        // Down, on its side or its back
                        bird.down = true;
                        bird.at.y = wet ? surface : floor + flock.wingspan * 0.045f;
                        const float roll = bird.burst.x > 0.0f ? 2.7f : 0.4f;
                        bird.turn = glm::angleAxis(bird.beat, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(roll, glm::vec3(0.0f, 0.0f, 1.0f));
                    }
                }
                turn = bird.turn;
                flap = bird.down ? 0.05f : 0.9f;
                lag = bird.down ? -0.1f : 1.2f;
                fold = bird.down ? 0.45f : 0.3f;
            }
            else
            {
                const glm::vec3 wander{Wave(clock, 0.3, i * 1.3), 0.5f * Wave(clock, 0.4, i * 2.1), Wave(clock, 0.35, i * 0.7 + 1.5707963)};
                const float loose = std::clamp((scared - bird.late * 0.3f) / (1.0f - bird.late * 0.3f), 0.0f, 1.0f);
                const glm::vec3 offset = (bird.offset + wander * 0.3f) * (flock.spread * (1.0f + 0.8f * loose)) + bird.burst * (flock.spread * 1.6f * loose);
                glm::vec3 now = flock.centre + facing * offset;
                if (m_setup.top)
                {
                    now.y = std::max(now.y, m_setup.top(now.x, now.z) + 1.5f);
                }
                bird.velocity = seen && dt > 1.0e-4f ? glm::mix(bird.velocity, glm::clamp((now - bird.at) / dt, glm::vec3(-40.0f), glm::vec3(40.0f)), 0.2f) : going;
                bird.at = now;
                const auto beat = [&](double rate, float& arm, float& hand)
                {
                    arm = Wave(clock, rate, bird.beat);
                    hand = Wave(clock, rate, bird.beat - 0.9);
                };
                float arm = 0.0f;
                float hand = 0.0f;
                float glide = 0.0f; // held out still, gulls and hawks as much as beating
                float strength = 0.6f;
                switch (flock.kind)
                {
                case Kind::Gull:
                    beat(6.0, arm, hand);
                    glide = (1.0f - glm::smoothstep(0.2f, 0.7f, Wave(clock, 0.3, bird.beat))) * (1.0f - panic);
                    break;
                case Kind::Crow: beat(7.5, arm, hand); break;
                case Kind::Finch:
                {
                    beat(18.0, arm, hand);
                    const float shut = glm::smoothstep(0.15f, 0.4f, -Wave(clock, 2.2, bird.beat)) * (1.0f - panic);
                    fold = 0.9f * shut;
                    glide = shut;
                    strength = 0.75f;
                    break;
                }
                case Kind::Hawk:
                    beat(4.4, arm, hand);
                    glide = 1.0f - std::max(panic, glm::smoothstep(0.86f, 0.97f, Wave(clock, 0.21, bird.beat)));
                    strength = 0.5f;
                    break;
                }
                const float held = flock.kind == Kind::Hawk ? 0.17f : 0.09f;
                flap = glm::mix(0.08f + strength * arm, held + 0.02f * Wave(clock, 0.9, bird.beat), glide);
                lag = glm::mix(strength * hand, held * 0.6f, glide);
                // Banked into its turn, its body level with the way it goes
                const float bank = -0.3f * static_cast<float>(way) * (1.0f - scared) - 0.25f * wander.x;
                const float climb = std::clamp(going.y / std::max(glm::length(going), 1.0f), -0.4f, 0.4f);
                turn = facing * glm::angleAxis(0.12f * wander.z, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(climb + 0.08f, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(bank, glm::vec3(0.0f, 0.0f, -1.0f));
                bird.turn = turn;
            }
            posed.push_back({flock.wingspan, flap, lag, fold, plumages.size() - 1, bird.at, turn, out || bird.shot});
        }
    }
    if (posed.empty())
    {
        return;
    }
    // Every bird has as many corners as the next
    const size_t each = m_birdVertices.size() / posed.size();
    constexpr size_t kAtOnce = 6;
    const size_t jobs = (posed.size() + kAtOnce - 1) / kAtOnce;
    std::vector<AABB> boxes(jobs);
    Workers::Get().Run(static_cast<int>(jobs), [&](int job)
    {
        const size_t first = static_cast<size_t>(job) * kAtOnce;
        AABB& box = boxes[static_cast<size_t>(job)];
        for (size_t k = first; k < std::min(first + kAtOnce, posed.size()); ++k)
        {
            const Posed& bird = posed[k];
            if (!bird.shown)
            {
                Hide(m_birdVertices, k * each, each, bird.at + glm::vec3(0.0f, -1000.0f, 0.0f));
                box.Expand(bird.at);
                continue;
            }
            const glm::mat4 placed = glm::translate(glm::mat4(1.0f), bird.at) * glm::mat4_cast(bird.turn);
            Place(m_birdVertices, k * each, BirdShape(bird.span, bird.flap, bird.lag, bird.fold, plumages[bird.plumage]), placed, box);
        }
    });
    AABB bounds;
    for (const AABB& box : boxes)
    {
        bounds.Expand(box.min);
        bounds.Expand(box.max);
    }
    meshes.UpdateDynamic(m_birdMesh, m_birdVertices, bounds);
}

// Schools come to be where they can't yet be seen, and once there stay until nobody could see them go
void Wildlife::MakeSchools(const glm::vec3& eye)
{
    std::erase_if(m_schools, [&](const School& school) { return glm::distance(school.home, eye) > kFishFar; });
    int there = 0;
    for (const School& school : m_schools)
    {
        there += static_cast<int>(school.fish.size());
    }
    const glm::ivec3 middle = glm::ivec3(glm::floor(eye / kFishCell));
    std::vector<std::pair<float, glm::ivec3>> near;
    for (int z = -3; z <= 3; ++z)
    {
        for (int y = -2; y <= 2; ++y)
        {
            for (int x = -3; x <= 3; ++x)
            {
                const glm::ivec3 cell = middle + glm::ivec3(x, y, z);
                if (Hash(cell.x, cell.y, cell.z, 1u) > 0.36f || std::any_of(m_schools.begin(), m_schools.end(), [&](const School& school) { return school.cell == cell; }))
                {
                    continue;
                }
                const glm::vec3 home = (glm::vec3(cell) + glm::vec3(Hash(cell.x, cell.y, cell.z, 2u), Hash(cell.x, cell.y, cell.z, 3u), Hash(cell.x, cell.y, cell.z, 4u))) * kFishCell;
                if (const float off = glm::distance(home, eye); off < kFishNear)
                {
                    near.emplace_back(off, cell);
                }
            }
        }
    }
    std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [off, cell] : near)
    {
        const auto roll = [&, at = cell](uint32_t salt) { return Hash(at.x, at.y, at.z, salt); };
        const int count = 8 + static_cast<int>(roll(10u) * 12.0f);
        if (there + count > kMostFish)
        {
            break;
        }
        School school;
        school.cell = cell;
        school.home = (glm::vec3(cell) + glm::vec3(roll(2u), roll(3u), roll(4u))) * kFishCell;
        school.radius = 2.0f + 3.5f * roll(7u);
        // All the way round it open water
        bool open = true;
        for (int k = 0; k < 9 && open; ++k)
        {
            const float a = kTau * static_cast<float>(k) / 8.0f;
            const glm::vec3 p = school.home + (k < 8 ? glm::vec3(std::cos(a), 0.0f, std::sin(a)) * (school.radius + 1.2f) : glm::vec3(0.0f));
            const float depth = m_setup.depth ? m_setup.depth(p, school.surface) : 0.0f;
            const float floor = m_setup.ground ? m_setup.ground(p.x, p.z) : p.y - 10.0f;
            open = depth >= 1.5f && p.y > floor + 0.9f;
        }
        // Most of them well down, where the water is deep
        const float depth = school.surface - school.home.y;
        const float column = m_setup.ground ? school.surface - m_setup.ground(school.home.x, school.home.z) : depth + 10.0f;
        if (!open || depth < std::min(6.0f, column * 0.4f) || depth < column * 0.7f * roll(13u))
        {
            continue;
        }
        school.speed = 0.5f + 0.6f * roll(8u);
        school.speed *= roll(9u) < 0.5f ? 1.0f : -1.0f;
        school.along = kTau * roll(11u);
        school.kind = static_cast<int>(roll(12u) * 2.999f);
        const Livery& livery = kLiveries[static_cast<size_t>(roll(6u) * 4.999f)];
        school.dark = livery.dark;
        school.light = livery.light;
        const float size = 0.2f + 0.4f * roll(5u);
        for (int f = 0; f < count; ++f)
        {
            const auto own = static_cast<uint32_t>(f) * 7919u + 23u;
            Swimmer fish;
            const float share = std::cbrt(roll(own));
            const float a = kTau * roll(own + 1u);
            const float up = 2.0f * roll(own + 2u) - 1.0f;
            const float flat = std::sqrt(1.0f - up * up);
            const float wide = size * (1.3f + 0.16f * static_cast<float>(count));
            fish.slot = glm::vec3(std::cos(a) * flat * 0.6f, up * 0.4f, std::sin(a) * flat) * (share * wide);
            fish.size = size * (0.8f + 0.4f * roll(own + 3u));
            fish.beat = kTau * roll(own + 4u);
            fish.at = school.home + glm::vec3(std::cos(school.along) * school.radius, 0.0f, std::sin(school.along) * school.radius) + fish.slot;
            school.fish.push_back(fish);
        }
        there += count;
        m_schools.push_back(std::move(school));
    }
}

glm::vec3 Wildlife::FishWay(const glm::vec3& velocity, const glm::vec3& was)
{
    constexpr float kSteepest = 0.24f;
    glm::vec3 flat{velocity.x, 0.0f, velocity.z};
    const float along = glm::length(flat);
    if (along < 0.12f)
    {
        // Straight up or down, it keeps the way it had
        flat = glm::vec3(was.x, 0.0f, was.z);
    }
    flat = glm::dot(flat, flat) > 1.0e-6f ? glm::normalize(flat) : glm::vec3(0.0f, 0.0f, -1.0f);
    return glm::normalize(flat + glm::vec3(0.0f, std::clamp(velocity.y / std::max(along, 0.4f), -kSteepest, kSteepest), 0.0f));
}

void Wildlife::UpdateFish(MeshLibrary& meshes, float dt, const glm::vec3& eye, const std::vector<Shot>& shots, const std::vector<glm::vec4>& threats)
{
    MakeSchools(eye);
    AABB bounds;
    size_t at = 0;
    const size_t each = m_fishVertices.size() / static_cast<size_t>(kMostFish);
    for (School& school : m_schools)
    {
        float worst = 0.0f;
        for (const Swimmer& fish : school.fish)
        {
            worst = std::max(worst, fish.dead < 0.0f ? fish.fear : 0.0f);
        }
        // Round its own winding way
        school.along += school.speed / school.radius * (1.0f + 1.5f * worst) * dt;
        const auto leads = [&](float along)
        {
            return school.home + glm::vec3(std::cos(along) * school.radius, 0.45f * std::sin(along * 0.7f + school.radius), std::sin(along) * school.radius * (0.75f + 0.2f * std::sin(along * 0.5f)));
        };
        const glm::vec3 lead = leads(school.along);
        const glm::vec3 going = (leads(school.along + 0.02f) - lead) / 0.02f * (school.speed / school.radius);
        const glm::vec3 ahead = glm::normalize(glm::vec3(going.x, 0.0f, going.z) + glm::vec3(0.0f, 0.0f, 1.0e-4f));
        const glm::vec3 right{-ahead.z, 0.0f, ahead.x};
        const MeshData rest = FishShape(school.kind, school.dark, school.light);
        for (size_t f = 0; f < school.fish.size(); ++f)
        {
            Swimmer& fish = school.fish[f];
            if ((m_frame + static_cast<int>(f)) % 6 == 0 || fish.floor < -1.0e8f)
            {
                fish.floor = m_setup.ground ? m_setup.ground(fish.at.x, fish.at.z) : -1.0e8f;
            }
            const float top = school.surface - fish.size * 0.4f;
            // Alive, it keeps down from the surface
            const float under = school.surface - std::max(fish.size * 0.4f, std::min(3.5f, (school.surface - fish.floor) * 0.3f));
            float roll = 0.0f;
            if (fish.dead < 0.0f)
            {
                for (const Shot& shot : shots)
                {
                    glm::vec3 passes{0.0f};
                    const float off = ToLine(fish.at, shot.from, shot.to, passes);
                    if (off < fish.size * 0.22f + 0.04f)
                    {
                        const glm::vec3 way = glm::normalize(shot.to - shot.from + glm::vec3(1.0e-5f, 0.0f, 0.0f));
                        fish.dead = 0.0f;
                        fish.velocity += way * 1.5f;
                        m_struck.push_back({fish.at, way, school.light, fish.size, true});
                    }
                    else if (off < 7.0f)
                    {
                        fish.fear = 1.0f;
                        fish.velocity += (fish.at - passes) / std::max(off, 0.2f) * (4.5f * (1.0f - off / 7.0f));
                    }
                    else if (glm::distance(shot.from, fish.at) < 25.0f)
                    {
                        fish.fear = std::max(fish.fear, 0.5f);
                    }
                }
                glm::vec3 wanted = lead + right * fish.slot.x + glm::vec3(0.0f, fish.slot.y, 0.0f) + ahead * fish.slot.z;
                wanted += glm::vec3(std::sin(fish.beat * 0.06f), 0.5f * std::sin(fish.beat * 0.047f + 1.0f), std::cos(fish.beat * 0.053f)) * (fish.size * 0.5f);
                glm::vec3 push{0.0f};
                for (const glm::vec4& threat : threats)
                {
                    const glm::vec3 off = fish.at - glm::vec3(threat);
                    const float near = glm::length(off);
                    if (near < threat.w && near > 1.0e-3f)
                    {
                        const float share = 1.0f - near / threat.w;
                        push += off / near * (share * 5.0f);
                        fish.fear = std::max(fish.fear, share);
                    }
                }
                const float cruise = std::abs(school.speed);
                glm::vec3 want = going + (wanted - fish.at) * 0.8f;
                const float most = cruise * (1.8f + 5.0f * fish.fear) + 0.3f;
                if (const float fast = glm::length(want); fast > most)
                {
                    want *= most / fast;
                }
                // Away to the side more than up
                push.y *= 0.3f;
                want += push;
                want.y -= std::max(fish.at.y - under, 0.0f) * 1.5f;
                want.y = fish.at.y > under - 0.5f ? std::min(want.y, 0.0f) : want.y;
                fish.velocity += (want - fish.velocity) * (1.0f - std::exp(-dt * (1.8f + 3.0f * fish.fear)));
                fish.fear = std::max(fish.fear - dt / 4.0f, 0.0f);
            }
            else
            {
                // Over onto its back and slowly up
                fish.dead += dt;
                fish.velocity += (glm::vec3(0.0f, fish.at.y < top ? 0.16f : 0.0f, 0.0f) - fish.velocity) * (1.0f - std::exp(-dt * 1.1f));
                roll = glm::pi<float>() * glm::smoothstep(0.3f, 3.5f, fish.dead);
            }
            fish.at += fish.velocity * dt;
            fish.at.y = std::min(std::max(fish.at.y, fish.floor + 0.25f + fish.size * 0.2f), std::max(top, fish.floor + 0.3f));
            const float fast = glm::length(fish.velocity);
            if (fish.dead < 0.0f && fast > 0.05f)
            {
                const glm::vec3 to = FishWay(fish.velocity, fish.way);
                fish.way = glm::normalize(glm::mix(fish.way, to, 1.0f - std::exp(-dt * (4.0f + 6.0f * fish.fear))) + right * 1.0e-4f);
            }
            fish.beat += dt * (fish.dead < 0.0f ? 5.0f + 7.0f * std::min(fast, 3.5f) : 0.0f);
            const float off = glm::distance(fish.at, eye);
            // Smaller at the end of where they can be made out, to nothing at it
            const float shown = fish.size * (1.0f - glm::smoothstep(kFishNear * 0.8f, kFishNear, off));
            if (shown <= 0.002f)
            {
                Hide(m_fishVertices, at, each, eye + glm::vec3(0.0f, -500.0f, 0.0f));
                at += each;
                continue;
            }
            const float yaw = std::atan2(-fish.way.x, -fish.way.z);
            const float pitch = std::asin(std::clamp(fish.way.y, -1.0f, 1.0f));
            const glm::mat4 placed = glm::translate(glm::mat4(1.0f), fish.at) *
                                     glm::mat4_cast(glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(pitch, glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(roll, glm::vec3(0.0f, 0.0f, 1.0f))) *
                                     glm::scale(glm::mat4(1.0f), glm::vec3(shown));
            const glm::mat3 turn(placed);
            const float swing = fish.dead < 0.0f ? 0.05f + 0.03f * std::min(fast, 2.0f) : 0.02f;
            for (size_t k = 0; k < rest.vertices.size() && at + k < m_fishVertices.size(); ++k)
            {
                MeshVertex vertex = rest.vertices[k];
                // Bent in a wave running back along it, most at its tail
                const float back = std::clamp(vertex.position.z + 0.5f, 0.0f, 1.1f);
                const float phase = fish.beat - back * 4.0f;
                vertex.position.x += std::sin(phase) * swing * (0.15f + back * back * 1.6f);
                vertex.normal.z -= vertex.normal.x * std::cos(phase) * swing * back * 4.0f;
                vertex.position = glm::vec3(placed * glm::vec4(vertex.position, 1.0f));
                vertex.normal = glm::normalize(turn * vertex.normal);
                m_fishVertices[at + k] = vertex;
            }
            bounds.Expand(fish.at + glm::vec3(1.0f));
            bounds.Expand(fish.at - glm::vec3(1.0f));
            at += each;
        }
    }
    // The rest of its room folded away out of sight, under the eye
    Hide(m_fishVertices, at, m_fishVertices.size() - at, eye + glm::vec3(0.0f, -500.0f, 0.0f));
    bounds.Expand(eye);
    meshes.UpdateDynamic(m_fishMesh, m_fishVertices, bounds);
}

} // namespace pred
