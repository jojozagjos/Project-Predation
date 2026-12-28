#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace pred::pieces
{
// A mesh's vertices sorted into the pieces they make, corners in the same place taken as one
struct Pieces
{
    std::vector<int> of;                     // the piece each vertex is in
    std::vector<std::vector<uint32_t>> held; // each piece's vertices
    std::vector<std::vector<uint32_t>> faces; // each piece's triangles, by first index
    int largest = 0;
};

inline Pieces Split(const MeshData& mesh, float weld = 1.0e-4f)
{
    const size_t count = mesh.vertices.size();
    std::vector<uint32_t> parent(count);
    for (uint32_t v = 0; v < count; ++v)
    {
        parent[v] = v;
    }
    const auto find = [&](uint32_t v)
    {
        while (parent[v] != v)
        {
            parent[v] = parent[parent[v]];
            v = parent[v];
        }
        return v;
    };
    std::map<std::tuple<long, long, long>, uint32_t> seen;
    for (uint32_t v = 0; v < count; ++v)
    {
        const glm::vec3 p = mesh.vertices[v].position / weld;
        const auto [it, fresh] = seen.try_emplace({std::lround(p.x), std::lround(p.y), std::lround(p.z)}, v);
        if (!fresh)
        {
            parent[find(v)] = find(it->second);
        }
    }
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        parent[find(mesh.indices[i])] = find(mesh.indices[i + 1]);
        parent[find(mesh.indices[i + 1])] = find(mesh.indices[i + 2]);
    }
    Pieces out;
    out.of.assign(count, -1);
    std::unordered_map<uint32_t, int> named;
    for (uint32_t v = 0; v < count; ++v)
    {
        const auto [it, fresh] = named.try_emplace(find(v), static_cast<int>(out.held.size()));
        if (fresh)
        {
            out.held.emplace_back();
            out.faces.emplace_back();
        }
        out.of[v] = it->second;
        out.held[static_cast<size_t>(it->second)].push_back(v);
    }
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        out.faces[static_cast<size_t>(out.of[mesh.indices[i]])].push_back(static_cast<uint32_t>(i));
    }
    for (size_t k = 0; k < out.held.size(); ++k)
    {
        if (out.faces[k].size() > out.faces[static_cast<size_t>(out.largest)].size())
        {
            out.largest = static_cast<int>(k);
        }
    }
    return out;
}

inline float ToTriangle(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
{
    const glm::vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = glm::dot(ab, ap), d2 = glm::dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return glm::length(ap);
    const glm::vec3 bp = p - b;
    const float d3 = glm::dot(ab, bp), d4 = glm::dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return glm::length(bp);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return glm::length(ap - ab * (d1 / (d1 - d3)));
    const glm::vec3 cp = p - c;
    const float d5 = glm::dot(ab, cp), d6 = glm::dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return glm::length(cp);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return glm::length(ap - ac * (d2 / (d2 - d6)));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f)
        return glm::length(bp - (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))));
    const float sum = 1.0f / std::max(va + vb + vc, 1.0e-20f);
    return glm::length(ap - ab * (vb * sum) - ac * (vc * sum));
}

// How far a piece stands off another (0 where any of it is inside it)
inline float Gap(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<uint32_t>& piece,
                 const std::vector<uint32_t>& faces, float allow)
{
    float nearest = 1.0e9f;
    const size_t step = std::max<size_t>(piece.size() / (piece.size() > 1000 ? 240 : 12), 1);
    for (size_t i = 0; i < piece.size(); i += step)
    {
        const glm::vec3 p = vertices[piece[i]].position;
        for (const uint32_t face : faces)
        {
            nearest = std::min(nearest, ToTriangle(p, vertices[indices[face]].position, vertices[indices[face + 1]].position, vertices[indices[face + 2]].position));
        }
        if (nearest <= allow)
        {
            return nearest;
        }
    }
    for (size_t i = 0; i < piece.size(); i += step)
    {
        const glm::vec3 p = vertices[piece[i]].position;
        // Winding: how much of the sky round it the surface covers
        double solid = 0.0;
        for (const uint32_t face : faces)
        {
            const glm::vec3& a = vertices[indices[face]].position;
            const glm::vec3& b = vertices[indices[face + 1]].position;
            const glm::vec3& c = vertices[indices[face + 2]].position;
            const glm::vec3 u = a - p, v = b - p, w = c - p;
            const double lu = glm::length(u), lv = glm::length(v), lw = glm::length(w);
            const double under = lu * lv * lw + glm::dot(u, v) * lw + glm::dot(v, w) * lu + glm::dot(w, u) * lv;
            solid += 2.0 * std::atan2(static_cast<double>(glm::dot(u, glm::cross(v, w))), under);
        }
        if (std::abs(solid) > 6.2831853)
        {
            return 0.0f;
        }
    }
    return nearest;
}

struct Loose
{
    int piece = -1;
    float gap = 0.0f;
    glm::vec3 at{0.0f};
    size_t triangles = 0;
};

// The pieces joined to the largest neither themselves nor through another
inline std::vector<Loose> FindLoose(const std::vector<MeshVertex>& vertices, const std::vector<uint32_t>& indices, const Pieces& pieces, float allow)
{
    std::vector<bool> joined(pieces.held.size(), false);
    joined[static_cast<size_t>(pieces.largest)] = true;
    std::vector<float> gaps(pieces.held.size(), 1.0e9f);
    std::vector<size_t> fresh{static_cast<size_t>(pieces.largest)};
    while (!fresh.empty())
    {
        std::vector<size_t> next;
        for (size_t k = 0; k < pieces.held.size(); ++k)
        {
            for (const size_t to : fresh)
            {
                if (joined[k] || pieces.faces[k].empty())
                {
                    break;
                }
                // Either way in: a piece can be wholly round another
                float gap = Gap(vertices, indices, pieces.held[k], pieces.faces[to], allow);
                if (gap > allow && to != static_cast<size_t>(pieces.largest))
                {
                    gap = std::min(gap, Gap(vertices, indices, pieces.held[to], pieces.faces[k], allow));
                }
                gaps[k] = std::min(gaps[k], gap);
                if (gap <= allow)
                {
                    joined[k] = true;
                    next.push_back(k);
                }
            }
        }
        fresh = std::move(next);
    }
    std::vector<Loose> out;
    for (size_t k = 0; k < pieces.held.size(); ++k)
    {
        if (!joined[k] && !pieces.faces[k].empty())
        {
            Loose loose;
            loose.piece = static_cast<int>(k);
            loose.gap = gaps[k];
            loose.triangles = pieces.faces[k].size();
            loose.at = vertices[pieces.held[k].front()].position;
            out.push_back(loose);
        }
    }
    return out;
}
} // namespace pred::pieces
