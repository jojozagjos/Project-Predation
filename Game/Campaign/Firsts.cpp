#include "Game/Campaign/Firsts.h"

#include <algorithm>

namespace pred::Firsts
{

const First* Find(const std::string& key)
{
    const auto found = std::find_if(kAll.begin(), kAll.end(), [&](const First& first) { return key == first.key; });
    return found != kAll.end() ? &*found : nullptr;
}

bool Reach(CampaignState& campaign, const std::string& key)
{
    if (Find(key) == nullptr || campaign.HasFirst(key))
    {
        return false;
    }
    campaign.firsts.push_back(key);
    return true;
}

bool PaintOpen(const CampaignState& campaign, int paint)
{
    const auto given = std::find_if(kAll.begin(), kAll.end(), [&](const First& first) { return first.paint == paint; });
    return paint >= 0 && (given == kAll.end() || campaign.HasFirst(given->key));
}

} // namespace pred::Firsts
