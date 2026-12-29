#pragma once

#include "Engine/Audio/Sound.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <array>
#include <atomic>
#include <vector>

struct SDL_AudioStream;

namespace pred
{
using SoundId = uint16_t;
using VoiceId = uint32_t;
using StreamId = uint16_t;
inline constexpr SoundId kInvalidSound = 0xFFFF;
inline constexpr VoiceId kInvalidVoice = 0;
inline constexpr StreamId kInvalidStream = 0xFFFF;

class AudioEngine
{
public:
    // What the whole mix is scaled by before the limiter
    static constexpr float kHeadroom = 0.8f;
    // How much of a stream is held in hand before it plays, and again after it runs dry
    static constexpr float kStreamLeadSeconds = 0.06f;

    struct Settings
    {
        int sampleRate = 48000;
        // How many voices may sound at once
        int maxVoices = 48;
    };

    // How a sound is placed in the world
    struct PlayDesc
    {
        SoundId sound = kInvalidSound;
        StreamId stream = kInvalidStream;
        glm::vec3 position{0.0f};
        bool positioned = true;
        float gain = 1.0f;
        float pitch = 1.0f;
        bool loop = false;
        // Full volume within this, then falling away, and silent past the far one
        float nearDistance = 3.0f;
        float farDistance = 55.0f;
        // How much is in the way between it and the listener, 0 to 1
        float occlusion = 0.0f;
        // How much of it goes into the room's reverb, 0 to 1
        float reverbSend = -1.0f;
        // Heard inside the helmet
        bool helmet = false;
    };

    // The room the listener is in, as the reverb hears it
    struct Room
    {
        float size = 0.4f;
        float damping = 0.5f;
        float wet = 0.0f;
    };

    struct Stats
    {
        int voices = 0;       // sounding now
        uint32_t started = 0; // since the engine came up
        uint32_t stolen = 0;  // cut short because everything was busy
        uint32_t clipped = 0; // mixed frames that had to be limited
        uint32_t recovered = 0; // times the mix had to be started afresh
        uint32_t starved = 0;   // times nothing was left waiting for the device
    };

    // How many frames behind what comes out is: what is mixed waits, so the limiter is already down when a peak gets there
    static constexpr size_t kLookAhead = 96;
    AudioEngine() { ResetLimiter(); }
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    // Opens the device
    bool Init(const Settings& settings);
    void Shutdown();
    bool HasDevice() const { return m_stream != nullptr; }
    int SampleRate() const { return m_settings.sampleRate; }

    // Sounds
    SoundId Add(const std::string& name, SoundData data);
    // How long a sound runs, in seconds (0 for none)
    float SecondsOf(SoundId sound) const;
    SoundId Find(const std::string& name) const;
    // The name a sound was added under, for logs
    std::string NameOf(SoundId id) const;

    // Streams
    StreamId OpenStream(int sampleRate);
    // Appends samples
    void PushStream(StreamId stream, const float* samples, size_t count);
    // How much is waiting, in samples
    size_t StreamQueued(StreamId stream) const;
    void CloseStream(StreamId stream);

    // Playing
    VoiceId Play(const PlayDesc& desc);
    void Stop(VoiceId voice);
    void StopAll();
    void SetVoicePosition(VoiceId voice, const glm::vec3& position);
    void SetVoiceGain(VoiceId voice, float gain);
    void SetVoicePitch(VoiceId voice, float pitch);
    void SetVoiceOcclusion(VoiceId voice, float occlusion);
    // Heard over a hand radio: in the ear and thin. `broken`: how much of it is lost on the way, 0 to 1
    void SetVoiceRadio(VoiceId voice, bool radio, float broken = 0.0f);
    // The room the listener is in
    void SetRoom(const Room& room);
    // How far under water the listener's ears are, 0 to 1
    void SetSubmerged(float amount);
    // How far the listener is in vacuum, 0 to 1
    void SetVacuum(float amount);
    bool IsPlaying(VoiceId voice) const;

    void SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);
    void SetMasterGain(float gain);
    // Silence without forgetting the volume
    void SetMuted(bool muted);
    // Nothing to the speakers; everything is still mixed and can be captured
    void SetOutputOff(bool off);
    // Turned down for a while, 0 to 1, under the volume
    void SetHush(float level);
    // The world held still
    void SetWorldHeld(bool held);
    float MasterGain() const;

    // Mixes `frames` of interleaved stereo into `out`
    void Mix(float* out, int frames);

    Stats GetStats() const;
    // Keeps what is mixed from now, for so long
    void Capture(float seconds);
    // What was kept, once it is all there: interleaved stereo
    bool TakeCapture(std::vector<float>& out);
    // Every voice sounding, a line each
    std::vector<std::string> Sounding() const;

private:
    // Sound that is still arriving
    struct Stream
    {
        StreamId id = kInvalidStream;
        int sampleRate = 48000;
        std::vector<float> pending;
        uint64_t consumed = 0;
        bool open = true;
        // How much is kept waiting before it plays, more each time it has run dry
        float lead = kStreamLeadSeconds;
    };

    struct Voice
    {
        VoiceId id = kInvalidVoice;
        SoundId sound = kInvalidSound;
        StreamId stream = kInvalidStream;
        double cursor = 0.0;
        glm::vec3 position{0.0f};
        bool positioned = true;
        bool loop = false;
        float gain = 1.0f;
        float pitch = 1.0f;
        float nearDistance = 3.0f;
        float farDistance = 55.0f;
        bool stopping = false;
        // Where the last mix left this voice's two channel gains
        float mixedLeft = -1.0f;
        float mixedRight = -1.0f;
        float mixedSend = 0.0f;
        float occlusion = 0.0f;
        float occlusionMixed = -1.0f;
        float lowpass = 0.0f;   // the one-pole filter's memory
        float felt = 0.0f;      // and a second one's, for what comes through the body
        bool primed = false;
        // A stream's
        bool buffering = true;
        float held = 0.0f;
        float resumed = 0.0f; // faded in again after running dry, 0 to 1
        float reverbSend = 1.0f;
        bool helmet = false;
        bool frozen = false;
        // Over a radio, eased in and out, and its filters' memories
        bool radio = false;
        float radioMixed = 0.0f;
        float radioHigh = 0.0f;
        float radioLow1 = 0.0f;
        float radioLow2 = 0.0f;
        uint32_t radioNoise = 0x9E3779B9u;
        // Whether this moment of it gets through, how long for, and how far that has taken
        float radioBroken = 0.0f;
        float radioThrough = 1.0f;
        float radioThroughMixed = 1.0f;
        int radioHeldFor = 0;
    };

    // A Schroeder-Moorer reverb (the Freeverb arrangement)
    struct Comb
    {
        std::vector<float> buffer;
        size_t at = 0;
        float store = 0.0f;
    };
    struct AllPass
    {
        std::vector<float> buffer;
        size_t at = 0;
    };
    void BuildReverb();
    void ProcessReverb(const float* send, float* out, int frames);
    std::array<Comb, 16> m_combs;       // 8 left, 8 right
    std::array<AllPass, 8> m_allPasses; // 4 left, 4 right
    std::vector<float> m_send;
    Room m_room;
    Room m_roomMixed;
    float m_submerged = 0.0f;
    float m_submergedMixed = 0.0f;
    float m_vacuum = 0.0f;
    float m_vacuumMixed = 0.0f;

    std::vector<float> m_captured;
    size_t m_captureWanted = 0;

    // Keeps the device in sound, on a thread of its own
    void Feed();
    std::thread m_feeder;
    std::atomic<bool> m_feeding{false};

    void MixLocked(float* out, int frames);
    Voice* FindVoice(VoiceId id);
    const Voice* FindVoice(VoiceId id) const;

    Stream* FindStream(StreamId id);
    const Stream* FindStream(StreamId id) const;

    Settings m_settings;
    SDL_AudioStream* m_stream = nullptr;
    // How much a stream may hold before the oldest is thrown away
    static constexpr float kMaxQueuedSeconds = 0.5f;
    std::vector<Stream> m_streams;
    StreamId m_nextStream = 0;

    // One lock over the voices and the listener
    mutable std::mutex m_mutex;
    // Those waiting for it: the mixer lets them in between one block and the next
    mutable std::atomic<int> m_asking{0};
    class Hold
    {
    public:
        explicit Hold(const AudioEngine& engine);
        ~Hold();
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        const AudioEngine& m_engine;
    };
    std::vector<Voice> m_voices;
    std::vector<SoundData> m_sounds;
    std::vector<size_t> m_loopFades; // how many samples of each go into its start again where its ends do not meet
    std::unordered_map<std::string, SoundId> m_byName;

    glm::vec3 m_listenerPosition{0.0f};
    glm::vec3 m_listenerForward{0.0f, 0.0f, -1.0f};
    glm::vec3 m_listenerRight{1.0f, 0.0f, 0.0f};
    float m_masterGain = 1.0f;
    float m_hush = 1.0f;
    void ResetLimiter();
    void Limit(float* out, int frames);
    std::array<float, kLookAhead * 2> m_limitWaiting{};
    std::array<float, kLookAhead + 1> m_limitNeeds{};
    std::array<float, kLookAhead> m_limitGains{};
    size_t m_limitAt = 0;
    size_t m_limitNeedAt = 0;
    int m_limitHeld = 0; // frames still waiting that need it down
    float m_limitEased = 1.0f;
    double m_limitSum = static_cast<double>(kLookAhead);
    bool m_muted = false;
    bool m_outputOff = false;
    VoiceId m_nextVoice = 1;
    Stats m_stats;
};

} // namespace pred
