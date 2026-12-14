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

// The crew suit as exported from Blender (Scripts/Blender/Suit/game.py): read as the game reads it, and checked for what the body
// relies on -- bones it can find, corners that point at real vertices, the patches it prints on, and a weight it can draw.
namespace
{

SuitAsset LoadSuit()
{
    SuitAsset suit;
    const std::string path = (std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Models" / "Suit" / "suit.psuit").string();
    REQUIRE(suit.Load(path));
    return suit;
}

// Whether a part is worn: with the suit as made up and fitted (every upgrade as far as it goes, the issued kind of each part unless
// said), or in the work clothes.
bool Worn(const SuitPartAsset& part, const std::map<std::string, int>& kinds, bool suited = true)
{
    if ((part.atlas == 3) == suited)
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
    REQUIRE(suit.bones.size() == 19);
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
    // Light enough for a crew of four on screen at once, whatever is worn (every upgrade on included).
    const auto triangles = [&](const std::map<std::string, int>& kinds, bool suited)
    {
        size_t sum = 0;
        for (const SuitPartAsset& part : suit.parts)
        {
            sum += Worn(part, kinds, suited) ? part.mesh.indices.size() / 3 : 0;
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
            // (Something worn with it and not with the issued kind, or the other way about: choosing it changes what is worn.)
            const int other = kind == 0 ? 1 : 0;
            CHECK(std::any_of(suit.parts.begin(), suit.parts.end(), [&](const SuitPartAsset& part)
                              { return part.upgrade == key && Worn(part, {{key, kind}}) != Worn(part, {{key, other}}); }));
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
        if (!Worn(part, {}))
        {
            continue;
        }
        logos += part.print == "logo" ? 1 : 0;
        names += part.print == "name" ? 1 : 0;
        numbers += part.print == "number" ? 1 : 0;
        if (!part.print.empty())
        {
            // Wider than high, as a patch is, and laid flat across its print.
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
                // Red in the lowest byte; its roughness in the alpha.
                CHECK((mesh.vertices[v].color & 0xffu) == 255u);
                CHECK(((mesh.vertices[v].color >> 8) & 0xffu) == 0u);
                CHECK((mesh.vertices[v].color >> 24) == part.roughness[v]);
                found = true;
            }
        }
    }
    CHECK(found);
}

TEST_CASE("The crew suit's gloves close: both hands have a grip", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    bool left = false;
    bool right = false;
    float furthest = 0.0f;
    for (const SuitPartAsset& part : suit.parts)
    {
        if (part.gripMove.empty())
        {
            continue;
        }
        REQUIRE(part.gripMove.size() == part.mesh.vertices.size());
        REQUIRE(part.gripTurn.size() == part.mesh.vertices.size());
        for (size_t v = 0; v < part.hand.size(); ++v)
        {
            left = left || part.hand[v] == 1;
            right = right || part.hand[v] == 2;
            if (part.hand[v] != 0)
            {
                furthest = std::max(furthest, glm::length(part.gripMove[v]));
            }
        }
    }
    CHECK(left);
    CHECK(right);
    // A fingertip travels several centimetres as the hand closes, and nothing anywhere near a metre.
    CHECK(furthest > 0.03f);
    CHECK(furthest < 0.15f);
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
    // Out where the air cannot be breathed, whole: the air never runs out, and nothing hurts, however long.
    SuitConditions airless;
    airless.breathable = false;
    SuitState suit;
    CHECK(run(suit, airless, 3600.0f).perSecond == 0.0f);
    CHECK(suit.air == Catch::Approx(1.0f));

    // Torn by a hard hit: it leaks a while and seals itself, still with air to spare.
    Suit::Tear(suit, 25.0f);
    CHECK(suit.breach > 0.2f);
    CHECK(run(suit, airless, 8.0f).perSecond == 0.0f);
    CHECK(suit.air < 1.0f);
    CHECK(suit.air > 0.5f);
    run(suit, airless, 6.0f);
    CHECK(suit.breach == 0.0f);
    // And fills again on its own.
    run(suit, airless, 30.0f);
    CHECK(suit.air == Catch::Approx(1.0f));

    // Torn badly and again and again: out of air, and that harms -- but not under cover, where it is pressurised.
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
    // Where it can be breathed, a tear is nothing.
    SuitState torn;
    Suit::Tear(torn, 100.0f);
    CHECK(run(torn, SuitConditions{}, 60.0f).perSecond == 0.0f);

    // Cold: a blizzard for a minute or so is nothing; stood in it for minutes, it bites; under cover it passes.
    SuitConditions blizzard;
    blizzard.cold = 1.0f;
    SuitState cold;
    CHECK(run(cold, blizzard, 100.0f).perSecond == 0.0f);
    CHECK(run(cold, blizzard, 240.0f).perSecond > 0.0f);
    CHECK(std::string(Suit::Step(cold, blizzard, 0.1f).cause) == "cold");
    SuitConditions shelter;
    shelter.sheltered = true;
    run(cold, shelter, 60.0f);
    CHECK(std::abs(cold.warmth) < 0.01f);

    // Radiation: a storm builds a dose that harms after a while outside, and barely under cover.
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
        CHECK(now.chill < last.chill);
        CHECK(now.tears < last.tears);
        CHECK(now.sealing > last.sealing);
        CHECK(now.dose < last.dose);
        CHECK(now.hits < last.hits);
        CHECK(now.hits > 0.7f);
        CHECK(now.chill > 0.2f);
        last = now;
    }
    // Past the last tier, or before the first: the nearest there is.
    CHECK(SuitRatings::For(9, 9, 9).hits == last.hits);
    CHECK(SuitRatings::For(-1, -1, -1).hits == 1.0f);

    // In work clothes, no suit: out of breath in half a minute where the air cannot be breathed, and frozen long before a suit is.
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
    // The company's issue is what a suit not changed is.
    CHECK(SuitChoice{}.Look().Key() == SuitLook::Issued().Key());
    CHECK(SuitChoice::From(SuitChoice{}.Bits()) == SuitChoice{});
    SuitChoice all;
    all.parts = {2, 1, 2, 1, 2};
    all.primary = 11;
    all.secondary = 7;
    all.trim = 4;
    all.pattern = 3;
    all.visor = 3;
    CHECK(SuitChoice::From(all.Bits()) == all);
    CHECK(all.Bits() < (1u << 26)); // (the top bit says work clothes: WorldEventKind::Suits)
    CHECK(all.Look().Key() != SuitLook::Issued().Key());
    std::map<std::string, int> tiers;
    all.AddTo(tiers);
    CHECK(tiers["helmet"] == 2);
    CHECK(tiers["boots"] == 2);
    // Whatever arrives, something that can be worn.
    const SuitChoice wild = SuitChoice::From(0xFFFFFFFFu);
    for (const int kind : wild.parts)
    {
        CHECK((kind >= 0 && kind < SuitChoice::kKinds));
    }
    CHECK(wild.primary < SuitChoice::kColours);
}
