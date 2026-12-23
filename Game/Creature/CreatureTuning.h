#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace pred
{
// The numbers every creature's mind shares, read from Assets/Data/creatures.json
struct CreatureTuning
{
    // Sight: how far, how wide, how poorly at the edge, and how close counts as touching
    float sightRange = 26.0f;       // metres, for eyes of ordinary sharpness
    float halfFieldDegrees = 65.0f; // either side of straight ahead
    float edgeOfView = 0.35f;
    float closeSense = 1.6f;        // metres: known about whichever way it faces
    // Nearer than this it feels somebody there whichever way it faces
    float presenceRange = 4.0f;
    // Seconds it keeps somebody it has made out through a moment of not seeing them
    float sightHold = 0.6f;
    // The least that darkness and being small take away from how well it sees somebody
    float darkSight = 0.22f;
    float smallSight = 0.45f;
    // Making somebody out
    float exposureGain = 2.4f;
    float exposureDecay = 0.6f;
    float suspicion = 0.35f;
    // Hearing through a wall
    float throughWalls = 0.5f;
    // How much better something else has to score before it drops what it is doing
    float commitment = 0.12f;
    // Waiting, in seconds
    float stalkPatience = 12.0f;
    float stalkPatienceRange = 28.0f;
    float ambushPatience = 15.0f;
    float ambushPatienceRange = 35.0f;
    // Seconds between one attempt at luring somebody with a voice and the next
    float lureEvery = 200.0f;

    // The director
    struct Director
    {
        float quietSeconds = 60.0f;
        float nudgeEvery = 45.0f;
        float nudgeEveryRange = 30.0f;
        float scentFresh = 30.0f;
        float closeRange = 12.0f;
        float buildClose = 0.012f;
        float buildBusy = 0.006f;        // and from anything busy with somebody
        float drain = 0.008f;            // pressure lost a second with nothing near
        float perBlow = 0.15f;           // pressure from a blow landing
        float afterEasing = 0.35f;
        float withdrawSeconds = 35.0f;
        float withdrawSecondsRange = 25.0f;
    };
    Director director;

    // Habits (CreatureTraits, Quirk)
    int quirksPerCreature = 2;
    std::array<float, 12> quirkWeights{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
};

// The names habits have in creatures.json, in the order of the Quirk enumeration
const std::array<const char*, 12>& QuirkKeys();

// What the creatures use now
const CreatureTuning& Tuning();
void SetTuning(const CreatureTuning& tuning);

// Reads creatures.json into `out`, starting from what is in it already
bool LoadCreatureTuning(const std::filesystem::path& file, CreatureTuning& out, std::vector<std::string>* warnings = nullptr);

} // namespace pred
