#pragma once

#include "Game/Campaign/Campaign.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace pred
{

// Contracts: the work offered at the ship's terminal, each a landing area's mission and what it pays. The first few are set ones in
// the home system -- the same in every campaign, and easy -- and come alone, one after another; after those the board is open, others
// offered beside them, drawn at random: where, what for, what they pay, a term that pays more when it is kept, now and then a part or a
// module besides the money. An offer not taken up is taken down after a while. One finished or failed is gone from the board.
//
// Only the rules and the bookkeeping here, on the campaign's state; the game (PredationGameContracts.cpp) offers them, puts them
// on the terminal and the map, and pays them. What they say and pay is data (Assets/Data/contracts.json).
namespace Contracts
{

struct Rules
{
    // The set contracts, in order: the area (its designation, in the home system) and what it pays.
    struct Set
    {
        std::string area;
        int64_t reward = 0;
    };
    std::vector<Set> set;
    // How many of them come alone, before the board opens.
    int setAlone = 3;
    // What any other pays, by its mission's template, and how much more the further from home (a share of it a light year).
    std::map<std::string, int64_t> rewards;
    float rewardPerLightYear = 0.05f;
    // And by its hazard class (Difficulty::Rate, 1 to 5): so many times as much.
    std::vector<float> riskPay{1.0f};
    // How often another is offered (seconds of the campaign's clock, between these), how many may be waiting at once, and how long an
    // offer stays up.
    float offerEvery[2]{240.0f, 480.0f};
    int maxOffered = 4;
    float offerStands[2]{3600.0f, 7200.0f};
    // How many may be taken on at once, with the set ones behind the crew; and while the last of those are still being done.
    int maxTaken = 3;
    int takenEarly = 2;
    // A term to a contract, how often one has any, and what each pays: a share of the contract's own pay.
    struct Bonus
    {
        std::string key; // "quick", "quiet", "unhurt"
        float share = 0.25f;
        std::string says;
    };
    std::vector<Bonus> bonuses;
    float bonusChance = 0.4f;
    // From stepping off the shuttle to leaving in it, for the "quick" term.
    float quickSeconds = 1500.0f;
    // How often one of at least this hazard class pays in kind, and the share of its money it then pays besides; a module only this far
    // from home or further (light years).
    float thingChance = 0.3f;
    int thingRisk = 3;
    float thingMoney = 0.4f;
    float moduleFrom = 18.0f;
    // How often a mission done turns up a lead to somewhere else, and how much more the work there pays, offered for having found it.
    float leadChance = 0.5f;
    float leadPay = 1.2f;
    // How much more work near an outpost pays at each standing there (ArmouryRules::Standing), from none.
    std::vector<float> standingPay{1.0f};
    // What a mission's optional goal pays (MissionPlan::extra: its records drive brought back), contract or none.
    int64_t extraReward = 150;
    // What each of a survey's markers brought back aboard pays (Phase 6: packed up rather than left), contract or none.
    int64_t markerReward = 30;
    // By template: what the contract asks, in a line; and a lead's note ({place} the area, {body} the world it is on).
    std::map<std::string, std::string> wanted;
    std::map<std::string, std::string> leads;

    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);
    static Rules Default();

    std::string Wanted(const std::string& kind) const;
    std::string LeadNote(const std::string& kind, const std::string& place, const std::string& body) const;
    const Bonus* FindBonus(const std::string& key) const;
    // What one pays: by its kind, more the further out it is and the higher its hazard class, to the nearest ten.
    int64_t Reward(const std::string& kind, float lightYearsFromHome, int risk = 1) const;
};

// What one is to pay, drawn: its money, what it pays in kind, its term, and how long it stands.
struct Terms
{
    int64_t reward = 0;
    std::string thing;
    std::string bonus;
    int64_t bonusPay = 0;
    double stands = 0.0;
};
// `dice`: 0 to 1, each call another. `wants`: what it may pay in kind, the parts first ("part:servo_pack", "module:lab"), what the crew has
// a use for. `lead`: offered for a lead turned up. `standing`: the crew's at the outpost near it.
Terms Draw(const Rules& rules, const std::function<float()>& dice, const std::string& kind, float lightYearsFromHome, int risk,
           const std::vector<std::string>& wants, bool lead = false, int standing = 0);

// A contract offered for an area, numbered.
CampaignState::Contract& Offer(CampaignState& campaign, uint64_t system, int body, int region, const std::string& kind, int64_t reward,
                               int set);
// Whether the set ones are all done; and whether the board is open, others offered beside them.
bool SetsDone(const CampaignState& campaign, const Rules& rules);
bool BoardOpen(const CampaignState& campaign, const Rules& rules);
// How many may be taken on at once now, and how many are.
int AtOnce(const CampaignState& campaign, const Rules& rules);
int Taken(const CampaignState& campaign);
// Taken on. False if it is not there or not on offer, or if as many as may be are taken on already.
bool Accept(CampaignState& campaign, uint32_t id, const Rules& rules);
// One taken on given up: over and unpaid, as one failed. Not a set one (it would only be offered again).
bool GiveUp(CampaignState& campaign, uint32_t id);
// The contract offered or taken on for an area, or none.
CampaignState::Contract* OpenAt(CampaignState& campaign, uint64_t system, int body, int region);
// The crew back with an area's mission done: its contract (offered or taken on) done and paid -- its money, its term's where it was
// `kept`, and what it pays in kind -- the set ones moved on; none if there was none.
CampaignState::Contract* Complete(CampaignState& campaign, uint64_t system, int body, int region, bool kept = false);
// The crew back without an area's mission done (everybody down, or left without it): its contract, if one was taken on, failed --
// over and unpaid (a set one offered again, by the game). None if none was taken on.
CampaignState::Contract* Fail(CampaignState& campaign, uint64_t system, int body, int region);
// How many are on offer, not yet taken on.
int Offered(const CampaignState& campaign);
// The offers whose time is up taken down, and those over long since forgotten (the last few kept). True when any was.
bool Clear(CampaignState& campaign);

} // namespace Contracts

} // namespace pred
