#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{
struct SitePlan;

// A refinery's pumps left leaking: a room slowly filling with gas, until something lights it
struct GasLeak
{
    glm::vec3 at{0.0f}; // the pump's seal
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
    double lit = -1.0e9; // when it last went up

    static constexpr float kFills = 100.0f; // seconds from burnt out to full again
    static constexpr float kLights = 0.3f;  // the least of it that will go up

    static std::vector<GasLeak> Of(const SitePlan& plan);
    // How much gas is in the room, 0 to 1
    float Thick(double clock) const;
    bool Inside(const glm::vec3& p, float margin = 0.0f) const;
    glm::vec3 Middle() const { return (min + max) * 0.5f; }
    // The seal blowing and what lies along the floor; `light` what falls on a place
    void Haze(double clock, const glm::vec3& eye, const std::function<glm::vec3(const glm::vec3&)>& light, std::vector<Sprite>& out) const;
    // It going up, `age` seconds since, from the seal out to the walls
    static constexpr float kBurst = 1.6f;
    void Burst(float age, float thick, std::vector<Sprite>& out) const;
};

} // namespace pred
