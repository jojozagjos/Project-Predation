#include "Game/World/HullTear.h"

#include <glm/geometric.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/mat3x3.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace pred
{
namespace
{
struct Corner
{
    MeshVertex vertex;
    glm::vec3 at{0.0f}; // along, up, out
};
using Polygon = std::vector<Corner>;
// In front of it where dot(normal, at) > offset
struct Plane
{
    glm::vec3 normal;
    float offset;
};

float Roll(uint32_t seed, uint32_t k)
{
    uint32_t x = seed * 2654435761u ^ k * 2246822519u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    return static_cast<float>(x & 0xFFFFFFu) / 16777216.0f;
}

Corner Between(const Corner& a, const Corner& b, float t)
{
    Corner c;
    c.at = glm::mix(a.at, b.at, t);
    c.vertex.position = glm::mix(a.vertex.position, b.vertex.position, t);
    c.vertex.normal = glm::mix(a.vertex.normal, b.vertex.normal, t);
    c.vertex.uv = glm::mix(a.vertex.uv, b.vertex.uv, t);
    c.vertex.color = glm::packUnorm4x8(glm::mix(glm::unpackUnorm4x8(a.vertex.color), glm::unpackUnorm4x8(b.vertex.color), t));
    return c;
}

void Split(const Polygon& from, const Plane& plane, Polygon& behind, Polygon& front)
{
    behind.clear();
    front.clear();
    for (size_t i = 0; i < from.size(); ++i)
    {
        const Corner& a = from[i];
        const Corner& b = from[(i + 1) % from.size()];
        const float da = glm::dot(plane.normal, a.at) - plane.offset;
        const float db = glm::dot(plane.normal, b.at) - plane.offset;
        (da <= 0.0f ? behind : front).push_back(a);
        if ((da <= 0.0f) != (db <= 0.0f))
        {
            const Corner c = Between(a, b, da / (da - db));
            behind.push_back(c);
            front.push_back(c);
        }
    }
}

bool Worth(const Polygon& polygon)
{
    glm::vec3 area{0.0f};
    for (size_t i = 1; i + 1 < polygon.size(); ++i)
    {
        area += glm::cross(polygon[i].at - polygon[0].at, polygon[i + 1].at - polygon[0].at);
    }
    return polygon.size() >= 3 && glm::length(area) > 1.0e-6f;
}

// Flat, facing `towards`
void Face(MeshData& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, const glm::vec3& towards, uint32_t colour)
{
    glm::vec3 normal = glm::cross(b - a, c - a);
    const float length = glm::length(normal);
    if (length < 1.0e-7f)
    {
        return;
    }
    if (glm::dot(normal, towards) < 0.0f)
    {
        std::swap(b, c);
        normal = -normal;
    }
    normal /= length;
    for (const glm::vec3& at : {a, b, c})
    {
        MeshVertex vertex;
        vertex.position = at;
        vertex.normal = normal;
        vertex.uv = {at.x + at.z, at.y};
        vertex.color = colour;
        mesh.indices.push_back(static_cast<uint32_t>(mesh.vertices.size()));
        mesh.vertices.push_back(vertex);
    }
}
} // namespace

std::vector<glm::vec2> HullTear::Ragged(const glm::vec2& half, float foot, int points, float rough, uint32_t seed)
{
    std::vector<glm::vec2> edge;
    for (int k = 0; k < points; ++k)
    {
        const float angle = 6.2831853f * (static_cast<float>(k) + 0.6f * (Roll(seed, static_cast<uint32_t>(k) * 2u) - 0.5f)) / static_cast<float>(points);
        const glm::vec2 way{std::cos(angle), std::sin(angle)};
        // Squarer than an ellipse
        const float round = std::pow(std::pow(std::abs(way.x) / half.x, 3.0f) + std::pow(std::abs(way.y) / half.y, 3.0f), -1.0f / 3.0f);
        glm::vec2 p = way * round * (1.0f - rough * Roll(seed, static_cast<uint32_t>(k) * 2u + 1u));
        // Level across its foot, where it has one
        p.y = foot < half.y && p.y < -0.6f * foot ? -foot : std::max(p.y, -foot);
        edge.push_back(p);
    }
    return edge;
}

bool HullTear::Touches(const AABB& box) const
{
    glm::vec3 low{std::numeric_limits<float>::max()};
    glm::vec3 high{std::numeric_limits<float>::lowest()};
    for (const glm::vec2& p : edge)
    {
        for (const float deep : {from, to})
        {
            low = glm::min(low, At(p, deep));
            high = glm::max(high, At(p, deep));
        }
    }
    return glm::all(glm::lessThan(box.min, high)) && glm::all(glm::lessThan(low, box.max));
}

MeshData HullTear::Cut(const MeshData& mesh, const glm::mat4& where, bool keepInside) const
{
    // What is in a wedge of it is behind every one of its planes
    struct Wedge
    {
        std::array<Plane, 5> planes;
        glm::vec2 low;
        glm::vec2 high;
    };
    std::vector<Wedge> wedges;
    glm::vec2 low{0.0f};
    glm::vec2 high{0.0f};
    for (size_t k = 0; k < edge.size(); ++k)
    {
        const glm::vec2 a = edge[k];
        const glm::vec2 b = edge[(k + 1) % edge.size()];
        if (a.x * b.y - a.y * b.x < 1.0e-6f)
        {
            continue;
        }
        const glm::vec2 side = glm::normalize(glm::vec2(b.y - a.y, a.x - b.x));
        Wedge wedge;
        wedge.planes = {Plane{glm::normalize(glm::vec3(a.y, -a.x, 0.0f)), 0.0f}, Plane{glm::normalize(glm::vec3(-b.y, b.x, 0.0f)), 0.0f}, Plane{glm::vec3(side, 0.0f), glm::dot(side, a)},
                        Plane{{0.0f, 0.0f, -1.0f}, -from}, Plane{{0.0f, 0.0f, 1.0f}, to}};
        wedge.low = glm::min(glm::min(a, b), glm::vec2(0.0f));
        wedge.high = glm::max(glm::max(a, b), glm::vec2(0.0f));
        low = glm::min(low, wedge.low);
        high = glm::max(high, wedge.high);
        wedges.push_back(wedge);
    }

    MeshData made;
    if (!keepInside)
    {
        made.vertices = mesh.vertices;
    }
    std::vector<glm::vec3> own(mesh.vertices.size());
    for (size_t i = 0; i < own.size(); ++i)
    {
        const glm::vec3 p = glm::vec3(where * glm::vec4(mesh.vertices[i].position, 1.0f)) - at;
        own[i] = {glm::dot(p, along), glm::dot(p, up), glm::dot(p, out)};
    }
    const auto keep = [&](const Polygon& polygon)
    {
        if (!Worth(polygon))
        {
            return;
        }
        const auto first = static_cast<uint32_t>(made.vertices.size());
        for (const Corner& corner : polygon)
        {
            made.vertices.push_back(corner.vertex);
        }
        for (uint32_t i = 1; i + 1 < polygon.size(); ++i)
        {
            made.indices.insert(made.indices.end(), {first, first + i, first + i + 1u});
        }
    };
    Polygon behind;
    Polygon front;
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        const uint32_t corners[3] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
        const glm::vec3 lo = glm::min(glm::min(own[corners[0]], own[corners[1]]), own[corners[2]]);
        const glm::vec3 hi = glm::max(glm::max(own[corners[0]], own[corners[1]]), own[corners[2]]);
        if (lo.x >= high.x || hi.x <= low.x || lo.y >= high.y || hi.y <= low.y || lo.z >= to || hi.z <= from)
        {
            if (!keepInside)
            {
                made.indices.insert(made.indices.end(), {corners[0], corners[1], corners[2]});
            }
            continue;
        }
        std::vector<Polygon> pieces(1);
        for (const uint32_t corner : corners)
        {
            pieces[0].push_back({mesh.vertices[corner], own[corner]});
        }
        bool touched = false;
        for (const Wedge& wedge : wedges)
        {
            if (lo.x >= wedge.high.x || hi.x <= wedge.low.x || lo.y >= wedge.high.y || hi.y <= wedge.low.y)
            {
                continue;
            }
            std::vector<Polygon> left;
            for (Polygon& piece : pieces)
            {
                // What is outside any one plane is kept for the other wedges to try
                std::vector<Polygon> outside;
                Polygon rest = piece;
                for (const Plane& plane : wedge.planes)
                {
                    Split(rest, plane, behind, front);
                    if (Worth(front))
                    {
                        outside.push_back(front);
                    }
                    rest = behind;
                    if (!Worth(rest))
                    {
                        rest.clear();
                        break;
                    }
                }
                if (rest.empty())
                {
                    left.push_back(std::move(piece));
                    continue;
                }
                touched = true;
                if (keepInside)
                {
                    keep(rest);
                }
                left.insert(left.end(), std::make_move_iterator(outside.begin()), std::make_move_iterator(outside.end()));
            }
            pieces = std::move(left);
        }
        if (keepInside)
        {
            continue;
        }
        if (!touched)
        {
            made.indices.insert(made.indices.end(), {corners[0], corners[1], corners[2]});
            continue;
        }
        for (const Polygon& piece : pieces)
        {
            keep(piece);
        }
    }
    return made;
}

MeshData HullTear::Without(const MeshData& mesh, const glm::mat4& where) const { return Cut(mesh, where, false); }
MeshData HullTear::Within(const MeshData& mesh, const glm::mat4& where) const { return Cut(mesh, where, true); }

std::vector<float> HullTear::Reach(const MeshData& mesh, float none) const
{
    std::vector<float> reach(edge.size(), -1.0f);
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        glm::vec3 p[3];
        for (size_t c = 0; c < 3; ++c)
        {
            const glm::vec3 local = mesh.vertices[mesh.indices[t + c]].position - at;
            p[c] = {glm::dot(local, along), glm::dot(local, up), glm::dot(local, out)};
        }
        const glm::vec2 a{p[0]};
        const glm::vec2 b{p[1]};
        const glm::vec2 c{p[2]};
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1.0e-7f)
        {
            continue;
        }
        const glm::vec2 lo = glm::min(glm::min(a, b), c);
        const glm::vec2 hi = glm::max(glm::max(a, b), c);
        for (size_t k = 0; k < edge.size(); ++k)
        {
            const glm::vec2& e = edge[k];
            if (e.x < lo.x || e.x > hi.x || e.y < lo.y || e.y > hi.y)
            {
                continue;
            }
            const float v = ((e.x - a.x) * (c.y - a.y) - (e.y - a.y) * (c.x - a.x)) / area;
            const float w = ((b.x - a.x) * (e.y - a.y) - (b.y - a.y) * (e.x - a.x)) / area;
            if (v < 0.0f || w < 0.0f || v + w > 1.0f)
            {
                continue;
            }
            const float deep = p[0].z + (p[1].z - p[0].z) * v + (p[2].z - p[0].z) * w;
            if (deep > 0.02f && deep < to)
            {
                reach[k] = std::max(reach[k], deep);
            }
        }
    }
    // Where there is nothing, as far as beside it
    float usual = -1.0f;
    for (const float r : reach)
    {
        usual = std::max(usual, r);
    }
    for (float& r : reach)
    {
        r = r >= 0.0f ? r : usual >= 0.0f ? usual : none;
    }
    return reach;
}

MeshData HullTear::Sides(const std::vector<float>& reach, uint32_t seed) const
{
    MeshData made;
    constexpr int kRings = 4;
    const size_t count = edge.size();
    // Crumpled between its two ends, never into the way through
    const auto point = [&](size_t k, int ring)
    {
        const float t = static_cast<float>(ring) / static_cast<float>(kRings);
        const bool end = ring == 0 || ring == kRings;
        const float bulge = end ? 0.0f : 0.1f * Roll(seed, static_cast<uint32_t>(k % count) * 8u + static_cast<uint32_t>(ring));
        glm::vec2 p = edge[k % count];
        const float length = glm::length(p);
        // Its foot flat, to be walked over
        p = p.y < 0.0f && std::abs(p.x) < length * 0.9f ? p - glm::vec2(0.0f, bulge * 0.3f) : p * (1.0f + bulge / std::max(length, 0.1f));
        return At(p, reach[k % count] * t);
    };
    for (size_t k = 0; k < count; ++k)
    {
        const glm::vec2 middle = (edge[k] + edge[(k + 1) % count]) * 0.5f;
        const glm::vec3 inward = -(along * middle.x + up * middle.y);
        for (int ring = 0; ring < kRings; ++ring)
        {
            const float shade = 0.55f + 0.45f * Roll(seed + 5u, static_cast<uint32_t>(k) * 8u + static_cast<uint32_t>(ring));
            const uint32_t colour = glm::packUnorm4x8(glm::vec4(glm::vec3(shade), 1.0f));
            const glm::vec3 a = point(k, ring);
            const glm::vec3 b = point(k + 1, ring);
            const glm::vec3 c = point(k + 1, ring + 1);
            const glm::vec3 d = point(k, ring + 1);
            for (const float side : {1.0f, -1.0f})
            {
                Face(made, a, b, c, inward * side, colour);
                Face(made, a, c, d, inward * side, colour);
            }
        }
    }
    return made;
}

namespace
{
uint32_t Paint(const glm::vec3& colour) { return glm::packUnorm4x8(glm::vec4(colour, 1.0f)); }

// A pipe or a cable along some points, its ends closed
void Tube(MeshData& mesh, const std::vector<glm::vec3>& along, float radius, int sides, uint32_t colour, uint32_t end)
{
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (size_t i = 0; i < along.size(); ++i)
    {
        const glm::vec3 way = glm::normalize(along[std::min(i + 1, along.size() - 1)] - along[i > 0 ? i - 1 : 0]);
        const glm::vec3 u = glm::normalize(glm::cross(way, std::abs(way.y) < 0.8f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
        const glm::vec3 v = glm::cross(way, u);
        for (int k = 0; k < sides; ++k)
        {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(sides);
            MeshVertex vertex;
            vertex.normal = u * std::cos(angle) + v * std::sin(angle);
            vertex.position = along[i] + vertex.normal * radius;
            vertex.color = colour;
            mesh.vertices.push_back(vertex);
        }
    }
    const auto at = [&](size_t i, int k) { return base + static_cast<uint32_t>(i) * static_cast<uint32_t>(sides) + static_cast<uint32_t>(k % sides); };
    for (size_t i = 0; i + 1 < along.size(); ++i)
    {
        for (int k = 0; k < sides; ++k)
        {
            mesh.indices.insert(mesh.indices.end(), {at(i, k), at(i, k + 1), at(i + 1, k + 1), at(i, k), at(i + 1, k + 1), at(i + 1, k)});
        }
    }
    for (const size_t i : {size_t{0}, along.size() - 1})
    {
        const glm::vec3 way = i == 0 ? along[0] - along[1] : along[i] - along[i - 1];
        for (int k = 1; k + 1 < sides; ++k)
        {
            Face(mesh, mesh.vertices[at(i, 0)].position, mesh.vertices[at(i, k)].position, mesh.vertices[at(i, k + 1)].position, way, end);
        }
    }
}
} // namespace

MeshData HullTear::Throat(const std::vector<glm::vec2>& inner, float near, float far, const std::vector<float>& reach, uint32_t seed) const
{
    struct Ring
    {
        float wide;  // from the inner edge to the outer
        float past;  // and so much more
        float deep;
        float rough; // crumpled so far
        glm::vec3 colour;
    };
    const size_t count = edge.size();
    constexpr size_t kRings = 8;
    const auto ring = [&](size_t k, size_t which) -> Ring
    {
        const float skin = std::max(reach[k % count], far + 0.12f);
        const std::array<Ring, kRings> rings = {{{0.0f, 0.0f, near - 0.006f, 0.0f, {0.3f, 0.3f, 0.29f}},
                                                 {0.0f, 0.0f, near + 0.035f, 0.0f, {0.24f, 0.24f, 0.235f}},
                                                 {0.0f, 0.07f, near + 0.045f, 0.03f, {0.2f, 0.145f, 0.075f}},
                                                 {0.0f, 0.03f, (near + far) * 0.5f, 0.07f, {0.23f, 0.165f, 0.085f}},
                                                 {0.0f, 0.08f, far - 0.03f, 0.05f, {0.16f, 0.115f, 0.065f}},
                                                 {0.3f, 0.0f, far + 0.03f, 0.05f, {0.06f, 0.058f, 0.055f}},
                                                 {0.75f, 0.0f, glm::mix(far + 0.03f, skin, 0.5f), 0.09f, {0.045f, 0.043f, 0.04f}},
                                                 {1.0f, 0.0f, reach[k % count], 0.0f, {0.05f, 0.048f, 0.045f}}}};
        return rings[which];
    };
    const auto point = [&](size_t k, size_t which)
    {
        const Ring r = ring(k, which);
        const size_t i = k % count;
        glm::vec2 p = glm::mix(inner[i], edge[i], r.wide);
        const float rough = r.rough * (2.0f * Roll(seed, static_cast<uint32_t>(i * 8u + which)) - 0.6f);
        const float length = std::max(glm::length(p), 0.1f);
        // Its foot flat, to be walked over
        const bool foot = inner[i].y <= -0.98f * std::abs(edge[i].y) && edge[i].y < -0.9f * std::abs(inner[i].y);
        p += foot ? glm::vec2(0.0f) : p / length * (r.past + rough);
        p.y = std::max(p.y, std::min(inner[i].y, edge[i].y));
        return At(p, r.deep);
    };
    MeshData made;
    for (size_t k = 0; k < count; ++k)
    {
        const glm::vec2 middle = (inner[k] + inner[(k + 1) % count]) * 0.5f;
        const glm::vec3 inward = -(along * middle.x + up * middle.y);
        const bool under = middle.y < 0.0f && std::abs(inner[k].y - inner[(k + 1) % count].y) < 0.01f;
        for (size_t which = 0; which + 1 < kRings; ++which)
        {
            const glm::vec3 colour = under ? glm::vec3(0.075f) : ring(k, which + (which == 0 ? 0 : 1)).colour;
            const uint32_t paint = Paint(colour * (0.9f + 0.12f * Roll(seed + 5u, static_cast<uint32_t>(k * 8u + which))));
            const glm::vec3 a = point(k, which);
            const glm::vec3 b = point(k + 1, which);
            const glm::vec3 c = point(k + 1, which + 1);
            const glm::vec3 d = point(k, which + 1);
            // Seen from in the hole, and from outside of it where a layer steps back
            const glm::vec3 towards = inward + out * (which >= 4 ? 0.8f : 0.0f);
            for (const float side : {1.0f, -1.0f})
            {
                Face(made, a, b, c, towards * side, paint);
                Face(made, a, c, d, towards * side, paint);
            }
        }
    }
    return made;
}

MeshData HullTear::Loose(const std::vector<glm::vec2>& inner, float near, float far, const std::vector<float>& reach, uint32_t seed) const
{
    MeshData made;
    const size_t count = edge.size();
    const auto roll = [&](size_t k, uint32_t which) { return Roll(seed + 77u, static_cast<uint32_t>(k) * 16u + which); };
    const uint32_t steel = Paint({0.15f, 0.148f, 0.14f});
    const uint32_t dark = Paint({0.03f, 0.028f, 0.027f});
    float foot = 0.0f;
    for (const glm::vec2& p : inner)
    {
        foot = std::max(foot, -p.y);
    }
    // A frame round it in the space under the skin, gone in places
    std::vector<glm::vec3> run;
    const auto finish = [&]
    {
        if (run.size() > 1)
        {
            Tube(made, run, 0.045f, 4, steel, dark);
        }
        run.clear();
    };
    for (size_t k = 0; k <= count; ++k)
    {
        const size_t i = k % count;
        const glm::vec2 p = glm::mix(inner[i], edge[i], 0.62f);
        if (p.y < -foot + 0.05f || roll(i, 0) < 0.16f)
        {
            finish();
            continue;
        }
        run.push_back(At(p, glm::mix(far, std::max(reach[i], far + 0.12f), 0.55f)));
    }
    finish();
    for (size_t k = 0; k < count; ++k)
    {
        const glm::vec2 p = inner[k];
        const glm::vec2 rim = p + glm::normalize(p) * 0.12f;
        const float deep = glm::mix(near + 0.1f, std::max(reach[k], far + 0.12f) - 0.05f, roll(k, 1));
        // Snapped short at its sides, nothing into the way through
        if (std::abs(p.x) > 0.8f && p.y > -foot + 0.25f && roll(k, 2) < 0.55f)
        {
            const float into = std::min(0.08f + 0.4f * roll(k, 3), std::abs(p.x) - 0.78f);
            if (into > 0.04f)
            {
                const glm::vec2 tip = p - glm::vec2(p.x > 0.0f ? into : -into, 0.12f * (roll(k, 4) - 0.3f));
                const bool wide = roll(k, 5) < 0.35f;
                Tube(made, {At(rim, deep), At(glm::mix(rim, tip, 0.6f), deep), At(tip, deep + 0.06f * (roll(k, 6) - 0.5f))}, wide ? 0.034f : 0.017f, wide ? 10 : 7,
                     wide ? steel : Paint({0.2f, 0.12f, 0.07f}), dark);
            }
        }
        // Hanging from over it
        if (p.y > 0.35f)
        {
            const int cables = roll(k, 7) < 0.6f ? 2 : 1;
            for (int c = 0; c < cables; ++c)
            {
                const auto own = static_cast<uint32_t>(8 + c * 4);
                const float clear = std::abs(p.x) < 0.75f ? p.y + foot - 2.1f : 1.5f;
                const float length = std::min(0.25f + 1.2f * roll(k, own), clear);
                if (length < 0.1f)
                {
                    continue;
                }
                const float hang = glm::mix(near + 0.1f, std::max(reach[k], far + 0.12f) - 0.05f, roll(k, own + 1u));
                const float aside = 0.16f * (roll(k, own + 2u) - 0.5f);
                std::vector<glm::vec3> down;
                constexpr int kSteps = 7;
                for (int step = 0; step <= kSteps; ++step)
                {
                    const float t = static_cast<float>(step) / static_cast<float>(kSteps);
                    down.push_back(At(glm::mix(rim, p, std::min(t * 5.0f, 1.0f)) + glm::vec2(aside * std::sin(t * 2.6f), -length * t), hang + 0.1f * t * t * (roll(k, own + 3u) - 0.5f)));
                }
                const float kind = roll(k, own + 3u);
                Tube(made, down, 0.006f + 0.008f * roll(k, own + 1u), 6, Paint(kind < 0.7f ? glm::vec3(0.022f) : kind < 0.85f ? glm::vec3(0.22f, 0.05f, 0.03f) : glm::vec3(0.24f, 0.17f, 0.04f)),
                     Paint({0.35f, 0.17f, 0.08f}));
            }
        }
    }
    return made;
}

std::vector<float> HullTear::Fit(const MeshData& skin)
{
    std::vector<float> reach;
    // Each corner of it by itself
    for (size_t k = 0; k < edge.size(); ++k)
    {
        HullTear one = *this;
        one.edge = {edge[k]};
        reach.push_back(one.Reach(skin, -1.0f).front());
    }
    const auto [least, most] = std::minmax_element(reach.begin(), reach.end());
    if (*least < 0.0f || *most - *least > 0.9f)
    {
        return {};
    }
    from = *least - 0.34f;
    to = *most + 0.3f;
    return reach;
}

MeshData HullTear::Pit(const std::vector<float>& reach, float depth, uint32_t seed) const
{
    MeshData made;
    const size_t count = edge.size();
    float mean = 0.0f;
    for (const float r : reach)
    {
        mean += r / static_cast<float>(count);
    }
    const glm::vec3 back = At({0.0f, 0.0f}, mean - depth);
    const uint32_t black = Paint(glm::vec3(0.012f));
    glm::vec2 low{1.0e9f};
    glm::vec2 high{-1.0e9f};
    for (size_t k = 0; k < count; ++k)
    {
        const size_t next = (k + 1) % count;
        const glm::vec2 middle = (edge[k] + edge[next]) * 0.5f;
        const glm::vec3 inward = -(along * middle.x + up * middle.y);
        const glm::vec3 a = At(edge[k] * 1.04f, reach[k] - depth);
        const glm::vec3 b = At(edge[next] * 1.04f, reach[next] - depth);
        const uint32_t side = Paint(glm::vec3(0.035f));
        for (const float way : {1.0f, -1.0f})
        {
            Face(made, a, b, At(edge[next], reach[next]), inward * way, side);
            Face(made, a, At(edge[next], reach[next]), At(edge[k], reach[k]), inward * way, side);
        }
        Face(made, a, b, back, out, black);
        low = glm::min(low, edge[k]);
        high = glm::max(high, edge[k]);
    }
    // How far across the hole is at a height, and how high at a place along it
    const auto span = [&](float line, int axis, float& from, float& to)
    {
        from = 1.0e9f;
        to = -1.0e9f;
        for (size_t k = 0; k < count; ++k)
        {
            const glm::vec2 a = edge[k];
            const glm::vec2 b = edge[(k + 1) % count];
            if ((a[axis] <= line) != (b[axis] <= line))
            {
                const float other = glm::mix(a[1 - axis], b[1 - axis], (line - a[axis]) / (b[axis] - a[axis]));
                from = std::min(from, other);
                to = std::max(to, other);
            }
        }
        return to - from > 0.25f;
    };
    // Its stringers and pipes, one over another behind its frames
    const float behind = mean - depth * 0.78f;
    uint32_t row = 300u;
    for (float y = low.y + 0.16f + 0.1f * Roll(seed, row); y < high.y - 0.08f; y += 0.3f + 0.14f * Roll(seed, ++row))
    {
        float left = 0.0f;
        float right = 0.0f;
        if (!span(y, 1, left, right))
        {
            continue;
        }
        const float kind = Roll(seed, row + 40u);
        const glm::vec3 paint = kind < 0.4f ? glm::vec3(0.1f, 0.098f, 0.092f) : kind < 0.7f ? glm::vec3(0.16f, 0.13f, 0.06f) : glm::vec3(0.055f, 0.07f, 0.075f);
        const float thick = kind < 0.4f ? 0.028f : 0.02f + 0.03f * Roll(seed, row + 80u);
        // Cut through here and there, one end hanging
        const bool cut = Roll(seed, row + 120u) < 0.45f;
        const float snap = glm::mix(left, right, 0.3f + 0.4f * Roll(seed, row + 160u));
        const float drop = 0.08f + 0.16f * Roll(seed, row + 200u);
        if (!cut)
        {
            Tube(made, {At({left - 0.05f, y}, behind), At({right + 0.05f, y}, behind)}, thick, 8, Paint(paint), Paint(paint * 0.4f));
            continue;
        }
        Tube(made, {At({left - 0.05f, y}, behind), At({snap - 0.24f, y}, behind), At({snap - 0.06f, y - drop * 0.6f}, behind + 0.08f)}, thick, 8, Paint(paint), Paint(paint * 0.4f));
        Tube(made, {At({right + 0.05f, y}, behind), At({snap + 0.34f, y}, behind), At({snap + 0.16f, y - drop}, behind + 0.05f)}, thick, 8, Paint(paint), Paint(paint * 0.4f));
    }
    // Its frames, upright, some of them broken off part way
    const float inside = mean - depth * 0.45f;
    for (float x = low.x + 0.25f + 0.2f * Roll(seed, 200u); x < high.x - 0.12f; x += 0.55f)
    {
        float bottom = 0.0f;
        float top = 0.0f;
        if (!span(x, 0, bottom, top))
        {
            continue;
        }
        const auto own = 210u + static_cast<uint32_t>((x - low.x) * 10.0f);
        const float ends = Roll(seed, own) < 0.4f ? glm::mix(bottom, top, 0.35f + 0.4f * Roll(seed, own + 1u)) : top + 0.05f;
        const float bent = 0.12f * (Roll(seed, own + 2u) - 0.5f);
        Tube(made, {At({x, bottom - 0.05f}, inside), At({x + bent, glm::mix(bottom, ends, 0.6f)}, inside), At({x + bent * 2.2f, ends}, inside)}, 0.04f, 4, Paint({0.13f, 0.128f, 0.12f}), Paint(glm::vec3(0.03f)));
    }
    return made;
}

MeshData HullTear::Shards(const std::vector<float>& reach, float longest, uint32_t colour, uint32_t seed) const
{
    MeshData made;
    const size_t count = edge.size();
    const uint32_t dark = glm::packUnorm4x8(glm::vec4(0.05f, 0.048f, 0.045f, 1.0f));
    for (size_t k = 0; k < count; ++k)
    {
        const size_t next = (k + 1) % count;
        const glm::vec2 middle = (edge[k] + edge[next]) * 0.5f;
        // None across the way in, at its foot
        if (middle.y < -0.55f * std::abs(edge[k].y) - 0.35f && std::abs(middle.x) < 1.6f)
        {
            continue;
        }
        const auto roll = [&](uint32_t which) { return Roll(seed, static_cast<uint32_t>(k) * 7u + which); };
        const float length = longest * (0.25f + 0.75f * roll(0));
        const glm::vec3 a = At(edge[k], reach[k] - 0.01f);
        const glm::vec3 b = At(edge[next], reach[next] - 0.01f);
        const glm::vec3 outward = glm::normalize(along * middle.x + up * middle.y);
        // Bent out and away from the hole
        const glm::vec3 way = glm::normalize(out * (0.6f + 0.5f * roll(1)) + outward * (0.35f + 0.5f * roll(2)));
        const glm::vec3 half = (a + b) * 0.5f + (b - a) * (0.35f * (roll(3) - 0.5f)) + way * (length * 0.55f);
        const glm::vec3 wide = (b - a) * (0.24f + 0.12f * roll(4));
        const glm::vec3 tip = half + glm::normalize(way + outward * (0.5f * roll(5))) * (length * 0.5f) + (b - a) * (0.3f * (roll(6) - 0.5f));
        const glm::vec3 c = half + wide;
        const glm::vec3 d = half - wide;
        const glm::vec3 facing = glm::cross(b - a, way);
        const glm::vec3 skin = glm::dot(facing, outward) < 0.0f ? facing : -facing;
        const glm::vec3 thick = glm::normalize(skin) * 0.018f;
        // The paint on the side that was the hull's outside, which bends to face away from the hole
        for (const auto& [side, paint] : {std::pair{-1.0f, colour}, std::pair{1.0f, dark}})
        {
            const glm::vec3 off = thick * (side * 0.5f);
            const glm::vec3 facesTo = skin * side;
            Face(made, a + off, b + off, c + off, facesTo, paint);
            Face(made, a + off, c + off, d + off, facesTo, paint);
            Face(made, d + off, c + off, tip + off, facesTo, paint);
        }
    }
    return made;
}

namespace
{
// Every edge longer than `longest` halved till it isn't, where a triangle comes within `near`; the same on both sides of it
template <typename Near>
void Refine(MeshData& mesh, float longest, const Near& near)
{
    std::vector<uint32_t> made;
    std::vector<std::array<uint32_t, 3>> left;
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        left.push_back({mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]});
        while (!left.empty())
        {
            const std::array<uint32_t, 3> now = left.back();
            left.pop_back();
            int side = 0;
            float most = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                const float length = glm::distance(mesh.vertices[now[static_cast<size_t>(k)]].position, mesh.vertices[now[static_cast<size_t>((k + 1) % 3)]].position);
                if (length > most)
                {
                    most = length;
                    side = k;
                }
            }
            if (most <= longest || !near(mesh.vertices[now[0]].position, mesh.vertices[now[1]].position, mesh.vertices[now[2]].position))
            {
                made.insert(made.end(), now.begin(), now.end());
                continue;
            }
            const uint32_t a = now[static_cast<size_t>(side)];
            const uint32_t b = now[static_cast<size_t>((side + 1) % 3)];
            const uint32_t c = now[static_cast<size_t>((side + 2) % 3)];
            const Corner half = Between({mesh.vertices[a], {}}, {mesh.vertices[b], {}}, 0.5f);
            const auto m = static_cast<uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back(half.vertex);
            left.push_back({a, m, c});
            left.push_back({m, b, c});
        }
    }
    mesh.indices = std::move(made);
}
} // namespace

MeshData BrokenOff(const MeshData& mesh, float at, uint32_t seed)
{
    constexpr float kTeeth = 1.5f; // how far the ragged end goes either way
    constexpr int kSectors = 22;
    MeshData whole = mesh;
    Refine(whole, 0.8f, [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
           { return std::min({a.z, b.z, c.z}) < at + kTeeth && std::max({a.z, b.z, c.z}) > at - kTeeth; });
    const AABB box = whole.ComputeBounds();
    const glm::vec2 middle{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f};
    const glm::vec2 half{(box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f};
    const auto end = [&](const glm::vec3& p)
    {
        const glm::vec2 off = (glm::vec2(p.x, p.y) - middle) / half;
        const float round = (std::atan2(off.y, off.x) / 6.2831853f + 0.5f) * static_cast<float>(kSectors);
        const auto k = static_cast<uint32_t>(round);
        const float t = round - std::floor(round);
        const auto tooth = [&](uint32_t n) { return Roll(seed, n % kSectors) * ((n & 1u) != 0u ? 1.0f : 0.35f); };
        // Longer on one side of it than the other
        return at + kTeeth * (0.45f * off.x * (Roll(seed, 91u) - 0.5f) - 0.55f + glm::mix(tooth(k), tooth(k + 1u), t));
    };
    MeshData made;
    Polygon behind;
    Polygon front;
    for (size_t t = 0; t + 2 < whole.indices.size(); t += 3)
    {
        Polygon piece;
        for (size_t k = 0; k < 3; ++k)
        {
            const MeshVertex& vertex = whole.vertices[whole.indices[t + k]];
            piece.push_back({vertex, {0.0f, 0.0f, vertex.position.z - end(vertex.position)}});
        }
        Split(piece, {{0.0f, 0.0f, 1.0f}, 0.0f}, behind, front);
        const auto first = static_cast<uint32_t>(made.vertices.size());
        for (const Corner& corner : behind)
        {
            made.vertices.push_back(corner.vertex);
        }
        for (uint32_t i = 1; i + 1 < behind.size(); ++i)
        {
            made.indices.insert(made.indices.end(), {first, first + i, first + i + 1u});
        }
    }
    // Blackened about the break
    for (MeshVertex& vertex : made.vertices)
    {
        const float burnt = 1.0f - glm::smoothstep(0.2f, 5.0f, at - vertex.position.z);
        const glm::vec4 paint = glm::unpackUnorm4x8(vertex.color);
        vertex.color = glm::packUnorm4x8(glm::vec4(glm::vec3(paint) * glm::mix(1.0f, 0.16f, burnt), paint.a));
    }
    const auto base = static_cast<uint32_t>(made.vertices.size());
    const size_t corners = made.indices.size();
    const uint32_t dark = glm::packUnorm4x8(glm::vec4(0.045f, 0.042f, 0.04f, 1.0f));
    for (uint32_t i = 0; i < base; ++i)
    {
        MeshVertex back = made.vertices[i];
        back.position -= back.normal * 0.05f;
        back.normal = -back.normal;
        back.color = dark;
        made.vertices.push_back(back);
    }
    for (size_t k = 0; k + 2 < corners; k += 3)
    {
        made.indices.insert(made.indices.end(), {base + made.indices[k], base + made.indices[k + 2], base + made.indices[k + 1]});
    }
    // A bulkhead across it further in, and its deck torn off short
    const float in = std::max(at - 4.5f, box.min.z + 0.8f);
    const auto across = [&](float z, float low, float high, float wide, const glm::vec3& facing, uint32_t colour)
    {
        const glm::vec3 a{middle.x - half.x * wide, low, z};
        const glm::vec3 b{middle.x + half.x * wide, low, z};
        const glm::vec3 c{middle.x + half.x * wide, high, z};
        const glm::vec3 d{middle.x - half.x * wide, high, z};
        Face(made, a, b, c, facing, colour);
        Face(made, a, c, d, facing, colour);
    };
    const uint32_t wall = glm::packUnorm4x8(glm::vec4(0.085f, 0.085f, 0.085f, 1.0f));
    across(in, middle.y - half.y * 0.8f, middle.y + half.y * 0.8f, 0.8f, {0.0f, 0.0f, 1.0f}, wall);
    const float deck = middle.y - half.y * 0.4f;
    constexpr int kPlanks = 9;
    for (int k = 0; k < kPlanks; ++k)
    {
        const float x0 = middle.x + half.x * 0.84f * (2.0f * static_cast<float>(k) / kPlanks - 1.0f);
        const float x1 = middle.x + half.x * 0.84f * (2.0f * static_cast<float>(k + 1) / kPlanks - 1.0f);
        const float out = at - 0.5f - 2.0f * Roll(seed, 120u + static_cast<uint32_t>(k));
        const float next = at - 0.5f - 2.0f * Roll(seed, 121u + static_cast<uint32_t>(k));
        for (const float side : {1.0f, -1.0f})
        {
            const float y = deck + 0.06f * side;
            Face(made, {x0, y, in}, {x1, y, in}, {x1, y, next}, {0.0f, side, 0.0f}, wall);
            Face(made, {x0, y, in}, {x1, y, next}, {x0, y, out}, {0.0f, side, 0.0f}, wall);
        }
        Face(made, {x0, deck - 0.06f, out}, {x1, deck - 0.06f, next}, {x1, deck + 0.06f, next}, {0.0f, 0.0f, 1.0f}, dark);
        Face(made, {x0, deck - 0.06f, out}, {x1, deck + 0.06f, next}, {x0, deck + 0.06f, out}, {0.0f, 0.0f, 1.0f}, dark);
    }
    return made;
}

void Crumple(MeshData& mesh, const glm::vec3& middle, const glm::vec3& half, const glm::quat& turn, float most, const glm::vec4& keep, uint32_t seed)
{
    struct Crease
    {
        glm::vec3 across;
        float often;
        float from;
    };
    std::array<Crease, 6> creases;
    for (uint32_t k = 0; k < creases.size(); ++k)
    {
        const glm::vec3 way{Roll(seed, 300u + k * 5u) - 0.5f, 0.8f * (Roll(seed, 301u + k * 5u) - 0.5f), Roll(seed, 302u + k * 5u) - 0.5f};
        creases[k] = {glm::normalize(way + glm::vec3(0.001f, 0.0f, 0.0f)), 0.55f + 0.75f * Roll(seed, 303u + k * 5u), 6.28f * Roll(seed, 304u + k * 5u)};
    }
    const auto much = [&](const glm::vec3& p)
    {
        float folds = 0.0f;
        for (const Crease& crease : creases)
        {
            const float along = glm::dot(p, crease.across) * crease.often + crease.from;
            const float ridge = 1.0f - std::abs(std::sin(along));
            // Each only here and there along itself
            const float here = glm::smoothstep(0.1f, 0.8f, std::sin(glm::dot(p, glm::vec3(crease.across.z, crease.across.x + 0.3f, -crease.across.x)) * 0.42f + crease.from * 3.0f));
            folds = std::max(folds, ridge * ridge * ridge * here);
        }
        const float bulge = 0.5f + 0.5f * std::sin(p.x * 0.63f + creases[0].from) * std::sin(p.z * 0.71f + creases[1].from) * std::sin(p.y * 0.9f + creases[2].from);
        return most * (0.25f + 0.7f * folds + 0.25f * bulge) * glm::smoothstep(keep.w, keep.w + 2.5f, glm::distance(p, glm::vec3(keep)));
    };
    const auto outward = [&](const glm::vec3& p)
    {
        const glm::vec3 q = glm::conjugate(turn) * (p - middle) / half;
        return turn * glm::normalize(q * glm::vec3(1.0f, 0.6f, 1.0f) + glm::vec3(0.0f, 1.0e-4f, 0.0f));
    };
    Refine(mesh, 0.8f, [&](const glm::vec3&, const glm::vec3&, const glm::vec3&) { return true; });
    for (MeshVertex& vertex : mesh.vertices)
    {
        constexpr float kStep = 0.08f;
        const glm::vec3 p = vertex.position;
        const float here = much(p);
        const glm::vec3 way = outward(p);
        const glm::vec3 slope = glm::vec3(much(p + glm::vec3(kStep, 0.0f, 0.0f)) - here, much(p + glm::vec3(0.0f, kStep, 0.0f)) - here, much(p + glm::vec3(0.0f, 0.0f, kStep)) - here) / kStep;
        vertex.position += way * here;
        vertex.normal = glm::normalize(vertex.normal - slope * glm::dot(way, vertex.normal));
    }
}

void Soot(MeshData& mesh, const glm::mat4& where, const std::vector<glm::vec4>& from)
{
    const auto world = [&](const glm::vec3& p) { return glm::vec3(where * glm::vec4(p, 1.0f)); };
    const auto black = [&](const glm::vec3& p)
    {
        float most = 0.0f;
        for (const glm::vec4& fire : from)
        {
            glm::vec3 off = p - glm::vec3(fire);
            off.y *= off.y > 0.0f ? 0.5f : 1.3f;
            most = std::max(most, 1.0f - glm::smoothstep(0.15f, 1.0f, glm::length(off) / fire.w));
        }
        return most;
    };
    Refine(mesh, 1.1f, [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
           {
               const glm::vec3 p = world(a);
               const glm::vec3 q = world(b);
               const glm::vec3 r = world(c);
               const glm::vec3 low = glm::min(p, glm::min(q, r));
               const glm::vec3 high = glm::max(p, glm::max(q, r));
               return std::any_of(from.begin(), from.end(), [&](const glm::vec4& fire) { return black(glm::clamp(glm::vec3(fire), low, high)) > 0.0f; });
           });
    for (MeshVertex& vertex : mesh.vertices)
    {
        const glm::vec4 paint = glm::unpackUnorm4x8(vertex.color);
        vertex.color = glm::packUnorm4x8(glm::vec4(glm::vec3(paint) * glm::mix(1.0f, 0.07f, black(world(vertex.position))), paint.a));
    }
}
} // namespace pred
