// The moment a campaign is saved at: who was where with what on them, the site as far as the work there had got,
// and the crew who left and may come back

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include <glm/geometric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <random>

namespace pred
{
namespace
{
constexpr float kAutosaveEvery = 240.0f;
constexpr float kKitTold = 1.0f;       // seconds between tellings of what is on a client
constexpr float kNoneWithin = 18.0f;   // of where somebody comes back to, or it is the shuttle instead
constexpr float kNoGiantWithin = 70.0f;

using Json = nlohmann::json;

Json ToJson(const glm::vec3& at)
{
    return Json::array({at.x, at.y, at.z});
}

std::optional<glm::vec3> ReadPlace(const Json& json, const char* name)
{
    const auto found = json.find(name);
    if (found == json.end() || !found->is_array() || found->size() != 3 ||
        !std::all_of(found->begin(), found->end(), [](const Json& value) { return value.is_number(); }))
    {
        return std::nullopt;
    }
    const glm::vec3 at{(*found)[0].get<float>(), (*found)[1].get<float>(), (*found)[2].get<float>()};
    return std::isfinite(at.x + at.y + at.z) ? std::optional<glm::vec3>(at) : std::nullopt;
}

float Number(const Json& json, const char* name, float otherwise)
{
    const auto found = json.find(name);
    return found != json.end() && found->is_number() ? found->get<float>() : otherwise;
}

bool Flag(const Json& json, const char* name, bool otherwise)
{
    const auto found = json.find(name);
    return found != json.end() && found->is_boolean() ? found->get<bool>() : otherwise;
}

std::string Text(const Json& json, const char* name)
{
    const auto found = json.find(name);
    return found != json.end() && found->is_string() ? found->get<std::string>() : std::string();
}

const Json* List(const Json& json, const char* name)
{
    const auto found = json.find(name);
    return found != json.end() && found->is_array() ? &*found : nullptr;
}

int Whole(const Json& list, size_t at, int otherwise)
{
    return at < list.size() && list[at].is_number_integer() ? list[at].get<int>() : otherwise;
}

// A slot as it is written: which, the item's key, how many, and the state of it
Json WriteSlot(int slot, const std::string& key, const Inventory::Slot& what)
{
    return Json::array({slot, key, what.count, what.rounds, what.reserve, what.side});
}
} // namespace

std::string PredationGame::MyKey()
{
    if (cv_playerKey.Get().empty())
    {
        std::random_device device;
        char text[24];
        std::snprintf(text, sizeof(text), "%08x%08x", device(), device());
        cv_playerKey.Set(text);
    }
    return cv_playerKey.Get();
}

std::string PredationGame::CrewKey(uint8_t player)
{
    if (player == LocalPlayerId())
    {
        return MyKey();
    }
    if (const auto known = m_crewKeys.find(player); known != m_crewKeys.end())
    {
        return known->second;
    }
    std::string key = m_host.KeyOf(player);
    if (key.empty())
    {
        key = "player" + std::to_string(player);
    }
    // Two with the one settings file are two all the same
    const auto taken = [this](const std::string& wanted)
    {
        return wanted == MyKey() || std::any_of(m_crewKeys.begin(), m_crewKeys.end(), [&](const auto& one) { return one.second == wanted; });
    };
    while (taken(key))
    {
        key += "+";
    }
    m_crewKeys[player] = key;
    return key;
}

bool PredationGame::FromLocker(ItemId item) const
{
    const ItemDefinition* def = m_items.Get(item);
    return def != nullptr && def->loadoutMax > 0;
}

bool PredationGame::ToldToHave(uint8_t player, ItemId item, int count) const
{
    const auto told = m_crewKits.find(player);
    const Json* slots = told != m_crewKits.end() ? List(told->second, "slots") : nullptr;
    int has = 0;
    for (size_t i = 0; slots != nullptr && i < slots->size(); ++i)
    {
        const Json& slot = (*slots)[i];
        has += slot.is_array() && slot.size() >= 3 && slot[1].is_string() && m_items.IdOf(slot[1].get<std::string>()) == item ? Whole(slot, 2, 0) : 0;
    }
    return has >= count;
}

bool PredationGame::WorkingAtSite() const
{
    return m_map == MapChoice::Facility && m_facility.Built() && m_mission.stage != MissionState::Stage::Over && !ShuttleFlying();
}

nlohmann::json PredationGame::MyKit() const
{
    Inventory mine = m_inventory;
    if (m_ammoSlot != Inventory::kNoSlot && m_weapon.HasWeapon())
    {
        mine.SetSlotAmmo(m_ammoSlot, m_weapon.rounds, m_weapon.reserve, m_weapon.side);
    }
    Json slots = Json::array();
    for (int i = 0; i < mine.SlotCount(); ++i)
    {
        const ItemDefinition* def = m_items.Get(mine.At(i).item);
        if (def != nullptr && !mine.At(i).IsEmpty())
        {
            slots.push_back(WriteSlot(i, def->key, mine.At(i)));
        }
    }
    return {{"slots", std::move(slots)}, {"selected", mine.SelectedSlot()}, {"torch", std::round(m_torchCharge * 50.0f) / 50.0f}};
}

void PredationGame::WearKit(const nlohmann::json& kit)
{
    m_inventory.Clear();
    m_weapon = WeaponState{};
    m_ammoSlot = Inventory::kNoSlot;
    m_heldItem = kInvalidItem;
    m_body.ClearHeldItem(m_scene);
    if (const Json* slots = List(kit, "slots"))
    {
        for (const Json& slot : *slots)
        {
            if (!slot.is_array() || slot.size() < 3 || !slot[1].is_string())
            {
                continue;
            }
            Inventory::Slot what;
            what.item = m_items.IdOf(slot[1].get<std::string>());
            what.count = Whole(slot, 2, 0);
            what.rounds = Whole(slot, 3, -1);
            what.reserve = Whole(slot, 4, -1);
            what.side = Whole(slot, 5, -1);
            if (what.IsEmpty())
            {
                continue;
            }
            // As many pockets as it was carried in, before the suit is on
            const int pocket = std::clamp(Whole(slot, 0, -1), -1, 31);
            m_inventory.Resize(std::max(m_inventory.SlotCount(), pocket + 1));
            if (!m_inventory.Put(pocket, what))
            {
                m_inventory.Add(m_items, what.item, what.count, what.rounds, what.reserve, what.side);
            }
        }
    }
    m_inventory.SelectSlot(std::clamp(static_cast<int>(Number(kit, "selected", -1.0f)), -1, m_inventory.SlotCount() - 1));
    m_torchCharge = std::clamp(Number(kit, "torch", 1.0f), 0.0f, 1.0f);
}

nlohmann::json PredationGame::KeepPlayer(uint8_t player, const glm::vec3& at, float yaw, float pitch, float health, bool alive, const std::string& name) const
{
    Json one = {{"name", name}, {"place", WorkingAtSite() ? "site" : "ship"}, {"yaw", yaw}, {"pitch", pitch}, {"health", health}, {"alive", alive}};
    glm::vec3 stood = at;
    for (const WorldObjects::HidingSpot& spot : m_world.HidingSpots())
    {
        if (spot.occupied && spot.occupant == player)
        {
            stood = spot.exitPosition;
        }
    }
    for (size_t lift = 0; lift < m_lifts.Count(); ++lift)
    {
        if (m_lifts.InCar(lift, at))
        {
            const LiftState& state = m_lifts.State(lift);
            stood = m_lifts.Doorway(lift, state.phase == LiftState::Phase::Moving ? state.to : state.at);
        }
    }
    // In a seat or on their way, wherever that is arrived at
    if (!Seated(player) && !ShuttleFlying())
    {
        one["at"] = ToJson(stood);
    }
    if (const auto suit = m_suits.find(player); suit != m_suits.end())
    {
        one["suit"] = {{"air", suit->second.air}, {"breach", suit->second.breach}, {"warmth", suit->second.warmth}, {"dose", suit->second.dose},
                       {"bottled", suit->second.bottled}, {"saved", suit->second.saved}};
    }
    return one;
}

void PredationGame::RestoreSuit(uint8_t player, const nlohmann::json& one)
{
    const auto kept = one.find("suit");
    if (kept == one.end() || !kept->is_object())
    {
        return;
    }
    SuitState& suit = m_suits[player];
    suit.air = std::clamp(Number(*kept, "air", 1.0f), 0.0f, 1.0f);
    suit.breach = std::clamp(Number(*kept, "breach", 0.0f), 0.0f, 1.0f);
    suit.warmth = Number(*kept, "warmth", 0.0f);
    suit.dose = std::clamp(Number(*kept, "dose", 0.0f), 0.0f, 1.0f);
    suit.bottled = Flag(*kept, "bottled", false);
    suit.saved = Flag(*kept, "saved", false);
}

nlohmann::json PredationGame::SiteFingerprint() const
{
    // The same buildings with the same job in them, or what was kept of them says nothing
    return Json::array({m_facility.Seed(), m_facility.Plan().buildings.size(), m_world.DoorCount(), static_cast<int>(m_missionPlan.kind),
                        std::round(m_missionPlan.terminal.x * 10.0f), std::round(m_missionPlan.terminal.y * 10.0f), std::round(m_missionPlan.terminal.z * 10.0f)});
}

nlohmann::json PredationGame::KeepWork() const
{
    Json work = {{"like", SiteFingerprint()}, {"mission", m_mission.ToJson()}, {"ramp", m_shuttleDoors[1].shut}};
    Json doors = Json::array();
    for (const WorldObjects::Door& door : m_world.Doors())
    {
        doors.push_back((door.IsOpen() ? 1 : 0) + (door.locked ? 2 : 0));
    }
    work["doors"] = std::move(doors);
    Json pickups = Json::array();
    for (const WorldObjects::Pickup& pickup : m_world.Pickups())
    {
        const ItemDefinition* def = pickup.alive ? m_items.Get(pickup.item) : nullptr;
        // What lies aboard the ship is in the armoury's count
        const Transform* drawn = def != nullptr ? m_scene.GetTransform(pickup.entity) : nullptr;
        if (def == nullptr || (def->loadoutMax > 0 && drawn != nullptr && ShipMap::Aboard(drawn->position)))
        {
            continue;
        }
        Transform stands;
        stands.position = pickup.netPosition;
        if (m_app->GetPhysics().IsValid(pickup.body))
        {
            stands = m_app->GetPhysics().GetTransform(pickup.body);
        }
        pickups.push_back({{"item", def->key}, {"count", pickup.count}, {"at", ToJson(stands.position)},
                           {"turn", Json::array({stands.rotation.w, stands.rotation.x, stands.rotation.y, stands.rotation.z})},
                           {"load", Json::array({pickup.rounds, pickup.reserve, pickup.side})}});
    }
    work["pickups"] = std::move(pickups);
    Json crates = Json::array();
    for (const WorldObjects::AmmoCrate& crate : m_world.AmmoCrates())
    {
        crates.push_back(crate.loads);
    }
    work["crates"] = std::move(crates);
    Json deposits = Json::array();
    for (const Deposit& deposit : m_deposits)
    {
        deposits.push_back(deposit.units);
    }
    work["deposits"] = std::move(deposits);
    Json cut = Json::array();
    for (const PowerSwitch& one : m_switches)
    {
        if (one.off)
        {
            cut.push_back(one.building);
        }
    }
    work["cut"] = std::move(cut);
    Json lifts = Json::array();
    for (size_t lift = 0; lift < m_lifts.Count(); ++lift)
    {
        const LiftState& state = m_lifts.State(lift);
        lifts.push_back(state.phase == LiftState::Phase::Moving ? state.to : state.at);
    }
    work["lifts"] = std::move(lifts);
    return work;
}

bool PredationGame::RestoreWork(const nlohmann::json& work)
{
    if (!work.is_object() || !work.contains("like") || work["like"] != SiteFingerprint())
    {
        return false;
    }
    if (const auto mission = work.find("mission"); mission != work.end())
    {
        m_mission.Read(*mission);
    }
    m_missionSeen = m_mission;
    m_surveySent = m_mission;
    if (const Json* doors = List(work, "doors"))
    {
        for (size_t i = 0; i < m_world.DoorCount(); ++i)
        {
            const int how = Whole(*doors, i, 0);
            if (WorldObjects::Door* door = m_world.GetDoor(static_cast<int>(i)))
            {
                door->locked = (how & 2) != 0;
                if (door->IsOpen() != ((how & 1) != 0))
                {
                    m_world.SetDoorOpen(static_cast<int>(i), (how & 1) != 0, m_interactions, true);
                }
            }
        }
    }
    if (const Json* pickups = List(work, "pickups"))
    {
        // What is lying about is all as it was, nothing of it twice
        for (size_t i = 0; i < m_world.Pickups().size(); ++i)
        {
            if (m_world.Pickups()[i].alive)
            {
                m_world.ConsumePickup(static_cast<int>(i), m_scene, m_app->GetPhysics(), m_interactions);
            }
        }
        for (const Json& one : *pickups)
        {
            const std::optional<glm::vec3> at = one.is_object() ? ReadPlace(one, "at") : std::nullopt;
            const ItemId item = at.has_value() ? m_items.IdOf(Text(one, "item")) : kInvalidItem;
            if (item == kInvalidItem)
            {
                continue;
            }
            const Json* load = List(one, "load");
            const int index = m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, item,
                                                  std::max(static_cast<int>(Number(one, "count", 1.0f)), 1), *at, glm::vec3(0.0f), load != nullptr ? Whole(*load, 0, -1) : -1,
                                                  load != nullptr ? Whole(*load, 1, -1) : -1, -1, load != nullptr ? Whole(*load, 2, -1) : -1);
            const Json* turn = List(one, "turn");
            const WorldObjects::Pickup* made = index >= 0 ? m_world.GetPickup(index) : nullptr;
            if (made != nullptr && turn != nullptr && turn->size() == 4 && std::all_of(turn->begin(), turn->end(), [](const Json& value) { return value.is_number(); }))
            {
                Transform stands;
                stands.position = *at;
                stands.rotation = glm::normalize(glm::quat((*turn)[0].get<float>(), (*turn)[1].get<float>(), (*turn)[2].get<float>(), (*turn)[3].get<float>()));
                m_app->GetPhysics().SetTransform(made->body, stands);
            }
        }
    }
    if (const Json* crates = List(work, "crates"))
    {
        for (size_t i = 0; i < m_world.AmmoCrates().size(); ++i)
        {
            const int loads = m_world.AmmoCrates()[i].loads;
            if (const int left = Whole(*crates, i, loads); loads > 0 && left >= 0 && left < loads)
            {
                m_world.DrawFromAmmoCrate(static_cast<int>(i), loads - left, m_interactions, m_scene);
            }
        }
    }
    if (const Json* deposits = List(work, "deposits"))
    {
        for (size_t i = 0; i < m_deposits.size(); ++i)
        {
            m_deposits[i].units = std::max(Whole(*deposits, i, m_deposits[i].units), 0);
            ShowDeposit(static_cast<int>(i));
        }
    }
    if (const Json* cut = List(work, "cut"))
    {
        for (size_t i = 0; i < cut->size(); ++i)
        {
            ShowPowerCut(Whole(*cut, i, -1), true, true);
        }
    }
    if (const Json* lifts = List(work, "lifts"))
    {
        for (size_t lift = 0; lift < m_lifts.Count(); ++lift)
        {
            LiftRules::RestAt(m_lifts.State(lift), std::clamp(Whole(*lifts, lift, 0), 0, static_cast<int>(m_lifts.Def(lift).stops.size()) - 1));
        }
    }
    SetShuttleDoors(1, Flag(work, "ramp", m_shuttleDoors[1].shut), true);
    ShowMission();
    return true;
}

nlohmann::json PredationGame::KeepMoment(std::map<std::string, int>& stock)
{
    Json players = m_crewAway.is_object() ? m_crewAway : Json::object();
    const bool working = WorkingAtSite();
    const PlayerState& state = m_player.State();
    Json me = KeepPlayer(LocalPlayerId(), state.position, m_lookYaw, m_lookPitch, state.health, state.alive, PlayerName());
    me["host"] = true;
    me["stance"] = static_cast<int>(state.stance);
    if (state.alive)
    {
        me["kit"] = MyKit();
    }
    players[MyKey()] = std::move(me);
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            Json one = KeepPlayer(remote.id, remote.position, remote.yaw, remote.pitch, remote.health, remote.alive, remote.name);
            if (working && remote.alive)
            {
                std::map<ItemId, int> has;
                for (const ItemDefinition& def : m_items.All())
                {
                    has[def.id] = m_host.CarriedCount(remote.id, static_cast<uint16_t>(def.id));
                }
                one["kit"] = CountedKit(remote.id, std::move(has));
            }
            else if (!working)
            {
                // Aboard, back in the armoury till they draw it again
                std::map<ItemId, int> carried;
                for (const ItemId id : Loadouts::Issued(m_items))
                {
                    carried[id] = m_host.CarriedCount(remote.id, static_cast<uint16_t>(id));
                }
                Armoury::HandBack(stock, m_items, carried, {});
            }
            players[CrewKey(remote.id)] = std::move(one);
        }
    }
    StowLoose(stock);
    Json moment = {{"map", working ? "site" : "ship"}, {"players", std::move(players)}};
    if (working)
    {
        moment["work"] = KeepWork();
    }
    return moment;
}

nlohmann::json PredationGame::CountedKit(uint8_t player, std::map<ItemId, int> left) const
{
    // As they last told it, but never more than the host has seen them take
    Json kit = {{"slots", Json::array()}, {"selected", -1}, {"torch", 1.0f}};
    if (const auto told = m_crewKits.find(player); told != m_crewKits.end())
    {
        kit["selected"] = static_cast<int>(Number(told->second, "selected", -1.0f));
        kit["torch"] = Number(told->second, "torch", 1.0f);
        if (const Json* slots = List(told->second, "slots"))
        {
            for (Json slot : *slots)
            {
                if (!slot.is_array() || slot.size() < 3 || !slot[1].is_string())
                {
                    continue;
                }
                const auto has = left.find(m_items.IdOf(slot[1].get<std::string>()));
                const int count = has != left.end() ? std::min(Whole(slot, 2, 0), has->second) : 0;
                if (count > 0)
                {
                    has->second -= count;
                    slot[2] = count;
                    kit["slots"].push_back(std::move(slot));
                }
            }
        }
    }
    for (const auto& [item, count] : left)
    {
        if (const ItemDefinition* def = count > 0 ? m_items.Get(item) : nullptr)
        {
            kit["slots"].push_back(Json::array({-1, def->key, count, -1, -1, -1}));
        }
    }
    return kit;
}

std::vector<std::pair<uint16_t, int>> PredationGame::PartKit(nlohmann::json& one) const
{
    // The job's own things are never away with somebody who is
    std::vector<std::pair<uint16_t, int>> dropped;
    const auto kit = one.find("kit");
    if (kit == one.end() || !kit->is_object() || !kit->contains("slots") || !(*kit)["slots"].is_array())
    {
        return dropped;
    }
    Json kept = Json::array();
    for (const Json& slot : (*kit)["slots"])
    {
        const ItemId item = slot.is_array() && slot.size() >= 3 && slot[1].is_string() ? m_items.IdOf(slot[1].get<std::string>()) : kInvalidItem;
        if (item == kInvalidItem)
        {
            continue;
        }
        if (FromLocker(item))
        {
            kept.push_back(slot);
        }
        else
        {
            dropped.emplace_back(static_cast<uint16_t>(item), Whole(slot, 2, 1));
        }
    }
    (*kit)["slots"] = std::move(kept);
    return dropped;
}

std::vector<std::pair<uint16_t, int>> PredationGame::KeepLeaver(const NetHost::Departure& departure)
{
    if (!m_campaignOpen)
    {
        return departure.carried;
    }
    const std::string key = CrewKey(departure.player);
    Json one = KeepPlayer(departure.player, departure.position, departure.yaw, departure.pitch, departure.health, departure.alive, departure.name);
    std::vector<std::pair<uint16_t, int>> dropped;
    if (WorkingAtSite())
    {
        std::map<ItemId, int> had;
        for (const auto& [item, count] : departure.carried)
        {
            had[static_cast<ItemId>(item)] += count;
        }
        one["kit"] = CountedKit(departure.player, std::move(had));
        dropped = PartKit(one);
    }
    else
    {
        // Aboard: into the armoury, for whoever is still here
        std::map<ItemId, int> back;
        for (const auto& [item, count] : departure.carried)
        {
            if (FromLocker(static_cast<ItemId>(item)))
            {
                back[static_cast<ItemId>(item)] += count;
            }
            else
            {
                dropped.emplace_back(item, count);
            }
        }
        Armoury::HandBack(Stock(), m_items, back, {});
        CampaignChanged();
    }
    PRED_LOG_INFO(Gameplay, "{} left {}: {} kept for them, {} thing(s) left where they stood", departure.name, Text(one, "place"),
                  one.contains("kit") ? std::to_string(one["kit"]["slots"].size()) + " slot(s)" : std::string("nothing"), dropped.size());
    m_crewAway[key] = std::move(one);
    return dropped;
}

bool PredationGame::SafeToStand(const glm::vec3& at) const
{
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && glm::distance(creature->Position(), at) < kNoneWithin)
        {
            return false;
        }
    }
    return !m_giant || m_giant->Dead() || glm::distance(m_giant->Position(), at) > kNoGiantWithin;
}

std::optional<glm::vec3> PredationGame::PlaceKept(const nlohmann::json& one) const
{
    const std::optional<glm::vec3> at = ReadPlace(one, "at");
    if (!at.has_value() || Text(one, "place") != (m_map == MapChoice::Facility ? "site" : "ship"))
    {
        return std::nullopt;
    }
    if (m_map == MapChoice::Facility)
    {
        return m_facility.Contains(*at) ? at : std::nullopt;
    }
    const bool field = ShipLanded() && glm::distance(*at, ShipSpec::kOrigin) < 700.0f && std::abs(at->y - ShipSpec::kOrigin.y) < 40.0f;
    return m_map == MapChoice::Ship && (m_ship.Contains(*at) || field) ? at : std::nullopt;
}

void PredationGame::BringBack(uint8_t player)
{
    const std::string key = CrewKey(player);
    const auto away = m_crewAway.find(key);
    if (!m_campaignOpen || away == m_crewAway.end())
    {
        return;
    }
    const Json one = *away;
    m_crewAway.erase(away);
    const bool alive = Flag(one, "alive", true);
    const bool here = Text(one, "place") == (m_map == MapChoice::Facility ? "site" : "ship");
    if (m_map != MapChoice::Facility || !here)
    {
        if (const std::optional<glm::vec3> at = here && alive ? PlaceKept(one) : std::nullopt)
        {
            PutPlayer(player, *at);
        }
        return;
    }
    const std::optional<glm::vec3> at = PlaceKept(one);
    const bool there = at.has_value() && (!alive || SafeToStand(*at));
    if (there)
    {
        PutPlayer(player, *at);
    }
    if (const auto kit = one.find("kit"); alive && kit != one.end() && kit->is_object())
    {
        if (const Json* slots = List(*kit, "slots"))
        {
            for (const Json& slot : *slots)
            {
                if (slot.is_array() && slot.size() >= 3 && slot[1].is_string())
                {
                    m_host.NoteCarried(player, static_cast<uint16_t>(m_items.IdOf(slot[1].get<std::string>())), Whole(slot, 2, 0));
                }
            }
        }
        Json sent = *kit;
        sent["yaw"] = Number(one, "yaw", 0.0f);
        sent["pitch"] = Number(one, "pitch", 0.0f);
        sent["there"] = there;
        m_crewKits[player] = *kit;
        m_host.SendDocument(player, DocumentKind::Kit, sent.dump());
    }
    RestoreSuit(player, one);
    BroadcastSuits();
    const float health = Number(one, "health", PlayerState::kMaxHealth);
    if (!alive)
    {
        // Dead when they left, and still
        m_host.ApplyDamageTo(player, PlayerState::kMaxHealth * 10.0f, "before they left");
        KillPlayer(player, glm::vec3(0.0f));
    }
    else if (health < PlayerState::kMaxHealth)
    {
        m_host.ApplyDamageTo(player, PlayerState::kMaxHealth - std::max(health, 1.0f), "before they left");
    }
    PRED_LOG_INFO(Gameplay, "Player {} is back: {}, {:.0f} health", player, !alive ? "still dead" : there ? "where they were" : "in the shuttle", alive ? health : 0.0f);
}

void PredationGame::PutPlayer(uint8_t player, const glm::vec3& at)
{
    m_host.RespawnPlayer(player, at);
    WorldEventMessage event;
    event.kind = WorldEventKind::PlayerRespawned;
    event.player = player;
    event.position = at;
    m_host.Broadcast(event);
}

void PredationGame::CrewBackAboard()
{
    if (!m_campaignOpen || !IsAuthority())
    {
        return;
    }
    // What was kept for whoever is not here goes back in the armoury
    for (Json& one : m_crewAway)
    {
        if (const auto kit = one.find("kit"); kit != one.end())
        {
            if (const Json* slots = List(*kit, "slots"))
            {
                std::map<ItemId, int> back;
                std::map<ItemId, int> rounds;
                for (const Json& slot : *slots)
                {
                    const ItemId item = slot.is_array() && slot.size() >= 3 && slot[1].is_string() ? m_items.IdOf(slot[1].get<std::string>()) : kInvalidItem;
                    if (item != kInvalidItem)
                    {
                        back[item] += Whole(slot, 2, 0);
                        rounds[item] += std::max(Whole(slot, 3, 0), 0) + std::max(Whole(slot, 4, 0), 0);
                    }
                }
                Armoury::HandBack(Stock(), m_items, back, rounds);
            }
        }
        one = Json{{"name", Text(one, "name")}, {"place", "ship"}, {"alive", true}};
    }
}

void PredationGame::ResumeMoment()
{
    Json moment = std::exchange(m_campaign.moment, Json::object());
    m_crewAway = Json::object();
    if (!m_campaignOpen || !IsAuthority() || !moment.is_object() || !moment.contains("players") || !moment["players"].is_object())
    {
        return;
    }
    Json me;
    for (auto& [key, one] : moment["players"].items())
    {
        if (!one.is_object())
        {
            continue;
        }
        if (key == MyKey() || (me.is_null() && Flag(one, "host", false)))
        {
            me = one;
        }
        else if (!Flag(one, "host", false))
        {
            m_crewAway[key] = one;
        }
    }
    bool working = Text(moment, "map") == "site" && !m_campaign.travel.underway && !m_campaign.landed && m_campaign.body >= 0 && m_campaign.travel.region >= 0 && m_shipReady;
    if (working)
    {
        LoadingPulse();
        ChangeFacility(m_siteToBuild != 0 ? m_siteToBuild : m_facility.Seed());
        m_siteToBuild = 0;
        FinishSite();
        GoToMap(MapChoice::Facility);
        const auto work = moment.find("work");
        working = work != moment.end() && RestoreWork(*work);
        if (working)
        {
            m_faunaAsLeft = true;
        }
        else
        {
            // Not the place it was: the job from its start, everybody in the shuttle
            PRED_LOG_WARN(Gameplay, "The site is not laid out as it was when this was saved: its work starts again");
            me.erase("at");
            PartKit(me);
        }
    }
    if (!working)
    {
        CrewBackAboard();
    }
    if (me.is_object())
    {
        if (const auto kit = me.find("kit"); kit != me.end() && kit->is_object())
        {
            WearKit(*kit);
            if (!working)
            {
                HandInJobThings();
            }
        }
        RestoreSuit(LocalPlayerId(), me);
        const std::optional<glm::vec3> at = PlaceKept(me);
        if (at.has_value())
        {
            RespawnLocalPlayer(*at + glm::vec3(0.0f, 0.02f, 0.0f));
            m_lookYaw = Number(me, "yaw", m_lookYaw);
            m_lookPitch = std::clamp(Number(me, "pitch", 0.0f), -1.5f, 1.5f);
            const auto stance = static_cast<PlayerStance>(std::clamp(static_cast<int>(Number(me, "stance", 0.0f)), 0, static_cast<int>(PlayerStance::Prone)));
            m_crouchToggleState = stance == PlayerStance::Crouching;
            m_proneToggleState = stance == PlayerStance::Prone;
            PlayerState state = m_player.State();
            state.yaw = m_lookYaw;
            state.pitch = m_lookPitch;
            state.stance = state.desiredStance = stance;
            m_player.RestoreState(state);
        }
        if (!Flag(me, "alive", true) && working)
        {
            m_player.ApplyDamage(PlayerState::kMaxHealth * 10.0f, "before this was saved");
            KillPlayer(LocalPlayerId(), glm::vec3(0.0f));
        }
        else
        {
            m_player.State().health = std::clamp(Number(me, "health", PlayerState::kMaxHealth), 1.0f, PlayerState::kMaxHealth);
            m_suitHealthSeen = m_player.State().health;
        }
        PRED_LOG_INFO(Gameplay, "As it was saved: {}, {}", working ? "at the site" : "aboard", at.has_value() ? "where you stood" : "where you arrive");
    }
    // The job's things that somebody not here yet had on them are where they stood
    for (Json& one : m_crewAway)
    {
        const std::optional<glm::vec3> at = PlaceKept(one);
        for (const auto& [item, count] : PartKit(one))
        {
            DropIntoWorld(static_cast<ItemId>(item), count, -1, -1, at.value_or(MissionArrival(1)) + glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f));
        }
    }
    m_autosaveIn = kAutosaveEvery;
}

void PredationGame::UpdateMoment(float dt)
{
    if (m_sessionMode == SessionMode::Host)
    {
        for (const NetHost::KitTold& told : m_host.TakeKits())
        {
            Json kit = Json::parse(told.text, nullptr, false);
            if (kit.is_object())
            {
                m_crewKits[told.player] = std::move(kit);
            }
        }
    }
    if (!m_campaignOpen || m_screen != Screen::Playing)
    {
        return;
    }
    if (m_sessionMode == SessionMode::Client)
    {
        m_kitTellIn -= dt;
        if (m_kitTellIn <= 0.0f)
        {
            m_kitTellIn = kKitTold;
            if (std::string kit = MyKit().dump(); kit != m_kitTold)
            {
                m_client.SendKit(kit);
                m_kitTold = std::move(kit);
            }
        }
        return;
    }
    // Every few minutes, not in the middle of anything filmed or with nobody left to go on
    m_autosaveIn -= dt;
    if (m_autosaveIn <= 0.0f && !m_cine.Active() && m_player.State().alive && !m_faunaPending)
    {
        m_autosaveIn = kAutosaveEvery;
        SaveCampaign(true, "every few minutes");
    }
}

void PredationGame::ForgetMoment()
{
    m_crewAway = nlohmann::json::object();
    m_crewKeys.clear();
    m_crewKits.clear();
    m_kitTold.clear();
    m_autosaveIn = kAutosaveEvery;
}

} // namespace pred
