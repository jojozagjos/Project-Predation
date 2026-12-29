#include "Engine/Core/Paths.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/World/Cargo.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/FacilityMall.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/Outpost.h"
#include "Game/World/OutpostInteriors.h"
#include "Game/World/ShipMap.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/SiteMap.h"
#include "Game/World/SitePlan.h"
#include "Game/World/StationPort.h"
#include "Game/World/Vehicles.h"
#include "Game/World/WorldObjects.h"

#include "Tests/FloatingParts.h"
#include "Tests/OverlapFinder.h"
#include "Tests/SharedFaces.h"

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
// The ship is modelled (Assets/Models/Ships)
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
    CHECK(aboard.ship.Placements().lockers.size() == 1);
    CHECK(aboard.ship.Placements().ammoCrates.size() == 1);
    // Nothing is laid out on the benches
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
        // Nothing overhead but the ceiling, well above a head
        const RayHit above = aboard.physics.RayCastStatic(spawn + glm::vec3(0.0f, 0.2f, 0.0f), {0.0f, 1.0f, 0.0f}, 10.0f);
        REQUIRE(above.hit);
        CHECK(above.distance > 2.3f);
        CHECK(aboard.ship.Contains(spawn));
    }
    // The ship is well away from everywhere else
    CHECK_FALSE(aboard.ship.Contains({0.0f, 0.0f, 0.0f}));
    CHECK_FALSE(aboard.ship.Contains({250.0f, 0.0f, 40.0f}));
}

TEST_CASE("The loadout locker is the first thing seen coming into the loadout room, its screen on its face", "[ship]")
{
    Aboard aboard;
    const CinePose locker = aboard.ship.LoadoutLocker();
    // In the loadout room, to starboard of the corridor
    const glm::vec3 local = locker.position - ShipSpec::kOrigin;
    CHECK(local.x > 1.0f);
    CHECK(local.z > -4.0f);
    CHECK(local.z < 3.5f);
    CHECK(local.y > 1.2f);
    CHECK(local.y < 1.8f);
    // Facing into the room, towards the door
    const glm::vec3 facing = locker.rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    CHECK(facing.x < -0.99f);
    // Nothing between the doorway and it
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
    // Forward of the meeting room's screens, just aft of the seats
    float width = 0.0f;
    CHECK(aboard.ship.BriefingScreen(0, width).position.z > console.position.z);
    CHECK(width > 1.5f);
    CHECK(std::abs(local.x) < 1.0f);
    CHECK(local.z > -17.5f);
    CHECK(local.z < -13.0f);
    // Its front (-z of its own) looks into the room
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
    // Standing in the hangar, on its floor
    const glm::vec3 home = aboard.ship.Shuttle().Home().position;
    CHECK(aboard.ship.InHangar(home + glm::vec3(0.0f, 1.0f, 0.0f)));
    const RayHit under = aboard.physics.RayCastStatic(home + glm::vec3(1.3f, 0.2f, -2.0f), {0.0f, -1.0f, 0.0f}, 2.0f);
    REQUIRE(under.hit);
    CHECK(std::abs(under.position.y - home.y) < 0.05f);

    // Open, each leaf hangs down under the floor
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
        // Out of the middle, where the shuttle falls through
        CHECK(std::abs(open.x) > 3.5f);
    }
}

TEST_CASE("The shuttle bay is sealed before its air is pumped out, and nobody is ever shut out of it", "[ship][bay]")
{
    Aboard aboard;
    ShipMap& ship = aboard.ship;
    const auto run = [&](float seconds, bool blocked, bool settle)
    {
        for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f)
        {
            ship.UpdateBay(aboard.scene, aboard.meshes, 1.0f / 60.0f, blocked, settle);
        }
    };
    // Through the forward doorway, crew section to bay, at chest height
    const auto through = [&]()
    {
        const glm::vec3 from = ShipMap::ToWorld({0.0f, 1.3f, 1.5f});
        // Not as far as the shuttle's nose, a metre into the bay
        return !aboard.physics.RayCast(from, {0.0f, 0.0f, 1.0f}, 2.6f).hit;
    };
    run(0.5f, false, true);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK_FALSE(ship.BayLocked());
    CHECK(through());

    // Sealed and told to pump out
    ship.SealBay();
    ship.PumpBay(true, 3.0f);
    run(0.8f, false, false);
    CHECK(ship.BayPressure() == 1.0f);
    run(6.0f, false, false);
    CHECK(ship.BayDoorsShut());
    CHECK(ship.BayPressure() == 0.0f);
    CHECK_FALSE(through());
    // Empty, somebody at the door does not open it
    run(1.0f, true, false);
    CHECK_FALSE(through());

    run(8.0f, false, true);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK_FALSE(ship.BayLocked());
    CHECK(through());

    // Sealed with somebody in the doorway
    ship.SealBay();
    ship.PumpBay(true, 3.0f);
    run(3.0f, true, false);
    CHECK(ship.BayPressure() == 1.0f);
    CHECK(through());

    // Coming back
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
    Aboard aboard;
    ShipMap& ship = aboard.ship;
    // Through the hatch, from the ops room out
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
    // Asked shut with somebody in the doorway
    ship.SetHatchOpen(false);
    run(3.0f, true);
    CHECK(open());
    run(3.0f, false);
    CHECK_FALSE(open());
}

TEST_CASE("No two parts of a vehicle share a surface facing the same way, which would flicker", "[ship][vehicle]")
{
    UseAssets();
    // Two faces in one plane, facing the same way and overlapping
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
                        // Buried: just outside the shared face is inside some other part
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
// Whether a point is inside any part of a model that is not turned, grown by `margin`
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
    return i == 0 ? Outpost::kKestrelSeed : (static_cast<uint32_t>(i) * 2654435761u + 0x51u) | 1u;
}
OutpostStyle Cirra()
{
    OutpostStyle cirra;
    cirra.mark = true;
    cirra.standard = true;
    cirra.operations = "OPERATIONS HALL";
    return cirra;
}
// The first of them Kestrel, as it is in every campaign
std::shared_ptr<const Outpost::Layout> OutpostAt(int i)
{
    return Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), i == 0 ? Cirra() : OutpostStyle{});
}

} // namespace

TEST_CASE("No ship, inside or out, nor the shuttle, has two of its materials in one plane, which would flicker", "[ship][flicker]")
{
    UseAssets();
    const auto check = [](const std::string& name, const std::vector<std::shared_ptr<ModelAsset>>& models)
    {
        OverlapFinder finder;
        std::vector<TurnedBox> solids;
        for (const std::shared_ptr<ModelAsset>& model : models)
        {
            REQUIRE(model != nullptr);
            for (const ModelPart& part : model->parts)
            {
                // A room's walls and deck are the game's own
                if (part.name.rfind("room_", 0) == 0)
                {
                    AABB room = model->BuildPartMesh(part).ComputeBounds();
                    const glm::vec3 at(model->PartMatrixAt(part, nullptr, 0.0f)[3]);
                    room.min += at;
                    room.max += at;
                    const auto wall = [&](const glm::vec3& lo, const glm::vec3& hi) { solids.push_back(TurnedBox::Of(part.name, glm::mat4(1.0f), lo, hi)); };
                    wall({room.min.x - 0.3f, room.min.y - 0.1f, room.min.z - 0.3f}, {room.max.x + 0.3f, room.min.y, room.max.z + 0.3f});
                    wall({room.min.x - 0.06f, room.min.y, room.min.z}, {room.min.x, room.max.y, room.max.z});
                    wall({room.max.x, room.min.y, room.min.z}, {room.max.x + 0.06f, room.max.y, room.max.z});
                    wall({room.min.x, room.min.y, room.min.z - 0.06f}, {room.max.x, room.max.y, room.min.z});
                    wall({room.min.x, room.min.y, room.max.z}, {room.max.x, room.max.y, room.max.z + 0.06f});
                }
                // Not what is only bumped into or measured by
                const auto starts = [&](const char* with) { return part.name.rfind(with, 0) == 0; };
                if (part.name.find("solid_") != std::string::npos || starts("stage_") || starts("room_") || starts("stairs_") || starts("furniture") || !part.visible)
                {
                    continue;
                }
                const glm::mat4 place = model->PartMatrixAt(part, nullptr, 0.0f);
                finder.Add(part.name + (model == models.front() ? "" : " (inside)"), model->BuildPartMesh(part), place);
                if (part.shape == PartShape::Box && part.glass <= 0.0f)
                {
                    solids.push_back(TurnedBox::Of(part.name, place, part.size * -0.5f, part.size * 0.5f));
                }
            }
        }
        // What is fitted in a slot is there one at a time
        const auto module = [](const std::string& part) { return part.rfind("slot", 0) == 0 ? part.substr(0, part.find('_', part.find('_') + 1)) : std::string(); };
        const auto found = finder.Find(solids, -1.0e9f, [&](const std::string& a, const std::string& b)
                                       { return a.substr(0, a.find(' ')) == b.substr(0, b.find(' ')) || a == "ramp_" + b || b == "ramp_" + a || (!module(a).empty() && !module(b).empty() && module(a) != module(b) && module(a).substr(0, module(a).find('_')) == module(b).substr(0, module(b).find('_'))); });
        std::string text;
        for (size_t i = 0; i < found.size() && i < 40; ++i)
        {
            text += OverlapFinder::Text(found[i]) + "\n";
        }
        INFO(name << ": " << found.size() << "\n" << text);
        CHECK(found.empty());
    };
    for (const ShipKind& kind : kShipKinds)
    {
        check(kind.id, {Vehicles::Load(kind.hullModel), Vehicles::Load(kind.interiorModel)});
    }
    const std::shared_ptr<ModelAsset> shuttle = Vehicles::Load("shuttle");
    check("shuttle", {shuttle});
    for (const float time : {0.0f, Shuttle::kRampShut})
    {
        check("shuttle, her doors at " + std::to_string(time), {std::make_shared<ModelAsset>(Vehicles::Posed(*shuttle, Shuttle::kDoorsClip, time))});
    }
}

TEST_CASE("Every later ship's rooms are panelled, clear of their doorways, their controls and each other", "[ship][flicker]")
{
    UseAssets();
    for (const ShipKind& kind : kShipKinds)
    {
        const std::shared_ptr<ModelAsset> interior = Vehicles::Load(kind.interiorModel);
        REQUIRE(interior != nullptr);
        const ShipLayout layout = ShipLayout::Read(*interior);
        if (layout.rooms.empty())
        {
            continue;
        }
        INFO(kind.id);
        const std::vector<ShipPanels::Piece> pieces = ShipMap::PanelsOf(layout, *interior);
        size_t triangles = 0;
        int kinds[ShipPanels::kKinds] = {};
        OverlapFinder finder;
        int inDoors = 0;
        int overControls = 0;
        for (const ShipPanels::Piece& piece : pieces)
        {
            triangles += piece.mesh.indices.size() / 3;
            ++kinds[static_cast<int>(piece.kind)];
            finder.Add("panel_" + std::to_string(static_cast<int>(piece.kind)), piece.mesh, glm::mat4(1.0f));
            for (const MeshVertex& vertex : piece.mesh.vertices)
            {
                for (const ShipLayout::Box& door : layout.doors)
                {
                    inDoors += glm::all(glm::greaterThan(vertex.position, door.min + 0.002f)) && glm::all(glm::lessThan(vertex.position, door.max - 0.002f)) ? 1 : 0;
                }
                for (const ModelSocket& socket : interior->sockets)
                {
                    const bool control = socket.name.rfind("panel_", 0) == 0 || socket.name.rfind("hatch_control", 0) == 0;
                    overControls += control && glm::distance(vertex.position, socket.position) < 0.3f ? 1 : 0;
                }
            }
        }
        for (const ModelPart& part : interior->parts)
        {
            const auto starts = [&](const char* with) { return part.name.rfind(with, 0) == 0; };
            if (part.visible && !starts("solid_") && !starts("room_") && !starts("stairs_"))
            {
                finder.Add(part.name, interior->BuildPartMesh(part), interior->PartMatrixAt(part, nullptr, 0.0f));
            }
        }
        CHECK(kinds[static_cast<int>(ShipPanels::Kind::Frame)] > 2);
        CHECK(kinds[static_cast<int>(ShipPanels::Kind::Upper)] > 2);
        CHECK(kinds[static_cast<int>(ShipPanels::Kind::Beam)] > 2);
        CHECK(kinds[static_cast<int>(ShipPanels::Kind::Slope)] > 4);
        CHECK(triangles < 14000);
        CHECK(inDoors == 0);
        CHECK(overControls == 0);
        const auto found = finder.Find({}, -1.0e9f, [](const std::string& a, const std::string& b) { return a.rfind("panel_", 0) != 0 && b.rfind("panel_", 0) != 0; });
        std::string text;
        for (size_t i = 0; i < found.size() && i < 20; ++i)
        {
            text += OverlapFinder::Text(found[i]) + "\n";
        }
        INFO(triangles << " triangles, " << found.size() << " overlaps\n" << text);
        CHECK(found.empty());
    }
}

TEST_CASE("Every pad a ship sets down on holds the biggest ship there will be, with nothing tall standing in its way", "[ship][outpost]")
{
    const glm::vec4 ship = ShipSpec::kLargestShip;
    for (int i = 0; i < 16; ++i)
    {
        INFO("outpost " << i);
        // Whichever of its pads they come down on
        const std::shared_ptr<const Outpost::Layout> layout = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), OutpostStyle{}, i % 4);
        CHECK(layout->berths.size() >= 2);
        CHECK(glm::length(layout->berths.front().ship) < 0.01f);
        int off = 0;
        for (float u = 0.0f; u <= 1.001f; u += 0.1f)
        {
            for (float v = 0.0f; v <= 1.001f; v += 0.1f)
            {
                const glm::vec2 point{glm::mix(ship.x + 0.01f, ship.z - 0.01f, u), glm::mix(ship.y + 0.01f, ship.w - 0.01f, v)};
                using Kind = OutpostGround::Kind;
                const Kind there = layout->made.At(point);
                if (there != Kind::Pad && there != Kind::White && there != Kind::Warning)
                {
                    UNSCOPED_INFO("off the pad at " << point.x << " " << point.y);
                    ++off;
                }
            }
        }
        CHECK(off == 0);
        // Nothing standing higher than 1.5 m over the slab inside it
        for (const ModelPart& part : layout->solid.parts)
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
                FAIL_CHECK(part.name << " stands in the way, " << low.x << " " << low.z << " to " << high.x << " " << high.z << ", " << high.y - KestrelStation::kSlabTop << " m high");
            }
        }
    }
}

TEST_CASE("The stores, the workshop and the ship yard are walked into: each its own hall, its stand clear to walk up to and work at", "[ship][outpost]")
{
    const auto check = [](const std::string& where, const Outpost::Layout& layout)
    {
        static constexpr FacilityLayout::Purpose kHalls[] = {FacilityLayout::Purpose::Workshop, FacilityLayout::Purpose::Shop, FacilityLayout::Purpose::Assembly};
        for (size_t which = 0; which < layout.stands.size(); ++which)
        {
            INFO(where << ", stand " << which);
            const Outpost::StandPlace& place = layout.stands[which];
            const auto in = std::find_if(layout.buildings.begin(), layout.buildings.end(), [&](const Outpost::Layout::Building& building)
                                         { return place.foot.x > building.box.x && place.foot.x < building.box.z && place.foot.z > building.box.y && place.foot.z < building.box.w; });
            REQUIRE(in != layout.buildings.end());
            const FacilityLayout& plan = in->layout;
            const glm::ivec2 cell(glm::floor(glm::vec2(place.foot.x - plan.origin.x, place.foot.z - plan.origin.z) / FacilityLayout::kCell));
            const int room = plan.RoomAt(0, cell.x, cell.y);
            REQUIRE(room >= 0);
            const bool mall = !plan.concourse.empty();
            CHECK(room == (mall ? plan.stalls[which].room : plan.entranceRoom));
            CHECK(plan.rooms[static_cast<size_t>(room)].purpose == kHalls[which]);
            CHECK(plan.rooms[static_cast<size_t>(room)].tall);
            CHECK(std::abs(place.foot.y - plan.origin.y) < 0.02f);
            // Facing whoever comes in, nothing between
            const float yaw = glm::radians(place.yaw);
            const glm::vec3 out{std::sin(yaw), 0.0f, std::cos(yaw)};
            const glm::vec3 along{out.z, 0.0f, -out.x};
            glm::vec3 door = FacilityMap::ExitOutside(plan, plan.exits.front(), 0.0f);
            if (mall)
            {
                // Its own door, off the concourse
                const auto own = std::find_if(plan.doors.begin(), plan.doors.end(), [&](const FacilityLayout::Door& each) { return each.floor == 0 && each.room == room; });
                REQUIRE(own != plan.doors.end());
                const glm::vec2 half = own->side == 0 ? glm::vec2(1.0f, 0.5f) : glm::vec2(0.5f, 1.0f);
                door = plan.origin + glm::vec3(static_cast<float>(own->cell.x) + half.x, 0.0f, static_cast<float>(own->cell.y) + half.y) * FacilityLayout::kCell;
            }
            const float across = std::abs(glm::dot(door - place.foot, along));
            CHECK(across < 0.1f);
            const float ahead = glm::dot(door - place.foot, out);
            CHECK(ahead > 6.0f);
            glm::vec3 low{1.0e9f};
            glm::vec3 high{-1.0e9f};
            for (const float side : {-0.55f, 0.55f})
            {
                for (const float way : {-0.25f, ahead - 0.8f})
                {
                    const glm::vec3 at = place.foot + along * side + out * way;
                    low = glm::min(low, at);
                    high = glm::max(high, at);
                }
            }
            low.y += 0.2f;
            high.y += 2.0f;
            for (const FacilityMap::Piece& piece : FacilityMap::Draw(plan).pieces)
            {
                const float s = std::abs(std::sin(piece.yaw));
                const float c = std::abs(std::cos(piece.yaw));
                const glm::vec3 half = glm::vec3(piece.size.x * c + piece.size.z * s, piece.size.y, piece.size.x * s + piece.size.z * c) * 0.5f;
                const glm::vec3 lo = piece.centre - half;
                const glm::vec3 hi = piece.centre + half;
                INFO("kind " << static_cast<int>(piece.kind) << " from " << lo.x << " " << lo.y << " " << lo.z << " to " << hi.x << " " << hi.y << " " << hi.z);
                CHECK_FALSE((lo.x < high.x && hi.x > low.x && lo.y < high.y && hi.y > low.y && lo.z < high.z && hi.z > low.z));
            }
        }
    };
    for (int i = 0; i < 24; ++i)
    {
        check("outpost " + std::to_string(i), *OutpostAt(i));
    }
    // One nobody keeps as well
    OutpostStyle abandoned;
    abandoned.abandoned = true;
    for (int i = 0; i < 6; ++i)
    {
        check("abandoned " + std::to_string(i), *Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), abandoned));
    }
}

TEST_CASE("Every outpost is its own, planned the same from the same seed", "[ship][outpost]")
{
    const glm::vec3 ground{0.4f};
    const glm::vec3 rock{0.3f};
    const std::shared_ptr<const Outpost::Layout> first = Outpost::Generate(OutpostSeed(3), ground, rock);
    Outpost::Generate(OutpostSeed(4), ground, rock); // Only the last is kept
    const std::shared_ptr<const Outpost::Layout> second = Outpost::Generate(OutpostSeed(3), ground, rock);
    REQUIRE(first != second);
    const Outpost::Layout& a = *first;
    const Outpost::Layout& b = *second;
    REQUIRE(a.solid.parts.size() == b.solid.parts.size());
    REQUIRE(a.dressing.parts.size() == b.dressing.parts.size());
    for (size_t i = 0; i < a.solid.parts.size(); ++i)
    {
        REQUIRE(a.solid.parts[i].position == b.solid.parts[i].position);
        REQUIRE(a.solid.parts[i].size == b.solid.parts[i].size);
    }
    REQUIRE(a.lamps.size() == b.lamps.size());

    // They differ from one another
    std::vector<std::vector<int>> shapes;
    std::vector<glm::vec2> pads;
    int tracks = 0;
    for (int i = 0; i < 24; ++i)
    {
        const std::shared_ptr<const Outpost::Layout> each = Outpost::Generate(OutpostSeed(i), ground, rock);
        // A track out of it always ends at something
        if (!each->roads.empty())
        {
            ++tracks;
            CHECK(glm::distance(each->far, each->roads.front().line.back()) < 4.0f);
        }
        // Its ground from over it, forty metres to a square
        std::vector<int> shape;
        for (float z = -300.0f; z < 400.0f; z += 40.0f)
        {
            for (float x = -500.0f; x < 500.0f; x += 40.0f)
            {
                shape.push_back(each->made.ToRoad({x, z}) < 6.0f ? 2 : each->made.Made({x, z}) ? 1 : 0);
            }
        }
        for (const std::vector<int>& other : shapes)
        {
            int apart = 0;
            for (size_t k = 0; k < shape.size(); ++k)
            {
                apart += shape[k] != other[k] ? 1 : 0;
            }
            INFO("outposts " << i << " and " << &other - shapes.data());
            CHECK(apart > 10);
        }
        shapes.push_back(std::move(shape));
        pads.push_back(each->berths.front().half);
    }
    // And the pads the ship comes down on are not all one shape
    std::sort(pads.begin(), pads.end(), [](const glm::vec2& p, const glm::vec2& q) { return p.x != q.x ? p.x < q.x : p.y < q.y; });
    CHECK(std::unique(pads.begin(), pads.end()) - pads.begin() >= 4);
    INFO(tracks << " tracks");
    CHECK(tracks >= 20);
}

TEST_CASE("An outpost has its name to put up, lamps enough to light it, and nothing where people and cameras stand", "[ship][outpost]")
{
    // The spots every outpost keeps clear, in the ship's frame
    const glm::vec3 cameras[] = {{-40.0f, 3.0f, -22.0f}, {-38.0f, 3.4f, -18.0f}, {-19.0f, 1.6f, -18.0f}, {-18.5f, 1.8f, -14.0f},
                                 {-42.0f, 2.2f, -78.0f}, {-44.0f, 2.0f, -74.0f}, {18.0f, 10.0f, 42.0f}, {16.0f, 16.0f, 30.0f}};
    const float s = KestrelStation::kSlabTop;
    const float cross = (KestrelStation::kCrossFrom + KestrelStation::kCrossTo) * 0.5f;
    for (int i = 0; i < 40; ++i)
    {
        const std::shared_ptr<const Outpost::Layout> planned = OutpostAt(i);
        const Outpost::Layout& layout = *planned;
        INFO("outpost " << i);
        CHECK(layout.lamps.size() >= 12);
        // Uploaded by name: one of them over the other else
        CHECK(!layout.solid.name.empty());
        CHECK(layout.solid.name != layout.dressing.name);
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
        // Where the crew stand when they come off the ship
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
        for (float x = -9.6f; x > layout.berths.front().at.x - layout.berths.front().half.x; x -= 0.5f)
        {
            const ModelPart* part = PartAt(layout.solid, {x, s + 1.0f, cross});
            INFO("the walk at " << x << " blocked by " << (part ? part->name : ""));
            CHECK(part == nullptr);
        }
        // The way the ship comes in, low over the pad's front along its middle
        for (const ModelAsset* model : {&layout.solid, &layout.dressing})
        {
            for (const ModelPart& part : model->parts)
            {
                if (std::abs(part.position.x) < 22.0f && part.position.z + part.size.z * 0.5f < -40.0f && part.rotation == glm::vec3(0.0f))
                {
                    INFO(part.name << " at " << part.position.x << " " << part.position.z);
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
        const std::shared_ptr<const Outpost::Layout> planned = OutpostAt(i);
        const Outpost::Layout& layout = *planned;
        const std::vector<std::string> found = SharedFaces({&hull, &layout.solid, &layout.dressing}, KestrelStation::kSlabTop + 0.01f);
        INFO("outpost " << i);
        for (const std::string& pair : found)
        {
            UNSCOPED_INFO(pair);
        }
        CHECK(found.empty());
    }
}

TEST_CASE("Nothing at an outpost hangs in the air, in it or out on the land", "[ship][outpost]")
{
    UseAssets();
    for (int i = 0; i < 10; ++i)
    {
        INFO("outpost " << i);
        const std::shared_ptr<const Outpost::Layout> planned = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), i == 0 ? Cirra() : OutpostStyle{}, i % 3);
        std::vector<TurnedBox> boxes;
        AddBoxes(planned->solid.parts, planned->solid, boxes);
        AddBoxes(planned->dressing.parts, planned->dressing, boxes);
        AddProps(planned->props, boxes);
        for (const Outpost::Layout::Building& building : planned->buildings)
        {
            boxes.push_back(TurnedBox::Of("building", glm::mat4(1.0f), {building.box.x, building.floor - 0.5f, building.box.y}, {building.box.z, building.roof + 1.0f, building.box.w}));
            // What stands out over its way in: a roof, and what holds that up or frames it
            const FacilityMall::Board board = FacilityMall::NameBoard(building.layout);
            if (!board.there)
            {
                continue;
            }
            const FacilityMall::Canopy canopy = FacilityMall::FrontCanopy(building.layout);
            const glm::vec3 along{board.facing.z, 0.0f, -board.facing.x};
            const auto box = [&](const glm::vec3& a, const glm::vec3& b) { boxes.push_back(TurnedBox::Of("front", glm::mat4(1.0f), glm::min(a, b), glm::max(a, b))); };
            const glm::vec3 foot{board.at.x - board.facing.x * 0.32f, building.floor, board.at.z - board.facing.z * 0.32f};
            const float half = board.size.x * 0.5f + 0.5f;
            if (canopy.there)
            {
                box({canopy.rect.x, building.floor + canopy.under, canopy.rect.y}, {canopy.rect.z, building.floor + canopy.under + 0.25f, canopy.rect.w});
            }
            const bool columns = canopy.there && canopy.under > 3.5f;
            const float out = columns ? glm::length(glm::vec2(canopy.rect.z - canopy.rect.x, canopy.rect.w - canopy.rect.y) * glm::vec2(board.facing.x, board.facing.z)) - 0.5f : 0.8f;
            for (const float s : {-1.0f, 1.0f})
            {
                if (columns || !canopy.there)
                {
                    const glm::vec3 middle = foot + along * (s * (columns ? half : half + 0.35f)) + board.facing * out;
                    const glm::vec3 reach = columns ? glm::vec3(0.25f, 0.0f, 0.25f) : glm::abs(along) * 0.35f + glm::abs(board.facing) * 0.79f;
                    box(middle - reach, middle + reach + glm::vec3(0.0f, 4.0f, 0.0f));
                }
            }
        }
        const std::vector<std::string> floating = FloatingParts(boxes, KestrelStation::kSlabTop, 0.05f);
        for (size_t k = 0; k < floating.size() && k < 12; ++k)
        {
            UNSCOPED_INFO(floating[k]);
        }
        CHECK(floating.empty());
        for (const SitePlan::Outlying& piece : planned->outlying)
        {
            std::vector<TurnedBox> own;
            AddBoxes(piece.solid, planned->solid, own);
            AddBoxes(piece.dressing, planned->solid, own);
            const std::vector<std::string> loose = FloatingParts(own, 0.0f);
            for (size_t k = 0; k < loose.size() && k < 6; ++k)
            {
                UNSCOPED_INFO("out on the land: " << loose[k]);
            }
            CHECK(loose.empty());
        }
    }
}

TEST_CASE("The cinematics of setting down and taking off see the ship, at Kestrel and at every outpost", "[ship][outpost][kestrel]")
{
    // Each camera's places and the middle of the ship as it looks at it
    struct Sight
    {
        glm::vec3 eye;
        glm::vec3 ship;
    };
    const Sight sights[] = {{{-13.0f, 0.4f, -40.0f}, {0.0f, 16.0f, 0.0f}}, {{-12.6f, 0.6f, -37.0f}, {0.0f, 16.0f, 0.0f}},
                            {{-13.5f, 0.8f, -36.0f}, {0.0f, 1.0f, 0.0f}}, {{-13.0f, 1.0f, -31.0f}, {0.0f, 1.0f, 0.0f}},
                            {{9.0f, 0.4f, 22.0f}, {0.0f, 16.0f, 0.0f}}, {{12.0f, 19.0f, 60.0f}, {0.0f, 16.0f, -6.0f}}};
    const auto check = [&](const ModelAsset& solid, const ModelAsset& dressing, const std::string& where)
    {
        for (const Sight& sight : sights)
        {
            // Up to the ship's side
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
    for (int i = 0; i < 20; ++i)
    {
        const std::shared_ptr<const Outpost::Layout> layout = OutpostAt(i);
        check(layout->solid, layout->dressing, "outpost " + std::to_string(i));
    }
}

TEST_CASE("An outpost's blocks can be gone into: planned inside as a facility's buildings, fitted to their outsides, their doors under their canopies", "[ship][outpost]")
{
    constexpr float kReach = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
    size_t enterable = 0;
    for (int i = 0; i < 8; ++i)
    {
        INFO("outpost " << i);
        const std::shared_ptr<const Outpost::Layout> planned = OutpostAt(i);
        const Outpost::Layout& layout = *planned;
        enterable += layout.buildings.size();
        CHECK(layout.buildings.size() >= 4);
        for (const Outpost::Layout::Building& building : layout.buildings)
        {
            const FacilityLayout& plan = building.layout;
            INFO("building at " << building.box.x << " " << building.box.y);
            // As big as its box, no smaller than seven cells a side
            CHECK(plan.width >= 7);
            CHECK(plan.depth >= 7);
            CHECK(std::abs(plan.origin.x - kReach - building.box.x) < 0.01f);
            CHECK(std::abs(plan.origin.z - kReach - building.box.y) < 0.01f);
            CHECK(std::abs(plan.origin.x + static_cast<float>(plan.width) * FacilityLayout::kCell + kReach - building.box.z) < 0.01f);
            CHECK(std::abs(plan.origin.z + static_cast<float>(plan.depth) * FacilityLayout::kCell + kReach - building.box.w) < 0.01f);
            CHECK(std::abs(plan.GroundLevel() + static_cast<float>(plan.floors) * FacilityLayout::kStorey - building.roof) < 0.01f);
            CHECK(plan.floors <= 4);
            // Every room reached from its way in, nothing locked, nothing to take; only the mall has more ways out than a roller door
            const bool mall = !plan.concourse.empty();
            REQUIRE(!plan.exits.empty());
            CHECK(plan.exits.size() <= (mall ? 8u : 2u));
            CHECK_FALSE(plan.exits.front().bay);
            CHECK(plan.outside.standalone);
            CHECK(plan.outside.outpost);
            CHECK(plan.things.empty());
            const std::vector<bool> reach = plan.Reachable(false);
            for (const FacilityLayout::Room& room : plan.rooms)
            {
                CHECK(reach[plan.Index(room.floor, room.min.x, room.min.y)]);
            }
            // Drawn inside its box, but for the way in of a mall and what is on its roof
            const float past = mall ? 4.3f : 2.0f;
            const float over = 12.0f;
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(plan);
            for (const FacilityMap::Piece& piece : blueprint.pieces)
            {
                const bool turned = std::abs(std::sin(piece.yaw)) > 0.5f;
                const glm::vec3 half = (turned ? glm::vec3(piece.size.z, piece.size.y, piece.size.x) : piece.size) * 0.5f;
                const glm::vec3 lo = piece.centre - half;
                const glm::vec3 hi = piece.centre + half;
                INFO("kind " << static_cast<int>(piece.kind) << " from " << lo.x << " " << lo.y << " " << lo.z << " to " << hi.x << " " << hi.y << " " << hi.z);
                CHECK(lo.x > building.box.x - past);
                CHECK(hi.x < building.box.z + past);
                CHECK(lo.z > building.box.y - past);
                CHECK(hi.z < building.box.w + past);
                CHECK(hi.y < building.roof + over);
            }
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
                    CHECK_FALSE((overlap && std::abs(hi.y - p1.y) < 0.003f)); // Both facing up
                }
            }
            // Each door under the outpost's lamp over it
            const glm::vec3 door = FacilityMap::ExitOutside(plan, plan.exits.front(), 0.5f);
            CHECK(std::any_of(layout.lamps.begin(), layout.lamps.end(),
                              [&](const KestrelStation::Lamp& lamp) { return glm::distance(glm::vec2(lamp.at.x, lamp.at.z), glm::vec2(door.x, door.z)) < (mall ? 6.0f : 2.5f); }));
        }
    }
    CHECK(enterable >= 8);

    // Stood in for, then built one after another, their doors for the world
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    LevelLights lights;
    OutpostInteriors interiors;
    Outpost::Layout layout = *OutpostAt(2);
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
    const OutpostStyle cirra = Cirra();
    OutpostStyle abandoned;
    abandoned.abandoned = true;
    abandoned.lit = 0.12f;
    const ModelAsset hull = ShipMap::HullModel(ShipHullLook{});
    for (int i = 0; i < 8; ++i)
    {
        INFO("outpost " << i);
        const std::shared_ptr<const Outpost::Layout> plainPlan = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f));
        const Outpost::Layout& plain = *plainPlan;
        const std::shared_ptr<const Outpost::Layout> markedPlan = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), cirra);
        const Outpost::Layout& marked = *markedPlan;
        const std::shared_ptr<const Outpost::Layout> darkPlan = Outpost::Generate(OutpostSeed(i), glm::vec3(0.4f), glm::vec3(0.3f), abandoned);
        const Outpost::Layout& dark = *darkPlan;
        const auto has = [](const Outpost::Layout& layout, const std::string& id)
        { return std::any_of(layout.signs.begin(), layout.signs.end(), [&](const KestrelStation::Sign& sign) { return sign.id == id; }); };
        CHECK(has(marked, "logo_ops"));
        CHECK_FALSE(has(plain, "logo_ops"));
        CHECK_FALSE(marked.fences.empty());
        CHECK(has(marked, "outpost_name"));
        // Nobody there
        CHECK(dark.lamps.size() * 3 < plain.lamps.size());
        CHECK(std::all_of(dark.signs.begin(), dark.signs.end(), [](const KestrelStation::Sign& sign) { return sign.dark; }));
        // Both still share no flickering surface with the ship
        for (const Outpost::Layout* layout : {&marked, &dark})
        {
            const std::vector<std::string> shared = SharedFaces({&hull, &layout->solid, &layout->dressing}, KestrelStation::kSlabTop + 0.01f);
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
        // Standing on the floor at its origin, nothing of it under it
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
        // A site whose buildings are joined under the ground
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
            // The ground at a site is at its plan's height round its buildings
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
                continue; // Only on the stage, never at a pad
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
    // A later ship's rooms are laid from its model's markers (ShipLayout)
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
                                 "hatch_control_1", "suit_locker", "locker", "ammo_0", "anchor_cockpit", "anchor_briefing", "anchor_engines"})
        {
            INFO(name);
            CHECK(has(name));
        }
        for (int i = 0; i < 8; ++i)
        {
            CHECK(has("spawn_" + std::to_string(i)));
        }

        // Its lamps all lit from the pool kept for them (ShipMap::kCeilingLamps)
        const ShipLayout layout = ShipLayout::Read(*fittings);
        const auto ceilingLamps = std::count_if(fittings->sockets.begin(), fittings->sockets.end(),
                                                [](const ModelSocket& socket) { return socket.name.rfind("lamp_ceiling_", 0) == 0; });
        CHECK(static_cast<size_t>(ceilingLamps) + layout.shafts.size() * 2 <= ShipMap::kCeilingLamps);
        REQUIRE_FALSE(layout.ramps.empty());
        REQUIRE(layout.legs.size() >= 4);
        const auto bay = std::find_if(layout.rooms.begin(), layout.rooms.end(), [](const ShipLayout::Room& room) { return room.bay; });
        REQUIRE(bay != layout.rooms.end());

        // Which rooms each way between them joins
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

        // From the way in, everywhere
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
                // But the floodlights under it, hung off it either side
                CHECK(bottom >= -deep - (piece.model.name.rfind("way_flood", 0) == 0 || piece.lit ? 0.13f : 0.04f));
                CHECK(far0 >= -0.02f);
                CHECK(far1 <= ramp.length + 0.01f);
            }
            // Down, on foot from the floor to the ground
            const auto under = [&](float z, float x, float open, float start)
            {
                float best = ground;
                for (const WayIn::Piece& piece : way.pieces)
                {
                    const CinePose pose = piece.at(open);
                    for (const WayIn::Solid& solid : piece.solids)
                    {
                        // The ray straight down at (x, z), in the box's frame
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
                    if (z > ramp.length - 0.32f)
                    {
                        CHECK(y + 1.82f <= -0.45f);
                    }
                    before = y;
                }
                CHECK(before == Catch::Approx(ground).margin(0.001));
                // Shut, the floor all the way over it
                for (float z = 0.05f; z < ramp.length - 0.05f; z += 0.05f)
                {
                    CHECK(std::abs(under(z, x, 0.0f, 1.5f)) <= 0.03f);
                }
            }
        }
    }
}

TEST_CASE("Every ship goes through a station hangar's gates and stands clear of its walls", "[ship][station]")
{
    Aboard aboard;
    for (const ShipKind& kind : kShipKinds)
    {
        INFO(kind.id);
        aboard.ship.SetKind(aboard.scene, aboard.meshes, kind.id);
        glm::vec3 low(1.0e9f);
        glm::vec3 high(-1.0e9f);
        const ModelAsset& hull = *aboard.ship.Hull().Model();
        for (const ModelPart& part : hull.parts)
        {
            if (part.name.find("fx") != std::string::npos)
            {
                continue;
            }
            const glm::mat4 at = hull.PartMatrixAt(part, nullptr, 0.0f);
            for (const MeshVertex& vertex : hull.BuildPartMesh(part).vertices)
            {
                const glm::vec3 spot = glm::vec3(at * glm::vec4(vertex.position, 1.0f));
                low = glm::min(low, spot);
                high = glm::max(high, spot);
            }
        }
        CHECK(-low.x < StationPort::kMouth * 0.5f - 2.0f);
        CHECK(high.x < StationPort::kMouth * 0.5f - 2.0f);
        // Carried over the sill with her legs up (ship_dock)
        CHECK(high.y + 2.6f - KestrelStation::kSlabTop < StationPort::kMouthHigh - 1.0f);
        CHECK(low.y + 2.6f > KestrelStation::kSlabTop + 1.0f);
        CHECK(low.z > StationPort::kBow + 8.0f);
        CHECK(high.z < StationPort::kStern - 8.0f);
    }
}

TEST_CASE("Everything aboard every later ship can be walked to, whatever is fitted in her slots", "[ship]")
{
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

            // Somewhere to stand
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
            // Whether anywhere stood on is within reach of a place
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
                // Through its thinner way, half a metre either side of it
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
            // Every seat sat in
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
    aboard.ship.SetKind(aboard.scene, aboard.meshes, kStarterShip.id); // Whose ship it is is kept past this one
}

TEST_CASE("Each ship bought costs more than the last and has more slots for modules", "[ship]")
{
    // The slow ladder (MASTER_PLAN, option C)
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
    // A fitting faces the way somebody looking at it looks back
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
                // Into the room it is in
                const ShipLayout::Room* in = layout.RoomAt(socket.position);
                CHECK(in != nullptr);
                CHECK(layout.RoomAt(socket.position + glm::normalize(glm::vec3(faces.x, 0.0f, faces.z)) * 0.6f) == in);
            }
            else if (socket.name == "console")
            {
                // The briefing table's front (its own -z) to where the crew stand
                glm::vec3 crew{0.0f};
                for (const ModelSocket& spot : fittings->sockets)
                {
                    crew += spot.name.rfind("spawn_", 0) == 0 ? spot.position / 8.0f : glm::vec3(0.0f);
                }
                CHECK(glm::dot(socket.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f), crew - socket.position) > 0.0f);
            }
            else if (socket.name == "hatch_control_1")
            {
                // Out from her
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
