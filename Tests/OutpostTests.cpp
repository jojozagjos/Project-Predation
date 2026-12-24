#include "Engine/Render/Primitives.h"
#include "Game/World/Outpost.h"
#include "Game/World/Lettering.h"
#include "Game/World/OutpostAreas.h"
#include "Game/World/OutpostHalls.h"
#include "Game/World/OutpostKit.h"
#include "Game/World/OutpostLife.h"
#include "Game/World/PropKit.h"
#include "Tests/FloatingParts.h"
#include "Tests/SharedFaces.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <string>

using namespace pred;
using namespace pred::Outpost;

namespace
{
// One thing built by itself on bare ground
void Built(const std::string& name, uint32_t seed, const std::function<void(Works&)>& make)
{
    INFO(name << ", seed " << seed);
    Layout layout;
    OutpostGround ground;
    OutpostStyle style;
    Outpost::Random random(seed);
    Kit kit{layout, ground, style, random};
    kit.top = KestrelStation::kSlabTop;
    Works w{kit, {0.0f, 0.0f}, 0.0f};
    make(w);
    CHECK(layout.solid.parts.size() + layout.dressing.parts.size() + layout.props.size() > 0);
    const std::vector<std::string> found = SharedFaces({&layout.solid, &layout.dressing}, KestrelStation::kSlabTop + 0.01f);
    for (size_t i = 0; i < found.size() && i < 6; ++i)
    {
        UNSCOPED_INFO(found[i]);
    }
    CHECK(found.empty());
    // All of it held up by something
    std::vector<TurnedBox> boxes;
    AddBoxes(layout.solid.parts, layout.solid, boxes);
    AddBoxes(layout.dressing.parts, layout.dressing, boxes);
    AddProps(layout.props, boxes);
    const std::vector<std::string> floating = FloatingParts(boxes, KestrelStation::kSlabTop);
    for (size_t i = 0; i < floating.size() && i < 8; ++i)
    {
        UNSCOPED_INFO(floating[i]);
    }
    CHECK(floating.empty());
    // Every prop it stands there is one there is
    for (const Standing& thing : layout.props)
    {
        INFO(thing.name);
        const bool grown = thing.name == "tree" || thing.name == "dead tree" || thing.name == "shrub" || thing.name == "grass";
        CHECK((grown || !PropKit::Find(thing.name).empty()));
    }
}
} // namespace

TEST_CASE("What stands about an outpost is whole: no two faces in one place, no prop there is no model of", "[outpost][kit]")
{
    for (uint32_t seed = 1; seed <= 4; ++seed)
    {
        for (int k = 0; k < static_cast<int>(OutpostAreas::Kind::All); ++k)
        {
            if (k == static_cast<int>(OutpostAreas::Kind::Count))
            {
                continue;
            }
            Built(OutpostAreas::NameOf(static_cast<OutpostAreas::Kind>(k)), seed, [k](Works& w) { OutpostAreas::Build(w, static_cast<OutpostAreas::Kind>(k)); });
        }
        for (int roof = 0; roof < 4; ++roof)
        {
            const int inside = (roof + static_cast<int>(seed)) % static_cast<int>(OutpostHalls::Inside::Count);
            Built("hangar " + std::to_string(roof) + " " + std::to_string(inside), seed, [&](Works& w)
                  { OutpostHalls::Hangar(w, 18.0f + 2.0f * static_cast<float>(seed), 24.0f, 7.0f, static_cast<OutpostHalls::Roof>(roof), static_cast<OutpostHalls::Inside>(inside), "HANGAR"); });
        }
        Built("dome", seed, [seed](Works& w) { OutpostHalls::Dome(w, 8.0f + static_cast<float>(seed), ""); });
        Built("tower", seed, [seed](Works& w) { OutpostHalls::Tower(w, 1 + static_cast<int>(seed % 4u), "TOWER"); });
        for (int room = 0; room < static_cast<int>(OutpostHalls::Room::Count); ++room)
        {
            Built("cabin " + std::to_string(room), seed, [room](Works& w) { OutpostHalls::Cabin(w, 7.0f, 5.0f, static_cast<OutpostHalls::Room>(room), "CABIN"); });
        }
        Built("hut", seed, [seed](Works& w) { OutpostHalls::Hut(w, 4.0f, 13.0f, seed % 2u == 0u, "HUT"); });
        Built("modules", seed, [seed](Works& w) { OutpostHalls::Modules(w, 1 + static_cast<int>(seed % 3u), 1 + static_cast<int>(seed % 2u), "HABITAT"); });
        Built("bridge", seed, [](Works& w) { OutpostAreas::Bridge(w, 10.5f); });
    }
}

TEST_CASE("Every face about an outpost looks the way it is lit from", "[outpost][kit]")
{
    const MeshData box = Primitives::Box(glm::vec3(1.0f));
    const auto sense = [](const MeshData& mesh, size_t t)
    {
        const MeshVertex& a = mesh.vertices[mesh.indices[t]];
        const MeshVertex& b = mesh.vertices[mesh.indices[t + 1]];
        const MeshVertex& c = mesh.vertices[mesh.indices[t + 2]];
        return glm::dot(glm::cross(b.position - a.position, c.position - a.position), a.normal + b.normal + c.normal);
    };
    const float right = sense(box, 0) > 0.0f ? 1.0f : -1.0f;
    for (const uint32_t seed : {kKestrelSeed, 7u, 19u})
    {
        const std::shared_ptr<const Layout> layout = Generate(seed, glm::vec3(0.4f), glm::vec3(0.3f));
        size_t meshes = 0;
        for (const ModelAsset* model : {&layout->solid, &layout->dressing})
        {
            for (const ModelPart& part : model->parts)
            {
                if (part.shape != PartShape::Mesh)
                {
                    continue;
                }
                ++meshes;
                int wrong = 0;
                for (size_t t = 0; t + 2 < part.mesh.indices.size(); t += 3)
                {
                    wrong += sense(part.mesh, t) * right < -1.0e-7f ? 1 : 0;
                }
                INFO("seed " << seed << " " << part.name << ": " << wrong << " of " << part.mesh.indices.size() / 3);
                CHECK(wrong * 50 <= static_cast<int>(part.mesh.indices.size() / 3));
                CHECK(part.size == glm::vec3(1.0f));
            }
        }
        CHECK(meshes > 20);
    }
}

TEST_CASE("Ships come down at an outpost, stand a while and go again, without a jump", "[outpost]")
{
    constexpr double kStep = 0.05;
    for (uint32_t seed = 1; seed <= 6; ++seed)
    {
        bool seen[4]{};
        int down = 0;
        int ticks = 0;
        OutpostLife::Visit was = OutpostLife::At(seed, 1, 3, 0.0);
        OutpostLife::Flight flew = OutpostLife::FlightOf(was);
        int jumps = 0;
        int swapped = 0;
        int skipped = 0;
        for (double clock = kStep; clock < 1500.0; clock += kStep, ++ticks)
        {
            const OutpostLife::Visit visit = OutpostLife::At(seed, 1, 3, clock);
            const OutpostLife::Flight flight = OutpostLife::FlightOf(visit);
            seen[static_cast<size_t>(visit.stage)] = true;
            down += visit.stage == OutpostLife::Stage::Down ? 1 : 0;
            const bool away = visit.stage == OutpostLife::Stage::Away || was.stage == OutpostLife::Stage::Away;
            if (!away)
            {
                jumps += std::abs(flight.high - flew.high) > 8.0f || std::abs(flight.along - flew.along) > 12.0f || std::abs(flight.pitch - flew.pitch) > 1.0f ? 1 : 0;
                swapped += visit.ship != was.ship ? 1 : 0;
            }
            // One after the other, none left out
            skipped += visit.stage != was.stage && static_cast<int>(visit.stage) != (static_cast<int>(was.stage) + 1) % 4 ? 1 : 0;
            if (visit.stage == OutpostLife::Stage::Down)
            {
                CHECK(flight.high == 0.0f);
                CHECK(flight.along == 0.0f);
            }
            was = visit;
            flew = flight;
        }
        INFO("seed " << seed << ": down " << down << " of " << ticks);
        CHECK(jumps == 0);
        CHECK(swapped == 0);
        CHECK(skipped == 0);
        CHECK(std::all_of(std::begin(seen), std::end(seen), [](bool s) { return s; }));
        CHECK(down * 5 > ticks * 2);
    }
    CHECK(OutpostLife::At(3, 1, 0, 100.0).stage == OutpostLife::Stage::Away);
}

TEST_CASE("A yard's crane keeps to its lanes and never jumps", "[outpost]")
{
    for (const uint32_t seed : {7u, 331u, 90210u})
    {
        const float length = 23.8f;
        float before = OutpostLife::CraneAt(seed, length, 5000.0);
        float least = before;
        float most = before;
        for (double t = 5000.05; t < 5600.0; t += 0.05)
        {
            const float at = OutpostLife::CraneAt(seed, length, t);
            REQUIRE(at >= 0.0f);
            REQUIRE(at <= 1.0f);
            REQUIRE(std::abs(at - before) * length < 0.05f);
            before = at;
            least = std::min(least, at);
            most = std::max(most, at);
        }
        CHECK(least < 0.01f);
        CHECK(most > 0.99f);
    }
}

TEST_CASE("Cargo carriers go from mat to mat, never two at one", "[outpost]")
{
    for (const size_t mats : {size_t{2}, size_t{3}, size_t{5}})
    {
        const size_t carriers = std::min<size_t>(mats - 1, 3);
        std::vector<OutpostLife::Carry> was(carriers);
        int flights = 0;
        for (double clock = 0.0; clock < 2400.0; clock += 0.25)
        {
            std::vector<int> on(mats, 0);
            for (size_t i = 0; i < carriers; ++i)
            {
                const OutpostLife::Carry carry = OutpostLife::CarryAt(i, carriers, mats, clock);
                // Where it stands, or is on its way to
                ++on[carry.to];
                if (clock > 0.0)
                {
                    flights += carry.since >= 0.0f && was[i].since < 0.0f ? 1 : 0;
                    CHECK((carry.from == was[i].from || carry.from == was[i].to));
                    CHECK(std::abs(carry.fans - was[i].fans) < 0.12f);
                    CHECK((carry.since < 0.0f || carry.fans == 1.0f));
                }
                was[i] = carry;
            }
            CHECK(*std::max_element(on.begin(), on.end()) == 1);
        }
        CHECK(flights > 20);
    }
}

TEST_CASE("An outpost's buildings of three storeys have a lift to every floor, its doors onto a corridor", "[outpost]")
{
    int tall = 0;
    int lifted = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        const std::shared_ptr<const Layout> made = Generate(seed, glm::vec3(0.3f), glm::vec3(0.4f));
        for (const Layout::Building& building : made->buildings)
        {
            const FacilityLayout& plan = building.layout;
            tall += plan.floors >= 3 ? 1 : 0;
            for (const FacilityLayout::Stairwell& well : plan.stairwells)
            {
                if (well.way != FacilityLayout::Stairwell::Way::Lift)
                {
                    continue;
                }
                INFO("seed " << seed);
                ++lifted;
                CHECK(well.floor == 0);
                CHECK(well.Top() == plan.floors - 1);
                const int back = well.rising ? -1 : 1;
                const glm::ivec2 before = well.min + (well.alongX ? glm::ivec2(back, 0) : glm::ivec2(0, back));
                for (int f = 0; f < plan.floors; ++f)
                {
                    INFO("floor " << f);
                    CHECK(plan.At(f, before.x, before.y) == FacilityLayout::Cell::Corridor);
                }
            }
        }
    }
    INFO(lifted << " of " << tall);
    CHECK(tall > 5);
    CHECK(lifted * 10 >= tall * 8);
}

TEST_CASE("Letters keep to their places and face whoever reads them", "[outpost]")
{
    for (const char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+./:&<>^~"))
    {
        INFO(c);
        const MeshData mesh = Lettering::Mesh(std::string(1, c), 0.7f);
        REQUIRE(!mesh.indices.empty());
        for (const MeshVertex& vertex : mesh.vertices)
        {
            CHECK(std::abs(vertex.position.x) < 0.30f);
            CHECK(std::abs(vertex.position.y) < 0.38f);
        }
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const glm::vec3& a = mesh.vertices[mesh.indices[i]].position;
            const glm::vec3 cross = glm::cross(mesh.vertices[mesh.indices[i + 1]].position - a, mesh.vertices[mesh.indices[i + 2]].position - a);
            CHECK(cross.z < 1.0e-7f);
        }
    }
}
