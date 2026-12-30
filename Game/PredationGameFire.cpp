#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr float kFloorBurns = 7.0f;     // seconds
constexpr float kWallBurns = 3.0f;
constexpr float kStaysAlight = 4.0f;    // a creature, once out of it
constexpr float kBurnRate = 12.0f;      // a second
constexpr float kPlayerBurnRate = 14.0f;
constexpr float kTick = 0.5f;           // between one hurt and the next
constexpr float kPuffLasts = 0.17f;     // a burner is still going, this long after its last
constexpr float kHeard = 32.0f;
constexpr float kLit = 12.0f;

float DistanceToSegment(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, float& along)
{
    const glm::vec3 way = b - a;
    const float length = std::max(glm::length(way), 1.0e-4f);
    along = std::clamp(glm::dot(p - a, way / length), 0.0f, length);
    return glm::distance(p, a + way / length * along);
}

} // namespace

bool PredationGame::Drowned(const glm::vec3& at) const
{
    return m_swimWaterSet && m_swimWater.depth(at) > 0.0f && at.y < m_swimWater.SurfaceAt(at);
}

void PredationGame::FlamePuff(uint8_t player, const WeaponDefinition& weapon, const glm::vec3& from, const glm::vec3& origin, const glm::vec3& to, bool surface,
                              const glm::vec3& normal, BodyHandle body)
{
    const glm::vec3 way = to - origin;
    const float reach = glm::length(way);
    if (reach < 1.0e-3f)
    {
        return;
    }
    m_flames.Puff(from, to, surface, normal);
    Burner& burner = m_burners[player];
    burner.left = kPuffLasts;
    burner.from = from;
    burner.to = to;

    // What it sets alight, a wider stream the further it has gone
    const auto light = [&](uint16_t key)
    {
        Alight& alight = m_alight[key];
        alight.left = kStaysAlight;
        alight.by = player;
        alight.from = origin;
        alight.owed += weapon.damage;
    };
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const glm::vec3 middle = glm::mix(creature->Position(), creature->Eye(), 0.6f);
        float along = 0.0f;
        const float off = DistanceToSegment(middle, origin, to, along);
        if (creature->Owns(body) || (off < 0.45f + 0.07f * along && !m_app->GetPhysics().RayCastStatic(origin, glm::normalize(middle - origin), std::max(glm::distance(middle, origin) - 0.3f, 0.05f))))
        {
            light(creature->NetId());
        }
    }
    if (m_giant && !m_giant->Dead() && body.IsValid() && m_giant->Owns(body))
    {
        light(kGiantAlight);
        m_alight[kGiantAlight].at = to;
        m_alight[kGiantAlight].body = body;
    }

    // And where it lands, or falls
    if (surface)
    {
        if (!Smothered(to))
        {
            m_flames.Light(to, normal, normal.y > 0.5f ? kFloorBurns : kWallBurns);
        }
    }
    if (!surface || normal.y <= 0.5f)
    {
        const glm::vec3 over = surface ? to + normal * 0.3f : to;
        if (const RayHit floor = m_app->GetPhysics().RayCastStatic(over, {0.0f, -1.0f, 0.0f}, 5.0f); floor && !Smothered(floor.position))
        {
            m_flames.Light(floor.position, floor.normal, kFloorBurns);
        }
    }
}

void PredationGame::BurnThings(float dt)
{
    // Whoever stands in it
    const auto inFire = [&](const glm::vec3& feet, float radius) { return m_flames.Under(feet, radius) != nullptr; };
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && inFire(creature->Position(), 0.4f))
        {
            Alight& alight = m_alight[creature->NetId()];
            alight.left = std::max(alight.left, kStaysAlight * 0.5f);
        }
    }
    for (auto it = m_alight.begin(); it != m_alight.end();)
    {
        Alight& alight = it->second;
        alight.left -= dt;
        Creature* creature = nullptr;
        for (const std::unique_ptr<Creature>& other : m_creatures)
        {
            if (it->first == other->NetId())
            {
                creature = other.get();
            }
        }
        const bool giant = it->first == kGiantAlight && m_giant && !m_giant->Dead();
        if (alight.left <= 0.0f || (creature == nullptr && !giant) || (creature != nullptr && Smothered(creature->Eye())))
        {
            it = m_alight.erase(it);
            continue;
        }
        alight.owed += kBurnRate * dt;
        alight.tick += dt;
        if (alight.tick >= kTick)
        {
            if (IsAuthority())
            {
                if (giant)
                {
                    m_giant->TakeDamage(alight.owed, alight.by, m_creatureClock, alight.body);
                }
                else if (creature->Alive())
                {
                    CreatureHurt(*creature, alight.owed, alight.by, alight.by >= 0 ? alight.from : creature->Position(), BodyHandle{}, "burnt");
                }
            }
            alight.tick = 0.0f;
            alight.owed = 0.0f;
        }
        if (creature != nullptr)
        {
            if (alight.placed)
            {
                m_flames.Carry(it->first + 1u, creature->Position() - alight.was);
            }
            alight.was = creature->Position();
            alight.placed = true;
        }
        // Tongues of it up the body
        alight.licks += dt * 110.0f;
        for (; alight.licks >= 1.0f; alight.licks -= 1.0f)
        {
            const auto unit = [] { return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); };
            const glm::vec3 stray{unit() - 0.5f, unit() - 0.5f, unit() - 0.5f};
            const glm::vec3 at = giant ? alight.at : creature->OnBody(unit());
            m_flames.Lick(at + stray * (giant ? 1.4f : 0.3f), giant ? 0.6f : 0.21f, giant ? glm::vec3(0.0f) : creature->Velocity(), giant ? 0u : it->first + 1u);
        }
        ++it;
    }
    if (!IsAuthority())
    {
        return;
    }
    const auto burnPlayer = [&](uint8_t id, const glm::vec3& feet, bool alive)
    {
        float& owed = m_fireBurns[id];
        owed = alive && inFire(feet, 0.15f) ? owed + kPlayerBurnRate * dt : 0.0f;
        if (owed >= kPlayerBurnRate * kTick)
        {
            ApplyPlayerDamage(id, owed, kNoKiller, {0.0f, -1.0f, 0.0f}, "fire");
            owed = 0.0f;
        }
    };
    burnPlayer(LocalPlayerId(), m_player.State().position, m_player.State().alive);
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        burnPlayer(remote.id, remote.position, remote.alive);
    }
}

void PredationGame::UpdateWreckFires(float dt)
{
    if (!m_facility.Built() || m_map != MapChoice::Facility || m_facility.Plan().burns.empty())
    {
        return;
    }
    const PhysicsWorld& physics = m_app->GetPhysics();
    m_wreckFireIn -= dt;
    if (m_wreckFireIn <= 0.0f)
    {
        m_wreckFireIn = 1.0f;
        constexpr float kNear = 90.0f;
        for (const glm::vec3& fire : m_facility.WreckFires())
        {
            bool near = glm::distance(fire, m_renderEye) < kNear;
            for (const RemotePlayerView& remote : RemotePlayers())
            {
                near = near || glm::distance(fire, PlayerPosition(remote.id)) < kNear;
            }
            if (!near || Smothered(fire))
            {
                continue;
            }
            // On top of whatever lies there
            const RayHit on = physics.RayCastStatic(fire + glm::vec3(0.0f, 9.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 12.0f);
            m_flames.Light(on ? on.position : fire, {0.0f, 1.0f, 0.0f}, 3.0f);
        }
    }
    m_wreckSparkIn -= dt;
    if (m_wreckSparkIn <= 0.0f)
    {
        m_wreckSparkIn = 0.9f + 3.2f * Random01();
        const SitePlan::Hull& hull = m_facility.Plan().hull;
        if (glm::distance(hull.dockLow, m_renderEye) < 35.0f)
        {
            // About the top of the hole torn in it
            const glm::vec3 along = hull.ship != nullptr ? hull.turn * glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 at = hull.dockLow + along * (1.5f * (2.0f * Random01() - 1.0f)) + glm::vec3(0.0f, 2.1f + 0.4f * Random01(), 0.0f);
            m_particles.Emit(at, {0.0f, -1.0f, 0.0f}, 8 + static_cast<int>(Random01() * 12.0f), Particles::Sparks());
            PlayNamed("World/spark", at, 0.35f, 0.85f + 0.3f * Random01(), true);
        }
    }
}

void PredationGame::UpdateFire(float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    UpdateWreckFires(dt);
    m_flames.Update(dt);
    BurnThings(dt);

    const auto loop = [&](VoiceId& voice, const char* sound, const glm::vec3& at, float gain, float pitch, float farDistance)
    {
        if (voice == kInvalidVoice)
        {
            AudioEngine::PlayDesc desc;
            desc.sound = Sounds(sound).Pick();
            desc.position = at;
            desc.loop = true;
            desc.gain = gain;
            desc.pitch = pitch;
            desc.nearDistance = 2.0f;
            desc.farDistance = farDistance;
            voice = desc.sound != kInvalidSound ? audio.Play(desc) : kInvalidVoice;
        }
        audio.SetVoicePosition(voice, at);
        audio.SetVoiceGain(voice, gain);
    };
    const auto quiet = [&](VoiceId& voice)
    {
        audio.Stop(voice);
        voice = kInvalidVoice;
    };
    for (auto it = m_burners.begin(); it != m_burners.end();)
    {
        Burner& burner = it->second;
        burner.left -= dt;
        if (burner.left <= 0.0f)
        {
            quiet(burner.roar);
            quiet(burner.hiss);
            it = m_burners.erase(it);
            continue;
        }
        if (burner.roar == kInvalidVoice)
        {
            PlayNamed("Weapons/flamethrower_flame_start", burner.from, 0.8f, 1.0f, true);
        }
        loop(burner.roar, "Weapons/flame", burner.from, 0.9f, 1.0f, 60.0f);
        loop(burner.hiss, "Weapons/flame", glm::mix(burner.from, burner.to, 0.6f), 0.4f, 0.8f, 40.0f);
        burner.noiseIn -= dt;
        if (burner.noiseIn <= 0.0f)
        {
            burner.noiseIn = 0.5f;
            MakeNoise(NoiseKind::Gunshot, burner.from, kHeard, it->first);
        }
        ++it;
    }
    // The nearest fire, heard
    const Flames::Patch* nearest = nullptr;
    const glm::vec3 ear = m_player.View().eyePosition;
    for (const Flames::Patch& patch : m_flames.Patches())
    {
        if (nearest == nullptr || glm::distance(patch.at, ear) < glm::distance(nearest->at, ear))
        {
            nearest = &patch;
        }
    }
    if (nearest != nullptr)
    {
        loop(m_fireVoice, "World/fire", nearest->at, 0.8f * std::min(nearest->left, 1.0f), 1.0f, 20.0f);
    }
    else if (m_fireVoice != kInvalidVoice)
    {
        quiet(m_fireVoice);
    }
}

void PredationGame::FireSprites(std::vector<Sprite>& out) const
{
    m_flames.Sprites(out);
    // The pilot, a small blue cone going to yellow
    glm::vec3 at{0.0f};
    glm::vec3 along{0.0f};
    const auto pilot = [&]
    {
        const float waver = 0.85f + 0.15f * std::sin(static_cast<float>(m_time) * 37.0f) * std::sin(static_cast<float>(m_time) * 23.0f);
        Sprite flame;
        flame.at = at + along * 0.018f;
        flame.along = glm::normalize(along + glm::vec3(0.0f, 0.35f, 0.0f));
        flame.length = 0.055f * waver;
        flame.size = 0.018f;
        flame.colour = {0.12f, 0.35f, 1.3f};
        flame.alpha = 0.7f;
        out.push_back(flame);
        flame.at += flame.along * 0.016f;
        flame.length = 0.035f * waver;
        flame.size = 0.013f;
        flame.colour = {1.6f, 0.75f, 0.2f};
        out.push_back(flame);
    };
    constexpr float kRelit = 0.73f;
    if (m_player.State().alive && m_body.PilotPoint(at, along) && !Smothered(at) &&
        (m_weapon.IsReloading() ? !m_weapon.reloadFromEmpty || ReloadProgress() > kRelit : m_weapon.rounds > 0))
    {
        pilot();
    }
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar != nullptr && avatar->built && avatar->state.alive && avatar->body.PilotPoint(at, along) && !Smothered(at))
        {
            pilot();
        }
    }
}

void PredationGame::GatherFireLights(std::vector<PunctualLight>& lights) const
{
    const auto fire = [&](const glm::vec3& at, float strength, float range, uint32_t key)
    {
        PunctualLight light;
        light.position = at;
        light.color = {1.0f, 0.5f, 0.17f};
        const float t = static_cast<float>(m_time) + at.x * 2.3f;
        light.intensity = strength * (0.86f + 0.14f * std::sin(t * 19.0f) * std::sin(t * 11.0f + 1.0f));
        light.range = range;
        light.innerAngle = 180.0f;
        light.outerAngle = 180.0f;
        // As wide as a blaze is, so that nothing by it is lit in one spot
        light.sourceRadius = 1.3f;
        light.bounce = 0.12f;
        light.shadowKey = key;
        lights.push_back(light);
    };
    for (const auto& [player, burner] : m_burners)
    {
        fire(glm::mix(burner.from, burner.to, 0.45f), 9.0f, 22.0f, 0);
    }
    // Moved out from the walls round it, or it lights one spot of them white
    const PhysicsWorld& physics = m_app->GetPhysics();
    const auto clear = [&](glm::vec3 at)
    {
        constexpr float kClear = 1.3f;
        glm::vec3 push{0.0f};
        for (int i = 0; i < 8; ++i)
        {
            const float round = static_cast<float>(i) * 0.7853982f;
            const glm::vec3 way{std::cos(round), 0.0f, std::sin(round)};
            if (const RayHit hit = physics.RayCastStatic(at, way, kClear))
            {
                const glm::vec3 out = -way * (kClear - hit.distance);
                push = {std::abs(out.x) > std::abs(push.x) ? out.x : push.x, 0.0f, std::abs(out.z) > std::abs(push.z) ? out.z : push.z};
            }
        }
        const float far = glm::length(push);
        if (far > 0.01f)
        {
            const RayHit other = physics.RayCastStatic(at, push / far, far + 0.3f);
            at += push / far * (other ? std::max(other.distance * 0.5f, 0.0f) : far);
        }
        return at;
    };
    // Fires close together light as one
    std::vector<const Flames::Patch*> lit;
    for (const Flames::Patch& patch : m_flames.Patches())
    {
        const bool shared = std::any_of(lit.begin(), lit.end(), [&](const Flames::Patch* other) { return glm::distance(other->at, patch.at) < 3.0f; });
        if (!shared && lit.size() < 4)
        {
            lit.push_back(&patch);
            const auto near = std::count_if(m_flames.Patches().begin(), m_flames.Patches().end(), [&](const Flames::Patch& other) { return glm::distance(other.at, patch.at) < 3.0f; });
            const float big = std::min(std::sqrt(static_cast<float>(near)), 2.2f);
            // Off what burns, or it is all that is lit
            fire(clear(patch.at + patch.normal * (patch.normal.y < -0.5f ? 1.1f : 0.85f)), (4.5f + 2.5f * big) * (patch.normal.y < -0.5f ? 0.6f : 1.0f) * std::min(patch.left, 1.0f), kLit * (0.85f + 0.15f * big), 0xF1FE0000u + (patch.seed & 0xFFFFu));
        }
    }
    for (const auto& [key, alight] : m_alight)
    {
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (creature->NetId() == key)
            {
                fire(clear(creature->Eye()), 5.0f, 11.0f, 0);
            }
        }
    }
}

float PredationGame::FireLightAt(const glm::vec3& point) const
{
    float light = 0.0f;
    for (const Flames::Patch& patch : m_flames.Patches())
    {
        const glm::vec3 at = patch.at + patch.normal * 0.3f;
        const float distance = glm::distance(point, at);
        const float now = 0.95f * (1.0f - distance / kLit) + 0.1f;
        if (distance < kLit && now > light && (distance < 0.5f || !m_app->GetPhysics().RayCastStatic(at, (point - at) / distance, distance - 0.3f)))
        {
            light = now;
        }
    }
    return light;
}

void PredationGame::ClearFire()
{
    AudioEngine& audio = m_app->GetAudio();
    for (auto& [player, burner] : m_burners)
    {
        audio.Stop(burner.roar);
        audio.Stop(burner.hiss);
    }
    audio.Stop(m_fireVoice);
    m_fireVoice = kInvalidVoice;
    m_burners.clear();
    m_alight.clear();
    m_fireBurns.clear();
    m_flames.Clear();
}

} // namespace pred
