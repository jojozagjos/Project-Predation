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
        NoticeLights(building, false, by);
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
    NoticeLights(building, true, -1);
}

void PredationGame::NoticeLights(int building, bool on, int by)
{
    const auto one = std::find_if(m_switches.begin(), m_switches.end(), [&](const PowerSwitch& each) { return each.building == building; });
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && creature->NetId() != by && BuildingOf(creature->Position()) == building)
        {
            creature->Brain().OnLights(on, one != m_switches.end() ? one->at : creature->Position(), m_creatureClock);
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

bool PredationGame::ReachesTo(const Creature& creature, const glm::vec3& at) const
{
    // From its chest and from low down, over whatever the thing lies against
    const glm::vec3 to = at + glm::vec3(0.0f, 0.12f, 0.0f);
    // A shut door is no part of the walls
    const glm::vec2 a{creature.Position().x, creature.Position().z};
    const glm::vec2 way = glm::vec2(to.x, to.z) - a;
    for (const WorldObjects::Door& door : m_world.Doors())
    {
        if (std::abs(door.angle - door.closedYaw) > 0.35f || std::abs(door.hinge.y - at.y) > 2.5f)
        {
            continue;
        }
        const glm::vec3 panel = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(door.panelOffset.x * 2.0f, 0.0f, door.panelOffset.z * 2.0f);
        const glm::vec2 across{panel.x, panel.z};
        const glm::vec2 from = glm::vec2(door.hinge.x, door.hinge.z) - a;
        const float turned = way.x * across.y - way.y * across.x;
        if (std::abs(turned) < 1e-4f)
        {
            continue;
        }
        const float t = (from.x * across.y - from.y * across.x) / turned;
        const float u = (from.x * way.y - from.y * way.x) / turned;
        if (t > 0.0f && t < 1.0f && u > 0.0f && u < 1.0f)
        {
            return false;
        }
    }
    for (const float up : {1.0f, 0.35f})
    {
        const glm::vec3 from = creature.Position() + glm::vec3(0.0f, up, 0.0f);
        const float apart = glm::distance(from, to);
        if (apart < 0.2f || !m_app->GetPhysics().RayCastStatic(from, (to - from) / apart, apart - 0.05f))
        {
            return true;
        }
    }
    return false;
}

void PredationGame::SenseThings(CreatureSenses& senses, const Creature& creature) const
{
    const auto carried = m_taken.find(creature.NetId());
    senses.carrying = carried != m_taken.end() && carried->second.has ? carried->second.pickup : -1;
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
        const bool held = std::any_of(m_taken.begin(), m_taken.end(), [&](const auto& one) { return one.second.pickup == static_cast<int>(i) && (one.second.has || one.first != creature.NetId()); });
        const bool walled = glm::distance(at, creature.Position()) < 4.5f && !ReachesTo(creature, at);
        if (held || walled || glm::distance(at, creature.Position()) > 32.0f || glm::distance(at, m_facility.Plan().landing) < 14.0f)
        {
            continue;
        }
        senses.things.push_back({static_cast<int>(i), at});
    }
}

Transform PredationGame::HeldBy(const Creature& creature, const ItemDefinition& item, float& thick)
{
    thick = std::min({item.size.x, item.size.y, item.size.z});
    // By its handle, when the rest is more than it closes on easily
    const bool byHandle = item.handle && (creature.Handed() || thick > creature.Mouthful() * 0.6f);
    thick = byHandle ? 0.02f : thick;
    return creature.Held(item.size, byHandle ? item.handle : std::nullopt);
}

void PredationGame::HandleThings(Creature& creature, const CreatureIntent& intent)
{
    if (intent.putOut >= 0)
    {
        CutPower(intent.putOut, creature.NetId());
    }
    const PhysicsWorld& physics = m_app->GetPhysics();
    auto carried = m_taken.find(creature.NetId());
    if (carried == m_taken.end())
    {
        const WorldObjects::Pickup* pickup = intent.take >= 0 && creature.Alive() ? m_world.GetPickup(intent.take) : nullptr;
        if (pickup != nullptr && pickup->alive && glm::distance(physics.GetTransform(pickup->body).position, creature.Position()) < 3.5f &&
            ReachesTo(creature, physics.GetTransform(pickup->body).position))
        {
            m_taken[creature.NetId()].pickup = intent.take;
            creature.Reach(physics.GetTransform(pickup->body).position);
        }
        return;
    }
    Taken& taken = carried->second;
    const WorldObjects::Pickup* pickup = m_world.GetPickup(taken.pickup);
    const bool about = creature.Alive() && (taken.kept || intent.keep);
    if (pickup == nullptr || !pickup->alive)
    {
        m_taken.erase(carried);
        return;
    }
    if (!taken.has)
    {
        const Transform lies = physics.GetTransform(pickup->body);
        const ItemDefinition* item = m_items.Get(pickup->item);
        float thick = 0.0f;
        const float apart = glm::distance(lies.position, HeldBy(creature, *item, thick).position);
        if (about && creature.Reached() >= 0.5f && apart < 0.3f + 0.5f * std::max({item->size.x, item->size.y, item->size.z}))
        {
            taken.has = true;
            taken.from = lies;
            PRED_LOG_INFO(AI, "Creature {} picks something up ({})", creature.NetId(), item->name);
        }
        else if (!about || creature.Reached() >= 0.7f)
        {
            PRED_LOG_INFO(AI, "Creature {} leaves it lying, {:.2f} m from its grip, {:.2f} m from it, {:.2f} through{}", creature.NetId(), apart, glm::distance(lies.position, creature.Position()),
                          creature.Reached(), about ? "" : ", no longer after it");
            creature.StopReaching();
            m_taken.erase(carried);
        }
        return;
    }
    if (intent.putDown && !taken.layingDown && creature.Alive())
    {
        taken.layingDown = true;
        creature.Reach(creature.Before());
    }
    // Set down, or dropped there and then
    if (taken.layingDown ? creature.Reached() >= 0.5f || !creature.Alive() : !about)
    {
        PRED_LOG_INFO(AI, "Creature {} {}", creature.NetId(), taken.layingDown ? "puts it down" : "drops it");
        m_app->GetPhysics().SetLinearVelocity(pickup->body, taken.layingDown ? glm::vec3(0.0f) : creature.Velocity() * 0.7f);
        m_taken.erase(carried);
    }
}

void PredationGame::CarryTaken()
{
    PhysicsWorld& physics = m_app->GetPhysics();
    std::erase_if(m_taken,
                  [&](const auto& one)
                  { return std::none_of(m_creatures.begin(), m_creatures.end(), [&](const std::unique_ptr<Creature>& creature) { return creature->NetId() == one.first && creature->Alive(); }); });
    for (const auto& [id, taken] : m_taken)
    {
        const WorldObjects::Pickup* pickup = m_world.GetPickup(taken.pickup);
        if (taken.has && pickup != nullptr && pickup->alive)
        {
            physics.SetLinearVelocity(pickup->body, glm::vec3(0.0f));
            physics.SetAngularVelocity(pickup->body, glm::vec3(0.0f));
        }
    }
}

void PredationGame::PlaceTaken(float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const auto found = m_taken.find(creature->NetId());
        const WorldObjects::Pickup* pickup = found != m_taken.end() ? m_world.GetPickup(found->second.pickup) : nullptr;
        const ItemDefinition* item = pickup != nullptr && pickup->alive ? m_items.Get(pickup->item) : nullptr;
        if (item == nullptr)
        {
            creature->Bear(0.0f, false);
            continue;
        }
        Taken& taken = found->second;
        float thick = 0.0f;
        Transform at = HeldBy(*creature, *item, thick);
        creature->Bear(thick, taken.has);
        if (!taken.has)
        {
            continue;
        }
        taken.eased = std::min(taken.eased + dt / 0.18f, 1.0f);
        const float s = taken.eased * taken.eased * (3.0f - 2.0f * taken.eased);
        at.position = glm::mix(taken.from.position, at.position, s);
        at.rotation = glm::normalize(glm::slerp(taken.from.rotation, at.rotation, s));
        if (IsAuthority())
        {
            physics.SetTransform(pickup->body, at);
        }
        m_world.ShowPickup(m_scene, taken.pickup, at);
    }
}

} // namespace pred
