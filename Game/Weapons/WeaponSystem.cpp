#include "Game/Weapons/WeaponSystem.h"

#include "Engine/Animation/IK.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace WeaponSim
{
namespace
{

// A small integer hash. Wanted rather than a random number generator because the same shot has to
// deviate the same way on every machine that simulates it, and a generator carries state that would
// have to be replicated and kept in step.
uint32_t Hash(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value;
}

float UnitFloat(uint32_t value)
{
    return static_cast<float>(Hash(value) & 0xffffffu) / static_cast<float>(0x1000000u);
}

} // namespace

void Equip(const WeaponDefinition& definition, WeaponState& state)
{
    state.weapon = definition.id;
    state.rounds = definition.magazineSize;
    state.reserve = definition.reserveOnPickup;
    state.fireCooldown = 0.0f;
    state.reloadRemaining = 0.0f;
    state.burstRemaining = 0;
    state.bloom = 0.0f;
}

float CurrentSpread(const WeaponDefinition& definition, const WeaponState& state)
{
    const float base = definition.spreadHip + (definition.spreadAim - definition.spreadHip) * state.aim;
    return std::min(base + state.bloom, definition.spreadMax);
}

glm::vec3 DeviateShot(const glm::vec3& direction, float coneDegrees, uint32_t sequence)
{
    const float length = glm::length(direction);
    if (length < 1e-6f || coneDegrees <= 0.0f)
    {
        return length > 1e-6f ? direction / length : glm::vec3(0.0f, 0.0f, -1.0f);
    }
    const glm::vec3 forward = direction / length;

    // Uniform over the disc rather than over the radius, so shots do not cluster at the centre more
    // than they should.
    const float radius = std::sqrt(UnitFloat(sequence * 2u + 1u)) * glm::radians(coneDegrees);
    const float angle = UnitFloat(sequence * 2u + 2u) * glm::two_pi<float>();

    // Any axis not parallel to the shot will do to build the cone's frame.
    const glm::vec3 reference =
        std::abs(forward.y) > 0.95f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 right = glm::normalize(glm::cross(forward, reference));
    const glm::vec3 up = glm::cross(right, forward);

    const glm::vec3 offset = (right * std::cos(angle) + up * std::sin(angle)) * std::tan(radius);
    return glm::normalize(forward + offset);
}

void Step(const WeaponDefinition& definition, const WeaponInput& input, WeaponState& state,
          const glm::vec3& muzzle, const glm::vec3& aimDirection, float dt,
          std::vector<FireEvent>& events)
{
    // This tick's contribution to the view, cleared before anything can leave early.
    //
    // It is an output, written at the bottom, and the caller adds it to the player's aim every tick.
    // Left over from a previous tick it is not stale data, it is a camera that climbs on its own --
    // so it is zeroed here, where nothing can get past it, rather than trusted to be overwritten.
    state.kickPitch = 0.0f;
    state.kickYaw = 0.0f;

    if (!state.HasWeapon())
    {
        state.aim = SmoothTowards(state.aim, 0.0f, 12.0f, dt);
        return;
    }

    // Sights come up and down on their own timer, so aiming is a commitment rather than a toggle.
    const float aimStep = dt / std::max(definition.aimSeconds, 0.01f);
    const float aimTarget = input.aim && !state.IsReloading() ? 1.0f : 0.0f;
    // Stepped towards the target and stopped there. Clamping to [0, 1] instead let a fully raised
    // weapon overshoot, reverse, and jitter a step below the target every other tick.
    state.aim = aimTarget > state.aim ? std::min(state.aim + aimStep, aimTarget)
                                     : std::max(state.aim - aimStep, aimTarget);

    state.fireCooldown = std::max(state.fireCooldown - dt, 0.0f);
    state.bloom = std::max(state.bloom - definition.spreadRecover * dt, 0.0f);

    // Reloading and firing are exclusive, but neither may leave this function early.
    //
    // They both used to `return` here, and the recoil is settled at the bottom -- so on any tick
    // spent reloading, `kickPitch` kept whatever it had been on the last tick that ran to the end.
    // The game adds that to the player's aim every tick, so holding the trigger until the magazine
    // ran dry started an automatic reload and the camera then climbed at a constant rate for the
    // whole of it, with nothing being fired. "The camera recoil keeps going up even though I've used
    // all my bullets and I'm not shooting" is exactly that, and it is a general hazard rather than a
    // slip: a per-tick output written at the end of a function must be cleared at the start of it
    // and must not be skippable.
    bool mayFire = true;

    if (state.IsReloading())
    {
        state.reloadRemaining -= dt * input.hands;
        if (state.reloadRemaining <= 0.0f)
        {
            state.reloadRemaining = 0.0f;
            const int wanted = definition.magazineSize - state.rounds;
            const int taken = std::min(wanted, state.reserve);
            state.rounds += taken;
            state.reserve -= taken;
        }
        mayFire = false;
    }

    // Reload on request, and also the moment the magazine runs dry with the trigger held, because
    // hunting for the key while something is coming at you is not the kind of difficulty we want.
    const bool wantReload = input.reload || (input.trigger && state.rounds <= 0);
    if (mayFire && wantReload && state.reserve > 0 && state.rounds < definition.magazineSize)
    {
        state.reloadFromEmpty = state.rounds <= 0;
        state.reloadTotal = std::max(definition.ReloadSecondsFrom(state.reloadFromEmpty), 0.01f);
        state.reloadRemaining = state.reloadTotal;
        state.burstRemaining = 0;
        mayFire = false;
    }

    const bool pulled = mayFire && input.trigger && !state.triggerWasDown;
    if (pulled && definition.mode == FireMode::Burst)
    {
        state.burstRemaining = definition.burstCount;
    }

    bool wantsToFire = false;
    switch (definition.mode)
    {
    case FireMode::Auto:
        wantsToFire = input.trigger;
        break;
    case FireMode::Burst:
        wantsToFire = state.burstRemaining > 0;
        break;
    case FireMode::Single:
    default:
        wantsToFire = pulled;
        break;
    }

    // One round per tick at most. At sixty ticks a second that caps the rate at 3600 rounds per
    // minute, which is far above anything this game will carry.
    if (mayFire && wantsToFire && state.CanFire())
    {
        const float interval = 60.0f / std::max(definition.roundsPerMinute, 1.0f);

        FireEvent event;
        event.sequence = state.shotCount;
        event.weapon = state.weapon;
        event.origin = muzzle;
        event.direction = DeviateShot(aimDirection, CurrentSpread(definition, state), state.shotCount);
        event.damage = definition.damage;
        event.range = definition.range;
        events.push_back(event);

        --state.rounds;
        ++state.shotCount;
        state.fireCooldown = interval;
        state.bloom = std::min(state.bloom + definition.spreadPerShot, definition.spreadMax);

        // Alternating sideways kick, so a long burst wanders rather than climbing in a straight
        // line. Derived from the shot count, so it is the same everywhere.
        const float side = (state.shotCount % 2u) == 0u ? 1.0f : -1.0f;
        state.recoilPitch += definition.recoilPitch * input.kick * (1.0f - state.aim * 0.35f);
        state.recoilYaw += definition.recoilYaw * input.kick * side * (1.0f - state.aim * 0.35f);
        // And the shove, as a kick to the spring's velocity rather than to its position: a hit, not
        // a displacement. Sighted it is halved -- a shouldered weapon is braced against a shoulder.
        // Scaled so that `shakeAmount` is the peak of the shove in degrees, which is a number
        // somebody can reason about. A spring struck with velocity v peaks at about v divided by its
        // damped frequency, so the velocity to ask for is the peak times that frequency.
        const float damped =
            std::sqrt(std::max(definition.shakeStiffness -
                                   definition.shakeDamping * definition.shakeDamping * 0.25f,
                               1.0f));
        const float shove = definition.shakeAmount * (1.0f - state.aim * 0.5f) * damped;
        state.shakeVelocityPitch += shove;
        state.shakeVelocityYaw += shove * side * 0.4f;

        if (state.burstRemaining > 0)
        {
            --state.burstRemaining;
        }
    }

    // And part of what is owed is handed to the view, after this tick's round has been added to the
    // debt rather than before, so a trigger pull answers on the tick it happens.
    //
    // Nothing is taken back. What the view is given, it keeps: that is what makes this something to
    // fight rather than something to watch. The instalments are what make it a shove rather than a
    // cut -- most of a round's kick arrives inside a tenth of a second, and none of it in one frame.
    // The shove settles, as a spring. Integrated semi-implicitly -- velocity first, then position --
    // because the explicit order gains energy at these stiffnesses and a camera that slowly winds
    // itself up is the one failure here nobody would guess at.
    {
        const float k = std::max(definition.shakeStiffness, 1.0f);
        const float c = std::max(definition.shakeDamping, 0.0f);
        state.shakeVelocityPitch += (-k * state.shakePitch - c * state.shakeVelocityPitch) * dt;
        state.shakeVelocityYaw += (-k * state.shakeYaw - c * state.shakeVelocityYaw) * dt;
        state.shakePitch += state.shakeVelocityPitch * dt;
        state.shakeYaw += state.shakeVelocityYaw * dt;
    }

    const float paid = 1.0f - std::exp(-std::max(definition.recoilRise, 1.0f) * dt);
    state.kickPitch = state.recoilPitch * paid;
    state.kickYaw = state.recoilYaw * paid;
    state.recoilPitch -= state.kickPitch;
    state.recoilYaw -= state.kickYaw;

    state.triggerWasDown = input.trigger;
}

} // namespace WeaponSim
} // namespace pred
