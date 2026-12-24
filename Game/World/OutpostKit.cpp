#include "Game/World/OutpostKit.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/Cargo.h"
#include "Game/World/Outpost.h"
#include "Game/World/Vehicles.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace pred
{
namespace Outpost
{
const glm::vec3 kSodium{1.0f, 0.72f, 0.36f};
const glm::vec3 kFlood{0.92f, 0.95f, 1.0f};
const glm::vec3 kWarm{1.0f, 0.86f, 0.62f};

namespace
{
constexpr float kDegrees = 57.2957795f;

glm::quat Turn(float yaw) { return glm::angleAxis(glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f)); }

const char* NameOf(Finish finish)
{
    static constexpr const char* kNames[] = {"panel", "panel_dark", "trim", "warning", "white", "steel", "dark_steel", "rust", "concrete", "concrete_dark", "shell", "roofing", "grate",
                                             "rubber", "wood", "soil", "rock", "fx_glass", "fx_glass_dark", "fx_lit", "fx_lit_red", "fx_lit_blue", "orange", "red", "blue", "green"};
    return kNames[static_cast<size_t>(finish)];
}

} // namespace

glm::vec3 BoxColour(Random& random)
{
    static const glm::vec3 kBoxes[] = {{0.42f, 0.24f, 0.14f}, {0.18f, 0.32f, 0.36f}, {0.70f, 0.36f, 0.12f}, {0.32f, 0.33f, 0.30f}, {0.50f, 0.17f, 0.12f}, {0.28f, 0.35f, 0.24f}, {0.58f, 0.56f, 0.50f}};
    return kBoxes[random.Int(0, 6)];
}

MeshData Lathe(const std::vector<glm::vec2>& outline, const glm::vec3& middle, float thick, int sides, float from, float to)
{
    MeshData mesh;
    const float a0 = glm::radians(from);
    const float a1 = glm::radians(to);
    const bool whole = to - from > 359.9f;
    const auto at = [&](const glm::vec2& p, float a) { return middle + glm::vec3(p.x * std::sin(a), p.y, p.x * std::cos(a)); };
    const auto quad = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, const glm::vec3& na, const glm::vec3& nb, const glm::vec3& nc, const glm::vec3& nd)
    {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(MeshVertex{a, na, {0.0f, 0.0f}});
        mesh.vertices.push_back(MeshVertex{b, nb, {0.0f, 0.0f}});
        mesh.vertices.push_back(MeshVertex{c, nc, {0.0f, 0.0f}});
        mesh.vertices.push_back(MeshVertex{d, nd, {0.0f, 0.0f}});
        for (const glm::uvec3& t : {glm::uvec3(0, 1, 2), glm::uvec3(0, 2, 3)})
        {
            const glm::vec3 cross = glm::cross(mesh.vertices[base + t.y].position - mesh.vertices[base + t.x].position, mesh.vertices[base + t.z].position - mesh.vertices[base + t.x].position);
            if (glm::dot(cross, cross) < 1.0e-12f)
            {
                continue;
            }
            const bool round = glm::dot(cross, na + nb + nc + nd) > 0.0f;
            mesh.indices.insert(mesh.indices.end(), {base + t.x, base + (round ? t.y : t.z), base + (round ? t.z : t.y)});
        }
    };
    std::vector<glm::vec2> inner;
    for (size_t i = 0; i < outline.size(); ++i)
    {
        const glm::vec2 way = glm::normalize(outline[std::min(i + 1, outline.size() - 1)] - outline[i > 0 ? i - 1 : 0]);
        inner.push_back({std::max(0.0f, outline[i].x - way.y * thick), outline[i].y + way.x * thick});
    }
    for (int k = 0; k < sides; ++k)
    {
        const float p = glm::mix(a0, a1, static_cast<float>(k) / static_cast<float>(sides));
        const float q = glm::mix(a0, a1, static_cast<float>(k + 1) / static_cast<float>(sides));
        for (size_t i = 0; i + 1 < outline.size(); ++i)
        {
            const glm::vec2 way = glm::normalize(outline[i + 1] - outline[i]);
            const auto normal = [&](float a, float side) { return glm::vec3(way.y * std::sin(a), -way.x, way.y * std::cos(a)) * side; };
            quad(at(outline[i], p), at(outline[i], q), at(outline[i + 1], q), at(outline[i + 1], p), normal(p, 1.0f), normal(q, 1.0f), normal(q, 1.0f), normal(p, 1.0f));
            if (thick > 0.0f)
            {
                quad(at(inner[i], p), at(inner[i], q), at(inner[i + 1], q), at(inner[i + 1], p), normal(p, -1.0f), normal(q, -1.0f), normal(q, -1.0f), normal(p, -1.0f));
            }
        }
        if (thick > 0.0f)
        {
            // Its rims
            for (const size_t i : {size_t{0}, outline.size() - 1})
            {
                const glm::vec2 way = i == 0 ? outline[0] - outline[1] : outline[i] - outline[i - 1];
                const glm::vec2 w = glm::normalize(way);
                const auto normal = [&](float a) { return glm::vec3(w.x * std::sin(a), w.y, w.x * std::cos(a)); };
                quad(at(outline[i], p), at(outline[i], q), at(inner[i], q), at(inner[i], p), normal(p), normal(q), normal(q), normal(p));
            }
        }
        else
        {
            const glm::vec3 up{0.0f, 1.0f, 0.0f};
            // One that comes round to where it began is a ring, with nothing across it
            if (outline.back().x > 0.001f && glm::distance(outline.front(), outline.back()) > 1.0e-4f)
            {
                quad(at(outline.back(), p), at(outline.back(), q), middle + up * outline.back().y, middle + up * outline.back().y, up, up, up, up);
            }
        }
    }
    if (!whole && thick > 0.0f)
    {
        for (const float a : {a0, a1})
        {
            const glm::vec3 n = glm::vec3(std::cos(a), 0.0f, -std::sin(a)) * (a == a0 ? -1.0f : 1.0f);
            for (size_t i = 0; i + 1 < outline.size(); ++i)
            {
                quad(at(outline[i], a), at(outline[i + 1], a), at(inner[i + 1], a), at(inner[i], a), n, n, n, n);
            }
        }
    }
    return mesh;
}

bool Kit::Lit(float often)
{
    return random.Unit() < often * (style.abandoned ? style.lit * 0.6f : 1.0f);
}

ModelPart Kit::Part(Finish finish) const
{
    ModelPart part;
    const auto set = [&](const glm::vec3& colour, float rough, float metal, const char* surface = nullptr, float metres = 0.0f, float keep = 0.0f)
    {
        part.color = colour;
        part.roughness = rough;
        part.metallic = metal;
        if (surface != nullptr)
        {
            part.surface = surface;
            part.surfaceScale = metres;
            part.surfaceKeep = keep;
        }
    };
    const float dim = style.abandoned ? 0.2f : 1.0f;
    switch (finish)
    {
    case Finish::Panel: set(panel, 0.8f, 0.0f, "building_cladding", 4.0f, 0.2f); break;
    case Finish::PanelDark: set(panel * 0.62f, 0.8f, 0.0f, "building_cladding", 4.0f, 0.2f); break;
    case Finish::Trim: set(trim, 0.6f, 0.4f); break;
    case Finish::Warning: set(warning, 0.6f, 0.2f); break;
    case Finish::White: set({0.72f, 0.72f, 0.68f}, 0.6f, 0.1f); break;
    case Finish::Steel: set({0.36f, 0.38f, 0.40f}, 0.55f, 0.6f, "pipe_steel", 1.0f, 0.3f); break;
    case Finish::DarkSteel: set({0.17f, 0.18f, 0.19f}, 0.5f, 0.7f); break;
    case Finish::Rust: set({0.42f, 0.24f, 0.14f}, 0.8f, 0.3f, "pipe_steel", 1.0f, 0.3f); break;
    case Finish::Concrete: set(concrete, 0.9f, 0.0f, "concrete_slab", 6.0f, 0.3f); break;
    case Finish::ConcreteDark: set(concrete * 0.72f, 0.9f, 0.0f, "blast_wall", 4.0f, 0.3f); break;
    case Finish::Shell: set(panel * 1.1f, 0.6f, 0.2f, "habitat_shell", 3.0f, 0.2f); break;
    case Finish::Roofing: set(trim * 1.5f, 0.6f, 0.4f, "shed_roof", 3.0f, 0.2f); break;
    case Finish::Grate: set({0.24f, 0.25f, 0.26f}, 0.6f, 0.6f, "facility_stairs", 1.0f, 0.3f); break;
    case Finish::Rubber: set(glm::vec3(0.06f), 0.95f, 0.0f); break;
    case Finish::Wood: set({0.36f, 0.27f, 0.18f}, 0.85f, 0.0f, "tabletop", 1.5f, 0.3f); break;
    case Finish::Soil: set({0.16f, 0.12f, 0.08f}, 0.95f, 0.0f, "soil_cliff", 2.0f, 0.4f); break;
    case Finish::Rock: set({0.34f, 0.33f, 0.31f}, 0.95f, 0.0f, "rock_cliff", 3.0f, 0.5f); break;
    case Finish::Glass:
        set({0.55f, 0.66f, 0.68f}, 0.08f, 0.0f);
        part.glass = 0.55f;
        break;
    case Finish::GlassDark: set({0.05f, 0.07f, 0.08f}, 0.12f, 0.3f); break;
    case Finish::Lit:
        set(kWarm * dim, 0.3f, 0.0f);
        part.emissive = style.abandoned ? 0.0f : 1.6f;
        break;
    case Finish::LitRed:
        set(glm::vec3(1.0f, 0.12f, 0.08f) * dim, 0.3f, 0.0f);
        part.emissive = style.abandoned ? 0.0f : 5.0f;
        break;
    case Finish::LitBlue:
        set(glm::vec3(0.35f, 0.55f, 1.0f) * dim, 0.3f, 0.0f);
        part.emissive = style.abandoned ? 0.0f : 3.0f;
        break;
    case Finish::Orange: set({0.78f, 0.38f, 0.12f}, 0.6f, 0.2f); break;
    case Finish::Red: set({0.55f, 0.14f, 0.10f}, 0.6f, 0.2f); break;
    case Finish::Blue: set({0.18f, 0.28f, 0.40f}, 0.6f, 0.2f); break;
    case Finish::Green: set({0.22f, 0.32f, 0.22f}, 0.7f, 0.1f); break;
    }
    // Left to the weather
    if (style.abandoned && part.glass <= 0.0f && finish != Finish::Soil && finish != Finish::Rock && finish != Finish::Rust)
    {
        part.color *= 0.82f;
    }
    return part;
}

glm::vec3 Works::At(float u, float y, float v) const
{
    const float a = glm::radians(yaw);
    const float s = std::sin(a);
    const float c = std::cos(a);
    return {origin.x + c * u + s * v, kit.top + base + y, origin.y - s * u + c * v};
}

glm::vec2 Works::Ground(float u, float v) const
{
    const glm::vec3 at = At(u, 0.0f, v);
    return {at.x, at.z};
}

glm::vec3 Works::Way(const glm::vec3& way) const { return Turn(yaw) * way; }

void Works::Box(Finish finish, const glm::vec3& lo, const glm::vec3& hi, bool solid)
{
    Turned(finish, (lo + hi) * 0.5f, glm::abs(hi - lo), glm::vec3(0.0f), solid);
}

void Works::Turned(Finish finish, const glm::vec3& centre, const glm::vec3& size, const glm::vec3& turn, bool solid)
{
    ModelPart part = kit.Part(finish);
    part.name = std::string(NameOf(finish)) + "_" + std::to_string(kit.count++);
    part.shape = PartShape::Box;
    part.position = At(centre.x, centre.y, centre.z);
    part.size = size;
    if (yaw != 0.0f || turn != glm::vec3(0.0f))
    {
        const glm::quat whole = Turn(yaw) * Turn(turn.y) * glm::angleAxis(glm::radians(turn.x), glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(glm::radians(turn.z), glm::vec3(0.0f, 0.0f, 1.0f));
        part.rotation = turn.x == 0.0f && turn.z == 0.0f ? glm::vec3(0.0f, yaw + turn.y, 0.0f) : EulerDegreesFromMatrix(glm::mat4_cast(whole));
    }
    (solid ? kit.out.solid : kit.out.dressing).parts.push_back(std::move(part));
}

void Works::Round(Finish finish, const glm::vec3& foot, float diameter, float high, bool solid)
{
    ModelPart part = kit.Part(finish);
    part.name = std::string(NameOf(finish)) + "_" + std::to_string(kit.count++);
    part.shape = PartShape::Cylinder;
    part.position = At(foot.x, foot.y + high * 0.5f, foot.z);
    part.size = {diameter, high, diameter};
    (solid ? kit.out.solid : kit.out.dressing).parts.push_back(std::move(part));
}

void Works::Rod(Finish finish, const glm::vec3& a, const glm::vec3& b, float diameter, bool solid)
{
    const glm::vec3 way = b - a;
    const float length = glm::length(way);
    if (length < 0.005f)
    {
        return;
    }
    ModelPart part = kit.Part(finish);
    part.name = std::string(NameOf(finish)) + "_" + std::to_string(kit.count++);
    part.shape = PartShape::Cylinder;
    const glm::vec3 middle = (a + b) * 0.5f;
    part.position = At(middle.x, middle.y, middle.z);
    part.size = {diameter, length, diameter};
    const glm::vec3 to = Way(way / length);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    if (std::abs(to.y) < 0.99999f)
    {
        part.rotation = EulerDegreesFromMatrix(glm::mat4_cast(glm::angleAxis(std::acos(std::clamp(to.y, -1.0f, 1.0f)), glm::normalize(glm::cross(up, to)))));
    }
    (solid ? kit.out.solid : kit.out.dressing).parts.push_back(std::move(part));
}

void Works::Beam(Finish finish, const glm::vec3& a, const glm::vec3& b, float wide, float deep, bool solid)
{
    const glm::vec3 way = b - a;
    const float length = glm::length(way);
    if (length < 0.005f)
    {
        return;
    }
    // Its length along its own z
    const float heading = std::atan2(way.x, way.z) * kDegrees;
    const float climb = -std::asin(std::clamp(way.y / length, -1.0f, 1.0f)) * kDegrees;
    Turned(finish, (a + b) * 0.5f, {wide, deep, length}, {climb, std::abs(way.x) + std::abs(way.z) < 1.0e-4f ? 0.0f : heading, 0.0f}, solid);
}

void Works::Mesh(Finish finish, MeshData mesh, bool solid)
{
    if (mesh.vertices.empty())
    {
        return;
    }
    ModelPart part = kit.Part(finish);
    part.name = std::string(NameOf(finish)) + "_shape_" + std::to_string(kit.count++);
    part.shape = PartShape::Mesh;
    part.position = At(0.0f, 0.0f, 0.0f);
    part.rotation = {0.0f, yaw, 0.0f};
    part.size = glm::vec3(1.0f);
    part.solidMesh = solid;
    part.mesh = std::move(mesh);
    (solid ? kit.out.solid : kit.out.dressing).parts.push_back(std::move(part));
}

void Works::Mesh(Finish finish, const MeshData& mesh, const glm::mat4& place, bool solid, const glm::vec3* colour)
{
    MeshData placed;
    placed.Append(mesh, place);
    Mesh(finish, std::move(placed), solid);
    if (colour != nullptr)
    {
        ModelPart& part = (solid ? kit.out.solid : kit.out.dressing).parts.back();
        part.color = kit.style.abandoned ? glm::mix(*colour * 0.8f, glm::vec3(0.42f, 0.24f, 0.14f), 0.25f) : *colour;
    }
}

void Works::Bump(const glm::vec3& lo, const glm::vec3& hi)
{
    ModelPart part;
    part.name = "solid_" + std::to_string(kit.count++);
    part.shape = PartShape::Box;
    const glm::vec3 middle = (lo + hi) * 0.5f;
    part.position = At(middle.x, middle.y, middle.z);
    part.size = glm::abs(hi - lo);
    part.rotation = {0.0f, yaw, 0.0f};
    kit.out.solid.parts.push_back(std::move(part));
}

void Works::Wall(Finish outside, Finish inside, const glm::vec2& a, const glm::vec2& b, float y0, float y1, float thick, const std::vector<Gap>& gaps, float inward)
{
    const bool alongU = std::abs(b.x - a.x) > std::abs(b.y - a.y);
    const float from = alongU ? std::min(a.x, b.x) : std::min(a.y, b.y);
    const float to = alongU ? std::max(a.x, b.x) : std::max(a.y, b.y);
    const float line = alongU ? a.y : a.x;
    const auto slab = [&](float s0, float s1, float low, float high)
    {
        if (s1 - s0 < 0.01f || high - low < 0.01f)
        {
            return;
        }
        // Two skins, back to back
        const float half = thick * 0.5f;
        for (const bool in : {false, true})
        {
            const float t0 = in ? line : line - inward * half;
            const float t1 = in ? line + inward * half : line;
            const glm::vec3 lo = alongU ? glm::vec3(s0, low, std::min(t0, t1)) : glm::vec3(std::min(t0, t1), low, s0);
            const glm::vec3 hi = alongU ? glm::vec3(s1, high, std::max(t0, t1)) : glm::vec3(std::max(t0, t1), high, s1);
            Box(in ? inside : outside, lo, hi);
        }
    };
    std::vector<Gap> sorted = gaps;
    std::sort(sorted.begin(), sorted.end(), [](const Gap& x, const Gap& y) { return x.from < y.from; });
    float at = from;
    for (const Gap& gap : sorted)
    {
        const float g0 = std::max(gap.from, at);
        const float g1 = std::min(gap.to, to);
        if (g1 <= g0)
        {
            continue;
        }
        slab(at, g0, y0, y1);
        slab(g0, g1, y0, gap.low);
        slab(g0, g1, gap.high, y1);
        at = g1;
        if (!gap.frame)
        {
            continue;
        }
        // A frame round it, standing a little out of the wall either side
        const float deep = thick * 0.5f + 0.03f;
        const float bar = 0.07f;
        const auto trim = [&](float s0, float s1, float low, float high)
        {
            const glm::vec3 lo = alongU ? glm::vec3(s0, low, line - deep) : glm::vec3(line - deep, low, s0);
            const glm::vec3 hi = alongU ? glm::vec3(s1, high, line + deep) : glm::vec3(line + deep, high, s1);
            Box(Finish::Trim, lo, hi, false);
        };
        trim(g0 - 0.02f, g0 + bar, gap.low, gap.high - bar);
        trim(g1 - bar, g1 + 0.02f, gap.low, gap.high - bar);
        trim(g0 - 0.02f, g1 + 0.02f, gap.high - bar, gap.high + 0.02f);
        if (gap.low > y0 + 0.05f)
        {
            trim(g0 + bar, g1 - bar, gap.low - 0.02f, gap.low + bar);
        }
        if (gap.glass)
        {
            const glm::vec3 lo = alongU ? glm::vec3(g0 + bar, gap.low + bar, line - 0.012f) : glm::vec3(line - 0.012f, gap.low + bar, g0 + bar);
            const glm::vec3 hi = alongU ? glm::vec3(g1 - bar, gap.high - bar, line + 0.012f) : glm::vec3(line + 0.012f, gap.high - bar, g1 - bar);
            Box(Finish::Glass, lo, hi, false);
            Bump(lo, hi);
        }
    }
    slab(at, to, y0, y1);
}

void Works::Rail(const glm::vec3& a, const glm::vec3& b, bool solid)
{
    const float length = glm::distance(a, b);
    if (length < 0.05f)
    {
        return;
    }
    const glm::vec3 up{0.0f, 1.05f, 0.0f};
    const int bays = std::max(1, static_cast<int>(std::round(length / 1.6f)));
    for (int i = 0; i <= bays; ++i)
    {
        const glm::vec3 foot = glm::mix(a, b, static_cast<float>(i) / static_cast<float>(bays));
        Round(Finish::DarkSteel, foot, 0.05f, 1.03f, false);
    }
    Rod(Finish::Steel, a + up, b + up, 0.055f);
    Rod(Finish::Steel, a + up * 0.52f, b + up * 0.52f, 0.035f);
    if (solid && std::abs(a.y - b.y) < 0.01f)
    {
        const bool alongU = std::abs(b.x - a.x) > std::abs(b.z - a.z);
        const glm::vec3 grow = alongU ? glm::vec3(0.0f, 0.0f, 0.04f) : glm::vec3(0.04f, 0.0f, 0.0f);
        if (std::min(std::abs(b.x - a.x), std::abs(b.z - a.z)) < 0.02f)
        {
            Bump(glm::min(a, b) - grow, glm::max(a, b) + grow + up);
        }
    }
}

void Works::Stair(float u, float v, float wide, float low, float high, bool rails, float way)
{
    constexpr float kRise = 0.18f;
    constexpr float kRun = 0.28f;
    const int steps = std::max(1, static_cast<int>(std::ceil((high - low) / kRise)));
    const float rise = (high - low) / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i)
    {
        const float v0 = v + way * kRun * static_cast<float>(i);
        const float v1 = v0 + way * (kRun + (i + 1 < steps ? 0.03f : 0.0f));
        const float top = low + rise * static_cast<float>(i + 1);
        Box(Finish::Grate, {u - wide * 0.5f, top - 0.05f, std::min(v0, v1)}, {u + wide * 0.5f, top, std::max(v0, v1)}, false);
    }
    // Walked up as a slope
    const float run = kRun * static_cast<float>(steps);
    const float length = std::sqrt(run * run + (high - low) * (high - low));
    const float tip = -way * std::atan2(high - low, run) * kDegrees;
    {
        ModelPart part;
        part.name = "solid_stair_" + std::to_string(kit.count++);
        part.shape = PartShape::Box;
        const float sink = 0.1f;
        const glm::vec3 middle{u, (low + high) * 0.5f - sink * std::cos(glm::radians(tip)) + rise * 0.5f, v + way * run * 0.5f};
        part.position = At(middle.x, middle.y, middle.z);
        part.size = {wide, sink * 2.0f, length};
        part.rotation = EulerDegreesFromMatrix(glm::mat4_cast(Turn(yaw) * glm::angleAxis(glm::radians(tip), glm::vec3(1.0f, 0.0f, 0.0f))));
        kit.out.solid.parts.push_back(std::move(part));
    }
    for (const float side : {-1.0f, 1.0f})
    {
        const float x = u + side * (wide * 0.5f + 0.03f);
        Beam(Finish::DarkSteel, {x, low + 0.04f, v}, {x, high - 0.08f, v + way * run}, 0.05f, 0.24f);
        if (rails)
        {
            Rail({x, low + rise, v + way * 0.1f}, {x, high, v + way * run}, false);
        }
    }
}

void Works::Ladder(const glm::vec3& foot, float high, const glm::vec3& out)
{
    const glm::vec3 across{out.z, 0.0f, -out.x};
    for (const float side : {-0.24f, 0.24f})
    {
        Rod(Finish::Steel, foot + across * side, foot + across * side + glm::vec3(0.0f, high, 0.0f), 0.05f);
    }
    for (float y = 0.3f; y < high - 0.05f; y += 0.3f)
    {
        Rod(Finish::Steel, foot + across * -0.24f + glm::vec3(0.0f, y, 0.0f), foot + across * 0.24f + glm::vec3(0.0f, y, 0.0f), 0.03f);
    }
}

void Works::Prop(const std::string& name, const glm::vec3& at, float turn, bool solid)
{
    Standing thing;
    thing.name = name;
    thing.at = At(at.x, at.y, at.z);
    thing.yaw = yaw + turn;
    thing.solid = solid;
    kit.out.props.push_back(std::move(thing));
}

void Works::FenceRun(const glm::vec3& a, const glm::vec3& b, const std::string& kind, float gate)
{
    const glm::vec3 way = b - a;
    const float length = glm::length(way);
    const float turn = std::atan2(-way.z, way.x) * kDegrees;
    // The leaf at its end, the rest in even bays
    const float run = length - gate;
    const int bays = std::max(1, static_cast<int>(std::round(run / 2.5f)));
    const auto stand = [&](const char* what, float along, float stretch, bool solid)
    {
        Prop(kind + what, a + way * (along / length), turn, solid);
        kit.out.props.back().along = stretch;
    };
    const float bay = run / static_cast<float>(bays);
    for (int i = 0; i < bays; ++i)
    {
        stand("post", bay * static_cast<float>(i), 1.0f, false);
        stand("panel", bay * static_cast<float>(i), bay / 2.5f, true);
    }
    if (gate > 0.0f)
    {
        stand("post", run, 1.0f, false);
        stand("gate", run + 0.035f, gate - 0.07f, true);
    }
}

void Works::Container(const glm::vec3& at, float turn, const glm::vec3& colour, float length)
{
    Cargo::Place(kit.out.dressing, Cargo::ShippingContainer(length, kit.style.abandoned ? glm::mix(colour, glm::vec3(0.30f, 0.20f, 0.13f), 0.4f) : colour), At(at.x, at.y, at.z), yaw + turn, "container_");
    ModelPart part;
    part.name = "solid_container_" + std::to_string(kit.count++);
    part.position = At(at.x, at.y + 1.295f, at.z);
    part.size = {2.44f, 2.59f, length};
    part.rotation = {0.0f, yaw + turn, 0.0f};
    kit.out.solid.parts.push_back(std::move(part));
}

void Works::OpenContainer(const glm::vec3& at, float turn, const glm::vec3& colour, float length)
{
    ModelAsset box = Cargo::ShippingContainer(length, kit.style.abandoned ? glm::mix(colour, glm::vec3(0.30f, 0.20f, 0.13f), 0.4f) : colour);
    const auto ofDoor = [](const ModelPart& part)
    {
        for (const char* stem : {"container_door", "container_bar", "container_cam", "container_handle"})
        {
            if (part.name.rfind(stem, 0) == 0)
            {
                return true;
            }
        }
        return false;
    };
    std::vector<ModelPart> doors;
    for (const ModelPart& part : box.parts)
    {
        if (ofDoor(part))
        {
            doors.push_back(part);
        }
    }
    box.parts.erase(std::remove_if(box.parts.begin(), box.parts.end(), ofDoor), box.parts.end());
    const float l = length * 0.5f;
    // Each leaf swung right back against its side
    for (ModelPart part : doors)
    {
        const float side = part.position.x < 0.0f ? -1.0f : 1.0f;
        const glm::vec3 hinge{side * 1.25f, 0.0f, l + 0.03f};
        const float swing = side * 100.0f;
        part.position = hinge + Turn(swing) * (part.position - glm::vec3(side * 1.06f, 0.0f, l));
        part.rotation.y += swing;
        if (part.name == "container_door")
        {
            // On its hinges
            for (const float y : {0.4f, 1.3f, 2.2f})
            {
                ModelPart pin = part;
                pin.name = "container_hinge";
                pin.shape = PartShape::Box;
                pin.position = {side * 1.24f, y, l - 0.02f};
                pin.size = {0.12f, 0.14f, 0.14f};
                pin.rotation = glm::vec3(0.0f);
                pin.color *= 0.8f;
                box.parts.push_back(std::move(pin));
            }
        }
        box.parts.push_back(std::move(part));
    }
    Cargo::Place(kit.out.dressing, box, At(at.x, at.y, at.z), yaw + turn, "container_");
    const Works own{kit, Ground(at.x, at.z), yaw + turn, base + at.y};
    Works inside = own;
    inside.Bump({-1.22f, 0.0f, -l}, {-1.16f, 2.59f, l});
    inside.Bump({1.16f, 0.0f, -l}, {1.22f, 2.59f, l});
    inside.Bump({-1.22f, 0.0f, -l}, {1.22f, 2.59f, -l + 0.07f});
    inside.Bump({-1.22f, 2.5f, -l}, {1.22f, 2.59f, l});
    inside.Bump({-1.22f, 0.0f, -l}, {1.22f, 0.15f, l});
    Roof(at.x - 1.2f, at.z - l, at.x + 1.2f, at.z + l, at.y + 2.5f);
}

void Works::Whole(const ModelAsset& model, const glm::vec3& at, float turn, const std::string& prefix, const std::vector<std::string>& solid)
{
    const glm::vec3 where = At(at.x, at.y, at.z);
    const glm::mat4 place = glm::translate(glm::mat4(1.0f), where) * glm::mat4_cast(Turn(yaw + turn));
    for (ModelPart part : model.parts)
    {
        const bool bumped = std::any_of(solid.begin(), solid.end(), [&](const std::string& stem) { return part.name.rfind(stem, 0) == 0; });
        const glm::mat4 world = place * part.LocalMatrix();
        part.position = glm::vec3(world[3]);
        part.rotation = EulerDegreesFromMatrix(glm::mat4(glm::mat3(world)));
        part.solidMesh = bumped && part.shape == PartShape::Mesh;
        part.name = (part.name.rfind("fx_", 0) == 0 ? "fx_" : "") + prefix + part.name;
        if (kit.style.abandoned)
        {
            part.emissive = 0.0f;
        }
        (bumped ? kit.out.solid : kit.out.dressing).parts.push_back(std::move(part));
    }
}

void Works::Shuttle(const glm::vec3& at, float turn, bool open)
{
    static const std::shared_ptr<ModelAsset> model = Vehicles::Load("shuttle");
    if (model == nullptr)
    {
        return;
    }
    const auto posed = [&](float time)
    {
        ModelAsset held = Vehicles::Posed(*model, ::pred::Shuttle::kDoorsClip, time);
        // The crew's own things, and what shows its state
        held.parts.erase(std::remove_if(held.parts.begin(), held.parts.end(), [](const ModelPart& part)
                                        { return part.name.rfind("supply_", 0) == 0 || part.name.rfind("fx_supply_", 0) == 0 || part.name.rfind("fx_door_", 0) == 0 || part.name.rfind("solid_", 0) == 0; }),
                         held.parts.end());
        return held;
    };
    static const ModelAsset down = posed(0.0f);
    static const ModelAsset shut = posed(::pred::Shuttle::kRampShut);
    Whole(open ? down : shut, at, turn, "parked_", {"shuttle_paint", "shuttle_casing", "shuttle_deck", "shuttle_trim", "ramp_shuttle_deck", "ramp_shuttle_paint"});
}

void Works::Grow(const std::string& name, const glm::vec3& at, float size)
{
    Standing thing;
    thing.name = name;
    thing.at = At(at.x, at.y, at.z);
    thing.yaw = kit.random.Range(0.0f, 360.0f);
    thing.size = size;
    thing.variant = kit.random.Int(0, 3);
    kit.out.props.push_back(std::move(thing));
}

void Works::Vehicle(const std::string& name, const glm::vec3& at, float turn)
{
    static const glm::vec3 kPaints[] = {{0.70f, 0.70f, 0.66f}, {0.78f, 0.52f, 0.14f}, {0.30f, 0.38f, 0.44f}, {0.52f, 0.18f, 0.12f}, {0.34f, 0.38f, 0.32f}};
    Standing thing;
    thing.name = "vehicle_" + name;
    thing.at = At(at.x, at.y, at.z);
    thing.yaw = yaw + turn;
    thing.shaped = true;
    thing.tint = kPaints[kit.random.Int(0, 4)];
    if (kit.style.abandoned)
    {
        thing.tint = glm::mix(thing.tint * 0.6f, glm::vec3(0.42f, 0.24f, 0.14f), 0.3f);
    }
    kit.out.props.push_back(std::move(thing));
}

void Works::Drums(const glm::vec3& at, int howMany)
{
    const glm::vec3 colour = kit.random.Chance(0.5f) ? kit.warning * 0.9f : glm::vec3(0.18f, 0.28f, 0.4f);
    for (int i = 0; i < howMany; ++i)
    {
        const glm::vec3 c = at + glm::vec3(0.66f * static_cast<float>(i % 3), 0.0f, 0.66f * static_cast<float>(i / 3));
        Cargo::Place(kit.out.dressing, Cargo::Drum(kit.style.abandoned ? glm::mix(colour, glm::vec3(0.42f, 0.24f, 0.14f), 0.5f) : colour), At(c.x, c.y, c.z), kit.random.Range(0.0f, 360.0f), "barrel_");
        Bump(c + glm::vec3(-0.27f, 0.0f, -0.27f), c + glm::vec3(0.27f, 0.88f, 0.27f));
    }
}

void Works::Pallets(const glm::vec3& at, int high)
{
    constexpr float kLoad = 0.95f;
    constexpr float kEach = 0.144f + kLoad + 0.006f;
    for (int i = 0; i < high; ++i)
    {
        Cargo::Place(kit.out.dressing, Cargo::WrappedPallet(kLoad), At(at.x, at.y + kEach * static_cast<float>(i), at.z), yaw + kit.random.Range(-4.0f, 4.0f), "pallet_");
    }
    Bump(at + glm::vec3(-0.6f, 0.0f, -0.5f), at + glm::vec3(0.6f, kEach * static_cast<float>(high), 0.5f));
}

void Works::Lamp(const glm::vec3& at, const glm::vec3& way, const glm::vec3& colour, float intensity, float range, float inner, float outer, bool head, float hang)
{
    const bool lit = kit.random.Unit() < kit.style.lit;
    const glm::vec3 place = At(at.x, at.y, at.z);
    // Past as many as there are fittings for, only the glow
    if (lit && kit.out.lamps.size() < kMaxLamps)
    {
        kit.out.lamps.push_back({place, glm::normalize(Way(way)), colour, intensity, range, inner, outer});
    }
    if (head)
    {
        ModelPart glow = kit.Part(Finish::Lit);
        glow.name = "fx_lamp_head_" + std::to_string(kit.count++);
        glow.color = lit ? colour : colour * 0.2f;
        glow.emissive = lit ? 3.5f : 0.0f;
        glow.position = place - glm::vec3(0.0f, 0.08f, 0.0f);
        glow.size = {0.5f, 0.08f, 0.32f};
        glow.rotation = {0.0f, yaw, 0.0f};
        kit.out.dressing.parts.push_back(std::move(glow));
        Box(Finish::DarkSteel, at - glm::vec3(0.3f, 0.045f, 0.2f), at + glm::vec3(0.3f, 0.1f, 0.2f), false);
        // What it hangs by
        for (const float u : hang > 0.0f ? std::vector<float>{-0.2f, 0.2f} : std::vector<float>{})
        {
            Rod(Finish::DarkSteel, at + glm::vec3(u, 0.09f, 0.0f), at + glm::vec3(u, 0.1f + hang, 0.0f), 0.025f);
        }
    }
}

void Works::Post(const glm::vec3& foot, const glm::vec3& reach, float high, const glm::vec3& colour, float intensity, float range)
{
    Round(Finish::ConcreteDark, foot, 0.5f, 0.16f, false);
    Round(Finish::DarkSteel, foot, 0.17f, high);
    const glm::vec3 end = foot + reach + glm::vec3(0.0f, high - 0.1f, 0.0f);
    Beam(Finish::DarkSteel, foot + glm::vec3(0.0f, high - 0.1f, 0.0f), end, 0.1f, 0.1f);
    Lamp(end - glm::vec3(0.0f, 0.12f, 0.0f), {0.0f, -1.0f, 0.0f}, colour, intensity, range, 70.0f, 125.0f);
}

void Works::Sign(const std::string& text, const glm::vec3& at, float turn, float high, KestrelStation::Sign::Style style, float most)
{
    if (text.empty())
    {
        return;
    }
    KestrelStation::Sign sign;
    sign.id = "sign_" + std::to_string(kit.out.signs.size());
    sign.lines = {text};
    sign.at = At(at.x, at.y, at.z);
    // Its way round goes by where it faces: +z at nothing
    sign.yaw = yaw + turn + 180.0f;
    sign.height = high;
    sign.width = std::min(most, std::max(3.0f * high, (0.62f * static_cast<float>(text.size()) + 1.4f) * high / 0.8f));
    sign.style = style;
    kit.out.signs.push_back(std::move(sign));
}

void Works::Beacon(const glm::vec3& at)
{
    Box(Finish::DarkSteel, at - glm::vec3(0.2f, 0.0f, 0.2f), at + glm::vec3(0.2f, 0.12f, 0.2f), false);
    Box(Finish::Red, at + glm::vec3(-0.15f, 0.12f, -0.15f), at + glm::vec3(0.15f, 0.38f, 0.15f), false);
    if (kit.Lit())
    {
        kit.out.beacons.push_back(At(at.x, at.y + 0.26f, at.z));
    }
}

void Works::Roof(float u0, float v0, float u1, float v1, float high, bool open)
{
    // In strips where it stands askew
    const float turned = std::abs(std::remainder(yaw, 90.0f));
    const int strips = turned < 0.5f ? 1 : std::max(1, static_cast<int>(std::ceil(std::max(u1 - u0, v1 - v0) / 5.0f)));
    for (int i = 0; i < strips; ++i)
    {
        for (int j = 0; j < strips; ++j)
        {
            const float n = static_cast<float>(strips);
            const float a0 = glm::mix(u0, u1, static_cast<float>(i) / n);
            const float a1 = glm::mix(u0, u1, static_cast<float>(i + 1) / n);
            const float b0 = glm::mix(v0, v1, static_cast<float>(j) / n);
            const float b1 = glm::mix(v0, v1, static_cast<float>(j + 1) / n);
            glm::vec2 lo = Ground((a0 + a1) * 0.5f, (b0 + b1) * 0.5f);
            glm::vec2 hi = lo;
            if (strips == 1)
            {
                lo = glm::min(Ground(a0, b0), Ground(a1, b1));
                hi = glm::max(Ground(a0, b0), Ground(a1, b1));
            }
            else
            {
                const float reach = std::max(a1 - a0, b1 - b0) * 0.55f;
                lo -= glm::vec2(reach);
                hi += glm::vec2(reach);
            }
            kit.out.roofs.push_back({{lo.x, lo.y, hi.x, hi.y}, kit.top + base + high, open});
        }
    }
}

void Works::Steam(const glm::vec3& at, float strength)
{
    if (!kit.style.abandoned)
    {
        kit.out.plumes.push_back(glm::vec4(At(at.x, at.y, at.z), strength));
    }
}

void Works::Floor(OutpostGround::Kind kind, float u0, float v0, float u1, float v1)
{
    kit.ground.Put(kind, {Ground(u0, v0), Ground(u1, v0), Ground(u1, v1), Ground(u0, v1)});
}

} // namespace Outpost
} // namespace pred
