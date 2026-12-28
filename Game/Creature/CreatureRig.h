#pragma once

#include "Game/Creature/CreatureAnatomy.h"
#include "Game/Creature/CreatureSkin.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <array>
#include <functional>
#include <utility>
#include <vector>

namespace pred
{
// Something the body is doing with its limbs and head beyond walking about, and how far through it
enum class RigAction : uint8_t
{
    None,
    Swipe,
    Lunge,
    Bite,   // the head drawn back and snapped forward
    Grab,
    Carry,
    Roar,   // head up, jaw wide
    Bash,
    Feed,
    Sleep,   // lain down asleep
    Stagger, // knocked off its stride
    Rear,    // up on its hind legs at somebody, forelimbs beating
    Shake,   // shaking itself from end to end
    Scratch, // a forelimb at its own face
    Paw,     // raking the ground before it goes
    Stretch, // its front down, its mouth wide
    Take,    // down to something lying there and up again, in its jaws (side 1) or its hand (-1)
    Tend,    // working at its own bad leg with its mouth
    Listen,  // drawn up, its head cocked one way and then the other
    Cast,    // its nose along the ground, side to side
    Rock,    // its weight swung from side to side, its head low
    Count
};

const char* RigActionName(RigAction action);

// Everything the pose is made from, each frame
struct RigInput
{
    glm::vec3 position{0.0f}; // its feet, in the world
    float yaw = 0.0f;
    // What it is standing on, as the turn from the world's up to its own
    glm::quat surface{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 velocity{0.0f}; // metres a second, in the world
    float crouch = 0.0f;      // 0 to 1: how low it is creeping
    float squeeze = 0.0f;
    float windup = 0.0f;      // 0 to 1: gathering itself to strike
    float upright = 0.0f;
    float speak = 0.0f;       // 0 to 1: how loud what it is saying is, this moment
    float duck = 0.0f;        // 0 to 1: how far it stoops to get under something
    float hurt = 0.0f;        // 0 to 1: how badly, so that it goes lame on a leg
    RigAction action = RigAction::None;
    float actionPhase = 0.0f;   // 0 to 1 through the action
    int actionSide = 1;         // which arm, for a swipe
    glm::vec3 actionTarget{0.0f}; // where in the world the action is aimed
    // How thick what it takes is where its jaws close, 0 for nothing, and whether they have closed on it
    float bite = 0.0f;
    bool bitten = false;
    bool look = false;
    glm::vec3 lookAt{0.0f};     // where in the world it is looking
    // How far through a jump it is, 0 on the ground
    float airborne = 0.0f;
    float time = 0.0f;
    float dt = 0.0f;
    // The height of the ground under a point, looking down from `from` no further than `drop`
    std::function<bool(const glm::vec3& from, float drop, float& height)> ground;
    // The same, along any line, for a body on a wall or a ceiling
    std::function<bool(const glm::vec3& from, const glm::vec3& direction, float reach, glm::vec3& hit)> probe;
    // The same for its head and neck, doors met as walls are (without it, `probe`)
    std::function<bool(const glm::vec3& from, const glm::vec3& direction, float reach, glm::vec3& hit)> headProbe;
};

// How one creature carries itself, from its seed
struct CreatureManner
{
    enum class Start : uint8_t
    {
        Recoil,  // up and back
        Flatten, // down to the ground
        Rise,    // drawn up tall
        Shiver,
        Count
    };
    Start start = Start::Recoil;
    bool paces = false;     // both legs of a side together, where most take them crosswise
    float carriage = 0.0f;  // how high it holds its head going about, in radians
    float ride = 0.0f;      // how high it holds its body, as a share of its hips' height
    float cadence = 1.0f;   // how long its steps take
    float stepLift = 1.0f;  // how high it picks its feet up
    float waddle = 0.0f;    // over onto the feet that are down
    float slink = 0.0f;     // its back winding with its steps
    float nod = 0.0f;       // its head going with them
    float glance = 0.12f;   // how far it looks about it, standing
    float glanceRate = 1.0f;
    bool snaps = false;     // from one thing to the next, not sweeping round
    float shifts = 1.0f;    // how much it moves its weight about
    static CreatureManner FromSeed(uint32_t seed);
};

// The body's procedural animation
class CreatureRig
{
public:
    void Init(const CreatureAnatomy& anatomy, const CreatureSkin& skin, const glm::vec3& position, float yaw);
    void Update(const RigInput& input);
    // Something hit it
    void Flinch(int bone, const glm::vec3& direction, float strength);

    // Taken by surprise, in its own way
    void Startle(float strength);
    const CreatureManner& Manner() const { return m_manner; }

    // The highest its hips, its shoulders and its head come, in the world
    const std::array<glm::vec3, 3>& Tops() const { return m_tops; }
    // Each bone's frame now, in the creature's own frame
    const std::vector<glm::mat4>& Bones() const { return m_bones; }
    // From the creature's own frame to the world
    const glm::mat4& Root() const { return m_root; }
    // Between its jaws, in the creature's own frame: forward out of its mouth, up to its palate
    const glm::mat4& Bite() const { return m_bite; }
    // How far from the hinge of its jaw that is
    float BiteAt() const { return m_biteAt; }
    // In the palm of its right hand, the same way: along its fingers, across them, and out of the palm
    const glm::mat4& Hand() const { return m_hand; }
    // The bones' skinning matrices
    const std::vector<glm::mat4>& Skinning() const { return m_skinning; }

    struct Foot
    {
        glm::vec3 planted{0.0f}; // in the world
        bool stepping = false;
        float progress = 0.0f;
        float duration = 0.25f;
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        float yaw = 0.0f;       // which way it pointed when put down
        float fromYaw = 0.0f;
        float toYaw = 0.0f;
        int group = 0;          // feet in the same group step together
        bool reaching = false;
        float down = 1.0f;
        // Placed slowly, as feeding places it
        glm::vec3 gentleAt{0.0f};
        float gentle = 0.0f;
        // How far round the limb its elbow or knee has been swung
        float twist = 0.0f;
        float twistWanted = 0.0f;
        // Where its end was meant to be last, how far off that it was still being drawn, and which way its joint, its end and its palm were
        glm::vec3 meant{0.0f};
        glm::vec3 off{0.0f};
        glm::vec3 pole{0.0f};
        glm::vec3 toe{0.0f};
        glm::vec3 across{0.0f};
        bool drawn = false;
    };
    const std::vector<Foot>& Feet() const { return m_feet; }
    // Where a foot has come down since the last time anybody asked
    std::vector<glm::vec3> TakeFootfalls() { return std::exchange(m_footfalls, {}); }
    // How far its body is leaning away from what its head is up against, in the world
    glm::vec3 Shoved() const { return glm::mat3(m_root) * glm::vec3(m_shove.x, 0.0f, m_shove.y); }
    // From where its neck leaves its body to its nose
    float NeckOut() const { return m_neckOut; }
    // How far the head is turned from straight ahead, in radians, for the inspector
    float HeadTurn() const { return m_headYaw; }

private:
    void PlaceFeet(const RigInput& input, float legScale);

    const CreatureAnatomy* m_anatomy = nullptr;
    const CreatureSkin* m_skin = nullptr;
    CreatureAnatomy::RestPose m_rest;
    std::vector<glm::mat4> m_bones;
    std::array<glm::vec3, 3> m_tops{};
    std::vector<glm::mat4> m_skinning;
    glm::mat4 m_root{1.0f};
    glm::mat4 m_bite{1.0f};
    float m_biteAt = 0.1f;
    glm::mat4 m_hand{1.0f};
    std::vector<Foot> m_feet;
    std::vector<glm::vec3> m_footfalls;
    float m_lastYaw = 0.0f;
    float m_turnRate = 0.0f;  // radians a second, smoothed
    float m_bend = 0.0f;      // how far the spine is bent into a turn
    float m_stride = 0.0f;    // metres walked, for the bob
    bool m_galloping = false; // its front feet and its back feet by turns
    float m_rock = 0.0f;      // its front up and down with that
    float m_lean = 0.0f;      // over into a turn
    float m_brace = 0.0f;     // back on its haunches stopping, down in front setting off
    float m_lastPace = 0.0f;
    float m_lift = 0.0f;      // the body's height above its feet, smoothed
    float m_pitch = 0.0f;     // tipped up a slope or a stair
    float m_upright = 0.0f;   // this frame's RigInput::upright
    float m_headYaw = 0.0f;
    float m_headPitch = 0.0f;
    // Keeping its head out of walls: turned aside and lifted, its body leant away in its own frame, and the neck drawn in a little
    glm::vec2 m_aside{0.0f};
    glm::vec2 m_shove{0.0f};
    float m_shorter = 0.0f;
    float m_neckOut = 0.0f;
    // How far down over something it is eating it has got, and how far its mouth is in it
    float m_feed = 0.0f;
    // Its weight coming down onto each foot as it is put down
    float m_weightDip = 0.0f;
    float m_weightDipSpeed = 0.0f;
    float m_standingSide = 0.0f;
    CreatureManner m_manner;
    float m_foreSide = 0.0f; // which of its foremost feet is down
    float m_startled = 0.0f; // 1 as it is startled, away to 0
    float m_startStrength = 0.0f;
    float m_sleep = 0.0f;
    // Vertices on the skin of its trunk, and how far it is let down to rest on them
    std::vector<uint32_t> m_trunk;
    float m_restDown = 0.0f;
    float m_restTip = 0.0f; // and tipped, so both ends of it lie on the ground
    float m_bellyUp = 0.0f; // how far off the ground it was, standing
    float m_feedReach = 0.0f;
    // Where its mouth is going, eased, in the world
    glm::vec3 m_feedAt{0.0f};
    float m_twitchAt = 1.0f;
    float m_twitchUntil = 0.0f;
    glm::vec2 m_twitch{0.0f};
    // Life: how uncanny its moving is, from its seed
    float m_strange = 0.0f;
    float m_exertion = 0.0f;
    float m_breath = 0.0f; // how far through its breaths, in radians
    float m_lame = 0.0f;
    int m_lameLeg = -1;
    float m_tilt = 0.0f;
    float m_tiltWanted = 0.0f;
    float m_tiltUntil = 0.0f;
    float m_nextTiltAt = 2.0f;
    float m_stillUntil = -1.0f;
    float m_nextStillAt = 12.0f;
    float m_shudderUntil = -1.0f;
    float m_nextShudderAt = 20.0f;
    float m_sniffUntil = -1.0f;
    float m_nextSniffAt = 5.0f;
    uint32_t m_random = 1;
    // The tail, as points in the world swinging after the body
    std::vector<glm::vec3> m_tailPoints;
    std::vector<glm::vec3> m_tailVelocity;
    // A flinch: how far the chest and head are knocked, and how fast that is changing
    glm::vec3 m_flinch{0.0f};
    glm::vec3 m_flinchVelocity{0.0f};
    bool m_initialised = false;
};

} // namespace pred
