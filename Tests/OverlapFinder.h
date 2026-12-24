#pragma once

#include "Engine/Render/Mesh.h"
#include "Tests/FloatingParts.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace pred
{
// Faces of different things lying in one plane and facing one way, which would flicker: boxes turned any way and shaped meshes alike
class OverlapFinder
{
public:
    void Add(const std::string& name, const MeshData& mesh, const glm::mat4& place)
    {
        const auto owner = static_cast<uint32_t>(m_names.size());
        m_names.push_back(name);
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            Triangle t;
            glm::vec3 normal{0.0f};
            for (int k = 0; k < 3; ++k)
            {
                const MeshVertex& vertex = mesh.vertices[mesh.indices[i + static_cast<size_t>(k)]];
                t.at[k] = glm::vec3(place * glm::vec4(vertex.position, 1.0f));
                normal += glm::vec3(place * glm::vec4(vertex.normal, 0.0f));
            }
            const glm::vec3 cross = glm::cross(t.at[1] - t.at[0], t.at[2] - t.at[0]);
            const float twice = glm::length(cross);
            if (twice < 0.004f)
            {
                continue;
            }
            t.normal = cross / twice * (glm::dot(cross, normal) < 0.0f ? -1.0f : 1.0f);
            t.off = glm::dot(t.normal, t.at[0]);
            t.lo = glm::min(t.at[0], glm::min(t.at[1], t.at[2]));
            t.hi = glm::max(t.at[0], glm::max(t.at[1], t.at[2]));
            t.owner = owner;
            m_triangles.push_back(t);
        }
    }

    struct Found
    {
        std::string a;
        std::string b;
        glm::vec3 at{0.0f};
        glm::vec3 normal{0.0f};
        float area = 0.0f;
    };

    // `solids` hide what is inside them; `skip` says which pairs do not matter
    std::vector<Found> Find(const std::vector<TurnedBox>& solids, float ground, const std::function<bool(const std::string&, const std::string&)>& skip, float apart = 0.003f) const
    {
        std::unordered_map<uint64_t, std::vector<uint32_t>> planes;
        const auto key = [](const glm::ivec3& n, int off)
        { return (static_cast<uint64_t>(static_cast<uint32_t>(off)) << 32) ^ (static_cast<uint64_t>(n.x + 64) << 16) ^ (static_cast<uint64_t>(n.y + 64) << 8) ^ static_cast<uint64_t>(n.z + 64); };
        constexpr float kOff = 0.02f;
        const auto facing = [](const glm::vec3& n) { return glm::ivec3(glm::round(n * 40.0f)); };
        for (uint32_t i = 0; i < m_triangles.size(); ++i)
        {
            const Triangle& t = m_triangles[i];
            planes[key(facing(t.normal), static_cast<int>(std::floor(t.off / kOff)))].push_back(i);
        }
        for (auto& [where, list] : planes)
        {
            std::sort(list.begin(), list.end(), [&](uint32_t a, uint32_t b) { return m_triangles[a].lo.x < m_triangles[b].lo.x; });
        }
        std::vector<TurnedBox> hides = solids;
        std::sort(hides.begin(), hides.end(), [](const TurnedBox& a, const TurnedBox& b) { return a.lo.x < b.lo.x; });
        const auto hidden = [&](const glm::vec3& p)
        {
            for (const TurnedBox& box : hides)
            {
                if (box.lo.x > p.x)
                {
                    break;
                }
                if (glm::any(glm::lessThan(box.hi, p)) || glm::any(glm::greaterThan(box.lo, p)))
                {
                    continue;
                }
                const glm::vec3 from = p - box.centre;
                if (std::abs(glm::dot(from, box.axes[0])) <= box.half[0] && std::abs(glm::dot(from, box.axes[1])) <= box.half[1] && std::abs(glm::dot(from, box.axes[2])) <= box.half[2])
                {
                    return true;
                }
            }
            return false;
        };
        // Another surface close in front of it, whichever way it faces: nobody sees in between
        const auto against = [&](const glm::vec3& p, const glm::vec3& n, float past)
        {
            for (int step = 0; step < 8; ++step)
            {
                const bool back = step < 4;
                const float off = back ? -glm::dot(n, p) : glm::dot(n, p);
                const auto list = planes.find(key(facing(back ? -n : n), static_cast<int>(std::floor(off / kOff)) + (back ? 1 - step : step - 4)));
                if (list == planes.end())
                {
                    continue;
                }
                for (const uint32_t i : list->second)
                {
                    const Triangle& t = m_triangles[i];
                    if (t.lo.x > p.x + 0.04f)
                    {
                        break;
                    }
                    if (glm::any(glm::lessThan(t.hi + 0.04f, p)) || glm::any(glm::greaterThan(t.lo - 0.04f, p)) || (back ? t.off > off + 0.002f || t.off < off - 0.05f : t.off < off + past || t.off > off + 0.05f))
                    {
                        continue;
                    }
                    bool in = true;
                    const glm::vec3 inside = (t.at[0] + t.at[1] + t.at[2]) / 3.0f;
                    for (int k = 0; k < 3 && in; ++k)
                    {
                        const glm::vec3 edge = glm::cross(t.normal, t.at[(k + 1) % 3] - t.at[k]);
                        in = glm::dot(edge, p - t.at[k]) * glm::dot(edge, inside - t.at[k]) >= 0.0f;
                    }
                    if (in)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        std::map<std::pair<uint32_t, uint32_t>, Found> pairs;
        const auto meet = [&](const Triangle& a, const Triangle& b)
        {
            if (a.owner == b.owner || glm::any(glm::lessThan(a.hi, b.lo - 0.001f)) || glm::any(glm::lessThan(b.hi, a.lo - 0.001f)) || glm::dot(a.normal, b.normal) < 0.9995f)
            {
                return;
            }
            const float gap = glm::dot(a.normal, b.at[0]) - a.off;
            if (std::abs(gap) > apart || (a.normal.y < -0.9f && a.lo.y <= ground))
            {
                return;
            }
            // One cut to the other's edges
            std::vector<glm::vec3> piece(a.at, a.at + 3);
            const glm::vec3 inside = (b.at[0] + b.at[1] + b.at[2]) / 3.0f;
            for (int k = 0; k < 3 && !piece.empty(); ++k)
            {
                glm::vec3 edge = glm::cross(a.normal, b.at[(k + 1) % 3] - b.at[k]);
                edge *= glm::dot(edge, inside - b.at[k]) < 0.0f ? -1.0f : 1.0f;
                std::vector<glm::vec3> cut;
                for (size_t i = 0; i < piece.size(); ++i)
                {
                    const glm::vec3& p = piece[i];
                    const glm::vec3& q = piece[(i + 1) % piece.size()];
                    const float dp = glm::dot(edge, p - b.at[k]);
                    const float dq = glm::dot(edge, q - b.at[k]);
                    if (dp >= 0.0f)
                    {
                        cut.push_back(p);
                    }
                    if ((dp < 0.0f) != (dq < 0.0f))
                    {
                        cut.push_back(p + (q - p) * (dp / (dp - dq)));
                    }
                }
                piece = std::move(cut);
            }
            if (piece.size() < 3)
            {
                return;
            }
            glm::vec3 sum{0.0f};
            glm::vec3 middle{0.0f};
            for (size_t i = 0; i < piece.size(); ++i)
            {
                sum += glm::cross(piece[i] - piece[0], piece[(i + 1) % piece.size()] - piece[0]);
                middle += piece[i] / static_cast<float>(piece.size());
            }
            const float area = glm::length(sum) * 0.5f;
            if (area < 0.0015f || skip(m_names[a.owner], m_names[b.owner]) || hidden(middle + a.normal * (0.004f + std::max(gap, 0.0f))) ||
                against(middle, a.normal, std::max(gap, 0.0f) + 0.0035f))
            {
                return;
            }
            Found& found = pairs[{std::min(a.owner, b.owner), std::max(a.owner, b.owner)}];
            if (found.area == 0.0f)
            {
                found = {m_names[a.owner], m_names[b.owner], middle, a.normal, 0.0f};
            }
            found.area += area;
        };
        for (const auto& [where, list] : planes)
        {
            const Triangle& first = m_triangles[list.front()];
            const glm::ivec3 n = facing(first.normal);
            const int off = static_cast<int>(std::floor(first.off / kOff));
            for (const int step : {0, 1})
            {
                const auto other = step == 0 ? planes.find(where) : planes.find(key(n, off + step));
                if (other == planes.end())
                {
                    continue;
                }
                const std::vector<uint32_t>& with = other->second;
                float widest = 0.0f;
                for (const uint32_t i : with)
                {
                    widest = std::max(widest, m_triangles[i].hi.x - m_triangles[i].lo.x);
                }
                for (size_t i = 0; i < list.size(); ++i)
                {
                    const Triangle& a = m_triangles[list[i]];
                    auto from = step == 0 ? with.begin() + static_cast<std::ptrdiff_t>(i) + 1
                                          : std::lower_bound(with.begin(), with.end(), a.lo.x - widest - 0.001f, [&](uint32_t k, float x) { return m_triangles[k].lo.x < x; });
                    for (; from != with.end() && m_triangles[*from].lo.x <= a.hi.x + 0.001f; ++from)
                    {
                        meet(a, m_triangles[*from]);
                    }
                }
            }
        }
        std::vector<Found> found;
        for (auto& [who, one] : pairs)
        {
            if (one.area > 0.008f)
            {
                found.push_back(one);
            }
        }
        std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.area > b.area; });
        return found;
    }

    static std::string Text(const Found& found)
    {
        char line[240];
        std::snprintf(line, sizeof(line), "%s and %s: %.3f m2 about %.2f %.2f %.2f, facing %.1f %.1f %.1f", found.a.c_str(), found.b.c_str(), static_cast<double>(found.area), static_cast<double>(found.at.x),
                      static_cast<double>(found.at.y), static_cast<double>(found.at.z), static_cast<double>(found.normal.x), static_cast<double>(found.normal.y), static_cast<double>(found.normal.z));
        return line;
    }

private:
    struct Triangle
    {
        glm::vec3 at[3];
        glm::vec3 normal{0.0f};
        glm::vec3 lo{0.0f};
        glm::vec3 hi{0.0f};
        float off = 0.0f;
        uint32_t owner = 0;
    };
    std::vector<Triangle> m_triangles;
    std::vector<std::string> m_names;
};
} // namespace pred
