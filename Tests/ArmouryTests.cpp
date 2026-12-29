#include "Game/Campaign/Armoury.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>

using namespace pred;

namespace
{
const std::filesystem::path kData = std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data";

ArmouryRules LoadRules()
{
    ArmouryRules rules;
    REQUIRE(rules.LoadFromFile(kData / "armoury.json"));
    return rules;
}

int GoodIndex(const ArmouryRules& rules, const std::string& key)
{
    for (size_t g = 0; g < rules.Goods().size(); ++g)
    {
        if (rules.Goods()[g].key == key)
        {
            return static_cast<int>(g);
        }
    }
    return -1;
}

} // namespace

TEST_CASE("The armoury's data names real things: items, weapons' rounds, parts, resources", "[armoury]")
{
    const ArmouryRules rules = LoadRules();
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(kData / "items.json"));
    const auto real = [&](const std::string& key)
    { return key.rfind("ammo:", 0) == 0 ? items.Find(key.substr(5)) != nullptr : items.Find(key) != nullptr && items.Find(key)->loadoutMax > 0; };
    CHECK(!rules.Starting().empty());
    for (const auto& [key, count] : rules.Starting())
    {
        INFO(key);
        CHECK(real(key));
        CHECK(count > 0);
    }
    for (const ArmouryRules::Good& good : rules.Goods())
    {
        INFO(good.key);
        CHECK((good.key.rfind("part:", 0) == 0 ? rules.FindPart(good.key.substr(5)) != nullptr : real(good.key)));
        CHECK(good.group != "other");
    }
    for (const ArmouryRules::Part& part : rules.Parts())
    {
        INFO(part.key);
        CHECK(items.Find(part.key) != nullptr);
    }
    // Every part an upgrade can need is sold somewhere
    for (const ArmouryRules::Part& part : rules.Parts())
    {
        CHECK(std::any_of(rules.Goods().begin(), rules.Goods().end(), [&](const ArmouryRules::Good& good) { return good.key == "part:" + part.key; }));
    }
    for (const ArmouryRules::Upgrade& upgrade : rules.Upgrades())
    {
        for (const ArmouryRules::Tier& tier : upgrade.tiers)
        {
            INFO(upgrade.key);
            CHECK(tier.cost > 0);
            CHECK((tier.part.empty() || rules.FindPart(tier.part) != nullptr));
            for (const auto& [key, count] : tier.cargo)
            {
                CHECK(items.Find(key) != nullptr);
            }
        }
    }
    CHECK(rules.FindUpgrade("travel") != nullptr);
    CHECK(rules.FindUpgrade("sensors") != nullptr);
}

TEST_CASE("An outpost's shelf is its own, the same every visit, and always has the basics", "[armoury]")
{
    const ArmouryRules rules = LoadRules();
    const auto a = rules.Shelf("1:2:3");
    const auto b = rules.Shelf("1:2:3");
    REQUIRE(a.size() == b.size());
    for (size_t k = 0; k < a.size(); ++k)
    {
        CHECK(a[k].good == b[k].good);
        CHECK(a[k].price == b[k].price);
    }
    bool differ = false;
    for (int outpost = 0; outpost < 20 && !differ; ++outpost)
    {
        const auto other = rules.Shelf("9:" + std::to_string(outpost) + ":0");
        differ = other.size() != a.size() || other.front().price != a.front().price;
        for (size_t g = 0; g < rules.Goods().size(); ++g)
        {
            if (rules.Goods()[g].always)
            {
                bool there = false;
                for (const ArmouryRules::Offer& offer : other)
                {
                    there = there || offer.good == static_cast<int>(g);
                }
                CHECK(there);
            }
        }
    }
    CHECK(differ);
}

TEST_CASE("Buying at an outpost: credits for a pack into the armoury; not what it does not sell, nor short of credits", "[armoury]")
{
    const ArmouryRules rules = LoadRules();
    CampaignState campaign;
    campaign.credits = 1000;
    const int medkit = GoodIndex(rules, "medkit");
    REQUIRE(medkit >= 0);
    REQUIRE(Armoury::Buy(campaign, rules, "1:2:3", medkit));
    CHECK(campaign.stock["medkit"] == rules.Goods()[static_cast<size_t>(medkit)].pack);
    CHECK(campaign.credits < 1000);
    campaign.credits = 0;
    CHECK_FALSE(Armoury::Buy(campaign, rules, "1:2:3", medkit));
    CHECK_FALSE(Armoury::Buy(campaign, rules, "1:2:3", 999));
}

TEST_CASE("An upgrade is fitted a tier at a time for credits, samples from the hold and a found part", "[armoury]")
{
    const ArmouryRules rules = LoadRules();
    CampaignState campaign;
    campaign.credits = 100000;
    // The drive's first tier
    REQUIRE(Armoury::CannotFit(campaign, rules, "travel").empty());
    REQUIRE(Armoury::Fit(campaign, rules, "travel"));
    CHECK(campaign.Upgrade("travel") == 1);
    // Its second wants helium-3 from the hold
    CHECK_FALSE(Armoury::CannotFit(campaign, rules, "travel").empty());
    campaign.cargo["res_helium3"] = 10;
    REQUIRE(Armoury::Fit(campaign, rules, "travel"));
    CHECK(campaign.cargo["res_helium3"] == 6);
    // Its third only in a ship whose hull takes it (MASTER_PLAN, option C)
    CHECK_FALSE(Armoury::CannotFit(campaign, rules, "travel").empty());
    campaign.ship = "atlas";
    // ...and a drive coil, found on a site
    CHECK(Armoury::CannotFit(campaign, rules, "travel").find("Drive Coil") != std::string::npos);
    CHECK_FALSE(Armoury::Fit(campaign, rules, "travel"));
    campaign.components["drive_coil"] = 1;
    REQUIRE(Armoury::Fit(campaign, rules, "travel"));
    CHECK(campaign.Components("drive_coil") == 0);
    CHECK(campaign.Upgrade("travel") == 3);
    CHECK(campaign.cargo.count("res_helium3") == 0); // All six used
}

TEST_CASE("A weapon out of the armoury is loaded from its rounds, and what is left in it goes back", "[armoury]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(kData / "items.json"));
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(kData / "weapons.json"));
    const ItemId medkit = items.IdOf("medkit");
    const ItemId sidearm = items.IdOf("sidearm");
    const WeaponDefinition* pistol = weapons.Get(weapons.ForItem("sidearm"));
    REQUIRE(pistol != nullptr);

    // The magazine full, five spare
    std::map<std::string, int> stock{{"medkit", 0}, {"sidearm", 0}, {Armoury::AmmoKey("sidearm"), pistol->magazineSize + 5}};
    const Armoury::Load load = Armoury::LoadWeapon(stock, "sidearm", pistol->magazineSize, pistol->reserveOnPickup);
    CHECK(load.rounds == pistol->magazineSize);
    CHECK(load.reserve == 5);
    CHECK(stock[Armoury::AmmoKey("sidearm")] == 0);

    // Three shots fired, then all of it handed back
    Armoury::HandBack(stock, items, {{sidearm, 1}, {medkit, 2}}, {{sidearm, load.rounds - 3 + load.reserve}});
    CHECK(stock["medkit"] == 2);
    CHECK(stock["sidearm"] == 1);
    CHECK(stock[Armoury::AmmoKey("sidearm")] == pistol->magazineSize + 2);
}

TEST_CASE("Something big takes both hands: one at a time; and the belt grows with the webbing, keeping what is on it", "[armoury][inventory]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(kData / "items.json"));
    const ItemId copy = items.IdOf("copy_unit");
    const ItemId fuel = items.IdOf("fuel_can");
    const ItemId medkit = items.IdOf("medkit");
    REQUIRE(items.Get(copy)->twoHanded);
    REQUIRE_FALSE(items.Get(medkit)->twoHanded);
    Inventory inventory(6);
    CHECK(inventory.TwoHandedSlot(items) == Inventory::kNoSlot);
    CHECK(inventory.Add(items, medkit, 1) == 1);
    CHECK(inventory.Add(items, copy, 1) == 1);
    const int big = inventory.TwoHandedSlot(items);
    REQUIRE(big != Inventory::kNoSlot);
    CHECK(inventory.At(big).item == copy);
    // A second big thing
    CHECK_FALSE(inventory.CanAdd(items, fuel, 1));
    CHECK(inventory.Add(items, fuel, 1) == 0);
    CHECK(inventory.CanAdd(items, medkit, 1));
    // Put down, the hands are free for the next
    inventory.RemoveFromSlot(big, 1);
    CHECK(inventory.Add(items, fuel, 1) == 1);
    // Two more slots of webbing
    inventory.Resize(8);
    CHECK(inventory.SlotCount() == 8);
    CHECK(inventory.CountOf(medkit) == 1);
    CHECK(inventory.CountOf(fuel) == 1);
}

TEST_CASE("A wipe costs a share of the credits; the armoury is kept in a save", "[armoury]")
{
    const ArmouryRules rules = LoadRules();
    CHECK(rules.WipeFee(1000) == 150);
    CHECK(rules.WipeFee(1000000) == 150000);
    CHECK(rules.WipeFee(-5) == 0);
    CampaignState campaign;
    campaign.stock = {{"medkit", 3}};
    campaign.stocked = true;
    CampaignState back;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), back));
    CHECK(back.stocked);
    CHECK(back.stock["medkit"] == 3);
    // One saved before there was an armoury
    nlohmann::json old = campaign.ToJson();
    old.erase("stock");
    CampaignState older;
    REQUIRE(CampaignState::FromJson(old, older));
    CHECK_FALSE(older.stocked);
}

TEST_CASE("The shuttle's locker holds eight spaces, keeps a gun as it was put in, and is saved", "[armoury][campaign]")
{
    CampaignState campaign;
    CHECK(Armoury::Stow(campaign, {"battery", 6}, 4) == 6);
    REQUIRE(campaign.shuttleKit.size() == 2);
    CHECK(Armoury::Stow(campaign, {"battery", 2}, 4) == 2);
    CHECK(campaign.shuttleKit.size() == 2);
    CHECK(Armoury::Stow(campaign, {"sidearm", 1, 3, 12, 0}, 1) == 1);
    CHECK(Armoury::Stow(campaign, {"medkit", 9}, 1) == 5);
    CHECK(campaign.shuttleKit.size() == static_cast<size_t>(CampaignState::kShuttleSpaces));
    CHECK(Armoury::Stow(campaign, {"flare", 1}, 5) == 0);
    CampaignState back;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), back));
    CHECK(Armoury::Stowed(back, "medkit") == 5);
    CHECK(Armoury::Stowed(back, "battery") == 8);
    const CampaignState::Kept gun = Armoury::Unstow(back, "sidearm", 1);
    CHECK(gun.rounds == 3);
    CHECK(gun.reserve == 12);
    CHECK(back.shuttleKit.size() == static_cast<size_t>(CampaignState::kShuttleSpaces) - 1);
    CHECK(Armoury::Unstow(back, "sidearm", 1).count == 0);
    CHECK(Armoury::Unstow(back, "battery", 20).count == 4);
}

TEST_CASE("An older save keeps what was paid for: the trackers, the lamp, the shuttle's locker, and samples there are no longer", "[armoury][campaign]")
{
    nlohmann::json old = CampaignState{}.ToJson();
    old["credits"] = 1000;
    old["upgrades"] = {{"tracker", 1}, {"motion", 1}, {"locker", 1}, {"lamp_head", 2}, {"lamp_cell", 1}, {"plating", 2}};
    old["cargo"] = {{"res_ice", 10}, {"res_sulfur", 2}, {"res_iron", 4}};
    old["studied"] = {{"res_ice", 1}, {"res_iron", 1}};
    old["stock"] = {{"air_canister", 3}, {"medkit", 2}};
    CampaignState state;
    REQUIRE(CampaignState::FromJson(old, state));
    CHECK(state.stock["wide_tracker"] == 2);
    CHECK(state.Upgrade("lamp") == 2);
    CHECK(state.Upgrade("shuttle") == 1);
    CHECK(state.Upgrade("plating") == 2);
    for (const char* gone : {"tracker", "motion", "locker", "lamp_head", "lamp_cell"})
    {
        INFO(gone);
        CHECK(state.upgrades.count(gone) == 0);
    }
    CHECK(state.credits == 1000 + 10 * 12 + 2 * 22 + 3 * 80);
    CHECK(state.stock.count("air_canister") == 0);
    CHECK(state.stock["medkit"] == 2);
    CHECK(state.cargo == std::map<std::string, int>{{"res_iron", 4}});
    CHECK(state.studied.count("res_ice") == 0);
    CHECK(state.studied.count("res_iron") == 1);
}

TEST_CASE("A contract pays in kind only with what the crew has a use for", "[armoury][contracts]")
{
    const ArmouryRules rules = LoadRules();
    CampaignState campaign;
    const auto wants = [&](const std::string& thing)
    {
        const std::vector<std::string> all = Armoury::Wants(campaign, rules);
        return std::find(all.begin(), all.end(), thing) != all.end();
    };
    CHECK(wants("part:drive_coil"));
    CHECK(wants("module:lab"));
    campaign.ownedModules["lab"] = 1;
    CHECK_FALSE(wants("module:lab"));
    campaign.components["drive_coil"] = 50;
    CHECK_FALSE(wants("part:drive_coil"));
    campaign.components.clear();
    for (const ArmouryRules::Upgrade& upgrade : rules.Upgrades())
    {
        campaign.upgrades[upgrade.key] = static_cast<int>(upgrade.tiers.size());
    }
    CHECK_FALSE(wants("part:drive_coil"));
}

TEST_CASE("A gun's fitting is bought once, goes on and comes off, and leaves the gun as it was", "[armoury][weapons]")
{
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "weapons.json"));
    REQUIRE_FALSE(weapons.Fittings().empty());
    ArmouryRules rules;
    rules.SetGunThings(weapons);
    REQUIRE_FALSE(rules.GunThings().empty());
    const ArmouryRules::GunThing& first = rules.GunThings().front();
    const std::string gun = first.key.substr(first.key.find(':') + 1);

    CampaignState campaign;
    campaign.credits = first.cost;
    CHECK_FALSE(Armoury::FitGunThing(campaign, rules, 0));
    CHECK_FALSE(Armoury::BuyGunThing(campaign, rules, "", 0));
    REQUIRE(Armoury::BuyGunThing(campaign, rules, "somewhere", 0));
    CHECK(campaign.credits == 0);
    campaign.credits = first.cost;
    CHECK_FALSE(Armoury::BuyGunThing(campaign, rules, "somewhere", 0));
    CHECK(campaign.gunsFitted[gun] == weapons.Fittings().front().key);

    // Kept with the campaign
    CampaignState back;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), back));
    CHECK(back.gunParts == campaign.gunParts);
    CHECK(back.gunsFitted == campaign.gunsFitted);

    const WeaponDefinition plain = *weapons.Find(gun);
    REQUIRE(weapons.Fit(gun, campaign.gunsFitted[gun]));
    CHECK_FALSE(weapons.Fit(gun, campaign.gunsFitted[gun]));
    CHECK(weapons.Find(gun)->noise < 0.5f);
    CHECK(weapons.Find(gun)->damage == plain.damage);
    CHECK(weapons.Find(gun)->unseen > 1.5f);
    CHECK(weapons.Find(gun)->recoilPitch < plain.recoilPitch);
    CHECK_FALSE(weapons.Find(gun)->fittingModel.empty());
    REQUIRE(Armoury::FitGunThing(campaign, rules, 0));
    REQUIRE(weapons.Fit(gun, campaign.gunsFitted[gun]));
    CHECK(weapons.Find(gun)->damage == plain.damage);
    CHECK(weapons.Find(gun)->aimSeconds == plain.aimSeconds);
    CHECK(weapons.Find(gun)->noise == 1.0f);
    CHECK(weapons.Find(gun)->unseen == 1.0f);
    CHECK(weapons.Find(gun)->fittingModel.empty());
    // Nothing goes on what it is not made for
    CHECK_FALSE(weapons.Fit("burner", weapons.Fittings().front().key));
}
