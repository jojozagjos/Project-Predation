#pragma once

#include "Engine/Physics/PhysicsWorld.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <functional>
#include <utility>
#include <vector>

namespace pred
{
// How a limp body lies, a piece at a time, as the host sends it
struct LimpPose
{
    glm::vec3 at{0.0f}; // its first piece
    std::vector<glm::vec3> off; // each from there
    std::vector<glm::quat> turn;
    bool Valid() const { return !turn.empty() && off.size() == turn.size(); }
};

// A body gone limp: solids, one a bone, joined as the body is
class LimpBody
{
public:
    LimpBody() = default;
    LimpBody(const LimpBody&) = delete;
    LimpBody& operator=(const LimpBody&) = delete;

    struct Piece
    {
        int bone = -1;
        glm::mat4 frame{1.0f};        // its bone in the world, as it falls
        std::vector<std::vector<glm::vec3>> solids; // what there is of it, in the world
        glm::vec3 start{0.0f};        // or, with too little of that, a rod
        glm::vec3 end{0.0f};
        float radius = 0.1f;
        float mass = 1.0f;
        int parent = -1; // an earlier piece
        PhysicsWorld::SwingTwist joint;
        float grip = 0.9f; // its friction on what it lies on
        float brace = 0.0f; // how hard the joint holds at first, newton metres, over its own friction
        float holds = 0.0f; // and for how long, when not as long as the rest
        glm::vec3 velocity{0.0f};
        glm::vec3 spin{0.0f};
        // Going on as its bone was: that a moment before, and the whole of it at `whole`
        void GoOn(const glm::mat4& before, float seconds, const glm::vec3& whole, float mostOwn, float mostSpin);
        // Folding one way, as a knee does, and stopping straight; `about` in the world
        void Fold(const glm::vec3& above, const glm::vec3& about, float middle);
        glm::vec3 Middle() const;
    };
    // `solid`: too big to be walked through. Its joints give way over `braced` seconds
    void Start(PhysicsWorld& physics, const std::vector<Piece>& pieces, bool solid, float braced = 0.0f);
    // A bone carried on another's
    void Carry(int bone, int on, const glm::mat4& frame, const glm::mat4& onFrame);
    void Stop(PhysicsWorld& physics);
    bool Active() const { return !m_parts.empty(); }

    void Update(PhysicsWorld& physics, float dt);
    // Every bone's frame, put into `frames` by bone
    void Read(std::vector<glm::mat4>& frames) const;
    bool Settled(const PhysicsWorld& physics) const;
    float Age() const { return m_age; }

    // The host's, and going where it says
    LimpPose Pose(const PhysicsWorld& physics) const;
    void Follow(const LimpPose& pose);
    bool Following() const { return m_following; }

    int BoneOf(BodyHandle body) const;
    glm::vec3 Centre() const { return m_parts.empty() ? glm::vec3(0.0f) : m_parts.front().shown.position; }
    void Push(PhysicsWorld& physics, BodyHandle body, const glm::vec3& impulse);
    // Adds to how fast the piece carrying `bone` is going
    void Pull(PhysicsWorld& physics, int bone, const glm::vec3& velocity);
    // How deep water is at a place, its surface there, and how it carries what is in it
    using Water = std::function<float(const glm::vec3& at, float& surface, glm::vec3& current)>;
    void Float(PhysicsWorld& physics, const Water& water, bool sinks, float dt);
    // A place moved out of it, `apart` clear
    glm::vec3 Off(glm::vec3 at, float apart) const;
    // Whether a piece of it is coming down on a place faster than `speed`
    bool ComingDownOn(const PhysicsWorld& physics, const glm::vec3& at, float radius, float speed) const;
    // Where its pieces have hit something, and how hard
    struct Knock
    {
        int bone = -1;
        glm::vec3 at{0.0f};
        float speed = 0.0f;
    };
    std::vector<Knock> TakeKnocks() { return std::exchange(m_knocks, {}); }

private:
    struct Part
    {
        int bone = -1;
        BodyHandle body;
        glm::mat4 offset{1.0f}; // the bone in the body's frame
        glm::vec3 half{0.1f};   // how far it goes each way in its frame
        Transform shown;
        uint32_t joint = 0;
        float friction = 0.0f;
        float brace = 0.0f;
        float holds = 0.0f;
        float falling = 0.0f;
    };
    struct Rider
    {
        int bone = -1;
        int on = -1;
        glm::mat4 offset{1.0f};
    };
    std::vector<Part> m_parts;
    std::vector<Rider> m_riders;
    std::vector<Knock> m_knocks;
    LimpPose m_wanted;
    float m_age = 0.0f;
    float m_braced = 0.0f;
    float m_slowsAfter = 5.0f;
    bool m_following = false;
    bool m_held = false;
    bool m_slowed = false;
    bool m_solid = false;
    bool m_resting = false;
    bool m_afloat = false;
};

} // namespace pred
