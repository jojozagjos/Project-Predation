#include "Engine/Core/Paths.h"
#include "Game/Player/Suit.h"
#include "Game/Player/SuitAsset.h"
#include "Game/Player/SuitChoice.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>

using namespace pred;

// The crew suit as exported from Blender (Scripts/Blender/Suit/game.py, its gloves by gloves.py)
namespace
{
SuitAsset LoadSuit()
{
    SuitAsset suit;
    const std::string path = (std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Models" / "Suit" / "suit.psuit").string();
    REQUIRE(suit.Load(path));
    return suit;
}

// Whether a part is worn
bool Worn(const SuitAsset& suit, const SuitPartAsset& part, const std::map<std::string, int>& kinds, bool suited = true)
{
    // The helmet with either
    const bool helmet = part.bone >= 0 && suit.bones[static_cast<size_t>(part.bone)] == "head" && !part.WorkClothes();
    if (part.WorkClothes() == suited && !helmet)
    {
        return false;
    }
    if (part.upgrade.empty())
    {
        return true;
    }
    int tier = 3;
    for (int p = 0; p < SuitChoice::kParts; ++p)
    {
        if (part.upgrade == SuitChoice::PartKey(p))
        {
            const auto kind = kinds.find(part.upgrade);
            tier = kind != kinds.end() ? kind->second : 0;
        }
    }
    return tier >= part.tierMin && tier <= part.tierMax;
}

} // namespace

TEST_CASE("The crew suit reads, every part whole", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    // The body's, and three to every finger and thumb
    REQUIRE(suit.bones.size() == 19 + 30);
    REQUIRE(std::find(suit.bones.begin(), suit.bones.end(), "head") != suit.bones.end());
    REQUIRE(!suit.roles.empty());
    REQUIRE(!suit.parts.empty());
    for (const SuitPartAsset& part : suit.parts)
    {
        INFO(part.name);
        REQUIRE(!part.mesh.vertices.empty());
        REQUIRE(part.mesh.indices.size() % 3 == 0);
        REQUIRE(part.roles.size() == part.mesh.vertices.size());
        REQUIRE(part.bone < static_cast<int>(suit.bones.size()));
        if (part.bone < 0)
        {
            REQUIRE(part.weights.size() == part.mesh.vertices.size());
        }
    }
    // Light enough for a crew of four on screen at once
    const auto triangles = [&](const std::map<std::string, int>& kinds, bool suited)
    {
        size_t sum = 0;
        for (const SuitPartAsset& part : suit.parts)
        {
            sum += Worn(suit, part, kinds, suited) ? part.mesh.indices.size() / 3 : 0;
        }
        return sum;
    };
    for (int kind = 0; kind < SuitChoice::kKinds; ++kind)
    {
        std::map<std::string, int> kinds;
        for (int p = 0; p < SuitChoice::kParts; ++p)
        {
            kinds[SuitChoice::PartKey(p)] = kind;
        }
        INFO("kind " << kind);
        CHECK(triangles(kinds, true) < 45000);
    }
    const size_t clothes = triangles({}, false);
    CHECK(clothes > 1000);
    CHECK(clothes < 30000);
}

TEST_CASE("Every kind of every part the suit locker offers is in the suit", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    for (int p = 0; p < SuitChoice::kParts; ++p)
    {
        const std::string key = SuitChoice::PartKey(p);
        for (int kind = 0; kind < SuitChoice::kKinds; ++kind)
        {
            INFO(key << " kind " << kind << ", " << SuitChoice::KindName(p, kind));
            // Something worn with it and not with the issued kind
            const int other = kind == 0 ? 1 : 0;
            CHECK(std::any_of(suit.parts.begin(), suit.parts.end(), [&](const SuitPartAsset& part)
                              { return part.upgrade == key && Worn(suit, part, {{key, kind}}) != Worn(suit, part, {{key, other}}); }));
        }
    }
}

TEST_CASE("The crew suit has its printed patches: the mark twice, the name, the number", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    int logos = 0;
    int names = 0;
    int numbers = 0;
    for (const SuitPartAsset& part : suit.parts)
    {
        // As it is issued, nothing yet fitted
        if (part.tierMin > 0)
        {
            continue;
        }
        logos += part.print == "logo" ? 1 : 0;
        names += part.print == "name" ? 1 : 0;
        numbers += part.print == "number" ? 1 : 0;
        if (!part.print.empty())
        {
            // Wider than high, as a patch is, and laid flat across its print
            CHECK(part.printAspect > 0.8f);
            CHECK(part.printAspect < 4.0f);
        }
    }
    CHECK(logos == 2);
    CHECK(names == 1);
    CHECK(numbers == 1);
}

TEST_CASE("A suit's look colours each corner by what it is made of", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    SuitLook look = SuitLook::Issued();
    look.plate = {1.0f, 0.0f, 0.0f};
    const auto shell = std::find(suit.roles.begin(), suit.roles.end(), "HardShell");
    REQUIRE(shell != suit.roles.end());
    const uint8_t role = static_cast<uint8_t>(shell - suit.roles.begin());
    bool found = false;
    for (const SuitPartAsset& part : suit.parts)
    {
        const MeshData mesh = SuitMesh(suit, part, look);
        for (size_t v = 0; v < mesh.vertices.size() && !found; ++v)
        {
            if (part.roles[v] == role && part.print.empty())
            {
                // Red in the lowest byte
                CHECK((mesh.vertices[v].color & 0xffu) == 255u);
                CHECK(((mesh.vertices[v].color >> 8) & 0xffu) == 0u);
                CHECK((mesh.vertices[v].color >> 24) == part.roughness[v]);
                found = true;
            }
        }
    }
    CHECK(found);
}

TEST_CASE("The crew suit's gloves close: every finger bends at its joints into the palm", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    REQUIRE(suit.joints.size() == 30);
    // Where each joint's bone goes with the hand closed so far, the hand itself still
    const auto bent = [&](float closed)
    {
        std::vector<glm::mat4> moved(suit.bones.size(), glm::mat4(1.0f));
        for (const SuitJoint& joint : suit.joints)
        {
            REQUIRE(joint.parent < joint.bone);
            moved[static_cast<size_t>(joint.bone)] = moved[static_cast<size_t>(joint.parent)] * joint.Turned(closed);
        }
        return moved;
    };
    const std::vector<glm::mat4> open = bent(0.0f);
    const std::vector<glm::mat4> fist = bent(1.0f);
    for (const char* name : {"Hand_left", "Hand_right", "HandWork_left", "HandWork_right"})
    {
        INFO(name);
        const auto part = std::find_if(suit.parts.begin(), suit.parts.end(), [&](const SuitPartAsset& p) { return p.name == name; });
        REQUIRE(part != suit.parts.end());
        const auto at = [&](size_t v, const std::vector<glm::mat4>& moved)
        {
            glm::vec3 sum{0.0f};
            for (size_t k = 0; k < 4; ++k)
            {
                sum += glm::vec3(moved[part->weights[v].bone[k]] * glm::vec4(part->mesh.vertices[v].position, 1.0f)) * part->weights[v].weight[k];
            }
            return sum;
        };
        const std::string side = std::string(name).find("left") != std::string::npos ? "left" : "right";
        for (int digit = 0; digit < 5; ++digit)
        {
            INFO("digit " << digit);
            const std::string tip = "digit_" + std::to_string(digit) + "_2_" + side;
            const std::string knuckle = "digit_" + std::to_string(digit) + "_0_" + side;
            const auto joint = std::find_if(suit.joints.begin(), suit.joints.end(), [&](const SuitJoint& j) { return suit.bones[static_cast<size_t>(j.bone)] == knuckle; });
            REQUIRE(joint != suit.joints.end());
            float travel = 0.0f;
            float reachOpen = 0.0f;
            float reachShut = 0.0f;
            for (size_t v = 0; v < part->mesh.vertices.size(); ++v)
            {
                if (part->weights[v].weight[0] < 0.95f || suit.bones[part->weights[v].bone[0]] != tip)
                {
                    continue;
                }
                const glm::vec3 from = at(v, open);
                const glm::vec3 to = at(v, fist);
                travel = std::max(travel, glm::distance(from, to));
                reachOpen = std::max(reachOpen, glm::distance(from, joint->at));
                reachShut = std::max(reachShut, glm::distance(to, joint->at));
            }
            CHECK(travel > 0.04f);
            CHECK(travel < 0.16f);
            CHECK(reachShut < reachOpen);
        }
    }
}

TEST_CASE("The suit is no chore: its air lasts, its tears seal, and only what beats it does harm", "[player][suit]")
{
    const auto run = [](SuitState& suit, const SuitConditions& out, float seconds)
    {
        SuitHarm harm;
        for (float t = 0.0f; t < seconds; t += 0.1f)
        {
            harm = Suit::Step(suit, out, 0.1f);
        }
        return harm;
    };
    // Out where the air cannot be breathed, whole
    SuitConditions airless;
    airless.breathable = false;
    SuitState suit;
    CHECK(run(suit, airless, 3600.0f).perSecond == 0.0f);
    CHECK(suit.air == Catch::Approx(1.0f));

    // Torn by a hard hit
    Suit::Tear(suit, 25.0f);
    CHECK(suit.breach > 0.2f);
    CHECK(run(suit, airless, 8.0f).perSecond == 0.0f);
    CHECK(suit.air < 1.0f);
    CHECK(suit.air > 0.5f);
    run(suit, airless, 6.0f);
    CHECK(suit.breach == 0.0f);
    // Fills again on its own
    run(suit, airless, 30.0f);
    CHECK(suit.air == Catch::Approx(1.0f));

    // Torn badly and again and again
    for (int i = 0; i < 20 && suit.air > 0.0f; ++i)
    {
        Suit::Tear(suit, 80.0f);
        run(suit, airless, 3.0f);
    }
    CHECK(suit.air == 0.0f);
    Suit::Tear(suit, 80.0f);
    CHECK(Suit::Step(suit, airless, 0.1f).perSecond > 0.0f);
    SuitConditions inside = airless;
    inside.sheltered = true;
    CHECK(run(suit, inside, 1.0f).perSecond == 0.0f);
    // Where it can be breathed, a tear is nothing
    SuitState torn;
    Suit::Tear(torn, 100.0f);
    CHECK(run(torn, SuitConditions{}, 60.0f).perSecond == 0.0f);

    // Cold: a blizzard for a minute or so is nothing
    SuitConditions blizzard;
    blizzard.cold = 1.0f;
    SuitState cold;
    CHECK(run(cold, blizzard, 100.0f).perSecond == 0.0f);
    CHECK(run(cold, blizzard, 240.0f).perSecond > 0.0f);
    CHECK(std::string(Suit::Step(cold, blizzard, 0.1f).cause) == "cold");
    // In the water under ice it is a matter of half a minute
    SuitConditions soaked = blizzard;
    soaked.soaked = true;
    SuitState wet;
    CHECK(run(wet, soaked, 20.0f).perSecond == 0.0f);
    CHECK(run(wet, soaked, 20.0f).perSecond > 0.0f);
    SuitConditions shelter;
    shelter.sheltered = true;
    run(cold, shelter, 60.0f);
    CHECK(std::abs(cold.warmth) < 0.01f);

    // Radiation: a storm builds a dose that harms after a while outside
    SuitConditions storm;
    storm.radiation = 1.0f;
    SuitState outside;
    CHECK(run(outside, storm, 60.0f).perSecond == 0.0f);
    CHECK(run(outside, storm, 60.0f).perSecond > 0.0f);
    SuitConditions coveredStorm = storm;
    coveredStorm.sheltered = true;
    SuitState covered;
    CHECK(run(covered, coveredStorm, 600.0f).perSecond == 0.0f);
}

TEST_CASE("What is fitted to a suit makes it better, tier by tier, and never proof", "[player][suit]")
{
    SuitRatings last = SuitRatings::For(0, 0, 0);
    CHECK(last.hits == 1.0f);
    for (int tier = 1; tier <= 3; ++tier)
    {
        const SuitRatings now = SuitRatings::For(tier, tier, tier);
        CHECK(now.cold < last.cold);
        CHECK(now.tears < last.tears);
        CHECK(now.sealing > last.sealing);
        CHECK(now.dose < last.dose);
        CHECK(now.hits < last.hits);
        CHECK(now.hits > 0.7f);
        CHECK(now.cold > 0.2f);
        last = now;
    }
    // Past the last tier, or before the first
    CHECK(SuitRatings::For(9, 9, 9).hits == last.hits);
    CHECK(SuitRatings::For(-1, -1, -1).hits == 1.0f);

    // In work clothes, no suit
    SuitConditions out;
    out.breathable = false;
    out.cold = 1.0f;
    const SuitRatings none = SuitRatings::For(3, 3, 3, false);
    CHECK(none.hits == 1.0f);
    SuitState bare;
    SuitState suited;
    bool hurt = false;
    for (float t = 0.0f; t < 30.0f; t += 0.1f)
    {
        hurt = Suit::Step(bare, out, 0.1f, none).perSecond > 0.0f || hurt;
        CHECK(Suit::Step(suited, out, 0.1f, SuitRatings::For(0, 0, 0)).perSecond == 0.0f);
    }
    CHECK(hurt);
    CHECK(Suit::IsExposure("cold"));
    CHECK_FALSE(Suit::IsExposure("creature"));
    CHECK_FALSE(Suit::IsExposure(nullptr));
}

TEST_CASE("How a suit is made up fits in a number and comes back the same", "[player][suit]")
{
    CHECK(SuitChoice{}.Look().Key() == SuitLook::Issued().Key());
    CHECK(SuitChoice::From(SuitChoice{}.Bits()) == SuitChoice{});
    SuitChoice all;
    all.parts = {2, 1, 2, 1, 2};
    all.paints = {SuitChoice::Paint{63, 15, 31}, SuitChoice::Paint{7, 3, 0}, SuitChoice::Paint{0, 9, 20}};
    all.pattern = 3;
    all.visor = 3;
    CHECK(SuitChoice::From(all.Bits()) == all);
    CHECK(all.Bits() < (1ull << 63)); // The top bit says work clothes
    CHECK(all.Look().Key() != SuitLook::Issued().Key());
    std::map<std::string, int> tiers;
    all.AddTo(tiers);
    CHECK(tiers["helmet"] == 2);
    CHECK(tiers["boots"] == 2);
    // Whatever arrives, something that can be worn
    const SuitChoice wild = SuitChoice::From(~0ull);
    for (const int kind : wild.parts)
    {
        CHECK((kind >= 0 && kind < SuitChoice::kKinds));
    }
    for (const SuitChoice::Paint& paint : wild.paints)
    {
        CHECK((paint.hue < SuitChoice::Paint::kHues && paint.depth < SuitChoice::Paint::kDepths && paint.bright < SuitChoice::Paint::kBrights));
    }
    // A colour off the wheel found again by how it looks
    const SuitChoice::Paint orange{6, 12, 26};
    CHECK(SuitChoice::Paint::Nearest(orange.Shown()) == orange);
}

TEST_CASE("Every choice of suit has something for it and something against it", "[player][suit]")
{
    const auto fair = [](const SuitFit& fit)
    {
        const std::vector<SuitEffect> effects = EffectsOf(fit);
        const bool good = std::any_of(effects.begin(), effects.end(), [](const SuitEffect& effect) { return effect.Good(); });
        const bool bad = std::any_of(effects.begin(), effects.end(), [](const SuitEffect& effect) { return !effect.Good(); });
        return good && bad;
    };
    // As it comes, neither
    CHECK(EffectsOf(SuitChoice{}.Fit()).empty());
    for (int part = 0; part < SuitChoice::kParts; ++part)
    {
        CHECK(EffectsOf(SuitChoice::PartFit(part, 0)).empty());
        for (int kind = 1; kind < SuitChoice::kKinds; ++kind)
        {
            INFO(SuitChoice::PartName(part) << " " << SuitChoice::KindName(part, kind));
            CHECK(fair(SuitChoice::PartFit(part, kind)));
        }
    }
    for (int pattern = 1; pattern < SuitChoice::kPatterns; ++pattern)
    {
        INFO(SuitChoice::PatternName(pattern));
        SuitChoice suit;
        suit.pattern = pattern;
        CHECK(EffectsOf(suit.Fit()).empty()); // Looks and nothing else
    }
    for (const int visor : {0, 2, 3})
    {
        INFO(SuitChoice::VisorName(visor));
        CHECK(fair(SuitChoice::VisorFit(visor)));
    }
    // Paint is looks only
    SuitChoice pale;
    pale.paints[SuitChoice::Cloth] = {0, 0, 31};
    SuitChoice dark;
    dark.paints[SuitChoice::Cloth] = {0, 0, 0};
    CHECK(EffectsOf(pale.Fit()).empty());
    CHECK(EffectsOf(dark.Fit()).empty());
    // Said as the locker says it
    CHECK(EffectsOf(SuitChoice::PartFit(4, 1)).front().Text() == "Footstep noise -25%");
}

TEST_CASE("How a suit is made up goes into how well it stands up to things", "[player][suit]")
{
    SuitChoice vest;
    vest.parts = {1, 2, 2, 2, 2};
    const SuitRatings plain = SuitRatings::For(1, 1, 1, true);
    const SuitRatings made = SuitRatings::For(1, 1, 1, true, vest.Fit());
    CHECK(made.hits < plain.hits);
    CHECK(made.tears < plain.tears);
    CHECK(made.air > plain.air);
    // Not so much that it is another tier's worth over and over
    CHECK(made.hits > plain.hits * 0.5f);
}
