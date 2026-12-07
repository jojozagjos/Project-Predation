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

// A ladder fixed to a wall: climbed by facing it and pushing forward, and stepped off at the top onto the
// floor it reaches -- behind it, over the top of the wall it is on (a roof, the floor round a hatch), or in
// front, where the climber hangs (the way out of a shaft on the floor above).
struct Ladder
{
    glm::vec3 foot{0.0f};            // the middle of its foot, on the wall's face, at the floor it stands on
    glm::vec3 out{0.0f, 0.0f, 1.0f}; // flat and unit length: from the wall to where the climber hangs
    float height = 3.6f;             // from its foot up to the floor it reaches
    float width = 0.55f;
    bool topInFront = false;
    // In front, how far out from the wall the floor at the top is reached.
    float topOut = 0.8f;

    // Its rungs: one every so far up from its foot, standing so far off the wall -- as it is built (FacilityMap) and as a climber
    // takes hold of them (PlayerBody).
    static constexpr float kRungSpacing = 0.3f;
    static constexpr float kRungOut = 0.15f;
};

// Water to swim in, where a place has any (a site's lakes or sea): the height of its surface, and how deep it is over the
// ground at a place (metres, nought or less where there is none). The same on every machine -- the site is -- so a swim
// replays on a client as it ran on the host. Empty where there is nothing to swim in. Asked of a point, not only where on the
// ground: a dry room under the sea has none in it, however deep the sea over and round it.
struct WaterQuery
{
    float level = 0.0f;
    std::function<float(const glm::vec3& at)> depth;
    // And how far its waves have it over its level at a place now (Waves::Rise; none: flat), by the campaign's clock, so the
    // same everywhere.
    std::function<float(float x, float z)> rise;
    // Or its surface place by place, where that is not one level (a stream's, falling as it runs; the water in a room).
    std::function<float(const glm::vec3& at)> surface;
    float SurfaceAt(const glm::vec3& at) const { return (surface ? surface(at) : level) + (rise ? rise(at.x, at.z) : 0.0f); }
};

// One tick's worth of intent. Deliberately plain data with no pointers: the same struct will be
// sent over the network and replayed during prediction, so it must be trivially copyable and must
// fully describe what the player asked for on that tick.
struct PlayerInput
{
    glm::vec2 move{0.0f}; // x = strafe right, y = forward. Clamped to the unit disc.
    float yaw = 0.0f;     // absolute look angles in radians, sampled per frame not per tick
    float pitch = 0.0f;
    bool jump = false;
    bool sprint = false;
    bool walk = false;         // slow, quiet movement
    bool crouchHeld = false;   // already resolved from hold-vs-toggle before it gets here
    bool proneHeld = false;
    // Jump held down rather than pressed this tick: rising through water to its surface.
    bool jumpHeld = false;
    // And the crouch key held down itself, whatever crouch-toggle makes of it: sinking through water while it is held.
    bool crouchDown = false;
    // -1 left, +1 right. Part of the simulation rather than the camera, because peeking round a
    // corner changes what the player can see and be seen from.
    float lean = 0.0f;
    // Multiplies the stance's movement speed. Aiming down the sights is the first thing to use it;
    // injury and heavy cargo are the obvious next ones. Kept as a plain number so the controller
    // does not have to know why the player is slower.
    float speedScale = 1.0f;
};

// Everything the simulation needs to continue from this tick. Also the unit of network state:
// given a PlayerState and a sequence of PlayerInputs, the result must be reproducible.
struct PlayerState
{
    glm::vec3 position{0.0f}; // at the feet
    glm::vec3 velocity{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;

    PlayerStance stance = PlayerStance::Standing;
    PlayerStance desiredStance = PlayerStance::Standing;
    bool stanceBlocked = false; // could not stand up: something overhead

    bool grounded = false;
    bool onSteepSlope = false;
    glm::vec3 groundNormal{0.0f, 1.0f, 0.0f};

    float timeSinceGrounded = 0.0f; // drives coyote time
    float jumpBufferTimer = 0.0f;
    bool jumpedThisTick = false;

    // Climbing a ledge. While this runs the character is moved along a fixed path rather than
    // simulated, which is why it lives in the state: a client replaying its inputs has to replay
    // the climb the same way, and it cannot do that from a timer kept somewhere else.
    bool mantling = false;
    float mantleTime = 0.0f;
    float mantleDuration = 0.0f;
    glm::vec3 mantleFrom{0.0f};
    glm::vec3 mantleTo{0.0f};
    // The lip itself: where the wall face meets the top. The hands go here, and it is nowhere near
    // the landing spot, which is a body's depth further on.
    glm::vec3 mantleEdge{0.0f};

    // On a ladder, and which of the level's, and for how long. Moved along it rather than simulated, like a
    // climb, and in the state for the same reason.
    bool climbing = false;
    int ladder = -1;
    float climbTime = 0.0f;
    // And where that ladder is -- its foot, on the wall's face, and out from it -- for posing the climb (PlayerBody): a
    // body on it faces it, its hands and feet on its rungs. Set when it is taken hold of.
    glm::vec3 ladderFoot{0.0f};
    glm::vec3 ladderOut{0.0f};
    float ladderHeight = 0.0f;
    // Stepping off its top onto the floor in front of it (a hatch's), so far through (nought to one), or below nought when not.
    float ladderExit = -1.0f;
    // Forward let go of since it last got off one: not taken hold of again (from the top) by still pushing on after getting off.
    bool ladderReleased = true;

    float fallPeakSpeed = 0.0f;      // fastest downward speed during the current fall
    bool landedThisTick = false;
    float landingImpactSpeed = 0.0f; // downward speed at the moment of landing

    static constexpr float kMaxHealth = 100.0f;
    float health = kMaxHealth;
    bool alive = true;

    // How much running is left, 0 to 1. Sprinting spends it and standing still gets it back, after
    // a pause. In a game about being hunted, running out is the point: it is what stops the answer
    // to everything being to run away, and it is what makes the decision to run a decision.
    float stamina = 1.0f;
    float staminaRecoveryDelay = 0.0f; // counts down before recovery starts
    bool winded = false;               // spent it all, and cannot sprint again until it comes back

    // Distance travelled on foot, used to drive stride-phase effects such as head bob.
    float strideDistance = 0.0f;
    // Where in the two-step walk cycle the player is, wrapped to [0, 1). Both the camera dip and
    // the body's feet run off this one value, so the head drops exactly when a foot lands rather
    // than on a cycle of its own that slowly drifts out of step with the legs.
    float stridePhase = 0.0f;
    // Smoothed lean, -1 to +1. Simulated rather than presentation, so it can later be blocked by
    // geometry and read by the creature's line of sight.
    float leanAmount = 0.0f;
    // In water too deep to stand in, swimming (worked out each tick from where the player is: WaterQuery).
    bool swimming = false;

    float HorizontalSpeed() const;
};

// All movement tuning. Loaded from Assets/Data/player.json and hot-reloaded, so the feel can be
// dialled in without rebuilding. Defaults here are the fallback when the file is missing.
struct PlayerConfig
{
    // --- Speeds, metres per second ---
    float walkSpeed = 1.5f;   // slow, deliberate
    float moveSpeed = 3.4f;   // default pace
    float sprintSpeed = 5.6f;
    float crouchSpeed = 1.5f;
    float proneSpeed = 1.05f; // a quick crawl: through a crawlspace at a pace that does not drag
    float backwardScale = 0.78f; // moving backwards is slower
    float strafeScale = 0.92f;
    // Swimming: how fast, and faster pushed (on stamina, as a sprint); up and down; how deep the water must be over the ground
    // to swim rather than wade; and how high the eye is held over the surface, floating.
    float swimSpeed = 1.9f;
    float swimSprintSpeed = 2.8f;
    float swimVerticalSpeed = 1.5f;
    float swimDepth = 1.35f;
    float swimEyeAbove = 0.3f;
    // Where the eye is over the bottom of the body while swimming. A swimmer's body is a short one, as a prone one is, the
    // eye near its bottom: the body is drawn out from the head, lying along the way it goes, so it can swim right down to
    // the floor (with the body of a crouch, a metre of it under the eye, it stopped a metre short).
    float swimEyeHeight = 0.42f;

    // --- Acceleration, metres per second squared ---
    float groundAcceleration = 60.0f;
    float groundDeceleration = 75.0f;
    float airAcceleration = 14.0f;

    // --- Jump and gravity ---
    float jumpHeight = 0.95f;      // apex above the takeoff point
    float gravityScale = 1.7f;     // heavier than reality; real gravity feels floaty
    float fallGravityScale = 2.1f; // extra pull while descending, for a snappier arc
    float coyoteTime = 0.12f;      // grace period to still jump after leaving a ledge
    float jumpBufferTime = 0.15f;  // pressing jump slightly early still works on landing

    // --- Capsule, metres ---
    float standHeight = 1.80f;
    // A crouch, not a squat. Dropping the eye further than this leaves the hips so low that the leg
    // has to fold double to reach the floor, and there is then no leg free to take a step with: the
    // thigh goes flat at the top of every stride and the walk reads as a shuffle. See ADR-021.
    float crouchHeight = 1.44f;
    float proneHeight = 0.60f;
    float radius = 0.32f;
    float stepHeight = 0.35f;
    float maxSlopeAngle = 46.0f;

    // --- Camera ---
    float standEyeHeight = 1.66f;
    float crouchEyeHeight = 1.30f;
    float proneEyeHeight = 0.36f;
    // How far the eye drops per unit of slope, and the most it may drop, in metres. This is where
    // the reach for the trailing leg on a ramp comes from; see where it is used.
    float eyeSlopeCrouch = 0.20f;
    float eyeSlopeCrouchMax = 0.12f;
    float eyeTransitionSpeed = 9.0f;
    // Stair steps teleport the capsule upwards. Without smoothing, the camera snaps and stairs feel
    // like a series of small shocks.
    float stepSmoothSpeed = 11.0f;
    float stepSmoothMax = 0.5f;
    float landingDipPerSpeed = 0.012f;
    float landingDipMax = 0.20f;
    float landingRecoverSpeed = 8.0f;
    // The head drops as each foot lands, twice per cycle, and never rises above standing height.
    // That is what walking really does to your eyeline, and it is also what gives the legs room:
    // with the hips at standing height a leg is almost straight, so without a dip a planted foot
    // cannot be more than a few centimetres from the hip before the leg runs out of length.
    float bobAmount = 0.055f;      // how far the eye dips at each footfall
    // A constant lowering while moving, on top of the footfall dip. Standing still the legs are
    // straight and the character stands tall; walking, the knees soften and the hips come down.
    // That is both what people do and what gives the legs the room to reach out and plant a step.
    float bobWalkLower = 0.055f;
    float bobSprintScale = 1.8f;   // deeper at speed, as a real gait is

    // --- Stride ---
    // Metres of travel per full two-step cycle, growing with speed: a walk takes short steps, a run
    // takes long ones. Cadence would otherwise go up with speed alone and the legs would windmill.
    float strideLengthBase = 0.75f;
    float strideLengthPerSpeed = 0.22f;
    float strideLengthMax = 2.00f;
    // And shorter the lower the body is. A crouched stride is short because the hips are low, the
    // knees are already folded, and there is much less leg free to swing. Keeping the standing
    // stride while crouched asked the thigh to sweep through seventy degrees a step, which reads as
    // the legs being flung rather than walking. Shortening the stride raises the cadence to match,
    // because the phase is integrated from distance travelled over stride length.
    float strideCrouchScale = 0.58f;
    // Crawling: a stride as long as one whole reach and pull of both arms (PlayerBody's crawl cycle, 0.75 m), so a sound is heard
    // as each forearm comes down, not twice as often.
    float strideProneScale = 0.76f;
    // Share of the cycle each foot spends on the ground, from a walk to a run. Below 0.5 the two
    // stances no longer overlap, which is what makes a run a run.
    float stanceFractionWalk = 0.56f;
    float stanceFractionRun = 0.44f;

    // --- Stamina ---
    // Seconds of sprinting from full, and seconds to get it all back. Recovery waits a moment after
    // you stop, so tapping sprint on and off is not free.
    float sprintSeconds = 12.0f;
    float staminaRecoverSeconds = 8.0f;
    float staminaRecoverDelay = 0.8f;
    // Once it is gone you cannot sprint again until this much is back. Without it, sprint flickers
    // on and off at zero and the player runs at a limp for ever.
    float staminaSprintAgain = 0.28f;

    // --- Injury ---
    // Below this fraction of health, movement starts to suffer. Above it, damage is a number and
    // nothing else, which is what made being shot feel like an accounting entry.
    float injuryThreshold = 0.6f;
    // How slow a nearly-dead player is, as a fraction of their normal speed.
    float injuredSpeedScale = 0.55f;
    // And how much harder a weapon is to hold steady. Multiplies the body's breathing sway.
    float injuredSwayScale = 3.2f;

    // --- Mantling ---
    // Pulling yourself up onto something. Below the step height the character walks up it without
    // noticing; above head height there is nothing to pull against. In between, pressing jump at a
    // ledge climbs it.
    bool mantleEnabled = true;
    float mantleMinHeight = 0.40f;  // anything lower is a step, not a climb
    float mantleMaxHeight = 1.60f;  // about chest height on a 1.8 m body
    float mantleReach = 0.55f;      // how far in front of the capsule a ledge can be
    float mantleClearance = 0.30f;  // how much flat top a ledge needs before it can be stood on
    // A low vault is quick and a full pull-up is not, so the time scales with the height. Being
    // stuck in a climb is the cost of using one, and it is what stops mantling being strictly
    // better than walking round.
    float mantleSecondsLow = 0.36f;
    float mantleSecondsHigh = 0.95f;

    // --- Ladders ---
    float climbSpeed = 1.9f;      // up or down, metres per second
    float ladderStandOff = 0.4f;  // how far from the wall the climber hangs
    float ladderReach = 0.35f;    // how far out from that a ladder can be taken hold of (within arm's length: at 0.8 it took hold from a stride off)

    // --- Leaning ---
    float leanAngleDegrees = 16.0f; // camera roll at full lean
    float leanSideOffset = 0.32f;   // how far the eye shifts sideways
    // And how far it dips. Leaning out over one hip lowers the head: the body bends at the waist and the hips go out sideways
    // over planted feet, and both of those bring the head down. Held level instead, the body could only reach it by sliding
    // the feet over the floor (you, 2026-12-07: when leaning the legs glide; they should stay planted).
    float leanDrop = 0.06f;
    float leanSpeed = 9.0f;
    bool leanEnabled = true;

    // --- Look ---
    float maxPitchDegrees = 89.0f;
    // How far down you can look while lying on your front. The eye is a third of a metre off the
    // floor there, so the rest of the range is inside the ground.
    float pronePitchDownDegrees = 42.0f;

    // --- Fall damage ---
    float fallDamageMinSpeed = 9.5f;    // below this, landing is free
    float fallDamageLethalSpeed = 24.0f; // at or above this, landing kills
    bool fallDamageEnabled = true;

    bool LoadFromFile(const std::filesystem::path& file);
    bool SaveToFile(const std::filesystem::path& file) const;

    float HeightForStance(PlayerStance stance) const;
    float EyeHeightForStance(PlayerStance stance) const;
    // Metres per full two-step cycle at a given speed. Longer steps at speed rather than a faster
    // cadence, which is what people actually do.
    float StrideLength(float speed, PlayerStance stance) const;
    // Share of the cycle a foot is on the ground, blending from a walk towards a run.
    float StanceFraction(float speed) const;
    float SpeedForStance(PlayerStance stance, bool sprint, bool walk) const;
    // Where a lean takes the eye from where it would be upright, given the view's right: out to the side and a little down.
    glm::vec3 LeanEyeShift(float leanAmount, const glm::vec3& right) const;
};

} // namespace pred
