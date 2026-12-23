#pragma once

#include "Engine/Animation/Skeleton.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
class PhysicsWorld;
struct WaterQuery;

// A body that has stopped being animated
class Ragdoll
{
public:
    struct Settings
    {
        float gravity = -19.0f;
        float damping = 0.986f;
        float friction = 0.55f;
        float bounce = 0.05f;        // almost none
        int iterations = 8;          // constraint passes per step
        float radius = 0.06f;        // how far a joint keeps off the floor
        float settleSpeed = 0.12f;
        float settleSeconds = 1.2f;
    };

    // Takes the pose as it stands and starts falling from it
    void Start(const Skeleton& skeleton, const Pose& pose, const glm::vec3& impulse);
    void Stop() { m_active = false; }
    bool Active() const { return m_active; }
    bool Settled() const { return m_settled; }
    float Age() const { return m_age; }

    void Step(PhysicsWorld& physics, float dt);
    // The water it floats in, where there is any
    void SetWater(const WaterQuery* water) { m_water = water; }
    // Writes the joint positions back into a pose
    void ApplyTo(const Skeleton& skeleton, Pose& pose);

    // How far each joint keeps off the floor, one per bone
    void SetJointRadii(std::vector<float> radii) { m_jointRadius = std::move(radii); }

    Settings& Tuning() { return m_settings; }
    const Settings& Tuning() const { return m_settings; }
    // Exposed for tests
    const std::vector<glm::vec3>& Points() const { return m_positions; }

private:
    struct Constraint
    {
        int a = 0;
        int b = 0;
        float length = 0.0f;
        // A spacer only pushes apart
        bool pushOnly = false;
    };

    void AddConstraint(int a, int b);
    // A minimum separation
    void AddSpacer(int a, int b, float fraction);

    Settings m_settings;
    std::vector<glm::vec3> m_positions;
    std::vector<glm::vec3> m_previous;
    std::vector<float> m_groundHeight;
    // What the trace last said, as opposed to what the joint is currently standing on
    std::vector<float> m_groundTarget;
    std::vector<float> m_jointRadius;
    // Where each joint was when its floor was last traced
    std::vector<glm::vec3> m_groundSampledAt;
    std::vector<glm::vec3> m_boneFront;
    std::vector<Constraint> m_constraints;
    const WaterQuery* m_water = nullptr;
    float m_age = 0.0f;
    float m_stillFor = 0.0f;
    bool m_active = false;
    bool m_settled = false;
};

} // namespace pred
