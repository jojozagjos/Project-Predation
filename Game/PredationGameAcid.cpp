// Standing in what burns: acid and lava, what they do to anybody in them, and the fumes off an acid lake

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
using Liquid = SiteMap::Look::Liquid;
constexpr float kAcidBurn = 8.0f;      // a second, standing in it
constexpr float kAcidClings = 3.0f;    // seconds it goes on after they are out
constexpr float kFumeCell = 9.0f;      // metres
constexpr float kFumesSeen = 85.0f;
const glm::vec3 kFume{0.72f, 0.74f, 0.4f};

float Unit()
{
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}

float Part(int x, int z, uint32_t salt)
{
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(z) * 668265263u + salt * 2147483647u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16u)) & 0xFFFFu) / 65535.0f;
}
} // namespace

void PredationGame::ClearBurns()
{
    for (auto& [id, burn] : m_liquidBurns)
    {
        m_app->GetAudio().Stop(burn.hiss);
    }
    m_liquidBurns.clear();
    m_fumeCells.clear();
    m_fumesFound = false;
}

void PredationGame::UpdateLiquidBurns(float dt)
{
    const Liquid liquid = WaterLand().GetLook().liquid;
    if (!WaterLand().Built() || (liquid != Liquid::Acid && liquid != Liquid::Lava))
    {
        if (!m_liquidBurns.empty())
        {
            ClearBurns();
        }
        return;
    }
    AudioEngine& audio = m_app->GetAudio();
    const auto person = [&](uint8_t id, const glm::vec3& at, bool alive)
    {
        LiquidBurn& burn = m_liquidBurns[id];
        const float surface = WaterLand().Terrain().WaterSurface(at.x, at.z);
        // Over the feet
        const float depth = WaterLand().Contains(at) ? std::min(WaterLand().Terrain().WaterDepth(at.x, at.z), surface - at.y) : 0.0f;
        const bool in = alive && depth > (liquid == Liquid::Acid ? 0.05f : 0.02f);
        burn.on = in ? std::min(burn.on + dt * 1.5f, 1.0f) : std::max(burn.on - dt / kAcidClings, 0.0f);
        if (IsAuthority() && alive)
        {
            if (liquid == Liquid::Lava)
            {
                burn.owed += in ? dt * (35.0f + 150.0f * std::min(depth, 1.0f)) : 0.0f;
            }
            else
            {
                burn.owed += dt * kAcidBurn * (in ? 1.0f + 0.6f * std::min(depth, 1.0f) : burn.on * 0.6f);
            }
            if (burn.owed >= 4.0f)
            {
                ApplyPlayerDamage(id, burn.owed, kNoKiller, glm::vec3(0.0f, -1.0f, 0.0f), liquid == Liquid::Lava ? "lava" : "acid");
                burn.owed = 0.0f;
            }
        }
        if (liquid != Liquid::Acid)
        {
            return;
        }
        // It hisses, froths up round the legs and smokes off them, and goes on smoking a while after
        const bool heard = burn.on > 0.02f && glm::distance(m_renderEye, at) < 30.0f;
        if (heard && burn.hiss == kInvalidVoice)
        {
            AudioEngine::PlayDesc desc;
            desc.sound = Sounds("World/gas_leak").Pick();
            desc.position = at;
            desc.loop = true;
            desc.gain = 0.0f;
            desc.pitch = 1.55f;
            desc.nearDistance = 1.5f;
            desc.farDistance = 24.0f;
            burn.hiss = desc.sound != kInvalidSound ? audio.Play(desc) : kInvalidVoice;
        }
        else if (!heard && burn.hiss != kInvalidVoice)
        {
            audio.Stop(burn.hiss);
            burn.hiss = kInvalidVoice;
        }
        if (!heard)
        {
            return;
        }
        audio.SetVoicePosition(burn.hiss, at + glm::vec3(0.0f, 0.3f, 0.0f));
        audio.SetVoiceGain(burn.hiss, 0.55f * burn.on * (in ? 1.0f : 0.6f));
        burn.puff += dt * (in ? 26.0f : 14.0f * burn.on);
        while (burn.puff >= 1.0f)
        {
            burn.puff -= 1.0f;
            const float round = Unit() * 6.2831853f;
            const glm::vec3 out{std::cos(round), 0.0f, std::sin(round)};
            if (in && Unit() < 0.72f)
            {
                if (Unit() < 0.09f)
                {
                    AddRipple({at.x, surface, at.z}, 0.2f);
                }
                m_particles.Emit(glm::vec3(at.x, surface + 0.015f, at.z) + out * (0.16f + 0.2f * Unit()), glm::vec3(0.0f, 1.0f, 0.0f) + out * 0.3f, 1, Particles::AcidFroth(), surface);
            }
            else
            {
                const float up = in ? surface - at.y + 0.05f : 0.75f * Unit();
                m_particles.Emit(at + glm::vec3(0.0f, up, 0.0f) + out * 0.14f, glm::vec3(0.0f, 1.0f, 0.0f), 1, Particles::AcidSmoke());
            }
        }
    };
    if (m_cameraMode != CameraMode::Fly || m_liquidBurns.count(LocalPlayerId()) != 0)
    {
        person(LocalPlayerId(), m_player.State().position, m_player.State().alive);
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.id != LocalPlayerId())
        {
            person(remote.id, remote.position, remote.alive);
        }
    }
}

void PredationGame::AcidFumes(std::vector<Sprite>& out, const glm::vec3& eye)
{
    if (!WaterLand().Built() || WaterLand().GetLook().liquid != Liquid::Acid)
    {
        return;
    }
    const SiteTerrain& terrain = WaterLand().Terrain();
    if (!m_fumesFound)
    {
        m_fumesFound = true;
        const int across = static_cast<int>(terrain.Extent() / kFumeCell);
        for (int z = 0; z < across; ++z)
        {
            for (int x = 0; x < across; ++x)
            {
                const glm::vec2 at = terrain.Min() + (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + glm::vec2(0.2f + 0.6f * Part(x, z, 1u), 0.2f + 0.6f * Part(x, z, 2u))) * kFumeCell;
                if (terrain.WaterDepth(at.x, at.y) > 0.2f)
                {
                    m_fumeCells.emplace_back(at.x, terrain.WaterSurface(at.x, at.y), at.y);
                }
            }
        }
    }
    const Environment& light = m_scene.GetEnvironment();
    const glm::vec3 lit = light.ambientSky * 0.9f + light.ambientGround * 0.3f + light.sunColor * std::max(light.sunIntensity, 0.0f) * 0.35f;
    const double seconds = std::fmod(m_campaign.clock, 86400.0);
    const glm::vec3 wind{light.wind.x, 0.0f, light.wind.y};
    for (size_t i = 0; i < m_fumeCells.size(); ++i)
    {
        const glm::vec3& from = m_fumeCells[i];
        const float away = glm::distance(eye, from);
        if (away > kFumesSeen)
        {
            continue;
        }
        const float fog = std::clamp((away - light.fogStart) / std::max(light.fogEnd - light.fogStart, 1.0f), 0.0f, 1.0f);
        const float fade = 1.0f - glm::smoothstep(kFumesSeen * 0.6f, kFumesSeen, away);
        for (int k = 0; k < 3; ++k)
        {
            const int cell = static_cast<int>(i) * 3 + k;
            const float life = 9.0f + 5.0f * Part(cell, 0, 3u);
            const double cycle = seconds / life + Part(cell, 0, 4u);
            const float t = static_cast<float>(cycle - std::floor(cycle));
            const int again = static_cast<int>(std::fmod(std::floor(cycle), 4096.0));
            const float round = Part(cell, again, 5u) * 6.2831853f;
            // Lying on the lake, drawn out along it, lifting a little as it thins
            Sprite sprite;
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.2f + 0.75f * t;
            sprite.turn = round + 0.35f * t;
            sprite.size = 3.2f + 6.5f * t;
            sprite.at = from + glm::vec3(std::cos(round), 0.0f, std::sin(round)) * (3.5f * Part(cell, again, 6u)) + wind * (t * life * 0.09f) + glm::vec3(0.0f, sprite.size * 0.2f + 1.1f * t * t, 0.0f);
            sprite.colour = glm::mix(kFume * lit * 0.95f, light.fogColor, fog);
            // None of it in the eye itself
            sprite.alpha = 0.66f * fade * glm::smoothstep(0.0f, 0.25f, t) * (1.0f - glm::smoothstep(0.45f, 1.0f, t)) * glm::smoothstep(1.0f, 5.0f, glm::distance(eye, sprite.at));
            out.push_back(sprite);
        }
    }
}

} // namespace pred
