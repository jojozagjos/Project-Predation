#pragma once

#include "Engine/Physics/CharacterController.h"
#include "Game/Player/HeldPose.h"
#include "Game/Player/PlayerTypes.h"
#include "Game/Player/SuitFit.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <utility>
#include <limits>
#include <vector>

namespace pred
{
class PhysicsWorld;
class DebugDraw;

// View state derived from the simulation
struct PlayerView
{
    glm::vec3 eyePosition{0.0f};
    // Feet, interpolated between the two most recent simulation states
    glm::vec3 renderPosition{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;

    float eyeHeight = 1.66f;    // smoothed towards the current stance
    float stepOffset = 0.0f;    // lags the camera behind stair steps
    float landingDip = 0.0f;    // downward kick on impact, springs back
    float landingDipVelocity = 0.0f;
    float bobOffset = 0.0f;
    float leanRoll = 0.0f; // radians of camera roll from leaning

    glm::vec3 Forward() const;
    glm::vec3 Right() const;
    glm::mat4 ViewMatrix() const;
};

// First-person movement
class PlayerController
{
public:
    bool Init(PhysicsWorld& physics, const PlayerConfig& config, const glm::vec3& spawnPosition);
    void Shutdown();

    // Fixed-rate simulation
    void Step(const PlayerInput& input, float fixedDeltaSeconds);
    // Which way the body lies, lying down (PlayerBody::BodyYaw)
    void SetBodyHeading(float yaw) { m_bodyHeading = yaw; }

    // Per-frame presentation
    void UpdateView(float frameDeltaSeconds, float alpha);

    // How hard it has come down since this was last asked, metres a second
    float TakeLanding() { return std::exchange(m_landed, 0.0f); }

    void Teleport(const glm::vec3& footPosition);
    // Moved along by what it is standing in or on as that moves (a lift's car)
    void Carry(const glm::vec3& delta);

    // Puts the simulation back to a state the host sent
    void RestoreState(const PlayerState& state);

    // Pins the player to a fixed spot
    void Attach(const glm::vec3& footPosition, float yaw);
    // A fall from there is never the end of them by itself
    void Detach(const glm::vec3& footPosition);
    bool IsAttached() const { return m_attached; }
    // The eye goes with a body something has hold of; each frame, before UpdateView
    void FollowHold(const std::optional<HeldPose>& pose, float dt) { m_hold.Update(pose, dt); }
    const HeldFollow& Hold() const { return m_hold; }
    // The level's ladders, to climb
    void SetLadders(const std::vector<Ladder>* ladders) { m_ladders = ladders; }
    // The water there is to swim in
    void SetWater(const WaterQuery* water) { m_water = water; }
    // How hard it has met something, afloat, since this was last asked
    float TakeBump() { return std::exchange(m_bumped, 0.0f); }
    // Where nobody tires; kept by the caller
    void SetRestful(const RestQuery* restful) { m_restful = restful; }
    void Respawn(const glm::vec3& footPosition);
    void ApplyDamage(float amount, const char* cause);
    // Health back, up to full, for somebody alive
    void Heal(float amount);
    // Whether this controller is allowed to hurt the player it is simulating
    void SetDecidesDamage(bool decides) { m_decidesDamage = decides; }

    PlayerState& State() { return m_state; }
    const PlayerState& State() const { return m_state; }
    const PlayerView& View() const { return m_view; }
    // What the suit on it does to how it moves (SuitFit)
    void SetFit(const SuitFit& fit) { m_fit = fit; }
    // Going over ticks already seen: the eye is not moved for them again
    void SetReplaying(bool replaying) { m_replaying = replaying; }
    PlayerConfig& Config() { return m_config; }
    const PlayerConfig& Config() const { return m_config; }

    // Re-applies capsule dimensions after the config changes at runtime
    void ApplyConfigToCharacter();

    void DebugDraw(class DebugDraw& draw) const;

    // Diagnostics for the tuning panel
    struct Debug
    {
        float targetSpeed = 0.0f;
        float horizontalSpeed = 0.0f;
        float lastStepUp = 0.0f;
        float slopeAngleDegrees = 0.0f;
        bool jumpConsumedBuffer = false;
        bool jumpUsedCoyote = false;
    };
    const Debug& Diagnostics() const { return m_debug; }

private:
    void UpdateStance(const PlayerInput& input, float dt);
    void EaseStepOffset(float dt);
    // Looks for a ledge in front worth climbing
    bool FindMantle(const PlayerInput& input, glm::vec3& outTarget, glm::vec3& outEdge) const;
    void StepMantle(float dt);
    // `swimming`
    bool TryMountLadder(const PlayerInput& input, bool swimming = false);
    void StepClimb(const PlayerInput& input, float dt);
    // Whether to swim here
    bool InSwimmingWater(const PlayerInput& input, bool wasSwimming) const;
    // How deep the water is over what is under the body at (x, z), as far as standing in it goes
    float DepthUnder(const glm::vec3& at) const;
    void StepSwim(const PlayerInput& input, float dt);
    void StepFloat(const PlayerInput& input, float dt);
    bool Weightless() const { return m_water != nullptr && m_water->weightless && m_state.alive && m_water->weightless(m_state.position); }
    // The body moved up (or down) round an eye left where it is, eased to its height from there
    void MoveBody(float up);
    glm::vec3 ComputeWishDirection(const PlayerInput& input) const;

    CharacterController m_character;
    PhysicsWorld* m_physics = nullptr;
    float m_bodyHeading = std::numeric_limits<float>::quiet_NaN();
    PlayerConfig m_config;
    SuitFit m_fit;
    PlayerState m_state;
    PlayerView m_view;
    Debug m_debug;
    bool m_attached = false;
    bool m_letGo = false; // by what held it, and not down yet
    float m_kickedFor = 0.0f; // since pushing off, afloat
    bool m_kickHeld = false;  // by a press still held down
    float m_bumped = 0.0f;
    float m_letGoFor = 0.0f;
    // Just out of the water
    bool m_standFromWater = false;
    // Just taken hold of a ladder at its top by walking forward onto it
    bool m_climbForwardHeld = false;
    // Gone into the water under its surface (jumped or fallen in)
    bool m_resurface = false;
    const std::vector<Ladder>* m_ladders = nullptr;
    const WaterQuery* m_water = nullptr;
    const RestQuery* m_restful = nullptr;
    glm::vec3 m_attachPosition{0.0f};
    HeldFollow m_hold;

    // Position at the start of the current tick, for render interpolation
    glm::vec3 m_prevPosition{0.0f};
    // How far the eye is behind the stair steps the feet have taken, as of the last tick and this one
    float m_stepOffsetBefore = 0.0f;
    float m_stepOffset = 0.0f;
    float m_stepOffsetSpeed = 0.0f;
    bool m_replaying = false;
    // Written by Step, consumed by UpdateView
    float m_pendingLandingImpact = 0.0f;
    float m_landed = 0.0f;
    // Whether this controller decides the player's health
    bool m_decidesDamage = true;

    bool m_initialized = false;
};

} // namespace pred
