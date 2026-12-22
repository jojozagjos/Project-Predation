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
// A small integer hash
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
    state.side = std::min(definition.sideRounds, state.reserve);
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

    // Uniform over the disc
    const float radius = std::sqrt(UnitFloat(sequence * 2u + 1u)) * glm::radians(coneDegrees);
    const float angle = UnitFloat(sequence * 2u + 2u) * glm::two_pi<float>();

    // Any axis not parallel to the shot will do to build the cone's frame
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
    state.kickPitch = 0.0f;
    state.kickYaw = 0.0f;

    if (!state.HasWeapon())
    {
        state.aim = SmoothTowards(state.aim, 0.0f, 12.0f, dt);
        return;
    }

    const float aimStep = dt / std::max(definition.aimSeconds, 0.01f);
    const float aimTarget = input.aim && !state.IsReloading() ? 1.0f : 0.0f;
    // Stepped towards the target and stopped there
    state.aim = aimTarget > state.aim ? std::min(state.aim + aimStep, aimTarget)
                                     : std::max(state.aim - aimStep, aimTarget);

    state.fireCooldown = std::max(state.fireCooldown - dt, 0.0f);
    state.bloom = std::max(state.bloom - definition.spreadRecover * dt, 0.0f);

    bool mayFire = true;

    if (state.IsReloading())
    {
        state.reloadRemaining -= dt * input.hands;
        if (state.reloadRemaining <= 0.0f)
        {
            state.reloadRemaining = 0.0f;
            const int wanted = definition.loadSingly ? std::min(1, definition.magazineSize - state.rounds) : definition.magazineSize - state.rounds;
            const int taken = std::min(wanted, state.reserve);
            state.rounds += taken;
            state.reserve -= taken;
            state.side = std::min(std::max(state.side - taken, 0), state.reserve);
            // The next round, unless full or wanted to shoot
            if (definition.loadSingly && state.rounds < definition.magazineSize && state.reserve > 0 && !input.trigger)
            {
                state.reloadFromEmpty = false;
                state.reloadTotal = std::max(definition.reloadSeconds, 0.01f);
                state.reloadRemaining = state.reloadTotal;
            }
            else if (definition.loadSingly)
            {
                // Rolled back the right way up before it fires
                state.fireCooldown = std::max(state.fireCooldown, 0.2f);
            }
        }
        mayFire = false;
    }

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

    // One round per tick at most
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
        // The pellets round where the shot went
        const glm::vec3 centre = event.direction;
        for (int pellet = 0; pellet < definition.pellets; ++pellet)
        {
            if (definition.pellets > 1)
            {
                event.direction = DeviateShot(centre, definition.pelletSpread, 0x9E37u + state.shotCount * 17u + static_cast<uint32_t>(pellet));
            }
            event.pellet = pellet > 0;
            events.push_back(event);
        }

        --state.rounds;
        ++state.shotCount;
        state.fireCooldown = interval;
        state.bloom = std::min(state.bloom + definition.spreadPerShot, definition.spreadMax);

        const float side = (state.shotCount % 2u) == 0u ? 1.0f : -1.0f;
        state.recoilPitch += definition.recoilPitch * input.kick * (1.0f - state.aim * 0.35f);
        state.recoilYaw += definition.recoilYaw * input.kick * side * (1.0f - state.aim * 0.35f);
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

    // Part of what is owed is handed to the view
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
