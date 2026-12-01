#include "Engine/Audio/AudioEngine.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"

#include <SDL3/SDL.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace pred
{
namespace
{

// How fast a voice's channel gains are allowed to change, per frame of output, when a source moves
// or the listener turns. A gain that jumps from one buffer to the next is a click, and a click is
// the single most audible fault a mixer has. At 48 kHz this crosses the whole range in about eight
// milliseconds, which is faster than anything anybody can hear moving and slow enough to be silent.
constexpr float kGainStep = 1.0f / 384.0f;

void SDLCALL FeedStream(void* userdata, SDL_AudioStream* stream, int additional, int /*total*/)
{
    auto* engine = static_cast<AudioEngine*>(userdata);
    if (engine == nullptr || additional <= 0)
    {
        return;
    }

    // Asked for bytes, thought about in frames. Interleaved stereo floats, so one frame is eight
    // bytes; a request that is not a whole number of them is rounded down rather than trusted.
    constexpr int kBytesPerFrame = static_cast<int>(sizeof(float)) * 2;
    int framesWanted = additional / kBytesPerFrame;
    // And a little over, kept queued: the least the device asks for leaves nothing in hand, and a slow moment in the mix
    // on a slower machine was then a moment the speaker had nothing to play -- a crackle.
    const int queuedFrames = SDL_GetAudioStreamQueued(stream) / kBytesPerFrame;
    const int aheadFrames = engine->SampleRate() * 30 / 1000;
    framesWanted = std::max(framesWanted, aheadFrames - queuedFrames);

    // In blocks, so a device asking for a quarter of a second at a time does not put a quarter of a
    // second of buffer on the stack.
    constexpr int kBlockFrames = 512;
    float block[kBlockFrames * 2];
    while (framesWanted > 0)
    {
        const int frames = std::min(framesWanted, kBlockFrames);
        engine->Mix(block, frames);
        SDL_PutAudioStreamData(stream, block, frames * kBytesPerFrame);
        framesWanted -= frames;
    }
}

} // namespace

AudioEngine::~AudioEngine()
{
    Shutdown();
}

bool AudioEngine::Init(const Settings& settings)
{
    Shutdown();
    m_settings = settings;
    BuildReverb();
    m_settings.sampleRate = std::clamp(settings.sampleRate, 8000, 192000);
    m_settings.maxVoices = std::clamp(settings.maxVoices, 1, 256);

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
        // No sound card, no driver, or a machine with audio switched off. The game is playable
        // without it, so this is said once and then forgotten about.
        PRED_LOG_WARN(Engine, "No audio: {}", SDL_GetError());
        return false;
    }

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = m_settings.sampleRate;

    m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, FeedStream, this);
    if (m_stream == nullptr)
    {
        PRED_LOG_WARN(Engine, "No audio device: {}", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }

    // Opened paused, which is the one thing about this API that catches everybody.
    SDL_ResumeAudioStreamDevice(m_stream);
    PRED_LOG_INFO(Engine, "Audio open: {} Hz stereo, up to {} voices", m_settings.sampleRate,
                  m_settings.maxVoices);
    return true;
}

void AudioEngine::Shutdown()
{
    if (m_stream != nullptr)
    {
        // Destroying the stream stops the callback, so nothing is mixing by the time the voices go.
        SDL_DestroyAudioStream(m_stream);
        m_stream = nullptr;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    std::lock_guard lock(m_mutex);
    m_voices.clear();
    m_streams.clear();
}

float AudioEngine::SecondsOf(SoundId sound) const
{
    std::lock_guard lock(m_mutex);
    return sound < m_sounds.size() ? m_sounds[sound].Seconds() : 0.0f;
}

SoundId AudioEngine::Add(const std::string& name, SoundData data)
{
    LoadingPulse();
    std::lock_guard lock(m_mutex);
    const auto existing = m_byName.find(name);
    if (existing != m_byName.end())
    {
        m_sounds[existing->second] = std::move(data);
        return existing->second;
    }
    if (m_sounds.size() >= kInvalidSound)
    {
        return kInvalidSound;
    }
    const auto id = static_cast<SoundId>(m_sounds.size());
    m_sounds.push_back(std::move(data));
    m_byName.emplace(name, id);
    return id;
}

SoundId AudioEngine::Find(const std::string& name) const
{
    std::lock_guard lock(m_mutex);
    const auto found = m_byName.find(name);
    return found == m_byName.end() ? kInvalidSound : found->second;
}

std::string AudioEngine::NameOf(SoundId id) const
{
    std::lock_guard lock(m_mutex);
    for (const auto& [name, known] : m_byName)
    {
        if (known == id)
        {
            return name;
        }
    }
    return "?";
}

void AudioEngine::SetVoiceOcclusion(VoiceId id, float occlusion)
{
    std::lock_guard lock(m_mutex);
    if (Voice* voice = FindVoice(id))
    {
        voice->occlusion = std::isfinite(occlusion) ? std::clamp(occlusion, 0.0f, 2.0f) : 0.0f;
    }
}

void AudioEngine::SetRoom(const Room& room)
{
    std::lock_guard lock(m_mutex);
    // (Eased towards, so one value not a number stayed for ever, the reverb with it: kept out -- FIX 820.)
    if (!std::isfinite(room.size) || !std::isfinite(room.damping) || !std::isfinite(room.wet))
    {
        return;
    }
    m_room.size = std::clamp(room.size, 0.0f, 1.0f);
    m_room.damping = std::clamp(room.damping, 0.0f, 1.0f);
    m_room.wet = std::clamp(room.wet, 0.0f, 1.0f);
}

void AudioEngine::SetSubmerged(float amount)
{
    std::lock_guard lock(m_mutex);
    m_submerged = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : m_submerged;
}

void AudioEngine::SetVacuum(float amount)
{
    std::lock_guard lock(m_mutex);
    m_vacuum = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : m_vacuum;
}

void AudioEngine::BuildReverb()
{
    // The classic Freeverb lengths, which were tuned at 44.1 kHz, scaled to the rate the mix runs at.
    static const int kComb[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static const int kAllPass[4] = {556, 441, 341, 225};
    constexpr int kSpread = 23;
    const float scale = static_cast<float>(m_settings.sampleRate) / 44100.0f;
    for (int ear = 0; ear < 2; ++ear)
    {
        for (int i = 0; i < 8; ++i)
        {
            Comb& comb = m_combs[static_cast<size_t>(ear * 8 + i)];
            comb.buffer.assign(static_cast<size_t>(static_cast<float>(kComb[i] + ear * kSpread) * scale) + 1, 0.0f);
            comb.at = 0;
            comb.store = 0.0f;
        }
        for (int i = 0; i < 4; ++i)
        {
            AllPass& pass = m_allPasses[static_cast<size_t>(ear * 4 + i)];
            pass.buffer.assign(static_cast<size_t>(static_cast<float>(kAllPass[i] + ear * kSpread) * scale) + 1, 0.0f);
            pass.at = 0;
        }
    }
    m_roomMixed = m_room;
}

void AudioEngine::ProcessReverb(const float* send, float* out, int frames)
{
    if (m_combs[0].buffer.empty())
    {
        BuildReverb();
    }
    const float ease = 1.0f - std::exp(-static_cast<float>(frames) / (0.5f * static_cast<float>(m_settings.sampleRate)));
    m_roomMixed.size += (m_room.size - m_roomMixed.size) * ease;
    m_roomMixed.damping += (m_room.damping - m_roomMixed.damping) * ease;
    m_roomMixed.wet += (m_room.wet - m_roomMixed.wet) * ease;
    const float feedback = 0.7f + 0.28f * m_roomMixed.size;
    const float damp = 0.2f + 0.6f * m_roomMixed.damping;
    const float wet = m_roomMixed.wet * (m_muted ? 0.0f : 1.0f);
    for (int frame = 0; frame < frames; ++frame)
    {
        const float input = send[frame] * 0.015f;
        for (int ear = 0; ear < 2; ++ear)
        {
            float sum = 0.0f;
            for (int i = 0; i < 8; ++i)
            {
                Comb& comb = m_combs[static_cast<size_t>(ear * 8 + i)];
                const float delayed = comb.buffer[comb.at];
                comb.store = delayed * (1.0f - damp) + comb.store * damp;
                comb.buffer[comb.at] = input + comb.store * feedback;
                comb.at = (comb.at + 1) % comb.buffer.size();
                sum += delayed;
            }
            for (int i = 0; i < 4; ++i)
            {
                AllPass& pass = m_allPasses[static_cast<size_t>(ear * 4 + i)];
                const float delayed = pass.buffer[pass.at];
                const float output = -sum + delayed;
                pass.buffer[pass.at] = sum + delayed * 0.5f;
                pass.at = (pass.at + 1) % pass.buffer.size();
                sum = output;
            }
            out[static_cast<size_t>(frame) * 2 + static_cast<size_t>(ear)] += sum * wet;
        }
    }
}

VoiceId AudioEngine::Play(const PlayDesc& desc)
{
    std::lock_guard lock(m_mutex);
    if (desc.stream != kInvalidStream)
    {
        // A stream is allowed to be empty: that is the ordinary state of one at the moment somebody
        // starts talking, and refusing it here would mean the first syllable is the one that opens
        // the voice and therefore the one that is lost.
        if (FindStream(desc.stream) == nullptr)
        {
            return kInvalidVoice;
        }
    }
    else if (desc.sound >= m_sounds.size() || m_sounds[desc.sound].samples.empty())
    {
        return kInvalidVoice;
    }

    if (static_cast<int>(m_voices.size()) >= m_settings.maxVoices)
    {
        // Everything is busy. The quietest thing sounding gives way, which for a full mix is
        // whatever is furthest off: a footstep across the map losing to a gunshot beside you is the
        // right way round, and dropping the oldest instead would take the gunshot.
        auto quietest = m_voices.end();
        float worst = std::numeric_limits<float>::max();
        for (auto it = m_voices.begin(); it != m_voices.end(); ++it)
        {
            const float distance = it->positioned ? glm::distance(it->position, m_listenerPosition)
                                                  : 0.0f;
            const float loudness = it->gain / std::max(distance, 0.1f);
            if (!it->loop && loudness < worst)
            {
                worst = loudness;
                quietest = it;
            }
        }
        if (quietest == m_voices.end())
        {
            return kInvalidVoice;
        }
        m_voices.erase(quietest);
        ++m_stats.stolen;
    }

    Voice voice;
    voice.id = m_nextVoice++;
    if (m_nextVoice == kInvalidVoice)
    {
        ++m_nextVoice;
    }
    voice.sound = desc.sound;
    voice.stream = desc.stream;
    // (Played from where it cannot be -- not a number -- it is played where the listener is, never into the mix as that: FIX 820.)
    const bool placed = std::isfinite(desc.position.x) && std::isfinite(desc.position.y) && std::isfinite(desc.position.z);
    voice.position = placed ? desc.position : m_listenerPosition;
    voice.positioned = desc.positioned;
    voice.loop = desc.loop;
    voice.gain = std::isfinite(desc.gain) ? std::max(desc.gain, 0.0f) : 0.0f;
    voice.pitch = std::isfinite(desc.pitch) ? std::clamp(desc.pitch, 0.05f, 8.0f) : 1.0f;
    voice.nearDistance = std::max(desc.nearDistance, 0.01f);
    voice.farDistance = std::max(desc.farDistance, voice.nearDistance + 0.01f);
    voice.occlusion = std::isfinite(desc.occlusion) ? std::clamp(desc.occlusion, 0.0f, 2.0f) : 0.0f;
    voice.helmet = desc.helmet;
    voice.reverbSend = desc.reverbSend >= 0.0f ? std::min(desc.reverbSend, 1.0f) : (desc.positioned ? 1.0f : 0.3f);
    m_voices.push_back(voice);
    ++m_stats.started;
    return voice.id;
}

AudioEngine::Stream* AudioEngine::FindStream(StreamId id)
{
    const auto found = std::find_if(m_streams.begin(), m_streams.end(),
                                    [&](const Stream& candidate) { return candidate.id == id; });
    return found == m_streams.end() ? nullptr : &*found;
}

const AudioEngine::Stream* AudioEngine::FindStream(StreamId id) const
{
    const auto found = std::find_if(m_streams.begin(), m_streams.end(),
                                    [&](const Stream& candidate) { return candidate.id == id; });
    return found == m_streams.end() ? nullptr : &*found;
}

StreamId AudioEngine::OpenStream(int sampleRate)
{
    std::lock_guard lock(m_mutex);
    if (m_streams.size() >= kInvalidStream)
    {
        return kInvalidStream;
    }
    Stream stream;
    stream.id = m_nextStream++;
    if (m_nextStream == kInvalidStream)
    {
        m_nextStream = 0;
    }
    stream.sampleRate = std::clamp(sampleRate, 8000, 192000);
    m_streams.push_back(std::move(stream));
    return m_streams.back().id;
}

void AudioEngine::PushStream(StreamId stream, const float* samples, size_t count)
{
    if (samples == nullptr || count == 0)
    {
        return;
    }
    std::lock_guard lock(m_mutex);
    Stream* target = FindStream(stream);
    if (target == nullptr || !target->open)
    {
        return;
    }
    // (A sample that is not a number, or wildly out of range, from somebody's microphone or its decoding, kept out: one of them in
    // the mix stayed in the reverb's lines for good -- every sound gone for the rest of the game: you, 2026-11-30; FIX 820.)
    const size_t from = target->pending.size();
    target->pending.insert(target->pending.end(), samples, samples + count);
    for (size_t i = from; i < target->pending.size(); ++i)
    {
        float& sample = target->pending[i];
        sample = std::isfinite(sample) ? std::clamp(sample, -4.0f, 4.0f) : 0.0f;
    }

    // Past the cap, the oldest go.
    //
    // The alternative is to let the queue grow, and what that sounds like is somebody talking to you
    // from further and further in the past: a listener whose machine stalled for a second is then a
    // second behind the conversation for the rest of it and has no way to catch up. Dropping audio
    // is audible and being permanently late is worse.
    const auto cap = static_cast<size_t>(kMaxQueuedSeconds * static_cast<float>(target->sampleRate));
    if (target->pending.size() > cap)
    {
        const size_t drop = target->pending.size() - cap;
        target->pending.erase(target->pending.begin(),
                              target->pending.begin() + static_cast<ptrdiff_t>(drop));
        target->consumed += drop;
    }
}

size_t AudioEngine::StreamQueued(StreamId stream) const
{
    std::lock_guard lock(m_mutex);
    const Stream* target = FindStream(stream);
    return target == nullptr ? 0 : target->pending.size();
}

void AudioEngine::CloseStream(StreamId stream)
{
    std::lock_guard lock(m_mutex);
    Stream* target = FindStream(stream);
    if (target == nullptr)
    {
        return;
    }
    // Marked rather than removed. Whatever has already arrived is still played out, and the voice
    // reading it ends when it reaches the end rather than being cut off mid-word.
    target->open = false;
}

void AudioEngine::Stop(VoiceId voice)
{
    std::lock_guard lock(m_mutex);
    const auto found = std::find_if(m_voices.begin(), m_voices.end(),
                                    [&](const Voice& candidate) { return candidate.id == voice; });
    if (found != m_voices.end())
    {
        // Marked rather than removed, so the mixer can take its gain down over a few hundred frames.
        // Cutting a sounding voice at a buffer boundary is a click.
        found->stopping = true;
        found->loop = false;
    }
}

void AudioEngine::StopAll()
{
    std::lock_guard lock(m_mutex);
    for (Voice& voice : m_voices)
    {
        voice.stopping = true;
        voice.loop = false;
    }
}

void AudioEngine::SetVoicePosition(VoiceId voice, const glm::vec3& position)
{
    std::lock_guard lock(m_mutex);
    if (Voice* found = FindVoice(voice); found != nullptr && std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z))
    {
        found->position = position;
    }
}

void AudioEngine::SetVoiceGain(VoiceId voice, float gain)
{
    std::lock_guard lock(m_mutex);
    if (Voice* found = FindVoice(voice); found != nullptr && std::isfinite(gain))
    {
        found->gain = std::max(gain, 0.0f);
    }
}

bool AudioEngine::IsPlaying(VoiceId voice) const
{
    std::lock_guard lock(m_mutex);
    return FindVoice(voice) != nullptr;
}

void AudioEngine::SetListener(const glm::vec3& position, const glm::vec3& forward,
                             const glm::vec3& up)
{
    std::lock_guard lock(m_mutex);
    // (Not where it cannot be -- a position that is not a number, from a camera between maps: kept where it was.)
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) || !std::isfinite(forward.x) ||
        !std::isfinite(forward.y) || !std::isfinite(forward.z))
    {
        return;
    }
    m_listenerPosition = position;
    const float length = glm::length(forward);
    m_listenerForward = length > 1e-5f ? forward / length : glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 right = glm::cross(m_listenerForward, up);
    const float rightLength = glm::length(right);
    // Looking straight up or down, forward and up line up and the cross product collapses. Keeping
    // the last good answer is right: which way your ears face has not changed.
    if (rightLength > 1e-4f)
    {
        m_listenerRight = right / rightLength;
    }
}

void AudioEngine::SetMasterGain(float gain)
{
    std::lock_guard lock(m_mutex);
    m_masterGain = std::clamp(gain, 0.0f, 4.0f);
}

void AudioEngine::SetWorldHeld(bool held)
{
    std::lock_guard lock(m_mutex);
    for (Voice& voice : m_voices)
    {
        voice.frozen = held && !voice.helmet;
        // (Faded back in from nothing when let go, not stepped in: a click otherwise.)
        voice.mixedLeft = -1.0f;
        voice.mixedRight = -1.0f;
    }
}

void AudioEngine::SetMuted(bool muted)
{
    std::lock_guard lock(m_mutex);
    m_muted = muted;
}

float AudioEngine::MasterGain() const
{
    std::lock_guard lock(m_mutex);
    return m_masterGain;
}

AudioEngine::Stats AudioEngine::GetStats() const
{
    std::lock_guard lock(m_mutex);
    Stats stats = m_stats;
    stats.voices = static_cast<int>(m_voices.size());
    return stats;
}

AudioEngine::Voice* AudioEngine::FindVoice(VoiceId id)
{
    const auto found = std::find_if(m_voices.begin(), m_voices.end(),
                                    [&](const Voice& candidate) { return candidate.id == id; });
    return found == m_voices.end() ? nullptr : &*found;
}

const AudioEngine::Voice* AudioEngine::FindVoice(VoiceId id) const
{
    const auto found = std::find_if(m_voices.begin(), m_voices.end(),
                                    [&](const Voice& candidate) { return candidate.id == id; });
    return found == m_voices.end() ? nullptr : &*found;
}

void AudioEngine::Mix(float* out, int frames)
{
    if (out == nullptr || frames <= 0)
    {
        return;
    }
    std::lock_guard lock(m_mutex);
    MixLocked(out, frames);
}

void AudioEngine::MixLocked(float* out, int frames)
{
    std::fill(out, out + static_cast<size_t>(frames) * 2, 0.0f);
    m_send.assign(static_cast<size_t>(frames), 0.0f);
    m_submergedMixed += (m_submerged - m_submergedMixed) * (1.0f - std::exp(-static_cast<float>(frames) / (0.15f * static_cast<float>(m_settings.sampleRate))));
    m_vacuumMixed += (m_vacuum - m_vacuumMixed) * (1.0f - std::exp(-static_cast<float>(frames) / (0.15f * static_cast<float>(m_settings.sampleRate))));

    for (size_t index = 0; index < m_voices.size();)
    {
        Voice& voice = m_voices[index];
        // Either a finished buffer or one that is still arriving. The difference is only where the
        // samples come from and what running out of them means: a sound that ends is over, a stream
        // that runs dry is waiting.
        Stream* stream = voice.stream != kInvalidStream ? FindStream(voice.stream) : nullptr;
        const SoundData* sound = stream == nullptr ? &m_sounds[voice.sound] : nullptr;
        if (stream == nullptr && sound == nullptr)
        {
            m_voices.erase(m_voices.begin() + static_cast<ptrdiff_t>(index));
            continue;
        }
        // (Held still: nothing of it heard, and where it has got to kept.)
        if (voice.frozen)
        {
            ++index;
            continue;
        }
        const int sourceRate = stream != nullptr ? stream->sampleRate : sound->sampleRate;
        const double rate = static_cast<double>(sourceRate) /
                            static_cast<double>(m_settings.sampleRate) * voice.pitch;

        // Where this voice sits, as two channel gains.
        //
        // Volume falls off between the near and far distances rather than by an inverse square.
        // Inverse square is what sound actually does and it is the wrong thing here: it is either
        // deafening at two metres or inaudible at twenty, and a game needs the same footstep to be
        // audible across a room and not overwhelming beside you. Two distances and a straight line
        // between them is a thing a person can tune by walking away from a sound.
        float left = voice.gain * (m_muted ? 0.0f : m_masterGain);
        float right = left;
        if (voice.positioned)
        {
            const glm::vec3 toSource = voice.position - m_listenerPosition;
            const float distance = glm::length(toSource);
            const float falloff =
                distance <= voice.nearDistance
                    ? 1.0f
                    : std::max(1.0f - (distance - voice.nearDistance) /
                                          (voice.farDistance - voice.nearDistance),
                               0.0f);
            // Which ear. The sideways part of the direction to the source, with the pan pulled in
            // as the source gets close: something a hand's width away is not in one ear only, it is
            // all around you, and panning it hard is the most obvious way a mix sounds wrong.
            const float sideways =
                distance > 1e-4f ? glm::dot(toSource / distance, m_listenerRight) : 0.0f;
            const float closeness = std::min(distance / std::max(voice.nearDistance, 0.01f), 1.0f);
            // (Under water hardly placed at all: sound comes through it four times as fast, too fast for the ears to tell the way.)
            const float pan = sideways * closeness * 0.85f * (1.0f - 0.7f * m_submergedMixed);
            // Constant power, so a sound crossing in front of you does not dip in the middle: the
            // two channels together hold the same energy at every angle, which is what the ear
            // hears rather than the amplitude in either one.
            //
            // And no louder than one at the extremes. Scaling this up so that a hard-panned sound
            // reaches full amplitude in its own channel is the obvious mistake and makes every
            // sound beside the listener clip on its own, before anything else is mixed in.
            const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
            // (In vacuum, only from close by: through the ground and the suit, a few metres at most.)
            const float carried = voice.helmet ? 1.0f : 1.0f - m_vacuumMixed * glm::smoothstep(2.0f, 7.0f, distance);
            left *= std::cos(angle) * falloff * carried;
            right *= std::sin(angle) * falloff * carried;
        }
        // Behind something: quieter, and dull -- the top taken off by a one-pole low-pass whose corner
        // falls from the top of hearing to about seven hundred hertz as the way is blocked. Eased, so a
        // source walking behind a pillar is heard to go behind it.
        if (voice.occlusionMixed < 0.0f)
        {
            voice.occlusionMixed = voice.occlusion;
        }
        voice.occlusionMixed += (voice.occlusion - voice.occlusionMixed) *
                                (1.0f - std::exp(-static_cast<float>(frames) / (0.08f * static_cast<float>(m_settings.sampleRate))));
        // (And under water or in vacuum, everything in the world dull, and quieter, whatever is in the way; not what is heard
        // in the helmet.)
        const float world = voice.helmet ? 0.0f : 1.0f;
        // (Past one, through the earth -- a cave or a basement heard from out on the ground, or the other way: far less of it, and only
        // its lowest -- FIX 779: heard as if through a wall, it carried up through the ground far too well.)
        const float buried = voice.positioned ? std::clamp(voice.occlusionMixed - 1.0f, 0.0f, 1.0f) : 0.0f;
        const float muffle = std::max({voice.positioned ? std::min(voice.occlusionMixed, 1.0f) : 0.0f, world * m_submergedMixed * 0.96f, world * m_vacuumMixed * 0.95f});
        const float corner = 18000.0f * std::pow(700.0f / 18000.0f, muffle) * (1.0f - 0.75f * buried);
        const float smooth = std::exp(-2.0f * 3.14159265f * corner / static_cast<float>(m_settings.sampleRate));
        const float through = 1.0f - world * (1.0f - (1.0f - 0.3f * m_submergedMixed) * (1.0f - 0.35f * m_vacuumMixed));
        left *= (1.0f - 0.5f * muffle) * through * (1.0f - 0.9f * buried);
        right *= (1.0f - 0.5f * muffle) * through * (1.0f - 0.9f * buried);
        // What goes to the room: as loud as the sound is where it is, not panned -- the room is all round.
        float send = voice.gain * (m_muted ? 0.0f : m_masterGain) * voice.reverbSend;
        if (voice.positioned)
        {
            const float distance = glm::length(voice.position - m_listenerPosition);
            // Further off, more of what is heard of it is the room.
            const float falloff = distance <= voice.nearDistance
                                      ? 1.0f
                                      : std::max(1.0f - (distance - voice.nearDistance) / (voice.farDistance - voice.nearDistance), 0.0f);
            send *= std::sqrt(falloff) * (1.0f - 0.3f * muffle) * (1.0f - world * m_vacuumMixed);
        }
        if (voice.stopping)
        {
            left = 0.0f;
            right = 0.0f;
            send = 0.0f;
        }

        // Started where it is meant to be rather than swept up from silence, or every sound would
        // begin with a fade nobody asked for.
        if (voice.mixedLeft < 0.0f)
        {
            voice.mixedLeft = left;
            voice.mixedRight = right;
        }

        bool finished = false;
        const double length =
            stream != nullptr ? 0.0 : static_cast<double>(sound->samples.size());
        for (int frame = 0; frame < frames; ++frame)
        {
            float value = 0.0f;
            if (stream != nullptr)
            {
                // The cursor counts samples since the stream opened, not samples into the buffer,
                // because the buffer keeps having its front thrown away as it is consumed.
                const uint64_t arrived = stream->consumed + stream->pending.size();
                const double position = voice.cursor - static_cast<double>(stream->consumed);
                const double ahead = static_cast<double>(arrived) - voice.cursor;
                if (voice.cursor + 1.0 >= static_cast<double>(arrived))
                {
                    // Run dry. A closed stream that has really is over; an open one waits for a little in hand
                    // again, and the cursor stays where it is: a hole in the network is a gap in the sound and not
                    // a reason to start reading the next words early.
                    if (!stream->open)
                    {
                        finished = true;
                        break;
                    }
                    voice.buffering = true;
                }
                else if (voice.buffering &&
                         (ahead >= kStreamLeadSeconds * static_cast<double>(stream->sampleRate) || !stream->open))
                {
                    voice.buffering = false;
                }
                if (voice.buffering)
                {
                    // Waiting: what was playing fades away over a few milliseconds rather than stopping dead.
                    voice.held *= 0.995f;
                    value = voice.held;
                }
                else
                {
                    const auto whole = static_cast<size_t>(position);
                    const float fraction = static_cast<float>(position - static_cast<double>(whole));
                    const float a = stream->pending[whole];
                    const float b = whole + 1 < stream->pending.size() ? stream->pending[whole + 1] : a;
                    value = a + (b - a) * fraction;
                    voice.held = value;
                }
            }
            else
            {
                if (voice.cursor >= length)
                {
                    if (!voice.loop)
                    {
                        finished = true;
                        break;
                    }
                    voice.cursor = std::fmod(voice.cursor, length);
                }

                // Linear interpolation between the two nearest samples. At a pitch of one this is
                // exact and costs nothing; away from one it is what stops a resampled sound
                // sounding gritty.
                const auto whole = static_cast<size_t>(voice.cursor);
                const float fraction = static_cast<float>(voice.cursor - static_cast<double>(whole));
                const float a = sound->samples[whole];
                const float b = whole + 1 < sound->samples.size()
                                    ? sound->samples[whole + 1]
                                    : (voice.loop ? sound->samples[0] : 0.0f);
                value = a + (b - a) * fraction;
            }

            voice.mixedLeft += std::clamp(left - voice.mixedLeft, -kGainStep, kGainStep);
            voice.mixedRight += std::clamp(right - voice.mixedRight, -kGainStep, kGainStep);

            if (!voice.primed)
            {
                voice.lowpass = value; // from its first sample, not swept up from silence
                voice.primed = true;
            }
            voice.lowpass = value + (voice.lowpass - value) * smooth;
            value = voice.lowpass;
            m_send[static_cast<size_t>(frame)] += value * send;
            out[static_cast<size_t>(frame) * 2] += value * voice.mixedLeft;
            out[static_cast<size_t>(frame) * 2 + 1] += value * voice.mixedRight;
            if (stream == nullptr || !voice.buffering)
            {
                voice.cursor += rate;
            }
        }

        // Everything this voice has read can go. The front of the queue is thrown away rather than
        // kept, because a conversation that ran for an hour would otherwise be an hour of audio
        // held in memory. One voice reads one stream, which is what makes this safe to do here.
        if (stream != nullptr && voice.cursor > static_cast<double>(stream->consumed))
        {
            const auto used = static_cast<size_t>(voice.cursor - static_cast<double>(stream->consumed));
            const size_t drop = std::min(used, stream->pending.size());
            if (drop > 0)
            {
                stream->pending.erase(stream->pending.begin(),
                                      stream->pending.begin() + static_cast<ptrdiff_t>(drop));
                stream->consumed += drop;
            }
        }

        // A stopping voice goes when it has faded out, which the gain step above guarantees within
        // a few hundred frames.
        if (voice.stopping && voice.mixedLeft <= 0.0f && voice.mixedRight <= 0.0f)
        {
            finished = true;
        }

        if (finished)
        {
            m_voices.erase(m_voices.begin() + static_cast<ptrdiff_t>(index));
        }
        else
        {
            ++index;
        }
    }

    // And nothing leaves here outside what a speaker can take -- by turning the whole mix down for a
    // moment, not by bending the waveform.
    //
    // This used to be a soft clipper: every sample over 0.7 run through a curve. That keeps a sample
    // under one, and it is distortion -- a waveform bent at the top is harmonics that were never in the
    // sound -- starting three decibels below full scale, where a gunshot, or two sounds on top of the
    // ambience, spend most of their time. It was heard as everything sounding compressed and wrong.
    //
    // Now: some headroom, so ordinary scenes never get near the top, and a limiter above it. Any frame
    // that would pass the ceiling pulls the gain down to exactly what fits, at once; the gain then
    // recovers over about a tenth of a second. A loud moment gets a little quieter, briefly, and
    // nothing is ever reshaped.
    // Nothing that is not a number goes on (FIX 820): one such sample in the mix -- a voice at a position that is not a number, a
    // microphone's bad frame -- went round the reverb's lines for ever, and every sound in the game was gone until it was restarted.
    // Found, that block is silence, and the reverb and the limiter start again clean.
    {
        bool bad = !std::isfinite(m_limiterGain);
        for (int i = 0; i < frames * 2 && !bad; ++i)
        {
            bad = !std::isfinite(out[i]);
        }
        for (int i = 0; i < frames && !bad; ++i)
        {
            bad = !std::isfinite(m_send[static_cast<size_t>(i)]);
        }
        if (bad)
        {
            std::fill(out, out + static_cast<size_t>(frames) * 2, 0.0f);
            std::fill(m_send.begin(), m_send.end(), 0.0f);
            BuildReverb();
            m_limiterGain = 1.0f;
            m_submergedMixed = std::isfinite(m_submergedMixed) ? m_submergedMixed : m_submerged;
            m_vacuumMixed = std::isfinite(m_vacuumMixed) ? m_vacuumMixed : m_vacuum;
            for (Voice& voice : m_voices)
            {
                if (!std::isfinite(voice.position.x) || !std::isfinite(voice.position.y) || !std::isfinite(voice.position.z) || !std::isfinite(voice.gain))
                {
                    voice.position = m_listenerPosition;
                    voice.gain = 0.0f;
                }
                voice.lowpass = 0.0f;
                voice.mixedLeft = -1.0f;
                voice.mixedRight = -1.0f;
                voice.occlusionMixed = -1.0f;
            }
            ++m_stats.recovered;
        }
    }
    // The room, from everything that was sent to it.
    ProcessReverb(m_send.data(), out, frames);

    constexpr float kCeiling = 0.97f;
    const float release = 1.0f - std::exp(-1.0f / (0.12f * static_cast<float>(m_settings.sampleRate)));
    for (int frame = 0; frame < frames; ++frame)
    {
        float& left = out[frame * 2];
        float& right = out[frame * 2 + 1];
        left *= kHeadroom;
        right *= kHeadroom;
        m_limiterGain += (1.0f - m_limiterGain) * release;
        const float peak = std::max(std::abs(left), std::abs(right)) * m_limiterGain;
        if (peak > kCeiling)
        {
            m_limiterGain *= kCeiling / peak;
            ++m_stats.clipped;
        }
        left *= m_limiterGain;
        right *= m_limiterGain;
    }
    // (And once more on the way out, the room's reverb and the limiter in it: FIX 820.)
    for (int i = 0; i < frames * 2; ++i)
    {
        if (!std::isfinite(out[i]))
        {
            std::fill(out, out + static_cast<size_t>(frames) * 2, 0.0f);
            BuildReverb();
            m_limiterGain = 1.0f;
            ++m_stats.recovered;
            break;
        }
    }
}

} // namespace pred
