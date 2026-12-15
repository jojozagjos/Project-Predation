#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/TestMap.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

using namespace pred;
using namespace pred::TestMapSpec;

// Navigation on the real test map, built exactly as the game builds it
namespace
{
struct NavHarness
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    NavMesh nav;

    NavHarness()
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        BuildTestMap(scene, meshes, &physics);
        std::string error;
        const bool built = nav.Build(physics.StaticTriangles(), NavSettings{}, &error);
        INFO("navmesh: " << error);
        REQUIRE(built);
    }
};

bool CrossesAt(const std::vector<glm::vec3>& route, float x, glm::vec3& at)
{
    for (size_t i = 1; i < route.size(); ++i)
    {
        const glm::vec3& a = route[i - 1];
        const glm::vec3& b = route[i];
        if ((a.x - x) * (b.x - x) <= 0.0f && std::abs(b.x - a.x) > 1e-5f)
        {
            const float t = (x - a.x) / (b.x - a.x);
            at = a + (b - a) * t;
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("The level becomes a navigation mesh", "[navigation]")
{
    NavHarness world;
    CHECK(world.nav.Valid());
    // The test map is a plaza, a corridor, stairs, ramps and a room
    CHECK(world.nav.PolygonCount() > 50);

    // The spawn is standing room
    glm::vec3 spawn;
    CHECK(world.nav.NearestPoint({0.0f, 0.0f, 0.0f}, 0.5f, spawn));
    CHECK(std::abs(spawn.y) < 0.2f);
}

TEST_CASE("A route into the dark room goes through its door", "[navigation]")
{
    // The room's only way in is a doorway in its east wall
    NavHarness world;
    const glm::vec3 inside{kDarkRoomX, 0.06f, kDarkRoomZ};
    std::vector<glm::vec3> route;
    bool reached = false;
    REQUIRE(world.nav.FindPath({0.0f, 0.0f, 0.0f}, inside, route, &reached));
    CHECK(reached);
    REQUIRE(route.size() >= 2);
    CHECK(glm::distance(route.back(), inside) < 0.5f);

    const float eastWall = kDarkRoomX + kDarkRoomWidth * 0.5f;
    glm::vec3 crossing;
    REQUIRE(CrossesAt(route, eastWall, crossing));
    INFO("crossed the east wall at z " << crossing.z);
    CHECK(std::abs(crossing.z - kDarkRoomZ) < kDarkRoomDoorWidth * 0.5f);

    // It is a real route
    for (size_t i = 1; i < route.size(); ++i)
    {
        const glm::vec3 a = route[i - 1] + glm::vec3(0.0f, 0.4f, 0.0f);
        const glm::vec3 b = route[i] + glm::vec3(0.0f, 0.4f, 0.0f);
        const float length = glm::distance(a, b);
        if (length < 1e-3f)
        {
            continue;
        }
        const RayHit hit = world.physics.RayCast(a, (b - a) / length, length);
        INFO("leg " << i << " from " << a.x << "," << a.z << " to " << b.x << "," << b.z);
        CHECK_FALSE(hit);
    }
}

TEST_CASE("A route climbs the stairs to the landing", "[navigation]")
{
    // The first staircase
    NavHarness world;
    std::vector<glm::vec3> route;
    bool reached = false;
    // On top of the first landing
    const int steps = static_cast<int>(std::round(2.4f / kStepRises[0]));
    const float landingZ = -4.0f + 0.30f * static_cast<float>(steps) + 1.5f;
    glm::vec3 landingTop;
    REQUIRE(world.nav.NearestPoint({8.0f, 2.4f, landingZ}, 0.5f, landingTop));
    INFO("landing top found at " << landingTop.x << "," << landingTop.y << "," << landingTop.z);
    CHECK(landingTop.y > 2.0f);
    REQUIRE(world.nav.FindPath({0.0f, 0.0f, 0.0f}, landingTop, route, &reached));
    CHECK(reached);
    CHECK(route.back().y > 2.0f);
}

TEST_CASE("Walking in a straight line stops at a wall", "[navigation]")
{
    NavHarness world;
    // Where the route from the spawn is a single straight leg
    bool foundOpen = false;
    for (int i = 0; i < 16 && !foundOpen; ++i)
    {
        const float angle = glm::two_pi<float>() * static_cast<float>(i) / 16.0f;
        const glm::vec3 end{std::cos(angle) * 3.0f, 0.0f, std::sin(angle) * 3.0f};
        std::vector<glm::vec3> route;
        bool reached = false;
        if (world.nav.FindPath({0.0f, 0.0f, 0.0f}, end, route, &reached) && reached &&
            route.size() == 2)
        {
            foundOpen = true;
            INFO("open towards " << end.x << "," << end.z);
            CHECK(world.nav.StraightWalk({0.0f, 0.0f, 0.0f}, end));
        }
    }
    CHECK(foundOpen);
    // From inside the dark room straight out through its back wall
    const glm::vec3 inside{kDarkRoomX, 0.06f, kDarkRoomZ};
    const glm::vec3 outsideBehind{kDarkRoomX - kDarkRoomWidth, 0.0f, kDarkRoomZ};
    CHECK_FALSE(world.nav.StraightWalk(inside, outsideBehind));
}

TEST_CASE("Wandering is reproducible from a seed", "[navigation]")
{
    NavHarness world;
    uint32_t first = 1234;
    uint32_t second = 1234;
    glm::vec3 a;
    glm::vec3 b;
    REQUIRE(world.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 12.0f, first, a));
    REQUIRE(world.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 12.0f, second, b));
    CHECK(glm::distance(a, b) < 1e-4f);
    // The seed moves on
    glm::vec3 c;
    REQUIRE(world.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 12.0f, first, c));
    CHECK(glm::distance(a, c) > 1e-3f);
    std::vector<glm::vec3> route;
    bool reached = false;
    CHECK(world.nav.FindPath({0.0f, 0.0f, 0.0f}, c, route, &reached));
    CHECK(reached);
}

TEST_CASE("A body too big for a door is kept out of the room, and finds its way round in the open", "[navigation]")
{
    // The dark room's door is 2.1 m high
    NavHarness world;
    const glm::vec3 inside{kDarkRoomX, 0.06f, kDarkRoomZ};
    std::vector<glm::vec3> route;
    bool reached = true;
    world.nav.FindPath({0.0f, 0.0f, 0.0f}, inside, route, &reached, nullptr, NavMesh::kAllJumps | NavMesh::kTall);
    CHECK_FALSE(reached);
    // Its route stops outside the room's east wall
    if (!route.empty())
    {
        CHECK(route.back().x > kDarkRoomX + kDarkRoomWidth * 0.5f - 0.1f);
    }
    // Where it is let wander, it is out in the open
    uint32_t seed = 5u;
    for (int i = 0; i < 40; ++i)
    {
        glm::vec3 point;
        if (world.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 40.0f, seed, point, NavMesh::kTall))
        {
            const RayHit roof = world.physics.RayCast(point + glm::vec3(0.0f, 0.2f, 0.0f), {0.0f, 1.0f, 0.0f}, 2.3f);
            INFO("at " << point.x << ", " << point.y << ", " << point.z);
            CHECK_FALSE(roof);
        }
    }
    // Anybody else still goes in
    REQUIRE(world.nav.FindPath({0.0f, 0.0f, 0.0f}, inside, route, &reached));
    CHECK(reached);
}

TEST_CASE("A lift joins two floors for a body allowed it, and its corner says it is a lift", "[navigation][lift]")
{
    // Two floors one over the other, eight metres apart
    std::vector<glm::vec3> triangles;
    for (const float y : {0.0f, 8.0f})
    {
        const glm::vec3 a{0.0f, y, 0.0f}, b{12.0f, y, 0.0f}, c{12.0f, y, 12.0f}, d{0.0f, y, 12.0f};
        triangles.insert(triangles.end(), {a, c, b, a, d, c});
    }
    NavMesh nav;
    std::vector<NavMesh::Link> links{{{6.0f, 0.0f, 6.0f}, {6.0f, 8.0f, 6.0f}, NavMesh::kLift}};
    std::string error;
    REQUIRE(nav.Build(triangles, NavSettings{}, &error, links));
    std::vector<glm::vec3> corners;
    std::vector<uint8_t> jumps;
    bool reached = false;
    REQUIRE(nav.FindPath({1.0f, 0.0f, 1.0f}, {11.0f, 8.0f, 11.0f}, corners, &reached, &jumps, NavMesh::kLift));
    CHECK(reached);
    CHECK(std::find(jumps.begin(), jumps.end(), uint8_t{3}) != jumps.end());
    // Not for a body that does not fit a lift's car
    reached = false;
    nav.FindPath({1.0f, 0.0f, 1.0f}, {11.0f, 8.0f, 11.0f}, corners, &reached, &jumps, 0);
    CHECK_FALSE(reached);
}
