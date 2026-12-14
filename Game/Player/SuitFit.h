#pragma once

#include <array>
#include <string>
#include <vector>

namespace pred
{

// What how a suit is made up does (you, 2026-12-13: all of it should affect play, not only be looked at). Every choice at the suit locker
// beside the one the suit comes with is better at something and worse at something else; as it comes, every number here is 1. Each is how
// many times as much of it there is.
struct SuitFit
{
    enum Stat : int
    {
        Speed,     // on foot
        Stamina,   // how long it can be run in
        Recovery,  // and how fast the breath comes back
        Falls,     // what a fall does
        Steps,     // how far a footstep is heard
        Seen,      // how far off its wearer is seen, keeping still
        SeenMoving, // and on the move
        Dread,     // how much more sure of itself a creature wants to be before it goes for its wearer
        Hits,      // what a hit does
        Tears,     // how much one tears
        Cold,      // how fast the cold gets in
        Heat,
        Radiation,
        Air,       // how long the air lasts through a tear
        Recoil,
        Reloads,   // how fast the hands are: a reload
        LampCell,  // how long the lamp's charge lasts
        View,      // how wide the visor's opening is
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

// One thing a choice changes, as the locker's screen says it: "Footsteps -20%", and whether that is to the good.
struct SuitEffect
{
    SuitFit::Stat stat = SuitFit::Speed;
    float times = 1.0f;
    const char* name = ""; // what it is called

    std::string Text() const;
    bool Good() const;
};

// What each effect in `fit` is, worst left out: those far enough from 1 to be worth saying.
std::vector<SuitEffect> EffectsOf(const SuitFit& fit);

} // namespace pred
