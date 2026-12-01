#pragma once

#include "Engine/Audio/Sound.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <array>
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

// Everything this game makes a noise with.
//
// The shape of it is one decision, and the rest follows from it: the mixer is a plain function of a
// list of voices and a listener, so it can be run without a sound card and asserted on. Sound is
// the one subsystem where a bug is hard to see and easy to hear, and "play it and listen" is not a
// test anybody can run twice the same way. Attenuation, panning and when a voice ends are all
// arithmetic, and arithmetic can be checked.
//
// The device is therefore the outer layer rather than the middle of it. With no sound card, or with
// audio switched off, everything above still runs and Mix is simply never called: a headless smoke
// run makes no noise and takes no special path to do it.
class AudioEngine
{
public:
    // What the whole mix is scaled by before the limiter, so ordinary scenes stay well under the top.
    static constexpr float kHeadroom = 0.8f;
    // How much of a stream is held in hand before it plays, and again after it runs dry. Played the moment each sample
    // arrives, a stream caught up with what was coming every few milliseconds -- a microphone's blocks, the network's
    // packets -- and each catch-up was a gap: crackle, all the way through anybody speaking.
    static constexpr float kStreamLeadSeconds = 0.06f;

    struct Settings
    {
        int sampleRate = 48000;
        // How many voices may sound at once. Past this the quietest is taken rather than the oldest:
        // a footstep across the map losing to a gunshot beside you is the right way round.
        int maxVoices = 48;
    };

    // How a sound is placed in the world. The defaults describe something a person would make.
    struct PlayDesc
    {
        SoundId sound = kInvalidSound;
        // A stream instead of a sound, for audio that does not exist yet when it starts playing.
        //
        // Every other sound in this game is a buffer that is complete before anybody hears it. A
        // voice coming down a wire is not: it arrives while it is being played, in fragments, with
        // gaps. When this is set, `sound` is ignored and the voice reads whatever has arrived.
        StreamId stream = kInvalidStream;
        glm::vec3 position{0.0f};
        // False plays it in both ears at full volume, wherever the listener is. That is right for
        // your own weapon and for anything on the interface, and wrong for everything else.
        bool positioned = true;
        float gain = 1.0f;
        float pitch = 1.0f;
        bool loop = false;
        // Full volume within this, then falling away, and silent past the far one. Two numbers
        // rather than a curve, because a curve is a thing nobody can tune by ear.
        float nearDistance = 3.0f;
        float farDistance = 55.0f;
        // How much is in the way between it and the listener, 0 to 1: a wall muffles a sound -- the
        // top of it goes -- and takes some of its loudness. Set by whoever plays it, who knows the level.
        float occlusion = 0.0f;
        // How much of it goes into the room's reverb, 0 to 1; below zero, the default: all of anything
        // in the world, a little of anything that is not.
        float reverbSend = -1.0f;
        // Heard inside the helmet -- the radio, the intercom, the interface, music -- so not through water or vacuum.
        bool helmet = false;
    };

    // The room the listener is in, as the reverb hears it: how big (0 a cupboard, 1 a hall), how
    // soft its surfaces are (0 hard and bright, 1 dead), and how much of it is heard.
    struct Room
    {
        float size = 0.4f;
        float damping = 0.5f;
        float wet = 0.0f; // dry until the game says what room the listener is in
    };

    struct Stats
    {
        int voices = 0;       // sounding now
        uint32_t started = 0; // since the engine came up
        uint32_t stolen = 0;  // cut short because everything was busy
        uint32_t clipped = 0; // mixed frames that had to be limited
        uint32_t recovered = 0; // blocks that had something not a number in them, silenced and the mix started clean (FIX 820)
    };

    AudioEngine() = default;
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    // Opens the device. Returns false when there is not one, which is not an error: the game runs
    // silently and everything else about this class still works.
    bool Init(const Settings& settings);
    void Shutdown();
    bool HasDevice() const { return m_stream != nullptr; }
    int SampleRate() const { return m_settings.sampleRate; }

    // --- Sounds ---------------------------------------------------------------------------------
    SoundId Add(const std::string& name, SoundData data);
    // How long a sound runs, in seconds (0 for none).
    float SecondsOf(SoundId sound) const;
    SoundId Find(const std::string& name) const;
    // The name a sound was added under, for logs. Walks the table, so not for anything per sample.
    std::string NameOf(SoundId id) const;

    // --- Streams --------------------------------------------------------------------------------
    //
    // Sound that is still arriving. One per person talking: the packets turn up late, out of order
    // and with holes in them, and the mixer has to keep playing through all of that rather than
    // deciding the voice has ended every time the network hiccups.
    //
    // A stream that runs dry plays silence and stays open. That is the whole difference between
    // this and a sound: a sound that reaches its end is finished, and a stream that reaches its end
    // is merely waiting.
    StreamId OpenStream(int sampleRate);
    // Appends samples. Mono, in the stream's own rate; the mixer resamples like anything else.
    // Beyond `maxQueuedSeconds` the oldest are dropped, because a listener who falls behind must
    // not accumulate a growing delay: in conversation, late audio is worse than missing audio.
    void PushStream(StreamId stream, const float* samples, size_t count);
    // How much is waiting, in samples. Useful for deciding whether to start playing yet.
    size_t StreamQueued(StreamId stream) const;
    void CloseStream(StreamId stream);

    // --- Playing --------------------------------------------------------------------------------
    VoiceId Play(const PlayDesc& desc);
    void Stop(VoiceId voice);
    void StopAll();
    void SetVoicePosition(VoiceId voice, const glm::vec3& position);
    void SetVoiceGain(VoiceId voice, float gain);
    void SetVoiceOcclusion(VoiceId voice, float occlusion);
    // The room the listener is in; eased towards over about half a second, so walking through a door
    // is heard as the space opening out and not as a switch.
    void SetRoom(const Room& room);
    // How far under water the listener's ears are, 0 to 1: everything in the world heard dull and far, as through water (the
    // interface and the radio are not: they are in the helmet). Eased, so going under is heard as going under.
    void SetSubmerged(float amount);
    // How far the listener is in vacuum, 0 to 1: the world heard only as it comes through the suit -- what is touched or stood
    // on, close by, dull and quiet; nothing from any way off, and no room round it. The radio and the interface as ever.
    void SetVacuum(float amount);
    bool IsPlaying(VoiceId voice) const;

    void SetListener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);
    void SetMasterGain(float gain);
    // Silence without forgetting the volume: for when the window is behind something else.
    void SetMuted(bool muted);
    // The world held still (a game paused with nobody else in it): every sound of the world playing now -- not what is in the helmet --
    // stops where it is, silent, and goes on from there when it is let go. Anything started meanwhile (the menu's clicks) plays.
    void SetWorldHeld(bool held);
    float MasterGain() const;

    // Mixes `frames` of interleaved stereo into `out`, which is overwritten rather than added to.
    // Called by the audio thread, and directly by tests, which is the point.
    void Mix(float* out, int frames);

    Stats GetStats() const;

private:
    // Sound that is still arriving. See OpenStream.
    struct Stream
    {
        StreamId id = kInvalidStream;
        int sampleRate = 48000;
        std::vector<float> pending;
        // Kept so a voice reading this stream can hold its place between buffers without the whole
        // queue having to survive: the cursor is in samples since the stream opened, and this is
        // how many have already been thrown away off the front.
        uint64_t consumed = 0;
        bool open = true;
    };

    struct Voice
    {
        VoiceId id = kInvalidVoice;
        SoundId sound = kInvalidSound;
        StreamId stream = kInvalidStream;
        double cursor = 0.0; // in source samples, fractional because pitch is not always one
        glm::vec3 position{0.0f};
        bool positioned = true;
        bool loop = false;
        float gain = 1.0f;
        float pitch = 1.0f;
        float nearDistance = 3.0f;
        float farDistance = 55.0f;
        bool stopping = false;
        // Where the last mix left this voice's two channel gains, so a voice that moves or a
        // listener that turns does not step from one gain to another between buffers and click.
        float mixedLeft = -1.0f;
        float mixedRight = -1.0f;
        float occlusion = 0.0f;
        float occlusionMixed = -1.0f;
        float lowpass = 0.0f;   // the one-pole filter's memory
        bool primed = false;
        // A stream's: waiting for a little to be in hand before playing -- at the start, and again whenever it runs
        // dry -- and the last sample it played, faded out through a gap rather than dropped to nothing.
        bool buffering = true;
        float held = 0.0f;
        float reverbSend = 1.0f;
        bool helmet = false;
        bool frozen = false; // stopped where it is while the world is held (SetWorldHeld)
    };

    // A Schroeder-Moorer reverb (the Freeverb arrangement): eight damped combs in parallel and four
    // all-passes after, one set per ear with slightly different lengths so the tail is wide.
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

    void MixLocked(float* out, int frames);
    Voice* FindVoice(VoiceId id);
    const Voice* FindVoice(VoiceId id) const;

    Stream* FindStream(StreamId id);
    const Stream* FindStream(StreamId id) const;

    Settings m_settings;
    SDL_AudioStream* m_stream = nullptr;
    // How much a stream may hold before the oldest is thrown away. Half a second is long enough to
    // ride out a normal network wobble and short enough that a listener never ends up a second
    // behind a conversation without noticing.
    static constexpr float kMaxQueuedSeconds = 0.5f;
    std::vector<Stream> m_streams;
    StreamId m_nextStream = 0;

    // One lock over the voices and the listener. The game thread starts and moves voices at the
    // frame rate and the audio thread reads them a few hundred times a second, so the contention is
    // nothing and a lock-free ring buffer here would be machinery bought for no reason.
    mutable std::mutex m_mutex;
    std::vector<Voice> m_voices;
    std::vector<SoundData> m_sounds;
    std::unordered_map<std::string, SoundId> m_byName;

    glm::vec3 m_listenerPosition{0.0f};
    glm::vec3 m_listenerForward{0.0f, 0.0f, -1.0f};
    glm::vec3 m_listenerRight{1.0f, 0.0f, 0.0f};
    float m_masterGain = 1.0f;
    // The master limiter's gain, one when nothing is being held down: see MixLocked.
    float m_limiterGain = 1.0f;
    bool m_muted = false;
    VoiceId m_nextVoice = 1;
    Stats m_stats;
};

} // namespace pred
