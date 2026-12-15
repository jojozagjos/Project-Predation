#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

namespace pred
{
// What runs through a building to keep it going, drawn
namespace FacilityServices
{
void Fit(const FacilityLayout& layout, FacilityMap::Blueprint& out);

} // namespace FacilityServices

} // namespace pred
