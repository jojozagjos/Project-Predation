#pragma once

#include "Game/Player/SuitAsset.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace pred
{

// How somebody has their suit made up at the suit locker (Phase 9; CUSTOMIZATION_PLAN.md): all of it issued by the company, all of it
// there from the first day. Which of each part, the colours from a short list of work colours, the pattern on the cloth, and the
// visor's tint. Kept by each player for themselves, and told to everybody they play with as one number.
struct SuitChoice
{
    // The parts with more than one kind: the suit asset's names for them, in the order the locker lists them.
    enum Part : int
    {
        Helmet,
        Torso,
        Pack,
        Gloves,
        Boots,
        kParts
    };
    static constexpr int kKinds = 3;    // of each part
    static constexpr int kPatterns = 4; // plain, two-tone, stripes, hazard banding
    static constexpr int kVisors = 4;   // clear, smoke, gold, amber
    static constexpr int kColours = 12;

    std::array<int, kParts> parts{};
    int primary = 0;   // the cloth
    int secondary = 1; // the helmet and the plates
    int trim = 2;      // the lines, the tanks
    int pattern = 0;
    int visor = 1;

    bool operator==(const SuitChoice&) const = default;

    // All of it in the low 26 bits, and back (anything out of range put right).
    uint32_t Bits() const;
    static SuitChoice From(uint32_t bits);

    SuitLook Look() const;
    // Which of each part, by the suit asset's name for it: with the upgrades' tiers, what a body shows (PlayerBody::SetSuitTiers).
    void AddTo(std::map<std::string, int>& tiers) const;

    static const char* PartKey(int part);  // in the suit asset: "helmet"
    static const char* PartName(int part); // on the locker's screen: "Helmet"
    static const char* KindName(int part, int kind);
    static const char* PatternName(int pattern);
    static const char* VisorName(int visor);
    static const char* ColourName(int colour);
    static glm::vec3 Colour(int colour);
    // What the visor does to what is seen through it: its colour, and how much of it there is.
    static glm::vec3 VisorTint(int visor, float& amount);
};

} // namespace pred
