#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>

namespace pred
{
// The waves on open water
struct Waves
{
    static constexpr int kMost = 10;
    // Each: the way it goes, how long it is (z, metres) and how high
    std::array<glm::vec4, kMost> waves{};
    int count = 0;
    // How sharp the crests are, 0 (smooth swells) to 1
    float steepness = 0.0f;

    // The sea a wind raises
    static Waves Raised(float wind, float angle, float storm, bool openSea, uint32_t seed, bool ocean = false);

    // How far the water that is at rest at `at` (x, z) is moved at `seconds`
    glm::vec3 Moved(const glm::vec2& at, float seconds, float depth = 1.0e9f, float spacing = 0.0f) const;
    // How high the surface is over its level right above `at` (x, z) at `seconds`
    float Rise(const glm::vec2& at, float seconds, float depth = 1.0e9f, float spacing = 0.0f) const;
    // The highest any crest gets (metres over the level), for how much the surface can stand above it
    float Highest() const;
};

} // namespace pred
