#include "Game/World/FacilityCondition.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMall.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/PropKit.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SitePrints.h"
#include "Engine/Navigation/NavMesh.h"
#include "Engine/Render/Primitives.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <cmath>
#include <map>
#include <set>
#include <string>

using namespace pred;

// The generated facility, as a plan

TEST_CASE("The same seed plans the same facility, and another seed another one", "[facility]")
{
    const FacilityLayout a = FacilityLayout::Generate(1234);
    const FacilityLayout b = FacilityLayout::Generate(1234);
    const FacilityLayout c = FacilityLayout::Generate(1235);
    CHECK(a.cells == b.cells);
    CHECK(a.doors.size() == b.doors.size());
    CHECK(a.things.size() == b.things.size());
    CHECK(a.cells != c.cells);
}

TEST_CASE("Every facility can be walked from the way in, round loops, with nothing locked away that matters",
          "[facility]")
{
    int withDucts = 0;
    int withLoops = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed)
    {
        INFO("seed " << seed);
        const FacilityLayout plan = FacilityLayout::Generate(seed);
        REQUIRE(plan.floors >= 2);
        REQUIRE(plan.entranceRoom >= 0);
        CHECK(plan.lairRoom >= 0);
        CHECK(plan.lairRoom != plan.entranceRoom);
        CHECK(plan.rooms.size() >= 12);

        // Every floor reached by a stairwell from the one below
        for (int f = 0; f + 1 < plan.floors; ++f)
        {
            CHECK(std::any_of(plan.stairwells.begin(), plan.stairwells.end(),
                              [&](const FacilityLayout::Stairwell& well) { return well.floor == f; }));
        }

        // Through every door, everything
        const std::vector<bool> all = plan.Reachable(true);
        const std::vector<bool> open = plan.Reachable(false);
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            CHECK(all[plan.Index(room.floor, room.min.x, room.min.y)]);
            const bool lockedIn = std::any_of(plan.doors.begin(), plan.doors.end(), [&](const FacilityLayout::Door& d)
                                              { return d.locked && d.room == static_cast<int>(r); });
            if (!lockedIn)
            {
                CHECK(open[plan.Index(room.floor, room.min.x, room.min.y)]);
            }
        }
        for (const FacilityLayout::Stairwell& well : plan.stairwells)
        {
            CHECK(open[plan.Index(well.floor, well.min.x, well.min.y)]);
            CHECK(open[plan.Index(well.floor + 1, well.min.x, well.min.y)]);
        }
        if (std::any_of(plan.doors.begin(), plan.doors.end(), [](const FacilityLayout::Door& d) { return d.locked; }))
        {
            bool found = false;
            for (const FacilityLayout::Placed& thing : plan.things)
            {
                if (thing.thing == FacilityLayout::Thing::Keycard)
                {
                    found = true;
                    CHECK(open[plan.Index(thing.floor, static_cast<int>(thing.at.x), static_cast<int>(thing.at.y))]);
                }
            }
            CHECK(found);
        }

        for (size_t d = 0; d < plan.doors.size() && withLoops < static_cast<int>(seed); ++d)
        {
            FacilityLayout without = plan;
            without.doors.erase(without.doors.begin() + static_cast<long>(d));
            const std::vector<bool> still = without.Reachable(true);
            bool whole = true;
            for (const FacilityLayout::Room& room : plan.rooms)
            {
                whole = whole && still[plan.Index(room.floor, room.min.x, room.min.y)];
            }
            if (whole)
            {
                ++withLoops;
            }
        }

        for (const FacilityLayout::Duct& duct : plan.ducts)
        {
            CHECK(duct.cells.size() >= 2);
            CHECK_FALSE(duct.mouths.empty());
            for (const glm::ivec2 cell : duct.cells)
            {
                CHECK(plan.At(duct.floor, cell.x, cell.y) == FacilityLayout::Cell::Duct);
            }
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                const FacilityLayout::Cell there = plan.At(duct.floor, mouth.open.x, mouth.open.y);
                CHECK((there == FacilityLayout::Cell::Room || there == FacilityLayout::Cell::Corridor));
                CHECK(std::abs(mouth.open.x - mouth.duct.x) + std::abs(mouth.open.y - mouth.duct.y) == 1);
            }
        }
        withDucts += plan.ducts.size() >= static_cast<size_t>(plan.floors) ? 1 : 0;
    }
    // Nearly every facility has loops and a vent or more a floor
    CHECK(withLoops >= 36);
    CHECK(withDucts >= 32);
}

TEST_CASE("Every room of a facility is big enough for what it is for, and has something in it", "[facility][rooms]")
{
    using P = FacilityLayout::Purpose;
    const auto least = [](P purpose)
    {
        switch (purpose)
        {
        case P::Servers:
        case P::Control:
        case P::Lab:
        case P::Medbay:
        case P::Mess:
        case P::Workshop:
        case P::Plant:
        case P::Warehouse: return 4;
        default: return 2;
        }
    };
    std::string bad;
    for (uint32_t seed = 1; seed <= 120; ++seed)
    {
        FacilityLayout::Options options;
        options.program = static_cast<FacilityLayout::Program>(seed % 8);
        options.basements = static_cast<int>(seed % 3 == 0);
        options.width = 14 + static_cast<int>(seed % 4) * 4;
        options.depth = 14 + static_cast<int>(seed % 5) * 3;
        options.massing = static_cast<FacilityLayout::Massing>(seed % 9);
        const FacilityLayout plan = FacilityLayout::Generate(seed, options);
        for (size_t r = 0; r < plan.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = plan.rooms[r];
            const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
            const int area = size.x * size.y;
            const size_t things = static_cast<size_t>(std::count_if(plan.fittings.begin(), plan.fittings.end(), [&](const FacilityLayout::Fitted& fitted)
                                                                    { return plan.RoomAt(fitted.floor, static_cast<int>(fitted.at.x), static_cast<int>(fitted.at.y)) == static_cast<int>(r); }));
            const std::string what = "seed " + std::to_string(seed) + " room " + std::to_string(r) + " " + FacilityLayout::PurposeName(room.purpose) + " " +
                                     std::to_string(size.x) + "x" + std::to_string(size.y);
            if (area < least(room.purpose) || (least(room.purpose) == 4 && std::min(size.x, size.y) < 2))
            {
                bad += what + ": too small\n";
            }
            if (things == 0)
            {
                bad += what + ": empty\n";
            }
        }
    }
    INFO(bad);
    CHECK(bad.empty());
}
TEST_CASE("Print a facility, floor by floor", "[.facilitymap]")
{
    // PRED_PLAN_SEED and PRED_PLAN_MASSING, 0 a block to 8 a tower
    const char* seedText = std::getenv("PRED_PLAN_SEED");
    const char* massingText = std::getenv("PRED_PLAN_MASSING");
    FacilityLayout::Options options;
    if (std::getenv("PRED_PLAN_SITE") != nullptr)
    {
        options.exits = 3;
        options.basements = 1;
    }
    if (massingText != nullptr)
    {
        options.massing = static_cast<FacilityLayout::Massing>(std::atoi(massingText));
    }
    const FacilityLayout plan = FacilityLayout::Generate(seedText != nullptr ? static_cast<uint32_t>(std::atoi(seedText)) : 1u, options);
    std::string text;
    for (int f = 0; f < plan.floors; ++f)
    {
        text += "floor " + std::to_string(f) + "\n";
        for (int z = 0; z < plan.depth; ++z)
        {
            for (int x = 0; x < plan.width; ++x)
            {
                char c = ' ';
                switch (plan.At(f, x, z))
                {
                case FacilityLayout::Cell::Solid: c = '#'; break;
                case FacilityLayout::Cell::Room:
                {
                    const int r = plan.RoomAt(f, x, z);
                    c = r == plan.entranceRoom ? 'E' : r == plan.lairRoom ? 'N' : static_cast<char>('a' + r % 26);
                    break;
                }
                case FacilityLayout::Cell::Corridor: c = '.'; break;
                case FacilityLayout::Cell::Stair: c = 'S'; break;
                case FacilityLayout::Cell::Duct: c = '~'; break;
                case FacilityLayout::Cell::Outside: c = ' '; break;
                case FacilityLayout::Cell::Void: c = '^'; break;
                }
                text += c;
                text += c;
            }
            text += "\n";
        }
    }
    WARN(text);
}

namespace
{
struct Solid
{
    glm::vec3 lo{0.0f};
    glm::vec3 hi{0.0f};
    std::string what;
};

// The box a thing turned by `yaw` takes up, axis-aligned
Solid Around(const glm::vec3& centre, const glm::vec3& size, float yaw, std::string what)
{
    const float c = std::abs(std::cos(yaw));
    const float s = std::abs(std::sin(yaw));
    const glm::vec3 half{(size.x * c + size.z * s) * 0.5f, size.y * 0.5f, (size.x * s + size.z * c) * 0.5f};
    // Quarter turns come out a hair bigger from the sine and cosine
    const glm::vec3 slack{0.0005f, 0.0f, 0.0005f};
    return {centre - half + slack, centre + half - slack, std::move(what)};
}

bool Overlap(const Solid& a, const Solid& b, float by)
{
    return a.hi.x - b.lo.x > by && b.hi.x - a.lo.x > by && a.hi.y - b.lo.y > by && b.hi.y - a.lo.y > by &&
           a.hi.z - b.lo.z > by && b.hi.z - a.lo.z > by;
}

// The building's structure joining up is not anything being inside anything else (Piece::Structural)
std::vector<Solid> SolidsOf(const FacilityMap::Blueprint& blueprint)
{
    std::vector<Solid> solids;
    for (const FacilityMap::Piece& piece : blueprint.pieces)
    {
        solids.push_back(Around(piece.centre, piece.size, piece.yaw,
                                (piece.Structural() ? "structure " : "piece ") + std::to_string(static_cast<int>(piece.kind))));
    }
    for (const FacilityMap::Flight& flight : blueprint.flights)
    {
        const float length = FacilityMap::kSteps * FacilityMap::kStepRun;
        const glm::vec3 along{std::sin(flight.yaw), 0.0f, std::cos(flight.yaw)};
        const glm::vec3 middle = flight.foot + along * (length * 0.5f) + glm::vec3(0.0f, FacilityLayout::kStorey * 0.5f, 0.0f);
        solids.push_back(Around(middle, {FacilityMap::kStairWidth, FacilityLayout::kStorey, length}, flight.yaw, "stairs"));
    }
    for (const WorldObjects::PlacedThing& locker : blueprint.placements.lockers)
    {
        solids.push_back(Around(locker.position + glm::vec3(0.0f, 1.025f, 0.0f), {1.06f, 2.05f, 0.88f}, locker.yaw, "locker"));
    }
    for (const WorldObjects::PlacedThing& crate : blueprint.placements.ammoCrates)
    {
        solids.push_back(Around(crate.position + glm::vec3(0.0f, 0.22f, 0.0f), {0.72f, 0.44f, 0.46f}, crate.yaw, "ammo crate"));
    }
    return solids;
}

} // namespace

TEST_CASE("Through an airlock's inner door there is room to walk into the building, not a wall", "[facility][door]")
{
    int checked = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed)
    {
        FacilityLayout::Options options;
        options.exits = 3;
        FacilityLayout layout = FacilityLayout::Generate(seed, options);
        layout.outside.airlocks = true;
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        const std::vector<Solid> solids = SolidsOf(blueprint);
        for (const FacilityMap::Blueprint::Vestibule& room : blueprint.vestibules)
        {
            glm::vec3 centre = (room.min + room.max) * 0.5f;
            const glm::vec3 half = (room.max - room.min) * 0.5f;
            const glm::vec3 in{room.inward.x, 0.0f, room.inward.y};
            // In line with its doors, which may be off to one side of it
            const WorldObjects::PlacedDoor& door = blueprint.placements.doors[room.inner];
            const glm::vec3 middle = door.hinge + glm::vec3(std::cos(door.closedYaw), 0.0f, -std::sin(door.closedYaw)) * (door.width * 0.5f);
            (std::abs(in.x) > 0.5f ? centre.z : centre.x) = std::abs(in.x) > 0.5f ? middle.z : middle.x;
            // Out through its outer door the same
            for (const float way : {1.0f, -1.0f})
            {
                const glm::vec3 face = centre + in * way * (std::abs(in.x) * half.x + std::abs(in.z) * half.z) + glm::vec3(0.0f, -half.y + 1.0f, 0.0f);
                for (float d = 0.35f; d <= 1.5f; d += 0.15f)
                {
                    const glm::vec3 p = face + in * way * d;
                    const Solid probe{p - glm::vec3(0.01f), p + glm::vec3(0.01f), "probe"};
                    for (const Solid& solid : solids)
                    {
                        INFO("seed " << seed << ": " << d << " m " << (way > 0.0f ? "in through the inner door" : "out through the outer door") << " at "
                                     << face.x << " " << face.z << ", " << solid.what);
                        CHECK_FALSE(Overlap(probe, solid, 0.0f));
                    }
                }
            }
            ++checked;
        }
    }
    CHECK(checked > 60);
}

TEST_CASE("An airlock built inside stands against its room's wall, not out in the middle of it", "[facility][door]")
{
    int inside = 0;
    int against = 0;
    for (uint32_t seed = 1; seed <= 80; ++seed)
    {
        FacilityLayout::Options options;
        options.exits = 3;
        const FacilityLayout layout = FacilityLayout::Generate(seed, options);
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            if (!exit.roomy)
            {
                continue;
            }
            ++inside;
            const glm::ivec2 along = exit.side < 2 ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
            const int room = layout.RoomAt(layout.ground, exit.cell.x, exit.cell.y);
            const auto same = [&](glm::ivec2 c) { return layout.RoomAt(layout.ground, c.x, c.y) == room; };
            against += !same(exit.cell + along * 2) || !same(exit.cell - along * 2) ? 1 : 0;
        }
    }
    INFO(against << " of " << inside);
    CHECK(inside > 40);
    // Only where a doorway or a machine has both ends of the wall
    CHECK(against * 100 > inside * 85);
}

TEST_CASE("A building's mirrors and its outside show what became of it", "[facility]")
{
    using Condition = FacilityLayout::Condition;
    const auto marks = [](Condition condition)
    {
        std::array<int, 3> count{}; // on mirrors, of them cracks, on the outside
        for (uint32_t seed = 1; seed <= 12; ++seed)
        {
            FacilityLayout layout = FacilityLayout::Generate(seed, {});
            layout.condition = condition;
            layout.outside.standalone = true;
            layout.outside.windows = FacilityLayout::Outside::Windows::Punched;
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
            for (const FacilityMap::Dressing& d : blueprint.furnishing)
            {
                if (d.form == FacilityMap::Dressing::Form::Patch && d.kind == FacilityMap::Piece::Kind::Mirror)
                {
                    ++count[0];
                    if (d.from == FacilityCondition::kCracked)
                    {
                        ++count[1];
                        const MeshData cracks = FacilityCondition::CrackMesh(d.size.x, d.size.y, d.shape);
                        CHECK_FALSE(cracks.indices.empty());
                        for (const MeshVertex& v : cracks.vertices)
                        {
                            CHECK(std::abs(v.position.x) <= d.size.x * 0.5f + 1.0e-4f);
                            CHECK(std::abs(v.position.y) <= d.size.y * 0.5f + 1.0e-4f);
                        }
                    }
                }
            }
            for (const FacilityMap::Dressing& d : blueprint.dressing)
            {
                count[2] += d.form == FacilityMap::Dressing::Form::Patch && d.kind == FacilityMap::Piece::Kind::Cladding ? 1 : 0;
            }
        }
        return count;
    };
    const std::array<int, 3> kept = marks(Condition::Kept);
    CHECK(kept == std::array<int, 3>{});
    for (const Condition condition : {Condition::Abandoned, Condition::Burnt})
    {
        const std::array<int, 3> worn = marks(condition);
        CHECK(worn[0] > 0);
        CHECK(worn[1] > 0);
        CHECK(worn[2] > 20);
    }
}

TEST_CASE("Nothing is left lying in an airlock, no slot is left beside one, and a clean room's door does not say airlock", "[facility][door]")
{
    int locks = 0;
    int clean = 0;
    for (uint32_t seed = 1; seed <= 60; ++seed)
    {
        FacilityLayout::Options options;
        options.exits = 3;
        options.program = seed % 2 == 0 ? FacilityLayout::Program::Research : options.program;
        FacilityLayout layout = FacilityLayout::Generate(seed, options);
        for (const bool airless : {true, false})
        {
            layout.outside.airlocks = airless;
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
            INFO("seed " << seed << (airless ? ", no air outside" : ""));
            for (const auto& [lo, hi] : blueprint.locks)
            {
                ++locks;
                for (const FacilityMap::Dressing& thing : blueprint.furnishing)
                {
                    const bool within = glm::all(glm::greaterThan(thing.centre, lo)) && glm::all(glm::lessThan(thing.centre, hi));
                    INFO(thing.text << " at " << thing.centre.x << " " << thing.centre.y << " " << thing.centre.z);
                    CHECK_FALSE((within && (thing.text.rfind("scene_", 0) == 0 || thing.text == "chair_fallen")));
                }
            }
            if (!airless)
            {
                clean += static_cast<int>(blueprint.locks.size());
                CHECK(std::none_of(blueprint.dressing.begin(), blueprint.dressing.end(), [](const FacilityMap::Dressing& words) { return words.text == "AIRLOCK"; }));
            }
        }
    }
    CHECK(locks > 60);
    CHECK(clean > 0);
}

TEST_CASE("Where there is no air, every way out is through an airlock: two doors that know each other, and nothing solid in the way", "[facility][door]")
{
    for (uint32_t seed = 1; seed <= 6; ++seed)
    {
        INFO("seed " << seed);
        FacilityLayout::Options options;
        options.exits = 3;
        FacilityLayout layout = FacilityLayout::Generate(seed, options);
        layout.outside.airlocks = true;
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        const std::vector<WorldObjects::PlacedDoor>& doors = blueprint.placements.doors;
        int pairs = 0;
        for (size_t i = 0; i < doors.size(); ++i)
        {
            if (doors[i].style != WorldObjects::PlacedDoor::Style::Airlock)
            {
                continue;
            }
            REQUIRE(doors[i].partner >= 0);
            REQUIRE(static_cast<size_t>(doors[i].partner) < doors.size());
            const WorldObjects::PlacedDoor& other = doors[static_cast<size_t>(doors[i].partner)];
            CHECK(other.style == WorldObjects::PlacedDoor::Style::Airlock);
            CHECK(other.partner == static_cast<int>(i));
            // Its far door the depth of the airlock out from the building's
            CHECK(glm::distance(glm::vec2(doors[i].hinge.x, doors[i].hinge.z), glm::vec2(other.hinge.x, other.hinge.z)) > FacilitySpec::kAirlockDepth);
            ++pairs;
        }
        CHECK(pairs == static_cast<int>(layout.exits.size()) * 2);
        // What is felt does not cut into anything else
        const std::vector<Solid> solids = SolidsOf(blueprint);
        int overlaps = 0;
        for (size_t i = 0; i < solids.size(); ++i)
        {
            for (size_t k = i + 1; k < solids.size(); ++k)
            {
                const bool bothStructure = solids[i].what.rfind("structure", 0) == 0 && solids[k].what.rfind("structure", 0) == 0;
                if (!bothStructure && Overlap(solids[i], solids[k], 0.002f))
                {
                    UNSCOPED_INFO(solids[i].what << " cuts into " << solids[k].what);
                    ++overlaps;
                }
            }
        }
        CHECK(overlaps == 0);
    }
}

TEST_CASE("Where a place is worked, a vehicle bay: a wide way in, open through the wall, a roller shutter in it, nothing in the way inside", "[facility][door]")
{
    int bays = 0;
    for (uint32_t seed = 1; seed <= 16; ++seed)
    {
        for (const bool airless : {false, true})
        {
            INFO("seed " << seed << (airless ? " airless" : ""));
            FacilityLayout::Options options;
            options.program = seed % 2 == 0 ? FacilityLayout::Program::Industrial : FacilityLayout::Program::Depot;
            options.exits = 2;
            FacilityLayout layout = FacilityLayout::Generate(seed, options);
            layout.outside.airlocks = airless;
            CHECK(layout.heavyDoors);
            const auto bay = std::find_if(layout.exits.begin(), layout.exits.end(), [](const FacilityLayout::Exit& exit) { return exit.bay; });
            if (bay == layout.exits.end())
            {
                continue;
            }
            bays += airless ? 0 : 1;
            CHECK(std::count_if(layout.exits.begin(), layout.exits.end(), [](const FacilityLayout::Exit& exit) { return exit.bay; }) == 1);
            // Into a room the place is worked in
            REQUIRE(bay->room >= 0);
            const FacilityLayout::Purpose purpose = layout.rooms[static_cast<size_t>(bay->room)].purpose;
            CHECK((purpose == FacilityLayout::Purpose::Workshop || purpose == FacilityLayout::Purpose::Warehouse || purpose == FacilityLayout::Purpose::Plant ||
                   purpose == FacilityLayout::Purpose::Store));
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
            // A roller shutter in it, as wide as it nearly
            const int shutters = static_cast<int>(std::count_if(blueprint.placements.doors.begin(), blueprint.placements.doors.end(),
                                                                [](const WorldObjects::PlacedDoor& door) { return door.rollUp; }));
            CHECK(shutters == (airless ? 2 : 1));
            for (const WorldObjects::PlacedDoor& door : blueprint.placements.doors)
            {
                if (door.rollUp)
                {
                    CHECK(door.width > FacilitySpec::kBayWidth - 0.1f);
                }
            }
            // Open through the wall, and clear for a couple of metres inside
            const glm::vec2 inward = bay->side == 0 ? glm::vec2(1.0f, 0.0f) : bay->side == 1 ? glm::vec2(-1.0f, 0.0f)
                                   : bay->side == 2 ? glm::vec2(0.0f, 1.0f) : glm::vec2(0.0f, -1.0f);
            const glm::vec2 along{std::abs(inward.y), std::abs(inward.x)};
            const glm::vec3 edge = FacilityMap::ExitOutside(layout, *bay, 0.0f);
            const glm::vec2 from = glm::vec2(edge.x, edge.z) - inward * 0.3f;
            const glm::vec2 to = from + inward * 2.6f;
            Solid way;
            way.lo = glm::vec3(std::min(from.x, to.x), edge.y + 0.1f, std::min(from.y, to.y)) - glm::vec3(along.x, 0.0f, along.y) * (FacilitySpec::kBayWidth * 0.5f - 0.15f);
            way.hi = glm::vec3(std::max(from.x, to.x), edge.y + FacilitySpec::kBayHeight - 0.15f, std::max(from.y, to.y)) +
                     glm::vec3(along.x, 0.0f, along.y) * (FacilitySpec::kBayWidth * 0.5f - 0.15f);
            way.what = "the bay's way in";
            for (const Solid& solid : SolidsOf(blueprint))
            {
                INFO(solid.what << " at " << solid.lo.x << " " << solid.lo.y << " " << solid.lo.z << " / " << solid.hi.x << " " << solid.hi.y << " " << solid.hi.z);
                CHECK_FALSE(Overlap(way, solid, 0.002f));
            }
        }
    }
    CHECK(bays >= 8);
}

TEST_CASE("A built facility has nothing solid inside anything else", "[facility]")
{
    for (uint32_t seed = 1; seed <= 12; ++seed)
    {
        INFO("seed " << seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(FacilityLayout::Generate(seed));
        const std::vector<Solid> solids = SolidsOf(blueprint);
        CHECK(solids.size() > 200);
        int overlaps = 0;
        for (size_t i = 0; i < solids.size(); ++i)
        {
            for (size_t k = i + 1; k < solids.size(); ++k)
            {
                const bool bothStructure = solids[i].what.rfind("structure", 0) == 0 && solids[k].what.rfind("structure", 0) == 0;
                if (!bothStructure && Overlap(solids[i], solids[k], 0.002f))
                {
                    if (overlaps < 5)
                    {
                        UNSCOPED_INFO(solids[i].what << " into " << solids[k].what << " at " << solids[i].lo.x << " "
                                                     << solids[i].lo.y << " " << solids[i].lo.z);
                    }
                    ++overlaps;
                }
            }
        }
        CHECK(overlaps == 0);
    }
}

TEST_CASE("A clean room is behind an airlock built inside its one door: two doors that know each other, nothing solid in the way", "[facility][door]")
{
    int clean = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        INFO("seed " << seed);
        FacilityLayout::Options options;
        options.program = seed % 2 == 0 ? FacilityLayout::Program::Research : FacilityLayout::Program::Observatory;
        const FacilityLayout plan = FacilityLayout::Generate(seed, options);
        const bool any = std::any_of(plan.rooms.begin(), plan.rooms.end(), [](const FacilityLayout::Room& room) { return room.clean; });
        if (!any)
        {
            continue;
        }
        ++clean;
        CHECK(std::count_if(plan.rooms.begin(), plan.rooms.end(), [](const FacilityLayout::Room& room) { return room.clean; }) == 1);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(plan);
        // Its two doors, each the other's partner
        const std::vector<WorldObjects::PlacedDoor>& doors = blueprint.placements.doors;
        int airlock = 0;
        for (size_t i = 0; i < doors.size(); ++i)
        {
            if (doors[i].style != WorldObjects::PlacedDoor::Style::Airlock)
            {
                continue;
            }
            ++airlock;
            REQUIRE(doors[i].partner >= 0);
            REQUIRE(doors[i].partner < static_cast<int>(doors.size()));
            CHECK(doors[static_cast<size_t>(doors[i].partner)].partner == static_cast<int>(i));
        }
        CHECK(airlock == 2);
        // Nothing solid inside anything else
        const std::vector<Solid> solids = SolidsOf(blueprint);
        int overlaps = 0;
        for (size_t i = 0; i < solids.size(); ++i)
        {
            for (size_t k = i + 1; k < solids.size(); ++k)
            {
                const bool bothStructure = solids[i].what.rfind("structure", 0) == 0 && solids[k].what.rfind("structure", 0) == 0;
                if (!bothStructure && Overlap(solids[i], solids[k], 0.002f))
                {
                    if (overlaps < 5)
                    {
                        UNSCOPED_INFO(solids[i].what << " into " << solids[k].what << " at " << solids[i].lo.x << " " << solids[i].lo.y << " " << solids[i].lo.z);
                    }
                    ++overlaps;
                }
            }
        }
        CHECK(overlaps == 0);
    }
    CHECK(clean >= 6);
}

TEST_CASE("A built facility's way in is clear to stand in, and every door fits its doorway", "[facility]")
{
    for (uint32_t seed = 1; seed <= 12; ++seed)
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        const std::vector<Solid> solids = SolidsOf(blueprint);

        // Somebody standing at the spawn
        const glm::vec3 feet = blueprint.spawn - glm::vec3(0.0f, 0.5f, 0.0f);
        const Solid person{feet + glm::vec3(-0.35f, 0.05f, -0.35f), feet + glm::vec3(0.35f, 1.9f, 0.35f), "person"};
        for (const Solid& solid : solids)
        {
            INFO(solid.what);
            CHECK_FALSE(Overlap(person, solid, 0.0f));
        }

        // Every door, shut
        for (const WorldObjects::PlacedDoor& door : blueprint.placements.doors)
        {
            // A ceiling vent's grille lies flat in its hole
            const glm::vec3 along{std::cos(door.flat ? door.flatYaw : door.closedYaw), 0.0f, -std::sin(door.flat ? door.flatYaw : door.closedYaw)};
            const glm::vec3 across{-along.z, 0.0f, along.x};
            const glm::vec3 middle = door.flat ? door.hinge + along * (door.width * 0.5f) + across * (door.height * 0.5f)
                                               : door.hinge + along * (door.width * 0.5f) + glm::vec3(0.0f, door.height * 0.5f, 0.0f);
            const Solid panel = door.flat ? Around(middle, {door.width, 0.03f, door.height}, door.flatYaw, "vent")
                                          : Around(middle, {door.width, door.height, 0.09f}, door.closedYaw, "door");
            for (const Solid& solid : solids)
            {
                INFO(solid.what);
                CHECK_FALSE(Overlap(panel, solid, 0.0f));
            }
        }
    }
}

TEST_CASE("Every room of a built facility can be walked to from the way in, up and down its stairs", "[facility][nav]")
{
    for (const uint32_t seed : {1u, 7u})
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);

        // The level as the navigation sees it
        MeshData level;
        for (const FacilityMap::Piece& piece : blueprint.pieces)
        {
            const glm::mat4 transform = glm::translate(glm::mat4(1.0f), piece.centre) *
                                        glm::mat4_cast(glm::angleAxis(piece.yaw, glm::vec3(0.0f, 1.0f, 0.0f)));
            level.Append(Primitives::Box(piece.size), transform);
        }
        const MeshData stairs = Primitives::Stairs(FacilityMap::kSteps, FacilityMap::kStairWidth,
                                                   FacilityLayout::kStorey / FacilityMap::kSteps, FacilityMap::kStepRun);
        for (const FacilityMap::Flight& flight : blueprint.flights)
        {
            const glm::mat4 transform = glm::translate(glm::mat4(1.0f), flight.foot) *
                                        glm::mat4_cast(glm::angleAxis(flight.yaw, glm::vec3(0.0f, 1.0f, 0.0f)));
            level.Append(stairs, transform);
        }
        std::vector<glm::vec3> triangles;
        for (const uint32_t index : level.indices)
        {
            triangles.push_back(level.vertices[index].position);
        }
        NavMesh nav;
        std::string error;
        REQUIRE(nav.Build(triangles, NavSettings{}, &error));

        int unreachable = 0;
        for (size_t r = 0; r < layout.rooms.size(); ++r)
        {
            const FacilityLayout::Room& room = layout.rooms[r];
            // A cell of the room with nothing standing in it
            const glm::vec3 target = FacilityMap::ToWorld(room.floor, glm::vec2(room.min) + glm::vec2(0.5f)) + glm::vec3(0.0f, 0.1f, 0.0f);
            std::vector<glm::vec3> corners;
            bool reached = false;
            nav.FindPath(blueprint.spawn, target, corners, &reached, nullptr, 0);
            if (!reached || corners.empty() || glm::distance(corners.back(), target) > 1.5f)
            {
                UNSCOPED_INFO("room " << r << " on floor " << room.floor << " at " << room.min.x << "," << room.min.y);
                ++unreachable;
            }
        }
        CHECK(unreachable == 0);
    }
}

TEST_CASE("Print a facility's rooms and lamps", "[.facilitylamps]")
{
    const FacilityLayout plan = FacilityLayout::Generate(1);
    const FacilityMap::Blueprint blueprint = FacilityMap::Draw(plan);
    std::string text;
    for (size_t r = 0; r < plan.rooms.size(); ++r)
    {
        const FacilityLayout::Room& room = plan.rooms[r];
        const glm::vec3 a = FacilityMap::ToWorld(room.floor, glm::vec2(room.min));
        const glm::vec3 b = FacilityMap::ToWorld(room.floor, glm::vec2(room.max + glm::ivec2(1)));
        text += "room " + std::to_string(r) + " floor " + std::to_string(room.floor) + " x " + std::to_string(a.x) + ".." +
                std::to_string(b.x) + " z " + std::to_string(a.z) + ".." + std::to_string(b.z) + "\n";
    }
    for (const FacilityMap::Lamp& lamp : blueprint.lamps)
    {
        text += std::string(lamp.spillOf >= 0 ? "spill" : lamp.copyOf >= 0 ? "copy " : "lamp ") + " at " + std::to_string(lamp.position.x) + "," +
                std::to_string(lamp.position.y) + "," + std::to_string(lamp.position.z) + " box x " + std::to_string(lamp.boundsMin.x) + ".." +
                std::to_string(lamp.boundsMax.x) + " z " + std::to_string(lamp.boundsMin.z) + ".." + std::to_string(lamp.boundsMax.z) + "\n";
    }
    WARN(text);
}

TEST_CASE("Print a facility's furniture", "[.facilityfittings]")
{
    const char* seedText = std::getenv("PRED_PLAN_SEED");
    const FacilityLayout plan = FacilityLayout::Generate(seedText != nullptr ? static_cast<uint32_t>(std::atoi(seedText)) : 1u);
    std::string text;
    for (const FacilityLayout::Fitted& fitted : plan.fittings)
    {
        const int room = plan.RoomAt(fitted.floor, static_cast<int>(fitted.at.x), static_cast<int>(fitted.at.y));
        text += "floor " + std::to_string(fitted.floor) + " cell " + std::to_string(fitted.at.x) + "," + std::to_string(fitted.at.y) + " kind " +
                std::to_string(static_cast<int>(fitted.kind)) + (fitted.wall ? " wall" : " middle") + " room " + std::to_string(room) + " (" +
                FacilityLayout::PurposeName(room >= 0 ? plan.rooms[static_cast<size_t>(room)].purpose : FacilityLayout::Purpose::None) + ")\n";
    }
    WARN(text);
}

TEST_CASE("Print a facility's doorways", "[.facilitydoors]")
{
    const char* seedText = std::getenv("PRED_PLAN_SEED");
    const FacilityLayout plan = FacilityLayout::Generate(seedText != nullptr ? static_cast<uint32_t>(std::atoi(seedText)) : 1u);
    std::string text;
    for (const FacilityLayout::Door& door : plan.doors)
    {
        const glm::vec2 edge = glm::vec2(door.cell) + glm::vec2(0.5f) + (door.side == 0 ? glm::vec2(0.5f, 0.0f) : glm::vec2(0.0f, 0.5f));
        const glm::vec3 at = FacilityMap::ToWorld(door.floor, edge);
        text += "floor " + std::to_string(door.floor) + " at " + std::to_string(at.x) + "," + std::to_string(at.z) +
                (door.hasDoor ? " door" : " arch") + (door.locked ? " locked" : "") + " room " + std::to_string(door.room) + "\n";
    }
    WARN(text);
}

TEST_CASE("A stairwell's walls run unbroken from its floor up to the floor over it, with nothing showing between", "[facility]")
{
    using Kind = FacilityMap::Piece::Kind;
    // How far a wall's face is from the middle of the cell it stands round
    constexpr float kToFace = FacilityLayout::kCell * 0.5f - 0.1f;
    int edges = 0;
    int cracks = 0;
    for (uint32_t seed = 1; seed <= 8; ++seed)
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        std::vector<Solid> building;
        for (const FacilityMap::Piece& piece : blueprint.pieces)
        {
            if (piece.kind == Kind::Floor || piece.kind == Kind::Ceiling || piece.kind == Kind::Wall || piece.kind == Kind::Fill ||
                piece.kind == Kind::Cladding || piece.kind == Kind::Sill)
            {
                building.push_back(Around(piece.centre, piece.size, piece.yaw, ""));
            }
        }
        // Every edge with a way through it, by floor, the cell on its low side
        std::set<std::tuple<int, int, int, int>> openings;
        for (const FacilityLayout::Door& door : layout.doors)
        {
            openings.insert({door.floor, door.cell.x, door.cell.y, door.side});
        }
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            const int x = exit.side == 0 ? exit.cell.x - 1 : exit.cell.x;
            const int z = exit.side == 2 ? exit.cell.y - 1 : exit.cell.y;
            openings.insert({0, x, z, exit.side < 2 ? 0 : 1});
        }
        for (const FacilityLayout::Duct& duct : layout.ducts)
        {
            for (const FacilityLayout::Mouth& mouth : duct.mouths)
            {
                const glm::ivec2 low = glm::min(mouth.duct, mouth.open);
                openings.insert({duct.floor, low.x, low.y, mouth.duct.x != mouth.open.x ? 0 : 1});
            }
        }
        const glm::ivec2 ways[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int f = 0; f + 1 < layout.floors; ++f)
        {
            for (int z = 0; z < layout.depth; ++z)
            {
                for (int x = 0; x < layout.width; ++x)
                {
                    if (layout.At(f, x, z) != FacilityLayout::Cell::Stair)
                    {
                        continue;
                    }
                    for (const glm::ivec2 way : ways)
                    {
                        const glm::ivec2 next{x + way.x, z + way.y};
                        const bool inside = next.x >= 0 && next.y >= 0 && next.x < layout.width && next.y < layout.depth;
                        if (inside && layout.At(f, next.x, next.y) == FacilityLayout::Cell::Stair)
                        {
                            continue;
                        }
                        const glm::ivec2 low = glm::min(glm::ivec2(x, z), next);
                        const int side = way.x != 0 ? 0 : 1;
                        if (openings.contains({f, low.x, low.y, side}) || openings.contains({f + 1, low.x, low.y, side}))
                        {
                            continue;
                        }
                        ++edges;
                        // From the middle of the stairwell, straight at the wall
                        const glm::vec3 middle = FacilityMap::ToWorld(layout, f, glm::vec2(x, z) + glm::vec2(0.5f));
                        const glm::vec3 along{static_cast<float>(way.x), 0.0f, static_cast<float>(way.y)};
                        std::vector<const Solid*> near;
                        const glm::vec3 lo = glm::min(middle, middle + along * 2.0f);
                        const glm::vec3 hi = glm::max(middle, middle + along * 2.0f) + glm::vec3(0.0f, FacilityLayout::kStorey, 0.0f);
                        for (const Solid& solid : building)
                        {
                            if (solid.lo.x <= hi.x && solid.hi.x >= lo.x && solid.lo.y <= hi.y && solid.hi.y >= lo.y && solid.lo.z <= hi.z &&
                                solid.hi.z >= lo.z)
                            {
                                near.push_back(&solid);
                            }
                        }
                        for (float h = 0.05f; h < FacilityLayout::kStorey - 0.002f; h += 0.004f)
                        {
                            const glm::vec3 from = middle + glm::vec3(0.0f, h, 0.0f);
                            float nearest = 10.0f;
                            bool buried = false;
                            for (const Solid* solid : near)
                            {
                                if (from.y <= solid->lo.y || from.y >= solid->hi.y)
                                {
                                    continue;
                                }
                                const float a = way.x != 0 ? from.x : from.z;
                                const float sLo = way.x != 0 ? solid->lo.x : solid->lo.z;
                                const float sHi = way.x != 0 ? solid->hi.x : solid->hi.z;
                                const float across = way.x != 0 ? from.z : from.x;
                                const float cLo = way.x != 0 ? solid->lo.z : solid->lo.x;
                                const float cHi = way.x != 0 ? solid->hi.z : solid->hi.x;
                                if (across <= cLo || across >= cHi)
                                {
                                    continue;
                                }
                                if (a > sLo && a < sHi)
                                {
                                    buried = true; // inside a landing's slab
                                    break;
                                }
                                const float distance = (way.x + way.y) > 0 ? sLo - a : a - sHi;
                                if (distance >= 0.0f)
                                {
                                    nearest = std::min(nearest, distance);
                                }
                            }
                            if (!buried && std::abs(nearest - kToFace) > 0.002f)
                            {
                                if (cracks < 5)
                                {
                                    UNSCOPED_INFO("seed " << seed << " floor " << f << " cell " << x << "," << z << " looking " << way.x << ","
                                                          << way.y << ": " << h << " up, the wall is " << nearest << " away");
                                }
                                ++cracks;
                            }
                        }
                    }
                }
            }
        }
    }
    CHECK(edges > 20);
    CHECK(cracks == 0);
}

TEST_CASE("A building's outside is one flat face a side, from the ground to the roof, with no floor showing through it", "[facility]")
{
    for (uint32_t seed = 1; seed <= 6; ++seed)
    {
        INFO("seed " << seed);
        FacilityLayout::Options options;
        options.width = 14;
        options.depth = 12;
        options.minFloors = 2;
        options.maxFloors = 3;
        options.exits = 2;
        const FacilityLayout layout = FacilityLayout::Generate(seed, options);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        std::vector<Solid> building;
        for (const FacilityMap::Piece& piece : blueprint.pieces)
        {
            building.push_back(Around(piece.centre, piece.size, piece.yaw, ""));
        }
        const glm::vec3 corner = FacilityMap::ToWorld(layout, 0, glm::vec2(0.0f));
        const float bottom = corner.y + 0.05f;
        const float top = FacilityMap::ToWorld(layout, layout.floors, glm::vec2(0.0f)).y;
        const float w = static_cast<float>(layout.width) * FacilityLayout::kCell;
        const float d = static_cast<float>(layout.depth) * FacilityLayout::kCell;
        // Each side in turn
        for (int side = 0; side < 4; ++side)
        {
            const bool alongZ = side < 2; // the x sides run along z
            const float length = alongZ ? d : w;
            const float out = side == 0 ? corner.x - 5.0f : side == 1 ? corner.x + w + 5.0f : side == 2 ? corner.z - 5.0f : corner.z + d + 5.0f;
            const float inward = side == 0 || side == 2 ? 1.0f : -1.0f;
            float face = -1.0f;
            int dents = 0;
            for (float t = 0.3f; t < length - 0.3f; t += 0.35f)
            {
                bool atExit = false;
                for (const FacilityLayout::Exit& exit : layout.exits)
                {
                    const float middle = (static_cast<float>(alongZ ? exit.cell.y : exit.cell.x) + 0.5f) * FacilityLayout::kCell;
                    atExit = atExit || (exit.side == side && std::abs(t - middle) < 1.0f);
                }
                if (atExit)
                {
                    continue;
                }
                for (float y = bottom; y < top; y += 0.01f)
                {
                    const float across = (alongZ ? corner.z : corner.x) + t;
                    float nearest = 100.0f;
                    for (const Solid& solid : building)
                    {
                        const float cLo = alongZ ? solid.lo.z : solid.lo.x;
                        const float cHi = alongZ ? solid.hi.z : solid.hi.x;
                        if (y <= solid.lo.y || y >= solid.hi.y || across <= cLo || across >= cHi)
                        {
                            continue;
                        }
                        const float sLo = alongZ ? solid.lo.x : solid.lo.z;
                        const float sHi = alongZ ? solid.hi.x : solid.hi.z;
                        nearest = std::min(nearest, inward > 0.0f ? sLo - out : out - sHi);
                    }
                    if (face < 0.0f)
                    {
                        face = nearest;
                    }
                    if (std::abs(nearest - face) > 0.002f)
                    {
                        if (dents < 3)
                        {
                            UNSCOPED_INFO("side " << side << ", " << t << " along and " << y - corner.y << " up: the face is " << nearest
                                                  << " in, not " << face);
                        }
                        ++dents;
                    }
                }
            }
            CHECK(face > 4.0f);
            CHECK(face < 5.0f);
            CHECK(dents == 0);
        }
    }
}

TEST_CASE("A facility with basements has them under the ground, its ways out at the ground, and all of it can be walked", "[facility]")
{
    int unwalkable = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        FacilityLayout::Options options;
        options.width = 16;
        options.depth = 14;
        options.minFloors = 2;
        options.maxFloors = 4;
        options.exits = 3;
        options.basements = 1 + static_cast<int>(seed % 2u);
        options.origin = {0.0f, 10.0f, 0.0f};
        const FacilityLayout layout = FacilityLayout::Generate(seed, options);
        CHECK(layout.ground == options.basements);
        CHECK(layout.GroundLevel() == Catch::Approx(10.0f));
        CHECK(layout.origin.y == Catch::Approx(10.0f - static_cast<float>(options.basements) * FacilityLayout::kStorey));
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            CHECK(layout.Open(layout.ground, exit.cell.x, exit.cell.y));
        }
        CHECK(std::any_of(layout.rooms.begin(), layout.rooms.end(), [&](const FacilityLayout::Room& room) { return room.floor < layout.ground; }));
        const std::vector<bool> reach = layout.Reachable(true);
        for (const FacilityLayout::Room& room : layout.rooms)
        {
            if (!reach[layout.Index(room.floor, room.min.x, room.min.y)])
            {
                UNSCOPED_INFO("seed " << seed << " room on floor " << room.floor << " of " << layout.floors);
                ++unwalkable;
            }
        }
    }
    CHECK(unwalkable == 0);
}

TEST_CASE("Every building a site plans, basements and all, can be walked from its ways in", "[facility][site]")
{
    int unwalkable = 0;
    for (uint32_t seed = 1; seed <= 12; ++seed)
    {
        // By the raw seed too, as a test site is built
        const SitePlan plan = SitePlan::Generate(seed % 2u == 0u ? SitePlan::SeedFor(static_cast<uint16_t>(seed), SitePlan::SiteKind::Facility) : seed);
        for (const FacilityLayout& building : plan.buildings)
        {
            const std::vector<bool> reach = building.Reachable(true);
            for (const FacilityLayout::Room& room : building.rooms)
            {
                if (!reach[building.Index(room.floor, room.min.x, room.min.y)])
                {
                    UNSCOPED_INFO("seed " << seed << ": a room on floor " << room.floor << " of " << building.floors << " (ground " << building.ground << ")");
                    ++unwalkable;
                }
            }
        }
    }
    CHECK(unwalkable == 0);
}

TEST_CASE("Buildings of every shape can be walked, are walled all round on every floor, and are dressed only outside", "[facility]")
{
    using Massing = FacilityLayout::Massing;
    for (const Massing massing : {Massing::L, Massing::T, Massing::U, Massing::H, Massing::Cross, Massing::Court, Massing::Stepped, Massing::Tower, Massing::Buried})
    {
        int shaped = 0;
        for (uint32_t seed = 1; seed <= 4; ++seed)
        {
            INFO("massing " << static_cast<int>(massing) << " seed " << seed);
            FacilityLayout::Options options;
            options.width = 26;
            options.depth = 22;
            options.minFloors = 2;
            options.maxFloors = 4;
            options.exits = 2;
            options.massing = massing;
            if (massing == Massing::Buried)
            {
                options.basements = 2;
                options.minFloors = options.maxFloors = 1;
            }
            FacilityLayout layout = FacilityLayout::Generate(seed, options);
            layout.outside.windows = FacilityLayout::Outside::Windows::Punched;
            layout.outside.bands = layout.outside.stripe = layout.outside.canopies = true;
            layout.outside.ribEvery = 2;
            layout.outside.units = layout.outside.vents = 3;
            layout.outside.antenna = layout.outside.dome = true;
            layout.outside.dishes = 1;
            const auto [lowest, highest] = std::minmax_element(layout.heights.begin(), layout.heights.end());
            shaped += *lowest != *highest ? 1 : 0;

            // Every room reachable, and every way out on the edge of its shape
            const std::vector<bool> reach = layout.Reachable(true);
            for (const FacilityLayout::Room& room : layout.rooms)
            {
                CHECK(reach[layout.Index(room.floor, room.min.x, room.min.y)]);
            }
            CHECK_FALSE(layout.exits.empty());
            for (const FacilityLayout::Exit& exit : layout.exits)
            {
                const glm::ivec2 out = exit.side == 0 ? glm::ivec2(-1, 0) : exit.side == 1 ? glm::ivec2(1, 0) : exit.side == 2 ? glm::ivec2(0, -1) : glm::ivec2(0, 1);
                CHECK(layout.Height(exit.cell.x + out.x, exit.cell.y + out.y) == 0);
                CHECK(reach[layout.Index(layout.ground, exit.cell.x, exit.cell.y)]);
            }

            // Every edge between a part of it and what is past it, on every floor
            const std::vector<FacilityLayout::OuterWall> walls = layout.OuterWalls();
            int gaps = 0;
            for (int f = 0; f < layout.floors; ++f)
            {
                for (int z = 0; z < layout.depth; ++z)
                {
                    for (int x = 0; x < layout.width; ++x)
                    {
                        if (layout.Height(x, z) <= f)
                        {
                            continue;
                        }
                        for (int side = 0; side < 4; ++side)
                        {
                            const glm::ivec2 out = side == 0 ? glm::ivec2(-1, 0) : side == 1 ? glm::ivec2(1, 0) : side == 2 ? glm::ivec2(0, -1) : glm::ivec2(0, 1);
                            if (layout.Height(x + out.x, z + out.y) > f)
                            {
                                continue;
                            }
                            const int line = side == 0 ? x : side == 1 ? x + 1 : side == 2 ? z : z + 1;
                            const int along = side >= 2 ? x : z;
                            const bool walled = std::any_of(walls.begin(), walls.end(), [&](const FacilityLayout::OuterWall& wall)
                            { return wall.side == side && wall.line == line && along >= wall.from && along < wall.to && f >= wall.low && f < wall.high; });
                            gaps += walled ? 0 : 1;
                        }
                    }
                }
            }
            CHECK(gaps == 0);

            // Nothing solid inside anything else, whatever its shape
            const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
            const std::vector<Solid> solids = SolidsOf(blueprint);
            int overlaps = 0;
            for (size_t i = 0; i < solids.size(); ++i)
            {
                for (size_t k = i + 1; k < solids.size(); ++k)
                {
                    const bool bothStructure = solids[i].what.rfind("structure", 0) == 0 && solids[k].what.rfind("structure", 0) == 0;
                    if (!bothStructure && Overlap(solids[i], solids[k], 0.002f))
                    {
                        UNSCOPED_INFO(solids[i].what << " into " << solids[k].what << " at " << solids[i].lo.x << " " << solids[i].lo.y << " " << solids[i].lo.z);
                        ++overlaps;
                    }
                }
            }
            CHECK(overlaps == 0);

            // What dresses it reaches nowhere into it
            CHECK(blueprint.dressing.size() > 20);
            int inside = 0;
            for (const FacilityMap::Dressing& dressing : blueprint.dressing)
            {
                if (dressing.form != FacilityMap::Dressing::Form::Box || glm::abs(glm::dot(dressing.rotation, glm::quat(1.0f, 0.0f, 0.0f, 0.0f))) < 0.9999f)
                {
                    continue;
                }
                const Solid box{dressing.centre - dressing.size * 0.5f, dressing.centre + dressing.size * 0.5f, "dressing"};
                for (int z = 0; z < layout.depth; ++z)
                {
                    for (int x = 0; x < layout.width; ++x)
                    {
                        const int h = layout.Height(x, z);
                        if (h == 0)
                        {
                            continue;
                        }
                        const glm::vec3 lo = FacilityMap::ToWorld(layout, 0, glm::vec2(static_cast<float>(x), static_cast<float>(z))) + glm::vec3(0.1f, 0.0f, 0.1f);
                        const glm::vec3 hi = FacilityMap::ToWorld(layout, h, glm::vec2(static_cast<float>(x + 1), static_cast<float>(z + 1))) - glm::vec3(0.1f, 0.0f, 0.1f);
                        if (Overlap(box, Solid{lo, hi, "cell"}, 0.002f))
                        {
                            if (inside < 3)
                            {
                                UNSCOPED_INFO("dressing of kind " << static_cast<int>(dressing.kind) << " at " << dressing.centre.x << " " << dressing.centre.y << " "
                                                                   << dressing.centre.z << " into cell " << x << " " << z);
                            }
                            ++inside;
                        }
                    }
                }
            }
            CHECK(inside == 0);
        }
        CHECK(shaped > 0);
    }
}

TEST_CASE("A facility's signs: a plate at every room's door, its floors in its stairwells, EXIT over the ways out", "[facility][signs]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}})
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        std::vector<const FacilityMap::Dressing*> words;
        for (const FacilityMap::Dressing& dressing : blueprint.furnishing)
        {
            if (dressing.form == FacilityMap::Dressing::Form::Text)
            {
                words.push_back(&dressing);
                CHECK_FALSE(dressing.text.empty());
                CHECK(dressing.size.y > 0.0f);
            }
        }
        const auto count = [&](const std::string& text)
        { return std::count_if(words.begin(), words.end(), [&](const FacilityMap::Dressing* each) { return each->text == text; }); };
        CHECK(count("EXIT") == static_cast<long>(layout.exits.size() + layout.tunnels.size()));
        size_t flights = 0;
        for (const FacilityLayout::Stairwell& well : layout.stairwells)
        {
            flights += well.way == FacilityLayout::Stairwell::Way::Flight ? 2 : 0;
        }
        CHECK(count("STAIRS") == static_cast<long>(flights));
        CHECK(count("1") >= 1);
        const size_t roomDoors = static_cast<size_t>(std::count_if(layout.doors.begin(), layout.doors.end(), [](const FacilityLayout::Door& d) { return d.room >= 0; }));
        CHECK(words.size() > roomDoors);
        // Each word on a face
        int behind = 0;
        for (const FacilityMap::Dressing* each : words)
        {
            const glm::vec3 back = each->centre + each->rotation * glm::vec3(0.0f, 0.0f, 0.06f);
            const bool against = std::any_of(blueprint.pieces.begin(), blueprint.pieces.end(), [&](const FacilityMap::Piece& piece)
                                             { return glm::all(glm::lessThanEqual(glm::abs(back - piece.centre), piece.size * 0.5f + glm::vec3(0.005f))); }) ||
                                 std::any_of(blueprint.furnishing.begin(), blueprint.furnishing.end(), [&](const FacilityMap::Dressing& d)
                                             { return d.form == FacilityMap::Dressing::Form::Box && glm::all(glm::lessThanEqual(glm::abs(glm::inverse(d.rotation) * (back - d.centre)), d.size * 0.5f + glm::vec3(0.02f))); });
            behind += against ? 1 : 0;
            if (!against)
            {
                UNSCOPED_INFO("floating: " << each->text << " at " << each->centre.x << " " << each->centre.y << " " << each->centre.z);
            }
        }
        CHECK(behind == static_cast<int>(words.size()));
    }
}

TEST_CASE("A facility's corridor services are one joined line: every pipe's end meets another, a bend, what it joins, or a wall", "[facility][services]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}, uint16_t{12}})
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        // The services' pipes and cable bundles
        struct Segment
        {
            glm::vec3 a;
            glm::vec3 b;
            float thick;
        };
        std::vector<Segment> pipes;
        std::vector<Segment> plates;
        std::vector<glm::vec3> ends;
        const auto overFloor = [&](float y)
        {
            for (int f = 0; f < layout.floors; ++f)
            {
                const float above = y - FacilityMap::ToWorld(layout, f, glm::vec2(0.0f)).y;
                for (const float height : {2.932f, 2.8f, 2.69f})
                {
                    if (std::abs(above - height) < 0.002f)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        int bends = 0;
        for (const FacilityMap::Dressing& d : blueprint.furnishing)
        {
            if (!overFloor(d.centre.y) && d.form != FacilityMap::Dressing::Form::Box)
            {
                continue;
            }
            if (d.form == FacilityMap::Dressing::Form::Cylinder && (std::abs(d.size.x - 0.1f) < 1e-4f || std::abs(d.size.x - 0.06f) < 1e-4f || std::abs(d.size.x - 0.07f) < 1e-4f))
            {
                const glm::vec3 axis = d.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
                if (std::abs(axis.y) > 0.1f)
                {
                    continue;
                }
                pipes.push_back({d.centre - axis * (d.size.y * 0.5f), d.centre + axis * (d.size.y * 0.5f), d.size.x});
            }
            // The plates on the walls the line goes into where it ends
            if (d.form == FacilityMap::Dressing::Form::Box && d.kind == FacilityMap::Piece::Kind::DarkSteel && d.size.y > 0.3f &&
                std::min(d.size.x, d.size.z) < 0.025f)
            {
                plates.push_back({d.centre - d.size * 0.5f, d.centre + d.size * 0.5f, 0.0f});
            }
            if (d.form == FacilityMap::Dressing::Form::Bend)
            {
                ++bends;
                ends.push_back(d.centre + d.rotation * glm::vec3(-d.size.x, 0.0f, 0.0f));
                ends.push_back(d.centre + d.rotation * glm::vec3(0.0f, 0.0f, d.size.x));
            }
        }
        REQUIRE(pipes.size() > 20);
        CHECK(bends > 0);
        for (const Segment& pipe : pipes)
        {
            ends.push_back(pipe.a);
            ends.push_back(pipe.b);
        }
        int loose = 0;
        for (size_t i = 0; i < ends.size(); ++i)
        {
            const glm::vec3 end = ends[i];
            bool met = false;
            for (size_t k = 0; k < ends.size() && !met; ++k)
            {
                met = k != i && glm::distance(end, ends[k]) < 0.002f;
            }
            for (const Segment& pipe : pipes)
            {
                if (met)
                {
                    break;
                }
                const glm::vec3 along = pipe.b - pipe.a;
                const float t = glm::clamp(glm::dot(end - pipe.a, along) / glm::dot(along, along), 0.0f, 1.0f);
                const float off = glm::distance(end, pipe.a + along * t);
                met = off < 0.002f ? (t > 0.001f && t < 0.999f) : off <= pipe.thick * 0.5f + 0.002f;
            }
            for (const Segment& plate : plates)
            {
                met = met || glm::all(glm::greaterThanEqual(end, plate.a - 0.002f)) && glm::all(glm::lessThanEqual(end, plate.b + 0.002f));
            }
            if (!met)
            {
                ++loose;
                UNSCOPED_INFO("loose end at " << end.x << " " << end.y << " " << end.z);
            }
        }
        CHECK(loose == 0);
    }
}

// How many boxes drawn in a building have a face in the same place as another's
// `structure`: its walls and floors too, what shows of them
static std::map<std::pair<int, int>, std::pair<int, std::string>> FaceFights(const FacilityMap::Blueprint& blueprint, bool structure = false)
{
    struct Box
    {
        glm::vec3 lo;
        glm::vec3 hi;
        int kind;
        glm::quat turn;
    };
    std::vector<Box> boxes;
    for (const FacilityMap::Dressing& d : blueprint.furnishing)
    {
        if (d.form == FacilityMap::Dressing::Form::Box)
        {
            const glm::vec3 centre = glm::conjugate(d.rotation) * d.centre;
            boxes.push_back({centre - d.size * 0.5f, centre + d.size * 0.5f, static_cast<int>(d.kind), d.rotation});
        }
    }
    for (size_t i = 0; structure && i < blueprint.pieces.size(); ++i)
    {
        const FacilityMap::Piece& piece = blueprint.pieces[i];
        // A foundation is down in the ground
        if (piece.Structural() && piece.kind != FacilityMap::Piece::Kind::Foundation)
        {
            const glm::quat turn = glm::angleAxis(piece.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 centre = glm::conjugate(turn) * piece.centre;
            boxes.push_back({centre - piece.size * 0.5f, centre + piece.size * 0.5f, 1000 + static_cast<int>(piece.kind), turn});
        }
    }
    std::sort(boxes.begin(), boxes.end(), [](const Box& a, const Box& b) { return a.lo.x < b.lo.x; });
    // Whether any of what they share shows, not buried in something else
    const auto seen = [&](const Box& a, const Box& b, int axis, float way)
    {
        const int u = (axis + 1) % 3;
        const int v = (axis + 2) % 3;
        for (int k = 0; k < 49; ++k)
        {
            glm::vec3 at;
            at[axis] = (way > 0.0f ? a.hi[axis] : a.lo[axis]) + way * 0.003f;
            at[u] = glm::mix(std::max(a.lo[u], b.lo[u]), std::min(a.hi[u], b.hi[u]), (static_cast<float>(k % 7) + 0.5f) / 7.0f);
            at[v] = glm::mix(std::max(a.lo[v], b.lo[v]), std::min(a.hi[v], b.hi[v]), (static_cast<float>(k / 7) + 0.5f) / 7.0f);
            at = a.turn * at;
            if (std::none_of(boxes.begin(), boxes.end(), [&](const Box& other)
                             {
                                 const glm::vec3 there = glm::conjugate(other.turn) * at;
                                 return glm::all(glm::greaterThanEqual(there, other.lo)) && glm::all(glm::lessThanEqual(there, other.hi));
                             }))
            {
                return true;
            }
        }
        return false;
    };
    std::map<std::pair<int, int>, std::pair<int, std::string>> fights;
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        for (size_t k = i + 1; k < boxes.size(); ++k)
        {
            const Box& a = boxes[i];
            const Box& b = boxes[k];
            if (std::abs(glm::dot(a.turn, b.turn)) < 0.99999f || (a.kind == b.kind && a.kind >= 1000))
            {
                continue;
            }
            if (b.lo.x > a.hi.x + 0.01f && std::abs(glm::dot(a.turn, glm::quat(1.0f, 0.0f, 0.0f, 0.0f))) > 0.99999f)
            {
                break; // Sorted along x, square to the building
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                if (std::min(a.hi[u], b.hi[u]) - std::max(a.lo[u], b.lo[u]) <= 0.001f || std::min(a.hi[v], b.hi[v]) - std::max(a.lo[v], b.lo[v]) <= 0.001f)
                {
                    continue;
                }
                const bool low = std::abs(a.lo[axis] - b.lo[axis]) < 0.0005f;
                const bool high = std::abs(a.hi[axis] - b.hi[axis]) < 0.0005f;
                if ((low || high) && (!structure || (low && seen(a, b, axis, -1.0f)) || (high && seen(a, b, axis, 1.0f))))
                {
                    auto& [count, where] = fights[{std::min(a.kind, b.kind), std::max(a.kind, b.kind)}];
                    if (count++ == 0)
                    {
                        const glm::vec3 at = a.turn * ((a.lo + a.hi) * 0.5f);
                        where = std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z) + " size " + std::to_string(a.hi.x - a.lo.x) + " " +
                                std::to_string(a.hi.y - a.lo.y) + " " + std::to_string(a.hi.z - a.lo.z) + " and " + std::to_string(b.hi.x - b.lo.x) + " " +
                                std::to_string(b.hi.y - b.lo.y) + " " + std::to_string(b.hi.z - b.lo.z);
                    }
                }
            }
        }
    }
    return fights;
}

TEST_CASE("In a building of any kind, nothing drawn fights another for its face", "[facility]")
{
    std::string text;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        FacilityLayout::Options options;
        options.program = static_cast<FacilityLayout::Program>(seed % 8);
        options.basements = static_cast<int>(seed % 3 == 0);
        options.massing = static_cast<FacilityLayout::Massing>(seed % 9);
        FacilityLayout layout = FacilityLayout::Generate(seed, options);
        for (const auto& [kinds, fight] : FaceFights(FacilityMap::Draw(layout)))
        {
            text += "seed " + std::to_string(seed) + " k" + std::to_string(kinds.first) + " k" + std::to_string(kinds.second) + " x" + std::to_string(fight.first) + " at " + fight.second + "\n";
        }
    }
    INFO(text);
    CHECK(text.empty());
}

TEST_CASE("Nothing in a building fights its walls or floors for their faces", "[facility][wallfoot]")
{
    std::string text;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        FacilityLayout::Options options;
        options.program = static_cast<FacilityLayout::Program>(seed % 8);
        options.basements = static_cast<int>(seed % 3 == 0);
        options.massing = static_cast<FacilityLayout::Massing>(seed % 9);
        const FacilityLayout layout = FacilityLayout::Generate(seed, options);
        for (const auto& [kinds, fight] : FaceFights(FacilityMap::Draw(layout), true))
        {
            text += "seed " + std::to_string(seed) + " k" + std::to_string(kinds.first) + " k" + std::to_string(kinds.second) + " x" + std::to_string(fight.first) + " at " + fight.second + "\n";
        }
    }
    INFO(text);
    CHECK(text.empty());
}

TEST_CASE("A facility's corridor services are held up all along, and nothing drawn in a building fights another for its face", "[facility][services]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}, uint16_t{12}})
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        const auto above = [&](float y, float height)
        {
            for (int f = 0; f < layout.floors; ++f)
            {
                if (std::abs(y - FacilityMap::ToWorld(layout, f, glm::vec2(0.0f)).y - height) < 0.002f)
                {
                    return true;
                }
            }
            return false;
        };
        std::vector<glm::vec2> holds;
        std::vector<std::pair<glm::vec3, glm::vec3>> pipes;
        for (const FacilityMap::Dressing& d : blueprint.furnishing)
        {
            if (d.form == FacilityMap::Dressing::Form::Box && d.kind == FacilityMap::Piece::Kind::DarkSteel &&
                (above(d.centre.y + d.size.y * 0.5f, 2.75f) || (d.size.y > 0.3f && std::min(d.size.x, d.size.z) < 0.025f)))
            {
                holds.emplace_back(d.centre.x, d.centre.z);
            }
            if (d.form == FacilityMap::Dressing::Form::Cylinder && d.kind == FacilityMap::Piece::Kind::Duct && above(d.centre.y, 2.8f))
            {
                const glm::vec3 axis = d.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
                pipes.emplace_back(d.centre - axis * (d.size.y * 0.5f), d.centre + axis * (d.size.y * 0.5f));
            }
        }
        REQUIRE(pipes.size() > 10);
        int unheld = 0;
        for (const auto& [a, b] : pipes)
        {
            const float length = glm::distance(a, b);
            for (float t = 0.0f; t <= length; t += 0.2f)
            {
                const glm::vec3 p = a + (b - a) * (t / length);
                float nearest = 1.0e9f;
                for (const glm::vec2 hold : holds)
                {
                    nearest = std::min(nearest, glm::distance(hold, glm::vec2(p.x, p.z)));
                }
                if (nearest > 1.6f)
                {
                    ++unheld;
                    UNSCOPED_INFO("unheld at " << p.x << " " << p.y << " " << p.z);
                }
            }
        }
        CHECK(unheld == 0);

        // No two boxes with a face in the same place facing the same way
        std::vector<std::pair<glm::vec3, glm::vec3>> boxes;
        std::vector<int> kinds;
        std::vector<glm::quat> turns;
        for (const FacilityMap::Dressing& d : blueprint.furnishing)
        {
            if (d.form == FacilityMap::Dressing::Form::Box)
            {
                const glm::vec3 centre = glm::conjugate(d.rotation) * d.centre;
                boxes.emplace_back(centre - d.size * 0.5f, centre + d.size * 0.5f);
                kinds.push_back(static_cast<int>(d.kind));
                turns.push_back(d.rotation);
            }
        }
        int fights = 0;
        for (size_t i = 0; i < boxes.size(); ++i)
        {
            for (size_t k = i + 1; k < boxes.size(); ++k)
            {
                const auto& [lo, hi] = boxes[i];
                const auto& [lo2, hi2] = boxes[k];
                if (std::abs(glm::dot(turns[i], turns[k])) < 0.99999f)
                {
                    continue;
                }
                for (int axis = 0; axis < 3; ++axis)
                {
                    const int u = (axis + 1) % 3;
                    const int v = (axis + 2) % 3;
                    const float overlapU = std::min(hi[u], hi2[u]) - std::max(lo[u], lo2[u]);
                    const float overlapV = std::min(hi[v], hi2[v]) - std::max(lo[v], lo2[v]);
                    if (overlapU <= 0.001f || overlapV <= 0.001f)
                    {
                        continue;
                    }
                    if (std::abs(lo[axis] - lo2[axis]) < 0.0005f || std::abs(hi[axis] - hi2[axis]) < 0.0005f)
                    {
                        ++fights;
                        UNSCOPED_INFO("faces fight: k" << kinds[i] << " k" << kinds[k] << " at " << (turns[i] * ((lo + hi) * 0.5f)).x << "," << (turns[i] * ((lo + hi) * 0.5f)).y << "," << (turns[i] * ((lo + hi) * 0.5f)).z << " " << lo.x << " " << lo.y << " " << lo.z << " / " << hi.x << " " << hi.y << " " << hi.z << " and " << lo2.x << " "
                                                      << lo2.y << " " << lo2.z << " / " << hi2.x << " " << hi2.y << " " << hi2.z);
                    }
                }
            }
        }
        CHECK(fights == 0);
    }
}

TEST_CASE("Ducts on upper floors drop through the ceiling of a room under them now and then, the hole open but for its grille", "[facility]")
{
    int drops = 0;
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        INFO("seed " << seed);
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        const std::vector<Solid> solids = SolidsOf(blueprint);
        for (const FacilityLayout::Drop& drop : layout.drops)
        {
            ++drops;
            REQUIRE(drop.floor >= 1);
            CHECK(layout.At(drop.floor, drop.cell.x, drop.cell.y) == FacilityLayout::Cell::Duct);
            const FacilityLayout::Cell below = layout.At(drop.floor - 1, drop.cell.x, drop.cell.y);
            CHECK((below == FacilityLayout::Cell::Room || below == FacilityLayout::Cell::Corridor));
            // Nothing solid through the floor between, in the middle of the hole
            const glm::vec3 middle = FacilityMap::ToWorld(layout, drop.floor, glm::vec2(drop.cell) + glm::vec2(0.5f));
            const Solid hole{middle + glm::vec3(-0.3f, -FacilityLayout::kSlab + 0.05f, -0.3f), middle + glm::vec3(0.3f, -0.05f, 0.3f), "hole"};
            for (const Solid& solid : solids)
            {
                INFO(solid.what);
                CHECK_FALSE(Overlap(hole, solid, 0.0f));
            }
            // Its grille lying in it, flat
            const auto grille = std::find_if(blueprint.placements.doors.begin(), blueprint.placements.doors.end(),
                                             [&](const WorldObjects::PlacedDoor& door)
                                             { return door.flat && glm::distance(glm::vec2(door.hinge.x, door.hinge.z), glm::vec2(middle.x, middle.z)) < 0.7f; });
            CHECK(grille != blueprint.placements.doors.end());
        }
    }
    CHECK(drops > 5);
}

TEST_CASE("A building's own pages: every one it wants finds a place on its sheet, and a plan for every noticeboard", "[facility][prints]")
{
    using Kind = FacilityMap::Piece::Kind;
    size_t plans = 0;
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}, uint16_t{12}, uint16_t{30}})
    {
        INFO("seed " << seed);
        FacilityLayout layout = FacilityLayout::Generate(seed);
        layout.outside.label = "BLOCK B";
        const FacilityMap::Blueprint blueprint = FacilityMap::Draw(layout);
        SitePrints prints(layout);
        std::vector<std::pair<const MeshData*, const FacilityMap::Dressing*>> parts;
        for (const FacilityMap::Dressing& d : blueprint.furnishing)
        {
            if (d.form != FacilityMap::Dressing::Form::Model)
            {
                continue;
            }
            REQUIRE(PropKit::Has(d.text));
            for (const PropKit::Part& part : PropKit::Find(d.text))
            {
                if (part.kind == Kind::Print || part.kind == Kind::Display)
                {
                    parts.emplace_back(&part.mesh, &d);
                    prints.Want(part.mesh, d.shape, d.fitting);
                }
            }
            if (d.text == "pin_plan")
            {
                ++plans;
                REQUIRE(d.fitting >= 0);
                CHECK(layout.fittings[static_cast<size_t>(d.fitting)].kind == FacilityLayout::Fitting::Noticeboard);
            }
        }
        REQUIRE(parts.size() > 10);
        prints.Settle();
        REQUIRE(prints.Size().x > 0);
        CHECK(prints.Size().y <= 8192);
        for (const auto& [mesh, d] : parts)
        {
            MeshData kept;
            MeshData own;
            prints.Split(*mesh, d->shape, d->fitting, kept, own);
            CHECK(kept.indices.size() + own.indices.size() == mesh->indices.size());
            // No face with a corner left on another picture, which would stretch it
            bool whole = true;
            for (size_t i = 0; i + 2 < mesh->indices.size(); i += 3)
            {
                const auto on = [&](size_t k) { return SitePrints::At(mesh->vertices[mesh->indices[i + k]].uv); };
                whole = whole && on(0) == on(1) && on(1) == on(2);
            }
            CHECK(whole);
            CHECK(std::all_of(own.vertices.begin(), own.vertices.end(), [](const MeshVertex& v) { return v.uv.x >= 0.0f && v.uv.y >= 0.0f && v.uv.x <= 1.0f && v.uv.y <= 1.0f; }));
        }
        const ImageData sheet = prints.Draw();
        REQUIRE(sheet.IsValid());
        // To be looked at
        if (const char* folder = std::getenv("PREDATION_PRINTS"); folder != nullptr)
        {
            WritePng((std::filesystem::path(folder) / ("prints_" + std::to_string(seed) + ".png")).string(), sheet);
        }
    }
    CHECK(plans > 0);
}

TEST_CASE("An outpost's smaller buildings each trade in what they are for, off a concourse of their own", "[facility][outpost]")
{
    using H = FacilityLayout::House;
    struct Kind
    {
        H theme;
        int trades;
        int along;
        int deep;
    };
    static constexpr Kind kKinds[] = {{H::Store, 2, 17, 17}, {H::Workshop, 1, 17, 17}, {H::Yard, 4, 19, 18}, {H::Operations, 0, 17, 16}, {H::Quarters, 0, 17, 15}, {H::Offices, 0, 15, 15}};
    for (const Kind& kind : kKinds)
    {
        int made = 0;
        std::set<std::vector<int>> shapes;
        for (uint32_t seed = 1; seed <= 16; ++seed)
        {
            INFO("theme " << static_cast<int>(kind.theme) << " seed " << seed);
            FacilityLayout::Options options;
            options.house = H::Mall;
            options.theme = kind.theme;
            options.trades = kind.trades;
            options.least = 7;
            const int along = kind.along + static_cast<int>(seed % 3);
            options.exitSide = static_cast<int>(seed % 4);
            options.width = options.exitSide < 2 ? kind.deep : along;
            options.depth = options.exitSide < 2 ? along : kind.deep;
            options.minFloors = options.maxFloors = 2 + static_cast<int>(seed % 2);
            options.exits = 1;
            options.exitAlong = along / 2;
            const FacilityLayout plan = FacilityLayout::Generate(seed * 77u, options);
            const std::vector<bool> reach = plan.Reachable(false);
            for (const FacilityLayout::Room& room : plan.rooms)
            {
                CHECK(reach[plan.Index(room.floor, room.min.x, room.min.y)]);
            }
            bool all = !plan.exits.empty() && plan.stairwells.size() + 1 >= static_cast<size_t>(plan.floors);
            for (size_t i = 0; i < plan.stalls.size(); ++i)
            {
                const bool wanted = (kind.trades >> i & 1) != 0;
                all = all && plan.stalls[i].there == wanted;
            }
            made += all ? 1 : 0;
            CHECK(FacilityMall::NameBoard(plan).there);
            shapes.insert(plan.heights);
        }
        INFO("theme " << static_cast<int>(kind.theme));
        CHECK(made >= 10);
        CHECK(shapes.size() >= 14);
    }
}

TEST_CASE("An outpost's mall has its three shops off a concourse, every room reached, and no two shaped alike", "[facility][outpost]")
{
    using Cell = FacilityLayout::Cell;
    std::set<std::vector<int>> shapes;
    std::set<int> rises;
    constexpr uint32_t kSeeds = 24;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed)
    {
        INFO("seed " << seed);
        FacilityLayout::Options options;
        options.house = FacilityLayout::House::Mall;
        options.width = 26 + static_cast<int>(seed % 3) * 2;
        options.depth = 38 + static_cast<int>(seed % 4) * 2;
        options.minFloors = options.maxFloors = 3;
        options.exits = 1;
        options.exitSide = 1;
        options.exitAlong = 14 + static_cast<int>(seed * 5 % 12);
        const FacilityLayout plan = FacilityLayout::Generate(seed, options);
        const std::vector<bool> reach = plan.Reachable(false);
        for (const FacilityLayout::Room& room : plan.rooms)
        {
            CHECK(reach[plan.Index(room.floor, room.min.x, room.min.y)]);
        }
        for (const FacilityLayout::Service& stall : plan.stalls)
        {
            CHECK(stall.there);
        }
        CHECK(plan.stairwells.size() >= 2);
        CHECK(plan.exits.size() >= 2);
        std::vector<int> shape;
        int empty = 0;
        for (int x = 0; x < plan.width; ++x)
        {
            for (int z = 0; z < plan.depth; ++z)
            {
                shape.push_back(plan.Height(x, z));
                empty += plan.Height(x, z) == 0 ? 1 : 0;
                // Nobody on a gallery with nothing under it, nor glass over a room
                if (plan.Skylit(x, z))
                {
                    CHECK(plan.Concourse(x, z));
                    CHECK(plan.At(0, x, z) != Cell::Solid);
                }
            }
        }
        shapes.insert(shape);
        // Not a plain rectangle
        CHECK(empty > plan.width * plan.depth / 20);
        const FacilityMall::Ridges ridges = FacilityMall::RidgesOf(plan);
        rises.insert(static_cast<int>(ridges.rise * 100.0f));
        // A gutter on every line between cells, whichever way they run
        CHECK(ridges.Over({3.0f, 5.0f}) < ridges.Over({3.5f, 5.5f}) - 0.4f);
        CHECK(FacilityMall::NameBoard(plan).there);
        // Its parts cover it once
        int covered = 0;
        for (const FacilityMall::Part& part : FacilityMall::Parts(plan))
        {
            covered += (part.cells.z - part.cells.x) * (part.cells.w - part.cells.y);
        }
        CHECK(covered == plan.width * plan.depth - empty);
    }
    CHECK(shapes.size() == kSeeds);
    CHECK(rises.size() == 3);
}
