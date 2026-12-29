#include "Engine/Render/Primitives.h"
#include "Game/World/Outpost.h"
#include "Game/World/Lettering.h"
#include "Game/World/OutpostAreas.h"
#include "Game/World/OutpostHalls.h"
#include "Game/World/OutpostKit.h"
#include "Game/World/OutpostLife.h"
#include "Game/World/PropKit.h"
#include "Game/World/FacilityMap.h"
#include "Tests/FloatingParts.h"
#include "Tests/OverlapFinder.h"
#include "Tests/SharedFaces.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <numeric>
#include <set>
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

namespace
{
// What it is made of, by its name: panel_12 is panel
std::string Stuff(const std::string& name)
{
    const size_t kind = name.find("kind ");
    return kind != std::string::npos ? name.substr(kind, 7) : name.substr(0, name.find_first_of("0123456789"));
}

// Whatever of an outpost is drawn, and what would hide what is in it
void Gather(const Layout& layout, OverlapFinder& finder, std::vector<TurnedBox>& solids, bool buildings)
{
    for (const ModelAsset* model : {&layout.solid, &layout.dressing})
    {
        for (const ModelPart& part : model->parts)
        {
            if (part.name.rfind("solid_", 0) == 0)
            {
                continue;
            }
            const MeshData mesh = model->BuildPartMesh(part);
            finder.Add(part.name, mesh, part.LocalMatrix());
            if (part.shape == PartShape::Box && part.glass <= 0.0f)
            {
                solids.push_back(TurnedBox::Of(part.name, part.LocalMatrix(), part.size * -0.5f, part.size * 0.5f));
            }
        }
    }
    for (const Standing& thing : layout.props)
    {
        glm::mat4 place = glm::rotate(glm::translate(glm::mat4(1.0f), thing.at), glm::radians(thing.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        place = glm::scale(glm::rotate(place, glm::radians(thing.tip), glm::vec3(1.0f, 0.0f, 0.0f)), glm::vec3(thing.along, 1.0f, 1.0f) * thing.size);
        MeshData whole;
        for (const PropKit::Part& part : PropKit::Find(thing.name))
        {
            whole.Append(part.mesh, glm::mat4(1.0f));
        }
        finder.Add("prop " + thing.name + " ", whole, place);
    }
    for (size_t i = 0; buildings && i < layout.buildings.size(); ++i)
    {
        const FacilityMap::Blueprint plan = FacilityMap::Draw(layout.buildings[i].layout);
        const auto add = [&](const std::string& what, const glm::vec3& centre, const glm::vec3& size, const glm::quat& turn, bool hides)
        {
            const glm::mat4 place = glm::translate(glm::mat4(1.0f), centre) * glm::mat4_cast(turn);
            finder.Add(what, Primitives::Box(size), place);
            if (hides)
            {
                solids.push_back(TurnedBox::Of(what, place, size * -0.5f, size * 0.5f));
            }
        };
        using Piece = FacilityMap::Piece;
        const std::string which = "building " + std::to_string(i);
        for (const Piece& piece : plan.pieces)
        {
            if (piece.kind == Piece::Kind::Furniture)
            {
                continue; // only bumped into
            }
            const glm::vec3 lo = piece.centre - piece.size * 0.5f;
            const glm::vec3 hi = piece.centre + piece.size * 0.5f;
            char span[96];
            std::snprintf(span, sizeof(span), " %.3f %.3f %.3f to %.3f %.3f %.3f", static_cast<double>(lo.x), static_cast<double>(lo.y), static_cast<double>(lo.z), static_cast<double>(hi.x), static_cast<double>(hi.y), static_cast<double>(hi.z));
            add(which + " piece, kind " + std::to_string(static_cast<int>(piece.kind)) + span, piece.centre, piece.size, glm::angleAxis(piece.yaw, glm::vec3(0.0f, 1.0f, 0.0f)), piece.Structural());
        }
        for (const auto& shape : plan.shapes)
        {
            finder.Add(which + " shape, kind " + std::to_string(static_cast<int>(shape.kind)), shape.mesh, glm::mat4(1.0f));
        }
        for (const FacilityMap::Dressing& thing : plan.dressing)
        {
            if (thing.form == FacilityMap::Dressing::Form::Box)
            {
                add(which + " dressing, kind " + std::to_string(static_cast<int>(thing.kind)), thing.centre, thing.size, thing.rotation, thing.kind != Piece::Kind::Glazing && thing.kind != Piece::Kind::Glass);
            }
        }
    }
}
} // namespace

TEST_CASE("Every prop hangs together: no piece of one is apart from the rest", "[outpost][kit][whole]")
{
    // Held by what they are set in, not by one another
    const std::set<std::string> held{"adit_steel_bay", "adit_timber_bay", "pipe_rack_bay", "pipe_rack_end_a", "pipe_rack_end_b", "lift_landing", "hung_spanners",
                                     "basin", "sea_ladder_head", "survey_battens_both", "sh_ceiling"};
    std::vector<std::string> apart;
    for (const std::string& name : PropKit::Names())
    {
        if (held.count(name) > 0)
        {
            continue;
        }
        // Its pieces, by the corners they share
        std::vector<glm::vec3> corners;
        for (const PropKit::Part& part : PropKit::Find(name))
        {
            for (const uint32_t index : part.mesh.indices)
            {
                corners.push_back(part.mesh.vertices[index].position);
            }
        }
        std::map<std::array<int, 3>, size_t> known;
        std::vector<size_t> up(corners.size() / 3);
        std::iota(up.begin(), up.end(), size_t{0});
        const auto root = [&](size_t i)
        {
            while (up[i] != i)
            {
                i = up[i] = up[up[i]];
            }
            return i;
        };
        for (size_t i = 0; i < corners.size(); ++i)
        {
            const glm::vec3 at = glm::round(corners[i] * 2000.0f);
            const auto [found, fresh] = known.try_emplace({static_cast<int>(at.x), static_cast<int>(at.y), static_cast<int>(at.z)}, i / 3);
            if (!fresh)
            {
                up[root(i / 3)] = root(found->second);
            }
        }
        std::map<size_t, TurnedBox> pieces;
        for (size_t t = 0; t < up.size(); ++t)
        {
            std::vector<glm::vec3>& drawn = pieces[root(t)].drawn;
            drawn.insert(drawn.end(), corners.begin() + static_cast<std::ptrdiff_t>(t * 3), corners.begin() + static_cast<std::ptrdiff_t>(t * 3 + 3));
        }
        std::vector<TurnedBox> all;
        float foot = 1.0e9f;
        for (auto& [at, piece] : pieces)
        {
            glm::vec3 lo{1.0e9f};
            glm::vec3 hi{-1.0e9f};
            for (const glm::vec3& p : piece.drawn)
            {
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
            foot = std::min(foot, lo.y);
            TurnedBox box = TurnedBox::Of(name, glm::mat4(1.0f), lo, hi);
            box.drawn = std::move(piece.drawn);
            all.push_back(std::move(box));
        }
        if (all.size() < 2)
        {
            continue;
        }
        // What stands lowest or lies on the ground is held; anything not joined to it is afloat
        const std::vector<std::string> loose = FloatingParts(all, std::max(foot, 0.0f), 0.006f);
        for (size_t i = 0; i < loose.size() && i < 3; ++i)
        {
            apart.push_back(loose[i] + (loose.size() > 3 && i == 0 ? " and " + std::to_string(loose.size() - 1) + " more" : ""));
        }
    }
    for (const std::string& line : apart)
    {
        UNSCOPED_INFO(line);
    }
    CHECK(apart.empty());
}

TEST_CASE("Nothing at an outpost shares a face with anything else, turned or shaped or part of a building", "[outpost][flicker]")
{
    for (const uint32_t seed : {3u, 7u, 21u, 33u, 11u, 9u})
    {
        const std::shared_ptr<const Layout> layout = Generate(seed, glm::vec3(0.4f), glm::vec3(0.3f));
        OverlapFinder finder;
        std::vector<TurnedBox> solids;
        Gather(*layout, finder, solids, true);
        const auto found = finder.Find(solids, KestrelStation::kSlabTop + 0.01f, [](const std::string& a, const std::string& b) { return (Stuff(a) == Stuff(b) && a.find("prop ") == std::string::npos) || (a.find("prop fence") == 0 && b.find("prop fence") == 0) ||
                                                                                                                                           // A door control's face stands 2.5 mm out of its case
                                                                                                                                           (a.find("parked_control") == 0 && b.find("parked_control") == 0); });
        std::map<std::string, int> seen;
        std::string text;
        for (const OverlapFinder::Found& one : found)
        {
            const std::string kind = Stuff(one.a) + "/" + Stuff(one.b);
            if (++seen[kind] <= 3)
            {
                text += OverlapFinder::Text(one) + "\n";
            }
        }
        for (const auto& [kind, count] : seen)
        {
            text += kind + " x" + std::to_string(count) + "\n";
        }
        INFO("seed " << seed << ": " << found.size() << "\n" << text);
        CHECK(found.empty());
    }
}

TEST_CASE("Nothing stands in a wall at an outpost, nor with its face to one", "[outpost][stood]")
{
    static const char* const kFaced[] = {"workbench", "shelving", "cabinet_a", "cabinet_b", "locker", "rack_a", "rack_b", "vending", "fridge", "cooker", "supply_chest", "supply_rack", "gas_bottles", "pad_gas_rack", "water_cooler", "noticeboard"};
    const auto check = [&](const std::string& name, const Layout& layout)
    {
        std::vector<TurnedBox> walls;
        for (const ModelPart& part : layout.solid.parts)
        {
            // The ground's own patches, and pipes that run into what they feed
            if (part.name.rfind("ground_", 0) == 0 || (part.shape == PartShape::Cylinder && part.size.x < 0.3f))
            {
                continue;
            }
            if (part.shape == PartShape::Mesh)
            {
                // Each of its faces, as thin as they are
                for (size_t i = 0; i + 2 < part.mesh.indices.size(); i += 3)
                {
                    const glm::vec3 a = part.mesh.vertices[part.mesh.indices[i]].position;
                    const glm::vec3 b = part.mesh.vertices[part.mesh.indices[i + 1]].position;
                    const glm::vec3 c = part.mesh.vertices[part.mesh.indices[i + 2]].position;
                    glm::vec3 sides[3] = {b - a, c - b, a - c};
                    const int most = glm::length(sides[0]) > glm::length(sides[1]) ? (glm::length(sides[0]) > glm::length(sides[2]) ? 0 : 2) : (glm::length(sides[1]) > glm::length(sides[2]) ? 1 : 2);
                    const glm::vec3 n = glm::cross(sides[0], sides[1]);
                    if (glm::length(n) < 1.0e-5f)
                    {
                        continue;
                    }
                    // Only halves of what is square: its other two sides make the box
                    const glm::vec3 p = sides[(most + 1) % 3];
                    const glm::vec3 q = sides[(most + 2) % 3];
                    if (std::abs(glm::dot(glm::normalize(p), glm::normalize(q))) > 0.2f)
                    {
                        continue;
                    }
                    glm::mat4 own{1.0f};
                    own[0] = glm::vec4(glm::normalize(p), 0.0f);
                    own[1] = glm::vec4(glm::normalize(q), 0.0f);
                    own[2] = glm::vec4(glm::normalize(n), 0.0f);
                    const glm::vec3 middle = (most == 0 ? a + b : most == 1 ? b + c : c + a) * 0.5f;
                    own[3] = glm::vec4(middle, 1.0f);
                    const glm::vec3 half{glm::length(p) * 0.5f, glm::length(q) * 0.5f, 0.005f};
                    walls.push_back(TurnedBox::Of(part.name, part.LocalMatrix() * own, -half, half));
                }
                continue;
            }
            walls.push_back(TurnedBox::Of(part.name, part.LocalMatrix(), part.size * -0.5f, part.size * 0.5f));
        }
        std::vector<TurnedBox> things;
        AddProps(layout.props, things);
        std::string text;
        for (const TurnedBox& thing : things)
        {
            if (std::max({thing.half.x, thing.half.y, thing.half.z}) < 0.2f || thing.name.rfind("fence_", 0) == 0 || thing.name.rfind("lamp_", 0) == 0 || thing.name.rfind("hoist", 0) == 0)
            {
                continue;
            }
            TurnedBox core = thing;
            core.centre += thing.axes[1] * 0.08f;
            core.half = glm::max(thing.half - glm::vec3(0.05f, 0.13f, 0.05f), glm::vec3(0.01f));
            const auto inside = [&](const TurnedBox& by) { return std::find_if(walls.begin(), walls.end(), [&](const TurnedBox& wall)
                                                                              { return glm::length(wall.centre - by.centre) < glm::length(wall.half) + glm::length(by.half) && Touch(by, wall, 0.0f); }); };
            const auto hit = inside(core);
            char line[240];
            // A pipe goes into its tank, and a column has its own foot
            if (hit != walls.end() && !(thing.name == "hall_column" && hit->name.rfind("solid_", 0) == 0) && !(thing.name.rfind("tank_", 0) == 0 && hit->name.rfind("steel_", 0) == 0))
            {
                std::snprintf(line, sizeof(line), "%s at %.2f %.2f %.2f stands in %s about %.2f %.2f %.2f, half %.2f %.2f %.2f\n", thing.name.c_str(), static_cast<double>(thing.centre.x), static_cast<double>(thing.centre.y), static_cast<double>(thing.centre.z), hit->name.c_str(),
                              static_cast<double>(hit->centre.x), static_cast<double>(hit->centre.y), static_cast<double>(hit->centre.z), static_cast<double>(hit->half.x), static_cast<double>(hit->half.y), static_cast<double>(hit->half.z));
                text += line;
            }
            if (std::any_of(std::begin(kFaced), std::end(kFaced), [&](const char* each) { return thing.name == each; }))
            {
                TurnedBox front = core;
                front.half.z = 0.2f;
                front.centre = core.centre - thing.axes[2] * (thing.half.z + 0.25f);
                TurnedBox behind = front;
                behind.centre = core.centre + thing.axes[2] * (thing.half.z + 0.25f);
                if (inside(front) != walls.end() && inside(behind) == walls.end())
                {
                    std::snprintf(line, sizeof(line), "%s at %.2f %.2f %.2f has its back to the room, its face to %s\n", thing.name.c_str(), static_cast<double>(thing.centre.x), static_cast<double>(thing.centre.y), static_cast<double>(thing.centre.z),
                                  inside(front)->name.c_str());
                    text += line;
                }
            }
        }
        INFO(name << "\n" << text);
        CHECK(text.empty());
    };
    const auto alone = [&](const std::string& name, uint32_t seed, const std::function<void(Works&)>& make)
    {
        Layout layout;
        OutpostGround ground;
        OutpostStyle style;
        Outpost::Random random(seed);
        Kit kit{layout, ground, style, random};
        kit.top = KestrelStation::kSlabTop;
        Works w{kit, {0.0f, 0.0f}, 0.0f};
        make(w);
        check(name + " " + std::to_string(seed), layout);
    };
    for (uint32_t seed = 1; seed <= 3; ++seed)
    {
        for (int k = 0; k < static_cast<int>(OutpostAreas::Kind::Count); ++k)
        {
            alone(OutpostAreas::NameOf(static_cast<OutpostAreas::Kind>(k)), seed, [k](Works& w) { OutpostAreas::Build(w, static_cast<OutpostAreas::Kind>(k)); });
        }
        for (int inside = 0; inside < static_cast<int>(OutpostHalls::Inside::Count); ++inside)
        {
            alone("hangar " + std::to_string(inside), seed, [&](Works& w) { OutpostHalls::Hangar(w, 18.0f + 2.0f * static_cast<float>(seed), 24.0f, 7.0f, static_cast<OutpostHalls::Roof>(seed % 4u), static_cast<OutpostHalls::Inside>(inside), "HANGAR"); });
        }
        alone("dome", seed, [seed](Works& w) { OutpostHalls::Dome(w, 8.0f + static_cast<float>(seed), ""); });
        alone("tower", seed, [seed](Works& w) { OutpostHalls::Tower(w, 1 + static_cast<int>(seed % 4u), "TOWER"); });
        for (int room = 0; room < static_cast<int>(OutpostHalls::Room::Count); ++room)
        {
            alone("cabin " + std::to_string(room), seed, [room](Works& w) { OutpostHalls::Cabin(w, 7.0f, 5.0f, static_cast<OutpostHalls::Room>(room), "CABIN"); });
        }
        alone("hut", seed, [seed](Works& w) { OutpostHalls::Hut(w, 4.0f, 13.0f, seed % 2u == 0u, "HUT"); });
        alone("modules", seed, [seed](Works& w) { OutpostHalls::Modules(w, 1 + static_cast<int>(seed % 3u), 1 + static_cast<int>(seed % 2u), "HABITAT"); });
        alone("bridge", seed, [](Works& w) { OutpostAreas::Bridge(w, 10.5f); });
    }
    for (const uint32_t seed : {3u, 7u, 21u, 33u, 11u, 9u})
    {
        check("outpost " + std::to_string(seed), *Generate(seed, glm::vec3(0.4f), glm::vec3(0.3f)));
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

TEST_CASE("Made ground has a side wherever it ends", "[outpost]")
{
    using Kind = pred::OutpostGround::Kind;
    pred::OutpostGround ground;
    ground.Way(Kind::Path, {{-18.0f, 11.3f}, {-3.0f, 13.1f}, {4.0f, 21.0f}, {15.0f, 21.4f}}, 2.4f, false);
    ground.Way(Kind::Path, {{-16.0f, -9.0f}, {-7.5f, -14.0f}, {3.0f, -12.2f}, {9.0f, -20.0f}}, 2.4f, true);
    ground.roads.push_back({{{-30.0f, 0.0f}, {2.0f, 1.0f}, {24.0f, 13.0f}}, 5.0f, 3.0f});
    ground.Carriageways();
    ground.Pavements();
    ground.Rect(Kind::Plaza, {-14.0f, 5.0f, -9.0f, 16.0f});
    ground.Disc(Kind::Yard, {10.0f, -10.0f}, 5.3f);
    ground.Fill(Kind::Plaza, 0.8f);
    ground.Fill(Kind::Plaza, 2.6f, [](const glm::vec2& at) { return at.x > 0.0f; });
    pred::ModelAsset model;
    ground.Draw(0.0f, -0.12f, model);
    // Every upright face's foot, as a line on the ground
    std::vector<std::pair<glm::vec2, glm::vec2>> sides;
    for (const pred::ModelPart& part : model.parts)
    {
        const pred::MeshData& mesh = part.mesh;
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const glm::vec3 p[3] = {mesh.vertices[mesh.indices[i]].position + part.position, mesh.vertices[mesh.indices[i + 1]].position + part.position,
                                    mesh.vertices[mesh.indices[i + 2]].position + part.position};
            const glm::vec3 face = glm::cross(p[1] - p[0], p[2] - p[0]);
            if (glm::length(face) < 1.0e-8f || std::abs(glm::normalize(face).y) > 0.1f || std::min({p[0].y, p[1].y, p[2].y}) > -0.1f)
            {
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                sides.emplace_back(glm::vec2(p[k].x, p[k].z), glm::vec2(p[(k + 1) % 3].x, p[(k + 1) % 3].z));
            }
        }
    }
    int edges = 0;
    int missing = 0;
    for (float z = -24.0f; z < 26.0f; z += 0.37f)
    {
        bool before = false;
        for (float x = -26.0f; x < 28.0f; x += 0.05f)
        {
            const bool made = ground.At({x, z}) != pred::OutpostGround::kBare;
            if (made != before && x > -25.9f)
            {
                ++edges;
                float nearest = 1.0e9f;
                for (const auto& [a, b] : sides)
                {
                    const glm::vec2 ab = b - a;
                    const float t = std::clamp(glm::dot(glm::vec2(x, z) - a, ab) / std::max(glm::dot(ab, ab), 1.0e-8f), 0.0f, 1.0f);
                    nearest = std::min(nearest, glm::distance(glm::vec2(x, z), a + ab * t));
                }
                if (nearest > 0.12f)
                {
                    ++missing;
                    UNSCOPED_INFO("none at " << x << ", " << z);
                }
            }
            before = made;
        }
    }
    CHECK(edges > 200);
    CHECK(missing == 0);
}

TEST_CASE("A kerb comes down to a drive that crosses it", "[outpost]")
{
    using Kind = pred::OutpostGround::Kind;
    pred::OutpostGround ground;
    ground.roads.push_back({{{-40.0f, 0.0f}, {40.0f, 0.0f}}, 5.0f, 3.0f});
    ground.Carriageways();
    ground.Rect(Kind::Road, {-3.0f, 0.0f, 3.0f, 20.0f});
    ground.Pavements();
    // A yard under the pavement is no way across it
    ground.Rect(Kind::Yard, {10.0f, 0.0f, 30.0f, 20.0f});
    const float high = pred::OutpostGround::kKerbHigh;
    CHECK(ground.Height(Kind::Kerb, {3.0f, 5.1f}) < 0.001f);
    CHECK(ground.Height(Kind::Kerb, {3.8f, 5.1f}) > 0.02f);
    CHECK(ground.Height(Kind::Kerb, {3.8f, 5.1f}) < high - 0.02f);
    CHECK(std::abs(ground.Height(Kind::Kerb, {8.0f, 5.1f}) - high) < 0.001f);
    CHECK(std::abs(ground.Height(Kind::Kerb, {20.0f, 5.1f}) - high) < 0.001f);
}
