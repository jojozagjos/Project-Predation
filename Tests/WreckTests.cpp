#include <catch2/catch_test_macros.hpp>

#include "Game/Mission/Mission.h"
#include "Game/World/HullTear.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/ShipMap.h"
#include "Game/World/SiteFauna.h"
#include "Game/World/SiteMap.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"

#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Scene/Scene.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

using namespace pred;

namespace
{
float AreaOf(const MeshData& mesh)
{
    float area = 0.0f;
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        const glm::vec3& a = mesh.vertices[mesh.indices[t]].position;
        area += 0.5f * glm::length(glm::cross(mesh.vertices[mesh.indices[t + 1]].position - a, mesh.vertices[mesh.indices[t + 2]].position - a));
    }
    return area;
}
} // namespace

TEST_CASE("A hole torn in a wall takes only what is inside it", "[wreck]")
{
    const MeshData wall = Primitives::Box({6.0f, 4.0f, 0.2f});
    HullTear tear;
    tear.edge = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
    tear.from = -1.0f;
    tear.to = 1.0f;
    const MeshData left = tear.Without(wall, glm::mat4(1.0f));
    const MeshData out = tear.Within(wall, glm::mat4(1.0f));
    CHECK(std::abs(AreaOf(out) - 8.0f) < 0.01f); // both its faces
    CHECK(std::abs(AreaOf(left) + AreaOf(out) - AreaOf(wall)) < 0.01f);
    for (const float reach : tear.Reach(wall, 5.0f))
    {
        CHECK(std::abs(reach - 0.1f) < 0.02f);
    }
    CHECK_FALSE(tear.Touches({{4.0f, 0.0f, 0.0f}, {5.0f, 1.0f, 1.0f}}));
    CHECK(tear.Touches({{0.5f, 0.0f, 0.0f}, {5.0f, 1.0f, 1.0f}}));
    // Nor anything past how far it goes
    tear.from = 0.5f;
    CHECK(tear.Within(wall, glm::mat4(1.0f)).indices.empty());
}

TEST_CASE("A crashed ship lies clear of the pad, torn open level with the ground, with her recorder and breakers aboard", "[wreck][site]")
{
    std::set<int> kinds;
    for (uint16_t base = 1; base <= 36; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Wreck);
        INFO("seed " << seed);
        const SitePlan plan = SitePlan::Generate(seed);
        if (plan.StationDown())
        {
            continue;
        }
        REQUIRE(plan.ShipDown());
        const AdriftPlan& ship = *plan.hull.ship;
        kinds.insert(ship.kind);
        CHECK(ship.kind > 0);
        REQUIRE(ship.breach.room >= 0);
        CHECK(ship.boardRoom >= 0);
        CHECK(ship.deskRoom >= 0);
        CHECK(ship.clear.size() >= 6);
        CHECK_FALSE(plan.hull.Over({plan.landing.x, plan.landing.z}, 15.0f));
        CHECK(glm::distance(plan.hull.World(plan.hull.Local(plan.landing)), plan.landing) < 0.01f);

        SiteTerrain terrain;
        terrain.Plan(plan, static_cast<SiteTerrain::Shape>(base % 3u), false);
        const glm::vec3 mouth = plan.hull.World(ship.breach.at + glm::vec3(ship.breach.side * (ship.breach.gap + 1.0f), 0.0f, 0.0f));
        const float step = mouth.y - terrain.Height(mouth.x, mouth.z);
        CHECK(step > -0.1f);
        CHECK(step < 0.45f);
        // Never up through a deck
        for (const AdriftPlan::Room& room : ship.rooms)
        {
            for (float x = room.low.x; x < room.high.x; x += 1.1f)
            {
                for (float z = room.low.z; z < room.high.z; z += 1.1f)
                {
                    const glm::vec3 foot = plan.hull.World({x, room.low.y, z});
                    CHECK(terrain.Height(foot.x, foot.z) < foot.y);
                }
            }
        }

        const MissionPlan mission = MissionPlan::Generate(plan, seed);
        CHECK(mission.kind == MissionPlan::Kind::Recorder);
        CHECK(mission.Valid());
        CHECK(mission.powerOut);
        CHECK(plan.Indoors(mission.terminal));
        CHECK_FALSE(MissionPlan::Salvage(plan, seed, -1).empty());
        for (const glm::vec3& at : MissionPlan::Salvage(plan, seed, -1))
        {
            CHECK(plan.Indoors(at, 0.1f));
        }
        const SiteFauna fauna = SiteFauna::Plan(plan, "temperate", 0.7f, seed);
        CHECK((fauna.lair != SiteFauna::Lair::Building || plan.Indoors(fauna.lairAt, 0.1f)));
    }
    CHECK(kinds.size() >= 3);
}

TEST_CASE("The way into a crashed ship is open, and nowhere else in that wall", "[wreck][site]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    int looked = 0;
    for (uint16_t base = 1; looked < 4; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Wreck);
        if (!SitePlan::Generate(seed).ShipDown())
        {
            continue;
        }
        ++looked;
        INFO("seed " << seed);
        SiteMap::Look look;
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        const SitePlan::Hull& hull = site.Plan().hull;
        const AdriftPlan::Breach& breach = hull.ship->breach;
        const glm::vec3 inward = hull.turn * glm::vec3(-breach.side, 0.0f, 0.0f);
        const float far = breach.gap + 3.0f;
        const auto through = [&](float z, float up)
        {
            const glm::vec3 from = hull.World(breach.at + glm::vec3(breach.side * far, up, z));
            const RayHit hit = physics.RayCastStatic(from, inward, far + 0.6f);
            return !hit.hit;
        };
        for (const float up : {0.6f, 1.0f, 1.5f})
        {
            for (const float z : {-0.5f, 0.0f, 0.5f})
            {
                INFO("up " << up << " along " << z);
                CHECK(through(z, up));
            }
        }
        CHECK_FALSE(through(2.6f, 1.2f));
        CHECK_FALSE(through(-2.6f, 1.2f));
        // A deck to stand on behind it
        const glm::vec3 stood = hull.World(breach.at + glm::vec3(-breach.side * 0.5f, 1.2f, 0.0f));
        CHECK(physics.RayCastStatic(stood, {0.0f, -1.0f, 0.0f}, 1.6f).hit);
        // And a way from the pad to what they came for
        NavMesh nav;
        std::string error;
        REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}, &error));
        const glm::vec3 before = hull.World(hull.ship->desk + glm::vec3(-std::sin(hull.ship->deskYaw), 0.1f, -std::cos(hull.ship->deskYaw)));
        for (const glm::vec3& to : {before, site.Plan().buildings.front().board.at - glm::vec3(0.0f, 1.0f, 0.0f)})
        {
            std::vector<glm::vec3> corners;
            bool reached = false;
            nav.FindPath(site.Spawn(), to, corners, &reached, nullptr, 0);
            INFO("to " << to.x << ' ' << to.y << ' ' << to.z);
            CHECK(reached);
        }
        site.Clear(scene, physics, nullptr);
    }
}

TEST_CASE("Part of a station come down is whole inside, with its recorder, breakers and salvage in it", "[wreck][site]")
{
    int stations = 0;
    int ships = 0;
    for (uint16_t base = 1; base <= 40; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Wreck);
        INFO("seed " << seed);
        const SitePlan plan = SitePlan::Generate(seed);
        CHECK(plan.ShipDown() != plan.StationDown());
        if (!plan.StationDown())
        {
            ++ships;
            continue;
        }
        ++stations;
        REQUIRE(plan.buildings.size() == 1);
        const FacilityLayout& inside = plan.buildings.front();
        CHECK(inside.width <= 30);
        CHECK(inside.depth <= 28);
        CHECK(inside.rooms.size() >= 3);
        REQUIRE(inside.exits.size() == 1);
        CHECK(inside.exits.front().torn);
        CHECK(plan.furrow.There());
        CHECK(plan.hull.station->pieces.size() >= 4);
        CHECK(plan.hull.station->pieces.front().model == "st_node");
        CHECK_FALSE(plan.OnBuilding({plan.landing.x, plan.landing.z}, 15.0f));

        const MissionPlan mission = MissionPlan::Generate(plan, seed);
        CHECK(mission.kind == MissionPlan::Kind::Recorder);
        CHECK(mission.Valid());
        CHECK(mission.powerOut);
        CHECK(plan.Indoors(mission.terminal));
        const std::vector<glm::vec3> salvage = MissionPlan::Salvage(plan, seed, -1);
        CHECK(salvage.size() >= 1);
        for (const glm::vec3& at : salvage)
        {
            CHECK(plan.Indoors(at, 0.1f));
        }
    }
    CHECK(stations >= 8);
    CHECK(ships >= 8);
}

TEST_CASE("The way into part of a station is open, and none of its rooms show through its skin", "[wreck][site]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    int looked = 0;
    for (uint16_t base = 1; looked < 3; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Wreck);
        if (!SitePlan::Generate(seed).StationDown())
        {
            continue;
        }
        ++looked;
        INFO("seed " << seed);
        SiteMap::Look look;
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        const glm::vec3 mouth = site.Plan().hull.dockLow;
        for (const float up : {0.6f, 1.1f, 1.6f})
        {
            for (const float along : {-0.35f, 0.0f, 0.35f})
            {
                INFO("up " << up << " along " << along);
                CHECK_FALSE(physics.RayCastStatic(mouth + glm::vec3(along, up, 4.0f), {0.0f, 0.0f, -1.0f}, 5.0f).hit);
            }
        }
        // And a way from the pad to everything the job there needs
        const MissionPlan mission = MissionPlan::Generate(site.Plan(), seed);
        glm::vec3 panel{0.0f};
        float panelYaw = 0.0f;
        REQUIRE(BreakerPanel(site.Plan().buildings.front(), panel, panelYaw));
        NavMesh nav;
        std::string error;
        REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}, &error));
        const FacilityLayout& rooms = site.Plan().buildings.front();
        const auto walked = [&](const glm::vec3& to)
        {
            std::vector<glm::vec3> corners;
            bool reached = false;
            nav.FindPath(site.Spawn(), to, corners, &reached, nullptr, 0);
            return reached && !corners.empty() && glm::distance(corners.back(), to) < 1.5f;
        };
        for (size_t r = 0; r < rooms.rooms.size(); ++r)
        {
            INFO("room " << r << " on floor " << rooms.rooms[r].floor);
            CHECK(walked(FacilityMap::ToWorld(rooms, rooms.rooms[r].floor, glm::vec2(rooms.rooms[r].min) + glm::vec2(0.5f)) + glm::vec3(0.0f, 0.1f, 0.0f)));
        }
        // Near enough to each to press it, the board's yaw being that of a thing, which faces away down its own z
        for (const auto& [at, yaw] : {std::pair{mission.terminal, mission.terminalYaw}, std::pair{panel, panelYaw + glm::pi<float>()}})
        {
            bool near = false;
            for (int k = 0; k < 15; ++k)
            {
                const float turn = 0.5f * static_cast<float>(k % 5 - 2);
                const float off = 0.8f + 0.4f * static_cast<float>(k / 5);
                const float deck = rooms.GroundLevel() + std::floor((at.y - rooms.GroundLevel()) / FacilityLayout::kStorey) * FacilityLayout::kStorey;
                const glm::vec3 to = at + glm::vec3(std::sin(yaw + turn), 0.0f, std::cos(yaw + turn)) * off;
                near = near || walked({to.x, deck + 0.1f, to.z});
            }
            INFO("by " << at.x << ' ' << at.y << ' ' << at.z);
            CHECK(near);
        }
        const float step = mouth.y - site.Terrain().Height(mouth.x, mouth.z + 1.5f);
        CHECK(step > -0.15f);
        CHECK(step < 0.45f);

        // Out from every outer wall there is skin past it
        const FacilityLayout& inside = site.Plan().buildings.front();
        int bare = 0;
        int walls = 0;
        const glm::ivec2 ways[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        for (int z = 0; z < inside.depth; ++z)
        {
            for (int x = 0; x < inside.width; ++x)
            {
                for (const glm::ivec2 way : ways)
                {
                    if (inside.Height(x, z) == 0 || inside.Height(x + way.x, z + way.y) != 0 || (glm::ivec2(x, z) == inside.exits.front().cell && way.y == 1))
                    {
                        continue;
                    }
                    ++walls;
                    const glm::vec2 out{way};
                    const glm::vec3 from = inside.origin + glm::vec3((static_cast<float>(x) + 0.5f) * 3.0f + out.x * 1.63f, 2.4f, (static_cast<float>(z) + 0.5f) * 3.0f + out.y * 1.63f);
                    const RayHit back = physics.RayCastStatic(from + glm::vec3(out.x, 0.0f, out.y) * 6.0f, {-out.x, 0.0f, -out.y}, 5.99f);
                    if (!back.hit)
                    {
                        ++bare;
                        UNSCOPED_INFO("bare at cell " << x << " " << z << " towards " << way.x << " " << way.y);
                    }
                }
            }
        }
        CHECK(walls > 30);
        CHECK(bare == 0);
    }
}
