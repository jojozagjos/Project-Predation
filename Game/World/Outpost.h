#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/OutpostStyle.h"
#include "Game/World/SitePlan.h"

#include <glm/vec3.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pred
{
namespace Outpost
{
inline constexpr size_t kMaxLamps = 160;

// Where the stands the crew does business at are
enum class Stand
{
    Workshop,
    Stores,
    Shipyard
};
struct StandPlace
{
    glm::vec3 foot{0.0f};
    float yaw = 0.0f;
};
using StandPlaces = std::array<StandPlace, 3>;

struct Layout
{
    ModelAsset solid;
    ModelAsset dressing; // only looked at
    std::vector<KestrelStation::Lamp> lamps;
    // What the signs say
    std::vector<KestrelStation::Sign> signs;
    // Red lights high on what is tall, which flash (ShipMap)
    std::vector<glm::vec3> beacons;
    // How far the outpost reaches
    glm::vec4 slab{0.0f};
    std::vector<glm::vec4> levelled;
    // The road in from the land and what stands out on the land round it, in the ship's frame
    std::vector<SitePlan::Road> roads;
    std::vector<SitePlan::Outlying> outlying;
    struct Roof
    {
        glm::vec4 rect{0.0f};
        float top = 0.0f;
    };
    std::vector<Roof> roofs;
    // Smoke and steam rising from it (in the ship's frame)
    std::vector<glm::vec4> plumes;
    glm::vec3 windsock{0.0f};
    // Its buildings to be gone into (OutpostInteriors)
    struct Building
    {
        FacilityLayout layout;
        glm::vec4 box{0.0f};
        float floor = 0.0f;
        float roof = 0.0f;
    };
    std::vector<Building> buildings;
    // By Stand, in the ship's frame
    StandPlaces stands;
};

Layout Generate(uint32_t seed, const glm::vec3& ground, const glm::vec3& rock, const OutpostStyle& style = OutpostStyle{});
// Kestrel Station's own buildings to go into, and its stands: nothing else of its layout
Layout Kestrel();

} // namespace Outpost

} // namespace pred
