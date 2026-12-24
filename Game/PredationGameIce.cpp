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
    {
        std::vector<glm::vec3> feet;
        if (m_player.State().alive && m_mySeat < 0 && m_cameraMode != CameraMode::Fly)
        {
            feet.push_back(m_player.State().position);
        }
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id != LocalPlayerId() && remote.alive)
            {
                feet.push_back(remote.position);
            }
        }
        m_facility.UpdateIce(m_scene, dt, feet);
    }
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
                place.ice.Strike({at.x, at.z});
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

int PredationGame::AddShotIce(const glm::vec2& at, float reach)
{
    // Rounded the same on every machine
    return m_facility.ShootIce(glm::round(at * 8.0f) / 8.0f, std::round(reach * 16.0f) / 16.0f);
}

void PredationGame::HitIce(const ShotResult& hit, float damage)
{
    std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
    const glm::vec2 at{hit.position.x, hit.position.z};
    int struck = -1;
    for (size_t k = 0; k < places.size(); ++k)
    {
        const ThinIce& ice = places[k].ice;
        const float off = glm::distance(ice.at, at);
        if (ice.Open())
        {
            // The edge of a hole only chips
            if (off < ice.reach + 0.5f)
            {
                return;
            }
        }
        else if (ice.Inside(at) || off < ice.reach * 0.8f)
        {
            struck = static_cast<int>(k);
        }
    }
    if (struck < 0)
    {
        // The harder it is hit, the more of it may go, never two the same
        float reach = std::clamp((0.3f + 1.2f * Unit() * Unit()) * (0.7f + damage / 60.0f), 0.3f, 1.7f);
        const auto deep = [&](const glm::vec2& p) { return m_facility.Terrain().WaterDepth(p.x, p.y); };
        if (deep(at) < 0.7f)
        {
            return;
        }
        for (const SiteMap::IcePlace& place : places)
        {
            reach = std::min(reach, glm::distance(place.ice.at, at) - place.ice.reach - 0.35f);
        }
        for (int k = 0; k < 8; ++k)
        {
            const float a = 0.7854f * static_cast<float>(k);
            reach = deep(at + glm::vec2(std::cos(a), std::sin(a)) * (reach + 0.3f)) < 0.4f ? reach * 0.6f : reach;
        }
        if (reach < 0.25f || (struck = AddShotIce(at, reach)) < 0)
        {
            return;
        }
        if (m_sessionMode == SessionMode::Host)
        {
            const ThinIce& made = places[static_cast<size_t>(struck)].ice;
            WorldEventMessage event;
            event.kind = WorldEventKind::IceShot;
            event.position = {made.at.x, hit.position.y, made.at.y};
            event.amount = made.reach * 2.0f;
            m_host.Broadcast(event);
        }
    }
    ThinIce& ice = places[static_cast<size_t>(struck)].ice;
    ice.Strike(at);
    const float needs = 45.0f + 45.0f * ice.reach * (places[static_cast<size_t>(struck)].shot ? 1.0f : 0.6f);
    ice.strain = std::min(ice.strain + damage / needs, 1.0f);
    Burst(hit.position + glm::vec3(0.0f, 0.02f, 0.0f), {0.0f, 1.0f, 0.0f}, 5, Particles::Chips({0.75f, 0.84f, 0.9f}));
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
        event.position = {place.ice.at.x + place.ice.struck.x, m_facility.Terrain().WaterLevel(), place.ice.at.y + place.ice.struck.y};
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
        // Not down a hole smaller than it is
        if (creature->Capabilities().eye.y * 0.5f < place.ice.reach && place.ice.Inside(at) && std::abs(creature->Position().y - middle.y) < 0.6f)
        {
            const glm::vec2 bank = place.ice.Bank(at, 1.2f);
            creature->TakeDamage(creature->MaxHealth() * 0.15f, -1, middle, m_creatureClock);
            creature->Plunge({bank.x, middle.y, bank.y});
        }
    }
    m_windowsNavIn = place.ice.reach > 0.5f ? 0.6f : m_windowsNavIn;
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
    m_facility.OpenIce(m_scene, m_app->GetPhysics(), index, quiet, !quiet);
    if (quiet)
    {
        return;
    }
    const float reach = place.ice.reach;
    const float big = std::clamp(reach / 2.4f, 0.0f, 1.0f);
    PlayNamed("World/ice_break", middle, glm::mix(0.6f, 1.0f, big), glm::mix(1.3f, 0.94f, big) + 0.12f * Unit());
    const int spots = 2 + static_cast<int>(7.0f * big);
    for (int k = 0; k < spots; ++k)
    {
        const float a = 6.2831853f * Unit();
        const float out = std::sqrt(Unit()) * reach * 0.85f;
        const glm::vec3 at = middle + glm::vec3(std::cos(a) * out, 0.02f, std::sin(a) * out);
        m_splashes.Emit(at, (0.4f + 0.5f * Unit()) * glm::mix(0.55f, 1.0f, big), glm::vec3(0.8f, 0.85f, 0.9f));
        Burst(at, {0.0f, 1.0f, 0.0f}, 3, Particles::Chips({0.75f, 0.84f, 0.9f}));
        AddRipple(at, 0.5f + 0.5f * Unit(), 0.3f * Unit());
    }
    const float away = glm::distance(m_renderEye, middle);
    m_tremor = std::max(m_tremor, std::clamp(1.0f - away / (reach * 3.0f), 0.0f, 0.7f) * big);
}

void PredationGame::SendIceTo(int player)
{
    const std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
    for (size_t k = 0; k < places.size(); ++k)
    {
        if (places[k].shot && m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::IceShot;
            event.position = {places[k].ice.at.x, m_facility.Terrain().WaterLevel(), places[k].ice.at.y};
            event.amount = places[k].ice.reach * 2.0f;
            if (player >= 0)
            {
                m_host.SendTo(static_cast<uint8_t>(player), event);
            }
            else
            {
                m_host.Broadcast(event);
            }
        }
        if (places[k].shown > 0.0f)
        {
            ShareIce(static_cast<int>(k), player, true);
        }
    }
}

std::vector<glm::vec4> PredationGame::IceNear() const
{
    // The nearest as many as are drawn; one that was shot by its reach below nought
    std::vector<const SiteMap::IcePlace*> places;
    for (const SiteMap::IcePlace& place : m_facility.Ice())
    {
        places.push_back(&place);
    }
    const glm::vec2 eye{m_renderEye.x, m_renderEye.z};
    std::sort(places.begin(), places.end(), [&](const SiteMap::IcePlace* a, const SiteMap::IcePlace* b) { return glm::distance(a->ice.at, eye) < glm::distance(b->ice.at, eye); });
    places.resize(std::min(places.size(), static_cast<size_t>(WaterRenderer::kMostRipples)));
    std::vector<glm::vec4> near;
    for (const SiteMap::IcePlace* place : places)
    {
        near.push_back({place->ice.at.x, place->ice.at.y, place->shot ? -place->ice.reach : place->ice.reach, place->drawn});
    }
    return near;
}

} // namespace pred
