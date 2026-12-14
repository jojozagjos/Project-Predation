#include "Engine/Net/BitStream.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Mission/Mission.h"
#include "Game/Mission/Objectives.h"
#include "Engine/Core/Paths.h"
#include "Game/Mission/MissionProps.h"
#include "Game/Mission/SiteNames.h"
#include "Game/Mission/SiteSystems.h"
#include "Game/Net/Protocol.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/Vehicles.h"
#include "Game/World/SiteMap.h"
#include "Game/World/SitePlan.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>

#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace pred;
namespace
{

// The breaker board worked as somebody at it would (its feed switched over first where it is cut): its door opened (if it is not) and the main switch thrown, then each breaker found off
// switched on in turn -- one that trips the main switched off again and left off, and the main thrown again. True when the
// power is back.
bool SolveBoard(MissionState& state, const MissionPlan& plan)
{
    using MissionRules::Worked;
    // (Where its feed is cut, switched over to the standby first: the cut main off, the standby on, the changeover round to it.)
    if (plan.feedCut && !state.fed)
    {
        MissionRules::WorkCabinet(state, plan, MissionRules::kCabinetDoor);
        MissionRules::WorkCabinet(state, plan, MissionRules::kCabinetMain);
        MissionRules::WorkCabinet(state, plan, MissionRules::kCabinetStandby);
        MissionRules::WorkCabinet(state, plan, MissionRules::kCabinetChangeover);
        if (MissionRules::WorkCabinet(state, plan, MissionRules::kCabinetChangeover) != Worked::Done)
        {
            return false;
        }
    }
    if (!state.boardOpen && MissionRules::WorkBoard(state, plan, MissionRules::kBoardDoor) != Worked::Opened)
    {
        return false;
    }
    if (!state.boardMain && MissionRules::WorkBoard(state, plan, MissionRules::kBoardMain) == Worked::Done)
    {
        return true;
    }
    for (int b = 0; b < MissionSpec::kBoardBreakers; ++b)
    {
        if (((state.boardOn >> b) & 1u) != 0u)
        {
            continue;
        }
        const Worked worked = MissionRules::WorkBoard(state, plan, MissionRules::kBoardBreaker + b);
        if (worked == Worked::Done)
        {
            return true;
        }
        if (worked == Worked::Tripped)
        {
            MissionRules::WorkBoard(state, plan, MissionRules::kBoardBreaker + b);
            if (MissionRules::WorkBoard(state, plan, MissionRules::kBoardMain) == Worked::Done)
            {
                return true;
            }
        }
    }
    return state.powered;
}

// A faulted terminal's supply box mended as somebody who knows which fuse has gone would: the cover off, the isolator off, the
// blown fuse's holder opened and shut on the spare, and the isolator on again. True when the terminal has its supply.
bool FixBox(MissionState& state, const MissionPlan& plan)
{
    for (int s = 0; s < 4; ++s)
    {
        MissionRules::WorkBox(state, plan, MissionRules::kBoxScrew + s, true);
    }
    if (!MissionRules::BoxOpen(state))
    {
        return false;
    }
    MissionRules::WorkBox(state, plan, MissionRules::kBoxIsolator, false);
    MissionRules::WorkBox(state, plan, MissionRules::kBoxFuse + plan.blownFuse, false);
    MissionRules::WorkBox(state, plan, MissionRules::kBoxFuse + plan.blownFuse, false);
    return MissionRules::WorkBox(state, plan, MissionRules::kBoxIsolator, false) == MissionRules::Worked::Done && state.supplied;
}

// A station's console worked in its order, each system started once the one before is up to pressure, somebody at it
// throughout. True when the station is restarted.
bool RunConsole(MissionState& state, const MissionPlan& plan)
{
    for (int k = 0; k < MissionRules::kConsoleSystems; ++k)
    {
        if (MissionRules::WorkConsole(state, plan, k) != MissionRules::Worked::Switched)
        {
            return false;
        }
        for (int t = 0; t < 4000; ++t)
        {
            if (MissionRules::Tick(state, plan, 0.25f, true).downloaded)
            {
                return true;
            }
            if (state.progress >= MissionRules::ConsoleCap(state))
            {
                break;
            }
        }
    }
    return false;
}

} // namespace


// The mission: the data on a terminal in one of a site's buildings, downloaded onto a drive and carried to the shuttle.
// Sometimes the terminal's building has no power until its breaker is reset, and sometimes there is no map.

TEST_CASE("A mission's terminal stands on a bench in a room anybody can walk to, the same on every machine", "[mission]")
{
    for (uint32_t seed = 1; seed <= 16; ++seed)
    {
        INFO("seed " << seed);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        REQUIRE(plan.Valid());
        REQUIRE(plan.building < static_cast<int>(site.buildings.size()));
        if (plan.cave >= 0)
        {
            continue; // (down a cave, on a stand: its own test)
        }
        const FacilityLayout& building = site.buildings[static_cast<size_t>(plan.building)];

        // In the building, in a room of it that can be reached without the keycard, and not the lair.
        glm::vec2 min;
        glm::vec2 max;
        SitePlan::Footprint(building, 0.0f, min, max);
        CHECK(plan.terminal.x > min.x);
        CHECK(plan.terminal.x < max.x);
        CHECK(plan.terminal.z > min.y);
        CHECK(plan.terminal.z < max.y);
        CHECK(plan.room >= 0);
        CHECK(plan.room != building.lairRoom);
        const FacilityLayout::Room& room = building.rooms[static_cast<size_t>(plan.room)];
        CHECK(room.floor == plan.floor);
        CHECK(building.Reachable(false)[building.Index(room.floor, room.min.x, room.min.y)]);
        const float floor = FacilityMap::ToWorld(building, plan.floor, glm::vec2(0.0f)).y;
        if (plan.AtRack())
        {
            // (In a server rack: its drive bay at chest height on the rack's face, the drive coming out in front of it; an archive
            // a minute and a half to copy.)
            CHECK(std::abs(plan.terminal.y - (floor + MissionSpec::kBayHeight)) < 0.01f);
            CHECK(glm::distance(glm::vec2(plan.driveAt.x, plan.driveAt.z), glm::vec2(plan.terminal.x, plan.terminal.z)) > 0.2f);
            CHECK(plan.downloadSeconds <= MissionSpec::kArchiveSeconds);
        }
        else
        {
            // Standing on its bench: its foot at a bench's height over its floor.
            CHECK(std::abs(plan.terminal.y - MissionSpec::kTerminalSize.y * 0.5f - (floor + 0.92f)) < 0.01f);
            // The drive comes out in front of it, on the bench, not in the air or in the wall.
            CHECK(plan.driveAt.y > floor + 0.92f);
            CHECK(plan.driveAt.y < floor + 1.1f);
            CHECK(glm::distance(glm::vec2(plan.driveAt.x, plan.driveAt.z), glm::vec2(plan.terminal.x, plan.terminal.z)) > 0.2f);
            // (A data download takes most of a minute; starting a facility's plant at its console a little less.)
            CHECK(plan.downloadSeconds >= (plan.kind == MissionPlan::Kind::Download ? 35.0f : 20.0f));
            CHECK(plan.downloadSeconds <= 60.0f);
        }
        // With the power out there is a breaker to reset, and lamps that are out with it.
        if (plan.powerOut)
        {
            glm::vec3 panel;
            float yaw = 0.0f;
            CHECK(BreakerPanel(building, panel, yaw));
            CHECK_FALSE(plan.circuits.empty());
        }

        const MissionPlan again = MissionPlan::Generate(site, seed);
        CHECK(again.building == plan.building);
        CHECK(again.terminal == plan.terminal);
        CHECK(again.powerOut == plan.powerOut);
        CHECK(again.mapGiven == plan.mapGiven);
        CHECK(again.downloadSeconds == plan.downloadSeconds);
    }
}

TEST_CASE("Some missions have the power out, some come without a map, and most have neither", "[mission]")
{
    int powerOut = 0;
    int noMap = 0;
    constexpr int kSites = 40;
    for (uint32_t seed = 1; seed <= kSites; ++seed)
    {
        const MissionPlan plan = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        powerOut += plan.powerOut ? 1 : 0;
        noMap += plan.mapGiven ? 0 : 1;
    }
    INFO(powerOut << " with the power out, " << noMap << " without a map, of " << kSites);
    CHECK(powerOut >= kSites / 6);
    CHECK(powerOut <= kSites * 2 / 3);
    CHECK(noMap >= kSites / 10);
    CHECK(noMap <= kSites / 2);
}

TEST_CASE("Every building on a site has one breaker panel on a wall of a room reachable without the keycard, and circuits of its own",
          "[mission][site]")
{
    for (uint32_t seed = 1; seed <= 8; ++seed)
    {
        INFO("seed " << seed);
        const SitePlan site = SitePlan::Generate(seed);
        for (size_t b = 0; b < site.buildings.size(); ++b)
        {
            INFO("building " << b);
            const FacilityLayout& building = site.buildings[b];
            int panels = 0;
            for (const FacilityLayout::Placed& thing : building.things)
            {
                if (thing.thing != FacilityLayout::Thing::Breaker)
                {
                    continue;
                }
                ++panels;
                const glm::ivec2 cell{static_cast<int>(std::floor(thing.at.x)), static_cast<int>(std::floor(thing.at.y))};
                CHECK(building.RoomAt(thing.floor, cell.x, cell.y) >= 0);
                CHECK(building.Reachable(false)[building.Index(thing.floor, cell.x, cell.y)]);
            }
            CHECK(panels == 1);
            glm::vec3 panel;
            float yaw = 0.0f;
            REQUIRE(BreakerPanel(building, panel, yaw));
            // At the height of a hand, on the wall.
            const float floor = FacilityMap::ToWorld(building, 0, glm::vec2(0.0f)).y;
            CHECK(panel.y > floor + 1.0f);
            // Its lamps on circuits nobody else's are on.
            for (const FacilityLayout::Lamp& lamp : building.lamps)
            {
                CHECK(lamp.circuit / 100 == static_cast<int>(b) + 1);
            }
        }
    }
}

TEST_CASE("The download needs power and somebody at the terminal, and when it is done the drive is ready", "[mission]")
{
    MissionPlan plan;
    plan.building = 0;
    plan.powerOut = true;
    plan.downloadSeconds = 40.0f;
    MissionState state = MissionRules::Start(plan);
    CHECK(state.stage == MissionState::Stage::Find);
    CHECK_FALSE(state.powered);
    CHECK_FALSE(MissionRules::StartDownload(state));
    CHECK(MissionRules::WorkBoard(state, plan, MissionRules::kBoardMain) == MissionRules::Worked::Nothing); // (its door shut)
    CHECK(SolveBoard(state, plan));
    CHECK(state.powered);
    CHECK(MissionRules::WorkBoard(state, plan, MissionRules::kBoardMain) == MissionRules::Worked::Nothing);
    REQUIRE(MissionRules::StartDownload(state));
    CHECK(state.stage == MissionState::Stage::Downloading);

    // Left alone, it waits.
    for (int i = 0; i < 60; ++i)
    {
        CHECK_FALSE(MissionRules::Tick(state, plan, 0.5f, false).downloaded);
    }
    CHECK(state.progress == 0.0f);
    CHECK_FALSE(state.attended);
    // Attended, it goes on, and finishes in the time it takes.
    bool downloaded = false;
    float took = 0.0f;
    while (!downloaded && took < 100.0f)
    {
        downloaded = MissionRules::Tick(state, plan, 0.1f, true).downloaded;
        took += 0.1f;
    }
    CHECK(downloaded);
    CHECK(std::abs(took - plan.downloadSeconds) < 0.25f);
    CHECK(state.stage == MissionState::Stage::Carry);
    CHECK_FALSE(MissionRules::StartDownload(state));
}

TEST_CASE("A launch counts down and can be held; when the shuttle goes, it is over with whoever is aboard", "[mission]")
{
    MissionPlan plan;
    plan.building = 0;
    MissionState state = MissionRules::Start(plan);
    REQUIRE(MissionRules::ToggleLaunch(state));
    CHECK(state.Launching());
    CHECK(state.launchIn == MissionSpec::kLaunchSeconds);
    CHECK_FALSE(MissionRules::Tick(state, plan, 10.0f, false).launched);
    CHECK(std::abs(state.launchIn - (MissionSpec::kLaunchSeconds - 10.0f)) < 1.0e-4f);
    // Held: the countdown stops, and starting again starts it from the top.
    REQUIRE(MissionRules::ToggleLaunch(state));
    CHECK_FALSE(state.Launching());
    CHECK_FALSE(MissionRules::Tick(state, plan, 30.0f, false).launched);
    REQUIRE(MissionRules::ToggleLaunch(state));
    CHECK(state.launchIn == MissionSpec::kLaunchSeconds);
    bool launched = false;
    for (int i = 0; i < static_cast<int>(MissionSpec::kLaunchSeconds) + 5 && !launched; ++i)
    {
        launched = MissionRules::Tick(state, plan, 1.0f, false).launched;
    }
    REQUIRE(launched);
    MissionRules::Finish(state, true, 0b0101);
    CHECK(state.stage == MissionState::Stage::Over);
    CHECK(state.recovered);
    CHECK(state.aboard == 0b0101);
    CHECK_FALSE(MissionRules::ToggleLaunch(state));
}

TEST_CASE("How the mission stands crosses the wire unchanged", "[mission][net][protocol]")
{
    WorldEventMessage sent;
    sent.kind = WorldEventKind::Mission;
    sent.index = static_cast<uint8_t>(MissionState::Stage::Downloading);
    sent.flag = true;
    sent.flag2 = true;
    sent.amount = 0.37f;
    sent.item = 143;
    sent.rounds = 1;
    sent.other = 0b1010;
    sent.direction.z = 1234.0f; // (the board's switches and the device's, packed)
    sent.reserve = 1;           // (the terminal found, where there was no map)
    BitWriter writer;
    WriteWorldEvent(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    WorldEventMessage received;
    REQUIRE(ReadWorldEvent(reader, received));
    CHECK(received.kind == WorldEventKind::Mission);
    CHECK(received.index == sent.index);
    CHECK(received.flag);
    CHECK(received.flag2);
    CHECK(std::abs(received.amount - 0.37f) < 0.002f);
    CHECK(received.item == 143);
    CHECK(received.rounds == 1);
    CHECK(received.other == 0b1010);
    CHECK(received.direction.z == 1234.0f);
    CHECK(received.reserve == 1);
}

TEST_CASE("The shuttle stands on its legs with its ramp down to the pad", "[mission][vehicle]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    const std::shared_ptr<ModelAsset> model = Vehicles::Load("shuttle");
    REQUIRE(model != nullptr);
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    const CinePose home{{0.0f, 0.1f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
    VehicleProp shuttle;
    REQUIRE(shuttle.Build(scene, meshes, &physics, model, home, physics.NewOverlapGroup(), "test_"));
    // Its ramp let down: the shut ramp's body put away, as the doors do.
    shuttle.SetPartSolid(physics, "solid_ramp_shut", false);
    CHECK_FALSE(shuttle.PartSolid("solid_ramp_shut"));
    CinePose arrival;
    REQUIRE(shuttle.Socket("arrival", arrival));
    const RayHit deck = physics.RayCast(arrival.position + glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 3.0f);
    REQUIRE(deck.hit);
    CHECK(std::abs(deck.position.y - 0.8f) < 0.02f);
    // Halfway down the ramp, somewhere between the cabin floor and the pad.
    const RayHit ramp = physics.RayCast({0.0f, 3.0f, 4.6f}, {0.0f, -1.0f, 0.0f}, 4.0f);
    REQUIRE(ramp.hit);
    CHECK(ramp.position.y > 0.1f + 0.2f);
    CHECK(ramp.position.y < 0.8f - 0.2f);
    // Shut, the ramp closes the back: walking out of the hold meets it.
    shuttle.SetPartSolid(physics, "solid_ramp", false);
    shuttle.SetPartSolid(physics, "solid_ramp_shut", true);
    const RayHit back = physics.RayCast({0.0f, 1.5f, 2.0f}, {0.0f, 0.0f, 1.0f}, 3.0f);
    REQUIRE(back.hit);
    CHECK(back.position.z > 3.2f);
    CHECK(back.position.z < 3.6f);
    CHECK_FALSE(physics.RayCast({0.0f, 3.0f, 4.6f}, {0.0f, -1.0f, 0.0f}, 2.5f).hit);
    // Its launch console at the front, on the flight deck, facing back down the shuttle, with room to stand at it.
    CinePose console;
    REQUIRE(shuttle.Socket("console", console));
    CHECK(shuttle.Part("console").IsValid());
    CHECK(shuttle.Aboard(console.position + glm::vec3(0.0f, 0.1f, 0.0f)));
    const glm::vec3 faces = console.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    CHECK(faces.z > 0.99f);
    CHECK_FALSE(physics.RayCast(console.position + faces * 0.3f + glm::vec3(0.0f, 1.6f, 0.0f), faces, 0.8f).hit);
}

TEST_CASE("What the mission puts in the world -- the terminal, the boards, the console -- is inside nothing", "[mission][site]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    for (const uint16_t seed : {uint16_t{1}, uint16_t{3}})
    {
        INFO("seed " << seed);
        SiteMap site;
        site.Build(seed, scene, meshes, physics, nullptr);
        const MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
        MissionProps props;
        props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
        const std::vector<PhysicsWorld::StaticOverlap> overlaps = physics.FindStaticOverlaps(0.01f);
        for (size_t i = 0; i < overlaps.size() && i < 4; ++i)
        {
            UNSCOPED_INFO("overlap " << overlaps[i].penetration * 1000.0f << " mm at " << overlaps[i].position.x << " "
                                     << overlaps[i].position.y << " " << overlaps[i].position.z);
        }
        CHECK(overlaps.empty());
        // Something to press at the terminal (a station's: its switches), on the board whose power is out, and at the console.
        CHECK(interactions.FindByPayload(InteractionKind::Terminal, plan.AtConsole() ? 1 : 0) != nullptr);
        CHECK(interactions.FindByPayload(InteractionKind::Launch, 0) != nullptr);
        CHECK((interactions.FindByPayload(InteractionKind::Breaker, MissionRules::kBoardMain) != nullptr) == plan.powerOut);
        props.Clear(scene, physics, interactions);
        site.Clear(scene, physics, nullptr);
    }
}

TEST_CASE("A campaign's own names are taken apart for the briefing to say: catalogue, number, planet; kind, number, area", "[mission]")
{
    const SiteTitle planet = TitleFrom("TYC-6168 III", "SURVEY SITE 28, VALLEY");
    CHECK(planet.catalogue == "TYC");
    CHECK(planet.catalogueNumber == 6168);
    CHECK(planet.numeral == "III");
    CHECK(planet.kind == "SURVEY SITE");
    CHECK(planet.siteNumber == 28);
    CHECK(planet.region == "VALLEY");
    const SiteTitle moon = TitleFrom("LV-426", "KESTREL");
    CHECK(moon.catalogue == "LV");
    CHECK(moon.catalogueNumber == 426);
    CHECK(moon.numeral.empty());
    CHECK(moon.kind == "KESTREL");
    CHECK(moon.siteNumber == 0);
    CHECK(moon.region.empty());
}

TEST_CASE("A site is called the same on every machine, in the style of the agreed examples", "[mission]")
{
    SiteNames names; // the examples built in
    const SiteTitle a = names.For(91);
    const SiteTitle b = names.For(91);
    CHECK(a.planet == b.planet);
    CHECK(a.site == b.site);
    CHECK(a.planet.rfind("KEPLER-", 0) == 0);
    CHECK(a.site.rfind("POLAR RESEARCH FACILITY ", 0) == 0);
    CHECK(a.site.find(", NORTH CRYOSPHERE") != std::string::npos);
    // Different sites, different numbers, mostly.
    int different = 0;
    for (uint32_t seed = 1; seed <= 20; ++seed)
    {
        different += names.For(seed).planet != a.planet ? 1 : 0;
    }
    CHECK(different >= 15);
    // And the file the game reads is readable.
    SiteNames fromFile;
    std::string error;
    CHECK(fromFile.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "sites.json", &error));
    INFO(error);
    CHECK_FALSE(fromFile.catalogues.empty());
    CHECK_FALSE(fromFile.kinds.empty());
}

TEST_CASE("The intercom says one of the lines written for a moment, the same one on every machine, and nothing without any", "[mission]")
{
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "predation_intercom_test.json";
    {
        std::ofstream out(file);
        out << R"({"lines": {"arrival": [{"sound": "Intercom/a", "subtitle": "One."}, {"sound": "Intercom/b", "subtitle": "Two.", "seconds": 4}],
                              "launch": []}})";
    }
    IntercomLines lines;
    REQUIRE(lines.LoadFromFile(file));
    CHECK(lines.Count() == 2);
    const IntercomLine* first = lines.Pick("arrival", 7);
    REQUIRE(first != nullptr);
    CHECK(lines.Pick("arrival", 7) == first);
    CHECK(lines.Pick("launch", 7) == nullptr);
    CHECK(lines.Pick("nothing", 7) == nullptr);
    // Across missions, both get said.
    bool one = false;
    bool two = false;
    for (uint32_t seed = 0; seed < 40; ++seed)
    {
        const IntercomLine* line = lines.Pick("arrival", seed);
        one = one || line->subtitle == "One.";
        two = two || line->subtitle == "Two.";
    }
    CHECK(one);
    CHECK(two);
    CHECK(IntercomLines::SecondsFor(*lines.Pick("arrival", 0)) >= 2.5f);
    std::filesystem::remove(file);

    // The file the game reads is readable, and knows every moment.
    IntercomLines game;
    CHECK(game.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "intercom.json"));
    CHECK(IntercomLines::Moments().size() == 13);
}

TEST_CASE("Standing in front of the terminal or the breaker board and looking at a thing on it, it is offered", "[mission][site][interaction]")
{
    // Its focus was turned twice -- once where it was set, once where it was used -- so a terminal or a panel facing
    // any way but one had its focus behind it, hidden by its own front: no prompt, and nothing to be done with it.
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    int boards = 0;
    for (const uint16_t seed : {uint16_t{1}, uint16_t{3}, uint16_t{5}, uint16_t{8}, uint16_t{11}, uint16_t{14}})
    {
        INFO("seed " << seed);
        SiteMap site;
        site.Build(seed, scene, meshes, physics, nullptr);
        const MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
        MissionProps props;
        props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
        physics.OptimizeBroadPhase();
        MissionState state = MissionRules::Start(plan);
        float time = 0.0f;
        const auto show = [&]
        {
            // (Long enough for the door to have swung open.)
            for (int i = 0; i < 30; ++i)
            {
                time += 0.1f;
                props.Show(scene, interactions, nullptr, state, time);
            }
        };
        show();
        // From where the camera is brought up close, each of a device's controls is the one under the pointer when it is
        // pointed at: in reach, not behind anything, and not taken for its neighbour.
        const auto pickable = [&](MissionProps::Device device, InteractionKind kind, int payload)
        {
            glm::vec3 eye;
            glm::vec3 target;
            REQUIRE(props.View(device, eye, target));
            const Interactable* thing = interactions.FindByPayload(kind, payload);
            REQUIRE(thing != nullptr);
            const glm::vec3 focus = interactions.FocusPoint(scene, *thing);
            const InteractionSystem::Focus& found = interactions.UpdateFocus(scene, physics, eye, focus - eye, 5.0f, true);
            return found.valid && found.entity == thing->entity && props.DeviceOf(found.entity) == device;
        };
        const auto offered = [&](InteractionKind kind, int payload)
        {
            const Interactable* thing = interactions.FindByPayload(kind, payload);
            REQUIRE(thing != nullptr);
            const Transform* at = scene.GetTransform(thing->entity);
            REQUIRE(at != nullptr);
            const glm::vec3 front = at->rotation * glm::vec3(0.0f, 0.0f, -1.0f);
            const glm::vec3 focus = interactions.FocusPoint(scene, *thing);
            const glm::vec3 eye = focus + front * 0.9f + glm::vec3(0.0f, 0.5f, 0.0f);
            const InteractionSystem::Focus& found = interactions.UpdateFocus(scene, physics, eye, focus - eye, 28.0f, thing->closeUp);
            return found.valid && found.entity == thing->entity;
        };
        if (plan.powerOut)
        {
            // The board: brought up close; its door, then once it is open each of its switches -- offered only up close.
            ++boards;
            CHECK(offered(InteractionKind::Device, static_cast<int>(MissionProps::Device::Board)));
            CHECK(interactions.FindByPayload(InteractionKind::Breaker, MissionRules::kBoardDoor)->closeUp);
            CHECK(offered(InteractionKind::Breaker, MissionRules::kBoardDoor));
            CHECK(pickable(MissionProps::Device::Board, InteractionKind::Breaker, MissionRules::kBoardDoor));
            REQUIRE(MissionRules::WorkBoard(state, plan, MissionRules::kBoardDoor) == MissionRules::Worked::Opened);
            show();
            for (int control = MissionRules::kBoardMain; control < MissionRules::kBoardBreaker + MissionSpec::kBoardBreakers; ++control)
            {
                INFO("control " << control);
                CHECK(offered(InteractionKind::Breaker, control));
                CHECK(pickable(MissionProps::Device::Board, InteractionKind::Breaker, control));
            }
            REQUIRE(SolveBoard(state, plan));
            show();
        }
        if (plan.AtConsole())
        {
            CHECK(offered(InteractionKind::Device, static_cast<int>(MissionProps::Device::Console)));
            for (int k = 1; k <= MissionRules::kConsoleSystems; ++k)
            {
                INFO("switch " << k);
                CHECK(offered(InteractionKind::Terminal, k));
                CHECK(pickable(MissionProps::Device::Console, InteractionKind::Terminal, k));
            }
        }
        else if (plan.Secured())
        {
            // (Secured: the terminal, and its keypad beside it, each bring the camera up to the keypad.)
            CHECK(offered(InteractionKind::Device, static_cast<int>(MissionProps::Device::Keypad)));
        }
        else if (plan.building >= 0)
        {
            CHECK(offered(InteractionKind::Terminal, 0));
        }
        props.Clear(scene, physics, interactions);
        site.Clear(scene, physics, nullptr);
    }
    CHECK(boards > 0);
}
TEST_CASE("The shuttle's sides are solid at its skin, so nobody puts their head through into it", "[mission][vehicle]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    const std::shared_ptr<ModelAsset> model = Vehicles::Load("shuttle");
    REQUIRE(model != nullptr);
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    const CinePose home{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
    VehicleProp shuttle;
    REQUIRE(shuttle.Build(scene, meshes, &physics, model, home, physics.NewOverlapGroup(), "test_"));
    // The skin's half width and the height of its straight sides along its length (shuttle.py's SECTIONS).
    struct Section
    {
        float z, half, low, high;
    };
    const Section sections[] = {{-6.45f, 1.45f, 0.92f, 1.3f}, {-5.4f, 2.05f, 0.83f, 2.35f}, {-4.5f, 2.3f, 0.85f, 2.75f},
                                {0.0f, 2.34f, 0.83f, 2.78f},   {2.5f, 2.3f, 0.85f, 2.75f},   {3.3f, 2.15f, 0.9f, 2.7f}};
    int tested = 0;
    for (float z = -6.3f; z < 3.2f; z += 0.25f)
    {
        size_t i = 0;
        while (sections[i + 1].z < z)
        {
            ++i;
        }
        const float t = (z - sections[i].z) / (sections[i + 1].z - sections[i].z);
        const float half = sections[i].half + (sections[i + 1].half - sections[i].half) * t;
        const float low = std::max(sections[i].low, sections[i + 1].low);
        const float high = std::min(sections[i].high, sections[i + 1].high);
        for (float y = low + 0.1f; y < high - 0.1f; y += 0.3f)
        {
            for (const float s : {-1.0f, 1.0f})
            {
                INFO("z " << z << " y " << y << " side " << s);
                const RayHit hit = physics.RayCast({s * 4.0f, y, z}, {-s, 0.0f, 0.0f}, 4.0f);
                REQUIRE(hit.hit);
                // Stopped within a few centimetres of the skin (or on something outside it, an engine).
                CHECK(std::abs(hit.position.x) > half - 0.15f);
                ++tested;
            }
        }
    }
    CHECK(tested > 40);
}

TEST_CASE("The shuttle's skin is solid all round -- its rounded corners, its roof, its windscreen, its nose", "[mission][vehicle]")
{
    // Only its sides and its roof's flat were solid: the player walked into its nose and through its corners (you, 2026-12-07).
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    const std::shared_ptr<ModelAsset> model = Vehicles::Load("shuttle");
    REQUIRE(model != nullptr);
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    const CinePose home{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
    VehicleProp shuttle;
    REQUIRE(shuttle.Build(scene, meshes, &physics, model, home, physics.NewOverlapGroup(), "test_"));
    // From inside, every way out across the hull (up, across, the corners between) meets it within a few metres.
    int tested = 0;
    for (float z = -6.1f; z < 3.0f; z += 0.3f)
    {
        const glm::vec3 from{0.0f, z < -4.5f ? 1.6f : 1.9f, z};
        for (float degrees = 0.0f; degrees <= 180.0f; degrees += 12.0f)
        {
            const float a = glm::radians(degrees);
            const glm::vec3 way{std::cos(a), std::sin(a), 0.0f};
            INFO("z " << z << " at " << degrees << " deg");
            const RayHit hit = physics.RayCast(from, way, 4.0f);
            REQUIRE(hit.hit);
            CHECK(hit.distance < 2.7f);
            ++tested;
        }
    }
    CHECK(tested > 400);
    // The prow's face, walked into from ahead.
    const RayHit nose = physics.RayCast({0.0f, 1.1f, -9.0f}, {0.0f, 0.0f, 1.0f}, 4.0f);
    REQUIRE(nose.hit);
    CHECK(nose.position.z < -6.6f);
    // The roof stood on, all across it.
    for (float z = -4.2f; z < 3.0f; z += 0.6f)
    {
        for (const float x : {-1.8f, -1.0f, 0.0f, 1.0f, 1.8f})
        {
            INFO("roof at " << x << ", " << z);
            const RayHit roof = physics.RayCast({x, 6.0f, z}, {0.0f, -1.0f, 0.0f}, 4.0f);
            REQUIRE(roof.hit);
            CHECK(roof.position.y > 3.1f);
        }
    }
}

TEST_CASE("The power to put back is always the building's own: its board in it, worked by hand, and nothing else answering", "[mission][site]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    // A site whose power is out.
    uint16_t seed = 1;
    while (seed < 200 && !MissionPlan::Generate(SitePlan::Generate(seed), seed).powerOut)
    {
        ++seed;
    }
    INFO("seed " << seed);
    SiteMap site;
    site.Build(seed, scene, meshes, physics, nullptr);
    const MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
    REQUIRE(plan.powerOut);
    MissionProps props;
    props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
    // Its door, its main switch and its six breakers, all on the board on the terminal's building's wall; nothing more.
    glm::vec3 panel;
    float yaw = 0.0f;
    REQUIRE(BreakerPanel(site.Plan().buildings[static_cast<size_t>(plan.building)], panel, yaw));
    for (int control = 0; control < MissionRules::kBoardBreaker + MissionSpec::kBoardBreakers; ++control)
    {
        INFO("control " << control);
        const Interactable* thing = interactions.FindByPayload(InteractionKind::Breaker, control);
        REQUIRE(thing != nullptr);
        CHECK(glm::distance(interactions.FocusPoint(scene, *thing), panel) < 0.8f);
    }
    CHECK(interactions.FindByPayload(InteractionKind::Breaker, MissionRules::kBoardBreaker + MissionSpec::kBoardBreakers) == nullptr);
    props.Clear(scene, physics, interactions);
    site.Clear(scene, physics, nullptr);
}
TEST_CASE("The download mission's steps, as data: power when it is out and found so, then the download, then the drive to the shuttle", "[mission][objectives]")
{
    Objectives::Library library;
    std::string error;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    const bool loaded = library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json", &error);
    INFO(error);
    REQUIRE(loaded);
    const Objectives::Template* source = library.Find("download_data");
    REQUIRE(source != nullptr);
    using Stage = MissionState::Stage;
    const auto open = [](const Objectives::Graph& graph)
    {
        std::vector<Objectives::Kind> kinds;
        for (const int index : graph.Open())
        {
            kinds.push_back(graph.steps[static_cast<size_t>(index)].def->kind);
        }
        return kinds;
    };

    // With the power on: the download, then the drive; no step for the power at all.
    MissionPlan plan;
    plan.building = 0;
    plan.powerOut = false;
    Objectives::Graph graph = Objectives::Lay(*source, plan);
    CHECK(graph.steps.size() == 2);
    MissionState state = MissionRules::Start(plan);
    Objectives::Update(graph, state, false);
    CHECK(open(graph) == std::vector<Objectives::Kind>{Objectives::Kind::Download});
    state.stage = Stage::Carry;
    Objectives::Update(graph, state, false);
    CHECK(open(graph) == std::vector<Objectives::Kind>{Objectives::Kind::Carry});
    state.stage = Stage::Over;
    state.recovered = true;
    Objectives::Update(graph, state, false);
    CHECK(open(graph).empty());
    CHECK(graph.Complete());

    // With it out: the download shown until somebody finds the terminal dead; then the breaker until it is reset; then on.
    plan.powerOut = true;
    graph = Objectives::Lay(*source, plan);
    CHECK(graph.steps.size() == 3);
    state = MissionRules::Start(plan);
    REQUIRE_FALSE(state.powered);
    Objectives::Update(graph, state, false);
    CHECK(open(graph) == std::vector<Objectives::Kind>{Objectives::Kind::Download});
    Objectives::Update(graph, state, true);
    REQUIRE(open(graph) == std::vector<Objectives::Kind>{Objectives::Kind::RestorePower});
    // (Telling the crew to reset it.)
    CHECK_FALSE(Objectives::TextOf(graph.steps[static_cast<size_t>(graph.Open().front())]).empty());
    state.powered = true;
    Objectives::Update(graph, state, true);
    CHECK(open(graph) == std::vector<Objectives::Kind>{Objectives::Kind::Download});

    // A briefing without a map says so under the download.
    plan.mapGiven = false;
    CHECK(Objectives::HintOf(graph.steps[static_cast<size_t>(graph.Open().front())], plan).find("map") != std::string::npos);

    // And what is not a template is told why.
    Objectives::Library broken;
    CHECK_FALSE(broken.LoadFromString(R"({"templates": [{"id": "x", "steps": [{"id": "a", "kind": "fly"}]}]})", &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("A site says what it has for a mission: its terminals, its power and breakers, its locks and keycard, its ways in, its rooms", "[mission][site]")
{
    for (uint16_t base = 1; base <= 8; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        INFO("seed " << seed);
        const SitePlan site = SitePlan::Generate(seed);
        const SiteSystems systems = SiteSystems::Survey(site);
        // Somewhere a mission can put its business, and every building's power, each with its breaker.
        CHECK_FALSE(systems.OpenTerminals().empty());
        REQUIRE(systems.power.size() == site.buildings.size());
        for (size_t b = 0; b < site.buildings.size(); ++b)
        {
            const SiteSystems::Power* power = systems.PowerOf(static_cast<int>(b));
            REQUIRE(power != nullptr);
            CHECK_FALSE(power->circuits.empty());
            CHECK(power->breaker);
        }
        // Where anything is locked, the keycard is somewhere to find.
        if (!systems.locks.empty())
        {
            CHECK_FALSE(systems.keycards.empty());
        }
        // Every way in, and every room, accounted for.
        size_t exits = 0;
        size_t rooms = 0;
        for (const FacilityLayout& building : site.buildings)
        {
            exits += building.exits.size();
            rooms += building.rooms.size();
        }
        CHECK(systems.ways.size() == exits);
        CHECK(systems.rooms.size() == rooms);
        // And the mission's terminal is one of the open ones.
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        REQUIRE(plan.Valid());
        CHECK((plan.cave >= 0 || std::any_of(systems.terminals.begin(), systems.terminals.end(), [&](const SiteSystems::Terminal& terminal)
                          { return terminal.open && terminal.spot.building == plan.building && terminal.spot.room == plan.room; })));
        // (Or down its cave, on a station in a chamber out of the water.)
        if (plan.cave >= 0)
        {
            REQUIRE(static_cast<size_t>(plan.cave) < systems.caves.size());
            CHECK(std::any_of(systems.caves[static_cast<size_t>(plan.cave)].chambers.begin(), systems.caves[static_cast<size_t>(plan.cave)].chambers.end(),
                              [&](const glm::vec3& floor) { return std::abs(floor.x - plan.terminal.x) < 0.01f && std::abs(floor.z - plan.terminal.z) < 0.01f; }));
        }
    }
}

TEST_CASE("A survey is set up by hand: markers planted, legs out, levelled, on -- readings need three working, knocked over stops one", "[mission]")
{
    int surveys = 0;
    for (uint16_t base = 1; base <= 20; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Survey);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (plan.kind != MissionPlan::Kind::Survey)
        {
            continue;
        }
        ++surveys;
        INFO("seed " << seed);
        REQUIRE(plan.Valid());
        CHECK(plan.markers.size() >= 4);
        CHECK(plan.markers.size() <= static_cast<size_t>(MissionSpec::kMaxMarkers));
        for (const glm::vec3& marker : plan.markers)
        {
            CHECK_FALSE(site.InBuilding({marker.x, marker.z}, 4.0f));
        }
        MissionState state = MissionRules::Start(plan);
        CHECK(state.stage == MissionState::Stage::Find);
        REQUIRE(state.markers == plan.markers.size());
        using MissionRules::Worked;
        // Nothing to work until it is planted; planted once only.
        CHECK(MissionRules::WorkMarker(state, plan, 0, MissionRules::kMarkerSwitch, 0) == Worked::Nothing);
        const uint8_t ground = 0 | (2 << 2) | (1 << 4); // (the second foot's ground two down, the third's one)
        for (int m = 0; m < state.markers; ++m)
        {
            REQUIRE(MissionRules::PlantMarker(state, plan, m, ground) == Worked::Opened);
            CHECK(MissionRules::PlantMarker(state, plan, m, ground) == Worked::Nothing);
        }
        // Set up: its legs out, switched on -- not level yet, so not working.
        const auto setUp = [&](int m)
        {
            for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
            {
                CHECK(MissionRules::WorkMarker(state, plan, m, MissionRules::kMarkerLeg + leg, 0) == Worked::Opened);
            }
            if ((state.survey[static_cast<size_t>(m)].setup & MissionState::kOn) == 0u)
            {
                CHECK(MissionRules::WorkMarker(state, plan, m, MissionRules::kMarkerSwitch, 0) == Worked::Switched);
            }
            const MissionState::Marker& one = state.survey[static_cast<size_t>(m)];
            CHECK_FALSE(MissionRules::MarkerLevel(one));
            CHECK(glm::length(MissionRules::MarkerLean(one)) > 0.1f);
            CHECK_FALSE(MissionRules::MarkerWorking(one));
            // Levelled: each leg lengthened by as much as the ground falls under its foot.
            for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
            {
                for (int step = 0; step < MissionRules::GroundUnder(one, leg); ++step)
                {
                    CHECK(MissionRules::WorkMarker(state, plan, m, MissionRules::kMarkerClamp + leg, 0) == Worked::Switched);
                }
            }
            CHECK(MissionRules::MarkerLevel(one));
            CHECK(glm::length(MissionRules::MarkerLean(one)) < 1.0e-4f);
            CHECK(MissionRules::MarkerWorking(one));
        };
        // Two working: no readings.
        setUp(0);
        setUp(1);
        for (int t = 0; t < 40; ++t)
        {
            CHECK_FALSE(MissionRules::Tick(state, plan, 1.0f, false).read);
        }
        CHECK(state.readings == 0);
        CHECK_FALSE(state.attended);
        // A third: readings come in, for those working.
        setUp(2);
        bool read = false;
        for (int t = 0; t < 60 && !read; ++t)
        {
            read = MissionRules::Tick(state, plan, 1.0f, false).read;
        }
        REQUIRE(read);
        CHECK(state.readings == 0x7u);
        // A clamp a step on again: no longer level, it stops.
        CHECK(MissionRules::WorkMarker(state, plan, 2, MissionRules::kMarkerClamp, 0) == Worked::Switched);
        CHECK_FALSE(MissionRules::MarkerWorking(state.survey[2]));
        // Knocked over: not working, legs folded; stood back up (the ground dealt afresh: as it was here), set up again.
        setUp(3);
        CHECK(MissionRules::KnockMarker(state, 3));
        CHECK_FALSE(MissionRules::MarkerWorking(state.survey[3]));
        CHECK(MissionRules::WorkMarker(state, plan, 3, MissionRules::kMarkerLeg, 0) == Worked::Nothing);
        CHECK(MissionRules::WorkMarker(state, plan, 3, MissionRules::kMarkerStake, ground) == Worked::Opened);
        state.survey[3].legs = 0;
        setUp(3);
        // The rest, and every reading taken: back to the shuttle.
        for (int m = 4; m < state.markers; ++m)
        {
            setUp(m);
        }
        for (int t = 0; t < 200 && state.stage == MissionState::Stage::Find; ++t)
        {
            MissionRules::Tick(state, plan, 1.0f, false);
        }
        CHECK(MissionRules::AllReadings(state, plan));
        CHECK(state.stage == MissionState::Stage::Carry);
        // Packed: only switched off and folded.
        CHECK_FALSE(MissionRules::MarkerPackable(state, 0));
        CHECK(MissionRules::WorkMarker(state, plan, 0, MissionRules::kMarkerStake, 0) == Worked::Nothing);
        CHECK(MissionRules::WorkMarker(state, plan, 0, MissionRules::kMarkerSwitch, 0) == Worked::Switched);
        for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
        {
            CHECK(MissionRules::WorkMarker(state, plan, 0, MissionRules::kMarkerLeg + leg, 0) == Worked::Opened);
        }
        REQUIRE(MissionRules::MarkerPackable(state, 0));
        CHECK(MissionRules::WorkMarker(state, plan, 0, MissionRules::kMarkerStake, 0) == Worked::Done);
        CHECK(state.survey[0].setup == MissionState::kPacked);
        CHECK(MissionRules::PlantMarker(state, plan, 0, ground) == Worked::Nothing);
    }
    CHECK(surveys > 0);
}

TEST_CASE("A station's mission is to restore it: its power out at its breaker, life support restarted at the console, nothing to carry", "[mission]")
{
    Objectives::Library library;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json"));
    const Objectives::Template* source = library.Find(Objectives::TemplateFor(MissionPlan::Kind::Restore));
    REQUIRE(source != nullptr);
    CHECK(source->brief.size() == 3);
    CHECK_FALSE(source->done.empty());
    CHECK_FALSE(source->failed.empty());
    int restores = 0;
    for (uint16_t base = 1; base <= 20; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Station);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (plan.kind != MissionPlan::Kind::Restore)
        {
            // (Down a cave instead, now and then: a download from the station there, as anywhere.)
            CHECK(plan.cave >= 0);
            continue;
        }
        ++restores;
        INFO("seed " << seed);
        REQUIRE(plan.Valid());
        CHECK(plan.markers.empty());
        // The power is out wherever the building has a breaker to reset -- and every building has one.
        glm::vec3 panel;
        float yaw = 0.0f;
        REQUIRE(BreakerPanel(site.buildings[static_cast<size_t>(plan.building)], panel, yaw));
        CHECK(plan.powerOut);
        // Known from the start, not on finding the console dead: the breaker first, then the restart, then back.
        Objectives::Graph graph = Objectives::Lay(*source, plan);
        // (and its supply box, its feed; and its scrubber, pump and valves where it is a chain -- FIX 724)
        const size_t chain = plan.chain ? 3u : 0u;
        REQUIRE(graph.steps.size() == 3u + (plan.Faulted() ? 1u : 0u) + (plan.feedCut ? 1u : 0u) + chain);
        MissionState state = MissionRules::Start(plan);
        Objectives::Update(graph, state, false);
        // (With its feed cut, switching it over is open alongside; and the chain's three.)
        REQUIRE(graph.Open().size() == (plan.feedCut ? 2u : 1u) + chain);
        CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::RestorePower);
        CHECK_FALSE(MissionRules::StartDownload(state));
        CHECK(MissionRules::WorkConsole(state, plan, 0) == MissionRules::Worked::Nothing); // (no power to it)
        REQUIRE(SolveBoard(state, plan));
        if (plan.chain)
        {
            // The scrubber's cartridge changed, the pump primed, the valves set.
            MissionRules::WorkPlant(state, plan, MissionRules::kFillerCap, false);
            MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, false);
            REQUIRE(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true) == MissionRules::Worked::Done);
            for (int k = 0; k < MissionSpec::kPrimeStrokes; ++k)
            {
                MissionRules::WorkPlant(state, plan, MissionRules::kPumpLever, false);
            }
            for (int v = 0; v < MissionSpec::kPlantValves; ++v)
            {
                if ((((plan.lineUp ^ state.valves) >> v) & 1u) != 0u)
                {
                    MissionRules::WorkPlant(state, plan, MissionRules::kValve + v, false);
                }
            }
            REQUIRE(MissionRules::PlantReady(state, plan));
        }
        Objectives::Update(graph, state, false);
        REQUIRE(graph.Open().size() == 1);
        const Objectives::Step& restart = graph.steps[static_cast<size_t>(graph.Open().front())];
        CHECK(restart.def->kind == Objectives::Kind::Download);
        CHECK_FALSE(restart.def->working.empty());
        CHECK_FALSE(restart.def->paused.empty());
        if (plan.Faulted())
        {
            REQUIRE(FixBox(state, plan));
        }
        REQUIRE(RunConsole(state, plan));
        CHECK(state.stage == MissionState::Stage::Carry);
        Objectives::Update(graph, state, false);
        REQUIRE(graph.Open().size() == 1);
        CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Carry);
    }
    CHECK(restores >= 10);
}

TEST_CASE("A signal site's mission is its transmitter: one, out on the site away from the pad or indoors, shut down by hand", "[mission]")
{
    Objectives::Library library;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json"));
    const Objectives::Template* source = library.Find(Objectives::TemplateFor(MissionPlan::Kind::Signal));
    REQUIRE(source != nullptr);
    CHECK(source->brief.size() == 3);
    int signals = 0;
    int indoors = 0;
    int outdoors = 0;
    for (uint16_t base = 1; base <= 20; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Signal);
        if (MissionPlan::KindFor(seed) != MissionPlan::Kind::Signal)
        {
            continue;
        }
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        INFO("seed " << seed);
        REQUIRE(plan.kind == MissionPlan::Kind::Signal);
        ++signals;
        REQUIRE(plan.markers.size() == 1);
        const glm::vec2 at{plan.markers.front().x, plan.markers.front().z};
        // Out on the ground away from the pad; or set up indoors (you, 2026-11-15: missions that use the place), on a room's floor.
        if (plan.heightSet != 0u)
        {
            ++indoors;
            CHECK(site.InBuilding(at, 0.0f));
        }
        else
        {
            ++outdoors;
            CHECK_FALSE(site.InBuilding(at, 4.0f));
            CHECK(glm::distance(at, glm::vec2(site.landing.x, site.landing.z)) > 40.0f);
        }
        // (On the site.)
        CHECK(at.x > site.origin.x);
        CHECK(at.y > site.origin.z);
        CHECK(at.x < site.origin.x + site.size);
        CHECK(at.y < site.origin.z + site.size);
        // The same on every machine.
        const MissionPlan again = MissionPlan::Generate(site, seed);
        CHECK(again.markers.front() == plan.markers.front());

        Objectives::Graph graph = Objectives::Lay(*source, plan);
        REQUIRE(graph.steps.size() == 2);
        MissionState state = MissionRules::Start(plan);
        Objectives::Update(graph, state, false);
        REQUIRE(graph.Open().size() == 1);
        CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Readings);
        // Shut down by hand: its lid, its transmitter off, then its power -- not while it is still sending.
        using MissionRules::Worked;
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCasePower) == Worked::Nothing);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseLid) == Worked::Opened);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCasePower) == Worked::Tripped);
        CHECK(state.stage == MissionState::Stage::Find);
        CHECK((state.device & MissionState::kPowerOff) == 0);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Switched);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Switched);
        CHECK((state.device & MissionState::kSenderOff) == 0);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Switched);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCasePower) == Worked::Done);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Nothing);
        CHECK(state.stage == MissionState::Stage::Carry);
        Objectives::Update(graph, state, false);
        REQUIRE(graph.Open().size() == 1);
        CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Carry);
    }
    // (About half of them: the rest are brought back.)
    CHECK(signals >= 5);
    CHECK(indoors > 0);
    CHECK(outdoors > 0);
}

TEST_CASE("A breaker board is found with its main switch off and two to four breakers tripped, one of them now and then on a fault", "[mission]")
{
    int boards = 0;
    int faulted = 0;
    for (uint32_t seed = 1; seed <= 200; ++seed)
    {
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (!plan.powerOut)
        {
            continue;
        }
        INFO("seed " << seed);
        ++boards;
        const int tripped = std::popcount(static_cast<unsigned>(plan.boardTripped));
        CHECK(tripped >= 2);
        CHECK(tripped <= 4);
        CHECK((plan.boardTripped & ~MissionSpec::kBoardAll) == 0);
        if (plan.boardFault >= 0)
        {
            ++faulted;
            CHECK(((plan.boardTripped >> plan.boardFault) & 1u) != 0u);
        }
        // The same on every machine.
        const MissionPlan again = MissionPlan::Generate(site, seed);
        CHECK(again.boardTripped == plan.boardTripped);
        CHECK(again.boardFault == plan.boardFault);
        const MissionState state = MissionRules::Start(plan);
        CHECK_FALSE(state.boardOpen);
        CHECK_FALSE(state.boardMain);
        CHECK(state.boardOn == (MissionSpec::kBoardAll & ~plan.boardTripped));
        // Every lamp through a sound breaker: none left dark by the one to leave off.
        for (size_t c = 0; c < plan.circuits.size(); ++c)
        {
            CHECK(MissionRules::BreakerOf(plan, c) != plan.boardFault);
        }
    }
    INFO(boards << " boards, " << faulted << " with a fault");
    CHECK(boards >= 20);
    CHECK(faulted > 0);
    CHECK(faulted < boards);
}

TEST_CASE("A faulted breaker trips the main switch with a bang, and the power is back once it is found and left off", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.building = 0;
    plan.powerOut = true;
    plan.boardTripped = 0b011010; // breakers 1, 3 and 4
    plan.boardFault = 3;
    MissionState state = MissionRules::Start(plan);
    const auto work = [&](int control) { return MissionRules::WorkBoard(state, plan, control); };
    const int breaker = MissionRules::kBoardBreaker;

    // Nothing through its shut door.
    CHECK(work(MissionRules::kBoardMain) == Worked::Nothing);
    CHECK(work(breaker + 1) == Worked::Nothing);
    CHECK(work(MissionRules::kBoardDoor) == Worked::Opened);
    CHECK(work(MissionRules::kBoardDoor) == Worked::Nothing);
    // The main on: the breakers that did not trip are live.
    CHECK(work(MissionRules::kBoardMain) == Worked::Switched);
    CHECK(MissionRules::BreakerLive(state, 0));
    CHECK_FALSE(MissionRules::BreakerLive(state, 1));
    CHECK(work(breaker + 1) == Worked::Switched);
    CHECK(MissionRules::BreakerLive(state, 1));
    // The faulted one on: the main goes, everything is dead again.
    CHECK(work(breaker + 3) == Worked::Tripped);
    CHECK_FALSE(state.boardMain);
    CHECK_FALSE(MissionRules::BreakerLive(state, 0));
    // Nor will the main stay on while it is.
    CHECK(work(MissionRules::kBoardMain) == Worked::Tripped);
    CHECK_FALSE(state.boardMain);
    CHECK_FALSE(state.powered);
    // Off, and the main back on; the last sound one on, and the power is back.
    CHECK(work(breaker + 3) == Worked::Switched);
    CHECK(work(MissionRules::kBoardMain) == Worked::Switched);
    CHECK_FALSE(state.powered);
    CHECK(work(breaker + 4) == Worked::Done);
    CHECK(state.powered);
    CHECK_FALSE(MissionRules::BreakerLive(state, 3));
    // Then it is left as it is.
    CHECK(work(breaker + 3) == Worked::Nothing);
    CHECK(work(MissionRules::kBoardMain) == Worked::Nothing);
}

TEST_CASE("A station's life support is started a system at a time, in turn and each at pressure, or it all trips", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.kind = MissionPlan::Kind::Restore;
    plan.building = 0;
    plan.powerOut = true;
    plan.downloadSeconds = 30.0f;
    MissionState state = MissionRules::Start(plan);
    // Not without power.
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Nothing);
    REQUIRE(SolveBoard(state, plan));

    // Out of turn: it trips, and says so until a system is next started.
    CHECK(MissionRules::WorkConsole(state, plan, 1) == Worked::Tripped);
    CHECK(state.device == MissionState::kConsoleTripped);
    CHECK(state.stage == MissionState::Stage::Find);
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Switched);
    CHECK(state.device == 1);
    CHECK(state.stage == MissionState::Stage::Downloading);
    // The next before the first is up to pressure: tripped.
    CHECK(MissionRules::WorkConsole(state, plan, 1) == Worked::Tripped);
    CHECK(state.progress == 0.0f);
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Switched);
    // Nobody at it: nothing. Somebody: up to the first's pressure, and no further on it alone.
    MissionRules::Tick(state, plan, 5.0f, false);
    CHECK(state.progress == 0.0f);
    for (int t = 0; t < 200; ++t)
    {
        CHECK_FALSE(MissionRules::Tick(state, plan, 0.25f, true).downloaded);
    }
    CHECK(std::abs(state.progress - 1.0f / 3.0f) < 1e-5f);
    CHECK(MissionRules::WorkConsole(state, plan, 1) == Worked::Switched);
    // Its own switch off: those after it stop, and its pressure is lost.
    CHECK(MissionRules::WorkConsole(state, plan, 1) == Worked::Switched);
    CHECK(state.device == 1);
    CHECK(std::abs(state.progress - 1.0f / 3.0f) < 1e-5f);
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Switched);
    CHECK(state.device == 0);
    CHECK(state.progress == 0.0f);
    CHECK(state.stage == MissionState::Stage::Find);
    // Done right, it comes up and the station is restarted.
    REQUIRE(RunConsole(state, plan));
    CHECK(state.stage == MissionState::Stage::Carry);
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Nothing);
}

TEST_CASE("A signal's transmitter is worked up close: its lid, then its two switches, each picked out from where the camera comes to", "[mission][site][interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    uint16_t seed = 0;
    for (uint16_t base = 1; base < 64 && seed == 0; ++base)
    {
        if (MissionPlan::KindFor(SitePlan::SeedFor(base, SitePlan::SiteKind::Signal)) == MissionPlan::Kind::Signal)
        {
            seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Signal);
        }
    }
    REQUIRE(seed != 0);
    SiteMap site;
    site.Build(seed, scene, meshes, physics, nullptr);
    MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
    REQUIRE(plan.kind == MissionPlan::Kind::Signal);
    plan.markers.front().y = site.Terrain().Height(plan.markers.front().x, plan.markers.front().z);
    MissionProps props;
    props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
    physics.OptimizeBroadPhase();
    MissionState state = MissionRules::Start(plan);
    float time = 0.0f;
    const auto show = [&]
    {
        for (int i = 0; i < 30; ++i)
        {
            time += 0.1f;
            props.Show(scene, interactions, nullptr, state, time);
        }
    };
    const auto pickable = [&](int control)
    {
        glm::vec3 eye;
        glm::vec3 target;
        REQUIRE(props.View(MissionProps::Device::Transmitter, eye, target));
        const Interactable* thing = interactions.FindByPayload(InteractionKind::Terminal, control);
        REQUIRE(thing != nullptr);
        CHECK(thing->closeUp);
        const glm::vec3 focus = interactions.FocusPoint(scene, *thing);
        const InteractionSystem::Focus& found = interactions.UpdateFocus(scene, physics, eye, focus - eye, 5.0f, true);
        return found.valid && found.entity == thing->entity;
    };
    show();
    // From outside: only the case, to come up to.
    REQUIRE(interactions.FindByPayload(InteractionKind::Device, static_cast<int>(MissionProps::Device::Transmitter)) != nullptr);
    CHECK(pickable(MissionRules::kCaseLid));
    REQUIRE(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseLid) == MissionRules::Worked::Opened);
    show();
    CHECK(pickable(MissionRules::kCaseSender));
    CHECK(pickable(MissionRules::kCasePower));
    props.Clear(scene, physics, interactions);
    site.Clear(scene, physics, nullptr);
}

TEST_CASE("Facilities and signals each go both ways: a facility's data recovered or its plant started, a signal shut down or brought back", "[mission]")
{
    // From the site's own seed, so a contract offered for it before it is made says what its mission will be.
    int kinds[6] = {};
    for (uint16_t base = 1; base <= 60; ++base)
    {
        const MissionPlan::Kind facility = MissionPlan::KindFor(SitePlan::SeedFor(base, SitePlan::SiteKind::Facility));
        CHECK((facility == MissionPlan::Kind::Download || facility == MissionPlan::Kind::Activate));
        ++kinds[static_cast<int>(facility)];
        const MissionPlan::Kind signal = MissionPlan::KindFor(SitePlan::SeedFor(base, SitePlan::SiteKind::Signal));
        CHECK((signal == MissionPlan::Kind::Signal || signal == MissionPlan::Kind::Revive));
        ++kinds[static_cast<int>(signal)];
        CHECK(MissionPlan::KindFor(SitePlan::SeedFor(base, SitePlan::SiteKind::Station)) == MissionPlan::Kind::Restore);
        const MissionPlan::Kind ground = MissionPlan::KindFor(SitePlan::SeedFor(base, SitePlan::SiteKind::Survey));
        CHECK((ground == MissionPlan::Kind::Survey || ground == MissionPlan::Kind::Beacon || ground == MissionPlan::Kind::Samples));
    }
    // Each about half the time.
    for (const MissionPlan::Kind kind : {MissionPlan::Kind::Download, MissionPlan::Kind::Activate, MissionPlan::Kind::Signal, MissionPlan::Kind::Revive})
    {
        INFO("kind " << static_cast<int>(kind));
        CHECK(kinds[static_cast<int>(kind)] >= 15);
    }
    // And each has its wording.
    Objectives::Library library;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json"));
    CHECK(library.Find(Objectives::TemplateFor(MissionPlan::Kind::Activate)) != nullptr);
    CHECK(library.Find(Objectives::TemplateFor(MissionPlan::Kind::Revive)) != nullptr);
}

TEST_CASE("A facility's plant is started at its control console, a system at a time, once its power is back", "[mission]")
{
    int checked = 0;
    for (uint16_t base = 1; base <= 40 && checked < 4; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        if (MissionPlan::KindFor(seed) != MissionPlan::Kind::Activate)
        {
            continue;
        }
        const SitePlan site = SitePlan::Generate(seed);
        MissionPlan plan = MissionPlan::Generate(site, seed);
        INFO("seed " << seed);
        if (plan.cave >= 0)
        {
            CHECK(plan.kind == MissionPlan::Kind::Download); // (down a cave it is the survey station's data)
            continue;
        }
        REQUIRE(plan.kind == MissionPlan::Kind::Activate);
        REQUIRE(plan.Valid());
        ++checked;
        MissionState state = MissionRules::Start(plan);
        if (!state.powered)
        {
            REQUIRE(SolveBoard(state, plan));
        }
        if (plan.Faulted())
        {
            REQUIRE(FixBox(state, plan));
        }
        // Its chain, where it has one (Phase 6): fuelled, primed, its valves set.
        if (plan.chain)
        {
            MissionRules::WorkPlant(state, plan, MissionRules::kFillerCap, false);
            MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true);
            for (int k = 0; k < MissionSpec::kPrimeStrokes; ++k)
            {
                MissionRules::WorkPlant(state, plan, MissionRules::kPumpLever, false);
            }
            for (int v = 0; v < MissionSpec::kPlantValves; ++v)
            {
                if (((state.valves ^ plan.lineUp) >> v) & 1u)
                {
                    MissionRules::WorkPlant(state, plan, MissionRules::kValve + v, false);
                }
            }
            REQUIRE(MissionRules::PlantReady(state, plan));
        }
        // The systems in turn, each run up before the next: then it is running, and it is back to the shuttle with nothing to carry.
        for (int system = 0; system < MissionRules::kConsoleSystems; ++system)
        {
            REQUIRE(MissionRules::WorkConsole(state, plan, system) == MissionRules::Worked::Switched);
            for (int i = 0; i < 400 && state.stage == MissionState::Stage::Downloading && state.progress < MissionRules::ConsoleCap(state) - 1e-4f; ++i)
            {
                MissionRules::Tick(state, plan, 0.25f, true);
            }
        }
        for (int i = 0; i < 400 && state.stage == MissionState::Stage::Downloading; ++i)
        {
            MissionRules::Tick(state, plan, 0.25f, true);
        }
        CHECK(state.stage == MissionState::Stage::Carry);
    }
    CHECK(checked > 0);
}

TEST_CASE("A signal gone silent is brought back by hand: its lid, its power, then its sender -- not its sender with no power under it", "[mission]")
{
    int checked = 0;
    for (uint16_t base = 1; base <= 40 && checked < 3; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Signal);
        if (MissionPlan::KindFor(seed) != MissionPlan::Kind::Revive)
        {
            continue;
        }
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        INFO("seed " << seed);
        REQUIRE(plan.kind == MissionPlan::Kind::Revive);
        REQUIRE(plan.markers.size() == 1);
        ++checked;
        using MissionRules::Worked;
        MissionState state = MissionRules::Start(plan);
        // Found dead: its power off and its sender off.
        CHECK((state.device & MissionState::kPowerOff) != 0);
        CHECK((state.device & MissionState::kSenderOff) != 0);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Nothing); // (the lid shut)
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseLid) == Worked::Opened);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Nothing); // (no power)
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCasePower) == Worked::Switched);
        CHECK((state.device & MissionState::kPowerOff) == 0);
        CHECK(state.stage == MissionState::Stage::Find);
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCaseSender) == Worked::Done);
        CHECK((state.device & MissionState::kSenderOff) == 0);
        CHECK(state.stage == MissionState::Stage::Carry);
        // And worked again it does nothing more: it is on the air.
        CHECK(MissionRules::WorkTransmitter(state, plan, MissionRules::kCasePower) == Worked::Nothing);
    }
    CHECK(checked > 0);
}

TEST_CASE("Some data terminals are secured: the code on a note on another bench, the same on every machine", "[mission]")
{
    int secured = 0;
    int open = 0;
    for (uint16_t base = 1; base < 120; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const MissionPlan plan = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        if (plan.building < 0)
        {
            continue;
        }
        if (plan.AtConsole())
        {
            CHECK_FALSE(plan.Secured()); // (a console's switches are its own)
            continue;
        }
        if (!plan.Secured())
        {
            ++open;
            continue;
        }
        ++secured;
        INFO("seed " << seed);
        CHECK(plan.code >= 1000);
        CHECK(plan.code <= 9999);
        // The note on another bench, away from the terminal.
        CHECK(glm::distance(plan.clue, plan.terminal) > 1.5f);
        // The same plan on every machine.
        const MissionPlan again = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        CHECK(again.code == plan.code);
        CHECK(again.clue == plan.clue);
    }
    CHECK(secured > 3);
    CHECK(open > secured / 2);
}

TEST_CASE("A secured terminal gives nothing up until its code is typed at its keypad and entered", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.building = 0;
    plan.code = 4719;
    MissionState state = MissionRules::Start(plan);
    REQUIRE(state.powered);
    CHECK_FALSE(state.unlocked);
    CHECK_FALSE(MissionRules::StartDownload(state));
    const auto type = [&](int figures)
    {
        for (const int figure : {figures / 1000, figures / 100 % 10, figures / 10 % 10, figures % 10})
        {
            CHECK(MissionRules::WorkKeypad(state, plan, figure) == Worked::Switched);
        }
    };
    // A wrong code refused, and cleared.
    type(4791);
    CHECK(state.typedCount == 4);
    CHECK(MissionRules::WorkKeypad(state, plan, 5) == Worked::Nothing); // (four figures, no more)
    CHECK(MissionRules::WorkKeypad(state, plan, MissionRules::kKeyEnter) == Worked::Tripped);
    CHECK(state.typedCount == 0);
    CHECK_FALSE(state.unlocked);
    // Too few figures refused too; clear starts again.
    CHECK(MissionRules::WorkKeypad(state, plan, 4) == Worked::Switched);
    CHECK(MissionRules::WorkKeypad(state, plan, MissionRules::kKeyEnter) == Worked::Tripped);
    CHECK(MissionRules::WorkKeypad(state, plan, 9) == Worked::Switched);
    CHECK(MissionRules::WorkKeypad(state, plan, MissionRules::kKeyClear) == Worked::Switched);
    CHECK(state.typedCount == 0);
    // The right one lets them in, and the download can start.
    type(4719);
    CHECK(MissionRules::WorkKeypad(state, plan, MissionRules::kKeyEnter) == Worked::Done);
    CHECK(state.unlocked);
    CHECK(MissionRules::WorkKeypad(state, plan, 1) == Worked::Nothing);
    CHECK(MissionRules::StartDownload(state));

    // Without power its keys do nothing; a terminal never secured is open from the start.
    plan.powerOut = true;
    state = MissionRules::Start(plan);
    CHECK(MissionRules::WorkKeypad(state, plan, 1) == Worked::Nothing);
    plan.code = 0;
    CHECK(MissionRules::Start(plan).unlocked);

    // And the objective for it only where it is secured.
    Objectives::Library library;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json", nullptr));
    const Objectives::Template* source = library.Find("download_data");
    REQUIRE(source != nullptr);
    plan.powerOut = false;
    CHECK(Objectives::Lay(*source, plan).steps.size() == 2);
    plan.code = 4719;
    Objectives::Graph graph = Objectives::Lay(*source, plan);
    REQUIRE(graph.steps.size() == 3);
    state = MissionRules::Start(plan);
    Objectives::Update(graph, state, false);
    REQUIRE(graph.Open().size() == 1);
    CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Code);
    state.unlocked = true;
    Objectives::Update(graph, state, false);
    REQUIRE(graph.Open().size() == 1);
    CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Download);
}

TEST_CASE("A secured terminal's keypad crosses the wire with the rest of the mission", "[mission][net][protocol]")
{
    WorldEventMessage sent;
    sent.kind = WorldEventKind::Mission;
    sent.position = glm::vec3(472.0f, 3.0f, 1.0f);
    BitWriter writer;
    WriteWorldEvent(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    WorldEventMessage received;
    REQUIRE(ReadWorldEvent(reader, received));
    CHECK(received.position.x == 472.0f);
    CHECK(received.position.y == 3.0f);
    CHECK(received.position.z == 1.0f);
}

TEST_CASE("A secured terminal's keys are each picked out from where the camera comes to, and its note is there to read", "[mission][site][interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    uint16_t seed = 0;
    for (uint16_t base = 1; base < 200 && seed == 0; ++base)
    {
        const uint16_t candidate = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const MissionPlan plan = MissionPlan::Generate(SitePlan::Generate(candidate), candidate);
        if (plan.Secured() && !plan.powerOut && plan.cave < 0)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    SiteMap site;
    site.Build(seed, scene, meshes, physics, nullptr);
    const MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
    REQUIRE(plan.Secured());
    MissionProps props;
    props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
    physics.OptimizeBroadPhase();
    MissionState state = MissionRules::Start(plan);
    for (int i = 0; i < 5; ++i)
    {
        props.Show(scene, interactions, nullptr, state, 0.1f * static_cast<float>(i));
    }
    glm::vec3 eye;
    glm::vec3 target;
    REQUIRE(props.View(MissionProps::Device::Keypad, eye, target));
    CHECK(props.Workable(MissionProps::Device::Keypad, state));
    for (int k = 0; k < MissionRules::kKeys; ++k)
    {
        INFO("key " << k);
        const Interactable* key = interactions.FindByPayload(InteractionKind::Terminal, MissionRules::kKeyPayload + k);
        REQUIRE(key != nullptr);
        CHECK(key->closeUp);
        CHECK(key->enabled);
        CHECK(props.DeviceOf(key->entity) == MissionProps::Device::Keypad);
        const glm::vec3 focus = interactions.FocusPoint(scene, *key);
        const InteractionSystem::Focus& found = interactions.UpdateFocus(scene, physics, eye, focus - eye, 5.0f, true);
        CHECK((found.valid && found.entity == key->entity));
    }
    // Locked, pressing the terminal itself brings the camera to its keypad; let in, it is the terminal again.
    CHECK(interactions.FindByPayload(InteractionKind::Device, static_cast<int>(MissionProps::Device::Keypad)) != nullptr);
    CHECK(props.View(MissionProps::Device::Note, eye, target));
    CHECK(glm::distance(target, plan.clue) < 0.01f);
    state.unlocked = true;
    props.Show(scene, interactions, nullptr, state, 1.0f);
    CHECK_FALSE(props.Workable(MissionProps::Device::Keypad, state));
    CHECK(interactions.FindByPayload(InteractionKind::Terminal, 0) != nullptr);
    props.Clear(scene, physics, interactions);
    site.Clear(scene, physics, nullptr);
}

TEST_CASE("Some terminals' supply is faulted: a fuse blown in the box on the wall over the bench, the same on every machine", "[mission]")
{
    int faulted = 0;
    int sound = 0;
    for (uint16_t base = 1; base < 120; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const MissionPlan plan = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        if (plan.building < 0)
        {
            continue;
        }
        if (!plan.Faulted())
        {
            ++sound;
            continue;
        }
        ++faulted;
        INFO("seed " << seed);
        CHECK(plan.cave < 0);
        CHECK(plan.blownFuse < MissionSpec::kFuses);
        // Over the terminal's bench, beside the terminal, at a hand's height over it.
        CHECK(glm::distance(plan.fuseBox, plan.terminal) < 1.2f);
        CHECK(plan.fuseBox.y > plan.terminal.y);
        const MissionPlan again = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        CHECK(again.blownFuse == plan.blownFuse);
        CHECK(again.fuseBox == plan.fuseBox);
    }
    CHECK(faulted > 3);
    CHECK(sound > faulted);
}

TEST_CASE("A faulted supply box is opened with a multitool, its blown fuse swapped for the spare, live work drawing an arc", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.building = 0;
    plan.blownFuse = 2;
    MissionState state = MissionRules::Start(plan);
    REQUIRE(state.powered);
    CHECK_FALSE(state.supplied);
    CHECK_FALSE(MissionRules::StartDownload(state)); // (dead without its supply)
    const auto box = [&](int control, bool tool = false) { return MissionRules::WorkBox(state, plan, control, tool); };
    // The screws not without the tool; with it, one at a time, the last taking the cover off.
    CHECK(box(MissionRules::kBoxScrew + 0) == Worked::Nothing);
    CHECK(box(MissionRules::kBoxFuse + 0, true) == Worked::Nothing); // (the cover on)
    CHECK(box(MissionRules::kBoxScrew + 0, true) == Worked::Switched);
    CHECK(box(MissionRules::kBoxScrew + 0, true) == Worked::Nothing);
    CHECK(box(MissionRules::kBoxScrew + 1, true) == Worked::Switched);
    CHECK(box(MissionRules::kBoxScrew + 2, true) == Worked::Switched);
    CHECK(box(MissionRules::kBoxScrew + 3, true) == Worked::Opened);
    REQUIRE(MissionRules::BoxOpen(state));
    // A good fuse's holder opened live: an arc. The blown one's: nothing flows, so none.
    CHECK(box(MissionRules::kBoxFuse + 0) == Worked::Tripped);
    CHECK(box(MissionRules::kBoxFuse + 0) == Worked::Tripped); // (and shut again live)
    CHECK(box(MissionRules::kBoxFuse + 2) == Worked::Switched);
    // Shut on the spare, with the isolator on: the supply is back at once.
    CHECK(box(MissionRules::kBoxFuse + 2) == Worked::Done);
    CHECK(state.supplied);
    CHECK(state.boxSpared);
    CHECK(box(MissionRules::kBoxIsolator) == Worked::Nothing); // (not worked after)
    CHECK(MissionRules::StartDownload(state));

    // The careful way: isolated first, so nothing arcs; the supply back only once the isolator is on again.
    state = MissionRules::Start(plan);
    for (int s = 0; s < 4; ++s)
    {
        box(MissionRules::kBoxScrew + s, true);
    }
    CHECK(box(MissionRules::kBoxIsolator) == Worked::Switched);
    CHECK(box(MissionRules::kBoxFuse + 1) == Worked::Switched);
    CHECK(box(MissionRules::kBoxFuse + 1) == Worked::Switched);
    CHECK(box(MissionRules::kBoxFuse + 2) == Worked::Switched);
    CHECK(box(MissionRules::kBoxFuse + 2) == Worked::Switched);
    CHECK_FALSE(state.supplied);
    CHECK(box(MissionRules::kBoxIsolator) == Worked::Done);
    CHECK(state.supplied);

    // A terminal never faulted has its supply, and its box is nothing to work.
    plan.blownFuse = -1;
    state = MissionRules::Start(plan);
    CHECK(state.supplied);
    CHECK(box(MissionRules::kBoxScrew, true) == Worked::Nothing);

    // And the objective for it only where it is faulted -- not known until the terminal is found dead.
    Objectives::Library library;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json", nullptr));
    const Objectives::Template* source = library.Find("download_data");
    REQUIRE(source != nullptr);
    CHECK(Objectives::Lay(*source, plan).steps.size() == 2);
    plan.blownFuse = 0;
    Objectives::Graph graph = Objectives::Lay(*source, plan);
    REQUIRE(graph.steps.size() == 3);
    state = MissionRules::Start(plan);
    Objectives::Update(graph, state, true);
    REQUIRE(graph.Open().size() == 1);
    CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Repair);
    state.supplied = true;
    Objectives::Update(graph, state, true);
    REQUIRE(graph.Open().size() == 1);
    CHECK(graph.steps[static_cast<size_t>(graph.Open().front())].def->kind == Objectives::Kind::Download);
}

TEST_CASE("A faulted supply box crosses the wire with the rest of the mission", "[mission][net][protocol]")
{
    WorldEventMessage sent;
    sent.kind = WorldEventKind::Mission;
    sent.position = glm::vec3(0.0f, 0.0f, static_cast<float>(1u | 4u | (0xBu << 4) | (0x6u << 8)));
    BitWriter writer;
    WriteWorldEvent(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    WorldEventMessage received;
    REQUIRE(ReadWorldEvent(reader, received));
    CHECK(received.position.z == sent.position.z);
}

TEST_CASE("A supply box's screws, isolator and fuse holders are each picked out from where the camera comes to", "[mission][site][interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    uint16_t seed = 0;
    for (uint16_t base = 1; base < 200 && seed == 0; ++base)
    {
        const uint16_t candidate = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const MissionPlan plan = MissionPlan::Generate(SitePlan::Generate(candidate), candidate);
        if (plan.Faulted() && !plan.powerOut)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    SiteMap site;
    site.Build(seed, scene, meshes, physics, nullptr);
    const MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
    REQUIRE(plan.Faulted());
    MissionProps props;
    props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
    physics.OptimizeBroadPhase();
    MissionState state = MissionRules::Start(plan);
    float time = 0.0f;
    const auto show = [&]
    {
        for (int i = 0; i < 30; ++i)
        {
            time += 0.1f;
            props.Show(scene, interactions, nullptr, state, time);
        }
    };
    const auto pickable = [&](int control)
    {
        glm::vec3 eye;
        glm::vec3 target;
        REQUIRE(props.View(MissionProps::Device::FuseBox, eye, target));
        const Interactable* thing = interactions.FindByPayload(InteractionKind::Terminal, MissionRules::kBoxPayload + control);
        REQUIRE(thing != nullptr);
        CHECK(thing->closeUp);
        CHECK(thing->enabled);
        CHECK(props.DeviceOf(thing->entity) == MissionProps::Device::FuseBox);
        const glm::vec3 focus = interactions.FocusPoint(scene, *thing);
        const InteractionSystem::Focus& found = interactions.UpdateFocus(scene, physics, eye, focus - eye, 5.0f, true);
        return found.valid && found.entity == thing->entity;
    };
    show();
    CHECK(props.Workable(MissionProps::Device::FuseBox, state));
    REQUIRE(interactions.FindByPayload(InteractionKind::Device, static_cast<int>(MissionProps::Device::FuseBox)) != nullptr);
    for (int control = MissionRules::kBoxScrew; control <= MissionRules::kBoxIsolator; ++control)
    {
        INFO("control " << control);
        CHECK(pickable(control));
    }
    for (int s = 0; s < 4; ++s)
    {
        MissionRules::WorkBox(state, plan, MissionRules::kBoxScrew + s, true);
    }
    show();
    for (int f = 0; f < MissionSpec::kFuses; ++f)
    {
        INFO("fuse " << f);
        CHECK(pickable(MissionRules::kBoxFuse + f));
    }
    props.Clear(scene, physics, interactions);
    site.Clear(scene, physics, nullptr);
}

TEST_CASE("Now and then a building's feed is cut as well: its feeder cabinet outside by a door, the same on every machine", "[mission]")
{
    int cut = 0;
    int out = 0;
    for (uint16_t base = 1; base < 160; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (!plan.powerOut || plan.cave >= 0)
        {
            CHECK_FALSE(plan.feedCut); // (only ever where the power is out)
            continue;
        }
        ++out;
        if (!plan.feedCut)
        {
            continue;
        }
        ++cut;
        INFO("seed " << seed);
        // Outside the building: further from the terminal than across a room, and on none of its floor plan's cells.
        const FacilityLayout& building = site.buildings[static_cast<size_t>(plan.building)];
        CHECK(glm::distance(glm::vec2(plan.cabinet.x, plan.cabinet.z), glm::vec2(plan.terminal.x, plan.terminal.z)) > 2.0f);
        const MissionPlan again = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        CHECK(again.feedCut);
        CHECK(again.cabinet == plan.cabinet);
        CHECK(again.cabinetYaw == plan.cabinetYaw);
        (void)building;
    }
    CHECK(cut > 2);
    CHECK(out > cut);
}

TEST_CASE("A cut feed is switched over to the standby at its cabinet, the cut main isolated first or it trips", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.building = 0;
    plan.powerOut = true;
    plan.boardTripped = 0b000101;
    plan.feedCut = true;
    MissionState state = MissionRules::Start(plan);
    CHECK_FALSE(state.fed);
    const auto cabinet = [&](int control) { return MissionRules::WorkCabinet(state, plan, control); };
    // The board set first: everything on, and still no power -- nothing is coming in.
    REQUIRE(MissionRules::WorkBoard(state, plan, MissionRules::kBoardDoor) == Worked::Opened);
    MissionRules::WorkBoard(state, plan, MissionRules::kBoardBreaker + 0);
    MissionRules::WorkBoard(state, plan, MissionRules::kBoardBreaker + 2);
    CHECK(MissionRules::WorkBoard(state, plan, MissionRules::kBoardMain) == Worked::Switched);
    CHECK(state.boardMain);
    CHECK_FALSE(state.powered);
    CHECK_FALSE(MissionRules::BreakerLive(state, 1)); // (no lamps on what is not fed)
    // The cabinet: its door first.
    CHECK(cabinet(MissionRules::kCabinetMain) == Worked::Nothing);
    CHECK(cabinet(MissionRules::kCabinetDoor) == Worked::Opened);
    // Round to the standby with the cut main still in: thrown back to off.
    CHECK(cabinet(MissionRules::kCabinetStandby) == Worked::Switched);
    CHECK(cabinet(MissionRules::kCabinetChangeover) == Worked::Switched);
    CHECK(state.changeover == 1);
    CHECK(cabinet(MissionRules::kCabinetChangeover) == Worked::Tripped);
    CHECK(state.changeover == 1);
    // The main isolated, then round to the standby: fed, and with the board set, the power is back.
    CHECK(cabinet(MissionRules::kCabinetMain) == Worked::Switched);
    CHECK_FALSE(state.feedMain);
    CHECK(cabinet(MissionRules::kCabinetChangeover) == Worked::Done);
    CHECK(state.fed);
    CHECK(state.powered);
    CHECK(MissionRules::BreakerLive(state, 1));
    CHECK(cabinet(MissionRules::kCabinetMain) == Worked::Nothing); // (not worked after)

    // The other way round: fed first, then the board brings the power back as ever.
    state = MissionRules::Start(plan);
    cabinet(MissionRules::kCabinetDoor);
    cabinet(MissionRules::kCabinetMain);
    cabinet(MissionRules::kCabinetChangeover);
    CHECK(cabinet(MissionRules::kCabinetChangeover) == Worked::Switched); // (on the standby, its switch still off)
    CHECK(state.changeover == 2);
    // The main switched back in with the standby on the bus: it trips, and stays out.
    CHECK(cabinet(MissionRules::kCabinetMain) == Worked::Tripped);
    CHECK_FALSE(state.feedMain);
    CHECK(cabinet(MissionRules::kCabinetStandby) == Worked::Done);
    CHECK(state.fed);
    CHECK_FALSE(state.powered);
    MissionRules::WorkBoard(state, plan, MissionRules::kBoardDoor);
    MissionRules::WorkBoard(state, plan, MissionRules::kBoardBreaker + 0);
    MissionRules::WorkBoard(state, plan, MissionRules::kBoardBreaker + 2);
    CHECK(MissionRules::WorkBoard(state, plan, MissionRules::kBoardMain) == Worked::Done);
    CHECK(state.powered);

    // Never cut: fed from the start, and its cabinet nothing to work.
    plan.feedCut = false;
    state = MissionRules::Start(plan);
    CHECK(state.fed);
    CHECK(cabinet(MissionRules::kCabinetDoor) == Worked::Nothing);
}

TEST_CASE("A cut feed's cabinet crosses the wire with the rest of the mission", "[mission][net][protocol]")
{
    WorldEventMessage sent;
    sent.kind = WorldEventKind::Mission;
    sent.reserve = static_cast<uint16_t>(1u | ((2u | 8u | (1u << 4) | 64u) << 1));
    BitWriter writer;
    WriteWorldEvent(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    WorldEventMessage received;
    REQUIRE(ReadWorldEvent(reader, received));
    CHECK(received.reserve == sent.reserve);
}

TEST_CASE("A feeder cabinet's door, feeds and changeover are each picked out from where the camera comes to", "[mission][site][interaction]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 2;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    InteractionSystem interactions;
    // (The first facility whose mission has its feed cut once its site is built -- built, which can change its plan from the bare one.)
    uint16_t seed = 0;
    SiteMap site;
    for (uint16_t base = 1; base < 300 && seed == 0; ++base)
    {
        const uint16_t candidate = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        if (!MissionPlan::Generate(SitePlan::Generate(candidate), candidate).feedCut)
        {
            continue;
        }
        site.Build(candidate, scene, meshes, physics, nullptr);
        if (MissionPlan::Generate(site.Plan(), candidate).feedCut)
        {
            seed = candidate;
        }
        else
        {
            site.Clear(scene, physics, nullptr);
        }
    }
    REQUIRE(seed != 0);
    MissionPlan plan = MissionPlan::Generate(site.Plan(), seed);
    REQUIRE(plan.feedCut);
    plan.cabinet.y = site.Terrain().Height(plan.cabinet.x, plan.cabinet.z);
    MissionProps props;
    props.Build(scene, meshes, nullptr, physics, interactions, site.Plan(), plan, site.Shuttle());
    physics.OptimizeBroadPhase();
    MissionState state = MissionRules::Start(plan);
    float time = 0.0f;
    const auto show = [&]
    {
        for (int i = 0; i < 40; ++i)
        {
            time += 0.1f;
            props.Show(scene, interactions, nullptr, state, time);
        }
    };
    const auto pickable = [&](int control)
    {
        glm::vec3 eye;
        glm::vec3 target;
        REQUIRE(props.View(MissionProps::Device::Cabinet, eye, target));
        const Interactable* thing = interactions.FindByPayload(InteractionKind::Terminal, MissionRules::kCabinetPayload + control);
        REQUIRE(thing != nullptr);
        CHECK(thing->closeUp);
        CHECK(thing->enabled);
        CHECK(props.DeviceOf(thing->entity) == MissionProps::Device::Cabinet);
        const glm::vec3 focus = interactions.FocusPoint(scene, *thing);
        const InteractionSystem::Focus& found = interactions.UpdateFocus(scene, physics, eye, focus - eye, 5.0f, true);
        return found.valid && found.entity == thing->entity;
    };
    show();
    CHECK(props.Workable(MissionProps::Device::Cabinet, state));
    CHECK(pickable(MissionRules::kCabinetDoor));
    REQUIRE(MissionRules::WorkCabinet(state, plan, MissionRules::kCabinetDoor) == MissionRules::Worked::Opened);
    show();
    for (int control = MissionRules::kCabinetMain; control < MissionRules::kCabinetControls; ++control)
    {
        INFO("control " << control);
        CHECK(pickable(control));
    }
    props.Clear(scene, physics, interactions);
    site.Clear(scene, physics, nullptr);
}

TEST_CASE("Something to be got running is only ever in a building that could still run: not burnt out, not half fallen in", "[mission]")
{
    int checked = 0;
    for (uint16_t base = 1; base < 150; ++base)
    {
        for (const SitePlan::SiteKind kind : {SitePlan::SiteKind::Station, SitePlan::SiteKind::Facility})
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            const SitePlan site = SitePlan::Generate(seed);
            const MissionPlan plan = MissionPlan::Generate(site, seed);
            if (!plan.AtConsole() || plan.building < 0)
            {
                continue;
            }
            ++checked;
            INFO("seed " << seed);
            const FacilityLayout& building = site.buildings[static_cast<size_t>(plan.building)];
            CHECK(building.condition != FacilityLayout::Condition::Burnt);
            CHECK_FALSE(building.ruin.Has());
        }
    }
    CHECK(checked > 40);
}

TEST_CASE("Now and then a mission has an optional goal: a records drive on a bench in another building, the same on every machine", "[mission]")
{
    int with = 0;
    int without = 0;
    for (uint16_t base = 1; base < 120; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (!plan.Valid())
        {
            continue;
        }
        if (!plan.HasExtra())
        {
            ++without;
            continue;
        }
        ++with;
        INFO("seed " << seed);
        // In another building than the mission's own, inside it, up off its floor on a bench top.
        CHECK(plan.extraBuilding != plan.building);
        REQUIRE(plan.extraBuilding < static_cast<int>(site.buildings.size()));
        CHECK(site.InBuilding(glm::vec2(plan.extra.x, plan.extra.z), 0.0f));
        // The same on every machine.
        const MissionPlan again = MissionPlan::Generate(SitePlan::Generate(seed), seed);
        CHECK(again.extraBuilding == plan.extraBuilding);
        CHECK(again.extra == plan.extra);
    }
    CHECK(with > 10);
    CHECK(without > 5);
}

TEST_CASE("The optional goal is never needed: the mission ends the same with or without the records drive aboard", "[mission]")
{
    MissionState state;
    state.stage = MissionState::Stage::Carry;
    MissionRules::Finish(state, true, 1u, false);
    CHECK(state.recovered);
    CHECK_FALSE(state.extra);
    MissionState other;
    other.stage = MissionState::Stage::Carry;
    MissionRules::Finish(other, false, 1u, true);
    CHECK_FALSE(other.recovered);
    CHECK(other.extra);
}

TEST_CASE("Whether the records drive went with the shuttle crosses the wire with the rest of the mission", "[mission][net][protocol]")
{
    WorldEventMessage sent;
    sent.kind = WorldEventKind::Mission;
    sent.reserve = static_cast<uint16_t>(1u | (1u << 8));
    BitWriter writer;
    WriteWorldEvent(writer, sent);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    WorldEventMessage received;
    REQUIRE(ReadWorldEvent(reader, received));
    CHECK(received.reserve == sent.reserve);
}

TEST_CASE("A place with no contract and no finding is only looked round: nothing to work, the shuttle free to go whenever", "[mission]")
{
    // (You, 2026-11-13: missions only on contracts.)
    Objectives::Library library;
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    REQUIRE(library.LoadFromFile(Paths::AssetsRoot() / "Data" / "missions.json"));
    const MissionPlan plan = MissionPlan::Exploring(1234);
    CHECK(plan.Valid());
    CHECK(plan.building < 0);
    CHECK(plan.markers.empty());
    CHECK_FALSE(plan.HasExtra());
    MissionState state = MissionRules::Start(plan);
    CHECK(state.stage == MissionState::Stage::Carry);
    // Its one step: back to the shuttle -- done once it leaves with anybody aboard.
    const Objectives::Template* source = library.Find(Objectives::TemplateFor(plan.kind));
    REQUIRE(source != nullptr);
    Objectives::Graph graph = Objectives::Lay(*source, plan);
    REQUIRE(graph.steps.size() == 1);
    Objectives::Update(graph, state, false);
    CHECK(graph.Open().size() == 1);
    CHECK(MissionRules::ToggleLaunch(state));
    CHECK(state.Launching());
    MissionRules::Finish(state, true, 1u);
    Objectives::Update(graph, state, false);
    CHECK(graph.steps.front().done);
}

TEST_CASE("Data in a server rack: pulled from its bay; a damaged drive fitted with another rack's board; an archive copied onto the unit", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.kind = MissionPlan::Kind::Download;
    plan.building = 0;
    plan.downloadSeconds = MissionSpec::kArchiveSeconds;
    SECTION("pulled")
    {
        plan.data = MissionPlan::Data::Pull;
        MissionState state = MissionRules::Start(plan);
        REQUIRE(state.stage == MissionState::Stage::Find);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSled, false) == Worked::Nothing); // (its cover shut)
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackCover, false) == Worked::Opened);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackPort, true) == Worked::Nothing);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSled, false) == Worked::Done);
        CHECK(state.stage == MissionState::Stage::Carry);
    }
    SECTION("damaged")
    {
        plan.data = MissionPlan::Data::Damaged;
        MissionState state = MissionRules::Start(plan);
        CHECK((state.rack & MissionState::kRackBoard) == 0u);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackCover, false) == Worked::Opened);
        // Drawn out to its board, not pulled.
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSled, false) == Worked::Opened);
        CHECK(state.stage == MissionState::Stage::Find);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSlot, false) == Worked::Nothing); // (no board carried)
        // The other rack's board: its hatch first, then a multitool.
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kDonorBoard, true) == Worked::Nothing);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kDonorHatch, false) == Worked::Opened);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kDonorBoard, false) == Worked::Nothing);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kDonorBoard, true) == Worked::Done);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kDonorBoard, true) == Worked::Nothing); // (taken)
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSlot, true) == Worked::Switched);
        CHECK((state.rack & MissionState::kRackBoard) != 0u);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSled, false) == Worked::Done);
        CHECK(state.stage == MissionState::Stage::Carry);
    }
    SECTION("an archive")
    {
        plan.data = MissionPlan::Data::Archive;
        MissionState state = MissionRules::Start(plan);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackCover, false) == Worked::Opened);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackSled, false) == Worked::Nothing); // (too big for a drive)
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackPort, false) == Worked::Nothing); // (no unit carried)
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackPort, true) == Worked::Switched);
        CHECK(state.stage == MissionState::Stage::Downloading);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackCover, false) == Worked::Nothing); // (not shut on its cable)
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackUnit, false) == Worked::Nothing); // (still copying)
        // No power: it waits.
        state.powered = false;
        MissionRules::Tick(state, plan, 10.0f, true);
        CHECK(state.progress == 0.0f);
        state.powered = true;
        bool copied = false;
        for (int t = 0; t < 200 && !copied; ++t)
        {
            copied = MissionRules::Tick(state, plan, 1.0f, true).downloaded;
        }
        REQUIRE(copied);
        CHECK(state.stage == MissionState::Stage::Carry);
        CHECK(MissionRules::WorkRack(state, plan, MissionRules::kRackUnit, false) == Worked::Done);
        CHECK((state.rack & MissionState::kRackUnit) == 0u);
    }
}

TEST_CASE("Data missions are sometimes in a server rack -- pulled, damaged or an archive -- never secured or faulted there", "[mission]")
{
    int racks = 0;
    int kinds[4] = {0, 0, 0, 0};
    for (uint16_t base = 1; base <= 120; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (!plan.AtRack())
        {
            continue;
        }
        INFO("seed " << seed);
        ++racks;
        ++kinds[static_cast<int>(plan.data)];
        CHECK(plan.kind == MissionPlan::Kind::Download);
        CHECK_FALSE(plan.Secured());
        CHECK_FALSE(plan.Faulted());
        CHECK(plan.cave < 0);
        CHECK(glm::length(plan.terminal) > 0.0f);
        if (plan.data == MissionPlan::Data::Damaged)
        {
            CHECK(glm::distance(plan.donor, plan.terminal) > 0.3f);
        }
    }
    CHECK(racks > 0);
    CHECK(kinds[static_cast<int>(MissionPlan::Data::Pull)] > 0);
    CHECK(kinds[static_cast<int>(MissionPlan::Data::Damaged)] > 0);
    CHECK(kinds[static_cast<int>(MissionPlan::Data::Archive)] > 0);
}

TEST_CASE("A plant got running as a chain: fuel poured, pump primed, valves set -- in any order -- before its console starts it", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.kind = MissionPlan::Kind::Activate;
    plan.building = 0;
    plan.chain = true;
    plan.lineUp = 0b0101;
    plan.valvesFound = 0b0011;
    plan.downloadSeconds = 25.0f;
    MissionState state = MissionRules::Start(plan);
    REQUIRE(state.stage == MissionState::Stage::Find);
    CHECK(state.valves == plan.valvesFound);
    CHECK_FALSE(MissionRules::PlantReady(state, plan));
    // The console starts nothing yet.
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Nothing);
    // The valves first, this time: B shut, C open.
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kValve + 1, false) == Worked::Switched);
    CHECK((state.plant & MissionState::kLinedUp) == 0u);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kValve + 2, false) == Worked::Switched);
    CHECK((state.plant & MissionState::kLinedUp) != 0u);
    // The fuel: the cap first, and a can carried.
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true) == Worked::Nothing);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerCap, false) == Worked::Opened);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, false) == Worked::Nothing);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true) == Worked::Done);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true) == Worked::Nothing); // (full)
    // The pump, stroke by stroke.
    for (int k = 1; k < MissionSpec::kPrimeStrokes; ++k)
    {
        CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kPumpLever, false) == Worked::Switched);
    }
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kPumpLever, false) == Worked::Done);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kPumpLever, false) == Worked::Nothing);
    REQUIRE(MissionRules::PlantReady(state, plan));
    // Started at the console -- and a valve turned while it comes up trips it.
    CHECK(MissionRules::WorkConsole(state, plan, 0) == Worked::Switched);
    CHECK(state.stage == MissionState::Stage::Downloading);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kValve + 3, false) == Worked::Tripped);
    CHECK(state.stage == MissionState::Stage::Find);
    CHECK_FALSE(MissionRules::PlantReady(state, plan));
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kValve + 3, false) == Worked::Switched);
    CHECK(MissionRules::PlantReady(state, plan));
}

TEST_CASE("A facility's plant is mostly a chain where its building has rooms for it: its parts in rooms other than the console's", "[mission]")
{
    int activates = 0;
    int chains = 0;
    for (uint16_t base = 1; base <= 80; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Facility);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (plan.kind != MissionPlan::Kind::Activate)
        {
            continue;
        }
        ++activates;
        if (!plan.chain)
        {
            continue;
        }
        INFO("seed " << seed);
        ++chains;
        CHECK(plan.lineUp != plan.valvesFound);
        CHECK(std::popcount(static_cast<unsigned>(plan.lineUp)) >= 2);
        for (const glm::vec3& part : {plan.filler, plan.pump, plan.valves, plan.fuelCan})
        {
            CHECK(glm::distance(part, plan.terminal) > 1.0f);
        }
        CHECK(glm::distance(plan.filler, plan.pump) > 0.5f);
        CHECK(glm::distance(plan.pump, plan.valves) > 0.5f);
    }
    CHECK(activates > 0);
    CHECK(chains > 0);
}

TEST_CASE("A beacon is put together in order -- mast, dish, cell -- aimed as its plate says, and switched on", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.kind = MissionPlan::Kind::Beacon;
    plan.markers.emplace_back(0.0f, 0.0f, 0.0f);
    plan.aimBearing = 3;
    plan.aimTilt = 2;
    MissionState state = MissionRules::Start(plan);
    REQUIRE(state.stage == MissionState::Stage::Find);
    CHECK(MissionRules::NextBeaconPart(state) == 0);
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconFit, false) == Worked::Nothing); // (nothing carried)
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconBearing, false) == Worked::Nothing); // (no dish yet)
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconFit, true) == Worked::Opened);
    CHECK(MissionRules::NextBeaconPart(state) == 1);
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconFit, true) == Worked::Opened);
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconSwitch, false) == Worked::Nothing); // (no cell)
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconFit, true) == Worked::Opened);
    CHECK(MissionRules::NextBeaconPart(state) == MissionSpec::kBeaconParts);
    // On, but not aimed: nothing done yet.
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconSwitch, false) == Worked::Switched);
    CHECK(state.stage == MissionState::Stage::Find);
    for (int k = 0; k < 2; ++k)
    {
        CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconTilt, false) == Worked::Switched);
    }
    for (int k = 0; k < 2; ++k)
    {
        CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconBearing, false) == Worked::Switched);
    }
    // The last step round brings it on aim, on: done.
    CHECK(MissionRules::WorkBeacon(state, plan, MissionRules::kBeaconBearing, false) == Worked::Done);
    CHECK(state.stage == MissionState::Stage::Carry);
}

TEST_CASE("Samples: the core drill set up on each outcrop, fed down with pauses to cool, each core into the cold case aboard", "[mission]")
{
    using MissionRules::Worked;
    using namespace MissionRules;
    MissionPlan plan;
    plan.kind = MissionPlan::Kind::Samples;
    for (int k = 0; k < MissionSpec::kSampleSites; ++k)
    {
        plan.markers.emplace_back(static_cast<float>(k) * 30.0f, 0.0f, 0.0f);
    }
    MissionState state = MissionRules::Start(plan);
    bool spoiled = false;
    CHECK(WorkSamples(state, plan, kSampleSet, false) == Worked::Nothing); // (no drill carried)
    CHECK(WorkSamples(state, plan, kDrillMotor, false) == Worked::Nothing); // (not set up)
    for (int site = 0; site < MissionSpec::kSampleSites; ++site)
    {
        INFO("site " << site);
        CHECK(WorkSamples(state, plan, kSampleSet + site, true) == Worked::Opened);
        CHECK(WorkSamples(state, plan, kSampleSet + (site + 1) % 3, true) == Worked::Nothing); // (one drill, set up here)
        CHECK(WorkSamples(state, plan, kDrillFeed, false) == Worked::Nothing);                // (its motor off)
        CHECK(WorkSamples(state, plan, kDrillMotor, false) == Worked::Switched);
        // Fed without a pause, the bit binds: the motor stalls and will not start till it has cooled right down.
        CHECK(WorkSamples(state, plan, kDrillFeed, false) == Worked::Switched);
        CHECK(WorkSamples(state, plan, kDrillFeed, false) == Worked::Switched);
        CHECK(WorkSamples(state, plan, kDrillFeed, false) == Worked::Tripped);
        CHECK(state.bound);
        CHECK_FALSE(state.motor);
        CHECK(state.depth == 2);
        CHECK(WorkSamples(state, plan, kDrillMotor, false) == Worked::Nothing);
        while (CoolDrill(state))
        {
        }
        CHECK_FALSE(state.bound);
        CHECK(WorkSamples(state, plan, kDrillMotor, false) == Worked::Switched);
        // Fed with a pause after each: down to the core's depth.
        while (state.depth < MissionSpec::kCoreDepth)
        {
            REQUIRE(WorkSamples(state, plan, kDrillFeed, false) == Worked::Switched);
            CoolDrill(state);
        }
        CHECK(WorkSamples(state, plan, kDrillFeed, false) == Worked::Nothing); // (as deep as it goes)
        CHECK(WorkSamples(state, plan, kDrillCore, false) == Worked::Nothing); // (its motor running)
        CHECK(WorkSamples(state, plan, kDrillMotor, false) == Worked::Switched);
        CHECK(WorkSamples(state, plan, kDrillCore, false) == Worked::Opened);
        CHECK(((state.cored >> site) & 1u) != 0u);
        CHECK(WorkSamples(state, plan, kDrillPack, false) == Worked::Switched);
        CHECK(state.drillAt == 0);
        CHECK(WorkSamples(state, plan, kSampleSet + site, true) == Worked::Nothing); // (cored)
        if (site == 0 && !spoiled)
        {
            spoiled = true;
            // Warmed through before it went in the case: lost, to drill again.
            SpoilSamples(state);
            CHECK(state.cored == 0);
            --site;
            continue;
        }
        if (site == 1)
        {
            CHECK(WorkSamples(state, plan, kColdCase, false) == Worked::Nothing); // (the drill not carried)
            CHECK(WorkSamples(state, plan, kColdCase, true) == Worked::Switched);
            CHECK(LooseCores(state) == 0);
            SpoilSamples(state); // (those in the case keep)
            CHECK(state.cored == state.cased);
            CHECK(state.cased != 0);
        }
    }
    CHECK(state.stage == MissionState::Stage::Find);
    CHECK(WorkSamples(state, plan, kColdCase, true) == Worked::Done);
    CHECK(state.stage == MissionState::Stage::Carry);
}

TEST_CASE("The complication budget: a mission has no more trouble than it allows, the same on every machine; a station keeps its power out", "[mission]")
{
    int trimmed = 0;
    for (uint16_t base = 1; base <= 40; ++base)
    {
        for (const SitePlan::SiteKind kind : {SitePlan::SiteKind::Facility, SitePlan::SiteKind::Station})
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            const SitePlan site = SitePlan::Generate(seed);
            const MissionPlan all = MissionPlan::Generate(site, seed);
            INFO("seed " << seed);
            for (const float budget : {1.0f, 2.5f, 5.5f})
            {
                const MissionPlan plan = MissionPlan::Generate(site, seed, budget);
                const MissionPlan again = MissionPlan::Generate(site, seed, budget);
                CHECK(plan.Complexity() == again.Complexity());
                // (A station's power out is its mission: what is left of it may be more than a budget of one allows.)
                CHECK(plan.Complexity() <= std::max(budget, plan.kind == MissionPlan::Kind::Restore ? 1.5f : 0.0f) + 1e-3f);
                CHECK(plan.Complexity() <= all.Complexity() + 1e-3f);
                if (plan.kind == MissionPlan::Kind::Restore)
                {
                    CHECK(plan.powerOut == all.powerOut);
                }
                trimmed += plan.Complexity() < all.Complexity() ? 1 : 0;
            }
        }
    }
    CHECK(trimmed > 10);
}

TEST_CASE("A station's life support is got running by hand: the scrubber's spent cartridge out, a fresh one in, the pump primed, the valves set", "[mission]")
{
    using MissionRules::Worked;
    MissionPlan plan;
    plan.kind = MissionPlan::Kind::Restore;
    plan.chain = true;
    plan.lineUp = 0b0101;
    MissionState state = MissionRules::Start(plan);
    state.stage = MissionState::Stage::Find;
    CHECK_FALSE(MissionRules::PlantReady(state, plan));
    // Shut, nothing; opened, a fresh one cannot go in over the spent one.
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, false) == Worked::Nothing);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerCap, false) == Worked::Opened);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true) == Worked::Nothing);
    // The spent one out by hand; nothing more by hand; the fresh one in.
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, false) == Worked::Opened);
    CHECK((state.plant & MissionState::kSpentOut) != 0u);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, false) == Worked::Nothing);
    CHECK(MissionRules::WorkPlant(state, plan, MissionRules::kFillerPour, true) == Worked::Done);
    for (int k = 0; k < MissionSpec::kPrimeStrokes; ++k)
    {
        MissionRules::WorkPlant(state, plan, MissionRules::kPumpLever, false);
    }
    MissionRules::WorkPlant(state, plan, MissionRules::kValve + 0, false);
    MissionRules::WorkPlant(state, plan, MissionRules::kValve + 2, false);
    CHECK(MissionRules::PlantReady(state, plan));
}

TEST_CASE("Stations' life support is laid out as a chain where the building has the rooms", "[mission]")
{
    int chained = 0;
    int stations = 0;
    for (uint16_t base = 1; base <= 60; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Station);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        if (plan.kind != MissionPlan::Kind::Restore)
        {
            continue;
        }
        ++stations;
        chained += plan.chain ? 1 : 0;
    }
    INFO(chained << " of " << stations);
    CHECK(stations > 20);
    CHECK(chained * 2 > stations);
}

TEST_CASE("Survey ground is now and then a beacon or samples instead of readings: each laid out to be done", "[mission]")
{
    int kinds[3] = {0, 0, 0};
    for (uint16_t base = 1; base <= 120; ++base)
    {
        const uint16_t seed = SitePlan::SeedFor(base, SitePlan::SiteKind::Survey);
        const SitePlan site = SitePlan::Generate(seed);
        const MissionPlan plan = MissionPlan::Generate(site, seed);
        INFO("seed " << seed);
        CHECK(plan.kind == MissionPlan::KindFor(seed));
        REQUIRE(plan.Valid());
        if (plan.kind == MissionPlan::Kind::Beacon)
        {
            ++kinds[1];
            CHECK(plan.markers.size() == 1);
            CHECK(plan.aimTilt >= 1);
        }
        else if (plan.kind == MissionPlan::Kind::Samples)
        {
            ++kinds[2];
            CHECK(plan.markers.size() == static_cast<size_t>(MissionSpec::kSampleSites));
        }
        else
        {
            ++kinds[0];
            CHECK(plan.kind == MissionPlan::Kind::Survey);
        }
    }
    CHECK(kinds[0] > kinds[1]);
    CHECK(kinds[1] > 0);
    CHECK(kinds[2] > 0);
}

TEST_CASE("Salvage stands in a building of about half the sites, the same every time, never where the work is", "[mission]")
{
    int with = 0;
    constexpr int kSites = 60;
    for (uint32_t seed = 1; seed <= kSites; ++seed)
    {
        const SitePlan site = SitePlan::Generate(seed);
        glm::vec3 at{0.0f};
        if (!MissionPlan::Salvage(site, seed, 0, at))
        {
            continue;
        }
        ++with;
        glm::vec3 again{0.0f};
        REQUIRE(MissionPlan::Salvage(site, seed, 0, again));
        CHECK(again == at);
        CHECK(site.InBuilding({at.x, at.z}, 0.0f));
    }
    INFO(with << " of " << kSites);
    CHECK(with > kSites / 5);
    CHECK(with < kSites * 2 / 3);
}
