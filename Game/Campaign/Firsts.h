#pragma once

#include "Game/Campaign/Campaign.h"

#include <array>
#include <string>

namespace pred
{

// Milestones: things done for the first time, each giving a paint no yard sells (ShipTerminal::kPaints, from kSoldPaints on). Listed on
// the terminal's RECORD page by name; what one takes is not said until it has been done.
namespace Firsts
{

struct First
{
    const char* key;
    const char* name;
    const char* says;
    int paint; // which of ShipTerminal::kPaints it gives
};
inline constexpr std::array<First, 8> kAll{{
    {"crossing", "Interstellar", "Crossed to another star.", 24},
    {"seafloor", "Below the surface", "Worked on a sea floor.", 25},
    {"storm", "Storm rated", "Finished a contract in a storm.", 26},
    {"giant", "Large contact", "Came back from a site with a giant on it.", 27},
    {"tencontracts", "Ten contracts", "Finished ten contracts.", 28},
    {"unhurt", "Clean record", "Finished a class 4 contract or higher with no injuries.", 29},
    {"deep", "Deep range", "Finished a contract 30 light years from home.", 30},
    {"fleet", "Fleet owner", "Owned every ship.", 31},
}};
const First* Find(const std::string& key);
// Reached: false, and nothing changed, if it had been already.
bool Reach(CampaignState& campaign, const std::string& key);
// Whether a paint is the crew's to use: one the yards sell, or one a milestone gave.
bool PaintOpen(const CampaignState& campaign, int paint);

} // namespace Firsts

} // namespace pred
