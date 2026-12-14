#pragma once

#include "Game/Player/SuitFit.h"

#include <glm/vec3.hpp>

namespace pred
{

// The suit's state against the world round its wearer (Phase 9): how much air is left in it, how torn it is, how warm it is inside and
// how much radiation has got through. Made never to be a chore -- it recycles its own air, it seals its own tears, it keeps its wearer
// warm or cool -- and only a danger where something has beaten it: torn where the air outside cannot be breathed (or under water), out
// in a blizzard or by lava too long, out in a radiation storm. Shelter -- a building, the shuttle, the ship -- puts it right.
//
// The same on every machine for the same conditions: the host steps everybody's for the harm it does, each machine its own player's for
// what the visor shows.
struct SuitConditions
{
    bool breathable = true; // the air outside can be breathed
    bool toxic = false;     // the air outside is poisonous: worse through a tear
    bool sheltered = false; // indoors, in the shuttle or the ship: pressurised, warm, shielded
    float cold = 0.0f;      // 0 to 1, how hard the cold pulls (a frozen world, a blizzard)
    float heat = 0.0f;      // 0 to 1, how hard the heat pushes (a scorching world, beside lava)
    float radiation = 0.0f; // 0 to 1, how strong the radiation out there is just now
};

struct SuitState
{
    float air = 1.0f;    // the reserve, 0 to 1
    float breach = 0.0f; // how torn, 0 sealed to 1 badly
    float warmth = 0.0f; // -1 frozen to 1 overheated, 0 as it should be
    float dose = 0.0f;   // the radiation taken, 0 to 1
    bool bottled = false; // its emergency air used (SuitRatings::bottle), until it is next aboard
    bool saved = false;   // and its plates' one fatal hit taken (SuitRatings::saves)
};

// How well a suit stands up to it, by what has been fitted to it at an outpost (the armoury's upgrades: insulation, seals, plating) and
// by how its wearer has it made up (SuitFit).
struct SuitRatings
{
    bool worn = true;     // a suit at all: in work clothes there is nothing between its wearer and the world
    float cold = 1.0f;    // how fast the cold gets in (insulation)
    float heat = 1.0f;    // and the heat
    float tears = 1.0f;   // how much a hit tears it (seals)
    float sealing = 1.0f; // and how fast it seals (seals)
    float dose = 1.0f;    // how much radiation gets through (insulation and seals, a little each)
    float hits = 1.0f;    // how much of a hit gets through (plating)
    float air = 1.0f;     // how long its air lasts (the pack)
    float burns = 1.0f;   // how much of what it is stood in -- lava, acid -- gets through (insulation, its last)
    bool bottle = false;  // an emergency bottle: half its air back, once (seals, their last)
    bool saves = false;   // a hit that would kill does not, once (plating, its last)

    static SuitRatings For(int insulation, int seals, int plating, bool worn = true, const SuitFit& fit = {});
};

// What the suit's state does to its wearer this step: so much harm a second (0 none), and why.
struct SuitHarm
{
    float perSecond = 0.0f;
    const char* cause = "";
};

namespace Suit
{
// A hit tears it, the harder the more: `damage` as health is counted (out of 100).
void Tear(SuitState& suit, float damage, const SuitRatings& ratings = {});
// One step of `seconds`: the air leaking or filling, the tear sealing, the warmth drifting, the dose building or fading.
SuitHarm Step(SuitState& suit, const SuitConditions& out, float seconds, const SuitRatings& ratings = {});
// Back to as it was made (a new body).
inline void Reset(SuitState& suit) { suit = SuitState{}; }
// Whether harm for this reason is the suit giving out, not a hit on it: that neither tears it nor is taken by its plates.
bool IsExposure(const char* cause);
} // namespace Suit

} // namespace pred
