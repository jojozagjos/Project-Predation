#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>

namespace pred
{
enum class PlayerStance : uint8_t
{
    Standing,
    Crouching,
    Prone
};

const char* PlayerStanceName(PlayerStance stance);

// A ladder fixed to a wall
struct Ladder
{
    glm::vec3 foot{0.0f};
    glm::vec3 out{0.0f, 0.0f, 1.0f}; // flat and unit length
    float height = 3.6f;             // from its foot up to the floor it reaches
    float width = 0.55f;
    bool topInFront = false;
    // In front, how far out from the wall the floor at the top is reached
    float topOut = 0.8f;

    // Its rungs: one every so far up from its foot, standing so far off the wall
    static constexpr float kRungSpacing = 0.3f;
    static constexpr float kRungOut = 0.15f;
};

// Whether nobody tires at a place
using RestQuery = std::function<bool(const glm::vec3&)>;

// Water to swim in, where a place has any
struct WaterQuery
{
    float level = 0.0f;
    std::function<float(const glm::vec3& at)> depth;
    // How far its waves have it over its level at a place now
    std::function<float(float x, float z)> rise;
    // Or its surface place by place, where that is not one level
    std::function<float(const glm::vec3& at)> surface;
    // How a stream carries what is in it, and a fall what is under it, metres a second
    std::function<glm::vec3(const glm::vec3& at, float tall)> current;
    // Whether nothing has any weight at a place; as it comes back, how fast it draws what floats down
    std::function<bool(const glm::vec3& at)> weightless;
    float settling = 0.0f;
    float SurfaceAt(const glm::vec3& at) const { return (surface ? surface(at) : level) + (rise ? rise(at.x, at.z) : 0.0f); }
};

// One tick's worth of intent
struct PlayerInput
{
    glm::vec2 move{0.0f}; // x = strafe right, y = forward
    float yaw = 0.0f;
    float pitch = 0.0f;
    bool jump = false;
    bool sprint = false;
    bool walk = false;         // slow, quiet movement
    bool crouchHeld = false;
    bool proneHeld = false;
    // Jump held down
    bool jumpHeld = false;
    // The crouch key held down itself, whatever crouch-toggle makes of it
    bool crouchDown = false;
    // -1 left, +1 right
    float lean = 0.0f;
    // Multiplies the stance's movement speed
    float speedScale = 1.0f;
};

// Everything the simulation needs to continue from this tick
struct PlayerState
{
    glm::vec3 position{0.0f}; // at the feet
    glm::vec3 velocity{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;

    PlayerStance stance = PlayerStance::Standing;
    PlayerStance desiredStance = PlayerStance::Standing;
    bool stanceBlocked = false; // could not stand up

    bool grounded = false;
    bool onSteepSlope = false;
    glm::vec3 groundNormal{0.0f, 1.0f, 0.0f};

    float timeSinceGrounded = 0.0f; // drives coyote time
    float jumpBufferTimer = 0.0f;
    bool jumpedThisTick = false;

    // Climbing a ledge
    bool mantling = false;
    float mantleTime = 0.0f;
    float mantleDuration = 0.0f;
    glm::vec3 mantleFrom{0.0f};
    glm::vec3 mantleTo{0.0f};
    // The lip itself
    glm::vec3 mantleEdge{0.0f};

    // On a ladder, and which of the level's, and for how long
    bool climbing = false;
    int ladder = -1;
    float climbTime = 0.0f;
    glm::vec3 ladderFoot{0.0f};
    glm::vec3 ladderOut{0.0f};
    float ladderHeight = 0.0f;
    // Stepping off its top onto the floor in front of it (a hatch's)
    float ladderExit = -1.0f;
    // Forward let go of since it last got off one
    bool ladderReleased = true;

    float fallPeakSpeed = 0.0f;
    bool landedThisTick = false;
    float landingImpactSpeed = 0.0f; // downward speed at the moment of landing

    static constexpr float kMaxHealth = 100.0f;
    float health = kMaxHealth;
    bool alive = true;

    // How much running is left, 0 to 1
    float stamina = 1.0f;
    float staminaRecoveryDelay = 0.0f; // counts down before recovery starts
    bool winded = false;

    float strideDistance = 0.0f;
    // Where in the two-step walk cycle the player is, wrapped to [0, 1
    float stridePhase = 0.0f;
    // Smoothed lean, -1 to +1
    float leanAmount = 0.0f;
    // In water too deep to stand in, swimming
    bool swimming = false;
    // Or where nothing has any weight, and its suit's jets on
    bool floating = false;
    bool jetting = false;

    float HorizontalSpeed() const;
};

// All movement tuning
struct PlayerConfig
{
    // Speeds, metres per second
    float walkSpeed = 1.5f;   // slow, deliberate
    float moveSpeed = 3.4f;   // default pace
    float sprintSpeed = 5.6f;
    float crouchSpeed = 1.5f;
    float proneSpeed = 1.05f; // a quick crawl
    float backwardScale = 0.78f; // moving backwards is slower
    float strafeScale = 0.92f;
    // Swimming: how fast, and faster pushed
    float swimSpeed = 1.9f;
    float swimSprintSpeed = 2.8f;
    float swimVerticalSpeed = 1.5f;
    float swimDepth = 1.35f;
    float swimEyeAbove = 0.3f;
    // Where the eye is over the bottom of the body while swimming
    float swimEyeHeight = 0.42f;

    // With no weight: pulled along by what is in reach, or by the suit's jets, how fast and how hard
    float floatPull = 1.7f;
    float floatJets = 3.6f;
    float floatThrust = 3.0f;
    // Pushing off with the legs
    float floatKick = 3.4f;

    // Acceleration, metres per second squared
    float groundAcceleration = 60.0f;
    float groundDeceleration = 75.0f;
    float airAcceleration = 14.0f;

    // Jump and gravity
    float jumpHeight = 0.95f;      // apex above the takeoff point
    float gravityScale = 1.7f;     // heavier than reality
    float fallGravityScale = 2.1f;
    float coyoteTime = 0.12f;
    float jumpBufferTime = 0.15f;

    // Capsule, metres
    float standHeight = 1.80f;
    // A crouch, not a squat
    float crouchHeight = 1.44f;
    float proneHeight = 0.60f;
    float radius = 0.32f;
    float stepHeight = 0.35f;
    float maxSlopeAngle = 46.0f;

    // Camera
    float standEyeHeight = 1.66f;
    float crouchEyeHeight = 1.30f;
    float proneEyeHeight = 0.36f;
    // How far the eye drops per unit of slope, and the most it may drop, in metres
    float eyeSlopeCrouch = 0.20f;
    float eyeSlopeCrouchMax = 0.12f;
    float eyeTransitionSpeed = 9.0f;
    // Stair steps teleport the capsule upwards
    float stepSmoothSpeed = 16.0f;
    float stepSmoothMax = 0.6f;
    float landingDipPerSpeed = 0.012f;
    float landingDipMax = 0.20f;
    float landingRecoverSpeed = 8.0f;
    // The head drops as each foot lands, twice per cycle, and never rises above standing height
    float bobAmount = 0.055f;      // how far the eye dips at each footfall
    // A constant lowering while moving, on top of the footfall dip
    float bobWalkLower = 0.055f;
    float bobSprintScale = 1.8f;

    // Stride --- Metres of travel per full two-step cycle, growing with speed
    float strideLengthBase = 0.75f;
    float strideLengthPerSpeed = 0.22f;
    float strideLengthMax = 2.00f;
    float strideCrouchScale = 0.58f;
    // Crawling: a stride as long as one whole reach and pull of both arms
    float strideProneScale = 0.76f;
    // Share of the cycle each foot spends on the ground, from a walk to a run
    float stanceFractionWalk = 0.56f;
    float stanceFractionRun = 0.44f;

    // Stamina --- Seconds of sprinting from full, and seconds to get it all back
    float sprintSeconds = 12.0f;
    float staminaRecoverSeconds = 8.0f;
    float staminaRecoverDelay = 0.8f;
    // Once it is gone you cannot sprint again until this much is back
    float staminaSprintAgain = 0.28f;

    // Injury --- Below this fraction of health, movement starts to suffer
    float injuryThreshold = 0.6f;
    // How slow a nearly-dead player is, as a fraction of their normal speed
    float injuredSpeedScale = 0.55f;
    // How much harder a weapon is to hold steady
    float injuredSwayScale = 3.2f;

    // Mantling --- Pulling yourself up onto something
    bool mantleEnabled = true;
    float mantleMinHeight = 0.40f;  // anything lower is a step
    float mantleMaxHeight = 1.60f;  // about chest height on a 1.8 m body
    float mantleReach = 0.55f;
    float mantleClearance = 0.30f;
    float mantleSecondsLow = 0.36f;
    float mantleSecondsHigh = 0.95f;

    // Ladders
    float climbSpeed = 1.9f;      // up or down, metres per second
    float ladderStandOff = 0.4f;  // how far from the wall the climber hangs
    float ladderReach = 0.35f;

    // Leaning
    float leanAngleDegrees = 16.0f; // camera roll at full lean
    float leanSideOffset = 0.32f;   // how far the eye shifts sideways
    // How far it dips
    float leanDrop = 0.06f;
    float leanSpeed = 9.0f;
    bool leanEnabled = true;

    float maxPitchDegrees = 89.0f;
    // How far down you can look while lying on your front
    float pronePitchDownDegrees = 42.0f;

    // Fall damage
    float fallDamageMinSpeed = 9.5f;    // below this, landing is free
    float fallDamageLethalSpeed = 24.0f; // at or above this, landing kills
    // How much of a life landing at a speed costs, by how far that is to fall
    float FallSeverity(float speed) const
    {
        const float least = fallDamageMinSpeed * fallDamageMinSpeed;
        return fallDamageEnabled ? std::clamp((speed * speed - least) / std::max(fallDamageLethalSpeed * fallDamageLethalSpeed - least, 0.01f), 0.0f, 1.0f) : 0.0f;
    }
    bool fallDamageEnabled = true;

    bool LoadFromFile(const std::filesystem::path& file);
    bool SaveToFile(const std::filesystem::path& file) const;

    float HeightForStance(PlayerStance stance) const;
    float EyeHeightForStance(PlayerStance stance) const;
    // Metres per full two-step cycle at a given speed
    float StrideLength(float speed, PlayerStance stance) const;
    // Share of the cycle a foot is on the ground, blending from a walk towards a run
    float StanceFraction(float speed) const;
    float SpeedForStance(PlayerStance stance, bool sprint, bool walk) const;
    // Where a lean takes the eye from where it would be upright, given the view's right
    glm::vec3 LeanEyeShift(float leanAmount, const glm::vec3& right) const;
};

} // namespace pred
