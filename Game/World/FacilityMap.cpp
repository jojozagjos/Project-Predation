#include "Game/World/FacilityMap.h"

#include "Game/Creature/CreatureTraits.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/Sdf.h"
#include "Game/World/FacilityFurniture.h"
#include "Game/World/FacilityMall.h"
#include "Game/World/FacilityOutside.h"
#include "Game/World/FacilityRuin.h"
#include "Game/World/FacilityCondition.h"
#include "Game/World/FacilityServices.h"
#include "Game/World/StationHalls.h"
#include "Game/World/Lettering.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/PropKit.h"
#include "Game/World/SitePrints.h"
#include "Game/World/SiteScatter.h"
#include "Game/World/Surfaces.h"

#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <vector>
#include <cmath>
#include <map>
#include <optional>
#include <tuple>
#include <cctype>
#include <cstdio>
#include <string>

namespace pred
{
namespace
{
using Cell = FacilityLayout::Cell;
using Kind = FacilityMap::Piece::Kind;
using Blueprint = FacilityMap::Blueprint;

constexpr float kCell = FacilityLayout::kCell;
constexpr float kStorey = FacilityLayout::kStorey;
constexpr float kClear = FacilityLayout::kClearHeight;
constexpr float kSlab = FacilityLayout::kSlab;
constexpr float kDuct = FacilityLayout::kDuctHeight;
// How far under the ground the roof of a buried part lies
constexpr float kEarthDeep = 0.35f;
// Half a wall's thickness
constexpr float kHalfWall = FacilitySpec::kHalfWall;
// The building's outside wall
constexpr float kShellThickness = FacilitySpec::kShellThickness;
constexpr float kCladding = FacilitySpec::kCladding;
constexpr float kParapet = FacilitySpec::kParapet;
constexpr float kCapHeight = FacilitySpec::kCapHeight;
// How far a way out's sill stands above the floor
constexpr float kSill = 0.012f;
// The sill's top over the doorway's foot
constexpr float kSillTop = kSill + 0.006f;
// How far a piece reaches into the one it meets, where it cannot be seen
constexpr float kSink = 0.02f;
// Outside the building, as a space (see Space)
constexpr int kOutside = -4;
// The top of a slab, drawn as floor, over the rest of it, drawn as ceiling
constexpr float kFinish = 0.05f;
// The holes in the walls
constexpr float kDoorWidth = FacilitySpec::kDoorWidth;
constexpr float kAirlockDepth = FacilitySpec::kAirlockDepth;
constexpr float kAirlockWidth = FacilitySpec::kAirlockWidth;
constexpr float kAirlockHeight = FacilitySpec::kAirlockHeight;
constexpr float kDoorHeight = FacilitySpec::kDoorHeight;
constexpr float kLiftPit = FacilitySpec::kLiftPit;
constexpr float kArchWidth = 1.6f;
constexpr float kArchHeight = 2.5f;
// A crawlspace's mouth
constexpr float kMouthWidth = FacilityLayout::kDuctWidth;
// A stairwell's way in and out
constexpr float kStairArchWidth = 2.2f;
constexpr float kStairArchHeight = 2.7f;
// The panel in a doorway
constexpr float kPanelWidth = 1.18f;
constexpr float kPanelHeight = 2.18f;
// A stairwell, from its low end
constexpr float kFoot = 1.0f;
constexpr float kFlight = static_cast<float>(FacilityMap::kSteps) * FacilityMap::kStepRun;
// How far a lamp reaches
constexpr float kCeilingLampRange = 6.5f;
constexpr float kEmergencyLampRange = 5.0f;
// What things are left on to be found
struct Stand
{
    const char* model;
    std::vector<std::pair<glm::vec3, glm::vec3>> solid;
    std::vector<glm::vec3> spots;
};
constexpr float kStandDepth = 0.45f;
const std::array<Stand, 4> kStands = {{
    {"supply_cupboard",
     {{{-0.44f, 0.0f, -0.21f}, {0.0f, 0.86f, 0.22f}}, {{0.0f, 0.0f, -0.16f}, {0.424f, 0.452f, 0.22f}}, {{0.0f, 0.84f, -0.22f}, {0.44f, 0.86f, 0.22f}}, {{0.424f, 0.0f, -0.2f}, {0.44f, 0.84f, 0.22f}}},
     {{0.2f, 0.452f, 0.02f}, {-0.22f, 0.86f, 0.0f}, {0.18f, 0.86f, 0.02f}}},
    {"supply_table",
     {{{-0.44f, 0.712f, -0.22f}, {0.44f, 0.74f, 0.22f}}, {{-0.44f, 0.0f, -0.2f}, {-0.36f, 0.712f, 0.2f}}, {{0.36f, 0.0f, -0.2f}, {0.44f, 0.712f, 0.2f}}},
     {{-0.25f, 0.74f, 0.0f}, {0.04f, 0.74f, 0.04f}}},
    {"supply_chest",
     {{{-0.4f, 0.0f, -0.2f}, {0.4f, 0.82f, 0.22f}}, {{-0.4f, 0.66f, -0.41f}, {0.4f, 0.76f, -0.2f}}},
     {{-0.2f, 0.82f, 0.02f}, {0.18f, 0.82f, 0.04f}}},
    {"supply_rack",
     {{{-0.44f, 0.0f, -0.21f}, {0.44f, 0.144f, 0.21f}}, {{-0.44f, 0.586f, -0.21f}, {0.44f, 0.624f, 0.21f}}, {{-0.44f, 1.026f, -0.21f}, {0.44f, 1.064f, 0.21f}}, {{-0.44f, 1.506f, -0.21f}, {0.44f, 1.544f, 0.21f}}},
     {{0.14f, 0.624f, -0.02f}, {-0.2f, 1.064f, -0.02f}, {0.25f, 1.544f, 0.0f}}},
}};

const Stand& StandFor(FacilityLayout::Purpose purpose, uint32_t roll)
{
    using P = FacilityLayout::Purpose;
    const bool second = ((roll >> 16) & 1u) != 0u;
    switch (purpose)
    {
    case P::Workshop:
    case P::Plant:
    case P::PumpRoom: return kStands[second ? 3 : 2];
    case P::Store:
    case P::Warehouse:
    case P::DiveLocker:
    case P::Servers: return kStands[second ? 0 : 3];
    case P::Lobby:
    case P::Office:
    case P::Quarters:
    case P::Mess: return kStands[second ? 0 : 1];
    default: return kStands[second ? 3 : 0];
    }
}
constexpr float kLockerDepth = 0.88f;
constexpr float kAmmoCrateDepth = 0.46f;

const Material kFloorMaterial = Material::Diffuse({0.22f, 0.23f, 0.24f}, 0.9f);
const Material kCeilingMaterial = Material::Diffuse({0.30f, 0.30f, 0.31f}, 0.95f);
const Material kWallMaterial = Material::Diffuse({0.42f, 0.44f, 0.42f}, 0.9f);
// Galvanised sheet steel
const Material kDuctMaterial = Material::Metal({0.58f, 0.6f, 0.61f}, 0.55f);
const Material kStairMaterial = Material::Diffuse({0.34f, 0.33f, 0.31f}, 0.85f);
const Material kPillarMaterial = Material::Diffuse({0.36f, 0.36f, 0.35f}, 0.9f);
// The outside
const Material kCladdingMaterial = Material::Diffuse({0.24f, 0.25f, 0.25f}, 0.85f);
// A way out's threshold
const Material kSillMaterial = Material::Metal({0.3f, 0.3f, 0.31f}, 0.5f);
// Under the ground, the outside wall's face
const Material kFoundationMaterial = Material::Diffuse({0.4f, 0.4f, 0.38f}, 0.9f);
const Material kRockFloorMaterial = Material::Diffuse({0.3f, 0.28f, 0.26f}, 0.95f);
const Material kEarthMaterial = Material::Diffuse({0.3f, 0.36f, 0.22f}, 1.0f);
// What a room's furnishing is made of (FacilityFurniture)
const Material kWoodMaterial = Material::Diffuse({0.42f, 0.3f, 0.2f}, 0.6f);
const Material kCardboardMaterial = Material::Diffuse({0.55f, 0.42f, 0.27f}, 0.9f);
const Material kFabricMaterial = Material::Diffuse({0.2f, 0.26f, 0.32f}, 0.95f);
const Material kBeddingMaterial = Material::Diffuse({0.7f, 0.7f, 0.68f}, 0.95f);
// Part metal
Material PartMetal(const glm::vec3& colour, float metallic, float roughness)
{
    Material made = Material::Metal(colour, roughness);
    made.metallic = metallic;
    return made;
}
const Material kSteelMaterial = PartMetal({0.55f, 0.56f, 0.57f}, 0.6f, 0.4f);
const Material kDarkSteelMaterial = PartMetal({0.2f, 0.21f, 0.22f}, 0.35f, 0.45f);
const Material kEnamelMaterial = Material::Diffuse({0.7f, 0.7f, 0.69f}, 0.45f);
const Material kPaintMaterial = Material::Diffuse({0.75f, 0.42f, 0.1f}, 0.55f);
const Material kPlasticMaterial = Material::Diffuse({0.72f, 0.72f, 0.7f}, 0.45f);
const Material kDarkPlasticMaterial = Material::Diffuse({0.08f, 0.085f, 0.09f}, 0.4f);
const Material kPorcelainMaterial = Material::Diffuse({0.88f, 0.88f, 0.86f}, 0.2f);

// Where the building being drawn stands
thread_local glm::vec3 t_origin = FacilitySpec::kOrigin;

struct OriginScope
{
    explicit OriginScope(const glm::vec3& origin) : previous(t_origin) { t_origin = origin; }
    ~OriginScope() { t_origin = previous; }
    OriginScope(const OriginScope&) = delete;
    OriginScope& operator=(const OriginScope&) = delete;
    glm::vec3 previous;
};

float Base(int floor)
{
    return t_origin.y + static_cast<float>(floor) * kStorey;
}
float WorldX(float cells)
{
    return t_origin.x + cells * kCell;
}
float WorldZ(float cells)
{
    return t_origin.z + cells * kCell;
}
float WorldX(int cells)
{
    return WorldX(static_cast<float>(cells));
}
float WorldZ(int cells)
{
    return WorldZ(static_cast<float>(cells));
}

// A box between two corners, in the world
void Box(Blueprint& out, Kind kind, glm::vec3 lo, glm::vec3 hi)
{
    const glm::vec3 a = glm::min(lo, hi);
    const glm::vec3 b = glm::max(lo, hi);
    if (b.x - a.x < 0.005f || b.y - a.y < 0.005f || b.z - a.z < 0.005f)
    {
        return;
    }
    FacilityMap::Piece piece;
    piece.kind = kind;
    piece.centre = (a + b) * 0.5f;
    piece.size = b - a;
    out.pieces.push_back(piece);
}

int Space(const FacilityLayout& layout, int f, int x, int z)
{
    if (x < 0 || z < 0 || x >= layout.width || z >= layout.depth)
    {
        return kOutside;
    }
    switch (layout.At(f, x, z))
    {
    case Cell::Room:
    case Cell::Stair:
        return layout.roomOf[layout.Index(f, x, z)];
    case Cell::Corridor:
        return -2;
    case Cell::Duct:
        return -3; // every duct is one space
    case Cell::Outside:
        return kOutside; // past its walls, or over a lower roof
    case Cell::Void:
        return layout.Concourse(x, z) ? -2 : layout.roomOf[layout.Index(f, x, z)];
    case Cell::Solid:
        break;
    }
    return -1;
}

struct Span
{
    float a = 0.0f;
    float b = 0.0f;
};

// The union of some spans along a line, less some holes, as the pieces left
std::vector<Span> Cut(std::vector<Span> solid, const std::vector<Span>& holes)
{
    std::sort(solid.begin(), solid.end(), [](const Span& l, const Span& r) { return l.a < r.a; });
    std::vector<Span> merged;
    for (const Span& s : solid)
    {
        if (!merged.empty() && s.a <= merged.back().b + 1e-4f)
        {
            merged.back().b = std::max(merged.back().b, s.b);
        }
        else
        {
            merged.push_back(s);
        }
    }
    for (const Span& hole : holes)
    {
        std::vector<Span> next;
        for (const Span& s : merged)
        {
            if (hole.b <= s.a || hole.a >= s.b)
            {
                next.push_back(s);
                continue;
            }
            if (hole.a > s.a)
            {
                next.push_back({s.a, hole.a});
            }
            if (hole.b < s.b)
            {
                next.push_back({hole.b, s.b});
            }
        }
        merged = std::move(next);
    }
    // Nor a sliver left beside a doorway at a corner
    std::erase_if(merged, [](const Span& s) { return s.b - s.a < 0.05f; });
    return merged;
}

struct Opening
{
    float width = 0.0f;
    float height = 0.0f;
    float sill = 0.0f; // wall left standing under it, from the floor
    float shift = 0.0f;
};
// By the edge they are in
using Openings = std::map<std::tuple<int, int, int, int>, Opening>;

std::tuple<int, int, int, int> ExitKey(const FacilityLayout::Exit& exit, int ground)
{
    switch (exit.side)
    {
    case 0: return {ground, exit.cell.x - 1, exit.cell.y, 0};
    case 1: return {ground, exit.cell.x, exit.cell.y, 0};
    case 2: return {ground, exit.cell.x, exit.cell.y - 1, 1};
    default: return {ground, exit.cell.x, exit.cell.y, 1};
    }
}

// Whether a doorway is a lift's
bool LiftDoor(const FacilityLayout& layout, const FacilityLayout::Door& door)
{
    const glm::ivec2 next = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
    for (const glm::ivec2 cell : {door.cell, next})
    {
        const int well = layout.WellAt(door.floor, cell.x, cell.y);
        if (well >= 0 && layout.stairwells[static_cast<size_t>(well)].way == FacilityLayout::Stairwell::Way::Lift)
        {
            return true;
        }
    }
    return false;
}

uint32_t Mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return h;
}

// How big a hall's catwalk is (Catwalk)
namespace CatwalkSize
{
constexpr float kDeck = 1.2f;    // out from the wall, along it
constexpr float kLanding = 2.2f; // out from the wall, at the ladder's end
constexpr float kLandingLong = 2.95f;
constexpr float kHoleFrom = 0.45f;
constexpr float kHoleTo = 1.65f;
constexpr float kHoleOut = 1.11f;
constexpr float kThick = 0.08f;
} // namespace CatwalkSize

// Where one runs
struct CatwalkRun
{
    glm::vec2 start{0.0f};
    glm::vec2 along{0.0f};
    glm::vec2 into{0.0f};
    float length = 0.0f;
    glm::ivec2 ladderCell{0};
    glm::ivec2 beyond{0};
    float door = -1.0f;
    glm::ivec2 doorCell{0};
};

// The wall of a hall its catwalk runs along
std::optional<CatwalkRun> FindCatwalk(const FacilityLayout& layout, size_t index)
{
    const FacilityLayout::Room& room = layout.rooms[index];
    const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
    if (!room.tall || std::max(size.x, size.y) < 3)
    {
        return std::nullopt;
    }
    using namespace CatwalkSize;
    // The walls it could run along
    std::vector<CatwalkRun> runs;
    const bool alongX = size.x >= size.y;
    const glm::vec2 lo{WorldX(room.min.x) + kHalfWall + 0.01f, WorldZ(room.min.y) + kHalfWall + 0.01f};
    const glm::vec2 hi{WorldX(room.max.x + 1) - kHalfWall - 0.01f, WorldZ(room.max.y + 1) - kHalfWall - 0.01f};
    for (const int side : {0, 1})
    {
        for (const int end : {0, 1})
        {
            CatwalkRun run;
            if (alongX)
            {
                run.start = {end == 0 ? lo.x : hi.x, side == 0 ? lo.y : hi.y};
                run.along = {end == 0 ? 1.0f : -1.0f, 0.0f};
                run.into = {0.0f, side == 0 ? 1.0f : -1.0f};
                run.length = hi.x - lo.x;
                run.ladderCell = {end == 0 ? room.min.x : room.max.x, side == 0 ? room.min.y : room.max.y};
                run.beyond = run.ladderCell + glm::ivec2(0, side == 0 ? -1 : 1);
            }
            else
            {
                run.start = {side == 0 ? lo.x : hi.x, end == 0 ? lo.y : hi.y};
                run.along = {0.0f, end == 0 ? 1.0f : -1.0f};
                run.into = {side == 0 ? 1.0f : -1.0f, 0.0f};
                run.length = hi.y - lo.y;
                run.ladderCell = {side == 0 ? room.min.x : room.max.x, end == 0 ? room.min.y : room.max.y};
                run.beyond = run.ladderCell + glm::ivec2(side == 0 ? -1 : 1, 0);
            }
            runs.push_back(run);
        }
    }
    const auto at = [](const CatwalkRun& run, float a, float d) { return run.start + run.along * a + run.into * d; };
    // Clear at the ladder's end
    const auto clear = [&](const CatwalkRun& run)
    {
        const glm::vec2 foot = at(run, (kHoleFrom + kHoleTo) * 0.5f, 0.0f);
        const glm::vec2 post = at(run, kLandingLong - 0.06f, kLanding - 0.06f);
        const auto near = [&](glm::vec2 p, float reach) { return glm::distance(p, foot) < reach || glm::distance(p, post) < reach * 0.7f; };
        if (run.beyond.x < 0 || run.beyond.y < 0 || run.beyond.x >= layout.width || run.beyond.y >= layout.depth ||
            layout.At(room.floor, run.beyond.x, run.beyond.y) == FacilityLayout::Cell::Outside)
        {
            return false;
        }
        for (const FacilityLayout::Door& door : layout.doors)
        {
            const glm::vec3 w = FacilityMap::ToWorld(door.floor, glm::vec2(door.cell) + glm::vec2(0.5f) + (door.side == 0 ? glm::vec2(0.5f, 0.0f) : glm::vec2(0.0f, 0.5f)));
            if (door.floor == room.floor && near({w.x, w.z}, 2.2f))
            {
                return false;
            }
        }
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            const glm::vec3 w = FacilityMap::ToWorld(layout.ground, glm::vec2(exit.cell) + glm::vec2(0.5f));
            if (room.floor == layout.ground && near({w.x, w.z}, 2.6f))
            {
                return false;
            }
        }
        for (const FacilityLayout::Duct& duct : layout.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                const glm::vec3 w = FacilityMap::ToWorld(duct.floor, (glm::vec2(mouth.open) + glm::vec2(mouth.duct)) * 0.5f + glm::vec2(0.5f));
                if (duct.floor == room.floor && near({w.x, w.z}, 2.2f))
                {
                    return false;
                }
            }
        }
        for (const FacilityLayout::Fitted& fitted : layout.fittings)
        {
            const glm::vec3 w = FacilityMap::ToWorld(fitted.floor, fitted.at);
            if (fitted.floor == room.floor && near({w.x, w.z}, 2.0f))
            {
                return false;
            }
        }
        for (const FacilityLayout::Placed& thing : layout.things)
        {
            const glm::vec3 w = FacilityMap::ToWorld(thing.floor, thing.at);
            if (thing.floor == room.floor && near({w.x, w.z}, 1.6f))
            {
                return false;
            }
        }
        return true;
    };
    const size_t first = Mix(layout.seed, static_cast<uint32_t>(index) * 7u + 3u) % runs.size();
    for (size_t k = 0; k < runs.size(); ++k)
    {
        CatwalkRun& run = runs[(first + k) % runs.size()];
        if (!clear(run))
        {
            continue;
        }
        // A doorway onto it from the corridor of the floor over
        const int up = room.floor + 1;
        const glm::ivec2 along{static_cast<int>(run.along.x), static_cast<int>(run.along.y)};
        const int cells = alongX ? size.x : size.y;
        for (int i = cells - 1; i >= 1; --i)
        {
            const glm::ivec2 in = run.ladderCell + along * i;
            const glm::ivec2 past = run.beyond + along * i;
            const float a = (static_cast<float>(i) + 0.5f) * kCell - kHalfWall - 0.01f;
            if (a < kLandingLong + kDoorWidth * 0.5f + 0.2f || layout.At(up, past.x, past.y) != FacilityLayout::Cell::Corridor ||
                layout.At(up, in.x, in.y) != FacilityLayout::Cell::Void)
            {
                continue;
            }
            const auto there = [&](int floor, glm::vec2 p) { return floor == up && glm::ivec2(glm::floor(p)) == past; };
            if (std::any_of(layout.things.begin(), layout.things.end(), [&](const FacilityLayout::Placed& thing) { return there(thing.floor, thing.at); }) ||
                std::any_of(layout.fittings.begin(), layout.fittings.end(), [&](const FacilityLayout::Fitted& fitted) { return there(fitted.floor, fitted.at); }))
            {
                continue;
            }
            run.door = a;
            run.doorCell = glm::min(in, past);
            break;
        }
        return run;
    }
    return std::nullopt;
}

Openings FindOpenings(const FacilityLayout& layout)
{
    Openings openings;
    // The windows inside, and the doorways onto the halls' catwalks
    for (const FacilityLayout::Window& window : layout.windows)
    {
        openings[{window.floor, window.cell.x, window.cell.y, window.side}] =
            Opening{window.Wide(), window.High(), window.Low()};
    }
    for (size_t r = 0; r < layout.rooms.size(); ++r)
    {
        if (const std::optional<CatwalkRun> run = FindCatwalk(layout, r); run && run->door > 0.0f)
        {
            openings[{layout.rooms[r].floor + 1, run->doorCell.x, run->doorCell.y, run->along.x != 0.0f ? 1 : 0}] = Opening{kDoorWidth, kDoorHeight};
        }
    }
    for (const FacilityLayout::Door& door : layout.doors)
    {
        const bool stairs = door.room < 0;
        openings[{door.floor, door.cell.x, door.cell.y, door.side}] =
            door.hasDoor ? Opening{kDoorWidth, kDoorHeight} : stairs ? Opening{kStairArchWidth, kStairArchHeight} : Opening{kArchWidth, kArchHeight};
        // A lift's doorway
        if (LiftDoor(layout, door))
        {
            openings[{door.floor, door.cell.x, door.cell.y, door.side}] = Opening{FacilitySpec::kLiftDoorWidth, FacilitySpec::kLiftDoorHeight};
        }
    }
    // The ways out
    for (const FacilityLayout::Exit& exit : layout.exits)
    {
        openings[ExitKey(exit, layout.ground)] = Opening{FacilitySpec::ExitWidth(exit), FacilitySpec::ExitHeight(exit)};
    }
    for (const FacilityLayout::Exit& tunnel : layout.tunnels)
    {
        openings[ExitKey(tunnel, layout.ground - 1)] = Opening{kDoorWidth, kDoorHeight};
    }
    // A mine's way into the rock, on its lowest floor
    for (const FacilityLayout::Exit& cave : layout.caves)
    {
        openings[ExitKey(cave, 0)] = Opening{kDoorWidth, kDoorHeight};
    }
    for (const FacilityLayout::Ruin::Broken& wall : layout.ruin.broken)
    {
        openings[{wall.floor, wall.cell.x, wall.cell.y, wall.side}] = Opening{wall.to - wall.from, wall.high, wall.low, (wall.from + wall.to - kCell) * 0.5f};
    }
    // A duct's mouth
    for (const FacilityLayout::Duct& duct : layout.ducts)
    {
        for (const FacilityLayout::Mouth& mouth : duct.mouths)
        {
            const glm::ivec2 low = glm::min(mouth.duct, mouth.open);
            const int side = mouth.duct.x != mouth.open.x ? 0 : 1;
            openings[{duct.floor, low.x, low.y, side}] = {kMouthWidth, kDuct};
        }
    }
    return openings;
}

// The walls of a floor, as few boxes as will do, and none of them inside another
void Walls(const FacilityLayout& layout, int f, const Openings& openings, Blueprint& out)
{
    const int w = layout.width;
    const int d = layout.depth;
    // A little into the slab under it and the one over it, where nothing sees
    const float y0 = Base(f) - kSink;
    const float y1 = Base(f) + kClear + kSink;
    // Round a stairwell, the whole storey
    const float tall = Base(f) + kStorey - kSink;
    // Round a hall two storeys high, the same
    const auto stair = [&](int x, int z)
    {
        // Roofed over with earth, no higher than the roof's underside
        if (f + 1 == layout.ground && layout.Height(x, z) <= layout.ground)
        {
            return false;
        }
        const Cell cell = layout.At(f, x, z);
        if (cell == Cell::Stair || cell == Cell::Void)
        {
            return true;
        }
        const int room = cell == Cell::Room ? layout.roomOf[layout.Index(f, x, z)] : -1;
        return room >= 0 && layout.rooms[static_cast<size_t>(room)].tall;
    };
    std::vector<bool> corner(static_cast<size_t>((w + 1) * (d + 1)), false);
    // Which of those have a wall of a floor along x at them
    std::vector<bool> walled(static_cast<size_t>((w + 1) * (d + 1)), false);
    const auto cornerIndex = [&](int i, int j) { return static_cast<size_t>(j * (w + 1) + i); };

    // Along x, between row j - 1 and row j
    for (int j = 0; j <= d; ++j)
    {
        std::vector<Span> solid;
        std::vector<Span> solidTall;
        std::vector<Span> holes;
        std::vector<std::pair<Span, float>> lintels;
        std::vector<std::pair<Span, float>> lintelsTall;
        std::vector<std::pair<Span, float>> sills;
        for (int i = 0; i < w; ++i)
        {
            const int below = Space(layout, f, i, j - 1);
            const int above = Space(layout, f, i, j);
            if (below == above)
            {
                continue;
            }
            corner[cornerIndex(i, j)] = true;
            corner[cornerIndex(i + 1, j)] = true;
            // The outside of the building is its shell's (see Shell)
            if (below == kOutside || above == kOutside)
            {
                continue;
            }
            walled[cornerIndex(i, j)] = true;
            walled[cornerIndex(i + 1, j)] = true;
            const bool high = stair(i, j - 1) || stair(i, j);
            // Each end reaching into the wall it meets
            const auto shellAt = [&](int along) { return (Space(layout, f, along, j - 1) == kOutside) != (Space(layout, f, along, j) == kOutside); };
            (high ? solidTall : solid).push_back({WorldX(i) - (shellAt(i - 1) ? 0.0f : kHalfWall), WorldX(i + 1) + (shellAt(i + 1) ? 0.0f : kHalfWall)});
            const auto found = openings.find({f, i, j - 1, 1});
            if (found != openings.end())
            {
                const float mid = WorldX(static_cast<float>(i) + 0.5f);
                const Span hole{mid + found->second.shift - found->second.width * 0.5f, mid + found->second.shift + found->second.width * 0.5f};
                holes.push_back(hole);
                (high ? lintelsTall : lintels).emplace_back(hole, found->second.height);
                if (found->second.sill > 0.0f)
                {
                    sills.emplace_back(hole, found->second.sill);
                }
            }
        }
        const float z = WorldZ(j);
        // Stopping where a stairwell's taller wall in the same line takes over
        std::vector<Span> notHere = holes;
        for (const Span& span : Cut(solidTall, {}))
        {
            notHere.push_back(span);
        }
        for (const Span& span : Cut(solid, notHere))
        {
            Box(out, Kind::Wall, {span.a, y0, z - kHalfWall}, {span.b, y1, z + kHalfWall});
        }
        for (const Span& span : Cut(solidTall, holes))
        {
            Box(out, Kind::Wall, {span.a, y0, z - kHalfWall}, {span.b, tall, z + kHalfWall});
        }
        // Over each hole, flush with the wall either side
        for (const auto& [hole, height] : lintels)
        {
            Box(out, Kind::Wall, {hole.a, Base(f) + height, z - kHalfWall}, {hole.b, y1, z + kHalfWall});
        }
        for (const auto& [hole, height] : lintelsTall)
        {
            Box(out, Kind::Wall, {hole.a, Base(f) + height, z - kHalfWall}, {hole.b, tall, z + kHalfWall});
        }
        for (const auto& [hole, sill] : sills)
        {
            Box(out, Kind::Wall, {hole.a, y0, z - kHalfWall}, {hole.b, Base(f) + sill, z + kHalfWall});
        }
    }

    for (int i = 0; i <= w; ++i)
    {
        std::vector<Span> solid;
        std::vector<Span> solidTall;
        std::vector<Span> holes;
        std::vector<std::pair<Span, float>> lintels;
        std::vector<std::pair<Span, float>> lintelsTall;
        std::vector<std::pair<Span, float>> sills;
        for (int k = 0; k < d; ++k)
        {
            const int left = Space(layout, f, i - 1, k);
            const int right = Space(layout, f, i, k);
            if (left == right || left == kOutside || right == kOutside)
            {
                continue;
            }
            const bool high = stair(i - 1, k) || stair(i, k);
            const auto shellAt = [&](int along) { return (Space(layout, f, i - 1, along) == kOutside) != (Space(layout, f, i, along) == kOutside); };
            (high ? solidTall : solid).push_back({WorldZ(k) - (shellAt(k - 1) ? 0.0f : kHalfWall), WorldZ(k + 1) + (shellAt(k + 1) ? 0.0f : kHalfWall)});
            for (const int v : {k, k + 1})
            {
                if (corner[cornerIndex(i, v)] && !walled[cornerIndex(i, v)])
                {
                    // Met by the building's shell, and no wall of this floor across it
                    holes.push_back(v == k ? Span{WorldZ(v) - kHalfWall - 0.01f, WorldZ(v) - 0.0f} : Span{WorldZ(v), WorldZ(v) + kHalfWall + 0.01f});
                }
                else if (corner[cornerIndex(i, v)])
                {
                    // Into the wall across it only where that wall goes on past it both ways
                    const bool through = Space(layout, f, i - 1, v - 1) != Space(layout, f, i - 1, v) && Space(layout, f, i, v - 1) != Space(layout, f, i, v);
                    const float sink = through ? kSink : 0.0f;
                    holes.push_back({WorldZ(v) - kHalfWall + sink, WorldZ(v) + kHalfWall - sink});
                }
            }
            const auto found = openings.find({f, i - 1, k, 0});
            if (found != openings.end())
            {
                const float mid = WorldZ(static_cast<float>(k) + 0.5f);
                const Span hole{mid + found->second.shift - found->second.width * 0.5f, mid + found->second.shift + found->second.width * 0.5f};
                holes.push_back(hole);
                (high ? lintelsTall : lintels).emplace_back(hole, found->second.height);
                if (found->second.sill > 0.0f)
                {
                    sills.emplace_back(hole, found->second.sill);
                }
            }
        }
        const float x = WorldX(i);
        // Stopping where a stairwell's taller wall in the same line takes over
        std::vector<Span> notHere = holes;
        for (const Span& span : Cut(solidTall, {}))
        {
            notHere.push_back(span);
        }
        for (const Span& span : Cut(solid, notHere))
        {
            Box(out, Kind::Wall, {x - kHalfWall, y0, span.a}, {x + kHalfWall, y1, span.b});
        }
        for (const Span& span : Cut(solidTall, holes))
        {
            Box(out, Kind::Wall, {x - kHalfWall, y0, span.a}, {x + kHalfWall, tall, span.b});
        }
        for (const auto& [hole, height] : lintels)
        {
            Box(out, Kind::Wall, {x - kHalfWall, Base(f) + height, hole.a}, {x + kHalfWall, y1, hole.b});
        }
        for (const auto& [hole, height] : lintelsTall)
        {
            Box(out, Kind::Wall, {x - kHalfWall, Base(f) + height, hole.a}, {x + kHalfWall, tall, hole.b});
        }
        for (const auto& [hole, sill] : sills)
        {
            Box(out, Kind::Wall, {x - kHalfWall, y0, hole.a}, {x + kHalfWall, Base(f) + sill, hole.b});
        }
    }
}

// The building's outside
void Shell(const FacilityLayout& layout, Blueprint& out)
{
    const float bottom = Base(0) - kSlab - 0.03f;
    struct Hole
    {
        Span along;
        float low = 0.0f;
        float high = 0.0f;
    };
    // A face as a box between two corners, its long side along x or z
    const auto face = [&](bool alongX, float fixedLo, float fixedHi, float from, float to, const std::vector<Hole>& holes,
                          Kind kind, float faceBottom, float faceTop)
    {
        std::vector<float> cuts{from, to};
        for (const Hole& hole : holes)
        {
            cuts.push_back(hole.along.a);
            cuts.push_back(hole.along.b);
        }
        std::sort(cuts.begin(), cuts.end());
        for (size_t c = 0; c + 1 < cuts.size(); ++c)
        {
            const float a = cuts[c];
            const float b = cuts[c + 1];
            if (b - a < 0.005f)
            {
                continue;
            }
            std::vector<Span> solid{{faceBottom, faceTop}};
            std::vector<Span> gaps;
            for (const Hole& hole : holes)
            {
                if (hole.along.a <= a + 1.0e-4f && hole.along.b >= b - 1.0e-4f)
                {
                    gaps.push_back({hole.low, hole.high});
                }
            }
            for (const Span& up : Cut(solid, gaps))
            {
                if (alongX)
                {
                    Box(out, kind, {a, up.a, fixedLo}, {b, up.b, fixedHi});
                }
                else
                {
                    Box(out, kind, {fixedLo, up.a, a}, {fixedHi, up.b, b});
                }
            }
        }
    };
    // The cladding's foot, where a wall goes down to the ground
    const float skinBottom = layout.ground > 0 ? bottom : Base(0) - 0.25f;
    // The windows that look out from somewhere
    const std::vector<FacilityOutside::Window> windows = FacilityOutside::Windows(layout);
    for (const FacilityLayout::OuterWall& wall : layout.OuterWalls())
    {
        const int side = wall.side;
        const bool alongX = side >= 2;
        std::vector<Hole> holes;
        const auto cut = [&](const std::vector<FacilityLayout::Exit>& ways, int floor)
        {
            if (floor < wall.low || floor >= wall.high)
            {
                return;
            }
            for (const FacilityLayout::Exit& exit : ways)
            {
                const int line = side == 0 ? exit.cell.x : side == 1 ? exit.cell.x + 1 : side == 2 ? exit.cell.y : exit.cell.y + 1;
                const int along = alongX ? exit.cell.x : exit.cell.y;
                if (exit.side != side || line != wall.line || along < wall.from || along >= wall.to)
                {
                    continue;
                }
                const float mid = alongX ? WorldX(static_cast<float>(along) + 0.5f) : WorldZ(static_cast<float>(along) + 0.5f);
                holes.push_back({{mid - FacilitySpec::ExitWidth(exit) * 0.5f, mid + FacilitySpec::ExitWidth(exit) * 0.5f}, Base(floor) + kSill, Base(floor) + FacilitySpec::ExitHeight(exit)});
            }
        };
        cut(layout.exits, layout.ground);
        cut(layout.tunnels, layout.ground - 1);
        cut(layout.caves, 0);
        const size_t doorways = holes.size();
        for (const FacilityLayout::Ruin::Breach& breach : layout.ruin.breaches)
        {
            const glm::ivec2 c = breach.cell;
            const int line = breach.side == 0 ? c.x : breach.side == 1 ? c.x + 1 : breach.side == 2 ? c.y : c.y + 1;
            const int along = alongX ? c.x : c.y;
            if (breach.side != side || line != wall.line || along < wall.from || along >= wall.to || breach.floor < wall.low || breach.floor >= wall.high)
            {
                continue;
            }
            const float a = alongX ? WorldX(along) : WorldZ(along);
            holes.push_back({{a + breach.from, a + breach.to}, Base(breach.floor) + std::max(breach.low, 0.02f), Base(breach.floor) + breach.high});
        }
        for (const FacilityOutside::Window& window : windows)
        {
            if (!window.open || window.side != side || window.line != wall.line || window.bay < wall.from || window.bay >= wall.to ||
                window.floor < wall.low || window.floor >= wall.high)
            {
                continue;
            }
            constexpr float kGap = 0.01f;
            const Hole hole{{window.a + FacilityOutside::kWindowFrame + kGap, window.b - FacilityOutside::kWindowFrame - kGap},
                            window.low + 0.06f, window.high - FacilityOutside::kWindowFrame - kGap};
            holes.push_back(hole);
            const float at = alongX ? WorldZ(wall.line) : WorldX(wall.line);
            const float outward = (side == 0 || side == 2) ? -1.0f : 1.0f;
            const float middle = at + outward * (kShellThickness * 0.5f - kHalfWall);
            FacilityMap::Piece pane;
            pane.kind = Kind::Glazing;
            pane.centre = alongX ? glm::vec3((hole.along.a + hole.along.b) * 0.5f, (hole.low + hole.high) * 0.5f, middle)
                                 : glm::vec3(middle, (hole.low + hole.high) * 0.5f, (hole.along.a + hole.along.b) * 0.5f);
            pane.size = alongX ? glm::vec3(hole.along.b - hole.along.a, hole.high - hole.low, 0.04f)
                               : glm::vec3(0.04f, hole.high - hole.low, hole.along.b - hole.along.a);
            pane.bar = window.tall ? glm::mix(window.low, window.high, FacilityOutside::kWindowBar) : 0.0f;
            out.panes.push_back(pane);
        }
        // Inside face on the line every room's wall face along it is on
        const float at = alongX ? WorldZ(wall.line) : WorldX(wall.line);
        const float outward = (side == 0 || side == 2) ? -1.0f : 1.0f;
        const float inner = at - outward * kHalfWall;
        const float outer = inner + outward * kShellThickness;
        const float skin = outer + outward * kCladding;
        const float from = alongX ? WorldX(wall.from) : WorldZ(wall.from);
        const float to = alongX ? WorldX(wall.to) : WorldZ(wall.to);
        // From the ground, or from a little into the lower roof it stands on
        const float lift = alongX ? 0.0f : 0.01f;
        const float foot = (wall.low == 0 ? bottom : Base(wall.low) - kSink) + lift;
        // A buried part's, its roof the ground there
        const bool buried = wall.high <= layout.ground;
        // Inside another's shell
        const bool own = layout.outside.standalone && !layout.outside.hull;
        const float top = Base(wall.high) + (buried ? (alongX ? -0.42f : -0.43f) : own ? kParapet : (alongX ? (layout.outside.hull ? 0.03f : 0.02f) : 0.015f)); // Along z a little under
        // A cap along z a centimetre under one along x
        const float capTop = top + kCapHeight - (alongX ? 0.0f : 0.01f);
        // Where the building broke away (FacilityLayout::Ruin)
        std::vector<Span> parapets{{from, to}};
        if (own && !buried && layout.ruin.Has())
        {
            parapets.clear();
            for (int bay = wall.from; bay < wall.to; ++bay)
            {
                const int past = side == 0 || side == 2 ? wall.line - 1 : wall.line;
                const int fell = alongX ? layout.ruin.Height(bay, past) : layout.ruin.Height(past, bay);
                if (fell >= wall.high)
                {
                    continue;
                }
                const float a = alongX ? WorldX(bay) : WorldZ(bay);
                if (!parapets.empty() && std::abs(parapets.back().b - a) < 1.0e-3f)
                {
                    parapets.back().b = a + kCell;
                }
                else
                {
                    parapets.push_back({a, a + kCell});
                }
            }
        }
        const bool split = own && !buried && !(parapets.size() == 1 && parapets.front().a == from && parapets.front().b == to);
        // Where it broke, a few centimetres under the roof
        const float body = split ? Base(wall.high) - (alongX ? 0.07f : 0.08f) : top;
        const float roofTop = Base(wall.high) + (alongX ? 0.025f : 0.015f);
        std::vector<Span> raised;
        if (split)
        {
            const float end = kShellThickness + kCladding + 0.03f;
            if (parapets.empty() || parapets.front().a > from + 1.0e-3f)
            {
                raised.push_back({from, from + end});
            }
            if (parapets.empty() || parapets.back().b < to - 1.0e-3f)
            {
                raised.push_back({to - end, to});
            }
        }
        face(alongX, std::min(inner, outer), std::max(inner, outer), from, to, holes, Kind::Wall, foot, body);
        const float under = Base(layout.ground) - 0.25f;
        if (wall.low == 0 && layout.ground > 0)
        {
            face(alongX, std::min(outer, skin), std::max(outer, skin), from, to, holes, Kind::Foundation, bottom, under);
            face(alongX, std::min(outer, skin), std::max(outer, skin), from, to, holes, Kind::Cladding, under, body);
        }
        else
        {
            face(alongX, std::min(outer, skin), std::max(outer, skin), from, to, holes, Kind::Cladding, wall.low == 0 ? skinBottom + lift : foot, body);
        }
        if (!buried && own)
        {
            for (const Span& run : parapets)
            {
                if (split)
                {
                    face(alongX, std::min(inner, outer), std::max(inner, outer), run.a, run.b, {}, Kind::Wall, body, top);
                    face(alongX, std::min(outer, skin), std::max(outer, skin), run.a, run.b, {}, Kind::Cladding, body, top);
                }
                face(alongX, std::min(inner, skin), std::max(inner, skin), run.a, run.b, {}, Kind::Cladding, top, capTop);
            }
            for (const Span& run : raised)
            {
                face(alongX, std::min(inner, skin), std::max(inner, skin), run.a, run.b, {}, layout.outside.roofing ? Kind::Roofing : Kind::Floor, body, roofTop);
            }
        }
        // A sill across each way out, through the whole wall
        for (size_t h = 0; h < doorways; ++h)
        {
            const Hole& hole = holes[h];
            const float proud = skin > inner ? 0.006f : -0.006f;
            const float a = std::min(inner - proud * 0.5f, skin + proud);
            const float b = std::max(inner - proud * 0.5f, skin + proud);
            if (alongX)
            {
                Box(out, Kind::Sill, {hole.along.a, hole.low - kSill - 0.12f, a}, {hole.along.b, hole.low - kSill + kSillTop, b});
            }
            else
            {
                Box(out, Kind::Sill, {a, hole.low - kSill - 0.12f, hole.along.a}, {b, hole.low - kSill + kSillTop, hole.along.b});
            }
        }
    }
    constexpr float kPostProud = 0.02f;
    const float reach = kShellThickness + kCladding - kHalfWall + kPostProud;
    for (const FacilityLayout::OuterCorner& corner : layout.OuterCorners())
    {
        const glm::vec2 at{WorldX(corner.at.x), WorldZ(corner.at.y)};
        const glm::vec2 far = at + glm::vec2(corner.out) * reach;
        const float foot = corner.low == 0 ? skinBottom : Base(corner.low) - kSink;
        const bool buried = corner.high <= layout.ground;
        // At the end of a wall the building broke away from, FacilityLayout::Ruin
        const glm::ivec2 mine = corner.at + glm::ivec2(corner.out.x < 0 ? 0 : -1, corner.out.y < 0 ? 0 : -1);
        const bool broke = std::max(layout.ruin.Height(mine.x + corner.out.x, mine.y), layout.ruin.Height(mine.x, mine.y + corner.out.y)) >= corner.high;
        const float top = buried ? Base(corner.high) - 0.12f
                          : layout.outside.standalone && !layout.outside.hull && !broke ? Base(corner.high) + kParapet + kCapHeight + kPostProud
                          : broke                               ? Base(corner.high) - 0.09f
                                                                : Base(corner.high) + 0.03f;
        const float under = Base(layout.ground) - 0.25f;
        if (foot < under)
        {
            Box(out, Kind::Foundation, {std::min(at.x, far.x), foot, std::min(at.y, far.y)}, {std::max(at.x, far.x), under, std::max(at.y, far.y)});
        }
        Box(out, Kind::Cladding, {std::min(at.x, far.x), std::max(foot, under), std::min(at.y, far.y)}, {std::max(at.x, far.x), top, std::max(at.y, far.y)});
        if (broke && !buried)
        {
            Box(out, layout.outside.roofing ? Kind::Roofing : Kind::Floor, {std::min(at.x, far.x), top, std::min(at.y, far.y)},
                {std::max(at.x, far.x), Base(corner.high) + 0.03f, std::max(at.y, far.y)});
        }
    }
}

// The crawlspaces, lined in sheet metal (their floors are Slabs')
void DuctRoofs(const FacilityLayout& layout, int f, const Openings& openings, Blueprint& out)
{
    const float y0 = Base(f) + kDuct;
    const float y1 = Base(f) + kClear;
    const auto duct = [&](int x, int z) { return layout.At(f, x, z) == Cell::Duct; };
    // Whether a side of a duct cell is a mouth
    const auto mouth = [&](int x, int z, int dx, int dz)
    {
        const int lx = dx > 0 ? x : x + dx;
        const int lz = dz > 0 ? z : z + dz;
        const auto found = openings.find({f, lx, lz, dx != 0 ? 0 : 1});
        return found != openings.end() && found->second.height <= kDuct + 0.01f;
    };
    for (int z = 0; z < layout.depth; ++z)
    {
        for (int x = 0; x < layout.width; ++x)
        {
            if (!duct(x, z))
            {
                continue;
            }
            const bool openW = duct(x - 1, z) || mouth(x, z, -1, 0);
            const bool openE = duct(x + 1, z) || mouth(x, z, 1, 0);
            const bool openN = duct(x, z - 1) || mouth(x, z, 0, -1);
            const bool openS = duct(x, z + 1) || mouth(x, z, 0, 1);
            const float xlo = WorldX(x) + (duct(x - 1, z) ? 0.0f : kHalfWall);
            const float xhi = WorldX(x + 1) - (duct(x + 1, z) ? 0.0f : kHalfWall);
            const float zlo = WorldZ(z) + (duct(x, z - 1) ? 0.0f : kHalfWall);
            const float zhi = WorldZ(z + 1) - (duct(x, z + 1) ? 0.0f : kHalfWall);
            // The duct the one size all along
            const float cx = (WorldX(x) + WorldX(x + 1)) * 0.5f;
            const float cz = (WorldZ(z) + WorldZ(z + 1)) * 0.5f;
            const float half = FacilityLayout::kDuctWidth * 0.5f;
            const float base = Base(f);
            const auto fill = [&](float x0, float z0, float x1, float z1)
            {
                if (x1 - x0 > 0.001f && z1 - z0 > 0.001f)
                {
                    Box(out, Kind::Duct, {x0, base, z0}, {x1, y0, z1});
                }
            };
            fill(xlo, zlo, cx - half, cz - half);
            fill(cx + half, zlo, xhi, cz - half);
            fill(xlo, cz + half, cx - half, zhi);
            fill(cx + half, cz + half, xhi, zhi);
            if (!openN)
            {
                fill(cx - half, zlo, cx + half, cz - half);
            }
            if (!openS)
            {
                fill(cx - half, cz + half, cx + half, zhi);
            }
            if (!openW)
            {
                fill(xlo, cz - half, cx - half, cz + half);
            }
            if (!openE)
            {
                fill(cx + half, cz - half, xhi, cz + half);
            }
        }
    }
    for (int z = 0; z < layout.depth; ++z)
    {
        for (int x = 0; x < layout.width; ++x)
        {
            if (!duct(x, z))
            {
                continue;
            }
            Box(out, Kind::Duct, {WorldX(x) + kHalfWall, y0, WorldZ(z) + kHalfWall},
                {WorldX(x + 1) - kHalfWall, y1, WorldZ(z + 1) - kHalfWall});
            if (duct(x + 1, z))
            {
                Box(out, Kind::Duct, {WorldX(x + 1) - kHalfWall, y0, WorldZ(z) + kHalfWall},
                    {WorldX(x + 1) + kHalfWall, y1, WorldZ(z + 1) - kHalfWall});
            }
            if (duct(x, z + 1))
            {
                Box(out, Kind::Duct, {WorldX(x) + kHalfWall, y0, WorldZ(z + 1) - kHalfWall},
                    {WorldX(x + 1) - kHalfWall, y1, WorldZ(z + 1) + kHalfWall});
            }
            if (duct(x + 1, z) && duct(x, z + 1) && duct(x + 1, z + 1))
            {
                Box(out, Kind::Duct, {WorldX(x + 1) - kHalfWall, y0, WorldZ(z + 1) - kHalfWall},
                    {WorldX(x + 1) + kHalfWall, y1, WorldZ(z + 1) + kHalfWall});
            }
        }
    }
}

// A point in a stairwell
glm::vec2 InWell(const FacilityLayout::Stairwell& well, float along, float across)
{
    if (well.alongX)
    {
        const float x = well.rising ? WorldX(well.min.x) + along : WorldX(well.max.x + 1) - along;
        return {x, WorldZ(well.min.y) + across};
    }
    const float z = well.rising ? WorldZ(well.min.y) + along : WorldZ(well.max.y + 1) - along;
    return {WorldX(well.min.x) + across, z};
}

// The steel on a flight: nosings on its treads, a skirting up either wall, a handrail along each
MeshData FlightSteel(float wide, float rise, float run, int steps)
{
    MeshData mesh;
    const float half = wide * 0.5f;
    const auto box = [&](const glm::vec3& centre, const glm::vec3& size, const glm::quat& turn = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    { mesh.Append(Primitives::Box(size), glm::translate(glm::mat4(1.0f), centre) * glm::mat4_cast(turn)); };
    const auto rod = [&](const glm::vec3& a, const glm::vec3& b, float radius)
    {
        const glm::vec3 along = b - a;
        const glm::quat turn = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(along));
        mesh.Append(Primitives::Cylinder(radius, glm::length(along), 12), glm::translate(glm::mat4(1.0f), (a + b) * 0.5f) * glm::mat4_cast(turn));
    };
    for (int step = 0; step < steps; ++step)
    {
        const float top = rise * static_cast<float>(step + 1);
        const float front = run * static_cast<float>(step);
        // An angle over the edge, three ribs along the top of it
        box({0.0f, top - 0.018f, front - 0.003f}, {wide - 0.12f, 0.044f, 0.008f});
        box({0.0f, top + 0.002f, front + 0.028f}, {wide - 0.12f, 0.005f, 0.062f});
        for (int rib = 0; rib < 3; ++rib)
        {
            box({0.0f, top + 0.0055f, front + 0.014f + 0.016f * static_cast<float>(rib)}, {wide - 0.16f, 0.003f, 0.006f});
        }
    }
    const float high = rise * static_cast<float>(steps);
    const float length = run * static_cast<float>(steps);
    const float slope = std::atan2(high, length);
    const glm::quat pitch = glm::angleAxis(-slope, glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::vec3 up{0.0f, std::sin(slope), std::cos(slope)};
    const glm::vec3 off{0.0f, std::cos(slope), -std::sin(slope)};
    const float along = std::hypot(high, length);
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 foot{side * (half - 0.006f), rise, 0.0f};
        box(foot + up * (along * 0.5f - 0.1f) + off * 0.02f, {0.014f, 0.24f, along - 0.1f}, pitch);
        box(foot + up * (along * 0.5f - 0.1f) + off * 0.14f - glm::vec3(side * 0.006f, 0.0f, 0.0f), {0.026f, 0.012f, along - 0.1f}, pitch);
        // The rail, its ends turned in to the wall
        constexpr float kOut = 0.075f;
        constexpr float kRadius = 0.021f;
        const float x = side * (half - kOut);
        const glm::vec3 a{x, rise + 0.92f, -0.12f};
        const glm::vec3 b{x, high + 0.92f, length + 0.02f};
        rod(a, b, kRadius);
        for (const glm::vec3& end : {a, b})
        {
            rod(end, {side * half, end.y, end.z}, kRadius);
            mesh.Append(Primitives::Sphere(kRadius, 12, 8), glm::translate(glm::mat4(1.0f), end));
        }
        constexpr int kBrackets = 5;
        for (int k = 0; k < kBrackets; ++k)
        {
            const glm::vec3 p = glm::mix(a, b, (static_cast<float>(k) + 0.5f) / static_cast<float>(kBrackets));
            rod(p - glm::vec3(0.0f, 0.02f, 0.0f), p - glm::vec3(0.0f, 0.07f, 0.0f), 0.007f);
            rod(p - glm::vec3(0.0f, 0.07f, 0.0f), glm::vec3(side * half, p.y - 0.07f, p.z), 0.007f);
            box({side * (half - 0.004f), p.y - 0.07f, p.z}, {0.008f, 0.07f, 0.05f});
        }
    }
    return mesh;
}

// Which way a flight climbs
float ClimbYaw(const FacilityLayout::Stairwell& well)
{
    if (well.alongX)
    {
        return well.rising ? glm::half_pi<float>() : -glm::half_pi<float>();
    }
    return well.rising ? 0.0f : glm::pi<float>();
}

// A ladder's hatch, in the ladder's frame (LadderFrame)
constexpr float kHatchHalf = 0.6f;
constexpr float kHatchOut = 1.1f;
constexpr float kPoolHalf = FacilityMap::kPoolHalf;
// Where the climber steps off at the top, out from the wall
constexpr float kLadderTopOut = 1.65f;

// A ladder up the back wall of its cell (FacilityLayout::Stairwell::Way::Ladder)
struct LadderFrame
{
    glm::vec2 foot{0.0f};
    glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};

    glm::vec3 At(float base, const glm::vec3& local) const { return glm::vec3(foot.x, base, foot.y) + turn * local; }
};

LadderFrame FrameOf(const FacilityLayout::Stairwell& well)
{
    return {InWell(well, kCell - kHalfWall, kCell * 0.5f), glm::angleAxis(ClimbYaw(well), glm::vec3(0.0f, 1.0f, 0.0f))};
}

constexpr float kVentHalf = 0.45f;

void Slab(Blueprint& out, float top, glm::vec2 a, glm::vec2 b, Kind finish = Kind::Floor)
{
    if (finish == Kind::Earth)
    {
        // Well under the ground drawn over it, however that dips
        top -= kEarthDeep;
        Box(out, finish, {a.x, top - kFinish, a.y}, {b.x, top, b.y});
        Box(out, Kind::Ceiling, {a.x, top + kEarthDeep - kSlab, a.y}, {b.x, top - kFinish, b.y});
        return;
    }
    Box(out, finish, {a.x, top - kFinish, a.y}, {b.x, top, b.y});
    Box(out, Kind::Ceiling, {a.x, top - kSlab, a.y}, {b.x, top - kFinish, b.y});
}

// Every floor's slab, and the roof over the top of each part
void Slabs(const FacilityLayout& layout, Blueprint& out)
{
    const int w = layout.width;
    const int d = layout.depth;
    for (int f = 0; f <= layout.floors; ++f)
    {
        const float top = Base(f);
        std::vector<int> kind(static_cast<size_t>(w * d), 0);
        for (int z = 0; z < d; ++z)
        {
            for (int x = 0; x < w; ++x)
            {
                const int h = layout.Height(x, z);
                // None over a hall two storeys high, Cell::Void
                kind[static_cast<size_t>(z * w + x)] = h > f ? (layout.At(f, x, z) == Cell::Duct ? 3 : layout.At(f, x, z) == Cell::Void ? 0 : 1)
                                                       : h == f && h > 0 ? (layout.Skylit(x, z) ? 0 : f == layout.ground ? (layout.At(f, x, z) == Cell::Outside ? 4 : 1) : 2) : 0;
            }
        }
        for (const FacilityLayout::Stairwell& well : layout.stairwells)
        {
            if (well.way == FacilityLayout::Stairwell::Way::Lift && f >= well.floor && f <= well.Top())
            {
                // A lift's shaft open from its pit up through every floor it stops at
                kind[static_cast<size_t>(well.min.y * w + well.min.x)] = 0;
                if (f == well.floor)
                {
                    const glm::vec3 lo = FacilityMap::ToWorld(f, glm::vec2(well.min));
                    const glm::vec3 hi = FacilityMap::ToWorld(f, glm::vec2(well.max + glm::ivec2(1)));
                    Slab(out, top - kLiftPit, {lo.x, lo.z}, {hi.x, hi.z});
                }
                continue;
            }
            if (well.floor + 1 != f)
            {
                continue;
            }
            for (int z = well.min.y; z <= well.max.y; ++z)
            {
                for (int x = well.min.x; x <= well.max.x; ++x)
                {
                    kind[static_cast<size_t>(z * w + x)] = 0;
                }
            }
            if (well.way == FacilityLayout::Stairwell::Way::Ladder)
            {
                // The cell's floor round its hatch
                const LadderFrame frame = FrameOf(well);
                const float edge = kCell * 0.5f;
                const auto slab = [&](float x0, float z0, float x1, float z1)
                {
                    const glm::vec3 a = frame.At(top, {x0, 0.0f, z0});
                    const glm::vec3 b = frame.At(top, {x1, 0.0f, z1});
                    Slab(out, top, {std::min(a.x, b.x), std::min(a.z, b.z)}, {std::max(a.x, b.x), std::max(a.z, b.z)});
                };
                slab(-edge, -(kCell - kHalfWall), edge, -kHatchOut);
                slab(-edge, -kHatchOut, -kHatchHalf, kHalfWall);
                slab(kHatchHalf, -kHatchOut, edge, kHalfWall);
                continue;
            }
            Slab(out, top, InWell(well, kFoot + kFlight, 0.0f), InWell(well, 3.0f * kCell, kCell));
        }
        // A ceiling vent's hole through the floor between (FacilityLayout::drops)
        for (const FacilityLayout::Drop& drop : layout.drops)
        {
            if (drop.floor != f)
            {
                continue;
            }
            kind[static_cast<size_t>(drop.cell.y * w + drop.cell.x)] = 0;
            const float x0 = WorldX(drop.cell.x);
            const float z0 = WorldZ(drop.cell.y);
            const float x1 = WorldX(drop.cell.x + 1);
            const float z1 = WorldZ(drop.cell.y + 1);
            const float mx = (x0 + x1) * 0.5f;
            const float mz = (z0 + z1) * 0.5f;
            Slab(out, top, {x0, z0}, {mx - kVentHalf, z1}, Kind::Duct);
            Slab(out, top, {mx + kVentHalf, z0}, {x1, z1}, Kind::Duct);
            Slab(out, top, {mx - kVentHalf, z0}, {mx + kVentHalf, mz - kVentHalf}, Kind::Duct);
            Slab(out, top, {mx - kVentHalf, mz + kVentHalf}, {mx + kVentHalf, z1}, Kind::Duct);
        }
        // A moon pool's hole through the lowest floor (FacilityLayout::moonPool)
        if (f == 0 && layout.HasMoonPool())
        {
            const glm::ivec2 c = layout.moonPool;
            kind[static_cast<size_t>(c.y * w + c.x)] = 0;
            const float x0 = WorldX(c.x);
            const float z0 = WorldZ(c.y);
            const float x1 = WorldX(c.x + 1);
            const float z1 = WorldZ(c.y + 1);
            const float mx = (x0 + x1) * 0.5f;
            const float mz = (z0 + z1) * 0.5f;
            Slab(out, top, {x0, z0}, {mx - kPoolHalf, z1});
            Slab(out, top, {mx + kPoolHalf, z0}, {x1, z1});
            Slab(out, top, {mx - kPoolHalf, z0}, {mx + kPoolHalf, mz - kPoolHalf});
            Slab(out, top, {mx - kPoolHalf, mz + kPoolHalf}, {mx + kPoolHalf, z1});
        }
        // Under the walls round what stands, the ground's floor carried on over the buried parts' lowered roofs
        for (int z = 0; f == layout.ground && z < d; ++z)
        {
            for (int x = 0; x < w; ++x)
            {
                const auto at = [&](int cx, int cz) { return cx < 0 || cz < 0 || cx >= w || cz >= d ? 0 : kind[static_cast<size_t>(cz * w + cx)]; };
                if (at(x, z) != 4)
                {
                    continue;
                }
                constexpr float kWide = 0.107f; // Just past the walls' ends
                const auto stands = [&](int cx, int cz) { return layout.Height(cx, cz) > f; };
                const glm::vec2 a{WorldX(x), WorldZ(z)};
                const glm::vec2 b{WorldX(x + 1), WorldZ(z + 1)};
                const bool north = stands(x, z - 1);
                const bool south = stands(x, z + 1);
                const auto strip = [&](glm::vec2 lo, glm::vec2 hi)
                {
                    Box(out, Kind::Earth, {lo.x, top - kFinish, lo.y}, {hi.x, top, hi.y});
                    Box(out, Kind::Ceiling, {lo.x, top - kEarthDeep, lo.y}, {hi.x, top - kFinish, hi.y});
                };
                if (north)
                {
                    strip(a, {b.x, a.y + kWide});
                }
                if (south)
                {
                    strip({a.x, b.y - kWide}, b);
                }
                const float z0 = a.y + (north ? kWide : 0.0f);
                const float z1 = b.y - (south ? kWide : 0.0f);
                if (stands(x - 1, z))
                {
                    strip({a.x, z0}, {a.x + kWide, z1});
                }
                if (stands(x + 1, z))
                {
                    strip({b.x - kWide, z0}, {b.x, z1});
                }
            }
        }
        // As few rectangles as a row-by-row sweep finds, floors, roofs
        for (const int want : {1, 2, 3, 4})
        {
            const Kind finish = want == 4 ? Kind::Earth : want == 3 ? Kind::Duct : want == 2 && layout.outside.roofing ? Kind::Roofing : Kind::Floor;
            std::vector<bool> used(kind.size(), false);
            const auto open = [&](int x, int z)
            { return kind[static_cast<size_t>(z * w + x)] == want && !used[static_cast<size_t>(z * w + x)]; };
            for (int z = 0; z < d; ++z)
            {
                for (int x = 0; x < w; ++x)
                {
                    if (!open(x, z))
                    {
                        continue;
                    }
                    // Each room's roof on its own in a hull, which may be drawn without some of them
                    const bool apart = want == 2 && layout.outside.hull && f > 0;
                    const int under = apart ? Space(layout, f - 1, x, z) : 0;
                    const auto same = [&](int i, int k) { return !apart || Space(layout, f - 1, i, k) == under; };
                    int x1 = x;
                    while (x1 + 1 < w && open(x1 + 1, z) && same(x1 + 1, z))
                    {
                        ++x1;
                    }
                    int z1 = z;
                    while (z1 + 1 < d)
                    {
                        bool whole = true;
                        for (int i = x; i <= x1 && whole; ++i)
                        {
                            whole = open(i, z1 + 1) && same(i, z1 + 1);
                        }
                        if (!whole)
                        {
                            break;
                        }
                        ++z1;
                    }
                    for (int k = z; k <= z1; ++k)
                    {
                        for (int i = x; i <= x1; ++i)
                        {
                            used[static_cast<size_t>(k * w + i)] = true;
                        }
                    }
                    Slab(out, top, {WorldX(x), WorldZ(z)}, {WorldX(x1 + 1), WorldZ(z1 + 1)}, finish);
                }
            }
        }
    }
}

glm::vec2 Forward(float yaw)
{
    // What a thing faces
    return {-std::sin(yaw), -std::cos(yaw)};
}

bool BacksOntoWall(const FacilityLayout& layout, const FacilityLayout::Placed& thing)
{
    const glm::ivec2 cell{static_cast<int>(std::floor(thing.at.x)), static_cast<int>(std::floor(thing.at.y))};
    const glm::vec2 back = -Forward(thing.yaw);
    const glm::ivec2 behind = cell + glm::ivec2(static_cast<int>(std::round(back.x)), static_cast<int>(std::round(back.y)));
    return layout.RoomAt(thing.floor, cell.x, cell.y) != layout.RoomAt(thing.floor, behind.x, behind.y);
}

// Where something `depth` deep stands against the wall behind it
glm::vec3 AgainstWall(const FacilityLayout& layout, const FacilityLayout::Placed& thing, float depth)
{
    if (!BacksOntoWall(layout, thing))
    {
        return FacilityMap::ToWorld(thing.floor, thing.at);
    }
    const glm::vec2 cell = glm::floor(thing.at) + glm::vec2(0.5f);
    const glm::vec2 at = glm::vec2(WorldX(cell.x), WorldZ(cell.y)) -
                         Forward(thing.yaw) * (kCell * 0.5f - kHalfWall - depth * 0.5f - 0.02f);
    return {at.x, Base(thing.floor), at.y};
}

// What is left in a cabinet
const char* SupplyItem(uint32_t roll)
{
    roll %= 100;
    return roll < 40 ? "battery" : roll < 75 ? "flare" : "medkit";
}

void AddPiece(Blueprint& out, Kind kind, glm::vec3 floorAt, glm::vec3 size, float yaw)
{
    FacilityMap::Piece piece;
    piece.kind = kind;
    piece.centre = floorAt + glm::vec3(0.0f, size.y * 0.5f, 0.0f);
    piece.size = size;
    piece.yaw = yaw;
    out.pieces.push_back(piece);
}

void Things(const FacilityLayout& layout, Blueprint& out)
{
    for (size_t i = 0; i < layout.things.size(); ++i)
    {
        const FacilityLayout::Placed& thing = layout.things[i];
        const uint32_t roll = Mix(layout.seed, static_cast<uint32_t>(i));
        switch (thing.thing)
        {
        case FacilityLayout::Thing::Locker:
            out.placements.lockers.push_back({AgainstWall(layout, thing, kLockerDepth), thing.yaw});
            break;
        case FacilityLayout::Thing::AmmoCrate:
            out.placements.ammoCrates.push_back({AgainstWall(layout, thing, kAmmoCrateDepth), thing.yaw});
            break;
        case FacilityLayout::Thing::Supplies:
        case FacilityLayout::Thing::Keycard:
        {
            const glm::vec3 at = AgainstWall(layout, thing, kStandDepth);
            const glm::ivec2 cell(glm::floor(thing.at));
            const int room = layout.RoomAt(thing.floor, cell.x, cell.y);
            const Stand& stand = StandFor(room >= 0 ? layout.rooms[static_cast<size_t>(room)].purpose : FacilityLayout::Purpose::None, roll);
            const glm::quat turn = glm::angleAxis(thing.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            FacilityMap::Dressing model;
            model.form = FacilityMap::Dressing::Form::Model;
            model.kind = Kind::Furniture;
            model.centre = at;
            model.size = glm::vec3(1.0f);
            model.rotation = turn;
            model.text = stand.model;
            out.furnishing.push_back(model);
            for (const auto& [lo, hi] : stand.solid)
            {
                AddPiece(out, Kind::Furniture, at + turn * glm::vec3((lo.x + hi.x) * 0.5f, lo.y, (lo.z + hi.z) * 0.5f), hi - lo, thing.yaw);
            }
            const size_t first = (roll >> 12) % stand.spots.size();
            if (thing.thing == FacilityLayout::Thing::Keycard)
            {
                out.placements.items.push_back({"keycard", 1, at + turn * stand.spots[first]});
                break;
            }
            const int count = 1 + static_cast<int>((roll >> 8) % 2);
            for (int k = 0; k < count; ++k)
            {
                out.placements.items.push_back({SupplyItem(Mix(roll, static_cast<uint32_t>(k))), 1, at + turn * stand.spots[(first + static_cast<size_t>(k)) % stand.spots.size()]});
            }
            break;
        }
        case FacilityLayout::Thing::Pillar:
            AddPiece(out, Kind::Pillar, FacilityMap::ToWorld(thing.floor, thing.at), {thing.size.x, thing.height, thing.size.y}, 0.0f);
            break;
        case FacilityLayout::Thing::Breaker:
            break; // something to use
        }
    }
}

// An airlock built out from a way out (FacilityLayout::Outside::airlocks)
void Vestibule(const FacilityLayout& layout, int floor, glm::vec2 line, glm::vec2 outward, float skin, bool outside, glm::vec2 inside, float depth, glm::vec2 doorway, size_t inner, Blueprint& out,
               bool wayOut = false, float centre = 0.0f)
{
    const float base = Base(floor);
    const glm::vec2 along{std::abs(outward.y), std::abs(outward.x)};
    const float front = skin + depth; // its far wall's inside face
    const float half = inside.x * 0.5f;
    const float lo = centre - half; // its sides, along
    const float hi = centre + half;
    const float top = base + (outside ? inside.y : inside.y - 0.2f);
    const float kThick = outside ? FacilitySpec::kAirlockWall : wayOut ? 0.18f : 0.1f;
    const Kind shell = outside ? Kind::Cladding : Kind::Wall; // Lined inside, below
    const auto world = [&](float a, float o, float y)
    {
        const glm::vec2 p = line + along * a + outward * o;
        return glm::vec3(p.x, y, p.y);
    };
    // A box from `a0` to `a1` along, `o0` to `o1` out, `y0` to `y1` up
    const auto piece = [&](Kind kind, float a0, float a1, float o0, float o1, float y0, float y1)
    {
        const glm::vec3 lo = glm::min(world(a0, o0, y0), world(a1, o1, y1));
        const glm::vec3 hi = glm::max(world(a0, o0, y0), world(a1, o1, y1));
        AddPiece(out, kind, {(lo.x + hi.x) * 0.5f, lo.y, (lo.z + hi.z) * 0.5f}, hi - lo, 0.0f);
    };
    const auto dressed = [&](Kind kind, float a0, float a1, float o0, float o1, float y0, float y1)
    {
        const glm::vec3 p = world(a0, o0, y0);
        const glm::vec3 q = world(a1, o1, y1);
        FacilityMap::Dressing box;
        box.kind = kind;
        box.centre = (p + q) * 0.5f;
        box.size = glm::abs(q - p);
        out.dressing.push_back(box);
    };
    // Its floor, its sides, its roof, and its far wall round its door
    if (outside && layout.outside.subsea)
    {
        // On the sea's floor, the building up on its legs
        piece(Kind::DarkSteel, lo - kThick, hi + kThick, skin, front + kThick, base - 0.35f, base);
        for (const float a : {lo, hi - 0.25f})
        {
            for (const float o : {skin + 0.3f, front - 0.05f})
            {
                piece(Kind::DarkSteel, a, a + 0.25f, o, o + 0.25f, base - 3.4f, base - 0.35f);
            }
        }
    }
    else if (outside)
    {
        piece(Kind::Foundation, lo - kThick, hi + kThick, skin, front + kThick, base - 0.6f, base);
    }
    // Outside, ring frames round it, a third and two thirds of the way out
    if (outside)
    {
        for (const float at : {skin + (front - skin) * 0.33f, skin + (front - skin) * 0.67f})
        {
            constexpr float kProud = 0.06f;
            constexpr float kWide = 0.16f;
            dressed(Kind::Trim, lo - kThick - kProud, lo - kThick, at, at + kWide, base + 0.02f, top + kThick + kProud * 0.5f);
            dressed(Kind::Trim, hi + kThick, hi + kThick + kProud, at, at + kWide, base + 0.02f, top + kThick + kProud * 0.5f);
            dressed(Kind::Trim, lo - kThick - kProud, hi + kThick + kProud, at, at + kWide, top + kThick, top + kThick + kProud);
        }
    }
    // Inside a building, up to its ceiling
    const float roof = outside ? top + kThick : base + kClear;
    piece(shell, lo - kThick, lo, skin, front + kThick, base, roof);
    piece(shell, hi, hi + kThick, skin, front + kThick, base, roof);
    piece(shell, lo, hi, skin, front + kThick, top, roof);
    const float door = doorway.x * 0.5f;
    const bool rolls = out.placements.doors[inner].rollUp;
    piece(shell, lo, -door, front, front + kThick, base, top);
    piece(shell, door, hi, front, front + kThick, base, top);
    piece(shell, -door, door, front, front + kThick, base + doorway.y, top);
    if (outside)
    {
        // Its sill, over where the floors either side of the door meet
        dressed(Kind::DarkSteel, -door, door, front - 0.012f, front + kThick + 0.006f, base - 0.05f, base + 0.008f);
    }
    // Lined inside with painted plate
    constexpr float kLine = 0.012f;
    dressed(Kind::Kit, lo, lo + kLine, skin + 0.01f, front - 0.01f, base + 0.02f, top - 0.02f);
    dressed(Kind::Kit, hi - kLine, hi, skin + 0.01f, front - 0.01f, base + 0.02f, top - 0.02f);
    dressed(Kind::Kit, lo + kLine, hi - kLine, skin + 0.01f, front - 0.01f, top - kLine, top);
    dressed(Kind::Kit, lo + kLine, -door, front - kLine, front, base + 0.02f, top - kLine);
    dressed(Kind::Kit, door, hi - kLine, front - kLine, front, base + 0.02f, top - kLine);
    dressed(Kind::Kit, -door, door, front - kLine, front, base + doorway.y, top - kLine);
    const float jamb = door + 0.12f;
    dressed(Kind::Kit, lo + kLine, -jamb, skin, skin + kLine, base + 0.02f, top - kLine);
    dressed(Kind::Kit, jamb, hi - kLine, skin, skin + kLine, base + 0.02f, top - kLine);
    dressed(Kind::Kit, -jamb, jamb, skin, skin + kLine, base + doorway.y + 0.14f, top - kLine);
    // Something modelled (airlock.py), its front turned to `facing`
    const auto fitted = [&](const char* name, const glm::vec3& at, glm::vec2 facing, const glm::vec3& size = glm::vec3(1.0f))
    {
        FacilityMap::Dressing model;
        model.form = FacilityMap::Dressing::Form::Model;
        model.kind = Kind::Steel;
        model.text = name;
        model.centre = at;
        model.size = size;
        model.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.y), glm::vec3(0.0f, 1.0f, 0.0f));
        out.dressing.push_back(model);
    };
    const auto lettered = [&](const char* text, const glm::vec3& at, glm::vec2 facing, float high)
    {
        FacilityMap::Dressing words;
        words.form = FacilityMap::Dressing::Form::Text;
        words.kind = Kind::Accent;
        words.text = text;
        words.centre = at;
        words.size = {Lettering::Width(words.text, high), high, 0.0f};
        words.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.y), glm::vec3(0.0f, 1.0f, 0.0f));
        out.dressing.push_back(words);
    };
    // Its floor a steel plate, striped before each door, grating down the middle
    dressed(Kind::Steel, lo + kLine, hi - kLine, skin + 0.01f, front - 0.01f, base, base + 0.006f);
    for (const float o : {skin + 0.06f, front - 0.18f})
    {
        for (int i = 0; i < 10; ++i)
        {
            const float a = -door + doorway.x * static_cast<float>(i) / 10.0f;
            dressed(i % 2 == 0 ? Kind::Accent : Kind::DarkSteel, a, a + doorway.x / 10.0f, o, o + 0.12f, base + 0.006f, base + 0.01f);
        }
    }
    const float grateFrom = skin + 0.24f;
    const float grateTo = front - 0.24f;
    const int tiles = std::max(static_cast<int>(std::lround(grateTo - grateFrom)), 1);
    const float tile = (grateTo - grateFrom) / static_cast<float>(tiles);
    for (int k = 0; k < tiles; ++k)
    {
        fitted("airlock_grate", world(0.0f, grateFrom + tile * (static_cast<float>(k) + 0.5f), base + 0.018f), outward, {doorway.x, 1.0f, tile});
    }
    const float mid = (skin + front) * 0.5f;
    const float deep = front - skin;
    const bool small = deep < 2.6f;
    // Ribs round it: up its walls, across its roof, a brace in each corner
    constexpr float kRib = 0.075f;
    constexpr float kRibWide = 0.14f;
    std::vector<float> ribs;
    if (small)
    {
        ribs = {mid + deep * 0.36f, mid - deep * 0.36f};
    }
    else
    {
        ribs = {skin + 0.24f, mid - 0.62f, mid + 0.62f, front - 0.24f};
    }
    for (const float o : ribs)
    {
        const float o0 = o - kRibWide * 0.5f;
        const float o1 = o + kRibWide * 0.5f;
        dressed(Kind::DarkSteel, lo + kLine, lo + kLine + kRib, o0, o1, base + 0.006f, top - kLine);
        dressed(Kind::DarkSteel, hi - kLine - kRib, hi - kLine, o0, o1, base + 0.006f, top - kLine);
        dressed(Kind::DarkSteel, lo + kLine + kRib, hi - kLine - kRib, o0, o1, top - kLine - kRib, top - kLine);
        for (const float s : {-1.0f, 1.0f})
        {
            constexpr float kBrace = 0.3f;
            const float corner = s < 0.0f ? lo + kLine + kRib : hi - kLine - kRib;
            FacilityMap::Dressing brace;
            brace.kind = Kind::DarkSteel;
            brace.centre = world(corner - s * kBrace * 0.5f, o, top - kLine - kRib - kBrace * 0.5f);
            brace.size = glm::vec3(kBrace * 1.4142f, 0.05f, kRibWide - 0.02f);
            // Leaning up and in from the wall
            const glm::vec3 x = glm::normalize(glm::vec3(-along.x * s, 1.0f, -along.y * s));
            const glm::vec3 z{outward.x, 0.0f, outward.y};
            brace.rotation = glm::normalize(glm::quat_cast(glm::mat3(x, glm::cross(z, x), z)));
            out.dressing.push_back(brace);
        }
    }
    // On each wall a vent, low, and the pipes that feed it along the top
    for (const float s : {-1.0f, 1.0f})
    {
        const float wall = centre + s * (half - kLine);
        const glm::vec2 facing = along * -s;
        fitted("airlock_vent", world(wall, mid, base + 0.44f), facing);
        const float high = top - 0.42f;
        const float run = deep - 0.04f;
        fitted("airlock_pipes", world(wall, mid, high), facing, {run, 1.0f, 1.0f});
        const int clamps = std::max(static_cast<int>(run / 1.1f), 2);
        for (int k = 0; k < clamps; ++k)
        {
            const float o = skin + 0.42f + (deep - 0.84f) * (clamps > 1 ? static_cast<float>(k) / static_cast<float>(clamps - 1) : 0.5f);
            fitted("airlock_clamp", world(wall, o, high), facing);
        }
        // Down to the vent
        const float drop0 = wall - s * 0.03f;
        const float drop1 = drop0 - s * 0.07f;
        dressed(Kind::Steel, std::min(drop0, drop1), std::max(drop0, drop1), mid + 0.34f, mid + 0.41f, base + 0.66f, high - 0.1f);
        if (!small)
        {
            fitted("airlock_rail", world(wall, mid - 0.13f, base + 1.08f), facing, {0.8f, 1.0f, 1.0f});
            // Its air, in bottles, between the last ribs on one side
            if (s > 0.0f && !rolls)
            {
                const float o = front - 0.24f - (front - 0.24f - mid - 0.62f) * 0.5f;
                fitted("airlock_bottles", world(wall, o, base + 0.006f), facing);
                piece(Kind::DarkSteel, wall - 0.15f, wall, o - 0.24f, o + 0.24f, base, base + 1.1f);
            }
        }
    }
    // A station's: padded between its ribs, a rail up each stretch of wall to go hand over hand by
    if (layout.outside.hull && !small && !rolls)
    {
        const float skirt = base + 0.2f;
        for (const float s : {-1.0f, 1.0f})
        {
            const float wall = centre + s * (half - kLine);
            for (const float o : {(skin + 0.24f + mid - 0.62f) * 0.5f, (front - 0.24f + mid + 0.62f) * 0.5f})
            {
                const bool bottled = s > 0.0f && o > mid;
                const float wide = (mid - 0.62f - skin - 0.24f) * 0.5f - 0.13f;
                for (const glm::vec2 span : {glm::vec2(skirt, base + 1.12f), glm::vec2(base + 1.2f, top - 0.62f)})
                {
                    if (bottled && span.x == skirt)
                    {
                        continue;
                    }
                    dressed(Kind::DarkSteel, std::min(wall, wall - s * 0.02f), std::max(wall, wall - s * 0.02f), o - wide - 0.03f, o + wide + 0.03f, span.x - 0.03f, span.y + 0.03f);
                    dressed(Kind::Cladding, std::min(wall - s * 0.02f, wall - s * 0.06f), std::max(wall - s * 0.02f, wall - s * 0.06f), o - wide, o + wide, span.x, span.y);
                }
                if (bottled)
                {
                    continue;
                }
                fitted("airlock_rail", world(wall - s * 0.06f, o, base + 1.72f), along * -s, {0.8f, 1.0f, 1.0f});
                FacilityMap::Dressing& rail = out.dressing.back();
                rail.rotation = rail.rotation * glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
            }
        }
    }
    if (outside || wayOut)
    {
        // Clear of the frame round the doorway
        const float over = base + doorway.y + 0.31f;
        const bool innerFirst = outside;
        // Over the building's own way out there is a lit sign already
        if (innerFirst)
        {
            lettered("INNER DOOR", world(0.0f, skin + kLine + 0.004f, over), outward, 0.12f);
        }
        lettered(innerFirst ? "OUTER DOOR" : "INNER DOOR", world(0.0f, front - kLine - 0.004f, over), -outward, 0.12f);
    }
    // Its name over its door, outside, but for a clean room's
    if (outside || wayOut)
    {
        FacilityMap::Dressing words;
        words.form = FacilityMap::Dressing::Form::Text;
        words.kind = Kind::Accent;
        words.text = "AIRLOCK";
        words.centre = world(0.0f, front + kThick + 0.006f, base + doorway.y + 0.22f);
        words.size = {Lettering::Width(words.text, 0.18f), 0.18f, 0.0f};
        const glm::vec3 facing{outward.x, 0.0f, outward.y};
        words.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
        out.dressing.push_back(words);
    }
    // A lamp in its roof, on the ground floor's circuit
    {
        FacilityMap::Lamp lamp;
        lamp.position = world(0.0f, (skin + front) * 0.5f, top - 0.08f);
        lamp.kind = LightKind::Ceiling;
        lamp.circuit = 10 + floor;
        for (const FacilityLayout::Lamp& planned : layout.lamps)
        {
            if (planned.floor == floor)
            {
                lamp.circuit = planned.circuit;
                break;
            }
        }
        lamp.range = small ? 4.0f : 6.5f;
        lamp.boundsMin = glm::min(world(lo, skin, base), world(hi, front, top));
        lamp.boundsMax = glm::max(world(lo, skin, base), world(hi, front, top));
        out.lamps.push_back(lamp);
    }
    // Its own door, in its far wall, opening out
    WorldObjects::PlacedDoor outer = out.placements.doors[inner];
    const glm::vec3 shift = world(0.0f, front + kThick * 0.5f, 0.0f) - world(0.0f, 0.0f, 0.0f);
    outer.hinge += glm::vec3(shift.x, 0.0f, shift.z);
    // Outside, turned the other way
    if (outside)
    {
        outer.openYaw = outer.closedYaw - (outer.openYaw - outer.closedYaw);
    }
    outer.style = WorldObjects::PlacedDoor::Style::Airlock;
    const bool slides = (outside || wayOut) && !outer.rollUp;
    outer.slides = slides;
    out.placements.doors[inner].slides = slides;
    outer.partner = static_cast<int>(inner);
    // The way to the outside, or to the building from a clean room
    outer.outside = outside;
    out.placements.doors[inner].outside = !outside;
    out.placements.doors[inner].style = WorldObjects::PlacedDoor::Style::Airlock;
    out.placements.doors[inner].partner = static_cast<int>(out.placements.doors.size());
    out.locks.emplace_back(glm::min(world(lo, skin, base), world(hi, front, top)), glm::max(world(lo, skin, base), world(hi, front, top)));
    if (outside || wayOut)
    {
        Blueprint::Vestibule room;
        room.min = glm::min(world(lo, skin, base), world(hi, front, top));
        room.max = glm::max(world(lo, skin, base), world(hi, front, top));
        room.inner = outside ? inner : out.placements.doors.size();
        room.outer = outside ? out.placements.doors.size() : inner;
        room.inward = outside ? -outward : outward;
        out.vestibules.push_back(room);
        PRED_LOG_DEBUG(Gameplay, "Airlock box {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}", room.min.x, room.min.y, room.min.z, room.max.x, room.max.y, room.max.z);
    }
    out.placements.doors.push_back(outer);
}

// A way out's airlock (FacilityLayout::Outside::airlocks)
void Airlock(const FacilityLayout& layout, const FacilityLayout::Exit& exit, size_t inner, Blueprint& out)
{
    const glm::vec2 outward = exit.side == 0 ? glm::vec2(-1.0f, 0.0f) : exit.side == 1 ? glm::vec2(1.0f, 0.0f)
                            : exit.side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
    const glm::vec2 line = exit.side == 0 ? glm::vec2(WorldX(exit.cell.x), WorldZ(static_cast<float>(exit.cell.y) + 0.5f))
                         : exit.side == 1 ? glm::vec2(WorldX(exit.cell.x + 1), WorldZ(static_cast<float>(exit.cell.y) + 0.5f))
                         : exit.side == 2 ? glm::vec2(WorldX(static_cast<float>(exit.cell.x) + 0.5f), WorldZ(exit.cell.y))
                                          : glm::vec2(WorldX(static_cast<float>(exit.cell.x) + 0.5f), WorldZ(exit.cell.y + 1));
    // A vehicle bay's wide enough and high enough round its shutter
    const glm::vec2 inside = exit.bay ? glm::vec2(FacilitySpec::kBayWidth + 0.6f, FacilitySpec::kBayHeight + 0.4f) : glm::vec2(kAirlockWidth, kAirlockHeight);
    Vestibule(layout, layout.ground, line, outward, kShellThickness + kCladding - kHalfWall, true, inside, kAirlockDepth,
              {FacilitySpec::ExitWidth(exit), FacilitySpec::ExitHeight(exit)}, inner, out);
}

// A way out's airlock built inside the building (FacilityLayout::Exit::roomy)
void InsideAirlock(const FacilityLayout& layout, const FacilityLayout::Exit& exit, size_t door, Blueprint& out)
{
    const glm::vec2 inward = exit.side == 0 ? glm::vec2(1.0f, 0.0f) : exit.side == 1 ? glm::vec2(-1.0f, 0.0f)
                           : exit.side == 2 ? glm::vec2(0.0f, 1.0f) : glm::vec2(0.0f, -1.0f);
    const glm::vec2 line = exit.side == 0 ? glm::vec2(WorldX(exit.cell.x), WorldZ(static_cast<float>(exit.cell.y) + 0.5f))
                         : exit.side == 1 ? glm::vec2(WorldX(exit.cell.x + 1), WorldZ(static_cast<float>(exit.cell.y) + 0.5f))
                         : exit.side == 2 ? glm::vec2(WorldX(static_cast<float>(exit.cell.x) + 0.5f), WorldZ(exit.cell.y))
                                          : glm::vec2(WorldX(static_cast<float>(exit.cell.x) + 0.5f), WorldZ(exit.cell.y + 1));
    // Out to the room's own walls where they are near
    float depth = FacilitySpec::kInsideAirlockDepth;
    float width = FacilitySpec::kInsideAirlockWidth;
    float centre = 0.0f;
    {
        const glm::ivec2 in = exit.side == 0 ? glm::ivec2(1, 0) : exit.side == 1 ? glm::ivec2(-1, 0) : exit.side == 2 ? glm::ivec2(0, 1) : glm::ivec2(0, -1);
        const glm::ivec2 sideways{std::abs(in.y), std::abs(in.x)};
        const int room = layout.RoomAt(layout.ground, exit.cell.x, exit.cell.y);
        const auto same = [&](glm::ivec2 c) { return layout.RoomAt(layout.ground, c.x, c.y) == room && layout.At(layout.ground, c.x, c.y) == Cell::Room; };
        int deep = 1;
        while (deep < 8 && same(exit.cell + in * deep))
        {
            ++deep;
        }
        int reach[2] = {8, 8};
        for (const int s : {-1, 1})
        {
            for (int d = 0; d < 2; ++d)
            {
                int k = 1;
                while (k < 8 && same(exit.cell + in * d + sideways * (s * k)))
                {
                    ++k;
                }
                reach[s < 0 ? 0 : 1] = std::min(reach[s < 0 ? 0 : 1], k - 1);
            }
        }
        // Room inside from the wall's face to the room's far wall
        const float roomDeep = static_cast<float>(deep) * FacilityLayout::kCell - (kHalfWall + 0.02f) - kHalfWall - 0.18f;
        // Along: from the door's middle to the room's wall on each side
        const float toWall[2] = {(static_cast<float>(reach[0]) + 0.5f) * FacilityLayout::kCell - kHalfWall - 0.18f,
                                 (static_cast<float>(reach[1]) + 0.5f) * FacilityLayout::kCell - kHalfWall - 0.18f};
        constexpr float kInFront = 2.6f;
        if (roomDeep - depth < kInFront)
        {
            depth = std::max(roomDeep - kInFront, FacilitySpec::kCleanAirlockDepth + 0.6f);
        }
        // Either side, out to the room's wall where that is near, and no slot left between them
        constexpr float kSlot = 2.2f;
        float sideA = -width * 0.5f;
        float sideB = width * 0.5f;
        if (toWall[0] - width * 0.5f < kSlot)
        {
            sideA = -(toWall[0] - 0.02f);
        }
        if (toWall[1] - width * 0.5f < kSlot)
        {
            sideB = toWall[1] - 0.02f;
        }
        width = sideB - sideA;
        // The sideways axis is +x or +z
        centre = (sideA + sideB) * 0.5f;
    }
    Vestibule(layout, layout.ground, line, inward, kHalfWall + 0.02f, false, {width, FacilitySpec::kInsideAirlockHeight}, depth,
              {FacilitySpec::ExitWidth(exit), FacilitySpec::ExitHeight(exit)}, door, out, true, centre);
}

// A clean room's (FacilityLayout::Room::clean)
void CleanRoomAirlock(const FacilityLayout& layout, const FacilityLayout::Door& door, size_t inner, Blueprint& out)
{
    const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
    const bool beyond = layout.RoomAt(door.floor, other.x, other.y) == door.room;
    const glm::vec2 into = door.side == 0 ? glm::vec2(beyond ? 1.0f : -1.0f, 0.0f) : glm::vec2(0.0f, beyond ? 1.0f : -1.0f);
    const glm::vec2 line = door.side == 0 ? glm::vec2(WorldX(door.cell.x + 1), WorldZ(static_cast<float>(door.cell.y) + 0.5f))
                                          : glm::vec2(WorldX(static_cast<float>(door.cell.x) + 0.5f), WorldZ(door.cell.y + 1));
    Vestibule(layout, door.floor, line, into, kHalfWall, false, {FacilitySpec::kCleanAirlockWidth, FacilitySpec::kCleanAirlockHeight}, FacilitySpec::kCleanAirlockDepth,
              {kDoorWidth, kDoorHeight}, inner, out);
}

void Doors(const FacilityLayout& layout, Blueprint& out)
{
    const float swing = glm::radians(100.0f);
    for (const FacilityLayout::Door& door : layout.doors)
    {
        if (!door.hasDoor)
        {
            continue;
        }
        WorldObjects::PlacedDoor placed;
        placed.width = kPanelWidth;
        placed.height = kPanelHeight;
        placed.locked = door.locked;
        {
            using Style = WorldObjects::PlacedDoor::Style;
            using P = FacilityLayout::Purpose;
            const P purpose = door.room >= 0 ? layout.rooms[static_cast<size_t>(door.room)].purpose : P::None;
            // Where the place is worked, its workshops'
            const bool works = layout.heavyDoors && (purpose == P::Workshop || purpose == P::Store || purpose == P::Warehouse);
            placed.style = door.locked || purpose == P::Servers || purpose == P::Control ? Style::Security : purpose == P::Plant || works ? Style::Heavy : Style::Room;
        }
        const float y = Base(door.floor) + 0.01f;
        // A panel reaches along its own +x from the hinge
        if (door.side == 0)
        {
            const float mid = WorldZ(static_cast<float>(door.cell.y) + 0.5f);
            placed.hinge = {WorldX(door.cell.x + 1), y, mid - kPanelWidth * 0.5f};
            placed.closedYaw = -glm::half_pi<float>();
            const bool roomBeyond = layout.RoomAt(door.floor, door.cell.x + 1, door.cell.y) == door.room;
            placed.openYaw = placed.closedYaw + (roomBeyond ? swing : -swing);
        }
        else
        {
            const float mid = WorldX(static_cast<float>(door.cell.x) + 0.5f);
            placed.hinge = {mid - kPanelWidth * 0.5f, y, WorldZ(door.cell.y + 1)};
            placed.closedYaw = 0.0f;
            const bool roomBeyond = layout.RoomAt(door.floor, door.cell.x, door.cell.y + 1) == door.room;
            placed.openYaw = roomBeyond ? -swing : swing;
        }
        // Two doors that would swing into each other
        const auto swingsTo = [](const WorldObjects::PlacedDoor& d)
        { return d.hinge + glm::vec3(std::cos(d.openYaw), 0.0f, -std::sin(d.openYaw)) * (d.width * 0.5f); };
        const auto clashes = [&](const WorldObjects::PlacedDoor& d)
        {
            for (const WorldObjects::PlacedDoor& other : out.placements.doors)
            {
                if (std::abs(other.hinge.y - d.hinge.y) < 0.5f && glm::distance(swingsTo(other), swingsTo(d)) < 1.3f)
                {
                    return true;
                }
            }
            return false;
        };
        if (clashes(placed))
        {
            WorldObjects::PlacedDoor flipped = placed;
            const glm::vec3 along{std::cos(placed.closedYaw), 0.0f, -std::sin(placed.closedYaw)};
            flipped.hinge = placed.hinge + along * kPanelWidth;
            flipped.closedYaw = placed.closedYaw + glm::pi<float>();
            flipped.openYaw = flipped.closedYaw - (placed.openYaw - placed.closedYaw);
            if (!clashes(flipped))
            {
                placed = flipped;
            }
        }
        out.placements.doors.push_back(placed);
        {
            const glm::vec3 along{std::cos(placed.closedYaw), 0.0f, -std::sin(placed.closedYaw)};
            const bool towards = placed.openYaw < placed.closedYaw; // swung to its own +z
            FacilityMap::Dressing frame;
            frame.form = FacilityMap::Dressing::Form::Model;
            frame.kind = Kind::Furniture;
            frame.text = towards ? "door_frame" : "door_frame_left";
            frame.centre = placed.hinge + along * (kPanelWidth * 0.5f) - glm::vec3(0.0f, 0.01f, 0.0f);
            frame.rotation = glm::angleAxis(placed.closedYaw + (towards ? 0.0f : glm::pi<float>()), glm::vec3(0.0f, 1.0f, 0.0f));
            out.furnishing.push_back(frame);
        }
        // A clean room's
        if (door.room >= 0 && layout.rooms[static_cast<size_t>(door.room)].clean)
        {
            CleanRoomAirlock(layout, door, out.placements.doors.size() - 1, out);
        }
    }
    const auto outer = [&](const FacilityLayout::Exit& way, int at, WorldObjects::PlacedDoor::Style style)
    {
        WorldObjects::PlacedDoor placed;
        placed.width = way.bay ? FacilitySpec::kBayWidth - 0.04f : kPanelWidth;
        placed.height = way.bay ? FacilitySpec::kBayHeight - 0.02f : kPanelHeight;
        placed.style = style;
        const float y = Base(at) + kSillTop + 0.004f; // just clear of its sill
        const auto [floor, lowX, lowZ, alongZ] = ExitKey(way, at);
        (void)floor;
        if (alongZ == 0)
        {
            const float mid = WorldZ(static_cast<float>(lowZ) + 0.5f);
            placed.hinge = {WorldX(lowX + 1), y, mid - placed.width * 0.5f};
            placed.closedYaw = -glm::half_pi<float>();
            // In, towards the building
            placed.openYaw = placed.closedYaw + (way.side == 0 ? swing : -swing);
        }
        else
        {
            const float mid = WorldX(static_cast<float>(lowX) + 0.5f);
            placed.hinge = {mid - placed.width * 0.5f, y, WorldZ(lowZ + 1)};
            placed.closedYaw = 0.0f;
            placed.openYaw = way.side == 2 ? -swing : swing;
        }
        // A vehicle bay's
        if (way.bay)
        {
            placed.rollUp = true;
            placed.openYaw = placed.closedYaw + 1.0f;
            const glm::vec2 inward = way.side == 0 ? glm::vec2(1.0f, 0.0f) : way.side == 1 ? glm::vec2(-1.0f, 0.0f)
                                   : way.side == 2 ? glm::vec2(0.0f, 1.0f) : glm::vec2(0.0f, -1.0f);
            const glm::vec2 along{std::abs(inward.y), std::abs(inward.x)};
            const glm::vec2 middle = alongZ == 0 ? glm::vec2(WorldX(lowX + 1), WorldZ(static_cast<float>(lowZ) + 0.5f))
                                                 : glm::vec2(WorldX(static_cast<float>(lowX) + 0.5f), WorldZ(lowZ + 1));
            const float base = Base(at);
            const auto inside = [&](float a0, float a1, float d0, float d1, float y0, float y1, Kind kind)
            {
                const glm::vec2 p = middle + along * a0 + inward * (kHalfWall + d0);
                const glm::vec2 q = middle + along * a1 + inward * (kHalfWall + d1);
                FacilityMap::Dressing box;
                box.kind = kind;
                box.centre = glm::vec3((p.x + q.x) * 0.5f, base + (y0 + y1) * 0.5f, (p.y + q.y) * 0.5f);
                box.size = glm::abs(glm::vec3(q.x - p.x, y1 - y0, q.y - p.y));
                out.furnishing.push_back(box);
            };
            const float half = FacilitySpec::kBayWidth * 0.5f;
            inside(-half - 0.12f, half + 0.12f, 0.004f, 0.32f, FacilitySpec::kBayHeight + 0.01f, kClear - 0.03f, Kind::DarkSteel);
            for (const float s : {-1.0f, 1.0f})
            {
                inside(s * half, s * (half + 0.07f), 0.004f, 0.11f, 0.0f, FacilitySpec::kBayHeight + 0.01f, Kind::Steel);
            }
        }
        out.placements.doors.push_back(placed);
    };
    for (const FacilityLayout::Exit& exit : layout.exits)
    {
        if (exit.torn)
        {
            continue;
        }
        outer(exit, layout.ground, exit.bay ? WorldObjects::PlacedDoor::Style::Heavy : WorldObjects::PlacedDoor::Style::Exit);
        if (layout.outside.airlocks && !exit.tubed) // None where a dry tube is built against it
        {
            // Inside the building where there is room for it behind the door
            PRED_LOG_DEBUG(Gameplay, "Airlock at the way out at cell {} {} (side {}): built {}", exit.cell.x, exit.cell.y, exit.side,
                           exit.roomy && !exit.bay ? "inside" : "out from the wall");
            if (exit.roomy && !exit.bay)
            {
                InsideAirlock(layout, exit, out.placements.doors.size() - 1, out);
            }
            else
            {
                Airlock(layout, exit, out.placements.doors.size() - 1, out);
            }
        }
    }
    for (const FacilityLayout::Exit& tunnel : layout.tunnels)
    {
        outer(tunnel, layout.ground - 1, WorldObjects::PlacedDoor::Style::Heavy);
    }
}

void Lamps(const FacilityLayout& layout, Blueprint& out)
{
    for (const FacilityLayout::Lamp& lamp : layout.lamps)
    {
        FacilityMap::Lamp placed;
        placed.position = FacilityMap::ToWorld(lamp.floor, lamp.at) + glm::vec3(0.0f, kClear - 0.04f, 0.0f);
        placed.circuit = lamp.circuit;
        placed.range = kCeilingLampRange;
        const bool outpost = layout.outside.outpost;
        const bool hung = lamp.floor + 1 == layout.floors && layout.Skylit(static_cast<int>(std::floor(lamp.at.x)), static_cast<int>(std::floor(lamp.at.y)));
        if (outpost)
        {
            // An outpost's, where people are at work
            placed.range = 9.0f;
            placed.strength = 2.4f;
        }
        switch (lamp.mood)
        {
        case FacilityLayout::LampMood::Steady:
            placed.mood = LightMood::Steady;
            break;
        case FacilityLayout::LampMood::Flicker:
            placed.mood = LightMood::Flicker;
            break;
        case FacilityLayout::LampMood::Failing:
            placed.mood = LightMood::Failing;
            break;
        case FacilityLayout::LampMood::Dead:
            placed.mood = LightMood::Dead;
            break;
        case FacilityLayout::LampMood::Emergency:
            // On its own battery, breathing red, where the strip lights have gone
            placed.kind = LightKind::Emergency;
            placed.mood = LightMood::Pulse;
            placed.range = kEmergencyLampRange;
            break;
        }
        // The box it lights
        const glm::ivec2 cell{static_cast<int>(std::floor(lamp.at.x)), static_cast<int>(std::floor(lamp.at.y))};
        glm::ivec2 low = cell;
        glm::ivec2 high = cell;
        const int room = layout.RoomAt(lamp.floor, cell.x, cell.y);
        const bool inWell = layout.At(lamp.floor, cell.x, cell.y) == Cell::Stair;
        int fromFloor = lamp.floor;
        if (room >= 0)
        {
            low = layout.rooms[static_cast<size_t>(room)].min;
            high = layout.rooms[static_cast<size_t>(room)].max;
        }
        else if (inWell)
        {
            // A ladder's
            for (const FacilityLayout::Stairwell& well : layout.stairwells)
            {
                const bool here = well.floor == lamp.floor || well.floor == lamp.floor - 1;
                if (here && cell.x >= well.min.x && cell.x <= well.max.x && cell.y >= well.min.y && cell.y <= well.max.y)
                {
                    low = glm::min(low == cell ? well.min : low, well.min);
                    high = glm::max(high == cell ? well.max : high, well.max);
                    if (well.way == FacilityLayout::Stairwell::Way::Flight)
                    {
                        fromFloor = std::min(fromFloor, well.floor);
                    }
                }
            }
        }
        else
        {
            const auto corridor = [&](int x, int z) { return layout.At(lamp.floor, x, z) == Cell::Corridor; };
            const auto run = [&](glm::ivec2 step, glm::ivec2& from, glm::ivec2& to)
            {
                from = cell;
                to = cell;
                while (corridor(from.x - step.x, from.y - step.y))
                {
                    from -= step;
                }
                while (corridor(to.x + step.x, to.y + step.y))
                {
                    to += step;
                }
                return std::abs(to.x - from.x) + std::abs(to.y - from.y);
            };
            glm::ivec2 xLow, xHigh, zLow, zHigh;
            const int alongX = run({1, 0}, xLow, xHigh);
            const int alongZ = run({0, 1}, zLow, zHigh);
            low = alongX >= alongZ ? xLow : zLow;
            high = alongX >= alongZ ? xHigh : zHigh;
        }
        placed.boundsMin = FacilityMap::ToWorld(fromFloor, glm::vec2(low)) - glm::vec3(0.0f, 0.02f, 0.0f);
        const bool tall = room >= 0 && layout.rooms[static_cast<size_t>(room)].tall;
        if (tall)
        {
            placed.position.y += kStorey;
            // At an outpost, high-bay lamps
            if (outpost && placed.kind == LightKind::Ceiling)
            {
                placed.range = 12.0f;
                placed.strength = 12.0f;
            }
        }
        placed.boundsMax = FacilityMap::ToWorld(tall ? lamp.floor + 1 : lamp.floor, glm::vec2(high + glm::ivec2(1))) + glm::vec3(0.0f, kClear + 0.02f, 0.0f);
        const bool inHall = room < 0 && !inWell && layout.Concourse(cell.x, cell.y);
        if (inHall)
        {
            // In a concourse: as much of it round the lamp as is square
            low = high = cell;
            const auto clear = [&](glm::ivec2 a, glm::ivec2 b)
            {
                for (int z = a.y; z <= b.y; ++z)
                {
                    for (int x = a.x; x <= b.x; ++x)
                    {
                        if (!layout.Concourse(x, z))
                        {
                            return false;
                        }
                    }
                }
                return true;
            };
            bool grew = true;
            while (grew && high.x - low.x < 16 && high.y - low.y < 16)
            {
                grew = false;
                for (const glm::ivec2 step : {glm::ivec2(1, 0), glm::ivec2(0, 1)})
                {
                    if (clear(low - step, high))
                    {
                        low -= step;
                        grew = true;
                    }
                    if (clear(low, high + step))
                    {
                        high += step;
                        grew = true;
                    }
                }
            }
            // One hung under the glass lights all its floors
            placed.range = hung ? 18.0f : 10.0f;
            placed.strength = hung ? 11.0f : 4.2f;
            placed.boundsMin = FacilityMap::ToWorld(hung ? 0 : lamp.floor, glm::vec2(low)) - glm::vec3(0.0f, 0.02f, 0.0f);
            placed.boundsMax = FacilityMap::ToWorld(hung ? layout.floors : lamp.floor, glm::vec2(high + glm::ivec2(1))) + glm::vec3(0.0f, hung ? 3.2f : kClear + 0.02f, 0.0f);
        }
        const int own = static_cast<int>(out.lamps.size());
        out.lamps.push_back(placed);
        if (room >= 0 || inWell || inHall)
        {
            continue;
        }
        // Every corridor that turns off this run near the lamp
        const auto corridorCell = [&](glm::ivec2 c) { return layout.At(lamp.floor, c.x, c.y) == Cell::Corridor; };
        const bool runAlongX = high.x != low.x || (high.y == low.y);
        const glm::ivec2 along = runAlongX ? glm::ivec2(1, 0) : glm::ivec2(0, 1);
        const glm::ivec2 perpendicular = runAlongX ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
        std::vector<std::pair<glm::ivec2, glm::ivec2>> made;
        for (glm::ivec2 c = low;; c += along)
        {
            const glm::vec3 centre = FacilityMap::ToWorld(lamp.floor, glm::vec2(c) + glm::vec2(0.5f));
            if (glm::distance(glm::vec2(centre.x, centre.z), glm::vec2(placed.position.x, placed.position.z)) < 7.0f)
            {
                for (const int sign : {-1, 1})
                {
                    const glm::ivec2 step = perpendicular * sign;
                    glm::ivec2 end = c + step;
                    if (!corridorCell(end))
                    {
                        continue;
                    }
                    int cells = 1;
                    while (corridorCell(end + step) && cells < 12)
                    {
                        end += step;
                        ++cells;
                    }
                    const glm::ivec2 branchLow = glm::min(c + step, end);
                    const glm::ivec2 branchHigh = glm::max(c + step, end);
                    if (std::find(made.begin(), made.end(), std::pair{branchLow, branchHigh}) != made.end())
                    {
                        continue;
                    }
                    made.emplace_back(branchLow, branchHigh);
                    FacilityMap::Lamp copy = placed;
                    copy.copyOf = own;
                    copy.boundsMin = FacilityMap::ToWorld(lamp.floor, glm::vec2(branchLow)) - glm::vec3(0.0f, 0.02f, 0.0f);
                    copy.boundsMax = FacilityMap::ToWorld(lamp.floor, glm::vec2(branchHigh + glm::ivec2(1))) + glm::vec3(0.0f, kClear + 0.02f, 0.0f);
                    out.lamps.push_back(copy);
                }
            }
            if (c == high)
            {
                break;
            }
        }
    }

    // Through every doorway and archway, each way
    const size_t ownLamps = out.lamps.size();
    for (const FacilityLayout::Door& door : layout.doors)
    {
        const glm::ivec2 other = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
        const glm::vec2 edge = glm::vec2(door.cell) + glm::vec2(0.5f) + (door.side == 0 ? glm::vec2(0.5f, 0.0f) : glm::vec2(0.0f, 0.5f));
        for (const auto& [from, to] : {std::pair{door.cell, other}, std::pair{other, door.cell}})
        {
            const glm::vec3 fromCentre = FacilityMap::ToWorld(door.floor, glm::vec2(from) + glm::vec2(0.5f));
            int best = -1;
            float nearest = 7.0f;
            for (size_t i = 0; i < ownLamps; ++i)
            {
                const FacilityMap::Lamp& lamp = out.lamps[i];
                const bool inside = fromCentre.x >= lamp.boundsMin.x && fromCentre.x <= lamp.boundsMax.x && fromCentre.z >= lamp.boundsMin.z &&
                                    fromCentre.z <= lamp.boundsMax.z && fromCentre.y >= lamp.boundsMin.y - 0.1f && fromCentre.y <= lamp.boundsMax.y;
                const float gap = glm::distance(glm::vec2(lamp.position.x, lamp.position.z), glm::vec2(fromCentre.x, fromCentre.z));
                if (inside && lamp.mood != LightMood::Dead && gap < nearest)
                {
                    nearest = gap;
                    best = static_cast<int>(i);
                }
            }
            if (best < 0)
            {
                continue;
            }
            const glm::vec2 across = glm::vec2(to - from);
            FacilityMap::Lamp spill = out.lamps[static_cast<size_t>(best)];
            spill.spillOf = best;
            // The middle of the doorway, a little below its top
            spill.position = FacilityMap::ToWorld(door.floor, edge) + glm::vec3(0.0f, 1.95f, 0.0f);
            spill.direction = glm::normalize(glm::vec3(across.x, -0.35f, across.y));
            glm::ivec2 low = to;
            glm::ivec2 high = to;
            const glm::ivec2 along = door.side == 0 ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
            const auto same = [&](glm::ivec2 c) { return layout.At(door.floor, c.x, c.y) == layout.At(door.floor, to.x, to.y) &&
                                                         layout.RoomAt(door.floor, c.x, c.y) == layout.RoomAt(door.floor, to.x, to.y); };
            if (same(to - along))
            {
                low -= along;
            }
            if (same(to + along))
            {
                high += along;
            }
            const glm::ivec2 deeper = to + glm::ivec2(across);
            if (same(deeper))
            {
                low = glm::min(low, deeper);
                high = glm::max(high, deeper);
            }
            spill.boundsMin = FacilityMap::ToWorld(door.floor, glm::vec2(low)) - glm::vec3(0.0f, 0.02f, 0.0f);
            spill.boundsMax = FacilityMap::ToWorld(door.floor, glm::vec2(high + glm::ivec2(1))) + glm::vec3(0.0f, kClear + 0.02f, 0.0f);
            out.lamps.push_back(spill);
        }
    }
}

const Material& MaterialOf(Kind kind)
{
    struct Made
    {
        Kind kind;
        const Material* plain;
        const char* surface;
        float metres;
        float keep;
    };
    static const Made kMade[] = {
        {Kind::Floor, &kFloorMaterial, "facility_floor", 3.0f, 0.3f},     {Kind::Ceiling, &kCeilingMaterial, "facility_ceiling", 3.0f, 0.3f},
        {Kind::Wall, &kWallMaterial, "facility_wall", 3.0f, 0.3f},        {Kind::Fill, &kWallMaterial, "facility_wall", 3.0f, 0.3f},
        {Kind::Duct, &kDuctMaterial, "pipe_steel", 1.2f, 0.35f},          {Kind::Pillar, &kPillarMaterial, "concrete_slab", 3.0f, 0.3f},
        {Kind::Enamel, &kEnamelMaterial, "helmet_composite", 0.8f, 0.0f},
        {Kind::Cladding, &kCladdingMaterial, "building_cladding", 4.0f, 0.2f}, {Kind::Sill, &kSillMaterial, "facility_stairs", 1.0f, 0.4f},
        {Kind::Foundation, &kFoundationMaterial, "concrete_slab", 3.0f, 0.3f},
        {Kind::RockFloor, &kRockFloorMaterial, "rock_ground", 3.0f, 0.55f},
        {Kind::Earth, &kEarthMaterial, "grass_dirt", 3.0f, 0.5f},
        {Kind::Wood, &kWoodMaterial, "tabletop", 1.2f, 0.45f},          {Kind::Cardboard, &kCardboardMaterial, "helmet_composite", 0.8f, 0.0f},
        {Kind::Fabric, &kFabricMaterial, "fabric_cushion", 0.8f, 0.3f},  {Kind::Bedding, &kBeddingMaterial, "fabric_cushion", 0.8f, 0.15f},
        {Kind::Steel, &kSteelMaterial, "pipe_steel", 1.0f, 0.1f},       {Kind::DarkSteel, &kDarkSteelMaterial, "pipe_steel", 1.0f, 0.1f},
        {Kind::Paint, &kPaintMaterial, "helmet_composite", 0.8f, 0.0f},     {Kind::Plastic, &kPlasticMaterial, "tabletop", 1.0f, 0.0f},
        {Kind::DarkPlastic, &kDarkPlasticMaterial, "weapon_polymer", 1.0f, 0.2f}, {Kind::Porcelain, &kPorcelainMaterial, "tabletop", 1.0f, 0.0f},
    };
    static std::vector<Material> laid;
    if (laid.empty())
    {
        for (const Made& made : kMade)
        {
            laid.push_back(Surfaces::Apply(*made.plain, made.surface, made.metres, made.keep));
            // Snowed and rained on as the ground is, but not the ground
            laid.back().weathering = 0.99f;
        }
    }
    for (size_t i = 0; i < std::size(kMade); ++i)
    {
        if (kMade[i].kind == kind)
        {
            return laid[i];
        }
    }
    return kWallMaterial;
}

// The middle of a wall clock's face (clutter.py)
constexpr float kClockHigh = 2.15f;

// A station's inside (FacilityLayout::Outside::Fit)
Material FitMaterial(Kind kind, const FacilityLayout::Outside& look)
{
    struct Part
    {
        const char* surface;
        float metres;
        glm::vec3 colour;
        float rough;
    };
    struct Set
    {
        Part wall;
        Part floor;
        Part ceiling;
    };
    static const Set kSets[] = {
        {{"ship_panel", 2.4f, {0.4f, 0.4f, 0.37f}, 0.65f}, {"deck_plate", 1.5f, {0.24f, 0.245f, 0.25f}, 0.65f}, {"ship_panel", 1.5f, {0.2f, 0.205f, 0.21f}, 0.8f}},
        {{"habitat_shell", 3.0f, {0.62f, 0.6f, 0.54f}, 0.6f}, {"facility_floor", 3.0f, {0.3f, 0.29f, 0.27f}, 0.7f}, {"habitat_shell", 2.4f, {0.55f, 0.54f, 0.5f}, 0.8f}},
        {{"bay_panel", 1.2f, {0.56f, 0.6f, 0.6f}, 0.45f}, {"bay_panel", 0.9f, {0.34f, 0.38f, 0.39f}, 0.4f}, {"bay_panel", 1.2f, {0.58f, 0.58f, 0.56f}, 0.9f}},
        {{"hull_plating", 3.0f, {0.27f, 0.28f, 0.29f}, 0.7f}, {"metal_grate", 1.2f, {0.2f, 0.2f, 0.2f}, 0.6f}, {"hull_dark", 3.0f, {0.13f, 0.133f, 0.138f}, 0.85f}},
        {{"blast_wall", 3.0f, {0.42f, 0.4f, 0.36f}, 0.85f}, {"concrete_slab", 3.0f, {0.3f, 0.3f, 0.29f}, 0.8f}, {"blast_wall", 3.0f, {0.3f, 0.29f, 0.27f}, 0.9f}},
    };
    const Set& set = kSets[static_cast<size_t>(look.fit) - 1];
    if (kind == Kind::Kit)
    {
        return Surfaces::Apply(Material::Diffuse(look.accent, 0.6f), "helmet_composite", 0.8f, 0.0f);
    }
    const Part& part = kind == Kind::Floor ? set.floor : kind == Kind::Ceiling ? set.ceiling : set.wall;
    const glm::vec3 tint = kind == Kind::Floor ? look.floors : kind == Kind::Ceiling ? glm::vec3(1.0f) : look.walls;
    Material made = Surfaces::Apply(Material::Diffuse(part.colour * tint, part.rough), part.surface, part.metres, 0.1f);
    made.weathering = 0.0f;
    return made;
}

// What its outside is made of (FacilityLayout::Outside)
Material OutsideMaterial(Kind kind, const FacilityLayout::Outside& look)
{
    Material made;
    if (look.hull)
    {
        switch (kind)
        {
        case Kind::Floor: return Surfaces::Apply(Material::Metal({0.2f, 0.205f, 0.21f}, 0.6f), "deck_plate", 1.5f, 0.1f);
        case Kind::Ceiling: return Surfaces::Apply(Material::Diffuse({0.1f, 0.103f, 0.108f}, 0.8f), "ship_panel", 1.5f, 0.0f);
        case Kind::Wall:
        case Kind::Fill: return Surfaces::Apply(Material::Diffuse({0.33f, 0.325f, 0.305f}, 0.6f), "ship_panel", 1.5f, 0.0f);
        default: break;
        }
    }
    if (look.fit != FacilityLayout::Outside::Fit::Building && (kind == Kind::Floor || kind == Kind::Ceiling || kind == Kind::Wall || kind == Kind::Fill || kind == Kind::Kit))
    {
        return FitMaterial(kind, look);
    }
    switch (kind)
    {
    case Kind::Cladding: made = Surfaces::Apply(Material::Diffuse(look.cladding, 0.85f), look.surface, 4.0f, 0.2f); break;
    case Kind::Trim: made = Surfaces::Apply(Material::Diffuse(look.trim, 0.6f), "helmet_composite", 0.8f, 0.0f); break;
    case Kind::Accent: made = Surfaces::Apply(Material::Diffuse(look.accent, 0.55f), "helmet_composite", 0.8f, 0.0f); break;
    case Kind::Kit: made = Surfaces::Apply(Material::Diffuse({0.5f, 0.51f, 0.5f}, 0.6f), "helmet_composite", 0.8f, 0.0f); break;
    case Kind::Roofing: made = Surfaces::Apply(Material::Diffuse({0.15f, 0.15f, 0.15f}, 0.95f), "asphalt", 3.0f, 0.3f); break;
    case Kind::Glazing:
        // Dark, and smooth enough to give back the sky
        made = Material::Metal({0.05f, 0.065f, 0.08f}, 0.12f);
        made.weathering = 0.3f;
        return made;
    case Kind::Screen:
        // A screen, lit
        made = Material::Diffuse({0.04f, 0.06f, 0.08f}, 0.2f);
        made.emissive = {0.18f, 0.32f, 0.42f};
        made.weathering = 0.0f;
        return made;
    case Kind::Print:
        made = Material::Diffuse(glm::vec3(1.0f), 0.7f);
        made.baseColorTexture = Surfaces::Prints();
        made.weathering = 0.15f;
        return made;
    case Kind::Display:
        made = Material::Diffuse(glm::vec3(0.5f), 0.25f);
        made.baseColorTexture = Surfaces::Prints();
        made.emissive = glm::vec3(0.85f);
        made.emissiveTextured = true;
        made.weathering = 0.0f;
        return made;
    case Kind::Glass:
        made = Material::Metal({0.14f, 0.16f, 0.17f}, 0.08f);
        made.glass = 0.12f;
        made.weathering = 0.0f;
        return made;
    case Kind::LitLetters:
        made = Material::Diffuse({0.9f, 0.88f, 0.8f}, 0.4f);
        made.emissive = {1.5f, 1.42f, 1.2f};
        made.weathering = 0.0f;
        return made;
    case Kind::Beacon:
        made = Material::Diffuse({0.5f, 0.03f, 0.02f}, 0.4f);
        made.emissive = {6.0f, 0.35f, 0.2f};
        made.weathering = 0.0f;
        return made;
    case Kind::Mirror:
        // Silvered glass, a little hazy
        made = Material::Metal({0.52f, 0.54f, 0.57f}, 0.32f);
        // Half metal, half the glass's own grey
        made.metallic = 0.45f;
        made.reflectivity = 0.85f;
        made.weathering = 0.0f;
        return made;
    case Kind::Lettering:
        // Paint, near white
        made = Material::Diffuse({0.86f, 0.86f, 0.82f}, 0.6f);
        made.weathering = 0.6f;
        return made;
    case Kind::Paper:
        made = Material::Diffuse({0.82f, 0.81f, 0.76f}, 0.9f);
        made.weathering = 0.5f;
        return made;
    case Kind::Leaf:
        made = Material::Diffuse(glm::vec3(1.0f), 0.7f);
        made.baseColorTexture = Surfaces::FoliageAtlas();
        made.cutout = true;
        return made;
    case Kind::Frost:
        // Rime and ice
        made = Surfaces::Apply(Material::Diffuse({0.8f, 0.86f, 0.93f}, 0.3f), "snow_02", 1.2f, 0.6f);
        made.weathering = 0.2f;
        return made;
    case Kind::Rubble: made = Surfaces::Apply(Material::Diffuse({0.4f, 0.39f, 0.37f}, 0.95f), "asphalt", 0.7f, 0.15f); break;
    case Kind::ExitSign:
        made = Material::Diffuse({0.04f, 0.26f, 0.1f}, 0.5f);
        made.weathering = 0.0f;
        return made;
    case Kind::Ceiling:
        // Square tiles
        made = Surfaces::Apply(Material::Diffuse({0.58f, 0.58f, 0.56f}, 0.9f), "bay_panel", 1.2f, 0.0f);
        made.normalTexture = {};
        break;
    case Kind::Carpet:
        made = Surfaces::Apply(Material::Diffuse(glm::mix(look.accent, glm::vec3(0.16f, 0.17f, 0.19f), 0.82f), 0.95f), "fabric_cushion", 0.8f, 0.0f);
        break;
    case Kind::Tile:
        made = Surfaces::Apply(Material::Diffuse({0.6f, 0.61f, 0.6f}, 0.45f), "bay_panel", 0.8f, 0.0f);
        made.normalTexture = {};
        break;
    case Kind::Wall:
    case Kind::Fill:
    case Kind::Floor:
        made = MaterialOf(kind);
        made.baseColor *= kind == Kind::Floor ? look.floors : look.walls;
        return made;
    default: return MaterialOf(kind);
    }
    made.weathering = 0.99f;
    return made;
}

const char* NameOf(Kind kind)
{
    switch (kind)
    {
    case Kind::Floor:
        return "facility_floor";
    case Kind::Ceiling:
        return "facility_ceiling";
    case Kind::Wall:
        return "facility_wall";
    case Kind::Cladding:
        return "facility_cladding";
    case Kind::Duct:
        return "facility_duct";
    case Kind::Pillar:
        return "facility_pillar";
    case Kind::Fill:
        return "facility_stair_fill";
    case Kind::Sill:
        return "facility_sill";
    case Kind::Glazing:
        return "facility_glazing";
    case Kind::Trim:
        return "facility_trim";
    case Kind::Accent:
        return "facility_accent";
    case Kind::Kit:
        return "facility_kit";
    case Kind::Roofing:
        return "facility_roofing";
    case Kind::Foundation:
        return "facility_foundation";
    case Kind::RockFloor:
        return "facility_rock_floor";
    case Kind::Earth:
        return "facility_earth";
    case Kind::Carpet:
    case Kind::Tile:
        return "facility_floor";
    }
    return "facility";
}

// A lift's shaft (FacilityLayout::Stairwell::Way::Lift), all that stands still of it
void LiftShaft(const FacilityLayout& layout, const FacilityLayout::Stairwell& well, Blueprint& out)
{
    using Form = FacilityMap::Dressing::Form;
    // Its own frame
    const glm::vec2 middle = InWell(well, kCell * 0.5f, kCell * 0.5f);
    const glm::quat turn = glm::angleAxis(ClimbYaw(well), glm::vec3(0.0f, 1.0f, 0.0f));
    const auto at = [&](float base, const glm::vec3& local) { return glm::vec3(middle.x, base, middle.y) + turn * local; };
    const auto solid = [&](Kind kind, float base, const glm::vec3& lo, const glm::vec3& hi)
    {
        const glm::vec3 a = at(base, lo);
        const glm::vec3 b = at(base, hi);
        Box(out, kind, glm::min(a, b), glm::max(a, b));
    };
    const float edge = kCell * 0.5f;
    const float inner = edge - kHalfWall;
    const float bottom = Base(well.floor);

    // The pit's sides, in the shaft's halves of its walls
    solid(Kind::Wall, bottom, {-edge, -kLiftPit, -edge}, {edge, -kSink, -inner});
    solid(Kind::Wall, bottom, {-edge, -kLiftPit, inner}, {edge, -kSink, edge});
    solid(Kind::Wall, bottom, {-edge, -kLiftPit, -inner}, {-inner, -kSink, inner});
    solid(Kind::Wall, bottom, {inner, -kLiftPit, -inner}, {edge, -kSink, inner});

    FacilityMap::Lift lift;
    lift.centre = at(bottom, glm::vec3(0.0f));
    lift.out = turn * glm::vec3(0.0f, 0.0f, -1.0f);
    lift.lowest = well.floor;
    lift.ground = layout.ground;
    const float halfDoor = FacilitySpec::kLiftDoorWidth * 0.5f;
    for (int f = well.floor; f <= well.Top(); ++f)
    {
        const float base = Base(f);
        lift.stops.push_back(base);
        // A sill over the shaft's half of the wall under the doorway
        solid(Kind::Sill, base, {-halfDoor, -kSink, -edge}, {halfDoor, kSill * 0.5f, -inner});
        // The frame round it, its indicator and its call button's plate (structures.py)
        FacilityMap::Dressing landing;
        landing.form = Form::Model;
        landing.kind = Kind::Furniture;
        landing.centre = at(base, glm::vec3(0.0f));
        landing.size = glm::vec3(1.0f);
        landing.rotation = turn;
        landing.text = "lift_landing";
        out.furnishing.push_back(landing);
    }
    out.lifts.push_back(lift);
}

std::string Upper(std::string text)
{
    for (char& c : text)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

// Words on a face, `facing` out of it (flat), their middle at `at`
void Words(Blueprint& out, Kind kind, const std::string& text, float height, const glm::vec3& at, const glm::vec3& facing)
{
    FacilityMap::Dressing words;
    words.form = FacilityMap::Dressing::Form::Text;
    words.kind = kind;
    words.text = text;
    words.centre = at;
    words.size = {Lettering::Width(text, height), height, 0.0f};
    words.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
    out.furnishing.push_back(words);
}

// A flat plate on a face, its back on it
void Plate(Blueprint& out, Kind kind, const glm::vec3& at, const glm::vec3& facing, const glm::vec3& size)
{
    FacilityMap::Dressing plate;
    plate.kind = kind;
    plate.centre = at + facing * (size.z * 0.5f);
    plate.size = size;
    plate.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
    out.furnishing.push_back(plate);
}

// By each door, what is behind it
void DoorSigns(const FacilityLayout& layout, const Openings& openings, Blueprint& out)
{
    for (const FacilityLayout::Door& door : layout.doors)
    {
        if (door.room < 0 || door.room >= static_cast<int>(layout.rooms.size()))
        {
            continue;
        }
        const glm::ivec2 a = door.cell;
        const glm::ivec2 b = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
        // On the side that is not the room's
        const bool fromA = layout.RoomAt(door.floor, b.x, b.y) == door.room;
        const glm::ivec2 near = fromA ? a : b;
        if (!layout.Open(door.floor, near.x, near.y))
        {
            continue;
        }
        const glm::vec3 along = door.side == 0 ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
        const glm::vec3 facing = (door.side == 0 ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f)) * (fromA ? -1.0f : 1.0f);
        const glm::vec3 middle = door.side == 0 ? glm::vec3(WorldX(a.x + 1), Base(door.floor), WorldZ(static_cast<float>(a.y) + 0.5f))
                                                : glm::vec3(WorldX(static_cast<float>(a.x) + 0.5f), Base(door.floor), WorldZ(a.y + 1));
        const auto found = openings.find({door.floor, a.x, a.y, door.side});
        const float hole = found != openings.end() ? found->second.width * 0.5f : kDoorWidth * 0.5f;

        const FacilityLayout::Room& room = layout.rooms[static_cast<size_t>(door.room)];
        const std::string number = FacilityMap::RoomNumber(layout, door.room);
        const std::string what = FacilityMap::RoomName(room);
        constexpr float kNumber = 0.05f;
        constexpr float kName = 0.028f;
        constexpr float kNote = 0.022f;
        // In a hull the posts either side of it stand out from the wall, and it goes on the middle of one
        const glm::vec3 wall = middle + facing * (kHalfWall + 0.001f);
        const bool posts = layout.outside.hull && std::any_of(out.furnishing.begin(), out.furnishing.end(), [&](const FacilityMap::Dressing& thing)
                                                              { return thing.text == "sh_frame" && glm::distance(thing.centre, wall) < 0.4f; });
        constexpr float kPost = 0.8f;
        constexpr float kPostWide = 0.32f;
        const float said = std::max({Lettering::Width(number, kNumber), Lettering::Width(what, kName),
                                     door.locked ? Lettering::Width("KEYCARD ONLY", kNote) : 0.0f});
        const float fit = posts ? std::min((kPostWide - 0.05f) / said, 1.0f) : 1.0f;
        const float wide = posts ? kPostWide : said + 0.06f;
        const float high = door.locked ? 0.2f : 0.15f;
        const glm::vec3 at = wall + facing * (posts ? StationHalls::kSurround : 0.0f) + along * (posts ? kPost : hole + 0.12f + wide * 0.5f) + glm::vec3(0.0f, 1.55f, 0.0f);
        Plate(out, Kind::DarkPlastic, at, facing, {wide, high, 0.012f});
        const glm::vec3 front = at + facing * 0.0135f;
        const float top = high * 0.5f;
        Words(out, Kind::Lettering, number, kNumber * fit, front + glm::vec3(0.0f, top - 0.025f - kNumber * 0.5f, 0.0f), facing);
        Words(out, Kind::Lettering, what, kName * fit, front + glm::vec3(0.0f, top - 0.025f - kNumber - 0.02f - kName * 0.5f, 0.0f), facing);
        if (door.locked)
        {
            Words(out, Kind::Paint, "KEYCARD ONLY", kNote * fit, front + glm::vec3(0.0f, -top + 0.02f + kNote * 0.5f, 0.0f), facing);
        }
    }

}

void Signage(const FacilityLayout& layout, Blueprint& out)
{
    for (const FacilityLayout::Stairwell& well : layout.stairwells)
    {
        if (well.way == FacilityLayout::Stairwell::Way::Lift)
        {
            continue;
        }
        const bool ladder = well.way == FacilityLayout::Stairwell::Way::Ladder;
        // The side wall at across nought, facing across the well
        const glm::vec2 a0 = InWell(well, 0.0f, 0.0f);
        const glm::vec2 a1 = InWell(well, 0.0f, 1.0f);
        const glm::vec3 facing = glm::normalize(glm::vec3(a1.x - a0.x, 0.0f, a1.y - a0.y));
        for (int f = well.floor; f <= well.Top(); ++f)
        {
            // Along the well
            const float along = ladder || f == well.floor ? 0.55f : kFoot + kFlight + 1.4f;
            const glm::vec2 spot = InWell(well, along, kHalfWall + 0.002f);
            const glm::vec3 at{spot.x, Base(f) + 1.75f, spot.y};
            Words(out, Kind::Accent, FacilityMap::FloorLabel(layout, f), 0.34f, at, facing);
            Words(out, Kind::Accent, ladder ? "LADDER" : "STAIRS", 0.06f, at - glm::vec3(0.0f, 0.3f, 0.0f), facing);
        }
    }

    // Over every way out, inside, a lit green EXIT
    const auto exitSign = [&](const FacilityLayout::Exit& exit, int floor)
    {
        const glm::vec2 outward = exit.side == 0 ? glm::vec2(-1.0f, 0.0f) : exit.side == 1 ? glm::vec2(1.0f, 0.0f)
                                : exit.side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
        const glm::vec2 edge = glm::vec2(exit.cell) + glm::vec2(0.5f) + outward * 0.5f;
        const glm::vec3 facing{-outward.x, 0.0f, -outward.y};
        const glm::vec3 at = glm::vec3(WorldX(edge.x), Base(floor) + kDoorHeight + 0.24f, WorldZ(edge.y)) + facing * (kHalfWall + 0.001f);
        Plate(out, Kind::ExitSign, at, facing, {0.42f, 0.16f, 0.03f});
        Words(out, Kind::Lettering, "EXIT", 0.08f, at + facing * 0.0315f, facing);
    };
    for (const FacilityLayout::Exit& exit : layout.exits)
    {
        if (!exit.bay && !exit.torn) // A vehicle bay is no way out marked as one
        {
            exitSign(exit, layout.ground);
        }
    }
    for (const FacilityLayout::Exit& tunnel : layout.tunnels)
    {
        exitSign(tunnel, layout.ground - 1);
    }
}

// A ladder's cell (FacilityLayout::Stairwell::Way::Ladder)
void LadderWell(const FacilityLayout::Stairwell& well, Blueprint& out)
{
    using Form = FacilityMap::Dressing::Form;
    const LadderFrame frame = FrameOf(well);
    const float base = Base(well.floor);
    const float top = base + kStorey;
    const auto add = [&](Form form, Kind kind, float floor, const glm::vec3& centre, const glm::vec3& size,
                         const glm::quat& local = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        FacilityMap::Dressing dressing;
        dressing.form = form;
        dressing.kind = kind;
        dressing.centre = frame.At(floor, centre);
        dressing.size = size;
        dressing.rotation = frame.turn * local;
        out.furnishing.push_back(dressing);
    };
    const auto box = [&](Kind kind, float floor, const glm::vec3& lo, const glm::vec3& hi) { add(Form::Box, kind, floor, (lo + hi) * 0.5f, hi - lo); };
    // Felt: a box in the world, square to it
    const auto felt = [&](float floor, const glm::vec3& lo, const glm::vec3& hi)
    {
        const glm::vec3 a = frame.At(floor, lo);
        const glm::vec3 b = frame.At(floor, hi);
        Box(out, Kind::Furniture, glm::min(a, b), glm::max(a, b));
    };
    const glm::quat across = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::quat along = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));

    // The ladder
    constexpr float kStile = 0.25f;
    constexpr float kRungOut = Ladder::kRungOut;
    const float reach = kStorey + 1.0f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float x = side * kStile;
        box(Kind::Steel, base, {x - 0.03f, 0.012f, -kRungOut - 0.03f}, {x + 0.03f, reach, -kRungOut + 0.03f}); // On its foot plate
        for (const float y : {0.5f, 2.1f, kStorey + 0.75f})
        {
            box(Kind::DarkSteel, base, {x - 0.02f, y - 0.03f, -kRungOut + 0.03f}, {x + 0.02f, y + 0.03f, 0.0f}); // Into its plate
            box(Kind::DarkSteel, base, {x - 0.05f, y - 0.07f, -0.012f}, {x + 0.05f, y + 0.07f, kHalfWall * 0.5f});
        }
        box(Kind::DarkSteel, base, {x - 0.06f, 0.0f, -kRungOut - 0.06f}, {x + 0.06f, 0.012f, -kRungOut + 0.06f});
    }
    add(Form::Cylinder, Kind::Steel, base, {0.0f, reach - 0.03f, -kRungOut}, {0.05f, kStile * 2.0f + 0.06f, 0.05f}, across);
    for (float y = Ladder::kRungSpacing; y < reach - 0.2f; y += Ladder::kRungSpacing)
    {
        add(Form::Cylinder, Kind::Steel, base, {0.0f, y, -kRungOut}, {0.032f, kStile * 2.0f - 0.04f, 0.032f}, across);
    }

    // Up there, the hatch's lip
    box(Kind::Paint, top, {-kHatchHalf, 0.0f, -kHatchOut - 0.1f}, {kHatchHalf, 0.004f, -kHatchOut});
    // A rail either side
    for (const float side : {-1.0f, 1.0f})
    {
        const float rail = side * (kHatchHalf + 0.06f);
        for (const float z : {-0.08f, -kHatchOut + 0.04f})
        {
            add(Form::Cylinder, Kind::Paint, top, {rail, 0.53f, z}, {0.045f, 1.06f, 0.045f});
        }
        for (const float y : {1.06f, 0.55f})
        {
            add(Form::Cylinder, Kind::Paint, top, {rail, y, (-0.08f - kHatchOut + 0.04f) * 0.5f}, {0.042f, kHatchOut - 0.12f, 0.042f}, along);
            for (const float z : {-0.08f, -kHatchOut + 0.04f})
            {
                add(Form::Ball, Kind::Paint, top, {rail, y, z}, glm::vec3(0.062f));
            }
        }
        box(Kind::Paint, top, {rail - 0.012f, 0.0f, -kHatchOut + 0.02f}, {rail + 0.012f, 0.1f, -0.03f});
        felt(top, {rail - 0.05f, 0.0f, -kHatchOut}, {rail + 0.05f, 1.1f, 0.0f});
    }

    Ladder ladder;
    ladder.foot = frame.At(base, glm::vec3(0.0f));
    ladder.out = frame.turn * glm::vec3(0.0f, 0.0f, -1.0f);
    ladder.height = kStorey;
    ladder.width = kStile * 2.0f + 0.05f;
    ladder.topInFront = true;
    ladder.topOut = kLadderTopOut;
    out.ladders.push_back(ladder);
}

// A hall two storeys high (FacilityLayout::Room::tall)
void Catwalk(const FacilityLayout& layout, size_t index, Blueprint& out)
{
    using Form = FacilityMap::Dressing::Form;
    const std::optional<CatwalkRun> chosen = FindCatwalk(layout, index);
    if (!chosen)
    {
        return;
    }
    using namespace CatwalkSize;
    const float base = Base(layout.rooms[index].floor);
    const auto at = [](const CatwalkRun& from, float a, float d) { return from.start + from.along * a + from.into * d; };
    const CatwalkRun& run = *chosen;

    // In its own terms
    const auto point = [&](float a, float y, float d)
    {
        const glm::vec2 p = at(run, a, d);
        return glm::vec3(p.x, base + y, p.y);
    };
    const auto draw = [&](Kind kind, glm::vec3 p, glm::vec3 q)
    {
        FacilityMap::Dressing box;
        box.kind = kind;
        box.centre = (p + q) * 0.5f;
        box.size = glm::abs(q - p);
        out.furnishing.push_back(box);
    };
    // A deck's plate
    const auto plate = [&](float a0, float a1, float d0, float d1)
    {
        draw(Kind::DarkSteel, point(a0, kStorey - kThick, d0), point(a1, kStorey, d1));
        Box(out, Kind::Furniture, point(a0, kStorey - kThick, d0), point(a1, kStorey, d1));
    };
    // A rod from one point to another
    const auto rod = [&](Kind kind, glm::vec3 p, glm::vec3 q, float thick)
    {
        const glm::vec3 length = q - p;
        FacilityMap::Dressing bar;
        bar.form = Form::Cylinder;
        bar.kind = kind;
        bar.centre = (p + q) * 0.5f;
        bar.size = {thick, glm::length(length), thick};
        bar.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(length));
        out.furnishing.push_back(bar);
    };
    // A rail along an edge, square to the wall or along it; `goes` where the next one carries on from its end with a post of its own
    // and `between` where both its ends meet others at a corner
    const auto rail = [&](float a0, float d0, float a1, float d1, bool goes = false, bool between = false)
    {
        const float length = std::abs(a1 - a0) + std::abs(d1 - d0);
        const int posts = std::max(1, static_cast<int>(std::ceil(length / 1.6f)));
        for (int k = 0; k <= posts - (goes ? 1 : 0); ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(posts);
            rod(Kind::Paint, point(glm::mix(a0, a1, t), kStorey, glm::mix(d0, d1, t)), point(glm::mix(a0, a1, t), kStorey + 1.06f, glm::mix(d0, d1, t)), 0.045f);
        }
        for (const float y : {1.06f, 0.55f})
        {
            rod(Kind::Paint, point(a0, kStorey + y, d0), point(a1, kStorey + y, d1), 0.042f);
            for (const glm::vec3& end : {point(a0, kStorey + y, d0), point(a1, kStorey + y, d1)})
            {
                // A joint, round, made once
                if (goes && end == point(a1, kStorey + y, d1))
                {
                    continue;
                }
                FacilityMap::Dressing ball;
                ball.form = FacilityMap::Dressing::Form::Ball;
                ball.kind = Kind::Paint;
                ball.centre = end;
                ball.size = glm::vec3(0.062f);
                out.furnishing.push_back(ball);
            }
        }
        const bool across = std::abs(d1 - d0) > std::abs(a1 - a0); // Running out from the wall
        const float wa = across ? 0.012f : 0.0f;
        const float wd = across ? 0.0f : 0.012f;
        const float toe = between ? 0.012f : 0.0f;
        draw(Kind::Paint, point(std::min(a0, a1) - wa, kStorey, std::min(d0, d1) - wd + toe), point(std::max(a0, a1) + wa, kStorey + 0.1f, std::max(d0, d1) + wd - toe));
        const float fa = across ? 0.05f : 0.0f;
        const float fd = across ? 0.0f : 0.05f;
        const float in = between ? 0.05f : 0.0f;
        Box(out, Kind::Furniture, point(std::min(a0, a1) - fa, kStorey, std::min(d0, d1) - fd + in), point(std::max(a0, a1) + fa, kStorey + 1.1f, std::max(d0, d1) + fd - in));
    };

    plate(0.0f, kHoleFrom, 0.0f, kLanding);
    plate(kHoleTo, kLandingLong, 0.0f, kLanding);
    plate(kHoleFrom, kHoleTo, kHoleOut, kLanding);
    plate(kLandingLong, run.length, 0.0f, kDeck);
    // Through the doorway onto it, from the corridor's floor
    if (run.door > 0.0f)
    {
        constexpr float kWall = 2.0f * kHalfWall + 0.01f;
        const float a0 = run.door - kDoorWidth * 0.5f;
        const float a1 = run.door + kDoorWidth * 0.5f;
        draw(Kind::DarkSteel, point(a0, kStorey - 0.03f, -kWall), point(a1, kStorey + 0.006f, 0.02f));
        for (const float a : {a0, a1})
        {
            const float in = a == a0 ? 0.05f : -0.05f;
            draw(Kind::DarkSteel, point(std::min(a + in, a - in), kStorey + 0.006f, -kWall - 0.02f), point(std::max(a + in, a - in), kStorey + kDoorHeight + 0.05f, 0.012f));
        }
        draw(Kind::DarkSteel, point(a0 + 0.05f, kStorey + kDoorHeight - 0.05f, -kWall - 0.02f), point(a1 - 0.05f, kStorey + kDoorHeight + 0.05f, 0.012f));
    }
    // Its open edges railed
    rail(0.03f, kLanding - 0.06f, kLandingLong - 0.06f, kLanding - 0.06f, true);
    rail(kLandingLong - 0.06f, kLanding - 0.06f, kLandingLong - 0.06f, kDeck - 0.06f, true, true);
    rail(kLandingLong - 0.06f, kDeck - 0.06f, run.length - 0.03f, kDeck - 0.06f);
    rail(kHoleFrom - 0.06f, 0.08f, kHoleFrom - 0.06f, kHoleOut - 0.04f);
    rail(kHoleTo + 0.06f, 0.08f, kHoleTo + 0.06f, kHoleOut - 0.04f);
    for (float a = kLandingLong + 0.6f; a < run.length - 0.3f; a += 2.0f)
    {
        draw(Kind::DarkSteel, point(a - 0.04f, kStorey - kThick - 0.08f, 0.0f), point(a + 0.04f, kStorey - kThick, kDeck - 0.05f));
        rod(Kind::DarkSteel, point(a, kStorey - 1.0f, 0.02f), point(a, kStorey - kThick - 0.06f, kDeck - 0.1f), 0.05f);
    }
    for (const float a : {0.07f, kLandingLong - 0.07f})
    {
        draw(Kind::DarkSteel, point(a - 0.05f, 0.0f, kLanding - 0.12f), point(a + 0.05f, kStorey - kThick, kLanding - 0.02f));
        Box(out, Kind::Furniture, point(a - 0.05f, 0.0f, kLanding - 0.12f), point(a + 0.05f, kStorey - kThick, kLanding - 0.02f));
    }

    // The ladder up the wall through the hatch
    constexpr float kStile = 0.25f;
    constexpr float kRungOut = Ladder::kRungOut;
    const float middle = (kHoleFrom + kHoleTo) * 0.5f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float a = middle + side * kStile;
        draw(Kind::Steel, point(a - 0.03f, 0.012f, kRungOut - 0.03f), point(a + 0.03f, kStorey + 1.0f, kRungOut + 0.03f));
        draw(Kind::DarkSteel, point(a - 0.06f, 0.0f, kRungOut - 0.06f), point(a + 0.06f, 0.012f, kRungOut + 0.06f));
        for (const float y : {0.5f, 2.1f, kStorey + 0.75f})
        {
            draw(Kind::DarkSteel, point(a - 0.02f, y - 0.03f, 0.012f), point(a + 0.02f, y + 0.03f, kRungOut - 0.03f));
            draw(Kind::DarkSteel, point(a - 0.05f, y - 0.07f, 0.0f), point(a + 0.05f, y + 0.07f, 0.012f));
        }
    }
    for (float y = Ladder::kRungSpacing; y < kStorey + 0.8f; y += Ladder::kRungSpacing)
    {
        rod(Kind::Steel, point(middle - kStile + 0.02f, y, kRungOut), point(middle + kStile - 0.02f, y, kRungOut), 0.032f);
    }
    Ladder ladder;
    ladder.foot = point(middle, 0.0f, 0.0f);
    ladder.out = glm::vec3(run.into.x, 0.0f, run.into.y);
    ladder.height = kStorey;
    ladder.width = kStile * 2.0f + 0.05f;
    ladder.topInFront = true;
    ladder.topOut = kLadderTopOut;
    out.ladders.push_back(ladder);
}

// A moon pool (FacilityLayout::moonPool), the way into a building on the sea's floor
void MoonPool(const FacilityLayout& layout, Blueprint& out)
{
    if (!layout.HasMoonPool())
    {
        return;
    }
    const glm::ivec2 c = layout.moonPool;
    const float top = Base(0);
    const glm::vec2 middle{WorldX(static_cast<float>(c.x) + 0.5f), WorldZ(static_cast<float>(c.y) + 0.5f)};
    const auto draw = [&](Kind kind, glm::vec3 p, glm::vec3 q, bool felt = false)
    {
        FacilityMap::Dressing box;
        box.kind = kind;
        box.centre = (p + q) * 0.5f;
        box.size = glm::abs(q - p);
        out.furnishing.push_back(box);
        if (felt)
        {
            Box(out, Kind::Furniture, p, q);
        }
    };
    const auto rod = [&](Kind kind, glm::vec3 p, glm::vec3 q, float thick)
    {
        const glm::vec3 length = q - p;
        FacilityMap::Dressing bar;
        bar.form = FacilityMap::Dressing::Form::Cylinder;
        bar.kind = kind;
        bar.centre = (p + q) * 0.5f;
        bar.size = {thick, glm::length(length), thick};
        bar.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(length));
        out.furnishing.push_back(bar);
    };
    // The ladder's side
    const FacilityLayout::Room& room = layout.rooms[static_cast<size_t>(layout.roomOf[layout.Index(0, c.x, c.y)])];
    const glm::vec2 roomMiddle = (glm::vec2(room.min + room.max) + glm::vec2(1.0f)) * 0.5f - glm::vec2(c) - glm::vec2(0.5f);
    const glm::vec2 toward = std::abs(roomMiddle.x) >= std::abs(roomMiddle.y) ? glm::vec2(roomMiddle.x >= 0.0f ? 1.0f : -1.0f, 0.0f)
                                                                               : glm::vec2(0.0f, roomMiddle.y >= 0.0f ? 1.0f : -1.0f);
    // Each side by which way it faces out of the hole
    constexpr float kLip = 0.12f;
    constexpr float kLipHigh = 0.06f;
    for (const glm::vec2 way : {glm::vec2(1.0f, 0.0f), glm::vec2(-1.0f, 0.0f), glm::vec2(0.0f, 1.0f), glm::vec2(0.0f, -1.0f)})
    {
        const glm::vec2 along{-way.y, way.x};
        const glm::vec2 edge = middle + way * kPoolHalf;
        const glm::vec2 a = edge - along * (kPoolHalf + kLip);
        const glm::vec2 b = edge + along * (kPoolHalf + kLip) + way * kLip;
        draw(Kind::DarkSteel, {std::min(a.x, b.x), top, std::min(a.y, b.y)}, {std::max(a.x, b.x), top + kLipHigh, std::max(a.y, b.y)});
        if (way == toward)
        {
            continue;
        }
        // Posts at its ends and middle, a top rail and a knee rail
        const glm::vec2 line = edge + way * (kLip * 0.5f);
        for (const float s : {-1.0f, 0.0f, 1.0f})
        {
            const glm::vec2 p = line + along * (s * (kPoolHalf + kLip * 0.5f));
            rod(Kind::Steel, {p.x, top + kLipHigh, p.y}, {p.x, top + 1.05f, p.y}, 0.045f);
        }
        for (const float y : {0.55f, 1.03f})
        {
            const glm::vec2 p = line - along * (kPoolHalf + kLip * 0.5f);
            const glm::vec2 q = line + along * (kPoolHalf + kLip * 0.5f);
            rod(Kind::Steel, {p.x, top + y, p.y}, {q.x, top + y, q.y}, 0.04f);
            for (const glm::vec2& end : {p, q})
            {
                FacilityMap::Dressing ball;
                ball.form = FacilityMap::Dressing::Form::Ball;
                ball.kind = Kind::Steel;
                ball.centre = {end.x, top + y, end.y};
                ball.size = glm::vec3(0.06f);
                out.furnishing.push_back(ball);
            }
        }
        const glm::vec2 lo = line - along * (kPoolHalf + kLip * 0.5f) - way * 0.03f;
        const glm::vec2 hi = line + along * (kPoolHalf + kLip * 0.5f) + way * 0.03f;
        Box(out, Kind::Furniture, {std::min(lo.x, hi.x), top + kLipHigh, std::min(lo.y, hi.y)}, {std::max(lo.x, hi.x), top + 1.05f, std::max(lo.y, hi.y)});
    }
    // The ladder
    constexpr float kDown = 2.7f;
    constexpr float kStile = 0.25f;
    const glm::vec2 face = middle + toward * kPoolHalf;   // the hole's side it hangs on
    const glm::vec2 into = -toward;                        // from it out over the water
    const glm::vec2 across{-toward.y, toward.x};
    const auto at = [&](float s, float y, float d)
    {
        const glm::vec2 p = face + across * s + into * d;
        return glm::vec3(p.x, top + y, p.y);
    };
    for (const float side : {-1.0f, 1.0f})
    {
        rod(Kind::Steel, at(side * kStile, -kDown, Ladder::kRungOut), at(side * kStile, 1.0f, Ladder::kRungOut), 0.06f);
        // Held off the side at the floor and down under it
        for (const float y : {-kSlab - 0.3f, -kDown + 0.4f})
        {
            draw(Kind::DarkSteel, at(side * kStile - 0.02f, y - 0.03f, 0.0f), at(side * kStile + 0.02f, y + 0.03f, Ladder::kRungOut));
        }
        // Bent over the lip at its top, down to the floor
        rod(Kind::Steel, at(side * kStile, 1.0f, Ladder::kRungOut), at(side * kStile, 1.0f, -0.35f), 0.06f);
        rod(Kind::Steel, at(side * kStile, 1.0f, -0.35f), at(side * kStile, kLipHigh, -0.35f), 0.06f);
    }
    for (float y = -kDown + Ladder::kRungSpacing; y < 0.0f; y += Ladder::kRungSpacing)
    {
        rod(Kind::Steel, at(-kStile + 0.02f, y, Ladder::kRungOut), at(kStile - 0.02f, y, Ladder::kRungOut), 0.032f);
    }
    Ladder ladder;
    ladder.foot = at(0.0f, -kDown, 0.0f);
    ladder.out = glm::vec3(into.x, 0.0f, into.y);
    ladder.height = kDown;
    ladder.width = kStile * 2.0f + 0.05f;
    out.ladders.push_back(ladder);
}


// Boxes that go on from one another made one: hides more, and there are fewer of them
void JoinBoxes(std::vector<AABB>& boxes)
{
    constexpr float kSame = 0.002f;
    for (bool joined = true; joined;)
    {
        joined = false;
        for (int axis = 0; axis < 3; ++axis)
        {
            const int a = (axis + 1) % 3;
            const int b = (axis + 2) % 3;
            const auto key = [&](const AABB& box)
            {
                const auto whole = [](float v) { return static_cast<int>(std::lround(v * 200.0f)); };
                return std::array<int, 5>{whole(box.min[a]), whole(box.max[a]), whole(box.min[b]), whole(box.max[b]), whole(box.min[axis])};
            };
            std::sort(boxes.begin(), boxes.end(), [&](const AABB& p, const AABB& q) { return key(p) < key(q); });
            std::vector<AABB> kept;
            for (const AABB& box : boxes)
            {
                AABB* const last = kept.empty() ? nullptr : &kept.back();
                const auto level = [&](int c) { return std::abs(last->min[c] - box.min[c]) < kSame && std::abs(last->max[c] - box.max[c]) < kSame; };
                if (last != nullptr && level(a) && level(b) && box.min[axis] <= last->max[axis] + kSame)
                {
                    last->max[axis] = std::max(last->max[axis], box.max[axis]);
                    joined = true;
                    continue;
                }
                kept.push_back(box);
            }
            boxes = std::move(kept);
        }
    }
}

} // namespace

void FacilityMap::SetClocks(Scene& scene, float hour) const
{
    for (const Clock& clock : m_clocks)
    {
        const std::pair<Entity, float> hands[] = {{clock.hour, hour / 12.0f}, {clock.minute, hour}};
        for (const auto& [hand, turns] : hands)
        {
            if (Transform* at = scene.GetTransform(hand))
            {
                at->rotation = clock.facing * glm::angleAxis(glm::fract(turns) * glm::two_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
            }
        }
    }
}

const Material& FacilityMap::PartMaterial(Piece::Kind kind)
{
    static std::map<Piece::Kind, Material> made;
    const auto found = made.find(kind);
    return found != made.end() ? found->second : made.emplace(kind, OutsideMaterial(kind, FacilityLayout::Outside{})).first->second;
}

glm::vec3 FacilityMap::ToWorld(int floor, glm::vec2 cells)
{
    return {WorldX(cells.x), Base(floor), WorldZ(cells.y)};
}

glm::vec3 FacilityMap::ToWorld(const FacilityLayout& layout, int floor, glm::vec2 cells)
{
    const OriginScope scope(layout.origin);
    return ToWorld(floor, cells);
}

glm::vec3 FacilityMap::PlacedAgainstWall(const FacilityLayout& layout, const FacilityLayout::Placed& thing, float depth)
{
    const OriginScope scope(layout.origin);
    return AgainstWall(layout, thing, depth);
}

std::string FacilityMap::FloorLabel(const FacilityLayout& layout, int floor)
{
    const int over = floor - layout.ground;
    return over < 0 ? "B" + std::to_string(-over) : std::to_string(over + 1);
}

std::string FacilityMap::RoomNumber(const FacilityLayout& layout, int room)
{
    // In the order the plan has them on their floor
    const int floor = layout.rooms[static_cast<size_t>(room)].floor;
    int number = 0;
    for (int r = 0; r <= room; ++r)
    {
        number += layout.rooms[static_cast<size_t>(r)].floor == floor ? 1 : 0;
    }
    return FloorLabel(layout, floor) + (number < 10 ? ".0" : ".") + std::to_string(number);
}

std::string FacilityMap::RoomName(const FacilityLayout::Room& room)
{
    return room.clean ? std::string("CLEAN ROOM") : Upper(FacilityLayout::PurposeName(room.purpose));
}

glm::vec3 FacilityMap::ExitOutside(const FacilityLayout& layout, const FacilityLayout::Exit& exit, float distance)
{
    const glm::vec2 out = exit.side == 0 ? glm::vec2(-1.0f, 0.0f) : exit.side == 1 ? glm::vec2(1.0f, 0.0f)
                        : exit.side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
    // Past an airlock built out from it, where it has one
    const float past = layout.outside.airlocks && !exit.tubed && !(exit.roomy && !exit.bay) && distance > 0.0f ? kAirlockDepth + FacilitySpec::kAirlockWall + 0.3f : 0.0f;
    const glm::vec2 centre = glm::vec2(exit.cell) + glm::vec2(0.5f) + out * (0.5f + (distance + past) / kCell);
    return ToWorld(layout, layout.ground, centre);
}

// The windows inside (FacilityLayout::Window)
void IndoorWindows(const FacilityLayout& layout, Blueprint& out)
{
    using Window = FacilityLayout::Window;
    for (const Window& window : layout.windows)
    {
        const bool alongX = window.side == 1; // which way its wall runs
        const glm::vec3 middle = alongX ? glm::vec3(WorldX(static_cast<float>(window.cell.x) + 0.5f), Base(window.floor), WorldZ(window.cell.y + 1))
                                        : glm::vec3(WorldX(window.cell.x + 1), Base(window.floor), WorldZ(static_cast<float>(window.cell.y) + 0.5f));
        const auto box = [&](Kind kind, float a0, float a1, float y0, float y1, float deep)
        {
            FacilityMap::Dressing bar;
            bar.kind = kind;
            bar.centre = middle + glm::vec3(alongX ? (a0 + a1) * 0.5f : 0.0f, (y0 + y1) * 0.5f, alongX ? 0.0f : (a0 + a1) * 0.5f);
            bar.size = alongX ? glm::vec3(a1 - a0, y1 - y0, deep) : glm::vec3(deep, y1 - y0, a1 - a0);
            out.furnishing.push_back(bar);
        };
        const float kHalf = window.Wide() * 0.5f;
        constexpr float kLap = 0.025f;
        constexpr float kBar = 0.05f;
        constexpr float kDeep = 2.0f * kHalfWall + 0.03f;
        box(Kind::DarkSteel, -kHalf - kLap, -kHalf + kBar, window.Low() + kBar, window.High() - kBar, kDeep);
        box(Kind::DarkSteel, kHalf - kBar, kHalf + kLap, window.Low() + kBar, window.High() - kBar, kDeep);
        box(Kind::DarkSteel, -kHalf - kLap, kHalf + kLap, window.High() - kBar, window.High() + kLap, kDeep);
        box(Kind::DarkSteel, -kHalf - kLap - 0.02f, kHalf + kLap + 0.02f, window.Low() - kLap, window.Low() + kBar, kDeep + 0.06f);
        box(Kind::DarkSteel, -0.025f, 0.025f, window.Low() + kBar, window.High() - kBar, 0.06f);
        FacilityMap::Piece pane;
        pane.kind = Kind::Glazing;
        pane.centre = middle + glm::vec3(0.0f, (window.Low() + window.High()) * 0.5f, 0.0f);
        const float high = window.High() - window.Low() - 2.0f * kBar;
        const float wide = window.Wide() - 2.0f * kBar;
        pane.size = alongX ? glm::vec3(wide, high, 0.012f) : glm::vec3(0.012f, high, wide);
        out.indoorPanes.push_back(pane);
        if (window.blind > 0)
        {
            // Out of the wall into the room
            const float into = layout.RoomAt(window.floor, window.cell.x, window.cell.y) == window.room ? -1.0f : 1.0f;
            const glm::vec3 facing = alongX ? glm::vec3(0.0f, 0.0f, into) : glm::vec3(into, 0.0f, 0.0f);
            FacilityMap::Dressing blind;
            blind.form = FacilityMap::Dressing::Form::Model;
            blind.kind = Kind::Furniture;
            blind.text = window.blind == 1 ? "blind_a" : "blind_b";
            blind.centre = middle + glm::vec3(0.0f, window.High() + 0.06f, 0.0f) + facing * (kHalfWall + 0.015f);
            blind.rotation = glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
            out.furnishing.push_back(blind);
        }
    }
}

std::vector<FacilityMap::WindowSpan> FacilityMap::WindowSpans(const FacilityLayout& layout)
{
    std::vector<WindowSpan> spans;
    for (const FacilityOutside::Window& window : FacilityOutside::Windows(layout))
    {
        if (!window.open)
        {
            continue;
        }
        const bool alongX = window.side >= 2;
        spans.push_back({alongX, alongX ? WorldZ(window.line) : WorldX(window.line), window.a, window.b, window.low, window.high});
    }
    using Window = FacilityLayout::Window;
    for (const Window& window : layout.windows)
    {
        const bool alongX = window.side == 1;
        const float middle = alongX ? WorldX(static_cast<float>(window.cell.x) + 0.5f) : WorldZ(static_cast<float>(window.cell.y) + 0.5f);
        spans.push_back({alongX, alongX ? WorldZ(window.cell.y + 1) : WorldX(window.cell.x + 1), middle - window.Wide() * 0.5f, middle + window.Wide() * 0.5f,
                         Base(window.floor) + window.Low(), Base(window.floor) + window.High()});
    }
    return spans;
}

bool FacilityMap::OverWindow(const std::vector<WindowSpan>& spans, const glm::vec3& lo, const glm::vec3& hi)
{
    constexpr float kNear = 0.35f;
    return std::any_of(spans.begin(), spans.end(),
                       [&](const WindowSpan& span)
                       {
                           const float alongLo = span.alongX ? lo.x : lo.z;
                           const float alongHi = span.alongX ? hi.x : hi.z;
                           const float acrossLo = span.alongX ? lo.z : lo.x;
                           const float acrossHi = span.alongX ? hi.z : hi.x;
                           return alongHi > span.a + 0.03f && alongLo < span.b - 0.03f && hi.y > span.low + 0.03f && lo.y < span.high - 0.03f &&
                                  acrossHi > span.plane - kNear && acrossLo < span.plane + kNear;
                       });
}

// What an outpost's rooms are finished with: carpet or tiles, and a skirting along their walls
void Finishes(const FacilityLayout& layout, Blueprint& out)
{
    using P = FacilityLayout::Purpose;
    if (!layout.outside.outpost || layout.condition != FacilityLayout::Condition::Kept)
    {
        return;
    }
    const auto lay = [&](Kind kind, const glm::vec3& lo, const glm::vec3& hi)
    {
        FacilityMap::Dressing sheet;
        sheet.kind = kind;
        sheet.centre = (lo + hi) * 0.5f;
        sheet.size = hi - lo;
        out.furnishing.push_back(sheet);
    };
    for (const FacilityLayout::Room& room : layout.rooms)
    {
        Kind finish = Kind::Floor;
        switch (room.purpose)
        {
        case P::Lobby:
        case P::Office:
        case P::Control:
        case P::Quarters: finish = Kind::Carpet; break;
        case P::Washroom:
        case P::Kitchen:
        case P::Medbay:
        case P::Lab:
        case P::Mess: finish = Kind::Tile; break;
        default: continue;
        }
        const int f = room.floor;
        const auto bare = [&](int x, int z)
        {
            return x > room.max.x || layout.At(f, x, z) != Cell::Room ||
                   std::any_of(layout.drops.begin(), layout.drops.end(), [&](const FacilityLayout::Drop& drop) { return drop.floor == f && drop.cell == glm::ivec2(x, z); });
        };
        for (int z = room.min.y; z <= room.max.y; ++z)
        {
            for (int x = room.min.x; x <= room.max.x; ++x)
            {
                if (bare(x, z))
                {
                    continue;
                }
                const int from = x;
                while (!bare(x + 1, z))
                {
                    ++x;
                }
                // To the middle of the walls round it
                lay(finish, {WorldX(from), Base(f), WorldZ(z)}, {WorldX(x + 1), Base(f) + 0.006f, WorldZ(z + 1)});
            }
        }
    }
    const size_t walls = out.pieces.size();
    for (size_t i = 0; i < walls; ++i)
    {
        const FacilityMap::Piece piece = out.pieces[i];
        const float foot = piece.centre.y - piece.size.y * 0.5f;
        bool stands = false;
        for (int f = 0; f < layout.floors; ++f)
        {
            stands = stands || std::abs(foot - Base(f)) < 0.02f;
        }
        const bool alongX = piece.size.x > piece.size.z;
        if (piece.kind != Kind::Wall || piece.yaw != 0.0f || !stands || piece.size.y < 0.5f || std::max(piece.size.x, piece.size.z) < 0.06f)
        {
            continue;
        }
        const glm::vec3 lo = piece.centre - piece.size * 0.5f;
        const glm::vec3 hi = piece.centre + piece.size * 0.5f;
        const float top = foot + (alongX ? 0.13f : 0.122f);
        constexpr float kProud = 0.016f;
        alongX ? lay(Kind::Trim, {lo.x, foot, lo.z - kProud}, {hi.x, top, hi.z + kProud}) : lay(Kind::Trim, {lo.x - kProud, foot, lo.z}, {hi.x + kProud, top, hi.z});
    }
}

FacilityMap::Blueprint FacilityMap::Draw(const FacilityLayout& layout)
{
    const OriginScope scope(layout.origin);
    Blueprint out;
    const Openings openings = FindOpenings(layout);
    Slabs(layout, out);
    MoonPool(layout, out);
    for (int f = 0; f < layout.floors; ++f)
    {
        Walls(layout, f, openings, out);
        DuctRoofs(layout, f, openings, out);
    }
    Shell(layout, out);
    const size_t ruinFrom = out.dressing.size();
    FacilityRuin::Draw(layout, out);
    const size_t ruinTo = out.dressing.size();
    if (!layout.outside.hull)
    {
        FacilityOutside::Dress(layout, out);
    }
    else
    {
        FacilityOutside::Glaze(layout, out);
    }
    FacilityMall::Draw(layout, out);
    for (const FacilityLayout::Stairwell& well : layout.stairwells)
    {
        if (well.way == FacilityLayout::Stairwell::Way::Ladder)
        {
            LadderWell(well, out);
            continue;
        }
        if (well.way == FacilityLayout::Stairwell::Way::Lift)
        {
            LiftShaft(layout, well, out);
            continue;
        }
        const float base = Base(well.floor);
        const glm::vec2 foot = InWell(well, kFoot, kCell * 0.5f);
        out.flights.push_back({{foot.x, base, foot.y}, ClimbYaw(well)});
        const glm::vec2 a = InWell(well, kFoot + kFlight, kHalfWall);
        const glm::vec2 b = InWell(well, 3.0f * kCell - kHalfWall, kCell - kHalfWall);
        Box(out, Kind::Fill, {a.x, base, a.y}, {b.x, base + kClear, b.y});
    }
    // A part of a lower wing with nothing in it over the ground on any storey
    for (int z = 0; z < layout.depth; ++z)
    {
        for (int x = 0; x < layout.width; ++x)
        {
            const int h = layout.Height(x, z);
            if (h <= layout.ground || h >= layout.floors)
            {
                continue;
            }
            bool closed = true;
            for (int f = layout.ground; f < h; ++f)
            {
                closed = closed && layout.At(f, x, z) == Cell::Solid;
            }
            if (!closed)
            {
                continue;
            }
            constexpr float kIn = 0.32f;
            for (int f = layout.ground; f < h; ++f)
            {
                const float base = Base(f);
                Box(out, Kind::Fill, {WorldX(x) + kIn, base, WorldZ(z) + kIn}, {WorldX(x + 1) - kIn, base + kClear, WorldZ(z + 1) - kIn});
            }
        }
    }
    Finishes(layout, out);
    Things(layout, out);
    std::vector<WorldObjects::PlacedDoor> fittedDoors;
    FacilityFurniture::Furnish(layout, out, fittedDoors);
    for (size_t r = 0; r < layout.rooms.size(); ++r)
    {
        Catwalk(layout, r, out);
    }
    IndoorWindows(layout, out);
    Doors(layout, out);
    if (!layout.outside.hull)
    {
        DoorSigns(layout, openings, out);
    }
    Signage(layout, out);
    FacilityServices::Fit(layout, out);
    if (layout.outside.hull)
    {
        StationHalls::Draw(layout, out);
        DoorSigns(layout, openings, out);
    }
    out.placements.doors.insert(out.placements.doors.end(), fittedDoors.begin(), fittedDoors.end());
    const size_t conditionFrom = out.dressing.size();
    const size_t leftFrom = out.furnishing.size();
    const size_t solidFrom = out.pieces.size();
    FacilityCondition::Dress(layout, out);
    // Nothing of the litter and the wear over a moon pool's opening
    if (layout.HasMoonPool())
    {
        const glm::vec2 pool{WorldX(static_cast<float>(layout.moonPool.x) + 0.5f), WorldZ(static_cast<float>(layout.moonPool.y) + 0.5f)};
        const auto over = [&](const Dressing& d)
        {
            return std::abs(d.centre.x - pool.x) < kPoolHalf + 0.25f && std::abs(d.centre.z - pool.y) < kPoolHalf + 0.25f && d.centre.y < Base(0) + 1.0f;
        };
        out.dressing.erase(std::remove_if(out.dressing.begin() + static_cast<std::ptrdiff_t>(conditionFrom), out.dressing.end(), over), out.dressing.end());
    }
    {
        // Within this far of the inside of one
        const auto inLock = [&](const glm::vec3& at, float near_)
        {
            const glm::vec3 round{near_, 0.1f, near_};
            return std::any_of(out.locks.begin(), out.locks.end(),
                               [&](const auto& lock) { return glm::all(glm::greaterThan(at, lock.first - round)) && glm::all(glm::lessThan(at, lock.second + round)); });
        };
        out.dressing.erase(std::remove_if(out.dressing.begin() + static_cast<std::ptrdiff_t>(conditionFrom), out.dressing.end(), [&](const Dressing& d) { return inLock(d.centre, 0.45f); }),
                           out.dressing.end());
        // What was dropped and knocked over, and what of it is solid
        out.furnishing.erase(std::remove_if(out.furnishing.begin() + static_cast<std::ptrdiff_t>(leftFrom), out.furnishing.end(), [&](const Dressing& d) { return inLock(d.centre, 0.8f); }),
                             out.furnishing.end());
        out.pieces.erase(std::remove_if(out.pieces.begin() + static_cast<std::ptrdiff_t>(solidFrom), out.pieces.end(), [&](const Piece& p) { return inLock(p.centre, 0.8f); }), out.pieces.end());
    }
    Lamps(layout, out);
    if (layout.ruin.Has())
    {
        std::vector<std::pair<glm::vec3, glm::vec3>> gone;
        const auto wall = [&](int f, bool alongX, float line, float a0, float a1, float low, float high)
        {
            const glm::vec3 lo = alongX ? glm::vec3(a0 - 0.1f, Base(f) + low - 0.05f, line - 0.6f) : glm::vec3(line - 0.6f, Base(f) + low - 0.05f, a0 - 0.1f);
            const glm::vec3 hi = alongX ? glm::vec3(a1 + 0.1f, Base(f) + high + 0.3f, line + 0.6f) : glm::vec3(line + 0.6f, Base(f) + high + 0.3f, a1 + 0.1f);
            gone.emplace_back(lo, hi);
        };
        for (const FacilityLayout::Ruin::Breach& breach : layout.ruin.breaches)
        {
            const glm::ivec2 c = breach.cell;
            const bool alongX = breach.side >= 2;
            const float line = alongX ? WorldZ(breach.side == 3 ? c.y + 1 : c.y) : WorldX(breach.side == 1 ? c.x + 1 : c.x);
            const float a0 = alongX ? WorldX(c.x) : WorldZ(c.y);
            wall(breach.floor, alongX, line, a0 + breach.from, a0 + breach.to, breach.low, breach.high);
        }
        for (const FacilityLayout::Ruin::Broken& broken : layout.ruin.broken)
        {
            const glm::ivec2 c = broken.cell;
            const bool alongX = broken.side == 1;
            const float line = alongX ? WorldZ(c.y + 1) : WorldX(c.x + 1);
            const float a0 = alongX ? WorldX(c.x) : WorldZ(c.y);
            wall(broken.floor, alongX, line, a0 + broken.from, a0 + broken.to, 0.0f, broken.high);
        }
        for (const glm::ivec3& hole : layout.ruin.fallen)
        {
            gone.emplace_back(glm::vec3(WorldX(hole.x), Base(hole.y) - kSlab - 0.1f, WorldZ(hole.z)), glm::vec3(WorldX(hole.x + 1), Base(hole.y) + 0.2f, WorldZ(hole.z + 1)));
        }
        const auto in = [&](const glm::vec3& p)
        { return std::any_of(gone.begin(), gone.end(), [&](const auto& box) { return glm::all(glm::greaterThan(p, box.first)) && glm::all(glm::lessThan(p, box.second)); }); };
        std::vector<Dressing> kept;
        for (size_t i = 0; i < out.dressing.size(); ++i)
        {
            if ((i >= ruinFrom && i < ruinTo) || !in(out.dressing[i].centre))
            {
                kept.push_back(out.dressing[i]);
            }
        }
        out.dressing = std::move(kept);
        out.furnishing.erase(std::remove_if(out.furnishing.begin(), out.furnishing.end(), [&](const Dressing& each) { return in(each.centre); }), out.furnishing.end());
        out.pieces.erase(std::remove_if(out.pieces.begin(), out.pieces.end(), [&](const Piece& piece) { return !piece.Structural() && in(piece.centre); }),
                         out.pieces.end());
    }
    // Nothing hung over a window's glass
    {
        const std::vector<WindowSpan> spans = WindowSpans(layout);
        const auto covers = [&](const Dressing& each)
        { return each.form == Dressing::Form::Model && each.text.rfind("blind", 0) != 0 && OverWindow(spans, each.centre - glm::vec3(0.05f), each.centre + glm::vec3(0.05f)); };
        out.dressing.erase(std::remove_if(out.dressing.begin(), out.dressing.end(), covers), out.dressing.end());
        out.furnishing.erase(std::remove_if(out.furnishing.begin(), out.furnishing.end(), covers), out.furnishing.end());
    }
    if (layout.entranceRoom >= 0)
    {
        const FacilityLayout::Room& room = layout.rooms[static_cast<size_t>(layout.entranceRoom)];
        out.spawn = ToWorld(room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f) + glm::vec3(0.0f, 0.5f, 0.0f);
    }
    return out;
}

void FacilityMap::Build(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights)
{
    Build(FacilityLayout::Generate(seed), seed, scene, meshes, physics, lights);
}

namespace
{
// Its own pages, boards and screens, in place of the models'
bool Printed(Kind kind)
{
    return kind == Kind::Print || kind == Kind::Display;
}

} // namespace

struct FacilityMap::Prepared
{
    explicit Prepared(const FacilityLayout& layout) : blueprint(FacilityMap::Draw(layout)), prints(layout)
    {
        for (const std::vector<Dressing>* list : {&blueprint.dressing, &blueprint.furnishing})
        {
            for (const Dressing& each : *list)
            {
                drawn.push_back(&each);
                pages.push_back(each.shape != 0 ? each.shape : Mix(layout.seed, static_cast<uint32_t>(pages.size())));
            }
        }
        for (size_t i = 0; i < drawn.size(); ++i)
        {
            if (drawn[i]->form == Dressing::Form::Model)
            {
                for (const PropKit::Part& part : PropKit::Find(drawn[i]->text))
                {
                    if (Printed(part.kind))
                    {
                        prints.Want(part.mesh, pages[i], drawn[i]->fitting);
                    }
                }
            }
        }
        prints.Settle();
        if (prints.Size().x > 0)
        {
            sheet = prints.Draw();
        }
    }
    Prepared(const Prepared&) = delete;
    Prepared& operator=(const Prepared&) = delete;

    const Blueprint blueprint;
    std::vector<const Dressing*> drawn;
    std::vector<uint32_t> pages; // which page each of them gets
    SitePrints prints;
    ImageData sheet;
};

std::shared_ptr<FacilityMap::Prepared> FacilityMap::Prepare(const FacilityLayout& layout)
{
    return std::make_shared<Prepared>(layout);
}

HullTear FacilityMap::TornWay(const FacilityLayout& layout, const FacilityLayout::Exit& exit)
{
    constexpr float kMiddle = 1.4f;
    HullTear tear;
    tear.out = exit.side < 2 ? glm::vec3(exit.side == 0 ? -1.0f : 1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, exit.side == 2 ? -1.0f : 1.0f);
    tear.along = glm::cross(tear.up, tear.out);
    const glm::vec3 cell = layout.origin + glm::vec3((static_cast<float>(exit.cell.x) + 0.5f) * kCell, layout.GroundLevel() - layout.origin.y + kMiddle, (static_cast<float>(exit.cell.y) + 0.5f) * kCell);
    // Its outer face
    tear.at = cell + tear.out * (kCell * 0.5f + kShellThickness + kCladding - kHalfWall + 0.004f);
    tear.edge = HullTear::Ragged({1.36f, 1.46f}, kMiddle - 0.012f, 34, 0.24f, layout.seed);
    tear.from = -(kShellThickness + kCladding + 0.05f);
    tear.to = 0.03f;
    return tear;
}

void FacilityMap::Build(FacilityLayout layout, uint32_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                        LevelLights* lights, const std::string& prefix, uint32_t structure)
{
    const std::shared_ptr<Prepared> prepared = Prepare(layout);
    Build(std::move(layout), seed, scene, meshes, physics, lights, prefix, structure, prepared);
}

void FacilityMap::Build(FacilityLayout layout, uint32_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                        LevelLights* lights, const std::string& prefix, uint32_t structure, std::shared_ptr<Prepared> prepared)
{
    Clear(scene, physics, lights);
    m_seed = static_cast<uint16_t>(seed);
    m_layout = std::move(layout);
    const Blueprint& blueprint = prepared->blueprint;

    MapBuilder builder(scene, meshes, &physics, prefix);
    m_meshLibrary = &meshes;
    builder.Track(&m_entities, &m_bodies, &m_meshHandles);
    builder.BeginBatching();
    if (structure == 0)
    {
        structure = physics.NewOverlapGroup();
    }
    for (const FacilityLayout::Exit& exit : m_layout.exits)
    {
        if (exit.torn)
        {
            const HullTear tear = TornWay(m_layout, exit);
            builder.SetTears({tear});
            builder.SetSoot({{tear.at - tear.out * 0.2f, 3.4f}});
        }
    }
    const Material cladding = OutsideMaterial(Kind::Cladding, m_layout.outside);
    // Its walls dark along the foot, and in most buildings painted to the waist
    static constexpr glm::vec3 kPaints[] = {{0.42f, 0.62f, 0.5f}, {0.38f, 0.5f, 0.68f}, {0.78f, 0.6f, 0.36f}, {0.44f, 0.45f, 0.47f}, {0.62f, 0.42f, 0.34f}, {0.36f, 0.56f, 0.58f}};
    const uint32_t paint = Mix(m_layout.seed, 0x9A17u) % 7u;
    const bool painted = !m_layout.outside.outpost && !m_layout.outside.hull;
    const bool waist = paint < std::size(kPaints);
    for (const Piece& piece : blueprint.pieces)
    {
        if (painted && piece.kind == Kind::Wall && piece.yaw == 0.0f)
        {
            builder.SetPaint(m_layout.origin.y, kStorey, waist ? 1.02f : 0.1f, waist ? kPaints[paint] : glm::vec3(1.0f), waist ? kPaints[paint] * 0.35f : glm::vec3(1.0f));
        }
        else
        {
            builder.SetPaint();
        }
        Transform transform;
        transform.position = piece.centre;
        transform.rotation = glm::angleAxis(piece.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        builder.SetStructure(piece.Structural() ? structure : 0);
        // A room's furnishing is felt as its box, and drawn in its detail
        if (piece.kind == Kind::Furniture)
        {
            const BodyHandle body = physics.CreateBox(piece.size * 0.5f, transform, BodyMotion::Static);
            m_bodies.push_back(body);
            continue;
        }
        builder.AddBox(NameOf(piece.kind), transform, piece.size,
                       piece.kind == Kind::Cladding ? cladding : piece.kind == Kind::Earth && m_hasEarth ? m_earth : OutsideMaterial(piece.kind, m_layout.outside));
    }
    builder.SetPaint();
    // A window's glass
    static const Material kWindowGlass = []
    {
        Material glass = Material::Metal({0.06f, 0.075f, 0.09f}, 0.08f);
        glass.glass = 0.28f;
        glass.weathering = 0.2f;
        return glass;
    }();
    // What is shaped (Blueprint::Shape)
    for (const Blueprint::Shape& shape : blueprint.shapes)
    {
        if (shape.mesh.indices.empty())
        {
            continue;
        }
        const bool glass = shape.kind == Kind::Glass;
        builder.SetStructure(shape.solid ? structure : 0);
        builder.SetShadows(!glass);
        builder.AddMesh(NameOf(shape.kind), Transform{}, shape.mesh,
                        glass ? kWindowGlass : shape.kind == Kind::Cladding ? cladding : OutsideMaterial(shape.kind, m_layout.outside),
                        shape.solid);
        builder.SetShadows(true);
    }
    const bool underSea = m_layout.HasMoonPool();
    for (const bool indoor : {false, true})
    {
        for (const Piece& pane : indoor ? blueprint.indoorPanes : blueprint.panes)
        {
            Glass glass;
            glass.centre = pane.centre;
            glass.size = pane.size;
            glass.sheetAt = pane.centre;
            glass.indoor = indoor;
            glass.tough = (underSea || m_layout.outside.sealed) && !indoor;
            glass.sea = underSea && !indoor;
            Transform transform;
            transform.position = pane.centre;
            glass.body = physics.CreateBox(pane.size * 0.5f, transform, BodyMotion::Static);
            physics.SetOverlapGroup(glass.body, structure);
            m_bodies.push_back(glass.body);
            // Its bar stays when the glass is gone
            if (pane.bar > 0.0f)
            {
                transform.position.y = pane.bar;
                const glm::vec3 half = glass.Through() * 0.05f + (glm::vec3(1.0f, 0.0f, 1.0f) - glass.Through()) * (std::max(pane.size.x, pane.size.z) * 0.5f) + glm::vec3(0.0f, 0.03f, 0.0f);
                const BodyHandle bar = physics.CreateBox(half, transform, BodyMotion::Static);
                physics.SetOverlapGroup(bar, structure);
                m_bodies.push_back(bar);
            }
            m_glass.push_back(std::move(glass));
        }
    }
    // The sheet out on the building's face belongs to the opening behind it
    const auto takeSheet = [this](const Dressing& dressing)
    {
        const glm::vec3 facing = dressing.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
        for (Glass& glass : m_glass)
        {
            const glm::vec3 off = dressing.centre - glass.centre;
            const glm::vec3 through = glass.Through();
            if (glass.indoor || std::abs(glm::dot(facing, through)) < 0.9f || std::abs(glm::dot(off, through)) > 0.6f ||
                glm::length(off - through * glm::dot(off, through)) > 0.2f)
            {
                continue;
            }
            glass.sheetAt = dressing.centre;
            glass.sheet = {dressing.size.x, dressing.size.y};
            glass.turn = dressing.rotation;
            return true;
        }
        return false;
    };
    // Its outside's dressing
    {
        // In big cells
        builder.BeginBatching(64.0f, true);
        std::map<Kind, Material> dressed;
        const auto materialOf = [&](Kind kind) -> const Material&
        {
            const auto found = dressed.find(kind);
            return found != dressed.end() ? found->second : dressed.emplace(kind, OutsideMaterial(kind, m_layout.outside)).first->second;
        };
        for (const Kind kind : {Kind::Cladding, Kind::Glazing, Kind::Trim, Kind::Accent, Kind::Kit, Kind::Roofing})
        {
            dressed[kind] = OutsideMaterial(kind, m_layout.outside);
        }
        const std::vector<const Dressing*>& drawn = prepared->drawn;
        const SitePrints& prints = prepared->prints;
        if (prepared->sheet.IsValid())
        {
            m_prints = Surfaces::OwnPrints(std::move(prepared->sheet));
            LoadingRest();
        }
        // Whether it stands inside, and not on its face or its roof
        const auto within = [this](const glm::vec3& at)
        {
            const glm::ivec2 cell(glm::floor(glm::vec2(at.x - m_layout.origin.x, at.z - m_layout.origin.z) / FacilityLayout::kCell));
            const int floor = static_cast<int>(std::floor((at.y - m_layout.origin.y + 0.3f) / FacilityLayout::kStorey));
            if (floor < 0 || floor >= m_layout.floors)
            {
                return false;
            }
            const FacilityLayout::Cell here = m_layout.At(floor, cell.x, cell.y);
            return here != FacilityLayout::Cell::Solid && here != FacilityLayout::Cell::Outside;
        };
        for (size_t which = 0; which < drawn.size(); ++which)
        {
            const Dressing& dressing = *drawn[which];
            const float fromOutside = within(dressing.centre) && dressing.text.rfind("blind", 0) != 0 ? kSeenIndoors : 0.0f;
            builder.SetOutdoorDistance(fromOutside);
            Transform transform;
            transform.position = dressing.centre;
            transform.rotation = dressing.rotation;
            const glm::vec3& s = dressing.size;
            // A prop (PropKit)
            if (dressing.form == Dressing::Form::Model)
            {
                transform.scale = s;
                builder.BeginBatching(10.0f);
                builder.SetDrawDistance(dressing.seen);
                for (const PropKit::Part& part : PropKit::Find(dressing.text))
                {
                    builder.SetShadows(part.kind != Kind::Glass);
                    if (Printed(part.kind) && m_prints.IsValid())
                    {
                        MeshData kept;
                        MeshData own;
                        prints.Split(part.mesh, prepared->pages[which], dressing.fitting, kept, own);
                        if (!kept.indices.empty())
                        {
                            builder.AddMesh(NameOf(part.kind), transform, kept, materialOf(part.kind), false);
                        }
                        if (!own.indices.empty())
                        {
                            Material sheet = materialOf(part.kind);
                            sheet.baseColorTexture = m_prints;
                            builder.AddMesh(NameOf(part.kind), transform, own, sheet, false);
                        }
                        continue;
                    }
                    // What is painted, moulded or woven, in a colour of its own
                    if (dressing.tint != glm::vec3(1.0f) &&
                        (part.kind == Kind::Plastic || part.kind == Kind::Porcelain || part.kind == Kind::Fabric || part.kind == Kind::Bedding))
                    {
                        MeshData coloured = part.mesh;
                        for (MeshVertex& vertex : coloured.vertices)
                        {
                            uint32_t colour = 0xff000000u;
                            for (int channel = 0; channel < 3; ++channel)
                            {
                                const float was = static_cast<float>((vertex.color >> (channel * 8)) & 0xffu);
                                colour |= static_cast<uint32_t>(std::clamp(was * dressing.tint[channel], 0.0f, 255.0f)) << (channel * 8);
                            }
                            vertex.color = colour;
                        }
                        builder.AddMesh(NameOf(part.kind), transform, coloured, materialOf(part.kind), false);
                        continue;
                    }
                    builder.AddMesh(NameOf(part.kind), transform, part.mesh, materialOf(part.kind), false);
                }
                builder.SetDrawDistance(0.0f);
                builder.BeginBatching(64.0f, true);
                if (dressing.text == "clock")
                {
                    Clock clock;
                    clock.facing = dressing.rotation;
                    for (Entity* hand : {&clock.hour, &clock.minute})
                    {
                        const std::string model = hand == &clock.hour ? "clock_hour" : "clock_minute";
                        Transform at = transform;
                        at.position += dressing.rotation * glm::vec3(0.0f, kClockHigh, 0.0f);
                        for (const PropKit::Part& part : PropKit::Find(model))
                        {
                            *hand = scene.CreateMeshEntity(model, at, meshes.Upload(part.mesh, model), materialOf(part.kind));
                            m_entities.push_back(*hand);
                        }
                    }
                    m_clocks.push_back(clock);
                }
                continue;
            }
            MeshData mesh;
            switch (dressing.form)
            {
            case Dressing::Form::Model: break;
            case Dressing::Form::Box: mesh = Primitives::Box(s); break;
            case Dressing::Form::Cylinder: mesh = Primitives::Cylinder(s.x * 0.5f, s.y, Primitives::Sides(s.x * 0.5f)); break;
            case Dressing::Form::Cone: mesh = Primitives::Frustum(s.x * 0.5f, s.z * 0.5f, s.y, 14); break;
            case Dressing::Form::Ball: mesh = Primitives::Ellipsoid(s * 0.5f, 14, 9); break;
            case Dressing::Form::Text: mesh = Lettering::Mesh(dressing.text, s.y); break;
            case Dressing::Form::Bend: mesh = FacilityOutside::PipeBend(s.x, s.y); break;
            case Dressing::Form::Patch: mesh = dressing.kind == Kind::Frost ? FacilityCondition::DriftMesh(s.x, s.y, dressing.shape)
                                                   : dressing.from == FacilityCondition::kCracked ? FacilityCondition::CrackMesh(s.x, s.y, dressing.shape) : FacilityCondition::StainMesh(s.x, s.y, dressing.tint, s.z, dressing.shape, dressing.from); break;
            case Dressing::Form::Pane: mesh = FacilityOutside::Pane(s.x, s.y); break;
            case Dressing::Form::Shrub:
            case Dressing::Form::Tuft:
            case Dressing::Form::Sprig:
            {
                mesh = dressing.form == Dressing::Form::Sprig ? SiteScatter::Sprig(dressing.shape, dressing.tint)
                                                              : SiteScatter::Leaves(dressing.form == Dressing::Form::Shrub ? SiteScatter::Kind::Shrub
                                                                                                                            : SiteScatter::Kind::Grass,
                                                                                    static_cast<int>(dressing.shape % SiteScatter::kVariants), dressing.shape,
                                                                                    dressing.tint);
                for (MeshVertex& vertex : mesh.vertices)
                {
                    vertex.position *= s;
                }
                break;
            }
            }
            builder.SetShadows((std::min({s.x, s.y, s.z}) > 0.15f || dressing.form != Dressing::Form::Box) && dressing.form != Dressing::Form::Text &&
                               dressing.form != Dressing::Form::Patch && dressing.form != Dressing::Form::Pane && dressing.form != Dressing::Form::Shrub &&
                               dressing.form != Dressing::Form::Tuft && dressing.form != Dressing::Form::Sprig);
            // A stain on a wall, a floor or a ceiling
            const bool mark = dressing.form == Dressing::Form::Patch && dressing.kind != Kind::Frost;
            static const Material kMark = []
            {
                Material decal;
                decal.decal = true;
                return decal;
            }();
            const bool pane = dressing.form == Dressing::Form::Pane && dressing.kind == Kind::Glazing;
            if (pane && takeSheet(dressing))
            {
                continue;
            }
            // Not from so far that none of it shows
            const bool grown = dressing.form == Dressing::Form::Shrub || dressing.form == Dressing::Form::Tuft || dressing.form == Dressing::Form::Sprig;
            if (mark || grown)
            {
                builder.BeginBatching(20.0f);
                builder.SetDrawDistance(grown ? 90.0f : 70.0f);
            }
            else if (fromOutside > 0.0f)
            {
                builder.BeginBatching(16.0f);
                builder.SetDrawDistance(110.0f);
            }
            builder.AddMesh(mark ? "facility_mark" : grown ? "facility_growth" : NameOf(dressing.kind), transform, mesh, mark ? kMark : pane ? kWindowGlass : materialOf(dressing.kind), false);
            builder.SetDrawDistance(0.0f);
            builder.BeginBatching(64.0f, true);
        }
        builder.SetOutdoorDistance(0.0f);
        builder.SetShadows(true);
    }
    // The windows' glass
    static const Material kSeaGlass = []
    {
        Material glass = Material::Diffuse({0.003f, 0.01f, 0.012f}, 0.1f);
        glass.glass = 0.4f;
        glass.weathering = 0.0f;
        return glass;
    }();
    static const Material kIndoorGlass = []
    {
        Material glass = Material::Metal({0.2f, 0.22f, 0.23f}, 0.07f);
        glass.glass = 0.1f;
        glass.weathering = 0.0f;
        return glass;
    }();
    // Reinforced: thick laminate, green at an angle
    static const Material kLaminate = []
    {
        Material glass = Material::Metal({0.05f, 0.105f, 0.085f}, 0.05f);
        glass.glass = 0.36f;
        glass.weathering = 0.1f;
        return glass;
    }();
    // And held in a steel clamp, bolted all round
    {
        MeshData clamps;
        for (const Glass& glass : m_glass)
        {
            if (glass.tough)
            {
                AddClamp(clamps, glass);
            }
        }
        if (!clamps.indices.empty())
        {
            Material steel = Material::Metal({0.23f, 0.24f, 0.25f}, 0.42f);
            Transform at;
            at.position = m_glass.front().centre;
            const MeshHandle made = meshes.Upload(clamps, prefix + "facility_window_clamps");
            m_entities.push_back(scene.CreateMeshEntity("facility_window_clamps", at, made, steel));
            m_meshHandles.push_back(made);
        }
    }
    if (!m_glass.empty())
    {
        m_glassAt = m_glass.front().centre;
        for (const bool indoor : {false, true})
        {
            const MeshData sheets = SheetsMesh(indoor, false);
            if (sheets.indices.empty())
            {
                continue;
            }
            Sheets& made = m_sheets[indoor ? 1 : 0];
            const std::string name = indoor ? "facility_indoor_glass" : underSea ? "facility_sea_glass" : "facility_window_glass";
            Transform at;
            at.position = m_glassAt;
            made.mesh = meshes.Upload(sheets, prefix + name);
            const Material& look = indoor ? kIndoorGlass : underSea ? kSeaGlass : m_layout.outside.sealed ? kLaminate : kWindowGlass;
            made.entity = scene.CreateMeshEntity(name, at, made.mesh, look);
            for (Glass& glass : m_glass)
            {
                glass.made = glass.indoor == indoor ? &look : glass.made;
            }
            if (MeshRenderer* renderer = scene.GetMeshRenderer(made.entity))
            {
                renderer->castsShadow = false;
            }
            m_entities.push_back(made.entity);
            m_meshHandles.push_back(made.mesh);
        }
    }
    builder.SetStructure(structure);
    const MeshData stairs = Primitives::Stairs(kSteps, kStairWidth, kStorey / static_cast<float>(kSteps), kStepRun);
    const MeshData steel = FlightSteel(kStairWidth, kStorey / static_cast<float>(kSteps), kStepRun, kSteps);
    const Material stone = Surfaces::Apply(kStairMaterial, "concrete_pillar", 1.6f, 0.35f);
    const Material metal = Surfaces::Apply(kDarkSteelMaterial, "pipe_steel", 1.0f, 0.1f);
    for (const Flight& flight : blueprint.flights)
    {
        Transform transform;
        transform.position = flight.foot;
        transform.rotation = glm::angleAxis(flight.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        builder.AddMesh("facility_stairs", transform, stairs, stone);
        builder.AddMesh("facility_stair_steel", transform, steel, metal, false);
    }
    physics.OptimizeBroadPhase();

    if (lights != nullptr)
    {
        m_firstLight = lights->Count();
        lights->SetBoundsMargin(0.0f);
        m_hasLights = true;
        const glm::vec3 down{0.0f, -1.0f, 0.0f};
        std::vector<int> made(blueprint.lamps.size(), -1);
        int working = 0;
        for (size_t i = 0; i < blueprint.lamps.size(); ++i)
        {
            const Lamp& lamp = blueprint.lamps[i];
            if (lamp.copyOf >= 0)
            {
                made[i] = lights->AddCopy(made[static_cast<size_t>(lamp.copyOf)], lamp.boundsMin, lamp.boundsMax);
                continue;
            }
            if (lamp.spillOf >= 0)
            {
                made[i] = lights->AddSpill(made[static_cast<size_t>(lamp.spillOf)], lamp.position, lamp.direction, lamp.boundsMin,
                                           lamp.boundsMax);
                continue;
            }
            made[i] = lights->Add(scene, meshes, lamp.kind, lamp.mood, lamp.position, down, lamp.circuit,
                                  Mix(static_cast<uint32_t>(seed), static_cast<uint32_t>(i)) | 1u, lamp.range);
            if (lamp.strength != 1.0f)
            {
                lights->Brighten(made[i], lamp.strength);
            }
            // Every other one of a station's keeps a little light with the power off
            if (m_layout.outside.hull && lamp.mood != LightMood::Dead && working++ % 2 == 0)
            {
                lights->OnBattery(made[i], 0.45f);
            }
            lights->Bound(made[i], lamp.boundsMin, lamp.boundsMax);
        }
        lights->SetBoundsMargin(0.05f);
    }
    m_circuits.clear();
    for (const Lamp& lamp : blueprint.lamps)
    {
        if (lamp.copyOf < 0 && lamp.spillOf < 0 && std::find(m_circuits.begin(), m_circuits.end(), lamp.circuit) == m_circuits.end())
        {
            m_circuits.push_back(lamp.circuit);
        }
    }
    m_glowing.clear();
    m_glowFound = false;
    m_glowLit = true;

    m_placements = blueprint.placements;
    m_spawn = blueprint.spawn;
    m_ladders = blueprint.ladders;
    m_vestibules = blueprint.vestibules;
    m_seats = blueprint.seats;
    m_occluders.clear();
    for (const Piece& piece : blueprint.pieces)
    {
        const bool solid = piece.kind == Piece::Kind::Floor || piece.kind == Piece::Kind::Ceiling || piece.kind == Piece::Kind::Wall ||
                           piece.kind == Piece::Kind::Fill || piece.kind == Piece::Kind::Cladding || piece.kind == Piece::Kind::Roofing;
        const float least = std::min({piece.size.x, piece.size.y, piece.size.z});
        const float most = std::max({piece.size.x, piece.size.y, piece.size.z});
        const float middle = piece.size.x + piece.size.y + piece.size.z - least - most;
        if (solid && piece.yaw == 0.0f && middle > 0.9f && middle * most > 2.0f)
        {
            m_occluders.push_back({piece.centre - piece.size * 0.5f, piece.centre + piece.size * 0.5f});
        }
    }
    JoinBoxes(m_occluders);
    m_mirrors.clear();
    for (const std::vector<Dressing>* list : {&blueprint.dressing, &blueprint.furnishing})
    for (const Dressing& dressing : *list)
    {
        if (dressing.form == Dressing::Form::Model)
        {
            static constexpr std::pair<const char*, const char*> kRuns[] = {{"generator", "World/machine_generator"}, {"pump", "World/machine_pump"}, {"fridge", "World/machine_fridge"},
                                                                            {"rack_a", "World/machine_fan"}, {"rack_b", "World/machine_fan"}};
            for (const auto& [model, sound] : kRuns)
            {
                if (dressing.text == model)
                {
                    m_machines.push_back({dressing.centre + glm::vec3(0.0f, 0.8f, 0.0f), sound});
                }
            }
        }
        if (dressing.kind == Kind::Mirror && dressing.form == Dressing::Form::Box)
        {
            // Thinnest across its face
            const glm::vec3 axis = dressing.size.x < dressing.size.z ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
            m_mirrors.emplace_back(dressing.centre, glm::normalize(dressing.rotation * axis));
        }
    }
    m_lifts = blueprint.lifts;
    m_spawnYaw = blueprint.spawnYaw;
    m_built = true;
    for (const FacilityLayout::Room& room : m_layout.rooms)
    {
        const glm::vec3 middle = ToWorld(m_layout, room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f);
        PRED_LOG_DEBUG(Gameplay, "Room: {}{} on floor {}, its middle at {:.1f} {:.1f} {:.1f}, {} by {} cells", FacilityLayout::PurposeName(room.purpose), room.clean ? " (clean)" : "", room.floor, middle.x, middle.y, middle.z, room.max.x - room.min.x + 1, room.max.y - room.min.y + 1);
    }
    int locked = 0;
    for (const FacilityLayout::Door& door : m_layout.doors)
    {
        locked += door.locked ? 1 : 0;
    }
    PRED_LOG_INFO(Gameplay,
                  "Building {}: {} floors, {} rooms, {} doorways ({} locked), {} stairwells ({} ladders, {} lifts), {} ducts, {} lamps; "
                  "{} solid pieces; {}{}{}{}; its corner at {:.0f} {:.0f}",
                  seed, m_layout.floors, m_layout.rooms.size(), m_layout.doors.size(), locked, m_layout.stairwells.size(), blueprint.ladders.size(), blueprint.lifts.size(),
                  m_layout.ducts.size(), blueprint.lamps.size(), blueprint.pieces.size() + blueprint.flights.size(),
                  m_layout.condition == FacilityLayout::Condition::Kept ? "kept" : m_layout.condition == FacilityLayout::Condition::Abandoned ? "abandoned"
                  : m_layout.condition == FacilityLayout::Condition::Hurried ? "left in a hurry" : "burnt",
                  m_layout.frozen ? ", frozen" : "", m_layout.overgrown ? ", overgrown" : "", m_layout.ruin.Has() ? ", half fallen in" : "",
                  m_layout.origin.x, m_layout.origin.z);
    for (size_t r = 0; r < m_layout.rooms.size(); ++r)
    {
        if (m_layout.rooms[r].tall)
        {
            PRED_LOG_INFO(Gameplay, "Building {}: room {} on floor {} a hall two storeys high", seed, r, m_layout.rooms[r].floor);
        }
    }
}

void FacilityMap::ShowPower(Scene& scene, const LevelLights& lights)
{
    // Found once it is all made, its batches drawn up
    if (!m_glowFound)
    {
        m_glowFound = true;
        for (const Entity entity : m_entities)
        {
            if (const MeshRenderer* renderer = scene.GetMeshRenderer(entity); renderer != nullptr && glm::length(renderer->material.emissive) > 0.001f)
            {
                m_glowing.push_back({entity, renderer->material});
            }
        }
    }
    const bool live = m_circuits.empty() || std::any_of(m_circuits.begin(), m_circuits.end(), [&](int circuit) { return lights.Powered(circuit); });
    if (live == m_glowLit)
    {
        return;
    }
    m_glowLit = live;
    for (const Glowing& each : m_glowing)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(each.entity))
        {
            renderer->material = each.lit;
            if (!live)
            {
                // Dark glass
                renderer->material.emissive = glm::vec3(0.0f);
                renderer->material.baseColor *= 0.06f;
                renderer->material.roughness = std::min(renderer->material.roughness, 0.2f);
            }
        }
    }
}

int FacilityMap::WindowOf(BodyHandle body) const
{
    for (size_t i = 0; i < m_glass.size(); ++i)
    {
        if (!m_glass[i].broken && m_glass[i].body == body)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void FacilityMap::AddClamp(MeshData& mesh, const Glass& glass) const
{
    const glm::vec3 through = glass.Through();
    const glm::vec3 across{through.z, 0.0f, through.x};
    const glm::vec2 full = glass.sheet.x > 0.0f ? glass.sheet : glm::vec2(std::max(glass.size.x, glass.size.z), glass.size.y);
    const glm::vec3 middle = glass.sheetAt - m_glass.front().centre;
    constexpr float kBar = 0.075f;
    constexpr float kDeep = 0.055f;
    const auto bar = [&](float x, float y, float wide, float high)
    {
        const glm::vec3 size = across * wide + glm::vec3(0.0f, high, 0.0f) + through * kDeep;
        mesh.Append(Primitives::Box(glm::abs(size)), glm::translate(glm::mat4(1.0f), middle + across * x + glm::vec3(0.0f, y, 0.0f)));
    };
    const glm::vec2 half = full * 0.5f;
    bar(0.0f, half.y - kBar * 0.5f, full.x, kBar);
    bar(0.0f, -half.y + kBar * 0.5f, full.x, kBar);
    bar(half.x - kBar * 0.5f, 0.0f, kBar, full.y - kBar * 2.0f);
    bar(-half.x + kBar * 0.5f, 0.0f, kBar, full.y - kBar * 2.0f);
    // A wide one in two or three lights
    const int lights = std::clamp(static_cast<int>(std::ceil(full.x / 1.15f)), 1, 4);
    for (int k = 1; k < lights; ++k)
    {
        bar(-half.x + full.x * static_cast<float>(k) / static_cast<float>(lights), 0.0f, 0.06f, full.y - kBar * 2.0f);
    }
    const MeshData bolt = Primitives::Cylinder(0.013f, 0.016f, 6);
    const auto bolts = [&](const glm::vec2& from, const glm::vec2& to)
    {
        const int count = std::max(static_cast<int>(glm::distance(from, to) / 0.2f + 0.5f), 1);
        for (int k = 0; k < count; ++k)
        {
            const glm::vec2 p = glm::mix(from, to, (static_cast<float>(k) + 0.5f) / static_cast<float>(count));
            for (const float side : {-1.0f, 1.0f})
            {
                const glm::vec3 at = middle + across * p.x + glm::vec3(0.0f, p.y, 0.0f) + through * (side * (kDeep * 0.5f + 0.006f));
                mesh.Append(bolt, glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), through * side)));
            }
        }
    };
    const glm::vec2 in = half - glm::vec2(kBar * 0.5f);
    bolts({-in.x, in.y}, {in.x, in.y});
    bolts({-in.x, -in.y}, {in.x, -in.y});
    bolts({in.x, -in.y}, {in.x, in.y});
    bolts({-in.x, -in.y}, {-in.x, in.y});
}

MeshData FacilityMap::SheetsMesh(bool indoor, bool edges) const
{
    MeshData mesh;
    const auto corner = [&](const glm::vec3& at, const glm::vec3& normal)
    {
        MeshVertex vertex;
        vertex.position = at - m_glassAt;
        vertex.normal = normal;
        mesh.vertices.push_back(vertex);
    };
    const auto triangle = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
    {
        const glm::vec3 across = glm::cross(b - a, c - a);
        const glm::vec3 normal = glm::length(across) > 1.0e-8f ? glm::normalize(across) : glm::vec3(0.0f, 1.0f, 0.0f);
        // Seen from both sides
        for (const float side : {1.0f, -1.0f})
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            corner(a, normal * side);
            corner(side > 0.0f ? b : c, normal * side);
            corner(side > 0.0f ? c : b, normal * side);
            mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
        }
    };
    // Where it broke, the cut edge of the sheet, which catches the light
    const auto edge = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& flat, float thick)
    {
        const glm::vec3 way = b - a;
        if (glm::length(way) < 1.0e-4f)
        {
            return;
        }
        const glm::vec3 beside = glm::normalize(glm::cross(way, flat)) * 0.0011f;
        const glm::vec3 deep = flat * (thick * 0.5f);
        const glm::vec3 round[4] = {beside + deep, deep - beside, -beside - deep, beside - deep};
        for (int k = 0; k < 4; ++k)
        {
            const glm::vec3& p = round[k];
            const glm::vec3& q = round[(k + 1) % 4];
            const glm::vec3 normal = glm::normalize(p + q);
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            corner(a + p, normal);
            corner(b + p, normal);
            corner(b + q, normal);
            corner(a + q, normal);
            const bool outward = glm::dot(glm::cross(way, q - p), normal) > 0.0f;
            for (const uint32_t index : outward ? std::array<uint32_t, 6>{0, 1, 2, 0, 2, 3} : std::array<uint32_t, 6>{0, 2, 1, 0, 3, 2})
            {
                mesh.indices.push_back(first + index);
            }
        }
    };
    const auto append = [&](const MeshData& piece, const Transform& at)
    {
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (MeshVertex vertex : piece.vertices)
        {
            vertex.position = at.position + at.rotation * vertex.position - m_glassAt;
            vertex.normal = at.rotation * vertex.normal;
            mesh.vertices.push_back(vertex);
        }
        for (const uint32_t index : piece.indices)
        {
            mesh.indices.push_back(first + index);
        }
    };
    for (size_t i = 0; i < m_glass.size(); ++i)
    {
        const Glass& glass = m_glass[i];
        if (glass.indoor != indoor || (edges && !glass.broken))
        {
            continue;
        }
        const glm::vec3 across = std::abs(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), glass.Through()).x) > 0.5f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        const float wide = glass.size.x < glass.size.z ? glass.size.z : glass.size.x;
        if (!glass.broken)
        {
            Transform at;
            at.position = glass.sheetAt;
            at.rotation = glass.turn;
            append(glass.sheet.x > 0.0f ? FacilityOutside::Pane(glass.sheet.x, glass.sheet.y) : Primitives::Box(glass.size), at);
            continue;
        }
        // Teeth of it left round the frame
        SeededRandom random(m_layout.seed * 131u + static_cast<uint32_t>(i) * 977u + 5u);
        const glm::vec2 half{(glass.sheet.x > 0.0f ? glass.sheet.x : wide) * 0.5f, (glass.sheet.x > 0.0f ? glass.sheet.y : glass.size.y) * 0.5f};
        const auto at = [&](const glm::vec2& p) { return glass.sheetAt + across * p.x + glm::vec3(0.0f, p.y, 0.0f); };
        const glm::vec2 corners[4] = {{-half.x, -half.y}, {half.x, -half.y}, {half.x, half.y}, {-half.x, half.y}};
        for (int k = 0; k < 4; ++k)
        {
            const glm::vec2 from = corners[k];
            const glm::vec2 way = corners[(k + 1) % 4] - from;
            const float length = glm::length(way);
            const glm::vec2 along = way / length;
            const glm::vec2 inward{-along.y, along.x};
            float t = 0.0f;
            while (t < length - 0.02f)
            {
                const float wideTooth = std::min(random.Range(0.06f, 0.26f), length - t);
                // Longest standing in the foot of it, and some knocked clean out
                if (random.Unit() < 0.86f)
                {
                    const float deep = random.Range(0.02f, k == 0 ? 0.24f : 0.15f) * std::min(1.0f, half.y * 2.0f);
                    const float lean = random.Range(0.1f, 0.9f);
                    const glm::vec3 tip = at(from + along * (t + wideTooth * lean) + inward * deep);
                    if (!glass.teeth)
                    {
                        // The sheet itself still stands there
                    }
                    else if (edges)
                    {
                        edge(at(from + along * t), tip, glass.Through(), 0.006f);
                        edge(tip, at(from + along * (t + wideTooth)), glass.Through(), 0.006f);
                    }
                    else
                    {
                        triangle(at(from + along * t), at(from + along * (t + wideTooth)), tip);
                    }
                }
                t += wideTooth;
            }
        }
        // And the rest of it on the ground
        for (size_t down = 0; down < std::min(glass.lying, glass.bits.size()); ++down)
        {
            const glm::vec3& bit = glass.bits[down];
            const float turn = random.Range(0.0f, glm::two_pi<float>());
            const float size = 0.018f + 0.1f * std::pow(random.Unit(), 2.5f);
            glm::vec3 points[3];
            for (int p = 0; p < 3; ++p)
            {
                const float angle = turn + static_cast<float>(p) * 2.1f + random.Range(-0.5f, 0.5f);
                points[p] = bit + glm::vec3(std::cos(angle) * size, 0.004f + 0.004f * random.Unit(), std::sin(angle) * size);
            }
            if (edges)
            {
                for (int p = 0; p < 3; ++p)
                {
                    edge(points[p], points[(p + 1) % 3], {0.0f, 1.0f, 0.0f}, 0.004f);
                }
            }
            else
            {
                triangle(points[0], points[2], points[1]);
            }
        }
    }
    return mesh;
}

bool FacilityMap::BreakWindow(Scene& scene, PhysicsWorld& physics, int window, const glm::vec3& push)
{
    if (window < 0 || window >= static_cast<int>(m_glass.size()) || m_glass[static_cast<size_t>(window)].broken || m_glass[static_cast<size_t>(window)].sea)
    {
        return false;
    }
    Glass& glass = m_glass[static_cast<size_t>(window)];
    glass.broken = true;
    std::erase(m_bodies, glass.body);
    physics.DestroyBody(glass.body);
    glass.body = BodyHandle{};
    const glm::vec3 through = glass.Through() * (glm::dot(push, glass.Through()) < 0.0f ? -1.0f : 1.0f);
    const glm::vec3 across{through.z, 0.0f, through.x};
    const float wide = std::max(glass.size.x, glass.size.z);
    SeededRandom random(m_layout.seed * 71u + static_cast<uint32_t>(window) * 613u + 3u);
    const int count = 20 + static_cast<int>(wide * glass.size.y * 24.0f);
    std::array<std::vector<glm::vec3>, 2> lying;
    for (int i = 0; i < count; ++i)
    {
        // Most of them on the far side of it
        const float out = random.Unit() < 0.75f ? 0.25f + 1.5f * random.Unit() * random.Unit() : -0.25f - 0.6f * random.Unit();
        const glm::vec3 from = glass.centre + through * out + across * (random.Range(-0.6f, 0.6f) * wide);
        const glm::vec3 above{from.x, glass.centre.y - glass.size.y * 0.5f + 0.1f, from.z};
        if (const RayHit floor = physics.RayCastStatic(above, {0.0f, -1.0f, 0.0f}, 4.5f); floor && floor.normal.y > 0.8f)
        {
            lying[out > 0.0f ? 1 : 0].push_back(floor.position);
        }
    }
    // On the floor either side, not on the box round a sofa
    for (const std::vector<glm::vec3>& side : lying)
    {
        float lowest = 1.0e9f;
        for (const glm::vec3& bit : side)
        {
            lowest = std::min(lowest, bit.y);
        }
        std::copy_if(side.begin(), side.end(), std::back_inserter(glass.bits), [&](const glm::vec3& bit) { return bit.y < lowest + 0.35f; });
    }
    glass.lying = glass.bits.size();
    RedrawSheets(scene, glass.indoor);
    return true;
}

void FacilityMap::ShowGlassDown(Scene& scene, int window, float share, bool teeth)
{
    if (window < 0 || window >= static_cast<int>(m_glass.size()) || !m_glass[static_cast<size_t>(window)].broken)
    {
        return;
    }
    Glass& glass = m_glass[static_cast<size_t>(window)];
    const auto lying = static_cast<size_t>(std::clamp(share, 0.0f, 1.0f) * static_cast<float>(glass.bits.size()) + 0.5f);
    if (lying != glass.lying || teeth != glass.teeth)
    {
        glass.lying = lying;
        glass.teeth = teeth;
        RedrawSheets(scene, glass.indoor);
    }
}

void FacilityMap::RedrawSheets(Scene& scene, bool indoor)
{
    Sheets& sheets = m_sheets[indoor ? 1 : 0];
    if (MeshRenderer* renderer = m_meshLibrary != nullptr && sheets.entity.IsValid() ? scene.GetMeshRenderer(sheets.entity) : nullptr)
    {
        const MeshHandle made = m_meshLibrary->Replace(sheets.mesh, SheetsMesh(indoor, false));
        std::replace(m_meshHandles.begin(), m_meshHandles.end(), sheets.mesh, made);
        sheets.mesh = made;
        renderer->mesh = made;
        const MeshData cut = SheetsMesh(indoor, true);
        if (cut.indices.empty())
        {
            return;
        }
        if (MeshRenderer* cutRenderer = sheets.cutEntity.IsValid() ? scene.GetMeshRenderer(sheets.cutEntity) : nullptr)
        {
            const MeshHandle again = m_meshLibrary->Replace(sheets.cutMesh, cut);
            std::replace(m_meshHandles.begin(), m_meshHandles.end(), sheets.cutMesh, again);
            sheets.cutMesh = again;
            cutRenderer->mesh = again;
        }
        else
        {
            Transform at;
            at.position = m_glassAt;
            sheets.cutMesh = m_meshLibrary->Upload(cut, scene.Name(sheets.entity) + "_" + std::to_string(sheets.entity.index) + "_cut");
            sheets.cutEntity = scene.CreateMeshEntity("facility_cut_glass", at, sheets.cutMesh, Material::Diffuse({0.5f, 0.64f, 0.58f}, 0.18f));
            m_entities.push_back(sheets.cutEntity);
            m_meshHandles.push_back(sheets.cutMesh);
        }
    }
}

void FacilityMap::Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights)
{
    for (const Entity entity : m_entities)
    {
        scene.Destroy(entity);
    }
    if (m_meshLibrary != nullptr)
    {
        for (const MeshHandle mesh : m_meshHandles)
        {
            m_meshLibrary->Release(mesh);
        }
    }
    m_meshHandles.clear();
    for (const BodyHandle body : m_bodies)
    {
        physics.DestroyBody(body);
    }
    m_entities.clear();
    m_glowing.clear();
    m_glowFound = false;
    m_circuits.clear();
    m_bodies.clear();
    m_glass.clear();
    m_machines.clear();
    m_sheets[0] = Sheets{};
    m_sheets[1] = Sheets{};
    if (m_prints.IsValid())
    {
        Surfaces::ReleasePrints(m_prints);
        m_prints = TextureHandle{};
    }
    if (lights != nullptr && m_hasLights)
    {
        lights->RemoveFrom(scene, m_firstLight);
    }
    m_hasLights = false;
    m_ladders.clear();
    m_lifts.clear();
    m_clocks.clear();
    m_built = false;
}

Material FacilityMap::OutsideOf(const FacilityLayout::Outside& look, Piece::Kind kind)
{
    return OutsideMaterial(kind, look);
}

} // namespace pred
