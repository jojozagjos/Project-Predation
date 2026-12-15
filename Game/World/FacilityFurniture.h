#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

namespace pred
{
// A building's rooms furnished as what each is for (FacilityLayout::fittings)
namespace FacilityFurniture
{
void Furnish(const FacilityLayout& layout, FacilityMap::Blueprint& out);

} // namespace FacilityFurniture

} // namespace pred
