#include "Game/Player/SuitFit.h"

#include <cmath>
#include <cstdio>

namespace pred
{

namespace
{
struct Named
{
    const char* name;
    bool lessIsBetter;
};
constexpr Named kNamed[SuitFit::kStats] = {
    {"Speed", false},       {"Stamina", false}, {"Recovery", false}, {"Fall damage", true}, {"Footstep noise", true}, {"Seen still", true}, {"Seen moving", true},
    {"Creatures wary", false}, {"Damage", true},  {"Tears", true},     {"Cold", true},        {"Heat", true},           {"Radiation", true}, {"Air", false},
    {"Recoil", true},       {"Reloads", false}, {"Lamp cell", false}, {"View", false},       {"Light", false},         {"Through haze", false},
};
} // namespace

SuitFit& SuitFit::operator*=(const SuitFit& other)
{
    for (size_t i = 0; i < times.size(); ++i)
    {
        times[i] *= other.times[i];
    }
    return *this;
}

std::string SuitEffect::Text() const
{
    char text[48];
    std::snprintf(text, sizeof(text), "%s %+d%%", name, static_cast<int>(std::lround((times - 1.0f) * 100.0f)));
    return text;
}

bool SuitEffect::Good() const
{
    return kNamed[stat].lessIsBetter ? times < 1.0f : times > 1.0f;
}

std::vector<SuitEffect> EffectsOf(const SuitFit& fit)
{
    std::vector<SuitEffect> effects;
    const bool alike = std::abs(fit[SuitFit::Seen] - fit[SuitFit::SeenMoving]) < 0.005f;
    for (const bool good : {true, false})
    {
        for (int stat = 0; stat < SuitFit::kStats; ++stat)
        {
            // (Seen as far off moving as still: said once.)
            const bool once = alike && stat == SuitFit::SeenMoving;
            const char* name = alike && stat == SuitFit::Seen ? "Seen from" : kNamed[stat].name;
            const SuitEffect effect{static_cast<SuitFit::Stat>(stat), fit.times[static_cast<size_t>(stat)], name};
            if (!once && std::abs(effect.times - 1.0f) >= 0.0149f && effect.Good() == good)
            {
                effects.push_back(effect);
            }
        }
    }
    return effects;
}

} // namespace pred
