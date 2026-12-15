#pragma once

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

namespace pred
{
// Analytic two-bone inverse kinematics
struct TwoBoneIKResult
{
    glm::vec3 rootPosition{0.0f};
    glm::vec3 jointPosition{0.0f};
    glm::vec3 endPosition{0.0f};
    bool reachedTarget = false;
};

// `poleDirection` decides which way the joint bends
TwoBoneIKResult SolveTwoBoneIK(const glm::vec3& root, const glm::vec3& target,
                               const glm::vec3& poleDirection, float upperLength, float lowerLength);

// Rotation that points `localForward` at `direction`, keeping roll under control by referencing `up`
glm::quat LookRotation(const glm::vec3& direction, const glm::vec3& up = glm::vec3(0.0f, 1.0f, 0.0f));

// Rotation taking `from` onto `to`, both assumed non-zero
glm::quat RotationBetween(const glm::vec3& from, const glm::vec3& to);

// Rotation whose local +Y runs along `along`, with local -Z turned as close to `forward` as it can
glm::quat AlignYWithRoll(const glm::vec3& along, const glm::vec3& forward);

// Frame-rate independent smoothing, matching the convention used by the player camera
float SmoothTowards(float value, float target, float speed, float dt);
glm::vec3 SmoothTowards(const glm::vec3& value, const glm::vec3& target, float speed, float dt);

} // namespace pred
