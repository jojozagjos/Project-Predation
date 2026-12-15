#include "Game/Player/SuitChoice.h"

#include <glm/common.hpp>
#include <glm/exponential.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace pred
{

namespace
{

constexpr const char* kPartKeys[SuitChoice::kParts] = {"helmet", "torso", "pack", "gloves", "boots"};
constexpr const char* kPartNames[SuitChoice::kParts] = {"Helmet", "Torso", "Pack", "Gloves", "Boots"};
constexpr const char* kKindNames[SuitChoice::kParts][SuitChoice::kKinds] = {
    {"Rounded", "Heavy", "Angular"},
    {"Harness", "Chest rig", "Vest"},
    {"Twin tanks", "Compact", "Frame"},
    {"Work", "Padded", "Gauntlet"},
    {"Work", "Gaiter", "Heavy"},
};
constexpr const char* kPaintNames[SuitChoice::kPaints] = {"Cloth", "Plates", "Trim"};
constexpr const char* kPatternNames[SuitChoice::kPatterns] = {"Plain", "Two-tone", "Stripes", "Hazard"};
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

glm::vec3 SuitChoice::Paint::Shown() const
{
    const float turn = static_cast<float>(hue) / static_cast<float>(kHues) * 6.0f;
    const float deep = static_cast<float>(depth) / static_cast<float>(kDepths - 1) * 0.94f;
    const float light = 0.2f + 0.68f * static_cast<float>(bright) / static_cast<float>(kBrights - 1);
    const glm::vec3 pure = glm::clamp(glm::vec3(std::abs(turn - 3.0f) - 1.0f, 2.0f - std::abs(turn - 2.0f), 2.0f - std::abs(turn - 4.0f)), 0.0f, 1.0f);
    return glm::mix(glm::vec3(1.0f), pure, deep) * light;
}

glm::vec3 SuitChoice::Paint::Colour() const
{
    return glm::pow(Shown(), glm::vec3(2.2f));
}

SuitChoice::Paint SuitChoice::Paint::Nearest(const glm::vec3& shown)
{
    Paint best;
    float off = 1.0e9f;
    for (int h = 0; h < kHues; ++h)
    {
        for (int d = 0; d < kDepths; ++d)
        {
            for (int b = 0; b < kBrights; ++b)
            {
                const Paint paint{h, d, b};
                const glm::vec3 apart = paint.Shown() - shown;
                if (const float far = glm::dot(apart, apart); far < off)
                {
                    off = far;
                    best = paint;
                }
            }
        }
    }
    return best;
}

uint64_t SuitChoice::Bits() const
{
    uint64_t bits = 0;
    int at = 0;
    const auto put = [&](int value, int count, int width)
    {
        bits |= static_cast<uint64_t>(Kept(value, count)) << at;
        at += width;
    };
    for (const int kind : parts)
    {
        put(kind, kKinds, 2);
    }
    for (const Paint& paint : paints)
    {
        put(paint.hue, Paint::kHues, 6);
        put(paint.depth, Paint::kDepths, 4);
        put(paint.bright, Paint::kBrights, 5);
    }
    put(pattern, kPatterns, 2);
    put(visor, kVisors, 2);
    return bits;
}

SuitChoice SuitChoice::From(uint64_t bits)
{
    SuitChoice choice;
    const auto take = [&](int count, int width)
    {
        const int value = static_cast<int>(bits & ((1ull << width) - 1ull));
        bits >>= width;
        return Kept(value, count);
    };
    for (int& kind : choice.parts)
    {
        kind = take(kKinds, 2);
    }
    for (Paint& paint : choice.paints)
    {
        paint.hue = take(Paint::kHues, 6);
        paint.depth = take(Paint::kDepths, 4);
        paint.bright = take(Paint::kBrights, 5);
    }
    choice.pattern = take(kPatterns, 2);
    choice.visor = take(kVisors, 2);
    return choice;
}

SuitLook SuitChoice::Look() const
{
    SuitLook look;
    look.cloth = paints[Cloth].Colour();
    look.plate = paints[Plates].Colour();
    look.accent = paints[Trim].Colour();
    look.visor = kGlass[Kept(visor, kVisors)].glass;
    look.pattern = Kept(pattern, kPatterns);
    return look;
}

SuitLook SuitLook::Issued()
{
    return SuitChoice{}.Look();
}

// --- What each does ------------------------------------------------------------------------------------------------------------------

namespace
{
SuitFit Of(std::initializer_list<std::pair<SuitFit::Stat, float>> effects)
{
    SuitFit fit;
    for (const auto& [stat, times] : effects)
    {
        fit[stat] = times;
    }
    return fit;
}
} // namespace

SuitFit SuitChoice::PartFit(int part, int kind)
{
    using S = SuitFit;
    // (The first of each is what the suit comes with: nothing for it or against it.)
    static const SuitFit kFits[kParts][kKinds] = {
        // Helmet: a thick shell round less of a window; a light one, with a wide window, that tears easily.
        {{}, Of({{S::Hits, 0.9f}, {S::View, 0.88f}, {S::Stamina, 0.94f}}), Of({{S::View, 1.12f}, {S::Recovery, 1.1f}, {S::Tears, 1.25f}})},
        // Torso: everything to hand on a rig, over thinner cloth; a vest of plate that is a weight to run in.
        {{}, Of({{S::Reloads, 1.18f}, {S::Cold, 1.15f}, {S::Heat, 1.15f}}), Of({{S::Hits, 0.84f}, {S::Stamina, 0.85f}, {S::Speed, 0.97f}})},
        // Pack: next to nothing to carry and little air; a frame with bigger tanks and a second cell.
        {{}, Of({{S::Recovery, 1.25f}, {S::Speed, 1.03f}, {S::Air, 0.6f}}), Of({{S::Air, 1.6f}, {S::LampCell, 1.3f}, {S::Stamina, 0.88f}})},
        // Gloves: padding that takes a weapon's kick, slow on a magazine; a gauntlet, tough and stiff.
        {{}, Of({{S::Recoil, 0.8f}, {S::Cold, 0.9f}, {S::Reloads, 0.92f}}), Of({{S::Tears, 0.75f}, {S::Hits, 0.95f}, {S::Recoil, 1.12f}})},
        // Boots: soft over the ankle, quiet; heavy ones that take a fall, and are heard.
        {{}, Of({{S::Steps, 0.75f}, {S::Cold, 0.93f}, {S::Falls, 1.2f}}), Of({{S::Falls, 0.55f}, {S::Tears, 0.9f}, {S::Steps, 1.25f}})},
    };
    return kFits[Kept(part, kParts)][Kept(kind, kKinds)];
}

SuitFit SuitChoice::VisorFit(int visor)
{
    using S = SuitFit;
    static const SuitFit kFits[kVisors] = {Of({{S::Light, 1.15f}, {S::Radiation, 1.2f}}),
                                           {},
                                           Of({{S::Radiation, 0.75f}, {S::Heat, 0.88f}, {S::Light, 0.82f}}),
                                           Of({{S::Haze, 1.3f}, {S::Light, 0.92f}})};
    return kFits[Kept(visor, kVisors)];
}

SuitFit SuitChoice::PaintFit() const
{
    // Pale cloth throws the heat back and shows up; dark takes in what warmth there is and does not. By how much paler or darker the whole
    // of it is than it came: the cloth most of it.
    const auto pale = [](const std::array<Paint, kPaints>& paints)
    {
        const auto light = [](const Paint& paint) { return glm::dot(paint.Shown(), glm::vec3(0.3f, 0.59f, 0.11f)); };
        return light(paints[Cloth]) * 0.65f + light(paints[Plates]) * 0.27f + light(paints[Trim]) * 0.08f;
    };
    static const float kIssued = pale(SuitChoice{}.paints);
    const float off = pale(paints) - kIssued; // (about a third either way)
    SuitFit fit;
    fit[SuitFit::Seen] = 1.0f + off * 0.6f;
    fit[SuitFit::SeenMoving] = fit[SuitFit::Seen];
    fit[SuitFit::Heat] = 1.0f - off * 0.5f;
    fit[SuitFit::Cold] = 1.0f + off * 0.35f;
    return fit;
}

SuitFit SuitChoice::Fit() const
{
    SuitFit fit = PaintFit();
    for (int part = 0; part < kParts; ++part)
    {
        fit *= PartFit(part, parts[static_cast<size_t>(part)]);
    }
    fit *= VisorFit(visor);
    return fit;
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
const char* SuitChoice::PaintName(int paint) { return kPaintNames[Kept(paint, kPaints)]; }

namespace
{
// A thing's key taken apart: which part it is of (kParts a visor's), and which kind.
bool Split(const std::string& thing, int& part, int& kind)
{
    const size_t colon = thing.find(':');
    if (colon == std::string::npos || colon + 2 != thing.size())
    {
        return false;
    }
    const std::string of = thing.substr(0, colon);
    kind = thing[colon + 1] - '0';
    for (part = 0; part < SuitChoice::kParts; ++part)
    {
        if (of == kPartKeys[part])
        {
            return kind >= 0 && kind < SuitChoice::kKinds;
        }
    }
    return of == "visor" && kind >= 0 && kind < SuitChoice::kVisors;
}
} // namespace

bool SuitChoice::IsThing(const std::string& thing)
{
    int part = 0;
    int kind = 0;
    return Split(thing, part, kind);
}

std::string SuitChoice::ThingName(const std::string& thing)
{
    int part = 0;
    int kind = 0;
    if (!Split(thing, part, kind))
    {
        return thing;
    }
    if (part >= kParts)
    {
        return std::string(VisorName(kind)) + " visor";
    }
    const std::string name = KindName(part, kind);
    // (What says by itself what it is goes by that.)
    static constexpr const char* kPlain[kParts] = {" helmet", "", " pack", " gloves", " boots"};
    return part == Torso || name == "Gauntlet" || name == "Gaiter" ? name + (name == "Gauntlet" ? "s" : name == "Gaiter" ? " boots" : "") : name + kPlain[part];
}

SuitFit SuitChoice::ThingFit(const std::string& thing)
{
    int part = 0;
    int kind = 0;
    if (!Split(thing, part, kind))
    {
        return {};
    }
    return part < kParts ? PartFit(part, kind) : VisorFit(kind);
}

SuitChoice SuitChoice::Allowed(const std::vector<std::string>& owned) const
{
    const auto has = [&](const std::string& thing) { return std::find(owned.begin(), owned.end(), thing) != owned.end(); };
    const SuitChoice issued;
    SuitChoice allowed = *this;
    for (int part = 0; part < kParts; ++part)
    {
        int& kind = allowed.parts[static_cast<size_t>(part)];
        if (!has(PartThing(part, kind)))
        {
            kind = issued.parts[static_cast<size_t>(part)];
        }
    }
    allowed.visor = has(VisorThing(visor)) ? visor : issued.visor;
    return allowed;
}

glm::vec3 SuitChoice::VisorTint(int visor, float& amount)
{
    const Visor& glass = kGlass[Kept(visor, kVisors)];
    amount = glass.amount;
    // (As much light through it as it says, against the one it comes with: VisorFit.)
    const auto through = [](const Visor& of) { return 1.0f + (glm::dot(of.tint, glm::vec3(0.3f, 0.59f, 0.11f)) - 1.0f) * of.amount; };
    const float want = through(kGlass[SuitChoice{}.visor]) * VisorFit(visor)[SuitFit::Light];
    return glass.tint + glm::vec3((want / through(glass) - 1.0f) / glass.amount);
}

} // namespace pred
