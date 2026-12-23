// A refinery's leaking gas: heard, seen, and set off

#include "Engine/Core/Log.h"
#include "Game/PredationGame.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr float kPlayerHurt = 64.0f; // in a room full of it
constexpr float kCreatureHurt = 170.0f;
constexpr float kReaches = 4.0f; // metres past the room, out of its doors
constexpr float kHeard = 90.0f;

float Unit()
{
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}
} // namespace

void PredationGame::BuildGas()
{
    ClearGas();
    ClearBurns();
    if (m_facility.Built() && !m_facility.GetLook().airless)
    {
        for (const GasLeak& leak : GasLeak::Of(m_facility.Plan()))
        {
            m_gas.push_back({leak});
            PRED_LOG_INFO(Gameplay, "Gas leaking at {:.1f} {:.1f} {:.1f}, a room {:.0f} by {:.0f} m", leak.at.x, leak.at.y, leak.at.z, leak.max.x - leak.min.x, leak.max.z - leak.min.z);
        }
    }
}

void PredationGame::ClearGas()
{
    for (Gas& gas : m_gas)
    {
        m_app->GetAudio().Stop(gas.hiss);
    }
    m_gas.clear();
}

void PredationGame::GasSpark(const glm::vec3& at, int by)
{
    if (!IsAuthority())
    {
        return;
    }
    for (size_t i = 0; i < m_gas.size(); ++i)
    {
        const GasLeak& leak = m_gas[i].leak;
        if (leak.Inside(at) && leak.Thick(m_campaign.clock) >= GasLeak::kLights)
        {
            LightGas(static_cast<int>(i), by);
        }
    }
}

void PredationGame::LightGas(int index, int by)
{
    const GasLeak leak = m_gas[static_cast<size_t>(index)].leak;
    const float thick = leak.Thick(m_campaign.clock);
    PRED_LOG_INFO(Gameplay, "Gas {} lit by {}, {:.0f}% full", index, by, thick * 100.0f);
    ShowGasLit(index, thick);
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::GasLit;
        event.index = static_cast<uint16_t>(index);
        event.amount = thick;
        m_host.Broadcast(event);
    }
    const auto share = [&](const glm::vec3& at)
    {
        const float off = glm::distance(at, glm::clamp(at, leak.min, leak.max));
        return off <= 0.05f ? 1.0f : off < kReaches && !m_app->GetPhysics().RayCastStatic(leak.at, glm::normalize(at - leak.at), glm::distance(at, leak.at) - 0.3f) ? 0.5f * (1.0f - off / kReaches) : 0.0f;
    };
    const auto burn = [&](uint8_t id, const glm::vec3& feet, bool alive)
    {
        const float hurt = alive ? share(feet + glm::vec3(0.0f, 1.0f, 0.0f)) * thick * kPlayerHurt : 0.0f;
        if (hurt > 1.0f)
        {
            ApplyPlayerDamage(id, hurt, kNoKiller, glm::normalize(feet - leak.at + glm::vec3(0.0f, 0.01f, 0.0f)), "fire");
        }
    };
    burn(LocalPlayerId(), m_player.State().position, m_player.State().alive);
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id != LocalPlayerId())
            {
                burn(remote.id, remote.position, remote.alive);
            }
        }
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const float hurt = creature->Alive() ? share(glm::mix(creature->Position(), creature->Eye(), 0.6f)) * thick * kCreatureHurt : 0.0f;
        if (hurt > 1.0f)
        {
            CreatureHurt(*creature, hurt, by, leak.at, BodyHandle{}, "burnt");
            if (creature->Alive())
            {
                Alight& alight = m_alight[creature->NetId()];
                alight.left = std::max(alight.left, 2.5f);
                alight.by = by;
                alight.from = leak.at;
            }
        }
    }
    // Every pane it leans on
    for (int window = 0; window < m_facility.WindowCount(); ++window)
    {
        const FacilityMap::Glass* glass = m_facility.Window(window);
        if (glass != nullptr && !glass->tough && !glass->broken && leak.Inside(glass->centre, 0.6f))
        {
            BreakWindow(window, glass->centre, glm::normalize(glass->centre - leak.Middle()) * 9.0f, by);
        }
    }
    MakeNoise(NoiseKind::Gunshot, leak.Middle(), kHeard, by);
}

void PredationGame::ShowGasLit(int index, float thick)
{
    if (index < 0 || index >= static_cast<int>(m_gas.size()))
    {
        return;
    }
    Gas& gas = m_gas[static_cast<size_t>(index)];
    gas.leak.lit = m_campaign.clock;
    gas.burst = 0.0f;
    gas.burstThick = thick;
    PlayNamed("World/gas_burst", gas.leak.Middle(), 1.0f, 1.0f);
    const float away = glm::distance(m_renderEye, gas.leak.Middle());
    m_tremor = std::max(m_tremor, 0.9f * thick * std::clamp(1.0f - away / 30.0f, 0.0f, 1.0f));
    // Its seal goes on burning, and a patch or two of the floor
    m_flames.Light({gas.leak.at.x, gas.leak.min.y + 0.02f, gas.leak.at.z}, {0.0f, 1.0f, 0.0f}, 9.0f);
    for (int k = 0; k < 3; ++k)
    {
        const float u = 0.2f + 0.6f * Unit();
        const float v = 0.2f + 0.6f * Unit();
        m_flames.Light({glm::mix(gas.leak.min.x, gas.leak.max.x, u), gas.leak.min.y + 0.02f, glm::mix(gas.leak.min.z, gas.leak.max.z, v)}, {0.0f, 1.0f, 0.0f}, 3.0f + 3.0f * Unit());
    }
}

void PredationGame::SendGasTo(int player)
{
    for (size_t i = 0; m_sessionMode == SessionMode::Host && i < m_gas.size(); ++i)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::GasLit;
        event.index = static_cast<uint16_t>(i);
        event.amount = m_gas[i].leak.Thick(m_campaign.clock);
        event.quiet = true;
        if (player >= 0)
        {
            m_host.SendTo(static_cast<uint8_t>(player), event);
        }
        else
        {
            m_host.Broadcast(event);
        }
    }
}

void PredationGame::HearGas(int index, float thick, bool quiet)
{
    if (!quiet)
    {
        ShowGasLit(index, thick);
    }
    else if (index >= 0 && index < static_cast<int>(m_gas.size()))
    {
        // Only how full it is by now
        m_gas[static_cast<size_t>(index)].leak.lit = m_campaign.clock - static_cast<double>(thick * GasLeak::kFills);
    }
}

void PredationGame::GatherGasLights(std::vector<PunctualLight>& lights) const
{
    for (const Gas& gas : m_gas)
    {
        if (gas.burst > 0.9f)
        {
            continue;
        }
        PunctualLight light;
        light.position = glm::mix(gas.leak.at, gas.leak.Middle(), 0.6f);
        light.color = {1.0f, 0.62f, 0.28f};
        light.intensity = 60.0f * gas.burstThick * std::min(gas.burst * 12.0f, 1.0f) * std::pow(1.0f - gas.burst / 0.9f, 2.0f);
        light.range = 26.0f;
        light.innerAngle = 180.0f;
        light.outerAngle = 180.0f;
        light.sourceRadius = 1.2f;
        light.bounce = 0.2f;
        lights.push_back(light);
    }
}

void PredationGame::UpdateGas(float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    for (size_t i = 0; i < m_gas.size(); ++i)
    {
        Gas& gas = m_gas[i];
        gas.burst += dt;
        const bool near = glm::distance(m_renderEye, gas.leak.at) < 26.0f;
        if (near && gas.hiss == kInvalidVoice)
        {
            AudioEngine::PlayDesc desc;
            desc.sound = Sounds("World/gas_leak").Pick();
            desc.position = gas.leak.at;
            desc.loop = true;
            desc.gain = 0.5f;
            desc.nearDistance = 1.2f;
            desc.farDistance = 20.0f;
            gas.hiss = desc.sound != kInvalidSound ? audio.Play(desc) : kInvalidVoice;
        }
        else if (!near && gas.hiss != kInvalidVoice)
        {
            audio.Stop(gas.hiss);
            gas.hiss = kInvalidVoice;
        }
        if (!IsAuthority() || gas.leak.Thick(m_campaign.clock) < GasLeak::kLights)
        {
            continue;
        }
        // Anything alight in there: a flare, somebody's or thrown, a fire on the floor
        const auto inside = [&](const glm::vec3& at) { return gas.leak.Inside(at); };
        int by = -1;
        bool lit = std::any_of(m_flames.Patches().begin(), m_flames.Patches().end(), [&](const Flames::Patch& patch) { return inside(patch.at + patch.normal * 0.2f); });
        for (const BurningFlare& flare : m_burningFlares)
        {
            lit = lit || (flare.spent <= 0.0f && inside(m_app->GetPhysics().GetTransform(flare.body).position));
        }
        for (const auto& [player, burner] : m_burners)
        {
            if (inside(burner.from) || inside(burner.to))
            {
                lit = true;
                by = player;
            }
        }
        for (const auto& [player, held] : m_flareHeldBy)
        {
            if (glm::vec3 at{0.0f}; PlayerPositionIfKnown(player, at) && inside(at + glm::vec3(0.0f, 1.0f, 0.0f)))
            {
                lit = true;
                by = player;
            }
        }
        if (m_flareBurn > 0.0f && inside(m_player.State().position + glm::vec3(0.0f, 1.0f, 0.0f)))
        {
            lit = true;
            by = LocalPlayerId();
        }
        if (lit)
        {
            LightGas(static_cast<int>(i), by);
        }
    }
}

void PredationGame::GasSprites(std::vector<Sprite>& out) const
{
    for (const Gas& gas : m_gas)
    {
        gas.leak.Haze(m_campaign.clock, m_renderEye, [this](const glm::vec3& at) { return AirLight(at); }, out);
        if (gas.burst < GasLeak::kBurst)
        {
            gas.leak.Burst(gas.burst, gas.burstThick, out);
        }
    }
}
} // namespace pred
