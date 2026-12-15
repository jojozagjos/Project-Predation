#pragma once

#include "Game/Player/SuitAsset.h"
#include "Game/Player/SuitFit.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pred
{

// How somebody has their suit made up at the suit locker (Phase 9; CUSTOMIZATION_PLAN.md). It is issued plain, and every other kind of
// part, pattern and visor is bought for the whole crew at an outpost (you, 2026-12-14); its colours are free. Which of each part, its colours, the pattern on the cloth, and the visor's tint -- each with something for it
// and something against (Fit). Kept by each player for themselves, and told to everybody they play with as one number.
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

    // A colour off the locker's wheel: round it, out from its middle, and how bright.
    struct Paint
    {
        static constexpr int kHues = 64;
        static constexpr int kDepths = 16;
        static constexpr int kBrights = 32;

        int hue = 0;
        int depth = 0;
        int bright = 0;

        bool operator==(const Paint&) const = default;
        // As it is on a screen; and as the paint is (linear): never as black as a hole nor as white as a lamp.
        glm::vec3 Shown() const;
        glm::vec3 Colour() const;
        static Paint Nearest(const glm::vec3& shown);
    };
    enum Painted : int
    {
        Cloth,
        Plates, // the helmet too
        Trim,   // the lines, the tanks
        kPaints
    };

    std::array<int, kParts> parts{};
    std::array<Paint, kPaints> paints{Paint{37, 1, 16}, Paint{38, 2, 14}, Paint{6, 12, 26}}; // (the company's: grey, slate, hazard orange)
    int pattern = 0;
    int visor = 1;

    bool operator==(const SuitChoice&) const = default;

    // All of it in the low 59 bits, and back (anything out of range put right).
    uint64_t Bits() const;
    static SuitChoice From(uint64_t bits);

    SuitLook Look() const;
    // What it does: all of it; and one part's kind, the colours', a visor's by itself (what the locker says under each). A pattern is looks
    // and nothing else (you, 2026-12-14).
    SuitFit Fit() const;
    static SuitFit PartFit(int part, int kind);
    static SuitFit VisorFit(int visor);
    SuitFit PaintFit() const;
    // Which of each part, by the suit asset's name for it: with the upgrades' tiers, what a body shows (PlayerBody::SetSuitTiers).
    void AddTo(std::map<std::string, int>& tiers) const;

    static const char* PartKey(int part);  // in the suit asset: "helmet"
    static const char* PartName(int part); // on the locker's screen: "Helmet"
    static const char* KindName(int part, int kind);
    static const char* PatternName(int pattern);
    static const char* VisorName(int visor);
    static const char* PaintName(int paint);
    // What the visor does to what is seen through it: its colour, and how much of it there is.
    static glm::vec3 VisorTint(int visor, float& amount);

    // The things bought for it (ArmouryRules::SuitThings, CampaignState::suitParts), by key: a part's kind "helmet:1", a visor
    // "visor:3" (colours and patterns are anybody's). What one is called, what it does, and whether the key is one at all.
    static std::string PartThing(int part, int kind) { return std::string(PartKey(part)) + ":" + std::to_string(kind); }
    static std::string VisorThing(int visor) { return "visor:" + std::to_string(visor); }
    static std::string ThingName(const std::string& thing);
    static SuitFit ThingFit(const std::string& thing);
    static bool IsThing(const std::string& thing);
    // This, with whatever is neither issued nor among `owned` put back to what is issued.
    SuitChoice Allowed(const std::vector<std::string>& owned) const;
};

} // namespace pred
