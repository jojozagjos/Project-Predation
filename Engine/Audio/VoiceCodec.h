#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct OpusEncoder;
struct OpusDecoder;

namespace pred
{
// Voice, small enough to send
class VoiceCodec
{
public:
    struct Settings
    {
        int sampleRate = 48000;
        // Matches VoiceCapture
        float frameSeconds = 0.020f;
        // How much bandwidth one speaker may use
        int bitsPerSecond = 24000;
    };

    VoiceCodec() = default;
    ~VoiceCodec();
    VoiceCodec(const VoiceCodec&) = delete;
    VoiceCodec& operator=(const VoiceCodec&) = delete;

    bool Init(const Settings& settings);
    void Shutdown();
    bool Ready() const { return m_encoder != nullptr && m_decoder != nullptr; }
    const std::string& Message() const { return m_message; }

    size_t FrameSamples() const;

    // One frame in, one packet out
    bool Encode(const float* samples, size_t count, std::vector<uint8_t>& out);
    bool Decode(const uint8_t* packet, size_t bytes, std::vector<float>& out);

private:
    Settings m_settings;
    OpusEncoder* m_encoder = nullptr;
    OpusDecoder* m_decoder = nullptr;
    std::string m_message;
};

} // namespace pred
