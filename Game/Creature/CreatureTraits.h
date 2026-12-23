#pragma once

#include <cstdint>
#include <string>

namespace pred
{
// How it takes to people at all
enum class Temperament : uint8_t
{
    Predator,    // hunts people
    Territorial, // keeps its ground
    Timid,       // keeps away
    Curious,     // watches and follows
    Count
};

const char* TemperamentName(Temperament temperament);

enum class Quirk : uint8_t
{
    CeilingDweller, // a climber that goes about overhead
    Knocker,        // taps on the walls while it stalks, unseen
    Shrieker,
    Watcher,        // stalks twice as patiently
    HitAndRun,      // one blow and away, and back again
    LightChaser,    // goes for whoever carries a light
    LightShy,       // afraid of lights from the first
    Faker,          // plays dead readily, and more than once
    Vengeful,       // never forgets who hurt it or killed one of its own
    Opportunist,    // comes when they are alone, or cannot fire
    Silent,
    Baiter,         // always waits by a body for whoever comes
    Count
};

const char* QuirkName(Quirk quirk);
// What it does about it, for the inspector
const char* QuirkDetail(Quirk quirk);

struct CreatureTraits
{
    uint32_t seed = 0;

    // How readily it goes for somebody it has found
    float aggression = 0.5f;
    // How quickly pain turns into getting away
    float fear = 0.5f;
    // How strongly a noise it cannot explain pulls it towards it
    float curiosity = 0.5f;
    // How long it keeps looking for somebody it has lost, in seconds
    float persistence = 14.0f;
    float perception = 1.0f;
    // How fast it runs and walks, in metres per second
    float runSpeed = 5.2f;
    float walkSpeed = 1.6f;
    // How long something new holds its interest before it has seen enough, in seconds
    float BoredomSeconds() const { return 15.0f + 45.0f * curiosity; }
    // How long it will shadow somebody before it stops waiting for a better moment
    float patience = 0.5f;
    // How much it prefers not to be seen
    float stealth = 0.5f;
    // How much more it wants somebody on their own than somebody with company
    float isolationPreference = 0.5f;
    // How much it wants to carry off what it catches
    float carrying = 0.0f;
    // How it takes to people, drawn from the seed and weighted by the rest of its temperament
    Temperament temperament = Temperament::Predator;
    // Whether it takes people at all
    bool Captures() const
    {
        return (temperament == Temperament::Predator || temperament == Temperament::Territorial) && carrying > 0.5f && mass >= kCarriesFrom;
    }
    static constexpr float kCarriesFrom = 140.0f; // kilograms of it
    static constexpr float kDragsFrom = 45.0f;    // a body along the ground
    static constexpr float kBreaksFrom = 30.0f;   // a locked door
    static constexpr float kSpeaksFrom = 25.0f;   // a chest big enough for somebody's voice
    // Whether it says back what it has heard people say, to draw them to it
    bool Mimics() const
    {
        return (temperament == Temperament::Predator || temperament == Temperament::Curious) && mass > kSpeaksFrom &&
               stealth > 0.5f && curiosity > 0.45f;
    }

    // Seconds it will stalk one person before patience runs out
    float StalkPatienceSeconds() const;

    // Set by its body
    float sight = 1.0f;
    float hearing = 1.0f;
    float strikeReach = 2.3f;
    // How far its head is ahead of its feet
    float headAhead = 1.0f;
    float mass = 150.0f; // kilograms
    bool large = false;
    // How high its eyes are and the middle of its body, above its feet
    float eyeHeight = 1.0f;
    float bodyMiddle = 0.7f;
    // Whether its body goes where a person has to crawl, and up walls and across ceilings
    bool fitsVents = false;
    bool climbs = false;

    // Its two habits, as bits
    uint16_t quirks = 0;
    bool Has(Quirk quirk) const { return (quirks & (1u << static_cast<unsigned>(quirk))) != 0; }

    static CreatureTraits FromSeed(uint32_t seed);

    // One line, for the inspector and the log
    std::string Describe() const;
};

// A small, fully specified random sequence
class SeededRandom
{
public:
    explicit SeededRandom(uint64_t seed) : m_state(seed) {}
    uint64_t Next();
    // [0, 1
    float Unit();
    float Range(float low, float high) { return low + (high - low) * Unit(); }

private:
    uint64_t m_state;
};

} // namespace pred
