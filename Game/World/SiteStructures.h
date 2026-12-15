#pragma once

#include "Engine/Render/Material.h"
#include "Game/World/SitePlan.h"

#include <glm/vec3.hpp>

namespace pred
{
class MapBuilder;

// What stands round a site's buildings by what the place is (SitePlan::FacilityType), drawn and felt
namespace SiteStructures
{
struct Materials
{
    const Material& concrete;
    const Material& steel;
    const Material& paint;   // painted steel
    const Material& hazard;  // yellow, painted
    const Material& pipe;
    const Material& rock;
    const Material& dark;    // panels, openings
    const Material& glow;    // a flame
};

// Whether a block is one of these
bool Is(SitePlan::BlockKind kind);

// One of them
void Build(const SitePlan::Block& block, const glm::vec3& foot, MapBuilder& builder, const Materials& made);

} // namespace SiteStructures

} // namespace pred
