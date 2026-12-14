#include "Game/Player/Suit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pred
{

SuitRatings SuitRatings::For(int insulation, int seals, int plating, bool worn, const SuitFit& fit)
{
    // Each tier less than the last: a suit gets better, never proof.
    constexpr float kChill[] = {1.0f, 0.75f, 0.55f, 0.4f};
    constexpr float kTears[] = {1.0f, 0.75f, 0.55f, 0.4f};
    constexpr float kSeals[] = {1.0f, 1.35f, 1.7f, 2.2f};
    constexpr float kShield[] = {1.0f, 0.92f, 0.84f, 0.76f};
    constexpr float kHits[] = {1.0f, 0.94f, 0.88f, 0.82f};
    const auto tier = [](int value) { return static_cast<size_t>(std::clamp(value, 0, 3)); };
    SuitRatings ratings;
    ratings.worn = worn;
    if (!worn)
    {
        return ratings;
    }
    ratings.cold = kChill[tier(insulation)] * fit[SuitFit::Cold];
    ratings.heat = kChill[tier(insulation)] * fit[SuitFit::Heat];
    ratings.air = fit[SuitFit::Air];
    ratings.tears = kTears[tier(seals)] * fit[SuitFit::Tears];
    ratings.sealing = kSeals[tier(seals)];
    ratings.dose = kShield[tier(insulation)] * kShield[tier(seals)] * fit[SuitFit::Radiation];
    ratings.hits = kHits[tier(plating)] * fit[SuitFit::Hits];
    ratings.burns = insulation >= 3 ? 0.5f : 1.0f;
    ratings.bottle = seals >= 3;
    ratings.saves = plating >= 3;
    return ratings;
}

namespace Suit
{

namespace
{
// A hit's share of a tear: a hard one (a quarter of the body's health) tears it a third.
constexpr float kTearPerDamage = 0.013f;
// It seals itself: a third of a tear in ten seconds or so.
constexpr float kSealing = 0.03f;
// Through a tear, out of air where it cannot be breathed: a third of a tear empties it in about forty seconds.
constexpr float kLeak = 0.075f;
// With no suit, what is held in the lungs.
constexpr float kHeld = 1.0f / 25.0f;
// And the recycler fills it again, from empty in twenty seconds.
constexpr float kRefill = 0.05f;
// How fast the warmth goes where the conditions push it: two minutes and more to the worst of it. In work clothes, ten times that.
constexpr float kWarmthRate = 1.0f / 140.0f;
constexpr float kBareChill = 10.0f;
// The dose: a full storm gives the lot in about two minutes outside, a tenth of that sheltered; it fades over minutes.
constexpr float kDoseRate = 1.0f / 120.0f;
constexpr float kDoseFade = 1.0f / 400.0f;

float Towards(float value, float to, float rate, float seconds)
{
    const float step = rate * seconds;
    return to > value ? std::min(value + step, to) : std::max(value - step, to);
}
} // namespace

bool IsExposure(const char* cause)
{
    if (cause == nullptr)
    {
        return false;
    }
    for (const char* why : {"no air", "toxic air", "cold", "heat", "radiation"})
    {
        if (std::strcmp(cause, why) == 0)
        {
            return true;
        }
    }
    return false;
}

void Tear(SuitState& suit, float damage, const SuitRatings& ratings)
{
    suit.breach = std::clamp(suit.breach + std::max(damage, 0.0f) * kTearPerDamage * ratings.tears, 0.0f, 1.0f);
}

SuitHarm Step(SuitState& suit, const SuitConditions& out, float seconds, const SuitRatings& ratings)
{
    SuitHarm harm;
    const auto worst = [&](float perSecond, const char* cause)
    {
        if (perSecond > harm.perSecond)
        {
            harm.perSecond = perSecond;
            harm.cause = cause;
        }
    };

    // The tear seals; and only matters where the air outside cannot be breathed and nothing round it is pressurised.
    suit.breach = ratings.worn ? std::max(suit.breach - kSealing * ratings.sealing * seconds, 0.0f) : 0.0f;
    const bool exposed = !out.breathable && !out.sheltered;
    const float leaking = ratings.worn ? suit.breach * kLeak / ratings.air : kHeld;
    if (exposed && leaking > 0.0f)
    {
        suit.air = std::max(suit.air - leaking * seconds, 0.0f);
        if (suit.air <= 0.0f && ratings.bottle && !suit.bottled)
        {
            suit.bottled = true;
            suit.air = 0.5f;
        }
        if (out.toxic)
        {
            worst(4.0f * (ratings.worn ? suit.breach : 1.0f), "toxic air");
        }
    }
    else
    {
        suit.air = std::min(suit.air + kRefill * seconds, 1.0f);
    }
    if (exposed && suit.air <= 0.0f)
    {
        worst(7.0f, "no air");
    }

    // Warm or cool as it should be unless the conditions beat it; sheltered, back to as it should be.
    const float pushed = out.sheltered ? 0.0f : std::clamp(out.heat - out.cold, -1.0f, 1.0f);
    const bool away = std::abs(pushed) > std::abs(suit.warmth);
    const float rate = kWarmthRate * (out.sheltered ? 6.0f : away ? !ratings.worn ? kBareChill : pushed < 0.0f ? ratings.cold : ratings.heat : 2.0f);
    suit.warmth = Towards(suit.warmth, pushed, rate, seconds);
    if (std::abs(suit.warmth) > 0.8f)
    {
        worst((std::abs(suit.warmth) - 0.8f) * 25.0f, suit.warmth < 0.0f ? "cold" : "heat");
    }

    // The dose: building while out in it (a tenth as fast under cover), fading the rest of the time.
    const float taking = out.radiation * (out.sheltered ? 0.1f : 1.0f) * (ratings.worn ? ratings.dose : 1.5f);
    suit.dose = std::clamp(suit.dose + (taking * kDoseRate - kDoseFade) * seconds, 0.0f, 1.0f);
    if (suit.dose > 0.6f)
    {
        worst((suit.dose - 0.6f) * 12.0f, "radiation");
    }
    return harm;
}

} // namespace Suit

} // namespace pred
