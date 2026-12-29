#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

namespace pred
{
// What lines the halls and the rooms of a place in space (FacilityLayout::Outside::hull): its frames, its panels and its thick doorways
namespace StationHalls
{
// Before anything is hung on the walls, how far out from one a doorway's surround stands
inline constexpr float kSurround = 0.3f;

void Draw(const FacilityLayout& layout, FacilityMap::Blueprint& out);
} // namespace StationHalls
} // namespace pred
