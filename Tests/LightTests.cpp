#include "Engine/Render/Mesh.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/LevelLights.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <vector>

using namespace pred;

TEST_CASE("A lamp's mood is the same on every machine at the same moment", "[lights]")
{
    for (const LightMood mood : {LightMood::Steady, LightMood::Flicker, LightMood::Failing, LightMood::Dead,
                                 LightMood::Pulse})
    {
        for (float t = 0.0f; t < 30.0f; t += 0.37f)
        {
            const float a = LevelLights::MoodLevel(mood, 1234u, t);
            const float b = LevelLights::MoodLevel(mood, 1234u, t);
            INFO(LightMoodName(mood) << " at " << t);
            REQUIRE(a == b);
            REQUIRE(a >= 0.0f);
            REQUIRE(a <= 1.0f);
        }
    }
}

TEST_CASE("Each mood behaves as its name says", "[lights]")
{
    // Sampled over two minutes at sixty a second
    const auto sample = [](LightMood mood, uint32_t seed)
    {
        std::vector<float> levels;
        for (int i = 0; i < 60 * 120; ++i)
        {
            levels.push_back(LevelLights::MoodLevel(mood, seed, static_cast<float>(i) / 60.0f));
        }
        return levels;
    };
    const auto fractionBelow = [](const std::vector<float>& levels, float line)
    {
        int count = 0;
        for (const float level : levels)
        {
            count += level < line ? 1 : 0;
        }
        return static_cast<float>(count) / static_cast<float>(levels.size());
    };

    // Steady is always on, dead always off
    CHECK(fractionBelow(sample(LightMood::Steady, 1u), 1.0f) == 0.0f);
    CHECK(fractionBelow(sample(LightMood::Dead, 1u), 0.001f) == 1.0f);
    // A flickering lamp is mostly on, and does dip
    const std::vector<float> flicker = sample(LightMood::Flicker, 7u);
    CHECK(fractionBelow(flicker, 0.6f) > 0.002f);
    CHECK(fractionBelow(flicker, 0.6f) < 0.12f);
    // A failing one is mostly off, and does come on
    const std::vector<float> failing = sample(LightMood::Failing, 7u);
    CHECK(fractionBelow(failing, 0.05f) > 0.6f);
    CHECK(fractionBelow(failing, 0.05f) < 0.97f);
    // A pulse never goes out and never stays still
    const std::vector<float> pulse = sample(LightMood::Pulse, 7u);
    CHECK(fractionBelow(pulse, 0.25f) == 0.0f);
    CHECK(fractionBelow(pulse, 0.6f) > 0.2f);
}

TEST_CASE("A circuit without power puts its lamps out, and emergency lamps stay lit", "[lights]")
{
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    LevelLights lights;
    lights.Add(scene, meshes, LightKind::Ceiling, LightMood::Steady, {0.0f, 3.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1);
    lights.Add(scene, meshes, LightKind::Wall, LightMood::Steady, {4.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 1);
    lights.Add(scene, meshes, LightKind::Emergency, LightMood::Steady, {8.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 1);
    lights.Add(scene, meshes, LightKind::Ceiling, LightMood::Dead, {0.0f, 3.0f, 8.0f}, {0.0f, -1.0f, 0.0f}, 2);

    std::vector<PunctualLight> lit;
    lights.Update(scene, 1.0f);
    lights.Gather(lit);
    CHECK(lit.size() == 3); // the dead one gives no light

    lights.SetPowered(1, false);
    CHECK_FALSE(lights.Powered(1));
    lights.Update(scene, 2.0f);
    lit.clear();
    lights.Gather(lit);
    REQUIRE(lit.size() == 1);
    CHECK(lit.front().color.r > lit.front().color.g * 3.0f); // what is left is the red one

    // A dark lamp's fitting is dark
    const MeshRenderer* ceiling = scene.GetMeshRenderer(lights.Lights()[0].fitting);
    REQUIRE(ceiling != nullptr);
    CHECK(ceiling->material.emissive.r == 0.0f);

    lights.SetPowered(1, true);
    lights.Update(scene, 3.0f);
    lit.clear();
    lights.Gather(lit);
    CHECK(lit.size() == 3);
}

TEST_CASE("A lamp is put in the cells of the view its light reaches, and in none it does not", "[light][cluster]")
{
    // Looking down -z from the origin, with a 90 degree view
    const glm::mat4 view = glm::lookAtRH(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(90.0f), 16.0f / 9.0f, 0.1f, 300.0f);
    constexpr int kAcross = SceneRenderer::kClusterAcross;
    constexpr int kUp = SceneRenderer::kClusterUp;
    const auto column = [&](int cell) { return cell % kAcross; };
    const auto row = [&](int cell) { return (cell / kAcross) % kUp; };
    const auto slice = [&](int cell) { return cell / (kAcross * kUp); };
    std::vector<int> cells;

    // A small lamp dead ahead, ten metres off
    SceneRenderer::ClusterCells(view, projection, {0.0f, 0.0f, -10.0f}, 0.5f, false, {}, {}, cells);
    REQUIRE_FALSE(cells.empty());
    const float perLog = static_cast<float>(SceneRenderer::kClusterSlices) / std::log(SceneRenderer::kClusterFar / SceneRenderer::kClusterNear);
    const int tenMetres = static_cast<int>(std::floor(std::log(10.0f / SceneRenderer::kClusterNear) * perLog));
    for (const int cell : cells)
    {
        CHECK(column(cell) >= kAcross / 2 - 1);
        CHECK(column(cell) <= kAcross / 2);
        CHECK(std::abs(slice(cell) - tenMetres) <= 1);
    }

    // Off to the right
    SceneRenderer::ClusterCells(view, projection, {6.5f, 0.0f, -8.0f}, 0.5f, false, {}, {}, cells);
    REQUIRE_FALSE(cells.empty());
    for (const int cell : cells)
    {
        CHECK(column(cell) > kAcross / 2);
    }

    // Wholly behind the camera
    SceneRenderer::ClusterCells(view, projection, {0.0f, 0.0f, 6.0f}, 1.0f, false, {}, {}, cells);
    CHECK(cells.empty());

    // Round the camera itself
    SceneRenderer::ClusterCells(view, projection, glm::vec3(0.0f), 3.0f, false, {}, {}, cells);
    int nearest = 0;
    for (const int cell : cells)
    {
        nearest += slice(cell) == 0 ? 1 : 0;
    }
    CHECK(nearest == kAcross * kUp);

    SceneRenderer::ClusterCells(view, projection, {4.0f, 0.0f, -1.0f}, 4.5f, false, {}, {}, cells);
    REQUIRE_FALSE(cells.empty());
    int farLeft = 0;
    for (const int cell : cells)
    {
        farLeft += (column(cell) == 0 && slice(cell) > SceneRenderer::kClusterSlices / 2) ? 1 : 0;
    }
    CHECK(farLeft == 0);
    CHECK(cells.size() < static_cast<size_t>(kAcross * kUp * SceneRenderer::kClusterSlices / 2));

    // Kept in its room, no further than the room goes
    SceneRenderer::ClusterCells(view, projection, {0.0f, 0.0f, -20.0f}, 12.0f, false, {}, {}, cells);
    const size_t open = cells.size();
    SceneRenderer::ClusterCells(view, projection, {0.0f, 0.0f, -20.0f}, 12.0f, true, {-2.0f, -2.0f, -22.0f}, {2.0f, 2.0f, -18.0f}, cells);
    CHECK_FALSE(cells.empty());
    CHECK(cells.size() < open / 4);
    // The same in lots of slices as all at once
    std::vector<int> lots;
    for (int from = 0; from < SceneRenderer::kClusterSlices; from += 4)
    {
        std::vector<int> some;
        SceneRenderer::ClusterCells(view, projection, {0.0f, 0.0f, -20.0f}, 12.0f, true, {-2.0f, -2.0f, -22.0f}, {2.0f, 2.0f, -18.0f}, some, from, from + 4);
        lots.insert(lots.end(), some.begin(), some.end());
    }
    CHECK(lots == cells);

    // Kept in a box that ends before the view
    SceneRenderer::ClusterCells(view, projection, {0.0f, 0.0f, -5.0f}, 5.0f, true, {-1.0f, -1.0f, 1.0f}, {1.0f, 1.0f, 3.0f}, cells);
    CHECK(cells.empty());
}

TEST_CASE("A lamp kept ready is made another where it is wanted, and put out where it is not", "[lights]")
{
    LevelLights lights;
    const int lamp = lights.AddLamp({0.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, 7);
    lights.AddLamp({0.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, glm::vec3(1.0f), 10.0f, 8.0f, 60.0f, 90.0f, 1);
    lights.SetPowered(7, false);
    Scene scene;
    std::vector<PunctualLight> lit;
    lights.Update(scene, 1.0f);
    lights.Gather(lit);
    CHECK(lit.size() == 1);

    // Aimed somewhere else, coloured, and put on a circuit with power
    lights.Retune(lamp, {20.0f, 9.0f, -3.0f}, {1.0f, -1.0f, 0.0f}, {1.0f, 0.7f, 0.3f}, 40.0f, 18.0f, 70.0f, 120.0f, 1);
    lights.Update(scene, 2.0f);
    lit.clear();
    lights.Gather(lit);
    REQUIRE(lit.size() == 2);
    CHECK(lit[0].position == glm::vec3(20.0f, 9.0f, -3.0f));
    CHECK(std::abs(glm::length(lit[0].direction) - 1.0f) < 1e-4f);
    CHECK(lit[0].range == 18.0f);
    CHECK(lit[1].position == glm::vec3(0.0f, 5.0f, 0.0f));

    // Back on a dead circuit
    lights.Retune(lamp, {0.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, glm::vec3(0.0f), 0.0f, 1.0f, 60.0f, 90.0f, 7);
    lights.Update(scene, 3.0f);
    lit.clear();
    lights.Gather(lit);
    CHECK(lit.size() == 1);
}

TEST_CASE("A failing lamp dark for the moment is still gathered, giving no light, so it keeps its shadow", "[lights]")
{
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    LevelLights lights;
    lights.Add(scene, meshes, LightKind::Ceiling, LightMood::Failing, {0.0f, 3.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1);
    // A moment when it is out
    float when = -1.0f;
    for (float t = 0.0f; t < 60.0f && when < 0.0f; t += 0.05f)
    {
        lights.Update(scene, t);
        if (lights.Lights()[0].level <= 0.0f)
        {
            when = t;
        }
    }
    REQUIRE(when >= 0.0f);
    std::vector<PunctualLight> lit;
    lights.Gather(lit);
    REQUIRE(lit.size() == 1);
    CHECK(lit[0].intensity == 0.0f);
    CHECK(lit[0].shadowKey != 0u);
}

TEST_CASE("A lamp packed for the shader is where it was, and reaches no less far", "[render][lights]")
{
    for (const glm::vec3& at : {glm::vec3(0.0f), glm::vec3(12.34f, -5.6f, 78.9f), glm::vec3(-400.0f, 30.0f, 211.0f), glm::vec3(700.0f, 0.0f, 0.0f)})
    {
        for (const float range : {0.5f, 7.0f, 20.0f, 90.0f})
        {
            const std::array<uint16_t, 4> packed = SceneRenderer::PackReference(at, range, 300);
            CHECK(packed[3] / 128 == 300);
            const float reach = static_cast<float>(packed[3] % 128) * 0.25f;
            glm::vec3 back;
            for (int c = 0; c < 3; ++c)
            {
                back[c] = (static_cast<float>(packed[static_cast<size_t>(c)]) / 65535.0f - 0.5f) * 1024.0f;
            }
            // The longest reach the shader takes for any at all
            CHECK((reach > 31.7f || reach >= range + glm::distance(back, at)));
        }
    }
}
