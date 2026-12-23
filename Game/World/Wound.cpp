#include "Game/World/Wound.h"

#include "Engine/Render/Sdf.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>

namespace pred
{
namespace
{

uint32_t Pack(const glm::vec3& colour, float rough)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return channel(colour.r) | (channel(colour.g) << 8) | (channel(colour.b) << 16) | (channel(rough) << 24);
}

glm::vec4 Unpack(uint32_t colour)
{
    return glm::vec4(static_cast<float>(colour & 255u), static_cast<float>((colour >> 8) & 255u), static_cast<float>((colour >> 16) & 255u),
                     static_cast<float>(colour >> 24)) /
           255.0f;
}

float Smooth(float from, float to, float x)
{
    const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Key
{
    int x, y, z;
    auto operator<=>(const Key&) const = default;
};

Key KeyOf(const glm::vec3& p)
{
    return {static_cast<int>(std::lround(p.x * 4000.0f)), static_cast<int>(std::lround(p.y * 4000.0f)), static_cast<int>(std::lround(p.z * 4000.0f))};
}

// Triangles near the bite cut smaller until none is coarser than it needs to be
void Refine(MeshData& mesh, const Bite& bite)
{
    for (int pass = 0; pass < 5; ++pass)
    {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> middles;
        const auto wants = [&](uint32_t a, uint32_t b)
        {
            const glm::vec3& p = mesh.vertices[a].position;
            const glm::vec3& q = mesh.vertices[b].position;
            const glm::vec3 along = q - p;
            const float length = glm::length(along);
            const float t = length > 1.0e-6f ? std::clamp(glm::dot(bite.at - p, along) / (length * length), 0.0f, 1.0f) : 0.0f;
            const float away = glm::distance(p + along * t, bite.at) / bite.radius;
            return away < 1.5f ? length > bite.radius * 0.16f : away < 2.6f && length > bite.radius * 0.4f;
        };
        const auto middle = [&](uint32_t a, uint32_t b) -> uint32_t
        {
            const std::pair<uint32_t, uint32_t> edge{std::min(a, b), std::max(a, b)};
            const auto [found, fresh] = middles.try_emplace(edge, static_cast<uint32_t>(mesh.vertices.size()));
            if (fresh)
            {
                const MeshVertex p = mesh.vertices[a];
                const MeshVertex q = mesh.vertices[b];
                MeshVertex v;
                v.position = (p.position + q.position) * 0.5f;
                const glm::vec3 normal = p.normal + q.normal;
                v.normal = glm::length(normal) > 1.0e-4f ? glm::normalize(normal) : p.normal;
                v.uv = (p.uv + q.uv) * 0.5f;
                const glm::vec4 colour = (Unpack(p.color) + Unpack(q.color)) * 0.5f;
                v.color = Pack(glm::vec3(colour), colour.a);
                mesh.vertices.push_back(v);
            }
            return found->second;
        };
        std::vector<uint32_t> out;
        out.reserve(mesh.indices.size() + 512);
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const uint32_t corner[3] = {mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]};
            const bool cut[3] = {wants(corner[0], corner[1]), wants(corner[1], corner[2]), wants(corner[2], corner[0])};
            const int count = (cut[0] ? 1 : 0) + (cut[1] ? 1 : 0) + (cut[2] ? 1 : 0);
            if (count == 0)
            {
                out.insert(out.end(), {corner[0], corner[1], corner[2]});
                continue;
            }
            // Turned so that the odd edge out comes first
            size_t first = 0;
            for (size_t k = 0; k < 3; ++k)
            {
                if ((count == 1 && cut[k]) || (count == 2 && !cut[k]))
                {
                    first = k;
                }
            }
            const uint32_t a = corner[first];
            const uint32_t b = corner[(first + 1) % 3];
            const uint32_t c = corner[(first + 2) % 3];
            if (count == 1)
            {
                const uint32_t ab = middle(a, b);
                out.insert(out.end(), {a, ab, c, ab, b, c});
            }
            else if (count == 2)
            {
                const uint32_t bc = middle(b, c);
                const uint32_t ca = middle(c, a);
                out.insert(out.end(), {a, b, bc, a, bc, ca, ca, bc, c});
            }
            else
            {
                const uint32_t ab = middle(a, b);
                const uint32_t bc = middle(b, c);
                const uint32_t ca = middle(c, a);
                out.insert(out.end(), {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca});
            }
        }
        mesh.indices = std::move(out);
        if (middles.empty())
        {
            break;
        }
    }
}

// How far through to the other side
float Through(const MeshData& mesh, const glm::vec3& from, const glm::vec3& way)
{
    float nearest = 1.0e9f;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        const glm::vec3& a = mesh.vertices[mesh.indices[i]].position;
        const glm::vec3 e1 = mesh.vertices[mesh.indices[i + 1]].position - a;
        const glm::vec3 e2 = mesh.vertices[mesh.indices[i + 2]].position - a;
        const glm::vec3 p = glm::cross(way, e2);
        const float det = glm::dot(e1, p);
        if (std::abs(det) < 1.0e-12f)
        {
            continue;
        }
        const glm::vec3 s = from - a;
        const float u = glm::dot(s, p) / det;
        const glm::vec3 q = glm::cross(s, e1);
        const float v = glm::dot(way, q) / det;
        const float t = glm::dot(e2, q) / det;
        if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && t > 0.015f)
        {
            nearest = std::min(nearest, t);
        }
    }
    return nearest;
}

} // namespace

NearestCorner FindCorner(const MeshData& mesh, const glm::vec3& near, const glm::vec3& up, float lowest)
{
    NearestCorner best;
    for (const MeshVertex& vertex : mesh.vertices)
    {
        const float away = glm::distance(vertex.position, near);
        if (away < best.away && glm::dot(vertex.normal, up) >= lowest)
        {
            best = {vertex.position, vertex.normal, away};
        }
    }
    return best;
}

MeshData TakeBite(MeshData& mesh, const Bite& bite)
{
    MeshData flesh;
    const NearestCorner middle = FindCorner(mesh, bite.at, glm::vec3(0.0f, 1.0f, 0.0f), -2.0f);
    if (middle.away > bite.radius || mesh.indices.empty())
    {
        return flesh;
    }
    const float thick = Through(mesh, middle.at, -middle.normal);
    const float deepest = std::min(bite.deepest, thick * 0.4f);
    Refine(mesh, bite);

    // How far out each corner is, 1 at the ragged edge
    const auto out = [&](const glm::vec3& p)
    {
        const float ragged = 0.78f + 0.4f * Sdf::Fbm(p * (1.5f / bite.radius), bite.seed, 2);
        return glm::distance(p, bite.at) / (bite.radius * ragged);
    };
    std::vector<float> far(mesh.vertices.size());
    for (size_t v = 0; v < far.size(); ++v)
    {
        const MeshVertex& vertex = mesh.vertices[v];
        far[v] = glm::distance(vertex.position, bite.at) > bite.radius * 3.0f ? 9.0f : out(vertex.position);
        // Only as far round as it can be seen into from straight above, or its far edge would stand up on its own
        far[v] += 1.1f * Smooth(0.75f, 0.35f, glm::dot(vertex.normal, middle.normal));
    }
    std::vector<uint32_t> kept;
    std::vector<uint32_t> torn;
    kept.reserve(mesh.indices.size());
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        const bool in = far[mesh.indices[i]] < 1.0f && far[mesh.indices[i + 1]] < 1.0f && far[mesh.indices[i + 2]] < 1.0f;
        std::vector<uint32_t>& to = in ? torn : kept;
        to.insert(to.end(), mesh.indices.begin() + static_cast<std::ptrdiff_t>(i), mesh.indices.begin() + static_cast<std::ptrdiff_t>(i + 3));
    }
    if (torn.empty())
    {
        return flesh;
    }
    std::set<Key> rim;
    std::vector<glm::vec3> edge;
    {
        std::set<Key> inside;
        for (const uint32_t v : torn)
        {
            inside.insert(KeyOf(mesh.vertices[v].position));
        }
        for (const uint32_t v : kept)
        {
            if (far[v] < 3.0f)
            {
                const Key key = KeyOf(mesh.vertices[v].position);
                if (inside.contains(key) && rim.insert(key).second)
                {
                    edge.push_back(mesh.vertices[v].position);
                }
            }
        }
    }

    // Which way the limb runs there
    glm::mat3 spread(0.0f);
    glm::vec3 mean(0.0f);
    float count = 0.0f;
    for (const MeshVertex& vertex : mesh.vertices)
    {
        if (glm::distance(vertex.position, bite.at) < 0.24f)
        {
            mean += vertex.position;
            count += 1.0f;
        }
    }
    mean /= std::max(count, 1.0f);
    for (const MeshVertex& vertex : mesh.vertices)
    {
        if (glm::distance(vertex.position, bite.at) < 0.24f)
        {
            const glm::vec3 off = vertex.position - mean;
            spread += glm::outerProduct(off, off);
        }
    }
    glm::vec3 axis = glm::normalize(glm::vec3(0.31f, 0.52f, 0.79f));
    for (int k = 0; k < 24; ++k)
    {
        const glm::vec3 next = spread * axis;
        if (glm::length(next) < 1.0e-9f)
        {
            break;
        }
        axis = glm::normalize(next);
    }
    const glm::vec3 across = glm::cross(axis, middle.normal);
    const bool trunk = thick > 0.15f && thick < 1.0f;

    // The flesh behind it: one skin whatever the cloth's seams, sunk in from the edge
    std::map<Key, uint32_t> joined;
    for (const uint32_t v : torn)
    {
        const MeshVertex& source = mesh.vertices[v];
        const Key key = KeyOf(source.position);
        const auto [found, fresh] = joined.try_emplace(key, static_cast<uint32_t>(flesh.vertices.size()));
        if (fresh)
        {
            const glm::vec3 p = source.position;
            // How far in from the torn edge, across the skin
            float near = bite.radius;
            for (const glm::vec3& at : edge)
            {
                near = std::min(near, glm::distance(at, p));
            }
            const float in = near / bite.radius;
            const float lumps = Sdf::Fbm(p * 95.0f, bite.seed + 5u, 3);
            const float strands = 0.5f + 0.5f * std::sin((glm::dot(p, across) * 620.0f) + 5.0f * Sdf::Fbm(p * 40.0f, bite.seed + 9u, 2));
            float sunk = Smooth(0.0f, 0.5f, in) * (0.7f + 0.55f * lumps) + 0.06f * strands * Smooth(0.08f, 0.4f, in);
            // Bone where it has got deep enough: ribs across a trunk, one along a limb
            const float rib = trunk ? std::abs(std::fmod(std::abs(glm::dot(p - bite.at, axis)) + 0.014f, 0.034f) - 0.017f)
                                    : std::abs(glm::dot(p - bite.at, across));
            const float bone = Smooth(trunk ? 0.007f : 0.012f, trunk ? 0.003f : 0.006f, rib) * Smooth(0.4f, 0.6f, in);
            sunk = glm::mix(sunk, trunk ? 0.72f : 0.8f, bone);
            MeshVertex made;
            made.position = p - middle.normal * (deepest * sunk) - source.normal * (0.004f * Smooth(0.0f, 0.1f, in));
            glm::vec3 colour = glm::mix(glm::vec3(0.13f, 0.009f, 0.008f), glm::vec3(0.04f, 0.003f, 0.003f), Smooth(0.25f, 1.1f, sunk));
            colour = glm::mix(colour, glm::vec3(0.24f, 0.03f, 0.022f), 0.35f * strands * (1.0f - Smooth(0.5f, 1.0f, sunk)));
            const float fat = Smooth(0.6f, 0.72f, Sdf::Fbm(p * 70.0f, bite.seed + 21u, 2)) * Smooth(0.3f, 0.12f, in);
            colour = glm::mix(colour, glm::vec3(0.3f, 0.13f, 0.07f), fat * 0.5f);
            colour = glm::mix(colour, glm::vec3(0.42f, 0.27f, 0.18f) * (0.45f + 0.6f * lumps), bone * 0.8f);
            made.color = Pack(colour, 0.3f + 0.25f * lumps);
            flesh.vertices.push_back(made);
        }
        flesh.indices.push_back(found->second);
    }
    for (MeshVertex& vertex : flesh.vertices)
    {
        vertex.normal = glm::vec3(0.0f);
    }
    for (size_t i = 0; i + 2 < flesh.indices.size(); i += 3)
    {
        MeshVertex& a = flesh.vertices[flesh.indices[i]];
        MeshVertex& b = flesh.vertices[flesh.indices[i + 1]];
        MeshVertex& c = flesh.vertices[flesh.indices[i + 2]];
        const glm::vec3 face = glm::cross(b.position - a.position, c.position - a.position);
        a.normal += face;
        b.normal += face;
        c.normal += face;
    }
    for (MeshVertex& vertex : flesh.vertices)
    {
        vertex.normal = glm::length(vertex.normal) > 1.0e-12f ? glm::normalize(vertex.normal) : middle.normal;
    }

    // The cloth left: its torn edge stands up a little, soaked for some way round
    mesh.indices = std::move(kept);
    for (size_t v = 0; v < mesh.vertices.size(); ++v)
    {
        if (far[v] > 4.0f)
        {
            continue;
        }
        MeshVertex& vertex = mesh.vertices[v];
        const float blotch = Sdf::Fbm(vertex.position * 24.0f, bite.seed + 33u, 3);
        const float soaked = Smooth(2.6f, 1.0f, far[v] * (0.65f + 0.7f * blotch));
        const glm::vec4 was = Unpack(vertex.color);
        const glm::vec3 red = glm::vec3(was) * 0.12f + glm::vec3(0.2f, 0.01f, 0.01f) * (0.7f + 0.5f * blotch);
        vertex.color = Pack(glm::mix(glm::vec3(was), red, soaked), glm::mix(was.a, 0.34f, soaked));
    }
    return flesh;
}

} // namespace pred
