#pragma once

#include <functional>

#include "Engine/Physics/PhysicsWorld.h"
#include "Game/Creature/CreatureSkin.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// A creature's body gone limp
class CreatureRagdoll
{
public:
    CreatureRagdoll() = default;
    CreatureRagdoll(const CreatureRagdoll&) = delete;
    CreatureRagdoll& operator=(const CreatureRagdoll&) = delete;

    // Starts from `world`
    void Start(PhysicsWorld& physics, const CreatureSkin& skin, const std::vector<glm::mat4>& world,
               const glm::vec3& velocity, int pushedBone, const glm::vec3& push);
    void Stop(PhysicsWorld& physics);
    bool Active() const { return !m_parts.empty(); }

    // Reads every bone back from the physics
    void Update(const PhysicsWorld& physics);
    const std::vector<glm::mat4>& World() const { return m_world; }
    // Whether it has come to rest, when there is nothing left to read back
    bool Settled(const PhysicsWorld& physics) const;

    bool Owns(BodyHandle body) const;
    int BoneOf(BodyHandle body) const;
    glm::vec3 Centre() const;
    void Push(PhysicsWorld& physics, BodyHandle body, const glm::vec3& impulse);
    // Adds to how fast the part carrying `bone` is moving
    void Pull(PhysicsWorld& physics, int bone, const glm::vec3& velocity);
    // In water: each part under it buoyed up
    void Float(PhysicsWorld& physics, const std::function<float(const glm::vec3&, float&)>& water, bool sinks, float dt);

private:
    struct Part
    {
        int bone = -1;
        BodyHandle body;
        float halfLength = 0.0f;
    };
    std::vector<Part> m_parts;
    std::vector<uint32_t> m_joints;
    std::vector<glm::mat4> m_world;
    // For a bone without a capsule
    std::vector<int> m_carrier;
    std::vector<glm::mat4> m_onCarrier;
    std::vector<int> m_partOf; // bone to part, -1 for none
};

} // namespace pred
