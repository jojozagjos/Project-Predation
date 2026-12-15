#pragma once

#include "Game/World/SitePlan.h"

namespace pred::Difficulty
{
// A landing area's hazard class, 1 to 5
struct Inputs
{
    SitePlan::SiteKind kind = SitePlan::SiteKind::Facility;
    bool work = true;        // a contract's, or a lead's
    bool charted = true;     // a plan of it on file
    float signs = 0.0f;      // how plain what lives there is, and how strong
    float weather = 0.0f;
    bool air = true;
    float temperature = 15.0f;
    bool night = false;
};

inline constexpr int kWorst = 5;
int Rate(const Inputs& inputs);

} // namespace pred::Difficulty
