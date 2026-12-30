#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/TestMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Surfaces.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Platform/Window.h"
#include "Engine/Audio/SoundDesign.h"

#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

// Proximity voice

namespace pred
{
void PredationGame::StopTalking()
{
    if (!m_talking)
    {
        return;
    }
    m_talking = false;
    m_voiceLevel = 0.0f;
    // Not while the loopback test has it
    if (m_micTest)
    {
        return;
    }
    // Closed rather than left open and ignored
    m_microphone.Stop();
}

bool PredationGame::ListenedToAlone() const
{
    return m_sessionMode == SessionMode::Offline && cv_voiceEnabled.Get() && cv_voiceAlone.Get() && cv_aiMimic.Get() && m_screen == Screen::Playing && !m_creatures.empty() &&
           m_player.State().alive;
}

void PredationGame::UpdateVoice(float dt)
{
    // Talking
    const bool inSession = m_sessionMode != SessionMode::Offline;
    glm::vec3 droneAt{0.0f};
    const bool aloud = m_screen != Screen::Playing || m_player.State().alive || DroneOf(LocalPlayerId(), droneAt);
    const bool alone = ListenedToAlone();
    const bool openMic = cv_voiceOpenMic.Get() || alone;
    const bool allowed = (inSession || alone) && cv_voiceEnabled.Get() && !m_micTest && aloud;
    // Through any menu, but not while something is being typed
    const bool typing = m_app->IsConsoleOpen() || ImGui::GetIO().WantTextInput;
    const bool held = !typing && m_app->GetInput().IsActionDownRaw("voice");
    const bool wants = allowed && (openMic || held);

    if (wants && !m_talking)
    {
        VoiceCapture::Settings settings;
        settings.sampleRate = 48000;
        settings.deviceId = static_cast<uint32_t>(std::max(cv_voiceDevice.Get(), 0));
        if (!m_voiceCodec.Ready() && !m_voiceCodec.Init(VoiceCodec::Settings{}))
        {
            // No codec, no voice
            m_talking = false;
        }
        else if (m_microphone.Start(settings))
        {
            m_talking = true;
        }
    }
    else if (!wants && m_talking)
    {
        StopTalking();
    }

    m_voiceSendingFor = std::max(m_voiceSendingFor - dt, 0.0f);
    m_voiceSending = m_voiceSendingFor > 0.0f;
    if (m_talking)
    {
        std::vector<float> frame;
        std::vector<uint8_t> packet;
        // Everything the microphone has managed since the last frame
        for (int guard = 0; guard < 8 && m_microphone.ReadFrame(frame); ++guard)
        {
            // Open mic decides per frame whether this is speech or the room
            if (openMic &&
                !m_microphone.ShouldTransmit(m_microphone.LastLevel(), cv_voiceThreshold.Get(), dt))
            {
                continue;
            }
            if (!m_voiceCodec.Encode(frame.data(), frame.size(), packet))
            {
                break;
            }
            ++m_voiceSequence;
            m_voiceSendingFor = kVoiceSendingHold;
            m_voiceSending = true;
            if (m_sessionMode == SessionMode::Host)
            {
                // From the drone's speaker, when that is all that is left of them
                glm::vec3 mouth = m_player.State().position;
                DroneOf(LocalPlayerId(), mouth);
                m_host.SendVoice(m_voiceSequence, packet, mouth, TalkingOnRadio() ? static_cast<uint8_t>(m_radioChannel) : uint8_t{0});
                OverhearVoice(LocalPlayerId(), packet, mouth, m_microphone.LastLevel());
            }
            else if (m_sessionMode == SessionMode::Offline)
            {
                OverhearVoice(LocalPlayerId(), packet, m_player.State().position, m_microphone.LastLevel());
            }
            else
            {
                m_client.SendVoice(m_voiceSequence, packet, TalkingOnRadio() ? static_cast<uint8_t>(m_radioChannel) : uint8_t{0});
            }
        }
        m_voiceLevel = m_microphone.LastLevel();
    }

    // In space the suits are linked
    m_voiceLinked = m_map == MapChoice::Facility && m_facility.Built() && m_facility.Plan().InSpace();
    // Listening
    if (m_sessionMode == SessionMode::Host)
    {
        for (NetHost::VoiceHeard& heard : m_host.TakeVoice())
        {
            // Talking beside something with ears is heard by it
            const float peak = HearVoice(heard.speaker, heard.frame, heard.audible, heard.radio, heard.sequence);
            if (glm::vec3 where{0.0f}; PlayerPositionIfKnown(heard.speaker, where))
            {
                OverhearVoice(heard.speaker, heard.frame, where, peak);
            }
        }
        UpdateMimicry(dt);
    }
    else if (m_sessionMode == SessionMode::Client)
    {
        for (NetClient::VoiceHeard& heard : m_client.TakeVoice())
        {
            HearVoice(heard.creature ? static_cast<uint8_t>(kCreatureSpeaker + heard.speaker) : heard.speaker, heard.frame, true, heard.creature ? uint8_t{0} : heard.radio, heard.sequence);
        }
    }

    else
    {
        UpdateMimicry(dt);
    }

    m_radioHeard = std::max(m_radioHeard - dt, 0.0f);
    AudioEngine& audio = m_app->GetAudio();
    const bool listening = Carries(LocalPlayerId(), m_items.IdOf("radio"));
    bool onAir = false;
    float broken = 0.0f;
    for (size_t i = 0; i < m_speakers.size();)
    {
        Speaker& speaker = *m_speakers[i];
        speaker.silentFor += dt;
        speaker.radioFor = std::max(speaker.radioFor - dt, 0.0f);
        if (speaker.silentFor > 1.0f)
        {
            audio.CloseStream(speaker.stream);
            audio.Stop(speaker.voice);
            m_speakers.erase(m_speakers.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        if (speaker.voice != kInvalidVoice)
        {
            // In a filmed cinematic everybody is heard as if beside you
            const bool bothSeated = Seated(LocalPlayerId()) && Seated(speaker.id);
            const bool beside = CinematicFilmed() || bothSeated || m_screen != Screen::Playing;
            glm::vec3 heardAt = beside ? m_renderEye : VoiceFrom(m_renderEye, SpeakerPosition(speaker));
            if (const float far = glm::distance(heardAt, m_renderEye); m_voiceLinked && far > 12.0f)
            {
                heardAt = m_renderEye + (heardAt - m_renderEye) * (12.0f / far);
            }
            audio.SetVoicePosition(speaker.voice, heardAt);
            // Somebody on the other side of a wall is heard through it
            const glm::vec3 mouth = SpeakerPosition(speaker) + glm::vec3(0.0f, MouthOver(speaker.id), 0.0f);
            // Where there is no air it is the suits' own link, and walls do not stop that
            const float occlusion = beside ? 0.0f : VoiceOcclusionAt(mouth) * (m_voiceLinked ? 0.35f : 1.0f);
            audio.SetVoiceOcclusion(speaker.voice, occlusion);
            // Out of plain earshot, it is the radio that is heard, with its squelch either end
            const bool radio = !beside && listening && speaker.radioFor > 0.0f && (glm::distance(mouth, m_renderEye) > 8.0f || occlusion >= 1.0f);
            const float lost = radio ? 0.65f * (1.0f - glm::smoothstep(0.15f, 0.75f, RadioStrength(mouth, m_renderEye))) : 0.0f;
            audio.SetVoiceRadio(speaker.voice, radio, lost);
            onAir = onAir || radio;
            broken = std::max(broken, lost);
            if (radio != speaker.radioOn)
            {
                speaker.radioOn = radio;
                PlayNamed(radio ? "Items/radio_open" : "Items/radio_close", m_renderEye, 0.6f, 1.0f, false);
            }
        }
        ++i;
    }
    // The static under it, more of it the weaker it comes in
    if (onAir)
    {
        const float loud = (0.12f + 0.4f * broken) * std::clamp(cv_voiceVolume.Get(), 0.0f, 2.0f);
        if (m_radioStatic == kInvalidVoice)
        {
            AudioEngine::PlayDesc desc;
            desc.sound = Sounds("Items/radio_static").Pick();
            desc.positioned = false;
            desc.helmet = true;
            desc.loop = true;
            desc.gain = loud;
            desc.reverbSend = 0.0f;
            m_radioStatic = desc.sound != kInvalidSound ? audio.Play(desc) : kInvalidVoice;
        }
        audio.SetVoiceGain(m_radioStatic, loud);
    }
    else if (m_radioStatic != kInvalidVoice)
    {
        audio.Stop(m_radioStatic);
        m_radioStatic = kInvalidVoice;
    }
}

glm::vec3 PredationGame::SpeakerPosition(Speaker& speaker) const
{
    glm::vec3 where{0.0f};
    // A creature saying something back
    if (speaker.id >= kCreatureSpeaker)
    {
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (creature->NetId() == speaker.id - kCreatureSpeaker)
            {
                speaker.at = creature->Eye();
                speaker.located = true;
                return speaker.at;
            }
        }
    }
    else if (DroneOf(speaker.id, where) || PlayerPositionIfKnown(speaker.id, where))
    {
        speaker.at = where;
        speaker.located = true;
        return where;
    }
    if (speaker.located)
    {
        // Lost for a moment
        return speaker.at;
    }
    // Somebody we have never been able to put anywhere
    return m_player.State().position + glm::vec3(0.0f, 0.0f, kVoiceRange * 2.0f);
}

float PredationGame::MouthOver(uint8_t speaker) const
{
    glm::vec3 eye{0.0f};
    if (speaker >= kCreatureSpeaker || DroneOf(speaker, eye))
    {
        return 0.0f;
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.id == speaker)
        {
            return remote.swimming ? m_player.Config().swimEyeHeight : m_player.Config().EyeHeightForStance(remote.stance) - 0.1f;
        }
    }
    return 1.5f;
}

float PredationGame::VoiceReach(float peak)
{
    // Speech peaks at a tenth to a third: heard in the same room, and only raised voices from further
    const float loud = glm::smoothstep(0.38f, 0.75f, peak);
    return loud > 0.0f ? NoiseReach::kVoice * (0.6f + 0.9f * loud) : peak > 0.05f ? kTalkReach : 0.0f;
}

float PredationGame::RadioStrength(const glm::vec3& from, const glm::vec3& to) const
{
    const float apart = glm::distance(from, to);
    float lost = apart / 900.0f;
    if (m_facility.Built() && m_facility.Contains(to))
    {
        const float ground = m_facility.Plan().landing.y;
        const float one = std::max(ground - from.y - 4.0f, 0.0f);
        const float other = std::max(ground - to.y - 4.0f, 0.0f);
        lost += std::abs(one - other) / 60.0f + (std::min(one, other) > 0.0f ? apart / 260.0f : 0.0f);
        lost += 0.3f * SiteWeatherAt(m_facility, m_campaign.clock);
    }
    return std::clamp(1.15f - lost, 0.15f, 1.0f);
}

bool PredationGame::TalkingOnRadio() const
{
    const ItemId radio = m_items.IdOf("radio");
    return radio != kInvalidItem && m_hidingSpot < 0 && m_inventory.Selected().item == radio;
}

float PredationGame::HearVoice(uint8_t speaker, const std::vector<uint8_t>& frame, bool play, uint8_t radio, int sequence)
{
    AudioEngine& audio = m_app->GetAudio();

    Speaker* found = nullptr;
    for (const std::unique_ptr<Speaker>& candidate : m_speakers)
    {
        if (candidate->id == speaker)
        {
            found = candidate.get();
            break;
        }
    }

    if (found == nullptr)
    {
        auto fresh = std::make_unique<Speaker>();
        fresh->id = speaker;
        if (!fresh->codec.Init(VoiceCodec::Settings{}))
        {
            return 0.0f;
        }
        fresh->stream = audio.OpenStream(48000);
        if (fresh->stream == kInvalidStream)
        {
            return 0.0f;
        }
        AudioEngine::PlayDesc desc;
        desc.stream = fresh->stream;
        desc.helmet = true; // a voice comes over the radio
        desc.position = SpeakerPosition(*fresh);
        desc.positioned = true;
        // Their volume, which is a setting and was not being read
        desc.gain = std::clamp(cv_voiceVolume.Get(), 0.0f, 2.0f) * 1.5f;
        // A voice carries further than a footstep and falls off gently
        desc.nearDistance = 8.0f;
        desc.farDistance = kVoiceRange;
        fresh->voice = audio.Play(desc);
        m_speakers.push_back(std::move(fresh));
        found = m_speakers.back().get();
    }

    found->silentFor = 0.0f;
    if (radio == m_radioChannel)
    {
        found->radioFor = 0.35f;
        m_radioFrom = speaker;
        m_radioHeard = 0.35f;
    }
    std::vector<float> samples;
    float peak = 0.0f;
    if (sequence >= 0)
    {
        // A frame or two lost on the way made up from what came before
        const int gap = found->sequence >= 0 ? static_cast<int>(static_cast<uint16_t>(sequence - found->sequence)) : 1;
        for (int lost = 1; lost < gap && gap <= 4; ++lost)
        {
            if (found->codec.Decode(nullptr, 0, samples) && play && !samples.empty())
            {
                LevelVoice(samples, found->level);
                audio.PushStream(found->stream, samples.data(), samples.size());
            }
        }
        // Too late to be of use
        if (gap == 0 || gap > 32768)
        {
            return 0.0f;
        }
        found->sequence = sequence;
    }
    if (found->codec.Decode(frame.data(), frame.size(), samples) && !samples.empty())
    {
        for (const float sample : samples)
        {
            peak = std::max(peak, std::abs(sample));
        }
        if (speaker >= kCreatureSpeaker)
        {
            // Its mouth to the words, its eyes on whoever is nearest
            for (const std::unique_ptr<Creature>& creature : m_creatures)
            {
                if (creature->NetId() != speaker - kCreatureSpeaker)
                {
                    continue;
                }
                glm::vec3 to = m_player.State().position;
                for (uint8_t player = 0; player < kCreatureSpeaker; ++player)
                {
                    glm::vec3 at{0.0f};
                    if (PlayerPositionIfKnown(player, at) && glm::distance(at, creature->Position()) < glm::distance(to, creature->Position()))
                    {
                        to = at;
                    }
                }
                creature->Speak(glm::smoothstep(0.02f, 0.3f, peak), to + glm::vec3(0.0f, 1.55f, 0.0f));
            }
        }
        if (play)
        {
            LevelVoice(samples, found->level);
            audio.PushStream(found->stream, samples.data(), samples.size());
        }
    }
    return std::min(peak, 1.0f);
}

void PredationGame::UpdateMicrophoneTest(float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    // Only while its button is on the screen
    m_micTest = m_micTest && m_settingsOpen && (m_paused || m_screen == Screen::Title);
    if (!m_micTest)
    {
        if (m_micTestStream != kInvalidStream)
        {
            audio.CloseStream(m_micTestStream);
            m_micTestStream = kInvalidStream;
            m_microphone.Stop();
        }
        return;
    }

    if (m_micTestStream == kInvalidStream)
    {
        VoiceCapture::Settings settings;
        settings.sampleRate = 48000;
        settings.deviceId = static_cast<uint32_t>(std::max(cv_voiceDevice.Get(), 0));
        if (!m_microphone.Start(settings))
        {
            m_micTest = false;
            return;
        }
        m_micTestStream = audio.OpenStream(48000);
        if (m_micTestStream == kInvalidStream)
        {
            m_microphone.Stop();
            m_micTest = false;
            return;
        }
        AudioEngine::PlayDesc desc;
        desc.stream = m_micTestStream;
        desc.helmet = true;
        desc.positioned = false;
        desc.gain = 1.0f;
        audio.Play(desc);
    }

    std::vector<float> frame;
    while (m_microphone.ReadFrame(frame))
    {
        m_voiceLevel = m_microphone.LastLevel();
        const bool sending = !cv_voiceOpenMic.Get() ||
                             m_microphone.ShouldTransmit(m_voiceLevel, cv_voiceThreshold.Get(), dt);
        if (sending)
        {
            m_voiceSendingFor = kVoiceSendingHold;
        }
        m_voiceSending = m_voiceSendingFor > 0.0f;
        if (sending)
        {
            LevelVoice(frame, m_micTestLevel);
            audio.PushStream(m_micTestStream, frame.data(), frame.size());
        }
    }
}

} // namespace pred
