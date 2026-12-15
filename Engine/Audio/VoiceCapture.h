#pragma once

#include <cstddef>
#include <mutex>
#include <string>
#include <vector>
#include <vector>

struct SDL_AudioStream;

namespace pred
{
// A microphone, read in frames
class VoiceCapture
{
public:
    struct Settings
    {
        int sampleRate = 48000;
        float frameSeconds = 0.020f;
        // How much unread audio may pile up before the oldest is dropped
        float maxQueuedSeconds = 0.40f;
        // Which microphone, or zero for whatever the system calls the default
        uint32_t deviceId = 0;
    };

    // The recording devices this machine has, for a settings screen to offer
    struct Device
    {
        uint32_t id = 0;
        std::string name;
    };
    static std::vector<Device> Devices();

    VoiceCapture() = default;
    ~VoiceCapture();
    VoiceCapture(const VoiceCapture&) = delete;
    VoiceCapture& operator=(const VoiceCapture&) = delete;

    // Applies the settings without touching a device
    void Configure(const Settings& settings);
    // Opens the microphone
    bool Start(const Settings& settings);
    void Stop();
    bool Running() const { return m_stream != nullptr; }
    const std::string& Message() const { return m_message; }

    int SampleRate() const { return m_settings.sampleRate; }
    size_t FrameSamples() const;

    // The next whole frame, or false when one has not been recorded yet
    bool ReadFrame(std::vector<float>& out);

    // How loud the last frame read was, 0 to 1, as the peak sample
    float LastLevel() const;

    bool ShouldTransmit(float level, float threshold, float dt);
    // What that decision is now, without advancing it
    bool Transmitting() const { return m_transmitting; }

    // Called by SDL from its own thread
    void OnRecorded(const float* samples, size_t count);

private:
    Settings m_settings;
    SDL_AudioStream* m_stream = nullptr;
    std::string m_message;

    mutable std::mutex m_mutex;
    std::vector<float> m_pending;
    float m_lastLevel = 0.0f;
    // Open-mic state
    bool m_transmitting = false;
    float m_quietFor = 0.0f;
};

} // namespace pred
