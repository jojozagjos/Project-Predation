#include "Engine/Audio/AudioEngine.h"

#include "Engine/Core/Denormals.h"
#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"

#include <SDL3/SDL.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace pred
{
namespace
{
// How fast a voice's channel gains are allowed to change, per frame of output
constexpr float kGainStep = 1.0f / 384.0f;
constexpr float kStreamLeadMost = 0.22f;

// How much mixed sound is kept waiting for the device, seconds, and at most when that proves too little
constexpr float kReserve = 0.045f;
constexpr float kReserveMost = 0.12f;

// How much of a loop is faded into its start where the two do not meet
size_t LoopFade(const SoundData& data)
{
    const std::vector<float>& samples = data.samples;
    const size_t n = samples.size();
    const size_t fade = std::min(static_cast<size_t>(data.sampleRate / 20), n / 4);
    if (fade < 64)
    {
        return 0;
    }
    float step = 0.0f;
    for (size_t i = n - fade; i + 1 < n; ++i)
    {
        step += std::abs(samples[i + 1] - samples[i]);
    }
    step /= static_cast<float>(fade);
    return std::abs(samples[0] - samples[n - 1]) > step * 3.0f + 0.0005f ? fade : 0;
}

} // namespace

AudioEngine::Hold::Hold(const AudioEngine& engine) : m_engine(engine)
{
    if (!m_engine.m_mutex.try_lock())
    {
        const auto from = std::chrono::steady_clock::now();
        m_engine.m_asking.fetch_add(1, std::memory_order_acq_rel);
        m_engine.m_mutex.lock();
        m_engine.m_asking.fetch_sub(1, std::memory_order_acq_rel);
        const double waited = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        if (waited > 2.0)
        {
            PRED_LOG_DEBUG(Engine, "Sound: held up {:.1f} ms", waited);
        }
    }
}

AudioEngine::Hold::~Hold()
{
    m_engine.m_mutex.unlock();
}

AudioEngine::~AudioEngine()
{
    Shutdown();
}

bool AudioEngine::Init(const Settings& settings)
{
    Shutdown();
    m_settings = settings;
    BuildReverb();
    ResetLimiter();
    m_settings.sampleRate = std::clamp(settings.sampleRate, 8000, 192000);
    m_settings.maxVoices = std::clamp(settings.maxVoices, 1, 256);

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
        // No sound card, no driver, or a machine with audio switched off
        PRED_LOG_WARN(Engine, "No audio: {}", SDL_GetError());
        return false;
    }

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    spec.freq = m_settings.sampleRate;

    m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (m_stream == nullptr)
    {
        PRED_LOG_WARN(Engine, "No audio device: {}", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }

    m_feeding = true;
    m_feeder = std::thread([this] { Feed(); });
    SDL_ResumeAudioStreamDevice(m_stream);
    PRED_LOG_INFO(Engine, "Audio open: {} Hz stereo, up to {} voices", m_settings.sampleRate,
                  m_settings.maxVoices);
    return true;
}

void AudioEngine::Feed()
{
    // Mixed here, never on the device's own thread: whatever holds this up, what waits plays on
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
    // What fades out to nothing
    FlushDenormals();
    constexpr int kBytesPerFrame = static_cast<int>(sizeof(float)) * 2;
    constexpr int kBlockFrames = 256;
    float block[kBlockFrames * 2];
    float reserve = kReserve;
    bool started = false;
    while (m_feeding)
    {
        const int waiting = SDL_GetAudioStreamQueued(m_stream) / kBytesPerFrame;
        if (started && waiting == 0)
        {
            reserve = std::min(reserve + 0.02f, kReserveMost);
            const Hold lock(*this);
            ++m_stats.starved;
        }
        const int wanted = static_cast<int>(reserve * static_cast<float>(m_settings.sampleRate)) - waiting;
        for (int made = 0; made < wanted && m_feeding; made += kBlockFrames)
        {
            Mix(block, kBlockFrames);
            SDL_PutAudioStreamData(m_stream, block, kBlockFrames * kBytesPerFrame);
            started = true;
        }
        SDL_Delay(4);
    }
}

void AudioEngine::Shutdown()
{
    m_feeding = false;
    if (m_feeder.joinable())
    {
        m_feeder.join();
    }
    if (m_stream != nullptr)
    {
        SDL_DestroyAudioStream(m_stream);
        m_stream = nullptr;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    const Hold lock(*this);
    m_voices.clear();
    m_streams.clear();
}

float AudioEngine::SecondsOf(SoundId sound) const
{
    const Hold lock(*this);
    return sound < m_sounds.size() ? m_sounds[sound].Seconds() : 0.0f;
}

SoundId AudioEngine::Add(const std::string& name, SoundData data)
{
    LoadingPulse();
    const Hold lock(*this);
    const auto existing = m_byName.find(name);
    if (existing != m_byName.end())
    {
        m_loopFades[existing->second] = LoopFade(data);
        m_sounds[existing->second] = std::move(data);
        return existing->second;
    }
    if (m_sounds.size() >= kInvalidSound)
    {
        return kInvalidSound;
    }
    const auto id = static_cast<SoundId>(m_sounds.size());
    m_loopFades.push_back(LoopFade(data));
    m_sounds.push_back(std::move(data));
    m_byName.emplace(name, id);
    return id;
}

SoundId AudioEngine::Find(const std::string& name) const
{
    const Hold lock(*this);
    const auto found = m_byName.find(name);
    return found == m_byName.end() ? kInvalidSound : found->second;
}

std::string AudioEngine::NameOf(SoundId id) const
{
    const Hold lock(*this);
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
    const Hold lock(*this);
    if (Voice* voice = FindVoice(id))
    {
        voice->occlusion = std::isfinite(occlusion) ? std::clamp(occlusion, 0.0f, 2.0f) : 0.0f;
    }
}

void AudioEngine::SetVoiceRadio(VoiceId id, bool radio, float broken)
{
    const Hold lock(*this);
    if (Voice* voice = FindVoice(id))
    {
        voice->radio = radio;
        voice->radioBroken = std::isfinite(broken) ? std::clamp(broken, 0.0f, 1.0f) : 0.0f;
    }
}

void AudioEngine::SetRoom(const Room& room)
{
    const Hold lock(*this);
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
    const Hold lock(*this);
    m_submerged = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : m_submerged;
}

void AudioEngine::SetVacuum(float amount)
{
    const Hold lock(*this);
    m_vacuum = std::isfinite(amount) ? std::clamp(amount, 0.0f, 1.0f) : m_vacuum;
}

void AudioEngine::BuildReverb()
{
    // The classic Freeverb lengths, which were tuned at 44.1 kHz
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
    const Hold lock(*this);
    if (desc.stream != kInvalidStream)
    {
        // A stream is allowed to be empty
        if (FindStream(desc.stream) == nullptr)
        {
            return kInvalidVoice;
        }
    }
    else if (desc.sound >= m_sounds.size() || m_sounds[desc.sound].samples.empty())
    {
        return kInvalidVoice;
    }

    if (std::count_if(m_voices.begin(), m_voices.end(), [](const Voice& voice) { return voice.id != kInvalidVoice; }) >= m_settings.maxVoices)
    {
        // Everything is busy
        auto quietest = m_voices.end();
        float worst = std::numeric_limits<float>::max();
        for (auto it = m_voices.begin(); it != m_voices.end(); ++it)
        {
            const float distance = it->positioned ? glm::distance(it->position, m_listenerPosition)
                                                  : 0.0f;
            const float loudness = it->gain / std::max(distance, 0.1f);
            if (!it->loop && it->id != kInvalidVoice && loudness < worst)
            {
                worst = loudness;
                quietest = it;
            }
        }
        if (quietest == m_voices.end())
        {
            return kInvalidVoice;
        }
        // Nobody's now, and faded out
        quietest->id = kInvalidVoice;
        quietest->stopping = true;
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
    const Hold lock(*this);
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
    const Hold lock(*this);
    Stream* target = FindStream(stream);
    if (target == nullptr || !target->open)
    {
        return;
    }
    const size_t from = target->pending.size();
    target->pending.insert(target->pending.end(), samples, samples + count);
    for (size_t i = from; i < target->pending.size(); ++i)
    {
        float& sample = target->pending[i];
        sample = std::isfinite(sample) ? std::clamp(sample, -4.0f, 4.0f) : 0.0f;
    }

    // Past the cap, the oldest go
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
    const Hold lock(*this);
    const Stream* target = FindStream(stream);
    return target == nullptr ? 0 : target->pending.size();
}

void AudioEngine::CloseStream(StreamId stream)
{
    const Hold lock(*this);
    Stream* target = FindStream(stream);
    if (target == nullptr)
    {
        return;
    }
    // Marked rather than removed
    target->open = false;
}

void AudioEngine::Stop(VoiceId voice)
{
    const Hold lock(*this);
    if (Voice* found = FindVoice(voice))
    {
        found->stopping = true;
        found->loop = false;
    }
}

void AudioEngine::StopAll()
{
    const Hold lock(*this);
    for (Voice& voice : m_voices)
    {
        voice.stopping = true;
        voice.loop = false;
    }
}

void AudioEngine::SetVoicePosition(VoiceId voice, const glm::vec3& position)
{
    const Hold lock(*this);
    if (Voice* found = FindVoice(voice); found != nullptr && std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z))
    {
        found->position = position;
    }
}

void AudioEngine::SetVoiceGain(VoiceId voice, float gain)
{
    const Hold lock(*this);
    if (Voice* found = FindVoice(voice); found != nullptr && std::isfinite(gain))
    {
        found->gain = std::max(gain, 0.0f);
    }
}

void AudioEngine::SetVoicePitch(VoiceId voice, float pitch)
{
    const Hold lock(*this);
    if (Voice* found = FindVoice(voice); found != nullptr && std::isfinite(pitch))
    {
        found->pitch = std::clamp(pitch, 0.05f, 8.0f);
    }
}

bool AudioEngine::IsPlaying(VoiceId voice) const
{
    const Hold lock(*this);
    return FindVoice(voice) != nullptr;
}

void AudioEngine::SetListener(const glm::vec3& position, const glm::vec3& forward,
                             const glm::vec3& up)
{
    const Hold lock(*this);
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
    if (rightLength > 1e-4f)
    {
        m_listenerRight = right / rightLength;
    }
}

void AudioEngine::SetMasterGain(float gain)
{
    const Hold lock(*this);
    m_masterGain = std::clamp(gain, 0.0f, 4.0f);
}

void AudioEngine::SetHush(float level)
{
    const Hold lock(*this);
    m_hush = std::clamp(level, 0.0f, 1.0f);
}

void AudioEngine::SetWorldHeld(bool held)
{
    const Hold lock(*this);
    for (Voice& voice : m_voices)
    {
        voice.frozen = held && !voice.helmet;
    }
}

void AudioEngine::SetMuted(bool muted)
{
    const Hold lock(*this);
    m_muted = muted;
}

void AudioEngine::SetOutputOff(bool off)
{
    const Hold lock(*this);
    m_outputOff = off;
}

float AudioEngine::MasterGain() const
{
    const Hold lock(*this);
    return m_masterGain;
}

AudioEngine::Stats AudioEngine::GetStats() const
{
    const Hold lock(*this);
    Stats stats = m_stats;
    stats.voices = static_cast<int>(m_voices.size());
    return stats;
}

void AudioEngine::Capture(float seconds)
{
    const Hold lock(*this);
    m_captured.clear();
    m_captureWanted = static_cast<size_t>(std::clamp(seconds, 0.1f, 60.0f) * static_cast<float>(m_settings.sampleRate)) * 2;
    m_captured.reserve(m_captureWanted + 2048);
}

bool AudioEngine::TakeCapture(std::vector<float>& out)
{
    const Hold lock(*this);
    if (m_captureWanted == 0 || m_captured.size() < m_captureWanted)
    {
        return false;
    }
    out = std::move(m_captured);
    m_captured = {};
    m_captureWanted = 0;
    return true;
}

std::vector<std::string> AudioEngine::Sounding() const
{
    const Hold lock(*this);
    std::vector<std::string> lines;
    for (const Voice& voice : m_voices)
    {
        const auto named = std::find_if(m_byName.begin(), m_byName.end(), [&](const auto& each) { return voice.stream == kInvalidStream && each.second == voice.sound; });
        lines.push_back(fmt::format("{} gain {:.2f} pitch {:.2f} heard {:.3f} {:.3f}{}{}", named != m_byName.end() ? named->first : "(a voice)", voice.gain, voice.pitch,
                                    voice.mixedLeft, voice.mixedRight, voice.loop ? " loop" : "", voice.positioned ? fmt::format(" {:.0f} m", glm::distance(voice.position, m_listenerPosition)) : ""));
    }
    return lines;
}

AudioEngine::Voice* AudioEngine::FindVoice(VoiceId id)
{
    const auto found = std::find_if(m_voices.begin(), m_voices.end(),
                                    [&](const Voice& candidate) { return candidate.id == id; });
    return id == kInvalidVoice || found == m_voices.end() ? nullptr : &*found;
}

const AudioEngine::Voice* AudioEngine::FindVoice(VoiceId id) const
{
    const auto found = std::find_if(m_voices.begin(), m_voices.end(),
                                    [&](const Voice& candidate) { return candidate.id == id; });
    return id == kInvalidVoice || found == m_voices.end() ? nullptr : &*found;
}

void AudioEngine::ResetLimiter()
{
    m_limitWaiting.fill(0.0f);
    m_limitNeeds.fill(1.0f);
    m_limitGains.fill(1.0f);
    m_limitAt = m_limitNeedAt = 0;
    m_limitHeld = 0;
    m_limitEased = 1.0f;
    m_limitSum = static_cast<double>(kLookAhead);
}

void AudioEngine::Limit(float* out, int frames)
{
    constexpr float kCeiling = 0.97f;
    const float release = 1.0f - std::exp(-1.0f / (0.12f * static_cast<float>(m_settings.sampleRate)));
    for (int frame = 0; frame < frames; ++frame)
    {
        float& left = out[frame * 2];
        float& right = out[frame * 2 + 1];
        const float inLeft = left * kHeadroom;
        const float inRight = right * kHeadroom;
        const float peak = std::max(std::abs(inLeft), std::abs(inRight));
        const float need = peak > kCeiling ? kCeiling / peak : 1.0f;
        m_stats.clipped += need < 1.0f ? 1 : 0;
        m_limitNeeds[m_limitNeedAt] = need;
        m_limitNeedAt = (m_limitNeedAt + 1) % m_limitNeeds.size();
        m_limitHeld = need < 1.0f ? static_cast<int>(m_limitNeeds.size()) : std::max(m_limitHeld - 1, 0);
        const float least = m_limitHeld > 0 ? *std::min_element(m_limitNeeds.begin(), m_limitNeeds.end()) : 1.0f;
        m_limitEased = std::min(least, m_limitEased + (1.0f - m_limitEased) * release);
        // Averaged over what waits, so it comes down as a slope
        m_limitSum += static_cast<double>(m_limitEased) - static_cast<double>(m_limitGains[m_limitAt]);
        m_limitGains[m_limitAt] = m_limitEased;
        const float gain = static_cast<float>(m_limitSum / static_cast<double>(kLookAhead));
        left = std::clamp(m_limitWaiting[m_limitAt * 2] * gain, -1.0f, 1.0f);
        right = std::clamp(m_limitWaiting[m_limitAt * 2 + 1] * gain, -1.0f, 1.0f);
        m_limitWaiting[m_limitAt * 2] = inLeft;
        m_limitWaiting[m_limitAt * 2 + 1] = inRight;
        m_limitAt = (m_limitAt + 1) % kLookAhead;
    }
}

void AudioEngine::Mix(float* out, int frames)
{
    if (out == nullptr || frames <= 0)
    {
        return;
    }
    // Whoever is waiting goes first
    while (m_asking.load(std::memory_order_acquire) > 0)
    {
        std::this_thread::yield();
    }
    const std::lock_guard mixing(m_mutex);
    MixLocked(out, frames);
}

void AudioEngine::MixLocked(float* out, int frames)
{
    std::fill(out, out + static_cast<size_t>(frames) * 2, 0.0f);
    m_send.assign(static_cast<size_t>(frames), 0.0f);
    m_submergedMixed += (m_submerged - m_submergedMixed) * (1.0f - std::exp(-static_cast<float>(frames) / (0.15f * static_cast<float>(m_settings.sampleRate))));
    m_vacuumMixed += (m_vacuum - m_vacuumMixed) * (1.0f - std::exp(-static_cast<float>(frames) / (0.5f * static_cast<float>(m_settings.sampleRate))));

    for (size_t index = 0; index < m_voices.size();)
    {
        Voice& voice = m_voices[index];
        // Either a finished buffer or one that is still arriving
        Stream* stream = voice.stream != kInvalidStream ? FindStream(voice.stream) : nullptr;
        const SoundData* sound = stream == nullptr ? &m_sounds[voice.sound] : nullptr;
        if (stream == nullptr && sound == nullptr)
        {
            m_voices.erase(m_voices.begin() + static_cast<ptrdiff_t>(index));
            continue;
        }
        // Held still, once it has faded out
        if (voice.frozen && voice.mixedLeft <= 0.0f && voice.mixedRight <= 0.0f && voice.mixedSend <= 0.0f)
        {
            ++index;
            continue;
        }
        const int sourceRate = stream != nullptr ? stream->sampleRate : sound->sampleRate;
        const double rate = static_cast<double>(sourceRate) /
                            static_cast<double>(m_settings.sampleRate) * voice.pitch;

        // Where this voice sits, as two channel gains
        float left = voice.gain * (m_muted ? 0.0f : m_masterGain * m_hush);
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
            // Which ear
            const float sideways =
                distance > 1e-4f ? glm::dot(toSource / distance, m_listenerRight) : 0.0f;
            const float closeness = std::min(distance / std::max(voice.nearDistance, 0.01f), 1.0f);
            // Under water hardly placed at all
            const float pan = sideways * closeness * 0.85f * (1.0f - 0.7f * m_submergedMixed);
            const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
            const float carried = voice.helmet ? 1.0f : 1.0f - m_vacuumMixed * glm::smoothstep(1.2f, 5.0f, distance);
            left *= std::cos(angle) * falloff * carried;
            right *= std::sin(angle) * falloff * carried;
        }
        // Behind something
        if (voice.occlusionMixed < 0.0f)
        {
            voice.occlusionMixed = voice.occlusion;
        }
        voice.occlusionMixed += (voice.occlusion - voice.occlusionMixed) *
                                (1.0f - std::exp(-static_cast<float>(frames) / (0.08f * static_cast<float>(m_settings.sampleRate))));
        // Under water or in vacuum, everything in the world dull, and quieter
        const float world = voice.helmet ? 0.0f : 1.0f;
        const float buried = voice.positioned ? std::clamp(voice.occlusionMixed - 1.0f, 0.0f, 1.0f) : 0.0f;
        const float muffle = std::max({voice.positioned ? std::min(voice.occlusionMixed, 1.0f) : 0.0f, world * m_submergedMixed * 0.96f, world * m_vacuumMixed * 0.95f});
        const float corner = 18000.0f * std::pow(700.0f / 18000.0f, muffle) * (1.0f - 0.75f * buried);
        const float smooth = std::exp(-2.0f * 3.14159265f * corner / static_cast<float>(m_settings.sampleRate));
        // With no air only what is touched is heard, up through the suit: its low end
        const float touched = world * m_vacuumMixed;
        const float feltKeep = std::exp(-2.0f * 3.14159265f * 260.0f / static_cast<float>(m_settings.sampleRate));
        const float through = 1.0f - world * (1.0f - (1.0f - 0.3f * m_submergedMixed) * (1.0f - 0.35f * m_vacuumMixed));
        left *= (1.0f - 0.5f * muffle) * through * (1.0f - 0.9f * buried);
        right *= (1.0f - 0.5f * muffle) * through * (1.0f - 0.9f * buried);
        // What goes to the room
        float send = voice.gain * (m_muted ? 0.0f : m_masterGain * m_hush) * voice.reverbSend;
        if (voice.positioned)
        {
            const float distance = glm::length(voice.position - m_listenerPosition);
            // Further off, more of what is heard of it is the room
            const float falloff = distance <= voice.nearDistance
                                      ? 1.0f
                                      : std::max(1.0f - (distance - voice.nearDistance) / (voice.farDistance - voice.nearDistance), 0.0f);
            send *= std::sqrt(falloff) * (1.0f - 0.3f * muffle) * (1.0f - world * m_vacuumMixed);
        }
        if (voice.stopping || voice.frozen)
        {
            left = 0.0f;
            right = 0.0f;
            send = 0.0f;
        }

        if (voice.mixedLeft < 0.0f)
        {
            voice.mixedLeft = left;
            voice.mixedRight = right;
            voice.mixedSend = send;
        }
        // A radio: a narrow band, clipped a little, a hiss under it, in the middle of the head
        const float rate48 = static_cast<float>(m_settings.sampleRate);
        const float radioEase = 1.0f - std::exp(-1.0f / (0.04f * rate48));
        const float radioHighKeep = std::exp(-2.0f * 3.14159265f * 380.0f / rate48);
        const float radioLowKeep = std::exp(-2.0f * 3.14159265f * 2900.0f / rate48);
        const float radioGain = voice.stopping || voice.frozen ? 0.0f : voice.gain * (m_muted ? 0.0f : m_masterGain * m_hush) * 0.62f;

        bool finished = false;
        const double length =
            stream != nullptr ? 0.0 : static_cast<double>(sound->samples.size());
        const size_t loopFade = stream == nullptr && voice.loop ? m_loopFades[voice.sound] : 0;
        const double body = length - static_cast<double>(loopFade);
        // Its samples, read on past its end as it goes round
        const auto read = [&](size_t at)
        {
            const std::vector<float>& samples = sound->samples;
            if (at < samples.size())
            {
                return samples[at];
            }
            return voice.loop ? samples[std::min(at - samples.size() + loopFade, samples.size() - 1)] : 0.0f;
        };
        const auto between = [&](double at)
        {
            const auto whole = static_cast<size_t>(at);
            const float t = static_cast<float>(at - static_cast<double>(whole));
            const float b = read(whole);
            if (t < 1.0e-4f)
            {
                return b;
            }
            // A curve through the four round it
            const float a = whole > 0 ? read(whole - 1) : b;
            const float c = read(whole + 1);
            const float d = read(whole + 2);
            return b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
        };
        // What waits eased to its lead: the far microphone's clock is not this one's
        double streamRate = rate;
        if (stream != nullptr && !voice.buffering && stream->open)
        {
            const double waiting = (static_cast<double>(stream->consumed + stream->pending.size()) - voice.cursor) / static_cast<double>(stream->sampleRate);
            streamRate *= waiting > stream->lead * 2.0 ? 1.01 : waiting < stream->lead * 0.3 ? 0.99 : 1.0;
        }
        for (int frame = 0; frame < frames; ++frame)
        {
            float value = 0.0f;
            if (stream != nullptr)
            {
                // The cursor counts samples since the stream opened. What was dropped while too much was waiting is skipped
                voice.cursor = std::max(voice.cursor, static_cast<double>(stream->consumed));
                const uint64_t arrived = stream->consumed + stream->pending.size();
                const double position = voice.cursor - static_cast<double>(stream->consumed);
                const double ahead = static_cast<double>(arrived) - voice.cursor;
                if (voice.cursor + 1.0 >= static_cast<double>(arrived))
                {
                    // Run dry
                    if (!stream->open)
                    {
                        finished = true;
                        break;
                    }
                    stream->lead = voice.buffering ? stream->lead : std::min(stream->lead * 1.4f, kStreamLeadMost);
                    voice.buffering = true;
                    voice.resumed = 0.0f;
                }
                else if (voice.buffering &&
                         (ahead >= stream->lead * static_cast<double>(stream->sampleRate) || !stream->open))
                {
                    voice.buffering = false;
                }
                if (voice.buffering)
                {
                    voice.held *= 0.995f;
                    value = voice.held;
                }
                else
                {
                    const auto whole = std::min(static_cast<size_t>(position), stream->pending.size() - 1);
                    const float fraction = static_cast<float>(position - static_cast<double>(whole));
                    const float a = stream->pending[whole];
                    const float b = whole + 1 < stream->pending.size() ? stream->pending[whole + 1] : a;
                    voice.resumed = std::min(voice.resumed + 1.0f / 240.0f, 1.0f);
                    value = (a + (b - a) * fraction) * voice.resumed;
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
                    voice.cursor = static_cast<double>(loopFade) + std::fmod(voice.cursor - length, body);
                }
                value = between(voice.cursor);
                if (loopFade > 0 && voice.cursor > body)
                {
                    const float t = static_cast<float>((voice.cursor - body) / static_cast<double>(loopFade));
                    const float turn = t * 0.5f * 3.14159265f;
                    value = value * std::cos(turn) + between(voice.cursor - body) * std::sin(turn);
                }
            }

            voice.mixedLeft += std::clamp(left - voice.mixedLeft, -kGainStep, kGainStep);
            voice.mixedRight += std::clamp(right - voice.mixedRight, -kGainStep, kGainStep);
            voice.mixedSend += std::clamp(send - voice.mixedSend, -kGainStep, kGainStep);

            voice.radioMixed += ((voice.radio ? 1.0f : 0.0f) - voice.radioMixed) * radioEase;
            float radioValue = 0.0f;
            if (voice.radioMixed > 1e-4f)
            {
                voice.radioHigh = value + (voice.radioHigh - value) * radioHighKeep;
                const float band = value - voice.radioHigh;
                voice.radioLow1 = band + (voice.radioLow1 - band) * radioLowKeep;
                voice.radioLow2 = voice.radioLow1 + (voice.radioLow2 - voice.radioLow1) * radioLowKeep;
                voice.radioNoise = voice.radioNoise * 1664525u + 1013904223u;
                const float noise = static_cast<float>(voice.radioNoise >> 8) / 8388608.0f - 1.0f;
                // Pieces of it lost, a twentieth to a sixth of a second each
                if (--voice.radioHeldFor <= 0)
                {
                    const float draw = noise * 0.5f + 0.5f;
                    voice.radioThrough = draw < voice.radioBroken ? 0.06f : 1.0f;
                    voice.radioHeldFor = static_cast<int>((0.05f + 0.11f * std::fmod(draw * 7.0f, 1.0f)) * rate48);
                }
                voice.radioThroughMixed += (voice.radioThrough - voice.radioThroughMixed) * std::min(radioEase * 14.0f, 1.0f);
                const float hiss = noise * (0.006f + 0.02f * voice.radioBroken);
                radioValue = (std::tanh(voice.radioLow2 * 3.2f) * 0.42f * voice.radioThroughMixed + hiss * (voice.buffering ? 0.4f : 1.0f)) * radioGain * voice.radioMixed;
            }
            const float direct = 1.0f - voice.radioMixed;

            if (!voice.primed)
            {
                voice.lowpass = value;
                voice.felt = value;
                voice.primed = true;
            }
            voice.lowpass = value + (voice.lowpass - value) * smooth;
            voice.felt = voice.lowpass + (voice.felt - voice.lowpass) * feltKeep;
            value = voice.lowpass + (voice.felt * 1.7f - voice.lowpass) * touched;
            m_send[static_cast<size_t>(frame)] += value * voice.mixedSend * direct;
            out[static_cast<size_t>(frame) * 2] += value * voice.mixedLeft * direct + radioValue;
            out[static_cast<size_t>(frame) * 2 + 1] += value * voice.mixedRight * direct + radioValue;
            if (stream == nullptr || !voice.buffering)
            {
                voice.cursor += streamRate;
            }
        }

        // Everything this voice has read can go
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

    // Nothing leaves here outside what a speaker can take
    {
        bool bad = false;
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
    // The room, from everything that was sent to it
    ProcessReverb(m_send.data(), out, frames);

    Limit(out, frames);
    for (int i = 0; i < frames * 2; ++i)
    {
        if (!std::isfinite(out[i]))
        {
            std::fill(out, out + static_cast<size_t>(frames) * 2, 0.0f);
            BuildReverb();
            ResetLimiter();
            ++m_stats.recovered;
            break;
        }
    }
    if (m_captured.size() < m_captureWanted)
    {
        m_captured.insert(m_captured.end(), out, out + static_cast<size_t>(frames) * 2);
    }
    if (m_outputOff)
    {
        std::fill(out, out + static_cast<size_t>(frames) * 2, 0.0f);
    }
}

} // namespace pred
