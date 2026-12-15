#pragma once

#include <array>
#include <string>
#include <vector>

namespace pred
{
struct SuitFit
{
    enum Stat : int
    {
        Speed,     // on foot
        Stamina,   // how long it can be run in
        Recovery,  // and how fast the breath comes back
        Falls,
        Steps,     // how far a footstep is heard
        Seen,      // how far off its wearer is seen, keeping still
        SeenMoving, // and on the move
        Hits,
        Tears,     // how much one tears
        Cold,      // how fast the cold gets in
        Heat,
        Radiation,
        Air,       // how long the air lasts through a tear
        Recoil,
        Reloads,
        LampCell,  // how long the lamp's charge lasts
        View,
        Light,     // how much light the visor lets through
        Haze,      // how far is seen through fog and weather
        kStats
    };
    std::array<float, kStats> times;

    SuitFit() { times.fill(1.0f); }
    float operator[](Stat stat) const { return times[static_cast<size_t>(stat)]; }
    float& operator[](Stat stat) { return times[static_cast<size_t>(stat)]; }
    SuitFit& operator*=(const SuitFit& other);
};

// One thing a choice changes, as the locker's screen says it
struct SuitEffect
{
    SuitFit::Stat stat = SuitFit::Speed;
    float times = 1.0f;
    const char* name = ""; // what it is called

    std::string Text() const;
    bool Good() const;
};

// What each effect in `fit` is, worst left out
std::vector<SuitEffect> EffectsOf(const SuitFit& fit);

} // namespace pred
