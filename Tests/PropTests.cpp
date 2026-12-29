#include "Engine/Core/Paths.h"
#include "Engine/Render/Mesh.h"
#include "Game/World/PropKit.h"
#include "MeshPieces.h"

#include <catch2/catch_test_macros.hpp>
#include <glm/common.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace pred;

namespace
{
struct Reach
{
    glm::vec3 lo{1.0e9f};
    glm::vec3 hi{-1.0e9f};
    void Take(const glm::vec3& p)
    {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    bool Near(const Reach& other, float slack) const { return glm::all(glm::lessThanEqual(lo, other.hi + slack)) && glm::all(glm::greaterThanEqual(hi, other.lo - slack)); }
};

bool Crosses(const glm::vec3& p, const glm::vec3& q, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
{
    const glm::vec3 way = q - p;
    const glm::vec3 ab = b - a;
    const glm::vec3 ac = c - a;
    const glm::vec3 h = glm::cross(way, ac);
    const float det = glm::dot(ab, h);
    if (std::abs(det) < 1.0e-12f)
    {
        return false;
    }
    const glm::vec3 s = (p - a) / det;
    const float u = glm::dot(s, h);
    const glm::vec3 k = glm::cross(s, ab);
    const float v = glm::dot(way, k);
    const float t = glm::dot(ac, k);
    return u >= 0.0f && v >= 0.0f && u + v <= 1.0f && t >= 0.0f && t <= 1.0f;
}

float BetweenEdges(const glm::vec3& p, const glm::vec3& q, const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 d = q - p;
    const glm::vec3 e = b - a;
    const glm::vec3 r = p - a;
    const float dd = std::max(glm::dot(d, d), 1.0e-12f);
    const float ee = std::max(glm::dot(e, e), 1.0e-12f);
    const float de = glm::dot(d, e);
    const float dr = glm::dot(d, r);
    const float er = glm::dot(e, r);
    const float under = dd * ee - de * de;
    float s = under > 1.0e-9f * dd * ee ? glm::clamp((de * er - dr * ee) / under, 0.0f, 1.0f) : 0.0f;
    const float t = glm::clamp((de * s + er) / ee, 0.0f, 1.0f);
    s = glm::clamp((de * t - dr) / dd, 0.0f, 1.0f);
    return glm::length(r + d * s - e * t);
}

// Whether any of one piece comes within `slack` of the other, or goes through it
bool Meets(const MeshData& mesh, const std::vector<uint32_t>& one, const std::vector<uint32_t>& other, const Reach& otherReach, float slack)
{
    const auto at = [&](uint32_t i) -> const glm::vec3& { return mesh.vertices[mesh.indices[i]].position; };
    for (const uint32_t f : one)
    {
        Reach mine;
        for (uint32_t k = 0; k < 3; ++k)
        {
            mine.Take(at(f + k));
        }
        if (!mine.Near(otherReach, slack))
        {
            continue;
        }
        for (const uint32_t g : other)
        {
            Reach theirs;
            for (uint32_t k = 0; k < 3; ++k)
            {
                theirs.Take(at(g + k));
            }
            if (!mine.Near(theirs, slack))
            {
                continue;
            }
            for (uint32_t k = 0; k < 3; ++k)
            {
                if (pieces::ToTriangle(at(f + k), at(g), at(g + 1), at(g + 2)) <= slack || Crosses(at(f + k), at(f + (k + 1) % 3), at(g), at(g + 1), at(g + 2)))
                {
                    return true;
                }
                for (uint32_t j = 0; j < 3; ++j)
                {
                    if (BetweenEdges(at(f + k), at(f + (k + 1) % 3), at(g + j), at(g + (j + 1) % 3)) <= slack)
                    {
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

std::string LooseIn(const MeshData& mesh, float slack)
{
    const pieces::Pieces split = pieces::Split(mesh);
    std::vector<Reach> reach(split.held.size());
    for (size_t k = 0; k < split.held.size(); ++k)
    {
        for (const uint32_t v : split.held[k])
        {
            reach[k].Take(mesh.vertices[v].position);
        }
    }
    std::vector<uint8_t> held(split.held.size(), 0);
    std::vector<size_t> todo;
    for (size_t k = 0; k < split.held.size(); ++k)
    {
        // Lying on the ground it all stands on
        if (k == static_cast<size_t>(split.largest) || (reach[k].lo.y < 0.012f && reach[k].hi.y > -0.01f))
        {
            held[k] = 1;
            todo.push_back(k);
        }
    }
    std::string out;
    const auto spread = [&]
    {
    while (!todo.empty())
    {
        const size_t by = todo.back();
        todo.pop_back();
        for (size_t k = 0; k < split.held.size(); ++k)
        {
            if (held[k] == 0 && reach[k].Near(reach[by], slack) &&
                (Meets(mesh, split.faces[k], split.faces[by], reach[by], slack) || Meets(mesh, split.faces[by], split.faces[k], reach[k], slack)))
            {
                held[k] = 1;
                todo.push_back(k);
            }
        }
    }
    };
    spread();
    // Each piece or lot of pieces nothing holds, and how far off it is
    for (;;)
    {
        size_t next = held.size();
        float gap = 1.0e9f;
        for (size_t k = 0; k < held.size(); ++k)
        {
            if (held[k] != 0 || split.faces[k].empty())
            {
                continue;
            }
            // Wholly inside one that is held
            for (size_t to = 0; to < held.size() && gap > 0.0f; ++to)
            {
                if (held[to] != 0 && reach[k].Near(reach[to], 0.0f) && pieces::Gap(mesh.vertices, mesh.indices, split.held[k], split.faces[to], slack) <= slack)
                {
                    next = k;
                    gap = 0.0f;
                }
            }
            for (float by = slack * 2.0f; by < std::min(gap, 1.0f); by *= 1.5f)
            {
                bool met = false;
                for (size_t to = 0; to < held.size() && !met; ++to)
                {
                    met = held[to] != 0 && reach[k].Near(reach[to], by) && (Meets(mesh, split.faces[k], split.faces[to], reach[to], by) || Meets(mesh, split.faces[to], split.faces[k], reach[k], by));
                }
                if (met)
                {
                    next = k;
                    gap = by;
                    break;
                }
            }
        }
        if (next == held.size())
        {
            break;
        }
        held[next] = 1;
        todo.push_back(next);
        spread();
        if (gap <= 0.0f)
        {
            continue;
        }
        const Reach& at = reach[next];
        char line[180];
        std::snprintf(line, sizeof(line), " [%.0f mm off, %zu triangles, %.3f %.3f %.3f to %.3f %.3f %.3f]", static_cast<double>(gap * 1000.0f), split.faces[next].size(), static_cast<double>(at.lo.x), static_cast<double>(at.lo.y),
                      static_cast<double>(at.lo.z), static_cast<double>(at.hi.x), static_cast<double>(at.hi.y), static_cast<double>(at.hi.z));
        out += line;
    }
    return out;
}
} // namespace

TEST_CASE("No prop has a part floating off it", "[kit][joined]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    const std::vector<std::string> names = PropKit::Names();
    REQUIRE(names.size() > 50);
    // Held by what they are put on or in: a wall, a mine's sets, a pipe rack's bents, a case, a jar's glass
    const std::vector<std::string> put = {"basin", "lift_landing", "adit_timber_bay", "adit_steel_bay", "pipe_rack_bay", "pipe_rack_end_a", "pipe_rack_end_b", "survey_battens", "airlock_pipes", "item_res_biomass", "item_res_helium3", "sh_ceiling"};
    for (const std::string& name : names)
    {
        if (std::find(put.begin(), put.end(), name) != put.end())
        {
            continue;
        }
        MeshData whole;
        for (const PropKit::Part& part : PropKit::Find(name))
        {
            const auto base = static_cast<uint32_t>(whole.vertices.size());
            whole.vertices.insert(whole.vertices.end(), part.mesh.vertices.begin(), part.mesh.vertices.end());
            for (const uint32_t index : part.mesh.indices)
            {
                whole.indices.push_back(base + index);
            }
        }
        if (whole.vertices.empty())
        {
            continue;
        }
        const std::string loose = LooseIn(whole, 0.006f);
        INFO(name << ":" << loose);
        CHECK(loose.empty());
    }
}
