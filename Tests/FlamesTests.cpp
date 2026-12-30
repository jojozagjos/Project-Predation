#include "Game/Weapons/WeaponDatabase.h"
#include "Game/World/Flames.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <vector>

using namespace pred;

TEST_CASE("Burning fuel stays where it landed, spreads, and burns out", "[flames]")
{
    Flames flames;
    const glm::vec3 floor{0.0f, 1.0f, 0.0f};
    flames.Light({0.0f, 0.0f, 0.0f}, floor, 7.0f);
    CHECK(flames.Under({0.3f, 0.0f, 0.0f}, 0.15f) != nullptr);
    CHECK(flames.Under({3.0f, 0.0f, 0.0f}, 0.15f) == nullptr);
    // Not from the floor above
    CHECK(flames.Under({0.0f, 3.0f, 0.0f}, 0.15f) == nullptr);

    // Fed where it burns, a second fire further off
    flames.Light({0.2f, 0.0f, 0.0f}, floor, 7.0f);
    CHECK(flames.Patches().size() == 1);
    flames.Light({2.0f, 0.0f, 0.0f}, floor, 7.0f);
    CHECK(flames.Patches().size() == 2);

    for (int i = 0; i < 8 * 60; ++i)
    {
        flames.Update(1.0f / 60.0f);
    }
    CHECK(flames.Patches().empty());
}

TEST_CASE("However long a burner is held, its fire has a limit", "[flames]")
{
    Flames flames;
    std::vector<Sprite> sprites;
    for (int i = 0; i < 1200; ++i)
    {
        const float x = static_cast<float>(i) * 0.7f;
        flames.Puff({x, 1.5f, 0.0f}, {x, 0.0f, 8.0f}, true, {0.0f, 1.0f, 0.0f});
        flames.Light({x, 0.0f, 8.0f}, {0.0f, 1.0f, 0.0f}, 7.0f);
        flames.Update(1.0f / 60.0f);
    }
    flames.Sprites(sprites);
    CHECK(flames.Patches().size() <= Flames::kMostPatches);
    CHECK(sprites.size() < 1500);
    for (const Sprite& sprite : sprites)
    {
        REQUIRE(sprite.at.y > -0.5f);
        REQUIRE(sprite.size > 0.0f);
        REQUIRE(sprite.alpha >= 0.0f);
    }
    flames.Clear();
    sprites.clear();
    flames.Sprites(sprites);
    CHECK(sprites.empty());
}

TEST_CASE("Fire already burning dies down and is never put out at once by more", "[flames]")
{
    Flames flames;
    constexpr float kStep = 1.0f / 60.0f;
    std::vector<Flames::Patch> before;
    for (int i = 0; i < 1500; ++i)
    {
        if (i % 6 == 0)
        {
            flames.Light({static_cast<float>(i / 6) * 0.7f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 7.0f);
        }
        for (const Flames::Patch& was : before)
        {
            const bool still = std::any_of(flames.Patches().begin(), flames.Patches().end(), [&](const Flames::Patch& now) { return now.at == was.at; });
            REQUIRE((still || was.left < 0.05f));
        }
        before = flames.Patches();
        flames.Update(kStep);
    }
}

TEST_CASE("The burner throws flame and no other weapon does", "[flames][weapon]")
{
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "weapons.json"));
    const WeaponDefinition* burner = weapons.Find("flamethrower");
    REQUIRE(burner != nullptr);
    CHECK(burner->flame);
    CHECK(burner->mode == FireMode::Auto);
    for (const char* key : {"sidearm", "carbine", "rifle", "shotgun"})
    {
        REQUIRE(weapons.Find(key) != nullptr);
        CHECK_FALSE(weapons.Find(key)->flame);
    }
}
