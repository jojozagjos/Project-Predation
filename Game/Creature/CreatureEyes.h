#pragma once

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
// How brightly a point on the front of a creature's eye glows (0 to 1), its lamp's colour times this
inline float EyeGlowLevel(float across, float high, float pupilWidth = 0.13f)
{
    const float r = std::min(std::sqrt(across * across + high * high), 1.0f);
    const float angle = std::atan2(high, across);
    const float fibres = 0.2f * std::sin(angle * 17.0f + r * 9.0f) * std::sin(angle * 7.0f - 3.0f) + 0.08f * std::sin(angle * 29.0f);
    const float ring = 0.5f * std::exp(-((r - 0.27f) / 0.12f) * ((r - 0.27f) / 0.12f));
    float level = (0.42f + fibres * glm::smoothstep(0.15f, 0.4f, r) + ring) * (1.0f - 0.85f * glm::smoothstep(0.68f, 1.0f, r));
    const float pupil = std::exp(-(across * across) / (pupilWidth * pupilWidth)) * glm::smoothstep(0.98f, 0.5f, std::abs(high));
    level *= 1.0f - 0.95f * pupil;
    return std::clamp(level, 0.0f, 1.0f);
}

// An eye turned from `facing` towards `wanted`, no further than it goes in its socket
inline glm::vec3 TurnedEye(const glm::vec3& facing, const glm::vec3& wanted, float most)
{
    const float cosine = std::clamp(glm::dot(facing, wanted), -1.0f, 1.0f);
    const float angle = std::acos(cosine);
    const glm::vec3 side = wanted - facing * cosine;
    if (angle < 1.0e-3f || glm::length(side) < 1.0e-4f)
    {
        return facing;
    }
    const float turned = most * std::tanh(angle / most);
    return facing * std::cos(turned) + glm::normalize(side) * std::sin(turned);
}

} // namespace pred
