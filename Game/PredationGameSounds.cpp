#include "Game/PredationGame.h"
#include "Game/World/Exhaust.h"
#include "Game/PredationGameShared.h"

#include "Engine/Audio/AudioEngine.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Game/Creature/Noise.h"

#include <glm/geometric.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

// The sounds of things happening, as opposed to the sounds of things being done

namespace pred
{
CVar<float> cv_ambienceVolume{"audio.ambience", 1.0f, "How loud the building's own sounds are", CVarFlags::Archive};
CVar<float> cv_musicVolume{"audio.music", 0.7f, "How loud the music is", CVarFlags::Archive};

namespace
{
// How big a creature sounds
float CreaturePitch(const Creature& creature)
{
    const float mass = std::max(creature.Capabilities().mass, 1.0f);
    const uint32_t h = creature.Anatomy().seed * 2654435761u;
    const float own = 0.9f + 0.2f * static_cast<float>((h >> 8) & 0xFFFu) / 4095.0f;
    return std::clamp(std::pow(150.0f / mass, 0.2f), 0.62f, 1.75f) * own;
}

// How loud a creature is, all told
constexpr float kCreatureLoud = 0.55f;

} // namespace

uint16_t PredationGame::SoundKey(const std::string& name)
{
    // FNV-1a, folded to sixteen bits
    uint32_t hash = 2166136261u;
    for (const char c : name)
    {
        hash ^= static_cast<uint8_t>(c);
        hash *= 16777619u;
    }
    return static_cast<uint16_t>((hash >> 16) ^ (hash & 0xFFFFu));
}

VoiceId PredationGame::PlayNamed(const std::string& name, const glm::vec3& at, float gain, float pitch, bool positioned)
{
    const auto starts = [&name](const char* prefix) { return name.rfind(prefix, 0) == 0; };
    const bool helmet = starts("UI/") || starts("Intercom/") || starts("Briefing/") || starts("Music/");
    return PlaySound(Sounds(name).Pick(), at, gain, pitch, positioned, helmet);
}

void PredationGame::ShareSound(const std::string& name, const glm::vec3& at, float gain)
{
    PlayNamed(name, at, gain);
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::Sound;
        event.item = SoundKey(name);
        event.position = at;
        event.amount = gain;
        m_host.Broadcast(event);
    }
}

void PredationGame::HearSharedSound(const WorldEventMessage& event)
{
    // Somebody's own, sent for the others
    if (event.other != 0 && event.other == LocalPlayerId() + 1)
    {
        return;
    }
    const auto found = m_soundKeys.find(event.item);
    if (found != m_soundKeys.end())
    {
        PlayNamed(found->second, event.position, event.amount);
    }
}

void PredationGame::PlayerSound(uint8_t player, const std::string& name, float gain)
{
    // Your own is in your head, flat in both ears
    if (player == LocalPlayerId())
    {
        PlayNamed(name, m_player.State().position, gain, 1.0f, false);
        return;
    }
    glm::vec3 at;
    if (PlayerPositionIfKnown(player, at))
    {
        PlayNamed(name, at + glm::vec3(0.0f, 1.5f, 0.0f), gain);
    }
}

void PredationGame::QueueSound(float delay, const std::string& name, const glm::vec3& at, float gain, bool positioned)
{
    m_queuedSounds.push_back({m_soundClock + delay, name, at, gain, positioned});
}

void PredationGame::PlayReloadCues(const WeaponDefinition* weapon, bool empty, float from, float to,
                                   const glm::vec3& at, bool positioned, float gain, int player)
{
    if (weapon == nullptr)
    {
        return;
    }
    PlayCues(weapon->ReloadSoundsFrom(empty), from, to, at, positioned, gain, player);
}

void PredationGame::PlayCues(const std::vector<WeaponSoundCue>& cues, float from, float to, const glm::vec3& at,
                             bool positioned, float gain, int player)
{
    // Begun again, a round at a time
    if (to < from)
    {
        from = 0.0f;
    }
    if (to <= from)
    {
        return;
    }
    for (const WeaponSoundCue& cue : cues)
    {
        if (cue.at <= from || cue.at > to)
        {
            continue;
        }
        if (player == LocalPlayerId())
        {
            m_viewMotion.Punch(cue.push);
        }
        if (!cue.sound.empty())
        {
            PlayNamed(cue.sound, at, gain, 0.99f + 0.02f * Random01(), positioned);
            if (IsAuthority())
            {
                MakeNoise(NoiseKind::Item, at, NoiseReach::kItem * 0.8f, player);
            }
        }
    }
}

void PredationGame::UpdateWorldSounds(float dt)
{
    m_soundClock += dt;

    // Whatever was put off
    for (size_t i = 0; i < m_queuedSounds.size();)
    {
        if (m_queuedSounds[i].at <= m_soundClock)
        {
            const QueuedSound sound = m_queuedSounds[i];
            m_queuedSounds.erase(m_queuedSounds.begin() + static_cast<ptrdiff_t>(i));
            // Thunder is the weather's
            if (sound.name.rfind("Weather/thunder", 0) == 0)
            {
                AudioEngine::PlayDesc desc;
                desc.sound = Sounds(sound.name).Pick();
                desc.positioned = false;
                // Not in a building on the sea's floor
                desc.gain = sound.gain * std::clamp(cv_ambienceVolume.Get(), 0.0f, 2.0f) * glm::mix(1.0f, 0.35f, m_zoneIndoor) * m_weatherHeard *
                            (1.0f - 0.8f * m_underwater);
                desc.pitch = 0.92f + 0.12f * Random01();
                desc.occlusion = m_zoneIndoor * 0.85f;
                m_app->GetAudio().Play(desc);
                continue;
            }
            PlayNamed(sound.name, sound.position, sound.gain, 0.94f + 0.12f * Random01(), sound.positioned);
            continue;
        }
        ++i;
    }

    // This player's hands and lungs
    const PlayerState& local = m_player.State();
    if (m_weapon.weapon != m_soundWeapon)
    {
        // Brought up, or put away
        if (m_soundWeapon != kInvalidWeapon || m_weapon.weapon != kInvalidWeapon)
        {
            const bool up = m_weapon.weapon != kInvalidWeapon;
            if (const WeaponDefinition* moved = m_weaponData.Get(up ? m_weapon.weapon : m_soundWeapon); moved != nullptr)
            {
                PlayNamed("Weapons/" + moved->key + (up ? "_draw" : "_holster"), local.position, 0.45f, 1.0f, false);
            }
        }
        m_soundWeapon = m_weapon.weapon;
        m_soundReloading = false;
    }
    {
        const bool reloading = m_weapon.IsReloading();
        const float progress = reloading ? ReloadProgress() : 0.0f;
        if (reloading)
        {
            PlayReloadCues(EquippedWeapon(), m_weapon.reloadFromEmpty, m_soundReloading ? m_soundReload : 0.0f, progress,
                           MuzzlePosition(), false, 0.7f, LocalPlayerId());
        }
        m_soundReloading = reloading;
        m_soundReload = progress;

        const WeaponDefinition* held = EquippedWeapon();
        const float cycle = held != nullptr && m_weapon.fireCooldown > 0.0f && m_weapon.rounds > 0
                                ? 1.0f - m_weapon.fireCooldown * held->roundsPerMinute / 60.0f
                                : 1.0f;
        if (held != nullptr && cycle > m_soundCycle)
        {
            PlayCues(held->cycleSounds, m_soundCycle, cycle, MuzzlePosition(), false, 0.7f, LocalPlayerId());
        }
        m_soundCycle = cycle;
    }
    // Run until there is nothing left and it is heard
    const SoundVariants& breath = Sounds("Player/out_of_breath");
    const float breathSeconds = breath.ids.empty() ? 1.2f : m_app->GetAudio().SecondsOf(breath.ids.front());
    const auto breathe = [&](uint8_t player, float stamina, bool alive)
    {
        bool& exhausted = m_breathless[player];
        float& next = m_breathNext[player];
        exhausted = alive && (stamina < 0.05f || (exhausted && stamina <= 0.3f));
        if (!exhausted || m_soundClock < next)
        {
            return;
        }
        // Again as the last runs out
        next = m_soundClock + std::max(breathSeconds - 0.2f, 0.8f);
        glm::vec3 at;
        const bool mine = player == LocalPlayerId();
        if (mine)
        {
            PlayNamed("Player/out_of_breath", local.position, 0.45f, 0.97f + 0.06f * Random01(), false);
            at = local.position;
        }
        else if (PlayerPositionIfKnown(player, at))
        {
            PlayNamed("Player/out_of_breath", at + glm::vec3(0.0f, 1.5f, 0.0f), 0.45f);
        }
        else
        {
            return;
        }
        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::Sound;
            event.item = SoundKey("Player/out_of_breath");
            event.position = at + glm::vec3(0.0f, 1.5f, 0.0f);
            event.amount = 0.45f;
            event.other = static_cast<uint8_t>(player + 1);
            m_host.Broadcast(event);
        }
    };
    breathe(LocalPlayerId(), local.stamina, local.alive);
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id < kMaxPlayers)
            {
                breathe(remote.id, m_host.StaminaOf(remote.id), remote.alive);
            }
        }
    }

    // Everybody else's
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        HeardPlayer& heard = m_heardPlayers[remote.id];
        const glm::vec3 chest = remote.position + glm::vec3(0.0f, 1.3f, 0.0f);
        if (!heard.known)
        {
            heard.known = true;
            heard.held = remote.heldItem;
            heard.torch = remote.torchOn;
            heard.grounded = remote.grounded;
        }
        if (remote.reloading)
        {
            PlayReloadCues(WeaponHeldBy(remote.id), remote.reloadEmpty, heard.reloading ? heard.reload : 0.0f,
                           remote.reloadProgress, chest, true, 0.75f, remote.id);
        }
        heard.reloading = remote.reloading;
        heard.reload = remote.reloadProgress;
        if (const RemoteAvatar* avatar = AvatarFor(remote.id))
        {
            const WeaponDefinition* held = WeaponHeldBy(remote.id);
            if (held != nullptr && avatar->weaponCycle > heard.cycle)
            {
                PlayCues(held->cycleSounds, heard.cycle, avatar->weaponCycle, chest, true, 0.75f, remote.id);
            }
            heard.cycle = avatar->weaponCycle;
        }
        if (remote.heldItem != heard.held)
        {
            if (const WeaponDefinition* drawn = WeaponHeldBy(remote.id); drawn != nullptr)
            {
                PlayNamed("Weapons/" + drawn->key + "_draw", chest, 0.5f);
            }
            heard.held = remote.heldItem;
        }
        if (remote.torchOn != heard.torch)
        {
            PlayNamed(remote.torchOn ? "Player/torch_on" : "Player/torch_off", chest, 0.35f);
            heard.torch = remote.torchOn;
        }
        if (!remote.grounded)
        {
            heard.fall = std::max(heard.fall, -remote.velocity.y);
        }
        if (!heard.grounded && remote.grounded)
        {
            if (heard.fall > 3.0f)
            {
                PlayNamed("Player/land", remote.position, std::clamp(heard.fall / 9.0f, 0.25f, 1.0f) * 0.8f);
            }
            heard.fall = 0.0f;
        }
        heard.grounded = remote.grounded;
    }
    for (auto it = m_heardPlayers.begin(); it != m_heardPlayers.end();)
    {
        const bool present = std::any_of(RemotePlayers().begin(), RemotePlayers().end(),
                                          [&](const RemotePlayerView& remote) { return remote.id == it->first; });
        it = present ? std::next(it) : m_heardPlayers.erase(it);
    }

    // The world's own
    const std::vector<WorldObjects::AmmoCrate>& crates = m_world.AmmoCrates();
    m_crateLids.resize(crates.size(), 0.0f);
    for (size_t i = 0; i < crates.size(); ++i)
    {
        const float was = m_crateLids[i];
        const float now = crates[i].lidAngle;
        if (was < 0.02f && now >= 0.02f)
        {
            PlayNamed("World/crate_open", crates[i].lidRest, 0.7f);
            PlayNamed("World/ammo_take", crates[i].lidRest + glm::vec3(0.0f, 0.2f, 0.0f), 0.6f);
        }
        else if (was >= 0.02f && now < 0.02f)
        {
            PlayNamed("World/crate_close", crates[i].lidRest, 0.7f);
        }
        m_crateLids[i] = now;
    }

    UpdateCreatureSounds(dt);
}

void PredationGame::UpdateCreatureSounds(float dt)
{
    (void)dt;
    for (const std::unique_ptr<Creature>& owned : m_creatures)
    {
        Creature& creature = *owned;
        HeardCreature& heard = m_heardCreatures[creature.NetId()];
        const float pitch = CreaturePitch(creature);
        const glm::vec3 head = creature.Eye();
        const float mass = creature.Capabilities().mass;
        const bool heavy = mass > 170.0f;
        if (!heard.known)
        {
            heard.known = true;
            heard.health = creature.Health() / std::max(creature.MaxHealth(), 1.0f);
            heard.alive = creature.Alive();
            heard.breathAt = m_soundClock + 1.0f + 3.0f * Random01();
            heard.voiceAt = m_soundClock + 4.0f + 6.0f * Random01();
        }

        // What it has in mind decides how much of it is heard
        const Behavior intent = creature.Doing();
        const bool sneaking = creature.Quiet() || creature.Crouch() > 0.5f;
        const float listenerAway = glm::distance(m_renderEye, head);

        // Its feet, as they come down
        std::vector<glm::vec3> footfalls = creature.TakeFootfalls();
        if (creature.Clinging() == Creature::Cling::Floor)
        {
            for (const glm::vec3& foot : footfalls)
            {
                m_landings.push_back({creature.NetId(), foot, 0.03f, std::clamp(0.22f * std::cbrt(mass / 25.0f), 0.16f, 1.5f), std::clamp(0.75f + mass / 400.0f, 0.75f, 1.9f)});
            }
        }
        const float creep = 1.0f - 0.6f * creature.Crouch();
        const float pace = std::clamp(creature.Speed() / 4.5f, 0.35f, 1.0f);
        const float stepGain = std::clamp(0.2f + mass / 500.0f, 0.2f, 0.8f) * creep * pace * (sneaking ? 0.15f : 1.0f);
        // Feet that land together are heard as one, and not faster than a stride
        if (!footfalls.empty() && m_soundClock >= heard.stepAt)
        {
            heard.stepAt = m_soundClock + std::clamp(0.34f - 0.05f * creature.Speed(), 0.12f, 0.3f);
            const size_t i = 0;
            // Up a wall, across a ceiling or down a crawlspace
            const bool clinging = creature.Clinging() != Creature::Cling::Floor;
            const bool inCrawlspace = m_nav.Valid() && m_nav.InCrawlspace(creature.Position());
            const bool scraping = clinging || inCrawlspace;
            PlayNamed(scraping ? "Creature/climb" : (heavy ? "Creature/step_heavy" : "Creature/step_light"), footfalls[i],
                      (scraping ? std::max(stepGain * 0.8f, sneaking ? 0.08f : 0.3f) : stepGain) * kCreatureLoud, pitch * (0.93f + 0.14f * Random01()));
        }

        // What its body has just started doing
        const RigAction action = creature.CurrentAction().kind;
        if (action != heard.action && creature.Alive())
        {
            switch (action)
            {
            case RigAction::Swipe: PlayNamed("Creature/swipe", head, 0.8f * kCreatureLoud, pitch); break;
            case RigAction::Bite: PlayNamed("Creature/bite", head, 0.9f * kCreatureLoud, pitch); break;
            case RigAction::Lunge: PlayNamed("Creature/lunge", head, 1.0f * kCreatureLoud, pitch); break;
            case RigAction::Grab: PlayNamed("Creature/grab", head, 0.9f * kCreatureLoud, pitch); break;
            case RigAction::Rear: PlayNamed("Creature/roar", head, 1.0f * kCreatureLoud, pitch); break;
            case RigAction::Paw: PlayNamed("Creature/climb", creature.Position(), 0.6f * kCreatureLoud, pitch * 0.85f); break;
            case RigAction::Scratch: PlayNamed("Creature/climb", head, 0.25f * kCreatureLoud, pitch * 1.25f); break;
            case RigAction::Shake: PlayNamed("Creature/shake", head, 0.5f * kCreatureLoud, pitch); break;
            case RigAction::Stretch: PlayNamed("Creature/yawn", head, 0.45f * kCreatureLoud, pitch); break;
            case RigAction::Stagger: PlayNamed("Creature/stumble", creature.Position(), 0.5f * kCreatureLoud, pitch); break;
            case RigAction::Roar:
                // Calling the others
                PlayNamed(creature.Doing() == Behavior::Warn ? "Creature/warning" : "Creature/call", head, 1.0f * kCreatureLoud, pitch);
                break;
            default: break;
            }
        }
        heard.action = action;
        // Tearing at what it eats
        if (action == RigAction::Feed && creature.CurrentAction().side > 0 && creature.Alive() && m_soundClock >= heard.eatAt)
        {
            PlayNamed("Creature/eat", head, 0.45f * kCreatureLoud, pitch * (0.92f + 0.12f * Random01()));
            heard.eatAt = m_soundClock + 2.6f + 1.8f * Random01();
        }

        // Hurt, and dying
        const float health = creature.Health() / std::max(creature.MaxHealth(), 1.0f);
        if (creature.Alive() && health < heard.health - 0.004f && m_soundClock - heard.hurtAt > 0.6f)
        {
            PlayNamed("Creature/hurt", head, 0.9f * kCreatureLoud, pitch * (0.94f + 0.12f * Random01()));
            heard.hurtAt = m_soundClock;
        }
        heard.health = health;
        if (heard.alive && !creature.Alive())
        {
            PlayNamed("Creature/death", head, 1.0f * kCreatureLoud, pitch);
        }
        heard.alive = creature.Alive();
        if (!creature.Alive() || creature.Down())
        {
            // Dead is silent
            continue;
        }

        // Breathing, all the time, faster when it has been running
        const Behavior doing = creature.Doing();
        const bool stalking = doing == Behavior::Stalk;
        // Sneaking, it holds its breath
        const bool heldBreath = sneaking && listenerAway > 2.2f;
        // Breaking cover to go for somebody
        const bool wasHiding = heard.doing == Behavior::Stalk || heard.doing == Behavior::Ambush || heard.doing == Behavior::Lure;
        if (wasHiding && (intent == Behavior::Hunt || intent == Behavior::Attack) && Random01() < 0.35f)
        {
            PlayNamed("Creature/call", head, 1.0f * kCreatureLoud, pitch * 1.15f);
        }
        heard.doing = intent;
        const CreatureTraits& habits = creature.Brain().Traits();
        const bool silent = habits.Has(Quirk::Silent);
        if (m_soundClock >= heard.breathAt && !heldBreath && !silent)
        {
            PlayNamed("Creature/breath", head, (stalking || sneaking ? 0.06f : 0.14f) * kCreatureLoud * 1.4f, pitch * (0.95f + 0.1f * Random01()));
            const float breathPace = creature.Speed() > 3.0f ? 0.55f : 1.0f;
            heard.breathAt = m_soundClock + (2.6f + 2.2f * Random01()) * breathPace;
        }

        // What it has in mind, now and then
        if (m_soundClock >= heard.voiceAt)
        {
            const float stealth = creature.Brain().Traits().stealth;
            std::string voice;
            float gain = 0.8f;
            // Its own kind near enough to answer
            const bool company = std::any_of(m_creatures.begin(), m_creatures.end(), [&](const std::unique_ptr<Creature>& other) {
                return other.get() != &creature && other->Alive() && glm::distance(other->Position(), creature.Position()) < 40.0f;
            });
            switch (doing)
            {
            case Behavior::Hunt:
            case Behavior::Attack:
            case Behavior::Drag:
                voice = Random01() < 0.5f ? "Creature/snarl" : "Creature/growl";
                break;
            case Behavior::Investigate:
            case Behavior::Observe:
            case Behavior::Roam:
                // Low, and only now and then
                voice = Random01() < (company ? 0.7f : 0.2f) ? "Creature/chitter" : "";
                gain = 0.3f;
                break;
            case Behavior::Warn:
                voice = "Creature/growl";
                gain = 0.6f;
                break;
            default:
                break;
            }
            if (!voice.empty() && !sneaking && !(silent && doing != Behavior::Attack))
            {
                PlayNamed(voice, head, gain * kCreatureLoud, pitch * (0.95f + 0.1f * Random01()));
            }
            const float busy = doing == Behavior::Roam ? 2.0f : 1.0f;
            // Not a growl every few seconds all through a hunt
            heard.voiceAt = m_soundClock + (6.0f + 7.0f * Random01()) * busy * (1.0f + 1.5f * stealth);
        }
    }
    for (auto it = m_heardCreatures.begin(); it != m_heardCreatures.end();)
    {
        const bool present = std::any_of(m_creatures.begin(), m_creatures.end(),
                                         [&](const std::unique_ptr<Creature>& c) { return c->NetId() == it->first; });
        it = present ? std::next(it) : m_heardCreatures.erase(it);
    }
}

void PredationGame::UpdateTension(float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    const bool playing = m_screen == Screen::Playing && m_player.State().alive;
    float danger = playing ? m_fearShown : 0.0f;
    if (playing)
    {
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (creature->Alive())
            {
                danger = std::max(danger, 0.12f * std::clamp(1.0f - glm::distance(creature->Position(), m_renderEye) / 40.0f, 0.0f, 1.0f));
            }
        }
        danger = std::max(danger, m_menace * 0.5f);
    }
    const float level = std::clamp(cv_ambienceVolume.Get(), 0.0f, 2.0f);

    const float target = playing ? 0.03f + 0.55f * danger : 0.0f;
    const float rate = target > m_droneLevel ? 1.2f : 0.25f;
    m_droneLevel += (target - m_droneLevel) * (1.0f - std::exp(-rate * dt));
    if (m_drone != kInvalidVoice && !audio.IsPlaying(m_drone))
    {
        m_drone = kInvalidVoice;
    }
    if (m_drone == kInvalidVoice && playing)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds("Music/drone").Pick();
        desc.helmet = true;
        desc.loop = true;
        desc.positioned = false;
        desc.gain = 0.0f;
        desc.reverbSend = 0.0f;
        if (desc.sound != kInvalidSound)
        {
            m_drone = audio.Play(desc);
        }
    }
    if (m_drone != kInvalidVoice)
    {
        audio.SetVoiceGain(m_drone, m_droneLevel * level);
    }

    // Your own heart, when you are badly hurt
    const PlayerState& self = m_player.State();
    const float hurt = self.alive ? std::clamp((0.5f - self.health / PlayerState::kMaxHealth) / 0.45f, 0.0f, 1.0f) : 0.0f;
    m_heartbeatAt -= dt;
    if (playing && hurt > 0.0f && m_heartbeatAt <= 0.0f)
    {
        PlayNamed("Player/heartbeat", m_renderEye, 0.2f + 0.55f * hurt, 0.95f + 0.1f * hurt, false);
        m_heartbeatAt = 60.0f / (62.0f + 78.0f * hurt);
    }
}

void PredationGame::UpdateMusic(float dt)
{
    // Over the boot cards and the title, looping, faded in slowly
    AudioEngine& audio = m_app->GetAudio();
    const bool wanted = m_screen == Screen::Title;
    const float target = wanted ? 0.6f * std::clamp(cv_musicVolume.Get(), 0.0f, 2.0f) : 0.0f;
    const float rate = target > m_titleMusicLevel ? 0.5f : 1.6f;
    m_titleMusicLevel += (target - m_titleMusicLevel) * (1.0f - std::exp(-rate * dt));
    if (m_titleMusic != kInvalidVoice && !audio.IsPlaying(m_titleMusic))
    {
        m_titleMusic = kInvalidVoice;
    }
    if (m_titleMusic == kInvalidVoice && wanted)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds("Music/title").Pick();
        desc.helmet = true;
        desc.loop = true;
        desc.positioned = false;
        desc.gain = 0.0f;
        desc.reverbSend = 0.0f;
        if (desc.sound != kInvalidSound)
        {
            m_titleMusic = audio.Play(desc);
            m_titleMusicLevel = 0.0f;
        }
    }
    if (m_titleMusic == kInvalidVoice)
    {
        return;
    }
    if (!wanted && m_titleMusicLevel < 0.002f)
    {
        audio.Stop(m_titleMusic);
        m_titleMusic = kInvalidVoice;
        return;
    }
    audio.SetVoiceGain(m_titleMusic, m_titleMusicLevel);
}

void PredationGame::NoteAudio(float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    m_audioNoteIn -= dt;
    if (m_audioNoteIn <= 0.0f)
    {
        m_audioNoteIn = 5.0f;
        const AudioEngine::Stats now = audio.GetStats();
        const uint32_t limited = now.clipped - m_audioNoted.clipped;
        if (now.starved != m_audioNoted.starved || now.recovered != m_audioNoted.recovered || now.stolen != m_audioNoted.stolen || limited > 12000u)
        {
            PRED_LOG_INFO(Audio, "Trouble in 5 s: ran dry {}, started afresh {}, cut short {}, limited {} samples; {} voices",
                          now.starved - m_audioNoted.starved, now.recovered - m_audioNoted.recovered, now.stolen - m_audioNoted.stolen, limited, now.voices);
        }
        m_audioNoted = now;
    }
    std::vector<float> samples;
    if (!m_audioCaptureName.empty() && audio.TakeCapture(samples))
    {
        // Both ears, one after the other in time
        SoundData left;
        SoundData right;
        left.sampleRate = right.sampleRate = audio.SampleRate();
        for (size_t i = 0; i + 1 < samples.size(); i += 2)
        {
            left.samples.push_back(samples[i]);
            right.samples.push_back(samples[i + 1]);
        }
        const std::filesystem::path folder = Paths::UserDataDir() / "Captures";
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        for (const auto& [ear, data] : {std::pair{"_left.wav", &left}, std::pair{"_right.wav", &right}})
        {
            const std::vector<uint8_t> bytes = SaveWav(*data);
            std::ofstream file(folder / (m_audioCaptureName + ear), std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        PRED_LOG_INFO(Audio, "Sound kept as {}", (folder / m_audioCaptureName).string());
        m_audioCaptureName.clear();
    }
}

void PredationGame::UpdateAmbience(float dt)
{
    NoteAudio(dt);
    // The building
    AudioEngine& audio = m_app->GetAudio();
    const float level = std::clamp(cv_ambienceVolume.Get(), 0.0f, 2.0f);
    const float inGame = m_screen == Screen::Playing ? 1.0f : 0.0f;
    // Where the ears are, a few times a second
    m_zoneProbeAt -= dt;
    if (m_zoneProbeAt <= 0.0f)
    {
        m_zoneProbeAt = 0.25f;
        const glm::vec3 ear = m_renderEye;
        const RayHit roof = m_app->GetPhysics().RayCastStatic(ear, glm::vec3(0.0f, 1.0f, 0.0f), 30.0f);
        const RayHit floor = m_app->GetPhysics().RayCastStatic(ear, glm::vec3(0.0f, -1.0f, 0.0f), 4.0f);
        const float headroom = roof && floor ? roof.distance + floor.distance : 99.0f;
        // The roof of the cave a site stands in is no room's
        const bool site = m_facility.Built() && m_facility.Contains(ear);
        m_zoneCave = site && !m_facility.Indoors(ear) && !m_facility.Shuttle().Aboard(ear) ? m_facility.InCavern(ear) * (1.0f - 0.7f * m_facility.Plan().cavern.Lit(ear.x, ear.z)) : 0.0f;
        m_zoneIndoor = roof && !(m_zoneCave > 0.0f && roof.distance > 6.0f) ? 1.0f : 0.0f;
        m_zoneTight = headroom < 2.2f ? 1.0f : 0.0f;
        float shore = 0.0f;
        const SiteMap::Look::Liquid liquid = WaterLand().GetLook().liquid;
        if (WaterLand().Built() && WaterLand().Contains(ear) && WaterLand().Terrain().HasWater() &&
            (liquid == SiteMap::Look::Liquid::Water || liquid == SiteMap::Look::Liquid::Acid))
        {
            for (int ring = 0; ring < 3; ++ring)
            {
                const float out = 6.0f + 12.0f * static_cast<float>(ring);
                for (int i = 0; i < 8; ++i)
                {
                    const float angle = static_cast<float>(i) * (glm::two_pi<float>() / 8.0f);
                    if (WaterLand().Terrain().WaterDepth(ear.x + std::cos(angle) * out, ear.z + std::sin(angle) * out) > 0.05f)
                    {
                        shore = std::max(shore, 1.0f - out / 34.0f);
                    }
                }
            }
            if (WaterLand().Terrain().WaterDepth(ear.x, ear.z) > 0.05f)
            {
                shore = 1.0f;
            }
        }
        float floodSurface = 0.0f;
        m_zoneFlood = 0.0f;
        if (WaterLand().Built() && WaterLand().Flood(ear.x, ear.z, floodSurface) > 0.0f && ear.y > floodSurface - 3.0f)
        {
            m_zoneFlood = std::clamp(1.0f - (ear.y - floodSurface - 0.5f) / 1.7f, 0.0f, 1.0f);
        }
        // Quietly at a lake
        const SiteTerrain::Water water = WaterLand().GetLook().water;
        // No shore at all over the sea's floor
        m_zoneShore = water == SiteTerrain::Water::Seabed ? 0.0f : shore * (water == SiteTerrain::Water::Coast || water == SiteTerrain::Water::Island ? 1.0f : 0.3f);

        // The room, as the ears hear it
        float sum = 0.0f;
        for (int i = 0; i < 8; ++i)
        {
            const float angle = static_cast<float>(i) * (glm::two_pi<float>() / 8.0f);
            const RayHit wall = m_app->GetPhysics().RayCastStatic(ear, {std::cos(angle), 0.0f, std::sin(angle)}, 30.0f);
            sum += wall ? wall.distance : 30.0f;
        }
        const float across = sum / 8.0f;
        // With a window of it broken, half outdoors
        m_openAir = m_zoneIndoor > 0.5f && (site || GlassAtOutpost()) ? OpenToOutside(ear) : 0.0f;
        AudioEngine::Room room;
        if (m_zoneTight > 0.5f)
        {
            room = {0.2f, 0.15f, 0.32f};
        }
        else if (m_zoneIndoor > 0.5f)
        {
            const float size = std::clamp((across - 2.0f) / 16.0f + (roof ? std::min(roof.distance, 10.0f) / 40.0f : 0.0f), 0.0f, 1.0f);
            room = {size, glm::mix(0.45f - 0.2f * size, 0.8f, 0.6f * m_openAir), (0.14f + 0.22f * size) * (1.0f - 0.6f * m_openAir)};
        }
        else if (m_zoneCave > 0.2f)
        {
            room = {1.0f, 0.35f, 0.34f};
        }
        else
        {
            room = {0.35f, 0.8f, 0.04f};
        }
        // Under water, the water itself the room
        if (m_underwater > 0.5f)
        {
            room = {0.55f, 0.9f, 0.32f};
        }
        audio.SetRoom(room);
    }
    const float windSpeed = glm::length(m_scene.GetEnvironment().wind);
    const float windiness = std::clamp(0.6f + windSpeed / 14.0f, 0.6f, 1.8f);
    // The weather where the ears are, at a site
    const Environment& sky = m_scene.GetEnvironment();
    const bool comingDown = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Shuttle().Aboard(m_renderEye) &&
                            m_renderEye.y - m_facility.Plan().origin.y < (sky.deckCover > 0.0f ? sky.deckBase : 1500.0f) + 150.0f;
    const bool atSite = m_screen == Screen::Playing && m_facility.Built() && (m_facility.Contains(m_renderEye) || comingDown);
    const bool atOutpost = !atSite && m_screen == Screen::Playing && OutpostStanding() && m_outpostGround.Contains(m_renderEye);
    const SiteMap::Look& look = atOutpost ? m_outpostGround.GetLook() : m_facility.GetLook();
    const Weather::Kind kind = atSite || atOutpost ? Weather::KindOf(look.weather) : Weather::Kind::None;
    const float amount = std::clamp(look.weatherAmount, 0.0f, 1.0f);
    const float rain = kind == Weather::Kind::Rain ? amount : 0.0f;
    const float heavy = glm::smoothstep(0.55f, 0.9f, rain);
    const float gale = (atSite || atOutpost) && kind != Weather::Kind::Dust && kind != Weather::Kind::Snow ? glm::smoothstep(7.0f, 18.0f, windSpeed) : 0.0f;
    // Heard before it is here
    const float coming = atSite || atOutpost ? 0.55f * std::min(m_weatherField.Coming(m_renderEye, 60.0f), 1.0f) : 0.0f;
    const float sand = kind == Weather::Kind::Dust ? std::max(amount, coming) : 0.0f;
    const float blizzard = kind == Weather::Kind::Snow ? std::max(glm::smoothstep(0.45f, 0.9f, amount), coming) : 0.0f;
    const float cabin = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Shuttle().Aboard(m_renderEye) ? 1.0f : 0.0f;
    // Above the air in the shuttle, coming down or going up
    const bool above = cabin > 0.5f && !atSite;
    // Riding in either shuttle, the ears are in its air
    const bool riding = cabin > 0.5f || (m_map == MapChoice::Ship && m_ship.Built() && m_ship.Shuttle().Aboard(m_renderEye));
    const float under = std::max(m_zoneIndoor, cabin);
    // What shuts the weather out, less what a broken window lets in
    const float shut = std::max(under * (1.0f - 0.8f * m_openAir * (1.0f - cabin)), 0.85f * m_zoneCave);
    float roofOver = 1.0f;
    if (atSite && cabin < 0.5f && m_zoneIndoor > 0.5f)
    {
        for (const FacilityLayout& building : m_facility.Plan().buildings)
        {
            glm::vec2 low;
            glm::vec2 high;
            SitePlan::Footprint(building, 0.0f, low, high);
            if (m_renderEye.x > low.x && m_renderEye.x < high.x && m_renderEye.z > low.y && m_renderEye.z < high.y)
            {
                const int floor = static_cast<int>(std::floor((m_renderEye.y - building.origin.y) / FacilityLayout::kStorey));
                roofOver = floor >= building.floors - 1 ? 1.0f : 0.08f;
                break;
            }
        }
    }
    // The same in an outpost's buildings, deep under the floors above
    if (atOutpost && m_zoneIndoor > 0.5f)
    {
        for (const Outpost::Layout::Roof& roof : m_outpostRoofs)
        {
            if (m_renderEye.x > roof.rect.x && m_renderEye.x < roof.rect.z && m_renderEye.z > roof.rect.y && m_renderEye.z < roof.rect.w && m_renderEye.y < roof.top)
            {
                roofOver = roof.top - m_renderEye.y < FacilityLayout::kStorey * 2.2f ? 1.0f : 0.08f;
                break;
            }
        }
    }
    const float outside = (1.0f - shut) + (0.05f + 0.07f * roofOver) * shut;
    const bool airless = m_map == MapChoice::Facility && m_facility.Built() && (m_facility.Plan().InSpace() || !PlaceConditions(m_facility.Plan().sky.fogEnd).air);
    const float air = (m_map == MapChoice::Ship && !(m_campaignOpen && m_campaign.landed && !m_groundStation)) || (airless && under < 0.5f) || above ? 0.0f : 1.0f;
    const float blows = airless || above || (m_map == MapChoice::Ship && !(m_campaignOpen && m_campaign.landed && !m_groundStation)) ? 0.0f : 1.0f;
    const bool brokenOpen = airless && (m_facility.InRuin(m_renderEye) || (m_openAir > 0.05f && m_airRushes.empty()));
    // Inside a hull that holds none as well
    const bool hollow = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Plan().InSpace() && NoAirAt(m_renderEye);
    m_earInVacuum = ((air < 0.5f && (m_zoneIndoor < 0.5f || brokenOpen)) || hollow) && !riding;
    const float inAir = hollow ? 0.0f : 1.0f;
    audio.SetVacuum(inGame > 0.5f ? (m_earInVacuum ? 1.0f : airless ? AirlockEmptied(m_renderEye) : 0.0f) : 0.0f);
    // Under water, the open air above is hardly there
    const float sealed = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Sealed(m_renderEye) ? 1.0f : 0.0f;
    m_weatherHeard = 1.0f - sealed;
    const float surfaced = (1.0f - m_underwater) * m_weatherHeard;
    const float dulled = (1.0f - 0.9f * m_underwater) * m_weatherHeard;
    const float targets[kAmbienceLoops] = {
        m_zoneIndoor * (1.0f - m_zoneTight) * (1.0f - cabin) * inAir,                 // the room (not the shuttle's cabin)
        m_zoneIndoor * (1.0f - m_zoneTight) * 0.8f * (1.0f - cabin) * inAir + 0.1f * (1.0f - under) * air * surfaced, // air in the ducts, faint outside
        ((1.0f - shut) + 0.04f * shut) * windiness * air * blows * surfaced, // wind, a breath of it indoors
        m_zoneTight * inAir,                                                          // inside the vent itself
        rain * (1.0f - heavy) * outside * dulled,
        rain * heavy * outside * dulled,                                      // heavy rain
        rain * under * (1.0f - cabin) * roofOver * 0.45f * m_weatherHeard,    // on the roof over you, the top floor's
        rain * cabin,                                                         // on the shuttle round you
        gale * outside * surfaced * blows,                                            // a gale
        sand * outside * std::min(windiness, 1.3f) * surfaced * blows,                // a sandstorm
        blizzard * outside * surfaced * blows,                                        // a blizzard
        m_zoneShore * ((1.0f - under) + 0.1f * under) * air * dulled,         // water lapping at the shore
        m_zoneFlood * dulled,
        m_underwater,                                                         // under water
        m_earInVacuum ? 1.0f : 0.0f,                                          // the air going round in the suit
    };
    // Muffled under a roof or a hull
    const float muffled = std::clamp(shut * 0.92f + m_zoneTight * 0.05f, 0.0f, 0.97f);
    const float occlusion[kAmbienceLoops] = {0.0f, 0.0f, muffled, 0.0f, muffled, muffled, 0.15f, 0.1f, muffled, muffled, muffled, muffled, 0.0f, 0.0f, 0.0f};
    const float ease = 1.0f - std::exp(-1.6f * dt);
    for (int i = 0; i < kAmbienceLoops; ++i)
    {
        AmbienceLoop& loop = m_ambienceLoops[i];
        const float target = targets[i] * inGame;
        loop.weight += (target - loop.weight) * ease;
        loop.occlusion += (occlusion[i] - loop.occlusion) * ease;
        if (loop.voice != kInvalidVoice && !audio.IsPlaying(loop.voice))
        {
            loop.voice = kInvalidVoice;
        }
        // Only playing while there is any of it to hear
        if (loop.voice != kInvalidVoice && target <= 0.0f && loop.weight < 0.002f)
        {
            audio.Stop(loop.voice);
            loop.voice = kInvalidVoice;
            continue;
        }
        if (loop.voice == kInvalidVoice && target > 0.0f)
        {
            AudioEngine::PlayDesc desc;
            desc.sound = Sounds(loop.name).Pick();
            if (desc.sound == kInvalidSound)
            {
                continue;
            }
            desc.loop = true;
            desc.positioned = false;
            desc.gain = 0.0f;
            desc.helmet = i == kAmbienceLoops - 1;
            loop.voice = audio.Play(desc);
        }
        if (loop.voice != kInvalidVoice)
        {
            audio.SetVoiceGain(loop.voice, loop.gain * loop.weight * level);
            audio.SetVoiceOcclusion(loop.voice, loop.occlusion);
        }
    }

    // A failing lamp spits sparks now and then as it cuts out
    {
        const std::vector<LevelLights::Light>& lights = m_levelLights.Lights();
        if (m_sparkLevels.size() != lights.size())
        {
            m_sparkLevels.assign(lights.size(), 1.0f);
        }
        for (size_t i = 0; i < lights.size(); ++i)
        {
            const LevelLights::Light& light = lights[i];
            const bool cutOut = m_sparkLevels[i] > 0.5f && light.level < 0.15f;
            m_sparkLevels[i] = light.level;
            if (!cutOut || light.mood != LightMood::Failing || light.parent >= 0 || light.spill || m_screen != Screen::Playing ||
                glm::distance(light.position, m_renderEye) > 25.0f || Random01() > 0.35f)
            {
                continue;
            }
            const glm::vec3 at = light.position + light.direction * 0.08f;
            float floor = at.y - 4.0f;
            if (const RayHit below = m_app->GetPhysics().RayCastStatic(at, {0.0f, -1.0f, 0.0f}, 8.0f))
            {
                floor = below.position.y;
            }
            if (light.direction.y > -0.3f || at.y - floor < 1.5f)
            {
                continue;
            }
            m_particles.Emit(at, glm::vec3(0.0f, -1.0f, 0.0f), 5 + static_cast<int>(Random01() * 8.0f), Particles::Sparks(), floor);
            // Heard now and then, not every time
            if (m_time - m_sparkHeard > 12.0)
            {
                m_sparkHeard = m_time;
                PlayNamed("World/spark", at, 0.16f, 0.9f + 0.2f * Random01(), true);
            }
        }
    }

    // Indoors where it is damp
    {
        m_dripIn -= dt;
        const SiteMap* place = GroundHere(m_renderEye);
        const std::string& biome = place != nullptr ? place->GetLook().biome : m_facility.GetLook().biome;
        const bool damp = m_screen == Screen::Playing && place != nullptr && place != &m_outpostGround && !ShipMap::Aboard(m_renderEye) && (m_zoneIndoor > 0.5f || m_zoneCave > 0.5f) &&
                          m_zoneTight < 0.5f && m_underwater < 0.1f && !m_facility.Shuttle().Aboard(m_renderEye) &&
                          (m_surfaceWet > 0.15f || biome == "jungle" || biome == "oceanic" || biome == "temperate");
        if (damp && m_dripIn <= 0.0f)
        {
            m_dripIn = 2.0f + 5.0f * Random01();
            const float yaw = m_lookYaw + (Random01() - 0.5f) * 1.4f;
            const glm::vec3 way{std::sin(yaw), 0.0f, -std::cos(yaw)};
            const float out = 2.5f + 6.0f * Random01();
            PhysicsWorld& physics = m_app->GetPhysics();
            const RayHit across = physics.RayCastStatic(m_renderEye, way, out);
            const glm::vec3 spot = m_renderEye + way * (across ? across.distance - 0.3f : out);
            const RayHit ceiling = physics.RayCastStatic(spot, {0.0f, 1.0f, 0.0f}, 6.0f);
            const RayHit floor = physics.RayCastStatic(spot, {0.0f, -1.0f, 0.0f}, 6.0f);
            // Into the water standing in a flooded building, where there is some
            float landing = floor ? floor.position.y : 0.0f;
            float floodSurface = 0.0f;
            const bool intoWater = floor && m_facility.Flood(spot.x, spot.z, floodSurface) > 0.0f && floodSurface > landing;
            landing = intoWater ? floodSurface : landing;
            if ((!across || across.distance > 1.5f) && ceiling && floor && ceiling.position.y > landing + 0.3f)
            {
                const glm::vec3 from = ceiling.position - glm::vec3(0.0f, 0.03f, 0.0f);
                ParticleLook drop;
                drop.colour = drop.endColour = {0.55f, 0.62f, 0.7f};
                drop.look = Sprite::Look::Drop;
                drop.clear = 1.0f;
                drop.size = drop.endSize = 0.008f;
                drop.vary = 0.0f;
                drop.life = 3.0f;
                drop.speed = 0.05f;
                drop.spread = 0.0f;
                drop.drag = 0.0f;
                drop.bounce = 0.0f;
                drop.smear = 0.02f;
                drop.vanishOnLanding = true;
                m_particles.Emit(from, glm::vec3(0.0f, -1.0f, 0.0f), 1, drop, landing);
                const float fall = std::max(from.y - landing, 0.1f);
                QueueSound(std::sqrt(2.0f * fall / 9.8f), "Ambience/drip", {spot.x, landing, spot.z}, 0.3f, true);
                if (intoWater)
                {
                    AddRipple({spot.x, landing, spot.z}, 0.35f, std::sqrt(2.0f * fall / 9.8f));
                }
            }
        }
    }

    // A failing lamp buzzes, and the buzz stutters with it
    m_lightClock += WorldSeconds(dt);
    const LevelLights::Light* buzzing = nullptr;
    float nearest = 10.0f;
    for (const LevelLights::Light& light : m_levelLights.Lights())
    {
        const bool unsteady = light.mood == LightMood::Failing || light.mood == LightMood::Flicker;
        const float away = glm::distance(light.position, m_renderEye);
        if (unsteady && away < nearest)
        {
            nearest = away;
            buzzing = &light;
        }
    }
    if (m_buzz != kInvalidVoice && !audio.IsPlaying(m_buzz))
    {
        m_buzz = kInvalidVoice;
    }
    if (buzzing != nullptr && m_buzz == kInvalidVoice)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds("Ambience/buzz").Pick();
        desc.loop = true;
        desc.positioned = true;
        desc.position = buzzing->position;
        desc.gain = 0.0f;
        desc.nearDistance = 1.5f;
        desc.farDistance = 10.0f;
        if (desc.sound != kInvalidSound)
        {
            m_buzz = audio.Play(desc);
        }
    }
    if (m_buzz != kInvalidVoice)
    {
        if (buzzing != nullptr)
        {
            audio.SetVoicePosition(m_buzz, buzzing->position);
        }
        audio.SetVoiceGain(m_buzz, buzzing != nullptr ? 0.5f * buzzing->level * level * inGame * (1.0f - m_underwater) : 0.0f);
    }

    m_ambienceClock += dt;
    if (m_screen != Screen::Playing || m_ambienceClock < m_ambienceNext || level <= 0.0f)
    {
        return;
    }
    static const char* const kDistant[] = {"Ambience/groan", "Ambience/groan", "Ambience/distant_bang", "Ambience/drip", "Ambience/drip"};
    // A building's noises, heard as a building's
    const bool wet = atSite && (m_surfaceWet > 0.15f || look.biome == "jungle" || look.biome == "oceanic" || look.biome == "temperate");
    const char* name = m_zoneIndoor > 0.5f ? kDistant[std::rand() % (wet ? 5 : 3)] : "Ambience/distant_bang";
    if (m_zoneTight > 0.5f || m_earInVacuum || m_underwater > 0.5f)
    {
        m_ambienceNext = m_ambienceClock + 10.0f;
        return;
    }
    const float angle = glm::two_pi<float>() * Random01();
    const float distance = 18.0f + 25.0f * Random01();
    AudioEngine::PlayDesc desc;
    desc.sound = Sounds(name).Pick();
    desc.position = m_renderEye + glm::vec3(std::cos(angle) * distance, 2.0f + 3.0f * Random01(), std::sin(angle) * distance);
    desc.positioned = true;
    desc.gain = (name == std::string("Ambience/drip") ? 0.35f : 0.55f) * level;
    desc.pitch = 0.9f + 0.2f * Random01();
    // Heard from a long way off, as a building carries a sound
    desc.nearDistance = 12.0f;
    desc.farDistance = 90.0f;
    audio.Play(desc);
    m_ambienceNext = m_ambienceClock + 18.0f + 30.0f * Random01();
}

void PredationGame::MenuSounds()
{
    // Only where there is a menu
    const bool menu = m_screen == Screen::Title || m_paused || m_settingsOpen;
    // Last frame's
    const ImGuiID hovered = ImGui::GetCurrentContext() != nullptr ? ImGui::GetCurrentContext()->HoveredIdPreviousFrame : 0;
    if (menu && hovered != 0 && ImGui::GetIO().MouseClicked[0])
    {
        PlayNamed("UI/click", m_renderEye, 0.75f, 1.0f, false);
    }

    // Into a game, and the pause menu coming and going
    const int screen = static_cast<int>(m_screen);
    if (m_menuWasScreen >= 0 && screen != m_menuWasScreen && m_screen == Screen::Playing)
    {
        PlayNamed("UI/confirm", m_renderEye, 0.6f, 1.0f, false);
    }
    else if (m_paused != m_menuWasPaused && m_screen == Screen::Playing)
    {
        PlayNamed(m_paused ? "UI/click" : "UI/back", m_renderEye, 0.55f, 1.0f, false);
    }
    m_menuWasScreen = screen;
    m_menuWasPaused = m_paused;
}

void PredationGame::UpdateMachineSound(float dt)
{
    constexpr float kReach = 12.0f;
    AudioEngine& audio = m_app->GetAudio();
    const auto powered = [this](int building)
    { return !PowerCut(building) && !(m_missionPlan.Valid() && !m_mission.powered && building == m_missionPlan.building); };
    const bool here = m_screen == Screen::Playing && m_map == MapChoice::Facility && m_facility.Built() && m_facility.Contains(m_renderEye) && !m_earInVacuum && m_underwater < 0.5f;
    const FacilityMap::Machine* machine = here ? m_facility.MachineNear(m_renderEye, kReach, powered) : nullptr;
    MachineHum& hum = m_machineHum;
    const bool same = machine != nullptr && hum.voice != kInvalidVoice && glm::distance(machine->at, hum.at) < 0.1f;
    // Down before the next one comes up
    hum.level = std::clamp(hum.level + (same ? dt : -dt) / (same ? 0.8f : 0.35f), 0.0f, 1.0f);
    if (hum.voice != kInvalidVoice && ((!same && hum.level <= 0.0f) || !audio.IsPlaying(hum.voice)))
    {
        audio.Stop(hum.voice);
        hum.voice = kInvalidVoice;
    }
    if (hum.voice == kInvalidVoice && machine != nullptr)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds(machine->sound).Pick();
        if (desc.sound == kInvalidSound)
        {
            return;
        }
        desc.loop = true;
        desc.gain = 0.0f;
        desc.position = machine->at;
        desc.positioned = true;
        desc.nearDistance = 1.6f;
        desc.farDistance = kReach;
        hum.voice = audio.Play(desc);
        hum.at = machine->at;
        hum.level = 0.0f;
    }
    if (hum.voice != kInvalidVoice)
    {
        audio.SetVoiceGain(hum.voice, 0.45f * hum.level * std::clamp(cv_ambienceVolume.Get(), 0.0f, 2.0f));
        if (m_machineLook <= 0.0f)
        {
            m_machineLook = 0.2f;
            const glm::vec3 way = hum.at - m_renderEye;
            const float away = glm::length(way);
            const RayHit wall = away > 1.0f ? m_app->GetPhysics().RayCastStatic(m_renderEye, way / away, away - 0.8f) : RayHit{};
            audio.SetVoiceOcclusion(hum.voice, wall ? 0.75f : 0.0f);
        }
        m_machineLook -= dt;
    }
}

void PredationGame::UpdateWildlifeSounds(float dt)
{
    const float level = std::clamp(cv_ambienceVolume.Get(), 0.0f, 2.0f);
    if (m_screen != Screen::Playing || m_map != MapChoice::Facility || !m_facility.Built() || !m_facility.Contains(m_renderEye) || m_earInVacuum || level <= 0.0f)
    {
        m_singers = {};
        return;
    }
    const auto play = [&](const char* name, const glm::vec3& at, float gain, float pitch, float near, float far)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = Sounds(name).Pick();
        if (desc.sound == kInvalidSound)
        {
            return;
        }
        desc.position = at;
        desc.positioned = true;
        desc.gain = gain * level * (1.0f - m_underwater) * m_weatherHeard;
        desc.pitch = pitch;
        desc.nearDistance = near;
        desc.farDistance = far;
        const VoiceId voice = m_app->GetAudio().Play(desc);
        if (voice != kInvalidVoice && m_zoneIndoor > 0.5f)
        {
            m_app->GetAudio().SetVoiceOcclusion(voice, 0.9f * (1.0f - 0.7f * m_openAir));
        }
    };
    const size_t flocks = m_facility.Animals().FlockCentres().size();
    m_callsDue.resize(flocks, 2.0f);
    for (size_t flock = 0; flock < flocks; ++flock)
    {
        m_callsDue[flock] -= dt;
        if (m_callsDue[flock] > 0.0f)
        {
            continue;
        }
        const std::optional<Wildlife::Caller> caller = m_facility.Animals().CallFrom(flock, Random01());
        m_callsDue[flock] = 1.0f;
        if (!caller)
        {
            continue;
        }
        const bool small = caller->sound == std::string_view("Wildlife/finch");
        const float far = small ? 60.0f : 190.0f;
        if (glm::distance(caller->at, m_renderEye) < far)
        {
            play(caller->sound, caller->at, small ? 0.4f : 0.6f, 0.92f + 0.16f * Random01(), small ? 5.0f : 14.0f, far);
        }
        // All at once when something has put them up, now and then else
        const float calm = small ? 1.0f + 5.0f * Random01() : 4.0f + 11.0f * Random01();
        m_callsDue[flock] = glm::mix(calm, 0.25f + 0.5f * Random01(), glm::smoothstep(0.55f, 0.9f, caller->fright));
    }
    const bool night = -m_scene.GetEnvironment().sunDirection.y < 0.06f;
    const bool calm = Weather::KindOf(m_facility.GetLook().weather) == Weather::Kind::None || m_climateAmount < 0.15f;
    for (Singer& singer : m_singers)
    {
        singer.due -= dt;
        if (singer.due > 0.0f)
        {
            continue;
        }
        singer.due = 0.5f;
        const float away = singer.there ? glm::distance(singer.at, m_renderEye) : 1.0e9f;
        if (!night || !calm)
        {
            singer.there = false;
            continue;
        }
        if (away > 30.0f)
        {
            // Another, in the grass somewhere round here
            const float way = glm::two_pi<float>() * Random01();
            const float out = 7.0f + 16.0f * Random01();
            singer.there = m_facility.GrassAt(m_renderEye.x + std::cos(way) * out, m_renderEye.z + std::sin(way) * out, singer.at);
            singer.pitch = 0.94f + 0.1f * Random01();
            singer.due = 1.0f + 6.0f * Random01();
            continue;
        }
        // Quiet while anybody is on top of it
        if (away < 3.5f)
        {
            singer.due = 5.0f + 4.0f * Random01();
            continue;
        }
        play("Wildlife/cricket", singer.at, 0.16f, singer.pitch, 3.0f, 30.0f);
        singer.due = Random01() < 0.12f ? 5.0f + 9.0f * Random01() : 1.2f + 0.7f * Random01();
    }
}

void PredationGame::UpdateEngineSounds(float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    const SoundId engine = Sounds("World/engine_loop").Pick();
    const SoundId water = Sounds("Weather/rain_heavy").Pick();
    const auto keep = [&](VoiceId& voice, float& level, float wanted, const glm::vec3& at, bool positioned, float pitch, SoundId loop, float near = 12.0f, float far = 900.0f)
    {
        level += (wanted - level) * std::min(dt * (wanted > level ? 2.5f : 0.9f), 1.0f);
        if (voice != kInvalidVoice && !audio.IsPlaying(voice))
        {
            voice = kInvalidVoice;
        }
        if (voice == kInvalidVoice && wanted > 0.01f && loop != kInvalidSound)
        {
            AudioEngine::PlayDesc desc;
            desc.sound = loop;
            desc.loop = true;
            desc.gain = 0.0f;
            desc.pitch = pitch;
            desc.position = at;
            desc.positioned = positioned;
            desc.nearDistance = near;
            desc.farDistance = far;
            voice = audio.Play(desc);
        }
        if (voice == kInvalidVoice)
        {
            return;
        }
        if (wanted <= 0.01f && level < 0.01f)
        {
            audio.Stop(voice);
            voice = kInvalidVoice;
            return;
        }
        audio.SetVoiceGain(voice, level);
        audio.SetVoicePosition(voice, at);
    };
    // The shuttle
    const bool flying = m_cine.Active() && m_screen == Screen::Playing;
    const VehicleProp& shuttle = m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle();
    glm::vec3 at = shuttle.Built() ? shuttle.Shown().position : m_renderEye;
    const float pace = dt > 0.0f && m_shuttleEngineAt != glm::vec3(0.0f) ? glm::distance(at, m_shuttleEngineAt) / dt : 0.0f;
    m_shuttleEngineAt = at;
    m_shuttleEnginePace = glm::mix(m_shuttleEnginePace, std::min(pace, 400.0f), std::min(dt * 2.0f, 1.0f));
    if (shuttle.Built() && (flying || m_shuttleEngineLevel > 0.0f))
    {
        Exhaust::Light(m_scene, shuttle, "fx_engine_glow", std::min(m_shuttleEngineLevel * 1.2f, 1.0f));
    }
    const float thrust = flying && shuttle.Built() ? 0.35f + 0.5f * glm::smoothstep(0.0f, 80.0f, m_shuttleEnginePace) : 0.0f;
    keep(m_shuttleEngine, m_shuttleEngineLevel, thrust * 0.8f, at + glm::vec3(0.0f, 0.5f, 0.0f), true, 1.0f, engine);
    // The ship's, filmed coming down onto a field or going up off it
    const float burn = GroundCinematic() && m_map == MapChoice::Ship ? 0.6f : 0.0f;
    keep(m_shipEngine, m_shipEngineLevel, burn, m_renderEye, false, 0.85f, engine);
    // Hers from inside, from her stern: her plant turning over, and the drive under way
    const bool aboard = m_map == MapChoice::Ship && m_screen == Screen::Playing && !m_cine.Active() && ShipMap::Aboard(m_renderEye);
    keep(m_shipDrive, m_shipDriveLevel, aboard ? 0.07f + 0.5f * m_shipPush : 0.0f, ShipMap::ToWorld({0.0f, 1.0f, 26.0f}), true, 0.62f, engine, 14.0f, 120.0f);
    // Another ship's, coming in or going at an outpost
    float visiting = 0.0f;
    if (m_screen != Screen::Playing || m_map != MapChoice::Ship || !m_outpostLife.Loudest(m_renderEye, visiting, m_visitorEngineAt))
    {
        visiting = 0.0f;
    }
    keep(m_visitorEngine, m_visitorEngineLevel, 0.4f * visiting, m_visitorEngineAt, true, 0.85f, engine, 9.0f, 260.0f);
    // The nearest waterfall
    const Fall* nearest = nullptr;
    if (m_screen == Screen::Playing && WaterLand().Built() && WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Water)
    {
        for (const Fall& fall : WaterLand().Terrain().Falls())
        {
            if (nearest == nullptr || glm::distance(fall.foot, m_renderEye) < glm::distance(nearest->foot, m_renderEye))
            {
                nearest = &fall;
            }
        }
    }
    m_fallAt = nearest != nullptr ? nearest->foot + glm::vec3(0.0f, 1.0f, 0.0f) : m_fallAt;
    keep(m_fallVoice, m_fallLevel, nearest != nullptr && glm::distance(m_fallAt, m_renderEye) < 160.0f ? 0.35f + 0.55f * nearest->Power() : 0.0f, m_fallAt, true, 0.62f, water, 5.0f, 160.0f);
}

} // namespace pred
