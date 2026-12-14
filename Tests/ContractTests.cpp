#include "Game/Campaign/Armoury.h"
#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/Contracts.h"
#include "Game/Campaign/Difficulty.h"
#include "Game/Campaign/ShipTerminal.h"
#include "Game/Campaign/Universe.h"
#include "Engine/Net/BitStream.h"
#include "Game/Net/Protocol.h"

#include <catch2/catch_test_macros.hpp>


#include <algorithm>
#include <filesystem>
#include <limits>
#include <set>

using namespace pred;

// Phase 4: contracts offered at the ship's terminal, taken on and paid; the debrief; the terminal's screen; and the orbit scan's
// categories and reads.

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
    words.read = [](uint64_t, int, int) { return std::string("Open ground."); };
    words.result = [](const std::string&, bool success) { return std::string(success ? "COMPLETE" : "FAILED"); };
    words.player = [](int id) { return "Crew " + std::to_string(id + 1); };
    words.plotted = [](uint64_t, int, int) { return false; };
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
    // (The home system is the same in every campaign, so the set ones are too.)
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
                        // Somewhere with work: not an outpost, not a wreck.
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
        // Further out pays more, to the nearest ten.
        CHECK(rules.Reward(kind, 20.0f) > rules.Reward(kind, 0.0f));
        CHECK(rules.Reward(kind, 13.0f) % 10 == 0);
        CHECK(rules.Reward(kind, 0.0f, 5) > rules.Reward(kind, 0.0f, 1)); // (and the harder it looks)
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
    // Taken on once; not twice.
    CHECK(Contracts::Accept(campaign, id, ShippedRules()));
    CHECK_FALSE(Contracts::Accept(campaign, id, ShippedRules()));
    CHECK_FALSE(Contracts::Accept(campaign, 999, ShippedRules()));
    CHECK(Contracts::Offered(campaign) == 0);
    // Coming back from somewhere else pays nothing.
    CHECK(Contracts::Complete(campaign, 5, 2, 0) == nullptr);
    CHECK(campaign.credits == 100);
    // From its area, done: paid, and the set ones on to the next.
    campaign.clock = 90.0;
    const CampaignState::Contract* done = Contracts::Complete(campaign, 5, 2, 1);
    REQUIRE(done != nullptr);
    CHECK(done->status == CampaignState::Contract::Status::Done);
    CHECK(done->done == 90.0);
    CHECK(campaign.credits == 350);
    CHECK(campaign.setContractsDone == 1);
    // Not paid twice.
    CHECK(Contracts::Complete(campaign, 5, 2, 1) == nullptr);
    CHECK(campaign.credits == 350);
    // One only offered is paid too, the work being done; one taken on comes before one only offered at the same area.
    Contracts::Offer(campaign, 5, 3, 0, "signal", 500, -1);
    const uint32_t taken = Contracts::Offer(campaign, 5, 3, 0, "signal", 600, -1).id;
    REQUIRE(Contracts::Accept(campaign, taken, ShippedRules()));
    CHECK(Contracts::OpenAt(campaign, 5, 3, 0)->id == taken);
    CHECK(Contracts::Complete(campaign, 5, 3, 0)->reward == 600);
    CHECK(campaign.setContractsDone == 1);
}

TEST_CASE("The set contracts are taken on one at a time; with them all done, a few at once, and one can be given up", "[contracts]")
{
    const Contracts::Rules rules = ShippedRules();
    CampaignState campaign;
    const int sets = static_cast<int>(rules.set.size());
    for (int i = 0; i < sets; ++i)
    {
        CHECK_FALSE(Contracts::SetsDone(campaign, rules));
        CHECK(Contracts::AtOnce(campaign, rules) == 1);
        const uint32_t id = Contracts::Offer(campaign, 5, 1, i, "survey", 100, i).id;
        const uint32_t other = Contracts::Offer(campaign, 5, 2, i, "survey", 100, -1).id;
        REQUIRE(Contracts::Accept(campaign, id, rules));
        CHECK_FALSE(Contracts::Accept(campaign, other, rules));
        // (A set one is not given up: it would only be offered again.)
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
    // Each a step up in pay from the last, and all of them together enough for a few of the first refits.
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
    // (Nothing of it left over as a key it does not know.)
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
    // The tabs along the top, a page each.
    for (int page = 0; page < 6; ++page)
    {
        const ShipTerminal::Press press = terminal.Hit(14 + page * 124 + 59, 54);
        CHECK(press.kind == ShipTerminal::Press::Kind::Page);
        CHECK(press.value == page);
    }
    // The list: a row picked by a click on it; more than fit, so it scrolls.
    const ShipTerminal::Press row = terminal.Hit(150, 80 + 4 + 2 * 40 + 10);
    CHECK(row.kind == ShipTerminal::Press::Kind::Select);
    CHECK(row.value == 2);
    CHECK(terminal.Hit(60, ShipTerminal::kHigh - 20).kind == ShipTerminal::Press::Kind::Scroll);
    // The picked one, on offer: taking it on, its id.
    const ShipTerminal::Press take = terminal.Hit(530, ShipTerminal::kHigh - 12 - 30);
    CHECK(take.kind == ShipTerminal::Press::Kind::Accept);
    CHECK(campaign.FindContract(static_cast<uint32_t>(take.value)) != nullptr);
    // Nothing where nothing is.
    CHECK(terminal.Hit(5, 5).kind == ShipTerminal::Press::Kind::None);
    // A view past its rows is brought back inside them.
    view.selected = 40;
    view.scroll = 40;
    const ShipTerminal::View kept = ShipTerminal{}.Clamped(campaign, view);
    CHECK(kept.selected == 11);
    CHECK(kept.scroll == 12 - ShipTerminal::kRows);
    // The findings page: its one finding -- intel, with no course to plot to it (FIX 730).
    view = {ShipTerminal::Page::Leads, 0, 0};
    terminal.Draw(canvas, campaign, view, TestWords());
    CHECK(terminal.Hit(530, ShipTerminal::kHigh - 12 - 30).kind == ShipTerminal::Press::Kind::None);
    // The debrief draws with nothing yet, and with one.
    view = {ShipTerminal::Page::Debrief, 0, 0};
    terminal.Draw(canvas, campaign, view, TestWords());
    campaign.debrief.any = true;
    campaign.debrief.crew = 0b11;
    campaign.debrief.aboard = 0b01;
    terminal.Draw(canvas, campaign, view, TestWords());
    CHECK(terminal.Hit(530, ShipTerminal::kHigh - 42).kind == ShipTerminal::Press::Kind::None);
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

TEST_CASE("Every kind of landing area has a scan category; all but an outpost a one-line read", "[contracts][campaign]")
{
    const std::set<std::string> categories{"outpost", "structure", "wreck", "signal", "survey", "anomaly"};
    for (const RegionKindDef& kind : Data().regionKinds)
    {
        INFO(kind.id);
        CHECK(categories.count(kind.category) == 1);
        CHECK(kind.read.empty() == (kind.category == "outpost"));
    }
}

TEST_CASE("A place's difficulty rises with the work, what is unknown, the threat and the place itself", "[contracts][difficulty]")
{
    Difficulty::Inputs easy;
    easy.kind = SitePlan::SiteKind::Survey;
    easy.charted = true;
    easy.threatKnown = true;
    easy.signs = 0.1f;
    const Difficulty::Read calm = Difficulty::Rate(easy);
    CHECK(calm.rating == 1);
    CHECK(calm.word == "ROUTINE");
    REQUIRE_FALSE(calm.why.empty());

    Difficulty::Inputs hard = easy;
    hard.kind = SitePlan::SiteKind::Station;
    hard.charted = false;
    hard.signs = 0.9f;
    hard.weather = 0.9f;
    hard.night = true;
    hard.air = false;
    const Difficulty::Read rough = Difficulty::Rate(hard);
    CHECK(rough.rating >= 4);
    // The worst reason first, the kind of work last.
    CHECK(rough.why.front().find("plain signs") != std::string::npos);
    CHECK(rough.why.back().find("station") != std::string::npos);

    // Not reading the threat is less than a high threat, more than none.
    Difficulty::Inputs unknown = easy;
    unknown.threatKnown = false;
    CHECK(Difficulty::Rate(unknown).rating >= calm.rating);
    CHECK(Difficulty::Line(rough).find("/5") == std::string::npos); // (words, no number)

    // No contract there: only looking round, said so, and no harder than the work would have been. Further from home, harder.
    Difficulty::Inputs idle = hard;
    idle.work = false;
    const Difficulty::Read looking = Difficulty::Rate(idle);
    CHECK(looking.rating <= rough.rating);
    CHECK(looking.why.back().find("No contract") != std::string::npos);
    Difficulty::Inputs far = easy;
    far.farOut = 0.9f;
    CHECK(Difficulty::Rate(far).rating >= calm.rating);
    bool said = false;
    for (const std::string& why : Difficulty::Rate(far).why)
    {
        said = said || why.find("Deep out") != std::string::npos;
    }
    CHECK(said);
}

TEST_CASE("A contract taken on and the crew lost fails, unpaid; one only offered does not", "[contracts]")
{
    CampaignState campaign;
    campaign.credits = 100;
    const uint32_t offered = Contracts::Offer(campaign, 5, 1, 0, "survey", 300, -1).id;
    // Only offered: nothing to fail.
    CHECK(Contracts::Fail(campaign, 5, 1, 0) == nullptr);
    REQUIRE(Contracts::Accept(campaign, offered, ShippedRules()));
    campaign.clock = 40.0;
    const CampaignState::Contract* failed = Contracts::Fail(campaign, 5, 1, 0);
    REQUIRE(failed != nullptr);
    CHECK(failed->status == CampaignState::Contract::Status::Failed);
    CHECK(failed->Closed());
    CHECK(failed->done == 40.0);
    CHECK(campaign.credits == 100);
    // Over: not open there any more, and not paid by coming back later.
    CHECK(Contracts::OpenAt(campaign, 5, 1, 0) == nullptr);
    CHECK(Contracts::Complete(campaign, 5, 1, 0) == nullptr);
    CHECK(campaign.credits == 100);
}

TEST_CASE("A new campaign cannot buy an upgrade straight away", "[campaign][armoury]")
{
    // You, 2026-12-07: the player should not start with enough credits to do an upgrade at once.
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    int64_t cheapest = std::numeric_limits<int64_t>::max();
    for (const ArmouryRules::Upgrade& upgrade : armoury.Upgrades())
    {
        REQUIRE_FALSE(upgrade.tiers.empty());
        cheapest = std::min(cheapest, upgrade.tiers.front().cost);
    }
    CHECK(CampaignState::kStartingCredits < cheapest);
    // And still enough for a pack of anything always on the shelf.
    for (const ArmouryRules::Good& good : armoury.Goods())
    {
        if (good.always)
        {
            CHECK(good.price <= CampaignState::kStartingCredits);
        }
    }
}

TEST_CASE("At the yard ships are bought and kept, and a module bought goes in any slot and does its work at once", "[campaign][armoury][terminal]")
{
    // MASTER_PLAN, how the game progresses: refits the fast ladder, frames with slots the slow one (option C; reworked 2026-12-14: a
    // module is worth something by itself, what is bought is theirs for good, and each ship keeps what is in her slots).
    ArmouryRules armoury;
    REQUIRE(armoury.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "armoury.json"));
    REQUIRE_FALSE(armoury.Upgrades().empty());
    REQUIRE(armoury.Upgrades().front().key == "travel");
    REQUIRE(armoury.FindModule("drive") != nullptr);
    REQUIRE(armoury.FindModule("drive")->always);
    const int drive = static_cast<int>(armoury.FindModule("drive") - armoury.Modules().data());
    ShipTerminal workshop;
    workshop.SetArmoury(&armoury);
    workshop.SetPages({ShipTerminal::Page::Stores, ShipTerminal::Page::Refit, ShipTerminal::Page::Fitting, ShipTerminal::Page::Yard, ShipTerminal::Page::Paint}, "OUTPOST WORKSHOP");
    workshop.SetYard({{"promise", "MV Small", "Maker", "One deck.", 0, 0}, {"lantern", "MV Big", "Maker", "Two decks.", 8000, 3}});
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
        return workshop.Hit(530, ShipTerminal::kHigh - 12 - 30);
    };
    // The bigger one with just enough, and not with a credit less; the one flown is not for sale.
    const ShipTerminal::Press buy = bottomButton({ShipTerminal::Page::Yard, 1, 0});
    CHECK(buy.kind == ShipTerminal::Press::Kind::TakeShip);
    CHECK(buy.value == 1);
    CHECK(bottomButton({ShipTerminal::Page::Yard, 0, 0}).kind == ShipTerminal::Press::Kind::None);
    campaign.credits = 7999;
    CHECK(bottomButton({ShipTerminal::Page::Yard, 1, 0}).kind == ShipTerminal::Press::Kind::None);

    // The drive at the hull's own limit: no more refits in this ship, and no slot for a module.
    campaign.credits = 1000000;
    campaign.upgrades["travel"] = 2;
    CHECK(armoury.Level(campaign, "travel") == 2);
    CHECK_FALSE(Armoury::CannotFit(campaign, armoury, "travel").empty());
    CHECK(bottomButton({ShipTerminal::Page::Refit, 0, 0}).kind == ShipTerminal::Press::Kind::None);
    CHECK(bottomButton({ShipTerminal::Page::Fitting, 0, drive}).kind == ShipTerminal::Press::Kind::None);

    // Into the bigger: the small one is still theirs, to be taken out again.
    Armoury::TakeShip(campaign, "lantern", 3);
    CHECK(campaign.Owns("promise"));
    CHECK(bottomButton({ShipTerminal::Page::Yard, 0, 0}).kind == ShipTerminal::Press::Kind::TakeShip);
    CHECK(workshop.Slots(campaign) == 3);
    // A drive section: bought, and then fitted in the slot picked, for nothing more; the ship crosses further there and then.
    const ShipTerminal::Press bought = bottomButton({ShipTerminal::Page::Fitting, 1, drive});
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
    // Moved, the one of them; taken out; and put back.
    REQUIRE(Armoury::PutIn(campaign, 3, 2, "drive"));
    CHECK(campaign.modules == std::vector<std::string>{"", "", "drive"});
    REQUIRE(Armoury::TakeOut(campaign, 2));
    CHECK(armoury.Level(campaign, "travel") == 2);
    CHECK_FALSE(Armoury::TakeOut(campaign, 2));
    REQUIRE(Armoury::PutIn(campaign, 3, 0, "drive"));
    CHECK_FALSE(Armoury::PutIn(campaign, 3, 1, "cargo")); // (none of theirs)
    // No more of one than a ship has a use for.
    campaign.ownedModules["drive"] = armoury.FindModule("drive")->most;
    CHECK_FALSE(Armoury::CannotBuyModule(campaign, armoury, words.outpost, "drive").empty());

    // A medbay is worth its own step, and the refit is nothing without it.
    CHECK(armoury.Level(campaign, "medbay") == 0);
    CHECK(Armoury::CannotFit(campaign, armoury, "medbay").find("Medbay") != std::string::npos);
    campaign.ownedModules["medbay"] = 1;
    REQUIRE(Armoury::PutIn(campaign, 3, 1, "medbay"));
    CHECK(armoury.Level(campaign, "medbay") == 1);
    campaign.upgrades["medbay"] = 1;
    CHECK(armoury.Level(campaign, "medbay") == 2);

    // Another ship for the first time has the same in her slots; gone back to, the old one is as she was left.
    Armoury::TakeShip(campaign, "galloway", 4);
    CHECK(campaign.modules == std::vector<std::string>{"drive", "medbay", "", ""});
    REQUIRE(Armoury::TakeOut(campaign, 0));
    Armoury::TakeShip(campaign, "lantern", 3);
    CHECK(campaign.modules == std::vector<std::string>{"drive", "medbay", ""});
    Armoury::TakeShip(campaign, "galloway", 4);
    CHECK(campaign.modules == std::vector<std::string>{"", "medbay", "", ""});
    // And all of it is there when the campaign is loaded again.
    CampaignState loaded;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), loaded));
    CHECK(loaded.Owns("lantern"));
    CHECK(loaded.ships == campaign.ships);
    CHECK(loaded.modules == campaign.modules);
    CHECK(loaded.ownedModules == campaign.ownedModules);

    // A paint on the part picked.
    workshop.Draw(canvas, campaign, {ShipTerminal::Page::Paint, 2, 0}, words);
    const ShipTerminal::Press paint = workshop.Hit(40, 230);
    CHECK(paint.kind == ShipTerminal::Press::Kind::Paint);
    CHECK(paint.value / ShipTerminal::kPaintStride == 2);
    // A yard sells the same range every visit, the always ones among it.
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
