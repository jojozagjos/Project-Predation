#pragma once

#include "Game/Creature/CreatureSkin.h"
#include "Game/World/LimpBody.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// A creature's body gone limp
class CreatureRagdoll
{
public:
    struct Fall
    {
        std::vector<glm::mat4> world;  // its bones now
        std::vector<glm::mat4> before; // and `seconds` ago, when known
        float seconds = 0.0f;
        glm::vec3 velocity{0.0f};
        int pushedBone = -1;
        glm::vec3 push{0.0f};
    };
    // `solids`: what there is of it on each bone, in the bone's own frame
    void Start(PhysicsWorld& physics, const CreatureSkin& skin, const std::vector<std::vector<glm::vec3>>& solids, const Fall& fall);
    void Stop(PhysicsWorld& physics) { m_body.Stop(physics); }
    bool Active() const { return m_body.Active(); }

    void Update(PhysicsWorld& physics, float dt);
    const std::vector<glm::mat4>& World() const { return m_world; }
    int BoneOf(BodyHandle body) const { return m_body.BoneOf(body); }
    glm::vec3 Centre() const { return m_body.Centre(); }
    LimpBody& Body() { return m_body; }
    const LimpBody& Body() const { return m_body; }

private:
    LimpBody m_body;
    std::vector<glm::mat4> m_world;
};

} // namespace pred
