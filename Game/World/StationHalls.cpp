#include "Game/World/StationHalls.h"

#include "Game/World/FacilityOutside.h"

#include "Game/World/PropKit.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace pred
{
namespace StationHalls
{
namespace
{
using Kind = FacilityMap::Piece::Kind;
using Form = FacilityMap::Dressing::Form;
using Cell = FacilityLayout::Cell;
constexpr float kCell = FacilityLayout::kCell;
constexpr float kFace = FacilitySpec::kHalfWall;
constexpr float kClear = FacilityLayout::kClearHeight;
constexpr float kUpTo = 2.36f; // the top of a panel
constexpr float kDeep = 0.17f; // and how far out it stands
constexpr float kSeen = 60.0f;

struct Bounds
{
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};
};

const Bounds& BoundsOf(const std::string& name)
{
    static thread_local std::map<std::string, Bounds> known;
    const auto found = known.find(name);
    if (found != known.end())
    {
        return found->second;
    }
    Bounds bounds{glm::vec3(1.0e9f), glm::vec3(-1.0e9f)};
    for (const PropKit::Part& part : PropKit::Find(name))
    {
        for (const MeshVertex& vertex : part.mesh.vertices)
        {
            bounds.low = glm::min(bounds.low, vertex.position);
            bounds.high = glm::max(bounds.high, vertex.position);
        }
    }
    if (bounds.low.x > bounds.high.x)
    {
        bounds = {};
    }
    return known[name] = bounds;
}

// A cell's four sides: the way out of it, and which way is right along that wall seen from inside
constexpr glm::ivec2 kOut[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

struct Fitter
{
    const FacilityLayout& layout;
    FacilityMap::Blueprint& out;
    std::vector<Bounds> taken = {};
    // Which sides of which cells have something through the wall, and how wide it is
    enum class Way : uint8_t
    {
        Door,
        Other
    };
    std::map<std::tuple<int, int, int, int>, Way> ways = {};

    glm::vec3 World(int floor, glm::vec2 cells) const { return FacilityMap::ToWorld(layout, floor, cells); }
    static uint32_t Mix(uint32_t a, uint32_t b)
    {
        uint32_t h = a * 0x9E3779B1u ^ (b + 0x85EBCA6Bu);
        h ^= h >> 15;
        h *= 0xC2B2AE35u;
        return h ^ (h >> 13);
    }

    void Mark(int floor, glm::ivec2 cell, int side, Way way)
    {
        ways[{floor, cell.x, cell.y, side}] = way;
        const glm::ivec2 past = cell + kOut[side];
        ways[{floor, past.x, past.y, side ^ 1}] = way;
    }

    void Through()
    {
        // A door's or a window's side: 0 to +x, 1 to +z
        for (const FacilityLayout::Door& door : layout.doors)
        {
            Mark(door.floor, door.cell, door.side == 0 ? 1 : 3, door.hasDoor && door.room >= 0 ? Way::Door : Way::Other);
        }
        for (const FacilityLayout::Window& window : layout.windows)
        {
            Mark(window.floor, window.cell, window.side == 0 ? 1 : 3, Way::Other);
        }
        for (const FacilityOutside::Window& window : FacilityOutside::Windows(layout))
        {
            const int across = window.side == 0 || window.side == 2 ? window.line : window.line - 1;
            Mark(window.floor, window.side >= 2 ? glm::ivec2(window.bay, across) : glm::ivec2(across, window.bay), window.side, Way::Other);
        }
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            Mark(layout.ground, exit.cell, exit.side, exit.bay || exit.torn ? Way::Other : Way::Door);
        }
        for (const FacilityLayout::Duct& duct : layout.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                for (int side = 0; side < 4; ++side)
                {
                    if (mouth.duct + kOut[side] == mouth.open)
                    {
                        Mark(duct.floor, mouth.duct, side, Way::Other);
                    }
                }
            }
        }
        for (const FacilityLayout::Ruin::Broken& wall : layout.ruin.broken)
        {
            Mark(wall.floor, wall.cell, wall.side == 0 ? 1 : 3, Way::Other);
        }
        for (const FacilityLayout::Ruin::Breach& breach : layout.ruin.breaches)
        {
            Mark(breach.floor, breach.cell, breach.side, Way::Other);
        }
    }

    // Everything that is there already
    void Look()
    {
        const auto add = [&](const glm::vec3& centre, const glm::vec3& low, const glm::vec3& high, const glm::quat& turn)
        {
            Bounds box{glm::vec3(1.0e9f), glm::vec3(-1.0e9f)};
            for (int k = 0; k < 8; ++k)
            {
                const glm::vec3 corner{k & 1 ? high.x : low.x, k & 2 ? high.y : low.y, k & 4 ? high.z : low.z};
                const glm::vec3 at = centre + turn * corner;
                box.low = glm::min(box.low, at);
                box.high = glm::max(box.high, at);
            }
            taken.push_back(box);
        };
        for (const FacilityMap::Piece& piece : out.pieces)
        {
            if (!piece.Structural() || piece.kind == Kind::Duct || piece.kind == Kind::Fill)
            {
                add(piece.centre, piece.size * -0.5f, piece.size * 0.5f, glm::angleAxis(piece.yaw, glm::vec3(0.0f, 1.0f, 0.0f)));
            }
        }
        for (const std::vector<FacilityMap::Dressing>* list : {&out.dressing, &out.furnishing})
        {
            for (const FacilityMap::Dressing& thing : *list)
            {
                // A door's own frame is inside its surround
                if (thing.form == Form::Patch || thing.text.rfind("door_frame", 0) == 0)
                {
                    continue;
                }
                if (thing.form == Form::Model)
                {
                    const Bounds& bounds = BoundsOf(thing.text);
                    add(thing.centre, bounds.low * thing.size, bounds.high * thing.size, thing.rotation);
                }
                else
                {
                    add(thing.centre, thing.size * -0.5f, thing.size * 0.5f, thing.rotation);
                }
            }
        }
        for (const std::vector<WorldObjects::PlacedThing>* list : {&out.placements.lockers, &out.placements.ammoCrates})
        {
            for (const WorldObjects::PlacedThing& thing : *list)
            {
                add(thing.position, {-0.55f, 0.0f, -0.55f}, {0.55f, 2.1f, 0.55f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
            }
        }
        for (const FacilityLayout::Placed& thing : layout.things)
        {
            if (thing.thing == FacilityLayout::Thing::Breaker)
            {
                add(World(thing.floor, thing.at), {-0.75f, 0.0f, -0.75f}, {0.75f, 2.3f, 0.75f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
            }
        }
    }

    bool Clear(const glm::vec3& a, const glm::vec3& b) const
    {
        const glm::vec3 low = glm::min(a, b) + 0.01f;
        const glm::vec3 high = glm::max(a, b) - 0.01f;
        return std::none_of(taken.begin(), taken.end(), [&](const Bounds& box)
                            { return glm::all(glm::lessThan(box.low, high)) && glm::all(glm::greaterThan(box.high, low)); });
    }

    // A wall of a cell, seen from in it: its middle on the floor, the way out of it and the way along it
    struct Face
    {
        glm::vec3 at{0.0f};
        glm::vec3 in{0.0f};
        glm::vec3 along{0.0f};
        float yaw = 0.0f;
        glm::vec3 Point(float a, float y, float o) const { return at + along * a + in * o + glm::vec3(0.0f, y, 0.0f); }
    };
    Face FaceOf(int floor, glm::ivec2 cell, int side) const
    {
        const glm::vec2 way(kOut[side]);
        Face face;
        face.in = {-way.x, 0.0f, -way.y};
        face.at = World(floor, glm::vec2(cell) + glm::vec2(0.5f) + way * 0.5f) + face.in * kFace;
        face.yaw = std::atan2(face.in.x, face.in.z);
        // +x of a model stood there
        face.along = {std::cos(face.yaw), 0.0f, -std::sin(face.yaw)};
        return face;
    }

    void Put(const char* name, const glm::vec3& at, float yaw, const glm::vec3& scale = glm::vec3(1.0f))
    {
        FacilityMap::Dressing model;
        model.form = Form::Model;
        model.kind = Kind::Enamel;
        model.text = name;
        model.centre = at;
        model.size = scale;
        model.rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        model.seen = kSeen;
        out.furnishing.push_back(model);
    }
    void Solid(const glm::vec3& a, const glm::vec3& b)
    {
        FacilityMap::Piece felt;
        felt.kind = Kind::Furniture;
        felt.centre = (a + b) * 0.5f;
        felt.size = glm::abs(b - a);
        out.pieces.push_back(felt);
    }

    bool Hall(int f, glm::ivec2 c) const { return layout.At(f, c.x, c.y) == Cell::Corridor; }
    bool Room(int f, glm::ivec2 c) const { return layout.At(f, c.x, c.y) == Cell::Room; }
    // Whether two cells side by side are the one space
    bool Same(int f, glm::ivec2 a, glm::ivec2 b) const
    {
        return Hall(f, a) ? Hall(f, b) : Room(f, a) && Room(f, b) && layout.RoomAt(f, a.x, a.y) == layout.RoomAt(f, b.x, b.y);
    }
    bool Walled(int f, glm::ivec2 c, int side) const { return !Same(f, c, c + kOut[side]); }
    const Way* Through(int f, glm::ivec2 c, int side) const
    {
        const auto found = ways.find({f, c.x, c.y, side});
        return found != ways.end() ? &found->second : nullptr;
    }

    // Which panels a stretch has: the same down a hall, now and then another
    const char* Panel(int f, glm::ivec2 c, bool hall) const
    {
        const uint32_t roll = Mix(Mix(layout.seed, static_cast<uint32_t>(f * 4099 + c.x * 67)), static_cast<uint32_t>(c.y));
        if (!hall)
        {
            using P = FacilityLayout::Purpose;
            const int room = layout.RoomAt(f, c.x, c.y);
            const P purpose = room >= 0 ? layout.rooms[static_cast<size_t>(room)].purpose : P::None;
            const bool lived = purpose == P::Quarters || purpose == P::Mess || purpose == P::Medbay || purpose == P::Office || purpose == P::Lobby;
            return lived ? "sh_wall_pad" : "sh_wall_rib";
        }
        // By stretches five cells long
        const uint32_t stretch = Mix(Mix(layout.seed, 0x5711u), static_cast<uint32_t>(f * 7919 + (c.x / 5) * 131 + c.y / 5)) % 10u;
        if (roll % 100u < 17u)
        {
            return roll & 0x100u ? "sh_wall_works_a" : "sh_wall_works_b";
        }
        return stretch < 5u ? "sh_wall_pad" : "sh_wall_rib";
    }

    void Walls(int f, glm::ivec2 c)
    {
        const bool hall = Hall(f, c);
        for (int side = 0; side < 4; ++side)
        {
            if (!Walled(f, c, side))
            {
                continue;
            }
            const Face face = FaceOf(f, c, side);
            const Way* way = Through(f, c, side);
            constexpr float kHalf = 1.33f;
            if (way == nullptr)
            {
                if (Clear(face.Point(-kHalf, 0.2f, 0.0f), face.Point(kHalf, kUpTo, kDeep)))
                {
                    Put(Panel(f, c, hall), face.at, face.yaw);
                    Solid(face.Point(-1.5f + kFace, 0.0f, 0.0f), face.Point(1.5f - kFace, kUpTo, kDeep - 0.03f));
                }
                if (Clear(face.Point(-kHalf, 0.02f, 0.0f), face.Point(kHalf, 0.2f, 0.2f)))
                {
                    Put("sh_kerb", face.at, face.yaw);
                }
            }
            else if (*way == Way::Door && hall && Clear(face.Point(-0.98f, 0.0f, 0.02f), face.Point(-0.62f, 2.3f, kSurround - 0.02f)) &&
                     Clear(face.Point(0.62f, 0.0f, 0.02f), face.Point(0.98f, 2.3f, kSurround - 0.02f)))
            {
                Put("sh_frame", face.at, face.yaw);
                for (const float s : {-1.0f, 1.0f})
                {
                    Solid(face.Point(s * 0.62f, 0.0f, 0.0f), face.Point(s * 0.98f, 2.5f, kSurround));
                }
            }
            if (way != nullptr && *way != Way::Door)
            {
                continue;
            }
            if (hall && Clear(face.Point(-kHalf, 2.42f, 0.0f), face.Point(kHalf, kClear, 0.42f)))
            {
                Put("sh_tray", face.at, face.yaw);
            }
            else if (!hall && !Tall(f, c) && Clear(face.Point(-kHalf, 2.47f, 0.0f), face.Point(kHalf, kClear, 0.2f)))
            {
                Put("sh_frieze", face.at, face.yaw);
            }
        }
    }
    bool Tall(int f, glm::ivec2 c) const
    {
        const int room = layout.RoomAt(f, c.x, c.y);
        return room >= 0 && layout.rooms[static_cast<size_t>(room)].tall;
    }

    // A frame's leg against a wall of `c`, at the end of it towards `next`; whether it was put
    bool Leg(int f, glm::ivec2 c, int side, glm::ivec2 step, float back)
    {
        const Face face = FaceOf(f, c, side);
        const float a = glm::dot(glm::vec3(static_cast<float>(step.x), 0.0f, static_cast<float>(step.y)), face.along) * (kCell * 0.5f - back);
        if (!Clear(face.Point(a - 0.17f, 0.02f, 0.0f), face.Point(a + 0.17f, kClear - 0.02f, 0.3f)))
        {
            return false;
        }
        Put("sh_rib", face.Point(a, 0.0f, 0.0f), face.yaw);
        Solid(face.Point(a - 0.15f, 0.0f, 0.0f), face.Point(a + 0.15f, kClear, 0.21f));
        return true;
    }
    static bool Wide(const Way* way) { return way != nullptr && *way != Way::Door; }

    void Frames(int f, glm::ivec2 c)
    {
        const bool hall = Hall(f, c);
        for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(0, 1), glm::ivec2(-1, 0), glm::ivec2(0, -1)})
        {
            const glm::ivec2 next = c + step;
            const bool on = Same(f, c, next);
            const bool alongX = step.x != 0;
            int legs = 0;
            bool narrow = true;
            for (const int side : alongX ? std::initializer_list<int>{2, 3} : std::initializer_list<int>{0, 1})
            {
                if (!Walled(f, c, side))
                {
                    narrow = false;
                    continue;
                }
                const bool further = on && Walled(f, next, side);
                narrow = narrow && further;
                if (Wide(Through(f, c, side)) || (further && Wide(Through(f, next, side))) || (!hall && Tall(f, c)))
                {
                    continue;
                }
                // Between the two once, from the lower; at the end of a wall that turns away, flush with its end
                if (further && step.x + step.y > 0)
                {
                    legs += Leg(f, c, side, step, 0.0f) ? 1 : 0;
                }
                else if (on && !further && hall)
                {
                    Leg(f, c, side, step, 0.075f);
                }
            }
            if (!on || !hall || step.x + step.y < 0)
            {
                continue;
            }
            const glm::vec3 middle = World(f, glm::vec2(c) + glm::vec2(0.5f) + glm::vec2(step) * 0.5f);
            const float yaw = alongX ? glm::half_pi<float>() : 0.0f;
            const glm::vec3 half = alongX ? glm::vec3(0.17f, 0.0f, 0.8f) : glm::vec3(0.8f, 0.0f, 0.17f);
            if (!Clear(middle - half + glm::vec3(0.0f, 2.7f, 0.0f), middle + half + glm::vec3(0.0f, kClear - 0.02f, 0.0f)))
            {
                continue;
            }
            if (narrow && legs == 2)
            {
                Put("sh_beam", middle, yaw);
            }
            else if (!narrow)
            {
                Put("sh_joist", middle + glm::vec3(0.0f, alongX ? 0.012f : 0.0f, 0.0f), yaw);
            }
        }
        // Where two walls meet, a post across the corner
        for (const auto& [a, b, yaw] : {std::tuple(0, 2, 0.0f), std::tuple(0, 3, 90.0f), std::tuple(1, 3, 180.0f), std::tuple(1, 2, 270.0f)})
        {
            if (!hall || !Walled(f, c, a) || !Walled(f, c, b))
            {
                continue;
            }
            const glm::vec2 way = glm::vec2(kOut[a] + kOut[b]);
            const glm::vec3 inward{-way.x, 0.0f, -way.y};
            const glm::vec3 at = World(f, glm::vec2(c) + glm::vec2(0.5f) + way * 0.5f) + inward * kFace;
            if (Clear(at + glm::vec3(0.0f, 0.02f, 0.0f), at + inward * 0.34f + glm::vec3(0.0f, kClear - 0.05f, 0.0f)))
            {
                Put("sh_corner", at, glm::radians(yaw));
                Solid(at, at + inward * 0.2f + glm::vec3(0.0f, kClear, 0.0f));
            }
        }
    }

    // Overhead down a hall one cell wide
    void Overhead(int f, glm::ivec2 c)
    {
        const bool x = Hall(f, c + glm::ivec2(1, 0)) || Hall(f, c - glm::ivec2(1, 0));
        const bool z = Hall(f, c + glm::ivec2(0, 1)) || Hall(f, c - glm::ivec2(0, 1));
        if (x == z)
        {
            return;
        }
        const glm::vec3 middle = World(f, glm::vec2(c) + glm::vec2(0.5f));
        const glm::vec3 half = x ? glm::vec3(1.33f, 0.0f, 0.86f) : glm::vec3(0.86f, 0.0f, 1.33f);
        for (const float s : {-1.0f, 1.0f})
        {
            const glm::vec3 to = x ? glm::vec3(half.x, 0.0f, s * half.z) : glm::vec3(s * half.x, 0.0f, half.z);
            const glm::vec3 from = x ? glm::vec3(-half.x, 0.0f, s * 0.38f) : glm::vec3(s * 0.38f, 0.0f, -half.z);
            if (!Clear(middle + from + glm::vec3(0.0f, 2.78f, 0.0f), middle + to + glm::vec3(0.0f, kClear - 0.02f, 0.0f)))
            {
                return;
            }
        }
        Put("sh_ceiling", middle, x ? 0.0f : glm::half_pi<float>());
    }
};
} // namespace

void Draw(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    Fitter fitter{layout, out};
    fitter.Through();
    fitter.Look();
    for (int f = 0; f < layout.floors; ++f)
    {
        for (int z = 0; z < layout.depth; ++z)
        {
            for (int x = 0; x < layout.width; ++x)
            {
                const glm::ivec2 c{x, z};
                if (!fitter.Hall(f, c) && !fitter.Room(f, c))
                {
                    continue;
                }
                fitter.Walls(f, c);
                fitter.Frames(f, c);
                if (fitter.Hall(f, c))
                {
                    fitter.Overhead(f, c);
                }
            }
        }
    }
}
} // namespace StationHalls
} // namespace pred
