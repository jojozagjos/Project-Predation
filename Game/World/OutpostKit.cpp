#include "Game/World/OutpostKit.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/Cargo.h"
#include "Game/World/Outpost.h"
#include "Game/World/PropKit.h"
#include "Game/World/Vehicles.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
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

MeshData Sweep(const std::vector<glm::vec3>& line, const glm::vec3& across, float radius, int sides)
{
    MeshData mesh;
    const auto stride = static_cast<uint32_t>(sides + 1);
    for (size_t i = 0; i < line.size(); ++i)
    {
        const glm::vec3 along = glm::normalize(line[std::min(i + 1, line.size() - 1)] - line[i > 0 ? i - 1 : 0]);
        const glm::vec3 up = glm::cross(along, across);
        for (int k = 0; k <= sides; ++k)
        {
            const float a = 6.2831853f * static_cast<float>(k) / static_cast<float>(sides);
            const glm::vec3 out = up * std::cos(a) + across * std::sin(a);
            mesh.vertices.push_back(MeshVertex{line[i] + out * radius, out, {static_cast<float>(k) / static_cast<float>(sides), static_cast<float>(i)}});
        }
        for (uint32_t k = 0; i > 0 && k + 1 < stride; ++k)
        {
            const auto b = static_cast<uint32_t>(i) * stride + k;
            const uint32_t a = b - stride;
            const glm::vec3 cross = glm::cross(mesh.vertices[b].position - mesh.vertices[a].position, mesh.vertices[a + 1].position - mesh.vertices[a].position);
            const bool round = glm::dot(cross, mesh.vertices[a].normal) > 0.0f;
            const uint32_t p = round ? b : a + 1;
            const uint32_t q = round ? a + 1 : b;
            mesh.indices.insert(mesh.indices.end(), {a, p, q, b + 1, q, p});
        }
    }
    return mesh;
}

MeshData Tube(const std::vector<glm::vec3>& corners, float radius, float bend, int sides)
{
    // Its corners rounded off first
    std::vector<glm::vec3> line;
    for (size_t i = 0; i < corners.size(); ++i)
    {
        if (i == 0 || i + 1 == corners.size() || bend <= 0.0f)
        {
            line.push_back(corners[i]);
            continue;
        }
        const glm::vec3 in = corners[i] - corners[i - 1];
        const glm::vec3 out = corners[i + 1] - corners[i];
        const glm::vec3 a = glm::normalize(in);
        const glm::vec3 b = glm::normalize(out);
        const float turn = std::acos(std::clamp(glm::dot(a, b), -1.0f, 1.0f));
        if (turn < 0.02f)
        {
            line.push_back(corners[i]);
            continue;
        }
        const float back = std::min({bend * std::tan(turn * 0.5f), glm::length(in) * 0.49f, glm::length(out) * 0.49f});
        const float round = back / std::tan(turn * 0.5f);
        const glm::vec3 inward = glm::normalize(b - a);
        const glm::vec3 centre = corners[i] + inward * (round / std::cos(turn * 0.5f));
        const glm::vec3 from = corners[i] - a * back - centre;
        const glm::vec3 axis = glm::normalize(glm::cross(a, b));
        const int steps = std::max(3, static_cast<int>(std::ceil(turn / 0.2f)));
        for (int k = 0; k <= steps; ++k)
        {
            line.push_back(centre + glm::angleAxis(turn * static_cast<float>(k) / static_cast<float>(steps), axis) * from);
        }
    }
    MeshData mesh;
    const auto stride = static_cast<uint32_t>(sides + 1);
    glm::vec3 across{0.0f};
    float along = 0.0f;
    for (size_t i = 0; i < line.size(); ++i)
    {
        const glm::vec3 way = glm::normalize(line[std::min(i + 1, line.size() - 1)] - line[i > 0 ? i - 1 : 0]);
        // Carried on from the ring before, so that it never twists
        across = i == 0 ? glm::cross(way, std::abs(way.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)) : across - way * glm::dot(across, way);
        across = glm::normalize(across);
        const glm::vec3 up = glm::cross(way, across);
        along += i > 0 ? glm::distance(line[i], line[i - 1]) : 0.0f;
        for (int k = 0; k <= sides; ++k)
        {
            const float a = 6.2831853f * static_cast<float>(k) / static_cast<float>(sides);
            const glm::vec3 out = across * std::cos(a) + up * std::sin(a);
            mesh.vertices.push_back(MeshVertex{line[i] + out * radius, out, {static_cast<float>(k) / static_cast<float>(sides), along}});
        }
        for (uint32_t k = 0; i > 0 && k + 1 < stride; ++k)
        {
            const auto b = static_cast<uint32_t>(i) * stride + k;
            const uint32_t a = b - stride;
            mesh.indices.insert(mesh.indices.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
    // Shut at both ends
    for (const bool last : {false, true})
    {
        const glm::vec3 end = last ? line.back() : line.front();
        const glm::vec3 way = last ? glm::normalize(line.back() - line[line.size() - 2]) : glm::normalize(line.front() - line[1]);
        const auto ring = static_cast<uint32_t>(last ? (line.size() - 1) * stride : 0);
        const auto middle = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(MeshVertex{end, way, {0.5f, 0.5f}});
        for (uint32_t k = 0; k < stride; ++k)
        {
            mesh.vertices.push_back(MeshVertex{mesh.vertices[ring + k].position, way, {0.5f, 0.5f}});
        }
        for (uint32_t k = 0; k + 1 < stride; ++k)
        {
            const uint32_t p = middle + 1 + (last ? k : k + 1);
            const uint32_t q = middle + 1 + (last ? k + 1 : k);
            mesh.indices.insert(mesh.indices.end(), {middle, p, q});
        }
    }
    return mesh;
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
        set({0.10f, 0.13f, 0.135f}, 0.06f, 1.0f);
        part.glass = 0.3f;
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

void Works::Ball(Finish finish, const glm::vec3& at, float diameter)
{
    ModelPart part = kit.Part(finish);
    part.name = std::string(NameOf(finish)) + "_" + std::to_string(kit.count++);
    part.shape = PartShape::Sphere;
    part.position = At(at.x, at.y, at.z);
    part.size = glm::vec3(diameter);
    kit.out.dressing.parts.push_back(std::move(part));
}

void Works::Pipe(Finish finish, const std::vector<glm::vec3>& line, float diameter, float bend, bool solid)
{
    Mesh(finish, Tube(line, diameter * 0.5f, bend, diameter > 0.3f ? 24 : 14), solid);
}

void Works::Flange(const glm::vec3& at, const glm::vec3& way, float diameter)
{
    const glm::vec3 along = glm::normalize(way);
    const float thick = 0.02f + diameter * 0.09f;
    for (const float side : {-1.0f, 1.0f})
    {
        Rod(Finish::DarkSteel, at + along * (side * 0.006f), at + along * (side * (thick + 0.006f)), diameter * 1.5f + 0.02f);
    }
    const glm::vec3 across = glm::normalize(glm::cross(along, std::abs(along.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
    const glm::vec3 up = glm::cross(along, across);
    const int bolts = diameter > 0.3f ? 12 : 6;
    for (int i = 0; i < bolts; ++i)
    {
        const float a = 6.2831853f * (static_cast<float>(i) + 0.5f) / static_cast<float>(bolts);
        const glm::vec3 out = at + (across * std::cos(a) + up * std::sin(a)) * (diameter * 0.63f + 0.004f);
        Rod(Finish::Steel, out - along * (thick + 0.03f), out + along * (thick + 0.03f), 0.012f + diameter * 0.07f);
    }
}

void Works::Strand(const glm::vec3& a, const glm::vec3& b, float sag, float apart)
{
    const glm::vec3 way = b - a;
    const float length = glm::length(way);
    const int bulbs = std::max(2, static_cast<int>(std::round(length / apart)));
    const int parts = bulbs * 4;
    const auto at = [&](float t) { return a + way * t - glm::vec3(0.0f, sag * 4.0f * t * (1.0f - t), 0.0f); };
    std::vector<glm::vec3> line;
    for (int i = 0; i <= parts; ++i)
    {
        line.push_back(at(static_cast<float>(i) / static_cast<float>(parts)));
    }
    Mesh(Finish::Rubber, Tube(line, 0.011f, 0.0f, 6));
    for (int i = 0; i < bulbs; ++i)
    {
        // A holder clamped on the cable, the bulb screwed up into it
        const glm::vec3 pin = at((static_cast<float>(i) + 0.5f) / static_cast<float>(bulbs));
        Mesh(Finish::Rubber, Lathe({{0.031f, -0.085f}, {0.034f, -0.06f}, {0.024f, -0.01f}, {0.017f, 0.02f}, {0.004f, 0.024f}}, pin, 0.0f, 10));
        Mesh(kit.Lit(0.95f) ? Finish::Lit : Finish::GlassDark,
             Lathe({{0.002f, -0.2f}, {0.026f, -0.194f}, {0.044f, -0.175f}, {0.051f, -0.15f}, {0.044f, -0.122f}, {0.03f, -0.098f}, {0.026f, -0.08f}}, pin, 0.0f, 12));
    }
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
        Round(Finish::DarkSteel, foot, 0.13f, 0.014f, false);
        Round(Finish::Steel, foot + glm::vec3(0.0f, 0.014f, 0.0f), 0.075f, 0.02f, false);
    }
    // A plate along its foot, so nothing is kicked off the edge
    if (std::abs(a.y - b.y) < 0.02f && length > 0.5f)
    {
        const glm::vec3 low{0.0f, 0.075f, 0.0f};
        Beam(Finish::DarkSteel, a + low, b + low, 0.012f, 0.11f);
    }
    Rod(Finish::Steel, a + up, b + up, 0.055f);
    Rod(Finish::Steel, a + up * 0.52f, b + up * 0.52f, 0.035f);
    // Rounded off where it ends, and where it meets the next
    for (const glm::vec3& end : {a, b})
    {
        Ball(Finish::Steel, end + up, 0.074f);
        Ball(Finish::DarkSteel, end + up * 0.52f, 0.066f);
    }
    if (solid)
    {
        // Up a slope as well, and whichever way it runs
        const glm::vec3 way = (b - a) / length;
        const glm::vec3 middle = (a + b + up) * 0.5f;
        const glm::quat turn = Turn(yaw + std::atan2(way.x, way.z) * kDegrees) * glm::angleAxis(-std::asin(std::clamp(way.y, -1.0f, 1.0f)), glm::vec3(1.0f, 0.0f, 0.0f));
        ModelPart part;
        part.name = "solid_rail_" + std::to_string(kit.count++);
        part.shape = PartShape::Box;
        part.position = At(middle.x, middle.y, middle.z);
        part.size = {0.08f, up.y * std::sqrt(1.0f - way.y * way.y), length};
        part.rotation = EulerDegreesFromMatrix(glm::mat4_cast(turn));
        kit.out.solid.parts.push_back(std::move(part));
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
        // A nosing along its front, and what it is bolted to the sides by
        Box(Finish::Steel, {u - wide * 0.5f + 0.012f, top - 0.06f, std::min(v0 - way * 0.012f, v0 + way * 0.022f)}, {u + wide * 0.5f - 0.012f, top + 0.008f, std::max(v0 - way * 0.012f, v0 + way * 0.022f)}, false);
        for (const float side : {-1.0f, 1.0f})
        {
            const float x = u + side * wide * 0.5f;
            Box(Finish::DarkSteel, {std::min(x, x - side * 0.045f), top - 0.062f, std::min(v0 + way * 0.05f, v1 - way * 0.05f)}, {std::max(x, x - side * 0.045f), top - 0.05f, std::max(v0 + way * 0.05f, v1 - way * 0.05f)}, false);
        }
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
            Rail({x, low + rise, v + way * 0.1f}, {x, high, v + way * run});
        }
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
    if (name == "noticeboard")
    {
        for (const PropKit::Pin& pin : PropKit::Pins(kit.random.Next()))
        {
            Standing sheet;
            sheet.name = pin.name;
            sheet.at = At(at.x, at.y, at.z) + Turn(yaw + turn) * pin.at;
            sheet.yaw = yaw + turn;
            sheet.solid = false;
            kit.out.props.push_back(std::move(sheet));
        }
    }
    if (name == "shelving" || name == "workbench")
    {
        Stock(name, at, turn);
    }
}

void Works::Stock(const std::string& name, const glm::vec3& at, float turn)
{
    struct Thing
    {
        const char* name;
        float wide;
        float high;
        float off; // most it stands off the middle
        int often;
        bool stacks;
    };
    static constexpr Thing kShelved[] = {{"carton_a", 0.42f, 0.28f, 0.08f, 5, true},   {"carton_b", 0.32f, 0.2f, 0.08f, 4, true},    {"tote", 0.58f, 0.275f, 0.04f, 4, true},
                                         {"toolbox", 0.5f, 0.27f, 0.1f, 1, false},     {"jerrycan", 0.36f, 0.47f, 0.12f, 1, false}, {"cans", 0.37f, 0.15f, 0.08f, 2, false}};
    static constexpr Thing kBenched[] = {{"set_motor", 0.5f, 0.17f, 0.04f, 2, false}, {"set_tin", 0.12f, 0.22f, 0.1f, 3, false}, {"toolbox", 0.5f, 0.27f, 0.05f, 2, false},
                                         {"cans", 0.37f, 0.15f, 0.05f, 2, false},     {"set_papers", 0.36f, 0.02f, 0.05f, 2, false}};
    const bool shelves = name == "shelving";
    const std::span<const Thing> things = shelves ? std::span<const Thing>(kShelved) : std::span<const Thing>(kBenched);
    // Its own rolls, by where it stands
    const glm::vec3 world = At(at.x, at.y, at.z);
    Random draw(static_cast<uint32_t>(std::lround(world.x * 16.0f)) * 73856093u ^ static_cast<uint32_t>(std::lround(world.z * 16.0f)) * 19349663u ^ static_cast<uint32_t>(std::lround(world.y * 4.0f)) * 83492791u);
    int all = 0;
    for (const Thing& thing : things)
    {
        all += thing.often;
    }
    const float a = glm::radians(turn);
    const auto put = [&](const Thing& thing, float x, float y, float z, float crooked)
    { Prop(thing.name, at + glm::vec3(x * std::cos(a) + z * std::sin(a), y, -x * std::sin(a) + z * std::cos(a)), turn + crooked, false); };
    for (const float y : shelves ? std::vector<float>{0.15f, 0.8f, 1.45f} : std::vector<float>{0.9f})
    {
        const float end = shelves ? 0.96f : 0.5f;
        for (float x = -0.94f + draw.Range(0.0f, 0.15f); x < end - 0.12f;)
        {
            if (draw.Chance(shelves ? 0.2f : 0.45f))
            {
                x += draw.Range(0.2f, 0.5f);
                continue;
            }
            int roll = draw.Int(0, all - 1);
            const Thing* thing = things.data();
            while (roll >= thing->often)
            {
                roll -= thing->often;
                ++thing;
            }
            if (x + thing->wide > end)
            {
                break;
            }
            const float z = draw.Range(-thing->off, thing->off);
            const float crooked = draw.Range(-3.0f, 3.0f);
            put(*thing, x + thing->wide * 0.5f, y, z, crooked);
            if (thing->stacks && draw.Chance(0.4f) && thing->high < 0.29f)
            {
                put(*thing, x + thing->wide * 0.5f, y + thing->high, z, crooked + draw.Range(-3.0f, 3.0f));
            }
            x += thing->wide + draw.Range(0.02f, 0.12f);
        }
    }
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
        // Its footing a little proud of the ground
        Prop(kind + what, a + way * (along / length) + glm::vec3(0.0f, 0.02f, 0.0f), turn, solid);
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

bool Works::Lamp(const glm::vec3& at, const glm::vec3& way, const glm::vec3& colour, float intensity, float range, float inner, float outer, bool head, float hang)
{
    const bool lit = kit.random.Unit() < kit.style.lit;
    const glm::vec3 to = glm::normalize(way);
    const float flat = std::sqrt(to.x * to.x + to.z * to.z);
    // Under what it hangs from, a hand over where it was asked for
    const float eye = at.y + 0.1f;
    glm::vec3 from = at;
    if (head && flat > 0.4f)
    {
        const float size = range > 40.0f ? 1.3f : range > 18.0f ? 1.0f : 0.7f;
        const glm::vec3 pin{at.x, eye - 0.36f * size, at.z};
        Fit(Fitting::Flood, pin, std::atan2(to.x, to.z) * kDegrees, -std::asin(std::clamp(to.y, -1.0f, 1.0f)) * kDegrees, size, colour, lit);
        from = pin + to * 0.27f * size;
    }
    else if (head && hang > 0.0f && range < 14.0f)
    {
        Fit(Fitting::Panel, at + glm::vec3(0.0f, 0.022f, 0.0f), 0.0f, 0.0f, 1.0f, colour, lit);
        from = at - glm::vec3(0.0f, 0.05f, 0.0f);
    }
    else if (head)
    {
        const float size = range >= 14.0f ? 1.0f : 0.66f;
        const glm::vec3 foot{at.x, eye - 0.33f * size, at.z};
        Fit(Fitting::Bay, foot, 0.0f, 0.0f, size, colour, lit);
        from = foot - glm::vec3(0.0f, 0.07f * size, 0.0f);
    }
    if (head && hang > 0.0f)
    {
        const bool pair = flat <= 0.4f && range < 14.0f;
        for (const float u : pair ? std::vector<float>{-0.3f, 0.3f} : std::vector<float>{0.0f})
        {
            Rod(Finish::DarkSteel, {at.x + u, eye - 0.01f, at.z}, {at.x + u, eye + hang, at.z}, 0.025f);
        }
    }
    // Past as many as there are fittings for, only the glow
    if (lit && kit.out.lamps.size() < kMaxLamps)
    {
        kit.out.lamps.push_back({At(from.x, from.y, from.z), Way(to), colour, intensity, range, inner, outer});
    }
    return lit;
}

bool Works::WallLamp(const glm::vec3& at, const glm::vec3& root, const glm::vec3& way, const glm::vec3& colour, float intensity, float range, float inner, float outer)
{
    const float high = at.y + 0.32f;
    std::vector<glm::vec3> line;
    if (root.y > 0.0f && std::abs(root.y - high) > 0.1f)
    {
        line.push_back(root);
    }
    else
    {
        // A plate on the wall, bolted
        const glm::vec3 foot{root.x, high, root.z};
        const glm::vec3 out = glm::normalize(glm::vec3(at.x - root.x, 0.0f, at.z - root.z));
        Rod(Finish::DarkSteel, foot - out * 0.02f, foot + out * 0.02f, 0.17f);
        for (const float s : {-0.055f, 0.055f})
        {
            Rod(Finish::Steel, foot + out * 0.015f + glm::vec3(0.0f, s, 0.0f), foot + out * 0.03f + glm::vec3(0.0f, s, 0.0f), 0.022f);
        }
    }
    line.push_back({root.x, high, root.z});
    line.push_back({at.x, high, at.z});
    line.push_back({at.x, at.y + 0.075f, at.z});
    Pipe(Finish::DarkSteel, line, 0.05f, 0.14f);
    return Lamp(at, way, colour, intensity, range, inner, outer);
}

void Works::Fit(Fitting fitting, const glm::vec3& at, float turn, float tip, float size, const glm::vec3& colour, bool lit)
{
    struct Kind
    {
        const char* name;
        PartShape shape;
        glm::vec3 glass; // its middle, in the model
        glm::vec3 spread;
    };
    static const Kind kKinds[] = {{"lamp_street", PartShape::Box, {0.0f, -0.061f, 0.44f}, {0.2f, 0.01f, 0.4f}},
                                  {"lamp_flood", PartShape::Box, {0.0f, 0.0f, 0.054f}, {0.444f, 0.304f, 0.012f}},
                                  {"lamp_bay", PartShape::Cylinder, {0.0f, -0.006f, 0.0f}, {0.4f, 0.014f, 0.4f}},
                                  {"lamp_panel", PartShape::Box, {0.0f, 0.0f, 0.0f}, {0.95f, 0.012f, 0.172f}}};
    const Kind& kind = kKinds[static_cast<size_t>(fitting)];
    Prop(kind.name, at, turn, false);
    kit.out.props.back().tip = tip;
    kit.out.props.back().size = size;
    if (fitting == Fitting::Flood)
    {
        Prop("lamp_yoke", at, turn, false);
        kit.out.props.back().size = size;
    }
    const glm::quat whole = Turn(yaw + turn) * glm::angleAxis(glm::radians(tip), glm::vec3(1.0f, 0.0f, 0.0f));
    ModelPart glow = kit.Part(Finish::Lit);
    glow.name = "fx_lamp_head_" + std::to_string(kit.count++);
    glow.shape = kind.shape;
    glow.color = lit ? colour : glm::vec3(0.3f, 0.3f, 0.29f);
    glow.emissive = lit ? 3.5f : 0.0f;
    glow.position = At(at.x, at.y, at.z) + whole * (kind.glass * size);
    glow.size = kind.spread * size;
    glow.rotation = tip == 0.0f ? glm::vec3(0.0f, yaw + turn, 0.0f) : EulerDegreesFromMatrix(glm::mat4_cast(whole));
    kit.out.dressing.parts.push_back(std::move(glow));
}

void Works::Post(const glm::vec3& foot, const glm::vec3& reach, float high, const glm::vec3& colour, float intensity, float range)
{
    // A tapered pole on a bolted foot, its arm swept out from the top
    Round(Finish::ConcreteDark, foot, 0.5f, 0.16f, false);
    Round(Finish::DarkSteel, foot + glm::vec3(0.0f, 0.16f, 0.0f), 0.34f, 0.025f, false);
    for (int i = 0; i < 4; ++i)
    {
        const float a = 1.5707963f * (static_cast<float>(i) + 0.5f);
        Round(Finish::Steel, foot + glm::vec3(0.135f * std::cos(a), 0.18f, 0.135f * std::sin(a)), 0.03f, 0.035f, false);
    }
    Mesh(Finish::DarkSteel, Lathe({{0.095f, 0.18f}, {0.088f, 1.2f}, {0.078f, 1.24f}, {0.045f, high}}, foot, 0.0f, 20));
    Box(Finish::Trim, foot + glm::vec3(-0.04f, 0.6f, -0.1f), foot + glm::vec3(0.04f, 0.9f, -0.08f), false);
    Bump(foot + glm::vec3(-0.09f, 0.0f, -0.09f), foot + glm::vec3(0.09f, high, 0.09f));
    const float out = std::max(0.3f, std::sqrt(reach.x * reach.x + reach.z * reach.z));
    const glm::vec3 way = glm::vec3(reach.x, 0.0f, reach.z) / out;
    constexpr float kSweep = 0.4f;
    std::vector<glm::vec3> line;
    for (int i = 0; i <= 10; ++i)
    {
        const float a = 1.5707963f * static_cast<float>(i) / 10.0f;
        line.push_back(foot + way * ((out - 0.2f) * (1.0f - std::cos(a))) + glm::vec3(0.0f, high - 0.12f + kSweep * std::sin(a), 0.0f));
    }
    Mesh(Finish::DarkSteel, Sweep(line, {way.z, 0.0f, -way.x}, 0.04f));
    const glm::vec3 end = line.back();
    const bool lit = Lamp(end + way * 0.44f - glm::vec3(0.0f, 0.12f, 0.0f), {0.0f, -1.0f, 0.0f}, colour, intensity, range, 70.0f, 125.0f, false);
    Fit(Fitting::Street, end, std::atan2(way.x, way.z) * kDegrees, 0.0f, 1.0f, colour, lit);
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
    sign.plate = kit.plate;
    if (style == KestrelStation::Sign::Style::Painted)
    {
        // The plate it is painted on
        const float a = glm::radians(turn);
        const glm::vec3 back{std::sin(a), 0.0f, std::cos(a)};
        Turned(Finish::Steel, at + back * 0.012f, {sign.width + 0.008f, sign.height + 0.008f, 0.014f}, {0.0f, turn, 0.0f}, false);
    }
    kit.out.signs.push_back(std::move(sign));
}

void Works::Beacon(const glm::vec3& at)
{
    Round(Finish::DarkSteel, at - glm::vec3(0.0f, 0.01f, 0.0f), 0.34f, 0.13f, false);
    Round(Finish::Red, at + glm::vec3(0.0f, 0.11f, 0.0f), 0.22f, 0.16f, false);
    Ball(Finish::Red, at + glm::vec3(0.0f, 0.27f, 0.0f), 0.22f);
    if (kit.Lit())
    {
        kit.out.beacons.push_back(At(at.x, at.y + 0.196f, at.z));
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
