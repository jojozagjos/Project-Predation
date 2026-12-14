#include "Engine/Core/Paths.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/World/Cargo.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/Outpost.h"
#include "Game/World/OutpostInteriors.h"
#include "Game/World/ShipMap.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/SiteMap.h"
#include "Game/World/SitePlan.h"
#include "Game/World/Vehicles.h"
#include "Game/World/WorldObjects.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <tuple>

using namespace pred;

namespace
{

// The ship is modelled (Assets/Models/Ships): found where the game finds it.
void UseAssets()
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
}

struct Aboard
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    InteractionSystem interactions;
    ItemDatabase items;
    ShipMap ship;
    WorldObjects world;

    Aboard()
    {
        UseAssets();
        PhysicsWorld::Settings settings;
        settings.workerThreads = 2;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        REQUIRE(items.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json"));
        ship.Build(scene, meshes, physics, nullptr);
    }
};

} // namespace

TEST_CASE("The ship, and the lockers and crates put aboard it, are inside nothing", "[ship]")
{
    Aboard aboard;
    REQUIRE(aboard.ship.Built());
    aboard.world.AddFacility(aboard.scene, aboard.meshes, aboard.physics, aboard.interactions, aboard.items, aboard.ship.Placements());
    const std::vector<PhysicsWorld::StaticOverlap> overlaps = aboard.physics.FindStaticOverlaps(0.01f);
    for (const PhysicsWorld::StaticOverlap& overlap : overlaps)
    {
        const glm::vec3 at = overlap.position - ShipMap::ToWorld(glm::vec3(0.0f));
        UNSCOPED_INFO("overlap at " << at.x << " " << at.y << " " << at.z << " by " << overlap.penetration);
    }
    CHECK(overlaps.empty());
    // (One locker, clear of everything: you, 2026-12-07.)
    CHECK(aboard.ship.Placements().lockers.size() == 1);
    CHECK(aboard.ship.Placements().ammoCrates.size() == 2);
    // Nothing is laid out on the benches: the kit is drawn at the loadout locker.
    CHECK(aboard.ship.Placements().items.empty());
}

TEST_CASE("Everybody arrives aboard standing on the ops room's floor", "[ship]")
{
    Aboard aboard;
    for (uint8_t player = 0; player < 8; ++player)
    {
        INFO("player " << static_cast<int>(player));
        const glm::vec3 spawn = aboard.ship.Spawn(player);
        const RayHit floor = aboard.physics.RayCastStatic(spawn + glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 3.0f);
        REQUIRE(floor.hit);
        CHECK(std::abs(floor.position.y - (ShipSpec::kOrigin.y + ShipSpec::kDeck)) < 0.05f);
        // Nothing overhead but the ceiling, well above a head.
        const RayHit above = aboard.physics.RayCastStatic(spawn + glm::vec3(0.0f, 0.2f, 0.0f), {0.0f, 1.0f, 0.0f}, 10.0f);
        REQUIRE(above.hit);
        CHECK(above.distance > 2.3f);
        CHECK(aboard.ship.Contains(spawn));
    }
    // And the ship is well away from everywhere else.
    CHECK_FALSE(aboard.ship.Contains({0.0f, 0.0f, 0.0f}));
    CHECK_FALSE(aboard.ship.Contains({250.0f, 0.0f, 40.0f}));
}

TEST_CASE("The loadout locker is the first thing seen coming into the loadout room, its screen on its face", "[ship]")
{
    Aboard aboard;
    const CinePose locker = aboard.ship.LoadoutLocker();
    // In the loadout room, to starboard of the corridor, at the height of a face.
    const glm::vec3 local = locker.position - ShipSpec::kOrigin;
    CHECK(local.x > 1.0f);
    CHECK(local.z > -4.0f);
    CHECK(local.z < 3.5f);
    CHECK(local.y > 1.2f);
    CHECK(local.y < 1.8f);
    // Facing into the room, towards the door.
    const glm::vec3 facing = locker.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    CHECK(facing.x < -0.99f);
    // And nothing between the doorway and it: a look straight in from the corridor lands on its face.
    const glm::vec3 doorway = ShipSpec::kOrigin + glm::vec3(0.5f, local.y, local.z);
    const RayHit look = aboard.physics.RayCastStatic(doorway, {1.0f, 0.0f, 0.0f}, 20.0f);
    REQUIRE(look.hit);
    CHECK(std::abs(look.position.x - locker.position.x) < 0.05f);
}

TEST_CASE("The navigation console stands by the pilots, in the cockpit, facing where people come in", "[ship]")
{
    Aboard aboard;
    const CinePose console = aboard.ship.BriefingConsole();
    const glm::vec3 local = console.position - ShipSpec::kOrigin;
    // Forward of the meeting room's screens, just aft of the seats (you, 2026-12-13: the map closer to the driving).
    float width = 0.0f;
    CHECK(aboard.ship.BriefingScreen(0, width).position.z > console.position.z);
    CHECK(width > 1.5f);
    CHECK(std::abs(local.x) < 1.0f);
    CHECK(local.z > -17.5f);
    CHECK(local.z < -13.0f);
    // Its front (-z of its own) looks into the room, and there is floor to stand on there with nothing in the way.
    const glm::vec3 front = console.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    CHECK(front.z > 0.99f);
    const glm::vec3 standing = console.position + front * 1.2f + glm::vec3(0.0f, 1.0f, 0.0f);
    const RayHit floor = aboard.physics.RayCastStatic(standing, {0.0f, -1.0f, 0.0f}, 2.0f);
    REQUIRE(floor.hit);
    CHECK(std::abs(floor.position.y - console.position.y) < 0.05f);
    const RayHit up = aboard.physics.RayCastStatic(standing, {0.0f, 1.0f, 0.0f}, 3.0f);
    CHECK((!up.hit || up.distance > 1.5f));
}

TEST_CASE("The shuttle stands on the closed bay doors, which swing down out of its way", "[ship]")
{
    Aboard aboard;
    // Standing in the hangar, on its floor.
    const glm::vec3 home = aboard.ship.Shuttle().Home().position;
    CHECK(aboard.ship.InHangar(home + glm::vec3(0.0f, 1.0f, 0.0f)));
    const RayHit under = aboard.physics.RayCastStatic(home + glm::vec3(1.3f, 0.2f, -2.0f), {0.0f, -1.0f, 0.0f}, 2.0f);
    REQUIRE(under.hit);
    CHECK(std::abs(under.position.y - home.y) < 0.05f);

    // Open, each leaf hangs down under the floor: its inner edge metres below where it lay.
    const ModelAsset doors = Vehicles::BayDoorsModel();
    const AnimationClip* opening = doors.FindClip("doors_opening");
    REQUIRE(opening != nullptr);
    for (const char* leaf : {"door_left", "door_right"})
    {
        INFO(leaf);
        const auto part = std::find_if(doors.parts.begin(), doors.parts.end(), [&](const ModelPart& p) { return p.name == leaf; });
        REQUIRE(part != doors.parts.end());
        const float inner = part->position.x < 0.0f ? part->size.x * 0.5f : -part->size.x * 0.5f;
        const glm::vec4 closed = doors.PartMatrixAt(*part, nullptr, 0.0f) * glm::vec4(inner, 0.0f, 0.0f, 1.0f);
        const glm::vec4 open = doors.PartMatrixAt(*part, opening, opening->duration) * glm::vec4(inner, 0.0f, 0.0f, 1.0f);
        CHECK(std::abs(closed.y + 0.15f) < 0.05f);
        CHECK(open.y < -3.5f);
        // And out of the middle, where the shuttle falls through.
        CHECK(std::abs(open.x) > 3.5f);
    }
}

TEST_CASE("The shuttle bay is sealed before its air is pumped out, and nobody is ever shut out of it", "[ship][bay]")
{
    // You, 2026-12-07: the shuttle leaving must never open the ship to space. The bay's pressure doors shut and lock first, it is
    // pumped down only once they are shut, and they open again only once it is full.
    Aboard aboard;
    ShipMap& ship = aboard.ship;
    const auto run = [&](float seconds, bool blocked, bool settle)
    {
        for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f)
        {
            ship.UpdateBay(aboard.scene, aboard.meshes, 1.0f / 60.0f, blocked, settle);
        }
    };
    // Through the forward doorway, crew section to bay, at chest height: open or not.
    const auto through = [&]()
    {
        const glm::vec3 from = ShipMap::ToWorld({0.0f, 1.3f, 1.5f});
        // (Not as far as the shuttle's nose, a metre into the bay.)
        return !aboard.physics.RayCast(from, {0.0f, 0.0f, 1.0f}, 2.6f).hit;
    };
    run(0.5f, false, true);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK_FALSE(ship.BayLocked());
    CHECK(through());

    // Sealed and told to pump out: nothing goes until both doors are shut.
    ship.SealBay();
    ship.PumpBay(true, 3.0f);
    run(0.8f, false, false);
    CHECK(ship.BayPressure() == 1.0f);
    run(6.0f, false, false);
    CHECK(ship.BayDoorsShut());
    CHECK(ship.BayPressure() == 0.0f);
    CHECK_FALSE(through());
    // Empty, somebody at the door does not open it.
    run(1.0f, true, false);
    CHECK_FALSE(through());

    // Left like that with nothing to finish it, it fills again by itself and the doors open.
    run(8.0f, false, true);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK_FALSE(ship.BayLocked());
    CHECK(through());

    // Sealed with somebody in the doorway: it does not shut on them, so it is not pumped either.
    ship.SealBay();
    ship.PumpBay(true, 3.0f);
    run(3.0f, true, false);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK(through());

    // Coming back: empty at once, then filled.
    ship.EmptyBay();
    run(0.1f, false, false);
    CHECK(ship.BayPressure() == 0.0f);
    CHECK_FALSE(through());
    ship.PumpBay(false, 2.0f);
    run(4.0f, false, false);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK(through());
}

TEST_CASE("The boarding hatch opens and shuts, and never shuts on anybody in it", "[ship][hatch]")
{
    // You, 2026-12-07: one door, no airlock.
    Aboard aboard;
    ShipMap& ship = aboard.ship;
    // Through the hatch, from the ops room out.
    const auto open = [&]() { return !aboard.physics.RayCast(ShipMap::ToWorld({-2.9f, 1.3f, -6.9f}), {-1.0f, 0.0f, 0.0f}, 1.4f).hit; };
    const auto run = [&](float seconds, bool blocked)
    {
        for (float t = 0.0f; t < seconds; t += 1.0f / 30.0f)
        {
            ship.UpdateHatch(aboard.scene, aboard.meshes, 1.0f / 30.0f, blocked);
        }
    };
    run(2.0f, false);
    CHECK_FALSE(open());
    ship.SetHatchOpen(true);
    run(3.0f, false);
    CHECK(open());
    // Asked shut with somebody in the doorway: it waits open.
    ship.SetHatchOpen(false);
    run(3.0f, true);
    CHECK(open());
    run(3.0f, false);
    CHECK_FALSE(open());
}

TEST_CASE("No two parts of a vehicle share a surface facing the same way, which would flicker", "[ship][vehicle]")
{
    UseAssets();
    // Two faces in one plane, facing the same way and overlapping, are drawn in whichever order the depth test happens to
    // pick from pixel to pixel: the flickering seen on the back of the ship. Faces touching back to back are fine.
    ShipHullLook upgraded;
    upgraded.drive = 4;
    upgraded.sensors = 4;
    for (const ModelAsset& model : {ShipMap::HullModel(ShipHullLook{}), ShipMap::HullModel(upgraded), ShipMap::HullModel(upgraded, true),
                                    Vehicles::BayDoorsModel(), ShipMap::PressureDoorModel(0), ShipMap::PressureDoorModel(1)})
    {
        INFO(model.name);
        for (size_t i = 0; i < model.parts.size(); ++i)
        {
            const ModelPart& a = model.parts[i];
            if (a.shape != PartShape::Box || a.rotation != glm::vec3(0.0f) || !a.parent.empty())
            {
                continue;
            }
            for (size_t j = i + 1; j < model.parts.size(); ++j)
            {
                const ModelPart& b = model.parts[j];
                if (b.shape != PartShape::Box || b.rotation != glm::vec3(0.0f) || !b.parent.empty())
                {
                    continue;
                }
                for (int axis = 0; axis < 3; ++axis)
                {
                    const int u = (axis + 1) % 3;
                    const int v = (axis + 2) % 3;
                    const float overlapU = std::min(a.position[u] + a.size[u] * 0.5f, b.position[u] + b.size[u] * 0.5f) -
                                           std::max(a.position[u] - a.size[u] * 0.5f, b.position[u] - b.size[u] * 0.5f);
                    const float overlapV = std::min(a.position[v] + a.size[v] * 0.5f, b.position[v] + b.size[v] * 0.5f) -
                                           std::max(a.position[v] - a.size[v] * 0.5f, b.position[v] - b.size[v] * 0.5f);
                    if (overlapU < 0.01f || overlapV < 0.01f)
                    {
                        continue;
                    }
                    for (const float side : {-0.5f, 0.5f})
                    {
                        const float faceA = a.position[axis] + a.size[axis] * side;
                        const float faceB = b.position[axis] + b.size[axis] * side;
                        if (std::abs(faceA - faceB) > 0.001f)
                        {
                            continue;
                        }
                        // Buried: just outside the shared face is inside some other part, so neither is ever seen.
                        glm::vec3 outside;
                        outside[axis] = faceA + (side > 0.0f ? 0.002f : -0.002f);
                        outside[u] = (std::max(a.position[u] - a.size[u] * 0.5f, b.position[u] - b.size[u] * 0.5f) +
                                      std::min(a.position[u] + a.size[u] * 0.5f, b.position[u] + b.size[u] * 0.5f)) * 0.5f;
                        outside[v] = (std::max(a.position[v] - a.size[v] * 0.5f, b.position[v] - b.size[v] * 0.5f) +
                                      std::min(a.position[v] + a.size[v] * 0.5f, b.position[v] + b.size[v] * 0.5f)) * 0.5f;
                        const bool buried = std::any_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& c)
                        {
                            return c.shape == PartShape::Box && c.rotation == glm::vec3(0.0f) && c.parent.empty() &&
                                   glm::all(glm::lessThan(glm::abs(outside - c.position), c.size * 0.5f));
                        });
                        INFO(a.name << " and " << b.name << " on axis " << axis);
                        CHECK(buried);
                    }
                }
            }
        }
    }
}

namespace
{

// A box drawn square to the world: what is looked at for faces drawn in the same place.
struct FaceBox
{
    std::string name;
    glm::vec3 position{0.0f};
    glm::vec3 size{0.0f};
};

// Every pair of boxes with a face within a few millimetres of one of the other's, facing the same way and overlapping, that
// nothing else covers: what flickers. Faces turned down at or under `ground` are never seen (they are in the ground).
std::vector<std::string> SharedFacesOf(const std::vector<FaceBox>& parts, float ground = -1.0e9f)
{
    std::vector<std::string> found;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const FaceBox& a = parts[i];
        for (size_t j = i + 1; j < parts.size(); ++j)
        {
            const FaceBox& b = parts[j];
            if (glm::any(glm::greaterThan(glm::abs(a.position - b.position), (a.size + b.size) * 0.5f + glm::vec3(0.01f))))
            {
                continue;
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                const float lowU = std::max(a.position[u] - a.size[u] * 0.5f, b.position[u] - b.size[u] * 0.5f);
                const float highU = std::min(a.position[u] + a.size[u] * 0.5f, b.position[u] + b.size[u] * 0.5f);
                const float lowV = std::max(a.position[v] - a.size[v] * 0.5f, b.position[v] - b.size[v] * 0.5f);
                const float highV = std::min(a.position[v] + a.size[v] * 0.5f, b.position[v] + b.size[v] * 0.5f);
                if (highU - lowU < 0.01f || highV - lowV < 0.01f)
                {
                    continue;
                }
                for (const float side : {-0.5f, 0.5f})
                {
                    const float faceA = a.position[axis] + a.size[axis] * side;
                    const float faceB = b.position[axis] + b.size[axis] * side;
                    if (std::abs(faceA - faceB) > 0.005f || (axis == 1 && side < 0.0f && faceA <= ground))
                    {
                        continue;
                    }
                    // Buried: just outside the shared face is inside some other part, so neither is ever seen. Looked at in a
                    // few places over the overlap, not only its middle.
                    bool seen = false;
                    for (const glm::vec2 at : {glm::vec2{0.5f, 0.5f}, glm::vec2{0.1f, 0.1f}, glm::vec2{0.9f, 0.1f}, glm::vec2{0.1f, 0.9f}, glm::vec2{0.9f, 0.9f}})
                    {
                        glm::vec3 outside;
                        outside[axis] = std::max(faceA, faceB) * (side > 0.0f ? 1.0f : 0.0f) + std::min(faceA, faceB) * (side > 0.0f ? 0.0f : 1.0f) +
                                        (side > 0.0f ? 0.004f : -0.004f);
                        outside[u] = lowU + (highU - lowU) * at.x;
                        outside[v] = lowV + (highV - lowV) * at.y;
                        const bool buried = std::any_of(parts.begin(), parts.end(), [&](const FaceBox& c)
                                                        { return glm::all(glm::lessThanEqual(glm::abs(outside - c.position), c.size * 0.5f + glm::vec3(1.0e-4f))); });
                        seen = seen || !buried;
                    }
                    if (seen)
                    {
                        const auto extent = [](const FaceBox& box)
                        {
                            char text[160];
                            std::snprintf(text, sizeof(text), "(%.2f %.2f %.2f to %.2f %.2f %.2f)", box.position.x - box.size.x * 0.5f,
                                          box.position.y - box.size.y * 0.5f, box.position.z - box.size.z * 0.5f, box.position.x + box.size.x * 0.5f,
                                          box.position.y + box.size.y * 0.5f, box.position.z + box.size.z * 0.5f);
                            return std::string(text);
                        };
                        found.push_back(a.name + " " + extent(a) + " and " + b.name + " " + extent(b) + " on axis " + std::to_string(axis));
                    }
                }
            }
        }
    }
    return found;
}

// The same, of the parts of models. Turned and non-box parts are left out (none of them lies on another).
std::vector<std::string> SharedFaces(const std::vector<const ModelAsset*>& models)
{
    std::vector<FaceBox> parts;
    for (const ModelAsset* model : models)
    {
        for (const ModelPart& part : model->parts)
        {
            // (A solid_ part is never drawn: only something to walk into, it cannot flicker.)
            if (part.shape == PartShape::Box && part.rotation == glm::vec3(0.0f) && part.parent.empty() && part.name.rfind("solid_", 0) != 0)
            {
                parts.push_back({part.name, part.position, part.size});
            }
        }
    }
    return SharedFacesOf(parts);
}

} // namespace

TEST_CASE("Kestrel Station and the ship standing in it share no surface, which would flicker", "[ship][kestrel]")
{
    UseAssets();
    const ModelAsset hull = ShipMap::HullModel(ShipHullLook{});
    const ModelAsset solid = KestrelStation::Solid();
    const ModelAsset dressing = KestrelStation::Dressing();
    // And the ship's own stair, out at its door.
    const ModelAsset landing = ShipMap::StairLandingModel();
    const std::vector<std::string> found = SharedFaces({&hull, &solid, &dressing, &landing});
    for (const std::string& pair : found)
    {
        UNSCOPED_INFO(pair);
    }
    CHECK(found.empty());
}

namespace
{

// Whether a point is inside any part of a model that is not turned (the hills and dishes are, and are nowhere near), grown by
// `margin`.
const ModelPart* PartAt(const ModelAsset& model, const glm::vec3& point, float margin = 0.0f)
{
    for (const ModelPart& part : model.parts)
    {
        if (part.rotation == glm::vec3(0.0f) && part.parent.empty() && glm::all(glm::lessThanEqual(glm::abs(point - part.position), part.size * 0.5f + margin)))
        {
            return &part;
        }
    }
    return nullptr;
}

uint32_t OutpostSeed(int i)
{
    return (static_cast<uint32_t>(i) * 2654435761u + 0x51u) | 1u;
}

} // namespace

TEST_CASE("Every pad a ship sets down on holds the biggest ship there will be, with nothing tall standing in its way", "[ship][outpost]")
{
    // You, 2026-12-07: the pads sized for the largest ship, not just the starter. Kestrel's and every outpost's: its footprint
    // (ShipSpec::kLargestShip) all on the pad, and nothing on it higher than a ship's belly clears.
    const glm::vec4 ship = ShipSpec::kLargestShip;
    const auto check = [&](const ModelAsset& solid, const char* where)
    {
        INFO(where);
        // On the pad: its corners, the middle of each side and its middle each on a piece of it.
        int off = 0;
        for (const float u : {0.0f, 0.5f, 1.0f})
        {
            for (const float v : {0.0f, 0.5f, 1.0f})
            {
                const glm::vec2 point{ship.x + (ship.z - ship.x) * u, ship.y + (ship.w - ship.y) * v};
                const bool on = std::any_of(solid.parts.begin(), solid.parts.end(),
                                            [&](const ModelPart& part)
                                            {
                                                // (A piece of the pad: "pad", numbered -- not its edge, its lines or its lamps.)
                                                const bool piece = part.name == "pad" || (part.name.rfind("pad_", 0) == 0 &&
                                                                                          part.name.find_first_not_of("0123456789", 4) == std::string::npos);
                                                return piece &&
                                                       std::abs(point.x - part.position.x) <= part.size.x * 0.5f + 0.01f &&
                                                       std::abs(point.y - part.position.z) <= part.size.z * 0.5f + 0.01f;
                                            });
                if (!on)
                {
                    UNSCOPED_INFO("off the pad at " << point.x << " " << point.y);
                    ++off;
                }
            }
        }
        CHECK(off == 0);
        // Nothing standing higher than 1.5 m over the slab inside it.
        for (const ModelPart& part : solid.parts)
        {
            glm::vec3 low = part.position - part.size * 0.5f;
            glm::vec3 high = part.position + part.size * 0.5f;
            if (part.shape == PartShape::Mesh)
            {
                const AABB bounds = part.mesh.ComputeBounds();
                low = part.position + bounds.min;
                high = part.position + bounds.max;
            }
            const bool inside = high.x > ship.x && low.x < ship.z && high.z > ship.y && low.z < ship.w;
            if (inside && high.y > KestrelStation::kSlabTop + 1.5f)
            {
                FAIL_CHECK(part.name << " stands in the way, " << low.x << " " << low.z << " to " << high.x << " " << high.z << ", " << high.y - KestrelStation::kSlabTop
                                     << " m high");
            }
        }
    };
    check(KestrelStation::Solid(), "Kestrel");
    for (int i = 0; i < 12; ++i)
    {
        const std::string name = "outpost " + std::to_string(i);
        check(Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f)).solid, name.c_str());
    }
}

TEST_CASE("The stands at every outpost can be walked up to and stood at: nothing through them, nothing before them", "[ship][outpost]")
{
    const auto check = [](const std::string& where, bool kestrel, std::initializer_list<const ModelAsset*> models, const std::vector<Outpost::Layout::Building>& buildings)
    {
        for (const Outpost::Stand stand : {Outpost::Stand::Workshop, Outpost::Stand::Stores, Outpost::Stand::Shipyard})
        {
            INFO(where << ", stand " << static_cast<int>(stand));
            const Outpost::StandPlace place = Outpost::PlaceOf(stand, kestrel);
            const float yaw = glm::radians(place.yaw);
            const glm::vec3 out{std::sin(yaw), 0.0f, std::cos(yaw)};
            const glm::vec3 along{out.z, 0.0f, -out.x};
            // The post and its head, and the ground two metres out from its screen for whoever is at it.
            glm::vec3 low{1.0e9f};
            glm::vec3 high{-1.0e9f};
            for (const float side : {-0.55f, 0.55f})
            {
                for (const float ahead : {-0.2f, 2.0f})
                {
                    const glm::vec3 at = place.foot + along * side + out * ahead;
                    low = glm::min(low, at);
                    high = glm::max(high, at);
                }
            }
            low.y += 0.2f;
            high.y += 2.1f;
            bool ground = false;
            for (const ModelAsset* model : models)
            {
                for (const ModelPart& part : model->parts)
                {
                    const AABB bounds = part.shape == PartShape::Mesh ? part.mesh.ComputeBounds() : AABB{part.size * -0.5f, part.size * 0.5f};
                    const glm::mat4 matrix = part.LocalMatrix();
                    glm::vec3 lo{1.0e9f};
                    glm::vec3 hi{-1.0e9f};
                    for (int c = 0; c < 8; ++c)
                    {
                        const glm::vec3 corner{matrix * glm::vec4((c & 1) != 0 ? bounds.max.x : bounds.min.x, (c & 2) != 0 ? bounds.max.y : bounds.min.y,
                                                                  (c & 4) != 0 ? bounds.max.z : bounds.min.z, 1.0f)};
                        lo = glm::min(lo, corner);
                        hi = glm::max(hi, corner);
                    }
                    const bool over = lo.x <= place.foot.x + 0.1f && hi.x >= place.foot.x - 0.1f && lo.z <= place.foot.z + 0.1f && hi.z >= place.foot.z - 0.1f;
                    ground = ground || (over && std::abs(hi.y - place.foot.y) < 0.06f);
                    if (lo.x < high.x && hi.x > low.x && lo.y < high.y && hi.y > low.y && lo.z < high.z && hi.z > low.z)
                    {
                        FAIL_CHECK(part.name << " is in the way: " << lo.x << " " << lo.y << " " << lo.z << " to " << hi.x << " " << hi.y << " " << hi.z);
                    }
                }
            }
            for (const Outpost::Layout::Building& building : buildings)
            {
                CHECK_FALSE((building.box.x < high.x && building.box.z > low.x && building.box.y < high.z && building.box.w > low.z));
            }
            CHECK(ground);
        }
    };
    const ModelAsset solid = KestrelStation::Solid();
    const ModelAsset dressing = KestrelStation::Dressing();
    check("Kestrel", true, {&solid, &dressing}, {});
    for (int i = 0; i < 40; ++i)
    {
        const Outpost::Layout layout = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        check("outpost " + std::to_string(i), false, {&layout.solid, &layout.dressing}, layout.buildings);
    }
}

TEST_CASE("Every outpost but Kestrel is its own, planned the same from the same seed", "[ship][outpost]")
{
    const glm::vec3 ground{0.4f};
    const glm::vec3 rock{0.3f};
    const Outpost::Layout a = Outpost::Generate(OutpostSeed(3), ground, rock);
    const Outpost::Layout b = Outpost::Generate(OutpostSeed(3), ground, rock);
    REQUIRE(a.solid.parts.size() == b.solid.parts.size());
    REQUIRE(a.dressing.parts.size() == b.dressing.parts.size());
    for (size_t i = 0; i < a.solid.parts.size(); ++i)
    {
        REQUIRE(a.solid.parts[i].position == b.solid.parts[i].position);
        REQUIRE(a.solid.parts[i].size == b.solid.parts[i].size);
    }
    REQUIRE(a.lamps.size() == b.lamps.size());

    // And they differ from one another.
    std::vector<size_t> counts;
    for (int i = 0; i < 30; ++i)
    {
        const size_t count = Outpost::Generate(OutpostSeed(i), ground, rock).solid.parts.size();
        if (std::find(counts.begin(), counts.end(), count) == counts.end())
        {
            counts.push_back(count);
        }
    }
    CHECK(counts.size() >= 20);
}

TEST_CASE("An outpost has its name to put up, lamps enough to light it, and nothing where people and cameras stand", "[ship][outpost]")
{
    // The spots every outpost keeps clear (where the old cinematics of setting down and taking off stood their cameras), in the
    // ship's frame.
    const glm::vec3 cameras[] = {{-40.0f, 3.0f, -22.0f}, {-38.0f, 3.4f, -18.0f}, {-19.0f, 1.6f, -18.0f}, {-18.5f, 1.8f, -14.0f},
                                 {-42.0f, 2.2f, -78.0f}, {-44.0f, 2.0f, -74.0f}, {18.0f, 10.0f, 42.0f}, {16.0f, 16.0f, 30.0f}};
    const float s = KestrelStation::kSlabTop;
    const float cross = (KestrelStation::kCrossFrom + KestrelStation::kCrossTo) * 0.5f;
    CHECK(KestrelStation::Lamps().size() <= Outpost::kMaxLamps);
    for (int i = 0; i < 40; ++i)
    {
        const Outpost::Layout layout = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        INFO("outpost " << i);
        CHECK(layout.lamps.size() >= 12);
        CHECK(layout.lamps.size() <= Outpost::kMaxLamps);
        CHECK(std::count_if(layout.signs.begin(), layout.signs.end(), [](const KestrelStation::Sign& sign) { return sign.id == "outpost_name"; }) == 1);
        for (size_t a = 0; a < layout.signs.size(); ++a)
        {
            for (size_t b = a + 1; b < layout.signs.size(); ++b)
            {
                CHECK(layout.signs[a].id != layout.signs[b].id);
            }
        }
        for (const glm::vec3& camera : cameras)
        {
            const ModelPart* solid = PartAt(layout.solid, camera, 1.0f);
            const ModelPart* dressing = PartAt(layout.dressing, camera, 1.0f);
            INFO("camera at " << camera.x << " " << camera.y << " " << camera.z << ": " << (solid ? solid->name : dressing ? dressing->name : ""));
            CHECK(solid == nullptr);
            CHECK(dressing == nullptr);
        }
        // Where the crew stand when they come off the ship, and the walk from the stair across the pad, the apron and the street to
        // the operations block's door: clear, above the kerbs.
        for (int player = 0; player < 8; ++player)
        {
            const glm::vec3 at = KestrelStation::Spawn(player) - ShipSpec::kOrigin;
            for (float y = 0.3f; y < 1.9f; y += 0.4f)
            {
                const ModelPart* part = PartAt(layout.solid, {at.x, s + y, at.z});
                INFO("player " << player << " in " << (part ? part->name : ""));
                CHECK(part == nullptr);
            }
        }
        for (float x = -9.6f; x > -68.8f; x -= 0.5f)
        {
            const ModelPart* part = PartAt(layout.solid, {x, s + 1.0f, cross});
            INFO("the walk at " << x << " blocked by " << (part ? part->name : ""));
            CHECK(part == nullptr);
        }
        // The way the ship comes in, low over the pad's front along its middle: nothing standing in it.
        for (const ModelAsset* model : {&layout.solid, &layout.dressing})
        {
            for (const ModelPart& part : model->parts)
            {
                if (std::abs(part.position.x) < 22.0f && part.position.z + part.size.z * 0.5f < -40.0f && part.rotation == glm::vec3(0.0f))
                {
                    INFO(part.name);
                    CHECK(part.position.y + part.size.y * 0.5f < s + 4.0f);
                }
            }
        }
    }
}

TEST_CASE("Outposts and the ship standing in them share no surface, which would flicker", "[ship][outpost]")
{
    UseAssets();
    const ModelAsset hull = ShipMap::HullModel(ShipHullLook{});
    for (int i = 0; i < 10; ++i)
    {
        const Outpost::Layout layout = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        const std::vector<std::string> found = SharedFaces({&hull, &layout.solid, &layout.dressing});
        INFO("outpost " << i);
        for (const std::string& pair : found)
        {
            UNSCOPED_INFO(pair);
        }
        CHECK(found.empty());
    }
}

TEST_CASE("The cinematics of setting down and taking off see the ship, at Kestrel and at every outpost", "[ship][outpost][kestrel]")
{
    // Each camera's places and the middle of the ship as it looks at it, in the ship's frame: setting down it is watched coming in
    // and touching down; taking off, lifting.
    struct Sight
    {
        glm::vec3 eye;
        glm::vec3 ship;
    };
    // (The old landing film's two from the street, over the port wall, went with that film: FIX 927's cameras go with the ship and
    // are kept inside the pad's walls by CinematicTests.)
    const Sight sights[] = {{{-19.0f, 1.6f, -18.0f}, {0.0f, 1.0f, 0.0f}}, {{-18.5f, 1.8f, -14.0f}, {0.0f, 1.0f, 0.0f}},
                            {{-42.0f, 2.2f, -78.0f}, {0.0f, 4.0f, 0.0f}}, {{-44.0f, 2.0f, -74.0f}, {0.0f, 4.0f, 0.0f}},
                            {{18.0f, 10.0f, 42.0f}, {0.0f, 4.0f, -6.0f}}, {{16.0f, 16.0f, 30.0f}, {0.0f, 8.0f, -6.0f}}};
    const auto check = [&](const ModelAsset& solid, const ModelAsset& dressing, const std::string& where)
    {
        for (const Sight& sight : sights)
        {
            // Up to the ship's side: the last stretch is the ship itself.
            for (float t = 0.0f; t < 0.75f; t += 0.01f)
            {
                const glm::vec3 at = sight.eye + (sight.ship - sight.eye) * t;
                const ModelPart* part = PartAt(solid, at);
                if (part == nullptr)
                {
                    part = PartAt(dressing, at);
                }
                if (part != nullptr && part->name.rfind("fx_", 0) == 0)
                {
                    part = nullptr;
                }
                INFO(where << ": from " << sight.eye.x << " " << sight.eye.y << " " << sight.eye.z << " blocked by " << (part ? part->name : ""));
                CHECK(part == nullptr);
                if (part != nullptr)
                {
                    break;
                }
            }
        }
    };
    check(KestrelStation::Solid(), KestrelStation::Dressing(), "Kestrel");
    for (int i = 0; i < 20; ++i)
    {
        const Outpost::Layout layout = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        check(layout.solid, layout.dressing, "outpost " + std::to_string(i));
    }
}

TEST_CASE("An outpost's blocks can be gone into: planned inside as a facility's buildings, fitted to their outsides, their doors under their canopies", "[ship][outpost]")
{
    constexpr float kReach = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
    size_t enterable = 0;
    for (int i = 0; i < 8; ++i)
    {
        INFO("outpost " << i);
        const Outpost::Layout layout = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        enterable += layout.buildings.size();
        for (const Outpost::Layout::Building& building : layout.buildings)
        {
            const FacilityLayout& plan = building.layout;
            INFO("building at " << building.box.x << " " << building.box.y);
            // As big as its box, no smaller than seven cells a side, no taller than so small a building is planned.
            CHECK(plan.width >= 7);
            CHECK(plan.depth >= 7);
            CHECK(std::abs(plan.origin.x - kReach - building.box.x) < 0.01f);
            CHECK(std::abs(plan.origin.z - kReach - building.box.y) < 0.01f);
            CHECK(std::abs(plan.origin.x + static_cast<float>(plan.width) * FacilityLayout::kCell + kReach - building.box.z) < 0.01f);
            CHECK(std::abs(plan.origin.z + static_cast<float>(plan.depth) * FacilityLayout::kCell + kReach - building.box.w) < 0.01f);
            CHECK(std::abs(plan.GroundLevel() + static_cast<float>(plan.floors) * FacilityLayout::kStorey - building.roof) < 0.01f);
            CHECK(plan.floors <= (std::min(plan.width, plan.depth) >= 10 ? 5 : std::min(plan.width, plan.depth) >= 9 ? 4 : 3));
            // One way in, every room reached from it, nothing locked, nothing to take; standing inside the outpost's own outside.
            REQUIRE(plan.exits.size() == 1);
            CHECK_FALSE(plan.outside.standalone);
            CHECK(plan.things.empty());
            const std::vector<bool> reach = plan.Reachable(false);
            for (const FacilityLayout::Room& room : plan.rooms)
            {
                CHECK(reach[plan.Index(room.floor, room.min.x, room.min.y)]);
            }
            // Drawn inside its box: nothing past its walls but its corner posts' couple of centimetres, nothing over its roof but a hair of
            // wall. (A piece turned by its yaw, a quarter turn: its size across the other way.)
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(plan);
            for (const FacilityMap::Piece& piece : blueprint.pieces)
            {
                const bool turned = std::abs(std::sin(piece.yaw)) > 0.5f;
                const glm::vec3 half = (turned ? glm::vec3(piece.size.z, piece.size.y, piece.size.x) : piece.size) * 0.5f;
                const glm::vec3 lo = piece.centre - half;
                const glm::vec3 hi = piece.centre + half;
                INFO("kind " << static_cast<int>(piece.kind) << " from " << lo.x << " " << lo.y << " " << lo.z << " to " << hi.x << " " << hi.y << " " << hi.z);
                CHECK(lo.x > building.box.x - 0.03f);
                CHECK(hi.x < building.box.z + 0.03f);
                CHECK(lo.z > building.box.y - 0.03f);
                CHECK(hi.z < building.box.w + 0.03f);
                CHECK(hi.y < building.roof + 0.04f);
            }
            // Its floors and roof tops never in one plane with anything of the outpost's flat under or over them -- the yard poured under
            // it, what stands on its roof -- where the two overlap: they flickered (the yard did, through its ground floor).
            for (const ModelPart& part : layout.solid.parts)
            {
                if (part.shape != PartShape::Box || part.rotation != glm::vec3(0.0f))
                {
                    continue;
                }
                const glm::vec3 p0 = part.position - part.size * 0.5f;
                const glm::vec3 p1 = part.position + part.size * 0.5f;
                for (const FacilityMap::Piece& piece : blueprint.pieces)
                {
                    if (piece.kind != FacilityMap::Piece::Kind::Floor && piece.kind != FacilityMap::Piece::Kind::Roofing)
                    {
                        continue;
                    }
                    const glm::vec3 lo = piece.centre - piece.size * 0.5f;
                    const glm::vec3 hi = piece.centre + piece.size * 0.5f;
                    const bool overlap = lo.x < p1.x - 0.01f && hi.x > p0.x + 0.01f && lo.z < p1.z - 0.01f && hi.z > p0.z + 0.01f;
                    INFO(part.name);
                    CHECK_FALSE((overlap && std::abs(hi.y - p1.y) < 0.003f)); // (both facing up: a part's bottom on it does not show)
                }
            }
            // Its door under the outpost's lamp over it: a lamp of the outpost's within a couple of metres of its way out.
            const glm::vec3 door = FacilityMap::ExitOutside(plan, plan.exits.front(), 0.5f);
            CHECK(std::any_of(layout.lamps.begin(), layout.lamps.end(),
                              [&](const KestrelStation::Lamp& lamp) { return glm::distance(glm::vec2(lamp.at.x, lamp.at.z), glm::vec2(door.x, door.z)) < 2.5f; }));
        }
    }
    CHECK(enterable >= 8);

    // Stood in for, then built one after another, their doors for the world; all taken away again.
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    LevelLights lights;
    OutpostInteriors interiors;
    Outpost::Layout layout = Outpost::Generate(OutpostSeed(2), glm::vec3(0.4f), glm::vec3(0.3f));
    const size_t count = layout.buildings.size();
    REQUIRE(count > 0);
    interiors.Set(scene, meshes, physics, &lights, std::move(layout.buildings), ShipSpec::kOrigin, physics.NewOverlapGroup());
    CHECK(interiors.Count() == count);
    size_t doors = 0;
    WorldObjects::Placements placed;
    while (interiors.BuildNext(scene, meshes, physics, &lights, placed))
    {
        CHECK_FALSE(placed.doors.empty());
        CHECK(placed.lockers.empty());
        CHECK(placed.items.empty());
        doors += placed.doors.size();
    }
    CHECK(interiors.Done());
    CHECK(doors > count);
    CHECK(lights.Count() > count);
    interiors.Clear(scene, physics, &lights);
    CHECK(lights.Count() == 0);
    CHECK_FALSE(interiors.Planned());
}

TEST_CASE("An outpost looks as its owner has it: CIRRA's marked and walled, one nobody keeps dark", "[ship][outpost]")
{
    UseAssets();
    OutpostStyle cirra;
    cirra.mark = true;
    cirra.standard = true;
    cirra.operations = "OPERATIONS HALL";
    OutpostStyle abandoned;
    abandoned.abandoned = true;
    abandoned.lit = 0.12f;
    const ModelAsset hull = ShipMap::HullModel(ShipHullLook{});
    for (int i = 0; i < 8; ++i)
    {
        INFO("outpost " << i);
        const Outpost::Layout plain = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        const Outpost::Layout marked = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), cirra);
        const Outpost::Layout dark = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), abandoned);
        const auto has = [](const Outpost::Layout& layout, const std::string& id)
        { return std::any_of(layout.signs.begin(), layout.signs.end(), [&](const KestrelStation::Sign& sign) { return sign.id == id; }); };
        // CIRRA's: its mark over the operations block's door and on the wall behind the pad, which it always has, and a fence.
        CHECK(has(marked, "logo_ops"));
        CHECK(has(marked, "bay_logo"));
        CHECK_FALSE(has(plain, "logo_ops"));
        CHECK(std::any_of(marked.solid.parts.begin(), marked.solid.parts.end(), [](const ModelPart& part) { return part.name.rfind("fence", 0) == 0; }));
        CHECK(std::any_of(marked.signs.begin(), marked.signs.end(), [](const KestrelStation::Sign& sign) { return !sign.lines.empty() && sign.lines[0] == "OPERATIONS HALL"; }));
        // Nobody there: few of its lamps working, its signs dark.
        CHECK(dark.lamps.size() * 3 < plain.lamps.size());
        CHECK(std::all_of(dark.signs.begin(), dark.signs.end(), [](const KestrelStation::Sign& sign) { return sign.dark; }));
        // And both still share no flickering surface with the ship, and keep the crew's way clear.
        for (const Outpost::Layout* layout : {&marked, &dark})
        {
            const std::vector<std::string> shared = SharedFaces({&hull, &layout->solid, &layout->dressing});
            for (size_t s = 0; s < shared.size() && s < 4; ++s)
            {
                UNSCOPED_INFO(shared[s]);
            }
            CHECK(shared.empty());
            const glm::vec3 at = KestrelStation::Spawn(0) - ShipSpec::kOrigin;
            CHECK(PartAt(layout->solid, {at.x, KestrelStation::kSlabTop + 1.0f, at.z}) == nullptr);
        }
    }
}

TEST_CASE("The boarding stair's pieces share no surface, standing out as they are built", "[ship]")
{
    const ModelAsset landing = ShipMap::StairLandingModel();
    const ModelAsset ramp = ShipMap::StairRampModel();
    const ModelAsset landingRails[] = {ShipMap::StairPostModel(0), ShipMap::StairPostModel(1)};
    const ModelAsset rampRails[] = {ShipMap::StairRailModel(0), ShipMap::StairRailModel(1)};
    for (const std::vector<const ModelAsset*>& set :
         {std::vector<const ModelAsset*>{&landing, &landingRails[0], &landingRails[1]}, std::vector<const ModelAsset*>{&ramp, &rampRails[0], &rampRails[1]}})
    {
        const std::vector<std::string> found = SharedFaces(set);
        for (const std::string& pair : found)
        {
            UNSCOPED_INFO(pair);
        }
        CHECK(found.empty());
    }
}

TEST_CASE("The boarding stair's foot stands on the pad, not in it, all the way down", "[ship]")
{
    // You, 2026-12-13: it went into the ground. Every corner of the ramp, at every angle from level to down.
    const ModelAsset ramp = ShipMap::StairRampModel();
    const float ground = KestrelStation::kSlabTop;
    float lowest = 1.0f;
    for (int step = 0; step <= 60; ++step)
    {
        const CinePose at = ShipMap::StairRampPose(static_cast<float>(step) / 60.0f);
        for (const ModelPart& part : ramp.parts)
        {
            const glm::mat4 local = part.LocalMatrix();
            for (const MeshVertex& vertex : ramp.BuildPartMesh(part).vertices)
            {
                lowest = std::min(lowest, at.Apply(glm::vec3(local * glm::vec4(vertex.position, 1.0f))).y);
            }
        }
    }
    CHECK(lowest >= ground);
    CHECK(lowest <= ground + 0.03f);
}

TEST_CASE("Cargo props share no surface between their own parts", "[ship][cargo]")
{
    const glm::vec3 grey{0.3f, 0.3f, 0.3f};
    const ModelAsset props[] = {Cargo::Drum(grey), Cargo::WrappedPallet(0.9f), Cargo::ShippingContainer(12.19f, grey)};
    for (const ModelAsset& prop : props)
    {
        INFO(prop.name);
        const std::vector<std::string> found = SharedFaces({&prop});
        for (const std::string& pair : found)
        {
            UNSCOPED_INFO(pair);
        }
        CHECK(found.empty());
        // Standing on the floor at its origin, nothing of it under it.
        glm::vec3 lo;
        glm::vec3 hi;
        Cargo::Bounds(prop, lo, hi);
        CHECK(lo.y > -0.001f);
    }
}

TEST_CASE("Sites of every kind -- their buildings, wrecks and what stands about -- draw no two faces in one place", "[site]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    for (const SitePlan::SiteKind kind : {SitePlan::SiteKind::Facility, SitePlan::SiteKind::Station, SitePlan::SiteKind::Survey,
                                          SitePlan::SiteKind::Wreck, SitePlan::SiteKind::Signal})
    {
        // (And a site whose buildings are joined under the ground, the passage and all.)
        uint16_t joined = 1;
        for (uint16_t s = 1; s < 400 && kind == SitePlan::SiteKind::Facility; ++s)
        {
            if (!SitePlan::Generate(SitePlan::SeedFor(s, kind)).tunnels.empty())
            {
                joined = s;
                break;
            }
        }
        for (const uint16_t seed : {uint16_t{1}, uint16_t{7}, joined})
        {
            INFO("kind " << static_cast<int>(kind) << " seed " << seed);
            std::vector<MapBuilder::DrawnBox> drawn;
            MapBuilder::s_drawnBoxes = &drawn;
            SiteMap site;
            site.Build(SitePlan::SeedFor(seed, kind), scene, meshes, physics, nullptr);
            MapBuilder::s_drawnBoxes = nullptr;
            std::vector<FaceBox> boxes;
            for (const MapBuilder::DrawnBox& box : drawn)
            {
                boxes.push_back({box.name, box.centre, box.size});
            }
            // (The ground at a site is at its plan's height round its buildings.)
            const std::vector<std::string> found = SharedFacesOf(boxes, site.Plan().origin.y - 0.1f);
            CHECK(drawn.size() > 50);
            std::string listed = std::to_string(found.size()) + " found:";
            for (size_t i = 0; i < found.size() && i < 12; ++i)
            {
                listed += "\n  " + found[i];
            }
            INFO(listed);
            CHECK(found.empty());
            site.Clear(scene, physics, nullptr);
        }
    }
}

TEST_CASE("Every ship kind stands inside the biggest ship's footprint, so every pad holds it", "[ship]")
{
    // You, 2026-12-08: every later ship its own, bigger shape. The pads are sized for ShipSpec::kLargestShip; each kind's hull, and
    // where its legs come down, inside it.
    UseAssets();
    const glm::vec4 largest = ShipSpec::kLargestShip;
    for (const ShipKind& kind : kShipKinds)
    {
        INFO(kind.id);
        const std::shared_ptr<ModelAsset> hull = Vehicles::Load(kind.hullModel);
        REQUIRE(hull != nullptr);
        REQUIRE_FALSE(hull->parts.empty());
        glm::vec3 low{1e9f};
        glm::vec3 high{-1e9f};
        for (const ModelPart& part : hull->parts)
        {
            if (part.name.rfind("stage_", 0) == 0)
            {
                continue; // (only on the stage, never at a pad)
            }
            glm::vec3 a = part.position - part.size * 0.5f;
            glm::vec3 b = part.position + part.size * 0.5f;
            if (part.shape == PartShape::Mesh)
            {
                const AABB bounds = part.mesh.ComputeBounds();
                a = part.position + bounds.min;
                b = part.position + bounds.max;
            }
            low = glm::min(low, a);
            high = glm::max(high, b);
        }
        CHECK(low.x >= largest.x);
        CHECK(high.x <= largest.z);
        CHECK(low.z >= largest.y);
        CHECK(high.z <= largest.w);
        if (!kind.starter)
        {
            const ShipLayout layout = ShipLayout::Read(*Vehicles::Load(kind.interiorModel));
            for (const glm::vec2 leg : layout.legs)
            {
                CHECK(leg.x > largest.x);
                CHECK(leg.x < largest.z);
                CHECK(leg.y > largest.y);
                CHECK(leg.y < largest.w);
            }
        }
    }
}

TEST_CASE("Every later ship has what the game works in it, and every room of it can be walked to from its way in", "[ship]")
{
    // A later ship's rooms are laid from its model's markers (ShipLayout): each needs the fittings the game reads, a way in, the bay
    // with a room at each of its pressure doors, and no room shut off -- every one reached through doorways, flights, ladders or lifts.
    UseAssets();
    for (const ShipKind& kind : kShipKinds)
    {
        if (kind.starter)
        {
            continue;
        }
        INFO(kind.id);
        const std::shared_ptr<ModelAsset> fittings = Vehicles::Load(kind.interiorModel);
        REQUIRE(fittings != nullptr);
        const auto has = [&](const std::string& name)
        {
            return std::any_of(fittings->sockets.begin(), fittings->sockets.end(), [&](const ModelSocket& socket) { return socket.name == name; });
        };
        for (const char* name : {"helm", "console", "terminal_screen", "loadout_screen", "briefing_screen_0", "briefing_screen_1", "hatch_control_0",
                                 "hatch_control_1", "panel_hatch", "suit_locker", "locker", "ammo_0", "anchor_cockpit", "anchor_briefing", "anchor_engines"})
        {
            INFO(name);
            CHECK(has(name));
        }
        for (int i = 0; i < 8; ++i)
        {
            CHECK(has("spawn_" + std::to_string(i)));
        }

        // Its lamps all lit from the pool kept for them (ShipMap::kCeilingLamps), with room for its lifts' cars.
        const ShipLayout layout = ShipLayout::Read(*fittings);
        const auto ceilingLamps = std::count_if(fittings->sockets.begin(), fittings->sockets.end(),
                                                [](const ModelSocket& socket) { return socket.name.rfind("lamp_ceiling_", 0) == 0; });
        CHECK(static_cast<size_t>(ceilingLamps) + layout.shafts.size() * 2 <= ShipMap::kCeilingLamps);
        REQUIRE_FALSE(layout.ramps.empty());
        REQUIRE(layout.legs.size() >= 4);
        const auto bay = std::find_if(layout.rooms.begin(), layout.rooms.end(), [](const ShipLayout::Room& room) { return room.bay; });
        REQUIRE(bay != layout.rooms.end());

        // Which rooms each way between them joins: a doorway joins every room within a wall of it; a flight its foot's and its top's;
        // a ladder its foot's and the floor's over it; a lift the rooms its doors open into.
        const size_t n = layout.rooms.size();
        std::vector<std::vector<size_t>> joined(n);
        const auto index = [&](const glm::vec3& point) -> int
        {
            const ShipLayout::Room* room = layout.RoomAt(point);
            return room == nullptr ? -1 : static_cast<int>(room - layout.rooms.data());
        };
        const auto join = [&](int a, int b)
        {
            if (a >= 0 && b >= 0 && a != b)
            {
                joined[a].push_back(static_cast<size_t>(b));
                joined[b].push_back(static_cast<size_t>(a));
            }
        };
        constexpr float kReach = ShipLayout::kWall + 0.05f;
        for (const ShipLayout::Box& door : layout.doors)
        {
            std::vector<int> touching;
            for (size_t i = 0; i < n; ++i)
            {
                const ShipLayout::Room& room = layout.rooms[i];
                if (door.max.x > room.min.x - kReach && door.min.x < room.max.x + kReach && door.max.z > room.min.z - kReach &&
                    door.min.z < room.max.z + kReach && door.max.y > room.min.y + 0.05f && door.min.y < room.max.y - 0.05f)
                {
                    touching.push_back(static_cast<int>(i));
                }
            }
            INFO("doorway " << door.name);
            CHECK(touching.size() >= 2);
            for (size_t i = 1; i < touching.size(); ++i)
            {
                join(touching[0], touching[i]);
            }
        }
        for (const ShipLayout::Flight& flight : layout.flights)
        {
            const glm::vec3 along{std::sin(flight.yaw), 0.0f, std::cos(flight.yaw)};
            const int foot = index(flight.foot - along * 0.4f + glm::vec3(0.0f, 0.1f, 0.0f));
            const int top = index(flight.foot + along * (flight.run + 0.4f) + glm::vec3(0.0f, flight.rise + 0.1f, 0.0f));
            CHECK(foot >= 0);
            CHECK(top >= 0);
            join(foot, top);
        }
        for (const Ladder& ladder : layout.ladders)
        {
            const int foot = index(ladder.foot + ladder.out * 0.4f + glm::vec3(0.0f, 0.1f, 0.0f));
            const int top = index(ladder.foot + ladder.out * 0.4f + glm::vec3(0.0f, ladder.height + 0.1f, 0.0f));
            CHECK(foot >= 0);
            CHECK(top >= 0);
            join(foot, top);
        }
        for (const ShipLayout::Shaft& shaft : layout.shafts)
        {
            int below = -1;
            for (int deck = shaft.low; deck <= shaft.high; ++deck)
            {
                const int at = index(shaft.centre + shaft.out * (ShipLayout::kShaftHalf + ShipLayout::kWall + 0.4f) +
                                     glm::vec3(0.0f, ShipLayout::DeckFloor(deck) - ShipLayout::DeckFloor(shaft.low) + 0.1f, 0.0f));
                INFO("lift at deck " << deck);
                CHECK(at >= 0);
                if (below >= 0)
                {
                    join(below, at);
                }
                below = at >= 0 ? at : below;
            }
        }

        // From the way in, everywhere.
        const ShipLayout::Ramp& ramp = layout.ramps.front();
        const int entry = index(ramp.hinge - ramp.down * 0.5f + glm::vec3(0.0f, 0.1f, 0.0f));
        REQUIRE(entry >= 0);
        std::vector<bool> reached(n, false);
        std::vector<size_t> open{static_cast<size_t>(entry)};
        reached[static_cast<size_t>(entry)] = true;
        while (!open.empty())
        {
            const size_t at = open.back();
            open.pop_back();
            for (const size_t next : joined[at])
            {
                if (!reached[next])
                {
                    reached[next] = true;
                    open.push_back(next);
                }
            }
        }
        for (size_t i = 0; i < n; ++i)
        {
            INFO("room " << layout.rooms[i].name);
            CHECK(reached[i]);
        }
    }
}

TEST_CASE("Every later ship's way in opens clear of the ground, shuts flush, and can be walked down", "[ship][wayin]")
{
    // You, 2026-12-13: the stair's foot went into the ground as it opened; and every ship's opens its own way. Every corner of every piece
    // of each, at every moment of it.
    UseAssets();
    std::set<ShipLayout::Ramp::Style> styles;
    for (const ShipKind& kind : kShipKinds)
    {
        if (kind.starter)
        {
            continue;
        }
        INFO(kind.id);
        const ShipLayout layout = ShipLayout::Read(*Vehicles::Load(kind.interiorModel));
        REQUIRE_FALSE(layout.ramps.empty());
        for (const ShipLayout::Ramp& ramp : layout.ramps)
        {
            CHECK(styles.insert(ramp.style).second);
            const float ground = ShipSpec::kFieldGround + 0.12f - ramp.hinge.y;
            const WayIn way = WayIn::Build(ramp, ground, glm::vec3(0.5f));
            const float deep = ramp.max.y - ramp.min.y;
            for (const WayIn::Piece& piece : way.pieces)
            {
                std::vector<glm::vec3> corners;
                for (const ModelPart& part : piece.model.parts)
                {
                    const glm::mat4 at = part.LocalMatrix();
                    for (const MeshVertex& vertex : piece.model.BuildPartMesh(part).vertices)
                    {
                        corners.push_back(glm::vec3(at * glm::vec4(vertex.position, 1.0f)));
                    }
                }
                float lowest = 0.0f;
                float when = 0.0f;
                for (int step = 0; step <= 300; ++step)
                {
                    const float open = static_cast<float>(step) / 300.0f;
                    const CinePose pose = piece.at(open);
                    for (const glm::vec3& corner : corners)
                    {
                        const float y = pose.Apply(corner).y;
                        if (y < lowest)
                        {
                            lowest = y;
                            when = open;
                        }
                    }
                }
                INFO(piece.model.name << " at its lowest " << lowest << " when " << when << " open; the ground is at " << ground);
                CHECK(lowest >= ground - 0.001f);
                // Shut: nothing up out of the floor to trip on (its lights on their posts are out), nothing out of the belly under it, nothing out past
                // the hole's ends.
                const CinePose shut = piece.at(0.0f);
                float top = -10.0f;
                float bottom = 10.0f;
                float far0 = 10.0f;
                float far1 = -10.0f;
                for (const glm::vec3& corner : corners)
                {
                    const glm::vec3 at = shut.Apply(corner);
                    top = std::max(top, at.y);
                    bottom = std::min(bottom, at.y);
                    far0 = std::min(far0, at.z);
                    far1 = std::max(far1, at.z);
                }
                INFO("shut, from " << bottom << " to " << top << " and " << far0 << " to " << far1 << " along");
                CHECK((top <= 0.0125f || (piece.lit && top <= 0.085f)));
                // (but the floodlights under it, hung off it either side)
                CHECK(bottom >= -deep - (piece.model.name.rfind("way_flood", 0) == 0 || piece.lit ? 0.13f : 0.04f));
                CHECK(far0 >= -0.02f);
                CHECK(far1 <= ramp.length + 0.01f);
            }
            // Down, on foot from the floor to the ground: no step too tall anywhere down the middle (each looked for from waist high, the
            // hull being over the last of them).
            const auto under = [&](float z, float x, float open, float start)
            {
                float best = ground;
                for (const WayIn::Piece& piece : way.pieces)
                {
                    const CinePose pose = piece.at(open);
                    for (const WayIn::Solid& solid : piece.solids)
                    {
                        // The ray straight down at (x, z), in the box's frame.
                        const glm::quat back = glm::inverse(pose.rotation * solid.turn);
                        const glm::vec3 from = back * (glm::vec3(x, start, z) - pose.Apply(solid.centre));
                        const glm::vec3 way3 = back * glm::vec3(0.0f, -1.0f, 0.0f);
                        float t0 = 0.0f;
                        float t1 = 10.0f;
                        for (int axis = 0; axis < 3; ++axis)
                        {
                            if (std::abs(way3[axis]) < 1e-5f)
                            {
                                if (std::abs(from[axis]) > solid.half[axis])
                                {
                                    t1 = -1.0f;
                                }
                                continue;
                            }
                            const float a = (-solid.half[axis] - from[axis]) / way3[axis];
                            const float b = (solid.half[axis] - from[axis]) / way3[axis];
                            t0 = std::max(t0, std::min(a, b));
                            t1 = std::min(t1, std::max(a, b));
                        }
                        if (t0 <= t1)
                        {
                            best = std::max(best, start - t0);
                        }
                    }
                }
                return best;
            };
            for (const float x : {-0.3f, 0.0f, 0.3f})
            {
                float before = 0.0f;
                for (float z = 0.02f; z < way.reach + 0.4f; z += 0.02f)
                {
                    const float y = under(z, x, 1.0f, before + 0.9f);
                    INFO("at " << z << " along, " << x << " across: " << before << " to " << y);
                    CHECK(std::abs(y - before) <= 0.3f);
                    // And headroom under the hole's far end, where the floor and the belly go on over it.
                    if (z > ramp.length - 0.32f)
                    {
                        CHECK(y + 1.82f <= -0.45f);
                    }
                    before = y;
                }
                CHECK(before == Catch::Approx(ground).margin(0.001));
                // And shut, the floor all the way over it.
                for (float z = 0.05f; z < ramp.length - 0.05f; z += 0.05f)
                {
                    CHECK(std::abs(under(z, x, 0.0f, 1.5f)) <= 0.03f);
                }
            }
        }
    }
}

TEST_CASE("Everything aboard every later ship can be walked to, whatever is fitted in her slots", "[ship]")
{
    // You, 2026-12-13: the rooms furnished, and everything to be reached. Her floors gone over on foot -- where somebody as wide as
    // the player can stand, spreading from her way in -- with each module in turn in every slot: both sides of every doorway got to,
    // every room stood in, and everything worked by hand within reach of somewhere that is.
    Aboard aboard;
    constexpr float kStep = 0.2f;
    constexpr float kWide = 0.33f;
    for (const ShipKind& kind : kShipKinds)
    {
        if (kind.starter)
        {
            continue;
        }
        aboard.ship.SetKind(aboard.scene, aboard.meshes, kind.id);
        const ShipLayout& layout = *ShipMap::Layout();
        const std::shared_ptr<ModelAsset> fittings = Vehicles::Load(kind.interiorModel);
        for (const char* module : {"", "drive", "sensors", "cargo", "medbay", "workshop"})
        {
            INFO(kind.id << ", slots: " << (*module ? module : "empty"));
            ShipHullLook look;
            look.modules.assign(static_cast<size_t>(kind.slots), module);
            aboard.ship.SetLook(aboard.scene, aboard.meshes, look);

            // Somewhere to stand: its floor underfoot, nothing at the knee or the chest within a body's width.
            const auto stands = [&](const glm::vec3& spot)
            {
                const glm::vec3 foot = ShipMap::ToWorld(spot);
                const RayHit floor = aboard.physics.RayCastStatic(foot + glm::vec3(0.0f, 1.75f, 0.0f), {0.0f, -1.0f, 0.0f}, 1.9f);
                if (!floor.hit || std::abs(floor.position.y - foot.y) > 0.1f)
                {
                    return false;
                }
                for (const float height : {0.45f, 1.3f})
                {
                    for (int i = 0; i < 8; ++i)
                    {
                        const float angle = static_cast<float>(i) * 0.785398f;
                        if (aboard.physics.RayCastStatic(foot + glm::vec3(0.0f, height, 0.0f), {std::sin(angle), 0.0f, std::cos(angle)}, kWide).hit)
                        {
                            return false;
                        }
                    }
                }
                return true;
            };
            std::map<std::tuple<int, int, int>, bool> seen; // (deck, x, z) to whether it is stood on
            std::vector<std::tuple<int, int, int>> open;
            const auto spotOf = [](const std::tuple<int, int, int>& cell)
            {
                return glm::vec3(static_cast<float>(std::get<1>(cell)) * kStep, ShipLayout::DeckFloor(std::get<0>(cell)), static_cast<float>(std::get<2>(cell)) * kStep);
            };
            const auto go = [&](const std::tuple<int, int, int>& cell)
            {
                if (seen.contains(cell))
                {
                    return;
                }
                const glm::vec3 spot = spotOf(cell);
                const bool stood = stands(spot);
                seen[cell] = stood;
                if (stood)
                {
                    open.push_back(cell);
                }
            };
            const auto cellAt = [](const glm::vec3& spot)
            {
                return std::tuple<int, int, int>{ShipLayout::DeckOf(spot.y + 0.1f), static_cast<int>(std::lround(spot.x / kStep)), static_cast<int>(std::lround(spot.z / kStep))};
            };
            // Whether anywhere stood on is within reach of a place.
            const auto near = [&](const glm::vec3& spot, float reach)
            {
                const auto [deck, x, z] = cellAt(spot);
                const int cells = static_cast<int>(std::ceil(reach / kStep));
                for (int i = -cells; i <= cells; ++i)
                {
                    for (int j = -cells; j <= cells; ++j)
                    {
                        const auto it = seen.find({deck, x + i, z + j});
                        if (it != seen.end() && it->second && std::hypot(static_cast<float>(i), static_cast<float>(j)) * kStep <= reach)
                        {
                            return true;
                        }
                    }
                }
                return false;
            };
            const ShipLayout::Ramp& ramp = layout.ramps.front();
            const glm::vec3 top = ramp.hinge - ramp.down * 0.6f;
            for (int i = -4; i <= 4; ++i)
            {
                go(cellAt(top - ramp.down * 0.1f * static_cast<float>(i)));
            }
            REQUIRE_FALSE(open.empty());
            const auto spread = [&]
            {
                while (!open.empty())
                {
                    const auto [deck, x, z] = open.back();
                    open.pop_back();
                    go({deck, x + 1, z});
                    go({deck, x - 1, z});
                    go({deck, x, z + 1});
                    go({deck, x, z - 1});
                }
            };
            spread();
            for (const ShipLayout::Flight& flight : layout.flights)
            {
                const glm::vec3 along{std::sin(flight.yaw), 0.0f, std::cos(flight.yaw)};
                CHECK(near(flight.foot - along * 0.5f, 0.35f));
                const glm::vec3 up = flight.foot + along * (flight.run + 0.5f) + glm::vec3(0.0f, flight.rise, 0.0f);
                go(cellAt(up));
                CHECK(near(up, 0.35f));
            }
            spread();

            for (const ShipLayout::Box& door : layout.doors)
            {
                // (Through its thinner way, half a metre either side of it.)
                const glm::vec3 middle{(door.min.x + door.max.x) * 0.5f, door.min.y, (door.min.z + door.max.z) * 0.5f};
                const bool alongX = door.max.x - door.min.x < door.max.z - door.min.z;
                const glm::vec3 side = alongX ? glm::vec3((door.max.x - door.min.x) * 0.5f + 0.5f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, (door.max.z - door.min.z) * 0.5f + 0.5f);
                INFO("doorway " << door.name);
                CHECK(near(middle + side, 0.4f));
                CHECK(near(middle - side, 0.4f));
            }
            for (const ShipLayout::Room& room : layout.rooms)
            {
                const auto stood = std::count_if(seen.begin(), seen.end(),
                                                 [&](const auto& cell) { return cell.second && layout.RoomAt(spotOf(cell.first) + glm::vec3(0.0f, 0.1f, 0.0f)) == &room; });
                INFO("room " << room.name);
                CHECK(stood >= 6);
            }
            for (const ModelSocket& socket : fittings->sockets)
            {
                const std::string& name = socket.name;
                const bool worked = name == "terminal_screen" || name == "loadout_screen" || name == "suit_locker" || name == "locker" || name == "console" ||
                                    name == "helm" || name == "hatch_control_0" || name.rfind("panel_", 0) == 0 || name.rfind("ammo_", 0) == 0;
                const bool stoodAt = name.rfind("spawn_", 0) == 0;
                if (!worked && !stoodAt)
                {
                    continue;
                }
                glm::vec3 spot = socket.position;
                spot.y = ShipLayout::DeckFloor(ShipLayout::DeckOf(spot.y));
                INFO(name << " at " << spot.x << " " << spot.y << " " << spot.z);
                CHECK(near(spot, stoodAt ? 0.3f : 1.4f));
            }
            // And every seat sat in (you, 2026-12-13): got to, its cushion at a seat's height, and a head's room over it.
            CHECK(aboard.ship.Chairs().size() >= 5);
            for (const ShipMap::Chair& chair : aboard.ship.Chairs())
            {
                if (!chair.here)
                {
                    continue;
                }
                const glm::vec3 cushion = chair.at.position - ShipMap::ToWorld(glm::vec3(0.0f));
                INFO("seat at " << cushion.x << " " << cushion.y << " " << cushion.z);
                CHECK(near(cushion - glm::vec3(0.0f, chair.high, 0.0f), 1.1f));
                CHECK((chair.high > 0.4f && chair.high < 0.62f));
                const glm::vec3 over = chair.at.Apply({0.0f, 0.1f, 0.0f});
                CHECK_FALSE(aboard.physics.RayCastStatic(over, {0.0f, 1.0f, 0.0f}, 0.95f).hit);
                CHECK_FALSE(aboard.physics.RayCastStatic(chair.at.Apply({0.0f, 0.75f, 0.0f}), chair.at.rotation * glm::vec3(0.0f, 0.0f, -1.0f), 0.35f).hit);
            }
        }
    }
    aboard.ship.SetKind(aboard.scene, aboard.meshes, kStarterShip.id); // (whose ship it is is kept past this one)
}

TEST_CASE("Each ship bought costs more than the last and has more slots for modules", "[ship]")
{
    // The slow ladder (MASTER_PLAN, option C): the starter has no slots; every frame after it costs more and has more.
    REQUIRE(std::size(kShipKinds) >= 2);
    CHECK(kShipKinds[0].starter);
    CHECK(kShipKinds[0].price == 0);
    CHECK(kShipKinds[0].slots == 0);
    for (size_t i = 1; i < std::size(kShipKinds); ++i)
    {
        INFO(kShipKinds[i].id);
        CHECK_FALSE(kShipKinds[i].starter);
        CHECK(kShipKinds[i].price > kShipKinds[i - 1].price);
        CHECK(kShipKinds[i].slots > kShipKinds[i - 1].slots);
    }
}

TEST_CASE("Every screen in a later ship faces into a room, and her way in's control out of her", "[ship]")
{
    // A fitting faces the way somebody looking at it looks back (its own +z, as the game turns it): a screen on a wall into the
    // room it is in, and the control by the way in out to whoever comes to it -- not into a wall, nor under her (FIX 949).
    UseAssets();
    for (const ShipKind& kind : kShipKinds)
    {
        if (kind.starter)
        {
            continue;
        }
        INFO(kind.id);
        const std::shared_ptr<ModelAsset> fittings = Vehicles::Load(kind.interiorModel);
        REQUIRE(fittings != nullptr);
        const ShipLayout layout = ShipLayout::Read(*fittings);
        for (const ModelSocket& socket : fittings->sockets)
        {
            const bool screen = socket.name == "terminal_screen" || socket.name == "loadout_screen" || socket.name.rfind("briefing_screen_", 0) == 0 ||
                                socket.name.rfind("panel_", 0) == 0;
            const glm::vec3 faces = socket.Rotation() * glm::vec3(0.0f, 0.0f, 1.0f);
            INFO(socket.name);
            if (screen)
            {
                // (Into the room it is in, not through its wall into the next.)
                const ShipLayout::Room* in = layout.RoomAt(socket.position);
                CHECK(in != nullptr);
                CHECK(layout.RoomAt(socket.position + glm::normalize(glm::vec3(faces.x, 0.0f, faces.z)) * 0.6f) == in);
            }
            else if (socket.name == "console")
            {
                // The briefing table's front (its own -z) to where the crew stand.
                glm::vec3 crew{0.0f};
                for (const ModelSocket& spot : fittings->sockets)
                {
                    crew += spot.name.rfind("spawn_", 0) == 0 ? spot.position / 8.0f : glm::vec3(0.0f);
                }
                CHECK(glm::dot(socket.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f), crew - socket.position) > 0.0f);
            }
            else if (socket.name == "hatch_control_1")
            {
                // Out from her: three metres on, nowhere aboard.
                CHECK_FALSE(layout.Inside(socket.position + glm::normalize(glm::vec3(faces.x, 0.0f, faces.z)) * 3.0f + glm::vec3(0.0f, 1.5f, 0.0f)));
            }
        }
    }
}

TEST_CASE("Every slot of every ship has each module's room, and a screen on the benches worked at", "[ship]")
{
    for (const ShipKind& kind : kShipKinds)
    {
        const std::shared_ptr<const ModelAsset> rooms = Vehicles::Load(kind.interiorModel);
        const std::shared_ptr<const ModelAsset> hull = Vehicles::Load(kind.hullModel);
        REQUIRE(rooms != nullptr);
        REQUIRE(hull != nullptr);
        const auto has = [](const ModelAsset& model, const std::string& name)
        { return std::any_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& part) { return part.name.rfind(name, 0) == 0; }); };
        for (int slot = 1; slot <= kind.slots; ++slot)
        {
            for (const char* key : {"drive", "sensors", "cargo", "medbay", "workshop", "lab", "armoury", "quarters"})
            {
                const std::string prefix = "slot" + std::to_string(slot) + "_" + key + "_";
                INFO(kind.id << ", " << prefix);
                CHECK(has(*rooms, prefix));
                CHECK(has(*hull, prefix));
            }
            for (const char* bench : {"workshop", "lab"})
            {
                const std::string prefix = "slot" + std::to_string(slot) + "_" + bench + "_";
                INFO(kind.id << ", " << prefix);
                CHECK(has(*rooms, prefix + "bench_screen"));
                CHECK(has(*rooms, prefix + "bench_case"));
            }
        }
    }
    const std::shared_ptr<const ModelAsset> shuttle = Vehicles::Load("shuttle");
    REQUIRE(shuttle != nullptr);
    CHECK(std::any_of(shuttle->parts.begin(), shuttle->parts.end(), [](const ModelPart& part) { return part.name == Shuttle::kLocker; }));
}
