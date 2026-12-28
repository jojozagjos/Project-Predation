// Two kinds of mission on survey ground

#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Game/PredationGameShared.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
glm::vec3 PredationGame::HighGround() const
{
    // Out among the site's open ground
    const SitePlan& plan = m_facility.Plan();
    const glm::vec2 middle = glm::vec2(plan.origin.x, plan.origin.z) + glm::vec2(plan.size * 0.5f);
    const glm::vec2 pad{plan.landing.x, plan.landing.z};
    glm::vec3 best = m_missionPlan.markers.empty() ? glm::vec3(middle.x, plan.origin.y, middle.y) : m_missionPlan.markers.front();
    float highest = -1.0e9f;
    // A rock or anything else standing where its mast lies, its cell sits or somebody works at it
    const auto crowded = [this](const glm::vec3& at)
    {
        for (int k = 0; k < 25; ++k)
        {
            const float round = static_cast<float>(k % 12) * glm::two_pi<float>() / 12.0f;
            const float out = k == 24 ? 0.0f : k < 12 ? 1.2f : 2.6f;
            const glm::vec3 over = at + glm::vec3(std::cos(round) * out, 6.0f, std::sin(round) * out);
            const float ground = m_facility.Terrain().Height(over.x, over.z);
            if (const RayHit hit = m_app->GetPhysics().RayCastStatic(over, {0.0f, -1.0f, 0.0f}, 12.0f); hit && hit.position.y > ground + 0.25f)
            {
                return true;
            }
        }
        return false;
    };
    uint32_t h = m_facility.Seed() * 2654435761u + 0x8EAC0u;
    for (int k = 0; k < 64; ++k)
    {
        h ^= h << 13;
        h ^= h >> 17;
        h ^= h << 5;
        const float angle = static_cast<float>(h & 0xFFFFu) / 65535.0f * glm::two_pi<float>();
        const float out = (0.1f + 0.35f * static_cast<float>((h >> 16) & 0xFFFFu) / 65535.0f) * plan.size;
        const glm::vec2 at = middle + glm::vec2(std::cos(angle), std::sin(angle)) * out;
        if (plan.InBuilding(at, 6.0f) || glm::distance(at, pad) < 30.0f || m_facility.Terrain().WaterDepth(at.x, at.y) > 0.0f)
        {
            continue;
        }
        const float y = m_facility.Terrain().Height(at.x, at.y);
        if (y > highest && !crowded({at.x, y, at.y}))
        {
            highest = y;
            best = glm::vec3(at.x, y, at.y);
        }
    }
    return best;
}

void PredationGame::PutBeaconParts()
{
    if (m_missionPlan.kind != MissionPlan::Kind::Beacon)
    {
        return;
    }
    for (size_t k = 0; k < m_beaconItems.size(); ++k)
    {
        PutInCrate(m_beaconItems[k], k);
    }
    const glm::vec3 at = m_missionPlan.markers.empty() ? glm::vec3(0.0f) : m_missionPlan.markers.front();
    PRED_LOG_INFO(Gameplay, "Mission: a beacon to set up at {:.1f} {:.1f} {:.1f}, aimed {} deg and {} up; its parts in the crate in the shuttle", at.x, at.y, at.z,
                  m_missionPlan.aimBearing * 360 / MissionSpec::kAimSteps, m_missionPlan.aimTilt * 10);
}

bool PredationGame::PerformBeaconInteraction(int control, uint8_t player)
{
    const int next = MissionRules::NextBeaconPart(m_mission);
    const ItemId part = next < MissionSpec::kBeaconParts ? m_beaconItems[static_cast<size_t>(next)] : kInvalidItem;
    const bool carrying = control == MissionRules::kBeaconFit && part != kInvalidItem && Carries(player, part);
    const MissionRules::Worked worked = MissionRules::WorkBeacon(m_mission, m_missionPlan, control, carrying);
    if (worked == MissionRules::Worked::Nothing || m_missionPlan.markers.empty())
    {
        return false;
    }
    const glm::vec3 at = m_missionPlan.markers.front() + glm::vec3(0.0f, 1.4f, 0.0f);
    if (control == MissionRules::kBeaconFit)
    {
        SpendItem(player, part);
        ShareSound("World/crate_close", at, 0.8f);
        MakeNoise(NoiseKind::Item, at, 18.0f, player);
        PRED_LOG_INFO(Gameplay, "Player {} fitted the beacon's {}", player, next == 0 ? "mast" : next == 1 ? "dish" : "power cell");
    }
    else
    {
        ShareSound("World/switch", at, control == MissionRules::kBeaconSwitch ? 0.7f : 0.4f);
    }
    if (worked == MissionRules::Worked::Done)
    {
        ShareSound("World/terminal_done", at, 0.9f);
        PRED_LOG_INFO(Gameplay, "The beacon is on and aimed");
    }
    BroadcastMission();
    return true;
}

bool PredationGame::PerformSampleInteraction(int control, uint8_t player)
{
    const bool carrying = Carries(player, m_drillItem);
    const int cores = m_coreItem == kInvalidItem         ? 0
                      : player == LocalPlayerId()        ? m_inventory.CountOf(m_coreItem)
                      : m_sessionMode == SessionMode::Host ? m_host.CarriedCount(player, static_cast<uint16_t>(m_coreItem))
                                                         : 0;
    const MissionState before = m_mission;
    const MissionRules::Worked worked = MissionRules::WorkSamples(m_mission, m_missionPlan, control, carrying, std::min(cores, 1));
    if (worked == MissionRules::Worked::Nothing)
    {
        return false;
    }
    const int site = control < MissionSpec::kSampleSites ? control : before.drillAt - 1;
    const glm::vec3 foot = site >= 0 && site < static_cast<int>(m_missionPlan.markers.size()) ? m_missionPlan.markers[static_cast<size_t>(site)] : glm::vec3(0.0f);
    const glm::vec3 head = foot + glm::vec3(0.0f, 1.3f, 0.0f);
    if (control < MissionSpec::kSampleSites)
    {
        // Set up on the outcrop
        SpendItem(player, m_drillItem);
        ShareSound("World/crate_close", foot + glm::vec3(0.0f, 0.8f, 0.0f), 0.7f);
        MakeNoise(NoiseKind::Item, foot, 12.0f, player);
        PRED_LOG_INFO(Gameplay, "Player {} set the core drill up on outcrop {}", player, site);
    }
    else if (control == MissionRules::kDrillMotor)
    {
        ShareSound("World/switch", head, 0.6f);
        PRED_LOG_INFO(Gameplay, "Player {} switched the core drill {}", player, m_mission.motor ? "on" : "off");
    }
    else if (control == MissionRules::kDrillFeed)
    {
        // The bit biting into the rock
        m_drillCoolIn = MissionSpec::kDrillCoolSeconds;
        if (worked == MissionRules::Worked::Tripped)
        {
            ShareSound("World/spark", head, 0.9f);
            ShareSound("World/breaker", head, 0.8f);
            MakeNoise(NoiseKind::Door, foot, 32.0f, player);
            PRED_LOG_INFO(Gameplay, "Player {} fed the core drill too fast: its bit is bound", player);
        }
        else
        {
            ShareSound("World/door_bash", foot + glm::vec3(0.0f, 0.8f, 0.0f), 0.55f);
            MakeNoise(NoiseKind::Door, foot, 28.0f, player);
        }
    }
    else if (control == MissionRules::kDrillCore)
    {
        ShareSound("World/crate_open", head, 0.6f);
        HandTo(player, m_coreItem, foot + glm::vec3(0.0f, 1.0f, 0.0f));
        PRED_LOG_INFO(Gameplay, "Player {} took a core from outcrop {} ({} taken, {} in the cold case)", player, site, std::popcount(static_cast<unsigned>(m_mission.cored)),
                      std::popcount(static_cast<unsigned>(m_mission.cased)));
    }
    else if (control == MissionRules::kDrillPack)
    {
        HandTo(player, m_drillItem, foot + glm::vec3(0.9f, 0.3f, 0.4f));
        ShareSound("World/crate_close", foot + glm::vec3(0.0f, 0.8f, 0.0f), 0.7f);
        PRED_LOG_INFO(Gameplay, "Player {} packed the core drill up", player);
    }
    else if (control == MissionRules::kColdCase)
    {
        const glm::vec3 at = m_missionProps.ColdCaseAt();
        for (int spent = std::popcount(static_cast<unsigned>(m_mission.cased)) - std::popcount(static_cast<unsigned>(before.cased)); spent > 0; --spent)
        {
            SpendItem(player, m_coreItem);
        }
        ShareSound("World/crate_close", at, 0.7f);
        if (worked == MissionRules::Worked::Done)
        {
            ShareSound("World/terminal_done", at, 0.9f);
        }
        PRED_LOG_INFO(Gameplay, "Player {} put cores in the cold case ({} of {})", player, std::popcount(static_cast<unsigned>(m_mission.cased)),
                      m_missionPlan.markers.size());
    }
    BroadcastMission();
    return true;
}

void PredationGame::UpdateSamples(float dt)
{
    // The drill's bit cooling a step at a time since it was last fed
    if (m_missionPlan.kind != MissionPlan::Kind::Samples || !IsAuthority() || m_mission.stage != MissionState::Stage::Find)
    {
        return;
    }
    m_drillCoolIn -= dt;
    if (m_drillCoolIn <= 0.0f)
    {
        m_drillCoolIn = MissionSpec::kDrillCoolSeconds;
        const bool bound = m_mission.bound;
        if (MissionRules::CoolDrill(m_mission))
        {
            if (bound && !m_mission.bound && m_mission.drillAt != 0)
            {
                ShareSound("World/terminal_beep", m_missionPlan.markers[static_cast<size_t>(m_mission.drillAt - 1)] + glm::vec3(0.0f, 1.3f, 0.0f), 0.5f);
                PRED_LOG_INFO(Gameplay, "The core drill's bit has cooled and come free");
            }
            BroadcastMission();
        }
    }
}

} // namespace pred
