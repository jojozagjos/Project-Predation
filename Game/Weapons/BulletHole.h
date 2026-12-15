#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

namespace pred
{
// The shape of a bullet hole, and the laying of one onto whatever it landed on

// How far the whole mark stands off the surface
inline constexpr float kBulletHoleStandOff = 0.0045f;

// The crater, lying in XZ and facing +Y, about five centimetres across
MeshData BuildBulletHoleShape();

struct BulletHolePlacement
{
    // Where the entity goes
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    MeshData mesh;
    // How many vertices found the surface under them
    int conformed = 0;
    int pulledIn = 0;
};

// Lays the shape onto the surface around `at`
BulletHolePlacement ConformBulletHole(const MeshData& shape, const PhysicsWorld& physics,
                                      const glm::vec3& at, const glm::vec3& normal, float spin,
                                      float size);

} // namespace pred
