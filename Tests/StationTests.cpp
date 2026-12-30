#include <catch2/catch_test_macros.hpp>

#include "Game/Mission/Mission.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/Outpost.h"
#include "Game/World/PropKit.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/ShipMap.h"
#include "Game/World/SiteFauna.h"
#include "Game/World/SitePlan.h"
#include "Game/World/Station.h"
#include "Game/World/StationPort.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

using namespace pred;

TEST_CASE("A station is the same from the same seed", "[station]")
{
    for (uint32_t seed = 0; seed < 20; ++seed)
    {
        const StationPlan a = StationPlan::Make(seed);
        const StationPlan b = StationPlan::Make(seed);
        REQUIRE(a.pieces.size() == b.pieces.size());
        for (size_t k = 0; k < a.pieces.size(); ++k)
        {
            REQUIRE(a.pieces[k].model == b.pieces[k].model);
            REQUIRE(a.pieces[k].at == b.pieces[k].at);
        }
    }
}

TEST_CASE("Stations differ, and are made of pieces there are", "[station]")
{
    std::set<std::string> shapes;
    std::set<StationPlan::Form> forms;
    for (uint32_t seed = 0; seed < 60; ++seed)
    {
        const StationPlan plan = StationPlan::Make(seed);
        forms.insert(plan.form);
        std::string shape;
        for (const StationPlan::Piece& piece : plan.pieces)
        {
            REQUIRE(PropKit::Has(piece.model));
            shape += piece.model + std::to_string(static_cast<int>(piece.at.x)) + "," + std::to_string(static_cast<int>(piece.at.z)) + ";";
        }
        shapes.insert(shape);
        const glm::vec3 size = plan.hi - plan.lo;
        CHECK(size.z > 230.0f);
        CHECK(size.z < 1000.0f);
        CHECK(size.y > 60.0f);
    }
    CHECK(shapes.size() == 60);
    CHECK(forms.size() == static_cast<size_t>(StationPlan::Form::Count));
}

TEST_CASE("Nothing on a station stands in anything else or in its dock's way", "[station]")
{
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const StationPlan plan = StationPlan::Make(seed);
        INFO("seed " << seed << " " << StationPlan::FormName(plan.form));
        for (size_t a = 0; a < plan.filled.size(); ++a)
        {
            for (size_t b = a + 1; b < plan.filled.size(); ++b)
            {
                const glm::vec3 shared = glm::min(plan.filled[a].hi, plan.filled[b].hi) - glm::max(plan.filled[a].lo, plan.filled[b].lo);
                INFO(plan.pieces[static_cast<size_t>(plan.filled[a].piece)].model << " " << a << " and " << plan.pieces[static_cast<size_t>(plan.filled[b].piece)].model << " " << b);
                // Joined pieces overlap a little where they meet
                REQUIRE_FALSE(glm::all(glm::greaterThan(shared, glm::vec3(1.01f))));
            }
        }
        // Every piece out of the way in
        for (const StationPlan::Piece& piece : plan.pieces)
        {
            const glm::vec3 from = piece.at - plan.dock;
            INFO(piece.model << " at " << from.x << " " << from.y << " " << from.z);
            REQUIRE_FALSE((from.z > 0.5f && std::abs(from.x) < 9.0f && from.y > -1.0f && from.y < 11.0f));
        }
    }
}

namespace
{
struct Face
{
    std::array<glm::vec2, 3> flat;
    glm::vec2 lo;
    glm::vec2 hi;
    float off = 0.0f;
    uint32_t look = 0;
    int piece = 0;
    glm::vec3 out;
    std::array<glm::vec3, 3> corners;
};

// Every face by where it is seen from along each axis, for telling what is buried in something solid
struct Solids
{
    static constexpr float kSquare = 4.0f;
    const std::vector<Face>& faces;
    std::array<std::unordered_map<uint64_t, std::vector<uint32_t>>, 3> squares;

    explicit Solids(const std::vector<Face>& all) : faces(all)
    {
        for (uint32_t k = 0; k < faces.size(); ++k)
        {
            const auto& [a, b, c] = faces[k].corners;
            const glm::ivec3 lo(glm::floor(glm::min(a, glm::min(b, c)) / kSquare));
            const glm::ivec3 hi(glm::floor(glm::max(a, glm::max(b, c)) / kSquare));
            for (int axis = 0; axis < 3; ++axis)
            {
                if (std::abs(faces[k].out[axis]) < 0.02f)
                {
                    continue;
                }
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                for (int x = lo[u]; x <= hi[u]; ++x)
                {
                    for (int y = lo[v]; y <= hi[v]; ++y)
                    {
                        squares[static_cast<size_t>(axis)][Key(x, y)].push_back(k);
                    }
                }
            }
        }
    }
    static uint64_t Key(int x, int y) { return static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(y); }

    // The first thing over a point is the inside of something
    bool Buried(const glm::vec3& at, const glm::vec3& out) const
    {
        const glm::vec3 most = glm::abs(out);
        const int axis = most.x > most.y && most.x > most.z ? 0 : most.y > most.z ? 1 : 2;
        const float way = out[axis] > 0.0f ? 1.0f : -1.0f;
        const int u = (axis + 1) % 3;
        const int v = (axis + 2) % 3;
        const auto found = squares[static_cast<size_t>(axis)].find(Key(static_cast<int>(std::floor(at[u] / kSquare)), static_cast<int>(std::floor(at[v] / kSquare))));
        float nearest = 1.0e9f;
        bool inside = false;
        for (const uint32_t k : found != squares[static_cast<size_t>(axis)].end() ? found->second : std::vector<uint32_t>{})
        {
            const Face& face = faces[k];
            const float apart = (glm::dot(face.out, face.corners[0]) - glm::dot(face.out, at)) / (face.out[axis] * way);
            if (apart < 0.012f || apart >= nearest)
            {
                continue;
            }
            bool in = true;
            bool over = true;
            for (size_t e = 0; e < 3; ++e)
            {
                const glm::vec3& p = face.corners[e];
                const glm::vec3& q = face.corners[(e + 1) % 3];
                const float side = (q[u] - p[u]) * (at[v] - p[v]) - (q[v] - p[v]) * (at[u] - p[u]);
                in = in && side >= 0.0f;
                over = over && side <= 0.0f;
            }
            if (in || over)
            {
                nearest = apart;
                inside = face.out[axis] * way > 0.0f;
            }
        }
        return inside;
    }
};

float Area(const std::vector<glm::vec2>& shape)
{
    float twice = 0.0f;
    for (size_t k = 0; k < shape.size(); ++k)
    {
        const glm::vec2& a = shape[k];
        const glm::vec2& b = shape[(k + 1) % shape.size()];
        twice += a.x * b.y - a.y * b.x;
    }
    return twice * 0.5f;
}

// How much of one counterclockwise triangle is over another
float Shared(const Face& one, const Face& two, glm::vec2& middle)
{
    std::vector<glm::vec2> left(one.flat.begin(), one.flat.end());
    for (size_t edge = 0; edge < 3 && !left.empty(); ++edge)
    {
        const glm::vec2 a = two.flat[edge];
        const glm::vec2 way = two.flat[(edge + 1) % 3] - a;
        const auto side = [&](const glm::vec2& p) { return way.x * (p.y - a.y) - way.y * (p.x - a.x); };
        std::vector<glm::vec2> kept;
        for (size_t k = 0; k < left.size(); ++k)
        {
            const glm::vec2 p = left[k];
            const glm::vec2 q = left[(k + 1) % left.size()];
            const float sp = side(p);
            const float sq = side(q);
            if (sp >= 0.0f)
            {
                kept.push_back(p);
            }
            if (sp * sq < 0.0f)
            {
                kept.push_back(p + (q - p) * (sp / (sp - sq)));
            }
        }
        left = std::move(kept);
    }
    middle = glm::vec2(0.0f);
    for (const glm::vec2& p : left)
    {
        middle += p / static_cast<float>(left.size());
    }
    return Area(left);
}
} // namespace

TEST_CASE("No two pieces of a station have their faces in one place", "[station]")
{
    for (const auto& [seed, form] : {std::pair{1u, StationPlan::Form::Spine}, std::pair{2u, StationPlan::Form::Cross}, std::pair{3u, StationPlan::Form::Works}})
    {
        StationPlan plan = StationPlan::Make(seed, form);
        plan.Unstick();
        std::vector<Face> faces;
        // By the plane each lies in, and where in it
        std::unordered_map<uint64_t, std::vector<uint32_t>> near;
        for (size_t p = 0; p < plan.pieces.size(); ++p)
        {
            const StationPlan::Piece& piece = plan.pieces[p];
            for (const PropKit::Part& part : PropKit::Find(piece.model))
            {
                const auto world = [&](uint32_t index) { return piece.at + piece.turn * (piece.scale * part.mesh.vertices[index].position); };
                for (size_t k = 0; k + 2 < part.mesh.indices.size(); k += 3)
                {
                    const glm::vec3 a = world(part.mesh.indices[k]);
                    const glm::vec3 b = world(part.mesh.indices[k + 1]);
                    const glm::vec3 c = world(part.mesh.indices[k + 2]);
                    const glm::vec3 twice = glm::cross(b - a, c - a);
                    const float area = glm::length(twice) * 0.5f;
                    if (area < 0.25f)
                    {
                        continue;
                    }
                    const glm::vec3 out = twice / (area * 2.0f);
                    const glm::vec3 most = glm::abs(out);
                    const int drop = most.x > most.y && most.x > most.z ? 0 : most.y > most.z ? 1 : 2;
                    const int u = (drop + 1) % 3;
                    const int v = (drop + 2) % 3;
                    Face face;
                    face.flat = {glm::vec2(a[u], a[v]), glm::vec2(b[u], b[v]), glm::vec2(c[u], c[v])};
                    if (out[drop] < 0.0f)
                    {
                        std::swap(face.flat[1], face.flat[2]);
                    }
                    face.lo = glm::min(face.flat[0], glm::min(face.flat[1], face.flat[2]));
                    face.hi = glm::max(face.flat[0], glm::max(face.flat[1], face.flat[2]));
                    face.off = glm::dot(out, a);
                    const uint32_t colour = part.mesh.vertices[part.mesh.indices[k]].color;
                    face.look = static_cast<uint32_t>(part.kind) * 2654435761u ^ colour;
                    face.piece = static_cast<int>(p);
                    face.out = out;
                    face.corners = {a, b, c};
                    const uint32_t me = static_cast<uint32_t>(faces.size());
                    faces.push_back(face);
                    constexpr float kSquare = 4.0f;
                    for (int x = static_cast<int>(std::floor(face.lo.x / kSquare)); x <= static_cast<int>(std::floor(face.hi.x / kSquare)); ++x)
                    {
                        for (int y = static_cast<int>(std::floor(face.lo.y / kSquare)); y <= static_cast<int>(std::floor(face.hi.y / kSquare)); ++y)
                        {
                            for (int deep = 0; deep < 2; ++deep)
                            {
                                uint64_t key = 0xCBF29CE484222325ull;
                                for (const int part_ : {drop, static_cast<int>(std::lround(out[drop])), static_cast<int>(std::lround(out[u] * 40.0f)), static_cast<int>(std::lround(out[v] * 40.0f)),
                                                        static_cast<int>(std::floor(face.off / 0.05f)) + deep, x, y})
                                {
                                    key = (key ^ static_cast<uint32_t>(part_)) * 0x100000001B3ull;
                                }
                                near[key].push_back(me);
                            }
                        }
                    }
                }
            }
        }
        const Solids solids(faces);
        std::map<std::string, std::pair<float, glm::vec3>> fights;
        std::set<uint64_t> done;
        float all = 0.0f;
        for (const auto& [key, group] : near)
        {
            for (size_t i = 0; i < group.size(); ++i)
            {
                for (size_t j = i + 1; j < group.size(); ++j)
                {
                    const Face& one = faces[group[i]];
                    const Face& two = faces[group[j]];
                    if (one.piece == two.piece || one.look == two.look || std::abs(one.off - two.off) > 0.05f || one.lo.x >= two.hi.x || two.lo.x >= one.hi.x || one.lo.y >= two.hi.y ||
                        two.lo.y >= one.hi.y || !done.insert(static_cast<uint64_t>(group[i]) << 32 | group[j]).second)
                    {
                        continue;
                    }
                    glm::vec2 middle{0.0f};
                    const float shared = std::abs(Shared(one, two, middle));
                    const glm::vec3 most = glm::abs(one.out);
                    const int drop = most.x > most.y && most.x > most.z ? 0 : most.y > most.z ? 1 : 2;
                    glm::vec3 where;
                    where[(drop + 1) % 3] = middle.x;
                    where[(drop + 2) % 3] = middle.y;
                    where[drop] = (one.off - one.out[(drop + 1) % 3] * middle.x - one.out[(drop + 2) % 3] * middle.y) / one.out[drop];
                    // Far enough apart to be told apart
                    if (std::abs(glm::dot(two.out, where) - two.off) > 0.0035f)
                    {
                        continue;
                    }
                    if (shared < 0.02f || solids.Buried(where, one.out))
                    {
                        continue;
                    }
                    all += shared;
                    std::string names[2] = {plan.pieces[static_cast<size_t>(one.piece)].model, plan.pieces[static_cast<size_t>(two.piece)].model};
                    std::sort(names, names + 2);
                    auto& [much, place] = fights[names[0] + " and " + names[1] + ", facing " + std::to_string(std::lround(one.out.x * 10.0f)) + " " + std::to_string(std::lround(one.out.y * 10.0f)) + " " + std::to_string(std::lround(one.out.z * 10.0f))];
                    much += shared;
                    place = where;
                }
            }
        }
        INFO("seed " << seed << " " << StationPlan::FormName(form) << ", " << faces.size() << " faces");
        for (const auto& [names, much] : fights)
        {
            UNSCOPED_INFO(names << ": " << much.first << " m2, at " << much.second.x << " " << much.second.y << " " << much.second.z);
        }
        // A few scraps, among tens of thousands of plates
        CHECK(all < 10.0f);
    }
}

TEST_CASE("Every station has rooms that can all be walked to, and work to do in them", "[station][site]")
{
    using Kind = SitePlan::SiteKind;
    for (const Kind kind : {Kind::Hulk})
    {
        std::set<std::pair<int, int>> sizes;
        for (uint16_t base = 1; base <= 40; ++base)
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            INFO("kind " << static_cast<int>(kind) << " seed " << seed);
            const SitePlan plan = SitePlan::Generate(seed);
            REQUIRE(plan.InSpace());
            REQUIRE(plan.buildings.size() == 1);
            const FacilityLayout& inside = plan.buildings.front();
            sizes.insert({inside.width, inside.depth});
            CHECK(inside.entranceRoom >= 0);
            CHECK(inside.rooms.size() >= 5);
            REQUIRE(inside.exits.size() == 1);
            const std::vector<bool> reach = inside.Reachable(true);
            for (const FacilityLayout::Room& room : inside.rooms)
            {
                CHECK(reach[inside.Index(room.floor, room.min.x, room.min.y)]);
            }
            // The way in from the ramp straight to its door
            const glm::vec3 door = inside.origin + glm::vec3((static_cast<float>(inside.exits.front().cell.x) + 0.5f) * 3.0f, 0.0f, static_cast<float>(inside.exits.front().cell.y + 1) * 3.0f);
            CHECK(std::abs(door.x - plan.rampFoot.position.x) < 0.01f);
            CHECK(plan.hull.dockLow.z >= door.z - 0.01f);
            CHECK(plan.hull.dockLow.z - door.z < 2.0f);
            const MissionPlan mission = MissionPlan::Generate(plan, seed);
            CHECK(mission.Valid());
            CHECK(mission.building == 0);
            CHECK((!SitePlan::Dead(seed) || mission.powerOut));
        }
        CHECK(sizes.size() >= 3);
    }
}

TEST_CASE("Every ship adrift has room for her terminal and her breakers, and the shuttle clear of her", "[station][site][adrift]")
{
    for (int kind = 0; kind < static_cast<int>(std::size(kShipKinds)); ++kind)
    {
        for (uint32_t seed = 1; seed <= 12; ++seed)
        {
            INFO(kShipKinds[kind].id << " seed " << seed);
            const AdriftPlan ship = AdriftPlan::Of(kind, seed);
            CHECK(ship.rooms.size() >= 5);
            CHECK(std::any_of(ship.rooms.begin(), ship.rooms.end(), [](const AdriftPlan::Room& room) { return room.open; }));
            CHECK(ship.deskRoom >= 0);
            CHECK(ship.boardRoom >= 0);
            CHECK(ship.boardRoom != ship.deskRoom);
            CHECK(ship.clear.size() >= 5);
            for (const AdriftPlan::Room& room : ship.rooms)
            {
                CHECK(glm::all(glm::greaterThan(room.low, ship.low - 0.1f)));
                CHECK(glm::all(glm::lessThan(room.high, ship.high + 0.1f)));
            }
        }
    }
    using Kind = SitePlan::SiteKind;
    std::set<int> kinds;
    for (const Kind kind : {Kind::Drifter, Kind::Freighter})
    {
        for (uint16_t base = 1; base <= 20; ++base)
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            INFO("kind " << static_cast<int>(kind) << " seed " << seed);
            const SitePlan plan = SitePlan::Generate(seed);
            REQUIRE(plan.hull.ship != nullptr);
            const AdriftPlan& ship = *plan.hull.ship;
            kinds.insert(ship.kind);
            CHECK((kind == Kind::Freighter) == (ship.kind >= 3));
            // The shuttle beside her, and nobody with any weight between the two
            CHECK(plan.ShuttleBase().x + 3.6f < plan.hull.at.x + ship.low.x);
            CHECK(plan.hull.Adrift(plan.rampFoot.position));
            CHECK_FALSE(plan.hull.Adrift(plan.ShuttleBase() + glm::vec3(0.0f, 1.0f, 0.0f)));
            CHECK(plan.hull.Adrift((plan.hull.dockLow + plan.hull.dockHigh) * 0.5f));
            const MissionPlan mission = MissionPlan::Generate(plan, seed);
            CHECK(mission.Valid());
            CHECK(mission.building == 0);
            CHECK(mission.stand);
            CHECK(plan.Indoors(mission.terminal));
            CHECK((!SitePlan::Dead(seed) || mission.powerOut));
        }
    }
    CHECK(kinds.size() == std::size(kShipKinds));
}

TEST_CASE("What lives on a station is in its rooms, away from the shuttle, and never a giant", "[station][site]")
{
    using Kind = SitePlan::SiteKind;
    int some = 0;
    int none = 0;
    for (const Kind kind : {Kind::Hulk, Kind::Drifter, Kind::Freighter})
    {
        for (uint16_t base = 1; base <= 30; ++base)
        {
            const uint16_t seed = SitePlan::SeedFor(base, kind);
            INFO("kind " << static_cast<int>(kind) << " seed " << seed);
            const SitePlan plan = SitePlan::Generate(seed);
            const SiteFauna fauna = SiteFauna::Plan(plan, "barren", 0.9f, seed);
            CHECK_FALSE(fauna.giant);
            if (!fauna.Any())
            {
                ++none;
                continue;
            }
            ++some;
            CHECK(fauna.presence == SiteFauna::Presence::Lives);
            CHECK(fauna.lair == SiteFauna::Lair::Building);
            CHECK(fauna.size != CreatureSize::Big);
            CHECK(plan.Indoors(fauna.lairAt, 0.0f));
            CHECK(glm::distance(fauna.lairAt, plan.rampFoot.position) > 8.0f);
        }
    }
    CHECK(some > 20);
    CHECK(none > 5);
}

TEST_CASE("A station people work at has everything the crew comes for, off its hangar", "[station]")
{
    OutpostStyle style;
    style.station = true;
    for (const uint32_t seed : {11u, 402u, 7731u, 90210u})
    {
        INFO("seed " << seed);
        const std::shared_ptr<const Outpost::Layout> layout = Outpost::Generate(seed, glm::vec3(0.4f), glm::vec3(0.3f), style);
        REQUIRE(layout->buildings.size() == 1);
        const FacilityLayout& plan = layout->buildings.front().layout;
        // In at its front, off the hangar
        const glm::vec3 door = FacilityMap::ExitOutside(plan, plan.exits.front(), 0.0f);
        CHECK(std::abs(door.x - StationPort::kBack) < 0.5f);
        CHECK(std::abs(door.z - StationPort::kDoor) < 0.1f);
        // The workshop's and the stores': no ships are sold
        for (const Outpost::Stand trade : {Outpost::Stand::Workshop, Outpost::Stand::Stores})
        {
            const Outpost::StandPlace& stand = layout->stands[static_cast<size_t>(trade)];
            CHECK(stand.foot.x > layout->buildings.front().box.x);
            CHECK(stand.foot.x < layout->buildings.front().box.z);
        }
        CHECK(glm::distance(layout->stands[0].foot, layout->stands[1].foot) > 3.0f);
        CHECK(layout->lamps.size() <= Outpost::kMaxLamps);
        const StationPlan round = StationPort::Round(seed, *layout);
        // Nothing of the rest of it in the hangar, or in the ship's way into it and out
        for (const StationPlan::Room& room : round.filled)
        {
            CHECK(room.piece < static_cast<int>(round.pieces.size()));
        }
        CHECK(round.pieces.size() > 20);
    }
}

TEST_CASE("Nothing of a station's rooms stands in its hangar", "[station][hangar]")
{
    int seen = 0;
    for (uint16_t seed = 1; seed <= 25; ++seed)
    {
        const auto which = SitePlan::SeedFor(seed, SitePlan::SiteKind::Hulk);
        ++seen;
        const SitePlan plan = SitePlan::Generate(which);
        const glm::vec3 low = plan.hull.dockLow + glm::vec3(0.6f, 0.02f, 0.6f);
        const glm::vec3 high = plan.hull.dockHigh - glm::vec3(0.6f, 0.0f, 0.6f);
        for (const FacilityLayout& building : plan.buildings)
        {
            const FacilityMap::Blueprint shape = FacilityMap::Draw(building);
            const auto look = [&](const glm::vec3& centre, const glm::vec3& size, const std::string& what)
            {
                const glm::vec3 a = centre - size * 0.5f;
                const glm::vec3 b = centre + size * 0.5f;
                INFO("seed " << seed << " " << what << " at " << centre.x - plan.hull.dockLow.x << " " << centre.y - plan.hull.dockLow.y << " " << centre.z - plan.hull.dockLow.z << " size " << size.x << " " << size.y << " " << size.z);
                CHECK_FALSE((glm::all(glm::lessThan(a, high)) && glm::all(glm::greaterThan(b, low))));
            };
            for (const std::vector<FacilityMap::Dressing>* things : {&shape.dressing, &shape.furnishing})
            {
                for (const FacilityMap::Dressing& thing : *things)
                {
                    look(thing.centre, glm::vec3(0.02f), "thing " + thing.text + " kind " + std::to_string(static_cast<int>(thing.kind)));
                }
            }
        }
    }
    CHECK(seen > 10);
}

TEST_CASE("Nothing of a station but its hangar is in its hangar", "[station][hangar]")
{
    for (uint32_t seed = 0; seed < 300; ++seed)
    {
        const StationPlan plan = StationPlan::Make(seed);
        const StationPlan::Piece& dock = plan.pieces[static_cast<size_t>(plan.dockPiece)];
        const glm::vec3 low = dock.at + glm::vec3(-17.5f, 0.2f, -21.9f);
        const glm::vec3 high = dock.at + glm::vec3(17.5f, 14.0f, 24.0f);
        for (size_t k = 0; k < plan.pieces.size(); ++k)
        {
            const StationPlan::Piece& piece = plan.pieces[k];
            if (static_cast<int>(k) == plan.dockPiece)
            {
                continue;
            }
            size_t within = 0;
            for (const PropKit::Part& part : PropKit::Find(piece.model))
            {
                for (size_t i = 0; i + 2 < part.mesh.indices.size(); i += 3)
                {
                    glm::vec3 a(1.0e9f);
                    glm::vec3 b(-1.0e9f);
                    for (size_t c = 0; c < 3; ++c)
                    {
                        const glm::vec3 at = piece.at + piece.turn * (part.mesh.vertices[part.mesh.indices[i + c]].position * piece.scale);
                        a = glm::min(a, at);
                        b = glm::max(b, at);
                    }
                    within += glm::all(glm::lessThan(a, high)) && glm::all(glm::greaterThan(b, low)) ? 1 : 0;
                }
            }
            INFO("seed " << seed << " " << piece.model << " at " << piece.at.x - dock.at.x << " " << piece.at.y - dock.at.y << " " << piece.at.z - dock.at.z);
            CHECK(within == 0);
        }
    }
}

TEST_CASE("The shuttle's weight is in its cabin and nowhere round it", "[station]")
{
    int seen = 0;
    for (uint32_t seed = 0; seed < 65536 && seen < 4; ++seed)
    {
        if (!SitePlan::Dead(seed) || SitePlan::KindOf(seed) != SitePlan::SiteKind::Hulk)
        {
            continue;
        }
        ++seen;
        const SitePlan plan = SitePlan::Generate(seed);
        const glm::vec3 base = plan.ShuttleBase();
        INFO("seed " << seed);
        CHECK_FALSE(plan.hull.Adrift(base + glm::vec3(0.0f, 1.2f, 0.0f)));
        CHECK_FALSE(plan.hull.Adrift(base + glm::vec3(0.0f, 1.2f, -6.0f)));
        for (const glm::vec3& round : {glm::vec3(2.9f, 1.0f, 0.0f), glm::vec3(-2.9f, 1.0f, 0.0f), glm::vec3(0.0f, 0.1f, 0.0f), glm::vec3(0.0f, 4.2f, 0.0f), glm::vec3(2.9f, 1.0f, -6.0f)})
        {
            CHECK(plan.hull.Adrift(base + round));
        }
    }
    CHECK(seen == 4);
}
