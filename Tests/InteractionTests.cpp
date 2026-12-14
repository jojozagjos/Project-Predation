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

using namespace pred;

namespace
{

ItemDatabase MakeDatabase()
{
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / "predation_items_test.json";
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

    // Unknown keys and the reserved empty id resolve to nothing rather than to slot zero's contents.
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

    // Four more should top up the first stack to six and start a second, not open two new slots.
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

    // A full bag takes nothing, and says so rather than quietly destroying the surplus.
    REQUIRE_FALSE(inventory.CanAdd(database, medkit, 1));
    REQUIRE(inventory.Add(database, medkit, 1) == 0);
    REQUIRE(inventory.CountOf(medkit) == 4);

    // Partial acceptance is reported honestly too.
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

    // Empty hands sit between the last slot and the first, so the wheel reaches them. Without a way
    // back to carrying nothing, putting something away means remembering which number it was on.
    inventory.SelectNext(-1);
    REQUIRE(inventory.SelectedSlot() == Inventory::kNoSlot);
    REQUIRE(inventory.Selected().IsEmpty());
    inventory.SelectNext(-1);
    REQUIRE(inventory.SelectedSlot() == 3);

    inventory.SelectSlot(2);
    REQUIRE(inventory.SelectedSlot() == 2);
    inventory.SelectSlot(99); // out of range is ignored, not clamped into a surprise
    REQUIRE(inventory.SelectedSlot() == 2);

    // And selecting nothing is a real request, not an out-of-range one.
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

    // `near` sits closer to the player but off to the side; `far` is further away but dead ahead.
    // Picking by distance would choose the wrong one, which is what makes proximity-based selection
    // feel broken when several things are within reach.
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
        // A slab between the eye and the panel must hide it, so nothing can be used through walls.
        Transform wall;
        wall.position = {0.0f, 1.5f, -1.0f};
        physics.CreateBox({2.0f, 2.0f, 0.1f}, wall, BodyMotion::Static);
        physics.OptimizeBroadPhase();
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
    }

    SECTION("just behind a thin wall, and set on a bench")
    {
        // A wall ten centimetres thick, the panel twenty behind its far side: a hull with a control inside it.
        Transform wall;
        wall.position = {0.0f, 1.5f, -1.75f};
        const BodyHandle thin = physics.CreateBox({2.0f, 2.0f, 0.05f}, wall, BodyMotion::Static);
        physics.OptimizeBroadPhase();
        REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);
        // Sunk in something, though, its point inside it, is in reach.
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

    // The registry can outlive the entity for a frame; a stale handle must not produce a prompt.
    scene.Destroy(target);
    REQUIRE_FALSE(interactions.UpdateFocus(scene, physics, eye, forward).valid);

    physics.Shutdown();
}

TEST_CASE("A weapon keeps its magazine through a slot and back", "[items][inventory]")
{
    // Putting a weapon away and taking it out again used to refill it, which the key that holsters
    // what is already out made trivial to exploit. The magazine belongs to the slot, not to the
    // hands, because the hands are only ever a view of whichever slot is selected.
    const ItemDatabase database = MakeDatabase();
    const ItemDefinition* rifle = database.Find("medkit");
    REQUIRE(rifle != nullptr);
    const ItemId id = rifle->id;

    Inventory inventory(4);
    REQUIRE(inventory.Add(database, id, 1) == 1);
    REQUIRE(inventory.At(0).rounds == -1); // never drawn: use whatever it starts with

    inventory.SetSlotAmmo(0, 7, 60);
    REQUIRE(inventory.At(0).rounds == 7);
    REQUIRE(inventory.At(0).reserve == 60);

    // Selecting something else and coming back does not touch it.
    inventory.SelectSlot(Inventory::kNoSlot);
    inventory.SelectSlot(0);
    REQUIRE(inventory.At(0).rounds == 7);

    // And it travels with the item when it is dropped and picked up again.
    REQUIRE(inventory.RemoveFromSlot(0, 1) == 1);
    REQUIRE(inventory.At(0).rounds == -1); // the slot is empty, so it holds nothing at all
    REQUIRE(inventory.Add(database, id, 1, 7, 60) == 1);
    REQUIRE(inventory.At(0).rounds == 7);
    REQUIRE(inventory.At(0).reserve == 60);
}

TEST_CASE("Dropping the same thing twice does not land it the same way", "[interaction][drop]")
{
    // Reported as: a dropped item is always the same orientation.
    //
    // The landing turn came from a seed made of the pickup's slot and the item. Slots are reused --
    // a picked-up slot is the first the next drop takes -- so picking something up and dropping it
    // again gave the same seed and the same landing every time. Everything here is held equal except
    // the one thing that really is different: that it is a second drop.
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
            world.SpawnPickup(scene, meshes, physics, interactions, items, item, 1, where, thrown, -1, -1, 0);
        REQUIRE(index == 0);
        const Transform* transform = scene.GetTransform(world.Pickups()[0].entity);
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

    // And roughly the way it was thrown: never more than a quarter turn off the throw's heading, so
    // what lies on the floor still says which way it was going.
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

    // Onto an empty slot: it moves, and the medical kit in the hand is still the one selected.
    REQUIRE(inventory.Move(database, 0, 3));
    CHECK(inventory.At(0).IsEmpty());
    CHECK(inventory.At(3).item == medkit);
    CHECK(inventory.SelectedSlot() == 3);

    // Onto something else: they change places.
    REQUIRE(inventory.Move(database, 1, 3));
    CHECK(inventory.At(1).item == medkit);
    CHECK(inventory.At(3).item == battery);
    CHECK(inventory.SelectedSlot() == 1);

    // Onto the same thing with room: as much as fits joins it, the rest stays.
    Inventory split(4);
    split.Add(database, battery, 6);
    split.Add(database, battery, 5); // slot 1 holds 5
    split.RemoveFromSlot(0, 3);      // slot 0 holds 3
    REQUIRE(split.Move(database, 1, 0));
    CHECK(split.At(0).count == 6);
    CHECK(split.At(1).count == 2);

    // Nothing to drag, or dragged onto itself: nothing happens.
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
        // The door is on the locker's -z, turned with it; a look of yaw faces (sin, -cos).
        const glm::vec3 door{-std::sin(turns[i]), 0.0f, -std::cos(turns[i])};
        const glm::vec3 look{std::sin(spot.insideYaw), 0.0f, -std::cos(spot.insideYaw)};
        CHECK(glm::dot(door, look) > 0.999f);
        // And stepping out is through the door.
        CHECK(glm::dot(spot.exitPosition - spot.insidePosition, door) > 1.0f);
    }
}

TEST_CASE("An airlock's two doors are never open together: opening one shuts the other, and it opens once the air has cycled", "[interaction][door]")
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

    // The inner one opens, after its cycle.
    world.SetDoorOpen(0, true, interactions);
    run(0.5f);
    CHECK_FALSE(open(0));
    run(3.0f);
    CHECK(open(0));
    // Asked to open the outer: the inner shuts first, and never are both open on the way.
    world.SetDoorOpen(1, true, interactions);
    bool both = false;
    for (int frame = 0; frame < 60 * 6; ++frame)
    {
        world.Update(scene, physics, interactions, 1.0f / 60.0f);
        both = both || (world.GetDoor(0)->angle != world.GetDoor(0)->closedYaw && world.GetDoor(1)->angle != world.GetDoor(1)->closedYaw);
    }
    CHECK_FALSE(both);
    CHECK_FALSE(open(0));
    CHECK(open(1));
}
