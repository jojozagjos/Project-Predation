#include "Engine/Audio/AudioEngine.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Audio/VoiceCapture.h"
#include "Engine/Audio/VoiceCodec.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace pred;

// Sound is the one subsystem where a fault is hard to see and easy to hear
namespace
{
constexpr int kRate = 48000;

// A flat buffer of ones, which makes every reading below a gain
SoundData Steady(float seconds)
{
    SoundData data;
    data.sampleRate = kRate;
    data.samples.assign(static_cast<size_t>(seconds * kRate), 1.0f);
    return data;
}

// The loudest sample in each channel over a mix
struct Peaks
{
    float left = 0.0f;
    float right = 0.0f;
};

Peaks MixPeaks(AudioEngine& audio, int frames)
{
    std::vector<float> out(static_cast<size_t>(frames) * 2, 0.0f);
    audio.Mix(out.data(), frames);
    Peaks peaks;
    for (int i = 0; i < frames; ++i)
    {
        peaks.left = std::max(peaks.left, std::abs(out[static_cast<size_t>(i) * 2]));
        peaks.right = std::max(peaks.right, std::abs(out[static_cast<size_t>(i) * 2 + 1]));
    }
    return peaks;
}

// Long enough for the gain smoothing to have arrived wherever it is going
constexpr int kSettled = 4096;

} // namespace

TEST_CASE("A sound gets quieter as you walk away from it", "[audio]")
{
    AudioEngine audio;
    const SoundId tone = audio.Add("tone", Steady(2.0f));
    audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});

    const auto loudnessAt = [&](float distance)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = tone;
        desc.position = {0.0f, 0.0f, -distance}; // straight ahead
        desc.nearDistance = 3.0f;
        desc.farDistance = 40.0f;
        const VoiceId voice = audio.Play(desc);
        REQUIRE(voice != kInvalidVoice);
        const Peaks peaks = MixPeaks(audio, kSettled);
        audio.Stop(voice);
        MixPeaks(audio, kSettled); // let it go
        return (peaks.left + peaks.right) * 0.5f;
    };

    const float close = loudnessAt(1.0f);
    const float middle = loudnessAt(20.0f);
    const float far = loudnessAt(39.0f);
    const float beyond = loudnessAt(60.0f);

    INFO("1 m " << close << ", 20 m " << middle << ", 39 m " << far << ", 60 m " << beyond);
    CHECK(close > middle);
    CHECK(middle > far);
    // Inside the near distance nothing is taken off by distance at all
    CHECK(close == Catch::Approx(0.7071f * AudioEngine::kHeadroom).margin(0.02));
    // Past the far one there is nothing to hear
    CHECK(beyond == Catch::Approx(0.0f).margin(0.001));
}

TEST_CASE("A sound to your left comes out of the left", "[audio]")
{
    AudioEngine audio;
    const SoundId tone = audio.Add("tone", Steady(2.0f));
    // Facing -Z with +Y up
    audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});

    const auto play = [&](const glm::vec3& where)
    {
        AudioEngine::PlayDesc desc;
        desc.sound = tone;
        desc.position = where;
        desc.nearDistance = 1.0f;
        desc.farDistance = 40.0f;
        const VoiceId voice = audio.Play(desc);
        REQUIRE(voice != kInvalidVoice);
        const Peaks peaks = MixPeaks(audio, kSettled);
        audio.Stop(voice);
        MixPeaks(audio, kSettled);
        return peaks;
    };

    const Peaks left = play({-8.0f, 0.0f, 0.0f});
    INFO("to the left: " << left.left << " / " << left.right);
    CHECK(left.left > left.right * 1.5f);

    const Peaks right = play({8.0f, 0.0f, 0.0f});
    INFO("to the right: " << right.left << " / " << right.right);
    CHECK(right.right > right.left * 1.5f);

    // Straight ahead is even, and no quieter than either side
    const Peaks ahead = play({0.0f, 0.0f, -8.0f});
    INFO("ahead: " << ahead.left << " / " << ahead.right);
    CHECK(ahead.left == Catch::Approx(ahead.right).margin(0.01));
    CHECK(ahead.left + ahead.right > (left.left + left.right) * 0.9f);
}

TEST_CASE("Turning round swaps which ear a sound is in", "[audio]")
{
    // The listener's own facing is what decides left and right
    AudioEngine audio;
    const SoundId tone = audio.Add("tone", Steady(2.0f));

    AudioEngine::PlayDesc desc;
    desc.sound = tone;
    desc.position = {-8.0f, 0.0f, 0.0f};
    desc.nearDistance = 1.0f;
    desc.farDistance = 40.0f;

    audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
    const VoiceId voice = audio.Play(desc);
    REQUIRE(voice != kInvalidVoice);
    const Peaks facingAway = MixPeaks(audio, kSettled);

    audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f});
    // One buffer for the gains to cross, then measure
    MixPeaks(audio, kSettled);
    const Peaks turnedRound = MixPeaks(audio, kSettled);

    INFO("before " << facingAway.left << " / " << facingAway.right << ", after "
                   << turnedRound.left << " / " << turnedRound.right);
    CHECK(facingAway.left > facingAway.right);
    CHECK(turnedRound.right > turnedRound.left);
}

TEST_CASE("A one-shot ends by itself and a loop does not", "[audio]")
{
    AudioEngine audio;
    const SoundId shot = audio.Add("shot", Steady(0.05f)); // 2400 frames

    AudioEngine::PlayDesc desc;
    desc.sound = shot;
    desc.positioned = false;
    const VoiceId once = audio.Play(desc);
    REQUIRE(audio.IsPlaying(once));
    MixPeaks(audio, 1024);
    CHECK(audio.IsPlaying(once)); // still going, it is 2400 frames long
    MixPeaks(audio, 4096);
    CHECK_FALSE(audio.IsPlaying(once));

    desc.loop = true;
    const VoiceId forever = audio.Play(desc);
    MixPeaks(audio, kRate); // a whole second, twenty times its length
    CHECK(audio.IsPlaying(forever));
    audio.Stop(forever);
    MixPeaks(audio, kSettled);
    CHECK_FALSE(audio.IsPlaying(forever));
}

TEST_CASE("Nothing leaves the mixer louder than a speaker can take", "[audio]")
{
    // Eight sounds at full volume at once really do add up past one
    AudioEngine audio;
    const SoundId tone = audio.Add("tone", Steady(1.0f));

    AudioEngine::PlayDesc desc;
    desc.sound = tone;
    desc.positioned = false;
    for (int i = 0; i < 8; ++i)
    {
        REQUIRE(audio.Play(desc) != kInvalidVoice);
    }

    std::vector<float> out(static_cast<size_t>(kSettled) * 2, 0.0f);
    audio.Mix(out.data(), kSettled);
    float loudest = 0.0f;
    for (const float sample : out)
    {
        loudest = std::max(loudest, std::abs(sample));
    }
    INFO("eight at once peaked at " << loudest);
    CHECK(loudest <= 1.0f);
    CHECK(audio.GetStats().clipped > 0);
}

TEST_CASE("A voice that moves does not click", "[audio]")
{
    // A gain that jumps from one buffer to the next is a click
    AudioEngine audio;
    const SoundId tone = audio.Add("tone", Steady(3.0f));
    audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});

    AudioEngine::PlayDesc desc;
    desc.sound = tone;
    desc.position = {-10.0f, 0.0f, 0.0f};
    desc.nearDistance = 1.0f;
    desc.farDistance = 40.0f;
    const VoiceId voice = audio.Play(desc);
    REQUIRE(voice != kInvalidVoice);

    std::vector<float> out(512 * 2, 0.0f);
    audio.Mix(out.data(), 512);
    float previous = out[out.size() - 2];
    float worst = 0.0f;

    // Flung across the listener, ten metres a buffer
    for (int buffer = 0; buffer < 20; ++buffer)
    {
        audio.SetVoicePosition(voice, {-10.0f + static_cast<float>(buffer), 0.0f, 0.0f});
        audio.Mix(out.data(), 512);
        for (int i = 0; i < 512; ++i)
        {
            const float sample = out[static_cast<size_t>(i) * 2];
            worst = std::max(worst, std::abs(sample - previous));
            previous = sample;
        }
    }

    INFO("the biggest step between two samples was " << worst);
    // The gain is allowed to cross its whole range in about eight milliseconds
    CHECK(worst < 0.01f);
}

TEST_CASE("A loop whose ends do not meet goes round without a click, and a loud moment is not torn", "[audio]")
{
    const auto roughest = [](AudioEngine& audio, int buffers)
    {
        std::vector<float> out(256 * 2, 0.0f);
        float was[2] = {0.0f, 0.0f};
        float worst = 0.0f;
        for (int b = 0; b < buffers; ++b)
        {
            audio.Mix(out.data(), 256);
            for (size_t i = 0; i < 256; ++i)
            {
                const float at = out[i * 2];
                worst = std::max(worst, b > 2 ? std::abs(at - 2.0f * was[0] + was[1]) : 0.0f);
                was[1] = was[0];
                was[0] = at;
            }
        }
        return worst;
    };
    AudioEngine::PlayDesc desc;
    desc.positioned = false;
    desc.loop = true;
    // Two and a quarter times round, so it ends far from where it begins
    SoundData uneven;
    uneven.sampleRate = kRate;
    for (int i = 0; i < kRate / 4; ++i)
    {
        uneven.samples.push_back(0.5f * std::sin(static_cast<float>(i) * 9.0f * 2.0f * 3.14159265f / static_cast<float>(kRate)));
    }
    {
        AudioEngine audio;
        audio.SetRoom({0.4f, 0.5f, 0.0f});
        desc.sound = audio.Add("uneven", uneven);
        REQUIRE(audio.Play(desc) != kInvalidVoice);
        CHECK(roughest(audio, 600) < 0.004f);
        // Held and let go again
        audio.SetWorldHeld(true);
        CHECK(roughest(audio, 40) < 0.004f);
        audio.SetWorldHeld(false);
        CHECK(roughest(audio, 40) < 0.004f);
    }
    {
        AudioEngine audio;
        audio.SetRoom({0.4f, 0.5f, 0.0f});
        SoundData low;
        low.sampleRate = kRate;
        for (int i = 0; i < kRate; ++i)
        {
            low.samples.push_back(0.9f * std::sin(static_cast<float>(i) * 60.0f * 2.0f * 3.14159265f / static_cast<float>(kRate)));
        }
        desc.sound = audio.Add("low", low);
        for (int i = 0; i < 6; ++i)
        {
            REQUIRE(audio.Play(desc) != kInvalidVoice);
        }
        CHECK(roughest(audio, 200) < 0.004f);
        CHECK(audio.GetStats().clipped > 0);
    }
}

TEST_CASE("The same recipe always makes the same sound", "[audio]")
{
    SoundRecipe recipe;
    recipe.seconds = 0.3f;
    recipe.decay = 0.08f;
    recipe.bite = 0.8f;
    recipe.seed = 12345;

    const SoundData first = Synthesise(recipe, kRate);
    const SoundData second = Synthesise(recipe, kRate);
    REQUIRE(first.samples.size() == second.samples.size());
    CHECK(first.samples == second.samples);

    // It is a sound
    float loudest = 0.0f;
    for (const float sample : first.samples)
    {
        loudest = std::max(loudest, std::abs(sample));
    }
    INFO("peak " << loudest << " over " << first.Seconds() << " s");
    CHECK(loudest > 0.2f);
    // It decays: the end is far quieter than the start
    const size_t quarter = first.samples.size() / 4;
    float early = 0.0f;
    float late = 0.0f;
    for (size_t i = 0; i < quarter; ++i)
    {
        early = std::max(early, std::abs(first.samples[i]));
        late = std::max(late, std::abs(first.samples[first.samples.size() - 1 - i]));
    }
    INFO("first quarter peaks at " << early << ", last quarter at " << late);
    CHECK(early > late * 4.0f);
}

TEST_CASE("A recipe file is read, and a broken one does not take the rest with it", "[audio]")
{
    const std::string text = R"({
        "gunshot": { "seconds": 0.3, "decay": 0.06, "bite": 0.9, "lowpass": 0.7 },
        "door":    { "seconds": 1.2, "tone": 0.8, "noise": 0.2, "tone_hz": 90, "tone_drop": 1.0 },
        "broken":  7,
        "pickup":  { "seconds": 0.18, "tone": 1.0, "noise": 0.0, "tone_hz": 520, "tone_drop": -0.6 }
    })";

    const std::vector<SoundLibraryEntry> entries = LoadSoundRecipes(text);
    REQUIRE(entries.size() == 3);

    const auto named = [&](const char* name)
    {
        return std::find_if(entries.begin(), entries.end(),
                            [&](const SoundLibraryEntry& entry) { return entry.name == name; });
    };
    REQUIRE(named("gunshot") != entries.end());
    REQUIRE(named("door") != entries.end());
    REQUIRE(named("pickup") != entries.end());
    CHECK(named("broken") == entries.end());

    CHECK(named("door")->recipe.toneHz == Catch::Approx(90.0f));
    CHECK(named("pickup")->recipe.toneDrop == Catch::Approx(-0.6f));

    CHECK(LoadSoundRecipes(R"({"_note": "a comment", "bang": {"seconds": 0.2}})").size() == 1);

    // Nonsense in gives nothing out
    CHECK(LoadSoundRecipes("not json at all").empty());
    CHECK(LoadSoundRecipes("[1, 2, 3]").empty());
}

TEST_CASE("Everything still works with no sound card", "[audio]")
{
    // A headless run makes no noise and takes no special path to do it
    AudioEngine audio;
    CHECK_FALSE(audio.HasDevice());

    const SoundId tone = audio.Add("tone", Steady(0.5f));
    CHECK(audio.Find("tone") == tone);
    CHECK(audio.Find("nothing called this") == kInvalidSound);

    AudioEngine::PlayDesc desc;
    desc.sound = tone;
    CHECK(audio.Play(desc) != kInvalidVoice);
    CHECK(audio.GetStats().voices == 1);

    desc.sound = kInvalidSound;
    CHECK(audio.Play(desc) == kInvalidVoice);
}

TEST_CASE("A full mixer drops the quietest voice, not the newest", "[audio]")
{
    AudioEngine::Settings settings;
    settings.maxVoices = 4;
    AudioEngine mixer;
    // Opened and closed again
    mixer.Init(settings);
    mixer.Shutdown();
    const SoundId tone = mixer.Add("tone", Steady(2.0f));
    mixer.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});

    AudioEngine::PlayDesc desc;
    desc.sound = tone;
    desc.nearDistance = 1.0f;
    desc.farDistance = 200.0f;

    // Four voices, the first of them a long way off
    desc.position = {0.0f, 0.0f, -150.0f};
    const VoiceId distant = mixer.Play(desc);
    for (int i = 0; i < 3; ++i)
    {
        desc.position = {0.0f, 0.0f, -2.0f - static_cast<float>(i)};
        REQUIRE(mixer.Play(desc) != kInvalidVoice);
    }
    REQUIRE(mixer.IsPlaying(distant));

    // A fifth, right beside the listener
    desc.position = {0.0f, 0.0f, -0.5f};
    const VoiceId close = mixer.Play(desc);
    CHECK(close != kInvalidVoice);
    CHECK(mixer.IsPlaying(close));
    CHECK_FALSE(mixer.IsPlaying(distant));
    CHECK(mixer.GetStats().stolen == 1);
}

namespace
{
// Builds a wav in memory
std::vector<unsigned char> MakeWav(const std::vector<std::vector<int16_t>>& channels, int rate,
                                   bool junk)
{
    const size_t frames = channels.empty() ? 0 : channels.front().size();
    const size_t channelCount = channels.size();
    const size_t dataBytes = frames * channelCount * 2;

    std::vector<unsigned char> out;
    const auto u32 = [&out](uint32_t v)
    {
        out.push_back(static_cast<unsigned char>(v & 0xFF));
        out.push_back(static_cast<unsigned char>((v >> 8) & 0xFF));
        out.push_back(static_cast<unsigned char>((v >> 16) & 0xFF));
        out.push_back(static_cast<unsigned char>((v >> 24) & 0xFF));
    };
    const auto u16 = [&out](uint16_t v)
    {
        out.push_back(static_cast<unsigned char>(v & 0xFF));
        out.push_back(static_cast<unsigned char>((v >> 8) & 0xFF));
    };
    const auto tag = [&out](const char* s)
    { for (int i = 0; i < 4; ++i) { out.push_back(static_cast<unsigned char>(s[i])); } };

    tag("RIFF");
    u32(0); // patched at the end
    tag("WAVE");
    if (junk)
    {
        tag("JUNK");
        u32(4);
        u32(0);
    }
    tag("fmt ");
    u32(16);
    u16(1);
    u16(static_cast<uint16_t>(channelCount));
    u32(static_cast<uint32_t>(rate));
    u32(static_cast<uint32_t>(rate * channelCount * 2)); // bytes per second
    u16(static_cast<uint16_t>(channelCount * 2));        // block align
    u16(16);
    tag("data");
    u32(static_cast<uint32_t>(dataBytes));
    for (size_t frame = 0; frame < frames; ++frame)
    {
        for (size_t channel = 0; channel < channelCount; ++channel)
        {
            u16(static_cast<uint16_t>(channels[channel][frame]));
        }
    }
    const uint32_t riffSize = static_cast<uint32_t>(out.size() - 8);
    out[4] = static_cast<unsigned char>(riffSize & 0xFF);
    out[5] = static_cast<unsigned char>((riffSize >> 8) & 0xFF);
    out[6] = static_cast<unsigned char>((riffSize >> 16) & 0xFF);
    out[7] = static_cast<unsigned char>((riffSize >> 24) & 0xFF);
    return out;
}

} // namespace

TEST_CASE("A wav is read past whatever chunks come before the format")
{
    const std::vector<int16_t> ramp{0, 16384, -16384, 32767, -32768};
    const std::vector<unsigned char> file = MakeWav({ramp}, 44100, true);

    SoundData data;
    std::string error;
    REQUIRE(LoadWav(file.data(), file.size(), data, error));
    CHECK(error.empty());
    CHECK(data.sampleRate == 44100);
    REQUIRE(data.samples.size() == ramp.size());
    CHECK(data.samples[0] == Catch::Approx(0.0f));
    CHECK(data.samples[1] == Catch::Approx(0.5f));
    CHECK(data.samples[2] == Catch::Approx(-0.5f));
    CHECK(data.samples[4] == Catch::Approx(-1.0f));
}

TEST_CASE("A stereo wav is averaged down to mono")
{
    const std::vector<int16_t> left{16384, 16384};
    const std::vector<int16_t> right{-16384, 16384};
    const std::vector<unsigned char> file = MakeWav({left, right}, 48000, false);

    SoundData data;
    std::string error;
    REQUIRE(LoadWav(file.data(), file.size(), data, error));
    REQUIRE(data.samples.size() == 2);
    CHECK(data.samples[0] == Catch::Approx(0.0f).margin(1e-6));
    CHECK(data.samples[1] == Catch::Approx(0.5f));
}

TEST_CASE("A sound written out reads back as the same sound", "[audio][wav]")
{
    SoundData original;
    original.sampleRate = 48000;
    original.samples.reserve(512);
    for (size_t i = 0; i < 512; ++i)
    {
        const float t = static_cast<float>(i) / 511.0f;
        original.samples.push_back(std::sin(t * 37.0f) * (0.02f + 0.98f * t));
    }
    original.samples.push_back(1.0f);
    original.samples.push_back(-1.0f);

    const std::vector<uint8_t> bytes = SaveWav(original);
    REQUIRE(bytes.size() == 44 + original.samples.size() * 2);

    SoundData read;
    std::string error;
    REQUIRE(LoadWav(bytes.data(), bytes.size(), read, error));
    CHECK(read.sampleRate == original.sampleRate);
    REQUIRE(read.samples.size() == original.samples.size());

    // Two least significant bits
    for (size_t i = 0; i < original.samples.size(); ++i)
    {
        CHECK(std::abs(read.samples[i] - original.samples[i]) < 2.0f / 32767.0f);
    }
    // The rails survive
    CHECK(read.samples[read.samples.size() - 2] > 0.99f);
    CHECK(read.samples[read.samples.size() - 1] < -0.99f);
}

TEST_CASE("Anything above full scale is held at it rather than wrapping", "[audio][wav]")
{
    SoundData loud;
    loud.sampleRate = 48000;
    loud.samples = {4.0f, -4.0f, 1.5f, -1.5f};

    SoundData read;
    std::string error;
    const std::vector<uint8_t> bytes = SaveWav(loud);
    REQUIRE(LoadWav(bytes.data(), bytes.size(), read, error));
    REQUIRE(read.samples.size() == 4);
    CHECK(read.samples[0] > 0.99f);
    CHECK(read.samples[1] < -0.99f);
    CHECK(read.samples[2] > 0.99f);
    CHECK(read.samples[3] < -0.99f);
}

TEST_CASE("Nonsense is refused with a reason rather than crashing")
{
    SoundData data;
    std::string error;
    const char* notAWav = "this is not a wav file at all";
    CHECK_FALSE(LoadWav(notAWav, std::strlen(notAWav), data, error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(LoadWav(nullptr, 0, data, error));
}

TEST_CASE("Trailing silence is trimmed and the cut is faded")
{
    // A sound pack pads its clips
    SoundData data;
    data.sampleRate = 1000;
    data.samples.assign(1000, 0.0f);
    for (int i = 0; i < 100; ++i)
    {
        data.samples[static_cast<size_t>(i)] = 0.8f;
    }

    const size_t removed = TrimTrailingSilence(data, 0.0025f, 0.005f);
    CHECK(removed == 900);
    REQUIRE(data.samples.size() == 100);
    // The last sample is on its way down
    CHECK(data.samples.back() < 0.8f);
    CHECK(data.samples.back() > 0.0f);
    CHECK(data.samples[0] == Catch::Approx(0.8f));

    SoundData loud;
    loud.sampleRate = 1000;
    loud.samples.assign(10, 0.5f);
    CHECK(TrimTrailingSilence(loud) == 0);
    CHECK(loud.samples.size() == 10);
}

TEST_CASE("A stream plays what has arrived and waits for the rest", "[audio][stream][voice]")
{
    AudioEngine mixer;
    AudioEngine::Settings settings;
    settings.sampleRate = 48000;
    mixer.Init(settings);
    mixer.Shutdown();

    const StreamId stream = mixer.OpenStream(48000);
    REQUIRE(stream != kInvalidStream);

    AudioEngine::PlayDesc desc;
    desc.stream = stream;
    desc.positioned = false;
    const VoiceId voice = mixer.Play(desc);
    REQUIRE(voice != kInvalidVoice);
    // Opened empty on purpose
    CHECK(mixer.IsPlaying(voice));

    std::vector<float> out(64 * 2, 0.0f);

    // Nothing has arrived
    mixer.Mix(out.data(), 64);
    for (float sample : out)
    {
        CHECK(sample == Catch::Approx(0.0f));
    }
    CHECK(mixer.IsPlaying(voice));

    // A little arrives
    std::vector<float> trickle(32, 0.5f);
    mixer.PushStream(stream, trickle.data(), trickle.size());
    CHECK(mixer.StreamQueued(stream) == 32);
    std::fill(out.begin(), out.end(), 0.0f);
    mixer.Mix(out.data(), 64);
    CHECK(out[0] == Catch::Approx(0.0f));
    CHECK(mixer.StreamQueued(stream) == 32);

    const auto lead = static_cast<size_t>(AudioEngine::kStreamLeadSeconds * 48000.0f);
    std::vector<float> speech(lead, 0.5f);
    mixer.PushStream(stream, speech.data(), speech.size());
    mixer.Mix(out.data(), 64);
    std::vector<float> after(AudioEngine::kLookAhead * 2, 0.0f);
    mixer.Mix(after.data(), static_cast<int>(AudioEngine::kLookAhead));
    CHECK(after[2 * (AudioEngine::kLookAhead - 64) + 2] > 0.0f);
    CHECK(after[2 * (AudioEngine::kLookAhead - 44)] > 0.0f);
    CHECK(mixer.IsPlaying(voice));

    // What was played is not kept
    CHECK(mixer.StreamQueued(stream) < lead + 32);

    // Played out to the end, and then a gap
    std::vector<float> rest((lead + 32) * 2, 0.0f);
    mixer.Mix(rest.data(), static_cast<int>(lead + 32));
    std::vector<float> gap(4800 * 2, 0.0f);
    mixer.Mix(gap.data(), 4800);
    CHECK(std::abs(gap[2]) <= 0.5f);
    CHECK(std::abs(gap[2 * 4799]) < 0.01f);
    CHECK(mixer.IsPlaying(voice));

    mixer.PushStream(stream, speech.data(), speech.size());
    std::fill(out.begin(), out.end(), 0.0f);
    mixer.Mix(out.data(), 64);
    CHECK(out[2 * 63] > 0.0f);
    CHECK(mixer.IsPlaying(voice));
}

TEST_CASE("A closed stream finishes what it has and then ends", "[audio][stream][voice]")
{
    AudioEngine mixer;
    AudioEngine::Settings settings;
    settings.sampleRate = 48000;
    mixer.Init(settings);
    mixer.Shutdown();

    const StreamId stream = mixer.OpenStream(48000);
    AudioEngine::PlayDesc desc;
    desc.stream = stream;
    desc.positioned = false;
    const VoiceId voice = mixer.Play(desc);

    std::vector<float> speech(16, 0.25f);
    mixer.PushStream(stream, speech.data(), speech.size());
    mixer.CloseStream(stream);
    // Closing does not cut anybody off mid-word
    CHECK(mixer.IsPlaying(voice));

    std::vector<float> out((AudioEngine::kLookAhead + 16) * 2, 0.0f);
    mixer.Mix(out.data(), static_cast<int>(AudioEngine::kLookAhead + 16));
    CHECK(out[2 * (AudioEngine::kLookAhead + 2)] > 0.0f);
    CHECK_FALSE(mixer.IsPlaying(voice));
}

TEST_CASE("A stream that falls behind drops the oldest, not the newest", "[audio][stream][voice]")
{
    AudioEngine mixer;
    AudioEngine::Settings settings;
    settings.sampleRate = 48000;
    mixer.Init(settings);
    mixer.Shutdown();

    const StreamId stream = mixer.OpenStream(48000);
    // Two seconds of it, against a half-second cap
    std::vector<float> flood(48000 * 2, 0.1f);
    mixer.PushStream(stream, flood.data(), flood.size());

    const size_t queued = mixer.StreamQueued(stream);
    INFO("queued " << queued << " samples of " << flood.size() << " pushed");
    CHECK(queued <= 48000 / 2 + 1);
    CHECK(queued > 48000 / 4);
}

TEST_CASE("Captured audio comes out in whole frames", "[audio][voice][capture]")
{
    // The device hands over whatever it has, in whatever size it likes
    VoiceCapture capture;
    VoiceCapture::Settings settings;
    settings.sampleRate = 48000;
    settings.frameSeconds = 0.020f; // 960 samples
    capture.Configure(settings);
    REQUIRE(capture.FrameSamples() == 960);

    std::vector<float> frame;
    CHECK_FALSE(capture.ReadFrame(frame));

    // One and a half frames in
    std::vector<float> recorded(1440, 0.3f);
    capture.OnRecorded(recorded.data(), recorded.size());
    REQUIRE(capture.ReadFrame(frame));
    CHECK(frame.size() == 960);
    CHECK_FALSE(capture.ReadFrame(frame));

    // The rest of it arrives and completes the second frame
    capture.OnRecorded(recorded.data(), 480);
    REQUIRE(capture.ReadFrame(frame));
    CHECK(frame.size() == 960);
}

TEST_CASE("The microphone queue drops the oldest when nobody reads it", "[audio][voice][capture]")
{
    // A game that stalls must not then transmit the backlog
    VoiceCapture capture;
    VoiceCapture::Settings settings;
    settings.sampleRate = 8000;
    settings.frameSeconds = 0.020f;    // 160 samples
    settings.maxQueuedSeconds = 0.10f; // 800 samples
    capture.Configure(settings);

    std::vector<float> loud(16000, 0.0f);
    for (size_t i = 0; i < loud.size(); ++i)
    {
        // A ramp, so which part survived can be told from the values
        loud[i] = static_cast<float>(i) / static_cast<float>(loud.size());
    }
    capture.OnRecorded(loud.data(), loud.size());

    std::vector<float> frame;
    REQUIRE(capture.ReadFrame(frame));
    REQUIRE(frame.size() == 160);
    // The samples that survived are from the end of what was recorded
    INFO("first surviving sample is " << frame.front());
    CHECK(frame.front() > 0.85f);

    // Only the cap's worth is there
    int remaining = 0;
    while (capture.ReadFrame(frame))
    {
        ++remaining;
    }
    INFO(remaining << " further frames were queued");
    CHECK(remaining == 4);
}

TEST_CASE("The level meter follows the loudest sample in the frame", "[audio][voice][capture]")
{
    VoiceCapture capture;
    VoiceCapture::Settings settings;
    settings.sampleRate = 8000;
    settings.frameSeconds = 0.020f;
    capture.Configure(settings);

    std::vector<float> quiet(160, 0.02f);
    capture.OnRecorded(quiet.data(), quiet.size());
    std::vector<float> frame;
    REQUIRE(capture.ReadFrame(frame));
    CHECK(capture.LastLevel() == Catch::Approx(0.02f));

    std::vector<float> shout(160, 0.0f);
    shout[80] = -0.9f; // negative, because loudness is not a sign
    capture.OnRecorded(shout.data(), shout.size());
    REQUIRE(capture.ReadFrame(frame));
    CHECK(capture.LastLevel() == Catch::Approx(0.9f));
}

TEST_CASE("Voice compresses to something that fits in a datagram", "[audio][voice][codec]")
{
    // A twenty millisecond frame at 48 kHz is 960 floats
    VoiceCodec codec;
    VoiceCodec::Settings settings;
    REQUIRE(codec.Init(settings));
    REQUIRE(codec.FrameSamples() == 960);

    // Something speech-shaped
    std::vector<float> frame(codec.FrameSamples());
    for (size_t i = 0; i < frame.size(); ++i)
    {
        const float t = static_cast<float>(i) / 48000.0f;
        frame[i] = 0.35f * std::sin(6.2831853f * 180.0f * t) +
                   0.15f * std::sin(6.2831853f * 900.0f * t);
    }

    std::vector<uint8_t> packet;
    REQUIRE(codec.Encode(frame.data(), frame.size(), packet));
    INFO("960 samples, " << frame.size() * sizeof(float) << " bytes raw, became " << packet.size());
    CHECK(packet.size() > 0);
    CHECK(packet.size() < 200);

    std::vector<float> back;
    REQUIRE(codec.Decode(packet.data(), packet.size(), back));
    CHECK(back.size() == frame.size());

    const auto energy = [](const std::vector<float>& samples)
    {
        double sum = 0.0;
        for (const float sample : samples)
        {
            sum += static_cast<double>(sample) * sample;
        }
        return std::sqrt(sum / std::max<size_t>(samples.size(), 1));
    };
    const double before = energy(frame);
    const double after = energy(back);
    INFO("energy " << before << " in, " << after << " out");
    CHECK(after > before * 0.4);
    CHECK(after < before * 2.0);
}

TEST_CASE("A lost voice frame is filled in rather than left as a hole", "[audio][voice][codec]")
{
    // Packets go missing
    VoiceCodec codec;
    REQUIRE(codec.Init(VoiceCodec::Settings{}));

    std::vector<float> frame(codec.FrameSamples());
    for (size_t i = 0; i < frame.size(); ++i)
    {
        const float t = static_cast<float>(i) / 48000.0f;
        frame[i] = 0.4f * std::sin(6.2831853f * 220.0f * t);
    }

    // Several frames of speech
    std::vector<uint8_t> packet;
    std::vector<float> back;
    for (int i = 0; i < 5; ++i)
    {
        REQUIRE(codec.Encode(frame.data(), frame.size(), packet));
        REQUIRE(codec.Decode(packet.data(), packet.size(), back));
    }

    // Now one goes missing
    std::vector<float> filled;
    REQUIRE(codec.Decode(nullptr, 0, filled));
    REQUIRE(filled.size() == frame.size());

    double loudest = 0.0;
    for (const float sample : filled)
    {
        loudest = std::max(loudest, std::abs(static_cast<double>(sample)));
    }
    INFO("the invented frame peaked at " << loudest);
    // Not silence
    CHECK(loudest > 0.01);
}

TEST_CASE("Open mic opens on speech and does not chatter", "[audio][voice][gate]")
{
    // One threshold opens and closes on the same number
    VoiceCapture mic;
    constexpr float kThreshold = 0.04f;
    constexpr float kFrame = 0.020f;

    // Silence says nothing
    CHECK_FALSE(mic.ShouldTransmit(0.001f, kThreshold, kFrame));
    CHECK_FALSE(mic.Transmitting());

    // Speech opens it at once
    CHECK(mic.ShouldTransmit(0.20f, kThreshold, kFrame));
    CHECK(mic.Transmitting());

    CHECK(mic.ShouldTransmit(kThreshold * 0.8f, kThreshold, kFrame));

    // A short gap between words does not close it
    for (int i = 0; i < 10; ++i) // 0.2 s
    {
        CHECK(mic.ShouldTransmit(0.0f, kThreshold, kFrame));
    }

    bool closed = false;
    for (int i = 0; i < 60 && !closed; ++i) // up to 1.2 s more
    {
        closed = !mic.ShouldTransmit(0.0f, kThreshold, kFrame);
    }
    CHECK(closed);
    CHECK_FALSE(mic.Transmitting());

    // It opens again for the next thing said
    CHECK(mic.ShouldTransmit(0.30f, kThreshold, kFrame));
}

TEST_CASE("A voice hovering at the threshold does not flicker", "[audio][voice][gate]")
{
    // The failure this guards against is not silence being sent
    VoiceCapture mic;
    constexpr float kThreshold = 0.05f;
    constexpr float kFrame = 0.020f;

    int changes = 0;
    bool previous = false;
    for (int i = 0; i < 100; ++i)
    {
        const float level = kThreshold * (i % 2 == 0 ? 1.1f : 0.85f);
        const bool now = mic.ShouldTransmit(level, kThreshold, kFrame);
        if (now != previous)
        {
            ++changes;
            previous = now;
        }
    }
    INFO("the channel changed state " << changes << " times in two seconds");
    // Once: open, and stay open
    CHECK(changes == 1);
    CHECK(previous);
}

TEST_CASE("A sound behind a wall is quieter and duller, and a room rings after a sound stops", "[audio][room]")
{
    const auto loudest = [](AudioEngine& audio, int buffers)
    {
        std::vector<float> out(512 * 2, 0.0f);
        float peak = 0.0f;
        for (int b = 0; b < buffers; ++b)
        {
            audio.Mix(out.data(), 512);
            for (const float sample : out)
            {
                peak = std::max(peak, std::abs(sample));
            }
        }
        return peak;
    };
    // Noise, so there is plenty at the top for a wall to take away
    SoundData noise;
    noise.sampleRate = kRate;
    uint32_t state = 12345u;
    for (int i = 0; i < kRate; ++i)
    {
        state = state * 1664525u + 1013904223u;
        noise.samples.push_back(static_cast<float>(state >> 8) / static_cast<float>(1u << 24) * 2.0f - 1.0f);
    }
    float clear = 0.0f;
    float blocked = 0.0f;
    for (const float occlusion : {0.0f, 1.0f})
    {
        AudioEngine audio;
        audio.SetRoom({0.4f, 0.5f, 0.0f});
        const SoundId sound = audio.Add("noise", noise);
        audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
        AudioEngine::PlayDesc desc;
        desc.sound = sound;
        desc.position = {0.0f, 0.0f, -2.0f};
        desc.occlusion = occlusion;
        audio.Play(desc);
        (occlusion > 0.5f ? blocked : clear) = loudest(audio, 8);
    }
    INFO("clear " << clear << ", behind a wall " << blocked);
    CHECK(blocked < clear * 0.6f);

    // A short click in a big, live room
    for (const float wet : {0.0f, 0.6f})
    {
        AudioEngine audio;
        audio.SetRoom({0.9f, 0.2f, wet});
        SoundData click;
        click.sampleRate = kRate;
        click.samples.assign(200, 0.8f);
        const SoundId sound = audio.Add("click", click);
        audio.SetListener({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
        AudioEngine::PlayDesc desc;
        desc.sound = sound;
        desc.position = {0.0f, 0.0f, -2.0f};
        audio.Play(desc);
        loudest(audio, 60);
        audio.Play(desc);
        loudest(audio, 2);
        const float tail = loudest(audio, 6);
        INFO("wet " << wet << ": tail " << tail);
        CHECK((wet > 0.0f ? tail > 0.0005f : tail < 1e-6f));
    }
}

TEST_CASE("A voice over the radio is heard however far off, thinner than it was said", "[audio][stream][voice]")
{
    AudioEngine mixer;
    AudioEngine::Settings settings;
    settings.sampleRate = kRate;
    mixer.Init(settings);
    mixer.Shutdown();
    mixer.SetListener(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    const StreamId stream = mixer.OpenStream(kRate);
    AudioEngine::PlayDesc desc;
    desc.stream = stream;
    desc.position = {0.0f, 0.0f, -200.0f};
    desc.nearDistance = 8.0f;
    desc.farDistance = 28.0f;
    desc.helmet = true;
    const VoiceId voice = mixer.Play(desc);

    // A low hum and a mid tone, two seconds of them
    std::vector<float> said(static_cast<size_t>(kRate) * 2);
    for (size_t i = 0; i < said.size(); ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(kRate);
        said[i] = 0.3f * std::sin(2.0f * 3.14159265f * 80.0f * t) + 0.3f * std::sin(2.0f * 3.14159265f * 1000.0f * t);
    }
    mixer.PushStream(stream, said.data(), said.size());

    // Far past earshot, nothing
    std::vector<float> out(static_cast<size_t>(kSettled) * 2, 0.0f);
    mixer.Mix(out.data(), kSettled);
    std::fill(out.begin(), out.end(), 0.0f);
    mixer.Mix(out.data(), kSettled);
    float loudest = 0.0f;
    for (const float sample : out)
    {
        loudest = std::max(loudest, std::abs(sample));
    }
    CHECK(loudest < 1e-3f);

    // Over the radio, heard, the same in both ears
    mixer.SetVoiceRadio(voice, true);
    mixer.Mix(out.data(), kSettled);
    std::fill(out.begin(), out.end(), 0.0f);
    mixer.Mix(out.data(), kSettled);
    loudest = 0.0f;
    float apart = 0.0f;
    for (int i = 0; i < kSettled; ++i)
    {
        loudest = std::max(loudest, std::abs(out[static_cast<size_t>(i) * 2]));
        apart = std::max(apart, std::abs(out[static_cast<size_t>(i) * 2] - out[static_cast<size_t>(i) * 2 + 1]));
    }
    CHECK(loudest > 0.05f);
    CHECK(apart < 1e-5f);

    // All of it lost on the way: next to nothing but hiss
    mixer.SetVoiceRadio(voice, true, 1.0f);
    mixer.PushStream(stream, said.data(), said.size());
    mixer.Mix(out.data(), kSettled);
    std::fill(out.begin(), out.end(), 0.0f);
    mixer.Mix(out.data(), kSettled);
    float lost = 0.0f;
    for (const float sample : out)
    {
        lost = std::max(lost, std::abs(sample));
    }
    CHECK(lost < loudest * 0.5f);
}
