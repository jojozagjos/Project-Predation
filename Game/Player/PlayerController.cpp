#include "Game/Player/PlayerController.h"

#include "Engine/Core/Log.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/DebugDraw.h"

#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{

constexpr float kEarthGravity = 9.81f;

// Exponential smoothing that behaves the same at any frame rate. Naively doing
// `value += (target - value) * speed * dt` changes its response when dt changes, which makes tuning
// at 60 fps produce different feel at 144 fps.
float SmoothTowards(float value, float target, float speed, float dt)
{
    const float t = 1.0f - std::exp(-speed * dt);
    return value + (target - value) * t;
}

glm::vec2 ClampLength(const glm::vec2& v, float maxLength)
{
    const float length = glm::length(v);
    return (length > maxLength && length > 1e-6f) ? v * (maxLength / length) : v;
}

} // namespace

glm::vec3 PlayerView::Forward() const
{
    const float cp = std::cos(pitch);
    return glm::vec3(std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp);
}

glm::vec3 PlayerView::Right() const
{
    return glm::normalize(glm::cross(Forward(), glm::vec3(0.0f, 1.0f, 0.0f)));
}

glm::mat4 PlayerView::ViewMatrix() const
{
    const glm::vec3 forward = Forward();
    // Roll about the view axis so leaning tilts the horizon, which is most of what sells it.
    const glm::vec3 up = glm::angleAxis(leanRoll, forward) * glm::vec3(0.0f, 1.0f, 0.0f);
    return glm::lookAtRH(eyePosition, eyePosition + forward, up);
}

// -----------------------------------------------------------------------------------------------

bool PlayerController::Init(PhysicsWorld& physics, const PlayerConfig& config, const glm::vec3& spawnPosition)
{
    m_physics = &physics;
    m_config = config;

    CharacterController::Settings settings;
    settings.height = config.standHeight;
    settings.radius = config.radius;
    settings.stepHeight = config.stepHeight;
    settings.maxSlopeAngleDegrees = config.maxSlopeAngle;

    if (!m_character.Create(physics, settings, spawnPosition))
    {
        return false;
    }

    m_state = PlayerState{};
    m_state.position = spawnPosition;
    m_prevPosition = spawnPosition;
    m_view = PlayerView{};
    m_view.eyeHeight = config.standEyeHeight;
    m_view.renderPosition = spawnPosition;
    m_view.eyePosition = spawnPosition + glm::vec3(0.0f, config.standEyeHeight, 0.0f);
    m_initialized = true;

    PRED_LOG_INFO(Gameplay, "Player spawned at {:.1f} {:.1f} {:.1f}", spawnPosition.x, spawnPosition.y,
                  spawnPosition.z);
    return true;
}

void PlayerController::Shutdown()
{
    m_character.Destroy();
    m_physics = nullptr;
    m_initialized = false;
}

void PlayerController::ApplyConfigToCharacter()
{
    if (!m_initialized)
    {
        return;
    }
    // Resizing can fail if the new capsule does not fit; that is fine, it will be retried as the
    // player moves.
    m_character.TryResize(m_config.HeightForStance(m_state.stance), m_config.radius);
}

glm::vec3 PlayerController::ComputeWishDirection(const PlayerInput& input) const
{
    glm::vec2 move = input.move;
    const float length = glm::length(move);
    if (length < 1e-4f)
    {
        return glm::vec3(0.0f);
    }
    if (length > 1.0f)
    {
        move /= length;
    }

    // Yaw only: looking up or down must not change where "forward" is on the ground.
    const float sinYaw = std::sin(m_state.yaw);
    const float cosYaw = std::cos(m_state.yaw);
    const glm::vec3 forward{sinYaw, 0.0f, -cosYaw};
    const glm::vec3 right{cosYaw, 0.0f, sinYaw};
    return forward * move.y + right * move.x;
}

void PlayerController::UpdateStance(const PlayerInput& input, float /*dt*/)
{
    PlayerStance desired = PlayerStance::Standing;
    // Not in mid air. Lying down is a thing you do to a floor, and there is nothing to lie on
    // halfway through a jump: what it did instead was shrink the capsule while the body carried on
    // falling, so a player could dive through a gap they could not walk through and land already
    // flat. Crouching in the air is left alone, because tucking your legs up is a real thing a
    // jumping body does and it changes nothing about where the body can fit.
    //
    // Measured on how long the feet have been off the ground rather than on whether they are off it
    // this instant. Walking over a stair nosing or a doorway lip reports airborne for a tick or two
    // at a time, and a rule written on the instant would sit a crawling player up every time they
    // crossed one.
    const bool airborne = !m_state.grounded && m_state.timeSinceGrounded > m_config.coyoteTime;
    if (input.proneHeld && !airborne)
    {
        desired = PlayerStance::Prone;
    }
    else if (input.crouchHeld || input.proneHeld)
    {
        // Already down and now off the ground, which is walking off a ledge while prone. Crouching
        // is the nearest thing to it that is not lying on nothing, and it is what the body will be
        // in when it lands.
        desired = PlayerStance::Crouching;
    }
    m_state.desiredStance = desired;

    if (desired == m_state.stance)
    {
        m_state.stanceBlocked = false;
        return;
    }

    // Shrinking always succeeds; growing can be blocked by whatever is overhead. That rejection is
    // what stops the player standing up inside a vent or under a low lintel.
    if (m_character.TryResize(m_config.HeightForStance(desired), m_config.radius))
    {
        m_state.stance = desired;
        m_state.stanceBlocked = false;
    }
    else
    {
        m_state.stanceBlocked = true;
    }
}

bool PlayerController::FindMantle(const PlayerInput& input, glm::vec3& outTarget, glm::vec3& outEdge) const
{
    if (!m_config.mantleEnabled || m_physics == nullptr || !m_state.alive ||
        m_state.stance == PlayerStance::Prone)
    {
        return false;
    }
    // You climb what you are walking at. Without this you would haul yourself over every crate you
    // happened to be standing next to whenever you pressed jump.
    if (input.move.y < 0.5f)
    {
        return false;
    }

    const glm::vec3 forward{std::sin(m_state.yaw), 0.0f, -std::cos(m_state.yaw)};
    const glm::vec3 feet = m_state.position;
    const float ahead = m_config.radius + m_config.mantleReach;

    // Look down from above and in front. Where that lands is the top of whatever is there, which is
    // the only thing a climb actually needs to know.
    const glm::vec3 probe = feet + forward * ahead;
    const float ceiling = m_config.mantleMaxHeight + 0.25f;
    const RayHit top = m_physics->RayCast(probe + glm::vec3(0.0f, ceiling, 0.0f),
                                          glm::vec3(0.0f, -1.0f, 0.0f), ceiling);
    if (!top)
    {
        return false;
    }

    const float height = top.position.y - feet.y;
    if (height < m_config.mantleMinHeight || height > m_config.mantleMaxHeight)
    {
        return false;
    }
    // Facing a wall, not a slope. A surface you could walk up is not something you climb.
    if (top.normal.y < 0.7f)
    {
        return false;
    }

    // There has to be something in the way, or this is flat ground and walking is the answer.
    const RayHit wall =
        m_physics->RayCast(feet + glm::vec3(0.0f, height * 0.5f, 0.0f), forward, ahead + 0.1f);
    if (!wall)
    {
        return false;
    }

    // And what is in front has to be the thing whose top that is.
    //
    // The probe above looks down from in front of the player, which finds the top of whatever is
    // under that point. Standing at a wall too tall to climb, that point is on the far side of it,
    // and if anything stands over there at a climbable height, its top is what comes back. The
    // checks that follow all agreed, because they are asking about a ledge that really is there.
    // What none of them asked was whether the wall in between goes on up past it, and the climb
    // itself moves the capsule by setting its position, so nothing stopped the player passing
    // straight through. Tracing forward again at just above the lip is the whole of the question:
    // if something is still in the way up there, this is not the top of it.
    const RayHit beyond = m_physics->RayCast(
        glm::vec3(feet.x, top.position.y + 0.08f, feet.z), forward, ahead + 0.1f);
    if (beyond)
    {
        return false;
    }

    // Enough flat top to stand on. A ledge one centimetre deep is a lip, and climbing onto it drops
    // you straight back off the far side.
    const glm::vec3 landing = probe + forward * m_config.mantleClearance;
    const RayHit far = m_physics->RayCast(landing + glm::vec3(0.0f, ceiling, 0.0f),
                                          glm::vec3(0.0f, -1.0f, 0.0f), ceiling);
    if (!far || std::abs(far.position.y - top.position.y) > m_config.stepHeight)
    {
        return false;
    }

    // And headroom, or the climb ends with the capsule inside a ceiling.
    const float standing = m_config.HeightForStance(PlayerStance::Standing);
    const RayHit above = m_physics->RayCast(top.position + glm::vec3(0.0f, 0.05f, 0.0f),
                                            glm::vec3(0.0f, 1.0f, 0.0f), standing);
    if (above)
    {
        return false;
    }

    outTarget = glm::vec3(landing.x, top.position.y + 0.02f, landing.z);
    outEdge = glm::vec3(wall.position.x, top.position.y, wall.position.z);
    return true;
}

void PlayerController::StepMantle(float dt)
{
    m_state.mantleTime += dt;
    const float duration = std::max(m_state.mantleDuration, 0.05f);
    const float t = std::clamp(m_state.mantleTime / duration, 0.0f, 1.0f);

    // Up first, then over. Doing both at once slides the body through the corner of the ledge,
    // which is what a straight line between two points looks like when there is a solid between
    // them. Rising early and stepping across late is also what the movement actually is.
    const float rise = glm::smoothstep(0.0f, 0.6f, t);
    const float across = glm::smoothstep(0.3f, 0.95f, t);

    glm::vec3 position = m_state.mantleFrom;
    position.y = glm::mix(m_state.mantleFrom.y, m_state.mantleTo.y, rise);
    position.x = glm::mix(m_state.mantleFrom.x, m_state.mantleTo.x, across);
    position.z = glm::mix(m_state.mantleFrom.z, m_state.mantleTo.z, across);

    m_prevPosition = m_state.position;
    m_character.SetPosition(position);
    m_character.SetLinearVelocity(glm::vec3(0.0f));
    m_state.position = position;
    // The velocity reported is what the climb is actually doing, so the body leans and the camera
    // bobs as if it were moving, which it is.
    m_state.velocity = dt > 1e-5f ? (position - m_prevPosition) / dt : glm::vec3(0.0f);
    m_state.grounded = false;
    m_state.fallPeakSpeed = 0.0f;
    m_state.timeSinceGrounded = 0.0f;

    if (t >= 1.0f)
    {
        m_state.mantling = false;
        m_state.velocity = glm::vec3(0.0f);
        m_state.grounded = true;
    }
}

bool PlayerController::TryMountLadder(const PlayerInput& input, bool swimming)
{
    // Pushing forward into one, at its foot or over its top -- or, over its top, backing onto it, to go down it as a ladder is gone
    // down: nothing else takes hold of a ladder, so walking past one, or backing into its foot, does not.
    if (m_ladders == nullptr || m_ladders->empty() || std::abs(input.move.y) < 0.3f || !m_state.ladderReleased)
    {
        return false;
    }
    const bool backing = input.move.y < 0.0f;
    const glm::vec3 wish = ComputeWishDirection(input);
    glm::vec2 heading{wish.x, wish.z};
    if (glm::length(heading) < 1.0e-3f)
    {
        return false;
    }
    heading = glm::normalize(heading);
    for (size_t i = 0; i < m_ladders->size(); ++i)
    {
        const Ladder& ladder = (*m_ladders)[i];
        const glm::vec2 out{ladder.out.x, ladder.out.z};
        const glm::vec2 across{-out.y, out.x};
        const glm::vec2 offset{m_state.position.x - ladder.foot.x, m_state.position.z - ladder.foot.z};
        const float sideways = glm::dot(offset, across);
        const float outward = glm::dot(offset, out);
        if (std::abs(sideways) > ladder.width * 0.5f + 0.15f)
        {
            continue;
        }
        const float top = ladder.foot.y + ladder.height;
        const bool atFoot = !backing && std::abs(m_state.position.y - ladder.foot.y) < 0.5f && outward > 0.0f &&
                            outward < m_config.ladderStandOff + m_config.ladderReach && glm::dot(heading, -out) > 0.75f;
        const bool atTop = std::abs(m_state.position.y - top) < 0.5f &&
                           (ladder.topInFront ? outward > 0.1f && outward < ladder.topOut && glm::dot(heading, -out) > 0.6f
                                              : outward > -1.0f && outward < 0.15f && glm::dot(heading, out) > 0.6f);
        // Or swimming, anywhere along it: swum at, taken hold of where it is met -- a moon pool's, climbed out of the water by.
        const bool fromWater = !backing && swimming && m_state.position.y > ladder.foot.y - 0.5f && m_state.position.y < top + 0.3f && outward > 0.0f &&
                               outward < m_config.ladderStandOff + m_config.ladderReach + 0.25f && glm::dot(heading, -out) > 0.75f; // (a swimmer a little further: nothing to stand on to step up to it)
        if (!atFoot && !atTop && !fromWater)
        {
            continue;
        }
        m_state.climbing = true;
        m_state.ladder = static_cast<int>(i);
        m_state.climbTime = 0.0f;
        m_state.ladderFoot = ladder.foot;
        m_state.ladderOut = ladder.out;
        m_state.ladderHeight = ladder.height;
        m_state.ladderExit = -1.0f;
        m_climbForwardHeld = false;
        if (atTop && !fromWater)
        {
            // Taken from the top: a little way down it already, so that the step on is not also a step off -- and walked onto
            // forward, that forward not taken for up until let go.
            m_state.position.y = top - 0.25f;
            m_climbForwardHeld = !backing;
        }
        else if (fromWater)
        {
            // From the water near its top (a moon pool's surface is a hand under the floor): held a little way down it, to climb on
            // up and out over the top.
            m_state.position.y = std::min(m_state.position.y, top - 0.6f);
            m_state.swimming = false;
        }
        return true;
    }
    return false;
}

float PlayerController::DepthUnder(const glm::vec3& at) const
{
    const float depth = m_water->depth(at);
    if (depth <= 0.0f || m_physics == nullptr)
    {
        return depth;
    }
    // (From a little over the body down, past the bottom of the water: whatever is under it there -- not from over the water, which
    // in a crawlspace under it found the crawlspace's roof, and said the water was nothing deep.)
    const float surface = m_water->SurfaceAt(at);
    const float top = std::min(std::max(surface, at.y), at.y + 0.5f) + 0.1f;
    if (const RayHit under = m_physics->RayCastStatic({at.x, top, at.z}, {0.0f, -1.0f, 0.0f}, top - (surface - depth) + 0.1f))
    {
        return std::min(depth, surface - under.position.y);
    }
    return depth;
}

bool PlayerController::InSwimmingWater(const PlayerInput& input, bool wasSwimming) const
{
    if (m_water == nullptr || !m_water->depth || !m_state.alive)
    {
        return false;
    }
    const glm::vec3 at = m_state.position;
    // (Over what is under it here -- a stair up out of a flooded basement is shallow, however deep the basement.)
    const float depth = DepthUnder(at);
    const float surface = m_water->SurfaceAt(at);
    PlayerStance lowest = input.proneHeld ? PlayerStance::Prone : input.crouchHeld ? PlayerStance::Crouching : PlayerStance::Standing;
    // (Or as low as what is over it lets the body be, whatever the keys ask: along a crawlspace under the water it is swum along, not
    // crawled along the bottom -- the duct's roof keeps it down there, not the keys. Asked of the roof, not the stance: swimming, the
    // body lies as it does in any water.)
    if (m_physics != nullptr && lowest != PlayerStance::Prone)
    {
        const float standing = m_config.HeightForStance(PlayerStance::Standing);
        const RayHit roof = m_physics->RayCast(at + glm::vec3(0.0f, 0.1f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), standing);
        if (roof)
        {
            const float room = roof.distance + 0.1f;
            lowest = room < m_config.HeightForStance(PlayerStance::Crouching) ? PlayerStance::Prone
                     : room < standing                                         ? PlayerStance::Crouching
                                                                               : lowest;
        }
    }
    if (wasSwimming)
    {
        // A swimmer's body is short, its bottom near the eye (swimEyeHeight), so what it has over its feet says nothing:
        // swimming on until it is out over the top of the water (up a bank) or where the water is shallow enough to stand
        // in, the eye of the stance asked for well clear of it.
        if (at.y + m_config.swimEyeHeight > surface + m_config.swimEyeAbove + 0.5f)
        {
            return false;
        }
        return depth > m_config.swimDepth || (depth >= 0.4f && depth > m_config.EyeHeightForStance(lowest) - 0.3f);
    }
    const float over = surface - at.y; // how much water is over the feet
    // Too deep to stand in, and the body in it (not jumping over it from a rock).
    if (depth > m_config.swimDepth && over > 0.6f)
    {
        return true;
    }
    // Or the water over (or all but over) the eye of the stance asked for -- standing, wherever lower is refused (Step).
    // (Kept swimming, above, until the eye is well clear again, so it does not flicker at the edge.)
    if (depth < 0.4f)
    {
        return false;
    }
    return over > m_config.EyeHeightForStance(lowest) - 0.1f;
}

void PlayerController::MoveBody(float up)
{
    if (std::abs(up) < 1.0e-4f)
    {
        return;
    }
    // The body moved up (or down) round an eye that stays where it is.
    m_state.position.y += up;
    m_character.SetPosition(m_state.position);
    m_prevPosition.y += up;
    m_view.eyeHeight -= up;
}

void PlayerController::StepSwim(const PlayerInput& input, float dt)
{
    m_state.swimming = true;
    m_state.grounded = false;
    m_state.onSteepSlope = false;
    m_state.fallPeakSpeed = 0.0f;
    m_state.timeSinceGrounded = 0.0f;
    m_state.jumpBufferTimer = 0.0f;
    // Its body a short one, as a prone one is (swimEyeHeight); out of the water again it stands up (below).
    m_standFromWater = true;
    PlayerInput lying = input;
    lying.crouchHeld = false;
    lying.proneHeld = true;
    UpdateStance(lying, dt);

    // Sprinting through it is harder on stamina, as on land.
    const bool pushing = input.sprint && glm::length(input.move) > 0.4f && m_state.stamina > (m_state.winded ? m_config.staminaSprintAgain : 0.0f);
    if (pushing)
    {
        m_state.stamina = std::max(m_state.stamina - dt / std::max(m_config.sprintSeconds * m_fit[SuitFit::Stamina], 0.1f), 0.0f);
        m_state.staminaRecoveryDelay = m_config.staminaRecoverDelay;
        m_state.winded = m_state.winded || m_state.stamina <= 0.0f;
    }
    else
    {
        m_state.staminaRecoveryDelay = std::max(m_state.staminaRecoveryDelay - dt, 0.0f);
        if (m_state.staminaRecoveryDelay <= 0.0f)
        {
            m_state.stamina = std::min(m_state.stamina + dt * m_fit[SuitFit::Recovery] / std::max(m_config.staminaRecoverSeconds, 0.1f), 1.0f);
        }
        if (m_state.winded && m_state.stamina >= m_config.staminaSprintAgain)
        {
            m_state.winded = false;
        }
    }
    const float speed = pushing ? m_config.swimSprintSpeed : m_config.swimSpeed;
    // Swum the way it looks, up and down as well: forward along the view, pitch and all, across it to the side; up with
    // jump held, down with the crouch key held (the key itself, whatever crouch-toggle makes of it: as a toggle, a dive
    // went on until it was pressed again).
    const float level = std::cos(input.pitch);
    const glm::vec3 look{std::sin(input.yaw) * level, std::sin(input.pitch), -std::cos(input.yaw) * level};
    const glm::vec3 side{std::cos(input.yaw), 0.0f, std::sin(input.yaw)};
    glm::vec3 way = look * input.move.y + side * input.move.x;
    way.y += (input.jumpHeld ? 1.0f : 0.0f) - (input.crouchDown ? 1.0f : 0.0f);
    if (glm::length(way) > 1.0f)
    {
        way = glm::normalize(way);
    }
    const glm::vec3 target = way * speed;
    // Water drags: slow to get going, and to stop -- with nothing pushing, what it came in with carried on through the water
    // the way it was going, gliding and dying away; up and down, stopping sooner, so a dive let go of is left about where it was.
    glm::vec3 velocity = m_state.velocity;
    const bool swum = glm::length(way) > 0.05f;
    const glm::vec3 eased = (target - velocity) * glm::vec3(1.0f - std::exp(-(swum ? 3.5f : 2.0f) * dt), 1.0f - std::exp(-(swum ? 3.5f : 5.0f) * dt),
                                                            1.0f - std::exp(-(swum ? 3.5f : 2.0f) * dt));
    velocity += eased;
    // (Coming back up after going in, the buoyancy's own damping is all that slows it, below: dragged as well, it crept up the last
    // half metre for seconds.)
    if (m_resurface && way.y > -0.1f && std::abs(way.y) < 0.05f)
    {
        velocity.y = m_state.velocity.y;
    }

    // Under the surface it neither floats up nor sinks: it stays at the depth it is left at. At the surface it floats,
    // its eye just over the water, and is held there unless it swims down.
    // (On the waves where it is: lifted and let down as they pass.)
    float floating = m_water->SurfaceAt(m_state.position) + m_config.swimEyeAbove - m_config.swimEyeHeight;
    const float y = m_state.position.y;
    // At a bank, pushing into it with its top in reach over the feet: up out onto it, as anybody climbs out of water.
    const glm::vec2 flatWay{way.x, way.z};
    if (glm::length(flatWay) > 0.1f && m_physics != nullptr)
    {
        const glm::vec3 toward = glm::normalize(glm::vec3(flatWay.x, 0.0f, flatWay.y));
        if (const RayHit below = m_physics->RayCastStatic(m_state.position + toward * 0.55f + glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 1.6f))
        {
            const float top = below.position.y;
            if (top > y + 0.02f && top < y + 0.95f)
            {
                floating = std::max(floating, top + 0.05f);
                velocity.y = std::max(velocity.y, std::min((floating - y) * 4.0f, m_config.swimVerticalSpeed));
            }
        }
    }
    const bool diving = way.y < -0.1f;
    // (Still to come back up while it is over the surface as it goes in, as much as under it after: only at the surface is it there.)
    m_resurface = m_resurface && !diving && (y < floating - 0.03f || y > floating + 0.02f);
    // Over where it floats, coming down -- just come in from over the water (jumped or fallen in, its short swimmer's body raised
    // round an eye still over the water as it went in): falling on into it under its own weight, with what it came down with, then
    // slowed by the water and buoyed back up -- not dropped to the surface in one go and held there. (Going in off a deck, the eye
    // was snatched most of a metre down in a moment, and the plunge lost.)
    const float came = m_state.velocity.y;
    if (y > floating + 0.15f || (y > floating + 0.02f && came < -1.0f))
    {
        velocity.y = std::min(came, 0.0f) - 9.81f * m_config.gravityScale * dt;
    }
    else if (!diving && !m_resurface && y > floating - 0.25f && std::abs(came) < 1.2f)
    {
        // At it: riding it, lifted and let down with the waves as they pass (straight to it, not eased: eased on top of being
        // drawn back to it, it bobbed through it, the eye in and out of the water).
        velocity.y = std::clamp((floating - y) * 2.0f, -m_config.swimVerticalSpeed, m_config.swimVerticalSpeed);
    }
    else if (!diving && (y > floating - 0.6f || m_resurface))
    {
        // Buoyed up to float: drawn to it as a spring is, damped just enough never to overshoot (critically: its damping
        // twice the root of its stiffness) -- so let go of a dive, or come up from a plunge, it rises gently and settles at
        // the surface, not snatched up to it. (Never over it: below.)
        constexpr float kBuoyancy = 3.0f;
        const float damping = 2.0f * std::sqrt(kBuoyancy);
        velocity.y += ((floating - y) * kBuoyancy - velocity.y * damping) * dt;
        velocity.y = std::min(velocity.y, m_config.swimVerticalSpeed);
    }
    // Never up over it (rising to it, stopped there; over it already, it comes down as above).
    if (velocity.y > 0.0f && y + velocity.y * dt > floating)
    {
        velocity.y = std::max((floating - y) / dt, 0.0f);
    }
    m_state.velocity = velocity;
    const glm::vec2 flat{velocity.x, velocity.z};

    m_prevPosition = m_character.GetPosition();
    m_character.SetLinearVelocity(m_state.velocity);
    m_character.Update(dt, glm::vec3(0.0f));
    m_state.position = m_character.GetPosition();
    m_debug.targetSpeed = speed;
    m_debug.horizontalSpeed = glm::length(flat);
}

void PlayerController::StepClimb(const PlayerInput& input, float dt)
{
    if (m_ladders == nullptr || m_state.ladder < 0 || m_state.ladder >= static_cast<int>(m_ladders->size()))
    {
        m_state.climbing = false;
        m_state.ladder = -1;
        m_state.ladderExit = -1.0f;
        return;
    }
    const Ladder& ladder = (*m_ladders)[static_cast<size_t>(m_state.ladder)];
    m_state.climbTime += dt;
    const float top = ladder.foot.y + ladder.height;

    // Let go: pushed off it, backwards, and falling.
    if (input.jump || !m_state.alive)
    {
        m_state.climbing = false;
        m_state.ladder = -1;
        m_state.ladderExit = -1.0f;
        const glm::vec3 push = ladder.out * 2.0f + glm::vec3(0.0f, 0.5f, 0.0f);
        m_character.SetLinearVelocity(push);
        m_state.velocity = push;
        return;
    }

    // Forward is up and back is down, wherever the eye is looking (you, 2026-11-03: looking down a ladder turned them round, and
    // confused) -- but taken from its top walking forward onto it, forward does nothing until it is let go.
    float direction = std::clamp(input.move.y, -1.0f, 1.0f);
    if (m_climbForwardHeld)
    {
        m_climbForwardHeld = input.move.y > 0.1f;
        direction = std::min(direction, 0.0f);
    }
    const glm::vec3 hang = ladder.foot + ladder.out * m_config.ladderStandOff;
    // Stepping off its top onto the floor in front of it, holding its rails: level with that floor, back off the ladder onto it,
    // and let go. (Over the top of what it is on, below, it is a ledge's climb instead.)
    if (m_state.ladderExit >= 0.0f)
    {
        constexpr float kStepOffSeconds = 0.7f;
        m_state.ladderExit = std::min(m_state.ladderExit + dt / kStepOffSeconds, 1.0f);
        const glm::vec3 off = ladder.foot + ladder.out * ladder.topOut;
        const float back = glm::smoothstep(0.1f, 1.0f, m_state.ladderExit);
        glm::vec3 at{glm::mix(hang.x, off.x, back), top + 0.02f, glm::mix(hang.z, off.z, back)};
        m_prevPosition = m_state.position;
        m_character.SetPosition(at);
        m_character.SetLinearVelocity(glm::vec3(0.0f));
        m_state.position = at;
        m_state.velocity = dt > 1.0e-5f ? (at - m_prevPosition) / dt : glm::vec3(0.0f);
        m_state.grounded = true;
        m_state.fallPeakSpeed = 0.0f;
        m_state.timeSinceGrounded = 0.0f;
        if (m_state.ladderExit >= 1.0f)
        {
            m_state.climbing = false;
            m_state.ladder = -1;
            m_state.ladderExit = -1.0f;
            m_state.ladderReleased = false;
        }
        return;
    }
    glm::vec3 position = m_state.position;
    const float settle = std::min(dt * 14.0f, 1.0f);
    position.x += (hang.x - position.x) * settle;
    position.z += (hang.z - position.z) * settle;
    position.y = std::clamp(position.y + direction * m_config.climbSpeed * dt, ladder.foot.y, top);

    // Down at its foot and still going down: off, standing on the floor.
    if (direction < -0.1f && position.y <= ladder.foot.y + 0.001f)
    {
        m_state.climbing = false;
        m_state.ladder = -1;
        m_state.ladderExit = -1.0f;
    }
    // Up at its top and still going up: off it -- stepping back onto the floor in front of it, holding its rails (a hatch's), or
    // over the top of what it is on, the way a ledge is climbed.
    else if (direction > 0.1f && position.y >= top - 0.001f && m_state.climbTime > 0.35f && ladder.topInFront)
    {
        m_state.ladderExit = 0.0f;
    }
    else if (direction > 0.1f && position.y >= top - 0.001f && m_state.climbTime > 0.35f)
    {
        m_state.climbing = false;
        m_state.ladder = -1;
        m_state.ladderExit = -1.0f;
        m_state.mantling = true;
        m_state.mantleTime = 0.0f;
        m_state.mantleDuration = 0.6f;
        m_state.mantleFrom = position;
        m_state.mantleTo = ladder.foot - ladder.out * 0.8f;
        m_state.mantleTo.y = top + 0.02f;
        m_state.mantleEdge = glm::vec3(ladder.foot.x, top, ladder.foot.z);
        return;
    }

    m_prevPosition = m_state.position;
    m_character.SetPosition(position);
    m_character.SetLinearVelocity(glm::vec3(0.0f));
    m_state.position = position;
    m_state.velocity = dt > 1.0e-5f ? (position - m_prevPosition) / dt : glm::vec3(0.0f);
    m_state.grounded = !m_state.climbing;
    m_state.fallPeakSpeed = 0.0f;
    m_state.timeSinceGrounded = 0.0f;
}

void PlayerController::Step(const PlayerInput& input, float dt)
{
    if (!m_initialized || dt <= 0.0f)
    {
        return;
    }

    m_state.yaw = input.yaw;
    m_state.pitch = input.pitch;
    m_state.jumpedThisTick = false;
    m_state.landedThisTick = false;
    m_debug.jumpConsumedBuffer = false;
    m_debug.jumpUsedCoyote = false;

    // The dead do not walk, climb or stand up. Gravity still applies, so a body killed in mid-air
    // comes down rather than hanging there, and the look angles still track so a corpse can be
    // looked around from while somebody is spectating it.
    PlayerInput living = input;
    if (!m_state.alive)
    {
        living = PlayerInput{};
        living.yaw = input.yaw;
        living.pitch = input.pitch;
        m_state.mantling = false;
        m_state.climbing = false;
        m_state.ladder = -1;
        m_state.ladderExit = -1.0f;
    }
    PlayerInput& effective = living;
    // Just off a ladder at its top, still pushing on as when climbing: held where it stepped off until that push is let go of, or
    // it would walk straight on back into the hatch it came up through.
    if (input.move.y < 0.3f)
    {
        m_state.ladderReleased = true;
    }
    if (!m_state.ladderReleased)
    {
        effective.move = glm::vec2(0.0f);
    }

    if (m_attached)
    {
        // Held where something else put them: inside a locker now, carried by a creature later.
        // Movement is not simulated at all rather than being fed zero input, because a capsule
        // that overlaps geometry gets pushed out by depenetration however still it is being asked
        // to stand. That is what drifted the player out through the side of a locker.
        m_character.SetPosition(m_attachPosition);
        m_character.SetLinearVelocity(glm::vec3(0.0f));
        m_prevPosition = m_state.position; // (from where it was a step ago: eased between, if it is being carried)
        m_state.position = m_attachPosition;
        m_state.velocity = glm::vec3(0.0f);
        m_state.grounded = true;
        m_state.fallPeakSpeed = 0.0f;
        m_state.timeSinceGrounded = 0.0f;
        // Getting their breath back meanwhile (sat in the shuttle after a run, the panting went on and on).
        m_state.staminaRecoveryDelay = std::max(m_state.staminaRecoveryDelay - dt, 0.0f);
        if (m_state.staminaRecoveryDelay <= 0.0f)
        {
            m_state.stamina = std::min(m_state.stamina + dt * m_fit[SuitFit::Recovery] / std::max(m_config.staminaRecoverSeconds, 0.1f), 1.0f);
            m_state.winded = m_state.winded && m_state.stamina < m_config.staminaSprintAgain;
        }
        UpdateStance(effective, dt);
        return;
    }

    // A climb is a fixed path, not a simulation. Nothing below runs while one is in progress: the
    // player has committed, which is the cost of the shortcut.
    if (m_state.mantling)
    {
        StepMantle(dt);
        UpdateStance(effective, dt);
        return;
    }

    // In water too deep to stand in: swimming, and nothing else. Going into it and out of it the body changes height round
    // the eye -- a swimmer's short body under it, a standing one down to the ground -- and the eye is left where it was, eased
    // to its new height from there (it jumped a metre and more).
    const bool wasSwimming = m_state.swimming;
    m_state.swimming = false;
    // Not lying down or crouching where the water would be over the eye: the stance is refused (as under a low roof), not
    // swum. (Over the feet, or while swimming over the bottom.)
    if (m_water != nullptr && m_water->depth && m_state.alive && (effective.proneHeld || effective.crouchHeld))
    {
        const float depth = DepthUnder(m_state.position);
        const float over = depth < 0.05f ? 0.0f : wasSwimming ? depth : m_water->SurfaceAt(m_state.position) - m_state.position.y;
        const auto drowns = [&](PlayerStance stance) { return over > m_config.EyeHeightForStance(stance) - 0.1f; };
        if (effective.proneHeld && drowns(PlayerStance::Prone))
        {
            effective.proneHeld = false;
            // Left crouching only if it already was.
            effective.crouchHeld = effective.crouchHeld || m_state.stance == PlayerStance::Crouching;
        }
        if (effective.crouchHeld && drowns(PlayerStance::Crouching))
        {
            effective.crouchHeld = false;
        }
    }
    if (!m_state.climbing && InSwimmingWater(effective, wasSwimming))
    {
        // Swum at a ladder: taken hold of where it is met, and climbed up out of the water by (a moon pool's).
        if (wasSwimming && m_state.alive && TryMountLadder(effective, true))
        {
            PlayerInput upright = effective;
            upright.crouchHeld = false;
            upright.proneHeld = false;
            UpdateStance(upright, dt);
            StepClimb(effective, dt);
            return;
        }
        if (!wasSwimming)
        {
            float raise = std::max(m_view.eyeHeight - m_config.swimEyeHeight, 0.0f);
            if (m_physics != nullptr && raise > 0.0f)
            {
                if (const RayHit over = m_physics->RayCastStatic(m_state.position + glm::vec3(0.0f, m_view.eyeHeight, 0.0f), {0.0f, 1.0f, 0.0f}, raise + 0.3f))
                {
                    raise = std::max(over.distance - 0.3f, 0.0f);
                }
            }
            MoveBody(raise);
            m_resurface = true;
        }
        StepSwim(effective, dt);
        return;
    }
    if (wasSwimming)
    {
        float lower = std::max(m_config.EyeHeightForStance(PlayerStance::Standing) - m_view.eyeHeight, 0.0f);
        if (m_physics != nullptr && lower > 0.0f)
        {
            if (const RayHit under = m_physics->RayCastStatic(m_state.position + glm::vec3(0.0f, 0.05f, 0.0f), {0.0f, -1.0f, 0.0f}, lower + 0.05f))
            {
                lower = std::max(under.distance - 0.05f, 0.0f);
            }
        }
        MoveBody(-lower);
    }
    // Out of the water on your feet, whatever the crouch and prone keys were doing while you swam (held to dive, the body
    // came out crawling and was drawn down flat onto the shore): standing until both are let go.
    if (m_standFromWater)
    {
        if (!effective.crouchHeld && !effective.proneHeld)
        {
            m_standFromWater = false;
        }
        effective.crouchHeld = false;
        effective.proneHeld = false;
    }

    // On a ladder, or taking hold of one: moved along it, standing, and nothing else.
    if (m_state.climbing || (m_state.alive && TryMountLadder(effective)))
    {
        PlayerInput upright = effective;
        upright.crouchHeld = false;
        upright.proneHeld = false;
        UpdateStance(upright, dt);
        StepClimb(effective, dt);
        return;
    }

    // --- Ground state, as resolved by the previous character update -----------------------------
    const GroundState ground = m_character.GetGroundState();
    const bool wasGrounded = m_state.grounded;
    m_state.grounded = ground == GroundState::Grounded;
    m_state.onSteepSlope = ground == GroundState::SteepGround;
    m_state.groundNormal = m_character.GetGroundNormal();
    m_debug.slopeAngleDegrees =
        glm::degrees(std::acos(std::clamp(m_state.groundNormal.y, -1.0f, 1.0f)));

    // --- Landing ---------------------------------------------------------------------------------
    if (m_state.grounded && !wasGrounded)
    {
        m_state.landedThisTick = true;
        m_state.landingImpactSpeed = m_state.fallPeakSpeed;
        m_pendingLandingImpact = std::max(m_pendingLandingImpact, m_state.fallPeakSpeed);

        if (m_config.fallDamageEnabled && m_state.fallPeakSpeed > m_config.fallDamageMinSpeed)
        {
            const float span = std::max(m_config.fallDamageLethalSpeed - m_config.fallDamageMinSpeed, 0.01f);
            const float severity = (m_state.fallPeakSpeed - m_config.fallDamageMinSpeed) / span;
            ApplyDamage(std::clamp(severity, 0.0f, 1.0f) * 100.0f * m_fit[SuitFit::Falls], "fall");
        }
        m_state.fallPeakSpeed = 0.0f;
    }
    if (m_state.grounded)
    {
        m_state.fallPeakSpeed = 0.0f;
        m_state.timeSinceGrounded = 0.0f;
    }
    else
    {
        m_state.fallPeakSpeed = std::max(m_state.fallPeakSpeed, -m_state.velocity.y);
        m_state.timeSinceGrounded += dt;
    }

    // --- Jump buffering --------------------------------------------------------------------------
    m_state.jumpBufferTimer = std::max(0.0f, m_state.jumpBufferTimer - dt);
    if (effective.jump)
    {
        m_state.jumpBufferTimer = m_config.jumpBufferTime;
    }

    UpdateStance(effective, dt);

    // --- Horizontal velocity ---------------------------------------------------------------------
    const glm::vec3 wish = ComputeWishDirection(effective);
    const glm::vec2 wishFlat{wish.x, wish.z};
    const float wishLength = glm::length(wishFlat);
    const glm::vec2 wishDir = wishLength > 1e-4f ? wishFlat / wishLength : glm::vec2(0.0f);

    // --- Stamina ---------------------------------------------------------------------------------
    // Spent by sprinting and recovered by not, after a pause. Once it is gone you have to let a
    // little back before you can sprint again, or sprint flickers on and off at zero and the player
    // runs at a permanent limp.
    const bool wantsSprint =
        effective.sprint && effective.move.y > 0.4f && m_state.stance == PlayerStance::Standing;
    const bool canSprint = m_state.stamina > (m_state.winded ? m_config.staminaSprintAgain : 0.0f);
    const bool sprinting = wantsSprint && canSprint && m_state.alive;

    if (sprinting)
    {
        m_state.stamina =
            std::max(m_state.stamina - dt / std::max(m_config.sprintSeconds * m_fit[SuitFit::Stamina], 0.1f), 0.0f);
        m_state.staminaRecoveryDelay = m_config.staminaRecoverDelay;
        if (m_state.stamina <= 0.0f)
        {
            m_state.winded = true;
        }
    }
    else
    {
        m_state.staminaRecoveryDelay = std::max(m_state.staminaRecoveryDelay - dt, 0.0f);
        if (m_state.staminaRecoveryDelay <= 0.0f)
        {
            m_state.stamina =
                std::min(m_state.stamina + dt * m_fit[SuitFit::Recovery] / std::max(m_config.staminaRecoverSeconds, 0.1f), 1.0f);
        }
        if (m_state.stamina >= m_config.staminaSprintAgain)
        {
            m_state.winded = false;
        }
    }
    float targetSpeed = m_config.SpeedForStance(m_state.stance, sprinting, effective.walk) *
                        std::clamp(effective.speedScale, 0.05f, 1.0f) * m_fit[SuitFit::Speed];

    // Injury. Below the threshold a player slows down, all the way to a limp at the point of death.
    // Health that does nothing until it reaches zero is an accounting entry, not a wound.
    const float healthFraction = std::clamp(m_state.health / 100.0f, 0.0f, 1.0f);
    if (healthFraction < m_config.injuryThreshold)
    {
        const float hurt = 1.0f - healthFraction / std::max(m_config.injuryThreshold, 0.01f);
        targetSpeed *= glm::mix(1.0f, m_config.injuredSpeedScale, hurt);
    }

    // Slower sideways and slower still backwards, blended so there is no discontinuity.
    if (wishLength > 1e-4f)
    {
        const glm::vec2 normalized = effective.move / std::max(glm::length(effective.move), 1e-4f);
        float directionScale = 1.0f;
        if (normalized.y < 0.0f)
        {
            directionScale = glm::mix(1.0f, m_config.backwardScale, -normalized.y);
        }
        directionScale = glm::mix(directionScale, directionScale * m_config.strafeScale,
                                  std::abs(normalized.x));
        targetSpeed *= directionScale;
    }
    m_debug.targetSpeed = wishLength > 1e-4f ? targetSpeed : 0.0f;

    glm::vec2 horizontal{m_state.velocity.x, m_state.velocity.z};
    const glm::vec2 targetVelocity = wishDir * (targetSpeed * std::min(wishLength, 1.0f));

    if (m_state.grounded)
    {
        // Move towards the target velocity at a bounded rate. This gives crisp, predictable control
        // with no drift, which is what stops a first-person controller feeling floaty.
        const float rate = wishLength > 1e-4f ? m_config.groundAcceleration : m_config.groundDeceleration;
        horizontal += ClampLength(targetVelocity - horizontal, rate * dt);
    }
    else if (wishLength > 1e-4f)
    {
        // In the air momentum is preserved: input steers, it does not brake.
        horizontal += ClampLength(targetVelocity - horizontal, m_config.airAcceleration * dt);
    }

    // Lying down, the body is out behind the eye a metre and a half, and the capsule is only round the eye: nothing kept the legs out of
    // a wall behind -- backing up, or the body coming round as it turns -- and they went through it (you, 2026-12-06: crawling clips into
    // walls). Traced back along the body at the height of the legs: no further back into what is there, and eased forward out of it if
    // the legs are already in it.
    if (m_state.stance == PlayerStance::Prone && m_state.grounded && m_physics != nullptr)
    {
        const float heading = std::isfinite(m_bodyHeading) ? m_bodyHeading : m_state.yaw;
        const glm::vec2 along{std::sin(heading), -std::cos(heading)};
        const glm::vec3 back{-along.x, 0.0f, -along.y};
        const glm::vec3 across{std::cos(heading), 0.0f, std::sin(heading)};
        constexpr float kBody = 1.45f; // from under the eye back to the boots
        float nearest = kBody;
        for (const float side : {-0.14f, 0.0f, 0.14f})
        {
            const glm::vec3 from = m_state.position + glm::vec3(0.0f, 0.24f, 0.0f) + across * side;
            const RayHit hit = m_physics->RayCastStatic(from, back, kBody);
            // (A wall, not the slope of the floor behind.)
            if (hit && std::abs(hit.normal.y) < 0.7f)
            {
                nearest = std::min(nearest, hit.distance);
            }
        }
        if (nearest < kBody)
        {
            const float backward = -glm::dot(horizontal, along);
            if (backward > 0.0f)
            {
                horizontal += along * backward;
            }
            const float push = std::min((kBody - nearest) * 3.0f, 0.9f);
            const float forward = glm::dot(horizontal, along);
            if (forward < push)
            {
                horizontal += along * (push - forward);
            }
        }
    }

    // --- Vertical velocity -------------------------------------------------------------------------
    float verticalVelocity = m_state.velocity.y;
    const float risingGravity = kEarthGravity * m_config.gravityScale;

    if (m_state.grounded && !m_state.jumpedThisTick)
    {
        // Follow whatever the ground itself is doing, and never accumulate downward speed while
        // standing still.
        verticalVelocity = std::min(0.0f, m_character.GetGroundVelocity().y);
    }
    else
    {
        const float gravity =
            kEarthGravity * (verticalVelocity < 0.0f ? m_config.fallGravityScale : m_config.gravityScale);
        verticalVelocity -= gravity * dt;
    }

    // --- Mantle -------------------------------------------------------------------------------------
    // Checked before the jump and on the same button. Pressing jump at a ledge you could climb
    // should climb it rather than bouncing you off the front of it, and a separate key for climbing
    // is a key nobody presses.
    //
    // It works in the air too, so running at a wall and jumping catches the top, which is both what
    // people try and what makes the movement feel like it belongs to a body.
    if (m_state.jumpBufferTimer > 0.0f && m_state.alive)
    {
        glm::vec3 target{0.0f};
        glm::vec3 edge{0.0f};
        if (FindMantle(effective, target, edge))
        {
            m_state.mantling = true;
            m_state.mantleTime = 0.0f;
            m_state.mantleFrom = m_state.position;
            m_state.mantleTo = target;
            m_state.mantleEdge = edge;
            const float height = std::max(target.y - m_state.position.y, 0.0f);
            const float reachedFraction =
                std::clamp(height / std::max(m_config.mantleMaxHeight, 0.01f), 0.0f, 1.0f);
            m_state.mantleDuration =
                glm::mix(m_config.mantleSecondsLow, m_config.mantleSecondsHigh, reachedFraction);
            m_state.jumpBufferTimer = 0.0f;
            StepMantle(dt);
            return;
        }
    }

    // --- Jump ---------------------------------------------------------------------------------------
    const bool withinCoyoteWindow = m_state.timeSinceGrounded <= m_config.coyoteTime;
    const bool canJump = (m_state.grounded || withinCoyoteWindow) && !m_state.onSteepSlope &&
                         m_state.stance != PlayerStance::Prone && m_state.alive;
    if (m_state.jumpBufferTimer > 0.0f && canJump)
    {
        // Solve for the take-off speed that reaches exactly jumpHeight, so changing gravityScale
        // alters the arc's shape without changing how high the player can reach.
        float jumpSpeed = std::sqrt(2.0f * risingGravity * std::max(m_config.jumpHeight, 0.0f));
        if (m_state.stance == PlayerStance::Crouching)
        {
            jumpSpeed *= 0.8f;
        }
        verticalVelocity = jumpSpeed;
        m_state.jumpedThisTick = true;
        m_debug.jumpConsumedBuffer = true;
        m_debug.jumpUsedCoyote = !m_state.grounded;
        m_state.jumpBufferTimer = 0.0f;
        m_state.grounded = false;
        m_state.timeSinceGrounded = m_config.coyoteTime + 1.0f; // no double jump from the same window
    }

    m_state.velocity = glm::vec3(horizontal.x, verticalVelocity, horizontal.y);

    // --- Advance the character ----------------------------------------------------------------------
    m_prevPosition = m_character.GetPosition();
    const float expectedDeltaY = m_state.velocity.y * dt;

    m_character.SetLinearVelocity(m_state.velocity);
    m_character.Update(dt, glm::vec3(0.0f, -risingGravity, 0.0f));

    m_state.position = m_character.GetPosition();
    // Read the velocity back: walking into a wall must actually remove that component, otherwise
    // the controller keeps pretending it is moving.
    m_state.velocity = m_character.GetLinearVelocity();

    // --- Stair smoothing -----------------------------------------------------------------------------
    // Walking up a step teleports the capsule upwards within a single tick. Feeding that straight to
    // the camera reads as a jolt, so the difference between where physics put us and where our own
    // velocity would have put us is handed to the view as an offset that decays away.
    const float actualDeltaY = m_state.position.y - m_prevPosition.y;

    // What walking along the ground we are already on would have raised us by.
    //
    // Without this, a ramp is indistinguishable from a staircase and was treated as one. Walking on
    // a slope, our own velocity is very nearly horizontal and the physics lifts us as we go, so the
    // difference between the two was the whole of the climb — about two centimetres a tick at
    // walking pace on a twenty-five degree ramp, which is well over the threshold below. Every
    // single tick was therefore recorded as a step up, the view pulled the camera down by it and
    // then let it recover, and what that looks like is the whole body juddering on every slope in
    // the game. On a staircase the ground under the foot is flat and this term is zero, so a real
    // step is still the whole jump and is still smoothed.
    float slopeRise = 0.0f;
    if (m_character.IsGrounded() && m_state.groundNormal.y > 0.10f)
    {
        const glm::vec3 moved = m_state.position - m_prevPosition;
        slopeRise = -(moved.x * m_state.groundNormal.x + moved.z * m_state.groundNormal.z) /
                    m_state.groundNormal.y;
    }
    const float stepDelta = actualDeltaY - expectedDeltaY - slopeRise;
    m_debug.lastStepUp = stepDelta;
    if (m_character.IsGrounded() && std::abs(stepDelta) > 0.004f &&
        std::abs(stepDelta) < m_config.stepHeight * 2.5f)
    {
        m_pendingStepOffset -= stepDelta;
    }

    if (m_state.grounded)
    {
        const float distance = glm::length(glm::vec2(m_state.velocity.x, m_state.velocity.z)) * dt;
        m_state.strideDistance += distance;
        // Integrated rather than derived from the total distance, because the stride length changes
        // with speed; dividing a running total by a moving divisor would jump the phase, and the
        // legs with it, every time the player sped up or slowed down.
        m_state.stridePhase =
            glm::fract(m_state.stridePhase +
                       distance / m_config.StrideLength(m_state.HorizontalSpeed(), m_state.stance));
    }

    // Leaning. Sprinting cancels it, since nobody peeks round a corner at a run.
    const float leanTarget = (m_config.leanEnabled && !sprinting && m_state.stance != PlayerStance::Prone)
                                 ? std::clamp(input.lean, -1.0f, 1.0f)
                                 : 0.0f;
    m_state.leanAmount = SmoothTowards(m_state.leanAmount, leanTarget, m_config.leanSpeed, dt);

    m_debug.horizontalSpeed = m_state.HorizontalSpeed();
}

void PlayerController::UpdateView(float dt, float alpha)
{
    if (!m_initialized || dt <= 0.0f)
    {
        return;
    }

    // Render between the two most recent simulation states, so a 144 Hz display does not show the
    // 60 Hz simulation stepping.
    const glm::vec3 renderPosition = glm::mix(m_prevPosition, m_state.position, std::clamp(alpha, 0.0f, 1.0f));
    m_view.renderPosition = renderPosition;

    // Lower on a slope, which is what gives the legs anywhere to go.
    //
    // The proportions leave almost nothing spare: the hip sits at 0.530 of standing height and the
    // leg plus ankle comes to 0.542, about two per cent in hand. On the flat that is enough. Walking
    // up a ramp the trailing foot is behind the body and below it and the two add together into a
    // reach the leg does not have — measured at 0.998 of its own length, dead straight — so the foot
    // is pulled in towards the hip and the stride collapses into a shuffle.
    //
    // Shifting the stance up the slope and shortening the stride were both tried and both measured:
    // the leg stays at 0.998 through every value of either, because the shortfall is vertical and
    // neither of them is. Bending the knees is the only thing that makes any, and bending your knees
    // lowers your head: the body is anchored to the eye, so dropping the pelvis alone nets out to
    // nothing once the head is put back on the camera.
    //
    // Which is also what a person does on a hill, and it is small: nine centimetres at twenty-five
    // degrees, eased in like any other change of stance.
    const float slope = m_state.grounded && m_state.groundNormal.y > 0.10f
                            ? glm::length(glm::vec2(m_state.groundNormal.x, m_state.groundNormal.z)) /
                                  m_state.groundNormal.y
                            : 0.0f;
    const float slopeCrouch = std::min(slope * m_config.eyeSlopeCrouch, m_config.eyeSlopeCrouchMax);
    // Eased, and no faster than a body can get down: eased alone, going prone from standing dropped the eye
    // a metre and a quarter at eleven metres a second at the start of it, which was the camera snapping to
    // the floor. Down to the floor now takes about half a second.
    {
        constexpr float kMostEyeSpeed = 2.4f; // metres a second
        const float wanted = m_state.swimming ? m_config.swimEyeHeight : m_config.EyeHeightForStance(m_state.stance) - slopeCrouch;
        const float eased = SmoothTowards(m_view.eyeHeight, wanted,
                                          m_config.eyeTransitionSpeed, dt);
        // (And no more than a thirtieth of a second's worth in one frame, however long the frame: a frame held up -- something loaded the
        // first time it was wanted -- dropped the eye half the way to the floor at once, the camera snapping down on going prone.)
        const float most = kMostEyeSpeed * std::min(dt, 1.0f / 30.0f);
        m_view.eyeHeight += std::clamp(eased - m_view.eyeHeight, -most, most);
    }

    // Absorb any stair step recorded by the simulation, then decay the offset away.
    m_view.stepOffset = std::clamp(m_view.stepOffset + m_pendingStepOffset, -m_config.stepSmoothMax,
                                   m_config.stepSmoothMax);
    m_pendingStepOffset = 0.0f;
    m_view.stepOffset *= std::exp(-m_config.stepSmoothSpeed * dt);
    if (std::abs(m_view.stepOffset) < 1e-4f)
    {
        m_view.stepOffset = 0.0f;
    }

    // Landing kick, modelled as a critically damped spring so it settles without oscillating.
    if (m_pendingLandingImpact > 0.0f)
    {
        const float dip = std::min(m_pendingLandingImpact * m_config.landingDipPerSpeed, m_config.landingDipMax);
        m_view.landingDip -= dip;
        m_view.landingDipVelocity = 0.0f;
        m_pendingLandingImpact = 0.0f;
    }
    const float omega = std::max(m_config.landingRecoverSpeed, 0.01f);
    const float springAcceleration =
        -omega * omega * m_view.landingDip - 2.0f * omega * m_view.landingDipVelocity;
    m_view.landingDipVelocity += springAcceleration * dt;
    m_view.landingDip += m_view.landingDipVelocity * dt;

    // Head bob, driven by distance travelled rather than time so it stays in step with the stride
    // regardless of speed.
    const float speed = m_state.HorizontalSpeed();
    if (m_state.grounded && speed > 0.15f && m_config.bobAmount > 0.0f)
    {
        // Deepest at each footfall and never above standing height, which is what a real gait does
        // to your eyeline. It is not decoration: the body anchors itself to the eye, so this dip is
        // also what lowers the hips far enough for a leg to reach forward and plant a step.
        const float phase = m_state.stridePhase * glm::two_pi<float>();
        const float dip = (1.0f + std::cos(phase * 2.0f)) * 0.5f;
        const float intensity =
            std::min(speed / std::max(m_config.moveSpeed, 0.1f), m_config.bobSprintScale);
        const float target = -(m_config.bobWalkLower + dip * m_config.bobAmount) * intensity;
        // Eased in, so setting off does not drop the camera in one frame.
        m_view.bobOffset = SmoothTowards(m_view.bobOffset, target, 12.0f, dt);
    }
    else
    {
        m_view.bobOffset = SmoothTowards(m_view.bobOffset, 0.0f, 10.0f, dt);
    }

    m_view.yaw = m_state.yaw;
    m_view.pitch = m_state.pitch;
    // Leaning right tips the head right, so the up vector tips right and the horizon rolls the other
    // way. Rotating about the view axis, that needs a positive angle; negating it rolled the camera
    // into the lean instead of with it.
    m_view.leanRoll = m_state.leanAmount * glm::radians(m_config.leanAngleDegrees);

    // Climbing a ledge, low over the top -- crouched on it, leaning out over the hands -- before standing up on it, not hoisted up the
    // wall to a standing height while still in front of it (you, 2026-12-06: rework the climb). Out over the top a little too.
    glm::vec3 mantleShift{0.0f};
    if (m_state.mantling)
    {
        const float t = std::clamp(m_state.mantleTime / std::max(m_state.mantleDuration, 0.05f), 0.0f, 1.0f);
        const glm::vec3 travel = m_state.mantleTo - m_state.mantleFrom;
        const glm::vec3 flat{travel.x, 0.0f, travel.z};
        const glm::vec3 over = glm::length(flat) > 1e-4f ? glm::normalize(flat) : glm::vec3(0.0f);
        const float low = std::sin(glm::pi<float>() * std::pow(t, 0.8f));
        mantleShift = glm::vec3(0.0f, -0.42f * low, 0.0f) + over * (0.12f * low);
    }
    m_view.eyePosition =
        renderPosition +
        glm::vec3(0.0f, m_view.eyeHeight + m_view.stepOffset + m_view.landingDip + m_view.bobOffset, 0.0f) + mantleShift;
    // Shift the eye sideways as well as rolling it, so leaning actually moves the viewpoint out
    // past cover rather than only tilting the picture.
    m_view.eyePosition += m_config.LeanEyeShift(m_state.leanAmount, m_view.Right());

    // And then make sure it is not inside anything.
    //
    // The eye is a stack of offsets and several of them move it away from the middle of the
    // capsule: leaning pushes it sideways out past cover, a step pulls it down, a landing dips it,
    // the walk bobs it. Each is reasonable alone, and together they put the camera through a wall
    // or into the floor. That is what "the camera is in the map" is, and no amount of tuning the
    // individual offsets fixes it, because the fault is in the total.
    //
    // Traced from a point that is always well inside the player, so whatever it finds is genuinely
    // between the body and the eye rather than something the eye is standing on.
    if (m_physics != nullptr)
    {
        const float inside = std::min(m_view.eyeHeight, m_config.HeightForStance(m_state.stance) * 0.5f);
        const glm::vec3 from = renderPosition + glm::vec3(0.0f, inside, 0.0f);
        const glm::vec3 toEye = m_view.eyePosition - from;
        const float distance = glm::length(toEye);
        if (distance > 1e-4f)
        {
            // The near plane needs room in front of it, or stopping exactly at the surface still
            // shows what is on the other side.
            constexpr float kNearPlaneRoom = 0.10f;
            const glm::vec3 direction = toEye / distance;
            // Only the level: a creature close enough to be between the chest and the eye -- its head, its
            // arm, its hit boxes -- used to pull the eye down to the chest, which felt like being shoved
            // to the floor whenever one came near.
            const RayHit blocked = m_physics->RayCastStatic(from, direction, distance + kNearPlaneRoom);
            if (blocked)
            {
                m_view.eyePosition =
                    from + direction * std::max(blocked.distance - kNearPlaneRoom, 0.0f);
            }
        }
        // And kept a hand's width off every surface round it, not only the one in the way: an eye leaned along a wall, or
        // into the corner of a doorway, stood clear of the wall it was moving towards but grazed the one beside it, and the
        // corners of the picture's near plane reached through it -- half the screen showed the outside of the ship.
        constexpr float kClearance = 0.14f;
        const glm::vec3 right = m_view.Right();
        const glm::vec3 ahead = glm::normalize(glm::vec3(std::sin(m_view.yaw), 0.0f, -std::cos(m_view.yaw)));
        for (const glm::vec3& way : {right, -right, ahead, -ahead, glm::vec3(0.0f, 1.0f, 0.0f)})
        {
            const RayHit near = m_physics->RayCastStatic(m_view.eyePosition, way, kClearance);
            if (near)
            {
                m_view.eyePosition -= way * (kClearance - near.distance);
            }
        }
    }
}

void PlayerController::Teleport(const glm::vec3& footPosition)
{
    if (!m_initialized)
    {
        return;
    }
    m_character.SetPosition(footPosition);
    m_character.SetLinearVelocity(glm::vec3(0.0f));
    m_state.position = footPosition;
    m_prevPosition = footPosition;
    m_state.velocity = glm::vec3(0.0f);
    m_state.fallPeakSpeed = 0.0f;
    m_view.stepOffset = 0.0f;
    m_pendingStepOffset = 0.0f;
    m_pendingLandingImpact = 0.0f;
}

void PlayerController::Carry(const glm::vec3& delta)
{
    if (!m_initialized || m_attached)
    {
        return;
    }
    // Moved with what it stands on, and nothing else of it changed: its own going on as it was, over the top of this.
    m_state.position += delta;
    m_prevPosition += delta;
    m_character.SetPosition(m_state.position);
}

void PlayerController::RestoreState(const PlayerState& state)
{
    if (!m_initialized)
    {
        return;
    }
    m_state = state;
    m_character.SetPosition(state.position);
    m_character.SetLinearVelocity(state.velocity);
    ApplyConfigToCharacter();
    m_prevPosition = state.position;
}

void PlayerController::Attach(const glm::vec3& footPosition, float yaw)
{
    // Held already -- carried, moved every frame: only where it holds them moves, and the step carries them there, eased between steps
    // as walking is. (Teleported there every frame, nothing was eased: the eye jumped from step to step, back and forth against the
    // frames drawn between, the picture shaking while a giant held them.)
    // (Not which way they face, once held: that is where they look, turned to what has them by the game (UpdateGrabbedView) and fed
    // in with every step's input. Set here too, every step, the two took turns -- the view snapping between the way the creature faced
    // and the way they were looking, back and forth many times a second while held: you, 2026-11-17.)
    if (m_attached && m_initialized)
    {
        m_attachPosition = footPosition;
        (void)yaw;
        return;
    }
    Teleport(footPosition);
    m_attachPosition = footPosition;
    m_attached = true;
    m_state.yaw = yaw;
    m_state.velocity = glm::vec3(0.0f);
    // Stood up in it, out of whatever it was doing: swum into a locker, it went on swimming in there -- lying along the water, its
    // eye down at its feet -- and came out of it still swimming on dry floor.
    m_state.swimming = false;
    m_state.climbing = false;
    m_resurface = false;
    if (m_state.stance != PlayerStance::Standing && m_character.TryResize(m_config.standHeight, m_config.radius))
    {
        m_state.stance = PlayerStance::Standing;
        m_state.desiredStance = PlayerStance::Standing;
    }
}

void PlayerController::Detach(const glm::vec3& footPosition)
{
    m_attached = false;
    Teleport(footPosition);
}

void PlayerController::Respawn(const glm::vec3& footPosition)
{
    const float yaw = m_state.yaw;
    const float pitch = m_state.pitch;
    m_state = PlayerState{};
    m_state.yaw = yaw;
    m_state.pitch = pitch;
    // Respawning has to break any attachment, or a player killed inside a locker comes back still
    // pinned to it.
    m_attached = false;
    Teleport(footPosition);
    m_character.TryResize(m_config.standHeight, m_config.radius);
    m_state.stance = PlayerStance::Standing;
    m_view.landingDip = 0.0f;
    m_view.landingDipVelocity = 0.0f;
    PRED_LOG_INFO(Gameplay, "Player respawned");
}

void PlayerController::ApplyDamage(float amount, const char* cause)
{
    // A client predicts where it will be, not whether it is alive. Its own copy of this controller
    // applied fall damage, so a landing the host had run a little differently killed the player on
    // their own screen with nobody else told, and they then revived on their own clock as well.
    if (!m_decidesDamage || !m_state.alive || amount <= 0.0f)
    {
        return;
    }
    m_state.health -= amount;
    PRED_LOG_INFO(Gameplay, "Player took {:.0f} damage from {} ({:.0f} health left)", amount,
                  cause != nullptr ? cause : "unknown", std::max(0.0f, m_state.health));
    if (m_state.health <= 0.0f)
    {
        m_state.health = 0.0f;
        m_state.alive = false;
        PRED_LOG_INFO(Gameplay, "Player died: {}", cause != nullptr ? cause : "unknown");
    }
}

void PlayerController::Heal(float amount)
{
    if (!m_decidesDamage || !m_state.alive || amount <= 0.0f)
    {
        return;
    }
    m_state.health = std::min(m_state.health + amount, PlayerState::kMaxHealth);
    PRED_LOG_INFO(Gameplay, "Player healed {:.0f} ({:.0f} health)", amount, m_state.health);
}

void PlayerController::DebugDraw(class DebugDraw& draw) const
{
    if (!m_initialized)
    {
        return;
    }

    const float height = m_config.HeightForStance(m_state.stance);
    const float radius = m_config.radius;
    const glm::vec3 feet = m_state.position;
    const uint32_t color = m_state.grounded ? Color::kGreen : Color::kYellow;

    // Capsule as two rings and connecting lines: enough to read the shape without the cost of a
    // proper wireframe capsule.
    draw.Sphere(feet + glm::vec3(0.0f, radius, 0.0f), radius, color, 16);
    draw.Sphere(feet + glm::vec3(0.0f, height - radius, 0.0f), radius, color, 16);
    for (int i = 0; i < 4; ++i)
    {
        const float angle = glm::two_pi<float>() * static_cast<float>(i) / 4.0f;
        const glm::vec3 offset{std::sin(angle) * radius, 0.0f, std::cos(angle) * radius};
        draw.Line(feet + offset + glm::vec3(0.0f, radius, 0.0f),
                  feet + offset + glm::vec3(0.0f, height - radius, 0.0f), color);
    }

    // Ground normal and horizontal velocity.
    if (m_state.grounded)
    {
        draw.Line(feet, feet + m_state.groundNormal * 0.6f, Color::kCyan);
    }
    const glm::vec3 flatVelocity{m_state.velocity.x, 0.0f, m_state.velocity.z};
    if (glm::length(flatVelocity) > 0.05f)
    {
        const glm::vec3 origin = feet + glm::vec3(0.0f, 0.05f, 0.0f);
        draw.Line(origin, origin + flatVelocity * 0.25f, Color::kMagenta);
    }

    // Eye position, so the camera offsets are visible from outside.
    draw.Sphere(m_view.eyePosition, 0.045f, Color::kRed, 10);
}

} // namespace pred
