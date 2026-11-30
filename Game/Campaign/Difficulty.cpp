#include "Game/Campaign/Difficulty.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pred::Difficulty
{

Read Rate(const Inputs& inputs)
{
    // Each thing adds to the score, and says why; the rating is the score rounded, one to five.
    std::vector<std::pair<float, std::string>> parts;
    // Said as a crew would put it, not as scores (you, 2026-11-24; PROGRESSION_PLAN Q4, FIX 757): the work, what lives there as far
    // as the sensors can tell, the ground and its weather, how far out.
    // (No work there: nothing but looking round it -- the place itself is all that makes it hard.)
    if (!inputs.work)
    {
        parts.push_back({0.2f, "No contract: a look round only"});
    }
    else switch (inputs.kind)
    {
    case SitePlan::SiteKind::Survey: parts.push_back({0.6f, "The work: readings out in the open"}); break;
    case SitePlan::SiteKind::Signal: parts.push_back({1.0f, "The work: a transmitter to find and shut down"}); break;
    case SitePlan::SiteKind::Station: parts.push_back({1.8f, "The work: a station's power and air to get running"}); break;
    case SitePlan::SiteKind::Wreck: parts.push_back({1.6f, "The work: a wreck to search, on bad ground"}); break;
    case SitePlan::SiteKind::Facility: parts.push_back({1.4f, "The work: data to bring out from inside"}); break;
    }
    if (!inputs.charted)
    {
        parts.push_back({0.5f, "Uncharted: no plan of the place"});
    }
    // What lives there: only as plainly as the sensors can say -- never everything.
    if (!inputs.threatKnown)
    {
        parts.push_back({0.4f, "What lives there: unknown -- the sensors cannot read it"});
    }
    else if (inputs.signs >= 0.65f)
    {
        parts.push_back({1.6f, "What lives there: plain signs, all over"});
    }
    else if (inputs.signs >= 0.35f)
    {
        parts.push_back({0.8f, "What lives there: signs of something, scattered"});
    }
    else
    {
        parts.push_back({0.0f, "What lives there: little sign of anything"});
    }
    // Further from home, whatever lives there is bigger and harder to kill (SiteFauna; you, 2026-11-15).
    if (inputs.farOut >= 0.6f)
    {
        parts.push_back({0.6f, "Deep out: what lives this far out is bigger and stronger"});
    }
    else if (inputs.farOut >= 0.35f)
    {
        parts.push_back({0.3f, "On the frontier: tougher things live here"});
    }
    else
    {
        parts.push_back({0.0f, "Close to home"});
    }
    if (inputs.weather >= 0.7f)
    {
        parts.push_back({0.9f, "Storm season: the worst of its weather"});
    }
    else if (inputs.weather >= 0.35f)
    {
        parts.push_back({0.4f, "Rough weather"});
    }
    if (!inputs.air)
    {
        parts.push_back({0.5f, "No air: suits sealed throughout"});
    }
    if (inputs.temperature <= -60.0f || inputs.temperature >= 60.0f)
    {
        parts.push_back({0.4f, inputs.temperature < 0.0f ? "Bitter cold" : "Fierce heat"});
    }
    if (inputs.night)
    {
        parts.push_back({0.3f, "Dark there now"});
    }

    float score = 0.0f;
    for (const auto& part : parts)
    {
        score += part.first;
    }
    Read read;
    read.rating = std::clamp(static_cast<int>(std::lround(score)), 1, 5);
    // (Words a crew would use, not a score -- you, 2026-11-24: in-world, not 1/5; FIX 754.)
    static const char* const kWords[] = {"ROUTINE", "GUARDED", "HAZARDOUS", "DANGEROUS", "LETHAL"};
    read.word = kWords[read.rating - 1];
    // Worst first, the kind of work last (it is always there).
    std::stable_sort(parts.begin() + 1, parts.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 1; i < parts.size(); ++i)
    {
        read.why.push_back(parts[i].second);
    }
    read.why.push_back(parts.front().second);
    return read;
}

std::string Line(const Read& read)
{
    return read.word;
}

} // namespace pred::Difficulty
