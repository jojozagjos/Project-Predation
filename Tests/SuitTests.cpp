#include "Engine/Core/Paths.h"
#include "Game/Player/SuitAsset.h"

#include <catch2/catch_test_macros.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <filesystem>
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

} // namespace

TEST_CASE("The crew suit reads, every part whole", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    REQUIRE(suit.bones.size() == 19);
    REQUIRE(std::find(suit.bones.begin(), suit.bones.end(), "head") != suit.bones.end());
    REQUIRE(!suit.roles.empty());
    REQUIRE(!suit.parts.empty());
    size_t triangles = 0;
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
        triangles += part.mesh.indices.size() / 3;
    }
    // Light enough for a crew of four on screen at once (every upgrade on included).
    CHECK(triangles < 40000);
}

TEST_CASE("The crew suit has its printed patches: the mark twice, the name, the number", "[assets][suit]")
{
    const SuitAsset suit = LoadSuit();
    int logos = 0;
    int names = 0;
    int numbers = 0;
    for (const SuitPartAsset& part : suit.parts)
    {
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
