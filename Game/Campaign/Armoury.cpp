#include "Game/Campaign/Armoury.h"

#include "Game/Player/SuitChoice.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>

namespace pred
{
namespace
{
// Its own numbers from an outpost's key
class Draws
{
public:
    explicit Draws(const std::string& key)
    {
        for (const char c : key)
        {
            m_state = (m_state ^ static_cast<uint8_t>(c)) * 0x100000001B3ull;
        }
    }
    float Unit()
    {
        uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<float>(z >> 40) / static_cast<float>(1u << 24);
    }

private:
    uint64_t m_state = 0xCBF29CE484222325ull;
};

// How many a weapon carries in all, drawn
const WeaponDefinition* WeaponFor(const ItemDatabase& items, const WeaponDatabase& weapons, ItemId item)
{
    const ItemDefinition* definition = items.Get(item);
    return definition != nullptr ? weapons.Get(weapons.ForItem(definition->key)) : nullptr;
}

} // namespace

bool ArmouryRules::LoadFromFile(const std::filesystem::path& file, std::string* error)
{
    std::ifstream in(file);
    if (!in)
    {
        if (error != nullptr)
        {
            *error = "cannot open " + file.string();
        }
        return false;
    }
    nlohmann::json root;
    try
    {
        in >> root;
    }
    catch (const std::exception& e)
    {
        if (error != nullptr)
        {
            *error = e.what();
        }
        return false;
    }
    m_starting.clear();
    m_goods.clear();
    m_upgrades.clear();
    m_parts.clear();
    m_modules.clear();
    m_hulls.clear();
    if (const auto starting = root.find("starting"); starting != root.end() && starting->is_object())
    {
        for (const auto& [key, count] : starting->items())
        {
            m_starting[key] = std::max(count.get<int>(), 0);
        }
    }
    for (const nlohmann::json& entry : root.value("goods", nlohmann::json::array()))
    {
        Good good;
        good.key = entry.value("key", std::string());
        good.name = entry.value("name", std::string());
        good.price = std::max(entry.value("price", 0), 1);
        good.pack = std::max(entry.value("pack", 1), 1);
        good.always = entry.value("always", false);
        good.group = entry.value("group", std::string("other"));
        if (!good.key.empty())
        {
            m_goods.push_back(good);
        }
    }
    for (const nlohmann::json& entry : root.value("parts", nlohmann::json::array()))
    {
        Part part;
        part.key = entry.value("key", std::string());
        part.name = entry.value("name", part.key);
        if (!part.key.empty())
        {
            m_parts.push_back(part);
        }
    }
    for (const nlohmann::json& entry : root.value("upgrades", nlohmann::json::array()))
    {
        Upgrade upgrade;
        upgrade.key = entry.value("key", std::string());
        upgrade.name = entry.value("name", upgrade.key);
        upgrade.blurb = entry.value("blurb", std::string());
        upgrade.group = entry.value("group", std::string("ship"));
        for (const nlohmann::json& t : entry.value("tiers", nlohmann::json::array()))
        {
            Tier tier;
            tier.cost = std::max(t.value("cost", int64_t{0}), int64_t{0});
            tier.part = t.value("part", std::string());
            tier.says = t.value("says", std::string());
            if (const auto cargo = t.find("cargo"); cargo != t.end() && cargo->is_object())
            {
                for (const auto& [key, count] : cargo->items())
                {
                    tier.cargo[key] = std::max(count.get<int>(), 0);
                }
            }
            upgrade.tiers.push_back(tier);
        }
        if (!upgrade.key.empty())
        {
            m_upgrades.push_back(upgrade);
        }
    }
    if (const auto hulls = root.find("hulls"); hulls != root.end() && hulls->is_object())
    {
        for (const auto& [ship, takes] : hulls->items())
        {
            for (const auto& [key, tier] : takes.items())
            {
                m_hulls[ship][key] = std::max(tier.get<int>(), 0);
            }
        }
    }
    for (const nlohmann::json& entry : root.value("modules", nlohmann::json::array()))
    {
        Module module;
        module.key = entry.value("key", std::string());
        module.name = entry.value("name", module.key);
        module.blurb = entry.value("blurb", std::string());
        module.cost = std::max(entry.value("cost", int64_t{0}), int64_t{0});
        module.always = entry.value("always", false);
        module.raises = entry.value("raises", std::string());
        module.needed = entry.value("needed", false);
        module.most = std::max(entry.value("most", 1), 1);
        if (!module.key.empty())
        {
            m_modules.push_back(module);
        }
    }
    m_suitThings.clear();
    for (const nlohmann::json& entry : root.value("suit", nlohmann::json::array()))
    {
        SuitThing thing{entry.value("key", std::string()), std::max(entry.value("cost", int64_t{0}), int64_t{0})};
        if (SuitChoice::IsThing(thing.key))
        {
            m_suitThings.push_back(thing);
        }
    }
    m_wipeFee = std::clamp(root.value("wipe_fee", 0.15f), 0.0f, 1.0f);
    m_wipeFeeKeeps = std::max(root.value("wipe_fee_keeps", int64_t{300}), int64_t{0});
    return true;
}

void ArmouryRules::SetGunThings(const WeaponDatabase& weapons)
{
    m_gunThings.clear();
    for (const WeaponFitting& fitting : weapons.Fittings())
    {
        for (const std::string& gun : fitting.fits)
        {
            GunThing thing{fitting.key + ":" + gun, fitting.name, weapons.Find(gun)->name, fitting.cost, {}};
            const auto effect = [&](const char* what, float left, bool lessIsGood)
            {
                if (const int by = static_cast<int>(std::lround((left - 1.0f) * 100.0f)); by != 0)
                {
                    thing.effects.push_back({std::string(what) + (by > 0 ? " +" : " ") + std::to_string(by) + "%", (by < 0) == lessIsGood});
                }
            };
            effect("Noise", fitting.noise, true);
            effect("Damage unseen", fitting.unseen, false);
            effect("Recoil", fitting.kick, true);
            effect("Damage", fitting.damage, false);
            effect("Aim time", fitting.aimSeconds, true);
            effect("Hip spread", fitting.spreadHip, true);
            m_gunThings.push_back(std::move(thing));
        }
    }
}

const ArmouryRules::Upgrade* ArmouryRules::FindUpgrade(const std::string& key) const
{
    const auto it = std::find_if(m_upgrades.begin(), m_upgrades.end(), [&](const Upgrade& u) { return u.key == key; });
    return it != m_upgrades.end() ? &*it : nullptr;
}

const ArmouryRules::Module* ArmouryRules::FindModule(const std::string& key) const
{
    const auto it = std::find_if(m_modules.begin(), m_modules.end(), [&](const Module& m) { return m.key == key; });
    return it != m_modules.end() ? &*it : nullptr;
}

std::vector<int> ArmouryRules::YardRange(const std::string& outpost) const
{
    // Its own draws, apart from the shelf's
    Draws draws(outpost + "/yard");
    std::vector<int> range;
    for (size_t m = 0; m < m_modules.size(); ++m)
    {
        if (draws.Unit() < 0.55f || m_modules[m].always)
        {
            range.push_back(static_cast<int>(m));
        }
    }
    return range;
}

int ArmouryRules::Hull(const std::string& ship, const std::string& upgrade) const
{
    constexpr int kAny = 99;
    const auto takes = m_hulls.find(ship);
    if (takes == m_hulls.end())
    {
        return kAny;
    }
    const auto tier = takes->second.find(upgrade);
    return tier == takes->second.end() ? kAny : tier->second;
}

const ArmouryRules::Module* ArmouryRules::Needed(const std::string& upgrade) const
{
    const auto it = std::find_if(m_modules.begin(), m_modules.end(), [&](const Module& m) { return m.needed && m.raises == upgrade; });
    return it != m_modules.end() ? &*it : nullptr;
}

int ArmouryRules::Ceiling(const CampaignState& campaign, const std::string& upgrade) const
{
    const Module* needed = Needed(upgrade);
    return needed != nullptr && campaign.Modules(needed->key) == 0 ? 0 : Hull(campaign.ship, upgrade);
}

int ArmouryRules::Level(const CampaignState& campaign, const std::string& upgrade) const
{
    const Module* needed = Needed(upgrade);
    if (needed != nullptr && campaign.Modules(needed->key) == 0)
    {
        return 0;
    }
    int level = std::min(campaign.Upgrade(upgrade), Hull(campaign.ship, upgrade));
    for (const Module& module : m_modules)
    {
        if (module.raises == upgrade)
        {
            level += std::min(campaign.Modules(module.key), module.most);
        }
    }
    return level;
}

const ArmouryRules::Part* ArmouryRules::FindPart(const std::string& key) const
{
    const auto it = std::find_if(m_parts.begin(), m_parts.end(), [&](const Part& p) { return p.key == key; });
    return it != m_parts.end() ? &*it : nullptr;
}

std::vector<ArmouryRules::Offer> ArmouryRules::Shelf(const std::string& outpost) const
{
    Draws draws(outpost);
    // The outpost dearer or cheaper on the whole, by up to a fifth
    const float overall = 0.8f + 0.4f * draws.Unit();
    std::vector<Offer> shelf;
    for (size_t g = 0; g < m_goods.size(); ++g)
    {
        const Good& good = m_goods[g];
        const bool stocked = draws.Unit() < 0.7f;
        const float each = 0.9f + 0.2f * draws.Unit();
        if (good.always || stocked)
        {
            shelf.push_back({static_cast<int>(g), std::max(static_cast<int>(static_cast<float>(good.price) * overall * each + 0.5f), 1)});
        }
    }
    return shelf;
}

int64_t ArmouryRules::WipeFee(int64_t credits) const
{
    const int64_t share = static_cast<int64_t>(static_cast<double>(std::max(credits, int64_t{0})) * m_wipeFee);
    return std::clamp(share, int64_t{0}, std::max(credits - m_wipeFeeKeeps, int64_t{0}));
}

namespace Armoury
{
std::string AmmoKey(const std::string& weaponItem)
{
    return "ammo:" + weaponItem;
}

bool Buy(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int good)
{
    for (const ArmouryRules::Offer& offer : rules.Shelf(outpost))
    {
        if (offer.good != good)
        {
            continue;
        }
        if (campaign.credits < offer.price)
        {
            return false;
        }
        const ArmouryRules::Good& bought = rules.Goods()[static_cast<size_t>(good)];
        campaign.credits -= offer.price;
        // A part for the ship goes to the ship's stores, not the armoury
        if (bought.key.rfind("part:", 0) == 0)
        {
            campaign.components[bought.key.substr(5)] += bought.pack;
        }
        else
        {
            campaign.stock[bought.key] += bought.pack;
        }
        return true;
    }
    return false;
}

std::string CannotFit(const CampaignState& campaign, const ArmouryRules& rules, const std::string& upgrade, const std::string& outpost)
{
    const ArmouryRules::Upgrade* def = rules.FindUpgrade(upgrade);
    if (def == nullptr)
    {
        return "Not known";
    }
    const int tier = campaign.Upgrade(upgrade);
    if (tier >= static_cast<int>(def->tiers.size()))
    {
        return "Fully upgraded";
    }
    if (tier >= rules.Ceiling(campaign, upgrade))
    {
        const ArmouryRules::Module* needed = rules.Needed(upgrade);
        return needed != nullptr && campaign.Modules(needed->key) == 0 ? "Needs a " + needed->name + " fitted" : std::string("This ship takes no more");
    }
    const ArmouryRules::Tier& next = def->tiers[static_cast<size_t>(tier)];
    if (campaign.credits < next.cost)
    {
        return "Not enough credits";
    }
    for (const auto& [key, count] : next.cargo)
    {
        const auto it = campaign.cargo.find(key);
        if ((it == campaign.cargo.end() ? 0 : it->second) < count)
        {
            return "Not enough samples in the hold";
        }
    }
    if (!next.part.empty() && campaign.Components(next.part) <= 0)
    {
        const ArmouryRules::Part* part = rules.FindPart(next.part);
        return "Needs a " + (part != nullptr ? part->name : next.part);
    }
    return std::string();
}

bool Fit(CampaignState& campaign, const ArmouryRules& rules, const std::string& upgrade, const std::string& outpost)
{
    if (!CannotFit(campaign, rules, upgrade, outpost).empty())
    {
        return false;
    }
    const ArmouryRules::Tier& next = rules.FindUpgrade(upgrade)->tiers[static_cast<size_t>(campaign.Upgrade(upgrade))];
    campaign.credits -= next.cost;
    for (const auto& [key, count] : next.cargo)
    {
        int& left = campaign.cargo[key];
        left -= count;
        if (left <= 0)
        {
            campaign.cargo.erase(key);
        }
    }
    if (!next.part.empty())
    {
        int& parts = campaign.components[next.part];
        if (--parts <= 0)
        {
            campaign.components.erase(next.part);
        }
    }
    ++campaign.upgrades[upgrade];
    return true;
}

std::vector<std::string> Wants(const CampaignState& campaign, const ArmouryRules& rules)
{
    std::vector<std::string> wants;
    for (const ArmouryRules::Part& part : rules.Parts())
    {
        int more = -campaign.Components(part.key);
        for (const ArmouryRules::Upgrade& upgrade : rules.Upgrades())
        {
            for (size_t t = static_cast<size_t>(std::max(campaign.Upgrade(upgrade.key), 0)); t < upgrade.tiers.size(); ++t)
            {
                more += upgrade.tiers[t].part == part.key ? 1 : 0;
            }
        }
        if (more > 0)
        {
            wants.push_back("part:" + part.key);
        }
    }
    for (const ArmouryRules::Module& module : rules.Modules())
    {
        if (campaign.ownedModules.find(module.key) == campaign.ownedModules.end())
        {
            wants.push_back("module:" + module.key);
        }
    }
    return wants;
}

std::string CannotBuyModule(const CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, const std::string& module)
{
    const ArmouryRules::Module* def = rules.FindModule(module);
    if (def == nullptr || outpost.empty())
    {
        return "Not known";
    }
    const auto owned = campaign.ownedModules.find(module);
    if (owned != campaign.ownedModules.end() && owned->second >= def->most)
    {
        return "All a ship can use";
    }
    const std::vector<int> range = rules.YardRange(outpost);
    if (std::find(range.begin(), range.end(), static_cast<int>(def - rules.Modules().data())) == range.end())
    {
        return "Not sold at this yard";
    }
    return campaign.credits < def->cost ? "Not enough credits" : std::string();
}

bool BuySuitThing(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int thing)
{
    if (outpost.empty() || thing < 0 || thing >= static_cast<int>(rules.SuitThings().size()))
    {
        return false;
    }
    const ArmouryRules::SuitThing& def = rules.SuitThings()[static_cast<size_t>(thing)];
    const int64_t price = def.cost;
    if (campaign.credits < price || std::find(campaign.suitParts.begin(), campaign.suitParts.end(), def.key) != campaign.suitParts.end())
    {
        return false;
    }
    campaign.credits -= price;
    campaign.suitParts.push_back(def.key);
    return true;
}

bool BuyGunThing(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, int thing)
{
    if (outpost.empty() || thing < 0 || thing >= static_cast<int>(rules.GunThings().size()))
    {
        return false;
    }
    const ArmouryRules::GunThing& def = rules.GunThings()[static_cast<size_t>(thing)];
    if (campaign.credits < def.cost || std::find(campaign.gunParts.begin(), campaign.gunParts.end(), def.key) != campaign.gunParts.end())
    {
        return false;
    }
    campaign.credits -= def.cost;
    campaign.gunParts.push_back(def.key);
    // On at once
    return FitGunThing(campaign, rules, thing);
}

bool FitGunThing(CampaignState& campaign, const ArmouryRules& rules, int thing)
{
    if (thing < 0 || thing >= static_cast<int>(rules.GunThings().size()))
    {
        return false;
    }
    const std::string& key = rules.GunThings()[static_cast<size_t>(thing)].key;
    if (std::find(campaign.gunParts.begin(), campaign.gunParts.end(), key) == campaign.gunParts.end())
    {
        return false;
    }
    const size_t colon = key.find(':');
    std::string& on = campaign.gunsFitted[key.substr(colon + 1)];
    on = on == key.substr(0, colon) ? std::string() : key.substr(0, colon);
    return true;
}

bool BuyModule(CampaignState& campaign, const ArmouryRules& rules, const std::string& outpost, const std::string& module)
{
    if (!CannotBuyModule(campaign, rules, outpost, module).empty())
    {
        return false;
    }
    campaign.credits -= rules.FindModule(module)->cost;
    ++campaign.ownedModules[module];
    return true;
}

bool PutIn(CampaignState& campaign, int slots, int slot, const std::string& module)
{
    if (slot < 0 || slot >= slots || module.empty())
    {
        return false;
    }
    campaign.modules.resize(static_cast<size_t>(slots));
    std::string& here = campaign.modules[static_cast<size_t>(slot)];
    if (here == module)
    {
        return false;
    }
    if (campaign.Spare(module) <= 0)
    {
        // None spare
        const auto there = std::find(campaign.modules.rbegin(), campaign.modules.rend(), module);
        if (there == campaign.modules.rend())
        {
            return false;
        }
        there->clear();
    }
    here = module;
    return true;
}

bool TakeOut(CampaignState& campaign, int slot)
{
    if (slot < 0 || slot >= static_cast<int>(campaign.modules.size()) || campaign.modules[static_cast<size_t>(slot)].empty())
    {
        return false;
    }
    campaign.modules[static_cast<size_t>(slot)].clear();
    return true;
}

void TakeShip(CampaignState& campaign, const std::string& kind, int slots)
{
    if (kind == campaign.ship)
    {
        return;
    }
    const std::vector<std::string> old = campaign.modules;
    campaign.ships[campaign.ship] = old;
    const auto hers = campaign.ships.find(kind);
    if (hers != campaign.ships.end() && std::any_of(hers->second.begin(), hers->second.end(), [](const std::string& module) { return !module.empty(); }))
    {
        campaign.modules = hers->second;
    }
    else
    {
        campaign.modules.clear();
        std::copy_if(old.begin(), old.end(), std::back_inserter(campaign.modules), [](const std::string& module) { return !module.empty(); });
    }
    campaign.ships.erase(kind);
    campaign.modules.resize(static_cast<size_t>(std::max(slots, 0)));
    campaign.ship = kind;
}

int HoldRoom(int level)
{
    return level <= 0 ? 60 : 50 + 50 * level;
}

void HandBack(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, const Inventory& inventory)
{
    for (int i = 0; i < inventory.SlotCount(); ++i)
    {
        const Inventory::Slot& slot = inventory.At(i);
        const ItemDefinition* definition = items.Get(slot.item);
        if (slot.IsEmpty() || definition == nullptr || definition->loadoutMax <= 0)
        {
            continue;
        }
        stock[definition->key] += slot.count;
        if (const WeaponDefinition* weapon = WeaponFor(items, weapons, slot.item))
        {
            const int rounds = slot.rounds < 0 ? weapon->magazineSize : slot.rounds;
            const int reserve = slot.reserve < 0 ? weapon->reserveOnPickup : slot.reserve;
            stock[AmmoKey(definition->key)] += std::max(rounds, 0) + std::max(reserve, 0);
        }
    }
}

void HandBack(std::map<std::string, int>& stock, const ItemDatabase& items, const std::map<ItemId, int>& carried, const std::map<ItemId, int>& rounds)
{
    for (const auto& [item, count] : carried)
    {
        const ItemDefinition* definition = items.Get(item);
        if (definition != nullptr && definition->loadoutMax > 0 && count > 0)
        {
            stock[definition->key] += count;
        }
    }
    for (const auto& [item, count] : rounds)
    {
        const ItemDefinition* definition = items.Get(item);
        if (definition != nullptr && definition->loadoutMax > 0 && count > 0)
        {
            stock[AmmoKey(definition->key)] += count;
        }
    }
}

Loadout Within(const ItemDatabase& items, const std::map<std::string, int>& stock, const Loadout& kit)
{
    Loadout out;
    for (const LoadoutPick& pick : kit)
    {
        const ItemDefinition* definition = items.Get(pick.item);
        if (definition == nullptr)
        {
            continue;
        }
        const auto it = stock.find(definition->key);
        const int there = it == stock.end() ? 0 : it->second;
        // The same thing twice
        int taken = 0;
        for (const LoadoutPick& o : out)
        {
            taken += o.item == pick.item ? o.count : 0;
        }
        const int count = std::min(pick.count, there - taken);
        if (count > 0)
        {
            out.push_back({pick.item, count});
        }
    }
    return out;
}

Load LoadWeapon(std::map<std::string, int>& stock, const std::string& weaponItem, int magazine, int spares)
{
    int& there = stock[AmmoKey(weaponItem)];
    Load load;
    load.rounds = std::clamp(there, 0, std::max(magazine, 0));
    there -= load.rounds;
    load.reserve = std::clamp(there, 0, std::max(spares, 0));
    there -= load.reserve;
    return load;
}

void Issue(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, Inventory& inventory, const Loadout& drawn)
{
    for (const LoadoutPick& pick : drawn)
    {
        if (const ItemDefinition* definition = items.Get(pick.item))
        {
            stock[definition->key] -= pick.count;
        }
    }
    for (int i = 0; i < inventory.SlotCount(); ++i)
    {
        const Inventory::Slot& slot = inventory.At(i);
        const ItemDefinition* definition = items.Get(slot.item);
        const WeaponDefinition* weapon = slot.IsEmpty() ? nullptr : WeaponFor(items, weapons, slot.item);
        if (weapon == nullptr || definition == nullptr || definition->loadoutMax <= 0)
        {
            continue;
        }
        const Load load = LoadWeapon(stock, definition->key, weapon->magazineSize, weapon->reserveOnPickup);
        inventory.SetSlotAmmo(i, load.rounds, load.reserve);
    }
}

void Issue(std::map<std::string, int>& stock, const ItemDatabase& items, const WeaponDatabase& weapons, const Loadout& drawn)
{
    for (const LoadoutPick& pick : drawn)
    {
        const ItemDefinition* definition = items.Get(pick.item);
        if (definition == nullptr)
        {
            continue;
        }
        stock[definition->key] -= pick.count;
        if (const WeaponDefinition* weapon = WeaponFor(items, weapons, pick.item))
        {
            for (int k = 0; k < pick.count; ++k)
            {
                LoadWeapon(stock, definition->key, weapon->magazineSize, weapon->reserveOnPickup);
            }
        }
    }
}

} // namespace Armoury

} // namespace pred
