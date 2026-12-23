// The power in a site's buildings, each fed by its breaker box, put out by what lives there and switched back on by hand,
// and the things of the crew's a creature carries off

#include "Engine/Core/Log.h"
#include "Game/Mission/Mission.h"
#include "Game/Mission/SiteSystems.h"
#include "Game/PredationGame.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace pred
{
namespace
{
constexpr float kBetweenCuts = 200.0f; // seconds, whichever building

// A mission's own things, and what opens a door, are never carried off
bool Takes(const ItemDefinition& item)
{
    constexpr std::array<std::string_view, 12> kTakes{"medkit", "battery", "flare", "radio", "multitool", "circuit_tester", "motion_tracker", "salvage_motor", "salvage_pump", "salvage_core", "res_crystal", "sidearm"};
    return std::find(kTakes.begin(), kTakes.end(), item.key) != kTakes.end();
}
} // namespace

void PredationGame::BuildPower()
{
    ClearPower();
    if (!m_facility.Built())
    {
        return;
    }
    const SiteSystems systems = SiteSystems::Survey(m_facility.Plan());
    for (const SiteSystems::Power& power : systems.power)
    {
        PowerSwitch one;
        one.building = power.building;
        one.circuits = power.circuits;
        const FacilityLayout& building = m_facility.Plan().buildings[static_cast<size_t>(power.building)];
        if (power.circuits.empty() || !BreakerPanel(building, one.at, one.yaw))
        {
            continue;
        }
        // A mission's own board does for its building
        one.board = m_missionPlan.Valid() && m_missionPlan.building == power.building && m_missionPlan.powerOut;
        if (!one.board)
        {
            one.box = m_missionProps.AddBox(m_scene, m_app->GetMeshes(), &m_app->GetTextures(), m_app->GetPhysics(), m_interactions, one.at, one.yaw,
                                            kSwitchPayload + static_cast<int>(m_switches.size()));
        }
        m_switches.push_back(std::move(one));
    }
}

void PredationGame::ClearPower()
{
    m_switches.clear();
    m_nextPowerCut = 0.0f;
    m_taken.clear();
}

bool PredationGame::PowerCut(int building) const
{
    return std::any_of(m_switches.begin(), m_switches.end(), [&](const PowerSwitch& one) { return one.building == building && one.off; });
}

void PredationGame::UpdatePower(float dt)
{
    for (PowerSwitch& one : m_switches)
    {
        if (one.board)
        {
            // Back on by its board
            if (one.off && m_mission.powered && IsAuthority())
            {
                one.off = false;
                PowerIsBack(one.building);
            }
            continue;
        }
        m_missionProps.ShowBox(m_scene, m_interactions, one.box, one.off, static_cast<float>(m_lightClock), dt);
        if (!AtSite() || (m_missionPlan.Valid() && one.building == m_missionPlan.building))
        {
            continue; // ShowMission has its lamps
        }
        for (const int circuit : one.circuits)
        {
            if (m_levelLights.Powered(circuit) == one.off)
            {
                m_levelLights.SetPowered(circuit, !one.off);
            }
        }
    }
    CarryTaken();
}

void PredationGame::ShowPowerCut(int building, bool off, bool quiet)
{
    for (PowerSwitch& one : m_switches)
    {
        if (one.building != building || one.off == off)
        {
            continue;
        }
        one.off = off;
        if (!quiet)
        {
            PlayNamed("World/breaker", one.at, 1.0f, off ? 0.7f : 1.0f);
            PlayNamed("World/switch", one.at, 0.8f, off ? 0.6f : 1.0f);
        }
    }
}

void PredationGame::SendPowerCut(int building, bool off, int to)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::PowerCut;
    event.index = static_cast<uint16_t>(building);
    event.flag = off;
    event.quiet = to >= 0;
    if (to >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(to), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::SendPowerTo(int player)
{
    for (const PowerSwitch& one : m_switches)
    {
        if (one.off)
        {
            SendPowerCut(one.building, true, player);
        }
    }
}

bool PredationGame::CanCutPower(const PowerSwitch& one) const
{
    if (one.off || m_creatureClock < m_nextPowerCut)
    {
        return false;
    }
    const bool mission = m_missionPlan.Valid() && one.building == m_missionPlan.building;
    return !mission || (m_mission.powered && m_mission.fed && m_mission.stage != MissionState::Stage::None && m_mission.stage != MissionState::Stage::Over);
}

bool PredationGame::CutPower(int building, int by)
{
    for (PowerSwitch& one : m_switches)
    {
        if (one.building != building || !CanCutPower(one))
        {
            continue;
        }
        m_nextPowerCut = m_creatureClock + kBetweenCuts;
        if (m_missionPlan.Valid() && building == m_missionPlan.building)
        {
            m_mission.powered = false;
            if (one.board)
            {
                m_mission.boardMain = false;
            }
        }
        ShowPowerCut(building, true, false);
        SendPowerCut(building, true);
        PRED_LOG_INFO(Gameplay, "The power in building {} put out by {}", building, by < 0 ? std::string("the console") : "creature " + std::to_string(by));
        return true;
    }
    return false;
}

bool PredationGame::RestorePower(int index, int player)
{
    if (index < 0 || index >= static_cast<int>(m_switches.size()) || !m_switches[static_cast<size_t>(index)].off || m_switches[static_cast<size_t>(index)].board)
    {
        return false;
    }
    PowerSwitch& one = m_switches[static_cast<size_t>(index)];
    if (m_missionPlan.Valid() && one.building == m_missionPlan.building)
    {
        m_mission.powered = true;
    }
    ShowPowerCut(one.building, false, false);
    MakeNoise(NoiseKind::Item, one.at, NoiseReach::kDoor, player);
    PRED_LOG_INFO(Gameplay, "Player {} switched the power in building {} back on", player, one.building);
    PowerIsBack(one.building);
    return true;
}

void PredationGame::PowerIsBack(int building)
{
    SendPowerCut(building, false);
    // The lights coming on wakes what sleeps under them
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && creature->Brain().Asleep() && BuildingOf(creature->Position()) == building)
        {
            creature->Brain().WakeUp(m_creatureClock, "the lights came on");
        }
    }
}

void PredationGame::SensePower(CreatureSenses& senses, const std::vector<SensedPlayer>& players) const
{
    for (const PowerSwitch& one : m_switches)
    {
        CreatureSenses::Switch felt;
        felt.building = one.building;
        felt.at = one.at - glm::vec3(0.0f, MissionSpec::kBreakerHeight, 0.0f) + glm::vec3(-std::sin(one.yaw), 0.0f, -std::cos(one.yaw)) * 0.75f;
        felt.panel = one.at;
        felt.on = CanCutPower(one);
        felt.people = std::any_of(players.begin(), players.end(), [&](const SensedPlayer& player) { return player.alive && BuildingOf(player.feet) == one.building; });
        senses.switches.push_back(felt);
    }
}

void PredationGame::SenseThings(CreatureSenses& senses, const Creature& creature) const
{
    const auto carried = m_taken.find(creature.NetId());
    senses.carrying = carried != m_taken.end() ? carried->second : -1;
    const std::vector<WorldObjects::Pickup>& pickups = m_world.Pickups();
    for (size_t i = 0; i < pickups.size() && m_map == MapChoice::Facility; ++i)
    {
        const WorldObjects::Pickup& pickup = pickups[i];
        const ItemDefinition* item = pickup.alive ? m_items.Get(pickup.item) : nullptr;
        if (item == nullptr || pickup.slide >= 0.0f || !Takes(*item) || !pickup.body.IsValid())
        {
            continue;
        }
        const glm::vec3 at = m_app->GetPhysics().GetTransform(pickup.body).position;
        const bool held = std::any_of(m_taken.begin(), m_taken.end(), [&](const auto& one) { return one.second == static_cast<int>(i); });
        if (held || glm::distance(at, creature.Position()) > 32.0f || glm::distance(at, m_facility.Plan().landing) < 14.0f)
        {
            continue;
        }
        senses.things.push_back({static_cast<int>(i), at});
    }
}

void PredationGame::HandleThings(const Creature& creature, const CreatureIntent& intent)
{
    if (intent.putOut >= 0)
    {
        CutPower(intent.putOut, creature.NetId());
    }
    if (intent.take >= 0 && !m_taken.contains(creature.NetId()))
    {
        const WorldObjects::Pickup* pickup = m_world.GetPickup(intent.take);
        if (pickup != nullptr && pickup->alive && glm::distance(m_app->GetPhysics().GetTransform(pickup->body).position, creature.Position()) < 3.5f)
        {
            m_taken[creature.NetId()] = intent.take;
            PRED_LOG_INFO(AI, "Creature {} picks something up ({})", creature.NetId(), m_items.Get(pickup->item)->name);
        }
    }
    const auto carried = m_taken.find(creature.NetId());
    if (carried != m_taken.end() && (intent.putDown || creature.Brain().Current() != Behavior::Bait || !creature.Alive()))
    {
        PRED_LOG_INFO(AI, "Creature {} puts it down", creature.NetId());
        m_taken.erase(carried);
    }
}

void PredationGame::CarryTaken()
{
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        creature->Bear(m_taken.contains(creature->NetId()));
    }
    PhysicsWorld& physics = m_app->GetPhysics();
    for (auto it = m_taken.begin(); it != m_taken.end();)
    {
        const WorldObjects::Pickup* pickup = m_world.GetPickup(it->second);
        const auto holder = std::find_if(m_creatures.begin(), m_creatures.end(), [&](const std::unique_ptr<Creature>& one) { return one->NetId() == it->first; });
        if (pickup == nullptr || !pickup->alive || holder == m_creatures.end() || !(*holder)->Alive())
        {
            it = m_taken.erase(it);
            continue;
        }
        // In its mouth
        Transform at = physics.GetTransform(pickup->body);
        at.position = (*holder)->MouthAt();
        at.rotation = glm::angleAxis((*holder)->Yaw() + glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
        physics.SetTransform(pickup->body, at);
        physics.SetLinearVelocity(pickup->body, glm::vec3(0.0f));
        physics.SetAngularVelocity(pickup->body, glm::vec3(0.0f));
        ++it;
    }
}

} // namespace pred
