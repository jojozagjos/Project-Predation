#pragma once

#include "Engine/Render/Material.h"
#include "Game/Player/PlayerTypes.h"
#include "Game/World/LevelLights.h"
#include "Game/World/SitePlan.h"
#include "Game/World/WorldObjects.h"

#include <glm/vec3.hpp>

#include <vector>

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

// A headframe's winder house: its inside, and what is in it to be lit or found
struct House
{
    glm::vec3 low{0.0f};
    glm::vec3 high{0.0f};
    std::vector<glm::vec3> lamps;
    LightMood mood = LightMood::Steady;
    std::vector<WorldObjects::PlacedItem> items;
    std::vector<WorldObjects::PlacedThing> crates;
    // Ladders on it to climb
    std::vector<Ladder> ladders;
};
// How far behind its headframe it stands
float HouseBack(const glm::vec3& size);

// One of them
void Build(const SitePlan::Block& block, const glm::vec3& foot, MapBuilder& builder, const Materials& made, uint32_t seed, House* house = nullptr);

} // namespace SiteStructures

} // namespace pred
