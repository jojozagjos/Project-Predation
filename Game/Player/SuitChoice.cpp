#include "Game/Player/SuitChoice.h"

#include <algorithm>

namespace pred
{

namespace
{

struct WorkColour
{
    const char* name;
    glm::vec3 colour;
};

// (The first three are the company's issue: SuitLook::Issued.)
constexpr WorkColour kWork[SuitChoice::kColours] = {
    {"Grey", {0.25f, 0.26f, 0.27f}},       {"Slate", {0.2f, 0.22f, 0.25f}},      {"Hazard orange", {0.62f, 0.24f, 0.03f}},
    {"White", {0.62f, 0.62f, 0.59f}},      {"Charcoal", {0.055f, 0.058f, 0.063f}}, {"Crew blue", {0.05f, 0.13f, 0.27f}},
    {"Olive", {0.13f, 0.145f, 0.065f}},    {"Sand", {0.4f, 0.31f, 0.18f}},       {"Safety yellow", {0.66f, 0.47f, 0.02f}},
    {"Oxide red", {0.31f, 0.045f, 0.03f}}, {"Forest", {0.035f, 0.11f, 0.065f}},  {"Teal", {0.03f, 0.2f, 0.21f}},
};

constexpr const char* kPartKeys[SuitChoice::kParts] = {"helmet", "torso", "pack", "gloves", "boots"};
constexpr const char* kPartNames[SuitChoice::kParts] = {"Helmet", "Torso", "Pack", "Gloves", "Boots"};
constexpr const char* kKindNames[SuitChoice::kParts][SuitChoice::kKinds] = {
    {"Rounded", "Heavy", "Angular"},
    {"Harness", "Chest rig", "Vest"},
    {"Twin tanks", "Compact", "Frame"},
    {"Work", "Padded", "Gauntlet"},
    {"Work", "Gaiter", "Heavy"},
};
constexpr const char* kPatternNames[SuitChoice::kPatterns] = {"Plain", "Two-tone", "Stripes", "Hazard bands"};
constexpr const char* kVisorNames[SuitChoice::kVisors] = {"Clear", "Smoke", "Gold", "Amber"};

struct Visor
{
    glm::vec3 glass;  // as others see it
    glm::vec3 tint;   // as its wearer sees through it
    float amount;
};
constexpr Visor kGlass[SuitChoice::kVisors] = {
    {{0.05f, 0.058f, 0.062f}, {0.96f, 1.0f, 1.0f}, 0.25f},
    {{0.03f, 0.022f, 0.008f}, {0.9f, 0.93f, 0.96f}, 0.5f},
    {{0.11f, 0.062f, 0.012f}, {1.0f, 0.94f, 0.8f}, 0.5f},
    {{0.16f, 0.05f, 0.006f}, {1.0f, 0.88f, 0.68f}, 0.55f},
};

int Kept(int value, int count)
{
    return value >= 0 && value < count ? value : 0;
}

} // namespace

uint32_t SuitChoice::Bits() const
{
    uint32_t bits = 0;
    int at = 0;
    const auto put = [&](int value, int count, int width)
    {
        bits |= static_cast<uint32_t>(Kept(value, count)) << at;
        at += width;
    };
    for (const int kind : parts)
    {
        put(kind, kKinds, 2);
    }
    put(primary, kColours, 4);
    put(secondary, kColours, 4);
    put(trim, kColours, 4);
    put(pattern, kPatterns, 2);
    put(visor, kVisors, 2);
    return bits;
}

SuitChoice SuitChoice::From(uint32_t bits)
{
    SuitChoice choice;
    const auto take = [&](int count, int width)
    {
        const int value = static_cast<int>(bits & ((1u << width) - 1u));
        bits >>= width;
        return Kept(value, count);
    };
    for (int& kind : choice.parts)
    {
        kind = take(kKinds, 2);
    }
    choice.primary = take(kColours, 4);
    choice.secondary = take(kColours, 4);
    choice.trim = take(kColours, 4);
    choice.pattern = take(kPatterns, 2);
    choice.visor = take(kVisors, 2);
    return choice;
}

SuitLook SuitChoice::Look() const
{
    SuitLook look;
    look.cloth = Colour(primary);
    look.plate = Colour(secondary);
    look.accent = Colour(trim);
    look.visor = kGlass[Kept(visor, kVisors)].glass;
    look.pattern = Kept(pattern, kPatterns);
    return look;
}

void SuitChoice::AddTo(std::map<std::string, int>& tiers) const
{
    for (int part = 0; part < kParts; ++part)
    {
        tiers[kPartKeys[part]] = Kept(parts[static_cast<size_t>(part)], kKinds);
    }
}

const char* SuitChoice::PartKey(int part) { return kPartKeys[Kept(part, kParts)]; }
const char* SuitChoice::PartName(int part) { return kPartNames[Kept(part, kParts)]; }
const char* SuitChoice::KindName(int part, int kind) { return kKindNames[Kept(part, kParts)][Kept(kind, kKinds)]; }
const char* SuitChoice::PatternName(int pattern) { return kPatternNames[Kept(pattern, kPatterns)]; }
const char* SuitChoice::VisorName(int visor) { return kVisorNames[Kept(visor, kVisors)]; }
const char* SuitChoice::ColourName(int colour) { return kWork[Kept(colour, kColours)].name; }
glm::vec3 SuitChoice::Colour(int colour) { return kWork[Kept(colour, kColours)].colour; }

glm::vec3 SuitChoice::VisorTint(int visor, float& amount)
{
    const Visor& glass = kGlass[Kept(visor, kVisors)];
    amount = glass.amount;
    return glass.tint;
}

} // namespace pred
