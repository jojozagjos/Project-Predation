#include "Game/World/SiteRoad.h"

#include "Game/Creature/CreatureTraits.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/SiteTerrain.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <queue>

namespace pred
{
namespace
{
constexpr float kGrid = 3.0f;
constexpr float kAround = 190.0f; // out past the open ground, for the valleys

glm::vec2 Flat(const glm::vec3& at) { return {at.x, at.z}; }

float FromLine(const std::vector<glm::vec2>& line, const glm::vec2& at)
{
    float nearest = 1.0e9f;
    for (size_t k = 0; k + 1 < line.size(); ++k)
    {
        const glm::vec2 ab = line[k + 1] - line[k];
        const float t = std::clamp(glm::dot(at - line[k], ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
        nearest = std::min(nearest, glm::distance(at, line[k] + ab * t));
    }
    return nearest;
}

// Finds ways round what stands on a site
class Router
{
public:
    Router(const SitePlan& plan, const SitePlan::Valley* valley) : m_plan(plan)
    {
        m_low = glm::vec2(plan.origin.x, plan.origin.z) - glm::vec2(kAround);
        m_across = static_cast<int>(std::ceil((plan.size + kAround * 2.0f) / kGrid));
        m_cost.assign(static_cast<size_t>(m_across) * static_cast<size_t>(m_across), 0.0f);
        const glm::vec2 corner{plan.origin.x, plan.origin.z};
        for (int j = 0; j < m_across; ++j)
        {
            for (int i = 0; i < m_across; ++i)
            {
                const glm::vec2 at = At({i, j});
                const glm::vec2 local = at - corner;
                float& cost = m_cost[Index({i, j})];
                const float inside = std::min({local.x, local.y, plan.size - local.x, plan.size - local.y});
                if (inside < 8.0f)
                {
                    // Only down the valley it comes by
                    if (valley == nullptr || plan.InBuilding(at, 4.0f) ||
                        (FromLine(valley->line, at) > valley->halfWidth * 0.5f && FromLine({valley->line[valley->line.size() - 2], valley->way}, at) > 6.0f))
                    {
                        continue;
                    }
                    cost = 1.0f;
                    continue;
                }
                cost = Open(at) ? 1.0f : 0.0f;
                if (cost > 0.0f && plan.InBuilding(at, 9.0f))
                {
                    cost = 2.5f; // Not along under a wall
                }
            }
        }
    }

    std::vector<glm::vec2> Find(const glm::vec2& from, const glm::vec2& to) const
    {
        const glm::ivec2 a = Nearest(from);
        const glm::ivec2 b = Nearest(to);
        if (a.x < 0 || b.x < 0)
        {
            return {};
        }
        std::vector<float> best(m_cost.size(), 1.0e9f);
        std::vector<int> came(m_cost.size(), -1);
        using Entry = std::pair<float, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        const auto left = [&](const glm::ivec2& c) { return glm::distance(glm::vec2(c), glm::vec2(b)); };
        best[Index(a)] = 0.0f;
        open.push({left(a), static_cast<int>(Index(a))});
        const int goal = static_cast<int>(Index(b));
        while (!open.empty())
        {
            const int at = open.top().second;
            const float estimate = open.top().first;
            open.pop();
            if (at == goal)
            {
                break;
            }
            const glm::ivec2 c{at % m_across, at / m_across};
            if (estimate > best[static_cast<size_t>(at)] + left(c) + 1.0e-3f)
            {
                continue;
            }
            for (int dy = -1; dy <= 1; ++dy)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const glm::ivec2 n = c + glm::ivec2(dx, dy);
                    if ((dx == 0 && dy == 0) || n.x < 0 || n.y < 0 || n.x >= m_across || n.y >= m_across || m_cost[Index(n)] <= 0.0f)
                    {
                        continue;
                    }
                    const float through = best[static_cast<size_t>(at)] + (dx != 0 && dy != 0 ? 1.4142f : 1.0f) * m_cost[Index(n)];
                    if (through < best[Index(n)])
                    {
                        best[Index(n)] = through;
                        came[Index(n)] = at;
                        open.push({through + left(n), static_cast<int>(Index(n))});
                    }
                }
            }
        }
        if (came[static_cast<size_t>(goal)] < 0)
        {
            return {};
        }
        std::vector<glm::vec2> cells;
        for (int at = goal; at >= 0; at = came[static_cast<size_t>(at)])
        {
            cells.push_back(At({at % m_across, at / m_across}));
        }
        std::reverse(cells.begin(), cells.end());
        // Straight from one place to the furthest it can be seen from, not too far at once, and its corners cut round
        std::vector<glm::vec2> line{cells.front()};
        for (size_t i = 0; i + 1 < cells.size();)
        {
            size_t next = i + 1;
            for (size_t k = i + 2; k < cells.size() && glm::distance(cells[i], cells[k]) < 60.0f; ++k)
            {
                if (Clear(cells[i], cells[k]))
                {
                    next = k;
                }
            }
            line.push_back(cells[next]);
            i = next;
        }
        for (int pass = 0; pass < 4; ++pass)
        {
            std::vector<glm::vec2> cut{line.front()};
            for (size_t i = 0; i + 1 < line.size(); ++i)
            {
                cut.push_back(glm::mix(line[i], line[i + 1], i == 0 ? 0.0f : 0.25f));
                cut.push_back(glm::mix(line[i], line[i + 1], i + 2 == line.size() ? 1.0f : 0.75f));
            }
            // Cut only as far as it keeps off everything
            if (std::any_of(cut.begin(), cut.end(), [&](const glm::vec2& at) { return !Passable(at); }))
            {
                break;
            }
            line = std::move(cut);
        }
        return line;
    }

private:
    size_t Index(const glm::ivec2& c) const { return static_cast<size_t>(c.y) * static_cast<size_t>(m_across) + static_cast<size_t>(c.x); }
    glm::vec2 At(const glm::ivec2& c) const { return m_low + (glm::vec2(c) + glm::vec2(0.5f)) * kGrid; }
    bool Passable(const glm::vec2& at) const
    {
        const glm::ivec2 c{glm::floor((at - m_low) / kGrid)};
        return c.x >= 0 && c.y >= 0 && c.x < m_across && c.y < m_across && m_cost[Index(c)] > 0.0f;
    }
    bool Clear(const glm::vec2& a, const glm::vec2& b) const
    {
        const float length = glm::distance(a, b);
        for (float d = 0.0f; d < length; d += 1.0f)
        {
            const glm::ivec2 c{glm::floor((glm::mix(a, b, d / length) - m_low) / kGrid)};
            if (m_cost[Index(c)] <= 0.0f || m_cost[Index(c)] > 1.5f)
            {
                return false;
            }
        }
        return true;
    }
    glm::ivec2 Nearest(const glm::vec2& at) const
    {
        glm::ivec2 found{-1};
        float best = 14.0f;
        for (int j = 0; j < m_across; ++j)
        {
            for (int i = 0; i < m_across; ++i)
            {
                const float away = glm::distance(At({i, j}), at);
                if (away < best && m_cost[Index({i, j})] > 0.0f)
                {
                    best = away;
                    found = {i, j};
                }
            }
        }
        return found;
    }
    // Room for a vehicle
    bool Open(const glm::vec2& at) const
    {
        if (m_plan.InBuilding(at, 4.0f) || m_plan.pad.Covers(m_plan.OnPad(at), 2.6f))
        {
            return false;
        }
        for (const SitePlan::Lamp& lamp : m_plan.lamps)
        {
            if ((lamp.kind == SitePlan::LampKind::Pole || lamp.kind == SitePlan::LampKind::Mast) && glm::distance(Flat(lamp.position), at) < 3.4f)
            {
                return false;
            }
        }
        for (const SitePlan::Signpost& sign : m_plan.signposts)
        {
            if (glm::distance(Flat(sign.foot), at) < 3.0f)
            {
                return false;
            }
        }
        for (const SitePlan::Block& block : m_plan.blocks)
        {
            if (block.kind != SitePlan::BlockKind::Pad && glm::distance(Flat(block.centre), at) < std::max(block.size.x, block.size.z) * 0.5f + 3.0f)
            {
                return false;
            }
        }
        // Nor over a cave's way up to the open
        for (const SitePlan::Cave& cave : m_plan.caves)
        {
            for (const int p : cave.opening)
            {
                const SitePlan::Cave::Passage& passage = cave.passages[static_cast<size_t>(p)];
                if (passage.b.y + passage.radius > m_plan.origin.y - 4.0f && std::min(glm::distance(Flat(passage.b), at), glm::distance(Flat(passage.a), at)) < 13.0f)
                {
                    return false;
                }
            }
        }
        return true;
    }

    const SitePlan& m_plan;
    glm::vec2 m_low{0.0f};
    int m_across = 0;
    std::vector<float> m_cost;
};

glm::vec2 Outwards(int side) { return side == 0 ? glm::vec2(-1.0f, 0.0f) : side == 1 ? glm::vec2(1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f); }
} // namespace

std::vector<SitePlan::Road> SiteRoad::Plan(const SitePlan& plan, uint32_t seed)
{
    const SitePlan::SiteKind kind = SitePlan::KindOf(seed);
    SeededRandom random((static_cast<uint64_t>(seed) << 13) ^ 0x40ADull);
    const float chance = kind == SitePlan::SiteKind::Facility ? 0.9f : kind == SitePlan::SiteKind::Station ? 0.85f : kind == SitePlan::SiteKind::Survey ? 0.7f
                       : kind == SitePlan::SiteKind::Signal   ? 0.5f : 0.0f;
    if (random.Unit() >= chance || plan.valleys.empty())
    {
        return {};
    }
    const SitePlan::Valley& valley = plan.valleys[std::min(static_cast<size_t>(random.Unit() * static_cast<float>(plan.valleys.size())), plan.valleys.size() - 1)];
    const Router router(plan, &valley);
    // A made road where goods went in and out, tracks elsewhere
    using Type = SitePlan::FacilityType;
    const bool made = plan.type == Type::Mining || plan.type == Type::Refinery || plan.type == Type::CargoDepot;
    SitePlan::Road road;
    road.width = made ? 5.5f : 3.4f;
    road.made = made ? 0.9f : 0.35f;
    const glm::vec2 pad = plan.OffPad({plan.pad.half.x + 4.5f, 0.0f});
    glm::vec2 yard = pad;
    if (!plan.buildings.empty() && !plan.buildings.front().exits.empty())
    {
        const FacilityLayout& main = plan.buildings.front();
        // To its big door, where it has one
        const auto bay = std::find_if(main.exits.begin(), main.exits.end(), [](const FacilityLayout::Exit& exit) { return exit.bay; });
        const FacilityLayout::Exit& exit = bay != main.exits.end() ? *bay : main.exits.front();
        yard = Flat(FacilityMap::ExitOutside(main, exit, 0.0f)) + Outwards(exit.side) * 9.0f;
    }
    std::vector<SitePlan::Road> roads;
    road.line = router.Find(valley.way, yard);
    if (road.line.size() >= 2)
    {
        roads.push_back(road);
    }
    if (glm::distance(yard, pad) > 14.0f)
    {
        // From the pad to it, joining the other where they meet
        SitePlan::Road spur = road;
        spur.width = 3.4f;
        spur.line = router.Find(pad, yard);
        if (!roads.empty())
        {
            for (size_t k = 1; k < spur.line.size(); ++k)
            {
                if (FromLine(roads.front().line, spur.line[k]) < 1.5f)
                {
                    spur.line.resize(k + 1);
                    break;
                }
            }
        }
        if (spur.line.size() >= 2)
        {
            roads.push_back(std::move(spur));
        }
    }
    return roads;
}

float SiteRoad::From(const std::vector<SitePlan::Road>& roads, const glm::vec2& at)
{
    float nearest = 1.0e9f;
    for (const SitePlan::Road& road : roads)
    {
        nearest = std::min(nearest, FromLine(road.line, at) - road.width * 0.5f);
    }
    return nearest;
}
} // namespace pred
