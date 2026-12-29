#include "Game/Campaign/Difficulty.h"

#include <algorithm>
#include <cmath>

namespace pred::Difficulty
{
int Rate(const Inputs& inputs)
{
    float score = 0.2f;
    if (inputs.work)
    {
        switch (inputs.kind)
        {
        case SitePlan::SiteKind::Survey: score = 0.6f; break;
        case SitePlan::SiteKind::Signal: score = 1.0f; break;
        case SitePlan::SiteKind::Facility: score = 1.4f; break;
        case SitePlan::SiteKind::Wreck: score = 1.6f; break;
        case SitePlan::SiteKind::Station: score = 1.8f; break;
        case SitePlan::SiteKind::Drifter: score = 1.0f; break;
        case SitePlan::SiteKind::Hulk: score = 1.7f; break;
        case SitePlan::SiteKind::Freighter: score = 1.9f; break;
        }
    }
    score += inputs.charted ? 0.0f : 0.5f;
    // What lives there, the most of it
    score += inputs.signs >= 0.65f ? 1.6f : inputs.signs >= 0.35f ? 0.8f : 0.0f;
    score += inputs.signs >= 0.6f ? 0.6f : inputs.signs >= 0.35f ? 0.3f : 0.0f;
    score += inputs.weather >= 0.7f ? 0.9f : inputs.weather >= 0.35f ? 0.4f : 0.0f;
    score += inputs.air ? 0.0f : 0.5f;
    score += inputs.temperature <= -60.0f || inputs.temperature >= 60.0f ? 0.4f : 0.0f;
    score += inputs.night ? 0.3f : 0.0f;
    return std::clamp(static_cast<int>(std::lround(score)), 1, kWorst);
}

} // namespace pred::Difficulty
