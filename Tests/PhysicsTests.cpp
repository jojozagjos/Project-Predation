#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Game/Player/PlayerController.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <future>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

using namespace pred;

// The collision layers, exercised through the character controller

TEST_CASE("A character walks through loose items but not through the world", "[physics][layers]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);

    // A dropped item and a solid crate, side by side, two metres ahead
    const BodyHandle item = physics.CreateBox({0.12f, 0.12f, 0.12f}, Transform{{-1.0f, 0.12f, -2.0f}},
                                              BodyMotion::Dynamic, 400.0f, PhysicsLayer::Debris);
    physics.CreateBox({0.5f, 0.5f, 0.5f}, Transform{{1.0f, 0.5f, -2.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();
    REQUIRE(item.IsValid());

    const auto walkInto = [&](float startX)
    {
        PlayerConfig config;
        PlayerController player;
        REQUIRE(player.Init(physics, config, {startX, 0.05f, 0.0f}));
        PlayerInput input;
        input.move = glm::vec2(0.0f, 1.0f); // straight ahead
        for (int i = 0; i < 180; ++i)
        {
            player.Step(input, 1.0f / 60.0f);
            physics.Step(1.0f / 60.0f);
        }
        const float reached = player.State().position.z;
        player.Shutdown();
        return reached;
    };

    // Let the item settle before anyone walks at it
    for (int i = 0; i < 60; ++i)
    {
        physics.Step(1.0f / 60.0f);
    }
    const glm::vec3 restingAt = physics.GetTransform(item).position;

    // Past the item, stopped short of the crate
    const float pastItem = walkInto(-1.0f);
    const float atCrate = walkInto(1.0f);
    INFO("reached z " << pastItem << " through the item, " << atCrate << " at the crate");
    CHECK(pastItem < -2.5f);
    CHECK(atCrate > -1.9f);

    const glm::vec3 nowAt = physics.GetTransform(item).position;
    INFO("item moved " << glm::distance(restingAt, nowAt) << " m");
    CHECK(glm::distance(restingAt, nowAt) < 0.01f);

    physics.Shutdown();
}
TEST_CASE("What lies on the floor lies on it, not sunk into it", "[physics]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    const BodyHandle pump = physics.CreateBox({0.23f, 0.17f, 0.17f}, Transform{{0.0f, 0.6f, 0.0f}}, BodyMotion::Dynamic, 1600.0f, PhysicsLayer::Debris);
    physics.OptimizeBroadPhase();
    for (int i = 0; i < 240; ++i)
    {
        physics.Step(1.0f / 60.0f);
    }
    CHECK(std::abs(physics.GetTransform(pump).position.y - 0.17f) < 0.006f);
}

TEST_CASE("Uploading the same mesh twice does not take twice the buffers", "[render][mesh]")
{
    MeshData first;
    first.vertices.resize(3);
    first.vertices[1].position = {1.0f, 0.0f, 0.0f};
    first.vertices[2].position = {0.0f, 1.0f, 0.0f};
    first.indices = {0, 1, 2};

    MeshData resized = first;
    resized.vertices[1].position = {2.0f, 0.0f, 0.0f};

    CHECK(MeshFingerprintForTesting(first) == MeshFingerprintForTesting(first));
    CHECK(MeshFingerprintForTesting(first) != MeshFingerprintForTesting(resized));

    MeshData moreTriangles = first;
    moreTriangles.indices = {0, 1, 2, 0, 1, 2};
    CHECK(MeshFingerprintForTesting(first) != MeshFingerprintForTesting(moreTriangles));
}

TEST_CASE("The level check says nothing of one structure's pieces reaching into each other, but still of anything in them", "[physics]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    const auto at = [](float x, float y, float z)
    {
        Transform transform;
        transform.position = {x, y, z};
        return transform;
    };
    // A floor, and a wall standing 2 cm down into it
    const BodyHandle floor = physics.CreateBox({5.0f, 0.3f, 5.0f}, at(0.0f, -0.3f, 0.0f), BodyMotion::Static);
    const BodyHandle wall = physics.CreateBox({0.1f, 1.5f, 5.0f}, at(0.0f, 1.48f, 0.0f), BodyMotion::Static);
    REQUIRE(physics.FindStaticOverlaps(0.01f).size() == 1);
    const uint32_t building = physics.NewOverlapGroup();
    physics.SetOverlapGroup(floor, building);
    physics.SetOverlapGroup(wall, building);
    CHECK(physics.FindStaticOverlaps(0.01f).empty());
    // A crate put half into the wall is still a mistake
    physics.CreateBox({0.4f, 0.4f, 0.4f}, at(0.3f, 0.45f, 0.0f), BodyMotion::Static);
    CHECK(physics.FindStaticOverlaps(0.01f).size() == 1);
    // So is another building's wall, put into this one's floor
    const BodyHandle other = physics.CreateBox({0.1f, 1.5f, 1.0f}, at(3.0f, 1.48f, 0.0f), BodyMotion::Static);
    physics.SetOverlapGroup(other, physics.NewOverlapGroup());
    CHECK(physics.FindStaticOverlaps(0.01f).size() == 2);
}

TEST_CASE("A mesh's shape can be made on other threads and the body added from it later", "[physics]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    MeshData floor;
    for (const glm::vec3 corner : {glm::vec3(-5.0f, 0.0f, -5.0f), glm::vec3(5.0f, 0.0f, -5.0f), glm::vec3(-5.0f, 0.0f, 5.0f), glm::vec3(5.0f, 0.0f, 5.0f)})
    {
        MeshVertex vertex;
        vertex.position = corner;
        floor.vertices.push_back(vertex);
    }
    floor.indices = {0, 2, 1, 1, 2, 3};
    auto first = std::async(std::launch::async, [&] { return PhysicsWorld::PrepareMesh(floor); });
    auto second = std::async(std::launch::async, [&] { return PhysicsWorld::PrepareMesh(floor); });
    const PhysicsWorld::PreparedMesh a = first.get();
    const PhysicsWorld::PreparedMesh b = second.get();
    REQUIRE(a.Valid());
    REQUIRE(b.Valid());
    const BodyHandle low = physics.CreateMeshBody(a, Transform{{0.0f, 0.0f, 0.0f}});
    const BodyHandle high = physics.CreateMeshBody(b, Transform{{0.0f, 3.0f, 0.0f}});
    REQUIRE(low.IsValid());
    REQUIRE(high.IsValid());
    // Both there, each where it was put
    const RayHit down = physics.RayCast({1.0f, 10.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, 20.0f);
    REQUIRE(down);
    CHECK(std::abs(down.position.y - 3.0f) < 1.0e-3f);
    physics.DestroyBody(high);
    const RayHit again = physics.RayCast({1.0f, 10.0f, 1.0f}, {0.0f, -1.0f, 0.0f}, 20.0f);
    REQUIRE(again);
    CHECK(std::abs(again.position.y) < 1.0e-3f);
    CHECK(physics.CreateMeshBody(a, Transform{{0.0f, -2.0f, 0.0f}}).IsValid());
    CHECK(physics.StaticTriangles().size() == 12);
    // Nothing to make a shape from, nothing made
    CHECK_FALSE(PhysicsWorld::PrepareMesh(MeshData{}).Valid());
}

TEST_CASE("A body keeps the tag it is given: what it is made of, for a step on it", "[physics]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    const BodyHandle floor = physics.CreateBox({5.0f, 0.5f, 5.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    CHECK(physics.Tag(floor) == 0u);
    physics.SetTag(floor, 3u);
    const RayHit down = physics.RayCastStatic({0.0f, 0.4f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1.2f);
    REQUIRE(down);
    CHECK(physics.Tag(down.body) == 3u);
}

TEST_CASE("Things float where there is no weight, fall in what is held out of it, and fall again when it comes back", "[physics][weightless]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({30.0f, 0.5f, 30.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    const auto thing = [&](float x)
    { return physics.CreateBox({0.15f, 0.15f, 0.15f}, Transform{{x, 3.0f, 0.0f}}, BodyMotion::Dynamic, 400.0f, PhysicsLayer::Debris); };
    const BodyHandle adrift = thing(0.0f);
    const BodyHandle held = thing(6.0f);
    const BodyHandle outside = thing(20.0f);
    physics.OptimizeBroadPhase();
    physics.SetWeightless({{{-10.0f, -1.0f, -10.0f}, {10.0f, 10.0f, 10.0f}}}, {{{4.0f, -1.0f, -2.0f}, {8.0f, 10.0f, 2.0f}}});
    const auto run = [&]
    {
        for (int i = 0; i < 180; ++i)
        {
            physics.Step(1.0f / 60.0f);
        }
    };
    run();
    CHECK(physics.GetTransform(adrift).position.y > 2.5f);
    CHECK(physics.GetTransform(held).position.y < 0.5f);
    CHECK(physics.GetTransform(outside).position.y < 0.5f);
    physics.SetWeightless({});
    run();
    CHECK(physics.GetTransform(adrift).position.y < 0.5f);
}
