#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/SeaFloor.h"
#include "Game/World/Wildlife.h"

#include <catch2/catch_test_macros.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>

using namespace pred;

namespace
{
struct Outdoors
{
    Scene scene;
    MeshLibrary meshes;
    Wildlife wildlife;

    Outdoors(const char* biome, bool sea, uint32_t seed)
    {
        meshes.SetHeadless(true);
        Wildlife::Setup setup;
        setup.seed = seed;
        setup.biome = biome;
        setup.water = sea;
        setup.ground = [sea](float, float) { return sea ? -40.0f : 0.0f; };
        setup.top = [](float, float) { return 0.0f; };
        setup.depth = [sea](const glm::vec3& at, float& surface)
        {
            surface = 0.0f;
            return sea ? std::max(-at.y, 0.0f) : 0.0f;
        };
        wildlife.Build(scene, meshes, setup);
    }
};
} // namespace

TEST_CASE("Fish swim smoothly and none is lost from sight while somebody swims about among them", "[wildlife]")
{
    Outdoors sea("oceanic", true, 5u);
    std::map<std::tuple<int, int, int>, std::vector<glm::vec3>> before;
    const float dt = 1.0f / 60.0f;
    // Late in a long campaign, when the clock's number is large
    double clock = 91234.0;
    int seen = 0;
    for (int frame = 0; frame < 60 * 40; ++frame)
    {
        const float t = static_cast<float>(frame) * dt;
        const glm::vec3 eye{t * 2.5f, -20.0f + 6.0f * std::sin(t * 0.3f), 12.0f * std::sin(t * 0.2f)};
        sea.wildlife.Update(sea.scene, sea.meshes, clock, dt, eye, 1.0f, 0.0f, {}, {glm::vec4(eye, 3.6f)});
        clock += dt;
        std::map<std::tuple<int, int, int>, std::vector<glm::vec3>> now;
        for (size_t s = 0; s < sea.wildlife.Schools(); ++s)
        {
            const glm::ivec3 cell = sea.wildlife.SchoolOf(s);
            now[{cell.x, cell.y, cell.z}] = sea.wildlife.FishOf(s);
        }
        for (const auto& [cell, fish] : before)
        {
            const auto still = now.find(cell);
            for (size_t f = 0; f < fish.size(); ++f)
            {
                if (glm::distance(fish[f], eye) > 40.0f)
                {
                    continue;
                }
                ++seen;
                REQUIRE(still != now.end());
                // Never faster than a frightened fish goes
                REQUIRE(glm::distance(still->second[f], fish[f]) < 9.0f * dt);
            }
        }
        before = std::move(now);
    }
    CHECK(seen > 1000);
}

TEST_CASE("Birds stay over the sea however deep it is, and fish keep down from the top of it", "[wildlife]")
{
    int schools = 0;
    int birds = 0;
    for (uint32_t seed = 1; seed <= 6; ++seed)
    {
        Outdoors sea("oceanic", true, seed);
        const float dt = 1.0f / 30.0f;
        for (int frame = 0; frame < 30 * 30; ++frame)
        {
            // Somebody swimming about just under the surface
            const float t = static_cast<float>(frame) * dt;
            const glm::vec3 eye{t * 2.0f, -2.0f, 0.0f};
            const std::vector<Wildlife::Shot> shots = frame == 300 ? std::vector<Wildlife::Shot>{{eye, eye + glm::vec3(0.0f, 0.0f, 4.0f)}} : std::vector<Wildlife::Shot>{};
            sea.wildlife.Update(sea.scene, sea.meshes, 4000.0 * seed + t, dt, eye, 1.0f, 0.0f, shots, {glm::vec4(eye, 3.6f)});
            for (size_t f = 0; f < sea.wildlife.FlockCentres().size(); ++f)
            {
                for (const glm::vec3& bird : sea.wildlife.BirdsOf(f))
                {
                    REQUIRE(bird.y > 1.0f);
                    ++birds;
                }
            }
            for (size_t s = 0; s < sea.wildlife.Schools(); ++s)
            {
                for (const glm::vec3& fish : sea.wildlife.FishOf(s))
                {
                    REQUIRE(fish.y < -2.5f);
                }
            }
        }
        schools += static_cast<int>(sea.wildlife.Schools());
    }
    CHECK(birds > 1000);
    CHECK(schools > 6);
}

TEST_CASE("A fish that is shot dies, and the rest of its school goes off from it", "[wildlife]")
{
    Outdoors sea("oceanic", true, 5u);
    const glm::vec3 eye{0.0f, -20.0f, 0.0f};
    const float dt = 1.0f / 60.0f;
    const auto step = [&](const std::vector<Wildlife::Shot>& shots) { sea.wildlife.Update(sea.scene, sea.meshes, 10.0, dt, eye, 1.0f, 0.0f, shots); };
    for (int frame = 0; frame < 120; ++frame)
    {
        step({});
    }
    REQUIRE(sea.wildlife.Schools() > 0);
    const std::vector<glm::vec3> fish = sea.wildlife.FishOf(0);
    const glm::vec3 hit = fish[0];
    step({{hit - glm::vec3(0.0f, 0.0f, 6.0f), hit + glm::vec3(0.0f, 0.0f, 6.0f)}});
    const std::vector<Wildlife::Struck> struck = sea.wildlife.TakeStruck();
    REQUIRE_FALSE(struck.empty());
    CHECK(struck.front().fish);
    const auto spread = [&]
    {
        float sum = 0.0f;
        for (const glm::vec3& p : sea.wildlife.FishOf(0))
        {
            sum += glm::distance(p, hit);
        }
        return sum;
    };
    const float was = spread();
    for (int frame = 0; frame < 60; ++frame)
    {
        step({});
    }
    CHECK(spread() > was + 0.5f * static_cast<float>(fish.size()));
}

TEST_CASE("Birds go up at a shot, and one that is hit falls to the ground", "[wildlife]")
{
    for (const uint32_t seed : {1u, 2u, 3u, 4u, 5u, 6u})
    {
        INFO("seed " << seed);
        Outdoors land("temperate", false, seed);
        if (land.wildlife.Entities().empty())
        {
            continue;
        }
        const float dt = 1.0f / 60.0f;
        double clock = 50000.0;
        const auto step = [&](const std::vector<Wildlife::Shot>& shots)
        {
            land.wildlife.Update(land.scene, land.meshes, clock, dt, {0.0f, 2.0f, 0.0f}, 1.0f, 0.0f, shots);
            clock += dt;
        };
        for (int frame = 0; frame < 30; ++frame)
        {
            step({});
        }
        const glm::vec3 centre = land.wildlife.FlockCentres()[0];
        const glm::vec3 bird = land.wildlife.BirdsOf(0)[0];
        const glm::vec3 from{bird.x + 20.0f, 1.6f, bird.z};
        step({{from, from + (bird - from) * 3.0f}});
        REQUIRE_FALSE(land.wildlife.TakeStruck().empty());
        std::vector<glm::vec3> last = land.wildlife.BirdsOf(0);
        for (int frame = 0; frame < 60 * 9; ++frame)
        {
            step({});
            const std::vector<glm::vec3> now = land.wildlife.BirdsOf(0);
            for (size_t k = 0; k < now.size(); ++k)
            {
                REQUIRE(glm::distance(now[k], last[k]) < 75.0f * dt);
            }
            last = now;
        }
        CHECK(last[0].y < 0.5f);
        CHECK(glm::distance(land.wildlife.FlockCentres()[0], centre) > 25.0f);
    }
}

TEST_CASE("What grows on the sea's floor stands on it, in no more than can be drawn", "[wildlife][seafloor]")
{
    SeaFloor::Ground ground;
    ground.reach = 170.0f;
    ground.surface = 0.0f;
    ground.clear = [](const glm::vec2&, float) { return true; };
    ground.height = [](float x, float z) { return -20.0f + 0.5f * std::sin(x * 0.05f) * std::cos(z * 0.05f); };
    size_t vertices = 0;
    std::array<size_t, SeaFloor::kStuffs> each{};
    for (const SeaFloor::Cell& cell : SeaFloor::Grow(4u, ground))
    {
        for (size_t k = 0; k < SeaFloor::kStuffs; ++k)
        {
            for (const MeshVertex& vertex : cell.meshes[k].vertices)
            {
                REQUIRE(std::isfinite(vertex.position.x + vertex.position.y + vertex.position.z + vertex.normal.x));
                REQUIRE(vertex.position.y < -0.5f);
                REQUIRE(vertex.position.y > -22.0f);
            }
            each[k] += cell.meshes[k].vertices.size();
            vertices += cell.meshes[k].vertices.size();
        }
    }
    for (const size_t count : each)
    {
        CHECK(count > 1000);
    }
    INFO("cups " << each[0] << ", folds " << each[1] << ", sponge " << each[2] << ", weed " << each[3]);
    CHECK(vertices < 2'200'000);
}

TEST_CASE("A fish pushed straight up stays near level", "[wildlife]")
{
    glm::vec3 way{1.0f, 0.0f, 0.0f};
    for (const glm::vec3 velocity : {glm::vec3(0.0f, 3.0f, 0.0f), glm::vec3(0.02f, 2.0f, -0.01f), glm::vec3(0.5f, -4.0f, 0.5f), glm::vec3(0.0f, 0.0f, 1.0f)})
    {
        way = Wildlife::FishWay(velocity, way);
        CHECK(std::abs(way.y) < 0.36f);
        CHECK(std::abs(glm::length(way) - 1.0f) < 1.0e-4f);
    }
    CHECK(way.z > 0.99f);
}
