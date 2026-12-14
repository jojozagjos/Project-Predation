#pragma once

#include "Game/World/SitePlan.h"

namespace pred::Difficulty
{

// A landing area's hazard class, 1 to 5: what the Company puts on a contract, and all it says. Not what lives there, nor how far out it
// is, nor why (you, 2026-12-14: the reasons given with it told the crew too much -- what is down there is for them to find out).
struct Inputs
{
    SitePlan::SiteKind kind = SitePlan::SiteKind::Facility;
    bool work = true;        // a contract's, or a lead's: work to do there
    bool charted = true;     // a plan of it on file
    float signs = 0.0f;      // how plain what lives there is, and how strong: further from home, more
    float weather = 0.0f;    // 0 still to 1 the worst there is
    bool air = true;
    float temperature = 15.0f;
    bool night = false;
};

inline constexpr int kWorst = 5;
int Rate(const Inputs& inputs);

} // namespace pred::Difficulty
