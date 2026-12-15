#pragma once

#include "Engine/Audio/Sound.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// The placeholder sound designer
struct SoundLayer
{
    enum class Source : uint8_t
    {
        Noise,    // hiss, coloured by `color`
        Sine,
        Saw,
        Square,
        Triangle,
        Fm,
        Voice,    // a rough pulse through three formants
        Click,    // a single impulse, for the filter to ring
    };
    Source source = Source::Noise;

    float start = 0.0f;  // seconds into the sound
    float length = 0.3f; // seconds it lasts, release included
    float gain = 1.0f;

    // Up over `attack`, held for `hold`, then falling towards `sustain` with a time constant of `decay`
    float attack = 0.002f;
    float hold = 0.0f;
    float decay = 0.1f;
    float sustain = 0.0f;

    // Pitch in hertz, from `hz` to `hzEnd` along a curve
    float hz = 220.0f;
    float hzEnd = -1.0f; // negative: the same as `hz`
    float curve = 1.0f;
    float vibratoHz = 0.0f;
    float vibratoDepth = 0.0f; // semitones
    float jitter = 0.0f;       // random pitch roughness, 0 to 1

    int color = 0; // noise: 0 white, 1 pink, 2 brown

    // A state-variable filter, swept from `cutoff` to `cutoffEnd`
    int filter = 0;
    float cutoff = 2000.0f;
    float cutoffEnd = -1.0f; // negative: the same as `cutoff`
    float q = 0.7f;

    float fmRatio = 1.0f;
    float fmIndex = 0.0f;
    float fmIndexEnd = -1.0f; // negative: the same as `fmIndex`

    // Up to three formants for a voice, in hertz
    float formants[3] = {0.0f, 0.0f, 0.0f};
    float formantWidth = 120.0f;
    float breath = 0.0f; // how much of the voice is air

    float amHz = 0.0f; // tremolo, flutter, purr
    float amDepth = 0.0f;
    float drive = 0.0f; // saturation, 0 to 1

    // The layer again, `repeats` times, each `interval` seconds after the last
    int repeats = 1;
    float interval = 0.1f;
    float intervalJitter = 0.0f;
    float repeatGain = 1.0f;
    float repeatPitch = 0.0f;
};

struct SoundPatch
{
    std::string name;
    float seconds = 1.0f;
    int variants = 3;    // takes written, each a little different
    float vary = 0.05f;  // how different
    float gain = 0.8f;
    bool loop = false;
    float room = 0.0f;   // how much of the room is heard, 0 to 1
    float roomSize = 0.5f; // 0 a cupboard, 1 a hangar
    uint32_t seed = 1;
    std::vector<SoundLayer> layers;
};

// Reads every patch in one file of the library
std::vector<SoundPatch> LoadSoundPatches(const std::string& jsonText, std::vector<std::string>* errors = nullptr,
                                         const std::string& category = {});

// The whole library
std::vector<SoundPatch> LoadSoundLibrary(const std::string& folder, std::vector<std::string>* errors = nullptr);

// One take of a patch
SoundData RenderPatch(const SoundPatch& patch, int take, int sampleRate);

} // namespace pred
