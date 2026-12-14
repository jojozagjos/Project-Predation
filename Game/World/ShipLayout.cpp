#include "Game/World/ShipLayout.h"

#include <glm/common.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace pred
{

namespace
{

// The bay's floor doors, the same in every ship (the shuttle is): the hole they hang open through.
constexpr float kBayDoorsHalf = 4.5f;
constexpr float kBayDoorsFront = 4.5f;
constexpr float kBayDoorsBack = 18.5f;

float Snap(float v)
{
    return std::round(v / ShipLayout::kCell) * ShipLayout::kCell;
}

glm::vec3 Snap(const glm::vec3& v)
{
    return {Snap(v.x), Snap(v.y), Snap(v.z)};
}

// A part's box square to the ship: turned a quarter about up, its sides swapped.
void Bounds(const ModelPart& part, glm::vec3& min, glm::vec3& max)
{
    glm::vec3 half = part.size * 0.5f;
    if (std::abs(glm::mat3(part.LocalMatrix())[0].z) > 0.7f)
    {
        std::swap(half.x, half.z);
    }
    min = part.position - half;
    max = part.position + half;
}

// How a part is turned about up (only that: a flight, a ladder), from where its own +z points.
float YawOf(const ModelPart& part)
{
    const glm::vec3 along = glm::mat3(part.LocalMatrix())[2];
    return std::atan2(along.x, along.z);
}

glm::quat Turn(const ModelPart& part)
{
    return glm::angleAxis(YawOf(part), glm::vec3(0.0f, 1.0f, 0.0f));
}

bool Starts(const std::string& name, const char* prefix)
{
    return name.rfind(prefix, 0) == 0;
}

struct Rect
{
    float x0, z0, x1, z1;
};

// A rectangle less the holes in it, as rectangles: for each hole, what is to either side of it the whole way along, and what is
// before and after it between those.
std::vector<Rect> Subtract(const Rect& whole, const std::vector<Rect>& holes)
{
    std::vector<Rect> pieces{whole};
    for (const Rect& hole : holes)
    {
        std::vector<Rect> next;
        for (const Rect& r : pieces)
        {
            if (hole.x1 <= r.x0 || hole.x0 >= r.x1 || hole.z1 <= r.z0 || hole.z0 >= r.z1)
            {
                next.push_back(r);
                continue;
            }
            const float hx0 = std::max(hole.x0, r.x0);
            const float hx1 = std::min(hole.x1, r.x1);
            if (hx0 > r.x0)
            {
                next.push_back({r.x0, r.z0, hx0, r.z1});
            }
            if (hx1 < r.x1)
            {
                next.push_back({hx1, r.z0, r.x1, r.z1});
            }
            if (hole.z0 > r.z0)
            {
                next.push_back({hx0, r.z0, hx1, hole.z0});
            }
            if (hole.z1 < r.z1)
            {
                next.push_back({hx0, hole.z1, hx1, r.z1});
            }
        }
        pieces = std::move(next);
    }
    pieces.erase(std::remove_if(pieces.begin(), pieces.end(), [](const Rect& r) { return r.x1 - r.x0 < 0.005f || r.z1 - r.z0 < 0.005f; }), pieces.end());
    return pieces;
}

} // namespace

int ShipLayout::DeckOf(float y)
{
    return std::clamp(static_cast<int>(std::floor((y + 0.05f) / kDeckStep)), 0, kMaxDecks - 1);
}

ShipLayout ShipLayout::Read(const ModelAsset& interior)
{
    ShipLayout layout;
    for (const ModelPart& part : interior.parts)
    {
        if (part.shape != PartShape::Box)
        {
            continue;
        }
        glm::vec3 min;
        glm::vec3 max;
        Bounds(part, min, max);
        const std::string& name = part.name;
        if (Starts(name, "room_"))
        {
            Room room;
            room.name = name.substr(5);
            room.min = Snap(min);
            room.max = Snap(max);
            room.bay = room.name.rfind("bay", 0) == 0;
            room.low = DeckOf(room.min.y + 0.1f);
            room.high = DeckOf(room.max.y - 0.1f);
            layout.rooms.push_back(room);
        }
        else if (Starts(name, "door_") || Starts(name, "window_") || Starts(name, "well_"))
        {
            Box box{name, Snap(min), Snap(max)};
            (Starts(name, "door_") ? layout.doors : Starts(name, "window_") ? layout.windows : layout.wells).push_back(box);
        }
        else if (Starts(name, "ramp_") || Starts(name, "foldstair_") || Starts(name, "levelstair_") || Starts(name, "gangway_"))
        {
            const glm::quat turn = Turn(part);
            Ramp ramp;
            ramp.style = Starts(name, "foldstair_")   ? Ramp::Style::Fold
                         : Starts(name, "levelstair_") ? Ramp::Style::Level
                         : Starts(name, "gangway_")   ? Ramp::Style::Gangway
                                                      : Ramp::Style::Ramp;
            ramp.min = Snap(min);
            ramp.max = Snap(max);
            ramp.down = turn * glm::vec3(0.0f, 0.0f, 1.0f);
            ramp.width = part.size.x;
            ramp.length = part.size.z;
            ramp.hinge = part.position + turn * glm::vec3(0.0f, part.size.y * 0.5f, -part.size.z * 0.5f);
            layout.ramps.push_back(ramp);
        }
        else if (Starts(name, "shaft_"))
        {
            // Its shaft a room of its own, through every deck it reaches; a doorway out of it on each, the lift's doors' size.
            const glm::quat turn = Turn(part);
            Room room;
            room.name = name;
            room.min = Snap(min);
            room.max = Snap(max);
            room.low = DeckOf(room.min.y + 0.1f);
            room.high = DeckOf(room.max.y - 0.1f);
            layout.rooms.push_back(room);
            Shaft shaft;
            shaft.centre = {part.position.x, room.min.y, part.position.z};
            shaft.out = turn * glm::vec3(0.0f, 0.0f, 1.0f);
            shaft.low = room.low;
            shaft.high = room.high;
            layout.shafts.push_back(shaft);
            const glm::vec3 side = turn * glm::vec3(1.0f, 0.0f, 0.0f);
            for (int deck = room.low; deck <= room.high; ++deck)
            {
                const glm::vec3 door = shaft.centre + shaft.out * (kShaftHalf + kWall * 0.5f) + glm::vec3(0.0f, DeckFloor(deck) - room.min.y, 0.0f);
                const glm::vec3 half = glm::abs(side) * 0.6f + glm::abs(shaft.out) * (kWall * 0.5f + 0.02f);
                layout.doors.push_back({name + "_door", Snap(door - glm::vec3(half.x, 0.0f, half.z)), Snap(door + glm::vec3(half.x, 2.25f, half.z))});
            }
        }
        else if (Starts(name, "stairs_"))
        {
            const glm::quat turn = Turn(part);
            Flight flight;
            flight.width = part.size.x;
            flight.rise = part.size.y;
            flight.yaw = YawOf(part);
            flight.steps = std::max(1, static_cast<int>(std::lround(flight.rise / 0.2f)));
            flight.run = part.size.z;
            flight.foot = part.position - turn * glm::vec3(0.0f, flight.rise * 0.5f, flight.run * 0.5f);
            layout.flights.push_back(flight);
        }
        else if (Starts(name, "ladder_"))
        {
            const glm::quat turn = Turn(part);
            Ladder ladder;
            ladder.foot = part.position + turn * glm::vec3(0.0f, -part.size.y * 0.5f, -part.size.z * 0.5f);
            ladder.out = turn * glm::vec3(0.0f, 0.0f, 1.0f);
            ladder.height = part.size.y;
            ladder.width = part.size.x;
            ladder.topInFront = true;
            ladder.topOut = 0.8f;
            layout.ladders.push_back(ladder);
        }
    }
    std::map<int, glm::vec2> legs;
    for (const ModelSocket& socket : interior.sockets)
    {
        if (Starts(socket.name, "leg_") && socket.name.size() == 5)
        {
            const int leg = socket.name[4] - '0';
            if (leg >= 0 && leg < kMaxLegs)
            {
                legs[leg] = {socket.position.x, socket.position.z};
            }
        }
    }
    for (const auto& [leg, at] : legs)
    {
        layout.legs.push_back(at);
    }
    // Stouter gear the longer she is: the starter's 48 m stands on the starter's legs.
    float front = 0.0f;
    float back = 0.0f;
    for (const Room& room : layout.rooms)
    {
        front = std::min(front, room.min.z);
        back = std::max(back, room.max.z);
    }
    layout.gearScale = std::clamp((back - front) / 48.0f, 1.0f, 2.2f);
    return layout;
}

std::vector<ShipLayout::Wall> ShipLayout::Walls() const
{
    std::vector<Wall> walls;
    for (int deck = 0; deck < kMaxDecks; ++deck)
    {
        std::vector<const Room*> here;
        glm::vec2 lo{1e9f};
        glm::vec2 hi{-1e9f};
        for (const Room& room : rooms)
        {
            if (room.low <= deck && room.high >= deck)
            {
                here.push_back(&room);
                lo = glm::min(lo, glm::vec2(room.min.x, room.min.z));
                hi = glm::max(hi, glm::vec2(room.max.x, room.max.z));
            }
        }
        if (here.empty())
        {
            continue;
        }
        // From under its floor (the first deck's floor is half a metre thick) to under the next one's.
        const float y0 = deck == 0 ? -0.5f : DeckFloor(deck) - 0.02f;
        const float y1 = DeckFloor(deck + 1) - 0.02f;
        // The deck on a grid: what is in a room, and what is within a wall's thickness of one and so wall.
        lo -= glm::vec2(kWall + kCell);
        hi += glm::vec2(kWall + kCell);
        const int nx = static_cast<int>(std::ceil((hi.x - lo.x) / kCell));
        const int nz = static_cast<int>(std::ceil((hi.y - lo.y) / kCell));
        const auto at = [&](int i, int j) { return static_cast<size_t>(j) * static_cast<size_t>(nx) + static_cast<size_t>(i); };
        const auto centre = [&](int i, int j) { return glm::vec2(lo.x + (static_cast<float>(i) + 0.5f) * kCell, lo.y + (static_cast<float>(j) + 0.5f) * kCell); };
        // 0 nothing, 1 a room, 2 wall, 3 the bay's wall.
        std::vector<uint8_t> cell(static_cast<size_t>(nx) * static_cast<size_t>(nz), 0);
        const auto span = [&](float a, float origin) { return static_cast<int>(std::floor((a - origin) / kCell)); };
        for (const Room* room : here)
        {
            for (int j = std::max(0, span(room->min.z, lo.y)); j <= std::min(nz - 1, span(room->max.z, lo.y)); ++j)
            {
                for (int i = std::max(0, span(room->min.x, lo.x)); i <= std::min(nx - 1, span(room->max.x, lo.x)); ++i)
                {
                    const glm::vec2 c = centre(i, j);
                    if (c.x > room->min.x && c.x < room->max.x && c.y > room->min.z && c.y < room->max.z)
                    {
                        cell[at(i, j)] = 1;
                    }
                }
            }
        }
        for (const Room* room : here)
        {
            for (int j = std::max(0, span(room->min.z - kWall, lo.y)); j <= std::min(nz - 1, span(room->max.z + kWall, lo.y)); ++j)
            {
                for (int i = std::max(0, span(room->min.x - kWall, lo.x)); i <= std::min(nx - 1, span(room->max.x + kWall, lo.x)); ++i)
                {
                    const glm::vec2 c = centre(i, j);
                    uint8_t& v = cell[at(i, j)];
                    if (v != 1 && c.x > room->min.x - kWall && c.x < room->max.x + kWall && c.y > room->min.z - kWall && c.y < room->max.z + kWall)
                    {
                        v = room->bay ? 3 : std::max<uint8_t>(v, 2);
                    }
                }
            }
        }
        // Each wall cell's kind: the wall's, and the gap through it (a doorway, a window) if there is one, in millimetres.
        std::map<std::tuple<int, int, int>, int> kinds;
        std::vector<std::tuple<int, int, int>> kindOf;
        std::vector<int> key(cell.size(), -1);
        for (int j = 0; j < nz; ++j)
        {
            for (int i = 0; i < nx; ++i)
            {
                const uint8_t v = cell[at(i, j)];
                if (v < 2)
                {
                    continue;
                }
                const glm::vec2 c = centre(i, j);
                int gapLow = 0;
                int gapHigh = 0;
                for (const std::vector<Box>* cuts : {&doors, &windows})
                {
                    for (const Box& cut : *cuts)
                    {
                        if (c.x > cut.min.x && c.x < cut.max.x && c.y > cut.min.z && c.y < cut.max.z && cut.max.y > y0 && cut.min.y < y1)
                        {
                            gapLow = static_cast<int>(std::lround(std::max(cut.min.y, y0) * 1000.0f));
                            gapHigh = static_cast<int>(std::lround(std::min(cut.max.y, y1) * 1000.0f));
                        }
                    }
                }
                const std::tuple<int, int, int> kind{v, gapLow, gapHigh};
                const auto found = kinds.find(kind);
                if (found == kinds.end())
                {
                    kinds[kind] = static_cast<int>(kindOf.size());
                    key[at(i, j)] = static_cast<int>(kindOf.size());
                    kindOf.push_back(kind);
                }
                else
                {
                    key[at(i, j)] = found->second;
                }
            }
        }
        // Gathered into as few boxes as will do: along x as far as the same kind goes, then on along z while each row is the same.
        std::vector<uint8_t> used(cell.size(), 0);
        for (int j = 0; j < nz; ++j)
        {
            for (int i = 0; i < nx; ++i)
            {
                const int k = key[at(i, j)];
                if (k < 0 || used[at(i, j)])
                {
                    continue;
                }
                int i1 = i;
                while (i1 + 1 < nx && key[at(i1 + 1, j)] == k && !used[at(i1 + 1, j)])
                {
                    ++i1;
                }
                int j1 = j;
                for (;;)
                {
                    if (j1 + 1 >= nz)
                    {
                        break;
                    }
                    bool same = true;
                    for (int ii = i; ii <= i1 && same; ++ii)
                    {
                        same = key[at(ii, j1 + 1)] == k && !used[at(ii, j1 + 1)];
                    }
                    if (!same)
                    {
                        break;
                    }
                    ++j1;
                }
                for (int jj = j; jj <= j1; ++jj)
                {
                    for (int ii = i; ii <= i1; ++ii)
                    {
                        used[at(ii, jj)] = 1;
                    }
                }
                const auto [v, gapLow, gapHigh] = kindOf[static_cast<size_t>(k)];
                const float x0 = lo.x + static_cast<float>(i) * kCell;
                const float x1 = lo.x + static_cast<float>(i1 + 1) * kCell;
                const float z0 = lo.y + static_cast<float>(j) * kCell;
                const float z1 = lo.y + static_cast<float>(j1 + 1) * kCell;
                const bool bay = v == 3;
                if (gapHigh <= gapLow)
                {
                    walls.push_back({{x0, y0, z0}, {x1, y1, z1}, bay});
                    continue;
                }
                const float g0 = static_cast<float>(gapLow) / 1000.0f;
                const float g1 = static_cast<float>(gapHigh) / 1000.0f;
                if (g0 - y0 > 0.005f)
                {
                    walls.push_back({{x0, y0, z0}, {x1, g0, z1}, bay});
                }
                if (y1 - g1 > 0.005f)
                {
                    walls.push_back({{x0, g1, z0}, {x1, y1, z1}, bay});
                }
            }
        }
    }
    return walls;
}

std::vector<ShipLayout::Slab> ShipLayout::Slabs() const
{
    std::vector<Slab> slabs;
    for (const Room& room : rooms)
    {
        const Rect whole{room.min.x, room.min.z, room.max.x, room.max.z};
        const auto holes = [&](float y0, float y1, bool floor)
        {
            std::vector<Rect> out;
            for (const Box& well : wells)
            {
                if (well.max.y > y0 && well.min.y < y1)
                {
                    out.push_back({well.min.x, well.min.z, well.max.x, well.max.z});
                }
            }
            for (const Ramp& ramp : ramps)
            {
                if (floor && ramp.max.y > y0 && ramp.min.y < y1)
                {
                    out.push_back({ramp.min.x, ramp.min.z, ramp.max.x, ramp.max.z});
                }
            }
            if (floor && room.bay)
            {
                out.push_back({-kBayDoorsHalf, kBayDoorsFront, kBayDoorsHalf, kBayDoorsBack});
            }
            return out;
        };
        // Its floor: the first deck's half a metre thick, the others' a plate on the ceiling under them.
        const float floorTop = room.min.y;
        const float floorBottom = room.low == 0 ? -0.5f : floorTop - 0.02f;
        for (const Rect& r : Subtract(whole, holes(floorBottom - 0.01f, floorTop + 0.01f, true)))
        {
            slabs.push_back({{r.x0, floorBottom, r.z0}, {r.x1, floorTop, r.z1}, true, room.bay});
        }
        // Its ceiling, up to under the floor over it.
        const float ceiling = room.max.y;
        const float over = DeckFloor(room.high + 1) - 0.02f;
        if (over - ceiling > 0.005f)
        {
            for (const Rect& r : Subtract(whole, holes(ceiling - 0.01f, over + 0.01f, false)))
            {
                slabs.push_back({{r.x0, ceiling, r.z0}, {r.x1, over, r.z1}, false, room.bay});
            }
        }
    }
    return slabs;
}

bool ShipLayout::Inside(const glm::vec3& point) const
{
    for (const Room& room : rooms)
    {
        if (point.x >= room.min.x && point.x <= room.max.x && point.z >= room.min.z && point.z <= room.max.z && point.y >= room.min.y - 0.6f &&
            point.y <= room.max.y)
        {
            return true;
        }
    }
    return false;
}

std::vector<glm::vec4> ShipLayout::Plan(int deck) const
{
    std::vector<glm::vec4> plan;
    for (const Room& room : rooms)
    {
        if (room.low <= deck && room.high >= deck)
        {
            plan.push_back({room.min.x, room.min.z, room.max.x, room.max.z});
        }
    }
    return plan;
}

const ShipLayout::Room* ShipLayout::RoomAt(const glm::vec3& point) const
{
    const Room* best = nullptr;
    float smallest = 1e9f;
    for (const Room& room : rooms)
    {
        if (point.x >= room.min.x && point.x <= room.max.x && point.z >= room.min.z && point.z <= room.max.z && point.y >= room.min.y - 0.05f &&
            point.y <= room.max.y + 0.05f)
        {
            const glm::vec3 size = room.max - room.min;
            const float volume = size.x * size.y * size.z;
            if (volume < smallest)
            {
                smallest = volume;
                best = &room;
            }
        }
    }
    return best;
}

} // namespace pred
