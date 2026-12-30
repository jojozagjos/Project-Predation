#include "Game/World/FacilityLayout.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <set>
#include <tuple>

namespace pred
{
namespace
{
// SplitMix64
class Random
{
public:
    explicit Random(uint64_t seed) : m_state(seed) {}
    uint64_t Next()
    {
        uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float Unit() { return static_cast<float>(Next() >> 40) / static_cast<float>(1ull << 24); }
    int Int(int low, int high) { return low + static_cast<int>(Next() % static_cast<uint64_t>(high - low + 1)); }
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    bool Chance(float p) { return Unit() < p; }

private:
    uint64_t m_state;
};

constexpr int kWellBase = 1000;

// One end of a corridor
struct Node
{
    int floor = 0;
    glm::vec2 centre{0.0f};
    int room = -1;
    int well = -1;
    glm::ivec2 inside{0};
    glm::ivec2 outside{0};
};

struct Planner
{
    FacilityLayout& plan;
    Random random;
    std::set<std::tuple<int, int, int>> furnished;
    bool housed = false; // one of an outpost's
    static constexpr float kUnfit = 100.0f;

    bool InBounds(int x, int z) const { return x >= 0 && z >= 0 && x < plan.width && z < plan.depth; }
    FacilityLayout::Cell& CellAt(int f, int x, int z) { return plan.cells[plan.Index(f, x, z)]; }
    int& OwnerAt(int f, int x, int z) { return plan.roomOf[plan.Index(f, x, z)]; }

    // Whether a rectangle, with a margin of `gap` cells round it
    bool Free(int floorLow, int floorHigh, glm::ivec2 min, glm::ivec2 max, int gap, bool againstOutside = false)
    {
        for (int f = floorLow; f <= floorHigh; ++f)
        {
            for (int z = min.y - gap; z <= max.y + gap; ++z)
            {
                for (int x = min.x - gap; x <= max.x + gap; ++x)
                {
                    const bool margin = x < min.x || x > max.x || z < min.y || z > max.y;
                    const bool outside = !InBounds(x, z) || CellAt(f, x, z) == FacilityLayout::Cell::Outside;
                    if (margin && againstOutside && outside)
                    {
                        continue;
                    }
                    if (!InBounds(x, z) || CellAt(f, x, z) != FacilityLayout::Cell::Solid)
                    {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    // The building's shape (Options::massing)
    void Shape(FacilityLayout::Massing massing, bool ruined, bool sunken)
    {
        using Massing = FacilityLayout::Massing;
        constexpr int kArm = 6;
        const int w = plan.width;
        const int d = plan.depth;
        const int top = plan.floors;
        const int lowest = plan.ground + 1; // every part of it has the ground floor
        plan.heights.assign(static_cast<size_t>(w * d), top);
        for (int attempt = 0; attempt < 16 && massing != Massing::Block; ++attempt)
        {
            std::vector<int> h(static_cast<size_t>(w * d), top);
            // A rectangle of cells measured from one side (0 -x, 1 +x, 2 -z, 3 +z)
            const int side = random.Int(0, 3);
            const int length = side < 2 ? d : w;
            const int deep = side < 2 ? w : d;
            const auto fromSide = [&](int s, int u0, int u1, int v0, int v1, int value)
            {
                for (int u = std::max(u0, 0); u < u1; ++u)
                {
                    for (int v = std::max(v0, 0); v < v1; ++v)
                    {
                        const int x = s == 0 ? v : s == 1 ? w - 1 - v : u;
                        const int z = s == 2 ? v : s == 3 ? d - 1 - v : u;
                        if (x >= 0 && z >= 0 && x < w && z < d)
                        {
                            int& cell = h[static_cast<size_t>(z * w + x)];
                            cell = std::min(cell, value);
                        }
                    }
                }
            };
            const auto cut = [&](int u0, int u1, int v0, int v1) { fromSide(side, u0, u1, v0, v1, 0); };
            const auto span = [&](int low, int high) { return high >= low ? random.Int(low, high) : -1; };
            bool shaped = true;
            switch (massing)
            {
            case Massing::Block: break;
            case Massing::L:
            {
                // A corner taken out
                const int a = span(std::max(4, length * 2 / 5), length - kArm);
                const int b = span(std::max(4, deep * 2 / 5), deep - kArm);
                shaped = a > 0 && b > 0;
                if (shaped)
                {
                    const bool far = random.Chance(0.5f);
                    cut(far ? length - a : 0, far ? length : a, 0, b);
                }
                break;
            }
            case Massing::T:
            {
                // Both corners of one side taken out
                const int stem = span(kArm, length - 8);
                const int b = span(4, deep - kArm);
                shaped = stem > 0 && b > 0;
                if (shaped)
                {
                    const int left = (length - stem) / 2;
                    cut(0, left, 0, b);
                    cut(left + stem, length, 0, b);
                }
                break;
            }
            case Massing::U:
            case Massing::H:
            {
                // The middle of one side taken out
                const int gap = span(4, length - 2 * kArm);
                const int b = span(4, massing == Massing::H ? (deep - kArm) / 2 : deep - kArm);
                shaped = gap > 0 && b > 0;
                if (shaped)
                {
                    const int left = (length - gap) / 2;
                    cut(left, left + gap, 0, b);
                    if (massing == Massing::H)
                    {
                        fromSide(side ^ 1, left, left + gap, 0, b, 0);
                    }
                }
                break;
            }
            case Massing::Cross:
            {
                // All four corners taken out
                const int a = span(4, (length - kArm) / 2);
                const int b = span(4, (deep - kArm) / 2);
                shaped = a > 0 && b > 0;
                if (shaped)
                {
                    cut(0, a, 0, b);
                    cut(length - a, length, 0, b);
                    cut(0, a, deep - b, deep);
                    cut(length - a, length, deep - b, deep);
                }
                break;
            }
            case Massing::Court:
            {
                // A ring of wings round a courtyard open to the sky
                const int t = span(kArm, std::min(w, d) / 2 - 3);
                shaped = t > 0 && w - 2 * t >= 4 && d - 2 * t >= 4;
                if (shaped)
                {
                    cut(t, length - t, t, deep - t);
                }
                break;
            }
            case Massing::Stepped:
            {
                // Stepping back as it rises
                shaped = top - lowest >= 1;
                const int sides = random.Int(1, 2);
                for (int k = 0; shaped && k < sides; ++k)
                {
                    const int s = k == 0 ? side : random.Int(0, 3);
                    const int band = random.Int(3, std::max(3, (s < 2 ? w : d) / 3));
                    fromSide(s, 0, s < 2 ? d : w, 0, band, random.Int(lowest, top - 1));
                }
                break;
            }
            case Massing::Tower:
            {
                // A lower hall, a storey or two, with a tower standing out of it
                shaped = top - lowest >= 1;
                if (shaped)
                {
                    const int podium = random.Int(lowest, std::min(lowest + 1, top - 1));
                    const int tw = random.Int(std::max(kArm + 2, w * 3 / 10), std::max(kArm + 2, w * 3 / 5));
                    const int td = random.Int(std::max(kArm + 2, d * 3 / 10), std::max(kArm + 2, d * 3 / 5));
                    const int tx = random.Int(0, std::max(0, w - tw));
                    const int tz = random.Int(0, std::max(0, d - td));
                    for (int z = 0; z < d; ++z)
                    {
                        for (int x = 0; x < w; ++x)
                        {
                            if (x < tx || x >= tx + tw || z < tz || z >= tz + td)
                            {
                                h[static_cast<size_t>(z * w + x)] = podium;
                            }
                        }
                    }
                }
                break;
            }
            case Massing::Buried:
            {
                // Mostly under the ground
                shaped = plan.ground >= 1;
                if (shaped)
                {
                    std::fill(h.begin(), h.end(), plan.ground);
                    const int bw = sunken ? random.Int(7, 8) : random.Int(8, std::max(8, std::min(11, length - 4)));
                    const int bd = sunken ? 6 : random.Int(6, std::max(6, std::min(8, deep - 4)));
                    const int u0 = random.Int(2, std::max(2, length - bw - 2));
                    for (int u = u0; u < u0 + bw && u < length; ++u)
                    {
                        for (int v = 0; v < bd && v < deep; ++v)
                        {
                            const int x = side == 0 ? v : side == 1 ? w - 1 - v : u;
                            const int z = side == 2 ? v : side == 3 ? d - 1 - v : u;
                            h[static_cast<size_t>(z * w + x)] = top;
                        }
                    }
                }
                break;
            }
            }
            // Now and then a wing of an L, T, U, H or cross lower than the rest
            if (shaped && top - lowest >= 1 &&
                (massing == Massing::L || massing == Massing::T || massing == Massing::U || massing == Massing::H || massing == Massing::Cross) &&
                random.Chance(0.45f))
            {
                const int s = random.Int(0, 3);
                fromSide(s, 0, s < 2 ? d : w, 0, random.Int(kArm, std::max(kArm, (s < 2 ? w : d) / 2)), random.Int(lowest, top - 1));
            }
            if (shaped && Fits(h, massing == Massing::Buried, sunken ? 36 : 48))
            {
                plan.heights = std::move(h);
                break;
            }
        }
        // Half fallen in (Options::ruined)
        for (int attempt = 0; attempt < 8 && ruined && massing != Massing::Buried; ++attempt)
        {
            const int way = random.Int(0, 9);
            glm::ivec2 min{0};
            glm::ivec2 size{0};
            if (way < 4)
            {
                size = {std::clamp(w * random.Int(30, 50) / 100, 3, w - kArm), std::clamp(d * random.Int(30, 50) / 100, 3, d - kArm)};
                min = {random.Chance(0.5f) ? 0 : w - size.x, random.Chance(0.5f) ? 0 : d - size.y};
            }
            else
            {
                const int side = random.Int(0, 3);
                const int length = side < 2 ? d : w; // along the side
                const int deep = side < 2 ? w : d;   // in from it
                const bool strip = way >= 8;
                const int along = strip ? length : std::clamp(length * random.Int(30, 50) / 100, 3, std::max(3, length - 4));
                const int in = std::clamp(deep * (strip ? random.Int(20, 30) : random.Int(25, 40)) / 100, 2, deep - kArm);
                const int from = strip ? 0 : random.Int(2, std::max(2, length - along - 2));
                const int at = side == 0 || side == 2 ? 0 : deep - in;
                min = side < 2 ? glm::ivec2(at, from) : glm::ivec2(from, at);
                size = side < 2 ? glm::ivec2(in, along) : glm::ivec2(along, in);
            }
            const glm::ivec2 max = min + size - glm::ivec2(1);
            std::vector<int> h = plan.heights;
            FacilityLayout::Ruin ruin;
            ruin.min = min;
            ruin.max = max;
            int cut = 0;
            int left = 0;
            for (int z = 0; z < d; ++z)
            {
                for (int x = 0; x < w; ++x)
                {
                    int& here = h[static_cast<size_t>(z * w + x)];
                    if (x >= min.x && x <= max.x && z >= min.y && z <= max.y)
                    {
                        ruin.heights.push_back(here);
                        cut += here > 0 ? 1 : 0;
                        here = 0;
                    }
                    left += here > 0 ? 1 : 0;
                }
            }
            if (cut >= 6 && left >= cut * 2 && Fits(h, false, 48))
            {
                plan.heights = std::move(h);
                plan.ruin = std::move(ruin);
                break;
            }
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < d; ++z)
            {
                for (int x = 0; x < w; ++x)
                {
                    if (f >= plan.heights[static_cast<size_t>(z * w + x)])
                    {
                        CellAt(f, x, z) = FacilityLayout::Cell::Outside;
                    }
                }
            }
        }
    }

    bool Fits(const std::vector<int>& h, bool buried, int fewest) const
    {
        const int w = plan.width;
        const int d = plan.depth;
        const auto at = [&](int x, int z) { return x < 0 || z < 0 || x >= w || z >= d ? 0 : h[static_cast<size_t>(z * w + x)]; };
        for (int z = 0; z <= d; ++z)
        {
            for (int x = 0; x <= w; ++x)
            {
                const int a = at(x - 1, z - 1);
                const int b = at(x, z - 1);
                const int c = at(x - 1, z);
                const int e = at(x, z);
                if (std::min(a, e) > std::max(b, c) || std::min(b, c) > std::max(a, e))
                {
                    return false;
                }
                if (x < w && z < d && e > 0 && e <= plan.ground && !buried)
                {
                    return false;
                }
            }
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            std::vector<bool> seen(static_cast<size_t>(w * d), false);
            int count = 0;
            int reached = 0;
            std::vector<glm::ivec2> todo;
            for (int z = 0; z < d; ++z)
            {
                for (int x = 0; x < w; ++x)
                {
                    if (at(x, z) > f && count++ == 0)
                    {
                        todo.push_back({x, z});
                        seen[static_cast<size_t>(z * w + x)] = true;
                    }
                }
            }
            while (!todo.empty())
            {
                const glm::ivec2 c = todo.back();
                todo.pop_back();
                ++reached;
                for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                {
                    const glm::ivec2 n = c + step;
                    if (at(n.x, n.y) > f && !seen[static_cast<size_t>(n.y * w + n.x)])
                    {
                        seen[static_cast<size_t>(n.y * w + n.x)] = true;
                        todo.push_back(n);
                    }
                }
            }
            if (reached != count || count < fewest)
            {
                return false;
            }
        }
        return true;
    }

    // A lift, in a building of three floors or more
    void PlaceLift()
    {
        if (plan.floors < 3 || !random.Chance(std::min(0.45f + 0.15f * static_cast<float>(plan.floors - 3), 0.9f)))
        {
            return;
        }
        for (int attempt = 0; attempt < 200; ++attempt)
        {
            FacilityLayout::Stairwell lift;
            lift.way = FacilityLayout::Stairwell::Way::Lift;
            lift.floor = 0;
            lift.alongX = random.Chance(0.5f);
            lift.rising = random.Chance(0.5f);
            lift.min = {random.Int(2, plan.width - 3), random.Int(2, plan.depth - 3)};
            lift.max = lift.min;
            const int height = plan.Height(lift.min.x, lift.min.y);
            if (height < 3 || !Free(0, height - 1, lift.min, lift.max, 1))
            {
                continue;
            }
            lift.levels = height - 1;
            const int index = static_cast<int>(plan.stairwells.size());
            for (int f = 0; f < height; ++f)
            {
                CellAt(f, lift.min.x, lift.min.y) = FacilityLayout::Cell::Stair;
                OwnerAt(f, lift.min.x, lift.min.y) = kWellBase + index;
            }
            plan.stairwells.push_back(lift);
            return;
        }
    }

    void PlaceStairwells()
    {
        for (int f = 0; f + 1 < plan.floors; ++f)
        {
            const int wanted = random.Int(1, 2);
            for (int attempt = 0; attempt < 200 && wanted > 0; ++attempt)
            {
                int placedHere = 0;
                for (const FacilityLayout::Stairwell& well : plan.stairwells)
                {
                    placedHere += well.floor == f && well.way != FacilityLayout::Stairwell::Way::Lift ? 1 : 0;
                }
                if (placedHere >= wanted)
                {
                    break;
                }
                FacilityLayout::Stairwell well;
                well.floor = f;
                well.alongX = random.Chance(0.5f);
                well.rising = random.Chance(0.5f);
                if (placedHere > 0 && random.Chance(0.6f))
                {
                    well.way = FacilityLayout::Stairwell::Way::Ladder;
                }
                const bool ladder = well.way == FacilityLayout::Stairwell::Way::Ladder;
                // One cell wide, three long
                const glm::ivec2 size = ladder ? glm::ivec2(1, 1) : well.alongX ? glm::ivec2(3, 1) : glm::ivec2(1, 3);
                // Room at the ends for the way in and the way out
                well.min = {random.Int(2, plan.width - size.x - 2), random.Int(2, plan.depth - size.y - 2)};
                well.max = well.min + size - glm::ivec2(1);
                if (!Free(f, f + 1, well.min, well.max, 1))
                {
                    continue;
                }
                // Not right on top of another floor's stairwell either
                bool clear = true;
                for (const FacilityLayout::Stairwell& other : plan.stairwells)
                {
                    clear = clear && !(other.min.x <= well.max.x + 1 && other.max.x >= well.min.x - 1 &&
                                       other.min.y <= well.max.y + 1 && other.max.y >= well.min.y - 1);
                }
                if (!clear)
                {
                    continue;
                }
                const int index = static_cast<int>(plan.stairwells.size());
                for (int ff = f; ff <= f + 1; ++ff)
                {
                    for (int z = well.min.y; z <= well.max.y; ++z)
                    {
                        for (int x = well.min.x; x <= well.max.x; ++x)
                        {
                            CellAt(ff, x, z) = FacilityLayout::Cell::Stair;
                            OwnerAt(ff, x, z) = kWellBase + index;
                        }
                    }
                }
                plan.stairwells.push_back(well);
            }
        }
    }

    // Whether a cell has the outside beside it, past the building's wall
    bool AgainstOutside(int f, glm::ivec2 c) const
    {
        for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
        {
            const glm::ivec2 n = c + step;
            if (!InBounds(n.x, n.y) || plan.At(f, n.x, n.y) == FacilityLayout::Cell::Outside)
            {
                return true;
            }
        }
        return false;
    }

    // What some of a frame's rooms are for
    std::vector<std::pair<size_t, FacilityLayout::Purpose>> settled;

    // A ship's bridge, always there to be got to
    bool Bridge(int room) const
    {
        return std::any_of(settled.begin(), settled.end(), [&](const auto& one)
                           { return static_cast<int>(one.first) == room && one.second == FacilityLayout::Purpose::Control; });
    }

    // A place whose shape is settled (Options::frame): its ways and whole rooms, everything left filled in after
    void LayFrame(const FacilityLayout::Frame& frame)
    {
        plan.heights = frame.heights;
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    if (f >= plan.heights[static_cast<size_t>(z * plan.width + x)])
                    {
                        CellAt(f, x, z) = FacilityLayout::Cell::Outside;
                    }
                }
            }
        }
        const auto hall = [&](glm::ivec2 c) { return frame.halls[static_cast<size_t>(c.y * plan.width + c.x)] != 0; };
        const auto whole = [&](int f, glm::ivec2 c)
        {
            return std::any_of(frame.rooms.begin(), frame.rooms.end(), [&](const FacilityLayout::Frame::Whole& room)
                               { return room.floor == f && c.x >= room.min.x && c.x <= room.max.x && c.y >= room.min.y && c.y <= room.max.y; });
        };
        // Stairs, every place they could go looked at
        for (int f = 0; f + 1 < plan.floors; ++f)
        {
            const auto there = [&](glm::ivec2 c)
            { return InBounds(c.x, c.y) && plan.Height(c.x, c.y) > f + 1 && !whole(f, c) && !whole(f + 1, c); };
            std::vector<FacilityLayout::Stairwell> could;
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    for (int turned = 0; turned < 4; ++turned)
                    {
                        FacilityLayout::Stairwell well;
                        well.floor = f;
                        well.alongX = (turned & 1) != 0;
                        well.rising = (turned & 2) != 0;
                        const glm::ivec2 way = well.alongX ? glm::ivec2(1, 0) : glm::ivec2(0, 1);
                        well.min = {x, z};
                        well.max = well.min + way * 2;
                        bool fits = there(well.min - way) && there(well.max + way);
                        for (int k = 0; k < 3 && fits; ++k)
                        {
                            const glm::ivec2 c = well.min + way * k;
                            fits = there(c) && !hall(c) && CellAt(f, c.x, c.y) == FacilityLayout::Cell::Solid && CellAt(f + 1, c.x, c.y) == FacilityLayout::Cell::Solid;
                        }
                        if (fits)
                        {
                            could.push_back(well);
                        }
                    }
                }
            }
            if (could.empty())
            {
                continue;
            }
            const FacilityLayout::Stairwell well = could[static_cast<size_t>(random.Int(0, static_cast<int>(could.size()) - 1))];
            const int index = static_cast<int>(plan.stairwells.size());
            for (int ff = f; ff <= f + 1; ++ff)
            {
                for (int z = well.min.y; z <= well.max.y; ++z)
                {
                    for (int x = well.min.x; x <= well.max.x; ++x)
                    {
                        CellAt(ff, x, z) = FacilityLayout::Cell::Stair;
                        OwnerAt(ff, x, z) = kWellBase + index;
                    }
                }
            }
            plan.stairwells.push_back(well);
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    if (hall({x, z}) && Unmade(f, {x, z}))
                    {
                        CellAt(f, x, z) = FacilityLayout::Cell::Corridor;
                    }
                }
            }
        }
        for (const FacilityLayout::Frame::Whole& room : frame.rooms)
        {
            MakeRoom(room.floor, room.min, room.max, false);
            if (room.purpose != FacilityLayout::Purpose::None)
            {
                settled.emplace_back(plan.rooms.size() - 1, room.purpose);
            }
        }
        LayCorridors();
        FillRooms();
        Furnish();
        DoorRooms();
        plan.exits.push_back({frame.exit, frame.exitSide, -1});
    }

    // An outpost's building, laid out from its front: u along it, v back from it
    struct Front
    {
        int side = 2;
        int width = 0;
        int depth = 0;
        glm::ivec2 low{0};
        int Along() const { return side < 2 ? depth : width; }
        int Deep() const { return side < 2 ? width : depth; }
        glm::ivec2 At(int u, int v) const
        {
            return low + (side == 0 ? glm::ivec2(v, u) : side == 1 ? glm::ivec2(width - 1 - v, u) : side == 2 ? glm::ivec2(u, v) : glm::ivec2(u, depth - 1 - v));
        }
        glm::ivec2 In() const { return At(0, 1) - At(0, 0); }
        glm::ivec2 Right() const { return At(1, 0) - At(0, 0); }
    };

    int HouseRoom(const Front& front, int f, int u0, int v0, int u1, int v1, FacilityLayout::Purpose purpose)
    {
        const glm::ivec2 a = front.At(u0, v0);
        const glm::ivec2 b = front.At(u1, v1);
        MakeRoom(f, glm::min(a, b), glm::max(a, b), false);
        plan.rooms.back().purpose = purpose;
        plan.rooms.back().dark = false;
        return static_cast<int>(plan.rooms.size()) - 1;
    }

    // A flight from floor `f` up along row `v`, its ends open to the corridor beside it
    void HouseStair(const Front& front, int f, int u, int v)
    {
        FacilityLayout::Stairwell well;
        well.floor = f;
        well.alongX = front.side >= 2;
        well.rising = true;
        const glm::ivec2 a = front.At(u + 1, v);
        const glm::ivec2 b = front.At(u + 3, v);
        well.min = glm::min(a, b);
        well.max = glm::max(a, b);
        const int index = static_cast<int>(plan.stairwells.size());
        for (int ff = f; ff <= f + 1; ++ff)
        {
            for (int k = 0; k < 5; ++k)
            {
                const glm::ivec2 c = front.At(u + k, v);
                const bool end = k == 0 || k == 4;
                CellAt(ff, c.x, c.y) = end ? FacilityLayout::Cell::Corridor : FacilityLayout::Cell::Stair;
                OwnerAt(ff, c.x, c.y) = end ? -1 : kWellBase + index;
            }
        }
        plan.stairwells.push_back(well);
    }

    // A lift through every floor at `at`, its doors to `before`, and an open way past it at `beside` to what is behind
    void HouseLift(glm::ivec2 at, glm::ivec2 before, glm::ivec2 beside)
    {
        FacilityLayout::Stairwell lift;
        lift.way = FacilityLayout::Stairwell::Way::Lift;
        lift.floor = 0;
        lift.levels = plan.floors - 1;
        lift.alongX = before.x != at.x;
        lift.rising = lift.alongX ? before.x < at.x : before.y < at.y;
        lift.min = at;
        lift.max = at;
        const int index = static_cast<int>(plan.stairwells.size());
        for (int f = 0; f < plan.floors; ++f)
        {
            CellAt(f, at.x, at.y) = FacilityLayout::Cell::Stair;
            OwnerAt(f, at.x, at.y) = kWellBase + index;
            CellAt(f, beside.x, beside.y) = FacilityLayout::Cell::Corridor;
            OwnerAt(f, beside.x, beside.y) = -1;
        }
        plan.stairwells.push_back(lift);
    }

    // Rooms side by side from `u0` to `u1`, each about `wide`, for what is next in `uses`, and once each of those has its place for what is in `more`
    void HouseRow(const Front& front, int f, int u0, int u1, int v0, int v1, int wide, const std::vector<FacilityLayout::Purpose>& uses, const std::vector<FacilityLayout::Purpose>& more, size_t& next)
    {
        const int cells = u1 - u0 + 1;
        if (cells <= 0 || v1 < v0)
        {
            return;
        }
        const int parts = std::max(1, (cells + wide / 2) / wide);
        int at = u0;
        for (int k = 0; k < parts; ++k)
        {
            const int to = u0 + cells * (k + 1) / parts - 1;
            HouseRoom(front, f, at, v0, to, v1, next < uses.size() ? uses[next] : more[(next - uses.size()) % more.size()]);
            ++next;
            at = to + 1;
        }
    }

    // Two rooms behind a flight, each reached from one end of it
    void BesideStair(const Front& front, int f, int u, int v0, int v1, FacilityLayout::Purpose small, FacilityLayout::Purpose large)
    {
        HouseRoom(front, f, u, v0, u + 1, v1, small);
        HouseRoom(front, f, u + 2, v0, u + 4, v1, large);
    }

    // A hall two storeys high at the front, a passage and rooms on two floors behind it
    void LayHall(const Front& front, FacilityLayout::House house, int door, int cut)
    {
        using P = FacilityLayout::Purpose;
        using H = FacilityLayout::House;
        const int along = front.Along();
        const int deep = front.Deep();
        const int back = deep >= 9 ? 4 : 3;
        const int hall = deep - back;
        const int main = HouseRoom(front, 0, 0, 0, along - 1, hall - 1, house == H::Store ? P::Shop : house == H::Yard ? P::Assembly : P::Workshop);
        plan.rooms[static_cast<size_t>(main)].tall = true;
        plan.entranceRoom = main;
        for (int v = 0; v < hall; ++v)
        {
            for (int u = 0; u < along; ++u)
            {
                const glm::ivec2 c = front.At(u, v);
                CellAt(1, c.x, c.y) = FacilityLayout::Cell::Void;
                OwnerAt(1, c.x, c.y) = main;
            }
        }
        for (int f = 0; f < 2; ++f)
        {
            for (int u = 0; u < along; ++u)
            {
                const glm::ivec2 c = front.At(u, hall);
                CellAt(f, c.x, c.y) = FacilityLayout::Cell::Corridor;
            }
        }
        // The stairs at the end further from the door
        const bool right = door * 2 < along;
        const int stair = right ? along - 5 : 0;
        HouseStair(front, 0, stair, hall + 1);
        const std::vector<P> ground = house == H::Store   ? std::vector<P>{P::Store, P::Store, P::Office}
                                      : house == H::Yard  ? std::vector<P>{P::Workshop, P::Store, P::Office}
                                                          : std::vector<P>{P::Plant, P::Store, P::Office};
        const std::vector<P> upper = house == H::Store ? std::vector<P>{P::Office, P::Mess, P::Quarters}
                                     : house == H::Yard ? std::vector<P>{P::Control, P::Office, P::Mess}
                                                        : std::vector<P>{P::Office, P::Mess, P::Store};
        const std::vector<P> more{P::Store, P::Office};
        // The end of its back away from the stairs, on both floors or only the upper
        const int off = std::clamp(along / 3 + random.Int(0, 1), 4, along - 9);
        for (int f = 0; f < 2; ++f)
        {
            size_t next = 0;
            const int less = (cut & 1) != 0 || ((cut & 8) != 0 && f == 1) ? off : 0;
            if (less > 0)
            {
                CutAway(front, f, right ? 0 : along - less, right ? less - 1 : along - 1, hall + 1, deep - 1);
            }
            BesideStair(front, f, stair, hall + 2, deep - 1, P::Washroom, f == 0 ? P::Store : P::Office);
            HouseRow(front, f, right ? less : 5, right ? along - 6 : along - 1 - less, hall + 1, deep - 1, 4, f == 0 ? ground : upper, more, next);
        }
    }

    // Nothing built there from floor `f` up
    void CutAway(const Front& front, int f, int u0, int u1, int v0, int v1)
    {
        for (int v = v0; v <= v1; ++v)
        {
            for (int u = u0; u <= u1; ++u)
            {
                const glm::ivec2 c = front.At(u, v);
                int& high = plan.heights[static_cast<size_t>(c.y * plan.width + c.x)];
                high = std::min(high, f);
                for (int ff = f; ff < plan.floors; ++ff)
                {
                    CellAt(ff, c.x, c.y) = FacilityLayout::Cell::Outside;
                    OwnerAt(ff, c.x, c.y) = -1;
                }
            }
        }
    }

    // A corridor down the middle of every floor, rooms along both its sides
    void LaySpine(const Front& front, FacilityLayout::House house, int door, int cut)
    {
        using P = FacilityLayout::Purpose;
        using H = FacilityLayout::House;
        const int along = front.Along();
        const int deep = front.Deep();
        const int middle = deep / 2;
        const bool sleeps = house == H::Quarters;
        const int wide = sleeps ? 2 : 3;
        // How much of each corner is left off, and of the top floor
        const int most = std::max(4, along * 2 / 5);
        const int backRight = (cut & 1) != 0 ? random.Int(4, std::min(most, along - 9)) : 0;
        const int frontLeft = (cut & 2) != 0 ? std::min(random.Int(3, most), door - 2) : 0;
        const int frontRight = (cut & 4) != 0 && plan.floors == 2 ? std::min(random.Int(3, most), along - 3 - door) : 0;
        const int top = plan.floors - 1;
        // The top one's kept by the flight up to it
        const bool keepsRight = top == 2;
        const int shorter = (cut & 8) != 0 && top > 0 ? random.Int(along / 3, along / 2) : 0;
        const auto low = [&](int f) { return f == top && keepsRight ? shorter : 0; };
        const auto high = [&](int f) { return along - 1 - (f == top && !keepsRight ? shorter : 0); };
        CutAway(front, 0, along - backRight, along - 1, middle + 1, deep - 1);
        CutAway(front, 0, 0, frontLeft - 1, 0, middle - 1);
        CutAway(front, 0, along - frontRight, along - 1, 0, middle - 1);
        if (shorter > 0)
        {
            CutAway(front, top, keepsRight ? 0 : along - shorter, keepsRight ? shorter - 1 : along - 1, 0, deep - 1);
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int u = low(f); u <= high(f); ++u)
            {
                const glm::ivec2 c = front.At(u, middle);
                CellAt(f, c.x, c.y) = FacilityLayout::Cell::Corridor;
            }
        }
        // No flight over another
        struct Spot
        {
            bool front = false;
            bool right = false;
        };
        static constexpr Spot kSpots[] = {{false, false}, {true, true}, {false, true}, {true, false}};
        for (int f = 0; f + 1 < plan.floors; ++f)
        {
            const Spot spot = kSpots[static_cast<size_t>(f) % std::size(kSpots)];
            HouseStair(front, f, spot.right ? along - 5 : 0, spot.front ? middle - 1 : middle + 1);
        }
        // A lift at the far end from the first of them, where every floor reaches
        const int shaft = along - 1 - backRight;
        const bool lift = plan.floors == 3 && shaft - 2 - std::max(5, shorter) >= 1;
        if (lift)
        {
            HouseLift(front.At(shaft, middle + 1), front.At(shaft, middle), front.At(shaft - 1, middle + 1));
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            std::vector<P> uses;
            std::vector<P> more{P::Office, P::Store, P::Office};
            if (f == 0)
            {
                uses = sleeps || house == H::Operations ? std::vector<P>{P::Mess, P::Kitchen, P::Medbay, P::Store} : std::vector<P>{P::Mess, P::Kitchen, P::Office, P::Lab, P::Store};
                more = sleeps ? std::vector<P>{P::Quarters, P::Store} : std::vector<P>{P::Office, P::Plant, P::Office, P::Store};
            }
            else if (sleeps)
            {
                uses = {P::Quarters};
                more = {P::Quarters};
            }
            else if (house == H::Operations)
            {
                uses = f == plan.floors - 1 ? std::vector<P>{P::Control, P::Servers, P::Office, P::Lab} : std::vector<P>{P::Office, P::Lab, P::Office, P::Store};
            }
            else
            {
                uses = f == plan.floors - 1 ? std::vector<P>{P::Office, P::Servers, P::Office, P::Lab} : std::vector<P>{P::Office, P::Office, P::Lab, P::Store};
            }
            size_t next = 0;
            bool washed = false;
            for (const bool ahead : {true, false})
            {
                const int v0 = ahead ? 0 : middle + 1;
                const int v1 = ahead ? middle - 1 : deep - 1;
                int from = std::max(low(f), ahead ? frontLeft : 0);
                int to = std::min(high(f), along - 1 - (ahead ? frontRight : backRight));
                for (int k = std::max(f - 1, 0); k <= f && k + 1 < plan.floors; ++k)
                {
                    const Spot spot = kSpots[static_cast<size_t>(k) % std::size(kSpots)];
                    if (spot.front != ahead)
                    {
                        continue;
                    }
                    // What is left past the flight
                    const int u = spot.right ? along - 5 : 0;
                    (spot.right ? to : from) = spot.right ? along - 6 : 5;
                    if (ahead ? v1 - 1 >= v0 : v0 + 1 <= v1)
                    {
                        BesideStair(front, f, u, ahead ? v0 : v0 + 1, ahead ? v1 - 1 : v1, washed ? P::Store : P::Washroom, f == 0 ? P::Store : sleeps ? P::Quarters : P::Office);
                        washed = true;
                    }
                }
                if (f == 0 && ahead)
                {
                    int left = std::max(door - 2, from);
                    int right = std::min(door + 2, to);
                    left = left - from < 2 ? from : left;
                    right = to - right < 2 ? to : right;
                    plan.entranceRoom = HouseRoom(front, f, left, v0, right, v1, P::Lobby);
                    HouseRow(front, f, from, left - 1, v0, v1, wide, uses, more, next);
                    HouseRow(front, f, right + 1, to, v0, v1, wide, uses, more, next);
                    continue;
                }
                if (lift && !ahead)
                {
                    to = shaft - 2;
                    if (v0 + 1 <= v1)
                    {
                        HouseRoom(front, f, shaft - 1, v0 + 1, shaft, v1, P::Store);
                    }
                }
                HouseRow(front, f, from, to, v0, v1, wide, uses, more, next);
            }
        }
    }

    void Stand(FacilityLayout::Fitting kind, glm::ivec2 cell, glm::ivec2 faces, glm::vec2 off = glm::vec2(0.0f))
    {
        FacilityLayout::Fitted fitted;
        fitted.kind = kind;
        fitted.floor = 0;
        fitted.at = glm::vec2(cell) + glm::vec2(0.5f) + off;
        fitted.yaw = std::atan2(-static_cast<float>(faces.x), -static_cast<float>(faces.y));
        fitted.wall = false;
        plan.fittings.push_back(fitted);
        furnished.insert({0, cell.x, cell.y});
    }

    // A hall's own things: what is sold in aisles, or what is worked on
    FacilityLayout::Service FitHall(const Front& front, FacilityLayout::House house, int door, int room)
    {
        FacilityLayout::Service service;
        using F = FacilityLayout::Fitting;
        using H = FacilityLayout::House;
        const int along = front.Along();
        const FacilityLayout::Room& hall = plan.rooms[static_cast<size_t>(room)];
        const glm::ivec2 size = hall.max - hall.min + glm::ivec2(1);
        const int deep = front.side < 2 ? size.x : size.y;
        const glm::ivec2 in = front.In();
        const glm::ivec2 right = front.Right();
        const auto clear = [&](int u, int v)
        {
            if (u < 0 || u >= along || v < 0 || v >= deep)
            {
                return false;
            }
            const glm::ivec2 c = front.At(u, v);
            return furnished.count({0, c.x, c.y}) == 0 && !ByADoor(0, c, 0);
        };
        // Its counter across from the door, whoever comes in facing it
        const int counter = std::max(3, deep - 2);
        if (house != H::Works)
        {
            const glm::ivec2 c = front.At(door, counter);
            service = {true, glm::vec2(c) + glm::vec2(0.5f), -in, room};
            furnished.insert({0, c.x, c.y});
            for (const int u : {door - 1, door + 1})
            {
                if (clear(u, counter))
                {
                    Stand(house == H::Store ? F::Reception : F::Workbench, front.At(u, counter), -in, glm::vec2(right) * (u < door ? 0.12f : -0.12f));
                }
            }
        }
        // The way in, and to the passage behind
        for (int v = 0; v < deep; ++v)
        {
            for (int u = door - 1; u <= door + 1; ++u)
            {
                const glm::ivec2 c = front.At(std::clamp(u, 0, along - 1), v);
                furnished.insert({0, c.x, c.y});
            }
        }
        for (int u = 0; u < along; ++u)
        {
            const glm::ivec2 c = front.At(u, deep - 1);
            furnished.insert({0, c.x, c.y});
        }
        // Along its side walls, whatever stands in it
        for (const int u : {0, along - 1})
        {
            for (int v = 0; v < deep - 1; ++v)
            {
                if (!clear(u, v))
                {
                    continue;
                }
                const float roll = random.Unit();
                Stand(house == H::Store ? F::Shelving : roll < 0.6f ? F::Racking : roll < 0.8f ? F::Workbench : F::Drum, front.At(u, v), u == 0 ? right : -right, glm::vec2(right) * (u == 0 ? -0.3f : 0.3f));
                plan.fittings.back().wall = true;
            }
        }
        if (house == H::Store)
        {
            // Aisles back from the front, shelves back to back
            const float off = (FacilityLayout::FittingSize(F::Shelving).y * 0.5f + 0.02f) / FacilityLayout::kCell;
            for (const int way : {-1, 1})
            {
                for (int u = door + way * 2; u > 0 && u < along - 1; u += way * 2)
                {
                    for (int v = 1; v < deep - 1; ++v)
                    {
                        if (!clear(u, v))
                        {
                            continue;
                        }
                        Stand(F::Shelving, front.At(u, v), right, glm::vec2(right) * off);
                        Stand(F::Shelving, front.At(u, v), -right, glm::vec2(right) * -off);
                    }
                }
            }
            return service;
        }
        return service;
    }

    // A roller door in a hall's front, clear of its door
    void HallBay(const Front& front, int door)
    {
        const int along = front.Along();
        const int apart = along < 11 ? 3 : 4;
        const int bay = door >= along - 1 - door ? door - apart : door + apart;
        if (bay < 1 || bay > along - 2)
        {
            return;
        }
        FacilityLayout::Exit exit;
        exit.cell = front.At(bay, 0);
        exit.side = front.side;
        exit.room = plan.entranceRoom;
        exit.bay = true;
        plan.exits.push_back(exit);
        for (int v = 0; v < 2; ++v)
        {
            const glm::ivec2 c = front.At(bay, v);
            furnished.insert({0, c.x, c.y});
        }
    }

    static bool Halled(FacilityLayout::House house)
    {
        using H = FacilityLayout::House;
        return house == H::Store || house == H::Yard || house == H::Workshop || house == H::Works;
    }

    // One big building with everything an outpost has in it: a concourse of one shape or another, open up to its glazed roof, galleries round
    // it on every floor over the first, and units along all its sides
    struct Concourse
    {
        int along = 0;
        int deep = 0;
        std::vector<uint8_t> hall;
        std::vector<uint8_t> used;
        bool In(int u, int v) const { return u >= 0 && v >= 0 && u < along && v < deep; }
        bool Hall(int u, int v) const { return In(u, v) && hall[static_cast<size_t>(v * along + u)] != 0; }
        bool Free(int u, int v) const { return In(u, v) && used[static_cast<size_t>(v * along + u)] == 0; }
        void Use(int u, int v) { used[static_cast<size_t>(v * along + u)] = 1; }
        void Mark(int u0, int v0, int u1, int v1)
        {
            for (int v = std::max(v0, 0); v <= std::min(v1, deep - 1); ++v)
            {
                for (int u = std::max(u0, 0); u <= std::min(u1, along - 1); ++u)
                {
                    hall[static_cast<size_t>(v * along + u)] = 1;
                    used[static_cast<size_t>(v * along + u)] = 1;
                }
            }
        }
        // Clear of the concourse's edges all round, its open ends no edge
        bool Middle(int u, int v) const
        {
            for (int b = -1; b <= 1; ++b)
            {
                for (int a = -1; a <= 1; ++a)
                {
                    if (In(u + a, v + b) && !Hall(u + a, v + b))
                    {
                        return false;
                    }
                }
            }
            return Hall(u, v);
        }
    };
    // Cells along the concourse's edge with nothing on them yet
    struct Edge
    {
        glm::ivec2 from{0};
        glm::ivec2 step{1, 0};
        glm::ivec2 out{0, 1};
        int length = 0;
        glm::ivec2 At(int a, int back) const { return from + step * a + out * back; }
    };

    std::vector<Edge> EdgesOf(const Concourse& c)
    {
        std::vector<Edge> edges;
        for (const glm::ivec2 out : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
        {
            const glm::ivec2 step = out.x != 0 ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
            const int lines = out.x != 0 ? c.along : c.deep;
            const int reach = out.x != 0 ? c.deep : c.along;
            for (int line = 0; line < lines; ++line)
            {
                Edge edge{{0, 0}, step, out, 0};
                for (int k = 0; k <= reach; ++k)
                {
                    const glm::ivec2 at = out.x != 0 ? glm::ivec2(line, k) : glm::ivec2(k, line);
                    if (k < reach && c.Free(at.x, at.y) && c.Hall(at.x - out.x, at.y - out.y))
                    {
                        edge.from = edge.length == 0 ? at : edge.from;
                        ++edge.length;
                        continue;
                    }
                    if (edge.length > 0)
                    {
                        edges.push_back(edge);
                    }
                    edge.length = 0;
                }
            }
        }
        // In no set order, the longest first
        for (size_t i = edges.size(); i > 1; --i)
        {
            std::swap(edges[i - 1], edges[static_cast<size_t>(random.Int(0, static_cast<int>(i) - 1))]);
        }
        std::stable_sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.length > b.length; });
        return edges;
    }

    // How far back from the edge a unit may go
    static int Room(const Concourse& c, const Edge& edge, int a0, int a1, int most)
    {
        for (int back = 0; back < most; ++back)
        {
            for (int a = a0; a <= a1; ++a)
            {
                const glm::ivec2 at = edge.At(a, back);
                if (!c.Free(at.x, at.y))
                {
                    return back;
                }
            }
        }
        return most;
    }

    void DrawConcourse(Concourse& c, int door, int wide)
    {
        // How deep the units along its outside are
        const int kUnit = std::min(6, (std::min(c.along, c.deep) - wide) / 2);
        const int A = c.along;
        const int D = c.deep;
        const int m = std::clamp(door - wide / 2, kUnit, A - kUnit - wide);
        const int end = D - 1 - kUnit;
        const bool right = m + wide / 2 < A / 2 ? random.Chance(0.8f) : random.Chance(0.2f);
        const int far = right ? A - 1 - kUnit : kUnit;
        const auto across = [&](int v, int u0, int u1) { c.Mark(std::min(u0, u1), v, std::max(u0, u1), v + wide - 1); };
        const auto back = [&](int u, int v0, int v1) { c.Mark(u, v0, u + wide - 1, v1); };
        // The shapes with two halls need room for them
        const bool small = A < 2 * kUnit + 2 * wide + 5 || D < 2 * kUnit + 2 * wide + 3;
        static constexpr int kSmall[] = {0, 1, 2, 3, 6};
        const int shape = small ? kSmall[random.Int(0, D < 2 * kUnit + 9 ? 3 : 4)] : random.Int(0, 8);
        switch (shape)
        {
        case 0: // straight through, out of the back too
            back(m, 0, random.Chance(0.5f) ? D - 1 : end);
            break;
        case 1: // a T
            back(m, 0, end);
            across(end - wide + 1, random.Chance(0.35f) ? 0 : kUnit, random.Chance(0.35f) ? A - 1 : A - 1 - kUnit);
            break;
        case 2: // a cross
            back(m, 0, random.Chance(0.4f) ? D - 1 : end);
            across(std::clamp(D / 2 - wide / 2 + random.Int(-2, 2), std::min(kUnit, end - wide), std::max(kUnit, end - wide)), random.Chance(0.35f) ? 0 : kUnit, random.Chance(0.35f) ? A - 1 : A - 1 - kUnit);
            break;
        case 3: // a corner turned
            back(m, 0, end);
            across(end - wide + 1, m, right ? (random.Chance(0.4f) ? A - 1 : far) : (random.Chance(0.4f) ? 0 : far));
            break;
        case 4: // turned twice
        {
            const int v = std::clamp(D * 2 / 5 - wide / 2, kUnit, std::max(kUnit, end - wide - 5));
            const int u = right ? A - kUnit - wide : kUnit;
            back(m, 0, v + wide - 1);
            across(v, m, right ? u + wide - 1 : u);
            back(u, v, random.Chance(0.5f) ? D - 1 : end);
            break;
        }
        case 5: // round a block of units
            back(m, 0, kUnit + wide - 1);
            across(kUnit, kUnit, A - 1 - kUnit);
            across(end - wide + 1, kUnit, A - 1 - kUnit);
            back(kUnit, kUnit, end);
            back(A - kUnit - wide, kUnit, end);
            break;
        case 6: // a square with ways out of it
        {
            const int side = std::min(random.Int(9, 11), std::min(A, D) - 2 * kUnit);
            const int u = std::clamp(m + wide / 2 - side / 2, kUnit, A - kUnit - side);
            back(m, 0, random.Chance(0.5f) ? D - 1 : end);
            c.Mark(u, kUnit, u + side - 1, kUnit + side - 1);
            across(kUnit + side / 2 - wide / 2, u, right ? A - 1 : 0);
            break;
        }
        case 7: // along the front, an arm back from either end
            back(m, 0, kUnit + wide - 1);
            across(kUnit, kUnit, A - 1 - kUnit);
            back(kUnit, kUnit, end);
            back(A - kUnit - wide, kUnit, random.Chance(0.5f) ? D - 1 : end);
            break;
        default: // two halls side by side, a way between
        {
            const int u = right ? A - kUnit - wide : kUnit;
            const int v = random.Int(kUnit, std::max(kUnit, end - wide - 3));
            back(m, 0, end);
            back(u, 0, end);
            across(v, std::min(m, u), std::max(m, u) + wide - 1);
            break;
        }
        }
    }

    // `kind` traded at in the unit `a0` to `a1` along an edge, `back` deep
    void MallStall(const Front& front, Concourse& c, const Edge& edge, int a0, int a1, int back, FacilityLayout::House house)
    {
        using P = FacilityLayout::Purpose;
        using H = FacilityLayout::House;
        const glm::ivec2 p = edge.At(a0, 0);
        const glm::ivec2 q = edge.At(a1, back - 1);
        const int index = HouseRoom(front, 0, p.x, p.y, q.x, q.y, house == H::Store ? P::Shop : house == H::Yard ? P::Assembly : P::Workshop);
        FacilityLayout::Room& room = plan.rooms[static_cast<size_t>(index)];
        room.tall = true;
        const glm::ivec2 low = room.min;
        const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
        for (int z = room.min.y; z <= room.max.y; ++z)
        {
            for (int x = room.min.x; x <= room.max.x; ++x)
            {
                CellAt(1, x, z) = FacilityLayout::Cell::Void;
                OwnerAt(1, x, z) = index;
                plan.heights[static_cast<size_t>(z * plan.width + x)] = 2;
            }
        }
        for (int b = 0; b < back; ++b)
        {
            for (int a = a0; a <= a1; ++a)
            {
                c.Use(edge.At(a, b).x, edge.At(a, b).y);
            }
        }
        // Its own front, the concourse's side of it
        const glm::ivec2 out = front.At(edge.out.x, edge.out.y) - front.At(0, 0);
        Front own{out.x > 0 ? 0 : out.x < 0 ? 1 : out.y > 0 ? 2 : 3, size.x, size.y, low};
        const int door = own.Along() / 2;
        const glm::ivec2 in = own.At(door, 0);
        AddDoor(0, in, in - out, index, false);
        m_stalls.push_back({index, own, door, house});
        if (house == H::Store)
        {
            return;
        }
        // A roller door, in whichever of its other walls has nothing at all past it
        for (const int side : {own.side ^ 1, own.side < 2 ? 2 : 0, own.side < 2 ? 3 : 1})
        {
            const Front wall{side, size.x, size.y, low};
            const glm::ivec2 inward = wall.In();
            const int middle = side == (own.side ^ 1) ? wall.Along() / 2 : wall.Along() - 1 - wall.Along() / 3;
            bool clear = true;
            std::vector<glm::ivec2> way;
            for (int u = middle - 1; clear && u <= middle + 1; ++u)
            {
                for (glm::ivec2 at = wall.At(u, 0) - inward; clear && InBounds(at.x, at.y); at -= inward)
                {
                    const glm::ivec2 mine = front.side < 2 ? glm::ivec2(at.y, front.side == 0 ? at.x : plan.width - 1 - at.x)
                                                           : glm::ivec2(at.x, front.side == 2 ? at.y : plan.depth - 1 - at.y);
                    clear = c.Free(mine.x, mine.y);
                    way.push_back(mine);
                }
            }
            if (!clear)
            {
                continue;
            }
            for (const glm::ivec2 at : way)
            {
                c.Use(at.x, at.y);
            }
            FacilityLayout::Exit exit;
            exit.cell = wall.At(middle, 0);
            exit.side = side;
            exit.room = index;
            exit.bay = true;
            m_bays.push_back(exit);
            for (int v = 0; v < 2; ++v)
            {
                const glm::ivec2 at = wall.At(middle, v);
                furnished.insert({0, at.x, at.y});
            }
            break;
        }
    }

    // A flight from floor `f` up along an edge of the concourse at `a`, a room behind it
    bool MallStair(const Front& front, Concourse& c, const Edge& edge, int a, int f)
    {
        using P = FacilityLayout::Purpose;
        const int back = Room(c, edge, a, a + 4, 4);
        if (back < 3)
        {
            return false;
        }
        const glm::ivec2 foot = front.At(edge.At(a + 1, 0).x, edge.At(a + 1, 0).y);
        const glm::ivec2 head = front.At(edge.At(a + 3, 0).x, edge.At(a + 3, 0).y);
        FacilityLayout::Stairwell well;
        well.floor = f;
        well.alongX = foot.y == head.y;
        well.rising = well.alongX ? head.x > foot.x : head.y > foot.y;
        well.min = glm::min(foot, head);
        well.max = glm::max(foot, head);
        const int index = static_cast<int>(plan.stairwells.size());
        for (int g = 0; g < plan.floors; ++g)
        {
            const bool here = g == f || g == f + 1;
            for (int k = 0; here && k < 5; ++k)
            {
                const glm::ivec2 at = front.At(edge.At(a + k, 0).x, edge.At(a + k, 0).y);
                const bool end = k == 0 || k == 4;
                CellAt(g, at.x, at.y) = end ? FacilityLayout::Cell::Corridor : FacilityLayout::Cell::Stair;
                OwnerAt(g, at.x, at.y) = end ? -1 : kWellBase + index;
            }
            for (const auto& [first, last] : {std::pair{0, 1}, std::pair{2, 4}})
            {
                const glm::ivec2 p = edge.At(a + first, here ? 1 : 0);
                const glm::ivec2 q = edge.At(a + last, back - 1);
                HouseRoom(front, g, p.x, p.y, q.x, q.y, first == 0 && g == f ? P::Washroom : g == 0 ? P::Store : P::Office);
            }
        }
        for (int b = 0; b < back; ++b)
        {
            for (int k = 0; k < 5; ++k)
            {
                const glm::ivec2 at = edge.At(a + k, b);
                c.Use(at.x, at.y);
                const glm::ivec2 cell = front.At(at.x, at.y);
                plan.heights[static_cast<size_t>(cell.y * plan.width + cell.x)] = plan.floors;
            }
        }
        plan.stairwells.push_back(well);
        return true;
    }

    void LayMall(const FacilityLayout::Options& options)
    {
        using P = FacilityLayout::Purpose;
        using H = FacilityLayout::House;
        const Front front{options.exitSide, plan.width, plan.depth};
        Concourse c;
        c.along = front.Along();
        c.deep = front.Deep();
        c.hall.assign(static_cast<size_t>(c.along * c.deep), 0);
        c.used = c.hall;
        plan.heights.assign(static_cast<size_t>(plan.width * plan.depth), 0);
        plan.concourse.assign(plan.heights.size(), 0);
        const int wide = c.along >= 34 ? random.Int(5, 6) : 5;
        const int most = (options.trades & 1) + (options.trades >> 1 & 1) + (options.trades >> 2 & 1);
        const int door = options.exitAlong >= 0 ? options.exitAlong : c.along / 2;
        DrawConcourse(c, door, wide);
        const int phase = random.Int(0, 7);
        for (int v = 0; v < c.deep; ++v)
        {
            for (int u = 0; u < c.along; ++u)
            {
                if (!c.Hall(u, v))
                {
                    continue;
                }
                const glm::ivec2 at = front.At(u, v);
                plan.heights[static_cast<size_t>(at.y * plan.width + at.x)] = plan.floors;
                plan.concourse[static_cast<size_t>(at.y * plan.width + at.x)] = 1;
                CellAt(0, at.x, at.y) = FacilityLayout::Cell::Corridor;
                // Bridges across, now and then, where it is only a hall
                const auto run = [&](int du, int dv)
                {
                    int n = 1;
                    for (const int way : {-1, 1})
                    {
                        for (int k = 1; k < 12 && c.Middle(u + du * k * way, v + dv * k * way); ++k)
                        {
                            ++n;
                        }
                    }
                    return n;
                };
                const bool middle = c.Middle(u, v);
                const bool back = middle && run(1, 0) <= wide - 2 && run(0, 1) > wide;
                const bool across = middle && run(0, 1) <= wide - 2 && run(1, 0) > wide;
                for (int f = 1; f < plan.floors; ++f)
                {
                    const int key = (back ? v : u) + phase + (f - 1) * 4;
                    const int from = back ? v : u;
                    const bool bridge = (back || across) && key % 8 == 0 && from > 2 && from < (back ? c.deep : c.along) - 3;
                    CellAt(f, at.x, at.y) = middle && !bridge ? FacilityLayout::Cell::Void : FacilityLayout::Cell::Corridor;
                }
            }
        }
        // Where things are bought first: they need the most room
        std::vector<H> stalls;
        for (const auto& [bit, house] : {std::pair{4, H::Yard}, std::pair{2, H::Store}, std::pair{1, H::Workshop}})
        {
            if ((options.trades & bit) != 0)
            {
                stalls.push_back(house);
            }
        }
        for (const H house : stalls)
        {
            bool placed = false;
            const std::vector<Edge> edges = EdgesOf(c);
            for (int least = 7; !placed && least >= 4; --least)
            {
                for (const Edge& edge : edges)
                {
                    const int across = std::min(edge.length, most == 1 ? random.Int(9, 12) : random.Int(8, house == H::Yard ? 10 : 9));
                    if (across < 7)
                    {
                        continue;
                    }
                    const int a0 = random.Chance(0.5f) ? 0 : edge.length - across;
                    const int back = Room(c, edge, a0, a0 + across - 1, house == H::Yard ? 8 : 7);
                    if (back < least)
                    {
                        continue;
                    }
                    MallStall(front, c, edge, a0, a0 + across - 1, back, house);
                    placed = true;
                    break;
                }
            }
            if (!placed)
            {
                return;
            }
        }
        // Stairs, two ways up to every floor where there is room for them
        for (int f = 0; f + 1 < plan.floors; ++f)
        {
            int made = 0;
            for (const Edge& edge : EdgesOf(c))
            {
                if (edge.length >= 5 && made < 2)
                {
                    made += MallStair(front, c, edge, random.Chance(0.5f) ? 0 : edge.length - 5, f) ? 1 : 0;
                }
            }
        }
        if (plan.floors >= 3)
        {
            for (const Edge& edge : EdgesOf(c))
            {
                if (edge.length >= 2 && MallLift(front, c, edge, random.Chance(0.5f) ? 0 : edge.length - 2))
                {
                    break;
                }
            }
        }
        // Everything else, side by side along what is left
        std::vector<P> ground{P::Lobby, P::Mess, P::Kitchen, P::Medbay, P::Store, P::Office, P::Plant, P::Washroom, P::Workshop};
        std::vector<P> upper{P::Control, P::Office, P::Quarters, P::Servers, P::Washroom, P::Quarters, P::Mess, P::Office, P::Lab};
        // What there is more of, once each of those has its place
        std::array<P, 2> moreGround{P::Store, P::Office};
        std::array<P, 2> moreUpper{P::Quarters, P::Office};
        switch (options.theme)
        {
        case H::Store:
            ground = {P::Lobby, P::Store, P::Office, P::Store, P::Washroom, P::Plant};
            upper = {P::Office, P::Mess, P::Store, P::Washroom};
            moreUpper = {P::Store, P::Office};
            break;
        case H::Workshop:
        case H::Works:
            ground = {P::Lobby, P::Workshop, P::Store, P::Plant, P::Washroom, P::Workshop};
            upper = {P::Lab, P::Office, P::Mess, P::Washroom, P::Control};
            moreGround = {P::Workshop, P::Store};
            moreUpper = {P::Office, P::Store};
            break;
        case H::Yard:
            ground = {P::Lobby, P::Workshop, P::Store, P::Office, P::Plant, P::Washroom};
            upper = {P::Control, P::Office, P::Mess, P::Lab, P::Washroom};
            moreGround = {P::Workshop, P::Store};
            moreUpper = {P::Office, P::Store};
            break;
        case H::Operations:
            ground = {P::Lobby, P::Medbay, P::Office, P::Mess, P::Kitchen, P::Washroom, P::Store};
            upper = {P::Control, P::Servers, P::Office, P::Lab, P::Washroom, P::Office};
            moreGround = {P::Office, P::Office};
            moreUpper = {P::Office, P::Servers};
            break;
        case H::Quarters:
            ground = {P::Lobby, P::Mess, P::Kitchen, P::Medbay, P::Washroom, P::Store};
            upper = {P::Quarters, P::Quarters, P::Washroom, P::Quarters, P::Mess};
            moreUpper = {P::Quarters, P::Quarters};
            break;
        case H::Offices:
            ground = {P::Lobby, P::Office, P::Mess, P::Lab, P::Washroom, P::Store};
            upper = {P::Office, P::Lab, P::Office, P::Washroom, P::Servers};
            moreUpper = {P::Office, P::Lab};
            break;
        default: break;
        }
        size_t nextGround = 0;
        size_t nextUpper = 0;
        std::vector<Edge> edges = EdgesOf(c);
        // The reception by the way in
        std::stable_sort(edges.begin(), edges.end(), [&](const Edge& a, const Edge& b)
                         {
                             const auto near = [&](const Edge& e) { return std::min(std::abs(e.At(0, 0).x - door) + e.At(0, 0).y, std::abs(e.At(e.length - 1, 0).x - door) + e.At(e.length - 1, 0).y); };
                             return near(a) < near(b);
                         });
        for (const Edge& edge : edges)
        {
            const int deepest = random.Int(4, 5);
            int a = 0;
            while (a < edge.length)
            {
                int across = std::min(random.Int(4, 6), edge.length - a);
                across = edge.length - a - across < 3 ? edge.length - a : across;
                if (across > 7)
                {
                    across = (edge.length - a) / 2;
                }
                const int back = Room(c, edge, a, a + across - 1, std::max(2, deepest + random.Int(-1, 0)));
                if (across < 2 || back < 2)
                {
                    a += std::max(across, 1);
                    continue;
                }
                const int high = random.Chance(0.7f) ? plan.floors : random.Int(1, plan.floors);
                for (int f = 0; f < high; ++f)
                {
                    // Two side by side, but for where everybody gathers
                    for (int from = 0; from < across;)
                    {
                        const P purpose = f == 0 ? (nextGround < ground.size() ? ground[nextGround] : moreGround[random.Chance(0.5f) ? 0 : 1])
                                                 : (nextUpper < upper.size() ? upper[nextUpper] : moreUpper[random.Chance(0.5f) ? 0 : 1]);
                        ++(f == 0 ? nextGround : nextUpper);
                        const int left = across - from;
                        const bool whole = purpose == P::Lobby || purpose == P::Mess || left < 4;
                        const int cells = whole ? left : purpose == P::Washroom ? 2 : (left + 1) / 2;
                        const glm::ivec2 p = edge.At(a + from, 0);
                        const glm::ivec2 q = edge.At(a + from + cells - 1, back - 1);
                        const int index = HouseRoom(front, f, p.x, p.y, q.x, q.y, purpose);
                        if (purpose == P::Lobby && plan.entranceRoom < 0)
                        {
                            plan.entranceRoom = index;
                        }
                        from += cells;
                    }
                }
                for (int b = 0; b < back; ++b)
                {
                    for (int k = 0; k < across; ++k)
                    {
                        const glm::ivec2 at = edge.At(a + k, b);
                        c.Use(at.x, at.y);
                        const glm::ivec2 cell = front.At(at.x, at.y);
                        plan.heights[static_cast<size_t>(cell.y * plan.width + cell.x)] = high;
                    }
                }
                a += across;
            }
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    if (f >= plan.heights[static_cast<size_t>(z * plan.width + x)])
                    {
                        CellAt(f, x, z) = FacilityLayout::Cell::Outside;
                    }
                }
            }
        }
        // The ways out: a pair of doors at the front, and one at every other end left open
        for (int side = 0; side < 4; ++side)
        {
            const Front wall{side, plan.width, plan.depth};
            std::vector<int> open;
            for (int u = 0; u < wall.Along(); ++u)
            {
                const glm::ivec2 at = wall.At(u, 0);
                const bool here = plan.concourse[static_cast<size_t>(at.y * plan.width + at.x)] != 0;
                if (here)
                {
                    open.push_back(u);
                }
                if (open.empty() || (here && u + 1 < wall.Along()))
                {
                    continue;
                }
                const int middle = open[open.size() / 2];
                const bool main = side == front.side && std::find(open.begin(), open.end(), door) != open.end();
                const std::vector<int> places = main ? std::vector<int>{middle - 1, middle + 1} : std::vector<int>{middle};
                for (const int place : places)
                {
                    const FacilityLayout::Exit exit{wall.At(place, 0), side, -1};
                    main ? static_cast<void>(plan.exits.insert(plan.exits.begin(), exit)) : plan.exits.push_back(exit);
                }
                open.clear();
            }
        }
        plan.exits.insert(plan.exits.end(), m_bays.begin(), m_bays.end());
    }

    void FitMall()
    {
        using H = FacilityLayout::House;
        for (const Stalled& stall : m_stalls)
        {
            FacilityLayout::Service service = FitHall(stall.front, stall.house, stall.door, stall.room);
            service.room = stall.room;
            plan.stalls[stall.house == H::Workshop ? 0u : stall.house == H::Store ? 1u : 2u] = service;
        }
        // Somewhere to sit down the middle of it, and things growing
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                if (!plan.OpenAbove(0, x, z) || ByADoor(0, {x, z}, 1) || furnished.count({0, x, z}) != 0 || (x * 5 + z * 3) % 7 != 0)
                {
                    continue;
                }
                const bool alongX = plan.OpenAbove(0, x + 1, z) && plan.OpenAbove(0, x - 1, z);
                const float roll = random.Unit();
                furnished.insert({0, x, z});
                const FacilityLayout::Fitting kind = roll < 0.6f ? FacilityLayout::Fitting::Seat : roll < 0.85f ? FacilityLayout::Fitting::PlantPot : FacilityLayout::Fitting::Table;
                const float yaw = alongX ? 0.0f : glm::half_pi<float>();
                const float off = kind == FacilityLayout::Fitting::Seat ? (FacilityLayout::FittingSize(kind).y * 0.5f + 0.02f) / FacilityLayout::kCell : 0.0f;
                for (int k = 0; k < (kind == FacilityLayout::Fitting::Seat ? 2 : 1); ++k)
                {
                    FacilityLayout::Fitted fitted;
                    fitted.kind = kind;
                    fitted.floor = 0;
                    fitted.yaw = yaw + static_cast<float>(k) * glm::pi<float>();
                    fitted.at = glm::vec2(x, z) + glm::vec2(0.5f) - glm::vec2(std::sin(fitted.yaw), std::cos(fitted.yaw)) * off;
                    fitted.wall = false;
                    plan.fittings.push_back(fitted);
                }
            }
        }
    }

    struct Stalled
    {
        int room = -1;
        Front front;
        int door = 0;
        FacilityLayout::House house = FacilityLayout::House::Store;
    };
    std::vector<Stalled> m_stalls;
    std::vector<FacilityLayout::Exit> m_bays;

    void LayHouse(const FacilityLayout::Options& options)
    {
        const Front front{options.exitSide, plan.width, plan.depth};
        const int door = options.exitAlong;
        const bool mall = options.house == FacilityLayout::House::Mall;
        if (!mall)
        {
            plan.heights.assign(static_cast<size_t>(plan.width * plan.depth), plan.floors);
        }
        mall ? LayMall(options) : Halled(options.house) ? LayHall(front, options.house, door, options.cut) : LaySpine(front, options.house, door, options.cut);
        for (int f = 0; f < plan.floors; ++f)
        {
            for (const Node& node : Nodes(f))
            {
                if (node.well >= 0)
                {
                    AddDoor(f, node.inside, node.outside, -1, false);
                }
            }
        }
        DoorRooms();
        if (!mall)
        {
            AddExits(1, options.exitSide, door);
        }
    }

    void FinishHouse(const FacilityLayout::Options& options)
    {
        housed = true;
        const Front front{options.exitSide, plan.width, plan.depth};
        Light(true);
        HangDoors();
        if (options.house == FacilityLayout::House::Mall)
        {
            FitMall();
        }
        if (Halled(options.house))
        {
            if (options.house != FacilityLayout::House::Store)
            {
                HallBay(front, options.exitAlong);
            }
            plan.service = FitHall(front, options.house, options.exitAlong, plan.entranceRoom);
        }
        GlazeRooms();
        FitOut();
    }

    // How far from a corridor anywhere on a floor may be, in cells
    int Reach(int f) const { return f < plan.ground ? 6 : 4; }

    // Part of the building on this floor, with nothing made of it yet
    bool Unmade(int f, glm::ivec2 c) const { return InBounds(c.x, c.y) && plan.cells[plan.Index(f, c.x, c.y)] == FacilityLayout::Cell::Solid; }

    // How many steps each cell of a floor is from its nearest corridor
    std::vector<int> FromCorridors(int f) const
    {
        std::vector<int> steps(static_cast<size_t>(plan.width * plan.depth), 1 << 20);
        std::queue<glm::ivec2> todo;
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                if (plan.At(f, x, z) == FacilityLayout::Cell::Corridor)
                {
                    steps[static_cast<size_t>(z * plan.width + x)] = 0;
                    todo.push({x, z});
                }
            }
        }
        while (!todo.empty())
        {
            const glm::ivec2 c = todo.front();
            todo.pop();
            for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
            {
                const glm::ivec2 n = c + step;
                if (Unmade(f, n) && steps[static_cast<size_t>(n.y * plan.width + n.x)] > steps[static_cast<size_t>(c.y * plan.width + c.x)] + 1)
                {
                    steps[static_cast<size_t>(n.y * plan.width + n.x)] = steps[static_cast<size_t>(c.y * plan.width + c.x)] + 1;
                    todo.push(n);
                }
            }
        }
        return steps;
    }

    // The corridors of every floor, before any room
    void LayCorridors()
    {
        for (int f = 0; f < plan.floors; ++f)
        {
            if (f > 0 && random.Chance(0.65f))
            {
                for (int z = 0; z < plan.depth; ++z)
                {
                    for (int x = 0; x < plan.width; ++x)
                    {
                        if (plan.At(f - 1, x, z) == FacilityLayout::Cell::Corridor && Unmade(f, {x, z}))
                        {
                            CellAt(f, x, z) = FacilityLayout::Cell::Corridor;
                        }
                    }
                }
            }
            const int reach = Reach(f);
            for (int line = 0; line < 40; ++line)
            {
                const std::vector<int> steps = FromCorridors(f);
                // The cell furthest from any corridor, past its reach
                glm::ivec2 far{-1};
                int furthest = reach;
                for (int z = 0; z < plan.depth; ++z)
                {
                    for (int x = 0; x < plan.width; ++x)
                    {
                        const int d = steps[static_cast<size_t>(z * plan.width + x)];
                        if (Unmade(f, {x, z}) && (d > furthest || (d == furthest && far.x >= 0 && random.Chance(0.2f))))
                        {
                            furthest = d;
                            far = {x, z};
                        }
                    }
                }
                if (far.x < 0)
                {
                    break;
                }
                // Along the wing it is in
                const auto run = [&](glm::ivec2 step)
                {
                    int n = 1;
                    for (glm::ivec2 c = far + step; InBounds(c.x, c.y) && plan.At(f, c.x, c.y) != FacilityLayout::Cell::Outside; c += step)
                    {
                        ++n;
                    }
                    for (glm::ivec2 c = far - step; InBounds(c.x, c.y) && plan.At(f, c.x, c.y) != FacilityLayout::Cell::Outside; c -= step)
                    {
                        ++n;
                    }
                    return n;
                };
                const int runX = run({1, 0});
                const int runZ = run({0, 1});
                const glm::ivec2 along = std::abs(runX - runZ) <= 1 ? (random.Chance(0.5f) ? glm::ivec2(1, 0) : glm::ivec2(0, 1))
                                         : runX > runZ               ? glm::ivec2(1, 0)
                                                                     : glm::ivec2(0, 1);
                const glm::ivec2 across{along.y, along.x};
                // Across the wing there, the stretch not made yet
                int lo = 0;
                int hi = 0;
                while (Unmade(f, far + across * (lo - 1)))
                {
                    --lo;
                }
                while (Unmade(f, far + across * (hi + 1)))
                {
                    ++hi;
                }
                const auto room = [&](glm::ivec2 beyond) { return plan.At(f, beyond.x, beyond.y) == FacilityLayout::Cell::Corridor ? reach * 2 - 1 : reach; };
                const int capLo = room(far + across * (lo - 1));
                const int capHi = room(far + across * (hi + 1));
                const int n = hi - lo + 1;
                int p = 0;
                if (n - 1 <= capLo + capHi)
                {
                    // One corridor does for the whole stretch
                    p = lo + static_cast<int>(std::lround(static_cast<float>(n - 1) * static_cast<float>(capLo) / static_cast<float>(capLo + capHi)));
                    p = std::clamp(p + random.Int(-1, 1), std::max(lo, hi - capHi), std::min(hi, lo + capLo));
                }
                else
                {
                    // More than one
                    p = lo + (capLo == reach ? random.Int(3, reach) : random.Int(5, reach * 2 - 1));
                }
                const glm::ivec2 start = far + across * p;
                for (const int sign : {1, -1})
                {
                    for (glm::ivec2 c = sign > 0 ? start : start - along;
                         Unmade(f, c); c += along * sign)
                    {
                        CellAt(f, c.x, c.y) = FacilityLayout::Cell::Corridor;
                    }
                }
            }
            // The stairwells' ways in and out onto the corridors
            for (const Node& node : Nodes(f))
            {
                if (node.well < 0)
                {
                    continue;
                }
                if (Unmade(f, node.outside))
                {
                    glm::ivec2 nearest{-1};
                    int best = 1 << 30;
                    for (int z = 0; z < plan.depth; ++z)
                    {
                        for (int x = 0; x < plan.width; ++x)
                        {
                            const int d = std::abs(x - node.outside.x) + std::abs(z - node.outside.y);
                            if (plan.At(f, x, z) == FacilityLayout::Cell::Corridor && d < best)
                            {
                                best = d;
                                nearest = {x, z};
                            }
                        }
                    }
                    if (nearest.x < 0 || !Carve(f, node.outside, nearest))
                    {
                        CellAt(f, node.outside.x, node.outside.y) = FacilityLayout::Cell::Corridor;
                    }
                }
                // An archway, nothing to open
                AddDoor(f, node.inside, node.outside, -1, false);
            }
            JoinCorridors(f);
        }
    }

    // Every corridor on a floor joined to the rest
    void JoinCorridors(int f)
    {
        for (int guard = 0; guard < 24; ++guard)
        {
            std::vector<int> piece(static_cast<size_t>(plan.width * plan.depth), -1);
            int pieces = 0;
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    if (plan.At(f, x, z) != FacilityLayout::Cell::Corridor || piece[static_cast<size_t>(z * plan.width + x)] >= 0)
                    {
                        continue;
                    }
                    std::vector<glm::ivec2> todo{{x, z}};
                    piece[static_cast<size_t>(z * plan.width + x)] = pieces;
                    while (!todo.empty())
                    {
                        const glm::ivec2 c = todo.back();
                        todo.pop_back();
                        for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                        {
                            const glm::ivec2 n = c + step;
                            if (InBounds(n.x, n.y) && plan.At(f, n.x, n.y) == FacilityLayout::Cell::Corridor && piece[static_cast<size_t>(n.y * plan.width + n.x)] < 0)
                            {
                                piece[static_cast<size_t>(n.y * plan.width + n.x)] = pieces;
                                todo.push_back(n);
                            }
                        }
                    }
                    ++pieces;
                }
            }
            if (pieces <= 1)
            {
                return;
            }
            // The nearest two cells, one in the first piece and one in any other
            glm::ivec2 from{-1};
            glm::ivec2 to{-1};
            int best = 1 << 30;
            for (int i = 0; i < plan.width * plan.depth; ++i)
            {
                if (piece[static_cast<size_t>(i)] != 0)
                {
                    continue;
                }
                for (int k = 0; k < plan.width * plan.depth; ++k)
                {
                    if (piece[static_cast<size_t>(k)] <= 0)
                    {
                        continue;
                    }
                    const int d = std::abs(i % plan.width - k % plan.width) + std::abs(i / plan.width - k / plan.width);
                    if (d < best)
                    {
                        best = d;
                        from = {i % plan.width, i / plan.width};
                        to = {k % plan.width, k / plan.width};
                    }
                }
            }
            if (!Carve(f, from, to))
            {
                return;
            }
        }
    }

    // The rooms, filling what the corridors leave
    void FillRooms()
    {
        for (int f = 0; f < plan.floors; ++f)
        {
            // Now and then a whole block between corridors one hall
            const bool below = f < plan.ground;
            const int wanted = below ? 2 : random.Chance(0.3f) ? 2 : random.Chance(0.75f) ? 1 : 0;
            int halls = 0;
            if (wanted > 0)
            {
                std::vector<bool> seen(static_cast<size_t>(plan.width * plan.depth), false);
                for (int z = 0; z < plan.depth; ++z)
                {
                    for (int x = 0; x < plan.width; ++x)
                    {
                        if (!Unmade(f, {x, z}) || seen[static_cast<size_t>(z * plan.width + x)])
                        {
                            continue;
                        }
                        std::vector<glm::ivec2> block;
                        std::vector<glm::ivec2> todo{{x, z}};
                        seen[static_cast<size_t>(z * plan.width + x)] = true;
                        glm::ivec2 min{x, z};
                        glm::ivec2 max{x, z};
                        while (!todo.empty())
                        {
                            const glm::ivec2 c = todo.back();
                            todo.pop_back();
                            block.push_back(c);
                            min = glm::min(min, c);
                            max = glm::max(max, c);
                            for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                            {
                                const glm::ivec2 n = c + step;
                                if (Unmade(f, n) && !seen[static_cast<size_t>(n.y * plan.width + n.x)])
                                {
                                    seen[static_cast<size_t>(n.y * plan.width + n.x)] = true;
                                    todo.push_back(n);
                                }
                            }
                        }
                        const glm::ivec2 size = max - min + glm::ivec2(1);
                        if (static_cast<int>(block.size()) == size.x * size.y && std::min(size.x, size.y) >= 4 && std::max(size.x, size.y) <= (below ? 12 : 10) &&
                            size.x * size.y >= 20 && TouchesCorridor(f, min, max))
                        {
                            MakeRoom(f, min, max);
                            if (++halls >= wanted)
                            {
                                z = plan.depth;
                            }
                            break;
                        }
                    }
                }
            }
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    const glm::ivec2 seed{x, z};
                    if (!Unmade(f, seed))
                    {
                        continue;
                    }
                    // Away from the corridor it is beside
                    glm::ivec2 away{0};
                    for (const glm::ivec2 step : {glm::ivec2(0, 1), glm::ivec2(0, -1), glm::ivec2(1, 0), glm::ivec2(-1, 0)})
                    {
                        const glm::ivec2 back = seed - step;
                        if (InBounds(back.x, back.y) && plan.At(f, back.x, back.y) == FacilityLayout::Cell::Corridor)
                        {
                            away = step;
                            break;
                        }
                    }
                    if (away == glm::ivec2(0))
                    {
                        continue;
                    }
                    const glm::ivec2 along{std::abs(away.y), std::abs(away.x)};
                    int deep = 0;
                    while (deep < 9 && Unmade(f, seed + away * deep))
                    {
                        ++deep;
                    }
                    const glm::ivec2 beyond = seed + away * deep;
                    const FacilityLayout::Cell end = InBounds(beyond.x, beyond.y) ? plan.At(f, beyond.x, beyond.y) : FacilityLayout::Cell::Outside;
                    if (end == FacilityLayout::Cell::Corridor)
                    {
                        // Another corridor
                        deep = deep <= 4 ? deep : deep / 2;
                    }
                    else if (end == FacilityLayout::Cell::Room && deep >= 3)
                    {
                        deep -= 1;
                    }
                    deep = std::min(deep, Reach(f) + 1);
                    const float roll = random.Unit();
                    const int length = roll < 0.35f ? random.Int(6, 9) : roll < 0.8f ? random.Int(4, 6) : 3;
                    const auto column = [&](int i)
                    {
                        for (int j = 0; j < deep; ++j)
                        {
                            if (!Unmade(f, seed + along * i + away * j))
                            {
                                return false;
                            }
                        }
                        return true;
                    };
                    int made = 0;
                    while (made < length && column(made))
                    {
                        ++made;
                    }
                    // Not leaving a cell's sliver at the end of a run
                    if (column(made) && !column(made + 1) && made < 9)
                    {
                        ++made;
                    }
                    if (made * deep < 2)
                    {
                        continue;
                    }
                    const glm::ivec2 corner = seed + away * (deep - 1) + along * (made - 1);
                    MakeRoom(f, glm::min(seed, corner), glm::max(seed, corner));
                }
            }
        }
    }

    bool TouchesCorridor(int f, glm::ivec2 min, glm::ivec2 max) const
    {
        for (int z = min.y - 1; z <= max.y + 1; ++z)
        {
            for (int x = min.x - 1; x <= max.x + 1; ++x)
            {
                const bool edge = (x < min.x || x > max.x) != (z < min.y || z > max.y);
                if (edge && plan.At(f, x, z) == FacilityLayout::Cell::Corridor)
                {
                    return true;
                }
            }
        }
        return false;
    }

    void MakeRoom(int f, glm::ivec2 min, glm::ivec2 max, bool rise = true)
    {
        FacilityLayout::Room room;
        room.floor = f;
        room.min = min;
        room.max = max;
        const glm::ivec2 size = max - min + glm::ivec2(1);
        const int area = size.x * size.y;
        const bool below = f < plan.ground;
        room.kind = area >= 25   ? FacilityLayout::RoomKind::Hall
                    : area >= 12 ? (random.Chance(below ? 0.75f : 0.35f) ? FacilityLayout::RoomKind::Plant : FacilityLayout::RoomKind::Lab)
                                 : (random.Chance(below ? 0.8f : 0.5f) ? FacilityLayout::RoomKind::Store : FacilityLayout::RoomKind::Office);
        room.dark = random.Chance(room.kind == FacilityLayout::RoomKind::Plant ? 0.5f : 0.18f);
        const int index = static_cast<int>(plan.rooms.size());
        for (int z = min.y; z <= max.y; ++z)
        {
            for (int x = min.x; x <= max.x; ++x)
            {
                CellAt(f, x, z) = FacilityLayout::Cell::Room;
                OwnerAt(f, x, z) = index;
            }
        }
        // A hall, now and then, two storeys high
        const float rises = room.kind == FacilityLayout::RoomKind::Hall ? 0.6f : room.kind == FacilityLayout::RoomKind::Plant ? 0.3f
                            : room.kind == FacilityLayout::RoomKind::Lab                                                    ? 0.12f
                                                                                                                            : 0.0f;
        bool open = rise && rises > 0.0f && f + 1 < plan.floors && random.Chance(rises);
        for (int z = min.y; open && z <= max.y; ++z)
        {
            for (int x = min.x; open && x <= max.x; ++x)
            {
                open = Unmade(f + 1, {x, z}) && !AgainstOutside(f + 1, {x, z});
            }
        }
        if (open)
        {
            room.tall = true;
            for (int z = min.y; z <= max.y; ++z)
            {
                for (int x = min.x; x <= max.x; ++x)
                {
                    CellAt(f + 1, x, z) = FacilityLayout::Cell::Void;
                    OwnerAt(f + 1, x, z) = index;
                }
            }
        }
        plan.rooms.push_back(room);
    }

    // A door into every room from the corridor it is off
    void DoorRooms()
    {
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            // The best doorway on each side of it there is a corridor beyond
            struct Way
            {
                glm::ivec2 in{0};
                glm::ivec2 out{0};
                float score = 1.0e9f;
            };
            Way ways[4];
            for (int z = room.min.y; z <= room.max.y; ++z)
            {
                for (int x = room.min.x; x <= room.max.x; ++x)
                {
                    const glm::ivec2 steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    for (int s = 0; s < 4; ++s)
                    {
                        const glm::ivec2 out = glm::ivec2(x, z) + steps[s];
                        if (!InBounds(out.x, out.y) || plan.At(room.floor, out.x, out.y) != FacilityLayout::Cell::Corridor)
                        {
                            continue;
                        }
                        const bool corner = (steps[s].x != 0 && (z == room.min.y || z == room.max.y) && size.y > 1) ||
                                            (steps[s].y != 0 && (x == room.min.x || x == room.max.x) && size.x > 1);
                        const float score = (corner ? 3.0f : 0.0f) + (NearDoorway(room.floor, {x, z}, out) ? 6.0f : 0.0f) + random.Unit() * 1.5f;
                        if (score < ways[s].score)
                        {
                            ways[s] = {{x, z}, out, score};
                        }
                    }
                }
            }
            int first = -1;
            for (int s = 0; s < 4; ++s)
            {
                if (ways[s].score < 1.0e9f && (first < 0 || ways[s].score < ways[first].score))
                {
                    first = s;
                }
            }
            if (first < 0 || std::any_of(m_stalls.begin(), m_stalls.end(), [&](const Stalled& stall) { return stall.room == static_cast<int>(r); }))
            {
                continue;
            }
            AddDoor(room.floor, ways[first].in, ways[first].out, static_cast<int>(r), random.Chance(0.75f));
            const bool hall = room.kind == FacilityLayout::RoomKind::Hall;
            for (int s = 0; s < 4; ++s)
            {
                if (s != first && ways[s].score < 6.0f && random.Chance(hall ? 1.0f : 0.4f))
                {
                    AddDoor(room.floor, ways[s].in, ways[s].out, static_cast<int>(r), random.Chance(0.75f));
                    if (!hall)
                    {
                        break;
                    }
                }
            }
        }
    }

    // A lift beside the concourse at `a`, a room behind it on every floor
    bool MallLift(const Front& front, Concourse& c, const Edge& edge, int a)
    {
        const int back = std::min(Room(c, edge, a, a + 1, 3), 3);
        if (back < 3)
        {
            return false;
        }
        const auto cell = [&](int k, int b) { return front.At(edge.At(k, b).x, edge.At(k, b).y); };
        HouseLift(cell(a + 1, 0), cell(a + 1, -1), cell(a, 0));
        for (int f = 0; f < plan.floors; ++f)
        {
            HouseRoom(front, f, edge.At(a, 1).x, edge.At(a, 1).y, edge.At(a + 1, back - 1).x, edge.At(a + 1, back - 1).y, FacilityLayout::Purpose::Store);
        }
        for (int b = 0; b < back; ++b)
        {
            for (int k = a; k <= a + 1; ++k)
            {
                c.Use(edge.At(k, b).x, edge.At(k, b).y);
                const glm::ivec2 at = cell(k, b);
                plan.heights[static_cast<size_t>(at.y * plan.width + at.x)] = plan.floors;
            }
        }
        return true;
    }

    std::vector<Node> Nodes(int floor)
    {
        std::vector<Node> nodes;
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            if (room.floor != floor)
            {
                continue;
            }
            Node node;
            node.floor = floor;
            node.room = static_cast<int>(r);
            node.centre = glm::vec2(room.min + room.max) * 0.5f;
            nodes.push_back(node);
        }
        for (size_t w = 0; w < plan.stairwells.size(); ++w)
        {
            const FacilityLayout::Stairwell& well = plan.stairwells[w];
            const bool below = well.floor == floor;
            if (floor < well.floor || floor > well.Top())
            {
                continue;
            }
            // Below, the way in is at the low end
            const bool lowEndAtMin = well.rising;
            const bool atMin = below || well.way != FacilityLayout::Stairwell::Way::Flight ? lowEndAtMin : !lowEndAtMin;
            Node node;
            node.floor = floor;
            node.well = static_cast<int>(w);
            const int across = 0;
            if (well.alongX)
            {
                const int x = atMin ? well.min.x : well.max.x;
                const int z = well.min.y + across;
                node.inside = {x, z};
                node.outside = {atMin ? x - 1 : x + 1, z};
            }
            else
            {
                const int z = atMin ? well.min.y : well.max.y;
                const int x = well.min.x + across;
                node.inside = {x, z};
                node.outside = {x, atMin ? z - 1 : z + 1};
            }
            node.centre = glm::vec2(node.outside);
            nodes.push_back(node);
        }
        return nodes;
    }

    // Records a doorway on the edge between two neighbouring cells
    void AddDoor(int floor, glm::ivec2 a, glm::ivec2 b, int room, bool hasDoor)
    {
        FacilityLayout::Door door;
        door.floor = floor;
        if (b.x != a.x)
        {
            door.cell = b.x > a.x ? a : b;
            door.side = 0;
        }
        else
        {
            door.cell = b.y > a.y ? a : b;
            door.side = 1;
        }
        door.room = room;
        door.hasDoor = hasDoor;
        for (const FacilityLayout::Door& existing : plan.doors)
        {
            if (existing.floor == door.floor && existing.cell == door.cell && existing.side == door.side)
            {
                return;
            }
        }
        plan.doors.push_back(door);
    }

    bool NearDoorway(int floor, glm::ivec2 a, glm::ivec2 b) const
    {
        const glm::vec2 middle = (glm::vec2(a) + glm::vec2(b)) * 0.5f;
        for (const FacilityLayout::Door& door : plan.doors)
        {
            if (door.floor != floor)
            {
                continue;
            }
            const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            const glm::vec2 theirs = (glm::vec2(door.cell) + glm::vec2(other)) * 0.5f;
            const bool same = (door.cell == a && other == b) || (door.cell == b && other == a);
            if (!same && glm::length(theirs - middle) < 1.9f)
            {
                return true;
            }
        }
        return false;
    }

    bool Carve(int floor, glm::ivec2 from, glm::ivec2 to)
    {
        const auto passable = [&](glm::ivec2 c)
        {
            if (!InBounds(c.x, c.y))
            {
                return false;
            }
            const FacilityLayout::Cell cell = CellAt(floor, c.x, c.y);
            return cell == FacilityLayout::Cell::Solid || cell == FacilityLayout::Cell::Corridor;
        };
        if (!passable(from) || !passable(to))
        {
            return false;
        }
        const int count = plan.width * plan.depth;
        std::vector<float> cost(static_cast<size_t>(count), 1.0e9f);
        std::vector<int> came(static_cast<size_t>(count), -1);
        const auto key = [&](glm::ivec2 c) { return c.y * plan.width + c.x; };
        using Entry = std::pair<float, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        cost[static_cast<size_t>(key(from))] = 0.0f;
        open.push({0.0f, key(from)});
        while (!open.empty())
        {
            const auto [estimate, current] = open.top();
            open.pop();
            const glm::ivec2 c{current % plan.width, current / plan.width};
            if (c == to)
            {
                break;
            }
            const glm::ivec2 steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const glm::ivec2 step : steps)
            {
                const glm::ivec2 next = c + step;
                if (!passable(next))
                {
                    continue;
                }
                // Along corridor that is already there is cheap
                float step_cost = CellAt(floor, next.x, next.y) == FacilityLayout::Cell::Corridor ? 0.6f : 1.4f;
                // New corridor along the outside wall dearer again
                if (CellAt(floor, next.x, next.y) != FacilityLayout::Cell::Corridor && AgainstOutside(floor, next))
                {
                    step_cost += 1.2f;
                }
                const int previous = came[static_cast<size_t>(current)];
                if (previous >= 0)
                {
                    const glm::ivec2 p{previous % plan.width, previous / plan.width};
                    if (c - p != step)
                    {
                        step_cost += 0.8f;
                    }
                }
                const float total = cost[static_cast<size_t>(current)] + step_cost;
                if (total < cost[static_cast<size_t>(key(next))])
                {
                    cost[static_cast<size_t>(key(next))] = total;
                    came[static_cast<size_t>(key(next))] = current;
                    const float heuristic = static_cast<float>(std::abs(to.x - next.x) + std::abs(to.y - next.y)) * 0.6f;
                    open.push({total + heuristic, key(next)});
                }
            }
        }
        if (cost[static_cast<size_t>(key(to))] >= 1.0e9f)
        {
            return false;
        }
        for (int at = key(to); at >= 0; at = came[static_cast<size_t>(at)])
        {
            CellAt(floor, at % plan.width, at / plan.width) = FacilityLayout::Cell::Corridor;
            if (at == key(from))
            {
                break;
            }
        }
        return true;
    }

    // Whether a cell is clear of the building on a floor
    bool Clear(int floor, int x, int z) const
    {
        return plan.At(floor, x, z) == FacilityLayout::Cell::Outside && (plan.heights.empty() || plan.heights[static_cast<size_t>(z * plan.width + x)] == 0);
    }

    // The open ground round the building on a floor, cell by cell
    std::vector<bool> OpenGround(int floor)
    {
        std::vector<bool> open(static_cast<size_t>(plan.width * plan.depth), false);
        std::vector<glm::ivec2> todo;
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                if ((x == 0 || z == 0 || x == plan.width - 1 || z == plan.depth - 1) && Clear(floor, x, z))
                {
                    open[static_cast<size_t>(z * plan.width + x)] = true;
                    todo.push_back({x, z});
                }
            }
        }
        while (!todo.empty())
        {
            const glm::ivec2 c = todo.back();
            todo.pop_back();
            for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
            {
                const glm::ivec2 n = c + step;
                if (InBounds(n.x, n.y) && !open[static_cast<size_t>(n.y * plan.width + n.x)] && Clear(floor, n.x, n.y))
                {
                    open[static_cast<size_t>(n.y * plan.width + n.x)] = true;
                    todo.push_back(n);
                }
            }
        }
        return open;
    }

    // Where the place is worked
    void AddBay(FacilityLayout::Program program)
    {
        using G = FacilityLayout::Program;
        using P = FacilityLayout::Purpose;
        const float chance = program == G::Industrial || program == G::Depot ? 0.8f : program == G::Field ? 0.5f : 0.0f;
        if (chance <= 0.0f || !random.Chance(chance))
        {
            return;
        }
        const int floor = plan.ground;
        const std::vector<bool> open = OpenGround(floor);
        const auto outside = [&](glm::ivec2 c) { return !InBounds(c.x, c.y) || open[static_cast<size_t>(c.y * plan.width + c.x)]; };
        struct Spot
        {
            glm::ivec2 cell;
            int side;
        };
        std::vector<Spot> spots;
        for (int side = 0; side < 4; ++side)
        {
            const glm::ivec2 inward = side == 0 ? glm::ivec2(1, 0) : side == 1 ? glm::ivec2(-1, 0) : side == 2 ? glm::ivec2(0, 1) : glm::ivec2(0, -1);
            const glm::ivec2 along = side < 2 ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
            const auto onWall = [&](glm::ivec2 c) { return InBounds(c.x, c.y) && CellAt(floor, c.x, c.y) != FacilityLayout::Cell::Outside && outside(c - inward); };
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    const glm::ivec2 c{x, z};
                    if (CellAt(floor, x, z) != FacilityLayout::Cell::Room || !onWall(c) || !onWall(c - along) || !onWall(c + along) ||
                        !InBounds(c.x + inward.x, c.y + inward.y) || OwnerAt(floor, c.x + inward.x, c.y + inward.y) != OwnerAt(floor, x, z))
                    {
                        continue;
                    }
                    const int r = OwnerAt(floor, x, z);
                    const P purpose = plan.rooms[static_cast<size_t>(r)].purpose;
                    if (r == plan.entranceRoom || r == plan.lairRoom || (purpose != P::Workshop && purpose != P::Warehouse && purpose != P::Plant && purpose != P::Store))
                    {
                        continue;
                    }
                    const bool crowded = std::any_of(plan.exits.begin(), plan.exits.end(), [&](const FacilityLayout::Exit& other)
                                                     { return std::abs(other.cell.x - x) + std::abs(other.cell.y - z) < 3; });
                    if (crowded || NearDoorway(floor, c, c - inward) || ByADoor(floor, c) || ByADoor(floor, c + inward) || furnished.count({floor, x, z}) != 0)
                    {
                        continue;
                    }
                    spots.push_back({c, side});
                }
            }
        }
        if (spots.empty())
        {
            return;
        }
        const Spot spot = spots[static_cast<size_t>(random.Int(0, static_cast<int>(spots.size()) - 1))];
        FacilityLayout::Exit bay;
        bay.cell = spot.cell;
        bay.side = spot.side;
        bay.room = OwnerAt(floor, spot.cell.x, spot.cell.y);
        bay.bay = true;
        plan.exits.push_back(bay);
        const glm::ivec2 inward = spot.side == 0 ? glm::ivec2(1, 0) : spot.side == 1 ? glm::ivec2(-1, 0) : spot.side == 2 ? glm::ivec2(0, 1) : glm::ivec2(0, -1);
        furnished.insert({floor, spot.cell.x, spot.cell.y});
        furnished.insert({floor, spot.cell.x + inward.x, spot.cell.y + inward.y});
    }

    // A way out of the building in the wall facing `side`
    bool AddExit(int side, bool underground = false, bool cave = false, int wanted = -1)
    {
        const int floor = cave ? 0 : underground ? plan.ground - 1 : plan.ground;
        std::vector<FacilityLayout::Exit>& made = cave ? plan.caves : underground ? plan.tunnels : plan.exits;
        const glm::ivec2 inward = side == 0 ? glm::ivec2(1, 0) : side == 1 ? glm::ivec2(-1, 0) : side == 2 ? glm::ivec2(0, 1) : glm::ivec2(0, -1);
        const glm::ivec2 along = side < 2 ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
        const std::vector<bool> open = OpenGround(floor);
        const auto outside = [&](glm::ivec2 c) { return !InBounds(c.x, c.y) || open[static_cast<size_t>(c.y * plan.width + c.x)]; };
        // Under the ground, nothing of the building at all on the way out from it
        const auto clearOut = [&](glm::ivec2 c)
        {
            for (glm::ivec2 p = c - inward; InBounds(p.x, p.y); p -= inward)
            {
                if (CellAt(floor, p.x, p.y) != FacilityLayout::Cell::Outside)
                {
                    return false;
                }
            }
            return true;
        };
        const auto onWall = [&](glm::ivec2 c)
        { return InBounds(c.x, c.y) && CellAt(floor, c.x, c.y) != FacilityLayout::Cell::Outside && outside(c - inward) && (!(underground || cave) || clearOut(c)); };
        std::vector<glm::ivec2> edges;
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                const glm::ivec2 c{x, z};
                if (onWall(c) && onWall(c - along) && onWall(c + along) && onWall(c - along * 2) && onWall(c + along * 2))
                {
                    edges.push_back(c);
                }
            }
        }
        if (edges.empty())
        {
            return false;
        }
        const auto alongOf = [&](glm::ivec2 c) { return side < 2 ? c.y : c.x; };
        // Asked for at a place along the wall, Options::exitAlong
        if (wanted >= 0)
        {
            int nearest = 1 << 30;
            for (const glm::ivec2 c : edges)
            {
                nearest = std::min(nearest, std::abs(alongOf(c) - wanted));
            }
            edges.erase(std::remove_if(edges.begin(), edges.end(), [&](glm::ivec2 c) { return std::abs(alongOf(c) - wanted) != nearest; }), edges.end());
        }
        const auto crowded = [&](glm::ivec2 c)
        {
            for (const FacilityLayout::Exit& other : made)
            {
                if (other.side == side && std::abs(alongOf(other.cell) - alongOf(c)) < 3)
                {
                    return true;
                }
            }
            return false;
        };
        if (!underground && !cave)
        {
            const auto roomy = [&](glm::ivec2 c)
            {
                const int owner = OwnerAt(floor, c.x, c.y);
                if (CellAt(floor, c.x, c.y) != FacilityLayout::Cell::Room || owner < 0)
                {
                    return false;
                }
                for (int a = -1; a <= 1; ++a)
                {
                    for (int d = 0; d <= 1; ++d)
                    {
                        const glm::ivec2 p = c + along * a + inward * d;
                        if (!InBounds(p.x, p.y) || CellAt(floor, p.x, p.y) != FacilityLayout::Cell::Room || OwnerAt(floor, p.x, p.y) != owner)
                        {
                            return false;
                        }
                        for (const FacilityLayout::Door& door : plan.doors)
                        {
                            const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                            if (door.floor == floor && (door.cell == p || other == p))
                            {
                                return false;
                            }
                        }
                        if (furnished.count({floor, p.x, p.y}) != 0)
                        {
                            return false;
                        }
                    }
                }
                // A third cell of the room straight on behind those, clear
                const glm::ivec2 ahead = c + inward * 2;
                if (!InBounds(ahead.x, ahead.y) || CellAt(floor, ahead.x, ahead.y) != FacilityLayout::Cell::Room || OwnerAt(floor, ahead.x, ahead.y) != owner ||
                    furnished.count({floor, ahead.x, ahead.y}) != 0)
                {
                    return false;
                }
                for (const FacilityLayout::Door& door : plan.doors)
                {
                    const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                    if (door.floor == floor && (door.cell == ahead || other == ahead))
                    {
                        return false;
                    }
                }
                return true;
            };
            std::vector<glm::ivec2> spacious;
            for (const glm::ivec2 c : edges)
            {
                if (!crowded(c) && !NearDoorway(floor, c, c - inward) && roomy(c))
                {
                    spacious.push_back(c);
                }
            }
            // Built against the room's walls, on both sides where there is a room as narrow as that
            const auto against = [&](glm::ivec2 c)
            {
                int walls = 0;
                for (const int s : {-1, 1})
                {
                    const glm::ivec2 p = c + along * (s * 2);
                    walls += !InBounds(p.x, p.y) || CellAt(floor, p.x, p.y) != FacilityLayout::Cell::Room || OwnerAt(floor, p.x, p.y) != OwnerAt(floor, c.x, c.y) ? 1 : 0;
                }
                return walls;
            };
            int most = 0;
            for (const glm::ivec2 c : spacious)
            {
                most = std::max(most, against(c));
            }
            spacious.erase(std::remove_if(spacious.begin(), spacious.end(), [&](glm::ivec2 c) { return against(c) < most; }), spacious.end());
            if (!spacious.empty())
            {
                const glm::ivec2 edge = spacious[static_cast<size_t>(random.Int(0, static_cast<int>(spacious.size()) - 1))];
                for (int a = -1; a <= 1; ++a)
                {
                    for (int d = 0; d <= 1; ++d)
                    {
                        const glm::ivec2 p = edge + along * a + inward * d;
                        furnished.insert({floor, p.x, p.y});
                    }
                }
                furnished.insert({floor, edge.x + inward.x * 2, edge.y + inward.y * 2});
                FacilityLayout::Exit exit{edge, side, OwnerAt(floor, edge.x, edge.y)};
                exit.roomy = true;
                made.push_back(exit);
                return true;
            }
        }
        for (int attempt = 0; attempt < 32; ++attempt)
        {
            const glm::ivec2 edge = edges[static_cast<size_t>(random.Int(0, static_cast<int>(edges.size()) - 1))];
            if (crowded(edge))
            {
                continue;
            }
            const FacilityLayout::Cell at = CellAt(floor, edge.x, edge.y);
            if (NearDoorway(floor, edge, edge - inward))
            {
                continue;
            }
            if (at == FacilityLayout::Cell::Room || at == FacilityLayout::Cell::Corridor)
            {
                made.push_back({edge, side, at == FacilityLayout::Cell::Room ? OwnerAt(floor, edge.x, edge.y) : -1});
                return true;
            }
            if (at != FacilityLayout::Cell::Solid)
            {
                continue;
            }
            // Straight in, through solid, until something open
            std::vector<glm::ivec2> dug;
            glm::ivec2 c = edge;
            bool reached = false;
            while (InBounds(c.x, c.y) && dug.size() < 12)
            {
                const FacilityLayout::Cell cell = CellAt(floor, c.x, c.y);
                if (cell == FacilityLayout::Cell::Solid)
                {
                    dug.push_back(c);
                    c += inward;
                    continue;
                }
                reached = cell == FacilityLayout::Cell::Corridor || cell == FacilityLayout::Cell::Room;
                break;
            }
            if (!reached || dug.empty())
            {
                continue;
            }
            for (const glm::ivec2 d : dug)
            {
                CellAt(floor, d.x, d.y) = FacilityLayout::Cell::Corridor;
            }
            if (CellAt(floor, c.x, c.y) == FacilityLayout::Cell::Room)
            {
                AddDoor(floor, dug.back(), c, OwnerAt(floor, c.x, c.y), random.Chance(0.72f));
            }
            made.push_back({edge, side, -1});
            return true;
        }
        // Nothing straight in
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const glm::ivec2 edge = edges[static_cast<size_t>(random.Int(0, static_cast<int>(edges.size()) - 1))];
            if (crowded(edge) || CellAt(floor, edge.x, edge.y) != FacilityLayout::Cell::Solid)
            {
                continue;
            }
            glm::ivec2 nearest{-1};
            int best = 1 << 30;
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    const int d = std::abs(x - edge.x) + std::abs(z - edge.y);
                    if (CellAt(floor, x, z) == FacilityLayout::Cell::Corridor && d < best)
                    {
                        best = d;
                        nearest = {x, z};
                    }
                }
            }
            if (nearest.x >= 0 && Carve(floor, edge, nearest))
            {
                made.push_back({edge, side, -1});
                return true;
            }
        }
        return false;
    }

    // `count` ways out, the first facing `firstSide` when there is one
    void AddExits(int count, int firstSide, int firstAlong = -1)
    {
        std::vector<int> sides{0, 1, 2, 3};
        for (int i = 3; i > 0; --i)
        {
            std::swap(sides[static_cast<size_t>(i)], sides[static_cast<size_t>(random.Int(0, i))]);
        }
        if (firstSide >= 0)
        {
            sides.erase(std::find(sides.begin(), sides.end(), firstSide));
            sides.insert(sides.begin(), firstSide);
        }
        size_t next = 0;
        for (int made = 0; made < count && next < sides.size() * 2; ++next)
        {
            made += AddExit(sides[next % sides.size()], false, false, made == 0 && firstSide >= 0 && next % sides.size() == 0 ? firstAlong : -1) ? 1 : 0;
        }
        if (!plan.exits.empty() && plan.exits.front().room >= 0)
        {
            plan.entranceRoom = plan.exits.front().room;
            plan.rooms[static_cast<size_t>(plan.entranceRoom)].dark = false;
        }
    }

    // The long straight runs of corridor, two cells wide now and then
    void WidenCorridors()
    {
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int axis = 0; axis < 2; ++axis)
            {
                const int lines = axis == 0 ? plan.depth : plan.width;
                const int length = axis == 0 ? plan.width : plan.depth;
                const auto at = [&](int along, int line) { return axis == 0 ? glm::ivec2(along, line) : glm::ivec2(line, along); };
                for (int line = 1; line + 1 < lines; ++line)
                {
                    int start = -1;
                    for (int i = 0; i <= length; ++i)
                    {
                        const glm::ivec2 c = at(i, line);
                        const bool corridor = i < length && CellAt(f, c.x, c.y) == FacilityLayout::Cell::Corridor;
                        if (corridor && start < 0)
                        {
                            start = i;
                        }
                        if (corridor || start < 0)
                        {
                            continue;
                        }
                        const int end = i - 1;
                        if (end - start + 1 >= 6 && random.Chance(0.25f))
                        {
                            const int side = random.Chance(0.5f) ? 1 : -1;
                            bool fits = true;
                            for (int k = start; k <= end && fits; ++k)
                            {
                                const glm::ivec2 n = at(k, line + side);
                                const FacilityLayout::Cell cell = InBounds(n.x, n.y) ? CellAt(f, n.x, n.y) : FacilityLayout::Cell::Room;
                                fits = cell == FacilityLayout::Cell::Solid || cell == FacilityLayout::Cell::Corridor;
                            }
                            for (int k = start; k <= end && fits; ++k)
                            {
                                const glm::ivec2 n = at(k, line + side);
                                CellAt(f, n.x, n.y) = FacilityLayout::Cell::Corridor;
                            }
                        }
                        start = -1;
                    }
                }
            }
        }
    }

    void LockSome()
    {
        std::vector<int> doorsOf(plan.rooms.size(), 0);
        for (const FacilityLayout::Door& door : plan.doors)
        {
            if (door.room >= 0)
            {
                ++doorsOf[static_cast<size_t>(door.room)];
            }
        }
        int locked = 0;
        for (FacilityLayout::Door& door : plan.doors)
        {
            if (locked >= 2 || door.room < 0 || !door.hasDoor || door.room == plan.entranceRoom || Bridge(door.room) ||
                doorsOf[static_cast<size_t>(door.room)] != 1 || !random.Chance(0.5f))
            {
                continue;
            }
            door.locked = true;
            ++locked;
        }
    }

    enum class Goal
    {
        Room,
        Corridor,
        Duct
    };

    // Crawlspace ducts through the service space behind the rooms
    void DropVents()
    {
        Random drops((static_cast<uint64_t>(plan.seed) << 16) ^ 0xD20B5EEDull);
        for (const FacilityLayout::Duct& duct : plan.ducts)
        {
            if (duct.floor < 1)
            {
                continue;
            }
            std::vector<glm::ivec2> over;
            for (const glm::ivec2 c : duct.cells)
            {
                const bool mouth = std::any_of(duct.mouths.begin(), duct.mouths.end(), [&](const FacilityLayout::Mouth& m) { return m.duct == c; });
                const FacilityLayout::Cell below = plan.At(duct.floor - 1, c.x, c.y);
                if (!mouth && (below == FacilityLayout::Cell::Room || below == FacilityLayout::Cell::Corridor))
                {
                    over.push_back(c);
                }
            }
            if (!over.empty() && drops.Chance(0.75f))
            {
                plan.drops.push_back({duct.floor, over[static_cast<size_t>(drops.Int(0, static_cast<int>(over.size()) - 1))]});
            }
        }
    }

    void DigDucts()
    {
        for (int f = 0; f < plan.floors; ++f)
        {
            // Each stretch of the floor's service space, and the rooms beside it
            std::vector<int> piece(static_cast<size_t>(plan.width * plan.depth), -1);
            std::vector<std::vector<int>> beside;
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    if (!Unmade(f, {x, z}) || piece[static_cast<size_t>(z * plan.width + x)] >= 0)
                    {
                        continue;
                    }
                    const int label = static_cast<int>(beside.size());
                    std::set<int> rooms;
                    std::vector<glm::ivec2> todo{{x, z}};
                    piece[static_cast<size_t>(z * plan.width + x)] = label;
                    while (!todo.empty())
                    {
                        const glm::ivec2 c = todo.back();
                        todo.pop_back();
                        for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                        {
                            const glm::ivec2 n = c + step;
                            if (Unmade(f, n) && piece[static_cast<size_t>(n.y * plan.width + n.x)] < 0)
                            {
                                piece[static_cast<size_t>(n.y * plan.width + n.x)] = label;
                                todo.push_back(n);
                            }
                            else if (plan.At(f, n.x, n.y) == FacilityLayout::Cell::Room)
                            {
                                rooms.insert(OwnerAt(f, n.x, n.y));
                            }
                        }
                    }
                    beside.emplace_back(rooms.begin(), rooms.end());
                }
            }
            std::vector<int> stretches;
            for (size_t s = 0; s < beside.size(); ++s)
            {
                if (!beside[s].empty())
                {
                    stretches.push_back(static_cast<int>(s));
                }
            }
            if (stretches.empty())
            {
                continue;
            }
            int dug = 0;
            const int wanted = random.Int(3, 5);
            for (int attempt = 0; attempt < 60 && dug < wanted; ++attempt)
            {
                const std::vector<int>& rooms = beside[static_cast<size_t>(stretches[static_cast<size_t>(random.Int(0, static_cast<int>(stretches.size()) - 1))])];
                const int a = rooms[static_cast<size_t>(random.Int(0, static_cast<int>(rooms.size()) - 1))];
                const float roll = random.Unit();
                const Goal goal = roll < 0.55f ? Goal::Room : roll < 0.8f ? Goal::Corridor : Goal::Duct;
                int b = -1;
                if (goal == Goal::Room)
                {
                    b = rooms[static_cast<size_t>(random.Int(0, static_cast<int>(rooms.size()) - 1))];
                    if (b == a)
                    {
                        continue;
                    }
                }
                if (goal == Goal::Duct &&
                    std::none_of(plan.ducts.begin(), plan.ducts.end(), [&](const FacilityLayout::Duct& d) { return d.floor == f; }))
                {
                    continue;
                }
                if (TryDuct(f, a, goal, b))
                {
                    ++dug;
                }
            }
        }
    }

    // How many steps it is to walk from one open cell to another on a floor
    int WalkDistance(int f, glm::ivec2 from, glm::ivec2 to) const
    {
        if (from.x < 0 || to.x < 0)
        {
            return -1;
        }
        const auto open = [&](glm::ivec2 c)
        {
            const FacilityLayout::Cell cell = plan.At(f, c.x, c.y);
            return cell == FacilityLayout::Cell::Room || cell == FacilityLayout::Cell::Corridor || cell == FacilityLayout::Cell::Stair;
        };
        const auto space = [&](glm::ivec2 c)
        {
            const FacilityLayout::Cell cell = plan.At(f, c.x, c.y);
            return cell == FacilityLayout::Cell::Corridor ? -2 : plan.roomOf[plan.Index(f, c.x, c.y)];
        };
        std::set<std::tuple<int, int, int>> doorways;
        for (const FacilityLayout::Door& door : plan.doors)
        {
            if (door.floor == f)
            {
                doorways.insert({door.cell.x, door.cell.y, door.side});
            }
        }
        const auto through = [&](glm::ivec2 a, glm::ivec2 b)
        {
            if (space(a) == space(b))
            {
                return true;
            }
            const glm::ivec2 low = glm::min(a, b);
            return doorways.count({low.x, low.y, a.x != b.x ? 0 : 1}) > 0;
        };
        std::vector<int> steps(static_cast<size_t>(plan.width * plan.depth), -1);
        std::queue<glm::ivec2> queue;
        steps[static_cast<size_t>(from.y * plan.width + from.x)] = 0;
        queue.push(from);
        while (!queue.empty())
        {
            const glm::ivec2 c = queue.front();
            queue.pop();
            const int here = steps[static_cast<size_t>(c.y * plan.width + c.x)];
            if (c == to)
            {
                return here;
            }
            const glm::ivec2 around[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const glm::ivec2 step : around)
            {
                const glm::ivec2 n = c + step;
                if (!InBounds(n.x, n.y) || !open(n) || steps[static_cast<size_t>(n.y * plan.width + n.x)] >= 0 || !through(c, n))
                {
                    continue;
                }
                steps[static_cast<size_t>(n.y * plan.width + n.x)] = here + 1;
                queue.push(n);
            }
        }
        return -1;
    }

    // The first open neighbour of a cell that the test accepts
    template <typename Want>
    bool Neighbour(glm::ivec2 c, Want&& wanted, glm::ivec2& found)
    {
        const glm::ivec2 steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const glm::ivec2 step : steps)
        {
            const glm::ivec2 n = c + step;
            if (InBounds(n.x, n.y) && wanted(n))
            {
                found = n;
                return true;
            }
        }
        return false;
    }

    // Whether a cell touches a duct already dug, sideways or corner to corner
    bool NearDuct(int f, glm::ivec2 c)
    {
        for (int dz = -1; dz <= 1; ++dz)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (InBounds(c.x + dx, c.y + dz) && CellAt(f, c.x + dx, c.y + dz) == FacilityLayout::Cell::Duct)
                {
                    return true;
                }
            }
        }
        return false;
    }

    // Whether a vent's mouth here would be beside another
    bool NearMouth(int f, glm::ivec2 duct, glm::ivec2 open) const
    {
        const glm::vec2 middle = (glm::vec2(duct) + glm::vec2(open)) * 0.5f;
        for (const FacilityLayout::Duct& other : plan.ducts)
        {
            if (other.floor != f)
            {
                continue;
            }
            for (const FacilityLayout::Mouth& mouth : other.mouths)
            {
                if (glm::length((glm::vec2(mouth.duct) + glm::vec2(mouth.open)) * 0.5f - middle) < 2.9f)
                {
                    return true;
                }
            }
        }
        return NearDoorway(f, duct, open);
    }

    bool TryDuct(int f, int a, Goal goal, int b)
    {
        const auto solid = [&](glm::ivec2 c) { return InBounds(c.x, c.y) && CellAt(f, c.x, c.y) == FacilityLayout::Cell::Solid; };
        const auto clear = [&](glm::ivec2 c) { return goal == Goal::Duct || !NearDuct(f, c); };
        const auto inA = [&](glm::ivec2 n) { return CellAt(f, n.x, n.y) == FacilityLayout::Cell::Room && OwnerAt(f, n.x, n.y) == a; };
        const auto arrived = [&](glm::ivec2 n)
        {
            switch (goal)
            {
            case Goal::Room:
                return CellAt(f, n.x, n.y) == FacilityLayout::Cell::Room && OwnerAt(f, n.x, n.y) == b;
            case Goal::Corridor:
                return CellAt(f, n.x, n.y) == FacilityLayout::Cell::Corridor;
            case Goal::Duct:
                return CellAt(f, n.x, n.y) == FacilityLayout::Cell::Duct;
            }
            return false;
        };
        const int count = plan.width * plan.depth;
        std::vector<int> came(static_cast<size_t>(count), -2);
        std::vector<int> depthOf(static_cast<size_t>(count), 0);
        std::queue<glm::ivec2> open;
        glm::ivec2 unused;
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                glm::ivec2 mouthOpen;
                if (solid({x, z}) && clear({x, z}) && Neighbour(glm::ivec2(x, z), inA, mouthOpen) &&
                    !NearMouth(f, glm::ivec2(x, z), mouthOpen) && random.Chance(0.5f))
                {
                    came[static_cast<size_t>(z * plan.width + x)] = -1;
                    open.push({x, z});
                }
            }
        }
        glm::ivec2 end{-1};
        glm::ivec2 endOpen{-1};
        while (!open.empty())
        {
            const glm::ivec2 c = open.front();
            open.pop();
            const int here = c.y * plan.width + c.x;
            // At least two cells long before it may arrive
            if (depthOf[static_cast<size_t>(here)] >= 3 && Neighbour(c, arrived, endOpen) && !Neighbour(c, inA, unused) &&
                (goal == Goal::Duct || !NearMouth(f, c, endOpen)))
            {
                end = c;
                break;
            }
            if (depthOf[static_cast<size_t>(here)] >= 14)
            {
                continue;
            }
            const glm::ivec2 steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const glm::ivec2 step : steps)
            {
                const glm::ivec2 n = c + step;
                if (solid(n) && clear(n) && came[static_cast<size_t>(n.y * plan.width + n.x)] == -2)
                {
                    came[static_cast<size_t>(n.y * plan.width + n.x)] = here;
                    depthOf[static_cast<size_t>(n.y * plan.width + n.x)] = depthOf[static_cast<size_t>(here)] + 1;
                    open.push(n);
                }
            }
        }
        if (end.x < 0)
        {
            return false;
        }
        // Worth crawling
        {
            int length = 0;
            for (int at = end.y * plan.width + end.x; at >= 0; at = came[static_cast<size_t>(at)])
            {
                ++length;
            }
            glm::ivec2 from{-1};
            for (int at = end.y * plan.width + end.x; at >= 0; at = came[static_cast<size_t>(at)])
            {
                if (came[static_cast<size_t>(at)] < 0)
                {
                    Neighbour(glm::ivec2(at % plan.width, at / plan.width), inA, from);
                }
            }
            const int walk = WalkDistance(f, from, endOpen);
            if (walk >= 0 && walk < length + 6)
            {
                return false;
            }
        }
        FacilityLayout::Duct duct;
        duct.floor = f;
        duct.fromRoom = a;
        duct.toRoom = goal == Goal::Room ? b : -1;
        for (int at = end.y * plan.width + end.x; at >= 0; at = came[static_cast<size_t>(at)])
        {
            duct.cells.push_back({at % plan.width, at / plan.width});
        }
        std::reverse(duct.cells.begin(), duct.cells.end());
        glm::ivec2 startOpen;
        Neighbour(duct.cells.front(), inA, startOpen);
        duct.mouths.push_back({duct.cells.front(), startOpen});
        if (goal != Goal::Duct)
        {
            duct.mouths.push_back({duct.cells.back(), endOpen});
        }
        for (const glm::ivec2 c : duct.cells)
        {
            CellAt(f, c.x, c.y) = FacilityLayout::Cell::Duct;
            OwnerAt(f, c.x, c.y) = static_cast<int>(plan.ducts.size());
        }
        plan.ducts.push_back(duct);
        return true;
    }

    bool ByADoor(int floor, glm::ivec2 c, int reach = 1) const
    {
        for (const FacilityLayout::Door& door : plan.doors)
        {
            if (door.floor != floor)
            {
                continue;
            }
            const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            if (std::abs(door.cell.x - c.x) + std::abs(door.cell.y - c.y) <= reach || std::abs(other.x - c.x) + std::abs(other.y - c.y) <= reach)
            {
                return true;
            }
        }
        for (const FacilityLayout::Duct& duct : plan.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                if (duct.floor == floor && std::abs(mouth.open.x - c.x) + std::abs(mouth.open.y - c.y) <= reach)
                {
                    return true;
                }
            }
        }
        // The ways out of the building, on the ground floor
        for (const FacilityLayout::Exit& exit : plan.exits)
        {
            if (floor == plan.ground && std::abs(exit.cell.x - c.x) + std::abs(exit.cell.y - c.y) <= reach)
            {
                return true;
            }
        }
        for (const FacilityLayout::Exit& tunnel : plan.tunnels)
        {
            if (floor == plan.ground - 1 && std::abs(tunnel.cell.x - c.x) + std::abs(tunnel.cell.y - c.y) <= reach)
            {
                return true;
            }
        }
        // The way into a mine's cave, on its lowest floor
        for (const FacilityLayout::Exit& cave : plan.caves)
        {
            if (floor == 0 && std::abs(cave.cell.x - c.x) + std::abs(cave.cell.y - c.y) <= std::max(reach, 2))
            {
                return true;
            }
        }
        return false;
    }

    // Against a wall of a room, facing into it
    bool AgainstWall(const FacilityLayout::Room& room, glm::vec2& at, float& yaw)
    {
        for (int attempt = 0; attempt < 30; ++attempt)
        {
            const int x = random.Int(room.min.x, room.max.x);
            const int z = random.Int(room.min.y, room.max.y);
            const glm::ivec2 steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            const glm::ivec2 step = steps[random.Int(0, 3)];
            const glm::ivec2 out{x + step.x, z + step.y};
            if (InBounds(out.x, out.y) && CellAt(room.floor, out.x, out.y) == FacilityLayout::Cell::Room)
            {
                continue; // not an edge that way
            }
            if (ByADoor(room.floor, {x, z}) || furnished.count({room.floor, x, z}) != 0 || Glazed(room.floor, {x, z}, step))
            {
                continue;
            }
            furnished.insert({room.floor, x, z});
            // Pushed to the wall, facing away from it
            at = glm::vec2(static_cast<float>(x) + 0.5f + static_cast<float>(step.x) * 0.3f,
                           static_cast<float>(z) + 0.5f + static_cast<float>(step.y) * 0.3f);
            yaw = std::atan2(static_cast<float>(step.x), static_cast<float>(step.y));
            return true;
        }
        return false;
    }

    // The panel the building's power is switched at, on a wall
    void PlaceBreaker()
    {
        // On a wall inside the building
        const std::vector<bool> reach = plan.Reachable(false);
        const auto onWall = [&](const FacilityLayout::Room& room)
        {
            for (int z = room.min.y; z <= room.max.y; ++z)
            {
                for (int x = room.min.x; x <= room.max.x; ++x)
                {
                    if (ByADoor(room.floor, {x, z}))
                    {
                        continue;
                    }
                    for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                    {
                        const glm::ivec2 out{x + step.x, z + step.y};
                        // The same room on through there is no wall
                        if (!InBounds(out.x, out.y) || CellAt(room.floor, out.x, out.y) == FacilityLayout::Cell::Outside ||
                            plan.roomOf[plan.Index(room.floor, out.x, out.y)] == plan.roomOf[plan.Index(room.floor, x, z)])
                        {
                            continue;
                        }
                        AddBreaker(room.floor, glm::vec2(static_cast<float>(x) + 0.5f + static_cast<float>(step.x) * 0.3f,
                                                         static_cast<float>(z) + 0.5f + static_cast<float>(step.y) * 0.3f),
                                   std::atan2(static_cast<float>(step.x), static_cast<float>(step.y)));
                        return true;
                    }
                }
            }
            return false;
        };
        for (int pass = 0; pass < 3; ++pass)
        {
            std::vector<size_t> candidates;
            for (size_t r = 0; r < plan.rooms.size(); ++r)
            {
                const FacilityLayout::Room& room = plan.rooms[r];
                const bool fits = pass == 0 ? room.kind == FacilityLayout::RoomKind::Plant : pass == 1 ? room.floor == plan.ground : true;
                if (fits && static_cast<int>(r) != plan.lairRoom && reach[plan.Index(room.floor, room.min.x, room.min.y)])
                {
                    candidates.push_back(r);
                }
            }
            const size_t first = candidates.empty() ? 0 : static_cast<size_t>(random.Int(0, static_cast<int>(candidates.size()) - 1));
            for (size_t i = 0; i < candidates.size(); ++i)
            {
                if (onWall(plan.rooms[candidates[(first + i) % candidates.size()]]))
                {
                    return;
                }
            }
        }
    }

    void AddBreaker(int floor, glm::vec2 at, float yaw)
    {
        FacilityLayout::Placed panel;
        panel.thing = FacilityLayout::Thing::Breaker;
        panel.floor = floor;
        panel.at = at;
        panel.yaw = yaw;
        plan.things.push_back(panel);
        furnished.insert({floor, static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(at.y))});
    }

    bool Glazed(int floor, glm::ivec2 c, glm::ivec2 step) const
    {
        const glm::ivec2 low = glm::min(c, c + step);
        return std::any_of(plan.windows.begin(), plan.windows.end(), [&](const FacilityLayout::Window& window)
                           { return window.floor == floor && window.cell == low && window.side == (step.x != 0 ? 0 : 1); });
    }

    // Windows from rooms into the corridors past them
    void GlazeRooms()
    {
        using P = FacilityLayout::Purpose;
        Random draw{(static_cast<uint64_t>(plan.seed) << 16) ^ 0x61A55ull};
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            float chance = 0.0f;
            switch (room.purpose)
            {
            case P::Lab:
            case P::WetLab:
            case P::Control: chance = 0.85f; break;
            case P::Medbay:
            case P::Servers: chance = 0.65f; break;
            case P::Office:
            case P::Lobby:
            case P::Mess:
            case P::Decompression: chance = 0.5f; break;
            case P::Workshop: chance = 0.35f; break;
            default: break;
            }
            // Glass along everything on a concourse there is something to look at in
            if (!plan.concourse.empty() && (room.purpose == P::Shop || room.purpose == P::Workshop || room.purpose == P::Assembly || room.purpose == P::Mess ||
                                            room.purpose == P::Lobby || room.purpose == P::Medbay || room.purpose == P::Office))
            {
                chance = 1.0f;
            }
            if (!draw.Chance(chance) || static_cast<int>(r) == plan.lairRoom)
            {
                continue;
            }
            std::vector<FacilityLayout::Window> best;
            for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
            {
                std::vector<FacilityLayout::Window> run;
                for (int z = room.min.y; z <= room.max.y; ++z)
                {
                    for (int x = room.min.x; x <= room.max.x; ++x)
                    {
                        const glm::ivec2 c{x, z};
                        const glm::ivec2 out = c + step;
                        if (!InBounds(out.x, out.y) || CellAt(room.floor, x, z) != FacilityLayout::Cell::Room || OwnerAt(room.floor, x, z) != static_cast<int>(r) ||
                            CellAt(room.floor, out.x, out.y) != FacilityLayout::Cell::Corridor || Through(room.floor, c, step) || Through(room.floor, out, -step))
                        {
                            continue;
                        }
                        const bool breaker = std::any_of(plan.things.begin(), plan.things.end(), [&](const FacilityLayout::Placed& thing)
                                                         { return thing.floor == room.floor && (glm::ivec2(glm::floor(thing.at)) == c || glm::ivec2(glm::floor(thing.at)) == out); });
                        if (!breaker)
                        {
                            run.push_back({room.floor, glm::min(c, out), step.x != 0 ? 0 : 1, static_cast<int>(r), 0});
                        }
                    }
                }
                if (run.size() > best.size())
                {
                    best = std::move(run);
                }
            }
            const int blind = room.purpose == P::Office || room.purpose == P::Medbay || room.purpose == P::Control ? (draw.Chance(0.6f) ? 1 : 0) : 0;
            for (FacilityLayout::Window& window : best)
            {
                window.front = !plan.concourse.empty() && room.floor == 0 && blind == 0;
                window.blind = blind == 0 || draw.Chance(0.25f) ? 0 : draw.Chance(0.7f) ? 1 : 2;
                plan.windows.push_back(window);
            }
        }
    }

    // A building on the sea's floor (Options::moonPool)
    void PlaceMoonPool()
    {
        if (plan.entranceRoom < 0)
        {
            return;
        }
        // Where everybody comes in first
        std::vector<int> rooms{plan.entranceRoom};
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            if (static_cast<int>(r) != plan.entranceRoom && plan.rooms[r].floor == 0)
            {
                rooms.push_back(static_cast<int>(r));
            }
        }
        const auto area = [&](int r)
        {
            const glm::ivec2 size = plan.rooms[static_cast<size_t>(r)].max - plan.rooms[static_cast<size_t>(r)].min + glm::ivec2(1);
            return size.x * size.y;
        };
        std::sort(rooms.begin() + 1, rooms.end(), [&](int a, int b) { return area(a) > area(b); });
        for (const int r : rooms)
        {
            const FacilityLayout::Room& room = plan.rooms[static_cast<size_t>(r)];
            std::vector<glm::ivec2> inner;
            std::vector<glm::ivec2> edge;
            for (int z = room.min.y; z <= room.max.y; ++z)
            {
                for (int x = room.min.x; x <= room.max.x; ++x)
                {
                    if (CellAt(room.floor, x, z) != FacilityLayout::Cell::Room || plan.roomOf[plan.Index(room.floor, x, z)] != r || ByADoor(room.floor, {x, z}) ||
                        furnished.count({room.floor, x, z}) != 0)
                    {
                        continue;
                    }
                    (x > room.min.x && x < room.max.x && z > room.min.y && z < room.max.y ? inner : edge).push_back({x, z});
                }
            }
            const std::vector<glm::ivec2>& from = inner.empty() ? edge : inner;
            if (from.empty())
            {
                continue;
            }
            plan.moonPool = from[static_cast<size_t>(random.Int(0, static_cast<int>(from.size()) - 1))];
            furnished.insert({room.floor, plan.moonPool.x, plan.moonPool.y});
            return;
        }
    }

    void Furnish()
    {
        // The way in
        int bestArea = -1;
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            if (room.floor == plan.ground && size.x * size.y > bestArea)
            {
                bestArea = size.x * size.y;
                plan.entranceRoom = static_cast<int>(r);
            }
        }
        if (plan.entranceRoom >= 0)
        {
            plan.rooms[static_cast<size_t>(plan.entranceRoom)].dark = false;
        }
    }

    void ChooseCleanRoom(FacilityLayout::Program program)
    {
        using G = FacilityLayout::Program;
        if ((program != G::Research && program != G::Observatory) || !random.Chance(0.6f))
        {
            return;
        }
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            FacilityLayout::Room& room = plan.rooms[r];
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            if (room.purpose != FacilityLayout::Purpose::Lab || static_cast<int>(r) == plan.lairRoom || std::min(size.x, size.y) < 2 || room.tall)
            {
                continue;
            }
            int ways = 0;
            const FacilityLayout::Door* only = nullptr;
            for (const FacilityLayout::Door& door : plan.doors)
            {
                const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                if (door.floor == room.floor && (OwnerAt(room.floor, door.cell.x, door.cell.y) == static_cast<int>(r) ||
                                                 OwnerAt(room.floor, other.x, other.y) == static_cast<int>(r)))
                {
                    ++ways;
                    only = &door;
                }
            }
            if (ways != 1 || only == nullptr || !only->hasDoor || only->locked || only->room != static_cast<int>(r))
            {
                continue;
            }
            const glm::ivec2 other = only->cell + (only->side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            const glm::ivec2 inside = OwnerAt(room.floor, other.x, other.y) == static_cast<int>(r) ? other : only->cell;
            furnished.insert({room.floor, inside.x, inside.y});
            room.clean = true;
            return;
        }
    }

    void ChooseLair()
    {
        if (plan.entranceRoom < 0)
        {
            return;
        }
        const FacilityLayout::Room& entrance = plan.rooms[static_cast<size_t>(plan.entranceRoom)];
        float furthest = -1.0f;
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            if (static_cast<int>(r) == plan.entranceRoom || size.x * size.y < 9 || Bridge(static_cast<int>(r)))
            {
                continue;
            }
            const float away = glm::length(glm::vec2(room.min + room.max - entrance.min - entrance.max)) +
                               static_cast<float>(std::abs(room.floor - entrance.floor)) * 12.0f;
            if (away > furthest)
            {
                furthest = away;
                plan.lairRoom = static_cast<int>(r);
            }
        }
        if (plan.lairRoom >= 0)
        {
            plan.rooms[static_cast<size_t>(plan.lairRoom)].dark = true;
        }
    }

    void Light(bool kept = false)
    {
        const auto mood = [&](bool dark)
        {
            if (kept)
            {
                return FacilityLayout::LampMood::Steady;
            }
            if (dark)
            {
                return random.Chance(0.3f) ? FacilityLayout::LampMood::Emergency : FacilityLayout::LampMood::Dead;
            }
            const float roll = random.Unit();
            // Looked after, all of them steady but the odd one out
            return roll < 0.96f ? FacilityLayout::LampMood::Steady : FacilityLayout::LampMood::Dead;
        };
        for (const FacilityLayout::Room& room : plan.rooms)
        {
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            // A lamp to every two cells or so each way, or to three where they hang high
            const int apart = kept && room.tall ? 3 : 2;
            const int across = std::max(1, (size.x + apart - 1) / apart);
            const int along = std::max(1, (size.y + apart - 1) / apart);
            for (int i = 0; i < across; ++i)
            {
                for (int k = 0; k < along; ++k)
                {
                    FacilityLayout::Lamp lamp;
                    lamp.floor = room.floor;
                    lamp.at = glm::vec2(room.min) + glm::vec2((static_cast<float>(i) + 0.5f) * static_cast<float>(size.x) / static_cast<float>(across),
                                                              (static_cast<float>(k) + 0.5f) * static_cast<float>(size.y) / static_cast<float>(along));
                    lamp.mood = mood(room.dark);
                    lamp.circuit = 10 + room.floor;
                    plan.lamps.push_back(lamp);
                }
            }
        }
        // A ladder's cell, on both its floors
        for (const FacilityLayout::Stairwell& well : plan.stairwells)
        {
            if (well.way == FacilityLayout::Stairwell::Way::Lift)
            {
                continue;
            }
            const bool flight = well.way == FacilityLayout::Stairwell::Way::Flight;
            for (const int f : {well.floor, well.floor + 1})
            {
                FacilityLayout::Lamp lamp;
                lamp.floor = f;
                lamp.at = glm::vec2(well.min) + glm::vec2(0.5f);
                if (flight)
                {
                    const bool overFoot = f == well.floor;
                    lamp.floor = well.floor + 1;
                    const bool atMin = overFoot == well.rising;
                    lamp.at = atMin ? glm::vec2(well.min) + glm::vec2(0.5f) : glm::vec2(well.max) + glm::vec2(0.5f);
                    lamp.circuit = 10 + lamp.floor;
                    lamp.mood = mood(false);
                    plan.lamps.push_back(lamp);
                    continue;
                }
                lamp.mood = mood(false);
                lamp.circuit = 10 + f;
                plan.lamps.push_back(lamp);
            }
        }
        // Before a lift's doors, where a building is looked after
        const auto byLift = [&](int f, int x, int z)
        {
            return kept && std::any_of(plan.stairwells.begin(), plan.stairwells.end(),
                                       [&](const FacilityLayout::Stairwell& well)
                                       {
                                           const int back = well.rising ? -1 : 1;
                                           return well.way == FacilityLayout::Stairwell::Way::Lift && f >= well.floor && f <= well.Top() &&
                                                  glm::ivec2(x, z) == well.min + (well.alongX ? glm::ivec2(back, 0) : glm::ivec2(0, back));
                                       });
        };
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    const bool open = plan.OpenAbove(f, x, z);
                    const bool high = f + 1 == plan.floors && plan.Concourse(x, z) && plan.At(f, x, z) == FacilityLayout::Cell::Void && x % 4 == 1 && z % 4 == 1;
                    if (high || (!open && plan.At(f, x, z) == FacilityLayout::Cell::Corridor && (byLift(f, x, z) || (plan.Concourse(x, z) ? (x + z * 2) % 5 == 0 : (x * 7 + z * 3) % 5 == 0 || (kept && (x + z) % 3 == 0)))))
                    {
                        FacilityLayout::Lamp lamp;
                        lamp.floor = f;
                        lamp.at = {static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f};
                        lamp.mood = mood(random.Chance(0.12f));
                        lamp.circuit = 10 + f;
                        plan.lamps.push_back(lamp);
                    }
                }
            }
        }
        if (!kept)
        {
            return;
        }
        // No end of a corridor left dark
        std::set<std::tuple<int, int, int>> lit;
        for (const FacilityLayout::Lamp& lamp : plan.lamps)
        {
            lit.insert({lamp.floor, static_cast<int>(lamp.at.x), static_cast<int>(lamp.at.y)});
        }
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    const auto here = [&](int dx, int dz) { return plan.At(f, x + dx, z + dz) == FacilityLayout::Cell::Corridor && lit.contains({f, x + dx, z + dz}); };
                    if (plan.At(f, x, z) != FacilityLayout::Cell::Corridor || plan.Concourse(x, z) || plan.OpenAbove(f, x, z) || here(0, 0) || here(1, 0) || here(-1, 0) || here(0, 1) || here(0, -1))
                    {
                        continue;
                    }
                    FacilityLayout::Lamp lamp;
                    lamp.floor = f;
                    lamp.at = {static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f};
                    lamp.mood = mood(false);
                    lamp.circuit = 10 + f;
                    plan.lamps.push_back(lamp);
                    lit.insert({f, x, z});
                }
            }
        }
    }

    // What each room is for, by the building's program
    void HangDoors()
    {
        using Purpose = FacilityLayout::Purpose;
        const auto shut = [&](int room)
        {
            if (room < 0)
            {
                return false;
            }
            switch (plan.rooms[static_cast<size_t>(room)].purpose)
            {
            case Purpose::Quarters:
            case Purpose::Washroom:
            case Purpose::Medbay:
            case Purpose::Office:
            case Purpose::Lab:
            case Purpose::Servers:
            case Purpose::Store:
            case Purpose::Control:
            case Purpose::Plant:
            case Purpose::Decompression:
            case Purpose::PumpRoom:
            case Purpose::WetLab: return true;
            default: return false;
            }
        };
        for (FacilityLayout::Door& door : plan.doors)
        {
            const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            if (!door.hasDoor && (shut(plan.RoomAt(door.floor, door.cell.x, door.cell.y)) || shut(plan.RoomAt(door.floor, other.x, other.y))))
            {
                door.hasDoor = true;
            }
        }
    }

    void AssignPurposes(FacilityLayout::Program program)
    {
        using P = FacilityLayout::Purpose;
        using G = FacilityLayout::Program;
        struct Need
        {
            P purpose;
            int count;
        };
        std::vector<Need> needs;
        P hall = P::Warehouse;
        switch (program)
        {
        case G::Research:
            hall = P::Lab;
            needs = {{P::Lab, 3}, {P::Control, 1}, {P::Office, 2}, {P::Servers, 1}, {P::Mess, 1}, {P::Kitchen, 1}, {P::Quarters, 2},
                     {P::Washroom, 2}, {P::Medbay, 1}, {P::Plant, 1}, {P::Store, 1}};
            break;
        case G::Industrial:
            hall = P::Plant;
            needs = {{P::Control, 1}, {P::Workshop, 2}, {P::Plant, 2}, {P::Store, 2}, {P::Office, 1}, {P::Mess, 1}, {P::Kitchen, 1},
                     {P::Quarters, 1}, {P::Washroom, 1}, {P::Medbay, 1}};
            break;
        case G::Depot:
            hall = P::Warehouse;
            needs = {{P::Store, 3}, {P::Office, 2}, {P::Control, 1}, {P::Workshop, 1}, {P::Mess, 1}, {P::Kitchen, 1}, {P::Quarters, 1},
                     {P::Washroom, 1}};
            break;
        case G::Living:
            hall = P::Mess;
            needs = {{P::Quarters, 5}, {P::Washroom, 3}, {P::Mess, 1}, {P::Kitchen, 1}, {P::Medbay, 1}, {P::Office, 1}, {P::Control, 1},
                     {P::Plant, 1}, {P::Store, 1}};
            break;
        case G::Comms:
            hall = P::Servers;
            needs = {{P::Control, 2}, {P::Servers, 2}, {P::Office, 1}, {P::Workshop, 1}, {P::Quarters, 2}, {P::Washroom, 1}, {P::Mess, 1},
                     {P::Kitchen, 1}, {P::Plant, 1}, {P::Store, 1}};
            break;
        case G::Observatory:
            hall = P::Control;
            needs = {{P::Control, 1}, {P::Lab, 2}, {P::Office, 2}, {P::Servers, 1}, {P::Quarters, 2}, {P::Washroom, 1}, {P::Mess, 1},
                     {P::Kitchen, 1}, {P::Store, 1}};
            break;
        case G::Field:
            hall = P::Workshop;
            needs = {{P::Office, 1}, {P::Quarters, 1}, {P::Workshop, 1}, {P::Washroom, 1}, {P::Store, 1}, {P::Mess, 1}};
            break;
        case G::Generic:
            hall = P::Warehouse;
            needs = {{P::Office, 2}, {P::Lab, 1}, {P::Store, 2}, {P::Washroom, 1}, {P::Plant, 1}};
            break;
        case G::Subsea:
            hall = P::WetLab;
            needs = {{P::Decompression, 1}, {P::PumpRoom, 1}, {P::WetLab, 2}, {P::Control, 1}, {P::Quarters, 2}, {P::Mess, 1}, {P::Kitchen, 1},
                     {P::Washroom, 1}, {P::Medbay, 1}, {P::Store, 1}};
            break;
        }
        const auto area = [](const FacilityLayout::Room& room)
        {
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            return size.x * size.y;
        };
        // How far apart two rooms are, in cells
        const auto apart = [](const FacilityLayout::Room& a, const FacilityLayout::Room& b)
        {
            const int dx = std::max({0, a.min.x - b.max.x - 1, b.min.x - a.max.x - 1});
            const int dz = std::max({0, a.min.y - b.max.y - 1, b.min.y - a.max.y - 1});
            return a.floor == b.floor ? dx + dz : 99;
        };
        for (FacilityLayout::Room& room : plan.rooms)
        {
            room.purpose = P::None;
        }
        // On the sea's floor, where everybody comes in is by the moon pool
        if (plan.entranceRoom >= 0)
        {
            plan.rooms[static_cast<size_t>(plan.entranceRoom)].purpose = program == G::Subsea ? P::DiveLocker : P::Lobby;
        }
        for (const auto& [room, purpose] : settled)
        {
            plan.rooms[room].purpose = purpose;
        }
        // The halls: the biggest over the ground the program's own
        std::vector<P> halls{hall};
        switch (program)
        {
        case G::Research: halls.insert(halls.end(), {P::Lab, P::Workshop}); break;
        case G::Industrial: halls.insert(halls.end(), {P::Workshop, P::Warehouse}); break;
        case G::Depot: halls.insert(halls.end(), {P::Warehouse, P::Workshop}); break;
        case G::Living: halls.insert(halls.end(), {P::Workshop, P::Store}); break;
        case G::Comms: halls.insert(halls.end(), {P::Control, P::Workshop}); break;
        case G::Observatory: halls.insert(halls.end(), {P::Lab, P::Workshop}); break;
        case G::Field:
        case G::Generic: halls.insert(halls.end(), {P::Warehouse, P::Store}); break;
        }
        std::vector<size_t> big;
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            if (plan.rooms[r].purpose == P::None && area(plan.rooms[r]) >= 25)
            {
                big.push_back(r);
            }
        }
        std::sort(big.begin(), big.end(), [&](size_t a, size_t b) { return area(plan.rooms[a]) > area(plan.rooms[b]); });
        int above = 0;
        int below = 0;
        for (const size_t r : big)
        {
            FacilityLayout::Room& room = plan.rooms[r];
            if (room.floor < plan.ground)
            {
                room.purpose = below++ % 2 == 0 ? P::Plant : P::Warehouse;
            }
            else
            {
                room.purpose = halls[static_cast<size_t>(std::min(above++, static_cast<int>(halls.size()) - 1))];
            }
        }
        const auto score = [&](const FacilityLayout::Room& room, P purpose)
        {
            // Its size, against what suits it
            const auto [smallest, biggest] = [purpose]() -> std::pair<int, int>
            {
                switch (purpose)
                {
                case P::Kitchen:
                case P::Washroom: return {4, 9};
                case P::Office:
                case P::Quarters:
                case P::Store: return {4, 12};
                case P::Medbay:
                case P::Control:
                case P::Servers: return {6, 16};
                case P::Mess:
                case P::Lab:
                case P::Workshop: return {8, 25};
                case P::Plant: return {9, 30};
                case P::Decompression: return {4, 16};
                case P::PumpRoom:
                case P::WetLab: return {6, 25};
                default: return {4, 30};
                }
            }();
            const int size = area(room);
            float s = -0.4f * static_cast<float>(std::max({0, smallest - size, size - biggest}));
            const glm::ivec2 sides = room.max - room.min + glm::ivec2(1);
            const bool roomy = purpose == P::Servers || purpose == P::Control || purpose == P::Lab || purpose == P::Medbay ||
                               purpose == P::Mess || purpose == P::Workshop || purpose == P::Plant || purpose == P::Warehouse || purpose == P::Decompression ||
                               purpose == P::PumpRoom || purpose == P::WetLab;
            if (roomy && (std::min(sides.x, sides.y) < 2 || size < 4))
            {
                s -= kUnfit;
            }
            // Its floor
            const bool below = room.floor < plan.ground;
            const bool ground = room.floor == plan.ground;
            switch (purpose)
            {
            case P::Plant:
            case P::Store:
            case P::Servers: s += below ? 3.0f : 0.0f; break;
            case P::Mess:
            case P::Kitchen:
            case P::Workshop: s += below ? -6.0f : ground ? 2.0f : 0.0f; break;
            case P::Quarters:
            case P::Office:
            case P::Lab:
            case P::Medbay:
            case P::Control: s += below ? -6.0f : ground ? 0.0f : 1.5f; break;
            default: break;
            }
            // Its neighbours
            for (const FacilityLayout::Room& other : plan.rooms)
            {
                const int d = apart(room, other);
                if ((purpose == P::Kitchen && other.purpose == P::Mess) || (purpose == P::Mess && other.purpose == P::Kitchen) ||
                    (purpose == P::Washroom && other.purpose == P::Quarters) || (purpose == P::Servers && other.purpose == P::Control))
                {
                    s += std::max(0.0f, 4.0f - static_cast<float>(d) * 0.8f);
                }
            }
            return s;
        };
        for (const Need& need : needs)
        {
            for (int k = 0; k < need.count; ++k)
            {
                int best = -1;
                float bestScore = -1.0e9f;
                for (size_t r = 0; r < plan.rooms.size(); ++r)
                {
                    if (plan.rooms[r].purpose != P::None)
                    {
                        continue;
                    }
                    const float s = score(plan.rooms[r], need.purpose);
                    if (s > bestScore)
                    {
                        bestScore = s;
                        best = static_cast<int>(r);
                    }
                }
                if (best >= 0 && bestScore > -kUnfit * 0.5f)
                {
                    plan.rooms[static_cast<size_t>(best)].purpose = need.purpose;
                }
            }
        }
        // What is left
        std::vector<P> more;
        switch (program)
        {
        case G::Research:
        case G::Observatory: more = {P::Lab, P::Office, P::Store, P::Quarters, P::Washroom, P::Servers}; break;
        case G::Living: more = {P::Quarters, P::Washroom, P::Store, P::Office, P::Medbay}; break;
        case G::Depot: more = {P::Store, P::Office, P::Workshop, P::Warehouse}; break;
        case G::Comms: more = {P::Servers, P::Office, P::Store, P::Quarters, P::Control}; break;
        case G::Industrial:
        case G::Field: more = {P::Workshop, P::Store, P::Office, P::Quarters, P::Plant}; break;
        case G::Generic: more = {P::Office, P::Store, P::Lab, P::Workshop, P::Quarters, P::Washroom}; break;
        case G::Subsea: more = {P::WetLab, P::Store, P::Quarters, P::PumpRoom, P::Office, P::Washroom}; break;
        }
        std::map<P, int> had;
        for (const FacilityLayout::Room& room : plan.rooms)
        {
            ++had[room.purpose];
        }
        for (FacilityLayout::Room& room : plan.rooms)
        {
            if (room.purpose != P::None)
            {
                continue;
            }
            P chosen = P::Store;
            float best = -kUnfit * 0.5f;
            for (const P purpose : more)
            {
                const float s = score(room, purpose) - 1.2f * static_cast<float>(had[purpose]) + 2.0f * random.Unit();
                if (s > best)
                {
                    best = s;
                    chosen = purpose;
                }
            }
            room.purpose = chosen;
            ++had[chosen];
        }
    }

    // Whether the wall of a cell a step from it is a way through
    bool Through(int floor, glm::ivec2 c, glm::ivec2 step) const
    {
        const glm::ivec2 out = c + step;
        for (const FacilityLayout::Door& door : plan.doors)
        {
            const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            if (door.floor == floor && ((door.cell == c && other == out) || (door.cell == out && other == c)))
            {
                return true;
            }
        }
        for (const FacilityLayout::Duct& duct : plan.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                if (duct.floor == floor && mouth.open == c && mouth.duct == out)
                {
                    return true;
                }
            }
        }
        for (const FacilityLayout::Exit& exit : plan.exits)
        {
            if (floor == plan.ground && exit.cell == c)
            {
                return true;
            }
        }
        for (const FacilityLayout::Exit& cave : plan.caves)
        {
            if (floor == 0 && cave.cell == c)
            {
                return true;
            }
        }
        for (const FacilityLayout::Exit& tunnel : plan.tunnels)
        {
            if (floor == plan.ground - 1 && tunnel.cell == c)
            {
                return true;
            }
        }
        return false;
    }

    // A stair's cell
    bool OnStairs(int floor, glm::vec<2, int> c) { return CellAt(floor, c.x, c.y) == FacilityLayout::Cell::Stair; }

    // Spots against a room's walls
    std::vector<std::pair<glm::ivec2, glm::ivec2>> WallSpots(const FacilityLayout::Room& room, bool tall, bool flat, float depth, bool bare, bool inner = false)
    {
        std::vector<std::pair<glm::ivec2, glm::ivec2>> spots;
        const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
        const bool narrow = depth > 0.9f && (size.x == 1) != (size.y == 1);
        const glm::ivec2 across = size.x == 1 ? glm::ivec2(1, 0) : glm::ivec2(0, 1);
        glm::ivec2 keep{0};
        if (narrow)
        {
            bool near = false;
            bool far = false;
            for (int z = room.min.y; z <= room.max.y; ++z)
            {
                for (int x = room.min.x; x <= room.max.x; ++x)
                {
                    near = near || Through(room.floor, {x, z}, across);
                    far = far || Through(room.floor, {x, z}, -across);
                }
            }
            keep = (near && far) || depth > 1.2f ? glm::ivec2(0) : far ? -across : across;
        }
        for (int z = room.min.y; z <= room.max.y; ++z)
        {
            for (int x = room.min.x; x <= room.max.x; ++x)
            {
                const glm::ivec2 c{x, z};
                if ((!flat && ByADoor(room.floor, c, 0)) || furnished.count({room.floor, x, z}) != 0 || OnStairs(room.floor, c))
                {
                    continue;
                }
                for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                {
                    const glm::ivec2 out = c + step;
                    if (InBounds(out.x, out.y) && CellAt(room.floor, out.x, out.y) == FacilityLayout::Cell::Room && OwnerAt(room.floor, out.x, out.y) == OwnerAt(room.floor, x, z))
                    {
                        continue; // not an edge that way
                    }
                    const bool outer = !InBounds(out.x, out.y) || CellAt(room.floor, out.x, out.y) == FacilityLayout::Cell::Outside;
                    if (((tall || flat || bare || inner) && Glazed(room.floor, c, step)) || (tall && outer) || (flat && Through(room.floor, c, step)) || (narrow && step != keep && (step == across || step == -across)))
                    {
                        continue;
                    }
                    spots.push_back({c, step});
                }
            }
        }
        for (size_t i = spots.size(); i > 1; --i)
        {
            std::swap(spots[i - 1], spots[static_cast<size_t>(random.Int(0, static_cast<int>(i) - 1))]);
        }
        // At a site what is not low goes where no window outside can be behind it
        if (bare || inner)
        {
            // The building's outside walls last
            std::stable_partition(spots.begin(), spots.end(), [&](const std::pair<glm::ivec2, glm::ivec2>& spot)
            {
                const glm::ivec2 out = spot.first + spot.second;
                return InBounds(out.x, out.y) && CellAt(room.floor, out.x, out.y) != FacilityLayout::Cell::Outside;
            });
        }
        return spots;
    }

    // Spots out in a room, clear of its walls
    std::vector<glm::ivec2> MiddleSpots(const FacilityLayout::Room& room)
    {
        std::vector<glm::ivec2> spots;
        for (int z = room.min.y + 1; z < room.max.y; ++z)
        {
            for (int x = room.min.x + 1; x < room.max.x; x += 2)
            {
                // Clear of the walls, and so of the doorways in them
                if (furnished.count({room.floor, x, z}) == 0 && !OnStairs(room.floor, {x, z}))
                {
                    spots.push_back({x, z});
                }
            }
        }
        return spots;
    }

    // Each room furnished as what it is for (Purpose)
    bool AgainstWall(const FacilityLayout::Room& room, FacilityLayout::Fitting kind)
    {
        // Neither of them aboard a ship or a station
        if (plan.outside.hull && (kind == FacilityLayout::Fitting::Noticeboard || kind == FacilityLayout::Fitting::PlantPot))
        {
            return false;
        }
        const glm::vec3 size = FacilityLayout::FittingSize(kind);
        const bool tall = size.z > 1.15f;
        // A mission's bench, with its wall bare over it
        const auto spots = WallSpots(room, tall, size.y < 0.1f, size.y, kind == FacilityLayout::Fitting::Terminal, size.z > 0.6f && !housed);
        if (spots.empty())
        {
            return false;
        }
        const auto [c, step] = spots.front();
        furnished.insert({room.floor, c.x, c.y});
        FacilityLayout::Fitted fitted;
        fitted.kind = kind;
        fitted.floor = room.floor;
        fitted.at = glm::vec2(static_cast<float>(c.x) + 0.5f + static_cast<float>(step.x) * 0.3f,
                              static_cast<float>(c.y) + 0.5f + static_cast<float>(step.y) * 0.3f);
        fitted.yaw = std::atan2(static_cast<float>(step.x), static_cast<float>(step.y));
        plan.fittings.push_back(fitted);
        return true;
    }

    void FitOut()
    {
        using P = FacilityLayout::Purpose;
        using F = FacilityLayout::Fitting;
        for (const FacilityLayout::Room& room : plan.rooms)
        {
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            const int edge = 2 * (size.x + size.y);
            const auto wall = [&](F kind, int count)
            {
                for (int i = 0; i < count; ++i)
                {
                    if (!AgainstWall(room, kind))
                    {
                        return;
                    }
                }
            };
            const auto middle = [&](F kind, int count)
            {
                std::vector<glm::ivec2> spots = MiddleSpots(room);
                const float yaw = size.x >= size.y ? glm::half_pi<float>() : 0.0f;
                for (int i = 0; i < count && i < static_cast<int>(spots.size()); ++i)
                {
                    const glm::ivec2 c = spots[static_cast<size_t>(i)];
                    furnished.insert({room.floor, c.x, c.y});
                    FacilityLayout::Fitted fitted;
                    fitted.kind = kind;
                    fitted.floor = room.floor;
                    fitted.at = glm::vec2(c) + glm::vec2(0.5f);
                    fitted.yaw = yaw;
                    fitted.wall = false;
                    plan.fittings.push_back(fitted);
                }
            };
            // Two of something back to back out in the room
            const auto pairs = [&](F kind, int count)
            {
                const std::vector<glm::ivec2> spots = MiddleSpots(room);
                const float yaw = size.x >= size.y ? glm::half_pi<float>() : 0.0f;
                const float off = (FacilityLayout::FittingSize(kind).y * 0.5f + 0.02f) / FacilityLayout::kCell;
                for (int i = 0; i < count && i < static_cast<int>(spots.size()); ++i)
                {
                    const glm::ivec2 c = spots[static_cast<size_t>(i)];
                    furnished.insert({room.floor, c.x, c.y});
                    for (const float turned : {yaw, yaw + glm::pi<float>()})
                    {
                        FacilityLayout::Fitted fitted;
                        fitted.kind = kind;
                        fitted.floor = room.floor;
                        // Its front the way it faces, -z turned by its yaw
                        fitted.at = glm::vec2(c) + glm::vec2(0.5f) - glm::vec2(std::sin(turned), std::cos(turned)) * off;
                        fitted.yaw = turned;
                        fitted.wall = false;
                        plan.fittings.push_back(fitted);
                    }
                }
            };
            // A row of toilets back to back down the middle, two to a cell
            const auto stalls = [&]()
            {
                const bool alongX = size.x >= size.y;
                if (std::min(size.x, size.y) < 3 || std::max(size.x, size.y) < 5)
                {
                    return;
                }
                const int row = alongX ? (room.min.y + room.max.y) / 2 : (room.min.x + room.max.x) / 2;
                const float deep = FacilityLayout::FittingSize(F::Toilet).y * 0.5f + 0.02f;
                for (int a = (alongX ? room.min.x : room.min.y) + 1; a < (alongX ? room.max.x : room.max.y); ++a)
                {
                    const glm::ivec2 c = alongX ? glm::ivec2(a, row) : glm::ivec2(row, a);
                    if (furnished.count({room.floor, c.x, c.y}) != 0 || OnStairs(room.floor, c))
                    {
                        continue;
                    }
                    furnished.insert({room.floor, c.x, c.y});
                    for (const float turned : {0.0f, glm::pi<float>()})
                    {
                        for (const float aside : {-0.75f, 0.75f})
                        {
                            FacilityLayout::Fitted fitted;
                            fitted.kind = F::Toilet;
                            fitted.floor = room.floor;
                            fitted.yaw = turned + (alongX ? 0.0f : glm::half_pi<float>());
                            fitted.at = glm::vec2(c) + glm::vec2(0.5f) + ((alongX ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f)) * aside - glm::vec2(std::sin(fitted.yaw), std::cos(fitted.yaw)) * deep) / FacilityLayout::kCell;
                            fitted.wall = false;
                            plan.fittings.push_back(fitted);
                        }
                    }
                }
            };
            const size_t before = plan.fittings.size();
            switch (room.purpose)
            {
            case P::Lobby:
                wall(F::Reception, 1);
                wall(F::Noticeboard, 1);
                wall(F::Seat, std::min(3, edge / 6));
                wall(F::PlantPot, 2);
                pairs(F::Seat, 3);
                break;
            case P::Office:
                wall(F::Terminal, 1);
                wall(F::Desk, std::min(4, edge / 4));
                wall(F::Cabinet, 1 + random.Int(0, 1));
                pairs(F::Desk, 6);
                break;
            case P::Control:
                wall(F::Terminal, 1);
                wall(F::Wallscreen, 1);
                wall(F::Console, std::min(5, edge / 3));
                wall(F::Cabinet, 1);
                middle(F::Console, 4);
                break;
            case P::Lab:
                wall(F::Terminal, 1);
                wall(F::FumeHood, 1);
                wall(F::LabBench, std::min(5, edge / 3));
                wall(F::Basin, 1);
                pairs(F::LabBench, 6);
                break;
            case P::Quarters:
            {
                const bool bunks = random.Chance(0.5f);
                wall(bunks ? F::Bunk : F::Bed, std::min(5, edge / 3));
                wall(F::Cabinet, 1);
                wall(F::Desk, 1);
                wall(F::Mirror, 1);
                middle(bunks ? F::Bunk : F::Table, bunks ? 4 : 1);
                break;
            }
            case P::Mess:
                middle(F::Table, 6);
                wall(F::Counter, 2);
                wall(F::PlantPot, 1);
                break;
            case P::Kitchen:
                wall(F::Fridge, 1);
                wall(F::Cooker, 1);
                wall(F::Counter, std::min(4, edge / 3));
                pairs(F::Counter, 3);
                break;
            case P::Washroom:
                stalls();
                wall(F::Toilet, std::clamp(edge / 3, 2, 5));
                wall(F::Basin, std::clamp(edge / 5, 2, 3));
                wall(F::Mirror, 1);
                wall(F::Shower, edge > 14 ? 2 : 1);
                break;
            case P::Medbay:
                middle(F::MedBed, edge > 14 ? 2 : 0);
                wall(F::MedBed, std::min(5, edge / 3));
                wall(F::Cabinet, 1);
                wall(F::Basin, 1);
                wall(F::Desk, edge > 12 ? 1 : 0);
                break;
            case P::Store:
                wall(F::Shelving, std::min(6, edge / 2));
                middle(F::Pallet, 2);
                break;
            case P::Workshop:
                wall(F::Workbench, std::min(3, edge / 4));
                wall(F::Shelving, 1);
                wall(F::Drum, 2);
                middle(F::Pallet, 1);
                break;
            case P::Plant:
                middle(F::Generator, 2);
                middle(F::Pump, 2);
                wall(F::Drum, 3);
                wall(F::Cabinet, 1);
                break;
            case P::Servers:
                wall(F::Terminal, 1);
                middle(F::Rack, 8);
                wall(F::Rack, std::min(6, edge / 3)); // Along the walls too
                wall(F::Console, 1);
                break;
            case P::Warehouse:
                middle(F::Racking, 12);
                wall(F::Shelving, std::min(4, edge / 4));
                wall(F::Pallet, 2);
                break;
            case P::DiveLocker:
                wall(F::SuitRack, std::min(4, edge / 3));
                wall(F::Mirror, 1);
                wall(F::Cabinet, 2);
                wall(F::Seat, 1);
                wall(F::Shelving, 1);
                break;
            case P::Decompression:
                middle(F::Chamber, 1);
                wall(F::Console, 1);
                wall(F::Cabinet, 1);
                wall(F::Terminal, 1);
                break;
            case P::PumpRoom:
                middle(F::Pump, 4);
                middle(F::Generator, 1);
                wall(F::Drum, 3);
                wall(F::Cabinet, 1);
                break;
            case P::WetLab:
                wall(F::Terminal, 1);
                wall(F::Tank, std::min(4, edge / 3));
                wall(F::LabBench, 2);
                wall(F::Basin, 1);
                break;
            // FitHall
            case P::Shop:
                wall(F::Shelving, edge / 3);
                break;
            case P::Assembly:
                wall(F::Workbench, 3);
                wall(F::Shelving, 3);
                wall(F::Drum, 3);
                break;
            case P::None: break;
            }
            // Nothing went in
            if (plan.fittings.size() == before)
            {
                for (const F kind : {F::Shelving, F::Cabinet, F::Drum, F::Pallet, F::Noticeboard})
                {
                    if (AgainstWall(room, kind))
                    {
                        break;
                    }
                }
            }
        }
        // Every building a bench to work at somewhere
        if (std::any_of(plan.fittings.begin(), plan.fittings.end(), [](const FacilityLayout::Fitted& fitted) { return fitted.kind == F::Terminal; }))
        {
            return;
        }
        for (const P want : {P::Control, P::Office, P::Lab, P::Servers, P::Workshop, P::Lobby, P::Medbay, P::Store, P::Warehouse, P::Plant, P::Mess})
        {
            for (size_t r = 0; r < plan.rooms.size(); ++r)
            {
                const FacilityLayout::Room& room = plan.rooms[r];
                const bool locked = std::any_of(plan.doors.begin(), plan.doors.end(), [&](const FacilityLayout::Door& door)
                                                { return door.locked && door.room == static_cast<int>(r); });
                if (room.purpose == want && static_cast<int>(r) != plan.lairRoom && !locked && AgainstWall(room, F::Terminal))
                {
                    return;
                }
            }
        }
    }

    // Half fallen in (FacilityLayout::Ruin)
    void Damage()
    {
        FacilityLayout::Ruin& ruin = plan.ruin;
        if (!ruin.Has())
        {
            return;
        }
        using Cell = FacilityLayout::Cell;
        const glm::ivec2 steps[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        struct Edge
        {
            glm::ivec2 cell;
            int side;
        };
        std::vector<Edge> edges;
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                for (int s = 0; s < 4 && plan.Height(x, z) > 0; ++s)
                {
                    const glm::ivec2 past = glm::ivec2(x, z) + steps[s];
                    if (ruin.Height(past.x, past.y) > 0)
                    {
                        edges.push_back({{x, z}, s});
                    }
                }
            }
        }
        const auto walkable = [&](int f, glm::ivec2 c) { const Cell k = CellAt(f, c.x, c.y); return k == Cell::Room || k == Cell::Corridor; };
        const auto exitAt = [&](const Edge& e)
        { return std::any_of(plan.exits.begin(), plan.exits.end(), [&](const FacilityLayout::Exit& exit) { return exit.cell == e.cell && exit.side == e.side; }); };
        // The breaches, floor by floor over the ground
        for (int f = plan.ground; f < plan.floors; ++f)
        {
            std::vector<Edge> can;
            for (const Edge& e : edges)
            {
                if (f < plan.Height(e.cell.x, e.cell.y) && walkable(f, e.cell) && !(f == plan.ground && exitAt(e)))
                {
                    can.push_back(e);
                }
            }
            for (int i = static_cast<int>(can.size()) - 1; i > 0; --i)
            {
                std::swap(can[static_cast<size_t>(i)], can[static_cast<size_t>(random.Int(0, i))]);
            }
            const int want = f == plan.ground ? std::clamp(static_cast<int>(can.size()) / 3, 1, 3) : random.Int(0, 2);
            for (int b = 0; b < want && b < static_cast<int>(can.size()); ++b)
            {
                FacilityLayout::Ruin::Breach breach;
                breach.cell = can[static_cast<size_t>(b)].cell;
                breach.side = can[static_cast<size_t>(b)].side;
                breach.floor = f;
                // The first on the ground floor from the floor itself, to step in through
                const bool way = f == plan.ground && b == 0;
                breach.low = way ? 0.0f : random.Range(0.5f, 1.1f);
                breach.high = way ? random.Range(2.3f, 2.8f) : random.Range(breach.low + 0.9f, 2.6f);
                // Not the cell's width
                const float wide = way ? random.Range(1.7f, 2.5f) : random.Range(1.0f, 2.3f);
                breach.from = 0.25f + random.Range(0.0f, 2.5f - wide);
                breach.to = breach.from + wide;
                ruin.breaches.push_back(breach);
            }
        }
        // The floors fallen through near them
        const auto whole = [&]()
        {
            const std::vector<bool> reach = plan.Reachable(true);
            for (const FacilityLayout::Room& room : plan.rooms)
            {
                if (!reach[plan.Index(room.floor, room.min.x, room.min.y)])
                {
                    return false;
                }
            }
            for (const FacilityLayout::Stairwell& well : plan.stairwells)
            {
                if (!reach[plan.Index(well.floor, well.min.x, well.min.y)])
                {
                    return false;
                }
            }
            return true;
        };
        const auto byDoor = [&](int f, glm::ivec2 c)
        {
            return std::any_of(plan.doors.begin(), plan.doors.end(), [&](const FacilityLayout::Door& door)
                               { return door.floor == f && (door.cell == c || door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1)) == c); });
        };
        int fell = 0;
        for (const Edge& e : edges)
        {
            for (int f = plan.ground + 1; f < plan.Height(e.cell.x, e.cell.y) && fell < 3; ++f)
            {
                const int room = plan.RoomAt(f, e.cell.x, e.cell.y);
                if (CellAt(f, e.cell.x, e.cell.y) != Cell::Room || !walkable(f - 1, e.cell) || room < 0 || byDoor(f, e.cell) || random.Chance(0.6f))
                {
                    continue;
                }
                const FacilityLayout::Room& in = plan.rooms[static_cast<size_t>(room)];
                // Into a room under it wide enough to get round what came down
                const int under = plan.RoomAt(f - 1, e.cell.x, e.cell.y);
                const FacilityLayout::Room* below = under >= 0 ? &plan.rooms[static_cast<size_t>(under)] : nullptr;
                const bool breached = std::any_of(ruin.breaches.begin(), ruin.breaches.end(),
                                                  [&](const FacilityLayout::Ruin::Breach& b) { return b.floor == f && b.cell == e.cell; }); // Its floor where it broke in
                if (breached || in.min == e.cell || in.tall || (in.max.x - in.min.x + 1) * (in.max.y - in.min.y + 1) < 6 || below == nullptr ||
                    below->min == e.cell || below->max.x - below->min.x < 1 || below->max.y - below->min.y < 1)
                {
                    continue;
                }
                CellAt(f, e.cell.x, e.cell.y) = Cell::Void;
                if (!whole())
                {
                    CellAt(f, e.cell.x, e.cell.y) = Cell::Room;
                    continue;
                }
                plan.ruin.fallen.push_back({e.cell.x, f, e.cell.y});
                ++fell;
            }
        }
        // Its ceiling down across a corridor, where there is another way round
        const auto round = [&]()
        {
            const std::vector<bool> reach = plan.Reachable(true);
            for (int f = 0; f < plan.floors; ++f)
            {
                for (int z = 0; z < plan.depth; ++z)
                {
                    for (int x = 0; x < plan.width; ++x)
                    {
                        if (CellAt(f, x, z) == Cell::Corridor && !ruin.Blocked(f, x, z) && !reach[plan.Index(f, x, z)])
                        {
                            return false;
                        }
                    }
                }
            }
            return whole();
        };
        std::vector<glm::ivec3> passages;
        for (int f = 0; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    const glm::ivec2 c{x, z};
                    const auto corridor = [&](glm::ivec2 n) { return InBounds(n.x, n.y) && CellAt(f, n.x, n.y) == Cell::Corridor; };
                    const bool alongX = corridor(c + steps[0]) && corridor(c + steps[1]);
                    const bool alongZ = corridor(c + steps[2]) && corridor(c + steps[3]);
                    const glm::ivec2 a = c + steps[alongX ? 2 : 0];
                    const glm::ivec2 b = c + steps[alongX ? 3 : 1];
                    if (!corridor(c) || alongX == alongZ || corridor(a) || corridor(b) || byDoor(f, c) || NearDuct(f, c) ||
                        std::any_of(plan.exits.begin(), plan.exits.end(), [&](const FacilityLayout::Exit& exit) { return f == plan.ground && std::max(std::abs(exit.cell.x - x), std::abs(exit.cell.y - z)) <= 1; }) ||
                        std::any_of(plan.things.begin(), plan.things.end(), [&](const FacilityLayout::Placed& thing)
                                    { return thing.floor == f && thing.thing == FacilityLayout::Thing::Breaker && glm::distance(thing.at, glm::vec2(c) + glm::vec2(0.5f)) < 1.4f; }) ||
                        std::none_of(edges.begin(), edges.end(), [&](const Edge& e) { return std::max(std::abs(e.cell.x - x), std::abs(e.cell.y - z)) <= 7; }))
                    {
                        continue;
                    }
                    passages.push_back({x, f, z});
                }
            }
        }
        for (int i = static_cast<int>(passages.size()) - 1; i > 0; --i)
        {
            std::swap(passages[static_cast<size_t>(i)], passages[static_cast<size_t>(random.Int(0, i))]);
        }
        const size_t most = 1 + passages.size() / 12;
        for (const glm::ivec3& at : passages)
        {
            if (ruin.blocked.size() >= std::min<size_t>(most, 3))
            {
                break;
            }
            ruin.blocked.push_back(at);
            if (!round())
            {
                ruin.blocked.pop_back();
            }
        }
        // Walls inside broken through near where it broke, or a floor fell
        const auto near = [&](int f, glm::ivec2 c)
        {
            const auto close = [&](glm::ivec2 other) { return std::max(std::abs(other.x - c.x), std::abs(other.y - c.y)) <= 2; };
            return std::any_of(ruin.breaches.begin(), ruin.breaches.end(), [&](const FacilityLayout::Ruin::Breach& b) { return b.floor == f && close(b.cell); }) ||
                   std::any_of(ruin.fallen.begin(), ruin.fallen.end(), [&](const glm::ivec3& h) { return h.y == f && close({h.x, h.z}); });
        };
        for (int f = plan.ground; f < plan.floors; ++f)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                for (int x = 0; x < plan.width; ++x)
                {
                    for (int side = 0; side < 2 && ruin.broken.size() < 5; ++side)
                    {
                        const glm::ivec2 c{x, z};
                        const glm::ivec2 n = c + (side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                        if (n.x >= plan.width || n.y >= plan.depth || !walkable(f, c) || !walkable(f, n) || !near(f, c) ||
                            plan.RoomAt(f, c.x, c.y) == plan.RoomAt(f, n.x, n.y) || ruin.Blocked(f, c.x, c.y) || ruin.Blocked(f, n.x, n.y))
                        {
                            continue;
                        }
                        const bool doorway = std::any_of(plan.doors.begin(), plan.doors.end(), [&](const FacilityLayout::Door& door)
                                                         { return door.floor == f && door.cell == c && door.side == side; });
                        if (doorway || !random.Chance(0.35f))
                        {
                            continue;
                        }
                        // Broken through as a wall is when something came down on it
                        const bool right = random.Chance(0.35f);
                        const float low = right ? 0.0f : random.Range(0.55f, 1.15f);
                        ruin.broken.push_back({f, c, side, right ? random.Range(1.95f, 2.5f) : random.Range(low + 0.9f, 2.6f), low});
                        const float wide = right ? random.Range(1.4f, 2.1f) : random.Range(0.9f, 2.1f);
                        ruin.broken.back().from = 0.45f + random.Range(0.0f, 2.1f - wide);
                        ruin.broken.back().to = ruin.broken.back().from + wide;
                    }
                }
            }
        }
        // What stood on a fallen floor gone with it
        const auto fallenAt = [&](int f, glm::vec2 at)
        {
            const glm::ivec2 c{static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(at.y))};
            return std::any_of(plan.ruin.fallen.begin(), plan.ruin.fallen.end(), [&](const glm::ivec3& hole) { return hole.x == c.x && hole.y == f && hole.z == c.y; });
        };
        // From in front of where it broke through
        const auto breachedAt = [&](int f, glm::vec2 at)
        {
            const glm::ivec2 c{static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(at.y))};
            // Nor under what came down in a corridor
            if (std::any_of(ruin.blocked.begin(), ruin.blocked.end(), [&](const glm::ivec3& down) { return down.y == f && std::max(std::abs(at.x - 0.5f - down.x), std::abs(at.y - 0.5f - down.z)) < 0.85f; }))
            {
                return true;
            }
            return std::any_of(ruin.breaches.begin(), ruin.breaches.end(), [&](const FacilityLayout::Ruin::Breach& breach) { return breach.floor == f && breach.cell == c; }) ||
                   std::any_of(ruin.broken.begin(), ruin.broken.end(), [&](const FacilityLayout::Ruin::Broken& wall)
                               { return wall.floor == f && (wall.cell == c || wall.cell + (wall.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1)) == c); });
        };
        plan.things.erase(std::remove_if(plan.things.begin(), plan.things.end(),
                                         [&](const FacilityLayout::Placed& thing)
                                         {
                                             // Not its breaker
                                             return thing.thing != FacilityLayout::Thing::Breaker && (fallenAt(thing.floor, thing.at) || fallenAt(thing.floor + 1, thing.at) || breachedAt(thing.floor, thing.at));
                                         }),
                          plan.things.end());
        plan.fittings.erase(std::remove_if(plan.fittings.begin(), plan.fittings.end(),
                                           [&](const FacilityLayout::Fitted& fitted)
                                           { return fallenAt(fitted.floor, fitted.at) || fallenAt(fitted.floor + 1, fitted.at) || breachedAt(fitted.floor, fitted.at); }),
                            plan.fittings.end());
        plan.lamps.erase(std::remove_if(plan.lamps.begin(), plan.lamps.end(),
                                        [&](const FacilityLayout::Lamp& lamp) { return fallenAt(lamp.floor + 1, lamp.at) || fallenAt(lamp.floor, lamp.at) || ruin.Blocked(lamp.floor, static_cast<int>(std::floor(lamp.at.x)), static_cast<int>(std::floor(lamp.at.y))); }),
                         plan.lamps.end());
        for (FacilityLayout::Lamp& lamp : plan.lamps)
        {
            for (const FacilityLayout::Ruin::Breach& breach : ruin.breaches)
            {
                if (lamp.floor == breach.floor && glm::distance(lamp.at, glm::vec2(breach.cell) + glm::vec2(0.5f)) < 2.5f)
                {
                    lamp.mood = FacilityLayout::LampMood::Dead;
                }
            }
        }
    }

    void Fill()
    {
        // Where everybody comes in
        if (plan.entranceRoom >= 0)
        {
            const FacilityLayout::Room& room = plan.rooms[static_cast<size_t>(plan.entranceRoom)];
            const glm::vec2 middle = glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f;
            for (int z = static_cast<int>(std::floor(middle.y - 0.6f)); z <= static_cast<int>(std::floor(middle.y + 0.6f)); ++z)
            {
                for (int x = static_cast<int>(std::floor(middle.x - 0.6f)); x <= static_cast<int>(std::floor(middle.x + 0.6f)); ++x)
                {
                    furnished.insert({room.floor, x, z});
                }
            }
        }
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            const bool entrance = static_cast<int>(r) == plan.entranceRoom;
            FacilityLayout::Placed placed;
            placed.floor = room.floor;
            glm::vec2 at;
            float yaw = 0.0f;
            // Lockers, in the smaller rooms
            if (!entrance && (room.kind == FacilityLayout::RoomKind::Office || room.kind == FacilityLayout::RoomKind::Store ||
                              room.kind == FacilityLayout::RoomKind::Lab) &&
                random.Chance(0.4f))
            {
                const int count = random.Int(1, 2);
                for (int i = 0; i < count; ++i)
                {
                    if (AgainstWall(room, at, yaw))
                    {
                        placed.thing = FacilityLayout::Thing::Locker;
                        placed.at = at;
                        placed.yaw = yaw;
                        plan.things.push_back(placed);
                    }
                }
            }
            // What there is to find
            if (entrance || random.Chance(0.4f))
            {
                if (AgainstWall(room, at, yaw))
                {
                    placed.thing = FacilityLayout::Thing::Supplies;
                    placed.at = at;
                    placed.yaw = yaw;
                    plan.things.push_back(placed);
                }
            }
            // A hall's pillars, holding up its roof
            if (room.kind == FacilityLayout::RoomKind::Hall)
            {
                for (int x = room.min.x + 1; x < room.max.x; x += 2)
                {
                    for (int z = room.min.y + 1; z < room.max.y; z += 2)
                    {
                        placed.thing = FacilityLayout::Thing::Pillar;
                        placed.at = {static_cast<float>(x) + 1.0f, static_cast<float>(z) + 1.0f};
                        placed.size = {0.6f, 0.6f};
                        placed.height = FacilityLayout::kClearHeight + (room.tall ? FacilityLayout::kStorey : 0.0f);
                        placed.yaw = 0.0f;
                        // Not in the middle of the way in, where everybody arrives
                        const bool middle = entrance && glm::length(placed.at - glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f) < 1.0f;
                        // Nor in the ground kept clear for something
                        bool kept = false;
                        for (const glm::ivec2 c : {glm::ivec2(x, z), glm::ivec2(x + 1, z), glm::ivec2(x, z + 1), glm::ivec2(x + 1, z + 1)})
                        {
                            kept = kept || furnished.count({room.floor, c.x, c.y}) != 0;
                        }
                        if (!ByADoor(room.floor, {x, z}) && !middle && !kept)
                        {
                            plan.things.push_back(placed);
                        }
                    }
                }
            }
        }
        FitOut();
        // One ammunition crate a floor, and the keycard, when anything is locked
        const std::vector<bool> reach = plan.Reachable(false);
        const auto reachableRoom = [&](int floor, int& chosen)
        {
            for (int attempt = 0; attempt < 60; ++attempt)
            {
                const int r = random.Int(0, static_cast<int>(plan.rooms.size()) - 1);
                const FacilityLayout::Room& room = plan.rooms[static_cast<size_t>(r)];
                if ((floor < 0 || room.floor == floor) && reach[plan.Index(room.floor, room.min.x, room.min.y)])
                {
                    chosen = r;
                    return true;
                }
            }
            return false;
        };
        for (int f = 0; f < plan.floors; ++f)
        {
            int r = -1;
            glm::vec2 at;
            float yaw = 0.0f;
            if (reachableRoom(f, r) && AgainstWall(plan.rooms[static_cast<size_t>(r)], at, yaw))
            {
                FacilityLayout::Placed crate;
                crate.thing = FacilityLayout::Thing::AmmoCrate;
                crate.floor = f;
                crate.at = at;
                crate.yaw = yaw;
                plan.things.push_back(crate);
            }
        }
        if (std::any_of(plan.doors.begin(), plan.doors.end(), [](const FacilityLayout::Door& d) { return d.locked; }))
        {
            // Somewhere reachable without it, always
            FacilityLayout::Placed card;
            card.thing = FacilityLayout::Thing::Keycard;
            bool placed = false;
            const int first = random.Int(0, static_cast<int>(plan.rooms.size()) - 1);
            for (int pass = 0; pass < 2 && !placed; ++pass)
            {
                for (size_t i = 0; i < plan.rooms.size() && !placed; ++i)
                {
                    const FacilityLayout::Room& room = plan.rooms[(static_cast<size_t>(first) + i) % plan.rooms.size()];
                    if (!reach[plan.Index(room.floor, room.min.x, room.min.y)])
                    {
                        continue;
                    }
                    glm::vec2 at{0.0f};
                    float yaw = 0.0f;
                    if (pass == 0 && !AgainstWall(room, at, yaw))
                    {
                        continue;
                    }
                    if (pass == 1)
                    {
                        const glm::ivec2 middle = (room.min + room.max) / 2;
                        if (furnished.count({room.floor, middle.x, middle.y}) != 0 || ByADoor(room.floor, middle))
                        {
                            continue;
                        }
                        furnished.insert({room.floor, middle.x, middle.y});
                        at = glm::vec2(middle) + glm::vec2(0.5f);
                    }
                    card.floor = room.floor;
                    card.at = at;
                    card.yaw = yaw;
                    placed = true;
                }
            }
            if (placed)
            {
                plan.things.push_back(card);
            }
        }
    }
};

} // namespace

FacilityLayout::Cell FacilityLayout::At(int floor, int x, int z) const
{
    if (floor < 0 || floor >= floors || x < 0 || z < 0 || x >= width || z >= depth)
    {
        return Cell::Solid;
    }
    return cells[Index(floor, x, z)];
}

int FacilityLayout::RoomAt(int floor, int x, int z) const
{
    if (At(floor, x, z) != Cell::Room)
    {
        return -1;
    }
    return roomOf[Index(floor, x, z)];
}

int FacilityLayout::WellAt(int floor, int x, int z) const
{
    for (size_t w = 0; w < stairwells.size(); ++w)
    {
        const Stairwell& well = stairwells[w];
        if (floor >= well.floor && floor <= well.floor + well.levels && x >= well.min.x && x <= well.max.x && z >= well.min.y && z <= well.max.y)
        {
            return static_cast<int>(w);
        }
    }
    return -1;
}

bool FacilityLayout::Open(int floor, int x, int z) const
{
    const Cell cell = At(floor, x, z);
    return cell == Cell::Room || cell == Cell::Corridor || cell == Cell::Stair;
}

bool FacilityLayout::Concourse(int x, int z) const
{
    return !concourse.empty() && x >= 0 && z >= 0 && x < width && z < depth && concourse[static_cast<size_t>(z * width + x)] != 0;
}

bool FacilityLayout::OpenAbove(int floor, int x, int z) const
{
    return Concourse(x, z) && floor + 1 < floors && At(floor + 1, x, z) == Cell::Void;
}

bool FacilityLayout::Skylit(int x, int z) const
{
    return Concourse(x, z) && At(floors - 1, x, z) == Cell::Void;
}

std::vector<bool> FacilityLayout::Reachable(bool throughLocked) const
{
    std::vector<bool> reached(cells.size(), false);
    if (entranceRoom < 0)
    {
        return reached;
    }
    // The doorways, by the edge they are on
    std::map<std::tuple<int, int, int, int>, bool> doorways;
    for (const Door& door : doors)
    {
        doorways[{door.floor, door.cell.x, door.cell.y, door.side}] = door.locked;
    }
    const auto space = [&](int f, int x, int z)
    {
        const Cell cell = At(f, x, z);
        return cell == Cell::Room ? roomOf[Index(f, x, z)] : cell == Cell::Corridor ? -2 : cell == Cell::Stair ? roomOf[Index(f, x, z)] : -1;
    };
    const auto passable = [&](int f, glm::ivec2 a, glm::ivec2 b)
    {
        if (!Open(f, b.x, b.y) || ruin.Blocked(f, b.x, b.y))
        {
            return false;
        }
        if (space(f, a.x, a.y) == space(f, b.x, b.y))
        {
            return true;
        }
        const glm::ivec2 low = (b.x > a.x || b.y > a.y) ? a : b;
        const int side = b.x != a.x ? 0 : 1;
        const auto found = doorways.find({f, low.x, low.y, side});
        return found != doorways.end() && (throughLocked || !found->second);
    };
    const Room& start = rooms[static_cast<size_t>(entranceRoom)];
    std::queue<std::tuple<int, int, int>> open;
    open.push({start.floor, start.min.x, start.min.y});
    reached[Index(start.floor, start.min.x, start.min.y)] = true;
    while (!open.empty())
    {
        const auto [f, x, z] = open.front();
        open.pop();
        const glm::ivec2 steps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const glm::ivec2 step : steps)
        {
            const glm::ivec2 next{x + step.x, z + step.y};
            if (next.x < 0 || next.y < 0 || next.x >= width || next.y >= depth || reached[Index(f, next.x, next.y)])
            {
                continue;
            }
            if (passable(f, {x, z}, next))
            {
                reached[Index(f, next.x, next.y)] = true;
                open.push({f, next.x, next.y});
            }
        }
        // Up or down a stairwell
        if (At(f, x, z) == Cell::Stair)
        {
            for (const int other : {f - 1, f + 1})
            {
                if (other >= 0 && other < floors && At(other, x, z) == Cell::Stair &&
                    roomOf[Index(other, x, z)] == roomOf[Index(f, x, z)] && !reached[Index(other, x, z)])
                {
                    reached[Index(other, x, z)] = true;
                    open.push({other, x, z});
                }
            }
        }
    }
    return reached;
}

const char* FacilityLayout::PurposeName(Purpose purpose)
{
    switch (purpose)
    {
    case Purpose::None: return "room";
    case Purpose::Lobby: return "lobby";
    case Purpose::Office: return "office";
    case Purpose::Control: return "control room";
    case Purpose::Lab: return "lab";
    case Purpose::Quarters: return "quarters";
    case Purpose::Mess: return "mess";
    case Purpose::Kitchen: return "kitchen";
    case Purpose::Washroom: return "washroom";
    case Purpose::Medbay: return "medbay";
    case Purpose::Store: return "store";
    case Purpose::Workshop: return "workshop";
    case Purpose::Plant: return "plant room";
    case Purpose::Servers: return "server room";
    case Purpose::Warehouse: return "warehouse";
    case Purpose::DiveLocker: return "dive locker";
    case Purpose::Decompression: return "decompression";
    case Purpose::PumpRoom: return "pump room";
    case Purpose::WetLab: return "wet lab";
    case Purpose::Shop: return "store";
    case Purpose::Assembly: return "yard";
    }
    return "room";
}

glm::vec3 FacilityLayout::MirrorFace(Purpose purpose)
{
    switch (purpose)
    {
    case Purpose::Washroom: return {2.3f, 1.05f, 2.2f};
    case Purpose::DiveLocker: return {1.7f, 0.25f, 2.15f};
    default: return {0.9f, 0.2f, 2.05f};
    }
}

glm::vec3 FacilityLayout::FittingSize(Fitting kind)
{
    // Across, deep and high
    switch (kind)
    {
    case Fitting::Reception: return {2.4f, 1.8f, 1.1f};
    case Fitting::Seat: return {1.6f, 0.55f, 0.9f};
    case Fitting::PlantPot: return {0.6f, 0.6f, 1.1f};
    case Fitting::Noticeboard: return {1.4f, 0.06f, 2.0f};
    case Fitting::Desk: return {1.5f, 1.3f, 0.95f};
    case Fitting::Cabinet: return {0.9f, 0.6f, 1.9f};
    case Fitting::Console: return {1.8f, 1.4f, 1.15f};
    case Fitting::Wallscreen: return {2.2f, 0.08f, 2.4f};
    case Fitting::LabBench: return {2.2f, 0.8f, 1.1f};
    case Fitting::FumeHood: return {1.5f, 0.85f, 2.3f};
    case Fitting::Bed: return {0.95f, 2.05f, 0.75f};
    case Fitting::Bunk: return {0.95f, 2.05f, 1.8f};
    case Fitting::Table: return {1.8f, 2.0f, 0.76f};
    case Fitting::Counter: return {2.2f, 0.65f, 0.92f};
    case Fitting::Cooker: return {0.9f, 0.65f, 0.92f};
    case Fitting::Fridge: return {0.9f, 0.75f, 2.0f};
    case Fitting::Basin: return {0.7f, 0.5f, 2.0f};
    case Fitting::Toilet: return {1.0f, 1.5f, 2.0f};
    case Fitting::Shower: return {1.0f, 1.0f, 2.1f};
    case Fitting::MedBed: return {0.95f, 2.1f, 1.0f};
    case Fitting::Shelving: return {2.0f, 0.55f, 2.2f};
    case Fitting::Pallet: return {1.2f, 1.0f, 1.1f};
    case Fitting::Workbench: return {2.0f, 0.75f, 2.0f};
    case Fitting::Drum: return {0.6f, 0.6f, 0.9f};
    case Fitting::Generator: return {2.2f, 1.2f, 1.6f};
    case Fitting::Pump: return {1.2f, 0.8f, 1.0f};
    case Fitting::Rack: return {0.7f, 1.1f, 2.1f};
    case Fitting::Racking: return {2.2f, 1.1f, 2.6f};
    case Fitting::Mirror: return {2.3f, 0.04f, 2.2f}; // The biggest
    case Fitting::Terminal: return {1.6f, 0.8f, 0.92f};
    case Fitting::SuitRack: return {1.6f, 0.6f, 2.0f};
    case Fitting::Chamber: return {2.2f, 1.7f, 1.9f};
    case Fitting::Tank: return {1.8f, 0.8f, 1.45f};
    }
    return {1.0f, 1.0f, 1.0f};
}

int FacilityLayout::Height(int x, int z) const
{
    if (x < 0 || z < 0 || x >= width || z >= depth)
    {
        return 0;
    }
    return heights.empty() ? floors : heights[static_cast<size_t>(z * width + x)];
}

float FacilityLayout::BankAt(glm::vec2 at) const
{
    if (bank.side < 0)
    {
        return 0.0f;
    }
    const glm::vec2 min{origin.x, origin.z};
    const glm::vec2 max = min + glm::vec2(static_cast<float>(width), static_cast<float>(depth)) * kCell;
    // Not a wall well inside its outline
    const glm::vec2 in = glm::min(at - min, max - at);
    if (std::min(in.x, in.y) > 1.0f)
    {
        return 0.0f;
    }
    // How far forward of the wall it is banked against
    const float forward = bank.side == 0 ? at.x - min.x : bank.side == 1 ? max.x - at.x : bank.side == 2 ? at.y - min.y : max.y - at.y;
    if (forward <= bank.hold)
    {
        return bank.height;
    }
    return bank.height * std::max(0.0f, 1.0f - (forward - bank.hold) / std::max(bank.run, 0.1f));
}

std::vector<FacilityLayout::OuterWall> FacilityLayout::OuterWalls() const
{
    // Every edge between a part of it and something lower
    std::vector<OuterWall> walls;
    for (int side = 0; side < 4; ++side)
    {
        const glm::ivec2 out = side == 0 ? glm::ivec2(-1, 0) : side == 1 ? glm::ivec2(1, 0) : side == 2 ? glm::ivec2(0, -1) : glm::ivec2(0, 1);
        const bool alongX = side >= 2;
        const int lines = alongX ? depth : width;
        const int length = alongX ? width : depth;
        for (int k = 0; k < lines; ++k)
        {
            OuterWall run;
            bool open = false;
            for (int i = 0; i <= length; ++i)
            {
                const glm::ivec2 c = alongX ? glm::ivec2(i, k) : glm::ivec2(k, i);
                const int high = i < length ? Height(c.x, c.y) : 0;
                const int low = i < length ? Height(c.x + out.x, c.y + out.y) : 0;
                const bool wall = high > low;
                if (open && (!wall || low != run.low || high != run.high))
                {
                    run.to = i;
                    walls.push_back(run);
                    open = false;
                }
                if (wall && !open)
                {
                    run = {};
                    run.side = side;
                    run.line = side == 1 ? k + 1 : side == 3 ? k + 1 : k;
                    run.from = i;
                    run.low = low;
                    run.high = high;
                    open = true;
                }
            }
        }
    }
    return walls;
}

std::vector<FacilityLayout::OuterCorner> FacilityLayout::OuterCorners() const
{
    std::vector<OuterCorner> corners;
    for (int z = 0; z <= depth; ++z)
    {
        for (int x = 0; x <= width; ++x)
        {
            const glm::ivec2 quarter[] = {{-1, -1}, {0, -1}, {-1, 0}, {0, 0}};
            for (int q = 0; q < 4; ++q)
            {
                const int mine = Height(x + quarter[q].x, z + quarter[q].y);
                int others = 0;
                for (int r = 0; r < 4; ++r)
                {
                    if (r != q)
                    {
                        others = std::max(others, Height(x + quarter[r].x, z + quarter[r].y));
                    }
                }
                if (mine > others)
                {
                    OuterCorner corner;
                    corner.at = {x, z};
                    corner.out = {quarter[q].x == 0 ? -1 : 1, quarter[q].y == 0 ? -1 : 1};
                    corner.low = others;
                    corner.high = mine;
                    corners.push_back(corner);
                }
            }
        }
    }
    return corners;
}

FacilityLayout FacilityLayout::Generate(uint32_t seed, const Options& options)
{
    // Tried again, from the same seed and a counted attempt
    FacilityLayout best;
    for (uint32_t attempt = 0; attempt < 40; ++attempt)
    {
        FacilityLayout plan;
        plan.seed = seed;
        plan.origin = options.origin;
        plan.heavyDoors = options.program == Program::Industrial || options.program == Program::Depot;
        Planner planner{plan, Random((static_cast<uint64_t>(seed) << 8) ^ (attempt * 0x9E3779B9u) ^ 0xFAC11177ull)};
        plan.ground = std::max(options.basements, 0);
        plan.floors = options.frame ? options.frame->floors : planner.random.Int(options.minFloors, std::max(options.minFloors, options.maxFloors)) + plan.ground;
        plan.origin.y -= static_cast<float>(plan.ground) * kStorey;
        plan.outside.hull = options.frame != nullptr;
        plan.width = std::max(options.width, options.frame ? 0 : std::max(options.least, 7));
        plan.depth = std::max(options.depth, options.frame ? 0 : std::max(options.least, 7));
        plan.cells.assign(static_cast<size_t>(plan.floors * plan.width * plan.depth), Cell::Solid);
        plan.roomOf.assign(plan.cells.size(), -1);
        const bool house = options.house != House::None;
        if (options.frame)
        {
            planner.LayFrame(*options.frame);
        }
        else if (house)
        {
            planner.LayHouse(options);
        }
        else
        {
            planner.Shape(options.massing, options.ruined, options.sunken);
            planner.PlaceLift();
            planner.PlaceStairwells();
            planner.LayCorridors();
            planner.WidenCorridors();
            planner.FillRooms();
            planner.Furnish();
            planner.DoorRooms();
        }
        if (options.exits > 0 && !house && !options.frame)
        {
            planner.AddExits(options.exits, options.exitSide, options.exitAlong);
        }
        if (options.tunnelSide >= 0 && plan.ground > 0)
        {
            planner.AddExit(options.tunnelSide, true);
        }
        // A mine's way into the rock, out of its lowest floor
        if (options.cave && plan.ground > 0)
        {
            const int first = options.caveSide >= 0 ? options.caveSide : planner.random.Int(0, 3);
            for (int k = 0; k < (options.caveSide >= 0 ? 1 : 4); ++k)
            {
                if (planner.AddExit((first + k) % 4, false, true))
                {
                    break;
                }
            }
        }
        // Everything reachable from the way in, through every door
        const std::vector<bool> reach = plan.Reachable(true);
        bool whole = !plan.rooms.empty() && plan.entranceRoom >= 0;
        for (const Room& room : plan.rooms)
        {
            whole = whole && reach[plan.Index(room.floor, room.min.x, room.min.y)];
        }
        for (const Stairwell& well : plan.stairwells)
        {
            whole = whole && reach[plan.Index(well.floor, well.min.x, well.min.y)];
        }
        // Every floor up to the next by stairs or a ladder
        for (int f = 0; f + 1 < plan.floors; ++f)
        {
            whole = whole && std::any_of(plan.stairwells.begin(), plan.stairwells.end(), [&](const Stairwell& well)
                                         { return well.floor == f && well.way != Stairwell::Way::Lift; });
        }
        // Every way out, as many as were asked for, leads in
        whole = whole && (options.exits == 0 || !plan.exits.empty());
        whole = whole && (options.exitAlong < 0 || attempt >= 30 ||
                          (plan.exits.front().side == options.exitSide &&
                           (options.exitSide < 2 ? plan.exits.front().cell.y : plan.exits.front().cell.x) == options.exitAlong));
        for (const Exit& exit : plan.exits)
        {
            whole = whole && reach[plan.Index(plan.ground, exit.cell.x, exit.cell.y)];
        }
        // The way down to a passage, when one was asked for, leads in too
        whole = whole && (options.tunnelSide < 0 || plan.ground == 0 || !plan.tunnels.empty());
        for (const Exit& tunnel : plan.tunnels)
        {
            whole = whole && reach[plan.Index(plan.ground - 1, tunnel.cell.x, tunnel.cell.y)];
        }
        if (!whole)
        {
            best = std::move(plan);
            continue;
        }
        if (house)
        {
            planner.FinishHouse(options);
            return plan;
        }
        planner.LockSome();
        planner.ChooseLair();
        planner.DigDucts();
        planner.DropVents();
        planner.Light();
        planner.AssignPurposes(options.program);
        planner.HangDoors();
        if (options.moonPool)
        {
            planner.PlaceMoonPool();
        }
        planner.ChooseCleanRoom(options.program);
        if (options.program != FacilityLayout::Program::Subsea && !options.frame)
        {
            planner.AddBay(options.program); // None on the sea's floor
        }
        planner.PlaceBreaker();
        planner.GlazeRooms();
        planner.Fill();
        planner.Damage();
        // No window in a wall broken through, nor by a floor that fell
        std::erase_if(plan.windows, [&](const Window& window)
                      {
                          const glm::ivec2 other = window.cell + (window.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                          return std::any_of(plan.ruin.broken.begin(), plan.ruin.broken.end(), [&](const Ruin::Broken& wall)
                                             { return wall.floor == window.floor && wall.cell == window.cell && wall.side == window.side; }) ||
                                 std::any_of(plan.ruin.fallen.begin(), plan.ruin.fallen.end(), [&](const glm::ivec3& hole)
                                             { return hole.y == window.floor && (glm::ivec2(hole.x, hole.z) == window.cell || glm::ivec2(hole.x, hole.z) == other); });
                      });
        return plan;
    }
    return best;
}

} // namespace pred
