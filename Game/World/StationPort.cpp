#include "Game/World/StationPort.h"

#include "Game/World/FacilityMall.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/OutpostKit.h"
#include "Game/World/ShipMap.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace pred
{
namespace StationPort
{
namespace
{
using Outpost::Finish;
using Outpost::Kit;
using Outpost::Random;
using Outpost::Works;
using House = FacilityLayout::House;

constexpr float kDegrees = 57.2957795f;
constexpr float kFloor = KestrelStation::kSlabTop;
constexpr float kOuter = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
constexpr float kShellTop = 11.0f;   // the building's shell, over its glass roof
constexpr float kFit = 7.35f;        // how high the building's front fills the wall
constexpr float kDeep = 3.0f;        // a mouth's wall, the gate in it

const glm::vec3 kWhite{0.94f, 0.97f, 1.0f};
const glm::vec3 kAmber{1.0f, 0.8f, 0.52f};

// A part of the kit's, in another surface
void Surface(Outpost::Layout& out, bool solid, const char* surface, float metres, const glm::vec3& colour, float rough = 0.6f)
{
    ModelPart& part = (solid ? out.solid : out.dressing).parts.back();
    part.surface = surface;
    part.surfaceScale = metres;
    part.surfaceKeep = 0.1f;
    part.color = colour;
    part.roughness = rough;
    part.metallic = 0.3f;
}

const glm::vec3 kDeck{0.2f, 0.205f, 0.21f};
const glm::vec3 kHull{0.33f, 0.325f, 0.305f};
const glm::vec3 kOutside{0.15f, 0.153f, 0.158f}; // as the rest of the station (stations.py)

void Colours(Kit& kit)
{
    kit.panel = {0.36f, 0.36f, 0.34f};
    kit.trim = {0.13f, 0.135f, 0.14f};
    kit.concrete = {0.3f, 0.3f, 0.3f};
    kit.top = kFloor;
}

// The building beside the hangar, its front to the ship
bool Building(uint32_t seed, Random& random, Outpost::Layout& out)
{
    FacilityLayout::Options options;
    options.house = House::Mall;
    // What else goes on there
    static constexpr House kThemes[] = {House::Operations, House::Store, House::Workshop, House::Yard, House::Quarters, House::Offices};
    options.theme = kThemes[seed / 3u % std::size(kThemes)];
    options.trades = 3; // no ships sold
    options.least = 7;
    options.width = random.Int(18, 25);
    options.depth = random.Int(20, 25);
    options.minFloors = options.maxFloors = 2;
    options.exits = 1;
    options.exitSide = 1;
    options.exitAlong = random.Int(8, 11);
    const float wide = static_cast<float>(options.width) * FacilityLayout::kCell;
    options.origin = {kBack - kOuter - wide, kFloor + 0.008f, kDoor - (static_cast<float>(options.exitAlong) + 0.5f) * FacilityLayout::kCell};
    FacilityLayout layout = FacilityLayout::Generate(seed, options);
    if (layout.exits.empty() || layout.exits.front().side != options.exitSide || !FacilityMall::NameBoard(layout).there)
    {
        return false;
    }
    // Its door in one place, whichever cell that came to
    layout.origin.z = kDoor - (static_cast<float>(layout.exits.front().cell.y) + 0.5f) * FacilityLayout::kCell;
    for (size_t i = 0; i < out.stands.size(); ++i)
    {
        const FacilityLayout::Service& service = layout.stalls[i];
        if ((options.trades >> i & 1) == 0)
        {
            continue;
        }
        if (!service.there)
        {
            return false;
        }
        out.stands[i] = {layout.origin + glm::vec3(service.at.x, 0.0f, service.at.y) * FacilityLayout::kCell,
                         std::atan2(static_cast<float>(service.front.x), static_cast<float>(service.front.y)) * kDegrees};
    }
    for (FacilityLayout::Door& each : layout.doors)
    {
        each.locked = false;
    }
    layout.things.clear();
    // Only its front is on the hangar: a door in any other side would be out into space
    std::erase_if(layout.exits, [&](const FacilityLayout::Exit& exit) { return exit.side != options.exitSide; });
    FacilityLayout::Outside& look = layout.outside;
    look.sealed = true;
    look.cladding = kHull * 1.15f;
    look.surface = "ship_panel";
    look.roofing = true;
    look.standalone = true;
    look.outpost = true;
    look.trim = {0.13f, 0.135f, 0.14f};
    look.windows = FacilityLayout::Outside::Windows::Strip;
    look.windowEvery = 1;
    look.bands = false;
    look.stripe = false;
    look.ribEvery = 0;
    look.canopies = false;
    using Fit = FacilityLayout::Outside::Fit;
    static constexpr Fit kFits[] = {Fit::Plate, Fit::Shell, Fit::Tile, Fit::Grate, Fit::Block};
    look.fit = kFits[seed / 7u % std::size(kFits)];
    static constexpr glm::vec3 kWalls[] = {{1.0f, 1.0f, 1.0f}, {1.08f, 1.02f, 0.9f}, {0.86f, 1.02f, 0.94f}, {0.88f, 0.98f, 1.1f}};
    static constexpr glm::vec3 kAccents[] = {{0.72f, 0.5f, 0.12f}, {0.55f, 0.16f, 0.1f}, {0.13f, 0.34f, 0.36f}, {0.2f, 0.28f, 0.4f}, {0.5f, 0.5f, 0.48f}, {0.24f, 0.33f, 0.18f}};
    look.walls = kWalls[seed / 61u % std::size(kWalls)];
    look.accent = kAccents[seed / 31u % std::size(kAccents)];
    const float deep = static_cast<float>(options.depth) * FacilityLayout::kCell;
    const glm::vec3 corner = layout.origin;
    const glm::vec4 box{corner.x - kOuter, corner.z - kOuter, corner.x + wide + kOuter, corner.z + deep + kOuter};
    out.buildings.push_back({std::move(layout), box, kFloor, kFloor + 2.0f * FacilityLayout::kStorey});
    return true;
}

// The wall a mouth is in, `out` the way it opens along z
void Mouth(Works& w, float at, float out, float x0, float x1, float middle)
{
    Outpost::Layout& gave = w.kit.out;
    const float half = kMouth * 0.5f;
    const auto across = [&](Finish finish, float from, float to, float a0, float y0, float a1, float y1, bool solid = true)
    { w.Box(finish, {a0, y0, std::min(at + out * from, at + out * to)}, {a1, y1, std::max(at + out * from, at + out * to)}, solid); };
    // Where the two hangars meet nothing goes out past the wall between them
    const float l0 = x0 == kFront + 0.5f ? 0.0f : 1.0f;
    const float l1 = x1 == kFront + 0.5f ? 0.0f : 1.0f;
    const float m0 = middle - half;
    const float m1 = middle + half;
    for (const auto& [from, to] : {std::pair{0.0f, 0.45f}, std::pair{2.35f, kDeep}})
    {
        const float wider = from > 1.0f ? 0.4f : 0.0f;
        for (const glm::vec4& r : {glm::vec4(x0 - wider * l0, -0.6f, m0, kHigh + 0.5f + wider), glm::vec4(m1, -0.6f, x1 + wider * l1, kHigh + 0.5f + wider), glm::vec4(m0, kMouthHigh, m1, kHigh + 0.5f + wider)})
        {
            across(Finish::Panel, from, to, r.x, r.y, r.z, r.w);
            Surface(gave, true, from > 1.0f ? "hull_plating" : "ship_panel", from > 1.0f ? 4.0f : 3.0f, from > 1.0f ? kOutside : kHull * 0.85f, 0.75f);
        }
    }
    // Ribs, plates and plant on the outside of it
    Random& random = w.kit.random;
    for (const auto& [left, right] : {std::pair{x0 - 0.4f * l0, m0 - 3.2f}, std::pair{m1 + 3.2f, x1 + 0.4f * l1}})
    {
        const int bays = std::max(static_cast<int>((right - left) / 5.0f), 1);
        const float bay = (right - left) / static_cast<float>(bays);
        for (int i = 0; i <= bays; ++i)
        {
            const float x = std::clamp(left + bay * static_cast<float>(i), left + 0.35f, right - 0.35f);
            across(Finish::DarkSteel, kDeep - 0.1f, kDeep + 0.9f, x - 0.35f, -0.9f, x + 0.35f, kHigh + 1.2f, false);
            for (int k = 0; i < bays && k < 4; ++k)
            {
                const float y = 0.6f + 6.0f * static_cast<float>(k);
                const bool open = random.Chance(0.3f);
                across(open ? Finish::Steel : Finish::PanelDark, kDeep - 0.1f, kDeep + random.Range(0.2f, 0.6f), x + 0.7f, y, x + bay - 0.7f, y + random.Range(3.2f, 5.0f), false);
            }
        }
    }
    across(Finish::DarkSteel, kDeep - 0.1f, kDeep + 1.1f, x0 - 0.5f * l0, kHigh + 0.2f, x1 + 0.5f * l1, kHigh + 1.4f, false);
    across(Finish::DarkSteel, kDeep - 0.1f, kDeep + 1.0f, x0 - 0.5f * l0, -1.9f, x1 + 0.5f * l1, -0.75f, false);
    // Its sill, and the slot the gate goes away into
    across(Finish::Steel, -0.02f, kDeep + 0.05f, m0 - 0.02f, -0.7f, m1 + 0.02f, -0.012f);
    Surface(gave, true, "deck_plate", 1.5f, kDeck, 0.75f);
    across(Finish::DarkSteel, 0.44f, 2.36f, x0, kMouthHigh + 0.45f, x1, kMouthHigh + 1.1f, false);
    for (const float side : {-1.0f, 1.0f})
    {
        const float a = side < 0.0f ? x0 - 0.35f : x1 - 0.1f;
        if ((side < 0.0f ? l0 : l1) > 0.0f)
        {
            across(Finish::DarkSteel, 0.44f, 2.36f, a, -0.55f, a + 0.45f, kHigh + 0.4f, false);
        }
        // Its edge painted, inside and out, and lamps up beside it
        const float e0 = side < 0.0f ? m0 - 0.7f : m1;
        across(Finish::Warning, -0.05f, 0.05f, e0, 0.0f, e0 + 0.7f, kMouthHigh + 0.7f, false);
        across(Finish::Warning, kDeep - 0.05f, kDeep + 0.05f, e0, 0.0f, e0 + 0.7f, kMouthHigh + 0.7f, false);
        for (int k = 0; k < 5; ++k)
        {
            const float y = 1.2f + 3.6f * static_cast<float>(k);
            const float u = middle + side * (half + 1.7f);
            across(Finish::Lit, kDeep - 0.02f, kDeep + 0.06f, u - 0.2f, y, u + 0.2f, y + 2.2f, false);
            across(Finish::Lit, -0.06f, 0.02f, u - 0.14f, y, u + 0.14f, y + 1.4f, false);
        }
    }
    across(Finish::Warning, -0.05f, 0.05f, m0 + 0.001f, kMouthHigh, m1 - 0.001f, kMouthHigh + 0.7f, false);
    across(Finish::Warning, kDeep - 0.05f, kDeep + 0.05f, m0 + 0.001f, kMouthHigh, m1 - 0.001f, kMouthHigh + 0.7f, false);
    // Nobody out of it
    const float edge = at + out * 0.3f;
    w.Bump({m0, 0.0f, std::min(edge, edge + out * 0.3f)}, {m1, kMouthHigh, std::max(edge, edge + out * 0.3f)});
}

// The wall between the two hangars: windows through it, and the airlock from one to the other
void Between(Works& w, int frames, float bay)
{
    Outpost::Layout& out = w.kit.out;
    const float x0 = kFront;
    const float x1 = kFront + 0.5f;
    const auto wall = [&](float z0, float z1, float y0, float y1)
    {
        w.Box(Finish::Panel, {x0, y0, z0}, {x1, y1, z1});
        Surface(out, true, "ship_panel", 3.0f, kHull, 0.75f);
    };
    for (int i = 0; i < frames; ++i)
    {
        const float a = kBow + bay * static_cast<float>(i);
        const float b = a + bay;
        const float mid = (a + b) * 0.5f;
        const bool lock = i == 3;
        if (!lock && (i < 2 || i > 6))
        {
            wall(a, b, 0.0f, kHigh);
            continue;
        }
        const float half = lock ? kLockHalf : 4.2f;
        const float low = lock ? 0.0f : 1.1f;
        const float high = lock ? kLockHigh : 4.7f;
        wall(a, mid - half, 0.0f, high);
        wall(mid + half, b, 0.0f, high);
        wall(a, b, high, kHigh);
        if (lock)
        {
            continue;
        }
        wall(mid - half, mid + half, 0.0f, low);
        w.Box(Finish::Glass, {x0 + 0.2f, low, mid - half}, {x0 + 0.3f, high, mid + half});
        for (const float side : {-1.0f, 1.0f})
        {
            const float f0 = side < 0.0f ? x0 - 0.07f : x1 + 0.001f;
            const float f1 = side < 0.0f ? x0 - 0.001f : x1 + 0.07f;
            w.Box(Finish::DarkSteel, {f0, low - 0.18f, mid - half - 0.18f}, {f1, low, mid + half + 0.18f}, false);
            w.Box(Finish::DarkSteel, {f0, high, mid - half - 0.18f}, {f1, high + 0.18f, mid + half + 0.18f}, false);
            w.Box(Finish::DarkSteel, {f0, low, mid - half - 0.18f}, {f1, high, mid - half}, false);
            w.Box(Finish::DarkSteel, {f0, low, mid + half}, {f1, high, mid + half + 0.18f}, false);
        }
        for (const float z : {mid - half / 3.0f, mid + half / 3.0f})
        {
            w.Box(Finish::DarkSteel, {x0 + 0.1f, low, z - 0.06f}, {x0 + 0.4f, high, z + 0.06f});
        }
    }
    // The airlock
    const float end = x1 + kLockDeep;
    constexpr float kWide = 1.7f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float z0 = kLock + side * kWide;
        const float z1 = kLock + side * (kWide + 0.3f);
        w.Box(Finish::PanelDark, {x1 + 0.001f, 0.0f, std::min(z0, z1)}, {end, 3.1f, std::max(z0, z1)});
        const float d0 = kLock + side * kLockHalf;
        const float d1 = kLock + side * (kWide + 0.3f);
        w.Box(Finish::PanelDark, {end, 0.0f, std::min(d0, d1)}, {end + 0.5f, 5.1f, std::max(d0, d1)});
        w.Box(Finish::Lit, {x1 + 0.6f, 2.2f, z0 - side * 0.05f - 0.03f}, {end - 0.6f, 2.32f, z0 - side * 0.05f + 0.03f}, false);
        // Round its doors
        for (const float x : {x0 - 0.05f, end + 0.45f})
        {
            const float e = kLock + side * (kLockHalf + 0.18f);
            const float f = kLock + side * kLockHalf;
            w.Box(Finish::Warning, {x, 0.0f, std::min(e, f)}, {x + 0.1f, kLockHigh + 0.18f, std::max(e, f)}, false);
        }
    }
    w.Box(Finish::PanelDark, {end, kLockHigh, kLock - kLockHalf}, {end + 0.5f, 5.1f, kLock + kLockHalf});
    w.Box(Finish::PanelDark, {x1 + 0.001f, 2.7f, kLock - kWide}, {end, 3.1f, kLock + kWide});
    for (const float x : {x0 - 0.05f, end + 0.45f})
    {
        w.Box(Finish::Warning, {x, kLockHigh, kLock - kLockHalf}, {x + 0.1f, kLockHigh + 0.18f, kLock + kLockHalf}, false);
    }
    w.Lamp({(x1 + end) * 0.5f, 2.6f, kLock}, {0.0f, -1.0f, 0.0f}, kWhite, 14.0f, 6.0f, 100.0f, 160.0f);
}

// The hangar beside it
void Beyond(Kit& kit)
{
    Works w{kit, {0.0f, 0.0f}, 0.0f};
    Outpost::Layout& out = kit.out;
    Random& random = kit.random;
    const float left = kFront + 0.5f;
    w.Box(Finish::Steel, {left, -0.6f, kBow}, {kFar + 0.5f, 0.0f, kStern});
    Surface(out, true, "deck_plate", 1.5f, kDeck * 1.25f, 0.75f);
    w.Box(Finish::Panel, {left, kHigh, kBow}, {kFar + 0.5f, kHigh + 0.5f, kStern});
    Surface(out, true, "ship_panel", 3.0f, kHull * 0.75f, 0.8f);
    w.Box(Finish::Panel, {kFar, 0.0f, kBow}, {kFar + 0.5f, kHigh, kStern});
    Surface(out, true, "ship_panel", 3.0f, kHull, 0.75f);
    Mouth(w, kBow, -1.0f, left, kFar + 0.5f, kBeside);
    Mouth(w, kStern, 1.0f, left, kFar + 0.5f, kBeside);
    const auto frames = static_cast<int>(std::round((kStern - kBow) / 10.6f));
    const float bay = (kStern - kBow) / static_cast<float>(frames);
    for (int i = 0; i <= frames; ++i)
    {
        const float z = std::clamp(kBow + bay * static_cast<float>(i), kBow + 0.65f, kStern - 0.65f);
        for (const float x : {left - 0.02f, kFar - 0.8f})
        {
            w.Box(Finish::DarkSteel, {x, 0.0f, z - 0.3f}, {x + 0.82f, kHigh, z + 0.3f});
        }
        w.Box(Finish::DarkSteel, {left, kHigh - 0.4f, z - 0.2f}, {kFar, kHigh - 0.02f, z + 0.2f}, false);
        w.Box(Finish::DarkSteel, {left + 0.7f, kHigh - 2.3f, z - 0.16f}, {kFar - 0.7f, kHigh - 2.0f, z + 0.16f}, false);
        constexpr int kBraces = 12;
        const float reach = (kFar - left - 1.2f) / static_cast<float>(kBraces);
        for (int k = 0; k < kBraces; ++k)
        {
            const float x = left + 0.6f + reach * static_cast<float>(k);
            const bool up = k % 2 == 0;
            w.Beam(Finish::DarkSteel, {x, up ? kHigh - 2.15f : kHigh - 0.3f, z}, {x + reach, up ? kHigh - 0.3f : kHigh - 2.15f, z}, 0.14f, 0.14f);
        }
    }
    w.Box(Finish::Steel, {kFar - 4.1f, kHigh - 3.4f, kBow + 0.02f}, {kFar - 2.7f, kHigh - 2.35f, kStern - 0.02f}, false);
    // What has come off the ships, along the far wall
    for (int i = 0; i < frames; ++i)
    {
        const float z = kBow + bay * (static_cast<float>(i) + 0.5f);
        w.Box(Finish::Lit, {kFar - 0.06f, 5.0f, z - 2.4f}, {kFar + 0.01f, 5.3f, z + 2.4f}, false);
        const float x = kFar - 0.9f;
        switch (random.Int(0, 4))
        {
        case 0:
        case 1:
            w.Container({x - 2.4f, 0.0f, z}, 90.0f, Outpost::BoxColour(random));
            if (random.Chance(0.4f))
            {
                w.Container({x - 2.4f, 2.6f, z}, 90.0f, Outpost::BoxColour(random));
            }
            break;
        case 2:
            w.Pallets({x - 1.2f, 0.0f, z - 1.6f}, random.Int(1, 3));
            w.Pallets({x - 1.2f, 0.0f, z + 1.4f}, random.Int(1, 2));
            break;
        case 3:
            w.Drums({x - 0.8f, 0.0f, z}, random.Int(3, 6));
            break;
        default:
            break;
        }
    }
    for (const float side : {-1.0f, 1.0f})
    {
        const float x = kBeside + side * 19.0f;
        w.Box(Finish::Warning, {x - 0.15f, 0.0f, kBow + 0.4f}, {x + 0.15f, 0.006f, kStern - 0.4f}, false);
    }
    for (float z = kBow + 1.5f; z < kStern - 3.0f; z += 6.0f)
    {
        w.Box(Finish::White, {kBeside - 0.12f, 0.0f, z}, {kBeside + 0.12f, 0.006f, z + 3.0f}, false);
    }
    for (int i = 0; i < frames; i += 2)
    {
        const float z = kBow + bay * (static_cast<float>(i) + 0.5f);
        for (const float x : {kBeside - 20.0f, kBeside + 18.0f})
        {
            w.Lamp({x, kHigh - 3.2f, z}, {0.0f, -1.0f, 0.0f}, kWhite, 620.0f, 46.0f, 95.0f, 150.0f, true, 1.0f);
        }
    }
    out.bays.push_back({kBeside, kFloor, kStands});
}

// Where the ship stands
void Hangar(Kit& kit, const glm::vec4& box)
{
    Works w{kit, {0.0f, 0.0f}, 0.0f};
    Outpost::Layout& out = kit.out;
    Random& random = kit.random;
    // Its deck, and its roof
    w.Box(Finish::Steel, {kBack - 0.5f, -0.6f, kBow}, {kFront + 0.5f, 0.0f, kStern});
    Surface(out, true, "deck_plate", 1.5f, kDeck * 1.25f, 0.75f);
    w.Box(Finish::Panel, {kBack - 0.9f, kHigh, kBow}, {kFront + 0.5f, kHigh + 0.5f, kStern});
    Surface(out, true, "ship_panel", 3.0f, kHull * 0.75f, 0.8f);
    // The wall the building is in
    const float z0 = box.y - 0.6f;
    const float z1 = box.w + 0.6f;
    w.Box(Finish::Panel, {kBack - 0.85f, kFit, z0}, {kBack - 0.6f, kHigh, z1});
    Surface(out, true, "ship_panel", 3.0f, kHull, 0.75f);
    for (const auto& [a, b] : {std::pair{kBow, z0}, std::pair{z1, kStern}})
    {
        w.Box(Finish::Panel, {kBack - 0.85f, 0.0f, a}, {kBack - 0.35f, kHigh, b});
        Surface(out, true, "ship_panel", 3.0f, kHull, 0.75f);
    }
    for (const auto& [a, b] : {std::pair{z0, box.y}, std::pair{box.w, z1}})
    {
        w.Box(Finish::PanelDark, {kBack - 0.5f, 0.0f, a}, {kBack - 0.05f, kFit, b});
    }
    Mouth(w, kBow, -1.0f, kBack - 0.5f, kFront + 0.5f, 0.0f);
    Mouth(w, kStern, 1.0f, kBack - 0.5f, kFront + 0.5f, 0.0f);
    // Its frames, up the walls and over
    const FacilityMall::Board board = FacilityMall::NameBoard(out.buildings.front().layout);
    const auto frames = static_cast<int>(std::round((kStern - kBow) / 10.6f));
    const float bay = (kStern - kBow) / static_cast<float>(frames);
    Between(w, frames, bay);
    for (int i = 0; i <= frames; ++i)
    {
        const float z = std::clamp(kBow + bay * static_cast<float>(i), kBow + 0.65f, kStern - 0.65f);
        const bool built = z > z0 - 0.6f && z < z1 + 0.6f; // over the building's front
        // Up off the board its name is on
        const bool named = std::abs(z - board.at.z) < board.size.x * 0.5f + 0.6f;
        const float foot = named ? std::max(kFit + 0.3f, board.at.y - kFloor + board.size.y * 0.5f + 0.3f) : built ? kFit + 0.3f : 0.0f;
        w.Box(Finish::DarkSteel, {kFront - 0.8f, 0.0f, z - 0.3f}, {kFront + 0.02f, kHigh, z + 0.3f});
        w.Box(Finish::DarkSteel, {kBack - 0.62f, foot, z - 0.3f}, {kBack + 0.45f, kHigh, z + 0.3f});
        w.Box(Finish::Warning, {kFront - 0.83f, 0.4f, z - 0.33f}, {kFront - 0.4f, 0.62f, z + 0.33f}, false);
        if (!built)
        {
            w.Box(Finish::Warning, {kBack + 0.1f, 0.4f, z - 0.33f}, {kBack + 0.48f, 0.62f, z + 0.33f}, false);
        }
        // Two booms and what is between them
        w.Box(Finish::DarkSteel, {kBack - 0.6f, kHigh - 0.4f, z - 0.2f}, {kFront, kHigh - 0.02f, z + 0.2f}, false);
        w.Box(Finish::DarkSteel, {kBack + 0.4f, kHigh - 2.3f, z - 0.16f}, {kFront - 0.7f, kHigh - 2.0f, z + 0.16f}, false);
        constexpr int kBraces = 12;
        const float reach = (kFront - kBack - 1.2f) / static_cast<float>(kBraces);
        for (int k = 0; k < kBraces; ++k)
        {
            const float x = kBack + 0.6f + reach * static_cast<float>(k);
            const bool up = k % 2 == 0;
            w.Beam(Finish::DarkSteel, {x, up ? kHigh - 2.15f : kHigh - 0.3f, z}, {x + reach, up ? kHigh - 0.3f : kHigh - 2.15f, z}, 0.14f, 0.14f);
        }
    }
    // Ducts and pipes along under the roof
    for (const float x : {kBack + 3.4f, kFront - 3.4f})
    {
        w.Box(Finish::Steel, {x - 0.7f, kHigh - 3.4f, kBow + 0.02f}, {x + 0.7f, kHigh - 2.35f, kStern - 0.02f}, false);
        w.Pipe(Finish::Steel, {{x + 1.6f, kHigh - 2.75f, kBow + 0.05f}, {x + 1.6f, kHigh - 2.75f, kStern - 0.05f}}, 0.3f, 0.0f);
    }
    // The far wall: a control room's windows, and plant along its foot
    w.Box(Finish::PanelDark, {kFront - 2.4f, 9.0f, -4.0f}, {kFront + 0.01f, 13.2f, 20.0f});
    w.Box(Finish::GlassDark, {kFront - 2.46f, 10.4f, -3.4f}, {kFront - 2.38f, 12.2f, 19.4f}, false);
    for (int k = 0; k <= 8; ++k)
    {
        const float z = -3.5f + 2.875f * static_cast<float>(k);
        // The lamps of the room behind, seen through them
        if (k < 8 && k % 3 != 1)
        {
            w.Box(Finish::Lit, {kFront - 2.475f, 11.78f, z + 0.55f}, {kFront - 2.44f, 11.88f, z + 2.3f}, false);
        }
        w.Box(Finish::DarkSteel, {kFront - 2.52f, 10.2f, z - 0.1f}, {kFront - 2.36f, 12.4f, z + 0.1f}, false);
    }
    for (int i = 0; i < frames; ++i)
    {
        const float z = kBow + bay * (static_cast<float>(i) + 0.5f);
        const float x = kFront - 0.9f;
        w.Box(Finish::Lit, {kFront - 0.06f, 5.0f, z - 2.4f}, {kFront + 0.01f, 5.3f, z + 2.4f}, false);
        // Nothing in front of the windows and the airlock
        switch (i >= 2 && i <= 6 ? 6 : random.Int(0, 6))
        {
        case 0:
        case 1:
            w.Container({x - 2.4f, 0.0f, z}, 90.0f, Outpost::BoxColour(random));
            if (random.Chance(0.5f))
            {
                w.Container({x - 2.4f, 2.6f, z}, 90.0f, Outpost::BoxColour(random));
            }
            break;
        case 2:
            w.Pallets({x - 1.2f, 0.0f, z - 1.6f}, random.Int(1, 3));
            w.Pallets({x - 1.2f, 0.0f, z + 1.4f}, random.Int(1, 2));
            break;
        case 3:
            w.Drums({x - 0.8f, 0.0f, z}, random.Int(3, 6));
            w.Prop("pad_trolley", {x - 1.4f, 0.0f, z + 3.0f}, static_cast<float>(random.Int(-12, 12)));
            break;
        case 4:
            w.Box(Finish::Steel, {x - 1.1f, 0.0f, z - 2.2f}, {x + 0.9f, 2.4f, z + 2.2f});
            w.Box(Finish::DarkSteel, {x - 1.14f, 0.3f, z - 1.9f}, {x - 1.08f, 2.1f, z - 0.1f}, false);
            w.Box(Finish::DarkSteel, {x - 1.14f, 0.3f, z + 0.1f}, {x - 1.08f, 2.1f, z + 1.9f}, false);
            break;
        default:
            break;
        }
    }
    // Benches either side of the way into the building
    for (const float side : {-1.0f, 1.0f})
    {
        w.Prop("bench", {kBack + 1.2f, 0.0f, kDoor + side * 6.0f}, 270.0f);
        w.Prop("bin", {kBack + 1.1f, 0.0f, kDoor + side * 7.6f});
    }
    w.Prop("pad_fire_point", {kFront - 1.4f, 0.0f, kLock - 3.4f}, 90.0f);
    w.Prop("pad_fire_point", {kBack + 0.9f, 0.0f, z1 + 2.0f}, 270.0f);
    // On the deck: her lane, where she stands, and the way across to the building
    for (const float side : {-1.0f, 1.0f})
    {
        const float x = side * 19.0f;
        w.Box(Finish::Warning, {x - 0.15f, 0.0f, kBow + 0.4f}, {x + 0.15f, 0.006f, kStern - 0.4f}, false);
        w.Box(Finish::White, {kBack + 1.6f, 0.0f, kDoor + side * 1.7f - 0.07f}, {-19.2f, 0.006f, kDoor + side * 1.7f + 0.07f}, false);
    }
    for (float z = kBow + 1.5f; z < kStern - 3.0f; z += 6.0f)
    {
        w.Box(Finish::White, {-0.12f, 0.0f, z}, {0.12f, 0.006f, z + 3.0f}, false);
    }
    // Its lamps: big ones up under the frames, and a row down each wall for whoever is walking
    for (int i = 0; i < frames; i += 2)
    {
        const float z = kBow + bay * (static_cast<float>(i) + 0.5f);
        for (const float x : {-24.0f, 0.0f, 22.0f})
        {
            w.Lamp({x, kHigh - 3.2f, z}, {0.0f, -1.0f, 0.0f}, kWhite, 620.0f, 46.0f, 95.0f, 150.0f, true, 1.0f);
        }
        w.Lamp({kFront - 1.0f, 6.4f, z}, {-0.8f, -0.6f, 0.0f}, kWhite, 60.0f, 22.0f, 90.0f, 145.0f);
        w.Lamp({kBack + 0.9f, 8.6f, z}, {0.8f, -0.6f, 0.0f}, i % 4 == 0 ? kAmber : kWhite, 70.0f, 24.0f, 90.0f, 145.0f);
    }
}

// The hull round the building, seen only from outside
void Shell(Kit& kit, const glm::vec4& box)
{
    Works w{kit, {0.0f, 0.0f}, 0.0f};
    Outpost::Layout& out = kit.out;
    Random& random = kit.random;
    const float x0 = box.x - 0.9f;
    const float x1 = kBack - 0.95f;
    const float z0 = box.y - 1.2f;
    const float z1 = box.w + 1.2f;
    w.Box(Finish::Panel, {x0, -1.4f, z0}, {x1, kShellTop, z1}, false);
    Surface(out, false, "hull_plating", 4.0f, kOutside, 0.7f);
    // The hangar's side and top, as the building's
    w.Box(Finish::Panel, {kFar + 0.42f, -0.6f, kBow - 0.01f}, {kFar + 0.6f, kHigh + 0.55f, kStern + 0.01f}, false);
    Surface(out, false, "hull_plating", 4.0f, kOutside, 0.7f);
    w.Box(Finish::Panel, {kBack - 0.92f, kHigh + 0.4f, kBow - 0.01f}, {kFar + 0.43f, kHigh + 0.6f, kStern + 0.01f}, false);
    Surface(out, false, "hull_plating", 4.0f, kOutside * 0.9f, 0.7f);
    // A lip round its top, and plates along its foot
    for (const float side : {-1.0f, 1.0f})
    {
        const float z = side < 0.0f ? z0 : z1;
        w.Box(Finish::DarkSteel, {x0 - 0.35f, kShellTop - 0.7f, z - 0.35f}, {x1 + 0.3f, kShellTop + 0.45f, z + 0.35f}, false);
        w.Box(Finish::DarkSteel, {x0 - 0.3f, -1.9f, z - 0.3f}, {x1 + 0.25f, -1.1f, z + 0.3f}, false);
    }
    w.Box(Finish::DarkSteel, {x0 - 0.38f, kShellTop - 0.65f, z0 + 0.36f}, {x0 + 0.35f, kShellTop + 0.4f, z1 - 0.36f}, false);
    // Its ribs and its windows, two storeys of them
    const int bays = static_cast<int>((x1 - x0) / 5.4f);
    const float bay = (x1 - x0) / static_cast<float>(bays);
    for (const float side : {-1.0f, 1.0f})
    {
        const float z = side < 0.0f ? z0 : z1;
        for (int i = 0; i <= bays; ++i)
        {
            const float x = x0 + bay * static_cast<float>(i);
            w.Box(Finish::DarkSteel, {x - 0.22f, -1.1f, z - 0.42f}, {x + 0.22f, kShellTop - 0.7f, z + 0.42f}, false);
            if (i == bays)
            {
                continue;
            }
            for (const float y : {1.5f, 5.1f})
            {
                const int kind = random.Int(0, 5);
                if (kind == 0)
                {
                    // A box of plant where a window was
                    w.Box(Finish::Steel, {x + 1.0f, y - 0.5f, std::min(z, z + side * 0.7f)}, {x + bay - 1.0f, y + 1.5f, std::max(z, z + side * 0.7f)}, false);
                    continue;
                }
                w.Box(Finish::DarkSteel, {x + 0.7f, y - 0.12f, z - 0.12f}, {x + bay - 0.7f, y + 1.02f, z + 0.12f}, false);
                w.Box(kind < 4 ? Finish::Lit : Finish::GlassDark, {x + 0.85f, y, z - 0.16f}, {x + bay - 0.85f, y + 0.9f, z + 0.16f}, false);
            }
        }
    }
    // The glass over the concourse, lit from under
    const float middle = kDoor;
    w.Box(Finish::DarkSteel, {x0 + 9.0f, kShellTop, middle - 5.0f}, {x1 - 3.0f, kShellTop + 0.6f, middle + 5.0f}, false);
    for (float x = x0 + 9.8f; x + 2.6f < x1 - 3.4f; x += 3.2f)
    {
        w.Box(Finish::Lit, {x, kShellTop + 0.6f, middle - 4.4f}, {x + 2.6f, kShellTop + 0.72f, middle + 4.4f}, false);
    }
    // Plant either side of it
    for (int i = 0; i < 10; ++i)
    {
        const float x = random.Range(x0 + 4.0f, x1 - 5.0f);
        const float z = middle + (i % 2 == 0 ? -1.0f : 1.0f) * random.Range(9.0f, (z1 - z0) * 0.5f - 5.0f);
        const glm::vec3 half{random.Range(1.0f, 2.6f), random.Range(0.5f, 1.4f), random.Range(1.0f, 2.4f)};
        // Each at its own depth in the roof
        const float sunk = 0.05f + 0.03f * static_cast<float>(i);
        w.Box(i % 3 == 0 ? Finish::Steel : Finish::PanelDark, {x - half.x, kShellTop - sunk, z - half.z}, {x + half.x, kShellTop + 2.0f * half.y + 0.011f * static_cast<float>(i), z + half.z}, false);
    }
    // The hangar's own outside: its ribs, plates between them and beams under its deck
    const auto ribs = static_cast<int>(std::round((kStern - kBow) / 10.6f));
    const float apart = (kStern - kBow) / static_cast<float>(ribs);
    for (int i = 0; i <= ribs; ++i)
    {
        const float z = std::clamp(kBow + apart * static_cast<float>(i), kBow + 0.6f, kStern - 0.6f);
        w.Box(Finish::DarkSteel, {kFar + 0.55f, -1.6f, z - 0.45f}, {kFar + 1.3f, kHigh + 1.2f, z + 0.45f}, false);
        w.Box(Finish::DarkSteel, {kBack - 0.95f, kHigh + 0.45f, z - 0.45f}, {kFar + 0.46f, kHigh + 1.18f, z + 0.45f}, false);
        w.Box(Finish::DarkSteel, {kBack - 0.95f, -1.58f, z - 0.45f}, {kFar + 0.46f, -0.58f, z + 0.45f}, false);
        if (i == ribs)
        {
            continue;
        }
        const float middleZ = kBow + apart * (static_cast<float>(i) + 0.5f);
        for (const float y : {3.0f, 9.5f, 16.0f})
        {
            const float deep = random.Range(0.62f, 1.05f);
            const float long_ = random.Range(1.8f, 3.6f);
            w.Box(random.Chance(0.4f) ? Finish::Steel : Finish::PanelDark, {kFar + 0.55f, y - 1.6f, middleZ - long_}, {kFar + deep, y + random.Range(0.6f, 2.2f), middleZ + long_}, false);
        }
        w.Box(Finish::Lit, {kFar + 0.55f, 20.6f, middleZ - 3.4f}, {kFar + 0.56f, 21.2f, middleZ + 3.4f}, false);
        const float x = random.Range(kBack + 8.0f, kFar - 8.0f);
        w.Box(i % 2 == 0 ? Finish::Steel : Finish::PanelDark, {x - random.Range(2.0f, 5.0f), kHigh + 0.55f, middleZ - 3.0f}, {x + random.Range(2.0f, 5.0f), kHigh + random.Range(1.4f, 3.2f), middleZ + 3.0f}, false);
    }
}

} // namespace

glm::vec3 Spawn(int player)
{
    constexpr float kPlaces[] = {0.0f, 1.1f, -1.1f, 2.2f};
    const float z = kDoor + kPlaces[player % 4];
    return ShipMap::ToWorld({kBack + 5.0f + 1.2f * static_cast<float>(player / 4), kFloor + 0.1f, z});
}

float SpawnYaw() { return glm::half_pi<float>(); }

bool Beside(const glm::vec3& at) { return at.x > kFront + 0.5f + kLockDeep && at.x < kFar && at.z > kBow - 0.5f && at.z < kStern + 0.5f && at.y > kFloor - 0.5f && at.y < kFloor + kHigh; }

bool Inside(const Outpost::Layout& layout, const glm::vec3& at)
{
    if (at.x > kBack - 1.0f && at.x < kFar && at.z > kBow - 0.5f && at.z < kStern + 0.5f && at.y > kFloor - 0.5f && at.y < kFloor + kHigh)
    {
        return true;
    }
    if (layout.buildings.empty())
    {
        return false;
    }
    const glm::vec4& box = layout.buildings.front().box;
    return at.x > box.x - 0.8f && at.x < kBack && at.z > box.y - 1.1f && at.z < box.w + 1.1f && at.y > kFloor - 1.0f && at.y < kFloor + kShellTop;
}

void Plan(uint32_t seed, const OutpostStyle& style, Outpost::Layout& out)
{
    Random random(seed ^ 0x504F5254ull);
    for (uint32_t tries = 0; tries < 60 && out.buildings.empty(); ++tries)
    {
        Building(seed * 2654435761u ^ (tries * 0x9E37u), random, out);
    }
    out.berths.push_back({});
    if (out.buildings.empty())
    {
        return;
    }
    const glm::vec4 box = out.buildings.front().box;
    out.slab = {box.x, std::min(box.y, kBow), kFar, std::max(box.w, kStern)};
    Kit kit{out, out.made, style, random};
    Colours(kit);
    Hangar(kit, box);
    Beyond(kit);
    // What it is called, on the board over the way into the building
    const FacilityMall::Board board = FacilityMall::NameBoard(out.buildings.front().layout);
    const glm::vec3 along{board.facing.z, 0.0f, -board.facing.x};
    const glm::vec3 face = board.at + board.facing * 0.02f;
    const float yaw = std::atan2(board.facing.x, board.facing.z) * kDegrees;
    Outpost::NameSigns(out.signs, face, along, yaw, board.size, style.mark, kit.plate);
    Outpost::Layout outside;
    Kit shell{outside, outside.made, style, random};
    Colours(shell);
    Shell(shell, box);
    out.shell = std::move(outside.dressing);
    out.shell.name = "station_shell";
    out.places.push_back({"hangar", {kBack + 1.0f, kDoor}, {1.0f, 0.0f}, 6.0f, 3.0f});
}

StationPlan Round(uint32_t seed, const Outpost::Layout& layout)
{
    StationPlan plan = StationPlan::Make(seed);
    if (layout.buildings.empty())
    {
        return plan;
    }
    const glm::vec4& box = layout.buildings.front().box;
    const float back = box.x - 0.9f;
    // The hub its own hangar would be on joined to the back of the building
    plan.pieces.erase(plan.pieces.begin() + plan.dockPiece);
    plan.filled.erase(plan.filled.begin() + plan.dockRoom);
    plan.dockPiece = -1;
    plan.dock = plan.hubs[static_cast<size_t>(plan.front)].at + glm::vec3(0.0f, 0.0f, StationPlan::kHubHalf);
    plan.hi.z = plan.dock.z;
    for (const StationPlan::Room& room : plan.filled)
    {
        plan.hi.z = std::max(plan.hi.z, room.hi.z);
    }
    const glm::quat turn = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    const float reach = std::max(plan.hi.z - plan.dock.z, 0.0f) + 2.5f;
    const glm::vec3 to = glm::vec3(back - reach, kFloor - 0.4f, (box.y + box.w) * 0.5f) - turn * plan.dock;
    for (StationPlan::Piece& piece : plan.pieces)
    {
        piece.at = to + turn * piece.at;
        piece.turn = turn * piece.turn;
    }
    Random random(seed ^ 0x524F554Eull);
    const auto put = [&](const char* model, const glm::vec3& at, float yaw, const glm::vec3& scale = glm::vec3(1.0f))
    { plan.pieces.push_back({model, at, glm::angleAxis(glm::radians(yaw), glm::vec3(0.0f, 1.0f, 0.0f)), scale}); };
    const float middle = (box.y + box.w) * 0.5f;
    const float mid = (back + kBack) * 0.5f;
    // The way through to it
    for (float x = back - 5.8f; x > back - reach - 8.0f; x -= 11.9f)
    {
        put("st_spine_a", {x, kFloor + 0.4f, middle}, 90.0f);
    }
    // Decks of plant under the building
    put("st_skirt_a", {mid - 12.0f, kFloor - 1.95f, middle - 14.0f}, 90.0f);
    put("st_skirt_a", {mid - 11.7f, kFloor - 2.05f, middle + 16.6f}, 90.0f);
    put("st_skirt_b", {mid + 20.4f, kFloor - 2.15f, middle - 12.4f}, 0.0f);
    put("st_skirt_b", {mid + 20.1f, kFloor - 1.9f, middle + 14.2f}, 0.0f);
    // What stands on its roof, clear of the glass over the concourse
    const float roof = kFloor + kShellTop;
    static constexpr const char* kTowers[] = {"st_tower_c", "st_tower_d", "st_tower_b"};
    static constexpr const char* kMasts[] = {"st_mast_a", "st_mast_b"};
    const float side = random.Chance(0.5f) ? 1.0f : -1.0f;
    put(kTowers[random.Int(0, 2)], {back + 8.0f, roof + 0.35f, middle + side * 23.0f}, 90.0f * static_cast<float>(random.Int(0, 3)));
    put(kMasts[random.Int(0, 1)], {back + 6.0f, roof + 0.25f, middle - side * 25.0f}, 0.0f);
    put("st_dish", {kBack - 6.0f, roof + 0.2f, middle - side * 24.0f}, 60.0f);
    put(kTowers[random.Int(0, 1)], {kBack - 8.0f, roof + 0.3f, middle + side * 24.0f}, 90.0f * static_cast<float>(random.Int(0, 3)));
    // Seen from both ends of the building
    for (const float s : {-1.0f, 1.0f})
    {
        const float z = s < 0.0f ? box.y - 5.4f : box.w + 5.4f;
        put("st_tanks", {mid - 14.0f + s * 3.0f, kFloor + 1.6f, z}, 90.0f);
        put("st_tanks", {mid + 2.0f + s * 3.0f, kFloor + 1.7f, z}, 90.0f);
    }
    // The rest of the station built up round the hangar: modules down its far side in two rows, towers and plant on its roof
    static constexpr const char* kModules[] = {"st_hab", "st_drum", "st_hab"};
    for (int row = 0; row < 2; ++row)
    {
        int next = random.Int(0, 2);
        for (float z = kBow + 9.0f + 6.0f * static_cast<float>(row); z < kStern - 8.0f; z += 17.4f)
        {
            if (random.Chance(row == 0 ? 0.08f : 0.3f))
            {
                continue;
            }
            const float grown = random.Range(0.92f, 1.06f);
            put(kModules[next++ % 3], {kFar + 0.65f + 11.2f * grown, kFloor + 3.1f + 12.4f * static_cast<float>(row) + random.Range(-0.3f, 0.3f), z}, 90.0f, glm::vec3(grown));
        }
    }
    const float over = kFloor + kHigh + 0.9f;
    static constexpr const char* kPlant[] = {"st_tower_c", "st_tower_b", "st_tower_d"};
    int which = random.Int(0, 2);
    for (float z = kBow + 13.0f; z < kStern - 10.0f; z += 21.0f)
    {
        const float x = (which % 2 == 0 ? -1.0f : 1.0f) * random.Range(10.0f, 22.0f) - 5.0f;
        put(kPlant[which++ % 3], {x, over, z + random.Range(-3.0f, 3.0f)}, 90.0f * static_cast<float>(random.Int(0, 3)), glm::vec3(random.Range(0.8f, 1.1f)));
        put(random.Chance(0.5f) ? "st_dish" : "st_mast_a", {-x - 9.0f, over - 0.2f, z + random.Range(-6.0f, 6.0f)}, 45.0f * static_cast<float>(random.Int(0, 7)), glm::vec3(random.Range(0.7f, 1.0f)));
        put("st_tanks", {random.Range(-4.0f, 0.0f) - x * 0.3f, over + 2.9f, z + 10.5f}, 90.0f * static_cast<float>(random.Int(0, 1)));
    }
    for (float z = kBow + 16.0f; z < kStern - 10.0f; z += 25.0f)
    {
        const float x = kBeside + (which % 2 == 0 ? -1.0f : 1.0f) * random.Range(4.0f, 18.0f);
        put(kPlant[which++ % 3], {x, over, z + random.Range(-3.0f, 3.0f)}, 90.0f * static_cast<float>(random.Int(0, 3)), glm::vec3(random.Range(0.8f, 1.1f)));
        put("st_tanks", {2.0f * kBeside - x, over + 2.9f, z + 6.0f}, 90.0f * static_cast<float>(random.Int(0, 1)));
    }
    for (const float x : {-23.0f, 13.0f, 48.5f, 84.0f})
    {
        for (const float z : {-19.5f, 33.5f})
        {
            put("st_keel_wide", {x, kFloor - 1.3f, z}, 0.0f, {0.98f, 1.0f, 2.0f});
        }
    }
    plan.Unstick();
    return plan;
}

} // namespace StationPort
} // namespace pred
