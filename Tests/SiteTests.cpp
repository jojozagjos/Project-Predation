#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Waves.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/GasLeaks.h"
#include "Game/World/FacilityOutside.h"
#include "Game/World/Landmark.h"
#include "Game/World/LevelLights.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/SiteMap.h"
#include "Game/World/CaveWorks.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteRoad.h"
#include "Game/World/SiteScatter.h"
#include "Game/World/SiteStructures.h"
#include "Game/World/Signs.h"
#include "Game/World/WeatherField.h"
#include "Game/World/SiteFauna.h"
#include "Game/World/SiteTerrain.h"
#include "Game/World/Surfaces.h"
#include "Game/World/Vents.h"
#include "Game/World/Weather.h"
#include "MeshPieces.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <nlohmann/json.hpp>
#include <algorithm>
#include <set>
#include <map>
#include <array>
#include <cstdio>
#include <iterator>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace pred;

// A mission site

namespace
{
bool Overlap(glm::vec2 aMin, glm::vec2 aMax, glm::vec2 bMin, glm::vec2 bMax)
{
    return aMin.x < bMax.x && aMax.x > bMin.x && aMin.y < bMax.y && aMax.y > bMin.y;
}

} // namespace

TEST_CASE("A site's buildings stand apart on its ground, each with a way in, clear of where everybody lands", "[site]")
{
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        const SitePlan plan = SitePlan::Generate(seed);
        INFO("seed " << seed);
        REQUIRE(plan.buildings.size() >= 2);
        const glm::vec2 siteMin{plan.origin.x, plan.origin.z};
        const glm::vec2 siteMax = siteMin + glm::vec2(plan.size);
        const glm::vec2 landing{plan.landing.x, plan.landing.z};
        CHECK(landing.x > siteMin.x + 10.0f);
        CHECK(landing.y > siteMin.y + 10.0f);
        CHECK(landing.x < siteMax.x - 10.0f);
        CHECK(landing.y < siteMax.y - 10.0f);
        CHECK_FALSE(plan.InBuilding(landing, 15.0f));
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            const FacilityLayout& building = plan.buildings[b];
            glm::vec2 min;
            glm::vec2 max;
            SitePlan::Footprint(building, 0.0f, min, max);
            CHECK(min.x > siteMin.x + 20.0f);
            CHECK(min.y > siteMin.y + 20.0f);
            CHECK(max.x < siteMax.x - 20.0f);
            CHECK(max.y < siteMax.y - 20.0f);
            CHECK_FALSE(building.exits.empty());
            for (size_t other = b + 1; other < plan.buildings.size(); ++other)
            {
                glm::vec2 oMin;
                glm::vec2 oMax;
                SitePlan::Footprint(plan.buildings[other], 10.0f, oMin, oMax);
                CHECK_FALSE(Overlap(min, max, oMin, oMax));
            }
            // Every way out is on the edge of the building, facing out of it
            for (const FacilityLayout::Exit& exit : building.exits)
            {
                const glm::ivec2 out = exit.side == 0 ? glm::ivec2(-1, 0) : exit.side == 1 ? glm::ivec2(1, 0) : exit.side == 2 ? glm::ivec2(0, -1) : glm::ivec2(0, 1);
                const bool onEdge = building.Height(exit.cell.x, exit.cell.y) > building.ground && building.Height(exit.cell.x + out.x, exit.cell.y + out.y) == 0;
                CHECK(onEdge);
                CHECK(building.Open(building.ground, exit.cell.x, exit.cell.y));
            }
            // The whole of it can be walked from them
            const std::vector<bool> reach = building.Reachable(true);
            for (const FacilityLayout::Room& room : building.rooms)
            {
                CHECK(reach[building.Index(room.floor, room.min.x, room.min.y)]);
            }
        }
        // Nothing to get behind stands in a building or on the pad
        for (const SitePlan::Block& block : plan.blocks)
        {
            if (block.kind == SitePlan::BlockKind::Rock || block.kind == SitePlan::BlockKind::Container ||
                block.kind == SitePlan::BlockKind::Tank)
            {
                const glm::vec2 at{block.centre.x, block.centre.z};
                CHECK_FALSE(plan.InBuilding(at, 1.0f));
                CHECK(glm::distance(at, landing) > 8.0f);
            }
        }
    }
}

TEST_CASE("Inside a site's building is within its walls and under its roof; the ground and the roof are not", "[site]")
{
    const SitePlan plan = SitePlan::Generate(1);
    int rooms = 0;
    for (const FacilityLayout& building : plan.buildings)
    {
        for (const FacilityLayout::Room& room : building.rooms)
        {
            const glm::vec3 middle = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f);
            CHECK(plan.Indoors(middle + glm::vec3(0.0f, 0.1f, 0.0f)));
            ++rooms;
        }
        // On the roof is outside
        const glm::vec3 roof = FacilityMap::ToWorld(building, building.floors, glm::vec2(building.width, building.depth) * 0.5f);
        CHECK_FALSE(plan.Indoors(roof + glm::vec3(0.0f, 0.1f, 0.0f)));
    }
    CHECK(rooms > 10);
    CHECK_FALSE(plan.Indoors(plan.landing));
}

TEST_CASE("A site is planned the same from the same seed, on every machine", "[site]")
{
    const SitePlan a = SitePlan::Generate(77);
    const SitePlan b = SitePlan::Generate(77);
    REQUIRE(a.buildings.size() == b.buildings.size());
    REQUIRE(a.blocks.size() == b.blocks.size());
    REQUIRE(a.lamps.size() == b.lamps.size());
    CHECK(a.landing == b.landing);
    for (size_t i = 0; i < a.buildings.size(); ++i)
    {
        CHECK(a.buildings[i].origin == b.buildings[i].origin);
        CHECK(a.buildings[i].cells == b.buildings[i].cells);
    }
    for (size_t i = 0; i < a.blocks.size(); ++i)
    {
        CHECK(a.blocks[i].centre == b.blocks[i].centre);
    }
    // A different seed is a different site
    const SitePlan c = SitePlan::Generate(78);
    CHECK((c.landing != a.landing || c.buildings.front().origin != a.buildings.front().origin));
}

TEST_CASE("A building planned with ways out has an outer wall all round, with a door in it at each", "[site][facility]")
{
    FacilityLayout::Options options;
    options.width = 16;
    options.depth = 14;
    options.minFloors = 1;
    options.maxFloors = 2;
    options.exits = 2;
    options.origin = {300.0f, 0.0f, 300.0f};
    const FacilityLayout layout = FacilityLayout::Generate(5, options);
    REQUIRE(layout.exits.size() == 2);
    const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
    // Drawn where it was put
    for (const FacilityMap::Piece& piece : blueprint.pieces)
    {
        CHECK(piece.centre.x > 299.0f);
        CHECK(piece.centre.z > 299.0f);
    }
    // A door hung in each way out, on the building's edge
    int onEdge = 0;
    for (const WorldObjects::PlacedDoor& door : blueprint.placements.doors)
    {
        const float x = door.hinge.x - 300.0f;
        const float z = door.hinge.z - 300.0f;
        const float w = static_cast<float>(layout.width) * FacilityLayout::kCell;
        const float d = static_cast<float>(layout.depth) * FacilityLayout::kCell;
        onEdge += (std::abs(x) < 0.01f || std::abs(x - w) < 0.01f || std::abs(z) < 0.01f || std::abs(z - d) < 0.01f) ? 1 : 0;
    }
    CHECK(onEdge == 2);
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    for (const FacilityMap::Piece& piece : blueprint.pieces)
    {
        Transform transform;
        transform.position = piece.centre;
        physics.CreateBox(piece.size * 0.5f, transform, BodyMotion::Static);
    }
    for (const FacilityLayout::Exit& exit : layout.exits)
    {
        const glm::vec3 outside = FacilityMap::ExitOutside(layout, exit, 1.5f) + glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 inside = FacilityMap::ExitOutside(layout, exit, -3.0f) + glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 along = inside - outside;
        CHECK_FALSE(physics.RayCast(outside, along, glm::length(along)).hit);
        // Beside the doorway, the wall
        const glm::vec3 sideways = exit.side < 2 ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
        const glm::vec3 beside = outside + sideways * 1.6f;
        CHECK(physics.RayCast(beside, along, glm::length(along)).hit);
    }
}

// The game checks every level it builds for solids inside one another, and warns of each
TEST_CASE("Nothing in a site's buildings is inside anything else, as far as the check the game makes on loading goes", "[site][facility]")
{
    for (const uint32_t seed : {1u, 3u})
    {
        INFO("seed " << seed);
        const SitePlan plan = SitePlan::Generate(seed);
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            INFO("building " << b);
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(plan.buildings[b]);
            PhysicsWorld physics;
            PhysicsWorld::Settings settings;
            settings.workerThreads = 1;
            REQUIRE(physics.Init(settings));
            const uint32_t structure = physics.NewOverlapGroup();
            std::vector<std::pair<BodyHandle, size_t>> bodies;
            for (size_t p = 0; p < blueprint.pieces.size(); ++p)
            {
                const FacilityMap::Piece& piece = blueprint.pieces[p];
                Transform transform;
                transform.position = piece.centre;
                transform.rotation = glm::angleAxis(piece.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                const BodyHandle body = physics.CreateBox(piece.size * 0.5f, transform, BodyMotion::Static);
                physics.SetOverlapGroup(body, piece.Structural() ? structure : 0);
                bodies.emplace_back(body, p);
            }
            const auto describe = [&](BodyHandle body)
            {
                for (const auto& [handle, p] : bodies)
                {
                    if (handle == body)
                    {
                        const FacilityMap::Piece& piece = blueprint.pieces[p];
                        const glm::vec3 lo = piece.centre - piece.size * 0.5f;
                        const glm::vec3 hi = piece.centre + piece.size * 0.5f;
                        std::ostringstream text;
                        text << "kind " << static_cast<int>(piece.kind) << " from " << lo.x << " " << lo.y << " " << lo.z << " to " << hi.x
                             << " " << hi.y << " " << hi.z;
                        return text.str();
                    }
                }
                return std::string("?");
            };
            const std::vector<PhysicsWorld::StaticOverlap> overlaps = physics.FindStaticOverlaps(0.01f);
            for (size_t i = 0; i < overlaps.size() && i < 4; ++i)
            {
                UNSCOPED_INFO(describe(overlaps[i].a) << " into " << describe(overlaps[i].b) << ", " << overlaps[i].penetration * 1000.0f << " mm");
            }
            CHECK(overlaps.empty());
        }
    }
}

TEST_CASE("From where everybody lands, every room of every building on a site can be walked to", "[site][navigation]")
{
    // On the flattest ground and the roughest
    const SiteTerrain::Shape shape = GENERATE(SiteTerrain::Shape::Flat, SiteTerrain::Shape::Mountainous, SiteTerrain::Shape::Canyons);
    INFO("shape " << static_cast<int>(shape));
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.terrain = shape;
    site.SetLook(look);
    site.Build(3, scene, meshes, physics, nullptr);
    NavMesh nav;
    std::string error;
    const bool built = nav.Build(physics.StaticTriangles(), NavSettings{}, &error);
    INFO(error);
    REQUIRE(built);

    const SitePlan& plan = site.Plan();
    int unreachable = 0;
    int rooms = 0;
    std::string lost;
    for (size_t b = 0; b < plan.buildings.size(); ++b)
    {
        const FacilityLayout& building = plan.buildings[b];
        for (size_t r = 0; r < building.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = building.rooms[r];
            ++rooms;
            const glm::vec3 target = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.min) + glm::vec2(0.5f)) + glm::vec3(0.0f, 0.1f, 0.0f);
            std::vector<glm::vec3> corners;
            bool reached = false;
            nav.FindPath(site.Spawn(), target, corners, &reached, nullptr, 0);
            if (!reached || corners.empty() || glm::distance(corners.back(), target) > 1.5f)
            {
                lost += "building " + std::to_string(b) + " room " + std::to_string(r) + " on floor " + std::to_string(room.floor) + "; ";
                ++unreachable;
            }
        }
    }
    INFO(rooms << " rooms; out of reach: " << lost);
    CHECK(rooms > 10);
    CHECK(unreachable == 0);
}

TEST_CASE("A building set into a hillside: the land risen behind it, the bank against its wall to stand on, no way out or window under it", "[site][hillside]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.terrain = SiteTerrain::Shape::Rolling;
    look.biome = "temperate";
    look.weather = "rain";
    site.SetLook(look);
    // The first site from seed 3 on with a building set into a hillside
    uint16_t seed = 3;
    const auto anyBanked = [&] { return std::any_of(site.Plan().buildings.begin(), site.Plan().buildings.end(), [](const FacilityLayout& b) { return b.bank.side >= 0; }); };
    site.Build(seed, scene, meshes, physics, nullptr);
    while (!anyBanked() && seed < 40)
    {
        site.Clear(scene, physics, nullptr);
        site.Build(++seed, scene, meshes, physics, nullptr);
    }
    INFO("seed " << seed);
    const SitePlan& plan = site.Plan();
    const SiteTerrain& terrain = site.Terrain();
    int banked = 0;
    for (const FacilityLayout& building : plan.buildings)
    {
        const FacilityLayout::Bank& bank = building.bank;
        if (bank.side < 0)
        {
            continue;
        }
        ++banked;
        INFO("building at " << building.origin.x << " " << building.origin.z << ", banked on side " << bank.side);
        for (const FacilityLayout::Exit& exit : building.exits)
        {
            CHECK(exit.side != bank.side);
        }
        for (const FacilityOutside::Window& window : FacilityOutside::Windows(building))
        {
            CHECK_FALSE((window.side == bank.side && window.floor == building.ground));
        }
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 0.0f, min, max);
        const glm::vec2 out = bank.side == 0 ? glm::vec2(-1.0f, 0.0f) : bank.side == 1 ? glm::vec2(1.0f, 0.0f) : bank.side == 2 ? glm::vec2(0.0f, -1.0f)
                                                                                                                                  : glm::vec2(0.0f, 1.0f);
        const glm::vec2 along = glm::vec2(out.y, out.x);
        // Along the middle of the wall it is banked against
        const glm::vec2 wall = (min + max) * 0.5f + out * glm::abs(glm::dot(max - min, out)) * 0.5f;
        const float floor = building.GroundLevel();
        for (const float offset : {-6.0f, 0.0f, 6.0f})
        {
            const glm::vec2 at = wall + along * offset;
            CHECK(terrain.Height(at.x + out.x, at.y + out.y) < floor + 0.1f);
            CHECK(terrain.Height(at.x + out.x * 14.0f, at.y + out.y * 14.0f) > floor + bank.height * 0.5f);
            const glm::vec2 on = at + out * 1.5f;
            const RayHit hit = physics.RayCastStatic({on.x, floor + 20.0f, on.y}, {0.0f, -1.0f, 0.0f}, 40.0f);
            REQUIRE(hit.hit);
            CHECK(hit.position.y > floor + bank.height * 0.8f);
        }
        // Nothing of the bank inside it, all of it within reach of the walls
        const MeshData mesh = terrain.Bank(building, look.ground, look.rock);
        REQUIRE_FALSE(mesh.indices.empty());
        for (const uint32_t index : mesh.indices)
        {
            const glm::vec3& p = mesh.vertices[index].position;
            CHECK_FALSE((p.x > min.x + 0.01f && p.x < max.x - 0.01f && p.z > min.y + 0.01f && p.z < max.y - 0.01f));
        }
    }
    CHECK(banked > 0);
}

TEST_CASE("A building left to the cold on a frozen world is snowed under: deep drifts up its walls to stand on, a way down to each door", "[site][snow]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "frozen";
    site.SetLook(look);
    site.Build(3, scene, meshes, physics, nullptr);
    const SitePlan& plan = site.Plan();
    int under = 0;
    for (const FacilityLayout& building : plan.buildings)
    {
        const std::array<float, 4>& drifted = building.outside.drifted;
        if (drifted[0] <= 0.0f)
        {
            continue;
        }
        ++under;
        CHECK(building.frozen);
        INFO("building at " << building.origin.x << " " << building.origin.z);
        const int side = static_cast<int>(std::max_element(drifted.begin(), drifted.end()) - drifted.begin());
        const float floor = building.GroundLevel();
        int tried = 0;
        int deep = 0;
        for (const FacilityLayout::OuterWall& wall : building.OuterWalls())
        {
            if (wall.side != side || wall.low != 0 || wall.high <= building.ground || wall.to - wall.from < 2) // None against a buried part's
            {
                continue;
            }
            const float line = static_cast<float>(wall.line) * FacilityLayout::kCell;
            const float mid = (static_cast<float>(wall.from + wall.to) * 0.5f) * FacilityLayout::kCell;
            const glm::vec2 out = side == 0 ? glm::vec2(-1.0f, 0.0f) : side == 1 ? glm::vec2(1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, -1.0f) : glm::vec2(0.0f, 1.0f);
            const glm::vec2 on = glm::vec2(building.origin.x, building.origin.z) + (side < 2 ? glm::vec2(line, mid) : glm::vec2(mid, line)) + out * 0.8f;
            bool byDoor = false;
            for (const FacilityLayout::Exit& exit : building.exits)
            {
                const glm::vec3 door = FacilityMap::ExitOutside(building, exit, 0.5f);
                byDoor = byDoor || glm::distance(glm::vec2(door.x, door.z), on) < 6.0f;
            }
            if (byDoor)
            {
                continue;
            }
            ++tried;
            const RayHit hit = physics.RayCastStatic({on.x, floor + 10.0f, on.y}, {0.0f, -1.0f, 0.0f}, 20.0f);
            REQUIRE(hit.hit);
            deep += hit.position.y > floor + 1.0f ? 1 : 0;
        }
        CHECK(deep * 2 >= tried);
        // At every door, down at the ground
        for (const FacilityLayout::Exit& exit : building.exits)
        {
            const glm::vec3 door = FacilityMap::ExitOutside(building, exit, 0.5f);
            const RayHit hit = physics.RayCastStatic(door + glm::vec3(0.0f, 1.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 4.0f);
            REQUIRE(hit.hit);
            CHECK(hit.position.y < floor + 0.2f);
        }
    }
    CHECK(under > 0);
}

TEST_CASE("A building left long ago or burnt is now and then half fallen in: a corner of it a ruin, the rest standing whole", "[site][ruin]")
{
    int ruins = 0;
    for (uint16_t seed = 1; seed <= 12; ++seed)
    {
        const SitePlan plan = SitePlan::Generate(seed);
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            const FacilityLayout& building = plan.buildings[b];
            const FacilityLayout::Ruin& ruin = building.ruin;
            if (!ruin.Has())
            {
                continue;
            }
            ++ruins;
            INFO("seed " << seed << " building " << b);
            CHECK(b > 0);
            CHECK((building.condition == FacilityLayout::Condition::Abandoned || building.condition == FacilityLayout::Condition::Burnt));
            // What fell is no part of what stands, and most of it stands
            int fell = 0;
            int stands = 0;
            for (int z = 0; z < building.depth; ++z)
            {
                for (int x = 0; x < building.width; ++x)
                {
                    fell += ruin.Height(x, z) > 0 ? 1 : 0;
                    stands += building.Height(x, z) > 0 ? 1 : 0;
                    CHECK_FALSE((ruin.Height(x, z) > 0 && building.Height(x, z) > 0));
                }
            }
            CHECK(fell >= 6);
            CHECK(stands >= fell * 2);
            // Every room of what stands reached from the way in
            const std::vector<bool> reach = building.Reachable(true);
            for (const FacilityLayout::Room& room : building.rooms)
            {
                CHECK(reach[building.Index(room.floor, room.min.x, room.min.y)]);
            }
            // No window in the wall left standing where it broke
            for (const FacilityOutside::Window& window : FacilityOutside::Windows(building))
            {
                const int past = window.side == 0 || window.side == 2 ? window.line - 1 : window.line;
                CHECK((window.side < 2 ? ruin.Height(past, window.bay) : ruin.Height(window.bay, past)) == 0);
            }
            // Its ruin drawn (FacilityRuin), as broken concrete is, in shapes
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(building);
            float floorArea = 0.0f;
            std::vector<float> tops;
            bool heaped = false;
            for (const FacilityMap::Blueprint::Shape& shape : blueprint.shapes)
            {
                const MeshData& mesh = shape.mesh;
                for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
                {
                    const glm::vec3& a = mesh.vertices[mesh.indices[i]].position;
                    const glm::vec3& q = mesh.vertices[mesh.indices[i + 1]].position;
                    const glm::vec3& r = mesh.vertices[mesh.indices[i + 2]].position;
                    // Within the building's ground and a little
                    CHECK(a.x > building.origin.x - 4.0f);
                    CHECK(a.x < building.origin.x + static_cast<float>(building.width) * FacilityLayout::kCell + 4.0f);
                    CHECK(a.z > building.origin.z - 4.0f);
                    CHECK(a.z < building.origin.z + static_cast<float>(building.depth) * FacilityLayout::kCell + 4.0f);
                    if (shape.kind == FacilityMap::Piece::Kind::Floor && shape.solid && std::abs(a.y - building.GroundLevel()) < 0.01f &&
                        std::abs(q.y - a.y) < 0.01f && std::abs(r.y - a.y) < 0.01f)
                    {
                        floorArea += glm::length(glm::cross(q - a, r - a)) * 0.5f;
                    }
                    if (shape.kind == FacilityMap::Piece::Kind::Wall)
                    {
                        CHECK(shape.solid);
                        tops.push_back(std::max({a.y, q.y, r.y}));
                    }
                    heaped = heaped || (shape.kind == FacilityMap::Piece::Kind::RockFloor && shape.solid);
                }
            }
            CHECK(floorArea >= static_cast<float>(fell) * FacilityLayout::kCell * FacilityLayout::kCell - 0.1f);
            REQUIRE(tops.size() >= 20);
            std::sort(tops.begin(), tops.end());
            tops.erase(std::unique(tops.begin(), tops.end(), [](float p, float q) { return std::abs(p - q) < 0.02f; }), tops.end());
            CHECK(tops.size() >= 20);
            CHECK(heaped);
        }
    }
    CHECK(ruins > 0);
}

TEST_CASE("Print which seeds' sites have which structures round them, and where", "[.sitestructures]")
{
    std::string text;
    std::vector<uint16_t> seeds;
    for (uint16_t base = 1; base <= 12; ++base)
    {
        for (const SitePlan::SiteKind kind : {SitePlan::SiteKind::Facility, SitePlan::SiteKind::Station, SitePlan::SiteKind::Survey, SitePlan::SiteKind::Signal})
        {
            seeds.push_back(SitePlan::SeedFor(base, kind));
        }
    }
    for (const uint16_t seed : seeds)
    {
        const SitePlan plan = SitePlan::Generate(seed);
        const bool bunker = !plan.buildings.empty() && plan.buildings[0].ground > 0 &&
                            std::count(plan.buildings[0].heights.begin(), plan.buildings[0].heights.end(), plan.buildings[0].ground) > 0;
        text += "seed " + std::to_string(seed) + " is a " + SitePlan::TypeName(plan.type) + (bunker ? " (bunker)" : "") + "\n";
        for (const SitePlan::Block& block : plan.blocks)
        {
            if (SiteStructures::Is(block.kind))
            {
                text += "seed " + std::to_string(seed) + " kind " + std::to_string(static_cast<int>(block.kind)) + " at " + std::to_string(static_cast<int>(block.centre.x)) + " " +
                        std::to_string(static_cast<int>(block.centre.y)) + " " + std::to_string(static_cast<int>(block.centre.z)) + " yaw " + std::to_string(block.yaw) + "\n";
            }
        }
    }
    WARN(text);
}
namespace
{
// What is drawn at sites that stands off the ground: all that does by any of its feet, and what touches nothing at all
struct OffGround
{
    std::string all;
    std::string floating;
};
OffGround StandingOff(uint32_t first, uint32_t many)
{
    OffGround off;
    for (uint32_t seed = first; seed < first + many; ++seed)
    {
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        SiteMap site;
        SiteMap::Look look;
        look.terrain = static_cast<SiteTerrain::Shape>((seed * 7u) % 13u);
        const std::array biomes{"desert", "temperate", "rocky", "jungle", "frozen", "barren", "volcanic", "crystalline", "toxic"};
        look.biome = biomes[seed % biomes.size()];
        site.SetLook(look);
        std::vector<MapBuilder::DrawnFoot> drawn;
        MapBuilder::s_drawnFeet = &drawn;
        site.Build(static_cast<uint16_t>(seed), scene, meshes, physics, nullptr);
        MapBuilder::s_drawnFeet = nullptr;
        // A model's pieces are one thing, and so are a tree's wood and leaves
        {
            std::map<std::pair<std::string, std::array<float, 16>>, size_t> known;
            std::vector<MapBuilder::DrawnFoot> whole;
            for (MapBuilder::DrawnFoot& piece : drawn)
            {
                std::array<float, 16> where{};
                std::copy_n(&piece.where[0][0], 16, where.begin());
                const bool placed = piece.where != glm::mat4(1.0f);
                const auto [at, fresh] = known.try_emplace({(piece.name == "site_foliage" ? "site_scatter" : piece.name) + (placed ? "" : std::to_string(whole.size())), where}, whole.size());
                if (fresh)
                {
                    whole.push_back(std::move(piece));
                    continue;
                }
                MapBuilder::DrawnFoot& into = whole[at->second];
                into.feet.insert(into.feet.end(), piece.feet.begin(), piece.feet.end());
                into.faces.insert(into.faces.end(), piece.faces.begin(), piece.faces.end());
                float lowest = 1.0e9f;
                for (const glm::vec3& foot : into.feet)
                {
                    lowest = std::min(lowest, foot.y);
                }
                std::erase_if(into.feet, [&](const glm::vec3& foot) { return foot.y > lowest + 0.03f; });
            }
            drawn = std::move(whole);
        }
        // Every triangle drawn, by the metre it is over
        std::unordered_map<uint64_t, std::vector<std::pair<uint32_t, uint32_t>>> over;
        const auto cell = [](int x, int z) { return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z); };
        for (uint32_t d = 0; d < drawn.size(); ++d)
        {
            for (uint32_t t = 0; t + 2 < drawn[d].faces.size(); t += 3)
            {
                const glm::vec3* p = &drawn[d].faces[t];
                const glm::vec3 low = glm::min(glm::min(p[0], p[1]), p[2]);
                const glm::vec3 high = glm::max(glm::max(p[0], p[1]), p[2]);
                if (high.x - low.x > 200.0f || high.z - low.z > 200.0f)
                {
                    continue;
                }
                for (int x = static_cast<int>(std::floor(low.x - 0.02f)); x <= static_cast<int>(std::floor(high.x + 0.02f)); ++x)
                {
                    for (int z = static_cast<int>(std::floor(low.z - 0.02f)); z <= static_cast<int>(std::floor(high.z + 0.02f)); ++z)
                    {
                        over[cell(x, z)].emplace_back(d, t);
                    }
                }
            }
        }
        const auto under = [&](const glm::vec3& at, const MapBuilder::DrawnFoot& self)
        {
            const float ground = at.y - site.Terrain().GroundHeight(at.x, at.z);
            float gap = ground < 0.04f ? 0.0f : std::min(ground, 9.0f);
            const auto found = over.find(cell(static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(at.z))));
            if (gap <= 0.0f || found == over.end())
            {
                return gap;
            }
            for (const auto& [d, t] : found->second)
            {
                if (&drawn[d] == &self)
                {
                    continue;
                }
                const glm::vec3* p = &drawn[d].faces[t];
                // Beside it within 2 cm as well as under it
                const glm::vec3 low = glm::min(glm::min(p[0], p[1]), p[2]) - glm::vec3(0.02f);
                const glm::vec3 high = glm::max(glm::max(p[0], p[1]), p[2]) + glm::vec3(0.02f);
                if (at.x < low.x || at.x > high.x || at.z < low.z || at.z > high.z || low.y > at.y + 0.02f)
                {
                    continue;
                }
                const glm::vec3 normal = glm::cross(p[1] - p[0], p[2] - p[0]);
                const float size = glm::length(normal);
                if (size < 1.0e-9f)
                {
                    continue;
                }
                if (std::abs(glm::dot(at - p[0], normal / size)) < 0.03f && high.y > at.y)
                {
                    return 0.0f;
                }
                if (std::abs(normal.y) < size * 0.05f)
                {
                    continue;
                }
                const glm::vec2 a{p[0].x, p[0].z};
                const glm::vec2 b{p[1].x, p[1].z};
                const glm::vec2 c{p[2].x, p[2].z};
                const glm::vec2 q{at.x, at.z};
                const auto side = [&](const glm::vec2& u, const glm::vec2& v) { return (v.x - u.x) * (q.y - u.y) - (v.y - u.y) * (q.x - u.x); };
                const float ab = side(a, b);
                const float bc = side(b, c);
                const float ca = side(c, a);
                if (std::min({ab, bc, ca}) < -1.0e-4f && std::max({ab, bc, ca}) > 1.0e-4f)
                {
                    continue;
                }
                const float y = p[0].y - (normal.x * (at.x - p[0].x) + normal.z * (at.z - p[0].z)) / normal.y;
                if (y < at.y + 0.03f)
                {
                    gap = std::min(gap, std::max(at.y - y, 0.0f));
                }
            }
            return gap;
        };
        std::vector<std::pair<uint32_t, std::string>> loose; // what its feet say stands on nothing
        for (const MapBuilder::DrawnFoot& foot : drawn)
        {
            float worst = 0.0f;
            float best = 9.0f;
            for (const glm::vec3& at : foot.feet)
            {
                const RayHit hit = physics.RayCastStatic(at + glm::vec3(0.0f, 0.02f, 0.0f), {0.0f, -1.0f, 0.0f}, 6.0f);
                const float gap = std::min(under(at, foot), hit ? std::max(hit.distance - 0.02f, 0.0f) : 9.0f);
                worst = std::max(worst, gap);
                best = std::min(best, gap);
            }
            const glm::vec3 at{foot.where[3]};
            if (worst > 0.05f && !site.Plan().OnBuilding({at.x, at.z}, 0.6f))
            {
                char line[240];
                std::snprintf(line, sizeof(line), "seed %u %s at %.1f %.2f %.1f gap %.2f to %.2f\n", seed, foot.name.c_str(), static_cast<double>(foot.feet.empty() ? at.x : foot.feet[0].x),
                              static_cast<double>(foot.feet.empty() ? at.y : foot.feet[0].y), static_cast<double>(foot.feet.empty() ? at.z : foot.feet[0].z), static_cast<double>(best), static_cast<double>(worst));
                off.all += line;
                // A building's own pieces hold one another up, a pad's edging is fixed to its side, and a pipe's stands are under its ends
                if (best > 0.05f && best < 8.9f && foot.name.rfind("facility", 0) != 0 && foot.name != "site_pad_nosing" && foot.name != "site_pipe")
                {
                    loose.emplace_back(static_cast<uint32_t>(&foot - drawn.data()), line);
                }
            }
        }
        // Unless it is fixed to something that does not float
        const auto touches = [&](uint32_t one, const std::set<uint32_t>& floating)
        {
            constexpr float kNear = 0.03f;
            const std::vector<glm::vec3>& faces = drawn[one].faces;
            for (size_t i = 0; i + 2 < faces.size(); i += 3)
            {
                for (size_t k = 0; k < 3; ++k)
                {
                    const glm::vec3 a = faces[i + k];
                    const glm::vec3 b = faces[i + (k + 1) % 3];
                    const int steps = std::clamp(static_cast<int>(glm::distance(a, b) / 0.06f), 1, 200);
                    for (int step = 0; step < steps; ++step)
                    {
                        const glm::vec3 at = glm::mix(a, b, static_cast<float>(step) / static_cast<float>(steps));
                        if (at.y - site.Terrain().GroundHeight(at.x, at.z) < kNear)
                        {
                            return true;
                        }
                        const auto found = over.find(cell(static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(at.z))));
                        if (found == over.end())
                        {
                            continue;
                        }
                        for (const auto& [d, t] : found->second)
                        {
                            const glm::vec3* p = &drawn[d].faces[t];
                            const glm::vec3 low = glm::min(glm::min(p[0], p[1]), p[2]) - glm::vec3(kNear);
                            const glm::vec3 high = glm::max(glm::max(p[0], p[1]), p[2]) + glm::vec3(kNear);
                            if (d != one && !floating.contains(d) && glm::all(glm::greaterThan(at, low)) && glm::all(glm::lessThan(at, high)) &&
                                pieces::ToTriangle(at, p[0], p[1], p[2]) < kNear)
                            {
                                return true;
                            }
                        }
                    }
                }
            }
            return false;
        };
        std::set<uint32_t> floating;
        for (const auto& [one, line] : loose)
        {
            floating.insert(one);
        }
        for (bool held = true; held;)
        {
            held = false;
            for (const auto& [one, line] : loose)
            {
                if (floating.contains(one) && touches(one, floating))
                {
                    floating.erase(one);
                    held = true;
                }
            }
        }
        for (const auto& [one, line] : loose)
        {
            off.floating += floating.contains(one) ? line : "";
        }
    }
    return off;
}
} // namespace

TEST_CASE("Print what stands off the ground at sites", "[.feet]")
{
    const char* from = std::getenv("PRED_FEET_FROM");
    const char* count = std::getenv("PRED_FEET_COUNT");
    WARN(StandingOff(from != nullptr ? static_cast<uint32_t>(std::atoi(from)) : 1u, count != nullptr ? static_cast<uint32_t>(std::atoi(count)) : 4u).all);
}

TEST_CASE("Nothing at a site floats over the ground: the first of them", "[site][floating]")
{
    const std::string floating = StandingOff(1, 3).floating;
    INFO(floating);
    CHECK(floating.empty());
}

TEST_CASE("Nothing at a site floats over the ground: some more", "[site][floating]")
{
    const std::string floating = StandingOff(9, 3).floating;
    INFO(floating);
    CHECK(floating.empty());
}

TEST_CASE("Print what is drawn near a point of a site's building", "[.near]")
{
    const char* seedText = std::getenv("PRED_NEAR_SEED");
    const char* atText = std::getenv("PRED_NEAR_AT");
    const SitePlan plan = SitePlan::Generate(seedText != nullptr ? static_cast<uint32_t>(std::atoi(seedText)) : 1u);
    glm::vec3 at{0.0f};
    if (atText != nullptr)
    {
        std::sscanf(atText, "%f %f %f", &at.x, &at.y, &at.z);
    }
    std::string text;
    for (size_t b = 0; b < plan.buildings.size(); ++b)
    {
        FacilityLayout building = plan.buildings[b];
        building.frozen = std::getenv("PRED_NEAR_FROZEN") != nullptr;
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(building);
        const auto list = [&](const std::vector<FacilityMap::Dressing>& all, const char* what)
        {
            for (const FacilityMap::Dressing& d : all)
            {
                if (glm::distance(d.centre, at) < 1.2f)
                {
                    text += std::string(what) + " b" + std::to_string(b) + " form " + std::to_string(static_cast<int>(d.form)) + " kind " + std::to_string(static_cast<int>(d.kind)) +
                            " at " + std::to_string(d.centre.x) + " " + std::to_string(d.centre.y) + " " + std::to_string(d.centre.z) + " size " + std::to_string(d.size.x) + " " +
                            std::to_string(d.size.y) + " " + std::to_string(d.size.z) + "\n";
                }
            }
        };
        list(blueprint.dressing, "dressing");
        list(blueprint.furnishing, "furnishing");
        for (const FacilityMap::Lamp& lamp : blueprint.lamps)
        {
            if (glm::distance(glm::vec2(lamp.position.x, lamp.position.z), glm::vec2(at.x, at.z)) < 2.0f)
            {
                text += "lamp b" + std::to_string(b) + " kind " + std::to_string(static_cast<int>(lamp.kind)) + " at " + std::to_string(lamp.position.x) + " " + std::to_string(lamp.position.y) + " " + std::to_string(lamp.position.z) + " spill " + std::to_string(lamp.spillOf) + "\n";
            }
        }
        for (const FacilityMap::Piece& p : blueprint.pieces)
        {
            if (glm::distance(p.centre, at) < 1.2f)
            {
                text += "piece b" + std::to_string(b) + " kind " + std::to_string(static_cast<int>(p.kind)) + " at " + std::to_string(p.centre.x) + " " +
                        std::to_string(p.centre.y) + " " + std::to_string(p.centre.z) + "\n";
            }
        }
    }
    WARN(text);
}
TEST_CASE("Each kind of place plans what that kind has, and keeps its kind through its seed", "[site]")
{
    using SiteKind = SitePlan::SiteKind;
    for (const SiteKind kind : {SiteKind::Facility, SiteKind::Station, SiteKind::Survey, SiteKind::Wreck, SiteKind::Signal})
    {
        for (uint16_t base = 1; base <= 12; ++base)
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            INFO("kind " << static_cast<int>(kind) << " seed " << seed);
            CHECK(SitePlan::KindOf(seed) == kind);
            const SitePlan plan = SitePlan::Generate(seed);
            CHECK(plan.kind == kind);
            // Always somewhere to go in
            REQUIRE(!plan.buildings.empty());
            const auto count = [&](SitePlan::BlockKind block)
            {
                return std::count_if(plan.blocks.begin(), plan.blocks.end(), [&](const SitePlan::Block& b) { return b.kind == block; });
            };
            switch (kind)
            {
            case SiteKind::Facility: CHECK(plan.buildings.size() >= 2); break;
            case SiteKind::Survey: CHECK(plan.buildings.size() == 1); break;
            case SiteKind::Wreck: CHECK(count(SitePlan::BlockKind::Debris) >= 8); break;
            case SiteKind::Station:
            case SiteKind::Signal:
                // Its own mast
                CHECK(std::count_if(plan.blocks.begin(), plan.blocks.end(), [](const SitePlan::Block& b) { return b.kind == SitePlan::BlockKind::Mast; }) == 1);
                break;
            }
            CHECK((kind == SiteKind::Wreck) == (count(SitePlan::BlockKind::Debris) > 0));
        }
    }
    // A seed of an old campaign, from before kinds, is a facility
    CHECK(SitePlan::KindOf(1) == SiteKind::Facility);
}

TEST_CASE("A stream or a river runs in from far off, downhill across the world's own ground, and leaves what is levelled level", "[site][terrain][stream]")
{
    using Shape = SiteTerrain::Shape;
    int streams = 0;
    for (const Shape shape : {Shape::Rolling, Shape::Flat, Shape::Mountainous})
    {
        for (uint16_t base = 1; base <= 4; ++base)
        {
            const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(base, SitePlan::SiteKind::Facility));
            INFO("shape " << static_cast<int>(shape) << " seed " << plan.seed);
            SiteTerrain terrain;
            terrain.Plan(plan, shape, false, SiteTerrain::Water::None, true);
            for (float z = plan.origin.z - 60.0f; z < plan.origin.z + plan.size + 60.0f; z += 5.0f)
            {
                for (float x = plan.origin.x - 60.0f; x < plan.origin.x + plan.size + 60.0f; x += 5.0f)
                {
                    REQUIRE(std::isfinite(terrain.Height(x, z)));
                }
            }
            // The buildings' ground still level
            for (const FacilityLayout& building : plan.buildings)
            {
                glm::vec2 min;
                glm::vec2 max;
                SitePlan::Footprint(building, 2.0f, min, max);
                // Over a bunker's floors, where nothing of it stands, its earth over it
                const glm::vec2 middle = (min + max) * 0.5f;
                const glm::vec2 cell = (middle - glm::vec2(building.origin.x, building.origin.z)) / FacilityLayout::kCell;
                const bool earth = building.ground > 0 && building.Height(static_cast<int>(std::floor(cell.x)), static_cast<int>(std::floor(cell.y))) == building.ground;
                CHECK(std::abs(terrain.Height(middle.x, middle.y) - terrain.Base()) < (earth ? 0.31f : 0.01f));
            }
            for (const SiteTerrain::Stream& stream : terrain.Streams())
            {
                ++streams;
                REQUIRE(stream.line.size() >= 2);
                for (size_t k = 0; k < stream.line.size(); ++k)
                {
                    // Falling as it goes, never rising
                    if (k > 0)
                    {
                        CHECK(stream.surface[k] <= stream.surface[k - 1] + 1.0e-4f);
                    }
                    // Water in its middle, as deep as it is and no deeper
                    const glm::vec2 at = stream.line[k];
                    const float depth = terrain.WaterDepth(at.x, at.y);
                    const float before = stream.surface[k > 1 ? k - 2 : 0];
                    const float after = stream.surface[std::min(k + 2, stream.line.size() - 1)];
                    if (before - after < 1.0f && terrain.PastRoam(at.x, at.y) < 0.0f)
                    {
                        INFO("point " << k << " of " << stream.line.size());
                        CHECK(depth > 0.05f);
                        CHECK(depth < stream.water + 0.7f);
                    }
                    CHECK(std::isfinite(stream.surface[k]));
                }
            }
            // Far from it, dry
            CHECK(terrain.WaterDepth(plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f) < 0.0f);
        }
    }
    CHECK(streams > 3);
}

TEST_CASE("A site's ground is level where people built, the world's own shape elsewhere, and open land round it to the horizon", "[site][terrain]")
{
    using Shape = SiteTerrain::Shape;
    using SiteKind = SitePlan::SiteKind;
    for (const Shape shape : {Shape::Flat, Shape::Rolling, Shape::Mountainous, Shape::Canyons, Shape::Cratered, Shape::Mesas, Shape::Pillars, Shape::Crystals})
    {
        for (const SiteKind kind : {SiteKind::Facility, SiteKind::Station, SiteKind::Survey, SiteKind::Wreck, SiteKind::Signal})
        {
            for (uint16_t base = 1; base <= 3; ++base)
            {
                const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(base, kind));
                INFO("shape " << static_cast<int>(shape) << " kind " << static_cast<int>(kind) << " seed " << plan.seed);
                SiteTerrain terrain;
                terrain.Plan(plan, shape, shape == Shape::Flat);
                const auto level = [&](float x, float z) { return std::abs(terrain.Height(x, z) - terrain.Base()) < 0.01f; };

                // Under every building and round it, and at every way in
                for (const FacilityLayout& building : plan.buildings)
                {
                    glm::vec2 min;
                    glm::vec2 max;
                    SitePlan::Footprint(building, 2.0f, min, max);
                    // Earth lies heaped against what came down
                    for (float u = 0.0f; u <= 1.0f && kind != SiteKind::Wreck; u += 0.25f)
                    {
                        CHECK(level(glm::mix(min.x, max.x, u), min.y));
                        CHECK(level(glm::mix(min.x, max.x, u), max.y));
                        CHECK(level(min.x, glm::mix(min.y, max.y, u)));
                        CHECK(level(max.x, glm::mix(min.y, max.y, u)));
                    }
                    for (const FacilityLayout::Exit& exit : building.exits)
                    {
                        const glm::vec3 door = FacilityMap::ExitOutside(building, exit, 3.0f);
                        CHECK(level(door.x, door.z));
                    }
                }
                // The pad, all of it, and where everybody stands off the ramp
                for (const glm::vec2 corner : {glm::vec2(0.0f), glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
                {
                    CHECK(level(plan.landing.x + corner.x * 8.0f, plan.landing.z + corner.y * 8.0f));
                }
                CHECK(level(plan.rampFoot.position.x, plan.rampFoot.position.z));

                // The edge of where anybody may go is the land itself
                {
                    int blocked = 0;
                    int ways = 0;
                    int openNear = 0;
                    int near = 0;
                    for (float t = 5.0f; t < plan.size; t += 10.0f)
                    {
                        const glm::vec2 starts[4] = {{plan.origin.x, plan.origin.z + t},
                                                     {plan.origin.x + plan.size, plan.origin.z + t},
                                                     {plan.origin.x + t, plan.origin.z},
                                                     {plan.origin.x + t, plan.origin.z + plan.size}};
                        const glm::vec2 outs[4] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}};
                        for (int side = 0; side < 4; ++side)
                        {
                            bool stopped = false;
                            // Out past where the edge wanders in and out, sixteen metres either way
                            for (float d = 12.0f; d <= SiteTerrain::kRoam + 24.0f; d += 1.0f)
                            {
                                const glm::vec2 at = starts[side] + outs[side] * d;
                                stopped = stopped || terrain.Normal(at.x, at.y).y < 0.6f;
                            }
                            blocked += stopped ? 1 : 0;
                            ++ways;
                            const glm::vec2 inside = starts[side] + outs[side] * 8.0f;
                            openNear += terrain.Normal(inside.x, inside.y).y > SiteTerrain::kSteepCosine ? 1 : 0;
                            ++near;
                        }
                    }
                    // Round a crash the valleys are the land's own, and nobody cut them
                    CHECK(blocked * 2 >= ways + (SitePlan::KindOf(plan.seed) == SitePlan::SiteKind::Wreck ? 0 : 1));
                    CHECK(blocked < ways);
                    CHECK(openNear * 10 > near * 8);
                }
                // The land round it out to the horizon, every way
                {
                    const MeshData far = terrain.FarMesh(glm::vec3(0.5f), glm::vec3(0.3f));
                    REQUIRE_FALSE(far.indices.empty());
                    glm::vec2 reach{0.0f};
                    const glm::vec2 middle{plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f};
                    for (const MeshVertex& vertex : far.vertices)
                    {
                        reach = glm::max(reach, glm::abs(glm::vec2(vertex.position.x, vertex.position.z) - middle));
                    }
                    CHECK(reach.x >= SiteTerrain::kFar - 1.0f);
                    CHECK(reach.y >= SiteTerrain::kFar - 1.0f);
                }

                // Every cell drawn
                size_t triangles = 0;
                size_t overHoles = 0;
                for (int cz = 0; cz < terrain.Chunks(); ++cz)
                {
                    for (int cx = 0; cx < terrain.Chunks(); ++cx)
                    {
                        const MeshData piece = terrain.Mesh(cx, cz, glm::vec3(0.5f), glm::vec3(0.3f));
                        triangles += piece.indices.size() / 3;
                        for (size_t t = 0; t + 2 < piece.indices.size(); t += 3)
                        {
                            const glm::vec3 middle = (piece.vertices[piece.indices[t]].position + piece.vertices[piece.indices[t + 1]].position +
                                                      piece.vertices[piece.indices[t + 2]].position) / 3.0f;
                            overHoles += terrain.Holed({middle.x, middle.z}) ? 1 : 0;
                        }
                    }
                }
                CHECK(overHoles == 0);
                const size_t cells = static_cast<size_t>(std::lround(terrain.Extent() / SiteTerrain::kCell));
                size_t leftOut = 0;
                for (int j = 0; j < static_cast<int>(cells); ++j)
                {
                    for (int i = 0; i < static_cast<int>(cells); ++i)
                    {
                        leftOut += terrain.LeftOut(i, j) ? 1 : 0;
                    }
                }
                CHECK(triangles >= (cells * cells - leftOut) * 2);

                // The same everywhere from the same seed
                SiteTerrain again;
                again.Plan(plan, shape, shape == Shape::Flat);
                for (float x = 0.0f; x < plan.size; x += 37.0f)
                {
                    CHECK(again.Height(plan.origin.x + x, plan.origin.z + x * 0.7f) == terrain.Height(plan.origin.x + x, plan.origin.z + x * 0.7f));
                }
            }
        }
    }
}

TEST_CASE("Not every world's ground is flat: each shape rises and falls as it should", "[site][terrain]")
{
    using Shape = SiteTerrain::Shape;
    const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(5, SitePlan::SiteKind::Survey));
    const auto range = [&](Shape shape, bool dunes)
    {
        SiteTerrain terrain;
        terrain.Plan(plan, shape, dunes);
        float low = 1.0e9f;
        float high = -1.0e9f;
        for (float z = 40.0f; z < plan.size - 40.0f; z += 4.0f)
        {
            for (float x = 40.0f; x < plan.size - 40.0f; x += 4.0f)
            {
                const glm::vec2 at{plan.origin.x + x, plan.origin.z + z};
                const std::vector<glm::vec2>& ravine = terrain.GetRavine().line;
                if (std::any_of(ravine.begin(), ravine.end(), [&](const glm::vec2& p) { return glm::distance(p, at) < 24.0f; }))
                {
                    continue;
                }
                const float h = terrain.Height(at.x, at.y);
                low = std::min(low, h);
                high = std::max(high, h);
            }
        }
        return high - low;
    };
    CHECK(range(Shape::Flat, false) < 3.0f);
    CHECK(range(Shape::Flat, true) > 3.0f);
    CHECK(range(Shape::Rolling, false) > 5.0f);
    CHECK(range(Shape::Mountainous, false) > 12.0f);
    CHECK(range(Shape::Canyons, false) > 7.0f);
    CHECK(range(Shape::Cratered, false) > 2.5f);
    CHECK(range(Shape::Mesas, false) > 3.0f);
    CHECK(SiteTerrain::ShapeOf("mesas") == Shape::Mesas);
    CHECK(SiteTerrain::ShapeOf("pillars") == Shape::Pillars);
    CHECK(SiteTerrain::ShapeOf("crystalfields") == Shape::Crystals);
    CHECK(SiteTerrain::ShapeOf("mountainous") == Shape::Mountainous);
    CHECK(SiteTerrain::ShapeOf("broken") == Shape::Mountainous);
    CHECK(SiteTerrain::ShapeOf("dunes") == Shape::Flat);
    CHECK(SiteTerrain::ShapeOf("anything") == Shape::Flat);
}

TEST_CASE("Where anybody goes, no wall of the land is steeper than its grid can show, and it is the same ground however it is asked for", "[site][terrain]")
{
    using Shape = SiteTerrain::Shape;
    for (const Shape shape : {Shape::Flat, Shape::Rolling, Shape::Mountainous, Shape::Canyons, Shape::Mesas, Shape::Pillars, Shape::Karst, Shape::LavaPlain, Shape::IceSheet})
    {
        for (uint16_t base = 1; base <= 4; ++base)
        {
            const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(base, SitePlan::SiteKind::Facility));
            SiteTerrain terrain;
            terrain.Plan(plan, shape, false);
            float most = 0.0f;
            glm::vec2 where{0.0f};
            for (float z = terrain.Min().y + 4.0f; z < terrain.Min().y + terrain.Extent() - 4.0f; z += SiteTerrain::kCell)
            {
                for (float x = terrain.Min().x + 4.0f; x < terrain.Min().x + terrain.Extent() - 4.0f; x += SiteTerrain::kCell)
                {
                    if (terrain.PastRoam(x, z) > -2.0f)
                    {
                        continue;
                    }
                    // How much of a wall's height goes in one cell, of what goes over the ten metres about it
                    for (const glm::vec2 way : {glm::vec2(SiteTerrain::kCell, 0.0f), glm::vec2(0.0f, SiteTerrain::kCell)})
                    {
                        const auto at = [&](float k) { return terrain.Height(x + way.x * k, z + way.y * k); };
                        const float drop = std::abs(at(1.0f) - at(0.0f));
                        const float all = std::max({at(-2.0f), at(-1.0f), at(0.0f), at(1.0f), at(2.0f), at(3.0f)}) - std::min({at(-2.0f), at(-1.0f), at(0.0f), at(1.0f), at(2.0f), at(3.0f)});
                        if (all > 5.0f && drop / all > most)
                        {
                            most = drop / all;
                            where = {x, z};
                        }
                    }
                }
            }
            INFO("shape " << static_cast<int>(shape) << " seed " << plan.seed << " at " << where.x << " " << where.y);
            std::string about;
            for (int j = -3; j <= 4; ++j)
            {
                about += "\n";
                for (int i = -3; i <= 4; ++i)
                {
                    char one[16];
                    std::snprintf(one, sizeof(one), "%7.1f", terrain.Height(where.x + static_cast<float>(i) * 2.0f, where.y + static_cast<float>(j) * 2.0f));
                    about += one;
                }
            }
            INFO(about);
            CHECK(most < 0.73f);
            // The drawn ground is the ground
            const MeshData piece = terrain.Mesh(3, 3, glm::vec3(0.5f), glm::vec3(0.3f));
            float off = 0.0f;
            for (size_t t = 0; t + 2 < piece.indices.size(); t += 3)
            {
                const glm::vec3 middle = piece.vertices[piece.indices[t]].position * 0.5f + piece.vertices[piece.indices[t + 1]].position * 0.3f + piece.vertices[piece.indices[t + 2]].position * 0.2f;
                off = std::max(off, terrain.Holed({middle.x, middle.z}) ? 0.0f : std::abs(terrain.Height(middle.x, middle.z) - middle.y));
            }
            CHECK(off < 0.02f);
        }
    }
}

// Not run with the rest
TEST_CASE("Draw each shape of a site's ground from above", "[.terrain_pictures]")
{
    using Shape = SiteTerrain::Shape;
    const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(3, SitePlan::SiteKind::Facility));
    const char* names[] = {"flat", "rolling", "mountainous", "canyons", "cratered", "dunes"};
    for (int s = 0; s < 6; ++s)
    {
        SiteTerrain terrain;
        terrain.Plan(plan, s == 5 ? Shape::Flat : static_cast<Shape>(s), s == 5);
        const int size = 480;
        std::ofstream out(std::string("terrain_") + names[s] + ".ppm", std::ios::binary);
        out << "P6\n" << size << " " << size << "\n255\n";
        const glm::vec3 light = glm::normalize(glm::vec3(-0.5f, 0.8f, -0.3f));
        for (int j = 0; j < size; ++j)
        {
            for (int i = 0; i < size; ++i)
            {
                const float x = terrain.Min().x + terrain.Extent() * (static_cast<float>(i) + 0.5f) / static_cast<float>(size);
                const float z = terrain.Min().y + terrain.Extent() * (static_cast<float>(j) + 0.5f) / static_cast<float>(size);
                const glm::vec3 n = terrain.Normal(x, z);
                const float shade = 0.25f + 0.75f * std::max(glm::dot(n, light), 0.0f);
                const float h = std::clamp((terrain.Height(x, z) - terrain.Base() + 15.0f) / 75.0f, 0.0f, 1.0f);
                const float rock = SiteTerrain::Rockiness(n);
                const bool built = terrain.Wildness(x, z) < 0.01f;
                glm::vec3 c = glm::mix(glm::mix(glm::vec3(0.3f, 0.55f, 0.35f), glm::vec3(0.95f), h), glm::vec3(0.55f, 0.45f, 0.4f), rock);
                if (built)
                {
                    c = glm::vec3(0.6f, 0.6f, 0.75f);
                }
                c *= shade;
                const char px[3] = {static_cast<char>(c.r * 255.0f), static_cast<char>(c.g * 255.0f), static_cast<char>(c.b * 255.0f)};
                out.write(px, 3);
            }
        }
    }
}

TEST_CASE("What a step sounds like comes from what the ground is laid with", "[site][sound]")
{
    const auto step = [](const std::string& set, bool metal) { return std::string(Surfaces::StepName(Surfaces::StepOfSet(set, metal))); };
    CHECK(step("snow_02", false) == "snow");
    CHECK(step("regolith", false) == "gravel");
    CHECK(step("rock_cliff", false) == "stone");
    CHECK(step("deck_plate", false) == "metal");
    CHECK(step("concrete_slab", false) == "concrete");
    CHECK(step("grass_dirt", false) == "grass");
    CHECK(step("building_cladding", false) == "metal");
    // Nothing laid on it
    CHECK(step("", true) == "metal");
    CHECK(step("", false) == "concrete");
    CHECK(Surfaces::StepName(0) == nullptr);
}

TEST_CASE("A site's weather comes and goes in spells, smoothly, the same for everyone", "[site][weather]")
{
    for (const uint32_t seed : {1u, 77u, 4096u, 123456u})
    {
        float least = 10.0f;
        float most = 0.0f;
        float last = Weather::SpellAt(seed, 0.0);
        for (double clock = 1.0; clock < 4.0 * 3600.0; clock += 1.0)
        {
            const float now = Weather::SpellAt(seed, clock);
            INFO("seed " << seed << " at " << clock);
            // Never switched on or off
            CHECK(std::abs(now - last) < 0.02f);
            // The same moment, the same weather
            CHECK(now == Weather::SpellAt(seed, clock));
            least = std::min(least, now);
            most = std::max(most, now);
            last = now;
        }
        // Over a few hours
        CHECK(least < 0.02f);
        CHECK(most > 1.0f);
        CHECK(most <= 1.31f);
    }
}

TEST_CASE("The ground's rock outcrops are few, on rises, never on the dead flat", "[site][surfaces]")
{
    int rises = 0;
    int samples = 0;
    for (float z = -500.0f; z < 500.0f; z += 2.5f)
    {
        for (float x = -500.0f; x < 500.0f; x += 2.5f)
        {
            CHECK_FALSE(Surfaces::OutcropAt(x, z, 1.0f));
            rises += Surfaces::OutcropAt(x, z, 0.97f) ? 1 : 0;
            ++samples;
        }
    }
    const float share = static_cast<float>(rises) / static_cast<float>(samples);
    INFO("share of a gentle rise that is rock: " << share);
    CHECK(share > 0.005f);
    CHECK(share < 0.15f);
}

TEST_CASE("A coast or an island has the sea past it, and nothing built is ever in the water", "[site][terrain][water]")
{
    using Water = SiteTerrain::Water;
    for (const Water water : {Water::Coast, Water::Island, Water::Lakes})
    {
        for (uint16_t base = 1; base <= 4; ++base)
        {
            const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(base, SitePlan::SiteKind::Facility));
            INFO("water " << static_cast<int>(water) << " seed " << plan.seed);
            SiteTerrain terrain;
            terrain.Plan(plan, SiteTerrain::Shape::Rolling, false, water);
            // Lakes lie only at some places
            if (water == Water::Lakes && !terrain.HasWater())
            {
                continue;
            }
            REQUIRE(terrain.HasWater());
            // Dry where people built
            for (const FacilityLayout& building : plan.buildings)
            {
                glm::vec2 min;
                glm::vec2 max;
                SitePlan::Footprint(building, 2.0f, min, max);
                CHECK(terrain.WaterDepth((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f) < 0.0f);
            }
            CHECK(terrain.WaterDepth(plan.landing.x, plan.landing.z) < 0.0f);
            // At a coast or round an island, the sea out there
            if (water != Water::Lakes)
            {
                const MeshData surface = terrain.WaterMesh();
                REQUIRE_FALSE(surface.indices.empty());
                float deepest = 0.0f;
                for (const MeshVertex& vertex : surface.vertices)
                {
                    deepest = std::max(deepest, vertex.uv.x);
                }
                CHECK(deepest > 10.0f);
            }
        }
    }
    // No water, no surface
    SiteTerrain dry;
    dry.Plan(SitePlan::Generate(1), SiteTerrain::Shape::Flat, false);
    CHECK_FALSE(dry.HasWater());
    CHECK(dry.WaterMesh().indices.empty());
}

TEST_CASE("The ground is two surfaces in patches, and sand along the water", "[site][surfaces]")
{
    // None asked for, none anywhere
    CHECK_FALSE(Surfaces::BlendAt(10.0f, 10.0f, 0.0f, 0.0f, -1.0e9f, 0.0f));
    // About as much of the ground as asked for, in patches
    int in = 0;
    int samples = 0;
    for (float z = -400.0f; z < 400.0f; z += 4.0f)
    {
        for (float x = -400.0f; x < 400.0f; x += 4.0f)
        {
            in += Surfaces::BlendAt(x, z, 0.0f, 0.3f, -1.0e9f, 0.0f) ? 1 : 0;
            ++samples;
        }
    }
    const float share = static_cast<float>(in) / static_cast<float>(samples);
    CHECK(share > 0.1f);
    CHECK(share < 0.5f);
    // A beach: at the water's edge always, well up from it never
    CHECK(Surfaces::BlendAt(5.0f, 5.0f, 0.2f, 0.0f, 0.0f, 1.4f));
    CHECK_FALSE(Surfaces::BlendAt(5.0f, 5.0f, 6.0f, 0.0f, 0.0f, 1.4f));
}

TEST_CASE("Trees grow in woods with clearings, round the site and out to the horizon, never in the water", "[site][scatter]")
{
    const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(3, SitePlan::SiteKind::Facility));
    SiteTerrain terrain;
    terrain.Plan(plan, SiteTerrain::Shape::Rolling, false, SiteTerrain::Water::Coast);
    // Nothing grows on ice
    CHECK(SiteScatter::Woodland(plan.seed, "frozen", 0.0f, 0.0f) == 0.0f);
    int wooded = 0;
    int open = 0;
    for (float z = -1500.0f; z < 1500.0f; z += 20.0f)
    {
        for (float x = -1500.0f; x < 1500.0f; x += 20.0f)
        {
            const float wood = SiteScatter::Woodland(plan.seed, "temperate", x, z);
            wooded += wood > 0.9f ? 1 : 0;
            open += wood < 0.1f ? 1 : 0;
        }
    }
    CHECK(wooded > 500);
    CHECK(open > 500);
    // Trees past the site's own square
    int outside = 0;
    for (const SiteScatter::Item& item : SiteScatter::Plan(plan.seed, "temperate", plan, terrain))
    {
        if (item.kind != SiteScatter::Kind::Tree)
        {
            continue;
        }
        CHECK(terrain.WaterDepth(item.at.x, item.at.z) < 0.0f);
        const glm::vec3 local = item.at - plan.origin;
        outside += local.x < 0.0f || local.z < 0.0f || local.x > plan.size || local.z > plan.size ? 1 : 0;
    }
    CHECK(outside > 50);
    CHECK_FALSE(SiteScatter::FarTrees(plan.seed, "temperate", plan, terrain, glm::vec3(0.2f, 0.3f, 0.1f)).indices.empty());
    CHECK(SiteScatter::FarTrees(plan.seed, "desert", plan, terrain, glm::vec3(0.2f, 0.3f, 0.1f)).indices.empty());
    // The ground as drawn
    const glm::vec2 corner = terrain.Min();
    CHECK(terrain.GroundHeight(corner.x + 50.0f, corner.y + 50.0f) == terrain.Height(corner.x + 50.0f, corner.y + 50.0f));
    const float z = corner.y + terrain.Extent() * 0.5f;
    CHECK(std::abs(terrain.GroundHeight(corner.x + 0.5f, z) - terrain.GroundHeight(corner.x - 0.5f, z)) < 1.5f);
}

TEST_CASE("Landmarks stand out on the land, never on the site, each its own shape", "[site][landmark]")
{
    const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(5, SitePlan::SiteKind::Facility));
    SiteTerrain terrain;
    terrain.Plan(plan, SiteTerrain::Shape::Flat, false);
    const std::vector<Landmark::Placed> desert = Landmark::Scatter(plan.seed, "desert", SiteTerrain::Shape::Flat, plan, terrain);
    REQUIRE_FALSE(desert.empty());
    const glm::vec2 middle{plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f};
    for (const Landmark::Placed& landmark : desert)
    {
        // Out on the land, well past where anybody may go
        CHECK(glm::distance(glm::vec2(landmark.at.x, landmark.at.z), middle) > plan.size * 0.5f + SiteTerrain::kRoam + 200.0f);
        CHECK(landmark.size > 20.0f);
    }
    // The same from the same seed
    const std::vector<Landmark::Placed> again = Landmark::Scatter(plan.seed, "desert", SiteTerrain::Shape::Flat, plan, terrain);
    REQUIRE(again.size() == desert.size());
    for (size_t i = 0; i < desert.size(); ++i)
    {
        CHECK(again[i].at == desert[i].at);
        for (size_t j = i + 1; j < desert.size(); ++j)
        {
            CHECK(desert[i].seed != desert[j].seed);
        }
    }
    const MeshData shape = Landmark::Shape(desert.front());
    CHECK_FALSE(shape.indices.empty());
}

TEST_CASE("What lives at a site: often nothing; where something does, its lair somewhere it would be", "[site][fauna]")
{
    int empty = 0;
    int lives = 0;
    int passing = 0;
    int building = 0;
    int cave = 0;
    int outside = 0;
    int giants = 0;
    for (uint16_t n = 1; n <= 60; ++n)
    {
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(n, SitePlan::SiteKind::Facility));
        const SiteFauna fauna = SiteFauna::Plan(plan, "rocky", 0.6f, plan.seed);
        // The same every time it is asked, on every machine
        const SiteFauna again = SiteFauna::Plan(plan, "rocky", 0.6f, plan.seed);
        CHECK(fauna.Describe() == again.Describe());
        CHECK(fauna.SeedOf(0) == again.SeedOf(0));
        if (!fauna.Any())
        {
            ++empty;
            continue;
        }
        // A giant, now and then on land
        if (fauna.giant)
        {
            ++giants;
            CHECK_FALSE(fauna.giantSwims);
            CHECK(fauna.presence == SiteFauna::Presence::None);
            CHECK(CreatureSeed::IsChosen(fauna.giantSeed));
            CHECK_FALSE(plan.Indoors(glm::vec3(fauna.giantAt.x, plan.origin.y + 1.0f, fauna.giantAt.y), 20.0f));
            continue;
        }
        // Every one of a group its kind
        CHECK(CreatureSeed::IsChosen(fauna.SeedOf(0)));
        CHECK(CreatureSeed::Family(fauna.SeedOf(0)) == fauna.family);
        if (fauna.count > 1)
        {
            CHECK(fauna.SeedOf(0) != fauna.SeedOf(1));
        }
        CHECK(fauna.family != ColourFamily::Sand); // not a desert's colours on rocky ground
        if (fauna.presence == SiteFauna::Presence::Passing)
        {
            ++passing;
            CHECK(fauna.lair == SiteFauna::Lair::None);
            continue;
        }
        ++lives;
        switch (fauna.lair)
        {
        case SiteFauna::Lair::Building:
            ++building;
            CHECK(fauna.size != CreatureSize::Big); // a big one does not get through the doors
            CHECK(plan.Indoors(fauna.lairAt + glm::vec3(0.0f, 1.0f, 0.0f)));
            break;
        case SiteFauna::Lair::Cave:
            ++cave;
            CHECK(plan.caves[static_cast<size_t>(fauna.lairCave)].Distance(fauna.lairAt + glm::vec3(0.0f, 1.0f, 0.0f)) < 0.0f);
            break;
        case SiteFauna::Lair::Outside:
            ++outside;
            CHECK_FALSE(plan.Indoors(fauna.lairAt, 5.0f));
            break;
        default:
            FAIL("something living here has no lair");
        }
    }
    INFO(giants << " giants, " << empty << " empty, " << lives << " lived in (" << building << " in buildings, " << cave << " in caves, " << outside << " outside), " << passing << " passed through");
    CHECK(empty >= 6);
    CHECK(lives > passing);
    CHECK(building > 0);
    CHECK(outside > 0);
    CHECK(giants < 20); // now and then, on land

    // On the sea's floor, most of the time a leviathan
    int leviathans = 0;
    for (uint16_t n = 1; n <= 40; ++n)
    {
        const SitePlan sea = SitePlan::Generate(SitePlan::SeedFor(n, SitePlan::SiteKind::Facility), true);
        const SiteFauna fauna = SiteFauna::Plan(sea, "oceanic", 0.5f, sea.seed);
        leviathans += fauna.giant && fauna.giantSwims ? 1 : 0;
    }
    CHECK(leviathans > 20);
}

TEST_CASE("The organism's signs: none where nothing lives, round its lair where something does, plainer the nearer; one rhythm everywhere", "[site][signs]")
{
    // A site something lives at, its lair out on the land
    SitePlan plan;
    SiteFauna fauna;
    for (uint16_t n = 1; n <= 200 && fauna.lair != SiteFauna::Lair::Outside; ++n)
    {
        plan = SitePlan::Generate(SitePlan::SeedFor(n, SitePlan::SiteKind::Facility));
        fauna = SiteFauna::Plan(plan, "rocky", 1.0f, plan.seed);
    }
    REQUIRE(fauna.lair == SiteFauna::Lair::Outside);
    SiteTerrain terrain;
    terrain.Plan(plan, SiteTerrain::Shape::Rolling, false);
    CHECK(Signs::Make(plan.seed, 0.0f, plan, terrain, fauna).empty());
    CHECK(Signs::Make(plan.seed, 1.0f, plan, terrain, SiteFauna{}).empty());
    const std::vector<Signs::Formation> faint = Signs::Make(plan.seed, 0.3f, plan, terrain, fauna);
    const std::vector<Signs::Formation> plain = Signs::Make(plan.seed, 1.0f, plan, terrain, fauna);
    REQUIRE_FALSE(faint.empty());
    REQUIRE_FALSE(plain.empty());
    CHECK(plain.size() >= faint.size());
    CHECK(plain.front().size > faint.front().size);
    // Its knot at the lair, the rest round it
    for (const Signs::Formation& formation : plain)
    {
        CHECK(glm::distance(glm::vec2(formation.at.x, formation.at.z), glm::vec2(fauna.lairAt.x, fauna.lairAt.z)) < 45.0f);
    }
    CHECK_FALSE(Signs::Rock(plain.front(), 1.0f, terrain, plan).indices.empty());
    {
        REQUIRE_FALSE(plan.buildings.empty());
        glm::vec2 lo;
        glm::vec2 hi;
        // Beside what stands of it over the ground
        REQUIRE(SitePlan::StandingFootprint(plan.buildings.front(), 0.0f, lo, hi));
        const glm::vec2 by{lo.x - 5.0f, (lo.y + hi.y) * 0.5f};
        Signs::Formation beside;
        beside.at = {by.x, terrain.GroundHeight(by.x, by.y), by.y};
        beside.size = 16.0f;
        beside.yaw = 0.3f;
        beside.seed = 99u;
        const MeshData grown = Signs::Rock(beside, 1.0f, terrain, plan);
        float highest = -1.0e9f;
        for (const MeshVertex& v : grown.vertices)
        {
            highest = std::max(highest, v.position.y - terrain.GroundHeight(v.position.x, v.position.z));
        }
        CHECK(highest > 2.5f);
    }
    // The rhythm
    float most = 0.0f;
    for (double t = 0.0; t < 47.0; t += 0.05)
    {
        const float pulse = Signs::Pulse(t, 47.0f);
        CHECK(pulse >= 0.0f);
        CHECK(pulse <= 1.0f);
        most = std::max(most, pulse);
    }
    CHECK(most > 0.95f);
    CHECK(Signs::Pulse(12345.6, 47.0f) == Signs::Pulse(12345.6, 47.0f));
}

TEST_CASE("A crater field has craters on the ground anybody walks on, not only far off", "[site][terrain]")
{
    // Over a few sites
    int wild = 0;
    int bowls = 0;
    for (const uint16_t seed : {uint16_t{11}, uint16_t{12}, uint16_t{13}, uint16_t{14}})
    {
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(seed, SitePlan::SiteKind::Facility));
        SiteTerrain terrain;
        terrain.Plan(plan, SiteTerrain::Shape::Cratered, false);
        // Over the wild ground of the site
        for (float z = plan.origin.z - 30.0f; z < plan.origin.z + plan.size + 30.0f; z += 4.0f)
        {
            for (float x = plan.origin.x - 30.0f; x < plan.origin.x + plan.size + 30.0f; x += 4.0f)
            {
                if (!terrain.OnField(x, z) || terrain.Wildness(x, z) < 0.99f)
                {
                    continue;
                }
                ++wild;
                const float here = terrain.Height(x, z);
                float round = 0.0f;
                for (int k = 0; k < 8; ++k)
                {
                    const float angle = static_cast<float>(k) * 0.785398f;
                    round += terrain.Height(x + std::cos(angle) * 5.0f, z + std::sin(angle) * 5.0f) / 8.0f;
                }
                bowls += round - here > 1.0f ? 1 : 0;
            }
        }
    }
    CAPTURE(wild, bowls);
    REQUIRE(wild > 200);
    CHECK(bowls > wild / 40);
}

TEST_CASE("The sea's waves rise and fall with time, higher on the open sea and in a storm, calm in the shallows", "[site][water]")
{
    const Waves sea = Waves::Raised(9.0f, 0.4f, 0.0f, true, 7u);
    const Waves storm = Waves::Raised(9.0f, 0.4f, 1.0f, true, 7u);
    const Waves lake = Waves::Raised(9.0f, 0.4f, 0.0f, false, 7u);
    CHECK(storm.Highest() > sea.Highest() * 1.5f);
    CHECK(lake.Highest() < 0.5f);
    // Even in a storm, short and steep off a coast
    for (int i = 0; i < storm.count; ++i)
    {
        CHECK(storm.waves[static_cast<size_t>(i)].z < 60.0f);
    }
    // Over a minute at one place out at sea, as drawn three metres apart
    float lowest = 1.0e9f;
    float highest = -1.0e9f;
    for (int i = 0; i < 120; ++i)
    {
        const float rise = sea.Rise({30.0f, -12.0f}, static_cast<float>(i) * 0.5f, 50.0f, 3.0f);
        lowest = std::min(lowest, rise);
        highest = std::max(highest, rise);
    }
    CAPTURE(lowest, highest, sea.Highest());
    CHECK(highest - lowest > 1.0f);
    // The rise over a place is the moved water's height there
    const glm::vec2 rest{4.0f, 9.0f};
    const glm::vec3 moved = sea.Moved(rest, 3.0f, 50.0f, 3.0f);
    CHECK(sea.Rise(rest + glm::vec2(moved.x, moved.z), 3.0f, 50.0f, 3.0f) == Catch::Approx(moved.y).margin(0.05f));
    // In water half a metre deep, hardly anything
    CHECK(std::abs(sea.Rise({30.0f, -12.0f}, 3.0f, 0.5f, 3.0f)) < 0.3f);
}

TEST_CASE("Valleys reach out into the land from every site, in reach", "[site][terrain]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{2}, uint16_t{3}, uint16_t{4}})
    {
        INFO("seed " << seed);
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(seed, SitePlan::SiteKind::Facility));
        REQUIRE(plan.valleys.size() >= 2);
        SiteTerrain terrain;
        terrain.Plan(plan, SiteTerrain::Shape::Rolling, false);
        const glm::vec2 middle{plan.origin.x + plan.size * 0.5f, plan.origin.z + plan.size * 0.5f};
        for (const SitePlan::Valley& valley : plan.valleys)
        {
            // Its end well out past the open ground, and everywhere along it in reach
            CHECK(glm::distance(valley.end, middle) > plan.size * 0.5f + SiteSpec::kRoam + 40.0f);
            for (size_t i = 0; i + 1 < valley.line.size(); ++i)
            {
                for (float t = 0.0f; t <= 1.0f; t += 0.1f)
                {
                    const glm::vec2 at = glm::mix(valley.line[i], valley.line[i + 1], t);
                    CHECK(terrain.PastRoam(at.x, at.y) < 0.0f);
                }
            }
            CHECK(terrain.PastRoam(valley.end.x, valley.end.y) < 0.0f);
        }
        // Out there the ground goes on
        int inReach = 0;
        int inBand = 0;
        for (float z = plan.origin.z - 250.0f; z < plan.origin.z + plan.size + 250.0f; z += 5.0f)
        {
            for (float x = plan.origin.x - 250.0f; x < plan.origin.x + plan.size + 250.0f; x += 5.0f)
            {
                const glm::vec2 out = glm::max(glm::abs(glm::vec2(x, z) - middle) - glm::vec2(plan.size * 0.5f), glm::vec2(0.0f));
                inReach += terrain.PastRoam(x, z) < 0.0f && glm::length(out) > SiteSpec::kRoam + 20.0f ? 1 : 0;
                inBand += glm::length(out) <= SiteSpec::kRoam ? 1 : 0;
            }
        }
        CHECK(inReach > 100);
        CHECK(inBand > 0);
    }
}

TEST_CASE("Everything scattered on the ground reaches down to its foot: nothing stands on air", "[site][scatter]")
{
    // Each kind's shapes are about a metre, their foot at nought
    for (int k = 0; k < static_cast<int>(SiteScatter::Kind::Count); ++k)
    {
        for (int variant = 0; variant < SiteScatter::kVariants; ++variant)
        {
            for (const uint32_t seed : {3u, 77u, 1234u})
            {
                const MeshData mesh = SiteScatter::Shape(static_cast<SiteScatter::Kind>(k), variant, seed);
                if (mesh.vertices.empty())
                {
                    continue;
                }
                float lowest = 1.0e9f;
                for (const MeshVertex& vertex : mesh.vertices)
                {
                    lowest = std::min(lowest, vertex.position.y);
                }
                CAPTURE(k, variant, seed);
                CHECK(lowest <= 0.01f);
            }
        }
    }
}

TEST_CASE("Now and then two of a site's buildings are joined under the ground, by a passage that fits", "[site]")
{
    int joined = 0;
    int sites = 0;
    for (uint16_t seed = 1; seed <= 120; ++seed)
    {
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(seed, SitePlan::SiteKind::Facility));
        ++sites;
        for (const SitePlan::Tunnel& tunnel : plan.tunnels)
        {
            INFO("seed " << seed);
            ++joined;
            REQUIRE(tunnel.from >= 0);
            REQUIRE(tunnel.to >= 0);
            REQUIRE(tunnel.cells.size() >= 2);
            const glm::vec2 origin{plan.origin.x, plan.origin.z};
            const auto local = [&](const FacilityLayout& building, glm::ivec2 cell)
            { return cell - glm::ivec2(glm::round((glm::vec2(building.origin.x, building.origin.z) - origin) / FacilityLayout::kCell)); };
            // Each end beside its building's doorway down there
            for (const auto& [index, end] : {std::pair{tunnel.from, tunnel.cells.front()}, std::pair{tunnel.to, tunnel.cells.back()}})
            {
                const FacilityLayout& building = plan.buildings[static_cast<size_t>(index)];
                REQUIRE(building.ground >= 1);
                REQUIRE(building.tunnels.size() == 1);
                const glm::ivec2 door = local(building, end) - building.tunnels.front().cell;
                CHECK(std::abs(door.x) + std::abs(door.y) == 1);
                CHECK(tunnel.floor == Catch::Approx(building.GroundLevel() - FacilityLayout::kStorey));
            }
            for (size_t i = 1; i < tunnel.cells.size(); ++i)
            {
                const glm::ivec2 step = tunnel.cells[i] - tunnel.cells[i - 1];
                CHECK(std::abs(step.x) + std::abs(step.y) == 1);
            }
            // Under no building, anywhere along it
            for (const glm::ivec2 cell : tunnel.cells)
            {
                for (const FacilityLayout& building : plan.buildings)
                {
                    const glm::ivec2 at = local(building, cell);
                    CHECK(building.Height(at.x, at.y) == 0);
                }
            }
            // The ground over it levelled
            const glm::vec2 middle = origin + (glm::vec2(tunnel.cells[tunnel.cells.size() / 2]) + glm::vec2(0.5f)) * FacilityLayout::kCell;
            CHECK(plan.InBuilding(middle, 0.0f));
        }
    }
    // Sometimes, not often
    CHECK(joined > 0);
    CHECK(joined < sites / 2);
}

TEST_CASE("A storm comes as a front, seen before it is here, the same for everyone", "[site][weather]")
{
    for (const uint32_t seed : {1u, 77u, 4096u})
    {
        INFO("seed " << seed);
        double clock = 0.0;
        for (int n = 0; n < 6; ++n)
        {
            const double here = Weather::NextFront(seed, clock);
            REQUIRE(here > clock);
            // On its way: counted down to, with nothing of it yet
            const Weather::Front before = Weather::FrontAt(seed, here - 60.0);
            CHECK(before.due <= 60.01f);
            CHECK(Weather::FrontAt(seed, here + 10.0).strength > 0.95f);
            CHECK(Weather::FrontAt(seed, here + 10.0).due < 0.0f);
            CHECK(before.strength == 0.0f);
            float last = Weather::FrontAt(seed, here - 30.0).strength;
            for (double t = here - 29.5; t < here + 300.0; t += 0.5)
            {
                const float now = Weather::FrontAt(seed, t).strength;
                CHECK(std::abs(now - last) < 0.12f);
                last = now;
            }
            clock = here + 1.0;
        }
    }
}

TEST_CASE("Weather crosses the land on the wind, seen before it is here", "[site][weather]")
{
    const glm::vec3 middle{40.0f, 3.0f, -20.0f};
    const glm::vec2 way = glm::normalize(glm::vec2(0.6f, -0.8f));
    const auto ahead = [&](float metres) { return middle + glm::vec3(way.x, 0.0f, way.y) * metres; };
    const auto showers = [](double clock) { return Weather::ShowerAt(77u, clock); };
    WeatherField field;
    CHECK(field.At(middle) == 0.0f);
    int coming = 0;
    for (double clock = 0.0; clock < 4.0 * 3600.0; clock += 7.3)
    {
        INFO("at " << clock);
        field.Lay(middle, way, clock, showers);
        for (const float metres : {-2400.0f, -300.0f, 0.0f, 260.0f})
        {
            // Over a point now what is over the middle sooner or later, to within a cell of it
            const double then = WeatherField::ClockAt(ahead(metres), middle, way, clock);
            CHECK(std::abs(then - (clock - metres / WeatherField::kSpeed)) < 0.01);
            float least = 10.0f;
            float most = 0.0f;
            for (double t = then - 5.0; t <= then + 5.0; t += 0.5)
            {
                least = std::min(least, showers(t));
                most = std::max(most, showers(t));
            }
            const float here = field.At(ahead(metres));
            CHECK(here >= least - 0.02f);
            CHECK(here <= most + 0.02f);
        }
        const float now = field.At(middle);
        if (now < 0.01f && field.At(ahead(-1600.0f)) > 0.3f)
        {
            ++coming;
            CHECK(field.Coming(middle, 150.0f) > 0.0f);
            CHECK(field.Uneven(now));
            CHECK(field.Drawn(Weather::Kind::Dust, now).on);
            CHECK(field.Through(middle, ahead(-3000.0f), Weather::Kind::Dust, now) < 0.2f);
            CHECK(field.Through(middle, middle + glm::vec3(0.0f, 5.0f, 0.0f), Weather::Kind::Dust, now) > 0.9f);
        }
    }
    CHECK(coming > 5);
    // The same all over, with nothing of it standing apart
    field.Lay(middle, way, 100.0, [](double) { return 0.6f; });
    CHECK_FALSE(field.Uneven(0.6f));
    CHECK_FALSE(field.Drawn(Weather::Kind::Snow, 0.6f).on);
}

TEST_CASE("What falls stays where it is in the world as the eye moves through it", "[site][weather]")
{
    for (const Weather::Kind kind : {Weather::Kind::Snow, Weather::Kind::Dust, Weather::Kind::Rain, Weather::Kind::Ash})
    {
        INFO("kind " << static_cast<int>(kind));
        const auto open = [](const glm::vec3&, float) { return false; };
        // A slope
        const auto land = [](const glm::vec3& at, float& surface)
        {
            surface = at.x * 0.1f;
            return true;
        };
        Weather still;
        Weather walking;
        still.SetGround(land);
        walking.SetGround(land);
        glm::vec3 eye{0.0f, 1.7f, 0.0f};
        for (int i = 0; i < 90; ++i)
        {
            still.Update(glm::vec3(0.0f, 1.7f, 0.0f), 0.0f, 1.0f / 60.0f, kind, 1.0f, glm::vec3(0.5f), glm::vec3(1.0f, 0.0f, 0.0f), {}, 1.0f, open);
            walking.Update(eye, eye.x * 0.1f, 1.0f / 60.0f, kind, 1.0f, glm::vec3(0.5f), glm::vec3(1.0f, 0.0f, 0.0f), {}, 1.0f, open);
            eye.x += 0.01f;
            eye.y = eye.x * 0.1f + 1.7f;
        }
        const std::vector<Sprite>& a = still.Sprites();
        const std::vector<Sprite>& b = walking.Sprites();
        REQUIRE(a.size() > 200);
        // Most of what one sees the other sees, in the same place
        int same = 0;
        for (size_t i = 0; i < a.size(); i += 7)
        {
            for (const Sprite& other : b)
            {
                if (glm::distance(a[i].at, other.at) < 0.02f)
                {
                    ++same;
                    break;
                }
            }
        }
        CHECK(same > static_cast<int>(a.size() / 7) * 6 / 10);
        for (const Sprite& sprite : a)
        {
            REQUIRE(std::isfinite(sprite.at.x + sprite.at.y + sprite.at.z + sprite.alpha));
        }
    }
}

TEST_CASE("A ravine is clear of what is built, walked out of at its ends, and crossed on rock", "[site][ravine]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    int found = 0;
    for (const uint16_t seed : {uint16_t{6}, uint16_t{9}, uint16_t{14}})
    {
        INFO("seed " << seed);
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        SiteMap site;
        SiteMap::Look look;
        look.biome = "barren";
        look.terrain = SiteTerrain::Shape::Canyons;
        look.temperature = 5.0f;
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        const SiteTerrain::Ravine& ravine = site.Terrain().GetRavine();
        if (ravine.spans.empty())
        {
            site.Clear(scene, physics, nullptr);
            continue;
        }
        ++found;
        const auto ground = [&](const glm::vec2& p) { return site.Terrain().Height(p.x, p.y); };
        float deepest = 0.0f;
        for (size_t i = 0; i < ravine.line.size(); ++i)
        {
            CHECK_FALSE(site.Plan().InBuilding(ravine.line[i], ravine.half[i]));
            deepest = std::max(deepest, ravine.depth[i]);
            if (i > 0)
            {
                const float run = glm::distance(ravine.line[i], ravine.line[i - 1]);
                INFO("at " << i << " of " << ravine.line.size());
                CHECK(std::abs(ground(ravine.line[i]) - ground(ravine.line[i - 1])) < run * 1.0f + 0.3f);
            }
        }
        CHECK(deepest > 6.0f);
        float highest = 0.0f;
        for (size_t k = 0; k < ravine.spans.size(); ++k)
        {
            // Faced outwards: from its own middle line, every face looks away
            const MeshData rock = site.Terrain().SpanMesh(k, glm::vec3(0.4f), glm::vec3(0.4f), nullptr);
            constexpr size_t kRound = SiteTerrain::kSpanRound;
            size_t inward = 0;
            for (size_t i = 0; i + 2 < rock.indices.size(); i += 3)
            {
                const glm::vec3 a = rock.vertices[rock.indices[i]].position;
                const glm::vec3 b = rock.vertices[rock.indices[i + 1]].position;
                const glm::vec3 c = rock.vertices[rock.indices[i + 2]].position;
                const size_t ring = rock.indices[i] / kRound * kRound;
                glm::vec3 middle{0.0f};
                for (size_t r = 0; r < kRound; ++r)
                {
                    middle += rock.vertices[ring + r].position / static_cast<float>(kRound);
                }
                inward += glm::dot(glm::cross(b - a, c - a), a - middle) < 0.0f ? 1 : 0;
            }
            CHECK(inward * 3 < rock.indices.size() / 20);
        }
        for (const SiteTerrain::Span& span : ravine.spans)
        {
            // Stone to stand on all the way over, no step in it too tall, and air under
            const float from = ground(span.a);
            const float to = ground(span.b);
            float last = from;
            for (int k = 0; k <= 24; ++k)
            {
                const float t = static_cast<float>(k) / 24.0f;
                const glm::vec2 p = glm::mix(span.a, span.b, t);
                const float level = glm::mix(from, to, t);
                const RayHit hit = physics.RayCastStatic({p.x, level + 3.0f, p.y}, {0.0f, -1.0f, 0.0f}, 20.0f);
                INFO("across " << t << " at " << p.x << " " << p.y);
                REQUIRE(hit);
                CHECK(std::abs(hit.position.y - level) < 1.6f);
                CHECK(std::abs(hit.position.y - last) < 0.9f);
                last = hit.position.y;
            }
            const glm::vec2 middle = (span.a + span.b) * 0.5f;
            CHECK(last - ground(middle) > 1.2f);
            highest = std::max(highest, last - ground(middle));
        }
        CHECK(highest > 3.0f);
        site.Clear(scene, physics, nullptr);
    }
    CHECK(found >= 1);
}

TEST_CASE("A sinkhole is open to the sky, a fall that does no harm, on to a heap that leads into its cave", "[site][sinkhole]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    int found = 0;
    for (uint16_t base = 1; base <= 160 && found < 2; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan plan = SitePlan::Generate(seed);
        if (std::none_of(plan.caves.begin(), plan.caves.end(), [](const SitePlan::Cave& cave) { return cave.sink.w > 0.0f; }))
        {
            continue;
        }
        INFO("seed " << seed);
        ++found;
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        SiteMap site;
        site.Build(seed, scene, meshes, physics, nullptr);
        for (const SitePlan::Cave& cave : site.Plan().caves)
        {
            if (cave.sink.w <= 0.0f)
            {
                continue;
            }
            const glm::vec2 at{cave.sink.x, cave.sink.z};
            CHECK_FALSE(site.Plan().InBuilding(at, cave.sink.w + 1.0f));
            const float above = site.Terrain().Height(at.x, at.y);
            const RayHit hit = physics.RayCastStatic({at.x, above + 6.0f, at.y}, {0.0f, -1.0f, 0.0f}, 40.0f);
            REQUIRE(hit);
            INFO("cave sink " << cave.sink.x << " " << cave.sink.y << " " << cave.sink.z << ", ground " << above << ", hit " << hit.position.y << " facing " << hit.normal.y << ", water "
                              << site.Terrain().WaterLevel());
            // Under the 4.6 m that would hurt
            CHECK(above - hit.position.y > 3.0f);
            CHECK(above - hit.position.y < 4.75f);
            // Off the heap, some way on, into the cave
            int ways = 0;
            for (int k = 0; k < 24; ++k)
            {
                const float angle = static_cast<float>(k) / 24.0f * 6.2831853f;
                const glm::vec2 way{std::cos(angle), std::sin(angle)};
                bool open = true;
                for (float r = 0.0f; r <= cave.sink.w + 2.0f && open; r += 0.5f)
                {
                    const glm::vec2 p = at + way * r;
                    open = cave.Distance({p.x, cave.HeapAt(p.x, p.y) + 1.3f, p.y}) < -0.2f;
                }
                ways += open ? 1 : 0;
            }
            CHECK(ways >= 1);
        }
        site.Clear(scene, physics, nullptr);
    }
    CHECK(found >= 1);
}

TEST_CASE("A building is broken into a cave (a mine's always): an adit into passages and chambers, open, under nothing built, indoors", "[site]")
{
    int caves = 0;
    int carts = 0;
    int flooded = 0;
    for (uint16_t base = 1; base <= 120 && (caves < 4 || flooded == 0); ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan plan = SitePlan::Generate(seed);
        for (const SitePlan::Cave& cave : plan.caves)
        {
            INFO("seed " << seed);
            ++caves;
            REQUIRE(cave.building >= 0);
            const FacilityLayout& building = plan.buildings[static_cast<size_t>(cave.building)];
            // A mine's dug, and lit all along
            const CaveWorks works = CaveWorks::Of(cave);
            CHECK((plan.type != SitePlan::FacilityType::Mining || cave.worked > 4));
            CHECK((cave.worked > 0) == !works.lamps.empty());
            for (const CaveWorks::Set& set : works.sets)
            {
                CHECK(cave.Distance(set.at + glm::vec3(0.0f, 1.2f, 0.0f)) < 0.0f);
                CHECK(set.wide > 0.8f);
                CHECK(set.high > 0.85f);
            }
            for (const CaveWorks::Lamp& lamp : works.lamps)
            {
                CHECK(cave.Distance(lamp.at) < 0.0f);
            }
            // Its carts stand clear of the rock, with room to walk by
            carts += static_cast<int>(works.carts.size());
            for (const CaveWorks::Cart& cart : works.carts)
            {
                const glm::vec3 side = glm::normalize(glm::vec3(cart.way.z, 0.0f, -cart.way.x));
                for (const float end : {-0.7f, 0.0f, 0.7f})
                {
                    CHECK(cave.Distance(cart.at + cart.way * end + glm::vec3(0.0f, 0.7f, 0.0f)) < 0.0f);
                }
                const glm::vec3 walk = side * (CaveWorks::kCartWide + 0.8f) + glm::vec3(0.0f, 0.9f, 0.0f);
                CHECK((cave.Distance(cart.at + walk) < 0.0f || cave.Distance(cart.at - side * (CaveWorks::kCartWide + 0.8f) + glm::vec3(0.0f, 0.9f, 0.0f)) < 0.0f));
            }
            CHECK_FALSE(building.caves.empty());
            CHECK(cave.passages.size() >= 4);
            for (const SitePlan::Cave::Passage& passage : cave.passages)
            {
                // The hole its roof fell in by: what fell lies in the foot of it
                if (cave.sink.w > 0.0f && &passage == &cave.passages[static_cast<size_t>(cave.opening.front())])
                {
                    continue;
                }
                glm::vec3 middle = (passage.a + passage.b) * 0.5f;
                // Beside it, room to get by over the heap
                if (cave.sink.w > 0.0f)
                {
                    middle.y = std::max(middle.y, cave.HeapAt(middle.x, middle.z) + 0.5f);
                }
                INFO("passage " << (&passage - cave.passages.data()) << " of " << cave.passages.size() << " at " << middle.x << " " << middle.y << " " << middle.z << ", "
                                << passage.radius << " wide; the hole at " << cave.sink.x << " " << cave.sink.y << " " << cave.sink.z << ", " << cave.sink.w << " wide");
                CHECK(cave.Distance(middle) < 0.0f);
                CHECK(plan.Indoors(middle));
            }
            CHECK(plan.Indoors(cave.mouth + cave.out * (cave.adit * 0.5f) + glm::vec3(0.0f, 1.0f, 0.0f)));
            // Flooded, now and then
            if (cave.water > cave.bottom)
            {
                ++flooded;
                CHECK(cave.water < cave.mouth.y - 0.5f);
            }
            // Nowhere near under another building, nor back into its own
            for (const FacilityLayout& other : plan.buildings)
            {
                glm::vec2 min;
                glm::vec2 max;
                SitePlan::Footprint(other, 0.0f, min, max);
                for (const SitePlan::Cave::Passage& passage : cave.passages)
                {
                    for (const glm::vec3& end : {passage.a, passage.b})
                    {
                        // Far enough under its lowest floor, a passage may go under it
                        CHECK_FALSE((end.x > min.x && end.x < max.x && end.z > min.y && end.z < max.y && end.y + passage.radius > other.origin.y - 1.0f));
                    }
                }
            }
        }
    }
    CHECK(caves >= 2);
    CHECK(flooded >= 1);
    CHECK(carts > 0);
}

TEST_CASE("Other buildings are joined to a cave now and then, each by an adit of its own and a way open all along into it", "[site]")
{
    int joins = 0;
    for (uint16_t base = 1; base <= 200 && joins < 4; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan plan = SitePlan::Generate(seed);
        for (const SitePlan::Cave& cave : plan.caves)
        {
            for (const SitePlan::Cave::Adit& adit : cave.joins)
            {
                INFO("seed " << seed << " building " << adit.building);
                ++joins;
                REQUIRE(adit.building >= 0);
                REQUIRE(adit.building != cave.building);
                const FacilityLayout& building = plan.buildings[static_cast<size_t>(adit.building)];
                CHECK_FALSE(building.caves.empty());
                CHECK(building.ground >= 2);
                // Its adit open, and on from its end to the cave
                for (float a = 0.3f; a < adit.length; a += 0.5f)
                {
                    const glm::vec3 at = adit.mouth + adit.out * a + glm::vec3(0.0f, 1.2f, 0.0f);
                    CHECK(cave.Distance(at) < 0.0f);
                    CHECK(plan.Indoors(at));
                }
            }
            // Every passage open along its middle, a metre over its floor
            for (const SitePlan::Cave::Passage& passage : cave.passages)
            {
                // The hole its roof fell in by: what fell lies in the foot of it
                if (cave.sink.w > 0.0f && &passage == &cave.passages[static_cast<size_t>(cave.opening.front())])
                {
                    continue;
                }
                for (float t = 0.0f; t <= 1.0f; t += 0.1f)
                {
                    const glm::vec3 middle = passage.a + (passage.b - passage.a) * t;
                    const float foot = std::max(middle.y - passage.radius * 0.55f, cave.sink.w > 0.0f ? cave.HeapAt(middle.x, middle.z) : -1.0e6f);
                    INFO("seed " << seed << ", at " << middle.x << " " << middle.y << " " << middle.z << ", foot " << foot << ", radius " << passage.radius);
                    CHECK(cave.Distance({middle.x, foot + 1.0f, middle.z}) < 0.0f);
                }
            }
        }
    }
    CHECK(joins >= 2);
}

TEST_CASE("What lies in a cave lies on its floor", "[site]")
{
    int checked = 0;
    for (uint16_t base = 1; base <= 120 && checked < 6; ++base)
    {
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(base, SitePlan::SiteKind::Facility));
        for (const SitePlan::Cave& cave : plan.caves)
        {
            for (const glm::vec4& chamber : cave.chambers)
            {
                // Not one with a passage or another chamber going on down out of the bottom of it
                const float low = chamber.y - chamber.w * 0.45f;
                const bool over = std::any_of(cave.chambers.begin(), cave.chambers.end(), [&](const glm::vec4& other)
                                              { return glm::distance(glm::vec2(other.x, other.z), glm::vec2(chamber.x, chamber.z)) < other.w && other.y - other.w * 0.45f < low - 0.3f; });
                if (over || std::any_of(cave.passages.begin(), cave.passages.end(), [&](const SitePlan::Cave::Passage& p) {
                        bool under = false;
                        for (float t = 0.0f; t <= 1.0f; t += 0.05f)
                        {
                            const glm::vec3 on = glm::mix(p.a, p.b, t);
                            under = under || (glm::distance(glm::vec2(on.x, on.z), glm::vec2(chamber.x, chamber.z)) < p.radius + 1.0f && on.y - p.radius * 0.55f < low - 0.3f);
                        }
                        return under;
                    }))
                {
                    continue;
                }
                ++checked;
                const glm::vec3 middle{chamber.x, chamber.y - chamber.w * 0.45f, chamber.z};
                const float floor = cave.FloorUnder(middle);
                INFO("seed " << plan.seed << ", chamber at " << middle.x << " " << middle.y << " " << middle.z << ", its floor " << floor << ", sink " << cave.sink.w);
                // Just over it open, just under it rock
                CHECK(cave.Distance({middle.x, floor + 0.03f, middle.z}) < 0.0f);
                CHECK(cave.Distance({middle.x, floor - 0.03f, middle.z}) > 0.0f);
                // Flat there
                CHECK(std::abs(floor - middle.y) < 0.12f);
            }
        }
    }
    CHECK(checked >= 6);
}

TEST_CASE("A site on the sea's floor: sealed buildings come into by a moon pool, nothing standing about that would not be under the sea; only a wreck broken open", "[site][seabed]")
{
    for (uint16_t base = 1; base <= 12; ++base)
    {
        for (const SitePlan::SiteKind kind : {SitePlan::SiteKind::Facility, SitePlan::SiteKind::Station, SitePlan::SiteKind::Wreck})
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            INFO("seed " << seed);
            const SitePlan plan = SitePlan::Generate(seed, true);
            CHECK(plan.submerged);
            REQUIRE_FALSE(plan.buildings.empty());
            for (const FacilityLayout& building : plan.buildings)
            {
                CHECK(building.exits.size() <= 2); // A lockout -- and a way out for a tube
                CHECK(building.ground == 0);
                // Half fallen in only where it was left long ago or burnt
                CHECK((!building.ruin.Has() || building.condition == FacilityLayout::Condition::Abandoned ||
                       building.condition == FacilityLayout::Condition::Burnt));
                CHECK(building.caves.empty());
                CHECK(building.tunnels.empty());
                REQUIRE(building.entranceRoom >= 0);
                // Come into by one way or the other, never both
                CHECK(building.HasMoonPool() != !building.exits.empty());
                if (!building.HasMoonPool())
                {
                    continue;
                }
                // Its moon pool in a room reached from where everybody comes in
                CHECK(building.At(0, building.moonPool.x, building.moonPool.y) == FacilityLayout::Cell::Room);
                CHECK(building.Reachable(true)[building.Index(0, building.moonPool.x, building.moonPool.y)]);
            }
            CHECK(plan.caves.empty());
            CHECK(plan.tunnels.empty());
            CHECK(plan.signposts.empty());
            CHECK(plan.paths.empty());
            for (const SitePlan::Lamp& lamp : plan.lamps)
            {
                CHECK(lamp.kind == SitePlan::LampKind::Flood);
            }
            using Kind = SitePlan::BlockKind;
            for (size_t i = 0; i < plan.blocks.size(); ++i)
            {
                const Kind k = plan.blocks[i].kind;
                CHECK(k != Kind::SolarArray);
                CHECK(k != Kind::Dish);
                CHECK(k != Kind::Fence);
                CHECK(k != Kind::FlareStack);
                CHECK(k != Kind::Gantry);
                CHECK(k != Kind::Headframe);
                CHECK(k != Kind::WeatherStation);
                CHECK(k != Kind::Mast);
            }
        }
    }
    // Its own rooms, furnished as such
    int suits = 0;
    int chambers = 0;
    int tanks = 0;
    int lockers = 0;
    for (uint16_t base = 1; base <= 12; ++base)
    {
        for (const FacilityLayout& building : SitePlan::Generate(SitePlan::SeedFor(base, SitePlan::SiteKind::Facility), true).buildings)
        {
            CHECK(building.outside.subsea);
            for (const FacilityLayout::Room& room : building.rooms)
            {
                lockers += room.purpose == FacilityLayout::Purpose::DiveLocker ? 1 : 0;
            }
            for (const FacilityLayout::Fitted& fitted : building.fittings)
            {
                suits += fitted.kind == FacilityLayout::Fitting::SuitRack ? 1 : 0;
                chambers += fitted.kind == FacilityLayout::Fitting::Chamber ? 1 : 0;
                tanks += fitted.kind == FacilityLayout::Fitting::Tank ? 1 : 0;
            }
        }
    }
    CAPTURE(lockers, suits, chambers, tanks);
    CHECK(suits >= lockers);
    CHECK(chambers > 0);
    CHECK(tanks > 0);
}

TEST_CASE("A site made after many others is the same as one made first", "[site][again]")
{
    using Kind = SitePlan::SiteKind;
    struct Made
    {
        PhysicsWorld physics;
        Scene scene;
        MeshLibrary meshes;
        LevelLights lights;
        SiteMap site;
        Made()
        {
            PhysicsWorld::Settings settings;
            settings.workerThreads = 2;
            REQUIRE(physics.Init(settings));
            meshes.SetHeadless(true);
        }
        void Build(uint16_t seed, const char* biome, SiteTerrain::Shape shape, SiteTerrain::Water water, SiteMap::Look::Liquid liquid)
        {
            SiteMap::Look look;
            look.biome = biome;
            look.terrain = shape;
            look.water = water;
            look.liquid = liquid;
            site.SetLook(look);
            site.Build(seed, scene, meshes, physics, &lights);
            for (int i = 0; i < 40; ++i)
            {
                site.UpdateCover(scene, meshes, site.Plan().rampFoot.position, 1.0f);
            }
        }
        // Every piece drawn: its name, its size and where
        std::multiset<std::string> Pieces()
        {
            std::multiset<std::string> out;
            scene.ForEachMeshRenderer([&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
            {
                const Mesh* mesh = meshes.Get(renderer.mesh);
                char line[256];
                std::snprintf(line, sizeof(line), "%s %u %u %.1f %.1f %.1f", scene.Name(entity).c_str(), mesh != nullptr ? mesh->vertexCount : 0u, mesh != nullptr ? mesh->indexCount : 0u,
                              transform.position.x + (mesh != nullptr ? mesh->bounds.max.x : 0.0f), transform.position.y + (mesh != nullptr ? mesh->bounds.max.y : 0.0f),
                              transform.position.z + (mesh != nullptr ? mesh->bounds.max.z : 0.0f));
                CHECK((mesh != nullptr && mesh->vertexCount > 0));
                // Grass comes in as it is made
                if (const std::string name = scene.Name(entity); name.find("grass") == std::string::npos && name.find("blade") == std::string::npos && name.find("flower") == std::string::npos && name.find("bloom") == std::string::npos)
                {
                    out.insert(line);
                }
            });
            return out;
        }
    };
    const auto last = [](Made& made)
    { made.Build(SitePlan::SeedFor(12, Kind::Facility), "temperate", SiteTerrain::Shape::Rolling, SiteTerrain::Water::None, SiteMap::Look::Liquid::Water); };
    Made first;
    last(first);
    Made after;
    after.Build(SitePlan::SeedFor(3, Kind::Station), "frozen", SiteTerrain::Shape::Flat, SiteTerrain::Water::Lakes, SiteMap::Look::Liquid::Ice);
    after.Build(SitePlan::SeedFor(5, Kind::Hulk), "barren", SiteTerrain::Shape::Flat, SiteTerrain::Water::None, SiteMap::Look::Liquid::Water);
    after.Build(SitePlan::SeedFor(9, Kind::Survey), "temperate", SiteTerrain::Shape::Mountainous, SiteTerrain::Water::Coast, SiteMap::Look::Liquid::Water);
    after.Build(SitePlan::SeedFor(12, Kind::Facility), "frozen", SiteTerrain::Shape::Rolling, SiteTerrain::Water::None, SiteMap::Look::Liquid::Water);
    after.Build(SitePlan::SeedFor(7, Kind::Drifter), "barren", SiteTerrain::Shape::Flat, SiteTerrain::Water::None, SiteMap::Look::Liquid::Water);
    last(after);
    const std::multiset<std::string> alone = first.Pieces();
    const std::multiset<std::string> chained = after.Pieces();
    std::vector<std::string> gone;
    std::vector<std::string> left;
    std::set_difference(alone.begin(), alone.end(), chained.begin(), chained.end(), std::back_inserter(gone));
    std::set_difference(chained.begin(), chained.end(), alone.begin(), alone.end(), std::back_inserter(left));
    for (size_t i = 0; i < std::min<size_t>(gone.size(), 12); ++i)
    {
        UNSCOPED_INFO("gone: " << gone[i]);
    }
    for (size_t i = 0; i < std::min<size_t>(left.size(), 12); ++i)
    {
        UNSCOPED_INFO("left over: " << left[i]);
    }
    CHECK(gone.size() + left.size() == 0);
    CHECK(first.lights.Count() == after.lights.Count());
}

TEST_CASE("On the sea's floor: dry inside its buildings, the sea round and under them, and up into each moon pool", "[site][seabed]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "oceanic";
    look.liquid = SiteMap::Look::Liquid::Water;
    look.water = SiteTerrain::Water::Seabed;
    site.SetLook(look);
    site.Build(25, scene, meshes, physics, nullptr);
    const SiteTerrain& terrain = site.Terrain();
    REQUIRE(terrain.Submerged());
    REQUIRE(site.Plan().submerged);
    // The pad standing in the sea, its deck well over the waves
    CHECK(site.Plan().ShuttleBase().y > terrain.WaterLevel() + 0.3f);
    CHECK(site.Plan().ShuttleBase().y > terrain.WaterLevel() + 4.5f);
    CHECK(site.Plan().ShuttleBase().y < terrain.WaterLevel() + 8.0f);
    int padLadders = 0;
    for (const Ladder& ladder : site.Ladders())
    {
        const bool fromWater = ladder.foot.y < terrain.WaterLevel() - 1.0f;
        const bool toDeck = std::abs(ladder.foot.y + ladder.height - site.Plan().ShuttleBase().y) < 0.05f;
        padLadders += fromWater && toDeck ? 1 : 0;
    }
    CHECK(padLadders == 3);
    for (const FacilityLayout& building : site.Plan().buildings)
    {
        // Come into by a lockout instead
        if (!building.HasMoonPool())
        {
            CHECK(!building.exits.empty());
            continue;
        }
        float surface = 0.0f;
        bool standing = false;
        // Every building well under the sea, its roof too
        CHECK(building.origin.y + static_cast<float>(building.floors) * FacilityLayout::kStorey < terrain.WaterLevel() - 2.0f);
        // In its rooms, dry
        const FacilityLayout::Room& room = building.rooms[static_cast<size_t>(building.entranceRoom)];
        for (int z = room.min.y; z <= room.max.y; ++z)
        {
            for (int x = room.min.x; x <= room.max.x; ++x)
            {
                if (glm::ivec2(x, z) == building.moonPool)
                {
                    continue;
                }
                const glm::vec3 at = FacilityMap::ToWorld(building, 0, glm::vec2(x, z) + glm::vec2(0.5f)) + glm::vec3(0.0f, 1.0f, 0.0f);
                CHECK(site.WaterAt(at, surface) <= 0.0f);
                CHECK(site.Sealed(at));
            }
        }
        // In its pool, the sea standing a little under the floor, deep
        const glm::vec3 pool = FacilityMap::ToWorld(building, 0, glm::vec2(building.moonPool) + glm::vec2(0.5f));
        CHECK(site.WaterAt(pool + glm::vec3(0.0f, -0.6f, 0.0f), surface, &standing) > 2.0f);
        CHECK(standing);
        CHECK(surface == Catch::Approx(building.origin.y - FacilityMap::kPoolWater).margin(0.01f));
        CHECK(site.WaterAt(pool - glm::vec3(0.0f, 2.0f, 0.0f), surface) > 2.0f);
        CHECK(surface == Catch::Approx(building.origin.y - FacilityMap::kPoolWater).margin(0.01f));
        // Under it beside the pool, and out round it
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 0.0f, min, max);
        const glm::vec3 under{pool.x + 1.6f, building.origin.y - 1.2f, pool.z};
        CHECK(site.WaterAt(under, surface) > 0.0f);
        CHECK(surface == Catch::Approx(terrain.WaterLevel()));
        const glm::vec3 outside{min.x - 3.0f, building.origin.y + 1.0f, (min.y + max.y) * 0.5f};
        CHECK(site.WaterAt(outside, surface) > 0.0f);
        CHECK_FALSE(site.Sealed(outside));
    }
}

TEST_CASE("Every airlock on a site of several buildings has its own two doors, each the other's partner", "[site][doors]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "barren";
    look.airless = true; // Where the ways out are airlocks
    int checked = 0;
    for (uint16_t seed = 1; seed <= 8; ++seed)
    {
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        const WorldObjects::Placements& placements = site.Placements();
        for (const SiteMap::Lockout& airlock : site.Airlocks())
        {
            REQUIRE(airlock.inner < placements.doors.size());
            REQUIRE(airlock.outer < placements.doors.size());
            CHECK(placements.doors[airlock.inner].partner == static_cast<int>(airlock.outer));
            CHECK(placements.doors[airlock.outer].partner == static_cast<int>(airlock.inner));
            ++checked;
        }
        // Every door with a partner is that partner's
        for (size_t i = 0; i < placements.doors.size(); ++i)
        {
            const int partner = placements.doors[i].partner;
            if (partner >= 0)
            {
                REQUIRE(static_cast<size_t>(partner) < placements.doors.size());
                CHECK(placements.doors[static_cast<size_t>(partner)].partner == static_cast<int>(i));
            }
        }
    }
    CHECK(checked > 4);
}

TEST_CASE("A lockout on the sea's floor: its vestibule as full of the sea as its doors have it, dry when drained", "[site][seabed]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "oceanic";
    look.liquid = SiteMap::Look::Liquid::Water;
    look.water = SiteTerrain::Water::Seabed;
    // The first site with a lockout
    bool found = false;
    for (uint16_t seed = 1; seed <= 30 && !found; ++seed)
    {
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        found = !site.Lockouts().empty();
    }
    REQUIRE(found);
    const SiteMap::Lockout lockout = site.Lockouts().front();
    // Its doors the airlock's two, each the other's partner
    const WorldObjects::Placements& placements = site.Placements();
    REQUIRE(lockout.inner < placements.doors.size());
    REQUIRE(lockout.outer < placements.doors.size());
    CHECK(placements.doors[lockout.inner].partner == static_cast<int>(lockout.outer));
    CHECK(placements.doors[lockout.outer].partner == static_cast<int>(lockout.inner));
    const glm::vec3 middle = (lockout.min + lockout.max) * 0.5f;
    float surface = 0.0f;
    bool standing = false;
    // Full, as it starts
    CHECK(site.WaterAt(middle, surface, &standing) > 1.5f);
    CHECK(standing);
    CHECK(surface == Catch::Approx(lockout.max.y).margin(0.01f));
    // Half drained, the water half way up it
    site.SetLockoutLevel(0, 0.5f);
    CHECK(site.WaterAt(middle, surface) > 0.0f);
    CHECK(surface == Catch::Approx((lockout.min.y + lockout.max.y) * 0.5f).margin(0.01f));
    // Drained: dry
    site.SetLockoutLevel(0, 0.0f);
    CHECK(site.WaterAt(middle, surface) <= 0.0f);
}

TEST_CASE("A building on the sea's floor that has lost its air: the sea up through its moon pool over its lowest floor, the sea's under it", "[site][seabed][flood]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "oceanic";
    look.liquid = SiteMap::Look::Liquid::Water;
    look.water = SiteTerrain::Water::Seabed;
    look.flood = true;
    look.floodLevel = 1.0f;
    site.SetLook(look);
    site.Build(25, scene, meshes, physics, nullptr);
    const FacilityLayout& building = site.Plan().buildings.front();
    REQUIRE(building.HasMoonPool());
    REQUIRE(building.flooded == 0);
    float surface = 0.0f;
    bool standing = false;
    const FacilityLayout::Room& room = building.rooms[static_cast<size_t>(building.entranceRoom)];
    glm::ivec2 cell = room.min;
    if (cell == building.moonPool)
    {
        cell = room.max;
    }
    const glm::vec3 floor = FacilityMap::ToWorld(building, 0, glm::vec2(cell) + glm::vec2(0.5f));
    CHECK(site.WaterAt(floor + glm::vec3(0.0f, 0.4f, 0.0f), surface, &standing) > 0.0f);
    CHECK(standing);
    CHECK(surface == Catch::Approx(building.origin.y + 1.0f).margin(0.05f));
    // Its pool's water at the same level
    const glm::vec3 pool = FacilityMap::ToWorld(building, 0, glm::vec2(building.moonPool) + glm::vec2(0.5f));
    CHECK(site.WaterAt(pool - glm::vec3(0.0f, 1.0f, 0.0f), surface) > 0.0f);
    CHECK(surface == Catch::Approx(building.origin.y + 1.0f).margin(0.05f));
    // Under the building, away from the pool, the sea's own
    CHECK(site.WaterAt(glm::vec3(pool.x + 1.6f, building.origin.y - 1.2f, pool.z), surface, &standing) > 0.0f);
    CHECK_FALSE(standing);
    CHECK(surface == Catch::Approx(site.Terrain().WaterLevel()));
}

TEST_CASE("Geysers boil, blow and are still again, by the clock alone", "[site][vents]")
{
    Vents::Vent geyser{{10.0f, 0.0f, 10.0f}, 1.0f, 60.0f, 20.0f};
    CHECK(Vents::Blowing(geyser, 20.5).boil > 0.0f);
    CHECK(Vents::Blowing(geyser, 20.5).jet == 0.0f);
    CHECK(Vents::Blowing(geyser, 27.0).jet > 0.6f);
    CHECK(Vents::Blowing(geyser, 87.0).jet == Catch::Approx(Vents::Blowing(geyser, 27.0).jet).margin(0.001));
    CHECK(Vents::Blowing(geyser, 87.0).round == Vents::Blowing(geyser, 27.0).round + 1);
    CHECK(Vents::Blowing(geyser, 40.0).jet == 0.0f);
    CHECK(Vents::Blowing(geyser, 40.0).boil == 0.0f);
    geyser.every = 0.0f;
    CHECK(Vents::Blowing(geyser, 27.0).jet == 0.0f);

    std::vector<Sprite> sprites;
    geyser.every = 60.0f;
    Vents::Jets({geyser}, 27.0, glm::vec3(0.0f), Environment{}, glm::vec3(0.0f, 2.0f, 0.0f), sprites);
    CHECK(sprites.size() > 60);
    for (const Sprite& sprite : sprites)
    {
        CHECK(std::isfinite(sprite.at.y));
        CHECK(sprite.at.y < Vents::JetHeight(geyser) + 7.0f);
    }
    sprites.clear();
    Vents::Jets({geyser}, 55.0, glm::vec3(0.0f), Environment{}, glm::vec3(0.0f, 2.0f, 0.0f), sprites);
    CHECK(sprites.empty());
}

TEST_CASE("A frozen lake is ground, thin in places, and water only where the ice has gone", "[site][ice]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    int shot = 0;
    int thin = 0;
    for (const uint16_t seed : {uint16_t{3}, uint16_t{6}, uint16_t{10}})
    {
        INFO("seed " << seed);
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        SiteMap site;
        SiteMap::Look look;
        look.biome = "frozen";
        look.liquid = SiteMap::Look::Liquid::Ice;
        look.water = SiteTerrain::Water::Lakes;
        look.temperature = -20.0f;
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        const float level = site.Terrain().WaterLevel();
        const auto floor = [&](const glm::vec2& p)
        {
            const RayHit hit = physics.RayCastStatic({p.x, level + 1.0f, p.y}, {0.0f, -1.0f, 0.0f}, 1.3f);
            return hit && std::abs(hit.position.y - level) < 0.05f;
        };
        for (int k = 0; k < static_cast<int>(site.Ice().size()); ++k)
        {
            ++thin;
            const ThinIce ice = site.Ice()[static_cast<size_t>(k)].ice;
            INFO("place " << k << " at " << ice.at.x << " " << ice.at.y);
            CHECK(ice.Inside(ice.at));
            CHECK_FALSE(site.Plan().InBuilding(ice.at, ice.reach));
            const glm::vec3 on{ice.at.x, level, ice.at.y};
            float surface = 0.0f;
            // Whole, it carries, right up to where it meets the sound ice and past it
            CHECK(site.WaterAt(on, surface) <= 0.0f);
            for (const glm::vec2& corner : ice.edge)
            {
                for (const float out : {0.0f, 0.5f, 0.96f, 1.04f, 1.2f})
                {
                    CHECK(floor(ice.at + (corner - ice.at) * out));
                }
            }
            site.OpenIce(scene, physics, k, false);
            CHECK_FALSE(floor(ice.at));
            CHECK(site.WaterAt(on, surface) > 1.5f);
            CHECK(surface == level);
            for (const glm::vec2& corner : ice.edge)
            {
                CHECK_FALSE(floor(ice.at + (corner - ice.at) * 0.94f));
                CHECK(floor(ice.at + (corner - ice.at) * 1.06f));
                const glm::vec2 bank = ice.at + (corner - ice.at) * 1.1f;
                CHECK(site.WaterAt({bank.x, level, bank.y}, surface) <= 0.0f);
                // But under the sheet it is all water
                CHECK(site.WaterAt({bank.x, level - 0.8f, bank.y}, surface) > 0.0f);
            }
            for (int step = 0; step < 30; ++step)
            {
                site.UpdateIce(scene, 0.1f, {});
            }
        }
        // Shot in the sound ice, a hole of any size
        const int before = static_cast<int>(site.Ice().size());
        for (int k = 0; k < before; ++k)
        {
            const ThinIce by = site.Ice()[static_cast<size_t>(k)].ice;
            const float reach = 0.3f + 0.35f * static_cast<float>(k % 4);
            const glm::vec2 at = by.Bank(by.at + glm::vec2(1.0f, 0.2f), reach + 1.0f);
            if (site.Terrain().WaterDepth(at.x, at.y) < 0.7f || !floor(at))
            {
                continue;
            }
            const int made = site.ShootIce(at, reach);
            REQUIRE(made == static_cast<int>(site.Ice().size()) - 1);
            CHECK(floor(at));
            site.OpenIce(scene, physics, made, false);
            CHECK_FALSE(floor(at));
            CHECK(floor(at + glm::vec2(reach * 1.1f, 0.0f)));
            CHECK_FALSE(site.Ice()[static_cast<size_t>(made)].slabs.empty());
            ++shot;
        }
        site.Clear(scene, physics, nullptr);
    }
    CHECK(thin > 0);
    CHECK(shot > 0);
}

TEST_CASE("Thin ice gives way under somebody standing there, holds for one who crawls, and never heals", "[ice]")
{
    ThinIce ice;
    const auto lasts = [&](float load)
    {
        ice.strain = 0.0f;
        float t = 0.0f;
        while (!ice.Bear(load, 0.05f) && t < 100.0f)
        {
            t += 0.05f;
        }
        return t;
    };
    CHECK(lasts(1.0f) > 3.0f);
    CHECK(lasts(1.0f) < 7.0f);
    CHECK(lasts(0.2f) > 15.0f);
    ice.strain = 0.4f;
    CHECK_FALSE(ice.Bear(0.0f, 10.0f));
    CHECK(ice.strain == 0.4f);
}

TEST_CASE("Water standing in a flooded building never lies in one plane with a step's top", "[site][flood]")
{
    // At a metre over its lowest floor
    for (const float level : {1.0f, -1.0f})
    {
        INFO("level " << level);
        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 2;
        REQUIRE(physics.Init(settings));
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        SiteMap site;
        SiteMap::Look look;
        look.biome = "temperate";
        look.weather = "rain";
        look.liquid = SiteMap::Look::Liquid::Water;
        look.water = SiteTerrain::Water::Lakes;
        look.flood = true;
        look.floodLevel = level;
        site.SetLook(look);
        site.Build(3, scene, meshes, physics, nullptr);
        REQUIRE(site.Flooded());
        const float rise = FacilityLayout::kStorey / static_cast<float>(FacilityMap::kSteps);
        bool found = false;
        for (const FacilityLayout& building : site.Plan().buildings)
        {
            const glm::vec3 middle = FacilityMap::ToWorld(building, 0, glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * 0.5f);
            float surface = 0.0f;
            if (site.Flood(middle.x, middle.z, surface) <= 0.0f)
            {
                continue;
            }
            found = true;
            const float over = surface - building.origin.y;
            CHECK(std::abs(over - std::round(over / rise) * rise) >= 0.02f);
        }
        CHECK(found);
    }
}

TEST_CASE("Nothing of a building half fallen in hangs in the air, beside roofs of one height or of several", "[site][ruin]")
{
    int even = 0;
    int stepped = 0;
    for (uint16_t seed = 1; seed <= 120 && (even < 6 || stepped < 4); ++seed)
    {
        const SitePlan plan = SitePlan::Generate(seed);
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            const FacilityLayout& building = plan.buildings[b];
            const FacilityLayout::Ruin& ruin = building.ruin;
            if (!ruin.Has())
            {
                continue;
            }
            // What stands along it
            std::set<int> along;
            for (int z = ruin.min.y - 1; z <= ruin.max.y + 1; ++z)
            {
                for (int x = ruin.min.x - 1; x <= ruin.max.x + 1; ++x)
                {
                    if (building.Height(x, z) > 0)
                    {
                        along.insert(building.Height(x, z));
                    }
                }
            }
            int& count = along.size() > 1 ? stepped : even;
            if (++count > 6)
            {
                continue;
            }
            INFO("seed " << seed << " building " << b);
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(building);
            // Nothing of it in the air: up off its rubble only near a wall left standing as high, or on a stump
            for (const FacilityMap::Blueprint::Shape& shape : blueprint.shapes)
            {
                int loose = 0;
                glm::vec3 where{0.0f};
                for (const MeshVertex& vertex : shape.mesh.vertices)
                {
                    const glm::vec3& p = vertex.position;
                    if (p.y < building.GroundLevel() + 1.7f)
                    {
                        continue;
                    }
                    const glm::vec2 cells = (glm::vec2(p.x, p.z) - glm::vec2(building.origin.x, building.origin.z)) / FacilityLayout::kCell;
                    const glm::ivec2 c = glm::ivec2(glm::floor(cells));
                    bool held = false;
                    for (int z = c.y - 1; z <= c.y + 1; ++z)
                    {
                        for (int x = c.x - 1; x <= c.x + 1; ++x)
                        {
                            const glm::vec2 lo(static_cast<float>(x), static_cast<float>(z));
                            const float away = glm::distance(cells, glm::clamp(cells, lo, lo + glm::vec2(1.0f))) * FacilityLayout::kCell;
                            const int high = building.Height(x, z);
                            held = held || (high > 0 && away < 2.8f && p.y < building.origin.y + static_cast<float>(high) * FacilityLayout::kStorey + 0.15f) ||
                                   (high == 0 && ruin.Height(x, z) == 0 && away < 1.1f);
                        }
                    }
                    if (!held)
                    {
                        ++loose;
                        where = p;
                    }
                }
                CAPTURE(static_cast<int>(shape.kind), where.x, where.y, where.z);
                CHECK(loose == 0);
            }
        }
    }
    CHECK(even > 0);
    CHECK(stepped > 0);
}

TEST_CASE("A building half fallen in is got into through where it broke, and the damage goes on inside it", "[site][ruin]")
{
    // A site with one
    uint16_t seed = 0;
    for (uint16_t s = 1; s <= 30 && seed == 0; ++s)
    {
        for (const FacilityLayout& building : SitePlan::Generate(s).buildings)
        {
            seed = building.ruin.Has() && !building.ruin.fallen.empty() ? s : seed;
        }
    }
    REQUIRE(seed != 0);
    INFO("seed " << seed);
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "temperate";
    look.weather = "rain";
    site.SetLook(look);
    site.Build(seed, scene, meshes, physics, nullptr);
    NavMesh nav;
    std::string error;
    REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}, &error));
    int ways = 0;
    for (const FacilityLayout& building : site.Plan().buildings)
    {
        const FacilityLayout::Ruin& ruin = building.ruin;
        if (!ruin.Has())
        {
            continue;
        }
        const glm::ivec2 steps[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        for (const FacilityLayout::Ruin::Breach& breach : ruin.breaches)
        {
            // Every one into a room or a corridor of what stands
            const glm::ivec2 past = breach.cell + steps[breach.side];
            CHECK(ruin.Height(past.x, past.y) > 0);
            const FacilityLayout::Cell behind = building.At(breach.floor, breach.cell.x, breach.cell.y);
            CHECK((behind == FacilityLayout::Cell::Room || behind == FacilityLayout::Cell::Corridor));
            // Only the ways in broken right down to the floor
            if (breach.floor != building.ground || breach.low > 0.2f)
            {
                continue;
            }
            const glm::vec3 from = FacilityMap::ToWorld(building, building.ground, glm::vec2(past) + glm::vec2(0.5f) + glm::vec2(steps[breach.side]) * 0.2f) + glm::vec3(0.0f, 0.1f, 0.0f);
            const glm::vec3 to = FacilityMap::ToWorld(building, building.ground, glm::vec2(breach.cell) + glm::vec2(0.5f) - glm::vec2(steps[breach.side]) * 0.15f) + glm::vec3(0.0f, 0.1f, 0.0f);
            std::vector<glm::vec3> corners;
            bool reached = false;
            nav.FindPath(from, to, corners, &reached, nullptr, 0);
            CAPTURE(from.x, from.z, to.x, to.z);
            CHECK(reached);
            if (!corners.empty())
            {
                // Straight through
                float length = 0.0f;
                glm::vec3 at = from;
                for (const glm::vec3& corner : corners)
                {
                    length += glm::distance(at, corner);
                    at = corner;
                }
                CHECK(length < glm::distance(from, to) + 3.0f);
            }
            ++ways;
        }
        // Everything in it still reached from its way in
        const std::vector<bool> reach = building.Reachable(true);
        for (const FacilityLayout::Room& room : building.rooms)
        {
            CHECK(reach[building.Index(room.floor, room.min.x, room.min.y)]);
        }
        for (const FacilityLayout::Ruin::Broken& wall : ruin.broken)
        {
            const glm::ivec2 other = wall.cell + (wall.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            const float y = (wall.low + wall.high) * 0.5f;
            // Through the hole's middle along the wall
            const float along = (wall.from + wall.to) * 0.5f / FacilityLayout::kCell;
            const glm::vec2 shift = wall.side == 0 ? glm::vec2(0.0f, along - 0.5f) : glm::vec2(along - 0.5f, 0.0f);
            const glm::vec3 a = FacilityMap::ToWorld(building, wall.floor, glm::vec2(wall.cell) + glm::vec2(0.5f) + shift) + glm::vec3(0.0f, y, 0.0f);
            const glm::vec3 b = FacilityMap::ToWorld(building, wall.floor, glm::vec2(other) + glm::vec2(0.5f) + shift) + glm::vec3(0.0f, y, 0.0f);
            CAPTURE(wall.floor, wall.cell.x, wall.cell.y, wall.side);
            CHECK_FALSE(physics.RayCastStatic(a, glm::normalize(b - a), glm::distance(a, b) * 0.8f).hit);
        }
        // Down through a fallen floor
        for (const glm::ivec3& hole : ruin.fallen)
        {
            CHECK(building.At(hole.y, hole.x, hole.z) == FacilityLayout::Cell::Void);
            const glm::vec3 over = FacilityMap::ToWorld(building, hole.y, glm::vec2(hole.x, hole.z) + glm::vec2(0.5f)) + glm::vec3(0.0f, 1.5f, 0.0f);
            const RayHit down = physics.RayCastStatic(over, {0.0f, -1.0f, 0.0f}, 6.0f);
            REQUIRE(down.hit);
            const float floor = building.origin.y + static_cast<float>(hole.y) * FacilityLayout::kStorey;
            CHECK(down.position.y < floor - FacilityLayout::kStorey + 1.3f);
            CHECK(down.position.y > floor - FacilityLayout::kStorey - 0.1f);
        }
    }
    CHECK(ways > 0);
}

TEST_CASE("A corridor its ceiling came down in is shut from wall to wall, with another way round to everything past it", "[site][ruin]")
{
    int seen = 0;
    for (uint16_t s = 1; s <= 120 && seen < 6; ++s)
    {
        for (const FacilityLayout& building : SitePlan::Generate(s).buildings)
        {
            if (building.ruin.blocked.empty() || seen >= 6)
            {
                continue;
            }
            ++seen;
            INFO("site " << s << ", building seed " << building.seed);
            PhysicsWorld physics;
            PhysicsWorld::Settings settings;
            settings.workerThreads = 1;
            REQUIRE(physics.Init(settings));
            Scene scene;
            MeshLibrary meshes;
            meshes.SetHeadless(true);
            FacilityMap map;
            map.Build(building, building.seed, scene, meshes, physics, nullptr);
            NavMesh nav;
            std::string error;
            REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}, &error));
            const std::vector<bool> reach = building.Reachable(true);
            for (const FacilityLayout::Room& room : building.rooms)
            {
                CHECK(reach[building.Index(room.floor, room.min.x, room.min.y)]);
            }
            for (const glm::ivec3& down : building.ruin.blocked)
            {
                CAPTURE(down.x, down.y, down.z);
                CHECK(building.At(down.y, down.x, down.z) == FacilityLayout::Cell::Corridor);
                const bool alongX = building.At(down.y, down.x + 1, down.z) == FacilityLayout::Cell::Corridor && building.At(down.y, down.x - 1, down.z) == FacilityLayout::Cell::Corridor;
                const glm::vec2 way = alongX ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f);
                const glm::vec2 across{way.y, way.x};
                const glm::vec2 middle = glm::vec2(down.x, down.z) + glm::vec2(0.5f);
                for (const float u : {-0.42f, -0.2f, 0.0f, 0.2f, 0.42f})
                {
                    for (const float y : {0.3f, 1.0f, 1.8f, 2.6f, 2.95f})
                    {
                        const glm::vec3 from = FacilityMap::ToWorld(building, down.y, middle - way * 1.0f + across * u) + glm::vec3(0.0f, y, 0.0f);
                        CHECK(physics.RayCastStatic(from, glm::vec3(way.x, 0.0f, way.y), 2.0f * FacilityLayout::kCell).hit);
                    }
                }
                // To the other side of it, but not straight through
                std::vector<glm::vec3> corners;
                bool reached = false;
                const glm::vec3 from = FacilityMap::ToWorld(building, down.y, middle - way) + glm::vec3(0.0f, 0.1f, 0.0f);
                const glm::vec3 to = FacilityMap::ToWorld(building, down.y, middle + way) + glm::vec3(0.0f, 0.1f, 0.0f);
                nav.FindPath(from, to, corners, &reached, nullptr, 0);
                float length = 0.0f;
                glm::vec3 at = from;
                for (const glm::vec3& corner : corners)
                {
                    length += glm::distance(at, corner);
                    at = corner;
                }
                CHECK((!reached || length > 9.0f));
            }
        }
    }
    CHECK(seen >= 3);
}

TEST_CASE("On a cold world, buildings joined by an insulated tube above the ground: a floor to walk along inside it, room overhead", "[site][snow]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "frozen";
    look.weather = "snow";
    site.SetLook(look);
    // The first site from seed 7 on that has one
    uint16_t seed = 7;
    site.Build(seed, scene, meshes, physics, nullptr);
    while (site.Plan().tubes.empty() && seed < 40)
    {
        site.Clear(scene, physics, nullptr);
        site.Build(++seed, scene, meshes, physics, nullptr);
    }
    INFO("seed " << seed);
    const SitePlan& plan = site.Plan();
    REQUIRE_FALSE(plan.tubes.empty());
    for (const SitePlan::Tube& tube : plan.tubes)
    {
        REQUIRE(tube.points.size() >= 2);
        // Each end at a way out of its building, marked as joined
        CHECK(plan.buildings[static_cast<size_t>(tube.buildingA)].exits[static_cast<size_t>(tube.exitA)].tubed);
        CHECK(plan.buildings[static_cast<size_t>(tube.buildingB)].exits[static_cast<size_t>(tube.exitB)].tubed);
        for (size_t w = 0; w + 1 < tube.points.size(); ++w)
        {
            const glm::vec3 a = tube.points[w];
            const glm::vec3 b = tube.points[w + 1];
            // Each run along x or z
            CHECK((std::abs(a.x - b.x) < 0.01f || std::abs(a.z - b.z) < 0.01f));
            const glm::vec3 middle = (a + b) * 0.5f;
            // Its floor under the middle of each run, at the doors' floor
            const RayHit down = physics.RayCastStatic(middle + glm::vec3(0.0f, 1.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 3.0f);
            REQUIRE(down.hit);
            CHECK(down.position.y == Catch::Approx(a.y).margin(0.25f));
            CHECK_FALSE(physics.RayCastStatic(middle + glm::vec3(0.0f, 0.3f, 0.0f), {0.0f, 1.0f, 0.0f}, 1.8f).hit);
            // Walls either side of it
            const glm::vec3 along = glm::normalize(b - a);
            const glm::vec3 across{-along.z, 0.0f, along.x};
            CHECK(physics.RayCastStatic(middle + glm::vec3(0.0f, 1.2f, 0.0f), across, 2.0f).hit);
            CHECK(physics.RayCastStatic(middle + glm::vec3(0.0f, 1.2f, 0.0f), -across, 2.0f).hit);
        }
    }
}

TEST_CASE("Where it rains, buildings joined by a covered way: paved, roofed, open at its sides, and clear from door to door", "[site]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    SiteMap site;
    SiteMap::Look look;
    look.biome = "temperate";
    look.weather = "rain";
    site.SetLook(look);
    int ways = 0;
    int turns = 0;
    for (uint16_t seed = 1; seed <= 24 && (ways < 2 || turns < 1); ++seed)
    {
        site.Build(seed, scene, meshes, physics, nullptr);
        const SitePlan& plan = site.Plan();
        for (const SitePlan::Tube& way : plan.tubes)
        {
            REQUIRE(way.open);
            ++ways;
            turns += way.points.size() > 2 ? 1 : 0;
            CHECK(plan.buildings[static_cast<size_t>(way.buildingA)].exits[static_cast<size_t>(way.exitA)].covered);
            CHECK_FALSE(plan.buildings[static_cast<size_t>(way.buildingA)].exits[static_cast<size_t>(way.exitA)].tubed);
            for (size_t w = 0; w + 1 < way.points.size(); ++w)
            {
                const glm::vec3 a = way.points[w];
                const glm::vec3 b = way.points[w + 1];
                const glm::vec3 along = glm::normalize(b - a);
                const glm::vec3 across{-along.z, 0.0f, along.x};
                const float length = glm::distance(a, b);
                for (float d = 0.5f; d < length - 0.5f; d += 0.5f)
                {
                    const glm::vec3 p = a + along * d;
                    INFO("seed " << seed << ", " << d << " of " << length << " m along run " << w << " at " << p.x << " " << p.z);
                    const RayHit down = physics.RayCastStatic(p + glm::vec3(0.0f, 1.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 3.0f);
                    REQUIRE(down.hit);
                    CHECK(down.position.y == Catch::Approx(a.y + 0.04f).margin(0.03f));
                    const RayHit up = physics.RayCastStatic(p + glm::vec3(0.0f, 0.3f, 0.0f), {0.0f, 1.0f, 0.0f}, 4.0f);
                    REQUIRE(up.hit);
                    CHECK(up.position.y > a.y + 2.7f);
                    CHECK(up.position.y < a.y + 3.3f);
                }
                // Shoulders wide, from end to end
                for (const float s : {-0.8f, 0.0f, 0.8f})
                {
                    const glm::vec3 from = a + along * 0.45f + across * s + glm::vec3(0.0f, 1.1f, 0.0f);
                    INFO("seed " << seed << ", " << s << " to the side of run " << w << " from " << from.x << " " << from.z);
                    CHECK_FALSE(physics.RayCastStatic(from, along, length - 0.9f).hit);
                }
            }
        }
        site.Clear(scene, physics, nullptr);
    }
    CHECK(ways >= 2);
    CHECK(turns >= 1);
}

TEST_CASE("Near home, no giant and gentler, smaller things; out in the far reaches, bigger and tougher ones", "[site][fauna]")
{
    int homeGiants = 0;
    int homeBig = 0;
    int farBig = 0;
    for (uint16_t n = 1; n <= 200; ++n)
    {
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(n, SitePlan::SiteKind::Facility));
        SiteFauna::Wanted lives;
        lives.presence = 1;
        const SiteFauna home = SiteFauna::Plan(plan, "rocky", 0.12f, plan.seed, lives);
        const SiteFauna far = SiteFauna::Plan(plan, "rocky", 1.0f, plan.seed, lives);
        homeGiants += home.giant ? 1 : 0;
        homeBig += !home.giant && home.size == CreatureSize::Big ? 1 : 0;
        farBig += !far.giant && far.size == CreatureSize::Big ? 1 : 0;
        CHECK(home.Toughness() < far.Toughness());
        CHECK(home.Toughness() >= 0.75f);
        CHECK(far.Toughness() <= 1.34f);
    }
    // Never a giant in the home system, even on the sea's floor
    for (uint16_t n = 1; n <= 40; ++n)
    {
        const SitePlan plan = SitePlan::Generate(SitePlan::SeedFor(n, SitePlan::SiteKind::Facility), true);
        homeGiants += SiteFauna::Plan(plan, "ocean", 0.15f, plan.seed).giant ? 1 : 0;
    }
    CHECK(homeGiants == 0);
    CHECK(farBig > homeBig);
}

TEST_CASE("A site's road goes round all that is built there, and what was set down stands beside it", "[site]")
{
    int roads = 0;
    for (uint16_t base = 1; base <= 40; ++base)
    {
        for (const SitePlan::SiteKind kind : {SitePlan::SiteKind::Facility, SitePlan::SiteKind::Station, SitePlan::SiteKind::Survey})
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            const SitePlan plan = SitePlan::Generate(seed);
            INFO("seed " << seed);
            for (const SitePlan::Road& road : plan.roads)
            {
                ++roads;
                REQUIRE(road.line.size() >= 2);
                for (const glm::vec2& at : road.line)
                {
                    CHECK_FALSE(plan.InBuilding(at, 1.5f));
                    CHECK_FALSE(plan.pad.Covers(plan.OnPad(at), 0.5f));
                }
            }
            for (const SitePlan::Block& block : plan.blocks)
            {
                if (block.kind == SitePlan::BlockKind::Container && !plan.roads.empty())
                {
                    CHECK(SiteRoad::From(plan.roads, {block.centre.x, block.centre.z}) > 1.2f);
                }
            }
        }
    }
    CHECK(roads > 60);
}

TEST_CASE("An underground site is all under the ground but its ways in, its two buildings joined down there", "[site][underground]")
{
    int found = 0;
    int asked = 0;
    for (uint16_t base = 1; base <= 200; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        ++asked;
        if (!SitePlan::Underground(seed))
        {
            continue;
        }
        const SitePlan plan = SitePlan::Generate(seed);
        INFO("seed " << seed);
        ++found;
        REQUIRE(plan.buildings.size() == 2);
        CHECK(plan.tunnels.size() == 1);
        for (const FacilityLayout& building : plan.buildings)
        {
            CHECK(building.ground >= 2);
            // One storey over the ground, and little of it
            int over = 0;
            for (int z = 0; z < building.depth; ++z)
            {
                for (int x = 0; x < building.width; ++x)
                {
                    over += building.Height(x, z) > building.ground ? 1 : 0;
                    CHECK(building.Height(x, z) <= building.ground + 1);
                }
            }
            CHECK(over >= 12);
            CHECK(over <= 60);
            CHECK(!building.exits.empty());
        }
    }
    CHECK(found > asked / 20);
    CHECK(found < asked / 3);
}

TEST_CASE("A site in a cavern: all of it in one great cave with rock over it, the shuttle's way down through the hole clear, every door walked to", "[site][cavern]")
{
    int found = 0;
    int asked = 0;
    std::vector<uint16_t> seeds;
    for (uint16_t base = 1; base <= 300; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        ++asked;
        if (!SitePlan::Caverned(seed))
        {
            continue;
        }
        ++found;
        CHECK_FALSE(SitePlan::Underground(seed));
        if (std::find(seeds.begin(), seeds.end(), seed) == seeds.end())
        {
            seeds.push_back(seed);
        }
        const SitePlan plan = SitePlan::Generate(seed);
        INFO("seed " << seed);
        const SiteCavern& cavern = plan.cavern;
        REQUIRE(cavern.There());
        CHECK(plan.buildings.size() >= 2);
        CHECK(plan.caves.empty());
        CHECK(plan.valleys.empty());
        CHECK(cavern.Hole(plan.landing.x, plan.landing.z) < -10.0f);
        CHECK(cavern.Pillars().size() >= 5);
        for (const FacilityLayout& building : plan.buildings)
        {
            const float top = building.origin.y + static_cast<float>(building.floors) * FacilityLayout::kStorey;
            for (const glm::vec2 corner : {glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
            {
                const glm::vec2 at = glm::vec2(building.origin.x, building.origin.z) +
                                     corner * glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * FacilityLayout::kCell;
                CHECK(cavern.Wall(at.x, at.y) < -8.0f);
                CHECK(cavern.Roof(at.x, at.y) > top + 6.0f);
                CHECK_FALSE(cavern.OnPillar(at, 1.0f));
            }
        }
        for (const SitePlan::Block& block : plan.blocks)
        {
            INFO("a block of kind " << static_cast<int>(block.kind) << " at " << block.centre.x << " " << block.centre.y << " " << block.centre.z);
            CHECK(block.centre.y + block.size.y * 0.5f < cavern.Roof(block.centre.x, block.centre.z));
        }
    }
    CHECK(found > asked / 25);
    CHECK(found < asked / 4);

    REQUIRE(seeds.size() >= 2);
    for (size_t which = 0; which < 2; ++which)
    {
        const uint16_t seed = seeds[which];
        INFO("built, seed " << seed);
        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 2;
        REQUIRE(physics.Init(settings));
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        SiteMap site;
        SiteMap::Look look;
        look.terrain = which == 0 ? SiteTerrain::Shape::Rolling : SiteTerrain::Shape::Mountainous;
        look.biome = "temperate";
        look.weather = "rain";
        look.water = SiteTerrain::Water::Lakes;
        site.SetLook(look);
        site.Build(seed, scene, meshes, physics, nullptr);
        const SitePlan& plan = site.Plan();
        const float ground = plan.landing.y;
        // Straight down through the hole, as wide as the shuttle comes
        for (int k = 0; k < 9; ++k)
        {
            const float angle = static_cast<float>(k) * 0.785398f;
            const float out = k == 8 ? 0.0f : 9.0f;
            const glm::vec3 from{plan.landing.x + std::cos(angle) * out, ground + 130.0f, plan.landing.z + std::sin(angle) * out};
            const RayHit hit = physics.RayCast(from, glm::vec3(0.0f, -1.0f, 0.0f), 200.0f);
            REQUIRE(hit.hit);
            CHECK(hit.position.y < ground + 12.0f);
        }
        // Rock over everybody else, and nowhere off the edge of it
        int open = 0;
        for (int k = 0; k < 400; ++k)
        {
            const float angle = static_cast<float>(k) * 2.39996f;
            const float out = 45.0f + 100.0f * std::sqrt(static_cast<float>(k) / 400.0f);
            const glm::vec2 at = glm::vec2(plan.origin.x, plan.origin.z) + plan.size * 0.5f + glm::vec2(std::cos(angle), std::sin(angle)) * out;
            if (plan.cavern.Hole(at.x, at.y) < 12.0f || plan.cavern.Wall(at.x, at.y) > -12.0f || plan.cavern.OnPillar(at, 1.0f))
            {
                continue;
            }
            const bool over = physics.RayCast({at.x, ground + 20.0f, at.y}, glm::vec3(0.0f, 1.0f, 0.0f), 60.0f).hit;
            INFO("at " << at.x << " " << at.y << ", " << plan.cavern.Hole(at.x, at.y) << " out from the hole, " << plan.cavern.Wall(at.x, at.y) << " from the wall, the roof at "
                       << plan.cavern.Roof(at.x, at.y) - ground);
            CHECK(over);
            open += over ? 0 : 1;
        }
        CHECK(open == 0);
        for (int k = 0; k < 90; ++k)
        {
            const float angle = static_cast<float>(k) * 0.0698132f;
            const RayHit wall = physics.RayCast({plan.origin.x + plan.size * 0.5f, ground + 17.0f, plan.origin.z + plan.size * 0.5f}, glm::vec3(std::cos(angle), 0.0f, std::sin(angle)), 260.0f);
            CHECK(wall.hit);
        }
        CHECK(site.InCavern(plan.landing + glm::vec3(0.0f, 2.0f, 0.0f)) > 0.99f);
        CHECK(site.InCavern(plan.landing + glm::vec3(0.0f, 100.0f, 0.0f)) == 0.0f);

        NavMesh nav;
        std::string error;
        const bool built = nav.Build(physics.StaticTriangles(), NavSettings{}, &error);
        INFO(error);
        REQUIRE(built);
        for (size_t b = 0; b < plan.buildings.size(); ++b)
        {
            for (const FacilityLayout::Exit& exit : plan.buildings[b].exits)
            {
                const glm::vec3 inside = FacilityMap::ExitOutside(plan.buildings[b], exit, -2.0f) + glm::vec3(0.0f, 0.1f, 0.0f);
                std::vector<glm::vec3> corners;
                bool reached = false;
                nav.FindPath(site.Spawn(), inside, corners, &reached, nullptr, 0);
                INFO("building " << b << " door at " << inside.x << " " << inside.y << " " << inside.z);
                CHECK(reached);
            }
        }
    }
}

TEST_CASE("The shuttle's flights at a cavern stay in the hole on their way through it", "[site][cavern]")
{
    for (const char* name : {"surface_insertion_cavern", "surface_extraction_cavern"})
    {
        std::ifstream file(std::string(PRED_SOURCE_DIR) + "/Assets/Cinematics/" + name + ".json");
        REQUIRE(file.good());
        const nlohmann::json film = nlohmann::json::parse(file);
        float before = -1.0f;
        int through = 0;
        for (const nlohmann::json& key : film["actor_tracks"][0]["keys"])
        {
            const float t = key["t"].get<float>();
            CHECK(t > before);
            before = t;
            const nlohmann::json& p = key["position"];
            if (p[1].get<float>() < SiteCavern::kLand + 12.0f)
            {
                ++through;
                CHECK(std::hypot(p[0].get<float>(), p[2].get<float>()) < 1.0f);
            }
        }
        CHECK(through > 30);
    }
}

TEST_CASE("Each kind of site stands on its ground its own way", "[site]")
{
    using Type = SitePlan::FacilityType;
    std::map<Type, int> seen;
    int rows = 0;
    int around = 0;
    for (uint16_t base = 1; base <= 160; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        if (SitePlan::Underground(seed))
        {
            continue;
        }
        const SitePlan plan = SitePlan::Generate(seed);
        INFO("seed " << seed << ", " << SitePlan::TypeName(plan.type));
        ++seen[plan.type];
        REQUIRE(plan.buildings.size() >= 2);
        const auto middle = [](const FacilityLayout& b) { return glm::vec2(b.origin.x, b.origin.z) + glm::vec2(static_cast<float>(b.width), static_cast<float>(b.depth)) * (FacilityLayout::kCell * 0.5f); };
        const glm::vec2 first = middle(plan.buildings.front());
        if (plan.type == Type::Refinery)
        {
            // Two halls or more side by side, off the one side of the first
            int most = 0;
            for (int side = 0; side < 4; ++side)
            {
                int here = 0;
                for (size_t b = 1; b < plan.buildings.size(); ++b)
                {
                    const glm::vec2 to = middle(plan.buildings[b]) - first;
                    const float out = side < 2 ? (side == 0 ? -to.x : to.x) : (side == 2 ? -to.y : to.y);
                    const bool hall = side < 2 ? plan.buildings[b].width > plan.buildings[b].depth : plan.buildings[b].depth > plan.buildings[b].width;
                    here += out > 40.0f && hall ? 1 : 0;
                }
                most = std::max(most, here);
            }
            rows += most >= 2 ? 1 : 0;
        }
        else if (plan.type == Type::Habitat)
        {
            // On three sides of the first or more
            int quarters = 0;
            for (size_t b = 1; b < plan.buildings.size(); ++b)
            {
                const glm::vec2 to = middle(plan.buildings[b]) - first;
                quarters |= 1 << ((to.x > 0.0f ? 1 : 0) + (to.y > 0.0f ? 2 : 0));
            }
            around += ((quarters & 1) + ((quarters >> 1) & 1) + ((quarters >> 2) & 1) + ((quarters >> 3) & 1)) >= 3 ? 1 : 0;
        }
        else if (plan.type == Type::CargoDepot)
        {
            // One shed far bigger than the rest, and a yard of containers
            const auto size = [](const FacilityLayout& b) { return b.width * b.depth; };
            for (size_t b = 1; b < plan.buildings.size(); ++b)
            {
                CHECK(size(plan.buildings.front()) > size(plan.buildings[b]) * 2);
            }
        }
    }
    CHECK(rows * 10 >= seen[Type::Refinery] * 7);
    CHECK(around * 10 >= seen[Type::Habitat] * 7);
}

TEST_CASE("Gas leaks at a refinery only, in rooms of its own, and is thin again once it has burnt", "[site][gas]")
{
    int refineries = 0;
    int leaking = 0;
    for (uint16_t base = 1; base <= 120; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan plan = SitePlan::Generate(seed);
        const std::vector<GasLeak> leaks = GasLeak::Of(plan);
        INFO("seed " << seed);
        if (plan.type != SitePlan::FacilityType::Refinery)
        {
            CHECK(leaks.empty());
            continue;
        }
        ++refineries;
        leaking += leaks.empty() ? 0 : 1;
        CHECK(leaks.size() <= 3);
        for (size_t i = 0; i < leaks.size(); ++i)
        {
            CHECK(leaks[i].Inside(leaks[i].at));
            for (size_t k = i + 1; k < leaks.size(); ++k)
            {
                CHECK_FALSE(leaks[k].Inside(leaks[i].Middle()));
            }
        }
    }
    CHECK(refineries >= 5);
    CHECK(leaking * 10 >= refineries * 8);

    GasLeak leak;
    CHECK(leak.Thick(0.0) == 1.0f);
    leak.lit = 50.0;
    CHECK(leak.Thick(50.0) == 0.0f);
    CHECK(leak.Thick(50.0 + GasLeak::kFills * 0.2) < GasLeak::kLights);
    CHECK(leak.Thick(50.0 + GasLeak::kFills) == Catch::Approx(1.0f));
}

TEST_CASE("There is a roof only where a building has one, not in the notch of one that is not square", "[site][roof]")
{
    int notches = 0;
    for (uint32_t seed = 1; seed < 24; ++seed)
    {
        const SitePlan plan = SitePlan::Generate(seed);
        INFO("seed " << seed);
        for (const FacilityLayout& building : plan.buildings)
        {
            glm::vec2 low;
            glm::vec2 high;
            if (!SitePlan::StandingFootprint(building, 0.0f, low, high))
            {
                continue;
            }
            for (float z = low.y + 0.7f; z < high.y; z += 3.0f)
            {
                for (float x = low.x + 0.7f; x < high.x; x += 3.0f)
                {
                    const float roof = plan.RoofOver({x, z});
                    if (roof > -1.0e8f)
                    {
                        CHECK(plan.Indoors({x, roof - 1.0f, z}));
                        CHECK_FALSE(plan.Indoors({x, roof + 0.5f, z}));
                        CHECK(plan.RoofOver({x, z}, 6.0f) >= roof);
                    }
                    else
                    {
                        ++notches;
                    }
                }
            }
        }
    }
    CHECK(notches > 0);
}

TEST_CASE("The more of any weather falls, the less far can be seen", "[site]")
{
    using pred::Weather;
    for (const Weather::Kind kind : {Weather::Kind::Rain, Weather::Kind::Snow, Weather::Kind::Dust, Weather::Kind::Ash})
    {
        float before = Weather::SeenThrough(kind, 0.0f, 4500.0f);
        CHECK(before == 4500.0f);
        for (const float amount : {0.25f, 0.5f, 0.75f, 1.0f})
        {
            const float now = Weather::SeenThrough(kind, amount, 4500.0f);
            CHECK(now < before);
            CHECK(now >= 25.0f);
            before = now;
        }
    }
    CHECK(Weather::SeenThrough(Weather::Kind::None, 1.0f, 4500.0f) == 4500.0f);
}

TEST_CASE("Nothing on the ground grows up through anything else", "[site][terrain]")
{
    using Kind = SiteScatter::Kind;
    for (const char* biome : {"temperate", "jungle", "desert", "tundra"})
    {
        for (uint32_t seed = 1; seed < 5; ++seed)
        {
            const SitePlan plan = SitePlan::Generate(seed * 977u);
            SiteTerrain terrain;
            terrain.Plan(plan, SiteTerrain::Shape::Rolling, false);
            std::vector<SiteScatter::Item> items = SiteScatter::Plan(plan.seed, biome, plan, terrain);
            std::erase_if(items, [](const SiteScatter::Item& item) { return item.kind == Kind::Grass; });
            std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.at.x < b.at.x; });
            int inside = 0;
            for (size_t a = 0; a < items.size(); ++a)
            {
                for (size_t b = a + 1; b < items.size() && items[b].at.x - items[a].at.x < 8.0f; ++b)
                {
                    const float apart = glm::distance(glm::vec2(items[a].at.x, items[a].at.z), glm::vec2(items[b].at.x, items[b].at.z));
                    inside += items[a].over == items[b].over && apart < SiteScatter::Room(items[a]) + SiteScatter::Room(items[b]) - 0.01f ? 1 : 0;
                }
            }
            INFO(biome << " " << plan.seed << ", " << items.size() << " things");
            CHECK(inside == 0);
        }
    }
}

TEST_CASE("Every valley cut into the cliffs has something at its end", "[site][terrain]")
{
    for (uint32_t seed = 1; seed < 60; ++seed)
    {
        SitePlan plan = SitePlan::Generate(seed * 7919u);
        if (plan.valleys.empty())
        {
            continue;
        }
        INFO("seed " << plan.seed);
        SiteTerrain terrain;
        terrain.Plan(plan, SiteTerrain::Shape::Rolling, false);
        int built = 0;
        for (size_t i = 0; i < plan.valleys.size(); ++i)
        {
            const SitePlan::Valley& valley = plan.valleys[i];
            CHECK((terrain.Arms()[i].kind == SiteTerrain::Passage::Canyon) == valley.built);
            built += valley.built ? 1 : 0;
            // Its yard on the flat, and the way to it walked
            if (valley.built)
            {
                CHECK(std::abs(terrain.Height(valley.end.x, valley.end.y) - plan.origin.y) < 0.4f);
                CHECK(terrain.PastRoam(valley.end.x, valley.end.y) < -15.0f);
            }
        }
        // Nobody ever built anything where something came down
        CHECK((built == 0) == (SitePlan::KindOf(plan.seed) == SitePlan::SiteKind::Wreck));
        CHECK(std::count_if(plan.yards.begin(), plan.yards.end(), [](const SitePlan::Yard& yard) { return yard.valley; }) == built);
        plan.ClearValleys();
        CHECK(std::none_of(plan.yards.begin(), plan.yards.end(), [](const SitePlan::Yard& yard) { return yard.valley; }));
    }
}
