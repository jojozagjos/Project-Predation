#include "Game/World/SeaFloor.h"

#include "Engine/Core/Background.h"
#include "Game/World/Surfaces.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <map>
#include <random>
#include <utility>

namespace pred::SeaFloor
{
namespace
{
constexpr float kTau = 6.2831853f;
constexpr float kCell = 40.0f;
// How far over a stalk of kelp bends at most, by its height, and how far its leaves reach from it
constexpr float kKelpBend = 0.2f;
constexpr float kLeaves = 1.0f;

struct Dice
{
    std::mt19937 engine;
    float Range(float low, float high) { return low + (high - low) * (static_cast<float>(engine() >> 8) / 16777216.0f); }
    int Of(int count) { return static_cast<int>(engine() % static_cast<uint32_t>(count)); }
};

uint32_t Paint(const glm::vec3& c)
{
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(c.r) | (byte(c.g) << 8) | (byte(c.b) << 16) | (0xffu << 24);
}

// Rings of points joined into a skin, each ring about its own middle; the last closed over
struct Ring
{
    glm::vec3 middle{0.0f};
    glm::vec3 way{0.0f, 1.0f, 0.0f};
    float radius = 0.0f;
    uint32_t colour = 0xffffffffu;
};

void Skin(MeshData& mesh, const std::vector<Ring>& rings, int sides)
{
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (size_t r = 0; r < rings.size(); ++r)
    {
        const Ring& ring = rings[r];
        const glm::vec3 side = glm::normalize(glm::cross(ring.way, std::abs(ring.way.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f)));
        const glm::vec3 other = glm::cross(ring.way, side);
        // Leaning with the skin's slope
        const Ring& before = rings[r > 0 ? r - 1 : r];
        const Ring& after = rings[r + 1 < rings.size() ? r + 1 : r];
        const float run = glm::dot(after.middle - before.middle, ring.way);
        const float widening = after.radius - before.radius;
        for (int s = 0; s <= sides; ++s)
        {
            const float a = kTau * static_cast<float>(s) / static_cast<float>(sides);
            const glm::vec3 out = side * std::cos(a) + other * std::sin(a);
            MeshVertex vertex;
            vertex.position = ring.middle + out * ring.radius;
            const glm::vec3 lean = out * run - ring.way * widening;
            vertex.normal = glm::length(lean) > 1.0e-5f ? glm::normalize(lean) : ring.way;
            vertex.uv = {static_cast<float>(s) / static_cast<float>(sides), static_cast<float>(r) / static_cast<float>(rings.size())};
            vertex.color = ring.colour;
            mesh.vertices.push_back(vertex);
        }
    }
    const auto across = static_cast<uint32_t>(sides + 1);
    for (uint32_t r = 0; r + 1 < rings.size(); ++r)
    {
        for (uint32_t s = 0; s < static_cast<uint32_t>(sides); ++s)
        {
            const uint32_t a = first + r * across + s;
            const uint32_t b = a + across;
            mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
}

void Branch(MeshData& mesh, Dice& dice, const glm::vec3& from, const glm::vec3& way, float length, float thick, int depth, const glm::vec3& colour)
{
    const glm::vec3 bent = glm::normalize(way + glm::vec3(dice.Range(-0.25f, 0.25f), 0.12f, dice.Range(-0.25f, 0.25f)));
    const glm::vec3 middle = from + way * (length * 0.5f);
    const glm::vec3 end = middle + bent * (length * 0.5f);
    const uint32_t body = Paint(colour);
    const uint32_t tip = Paint(glm::mix(colour, glm::vec3(0.86f, 0.82f, 0.74f), depth == 0 ? 0.65f : 0.12f));
    std::vector<Ring> rings{{from, way, thick, body}, {middle, way, thick * 0.86f, body}, {end, bent, thick * 0.7f, tip}};
    if (depth == 0)
    {
        rings.erase(rings.begin() + 1);
        rings.push_back({end + bent * thick * 0.6f, bent, thick * 0.05f, tip});
    }
    Skin(mesh, rings, 5);
    if (depth == 0)
    {
        return;
    }
    const int forks = 2 + dice.Of(2);
    const float start = dice.Range(0.0f, kTau);
    for (int i = 0; i < forks; ++i)
    {
        const float a = start + kTau * static_cast<float>(i) / static_cast<float>(forks) + dice.Range(-0.4f, 0.4f);
        const glm::vec3 out = glm::normalize(bent + glm::vec3(std::cos(a), 0.15f, std::sin(a)) * dice.Range(0.5f, 0.9f));
        Branch(mesh, dice, end - bent * thick * 0.4f, out, length * dice.Range(0.6f, 0.85f), thick * 0.7f, depth - 1, colour);
    }
}

// A branching coral
void Staghorn(MeshData& mesh, Dice& dice, const glm::vec3& at, const glm::vec3& colour)
{
    const int stems = 3 + dice.Of(3);
    const float size = dice.Range(0.14f, 0.27f);
    for (int i = 0; i < stems; ++i)
    {
        const float a = kTau * static_cast<float>(i) / static_cast<float>(stems) + dice.Range(-0.4f, 0.4f);
        const glm::vec3 way = glm::normalize(glm::vec3(std::cos(a) * 0.7f, 1.0f, std::sin(a) * 0.7f));
        Branch(mesh, dice, at - glm::vec3(0.0f, 0.06f, 0.0f), way, size, size * 0.14f, 2, colour);
    }
}

// Flat plates one over another on a short stalk
void Table(MeshData& mesh, Dice& dice, const glm::vec3& at, const glm::vec3& colour)
{
    const int plates = 1 + dice.Of(3);
    float up = -0.1f;
    for (int i = 0; i < plates; ++i)
    {
        const float wide = dice.Range(0.35f, 0.8f) * (1.0f - 0.18f * static_cast<float>(i));
        const float rise = dice.Range(0.2f, 0.34f);
        const glm::vec3 foot = at + glm::vec3(0.0f, up, 0.0f);
        const glm::vec3 way = glm::normalize(glm::vec3(dice.Range(-0.14f, 0.14f), 1.0f, dice.Range(-0.14f, 0.14f)));
        const uint32_t dark = Paint(colour * 0.55f);
        const uint32_t lit = Paint(colour);
        const uint32_t rim = Paint(glm::mix(colour, glm::vec3(0.88f, 0.85f, 0.78f), 0.5f));
        const auto first = mesh.vertices.size();
        Skin(mesh,
             {{foot, way, 0.09f, dark}, {foot + way * rise * 0.6f, way, 0.07f, dark}, {foot + way * rise * 0.92f, way, wide * 0.62f, dark},
              {foot + way * rise, way, wide, rim}, {foot + way * (rise + 0.025f), way, wide * 0.97f, rim}, {foot + way * (rise + 0.012f), way, wide * 0.5f, lit},
              {foot + way * rise, way, 0.01f, lit}},
             40);
        // Its rim not round
        const float lobes = static_cast<float>(3 + dice.Of(4));
        const float turn = dice.Range(0.0f, kTau);
        for (size_t v = first; v < mesh.vertices.size(); ++v)
        {
            glm::vec3& p = mesh.vertices[v].position;
            const glm::vec3 off = p - foot;
            const float a = std::atan2(off.z, off.x);
            const float far = std::min(glm::length(glm::vec2(off.x, off.z)) / wide, 1.0f);
            const float swell = 1.0f + far * (0.14f * std::sin(a * lobes + turn) + 0.035f * std::sin(a * (lobes * 2.0f + 1.0f)));
            p.x = foot.x + off.x * swell;
            p.z = foot.z + off.z * swell;
        }
        up += rise * 0.75f;
    }
}

// A round head, its face folded; how wide it is
float Boulder(MeshData& mesh, Dice& dice, const glm::vec3& at, const glm::vec3& colour)
{
    const float size = dice.Range(0.22f, 0.6f);
    const float squat = dice.Range(0.6f, 0.85f);
    const float turn = dice.Range(0.0f, 50.0f);
    const int rows = 9;
    const int sides = 18;
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (int r = 0; r <= rows; ++r)
    {
        const float tilt = glm::pi<float>() * 0.62f * static_cast<float>(r) / static_cast<float>(rows);
        for (int s = 0; s <= sides; ++s)
        {
            const float a = kTau * static_cast<float>(s % sides) / static_cast<float>(sides);
            const glm::vec3 out{std::sin(tilt) * std::cos(a), std::cos(tilt), std::sin(tilt) * std::sin(a)};
            const float fold = std::sin(out.x * 17.0f + 2.4f * std::sin(out.z * 9.0f + turn)) * std::cos(out.y * 13.0f + 2.0f * std::sin(out.x * 7.0f + turn));
            MeshVertex vertex;
            // Lumped, no two sides alike
            const float lump = std::sin(out.x * 3.1f + turn) * std::sin(out.z * 2.7f + turn * 1.7f) + 0.5f * std::sin(out.y * 4.0f + out.x * 2.0f + turn);
            vertex.position = at + out * glm::vec3(1.0f, squat, 1.0f) * (size * (1.0f + 0.012f * fold + 0.09f * lump));
            vertex.normal = glm::normalize(out / glm::vec3(1.0f, squat, 1.0f));
            vertex.uv = {static_cast<float>(s) / static_cast<float>(sides), static_cast<float>(r) / static_cast<float>(rows)};
            vertex.color = Paint(colour * (0.88f + 0.12f * fold));
            mesh.vertices.push_back(vertex);
        }
    }
    const auto across = static_cast<uint32_t>(sides + 1);
    for (uint32_t r = 0; r < static_cast<uint32_t>(rows); ++r)
    {
        for (uint32_t s = 0; s < static_cast<uint32_t>(sides); ++s)
        {
            const uint32_t a = first + r * across + s;
            const uint32_t b = a + across;
            mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
    return size;
}

// Open tubes standing together
void Sponge(MeshData& mesh, Dice& dice, const glm::vec3& at, const glm::vec3& colour)
{
    const int tubes = 4 + dice.Of(6);
    for (int i = 0; i < tubes; ++i)
    {
        const float a = dice.Range(0.0f, kTau);
        const float off = dice.Range(0.02f, 0.2f);
        const glm::vec3 foot = at + glm::vec3(std::cos(a) * off, -0.08f, std::sin(a) * off);
        const glm::vec3 way = glm::normalize(glm::vec3(std::cos(a) * off * 1.3f, 1.0f, std::sin(a) * off * 1.3f));
        const float tall = dice.Range(0.2f, 0.62f);
        const float wide = dice.Range(0.03f, 0.06f);
        const uint32_t low = Paint(colour * 0.7f);
        const uint32_t high = Paint(colour);
        const uint32_t dark = Paint(colour * 0.12f);
        Skin(mesh,
             {{foot, way, wide * 0.7f, low}, {foot + way * tall * 0.5f, way, wide * 0.9f, high}, {foot + way * tall * 0.94f, way, wide * 1.12f, high},
              {foot + way * tall, way, wide * 1.0f, high}, {foot + way * tall * 0.97f, way, wide * 0.72f, dark}, {foot + way * tall * 0.75f, way, wide * 0.1f, dark}},
             8);
    }
}

void Urchin(MeshData& mesh, Dice& dice, const glm::vec3& at)
{
    const float size = dice.Range(0.04f, 0.075f);
    const uint32_t colour = Paint(glm::vec3(0.07f, 0.05f, 0.08f));
    const uint32_t tip = Paint(glm::vec3(0.2f, 0.14f, 0.2f));
    for (int i = 0; i < 34; ++i)
    {
        // Evenly over it
        const float y = 1.0f - 1.35f * (static_cast<float>(i) + 0.5f) / 34.0f;
        const float a = 2.3999632f * static_cast<float>(i);
        const float flat = std::sqrt(std::max(1.0f - y * y, 0.0f));
        const glm::vec3 way = glm::normalize(glm::vec3(std::cos(a) * flat, y, std::sin(a) * flat) + glm::vec3(dice.Range(-0.12f, 0.12f)));
        const glm::vec3 from = at + glm::vec3(0.0f, size * 0.5f, 0.0f);
        Skin(mesh, {{from, way, size * 0.3f, colour}, {from + way * size * 0.6f, way, 0.0035f, colour}, {from + way * size * dice.Range(2.0f, 2.8f), way, 0.0005f, tip}}, 4);
    }
}

// The four pictures on the weed's sheet, side by side
constexpr float kPicture = 0.25f;

// A strip of card up from its foot along a line, one of the sheet's pictures on it
template <typename Line>
void Card(MeshData& mesh, int picture, int steps, const Line& line, const glm::vec3& across, float half, const glm::vec3& low, const glm::vec3& high)
{
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (int k = 0; k <= steps; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(steps);
        const glm::vec3 centre = line(t);
        const glm::vec3 along = line(std::min(t + 0.05f, 1.0f)) - line(std::max(t - 0.05f, 0.0f));
        const glm::vec3 facing = glm::cross(across, along);
        for (const float side : {-1.0f, 1.0f})
        {
            MeshVertex vertex;
            vertex.position = centre + across * (half * side);
            vertex.normal = glm::length(facing) > 1.0e-7f ? glm::normalize(facing) : glm::vec3(0.0f, 1.0f, 0.0f);
            vertex.uv = {(static_cast<float>(picture) + 0.5f + side * 0.49f) * kPicture, 1.0f - t * 0.995f};
            vertex.color = Paint(glm::mix(low, high, t));
            mesh.vertices.push_back(vertex);
        }
    }
    for (uint32_t k = 0; k < static_cast<uint32_t>(steps); ++k)
    {
        const uint32_t v = first + k * 2;
        mesh.indices.insert(mesh.indices.end(), {v, v + 1, v + 2, v + 1, v + 3, v + 2});
    }
}

// A tuft of grass, bent over with the water
void Tuft(MeshData& mesh, Dice& dice, const glm::vec3& at, float tall, float lean, const glm::vec3& colour)
{
    const glm::vec3 over{std::cos(lean), 0.0f, std::sin(lean)};
    const float start = dice.Range(0.0f, kTau);
    for (int card = 0; card < 3; ++card)
    {
        const float a = start + glm::pi<float>() * static_cast<float>(card) / 3.0f + dice.Range(-0.2f, 0.2f);
        const float up = tall * dice.Range(0.85f, 1.15f);
        const float bend = up * dice.Range(0.12f, 0.4f);
        const glm::vec3 foot = at + glm::vec3(dice.Range(-0.06f, 0.06f), -0.03f, dice.Range(-0.06f, 0.06f));
        Card(
            mesh, 1 + dice.Of(2), 2, [&](float t) { return foot + glm::vec3(0.0f, up * (t - 0.12f * t * t), 0.0f) + over * (bend * t * t); }, {std::cos(a), 0.0f, std::sin(a)}, up * 0.3f,
            colour * 0.55f, colour * 1.15f);
    }
}

// A branching frond standing up: red weed, or a sea fan across the water's way
void Frond(MeshData& mesh, Dice& dice, const glm::vec3& at, float tall, float lean, bool fan, const glm::vec3& colour)
{
    const int cards = fan ? 1 + dice.Of(2) : 3;
    const glm::vec3 over{std::cos(lean), 0.0f, std::sin(lean)};
    for (int card = 0; card < cards; ++card)
    {
        const float a = lean + glm::half_pi<float>() + (fan ? dice.Range(-0.25f, 0.25f) : glm::pi<float>() * static_cast<float>(card) / 3.0f);
        const float up = tall * dice.Range(0.8f, 1.1f);
        const float bend = up * (fan ? 0.06f : dice.Range(0.1f, 0.3f));
        const glm::vec3 foot = at + over * (fan ? 0.08f * static_cast<float>(card) : 0.0f) - glm::vec3(0.0f, 0.03f, 0.0f);
        Card(
            mesh, 3, 2, [&](float t) { return foot + glm::vec3(0.0f, up * t, 0.0f) + over * (bend * t * t); }, {std::cos(a), 0.0f, std::sin(a)}, up * 0.52f, colour * 0.7f, colour * 1.1f);
    }
}

// Five arms laid over what is under it
void Starfish(MeshData& mesh, Dice& dice, const glm::vec3& at, const glm::vec3& colour)
{
    const float size = dice.Range(0.07f, 0.15f);
    const float turn = dice.Range(0.0f, kTau);
    constexpr int kRound = 40;
    constexpr int kOut = 5;
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    const auto point = [&](float a, float t)
    {
        const float arm = std::pow(0.5f + 0.5f * std::cos(a * 5.0f), 2.2f);
        const float reach = size * (0.3f + 0.7f * arm);
        const float curl = 0.25f * std::sin(turn * 3.0f) * t * t;
        const float high = size * 0.24f * std::pow(std::max(1.0f - t * t, 0.0f), 0.6f) * (0.55f + 0.45f * arm);
        return glm::vec3(std::cos(a + turn + curl) * reach * t, high, std::sin(a + turn + curl) * reach * t);
    };
    for (int r = 0; r <= kOut; ++r)
    {
        for (int k = 0; k <= kRound; ++k)
        {
            const float a = kTau * static_cast<float>(k) / static_cast<float>(kRound);
            const float t = static_cast<float>(r) / static_cast<float>(kOut);
            const glm::vec3 out = point(a, std::min(t + 0.05f, 1.0f)) - point(a, std::max(t - 0.05f, 0.0f));
            const glm::vec3 around = point(a + 0.05f, std::max(t, 0.05f)) - point(a - 0.05f, std::max(t, 0.05f));
            const glm::vec3 normal = glm::cross(around, out);
            MeshVertex vertex;
            vertex.position = at + point(a, t);
            vertex.normal = glm::length(normal) > 1.0e-9f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
            vertex.color = Paint(colour * (1.1f - 0.35f * t));
            mesh.vertices.push_back(vertex);
        }
    }
    const auto across = static_cast<uint32_t>(kRound + 1);
    for (uint32_t r = 0; r < static_cast<uint32_t>(kOut); ++r)
    {
        for (uint32_t k = 0; k < static_cast<uint32_t>(kRound); ++k)
        {
            const uint32_t v = first + r * across + k;
            mesh.indices.insert(mesh.indices.end(), {v, v + 1, v + across, v + 1, v + across + 1, v + across});
        }
    }
}

// A leaf off a stalk of kelp: long, rippled at its edges, hanging over
void Leaf(MeshData& mesh, Dice& dice, const glm::vec3& from, const glm::vec3& out, float length, float wide, const glm::vec3& colour)
{
    const glm::vec3 flat = glm::normalize(glm::cross(out, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float twist = dice.Range(-0.7f, 0.7f);
    const glm::vec3 across = glm::normalize(flat * std::cos(twist) + glm::vec3(0.0f, std::sin(twist), 0.0f));
    const float droop = dice.Range(-0.5f, 0.35f);
    Card(
        mesh, 0, 4, [&](float t) { return from + out * (length * t) + glm::vec3(0.0f, length * (0.55f * t - (0.55f - droop) * t * t), 0.0f); }, across, wide, colour * 0.8f, colour * 1.15f);
}

// A stalk of kelp up through the water, leaves all the way
void Kelp(MeshData& mesh, Dice& dice, const glm::vec3& at, float tall, float lean, const glm::vec3& colour)
{
    const glm::vec3 over{std::cos(lean), 0.0f, std::sin(lean)};
    const float bend = dice.Range(0.08f, kKelpBend) * tall;
    const float sway = dice.Range(0.0f, kTau);
    const auto stalk = [&](float t)
    {
        return at + glm::vec3(0.0f, tall * t - 0.1f, 0.0f) + over * (bend * t * t) + glm::vec3(std::sin(t * 5.0f + sway), 0.0f, std::cos(t * 4.0f + sway)) * (0.12f * t);
    };
    const int lengths = std::max(4, static_cast<int>(tall / 0.7f));
    std::vector<Ring> rings;
    for (int k = 0; k <= lengths; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(lengths);
        rings.push_back({stalk(t), glm::normalize(stalk(t + 0.02f) - stalk(t)), glm::mix(0.016f, 0.005f, t), Paint(colour * 0.6f)});
    }
    const size_t bare = mesh.vertices.size();
    Skin(mesh, rings, 5);
    // The stalk on the leaf's own rib
    for (size_t v = bare; v < mesh.vertices.size(); ++v)
    {
        mesh.vertices[v].uv = {0.5f * kPicture, 0.94f};
    }
    const int leaves = static_cast<int>(tall / 0.17f);
    for (int i = 0; i < leaves; ++i)
    {
        const float t = 0.12f + 0.88f * (static_cast<float>(i) + 0.5f) / static_cast<float>(leaves);
        const float a = lean + (i % 2 == 0 ? 0.9f : -0.9f) + dice.Range(-0.9f, 0.9f);
        Leaf(mesh, dice, stalk(t), {std::cos(a), 0.0f, std::sin(a)}, dice.Range(0.4f, 0.75f) * (1.15f - 0.45f * t), dice.Range(0.07f, 0.12f), colour * dice.Range(0.85f, 1.15f));
    }
}

} // namespace

namespace
{
using Cells = std::map<std::pair<int, int>, Cell>;

constexpr std::array<glm::vec3, 6> kCorals{glm::vec3(0.62f, 0.36f, 0.3f), glm::vec3(0.6f, 0.47f, 0.24f), glm::vec3(0.44f, 0.33f, 0.46f),
                                           glm::vec3(0.6f, 0.55f, 0.46f), glm::vec3(0.36f, 0.44f, 0.3f),  glm::vec3(0.56f, 0.24f, 0.18f)};

MeshData& In(Cell& cell, Stuff stuff)
{
    return cell.meshes[static_cast<size_t>(stuff)];
}

// One lot of what grows, from its own dice, so that several can be grown at once
struct Bed
{
    const Ground& ground;
    Dice dice;
    float current = 0.0f; // the way the water goes
    Cells cells;

    Cell& At(const glm::vec2& at)
    {
        const std::pair<int, int> key{static_cast<int>(std::floor(at.x / kCell)), static_cast<int>(std::floor(at.y / kCell))};
        Cell& cell = cells[key];
        cell.at = {static_cast<float>(key.first) * kCell, 0.0f, static_cast<float>(key.second) * kCell};
        return cell;
    }

    // Whether something `tall` may stand there, and where its foot is
    bool Stand(const glm::vec2& at, float tall, glm::vec3& foot, float reach = 0.6f) const
    {
        if (!ground.clear(at, reach))
        {
            return false;
        }
        foot = {at.x, ground.height(at.x, at.y), at.y};
        const float slope = std::abs(ground.height(at.x + 0.5f, at.y) - foot.y) + std::abs(ground.height(at.x, at.y + 0.5f) - foot.y);
        return ground.surface - foot.y > tall + 1.0f && slope < 0.9f;
    }

    glm::vec2 Within(const glm::vec2& middle, float reach)
    {
        const float a = dice.Range(0.0f, kTau);
        return middle + glm::vec2(std::cos(a), std::sin(a)) * (reach * std::sqrt(dice.Range(0.0f, 1.0f)));
    }

    // Mostly round what stands on the floor, where anybody goes
    glm::vec2 Anywhere()
    {
        if (ground.round.empty() || dice.Range(0.0f, 1.0f) < 0.25f)
        {
            return ground.middle + glm::vec2(dice.Range(-1.0f, 1.0f), dice.Range(-1.0f, 1.0f)) * ground.reach;
        }
        const glm::vec3& near = ground.round[static_cast<size_t>(dice.Of(static_cast<int>(ground.round.size())))];
        const float a = dice.Range(0.0f, kTau);
        return glm::vec2(near.x, near.y) + glm::vec2(std::cos(a), std::sin(a)) * (near.z * dice.Range(0.5f, 1.0f) + dice.Range(0.0f, 1.0f) * dice.Range(0.0f, 45.0f));
    }

    void Meadows(int patches)
    {
        for (int patch = 0; patch < patches; ++patch)
        {
            const glm::vec2 middle = Anywhere();
            const float reach = dice.Range(1.8f, 5.0f);
            const float tall = dice.Range(0.35f, 0.95f);
            const glm::vec3 green = glm::mix(glm::vec3(0.24f, 0.42f, 0.15f), glm::vec3(0.45f, 0.48f, 0.18f), dice.Range(0.0f, 1.0f));
            const int tufts = static_cast<int>(reach * reach * 3.4f);
            for (int t = 0; t < tufts; ++t)
            {
                const glm::vec2 tuft = Within(middle, reach);
                glm::vec3 foot{0.0f};
                if (!Stand(tuft, tall, foot))
                {
                    continue;
                }
                Cell& cell = At(tuft);
                const float sparse = 1.0f - 0.55f * glm::distance(tuft, middle) / reach;
                Tuft(In(cell, Stuff::Weed), dice, foot - cell.at, tall * sparse * dice.Range(0.7f, 1.2f), current + dice.Range(-0.5f, 0.5f), green * dice.Range(0.8f, 1.2f));
            }
        }
    }

    void KelpStands(int stands)
    {
        for (int patch = 0; patch < stands; ++patch)
        {
            const glm::vec2 middle = Anywhere();
            const float reach = dice.Range(2.0f, 6.5f);
            const int stalks = 3 + static_cast<int>(reach * dice.Range(1.0f, 2.6f));
            for (int i = 0; i < stalks; ++i)
            {
                const glm::vec2 at = Within(middle, reach);
                glm::vec3 foot{0.0f};
                if (!Stand(at, 3.0f, foot, kLeaves))
                {
                    continue;
                }
                const float tall = std::min(dice.Range(3.0f, 9.0f), ground.surface - foot.y - 1.2f);
                const float lean = current + dice.Range(-0.3f, 0.3f);
                // Nor leaning into anything
                const glm::vec2 over = glm::vec2(std::cos(lean), std::sin(lean)) * (kKelpBend * tall);
                if (!ground.clear(at + over * 0.5f, kLeaves) || !ground.clear(at + over, kLeaves))
                {
                    continue;
                }
                Cell& cell = At(at);
                Kelp(In(cell, Stuff::Weed), dice, foot - cell.at, tall, lean, glm::vec3(0.52f, 0.45f, 0.15f) * dice.Range(0.75f, 1.15f));
            }
        }
    }

    // Corals and sponges grown together, and one here and there on its own
    void Reefs(int reefs, int alone)
    {
        const auto any = [&] { return kCorals[static_cast<size_t>(dice.Of(static_cast<int>(kCorals.size())))]; };
        const auto grow = [&](const glm::vec2& at, const glm::vec3& colour)
        {
            glm::vec3 foot{0.0f};
            if (!Stand(at, 1.0f, foot))
            {
                return;
            }
            Cell& cell = At(at);
            const glm::vec3 there = foot - cell.at;
            const float roll = dice.Range(0.0f, 1.0f);
            if (roll < 0.3f)
            {
                Staghorn(In(cell, Stuff::Cups), dice, there, colour);
            }
            else if (roll < 0.45f)
            {
                Table(In(cell, Stuff::Cups), dice, there, colour);
                cell.solid.emplace_back(foot - glm::vec3(0.0f, 0.1f, 0.0f), 0.32f);
            }
            else if (roll < 0.63f)
            {
                cell.solid.emplace_back(foot, Boulder(In(cell, Stuff::Folds), dice, there, colour));
            }
            else if (roll < 0.77f)
            {
                Sponge(In(cell, Stuff::Sponge), dice, there, colour);
            }
            else if (roll < 0.92f)
            {
                const bool fan = dice.Of(2) == 0;
                Frond(In(cell, Stuff::Weed), dice, there, fan ? dice.Range(0.45f, 0.95f) : dice.Range(0.25f, 0.5f), current + dice.Range(-0.3f, 0.3f), fan,
                      fan ? glm::mix(glm::vec3(0.5f, 0.2f, 0.42f), glm::vec3(0.75f, 0.42f, 0.16f), dice.Range(0.0f, 1.0f)) : glm::vec3(0.5f, 0.12f, 0.12f));
            }
            else if (roll < 0.96f)
            {
                Starfish(In(cell, Stuff::Sponge), dice, there, glm::mix(glm::vec3(0.62f, 0.2f, 0.08f), glm::vec3(0.35f, 0.2f, 0.36f), dice.Range(0.0f, 1.0f)));
            }
            else
            {
                Urchin(In(cell, Stuff::Sponge), dice, there);
            }
        };
        for (int reef = 0; reef < reefs; ++reef)
        {
            const glm::vec2 middle = Anywhere();
            const float reach = dice.Range(1.5f, 4.5f);
            const int count = 6 + static_cast<int>(reach * 3.5f);
            const glm::vec3 main = any();
            for (int i = 0; i < count; ++i)
            {
                grow(Within(middle, reach), (dice.Of(3) != 0 ? main : any()) * dice.Range(0.75f, 1.1f));
            }
        }
        for (int i = 0; i < alone; ++i)
        {
            grow(Anywhere(), any() * dice.Range(0.7f, 1.0f));
        }
    }
};

void Join(MeshData& into, MeshData&& from)
{
    if (into.vertices.empty())
    {
        into = std::move(from);
        return;
    }
    const auto base = static_cast<uint32_t>(into.vertices.size());
    into.vertices.insert(into.vertices.end(), from.vertices.begin(), from.vertices.end());
    into.indices.reserve(into.indices.size() + from.indices.size());
    for (const uint32_t index : from.indices)
    {
        into.indices.push_back(base + index);
    }
}

} // namespace

std::vector<Cell> Grow(uint32_t seed, const Ground& ground)
{
    const float share = glm::clamp(ground.reach * ground.reach / 10000.0f, 0.4f, 3.0f);
    const auto some = [&](float count) { return static_cast<int>(count * share); };
    Dice first{std::mt19937(seed ^ 0x5EAF100Du)};
    const float current = first.Range(0.0f, kTau);
    const bool quiet = Background::On();
    std::vector<std::future<Cells>> lots;
    const auto lot = [&](uint32_t which, std::function<void(Bed&)> work)
    {
        lots.push_back(std::async(std::launch::async,
                                  [&ground, seed, which, current, quiet, work = std::move(work)]
                                  {
                                      const Background background(quiet);
                                      Bed bed{ground, Dice{std::mt19937(seed ^ (0x9E3779B9u * which))}, current, {}};
                                      work(bed);
                                      return std::move(bed.cells);
                                  }));
    };
    lot(1, [n = some(55.0f)](Bed& bed) { bed.Meadows(n); });
    lot(2, [n = some(55.0f)](Bed& bed) { bed.Meadows(n); });
    lot(3, [n = some(40.0f)](Bed& bed) { bed.KelpStands(n); });
    lot(4, [n = some(34.0f), m = some(95.0f)](Bed& bed) { bed.Reefs(n, m); });
    lot(5, [n = some(34.0f), m = some(95.0f)](Bed& bed) { bed.Reefs(n, m); });
    Cells all;
    for (std::future<Cells>& each : lots)
    {
        for (auto& [key, cell] : each.get())
        {
            Cell& into = all[key];
            into.at = cell.at;
            for (size_t k = 0; k < kStuffs; ++k)
            {
                Join(into.meshes[k], std::move(cell.meshes[k]));
            }
            into.solid.insert(into.solid.end(), cell.solid.begin(), cell.solid.end());
        }
    }
    std::vector<Cell> grown;
    grown.reserve(all.size());
    for (auto& [key, cell] : all)
    {
        grown.push_back(std::move(cell));
    }
    return grown;
}

Material Look(Stuff stuff)
{
    const Material plain = Material::Diffuse(glm::vec3(0.8f), 0.9f);
    switch (stuff)
    {
    case Stuff::Cups: return Surfaces::Apply(plain, "coral_polyps", 0.22f, 0.2f);
    case Stuff::Folds: return Surfaces::Apply(plain, "coral_brain", 0.3f, 0.2f);
    case Stuff::Sponge: return Surfaces::Apply(plain, "coral_sponge", 0.2f, 0.2f);
    default: break;
    }
    Material weed = Material::Diffuse(glm::vec3(1.0f), 0.6f);
    weed.baseColorTexture = Surfaces::Card("sea_weed");
    weed.cutout = weed.baseColorTexture.IsValid();
    weed.undersea = true;
    weed.weathering = 0.0f;
    return weed;
}

std::vector<std::pair<std::string, Meshes>> Shapes()
{
    std::vector<std::pair<std::string, Meshes>> out;
    Dice dice{std::mt19937(11u)};
    const auto add = [&](const char* name, Stuff stuff, const std::function<void(MeshData&)>& make)
    {
        Meshes meshes;
        make(meshes[static_cast<size_t>(stuff)]);
        out.emplace_back(name, std::move(meshes));
    };
    add("staghorn coral", Stuff::Cups, [&](MeshData& m) { Staghorn(m, dice, {}, kCorals[1]); });
    add("table coral", Stuff::Cups, [&](MeshData& m) { Table(m, dice, {}, kCorals[0]); });
    add("brain coral", Stuff::Folds, [&](MeshData& m) { Boulder(m, dice, {}, kCorals[4]); });
    add("sponge", Stuff::Sponge, [&](MeshData& m) { Sponge(m, dice, {}, kCorals[5]); });
    add("starfish", Stuff::Sponge, [&](MeshData& m) { Starfish(m, dice, {}, {0.62f, 0.2f, 0.08f}); });
    add("urchin", Stuff::Sponge, [&](MeshData& m) { Urchin(m, dice, {}); });
    add("sea grass", Stuff::Weed, [&](MeshData& m) { Tuft(m, dice, {}, 0.8f, 0.4f, {0.3f, 0.44f, 0.16f}); });
    add("red weed", Stuff::Weed, [&](MeshData& m) { Frond(m, dice, {}, 0.45f, 0.4f, false, {0.5f, 0.12f, 0.12f}); });
    add("sea fan", Stuff::Weed, [&](MeshData& m) { Frond(m, dice, {}, 0.9f, 1.4f, true, {0.6f, 0.28f, 0.34f}); });
    add("kelp", Stuff::Weed, [&](MeshData& m) { Kelp(m, dice, {}, 4.0f, 0.3f, {0.52f, 0.45f, 0.15f}); });
    return out;
}

} // namespace pred::SeaFloor
