#include "Game/World/Outpost.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Game/World/FacilityMall.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/FacilityOutside.h"
#include "Game/World/OutpostAreas.h"
#include "Game/World/OutpostHalls.h"
#include "Game/World/OutpostKit.h"
#include "Game/World/PartBuilder.h"
#include "Game/World/ShipMap.h"
#include "Game/World/StationPort.h"

#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <string>
#include <utility>

namespace pred
{
namespace Outpost
{
namespace
{
using KestrelStation::Sign;
using Paint = OutpostGround::Kind;
using House = FacilityLayout::House;
using Area = OutpostAreas::Kind;

constexpr float kG = ShipSpec::kFieldGround;
constexpr float kS = KestrelStation::kSlabTop;
constexpr float kDegrees = 57.2957795f;
constexpr float kApron = 8.0f;
// The way across from the ship's stair
constexpr float kCross = (KestrelStation::kCrossFrom + KestrelStation::kCrossTo) * 0.5f;
// From where a ship stands to the middle of its pad
const glm::vec2 kPadMiddle{0.0f, 7.5f};
// Spots kept clear round it, as (x, z)
const glm::vec2 kCameras[] = {{-40.0f, -22.0f}, {-38.0f, -18.0f}, {-19.0f, -18.0f}, {-18.5f, -14.0f},
                              {-42.0f, -78.0f}, {-44.0f, -74.0f}, {18.0f, 42.0f},   {16.0f, 30.0f}};

const glm::vec3 kSteel{0.36f, 0.38f, 0.40f};
const glm::vec3 kSteelDark{0.17f, 0.18f, 0.19f};
const glm::vec3 kWhitePaint{0.80f, 0.80f, 0.76f};

// What an outpost's buildings are painted, one scheme to an outpost
struct Scheme
{
    glm::vec3 panel;
    glm::vec3 trim;
    glm::vec3 warning;
};
const Scheme kSchemes[] = {
    {{0.46f, 0.46f, 0.44f}, {0.17f, 0.18f, 0.19f}, {0.80f, 0.62f, 0.12f}}, // grey, dark steel, yellow
    {{0.38f, 0.42f, 0.38f}, {0.20f, 0.21f, 0.19f}, {0.80f, 0.62f, 0.12f}}, // green-grey
    {{0.52f, 0.48f, 0.40f}, {0.24f, 0.21f, 0.17f}, {0.86f, 0.42f, 0.12f}}, // sand, orange warning
    {{0.36f, 0.40f, 0.46f}, {0.15f, 0.17f, 0.20f}, {0.82f, 0.80f, 0.74f}}, // blue-grey, white warning
    {{0.58f, 0.57f, 0.53f}, {0.22f, 0.23f, 0.24f}, {0.70f, 0.20f, 0.14f}}, // off-white, red warning
};

using Shape = std::vector<glm::vec2>;

// Whether two convex shapes stand at least so far apart
bool Apart(const Shape& a, const Shape& b, float gap)
{
    for (const auto& [one, other] : {std::pair{&a, &b}, std::pair{&b, &a}})
    {
        for (size_t i = 0; i < one->size(); ++i)
        {
            const glm::vec2 p = (*one)[i];
            const glm::vec2 along = (*one)[(i + 1) % one->size()] - p;
            const float length = glm::length(along);
            if (length < 1.0e-4f)
            {
                continue;
            }
            const glm::vec2 out = glm::vec2(along.y, -along.x) / length;
            float inside = -1.0e9f;
            for (const glm::vec2& q : *one)
            {
                inside = std::max(inside, glm::dot(q - p, out));
            }
            float low = 1.0e9f;
            float high = -1.0e9f;
            float own = 1.0e9f;
            for (const glm::vec2& q : *one)
            {
                own = std::min(own, glm::dot(q - p, out));
            }
            for (const glm::vec2& q : *other)
            {
                const float at = glm::dot(q - p, out);
                low = std::min(low, at);
                high = std::max(high, at);
            }
            if (low - inside >= gap || own - high >= gap)
            {
                return true;
            }
        }
    }
    return false;
}

Shape BoxOf(const glm::vec4& r) { return {{r.x, r.y}, {r.z, r.y}, {r.z, r.w}, {r.x, r.w}}; }

Shape BarOf(const glm::vec2& a, const glm::vec2& b, float wide)
{
    const float length = glm::distance(a, b);
    const glm::vec2 way = length > 1.0e-3f ? (b - a) / length : glm::vec2(1.0f, 0.0f);
    const glm::vec2 side = glm::vec2(-way.y, way.x) * (wide * 0.5f);
    return {a - side, b - side, b + side, a + side};
}

// The nearest place on a line, and how far off
float Nearest(const Shape& line, const glm::vec2& p, glm::vec2& at)
{
    float best = 1.0e9f;
    for (size_t k = 0; k + 1 < line.size(); ++k)
    {
        const glm::vec2 ab = line[k + 1] - line[k];
        const float t = std::clamp(glm::dot(p - line[k], ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
        const glm::vec2 on = line[k] + ab * t;
        if (const float away = glm::distance(p, on); away < best)
        {
            best = away;
            at = on;
        }
    }
    return best;
}

// A curve through some places
Shape Curve(const Shape& through)
{
    Shape out;
    const auto at = [&](int i) { return through[static_cast<size_t>(std::clamp(i, 0, static_cast<int>(through.size()) - 1))]; };
    for (int i = 0; i + 1 < static_cast<int>(through.size()); ++i)
    {
        constexpr int kPieces = 8;
        for (int k = 0; k < kPieces; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(kPieces);
            const glm::vec2 p0 = at(i - 1);
            const glm::vec2 p1 = at(i);
            const glm::vec2 p2 = at(i + 1);
            const glm::vec2 p3 = at(i + 2);
            out.push_back(0.5f * (2.0f * p1 + (p2 - p0) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t * t + (3.0f * p1 - p0 - 3.0f * p2 + p3) * t * t * t));
        }
    }
    out.push_back(through.back());
    return out;
}

// Somewhere to land
struct Pad
{
    enum class Form : uint8_t
    {
        Square,
        Cut, // its corners taken off
        Long, // round at both ends
        Round
    };
    Form form = Form::Square;
    glm::vec2 at{0.0f};
    glm::vec2 half{24.0f, 37.0f};
    float cut = 0.0f;

    // Where the ship on it stands
    glm::vec2 Ship() const { return at - kPadMiddle; }

    // Its edge, so far out from it
    Shape Outline(float grow) const
    {
        Shape points;
        const glm::vec2 h = half + glm::vec2(grow);
        const auto arc = [&](float z, float r, float from, float to, int steps)
        {
            for (int i = 0; i <= steps; ++i)
            {
                const float a = glm::radians(glm::mix(from, to, static_cast<float>(i) / static_cast<float>(steps)));
                points.push_back({r * std::cos(a), z + r * std::sin(a)});
            }
        };
        switch (form)
        {
        case Form::Square:
        case Form::Cut:
        {
            // Its corners round
            const float r = cut + grow;
            for (const glm::vec3& corner : {glm::vec3(1.0f, 1.0f, 0.0f), glm::vec3(-1.0f, 1.0f, 90.0f), glm::vec3(-1.0f, -1.0f, 180.0f), glm::vec3(1.0f, -1.0f, 270.0f)})
            {
                for (int i = 0; i <= 10; ++i)
                {
                    const float a = glm::radians(corner.z + 9.0f * static_cast<float>(i));
                    points.push_back({corner.x * (h.x - r) + r * std::cos(a), corner.y * (h.y - r) + r * std::sin(a)});
                }
            }
            break;
        }
        case Form::Long:
            arc(half.y - half.x, h.x, 0.0f, 180.0f, 30);
            arc(-(half.y - half.x), h.x, 180.0f, 360.0f, 30);
            break;
        case Form::Round:
            arc(0.0f, h.x, 0.0f, 360.0f, 64);
            points.pop_back();
            break;
        }
        for (glm::vec2& p : points)
        {
            p += at;
        }
        return points;
    }
    // How far outside it a place is
    float Off(const glm::vec2& p) const
    {
        const Shape edge = Outline(0.0f);
        float off = -1.0e9f;
        for (size_t i = 0; i < edge.size(); ++i)
        {
            const glm::vec2 along = edge[(i + 1) % edge.size()] - edge[i];
            const glm::vec2 out = glm::normalize(glm::vec2(along.y, -along.x));
            off = std::max(off, glm::dot(p - edge[i], out));
        }
        return off;
    }
    // How far its side is from the middle there
    float Across(float z) const
    {
        const Shape edge = Outline(0.0f);
        float wide = 0.0f;
        for (size_t i = 0; i < edge.size(); ++i)
        {
            const glm::vec2 a = edge[i];
            const glm::vec2 b = edge[(i + 1) % edge.size()];
            if ((a.y - z) * (b.y - z) <= 0.0f && std::abs(a.y - b.y) > 1.0e-4f)
            {
                wide = std::max(wide, std::abs(a.x + (b.x - a.x) * (z - a.y) / (b.y - a.y) - at.x));
            }
        }
        return wide;
    }
};

// The ground a building square to the world stands on
struct Lot
{
    glm::vec2 origin{0.0f}; // where u and v are 0, as (x, z)
    int facing = 0;         // which way its front faces: +x, -x, +z, -z
    float length = 20.0f;
    float depth = 20.0f;

    glm::vec3 At(float u, float y, float v) const
    {
        switch (facing)
        {
        case 0: return {origin.x - v, y, origin.y + u};
        case 1: return {origin.x + v, y, origin.y + u};
        case 2: return {origin.x + u, y, origin.y - v};
        default: return {origin.x + u, y, origin.y + v};
        }
    }
    glm::vec4 Rect() const
    {
        const glm::vec3 a = At(0.0f, 0.0f, 0.0f);
        const glm::vec3 b = At(length, 0.0f, depth);
        return {std::min(a.x, b.x), std::min(a.z, b.z), std::max(a.x, b.x), std::max(a.z, b.z)};
    }
};
constexpr glm::vec2 kFacing[] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
constexpr float kReach = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
float LengthOf(int cells) { return static_cast<float>(cells) * FacilityLayout::kCell + 2.0f * kReach; }

// One of the buildings to be gone into, planned until there is room in it for what it is for
struct Building
{
    // What goes over a flat roof
    enum class Top : uint8_t
    {
        None,
        Gable,
        Barrels,
        Sawtooth,
        Lean
    };
    // What its way in stands behind
    enum class Front : uint8_t
    {
        Canopy,
        Porch,
        Frame,
        Fins,
        Lobby,
        Awning,
        Barrel,
        Count
    };
    House theme = House::Offices;
    bool mall = false;
    int trades = 0; // as FacilityLayout::Options::trades
    std::string label;
    int along = 16;
    int deep = 16;
    int storeys = 2;
    int door = 8; // which cell of its front
    int cut = 0;  // as FacilityLayout::Options::cut
    Top top = Top::None;
    Front front = Front::Canopy;
    int look = 0;
    Lot lot;

    float DoorAt() const { return (static_cast<float>(door) + 0.5f) * FacilityLayout::kCell + kReach; }
};

// What is traded in at which counter: the workshop's, the stores' and the shipyard's
std::vector<std::pair<size_t, FacilityLayout::Service>> Counters(const Building& building, const FacilityLayout& layout)
{
    std::vector<std::pair<size_t, FacilityLayout::Service>> counters;
    for (size_t i = 0; i < layout.stalls.size(); ++i)
    {
        if ((building.trades >> i & 1) != 0)
        {
            counters.emplace_back(i, building.mall ? layout.stalls[i] : layout.service);
        }
    }
    return counters;
}

// Whether one rectangle of it stands over all the rest
const FacilityMall::Part* Highest(const std::vector<FacilityMall::Part>& parts, int storeys)
{
    const auto highest = [&](const FacilityMall::Part& part) { return part.storeys == storeys; };
    return std::count_if(parts.begin(), parts.end(), highest) == 1 ? &*std::find_if(parts.begin(), parts.end(), highest) : nullptr;
}

// Four cells of a flat roof, with its edges and skylights a cell off
bool GoInto(Building& building, const Scheme& scheme, uint32_t seed, bool abandoned, Layout& out)
{
    const Lot& lot = building.lot;
    const glm::vec4 rect = lot.Rect();
    FacilityLayout::Options options;
    options.house = building.mall ? House::Mall : building.theme;
    options.theme = building.theme;
    options.trades = building.trades;
    options.cut = building.cut;
    options.least = 7;
    options.width = lot.facing < 2 ? building.deep : building.along;
    options.depth = lot.facing < 2 ? building.along : building.deep;
    options.minFloors = building.storeys;
    options.maxFloors = building.storeys;
    options.exits = 1;
    // Its front out of FacilityLayout's side facing the same way
    options.exitSide = lot.facing == 0 ? 1 : lot.facing == 1 ? 0 : lot.facing == 2 ? 3 : 2;
    options.exitAlong = building.door;
    // Its floor a few millimetres over what is poured under it
    options.origin = {rect.x + kReach, kS + 0.008f, rect.y + kReach};
    FacilityLayout layout = FacilityLayout::Generate(seed, options);
    if (layout.exits.empty() || layout.exits.front().side != options.exitSide || (building.mall && !FacilityMall::NameBoard(layout).there))
    {
        return false;
    }
    const auto counters = Counters(building, layout);
    if (std::any_of(counters.begin(), counters.end(), [](const auto& each) { return !each.second.there; }))
    {
        return false;
    }
    for (FacilityLayout::Door& each : layout.doors)
    {
        each.locked = false;
    }
    layout.things.clear();
    if (abandoned)
    {
        layout.condition = FacilityLayout::Condition::Abandoned;
        Random dark(seed ^ 0x4441524Bull);
        for (FacilityLayout::Lamp& lamp : layout.lamps)
        {
            const float roll = dark.Unit();
            if (lamp.mood != FacilityLayout::LampMood::Emergency)
            {
                lamp.mood = roll < 0.6f ? FacilityLayout::LampMood::Dead : roll < 0.7f ? FacilityLayout::LampMood::Flicker : lamp.mood;
            }
        }
    }
    using Windows = FacilityLayout::Outside::Windows;
    const bool hall = building.theme == House::Store || building.theme == House::Workshop || building.theme == House::Yard || building.theme == House::Works;
    const int k = building.look;
    FacilityLayout::Outside& look = layout.outside;
    // No two next to each other clad alike
    const glm::vec3 grey{(scheme.panel.x + scheme.panel.y + scheme.panel.z) / 3.0f};
    const glm::vec3 cladding[] = {scheme.panel * 1.2f,
                                  glm::mix(grey, glm::vec3(0.46f, 0.23f, 0.15f), 0.78f),
                                  glm::mix(grey, glm::vec3(0.86f, 0.84f, 0.78f), 0.85f),
                                  glm::mix(scheme.panel, scheme.warning, 0.55f) * 0.9f,
                                  scheme.panel * 0.5f,
                                  glm::mix(grey, glm::vec3(0.20f, 0.38f, 0.38f), 0.75f)};
    look.cladding = cladding[static_cast<size_t>(k) % std::size(cladding)];
    static constexpr const char* kSurfaces[] = {"building_cladding", "concrete_slab", "building_cladding", "blast_wall"};
    look.surface = building.mall || hall ? "building_cladding" : kSurfaces[static_cast<size_t>(k) % std::size(kSurfaces)];
    look.roofing = true;
    look.standalone = true;
    look.outpost = true;
    look.trim = scheme.trim;
    look.accent = scheme.warning * 0.9f;
    static constexpr Windows kWindows[] = {Windows::Strip, Windows::Tall, Windows::Punched};
    look.windows = kWindows[static_cast<size_t>(k + (hall ? 1 : 0)) % std::size(kWindows)];
    look.windowEvery = look.windows == Windows::Strip ? 1 : 1 + k / 3 % 2;
    look.bands = k % 2 == 0;
    look.stripe = k % 3 != 1;
    look.ribEvery = hall ? 2 : k % 4 == 1 ? 3 : 0;
    look.canopies = true;
    layout.exits.front().covered = building.front == Building::Front::Porch || building.front == Building::Front::Lobby || building.front == Building::Front::Awning || building.front == Building::Front::Barrel;
    static constexpr glm::vec3 kWalls[] = {{1.5f, 1.44f, 1.28f}, {1.02f, 1.2f, 1.04f}, {1.0f, 1.14f, 1.3f}, {1.6f, 1.56f, 1.55f}, {1.42f, 1.18f, 0.98f}, {1.0f, 1.0f, 1.02f}, {1.5f, 1.36f, 0.95f}};
    static constexpr glm::vec3 kFloors[] = {{0.85f, 1.08f, 0.94f}, {1.42f, 1.16f, 0.94f}, {0.8f, 0.94f, 1.18f}, {1.0f, 1.0f, 1.0f}, {1.55f, 1.5f, 1.4f}};
    look.walls = kWalls[(static_cast<size_t>(k) * 3u + static_cast<size_t>(scheme.panel.x * 97.0f)) % std::size(kWalls)];
    look.floors = kFloors[(static_cast<size_t>(k) * 2u + static_cast<size_t>(scheme.panel.z * 89.0f)) % std::size(kFloors)];
    const std::vector<FacilityMall::Part> parts = FacilityMall::Parts(layout);
    if (building.mall || Highest(parts, layout.floors) == nullptr)
    {
        building.top = Building::Top::None;
    }
    if (building.top == Building::Top::None)
    {
        look.units = 2 + static_cast<int>(seed / 13u % 3u);
        look.vents = 4;
        look.stacks = building.theme == House::Workshop || building.theme == House::Yard ? 1 : 0;
        look.antenna = building.theme == House::Operations;
        look.dishes = building.theme == House::Operations ? 2 : static_cast<int>(seed / 5u % 2u);
        look.solar = building.theme == House::Quarters || seed / 11u % 3u == 0u;
    }
    for (const auto& [trade, service] : counters)
    {
        out.stands[trade] = {layout.origin + glm::vec3(service.at.x, 0.0f, service.at.y) * FacilityLayout::kCell,
                             std::atan2(static_cast<float>(service.front.x), static_cast<float>(service.front.y)) * kDegrees};
    }
    const float high = static_cast<float>(layout.floors) * FacilityLayout::kStorey;
    out.buildings.push_back({std::move(layout), rect, kS, kS + high});
    return true;
}

// What stands on a place of its own, turned any way
struct Placed
{
    enum class What : uint8_t
    {
        Hangar,
        Dome,
        Tower,
        Cabin,
        Hut,
        Modules,
        Area
    };
    What what = What::Area;
    int kind = 0; // OutpostAreas::Kind, OutpostHalls::Room
    float wide = 20.0f;
    float deep = 20.0f;
    float front = 2.0f; // kept clear before it
    std::string name;
    glm::vec2 at{0.0f}; // its front's middle
    float yaw = 0.0f;
    bool tall = false;
};

// A street of the town, about a frame of the town's own: x across from the way in, y away from the pad
struct Street
{
    Shape line;
    float half = 4.6f;
    float pavement = 3.2f;
    bool walked = false; // nothing drives down it
    bool turn = false;   // a place to turn at its far end
};
struct Town
{
    std::vector<Street> streets;
    // Open places in it (x, y, radius), and which of them has something in its middle
    std::vector<glm::vec3> squares;
    // Where the road out to the land leaves, and which way
    glm::vec2 out{0.0f};
    glm::vec2 way{0.0f, 1.0f};
};

Shape Arc(const glm::vec2& at, float radius, float from, float to, int pieces)
{
    Shape line;
    for (int i = 0; i <= pieces; ++i)
    {
        const float a = glm::radians(glm::mix(from, to, static_cast<float>(i) / static_cast<float>(pieces)));
        line.push_back(at + glm::vec2(std::cos(a), std::sin(a)) * radius);
    }
    return line;
}

// The shapes its streets go in
Town TownOf(int pattern, Random& random, int size)
{
    Town town;
    const float s = size == 0 ? 0.82f : size == 1 ? 0.94f : 1.08f;
    const auto main = [&](Shape line, bool turn = false) { town.streets.push_back({std::move(line), 4.8f, 3.4f, false, turn}); };
    const auto side = [&](Shape line, bool turn = true) { town.streets.push_back({std::move(line), 3.8f, 2.6f, false, turn}); };
    const auto at = [&](float x, float y) { return glm::vec2(x, y) * s; };
    const auto leave = [&](const glm::vec2& way)
    {
        town.out = town.streets.front().line.back();
        town.way = glm::normalize(way);
    };
    switch (pattern)
    {
    case 0: // One long road that bends twice, a lane off it
        main(Curve({at(0, 0), at(0, 48), at(-46, 108), at(-42, 172), at(18, 226), at(24, 300)}));
        side({at(-44, 140), at(-160, 140)});
        if (size > 0)
        {
            side({at(2, 210), at(128, 210)});
        }
        leave({0.1f, 1.0f});
        break;
    case 1: // A ring round a garden
    {
        const glm::vec2 middle = at(0, 122);
        const float r = 62.0f;
        main({at(0, 0), middle - glm::vec2(0.0f, r)});
        main(Arc(middle, r, -90.0f, 270.0f, 40));
        main({middle + glm::vec2(r, 0.0f), middle + glm::vec2(r + 118.0f * s, 0.0f)});
        side({middle - glm::vec2(r, 0.0f), middle - glm::vec2(r + 95.0f * s, 0.0f)});
        if (size > 0)
        {
            side({middle + glm::vec2(0.0f, r), middle + glm::vec2(0.0f, r + 90.0f * s)});
        }
        town.squares.push_back({middle.x, middle.y, r - 9.5f});
        town.out = town.streets[2].line.back();
        town.way = {1.0f, 0.12f};
        break;
    }
    case 2: // A fork, an open place where it parts
        main(Curve({at(0, 74), at(34, 122), at(46, 190), at(44, 282)}));
        main({at(0, 0), at(0, 74)});
        main(Curve({at(0, 74), at(-34, 114), at(-96, 134), at(-186, 134)}), true);
        if (size > 0)
        {
            side({at(45, 226), at(-70, 226)});
        }
        town.squares.push_back({0.0f, 74.0f * s, 20.0f});
        leave({0.0f, 1.0f});
        break;
    case 3: // Back and forth across the slope of it
        main(Curve({at(0, 0), at(0, 40), at(64, 84), at(58, 142), at(-44, 178), at(-60, 238), at(30, 282), at(120, 282)}));
        side({at(-62, 226), at(-160, 226)});
        side({at(62, 112), at(160, 112)});
        leave({1.0f, 0.1f});
        break;
    case 4: // A spine and its ribs, none square to it
        main({at(0, 0), at(0, 300)});
        side({at(0, 78), at(126, 100)});
        side({at(0, 150), at(-132, 174)});
        if (size > 0)
        {
            side({at(0, 226), at(120, 248)});
        }
        leave({0.0f, 1.0f});
        break;
    case 5: // Nothing drives through its middle: a broad walk, the road going round
    {
        const float y0 = 46.0f * s;
        const float y1 = 236.0f * s;
        const float x1 = 86.0f;
        main({{0.0f, 0.0f}, {0.0f, y0}});
        main({{-70.0f * s, y0}, {x1, y0}, {x1, y1}, {-40.0f, y1}});
        town.streets.push_back({{{0.0f, y0}, {0.0f, y1}}, 8.0f, 1.0f, true, false});
        town.out = {x1, y1};
        town.way = {0.6f, 1.0f};
        break;
    }
    case 6: // A crescent across the head of its road
        main({at(0, 0), at(0, 262)});
        main(Curve({at(-170, 66), at(-104, 122), at(0, 150), at(104, 122), at(170, 66)}), true);
        leave({0.0f, 1.0f});
        break;
    default: // A long front along the field, its streets running back from it, none opposite another
        main({at(0, 0), at(0, 58)});
        main({at(-150, 58), at(150, 58)});
        side({at(-78, 58), at(-78, 206)});
        side({at(58, 58), at(58, 236)});
        town.out = at(150, 58);
        town.way = {1.0f, 0.3f};
        break;
    }
    if (random.Chance(0.5f))
    {
        const auto over = [](glm::vec2& p) { p.x = -p.x; };
        for (Street& street : town.streets)
        {
            for (glm::vec2& p : street.line)
            {
                over(p);
            }
        }
        for (glm::vec3& square : town.squares)
        {
            square.x = -square.x;
        }
        over(town.out);
        over(town.way);
    }
    return town;
}
constexpr int kPatterns = 8;

// Lays one out: its pads, its streets, then what stands along them
class Planner
{
public:
    Planner(uint32_t seed, Layout& out, const glm::vec3& ground, const glm::vec3& rock, const OutpostStyle& style)
        : m_random((static_cast<uint64_t>(seed) << 20) ^ 0x4F555450ull), m_out(out), m_ground(ground), m_rock(rock), m_style(style), m_seed(seed)
    {
    }

    void Run()
    {
        Colours();
        m_sternWall = (m_seed * 0x9E3779B1u >> 13 & 7u) < 5u;
        // Until everything traded has a place
        bool planned = false;
        for (int tries = 0; tries < 40 && !planned; ++tries)
        {
            m_taken.clear();
            m_streets.clear();
            m_squares.clear();
            m_pads.clear();
            m_houses.clear();
            m_placed.clear();
            m_out.buildings.clear();
            m_out.stands = StandPlaces{};
            planned = PlanPads(tries) && PlanTown() && PlanHouses();
        }
        PlanRoadOut();
        PlanPlaces();

        OutpostGround& made = m_out.made;
        made.concrete = m_concrete;
        made.warning = m_scheme.warning;
        made.worn = m_style.abandoned ? 0.45f : m_random.Range(0.75f, 1.0f);
        Kit kit{m_out, made, m_style, m_random};
        kit.panel = m_scheme.panel;
        kit.trim = m_scheme.trim;
        kit.warning = m_scheme.warning;
        kit.concrete = m_concrete;
        kit.plate = m_plate;
        kit.top = kS;
        PartBuilder solid{m_out.solid};
        PartBuilder dress{m_out.dressing};
        m_solid = &solid;
        m_dress = &dress;

        // The first put down lies over the rest
        PadMarks(kit);
        Walks();
        for (const Street& street : m_streets)
        {
            if (street.walked)
            {
                made.Bar(Paint::Plaza, street.line.front(), street.line.back(), street.half * 2.0f + 2.0f);
                continue;
            }
            made.roads.push_back({street.line, street.half, street.pavement});
            if (street.turn)
            {
                made.turns.push_back({street.line.back(), street.half + 5.5f, street.pavement});
            }
        }
        made.Carriageways();
        Driveways();
        made.Pavements();
        for (const Placed& each : m_placed)
        {
            Place(kit, each);
        }
        for (const glm::vec3& square : m_squares)
        {
            Square(kit, square);
        }
        Fronts();
        for (const Pad& pad : m_pads)
        {
            made.Put(Paint::Pad, pad.Outline(0.0f));
        }
        for (const Pad& pad : m_pads)
        {
            made.Put(Paint::Apron, pad.Outline(kApron));
        }
        for (const auto& [from, to] : m_strips)
        {
            made.Bar(Paint::Apron, from, to, 14.0f);
        }
        // Only over what is bare: the concrete and the pavements are walked on as they are
        for (const Shape& walk : m_walks)
        {
            made.Way(Paint::Path, walk, 2.4f, true);
        }
        Pads(kit);
        Houses(kit);
        Stock(kit);
        Streets(kit);
        // Slits shut, and the corners between pieces eased
        made.Fill(Paint::Plaza, 2.6f);
        made.Draw(kS, kG, m_out.solid);

        const glm::vec4 bounds = made.Bounds();
        m_out.slab = bounds;
        m_out.levelled = made.Rects(8.0f);
        RoadOut(kit);
        Fence();
        Outskirts();
        Windsock();
        if (m_style.abandoned)
        {
            for (Sign& sign : m_out.signs)
            {
                sign.dark = true;
            }
        }
        if (m_out.lamps.size() > kMaxLamps)
        {
            m_out.lamps.resize(kMaxLamps);
        }
    }

private:
    struct House_
    {
        Building building;
        // Where its way in comes to the street, and which way the street is from it
        glm::vec2 street{0.0f};
    };

    void Colours()
    {
        m_scheme = kSchemes[m_random.Int(0, static_cast<int>(std::size(kSchemes)) - 1)];
        m_concrete = glm::vec3(0.42f, 0.41f, 0.38f) * m_random.Range(0.85f, 1.1f);
        if (m_style.standard)
        {
            // CIRRA's own, everywhere the same
            m_scheme = kSchemes[0];
            m_concrete = {0.42f, 0.41f, 0.38f};
        }
        static constexpr Rgb kPlates[] = {{28, 52, 92}, {24, 76, 58}, {32, 35, 38}, {214, 214, 206}, {206, 158, 34}, {118, 38, 30}, {58, 66, 74}, {92, 62, 36}};
        m_plate = m_style.standard ? kPlates[2] : kPlates[m_random.Int(0, static_cast<int>(std::size(kPlates)) - 1)];
        if (m_style.abandoned)
        {
            m_scheme.panel = glm::mix(m_scheme.panel * 0.72f, glm::vec3(0.36f, 0.22f, 0.14f), 0.15f);
            m_scheme.warning *= 0.6f;
            m_concrete *= 0.8f;
        }
        const float big = m_random.Unit();
        m_size = m_style.abandoned ? (big < 0.55f ? 0 : 1) : m_style.standard ? (big < 0.45f ? 1 : 2) : (big < 0.3f ? 0 : big < 0.75f ? 1 : 2);
    }

    // Where nothing may stand

    // Any pad may be the one the crew comes down on
    bool NearCamera(const glm::vec2& at, float reach) const
    {
        return std::any_of(m_pads.begin(), m_pads.end(), [&](const Pad& pad)
                           { return std::any_of(std::begin(kCameras), std::end(kCameras), [&](const glm::vec2& camera) { return glm::distance(pad.Ship() + camera, at) < reach; }); });
    }
    static glm::vec4 BoundsOf(const Shape& shape)
    {
        glm::vec4 b{1.0e9f, 1.0e9f, -1.0e9f, -1.0e9f};
        for (const glm::vec2& p : shape)
        {
            b = {std::min(b.x, p.x), std::min(b.y, p.y), std::max(b.z, p.x), std::max(b.w, p.y)};
        }
        return b;
    }
    static bool Clear(const Shape& a, const Shape& b, float gap)
    {
        const glm::vec4 p = BoundsOf(a);
        const glm::vec4 q = BoundsOf(b);
        return p.x > q.z + gap || q.x > p.z + gap || p.y > q.w + gap || q.y > p.w + gap || Apart(a, b, gap);
    }
    bool OffStreets(const Shape& shape, float gap) const
    {
        for (const Street& street : m_streets)
        {
            for (size_t k = 0; k + 1 < street.line.size(); ++k)
            {
                if (!Clear(shape, BarOf(street.line[k], street.line[k + 1], 2.0f * (street.half + street.pavement)), gap))
                {
                    return false;
                }
            }
            if (street.turn)
            {
                const glm::vec2 end = street.line.back();
                const float r = street.half + 5.5f + street.pavement;
                if (!Clear(shape, BoxOf({end.x - r, end.y - r, end.x + r, end.y + r}), gap))
                {
                    return false;
                }
            }
        }
        for (const glm::vec3& square : m_squares)
        {
            Shape round;
            for (int i = 0; i < 12; ++i)
            {
                const float a = 6.2831853f * static_cast<float>(i) / 12.0f;
                round.push_back(glm::vec2(square) + glm::vec2(std::cos(a), std::sin(a)) * square.z);
            }
            if (!Clear(shape, round, gap))
            {
                return false;
            }
        }
        return true;
    }
    bool OffPads(const Shape& shape, float gap) const
    {
        for (const Pad& pad : m_pads)
        {
            if (!Clear(shape, pad.Outline(kApron), gap))
            {
                return false;
            }
        }
        return std::all_of(m_strips.begin(), m_strips.end(), [&](const auto& strip) { return Clear(shape, BarOf(strip.first, strip.second, 14.0f), gap); });
    }
    // The way the ship comes in, and what looks at it standing there
    bool OutOfTheWay(const Shape& shape, bool tall) const
    {
        const float wide = tall ? 90.0f : 30.0f;
        const glm::vec4 b = BoundsOf(shape);
        for (const Pad& pad : m_pads)
        {
            const glm::vec2 ship = pad.Ship();
            if (!Clear(shape, BoxOf({ship.x - wide, -3000.0f, ship.x + wide, ship.y - 60.0f}), 0.0f))
            {
                return false;
            }
            for (const glm::vec2& each : kCameras)
            {
                const glm::vec2 camera = ship + each;
                if (glm::distance(glm::clamp(camera, glm::vec2(b.x, b.y), glm::vec2(b.z, b.w)), camera) < 12.0f)
                {
                    return false;
                }
            }
        }
        return true;
    }
    bool Free(const Shape& shape, float gap, bool tall) const
    {
        return OutOfTheWay(shape, tall) && std::all_of(m_taken.begin(), m_taken.end(), [&](const Shape& other) { return Clear(shape, other, gap); }) && OffPads(shape, 4.0f) &&
               OffStreets(shape, 0.8f);
    }

    // The pads

    // In a row, each its own shape and big enough for any ship, their sterns in line along one road
    bool PlanPads(int tries)
    {
        // The first few tries as it was first thought of
        if (tries % 6 == 0)
        {
            m_pattern = m_random.Int(0, kPatterns - 1);
        }
        m_strips.clear();
        const int many = m_size == 0 ? 2 : m_size == 1 ? m_random.Int(2, 3) : m_random.Int(3, 4);
        const float apart = m_random.Range(5.0f, 11.0f);
        int form = m_random.Int(0, 4);
        for (int i = 0; i < many; ++i)
        {
            Pad pad;
            switch (form)
            {
            case 0: pad = {Pad::Form::Square, kPadMiddle, {24.0f, 37.0f}, 7.0f}; break;
            case 1: pad = {Pad::Form::Cut, kPadMiddle, {26.0f, 39.0f}, 14.0f}; break;
            case 2: pad = {Pad::Form::Long, kPadMiddle, {27.0f, 46.0f}, 0.0f}; break;
            case 3: pad = {Pad::Form::Round, kPadMiddle, {40.0f, 40.0f}, 0.0f}; break;
            default: pad = {Pad::Form::Cut, kPadMiddle, {29.0f, 42.0f}, 23.0f}; break;
            }
            form = (form + m_random.Int(1, 4)) % 5;
            if (i > 0)
            {
                const Pad& last = m_pads.back();
                pad.at = {last.at.x + last.half.x + pad.half.x + 2.0f * kApron + apart, last.at.y + last.half.y - pad.half.y};
                m_strips.emplace_back(glm::vec2(last.at.x, kPadMiddle.y), glm::vec2(pad.at.x, kPadMiddle.y));
            }
            m_pads.push_back(pad);
        }
        return true;
    }

    // The road along behind the pads
    static constexpr float kFrontHalf = 4.4f;
    static constexpr float kFrontPavement = 3.0f;

    bool PlanTown()
    {
        const Town town = TownOf(m_pattern, m_random, m_size);
        const Pad& first = m_pads.front();
        const Pad& last = m_pads.back();
        const float left = first.at.x - first.half.x * 0.4f;
        const float right = last.at.x + last.half.x * 0.4f;
        // Its turning places clear of the aprons
        m_front = first.at.y + first.half.y + kApron + kFrontHalf + 5.5f + kFrontPavement + 0.6f;
        const glm::vec2 anchor{(left + right) * 0.5f + m_random.Range(-0.32f, 0.32f) * (right - left), m_front};
        m_entry = anchor;
        // Drawn out or in each way, but for the one round a circle
        const glm::vec2 drawn = m_pattern == 1 ? glm::vec2(1.0f) : glm::vec2(m_random.Range(0.9f, 1.3f), m_random.Range(0.92f, 1.22f));
        const auto place = [&](const glm::vec2& p, float off) { return anchor + glm::vec2(-p.x * drawn.x, p.y * drawn.y + off); };
        // Pushed out until none of the rest runs along beside it
        for (float off = 0.0f; off < 60.0f; off += 4.0f)
        {
            std::vector<Street> streets = town.streets;
            bool clear = true;
            for (Street& street : streets)
            {
                for (glm::vec2& p : street.line)
                {
                    p = place(p, off);
                }
                // The one that starts there reaches it however far out it is
                if (glm::distance(street.line.front(), place({0.0f, 0.0f}, off)) < 0.1f && off > 0.0f)
                {
                    street.line.insert(street.line.begin(), anchor);
                }
                for (size_t k = 0; k + 1 < street.line.size(); ++k)
                {
                    const float length = glm::distance(street.line[k], street.line[k + 1]);
                    for (float t = 0.0f; t <= length; t += 4.0f)
                    {
                        const glm::vec2 p = glm::mix(street.line[k], street.line[k + 1], t / std::max(length, 0.01f));
                        clear = clear && (std::abs(p.x - anchor.x) <= 2.0f || p.y > anchor.y + 44.0f);
                    }
                }
            }
            if (!clear)
            {
                continue;
            }
            // Every other street off its own frontage
            m_streets = std::move(streets);
            m_streets.push_back({{anchor, {left, m_front}}, kFrontHalf, kFrontPavement, false, true});
            m_streets.push_back({{anchor, {right, m_front}}, kFrontHalf, kFrontPavement, false, true});
            for (const glm::vec3& square : town.squares)
            {
                const glm::vec2 at = place(glm::vec2(square), off);
                m_squares.emplace_back(at.x, at.y, square.z);
            }
            m_roadOut = place(town.out, off);
            m_roadWay = {-town.way.x, town.way.y};
            return true;
        }
        return false;
    }

    // The buildings

    // Every so far along both sides of every street: a place on its middle, which way is out from it, and how wide it is there
    template <typename Take> void Along(float every, Take take) const
    {
        for (size_t s = 0; s < m_streets.size(); ++s)
        {
            const Street& street = m_streets[s];
            float left = every * 0.5f;
            for (size_t k = 0; k + 1 < street.line.size(); ++k)
            {
                const glm::vec2 a = street.line[k];
                const glm::vec2 b = street.line[k + 1];
                const float length = glm::distance(a, b);
                const glm::vec2 way = (b - a) / std::max(length, 1.0e-3f);
                float t = left;
                for (; t < length; t += every)
                {
                    const glm::vec2 on = a + way * t;
                    take(street, on, glm::vec2(-way.y, way.x));
                    take(street, on, glm::vec2(way.y, -way.x));
                }
                left = t - length;
            }
        }
    }

    bool PlaceHouse(Building& building, glm::vec2& street, float nearWeight)
    {
        float best = 1.0e9f;
        Lot kept;
        Along(6.0f,
              [&](const Street& each, const glm::vec2& on, const glm::vec2& out)
              {
                  int facing = 0;
                  for (int f = 1; f < 4; ++f)
                  {
                      facing = glm::dot(kFacing[f], -out) > glm::dot(kFacing[facing], -out) ? f : facing;
                  }
                  if (glm::dot(kFacing[facing], -out) < 0.86f)
                  {
                      return;
                  }
                  const glm::vec2 back = -kFacing[facing];
                  const float cost = glm::distance(on, m_entry) * nearWeight + m_random.Range(0.0f, 60.0f);
                  if (cost >= best)
                  {
                      return;
                  }
                  Lot lot;
                  lot.facing = facing;
                  lot.length = LengthOf(building.along);
                  lot.depth = LengthOf(building.deep);
                  for (float off = 5.5f; off < 22.0f; off += 1.5f)
                  {
                      const glm::vec2 front = on + back * (each.half + each.pavement + off);
                      lot.origin = facing < 2 ? glm::vec2(front.x, front.y - lot.length * 0.5f) : glm::vec2(front.x - lot.length * 0.5f, front.y);
                      const glm::vec4 rect = lot.Rect();
                      // The ground kept round it
                      const Shape around = BoxOf(rect + glm::vec4(-3.5f, -3.5f, 3.5f, 3.5f));
                      if (Free(around, 0.5f, true))
                      {
                          if (cost + off * 3.0f < best)
                          {
                              best = cost + off * 3.0f;
                              kept = lot;
                              street = on;
                          }
                          return;
                      }
                  }
              });
        if (best > 1.0e8f)
        {
            return false;
        }
        building.lot = kept;
        const glm::vec4 rect = kept.Rect();
        m_taken.push_back(BoxOf(rect + glm::vec4(-3.5f, -3.5f, 3.5f, 3.5f)));
        // And before its door
        const glm::vec3 a = kept.At(building.DoorAt() - 7.0f, 0.0f, -3.5f);
        const glm::vec3 b = kept.At(building.DoorAt() + 7.0f, 0.0f, -14.0f);
        m_taken.push_back(BoxOf({std::min(a.x, b.x), std::min(a.z, b.z), std::max(a.x, b.x), std::max(a.z, b.z)}));
        return true;
    }

    bool PlanHouses()
    {
        const auto label = [&](const std::vector<std::string>& names, const std::string& otherwise) { return Label(names, otherwise); };
        m_labels = {"STORES", "WORKSHOP", "SHIPYARD"};
        std::vector<Building> wanted;
        const int high = m_size == 2 ? 3 : 2;
        // One of them, or two at a big one, built round a concourse. The rest are each their own shape
        const int first = m_random.Int(0, 4);
        const int second = m_size == 2 && m_random.Chance(0.6f) ? (first + m_random.Int(1, 4)) % 5 : -1;
        const int looks = m_random.Int(0, 20);
        // A shape and a roof once each before any comes again
        std::vector<int> cuts{0, 1, 2, 3, 6, 8, 9};
        std::vector<Building::Top> tops{Building::Top::None, Building::Top::Gable, Building::Top::Barrels, Building::Top::Sawtooth, Building::Top::Lean};
        const auto shuffle = [&](auto& these)
        {
            for (size_t k = these.size(); k > 1; --k)
            {
                std::swap(these[k - 1], these[static_cast<size_t>(m_random.Int(0, static_cast<int>(k) - 1))]);
            }
        };
        shuffle(cuts);
        shuffle(tops);
        std::vector<Building::Front> fronts;
        for (int k = 0; k < static_cast<int>(Building::Front::Count); ++k)
        {
            fronts.push_back(static_cast<Building::Front>(k));
        }
        shuffle(fronts);
        size_t roofs = 0;
        size_t shapes = 0;
        const auto want = [&](House theme, int trades, const std::string& name)
        {
            Building building;
            building.theme = theme;
            building.trades = trades;
            building.label = name;
            building.look = looks + static_cast<int>(wanted.size());
            building.mall = static_cast<int>(wanted.size()) == first || static_cast<int>(wanted.size()) == second;
            const bool hall = theme == House::Store || theme == House::Workshop || theme == House::Yard || theme == House::Works;
            if (building.mall)
            {
                building.along = (trades != 0 ? 17 : 16) + m_random.Int(0, 2);
                building.deep = trades != 0 ? 17 : 15;
                building.storeys = theme == House::Operations ? 3 : 2;
                building.door = building.along / 2;
            }
            else if (hall)
            {
                building.along = m_random.Int(12, 17);
                building.deep = m_random.Int(11, 14);
                building.storeys = 2;
                building.door = m_random.Chance(0.5f) ? m_random.Int(3, building.along / 2) : m_random.Int(building.along / 2, building.along - 4);
                building.cut = m_random.Int(0, 2) == 0 ? 0 : m_random.Chance(0.5f) ? 1 : 8;
                building.top = tops[roofs++ % tops.size()];
            }
            else
            {
                building.along = m_random.Int(13, 20);
                building.deep = m_random.Int(7, 9);
                building.storeys = theme == House::Operations ? (m_size == 0 ? 2 : 3) : theme == House::Quarters ? high : m_random.Int(2, 3);
                building.door = building.along / 2 + m_random.Int(-1, 1);
                building.cut = cuts[shapes++ % cuts.size()];
                // Its front cut at both ends only where no stairs come down there
                building.cut = building.storeys > 2 ? building.cut & ~4 : building.cut;
                building.top = tops[roofs++ % tops.size()];
            }
            if (!building.mall && !fronts.empty())
            {
                // The frame goes up past the edge of a flat roof, and the fins shade windows upstairs
                const auto fits = std::find_if(fronts.begin(), fronts.end(), [&](Building::Front each) { return (each != Building::Front::Frame || building.top == Building::Top::None) && (each != Building::Front::Fins || !hall); });
                if (fits != fronts.end())
                {
                    building.front = *fits;
                    fronts.erase(fits);
                }
            }
            wanted.push_back(std::move(building));
        };
        want(House::Operations, 0, m_style.operations);
        want(House::Store, 2, "STORES");
        want(House::Workshop, 1, "WORKSHOP");
        want(House::Yard, 4, "SHIPYARD");
        want(House::Quarters, 0, label(m_style.habitats, "CREW QUARTERS"));
        for (int k = 0; k < m_size; ++k)
        {
            const House theme = m_random.Chance(0.5f) ? House::Offices : House::Works;
            want(theme, 0, label(m_style.blocks, theme == House::Offices ? "OFFICES" : "WORKS"));
        }
        for (Building& building : wanted)
        {
            const bool needed = building.trades != 0 || building.theme == House::Operations;
            glm::vec2 street{0.0f};
            if (!PlaceHouse(building, street, building.trades != 0 ? 1.0f : building.theme == House::Operations ? 0.5f : 0.2f))
            {
                if (needed)
                {
                    return false;
                }
                continue;
            }
            bool made = false;
            for (uint32_t tries = 0; tries < 24 && !made; ++tries)
            {
                made = GoInto(building, m_scheme, m_seed * 2654435761u ^ ((static_cast<uint32_t>(building.theme) + 1u) * 0x3A11u + tries * 0x9E37u), m_style.abandoned, m_out);
            }
            if (made)
            {
                m_houses.push_back({building, street});
            }
            else if (needed)
            {
                return false;
            }
        }
        return true;
    }

    std::string Label(const std::vector<std::string>& names, const std::string& otherwise)
    {
        const size_t start = names.empty() ? 0 : static_cast<size_t>(m_random.Int(0, static_cast<int>(names.size()) - 1));
        for (size_t i = 0; i < names.size(); ++i)
        {
            const std::string& name = names[(start + i) % names.size()];
            if (std::find(m_labels.begin(), m_labels.end(), name) == m_labels.end())
            {
                m_labels.push_back(name);
                return name;
            }
        }
        return otherwise;
    }

    // What else there is, in the room they leave
    void PlanPlaces()
    {
        std::vector<Placed> wanted;
        const auto hall = [&](Placed::What what, float wide, float deep, const std::string& name, int kind = 0, bool tall = false)
        {
            Placed each;
            each.what = what;
            each.kind = kind;
            each.wide = wide;
            each.deep = deep;
            each.name = name;
            each.tall = tall;
            wanted.push_back(each);
        };
        const auto area = [&](Area kind)
        {
            const OutpostAreas::Size size = OutpostAreas::SizeOf(kind);
            hall(Placed::What::Area, size.wide, size.deep, OutpostAreas::NameOf(kind), static_cast<int>(kind), size.tall);
            wanted.back().front = 1.0f;
        };
        // Its areas, none twice, the ones this one is known for first
        std::vector<Area> areas;
        for (int k = 0; k < static_cast<int>(Area::Count); ++k)
        {
            // Nobody shoots in among the buildings: that is out at the end of the road
            if (static_cast<Area>(k) != Area::Range)
            {
                areas.push_back(static_cast<Area>(k));
            }
        }
        for (size_t k = areas.size(); k > 1; --k)
        {
            std::swap(areas[k - 1], areas[static_cast<size_t>(m_random.Int(0, static_cast<int>(k) - 1))]);
        }
        const int howMany = m_size == 0 ? 5 : m_size == 1 ? 7 : 9;
        // Its halls
        std::vector<int> halls{0, 0, 1, 2, 3, 4, 5, 6};
        for (size_t k = halls.size(); k > 1; --k)
        {
            std::swap(halls[k - 1], halls[static_cast<size_t>(m_random.Int(0, static_cast<int>(k) - 1))]);
        }
        const int many = m_size == 0 ? 4 : m_size == 1 ? 5 : 7;
        for (int k = 0; k < std::max(howMany, many); ++k)
        {
            if (k < howMany && areas[static_cast<size_t>(k)] != m_far.first)
            {
                area(areas[static_cast<size_t>(k)]);
            }
            if (k >= many)
            {
                continue;
            }
            switch (halls[static_cast<size_t>(k)])
            {
            case 0: hall(Placed::What::Hangar, 2.0f * static_cast<float>(m_random.Int(9, 14)), 2.0f * static_cast<float>(m_random.Int(11, 17)), Label(m_style.sheds, ""), m_random.Int(0, 3), true); break;
            case 1:
            {
                const float r = m_random.Range(9.0f, 14.0f);
                hall(Placed::What::Dome, r * 2.0f + 1.0f, r * 2.0f + 1.0f, "");
                break;
            }
            case 2: hall(Placed::What::Tower, OutpostHalls::kTowerTop + 0.6f, OutpostHalls::kTowerTop + 0.6f, m_style.comms == "NAVIGATION RELAY" ? "CONTROL" : "TOWER", m_random.Int(2, 4), true); break;
            case 3: hall(Placed::What::Cabin, 9.0f, 7.0f, "CANTEEN", static_cast<int>(OutpostHalls::Room::Canteen)); break;
            case 4: hall(Placed::What::Hut, 9.0f, 14.0f, Label(m_style.habitats, ""), m_random.Int(0, 1)); break;
            case 5:
            {
                const int rows = m_random.Int(1, 3);
                const int long_ = m_random.Int(2, 3);
                hall(Placed::What::Modules, 6.0f * static_cast<float>(rows) + 1.0f, 2.8f + 7.7f * static_cast<float>(long_), Label(m_style.habitats, ""), rows * 8 + long_);
                break;
            }
            default: hall(Placed::What::Cabin, 6.4f, 5.0f, "", static_cast<int>(m_random.Chance(0.5f) ? OutpostHalls::Room::Watch : OutpostHalls::Room::Comms)); break;
            }
        }
        // One by the road where it comes in
        hall(Placed::What::Cabin, 5.0f, 4.4f, "", static_cast<int>(OutpostHalls::Room::Gate));
        for (Placed& each : wanted)
        {
            PlacePlace(each);
        }
    }

    static Shape Around(const Placed& each, float grow)
    {
        const glm::vec2 back{std::sin(glm::radians(each.yaw)), std::cos(glm::radians(each.yaw))};
        const glm::vec2 right{back.y, -back.x};
        const float half = each.wide * 0.5f + grow;
        const glm::vec2 a = each.at - back * (each.front + grow * 0.2f);
        const glm::vec2 b = each.at + back * (each.deep + grow);
        return {a - right * half, a + right * half, b + right * half, b - right * half};
    }

    void PlacePlace(Placed& each)
    {
        float best = 1.0e9f;
        Placed kept = each;
        const bool gate = each.what == Placed::What::Cabin && each.kind == static_cast<int>(OutpostHalls::Room::Gate);
        Along(5.0f,
              [&](const Street& street, const glm::vec2& on, const glm::vec2& out)
              {
                  const float cost = (gate ? glm::distance(on, m_roadOut) : 0.0f) + m_random.Range(0.0f, 100.0f);
                  if (cost >= best || street.walked)
                  {
                      return;
                  }
                  Placed here = each;
                  here.yaw = std::atan2(out.x, out.y) * kDegrees;
                  for (float off = 0.9f; off < 7.0f; off += 2.0f)
                  {
                      here.at = on + out * (street.half + street.pavement + here.front + off);
                      if (Free(Around(here, 1.0f), 0.6f, here.tall))
                      {
                          best = cost;
                          kept = here;
                          return;
                      }
                  }
              });
        if (best > 1.0e8f)
        {
            return;
        }
        m_taken.push_back(Around(kept, 1.0f));
        m_placed.push_back(kept);
    }

    // The road in from the land, where nothing else has been put
    void PlanRoadOut()
    {
        static constexpr Area kFar[] = {Area::Drill, Area::Wells, Area::OldPad, Area::Drill, Area::Wells, Area::OldPad, Area::Headframe, Area::Boneyard, Area::Comms, Area::Range};
        m_far.first = Area::Count;
        for (int tries = 0; tries < 300; ++tries)
        {
            // Closer in, the longer nothing is found for it
            const float room = tries < 100 ? 1.0f : tries < 200 ? 0.6f : 0.3f;
            const Area far = kFar[m_random.Int(0, static_cast<int>(std::size(kFar)) - 1)];
            const OutpostAreas::Size size = OutpostAreas::SizeOf(far);
            Shape line{m_roadOut};
            glm::vec2 way = glm::normalize(m_roadWay);
            const float bend = m_random.Range(-0.13f, 0.13f) * (2.0f - room);
            const float length = 20.0f * static_cast<float>(m_random.Int(tries < 100 ? 5 : 3, 7));
            glm::vec2 at = m_roadOut;
            for (float run = 0.0f; run < length; run += 20.0f)
            {
                at += way * 20.0f;
                line.push_back(at);
                const float a = bend + m_random.Range(-0.08f, 0.08f);
                way = {std::cos(a) * way.x - std::sin(a) * way.y, std::sin(a) * way.x + std::cos(a) * way.y};
            }
            bool clear = true;
            for (size_t k = 0; clear && k + 1 < line.size(); ++k)
            {
                const Shape piece = BarOf(line[k], line[k + 1], 12.0f);
                clear = OutOfTheWay(piece, false) && OffPads(piece, 6.0f) && (k == 0 || OffStreets(piece, 1.0f)) &&
                        std::all_of(m_taken.begin(), m_taken.end(), [&](const Shape& other) { return Clear(piece, other, 0.5f); });
            }
            // And what it goes to
            const glm::vec2 back = glm::normalize(line.back() - line[line.size() - 2]);
            Placed place;
            place.wide = size.wide;
            place.deep = size.deep;
            place.at = line.back() + back * 2.0f;
            place.yaw = std::atan2(back.x, back.y) * kDegrees;
            const Shape around = Around(place, 3.0f);
            clear = clear && OutOfTheWay(around, size.tall) && OffPads(around, 25.0f * room) && OffStreets(around, 25.0f * room) &&
                    std::all_of(m_taken.begin(), m_taken.end(), [&](const Shape& other) { return Clear(around, other, 12.0f * room); });
            if (!clear)
            {
                continue;
            }
            for (size_t k = 0; k + 1 < line.size(); ++k)
            {
                m_taken.push_back(BarOf(line[k], line[k + 1], 12.0f));
            }
            m_roadLine = std::move(line);
            m_taken.push_back(around);
            m_far = {far, place};
            return;
        }
    }

    // The ground

    static void Band(OutpostGround& made, Paint kind, const Pad& pad, float from, float to)
    {
        const Shape a = pad.Outline(from);
        const Shape b = pad.Outline(to);
        for (size_t i = 0; i < a.size(); ++i)
        {
            const size_t j = (i + 1) % a.size();
            made.Put(kind, {a[i], a[j], b[j], b[i]});
        }
    }
    // A figure painted on the ground in one line, `high` from top to bottom, `up` the way its top is
    static void Figure(OutpostGround& made, int figure, const glm::vec2& middle, float high, const glm::vec2& up)
    {
        const float t = high * 0.17f;
        const float w = high * 0.56f * 0.5f - t * 0.5f;
        const float h = high * 0.5f - t * 0.5f;
        const float c = high * 0.15f;
        std::vector<Shape> lines;
        const Shape ring{{-w + c, -h}, {w - c, -h}, {w, -h + c}, {w, h - c}, {w - c, h}, {-w + c, h}, {-w, h - c}, {-w, -h + c}, {-w + c, -h}};
        switch (figure)
        {
        case 0: lines = {ring}; break;
        case 1: lines = {{{-w * 0.55f, h - c * 1.1f}, {w * 0.15f, h}, {w * 0.15f, -h}}}; break;
        case 2: lines = {{{-w, h - c}, {-w + c, h}, {w - c, h}, {w, h - c}, {w, c * 0.5f}, {-w, -h + c * 0.7f}, {-w, -h}, {w, -h}}}; break;
        case 3:
            lines = {{{-w, h - c}, {-w + c, h}, {w - c, h}, {w, h - c}, {w, c}, {w - c, 0.0f}, {-w * 0.2f, 0.0f}}, {{w - c, 0.0f}, {w, -c}, {w, -h + c}, {w - c, -h}, {-w + c, -h}, {-w, -h + c}}};
            break;
        case 4: lines = {{{w * 0.45f, -h}, {w * 0.45f, h}, {w * 0.1f, h}, {-w, -h * 0.3f}, {w * 1.1f, -h * 0.3f}}}; break;
        case 5: lines = {{{w, h}, {-w, h}, {-w, h * 0.16f}, {w - c, h * 0.16f}, {w, h * 0.16f - c}, {w, -h + c}, {w - c, -h}, {-w + c, -h}, {-w, -h + c}}}; break;
        case 6: lines = {{{w, h - c}, {w - c, h}, {-w + c, h}, {-w, h - c}, {-w, -h + c}, {-w + c, -h}, {w - c, -h}, {w, -h + c}, {w, h * 0.1f - c}, {w - c, h * 0.1f}, {-w, h * 0.1f}}}; break;
        case 7: lines = {{{-w, h}, {w, h}, {w, h - c}, {-w * 0.2f, -h}}}; break;
        case 8: lines = {ring, {{-w, 0.0f}, {w, 0.0f}}}; break;
        default: lines = {{{-w, -h + c}, {-w + c, -h}, {w - c, -h}, {w, -h + c}, {w, h - c}, {w - c, h}, {-w + c, h}, {-w, h - c}, {-w, -h * 0.1f + c}, {-w + c, -h * 0.1f}, {w, -h * 0.1f}}}; break;
        }
        const glm::vec2 right{-up.y, up.x};
        const auto at = [&](const glm::vec2& p) { return middle + right * p.x + up * p.y; };
        for (const Shape& line : lines)
        {
            const size_t n = line.size();
            const bool closed = glm::distance(line.front(), line.back()) < 1.0e-4f;
            for (size_t i = 0; i + 1 < n; ++i)
            {
                made.Bar(Paint::White, at(line[i]), at(line[i + 1]), t);
                if (i > 0 || closed)
                {
                    made.Disc(Paint::White, at(line[i]), t * 0.5f, 24);
                }
            }
        }
    }
    void PadMarks(Kit& kit)
    {
        OutpostGround& made = kit.ground;
        const int number = m_random.Int(1, 5);
        for (size_t p = 0; p < m_pads.size(); ++p)
        {
            const Pad& pad = m_pads[p];
            const glm::vec2 ship = pad.Ship();
            const glm::vec2 c = pad.at;
            // Across to the ship's side from where the walk comes on to it
            const float port = c.x - pad.Across(ship.y + kCross);
            for (const float z : {KestrelStation::kCrossFrom, KestrelStation::kCrossTo})
            {
                made.Rect(Paint::White, {port + 1.6f, ship.y + z - 0.1f, ship.x - 12.6f, ship.y + z + 0.1f});
            }
            for (float x = port + 2.4f; x < ship.x - 13.6f; x += 1.6f)
            {
                made.Rect(Paint::White, {x, ship.y + KestrelStation::kCrossFrom + 0.5f, x + 0.6f, ship.y + KestrelStation::kCrossTo - 0.5f});
            }
            Band(made, Paint::Warning, pad, -1.4f, -0.5f);
            // An L at each corner of where a ship stands
            constexpr float kU = 18.5f;
            constexpr float kV = 31.0f;
            for (const float sx : {-1.0f, 1.0f})
            {
                for (const float sz : {-1.0f, 1.0f})
                {
                    made.Bar(Paint::White, c + glm::vec2(sx * (kU + 0.2f), sz * kV), c + glm::vec2(sx * (kU - 4.0f), sz * kV), 0.4f);
                    made.Bar(Paint::White, c + glm::vec2(sx * kU, sz * (kV - 0.2f)), c + glm::vec2(sx * kU, sz * (kV - 4.0f)), 0.4f);
                }
            }
            // Its number before the bow and behind the stern, each to be read from that side of it
            const float room = pad.half.y - 1.4f - 29.4f;
            const float high = std::clamp(room - 1.6f, 4.2f, 7.5f);
            for (const float s : {-1.0f, 1.0f})
            {
                const glm::vec2 middle = c + glm::vec2(0.0f, s * (pad.half.y - 1.4f - room * 0.5f));
                const glm::vec2 up{0.0f, -s};
                const glm::vec2 right{-up.y, up.x};
                const float apart = high * 0.36f;
                Figure(made, 0, middle - right * apart, high, up);
                Figure(made, (number + static_cast<int>(p)) % 10, middle + right * apart, high, up);
                // A bar either side of it
                for (const float e : {-1.0f, 1.0f})
                {
                    made.Bar(Paint::White, middle + right * (e * (high * 0.9f)), middle + right * (e * (high * 0.9f + 2.6f)), 0.4f);
                }
            }
            // A line out ahead of it across the apron
            made.Rect(Paint::White, {c.x - 0.2f, c.y - pad.half.y - kApron + 1.0f, c.x + 0.2f, c.y - pad.half.y - 1.2f});
        }
        // And along the strips
        for (const auto& [from, to] : m_strips)
        {
            const float length = glm::distance(from, to);
            const glm::vec2 way = (to - from) / std::max(length, 1.0f);
            for (float t = 0.0f; t < length; t += 6.0f)
            {
                const glm::vec2 a = from + way * t;
                const glm::vec2 b = from + way * std::min(t + 3.0f, length);
                if (std::all_of(m_pads.begin(), m_pads.end(), [&](const Pad& pad) { return pad.Off(a) > 0.5f && pad.Off(b) > 0.5f; }))
                {
                    made.Bar(Paint::Warning, a, b, 0.3f);
                }
            }
        }
    }

    static constexpr float kWalkOut = kApron * 0.55f;
    // Round a pad on foot from one place to another, the shorter way with nothing in it
    Shape WalkRound(const Pad& pad, const glm::vec2& start, const glm::vec2& end) const
    {
        const Shape edge = pad.Outline(kWalkOut);
        // Its edge in short steps
        Shape round;
        for (size_t i = 0; i < edge.size(); ++i)
        {
            const glm::vec2 a = edge[i];
            const glm::vec2 b = edge[(i + 1) % edge.size()];
            const int steps = std::max(1, static_cast<int>(glm::distance(a, b) / 1.5f));
            for (int k = 0; k < steps; ++k)
            {
                round.push_back(glm::mix(a, b, static_cast<float>(k) / static_cast<float>(steps)));
            }
        }
        const auto nearest = [&](const glm::vec2& p)
        {
            size_t best = 0;
            for (size_t i = 0; i < round.size(); ++i)
            {
                best = glm::distance(round[i], p) < glm::distance(round[best], p) ? i : best;
            }
            return static_cast<int>(best);
        };
        const auto count = static_cast<int>(round.size());
        const int from = nearest(start);
        const int to = nearest(end);
        Shape best;
        size_t shortest = 0;
        for (const int step : {1, -1})
        {
            Shape way;
            size_t length = 0;
            for (int i = from;; i = (i + step + count) % count)
            {
                const glm::vec2& p = round[static_cast<size_t>(i)];
                way.push_back(p);
                length += m_sternWall && p.y > pad.at.y + pad.half.y && std::abs(p.x - pad.at.x) < 17.0f ? 1000u : 1u;
                if (i == to)
                {
                    break;
                }
            }
            if (best.empty() || length < shortest)
            {
                best = std::move(way);
                shortest = length;
            }
        }
        return best;
    }
    // Straight stretches as one
    static Shape Straight(const Shape& line)
    {
        Shape out;
        for (const glm::vec2& p : line)
        {
            if (!out.empty() && glm::distance(p, out.back()) < 0.01f)
            {
                continue;
            }
            if (out.size() >= 2 && glm::dot(glm::normalize(out[out.size() - 1] - out[out.size() - 2]), glm::normalize(p - out.back())) > 0.99999f)
            {
                out.back() = p;
                continue;
            }
            out.push_back(p);
        }
        return out;
    }
    // On foot from where each ship stands, round its pad and across to the road behind it
    void Walks()
    {
        const auto walk = [&](const Shape& line)
        {
            Shape made = Straight(line);
            m_walks.push_back(std::move(made));
        };
        for (const Pad& pad : m_pads)
        {
            const float z = pad.Ship().y + kCross;
            const glm::vec2 port{pad.at.x - pad.Across(z) - kWalkOut, z};
            // Down its port side, off the rim clear of the blast wall, and over the grass
            Shape way{port + glm::vec2(kWalkOut + 0.6f, 0.0f), port};
            const Shape round = WalkRound(pad, port, {pad.at.x - 18.5f, pad.at.y + pad.half.y + kWalkOut});
            way.insert(way.end(), round.begin(), round.end());
            way.push_back({round.back().x, m_front - kFrontHalf - kFrontPavement + 1.2f});
            walk(way);
        }
    }

    glm::vec2 ToStreet(const glm::vec2& from, const glm::vec2& way, bool& straight) const
    {
        for (float t = 0.0f; t < 40.0f; t += 0.5f)
        {
            if (m_out.made.ToRoad(from + way * t) < -0.6f)
            {
                straight = true;
                return from + way * t;
            }
        }
        straight = false;
        glm::vec2 best = from;
        float nearest = 1.0e9f;
        for (const Street& street : m_streets)
        {
            glm::vec2 on;
            if (const float off = Nearest(street.line, from, on); off < nearest)
            {
                nearest = off;
                best = on;
            }
        }
        return best;
    }
    static glm::vec2 Outward(int side) { return side == 0 ? glm::vec2(-1.0f, 0.0f) : side == 1 ? glm::vec2(1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f); }
    static glm::vec2 DoorAt(const FacilityLayout& layout, const FacilityLayout::Exit& exit)
    {
        const glm::vec3 at = FacilityMap::ExitOutside(layout, exit, 0.0f);
        return {at.x, at.z};
    }

    // Where something drives in, down over the kerb
    void Driveways()
    {
        OutpostGround& made = m_out.made;
        for (size_t i = 0; i < m_houses.size(); ++i)
        {
            const FacilityLayout& layout = m_out.buildings[i].layout;
            for (const FacilityLayout::Exit& exit : layout.exits)
            {
                if (exit.bay && exit.side == layout.exits.front().side)
                {
                    const glm::vec2 way = Outward(exit.side);
                    const glm::vec2 from = DoorAt(layout, exit) + way * 0.4f;
                    bool straight = false;
                    const glm::vec2 to = ToStreet(from, way, straight);
                    if (straight)
                    {
                        made.Bar(Paint::Road, from, to, 5.6f);
                        m_drives.push_back(BarOf(from, to, 5.6f));
                    }
                }
            }
        }
        for (const Placed& each : m_placed)
        {
            const Area kind = static_cast<Area>(each.kind);
            const bool drives = each.what == Placed::What::Hangar ||
                                (each.what == Placed::What::Area && (kind == Area::Vehicles || kind == Area::Containers || kind == Area::Boneyard || kind == Area::Slipway || kind == Area::Tanks));
            if (!drives)
            {
                continue;
            }
            const float a = glm::radians(each.yaw);
            const glm::vec2 way{-std::sin(a), -std::cos(a)};
            bool straight = false;
            const glm::vec2 to = ToStreet(each.at, way, straight);
            if (straight)
            {
                const float wide = each.what == Placed::What::Hangar ? each.wide * 0.5f : 7.0f;
                made.Bar(Paint::Road, each.at, to, wide);
                m_drives.push_back(BarOf(each.at, to, wide));
            }
        }
    }

    // What lies before each building and round it
    void Fronts()
    {
        OutpostGround& made = m_out.made;
        for (size_t i = 0; i < m_houses.size(); ++i)
        {
            const FacilityLayout& layout = m_out.buildings[i].layout;
            const Lot& lot = m_houses[i].building.lot;
            const int front = layout.exits.front().side;
            // Paved from all along it to its street, whatever the street's shape
            const glm::vec2 way = Outward(front);
            const auto toPavement = [&](const glm::vec2& from)
            {
                for (float t = 0.0f; t < 26.0f; t += 0.5f)
                {
                    const glm::vec2 p = from + way * t;
                    if (made.ToRoad(p) < made.PavementAt(p) - 0.3f)
                    {
                        return t;
                    }
                }
                return 5.4f;
            };
            constexpr float kPast = 3.4f;
            const int strips = static_cast<int>(std::ceil((lot.length + kPast * 2.0f) / 2.0f));
            const auto edge = [&](int k)
            {
                const glm::vec3 at = lot.At(glm::mix(-kPast, lot.length + kPast, static_cast<float>(k) / static_cast<float>(strips)), 0.0f, 0.0f);
                return glm::vec2(at.x, at.z);
            };
            for (int k = 0; k < strips; ++k)
            {
                const glm::vec2 a = edge(k);
                const glm::vec2 b = edge(k + 1);
                made.Put(Paint::Plaza, {a, b, b + way * toPavement(b), a + way * toPavement(a)});
            }
            for (const FacilityLayout::Exit& exit : layout.exits)
            {
                if (exit.bay || exit.side != front)
                {
                    continue;
                }
                const glm::vec2 from = DoorAt(layout, exit);
                bool straight = false;
                if (const glm::vec2 to = ToStreet(from, way, straight); !straight)
                {
                    made.Bar(Paint::Plaza, from + way * 3.5f, to, 5.0f);
                }
            }
            const auto rect = [&](float u0, float v0, float u1, float v1)
            {
                const glm::vec3 a = lot.At(u0, 0.0f, v0);
                const glm::vec3 b = lot.At(u1, 0.0f, v1);
                return glm::vec4(std::min(a.x, b.x), std::min(a.z, b.z), std::max(a.x, b.x), std::max(a.z, b.z));
            };
            made.Rect(Paint::Yard, rect(-kPast, 0.0f, lot.length + kPast, lot.depth + kPast));
        }
    }

    // What is built

    void Place(Kit& kit, const Placed& each)
    {
        Works w{kit, each.at, each.yaw};
        OutpostGround& made = kit.ground;
        const float half = each.wide * 0.5f;
        // From its front to the street
        const float a = glm::radians(each.yaw);
        const glm::vec2 way{-std::sin(a), -std::cos(a)};
        static constexpr const char* kCalled[] = {"hangar", "dome", "tower", "cabin", "hut", "modules"};
        std::string called = each.what == Placed::What::Area ? OutpostAreas::NameOf(static_cast<Area>(each.kind)) : kCalled[static_cast<size_t>(each.what)];
        std::transform(called.begin(), called.end(), called.begin(), [](char c) { return c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        m_out.places.push_back({called, each.at, way, std::max(6.0f, each.wide * 0.35f)});
        bool straight = false;
        const glm::vec2 to = ToStreet(each.at, way, straight);
        made.Bar(each.what == Placed::What::Area ? Paint::Plaza : Paint::Path, each.at - way * 0.3f, to, each.what == Placed::What::Area ? 5.0f : 2.4f);
        switch (each.what)
        {
        case Placed::What::Hangar:
        {
            // No two alike, inside or out, while there are others
            const auto unused = [](std::vector<int>& used, int want, int count)
            {
                for (int i = 0; i < count && std::find(used.begin(), used.end(), want) != used.end(); ++i)
                {
                    want = (want + 1) % count;
                }
                used.push_back(want);
                return want;
            };
            const float eave = m_random.Range(6.2f, 8.6f);
            constexpr int kInsides = static_cast<int>(OutpostHalls::Inside::Count);
            const int inside = unused(m_hangarInsides, m_random.Int(0, kInsides - 1), kInsides);
            OutpostHalls::Hangar(w, each.wide, each.deep, eave, static_cast<OutpostHalls::Roof>(unused(m_hangarRoofs, each.kind, 4)), static_cast<OutpostHalls::Inside>(inside), each.name);
            w.Floor(Paint::Pad, -half, 0.0f, half, each.deep);
            break;
        }
        case Placed::What::Dome:
            OutpostHalls::Dome(w, (each.wide - 1.0f) * 0.5f, each.name);
            w.Floor(Paint::Plaza, -half, -each.front, half, each.deep);
            break;
        case Placed::What::Tower:
        {
            Works tower{kit, w.Ground(0.0f, (each.deep - OutpostHalls::kTowerWide) * 0.5f), each.yaw};
            OutpostHalls::Tower(tower, each.kind, each.name);
            w.Floor(Paint::Yard, -half, 0.0f, half, each.deep);
            break;
        }
        case Placed::What::Cabin: OutpostHalls::Cabin(w, each.wide - 1.0f, each.deep - 1.0f, static_cast<OutpostHalls::Room>(each.kind), each.name); break;
        case Placed::What::Hut: OutpostHalls::Hut(w, (each.wide - 1.0f) * 0.5f, each.deep - 1.0f, each.kind == 1, each.name); break;
        case Placed::What::Modules: OutpostHalls::Modules(w, each.kind % 8, each.kind / 8, each.name); break;
        case Placed::What::Area: OutpostAreas::Build(w, static_cast<Area>(each.kind)); break;
        }
        w.Floor(Paint::Yard, -half, -each.front, half, each.deep + 0.6f);
    }

    // An open place among the streets
    void Square(Kit& kit, const glm::vec3& square)
    {
        if (square.z > 30.0f)
        {
            // The garden in the ring, and seats and trees round it
            const float turn = 90.0f * static_cast<float>(m_random.Int(0, 3));
            const OutpostAreas::Size size = OutpostAreas::SizeOf(Area::Garden);
            Works middle{kit, {0.0f, 0.0f}, turn};
            middle.origin = glm::vec2(square) - middle.Ground(0.0f, size.deep * 0.5f);
            OutpostAreas::Build(middle, Area::Garden);
            for (int i = 0; i < 12; ++i)
            {
                const float a = 30.0f * static_cast<float>(i) + 15.0f;
                Works w{kit, glm::vec2(square) + glm::vec2(std::sin(glm::radians(a)), std::cos(glm::radians(a))) * (square.z - 7.0f), a};
                if (i % 3 == 2)
                {
                    w.Prop("bench", {0.0f, 0.0f, -1.0f}, 180.0f);
                    w.Post({0.0f, 0.0f, 1.2f}, {0.0f, 0.0f, -0.6f}, 4.2f, kWarm, 16.0f, 12.0f);
                }
                else
                {
                    OutpostAreas::Bed(w, {-1.3f, -1.3f, 1.3f, 1.3f}, true, 0.5f);
                }
            }
        }
        m_out.places.push_back({"square", glm::vec2(square) + glm::vec2(0.0f, 3.0f), {0.0f, 1.0f}, 8.0f});
        kit.ground.Disc(Paint::Plaza, glm::vec2(square), square.z);
    }

    float Glow(float glow) { return m_style.abandoned ? (m_random.Chance(0.06f) ? glow : 0.0f) : glow; }

    // The part last put there, glowing
    void Shine(Works& w, const glm::vec3& colour, float glow)
    {
        ModelPart& part = w.kit.out.dressing.parts.back();
        part.color = Glass(colour);
        part.emissive = Glow(glow);
    }
    // One of the lights round a pad: a cast body bolted down, a glass dome, a guard over it
    void PadLight(Works w)
    {
        const glm::vec3 o{0.0f};
        w.Mesh(Finish::DarkSteel, Lathe({{0.24f, -0.02f}, {0.24f, 0.012f}, {0.2f, 0.028f}, {0.15f, 0.034f}, {0.135f, 0.09f}, {0.112f, 0.1f}, {0.1f, 0.1f}}, o, 0.0f, 24));
        MeshData bolts;
        for (int k = 0; k < 4; ++k)
        {
            const float a = 1.5707963f * (static_cast<float>(k) + 0.5f);
            bolts.Append(Lathe({{0.017f, 0.015f}, {0.017f, 0.04f}, {0.0f, 0.04f}}, {0.18f * std::cos(a), 0.0f, 0.18f * std::sin(a)}, 0.0f, 6), glm::mat4(1.0f));
        }
        for (const glm::vec2& way : {glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f)})
        {
            std::vector<glm::vec3> hoop;
            for (const glm::vec2& p : {glm::vec2(-0.165f, 0.02f), glm::vec2(-0.165f, 0.17f), glm::vec2(-0.09f, 0.235f), glm::vec2(0.09f, 0.235f), glm::vec2(0.165f, 0.17f), glm::vec2(0.165f, 0.02f)})
            {
                hoop.push_back({way.x * p.x, p.y, way.y * p.x});
            }
            bolts.Append(Tube(hoop, 0.009f, 0.04f, 8), glm::mat4(1.0f));
        }
        w.Mesh(Finish::Steel, std::move(bolts));
        w.Mesh(Finish::LitBlue, Lathe({{0.11f, 0.09f}, {0.106f, 0.15f}, {0.08f, 0.19f}, {0.04f, 0.206f}, {0.0f, 0.21f}}, o, 0.0f, 20));
        Shine(w, {0.05f, 0.2f, 1.0f}, 2.6f);
        w.Bump({-0.16f, 0.0f, -0.16f}, {0.16f, 0.22f, 0.16f});
    }

    void Pads(Kit& kit)
    {
        Works world{kit, {0.0f, 0.0f}, 0.0f};
        for (const Pad& pad : m_pads)
        {
            // Lights sunk round its edge
            const Shape edge = pad.Outline(0.6f);
            float left = 4.0f;
            for (size_t i = 0; i < edge.size(); ++i)
            {
                const glm::vec2 a = edge[i];
                const glm::vec2 b = edge[(i + 1) % edge.size()];
                const float length = glm::distance(a, b);
                float t = left;
                for (; t < length; t += 8.0f)
                {
                    const glm::vec2 c = glm::mix(a, b, t / length);
                    if (OffWalk(c, 1.6f))
                    {
                        const glm::vec2 way = glm::normalize(b - a);
                        PadLight({kit, c, std::atan2(way.x, way.y) * kDegrees});
                    }
                }
                left = t - length;
            }
            // Floodlights on masts along both sides
            for (const float side : {-1.0f, 1.0f})
            {
                for (const float end : {-0.55f, 0.55f})
                {
                    // Off whatever comes on there
                    for (const float shift : {0.0f, 4.0f, -4.0f, 8.0f, -8.0f, 12.0f, -12.0f})
                    {
                        const float z = pad.at.y + end * pad.half.y + shift;
                        const glm::vec2 foot{pad.at.x + side * (pad.Across(z) + 4.0f), z};
                        if (!MastClear(foot))
                        {
                            continue;
                        }
                        constexpr float kHigh = 18.0f;
                        world.Box(Finish::ConcreteDark, {foot.x - 0.6f, 0.0f, foot.y - 0.6f}, {foot.x + 0.6f, 0.4f, foot.y + 0.6f});
                        world.Box(Finish::DarkSteel, {foot.x - 0.26f, 0.4f, foot.y - 0.26f}, {foot.x + 0.26f, kHigh, foot.y + 0.26f});
                        world.Box(Finish::DarkSteel, {foot.x - 0.12f, kHigh, foot.y - 1.75f}, {foot.x + 0.12f, kHigh + 0.25f, foot.y + 1.75f}, false);
                        world.Beacon({foot.x, kHigh + 0.25f, foot.y});
                        for (const float s : {-1.0f, 1.0f})
                        {
                            const glm::vec3 lamp{foot.x, kHigh - 0.095f, foot.y + s * 1.2f};
                            world.Lamp(lamp, glm::vec3(foot.x - side * 22.0f, 0.0f, foot.y + s * 8.0f) - lamp, kFlood, 420.0f, 62.0f, 40.0f, 80.0f);
                        }
                        m_stood.push_back(foot);
                        break;
                    }
                }
            }
            Layout::Berth berth;
            berth.at = {pad.at.x, kS, pad.at.y};
            berth.ship = pad.Ship();
            berth.half = pad.half;
            berth.index = m_out.berths.size();
            m_out.berths.push_back(berth);
            BlastWall(world, pad);
        }
        for (const Pad& pad : m_pads)
        {
            Service(world, pad);
        }
    }
    bool OffWalk(const glm::vec2& at, float reach) const
    {
        glm::vec2 on;
        return std::all_of(m_walks.begin(), m_walks.end(), [&](const Shape& walk) { return Nearest(walk, at, on) > reach; });
    }
    bool OffStrips(const glm::vec2& at, float reach) const
    {
        glm::vec2 on;
        return std::all_of(m_strips.begin(), m_strips.end(), [&](const auto& strip) { return Nearest({strip.first, strip.second}, at, on) > 7.0f + reach; });
    }
    // Clear of the way across to the ship on any pad
    bool OffCrossings(const glm::vec2& at, float reach) const
    {
        return std::none_of(m_pads.begin(), m_pads.end(), [&](const Pad& pad) { return std::abs(at.x - pad.at.x) < pad.half.x + kApron + 4.0f && std::abs(at.y - pad.Ship().y - kCross) < reach; });
    }
    bool MastClear(const glm::vec2& at) const
    {
        return !NearCamera(at, 5.0f) && OffWalk(at, 2.2f) && m_out.made.ToRoad(at) > 2.0f && OffCrossings(at, 5.0f) && OffStrips(at, 1.0f) &&
               std::none_of(m_pads.begin(), m_pads.end(), [&](const Pad& pad) { return pad.Off(at) < 1.5f || (std::abs(at.x - pad.at.x) < 26.0f && at.y - pad.Ship().y < -34.0f); });
    }
    // Behind each ship: steel plates curved back to throw its jets up over whatever is there
    void BlastWall(Works& world, const Pad& pad)
    {
        if (!m_sternWall)
        {
            return;
        }
        constexpr float kDeep = 3.7f;
        const float z = pad.at.y + pad.half.y + 2.0f;
        // As wide as the apron is there
        const Pad apron{pad.form, pad.at, pad.half + glm::vec2(kApron), pad.cut + kApron};
        const float x = std::min(15.0f, std::floor((apron.Across(z + kDeep) - 0.8f) / 2.5f) * 2.5f);
        if (x < 5.0f)
        {
            return;
        }
        Works w = world;
        w.origin = {pad.at.x, z};
        w.Box(Finish::ConcreteDark, {-x - 0.3f, 0.0f, -0.25f}, {x + 0.3f, 0.3f, kDeep});
        static const glm::vec2 kCurve[] = {{0.0f, 0.42f}, {0.3f, 1.4f}, {0.85f, 2.3f}, {1.65f, 3.05f}, {2.6f, 3.6f}};
        for (size_t k = 0; k + 1 < std::size(kCurve); ++k)
        {
            const glm::vec2 a = kCurve[k];
            const glm::vec2 b = kCurve[k + 1];
            const glm::vec2 way = glm::normalize(b - a);
            const glm::vec2 from = a + way * 0.03f;
            const glm::vec2 to = b - way * 0.03f;
            const glm::vec2 middle = (from + to) * 0.5f;
            w.Turned(k == 3 ? Finish::Warning : Finish::Steel, {0.0f, middle.y, middle.x}, {x * 2.0f, 0.07f, glm::distance(from, to)}, {-std::atan2(way.y, way.x) * kDegrees, 0.0f, 0.0f});
        }
        const int bays = static_cast<int>(std::round(x * 2.0f / 2.5f));
        for (int i = 0; i <= bays; ++i)
        {
            // A frame behind the plates
            const float u = glm::mix(-x + 0.12f, x - 0.12f, static_cast<float>(i) / static_cast<float>(bays));
            for (size_t k = 0; k + 1 < std::size(kCurve); ++k)
            {
                const glm::vec2 a = kCurve[k] + glm::vec2(0.13f, -0.07f);
                const glm::vec2 b = kCurve[k + 1] + glm::vec2(0.13f, -0.07f);
                w.Beam(Finish::DarkSteel, {u, a.y, a.x}, {u, b.y, b.x}, 0.14f, 0.16f);
            }
            w.Beam(Finish::DarkSteel, {u, 3.5f, 2.62f}, {u, 0.28f, 3.3f}, 0.14f, 0.16f);
            w.Beam(Finish::DarkSteel, {u, 2.2f, 1.0f}, {u, 0.28f, 3.2f}, 0.1f, 0.12f);
            w.Beam(Finish::DarkSteel, {u, 0.36f, 0.1f}, {u, 0.36f, 3.3f}, 0.14f, 0.12f);
        }
        // Tied along the back of it
        w.Rod(Finish::DarkSteel, {-x + 0.1f, 1.9f, 3.0f}, {x - 0.1f, 1.9f, 3.0f}, 0.1f);
        w.Bump({-x, 0.3f, 0.4f}, {x, 3.4f, 3.3f});
        m_out.places.push_back({"blast_wall", w.origin, {0.94f, -0.342f}, 24.0f});
    }
    // What looks after a ship, out of its way on the apron
    void Service(Works& world, const Pad& pad)
    {
        static const char* kinds[] = {"tanker", "mule", "loader", "sled", "hauler"};
        int left = m_style.abandoned ? (m_random.Chance(0.4f) ? 1 : 0) : m_random.Int(1, 2);
        int kind = m_random.Int(0, 4);
        const auto beside = [&](float clear, float room, glm::vec2& at)
        {
            const float side = m_random.Chance(0.5f) ? 1.0f : -1.0f;
            const float z = pad.at.y + pad.half.y * m_random.Range(-0.65f, 0.65f);
            at = {pad.at.x + side * (pad.Across(z) + 3.6f), z};
            return !NearCamera(at, clear + 3.0f) && OffWalk(at, 3.4f) && m_out.made.ToRoad(at) > clear && OffCrossings(at, clear) && OffStrips(at, room) &&
                   std::abs(pad.Across(z + 3.0f) - pad.Across(z - 3.0f)) < 0.8f && std::all_of(m_stood.begin(), m_stood.end(), [&](const glm::vec2& other) { return glm::distance(other, at) > 12.5f; });
        };
        for (int tries = 0; tries < 24 && left > 0; ++tries)
        {
            glm::vec2 at;
            if (beside(7.0f, 5.0f, at))
            {
                m_stood.push_back(at);
                world.Vehicle(kinds[kind++ % 5], {at.x, 0.0f, at.y}, m_random.Chance(0.5f) ? 0.0f : 180.0f);
                --left;
            }
        }
        if (m_style.abandoned)
        {
            return;
        }
        // Freight set down for the next one
        for (int tries = 0, down = 0; tries < 16 && down < 2; ++tries)
        {
            glm::vec2 at;
            if (!beside(5.0f, 3.5f, at))
            {
                continue;
            }
            m_stood.push_back(at);
            ++down;
            for (int i = 0; i < 3; ++i)
            {
                world.Pallets({at.x, 0.0f, at.y - 1.7f + 1.7f * static_cast<float>(i)}, m_random.Int(1, 2));
            }
        }
    }

    // A roof over a flat one, on its parapet all round
    void Topping(Kit& kit, const glm::vec4& rect, float over, Building::Top top)
    {
        using OutpostHalls::Gable;
        using OutpostHalls::Shell;
        const glm::vec2 size{rect.z - rect.x, rect.w - rect.y};
        // Its ridges along the longer way, a sawtooth's teeth across it
        const bool alongX = (size.x > size.y) != (top == Building::Top::Sawtooth);
        Works w{kit, glm::vec2(rect.x + rect.z, rect.y + rect.w) * 0.5f, alongX ? 90.0f : 0.0f, over};
        const float half = (alongX ? size.y : size.x) * 0.5f;
        const float long_ = (alongX ? size.x : size.y) * 0.5f;
        constexpr float kOut = 0.35f;
        constexpr float kSkin = 0.14f;
        const auto ends = [&](const std::vector<glm::vec2>& line)
        {
            w.Mesh(Finish::Panel, Gable(line, -0.04f, -long_ + 0.02f, -long_ + 0.16f), true);
            w.Mesh(Finish::Panel, Gable(line, -0.04f, long_ - 0.16f, long_ - 0.02f), true);
        };
        switch (top)
        {
        case Building::Top::None: break;
        case Building::Top::Gable:
        {
            const float rise = half * 0.34f;
            const float slope = rise / half;
            w.Mesh(Finish::Roofing, Shell({{-half - kOut, 0.06f - kOut * slope}, {0.0f, 0.06f + rise}, {half + kOut, 0.06f - kOut * slope}}, -long_ - kOut, long_ + kOut, kSkin), true);
            ends({{-half + 0.02f, 0.1f}, {0.0f, rise + 0.1f}, {half - 0.02f, 0.1f}});
            // What it breathes by, along its ridge
            const float run = long_ * 0.62f;
            w.Box(Finish::Trim, {-0.75f, rise - 0.3f, -run}, {0.75f, rise + 0.75f, run});
            w.Box(Finish::PanelDark, {-1.0f, rise + 0.75f, -run - 0.25f}, {1.0f, rise + 0.87f, run + 0.25f});
            for (float y = 0.28f; y < 0.7f; y += 0.16f)
            {
                w.Box(Finish::DarkSteel, {-0.8f, rise + y, -run + 0.2f}, {0.8f, rise + y + 0.07f, run - 0.2f}, false);
            }
            break;
        }
        case Building::Top::Barrels:
        {
            const int many = std::max(1, static_cast<int>(std::round(half * 2.0f / 12.0f)));
            const float wide = half * 2.0f / static_cast<float>(many);
            const float rise = wide * 0.27f;
            const float radius = (wide * wide * 0.25f + rise * rise) / (2.0f * rise);
            const float most = std::asin(wide * 0.5f / radius);
            constexpr int kSides = 14;
            for (int i = 0; i < many; ++i)
            {
                const float middle = -half + wide * (static_cast<float>(i) + 0.5f);
                std::vector<glm::vec2> line;
                std::vector<glm::vec2> end;
                for (int k = 0; k <= kSides; ++k)
                {
                    const float a = most * 0.985f * (2.0f * static_cast<float>(k) / static_cast<float>(kSides) - 1.0f);
                    const glm::vec2 p{middle + radius * std::sin(a), 0.06f + rise - radius * (1.0f - std::cos(a))};
                    line.push_back(p);
                    end.push_back(p + glm::vec2(0.0f, 0.05f));
                }
                w.Mesh(Finish::Roofing, Shell(line, -long_ - kOut, long_ + kOut, kSkin), true);
                ends(end);
                // A window in each end of it
                for (const float s : {-1.0f, 1.0f})
                {
                    const float v = s * (long_ - 0.02f);
                    w.Box(Finish::GlassDark, {middle - wide * 0.2f, 0.35f, std::min(v, v + s * 0.04f)}, {middle + wide * 0.2f, rise * 0.7f, std::max(v, v + s * 0.04f)}, false);
                    w.Box(Finish::Trim, {middle - wide * 0.2f - 0.1f, 0.25f, std::min(v - s * 0.02f, v + s * 0.07f)}, {middle + wide * 0.2f + 0.1f, 0.35f, std::max(v - s * 0.02f, v + s * 0.07f)}, false);
                    w.Box(Finish::Trim, {middle - wide * 0.2f - 0.1f, rise * 0.7f, std::min(v, v + s * 0.07f)}, {middle + wide * 0.2f + 0.1f, rise * 0.7f + 0.1f, std::max(v, v + s * 0.07f)}, false);
                }
            }
            break;
        }
        case Building::Top::Sawtooth:
        {
            const int many = std::max(2, static_cast<int>(std::round(half * 2.0f / 6.5f)));
            const float wide = half * 2.0f / static_cast<float>(many);
            constexpr float kHigh = 2.3f;
            for (int i = 0; i < many; ++i)
            {
                const float u0 = -half + wide * static_cast<float>(i) + (i == 0 ? 0.0f : 0.02f);
                const float u1 = -half + wide * static_cast<float>(i + 1) - 0.2f;
                w.Mesh(Finish::Roofing, Shell({{u0, 0.08f}, {u1 + 0.12f, kHigh}}, -long_ - 0.1f, long_ + 0.1f, kSkin), true);
                ends({{u0, 0.12f}, {u1, kHigh}});
                // Glass down its upright side
                w.Box(Finish::Trim, {u1 - 0.1f, -0.03f, -long_ + 0.005f}, {u1 + 0.08f, 0.42f, long_ - 0.005f});
                w.Box(Finish::GlassDark, {u1 - 0.05f, 0.42f, -long_ + 0.17f}, {u1, kHigh - 0.06f, long_ - 0.17f});
                const int panes = std::max(1, static_cast<int>(std::round(long_ * 2.0f / 2.4f)));
                for (int k = 0; k <= panes; ++k)
                {
                    const float v = glm::mix(-long_ + 0.2f, long_ - 0.2f, static_cast<float>(k) / static_cast<float>(panes));
                    w.Box(Finish::Trim, {u1 - 0.07f, 0.42f, v - 0.04f}, {u1 + 0.05f, kHigh - 0.04f, v + 0.04f}, false);
                }
            }
            break;
        }
        case Building::Top::Lean:
        {
            const float rise = half * 0.42f;
            const float slope = rise / (half * 2.0f);
            w.Mesh(Finish::Roofing, Shell({{-half - kOut, 0.06f - kOut * slope}, {half + kOut, 0.06f + rise + kOut * slope}}, -long_ - kOut, long_ + kOut, kSkin), true);
            ends({{-half + 0.02f, 0.1f}, {half - 0.16f, rise * 0.99f + 0.1f}});
            w.Box(Finish::Panel, {half - 0.16f, -0.04f, -long_ + 0.02f}, {half - 0.02f, rise + 0.08f, long_ - 0.02f});
            // Lights in its high side
            for (float v = -long_ + 1.6f; v < long_ - 2.4f; v += 3.2f)
            {
                w.Box(Finish::GlassDark, {half - 0.03f, rise * 0.4f, v}, {half + 0.01f, rise - 0.12f, v + 2.0f}, false);
                w.Box(Finish::Trim, {half - 0.03f, rise * 0.4f - 0.1f, v - 0.1f}, {half + 0.05f, rise * 0.4f, v + 2.1f}, false);
            }
            break;
        }
        }
    }

    // What a building's way in stands behind. How far the wall goes on to either side of the door is `left` and `right`
    void Entrance(Kit& kit, const FacilityLayout& plan, Building::Front front, const glm::vec4& box)
    {
        const FacilityLayout::Exit& exit = plan.exits.front();
        const glm::vec2 out = Outward(exit.side);
        const glm::vec2 door = DoorAt(plan, exit);
        const float line = exit.side == 0 ? box.x : exit.side == 1 ? box.z : exit.side == 2 ? box.y : box.w;
        const glm::vec2 origin = exit.side < 2 ? glm::vec2(line, door.y) : glm::vec2(door.x, line);
        Works w{kit, origin, std::atan2(-out.x, -out.y) * kDegrees};
        // The same place with u out from the wall and v along it
        Works side{kit, origin, w.yaw + 90.0f};
        const glm::ivec2 ahead{static_cast<int>(std::lround(out.x)), static_cast<int>(std::lround(out.y))};
        const glm::ivec2 right{-ahead.y, ahead.x};
        const int storeys = plan.Height(exit.cell.x, exit.cell.y);
        const auto room = [&](int way, bool level)
        {
            int cells = 0;
            for (int k = 1; k < 30; ++k)
            {
                const glm::ivec2 at = exit.cell + right * (way * k);
                const int high = plan.Height(at.x, at.y);
                const bool otherDoor = std::any_of(plan.exits.begin(), plan.exits.end(), [&](const FacilityLayout::Exit& each) { return each.side == exit.side && each.cell == at; });
                if (high <= 0 || (level && high != storeys) || plan.Height(at.x + ahead.x, at.y + ahead.y) > 0 || otherDoor)
                {
                    break;
                }
                cells = k;
            }
            return (static_cast<float>(cells) + 0.5f) * FacilityLayout::kCell;
        };
        const auto posts = [&](float from, float to, float v, float high, float thick)
        {
            const int many = std::max(1, static_cast<int>(std::round((to - from) / 3.4f)));
            for (int k = 0; k <= many; ++k)
            {
                float u = glm::mix(from, to, static_cast<float>(k) / static_cast<float>(many));
                u = std::abs(u) < 1.35f ? (u < 0.0f ? -1.35f : 1.35f) : u;
                w.Box(Finish::Trim, {u - thick, 0.0f, v - thick}, {u + thick, high, v + thick});
                w.Box(Finish::DarkSteel, {u - thick - 0.07f, 0.0f, v - thick - 0.07f}, {u + thick + 0.07f, 0.06f, v + thick + 0.07f}, false);
            }
        };
        const float eave = static_cast<float>(storeys) * FacilityLayout::kStorey;
        switch (front)
        {
        case Building::Front::Canopy:
        case Building::Front::Count: break;
        case Building::Front::Porch:
        {
            const float a = -std::min(room(-1, false) - 0.35f, 7.2f);
            const float b = std::min(room(1, false) - 0.35f, 7.2f);
            w.Box(Finish::PanelDark, {a, 3.24f, -3.1f}, {b, 3.42f, 0.02f});
            w.Box(Finish::Warning, {a - 0.05f, 3.16f, -3.18f}, {b + 0.05f, 3.5f, -3.08f}, false);
            for (const float u : {a, b})
            {
                w.Box(Finish::Warning, {u - 0.03f, 3.18f, -3.09f}, {u + 0.03f, 3.48f, -0.02f}, false);
            }
            posts(a + 0.35f, b - 0.35f, -2.8f, 3.25f, 0.09f);
            for (const float u : {a * 0.62f, 0.0f, b * 0.62f})
            {
                w.Lamp({u, 3.22f, -1.5f}, {0.0f, -1.0f, 0.0f}, kWarm, u == 0.0f ? 15.0f : 9.0f, 8.0f, 100.0f, 160.0f, true);
            }
            w.Roof(a, -3.1f, b, 0.0f, 3.24f, true);
            break;
        }
        case Building::Front::Frame:
        {
            const float half = std::min({room(-1, true), room(1, true), 4.5f + 0.5f}) - 0.5f;
            if (half < 2.5f)
            {
                break;
            }
            for (const float s : {-1.0f, 1.0f})
            {
                w.Box(Finish::White, {s * half - 0.42f, 0.0f, -2.4f}, {s * half + 0.42f, eave + 2.0f, -1.5f});
                w.Box(Finish::DarkSteel, {s * half - 0.46f, 0.0f, -2.44f}, {s * half + 0.46f, 0.35f, -1.46f}, false);
                w.Box(kit.Lit(0.9f) ? Finish::Lit : Finish::GlassDark, {s * (half - 0.43f) - 0.02f, 2.4f, -2.01f}, {s * (half - 0.43f) + 0.02f, eave - 0.6f, -1.89f}, false);
                // Tied back to the roof
                w.Box(Finish::DarkSteel, {s * (half - 0.9f) - 0.11f, eave + 0.93f, -1.6f}, {s * (half - 0.9f) + 0.11f, eave + 1.3f, 0.12f});
            }
            w.Box(Finish::White, {-half + 0.42f, eave + 1.24f, -2.38f}, {half - 0.42f, eave + 1.98f, -1.52f});
            break;
        }
        case Building::Front::Fins:
        {
            const float a = -room(-1, true) + 0.75f;
            const float b = room(1, true) - 0.75f;
            const float low = 4.35f;
            const float high = eave - 0.5f;
            for (float u = a; u < b + 0.1f; u += 1.5f)
            {
                w.Box(Finish::Warning, {u - 0.05f, low, -0.62f}, {u + 0.05f, high, 0.02f}, false);
            }
            for (const float y : {low + 0.12f, high - 0.2f})
            {
                w.Box(Finish::DarkSteel, {a - 0.2f, y, -0.5f}, {b + 0.2f, y + 0.08f, -0.4f}, false);
            }
            break;
        }
        case Building::Front::Lobby:
        {
            constexpr float kHalf = 2.15f;
            constexpr float kDeep = 3.0f;
            const Works::Gap pane{-kDeep + 0.3f, -0.25f, 0.35f, 2.85f, true};
            w.Wall(Finish::Trim, Finish::White, {-kHalf, -kDeep}, {kHalf, -kDeep}, 0.0f, 3.2f, 0.12f, {{-kHalf + 0.25f, -1.05f, 0.35f, 2.85f, true}, {-0.85f, 0.85f, 0.0f, 2.45f}, {1.05f, kHalf - 0.25f, 0.35f, 2.85f, true}}, 1.0f);
            w.Wall(Finish::Trim, Finish::White, {-kHalf + 0.06f, -kDeep + 0.06f}, {-kHalf + 0.06f, 0.02f}, 0.0f, 3.2f, 0.12f, {pane}, 1.0f);
            w.Wall(Finish::Trim, Finish::White, {kHalf - 0.06f, -kDeep + 0.06f}, {kHalf - 0.06f, 0.02f}, 0.0f, 3.2f, 0.12f, {pane}, -1.0f);
            w.Box(Finish::PanelDark, {-kHalf - 0.3f, 3.2f, -kDeep - 0.45f}, {kHalf + 0.3f, 3.42f, 0.025f});
            w.Box(Finish::Warning, {-kHalf - 0.34f, 3.24f, -kDeep - 0.5f}, {kHalf + 0.34f, 3.36f, -kDeep - 0.44f}, false);
            w.Lamp({0.0f, 3.17f, -1.5f}, {0.0f, -1.0f, 0.0f}, kWarm, 15.0f, 7.0f, 110.0f, 165.0f, true);
            w.Roof(-kHalf - 0.3f, -kDeep - 0.45f, kHalf + 0.3f, 0.0f, 3.2f);
            break;
        }
        case Building::Front::Awning:
        {
            const float a = -std::min(room(-1, false) - 0.3f, 10.2f);
            const float b = std::min(room(1, false) - 0.3f, 10.2f);
            const auto under = [](float u) { return 3.62f - 0.24f * u; };
            side.Mesh(Finish::Roofing, OutpostHalls::Shell({{-0.03f, under(-0.03f)}, {3.2f, under(3.2f)}}, a, b, 0.07f), true);
            const float beam = under(2.85f);
            w.Box(Finish::Trim, {a + 0.12f, beam - 0.2f, -2.94f}, {b - 0.12f, beam - 0.01f, -2.76f}, false);
            posts(a + 0.3f, b - 0.3f, -2.85f, beam - 0.18f, 0.07f);
            const int rafters = std::max(2, static_cast<int>(std::round((b - a) / 1.7f)));
            for (int k = 0; k <= rafters; ++k)
            {
                const float u = glm::mix(a + 0.2f, b - 0.2f, static_cast<float>(k) / static_cast<float>(rafters));
                w.Beam(Finish::Trim, {u, under(0.0f) - 0.07f, 0.02f}, {u, under(3.1f) - 0.07f, -3.1f}, 0.07f, 0.12f);
            }
            for (const float u : {a * 0.55f, 0.0f, b * 0.55f})
            {
                w.Lamp({u, 2.95f, -1.5f}, {0.0f, -1.0f, 0.0f}, kSodium, u == 0.0f ? 15.0f : 9.0f, 8.0f, 100.0f, 155.0f, true, 0.3f);
            }
            w.Roof(a, -3.2f, b, 0.0f, 2.9f, true);
            break;
        }
        case Building::Front::Barrel:
        {
            constexpr float kHalf = 1.75f;
            constexpr float kRise = 0.75f;
            constexpr float kSpring = 2.55f;
            constexpr float kOut = 3.9f;
            const float radius = (kHalf * kHalf + kRise * kRise) / (2.0f * kRise);
            const float most = std::asin(kHalf / radius);
            std::vector<glm::vec2> arc;
            for (int k = 0; k <= 16; ++k)
            {
                const float a = most * (2.0f * static_cast<float>(k) / 16.0f - 1.0f);
                arc.push_back({radius * std::sin(a), kSpring + kRise - radius * (1.0f - std::cos(a))});
            }
            w.Mesh(Finish::Blue, OutpostHalls::Shell(arc, -kOut, 0.02f, 0.08f), true);
            // A hoop under it at each pair of posts
            for (const float v : {-kOut + 0.3f, -kOut * 0.5f, -0.4f})
            {
                std::vector<glm::vec2> hoop = arc;
                for (glm::vec2& p : hoop)
                {
                    p = {p.x * 0.985f, p.y - 0.07f};
                }
                w.Mesh(Finish::Trim, OutpostHalls::Shell(hoop, v - 0.05f, v + 0.05f, 0.09f), false);
                for (const float s : {-1.0f, 1.0f})
                {
                    w.Box(Finish::Trim, {s * (kHalf - 0.06f) - 0.06f, 0.0f, v - 0.06f}, {s * (kHalf - 0.06f) + 0.06f, kSpring - 0.02f, v + 0.06f});
                    w.Box(Finish::DarkSteel, {s * (kHalf - 0.06f) - 0.13f, 0.0f, v - 0.13f}, {s * (kHalf - 0.06f) + 0.13f, 0.06f, v + 0.13f}, false);
                }
            }
            w.Lamp({0.0f, 3.19f, -1.2f}, {0.0f, -1.0f, 0.0f}, kWarm, 14.0f, 7.0f, 100.0f, 160.0f, true);
            w.Roof(-kHalf, -kOut, kHalf, 0.0f, kSpring, true);
            break;
        }
        }
    }

    // What the buildings to be gone into have on them outside
    void Houses(Kit& kit)
    {
        Works world{kit, {0.0f, 0.0f}, 0.0f};
        constexpr float kCell = FacilityLayout::kCell;
        for (size_t i = 0; i < m_houses.size(); ++i)
        {
            const FacilityLayout& plan = m_out.buildings[i].layout;
            const Building& building = m_houses[i].building;
            const glm::vec3 corner = plan.origin;
            const std::vector<FacilityMall::Part> parts = FacilityMall::Parts(plan);
            const auto rectOf = [&](const FacilityMall::Part& part)
            {
                return glm::vec4(corner.x + static_cast<float>(part.cells.x) * kCell, corner.z + static_cast<float>(part.cells.y) * kCell, corner.x + static_cast<float>(part.cells.z) * kCell,
                                 corner.z + static_cast<float>(part.cells.w) * kCell);
            };
            for (const FacilityMall::Part& part : parts)
            {
                m_out.roofs.push_back({rectOf(part), kS + static_cast<float>(part.storeys) * FacilityLayout::kStorey});
            }
            // And what is out over its ways in
            const FacilityMall::Canopy front = FacilityMall::FrontCanopy(plan);
            if (front.there)
            {
                m_out.roofs.push_back({front.rect, kS + front.under, true});
            }
            for (const FacilityLayout::Exit& exit : plan.exits)
            {
                if (!plan.outside.canopies || exit.bay || exit.covered || (front.there && exit.side == plan.exits.front().side))
                {
                    continue;
                }
                const glm::vec4& box = m_out.buildings[i].box;
                const glm::vec2 door = DoorAt(plan, exit);
                const float line = exit.side == 0 ? box.x : exit.side == 1 ? box.z : exit.side == 2 ? box.y : box.w;
                const float edge = line + (exit.side % 2 == 0 ? -1.0f : 1.0f) * FacilityOutside::kCanopyOut;
                const float wide = FacilityOutside::kCanopyWidth * 0.5f;
                m_out.roofs.push_back({exit.side < 2 ? glm::vec4(std::min(line, edge), door.y - wide, std::max(line, edge), door.y + wide)
                                                     : glm::vec4(door.x - wide, std::min(line, edge), door.x + wide, std::max(line, edge)),
                                       kS + FacilityOutside::kCanopyUnder, true});
            }
            if (!building.mall)
            {
                Entrance(kit, plan, building.front, m_out.buildings[i].box);
                static constexpr const char* kFronts[] = {"front_canopy", "front_porch", "front_frame", "front_fins", "front_lobby", "front_awning", "front_barrel"};
                m_out.places.push_back({kFronts[static_cast<size_t>(building.front) % std::size(kFronts)], DoorAt(plan, plan.exits.front()), Outward(plan.exits.front().side), 15.0f});
            }
            if (const FacilityMall::Part* highest = Highest(parts, plan.floors); building.top != Building::Top::None && highest != nullptr)
            {
                Topping(kit, rectOf(*highest) + glm::vec4(-kReach, -kReach, kReach, kReach), static_cast<float>(highest->storeys) * FacilityLayout::kStorey + 0.008f + FacilitySpec::kParapet + FacilitySpec::kCapHeight, building.top);
            }
            FacilityMall::Board board = FacilityMall::NameBoard(plan);
            if (!board.there)
            {
                // Over its door, on the edge of its roof
                const FacilityLayout::Exit& exit = plan.exits.front();
                const glm::vec2 out = Outward(exit.side);
                const glm::vec2 door = DoorAt(plan, exit);
                const float line = (exit.side < 2 ? corner.x + (static_cast<float>(exit.cell.x) + 0.5f) * kCell : corner.z + (static_cast<float>(exit.cell.y) + 0.5f) * kCell) +
                                   (out.x + out.y) * (kCell * 0.5f + kReach);
                const float high = static_cast<float>(plan.Height(exit.cell.x, exit.cell.y)) * FacilityLayout::kStorey + 0.3f;
                board.facing = {out.x, 0.0f, out.y};
                board.at = exit.side < 2 ? glm::vec3(line + out.x * 0.32f, kS + high, door.y) : glm::vec3(door.x, kS + high, line + out.y * 0.32f);
                // On the wall there is that high either side of the door, and never past its corners
                float low = 0.0f;
                float reach = 0.0f;
                {
                    const glm::ivec2 step = exit.side < 2 ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
                    const glm::ivec2 outward{static_cast<int>(out.x), static_cast<int>(out.y)};
                    const int tall = plan.Height(exit.cell.x, exit.cell.y);
                    const auto wall = [&](const glm::ivec2& cell) { return plan.Height(cell.x, cell.y) == tall && plan.Height(cell.x + outward.x, cell.y + outward.y) < tall; };
                    for (glm::ivec2 cell = exit.cell; wall(cell); cell -= step)
                    {
                        low += kCell;
                    }
                    for (glm::ivec2 cell = exit.cell; wall(cell); cell += step)
                    {
                        reach += kCell;
                    }
                }
                const glm::vec2 cellAt = glm::vec2(corner.x, corner.z) + (glm::vec2(exit.cell) + 0.5f) * kCell;
                const float middle = exit.side < 2 ? cellAt.y : cellAt.x;
                const float from = middle + kCell * 0.5f - low + 0.6f;
                const float to = middle - kCell * 0.5f + reach - 0.6f;
                board.size = {std::clamp(to - from, 1.0f, 9.0f), 1.2f};
                const float doorAt = exit.side < 2 ? door.y : door.x;
                const float centre = std::clamp(doorAt, std::min(from + board.size.x * 0.5f, (from + to) * 0.5f), std::max(to - board.size.x * 0.5f, (from + to) * 0.5f));
                (exit.side < 2 ? board.at.z : board.at.x) = centre;
                if (building.front == Building::Front::Frame)
                {
                    // In the middle of the frame, over the door
                    (exit.side < 2 ? board.at.z : board.at.x) = doorAt;
                    board.size.x = std::clamp(2.0f * std::min(doorAt - from, to - doorAt), 1.0f, 7.4f);
                }
                if (building.theme == House::Operations || !building.label.empty())
                {
                    const glm::vec3 across{board.facing.z, 0.0f, -board.facing.x};
                    const glm::vec3 plate = board.at - board.facing * 0.21f - glm::vec3(0.0f, kS, 0.0f);
                    const glm::vec3 half = glm::abs(across) * (board.size.x * 0.5f) + glm::abs(board.facing) * 0.2f + glm::vec3(0.0f, board.size.y * 0.5f, 0.0f);
                    world.Box(Finish::PanelDark, plate - half, plate + half, false);
                }
            }
            const glm::vec3 along{board.facing.z, 0.0f, -board.facing.x};
            const float yaw = std::atan2(board.facing.x, board.facing.z) * kDegrees;
            const glm::vec3 face = board.at + board.facing * 0.02f;
            const bool main = building.theme == House::Operations;
            const float room = board.size.x - 0.6f;
            if (main)
            {
                NameSigns(m_out.signs, face, along, yaw, board.size, m_style.mark, m_plate);
            }
            else if (!building.label.empty())
            {
                const float high = std::min(board.size.y * 0.72f, 1.1f);
                const float wide = std::min(room, std::max(3.0f, 0.62f * static_cast<float>(building.label.size()) + 1.4f) * high / 0.8f);
                m_out.signs.push_back({"sign_" + std::to_string(m_out.signs.size()), {building.label}, face, yaw, wide, high, Sign::Style::Lit, false, m_plate});
            }
            // Lamps under its canopy, or on what stands either side of the way in
            const FacilityMall::Canopy canopy = FacilityMall::FrontCanopy(plan);
            const glm::vec3 foot = board.at - board.facing * 0.32f;
            for (const float a : building.mall ? std::vector<float>{-1.0f, 1.0f} : std::vector<float>{})
            {
                if (canopy.there && canopy.under < 3.5f)
                {
                    const glm::vec3 at = foot + along * (a * 0.3f * board.size.x) + board.facing * 1.2f;
                    world.Lamp({at.x, canopy.under - 0.3f, at.z}, {0.0f, -1.0f, 0.0f}, kSodium, 14.0f, 9.0f, 100.0f, 155.0f, true, 0.22f);
                    continue;
                }
                const float half = board.size.x * 0.5f + 0.5f;
                const float deep = canopy.there ? std::abs(glm::dot(glm::vec2(canopy.rect.z - canopy.rect.x, canopy.rect.w - canopy.rect.y), glm::vec2(board.facing.x, board.facing.z))) - 0.5f : 0.8f;
                const glm::vec3 root = foot + along * (a * (canopy.there ? half - 0.24f : half)) + board.facing * deep;
                const glm::vec3 at = root - along * (a * 0.6f);
                world.WallLamp({at.x, 2.9f, at.z}, {root.x, 0.0f, root.z}, {0.0f, -1.0f, 0.0f}, kSodium, 14.0f, 9.0f, 100.0f, 155.0f);
            }
            for (const FacilityLayout::Exit& exit : plan.exits)
            {
                if (exit.covered || (plan.Concourse(exit.cell.x, exit.cell.y) && exit.side == plan.exits.front().side))
                {
                    continue;
                }
                const glm::vec2 out = Outward(exit.side);
                const glm::vec2 at = DoorAt(plan, exit) + out * 0.75f;
                const glm::vec3 lamp{at.x, exit.bay ? 4.4f : 3.5f, at.y};
                constexpr float kFace = 0.75f - (FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall);
                world.WallLamp(lamp, {lamp.x - out.x * kFace, 0.0f, lamp.z - out.y * kFace}, glm::vec3(out.x, -1.4f, out.y), kSodium, 16.0f, 11.0f, 80.0f, 140.0f);
            }
        }
    }

    // What is being worked on, kept or built in the halls, out on the floor
    void Stock(Kit& kit)
    {
        // A bay of the floor: what stands in it about its middle, its open side to -v
        struct Thing
        {
            const char* name;
            glm::vec2 at{0.0f};
            float turn = 0.0f;
        };
        struct Bay
        {
            glm::vec2 size;
            std::vector<Thing> things;
            bool once = false;
        };
        const auto pallets = [](std::array<const char*, 6> on)
        { return Bay{{4.8f, 2.9f}, {{on[0], {-1.45f, 0.65f}}, {on[1], {0.0f, 0.65f}}, {on[2], {1.45f, 0.65f}}, {on[3], {-1.45f, -0.65f}}, {on[4], {0.0f, -0.65f}}, {on[5], {1.45f, -0.65f}}}}; };
        static const Bay kEngines{{5.4f, 4.4f}, {{"generator", {-1.2f, -1.0f}}, {"generator", {1.4f, -1.0f}}, {"workbench", {-1.3f, 1.6f}}, {"shelving", {1.2f, 1.75f}}}};
        static const Bay kPumps{{5.4f, 3.6f}, {{"pump", {-1.7f, -0.9f}}, {"pump", {0.0f, -0.9f}}, {"pump", {1.7f, -0.9f}}, {"workbench", {-1.2f, 1.2f}}, {"pad_tool_chest", {1.3f, 1.25f}}}};
        static const Bay kGas{{4.4f, 1.3f}, {{"pad_gas_rack", {-1.4f, 0.0f}}, {"pad_gas_rack", {0.0f, 0.0f}}, {"pad_gas_rack", {1.4f, 0.0f}}}};
        static const Bay kPower{{4.2f, 3.3f}, {{"pad_power_cart", {-1.0f, 0.0f}}, {"pad_power_cart", {1.0f, 0.0f}}}};
        static const Bay kBowser{{2.8f, 4.2f}, {{"pad_bowser", {0.0f, 0.0f}}}, true};
        static const Bay kUnit{{6.4f, 4.4f}, {{"roof_unit_b", {0.0f, -0.9f}}, {"workbench", {-1.6f, 1.65f}}, {"pad_tool_chest", {0.7f, 1.7f}}, {"cable_reel", {2.2f, 1.6f}}}};
        static const Bay kDish{{4.6f, 5.2f}, {{"roof_dish", {0.0f, -0.8f}}, {"workbench", {-0.9f, 2.1f}}, {"cable_reel", {1.2f, 2.1f}}}, true};
        static const Bay kCases{{4.8f, 2.7f}, {{"pad_case", {-1.5f, 0.6f}}, {"pad_case", {0.0f, 0.6f}}, {"pad_case", {1.5f, 0.6f}}, {"pad_case", {-1.5f, -0.6f}}, {"pad_trolley", {1.4f, -0.5f}, 90.0f}}};
        const Bay cartons = pallets({"pad_pallet_cartons", "pad_pallet_cartons", "pallet_a", "pad_pallet_cartons", "pallet_a", "pallet_a"});
        const Bay sacks = pallets({"pallet_b", "pallet_b", "pallet_b", "pallet_c", "pallet_c", "pallet_b"});
        const Bay drums = pallets({"pad_pallet_drums", "pad_pallet_drums", "pad_pallet_drums", "pad_pallet_drums", "pallet_c", "pallet_c"});
        static const Bay kLathes{{5.8f, 3.4f}, {{"workbench", {-1.86f, 0.9f}}, {"workbench", {0.18f, 0.9f}}, {"pad_tool_chest", {1.75f, 0.95f}}, {"cans", {-0.4f, -0.7f}, 15.0f}, {"toolbox", {-1.6f, -0.6f}, 24.0f}, {"pad_drum", {1.7f, -0.7f}}}};
        static const Bay kTanks{{4.6f, 3.4f}, {{"tank", {-1.1f, 0.5f}}, {"tank", {1.1f, 0.5f}}, {"pad_hose_reel", {0.0f, 1.0f}}, {"jerrycan", {-0.3f, -1.0f}, 12.0f}, {"jerrycan", {0.2f, -1.05f}, -8.0f}}, true};
        static const Bay kReels{{4.6f, 2.4f}, {{"cable_reel", {-1.5f, 0.0f}, 8.0f}, {"cable_reel", {-0.1f, 0.1f}, -14.0f}, {"cable_reel", {1.4f, -0.1f}, 30.0f}}};
        static const Bay kRacks{{4.6f, 3.2f}, {{"racking", {-1.14f, 0.9f}}, {"racking", {1.14f, 0.9f}}, {"pad_trolley", {-0.6f, -0.9f}, 90.0f}, {"tote", {1.2f, -0.8f}, 6.0f}}};
        static const Bay kFans{{4.4f, 3.0f}, {{"roof_turbine", {-1.3f, 0.6f}}, {"roof_turbine", {0.0f, 0.6f}}, {"roof_vent", {1.2f, 0.6f}}, {"workbench", {-0.6f, -0.8f}, 180.0f}}, true};
        // The three trades', then those of the halls nobody trades in: machines seen to, plant put together, goods come in
        std::vector<Bay> bays[6] = {{kLathes, kEngines, kPumps, kPower, kReels, drums, kGas},
                                    {kRacks, cartons, kCases, sacks, drums, kReels},
                                    {kDish, kUnit, kFans, kPower, kLathes, kBowser, cartons, kGas},
                                    {kLathes, kEngines, kTanks, kPumps, kBowser, kPower, drums, kGas},
                                    {kUnit, kDish, kEngines, kFans, kLathes, kCases, sacks, kPower},
                                    {kRacks, cartons, sacks, drums, kCases, kReels}};
        // In another order at every outpost
        for (std::vector<Bay>& each : bays)
        {
            for (size_t i = each.size(); i > 1; --i)
            {
                std::swap(each[i - 1], each[static_cast<size_t>(m_random.Int(0, static_cast<int>(i) - 1))]);
            }
        }
        Works world{kit, {0.0f, 0.0f}, 0.0f};
        world.base = 0.008f;
        constexpr float kCell = FacilityLayout::kCell;
        constexpr float kStep = 0.5f;
        constexpr float kWay = 0.9f; // to walk by
        constexpr float kBetween = 1.5f; // from one bay to the next
        for (size_t i = 0; i < m_houses.size(); ++i)
        {
            const FacilityLayout& plan = m_out.buildings[i].layout;
            std::vector<std::pair<size_t, FacilityLayout::Service>> halls = Counters(m_houses[i].building, plan);
            if (m_houses[i].building.theme == House::Works && !m_houses[i].building.mall && plan.entranceRoom >= 0)
            {
                const FacilityLayout::Room& hall = plan.rooms[static_cast<size_t>(plan.entranceRoom)];
                halls.emplace_back(3 + plan.seed % 3, FacilityLayout::Service{true, glm::vec2(hall.min + hall.max + 1) * 0.5f, glm::ivec2(0), plan.entranceRoom});
            }
            for (const auto& [trade, stall] : halls)
            {
                if (!stall.there || stall.room < 0)
                {
                    continue;
                }
                Random random(plan.seed * 31u + static_cast<uint32_t>(trade) + 5u);
                const FacilityLayout::Room& room = plan.rooms[static_cast<size_t>(stall.room)];
                const glm::vec2 corner{plan.origin.x, plan.origin.z};
                const glm::vec2 lo = corner + glm::vec2(room.min) * kCell + 0.35f;
                const glm::vec2 hi = corner + glm::vec2(room.max + 1) * kCell - 0.35f;
                std::vector<glm::vec4> taken;
                const auto keep = [&](const glm::vec2& at, const glm::vec2& half) { taken.emplace_back(at - half, at + half); };
                for (const FacilityLayout::Fitted& fitted : plan.fittings)
                {
                    if (fitted.floor == 0)
                    {
                        const glm::vec3 size = FacilityLayout::FittingSize(fitted.kind);
                        const bool turned = std::abs(std::sin(fitted.yaw)) > 0.7f;
                        keep(corner + fitted.at * kCell, glm::vec2(turned ? size.y : size.x, turned ? size.x : size.y) * 0.5f + kWay);
                    }
                }
                for (int z = room.min.y; z <= room.max.y; ++z)
                {
                    for (int x = room.min.x; x <= room.max.x; ++x)
                    {
                        if (plan.At(0, x, z) != FacilityLayout::Cell::Room)
                        {
                            keep(corner + (glm::vec2(x, z) + 0.5f) * kCell, glm::vec2(kCell * 0.5f + 0.3f));
                        }
                    }
                }
                // From every way in to the counter
                const glm::vec2 counter = corner + stall.at * kCell;
                const glm::vec2 before = counter + glm::vec2(stall.front) * 1.8f;
                keep(counter, glm::vec2(trade < 3 ? 2.4f : 1.0f));
                const auto lane = [&](const glm::vec2& from)
                {
                    for (int k = 0; k <= 24; ++k)
                    {
                        keep(glm::mix(from, before, static_cast<float>(k) / 24.0f), glm::vec2(1.0f));
                    }
                };
                for (const FacilityLayout::Door& door : plan.doors)
                {
                    const glm::vec2 at = corner + (glm::vec2(door.cell) + (door.side == 0 ? glm::vec2(1.0f, 0.5f) : glm::vec2(0.5f, 1.0f))) * kCell;
                    if (door.floor == 0 && at.x > lo.x - 0.6f && at.y > lo.y - 0.6f && at.x < hi.x + 0.6f && at.y < hi.y + 0.6f)
                    {
                        lane(at);
                    }
                }
                for (const FacilityLayout::Exit& exit : plan.exits)
                {
                    const glm::vec2 at = DoorAt(plan, exit);
                    if (at.x > lo.x - 1.2f && at.y > lo.y - 1.2f && at.x < hi.x + 1.2f && at.y < hi.y + 1.2f)
                    {
                        exit.bay ? keep(at, glm::vec2(4.2f)) : lane(at);
                    }
                }
                const auto fits = [&](const glm::vec2& at, const glm::vec2& half)
                {
                    return at.x - half.x > lo.x && at.y - half.y > lo.y && at.x + half.x < hi.x && at.y + half.y < hi.y &&
                           std::none_of(taken.begin(), taken.end(), [&](const glm::vec4& box) { return at.x + half.x > box.x && at.y + half.y > box.y && at.x - half.x < box.z && at.y - half.y < box.w; });
                };
                // Columns up a high hall's walls, every other cell, clear of its doors and windows
                constexpr float kHallSkin = 0.25f; // from what may be stood on to the wall
                const std::vector<FacilityOutside::Window> glass = FacilityOutside::Windows(plan);
                for (int way = 0; way < 4; ++way)
                {
                    const bool alongX = way >= 2;
                    const int cells = alongX ? room.max.x - room.min.x : room.max.y - room.min.y;
                    const int line = way == 0 ? room.min.x : way == 1 ? room.max.x : way == 2 ? room.min.y : room.max.y;
                    for (int k = 2; k < cells; k += 2)
                    {
                        const int grid = (alongX ? room.min.x : room.min.y) + k;
                        const auto open = [&](int along) { return plan.At(1, alongX ? along : line, alongX ? line : along) == FacilityLayout::Cell::Void; };
                        if (plan.floors < 2 || !open(grid - 1) || !open(grid))
                        {
                            continue;
                        }
                        const float at = (alongX ? corner.x : corner.y) + static_cast<float>(grid) * kCell;
                        const float face = way == 0 ? lo.x : way == 1 ? hi.x : way == 2 ? lo.y : hi.y;
                        const float in = way % 2 == 0 ? 1.0f : -1.0f;
                        const glm::vec2 foot = alongX ? glm::vec2(at, face + in * 0.24f) : glm::vec2(face + in * 0.24f, at);
                        const glm::vec2 half = alongX ? glm::vec2(0.24f, 0.22f) : glm::vec2(0.22f, 0.24f);
                        const int past = way % 2 == 0 ? line : line + 1;
                        if (!fits(foot, half) || std::any_of(glass.begin(), glass.end(), [&](const FacilityOutside::Window& w) { return w.side == way && w.line == past && w.a < at + 0.2f && w.b > at - 0.2f; }))
                        {
                            continue;
                        }
                        const glm::vec2 back = alongX ? glm::vec2(at, face - in * kHallSkin) : glm::vec2(face - in * kHallSkin, at);
                        world.Prop("hall_column", {back.x, 0.0f, back.y}, way == 0 ? -90.0f : way == 1 ? 90.0f : way == 2 ? 180.0f : 0.0f, false);
                        world.Bump({foot.x - half.x, 0.0f, foot.y - half.y}, {foot.x + half.x, 2.4f, foot.y + half.y});
                        keep(foot, half + 0.1f);
                    }
                }
                // Its back to a wall where it can be, in line with the bays already there
                std::vector<glm::vec4> marked;
                const auto findPlace = [&](const glm::vec2& size, glm::vec2& at, float& yaw)
                {
                    float best = 1.0e9f;
                    for (int way = 0; way < 4; ++way)
                    {
                        const glm::vec2 half = (way % 2 != 0 ? glm::vec2(size.y, size.x) : size) * 0.5f;
                        const float turn = static_cast<float>(way) * 90.0f;
                        const glm::vec2 back{std::sin(glm::radians(turn)), std::cos(glm::radians(turn))};
                        for (float z = lo.y + half.y + 0.1f; z < hi.y - half.y; z += kStep)
                        {
                            for (float x = lo.x + half.x + 0.1f; x < hi.x - half.x; x += kStep)
                            {
                                const glm::vec2 p{x, z};
                                if (!fits(p, half))
                                {
                                    continue;
                                }
                                const float behind = std::abs(back.x) > 0.5f ? (back.x > 0.0f ? hi.x - x : x - lo.x) : (back.y > 0.0f ? hi.y - z : z - lo.y);
                                const glm::vec2 side = glm::min(p - half - lo, hi - p - half);
                                float inLine = marked.empty() ? 0.0f : 3.0f;
                                for (const glm::vec4& box : marked)
                                {
                                    const float off = std::min({std::abs(x - half.x - box.x), std::abs(x + half.x - box.z), std::abs(z - half.y - box.y), std::abs(z + half.y - box.w)});
                                    inLine = std::min(inLine, off * 2.0f);
                                }
                                const float cost = behind * 0.5f + std::min(side.x, side.y) * 0.6f + inLine + random.Unit() * 0.8f;
                                if (cost < best)
                                {
                                    best = cost;
                                    at = p;
                                    yaw = turn;
                                }
                            }
                        }
                    }
                    return best < 1.0e8f;
                };
                int stood = 0;
                for (int round = 0; round < 3; ++round)
                {
                    for (const Bay& bay : bays[trade])
                    {
                        glm::vec2 at{0.0f};
                        float yaw = 0.0f;
                        if ((round > 0 && bay.once) || !findPlace(bay.size, at, yaw))
                        {
                            continue;
                        }
                        Works by{kit, at, yaw, world.base};
                        for (const Thing& thing : bay.things)
                        {
                            by.Prop(thing.name, {thing.at.x, 0.0f, thing.at.y}, thing.turn + random.Range(-1.5f, 1.5f));
                        }
                        // Its lines on the floor
                        const glm::vec2 half = bay.size * 0.5f;
                        constexpr float kLine = 0.09f;
                        constexpr float kPaint = 0.006f;
                        by.Box(Finish::Warning, {-half.x, -0.004f, -half.y}, {-half.x + kLine, kPaint, half.y}, false);
                        by.Box(Finish::Warning, {half.x - kLine, -0.004f, -half.y}, {half.x, kPaint, half.y}, false);
                        by.Box(Finish::Warning, {-half.x + kLine, -0.004f, half.y - kLine}, {half.x - kLine, kPaint, half.y}, false);
                        const glm::vec2 reach = std::abs(std::sin(glm::radians(yaw))) > 0.5f ? glm::vec2(half.y, half.x) : half;
                        marked.emplace_back(at - reach, at + reach);
                        keep(at, reach + kBetween);
                        ++stood;
                    }
                }
                PRED_LOG_INFO(Gameplay, "Outpost: {} bays on the floor of the {} hall", stood, trade == 0 ? "workshop's" : trade == 1 ? "stores'" : trade == 2 ? "shipyard's" : "works'");
            }
        }
    }

    // Along the streets: lamps, seats, beds of green, a bridge
    void Streets(Kit& kit)
    {
        const OutpostGround& made = kit.ground;
        std::vector<glm::vec2> stood;
        const auto clear = [&](const glm::vec2& at, float reach)
        {
            return made.ToRoad(at) > 0.45f && !NearCamera(at, 5.0f) && std::all_of(stood.begin(), stood.end(), [&](const glm::vec2& other) { return glm::distance(other, at) > reach; }) &&
                   std::all_of(m_drives.begin(), m_drives.end(), [&](const Shape& drive) { return Clear(BoxOf({at.x - 0.3f, at.y - 0.3f, at.x + 0.3f, at.y + 0.3f}), drive, 0.8f); }) && OffDoors(at, 4.4f) && OffWalk(at, 1.6f);
        };
        // A bridge over the widest stretch there is with nothing in its way
        if (m_size > 0 && !m_style.abandoned)
        {
            Along(4.0f,
                  [&](const Street& street, const glm::vec2& on, const glm::vec2& out)
                  {
                      if (m_bridged || street.walked || street.half < 4.5f || glm::distance(on, m_entry) < 50.0f)
                      {
                          return;
                      }
                      const glm::vec2 way{out.y, -out.x};
                      const float reach = OutpostAreas::kBridgeDeep;
                      const float side = street.half + street.pavement - 0.4f;
                      for (float t = 0.0f; t <= reach + 0.1f; t += reach * 0.25f)
                      {
                          const glm::vec2 p = on + way * t;
                          // Straight, nothing joining it, no door or drive under its stairs
                          if (std::abs(made.ToRoad(p) + street.half) > 0.05f || std::abs(made.ToRoad(p + out * side) - (side - street.half)) > 0.1f ||
                              std::abs(made.ToRoad(p - out * side) - (side - street.half)) > 0.1f || !clear(p + out * side, 1.0f) || !clear(p - out * side, 1.0f) || !OffDoors(p + out * side, 7.0f) ||
                              !OffDoors(p - out * side, 7.0f))
                          {
                              return;
                          }
                      }
                      m_bridged = true;
                      Works w{kit, on, std::atan2(way.x, way.y) * kDegrees};
                      OutpostAreas::Bridge(w, street.half * 2.0f + 0.9f);
                      m_out.places.push_back({"bridge", on, -way, 14.0f});
                      for (float t = 0.0f; t <= reach + 0.1f; t += 2.0f)
                      {
                          stood.push_back(on + way * t + out * side);
                          stood.push_back(on + way * t - out * side);
                      }
                  });
        }
        // Its lamps, first one side and then the other
        for (const Street& street : m_streets)
        {
            float along = 8.0f;
            int turn = 0;
            for (size_t k = 0; k + 1 < street.line.size(); ++k)
            {
                const glm::vec2 a = street.line[k];
                const float length = glm::distance(a, street.line[k + 1]);
                const glm::vec2 way = (street.line[k + 1] - a) / std::max(length, 1.0e-3f);
                for (; along < length; along += 26.0f)
                {
                    const float side = turn++ % 2 == 0 ? 1.0f : -1.0f;
                    const glm::vec2 out = glm::vec2(-way.y, way.x) * side;
                    for (const float shift : {0.0f, 3.0f, -3.0f, 6.0f, -6.0f})
                    {
                        const glm::vec2 foot = a + way * (along + shift) + out * (street.half + (street.walked ? -0.6f : 0.75f));
                        if (clear(foot, 2.4f))
                        {
                            stood.push_back(foot);
                            Works w{kit, foot, std::atan2(out.x, out.y) * kDegrees};
                            w.Post({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, street.walked ? 0.7f : -2.0f}, street.walked ? 4.4f : 7.4f, street.walked ? kWarm : kSodium, street.walked ? 18.0f : 44.0f,
                                   street.walked ? 12.0f : 21.0f);
                            break;
                        }
                    }
                }
                along -= length;
            }
        }
        // What else stands on its pavements, along their outer side
        enum class Few { Bench, Bin, Bollards, Hydrant, Box, Rack, Count };
        Along(9.0f,
              [&](const Street& street, const glm::vec2& on, const glm::vec2& out)
              {
                  if (m_random.Chance(0.35f))
                  {
                      return;
                  }
                  const float yaw = std::atan2(out.x, out.y) * kDegrees;
                  const float deep = street.walked ? street.half - 2.4f : street.half + street.pavement;
                  const bool planter = m_random.Chance(street.walked ? 0.6f : 0.4f);
                  // On the pavement, their backs to its edge
                  const glm::vec2 at = on + out * (deep + (planter ? -1.1f : street.walked ? 0.2f : -0.3f));
                  if (!clear(at, planter ? 3.4f : 2.6f) || made.ToRoad(at) < 1.8f || !OffTaken(at, planter ? 1.6f : 1.0f))
                  {
                      return;
                  }
                  Works w{kit, at, yaw};
                  const Few which = static_cast<Few>(m_random.Int(0, static_cast<int>(Few::Count) - 1));
                  // All of it on the one level
                  static constexpr glm::vec2 kFeet[] = {{0.95f, 0.4f}, {0.26f, 0.26f}, {1.3f, 0.1f}, {0.2f, 0.2f}, {0.52f, 0.24f}, {0.95f, 0.36f}};
                  const glm::vec2 feet = planter ? glm::vec2(1.6f, 0.8f) : kFeet[static_cast<size_t>(which)];
                  const float level = made.Height(made.At(at), at);
                  const auto held = [&](float back)
                  {
                      for (const glm::vec2& corner : {glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(-1.0f, 1.0f)})
                      {
                          const glm::vec2 p = w.Ground(corner.x * feet.x, corner.y * feet.y - back);
                          if (!made.Made(p) || std::abs(made.Height(made.At(p), p) - level) > 0.02f)
                          {
                              return false;
                          }
                      }
                      return true;
                  };
                  float back = 0.0f;
                  while (back < 0.65f && !held(back))
                  {
                      back += 0.15f;
                  }
                  if (back > 0.62f)
                  {
                      return;
                  }
                  w.origin = w.Ground(0.0f, -back);
                  stood.push_back(at);
                  if (planter)
                  {
                      OutpostAreas::Bed(w, {-1.6f, -0.8f, 1.6f, 0.8f}, m_random.Chance(0.6f), 0.5f);
                      return;
                  }
                  if (which == Few::Bench)
                  {
                      w.Prop("bench", {0.0f, 0.0f, 0.0f}, 0.0f);
                  }
                  else if (which == Few::Bin)
                  {
                      w.Prop("street_bin", {0.0f, 0.0f, 0.0f});
                  }
                  else if (which == Few::Bollards)
                  {
                      for (const float u : {-1.2f, 0.0f, 1.2f})
                      {
                          w.Prop("street_bollard", {u, 0.0f, 0.0f});
                      }
                  }
                  else if (which == Few::Hydrant)
                  {
                      w.Prop("street_hydrant", {0.0f, 0.0f, 0.0f});
                  }
                  else if (which == Few::Box)
                  {
                      // What feeds the street's lamps
                      w.Prop("street_box", {0.0f, 0.0f, 0.0f});
                  }
                  else
                  {
                      // Hoops to tie a load to
                      for (const float u : {-0.9f, 0.0f, 0.9f})
                      {
                          w.Prop("street_hoop", {u, 0.0f, 0.0f});
                      }
                  }
              });
    }
    bool OffDoors(const glm::vec2& at, float reach) const
    {
        for (size_t i = 0; i < m_houses.size(); ++i)
        {
            for (const FacilityLayout::Exit& exit : m_out.buildings[i].layout.exits)
            {
                const glm::vec2 from = DoorAt(m_out.buildings[i].layout, exit);
                const glm::vec2 way = Outward(exit.side);
                const float ahead = glm::dot(at - from, way);
                if (ahead > -1.0f && ahead < 26.0f && std::abs(glm::dot(at - from, glm::vec2(-way.y, way.x))) < reach)
                {
                    return false;
                }
            }
        }
        for (const Placed& each : m_placed)
        {
            const float a = glm::radians(each.yaw);
            const glm::vec2 way{-std::sin(a), -std::cos(a)};
            const float ahead = glm::dot(at - each.at, way);
            if (ahead > -0.5f && ahead < 14.0f && std::abs(glm::dot(at - each.at, glm::vec2(-way.y, way.x))) < 2.6f)
            {
                return false;
            }
        }
        return true;
    }
    bool OffTaken(const glm::vec2& at, float reach) const
    {
        const Shape box = BoxOf({at.x - reach, at.y - reach, at.x + reach, at.y + reach});
        return std::all_of(m_taken.begin(), m_taken.end(), [&](const Shape& other) { return Clear(box, other, 0.0f); });
    }

    // Out on the land

    void RoadOut(const Kit& kit)
    {
        if (m_roadLine.empty())
        {
            return;
        }
        SitePlan::Road road;
        road.width = 5.6f;
        road.rutted = true;
        // Eased round its bends
        for (size_t k = 0; k + 1 < m_roadLine.size(); ++k)
        {
            const glm::vec2 a = m_roadLine[k];
            const glm::vec2 b = m_roadLine[k + 1];
            const glm::vec2 before = k > 0 ? m_roadLine[k - 1] : a * 2.0f - b;
            const glm::vec2 after = k + 2 < m_roadLine.size() ? m_roadLine[k + 2] : b * 2.0f - a;
            for (const float t : {0.0f, 1.0f / 3.0f, 2.0f / 3.0f})
            {
                road.line.push_back(0.5f * (2.0f * a + (b - before) * t + (2.0f * before - 5.0f * a + 4.0f * b - after) * t * t + (3.0f * a - before - 3.0f * b + after) * t * t * t));
            }
        }
        road.line.push_back(m_roadLine.back());
        m_out.roads.push_back(std::move(road));
        // Ground of its own, no part of the town's
        OutpostGround ground;
        ground.concrete = m_concrete;
        ground.warning = m_scheme.warning;
        ground.worn = 0.55f;
        Kit out{m_out, ground, m_style, m_random, kit.panel, kit.trim, kit.warning, kit.concrete, kit.plate, kS, kit.count + 100000};
        const Placed& place = m_far.second;
        Works w{out, place.at, place.yaw};
        // Its name at its gate, on two posts
        for (const float u : {4.0f, 6.0f})
        {
            w.Round(Finish::Concrete, {u, 0.0f, 0.5f}, 0.34f, 0.08f);
            w.Round(Finish::DarkSteel, {u, 0.0f, 0.5f}, 0.09f, 2.3f);
            w.Round(Finish::Rubber, {u, 2.3f, 0.5f}, 0.1f, 0.03f, false);
        }
        for (const float y : {1.55f, 1.95f})
        {
            w.Box(Finish::DarkSteel, {3.85f, y - 0.03f, 0.415f}, {6.15f, y + 0.03f, 0.455f}, false);
        }
        w.Sign(OutpostAreas::NameOf(m_far.first), {5.0f, 1.75f, 0.396f}, 0.0f, 0.62f, Sign::Style::Painted, 2.9f);
        OutpostAreas::Build(w, m_far.first);
        w.Floor(Paint::Gravel, -4.2f, -3.0f, 4.2f, 0.2f);
        ground.Draw(kS, kG, m_out.solid);
        const std::vector<glm::vec4> flat = ground.Rects(8.0f);
        m_out.levelled.insert(m_out.levelled.end(), flat.begin(), flat.end());
        m_out.far = place.at;
    }
    void Windsock()
    {
        for (const float off : {kApron + 3.0f, kApron + 6.0f, kApron + 10.0f})
        {
            for (const Pad& pad : m_pads)
            {
                for (const glm::vec2& way : {glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, 1.0f)})
                {
                    const glm::vec2 at = pad.at + way * glm::vec2(pad.half.x + off, pad.half.y - 5.0f);
                    if (!m_out.made.Made(at, 1.0f) && !NearCamera(at, 6.0f) && OffTaken(at, 2.0f))
                    {
                        m_out.windsock = {at.x, kG, at.y};
                        return;
                    }
                }
            }
        }
        const Pad& pad = m_pads.front();
        m_out.windsock = {pad.at.x + pad.half.x + 30.0f, kG, pad.at.y - pad.half.y - 10.0f};
    }

    // Round the pads, but for where the town is and where ships come in
    void Fence()
    {
        if (!m_style.standard && !m_random.Chance(0.7f))
        {
            return;
        }
        glm::vec4 field{1.0e9f, 1.0e9f, -1.0e9f, -1.0e9f};
        for (const Pad& pad : m_pads)
        {
            const glm::vec4 b = BoundsOf(pad.Outline(kApron));
            field = {std::min(field.x, b.x), std::min(field.y, b.y), std::max(field.z, b.z), std::max(field.w, b.w)};
        }
        field += glm::vec4(-10.0f, -10.0f, 10.0f, 10.0f);
        // All the way round, from the town's side and back to it, open only where something is in its way
        const glm::vec2 corners[] = {{field.x, field.w}, {field.x, field.y}, {field.z, field.y}, {field.z, field.w}, {field.x, field.w}};
        std::vector<glm::vec2> posts;
        for (size_t k = 0; k + 1 < std::size(corners); ++k)
        {
            const int bays = std::max(1, static_cast<int>(std::round(glm::distance(corners[k], corners[k + 1]) / 2.5f)));
            for (int i = 0; i < bays; ++i)
            {
                posts.push_back(glm::mix(corners[k], corners[k + 1], static_cast<float>(i) / static_cast<float>(bays)));
            }
        }
        const size_t count = posts.size();
        std::vector<bool> stands(count);
        glm::vec2 on;
        size_t standing = 0;
        for (size_t i = 0; i < count; ++i)
        {
            const glm::vec2 p = posts[i];
            const glm::vec2 q = posts[(i + 1) % count];
            stands[i] = Bare(p) && Bare(q) && Bare((p + q) * 0.5f) && (m_roadLine.empty() || Nearest(m_roadLine, (p + q) * 0.5f, on) > 5.0f);
            standing += stands[i] ? 1 : 0;
        }
        // Too much in its way for it to keep anybody out
        if (standing * 10 < count * 6)
        {
            return;
        }
        // No stub between two openings
        for (size_t i = 0; i < count; ++i)
        {
            if (!stands[i] || stands[(i + count - 1) % count])
            {
                continue;
            }
            size_t length = 0;
            while (length < count && stands[(i + length) % count])
            {
                ++length;
            }
            if (length < 6)
            {
                for (size_t k = 0; k < length; ++k)
                {
                    stands[(i + k) % count] = false;
                }
            }
        }
        // Here and there a bay is down
        for (size_t i = 0; m_style.abandoned && i < count; ++i)
        {
            if (m_random.Chance(0.06f))
            {
                stands[i] = false;
            }
        }
        size_t first = 0;
        while (first < count && stands[first])
        {
            ++first;
        }
        first %= count;
        SitePlan::Fence fence;
        const auto end = [&]
        {
            if (fence.line.size() >= 2)
            {
                m_out.fences.push_back(fence);
            }
            fence.line.clear();
        };
        for (size_t n = 0; n < count; ++n)
        {
            const size_t i = (first + n) % count;
            if (!stands[i])
            {
                end();
                continue;
            }
            if (fence.line.empty())
            {
                fence.line.push_back(posts[i]);
            }
            fence.line.push_back(posts[(i + 1) % count]);
        }
        end();
    }

    // Nothing made or built at a place
    bool Bare(const glm::vec2& at) const { return !m_out.made.Made(at, 0.8f) && OffTaken(at, 0.6f); }

    // Something standing out on the land, about its own foot
    template <typename Make> void Stand(const glm::vec2& at, float reach, Make make)
    {
        ModelAsset solid;
        ModelAsset dressing;
        PartBuilder s{solid};
        PartBuilder d{dressing};
        make(s, d);
        SitePlan::Outlying piece;
        piece.at = at;
        piece.reach = reach;
        piece.solid = std::move(solid.parts);
        piece.dressing = std::move(dressing.parts);
        m_out.outlying.push_back(std::move(piece));
        m_standing.emplace_back(at.x, at.y, reach);
    }
    // The same out of the kit, in a frame of its own standing on the land
    template <typename Make> void Raise(const glm::vec2& at, float reach, float yaw, Make make)
    {
        Layout alone;
        OutpostGround none;
        Kit kit{alone, none, m_style, m_random, m_scheme.panel, m_scheme.trim, m_scheme.warning, m_concrete, m_plate, 0.0f, m_raised};
        Works w{kit, {0.0f, 0.0f}, yaw};
        make(w);
        m_raised = kit.count;
        for (const Standing& thing : alone.props)
        {
            for (auto& [material, mesh] : PartsOf(thing, glm::vec3(1.0f)))
            {
                ModelPart part;
                part.name = "outlying_" + std::to_string(m_raised++);
                part.shape = PartShape::Mesh;
                part.size = glm::vec3(1.0f);
                part.color = material.baseColor;
                part.roughness = material.roughness;
                part.metallic = material.metallic;
                part.mesh = std::move(mesh);
                alone.dressing.parts.push_back(std::move(part));
            }
        }
        SitePlan::Outlying piece;
        piece.at = at;
        piece.reach = reach;
        piece.solid = std::move(alone.solid.parts);
        piece.dressing = std::move(alone.dressing.parts);
        m_out.outlying.push_back(std::move(piece));
        m_standing.emplace_back(at.x, at.y, reach);
    }
    bool ClearOut(const glm::vec2& at, float reach, float apart = 20.0f) const
    {
        const Shape box = BoxOf({at.x - reach, at.y - reach, at.x + reach, at.y + reach});
        glm::vec2 on;
        if (!OffStreets(box, apart) || !OffPads(box, apart) || std::any_of(m_pads.begin(), m_pads.end(), [&](const Pad& pad) { return std::abs(at.x - pad.at.x) < 90.0f + reach && at.y < pad.at.y; }) || (!m_roadLine.empty() && Nearest(m_roadLine, at, on) < reach + 8.0f))
        {
            return false;
        }
        const glm::vec4 slab = m_out.slab;
        const glm::vec2 middle = glm::vec2(slab.x + slab.z, slab.y + slab.w) * 0.5f;
        const float half = std::max(slab.z - slab.x, slab.w - slab.y) * 0.5f;
        if (glm::any(glm::greaterThan(glm::abs(at - middle), glm::vec2(half + 190.0f - reach))))
        {
            return false;
        }
        return std::all_of(m_taken.begin(), m_taken.end(), [&](const Shape& other) { return Clear(box, other, apart * 0.5f); }) &&
               std::none_of(m_standing.begin(), m_standing.end(), [&](const glm::vec3& other) { return glm::distance(glm::vec2(other), at) < other.z + reach + 3.0f; });
    }
    // Somewhere clear out on the land
    bool FindOut(float reach, glm::vec2& at)
    {
        const glm::vec4 slab = m_out.slab;
        const glm::vec2 middle = glm::vec2(slab.x + slab.z, slab.y + slab.w) * 0.5f;
        const glm::vec2 half = glm::vec2(slab.z - slab.x, slab.w - slab.y) * 0.5f;
        for (int tries = 0; tries < 80; ++tries)
        {
            const float a = m_random.Range(0.0f, 6.2831853f);
            const glm::vec2 way{std::cos(a), std::sin(a)};
            const float edge = std::min(half.x / std::max(std::abs(way.x), 1.0e-3f), half.y / std::max(std::abs(way.y), 1.0e-3f));
            at = middle + way * (edge * m_random.Range(0.7f, 1.0f) + m_random.Range(10.0f, 130.0f));
            if (ClearOut(at, reach))
            {
                return true;
            }
        }
        return false;
    }
    glm::vec3 Glass(const glm::vec3& colour) const { return m_style.abandoned ? colour * 0.18f : colour; }

    void Outskirts()
    {
        // Lamps along the first of the road in (PlanRoad), on alternate sides
        if (!m_roadLine.empty())
        {
            const Shape& line = m_roadLine;
            const float half = m_out.roads.front().width * 0.5f;
            float along = 0.0f;
            int side = 0;
            for (size_t k = 0; k + 1 < line.size() && along < 70.0f; ++k, along += 20.0f)
            {
                if (k % 2 == 1 || k == 0)
                {
                    continue;
                }
                const glm::vec2 a = line[k];
                const glm::vec2 way = glm::normalize(line[k + 1] - a);
                const float sideSign = (side++ % 2 == 0) ? 1.0f : -1.0f;
                const glm::vec2 out{-way.y * sideSign, way.x * sideSign};
                const glm::vec2 foot = a + out * (half + 1.5f);
                Raise(foot, 0.3f, 0.0f,
                      [&](Works& w)
                      {
                          w.Round(Finish::ConcreteDark, {0.0f, -0.8f, 0.0f}, 0.5f, 0.85f, false);
                          w.Post({0.0f, 0.0f, 0.0f}, {-out.x * 2.0f, 0.0f, -out.y * 2.0f}, 8.0f, kSodium, 44.0f, 21.0f);
                      });
            }
        }

        // Low posts to follow, either side of it by turns
        if (!m_roadLine.empty())
        {
            const Shape& line = m_out.roads.front().line;
            float since = 0.0f;
            float side = 1.0f;
            for (size_t k = 1; k + 1 < line.size(); ++k)
            {
                since += glm::distance(line[k], line[k - 1]);
                if (since < 13.0f || (m_style.abandoned && m_random.Chance(0.35f)))
                {
                    continue;
                }
                since = 0.0f;
                side = -side;
                const glm::vec2 way = glm::normalize(line[k + 1] - line[k - 1]);
                const glm::vec2 foot = line[k] + glm::vec2(-way.y, way.x) * (side * (m_out.roads.front().width * 0.5f + 0.9f));
                if (!OffStreets(BoxOf({foot.x - 0.5f, foot.y - 0.5f, foot.x + 0.5f, foot.y + 0.5f}), 0.5f))
                {
                    continue;
                }
                Raise(foot, 0.15f, std::atan2(way.x, way.y) * kDegrees,
                      [&](Works& w)
                      {
                          w.Mesh(Finish::White, Lathe({{0.055f, -0.5f}, {0.055f, 0.98f}, {0.04f, 1.02f}, {0.0f, 1.03f}}, glm::vec3(0.0f), 0.0f, 12));
                          w.Bump({-0.05f, 0.0f, -0.05f}, {0.05f, 1.0f, 0.05f});
                          w.Mesh(Finish::Rubber, Lathe({{0.057f, 0.7f}, {0.06f, 0.71f}, {0.06f, 0.91f}, {0.057f, 0.92f}}, glm::vec3(0.0f), 0.0f, 12));
                          for (const float s : {-1.0f, 1.0f})
                          {
                              w.Box(Finish::Lit, {-0.028f, 0.74f, std::min(s * 0.05f, s * 0.066f)}, {0.028f, 0.88f, std::max(s * 0.05f, s * 0.066f)}, false);
                              Shine(w, {1.0f, 0.42f, 0.08f}, 1.6f);
                          }
                      });
            }
        }

        // The approach lights, out from the edge of each apron
        for (const Pad& pad : m_pads)
        {
            const float lit = pad.at.y - pad.half.y - kApron;
            for (int i = 0; i < 11; ++i)
            {
                const bool bar = i % 4 == 3;
                Raise({pad.at.x, lit - 6.0f - 15.0f * static_cast<float>(i)}, bar ? 6.0f : 0.4f, 0.0f,
                      [&](Works& w)
                      {
                          constexpr float kHigh = 1.1f;
                          for (const float x : bar ? std::vector<float>{-5.0f, 0.0f, 5.0f} : std::vector<float>{0.0f})
                          {
                              w.Round(Finish::ConcreteDark, {x, -1.4f, 0.0f}, 0.36f, 1.46f);
                              w.Round(Finish::DarkSteel, {x, 0.06f, 0.0f}, 0.2f, 0.02f, false);
                              w.Round(Finish::Warning, {x, 0.08f, 0.0f}, 0.076f, kHigh - 0.08f);
                          }
                          if (bar)
                          {
                              w.Rod(Finish::Warning, {-6.15f, kHigh, 0.0f}, {6.15f, kHigh, 0.0f}, 0.09f, true);
                          }
                          for (float x = bar ? -6.0f : 0.0f; x <= (bar ? 6.01f : 0.0f); x += 2.0f)
                          {
                              // A can in a fork, tipped up at what comes in
                              w.Round(Finish::DarkSteel, {x, kHigh, 0.0f}, 0.05f, 0.07f, false);
                              w.Box(Finish::DarkSteel, {x - 0.15f, kHigh + 0.055f, -0.02f}, {x + 0.15f, kHigh + 0.07f, 0.02f}, false);
                              for (const float s : {-0.142f, 0.142f})
                              {
                                  w.Box(Finish::DarkSteel, {x + s - 0.008f, kHigh + 0.055f, -0.02f}, {x + s + 0.008f, kHigh + 0.24f, 0.02f}, false);
                              }
                              const glm::vec3 middle{x, kHigh + 0.21f, 0.0f};
                              const glm::vec3 way{0.0f, 0.105f, -0.995f};
                              w.Rod(Finish::DarkSteel, middle - way * 0.11f, middle + way * 0.09f, 0.24f);
                              w.Rod(Finish::DarkSteel, middle + way * 0.085f, middle + way * 0.115f, 0.27f);
                              w.Rod(Finish::Steel, middle - glm::vec3(0.145f, 0.0f, 0.0f), middle + glm::vec3(0.145f, 0.0f, 0.0f), 0.03f);
                              w.Rod(Finish::Lit, middle + way * 0.1f, middle + way * 0.119f, 0.225f);
                              Shine(w, kFlood, 5.0f);
                          }
                      });
            }
        }

        // A water tower by the road where it leaves the town
        if (!m_roadLine.empty())
        {
            const Shape& line = m_roadLine;
            const glm::vec2 a = line[std::min<size_t>(2, line.size() - 1)];
            for (const float side : {1.0f, -1.0f})
            {
                const glm::vec2 way = glm::normalize(line[std::min<size_t>(3, line.size() - 1)] - a + glm::vec2(1.0e-4f));
                const glm::vec2 at = a + glm::vec2(-way.y, way.x) * (side * 18.0f);
                if (!ClearOut(at, 4.5f, 6.0f))
                {
                    continue;
                }
                const glm::vec3 shell = m_random.Chance(0.5f) ? kWhitePaint * 0.85f : m_scheme.panel;
                Raise(at, 4.5f, std::atan2(way.x, way.y) * kDegrees,
                      [&](Works& w)
                      {
                          constexpr float kLegs = 13.8f;
                          const auto leg = [&](float su, float sv, float y) { return glm::vec3(su, 0.0f, sv) * glm::mix(2.9f, 2.2f, y / kLegs) + glm::vec3(0.0f, y, 0.0f); };
                          for (const float su : {-1.0f, 1.0f})
                          {
                              for (const float sv : {-1.0f, 1.0f})
                              {
                                  const glm::vec3 foot = leg(su, sv, 0.0f);
                                  w.Box(Finish::ConcreteDark, foot - glm::vec3(0.45f, 0.9f, 0.45f), foot + glm::vec3(0.45f, 0.22f, 0.45f));
                                  w.Rod(Finish::DarkSteel, leg(su, sv, 0.2f), leg(su, sv, 0.24f), 0.5f);
                                  w.Rod(Finish::DarkSteel, leg(su, sv, 0.2f), leg(su, sv, kLegs + 0.35f), 0.3f, true);
                              }
                          }
                          for (int k = 0; k < 3; ++k)
                          {
                              const float y0 = 0.6f + 4.4f * static_cast<float>(k);
                              const float y1 = y0 + 4.4f;
                              for (const float s : {-1.0f, 1.0f})
                              {
                                  w.Rod(Finish::DarkSteel, leg(-1.0f, s, y1), leg(1.0f, s, y1), 0.14f);
                                  w.Rod(Finish::DarkSteel, leg(s, -1.0f, y1), leg(s, 1.0f, y1), 0.14f);
                                  w.Rod(Finish::DarkSteel, leg(-1.0f, s, y0), leg(1.0f, s, y1), 0.05f);
                                  w.Rod(Finish::DarkSteel, leg(1.0f, s, y0), leg(-1.0f, s, y1), 0.05f);
                                  w.Rod(Finish::DarkSteel, leg(s, -1.0f, y0), leg(s, 1.0f, y1), 0.05f);
                                  w.Rod(Finish::DarkSteel, leg(s, 1.0f, y0), leg(s, -1.0f, y1), 0.05f);
                              }
                          }
                          const glm::vec3 o{0.0f};
                          w.Mesh(Finish::Shell, Lathe({{0.35f, 12.9f}, {1.6f, 13.3f}, {2.8f, 13.9f}, {3.5f, 14.8f}, {3.5f, 18.7f}, {3.62f, 18.72f}, {3.62f, 18.82f}, {3.3f, 18.95f}, {0.4f, 20.2f}, {0.4f, 20.45f}, {0.0f, 20.5f}}, o, 0.0f, 36), glm::mat4(1.0f), true, &shell);
                          for (const float y : {15.6f, 16.9f, 18.2f})
                          {
                              w.Mesh(Finish::Trim, Lathe({{3.49f, y - 0.06f}, {3.54f, y - 0.05f}, {3.54f, y + 0.05f}, {3.49f, y + 0.06f}}, o, 0.0f, 36));
                          }
                          // A walk round it, on brackets
                          w.Mesh(Finish::Grate, Lathe({{3.45f, 14.74f}, {4.3f, 14.74f}, {4.3f, 14.8f}, {3.45f, 14.8f}}, o, 0.0f, 36));
                          for (int k = 0; k < 18; ++k)
                          {
                              const float a = 6.2831853f * static_cast<float>(k) / 18.0f;
                              const float b = 6.2831853f * static_cast<float>(k + 1) / 18.0f;
                              const glm::vec3 at0{4.26f * std::sin(a), 0.0f, 4.26f * std::cos(a)};
                              const glm::vec3 at1{4.26f * std::sin(b), 0.0f, 4.26f * std::cos(b)};
                              w.Rod(Finish::Steel, at0 + glm::vec3(0.0f, 14.74f, 0.0f), at0 + glm::vec3(0.0f, 15.84f, 0.0f), 0.045f);
                              w.Rod(Finish::DarkSteel, at0 + glm::vec3(0.0f, 14.76f, 0.0f), at0 * 0.76f + glm::vec3(0.0f, 14.2f, 0.0f), 0.06f);
                              for (const float y : {15.3f, 15.82f})
                              {
                                  w.Rod(Finish::Steel, at0 + glm::vec3(0.0f, y, 0.0f), at1 + glm::vec3(0.0f, y, 0.0f), 0.04f);
                              }
                          }
                          // What fills it
                          w.Round(Finish::ConcreteDark, {0.0f, -0.9f, 0.0f}, 1.1f, 1.05f);
                          w.Round(Finish::Steel, {0.0f, 0.1f, 0.0f}, 0.42f, 13.0f);
                          w.Flange({0.0f, 1.1f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.42f);
                          w.Flange({0.0f, 7.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.42f);
                      });
                break;
            }
        }

        // A radar on a lattice tower out on the land, its hut at its foot
        if (glm::vec2 at; FindOut(6.0f, at))
        {
            const float high = std::round(m_random.Range(20.0f, 30.0f));
            m_out.spinners.push_back({Layout::Spinner::Kind::Radar, at, high + 1.6f, m_random.Range(0.0f, 360.0f), 0.0f, m_style.abandoned ? 0.0f : m_random.Range(18.0f, 30.0f), 3, 6.0f});
            Raise(at, 6.0f, m_random.Range(0.0f, 360.0f),
                  [&](Works& w)
                  {
                      const auto leg = [&](float su, float sv, float y) { return glm::vec3(su, 0.0f, sv) * glm::mix(2.3f, 0.95f, y / high) + glm::vec3(0.0f, y, 0.0f); };
                      for (const float su : {-1.0f, 1.0f})
                      {
                          for (const float sv : {-1.0f, 1.0f})
                          {
                              const glm::vec3 foot = leg(su, sv, 0.0f);
                              w.Box(Finish::ConcreteDark, foot - glm::vec3(0.4f, 0.9f, 0.4f), foot + glm::vec3(0.4f, 0.2f, 0.4f));
                              w.Rod(Finish::Steel, leg(su, sv, 0.18f), leg(su, sv, 0.22f), 0.4f);
                              w.Rod(Finish::Steel, leg(su, sv, 0.2f), leg(su, sv, high + 0.02f), 0.16f, true);
                          }
                      }
                      const int bays = std::max(5, static_cast<int>(std::round(high / 3.2f)));
                      for (int k = 0; k < bays; ++k)
                      {
                          const float y0 = glm::mix(0.5f, high - 0.1f, static_cast<float>(k) / static_cast<float>(bays));
                          const float y1 = glm::mix(0.5f, high - 0.1f, static_cast<float>(k + 1) / static_cast<float>(bays));
                          const float s = k % 2 == 0 ? 1.0f : -1.0f;
                          for (const float side : {-1.0f, 1.0f})
                          {
                              w.Rod(Finish::Steel, leg(-1.0f, side, y1), leg(1.0f, side, y1), 0.07f);
                              w.Rod(Finish::Steel, leg(side, -1.0f, y1), leg(side, 1.0f, y1), 0.07f);
                              w.Rod(Finish::Steel, leg(-s, side, y0), leg(s, side, y1), 0.06f);
                              w.Rod(Finish::Steel, leg(side, s, y0), leg(side, -s, y1), 0.06f);
                          }
                      }
                      w.Box(Finish::Grate, {-1.9f, high, -1.9f}, {1.9f, high + 0.08f, 1.9f});
                      for (const float side : {-1.0f, 1.0f})
                      {
                          w.Beam(Finish::DarkSteel, {-1.9f, high - 0.06f, side * 0.95f}, {1.9f, high - 0.06f, side * 0.95f}, 0.1f, 0.14f);
                          w.Rail({-1.85f, high + 0.08f, side * 1.85f}, {1.85f, high + 0.08f, side * 1.85f}, false);
                          w.Rail({side * 1.85f, high + 0.08f, -1.85f}, {side * 1.85f, high + 0.08f, 1.85f}, false);
                      }
                      w.Mesh(Finish::DarkSteel, Lathe({{0.5f, high + 0.08f}, {0.5f, high + 0.14f}, {0.3f, high + 0.16f}, {0.24f, high + 1.3f}, {0.32f, high + 1.34f}, {0.32f, high + 1.62f}, {0.0f, high + 1.62f}}, glm::vec3(0.0f), 0.0f, 20));
                      // What runs it, in cabinets at its foot, a cable up a leg
                      w.Box(Finish::ConcreteDark, {3.5f, -0.9f, -1.5f}, {4.7f, 0.12f, 1.5f});
                      for (const float v : {-0.95f, 0.0f, 0.95f})
                      {
                          const bool tall = v < 0.5f;
                          const float top = tall ? 1.85f : 1.25f;
                          w.Box(Finish::DarkSteel, {3.78f, 0.12f, v - 0.43f}, {4.42f, 0.2f, v + 0.43f}, false);
                          w.Box(Finish::Panel, {3.75f, 0.2f, v - 0.45f}, {4.45f, top, v + 0.45f});
                          w.Box(Finish::Trim, {3.7f, top, v - 0.47f}, {4.5f, top + 0.05f, v + 0.47f}, false);
                          // Its door
                          w.Box(Finish::PanelDark, {4.45f, 0.28f, v - 0.39f}, {4.47f, top - 0.08f, v + 0.39f}, false);
                          w.Rod(Finish::Steel, {4.5f, top * 0.5f, v + 0.3f}, {4.5f, top * 0.5f + 0.16f, v + 0.3f}, 0.022f);
                          for (const float y : {0.0f, 0.16f})
                          {
                              w.Rod(Finish::Steel, {4.46f, top * 0.5f + y, v + 0.3f}, {4.505f, top * 0.5f + y, v + 0.3f}, 0.02f);
                          }
                          for (int k = 0; k < 4; ++k)
                          {
                              const float y = top - 0.24f - 0.05f * static_cast<float>(k);
                              w.Box(Finish::DarkSteel, {4.465f, y, v - 0.28f}, {4.482f, y + 0.02f, v + 0.12f}, false);
                          }
                      }
                      const glm::vec3 up = leg(1.0f, 1.0f, 0.0f);
                      w.Pipe(Finish::Rubber, {{3.9f, 0.4f, 0.95f}, {3.4f, 0.4f, 0.95f}, {up.x + 0.12f, 0.4f, up.z}, leg(1.0f, 1.0f, 2.0f) + glm::vec3(0.11f, 0.0f, 0.0f), leg(1.0f, 1.0f, high - 0.3f) + glm::vec3(0.11f, 0.0f, 0.0f)}, 0.06f, 0.2f);
                  });
        }

        // A field of solar panels in rows, each on its legs, tipped to the sky
        if (glm::vec2 at; FindOut(22.0f, at))
        {
            m_standing.emplace_back(at.x, at.y, 22.0f);
            const glm::vec3 panel = Glass({0.08f, 0.1f, 0.16f});
            for (int row = 0; row < 5; ++row)
            {
                for (int i = 0; i < 6; ++i)
                {
                    const glm::vec2 foot = at + glm::vec2(-12.5f + 5.0f * static_cast<float>(i), -12.0f + 6.0f * static_cast<float>(row));
                    if (m_style.abandoned && m_random.Chance(0.25f))
                    {
                        continue;
                    }
                    Raise(foot, 2.2f, 0.0f,
                          [&](Works& w)
                          {
                              constexpr float kTip = 25.0f;
                              const glm::vec3 middle{0.0f, 1.16f, 0.0f};
                              const float c = std::cos(glm::radians(kTip));
                              const float s = std::sin(glm::radians(kTip));
                              // Along it, out from its face, up its slope
                              const auto on = [&](float u, float out, float up) { return middle + glm::vec3(u, out * c + up * s, up * c - out * s); };
                              for (const float u : {-1.5f, 1.5f})
                              {
                                  for (const float up : {-0.6f, 0.6f})
                                  {
                                      const glm::vec3 top = on(u, -0.09f, up);
                                      w.Round(Finish::ConcreteDark, {u, -0.7f, top.z}, 0.3f, 0.74f, false);
                                      w.Round(Finish::Steel, {u, 0.0f, top.z}, 0.07f, top.y);
                                  }
                                  w.Rod(Finish::Steel, {u, 0.2f, on(u, -0.09f, -0.6f).z}, on(u, -0.12f, 0.55f), 0.045f);
                              }
                              for (const float up : {-0.6f, 0.6f})
                              {
                                  w.Rod(Finish::Steel, on(-2.1f, -0.08f, up), on(2.1f, -0.08f, up), 0.08f);
                              }
                              const glm::vec3 turn{-kTip, 0.0f, 0.0f};
                              w.Turned(Finish::DarkSteel, middle, {4.4f, 0.06f, 2.2f}, turn);
                              for (const float u : {-1.46f, 0.0f, 1.46f})
                              {
                                  w.Turned(Finish::GlassDark, on(u, 0.028f, 0.0f), {1.42f, 0.012f, 2.14f}, turn, false);
                                  ModelPart& face = w.kit.out.dressing.parts.back();
                                  face.color = Glass({0.03f, 0.05f, 0.11f});
                                  face.roughness = 0.12f;
                                  for (int k = 1; k < 6; ++k)
                                  {
                                      w.Turned(Finish::Steel, on(u, 0.0345f, -1.07f + 2.14f * static_cast<float>(k) / 6.0f), {1.42f, 0.003f, 0.008f}, turn, false);
                                  }
                                  w.Turned(Finish::Steel, on(u, 0.035f, 0.0f), {0.008f, 0.003f, 2.14f}, turn, false);
                              }
                          });
                }
            }
        }

        // Wind turbines out on the land, one to three
        for (int t = 0; t < m_random.Int(1, 3); ++t)
        {
            glm::vec2 at;
            if (!FindOut(20.0f, at))
            {
                break;
            }
            const float spin = m_random.Range(0.0f, 120.0f);
            const int blades = m_style.abandoned && m_random.Chance(0.5f) ? 2 : 3;
            m_out.spinners.push_back({Layout::Spinner::Kind::Turbine, at, 44.9f, 0.0f, spin, m_style.abandoned ? 0.0f : m_random.Range(38.0f, 60.0f), blades});
            Raise(at, 2.0f, 0.0f,
                  [&](Works& w)
                  {
                      const glm::vec3 o{0.0f};
                      w.Mesh(Finish::ConcreteDark, Lathe({{2.4f, -1.2f}, {2.4f, 0.1f}, {2.3f, 0.18f}, {0.0f, 0.18f}}, o, 0.0f, 32), true);
                      w.Mesh(Finish::White, Lathe({{1.5f, 0.15f}, {1.5f, 0.3f}, {1.36f, 0.32f}, {1.16f, 14.95f}, {1.18f, 14.97f}, {1.18f, 15.05f}, {1.15f, 15.07f}, {0.97f, 29.95f}, {0.99f, 29.97f}, {0.99f, 30.05f}, {0.96f, 30.07f}, {0.8f, 44.2f}}, o, 0.0f, 32), true);
                      // Its housing
                      const glm::mat4 lie = glm::translate(glm::mat4(1.0f), {0.0f, 44.9f, -2.55f}) * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
                      w.Mesh(Finish::White, Lathe({{0.0f, 0.0f}, {0.92f, 0.0f}, {1.18f, 0.25f}, {1.34f, 0.9f}, {1.36f, 4.2f}, {1.22f, 5.9f}, {0.85f, 6.9f}, {0.0f, 7.1f}}, o, 0.0f, 28), lie, false);
                      w.Box(Finish::Trim, {-0.45f, 46.05f, 1.2f}, {0.45f, 46.42f, 2.6f}, false);
                      w.Round(Finish::DarkSteel, {0.0f, 46.15f, 0.4f}, 0.08f, 0.5f, false);
                      w.Ball(Finish::LitRed, {0.0f, 46.7f, 0.4f}, 0.26f);
                      Shine(w, {1.0f, 0.12f, 0.08f}, 6.0f);
                      // The way into its foot, shut
                      w.Box(Finish::Trim, {-0.52f, 0.7f, -1.42f}, {0.52f, 2.95f, -1.2f}, false);
                      w.Box(Finish::PanelDark, {-0.43f, 0.78f, -1.44f}, {0.43f, 2.86f, -1.4f}, false);
                      w.Rod(Finish::Steel, {0.3f, 1.7f, -1.47f}, {0.3f, 1.9f, -1.47f}, 0.03f);
                      w.Box(Finish::Grate, {-0.7f, 0.62f, -2.1f}, {0.7f, 0.7f, -1.25f});
                      w.Box(Finish::Grate, {-0.6f, 0.4f, -2.4f}, {0.6f, 0.46f, -2.1f});
                      for (const float s : {-1.0f, 1.0f})
                      {
                          w.Beam(Finish::DarkSteel, {s * 0.62f, 0.12f, -2.4f}, {s * 0.62f, 0.66f, -1.9f}, 0.05f, 0.16f);
                      }
                  });
        }
    }

    Random m_random;
    Layout& m_out;
    PartBuilder* m_solid = nullptr;
    PartBuilder* m_dress = nullptr;
    glm::vec3 m_ground;
    glm::vec3 m_rock;
    OutpostStyle m_style;
    Rgb m_plate{32, 35, 38};
    uint32_t m_seed = 0;
    Scheme m_scheme{};
    glm::vec3 m_concrete{0.42f};
    int m_size = 0;
    int m_pattern = 0;
    bool m_sternWall = false;
    bool m_bridged = false;
    int m_raised = 200000;
    std::vector<int> m_hangarInsides;
    std::vector<int> m_hangarRoofs;
    // The ship's own first
    std::vector<Pad> m_pads;
    std::vector<std::pair<glm::vec2, glm::vec2>> m_strips;
    std::vector<Street> m_streets;
    std::vector<glm::vec3> m_squares;
    std::vector<House_> m_houses;
    std::vector<Placed> m_placed;
    // Ground spoken for
    std::vector<Shape> m_taken;
    std::vector<Shape> m_drives;
    std::vector<glm::vec2> m_stood;
    std::vector<glm::vec3> m_standing;
    std::vector<std::string> m_labels;
    // Where the town's way in meets the apron, and which way it goes from there
    glm::vec2 m_entry{0.0f};
    float m_front = 0.0f; // the middle of the road behind the pads
    glm::vec2 m_roadOut{0.0f};
    glm::vec2 m_roadWay{0.0f, 1.0f};
    Shape m_roadLine;
    // What is at its end
    std::pair<Area, Placed> m_far{Area::Count, {}};
    std::vector<Shape> m_walks;
};

} // namespace

void NameSigns(std::vector<KestrelStation::Sign>& signs, const glm::vec3& face, const glm::vec3& along, float yaw, const glm::vec2& board, bool mark, const Rgb& plate)
{
    // The mark and the name the one height, side by side in the middle of the board
    const float high = std::clamp(board.x * 0.075f, 0.45f, 0.9f);
    const float logo = mark ? high * 3.2f : 0.0f;
    const float gap = mark ? 0.12f : 0.0f;
    const float wide = board.x - 0.3f - logo - gap;
    const float from = -(logo + gap + wide) * 0.5f;
    if (mark)
    {
        signs.push_back({"logo_ops", {}, face + along * (from + logo * 0.5f), yaw, logo, high, Sign::Style::Logo});
    }
    signs.push_back({"outpost_name", {}, face + along * (from + logo + gap + wide * 0.5f), yaw, wide, high, Sign::Style::Painted, false, plate});
}

namespace
{
// All of it moved over the ground, the pad called `berth` first and its ship at the origin
void MoveTo(Layout& out, size_t berth)
{
    std::rotate(out.berths.begin(), out.berths.begin() + static_cast<std::ptrdiff_t>(berth), out.berths.begin() + static_cast<std::ptrdiff_t>(berth) + 1);
    const glm::vec2 by = -out.berths.front().ship;
    const glm::vec3 up{by.x, 0.0f, by.y};
    const glm::vec4 rect{by.x, by.y, by.x, by.y};
    for (ModelAsset* model : {&out.solid, &out.dressing})
    {
        for (ModelPart& part : model->parts)
        {
            part.position += up;
        }
    }
    const auto each = [&](auto& these) { for (auto& one : these) { one.at += up; } };
    each(out.props);
    each(out.lamps);
    each(out.signs);
    for (glm::vec3& beacon : out.beacons)
    {
        beacon += up;
    }
    for (Layout::Berth& each_ : out.berths)
    {
        each_.at += up;
        each_.ship += by;
    }
    for (Layout::Place& place : out.places)
    {
        place.at += by;
    }
    for (Layout::Spinner& spinner : out.spinners)
    {
        spinner.at += by;
    }
    out.slab += rect;
    for (glm::vec4& level : out.levelled)
    {
        level += rect;
    }
    for (SitePlan::Road& road : out.roads)
    {
        for (glm::vec2& point : road.line)
        {
            point += by;
        }
    }
    out.far += by;
    for (SitePlan::Outlying& piece : out.outlying)
    {
        piece.at += by;
    }
    for (SitePlan::Fence& fence : out.fences)
    {
        for (glm::vec2& point : fence.line)
        {
            point += by;
        }
    }
    for (Layout::Roof& roof : out.roofs)
    {
        roof.rect += rect;
    }
    for (glm::vec4& plume : out.plumes)
    {
        plume += glm::vec4(up, 0.0f);
    }
    out.windsock += up;
    for (Layout::Building& building : out.buildings)
    {
        building.layout.origin += up;
        building.box += rect;
    }
    for (StandPlace& stand : out.stands)
    {
        stand.foot += up;
    }
    out.made.Move(by);
}
} // namespace

std::shared_ptr<const Layout> Generate(uint32_t seed, const glm::vec3& ground, const glm::vec3& rock, const OutpostStyle& style, int berth)
{
    // The last one kept: its ground, its models, its signs and its buildings each ask for it
    struct Kept
    {
        uint32_t seed = 0;
        glm::vec3 ground{0.0f};
        glm::vec3 rock{0.0f};
        OutpostStyle style;
        std::shared_ptr<const Layout> planned; // before it is moved to one pad or another
        size_t berth = 0;
        std::shared_ptr<const Layout> layout;
    };
    static std::mutex lock;
    static Kept kept;
    const std::scoped_lock hold(lock);
    if (kept.planned == nullptr || kept.seed != seed || kept.ground != ground || kept.rock != rock || !(kept.style == style))
    {
        auto layout = std::make_shared<Layout>();
        // Their meshes are kept by these
        layout->solid.name = "outpost";
        layout->dressing.name = "outpost_dressing";
        const auto plan = [&, out = layout.get()]
        {
            if (style.station)
            {
                StationPort::Plan(seed, style, *out);
                return true;
            }
            Planner planner(seed, *out, ground, rock, style);
            planner.Run();
            return true;
        };
        LoadingHeld() ? LoadingAside(plan) : plan();
        kept = Kept{seed, ground, rock, style, std::move(layout), 0, nullptr};
    }
    const size_t which = static_cast<size_t>(std::max(berth, 0)) % kept.planned->berths.size();
    if (kept.layout == nullptr || kept.berth != which)
    {
        auto moved = std::make_shared<Layout>(*kept.planned);
        MoveTo(*moved, which);
        kept.berth = which;
        kept.layout = std::move(moved);
    }
    return kept.layout;
}

} // namespace Outpost

} // namespace pred
