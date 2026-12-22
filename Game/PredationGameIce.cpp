// The thin ice of a frozen lake or sea: loaded, cracked and broken by whoever is on it

#include "Engine/Core/Log.h"
#include "Game/PredationGame.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace pred
{
namespace
{
constexpr float kIceHeard = 30.0f;
// Its cracks go in jumps, this many in all
constexpr float kJumps = 8.0f;

float Unit()
{
    return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
}

// How a body's weight comes on it: spread out lying down, thrown on to it running
float LoadOf(PlayerStance stance, float speed)
{
    const float spread = stance == PlayerStance::Prone ? 0.2f : stance == PlayerStance::Crouching ? 0.65f : 1.0f;
    return spread * (1.0f + 0.7f * glm::smoothstep(3.0f, 6.0f, speed));
}
}

void PredationGame::UpdateIce(float dt)
{
    if (!m_facility.Built() || m_facility.Ice().empty())
    {
        return;
    }
    m_facility.UpdateIce(m_scene, dt);
    if (!IsAuthority())
    {
        return;
    }
    std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
    const float level = m_facility.Terrain().WaterLevel();
    const auto bear = [&](const glm::vec3& at, float load)
    {
        if (std::abs(at.y - level) > 0.3f)
        {
            return;
        }
        for (SiteMap::IcePlace& place : places)
        {
            if (!place.ice.Open() && place.ice.Inside({at.x, at.z}))
            {
                place.ice.Bear(load, dt);
            }
        }
    };
    std::vector<glm::vec3> people;
    const auto person = [&](int id, const glm::vec3& at, const glm::vec3& velocity, PlayerStance stance, bool grounded)
    {
        people.push_back(at);
        bool& before = m_iceFeet[id];
        // Landing on it is as much as standing there for a second and a half
        const float landed = grounded && !before ? 1.5f / std::max(dt, 1.0e-3f) : 0.0f;
        before = grounded;
        if (grounded)
        {
            bear(at, LoadOf(stance, glm::length(glm::vec2(velocity.x, velocity.z))) + landed);
        }
    };
    const PlayerState& own = m_player.State();
    if (own.alive && m_mySeat < 0 && m_cameraMode != CameraMode::Fly)
    {
        person(LocalPlayerId(), own.position, own.velocity, own.stance, own.grounded);
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id != LocalPlayerId() && remote.alive)
            {
                person(remote.id, remote.position, remote.velocity, remote.stance, remote.grounded);
            }
        }
    }
    // What hunts out there weighs on it as well, once somebody is near enough to see
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const glm::vec3 at = creature->Position();
        const bool near = std::any_of(people.begin(), people.end(), [&](const glm::vec3& who) { return glm::distance(who, at) < 30.0f; });
        if (near && creature->Alive() && creature->Clinging() == Creature::Cling::Floor)
        {
            const float tall = creature->Capabilities().eye.y;
            bear(at, std::clamp(tall * tall * 0.5f, 0.15f, 2.2f));
        }
    }
    for (size_t k = 0; k < places.size(); ++k)
    {
        const SiteMap::IcePlace& place = places[k];
        if (place.ice.Open() ? place.shown < 1.0f : std::floor(place.ice.strain * kJumps) > std::floor(place.shown * kJumps + 0.01f))
        {
            ShareIce(static_cast<int>(k), -1, false);
        }
    }
}

void PredationGame::ShareIce(int index, int player, bool quiet)
{
    const SiteMap::IcePlace& place = m_facility.Ice()[static_cast<size_t>(index)];
    const float strain = place.ice.Open() ? 1.0f : std::floor(place.ice.strain * kJumps) / kJumps;
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::IceCracked;
        event.index = static_cast<uint16_t>(index);
        event.amount = strain;
        event.quiet = quiet;
        if (player >= 0)
        {
            m_host.SendTo(static_cast<uint8_t>(player), event);
        }
        else
        {
            m_host.Broadcast(event);
        }
    }
    if (quiet)
    {
        return;
    }
    const glm::vec3 middle{place.ice.at.x, m_facility.Terrain().WaterLevel(), place.ice.at.y};
    ShowIce(index, strain, false);
    if (strain < 1.0f)
    {
        MakeNoise(NoiseKind::Impact, middle, kIceHeard * 0.5f, -1);
        return;
    }
    MakeNoise(NoiseKind::Impact, middle, kIceHeard, -1);
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const glm::vec2 at{creature->Position().x, creature->Position().z};
        if (place.ice.Inside(at) && std::abs(creature->Position().y - middle.y) < 0.6f)
        {
            const glm::vec2 bank = place.ice.Bank(at, 1.2f);
            creature->TakeDamage(creature->MaxHealth() * 0.15f, -1, middle, m_creatureClock);
            creature->Plunge({bank.x, middle.y, bank.y});
        }
    }
    m_windowsNavIn = 0.6f;
    PRED_LOG_INFO(Gameplay, "The ice went at {:.1f} {:.1f}", middle.x, middle.z);
}

void PredationGame::ShowIce(int index, float strain, bool quiet)
{
    std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
    if (index < 0 || index >= static_cast<int>(places.size()))
    {
        return;
    }
    SiteMap::IcePlace& place = places[static_cast<size_t>(index)];
    if (place.shown >= 1.0f)
    {
        return;
    }
    if (!IsAuthority())
    {
        place.ice.strain = strain;
    }
    place.shown = strain;
    const glm::vec3 middle{place.ice.at.x, m_facility.Terrain().WaterLevel(), place.ice.at.y};
    if (strain < 1.0f)
    {
        if (!quiet && strain > 0.0f)
        {
            PlayNamed("World/ice_crack", middle, 0.45f + 0.5f * strain, 0.92f + 0.16f * Unit());
        }
        return;
    }
    m_facility.OpenIce(m_scene, m_app->GetPhysics(), index, quiet);
    if (quiet)
    {
        return;
    }
    PlayNamed("World/ice_break", middle, 1.0f, 0.94f + 0.12f * Unit());
    const float reach = place.ice.reach;
    for (int k = 0; k < 9; ++k)
    {
        const float a = 6.2831853f * Unit();
        const float out = std::sqrt(Unit()) * reach * 0.85f;
        const glm::vec3 at = middle + glm::vec3(std::cos(a) * out, 0.02f, std::sin(a) * out);
        m_splashes.Emit(at, 0.4f + 0.5f * Unit(), glm::vec3(0.8f, 0.85f, 0.9f));
        Burst(at, {0.0f, 1.0f, 0.0f}, 3, Particles::Chips({0.75f, 0.84f, 0.9f}));
        AddRipple(at, 0.5f + 0.5f * Unit(), 0.3f * Unit());
    }
    const float away = glm::distance(m_renderEye, middle);
    m_tremor = std::max(m_tremor, std::clamp(1.0f - away / (reach * 3.0f), 0.0f, 0.7f));
}

void PredationGame::SendIceTo(int player)
{
    const std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
    for (size_t k = 0; k < places.size(); ++k)
    {
        if (places[k].shown > 0.0f)
        {
            ShareIce(static_cast<int>(k), player, true);
        }
    }
}

std::vector<glm::vec4> PredationGame::IceNear() const
{
    std::vector<glm::vec4> near;
    for (const SiteMap::IcePlace& place : m_facility.Ice())
    {
        if (near.size() < static_cast<size_t>(WaterRenderer::kMostRipples))
        {
            near.push_back({place.ice.at.x, place.ice.at.y, place.ice.reach, place.drawn});
        }
    }
    return near;
}

} // namespace pred
