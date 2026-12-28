#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/Inventory.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/World/WorldObjects.h"
#include "Engine/Render/Mesh.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace pred;

namespace
{
ItemDatabase MakeDatabase()
{
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / ("predation_items_test_" + std::to_string(std::random_device{}()) + ".json");
    {
        std::ofstream stream(file);
        stream << R"({"items":[
            {"key":"medkit","name":"Medical Kit","max_stack":2},
            {"key":"battery","name":"Battery Cell","max_stack":6},
            {"key":"keycard","name":"Access Keycard","max_stack":4}
        ]})";
    }
    ItemDatabase database;
    REQUIRE(database.LoadFromFile(file));
    std::filesystem::remove(file);
    return database;
}

Entity MakeMarker(Scene& scene, const glm::vec3& position)
{
    const Entity entity = scene.Create("marker");
    scene.GetTransform(entity)->position = position;
    return entity;
}

} // namespace

TEST_CASE("Item database maps stable keys to definitions", "[items]")
{
    const ItemDatabase database = MakeDatabase();
    REQUIRE(database.Count() >= 3);

    const ItemDefinition* medkit = database.Find("medkit");
    REQUIRE(medkit != nullptr);
    REQUIRE(medkit->name == "Medical Kit");
    REQUIRE(medkit->maxStack == 2);
    REQUIRE(database.IdOf("medkit") == medkit->id);

    REQUIRE(database.Find("no_such_item") == nullptr);
    REQUIRE(database.IdOf("no_such_item") == kInvalidItem);
    REQUIRE(database.Get(kInvalidItem) == nullptr);
}

TEST_CASE("Inventory fills existing stacks before opening a new slot", "[items][inventory]")
{
    const ItemDatabase database = MakeDatabase();
    const ItemId battery = database.IdOf("battery"); // stacks to 6

    Inventory inventory(3);
    REQUIRE(inventory.Add(database, battery, 4) == 4);
    REQUIRE(inventory.CountOf(battery) == 4);

    // Four more should top up the first stack to six and start a second
    REQUIRE(inventory.Add(database, battery, 4) == 4);
    REQUIRE(inventory.At(0).count == 6);
    REQUIRE(inventory.At(1).count == 2);
    REQUIRE(inventory.At(2).IsEmpty());
    REQUIRE(inventory.CountOf(battery) == 8);
}

TEST_CASE("Inventory reports how much it could actually take", "[items][inventory]")
{
    const ItemDatabase database = MakeDatabase();
    const ItemId medkit = database.IdOf("medkit"); // stacks to 2

    Inventory inventory(2);
    REQUIRE(inventory.CanAdd(database, medkit, 4));
    REQUIRE(inventory.Add(database, medkit, 4) == 4);
    REQUIRE(inventory.IsFull(database));

    REQUIRE_FALSE(inventory.CanAdd(database, medkit, 1));
    REQUIRE(inventory.Add(database, medkit, 1) == 0);
    REQUIRE(inventory.CountOf(medkit) == 4);

    // Partial acceptance is reported honestly too
    inventory.RemoveFromSlot(0, 1);
    REQUIRE(inventory.Add(database, medkit, 3) == 1);
}

TEST_CASE("Inventory removal empties a slot completely", "[items][inventory]")
{
    const ItemDatabase database = MakeDatabase();
    const ItemId keycard = database.IdOf("keycard");

    Inventory inventory(2);
    inventory.Add(database, keycard, 2);
    REQUIRE(inventory.RemoveFromSlot(0, 1) == 1);
    REQUIRE(inventory.At(0).count == 1);
    REQUIRE(inventory.RemoveFromSlot(0, 5) == 1); // only one was left
    REQUIRE(inventory.At(0).IsEmpty());
    REQUIRE(inventory.At(0).item == kInvalidItem);

    REQUIRE(inventory.RemoveFromSlot(-1, 1) == 0);
    REQUIRE(inventory.RemoveFromSlot(99, 1) == 0);
}

TEST_CASE("Inventory slot selection wraps in both directions", "[items][inventory]")
{
    Inventory inventory(4);
    REQUIRE(inventory.SelectedSlot() == 0);

    inventory.SelectNext(1);
    REQUIRE(inventory.SelectedSlot() == 1);
    inventory.SelectNext(-1);
    REQUIRE(inventory.SelectedSlot() == 0);

    // Empty hands sit between the last slot and the first
    inventory.SelectNext(-1);
    REQUIRE(inventory.SelectedSlot() == Inventory::kNoSlot);
    REQUIRE(inventory.Selected().IsEmpty());
    inventory.SelectNext(-1);
    REQUIRE(inventory.SelectedSlot() == 3);

    inventory.SelectSlot(2);
    REQUIRE(inventory.SelectedSlot() == 2);
    inventory.SelectSlot(99);
    REQUIRE(inventory.SelectedSlot() == 2);

    // Selecting nothing is a real request
    inventory.SelectSlot(Inventory::kNoSlot);
    REQUIRE(inventory.SelectedSlot() == Inventory::kNoSlot);
    REQUIRE(inventory.Selected().IsEmpty());
}

TEST_CASE("Interaction focus follows the aim, not proximity", "[interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));

    Scene scene;
    InteractionSystem interactions;

    // `near` sits closer to the player but off to the side
    const Entity nearSide = MakeMarker(scene, {0.9f, 1.5f, -0.4f});
    const Entity farAhead = MakeMarker(scene, {0.0f, 1.5f, -1.8f});

    Interactable a;
    a.entity = nearSide;
    a.name = "Near";
    a.range = 3.0f;
    interactions.Register(a);

    Interactable b;
    b.entity = farAhead;
    b.name = "Far";
    b.range = 3.0f;
    interactions.Register(b);

    const glm::vec3 eye{0.0f, 1.5f, 0.0f};
    const glm::vec3 forward{0.0f, 0.0f, -1.0f};

    const InteractionSystem::Focus& focus = interactions.UpdateFocus(scene, physics, eye, forward);
    REQUIRE(focus.valid);
    REQUIRE(focus.entity == farAhead);
    REQUIRE(focus.prompt == "Use Far");

    physics.Shutdown();
}

TEST_CASE("Up close, what is under the pointer wins over the nearest point", "[interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));

    Scene scene;
    InteractionSystem interactions;

    // A long lever whose point is at its pivot, and a knob just beside where the pointer is
    const Entity lever = MakeMarker(scene, {-0.3f, 1.5f, -1.0f});
    const Entity knob = MakeMarker(scene, {0.12f, 1.5f, -1.0f});
    Interactable a;
    a.entity = lever;
    a.name = "Lever";
    a.closeUp = true;
    a.boxMin = {0.0f, -0.03f, -0.03f};
    a.boxMax = {0.4f, 0.03f, 0.03f};
    interactions.Register(a);
    Interactable b;
    b.entity = knob;
    b.name = "Knob";
    b.closeUp = true;
    interactions.Register(b);

    const glm::vec3 eye{0.0f, 1.5f, 0.0f};
    const InteractionSystem::Focus& focus = interactions.UpdateFocus(scene, physics, eye, {0.0f, 0.0f, -1.0f}, 20.0f, true);
    REQUIRE(focus.valid);
    REQUIRE(focus.entity == lever);

    // Off its box, the nearest point again
    const InteractionSystem::Focus& beside = interactions.UpdateFocus(scene, physics, eye, glm::normalize(glm::vec3(0.12f, 0.0f, -1.0f)), 20.0f, true);
    REQUIRE(beside.valid);
    REQUIRE(beside.entity == knob);

    physics.Shutdown();
}

TEST_CASE("Interaction respects range, disabling and line of sight", "[interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));

    Scene scene;
    InteractionSystem interactions;

    const Entity target = MakeMarker(scene, {0.0f, 1.5f, -2.0f});
    Interactable interactable;
    interactable.entity = target;
    interactable.name = "Panel";
    interactable.verb = "Use";
    interactable.range = 2.5f;
    interactions.Register(interactable);

    const glm::vec3 eye{0.0f, 1.5f, 0.0f};
    const glm::vec3 forward{0.0f, 0.0f, -1.0f};

    SECTION("in range, in view, unobstructed")
    {
        REQUIRE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
    }

    SECTION("out of range")
    {
        interactions.SetEnabled(target, true);
        const glm::vec3 distantEye{0.0f, 1.5f, 5.0f};
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, distantEye, forward).valid);
    }

    SECTION("looking away")
    {
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, glm::vec3(0.0f, 0.0f, 1.0f)).valid);
    }

    SECTION("disabled")
    {
        interactions.SetEnabled(target, false);
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
    }

    SECTION("behind a wall")
    {
        // A slab between the eye and the panel must hide it
        Transform wall;
        wall.position = {0.0f, 1.5f, -1.0f};
        physics.CreateBox({2.0f, 2.0f, 0.1f}, wall, BodyMotion::Static);
        physics.OptimizeBroadPhase();
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
    }

    SECTION("just behind a thin wall, and set on a bench")
    {
        // A wall ten centimetres thick, the panel twenty behind its far side
        Transform wall;
        wall.position = {0.0f, 1.5f, -1.75f};
        const BodyHandle thin = physics.CreateBox({2.0f, 2.0f, 0.05f}, wall, BodyMotion::Static);
        physics.OptimizeBroadPhase();
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
        // Sunk in something, though, its point inside it, is in reach
        physics.DestroyBody(thin);
        wall.position = {0.0f, 1.5f, -2.1f};
        physics.CreateBox({0.5f, 0.5f, 0.3f}, wall, BodyMotion::Static);
        physics.OptimizeBroadPhase();
        REQUIRE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
    }

    SECTION("unregistering clears an existing focus")
    {
        REQUIRE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
        interactions.Unregister(target);
        REQUIRE_FALSE(interactions.CurrentFocus().valid);
        REQUIRE(interactions.Count() == 0);
    }

    physics.Shutdown();
}

TEST_CASE("A destroyed entity stops being offered", "[interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));

    Scene scene;
    InteractionSystem interactions;

    const Entity target = MakeMarker(scene, {0.0f, 1.5f, -1.5f});
    Interactable interactable;
    interactable.entity = target;
    interactable.name = "Crate";
    interactions.Register(interactable);

    const glm::vec3 eye{0.0f, 1.5f, 0.0f};
    const glm::vec3 forward{0.0f, 0.0f, -1.0f};
    REQUIRE(interactions.UpdateFocus(scene, physics, eye, forward).valid);

    // The registry can outlive the entity for a frame
    scene.Destroy(target);
    REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);

    physics.Shutdown();
}

TEST_CASE("A weapon keeps its magazine through a slot and back", "[items][inventory]")
{
    const ItemDatabase database = MakeDatabase();
    const ItemDefinition* rifle = database.Find("medkit");
    REQUIRE(rifle != nullptr);
    const ItemId id = rifle->id;

    Inventory inventory(4);
    REQUIRE(inventory.Add(database, id, 1) == 1);
    REQUIRE(inventory.At(0).rounds == -1); // never drawn

    inventory.SetSlotAmmo(0, 7, 60);
    REQUIRE(inventory.At(0).rounds == 7);
    REQUIRE(inventory.At(0).reserve == 60);

    // Selecting something else and coming back does not touch it
    inventory.SelectSlot(Inventory::kNoSlot);
    inventory.SelectSlot(0);
    REQUIRE(inventory.At(0).rounds == 7);

    // It travels with the item when it is dropped and picked up again
    REQUIRE(inventory.RemoveFromSlot(0, 1) == 1);
    REQUIRE(inventory.At(0).rounds == -1); // the slot is empty
    REQUIRE(inventory.Add(database, id, 1, 7, 60) == 1);
    REQUIRE(inventory.At(0).rounds == 7);
    REQUIRE(inventory.At(0).reserve == 60);
}

TEST_CASE("Dropping the same thing twice does not land it the same way", "[interaction][drop]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json"));
    REQUIRE(items.All().size() > 1);
    const ItemId item = items.All()[1].id;

    WorldObjects world;
    const glm::vec3 where{0.0f, 1.0f, 0.0f};
    const glm::vec3 thrown{0.0f, 1.0f, -2.5f};
    const auto landing = [&]()
    {
        const int index =
            world.SpawnPickup(scene, meshes, physics, interactions, items, item, 1, where, thrown);
        REQUIRE(index >= WorldObjects::kLooseFrom);
        const Transform* transform = scene.GetTransform(world.Pickups()[static_cast<size_t>(index)].entity);
        REQUIRE(transform != nullptr);
        return transform->rotation;
    };

    const glm::quat first = landing();
    const glm::quat second = landing();
    const glm::quat third = landing();
    const auto degreesBetween = [](const glm::quat& a, const glm::quat& b)
    { return glm::degrees(2.0f * std::acos(std::min(std::abs(glm::dot(a, b)), 1.0f))); };
    INFO("turned " << degreesBetween(first, second) << " and " << degreesBetween(second, third)
                   << " degrees between drops");
    CHECK(degreesBetween(first, second) > 3.0f);
    CHECK(degreesBetween(second, third) > 3.0f);

    // Roughly the way it was thrown
    const glm::vec3 along = third * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec2 facing = glm::normalize(glm::vec2(along.x, along.z));
    const glm::vec2 heading = glm::normalize(glm::vec2(thrown.x, thrown.z));
    CHECK(glm::dot(facing, heading) > std::cos(glm::radians(95.0f)));
}

TEST_CASE("Dragging one slot onto another swaps them or tops up a stack, and the hand keeps what it held", "[items][inventory]")
{
    const ItemDatabase database = MakeDatabase();
    const ItemId medkit = database.IdOf("medkit");
    const ItemId battery = database.IdOf("battery");
    Inventory inventory(4);
    inventory.Add(database, medkit, 1);   // slot 0
    inventory.Add(database, battery, 4);  // slot 1
    inventory.SelectSlot(0);

    // Onto an empty slot
    REQUIRE(inventory.Move(database, 0, 3));
    CHECK(inventory.At(0).IsEmpty());
    CHECK(inventory.At(3).item == medkit);
    CHECK(inventory.SelectedSlot() == 3);

    // Onto something else
    REQUIRE(inventory.Move(database, 1, 3));
    CHECK(inventory.At(1).item == medkit);
    CHECK(inventory.At(3).item == battery);
    CHECK(inventory.SelectedSlot() == 1);

    // Onto the same thing with room
    Inventory split(4);
    split.Add(database, battery, 6);
    split.Add(database, battery, 5); // slot 1 holds 5
    split.RemoveFromSlot(0, 3);      // slot 0 holds 3
    REQUIRE(split.Move(database, 1, 0));
    CHECK(split.At(0).count == 6);
    CHECK(split.At(1).count == 2);

    // Nothing to drag, or dragged onto itself
    CHECK_FALSE(inventory.Move(database, 2, 1));
    CHECK_FALSE(inventory.Move(database, 1, 1));
}

TEST_CASE("Hidden in a locker, you look out of its door whichever way it is turned", "[interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    ItemDatabase items;
    WorldObjects world;
    WorldObjects::Placements placements;
    const float turns[] = {0.0f, 1.5707963f, -1.5707963f, 3.1415926f, 0.7f};
    for (size_t i = 0; i < std::size(turns); ++i)
    {
        placements.lockers.push_back({glm::vec3(static_cast<float>(i) * 4.0f, 0.0f, 0.0f), turns[i]});
    }
    world.AddFacility(scene, meshes, physics, interactions, items, placements);
    REQUIRE(world.HidingSpots().size() == std::size(turns));
    for (size_t i = 0; i < std::size(turns); ++i)
    {
        INFO("turned " << turns[i]);
        const WorldObjects::HidingSpot& spot = world.HidingSpots()[i];
        // The door is on the locker's -z, turned with it
        const glm::vec3 door{-std::sin(turns[i]), 0.0f, -std::cos(turns[i])};
        const glm::vec3 look{std::sin(spot.insideYaw), 0.0f, -std::cos(spot.insideYaw)};
        CHECK(glm::dot(door, look) > 0.999f);
        // Stepping out is through the door
        CHECK(glm::dot(spot.exitPosition - spot.insidePosition, door) > 1.0f);
    }
}

TEST_CASE("An airlock's two doors are never open together, and one opens at once only when the air is already its side's", "[interaction][door]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json"));

    WorldObjects::Placements placements;
    WorldObjects::PlacedDoor inner;
    inner.hinge = {0.0f, 0.0f, 0.0f};
    inner.openYaw = 1.6f;
    inner.style = WorldObjects::PlacedDoor::Style::Airlock;
    inner.partner = 1;
    WorldObjects::PlacedDoor outer = inner;
    outer.hinge = {0.0f, 0.0f, 3.0f};
    outer.openYaw = -1.6f;
    outer.partner = 0;
    outer.outside = true;
    placements.doors = {inner, outer};
    WorldObjects world;
    world.AddFacility(scene, meshes, physics, interactions, items, placements);
    const auto run = [&](float seconds)
    {
        for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f)
        {
            world.Update(scene, physics, interactions, 1.0f / 60.0f);
        }
    };
    const auto open = [&](int door) { return world.GetDoor(door)->IsOpen(); };

    // Left with the outside's air in it: the outer opens once its bolts are drawn
    REQUIRE(world.Chambers().size() == 1);
    CHECK(world.Chambers()[0].inner == 0);
    CHECK(world.Chambers()[0].outer == 1);
    world.SetDoorOpen(1, true, interactions);
    CHECK_FALSE(open(1));
    run(WorldObjects::kAirlockBolts + 1.6f);
    CHECK(open(1));
    CHECK(world.Chambers()[0].Cycling(world.Doors()) < 0.0f);
    // The inner one, after its cycle
    world.SetDoorOpen(0, true, interactions);
    run(4.0f);
    CHECK_FALSE(open(0));
    CHECK(world.Chambers()[0].Cycling(world.Doors()) > 0.1f);
    CHECK(world.Chambers()[0].Filling(world.Doors()));
    // Asked for again, it goes on from where it was
    world.SetDoorOpen(0, true, interactions);
    run(5.0f);
    CHECK(open(0));
    CHECK(world.GetDoor(0)->air == 1.0f);
    CHECK(world.GetDoor(1)->air == 0.0f);
    // Shut and opened again on the same side, no wait but the bolts
    world.SetDoorOpen(0, false, interactions);
    run(2.0f);
    CHECK_FALSE(open(0));
    world.SetDoorOpen(0, true, interactions);
    run(WorldObjects::kAirlockBolts + 1.6f);
    CHECK(open(0));
    // Asked to open the outer
    world.SetDoorOpen(1, true, interactions);
    bool both = false;
    for (int frame = 0; frame < 60 * 9; ++frame)
    {
        world.Update(scene, physics, interactions, 1.0f / 60.0f);
        both = both || (world.GetDoor(0)->angle != world.GetDoor(0)->closedYaw && world.GetDoor(1)->angle != world.GetDoor(1)->closedYaw);
    }
    CHECK_FALSE(both);
    CHECK_FALSE(open(0));
    CHECK(open(1));
    // As it was left, for whoever joins
    world.SetDoorOpen(0, true, interactions, true);
    CHECK(open(0));
    CHECK_FALSE(open(1));
    CHECK(world.GetDoor(0)->air == 1.0f);
}

TEST_CASE("What was dropped where it is to stay keeps its number while everything else is made again", "[world]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json"));
    const ItemId medkit = items.IdOf("medkit");

    WorldObjects world;
    const int far = world.SpawnPickup(scene, meshes, physics, interactions, items, medkit, 1, {50.0f, 1.0f, 0.0f}, glm::vec3(0.0f));
    const int aboard = world.SpawnPickup(scene, meshes, physics, interactions, items, medkit, 2, {0.0f, 1.0f, 0.0f}, glm::vec3(0.0f));
    REQUIRE(far != aboard);
    world.Clear(scene, physics, interactions, [](const glm::vec3& at) { return at.x < 10.0f; });
    REQUIRE(world.GetPickup(aboard) != nullptr);
    CHECK(world.GetPickup(aboard)->count == 2);
    CHECK(interactions.FindByPayload(InteractionKind::Pickup, aboard) != nullptr);
    CHECK(world.GetPickup(far) == nullptr);
    // What the next place comes with is numbered apart from it
    WorldObjects::Placements placements;
    placements.items.push_back({"medkit", 1, {0.0f, 0.0f, 3.0f}});
    world.AddFacility(scene, meshes, physics, interactions, items, placements);
    CHECK(world.GetPickup(0) != nullptr);
    CHECK(world.GetPickup(aboard) != nullptr);
    world.Clear(scene, physics, interactions);
    CHECK(world.GetPickup(aboard) == nullptr);
}
