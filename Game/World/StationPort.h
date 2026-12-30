#pragma once

#include "Game/World/Outpost.h"
#include "Game/World/Station.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>

namespace pred
{
// A station people work at: a hangar the ship stands in, with a gate at each end, a building round a concourse off its port side,
// and the rest of the station behind that. All of it in the ship's frame
namespace StationPort
{
// The hangar: across, and from its bow end to its stern end
inline constexpr float kFront = 31.0f;
inline constexpr float kBack = -41.0f;
inline constexpr float kBow = -46.0f;
inline constexpr float kStern = 60.0f;
inline constexpr float kHigh = 24.0f;
// Its mouths, about x 0
inline constexpr float kMouth = 44.0f;
inline constexpr float kMouthHigh = 19.0f;
// Along it, where the building's door is
inline constexpr float kDoor = -7.0f;

void Plan(uint32_t seed, const OutpostStyle& style, Outpost::Layout& out);
// The station it is part of
StationPlan Round(uint32_t seed, const Outpost::Layout& layout);
// In the hangar or the building, where the hull round them is not seen
bool Inside(const Outpost::Layout& layout, const glm::vec3& at);
// Where somebody stands in the hangar, and the way they face
glm::vec3 Spawn(int player);
float SpawnYaw();

} // namespace StationPort
} // namespace pred
