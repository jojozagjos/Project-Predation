#pragma once

#include "Game/Weapons/WeaponTypes.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// The firing simulation
namespace WeaponSim
{
// Advances one tick
void Step(const WeaponDefinition& definition, const WeaponInput& input, WeaponState& state,
          const glm::vec3& muzzle, const glm::vec3& aimDirection, float dt,
          std::vector<FireEvent>& events);

void Equip(const WeaponDefinition& definition, WeaponState& state);

// Where a round actually goes
glm::vec3 DeviateShot(const glm::vec3& direction, float coneDegrees, uint32_t sequence);

// Total cone half-angle right now, in degrees
float CurrentSpread(const WeaponDefinition& definition, const WeaponState& state);

} // namespace WeaponSim

} // namespace pred
