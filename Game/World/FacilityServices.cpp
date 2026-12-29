#include "Game/World/FacilityServices.h"

#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <vector>

namespace pred
{
namespace FacilityServices
{
namespace
{
using Kind = FacilityMap::Piece::Kind;
using Form = FacilityMap::Dressing::Form;
using Cell = FacilityLayout::Cell;
constexpr float kCell = FacilityLayout::kCell;
constexpr float kHalfWall = FacilitySpec::kHalfWall;
constexpr float kClear = FacilityLayout::kClearHeight;
// What runs under a ceiling keeps above the tallest doorway there is, a stairwell's arch
constexpr float kOver = 2.74f;

struct Fitter
{
    const FacilityLayout& layout;
    FacilityMap::Blueprint& out;

    glm::vec3 World(int floor, glm::vec2 cells) const { return FacilityMap::ToWorld(layout, floor, cells); }

    // A box between two corners in the world
    void Box(Kind kind, const glm::vec3& a, const glm::vec3& b)
    {
        FacilityMap::Dressing box;
        box.kind = kind;
        box.centre = (a + b) * 0.5f;
        box.size = glm::abs(b - a);
        out.furnishing.push_back(box);
    }
    // A rod lying along x (or z), its middle at `at`
    void Rod(Kind kind, const glm::vec3& at, float across, float length, bool alongX)
    {
        FacilityMap::Dressing rod;
        rod.form = Form::Cylinder;
        rod.kind = kind;
        rod.centre = at;
        rod.size = {across, length, across};
        rod.rotation = glm::angleAxis(glm::half_pi<float>(), alongX ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f));
        out.furnishing.push_back(rod);
    }

    bool Corridor(int f, glm::ivec2 c) const
    {
        return c.x >= 0 && c.y >= 0 && c.x < layout.width && c.y < layout.depth && layout.At(f, c.x, c.y) == Cell::Corridor && !layout.Concourse(c.x, c.y);
    }

    // The four ways out of a cell, as the bits of a cell's links
    static constexpr glm::ivec2 kSteps[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

    static int Count(uint8_t links)
    {
        return (links & 1) + ((links >> 1) & 1) + ((links >> 2) & 1) + ((links >> 3) & 1);
    }

    // The line the services take through a floor's corridors
    std::vector<uint8_t> Line(int f) const
    {
        const auto index = [&](glm::ivec2 c) { return static_cast<size_t>(c.y * layout.width + c.x); };
        const auto open = [&](glm::ivec2 c) { return Corridor(f, c); };
        const auto wide = [&](glm::ivec2 c)
        {
            for (int dz = -1; dz <= 0; ++dz)
            {
                for (int dx = -1; dx <= 0; ++dx)
                {
                    const glm::ivec2 o = c + glm::ivec2(dx, dz);
                    if (open(o) && open(o + glm::ivec2(1, 0)) && open(o + glm::ivec2(0, 1)) && open(o + glm::ivec2(1, 1)))
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        std::vector<uint8_t> links(static_cast<size_t>(layout.width * layout.depth), 0);
        std::vector<int> turns(links.size(), std::numeric_limits<int>::max());
        std::vector<int> came(links.size(), -1);
        // Grown from a dead end where its corridors have one
        std::vector<glm::ivec2> starts;
        for (const bool dead : {true, false})
        {
            for (int z = 0; z < layout.depth; ++z)
            {
                for (int x = 0; x < layout.width; ++x)
                {
                    const glm::ivec2 c{x, z};
                    int ways = 0;
                    for (const glm::ivec2 step : kSteps)
                    {
                        ways += open(c + step) ? 1 : 0;
                    }
                    if (open(c) && (ways == 1) == dead)
                    {
                        starts.push_back(c);
                    }
                }
            }
        }
        for (const glm::ivec2 start : starts)
        {
            if (turns[index(start)] != std::numeric_limits<int>::max())
            {
                continue;
            }
            turns[index(start)] = 0;
            std::deque<glm::ivec2> queue{start};
            while (!queue.empty())
            {
                const glm::ivec2 c = queue.front();
                queue.pop_front();
                for (int i = 0; i < 4; ++i)
                {
                    const glm::ivec2 n = c + kSteps[i];
                    if (!open(n))
                    {
                        continue;
                    }
                    const int turn = came[index(c)] < 0 || came[index(c)] == i ? 0 : 1;
                    if (turns[index(c)] + turn < turns[index(n)])
                    {
                        turns[index(n)] = turns[index(c)] + turn;
                        came[index(n)] = i;
                        turn == 0 ? queue.push_front(n) : queue.push_back(n);
                    }
                }
            }
        }
        for (int z = 0; z < layout.depth; ++z)
        {
            for (int x = 0; x < layout.width; ++x)
            {
                const glm::ivec2 c{x, z};
                const int i = came[index(c)];
                if (open(c) && i >= 0)
                {
                    links[index(c)] |= static_cast<uint8_t>(1 << (i ^ 1));
                    links[index(c - kSteps[i])] |= static_cast<uint8_t>(1 << i);
                }
            }
        }
        for (bool cut = true; cut;)
        {
            cut = false;
            for (int z = 0; z < layout.depth; ++z)
            {
                for (int x = 0; x < layout.width; ++x)
                {
                    const glm::ivec2 c{x, z};
                    const uint8_t here = links[index(c)];
                    if (Count(here) == 1 && wide(c))
                    {
                        const int i = here & 1 ? 0 : here & 2 ? 1 : here & 4 ? 2 : 3;
                        links[index(c)] = 0;
                        links[index(c + kSteps[i])] &= static_cast<uint8_t>(~(1 << (i ^ 1)));
                        cut = true;
                    }
                }
            }
        }
        // Run on: from every end with more corridor ahead of it
        for (int z = 0; z < layout.depth; ++z)
        {
            for (int x = 0; x < layout.width; ++x)
            {
                glm::ivec2 c{x, z};
                const uint8_t here = links[index(c)];
                if (!open(c) || Count(here) != 1)
                {
                    continue;
                }
                const int ahead = (here & 1 ? 0 : here & 2 ? 1 : here & 4 ? 2 : 3) ^ 1;
                for (glm::ivec2 n = c + kSteps[ahead]; open(n); c = n, n += kSteps[ahead])
                {
                    const bool joined = links[index(n)] != 0;
                    links[index(c)] |= static_cast<uint8_t>(1 << ahead);
                    links[index(n)] |= static_cast<uint8_t>(1 << (ahead ^ 1));
                    if (joined)
                    {
                        break;
                    }
                }
            }
        }
        return links;
    }

    // What hangs in the stack
    struct Layer
    {
        Kind kind;
        float thick;
        float height;
        float bend;
    };
    static constexpr float kAside = 0.9f;
    static constexpr float kTrayHalf = 0.15f;
    static constexpr float kTray = 2.885f; // the tray's floor
    static constexpr Layer kLayers[] = {{Kind::DarkPlastic, 0.07f, kTray + 0.047f, 0.18f}, {Kind::Duct, 0.1f, 2.8f, 0.25f}, {Kind::Paint, 0.06f, 2.69f, 0.2f}};

    // A trapeze holding the stack up where it runs along `along`
    void Trapeze(const glm::vec3& at, const glm::vec3& along)
    {
        constexpr float kChannel = 0.015f;
        const glm::vec3 across{along.z, 0.0f, -along.x};
        const float lowest = kLayers[2].height - kLayers[2].thick * 0.5f;
        for (const float s : {-1.0f, 1.0f})
        {
            const glm::vec3 rod = at + across * (s * 0.18f);
            Box(Kind::DarkSteel, rod + glm::vec3(-0.008f, lowest - kChannel * 0.5f, -0.008f), rod + glm::vec3(0.008f, kClear, 0.008f));
        }
        for (const float top : {kTray, kLayers[1].height - kLayers[1].thick * 0.5f, lowest})
        {
            Box(Kind::DarkSteel, at - across * 0.2f - along * 0.02f + glm::vec3(0.0f, top - kChannel, 0.0f), at + across * 0.2f + along * 0.02f + glm::vec3(0.0f, top, 0.0f));
        }
    }

    // Along every corridor, under its ceiling, a stack of services
    void Corridors()
    {
        struct Way
        {
            glm::vec3 to;
            bool wall;
        };
        for (int f = 0; f < layout.floors; ++f)
        {
            const std::vector<uint8_t> links = Line(f);
            for (int z = 0; z < layout.depth; ++z)
            {
                for (int x = 0; x < layout.width; ++x)
                {
                    const uint8_t here = links[static_cast<size_t>(z * layout.width + x)];
                    if (!Corridor(f, {x, z}) || here == 0)
                    {
                        continue;
                    }
                    std::vector<Way> ways;
                    for (int i = 0; i < 4; ++i)
                    {
                        if (here & (1 << i))
                        {
                            ways.push_back({glm::vec3(static_cast<float>(kSteps[i].x), 0.0f, static_cast<float>(kSteps[i].y)), false});
                        }
                    }
                    if (ways.size() == 1)
                    {
                        ways.push_back({-ways[0].to, true});
                    }
                    const glm::vec3 floor = World(f, {static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f});
                    const glm::vec3 node = floor + glm::vec3(kAside, 0.0f, kAside);
                    const bool straight = ways.size() == 2 && glm::dot(ways[0].to, ways[1].to) < -0.5f;
                    const bool corner = ways.size() == 2 && !straight;
                    // How far each way goes from the node
                    const auto reach = [&](const Way& way) { return kCell * 0.5f - (way.wall ? kHalfWall : 0.0f) - kAside * (way.to.x + way.to.z); };
                    const auto both = [&](const glm::vec3& axis)
                    {
                        return std::count_if(ways.begin(), ways.end(), [&](const Way& w) { return std::abs(glm::dot(w.to, axis)) > 0.5f; }) == 2;
                    };
                    const glm::vec3 main = both(glm::vec3(1.0f, 0.0f, 0.0f)) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);

                    // Held up: on a straight run over the node
                    if (straight)
                    {
                        Trapeze(node, glm::abs(ways[0].to));
                    }
                    else
                    {
                        for (const Way& way : ways)
                        {
                            if ((corner || std::abs(glm::dot(way.to, main)) > 0.5f) && reach(way) >= 0.6f)
                            {
                                Trapeze(node + way.to * 0.45f, glm::abs(way.to));
                            }
                        }
                    }

                    // The tray: along each way from the node
                    const float trayFrom = straight ? 0.0f : kTrayHalf;
                    for (const Way& way : ways)
                    {
                        const glm::vec3 side{way.to.z, 0.0f, -way.to.x};
                        const glm::vec3 from = node + way.to * trayFrom;
                        const float length = reach(way) - trayFrom;
                        if (length <= 0.001f)
                        {
                            continue;
                        }
                        const glm::vec3 mid = from + way.to * (length * 0.5f);
                        const glm::vec3 halfAlong = way.to * (length * 0.5f);
                        Box(Kind::Steel, mid - halfAlong - side * kTrayHalf + glm::vec3(0.0f, kTray, 0.0f),
                            mid + halfAlong + side * kTrayHalf + glm::vec3(0.0f, kTray + 0.012f, 0.0f));
                        for (const float s : {-1.0f, 1.0f})
                        {
                            Box(Kind::Steel, mid - halfAlong + side * (s * kTrayHalf) + glm::vec3(0.0f, kTray + 0.012f, 0.0f),
                                mid + halfAlong + side * (s * (kTrayHalf - 0.012f)) + glm::vec3(0.0f, kTray + 0.06f, 0.0f));
                        }
                        // Into the wall
                        if (way.wall)
                        {
                            const glm::vec3 face = node + way.to * reach(way);
                            const float low = kLayers[2].height - kLayers[2].thick * 0.5f - 0.04f;
                            Box(Kind::DarkSteel, face + way.to * 0.01f - side * 0.22f + glm::vec3(0.0f, low, 0.0f),
                                face - way.to * 0.012f + side * 0.22f + glm::vec3(0.0f, kTray + 0.1f, 0.0f));
                        }
                    }
                    if (!straight)
                    {
                        Box(Kind::Steel, node + glm::vec3(-kTrayHalf, kTray, -kTrayHalf), node + glm::vec3(kTrayHalf, kTray + 0.012f, kTrayHalf));
                    }

                    // The pipes and the cable bundle
                    for (const Layer& layer : kLayers)
                    {
                        const glm::vec3 at = node + glm::vec3(0.0f, layer.height, 0.0f);
                        if (corner)
                        {
                            glm::vec3 enter = ways[0].to;
                            glm::vec3 leave = ways[1].to;
                            if (glm::length(leave - glm::vec3(enter.z, 0.0f, -enter.x)) > 0.1f)
                            {
                                std::swap(enter, leave);
                            }
                            FacilityMap::Dressing bend;
                            bend.form = Form::Bend;
                            bend.kind = layer.kind;
                            bend.centre = at;
                            bend.size = {layer.bend, layer.thick, layer.thick};
                            bend.rotation = glm::angleAxis(std::atan2(enter.z, -enter.x), glm::vec3(0.0f, 1.0f, 0.0f));
                            out.furnishing.push_back(bend);
                        }
                        for (const Way& way : ways)
                        {
                            const bool through = !corner && std::abs(glm::dot(way.to, main)) > 0.5f;
                            const float start = corner ? layer.bend : ways.size() > 2 && !through ? layer.thick * 0.5f : 0.0f;
                            const float length = reach(way) - start;
                            if (length > 0.001f)
                            {
                                Rod(layer.kind, at + way.to * (start + length * 0.5f), layer.thick, length, std::abs(way.to.x) > 0.5f);
                            }
                            // Where a branch meets the through run
                            if (ways.size() > 2 && !through)
                            {
                                Rod(Kind::DarkSteel, at + way.to * (layer.thick * 0.5f + 0.03f), layer.thick * 1.35f, 0.06f, std::abs(way.to.x) > 0.5f);
                            }
                        }
                    }
                }
            }
        }
    }

    // Where the beams of a room where work is done go over it, in cells along its longer way
    std::vector<float> Beams(const FacilityLayout::Room& room) const
    {
        using P = FacilityLayout::Purpose;
        const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
        const int length = std::max(size.x, size.y);
        const bool work = room.purpose == P::Store || room.purpose == P::Workshop || room.purpose == P::Warehouse || room.purpose == P::PumpRoom || room.purpose == P::Servers;
        std::vector<float> lines;
        if (work && !room.tall && !layout.outside.outpost && length >= 3)
        {
            const int bays = std::max(2, length / 2);
            for (int i = 1; i < bays; ++i)
            {
                lines.push_back(std::round(static_cast<float>(i * length) / static_cast<float>(bays)));
            }
        }
        return lines;
    }

    void Rooms()
    {
        for (const FacilityLayout::Room& room : layout.rooms)
        {
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            glm::vec2 spot = glm::vec2(room.min) + glm::vec2(0.5f);
            float clearest = -1.0f;
            const std::vector<float> beams = Beams(room);
            for (int i = 1; i < size.x * 2; ++i)
            {
                for (int k = 1; k < size.y * 2; ++k)
                {
                    const glm::vec2 here = glm::vec2(room.min) + glm::vec2(static_cast<float>(i), static_cast<float>(k)) * 0.5f;
                    const float down = static_cast<float>(size.x >= size.y ? i : k) * 0.5f;
                    if (std::any_of(beams.begin(), beams.end(), [&](float line) { return std::abs(line - down) < 0.3f; }))
                    {
                        continue;
                    }
                    float nearest = 1.0e9f;
                    for (const FacilityLayout::Lamp& lamp : layout.lamps)
                    {
                        if (lamp.floor == room.floor && layout.RoomAt(lamp.floor, static_cast<int>(lamp.at.x), static_cast<int>(lamp.at.y)) >= 0 &&
                            lamp.at.x >= static_cast<float>(room.min.x) && lamp.at.x <= static_cast<float>(room.max.x + 1) &&
                            lamp.at.y >= static_cast<float>(room.min.y) && lamp.at.y <= static_cast<float>(room.max.y + 1))
                        {
                            nearest = std::min(nearest, glm::length(here - lamp.at));
                        }
                    }
                    if (nearest > clearest)
                    {
                        clearest = nearest;
                        spot = here;
                    }
                }
            }
            const glm::vec3 at = World(room.floor, spot) + glm::vec3(0.0f, kClear + (room.tall ? FacilityLayout::kStorey : 0.0f), 0.0f);
            Box(Kind::Steel, at - glm::vec3(0.3f, 0.025f, 0.3f), at + glm::vec3(0.3f, 0.0f, 0.3f));
            for (int s = 0; s < 4; ++s)
            {
                const float u = -0.21f + 0.14f * static_cast<float>(s);
                Box(Kind::DarkSteel, at + glm::vec3(u - 0.04f, -0.03f, -0.24f), at + glm::vec3(u + 0.04f, -0.025f, 0.24f));
            }
            // A plant room's big pipes, along its longer way
            if (room.purpose != FacilityLayout::Purpose::Plant)
            {
                continue;
            }
            const bool alongX = size.x >= size.y;
            const glm::vec3 lo = World(room.floor, glm::vec2(room.min));
            const glm::vec3 hi = World(room.floor, glm::vec2(room.max + glm::ivec2(1)));
            const float length = (alongX ? hi.x - lo.x : hi.z - lo.z) - 2.0f * kHalfWall;
            const float up = room.tall ? FacilityLayout::kStorey : 0.0f;
            for (const float offset : {0.7f, 1.2f})
            {
                const glm::vec3 middle = alongX ? glm::vec3((lo.x + hi.x) * 0.5f, lo.y + up + kOver - 0.1f, lo.z + kHalfWall + offset)
                                                : glm::vec3(lo.x + kHalfWall + offset, lo.y + up + kOver - 0.1f, (lo.z + hi.z) * 0.5f);
                Rod(offset < 1.0f ? Kind::Paint : Kind::Duct, middle, 0.3f, length, alongX);
                for (float t = -length * 0.5f + 1.0f; t < length * 0.5f; t += kCell)
                {
                    const glm::vec3 hang = middle + (alongX ? glm::vec3(t, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, t));
                    Rod(Kind::DarkSteel, hang, 0.33f, 0.05f, alongX);
                    Box(Kind::DarkSteel, hang + glm::vec3(-0.012f, 0.16f, -0.012f), hang + glm::vec3(0.012f, kClear - kOver + 0.1f, 0.012f));
                }
            }
        }
    }

    // Whether anything is where something `lo` to `hi` is to go, over the heads of all that stands in the room or not
    bool Taken(const glm::vec3& lo, const glm::vec3& hi, bool over = false) const
    {
        const auto meets = [&](const glm::vec3& centre, const glm::vec3& size, float yaw)
        {
            const float c = std::abs(std::cos(yaw));
            const float s = std::abs(std::sin(yaw));
            const glm::vec3 half = glm::vec3(size.x * c + size.z * s, size.y, size.x * s + size.z * c) * 0.5f;
            return glm::all(glm::lessThan(centre - half, hi)) && glm::all(glm::greaterThan(centre + half, lo));
        };
        for (const FacilityMap::Piece& piece : out.pieces)
        {
            if (!(over && piece.kind == Kind::Pillar) && meets(piece.centre, piece.kind == Kind::Furniture ? piece.size : piece.size - 0.01f, piece.yaw))
            {
                return true;
            }
        }
        for (const FacilityMap::Dressing& thing : out.furnishing)
        {
            // Not the skirting
            if (thing.centre.y + thing.size.y * 0.5f < lo.y + 0.2f && thing.form == Form::Box)
            {
                continue;
            }
            const float yaw = 2.0f * std::atan2(thing.rotation.y, thing.rotation.w);
            if (meets(thing.centre, thing.form == Form::Model ? glm::vec3(0.8f, over ? 1.0f : 4.0f, 0.8f) : thing.size, yaw))
            {
                return true;
            }
        }
        for (const FacilityLayout::Fitted& fitted : layout.fittings)
        {
            const glm::vec3 size = FacilityLayout::FittingSize(fitted.kind);
            if (meets(World(fitted.floor, fitted.at) + glm::vec3(0.0f, 1.2f, 0.0f), {size.x + 0.1f, 2.4f, size.y + 0.7f}, fitted.yaw))
            {
                return true;
            }
        }
        return std::any_of(layout.things.begin(), layout.things.end(), [&](const FacilityLayout::Placed& thing)
                           { return meets(World(thing.floor, thing.at) + glm::vec3(0.0f, 1.2f, 0.0f), glm::vec3(1.6f, 2.4f, 1.6f), 0.0f); });
    }

    // Whether there is wall all the way up at a point
    bool Walled(const glm::vec3& at) const
    {
        return std::all_of(std::begin(kUps), std::end(kUps), [&](float up)
                           { return std::any_of(out.pieces.begin(), out.pieces.end(), [&](const FacilityMap::Piece& piece)
                                                { return piece.kind == Kind::Wall && glm::all(glm::lessThan(glm::abs(at + glm::vec3(0.0f, up, 0.0f) - piece.centre), piece.size * 0.5f + 0.002f)); }); });
    }
    static constexpr float kUps[] = {0.3f, 1.2f, 1.9f, 2.6f};

    // Steel holding up the ceilings of the rooms where work is done: a beam over every other cell, a post under each end where there is wall for one
    void Frames()
    {
        for (const FacilityLayout::Room& room : layout.rooms)
        {
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            const bool alongX = size.x >= size.y;
            const glm::vec3 across = alongX ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 along = alongX ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
            for (const float line : Beams(room))
            {
                const glm::vec2 from = glm::vec2(room.min) + (alongX ? glm::vec2(line, 0.0f) : glm::vec2(0.0f, line));
                const glm::vec2 to = from + (alongX ? glm::vec2(0.0f, static_cast<float>(size.y)) : glm::vec2(static_cast<float>(size.x), 0.0f));
                const glm::vec3 a = World(room.floor, from) + across * kHalfWall;
                const glm::vec3 b = World(room.floor, to) - across * kHalfWall;
                // Only of a whole room, and clear of its lamps and what else is on its ceiling
                bool clear = true;
                for (float t = 0.5f; t < static_cast<float>(alongX ? size.y : size.x); t += 1.0f)
                {
                    const glm::ivec2 here(glm::floor(from + (alongX ? glm::vec2(0.0f, t) : glm::vec2(t, 0.0f))));
                    const glm::ivec2 other = here - (alongX ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
                    for (const glm::ivec2& cell : {here, other})
                    {
                        clear = clear && layout.At(room.floor, cell.x, cell.y) == FacilityLayout::Cell::Room &&
                                std::none_of(layout.ruin.fallen.begin(), layout.ruin.fallen.end(), [&](const glm::ivec3& hole) { return hole.x == cell.x && hole.z == cell.y && (hole.y == room.floor || hole.y == room.floor + 1); });
                    }
                }
                for (const FacilityLayout::Lamp& lamp : layout.lamps)
                {
                    clear = clear && !(lamp.floor == room.floor && std::abs((alongX ? lamp.at.x - from.x : lamp.at.y - from.y)) * kCell < 0.75f &&
                                       (alongX ? lamp.at.y > from.y && lamp.at.y < to.y : lamp.at.x > from.x && lamp.at.x < to.x));
                }
                const glm::vec3 up{0.0f, kClear, 0.0f};
                if (!clear || !Walled(a - across * 0.05f) || !Walled(b + across * 0.05f) ||
                    Taken(a - along * 0.1f + up - glm::vec3(0.0f, 0.24f, 0.0f), b + along * 0.1f + up, true))
                {
                    continue;
                }
                const auto put = [&](const char* name, const glm::vec3& at, const glm::vec3& scale, float yaw)
                {
                    FacilityMap::Dressing steel;
                    steel.form = Form::Model;
                    steel.text = name;
                    steel.centre = at;
                    steel.size = scale;
                    steel.rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                    steel.seen = 60.0f;
                    out.furnishing.push_back(steel);
                };
                put("hall_beam", (a + b) * 0.5f + up, {glm::distance(a, b), 1.0f, 1.0f}, alongX ? glm::half_pi<float>() : 0.0f);
                for (const auto& [foot, in] : {std::pair(a, across), std::pair(b, -across)})
                {
                    const glm::vec3 far = foot + in * 0.26f;
                    const glm::vec3 lo = glm::min(foot, far) - along * 0.15f;
                    const glm::vec3 hi = glm::max(foot, far) + along * 0.15f + glm::vec3(0.0f, 2.7f, 0.0f);
                    if (Taken(lo, hi))
                    {
                        continue;
                    }
                    put("hall_post", foot, glm::vec3(1.0f), std::atan2(-in.x, -in.z));
                    FacilityMap::Piece felt;
                    felt.kind = Kind::Furniture;
                    felt.centre = foot + in * 0.1f + glm::vec3(0.0f, 1.39f, 0.0f);
                    felt.size = alongX ? glm::vec3(0.18f, 2.78f, 0.2f) : glm::vec3(0.2f, 2.78f, 0.18f);
                    out.pieces.push_back(felt);
                }
            }
        }
    }

    void Vents()
    {
        // Each mouth of the crawlspace
        for (const FacilityLayout::Duct& duct : layout.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                const glm::vec2 step = glm::vec2(mouth.open - mouth.duct);
                const glm::vec3 n{step.x, 0.0f, step.y};
                const glm::vec3 a{-step.y, 0.0f, step.x};
                const glm::vec3 edge = World(duct.floor, (glm::vec2(mouth.duct) + glm::vec2(mouth.open)) * 0.5f + glm::vec2(0.5f));
                const glm::vec3 face = edge + n * kHalfWall;
                const float high = FacilityLayout::kDuctHeight;
                constexpr float kHalf = FacilityLayout::kDuctWidth * 0.5f;
                constexpr float kBar = 0.06f;
                constexpr float kDeep = 0.05f;
                for (const float s : {-1.0f, 1.0f})
                {
                    Box(Kind::Steel, face + a * (s * kHalf), face + a * (s * (kHalf + kBar)) + n * kDeep + glm::vec3(0.0f, high + kBar, 0.0f));
                }
                Box(Kind::Steel, face - a * kHalf + glm::vec3(0.0f, high, 0.0f), face + a * kHalf + n * kDeep + glm::vec3(0.0f, high + kBar, 0.0f));
                // The hatch, in the frame, a couple of centimetres clear of it all round
                WorldObjects::PlacedDoor hatch;
                hatch.hatch = true;
                hatch.width = 2.0f * (kHalf - 0.02f);
                hatch.height = high - 0.02f;
                hatch.hinge = face + n * (kDeep * 0.4f) - a * (kHalf - 0.02f) + glm::vec3(0.0f, 0.01f, 0.0f);
                hatch.closedYaw = std::atan2(-a.z, a.x);
                hatch.openYaw = hatch.closedYaw + glm::radians(95.0f);
                out.placements.doors.push_back(hatch);
            }
        }
        // Each ceiling vent (FacilityLayout::drops)
        for (const FacilityLayout::Drop& drop : layout.drops)
        {
            const glm::vec3 middle = World(drop.floor, glm::vec2(drop.cell) + glm::vec2(0.5f));
            const float ceiling = middle.y - FacilityLayout::kSlab;
            constexpr float kHalf = 0.45f;
            constexpr float kBar = 0.07f;
            Box(Kind::Steel, middle + glm::vec3(-kHalf - kBar, 0.0f, -kHalf - kBar) + glm::vec3(0.0f, ceiling - middle.y - 0.03f, 0.0f),
                middle + glm::vec3(kHalf + kBar, ceiling - middle.y, -kHalf));
            Box(Kind::Steel, middle + glm::vec3(-kHalf - kBar, ceiling - middle.y - 0.03f, kHalf),
                middle + glm::vec3(kHalf + kBar, ceiling - middle.y, kHalf + kBar));
            Box(Kind::Steel, middle + glm::vec3(-kHalf - kBar, ceiling - middle.y - 0.03f, -kHalf),
                middle + glm::vec3(-kHalf, ceiling - middle.y, kHalf));
            Box(Kind::Steel, middle + glm::vec3(kHalf, ceiling - middle.y - 0.03f, -kHalf),
                middle + glm::vec3(kHalf + kBar, ceiling - middle.y, kHalf));
            WorldObjects::PlacedDoor grille;
            grille.hatch = true;
            grille.flat = true;
            grille.flatYaw = 0.0f;
            grille.width = 2.0f * (kHalf - 0.02f);
            grille.height = 2.0f * (kHalf - 0.02f);
            grille.hinge = glm::vec3(middle.x - (kHalf - 0.02f), ceiling + 0.03f, middle.z - (kHalf - 0.02f));
            grille.closedYaw = 0.0f;
            grille.openYaw = -glm::radians(95.0f);
            out.placements.doors.push_back(grille);
        }
    }
};

} // namespace

void Fit(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    Fitter fitter{layout, out};
    // A hull's halls have their own overhead (StationHalls)
    if (!layout.outside.hull)
    {
        fitter.Corridors();
    }
    fitter.Rooms();
    fitter.Frames();
    fitter.Vents();
}

} // namespace FacilityServices

} // namespace pred
