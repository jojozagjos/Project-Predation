#pragma once

#include "Game/Campaign/Campaign.h"
#include "Game/Items/Inventory.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/Items/Loadout.h"
#include "Game/Weapons/WeaponDatabase.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace pred
{

// The ship's armoury and its refit (Phase 8; Assets/Data/armoury.json). The armoury holds a number of each thing the crew draws
// at the loadout locker (CampaignState::stock) -- medical kits, cells, flares, tools, weapons, and their rounds -- and what is
// drawn is out of it until it is handed back at the locker; whatever is used up or left on a site is gone. Outposts sell more into
// it, each its own goods at its own prices. The ship's upgrades are fitted at an outpost too, a tier at a time, for credits, samples
// out of the hold and now and then a part found on a site.
class ArmouryRules
{
public:
    struct Good
    {
        std::string key; // an item's key, or ammo:<weapon item key> (rounds)
        std::string name; // its own (rounds have one); empty: the item's
        int price = 0;   // credits for a pack
        int pack = 1;    // how many come in one
        bool always = false; // on every outpost's shelf
    };
    struct Tier
    {
        int64_t cost = 0;
        std::map<std::string, int> cargo; // samples out of the hold, by resource key
        std::string part;                 // a part found on a site (a key of `parts`), or none
        std::string says;                 // what it does
    };
    struct Upgrade
    {
        std::string key; // its category in CampaignState::upgrades
        std::string name;
        std::string blurb;
        std::vector<Tier> tiers;
    };
    struct Part
    {
        std::string key; // its item's key, and its key in CampaignState::components
        std::string name;
    };
    // What a ship's slot takes (bought at an outpost's yard): a room there and a part on her outside, and -- fitted, at once, nothing
    // more to pay -- one of the upgrades a whole step further than its refits have it (you, 2026-12-14: a module only let a refit be
    // bought before, and did nothing by itself).
    struct Module
    {
        std::string key; // its key in CampaignState::modules
        std::string name;
        std::string blurb;
        int64_t cost = 0;
        int most = 1;         // how many of them a ship has a use for
        bool always = false;  // sold at every outpost's yard (the rest at some)
        bool needed = false;  // the upgrade it raises is nothing without one fitted
        std::string raises;   // the upgrade it takes a step further
    };
    // A part, a pattern or a visor for the crew's suits (SuitChoice::ThingName says what), and what it costs.
    struct SuitThing
    {
        std::string key;
        int64_t cost = 0;
    };
    // An outpost's shelf: a good it sells (an index into Goods) and what a pack costs there.
    struct Offer
    {
        int good = 0;
        int price = 0;
    };

    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);

    const std::map<std::string, int>& Starting() const { return m_starting; }
    const std::vector<Good>& Goods() const { return m_goods; }
    const std::vector<Upgrade>& Upgrades() const { return m_upgrades; }
    const std::vector<Part>& Parts() const { return m_parts; }
    const std::vector<Module>& Modules() const { return m_modules; }
    const Module* FindModule(const std::string& key) const;
    const std::vector<SuitThing>& SuitThings() const { return m_suitThings; }
    // Which modules an outpost's yard sells (indices into Modules), from its key: those always sold, and some of the rest -- the same
    // on every visit and every machine.
    // (Standing there 2 or better: every one.)
    std::vector<int> YardRange(const std::string& outpost, int standing = 0) const;
    // How many tiers of an upgrade's refits a ship's own hull takes (any, where hulls do not matter to it).
    int Hull(const std::string& ship, const std::string& upgrade) const;
    // The module an upgrade is nothing without, or null.
    const Module* Needed(const std::string& upgrade) const;
    // The highest tier of an upgrade's refits the crew's ship takes as she is: her hull's, or none without a module it needs.
    int Ceiling(const CampaignState& campaign, const std::string& upgrade) const;
    // How far on an upgrade is, in the ship as she is: its refits, as many as her hull takes, and a step for each module fitted that
    // raises it. What the game goes by.
    int Level(const CampaignState& campaign, const std::string& upgrade) const;
    const Upgrade* FindUpgrade(const std::string& key) const;
    const Part* FindPart(const std::string& key) const;

    // What an outpost sells and for how much, from its key (CampaignState::RegionKey): the same on every visit and every machine.
    // The goods always sold, and most of the rest; each priced a little above or below the list, the outpost dearer or cheaper.
    // (Standing there, `standing` 1 or better: all it has, not only most of it.)
    std::vector<Offer> Shelf(const std::string& outpost, int standing = 0) const;
    // What losing the whole crew costs: a share of the credits, never taking them under what is kept.
    int64_t WipeFee(int64_t credits) const;
    // What an outpost makes of the crew (0 to StandingMost), by the contracts they have finished near it.
    int Standing(const CampaignState& campaign, const std::string& outpost) const;
    int StandingMost() const { return static_cast<int>(m_standingJobs.size()); }
    // How many more there are to finish near it for the next step (0: as high as it goes).
    int JobsToNext(const CampaignState& campaign, const std::string& outpost) const;
    // What something listed at so much costs them there: less, the better they stand.
    int64_t Price(const CampaignState& campaign, const std::string& outpost, int64_t listed) const;

private:
    std::map<std::string, int> m_starting;
    std::vector<Good> m_goods;
    std::vector<Upgrade> m_upgrades;
    std::vector<Part> m_parts;
    std::vector<Module> m_modules;
    std::vector<SuitThing> m_suitThings;
    std::map<std::string, std::map<std::string, int>> m_hulls; // by ship, by upgrade
    float m_wipeFee = 0.15f;
    int64_t m_wipeFeeKeeps = 300;
    std::vector<int> m_standingJobs;
    std::vector<float> m_standingOff;
};

namespace Armoury
{

// The armoury's key for a weapon's rounds.
std::string AmmoKey(const std::string& weaponItem);

// A pack of a good on an outpost's shelf bought into the armoury: false (nothing changed) when it is not sold there, or the
// credits are short.
bool Buy(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int good);

// An upgrade's next tier: why it cannot be fitted now (empty: it can) -- every tier fitted, short of credits, of samples in the
// hold, of the part.
std::string CannotFit(const CampaignState& campaign, const ArmouryRules& rules, const std::string& upgrade, const std::string& outpost = {});
// Fitted: paid for out of the credits, the hold and the parts. False (nothing changed) when it cannot be.
bool Fit(CampaignState& campaign, const ArmouryRules& rules, const std::string& upgrade, const std::string& outpost = {});
// What the crew could be paid in, in kind (Contracts::Draw): every part some refit still to come takes, and every module they have none
// of -- "part:<key>", "module:<key>".
std::vector<std::string> Wants(const CampaignState& campaign, const ArmouryRules& rules);

// A module bought at an outpost's yard: why it cannot be now (empty: it can) -- not sold at this yard, as many owned as a ship has a
// use for, short of credits. Theirs from then on, to fit in any slot.
std::string CannotBuyModule(const CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, const std::string& module);
bool BuyModule(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, const std::string& module);
// One of the parts for the crew's suits bought, at an outpost: theirs from then on.
bool BuySuitThing(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int thing);
// One of theirs put in a slot of the crew's ship (she has `slots`), whatever was there coming out; none spare, the one in another slot
// moved to this. Free. False (nothing changed) with none to put there.
bool PutIn(CampaignState& campaign, int slots, int slot, const std::string& module);
bool TakeOut(CampaignState& campaign, int slot);
// Into another ship with `slots`, theirs already or just bought: what was in the old one's slots kept there for when she is flown
// again; in this one, what was left in hers, or -- the first time -- the same as was in the old one's, as far as she has slots.
void TakeShip(CampaignState& campaign, const std::string& kind, int slots);
// How many samples the hold takes, at a level of it (ArmouryRules::Level).
int HoldRoom(int level);

// What somebody hands back at the locker before drawing: everything issued that they carry, and the rounds in its weapons (a
// weapon never drawn from its slot has its full load). Added to `stock`.
void HandBack(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, const Inventory& inventory);
// The same from the counts the host keeps of what somebody carries and the rounds they say they hand back.
void HandBack(std::map<std::string, int>& stock, const ItemDatabase& items, const std::map<ItemId, int>& carried, const std::map<ItemId, int>& rounds);
// A kit as far as the armoury has it: each thing held to how many are in `stock`.
Loadout Within(const ItemDatabase& items, const std::map<std::string, int>& stock, const Loadout& kit);
// What a weapon drawn has in it, out of the armoury's rounds: its magazine first, then its spares; taken from `stock`.
struct Load
{
    int rounds = 0;
    int reserve = 0;
};
Load LoadWeapon(std::map<std::string, int>& stock, const std::string& weaponItem, int magazine, int spares);
// A kit drawn taken out of `stock`, and every weapon in `inventory` from it loaded from the armoury's rounds (the slots' ammunition
// set). Weapons come loaded in the order they lie in the bag.
void Issue(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, Inventory& inventory, const Loadout& drawn);
// The same for somebody else's (the host, for a client's draw): the rounds that would have gone into each weapon taken, no bag to
// load.
void Issue(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, const Loadout& drawn);

} // namespace Armoury

} // namespace pred
