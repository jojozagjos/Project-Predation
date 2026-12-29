#pragma once

#include "Game/Player/SuitFit.h"

#include <glm/vec3.hpp>

namespace pred
{
// The suit's state against the world round its wearer
struct SuitConditions
{
    bool breathable = true; // the air outside can be breathed
    bool toxic = false;     // the air outside is poisonous
    bool sheltered = false; // indoors, in the shuttle or the ship
    bool soaked = false;    // in water under ice
    float cold = 0.0f;      // 0 to 1, how hard the cold pulls
    float heat = 0.0f;      // 0 to 1, how hard the heat pushes
    float radiation = 0.0f;
    bool storm = false;     // the cold is the storm's
    bool lava = false;      // the heat is the lava's
    bool jets = false;      // its jets are on
};

struct SuitState
{
    float air = 1.0f;    // the reserve, 0 to 1
    float breach = 0.0f; // how torn, 0 sealed to 1 badly
    float warmth = 0.0f;
    float dose = 0.0f;   // the radiation taken, 0 to 1
    bool bottled = false;
    bool saved = false;
};

struct SuitRatings
{
    bool worn = true;     // a suit at all
    float cold = 1.0f;    // how fast the cold gets in (insulation)
    float heat = 1.0f;    // and the heat
    float tears = 1.0f;   // how much a hit tears it (seals)
    float sealing = 1.0f; // and how fast it seals (seals)
    float dose = 1.0f;    // how much radiation gets through
    float hits = 1.0f;    // how much of a hit gets through (plating)
    float air = 1.0f;     // how long its air lasts (the pack)
    float burns = 1.0f;   // how much of what it is stood in
    bool bottle = false;  // an emergency bottle
    bool saves = false;   // a hit that would kill does not, once

    static SuitRatings For(int insulation, int seals, int plating, bool worn = true, const SuitFit& fit = {});
};

// What the suit's state does to its wearer this step
struct SuitHarm
{
    float perSecond = 0.0f;
    const char* cause = "";
};

namespace Suit
{
// A hit tears it, the harder the more
void Tear(SuitState& suit, float damage, const SuitRatings& ratings = {});
// How long until its tear has closed by itself, in seconds
float SealsIn(const SuitState& suit, const SuitRatings& ratings = {});
// One step of `seconds`
SuitHarm Step(SuitState& suit, const SuitConditions& out, float seconds, const SuitRatings& ratings = {});
// Back to as it was made (a new body)
inline void Reset(SuitState& suit) { suit = SuitState{}; }
// Whether harm for this reason is the suit giving out
bool IsExposure(const char* cause);
} // namespace Suit

} // namespace pred
