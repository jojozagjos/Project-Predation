#include "Game/Creature/CreatureAnatomy.h"

#include "Game/Creature/CreatureTraits.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pred
{
namespace
{
// The anatomy's own random stream, apart from the temperament's
uint64_t AnatomyStream(uint32_t seed)
{
    const uint32_t body = CreatureSeed::IsChosen(seed) ? seed & ~CreatureSeed::kVariantBits : seed;
    return (static_cast<uint64_t>(body) * 0x9E3779B97F4A7C15ull) ^ 0x00A7A70B0D1E5ull;
}

int RangeInt(SeededRandom& random, int low, int high)
{
    return low + static_cast<int>(random.Unit() * static_cast<float>(high - low + 1) * 0.9999f);
}

// Skins: pale, sickly and wet-looking, or nearly black
constexpr glm::vec3 kSkins[] = {
    {0.62f, 0.60f, 0.55f}, // corpse white
    {0.46f, 0.46f, 0.44f}, // ash grey
    {0.56f, 0.52f, 0.40f}, // jaundiced
    {0.42f, 0.36f, 0.39f}, // bruised
    {0.47f, 0.50f, 0.44f}, // grave-mould green-grey
    {0.15f, 0.15f, 0.16f}, // charcoal
};
// The colour families (ColourFamily), each
struct Family
{
    glm::vec3 skin;
    glm::vec3 under;
    glm::vec3 markings;
    glm::vec3 accent;
    glm::vec3 glow;
    glm::vec3 eye;
    float glowChance;
    float roughLow;
    float roughHigh;
    SkinPattern patterns[2];
};
constexpr Family kFamilies[] = {
    {{0.12f, 0.09f, 0.08f}, {0.24f, 0.13f, 0.08f}, {0.04f, 0.035f, 0.03f}, {0.6f, 0.2f, 0.05f}, {2.4f, 0.75f, 0.15f}, {2.0f, 0.6f, 0.1f}, 1.0f, 0.4f, 0.6f, {SkinPattern::Veined, SkinPattern::Mottled}},
    {{0.36f, 0.05f, 0.045f}, {0.52f, 0.26f, 0.2f}, {0.05f, 0.025f, 0.025f}, {0.62f, 0.1f, 0.08f}, {0.0f, 0.0f, 0.0f}, {1.6f, 1.2f, 0.3f}, 0.0f, 0.35f, 0.5f, {SkinPattern::Striped, SkinPattern::Saddle}},
    {{0.55f, 0.35f, 0.15f}, {0.74f, 0.64f, 0.46f}, {0.15f, 0.08f, 0.045f}, {0.62f, 0.26f, 0.12f}, {0.0f, 0.0f, 0.0f}, {1.5f, 0.9f, 0.2f}, 0.0f, 0.55f, 0.72f, {SkinPattern::Rosettes, SkinPattern::Spotted}},
    {{0.035f, 0.06f, 0.11f}, {0.36f, 0.43f, 0.5f}, {0.015f, 0.025f, 0.045f}, {0.1f, 0.3f, 0.46f}, {0.3f, 1.6f, 2.3f}, {0.4f, 1.8f, 2.2f}, 1.0f, 0.3f, 0.45f, {SkinPattern::Spotted, SkinPattern::Saddle}},
    {{0.66f, 0.6f, 0.5f}, {0.76f, 0.71f, 0.6f}, {0.42f, 0.16f, 0.07f}, {0.52f, 0.2f, 0.12f}, {0.0f, 0.0f, 0.0f}, {1.6f, 0.3f, 0.2f}, 0.0f, 0.5f, 0.7f, {SkinPattern::Banded, SkinPattern::Striped}},                       // BoneRust
    {{0.19f, 0.25f, 0.11f}, {0.42f, 0.42f, 0.26f}, {0.06f, 0.09f, 0.04f}, {0.46f, 0.4f, 0.12f}, {1.2f, 1.7f, 0.3f}, {0.9f, 1.2f, 0.6f}, 0.25f, 0.5f, 0.7f, {SkinPattern::Mottled, SkinPattern::Rosettes}},
    {{0.44f, 0.5f, 0.09f}, {0.62f, 0.63f, 0.3f}, {0.035f, 0.045f, 0.02f}, {0.72f, 0.55f, 0.05f}, {0.9f, 2.1f, 0.3f}, {0.9f, 1.8f, 0.3f}, 0.7f, 0.3f, 0.45f, {SkinPattern::Spotted, SkinPattern::Banded}},
    {{0.25f, 0.13f, 0.29f}, {0.5f, 0.42f, 0.52f}, {0.07f, 0.035f, 0.09f}, {0.72f, 0.2f, 0.5f}, {1.7f, 0.4f, 1.9f}, {1.8f, 0.4f, 1.6f}, 0.6f, 0.35f, 0.5f, {SkinPattern::Mottled, SkinPattern::Spotted}},       // Violet
    {{0.7f, 0.76f, 0.82f}, {0.86f, 0.88f, 0.9f}, {0.2f, 0.3f, 0.44f}, {0.4f, 0.6f, 0.82f}, {0.5f, 1.4f, 2.1f}, {0.6f, 1.4f, 2.0f}, 0.5f, 0.45f, 0.65f, {SkinPattern::Saddle, SkinPattern::Mottled}},
    {{0.62f, 0.49f, 0.3f}, {0.79f, 0.71f, 0.53f}, {0.3f, 0.19f, 0.09f}, {0.56f, 0.34f, 0.2f}, {0.0f, 0.0f, 0.0f}, {1.5f, 0.9f, 0.2f}, 0.0f, 0.6f, 0.75f, {SkinPattern::Striped, SkinPattern::Banded}},
    {{0.04f, 0.09f, 0.07f}, {0.14f, 0.19f, 0.17f}, {0.07f, 0.3f, 0.27f}, {0.1f, 0.46f, 0.4f}, {0.2f, 2.0f, 1.5f}, {0.3f, 2.0f, 1.8f}, 0.8f, 0.22f, 0.35f, {SkinPattern::Banded, SkinPattern::Veined}},       // Iridescent
    {{0.55f, 0.21f, 0.19f}, {0.66f, 0.42f, 0.38f}, {0.28f, 0.04f, 0.05f}, {0.76f, 0.3f, 0.3f}, {0.0f, 0.0f, 0.0f}, {1.2f, 1.25f, 1.2f}, 0.0f, 0.3f, 0.42f, {SkinPattern::Veined, SkinPattern::Mottled}},
    {{0.42f, 0.23f, 0.05f}, {0.6f, 0.42f, 0.17f}, {0.11f, 0.055f, 0.02f}, {0.82f, 0.46f, 0.08f}, {2.0f, 1.2f, 0.2f}, {1.5f, 0.9f, 0.2f}, 0.3f, 0.22f, 0.35f, {SkinPattern::Banded, SkinPattern::Saddle}},
    {{0.07f, 0.17f, 0.07f}, {0.3f, 0.36f, 0.2f}, {0.02f, 0.035f, 0.02f}, {0.82f, 0.36f, 0.05f}, {0.0f, 0.0f, 0.0f}, {1.5f, 0.7f, 0.15f}, 0.0f, 0.4f, 0.6f, {SkinPattern::Striped, SkinPattern::Banded}},                  // Jungle
    {{0.23f, 0.27f, 0.33f}, {0.5f, 0.52f, 0.55f}, {0.62f, 0.64f, 0.66f}, {0.35f, 0.45f, 0.62f}, {0.0f, 0.0f, 0.0f}, {1.6f, 0.3f, 0.2f}, 0.0f, 0.45f, 0.62f, {SkinPattern::Striped, SkinPattern::Saddle}},
    {{0.028f, 0.026f, 0.03f}, {0.075f, 0.065f, 0.075f}, {0.26f, 0.03f, 0.03f}, {0.5f, 0.05f, 0.05f}, {2.4f, 0.3f, 0.15f}, {2.2f, 0.3f, 0.2f}, 0.8f, 0.2f, 0.32f, {SkinPattern::Veined, SkinPattern::Banded}}, // Obsidian
};
static_assert(std::size(kFamilies) == static_cast<size_t>(ColourFamily::Count));

// Dim: pinpricks deep in the sockets
constexpr glm::vec3 kEyeGlows[] = {
    {1.6f, 0.30f, 0.20f},
    {1.5f, 0.90f, 0.20f},
    {0.9f, 1.20f, 0.60f}, // sickly yellow-green
    {1.2f, 1.25f, 1.20f}, // dead white
};

} // namespace

const char* BodyPlanName(BodyPlan plan)
{
    switch (plan)
    {
    case BodyPlan::Quadruped:
        return "four-legged";
    case BodyPlan::Hexapod:
        return "six-legged";
    case BodyPlan::Biped:
        return "two-legged";
    case BodyPlan::Crawler:
        return "crawling";
    case BodyPlan::Count:
        break;
    }
    return "?";
}

const char* BodyBuildName(BodyBuild build)
{
    switch (build)
    {
    case BodyBuild::Ordinary:
        return "ordinary";
    case BodyBuild::Gaunt:
        return "gaunt";
    case BodyBuild::Heavy:
        return "heavy";
    case BodyBuild::Stilted:
        return "stilt-legged";
    case BodyBuild::Low:
        return "low-slung";
    case BodyBuild::Hunched:
        return "hunched";
    case BodyBuild::Long:
        return "long-bodied";
    case BodyBuild::Hulking:
        return "hulking";
    case BodyBuild::Waisted:
        return "wasp-waisted";
    case BodyBuild::Shelled:
        return "shelled";
    case BodyBuild::Sprawling:
        return "sprawling";
    case BodyBuild::Count:
        break;
    }
    return "?";
}

const char* DeformityName(Deformity deformity)
{
    switch (deformity)
    {
    case Deformity::ManyArms:
        return "rows of arms";
    case Deformity::Swollen:
        return "swollen";
    default:
        return "whole";
    }
}

const char* HeadShapeName(HeadShape shape)
{
    switch (shape)
    {
    case HeadShape::Ordinary:
        return "ordinary head";
    case HeadShape::Skull:
        return "gaunt head";
    case HeadShape::Snout:
        return "long snout";
    case HeadShape::Pitted:
        return "pitted head";
    case HeadShape::Beak:
        return "beaked head";
    case HeadShape::Maw:
        return "all mouth";
    case HeadShape::Count:
        break;
    }
    return "?";
}

const char* SizeClassName(SizeClass size)
{
    switch (size)
    {
    case SizeClass::Small:
        return "small";
    case SizeClass::Medium:
        return "medium";
    case SizeClass::Large:
        return "large";
    case SizeClass::Count:
        break;
    }
    return "?";
}

const char* SkinPatternName(SkinPattern pattern)
{
    static const char* const kNames[] = {"mottled", "spotted", "striped", "banded", "rosettes", "saddle", "veined"};
    return pattern < SkinPattern::Count ? kNames[static_cast<size_t>(pattern)] : "?";
}

const char* TailEndName(TailEnd end)
{
    static const char* const kNames[] = {"plain", "fan", "spikes"};
    return end < TailEnd::Count ? kNames[static_cast<size_t>(end)] : "?";
}

const char* ColourFamilyName(ColourFamily family)
{
    static const char* const kNames[] = {"ember", "blood", "ochre", "abyss", "bone and rust", "moss", "toxic", "violet",
                                         "ice", "sand", "iridescent", "flesh", "amber", "jungle", "slate", "obsidian"};
    return family < ColourFamily::Count ? kNames[static_cast<size_t>(family)] : "?";
}

namespace CreatureSeed
{
// Bits 0-4 the family
uint32_t Chosen(uint32_t random, ColourFamily family, CreatureSize size, BodyPlan plan)
{
    return kChosen | ((random & 0xFFFFFu) << 11) | (static_cast<uint32_t>(std::min(plan, BodyPlan::Count)) << 8) |
           (static_cast<uint32_t>(std::min(size, CreatureSize::Big)) << 5) | static_cast<uint32_t>(std::min(family, ColourFamily::Count));
}

uint32_t Variant(uint32_t seed)
{
    return (seed & kVariantBits) >> 11;
}

bool IsChosen(uint32_t seed)
{
    return (seed & kChosen) != 0u;
}

ColourFamily Family(uint32_t seed)
{
    return IsChosen(seed) ? static_cast<ColourFamily>(std::min<uint32_t>(seed & 0x1Fu, static_cast<uint32_t>(ColourFamily::Count))) : ColourFamily::Count;
}

CreatureSize Size(uint32_t seed)
{
    return IsChosen(seed) ? static_cast<CreatureSize>(std::min<uint32_t>((seed >> 5) & 0x7u, static_cast<uint32_t>(CreatureSize::Big))) : CreatureSize::Any;
}

BodyPlan Plan(uint32_t seed)
{
    return IsChosen(seed) ? static_cast<BodyPlan>(std::min<uint32_t>((seed >> 8) & 0x7u, static_cast<uint32_t>(BodyPlan::Count))) : BodyPlan::Count;
}
} // namespace CreatureSeed

CreatureAnatomy CreatureAnatomy::FromSeed(uint32_t seed)
{
    // Drawn in a fixed order
    SeededRandom random(AnatomyStream(seed));
    CreatureAnatomy a;
    a.seed = seed;

    // Every kind turns up about as often as any other
    const float plan = random.Unit();
    a.plan = plan < 0.16f    ? BodyPlan::Crawler
             : plan < 0.4f  ? BodyPlan::Quadruped
             : plan < 0.6f  ? BodyPlan::Hexapod
                            : BodyPlan::Biped;
    // Or the kind chosen for it, living somewhere
    if (CreatureSeed::Plan(seed) < BodyPlan::Count)
    {
        a.plan = CreatureSeed::Plan(seed);
    }
    // Whether it is built as a person is, if it stands on two legs, and some of those go on all fours instead
    SeededRandom built(AnatomyStream(seed & ~CreatureSeed::kVariantBits) ^ 0x9E6C63D0876A9A47ull);
    const bool manlike = built.Unit() < 0.4f;
    if (a.plan == BodyPlan::Biped && CreatureSeed::Plan(seed) >= BodyPlan::Count && manlike && built.Unit() < 0.25f)
    {
        a.plan = BodyPlan::Crawler;
    }
    const bool crawler = a.plan == BodyPlan::Crawler;
    SeededRandom look(AnatomyStream(seed) ^ 0x5bd1e9955bd1e995ull);
    {
        const float b = look.Unit();
        if (crawler)
        {
            a.build = b < 0.25f ? BodyBuild::Ordinary : b < 0.45f ? BodyBuild::Gaunt : b < 0.56f ? BodyBuild::Heavy
                    : b < 0.67f ? BodyBuild::Stilted : b < 0.75f ? BodyBuild::Hunched : b < 0.87f ? BodyBuild::Hulking : BodyBuild::Long;
        }
        else
        {
            a.build = b < 0.12f ? BodyBuild::Ordinary : b < 0.22f ? BodyBuild::Gaunt : b < 0.31f ? BodyBuild::Heavy
                    : b < 0.41f ? BodyBuild::Stilted : b < 0.49f ? BodyBuild::Low : b < 0.57f ? BodyBuild::Hunched
                    : b < 0.65f ? BodyBuild::Long : b < 0.75f ? BodyBuild::Hulking : b < 0.85f ? BodyBuild::Waisted
                    : b < 0.93f ? BodyBuild::Shelled : BodyBuild::Sprawling;
            // Something that stands on two legs is not built low or long
            if (a.plan == BodyPlan::Biped && (a.build == BodyBuild::Low || a.build == BodyBuild::Long))
            {
                a.build = a.build == BodyBuild::Low ? BodyBuild::Heavy : BodyBuild::Stilted;
            }
            if (a.build == BodyBuild::Sprawling && a.plan == BodyPlan::Biped)
            {
                a.build = BodyBuild::Hunched;
            }
        }
        const float h = look.Unit();
        if (crawler)
        {
            a.headShape = h < 0.22f ? HeadShape::Skull : h < 0.42f ? HeadShape::Maw : h < 0.56f ? HeadShape::Pitted : h < 0.7f ? HeadShape::Beak : h < 0.84f ? HeadShape::Snout : HeadShape::Ordinary;
        }
        else
        {
            a.headShape = h < 0.28f ? HeadShape::Ordinary : h < 0.4f ? HeadShape::Snout : h < 0.52f ? HeadShape::Pitted : h < 0.65f ? HeadShape::Beak
                        : h < 0.8f ? HeadShape::Maw : HeadShape::Skull;
            a.person = a.plan == BodyPlan::Biped && manlike;
            if (a.person && (a.build == BodyBuild::Shelled || a.build == BodyBuild::Hunched))
            {
                a.build = BodyBuild::Gaunt;
            }
        }
        const float p = look.Unit();
        a.pattern = p < 0.5f ? SkinPattern::Mottled : p < 0.75f ? SkinPattern::Spotted : SkinPattern::Striped;
        a.growths = look.Unit() < 0.3f ? look.Range(0.3f, 1.0f) : 0.0f;
    }
    // How each build bends the body's measurements, and the legs'
    glm::vec3 bodyScale{1.0f}; // length, width, depth
    float legHeight = 1.0f;
    float legThickness = 1.0f;
    float extraHunch = 0.0f;
    switch (a.build)
    {
    case BodyBuild::Gaunt:
        bodyScale = {1.0f, 0.8f, 0.82f};
        legThickness = 0.72f;
        legHeight = 1.08f;
        break;
    case BodyBuild::Heavy:
        bodyScale = {1.08f, 1.3f, 1.35f};
        legThickness = 1.45f;
        legHeight = 0.88f;
        break;
    case BodyBuild::Stilted:
        bodyScale = {0.85f, 0.85f, 0.85f};
        legThickness = 0.8f;
        legHeight = 1.6f;
        break;
    case BodyBuild::Low:
        bodyScale = {1.25f, 1.1f, 0.85f};
        legThickness = 1.15f;
        legHeight = 0.55f;
        break;
    case BodyBuild::Hunched:
        bodyScale = {0.95f, 1.1f, 1.05f};
        legThickness = 1.2f;
        extraHunch = 0.3f;
        break;
    case BodyBuild::Long:
        bodyScale = {1.7f, 0.85f, 0.8f};
        legHeight = 0.7f;
        break;
    case BodyBuild::Hulking:
        bodyScale = {1.0f, 1.28f, 1.22f};
        legThickness = 1.3f;
        extraHunch = 0.24f;
        break;
    case BodyBuild::Waisted:
        bodyScale = {1.2f, 0.9f, 0.95f};
        legThickness = 0.8f;
        legHeight = 1.15f;
        break;
    case BodyBuild::Shelled:
        bodyScale = {1.05f, 1.35f, 1.15f};
        legThickness = 1.2f;
        legHeight = 0.75f;
        break;
    case BodyBuild::Sprawling:
        bodyScale = {1.3f, 1.1f, 0.78f};
        legThickness = 1.15f;
        legHeight = 0.55f;
        break;
    default:
        break;
    }
    // Overall scale, weighted towards the middle and away from the largest
    float s = 0.62f + 0.8f * std::pow(random.Unit(), 1.35f);
    if (look.Unit() < 0.1f)
    {
        s *= look.Unit() < 0.5f ? 0.78f : 1.25f;
    }
    // One of a pack
    if (CreatureSeed::IsChosen(seed))
    {
        s *= 1.0f + 0.04f * (static_cast<float>(CreatureSeed::Variant(seed)) - 3.5f) / 3.5f;
    }
    // Chosen a size, living somewhere
    switch (CreatureSeed::Size(seed))
    {
    case CreatureSize::Tiny:
        s = 0.3f + 0.08f * (s - 0.62f);
        break;
    case CreatureSize::Small:
        s = 0.42f + 0.12f * (s - 0.62f);
        break;
    case CreatureSize::Usual:
        s = std::clamp(s, 0.8f, 1.25f);
        break;
    case CreatureSize::Big:
        s = 1.75f + 0.4f * (s - 0.62f);
        break;
    default:
        break;
    }
    if (a.person && CreatureSeed::Size(seed) != CreatureSize::Big)
    {
        s = std::min(s, 1.15f);
    }

    switch (a.plan)
    {
    case BodyPlan::Quadruped:
        a.length = random.Range(1.1f, 1.7f) * s;
        a.width = random.Range(0.36f, 0.6f) * s;
        a.depth = random.Range(0.32f, 0.5f) * s;
        a.hipHeight = random.Range(0.45f, 0.8f) * s;
        a.hunch = random.Range(0.0f, 0.18f) * s;
        break;
    case BodyPlan::Hexapod:
        a.length = random.Range(1.2f, 1.9f) * s;
        a.width = random.Range(0.4f, 0.65f) * s;
        a.depth = random.Range(0.26f, 0.4f) * s;
        a.hipHeight = random.Range(0.3f, 0.55f) * s;
        a.hunch = random.Range(0.0f, 0.06f) * s;
        break;
    case BodyPlan::Crawler:
        a.length = random.Range(0.62f, 0.85f) * s;
        a.width = random.Range(0.38f, 0.5f) * s;
        a.depth = random.Range(0.22f, 0.3f) * s;
        a.hipHeight = random.Range(0.5f, 0.72f) * s;
        a.hunch = random.Range(0.18f, 0.4f) * s;
        break;
    case BodyPlan::Biped:
    case BodyPlan::Count:
        a.length = random.Range(0.9f, 1.3f) * s;
        a.width = random.Range(0.36f, 0.55f) * s;
        a.depth = random.Range(0.4f, 0.6f) * s;
        a.hipHeight = random.Range(0.8f, 1.2f) * s;
        a.hunch = random.Range(0.0f, 0.1f) * s;
        if (a.person)
        {
            // Leaning well forward at its lowest
            a.length = random.Range(0.36f, 0.48f) * s;
            a.width = random.Range(0.36f, 0.46f) * s;
            a.depth = random.Range(0.21f, 0.28f) * s;
            a.hipHeight = random.Range(0.85f, 1.15f) * s;
            a.hunch = a.length;
        }
        break;
    }
    a.length *= bodyScale.x;
    a.width *= bodyScale.y;
    a.depth *= bodyScale.z;
    a.hipHeight = std::max(a.hipHeight * legHeight, 0.26f);
    a.hunch = a.person ? a.length * 1.35f : a.hunch + extraHunch * s;
    a.segments = RangeInt(random, 3, 6);
    a.taper = random.Range(0.0f, 0.4f);

    const bool extraArms = crawler && random.Unit() < 0.25f;
    // A many-legged runner
    const uint32_t legHash = ((seed & ~CreatureSeed::kVariantBits) * 0x2545F491u) ^ 0x9E3779B9u;
    const bool manyLegged = a.plan == BodyPlan::Hexapod && (a.build == BodyBuild::Long || a.build == BodyBuild::Low || (legHash >> 7) % 4u == 0u);
    if (manyLegged)
    {
        a.length *= 1.35f;
    }
    a.length = std::min(a.length, 2.1f * s);
    const int pairs = a.plan == BodyPlan::Hexapod ? (manyLegged ? 4 + static_cast<int>((legHash >> 13) % 4u) : 3)
                                                  : (a.plan == BodyPlan::Biped ? 1 : (extraArms ? 3 : 2));
    for (int p = 0; p < pairs; ++p)
    {
        LegPair leg;
        leg.along = pairs == 1 ? 0.55f : (0.1f + 0.8f * static_cast<float>(p) / static_cast<float>(pairs - 1));
        leg.hipSpread = a.width * 0.5f * random.Range(0.6f, 0.9f);
        leg.footSpread = a.plan == BodyPlan::Hexapod ? a.width * 0.5f + random.Range(0.4f, 0.75f) * s
                                                     : leg.hipSpread + random.Range(0.0f, 0.08f) * s;
        leg.thickness = (a.plan == BodyPlan::Hexapod   ? random.Range(0.035f, 0.06f)
                         : a.plan == BodyPlan::Biped   ? random.Range(0.095f, 0.135f)
                                                       : random.Range(0.05f, 0.09f)) * s;
        leg.foot = random.Range(0.1f, 0.2f) * s;
        float bend = random.Range(1.12f, 1.3f);
        if (a.plan == BodyPlan::Biped)
        {
            // Sprung, on long feet
            bend = 1.32f + 0.9f * (bend - 1.12f);
            leg.foot = 0.17f * s + 0.6f * leg.foot;
            leg.footSpread += 0.05f * s;
            if (a.person)
            {
                bend = random.Range(1.03f, 1.1f);
                leg.along = 1.0f;
                leg.hipSpread = a.width * 0.32f;
                leg.footSpread = leg.hipSpread + 0.03f * s;
                leg.thickness = random.Range(0.062f, 0.08f) * s;
                leg.foot = random.Range(0.15f, 0.2f) * s;
            }
        }
        if (crawler)
        {
            // Arms at the very front, from the ends of the shoulders
            leg.arm = p < pairs - 1;
            leg.along = !leg.arm ? 1.0f : (p == 0 ? 0.0f : 0.3f);
            leg.hipSpread = a.width * 0.5f * (leg.arm ? random.Range(0.85f, 1.0f) : random.Range(0.45f, 0.62f));
            leg.footSpread = leg.hipSpread + random.Range(0.03f, 0.14f) * s;
            leg.footForward = leg.arm ? -random.Range(0.14f, 0.32f) * s : random.Range(0.0f, 0.1f) * s;
            leg.thickness = (leg.arm ? random.Range(0.048f, 0.064f) : random.Range(0.055f, 0.075f)) * s;
            leg.foot = (leg.arm ? random.Range(0.13f, 0.18f) : random.Range(0.14f, 0.19f)) * s;
            bend = leg.arm ? random.Range(1.15f, 1.3f) : random.Range(1.14f, 1.3f);
            if (leg.arm && p > 0)
            {
                leg.hipSpread *= 0.75f;
                leg.thickness *= 0.8f;
                leg.footForward *= 0.5f;
            }
        }
        leg.thickness *= legThickness * (manyLegged ? 0.8f : 1.0f);
        if (a.build == BodyBuild::Hulking && !crawler && pairs > 1)
        {
            // Walking on great forelimbs
            leg.thickness *= p == 0 ? 1.3f : 0.85f;
            leg.footForward -= p == 0 ? 0.12f * s : 0.0f;
        }
        if (a.build == BodyBuild::Sprawling && a.plan == BodyPlan::Quadruped)
        {
            leg.footSpread = leg.hipSpread + (0.26f + 0.5f * (leg.footSpread - leg.hipSpread) / s) * s;
        }
        const float drop = a.HipY(leg.along) - leg.thickness;
        const float out = leg.footSpread - leg.hipSpread;
        const float reach = std::sqrt(drop * drop + out * out + leg.footForward * leg.footForward);
        const float total = reach * bend;
        leg.upper = total * random.Range(0.42f, 0.55f);
        leg.lower = total - leg.upper;
        // Hind legs of a four-legged one, and both of a two-legged one
        leg.backwardKnee = (a.plan == BodyPlan::Biped && !a.person) || (a.plan == BodyPlan::Quadruped && p == pairs - 1);
        a.legs.push_back(leg);
    }

    // Arms it carries folded before it: small ones, long clawed ones, or a pair of scythes
    {
        SeededRandom arms(AnatomyStream(seed) ^ 0x8F14E45FCEEA167Aull);
        const float luck = arms.Unit();
        const float kind = arms.Unit();
        const float share = a.plan == BodyPlan::Biped ? 0.7f : a.plan == BodyPlan::Hexapod ? (manyLegged ? 0.2f : 0.45f) : a.plan == BodyPlan::Quadruped ? 0.12f : 0.0f;
        if (a.person)
        {
            // Hanging to its knees, and further
            LegPair arm;
            arm.arm = true;
            arm.held = true;
            const float reach = (1.6f * a.length + 0.3f * a.hipHeight) * arms.Range(0.85f, 1.3f);
            arm.along = 0.0f;
            arm.hipSpread = a.width * 0.48f;
            arm.footSpread = arm.hipSpread + 0.04f * s;
            arm.upper = reach * 0.49f;
            arm.lower = reach * 0.51f;
            arm.foot = arms.Range(0.13f, 0.21f) * s;
            arm.thickness = arms.Range(0.044f, 0.058f) * s * (a.build == BodyBuild::Hulking || a.build == BodyBuild::Heavy ? 1.35f : 1.0f);
            a.legs.push_back(arm);
        }
        else if (luck < share)
        {
            LegPair arm;
            arm.arm = true;
            arm.held = true;
            arm.blade = kind > (a.plan == BodyPlan::Biped ? 0.72f : 0.5f);
            const float size = (arm.blade ? arms.Range(0.3f, 0.42f) : kind < 0.4f ? arms.Range(0.17f, 0.24f) : arms.Range(0.3f, 0.44f)) * s;
            arm.along = 0.02f;
            arm.hipSpread = a.width * 0.42f;
            arm.footSpread = arm.hipSpread + 0.04f * s;
            arm.upper = size;
            arm.lower = size * arms.Range(0.95f, 1.15f);
            arm.foot = size * (arm.blade ? 1.05f : 0.34f);
            arm.thickness = size * (kind < 0.4f ? 0.17f : 0.14f) * (a.build == BodyBuild::Gaunt ? 0.8f : 1.0f);
            a.legs.push_back(arm);
        }
    }

    a.neckLength = (a.plan == BodyPlan::Hexapod   ? random.Range(0.05f, 0.15f)
                    : a.plan == BodyPlan::Biped   ? random.Range(0.25f, 0.5f)
                    : crawler                     ? random.Range(0.1f, 0.22f)
                                                  : random.Range(0.15f, 0.45f)) * s;
    a.neckThickness = std::min(a.width, a.depth) * random.Range(0.35f, 0.5f);
    a.headLength = random.Range(0.3f, 0.6f) * s;
    a.headWidth = random.Range(0.22f, 0.38f) * s;
    a.headDepth = random.Range(0.2f, 0.32f) * s;
    a.jawLength = a.headLength * random.Range(0.6f, 1.05f);
    if (crawler)
    {
        // A head about a person's size
        a.headLength = random.Range(0.22f, 0.29f) * s;
        a.headWidth = random.Range(0.15f, 0.2f) * s;
        a.headDepth = random.Range(0.19f, 0.25f) * s;
        a.jawLength = a.headLength * random.Range(0.72f, 0.95f);
        a.neckThickness = std::min(a.width, a.depth) * random.Range(0.32f, 0.4f);
    }

    const float eyes = random.Unit();
    a.eyes = crawler ? (eyes < 0.84f ? 2 : 4) : (eyes < 0.57f ? 2 : (eyes < 0.85f ? 4 : 6));
    a.eyeSize = random.Range(0.022f, 0.05f) * s;
    a.eyeGlow = kEyeGlows[RangeInt(random, 0, static_cast<int>(std::size(kEyeGlows)) - 1)];
    const float frills = random.Unit();
    a.frills = frills < 0.35f ? random.Range(0.3f, 1.0f) : 0.0f;
    if (crawler)
    {
        // Frills on a skull would be a costume
        a.frills = 0.0f;
    }

    const float tail = random.Unit();
    a.tailLength = (a.plan == BodyPlan::Biped      ? random.Range(1.1f, 1.8f)
                    : a.plan == BodyPlan::Hexapod  ? (tail < 0.4f ? 0.0f : random.Range(0.2f, 0.6f))
                    : crawler                      ? 0.0f
                                                   : random.Range(0.3f, 1.3f)) * s;
    a.tailSegments = RangeInt(random, 3, 6);
    a.tailThickness = a.depth * random.Range(0.18f, 0.3f);

    a.plates = random.Unit() < 0.35f && !crawler ? RangeInt(random, 2, 6) : 0;
    a.spines = random.Unit() < 0.4f ? RangeInt(random, 3, 9) : 0;
    a.spineLength = random.Range(0.08f, 0.3f) * s;
    if (crawler)
    {
        // Short bony spurs where the vertebrae push through
        a.spineLength *= 0.45f;
    }

    const glm::vec3 skin = kSkins[RangeInt(random, 0, static_cast<int>(std::size(kSkins)) - 1)];
    const glm::vec3 shade{random.Range(0.92f, 1.08f), random.Range(0.92f, 1.08f), random.Range(0.92f, 1.08f)};
    a.skin = glm::clamp(skin * shade, glm::vec3(0.05f), glm::vec3(0.8f));
    a.underside = a.skin * random.Range(0.5f, 0.75f);
    // Slick rather than dry
    a.roughness = random.Range(0.38f, 0.62f);

    // The details, drawn last
    a.snout = crawler ? random.Range(0.6f, 1.1f) : random.Range(0.85f, 1.35f);
    a.gape = random.Range(0.1f, 1.0f);
    a.teeth = RangeInt(random, 5, 14);
    a.toothLength = random.Range(0.6f, 1.7f) * (a.teeth < 8 ? 1.3f : 1.0f);
    a.ribs = crawler ? random.Range(0.55f, 1.0f) : random.Range(0.0f, 0.8f);
    a.fingers = crawler ? RangeInt(random, 3, 5) : RangeInt(random, 2, 4);
    a.clawLength = random.Range(0.6f, 1.6f);
    a.brow = random.Range(0.2f, 1.0f);
    a.cranium = random.Range(0.85f, 1.25f);

    // The head's kind, over whatever was drawn for it
    switch (a.headShape)
    {
    case HeadShape::Skull:
        a.snout = std::min(a.snout, 0.75f);
        a.cranium = std::max(a.cranium, 1.1f);
        break;
    case HeadShape::Snout:
        a.snout = std::max(a.snout, 1.4f);
        a.headWidth *= 0.8f;
        a.jawLength *= 1.25f;
        a.teeth = std::max(a.teeth, 12);
        a.toothLength *= 0.8f;
        break;
    case HeadShape::Pitted:
        a.cranium = 1.05f;
        a.snout = std::max(a.snout, 1.2f);
        a.brow = 0.8f;
        // Its two eyes small and sunk among the pits
        a.eyes = 2;
        a.eyeSize *= 0.7f;
        break;
    case HeadShape::Beak:
        a.tusks = 0;
        break;
    case HeadShape::Maw:
        a.headWidth *= 1.2f;
        a.headDepth *= 1.15f;
        a.jawLength *= 1.35f;
        a.gape = std::max(a.gape, 0.8f);
        a.toothLength *= 1.35f;
        a.teeth = std::max(a.teeth, 10);
        break;
    default:
        break;
    }
    // A head in keeping with what carries it
    if (a.person)
    {
        a.headLength = std::clamp(a.headLength, 0.24f * s, 0.33f * s);
        a.headWidth = random.Range(0.16f, 0.2f) * s;
        a.neckThickness = a.headWidth * random.Range(0.55f, 0.7f);
        a.neckLength = random.Range(0.12f, 0.22f) * s;
        a.frills = 0.0f;
        a.fingers = std::max(a.fingers, 4);
        a.plates = 0;
        a.growths *= 0.4f;
        a.tailLength = 0.0f;
        a.spineLength *= 0.5f;
    }
    else if (!crawler)
    {
        // Mostly head, some of them
        SeededRandom size(AnatomyStream(seed) ^ 0x3C79AC492BA7B653ull);
        const bool great = size.Unit() < 0.16f;
        a.headLength = great ? size.Range(0.56f, 0.74f) * a.length : std::clamp(a.headLength, 0.3f * a.length, 0.52f * a.length);
        a.headWidth = great ? size.Range(0.95f, 1.25f) * a.width : std::clamp(a.headWidth, 0.5f * a.width, 0.92f * a.width);
        if (great)
        {
            a.neckLength *= 0.6f;
            a.neckThickness *= 1.5f;
            a.jawLength = a.headLength * size.Range(0.8f, 1.05f);
        }
    }
    a.headWidth = std::clamp(a.headWidth, 0.5f * a.headLength, 0.95f * a.headLength);
    a.headDepth = std::clamp(a.headDepth, 0.45f * a.headLength, 0.85f * a.headLength);
    // Its colours and its outline (CreatureSkin)
    {
        SeededRandom paint(AnatomyStream(seed) ^ 0x2545F4914F6CDD1Dull);
        const ColourFamily chosen = CreatureSeed::Family(seed);
        a.family = chosen < ColourFamily::Count ? chosen : static_cast<ColourFamily>(RangeInt(paint, 0, static_cast<int>(ColourFamily::Count) - 1));
        const Family& family = kFamilies[static_cast<size_t>(a.family)];
        // Each one a little off its family's
        const auto vary = [&](const glm::vec3& colour, float by)
        { return glm::clamp(colour * glm::vec3(paint.Range(1.0f - by, 1.0f + by), paint.Range(1.0f - by, 1.0f + by), paint.Range(1.0f - by, 1.0f + by)), glm::vec3(0.01f), glm::vec3(0.95f)); };
        a.skin = vary(family.skin, 0.1f);
        a.underside = vary(family.under, 0.08f);
        a.markings = vary(family.markings, 0.12f);
        a.accent = vary(family.accent, 0.1f);
        a.eyeGlow = family.eye * paint.Range(0.85f, 1.1f);
        a.roughness = paint.Range(family.roughLow, family.roughHigh);
        a.pattern = family.patterns[paint.Unit() < 0.62f ? 0 : 1];
        a.patternScale = paint.Range(0.75f, 1.35f);
        a.patternContrast = paint.Range(0.75f, 1.0f);
        if (paint.Unit() < family.glowChance)
        {
            a.glow = family.glow * paint.Range(0.8f, 1.15f);
            a.photophores = RangeInt(paint, 6, 18);
        }
        // Its outline
        if (a.person)
        {
            // Skin, more than a hide: pale, sallow, bruised, raw, dead or dark
            constexpr std::array<glm::vec3, 7> kSkinTones{glm::vec3{0.6f, 0.47f, 0.4f}, glm::vec3{0.55f, 0.46f, 0.29f}, glm::vec3{0.36f, 0.27f, 0.35f}, glm::vec3{0.47f, 0.17f, 0.14f},
                                                          glm::vec3{0.4f, 0.46f, 0.41f}, glm::vec3{0.13f, 0.085f, 0.07f}, glm::vec3{0.68f, 0.62f, 0.56f}};
            const glm::vec3 tone = kSkinTones[static_cast<size_t>(RangeInt(paint, 0, static_cast<int>(kSkinTones.size()) - 1))];
            const float light = std::max({tone.x, tone.y, tone.z});
            a.skin = glm::mix(vary(tone, 0.08f), a.skin, 0.45f);
            a.underside = glm::mix(vary(tone * 1.08f, 0.06f), a.underside, 0.38f);
            a.markings = glm::mix(tone * glm::vec3(0.55f, 0.36f, 0.4f), a.markings, 0.25f + 0.2f * (1.0f - light));
            a.pattern = paint.Unit() < 0.5f ? SkinPattern::Veined : SkinPattern::Mottled;
            a.patternContrast *= 0.6f;
            a.roughness = paint.Range(0.5f, 0.72f);
        }
        const float horns = paint.Unit();
        a.horns = horns < 0.2f ? 2 : horns < 0.32f ? 4 : 0;
        a.hornLength = a.horns > 0 ? paint.Range(0.35f, 1.0f) : 0.0f;
        a.crest = !crawler && a.plan != BodyPlan::Biped && paint.Unit() < 0.28f ? paint.Range(0.18f, 0.75f) : 0.0f;
    }

    // The build's own marks
    if (a.build == BodyBuild::Gaunt)
    {
        a.ribs = std::max(a.ribs, 0.85f);
    }
    else if (a.build == BodyBuild::Heavy)
    {
        a.ribs = std::min(a.ribs, 0.2f);
    }
    else if (a.build == BodyBuild::Long)
    {
        a.tailLength *= 1.5f;
    }
    // A tail as long as its body, or none: no stub of one
    a.tailLength = a.tailLength < 0.4f * a.length ? 0.0f : std::max(a.tailLength, 0.9f * a.length);
    // Standing up on its back legs, like a person
    {
        const uint32_t h = (a.seed & ~CreatureSeed::kVariantBits) * 3266489917u + 0x165667B1u;
        const float luck = static_cast<float>((h ^ (h >> 13)) & 0xFFFFu) / 65535.0f;
        const float how = static_cast<float>((h >> 16) & 0xFFFu) / 4095.0f;
        if (a.plan == BodyPlan::Crawler && luck < 0.3f)
        {
            a.uprightLean = 1.2f + 0.2f * how;
        }
        else if (a.plan == BodyPlan::Biped)
        {
            a.uprightLean = a.person ? 1.24f + 0.2f * how : 0.25f + 0.25f * how;
        }
    }
    // More to its outline
    {
        SeededRandom more(AnatomyStream(seed) ^ 0xD6E8FEB86659FD93ull);
        if (a.tailLength > 0.3f)
        {
            const float end = more.Unit();
            a.tailEnd = end < 0.24f ? TailEnd::Plain : end < 0.33f ? TailEnd::Fan : end < 0.45f ? TailEnd::Spikes : TailEnd::Plain;
        }
        const float mouth = more.Unit();
        if (mouth < 0.14f && a.headShape != HeadShape::Maw)
        {
            a.tusks = 2;
            a.tuskLength = more.Range(0.35f, 0.9f);
        }
        if (more.Unit() < 0.14f)
        {
            (void)more.Range(0.8f, 2.2f);
        }
        if (a.crest <= 0.0f && more.Unit() < 0.24f && !a.person)
        {
            a.quills = RangeInt(more, 10, 18);
            a.quillLength = more.Range(0.25f, 0.85f);
        }
        a.spurs = more.Unit() < 0.2f;
        if (a.crest <= 0.0f && a.quills == 0 && !crawler && !a.person && more.Unit() < 0.24f)
        {
            a.fins = RangeInt(more, 2, 4);
            a.finHeight = more.Range(0.25f, 0.8f);
        }
        if (a.build != BodyBuild::Gaunt && !crawler && more.Unit() < 0.12f)
        {
            a.belly = more.Range(0.4f, 1.0f);
        }
    }
    // What is wrong with some of them
    {
        SeededRandom wrong(AnatomyStream(seed) ^ 0xB5297A4D3F84D5B5ull);
        const float luck = wrong.Unit();
        const float kind = wrong.Unit();
        const bool shelled = a.build == BodyBuild::Shelled;
        if (luck < 0.42f)
        {
            const float of = kind < 0.3f ? 0.3f + kind / 0.3f * 0.7f : kind;
            a.deformity = of < 0.58f && !manyLegged ? Deformity::ManyArms : of < 0.76f && !shelled ? Deformity::Swollen : Deformity::None;
        }
        switch (a.deformity)
        {
        case Deformity::ManyArms:
        {
            const int rows = RangeInt(wrong, 2, a.person || crawler ? 3 : 4);
            const float size = wrong.Range(0.16f, 0.27f) * s;
            for (int k = 0; k < rows; ++k)
            {
                LegPair arm;
                arm.arm = true;
                arm.held = true;
                const float down = static_cast<float>(k + 1) / static_cast<float>(rows + 1);
                arm.along = a.person ? 0.12f + 0.4f * down : 0.06f + 0.52f * down;
                arm.hipSpread = a.width * (a.person ? 0.4f : 0.34f);
                arm.footSpread = arm.hipSpread + 0.03f * s;
                const float length = std::min(size * wrong.Range(0.8f, 1.2f), a.hipHeight * 0.6f);
                arm.upper = length;
                arm.lower = length * wrong.Range(0.95f, 1.2f);
                arm.foot = length * 0.4f;
                arm.thickness = std::max(length * 0.13f, 0.018f * s);
                a.legs.push_back(arm);
            }
            break;
        }
        case Deformity::Swollen:
            a.belly = 1.0f;
            a.plates = 0;
            a.ribs = std::min(a.ribs, 0.3f);
            a.pattern = SkinPattern::Veined;
            a.growths = 0.0f;
            break;
        default:
            break;
        }
    }
    return a;
}
CreatureAnatomy::RestPose CreatureAnatomy::Rest() const
{
    RestPose pose;
    const float shoulderY = hipHeight + depth * 0.5f + hunch;
    const float rumpY = hipHeight + depth * 0.5f;
    pose.shoulders = {0.0f, shoulderY, -length * 0.5f};
    pose.rump = {0.0f, rumpY, length * 0.5f};
    for (int i = 0; i < segments; ++i)
    {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(segments);
        pose.spine.push_back(pose.shoulders + (pose.rump - pose.shoulders) * t);
        pose.spineRadius.push_back(width * 0.5f * (1.0f - taper * t));
    }

    // Neck forward and a little down
    pose.neckBase = pose.shoulders + glm::vec3(0.0f, depth * 0.1f, -0.05f);
    const glm::vec3 neckDirection = glm::normalize(person                      ? glm::vec3(0.0f, 0.85f, -0.7f)
                                                   : plan == BodyPlan::Biped     ? glm::vec3(0.0f, 0.35f, -1.0f)
                                                   : plan == BodyPlan::Crawler ? glm::vec3(0.0f, 0.08f, -1.0f)
                                                                               : glm::vec3(0.0f, -0.15f, -1.0f));
    pose.head = pose.neckBase + neckDirection * neckLength + glm::vec3(0.0f, 0.0f, -headLength * 0.5f);
    pose.jaw = pose.head + glm::vec3(0.0f, -headDepth * 0.3f, -headLength * 0.1f);
    // The eyes are sockets in the face of the skull
    for (int k = 0; k < eyes / 2; ++k)
    {
        const float row = static_cast<float>(k);
        for (const float side : {-1.0f, 1.0f})
        {
            pose.eyes.push_back(pose.head + glm::vec3(side * headWidth * (0.21f + 0.07f * row),
                                                      headDepth * (0.1f + 0.14f * row),
                                                      -headLength * (0.3f - 0.17f * row)));
        }
    }

    for (const LegPair& pair : legs)
    {
        const float z = -length * 0.5f + length * pair.along;
        const float y = HipY(pair.along);
        for (const float side : {-1.0f, 1.0f})
        {
            Leg leg;
            leg.hip = {side * pair.hipSpread, y, z};
            leg.foot = {side * pair.footSpread, 0.0f, z + pair.footForward};
            if (pair.held)
            {
                leg.foot = leg.hip + HeldAt(pair, side) - glm::vec3(0.0f, pair.thickness, 0.0f);
            }
            leg.pair = &pair;
            leg.side = side;
            pose.legs.push_back(leg);
        }
    }

    pose.tailBase = pose.rump;
    pose.tailDirection = glm::normalize(plan == BodyPlan::Biped ? glm::vec3(0.0f, 0.05f, 1.0f)
                                                                : glm::vec3(0.0f, -0.06f, 1.0f));
    return pose;
}

glm::vec3 CreatureAnatomy::HeldAt(const LegPair& pair, float side)
{
    const float span = pair.upper + pair.lower;
    return pair.blade ? glm::vec3(side * span * 0.06f, -span * 0.04f, -span * 0.42f) : glm::vec3(side * span * 0.02f, -span * 0.3f, -span * 0.46f);
}

float CreatureAnatomy::HipY(float along) const
{
    return hipHeight + depth * 0.15f + hunch * (1.0f - along);
}

float CreatureAnatomy::TopHeight() const
{
    const RestPose pose = Rest();
    const float back = pose.shoulders.y + depth * 0.5f + (spines > 0 ? spineLength * 0.7f : 0.0f);
    return std::max(back, pose.head.y + headDepth * 0.5f);
}

float CreatureAnatomy::OverallLength() const
{
    return length + neckLength + headLength + tailLength;
}

std::string CreatureAnatomy::Describe() const
{
    char line[480];
    std::snprintf(line, sizeof(line),
                  "%s %s, %s, %.1f m long overall, %.2f m tall, %d eyes, %s%s%s%s; %s, %s%s%s",
                  BodyBuildName(build), person ? "upright person" : plan == BodyPlan::Hexapod && std::count_if(legs.begin(), legs.end(), [](const LegPair& pair) { return !pair.held; }) > 3 ? "many-legged" : BodyPlanName(plan), HeadShapeName(headShape), OverallLength(), TopHeight(), eyes,
                  tailLength > 0.05f ? "a tail" : "no tail", plates > 0 ? ", plated" : "",
                  spines > 0 ? ", spined" : "", growths > 0.0f ? ", covered in growths" : "", ColourFamilyName(family), SkinPatternName(pattern),
                  horns > 0 ? ", horned" : "", crest > 0.0f ? ", a sail" : "");
    std::string text = line;
    if (tailEnd != TailEnd::Plain)
    {
        text += std::string(", its tail ending in ") + (tailEnd == TailEnd::Fan ? "a fan" : "spikes");
    }
    for (const LegPair& pair : legs)
    {
        if (deformity == Deformity::ManyArms && pair.held && pair.along > 0.05f)
        {
            continue;
        }
        text += !pair.held ? "" : pair.blade ? ", scythes for arms" : pair.upper > hipHeight * 0.3f ? ", long arms" : ", small arms";
    }
    text += deformity == Deformity::None ? "" : std::string(", ") + DeformityName(deformity);
    text += tusks > 0 ? ", tusks" : "";
    text += quills > 0 ? ", a mane of quills" : "";
    text += spurs ? ", spurred" : "";
    text += fins > 0 ? ", finned" : "";
    text += belly > 0.0f ? ", pot-bellied" : "";
    if (plan == BodyPlan::Crawler && uprightLean > 0.0f)
    {
        text += ", stands up like a person";
    }
    return text;
}

CreatureCapabilities CreatureCapabilities::From(const CreatureAnatomy& a)
{
    CreatureCapabilities c;
    const CreatureAnatomy::RestPose pose = a.Rest();

    // Bulk: the body as an ellipsoid, a quarter again for legs, head and tail
    const float body = glm::pi<float>() / 6.0f * a.length * a.width * a.depth;
    const float limbs = a.plan == BodyPlan::Crawler ? 2.4f : 1.25f;
    c.mass = body * limbs * 950.0f + static_cast<float>(a.plates) * 8.0f;
    // A lot of it
    c.health = std::clamp(300.0f + c.mass * 10.5f, 380.0f, 5000.0f);
    c.armour = std::min(static_cast<float>(a.plates) * 0.05f, 0.3f);

    // Speed from its legs, and a little less for the weight they carry
    float legLength = 0.0f;
    float walkedOn = 0.0f;
    for (const LegPair& leg : a.legs)
    {
        if (!leg.held)
        {
            legLength += leg.upper + leg.lower;
            walkedOn += 1.0f;
        }
    }
    legLength /= std::max(walkedOn, 1.0f);
    // A many-legged one a runner
    const float planPace = a.plan == BodyPlan::Biped ? 1.08f : (a.plan == BodyPlan::Hexapod ? (walkedOn > 3.5f ? 1.2f : 0.95f) : 1.0f);
    c.runSpeed = std::clamp((3.0f + 2.8f * legLength) * planPace * (1.05f - c.mass / 2500.0f), 3.6f, 6.8f);
    c.walkSpeed = c.runSpeed * 0.32f;

    // Senses: more eyes, and bigger, see a little further
    c.sight = (a.eyes == 2 ? 1.0f : (a.eyes == 4 ? 1.1f : 1.18f)) * (0.9f + std::min(a.eyeSize / 0.05f, 1.0f) * 0.2f);
    c.hearing = 1.0f + 0.25f * a.frills;

    c.strikeDamage = std::clamp(8.0f + c.mass * 0.075f + a.jawLength * 18.0f, 10.0f, 60.0f);
    c.strikeReach = std::clamp(1.3f + a.neckLength + a.headLength * 0.8f + (a.plan == BodyPlan::Biped ? 0.2f : 0.0f) +
                                   (a.plan == BodyPlan::Crawler ? 0.35f : 0.0f),
                               1.8f, 3.0f);

    const float height = a.TopHeight();
    float footSpan = a.width;
    for (const LegPair& leg : a.legs)
    {
        footSpan = std::max(footSpan, leg.footSpread * 2.0f);
    }
    if (height < 1.0f && a.width < 0.5f && footSpan < 1.0f)
    {
        c.size = SizeClass::Small;
    }
    else if (height > 1.55f || a.width > 0.75f || footSpan > 1.8f || a.OverallLength() > 3.6f)
    {
        c.size = SizeClass::Large;
    }
    else
    {
        c.size = SizeClass::Medium;
    }
    c.fitsVents = c.size == SizeClass::Small || (c.size == SizeClass::Medium && height < 1.35f);
    // Up walls on four legs or more, never on two
    c.climbs = a.plan != BodyPlan::Biped && c.mass < (a.plan == BodyPlan::Hexapod ? 260.0f : 100.0f);
    // Some take to water, some will not go into it
    {
        const uint32_t h = (a.seed & ~CreatureSeed::kVariantBits) * 2246822519u + 0x27D4EB2Fu;
        const float luck = static_cast<float>((h ^ (h >> 15)) & 0xFFFFu) / 65535.0f;
        const float share = a.plan == BodyPlan::Quadruped ? 0.6f : a.plan == BodyPlan::Hexapod ? 0.5f : a.plan == BodyPlan::Biped ? 0.35f : 0.25f;
        c.swims = luck < share;
    }
    c.stooped = std::min(height, a.hipHeight * 0.6f + a.depth * 0.65f + 0.15f * a.hunch + a.headDepth * 0.5f);
    // Too big for a door, bent down as low as it goes
    c.outdoors = CreatureSeed::Size(a.seed) == CreatureSize::Big || c.stooped > 1.95f || a.width > 1.15f;
    // Anything that climbs gets up nearly three metres
    c.jump = c.climbs ? 2.7f : std::clamp(0.5f + legLength * 0.95f, 0.8f, 1.95f);
    c.verticalReach = std::clamp(height * 0.75f + 0.45f + (a.plan == BodyPlan::Crawler ? 0.35f : 0.0f), 1.2f, 2.8f);

    // The box rounds hit
    const float front = -(pose.head.z - a.headLength * 0.5f);
    const float back = pose.rump.z;
    c.bodyHalfExtents = {std::max(a.width, 0.3f) * 0.5f + 0.05f, height * 0.5f, (front + back) * 0.5f};
    c.bodyCentre = {0.0f, height * 0.5f, (back - front) * 0.5f};
    c.tucked = {a.width + legLength * 0.25f, std::max(a.depth * 1.25f + legLength * 0.2f, height * 0.55f)};

    c.eye = pose.eyes.empty() ? pose.head + glm::vec3(0.0f, a.headDepth * 0.2f, -a.headLength * 0.3f)
                              : pose.eyes.front() * glm::vec3(0.0f, 1.0f, 1.0f);
    return c;
}

bool CreatureCapabilities::FitsThrough(float wide, float tall) const
{
    return !outdoors && size != SizeClass::Large && jump >= 1.1f && tucked.x < wide - 0.1f && tucked.y < tall - 0.1f && bodyHalfExtents.z < 1.5f;
}

std::string CreatureCapabilities::Describe() const
{
    char line[320];
    std::snprintf(line, sizeof(line),
                  "%s, %.0f kg, %.0f health%s, runs %.1f m/s, sight x%.2f, hearing x%.2f, strikes %.0f at %.1f m%s%s%s",
                  SizeClassName(size), mass, health,
                  armour > 0.0f ? (" (plates stop " + std::to_string(static_cast<int>(armour * 100.0f)) + "%)").c_str() : "",
                  runSpeed, sight, hearing, strikeDamage, strikeReach, fitsVents ? ", fits vents" : "",
                  climbs ? ", climbs" : "", outdoors ? ", too big for doors" : swims ? ", swims" : "");
    return line;
}

} // namespace pred
