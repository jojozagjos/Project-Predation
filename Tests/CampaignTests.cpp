#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/CampaignStore.h"
#include "Game/Campaign/PlanetLand.h"
#include "Game/Campaign/Resources.h"
#include "Game/Campaign/Universe.h"
#include "Game/Campaign/Travel.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>

#include <filesystem>
#include <fstream>
#include <set>

using namespace pred;

// The campaign

namespace
{
const UniverseData& ShippedData()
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

std::filesystem::path ScratchFolder(const char* name)
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "predation_tests" / name;
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
    std::filesystem::create_directories(folder, ec);
    return folder;
}

} // namespace

TEST_CASE("The universe's data file reads, and every table has something in it", "[campaign]")
{
    const UniverseData& data = ShippedData();
    CHECK_FALSE(data.biomes.empty());
    CHECK_FALSE(data.atmospheres.empty());
    CHECK_FALSE(data.terrains.empty());
    CHECK_FALSE(data.weathers.empty());
    CHECK_FALSE(data.civilizations.empty());
    CHECK_FALSE(data.stars.empty());
    CHECK_FALSE(data.regionKinds.empty());
    // Every biome's lists name entries that exist
    for (const BiomeDef& biome : data.biomes)
    {
        INFO(biome.id);
        for (const auto& [id, weight] : biome.atmospheres)
        {
            CHECK(data.Atmosphere(id) != nullptr);
        }
        for (const auto& [id, weight] : biome.terrains)
        {
            CHECK(data.Terrain(id) != nullptr);
        }
        for (const auto& [id, weight] : biome.weathers)
        {
            CHECK(data.Weather(id) != nullptr);
        }
    }
    for (const CivilizationDef& civ : data.civilizations)
    {
        for (const auto& [id, weight] : civ.regions)
        {
            INFO(civ.id << " -> " << id);
            CHECK(data.RegionKind(id) != nullptr);
        }
    }
}

TEST_CASE("A system comes out the same from the same seed, and differently from another; home is the same in every campaign", "[campaign]")
{
    const UniverseData& data = ShippedData();
    const SystemId away{3, -2, 1, 0};
    std::set<std::string> names;
    std::set<std::string> homes;
    for (uint64_t seed = 1; seed <= 20; ++seed)
    {
        const StarSystem a = Universe::Generate(seed, away, data);
        const StarSystem b = Universe::Generate(seed, away, data);
        REQUIRE(a.name == b.name);
        REQUIRE(a.bodies.size() == b.bodies.size());
        for (size_t i = 0; i < a.bodies.size(); ++i)
        {
            CHECK(a.bodies[i].name == b.bodies[i].name);
            CHECK(a.bodies[i].biome == b.bodies[i].biome);
            CHECK(a.bodies[i].seed == b.bodies[i].seed);
            CHECK(a.bodies[i].regions.size() == b.bodies[i].regions.size());
        }
        names.insert(a.name);
        homes.insert(Universe::Generate(seed, SystemId{}, data).name);
    }
    // Twenty seeds, nearly twenty names out there
    CHECK(names.size() >= 15);
    CHECK(homes.size() == 1);
}

TEST_CASE("Home always has a settled world with a hub on it, where the ship itself sets down", "[campaign]")
{
    const UniverseData& data = ShippedData();
    for (uint64_t seed = 1; seed <= 40; ++seed)
    {
        INFO("seed " << seed);
        const StarSystem home = Universe::Generate(seed, SystemId{}, data);
        REQUIRE(home.hub >= 0);
        const Body& world = home.bodies[static_cast<size_t>(home.hub)];
        CHECK(world.kind == BodyKind::Planet);
        CHECK(world.Landable());
        REQUIRE(home.hubRegion >= 0);
        REQUIRE(home.hubRegion < static_cast<int>(world.regions.size()));
        const LandingRegion& hub = world.regions[static_cast<size_t>(home.hubRegion)];
        CHECK(hub.kind == "hub");
        CHECK(hub.charted);
        const RegionKindDef* kind = data.RegionKind(hub.kind);
        REQUIRE(kind != nullptr);
        CHECK(kind->ship);
        // Only one hub, and none of the other places is one
        int hubs = 0;
        for (const LandingRegion& region : world.regions)
        {
            hubs += region.kind == "hub" ? 1 : 0;
        }
        CHECK(hubs == 1);
        CHECK(home.bodies.size() >= 5);
    }
}

TEST_CASE("Every body is something, moons designated as moons, and only solid ones have places to land", "[campaign]")
{
    const UniverseData& data = ShippedData();
    for (uint64_t seed = 1; seed <= 20; ++seed)
    {
        const StarSystem system = Universe::Generate(seed, SystemId{3, 0, -2, 0}, data);
        for (const Body& body : system.bodies)
        {
            INFO(body.name);
            CHECK_FALSE(body.biome.empty());
            CHECK(data.Biome(body.biome) != nullptr);
            if (body.gas)
            {
                CHECK(body.regions.empty());
            }
            if (body.kind == BodyKind::Moon)
            {
                REQUIRE(body.parent >= 0);
                const Body& planet = system.bodies[static_cast<size_t>(body.parent)];
                // A designation of its own ("LV-426")
                CHECK(body.name.rfind("LV-", 0) == 0);
                CHECK(planet.kind == BodyKind::Planet);
                CHECK(body.radius < planet.radius);
                CHECK(body.orbit > 3.0f);
                // Clear of the planet's rings
                CHECK(body.orbit > planet.rings.y * 1.5f);
                for (const Body& other : system.bodies)
                {
                    if (other.kind == BodyKind::Moon && other.parent == body.parent && other.index != body.index)
                    {
                        CHECK(std::abs(other.orbit - body.orbit) > 1.0f);
                        // Further out is slower
                        CHECK((other.orbit > body.orbit) == (other.period > body.period));
                    }
                }
            }
            for (const LandingRegion& region : body.regions)
            {
                CHECK(region.seed != 0);
                CHECK_FALSE(region.designation.empty());
            }
        }
        // Planets go outwards
        float last = 0.0f;
        for (const Body& body : system.bodies)
        {
            if (body.kind == BodyKind::Planet)
            {
                CHECK(body.orbit > last);
                last = body.orbit;
            }
        }
    }
}

TEST_CASE("Planets move along their orbits with the clock, and come back round", "[campaign]")
{
    const StarSystem system = Universe::Generate(7, SystemId{}, ShippedData());
    const Body& planet = system.bodies.front();
    const glm::vec3 now = system.Position(planet.index, 0.0);
    const glm::vec3 later = system.Position(planet.index, planet.period * 0.25);
    const glm::vec3 round = system.Position(planet.index, planet.period);
    CHECK(glm::length(now - later) > planet.orbit * 0.5f);
    CHECK(glm::length(now - round) < 1.0e-3f);
    CHECK(std::abs(glm::length(now) - planet.orbit) < planet.orbit * 0.1f);
}

TEST_CASE("The galaxy has systems around home, the same ones every time, home first", "[campaign]")
{
    Universe universe;
    universe.Reset(99, &ShippedData());
    const std::vector<SystemId> near = universe.Near(glm::vec3(0.0f), 40.0f);
    REQUIRE_FALSE(near.empty());
    CHECK(near.front() == SystemId{});
    CHECK(near.size() > 3);
    Universe again;
    again.Reset(99, &ShippedData());
    CHECK(again.Near(glm::vec3(0.0f), 40.0f) == near);
    for (const SystemId id : near)
    {
        CHECK(SystemId::Unpack(id.Packed()) == id);
        CHECK(universe.System(id) != nullptr);
    }
    // A cell beyond its systems has none to give
    CHECK(universe.System(SystemId{0, 0, 0, 5}) == nullptr);
}

TEST_CASE("A campaign begins with the ship landed at home's hub, home's records known", "[campaign]")
{
    Universe universe;
    universe.Reset(1234, &ShippedData());
    const CampaignState state = CampaignState::Begin("First", 1234, universe);
    const StarSystem* home = universe.System(universe.Home());
    REQUIRE(home != nullptr);
    CHECK(state.body == home->hub);
    CHECK(state.landed);
    CHECK(state.travel.region == home->hubRegion);
    CHECK_FALSE(state.travel.underway);
    CHECK(state.region == -1);
    CHECK(state.credits > 0);
    CHECK((state.Known(home->id.Packed(), home->hub) & CampaignState::kKnownVisited) != 0);
    // Landed is kept in the save
    CampaignState back;
    REQUIRE(CampaignState::FromJson(state.ToJson(), back));
    CHECK(back.landed);
    CHECK(back.pad == state.pad);
    // Is a course plotted and not yet flown
    CampaignState planned = state;
    planned.plan = {true, false, 0, 3, 1};
    CampaignState plannedBack;
    REQUIRE(CampaignState::FromJson(planned.ToJson(), plannedBack));
    CHECK(plannedBack.plan.set);
    CHECK_FALSE(plannedBack.plan.toSystem);
    CHECK(plannedBack.plan.body == 3);
    CHECK(plannedBack.plan.region == 1);
    // Setting out takes off
    CampaignState leaving = state;
    int other = -1;
    for (const Body& body : home->bodies)
    {
        other = other < 0 && body.index != home->hub && body.kind == BodyKind::Planet ? body.index : other;
    }
    REQUIRE(Travel::SetCourse(leaving, *home, other));
    CHECK_FALSE(leaving.landed);
}

TEST_CASE("A campaign written out reads back the same, keeping what it does not know", "[campaign]")
{
    Universe universe;
    universe.Reset(42, &ShippedData());
    CampaignState state = CampaignState::Begin("Round trip", 42, universe);
    state.credits = 12345;
    state.components["field_assembly"] = 2;
    state.upgrades["travel"] = 3;
    state.colors.accent = {0.1f, 0.2f, 0.3f};
    state.travel.underway = true;
    state.travel.target = 4;
    state.travel.position = {1.5f, 0.0f, -2.0f};
    // Somewhere away from home
    state.system = SystemId{1, 0, 0, 0}.Packed();
    state.Learn(state.system, 3, CampaignState::kKnownVisited);
    state.regionChanges[CampaignState::RegionKey(state.system, 3, 2)] = {{"doors", {1, 4}}};
    CampaignState::LogEntry& entry = state.AddLog("planet", CampaignState::BodyKey(state.system, 3), "Scanned", "Seen from orbit.");
    entry.important = true;
    state.story["met_somebody"] = true;
    state.cargo["salvage_plate"] = 5;
    state.extra["fromTheFuture"] = {{"thing", 7}};

    const nlohmann::json json = state.ToJson();
    CampaignState back;
    REQUIRE(CampaignState::FromJson(json, back));
    CHECK(back.name == "Round trip");
    CHECK(back.universeSeed == 42);
    CHECK(back.credits == 12345);
    CHECK(back.Components("field_assembly") == 2);
    CHECK(back.Upgrade("travel") == 3);
    CHECK(back.colors.accent.z == 0.3f);
    CHECK(back.travel.underway);
    CHECK(back.travel.target == 4);
    CHECK(back.Known(state.system, 3) == state.Known(state.system, 3));
    CHECK((back.Known(state.system, 3) & CampaignState::kKnownVisited) != 0);
    CHECK(back.regionChanges.size() == 1);
    REQUIRE(back.log.size() == 1);
    CHECK(back.log.front().important);
    CHECK(back.log.front().title == "Scanned");
    CHECK(back.story["met_somebody"] == true);
    CHECK(back.cargo["salvage_plate"] == 5);
    CHECK(back.extra["fromTheFuture"]["thing"] == 7);
    // Out again, the same
    CHECK(back.ToJson() == json);
}

TEST_CASE("The same log entry is not added twice", "[campaign]")
{
    CampaignState state;
    const uint32_t first = state.AddLog("planet", "0:1", "Found", "").id;
    const uint32_t again = state.AddLog("planet", "0:1", "Found", "").id;
    CHECK(first == again);
    CHECK(state.log.size() == 1);
    CHECK(state.AddLog("planet", "0:2", "Found", "").id != first);
}

TEST_CASE("The store saves a campaign, lists it, loads the newest, and survives a damaged file", "[campaign]")
{
    CampaignStore store(ScratchFolder("campaign_store"));
    Universe universe;
    universe.Reset(5, &ShippedData());
    CampaignState state = CampaignState::Begin("Stored", 5, universe);
    const std::string folder = store.NewFolder(state.name);
    CHECK(folder == "stored");

    state.credits = 100;
    store.Save(folder, state, false);
    CHECK(store.Finish().empty());
    state.credits = 200;
    store.Save(folder, state, true);
    CHECK(store.Finish().empty());

    const std::vector<CampaignSlot> slots = store.List();
    REQUIRE(slots.size() == 1);
    CHECK(slots.front().name == "Stored");
    CHECK(slots.front().folder == folder);

    CampaignState loaded;
    REQUIRE(store.Load(folder, loaded));
    // Saved within the same second, either may be "newest"
    CHECK((loaded.credits == 100 || loaded.credits == 200));

    // The hand-saved file ruined
    {
        std::ofstream ruin(store.FileFor(folder, false), std::ios::trunc);
        ruin << "{ not json";
    }
    REQUIRE(store.Load(folder, loaded));
    CHECK(loaded.credits == 200);

    // Both ruined
    {
        std::ofstream ruin(store.FileFor(folder, true), std::ios::trunc);
        ruin << "";
    }
    std::string error;
    CHECK_FALSE(store.Load(folder, loaded, &error));
    CHECK_FALSE(error.empty());

    CHECK(store.NewFolder("Stored") == "stored_2");
    CHECK(store.Delete(folder));
    CHECK(store.List().empty());
    CHECK_FALSE(store.Delete("../somewhere"));
}

TEST_CASE("Saving over a save keeps the one before as a backup", "[campaign]")
{
    const std::filesystem::path folder = ScratchFolder("safe_write");
    const std::filesystem::path file = folder / "thing.json";
    CHECK(WriteFileSafely(file, "first").empty());
    CHECK(WriteFileSafely(file, "second").empty());
    std::ifstream now(file);
    std::string text;
    now >> text;
    CHECK(text == "second");
    std::ifstream before(file.string() + ".bak");
    before >> text;
    CHECK(text == "first");
}

#include "Game/Campaign/SystemMap.h"
#include "Game/Campaign/Travel.h"

TEST_CASE("The ship flies to a moving planet and arrives at it, sooner with a better drive", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    for (const int tier : {0, 2})
    {
        CampaignState campaign = CampaignState::Begin("Flight", 321, universe);
        // To the planet furthest from where it starts, of the first four
        int target = -1;
        float farthest = 0.0f;
        for (const Body& body : system.bodies)
        {
            if (body.kind == BodyKind::Planet && body.index != campaign.body && body.index < 8)
            {
                const float distance = glm::length(system.Position(body.index, 0.0) - system.Position(campaign.body, 0.0));
                if (distance > farthest)
                {
                    farthest = distance;
                    target = body.index;
                }
            }
        }
        REQUIRE(target >= 0);
        REQUIRE(Travel::SetCourse(campaign, system, target));
        CHECK(campaign.travel.underway);
        CHECK(campaign.body == -1);
        const float expected = Travel::Seconds(farthest, tier);
        float flown = 0.0f;
        bool arrived = false;
        while (flown < expected * 4.0f && !arrived)
        {
            campaign.clock += 0.05;
            flown += 0.05f;
            arrived = Travel::Step(campaign, system, 0.05f, tier);
        }
        INFO("tier " << tier << ": expected about " << expected << " s, flew " << flown << " s");
        REQUIRE(arrived);
        CHECK(campaign.body == target);
        CHECK_FALSE(campaign.travel.underway);
        CHECK(flown > expected * 0.5f);
        CHECK(flown < expected * 2.0f);
    }
    CHECK(Travel::Seconds(1.0f, 3) < Travel::Seconds(1.0f, 0) * 0.5f);
    CHECK(Travel::Seconds(4.0f, 0) < Travel::Seconds(1.0f, 0) * 2.5f);
}

TEST_CASE("A course across the system goes round the star, never through it, and the map's preview shows the same way", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    CampaignState campaign = CampaignState::Begin("Round", 321, universe);
    // The ship dead opposite a planet, across the star from it, at rest
    int target = -1;
    for (const Body& body : system.bodies)
    {
        target = target < 0 && body.kind == BodyKind::Planet && body.orbit > 0.8f ? body.index : target;
    }
    REQUIRE(target >= 0);
    const glm::vec3 there = system.Position(target, campaign.clock);
    campaign.body = -1;
    campaign.travel.underway = true;
    campaign.travel.position = -there;
    campaign.travel.velocity = glm::vec3(0.0f);
    campaign.travel.target = target;
    const float clearance = Travel::StarClearance(system, glm::vec3(campaign.travel.position), there);
    REQUIRE(clearance > 0.0f);

    const std::vector<glm::vec3> preview = Travel::Preview(campaign, system, 0, 64);
    REQUIRE(preview.size() > 4);
    float previewClosest = 1.0e9f;
    for (const glm::vec3& point : preview)
    {
        previewClosest = std::min(previewClosest, glm::length(point));
    }
    CHECK(previewClosest > clearance * 0.6f);

    float closest = 1.0e9f;
    bool arrived = false;
    for (int step = 0; step < 200000 && !arrived; ++step)
    {
        campaign.clock += 0.05;
        arrived = Travel::Step(campaign, system, 0.05f, 0);
        closest = std::min(closest, static_cast<float>(glm::length(campaign.travel.position)));
    }
    INFO("kept " << closest << " AU from the star; clearance " << clearance);
    REQUIRE(arrived);
    CHECK(campaign.body == target);
    CHECK(closest > clearance * 0.6f);
}

TEST_CASE("A new destination part way is simply steered for, and no destination is coming to rest", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    CampaignState campaign = CampaignState::Begin("Redirect", 321, universe);
    const int first = campaign.body == 0 ? 1 : 0;
    const int second = campaign.body == 2 ? 3 : 2;
    REQUIRE(Travel::SetCourse(campaign, system, first));
    for (int i = 0; i < 400; ++i)
    {
        campaign.clock += 0.05;
        Travel::Step(campaign, system, 0.05f, 0);
    }
    REQUIRE(campaign.travel.underway);
    REQUIRE(Travel::SetCourse(campaign, system, second));
    bool arrived = false;
    for (int i = 0; i < 20000 && !arrived; ++i)
    {
        campaign.clock += 0.05;
        arrived = Travel::Step(campaign, system, 0.05f, 0);
    }
    CHECK(arrived);
    CHECK(campaign.body == second);

    // Off again, then stopped
    REQUIRE(Travel::SetCourse(campaign, system, first));
    for (int i = 0; i < 200; ++i)
    {
        campaign.clock += 0.05;
        Travel::Step(campaign, system, 0.05f, 0);
    }
    REQUIRE(Travel::SetCourse(campaign, system, -1));
    bool stopped = false;
    for (int i = 0; i < 20000 && !stopped; ++i)
    {
        campaign.clock += 0.05;
        stopped = Travel::Step(campaign, system, 0.05f, 0);
    }
    CHECK(stopped);
    CHECK(campaign.body == -1);
    CHECK_FALSE(campaign.travel.underway);
    // Nowhere to go from where it is already
    CHECK_FALSE(Travel::SetCourse(campaign, system, -1));
}

TEST_CASE("The map draws planets outwards in order, moons by their planets, and picks what is under the pointer", "[campaign][map]")
{
    const StarSystem system = Universe::Generate(55, SystemId{}, ShippedData());
    const auto drawn = SystemMapView::Layout(system, 0.0);
    REQUIRE(drawn.size() == system.bodies.size());
    float last = 0.0f;
    for (const Body& body : system.bodies)
    {
        const SystemMapView::Drawn& at = drawn[body.index];
        if (body.kind == BodyKind::Planet)
        {
            const float out = glm::length(at.at);
            CHECK(out > last);
            last = out;
        }
        else if (body.parent >= 0)
        {
            const SystemMapView::Drawn& planet = drawn[static_cast<size_t>(body.parent)];
            CHECK(glm::length(at.at - planet.at) > planet.radius + at.radius);
            for (const SystemMapView::Drawn& other : drawn)
            {
                if (system.bodies[static_cast<size_t>(other.index)].kind == BodyKind::Planet && other.index != body.parent)
                {
                    CHECK(glm::length(at.at - planet.at) < glm::length(at.at - other.at));
                }
            }
        }
    }
    // Nothing drawn over anything else
    for (const uint64_t seed : {55ull, 7ull, 1234ull, 98765ull})
    {
        const StarSystem other = Universe::Generate(seed, SystemId{}, ShippedData());
        for (const double clock : {0.0, 1000.0, 54321.0})
        {
            const auto shown = SystemMapView::Layout(other, clock);
            for (size_t a = 0; a < shown.size(); ++a)
            {
                for (size_t b = a + 1; b < shown.size(); ++b)
                {
                    INFO("seed " << seed << " clock " << clock << " bodies " << a << " and " << b);
                    CHECK(glm::length(shown[a].at - shown[b].at) > shown[a].radius + shown[b].radius);
                }
            }
        }
    }
    SystemMapView view;
    const SystemMapView::Drawn& planet = drawn[0];
    view.Focus(planet.at, 4.0f);
    for (int i = 0; i < 200; ++i)
    {
        view.Update(0.05f);
    }
    CHECK(view.Pick({0.5f, 0.5f}, drawn, 16.0f / 9.0f, false) == planet.index);
    CHECK(view.Pick({0.02f, 0.02f}, drawn, 16.0f / 9.0f, false) != planet.index);
}

TEST_CASE("Two suns: a close pair stand clear of every orbit on the map and share their light, a far one is outside them all", "[campaign][map]")
{
    Universe universe;
    universe.Reset(99, &ShippedData());
    int close = 0;
    int far = 0;
    for (const SystemId id : universe.Near(glm::vec3(0.0f), 90.0f))
    {
        {
            const StarSystem* there = universe.System(id);
            REQUIRE(there != nullptr);
            const StarSystem& system = *there;
            if (!system.HasCompanion() || system.bodies.empty())
            {
                continue;
            }
            const std::vector<SystemMapView::Drawn> drawn = SystemMapView::Layout(system, 0.0);
            for (const double clock : {0.0, 5000.0, 21000.0})
            {
                const std::vector<SystemMapView::Sun> suns = SystemMapView::Suns(system, clock);
                REQUIRE(suns.size() == 2);
                CHECK(glm::distance(suns[0].at, suns[1].at) > suns[0].radius + suns[1].radius);
                for (const Body& body : system.bodies)
                {
                    if (body.kind != BodyKind::Planet)
                    {
                        continue;
                    }
                    const float orbit = glm::length(drawn[body.index].at);
                    if (system.ClosePair())
                    {
                        for (const SystemMapView::Sun& sun : suns)
                        {
                            CHECK(glm::length(sun.at) + sun.radius < orbit - drawn[body.index].radius);
                        }
                    }
                    else
                    {
                        CHECK(glm::length(suns[1].at) - suns[1].radius > orbit);
                    }
                }
            }
            CHECK(system.SecondShare() >= 0.0f);
            CHECK(system.SecondShare() <= 0.5f + 1.0e-4f);
            CHECK((system.SecondShare() > 0.0f) == system.ClosePair());
            ++(system.ClosePair() ? close : far);
        }
    }
    CHECK(close > 0);
    CHECK(far > 0);
}

TEST_CASE("The ship crosses to another system, arrives at its edge, and can be turned part way", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(77, &ShippedData());
    CampaignState campaign = CampaignState::Begin("Crossing", 77, universe);
    const std::vector<SystemId> near = universe.Near(glm::vec3(0.0f), 40.0f);
    REQUIRE(near.size() >= 3);
    const uint64_t first = near[1].Packed();
    const uint64_t second = near[2].Packed();
    // The first drive is for the ship's own system only
    CHECK_FALSE(Travel::SetSystemCourse(campaign, universe, first, 0));
    REQUIRE(Travel::SetSystemCourse(campaign, universe, first, Travel::kCrossingTier));
    CHECK(campaign.travel.interstellar);
    CHECK(campaign.body == -1);
    // Not straight away
    CHECK(campaign.travel.duration >= 60.0f);
    CHECK(Travel::InterstellarSeconds(10.0f, 4) < Travel::InterstellarSeconds(10.0f, 0));
    // Half way, it is between them
    campaign.clock += campaign.travel.duration * 0.5;
    const glm::vec3 between = Travel::GalaxyPosition(campaign, universe);
    CHECK(glm::length(between - universe.SystemPosition(SystemId{})) > 0.1f);
    // A drive reaches only so far
    const uint64_t far = near.back().Packed();
    const float farAway = glm::length(universe.SystemPosition(near.back()) - between);
    if (farAway > Travel::CrossingRange(Travel::kCrossingTier))
    {
        CampaignState copy = campaign;
        CHECK_FALSE(Travel::SetSystemCourse(copy, universe, far, Travel::kCrossingTier));
    }
    CHECK(Travel::CrossingRange(0) == 0.0f);
    CHECK(Travel::CrossingRange(3) > Travel::CrossingRange(1));
    REQUIRE(Travel::SetSystemCourse(campaign, universe, second, 4));
    CHECK(glm::length(campaign.travel.fromGalaxy - between) < 1.0e-3f);
    CHECK_FALSE(Travel::StepInterstellar(campaign, universe));
    // No course to a planet while between the stars
    CHECK_FALSE(Travel::SetCourse(campaign, *universe.System(universe.Home()), 0));
    campaign.clock += campaign.travel.duration + 1.0;
    REQUIRE(Travel::StepInterstellar(campaign, universe));
    CHECK(campaign.system == second);
    CHECK_FALSE(campaign.travel.interstellar);
    CHECK_FALSE(campaign.travel.underway);
    CHECK(campaign.body == -1);
    // At the edge of the new system, outside its planets
    const StarSystem& arrived = *universe.System(second);
    float outermost = 0.0f;
    for (const Body& body : arrived.bodies)
    {
        outermost = body.kind == BodyKind::Planet ? std::max(outermost, body.orbit) : outermost;
    }
    CHECK(glm::length(campaign.travel.position) > outermost);
    // A glance at a system agrees with the system
    CHECK(universe.Glance(SystemId::Unpack(second)).name == arrived.name);
    CHECK(universe.Glance(SystemId::Unpack(second)).star == arrived.star);
    // The crossing is kept in a save
    REQUIRE(Travel::SetSystemCourse(campaign, universe, first, 2));
    CampaignState back;
    REQUIRE(CampaignState::FromJson(campaign.ToJson(), back));
    CHECK(back.travel.interstellar);
    CHECK(back.travel.toSystem == first);
    CHECK(back.travel.duration == campaign.travel.duration);
}

TEST_CASE("Setting out from orbit turns first, leaves gently, never passes through a world, and arrives in orbit", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    for (const int destination : {0, 3})
    {
        CampaignState campaign = CampaignState::Begin("Flight", 321, universe);
        const int home = campaign.body;
        if (destination == home)
        {
            continue;
        }
        INFO("to " << destination);
        REQUIRE(Travel::SetCourse(campaign, system, destination));
        const Body& from = *system.Find(home);
        const Body& to = *system.Find(destination);
        const float align = Travel::AlignSeconds(campaign, system);
        CHECK(align >= 4.0f * Travel::Pace(campaign));
        CHECK(align <= 45.0f * Travel::Pace(campaign));
        constexpr float kEarth = 4.26e-5f;
        bool arrived = false;
        float closestToAWorld = 1.0e9f;
        float lastFromHome = 0.0f;
        bool steadilyAway = true;
        for (int step = 0; step < 60000 && !arrived; ++step)
        {
            campaign.clock += 0.05;
            arrived = Travel::Step(campaign, system, 0.05f, 0);
            const double t = campaign.clock - campaign.travel.setOut;
            // Arrived, its place is the world's own
            for (const Body* body : {&from, &to})
            {
                if (arrived)
                {
                    break;
                }
                const float distance = static_cast<float>(glm::length(system.PositionD(body->index, campaign.clock) - campaign.travel.position));
                closestToAWorld = std::min(closestToAWorld, distance / (std::max(body->radius, 0.02f) * kEarth));
            }
            const float fromHome = static_cast<float>(glm::length(system.PositionD(home, campaign.clock) - campaign.travel.position));
            if (t < align)
            {
                // Curving out, near the world and carried along with it
                CHECK(fromHome < Travel::OrbitRadius(from) * 6.0f);
            }
            else if (t < align + 12.0 && !arrived)
            {
                // Away, gathering way
                steadilyAway = steadilyAway && fromHome >= lastFromHome * 0.999f;
                if (t > align + 5.0 && t < align + 5.05)
                {
                    CHECK(fromHome < Travel::OrbitRadius(from) * 14.0f);
                }
            }
            lastFromHome = fromHome;
        }
        REQUIRE(arrived);
        CHECK(steadilyAway);
        CHECK(campaign.body == destination);
        CHECK(closestToAWorld > 1.0f);
        // In orbit where it came in, from now
        CHECK(glm::length(campaign.travel.orbitOut) > 0.99f);
        CHECK(campaign.travel.orbitSince == campaign.clock);
        glm::vec3 out;
        glm::vec3 along;
        Travel::OrbitFrame(campaign, system, destination, campaign.clock, out, along);
        CHECK(glm::dot(out, campaign.travel.orbitOut) > 0.999f);
        CHECK(std::abs(glm::dot(out, along)) < 1.0e-4f);
    }
}

TEST_CASE("Outposts have owners: Kestrel is CIRRA's, the rest are a mix, each from its own seed", "[campaign][universe]")
{
    const UniverseData& data = ShippedData();
    REQUIRE(data.Owner("cirra") != nullptr);
    REQUIRE(data.Owner("independent") != nullptr);
    REQUIRE(data.Owner("industrial") != nullptr);
    REQUIRE(data.Owner("abandoned") != nullptr);
    CHECK(data.Owner("cirra")->mark);
    CHECK(data.Owner("abandoned")->abandoned);
    CHECK(data.Owner("independent")->operatorNumber);

    std::map<std::string, int> seen;
    for (uint64_t seed = 1; seed <= 12; ++seed)
    {
        Universe universe;
        universe.Reset(seed, &data);
        const StarSystem& home = *universe.System(universe.Home());
        const Body* world = home.Find(home.hub);
        REQUIRE(world != nullptr);
        INFO("universe " << seed);
        CHECK(world->regions[static_cast<size_t>(home.hubRegion)].owner == "cirra");
        for (const SystemId& id : universe.Near(glm::vec3(0.0f), 60.0f))
        {
            const StarSystem* system = universe.System(id.Packed());
            const Body* hubWorld = system != nullptr ? system->Find(system->hub) : nullptr;
            if (hubWorld == nullptr || id.Packed() == home.id.Packed())
            {
                continue;
            }
            const LandingRegion& hub = hubWorld->regions[static_cast<size_t>(system->hubRegion)];
            ++seen[hub.owner];
            CHECK(data.Owner(hub.owner) != nullptr);
            CHECK(hub.operatorNumber >= 100);
            CHECK(hub.operatorNumber <= 9999);
            // The same again, built again
            Universe again;
            again.Reset(seed, &data);
            const StarSystem* same = again.System(id.Packed());
            REQUIRE(same != nullptr);
            CHECK(same->Find(same->hub)->regions[static_cast<size_t>(same->hubRegion)].owner == hub.owner);
        }
    }
    for (const char* owner : {"cirra", "independent", "industrial", "abandoned"})
    {
        INFO(owner);
        CHECK(seen[owner] > 0);
    }
}

TEST_CASE("No course passes through any world on the way: between a planet and its moons, moon to moon, and on to other planets", "[campaign][travel]")
{
    constexpr float kEarth = 4.26e-5f;
    int trips = 0;
    for (const uint64_t seed : {321ull, 77ull, 9001ull})
    {
        Universe universe;
        universe.Reset(seed, &ShippedData());
        const StarSystem& system = *universe.System(universe.Home());
        // The trips most likely to go through something
        std::vector<std::pair<int, int>> courses;
        for (const Body& moon : system.bodies)
        {
            if (moon.kind != BodyKind::Moon)
            {
                continue;
            }
            courses.emplace_back(moon.parent, moon.index);
            courses.emplace_back(moon.index, moon.parent);
            for (const Body& other : system.bodies)
            {
                if (other.index != moon.index && ((other.kind == BodyKind::Moon && other.parent == moon.parent) ||
                                                  (other.kind == BodyKind::Planet && other.index != moon.parent && courses.size() % 3 == 0)))
                {
                    courses.emplace_back(moon.index, other.index);
                }
            }
        }
        for (const auto& [from, to] : courses)
        {
            INFO("seed " << seed << " from " << from << " to " << to);
            CampaignState campaign = CampaignState::Begin("Flight", seed, universe);
            campaign.body = from;
            campaign.landed = false;
            campaign.clock = 5000.0 + static_cast<double>(from * 37 + to * 11);
            campaign.travel.orbitSince = campaign.clock - 100.0;
            REQUIRE(Travel::SetCourse(campaign, system, to));
            bool arrived = false;
            float closest = 1.0e9f;
            for (int step = 0; step < 80000 && !arrived; ++step)
            {
                campaign.clock += 0.1;
                arrived = Travel::Step(campaign, system, 0.1f, 0);
                if (arrived)
                {
                    break;
                }
                for (const Body& body : system.bodies)
                {
                    const float distance = static_cast<float>(glm::length(system.PositionD(body.index, campaign.clock) - campaign.travel.position));
                    closest = std::min(closest, distance / (std::max(body.radius, 0.02f) * kEarth));
                }
            }
            ++trips;
            CHECK(arrived);
            CHECK(campaign.body == to);
            // Never inside a world, nor nearer one than the lowest orbit
            CHECK(closest > 1.3f);
        }
    }
    CHECK(trips > 5);
}

TEST_CASE("The time left to arrive counts down with the trip, as the ship is really moving", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    CampaignState campaign = CampaignState::Begin("Flight", 321, universe);
    const int destination = campaign.body == 0 ? 3 : 0;
    REQUIRE(Travel::SetCourse(campaign, system, destination));
    std::vector<std::pair<double, float>> said;
    bool arrived = false;
    int step = 0;
    for (; step < 200000 && !arrived; ++step)
    {
        if (step % 400 == 0)
        {
            said.emplace_back(campaign.clock, Travel::TimeLeft(campaign, system, 0));
        }
        campaign.clock += 0.05;
        arrived = Travel::Step(campaign, system, 0.05f, 0);
    }
    REQUIRE(arrived);
    REQUIRE(said.size() > 4);
    for (const auto& [when, left] : said)
    {
        const float really = static_cast<float>(campaign.clock - when);
        INFO("at " << when << " said " << left << " s, really " << really << " s");
        CHECK(std::abs(left - really) < std::max(0.1f * really, 3.0f));
    }
}

TEST_CASE("Picking where to go down, the ship goes round its orbit to be over it, and holds there as the world turns", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    CampaignState campaign = CampaignState::Begin("Over", 321, universe);
    const int body = campaign.body;
    Travel::Lift(campaign);

    // A direction on the globe out into the system and back is itself
    const glm::vec3 somewhere = glm::normalize(glm::vec3(0.3f, 0.5f, -0.8f));
    CHECK(glm::distance(system.Over(body, system.FromOver(body, somewhere, 1234.0), 1234.0), somewhere) < 1.0e-4f);

    // Over the far side of the world from where it is, it takes a while
    glm::vec3 out;
    glm::vec3 along;
    Travel::OrbitFrame(campaign, system, body, campaign.clock, out, along);
    const glm::vec3 here = system.Over(body, out, campaign.clock);
    Travel::MoveOver(campaign, system, body, -here, 0);
    const float far = Travel::SecondsToOver(campaign);
    CHECK(far > 30.0f);
    CampaignState near = campaign;
    near.travel.overAt = glm::vec3(0.0f);
    Travel::MoveOver(near, system, body, glm::normalize(here + glm::vec3(0.0f, 0.2f, 0.0f)), 0);
    CHECK(Travel::SecondsToOver(near) < far);

    // It starts from where it was, and ends over the place
    CHECK(glm::distance(Travel::OverGlobe(campaign, campaign.clock), here) < 1.0e-3f);
    campaign.clock += static_cast<double>(far) + 1.0;
    CHECK(Travel::SecondsToOver(campaign) == 0.0f);
    CHECK(glm::distance(Travel::OverGlobe(campaign, campaign.clock), -here) < 1.0e-3f);
    for (const double later : {0.0, 600.0, 5000.0})
    {
        Travel::OrbitFrame(campaign, system, body, campaign.clock + later, out, along);
        CHECK(glm::distance(system.Over(body, out, campaign.clock + later), -here) < 1.0e-3f);
    }
}

TEST_CASE("A place close behind the ship is reached, not circled round and round", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    CampaignState start = CampaignState::Begin("Close", 321, universe);
    const int body = start.body;
    Travel::Lift(start);
    glm::vec3 out;
    glm::vec3 along;
    Travel::OrbitFrame(start, system, body, start.clock, out, along);
    const glm::vec3 here = system.Over(body, out, start.clock);
    const glm::vec3 ahead = glm::normalize(system.Over(body, along, start.clock) - here * glm::dot(system.Over(body, along, start.clock), here));
    const glm::vec3 side = glm::cross(here, ahead);
    for (int i = 0; i < 400; ++i)
    {
        // Just behind and about, from a hair to a few degrees away
        const float round = static_cast<float>(i) * 2.399963f;
        const float away = 0.002f + 0.06f * static_cast<float>(i % 20) / 20.0f;
        const glm::vec3 there = glm::normalize(here + (ahead * std::cos(round) + side * std::sin(round)) * away);
        CampaignState campaign = start;
        Travel::MoveOver(campaign, system, body, there, 0);
        INFO("place " << i << " away " << away);
        CHECK(Travel::SecondsToOver(campaign) < 40.0f);
        campaign.clock += static_cast<double>(Travel::SecondsToOver(campaign)) + 1.0;
        CHECK(glm::distance(Travel::OverGlobe(campaign, campaign.clock), there) < 1.0e-3f);
    }
}

TEST_CASE("Past the fastest tier the drive is no quicker within a system", "[campaign][travel]")
{
    CHECK(Travel::Acceleration(Travel::kFastestTier + 6) == Travel::Acceleration(Travel::kFastestTier));
    CHECK(Travel::Gentleness(12) == Travel::Gentleness(Travel::kFastestTier));
    CHECK(Travel::Seconds(1.0f, 12) == Travel::Seconds(1.0f, Travel::kFastestTier));
    // Still something seen to happen
    CHECK(Travel::Seconds(1.0f, 12) > 5.0f);
    CHECK(Travel::Acceleration(Travel::kFastestTier) > Travel::Acceleration(Travel::kFastestTier - 1));
}

TEST_CASE("Going round to be over a place, the ship's way round never swings at once -- not even as it gets there", "[campaign][travel]")
{
    Universe universe;
    universe.Reset(321, &ShippedData());
    const StarSystem& system = *universe.System(universe.Home());
    CampaignState campaign = CampaignState::Begin("Way", 321, universe);
    const int body = campaign.body;
    Travel::Lift(campaign);
    glm::vec3 out;
    glm::vec3 along;
    Travel::OrbitFrame(campaign, system, body, campaign.clock, out, along);
    const glm::vec3 here = system.Over(body, out, campaign.clock);
    // A good way round
    const glm::vec3 wasGoing = along;
    const glm::vec3 there = glm::normalize(glm::cross(here, glm::vec3(0.0f, 1.0f, 0.0f)) + here * 0.3f);
    Travel::MoveOver(campaign, system, body, there, 0);
    // Setting off the way it was going already
    Travel::OrbitFrame(campaign, system, body, campaign.clock, out, along);
    CHECK(glm::dot(along, wasGoing) > 0.99f);
    const double end = campaign.clock + static_cast<double>(Travel::SecondsToOver(campaign));
    glm::vec3 last{0.0f};
    for (double t = campaign.clock; t < end + 20.0; t += 0.25)
    {
        Travel::OrbitFrame(campaign, system, body, t, out, along);
        INFO("at " << t - campaign.clock << " s of " << end - campaign.clock);
        CHECK(std::abs(glm::length(along) - 1.0f) < 1.0e-3f);
        if (glm::length(last) > 0.5f)
        {
            CHECK(glm::dot(along, last) > 0.995f);
        }
        last = along;
    }
}

TEST_CASE("Places to land are where the globe shows ground, or sea on a sea world", "[campaign][planet]")
{
    // The shuttle going down to one sees it coming up out of the window
    int checked = 0;
    int onWhatTheyShouldBe = 0;
    for (uint64_t seed = 1; seed <= 6; ++seed)
    {
        for (int16_t x = -2; x <= 2; ++x)
        {
            const StarSystem system = Universe::Generate(seed, SystemId{x, 0, static_cast<int16_t>(1 - x), 0}, ShippedData());
            for (const Body& body : system.bodies)
            {
                if (body.gas || body.oceanAmount <= 0.001f)
                {
                    continue;
                }
                for (const LandingRegion& region : body.regions)
                {
                    const bool land = PlanetLand::Land(PlanetLand::Globe(region.latLon), PlanetLand::LookSeed(body.seed), body.oceanAmount, 0.0f);
                    ++checked;
                    onWhatTheyShouldBe += body.biome == "oceanic" ? !land : land;
                }
            }
        }
    }
    REQUIRE(checked > 20);
    // A world with hardly any ground may have none near enough to some
    CHECK(onWhatTheyShouldBe >= checked * 9 / 10);
}

TEST_CASE("Deposits are found where their world has them, out on the open ground, the same every time", "[campaign][resources]")
{
    ResourceRules rules;
    std::string error;
    REQUIRE(rules.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "resources.json", &error));
    // Every resource is an item to carry
    for (const ResourceDef& def : rules.All())
    {
        CHECK(def.value > 0);
        CHECK(def.key.rfind(def.salvage > 0.0f ? "salvage_" : "res_", 0) == 0);
    }
    const SitePlan site = SitePlan::Generate(4242);
    const std::vector<Deposit> a = rules.Place(site, 4242, "frozen");
    const std::vector<Deposit> b = rules.Place(site, 4242, "frozen");
    REQUIRE(a.size() >= 3);
    REQUIRE(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i)
    {
        CHECK(a[i].key == b[i].key);
        CHECK(a[i].at == b[i].at);
        CHECK(a[i].units >= 2);
        CHECK_FALSE(site.InBuilding({a[i].at.x, a[i].at.z}, 5.0f));
        const ResourceDef* def = rules.Find(a[i].key);
        REQUIRE(def != nullptr);
        CHECK(def->biomes.count("frozen") == 1);
    }
    // Nothing to dig on a gas giant
    CHECK(rules.Place(site, 4242, "gas_cold").empty());
    // What a hold is worth
    CHECK(rules.ValueOf({{"res_iron", 3}}) == 3 * rules.Find("res_iron")->value);
}

TEST_CASE("The moment a campaign was saved at is kept whole, whatever is in it", "[campaign][save]")
{
    CampaignState state;
    // None, none written
    CHECK_FALSE(state.ToJson().contains("moment"));
    state.moment = {{"map", "site"}, {"players", {{"abc", {{"at", {1.5, 2.0, -3.0}}, {"health", 41.0}}}}}, {"derelict", {{"decks", 4}}}};
    CampaignState back;
    REQUIRE(CampaignState::FromJson(nlohmann::json::parse(state.ToJson().dump()), back));
    CHECK(back.moment == state.moment);
    // One from before, or broken
    nlohmann::json old = state.ToJson();
    old["moment"] = 12;
    REQUIRE(CampaignState::FromJson(old, back));
    CHECK(back.moment.empty());
}

TEST_CASE("Stations and ships adrift are places of their own, by a planet or alone between the orbits", "[campaign][universe]")
{
    const UniverseData data = ShippedData();
    int alone = 0;
    int near = 0;
    for (uint64_t seed = 1; seed <= 60; ++seed)
    {
        const SystemId id = seed <= 20 ? SystemId{} : SystemId{static_cast<int16_t>(seed), 0, 1, 0};
        const StarSystem system = Universe::Generate(seed, id, data);
        int here = 0;
        bool stations = false;
        for (const Body& body : system.bodies)
        {
            INFO("seed " << seed << " " << body.name);
            // After every world, so none of those has another number for it
            CHECK((body.kind == BodyKind::Station || !stations));
            stations = stations || body.kind == BodyKind::Station;
            for (const LandingRegion& region : body.regions)
            {
                const RegionKindDef* kind = data.RegionKind(region.kind);
                REQUIRE(kind != nullptr);
                CHECK(kind->space == (body.kind == BodyKind::Station));
            }
            if (body.kind != BodyKind::Station)
            {
                continue;
            }
            ++here;
            CHECK(body.regions.size() == 1);
            CHECK_FALSE(body.Landable());
            (body.parent < 0 ? alone : near) += 1;
            for (const double clock : {0.0, 777.0, 40000.0, 900000.0})
            {
                for (const Body& other : system.bodies)
                {
                    if (other.index != body.index)
                    {
                        const double apart = glm::length(system.PositionD(body.index, clock) - system.PositionD(other.index, clock));
                        CHECK(apart > 1.3 * static_cast<double>(Travel::OrbitRadius(other)));
                    }
                }
            }
        }
        // Enough to go to from the start
        CHECK((seed > 20 || here >= 3));
    }
    CHECK(alone > 20);
    CHECK(near > 20);
}

TEST_CASE("Some systems have something great far off in their sky, the same one every time", "[universe]")
{
    std::array<int, SkySight::kKinds> found{};
    for (uint64_t i = 0; i < 4000; ++i)
    {
        const uint64_t seed = i * 0x9E3779B97F4A7C15ull + 77u;
        const SkySight sight = SkySight::Of(seed);
        ++found[static_cast<size_t>(sight.kind)];
        const SkySight again = SkySight::Of(seed);
        REQUIRE(again.kind == sight.kind);
        REQUIRE(again.towards == sight.towards);
        if (sight.kind != SkySight::Kind::None)
        {
            REQUIRE(std::abs(glm::length(sight.towards) - 1.0f) < 1.0e-4f);
            REQUIRE(sight.towards.z < 0.0f);
            REQUIRE(sight.size > 0.02f);
        }
    }
    CHECK(found[0] > 2400);
    for (int i = 1; i < SkySight::kKinds; ++i)
    {
        INFO(SkySight::Name(static_cast<SkySight::Kind>(i)));
        CHECK(found[static_cast<size_t>(i)] > 80);
    }
}

TEST_CASE("The sun is hidden as far as another world is over it, and no further", "[universe]")
{
    // Apart, touching, over the middle of it, and wholly behind
    CHECK(PlanetLand::SunHidden(0.005f, 0.01f, 0.02f) == 0.0f);
    CHECK(PlanetLand::SunHidden(0.005f, 0.01f, 0.015f) == 0.0f);
    CHECK(PlanetLand::SunHidden(0.005f, 0.01f, 0.004f) == 1.0f);
    CHECK(std::abs(PlanetLand::SunHidden(0.01f, 0.005f, 0.0f) - 0.25f) < 1.0e-4f);
    // Never less as it comes over
    float before = 0.0f;
    for (int i = 0; i <= 100; ++i)
    {
        const float hidden = PlanetLand::SunHidden(0.005f, 0.0052f, 0.0102f * (1.0f - static_cast<float>(i) / 100.0f));
        CHECK(hidden >= before - 1.0e-3f);
        before = hidden;
    }
    CHECK(before == 1.0f);
}
