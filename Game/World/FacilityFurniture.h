#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

namespace pred
{
// A building's rooms furnished as what each is for (FacilityLayout::fittings)
namespace FacilityFurniture
{
// `doors`: the cubicles' and the showers', to be hung once the building's own are
// Whether that one of its fittings is a drum giving off radiation, marked as one
bool HotDrum(const FacilityLayout& layout, size_t fitting);
void Furnish(const FacilityLayout& layout, FacilityMap::Blueprint& out, std::vector<WorldObjects::PlacedDoor>& doors);

} // namespace FacilityFurniture

} // namespace pred
