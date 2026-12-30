#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Player/DroneRig.h"
#include "Game/Player/PlayerTypes.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <utility>
#include <vector>

namespace pred
{
// The CIRRA support drone a player goes on in once their body is dead
class SupportDrone
{
public:
    // How it is driven this tick
    struct Controls
    {
        glm::vec2 move{0.0f};
        float lookYaw = 0.0f;
        float lookPitch = 0.0f;
        bool rightItself = false;
        // Off the ground, or off a wall it holds on to
        bool jump = false;
        bool fast = false;
        // Up under water, for as long as it is held
        bool rise = false;
        // Down under water, or letting go of a wall
        bool sink = false;
        // As fast as a person swims
        float swimSpeed = 1.9f;
        float swimFast = 2.8f;
        // Whether there is water where it is, how far its middle is under it, and where the top of that is
        bool inWater = false;
        float underBy = 0.0f;
        float surface = 0.0f;
        // Nothing weighs anything where it is
        bool weightless = false;
        // What it can climb that nothing else walks into
        const std::vector<Ladder>* ladders = nullptr;
    };

    static constexpr float kMaxHealth = 100.0f;
    static constexpr float kRebootSeconds = 10.0f;
    static constexpr float kHealthAfterReboot = 60.0f;
    // How far its camera tips up or down on its mast
    static constexpr float kMostPitchDegrees = 70.0f;

    // Coming out of a dock: its hatch down, its cradle out, the drone unfolding on it, let go, and awake
    static constexpr float kHatchAt = 0.4f;
    static constexpr float kCradleAt = 1.7f;
    static constexpr float kUnfoldAt = 3.3f;
    static constexpr float kLetGoAt = 5.1f;
    static constexpr float kAwakeAt = 7.2f;
    // How far out the cradle carries it
    static constexpr float kCradleReach = 0.58f;
    // How far a dock's hatch and cradle are out at a moment, 0 to 1
    static float HatchOpen(float at);
    static float CradleOut(float at);
    // Standing on its dock's tray, or not clear of it yet
    bool OnTray() const { return m_dock >= 0 && m_deployAt < kLetGoAt + 0.26f; }
    const DroneRig& Rig() const { return m_rig; }

    bool Active() const { return m_active; }
    void Deploy(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const glm::vec3& at, float yaw);
    // From where it is stowed in a dock, which it comes out of towards `out`
    void DeployFrom(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const glm::vec3& stowed, float yaw, const glm::vec3& out, int dock);
    void DeployProxy(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const glm::vec3& at,
                     const glm::quat& rotation, DroneForm form = DroneForm::Drive);
    bool IsProxy() const { return m_proxy; }
    // Its head and the mast under it, which its own camera is in
    void SetHeadHidden(Scene& scene, bool hidden);
    void Remove(Scene& scene, PhysicsWorld& physics);

    // Before the physics step
    void Step(PhysicsWorld& physics, const Controls& controls, float dt);
    // After it: where the body is, onto the drawn pieces
    void UpdateVisual(Scene& scene, PhysicsWorld& physics, float dt);

    // Carried along at a place, its driver looking about: the shuttle takes it up when it leaves
    void Carry(PhysicsWorld& physics, const glm::vec3& at, const glm::quat& rotation, float lookYaw, float lookPitch);

    // Under water, it swims (Step)
    bool Swimming() const { return m_swimming; }
    // Holding on to a wall or a ceiling
    bool Clinging() const { return m_clinging; }
    DroneForm Form() const { return m_form; }
    // How much of what falls has settled on it (Material::weathering)
    void SetSettled(Scene& scene, float settled);
    // Not its driver's yet
    bool Deploying() const { return m_deployAt < kAwakeAt; }
    // How far into coming out it is, in seconds, up to kAwakeAt
    float DeployAt() const { return m_deployAt; }
    // The dock it comes out of, or -1
    int Dock() const { return m_dock; }
    // How far the picture has gone from outside into its own camera, 0 to 1
    float InsideShare() const;
    // Feet put down since last asked
    int TakeSteps() { return m_rig.TakeSteps(); }
    // How hard its body has run into something since last asked, in metres a second
    float TakeKnock() { return std::exchange(m_knock, 0.0f); }

    // Struck by something
    void Hit(PhysicsWorld& physics, const glm::vec3& impulse, float damage);

    // A proxy's pose and state, from its owner
    void SetPose(const glm::vec3& position, const glm::quat& rotation, float headYaw, float headPitch);
    void SetStatus(float health, float rebootLeft);
    void SetForm(DroneForm form, float deployAt, int dock);

    glm::vec3 Position() const { return m_position; }
    glm::quat Rotation() const { return m_rotation; }
    BodyHandle Body() const { return m_body; }
    float Health() const { return m_health; }
    float RebootLeft() const { return m_rebootLeft; }
    float HeadYaw() const { return m_headYaw; }
    float HeadPitch() const { return m_headPitch; }
    bool Disabled() const { return m_rebootLeft > 0.0f; }
    // 0 just shut down, 1 back
    float RebootProgress() const { return Disabled() ? 1.0f - m_rebootLeft / kRebootSeconds : 1.0f; }
    // On its back or its side
    bool Upended() const { return m_upendedFor > 0.8f; }

    // Where its camera is and how it looks, for the picture
    glm::vec3 Eye() const;
    glm::mat4 ViewMatrix() const;
    // The same, watched from outside while it comes out
    glm::mat4 Picture(glm::vec3& eye) const;
    glm::vec3 LookDirection() const;
    // Drawn, and seeing, from where what it stands in has gone, until the next UpdateVisual
    void Ride(Scene& scene, const glm::mat4& moved);
    glm::vec3 ShownPosition() const { return m_ridden + m_ride * m_position; }

    // The light on its mast, which its driver switches
    bool lightOn = false;

private:
    void Build(Scene& scene, MeshLibrary& meshes, const Transform& transform);
    void Watch(const PhysicsWorld& physics, const glm::vec3& way);
    void StepDeploying(PhysicsWorld& physics, float dt);
    void Cling(PhysicsWorld& physics, const Controls& controls, float dt);
    void Fly(PhysicsWorld& physics, const Controls& controls, glm::vec3 velocity, glm::vec3 spin, float dt);
    void HoldOn(const glm::vec3& up);
    // The first thing it could hold on to that way: what does not move, and ladders
    RayHit Cast(const PhysicsWorld& physics, const glm::vec3& from, const glm::vec3& way, float reach) const;
    glm::vec3 HeadPivot() const;
    // Which way its driver looks, up and down as well
    glm::vec3 Look() const;
    // Whether its camera hangs level, whatever its body does
    bool HangsLevel() const;
    glm::vec3 WatchedAt() const { return m_position + glm::vec3(0.0f, 0.06f, 0.0f); }
    glm::quat HeadRotation() const;
    void Swim(PhysicsWorld& physics, const Controls& controls, glm::vec3 velocity, glm::vec3 spin, float dt);
    void Float(PhysicsWorld& physics, const Controls& controls, glm::vec3 velocity, glm::vec3 spin, float dt);

    bool m_active = false;
    bool m_swimming = false;
    bool m_proxy = false;
    BodyHandle m_body;
    // A proxy's pose as last sent, which it eases towards
    glm::vec3 m_sentPosition{0.0f};
    glm::quat m_sentRotation{1.0f, 0.0f, 0.0f, 0.0f};
    float m_sentHeadYaw = 0.0f;
    float m_sentHeadPitch = 0.0f;
    DroneRig m_rig;
    DroneForm m_form = DroneForm::Drive;
    std::vector<Entity> m_pieces; // DroneRig's
    std::vector<Entity> m_headParts;
    std::vector<glm::vec3> m_headRest; // and on the camera head, from its pivot
    glm::vec3 m_position{0.0f};
    glm::quat m_rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 m_ridden{0.0f};
    glm::quat m_ride{1.0f, 0.0f, 0.0f, 0.0f};
    float m_health = kMaxHealth;
    float m_rebootLeft = 0.0f;
    float m_upendedFor = 0.0f;
    float m_rightingCooldown = 0.0f;
    // How fast its wheels are carrying it, and turning it
    glm::vec3 m_drive{0.0f};
    float m_trackTurn = 0.0f;
    float m_shovedFor = 0.0f;
    float m_rightingFor = 0.0f;
    float m_hopCooldown = 0.0f;
    float m_hopFor = 0.0f;
    float m_climbFor = 0.0f; // riding up a step
    float m_restingFor = 0.0f; // upright and still
    float m_friction = -1.0f; // how its body grips now
    float m_airborneFor = 0.0f;
    // Holding on: which way is off the surface, and what its driver's pushing means along it
    bool m_clinging = false;
    const std::vector<Ladder>* m_ladders = nullptr;
    glm::vec3 m_off{0.0f, 1.0f, 0.0f};
    // Gone round a corner: the way it was going, kept until its driver looks or pushes another way
    bool m_carried = false;
    glm::vec3 m_carriedWay{0.0f};
    glm::vec3 m_carriedLook{0.0f};
    glm::vec2 m_carriedMove{0.0f};
    glm::vec3 m_crawl{0.0f};
    glm::vec3 m_lastWay{0.0f};
    float m_pressedFor = 0.0f; // driven against something too high to ride up
    float m_lostFor = 0.0f;    // nothing under its feet
    float m_levelFor = 0.0f;   // on the flat again
    float m_noHoldFor = 0.0f;  // let go, and not taking hold again yet
    float m_knock = 0.0f;
    glm::vec3 m_wasGoing{0.0f};
    float m_leapFor = 0.0f;    // let go of or leapt off a wall
    // How much its camera is held level, rather than to its body
    float m_level = 0.0f;
    // Coming out
    float m_deployAt = kAwakeAt;
    int m_dock = -1;
    bool m_held = false;
    glm::vec3 m_stowed{0.0f};
    glm::vec3 m_out{0.0f};
    glm::vec3 m_watchFrom{0.0f};
    // Where its camera points, relative to the chassis
    float m_headYaw = 0.0f;
    float m_headPitch = 0.0f;
    float m_lookYaw = 0.0f;
    float m_lookPitch = 0.0f;
};

} // namespace pred
