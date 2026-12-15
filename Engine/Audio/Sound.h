#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// A sound, as the mixer wants it
struct SoundData
{
    std::vector<float> samples;
    int sampleRate = 48000;

    float Seconds() const
    {
        return sampleRate > 0 ? static_cast<float>(samples.size()) / static_cast<float>(sampleRate)
                              : 0.0f;
    }
};

// How to make one
struct SoundRecipe
{
    float seconds = 0.40f;   // how long the whole thing lasts
    float attack = 0.002f;   // how long it takes to reach full volume
    float decay = 0.25f;     // how long it takes to fall to a third of it
    float noise = 1.0f;      // how much of it is hiss
    float tone = 0.0f;       // and how much is a note
    float toneHz = 220.0f;   // what note, at the start
    float toneDrop = 0.0f;   // how far it slides over its life, in octaves
    float lowpass = 1.0f;    // 1 is untouched, towards 0 takes the top off
    float bite = 0.0f;
    uint32_t seed = 1;
};

// Builds the samples
SoundData Synthesise(const SoundRecipe& recipe, int sampleRate);

// Reads a RIFF/WAVE file that is already in memory
bool LoadWav(const void* bytes, size_t byteCount, SoundData& out, std::string& error);

// Writes one out again, as 16 bit mono PCM
std::vector<uint8_t> SaveWav(const SoundData& data);

// Drops trailing near-silence, and fades the last few milliseconds so the cut cannot click
size_t TrimTrailingSilence(SoundData& data, float threshold = 0.0025f, float fadeSeconds = 0.005f);

// Reads a table of recipes from JSON, as the rest of the game's tuning is read
struct SoundLibraryEntry
{
    std::string name;
    SoundRecipe recipe;
};
std::vector<SoundLibraryEntry> LoadSoundRecipes(const std::string& jsonText);

} // namespace pred
