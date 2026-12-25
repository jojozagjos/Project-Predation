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
// The ship's armoury and its refit
class ArmouryRules
{
public:
    struct Good
    {
        std::string key;
        std::string name; // its own (rounds have one)
        int price = 0;   // credits for a pack
        int pack = 1;    // how many come in one
        bool always = false; // on every outpost's shelf
        std::string group;   // the stores' heading it is under
    };
    struct Tier
    {
        int64_t cost = 0;
        std::map<std::string, int> cargo; // samples out of the hold, by resource key
        std::string part;
        std::string says;
    };
    struct Upgrade
    {
        std::string key; // its category in CampaignState::upgrades
        std::string name;
        std::string blurb;
        std::string group; // "ship", "rooms" or "crew"
        std::vector<Tier> tiers;
    };
    struct Part
    {
        std::string key;
        std::string name;
    };
    // What a ship's slot takes
    struct Module
    {
        std::string key; // its key in CampaignState::modules
        std::string name;
        std::string blurb;
        int64_t cost = 0;
        int most = 1;
        bool always = false;
        bool needed = false;
        std::string raises;   // the upgrade it takes a step further
    };
    // A part, a pattern or a visor for the crew's suits (SuitChoice::ThingName says what)
    struct SuitThing
    {
        std::string key;
        int64_t cost = 0;
    };
    // An outpost's shelf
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
    // A fitting for one kind of gun, as the weapons have it (WeaponDatabase::Fittings)
    struct GunThing
    {
        std::string key; // "suppressor:sidearm"
        std::string name;
        std::string gun;
        int64_t cost = 0;
        struct Effect
        {
            std::string text;
            bool good = true;
        };
        std::vector<Effect> effects;
    };
    const std::vector<GunThing>& GunThings() const { return m_gunThings; }
    void SetGunThings(const WeaponDatabase& weapons);
    // Which modules an outpost's yard sells (indices into Modules), from its key
    std::vector<int> YardRange(const std::string& outpost) const;
    // How many tiers of an upgrade's refits a ship's own hull takes
    int Hull(const std::string& ship, const std::string& upgrade) const;
    // The module an upgrade is nothing without, or null
    const Module* Needed(const std::string& upgrade) const;
    int Ceiling(const CampaignState& campaign, const std::string& upgrade) const;
    int Level(const CampaignState& campaign, const std::string& upgrade) const;
    const Upgrade* FindUpgrade(const std::string& key) const;
    const Part* FindPart(const std::string& key) const;

    // What an outpost sells and for how much, from its key (CampaignState::RegionKey)
    std::vector<Offer> Shelf(const std::string& outpost) const;
    // What losing the whole crew costs
    int64_t WipeFee(int64_t credits) const;

private:
    std::map<std::string, int> m_starting;
    std::vector<Good> m_goods;
    std::vector<Upgrade> m_upgrades;
    std::vector<Part> m_parts;
    std::vector<Module> m_modules;
    std::vector<SuitThing> m_suitThings;
    std::vector<GunThing> m_gunThings;
    std::map<std::string, std::map<std::string, int>> m_hulls; // by ship, by upgrade
    float m_wipeFee = 0.15f;
    int64_t m_wipeFeeKeeps = 300;
};

namespace Armoury
{
// The armoury's key for a weapon's rounds
std::string AmmoKey(const std::string& weaponItem);

// A pack of a good on an outpost's shelf bought into the armoury
bool Buy(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int good);

// An upgrade's next tier
std::string CannotFit(const CampaignState& campaign, const ArmouryRules& rules, const std::string& upgrade, const std::string& outpost = {});
// Fitted: paid for out of the credits, the hold and the parts
bool Fit(CampaignState& campaign, const ArmouryRules& rules, const std::string& upgrade, const std::string& outpost = {});
// What the crew could be paid in, in kind (Contracts::Draw)
std::vector<std::string> Wants(const CampaignState& campaign, const ArmouryRules& rules);

// A module bought at an outpost's yard
std::string CannotBuyModule(const CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, const std::string& module);
bool BuyModule(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, const std::string& module);
// One of the parts for the crew's suits bought, at an outpost
bool BuySuitThing(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int thing);
bool BuyGunThing(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int thing);
// One that is owned, on or off its gun
bool FitGunThing(CampaignState& campaign, const ArmouryRules& rules, int thing);
// One of theirs put in a slot of the crew's ship (she has `slots`), whatever was there coming out
bool PutIn(CampaignState& campaign, int slots, int slot, const std::string& module);
bool TakeOut(CampaignState& campaign, int slot);
// Into another ship with `slots`, theirs already or just bought
void TakeShip(CampaignState& campaign, const std::string& kind, int slots);
// How many samples the hold takes, at a level of it (ArmouryRules::Level)
int HoldRoom(int level);

// What somebody hands back at the locker before drawing
void HandBack(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, const Inventory& inventory);
void HandBack(std::map<std::string, int>& stock, const ItemDatabase& items, const std::map<ItemId, int>& carried, const std::map<ItemId, int>& rounds);
// A kit as far as the armoury has it
Loadout Within(const ItemDatabase& items, const std::map<std::string, int>& stock, const Loadout& kit);
// What a weapon drawn has in it, out of the armoury's rounds
struct Load
{
    int rounds = 0;
    int reserve = 0;
};
Load LoadWeapon(std::map<std::string, int>& stock, const std::string& weaponItem, int magazine, int spares);
void Issue(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, Inventory& inventory, const Loadout& drawn);
// The same for somebody else's
void Issue(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, const Loadout& drawn);

} // namespace Armoury

} // namespace pred
