// The ship's armoury and refit (Phase 8; Campaign/Armoury.h). The armoury holds what the crew draws at the loadout locker, in
// numbers: drawn, it is out of it until handed back there; used up or left on a site, it is gone. More of it is bought at an outpost
// from the ship's terminal (its STORES page), each outpost its own goods at its own prices; the ship's upgrades are fitted there too
// (REFIT), for credits, samples from the hold and a part found on a site. Losing the whole crew down a site costs a fee besides.

#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Game/PredationGameShared.h"

#include <algorithm>

namespace pred
{

void PredationGame::LoadArmouryRules()
{
    const std::filesystem::path file = Paths::AssetsRoot() / "Data" / "armoury.json";
    std::string error;
    if (!m_armouryRules.LoadFromFile(file, &error))
    {
        PRED_LOG_WARN(Gameplay, "Armoury: {} -- nothing in it, nothing sold, no upgrades", error);
    }
    m_shipTerminal.SetArmoury(&m_armouryRules);
    // The ships a yard sells, and how many slots each has.
    std::vector<ShipTerminal::YardShip> yard;
    for (const ShipKind& kind : kShipKinds)
    {
        yard.push_back({kind.id, kind.registered, kind.maker, kind.price, kind.slots, kind.trait, kind.pace});
    }
    for (Stand& stand : m_stands)
    {
        stand.screen.SetYard(yard);
    }
    m_shipTerminal.SetYard(std::move(yard));
    m_app->GetFileWatcher().Watch(file, [this](const std::filesystem::path& path)
                                  {
                                      std::string why;
                                      if (!m_armouryRules.LoadFromFile(path, &why))
                                      {
                                          PRED_LOG_WARN(Gameplay, "Armoury: {}", why);
                                      }
                                      m_terminalDirty = true;
                                  });
}

std::map<std::string, int>& PredationGame::Stock()
{
    // A campaign begun before there was an armoury, or just now: a new one's.
    if (!m_campaign.stocked)
    {
        m_campaign.stock = m_armouryRules.Starting();
        m_campaign.stocked = true;
    }
    return m_campaign.stock;
}

std::string PredationGame::OutpostHere() const
{
    // The outpost the ship stands at -- landed at a hub, not while it is filmed coming down or going -- by its area's key.
    if (!m_campaignOpen || !ShipLanded() || GroundCinematic() || m_campaign.travel.region < 0)
    {
        return std::string();
    }
    return CampaignState::RegionKey(m_campaign.system, m_campaign.body, m_campaign.travel.region);
}

bool PredationGame::KitWanted(ItemId item) const
{
    const ItemDefinition* definition = m_items.Get(item);
    return definition != nullptr && m_order != OrderState::None &&
           std::find(m_briefingFacts.kit.begin(), m_briefingFacts.kit.end(), definition->key) != m_briefingFacts.kit.end();
}

std::string PredationGame::NoRoomFor(ItemId item) const
{
    const ItemDefinition* wanted = m_items.Get(item);
    const int big = m_inventory.TwoHandedSlot(m_items);
    if (wanted != nullptr && wanted->twoHanded && big != Inventory::kNoSlot)
    {
        const ItemDefinition* held = m_items.Get(m_inventory.At(big).item);
        return "Both hands are full with the " + (held != nullptr ? held->name : std::string("load")) + ".";
    }
    return "Inventory full";
}

void PredationGame::FitBelt()
{
    const int slots = kBeltSlots + std::clamp(m_campaignOpen ? m_campaign.Upgrade("webbing") : 0, 0, 2);
    if (m_inventory.SlotCount() != slots)
    {
        m_inventory.Resize(slots);
    }
}

std::string PredationGame::StockName(const std::string& key) const
{
    // (As the stores sell it.)
    for (const ArmouryRules::Good& good : m_armouryRules.Goods())
    {
        if (good.key == key && !good.name.empty())
        {
            return good.name;
        }
    }
    if (key.rfind("ammo:", 0) == 0)
    {
        const ItemDefinition* weapon = m_items.Find(key.substr(5));
        return (weapon != nullptr ? weapon->name : key.substr(5)) + " rounds";
    }
    const ItemDefinition* item = m_items.Find(key);
    return item != nullptr ? item->name : key;
}

bool PredationGame::BuyGood(uint8_t player, int good)
{
    const std::string outpost = OutpostHere();
    if (!IsAuthority() || outpost.empty() || good < 0 || good >= static_cast<int>(m_armouryRules.Goods().size()))
    {
        return false;
    }
    Stock();
    const int64_t before = m_campaign.credits;
    if (!Armoury::Buy(m_campaign, m_armouryRules, outpost, good))
    {
        return false;
    }
    const ArmouryRules::Good& bought = m_armouryRules.Goods()[static_cast<size_t>(good)];
    PRED_LOG_INFO(Gameplay, "Player {} bought {} x{} for {} credits ({} in the armoury now)", player, bought.key, bought.pack, before - m_campaign.credits,
                  m_campaign.stock[bought.key]);
    CampaignChanged();
    return true;
}

bool PredationGame::FitUpgrade(uint8_t player, int upgrade)
{
    if (!IsAuthority() || OutpostHere().empty() || upgrade < 0 || upgrade >= static_cast<int>(m_armouryRules.Upgrades().size()))
    {
        return false;
    }
    const ArmouryRules::Upgrade& def = m_armouryRules.Upgrades()[static_cast<size_t>(upgrade)];
    if (!Armoury::Fit(m_campaign, m_armouryRules, def.key, OutpostHere()))
    {
        return false;
    }
    const int tier = m_campaign.Upgrade(def.key);
    CampaignState::LogEntry& entry = m_campaign.AddLog("refit", "", def.name + " tier " + std::to_string(tier),
                                                       def.tiers[static_cast<size_t>(tier - 1)].says);
    entry.time = m_campaign.clock;
    PRED_LOG_INFO(Gameplay, "Player {} fitted {} tier {}", player, def.key, tier);
    CampaignChanged();
    return true;
}

bool PredationGame::BuySuit(uint8_t player, int thing)
{
    const int64_t before = m_campaign.credits;
    if (!IsAuthority() || !Armoury::BuySuitThing(m_campaign, m_armouryRules, OutpostHere(), thing))
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} bought {} for the suits, {} credits", player, m_campaign.suitParts.back(), before - m_campaign.credits);
    CampaignChanged();
    return true;
}

bool PredationGame::TakeShip(uint8_t player, int row)
{
    // A ship at the yard (the workshop's SHIPS page, its rows kShipKinds' order): bought, and the crew's from then on, or one of theirs
    // already taken out in place of the one they fly. The ship left keeps what is in her slots; every refit goes by the ship flown.
    // Everybody's ship changes with the campaign's (ApplyShipKind).
    if (!IsAuthority() || OutpostHere().empty() || row < 0 || row >= static_cast<int>(std::size(kShipKinds)))
    {
        return false;
    }
    const ShipKind& kind = kShipKinds[static_cast<size_t>(row)];
    const bool theirs = m_campaign.Owns(kind.id);
    const int64_t price = m_armouryRules.Price(m_campaign, OutpostHere(), kind.price);
    if (kind.id == m_campaign.ship || (!theirs && m_campaign.credits < price))
    {
        return false;
    }
    if (!theirs)
    {
        m_campaign.credits -= price;
        CampaignState::LogEntry& entry = m_campaign.AddLog("refit", "", std::string("Bought the ") + kind.registered,
                                                           std::string(kind.maker) + ", for " + std::to_string(price) + " credits.");
        entry.time = m_campaign.clock;
        if (std::all_of(std::begin(kShipKinds), std::end(kShipKinds), [&](const ShipKind& each) { return each.id == std::string(kind.id) || m_campaign.Owns(each.id); }))
        {
            ReachFirst("fleet");
        }
    }
    Armoury::TakeShip(m_campaign, kind.id, kind.slots);
    PRED_LOG_INFO(Gameplay, "Player {} {} the {}, {} credits left", player, theirs ? "took out" : "bought", kind.id, m_campaign.credits);
    CampaignChanged();
    return true;
}

bool PredationGame::BuyModule(uint8_t player, int module)
{
    if (!IsAuthority() || module < 0 || module >= static_cast<int>(m_armouryRules.Modules().size()))
    {
        return false;
    }
    const ArmouryRules::Module& def = m_armouryRules.Modules()[static_cast<size_t>(module)];
    if (!Armoury::BuyModule(m_campaign, m_armouryRules, OutpostHere(), def.key))
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} bought a {} for {} credits", player, def.key, def.cost);
    CampaignChanged();
    return true;
}

bool PredationGame::InstallModule(uint8_t player, int slot, int module)
{
    // One of their modules put in a slot of the crew's ship (the workshop's MODULES page).
    const ShipKind* ship = FindShipKind(m_campaign.ship);
    if (!IsAuthority() || OutpostHere().empty() || ship == nullptr || module < 0 || module >= static_cast<int>(m_armouryRules.Modules().size()))
    {
        return false;
    }
    const ArmouryRules::Module& def = m_armouryRules.Modules()[static_cast<size_t>(module)];
    if (!Armoury::PutIn(m_campaign, ship->slots, slot, def.key))
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} fitted a {} in slot {}", player, def.key, slot + 1);
    CampaignChanged();
    return true;
}

bool PredationGame::RemoveModule(uint8_t player, int slot)
{
    if (!IsAuthority() || OutpostHere().empty() || !Armoury::TakeOut(m_campaign, slot))
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} took out the module in slot {}", player, slot + 1);
    CampaignChanged();
    return true;
}

bool PredationGame::PaintShip(uint8_t player, int part, int colour)
{
    if (!IsAuthority() || OutpostHere().empty() || part < 0 || part >= ShipTerminal::kPainted || colour < 0 || colour >= static_cast<int>(ShipTerminal::kPaints.size()) || !Firsts::PaintOpen(m_campaign, colour))
    {
        return false;
    }
    ShipTerminal::PaintOf(m_campaign.colors, part) = ShipTerminal::kPaints[static_cast<size_t>(colour)];
    PRED_LOG_INFO(Gameplay, "Player {} painted the ship's part {} colour {}", player, part, colour);
    CampaignChanged();
    return true;
}

bool PredationGame::StudySample(uint8_t player, int sample)
{
    // At a Laboratory's bench (research: FIX 739): one of a kind out of the hold, analysed -- once for each kind, and from then on the
    // star map marks the worlds it is found on.
    const ResourceDef* def = nullptr;
    for (const ResourceDef& each : m_resourceRules.All())
    {
        if (each.salvage <= 0.0f && sample-- == 0)
        {
            def = &each;
        }
    }
    if (!IsAuthority() || def == nullptr || ShipLevel("lab") == 0 || m_campaign.studied.count(def->key) != 0 || !TakeFromHold(def->key, 1))
    {
        return false;
    }
    m_campaign.studied[def->key] = 1;
    CampaignState::LogEntry& entry = m_campaign.AddLog("research", def->key, def->name + " analysed", "Worlds with " + def->name + " marked on the star map.");
    entry.time = m_campaign.clock;
    PRED_LOG_INFO(Gameplay, "Player {} analysed a sample of {}", player, def->key);
    CampaignChanged();
    return true;
}

bool PredationGame::MakeSupply(uint8_t player, int recipe)
{
    // At a Workshop's bench (the Fabricator, Phase 8): its samples out of the hold, and what they make into the armoury.
    const std::vector<ShipTerminal::Recipe>& recipes = ShipTerminal::Recipes();
    if (!IsAuthority() || recipe < 0 || recipe >= static_cast<int>(recipes.size()))
    {
        return false;
    }
    const ShipTerminal::Recipe& made = recipes[static_cast<size_t>(recipe)];
    if (ShipLevel("fabricator") < made.tier || !TakeFromHold(made.resource, made.uses))
    {
        return false;
    }
    Stock()[made.stock] += made.count;
    PRED_LOG_INFO(Gameplay, "Player {} made {} {} from {} {}", player, made.count, made.stock, made.uses, made.resource);
    CampaignChanged();
    return true;
}

bool PredationGame::TakeFromHold(const std::string& key, int count)
{
    const auto found = m_campaign.cargo.find(key);
    if (found == m_campaign.cargo.end() || found->second < count)
    {
        return false;
    }
    found->second -= count;
    if (found->second <= 0)
    {
        m_campaign.cargo.erase(found);
    }
    return true;
}

std::string PredationGame::FoundOn(const ResourceDef& resource) const
{
    std::vector<std::pair<float, std::string>> worlds;
    for (const auto& [id, weight] : resource.biomes)
    {
        const BiomeDef* biome = m_universeData.Biome(id);
        if (biome != nullptr && weight > 0.0f)
        {
            worlds.emplace_back(weight, biome->name);
        }
    }
    std::stable_sort(worlds.begin(), worlds.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string says;
    for (size_t i = 0; i < worlds.size() && i < 4; ++i)
    {
        says += (says.empty() ? "" : ", ") + worlds[i].second;
    }
    return says;
}

std::vector<std::string> PredationGame::StudiedFoundOn(const std::string& biome) const
{
    std::vector<std::pair<float, std::string>> found;
    for (const ResourceDef& def : m_resourceRules.All())
    {
        const auto weight = def.biomes.find(biome);
        if (m_campaign.studied.count(def.key) != 0 && weight != def.biomes.end() && weight->second > 0.0f)
        {
            found.emplace_back(weight->second, def.name);
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<std::string> names;
    for (const auto& [weight, name] : found)
    {
        names.push_back(name);
    }
    return names;
}

CampaignState PredationGame::CampaignToSave()
{
    // What the crew carries of the armoury's is put back into it as the campaign is written down: loaded again, nobody has it.
    CampaignState saved = m_campaign;
    if (!m_campaignOpen)
    {
        return saved;
    }
    Stock();
    saved.stock = m_campaign.stock;
    saved.stocked = true;
    Inventory mine = m_inventory;
    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        mine.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve);
    }
    if (m_player.State().alive)
    {
        Armoury::HandBack(saved.stock, m_items, m_weaponData, mine);
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            std::map<ItemId, int> carried;
            for (const ItemId id : Loadouts::Issued(m_items))
            {
                carried[id] = m_host.CarriedCount(remote.id, static_cast<uint16_t>(id));
            }
            Armoury::HandBack(saved.stock, m_items, carried, {});
        }
    }
    return saved;
}

void PredationGame::ChargeWipe(CampaignState::Debrief& debrief, const std::string& area, const std::string& key)
{
    // Everybody lost down there: the crew is got back (Phase 8: your rule) at a cost -- a share of the credits.
    debrief.fee = m_armouryRules.WipeFee(m_campaign.credits);
    // (Half, with the Medbay's refit: Phase 8.)
    if (ShipLevel("medbay") > 1)
    {
        debrief.fee /= 2;
    }
    // (And half with a recovery crew aboard: the Atlas.)
    if (ShipMap::Kind().rescue)
    {
        debrief.fee /= 2;
    }
    if (debrief.fee <= 0)
    {
        return;
    }
    m_campaign.credits -= debrief.fee;
    CampaignState::LogEntry& entry =
        m_campaign.AddLog("contract", key, area, "Crew lost. Recovery: " + std::to_string(debrief.fee) + " credits. Equipment written off.");
    entry.time = m_campaign.clock;
    debrief.entries.push_back(entry.id);
    PRED_LOG_INFO(Gameplay, "Everybody lost: {} credits", debrief.fee);
}

} // namespace pred
