#pragma once

#include "Game/World/OutpostProps.h"
#include "Game/World/SitePlan.h"

#include <cstdint>
#include <vector>

namespace pred
{

// What is kept against a site's buildings outside, by what the place is: pallets, drums, gas, tools
namespace SiteStanding
{
// Each on the flat (y 0), in the world, turned in degrees
std::vector<Outpost::Standing> About(const SitePlan& plan, uint32_t seed);
} // namespace SiteStanding

} // namespace pred
