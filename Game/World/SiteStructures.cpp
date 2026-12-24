#include "Game/World/SiteStructures.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/FacilityOutside.h"
#include "Game/Campaign/Universe.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/PropKit.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace pred
{
namespace SiteStructures
{
namespace
{
using Kind = SitePlan::BlockKind;

const char* NameOf(Kind kind)
{
    switch (kind)
    {
    case Kind::Headframe: return "site_headframe";
    case Kind::SpoilHeap: return "site_spoil";
    case Kind::PipeRack: return "site_pipe_rack";
    case Kind::FlareStack: return "site_flare_stack";
    case Kind::Bund: return "site_bund";
    case Kind::Gantry: return "site_gantry";
    case Kind::SolarArray: return "site_solar";
    case Kind::Dish: return "site_dish";
    case Kind::Fence: return "site_fence";
    case Kind::WeatherStation: return "site_weather_station";
    default: return "site_structure";
    }
}

const Material& Part(FacilityMap::Piece::Kind kind) { return FacilityMap::PartMaterial(kind); }

AABB Bounds(const std::string& model)
{
    AABB whole{glm::vec3(1.0e6f), glm::vec3(-1.0e6f)};
    for (const PropKit::Part& part : PropKit::Find(model))
    {
        const AABB bounds = part.mesh.ComputeBounds();
        whole.min = glm::min(whole.min, bounds.min);
        whole.max = glm::max(whole.max, bounds.max);
    }
    return whole;
}

// Drawing in the structure's own frame
struct Drawer
{
    MapBuilder& builder;
    const std::string name;
    glm::vec3 foot;
    float yaw;
    glm::quat turn;

    glm::vec3 World(const glm::vec3& local) const { return foot + turn * local; }

    // A box at `centre`, `size`, turned a further `local`
    void Box(const glm::vec3& centre, const glm::vec3& size, const Material& material, bool solid,
             const glm::quat& local = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        Transform where;
        where.position = World(centre);
        where.rotation = turn * local;
        if (solid && local == glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
        {
            builder.AddBox(name, where, size, material);
            return;
        }
        builder.AddMesh(name, where, Primitives::Box(size), material, solid);
    }
    // A round bar from one point to another (in its own frame)
    void Rod(const glm::vec3& from, const glm::vec3& to, float radius, const Material& material, bool solid, int sides = 8)
    {
        const glm::vec3 a = World(from);
        const glm::vec3 b = World(to);
        const glm::vec3 run = b - a;
        if (glm::length(run) < 1.0e-3f)
        {
            return;
        }
        Transform where;
        where.position = (a + b) * 0.5f;
        where.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run));
        builder.AddMesh(name, where, Primitives::Cylinder(radius, glm::length(run), sides), material, solid);
    }
    // A square bar from one point to another, `thick` across
    void Beam(const glm::vec3& from, const glm::vec3& to, float thick, const Material& material, bool solid)
    {
        const glm::vec3 a = World(from);
        const glm::vec3 b = World(to);
        const glm::vec3 run = b - a;
        if (glm::length(run) < 1.0e-3f)
        {
            return;
        }
        Transform where;
        where.position = (a + b) * 0.5f;
        where.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(run));
        builder.AddMesh(name, where, Primitives::Box({thick, glm::length(run), thick}), material, solid);
    }
    // Felt and not seen, between two corners
    void Solid(const glm::vec3& lo, const glm::vec3& hi)
    {
        Transform where;
        where.position = World((lo + hi) * 0.5f);
        where.rotation = turn;
        builder.AddSolid(where, hi - lo);
    }
    // One of the props' models (PropKit), seen and not felt
    void Model(const std::string& model, const glm::vec3& at, float yawed = 0.0f, const glm::vec3& scale = glm::vec3(1.0f))
    {
        Transform where;
        where.position = World(at);
        where.rotation = turn * glm::angleAxis(yawed, glm::vec3(0.0f, 1.0f, 0.0f));
        where.scale = scale;
        for (const PropKit::Part& part : PropKit::Find(model))
        {
            builder.SetShadows(part.kind != FacilityMap::Piece::Kind::Glass);
            builder.AddMesh(model, where, part.mesh, FacilityMap::PartMaterial(part.kind), false);
        }
        builder.SetShadows(true);
    }
    // Any mesh, at `centre` turned a further `local`
    void Mesh(const MeshData& mesh, const glm::vec3& centre, const glm::quat& local, const Material& material, bool solid)
    {
        Transform where;
        where.position = World(centre);
        where.rotation = turn * local;
        builder.AddMesh(name, where, mesh, material, solid);
    }
};

// The winder house behind a headframe, about the middle of its floor, its doorway at +z (structures.py)
constexpr glm::vec3 kHouse{9.0f, 5.2f, 7.0f};
constexpr float kHouseFloor = 0.12f;
constexpr float kHouseWall = 0.14f;
// The winder's drum in it: how high its axle is, how far back, and how far out the rope on it lies
constexpr float kDrumHigh = 1.5f;
constexpr float kDrumBack = 0.9f;
constexpr float kDrumRadius = 0.86f;

void WinderHouse(Drawer& d, const glm::vec3& house, uint32_t seed, SiteStructures::House* out)
{
    d.Model("headframe_house", house);
    const float x = kHouse.x * 0.5f;
    const float z = kHouse.z * 0.5f;
    const float top = kHouse.y;
    const auto solid = [&](const glm::vec3& lo, const glm::vec3& hi) { d.Solid(house + lo, house + hi); };
    solid({-x - 0.15f, -0.4f, -z - 0.15f}, {x + 0.15f, kHouseFloor, z + 0.15f});
    solid({-x, kHouseFloor, -z}, {x, top, -z + kHouseWall});
    solid({-x, kHouseFloor, -z + kHouseWall}, {-x + kHouseWall, top, z - kHouseWall});
    solid({x - kHouseWall, kHouseFloor, -z + kHouseWall}, {x, top, z - kHouseWall});
    // Its doorway, and the door run back beside it
    solid({-x, kHouseFloor, z - kHouseWall}, {1.1f, top, z});
    solid({2.7f, kHouseFloor, z - kHouseWall}, {x, top, z});
    solid({1.1f, 2.55f, z - kHouseWall}, {2.7f, top, z});
    solid({-0.62f, 0.16f, z + 0.04f}, {1.04f, 2.6f, z + 0.1f});
    solid({-x - 0.25f, top, -z - 0.25f}, {x + 0.25f, top + 0.14f, z + 0.25f});
    // The winder
    solid({-1.75f, kHouseFloor, -1.6f}, {3.55f, kHouseFloor + 0.25f, -0.2f});
    solid({-1.55f, kHouseFloor + 0.25f, -1.98f}, {1.55f, 2.58f, 0.18f});
    solid({1.55f, kHouseFloor + 0.25f, -1.45f}, {3.5f, 1.95f, -0.35f});
    solid({-1.62f, kHouseFloor, 0.52f}, {1.02f, kHouseFloor + 1.07f, 0.58f});
    solid({-2.1f, kHouseFloor, -0.6f}, {-1.9f, 1.85f, -0.4f});

    UniverseRandom draw(MixSeed(seed, 0x3117DE5ull));
    // A model with its back to a wall, `at` on the wall's inside face, `yaw` the way it faces
    const auto stand = [&](const char* model, const glm::vec2& at, float yaw) -> glm::vec3
    {
        const AABB bounds = Bounds(model);
        const glm::quat turned = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::vec3 foot = house + glm::vec3(at.x, kHouseFloor, at.y) + turned * glm::vec3(0.0f, 0.0f, -0.02f - bounds.max.z);
        d.Model(model, foot, yaw);
        const glm::vec3 size = bounds.max - bounds.min;
        if (bounds.min.y < 0.3f && size.z > 0.2f)
        {
            Transform where;
            where.position = d.World(foot + turned * ((bounds.min + bounds.max) * 0.5f));
            where.rotation = d.turn * turned;
            d.builder.AddSolid(where, size);
        }
        return foot;
    };
    const float quarter = glm::half_pi<float>();
    const float left = -x + kHouseWall;
    const float right = x - kHouseWall;
    const float front = z - kHouseWall;
    stand("console", {left, 1.0f}, -quarter);
    stand("extinguisher", {3.1f, front}, 0.0f);
    if (draw.Chance(0.7f))
    {
        stand("first_aid", {3.65f, front}, 0.0f);
    }
    if (draw.Chance(0.7f))
    {
        const glm::vec3 board = stand("noticeboard", {-1.7f, -front}, glm::pi<float>());
        for (const PropKit::Pin& pin : PropKit::Pins(draw.Next()))
        {
            d.Model(pin.name, board + glm::vec3(-pin.at.x, pin.at.y, -pin.at.z), glm::pi<float>());
        }
    }
    switch (draw.Int(0, 2))
    {
    case 0: stand("workbench", {-2.65f, front}, 0.0f); break;
    case 1: stand("shelving", {-2.65f, front}, 0.0f); break;
    default:
        stand("cabinet_a", {-3.15f, front}, 0.0f);
        stand("cabinet_b", {-2.15f, front}, 0.0f);
        break;
    }
    switch (draw.Int(0, 2))
    {
    case 0: stand("rack_a", {left, -2.4f}, -quarter); break;
    case 1:
        stand("drum_a", {left, -2.75f}, -quarter);
        stand("drum_c", {left, -2.08f}, -quarter);
        break;
    default: stand("gas_bottles", {left, -2.2f}, -quarter); break;
    }
    switch (draw.Int(0, 2))
    {
    case 0: stand("cable_reel", {right, -2.7f}, quarter); break;
    case 1: stand("drum_b", {right, -2.7f}, quarter); break;
    default: stand("jerrycan", {right, -2.6f}, quarter); break;
    }
    stand(draw.Chance(0.5f) ? "mop_bucket" : "bin", {2.0f, -front}, glm::pi<float>());

    // What is left to be found
    const bool chest = draw.Chance(0.5f);
    const glm::vec3 at = stand(chest ? "supply_chest" : "supply_rack", {right, 2.5f}, quarter);
    const std::vector<glm::vec3> spots = chest ? std::vector<glm::vec3>{{-0.2f, 0.82f, 0.02f}, {0.18f, 0.82f, 0.04f}}
                                               : std::vector<glm::vec3>{{0.14f, 0.624f, -0.02f}, {-0.2f, 1.064f, -0.02f}, {0.25f, 1.544f, 0.0f}};
    const int first = draw.Int(0, static_cast<int>(spots.size()) - 1);
    const int count = draw.Int(1, 2);
    const bool crate = draw.Chance(0.5f);
    const int mood = draw.Int(0, 9);
    // Two strip lights hung from its roof
    const glm::vec3 lamps[] = {{-2.7f, 4.4f, 0.9f}, {2.6f, 4.4f, 0.9f}};
    for (const glm::vec3& lamp : lamps)
    {
        for (const float s : {-0.4f, 0.4f})
        {
            d.Rod(house + lamp + glm::vec3(s, 0.0f, 0.0f), house + glm::vec3(lamp.x + s, top, lamp.z), 0.008f, Part(FacilityMap::Piece::Kind::DarkSteel), false, 6);
        }
    }
    if (out == nullptr)
    {
        return;
    }
    const glm::quat turned = glm::angleAxis(quarter, glm::vec3(0.0f, 1.0f, 0.0f));
    for (int k = 0; k < count; ++k)
    {
        const int pick = draw.Int(0, 99);
        out->items.push_back({pick < 40 ? "battery" : pick < 75 ? "flare" : "medkit", 1, d.World(at + turned * spots[static_cast<size_t>(first + k) % spots.size()])});
    }
    if (crate)
    {
        out->crates.push_back({d.World(house + glm::vec3(right - 0.26f, kHouseFloor, 1.3f)), d.yaw + quarter});
    }
    for (const glm::vec3& lamp : lamps)
    {
        out->lamps.push_back(d.World(house + lamp));
    }
    out->mood = mood < 5 ? LightMood::Steady : mood < 8 ? LightMood::Flicker : LightMood::Failing;
    const glm::vec3 a = d.World(house + glm::vec3(-x, -0.1f, -z));
    const glm::vec3 b = d.World(house + glm::vec3(x, top, z));
    out->low = glm::min(a, b);
    out->high = glm::max(a, b);
}

// A mine's headframe over its shaft
void Headframe(Drawer& d, const glm::vec3& size, const SiteStructures::Materials& m, uint32_t seed, SiteStructures::House* out)
{
    const float high = size.y;
    const float base = std::min(size.x, size.z) * 0.5f;
    const float top = base * 0.45f;
    const auto leg = [&](int k, float y)
    {
        const float sx = (k & 1) ? 1.0f : -1.0f;
        const float sz = (k & 2) ? 1.0f : -1.0f;
        const float r = glm::mix(base, top, y / high);
        return glm::vec3(sx * r, y, sz * r);
    };
    // The collar, and a grating over the shaft
    d.Box({0.0f, 0.15f, 0.0f}, {base * 1.4f, 0.3f, base * 1.4f}, m.concrete, true);
    const float mouth = base * 0.45f;
    d.Box({0.0f, 0.304f, 0.0f}, {mouth * 2.0f, 0.008f, mouth * 2.0f}, m.dark, false);
    for (const float s : {-1.0f, 1.0f})
    {
        d.Box({s * (mouth + 0.06f), 0.36f, 0.0f}, {0.12f, 0.12f, mouth * 2.0f + 0.24f}, m.steel, false);
        d.Box({0.0f, 0.36f, s * (mouth + 0.06f)}, {mouth * 2.0f, 0.12f, 0.12f}, m.steel, false);
    }
    const int bars = static_cast<int>(mouth * 2.0f / 0.12f);
    for (int k = 1; k < bars; ++k)
    {
        const float x = -mouth + mouth * 2.0f * static_cast<float>(k) / static_cast<float>(bars);
        d.Box({x, 0.385f, 0.0f}, {0.02f, 0.05f, mouth * 2.0f}, m.steel, false);
    }
    for (const float z : {-0.5f, 0.5f})
    {
        d.Box({0.0f, 0.37f, z * mouth}, {mouth * 2.0f, 0.03f, 0.05f}, m.steel, false);
    }
    d.Solid({-mouth - 0.12f, 0.3f, -mouth - 0.12f}, {mouth + 0.12f, 0.41f, mouth + 0.12f});
    const int panels = std::max(4, static_cast<int>(high / 3.0f));
    for (int k = 0; k < 4; ++k)
    {
        const int next = k == 0 ? 1 : k == 1 ? 3 : k == 3 ? 2 : 0; // round the four corners
        for (int p = 0; p < panels; ++p)
        {
            const float y0 = 0.3f + (high - 0.3f) * static_cast<float>(p) / static_cast<float>(panels);
            const float y1 = 0.3f + (high - 0.3f) * static_cast<float>(p + 1) / static_cast<float>(panels);
            d.Beam(leg(k, y0), leg(k, y1), 0.3f, m.steel, true);
            d.Beam(leg(k, y1), leg(next, y1), 0.14f, m.steel, false);
            d.Beam(p % 2 == 0 ? leg(k, y0) : leg(next, y0), p % 2 == 0 ? leg(next, y1) : leg(k, y1), 0.08f, m.steel, false);
        }
        d.Box(leg(k, 0.3f) + glm::vec3(0.0f, -0.13f, 0.0f), {0.8f, 0.34f, 0.8f}, m.concrete, true); // Proud of the collar it meets
    }
    // The deck at its top, a rail round it, and the wheels on it
    d.Box({0.0f, high + 0.1f, 0.0f}, {top * 2.4f, 0.2f, top * 2.6f}, m.steel, true);
    for (const float s : {-1.0f, 1.0f})
    {
        for (const float y : {0.65f, 1.1f})
        {
            d.Rod({-top * 1.2f, high + 0.2f + y, s * top * 1.3f}, {top * 1.2f, high + 0.2f + y, s * top * 1.3f}, 0.025f, m.hazard, false);
            d.Rod({s * top * 1.2f, high + 0.2f + y, -top * 1.3f}, {s * top * 1.2f, high + 0.2f + y, top * 1.3f}, 0.025f, m.hazard, false);
        }
        for (const float t : {-1.0f, 0.0f, 1.0f})
        {
            d.Rod({t * top * 1.2f, high + 0.2f, s * top * 1.3f}, {t * top * 1.2f, high + 1.3f, s * top * 1.3f}, 0.025f, m.hazard, false);
        }
        d.Rod({s * top * 1.2f, high + 0.2f, 0.0f}, {s * top * 1.2f, high + 1.3f, 0.0f}, 0.025f, m.hazard, false);
    }
    const float wheel = std::max(1.2f, top * 0.8f);
    const glm::quat edgeOn = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)); // its axle along x
    const glm::vec3 axle{0.0f, high + 0.4f + wheel, 0.0f};
    constexpr float kApart = 0.45f;
    constexpr int kRim = 32;
    for (const float x : {-kApart, kApart})
    {
        const glm::vec3 hub = axle + glm::vec3(x, 0.0f, 0.0f);
        // A grooved rim: the groove's floor and a lip either side of it
        for (int s = 0; s < kRim; ++s)
        {
            const float a = glm::two_pi<float>() * (static_cast<float>(s) + 0.5f) / static_cast<float>(kRim);
            const float length = 2.0f * wheel * std::tan(glm::pi<float>() / static_cast<float>(kRim));
            const glm::quat round = glm::angleAxis(a, glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::vec3 up = round * glm::vec3(0.0f, 1.0f, 0.0f);
            d.Box(hub + up * (wheel - 0.07f), {0.16f, 0.1f, length}, m.hazard, false, round);
            for (const float side : {-0.065f, 0.065f})
            {
                d.Box(hub + up * (wheel + 0.02f) + glm::vec3(side, 0.0f, 0.0f), {0.03f, 0.08f, length * 1.04f}, m.hazard, false, round);
            }
        }
        for (int s = 0; s < 6; ++s)
        {
            const float a = glm::two_pi<float>() * static_cast<float>(s) / 6.0f;
            d.Beam(hub, hub + glm::vec3(0.0f, std::cos(a) * (wheel - 0.1f), std::sin(a) * (wheel - 0.1f)), 0.07f, m.hazard, false);
        }
        d.Mesh(Primitives::Cylinder(0.2f, 0.22f, 20), hub, edgeOn, m.hazard, false);
    }
    d.Mesh(Primitives::Cylinder(0.09f, 2.0f * kApart + 0.9f, 14), axle, edgeOn, m.steel, false);
    for (const float x : {-kApart - 0.4f, 0.0f, kApart + 0.4f})
    {
        for (const float z : {-0.6f, 0.6f})
        {
            d.Beam({x, high + 0.2f, z}, axle + glm::vec3(x, -0.05f, z * 0.1f), 0.12f, m.steel, false);
        }
        d.Box(axle + glm::vec3(x, 0.0f, 0.0f), {0.2f, 0.3f, 0.36f}, m.paint, false);
    }
    const glm::vec3 house{0.0f, 0.0f, -SiteStructures::HouseBack(size)};
    WinderHouse(d, house, seed, out);
    for (const float s : {-1.0f, 1.0f})
    {
        const glm::vec3 from{s * top, high, -top};
        const glm::vec3 to{s * base * 1.2f, 0.3f, -high * 0.55f};
        d.Beam(from, to, 0.3f, m.steel, true);
        d.Box(to + glm::vec3(0.0f, -0.15f, 0.0f), {0.9f, 0.3f, 0.9f}, m.concrete, true);
        // A rope off the top of the drum, over its wheel and down the shaft
        const glm::vec3 hub = axle + glm::vec3(s * kApart, 0.0f, 0.0f);
        const glm::vec3 drum = house + glm::vec3(s * kApart, kDrumHigh, -kDrumBack);
        const glm::vec3 run = hub - drum;
        const glm::vec3 along = glm::normalize(run);
        const glm::vec3 over{0.0f, along.z, -along.y};
        const float lean = (kDrumRadius - wheel) / glm::length(run);
        const glm::vec3 off = over * std::sqrt(1.0f - lean * lean) + along * lean;
        d.Rod(drum + off * kDrumRadius, hub + off * wheel, 0.028f, m.dark, false, 8);
        // Laid round the wheel from there to its front
        const float first = std::atan2(off.z, off.y);
        glm::vec3 last = hub + off * wheel;
        for (int k = 1; k <= 12; ++k)
        {
            const float a = glm::mix(first, glm::half_pi<float>(), static_cast<float>(k) / 12.0f);
            const glm::vec3 next = hub + glm::vec3(0.0f, std::cos(a), std::sin(a)) * wheel;
            d.Rod(last, next, 0.028f, m.dark, false, 8);
            last = next;
        }
        d.Rod(last, {last.x, 0.4f, last.z}, 0.028f, m.dark, false, 8);
    }
}

// Broken rock heaped where it was tipped
void SpoilHeap(Drawer& d, const glm::vec3& size, const SiteStructures::Materials& m)
{
    const float r = size.x * 0.5f;
    d.Mesh(Primitives::Frustum(r, r * 0.18f, size.y, 14), {0.0f, size.y * 0.5f - 0.2f, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.rock, true);
    d.Mesh(Primitives::Frustum(r * 0.6f, r * 0.1f, size.y * 0.6f, 12), {r * 0.75f, size.y * 0.3f - 0.2f, r * 0.3f},
           glm::angleAxis(0.7f, glm::vec3(0.0f, 1.0f, 0.0f)), m.rock, true);
    d.Mesh(Primitives::Frustum(r * 0.5f, r * 0.12f, size.y * 0.45f, 12), {-r * 0.6f, size.y * 0.22f - 0.2f, -r * 0.55f},
           glm::angleAxis(1.9f, glm::vec3(0.0f, 1.0f, 0.0f)), m.rock, true);
}

// A pipe rack along x: a bent at each joint, what runs between, and every pipe turned down at its ends (structures.py)
void PipeRack(Drawer& d, const glm::vec3& size)
{
    constexpr float kBay = 4.0f;
    const int bays = std::max(1, static_cast<int>(std::round(size.x / kBay)));
    const float length = size.x / static_cast<float>(bays);
    const float half = size.x * 0.5f;
    for (int i = 0; i <= bays; ++i)
    {
        const float x = -half + length * static_cast<float>(i);
        d.Model("pipe_rack_bent", {x, 0.0f, 0.0f});
        for (const float z : {-1.5f, 1.5f})
        {
            d.Solid({x - 0.35f, -0.3f, z - 0.35f}, {x + 0.35f, 0.25f, z + 0.35f});
            d.Solid({x - 0.125f, 0.25f, z - 0.125f}, {x + 0.125f, 6.0f, z + 0.125f});
        }
        if (i < bays)
        {
            d.Model("pipe_rack_bay", {x + length * 0.5f, 0.0f, 0.0f}, 0.0f, {length / kBay, 1.0f, 1.0f});
            d.Solid({x, 3.2f, -1.6f}, {x + length, 3.3f, 2.32f});
        }
    }
    d.Model("pipe_rack_end_a", {-half, 0.0f, 0.0f});
    d.Model("pipe_rack_end_b", {half, 0.0f, 0.0f});
    for (const float s : {-1.0f, 1.0f})
    {
        const float a = s * (half + 0.5f);
        const float b = s * (half + 1.7f);
        d.Solid({std::min(a, b), 0.0f, -1.35f}, {std::max(a, b), 3.4f, 1.24f});
    }
}

// A refinery's flare stack
void FlareStack(Drawer& d, const glm::vec3& size, const SiteStructures::Materials& m)
{
    const float high = size.y;
    const float r = size.x * 0.5f;
    d.Box({0.0f, 0.4f, 0.0f}, {r * 5.0f, 0.8f, r * 5.0f}, m.concrete, true);
    d.Mesh(Primitives::Cylinder(r, high - 0.8f, 16), {0.0f, 0.8f + (high - 0.8f) * 0.5f, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.paint, true);
    for (float y = 4.0f; y < high - 2.0f; y += 4.0f)
    {
        d.Mesh(Primitives::Cylinder(r + 0.04f, 0.12f, 16), {0.0f, y, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.hazard, false);
    }
    d.Mesh(Primitives::Cylinder(r + 0.9f, 0.12f, 16), {0.0f, high - 2.5f, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.steel, false);
    for (int k = 0; k < 8; ++k)
    {
        const float a = glm::two_pi<float>() * static_cast<float>(k) / 8.0f;
        d.Beam({std::cos(a) * (r + 0.85f), high - 2.5f, std::sin(a) * (r + 0.85f)}, {std::cos(a) * (r + 0.85f), high - 1.4f, std::sin(a) * (r + 0.85f)},
               0.04f, m.steel, false);
    }
    // The tip and its flame
    d.Mesh(Primitives::Frustum(r * 1.3f, r, 0.6f, 16), {0.0f, high + 0.3f, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.steel, false);
    d.Mesh(Primitives::Frustum(r * 1.1f, 0.05f, r * 6.0f, 12), {0.0f, high + 0.6f + r * 3.0f, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.glow, false);
    for (int k = 0; k < 3; ++k)
    {
        const float a = glm::two_pi<float>() * static_cast<float>(k) / 3.0f + 0.4f;
        const glm::vec3 anchor{std::cos(a) * high * 0.5f, 0.0f, std::sin(a) * high * 0.5f};
        d.Box(anchor + glm::vec3(0.0f, 0.2f, 0.0f), {0.8f, 0.4f, 0.8f}, m.concrete, true);
        d.Rod({0.0f, high * 0.7f, 0.0f}, anchor + glm::vec3(0.0f, 0.4f, 0.0f), 0.015f, m.dark, false, 5);
    }
}

// A low concrete wall round a tank farm, to hold what spills
void Bund(Drawer& d, const glm::vec3& size, const SiteStructures::Materials& m)
{
    const float hx = size.x * 0.5f;
    const float hz = size.z * 0.5f;
    const float high = size.y;
    constexpr float kWall = 0.3f;
    d.Box({0.0f, high * 0.5f, -hz}, {size.x + kWall, high, kWall}, m.concrete, true);
    d.Box({0.0f, high * 0.5f, hz}, {size.x + kWall, high, kWall}, m.concrete, true);
    d.Box({-hx, high * 0.5f, 0.0f}, {kWall, high, size.z - kWall}, m.concrete, true);
    d.Box({hx, high * 0.5f, 0.0f}, {kWall, high, size.z - kWall}, m.concrete, true);
    for (int s = 0; s < 3; ++s)
    {
        const float h = high * static_cast<float>(s + 1) / 3.0f;
        d.Box({0.0f, h * 0.5f, -hz - kWall * 0.5f - 0.3f * static_cast<float>(3 - s)}, {1.2f, h, 0.3f}, m.concrete, true);
        d.Box({0.0f, h * 0.5f, -hz + kWall * 0.5f + 0.3f * static_cast<float>(3 - s)}, {1.2f, h, 0.3f}, m.concrete, true);
    }
}

// A gantry crane over the containers, modelled 18 by 9 and 11 high
void Gantry(Drawer& d, const glm::vec3& size, House* house)
{
    d.Model("gantry", glm::vec3(0.0f));
    const float hx = size.x * 0.5f;
    const float hz = size.z * 0.5f;
    for (const float x : {-hx, hx})
    {
        d.Solid({x - 0.31f, 1.12f, -hz - 1.2f}, {x + 0.31f, 1.6f, hz + 1.2f});
        for (const float z : {-hz, hz})
        {
            d.Solid({x - 0.33f, 0.0f, z - 1.34f}, {x + 0.33f, 1.12f, z + 1.34f});
            d.Solid({x - 0.26f, 1.6f, z - 0.32f}, {x + 0.26f, size.y, z + 0.32f});
        }
    }
    for (const float z : {-1.7f, 1.7f})
    {
        d.Solid({-hx - 0.7f, size.y, z - 0.28f}, {hx + 0.7f, size.y + 0.95f, z + 0.28f});
    }
    d.Solid({-hx - 1.25f, 1.0f, -1.3f}, {-hx - 0.31f, 2.35f, 1.3f});
    // The walk down the side of a girder, its rails, open at the +x end for its ladder
    constexpr float kWalk = 1.98f;
    constexpr float kWide = 1.0f;
    const float deck = size.y + 0.94f;
    d.Solid({-hx - 0.6f, size.y + 0.9f, kWalk}, {hx + 0.85f, deck, kWalk + kWide});
    d.Solid({-hx - 0.6f, deck, kWalk}, {hx + 0.57f, deck + 1.07f, kWalk + 0.06f});
    d.Solid({-hx - 0.6f, deck, kWalk + kWide - 0.06f}, {hx + 0.57f, deck + 1.07f, kWalk + kWide});
    d.Solid({-hx - 0.6f, deck, kWalk}, {-hx - 0.54f, deck + 1.07f, kWalk + kWide});
    if (house != nullptr)
    {
        // Climbed facing -x, the walk behind its top
        Ladder ladder;
        ladder.out = d.turn * glm::vec3(1.0f, 0.0f, 0.0f);
        ladder.foot = d.World({hx + 0.95f - Ladder::kRungOut, 0.0f, kWalk + kWide * 0.5f});
        ladder.height = deck;
        ladder.width = 0.46f;
        house->ladders.push_back(ladder);
    }
}

// Solar panels in rows along x, up towards -z
void SolarArray(Drawer& d, const glm::vec3& size)
{
    constexpr float kBay = 4.0f;
    const int bays = std::max(1, static_cast<int>(std::round(size.x / kBay)));
    const int rows = std::max(1, static_cast<int>(std::round(size.z / 4.0f)));
    for (int row = 0; row < rows; ++row)
    {
        const float z = (static_cast<float>(row) - static_cast<float>(rows - 1) * 0.5f) * 4.0f;
        for (int i = 0; i < bays; ++i)
        {
            const float x = (static_cast<float>(i) - static_cast<float>(bays - 1) * 0.5f) * kBay;
            d.Model("solar_bay", {x, 0.0f, z});
            for (const float post : {-1.0f, 1.0f})
            {
                d.Solid({x + post - 0.06f, -0.3f, z - 0.26f}, {x + post + 0.06f, 1.4f, z - 0.14f});
            }
            // The panels, leaning as they do
            constexpr float kLean = 28.0f * glm::pi<float>() / 180.0f;
            Transform where;
            where.rotation = d.turn * glm::angleAxis(kLean, glm::vec3(1.0f, 0.0f, 0.0f));
            where.position = d.World({x, 1.41f, z}) + where.rotation * glm::vec3(0.0f, 0.045f, 0.0f);
            d.builder.AddSolid(where, {kBay, 0.09f, 3.31f});
        }
    }
}

// A dish antenna on its pedestal
void Dish(Drawer& d, const glm::vec3& size, const SiteStructures::Materials& m)
{
    const float radius = size.x * 0.5f;
    const float depth = radius * 0.3f;
    const float pedestal = size.y * 0.45f;
    const glm::quat upright(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::quat alongX = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    d.Box({0.0f, 0.2f, 0.0f}, {radius * 1.2f, 0.4f, radius * 1.2f}, m.concrete, true);
    const float top = 0.4f + pedestal;
    d.Mesh(Primitives::Cylinder(0.7f, pedestal, 16), {0.0f, 0.4f + pedestal * 0.5f, 0.0f}, upright, m.paint, true);
    // What is up on the pedestal is no roof over the ground round its foot
    d.builder.SetBlocksSky(false);
    d.Box({0.0f, top + 0.25f, 0.0f}, {1.9f, 0.5f, 1.4f}, m.paint, false);
    const glm::vec3 axle{0.0f, top + 1.5f, 0.0f};
    for (const float x : {-0.8f, 0.8f})
    {
        d.Box({x, (top + 0.5f + axle.y + 0.25f) * 0.5f, 0.0f}, {0.24f, axle.y + 0.25f - top - 0.5f, 0.6f}, m.paint, false);
    }
    d.Mesh(Primitives::Cylinder(0.15f, 1.9f, 12), axle, alongX, m.steel, false);
    // The dish opens along its +y
    const glm::quat raise = glm::angleAxis(-0.75f, glm::vec3(1.0f, 0.0f, 0.0f));
    const auto along = [&](float out) { return axle + raise * glm::vec3(0.0f, out, 0.0f); };
    constexpr float kBack = 0.55f; // the dish's middle, out along it from the axle
    d.Mesh(Primitives::Cylinder(0.45f, kBack + 0.06f + 0.25f, 16), along((kBack + 0.06f - 0.25f) * 0.5f), raise, m.paint, false);
    d.Mesh(FacilityOutside::Dish(radius, depth, 32), along(kBack + depth), raise, m.paint, false);
    // The feed at the focus
    const float focus = kBack + radius * radius / (4.0f * depth);
    d.Mesh(Primitives::Cylinder(0.2f, 0.5f, 10), along(focus), raise, m.steel, false);
    for (int k = 0; k < 3; ++k)
    {
        const float a = glm::two_pi<float>() * static_cast<float>(k) / 3.0f;
        const float r = radius * 0.92f;
        const glm::vec3 rim = axle + raise * glm::vec3(std::cos(a) * r, kBack + depth * (r * r) / (radius * radius), std::sin(a) * r);
        d.Rod(rim, along(focus - 0.2f), 0.04f, m.steel, false, 6);
    }
    d.builder.SetBlocksSky(true);
}

// A fence round a rectangle in one of three heights, a gate in its -z side standing open
void Fence(Drawer& d, const glm::vec3& size)
{
    const float hx = size.x * 0.5f;
    const float hz = size.z * 0.5f;
    const std::string kind = size.y < 1.7f ? "fence_low_" : size.y < 2.6f ? "fence_mid_" : "fence_tall_";
    const float high = size.y < 1.7f ? 1.2f : size.y < 2.6f ? 2.2f : 3.0f;
    // A pair of wide leaves to a big one, one leaf to a small one
    const bool wide = size.x >= 13.0f;
    const float leaf = wide ? 1.6f : 1.1f;
    const float gate = leaf * (wide ? 2.0f : 1.0f) + 0.08f;
    const auto run = [&](const glm::vec3& a, const glm::vec3& b, bool last)
    {
        const float length = glm::distance(a, b);
        const glm::vec3 way = (b - a) / length;
        const float yaw = std::atan2(-way.z, way.x);
        const int panels = std::max(1, static_cast<int>(std::round(length / 2.5f)));
        for (int i = 0; i < panels + (last ? 1 : 0); ++i)
        {
            const glm::vec3 at = a + way * (length * static_cast<float>(i) / static_cast<float>(panels));
            d.Model(kind + "post", at, yaw);
            if (i < panels)
            {
                d.Model(kind + "panel", at, yaw, {length / static_cast<float>(panels) / 2.5f, 1.0f, 1.0f});
            }
        }
        Transform solid;
        solid.position = d.World((a + b) * 0.5f + glm::vec3(0.0f, high * 0.5f, 0.0f));
        solid.rotation = d.turn * glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        d.builder.AddSolid(solid, {length, high, 0.08f});
    };
    // Round it, each side seen from outside
    const float g = gate * 0.5f;
    run({g, 0.0f, -hz}, {hx, 0.0f, -hz}, false);
    run({hx, 0.0f, -hz}, {hx, 0.0f, hz}, false);
    run({hx, 0.0f, hz}, {-hx, 0.0f, hz}, false);
    run({-hx, 0.0f, hz}, {-hx, 0.0f, -hz}, false);
    run({-hx, 0.0f, -hz}, {-g, 0.0f, -hz}, true);
    const auto hang = [&](float x, float yaw)
    {
        const glm::vec3 at{x, 0.0f, -hz + 0.045f};
        d.Model(kind + "gate", at, yaw, {leaf, 1.0f, 1.0f});
        const glm::quat turned = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        Transform solid;
        solid.position = d.World(at + turned * glm::vec3(leaf * 0.5f, high * 0.5f, 0.0f));
        solid.rotation = d.turn * turned;
        d.builder.AddSolid(solid, {leaf, high, 0.06f});
    };
    hang(-g + 0.035f, -1.75f);
    if (wide)
    {
        hang(g - 0.035f, glm::pi<float>() + 1.45f);
    }
}

// A weather station
void WeatherStation(Drawer& d, const glm::vec3& size, const SiteStructures::Materials& m)
{
    const float high = size.y;
    d.Box({0.0f, 0.15f, 0.0f}, {0.8f, 0.3f, 0.8f}, m.concrete, true);
    d.Mesh(Primitives::Cylinder(0.05f, high, 10), {0.0f, high * 0.5f, 0.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.steel, true);
    // The box strapped to the mast, its back against it
    d.Box({0.0f, high * 0.45f, 0.149f}, {0.3f, 0.4f, 0.2f}, m.paint, false);
    d.Box({0.0f, high * 0.65f, -0.25f}, {0.6f, 0.03f, 0.45f}, m.dark, false, glm::angleAxis(0.6f, glm::vec3(1.0f, 0.0f, 0.0f)));
    d.Beam({0.0f, high * 0.65f, 0.0f}, {0.0f, high * 0.65f, -0.25f}, 0.03f, m.steel, false);
    d.Beam({-0.45f, high, 0.0f}, {0.45f, high, 0.0f}, 0.03f, m.steel, false);
    d.Beam({-0.45f, high, 0.0f}, {-0.45f, high + 0.12f, 0.0f}, 0.012f, m.steel, false);
    d.Beam({0.45f, high, 0.0f}, {0.45f, high + 0.15f, 0.0f}, 0.012f, m.steel, false);
    d.Box({-0.45f, high + 0.12f, 0.0f}, {0.03f, 0.03f, 0.5f}, m.steel, false);
    d.Box({-0.45f, high + 0.12f, -0.25f}, {0.02f, 0.15f, 0.15f}, m.steel, false);
    for (int k = 0; k < 3; ++k)
    {
        const float a = glm::two_pi<float>() * static_cast<float>(k) / 3.0f;
        const glm::vec3 cup{0.45f + std::cos(a) * 0.15f, high + 0.15f, std::sin(a) * 0.15f};
        d.Beam({0.45f, high + 0.15f, 0.0f}, cup, 0.01f, m.steel, false);
        d.Mesh(Primitives::Sphere(0.04f, 8, 6), cup, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), m.paint, false);
    }
}

} // namespace

bool Is(SitePlan::BlockKind kind)
{
    switch (kind)
    {
    case Kind::Headframe:
    case Kind::SpoilHeap:
    case Kind::PipeRack:
    case Kind::FlareStack:
    case Kind::Bund:
    case Kind::Gantry:
    case Kind::SolarArray:
    case Kind::Dish:
    case Kind::Fence:
    case Kind::WeatherStation: return true;
    default: return false;
    }
}

float HouseBack(const glm::vec3& size) { return size.y * 0.75f + 4.0f; }

void Build(const SitePlan::Block& block, const glm::vec3& foot, MapBuilder& builder, const Materials& made, uint32_t seed, House* house)
{
    Drawer d{builder, NameOf(block.kind), foot, block.yaw, glm::angleAxis(block.yaw, glm::vec3(0.0f, 1.0f, 0.0f))};
    switch (block.kind)
    {
    case Kind::Headframe: Headframe(d, block.size, made, seed, house); break;
    case Kind::SpoilHeap: SpoilHeap(d, block.size, made); break;
    case Kind::PipeRack: PipeRack(d, block.size); break;
    case Kind::FlareStack: FlareStack(d, block.size, made); break;
    case Kind::Bund: Bund(d, block.size, made); break;
    case Kind::Gantry: Gantry(d, block.size, house); break;
    case Kind::SolarArray: SolarArray(d, block.size); break;
    case Kind::Dish: Dish(d, block.size, made); break;
    case Kind::Fence: Fence(d, block.size); break;
    case Kind::WeatherStation: WeatherStation(d, block.size, made); break;
    default: break;
    }
}

} // namespace SiteStructures
} // namespace pred
