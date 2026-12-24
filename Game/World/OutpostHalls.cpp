#include "Game/World/OutpostHalls.h"

#include "Game/World/Outpost.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pred
{
namespace OutpostHalls
{
using Outpost::Finish;
using Outpost::Kit;
using Outpost::Random;
using Outpost::kFlood;
using Outpost::kSodium;
using Outpost::kWarm;
using Ground = OutpostGround::Kind;
using Sign = KestrelStation::Sign;

namespace
{
constexpr float kTau = 6.2831853f;
constexpr float kThick = 0.3f;

// Four corners facing `normal`, whichever way round they come
void Face(MeshData& mesh, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, const glm::vec3& normal)
{
    const glm::vec3 n = glm::normalize(normal);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& at : {a, b, c, d})
    {
        mesh.vertices.push_back(MeshVertex{at, n, {0.0f, 0.0f}});
    }
    const bool round = glm::dot(glm::cross(b - a, c - a) + glm::cross(c - a, d - a), n) > 0.0f;
    const auto tri = [&](uint32_t p, uint32_t q, uint32_t r)
    {
        mesh.indices.push_back(base + p);
        mesh.indices.push_back(base + (round ? q : r));
        mesh.indices.push_back(base + (round ? r : q));
    };
    tri(0, 1, 2);
    tri(0, 2, 3);
}

// How high such a line is at u
float Over(const std::vector<glm::vec2>& line, float u)
{
    for (size_t i = 0; i + 1 < line.size(); ++i)
    {
        if (u >= line[i].x && u <= line[i + 1].x && line[i + 1].x > line[i].x)
        {
            return glm::mix(line[i].y, line[i + 1].y, (u - line[i].x) / (line[i + 1].x - line[i].x));
        }
    }
    return u < line.front().x ? line.front().y : line.back().y;
}

// Its outside, `thick` off the inside
std::vector<glm::vec2> Outward(const std::vector<glm::vec2>& under, float thick)
{
    std::vector<glm::vec2> out;
    for (size_t i = 0; i < under.size(); ++i)
    {
        const glm::vec2 before = i > 0 ? glm::normalize(under[i] - under[i - 1]) : glm::normalize(under[1] - under[0]);
        const glm::vec2 after = i + 1 < under.size() ? glm::normalize(under[i + 1] - under[i]) : before;
        const glm::vec2 way = glm::normalize(before + after);
        const glm::vec2 normal{-way.y, way.x};
        const float mitre = 1.0f / std::max(0.4f, glm::dot(normal, glm::vec2(-after.y, after.x)));
        out.push_back(under[i] + normal * thick * mitre);
    }
    return out;
}

} // namespace

MeshData Shell(const std::vector<glm::vec2>& under, float v0, float v1, float thick)
{
    MeshData mesh;
    const std::vector<glm::vec2> over = Outward(under, thick);
    const auto at = [](const glm::vec2& p, float v) { return glm::vec3(p.x, p.y, v); };
    for (size_t i = 0; i + 1 < under.size(); ++i)
    {
        const glm::vec2 way = glm::normalize(under[i + 1] - under[i]);
        const glm::vec3 up{-way.y, way.x, 0.0f};
        // In lengths, for its light to be even
        const int lengths = std::max(1, static_cast<int>(std::round((v1 - v0) / 8.0f)));
        for (int k = 0; k < lengths; ++k)
        {
            const float a = glm::mix(v0, v1, static_cast<float>(k) / static_cast<float>(lengths));
            const float b = glm::mix(v0, v1, static_cast<float>(k + 1) / static_cast<float>(lengths));
            Face(mesh, at(over[i], a), at(over[i + 1], a), at(over[i + 1], b), at(over[i], b), up);
            Face(mesh, at(under[i], a), at(under[i + 1], a), at(under[i + 1], b), at(under[i], b), -up);
        }
        Face(mesh, at(under[i], v0), at(under[i + 1], v0), at(over[i + 1], v0), at(over[i], v0), {0.0f, 0.0f, -1.0f});
        Face(mesh, at(under[i], v1), at(under[i + 1], v1), at(over[i + 1], v1), at(over[i], v1), {0.0f, 0.0f, 1.0f});
    }
    const glm::vec2 first = glm::normalize(under[0] - under[1]);
    const glm::vec2 last = glm::normalize(under.back() - under[under.size() - 2]);
    Face(mesh, at(under.front(), v0), at(over.front(), v0), at(over.front(), v1), at(under.front(), v1), {first.x, first.y, 0.0f});
    Face(mesh, at(under.back(), v0), at(over.back(), v0), at(over.back(), v1), at(under.back(), v1), {last.x, last.y, 0.0f});
    return mesh;
}

MeshData Gable(const std::vector<glm::vec2>& under, float foot, float v0, float v1)
{
    MeshData mesh;
    for (size_t i = 0; i + 1 < under.size(); ++i)
    {
        const glm::vec2 a = under[i];
        const glm::vec2 b = under[i + 1];
        if (b.x - a.x < 0.01f || std::max(a.y, b.y) - foot < 0.01f)
        {
            continue;
        }
        for (const float v : {v0, v1})
        {
            Face(mesh, {a.x, foot, v}, {b.x, foot, v}, {b.x, std::max(b.y, foot), v}, {a.x, std::max(a.y, foot), v}, {0.0f, 0.0f, v == v0 ? -1.0f : 1.0f});
        }
    }
    return mesh;
}

namespace
{
// A pair of doors slid open along the front, on their rail
void SlidDoors(Works& w, float wide, float doorWide, float high)
{
    const float leaf = doorWide * 0.5f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float from = side * (leaf + 0.12f);
        const float to = side * std::min(leaf * 2.0f + 0.12f, wide * 0.5f + leaf * 0.35f);
        const float u0 = std::min(from, to);
        const float u1 = std::max(from, to);
        w.Box(Finish::PanelDark, {u0, 0.06f, -0.17f}, {u1, high + 0.12f, -0.07f});
        w.Box(Finish::Warning, {u0 + 0.05f, 0.5f, -0.185f}, {u1 - 0.05f, 0.8f, -0.165f}, false);
        for (float u = u0 + 0.5f; u < u1 - 0.2f; u += 1.2f)
        {
            w.Box(Finish::Trim, {u - 0.05f, 0.85f, -0.215f}, {u + 0.05f, high, -0.165f}, false);
        }
        // Its wheels on the rail
        for (const float u : {u0 + 0.4f, u1 - 0.4f})
        {
            w.Box(Finish::DarkSteel, {u - 0.12f, high + 0.1f, -0.15f}, {u + 0.12f, high + 0.34f, -0.09f}, false);
        }
    }
    const float reach = std::min(leaf * 2.0f + 0.4f, wide * 0.5f + leaf * 0.35f + 0.2f);
    w.Box(Finish::DarkSteel, {-reach, high + 0.3f, -0.2f}, {reach, high + 0.46f, 0.02f}, false);
    // Guards at its corners
    for (const float side : {-1.0f, 1.0f})
    {
        w.Round(Finish::Warning, {side * (leaf + 0.05f), 0.0f, -0.75f}, 0.26f, 1.1f);
        w.Round(Finish::DarkSteel, {side * (leaf + 0.05f), 0.75f, -0.75f}, 0.275f, 0.14f, false);
    }
}

// A deck standing over part of a hall, a room under it and a rail round it, its stairs along its open side
void Mezzanine(Works& w, const glm::vec4& rect, float high, float side, const std::string& name)
{
    Random& random = w.kit.random;
    const float u0 = rect.x;
    const float v0 = rect.y;
    const float u1 = rect.z;
    const float v1 = rect.w;
    w.Box(Finish::Grate, {u0, high - 0.12f, v0}, {u1, high, v1});
    w.Box(Finish::Warning, {u0 + 0.02f, high - 0.34f, v0 - 0.02f}, {u1 - 0.02f, high - 0.1f, v0 + 0.1f}, false);
    // Under it, a shop with its door and its window on to the hall
    const float t = 0.16f;
    const float doorAt = side > 0.0f ? u0 + 0.6f : u1 - 1.8f;
    w.Wall(Finish::Panel, Finish::White, {u0 + 0.1f, v0 + 0.3f}, {u1 - 0.1f, v0 + 0.3f}, 0.0f, high - 0.12f, t,
           {{doorAt, doorAt + 1.2f, 0.0f, 2.2f}, {side > 0.0f ? u0 + 2.4f : u0 + 0.5f, side > 0.0f ? u1 - 0.5f : u1 - 2.4f, 1.0f, 2.2f, true}});
    const float open = side > 0.0f ? u0 + 0.18f : u1 - 0.18f;
    w.Wall(Finish::Panel, Finish::White, {open, v0 + 0.38f}, {open, v1}, 0.0f, high - 0.12f, t, {}, side);
    const float back = v1 - 0.45f;
    const float middle = (u0 + u1) * 0.5f;
    w.Prop("workbench", {middle + side * 0.9f, 0.0f, back}, 180.0f);
    w.Prop("shelving", {middle - side * 1.5f, 0.0f, back}, 180.0f);
    w.Prop(random.Chance(0.5f) ? "locker" : "cabinet_a", {side > 0.0f ? u1 - 0.6f : u0 + 0.6f, 0.0f, v0 + 1.6f}, side > 0.0f ? -90.0f : 90.0f);
    w.Lamp({middle, high - 0.35f, (v0 + v1) * 0.5f}, {0.0f, -1.0f, 0.0f}, kWarm, 9.0f, 7.0f, 110.0f, 165.0f, true, 0.14f);
    // On it, somewhere to work and look down from
    w.Prop("desk_a", {middle, high, v0 + 1.7f}, 180.0f);
    w.Prop("cabinet_b", {middle - side * 1.8f, high, v1 - 0.5f}, 180.0f);
    w.Prop("water_cooler", {middle - side * 0.7f, high, v1 - 0.4f}, 180.0f);
    // The stairs up to it, along the hall's open side
    const float run = std::ceil(high / 0.18f) * 0.28f;
    const float at = side > 0.0f ? u0 - 0.62f : u1 + 0.62f;
    const float landing = 1.3f;
    w.Stair(at, v1 - landing - run, 1.1f, 0.0f, high);
    w.Box(Finish::Grate, {at - 0.58f, high - 0.12f, v1 - landing}, {side > 0.0f ? u0 - 0.002f : at + 0.58f, high, v1});
    if (side < 0.0f)
    {
        w.Box(Finish::Grate, {u1 + 0.002f, high - 0.12f, v1 - landing}, {at - 0.582f, high, v1});
    }
    const float edge = side > 0.0f ? u0 + 0.05f : u1 - 0.05f;
    w.Rail({u0 + 0.05f, high, v0 + 0.05f}, {u1 - 0.05f, high, v0 + 0.05f});
    w.Rail({edge, high, v0 + 0.05f}, {edge, high, v1 - landing - 0.05f});
    const float outer = side > 0.0f ? at - 0.53f : at + 0.53f;
    w.Rail({outer, high, v1 - landing}, {outer, high, v1});
    for (const float v : {v1 - landing + 0.08f, v1 - 0.08f})
    {
        w.Box(Finish::DarkSteel, {outer - 0.06f, 0.0f, v - 0.06f}, {outer + 0.06f, high - 0.12f, v + 0.06f});
    }
    if (!name.empty())
    {
        w.Sign(name, {side > 0.0f ? u1 - 2.0f : u0 + 2.0f, 2.62f, v0 + 0.2f}, 0.0f, 0.3f, Sign::Style::Painted, 3.0f);
    }
}

void Freight(Works& w, float wide, float deep, float front)
{
    Random& random = w.kit.random;
    // Racking in rows from the back, an aisle between
    const float side = wide * 0.5f - 1.6f;
    for (float v = front + 4.0f; v < deep - 1.6f; v += 2.35f)
    {
        for (const float s : {-1.0f, 1.0f})
        {
            if (random.Chance(0.85f))
            {
                w.Prop("racking", {s * side, 0.0f, v}, s > 0.0f ? -90.0f : 90.0f);
            }
        }
    }
    const int rows = std::max(1, static_cast<int>((wide - 12.0f) / 4.5f));
    for (int r = 0; r < rows; ++r)
    {
        const float u = (static_cast<float>(r) - static_cast<float>(rows - 1) * 0.5f) * 4.5f;
        for (float v = front + 6.0f; v < deep - 4.0f; v += 2.35f)
        {
            if (std::abs(u) < 1.0f && v < front + 9.0f)
            {
                continue;
            }
            const float roll = random.Unit();
            if (roll < 0.5f)
            {
                w.Prop("racking", {u, 0.0f, v}, 90.0f);
            }
            else if (roll < 0.8f)
            {
                w.Pallets({u, 0.0f, v}, random.Int(1, 3));
            }
            else if (roll < 0.9f)
            {
                w.Drums({u - 0.6f, 0.0f, v - 0.4f}, random.Int(3, 6));
            }
        }
    }
    w.Prop("pad_trolley", {-side + 2.4f, 0.0f, front + 2.0f}, 40.0f);
}

void Bench(Works& w, float side, float from, float to)
{
    Random& random = w.kit.random;
    static constexpr const char* kThings[] = {"workbench", "pad_tool_chest", "cabinet_a", "workbench", "shelving", "gas_bottles", "pad_gas_rack", "tank", "supply_chest"};
    for (float v = from; v < to; v += 2.6f)
    {
        const std::string thing = kThings[random.Int(0, 8)];
        const float back = thing == "gas_bottles" ? 0.35f : thing == "pad_gas_rack" ? 0.7f : 0.85f;
        w.Prop(thing, {side - (side > 0.0f ? back : -back), 0.0f, v}, side > 0.0f ? 90.0f : -90.0f);
    }
}

} // namespace

namespace
{
// A big turbine and what it turns, along the middle of a hall, its pipes from the one along the wall at `pipe`
void TurbineSet(Works& w, float front, float back, float pipe)
{
    const float at = std::max(front + 4.4f, (front + back) * 0.5f);
    const float y = 1.75f;
    const float s = pipe > 0.0f ? 1.0f : -1.0f;
    // Turned about the shaft: how far out, and how far along
    const glm::mat4 along = glm::rotate(glm::translate(glm::mat4(1.0f), {0.0f, y, at}), glm::half_pi<float>(), {1.0f, 0.0f, 0.0f});
    const auto drum = [&](Finish finish, std::vector<glm::vec2> outline)
    {
        // Closed at its near end as well
        outline.insert(outline.begin(), glm::vec2(0.0f, outline.front().y));
        w.Mesh(finish, Outpost::Lathe(outline, glm::vec3(0.0f), 0.0f, 48), along, false);
    };
    const auto ring = [&](Finish finish, float from, float to, float out) { drum(finish, {{out - 0.02f, from}, {out, from + 0.02f}, {out, to - 0.02f}, {out - 0.02f, to}}); };
    w.Box(Finish::ConcreteDark, {-1.75f, 0.0f, at - 4.4f}, {1.75f, 0.4f, at + 4.4f});
    for (const float v : {-3.4f, -1.5f, 0.6f, 3.3f})
    {
        w.Box(Finish::DarkSteel, {-0.95f, 0.4f, at + v - 0.18f}, {0.95f, 1.2f, at + v + 0.18f});
    }
    // What it turns, its fins and the box its cables leave from
    drum(Finish::Blue, {{0.82f, -3.9f}, {0.97f, -3.82f}, {1.0f, -3.7f}, {1.0f, -1.2f}, {0.97f, -1.08f}, {0.82f, -1.0f}});
    for (float v = -3.55f; v < -1.4f; v += 0.24f)
    {
        ring(Finish::DarkSteel, v, v + 0.07f, 1.05f);
    }
    drum(Finish::DarkSteel, {{0.5f, -4.22f}, {0.6f, -4.12f}, {0.6f, -3.88f}});
    ring(Finish::Steel, -4.3f, -4.2f, 0.16f);
    w.Box(Finish::Panel, {-0.45f, 2.6f, at - 2.9f}, {0.45f, 3.25f, at - 1.9f});
    // The shaft between them, under its guard
    ring(Finish::Warning, -1.02f, 0.02f, 0.32f);
    // The turbine, wider to its far end, bolted together in rings
    drum(Finish::Shell, {{0.6f, 0.0f}, {0.75f, 0.1f}, {0.77f, 1.2f}, {0.98f, 1.5f}, {1.0f, 2.4f}, {1.2f, 2.75f}, {1.22f, 3.7f}, {1.05f, 3.88f}, {0.7f, 3.95f}});
    ring(Finish::DarkSteel, 0.1f, 0.22f, 0.86f);
    ring(Finish::DarkSteel, 1.12f, 1.24f, 0.9f);
    ring(Finish::DarkSteel, 2.3f, 2.42f, 1.12f);
    ring(Finish::DarkSteel, 3.5f, 3.62f, 1.32f);
    for (int i = 0; i < 24; ++i)
    {
        // Its bolts
        const float a = kTau * static_cast<float>(i) / 24.0f;
        const glm::vec3 out{std::sin(a) * 1.27f, y + std::cos(a) * 1.27f, at + 3.44f};
        w.Rod(Finish::Steel, out, out + glm::vec3(0.0f, 0.0f, 0.24f), 0.05f);
    }
    drum(Finish::DarkSteel, {{0.42f, 3.93f}, {0.42f, 4.1f}, {0.3f, 4.2f}});
    w.Bump({-1.0f, 0.4f, at - 4.2f}, {1.0f, 2.7f, at - 0.9f});
    w.Bump({-0.95f, 0.4f, at - 0.9f}, {0.95f, 2.7f, at + 2.3f});
    w.Bump({-1.2f, 0.4f, at + 2.3f}, {1.2f, 2.95f, at + 4.1f});
    // Fed from over it, and what it lets go down through the floor
    w.Rod(Finish::Steel, {0.0f, y + 0.6f, at + 0.6f}, {0.0f, 3.5f, at + 0.6f}, 0.36f);
    w.Rod(Finish::Steel, {-s * 0.18f, 3.5f, at + 0.6f}, {pipe, 3.5f, at + 0.6f}, 0.36f);
    w.Rod(Finish::Steel, {pipe, 3.68f, at + 0.6f}, {pipe, 0.55f, at + 0.6f}, 0.36f);
    w.Rod(Finish::Rust, {s * 0.5f, 2.95f, at + 0.6f}, {s * 0.5f, 3.5f, at + 0.6f}, 0.08f);
    w.Rod(Finish::Rust, {s * 0.5f, 2.95f, at + 0.35f}, {s * 0.5f, 2.95f, at + 0.85f}, 0.05f);
    w.Rod(Finish::Steel, {0.0f, y - 0.6f, at + 3.1f}, {0.0f, 0.3f, at + 3.1f}, 1.3f);
    for (const float side : {-1.0f, 1.0f})
    {
        w.Floor(Ground::Warning, std::min(side * 2.05f, side * 2.17f), at - 4.7f, std::max(side * 2.05f, side * 2.17f), at + 4.7f);
    }
}
} // namespace

void Hangar(Works& w, float wide, float deep, float eave, Roof roof, Inside inside, const std::string& name)
{
    Random& random = w.kit.random;
    const float half = wide * 0.5f;
    const float in = half - kThick;
    const float doorWide = std::round(wide * 0.52f * 2.0f) * 0.5f;
    const float doorHigh = std::min(eave - 1.1f, 6.4f);
    // The line of the underside of its roof
    std::vector<glm::vec2> under;
    const float rise = wide * (roof == Roof::Vault ? 0.2f : roof == Roof::Lean ? 0.16f : 0.17f);
    constexpr float kOut = 0.55f;
    if (roof == Roof::Vault)
    {
        constexpr int kSides = 14;
        // An arc through the eaves, `rise` over them in the middle
        const float radius = (half * half + rise * rise) / (2.0f * rise);
        const float most = std::asin(half / radius);
        for (int i = 0; i <= kSides; ++i)
        {
            const float a = most * (2.0f * static_cast<float>(i) / static_cast<float>(kSides) - 1.0f);
            under.push_back({radius * std::sin(a), eave + rise - radius * (1.0f - std::cos(a))});
        }
        const glm::vec2 way = glm::normalize(under[0] - under[1]);
        under.front() += way * kOut;
        under.back() += glm::vec2(-way.x, way.y) * kOut;
    }
    else if (roof == Roof::Lean)
    {
        const float slope = rise / wide;
        under = {{-half - kOut, eave - kOut * slope}, {half + kOut, eave + rise + kOut * slope}};
    }
    else
    {
        const float slope = rise / half;
        under = {{-half - kOut, eave - kOut * slope}, {0.0f, eave + rise}, {half + kOut, eave - kOut * slope}};
    }
    constexpr float kSkin = 0.2f;
    constexpr float kEnds = 0.6f;
    const float lantern = roof == Roof::Monitor ? std::min(2.0f, wide * 0.1f) : 0.0f;
    if (roof == Roof::Monitor)
    {
        // Open along its ridge under the lantern
        const float cut = Over(under, lantern);
        w.Mesh(Finish::Roofing, Shell({under[0], {-lantern, cut}}, -kEnds, deep + kEnds, kSkin), true);
        w.Mesh(Finish::Roofing, Shell({{lantern, cut}, under[2]}, -kEnds, deep + kEnds, kSkin), true);
        const float top = cut + 1.55f;
        for (const float side : {-1.0f, 1.0f})
        {
            w.Box(Finish::Trim, {side * lantern - 0.08f, cut - 0.1f, -0.3f}, {side * lantern + 0.08f, cut + 0.45f, deep + 0.3f}, false);
            w.Box(Finish::Glass, {side * lantern - 0.015f, cut + 0.45f, -0.2f}, {side * lantern + 0.015f, top - 0.15f, deep + 0.2f}, false);
            w.Box(Finish::Trim, {side * lantern - 0.07f, top - 0.15f, -0.3f}, {side * lantern + 0.07f, top + 0.03f, deep + 0.3f}, false);
            for (float v = 0.0f; v <= deep + 0.01f; v += deep / std::round(deep / 2.6f))
            {
                w.Box(Finish::DarkSteel, {side * lantern - 0.045f, cut + 0.4f, v - 0.045f}, {side * lantern + 0.045f, top - 0.1f, v + 0.045f}, false);
            }
        }
        const std::vector<glm::vec2> cap{{-lantern - 0.4f, top - 0.08f}, {0.0f, top + 0.42f}, {lantern + 0.4f, top - 0.08f}};
        w.Mesh(Finish::Roofing, Shell(cap, -kEnds, deep + kEnds, 0.12f), true);
        for (const float v : {-0.25f, deep + 0.13f})
        {
            const float e = 0.42f / (lantern + 0.4f);
            w.Mesh(Finish::PanelDark, Gable({{-lantern, top - 0.08f + e * 0.4f + 0.04f}, {0.0f, top + 0.46f}, {lantern, top - 0.08f + e * 0.4f + 0.04f}}, cut - 0.35f, v, v + 0.12f));
        }
    }
    else if (roof == Roof::Vault)
    {
        // Two runs of glass in it
        std::vector<glm::vec2> run{under[0]};
        for (size_t i = 1; i < under.size(); ++i)
        {
            const bool glass = i == 5 || i == 10;
            if (glass)
            {
                w.Mesh(Finish::Roofing, Shell(run, -kEnds, deep + kEnds, kSkin), true);
                w.Mesh(Finish::Glass, Shell({under[i - 1], under[i]}, 1.0f, deep - 1.0f, 0.05f), true);
                w.Mesh(Finish::Roofing, Shell({under[i - 1], under[i]}, -kEnds, 1.0f, kSkin), true);
                w.Mesh(Finish::Roofing, Shell({under[i - 1], under[i]}, deep - 1.0f, deep + kEnds, kSkin), true);
                run.clear();
            }
            run.push_back(under[i]);
        }
        w.Mesh(Finish::Roofing, Shell(run, -kEnds, deep + kEnds, kSkin), true);
    }
    else
    {
        w.Mesh(Finish::Roofing, Shell(under, -kEnds, deep + kEnds, kSkin), true);
    }

    // The ends, up into the roof
    std::vector<glm::vec2> end;
    for (const glm::vec2& p : under)
    {
        end.push_back({p.x, p.y + 0.08f});
    }
    end.front() = {-half, Over(under, -half) + 0.08f};
    end.back() = {half, Over(under, half) + 0.08f};
    if (roof == Roof::Monitor)
    {
        const float cut = Over(under, lantern) + 0.08f;
        end = {end.front(), {-lantern, cut}, {lantern, cut}, end.back()};
    }
    constexpr float kPlinth = 1.1f;
    const float wallTop = eave - 0.02f;
    using Gap = Works::Gap;
    const float slot0 = wallTop - 2.0f;
    const float slot1 = wallTop - 0.7f;
    // The front, its door wide open in it
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {-half, kThick * 0.5f}, {half, kThick * 0.5f}, 0.0f, kPlinth, kThick, {{-doorWide * 0.5f, doorWide * 0.5f, 0.0f, kPlinth, false, false}}, 1.0f);
    w.Wall(Finish::Panel, Finish::PanelDark, {-half, kThick * 0.5f}, {half, kThick * 0.5f}, kPlinth, wallTop, kThick, {{-doorWide * 0.5f, doorWide * 0.5f, kPlinth, doorHigh, false, false}}, 1.0f);
    w.Mesh(Finish::Panel, Gable(end, wallTop, 0.0f, kThick));
    // The back, with a way out on foot
    const float out = (random.Chance(0.5f) ? -1.0f : 1.0f) * wide * 0.12f;
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {-half, deep - kThick * 0.5f}, {half, deep - kThick * 0.5f}, 0.0f, kPlinth, kThick, {{out - 0.7f, out + 0.7f, 0.0f, kPlinth, false, false}}, -1.0f);
    w.Wall(Finish::Panel, Finish::PanelDark, {-half, deep - kThick * 0.5f}, {half, deep - kThick * 0.5f}, kPlinth, wallTop, kThick, {{out - 0.7f, out + 0.7f, kPlinth, 2.3f, false, false}}, -1.0f);
    w.Mesh(Finish::Panel, Gable(end, wallTop, deep - kThick, deep));
    for (const float side : {-1.0f, 1.0f})
    {
        w.Box(Finish::Trim, {out + side * 0.74f - 0.07f, 0.0f, deep - kThick - 0.04f}, {out + side * 0.74f + 0.07f, 2.3f, deep + 0.04f}, false);
    }
    w.Box(Finish::Trim, {out - 0.81f, 2.29f, deep - kThick - 0.04f}, {out + 0.81f, 2.42f, deep + 0.04f}, false);
    w.Lamp({out, 2.75f, deep + 0.45f}, {0.0f, -1.0f, 0.15f}, kSodium, 12.0f, 9.0f, 90.0f, 150.0f);
    w.Box(Finish::DarkSteel, {out - 0.05f, 2.8f, deep - 0.02f}, {out + 0.05f, 2.88f, deep + 0.4f}, false);
    // Its sides, glazed high up
    const float bay = (deep - 2.0f * kThick) / std::max(2.0f, std::round((deep - 2.0f * kThick) / 5.5f));
    for (const float side : {-1.0f, 1.0f})
    {
        const float line = side * (half - kThick * 0.5f);
        const float top = roof == Roof::Lean && side > 0.0f ? eave + rise - 0.02f : wallTop;
        std::vector<Gap> glass;
        for (float v = kThick; v < deep - kThick - 0.5f; v += bay)
        {
            glass.push_back({v + 0.55f, v + bay - 0.55f, side > 0.0f && roof == Roof::Lean ? top - 2.4f : slot0, side > 0.0f && roof == Roof::Lean ? top - 0.7f : slot1, true});
        }
        w.Wall(Finish::ConcreteDark, Finish::Concrete, {line, kThick}, {line, deep - kThick}, 0.0f, kPlinth, kThick, {}, -side);
        w.Wall(Finish::Panel, Finish::PanelDark, {line, kThick}, {line, deep - kThick}, kPlinth, top + 0.1f, kThick, glass, -side);
        w.Box(Finish::Trim, {side * half - 0.03f, kPlinth - 0.05f, -0.03f}, {side * half + 0.03f, kPlinth + 0.07f, deep + 0.03f}, false);
        // Its gutter and the pipes down from it
        const float gutter = side < 0.0f ? under.front().y : under.back().y;
        const float edge = side * (half + kOut);
        if (roof != Roof::Lean || side < 0.0f)
        {
            w.Box(Finish::Trim, {edge - 0.11f, gutter - 0.12f, -kEnds + 0.04f}, {edge + 0.11f, gutter + 0.07f, deep + kEnds - 0.04f}, false);
            for (const float v : {0.35f, deep - 0.35f})
            {
                w.Rod(Finish::Trim, {side * (half + 0.09f), 0.0f, v}, {side * (half + 0.09f), gutter - 0.45f, v}, 0.11f);
                w.Rod(Finish::Trim, {side * (half + 0.09f), gutter - 0.47f, v}, {edge, gutter - 0.08f, v}, 0.11f);
            }
        }
    }
    // Its frames
    for (float v = kThick + bay; v < deep - kThick - 0.5f; v += bay)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            const float top = Over(under, side * (in - 0.16f));
            w.Box(Finish::DarkSteel, {side * (in - 0.17f) - 0.16f, 0.0f, v - 0.12f}, {side * (in - 0.17f) + 0.16f, top - 0.2f, v + 0.12f});
        }
        for (size_t i = 0; i + 1 < under.size(); ++i)
        {
            glm::vec2 a = under[i];
            glm::vec2 b = under[i + 1];
            a = i == 0 ? glm::vec2(-in, Over(under, -in)) : a;
            b = i + 2 == under.size() ? glm::vec2(in, Over(under, in)) : b;
            const float drop = 0.2f;
            if (roof == Roof::Monitor)
            {
                a = i == 0 ? a : glm::vec2(lantern, Over(under, lantern));
                b = i == 0 ? glm::vec2(-lantern, Over(under, -lantern)) : b;
            }
            w.Beam(Finish::DarkSteel, {a.x, a.y - drop, v}, {b.x, b.y - drop, v}, 0.18f, 0.32f);
        }
        if (roof != Roof::Vault)
        {
            // Tied across
            const float tie = std::min(Over(under, -in), Over(under, in)) - 0.3f;
            w.Rod(Finish::DarkSteel, {-in, tie, v}, {in, tie, v}, 0.07f);
            if (roof != Roof::Lean)
            {
                for (const float u : {-half * 0.45f, 0.0f, half * 0.45f})
                {
                    const float up = roof == Roof::Monitor && u == 0.0f ? 0.0f : Over(under, u) - 0.3f;
                    if (up > tie)
                    {
                        w.Rod(Finish::DarkSteel, {u, tie, v}, {u, up, v}, 0.05f);
                    }
                }
            }
        }
        if (roof == Roof::Monitor)
        {
            w.Box(Finish::DarkSteel, {-lantern, Over(under, lantern) - 0.36f, v - 0.09f}, {lantern, Over(under, lantern) - 0.06f, v + 0.09f}, false);
        }
    }
    // A crane on rails along its sides
    const float railAt = eave - 1.75f;
    if (eave > 6.4f && roof != Roof::Lean)
    {
        const float line = in - 0.62f;
        for (const float side : {-1.0f, 1.0f})
        {
            w.Box(Finish::Warning, {side * line - 0.1f, railAt - 0.4f, kThick + 0.05f}, {side * line + 0.1f, railAt, deep - kThick - 0.05f}, false);
            for (float v = kThick + bay; v < deep - kThick - 0.5f; v += bay)
            {
                w.Box(Finish::DarkSteel, {std::min(side * line, side * (in - 0.3f)), railAt - 0.62f, v - 0.1f}, {std::max(side * line, side * (in - 0.3f)), railAt - 0.4f, v + 0.1f}, false);
            }
        }
        const float at = deep * random.Range(0.3f, 0.7f);
        w.Box(Finish::Warning, {-line - 0.2f, railAt + 0.14f, at - 0.35f}, {line + 0.2f, railAt + 0.66f, at - 0.1f}, false);
        w.Box(Finish::Warning, {-line - 0.2f, railAt + 0.14f, at + 0.1f}, {line + 0.2f, railAt + 0.66f, at + 0.35f}, false);
        for (const float side : {-1.0f, 1.0f})
        {
            w.Box(Finish::DarkSteel, {side * line - 0.13f, railAt + 0.01f, at - 0.7f}, {side * line + 0.13f, railAt + 0.24f, at + 0.7f}, false);
        }
        const float hoist = random.Range(-0.5f, 0.5f) * half;
        w.Box(Finish::DarkSteel, {hoist - 0.55f, railAt + 0.68f, at - 0.42f}, {hoist + 0.55f, railAt + 1.05f, at + 0.42f}, false);
        w.Rod(Finish::DarkSteel, {hoist, railAt - 1.4f, at}, {hoist, railAt + 0.7f, at}, 0.035f);
        w.Box(Finish::Warning, {hoist - 0.16f, railAt - 1.75f, at - 0.12f}, {hoist + 0.16f, railAt - 1.38f, at + 0.12f}, false);
        w.Beam(Finish::DarkSteel, {hoist, railAt - 1.72f, at}, {hoist, railAt - 2.02f, at}, 0.07f, 0.07f);
        w.Box(Finish::DarkSteel, {hoist - 0.02f, railAt - 2.1f, at - 0.035f}, {hoist + 0.18f, railAt - 2.0f, at + 0.035f}, false);
    }
    SlidDoors(w, wide, doorWide, doorHigh);
    // Lamps down its middle, and one over its door
    const int lamps = std::max(2, static_cast<int>(std::round(deep / 11.0f)));
    for (int i = 0; i < lamps; ++i)
    {
        const float v = deep * (static_cast<float>(i) + 0.5f) / static_cast<float>(lamps);
        const float u = roof == Roof::Lean ? 0.0f : i % 2 == 0 ? -half * 0.32f : half * 0.32f;
        const float high = Over(under, u) - 0.75f;
        w.Rod(Finish::DarkSteel, {u, high + 0.1f, v}, {u, Over(under, u) - 0.01f, v}, 0.03f);
        w.Lamp({u, high, v}, {0.0f, -1.0f, 0.0f}, kFlood, 46.0f, 20.0f, 95.0f, 155.0f);
    }
    w.Box(Finish::DarkSteel, {-0.06f, doorHigh + 0.72f, -0.95f}, {0.06f, doorHigh + 0.8f, 0.02f}, false);
    w.Lamp({0.0f, doorHigh + 0.62f, -1.0f}, {0.0f, -1.0f, -0.25f}, kSodium, 26.0f, 14.0f, 90.0f, 150.0f);
    if (!name.empty())
    {
        w.Sign(name, {0.0f, std::max(doorHigh + 1.35f, (wallTop + end[end.size() / 2].y) * 0.5f - 0.2f), -0.05f}, 0.0f, 0.9f, Sign::Style::Lit, wide * 0.5f);
    }
    // Vents on its back slope
    w.Roof(-half, 0.0f, half, deep, eave + rise * 0.5f);

    // Paint on its floor
    const float walk = doorWide * 0.5f - 0.3f;
    for (const float side : {-1.0f, 1.0f})
    {
        w.Floor(Ground::Warning, std::min(side * walk, side * (walk - 0.12f)), 1.0f, std::max(side * walk, side * (walk - 0.12f)), deep - 3.0f);
    }
    // What is done in it
    const float side = random.Chance(0.5f) ? 1.0f : -1.0f;
    const bool deck = eave > 6.4f && deep > 17.0f && wide > 17.0f;
    const float deckWide = std::clamp(wide * 0.32f, 5.4f, 8.0f);
    const float deckAt = deep - kThick - 4.6f;
    if (deck && side * out > 0.0f)
    {
        // Clear of the way out at the back
        const glm::vec4 rect = side > 0.0f ? glm::vec4(std::max(in - deckWide, out + 2.4f), deckAt, in, deep - kThick) : glm::vec4(-in, deckAt, std::min(-in + deckWide, out - 2.4f), deep - kThick);
        Mezzanine(w, rect, 3.24f, side, {});
    }
    else if (deck)
    {
        Mezzanine(w, side > 0.0f ? glm::vec4(in - deckWide, deckAt, in, deep - kThick) : glm::vec4(-in, deckAt, -in + deckWide, deep - kThick), 3.24f, side, {});
    }
    const float clear = deck ? deckAt - 6.6f : deep - 1.0f;
    switch (inside)
    {
    case Inside::Ship:
    {
        const float at = std::min(deep * 0.48f, clear - 5.5f);
        w.Shuttle({0.0f, 0.0f, std::max(at, 7.5f)}, random.Chance(0.5f) ? 180.0f : 0.0f, true);
        Bench(w, side * in, 2.2f, clear - 1.0f);
        Bench(w, -side * in, 2.2f, deep - 2.0f);
        w.Prop("pad_power_cart", {-side * 4.6f, 0.0f, 3.2f}, 30.0f);
        w.Prop("step_ladder", {side * 3.6f, 0.0f, 6.0f}, 70.0f, false);
        break;
    }
    case Inside::Freight: Freight(w, wide - 2.0f * kThick, clear, 0.0f); break;
    case Inside::Garage:
    {
        Bench(w, side * in, 2.4f, clear - 1.0f);
        Bench(w, -side * in, 2.4f, deep - 2.0f);
        w.Prop("pad_hose_reel", {-side * (in - 2.2f), 0.0f, 1.6f}, 0.0f);
        for (int i = 0; i < 3; ++i)
        {
            const float v = 5.5f + 5.2f * static_cast<float>(i);
            if (v < clear - 3.5f)
            {
                w.Vehicle(random.Chance(0.5f) ? "mule" : random.Chance(0.5f) ? "loader" : "hauler", {random.Range(-0.6f, 0.6f), 0.0f, v}, 90.0f + random.Range(-4.0f, 4.0f));
            }
        }
        break;
    }
    case Inside::Plant:
    case Inside::Count:
    {
        for (float v = 5.0f; v < clear - 1.5f; v += 4.2f)
        {
            w.Prop("generator", {-side * (in - 3.0f), 0.0f, v}, 90.0f);
            w.Prop(random.Chance(0.5f) ? "pump" : "tank", {side * (in - 1.3f), 0.0f, v}, 90.0f);
            w.Rod(Finish::Steel, {-side * (in - 0.4f), 0.55f, v}, {-side * (in - 2.4f), 0.55f, v}, 0.16f);
        }
        const float pipe = -side * (in - 0.4f);
        w.Rod(Finish::Steel, {pipe, 0.55f, 4.0f}, {pipe, 0.55f, clear - 1.0f}, 0.24f, true);
        w.Rod(Finish::Steel, {pipe, 0.0f, clear - 1.02f}, {pipe, 0.67f, clear - 1.02f}, 0.24f);
        w.Prop("console", {side * (in - 0.6f), 0.0f, 2.2f}, side > 0.0f ? 90.0f : -90.0f);
        TurbineSet(w, 5.4f, clear - 1.6f, pipe);
        break;
    }
    }
}

void Dome(Works& w, float radius, const std::string& name)
{
    Random& random = w.kit.random;
    constexpr int kSides = 16;
    constexpr float kDrum = 3.1f;
    // Its middle that far back from the front
    const float middle = radius * std::cos(kTau * 0.5f / static_cast<float>(kSides));
    const auto corner = [&](float i, float r) { return glm::vec2(r * std::sin(kTau * i / static_cast<float>(kSides)), middle - r * std::cos(kTau * i / static_cast<float>(kSides))); };
    const float side = 2.0f * radius * std::sin(kTau * 0.5f / static_cast<float>(kSides));
    for (int i = 0; i < kSides; ++i)
    {
        const float mid = static_cast<float>(i);
        const float turn = -glm::degrees(kTau * mid / static_cast<float>(kSides));
        const glm::vec2 c = corner(mid, middle);
        const glm::vec2 post = corner(mid + 0.5f, radius);
        w.Turned(Finish::White, {post.x, kDrum * 0.5f, post.y}, {0.22f, kDrum, 0.22f}, {0.0f, turn - 180.0f / static_cast<float>(kSides), 0.0f});
        w.Turned(Finish::White, {c.x, kDrum + 0.1f, c.y}, {side + 0.05f, 0.2f, 0.26f}, {0.0f, turn, 0.0f});
        if (i == 0)
        {
            continue; // The way in
        }
        w.Turned(Finish::ConcreteDark, {c.x, 0.3f, c.y}, {side + 0.04f, 0.6f, 0.36f}, {0.0f, turn, 0.0f});
        w.Turned(Finish::Glass, {c.x, 0.6f + (kDrum - 0.6f) * 0.5f, c.y}, {side - 0.2f, kDrum - 0.6f, 0.05f}, {0.0f, turn, 0.0f}, false);
        ModelPart bump;
        bump.name = "solid_pane_" + std::to_string(w.kit.count++);
        bump.position = w.At(c.x, 0.6f + (kDrum - 0.6f) * 0.5f, c.y);
        bump.size = {side, kDrum - 0.6f, 0.1f};
        bump.rotation = {0.0f, w.yaw + turn, 0.0f};
        w.kit.out.solid.parts.push_back(std::move(bump));
        w.Turned(Finish::White, {c.x, 1.85f, c.y}, {side - 0.1f, 0.08f, 0.1f}, {0.0f, turn, 0.0f}, false);
    }
    // The glass over it, on its ribs
    constexpr int kRings = 4;
    const float high = radius * 0.62f;
    MeshData glass;
    const auto on = [&](float i, int ring)
    {
        const float a = glm::half_pi<float>() * static_cast<float>(ring) / static_cast<float>(kRings);
        const glm::vec2 p = corner(i, ring == kRings ? 0.0f : radius * std::cos(a));
        return glm::vec3(p.x, kDrum + 0.18f + high * std::sin(a), p.y);
    };
    const glm::vec3 heart{0.0f, kDrum, middle};
    for (int i = 0; i < kSides; ++i)
    {
        const float a = static_cast<float>(i) - 0.5f;
        for (int ring = 0; ring < kRings; ++ring)
        {
            const glm::vec3 p = on(a, ring);
            const glm::vec3 q = on(a + 1.0f, ring);
            const glm::vec3 r = on(a + 1.0f, ring + 1);
            const glm::vec3 s = on(a, ring + 1);
            const glm::vec3 out = (p + q + r + s) * 0.25f - heart;
            const glm::vec3 normal = glm::normalize(glm::cross(q - p, s - p)) * (glm::dot(glm::cross(q - p, s - p), out) > 0.0f ? 1.0f : -1.0f);
            Face(glass, p, q, r, s, normal);
            Face(glass, p - normal * 0.03f, q - normal * 0.03f, r - normal * 0.03f, s - normal * 0.03f, -normal);
            w.Rod(Finish::White, p, s, 0.11f);
            if (ring > 0)
            {
                w.Rod(Finish::White, p, q, 0.09f);
            }
        }
    }
    w.Mesh(Finish::Glass, std::move(glass), true);
    w.Round(Finish::White, {0.0f, kDrum + 0.1f + high, middle}, 1.1f, 0.3f, false);
    w.Round(Finish::DarkSteel, {0.0f, kDrum + 0.4f + high, middle}, 0.1f, 1.4f, false);
    w.Beacon({0.0f, kDrum + 1.8f + high, middle});
    // The porch
    const float porch = side * 0.5f + 0.2f;
    for (const float s : {-1.0f, 1.0f})
    {
        w.Box(Finish::Panel, {s * porch - 0.16f, 0.0f, -2.2f}, {s * porch + 0.16f, 3.2f, 0.35f});
    }
    w.Box(Finish::Panel, {-porch - 0.4f, 3.2f, -2.5f}, {porch + 0.4f, 3.55f, 0.6f});
    w.Box(Finish::Warning, {-porch - 0.42f, 3.25f, -2.53f}, {porch + 0.42f, 3.4f, -2.47f}, false);
    w.Lamp({0.0f, 3.11f, -1.0f}, {0.0f, -1.0f, 0.0f}, kWarm, 12.0f, 8.0f, 100.0f, 160.0f);
    if (!name.empty())
    {
        w.Box(Finish::Trim, {-porch - 0.2f, 3.55f, -2.35f}, {porch + 0.2f, 4.35f, -2.2f}, false);
        w.Sign(name, {0.0f, 3.95f, -2.38f}, 0.0f, 0.55f, Sign::Style::Lit, 2.0f * porch);
    }
    // Beds round it, a way between them, and a big one in the middle
    const bool dead = w.kit.style.abandoned;
    const auto bed = [&](float r0, float r1, float from, float to, int plants, bool trees)
    {
        // A kerb round it in short lengths
        const int pieces = std::max(2, static_cast<int>(std::ceil((to - from) * r1 / 2.2f)));
        MeshData soil;
        const auto at = [&](float a, float r, float y) { return glm::vec3(r * std::sin(a), y, middle - r * std::cos(a)); };
        MeshData kerb;
        for (int i = 0; i < pieces; ++i)
        {
            const float a = glm::mix(from, to, static_cast<float>(i) / static_cast<float>(pieces));
            const float b = glm::mix(from, to, static_cast<float>(i + 1) / static_cast<float>(pieces));
            const glm::vec3 up{0.0f, 1.0f, 0.0f};
            constexpr float kHigh = 0.46f;
            constexpr float kEdge = 0.18f;
            Face(soil, at(a, r0 + kEdge, kHigh - 0.08f), at(b, r0 + kEdge, kHigh - 0.08f), at(b, r1 - kEdge, kHigh - 0.08f), at(a, r1 - kEdge, kHigh - 0.08f), up);
            for (const float r : {r0, r1})
            {
                const float inner = r == r0 ? r0 + kEdge : r1 - kEdge;
                const glm::vec3 out = (at((a + b) * 0.5f, 1.0f, 0.0f) - at(0.0f, 0.0f, 0.0f)) * (r == r0 ? -1.0f : 1.0f);
                Face(kerb, at(a, r, 0.0f), at(b, r, 0.0f), at(b, r, kHigh), at(a, r, kHigh), out);
                Face(kerb, at(a, inner, 0.2f), at(b, inner, 0.2f), at(b, inner, kHigh), at(a, inner, kHigh), -out);
                Face(kerb, at(a, r, kHigh), at(b, r, kHigh), at(b, inner, kHigh), at(a, inner, kHigh), up);
            }
        }
        if (to - from < kTau - 0.01f)
        {
            for (const float a : {from, to})
            {
                const float s = a == from ? -1.0f : 1.0f;
                const glm::vec3 out = glm::vec3(std::cos(a), 0.0f, std::sin(a)) * s;
                const glm::vec3 thick = out * 0.18f;
                Face(kerb, at(a, r0, 0.0f), at(a, r1, 0.0f), at(a, r1, 0.46f), at(a, r0, 0.46f), out);
                Face(kerb, at(a, r0 + 0.18f, 0.2f) - thick, at(a, r1 - 0.18f, 0.2f) - thick, at(a, r1 - 0.18f, 0.462f) - thick, at(a, r0 + 0.18f, 0.462f) - thick, -out);
                Face(kerb, at(a, r0 + 0.18f, 0.462f), at(a, r1 - 0.18f, 0.462f), at(a, r1 - 0.18f, 0.462f) - thick, at(a, r0 + 0.18f, 0.462f) - thick, {0.0f, 1.0f, 0.0f});
            }
        }
        w.Mesh(Finish::Concrete, std::move(kerb), true);
        w.Mesh(Finish::Soil, std::move(soil), true);
        for (int i = 0; i < plants; ++i)
        {
            const float a = glm::mix(from, to, (static_cast<float>(i) + random.Range(0.25f, 0.75f)) / static_cast<float>(plants));
            const float r = random.Range(r0 + 0.5f, std::max(r0 + 0.5f, r1 - 0.6f));
            const glm::vec3 p = at(a, r, 0.36f);
            const float roll = random.Unit();
            if (trees && i % 3 == 0)
            {
                w.Grow(dead ? "dead tree" : "tree", p, random.Range(2.6f, std::min(4.6f, high)));
            }
            else if (!dead || roll < 0.25f)
            {
                w.Grow(roll < 0.6f ? "shrub" : "grass", p, roll < 0.6f ? random.Range(0.7f, 1.3f) : random.Range(0.45f, 0.8f));
            }
        }
    };
    const float r = middle;
    // Four beds round the wall, gaps at the way in and opposite
    for (int i = 0; i < 4; ++i)
    {
        const float gap = 1.35f / (r * 0.75f);
        const float from = kTau * 0.25f * static_cast<float>(i) + (i == 0 ? gap * 1.2f : gap * 0.5f);
        const float to = kTau * 0.25f * static_cast<float>(i + 1) - (i == 3 ? gap * 1.2f : gap * 0.5f);
        bed(r * 0.66f, r - 0.45f, from, to, static_cast<int>(r * 0.9f), true);
    }
    bed(0.6f, r * 0.3f, 0.0f, kTau, 7, false);
    w.Grow(dead ? "dead tree" : "tree", {0.0f, 0.3f, middle}, high * 0.95f);
    w.Round(Finish::Soil, {0.0f, 0.0f, middle}, 1.3f, 0.377f, false);
    for (int i = 0; i < 4; ++i)
    {
        const float a = kTau * (static_cast<float>(i) + 0.5f) / 4.0f;
        const float at = r * 0.62f - 0.35f;
        // Facing the middle
        w.Prop("bench", {at * std::sin(a), 0.0f, middle - at * std::cos(a)}, -glm::degrees(a) + 180.0f);
    }
    for (int i = 0; i < 3; ++i)
    {
        const float a = kTau * (static_cast<float>(i) + 0.17f) / 3.0f;
        w.Lamp({r * 0.45f * std::sin(a), kDrum + 0.1f, middle - r * 0.45f * std::cos(a)}, {0.0f, -1.0f, 0.0f}, kWarm, 14.0f, 10.0f, 110.0f, 165.0f, false);
    }
    // Rails under the glass the lamps hang on
    for (int i = 0; i < 3; ++i)
    {
        const float a = kTau * (static_cast<float>(i) + 0.17f) / 3.0f;
        const glm::vec3 p{r * 0.45f * std::sin(a), kDrum + 0.1f, middle - r * 0.45f * std::cos(a)};
        w.Round(Finish::Lit, p, 0.36f, 0.12f, false);
        w.Round(Finish::DarkSteel, p + glm::vec3(0.0f, 0.12f, 0.0f), 0.4f, 0.08f, false);
        w.Rod(Finish::DarkSteel, p + glm::vec3(0.0f, 0.2f, 0.0f), {p.x, kDrum + 0.18f + high * 0.82f, p.z}, 0.025f);
    }
    w.Roof(-radius * 0.72f, middle - radius * 0.72f, radius * 0.72f, middle + radius * 0.72f, kDrum + high * 0.5f);
}

void Tower(Works& w, int laps, const std::string& name)
{
    Random& random = w.kit.random;
    constexpr float kHalf = kTowerWide * 0.5f;
    constexpr float kWall = 0.26f;
    constexpr float kFlight = 1.05f;
    constexpr int kSteps = 9;
    constexpr float kRise = 0.18f;
    constexpr float kUp = kRise * static_cast<float>(kSteps);
    // Up round the four walls, a landing in each corner
    const int flights = laps * 4;
    const float deck = kUp * static_cast<float>(flights);
    const float mid = kHalf;
    const float in = kHalf - kWall;
    // Its walls, with the door at its foot and slits up the stair
    std::vector<Works::Gap> front{{-0.75f, 0.75f, 0.0f, 2.35f}};
    std::vector<Works::Gap> other;
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {-kHalf, kWall * 0.5f}, {kHalf, kWall * 0.5f}, 0.0f, 3.0f, kWall, front, 1.0f);
    w.Wall(Finish::ConcreteDark, Finish::Concrete, {-kHalf, kTowerWide - kWall * 0.5f}, {kHalf, kTowerWide - kWall * 0.5f}, 0.0f, 3.0f, kWall, {}, -1.0f);
    for (const float side : {-1.0f, 1.0f})
    {
        w.Wall(Finish::ConcreteDark, Finish::Concrete, {side * (kHalf - kWall * 0.5f), kWall}, {side * (kHalf - kWall * 0.5f), kTowerWide - kWall}, 0.0f, 3.0f, kWall, {}, -side);
    }
    // Up into the floor of the room on top
    for (float y = 3.0f; y < deck - 0.7f; y += 3.24f)
    {
        const float top = std::min(y + 3.24f, deck - 0.4f);
        const bool slit = top - y > 3.0f;
        const std::vector<Works::Gap> glass = slit ? std::vector<Works::Gap>{{-0.32f, 0.32f, y + 0.8f, y + 2.545f, true}} : std::vector<Works::Gap>{};
        const std::vector<Works::Gap> sideGlass = slit ? std::vector<Works::Gap>{{mid - 0.32f, mid + 0.32f, y + 0.8f, y + 2.545f, true}} : std::vector<Works::Gap>{};
        w.Wall(Finish::Panel, Finish::Concrete, {-kHalf, kWall * 0.5f}, {kHalf, kWall * 0.5f}, y, top, kWall, glass, 1.0f);
        w.Wall(Finish::Panel, Finish::Concrete, {-kHalf, kTowerWide - kWall * 0.5f}, {kHalf, kTowerWide - kWall * 0.5f}, y, top, kWall, glass, -1.0f);
        for (const float side : {-1.0f, 1.0f})
        {
            w.Wall(Finish::Panel, Finish::Concrete, {side * (kHalf - kWall * 0.5f), kWall}, {side * (kHalf - kWall * 0.5f), kTowerWide - kWall}, y, top, kWall, sideGlass, -side);
        }
    }
    // Ribs up its corners
    for (const float su : {-1.0f, 1.0f})
    {
        for (const float v : {0.0f, kTowerWide})
        {
            w.Box(Finish::Trim, {su * kHalf - 0.12f, 0.0f, v - 0.12f}, {su * kHalf + 0.12f, deck - 0.45f, v + 0.12f}, false);
        }
    }
    // The stairs, clockwise from the front right corner
    const float run = 2.0f * (in - kFlight);
    const float tread = run / static_cast<float>(kSteps);
    static constexpr glm::vec2 kWay[] = {{0.0f, 1.0f}, {-1.0f, 0.0f}, {0.0f, -1.0f}, {1.0f, 0.0f}};
    static constexpr glm::vec2 kWallOf[] = {{1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}, {0.0f, -1.0f}};
    for (int f = 0; f < flights; ++f)
    {
        const glm::vec2 way = kWay[f % 4];
        const glm::vec2 wall = kWallOf[f % 4];
        const float low = kUp * static_cast<float>(f);
        const glm::vec2 line = wall * (in - kFlight * 0.5f);
        const auto at = [&](float along, float across, float y)
        {
            const glm::vec2 p = line + way * along + wall * across;
            return glm::vec3(p.x, y, mid + p.y);
        };
        for (int s = 0; s < kSteps; ++s)
        {
            const float a = -run * 0.5f + tread * static_cast<float>(s);
            const float top = low + kRise * static_cast<float>(s + 1);
            const glm::vec3 p = at(a, -kFlight * 0.5f, top - 0.05f);
            const glm::vec3 q = at(a + tread + (s + 1 < kSteps ? 0.02f : 0.0f), kFlight * 0.5f, top);
            w.Box(Finish::Grate, glm::min(p, q), glm::max(p, q), false);
        }
        // Walked up as a slope
        {
            const float length = std::sqrt(run * run + kUp * kUp);
            const float tip = -std::atan2(kUp, run) * 57.29578f;
            ModelPart part;
            part.name = "solid_flight_" + std::to_string(w.kit.count++);
            const glm::vec3 c = at(0.0f, 0.0f, low + kUp * 0.5f + kRise * 0.5f - 0.1f * std::cos(glm::radians(tip)));
            part.position = w.At(c.x, c.y, c.z);
            part.size = {kFlight, 0.2f, length};
            const float heading = std::atan2(way.x, way.y) * 57.29578f;
            const glm::quat turn = glm::angleAxis(glm::radians(w.yaw + heading), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(glm::radians(tip), glm::vec3(1.0f, 0.0f, 0.0f));
            part.rotation = EulerDegreesFromMatrix(glm::mat4_cast(turn));
            w.kit.out.solid.parts.push_back(std::move(part));
        }
        const float inner = -kFlight * 0.5f + 0.02f;
        w.Beam(Finish::DarkSteel, at(-run * 0.5f, inner, low + 0.02f), at(run * 0.5f, inner, low + kUp - 0.1f), 0.05f, 0.24f);
        w.Rail(at(-run * 0.5f, inner, low + kRise), at(run * 0.5f, inner, low + kUp), false);
        // The landing it comes to
        if (f + 1 < flights)
        {
            const glm::vec2 corner = (wall + way) * (in - kFlight * 0.5f);
            const float y = low + kUp;
            w.Box(Finish::Grate, {corner.x - kFlight * 0.5f, y - 0.08f, mid + corner.y - kFlight * 0.5f}, {corner.x + kFlight * 0.5f, y - 0.004f, mid + corner.y + kFlight * 0.5f});
        }
        if (f % 4 == 1)
        {
            w.Lamp(at(0.0f, 0.3f, low + kUp + 2.2f), {0.0f, -1.0f, 0.0f}, kWarm, 8.0f, 7.5f, 120.0f, 170.0f);
            const glm::vec3 lamp = at(0.0f, 0.3f, low + kUp + 2.3f);
            const glm::vec3 to = at(0.0f, kFlight * 0.5f, low + kUp + 2.26f);
            w.Box(Finish::DarkSteel, glm::min(lamp, to) - glm::vec3(0.04f), glm::max(lamp, to) + glm::vec3(0.04f), false);
        }
    }
    // The room at the top: its floor round the stair's last flight
    const float half = kTowerTop * 0.5f;
    const float v0 = mid - half;
    const float v1 = mid + half;
    const int last = (flights - 1) % 4;
    const glm::vec2 lastWall = kWallOf[last];
    // Up along the front wall, the way it goes at the end of every lap
    const float hole0 = lastWall.y < 0.0f ? mid - in : mid + in - kFlight;
    const float hole1 = hole0 + kFlight;
    const float from = -in;
    const float to = in - kFlight;
    const auto floor = [&](float a0, float b0, float a1, float b1)
    {
        w.Box(Finish::Concrete, {a0, deck - 0.2f, b0}, {a1, deck, b1});
        w.Box(Finish::PanelDark, {a0, deck - 0.45f, b0}, {a1, deck - 0.2f, b1});
    };
    // A little back from the walls under it
    floor(-half, v0, half, hole0 - 0.012f);
    floor(-half, hole1 + 0.012f, half, v1);
    floor(-half, hole0 - 0.012f, from - 0.012f, hole1 + 0.012f);
    floor(to + 0.012f, hole0 - 0.012f, half, hole1 + 0.012f);
    w.Box(Finish::Warning, {-half - 0.02f, deck - 0.42f, v0 - 0.02f}, {half + 0.02f, deck - 0.24f, v0 + 0.05f}, false);
    w.Box(Finish::Warning, {-half - 0.02f, deck - 0.42f, v1 - 0.05f}, {half + 0.02f, deck - 0.24f, v1 + 0.02f}, false);
    w.Rail({from, deck, hole1 + 0.04f}, {to, deck, hole1 + 0.04f});
    w.Rail({from - 0.04f, deck, hole0}, {from - 0.04f, deck, hole1 + 0.04f});
    // Braced out from the shaft
    for (const float u : {-kHalf + 0.3f, kHalf - 0.3f})
    {
        w.Beam(Finish::DarkSteel, {u, deck - 1.7f, 0.0f}, {u, deck - 0.42f, v0 + 0.3f}, 0.14f, 0.2f);
        w.Beam(Finish::DarkSteel, {u, deck - 1.7f, kTowerWide}, {u, deck - 0.42f, v1 - 0.3f}, 0.14f, 0.2f);
    }
    for (const float side : {-1.0f, 1.0f})
    {
        for (const float v : {0.3f, kTowerWide - 0.3f})
        {
            w.Beam(Finish::DarkSteel, {side * kHalf, deck - 1.7f, v}, {side * (half - 0.3f), deck - 0.42f, v}, 0.14f, 0.2f);
        }
    }
    // Glazed all round, inside a walk with a rail
    constexpr float kWalk = 1.1f;
    const float r = half - kWalk;
    const float head = deck + 2.7f;
    w.Wall(Finish::Panel, Finish::White, {-r, v0 + kWalk + 0.08f}, {r, v0 + kWalk + 0.08f}, deck, head, 0.16f, {{-r + 0.3f, r - 0.3f, deck + 0.95f, head - 0.3f, true}}, 1.0f);
    w.Wall(Finish::Panel, Finish::White, {-r, v1 - kWalk - 0.08f}, {r, v1 - kWalk - 0.08f}, deck, head, 0.16f, {{-r + 0.3f, -0.8f, deck + 0.95f, head - 0.3f, true}, {-0.6f, 0.6f, deck, deck + 2.2f}, {0.8f, r - 0.3f, deck + 0.95f, head - 0.3f, true}}, -1.0f);
    for (const float side : {-1.0f, 1.0f})
    {
        w.Wall(Finish::Panel, Finish::White, {side * (r - 0.08f), v0 + kWalk + 0.16f}, {side * (r - 0.08f), v1 - kWalk - 0.16f}, deck, head, 0.16f, {{v0 + kWalk + 0.4f, mid - 0.04f, deck + 0.95f, head - 0.3f, true}, {mid + 0.04f, v1 - kWalk - 0.4f, deck + 0.95f, head - 0.3f, true}}, -side);
        w.Rail({side * (half - 0.06f), deck, v0 + 0.06f}, {side * (half - 0.06f), deck, v1 - 0.06f});
    }
    w.Rail({-half + 0.06f, deck, v0 + 0.06f}, {half - 0.06f, deck, v0 + 0.06f});
    w.Rail({-half + 0.06f, deck, v1 - 0.06f}, {half - 0.06f, deck, v1 - 0.06f});
    w.Box(Finish::Roofing, {-half + 0.3f, head, v0 + 0.3f}, {half - 0.3f, head + 0.28f, v1 - 0.3f});
    w.Box(Finish::Trim, {-half + 0.25f, head + 0.05f, v0 + 0.25f}, {half - 0.25f, head + 0.2f, v0 + 0.31f}, false);
    w.Box(Finish::Trim, {-half + 0.25f, head + 0.05f, v1 - 0.31f}, {half - 0.25f, head + 0.2f, v1 - 0.25f}, false);
    // What is worked at up there
    w.Prop("console", {0.9f, deck, v1 - kWalk - 1.15f}, 0.0f);
    w.Prop("desk_b", {-r + 1.0f, deck, mid + 0.7f}, 90.0f);
    w.Prop("cabinet_a", {r - 0.5f, deck, mid + 0.5f}, 90.0f);
    w.Lamp({0.0f, head - 0.25f, mid + 0.6f}, {0.0f, -1.0f, 0.0f}, kWarm, 11.0f, 8.0f, 120.0f, 170.0f, true, 0.16f);
    // On its roof
    w.Prop("roof_dish", {-1.6f, head + 0.24f, mid + 1.2f}, random.Range(0.0f, 360.0f), false);
    w.Prop("roof_unit_a", {1.5f, head + 0.28f, mid - 1.4f}, 90.0f, false);
    w.Round(Finish::DarkSteel, {2.2f, head + 0.28f, mid + 2.0f}, 0.12f, 6.0f, false);
    w.Beacon({2.2f, head + 6.28f, mid + 2.0f});
    w.Lamp({0.0f, 2.85f, -0.4f}, {0.0f, -1.0f, -0.1f}, kSodium, 12.0f, 9.0f, 90.0f, 150.0f);
    w.Box(Finish::DarkSteel, {-0.05f, 2.9f, -0.35f}, {0.05f, 2.96f, 0.02f}, false);
    if (!name.empty())
    {
        w.Sign(name, {0.0f, deck - 1.2f, -0.05f}, 0.0f, 0.7f, Sign::Style::Painted, kTowerWide - 0.5f);
    }
    w.Prop("cabinet_b", {-in + 0.45f, 0.0f, 0.75f}, -90.0f);
    w.Roof(-half, v0, half, v1, head);
}

void Cabin(Works& w, float wide, float deep, Room room, const std::string& name)
{
    Random& random = w.kit.random;
    const float half = wide * 0.5f;
    constexpr float kWall = 0.18f;
    constexpr float kFoot = 0.16f;
    constexpr float kHigh = 2.9f;
    // On a slab, a step up to its door
    w.Box(Finish::Concrete, {-half - 0.25f, 0.0f, -0.25f}, {half + 0.25f, kFoot, deep + 0.25f});
    const float door = (random.Chance(0.5f) ? -1.0f : 1.0f) * (half - 1.15f);
    const Finish skin = random.Chance(0.5f) ? Finish::Shell : Finish::Panel;
    using Gap = Works::Gap;
    std::vector<Gap> front{{door - 0.6f, door + 0.6f, kFoot, kFoot + 2.2f}};
    if (wide > 4.4f)
    {
        const float a = door > 0.0f ? -half + 0.5f : door + 1.1f;
        const float b = door > 0.0f ? door - 1.1f : half - 0.5f;
        front.push_back({a, b, kFoot + (room == Room::Canteen ? 1.05f : 0.95f), kFoot + 2.1f, room != Room::Canteen});
    }
    w.Wall(skin, Finish::White, {-half, kWall * 0.5f}, {half, kWall * 0.5f}, kFoot, kHigh, kWall, front, 1.0f);
    w.Wall(skin, Finish::White, {-half, deep - kWall * 0.5f}, {half, deep - kWall * 0.5f}, kFoot, kHigh, kWall, room == Room::Canteen ? std::vector<Gap>{} : std::vector<Gap>{{-0.8f, 0.8f, kFoot + 1.2f, kFoot + 2.1f, true}}, -1.0f);
    for (const float side : {-1.0f, 1.0f})
    {
        w.Wall(skin, Finish::White, {side * (half - kWall * 0.5f), kWall}, {side * (half - kWall * 0.5f), deep - kWall}, kFoot, kHigh, kWall, {{0.7f, deep - 0.7f, kFoot + 0.95f, kFoot + 2.1f, true}}, -side);
    }
    // Its roof, sloped back or flat with a kerb
    const bool lean = random.Chance(0.5f);
    if (lean)
    {
        w.Box(Finish::Roofing, {-half - 0.35f, kHigh, -0.7f}, {half + 0.35f, kHigh + 0.16f, deep + 0.35f});
        w.Box(Finish::Trim, {-half - 0.38f, kHigh - 0.06f, -0.74f}, {half + 0.38f, kHigh + 0.2f, -0.64f}, false);
    }
    else
    {
        w.Box(Finish::Roofing, {-half - 0.12f, kHigh, -0.12f}, {half + 0.12f, kHigh + 0.12f, deep + 0.12f});
        w.Box(Finish::Trim, {-half - 0.15f, kHigh + 0.04f, -0.15f}, {half + 0.15f, kHigh + 0.3f, -0.02f}, false);
        w.Box(Finish::Trim, {-half - 0.15f, kHigh + 0.04f, deep + 0.02f}, {half + 0.15f, kHigh + 0.3f, deep + 0.15f}, false);
        w.Box(Finish::Trim, {-half - 0.15f, kHigh + 0.04f, -0.02f}, {-half - 0.02f, kHigh + 0.3f, deep + 0.02f}, false);
        w.Box(Finish::Trim, {half + 0.02f, kHigh + 0.04f, -0.02f}, {half + 0.15f, kHigh + 0.3f, deep + 0.02f}, false);
    }
    w.Lamp({0.0f, kHigh - 0.12f, deep * 0.5f}, {0.0f, -1.0f, 0.0f}, kWarm, 9.0f, 7.0f, 115.0f, 168.0f);
    w.Box(Finish::Warning, {-half - 0.012f, kFoot + 0.35f, -0.012f}, {std::min(door - 0.68f, half), kFoot + 0.55f, 0.02f}, false);
    if (door + 0.68f < half - 0.05f)
    {
        w.Box(Finish::Warning, {door + 0.68f, kFoot + 0.35f, -0.012f}, {half + 0.012f, kFoot + 0.55f, 0.02f}, false);
    }
    if (!name.empty())
    {
        w.Sign(name, {-door * 0.35f, kFoot + 2.42f, -0.04f}, 0.0f, 0.34f, Sign::Style::Painted, wide - 1.6f);
    }
    const float f = kFoot;
    const float in = half - kWall;
    const float back = deep - kWall;
    const float far = door > 0.0f ? -1.0f : 1.0f;
    switch (room)
    {
    case Room::Gate:
    {
        w.Prop("desk_a", {far * (in - 1.0f), f, 1.0f}, 0.0f);
        w.Prop("cabinet_a", {-far * (in - 0.55f), f, back - 0.32f}, 0.0f);
        w.Prop("extinguisher", {far * (in - 0.4f), f, back - 0.02f}, 0.0f, false);
        // The barrier across the way beside it
        break;
    }
    case Room::Comms:
    {
        w.Prop("rack_a", {far * (in - 0.65f), f, back - 0.4f}, 0.0f);
        w.Prop("rack_b", {far * (in - 1.95f), f, back - 0.4f}, 0.0f);
        w.Prop("console", {far * (in - 1.05f), f, 1.1f}, 180.0f);
        w.Round(Finish::DarkSteel, {-far * (half - 0.5f), kHigh + 0.1f, deep - 0.6f}, 0.1f, 5.5f, false);
        w.Prop("roof_dish", {far * 0.6f, kHigh + 0.1f, deep * 0.55f}, random.Range(0.0f, 360.0f), false);
        w.Beacon({-far * (half - 0.5f), kHigh + 5.6f, deep - 0.6f});
        break;
    }
    case Room::Canteen:
    {
        w.Prop("counter_a", {far * (in - 1.3f), f, 0.65f}, 180.0f);
        w.Prop("cooker", {far * (in - 0.7f), f, back - 0.4f}, 0.0f);
        w.Prop("fridge", {far * (in - 1.9f), f, back - 0.42f}, 0.0f);
        w.Steam(glm::vec3(far * (in - 0.7f), kHigh + 1.1f, back - 0.4f), 0.25f);
        w.Round(Finish::Steel, {far * (in - 0.7f), kHigh + 0.1f, back - 0.4f}, 0.26f, 0.95f, false);
        break;
    }
    case Room::Watch:
    case Room::Count:
    {
        w.Prop("seat", {far * (in - 1.0f), f, back - 0.4f}, 0.0f);
        w.Prop("vending", {-far * (in - 0.6f), f, back - 0.02f}, 0.0f);
        w.Prop("noticeboard", {far * (in - 1.0f), f + 0.1f, back - 0.02f}, 0.0f, false);
        break;
    }
    }
    w.Roof(-half, 0.0f, half, deep, kHigh + 0.1f);
}

void Hut(Works& w, float radius, float deep, bool bunks, const std::string& name)
{
    Random& random = w.kit.random;
    // Its arch, springing from a low wall
    constexpr float kFoot = 0.5f;
    constexpr int kSides = 12;
    std::vector<glm::vec2> arch;
    for (int i = 0; i <= kSides; ++i)
    {
        const float a = glm::pi<float>() * (1.0f - static_cast<float>(i) / static_cast<float>(kSides));
        arch.push_back({radius * std::cos(a), kFoot + radius * std::sin(a)});
    }
    w.Mesh(Finish::Roofing, Shell(arch, 0.0f, deep, 0.09f), true);
    for (float v = 0.0f; v <= deep + 0.01f; v += deep / std::round(deep / 2.4f))
    {
        // Its hoops, standing out of it
        std::vector<glm::vec2> hoop;
        for (const glm::vec2& p : arch)
        {
            const glm::vec2 out = glm::normalize(p - glm::vec2(0.0f, kFoot));
            hoop.push_back(p + out * 0.06f);
        }
        w.Mesh(Finish::Trim, Shell(hoop, v - 0.07f, v + 0.07f, 0.09f));
    }
    for (const float side : {-1.0f, 1.0f})
    {
        w.Box(Finish::ConcreteDark, {side * (radius + 0.02f) - 0.16f, 0.0f, 0.0f}, {side * (radius + 0.02f) + 0.16f, kFoot, deep});
    }
    // Its ends set in a little, a door in the front one
    std::vector<glm::vec2> end;
    for (const glm::vec2& p : arch)
    {
        end.push_back(glm::vec2(0.0f, kFoot) + (p - glm::vec2(0.0f, kFoot)) * (1.0f + 0.04f / radius));
    }
    constexpr float kDoor = 0.65f;
    constexpr float kDoorHigh = 2.3f;
    const auto wall = [&](float v0, float v1, bool door)
    {
        // Either side of the door and over it
        const auto part = [&](float a, float b, float foot)
        {
            std::vector<glm::vec2> line{{a, Over(end, a)}};
            for (const glm::vec2& p : end)
            {
                if (p.x > a + 0.02f && p.x < b - 0.02f)
                {
                    line.push_back(p);
                }
            }
            line.push_back({b, Over(end, b)});
            return Gable(line, foot, v0, v1);
        };
        const float r = radius + 0.03f;
        if (door)
        {
            w.Mesh(Finish::Panel, part(-r, -kDoor, 0.0f), true);
            w.Mesh(Finish::Panel, part(kDoor, r, 0.0f), true);
            w.Mesh(Finish::Panel, part(-kDoor, kDoor, kDoorHigh), true);
            for (const float side : {-1.0f, 1.0f})
            {
                w.Box(Finish::Trim, {side * kDoor - 0.08f, 0.0f, v0 - 0.05f}, {side * kDoor + 0.08f, kDoorHigh, v1 + 0.05f}, false);
            }
            w.Box(Finish::Trim, {-kDoor - 0.08f, kDoorHigh, v0 - 0.05f}, {kDoor + 0.08f, kDoorHigh + 0.13f, v1 + 0.05f}, false);
        }
        else
        {
            w.Mesh(Finish::Panel, part(-r, r, 0.0f), true);
        }
    };
    wall(0.35f, 0.5f, true);
    wall(deep - 0.5f, deep - 0.35f, random.Chance(0.6f));
    // Windows either side of its door, glowing
    for (const float side : {-1.0f, 1.0f})
    {
        const float u = side * std::min(radius * 0.62f, radius - 0.9f);
        if (std::abs(u) > kDoor + 0.6f)
        {
            w.Box(Finish::Trim, {u - 0.42f, 1.1f, 0.31f}, {u + 0.42f, 1.9f, 0.36f}, false);
            w.Box(Finish::Lit, {u - 0.35f, 1.17f, 0.295f}, {u + 0.35f, 1.83f, 0.33f}, false);
        }
    }
    const int lamps = std::max(1, static_cast<int>(std::round(deep / 7.0f)));
    for (int i = 0; i < lamps; ++i)
    {
        const float v = deep * (static_cast<float>(i) + 0.5f) / static_cast<float>(lamps);
        w.Lamp({0.0f, kFoot + radius - 0.32f, v}, {0.0f, -1.0f, 0.0f}, kWarm, 13.0f, 9.0f, 115.0f, 165.0f);
        w.Rod(Finish::DarkSteel, {0.0f, kFoot + radius - 0.24f, v}, {0.0f, kFoot + radius + 0.02f, v}, 0.05f);
    }
    w.Lamp({0.0f, kDoorHigh + 0.5f, -0.25f}, {0.0f, -1.0f, -0.1f}, kSodium, 11.0f, 8.0f, 90.0f, 150.0f);
    w.Box(Finish::DarkSteel, {-0.04f, kDoorHigh + 0.55f, -0.2f}, {0.04f, kDoorHigh + 0.61f, 0.37f}, false);
    if (!name.empty() && radius > 2.7f)
    {
        w.Sign(name, {0.0f, kDoorHigh + 0.36f, 0.31f}, 0.0f, 0.3f, Sign::Style::Painted, 2.6f);
    }
    // Along its sides
    const float side = radius - 1.0f;
    static constexpr const char* kStores[] = {"shelving", "cabinet_a", "supply_chest", "tank", "workbench", "pallet_b"};
    for (float v = 1.8f; v < deep - 1.6f; v += 2.5f)
    {
        for (const float s : {-1.0f, 1.0f})
        {
            if (bunks)
            {
                w.Prop(random.Chance(0.75f) ? "bunk_a" : "bunk_b", {s * (side - 0.1f), 0.0f, v}, s > 0.0f ? 0.0f : 180.0f);
            }
            else
            {
                w.Prop(kStores[random.Int(0, 5)], {s * side, 0.0f, v}, s > 0.0f ? 90.0f : -90.0f);
            }
        }
    }
    if (bunks)
    {
        w.Prop("table", {0.0f, 0.0f, deep - 2.2f}, 0.0f);
    }
    w.Floor(Ground::Pad, -radius, 0.0f, radius, deep);
    w.Roof(-radius, 0.0f, radius, deep, kFoot + radius * 0.8f);
}

void Modules(Works& w, int long_, int rows, const std::string& name)
{
    Random& random = w.kit.random;
    constexpr float kLift = 0.72f;
    constexpr float kRadius = 1.75f;
    constexpr float kLength = 6.4f;
    constexpr float kNeck = 1.3f;
    constexpr float kApart = 6.0f;
    constexpr float kIn = kRadius - 0.14f;
    constexpr float kFloor = kLift + 0.42f; // walked on
    const float centre = kLift + kRadius;
    const float porch = 2.6f;
    // A tube along v, open at both ends
    const auto tube = [&](Finish finish, float u, float r, float thick, float v0, float v1, bool solid)
    {
        std::vector<glm::vec2> ring;
        constexpr int kSides = 20;
        for (int i = 0; i <= kSides; ++i)
        {
            const float a = -glm::half_pi<float>() - kTau * static_cast<float>(i) / static_cast<float>(kSides);
            ring.push_back({u + r * std::cos(a), centre + r * std::sin(a)});
        }
        w.Mesh(finish, Shell(ring, v0, v1, thick), solid);
    };
    // Its end, with a way through or not
    const auto cap = [&](float u, float v0, float v1, bool open)
    {
        constexpr float kHatch = 0.58f;
        constexpr float kHatchHigh = 2.15f;
        MeshData disc;
        constexpr int kSlices = 16;
        for (int i = 0; i < kSlices; ++i)
        {
            const auto edge = [&](int k)
            {
                // The gap's own edges among them
                const float x = kIn * (2.0f * static_cast<float>(k) / static_cast<float>(kSlices) - 1.0f);
                return std::abs(std::abs(x) - kHatch) < kIn / static_cast<float>(kSlices) ? (x > 0.0f ? kHatch : -kHatch) : x;
            };
            const float a = edge(i);
            const float b = edge(i + 1);
            if (b - a < 0.005f)
            {
                continue;
            }
            const auto high = [&](float x) { return std::sqrt(std::max(0.0f, (kIn + 0.03f) * (kIn + 0.03f) - x * x)); };
            const bool gap = open && a >= -kHatch - 0.01f && b <= kHatch + 0.01f;
            for (const float v : {v0, v1})
            {
                const glm::vec3 n{0.0f, 0.0f, v == v0 ? -1.0f : 1.0f};
                const float lowA = gap ? kFloor + kHatchHigh : centre - high(a);
                const float lowB = gap ? kFloor + kHatchHigh : centre - high(b);
                Face(disc, {u + a, lowA, v}, {u + b, lowB, v}, {u + b, centre + high(b), v}, {u + a, centre + high(a), v}, n);
                if (gap)
                {
                    Face(disc, {u + a, centre - high(a), v}, {u + b, centre - high(b), v}, {u + b, kFloor, v}, {u + a, kFloor, v}, n);
                }
            }
        }
        w.Mesh(Finish::Shell, std::move(disc), true);
        if (open)
        {
            for (const float side : {-1.0f, 1.0f})
            {
                w.Box(Finish::Trim, {u + side * kHatch - 0.06f, kFloor - 0.02f, v0 - 0.04f}, {u + side * kHatch + 0.06f, kFloor + kHatchHigh, v1 + 0.04f}, false);
            }
            w.Box(Finish::Trim, {u - kHatch - 0.06f, kFloor + kHatchHigh, v0 - 0.04f}, {u + kHatch + 0.06f, kFloor + kHatchHigh + 0.11f, v1 + 0.04f}, false);
        }
    };
    const auto rowAt = [&](int r) { return (static_cast<float>(r) - static_cast<float>(rows - 1) * 0.5f) * kApart; };
    for (int r = 0; r < rows; ++r)
    {
        const float u = rowAt(r);
        for (int m = 0; m < long_; ++m)
        {
            const float v0 = porch + static_cast<float>(m) * (kLength + kNeck);
            const float v1 = v0 + kLength;
            tube(Finish::Shell, u, kIn, kRadius - kIn, v0, v1, true);
            for (const float v : {v0 + 0.12f, (v0 + v1) * 0.5f, v1 - 0.12f})
            {
                tube(Finish::Trim, u, kRadius + 0.012f, 0.05f, v - 0.1f, v + 0.1f, false);
            }
            cap(u, v0 + 0.2f, v0 + 0.3f, true);
            cap(u, v1 - 0.3f, v1 - 0.2f, m + 1 < long_ || rows > 1);
            w.Box(Finish::Grate, {u - 1.12f, kFloor - 0.1f, v0 + 0.02f}, {u + 1.12f, kFloor, v1 - 0.02f});
            for (const float v : {v0 + 1.0f, v1 - 1.0f})
            {
                for (const float side : {-1.0f, 1.0f})
                {
                    w.Beam(Finish::DarkSteel, {u + side * 1.15f, 0.06f, v}, {u + side * 0.95f, centre - 1.35f, v}, 0.16f, 0.16f);
                    w.Box(Finish::DarkSteel, {u + side * 1.15f - 0.22f, 0.0f, v - 0.22f}, {u + side * 1.15f + 0.22f, 0.08f, v + 0.22f}, false);
                }
            }
            // Portholes along it, lit
            for (const float v : {v0 + 1.9f, v1 - 1.9f})
            {
                for (const float side : {-1.0f, 1.0f})
                {
                    w.Rod(Finish::DarkSteel, {u + side * (kRadius - 0.1f), centre + 0.25f, v}, {u + side * (kRadius + 0.05f), centre + 0.25f, v}, 0.8f);
                    w.Rod(Finish::Lit, {u + side * (kRadius - 0.05f), centre + 0.25f, v}, {u + side * (kRadius + 0.065f), centre + 0.25f, v}, 0.6f);
                }
            }
            // A neck on to the next
            if (m + 1 < long_)
            {
                tube(Finish::Rubber, u, 1.32f, 0.08f, v1 - 0.22f, v1 + kNeck + 0.22f, true);
                w.Box(Finish::Grate, {u - 0.7f, kFloor - 0.1f, v1 - 0.018f}, {u + 0.7f, kFloor, v1 + kNeck + 0.018f});
            }
            w.Lamp({u, centre + kIn - 0.3f, (v0 + v1) * 0.5f}, {0.0f, -1.0f, 0.0f}, kWarm, 9.0f, 7.5f, 120.0f, 170.0f);
            // What is in it
            const float mid = (v0 + v1) * 0.5f;
            switch (random.Int(0, 3))
            {
            case 0:
                w.Prop("bed_a", {u - 0.78f, kFloor, mid - 0.4f}, 0.0f);
                w.Prop("cabinet_a", {u + 0.88f, kFloor, mid + 0.9f}, 90.0f);
                break;
            case 1:
                w.Prop("lab_bench_a", {u + 0.85f, kFloor, mid}, 90.0f);
                w.Prop("rack_a", {u - 0.85f, kFloor, mid + 0.8f}, 0.0f);
                break;
            case 2:
                w.Prop("counter_a", {u - 0.88f, kFloor, mid}, -90.0f);
                w.Prop("bench", {u + 0.92f, kFloor, mid}, 90.0f);
                break;
            default:
                w.Prop("bunk_a", {u + 0.68f, kFloor, mid + 0.6f}, 0.0f);
                w.Prop("supply_chest", {u - 0.82f, kFloor, mid + 0.4f}, -90.0f);
                break;
            }
        }
        // Up to its hatch
        const int steps = static_cast<int>(std::ceil(kFloor / 0.18f));
        const float run = 0.28f * static_cast<float>(steps);
        w.Stair(u, porch - 1.2f - run, 1.3f, 0.0f, kFloor);
        w.Box(Finish::Grate, {u - 0.7f, kFloor - 0.1f, porch - 1.2f}, {u + 0.7f, kFloor - 0.003f, porch + 0.01f});
        for (const float side : {-1.0f, 1.0f})
        {
            w.Rail({u + side * 0.68f, kFloor, porch - 1.2f}, {u + side * 0.68f, kFloor, porch});
            w.Box(Finish::DarkSteel, {u + side * 0.6f - 0.05f, 0.0f, porch - 1.15f}, {u + side * 0.6f + 0.05f, kFloor - 0.1f, porch - 1.05f}, false);
        }
        w.Lamp({u, centre + kRadius + 0.35f, porch - 0.5f}, {0.0f, -1.0f, -0.1f}, kSodium, 12.0f, 8.0f, 90.0f, 150.0f);
        w.Beam(Finish::DarkSteel, {u, centre + kRadius, porch + 0.4f}, {u, centre + kRadius + 0.42f, porch - 0.4f}, 0.06f, 0.06f);
    }
    const float back = porch + static_cast<float>(long_) * (kLength + kNeck) - kNeck;
    if (rows > 1)
    {
        // A deck across behind them, from one row to the next, and steps down off it
        const float a = rowAt(0) - 1.2f;
        const float b = rowAt(rows - 1) + 1.2f;
        w.Box(Finish::Grate, {a, kFloor - 0.12f, back + 0.02f}, {b, kFloor, back + 1.8f});
        for (int r = 0; r < rows; ++r)
        {
            w.Box(Finish::Grate, {rowAt(r) - 0.7f, kFloor - 0.1f, back - 0.018f}, {rowAt(r) + 0.7f, kFloor - 0.002f, back + 0.018f}, false);
            for (const float side : {-1.0f, 1.0f})
            {
                w.Box(Finish::DarkSteel, {rowAt(r) + side * 0.9f - 0.07f, 0.0f, back + 1.55f}, {rowAt(r) + side * 0.9f + 0.07f, kFloor - 0.12f, back + 1.69f});
            }
        }
        w.Rail({a + 0.04f, kFloor, back + 1.76f}, {b - 0.04f, kFloor, back + 1.76f});
        w.Rail({a + 0.04f, kFloor, back + 0.06f}, {a + 0.04f, kFloor, back + 1.76f});
        w.Rail({b - 0.04f, kFloor, back + 0.06f}, {b - 0.04f, kFloor, back + 1.76f});
    }
    if (!name.empty())
    {
        w.Sign(name, {rowAt(0), kFloor + 2.5f, porch + 0.16f}, 0.0f, 0.28f, Sign::Style::Painted, 1.6f);
    }
    w.Roof(rowAt(0) - 1.2f, porch, rowAt(rows - 1) + 1.2f, back, centre + kIn * 0.6f);
}

} // namespace OutpostHalls
} // namespace pred
