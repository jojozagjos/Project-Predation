#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/Station.h"

#include <glm/vec2.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace pred
{
// The part of a station people can walk in, on the rooms' grid: the hubs nearest its dock, the ways between them and their modules
struct StationInside
{
    std::shared_ptr<FacilityLayout::Frame> frame;
    int width = 0;
    int depth = 0;
    // Where the corner of cell (0, 0) is in the station's own frame
    glm::vec2 corner{0.0f};
    // The pieces of the outside that stand round it, not seen from inside
    std::vector<int> round;

    static StationInside Of(const StationPlan& plan, uint32_t seed);
    // Only so many ways out from the dock's hub, narrow and on one floor: what is left of one come down
    static StationInside Part(const StationPlan& plan, uint32_t seed, int ways);

private:
    static StationInside Lay(const StationPlan& plan, uint32_t seed, int ways);
};
} // namespace pred
