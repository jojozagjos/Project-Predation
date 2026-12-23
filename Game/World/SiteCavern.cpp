#include "Game/World/SiteCavern.h"

#include "Engine/Core/ParallelFor.h"
#include "Engine/Render/Sdf.h"
#include "Engine/Render/SurfaceNets.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pred
{
namespace
{
float Turn(uint32_t seed, uint32_t which)
{
    uint32_t h = seed * 0x9E3779B1u ^ which * 0x85EBCA6Bu;
    h ^= h >> 15;
    h *= 0xC2B2AE35u;
    h ^= h >> 13;
    return static_cast<float>(h & 0xFFFFu) / 65535.0f * 6.2831853f;
}

float Smooth(float from, float to, float x)
{
    return glm::smoothstep(from, to, x);
}
} // namespace

void SiteCavern::Plan(uint32_t seed, const glm::vec2& middle, float half, const glm::vec2& landing, float floor)
{
    m_there = true;
    m_seed = seed;
    m_middle = middle;
    m_half = half;
    m_landing = landing;
    m_floor = floor;
    m_pillars.clear();
}

float SiteCavern::Wall(float x, float z) const
{
    const glm::vec2 local = glm::vec2(x, z) - m_middle;
    const glm::vec2 q = glm::abs(local) - glm::vec2(m_half - 24.0f);
    const float box = glm::length(glm::max(q, glm::vec2(0.0f))) + std::min(std::max(q.x, q.y), 0.0f) - 24.0f;
    const float angle = std::atan2(local.y, local.x);
    return box - 21.0f - 7.0f * std::sin(3.0f * angle + Turn(m_seed, 1u)) - 5.0f * std::sin(7.0f * angle + Turn(m_seed, 2u));
}

float SiteCavern::Roof(float x, float z) const
{
    // Springing from the foot of the wall, over in an arch
    const float in = std::clamp(-Wall(x, z) / 85.0f, 0.0f, 1.0f);
    const float arch = std::sqrt(std::max(1.0f - (1.0f - in) * (1.0f - in), 0.0f));
    const float swell = 5.0f * (Sdf::Fbm({x * 0.016f, 0.0f, z * 0.016f}, m_seed + 5u, 2) - 0.5f) * in;
    return m_floor + 7.0f + (kHigh - 10.0f) * arch + swell;
}

float SiteCavern::Hole(float x, float z) const
{
    const glm::vec2 local = glm::vec2(x, z) - m_landing;
    const float angle = std::atan2(local.y, local.x);
    const float across = kHoleAcross + 2.6f * std::sin(2.0f * angle + Turn(m_seed, 3u)) + 1.6f * std::sin(5.0f * angle + Turn(m_seed, 4u)) + 0.9f * std::sin(9.0f * angle + Turn(m_seed, 6u));
    return glm::length(local) - across;
}

float SiteCavern::Lit(float x, float z) const
{
    return m_there ? 1.0f - Smooth(-4.0f, 26.0f, Hole(x, z)) : 1.0f;
}

bool SiteCavern::Inside(const glm::vec3& at) const
{
    return m_there && at.y < Roof(at.x, at.z) + 4.0f && Wall(at.x, at.z) < 4.0f;
}

bool SiteCavern::OnPillar(const glm::vec2& at, float margin) const
{
    return std::any_of(m_pillars.begin(), m_pillars.end(), [&](const Pillar& pillar) { return glm::distance(at, pillar.at) < pillar.radius + (pillar.high > 0.0f ? 1.0f : 5.5f) + margin; });
}

SiteCavern::Rock SiteCavern::Build(const std::function<float(float, float)>& land) const
{
    constexpr float kCellSize = 1.7f;
    const float reach = m_half + 21.0f + 12.0f + kRim;
    const glm::vec3 low{m_middle.x - reach, m_floor - 5.0f, m_middle.y - reach};
    const glm::vec3 high{m_middle.x + reach, m_floor + kLand + 22.0f, m_middle.y + reach};
    // What goes by the place on the ground alone, once for each column
    struct Column
    {
        float wall = 0.0f;
        float roof = 0.0f;
        float hole = 0.0f;
        float top = 0.0f;
        float pillar = 1.0e9f; // from the middle of the nearest, less its waist
        float mound = 1.0e9f;  // the same of the nearest standing up from the floor, less its foot
        glm::vec2 mounds{1.0f}; // that one's foot and height
    };
    const auto column = [&](float x, float z)
    {
        Column c;
        c.wall = Wall(x, z);
        c.roof = Roof(x, z);
        c.hole = Hole(x, z);
        // Down under the land's own ground at the rim
        c.top = land(x, z) - 7.0f * Smooth(13.5f, 21.0f, c.wall);
        for (const Pillar& pillar : m_pillars)
        {
            const float out = glm::distance(glm::vec2(x, z), pillar.at) - pillar.radius;
            if (pillar.high <= 0.0f)
            {
                c.pillar = std::min(c.pillar, out);
            }
            else if (out < c.mound)
            {
                c.mound = out;
                c.mounds = {pillar.radius, pillar.high};
            }
        }
        // Stone hanging from the roof, not by the hole
        const float hang = Smooth(0.60f, 0.86f, Sdf::Fbm({x * 0.13f, 3.7f, z * 0.13f}, m_seed + 9u, 2));
        c.roof -= 8.0f * hang * hang * Smooth(4.0f, 14.0f, c.hole) * Smooth(-10.0f, -30.0f, c.wall);
        return c;
    };
    const auto field = [&](const Column& c, const glm::vec3& at)
    {
        // Less than nought in the rock
        float rough = 4.6f * (Sdf::Fbm(at * 0.075f, m_seed + 11u, 3) - 0.5f) + 1.5f * (Sdf::Fbm(at * 0.24f, m_seed + 13u, 2) - 0.5f);
        // Its walls in buttresses and hollows, stepped where the beds of the rock show
        const float side = Smooth(-34.0f, -6.0f, c.wall);
        const float bed = at.y * 0.13f + 3.0f * Sdf::Fbm({at.x * 0.017f, at.y * 0.03f, at.z * 0.017f}, m_seed + 17u, 2);
        const float step = std::abs(bed - std::floor(bed) - 0.5f) * 2.0f;
        const float shows = Smooth(0.42f, 0.62f, Sdf::Fbm({at.x * 0.03f, at.y * 0.05f, at.z * 0.03f}, m_seed + 19u, 2));
        rough += side * (15.0f * (Sdf::Fbm({at.x * 0.045f, at.y * 0.02f, at.z * 0.045f}, m_seed + 15u, 2) - 0.5f) + 3.2f * shows * (Smooth(0.2f, 0.6f, step) - 0.5f));
        // Spread out at its foot, where it has come down
        const float foot = 1.0f - Smooth(-1.0f, 7.5f, at.y - m_floor);
        const float fallen = 9.0f * foot * foot * Sdf::Fbm({at.x * 0.06f, 0.0f, at.z * 0.06f}, m_seed + 21u, 2) + 2.0f * foot;
        const float open = -Sdf::SmoothUnion(-(c.wall + fallen), c.roof - at.y, 9.0f); // the space in it, less than nought in there
        float rock = -(open + rough);
        if (c.pillar < 14.0f)
        {
            const float middle = (m_floor + c.roof) * 0.5f;
            const float up = std::clamp(std::abs(at.y - middle) / std::max((c.roof - m_floor) * 0.5f, 1.0f), 0.0f, 1.2f);
            rock = Sdf::SmoothUnion(rock, c.pillar - 5.5f * up * up * up + rough * 0.6f, 5.0f);
        }
        if (c.mound < 6.0f)
        {
            const float up = std::clamp((at.y - m_floor) / c.mounds.y, 0.0f, 1.3f);
            const float slope = c.mounds.x / std::sqrt(c.mounds.x * c.mounds.x + c.mounds.y * c.mounds.y);
            rock = Sdf::SmoothUnion(rock, (c.mound + c.mounds.x * std::pow(up, 0.7f)) * (1.0f - 0.4f * slope) + rough * 0.18f, 1.2f);
        }
        // The hole widens going up, its edge broken
        const float over = std::max(at.y - (m_floor + kHigh), 0.0f);
        const float shaft = c.hole - over * 0.22f + rough * 0.45f;
        rock = Sdf::SmoothCut(rock, shaft, 3.0f);
        return std::max(rock, at.y - c.top);
    };

    DistanceGrid grid;
    grid.origin = low;
    grid.cell = kCellSize;
    grid.nx = static_cast<int>(std::ceil((high.x - low.x) / kCellSize)) + 1;
    grid.ny = static_cast<int>(std::ceil((high.y - low.y) / kCellSize)) + 1;
    grid.nz = static_cast<int>(std::ceil((high.z - low.z) / kCellSize)) + 1;
    grid.values.assign(static_cast<size_t>(grid.nx) * static_cast<size_t>(grid.ny) * static_cast<size_t>(grid.nz), 1.0f);
    ParallelFor(static_cast<size_t>(grid.nz), [&](size_t from, size_t to)
                {
                    for (size_t k = from; k < to; ++k)
                    {
                        for (int i = 0; i < grid.nx; ++i)
                        {
                            const glm::vec3 foot = grid.Corner(i, 0, static_cast<int>(k));
                            const Column c = column(foot.x, foot.z);
                            for (int j = 0; j < grid.ny; ++j)
                            {
                                const glm::vec3 at = grid.Corner(i, j, static_cast<int>(k));
                                grid.values[grid.Index(i, j, static_cast<int>(k))] = field(c, at);
                            }
                        }
                    }
                }, 4);
    MeshData surface = SurfaceNets(grid);
    // Its corners' normals from the rock itself
    const auto value = [&](const glm::vec3& at) { return field(column(at.x, at.z), at); };
    ParallelFor(surface.vertices.size(), [&](size_t from, size_t to)
                {
                    for (size_t v = from; v < to; ++v)
                    {
                        MeshVertex& vertex = surface.vertices[v];
                        constexpr float e = 0.6f;
                        const glm::vec3 p = vertex.position;
                        const glm::vec3 g{value(p + glm::vec3(e, 0.0f, 0.0f)) - value(p - glm::vec3(e, 0.0f, 0.0f)), value(p + glm::vec3(0.0f, e, 0.0f)) - value(p - glm::vec3(0.0f, e, 0.0f)),
                                          value(p + glm::vec3(0.0f, 0.0f, e)) - value(p - glm::vec3(0.0f, 0.0f, e))};
                        const float length = glm::length(g);
                        vertex.normal = length > 1.0e-6f ? g / length : glm::vec3(0.0f, 1.0f, 0.0f);
                    }
                }, 512);

    // The land on top apart from the rock under it
    Rock rock;
    std::vector<int> inside(surface.vertices.size(), -1);
    std::vector<int> over(surface.vertices.size(), -1);
    const auto keep = [&](MeshData& into, std::vector<int>& where, uint32_t index)
    {
        int& there = where[index];
        if (there < 0)
        {
            there = static_cast<int>(into.vertices.size());
            into.vertices.push_back(surface.vertices[index]);
        }
        into.indices.push_back(static_cast<uint32_t>(there));
    };
    for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
    {
        const uint32_t a = surface.indices[t];
        const uint32_t b = surface.indices[t + 1];
        const uint32_t c = surface.indices[t + 2];
        const glm::vec3 middle = (surface.vertices[a].position + surface.vertices[b].position + surface.vertices[c].position) / 3.0f;
        const float up = (surface.vertices[a].normal.y + surface.vertices[b].normal.y + surface.vertices[c].normal.y) / 3.0f;
        const bool onTop = up > 0.55f && middle.y > land(middle.x, middle.z) - 9.0f;
        // What is under the land's own ground past the rim is never seen
        if (onTop && Wall(middle.x, middle.z) > 21.5f)
        {
            continue;
        }
        for (const uint32_t index : {a, b, c})
        {
            keep(onTop ? rock.over : rock.inside, onTop ? over : inside, index);
        }
    }
    return rock;
}
} // namespace pred
