#pragma once

#include <cstdint>

namespace pred::PhysicsLayers
{
// Narrow-phase object layers, shared between PhysicsWorld and CharacterController
inline constexpr uint16_t kNonMoving = 0;
inline constexpr uint16_t kMoving = 1;
// Things lying about
inline constexpr uint16_t kDebris = 2;
// The pieces of a body gone limp
inline constexpr uint16_t kRagdoll = 3;
// Where a creature can be hit, moved with its limbs
inline constexpr uint16_t kHitbox = 4;
// The pieces of one too big to be walked through
inline constexpr uint16_t kCarcass = 5;
inline constexpr uint16_t kCount = 6;

// Broad-phase layers, one per object layer
inline constexpr uint8_t kBroadPhaseNonMoving = 0;
inline constexpr uint8_t kBroadPhaseMoving = 1;
inline constexpr uint8_t kBroadPhaseCount = 2;

} // namespace pred::PhysicsLayers
