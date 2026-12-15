#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Game/Weapons/WeaponTypes.h"

#include <glm/vec3.hpp>

namespace pred
{
// What a round found
struct ShotResult
{
    bool hit = false;
    glm::vec3 position{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    float distance = 0.0f;
    BodyHandle body;
    float damage = 0.0f;
    // Whether what was struck is a fixed surface
    bool surface = false;

    explicit operator bool() const { return hit; }
};

// Traces one round against the world
ShotResult ResolveShot(const PhysicsWorld& physics, const FireEvent& event, BodyHandle ignore = {});

} // namespace pred
