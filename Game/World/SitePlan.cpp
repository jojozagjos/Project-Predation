#include "Game/World/SitePlan.h"

#include "Game/World/ShipAdrift.h"

#include "Game/World/SiteRoad.h"
#include "Game/World/OutpostAreas.h"
#include "Game/World/SiteStructures.h"

#include "Game/World/FacilityMap.h"
#include "Game/World/SiteTerrain.h"
#include "Game/World/StationInside.h"

#include "Engine/Render/Sdf.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <queue>

namespace pred
{
namespace
{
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
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    int Int(int low, int high) { return low + static_cast<int>(Next() % static_cast<uint64_t>(high - low + 1)); }
    bool Chance(float p) { return Unit() < p; }

private:
    uint64_t m_state;
};

uint32_t Mix(uint32_t seed, uint32_t salt)
{
    uint32_t h = seed * 0x9E3779B1u ^ (salt + 0x7F4A7C15u);
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    return h;
}

using Kind = SitePlan::BlockKind;
using Mood = FacilityLayout::LampMood;
constexpr float kCell = FacilityLayout::kCell;

// How the outside can be, one picked per site
const SitePlan::Sky kSkies[] = {
    // A low moon through thin cloud
    {{-0.35f, -0.45f, -0.55f}, {0.55f, 0.62f, 0.8f}, 0.16f, {0.025f, 0.03f, 0.042f}, {0.01f, 0.01f, 0.013f},
     {0.025f, 0.03f, 0.038f}, 8.0f, 85.0f},
    // Overcast and moonless
    {{0.2f, -0.8f, 0.3f}, {0.4f, 0.45f, 0.55f}, 0.05f, {0.012f, 0.014f, 0.018f}, {0.006f, 0.006f, 0.007f},
     {0.012f, 0.014f, 0.016f}, 5.0f, 55.0f},
    // Haze, blowing
    {{-0.1f, -0.7f, 0.5f}, {0.5f, 0.55f, 0.6f}, 0.1f, {0.03f, 0.033f, 0.038f}, {0.014f, 0.014f, 0.016f},
     {0.045f, 0.048f, 0.052f}, 3.0f, 38.0f},
};

// How a building of a kind of place looks from outside
FacilityLayout::Outside OutsideOf(SitePlan::FacilityType type, uint32_t seed, int building)
{
    using Type = SitePlan::FacilityType;
    using Windows = FacilityLayout::Outside::Windows;
    Random random(Mix(seed, 0x0D75u + static_cast<uint32_t>(building)));
    const bool main = building == 0;
    FacilityLayout::Outside look;
    const auto colours = [&](glm::vec3 cladding, glm::vec3 trim, glm::vec3 accent, const char* surface)
    {
        look.cladding = cladding * random.Range(0.88f, 1.1f);
        look.trim = trim;
        look.accent = accent;
        look.surface = surface;
    };
    switch (type)
    {
    case Type::None: break;
    case Type::ResearchLab:
        // Clean and pale
        colours({0.62f, 0.64f, 0.66f}, {0.2f, 0.22f, 0.24f}, {0.08f, 0.42f, 0.48f}, "building_cladding");
        look.windows = Windows::Strip;
        look.bands = look.stripe = look.canopies = look.roofing = true;
        look.units = main ? random.Int(2, 4) : random.Int(1, 2);
        look.vents = random.Int(1, 3);
        look.antenna = main && random.Unit() < 0.5f;
        break;
    case Type::Mining:
        // Weathered grey corrugated sheds, ribbed, few windows
        colours({0.46f, 0.44f, 0.4f}, {0.2f, 0.19f, 0.18f}, {0.78f, 0.6f, 0.08f}, "shed_roof");
        look.windows = Windows::Punched;
        look.windowEvery = 2;
        look.ribEvery = 2;
        look.stripe = true;
        look.vents = random.Int(2, 4);
        look.stacks = main ? 1 : 0;
        look.units = 1;
        break;
    case Type::Refinery:
        // Grey-green, ribbed, the main one windowless
        colours({0.32f, 0.36f, 0.33f}, {0.22f, 0.22f, 0.21f}, {0.62f, 0.14f, 0.1f}, "building_cladding");
        look.windows = main ? Windows::None : Windows::Punched;
        look.windowEvery = 2;
        look.ribEvery = 3;
        look.stripe = true;
        look.stacks = main ? random.Int(2, 3) : random.Int(0, 1);
        look.vents = random.Int(3, 5);
        look.units = random.Int(1, 2);
        break;
    case Type::CargoDepot:
        // Blue corrugated sheds, white trim, an orange stripe
        colours({0.17f, 0.28f, 0.44f}, {0.72f, 0.72f, 0.7f}, {0.82f, 0.42f, 0.1f}, "shed_roof");
        look.windows = main ? Windows::None : Windows::Punched;
        look.windowEvery = 3;
        look.ribEvery = 2;
        look.stripe = look.canopies = look.roofing = true;
        look.units = 1;
        look.vents = random.Int(1, 2);
        break;
    case Type::Habitat:
        // Warm white panels, tall windows, bands, canopies
        colours({0.7f, 0.66f, 0.58f}, {0.3f, 0.27f, 0.24f}, {0.24f, 0.48f, 0.32f}, "habitat_shell");
        look.windows = Windows::Tall;
        look.bands = look.canopies = look.roofing = true;
        look.solar = main || random.Unit() < 0.5f;
        look.units = random.Int(1, 2);
        look.vents = random.Int(1, 2);
        break;
    case Type::CommsRelay:
        // Dark, a window to every bay, bands and a red stripe
        colours({0.2f, 0.21f, 0.23f}, {0.52f, 0.54f, 0.56f}, {0.72f, 0.18f, 0.14f}, "building_cladding");
        look.windows = Windows::Punched;
        look.bands = look.stripe = true;
        look.antenna = true;
        look.dishes = main ? random.Int(2, 3) : 1;
        look.units = random.Int(1, 2);
        break;
    case Type::Observatory:
        // White panels, glass along its floors, a navy stripe
        colours({0.74f, 0.75f, 0.76f}, {0.24f, 0.26f, 0.3f}, {0.14f, 0.22f, 0.46f}, "habitat_shell");
        look.windows = Windows::Strip;
        look.bands = look.stripe = look.canopies = look.roofing = true;
        look.dome = main;
        look.dishes = main ? 0 : 1;
        look.antenna = !main;
        look.units = 1;
        break;
    case Type::SurveyCamp:
        // Olive sheds, ribbed, a window to every bay, an orange stripe
        colours({0.38f, 0.38f, 0.27f}, {0.2f, 0.2f, 0.16f}, {0.78f, 0.44f, 0.12f}, "shed_roof");
        look.windows = Windows::Punched;
        look.ribEvery = 2;
        look.stripe = true;
        look.solar = look.antenna = true;
        look.vents = 1;
        break;
    }
    return look;
}

FacilityLayout::Massing MassingOf(SitePlan::FacilityType type, uint32_t seed, int building)
{
    using Type = SitePlan::FacilityType;
    using M = FacilityLayout::Massing;
    Random random(Mix(seed, 0x5A9Eu + static_cast<uint32_t>(building)));
    const bool main = building == 0;
    const auto pick = [&](std::initializer_list<M> from) { return *(from.begin() + random.Int(0, static_cast<int>(from.size()) - 1)); };
    switch (type)
    {
    case Type::None: return M::Block;
    case Type::ResearchLab: return main ? pick({M::L, M::U, M::H, M::T, M::Court, M::Stepped}) : pick({M::L, M::T, M::Block, M::Stepped});
    case Type::Mining: return main ? pick({M::Tower, M::L, M::Stepped}) : pick({M::Block, M::L, M::Tower});
    case Type::Refinery: return main ? pick({M::Tower, M::Stepped, M::T}) : pick({M::Block, M::L, M::Tower});
    case Type::CargoDepot: return main ? pick({M::Stepped, M::L, M::T}) : pick({M::Block, M::L});
    case Type::Habitat: return main ? pick({M::Cross, M::H, M::U, M::Court}) : pick({M::L, M::T, M::Cross});
    case Type::CommsRelay: return main ? pick({M::Tower, M::T, M::L}) : pick({M::Block, M::L, M::Tower});
    case Type::Observatory: return main ? pick({M::Cross, M::T, M::Stepped}) : pick({M::L, M::Block});
    case Type::SurveyCamp: return pick({M::L, M::T, M::Block});
    }
    return M::Block;
}

FacilityLayout::Program ProgramOf(SitePlan::FacilityType type)
{
    using Type = SitePlan::FacilityType;
    using G = FacilityLayout::Program;
    switch (type)
    {
    case Type::ResearchLab: return G::Research;
    case Type::Mining:
    case Type::Refinery: return G::Industrial;
    case Type::CargoDepot: return G::Depot;
    case Type::Habitat: return G::Living;
    case Type::CommsRelay: return G::Comms;
    case Type::Observatory: return G::Observatory;
    case Type::SurveyCamp: return G::Field;
    case Type::None: return G::Generic;
    }
    return G::Generic;
}

// How a kind of place stands on its ground
struct Grounds
{
    enum class Way : uint8_t
    {
        Loose, // here and there
        Close, // near the first
        Row,   // long halls side by side, off one side of the first
        Round  // all round the first
    };
    Way way = Way::Loose;
    int count = 1;
    glm::ivec2 first{14, 18}; // cells across, from and to
    glm::ivec2 rest{12, 20};
    glm::ivec2 firstFloors{1, 2};
    int restFloors = 2;
    float gap = 20.0f; // metres between them
};

Grounds GroundsOf(SitePlan::FacilityType type, SitePlan::SiteKind kind, bool underground, float roll)
{
    using Type = SitePlan::FacilityType;
    using Site = SitePlan::SiteKind;
    using Way = Grounds::Way;
    const auto some = [&](int fewest, int most) { return fewest + std::min(static_cast<int>(roll * static_cast<float>(most - fewest + 1)), most - fewest); };
    if (underground)
    {
        return {Way::Close, 2, {24, 28}, {18, 22}, {1, 1}, 1, 24.0f};
    }
    if (kind == Site::Station)
    {
        return {Way::Loose, 2, {18, 22}, {12, 20}, {2, 3}, 2, 20.0f};
    }
    if (kind != Site::Facility)
    {
        return {Way::Loose, kind == Site::Signal ? 2 : 1, {14, 18}, {12, 20}, {1, 2}, 2, 20.0f};
    }
    switch (type)
    {
    case Type::ResearchLab: return {Way::Close, some(3, 4), {24, 28}, {14, 18}, {2, 4}, 3, 14.0f};
    case Type::Mining: return {Way::Close, some(3, 4), {22, 26}, {12, 15}, {3, 4}, 1, 18.0f};
    case Type::Refinery: return {Way::Row, some(4, 5), {22, 26}, {12, 24}, {3, 4}, 2, 15.0f};
    case Type::CargoDepot: return {Way::Loose, some(2, 3), {29, 34}, {12, 15}, {2, 2}, 1, 24.0f};
    case Type::Habitat: return {Way::Round, some(5, 6), {20, 24}, {12, 14}, {2, 3}, 2, 16.0f};
    default: return {Way::Loose, some(3, 5), {24, 30}, {12, 20}, {3, 4}, 3, 20.0f};
    }
}

// Towards the outside, from a way out of a building
glm::vec2 Outward(int side)
{
    return side == 0 ? glm::vec2(-1.0f, 0.0f) : side == 1 ? glm::vec2(1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
}

// A point just outside a way out, `distance` metres beyond the wall, on the ground
glm::vec3 ExitPoint(const FacilityLayout& building, const FacilityLayout::Exit& exit, float distance)
{
    const glm::vec2 out = Outward(exit.side);
    const glm::vec2 cells = glm::vec2(exit.cell) + glm::vec2(0.5f) + out * (0.5f + distance / kCell);
    return building.origin + glm::vec3(cells.x * kCell, building.GroundLevel() - building.origin.y, cells.y * kCell);
}

Mood PickMood(Random& random, float working)
{
    const float roll = random.Unit();
    if (roll < working)
    {
        return Mood::Steady;
    }
    const float rest = (roll - working) / std::max(1.0f - working, 1.0e-3f);
    return rest < 0.15f ? Mood::Flicker : rest < 0.25f ? Mood::Failing : Mood::Dead;
}

// How far a point is from a rectangle on the ground
float DistanceTo(glm::vec2 p, glm::vec2 min, glm::vec2 max)
{
    const glm::vec2 nearest = glm::clamp(p, min, max);
    return glm::length(p - nearest);
}

// What has become of a building (FacilityLayout::Condition)
FacilityLayout::Condition ConditionOf(Random& random)
{
    using Condition = FacilityLayout::Condition;
    const float roll = random.Unit();
    return roll < 0.35f ? Condition::Kept : roll < 0.65f ? Condition::Abandoned : roll < 0.87f ? Condition::Hurried : Condition::Burnt;
}

// What will become of the building `index` on a site
FacilityLayout::Condition Spared(FacilityLayout::Condition condition, uint32_t seed, int index)
{
    return index == 0 && condition == FacilityLayout::Condition::Burnt && SitePlan::RunsSomething(seed) ? FacilityLayout::Condition::Abandoned
                                                                                                    : condition;
}

FacilityLayout::Condition ConditionOf(uint32_t seed, int index)
{
    Random random(Mix(seed, 0xC07Du + static_cast<uint32_t>(index)));
    return Spared(ConditionOf(random), seed, index);
}

void Neglect(FacilityLayout& building, uint32_t seed, int index)
{
    using Condition = FacilityLayout::Condition;
    using Mood = FacilityLayout::LampMood;
    Random random(Mix(seed, 0xC07Du + static_cast<uint32_t>(index)));
    building.condition = Spared(ConditionOf(random), seed, index);
    const float dead = building.condition == Condition::Abandoned ? 0.55f : building.condition == Condition::Burnt ? 0.75f
                       : building.condition == Condition::Hurried ? 0.12f : 0.0f;
    const float failing = building.condition == Condition::Burnt ? 0.07f : building.condition == Condition::Abandoned ? 0.05f : 0.02f;
    for (FacilityLayout::Lamp& lamp : building.lamps)
    {
        if (lamp.mood == Mood::Emergency || dead <= 0.0f)
        {
            continue;
        }
        const float lampRoll = random.Unit();
        lamp.mood = lampRoll < dead ? Mood::Dead : lampRoll < dead + failing ? (random.Chance(0.5f) ? Mood::Flicker : Mood::Failing) : lamp.mood;
    }
    const float taken = building.condition == Condition::Abandoned ? 0.3f : building.condition == Condition::Burnt ? 0.25f : 0.0f;
    if (taken > 0.0f)
    {
        std::vector<FacilityLayout::Fitted> kept;
        for (const FacilityLayout::Fitted& fitted : building.fittings)
        {
            if (fitted.kind == FacilityLayout::Fitting::Terminal || !random.Chance(taken))
            {
                kept.push_back(fitted);
            }
        }
        building.fittings = std::move(kept);
    }
}

// A cave from a mine's way into the rock (FacilityLayout::caves)
bool CaveClear(const SitePlan& plan, const glm::vec3& at, float radius)
{
    const glm::vec2 xz{at.x, at.z};
    if (xz.x < plan.origin.x + radius + 8.0f || xz.y < plan.origin.z + radius + 8.0f || xz.x > plan.origin.x + plan.size - radius - 8.0f ||
        xz.y > plan.origin.z + plan.size - radius - 8.0f)
    {
        return false;
    }
    for (const FacilityLayout& other : plan.buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(other, radius + 3.0f, min, max);
        if (xz.x > min.x && xz.x < max.x && xz.y > min.y && xz.y < max.y && at.y > other.origin.y - radius - 2.0f)
        {
            return false;
        }
    }
    return true;
}

// At the least, rock between a cave's roof and the ground
constexpr float kCaveCover = 4.0f;
// A passage's radius, held so its roof stays under the ground (`surface`) with rock to spare
float CaveRoom(float surface, float level, float want)
{
    return std::clamp(want, 1.4f, std::max(1.4f, (surface - kCaveCover - level) / 1.55f));
}

// The adit out of a building's doorway into the rock
SitePlan::Cave::Adit AditOf(const FacilityLayout& building, int index, const FacilityLayout::Exit& exit)
{
    SitePlan::Cave::Adit adit;
    adit.building = index;
    const glm::vec2 out = Outward(exit.side);
    adit.out = glm::vec3(out.x, 0.0f, out.y);
    const glm::vec3 line = FacilityMap::ToWorld(building, 0, glm::vec2(exit.cell) + glm::vec2(0.5f) + out * 0.5f);
    adit.mouth = line + adit.out * (FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall);
    return adit;
}

// The first passage on from an adit's end, straight on out of it, its floor the adit's
SitePlan::Cave::Passage PassageFrom(const SitePlan::Cave::Adit& adit, float radius)
{
    const glm::vec3 a = adit.mouth + adit.out * (adit.length + radius * 0.9f) + glm::vec3(0.0f, radius * 0.55f, 0.0f);
    return {a, a + adit.out * 1.2f, radius};
}

// A cave's lowest floor, and the box it all lies in
void CaveBounds(SitePlan::Cave& cave)
{
    cave.bottom = cave.mouth.y;
    cave.min = cave.mouth;
    cave.max = cave.mouth;
    for (const SitePlan::Cave::Passage& passage : cave.passages)
    {
        cave.bottom = std::min({cave.bottom, passage.a.y - passage.radius * 0.55f, passage.b.y - passage.radius * 0.55f});
        cave.min = glm::min(cave.min, glm::min(passage.a, passage.b) - glm::vec3(passage.radius + 1.5f));
        cave.max = glm::max(cave.max, glm::max(passage.a, passage.b) + glm::vec3(passage.radius + 1.5f));
    }
    for (const glm::vec4& each : cave.chambers)
    {
        cave.bottom = std::min(cave.bottom, each.y - each.w * 0.45f);
        cave.min = glm::min(cave.min, glm::vec3(each) - glm::vec3(each.w + 1.5f));
        cave.max = glm::max(cave.max, glm::vec3(each) + glm::vec3(each.w + 1.5f));
    }
    const auto adit = [&](const SitePlan::Cave::Adit& each)
    {
        const glm::vec3 across{-each.out.z, 0.0f, each.out.x};
        for (const glm::vec3 corner : {each.mouth - each.out * 1.8f + across * 2.6f + glm::vec3(0.0f, -0.8f, 0.0f),
                                       each.mouth + each.out * (each.length + 1.5f) - across * 2.6f + glm::vec3(0.0f, SitePlan::Cave::kAditHigh + 1.0f, 0.0f)})
        {
            cave.min = glm::min(cave.min, corner);
            cave.max = glm::max(cave.max, corner);
        }
        cave.bottom = std::min(cave.bottom, each.mouth.y);
    };
    adit(cave.First());
    for (const SitePlan::Cave::Adit& each : cave.joins)
    {
        adit(each);
    }
}

// A cave's roof fallen in somewhere, open to the sky, clear of all that is built and the ways between
void FallIn(SitePlan::Cave& cave, const SitePlan& plan)
{
    Random random(Mix(cave.seed, 0x51B4u));
    if (!random.Chance(0.6f))
    {
        return;
    }
    const float surface = plan.origin.y;
    const auto clear = [&](const glm::vec2& at, float reach)
    {
        for (const FacilityLayout& building : plan.buildings)
        {
            glm::vec2 min;
            glm::vec2 max;
            SitePlan::Footprint(building, reach + 5.0f, min, max);
            if (at.x > min.x && at.x < max.x && at.y > min.y && at.y < max.y)
            {
                return false;
            }
            if (!building.exits.empty())
            {
                const glm::vec3 door = FacilityMap::ExitOutside(building, building.exits.front(), 2.0f);
                const glm::vec2 a{plan.landing.x, plan.landing.z};
                const glm::vec2 run = glm::vec2(door.x, door.z) - a;
                const float t = std::clamp(glm::dot(at - a, run) / std::max(glm::dot(run, run), 1.0e-3f), 0.0f, 1.0f);
                if (glm::distance(at, a + run * t) < reach + 4.0f)
                {
                    return false;
                }
            }
        }
        for (const SitePlan::Block& block : plan.blocks)
        {
            if (glm::distance(at, glm::vec2(block.centre.x, block.centre.z)) < reach + 3.0f + std::max(block.size.x, block.size.z) * 0.5f)
            {
                return false;
            }
        }
        for (const std::vector<glm::vec2>& path : plan.paths)
        {
            for (const glm::vec2& p : path)
            {
                if (glm::distance(at, p) < reach + 5.0f)
                {
                    return false;
                }
            }
        }
        for (const SitePlan::Lamp& lamp : plan.lamps)
        {
            if (glm::distance(at, glm::vec2(lamp.position.x, lamp.position.z)) < reach + 3.0f)
            {
                return false;
            }
        }
        for (const SitePlan::Tunnel& tunnel : plan.tunnels)
        {
            for (const glm::ivec2& cell : tunnel.cells)
            {
                if (glm::distance(at, glm::vec2(plan.origin.x, plan.origin.z) + (glm::vec2(cell) + 0.5f) * FacilityLayout::kCell) < reach + 6.0f)
                {
                    return false;
                }
            }
        }
        return SiteRoad::From(plan.roads, at) > reach + 6.0f && glm::distance(at, glm::vec2(plan.landing.x, plan.landing.z)) > 30.0f;
    };
    // Past its first few passages, deep enough that nobody climbs back, not so deep it kills
    const size_t passages = cave.passages.size();
    for (int attempt = 0; attempt < 24; ++attempt)
    {
        const size_t p = static_cast<size_t>(random.Int(std::min(4, static_cast<int>(passages) - 1), static_cast<int>(passages) - 1));
        const SitePlan::Cave::Passage& from = cave.passages[p];
        const float level = from.b.y - from.radius * 0.55f;
        const float deep = surface - level;
        const float wide = random.Range(2.6f, 3.7f);
        // Its chamber with rock enough over it
        const float reach = std::min(wide + 5.0f, deep - 3.4f);
        if (std::find(cave.opening.begin(), cave.opening.end(), static_cast<int>(p)) != cave.opening.end() || static_cast<int>(p) < cave.worked || deep < 7.5f || deep > 11.5f ||
            level < cave.water + 0.3f || !clear({from.b.x, from.b.z}, wide) || !CaveClear(plan, glm::vec3(from.b.x, level, from.b.z), reach))
        {
            continue;
        }
        // Not where its other way up comes out: one hole in the ground to a cave
        cave.opening.clear();
        cave.sink = {from.b.x, surface - SitePlan::Cave::kSinkDrop, from.b.z, wide};
        const glm::vec3 foot{from.b.x, level + wide * 0.55f, from.b.z};
        cave.chambers.push_back({from.b.x, level + reach * 0.45f, from.b.z, reach});
        cave.opening.push_back(static_cast<int>(passages));
        cave.passages.push_back({foot, glm::vec3(from.b.x, surface + 7.0f, from.b.z), wide});
        const glm::vec3 lowest = cave.min;
        CaveBounds(cave);
        cave.min = glm::min(cave.min, lowest);
        return;
    }
}

SitePlan::Cave PlanCave(const SitePlan& plan, int index, const FacilityLayout::Exit& exit, uint32_t seed)
{
    const FacilityLayout& building = plan.buildings[static_cast<size_t>(index)];
    SitePlan::Cave cave;
    cave.building = index;
    cave.seed = seed;
    {
        const SitePlan::Cave::Adit adit = AditOf(building, index, exit);
        cave.out = adit.out;
        cave.mouth = adit.mouth;
    }
    Random random(seed);
    const float surface = building.GroundLevel(); // the ground over it all, near enough
    constexpr float kCover = kCaveCover;
    const float floor = cave.mouth.y;
    const auto clear = [&](const glm::vec3& at, float radius) { return CaveClear(plan, at, radius); };
    const auto room = [&](float level, float want) { return CaveRoom(surface, level, want); };
    // A chamber's reach, likewise
    const auto wide = [&](float level, float want) { return std::min(want, surface - kCover - level); };
    const auto chamber = [&](const glm::vec3& at, float level, float want)
    {
        const float reach = wide(level, want);
        if (reach >= 4.0f && clear(glm::vec3(at.x, level, at.z), reach))
        {
            cave.chambers.push_back({at.x, level + reach * 0.45f, at.z, reach});
            return true;
        }
        return false;
    };
    const auto addPassage = [&](glm::vec3 from, float at, float heading, int count, float spread, float fall, bool dug)
    {
        for (int k = 0; k < count; ++k)
        {
            bool placed = false;
            for (int attempt = 0; attempt < 10 && !placed; ++attempt)
            {
                // Turning harder each time it cannot go on
                const float turn = heading + random.Range(-spread, spread) * (1.0f + static_cast<float>(attempt) * 0.45f);
                const float length = random.Range(8.0f, 16.0f);
                const float next = std::clamp(at + random.Range(-fall, 0.8f), floor - 22.0f, floor);
                const float natural = random.Range(2.0f, 3.4f);
                const float radius = room(std::max(at, next), dug ? glm::mix(1.95f, 2.4f, (natural - 2.0f) / 1.4f) : natural);
                const glm::vec3 a{from.x, at + radius * 0.55f, from.z};
                const glm::vec3 b{from.x + std::sin(turn) * length, next + radius * 0.55f, from.z + std::cos(turn) * length};
                if (!clear(b, radius) || !clear((a + b) * 0.5f, radius))
                {
                    continue;
                }
                cave.passages.push_back({a, b, radius});
                heading = turn;
                from = glm::vec3(b.x, next, b.z);
                at = next;
                placed = true;
                // Opening out where it has come to, now and then
                if (random.Chance(0.25f))
                {
                    chamber(from, at, random.Range(5.0f, 9.0f));
                }
            }
            if (!placed)
            {
                return;
            }
        }
    };
    // The way on, from the adit's end
    cave.passages.push_back(PassageFrom(cave.First(), 2.2f));
    const glm::vec3 start = cave.passages.back().b - glm::vec3(0.0f, 2.2f * 0.55f, 0.0f);
    const float heading = std::atan2(cave.out.x, cave.out.z);
    const size_t trunk = cave.passages.size();
    const bool mine = plan.type == SitePlan::FacilityType::Mining;
    addPassage(glm::vec3(start.x, floor, start.z), floor, heading, mine ? random.Int(24, 34) : random.Int(14, 22), 0.6f, 2.2f, mine);
    const size_t made = cave.passages.size();
    // A mine's dug all the way; another's a little way in, or not at all
    const uint32_t digging = Mix(seed, 0xD16u);
    cave.worked = static_cast<int>(mine ? made : digging % 100u < 45u ? std::min(made, static_cast<size_t>(4u + (digging >> 8) % 4u)) : 0u);
    // Long branches off it
    for (int branch = mine ? random.Int(6, 9) : random.Int(3, 6); branch > 0 && made > trunk + 2; --branch)
    {
        const SitePlan::Cave::Passage& from = cave.passages[static_cast<size_t>(random.Int(static_cast<int>(trunk) + 1, static_cast<int>(made) - 1))];
        const float off = std::atan2(from.b.x - from.a.x, from.b.z - from.a.z) + (random.Chance(0.5f) ? 1.0f : -1.0f) * random.Range(0.9f, 1.6f);
        const float level = from.b.y - from.radius * 0.55f;
        addPassage(glm::vec3(from.b.x, level, from.b.z), level, off, random.Int(3, 7), 0.6f, 1.6f, false);
    }
    // A cavern or two, where the way on has gone deep enough
    std::vector<size_t> deepest;
    for (size_t p = trunk; p < cave.passages.size(); ++p)
    {
        deepest.push_back(p);
    }
    std::sort(deepest.begin(), deepest.end(), [&](size_t a, size_t b) { return cave.passages[a].b.y < cave.passages[b].b.y; });
    int caverns = mine ? random.Int(2, 4) : random.Int(1, 2);
    for (size_t p : deepest)
    {
        if (caverns == 0)
        {
            break;
        }
        const SitePlan::Cave::Passage& at = cave.passages[p];
        const float level = at.b.y - at.radius * 0.55f;
        if (chamber(at.b, level, random.Range(10.0f, 16.0f)))
        {
            --caverns;
        }
    }
    if (made > trunk)
    {
        const SitePlan::Cave::Passage& last = cave.passages[made - 1];
        chamber(last.b, last.b.y - last.radius * 0.55f, random.Range(6.0f, 9.0f));
    }
    // Now and then a way up to the open
    {
        Random opening(Mix(seed, 0x0BE7u));
        if (made > trunk + 3 && opening.Chance(mine ? 0.45f : 0.65f))
        {
            for (int attempt = 0; attempt < 8 && cave.opening.empty(); ++attempt)
            {
                const SitePlan::Cave::Passage& from = cave.passages[static_cast<size_t>(opening.Int(static_cast<int>(trunk) + 2, static_cast<int>(made) - 1))];
                const glm::vec2 away{from.b.x - cave.mouth.x, from.b.z - cave.mouth.z};
                float climb = std::atan2(away.x, away.y) + opening.Range(-1.2f, 1.2f);
                glm::vec3 at{from.b.x, from.b.y - from.radius * 0.55f, from.b.z};
                std::vector<SitePlan::Cave::Passage> up;
                bool out = false;
                for (int k = 0; k < 14 && !out; ++k)
                {
                    constexpr float kRadius = 2.4f;
                    const float length = opening.Range(7.0f, 10.0f);
                    const float next = at.y + length * std::tan(opening.Range(0.36f, 0.46f));
                    const glm::vec3 a{at.x, at.y + kRadius * 0.55f, at.z};
                    const glm::vec3 b{at.x + std::sin(climb) * length, next + kRadius * 0.55f, at.z + std::cos(climb) * length};
                    if (!clear(b, kRadius + 2.0f) || !clear((a + b) * 0.5f, kRadius + 2.0f))
                    {
                        break;
                    }
                    up.push_back({a, b, kRadius});
                    at = glm::vec3(b.x, next, b.z);
                    climb += opening.Range(-0.25f, 0.25f);
                    out = next > surface + 4.0f;
                }
                // Not out on the pad, nor by it
                if (out && glm::distance(glm::vec2(at.x, at.z), glm::vec2(plan.landing.x, plan.landing.z)) > 30.0f)
                {
                    for (const SitePlan::Cave::Passage& passage : up)
                    {
                        cave.opening.push_back(static_cast<int>(cave.passages.size()));
                        cave.passages.push_back(passage);
                    }
                }
            }
        }
    }
    // Its lowest floor
    CaveBounds(cave);
    Random flooding(Mix(seed, 0xF100Du));
    if (flooding.Chance(0.4f) && cave.bottom < floor - 1.6f)
    {
        cave.water = std::min(cave.bottom + flooding.Range(1.5f, 4.5f), floor - 0.6f);
    }
    return cave;
}

// Another building joined to a cave
bool JoinCave(SitePlan::Cave& cave, const SitePlan& plan, int index, const FacilityLayout::Exit& exit, uint32_t seed)
{
    const FacilityLayout& building = plan.buildings[static_cast<size_t>(index)];
    const SitePlan::Cave::Adit adit = AditOf(building, index, exit);
    Random random(seed);
    const float surface = building.GroundLevel();
    std::vector<SitePlan::Cave::Passage> made{PassageFrom(adit, 2.0f)};
    glm::vec3 from = made.back().b - glm::vec3(0.0f, 2.0f * 0.55f, 0.0f); // on its floor
    // Into the nearest part of the cave out past its first passage
    glm::vec3 target{0.0f};
    float best = 1.0e9f;
    for (size_t p = 1; p < cave.passages.size(); ++p)
    {
        const SitePlan::Cave::Passage& passage = cave.passages[p];
        const glm::vec3 floorAt = passage.b - glm::vec3(0.0f, passage.radius * 0.55f, 0.0f);
        const float away = glm::length(glm::vec2(floorAt.x - from.x, floorAt.z - from.z)) + std::abs(floorAt.y - from.y) * 2.0f;
        if (away < best && (cave.water < cave.bottom || floorAt.y > cave.water + 0.5f))
        {
            best = away;
            target = floorAt;
        }
    }
    if (best > 1.0e8f)
    {
        return false;
    }
    for (int k = 0; k < 14; ++k)
    {
        const glm::vec2 toward{target.x - from.x, target.z - from.z};
        const float left = glm::length(toward);
        // Near enough, and not too steep
        if (left < 15.0f && std::abs(target.y - from.y) < left * 0.3f + 0.3f)
        {
            const float radius = CaveRoom(surface, std::max(from.y, target.y), 2.0f);
            made.push_back({from + glm::vec3(0.0f, radius * 0.55f, 0.0f), target + glm::vec3(0.0f, radius * 0.55f, 0.0f), radius});
            cave.joins.push_back(adit);
            cave.passages.insert(cave.passages.end(), made.begin(), made.end());
            CaveBounds(cave);
            // Its water never up to this adit either
            cave.water = std::min(cave.water, adit.mouth.y - 0.6f);
            return true;
        }
        bool placed = false;
        for (int attempt = 0; attempt < 8 && !placed; ++attempt)
        {
            const float heading = std::atan2(toward.x, toward.y) + random.Range(-0.5f, 0.5f) * (1.0f + static_cast<float>(attempt) * 0.5f);
            const float length = std::min(random.Range(8.0f, 14.0f), left);
            const float next = from.y + std::clamp(target.y - from.y, -2.2f, 1.2f) * std::min(1.0f, length / std::max(left, 1.0f) * 2.0f);
            const float radius = CaveRoom(surface, std::max(from.y, next), random.Range(1.8f, 2.6f));
            const glm::vec3 a = from + glm::vec3(0.0f, radius * 0.55f, 0.0f);
            const glm::vec3 b{from.x + std::sin(heading) * length, next + radius * 0.55f, from.z + std::cos(heading) * length};
            if (!CaveClear(plan, b, radius) || !CaveClear(plan, (a + b) * 0.5f, radius))
            {
                continue;
            }
            made.push_back({a, b, radius});
            from = glm::vec3(b.x, next, b.z);
            placed = true;
        }
        if (!placed)
        {
            return false;
        }
    }
    return false;
}
} // namespace

void SitePlan::Footprint(const FacilityLayout& building, float margin, glm::vec2& min, glm::vec2& max)
{
    min = glm::vec2(building.origin.x, building.origin.z) - glm::vec2(margin);
    max = glm::vec2(building.origin.x + static_cast<float>(building.width) * kCell,
                    building.origin.z + static_cast<float>(building.depth) * kCell) +
          glm::vec2(margin);
}

bool SitePlan::StandingFootprint(const FacilityLayout& building, float margin, glm::vec2& min, glm::vec2& max)
{
    glm::ivec2 low{1 << 20};
    glm::ivec2 high{-(1 << 20)};
    for (int z = 0; z < building.depth; ++z)
    {
        for (int x = 0; x < building.width; ++x)
        {
            if (building.Height(x, z) > building.ground)
            {
                low = glm::min(low, glm::ivec2(x, z));
                high = glm::max(high, glm::ivec2(x, z));
            }
        }
    }
    if (high.x < low.x)
    {
        return false;
    }
    const glm::vec2 corner{building.origin.x, building.origin.z};
    min = corner + glm::vec2(low) * kCell - glm::vec2(margin);
    max = corner + glm::vec2(high + glm::ivec2(1)) * kCell + glm::vec2(margin);
    return true;
}

bool SitePlan::OnBuilding(glm::vec2 xz, float margin, bool buried) const
{
    if (ShipDown() && hull.Over(xz, margin))
    {
        return true;
    }
    for (const FacilityLayout& building : buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        Footprint(building, margin, min, max);
        if (xz.x < min.x || xz.x > max.x || xz.y < min.y || xz.y > max.y)
        {
            continue;
        }
        // Cell by cell
        const glm::vec2 local = (xz - glm::vec2(building.origin.x, building.origin.z)) / kCell;
        const int reach = static_cast<int>(std::ceil(margin / kCell)) + 1;
        for (int dz = -reach; dz <= reach; ++dz)
        {
            for (int dx = -reach; dx <= reach; ++dx)
            {
                const int x = static_cast<int>(std::floor(local.x)) + dx;
                const int z = static_cast<int>(std::floor(local.y)) + dz;
                if (building.Height(x, z) <= (buried ? 0 : building.ground))
                {
                    continue;
                }
                const glm::vec2 lo = glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * kCell;
                if (glm::distance(xz, glm::clamp(xz, lo, lo + glm::vec2(kCell))) <= margin)
                {
                    return true;
                }
            }
        }
    }
    for (const glm::vec4& rect : levelled)
    {
        if (xz.x >= rect.x - margin && xz.x <= rect.z + margin && xz.y >= rect.y - margin && xz.y <= rect.w + margin)
        {
            return true;
        }
    }
    return cavern.There() && cavern.OnPillar(xz, margin);
}

glm::vec2 SitePlan::OnPad(const glm::vec2& at) const
{
    const glm::vec2 way = PadWay();
    const glm::vec2 off = at - glm::vec2(landing.x, landing.z);
    return {off.x * way.y - off.y * way.x, glm::dot(off, way)}; // across: up crossed with the way
}

glm::vec2 SitePlan::OffPad(const glm::vec2& at) const
{
    const glm::vec2 way = PadWay();
    return glm::vec2(landing.x, landing.z) + glm::vec2(way.y, -way.x) * at.x + way * at.y;
}

bool SitePlan::InBuilding(glm::vec2 xz, float margin) const
{
    for (const FacilityLayout& building : buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        Footprint(building, margin, min, max);
        if (xz.x >= min.x && xz.x <= max.x && xz.y >= min.y && xz.y <= max.y)
        {
            return true;
        }
    }
    for (const glm::vec4& rect : levelled)
    {
        if (xz.x >= rect.x - margin && xz.x <= rect.z + margin && xz.y >= rect.y - margin && xz.y <= rect.w + margin)
        {
            return true;
        }
    }
    return cavern.There() && cavern.OnPillar(xz, margin);
}

SitePlan::Cave::Lining SitePlan::Cave::LiningOf(const Adit& drift) const
{
    return static_cast<Lining>(Mix(seed, 0xAD17u + static_cast<uint32_t>(drift.building)) % 4u);
}

float SitePlan::Cave::HeapAt(float x, float z) const
{
    if (sink.w <= 0.0f)
    {
        return -1.0e9f;
    }
    const float away = glm::length(glm::vec2(x - sink.x, z - sink.z));
    // Steeper away under the roof, leaving the ways on open
    const float steep = std::max(away - sink.w - 0.5f, 0.0f);
    return sink.y - 0.8f * std::max(away - sink.w * 0.7f, 0.0f) - 0.45f * steep + 1.1f * (Sdf::Fbm(glm::vec3(x, 0.0f, z) * 0.55f, seed + 41u, 3) - 0.5f) * glm::smoothstep(0.0f, 2.0f, away);
}

float SitePlan::Cave::Distance(const glm::vec3& at) const
{
    // Each adit a straight drive, flat-floored and square, as dug
    constexpr float kBlend = 1.2f;
    float shapes = 1.0e9f;
    float weights = 0.0f;
    float levels = 0.0f;
    float dug = 0.0f;
    const auto join = [&](float part, float level)
    {
        shapes = shapes > 1.0e8f ? part : Sdf::SmoothUnion(shapes, part, kBlend);
        const float weight = std::exp(-std::clamp(part, -8.0f, 20.0f) * 3.0f);
        weights += weight;
        levels += weight * level;
    };
    const auto drive = [&](const Adit& drift)
    {
        const glm::vec3 local = at - drift.mouth;
        const float along = glm::dot(local, drift.out);
        const float across = local.x * drift.out.z - local.z * drift.out.x;
        // From a little behind its mouth to a little past its end
        constexpr float kFrom = -1.5f;
        const float to = drift.length + 0.8f;
        // Dug wide enough to take its lining, its roof an arch
        const bool lined = LiningOf(drift) != Lining::None;
        const float half = kAditHalf + (lined ? 0.3f : 0.0f);
        const float under = lined ? 0.3f : 0.0f; // Its floor's bearers
        const float round = local.y > kAditSpring ? std::hypot(across, local.y - kAditSpring) - half : std::max(std::abs(across) - half, -under - local.y);
        const float end = std::abs(along - (kFrom + to) * 0.5f) - (to - kFrom) * 0.5f;
        const float shape = glm::length(glm::max(glm::vec2(round, end), glm::vec2(0.0f))) + std::min(std::max(round, end), 0.0f);
        join(shape, drift.mouth.y - under);
        if (shape < 2.0f)
        {
            dug = std::max(dug, 1.0f - glm::smoothstep(drift.length - 0.5f, drift.length + 2.5f, along));
        }
    };
    drive(First());
    for (const Adit& other : joins)
    {
        drive(other);
    }
    for (const Passage& passage : passages)
    {
        const glm::vec3 run = passage.b - passage.a;
        const float half = glm::length(run) * 0.5f;
        if (glm::length(at - (passage.a + passage.b) * 0.5f) - half - passage.radius > std::min(shapes, 1.0e8f) + kBlend * 2.0f)
        {
            continue;
        }
        const float t = std::clamp(glm::dot(at - passage.a, run) / std::max(glm::dot(run, run), 1.0e-6f), 0.0f, 1.0f);
        const glm::vec3 middle = passage.a + run * t;
        join(glm::length(at - middle) - passage.radius, middle.y - passage.radius * 0.55f);
    }
    for (const glm::vec4& chamber : chambers)
    {
        const glm::vec3 middle{chamber};
        if (glm::length(at - middle) - chamber.w > std::min(shapes, 1.0e8f) + kBlend * 2.0f)
        {
            continue;
        }
        join(Sdf::Ellipsoid(at - middle, glm::vec3(chamber.w, chamber.w * 0.55f, chamber.w)), middle.y - chamber.w * 0.45f);
    }
    const float floorAt = weights > 1.0e-30f ? levels / weights : at.y - 100.0f;
    const float rough = (Sdf::Fbm(at * 0.3f, seed, 3) - 0.5f) * 1.1f * (1.0f - 0.85f * dug);
    const float open = std::max(shapes, floorAt - at.y) + rough * glm::smoothstep(0.15f, 0.9f, at.y - floorAt);
    return sink.w > 0.0f ? std::max(open, (HeapAt(at.x, at.z) - at.y) * 0.82f) : open;
}

float SitePlan::Cave::FloorUnder(const glm::vec3& at) const
{
    // Down from a little over it, through the open space
    float open = at.y + 0.6f;
    if (Distance({at.x, open, at.z}) >= 0.0f)
    {
        return at.y;
    }
    float rock = open;
    for (int step = 0; step < 120; ++step)
    {
        rock -= 0.05f;
        if (Distance({at.x, rock, at.z}) >= 0.0f)
        {
            break;
        }
        open = rock;
        if (step == 119)
        {
            return at.y;
        }
    }
    for (int k = 0; k < 10; ++k)
    {
        const float middle = (open + rock) * 0.5f;
        (Distance({at.x, middle, at.z}) < 0.0f ? open : rock) = middle;
    }
    return (open + rock) * 0.5f;
}
float SitePlan::RoofOver(const glm::vec2& at, float margin, bool fallen) const
{
    float top = -1.0e9f;
    for (const FacilityLayout& building : buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        Footprint(building, margin, min, max);
        if (at.x <= min.x || at.x >= max.x || at.y <= min.y || at.y >= max.y || (!fallen && building.ruin.max.x >= building.ruin.min.x))
        {
            continue;
        }
        const glm::vec2 local = (at - glm::vec2(building.origin.x, building.origin.z)) / kCell;
        const float reach = margin / kCell;
        const glm::ivec2 low{glm::floor(local - reach)};
        const glm::ivec2 high{glm::floor(local + reach)};
        // No part of a building is one cell across
        const int step = reach > 1.5f ? 2 : 1;
        for (int z = low.y; z <= high.y; z = z == high.y ? z + 1 : std::min(z + step, high.y))
        {
            for (int x = low.x; x <= high.x; x = x == high.x ? x + 1 : std::min(x + step, high.x))
            {
                if (const int height = building.Height(x, z); height > building.ground)
                {
                    top = std::max(top, building.origin.y + static_cast<float>(height) * FacilityLayout::kStorey);
                }
            }
        }
    }
    return top;
}

bool SitePlan::BoxRound(const glm::vec3& at, glm::vec2& low, glm::vec2& high) const
{
    return std::any_of(buildings.begin(), buildings.end(), [&](const FacilityLayout& building)
                       {
                           Footprint(building, 1.0f, low, high);
                           return at.x > low.x && at.x < high.x && at.z > low.y && at.z < high.y;
                       });
}

float SitePlan::Hull::Facing(float yaw) const
{
    const glm::vec3 front = turn * glm::vec3(-std::sin(yaw), 0.0f, -std::cos(yaw));
    return std::atan2(-front.x, -front.z);
}

bool SitePlan::Hull::Over(const glm::vec2& xz, float margin) const
{
    const glm::vec3 local = Local({xz.x, at.y, xz.y});
    return ship != nullptr && local.x > ship->low.x - margin && local.x < ship->high.x + margin && local.z > ship->low.z - margin && local.z < ship->high.z + margin;
}

bool SitePlan::Indoors(const glm::vec3& at, float margin) const
{
    if (hull.ship != nullptr)
    {
        const glm::vec3 local = hull.Local(at);
        return std::any_of(hull.ship->rooms.begin(), hull.ship->rooms.end(), [&](const AdriftPlan::Room& room)
                           { return glm::all(glm::greaterThan(local, room.low - glm::vec3(margin + 0.13f))) && glm::all(glm::lessThan(local, room.high + glm::vec3(margin + 0.13f))); });
    }
    for (const FacilityLayout& building : buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        Footprint(building, margin, min, max);
        if (at.x <= min.x || at.x >= max.x || at.z <= min.y || at.z >= max.y || at.y <= building.origin.y - 0.5f - margin)
        {
            continue;
        }
        // Under the roof of whatever part of it is there
        const glm::vec2 local = (glm::vec2(at.x, at.z) - glm::vec2(building.origin.x, building.origin.z)) / kCell;
        const float reach = margin / kCell;
        int highest = 0;
        for (int z = static_cast<int>(std::floor(local.y - reach)); z <= static_cast<int>(std::floor(local.y + reach)); ++z)
        {
            for (int x = static_cast<int>(std::floor(local.x - reach)); x <= static_cast<int>(std::floor(local.x + reach)); ++x)
            {
                highest = std::max(highest, building.Height(x, z));
            }
        }
        const float roof = building.origin.y + static_cast<float>(highest) * FacilityLayout::kStorey - FacilityLayout::kSlab;
        if (highest > 0 && at.y < roof + margin)
        {
            return true;
        }
    }
    // Or in a passage under the ground between two of them (Tunnel)
    for (const Tunnel& tunnel : tunnels)
    {
        if (at.y < tunnel.floor - 0.5f - margin || at.y > tunnel.floor + FacilityLayout::kStorey + margin)
        {
            continue;
        }
        const glm::vec2 local = (glm::vec2(at.x, at.z) - glm::vec2(origin.x, origin.z)) / kCell;
        const float reach = margin / kCell;
        for (const glm::ivec2 cell : tunnel.cells)
        {
            if (local.x >= static_cast<float>(cell.x) - reach && local.x <= static_cast<float>(cell.x + 1) + reach &&
                local.y >= static_cast<float>(cell.y) - reach && local.y <= static_cast<float>(cell.y + 1) + reach)
            {
                return true;
            }
        }
    }
    // Or down a cave (Cave), or in an adit out to it
    for (const Cave& cave : caves)
    {
        const auto inAdit = [&](const Cave::Adit& adit)
        {
            const glm::vec3 local = at - adit.mouth;
            const float along = glm::dot(local, adit.out);
            const float across = std::abs(local.x * adit.out.z - local.z * adit.out.x);
            return along > -0.2f - margin && along < adit.length + 0.5f + margin && across < 1.4f + margin && local.y > -0.5f - margin && local.y < 3.0f + margin;
        };
        if (inAdit(cave.First()) || std::any_of(cave.joins.begin(), cave.joins.end(), inAdit))
        {
            return true;
        }
        if (glm::all(glm::greaterThan(at, cave.min - glm::vec3(margin))) && glm::all(glm::lessThan(at, cave.max + glm::vec3(margin))) &&
            cave.Distance(at) < margin + 0.3f)
        {
            return true;
        }
    }
    return false;
}

uint16_t SitePlan::SeedFor(uint16_t seed, SiteKind kind)
{
    const auto packed = static_cast<uint16_t>((seed & 0x1FFFu) | (static_cast<uint16_t>(kind) << 13));
    return packed == 0 ? uint16_t{1} : packed;
}

bool SitePlan::OtherWay(uint32_t seed)
{
    uint32_t h = seed * 0x9E3779B1u;
    h ^= h >> 15;
    h *= 0x85EBCA77u;
    h ^= h >> 13;
    return (h & 0x100u) != 0u;
}

SitePlan::SiteKind SitePlan::KindOf(uint32_t seed)
{
    const uint32_t kind = (seed >> 13) & 0x7u;
    return static_cast<SiteKind>(kind);
}

SitePlan::FacilityType SitePlan::TypeOf(uint32_t seed, SiteKind kind)
{
    // On a draw of its own
    const uint32_t roll = Mix(seed, 0x7E9Eu);
    using Type = FacilityType;
    switch (kind)
    {
    case SiteKind::Facility:
    {
        static constexpr Type kAny[] = {Type::ResearchLab, Type::Mining, Type::Refinery, Type::CargoDepot, Type::Habitat};
        return kAny[roll % std::size(kAny)];
    }
    case SiteKind::Station:
    {
        static constexpr Type kAny[] = {Type::Habitat, Type::CommsRelay, Type::Observatory};
        return kAny[roll % std::size(kAny)];
    }
    case SiteKind::Survey: return roll % 3u == 0u ? Type::Observatory : Type::SurveyCamp;
    case SiteKind::Signal: return Type::CommsRelay;
    case SiteKind::Hulk:
    {
        static constexpr Type kAny[] = {Type::ResearchLab, Type::Refinery, Type::CargoDepot, Type::Habitat, Type::CommsRelay};
        return kAny[roll % std::size(kAny)];
    }
    case SiteKind::Freighter: return Type::CargoDepot;
    case SiteKind::Drifter: return Type::Habitat;
    case SiteKind::Wreck: return Type::None;
    }
    return Type::None;
}

bool SitePlan::Dead(uint32_t seed)
{
    return InSpace(KindOf(seed)) && Mix(seed, 0xDEADu) % 100u < 60u;
}

bool SitePlan::Underground(uint32_t seed)
{
    if (KindOf(seed) != SiteKind::Facility)
    {
        return false;
    }
    const FacilityType type = TypeOf(seed, SiteKind::Facility);
    const uint32_t chance = type == FacilityType::Mining || type == FacilityType::ResearchLab ? 22u : type == FacilityType::Habitat ? 14u : type == FacilityType::CargoDepot ? 10u : 0u;
    return Mix(seed, 0xDEE9u) % 100u < chance;
}

bool SitePlan::Caverned(uint32_t seed)
{
    if (KindOf(seed) != SiteKind::Facility || Underground(seed))
    {
        return false;
    }
    const FacilityType type = TypeOf(seed, SiteKind::Facility);
    const uint32_t chance = type == FacilityType::Mining ? 24u : type == FacilityType::ResearchLab ? 20u : type == FacilityType::Habitat ? 14u : type == FacilityType::CargoDepot ? 10u : 0u;
    return Mix(seed, 0xCA4E4Bu) % 100u < chance;
}

const char* SitePlan::TypeName(FacilityType type)
{
    switch (type)
    {
    case FacilityType::None: return "none";
    case FacilityType::ResearchLab: return "research lab";
    case FacilityType::Mining: return "mining operation";
    case FacilityType::Refinery: return "refinery";
    case FacilityType::CargoDepot: return "cargo depot";
    case FacilityType::Habitat: return "habitat";
    case FacilityType::CommsRelay: return "comms relay";
    case FacilityType::Observatory: return "observatory";
    case FacilityType::SurveyCamp: return "survey camp";
    }
    return "none";
}

namespace
{
// A yard at the end of one valley or more, facing back down it
void BuildValleys(SitePlan& plan, uint32_t seed)
{
    using Area = OutpostAreas::Kind;
    using Type = SitePlan::FacilityType;
    std::vector<Area> kinds;
    switch (plan.type)
    {
    case Type::Mining: kinds = {Area::Drill, Area::Wells, Area::Power, Area::OldPad}; break;
    case Type::Refinery: kinds = {Area::Wells, Area::Tanks, Area::Drill}; break;
    case Type::CargoDepot: kinds = {Area::OldPad, Area::Tanks, Area::Solar}; break;
    case Type::CommsRelay:
    case Type::Observatory: kinds = {Area::Comms, Area::Power, Area::Solar}; break;
    default: kinds = {Area::Wells, Area::Comms, Area::Drill, Area::OldPad, Area::Solar}; break;
    }
    Random random((static_cast<uint64_t>(seed) << 9) ^ 0xA1C07Eull);
    const int first = random.Int(0, static_cast<int>(plan.valleys.size()) - 1);
    for (int i = 0; i < static_cast<int>(plan.valleys.size()) && !kinds.empty(); ++i)
    {
        SitePlan::Valley& valley = plan.valleys[static_cast<size_t>(i)];
        if (i != first && !random.Chance(0.5f))
        {
            continue;
        }
        const auto pick = kinds.begin() + random.Int(0, static_cast<int>(kinds.size()) - 1);
        const Area area = *pick;
        kinds.erase(pick);
        const OutpostAreas::Size size = OutpostAreas::SizeOf(area);
        const glm::vec2 back = valley.line[valley.line.size() - 2] - valley.end;
        const glm::vec2 towards = std::abs(back.x) > std::abs(back.y) ? glm::vec2(back.x > 0.0f ? 1.0f : -1.0f, 0.0f) : glm::vec2(0.0f, back.y > 0.0f ? 1.0f : -1.0f);
        const glm::vec2 half = std::abs(towards.x) > 0.5f ? glm::vec2(size.deep, size.wide) * 0.5f : glm::vec2(size.wide, size.deep) * 0.5f;
        valley.built = true;
        valley.bowl = std::max(valley.bowl, glm::length(half) + 10.0f);
        valley.way = valley.end + towards * (size.deep * 0.5f + 3.0f);
        SitePlan::Yard yard;
        yard.kind = static_cast<int>(area);
        yard.at = valley.end + towards * (size.deep * 0.5f);
        yard.yaw = glm::degrees(std::atan2(-towards.x, -towards.y));
        yard.seed = Mix(seed, 0xA1C0u + static_cast<uint32_t>(i));
        yard.valley = true;
        plan.yards.push_back(yard);
        plan.levelled.push_back({valley.end.x - half.x, valley.end.y - half.y, valley.end.x + half.x, valley.end.y + half.y});
    }
}
} // namespace

void SitePlan::ClearValleys()
{
    std::erase_if(yards, [](const Yard& yard) { return yard.valley; });
    for (Valley& valley : valleys)
    {
        if (valley.built)
        {
            std::erase_if(levelled, [&](const glm::vec4& r) { return glm::distance((glm::vec2(r) + glm::vec2(r.z, r.w)) * 0.5f, valley.end) < 0.1f; });
            valley.built = false;
        }
    }
}

bool SitePlan::Hull::Adrift(const glm::vec3& point, bool back) const
{
    const auto in = [&](const std::vector<std::pair<glm::vec3, glm::vec3>>& rooms)
    { return std::any_of(rooms.begin(), rooms.end(), [&](const auto& room) { return glm::all(glm::greaterThanEqual(point, room.first)) && glm::all(glm::lessThanEqual(point, room.second)); }); };
    return in(adrift) && !in(held) && !(back && in(restored));
}

namespace
{
// The damaged part of a hull: a few rooms side by side, well back from the way in
std::vector<std::pair<glm::vec3, glm::vec3>> AdriftRooms(const FacilityLayout& building, uint32_t seed, bool dead, const glm::vec3& wayIn)
{
    std::vector<std::pair<glm::vec3, glm::vec3>> rooms;
    Random random((static_cast<uint64_t>(seed) << 16) ^ 0xAD21F7ull);
    if (!dead && random.Unit() > 0.4f)
    {
        return rooms;
    }
    struct Choice
    {
        glm::vec3 low;
        glm::vec3 high;
        float away;
    };
    std::vector<Choice> choices;
    for (const FacilityLayout::Room& room : building.rooms)
    {
        const float floor = building.origin.y + static_cast<float>(room.floor) * FacilityLayout::kStorey;
        const glm::vec3 low{building.origin.x + static_cast<float>(room.min.x) * FacilityLayout::kCell, floor - 0.4f, building.origin.z + static_cast<float>(room.min.y) * FacilityLayout::kCell};
        const glm::vec3 high{building.origin.x + static_cast<float>(room.max.x + 1) * FacilityLayout::kCell, floor + FacilityLayout::kStorey * (room.tall ? 2.0f : 1.0f) - 0.4f,
                             building.origin.z + static_cast<float>(room.max.y + 1) * FacilityLayout::kCell};
        const glm::vec3 middle = (low + high) * 0.5f;
        const float away = glm::distance(glm::vec2(middle.x, middle.z), glm::vec2(wayIn.x, wayIn.z)) + std::abs(static_cast<float>(room.floor)) * 8.0f;
        // Big enough to float across
        if ((high.x - low.x) * (high.z - low.z) >= 30.0f && away > 18.0f)
        {
            choices.push_back({low, high, away});
        }
    }
    if (choices.empty())
    {
        return rooms;
    }
    const Choice first = choices[static_cast<size_t>(random.Int(0, static_cast<int>(choices.size()) - 1))];
    const glm::vec3 from = (first.low + first.high) * 0.5f;
    std::sort(choices.begin(), choices.end(), [&](const Choice& a, const Choice& b)
              { return glm::distance((a.low + a.high) * 0.5f, from) < glm::distance((b.low + b.high) * 0.5f, from); });
    // Never more than a third of it
    const size_t most = std::max<size_t>(building.rooms.size() / 3, 1);
    const size_t count = std::min({static_cast<size_t>(random.Int(dead ? 2 : 1, dead ? 4 : 2)), choices.size(), most});
    for (size_t i = 0; i < count; ++i)
    {
        rooms.emplace_back(choices[i].low, choices[i].high);
    }
    return rooms;
}
} // namespace

namespace
{
// Nothing of a building's in a ship, only what is asked of one
FacilityLayout ShipBuilding(const SitePlan& plan, const glm::vec2& corner, const glm::ivec2& across)
{
    const AdriftPlan& ship = *plan.hull.ship;
    FacilityLayout empty;
    empty.seed = plan.seed;
    empty.width = across.x;
    empty.depth = across.y;
    empty.floors = 1;
    empty.origin = {corner.x, plan.origin.y, corner.y};
    const size_t cells = static_cast<size_t>(empty.width) * static_cast<size_t>(empty.depth);
    empty.cells.assign(cells, FacilityLayout::Cell::Outside);
    empty.roomOf.assign(cells, -1);
    empty.heights.assign(cells, 0);
    empty.outside.hull = true;
    empty.outside.label = "SHIP";
    FacilityLayout::Lamp lamp;
    lamp.circuit = 100;
    empty.lamps.push_back(lamp);
    if (ship.boardRoom >= 0)
    {
        empty.board = {true, plan.hull.World(ship.board), plan.hull.Facing(ship.boardYaw)};
    }
    return empty;
}

// A ship come down on the land, dug in and lying over on the side she is torn open on
struct ShipFallen
{
    SitePlan::Hull hull;     // about its own middle
    glm::vec2 low{0.0f};     // her corners round that, seen from over her
    glm::vec2 high{0.0f};
};

ShipFallen FallenShip(uint32_t seed)
{
    Random random((static_cast<uint64_t>(seed) << 16) ^ 0xC4A54ull);
    ShipFallen fallen;
    SitePlan::Hull& hull = fallen.hull;
    const auto made = std::make_shared<const AdriftPlan>(AdriftPlan::Of(1 + random.Int(0, 3), Mix(seed, 0x57A7u), true));
    hull.ship = made;
    const float yaw = glm::half_pi<float>() * static_cast<float>(random.Int(0, 3)) + glm::radians(random.Range(-9.0f, 9.0f));
    // Down at the bow, the wider of them over less
    const float over = glm::radians(random.Range(4.5f, 7.0f)) * std::min(9.5f / made->high.x, 1.0f);
    const float down = glm::radians(random.Range(0.8f, 2.2f));
    hull.turn = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-down, glm::vec3(1.0f, 0.0f, 0.0f)) *
                glm::angleAxis(-over * made->breach.side, glm::vec3(0.0f, 0.0f, 1.0f));
    fallen.low = glm::vec2(1.0e9f);
    fallen.high = glm::vec2(-1.0e9f);
    for (int k = 0; k < 8; ++k)
    {
        const glm::vec3 corner = hull.turn * glm::vec3((k & 1) != 0 ? made->low.x : made->high.x, (k & 2) != 0 ? made->low.y : made->high.y, (k & 4) != 0 ? made->low.z : made->high.z);
        fallen.low = glm::min(fallen.low, glm::vec2(corner.x, corner.z));
        fallen.high = glm::max(fallen.high, glm::vec2(corner.x, corner.z));
    }
    // The torn side's deck about level with the land
    hull.at.y = std::clamp(0.12f - (hull.turn * made->breach.at).y, 0.35f, 2.0f);
    return fallen;
}

SitePlan::Furrow FurrowOf(const SitePlan::Hull& hull, uint32_t seed)
{
    const float length = 48.0f + static_cast<float>(Mix(seed, 0xF0440u) % 22u);
    const glm::vec3 back = hull.turn * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 stern = hull.World({0.0f, 0.0f, hull.ship->high.z - 5.0f});
    SitePlan::Furrow furrow;
    furrow.from = {stern.x, stern.z};
    furrow.to = furrow.from + glm::normalize(glm::vec2(back.x, back.z)) * length;
    furrow.half = hull.ship->high.x * 0.62f;
    return furrow;
}

// What is left of a station come down on the land, lying as it was built
struct StationFallen
{
    std::shared_ptr<const StationPlan> outside;
    StationInside inside;
};

StationFallen FallenStation(uint32_t seed)
{
    StationFallen fallen;
    for (uint32_t k = 0; k < 60; ++k)
    {
        const uint32_t shape = Mix(seed, 0x5FA11u + k);
        const StationPlan whole = StationPlan::Make(shape);
        fallen.inside = StationInside::Part(whole, shape, 1 + static_cast<int>(shape % 2u));
        const size_t modules = static_cast<size_t>(std::count_if(fallen.inside.round.begin(), fallen.inside.round.end(), [&](int piece)
                                                                 { const std::string& model = whole.pieces[static_cast<size_t>(piece)].model; return model.starts_with("st_hab") || model == "st_drum"; }));
        if (k < 59 && (modules < 3 || fallen.inside.width > 30 || fallen.inside.depth > 28))
        {
            continue;
        }
        StationPlan part;
        const int first = whole.hubs[static_cast<size_t>(whole.front)].piece;
        part.pieces.push_back(whole.pieces[static_cast<size_t>(first)]);
        for (const int piece : fallen.inside.round)
        {
            if (piece == first)
            {
                continue;
            }
            StationPlan::Piece one = whole.pieces[static_cast<size_t>(piece)];
            // Out past the walls of its rooms
            one.scale *= one.model == "st_drum" ? glm::vec3(1.08f, 1.0f, 1.0f) : one.model.starts_with("st_hab") ? glm::vec3(1.12f, 1.0f, 1.0f) : glm::vec3(1.0f);
            if (one.model == "st_drum")
            {
                // Round what joins it to its hub, which its end is too narrow for
                part.pieces.push_back({"st_spine_a", one.at + one.turn * glm::vec3(0.0f, 0.0f, -9.75f), one.turn, {1.2f, 1.0f, 0.26f}});
            }
            part.pieces.push_back(std::move(one));
        }
        fallen.outside = std::make_shared<const StationPlan>(std::move(part));
        break;
    }
    return fallen;
}

// What it tore up, back from the side of it farthest from where everybody lands
SitePlan::Furrow FurrowOf(const glm::vec2& low, const glm::vec2& high, const glm::vec2& pad, uint32_t seed)
{
    const glm::vec2 middle = (low + high) * 0.5f;
    const glm::vec2 half = (high - low) * 0.5f;
    const float lean = glm::radians(static_cast<float>(Mix(seed, 0xF0441u) % 31u) - 15.0f);
    SitePlan::Furrow furrow;
    float best = 0.0f;
    for (const glm::vec2 way : {glm::vec2(0.0f, -1.0f), glm::vec2(1.0f, 0.0f), glm::vec2(-1.0f, 0.0f)})
    {
        const glm::vec2 out{way.x * std::cos(lean) - way.y * std::sin(lean), way.x * std::sin(lean) + way.y * std::cos(lean)};
        const glm::vec2 from = middle + way * half;
        const glm::vec2 to = from + out * (38.0f + static_cast<float>(Mix(seed, 0xF0440u) % 18u));
        const glm::vec2 run = to - from;
        const float away = glm::distance(pad, from + run * glm::clamp(glm::dot(pad - from, run) / glm::dot(run, run), 0.0f, 1.0f));
        if (away > best)
        {
            best = away;
            furrow = {from, to, 9.0f};
        }
    }
    return furrow;
}

// A ship left drifting, the shuttle stopped off her port side with its ramp level with her bay
void LayShip(SitePlan& plan)
{
    Random random((static_cast<uint64_t>(plan.seed) << 16) ^ 0x5419ADull);
    // Longwatch and Atlas the big ones
    const int kind = plan.kind == SitePlan::SiteKind::Freighter ? 3 + random.Int(0, 1) : random.Int(0, 2);
    const auto made = std::make_shared<const AdriftPlan>(AdriftPlan::Of(kind, Mix(plan.seed, 0x57A7u)));
    const AdriftPlan& ship = *made;
    SitePlan::Hull& hull = plan.hull;
    hull.ship = made;
    hull.at = plan.origin + glm::vec3(plan.size * 0.5f, 0.0f, plan.size * 0.5f);
    hull.station = std::make_shared<const StationPlan>(StationPlan::Drifting(made));

    plan.buildings.push_back(ShipBuilding(plan, {hull.at.x + ship.low.x, hull.at.z + ship.low.z},
                                          glm::ivec2(glm::ceil(glm::vec2(ship.high.x - ship.low.x, ship.high.z - ship.low.z) / kCell))));

    constexpr float kOff = 13.0f;
    constexpr float kUnder = 5.0f;
    plan.landing = hull.at + glm::vec3(ship.low.x - kOff, 0.5f - kUnder, 3.0f);
    plan.landingYaw = glm::pi<float>();
    plan.rampFoot.position = plan.landing + glm::vec3(0.0f, -0.5f, 7.4f);
    plan.rampFoot.yaw = glm::pi<float>();

    // No weight anywhere about her but where her own holds, and in the shuttle
    constexpr float kRound = 90.0f;
    hull.adrift.emplace_back(hull.at + ship.low - glm::vec3(kRound + kOff), hull.at + ship.high + glm::vec3(kRound));
    hull.held.emplace_back(plan.ShuttleBase() + glm::vec3(-3.6f, -0.6f, -6.8f), plan.ShuttleBase() + glm::vec3(3.6f, 4.6f, 3.4f));
    std::vector<size_t> rooms;
    for (size_t k = 0; k < ship.rooms.size(); ++k)
    {
        if (!ship.rooms[k].open)
        {
            rooms.push_back(k);
        }
    }
    // One or two of them lost theirs, and in a dead one more
    int lost = SitePlan::Dead(plan.seed) ? random.Int(1, 3) : random.Int(0, 1);
    lost = std::min(lost, static_cast<int>(rooms.size()) / 3);
    for (; lost > 0; --lost)
    {
        const size_t which = static_cast<size_t>(random.Int(0, static_cast<int>(rooms.size()) - 1));
        const AdriftPlan::Room& room = ship.rooms[rooms[which]];
        hull.restored.emplace_back(hull.at + room.low - glm::vec3(0.13f, 0.4f, 0.13f), hull.at + room.high + glm::vec3(0.13f, 0.1f, 0.13f));
        rooms.erase(rooms.begin() + static_cast<std::ptrdiff_t>(which));
    }
    for (const size_t k : rooms)
    {
        const AdriftPlan::Room& room = ship.rooms[k];
        hull.held.emplace_back(hull.at + room.low - glm::vec3(0.13f, 0.4f, 0.13f), hull.at + room.high + glm::vec3(0.13f, 0.1f, 0.13f));
    }
    // Where she is entered
    for (const AdriftPlan::Room& room : ship.rooms)
    {
        if (room.name == "bay")
        {
            hull.dockLow = hull.at + room.low;
            hull.dockHigh = hull.at + room.high;
        }
    }
}
} // namespace

SitePlan SitePlan::GenerateHull(uint32_t seed)
{
    SitePlan plan;
    plan.seed = seed;
    plan.kind = KindOf(seed);
    plan.type = TypeOf(seed, plan.kind);
    plan.sky.sunIntensity = 1.0f;
    plan.sky.fogStart = 4000.0f;
    plan.sky.fogEnd = 8000.0f;
    plan.openEdge = true;
    if (plan.kind != SiteKind::Hulk)
    {
        LayShip(plan);
        return plan;
    }
    // Its dock's hub in the middle of the site's end, the rest of it back from there
    const glm::vec3 middle = plan.origin + glm::vec3(plan.size * 0.5f, 0.0f, plan.size * 0.5f + 60.0f);
    const uint32_t shape = Mix(seed, 0x57A7u);
    plan.hull.station = std::make_shared<const StationPlan>(StationPlan::Make(shape));
    const StationPlan& station = *plan.hull.station;
    const glm::vec3 front = station.hubs[static_cast<size_t>(station.front)].at;
    plan.hull.at = middle - front;
    StationInside inside = StationInside::Of(station, Mix(seed, 0x1251u));
    plan.hull.round = std::move(inside.round);

    FacilityLayout::Options options;
    options.frame = inside.frame;
    options.width = inside.width;
    options.depth = inside.depth;
    options.exits = 1;
    options.exitSide = 3;
    options.basements = 0;
    options.program = ProgramOf(plan.type);
    options.origin = plan.hull.at + glm::vec3(inside.corner.x, 0.0f, inside.corner.y);
    FacilityLayout building = FacilityLayout::Generate(Mix(seed, 1u), options);
    building.outside = FacilityLayout::Outside{};
    building.outside.hull = true;
    building.outside.surface = "ship_panel";
    building.outside.cladding = {0.2f, 0.205f, 0.212f};
    building.outside.windows = FacilityLayout::Outside::Windows::None;
    building.outside.label = "BLOCK A";
    // Left behind, never burnt out
    Neglect(building, seed, 0);
    if (building.condition == FacilityLayout::Condition::Burnt)
    {
        building.condition = FacilityLayout::Condition::Abandoned;
    }
    for (FacilityLayout::Lamp& lamp : building.lamps)
    {
        lamp.circuit += 100;
    }
    plan.buildings.push_back(std::move(building));

    // The hangar's deck, and the shuttle on it, in nose first with its ramp to the gate
    const StationPlan::Piece& dock = station.pieces[static_cast<size_t>(station.dockPiece)];
    const glm::vec3 deck = plan.hull.at + dock.at;
    plan.hull.dockLow = deck + glm::vec3(-17.0f, 0.0f, -22.0f);
    plan.hull.dockHigh = deck + glm::vec3(17.0f, 14.0f, 22.0f);
    plan.landing = deck + glm::vec3(0.0f, 0.5f, 1.0f);
    plan.landingYaw = glm::pi<float>();
    plan.rampFoot.position = deck + glm::vec3(0.0f, 0.0f, 8.4f);
    plan.rampFoot.yaw = glm::pi<float>();
    plan.hull.adrift = AdriftRooms(plan.buildings.front(), seed, Dead(seed), plan.rampFoot.position);
    plan.hull.restored = plan.hull.adrift;
    // Their lamps going with them
    FacilityLayout& broken = plan.buildings.front();
    for (size_t i = 0; i < broken.lamps.size(); ++i)
    {
        FacilityLayout::Lamp& lamp = broken.lamps[i];
        const glm::vec3 at = broken.origin + glm::vec3(lamp.at.x * FacilityLayout::kCell, (static_cast<float>(lamp.floor) + 0.5f) * FacilityLayout::kStorey, lamp.at.y * FacilityLayout::kCell);
        if (lamp.mood == FacilityLayout::LampMood::Steady && plan.hull.Adrift(at))
        {
            lamp.mood = i % 3 == 0 ? FacilityLayout::LampMood::Dead : i % 3 == 1 ? FacilityLayout::LampMood::Failing : FacilityLayout::LampMood::Flicker;
        }
    }
    return plan;
}

SitePlan SitePlan::Generate(uint32_t seed, bool submerged)
{
    if (InSpace(KindOf(seed)))
    {
        return GenerateHull(seed);
    }
    SitePlan plan;
    plan.seed = seed;
    plan.submerged = submerged;
    plan.kind = KindOf(seed);
    plan.type = TypeOf(seed, plan.kind);
    const SiteKind kind = plan.kind;
    Random random((static_cast<uint64_t>(seed) << 16) ^ 0x517E5EEDull);
    const float S = plan.size;
    const glm::vec3 O = plan.origin;
    const auto world = [&](float u, float v) { return glm::vec3(O.x + u, O.y, O.z + v); };
    const auto flat = [](const glm::vec3& p) { return glm::vec2(p.x, p.z); };

    plan.sky = kSkies[random.Int(0, static_cast<int>(std::size(kSkies)) - 1)];

    // Where the craft sets down
    const float landAngle = random.Range(0.0f, 6.2831853f);
    const float landOut = random.Range(22.0f, 40.0f);
    const glm::vec2 landingLocal = glm::vec2(S * 0.5f) + glm::vec2(std::cos(landAngle), std::sin(landAngle)) * landOut;
    constexpr float kPadHalf = 7.0f;
    constexpr float kPadTop = 0.1f;
    plan.landing = world(landingLocal.x, landingLocal.y) + glm::vec3(0.0f, kPadTop + 0.5f, 0.0f);
    const glm::vec2 toCentre = glm::vec2(S * 0.5f) - landingLocal;
    plan.landingYaw = std::atan2(toCentre.x, -toCentre.y);

    // The buildings
    const bool underground = !submerged && Underground(seed);
    const bool caverned = !submerged && Caverned(seed);
    if (caverned)
    {
        plan.cavern.Plan(Mix(seed, 0xCA4E12u), glm::vec2(O.x, O.z) + glm::vec2(S * 0.5f), S * 0.5f, glm::vec2(plan.landing.x, plan.landing.z), O.y);
    }
    const Grounds grounds = GroundsOf(plan.type, kind, underground, random.Unit());
    const int count = grounds.count;
    // At a wreck, a ship come down there
    const bool down = kind == SiteKind::Wreck && !submerged;
    // Or part of a station
    const bool stationed = down && Mix(seed, 0x57A71u) % 100u < 40u;
    const StationFallen part = stationed ? FallenStation(seed) : StationFallen{};
    const bool crashed = down && !stationed;
    const ShipFallen fallen = crashed ? FallenShip(seed) : ShipFallen{};
    // The side of the first its row of halls is off, or where round it they start
    const int rowSide = random.Int(0, 3);
    const float roundFrom = random.Range(0.0f, 6.2831853f);
    std::vector<std::pair<glm::vec2, glm::vec2>> taken; // footprints, local
    // How each was asked for and its seed
    std::vector<std::pair<FacilityLayout::Options, uint32_t>> planned;
    const auto finish = [&](size_t index)
    {
        FacilityLayout& building = plan.buildings[index];
        building.outside = OutsideOf(plan.type, seed, static_cast<int>(index));
        Neglect(building, seed, static_cast<int>(index));
        building.outside.label = std::string("BLOCK ") + static_cast<char>('A' + static_cast<int>(index % 26));
        for (FacilityLayout::Lamp& lamp : building.lamps)
        {
            lamp.circuit += 100 * static_cast<int>(index + 1);
        }
    };
    for (int b = 0; b < count; ++b)
    {
        glm::ivec2 cells{0};
        glm::vec2 corner{0.0f};
        bool placed = false;
        for (int attempt = 0; attempt < 400 && !placed; ++attempt)
        {
            const int shrink = attempt / 100; // smaller if nothing fits
            const glm::ivec2 across = b == 0 ? grounds.first : grounds.rest;
            cells = glm::max(glm::ivec2(random.Int(across.x, across.y), random.Int(across.x, across.y)) - glm::ivec2(shrink * 2), glm::ivec2(10));
            // Their own way first, anywhere there is room after
            const bool own = b > 0 && attempt < 200 && !taken.empty();
            if (own && grounds.way == Grounds::Way::Row)
            {
                // Long halls, their ends to the first
                const int length = random.Int(20, 24) - shrink * 3;
                cells = rowSide < 2 ? glm::ivec2(length, 12) : glm::ivec2(12, length);
            }
            if (stationed)
            {
                cells = {part.inside.width, part.inside.depth};
            }
            if (crashed)
            {
                cells = glm::ivec2(glm::ceil((fallen.high - fallen.low) / kCell)) + glm::ivec2(1);
            }
            const glm::vec2 extent = glm::vec2(cells) * kCell;
            glm::vec2 want{random.Range(32.0f, S - 32.0f - extent.x), random.Range(32.0f, S - 32.0f - extent.y)};
            if (own)
            {
                const auto& [low, high] = taken.front();
                const glm::vec2 middle = (low + high) * 0.5f;
                const glm::vec2 half = (high - low) * 0.5f + extent * 0.5f + glm::vec2(grounds.gap + 2.0f);
                if (grounds.way == Grounds::Way::Close)
                {
                    // Against one of its sides, somewhere along it
                    const int side = random.Int(0, 3);
                    const float along = random.Range(-0.8f, 0.8f);
                    const float out = random.Range(0.0f, 9.0f);
                    want = middle + (side < 2 ? glm::vec2((side == 0 ? -1.0f : 1.0f) * (half.x + out), along * half.y) : glm::vec2(along * half.x, (side == 2 ? -1.0f : 1.0f) * (half.y + out)));
                }
                else if (grounds.way == Grounds::Way::Row)
                {
                    const int side = (rowSide + attempt / 20) % 4;
                    const float pitch = 12.0f * kCell + grounds.gap + 2.0f;
                    const float along = (static_cast<float>(b - 1) - static_cast<float>(count - 2) * 0.5f) * pitch + random.Range(-1.0f, 1.0f) * static_cast<float>(attempt % 20) * 1.5f;
                    cells = side < 2 ? glm::ivec2(std::max(cells.x, cells.y), 12) : glm::ivec2(12, std::max(cells.x, cells.y));
                    const glm::vec2 size = glm::vec2(cells) * kCell;
                    const glm::vec2 clear = (high - low) * 0.5f + size * 0.5f + glm::vec2(grounds.gap + 2.0f);
                    want = middle + (side < 2 ? glm::vec2((side == 0 ? -1.0f : 1.0f) * clear.x, along) : glm::vec2(along, (side == 2 ? -1.0f : 1.0f) * clear.y));
                }
                else if (grounds.way == Grounds::Way::Round)
                {
                    const float angle = roundFrom + 6.2831853f * static_cast<float>(b - 1) / static_cast<float>(count - 1) + random.Range(-1.0f, 1.0f) * 0.02f * static_cast<float>(attempt % 100);
                    const glm::vec2 way{std::cos(angle), std::sin(angle)};
                    // Out along it till clear of the first
                    const float reach = std::min(half.x / std::max(std::abs(way.x), 1.0e-3f), half.y / std::max(std::abs(way.y), 1.0e-3f));
                    want = middle + way * (reach + 0.08f * static_cast<float>(attempt));
                }
                if (grounds.way != Grounds::Way::Loose)
                {
                    want -= glm::vec2(cells) * kCell * 0.5f;
                }
            }
            else if (b == 0 && grounds.way == Grounds::Way::Round && attempt < 200)
            {
                // Room all round it
                want = glm::vec2(S * 0.5f) - extent * 0.5f + glm::vec2(random.Range(-46.0f, 46.0f), random.Range(-46.0f, 46.0f));
            }
            corner = glm::round(want / kCell) * kCell;
            if (corner.x < 32.0f || corner.y < 32.0f || corner.x > S - 32.0f - static_cast<float>(cells.x) * kCell || corner.y > S - 32.0f - static_cast<float>(cells.y) * kCell)
            {
                continue;
            }
            if (DistanceTo(landingLocal, corner, corner + glm::vec2(cells) * kCell) < 46.0f)
            {
                continue;
            }
            if (crashed)
            {
                // Not over where everybody lands
                Hull lies = fallen.hull;
                lies.at = world(corner.x - fallen.low.x, corner.y - fallen.low.y) + glm::vec3(0.0f, fallen.hull.at.y, 0.0f);
                const Furrow furrow = FurrowOf(lies, seed);
                const glm::vec2 run = furrow.to - furrow.from;
                const glm::vec2 pad = flat(plan.landing);
                const float t = glm::clamp(glm::dot(pad - furrow.from, run) / glm::dot(run, run), 0.0f, 1.0f);
                if (glm::distance(pad, furrow.from + run * t) < furrow.half + 26.0f)
                {
                    continue;
                }
                plan.hull = lies;
                plan.furrow = furrow;
            }
            placed = true;
            for (const auto& [min, max] : taken)
            {
                const glm::vec2 gapMin = min - glm::vec2(grounds.gap);
                const glm::vec2 gapMax = max + glm::vec2(grounds.gap);
                const glm::vec2 end = corner + glm::vec2(cells) * kCell;
                if (corner.x < gapMax.x && end.x > gapMin.x && corner.y < gapMax.y && end.y > gapMin.y)
                {
                    placed = false;
                    break;
                }
            }
        }
        if (!placed)
        {
            continue;
        }
        const glm::vec2 extent = glm::vec2(cells) * kCell;
        taken.push_back({corner, corner + extent});
        if (crashed)
        {
            plan.hull.dockLow = plan.hull.dockHigh = plan.hull.World(plan.hull.ship->breach.at);
            plan.buildings.push_back(ShipBuilding(plan, glm::vec2(O.x, O.z) + corner, cells));
            continue;
        }

        if (stationed)
        {
            const glm::vec2 at = glm::vec2(O.x, O.z) + corner;
            plan.hull.station = part.outside;
            plan.hull.at = glm::vec3(at.x - part.inside.corner.x, O.y, at.y - part.inside.corner.y);
            plan.furrow = FurrowOf(at, at + extent, flat(plan.landing), seed);
            FacilityLayout::Options options;
            options.frame = part.inside.frame;
            options.width = cells.x;
            options.depth = cells.y;
            options.exits = 1;
            options.exitSide = 3;
            options.basements = 0;
            options.origin = world(corner.x, corner.y);
            FacilityLayout building = FacilityLayout::Generate(Mix(seed, 1u), options);
            building.exits.front().torn = true;
            building.outside = FacilityLayout::Outside{};
            building.outside.hull = true;
            building.outside.surface = "ship_panel";
            building.outside.cladding = {0.055f, 0.055f, 0.058f};
            building.outside.windows = FacilityLayout::Outside::Windows::None;
            building.outside.label = "BLOCK A";
            Neglect(building, seed, 0);
            building.condition = building.condition == FacilityLayout::Condition::Burnt ? FacilityLayout::Condition::Burnt : FacilityLayout::Condition::Abandoned;
            for (FacilityLayout::Lamp& lamp : building.lamps)
            {
                lamp.circuit += 100;
            }
            plan.hull.dockLow = plan.hull.dockHigh = ExitPoint(building, building.exits.front(), 0.0f);
            plan.buildings.push_back(std::move(building));
            continue;
        }

        // Its first way out faces the landing
        const glm::vec2 toLanding = landingLocal - (corner + extent * 0.5f);
        FacilityLayout::Options options;
        options.width = cells.x;
        options.depth = cells.y;
        options.minFloors = b == 0 ? grounds.firstFloors.x : 1;
        options.maxFloors = b == 0 ? grounds.firstFloors.y : grounds.restFloors;
        options.exits = b == 0 ? 3 : random.Int(1, 2);
        options.exitSide = std::abs(toLanding.x) > std::abs(toLanding.y) ? (toLanding.x < 0.0f ? 0 : 1) : (toLanding.y < 0.0f ? 2 : 3);
        options.origin = world(corner.x, corner.y);
        options.massing = MassingOf(plan.type, seed, static_cast<int>(plan.buildings.size()));
        options.program = ProgramOf(plan.type);
        // Basements under some
        {
            const uint32_t deep = Mix(seed, 0xBA5E0u + static_cast<uint32_t>(b)) % 100u;
            options.basements = b == 0 ? (deep < 15u ? 2 : deep < 60u ? 1 : 0) : (deep < 30u ? 1 : 0);
        }
        if (underground)
        {
            options.massing = FacilityLayout::Massing::Buried;
            options.sunken = true;
            options.exits = b == 0 ? 2 : 1;
            options.basements = b == 0 ? 3 : 2;
            options.cave = b == 0 && (plan.type == FacilityType::Mining || Mix(seed, 0xCA7Eu) % 100u < 30u);
        }
        else if (b == 0)
        {
            const uint32_t bunker = Mix(seed, 0xB0B0u) % 100u;
            const uint32_t chance = plan.type == FacilityType::Mining         ? 35u
                                    : plan.type == FacilityType::CommsRelay   ? 25u
                                    : plan.type == FacilityType::ResearchLab  ? 20u
                                    : plan.type == FacilityType::Habitat      ? 14u
                                    : plan.type == FacilityType::CargoDepot   ? 12u
                                    : plan.type == FacilityType::Observatory  ? 8u
                                    : plan.type == FacilityType::Refinery     ? 8u
                                                                              : 5u;
            const uint32_t caving = Mix(seed, 0xCA7Eu) % 100u;
            if (bunker < chance)
            {
                options.massing = FacilityLayout::Massing::Buried;
                options.minFloors = 1;
                options.maxFloors = 1;
                options.basements = 2 + static_cast<int>(bunker % 2u);
                // A mine always goes on into the rock
                options.cave = plan.type == FacilityType::Mining || caving < 30u;
            }
            // A main building with basements, now and then
            else if (options.basements > 0 && (plan.type == FacilityType::Mining || caving < 12u))
            {
                options.cave = true;
            }
        }
        {
            const FacilityLayout::Condition condition = ConditionOf(seed, static_cast<int>(plan.buildings.size()));
            options.ruined = !plan.buildings.empty() && options.massing != FacilityLayout::Massing::Buried &&
                             (condition == FacilityLayout::Condition::Abandoned || condition == FacilityLayout::Condition::Burnt) &&
                             Mix(seed, 0x2F11u + static_cast<uint32_t>(b)) % 100u < 50u;
        }
        options.cave = options.cave && !caverned;
        // On the sea's floor
        if (submerged)
        {
            // About half of them come into by a lockout instead
            options.exits = Mix(seed, 0x10C0u + static_cast<uint32_t>(b)) % 100u < 55u ? 1 : 0;
            options.moonPool = options.exits == 0;
            // One come into by a lockout, a way out more
            options.exits += options.exits;
            options.program = FacilityLayout::Program::Subsea;
            options.basements = 0;
            options.massing = options.massing == FacilityLayout::Massing::Buried ? FacilityLayout::Massing::Block : options.massing;
            const int room = StoreysUnder(SiteTerrain::SeabedDepth(seed));
            options.maxFloors = std::clamp(options.maxFloors, 1, room);
            options.minFloors = std::clamp(options.minFloors, 1, options.maxFloors);
            options.cave = false;
            // Half fallen in, on the sea's floor, only one wrecked
            const FacilityLayout::Condition condition = ConditionOf(seed, static_cast<int>(plan.buildings.size()));
            options.ruined = !plan.buildings.empty() && (condition == FacilityLayout::Condition::Abandoned || condition == FacilityLayout::Condition::Burnt) &&
                             Mix(seed, 0xF100Fu + static_cast<uint32_t>(b)) % 100u < 40u;
        }
        plan.buildings.push_back(FacilityLayout::Generate(Mix(seed, static_cast<uint32_t>(b) + 1u), options));
        planned.push_back({options, Mix(seed, static_cast<uint32_t>(b) + 1u)});
        finish(plan.buildings.size() - 1);
    }

    // The pillars that hold the cave's roof up, clear of everything built
    if (caverned)
    {
        Random stone(Mix(seed, 0xCA4E77u));
        const auto rect = [&](const FacilityLayout& building, float margin, const glm::vec2& at)
        {
            glm::vec2 min;
            glm::vec2 max;
            Footprint(building, margin, min, max);
            return at.x > min.x && at.x < max.x && at.y > min.y && at.y < max.y;
        };
        for (int attempt = 0; attempt < 700 && plan.cavern.Pillars().size() < 30; ++attempt)
        {
            // The great ones first, then what stands up from the floor under the drips
            const bool great = attempt < 200 && plan.cavern.Pillars().size() < 7;
            if (attempt < 200 && !great)
            {
                continue;
            }
            const glm::vec2 at = glm::vec2(O.x, O.z) + glm::vec2(stone.Range(10.0f, S - 10.0f), stone.Range(10.0f, S - 10.0f));
            const float radius = great ? stone.Range(3.4f, 6.5f) : stone.Range(1.6f, 3.6f);
            const float wall = plan.cavern.Wall(at.x, at.y);
            bool fits = wall < (great ? -22.0f : -8.0f) && wall > -90.0f && glm::distance(at, flat(plan.landing)) > (great ? 46.0f : 34.0f);
            for (size_t b = 0; b < plan.buildings.size() && fits; ++b)
            {
                fits = !rect(plan.buildings[b], radius + (great ? 13.0f : 7.0f), at);
                // Nor on the way from the landing to its doors
                for (const FacilityLayout::Exit& exit : plan.buildings[b].exits)
                {
                    const glm::vec2 door = flat(ExitPoint(plan.buildings[b], exit, 3.0f));
                    const glm::vec2 way = door - flat(plan.landing);
                    const float t = glm::clamp(glm::dot(at - flat(plan.landing), way) / std::max(glm::dot(way, way), 1.0e-3f), 0.0f, 1.0f);
                    fits = fits && glm::distance(at, flat(plan.landing) + way * t) > radius + (great ? 10.0f : 4.0f);
                }
            }
            for (const SiteCavern::Pillar& other : plan.cavern.Pillars())
            {
                fits = fits && glm::distance(at, other.at) > (great ? 55.0f : other.radius + radius + 2.5f);
            }
            if (fits)
            {
                plan.cavern.AddPillar({at, radius, great ? 0.0f : radius * stone.Range(1.7f, 3.2f)});
            }
        }
    }

    // Now and then the main building joined to a neighbour under the ground
    if (!submerged && kind != SiteKind::Wreck && plan.buildings.size() >= 2 &&
        (underground || Mix(seed, 0x7E44E1u) % 100u < (plan.type == FacilityType::ResearchLab ? 45u : 18u)))
    {
        const auto middle = [](const FacilityLayout& building)
        { return glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * (kCell * 0.5f); };
        const auto gridOf = [&](const FacilityLayout& building, glm::ivec2 cell)
        { return glm::ivec2(glm::round((glm::vec2(building.origin.x, building.origin.z) - glm::vec2(O.x, O.z)) / kCell)) + cell; };
        const auto outOf = [](int side) { return side == 0 ? glm::ivec2(-1, 0) : side == 1 ? glm::ivec2(1, 0) : side == 2 ? glm::ivec2(0, -1) : glm::ivec2(0, 1); };
        std::vector<size_t> others;
        for (size_t i = 1; i < plan.buildings.size(); ++i)
        {
            others.push_back(i);
        }
        std::sort(others.begin(), others.end(), [&](size_t p, size_t q)
                  { return glm::distance(middle(plan.buildings[p]), middle(plan.buildings[0])) < glm::distance(middle(plan.buildings[q]), middle(plan.buildings[0])); });
        for (const size_t other : others)
        {
            const glm::vec2 apart = middle(plan.buildings[other]) - middle(plan.buildings[0]);
            const int side = std::abs(apart.x) >= std::abs(apart.y) ? (apart.x > 0.0f ? 1 : 0) : (apart.y > 0.0f ? 3 : 2);
            FacilityLayout::Options here = planned[0].first;
            FacilityLayout::Options there = planned[other].first;
            here.basements = std::max(here.basements, 1);
            there.basements = std::max(there.basements, 1);
            here.tunnelSide = side;
            there.tunnelSide = side ^ 1;
            FacilityLayout first = FacilityLayout::Generate(planned[0].second, here);
            FacilityLayout second = FacilityLayout::Generate(planned[other].second, there);
            if (first.tunnels.empty() || second.tunnels.empty())
            {
                continue;
            }
            // Out of the one, along half way, across, and on in to the other
            const glm::ivec2 from = gridOf(first, first.tunnels.front().cell) + outOf(side);
            const glm::ivec2 to = gridOf(second, second.tunnels.front().cell) + outOf(side ^ 1);
            const bool alongX = side < 2;
            const int turn = alongX ? (from.x + to.x) / 2 : (from.y + to.y) / 2;
            std::vector<glm::ivec2> cells{from};
            const auto step = [&](glm::ivec2 target)
            {
                while (cells.back() != target && cells.size() < 200)
                {
                    const glm::ivec2 d = target - cells.back();
                    cells.push_back(cells.back() + (d.x != 0 ? glm::ivec2(d.x > 0 ? 1 : -1, 0) : glm::ivec2(0, d.y > 0 ? 1 : -1)));
                }
            };
            step(alongX ? glm::ivec2(turn, from.y) : glm::ivec2(from.x, turn));
            step(alongX ? glm::ivec2(turn, to.y) : glm::ivec2(to.x, turn));
            step(to);
            // Under nothing built, on the site
            bool fits = cells.size() < 60 && (alongX ? (to.x - from.x) * (side == 1 ? 1 : -1) > 0 : (to.y - from.y) * (side == 3 ? 1 : -1) > 0);
            const int across = static_cast<int>(S / kCell);
            for (const glm::ivec2 cell : cells)
            {
                fits = fits && cell.x > 2 && cell.y > 2 && cell.x < across - 3 && cell.y < across - 3;
                // Nor under where everybody lands
                fits = fits && glm::distance((glm::vec2(cell) + glm::vec2(0.5f)) * kCell, landingLocal) > 15.0f + kPadHalf + kCell;
                for (size_t i = 0; i < plan.buildings.size() && fits; ++i)
                {
                    const FacilityLayout& building = i == 0 ? first : i == other ? second : plan.buildings[i];
                    const glm::ivec2 local = cell - gridOf(building, glm::ivec2(0));
                    fits = building.Height(local.x, local.y) == 0;
                }
            }
            // Beside no building's wall but at its own two doorways
            const glm::ivec2 doorHere = gridOf(first, first.tunnels.front().cell);
            const glm::ivec2 doorThere = gridOf(second, second.tunnels.front().cell);
            for (const glm::ivec2 cell : cells)
            {
                const bool end = cell == from || cell == to;
                for (const glm::ivec2 n : {cell + glm::ivec2(1, 0), cell - glm::ivec2(1, 0), cell + glm::ivec2(0, 1), cell - glm::ivec2(0, 1), cell + glm::ivec2(1, 1),
                                           cell + glm::ivec2(1, -1), cell + glm::ivec2(-1, 1), cell - glm::ivec2(1, 1)})
                {
                    const glm::ivec2 door = cell == from ? doorHere : doorThere;
                    if (end && (n == door || (n - cell).x * (door - cell).x + (n - cell).y * (door - cell).y > 0))
                    {
                        continue;
                    }
                    for (size_t i = 0; i < plan.buildings.size() && fits; ++i)
                    {
                        const FacilityLayout& building = i == 0 ? first : i == other ? second : plan.buildings[i];
                        const glm::ivec2 local = n - gridOf(building, glm::ivec2(0));
                        fits = building.Height(local.x, local.y) == 0;
                    }
                }
            }
            if (!fits)
            {
                continue;
            }
            plan.buildings[0] = std::move(first);
            plan.buildings[other] = std::move(second);
            planned[0].first = here;
            planned[other].first = there;
            finish(0);
            finish(other);
            Tunnel tunnel;
            tunnel.from = 0;
            tunnel.to = static_cast<int>(other);
            tunnel.floor = plan.buildings[0].GroundLevel() - FacilityLayout::kStorey;
            tunnel.cells = std::move(cells);
            // The ground over it level
            for (const glm::ivec2 cell : tunnel.cells)
            {
                const glm::vec2 lo = glm::vec2(O.x, O.z) + glm::vec2(cell) * kCell;
                plan.levelled.push_back({lo.x, lo.y, lo.x + kCell, lo.y + kCell});
            }
            plan.tunnels.push_back(std::move(tunnel));
            break;
        }
    }

    // Caves come into from under a building (FacilityLayout::caves)
    for (size_t b = 0; b < plan.buildings.size(); ++b)
    {
        for (const FacilityLayout::Exit& mouth : plan.buildings[b].caves)
        {
            plan.caves.push_back(PlanCave(plan, static_cast<int>(b), mouth, Mix(seed, 0xCA7E5u + static_cast<uint32_t>(b))));
        }
    }
    // Now and then another building or two joined to a cave
    for (SitePlan::Cave& cave : plan.caves)
    {
        const glm::vec2 into{cave.mouth.x + cave.out.x * 20.0f, cave.mouth.z + cave.out.z * 20.0f};
        std::vector<size_t> others;
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            if (static_cast<int>(b) != cave.building && plan.buildings[b].caves.empty() && plan.buildings[b].tunnels.empty() && !plan.buildings[b].ruin.Has() &&
                b < planned.size())
            {
                others.push_back(b);
            }
        }
        const auto middle = [](const FacilityLayout& building)
        { return glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * (kCell * 0.5f); };
        std::sort(others.begin(), others.end(), [&](size_t p, size_t q)
                  { return glm::distance(middle(plan.buildings[p]), into) < glm::distance(middle(plan.buildings[q]), into); });
        int joined = 0;
        for (const size_t other : others)
        {
            if (joined == 2 || Mix(seed, 0x701E5u + static_cast<uint32_t>(other)) % 100u >= 60u)
            {
                continue;
            }
            // Its side facing the cave's middle
            const glm::vec3 centre = (cave.min + cave.max) * 0.5f;
            const glm::vec2 apart = glm::vec2(centre.x, centre.z) - middle(plan.buildings[other]);
            FacilityLayout::Options options = planned[other].first;
            options.basements = std::max(options.basements, 2);
            options.cave = true;
            options.caveSide = std::abs(apart.x) >= std::abs(apart.y) ? (apart.x > 0.0f ? 1 : 0) : (apart.y > 0.0f ? 3 : 2);
            FacilityLayout relaid = FacilityLayout::Generate(planned[other].second, options);
            if (relaid.caves.empty())
            {
                continue;
            }
            // Deeper now
            bool under = false;
            for (const SitePlan::Cave& each : plan.caves)
            {
                for (const SitePlan::Cave::Passage& passage : each.passages)
                {
                    glm::vec2 min;
                    glm::vec2 max;
                    SitePlan::Footprint(relaid, passage.radius + 3.0f, min, max);
                    for (const glm::vec3& at : {passage.a, passage.b, (passage.a + passage.b) * 0.5f})
                    {
                        under = under || (at.x > min.x && at.x < max.x && at.z > min.y && at.z < max.y && at.y > relaid.origin.y - passage.radius - 2.0f);
                    }
                }
            }
            if (under)
            {
                continue;
            }
            FacilityLayout was = std::move(plan.buildings[other]);
            plan.buildings[other] = std::move(relaid);
            const SitePlan::Cave kept = cave;
            if (!JoinCave(cave, plan, static_cast<int>(other), plan.buildings[other].caves.front(), Mix(seed, 0x701E6u + static_cast<uint32_t>(other))))
            {
                plan.buildings[other] = std::move(was);
                cave = kept;
                continue;
            }
            planned[other].first = options;
            finish(other);
            ++joined;
        }
    }

    {
        const glm::vec2 into{std::sin(plan.landingYaw), -std::cos(plan.landingYaw)};
        plan.rampFoot.position = world(landingLocal.x + into.x * 11.0f, landingLocal.y + into.y * 11.0f);
        plan.rampFoot.yaw = plan.landingYaw;
    }

    // The pad, turned the way the ramp comes down (SitePads)
    plan.pad = SitePads::Plan(Mix(seed, 0x9AD00u), [&](const glm::vec2& at, float radius) { return !plan.InBuilding(plan.OffPad(at), radius + 2.5f); });
    const float padReach = std::max(plan.pad.half.x, plan.pad.half.y);
    plan.blocks.push_back({Kind::Pad, world(landingLocal.x, landingLocal.y) + glm::vec3(0.0f, (kPadTop - 0.02f) * 0.5f, 0.0f),
                           {plan.pad.half.x * 2.0f, kPadTop + 0.02f, plan.pad.half.y * 2.0f}, std::atan2(plan.PadWay().x, plan.PadWay().y)});
    for (const glm::vec2 corner : {glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
    {
        // Off each corner, and past whatever is built on to the pad there
        glm::vec2 on = corner * (plan.pad.half + glm::vec2(1.5f));
        for (int k = 0; k < 12 && plan.pad.Covers(on, 1.0f); ++k)
        {
            on.y += corner.y * 1.0f;
        }
        const glm::vec2 at = plan.OffPad(on);
        const glm::vec2 in = glm::normalize(flat(plan.landing) - at);
        SitePlan::Lamp lamp;
        lamp.kind = LampKind::Pole;
        lamp.position = glm::vec3(at.x, plan.landing.y - kPadTop - 0.5f + 6.0f, at.y);
        lamp.direction = glm::normalize(glm::vec3(in.x * 0.5f, -1.0f, in.y * 0.5f));
        lamp.range = 18.0f;
        lamp.mood = PickMood(random, 0.85f);
        plan.lamps.push_back(lamp);
    }

    for (const FacilityLayout& building : plan.buildings)
    {
        for (const FacilityLayout::Exit& exit : building.exits)
        {
            if (exit.torn)
            {
                continue;
            }
            SitePlan::Lamp lamp;
            lamp.kind = LampKind::Flood;
            const glm::vec2 out = Outward(exit.side);
            // Under its canopy, where it has one
            lamp.position = ExitPoint(building, exit, 0.75f) + glm::vec3(0.0f, exit.bay ? 3.4f : building.outside.canopies ? 2.7f : 3.1f, 0.0f);
            lamp.direction = glm::normalize(glm::vec3(out.x * 0.7f, -1.0f, out.y * 0.7f));
            lamp.range = 15.0f;
            lamp.mood = PickMood(random, 0.8f);
            plan.lamps.push_back(lamp);
        }
    }

    // The way in, marked one way for the whole site
    {
        Random way(Mix(seed, 0x3A71u));
        const float pick = way.Unit();
        plan.wayIn = pick < 0.3f ? WayIn::LitEntrance : pick < 0.55f ? WayIn::Signposts : pick < 0.8f ? WayIn::Path : WayIn::Beacon;
        // Well clear of a lamp's post, which stands back from under its head (SiteMap)
        const auto offLamps = [&](const glm::vec2& at)
        {
            return std::none_of(plan.lamps.begin(), plan.lamps.end(),
                                [&](const SitePlan::Lamp& lamp)
                                {
                                    const glm::vec2 back = -flat(lamp.direction);
                                    const glm::vec2 foot = flat(lamp.position) + (glm::length(back) > 0.05f ? glm::normalize(back) * 0.9f : glm::vec2(0.0f));
                                    return glm::distance(flat(lamp.position), at) < 1.6f || (lamp.kind == LampKind::Pole && glm::distance(foot, at) < 2.0f);
                                });
        };
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            FacilityLayout& building = plan.buildings[b];
            if (building.exits.empty() || building.exits.front().torn)
            {
                continue;
            }
            // Its name on a board of its own by its main door
            {
                const glm::vec2 out = Outward(building.exits.front().side);
                const glm::vec2 door = flat(ExitPoint(building, building.exits.front(), 2.4f));
                for (const float side : {3.2f, -3.2f, 4.6f, -4.6f})
                {
                    const glm::vec2 at = door + glm::vec2(-out.y, out.x) * side;
                    if (offLamps(at) && !plan.InBuilding(at, 1.2f) && !plan.pad.Covers(at - flat(plan.landing), 1.5f))
                    {
                        plan.signposts.push_back({glm::vec3(at.x, O.y, at.y), std::atan2(-out.x, -out.y), building.outside.label});
                        break;
                    }
                }
            }
            const glm::vec2 from = flat(plan.landing);
            const glm::vec2 to = flat(ExitPoint(building, building.exits.front(), 3.0f));
            const float length = glm::length(to - from);
            const glm::vec2 dir = (to - from) / std::max(length, 1.0e-3f);
            const glm::vec2 across{-dir.y, dir.x};
            if (plan.wayIn == WayIn::Signposts)
            {
                // One, beside the way just off the pad's edge, saying where it goes
                for (const glm::vec2 place : {glm::vec2(4.0f, 2.8f), glm::vec2(4.0f, -2.8f), glm::vec2(7.0f, 2.8f), glm::vec2(7.0f, -2.8f)})
                {
                    const glm::vec2 at = from + dir * (padReach + place.x) + across * place.y;
                    if (length > padReach + 14.0f && !plan.InBuilding(at, 2.0f) && offLamps(at))
                    {
                        plan.signposts.push_back({glm::vec3(at.x, O.y, at.y), std::atan2(dir.x, dir.y), building.outside.label});
                        break;
                    }
                }
            }
            else if (plan.wayIn == WayIn::Path)
            {
                // Worn in the ground from the pad's edge to the door
                std::vector<glm::vec2> path;
                const auto lay = [&]
                {
                    if (path.size() >= 2)
                    {
                        plan.paths.push_back(path);
                    }
                    path.clear();
                };
                for (float d = padReach + 1.0f; d < length; d += 1.5f)
                {
                    const glm::vec2 at = from + dir * d;
                    const bool over = std::any_of(plan.buildings.begin(), plan.buildings.end(), [&](const FacilityLayout& other)
                    {
                        const glm::vec2 cell = (at - glm::vec2(other.origin.x, other.origin.z)) / kCell;
                        return other.Height(static_cast<int>(std::floor(cell.x)), static_cast<int>(std::floor(cell.y))) > other.ground;
                    });
                    if (over)
                    {
                        lay();
                        continue;
                    }
                    path.push_back(at);
                }
                path.push_back(to);
                lay();
            }
            else if (plan.wayIn == WayIn::Beacon && b == 0)
            {
                const FacilityLayout::Exit& exit = building.exits.front();
                const glm::vec2 out = Outward(exit.side);
                // To the side of the door the name board is not
                glm::vec2 at = flat(ExitPoint(building, exit, 3.5f)) + glm::vec2(-out.y, out.x) * 3.0f;
                for (const float side : {3.0f, -3.0f, 5.5f, -5.5f})
                {
                    at = flat(ExitPoint(building, exit, 3.5f)) + glm::vec2(-out.y, out.x) * side;
                    if (std::none_of(plan.signposts.begin(), plan.signposts.end(), [&](const SitePlan::Signpost& sign) { return glm::distance(flat(sign.foot), at) < 2.5f; }) &&
                        !plan.InBuilding(at, 1.0f))
                    {
                        break;
                    }
                }
                SitePlan::Lamp lamp;
                lamp.kind = LampKind::Mast;
                lamp.position = glm::vec3(at.x, O.y + 8.0f, at.y);
                lamp.range = 30.0f;
                plan.lamps.push_back(lamp);
            }
        }
    }

    // The valleys out into the land from the open ground
    if (caverned)
    {
        // None out of a cave; the land over it low enough to fly in across
        const glm::vec2 hole = flat(plan.landing);
        plan.keepLow.emplace_back(hole.x - 34.0f, hole.y - 34.0f, hole.x + 34.0f, hole.y + 34.0f);
    }
    else
    {
        Random valleys((static_cast<uint64_t>(seed) << 9) ^ 0x7A11E75ull);
        const glm::vec2 middle{plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f};
        const int valleyCount = valleys.Unit() < 0.5f ? 3 : 2;
        const float first = valleys.Range(0.0f, 6.2831853f);
        for (int i = 0; i < valleyCount; ++i)
        {
            const float angle = first + static_cast<float>(i) * 6.2831853f / static_cast<float>(valleyCount) + valleys.Range(-0.35f, 0.35f);
            const glm::vec2 way{std::cos(angle), std::sin(angle)};
            const glm::vec2 across{-way.y, way.x};
            const float length = valleys.Range(80.0f, 130.0f);
            const float bend = valleys.Range(-22.0f, 22.0f);
            Valley valley;
            valley.halfWidth = valleys.Range(14.0f, 22.0f);
            valley.bowl = valleys.Range(22.0f, 30.0f);
            // From the side of the open ground out, past the band round it and on
            const float side = plan.size * 0.5f / std::max(std::abs(way.x), std::abs(way.y));
            const glm::vec2 from = middle + way * side;
            valley.line.push_back(from);
            for (int k = 1; k <= 3; ++k)
            {
                const float t = static_cast<float>(k) / 3.0f;
                valley.line.push_back(from + way * (SiteSpec::kRoam + length * t) + across * (bend * std::sin(t * 3.14159265f * 0.9f + 0.4f)));
            }
            valley.end = valley.line.back() + way * (valley.bowl * 0.4f);
            valley.way = valley.end;
            plan.valleys.push_back(valley);
        }
        if (!submerged)
        {
            BuildValleys(plan, seed);
        }
    }
    if (!submerged && !caverned && !down)
    {
        plan.roads = SiteRoad::Plan(plan, seed);
    }

    std::vector<std::pair<glm::vec2, float>> cover; // centre and radius, in the world
    // Nothing at the foot of the shuttle's ramp
    cover.push_back({flat(plan.rampFoot.position), 6.0f});
    // Nothing in front of any way in
    for (const FacilityLayout& building : plan.buildings)
    {
        for (const FacilityLayout::Exit& exit : building.exits)
        {
            cover.push_back({flat(ExitPoint(building, exit, 4.0f)), 5.0f});
        }
    }
    // Nor behind a ship come down
    const auto offFurrow = [&]
    {
        for (float t = 0.0f; plan.furrow.There() && t <= 1.0f; t += 0.08f)
        {
            cover.push_back({glm::mix(plan.furrow.from, plan.furrow.to, t), plan.furrow.half + 1.0f});
        }
    };
    const size_t ploughed = cover.size();
    offFurrow();
    const size_t unploughed = cover.size();
    // Nor on a lamp's post
    for (const SitePlan::Lamp& lamp : plan.lamps)
    {
        if (lamp.kind == LampKind::Pole)
        {
            cover.push_back({flat(lamp.position), 0.5f});
        }
    }
    const auto clear = [&](glm::vec2 at, float radius)
    {
        const glm::vec2 local = at - flat(O);
        if (plan.pad.Covers(plan.OnPad(at), radius + 3.0f))
        {
            return false;
        }
        if (local.x < 12.0f + radius || local.y < 12.0f + radius || local.x > S - 12.0f - radius || local.y > S - 12.0f - radius)
        {
            return false;
        }
        if (glm::distance(at, flat(plan.landing)) < padReach + 6.0f + radius || plan.InBuilding(at, radius + 3.0f))
        {
            return false;
        }
        for (const auto& [centre, r] : cover)
        {
            if (glm::distance(centre, at) < r + radius + 2.0f)
            {
                return false;
            }
        }
        return true;
    };
    const auto somewhere = [&](float radius, glm::vec2& at)
    {
        for (int attempt = 0; attempt < 60; ++attempt)
        {
            at = flat(O) + glm::vec2(random.Range(0.0f, S), random.Range(0.0f, S));
            if (clear(at, radius))
            {
                cover.push_back({at, radius});
                return true;
            }
        }
        return false;
    };
    const int containers = kind == SiteKind::Facility || kind == SiteKind::Station ? random.Int(6, 10) : kind == SiteKind::Wreck ? random.Int(3, 6) : random.Int(1, 3);
    const glm::vec3 box{6.06f, 2.59f, 2.44f};
    // So many side by side, their long way `way`, now and then one on another
    const auto rowOf = [&](const glm::vec2& middle, const glm::vec2& way, int count)
    {
        const glm::vec2 side{-way.y, way.x};
        for (int k = 0; k < count; ++k)
        {
            const glm::vec2 at = middle + side * ((static_cast<float>(k) - static_cast<float>(count - 1) * 0.5f) * 2.85f) + way * random.Range(-0.25f, 0.25f);
            const float yaw = std::atan2(-way.y, way.x) + random.Range(-0.02f, 0.02f);
            plan.blocks.push_back({Kind::Container, glm::vec3(at.x, O.y + box.y * 0.5f - 0.02f, at.y), box, yaw});
            if (random.Chance(0.3f))
            {
                plan.blocks.push_back({Kind::Container, glm::vec3(at.x, O.y + box.y * 1.5f - 0.02f, at.y), box, yaw});
            }
        }
    };
    int waiting = containers;
    if (kind == SiteKind::Wreck)
    {
        // Thrown about
        for (; waiting > 0; --waiting)
        {
            glm::vec2 at;
            if (somewhere(3.4f, at))
            {
                const float angle = random.Range(0.0f, 6.2831853f);
                rowOf(at, {std::cos(angle), std::sin(angle)}, 1);
            }
        }
    }
    else if (!plan.roads.empty())
    {
        // Set down beside the road, the most of them near its end
        const std::vector<glm::vec2>& line = plan.roads.front().line;
        for (int attempt = 0; attempt < 90 && waiting > 0; ++attempt)
        {
            float back = 10.0f + random.Unit() * random.Unit() * 130.0f;
            size_t k = line.size() - 1;
            while (k > 1 && back > glm::distance(line[k], line[k - 1]))
            {
                back -= glm::distance(line[k], line[k - 1]);
                --k;
            }
            const glm::vec2 way = glm::normalize(line[k] - line[k - 1]);
            const glm::vec2 on = line[k] - way * back;
            const int beside = std::min(waiting, random.Int(1, 3));
            const float deep = static_cast<float>(beside) * 2.85f * 0.5f;
            const float reach = std::max(3.2f, deep + 0.6f);
            const glm::vec2 at = on + glm::vec2(-way.y, way.x) * (random.Chance(0.5f) ? 1.0f : -1.0f) * (plan.roads.front().width * 0.5f + 1.3f + deep);
            bool fits = clear(at, reach);
            for (const float end : {-3.2f, 0.0f, 3.2f})
            {
                fits = fits && SiteRoad::From(plan.roads, at + way * end) > deep + 0.8f;
            }
            if (fits)
            {
                cover.push_back({at, reach});
                rowOf(at, way, beside);
                waiting -= beside;
            }
        }
    }
    else if (!plan.buildings.empty())
    {
        // Against a wall
        for (int attempt = 0; attempt < 60 && waiting > 0; ++attempt)
        {
            const FacilityLayout& building = plan.buildings[static_cast<size_t>(random.Int(0, static_cast<int>(plan.buildings.size()) - 1))];
            glm::vec2 min;
            glm::vec2 max;
            Footprint(building, 0.0f, min, max);
            const int side = random.Int(0, 3);
            const glm::vec2 out = Outward(side);
            const glm::vec2 along{std::abs(out.y), std::abs(out.x)};
            const int beside = std::min(waiting, random.Int(1, 2));
            const float deep = static_cast<float>(beside) * 2.85f * 0.5f;
            const glm::vec2 corner = glm::mix(min, max, random.Range(0.1f, 0.9f)) * along + (glm::max(out, glm::vec2(0.0f)) * max + glm::max(-out, glm::vec2(0.0f)) * min);
            const float reach = std::max(3.2f, deep + 0.6f);
            const glm::vec2 at = corner + out * (reach + 3.4f);
            if (clear(at, reach))
            {
                cover.push_back({at, reach});
                rowOf(at, along, beside);
                waiting -= beside;
            }
        }
    }
    // Nothing else on the road
    for (const Road& road : plan.roads)
    {
        for (size_t k = 0; k + 1 < road.line.size(); ++k)
        {
            const float length = glm::distance(road.line[k], road.line[k + 1]);
            for (float d = 0.0f; d < length; d += 3.0f)
            {
                cover.push_back({glm::mix(road.line[k], road.line[k + 1], d / length), road.width * 0.5f});
            }
        }
    }
    const int rocks = kind == SiteKind::Survey ? random.Int(34, 48) : random.Int(18, 28);
    for (int i = 0; i < rocks; ++i)
    {
        const glm::vec3 size{random.Range(1.0f, 3.5f), random.Range(0.8f, 2.2f), random.Range(1.0f, 3.5f)};
        glm::vec2 at;
        if (!somewhere(std::max(size.x, size.z) * 0.6f, at))
        {
            continue;
        }
        plan.blocks.push_back({Kind::Rock, glm::vec3(at.x, O.y + size.y * 0.5f - 0.25f, at.y), size, random.Range(0.0f, glm::pi<float>())});
    }
    // A radio mast at a station or a signal source
    if ((kind == SiteKind::Station || kind == SiteKind::Signal) && !plan.buildings.empty())
    {
        glm::vec2 min;
        glm::vec2 max;
        Footprint(plan.buildings.front(), 0.0f, min, max);
        const float high = kind == SiteKind::Signal ? random.Range(30.0f, 40.0f) : random.Range(20.0f, 28.0f);
        for (int attempt = 0; attempt < 30; ++attempt)
        {
            const float angle = random.Range(0.0f, 6.2831853f);
            const glm::vec2 at = (min + max) * 0.5f + glm::vec2(std::cos(angle), std::sin(angle)) * (glm::length(max - min) * 0.5f + random.Range(8.0f, 16.0f));
            if (!clear(at, 3.0f))
            {
                continue;
            }
            cover.push_back({at, 3.0f});
            plan.blocks.push_back({Kind::Mast, glm::vec3(at.x, O.y + high * 0.5f, at.y), {1.4f, high, 1.4f}, random.Range(0.0f, 1.5f)});
            break;
        }
    }
    // At a wreck, what came down
    if (kind == SiteKind::Wreck && !plan.buildings.empty())
    {
        glm::vec2 min;
        glm::vec2 max;
        Footprint(plan.buildings.front(), 0.0f, min, max);
        const glm::vec2 middle = (min + max) * 0.5f;
        const float trail = random.Range(0.0f, 6.2831853f);
        const glm::vec2 along = plan.furrow.There() ? glm::normalize(plan.furrow.to - plan.furrow.from) : glm::vec2(std::cos(trail), std::sin(trail));
        // What came off her lies in the furrow as well
        cover.erase(cover.begin() + static_cast<std::ptrdiff_t>(ploughed), cover.begin() + static_cast<std::ptrdiff_t>(unploughed));
        const int pieces = random.Int(18, 26);
        for (int i = 0; i < pieces; ++i)
        {
            const bool whole = stationed && i < static_cast<int>(std::size(SitePlan::kFallenOff));
            const bool large = whole || i < 4;
            const glm::vec3 size = whole ? SitePlan::kFallenOff[i].size
                                   : large && down ? glm::vec3(random.Range(4.5f, 7.5f), 0.8f, random.Range(3.0f, 5.0f))
                                   : large ? glm::vec3(random.Range(9.0f, 15.0f), random.Range(0.6f, 1.2f), random.Range(4.0f, 7.0f))
                                         : glm::vec3(random.Range(1.5f, 5.0f), random.Range(0.25f, 0.8f), random.Range(1.0f, 3.5f));
            for (int attempt = 0; attempt < 160; ++attempt)
            {
                const float out = glm::length(max - min) * 0.5f + random.Range(6.0f, large ? 30.0f : 70.0f);
                const float wide = 18.0f + 0.6f * static_cast<float>(attempt);
                const glm::vec2 at = middle + along * out * random.Range(0.3f, 1.0f) + glm::vec2(-along.y, along.x) * random.Range(-wide, wide);
                const float radius = std::max(size.x, size.z) * 0.55f;
                if (!clear(at, radius))
                {
                    continue;
                }
                cover.push_back({at, radius});
                // The great plates stand up out of the ground where they dug in
                const float lean = large ? random.Range(0.5f, 0.95f) : random.Range(0.0f, 0.45f);
                const float tip = random.Chance(0.5f) ? lean : -lean;
                plan.blocks.push_back({Kind::Debris, glm::vec3(at.x, O.y + size.y * 0.2f + std::sin(lean) * size.z * 0.18f, at.y), size,
                                       random.Range(0.0f, glm::pi<float>()), tip});
                if (large)
                {
                    plan.burns.push_back({at, radius * random.Range(1.15f, 1.5f), random.Range(0.6f, 0.9f), plan.burns.size() < 2});
                }
                break;
            }
        }
        offFurrow();
        // Where the hull itself burnt: by the hole in it, and behind it
        const glm::vec2 torn{plan.hull.dockLow.x, plan.hull.dockLow.z};
        plan.burns.push_back({torn, 7.5f, 0.75f, false});
        if (plan.furrow.There())
        {
            plan.burns.push_back({glm::mix(plan.furrow.from, plan.furrow.to, 0.06f), plan.furrow.half * 1.6f, 0.92f, true});
            plan.burns.push_back({glm::mix(plan.furrow.from, plan.furrow.to, 0.34f), plan.furrow.half * 1.1f, 0.7f, false});
            plan.burns.push_back({glm::mix(plan.furrow.from, plan.furrow.to, 0.66f), plan.furrow.half * 0.8f, 0.5f, false});
        }
    }
    // Fuel tanks, standing beside a building
    for (const FacilityLayout& building : plan.buildings)
    {
        if (down || !random.Chance(kind == SiteKind::Station ? 0.9f : kind == SiteKind::Facility ? 0.6f : 0.3f))
        {
            continue;
        }
        glm::vec2 min;
        glm::vec2 max;
        Footprint(building, 0.0f, min, max);
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            const int side = random.Int(0, 3);
            const float t = random.Unit();
            const glm::vec2 at = side == 0   ? glm::vec2(min.x - 5.5f, glm::mix(min.y, max.y, t))
                                 : side == 1 ? glm::vec2(max.x + 5.5f, glm::mix(min.y, max.y, t))
                                 : side == 2 ? glm::vec2(glm::mix(min.x, max.x, t), min.y - 5.5f)
                                             : glm::vec2(glm::mix(min.x, max.x, t), max.y + 5.5f);
            if (!clear(at, 2.2f))
            {
                continue;
            }
            cover.push_back({at, 2.2f});
            plan.blocks.push_back({Kind::Tank, glm::vec3(at.x, O.y + 2.5f, at.y), {3.6f, 5.0f, 3.6f}, 0.0f});
            break;
        }
    }
    // A pipe overhead from each building to the next, on supports
    {
        constexpr float kPipeHeight = 2.8f;
        constexpr float kPipeThick = 0.7f;
        constexpr float kSkin = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
        // Where a pipe may meet a building facing `side`
        const auto entries = [&](const FacilityLayout& building, int side)
        {
            std::vector<glm::vec2> at;
            const glm::vec2 corner{building.origin.x, building.origin.z};
            for (const FacilityLayout::OuterWall& wall : building.OuterWalls())
            {
                // Not a buried part's, its top under the ground
                if (wall.side != side || wall.low != 0 || wall.high <= building.ground)
                {
                    continue;
                }
                const float out = (side == 0 || side == 2) ? -kSkin : kSkin;
                for (int k = wall.from + 2; k <= wall.to - 2; ++k)
                {
                    const int ribs = building.outside.windows == FacilityLayout::Outside::Windows::Strip ? 0 : building.outside.ribEvery;
                    if (ribs > 0 && k % ribs == 0)
                    {
                        continue;
                    }
                    const glm::vec2 point = side < 2 ? corner + glm::vec2(static_cast<float>(wall.line) * kCell + out, static_cast<float>(k) * kCell)
                                                     : corner + glm::vec2(static_cast<float>(k) * kCell, static_cast<float>(wall.line) * kCell + out);
                    bool byDoor = false;
                    for (const FacilityLayout::Exit& exit : building.exits)
                    {
                        const glm::vec3 door = ExitPoint(building, exit, 0.0f);
                        byDoor = byDoor || glm::distance(glm::vec2(door.x, door.z), point) < 3.5f;
                    }
                    if (!byDoor)
                    {
                        at.push_back(point);
                    }
                }
            }
            return at;
        };
        // Whether a point is in a building, or within `margin` of one
        const auto inBuilding = [&](glm::vec2 p, float margin)
        {
            for (const FacilityLayout& building : plan.buildings)
            {
                const glm::vec2 local = (p - glm::vec2(building.origin.x, building.origin.z)) / kCell;
                const float reach = margin / kCell;
                for (const glm::vec2 c : {local + glm::vec2(-reach, -reach), local + glm::vec2(reach, -reach), local + glm::vec2(-reach, reach),
                                          local + glm::vec2(reach, reach), local})
                {
                    if (building.Height(static_cast<int>(std::floor(c.x)), static_cast<int>(std::floor(c.y))) > 0)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        // Whether a point is by anything standing on the ground already
        const auto byThings = [&](glm::vec2 p)
        {
            for (const SitePlan::Lamp& lamp : plan.lamps)
            {
                if (lamp.kind == LampKind::Pole && glm::distance(p, flat(lamp.position)) < 1.2f)
                {
                    return true;
                }
            }
            for (const SitePlan::Block& block : plan.blocks)
            {
                const float reach = std::max(block.size.x, block.size.z) * 0.5f + 0.8f;
                if (block.kind != Kind::Pad && glm::distance(p, flat(block.centre)) < reach)
                {
                    return true;
                }
            }
            return false;
        };
        // A stretch clear of every building
        const auto clearRun = [&](glm::vec2 a, glm::vec2 b, bool intoA, bool intoB)
        {
            const float length = glm::length(b - a);
            for (float d = intoA ? 1.2f : 0.0f; d <= length - (intoB ? 1.2f : 0.0f); d += 0.5f)
            {
                const glm::vec2 p = a + (b - a) * (d / std::max(length, 1.0e-3f));
                if (inBuilding(p, 0.9f) || byThings(p))
                {
                    return false;
                }
            }
            return true;
        };
        const glm::vec2 pad = flat(plan.landing);
        for (size_t b = 0; b + 1 < plan.buildings.size(); ++b)
        {
            const FacilityLayout& from = plan.buildings[b];
            const FacilityLayout& to = plan.buildings[b + 1];
            glm::vec2 aMin, aMax, bMin, bMax;
            Footprint(from, 0.0f, aMin, aMax);
            Footprint(to, 0.0f, bMin, bMax);
            const glm::vec2 aCentre = (aMin + aMax) * 0.5f;
            const glm::vec2 bCentre = (bMin + bMax) * 0.5f;
            const std::vector<glm::vec2> starts = entries(from, bCentre.x > aCentre.x ? 1 : 0);
            // The best: the shortest that fits
            float best = 1.0e9f;
            glm::vec2 start{0.0f};
            glm::vec2 end{0.0f};
            for (const glm::vec2 s : starts)
            {
                for (const glm::vec2 e : entries(to, s.y < bCentre.y ? 2 : 3))
                {
                    const glm::vec2 corner{e.x, s.y};
                    const float length = std::abs(corner.x - s.x) + std::abs(e.y - corner.y);
                    // Out of the one the way its wall faces, into the other the way its faces
                    const bool ways = (corner.x - s.x) * (bCentre.x > aCentre.x ? 1.0f : -1.0f) > 4.0f && (e.y - corner.y) * (s.y < bCentre.y ? 1.0f : -1.0f) > 4.0f;
                    if (!ways || length >= best || inBuilding(corner, 1.5f) || !clearRun(s, corner, true, false) || !clearRun(corner, e, false, true) ||
                        DistanceTo(pad, glm::min(s, corner), glm::max(s, corner)) < padReach + 3.0f ||
                        DistanceTo(pad, glm::min(corner, e), glm::max(corner, e)) < padReach + 3.0f)
                    {
                        continue;
                    }
                    best = length;
                    start = s;
                    end = e;
                }
            }
            if (best >= 1.0e9f)
            {
                continue;
            }
            const glm::vec2 corner{end.x, start.y};
            const float dirX = corner.x > start.x ? 1.0f : -1.0f;
            const float dirZ = end.y > corner.y ? 1.0f : -1.0f;
            const float x0 = start.x - dirX * 0.25f;
            const float z1 = end.y + dirZ * 0.25f;
            const float y = O.y + kPipeHeight;
            constexpr float kBend = 1.0f;
            const float bendX = corner.x - dirX * kBend;
            const float bendZ = corner.y + dirZ * kBend;
            plan.blocks.push_back({Kind::PipeX, glm::vec3((x0 + bendX) * 0.5f, y, start.y), {std::abs(bendX - x0), kPipeThick, kPipeThick}, 0.0f});
            plan.blocks.push_back({Kind::PipeZ, glm::vec3(corner.x, y, (bendZ + z1) * 0.5f), {kPipeThick, kPipeThick, std::abs(z1 - bendZ)}, 0.0f});
            {
                // Its yaw the way it comes in (+x unturned, -x turned half round)
                SitePlan::Block bend{Kind::Elbow, glm::vec3(corner.x, y, corner.y), {kBend, kPipeThick, kBend}, dirX > 0.0f ? 0.0f : glm::pi<float>()};
                bend.tip = dirX * dirZ;
                plan.blocks.push_back(bend);
            }
            plan.blocks.push_back({Kind::Collar, glm::vec3(bendX, y, start.y), {0.1f, kPipeThick + 0.1f, kPipeThick + 0.1f}, 0.0f});
            plan.blocks.push_back({Kind::Collar, glm::vec3(corner.x, y, bendZ), {0.1f, kPipeThick + 0.1f, kPipeThick + 0.1f}, glm::half_pi<float>()});
            // A collar against each wall
            plan.blocks.push_back({Kind::Collar, glm::vec3(start.x + dirX * 0.06f, y, start.y), {0.12f, kPipeThick + 0.2f, kPipeThick + 0.2f}, 0.0f});
            plan.blocks.push_back({Kind::Collar, glm::vec3(end.x, y, end.y - dirZ * 0.06f), {0.12f, kPipeThick + 0.2f, kPipeThick + 0.2f}, glm::half_pi<float>()});
            // Supports under it, every seven metres or so, their saddles across it
            const auto supports = [&](glm::vec2 a, glm::vec2 c, float yaw)
            {
                const float length = glm::length(c - a);
                const int count = std::max(1, static_cast<int>(length / 7.0f));
                for (int k = 1; k <= count; ++k)
                {
                    const glm::vec2 at = a + (c - a) * (static_cast<float>(k) / static_cast<float>(count + 1));
                    const float high = kPipeHeight - kPipeThick * 0.5f - 0.1f;
                    plan.blocks.push_back({Kind::Support, glm::vec3(at.x, O.y + high * 0.5f, at.y), {0.3f, high, kPipeThick + 0.1f}, yaw});
                    // Clamped to it there
                    plan.blocks.push_back({Kind::Collar, glm::vec3(at.x, O.y + kPipeHeight, at.y), {0.1f, kPipeThick + 0.08f, kPipeThick + 0.08f}, yaw});
                }
            };
            supports(start, corner, 0.0f);
            supports(corner, end, glm::half_pi<float>());
            // Nothing put down after it under it
            for (const auto& [a, c] : {std::pair{start, corner}, std::pair{corner, end}})
            {
                const float length = glm::length(c - a);
                for (float d = 0.0f; d <= length; d += 2.0f)
                {
                    cover.push_back({a + (c - a) * (d / std::max(length, 1.0e-3f)), 1.6f});
                }
            }
        }
    }
    // Round the landing, a place that is used
    {
        Random around((static_cast<uint64_t>(seed) << 11) ^ 0x1A4D1ull);
        const glm::vec2 pad{plan.landing.x, plan.landing.z};
        const glm::vec2 reach = plan.pad.half + glm::vec2(0.8f);
        for (glm::vec2 edge : {glm::vec2(reach.x, 0.0f), glm::vec2(-reach.x, 0.0f), glm::vec2(reach.x * 0.55f, reach.y), glm::vec2(0.0f, -reach.y)})
        {
            SitePlan::Lamp beacon;
            beacon.kind = LampKind::Beacon;
            // Along that side to where nothing is built on to it
            for (int k = 0; k < 12 && plan.pad.Covers(edge, 0.4f); ++k)
            {
                edge.y -= 1.0f;
            }
            const glm::vec2 at = plan.OffPad(edge);
            // Its red lamp sitting on its post's top, 0.9 m up
            beacon.position = glm::vec3(at.x, plan.origin.y + 0.96f, at.y);
            // A marker light, lighting the ground round its post and no further
            beacon.range = 3.0f;
            plan.lamps.push_back(beacon);
        }
        const glm::vec2 into{std::sin(plan.landingYaw), -std::cos(plan.landingYaw)};
        const glm::vec2 side = glm::vec2(-into.y, into.x) * (around.Chance(0.5f) ? 1.0f : -1.0f);
        const auto roomFor = [&](const glm::vec2& at, float radius)
        {
            if (plan.InBuilding(at, radius + 2.0f) || plan.pad.Covers(plan.OnPad(at), radius + 0.6f))
            {
                return false;
            }
            for (const Block& block : plan.blocks)
            {
                if (glm::distance(at, glm::vec2(block.centre.x, block.centre.z)) < radius + std::max(block.size.x, block.size.z) * 0.5f + 1.5f)
                {
                    return false;
                }
            }
            // Nor on a lamp's post or a name board
            for (const SitePlan::Lamp& lamp : plan.lamps)
            {
                if ((lamp.kind == LampKind::Pole || lamp.kind == LampKind::Mast) && glm::distance(at, glm::vec2(lamp.position.x, lamp.position.z)) < radius + 1.0f)
                {
                    return false;
                }
            }
            return std::none_of(plan.signposts.begin(), plan.signposts.end(),
                                [&](const SitePlan::Signpost& sign) { return glm::distance(at, glm::vec2(sign.foot.x, sign.foot.z)) < radius + 1.5f; });
        };
        const int staged = around.Int(1, 2);
        for (int i = 0; i <= staged; ++i)
        {
            const glm::vec2 at = pad + side * (plan.pad.half.x + 3.5f) + into * (static_cast<float>(i) * 7.0f - 7.0f);
            const bool tank = i == staged;
            const glm::vec3 size = tank ? glm::vec3(2.6f, 3.2f, 2.6f) : glm::vec3(2.44f, 2.6f, 6.06f);
            if (!roomFor(at, tank ? 1.6f : 3.2f))
            {
                continue;
            }
            const float yaw = std::atan2(into.x, into.y) + around.Range(-0.08f, 0.08f);
            plan.blocks.push_back({tank ? Kind::Tank : Kind::Container, glm::vec3(at.x, plan.origin.y + size.y * 0.5f, at.y), size, yaw});
        }
        for (const float out : {3.5f, 5.5f, 8.0f, 11.0f})
        {
            for (const glm::vec2 way : {side - into, -side - into, side + into, -side + into})
            {
                const glm::vec2 corner = pad + way * (padReach + out);
                if (glm::length(plan.windsock) <= 0.0f && roomFor(corner, 0.8f))
                {
                    plan.windsock = glm::vec3(corner.x, plan.origin.y, corner.y);
                }
            }
        }
    }
    // What stands round the buildings by what the place is (SiteStructures)
    if (!plan.buildings.empty())
    {
        Random built((static_cast<uint64_t>(seed) << 11) ^ 0x57C7ull);
        const auto free = [&](glm::vec2 at, float radius)
        {
            if (!clear(at, radius))
            {
                return false;
            }
            for (const Block& block : plan.blocks)
            {
                if (glm::distance(at, glm::vec2(block.centre.x, block.centre.z)) < radius + std::max(block.size.x, block.size.z) * 0.5f + 1.5f)
                {
                    return false;
                }
            }
            for (const std::vector<glm::vec2>& path : plan.paths)
            {
                for (const glm::vec2& point : path)
                {
                    if (glm::distance(at, point) < radius + 2.5f)
                    {
                        return false;
                    }
                }
            }
            return true;
        };
        const auto beside = [&](const FacilityLayout& building, float near, float far, float radius, glm::vec2& at, glm::vec2& towards)
        {
            glm::vec2 min;
            glm::vec2 max;
            Footprint(building, 0.0f, min, max);
            for (int attempt = 0; attempt < 50; ++attempt)
            {
                const int side = built.Int(0, 3);
                const float t = built.Range(0.15f, 0.85f);
                const float out = built.Range(near, far) + radius;
                at = side == 0   ? glm::vec2(min.x - out, glm::mix(min.y, max.y, t))
                     : side == 1 ? glm::vec2(max.x + out, glm::mix(min.y, max.y, t))
                     : side == 2 ? glm::vec2(glm::mix(min.x, max.x, t), min.y - out)
                                 : glm::vec2(glm::mix(min.x, max.x, t), max.y + out);
                towards = side == 0 ? glm::vec2(1.0f, 0.0f) : side == 1 ? glm::vec2(-1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, 1.0f) : glm::vec2(0.0f, -1.0f);
                if (free(at, radius))
                {
                    return true;
                }
            }
            return false;
        };
        const auto put = [&](Kind kind, glm::vec2 at, glm::vec3 size, float yaw, float radius)
        {
            plan.blocks.push_back({kind, glm::vec3(at.x, O.y + size.y * 0.5f, at.y), size, yaw});
            cover.push_back({at, radius});
        };
        // Turned so its own +z is towards `towards`
        const auto facing = [](glm::vec2 towards) { return std::atan2(towards.x, towards.y); };
        const FacilityLayout& main = plan.buildings.front();
        glm::vec2 at;
        glm::vec2 towards;
        switch (plan.type)
        {
        case FacilityType::Mining:
        {
            // The headframe over its shaft off the main building
            const float high = built.Range(20.0f, 26.0f);
            const float back = SiteStructures::HouseBack({8.0f, high, 8.0f});
            for (int attempt = 0; attempt < 8; ++attempt)
            {
                if (beside(main, 6.0f, 14.0f, 6.0f, at, towards) && free(at - towards * back, 6.0f))
                {
                    put(Kind::Headframe, at, {8.0f, high, 8.0f}, facing(towards), 6.0f);
                    cover.push_back({at - towards * back, 6.0f});
                    break;
                }
            }
            for (int i = built.Int(1, 3); i > 0; --i)
            {
                if (beside(main, 22.0f, 45.0f, 9.0f, at, towards))
                {
                    put(Kind::SpoilHeap, at, {built.Range(12.0f, 18.0f), built.Range(4.0f, 7.0f), 16.0f}, built.Range(0.0f, 6.0f), 9.0f);
                }
            }
            break;
        }
        case FacilityType::Refinery:
        {
            // A tank farm in its bund off the main building
            if (beside(main, 10.0f, 20.0f, 12.0f, at, towards))
            {
                const float yaw = facing(towards);
                const glm::vec2 x{std::cos(yaw), -std::sin(yaw)};
                const glm::vec2 z{std::sin(yaw), std::cos(yaw)};
                put(Kind::Bund, at, {20.0f, 1.0f, 20.0f}, yaw + glm::pi<float>(), 12.0f);
                for (const glm::vec2 corner : {glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
                {
                    const glm::vec2 tank = at + x * (corner.x * 4.6f) + z * (corner.y * 4.6f);
                    plan.blocks.push_back({Kind::Tank, glm::vec3(tank.x, O.y + 3.5f, tank.y), {5.6f, 7.0f, 5.6f}, yaw});
                }
                // The rack: from the bund's edge to the building's wall, along `towards`
                glm::vec2 min;
                glm::vec2 max;
                Footprint(main, 0.0f, min, max);
                const glm::vec2 wall = glm::clamp(at, min, max);
                const glm::vec2 from = at + towards * 12.2f;
                const glm::vec2 to = wall - towards * 2.2f;
                const float length = glm::dot(to - from, towards);
                bool room = length > 6.0f;
                for (float d = 3.0f; room && d < length - 5.0f; d += 4.0f)
                {
                    // Only its posts stand on the ground, every few metres
                    const glm::vec2 post = from + towards * d;
                    room = !plan.InBuilding(post, 1.0f);
                    for (const std::vector<glm::vec2>& path : plan.paths)
                    {
                        for (const glm::vec2& point : path)
                        {
                            room = room && glm::distance(post, point) > 3.0f;
                        }
                    }
                }
                if (room)
                {
                    const glm::vec2 middle = from + towards * (length * 0.5f);
                    plan.blocks.push_back({Kind::PipeRack, glm::vec3(middle.x, O.y + 3.0f, middle.y), {length, 6.0f, 3.0f}, std::atan2(-towards.y, towards.x)});
                }
            }
            if (beside(main, 30.0f, 55.0f, 6.0f, at, towards))
            {
                put(Kind::FlareStack, at, {1.2f, built.Range(24.0f, 32.0f), 1.2f}, 0.0f, 6.0f);
            }
            break;
        }
        case FacilityType::CargoDepot:
        {
            // Its yard: rows of containers stacked up, lanes between them and a way or two through each row
            if (beside(main, 24.0f, 62.0f, 20.0f, at, towards))
            {
                cover.push_back({at, 20.0f});
                const float yaw = facing(towards);
                const glm::vec2 x{std::cos(yaw), -std::sin(yaw)};
                const glm::vec2 z{std::sin(yaw), std::cos(yaw)};
                for (int row = -2; row <= 2; ++row)
                {
                    const int through = built.Int(-2, 2);
                    for (int col = -2; col <= 2; ++col)
                    {
                        if (col == through || built.Chance(0.14f))
                        {
                            continue;
                        }
                        const glm::vec2 c = at + x * (static_cast<float>(col) * 6.4f + built.Range(-0.12f, 0.12f)) + z * (static_cast<float>(row) * 5.9f + built.Range(-0.1f, 0.1f));
                        const int stack = built.Chance(0.3f) ? 1 : built.Int(2, 3);
                        const float turned = yaw + built.Range(-0.015f, 0.015f);
                        for (int level = 0; level < stack; ++level)
                        {
                            plan.blocks.push_back({Kind::Container, glm::vec3(c.x, O.y + box.y * (0.5f + static_cast<float>(level)) - 0.02f, c.y), box, turned});
                        }
                    }
                }
            }
            // A gantry crane over some more
            if (beside(main, 10.0f, 24.0f, 12.0f, at, towards))
            {
                const float yaw = built.Chance(0.5f) ? facing(towards) : facing(towards) + glm::half_pi<float>();
                put(Kind::Gantry, at, {18.0f, 11.0f, 9.0f}, yaw, 12.0f);
                const glm::vec2 x{std::cos(yaw), -std::sin(yaw)};
                const glm::vec2 z{std::sin(yaw), std::cos(yaw)};
                for (const float along : {-4.5f, 2.5f})
                {
                    for (const float across : {-1.6f, 1.6f})
                    {
                        const glm::vec2 c = at + x * along + z * across;
                        const int stack = built.Int(1, 3);
                        const float turned = yaw + built.Range(-0.03f, 0.03f);
                        for (int level = 0; level < stack; ++level)
                        {
                            plan.blocks.push_back({Kind::Container, glm::vec3(c.x, O.y + box.y * (0.5f + static_cast<float>(level)) - 0.02f, c.y), box, turned});
                        }
                    }
                }
            }
            break;
        }
        case FacilityType::CommsRelay:
        case FacilityType::Observatory:
        {
            // A dish, or two, turned up to the sky
            const bool big = plan.type == FacilityType::Observatory;
            for (int i = big ? 1 : built.Int(1, 2); i > 0; --i)
            {
                const float wide = big ? built.Range(11.0f, 14.0f) : built.Range(6.0f, 9.0f);
                if (beside(main, 12.0f, 30.0f, wide * 0.7f, at, towards))
                {
                    put(Kind::Dish, at, {wide, wide, wide}, built.Range(0.0f, 6.28f), wide * 0.7f);
                }
            }
            break;
        }
        default: break;
        }
        // Solar arrays in their fence
        const float solar = plan.type == FacilityType::Habitat || plan.type == FacilityType::SurveyCamp || plan.type == FacilityType::ResearchLab ? 0.8f
                            : plan.type == FacilityType::CommsRelay || plan.type == FacilityType::Observatory                                 ? 0.6f
                                                                                                                                              : 0.25f;
        if (built.Chance(solar) && beside(main, 10.0f, 30.0f, 11.0f, at, towards))
        {
            const float yaw = facing(-towards);
            const glm::vec2 rows{4.0f * static_cast<float>(built.Int(2, 4)), 4.0f * static_cast<float>(built.Int(1, 2))};
            put(Kind::SolarArray, at, {rows.x, 2.5f, rows.y}, yaw, 11.0f);
            constexpr float kHeights[] = {1.2f, 2.2f, 2.2f, 3.0f};
            const float high = kHeights[built.Int(0, 3)];
            plan.blocks.push_back({Kind::Fence, glm::vec3(at.x, O.y + high * 0.5f, at.y), {rows.x + 4.0f, high, rows.y + 4.0f}, yaw});
        }
        if ((plan.type == FacilityType::SurveyCamp || plan.type == FacilityType::ResearchLab || plan.type == FacilityType::Observatory) &&
            beside(main, 6.0f, 18.0f, 3.6f, at, towards))
        {
            put(Kind::WeatherStation, at, {1.0f, 6.0f, 1.0f}, built.Range(0.0f, 6.28f), 1.5f);
            plan.blocks.push_back({Kind::Fence, glm::vec3(at.x, O.y + 0.6f, at.y), {5.0f, 1.2f, 5.0f}, facing(-towards)});
        }
        // Two or three yards of what is done there
        if (!submerged && !caverned && !underground)
        {
            using Area = OutpostAreas::Kind;
            std::vector<Area> kinds;
            switch (plan.type)
            {
            case FacilityType::Mining: kinds = {Area::Drill, Area::Silos, Area::Power, Area::Boneyard}; break;
            case FacilityType::Refinery: kinds = {Area::Cooling, Area::Silos, Area::Power, Area::Wells}; break;
            case FacilityType::CargoDepot: kinds = {Area::Boneyard, Area::Slipway, Area::Tanks, Area::OldPad}; break;
            case FacilityType::Habitat: kinds = {Area::Growhouses, Area::Court, Area::Power, Area::Tanks}; break;
            case FacilityType::ResearchLab: kinds = {Area::Growhouses, Area::Power, Area::Comms, Area::Cooling, Area::OldPad}; break;
            case FacilityType::CommsRelay: kinds = {Area::Comms, Area::Power, Area::Tanks, Area::OldPad}; break;
            case FacilityType::Observatory: kinds = {Area::Comms, Area::Power, Area::Cooling, Area::OldPad}; break;
            case FacilityType::SurveyCamp: kinds = {Area::Wells, Area::Drill, Area::Tanks}; break;
            case FacilityType::None: break;
            }
            std::erase_if(kinds, [&](Area area) { return std::any_of(plan.yards.begin(), plan.yards.end(), [&](const Yard& yard) { return yard.kind == static_cast<int>(area); }); });
            for (int wanted = built.Chance(0.35f) ? 3 : 2; wanted > 0 && !kinds.empty(); --wanted)
            {
                const auto pick = kinds.begin() + built.Int(0, static_cast<int>(kinds.size()) - 1);
                const Area area = *pick;
                kinds.erase(pick);
                const OutpostAreas::Size size = OutpostAreas::SizeOf(area);
                const float radius = glm::length(glm::vec2(size.wide, size.deep)) * 0.5f;
                if (!beside(main, 6.0f, 70.0f, radius, at, towards) || (size.tall && glm::distance(at, flat(plan.landing)) < padReach + 45.0f))
                {
                    continue;
                }
                cover.push_back({at, radius});
                Yard yard;
                yard.kind = static_cast<int>(area);
                yard.at = at + towards * (size.deep * 0.5f);
                yard.yaw = glm::degrees(std::atan2(-towards.x, -towards.y));
                yard.seed = Mix(seed, 0x9A4Du + static_cast<uint32_t>(wanted));
                plan.yards.push_back(yard);
                const glm::vec2 half = std::abs(towards.x) > 0.5f ? glm::vec2(size.deep, size.wide) * 0.5f : glm::vec2(size.wide, size.deep) * 0.5f;
                plan.levelled.push_back({at.x - half.x, at.y - half.y, at.x + half.x, at.y + half.y});
            }
        }
    }
    if (submerged)
    {
        Submerge(plan);
    }
    else
    {
        for (Cave& cave : plan.caves)
        {
            FallIn(cave, plan);
        }
    }
    // Nothing in a cave that wants the sky
    if (caverned)
    {
        std::erase_if(plan.blocks, [](const Block& block) { return block.kind == Kind::SolarArray || block.kind == Kind::WeatherStation || block.kind == Kind::FlareStack; });
        plan.windsock = glm::vec3(0.0f);
        for (FacilityLayout& building : plan.buildings)
        {
            building.outside.solar = false;
            building.outside.dishes = 0;
        }
    }
    return plan;
}

int SitePlan::StoreysUnder(float depth)
{
    return std::max(1, static_cast<int>(std::floor((depth - kSeabedLift - 2.0f) / FacilityLayout::kStorey)));
}

void SitePlan::Submerge(SitePlan& plan)
{
    // Nothing that would not be there under the sea
    using Kind = BlockKind;
    std::vector<Block> kept;
    for (const Block& block : plan.blocks)
    {
        const bool gone = block.kind == Kind::Headframe || block.kind == Kind::FlareStack || block.kind == Kind::Gantry || block.kind == Kind::SolarArray ||
                          block.kind == Kind::Dish || block.kind == Kind::Fence || block.kind == Kind::WeatherStation || block.kind == Kind::Mast;
        if (!gone)
        {
            kept.push_back(block);
        }
    }
    plan.blocks = std::move(kept);
    plan.signposts.clear();
    plan.paths.clear();
    plan.roads.clear();
    plan.wayIn = WayIn::LitEntrance;
    for (size_t b = 0; b < plan.buildings.size(); ++b)
    {
        FacilityLayout::Outside& look = plan.buildings[b].outside;
        const uint32_t roll = Mix(plan.seed, 0x5EA5Eu + static_cast<uint32_t>(b));
        constexpr glm::vec3 kHulls[] = {{0.7f, 0.72f, 0.73f}, {0.3f, 0.34f, 0.38f}, {0.2f, 0.26f, 0.34f}};
        look.subsea = true;
        look.cladding = kHulls[roll % 3u];
        look.surface = "hull_plating";
        look.trim = {0.2f, 0.21f, 0.22f};
        look.accent = roll % 3u == 1u ? glm::vec3(0.75f, 0.76f, 0.74f) : glm::vec3(0.78f, 0.33f, 0.1f);
        look.windows = FacilityLayout::Outside::Windows::Punched;
        look.windowEvery = 2;
        look.windowSize = 0.55f;
        look.bands = true;
        look.ribEvery = 1;
        look.stripe = true;
        look.canopies = false;
        look.roofing = false;
        look.units = 0;
        look.vents = 0;
        look.stacks = 0;
        look.solar = false;
        look.antenna = false;
        look.dishes = 0;
        look.dome = (plan.type == FacilityType::ResearchLab || plan.type == FacilityType::Observatory) && (roll >> 4) % 2u == 0u;
    }
    // Lit by lamps on the buildings' walls instead, a storey up
    plan.lamps.clear();
    for (const FacilityLayout& building : plan.buildings)
    {
        for (int side = 0; side < 4; ++side)
        {
            const glm::ivec2 inward = side == 0 ? glm::ivec2(1, 0) : side == 1 ? glm::ivec2(-1, 0) : side == 2 ? glm::ivec2(0, 1) : glm::ivec2(0, -1);
            const int span = side < 2 ? building.depth : building.width;
            for (int k = 0; k < span; ++k)
            {
                const int along = span / 2 + ((k % 2 == 0) ? k / 2 : -(k + 1) / 2);
                if (along < 0 || along >= span)
                {
                    continue;
                }
                glm::ivec2 cell = side < 2 ? glm::ivec2(side == 0 ? 0 : building.width - 1, along) : glm::ivec2(along, side == 2 ? 0 : building.depth - 1);
                while (cell.x >= 0 && cell.y >= 0 && cell.x < building.width && cell.y < building.depth && building.Height(cell.x, cell.y) == 0)
                {
                    cell += inward;
                }
                if (cell.x < 0 || cell.y < 0 || cell.x >= building.width || cell.y >= building.depth)
                {
                    continue;
                }
                const glm::vec2 out = -glm::vec2(inward);
                const glm::vec2 face = glm::vec2(building.origin.x, building.origin.z) + (glm::vec2(cell) + glm::vec2(0.5f) + out * 0.5f) * kCell;
                Lamp lamp;
                lamp.kind = LampKind::Flood;
                lamp.position = glm::vec3(face.x + out.x * 0.45f, building.origin.y + 2.9f, face.y + out.y * 0.45f);
                lamp.direction = glm::normalize(glm::vec3(out.x, -0.7f, out.y));
                lamp.range = 16.0f;
                plan.lamps.push_back(lamp);
                break;
            }
        }
    }
}

} // namespace pred
