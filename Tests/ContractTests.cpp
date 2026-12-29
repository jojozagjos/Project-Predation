#include "Game/Campaign/Armoury.h"
#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/Contracts.h"
#include "Game/Campaign/Difficulty.h"
#include "Game/Campaign/ShipTerminal.h"
#include "Game/Campaign/Travel.h"
#include "Game/Campaign/Universe.h"
#include "Engine/Net/BitStream.h"
#include "Game/Net/Protocol.h"
#include "Game/Player/SuitChoice.h"
#include "Game/World/ShipMap.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <set>

using namespace pred;

namespace
{
const UniverseData& Data()
{
    static UniverseData data = []
    {
        UniverseData loaded;
        std::string error;
        const bool ok = loaded.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "universe.json", &error);
        INFO(error);
        REQUIRE(ok);
        return loaded;
    }();
    return data;
}

Contracts::Rules ShippedRules()
{
    Contracts::Rules rules;
    std::string error;
    const bool ok = rules.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "contracts.json", &error);
    INFO(error);
    REQUIRE(ok);
    return rules;
}

ShipTerminal::Words TestWords()
{
    ShipTerminal::Words words;
    words.area = [](uint64_t, int body, int region) { return "AREA " + std::to_string(body) + "-" + std::to_string(region); };
    words.world = [](uint64_t, int body) { return "WORLD " + std::to_string(body); };
    words.wanted = [](const std::string& kind) { return "Do the " + kind + "."; };
    words.risk = [](uint64_t, int, int) { return 3; };
    words.result = [](const std::string&, bool success) { return std::string(success ? "COMPLETE" : "FAILED"); };
    words.player = [](int id) { return "Crew " + std::to_string(id + 1); };
    return words;
}

} // namespace

TEST_CASE("The set contracts are areas of the home system, each with a mission; every kind has words and a reward", "[contracts]")
{
    const Contracts::Rules rules = ShippedRules();
    REQUIRE(rules.set.size() >= 6);
    Universe universe;
    universe.Reset(7, &Data());
    const StarSystem* home = universe.System(universe.Home());
    REQUIRE(home != nullptr);
    // The home system is the same in every campaign
    Universe other;
    other.Reset(1234, &Data());
    const StarSystem* otherHome = other.System(other.Home());
    REQUIRE(otherHome != nullptr);
    for (const Contracts::Rules::Set& set : rules.set)
    {
        INFO(set.area);
        int found = 0;
        for (const StarSystem* system : {home, otherHome})
        {
            for (const Body& body : system->bodies)
            {
                for (const LandingRegion& region : body.regions)
                {
                    if (region.designation == set.area)
                    {
                        ++found;
                        // Somewhere with work
                        CHECK(region.kind != "hub");
                        CHECK(region.kind != "wreck");
                        CHECK(body.Landable());
                    }
                }
            }
        }
        CHECK(found == 2);
        CHECK(set.reward > 0);
    }
    for (const char* kind : {"download_data", "restore", "survey", "signal"})
    {
        INFO(kind);
        CHECK_FALSE(rules.Wanted(kind).empty());
        CHECK(rules.Reward(kind, 0.0f) > 0);
        // Further out pays more, to the nearest ten
        CHECK(rules.Reward(kind, 20.0f) > rules.Reward(kind, 0.0f));
        CHECK(rules.Reward(kind, 13.0f) % 10 == 0);
        CHECK(rules.Reward(kind, 0.0f, 5) > rules.Reward(kind, 0.0f, 1)); // And the harder it looks
        const std::string note = rules.LeadNote(kind, "SURVEY SITE 02", "LV-789");
        CHECK(note.find("SURVEY SITE 02") != std::string::npos);
        CHECK(note.find("{place}") == std::string::npos);
    }
    CHECK(rules.maxOffered >= 1);
    CHECK(rules.offerEvery[0] <= rules.offerEvery[1]);
}

TEST_CASE("A contract is offered, taken on, and paid once its area's mission is done; the set ones move on", "[contracts]")
{
    CampaignState campaign;
    campaign.credits = 100;
    campaign.clock = 50.0;
    const CampaignState::Contract& first = Contracts::Offer(campaign, 5, 2, 1, "survey", 250, 0);
    const uint32_t id = first.id;
    CHECK(Contracts::Offered(campaign) == 1);
    CHECK(Contracts::OpenAt(campaign, 5, 2, 1) != nullptr);
    CHECK(Contracts::OpenAt(campaign, 5, 2, 0) == nullptr);
    // Taken on once
    CHECK(Contracts::Accept(campaign, id, ShippedRules()));
    CHECK_FALSE(Contracts::Accept(campaign, id, ShippedRules()));
    CHECK_FALSE(Contracts::Accept(campaign, 999, ShippedRules()));
    CHECK(Contracts::Offered(campaign) == 0);
    // Coming back from somewhere else pays nothing
    CHECK(Contracts::Complete(campaign, 5, 2, 0) == nullptr);
    CHECK(campaign.credits == 100);
    // From its area, done
    campaign.clock = 90.0;
    const CampaignState::Contract* done = Contracts::Complete(campaign, 5, 2, 1);
    REQUIRE(done != nullptr);
    CHECK(done->status == CampaignState::Contract::Status::Done);
    CHECK(done->done == 90.0);
    CHECK(campaign.credits == 350);
    CHECK(campaign.setContractsDone == 1);
    // Not paid twice
    CHECK(Contracts::Complete(campaign, 5, 2, 1) == nullptr);
    CHECK(campaign.credits == 350);
    // One only offered is paid too, the work being done
    Contracts::Offer(campaign, 5, 3, 0, "signal", 500, -1);
    const uint32_t taken = Contracts::Offer(campaign, 5, 3, 0, "signal", 600, -1).id;
    REQUIRE(Contracts::Accept(campaign, taken, ShippedRules()));
    CHECK(Contracts::OpenAt(campaign, 5, 3, 0)->id == taken);
    CHECK(Contracts::Complete(campaign, 5, 3, 0)->reward == 600);
    CHECK(campaign.setContractsDone == 1);
}

TEST_CASE("The first set contracts are taken on one at a time; then others beside them; and one can be given up", "[contracts]")
{
    const Contracts::Rules rules = ShippedRules();
    CampaignState campaign;
    const int sets = static_cast<int>(rules.set.size());
    for (int i = 0; i < sets; ++i)
    {
        CHECK_FALSE(Contracts::SetsDone(campaign, rules));
        CHECK(Contracts::AtOnce(campaign, rules) == (i < rules.setAlone ? 1 : rules.takenEarly));
        const uint32_t id = Contracts::Offer(campaign, 5, 1, i, "survey", 100, i).id;
        const uint32_t other = Contracts::Offer(campaign, 5, 2, i, "survey", 100, -1).id;
        REQUIRE(Contracts::Accept(campaign, id, rules));
        // The first few come alone
        CHECK(Contracts::BoardOpen(campaign, rules) == (i >= rules.setAlone));
        if (i < rules.setAlone)
        {
            CHECK_FALSE(Contracts::Accept(campaign, other, rules));
        }
        // A set one is not given up
        CHECK_FALSE(Contracts::GiveUp(campaign, id));
        REQUIRE(Contracts::Complete(campaign, 5, 1, i) != nullptr);
    }
    CHECK(Contracts::SetsDone(campaign, rules));
    REQUIRE(rules.maxTaken > 1);
    CHECK(Contracts::AtOnce(campaign, rules) == rules.maxTaken);
    std::vector<uint32_t> taken;
    for (int i = 0; i < rules.maxTaken; ++i)
    {
        taken.push_back(Contracts::OpenAt(campaign, 5, 2, i)->id);
        REQUIRE(Contracts::Accept(campaign, taken.back(), rules));
    }
    const uint32_t next = Contracts::Offer(campaign, 5, 3, 0, "survey", 100, -1).id;
    CHECK_FALSE(Contracts::Accept(campaign, next, rules));
    CHECK(Contracts::GiveUp(campaign, taken.front()));
    CHECK(Contracts::Taken(campaign) == rules.maxTaken - 1);
    CHECK(Contracts::Accept(campaign, next, rules));
    for (size_t i = 1; i < rules.set.size(); ++i)
    {
        CHECK(rules.set[i].reward > rules.set[i - 1].reward);
    }
}

TEST_CASE("Contracts and the debrief are saved and read back as they were", "[contracts][campaign]")
{
    CampaignState campaign;
    Contracts::Offer(campaign, 77, 4, 2, "download_data", 640, 1);
    REQUIRE(Contracts::Accept(campaign, campaign.contracts.front().id, ShippedRules()));
    Contracts::Offer(campaign, 78, 0, 0, "restore", 820, -1);
    campaign.setContractsDone = 1;
    campaign.nextOfferAt = 1234.5;
    campaign.debrief.any = true;
    campaign.debrief.system = 77;
    campaign.debrief.body = 4;
    campaign.debrief.region = 2;
    campaign.debrief.kind = "survey";
    campaign.debrief.success = true;
    campaign.debrief.crew = 0b1011;
    campaign.debrief.aboard = 0b0011;
    campaign.debrief.paid = 250;
    campaign.debrief.contract = 1;
    campaign.debrief.entries = {3, 4, 9};
    campaign.debrief.time = 600.0;

    CampaignState read;
    std::string error;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), read, &error));
    REQUIRE(read.contracts.size() == 2);
    CHECK(read.contracts[0].system == 77);
    CHECK(read.contracts[0].body == 4);
    CHECK(read.contracts[0].region == 2);
    CHECK(read.contracts[0].kind == "download_data");
    CHECK(read.contracts[0].reward == 640);
    CHECK(read.contracts[0].status == CampaignState::Contract::Status::Accepted);
    CHECK(read.contracts[0].set == 1);
    CHECK(read.contracts[1].status == CampaignState::Contract::Status::Offered);
    CHECK(read.nextContractId == campaign.nextContractId);
    CHECK(read.setContractsDone == 1);
    CHECK(read.nextOfferAt == 1234.5);
    CHECK(read.debrief.any);
    CHECK(read.debrief.kind == "survey");
    CHECK(read.debrief.success);
    CHECK(read.debrief.crew == 0b1011);
    CHECK(read.debrief.aboard == 0b0011);
    CHECK(read.debrief.paid == 250);
    CHECK(read.debrief.entries == std::vector<uint32_t>{3, 4, 9});
    // Nothing of it left over as a key it does not know
    CHECK(read.extra.empty());
}

TEST_CASE("The ship's terminal: its tabs, its rows and its buttons answer clicks where they are drawn", "[contracts][terminal]")
{
    CampaignState campaign;
    campaign.credits = 1500;
    for (int i = 0; i < 12; ++i)
    {
        Contracts::Offer(campaign, 1, i, 0, "survey", 100 + i, -1);
    }
    campaign.AddLog("lead", "1:3:2", "SIGNAL SOURCE 15", "The transmitter was relaying from here.");
    ShipTerminal terminal;
    ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
    ShipTerminal::View view;
    terminal.Draw(canvas, campaign, view, TestWords());
    // The tabs along the top, a page each
    for (int page = 0; page < 7; ++page)
    {
        const ShipTerminal::Press press = terminal.Hit(16 + page * 142 + 68, 64);
        CHECK(press.kind == ShipTerminal::Press::Kind::Page);
        CHECK(press.value == page);
    }
    // The list: a row picked by a click on it
    const ShipTerminal::Press row = terminal.Hit(150, 102 + 2 * 54 + 20);
    CHECK(row.kind == ShipTerminal::Press::Kind::Select);
    CHECK(row.value == 2);
    // The picked one, on offer
    const ShipTerminal::Press take = terminal.Hit(ShipTerminal::kWide - 90, ShipTerminal::kHigh - 44);
    CHECK(take.kind == ShipTerminal::Press::Kind::Accept);
    CHECK(campaign.FindContract(static_cast<uint32_t>(take.value)) != nullptr);
    CHECK(terminal.Hit(5, 5).kind == ShipTerminal::Press::Kind::None);
    // A view past its rows is brought back inside them
    view.selected = 40;
    view.scroll = 40;
    const ShipTerminal::View kept = ShipTerminal{}.Clamped(campaign, view);
    CHECK(kept.selected == 11);
    CHECK(kept.scroll == 12 - ShipTerminal::kRows);
    // The findings page
    view = {ShipTerminal::Page::Leads, 0, 0};
    terminal.Draw(canvas, campaign, view, TestWords());
    CHECK(terminal.Hit(ShipTerminal::kWide - 90, ShipTerminal::kHigh - 44).kind == ShipTerminal::Press::Kind::None);
    // The debrief draws with nothing yet, and with one
    view = {ShipTerminal::Page::Debrief, 0, 0};
    terminal.Draw(canvas, campaign, view, TestWords());
    campaign.debrief.any = true;
    campaign.debrief.crew = 0b11;
    campaign.debrief.aboard = 0b01;
    terminal.Draw(canvas, campaign, view, TestWords());
    CHECK(terminal.Hit(ShipTerminal::kWide - 90, ShipTerminal::kHigh - 44).kind == ShipTerminal::Press::Kind::None);
    // One finished is off the board
    const uint32_t last = campaign.contracts.front().id;
    REQUIRE(Contracts::Accept(campaign, last, ShippedRules()));
    CHECK(ShipTerminal::ContractRows(campaign).front()->id == last);
    REQUIRE(Contracts::Complete(campaign, 1, 0, 0) != nullptr);
    CHECK(ShipTerminal::ContractRows(campaign).size() == 11);
}

TEST_CASE("The terminal's page crosses the wire unchanged", "[contracts][net][protocol]")
{
    WorldEventMessage sent;
    sent.kind = WorldEventKind::Terminal;
    sent.index = 2;
    sent.item = 37;
    sent.rounds = 29;
    BitWriter writer;
    WriteWorldEvent(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    WorldEventMessage received;
    REQUIRE(ReadWorldEvent(reader, received));
    CHECK(received.kind == WorldEventKind::Terminal);
    CHECK(received.index == 2);
    CHECK(received.item == 37);
    CHECK(received.rounds == 29);
}

TEST_CASE("Every kind of landing area has a scan category; all the ship does not go to itself a one-line read", "[contracts][campaign]")
{
    const std::set<std::string> categories{"outpost", "structure", "wreck", "signal", "survey", "anomaly", "station", "drifter", "port"};
    for (const RegionKindDef& kind : Data().regionKinds)
    {
        INFO(kind.id);
        CHECK(categories.count(kind.category) == 1);
        CHECK(kind.read.empty() == (kind.category == "outpost" || kind.category == "port"));
    }
}

TEST_CASE("A place's hazard class rises with the work, the signs there and the place itself", "[contracts][difficulty]")
{
    Difficulty::Inputs easy;
    easy.kind = SitePlan::SiteKind::Survey;
    easy.signs = 0.1f;
    const int calm = Difficulty::Rate(easy);
    CHECK(calm == 1);

    Difficulty::Inputs hard = easy;
    hard.kind = SitePlan::SiteKind::Station;
    hard.charted = false;
    hard.signs = 0.9f;
    hard.weather = 0.9f;
    hard.night = true;
    hard.air = false;
    const int rough = Difficulty::Rate(hard);
    CHECK(rough >= 4);
    CHECK(rough <= Difficulty::kWorst);

    // No contract there
    Difficulty::Inputs idle = hard;
    idle.work = false;
    CHECK(Difficulty::Rate(idle) <= rough);
}

TEST_CASE("What a contract pays is drawn: money by its class, and sometimes a term or something in kind", "[contracts]")
{
    const Contracts::Rules rules = ShippedRules();
    REQUIRE(rules.bonuses.size() >= 3);
    uint64_t state = 99;
    const auto dice = [&state]
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<float>((state >> 33) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    };
    const std::vector<std::string> wants{"part:servo_pack", "module:lab"};
    int terms = 0;
    int things = 0;
    for (int i = 0; i < 400; ++i)
    {
        const Contracts::Terms drawn = Contracts::Draw(rules, dice, "restore", 30.0f, 4, wants);
        CHECK(drawn.reward > 0);
        CHECK(drawn.stands >= rules.offerStands[0]);
        CHECK(drawn.stands <= rules.offerStands[1]);
        if (!drawn.bonus.empty())
        {
            ++terms;
            CHECK(rules.FindBonus(drawn.bonus) != nullptr);
            CHECK(drawn.bonusPay > 0);
        }
        if (!drawn.thing.empty())
        {
            ++things;
            CHECK(std::find(wants.begin(), wants.end(), drawn.thing) != wants.end());
            CHECK(drawn.reward < rules.Reward("restore", 30.0f, 4));
        }
        // Nothing in kind for easy work
        CHECK(Contracts::Draw(rules, dice, "restore", 30.0f, 1, wants).thing.empty());
        CHECK(Contracts::Draw(rules, dice, "restore", 2.0f, 4, wants).thing.rfind("module:", 0) != 0);
        CHECK(Contracts::Draw(rules, dice, "restore", 30.0f, 4, {}).thing.empty());
    }
    CHECK(terms > 80);
    CHECK(things > 60);
    const auto flat = [] { return 0.99f; };
    const int64_t plain = Contracts::Draw(rules, flat, "survey", 5.0f, 2, {}).reward;
    CHECK(Contracts::Draw(rules, flat, "survey", 5.0f, 2, {}, true).reward > plain);
}

TEST_CASE("A contract's term and what it pays in kind are the crew's only when it is done; an offer runs out", "[contracts][campaign]")
{
    CampaignState campaign;
    campaign.credits = 0;
    const auto offer = [&](int region)
    {
        CampaignState::Contract& contract = Contracts::Offer(campaign, 5, 1, region, "survey", 400, -1);
        contract.bonus = "quiet";
        contract.bonusPay = 120;
        contract.thing = region == 0 ? "part:servo_pack" : "module:lab";
        contract.until = 1000.0;
    };
    offer(0);
    offer(1);
    REQUIRE(Contracts::Complete(campaign, 5, 1, 0, false) != nullptr);
    CHECK(campaign.credits == 400);
    CHECK(campaign.Components("servo_pack") == 1);
    REQUIRE(Contracts::Complete(campaign, 5, 1, 1, true) != nullptr);
    CHECK(campaign.credits == 920);
    CHECK(campaign.ownedModules["lab"] == 1);
    // Two more: one taken on, which stays
    offer(2);
    const uint32_t taken = campaign.contracts.back().id;
    REQUIRE(Contracts::Accept(campaign, taken, ShippedRules()));
    offer(3);
    const uint32_t left = campaign.contracts.back().id;
    campaign.clock = 999.0;
    Contracts::Clear(campaign);
    CHECK(campaign.FindContract(left) != nullptr);
    campaign.clock = 1001.0;
    CHECK(Contracts::Clear(campaign));
    CHECK(campaign.FindContract(left) == nullptr);
    CHECK(campaign.FindContract(taken) != nullptr);
    campaign.history.push_back({12.0, "SURVEY SITE 28, VALLEY", "TYC-6168 III", "Survey", true, 2, 1, 250});
    CampaignState read;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), read));
    const CampaignState::Contract* same = read.FindContract(taken);
    REQUIRE(same != nullptr);
    CHECK(same->bonus == "quiet");
    CHECK(same->bonusPay == 120);
    CHECK(same->thing == "module:lab");
    CHECK(same->until == 1000.0);
    REQUIRE(read.history.size() == 1);
    CHECK(read.history.front().place == "SURVEY SITE 28, VALLEY");
    CHECK(read.history.front().paid == 250);
    CHECK(read.history.front().done);
    CHECK(read.extra.empty());
}

TEST_CASE("Losing everybody costs a share, and never the last few hundred", "[contracts][armoury]")
{
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    CHECK(armoury.WipeFee(10000) == 1500);
    CHECK(armoury.WipeFee(200) == 0);
}

TEST_CASE("A contract taken on and the crew lost fails, unpaid; one only offered does not", "[contracts]")
{
    CampaignState campaign;
    campaign.credits = 100;
    const uint32_t offered = Contracts::Offer(campaign, 5, 1, 0, "survey", 300, -1).id;
    // Only offered
    CHECK(Contracts::Fail(campaign, 5, 1, 0) == nullptr);
    REQUIRE(Contracts::Accept(campaign, offered, ShippedRules()));
    campaign.clock = 40.0;
    const CampaignState::Contract* failed = Contracts::Fail(campaign, 5, 1, 0);
    REQUIRE(failed != nullptr);
    CHECK(failed->status == CampaignState::Contract::Status::Failed);
    CHECK(failed->Closed());
    CHECK(failed->done == 40.0);
    CHECK(campaign.credits == 100);
    // Over: not open there any more
    CHECK(Contracts::OpenAt(campaign, 5, 1, 0) == nullptr);
    CHECK(Contracts::Complete(campaign, 5, 1, 0) == nullptr);
    CHECK(campaign.credits == 100);
}

TEST_CASE("A new campaign cannot buy an upgrade straight away", "[campaign][armoury]")
{
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    int64_t cheapest = std::numeric_limits<int64_t>::max();
    for (const ArmouryRules::Upgrade& upgrade : armoury.Upgrades())
    {
        REQUIRE_FALSE(upgrade.tiers.empty());
        cheapest = std::min(cheapest, upgrade.tiers.front().cost);
    }
    CHECK(CampaignState::kStartingCredits < cheapest);
    // Still enough for a pack of anything always on the shelf
    for (const ArmouryRules::Good& good : armoury.Goods())
    {
        if (good.always)
        {
            CHECK(good.price <= CampaignState::kStartingCredits);
        }
    }
}

TEST_CASE("A suit starts as issued; every other part for it is bought, once, at an outpost", "[campaign][armoury]")
{
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    REQUIRE_FALSE(armoury.SuitThings().empty());
    CampaignState campaign;
    int parts = 0;
    for (int part = 0; part < SuitChoice::kParts; ++part)
    {
        for (int kind = 1; kind < SuitChoice::kKinds; ++kind)
        {
            const std::string key = SuitChoice::PartThing(part, kind);
            INFO(key);
            CHECK(std::any_of(armoury.SuitThings().begin(), armoury.SuitThings().end(), [&](const ArmouryRules::SuitThing& t) { return t.key == key && t.cost > 0; }));
            ++parts;
        }
    }
    CHECK(static_cast<int>(armoury.SuitThings().size()) >= parts);
    CHECK(campaign.suitParts.empty());
    // A suit made up of what is not theirs is put back to what is issued
    SuitChoice wish;
    wish.parts[SuitChoice::Helmet] = 1;
    CHECK(wish.Allowed({}) == SuitChoice{});
    // Colours and patterns are only looks
    wish.pattern = 2;
    CHECK(wish.Allowed({}).pattern == 2);
    CHECK(wish.Allowed({SuitChoice::PartThing(SuitChoice::Helmet, 1)}).parts[SuitChoice::Helmet] == 1);

    const ArmouryRules::SuitThing& first = armoury.SuitThings().front();
    campaign.credits = 0;
    CHECK_FALSE(Armoury::BuySuitThing(campaign, armoury, "home", 0));
    campaign.credits = first.cost * 4;
    CHECK_FALSE(Armoury::BuySuitThing(campaign, armoury, "", 0)); // Not at an outpost
    const int64_t before = campaign.credits;
    REQUIRE(Armoury::BuySuitThing(campaign, armoury, "home", 0));
    CHECK(campaign.credits < before);
    CHECK(campaign.suitParts == std::vector<std::string>{first.key});
    CHECK_FALSE(Armoury::BuySuitThing(campaign, armoury, "home", 0)); // Theirs already
    CHECK_FALSE(Armoury::BuySuitThing(campaign, armoury, "home", static_cast<int>(armoury.SuitThings().size())));
}

TEST_CASE("At the yard ships are bought and kept, and a module bought goes in any slot and does its work at once", "[campaign][armoury][terminal]")
{
    // MASTER_PLAN, how the game progresses
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    REQUIRE_FALSE(armoury.Upgrades().empty());
    REQUIRE(armoury.Upgrades().front().key == "travel");
    REQUIRE(armoury.FindModule("drive") != nullptr);
    REQUIRE(armoury.FindModule("drive")->always);
    const int drive = static_cast<int>(armoury.FindModule("drive") - armoury.Modules().data());
    using Page = ShipTerminal::Page;
    ShipTerminal workshop;
    workshop.SetArmoury(&armoury);
    workshop.SetPages({Page::Refit, Page::Fitting, Page::Yard, Page::Modules, Page::Paint}, "SHIPYARD");
    workshop.SetYard({{"promise", "MV Small", "Maker", 0, 0, "", 2.2f}, {"lantern", "MV Big", "Maker", 8000, 3, "", 0.8f}});
    CampaignState campaign;
    campaign.credits = 8000;
    CHECK(workshop.Slots(campaign) == 0);
    CHECK(workshop.RowCount(campaign, ShipTerminal::Page::Yard) == 2);
    ShipTerminal::Words words = TestWords();
    words.outpost = "1:0:0";
    words.slots = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}};
    ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
    const auto bottomButton = [&](ShipTerminal::View view)
    {
        workshop.Draw(canvas, campaign, view, words);
        return workshop.Hit(view.page == Page::Fitting ? 800 : 700, ShipTerminal::kHigh - 44);
    };
    // The bigger one with just enough
    const ShipTerminal::Press buy = bottomButton({ShipTerminal::Page::Yard, 1, 0});
    CHECK(buy.kind == ShipTerminal::Press::Kind::TakeShip);
    CHECK(buy.value == 1);
    CHECK(bottomButton({ShipTerminal::Page::Yard, 0, 0}).kind == ShipTerminal::Press::Kind::None);
    campaign.credits = 7999;
    CHECK(bottomButton({ShipTerminal::Page::Yard, 1, 0}).kind == ShipTerminal::Press::Kind::None);

    // The drive at the hull's own limit
    campaign.credits = 1000000;
    campaign.upgrades["travel"] = 2;
    CHECK(armoury.Level(campaign, "travel") == 2);
    CHECK_FALSE(Armoury::CannotFit(campaign, armoury, "travel").empty());
    CHECK(bottomButton({ShipTerminal::Page::Refit, 0, 0}).kind == ShipTerminal::Press::Kind::None);
    CHECK(bottomButton({ShipTerminal::Page::Fitting, 0, drive}).kind == ShipTerminal::Press::Kind::None);

    // Into the bigger
    Armoury::TakeShip(campaign, "lantern", 3);
    CHECK(campaign.Owns("promise"));
    CHECK(bottomButton({ShipTerminal::Page::Yard, 0, 0}).kind == ShipTerminal::Press::Kind::TakeShip);
    CHECK(workshop.Slots(campaign) == 3);
    // A drive section
    const ShipTerminal::Press bought = bottomButton({Page::Modules, drive, 0});
    CHECK(bought.kind == ShipTerminal::Press::Kind::BuyModule);
    CHECK(bought.value == drive);
    const int64_t before = campaign.credits;
    REQUIRE(Armoury::BuyModule(campaign, armoury, words.outpost, "drive"));
    CHECK(campaign.credits == before - armoury.FindModule("drive")->cost);
    CHECK(campaign.Spare("drive") == 1);
    CHECK(armoury.Level(campaign, "travel") == 2);
    const ShipTerminal::Press fit = bottomButton({ShipTerminal::Page::Fitting, 1, drive});
    CHECK(fit.kind == ShipTerminal::Press::Kind::Install);
    CHECK(fit.value == 1 * ShipTerminal::kModuleStride + drive);
    REQUIRE(Armoury::PutIn(campaign, 3, 1, "drive"));
    CHECK(campaign.credits == before - armoury.FindModule("drive")->cost);
    CHECK(campaign.modules == std::vector<std::string>{"", "drive", ""});
    CHECK(armoury.Level(campaign, "travel") == 3);
    CHECK(bottomButton({ShipTerminal::Page::Fitting, 1, drive}).kind == ShipTerminal::Press::Kind::Remove);
    // Moved, the one of them
    REQUIRE(Armoury::PutIn(campaign, 3, 2, "drive"));
    CHECK(campaign.modules == std::vector<std::string>{"", "", "drive"});
    REQUIRE(Armoury::TakeOut(campaign, 2));
    CHECK(armoury.Level(campaign, "travel") == 2);
    CHECK_FALSE(Armoury::TakeOut(campaign, 2));
    REQUIRE(Armoury::PutIn(campaign, 3, 0, "drive"));
    CHECK_FALSE(Armoury::PutIn(campaign, 3, 1, "cargo")); // None of theirs
    campaign.ownedModules["drive"] = armoury.FindModule("drive")->most;
    CHECK_FALSE(Armoury::CannotBuyModule(campaign, armoury, words.outpost, "drive").empty());

    // A medbay is worth its own step, and the refit is nothing without it
    CHECK(armoury.Level(campaign, "medbay") == 0);
    CHECK(Armoury::CannotFit(campaign, armoury, "medbay").find("Medbay") != std::string::npos);
    campaign.ownedModules["medbay"] = 1;
    REQUIRE(Armoury::PutIn(campaign, 3, 1, "medbay"));
    CHECK(armoury.Level(campaign, "medbay") == 1);
    campaign.upgrades["medbay"] = 1;
    CHECK(armoury.Level(campaign, "medbay") == 2);

    // Another ship for the first time has the same in her slots
    Armoury::TakeShip(campaign, "galloway", 4);
    CHECK(campaign.modules == std::vector<std::string>{"drive", "medbay", "", ""});
    REQUIRE(Armoury::TakeOut(campaign, 0));
    Armoury::TakeShip(campaign, "lantern", 3);
    CHECK(campaign.modules == std::vector<std::string>{"drive", "medbay", ""});
    Armoury::TakeShip(campaign, "galloway", 4);
    CHECK(campaign.modules == std::vector<std::string>{"", "medbay", "", ""});
    // All of it is there when the campaign is loaded again
    CampaignState loaded;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), loaded));
    CHECK(loaded.Owns("lantern"));
    CHECK(loaded.ships == campaign.ships);
    CHECK(loaded.modules == campaign.modules);
    CHECK(loaded.ownedModules == campaign.ownedModules);

    // A paint on the part picked, from the yard's own and from the wheel
    words.outpost = words.outpost.empty() ? "4:2:1" : words.outpost;
    workshop.Draw(canvas, campaign, {ShipTerminal::Page::Paint, 2, 0}, words);
    const ShipTerminal::Press paint = workshop.Hit(40, 520);
    REQUIRE(paint.kind == ShipTerminal::Press::Kind::Paint);
    CHECK(ShipTerminal::PaintedPart(paint.value) == 2);
    CHECK(glm::distance(ShipTerminal::PaintedColour(paint.value), ShipTerminal::kPaints.front()) < 0.01f);
    workshop.Draw(canvas, campaign, {ShipTerminal::Page::Paint, 3, 0}, words);
    const ShipTerminal::Press red = workshop.Hit(178, 260); // the top of the wheel
    REQUIRE(red.kind == ShipTerminal::Press::Kind::Paint);
    CHECK(ShipTerminal::PaintedPart(red.value) == 3);
    const glm::vec3 colour = ShipTerminal::PaintedColour(red.value);
    CHECK(colour.r > colour.g * 3.0f);
    CHECK(colour.r > colour.b * 3.0f);
    // The pattern they lie in, kept with the colours
    workshop.Draw(canvas, campaign, {ShipTerminal::Page::Paint, 0, 0}, words);
    ShipTerminal::Press laid;
    for (int x = 430; x < 1000 && ShipTerminal::PaintedPart(laid.value) != ShipTerminal::kPattern; x += 10)
    {
        laid = workshop.Hit(x + 120, 535);
    }
    REQUIRE(laid.kind == ShipTerminal::Press::Kind::Paint);
    REQUIRE(ShipTerminal::PaintedPart(laid.value) == ShipTerminal::kPattern);
    ShipTerminal::PutPaint(campaign.colors, laid.value);
    CHECK(campaign.colors.pattern > 0);
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), loaded));
    CHECK(loaded.colors.pattern == campaign.colors.pattern);
    // A yard sells the same range every visit, the always ones among it
    CHECK(armoury.YardRange("1:0:0") == armoury.YardRange("1:0:0"));
    for (const int m : {drive, static_cast<int>(armoury.FindModule("cargo") - armoury.Modules().data())})
    {
        const std::vector<int> range = armoury.YardRange("4:2:1");
        CHECK(std::find(range.begin(), range.end(), m) != range.end());
    }
}

TEST_CASE("A campaign from before modules were owned keeps those fitted, and what their first refit did", "[campaign][armoury]")
{
    CampaignState campaign;
    campaign.ship = "lantern";
    campaign.modules = {"medbay", "", "drive"};
    campaign.upgrades = {{"medbay", 2}, {"fabricator", 1}, {"travel", 3}};
    nlohmann::json saved = campaign.ToJson();
    saved.erase("ownedModules");
    saved.erase("ships");
    CampaignState loaded;
    REQUIRE(CampaignState::FromJson(saved, loaded));
    CHECK(loaded.ownedModules == std::map<std::string, int>{{"medbay", 1}, {"drive", 1}});
    CHECK(loaded.Upgrade("medbay") == 1);
    CHECK(loaded.Upgrade("fabricator") == 0);
    CHECK(loaded.Upgrade("travel") == 3);
}

TEST_CASE("The starter is slow about the home system, and never so slow that a trip takes all evening", "[contracts][travel]")
{
    const Contracts::Rules rules = ShippedRules();
    Universe universe;
    universe.Reset(7, &Data());
    const StarSystem* home = universe.System(universe.Home());
    REQUIRE(home != nullptr);
    const ShipKind* starter = FindShipKind("promise");
    const ShipKind* lantern = FindShipKind("lantern");
    REQUIRE(starter != nullptr);
    REQUIRE(lantern != nullptr);
    float longest = 0.0f;
    for (const Body& body : home->bodies)
    {
        const float distance = glm::distance(home->Position(body.index, 0.0), home->Position(home->hub, 0.0));
        const float slow = Travel::Seconds(distance, {0, starter->pace}) / 60.0f;
        const float quick = Travel::Seconds(distance, {0, lantern->pace}) / 60.0f;
        INFO(body.name << ", " << distance << " AU: " << slow << " min, " << quick << " min in the Lantern");
        CHECK((body.index == home->hub || slow > quick * 2.0f));
        CHECK(slow < 45.0f);
        for (const Contracts::Rules::Set& set : rules.set)
        {
            for (const LandingRegion& region : body.regions)
            {
                if (region.designation == set.area)
                {
                    longest = std::max(longest, slow);
                }
            }
        }
    }
    CHECK(longest < 15.0f);
}

TEST_CASE("A campaign is a long one: the last ship and everything else there is to buy, at what contracts pay", "[contracts][armoury]")
{
    const Contracts::Rules rules = ShippedRules();
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    int64_t ships = 0;
    size_t slots = 0;
    for (const ShipKind& kind : kShipKinds)
    {
        ships += kind.price;
        slots = std::max(slots, static_cast<size_t>(kind.slots));
    }
    int64_t rest = 0;
    for (const ArmouryRules::Upgrade& upgrade : armoury.Upgrades())
    {
        for (const ArmouryRules::Tier& tier : upgrade.tiers)
        {
            rest += tier.cost;
        }
    }
    for (const ArmouryRules::Module& module : armoury.Modules())
    {
        rest += module.cost;
    }
    for (const ArmouryRules::SuitThing& thing : armoury.SuitThings())
    {
        rest += thing.cost;
    }
    // A crew at it steadily
    uint32_t seed = 12345;
    const auto dice = [&seed]
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / static_cast<float>(1 << 24);
    };
    const char* kinds[] = {"download_data", "restore", "survey", "signal", "activate", "revive", "beacon", "samples", "recorder"};
    int64_t earned = 0;
    int missions = 0;
    float shipsAt = 0.0f;
    float allAt = 0.0f;
    while (allAt == 0.0f && missions < 1000)
    {
        const float along = std::min(static_cast<float>(missions) / 60.0f, 1.0f);
        const int risk = std::clamp(1 + static_cast<int>(dice() * 2.0f + along * 2.5f), 1, 5);
        if (missions < static_cast<int>(rules.set.size()))
        {
            earned += rules.set[static_cast<size_t>(missions)].reward;
        }
        else if (dice() > 1.0f / 6.0f)
        {
            const Contracts::Terms terms = Contracts::Draw(rules, dice, kinds[static_cast<size_t>(dice() * 8.99f)], along * 25.0f, risk, {});
            earned += terms.reward + (dice() < 0.5f ? terms.bonusPay : 0) + 220 - 130;
        }
        ++missions;
        const float hours = static_cast<float>(missions) * 24.0f / 60.0f;
        shipsAt = shipsAt == 0.0f && earned >= ships + rest / 4 ? hours : shipsAt;
        allAt = earned >= ships + rest ? hours : allAt;
    }
    INFO("ships " << ships << ", the rest " << rest << ": every ship at " << shipsAt << " h, everything at " << allAt << " h, " << missions << " missions");
    CHECK(shipsAt > 20.0f);
    CHECK(allAt > 35.0f);
    CHECK(allAt < 80.0f);
}

TEST_CASE("The stores list goods under headings, and the search leaves only what matches", "[contract][terminal]")
{
    using Page = ShipTerminal::Page;
    using Kind = ShipTerminal::Press::Kind;
    ArmouryRules rules;
    REQUIRE(rules.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    ShipTerminal stores;
    stores.SetArmoury(&rules);
    stores.SetPages({Page::Stores, Page::Suit}, "STORES");
    const CampaignState campaign;

    std::vector<std::string> headings;
    const std::vector<int> all = stores.Entries(campaign, Page::Stores, &headings);
    CHECK(headings.size() == 5);
    CHECK(all.size() == rules.Goods().size() + headings.size());

    // The wheel moves the list to its end and back, what is picked left alone
    ShipTerminal::View view = stores.Clamped(campaign, {Page::Stores, 0, 0});
    const int first = view.selected;
    CHECK(all[static_cast<size_t>(first)] >= 0);
    const int last = static_cast<int>(all.size()) - ShipTerminal::kRows;
    for (const bool up : {false, true})
    {
        for (ShipTerminal::Press press = stores.WheelPress(campaign, view, 300, up); press.kind == Kind::Scroll; press = stores.WheelPress(campaign, view, 300, up))
        {
            view.scroll = press.value;
            CHECK(stores.Clamped(campaign, view) == view);
        }
        CHECK(view.scroll == (up ? 0 : last));
    }
    CHECK(view.selected == first);
    // And so does its bar
    {
        ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
        stores.Draw(canvas, campaign, view, TestWords());
        CHECK_FALSE(stores.GrabBar(200, 300));
        REQUIRE(stores.GrabBar(400, 110));
        CHECK(stores.DragBar(590).value == last);
        CHECK(stores.DragBar(0).value == 0);
    }
    // Over the tabs it turns the page
    const ShipTerminal::Press page = stores.WheelPress(campaign, view, 60, false);
    CHECK(page.kind == Kind::Page);
    CHECK(page.value == static_cast<int>(Page::Suit));

    stores.SetSearch("rounds", false);
    const std::vector<int> found = stores.Entries(campaign, Page::Stores, &headings);
    CHECK(headings.size() == 1);
    CHECK(found.size() == 4); // its heading and three kinds
    stores.SetSearch("nothing like it", false);
    CHECK(stores.RowCount(campaign, Page::Stores) == 0);
    ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
    stores.Draw(canvas, campaign, {Page::Stores, 0, 0}, TestWords());
    CHECK(stores.Hit(500, 20).kind == Kind::Search);
}
