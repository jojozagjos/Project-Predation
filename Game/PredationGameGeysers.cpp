// Geysers: heard, felt and got away from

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
constexpr float kTick = 0.5f;
constexpr float kScald = 38.0f; // health a second, in the water going up
constexpr float kRain = 5.0f;   // and under it coming down
constexpr float kHeard = 160.0f;

// What it does to a body there, health a second
float Scald(const Vents::Vent& vent, const Vents::Blow& blow, const glm::vec3& at)
{
    if (blow.jet < 0.15f)
    {
        return 0.0f;
    }
    const float out = glm::length(glm::vec2(at.x - vent.at.x, at.z - vent.at.z));
    const float up = at.y - vent.at.y;
    if (up < -2.0f || up > Vents::JetHeight(vent) * blow.jet)
    {
        return 0.0f;
    }
    return out < Vents::JetReach(vent) ? kScald : out < Vents::JetReach(vent) + 2.6f ? kRain * blow.jet : 0.0f;
}
} // namespace

void PredationGame::UpdateGeysers(float dt)
{
    const std::vector<Vents::Vent>& vents = m_facility.GetVents();
    if (!m_facility.Built() || std::none_of(vents.begin(), vents.end(), [](const Vents::Vent& vent) { return vent.every > 0.0f; }))
    {
        return;
    }
    const double clock = m_campaign.clock;
    const PlayerState& own = m_player.State();
    m_geyserRounds.resize(vents.size(), -1);
    m_geyserTick += dt;
    const bool tick = m_geyserTick >= kTick;
    m_geyserTick = tick ? 0.0f : m_geyserTick;
    for (size_t v = 0; v < vents.size(); ++v)
    {
        const Vents::Vent& vent = vents[v];
        const Vents::Blow blow = Vents::Blowing(vent, clock);
        if (blow.boil <= 0.0f && blow.jet <= 0.0f)
        {
            continue;
        }
        const float away = glm::distance(m_renderEye, vent.at);
        if (m_geyserRounds[v] != blow.round)
        {
            m_geyserRounds[v] = blow.round;
            if (blow.age < 0.5f && away < kHeard)
            {
                PlayNamed("World/geyser", vent.at + glm::vec3(0.0f, 1.0f, 0.0f), 1.0f, 1.0f);
            }
        }
        if (blow.jet <= 0.0f)
        {
            m_tremor = std::max(m_tremor, 0.12f * blow.boil * std::clamp(1.0f - away / 14.0f, 0.0f, 1.0f));
            continue;
        }
        m_tremor = std::max(m_tremor, 0.3f * blow.jet * std::clamp(1.0f - away / 22.0f, 0.0f, 1.0f));
        // Thrown up off it, and out
        if (own.alive && m_mySeat < 0 && m_cameraMode != CameraMode::Fly && Scald(vent, blow, own.position) >= kScald && own.position.y < vent.at.y + 3.0f)
        {
            glm::vec3 out{own.position.x - vent.at.x, 0.0f, own.position.z - vent.at.z};
            const float far = glm::length(out);
            out = far > 0.05f ? out / far : glm::vec3(1.0f, 0.0f, 0.0f);
            PlayerState& state = m_player.State();
            state.velocity.y = std::max(state.velocity.y, 7.0f * blow.jet);
            state.velocity += out * (18.0f * dt);
        }
        if (!tick || !IsAuthority())
        {
            continue;
        }
        const auto scald = [&](uint8_t id, const glm::vec3& at, bool alive)
        {
            const float hurt = alive && !m_facility.Indoors(at) ? Scald(vent, blow, at) : 0.0f;
            if (hurt > 0.0f)
            {
                ApplyPlayerDamage(id, hurt * kTick, kNoKiller, {0.0f, 1.0f, 0.0f}, "steam");
            }
        };
        scald(LocalPlayerId(), own.position, own.alive);
        if (m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : m_host.Remotes())
            {
                if (remote.id != LocalPlayerId())
                {
                    scald(remote.id, remote.position, remote.alive);
                }
            }
        }
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            const float hurt = creature->Alive() ? Scald(vent, blow, creature->Position()) : 0.0f;
            if (hurt > 0.0f)
            {
                CreatureHurt(*creature, hurt * kTick, -1, vent.at, BodyHandle{}, "scalded");
            }
        }
    }
}

float PredationGame::VentWarmth(const glm::vec3& at) const
{
    float warm = 0.0f;
    for (const Vents::Vent& vent : m_facility.GetVents())
    {
        warm = std::max(warm, 1.0f - glm::smoothstep(2.0f, 8.0f, glm::distance(at, vent.at)));
    }
    return warm;
}

} // namespace pred
