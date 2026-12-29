#include "Game/World/StationInside.h"

#include <glm/common.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <queue>

namespace pred
{
namespace
{
constexpr float kCell = FacilityLayout::kCell;
constexpr int kHubHalf = 2; // cells either side of a hub's middle one
// How far from the dock's hub any of it goes, in cells
constexpr int kDeepest = 58;
constexpr int kWidest = 19;

struct Rolls
{
    uint64_t state;
    uint32_t Next()
    {
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return static_cast<uint32_t>((z ^ (z >> 31)) >> 32);
    }
    int Int(int low, int high) { return low + static_cast<int>(Next() % static_cast<uint32_t>(high - low + 1)); }
    bool Chance(float share) { return static_cast<float>(Next() >> 8) / 16777216.0f < share; }
};

glm::ivec2 WayOf(int side)
{
    constexpr glm::ivec2 kWays[4] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
    return kWays[side & 3];
}

struct ModuleCells
{
    int along = 0;
    int half = 0;
    int floors = 1;
};
ModuleCells CellsOf(StationPlan::Module module)
{
    switch (module)
    {
    case StationPlan::Module::Hab: return {7, 2, 3};
    case StationPlan::Module::HabLow: return {6, 2, 1};
    case StationPlan::Module::HabTall: return {5, 2, 3};
    case StationPlan::Module::HabSmall: return {4, 1, 1};
    case StationPlan::Module::Drum: return {7, 1, 1};
    }
    return {};
}

using Purpose = FacilityLayout::Purpose;

// A frame filled in cell by cell
struct Sheet
{
    StationInside inside;
    Sheet(int width, int depth, int floors)
    {
        inside.width = width;
        inside.depth = depth;
        inside.frame = std::make_shared<FacilityLayout::Frame>();
        inside.frame->floors = floors;
        inside.frame->heights.assign(static_cast<size_t>(width * depth), 0);
        inside.frame->halls.assign(static_cast<size_t>(width * depth), 0);
    }
    size_t At(int x, int z) const { return static_cast<size_t>(z * inside.width + x); }
    void Rise(int x0, int z0, int x1, int z1, int floors)
    {
        for (int z = z0; z <= z1; ++z)
        {
            for (int x = x0; x <= x1; ++x)
            {
                inside.frame->heights[At(x, z)] = floors;
            }
        }
    }
    void Hall(int x0, int z0, int x1, int z1)
    {
        for (int z = std::min(z0, z1); z <= std::max(z0, z1); ++z)
        {
            for (int x = std::min(x0, x1); x <= std::max(x0, x1); ++x)
            {
                inside.frame->halls[At(x, z)] = 1;
            }
        }
    }
    void Room(int floor, int x0, int z0, int x1, int z1, FacilityLayout::Purpose purpose)
    {
        inside.frame->rooms.push_back({floor, {std::min(x0, x1), std::min(z0, z1)}, {std::max(x0, x1), std::max(z0, z1)}, purpose});
    }
};

} // namespace

StationInside StationInside::Of(const StationPlan& plan, uint32_t seed)
{
    return Lay(plan, seed, 0);
}

StationInside StationInside::Part(const StationPlan& plan, uint32_t seed, int ways)
{
    return Lay(plan, seed, std::max(ways, 1));
}

StationInside StationInside::Lay(const StationPlan& plan, uint32_t seed, int ways)
{
    Rolls rolls{0x1A51DE0Full * (static_cast<uint64_t>(seed) + 3u)};
    StationInside inside;
    // Each hub's middle cell, from the dock's
    const glm::vec3 dock = plan.hubs[static_cast<size_t>(plan.front)].at;
    std::vector<glm::ivec2> middle;
    for (const StationPlan::Hub& hub : plan.hubs)
    {
        middle.emplace_back(static_cast<int>(std::lround((hub.at.x - dock.x) / kCell)), static_cast<int>(std::lround((hub.at.z - dock.z) / kCell)));
    }
    // The nearest by the ways between them
    std::vector<bool> in(plan.hubs.size(), false);
    std::vector<size_t> links;
    std::queue<int> todo;
    todo.push(plan.front);
    in[static_cast<size_t>(plan.front)] = true;
    int left = ways > 0 ? ways : rolls.Int(5, 7);
    while (!todo.empty() && left > 0)
    {
        const int hub = todo.front();
        todo.pop();
        for (size_t k = 0; k < plan.links.size() && left > 0; ++k)
        {
            const StationPlan::Link& link = plan.links[k];
            const int other = link.from == hub ? link.to : link.to == hub ? link.from : -1;
            if (other < 0 || in[static_cast<size_t>(other)])
            {
                continue;
            }
            const glm::ivec2 at = middle[static_cast<size_t>(other)];
            if (std::abs(at.x) > kWidest - 10 || at.y < -(kDeepest - 10) || at.y > 0)
            {
                continue;
            }
            in[static_cast<size_t>(other)] = true;
            links.push_back(k);
            todo.push(other);
            --left;
        }
    }

    // Laid out about the dock's hub first, then moved to begin at nothing
    struct Block
    {
        glm::ivec2 min{0};
        glm::ivec2 max{0};
        int floors = 1;
    };
    std::vector<Block> blocks;
    std::vector<glm::ivec2> halls;
    std::vector<Block> rooms;
    std::vector<size_t> hubBlock(plan.hubs.size(), 0);
    const auto span = [](glm::ivec2 a, glm::ivec2 b, int floors) { return Block{glm::min(a, b), glm::max(a, b), floors}; };
    for (size_t h = 0; h < plan.hubs.size(); ++h)
    {
        if (!in[h])
        {
            continue;
        }
        const glm::ivec2 at = middle[h];
        hubBlock[h] = blocks.size();
        blocks.push_back({at - glm::ivec2(kHubHalf), at + glm::ivec2(kHubHalf), 1});
        // Open but for its corners, or two ways crossing with a room in each corner
        const bool open = static_cast<int>(h) == plan.front || rolls.Chance(0.55f);
        for (int z = -kHubHalf; z <= kHubHalf; ++z)
        {
            for (int x = -kHubHalf; x <= kHubHalf; ++x)
            {
                if (open ? std::abs(x) + std::abs(z) < 2 * kHubHalf : x == 0 || z == 0)
                {
                    halls.push_back(at + glm::ivec2(x, z));
                }
            }
        }
        for (int corner = 0; corner < 4 && !open; ++corner)
        {
            const glm::ivec2 way{corner & 1 ? 1 : -1, corner & 2 ? 1 : -1};
            rooms.push_back(span(at + way, at + way * kHubHalf, 1));
        }
        inside.round.push_back(plan.hubs[h].piece);
    }
    // One width of spine for the whole of it, but where it is only a tube
    const bool wide = rolls.Chance(0.6f) && ways == 0;
    for (const size_t which : links)
    {
        const StationPlan::Link& link = plan.links[which];
        const glm::ivec2 way = WayOf(link.side);
        const glm::ivec2 across{way.y, way.x};
        const glm::ivec2 from = middle[static_cast<size_t>(link.from)] + way * (kHubHalf + 1);
        const glm::ivec2 to = middle[static_cast<size_t>(link.to)] - way * (kHubHalf + 1);
        const int half = wide && !link.thin ? 1 : 0;
        blocks.push_back(span(from - across * half, to + across * half, 1));
        for (glm::ivec2 c = from; c != to + way; c += way)
        {
            halls.push_back(c);
        }
        inside.round.insert(inside.round.end(), link.pieces.begin(), link.pieces.end());
    }
    // The modules there is room for
    struct Standing
    {
        const StationPlan::Joined* joined = nullptr;
        ModuleCells cells;
        glm::ivec2 way{0};
        glm::ivec2 across{0};
        glm::ivec2 from{0};
        glm::ivec2 to{0};
        size_t block = 0;
    };
    std::vector<Standing> standing;
    for (const StationPlan::Joined& joined : plan.modules)
    {
        const size_t hub = static_cast<size_t>(joined.hub);
        if (!in[hub])
        {
            continue;
        }
        Standing one{&joined, CellsOf(joined.module), WayOf(joined.side)};
        one.across = {one.way.y, one.way.x};
        one.from = middle[hub] + one.way * (kHubHalf + 1);
        one.to = one.from + one.way * (one.cells.along - 1);
        const Block all = span(one.from - one.across * one.cells.half, one.to + one.across * one.cells.half, 1);
        if (all.min.x < -kWidest || all.max.x > kWidest || all.min.y < -kDeepest || all.max.y > kHubHalf)
        {
            continue;
        }
        // Clear of everything else walked in, by a cell
        bool met = false;
        for (size_t k = 0; k < blocks.size() && !met; ++k)
        {
            const Block& other = blocks[k];
            met = k != hubBlock[hub] && all.min.x <= other.max.x + 1 && all.max.x >= other.min.x - 1 && all.min.y <= other.max.y + 1 && all.max.y >= other.min.y - 1;
        }
        if (met)
        {
            continue;
        }
        one.block = blocks.size();
        blocks.push_back(all);
        standing.push_back(one);
        inside.round.push_back(joined.piece);
    }
    // One hub goes up a floor or two, its modules with it: the one with the most on it, and room in one for the stairs
    int raised = -1;
    int best = 0;
    for (size_t h = 0; h < plan.hubs.size(); ++h)
    {
        int score = 0;
        bool stairs = false;
        for (const Standing& one : standing)
        {
            const bool own = one.joined->hub == static_cast<int>(h);
            stairs = stairs || (own && one.joined->module == StationPlan::Module::Hab);
            score += own ? one.cells.floors : 0;
        }
        if (in[h] && stairs && score > best)
        {
            best = score;
            raised = static_cast<int>(h);
        }
    }
    const int storeys = ways > 0 ? 1 : raised >= 0 && plan.hubs[static_cast<size_t>(raised)].levels > 1 ? 3 : 2;
    if (raised >= 0)
    {
        blocks[hubBlock[static_cast<size_t>(raised)]].floors = storeys;
    }
    for (const Standing& one : standing)
    {
        Block& all = blocks[one.block];
        all.floors = one.joined->hub == raised ? std::min(one.cells.floors, storeys) : 1;
        if (one.cells.half < 2 || (all.floors == 1 && rolls.Chance(0.35f)))
        {
            rooms.push_back(all);
            continue;
        }
        // A way down the middle of it, rooms either side and one across the end
        for (glm::ivec2 c = one.from; c != one.to - one.way; c += one.way)
        {
            halls.push_back(c);
        }
        rooms.push_back(span(one.to - one.way - one.across * one.cells.half, one.to + one.across * one.cells.half, all.floors));
    }

    glm::ivec2 low{1 << 20};
    glm::ivec2 high{-(1 << 20)};
    int floors = 1;
    for (const Block& block : blocks)
    {
        low = glm::min(low, block.min);
        high = glm::max(high, block.max);
        floors = std::max(floors, block.floors);
    }
    inside.width = high.x - low.x + 1;
    inside.depth = high.y - low.y + 1;
    inside.corner = glm::vec2(dock.x, dock.z) + (glm::vec2(low) - glm::vec2(0.5f)) * kCell;
    inside.frame = std::make_shared<FacilityLayout::Frame>();
    FacilityLayout::Frame& frame = *inside.frame;
    frame.floors = floors;
    frame.heights.assign(static_cast<size_t>(inside.width * inside.depth), 0);
    frame.halls.assign(frame.heights.size(), 0);
    const auto index = [&](glm::ivec2 c) { return static_cast<size_t>((c.y - low.y) * inside.width + (c.x - low.x)); };
    for (const Block& block : blocks)
    {
        for (int z = block.min.y; z <= block.max.y; ++z)
        {
            for (int x = block.min.x; x <= block.max.x; ++x)
            {
                frame.heights[index({x, z})] = std::max(frame.heights[index({x, z})], block.floors);
            }
        }
    }
    for (const glm::ivec2& c : halls)
    {
        frame.halls[index(c)] = 1;
    }
    for (const Block& room : rooms)
    {
        for (int f = 0; f < room.floors; ++f)
        {
            frame.rooms.push_back({f, room.min - low, room.max - low});
        }
    }
    frame.exit = glm::ivec2(0, kHubHalf) - low;
    frame.exitSide = 3;
    return inside;
}
} // namespace pred
