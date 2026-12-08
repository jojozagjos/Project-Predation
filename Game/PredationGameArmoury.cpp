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
        yard.push_back({kind.id, kind.registered, kind.maker, kind.summary, kind.price, kind.slots});
    }
    m_shipTerminal.SetYard(yard);
    m_workshop.SetYard(std::move(yard));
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
    if (!Armoury::Fit(m_campaign, m_armouryRules, def.key))
    {
        return false;
    }
    const int tier = m_campaign.Upgrade(def.key);
    // A new tool (the motion tracker): what is fitted is a pair of them in the armoury.
    if (def.key == "motion" && tier == 1)
    {
        m_campaign.stock["motion_tracker"] += 2;
    }
    CampaignState::LogEntry& entry = m_campaign.AddLog("refit", "", def.name + " tier " + std::to_string(tier),
                                                       def.tiers[static_cast<size_t>(tier - 1)].says);
    entry.time = m_campaign.clock;
    PRED_LOG_INFO(Gameplay, "Player {} fitted {} tier {}", player, def.key, tier);
    CampaignChanged();
    return true;
}

bool PredationGame::BuyShip(uint8_t player, int row)
{
    // A ship from the yard (the workshop's SHIP YARD page, its rows kShipKinds' order): the crew's own traded in for half what it cost
    // new, every refit and as many modules as she has slots for going with them into the new one. Everybody's ship changes with the
    // campaign's (ApplyShipKind).
    if (!IsAuthority() || OutpostHere().empty() || row < 0 || row >= static_cast<int>(std::size(kShipKinds)))
    {
        return false;
    }
    const ShipKind& kind = kShipKinds[static_cast<size_t>(row)];
    const ShipKind* old = FindShipKind(m_campaign.ship);
    const int64_t tradeIn = old != nullptr ? old->price / 2 : 0;
    const int64_t cost = std::max<int64_t>(kind.price - tradeIn, 0);
    if (kind.id == m_campaign.ship || m_campaign.credits < cost)
    {
        return false;
    }
    m_campaign.credits -= cost;
    m_campaign.ship = kind.id;
    const int64_t sold = Armoury::MoveModules(m_campaign, m_armouryRules, kind.slots);
    CampaignState::LogEntry& entry = m_campaign.AddLog("refit", "", std::string("Bought the ") + kind.registered,
                                                       std::string(kind.maker) + ", for " + std::to_string(cost) + " credits" +
                                                           (tradeIn > 0 ? std::string(" with the old ship traded in.") : std::string(".")));
    entry.time = m_campaign.clock;
    PRED_LOG_INFO(Gameplay, "Player {} bought the {} for {} credits ({} traded in, {} for modules she had no room for)", player, kind.id, cost, tradeIn, sold);
    CampaignChanged();
    return true;
}

bool PredationGame::InstallModule(uint8_t player, int slot, int module)
{
    // A module this yard sells into an empty slot of the crew's ship (the workshop's FITTING page).
    const std::string outpost = OutpostHere();
    const ShipKind* ship = FindShipKind(m_campaign.ship);
    if (!IsAuthority() || outpost.empty() || ship == nullptr || module < 0 || module >= static_cast<int>(m_armouryRules.Modules().size()))
    {
        return false;
    }
    const ArmouryRules::Module& def = m_armouryRules.Modules()[static_cast<size_t>(module)];
    if (!Armoury::Install(m_campaign, m_armouryRules, outpost, ship->slots, slot, def.key))
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} fitted a {} in slot {} for {} credits", player, def.key, slot + 1, def.cost);
    CampaignChanged();
    return true;
}

bool PredationGame::RemoveModule(uint8_t player, int slot)
{
    if (!IsAuthority() || OutpostHere().empty() || !Armoury::Remove(m_campaign, m_armouryRules, slot))
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} took out the module in slot {}", player, slot + 1);
    CampaignChanged();
    return true;
}

bool PredationGame::StudySample(uint8_t player, int row)
{
    // Research (FIX 739): one of it out of the hold, studied; the first time, the charts learn where it is found.
    const std::vector<std::pair<std::string, int>> rows = ShipTerminal::CargoRows(m_campaign);
    if (!IsAuthority() || row < 0 || row >= static_cast<int>(rows.size()))
    {
        return false;
    }
    const std::string key = rows[static_cast<size_t>(row)].first;
    int& left = m_campaign.cargo[key];
    if (--left <= 0)
    {
        m_campaign.cargo.erase(key);
    }
    const bool first = m_campaign.studied[key]++ == 0;
    const ResourceDef* def = m_resourceRules.Find(key);
    const std::string name = def != nullptr ? def->name : key;
    if (first)
    {
        CampaignState::LogEntry& entry = m_campaign.AddLog("research", key, name + " studied",
                                                           "A sample of " + name + " studied: the navigation map now shows which worlds it is found on.");
        entry.time = m_campaign.clock;
    }
    PRED_LOG_INFO(Gameplay, "Player {} studied a sample of {}{}", player, key, first ? " (the first)" : "");
    CampaignChanged();
    return true;
}

bool PredationGame::MakeSupply(uint8_t player, int row)
{
    // The Fabricator (Phase 8): one of it out of the hold, and what it makes into the armoury.
    const std::vector<std::pair<std::string, int>> rows = ShipTerminal::CargoRows(m_campaign);
    if (!IsAuthority() || row < 0 || row >= static_cast<int>(rows.size()))
    {
        return false;
    }
    const std::string key = rows[static_cast<size_t>(row)].first;
    std::string made;
    int count = 0;
    if (!ShipTerminal::Fabricates(key, m_campaign.Upgrade("fabricator"), made, count))
    {
        return false;
    }
    int& left = m_campaign.cargo[key];
    if (--left <= 0)
    {
        m_campaign.cargo.erase(key);
    }
    m_campaign.stock[made] += count;
    PRED_LOG_INFO(Gameplay, "Player {} fabricated {} {} from {}", player, count, made, key);
    PlayNamed("UI/confirm", m_renderEye, 0.5f, 1.0f, false);
    CampaignChanged();
    return true;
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
    // Everybody lost down there: the crew is got back (Phase 8: your rule) at a cost -- a share of the credits, up to a most.
    debrief.fee = m_armouryRules.WipeFee(m_campaign.credits);
    // (Half, with the Medical bay's second tier: Phase 8.)
    if (m_campaign.Upgrade("medbay") > 1)
    {
        debrief.fee /= 2;
    }
    if (debrief.fee <= 0)
    {
        return;
    }
    m_campaign.credits -= debrief.fee;
    CampaignState::LogEntry& entry =
        m_campaign.AddLog("contract", key, area, "Crew lost. Getting them back cost " + std::to_string(debrief.fee) + " credits; what they carried is gone.");
    entry.time = m_campaign.clock;
    debrief.entries.push_back(entry.id);
    PRED_LOG_INFO(Gameplay, "Everybody lost: {} credits", debrief.fee);
}

} // namespace pred
