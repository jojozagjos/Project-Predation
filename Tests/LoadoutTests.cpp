#include "Game/Items/ItemDatabase.h"
#include "Game/Items/Loadout.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>

using namespace pred;

namespace
{
ItemDatabase LoadItems()
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json"));
    return items;
}

} // namespace

TEST_CASE("The locker issues the kit and not what is only ever found", "[loadout]")
{
    const ItemDatabase items = LoadItems();
    for (const char* issued : {"sidearm", "carbine", "medkit", "battery", "flare", "site_map", "objective_tracker"})
    {
        INFO(issued);
        REQUIRE(items.Find(issued) != nullptr);
        CHECK(items.Find(issued)->loadoutMax > 0);
        CHECK_FALSE(items.Find(issued)->blurb.empty());
    }
    for (const char* found : {"data_drive", "keycard", "sample_container"})
    {
        INFO(found);
        REQUIRE(items.Find(found) != nullptr);
        CHECK(items.Find(found)->loadoutMax == 0);
    }
}

TEST_CASE("The test map's loadout has every item there is", "[loadout]")
{
    const ItemDatabase items = LoadItems();
    constexpr Loadouts::Source kAll = Loadouts::Source::Everything;
    size_t there = 0;
    for (const ItemDefinition& item : items.All())
    {
        there += item.id != kInvalidItem ? 1 : 0;
    }
    CHECK(Loadouts::Issued(items, kAll).size() == there);
}

TEST_CASE("A kit is remembered as text and read back", "[loadout]")
{
    const ItemDatabase items = LoadItems();
    const Loadout kit{{items.IdOf("carbine"), 1}, {items.IdOf("flare"), 3}};
    const std::string text = Loadouts::ToText(items, kit);
    CHECK(text == "carbine:1,flare:3");
    const Loadout back = Loadouts::FromText(items, text + ",nonsense:2,:,medkit");
    REQUIRE(back.size() == 2);
    CHECK(back[0].item == kit[0].item);
    CHECK(back[1].count == 3);
    CHECK(Loadouts::FromText(items, "").empty());
}
