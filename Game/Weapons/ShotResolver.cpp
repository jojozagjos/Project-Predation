#include "Game/Weapons/ShotResolver.h"

#include <glm/geometric.hpp>

namespace pred
{
ShotResult ResolveShot(const PhysicsWorld& physics, const FireEvent& event, BodyHandle ignore)
{
    ShotResult result;
    if (event.range <= 0.0f || glm::length(event.direction) < 1e-6f)
    {
        return result;
    }

    const RayHit hit = physics.RayCast(event.origin, event.direction, event.range);
    if (!hit || hit.body == ignore)
    {
        return result;
    }

    result.hit = true;
    result.position = hit.position;
    result.normal = hit.normal;
    result.distance = hit.distance;
    result.body = hit.body;
    result.damage = event.damage;
    // Level geometry, as far as this knows
    result.surface = true;
    return result;
}

} // namespace pred
