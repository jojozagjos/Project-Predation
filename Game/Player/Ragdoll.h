#pragma once

#include "Engine/Animation/Skeleton.h"
#include "Game/World/LimpBody.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
class PhysicsWorld;
struct WaterQuery;

// A person's body gone limp
class Ragdoll
{
public:
    // From the pose as it stands and as it was `seconds` before, moving at `velocity`, and the blow that did it
    void Start(const Skeleton& skeleton, const Pose& pose, const Pose& before, float seconds, const glm::vec3& velocity, const glm::vec3& impulse);
    void Stop();
    bool Active() const { return m_active; }
    bool Settled() const { return m_settled; }
    float Age() const { return m_body.Age(); }

    void Step(PhysicsWorld& physics, float dt);
    // The water it floats in, where there is any
    void SetWater(const WaterQuery* water) { m_water = water; }
    // Writes where every bone lies into a pose
    void ApplyTo(const Skeleton& skeleton, Pose& pose) const;

    // How thick it is at each joint, one per bone
    void SetJointRadii(std::vector<float> radii) { m_jointRadius = std::move(radii); }
    // Where every joint is
    const std::vector<glm::vec3>& Points() const { return m_points; }
    LimpBody& Body() { return m_body; }
    const LimpBody& Body() const { return m_body; }

private:
    void ReadPoints();

    LimpBody m_body;
    PhysicsWorld* m_physics = nullptr;
    std::vector<LimpBody::Piece> m_pieces; // until there is a world to put them in
    std::vector<int> m_carriedBy;          // for a bone with no piece of its own, the bone it goes with
    std::vector<glm::mat4> m_frames;
    std::vector<glm::vec3> m_points;
    std::vector<float> m_jointRadius;
    const WaterQuery* m_water = nullptr;
    bool m_active = false;
    bool m_settled = false;
};

} // namespace pred
