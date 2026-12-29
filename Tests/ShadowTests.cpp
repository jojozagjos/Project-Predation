#include "Engine/Core/Math.h"
#include "Engine/Render/OcclusionBuffer.h"
#include "Engine/Render/ShadowMap.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace pred;

namespace
{
// Where a world point lands in a fitted map, in texels
glm::vec2 TexelOf(const ShadowFit& fit, const glm::vec3& world, float resolution)
{
    const glm::vec4 clip = fit.projection * fit.view * glm::vec4(world, 1.0f);
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    return (ndc * 0.5f + 0.5f) * resolution;
}
} // namespace

TEST_CASE("A shadow map moves in whole texels as the player walks", "[render][shadow]")
{
    // The one thing about a shadow map that cannot be seen in a still picture
    constexpr uint16_t kResolution = 1024;
    constexpr float kRadius = 20.0f;
    constexpr float kDepth = 220.0f;
    const glm::vec3 sun = glm::normalize(glm::vec3(-0.35f, -0.85f, -0.4f));
    const float texel = (kRadius * 2.0f) / static_cast<float>(kResolution);

    const glm::vec3 landmark{3.0f, 1.0f, -2.0f};
    const ShadowFit first = FitShadowMap({0.0f, 1.7f, 0.0f}, sun, kRadius, kDepth, kResolution, false);
    const glm::vec2 firstTexel = TexelOf(first, landmark, kResolution);

    int moves = 0;
    for (int step = 1; step <= 8; ++step)
    {
        const glm::vec3 centre{static_cast<float>(step) * texel * 0.1f, 1.7f, 0.0f};
        const ShadowFit fit = FitShadowMap(centre, sun, kRadius, kDepth, kResolution, false);
        const glm::vec2 now = TexelOf(fit, landmark, kResolution);
        const float drift = glm::length(now - firstTexel);
        INFO("after " << step << " tenths of a texel the landmark moved " << drift << " texels");
        CHECK((drift < 0.01f || std::abs(drift - std::round(drift)) < 0.01f));
        if (drift > 0.01f)
        {
            ++moves;
        }
    }

    const ShadowFit far = FitShadowMap({40.0f, 1.7f, 0.0f}, sun, kRadius, kDepth, kResolution, false);
    CHECK(glm::length(TexelOf(far, landmark, kResolution) - firstTexel) > 1.0f);
    INFO("the map jumped on " << moves << " of the eight sub-texel steps");
}

TEST_CASE("A shadow map still covers what it was aimed at", "[render][shadow]")
{
    constexpr uint16_t kResolution = 1024;
    constexpr float kRadius = 20.0f;
    const glm::vec3 sun = glm::normalize(glm::vec3(-0.35f, -0.85f, -0.4f));
    const glm::vec3 centre{12.0f, 1.7f, -7.0f};
    const ShadowFit fit = FitShadowMap(centre, sun, kRadius, 220.0f, kResolution, false);

    const glm::vec2 middle = TexelOf(fit, centre, kResolution);
    INFO("the centre landed at texel " << middle.x << ", " << middle.y << " of " << kResolution);
    // Within half a texel of the middle of the map
    CHECK(std::abs(middle.x - kResolution * 0.5f) < 1.0f);
    CHECK(std::abs(middle.y - kResolution * 0.5f) < 1.0f);
}

TEST_CASE("What is wholly behind a wall is hidden by it, and nothing that could be seen is", "[render][occlusion]")
{
    const glm::vec3 eye{0.0f, 1.7f, 0.0f};
    const glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection = glm::perspective(glm::radians(70.0f), 16.0f / 9.0f, 0.1f, 1000.0f);
    OcclusionBuffer buffer;
    buffer.Begin(view, projection);
    CHECK_FALSE(buffer.Hides({0.0f, 1.7f, -20.0f}, 0.5f));
    // A wall ten metres wide, five ahead, with a doorway in it
    buffer.Add({-5.0f, 0.0f, -5.2f}, {-0.6f, 3.0f, -5.0f});
    buffer.Add({0.6f, 0.0f, -5.2f}, {5.0f, 3.0f, -5.0f});
    buffer.Add({-0.6f, 2.1f, -5.2f}, {0.6f, 3.0f, -5.0f});
    CHECK(buffer.Hides({-4.0f, 1.5f, -10.0f}, 0.5f));
    CHECK(buffer.Hides({4.0f, 1.5f, -10.0f}, 0.5f));
    CHECK(buffer.Hides(AABB{{2.0f, 0.5f, -12.0f}, {6.0f, 2.0f, -8.0f}}, glm::mat4(1.0f)));
    // Through the doorway, before the wall, in it, past its end, and over it
    CHECK_FALSE(buffer.Hides({0.0f, 1.5f, -10.0f}, 0.5f));
    CHECK_FALSE(buffer.Hides({-4.0f, 1.5f, -3.0f}, 0.5f));
    CHECK_FALSE(buffer.Hides({-4.0f, 1.5f, -5.1f}, 0.2f));
    CHECK_FALSE(buffer.Hides({-5.5f, 1.5f, -5.5f}, 0.6f));
    CHECK_FALSE(buffer.Hides({-3.0f, 6.0f, -10.0f}, 0.5f));
    // A thing with its edge just showing in the doorway
    CHECK_FALSE(buffer.Hides({1.9f, 1.5f, -10.0f}, 0.9f));
    // How far can be seen each way: to the wall's face, and any distance through the doorway or over it
    CHECK(buffer.Deepest(0.25f, 0.3f, 0.48f, 0.52f) == Catch::Approx(5.0f).margin(0.05f));
    CHECK(buffer.Deepest(0.48f, 0.52f, 0.48f, 0.52f) > 1000.0f);
    CHECK(buffer.Deepest(0.25f, 0.5f, 0.48f, 0.52f) > 1000.0f);
    CHECK(buffer.Deepest(0.25f, 0.3f, 0.0f, 0.52f) > 1000.0f);
    // A small window far off, in a wall with no other way through it
    OcclusionBuffer far;
    far.Begin(view, projection);
    far.Add({-20.0f, 0.0f, -150.2f}, {-0.3f, 8.0f, -150.0f});
    far.Add({0.3f, 0.0f, -150.2f}, {20.0f, 8.0f, -150.0f});
    far.Add({-0.3f, 0.0f, -150.2f}, {0.3f, 1.4f, -150.0f});
    far.Add({-0.3f, 2.0f, -150.2f}, {0.3f, 8.0f, -150.0f});
    far.Open({-0.3f, 1.4f, -150.2f}, {0.3f, 2.0f, -150.0f});
    CHECK_FALSE(far.Hides({0.0f, 1.7f, -154.0f}, 0.5f));
    CHECK(far.Hides({-15.0f, 3.0f, -154.0f}, 0.5f));
    // Standing on a floor, what is under it
    OcclusionBuffer floor;
    floor.Begin(glm::lookAt(eye, eye + glm::vec3(0.0f, -0.5f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f)), projection);
    floor.Add({-30.0f, -0.4f, -30.0f}, {30.0f, 0.0f, 30.0f});
    CHECK(floor.Hides({0.0f, -2.0f, -6.0f}, 0.5f));
    CHECK_FALSE(floor.Hides({0.0f, 0.5f, -6.0f}, 0.5f));
}
