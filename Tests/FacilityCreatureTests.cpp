#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/Creature.h"
#include "Game/Creature/CreatureAnatomy.h"
#include "Game/Player/PlayerController.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"
#include "Engine/Core/Paths.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/World/WorldObjects.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

using namespace pred;

// Creatures in a built facility
namespace
{
struct Built
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    NavMesh nav;
    FacilityMap map;

    explicit Built(uint16_t seed)
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        map.Build(seed, scene, meshes, physics, nullptr);
        REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}));
    }
};

// Outside a stairwell's way in, on its floor, or its way out, on the floor above
glm::vec3 OutsideWell(const FacilityLayout& layout, const FacilityLayout::Stairwell& well, bool high)
{
    const int floor = well.floor + (high ? 1 : 0);
    const auto inWell = [&](glm::ivec2 c) { return c.x >= well.min.x && c.x <= well.max.x && c.y >= well.min.y && c.y <= well.max.y; };
    for (const FacilityLayout::Door& door : layout.doors)
    {
        if (door.floor != floor || door.room >= 0)
        {
            continue;
        }
        const glm::ivec2 next = door.cell + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
        if (inWell(door.cell) != inWell(next))
        {
            const glm::ivec2 outside = inWell(door.cell) ? next : door.cell;
            return FacilityMap::ToWorld(floor, glm::vec2(outside) + glm::vec2(0.5f));
        }
    }
    return glm::vec3(0.0f, -100.0f, 0.0f);
}

CreatureTraits Hunter(uint32_t seed)
{
    CreatureTraits traits = CreatureTraits::FromSeed(seed);
    traits.temperament = Temperament::Predator;
    return traits;
}

} // namespace

TEST_CASE("Every door of a facility is offered from either side, looking at any part of it", "[facility][interaction][door]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "items.json"));
    int locked = 0;
    int looks = 0;
    int missed = 0;
    std::ostringstream where;
    for (const uint16_t seed : {uint16_t{3}, uint16_t{11}, uint16_t{42}, uint16_t{77}, uint16_t{120}})
    {
        Built built(seed);
        InteractionSystem interactions;
        WorldObjects world;
        world.AddFacility(built.scene, built.meshes, built.physics, interactions, items, built.map.Placements());
        const std::vector<WorldObjects::Door>& doors = world.Doors();
        for (size_t d = 0; d < doors.size(); ++d)
        {
            const WorldObjects::Door& door = doors[d];
            // Not a cupboard's, which its hiding place works
            if (door.rollUp || door.flat || door.panelOffset.y < 0.8f || interactions.FindByPayload(InteractionKind::Door, static_cast<int>(d)) == nullptr)
            {
                continue;
            }
            locked += door.locked ? 1 : 0;
            const Transform* panel = built.scene.GetTransform(door.entity);
            REQUIRE(panel != nullptr);
            const glm::vec3 across = panel->rotation * glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 out = panel->rotation * glm::vec3(0.0f, 0.0f, 1.0f);
            for (const float side : {-1.0f, 1.0f})
            {
                const glm::vec3 eye{glm::vec3(panel->position.x, door.hinge.y + 1.62f, panel->position.z) + out * (side * 1.25f)};
                if (built.physics.RayCastStatic(eye + glm::vec3(0.0f, 0.1f, 0.0f), {0.0f, -1.0f, 0.0f}, 1.2f).hit ||
                    built.physics.RayCastStatic(panel->position + out * (side * 0.12f), glm::normalize(eye - panel->position), 1.4f).hit)
                {
                    continue; // something stands there, or a wall
                }
                for (const float u : {-0.85f, 0.0f, 0.85f})
                {
                    for (const float v : {-0.8f, 0.0f, 0.9f})
                    {
                        const glm::vec3 at = panel->position + across * (u * door.panelOffset.x) + glm::vec3(0.0f, v * door.panelOffset.y, 0.0f);
                        const InteractionSystem::Focus focus = interactions.UpdateFocus(built.scene, built.physics, eye, glm::normalize(at - eye));
                        ++looks;
                        if (!focus.valid || focus.kind != InteractionKind::Door || focus.payload != static_cast<int>(d))
                        {
                            ++missed;
                            where << "\nseed " << seed << " door " << d << (door.locked ? " locked" : "") << " side " << side << " at " << u << " " << v << " gives " << (focus.valid ? focus.prompt : "nothing");
                        }
                    }
                }
            }
        }
    }
    INFO(where.str());
    CHECK(missed == 0);
    CHECK(locked >= 5);
    CHECK(looks > 500);
}

TEST_CASE("A creature goes up and down a facility's stairs after a noise without getting stuck", "[creature][facility][stairs]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}, uint16_t{12}})
    {
        Built built(seed);
        const FacilityLayout& layout = built.map.Layout();
        for (size_t w = 0; w < layout.stairwells.size(); ++w)
        {
            for (const bool up : {true, false})
            {
                for (const uint32_t creatureSeed : {5u, 8883u, 53535u})
                {
                    const FacilityLayout::Stairwell& well = layout.stairwells[w];
                    if (well.way != FacilityLayout::Stairwell::Way::Flight)
                    {
                        continue; // A ladder's climbed only by what climbs
                    }
                    glm::vec3 from;
                    glm::vec3 to;
                    if (!built.nav.NearestPoint(OutsideWell(layout, well, !up), 1.5f, from) || !built.nav.NearestPoint(OutsideWell(layout, well, up), 1.5f, to))
                    {
                        continue;
                    }
                    INFO("seed " << seed << " well " << w << (up ? " up" : " down") << " creature " << creatureSeed);
                    CreatureTraits traits = Hunter(creatureSeed);
                    // One of them goes about overhead where it can
                    if (creatureSeed == 53535u)
                    {
                        traits.quirks |= 1u << static_cast<unsigned>(Quirk::CeilingDweller);
                    }
                    Creature creature(built.scene, built.meshes, built.physics, &built.nav, traits, from);
                    Noise noise;
                    noise.kind = NoiseKind::Gunshot;
                    noise.position = to;
                    noise.reach = 70.0f;
                    constexpr float dt = 1.0f / 60.0f;
                    float time = 0.0f;
                    bool arrived = false;
                    int throughWalls = 0;
                    std::ostringstream trace;
                    for (int tick = 0; tick < 60 * 35 && !arrived; ++tick)
                    {
                        time += dt;
                        CreatureSenses senses;
                        if (tick == 1)
                        {
                            senses.noises = {noise};
                        }
                        creature.Update(senses, time, dt);
                        const glm::vec3 at = creature.Position();
                        arrived = glm::length(glm::vec2(at.x - to.x, at.z - to.z)) < 3.0f && std::abs(at.y - to.y) < 1.0f;
                        // On a wall or a ceiling, it is in the same room as the floor it is over
                        if (creature.Clinging() == Creature::Cling::Wall || creature.Clinging() == Creature::Cling::Ceiling)
                        {
                            const glm::vec3 floor = creature.Anchor() + glm::vec3(0.0f, 0.3f, 0.0f);
                            const glm::vec3 rise = at - floor;
                            const float reach = glm::length(rise) - 0.15f;
                            if (reach > 0.1f && built.physics.RayCastStatic(floor, rise / glm::length(rise), reach))
                            {
                                ++throughWalls;
                            }
                        }
                        if (tick % 30 == 0)
                        {
                            trace << "\n  " << time << ": " << at.x << "," << at.y << "," << at.z << " " << creature.Brain().CurrentGoal();
                        }
                    }
                    std::vector<glm::vec3> corners;
                    bool reached = false;
                    built.nav.FindPath(from, to, corners, &reached, nullptr, 0);
                    std::ostringstream path;
                    for (const glm::vec3& c : corners)
                    {
                        path << " (" << c.x << "," << c.y << "," << c.z << ")";
                    }
                    INFO("well " << well.min.x << "," << well.min.y << " to " << well.max.x << "," << well.max.y << " alongX " << well.alongX << " rising " << well.rising
                                 << " path reached " << reached << path.str());
                    INFO("from " << from.x << "," << from.y << "," << from.z << " to " << to.x << "," << to.y << "," << to.z << trace.str());
                    CHECK(arrived);
                    CHECK(throughWalls == 0);
                }
            }
        }
    }
}

TEST_CASE("A creature goes after somebody it can see up or down a facility's stairs, and gets to them", "[creature][facility][stairs]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}})
    {
        Built built(seed);
        const FacilityLayout& layout = built.map.Layout();
        for (size_t w = 0; w < layout.stairwells.size(); ++w)
        {
            for (const bool up : {true, false})
            {
                for (const uint32_t creatureSeed : {5u, 53535u})
                {
                    const FacilityLayout::Stairwell& well = layout.stairwells[w];
                    if (well.way != FacilityLayout::Stairwell::Way::Flight)
                    {
                        continue; // A ladder's climbed only by what climbs
                    }
                    glm::vec3 from;
                    glm::vec3 to;
                    if (!built.nav.NearestPoint(OutsideWell(layout, well, !up), 1.5f, from) || !built.nav.NearestPoint(OutsideWell(layout, well, up), 1.5f, to))
                    {
                        continue;
                    }
                    INFO("seed " << seed << " well " << w << (up ? " up" : " down") << " creature " << creatureSeed);
                    CreatureTraits traits = Hunter(creatureSeed);
                    traits.fear = 0.0f;
                    traits.aggression = 1.0f;
                    // Straight at them
                    traits.stealth = 0.0f;
                    if (creatureSeed == 53535u)
                    {
                        traits.quirks |= 1u << static_cast<unsigned>(Quirk::CeilingDweller);
                    }
                    Creature creature(built.scene, built.meshes, built.physics, &built.nav, traits, from);
                    SensedPlayer player;
                    player.id = 1;
                    player.name = "Waiting";
                    player.feet = to;
                    constexpr float dt = 1.0f / 60.0f;
                    float time = 0.0f;
                    float closest = 1.0e9f;
                    std::ostringstream trace;
                    for (int tick = 0; tick < 60 * 25 && closest > 2.2f; ++tick)
                    {
                        time += dt;
                        CreatureSenses senses;
                        senses.players = {player};
                        // Heard first, so it knows where to look
                        if (tick == 1)
                        {
                            Noise noise;
                            noise.kind = NoiseKind::Gunshot;
                            noise.position = to;
                            noise.reach = 70.0f;
                            noise.player = player.id;
                            senses.noises = {noise};
                        }
                        creature.Update(senses, time, dt);
                        const glm::vec3 at = creature.Position();
                        if (std::abs(at.y - to.y) < 1.2f)
                        {
                            closest = std::min(closest, glm::length(glm::vec2(at.x - to.x, at.z - to.z)));
                        }
                        if (tick % 30 == 0)
                        {
                            trace << "\n  " << time << ": " << at.x << "," << at.y << "," << at.z << " " << creature.Brain().CurrentGoal();
                        }
                    }
                    INFO("from " << from.x << "," << from.y << "," << from.z << " to " << to.x << "," << to.y << "," << to.z << trace.str());
                    CHECK(closest <= 2.2f);
                }
            }
        }
    }
}

namespace
{
// The facility's doors, as the game would move them
struct DoorSim
{
    struct State
    {
        WorldObjects::PlacedDoor placed;
        float angle = 0.0f;
        float target = 0.0f;
        int blows = 0;
    };
    std::vector<State> doors;

    explicit DoorSim(const WorldObjects::Placements& placements)
    {
        for (const WorldObjects::PlacedDoor& placed : placements.doors)
        {
            doors.push_back({placed, placed.closedYaw, placed.closedYaw, 0});
        }
    }

    static glm::vec3 Along(float yaw) { return {std::cos(yaw), 0.0f, -std::sin(yaw)}; }

    std::vector<DoorSense> Senses() const
    {
        std::vector<DoorSense> out;
        for (size_t i = 0; i < doors.size(); ++i)
        {
            const State& door = doors[i];
            DoorSense sense;
            sense.index = static_cast<int>(i);
            sense.a = door.placed.hinge;
            sense.b = door.placed.hinge + Along(door.placed.closedYaw) * door.placed.width;
            sense.tip = door.placed.hinge + Along(door.angle) * door.placed.width;
            sense.shut = std::abs(door.angle - door.placed.closedYaw) < 0.35f;
            sense.locked = door.placed.locked && door.blows < 3;
            out.push_back(sense);
        }
        return out;
    }

    void Apply(const CreatureIntent& intent, float dt)
    {
        const auto valid = [&](int i) { return i >= 0 && static_cast<size_t>(i) < doors.size(); };
        if (valid(intent.openDoor) && !(doors[static_cast<size_t>(intent.openDoor)].placed.locked &&
                                        doors[static_cast<size_t>(intent.openDoor)].blows < 3))
        {
            doors[static_cast<size_t>(intent.openDoor)].target = doors[static_cast<size_t>(intent.openDoor)].placed.openYaw;
        }
        if (valid(intent.bashDoor))
        {
            State& door = doors[static_cast<size_t>(intent.bashDoor)];
            if (++door.blows >= 3)
            {
                door.target = door.placed.openYaw;
            }
        }
        if (valid(intent.closeDoor))
        {
            doors[static_cast<size_t>(intent.closeDoor)].target = doors[static_cast<size_t>(intent.closeDoor)].placed.closedYaw;
        }
        for (State& door : doors)
        {
            door.angle += std::clamp(door.target - door.angle, -4.5f * dt, 4.5f * dt);
        }
    }
};

} // namespace

TEST_CASE("One taller than a doorway stoops to get through it, and stands up again after", "[creature][facility][door][duck]")
{
    Built built(1);
    const FacilityLayout& layout = built.map.Layout();
    int through = 0;
    int tall = 0;
    for (const uint32_t creatureSeed : {42u, 19u, 24u, 30u, 60u})
    {
        const CreatureTraits traits = Hunter(creatureSeed);
        INFO("creature " << creatureSeed);
        glm::vec3 from;
        REQUIRE(built.nav.NearestPoint(built.map.Spawn(), 1.5f, from));
        DoorSim doors(built.map.Placements());
        Creature creature(built.scene, built.meshes, built.physics, &built.nav, traits, from);
        CHECK_FALSE(creature.Capabilities().outdoors);
        glm::vec3 to = from;
        for (const FacilityLayout::Room& room : layout.rooms)
        {
            glm::vec3 there;
            if (built.nav.NearestPoint(FacilityMap::ToWorld(room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f), 1.5f, there) && std::abs(there.y - from.y) < 1.0f &&
                glm::distance(from, there) > 8.0f && glm::distance(from, there) < 30.0f)
            {
                to = there;
                break;
            }
        }
        Noise noise;
        noise.kind = NoiseKind::Gunshot;
        noise.position = to;
        noise.reach = 70.0f;
        constexpr float dt = 1.0f / 60.0f;
        float time = 0.0f;
        float worst = 0.0f;
        float lowest = 10.0f;
        float highest = 0.0f;
        int under = 0;
        int deep = 0;
        std::string which;
        for (int tick = 0; tick < 60 * 25; ++tick)
        {
            time += dt;
            CreatureSenses senses;
            senses.doors = doors.Senses();
            if (tick == 1)
            {
                senses.noises = {noise};
            }
            creature.Update(senses, time, dt);
            creature.UpdateVisual(dt);
            doors.Apply(creature.Brain().Intent(), dt);
            float top = 0.0f;
            const std::array<glm::vec3, 3> tops = creature.Tops();
            for (const glm::vec3& part : tops)
            {
                top = std::max(top, part.y - creature.Position().y);
                const glm::vec3 low{part.x, creature.Position().y + 1.0f, part.z};
                const RayHit over = built.physics.RayCastStatic(low, glm::vec3(0.0f, 1.0f, 0.0f), 3.0f);
                if (over && over.distance > 0.3f && over.position.y - creature.Position().y < 2.4f)
                {
                    ++under;
                    worst = std::max(worst, part.y - over.position.y);
                    deep += part.y - over.position.y > 0.08f ? 1 : 0;
                    if (part.y - over.position.y > 0.08f)
                    {
                        which += " part " + std::to_string(&part - tops.data()) + " by " + std::to_string(part.y - over.position.y) + " at " + std::to_string(creature.Speed()) + " m/s tick " + std::to_string(tick) + " y " + std::to_string(over.position.y - creature.Position().y) + ";";
                    }
                }
            }
            lowest = std::min(lowest, tick > 60 ? top : lowest);
            highest = std::max(highest, top);
        }
        INFO("through it:" << which);
        INFO("under " << under << " deep " << deep << " worst " << worst << " lowest " << lowest << " highest " << highest);
        through += under > 0 ? 1 : 0;
        CHECK(deep * 12 <= under);
        CHECK(worst < 0.3f);
        CHECK(lowest < 2.25f);
        tall += highest > 2.25f ? 1 : 0;
    }
    CHECK(through >= 3);
    CHECK(tall >= 3);
}

TEST_CASE("A creature gets through a facility's shut doors to a noise in another room", "[creature][facility][door]")
{
    for (const uint16_t seed : {uint16_t{1}, uint16_t{7}})
    {
        Built built(seed);
        const FacilityLayout& layout = built.map.Layout();
        int tried = 0;
        for (size_t r = 0; r < layout.rooms.size() && tried < 8; ++r)
        {
            const FacilityLayout::Room& room = layout.rooms[r];
            glm::vec3 to;
            if (!built.nav.NearestPoint(FacilityMap::ToWorld(room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f), 1.5f, to))
            {
                continue;
            }
            // From the way in, to a room on the same floor a walk away
            glm::vec3 from;
            REQUIRE(built.nav.NearestPoint(built.map.Spawn(), 1.5f, from));
            if (std::abs(from.y - to.y) > 1.0f || glm::distance(from, to) < 8.0f || glm::distance(from, to) > 30.0f)
            {
                continue;
            }
            ++tried;
            for (const uint32_t creatureSeed : {5u, 53535u, 42u, 63u})
            {
                INFO("seed " << seed << " room " << r << " creature " << creatureSeed);
                DoorSim doors(built.map.Placements());
                Creature creature(built.scene, built.meshes, built.physics, &built.nav, Hunter(creatureSeed), from);
                // Too small to break a locked one
                for (DoorSim::State& door : doors.doors)
                {
                    door.placed.locked = door.placed.locked && creature.Capabilities().mass >= CreatureTraits::kBreaksFrom;
                }
                Noise noise;
                noise.kind = NoiseKind::Gunshot;
                noise.position = to;
                noise.reach = 70.0f;
                constexpr float dt = 1.0f / 60.0f;
                float time = 0.0f;
                bool arrived = false;
                std::ostringstream trace;
                for (int tick = 0; tick < 60 * 60 && !arrived; ++tick)
                {
                    time += dt;
                    CreatureSenses senses;
                    senses.doors = doors.Senses();
                    if (tick == 1)
                    {
                        senses.noises = {noise};
                    }
                    creature.Update(senses, time, dt);
                    doors.Apply(creature.Brain().Intent(), dt);
                    const glm::vec3 at = creature.Position();
                    // Near: a sound is placed by ear
                    arrived = glm::length(glm::vec2(at.x - to.x, at.z - to.z)) < 4.5f && std::abs(at.y - to.y) < 1.0f;
                    if (tick % 60 == 0)
                    {
                        trace << "\n  " << time << ": " << at.x << "," << at.y << "," << at.z << " " << creature.Brain().CurrentGoal();
                    }
                }
                INFO("from " << from.x << "," << from.z << " to " << to.x << "," << to.z << trace.str() << "\n mind:" << [&] {
                    std::string mind;
                    for (const CreatureBrain::TimelineEntry& entry : creature.Brain().Timeline())
                    {
                        mind += "\n  " + std::to_string(entry.time).substr(0, 5) + "  " + entry.what;
                    }
                    return mind;
                }());
                CHECK(arrived);
            }
        }
        CHECK(tried > 0);
    }
}

namespace
{
// The first facility, from seed 1 on, with a ladder in it (FacilityLayout::Stairwell::Way::Ladder)
uint16_t SeedWithLadder()
{
    for (uint16_t seed = 1; seed < 200; ++seed)
    {
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        if (std::any_of(layout.stairwells.begin(), layout.stairwells.end(),
                        [](const FacilityLayout::Stairwell& well) { return well.way == FacilityLayout::Stairwell::Way::Ladder; }))
        {
            return seed;
        }
    }
    return 0;
}

} // namespace

TEST_CASE("A facility's ladder goes up through a hatch: climbed, stepped off at the top, and gone back down", "[player][ladder][facility]")
{
    const uint16_t seed = SeedWithLadder();
    REQUIRE(seed != 0);
    INFO("seed " << seed);
    Built built(seed);
    const FacilityLayout& layout = built.map.Layout();
    const std::vector<Ladder>& ladders = built.map.Ladders();
    const size_t wells = static_cast<size_t>(std::count_if(layout.stairwells.begin(), layout.stairwells.end(), [](const FacilityLayout::Stairwell& well)
                                                           { return well.way == FacilityLayout::Stairwell::Way::Ladder; }));
    REQUIRE(ladders.size() == wells);
    for (size_t l = 0; l < ladders.size(); ++l)
    {
        INFO("ladder " << l);
        const Ladder& ladder = ladders[l];
        const glm::vec3 top = ladder.foot + glm::vec3(0.0f, ladder.height, 0.0f);
        CHECK_FALSE(built.physics.RayCastStatic(top + ladder.out * 0.4f + glm::vec3(0.0f, 0.5f, 0.0f), {0.0f, -1.0f, 0.0f}, ladder.height + 0.3f));
        CHECK(built.physics.RayCastStatic(top + ladder.out * ladder.topOut + glm::vec3(0.0f, 0.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 0.6f));

        PlayerController player;
        PlayerConfig config;
        built.physics.OptimizeBroadPhase();
        REQUIRE(player.Init(built.physics, config, ladder.foot + ladder.out * 1.2f + glm::vec3(0.0f, 0.05f, 0.0f)));
        player.SetLadders(&ladders);
        constexpr float dt = 1.0f / 60.0f;
        const auto simulate = [&](const PlayerInput& input, int ticks)
        {
            for (int i = 0; i < ticks; ++i)
            {
                player.Step(input, dt);
                built.physics.Step(dt);
            }
        };
        simulate(PlayerInput{}, 30);
        // Facing the wall it is on, pushing forward
        PlayerInput up;
        up.move = {0.0f, 1.0f};
        up.yaw = std::atan2(-ladder.out.x, ladder.out.z); // facing -out
        simulate(up, 30);
        REQUIRE(player.State().climbing);
        simulate(up, 200);
        CHECK_FALSE(player.State().climbing);
        simulate(PlayerInput{}, 40);
        CHECK(player.State().grounded);
        CHECK(std::abs(player.State().position.y - top.y) < 0.15f);
        // Backing to the hatch, facing away from it
        PlayerInput down = up;
        down.move = {0.0f, -1.0f};
        down.yaw = up.yaw + glm::pi<float>();
        simulate(down, 260);
        CHECK_FALSE(player.State().climbing);
        CHECK(player.State().position.y < ladder.foot.y + 0.2f);
        player.Shutdown();
    }
}

TEST_CASE("Up the ladder of a hall's walkway, somebody walks on along it", "[player][ladder][facility]")
{
    int walked = 0;
    for (uint16_t seed = 1; seed < 200 && walked < 3; ++seed)
    {
        const FacilityLayout layout = FacilityLayout::Generate(seed);
        const auto wells = static_cast<size_t>(std::count_if(layout.stairwells.begin(), layout.stairwells.end(), [](const FacilityLayout::Stairwell& well)
                                                             { return well.way == FacilityLayout::Stairwell::Way::Ladder; }));
        if (wells > 0 || layout.HasMoonPool() || std::none_of(layout.rooms.begin(), layout.rooms.end(), [](const FacilityLayout::Room& room) { return room.tall; }))
        {
            continue;
        }
        Built built(seed);
        for (const Ladder& ladder : built.map.Ladders())
        {
            INFO("seed " << seed);
            const glm::vec3 top = ladder.foot + glm::vec3(0.0f, ladder.height, 0.0f);
            const auto decked = [&](const glm::vec3& at) { return static_cast<bool>(built.physics.RayCastStatic(at + glm::vec3(0.0f, 0.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 0.6f)); };
            glm::vec3 along{ladder.out.z, 0.0f, -ladder.out.x};
            along = built.physics.RayCastStatic(top + ladder.out * 0.6f + glm::vec3(0.0f, 1.5f, 0.0f), along, 2.0f) ? -along : along;
            REQUIRE(decked(top + ladder.out * 0.6f + along * 5.0f));
            PlayerController player;
            built.physics.OptimizeBroadPhase();
            REQUIRE(player.Init(built.physics, PlayerConfig{}, top + ladder.out * ladder.topOut + glm::vec3(0.0f, 0.05f, 0.0f)));
            constexpr float dt = 1.0f / 60.0f;
            for (const glm::vec3& to : {top + ladder.out * 1.62f + along * 1.2f, top + ladder.out * 0.6f + along * 1.35f, top + ladder.out * 0.6f + along * 5.0f})
            {
                for (int i = 0; i < 240 && glm::distance(glm::vec2(to.x, to.z), glm::vec2(player.State().position.x, player.State().position.z)) > 0.12f; ++i)
                {
                    const glm::vec3 way = to - player.State().position;
                    PlayerInput input;
                    input.move = {0.0f, 1.0f};
                    input.yaw = std::atan2(way.x, -way.z);
                    player.Step(input, dt);
                    built.physics.Step(dt);
                }
                CHECK(glm::distance(to, player.State().position) < 0.3f);
            }
            ++walked;
            player.Shutdown();
        }
    }
    CHECK(walked > 0);
}

TEST_CASE("A creature that climbs goes up and down a facility's ladder after a noise", "[creature][facility][ladder]")
{
    const uint16_t seed = SeedWithLadder();
    REQUIRE(seed != 0);
    Built built(seed);
    const std::vector<Ladder>& ladders = built.map.Ladders();
    REQUIRE_FALSE(ladders.empty());
    // The mesh again, with the ladders in it
    std::vector<NavMesh::Link> links;
    for (const Ladder& ladder : ladders)
    {
        links.push_back({ladder.foot + ladder.out * 0.6f, ladder.foot + ladder.out * (ladder.topOut + 0.05f) + glm::vec3(0.0f, ladder.height, 0.0f)});
    }
    REQUIRE(built.nav.Build(built.physics.StaticTriangles(), NavSettings{}, nullptr, links));
    const Ladder& ladder = ladders.front();
    // Its foot and its top, a little way out into the cell on each floor
    glm::vec3 low;
    glm::vec3 high;
    REQUIRE(built.nav.NearestPoint(ladder.foot + ladder.out * 1.9f, 1.0f, low));
    REQUIRE(built.nav.NearestPoint(ladder.foot + ladder.out * 2.2f + glm::vec3(0.0f, ladder.height, 0.0f), 1.0f, high));
    // A climber, no bigger than somebody
    CreatureTraits traits;
    bool found = false;
    for (uint32_t creatureSeed = 1; creatureSeed < 400 && !found; ++creatureSeed)
    {
        traits = Hunter(creatureSeed);
        Creature trial(built.scene, built.meshes, built.physics, &built.nav, traits, low);
        found = trial.Capabilities().climbs && trial.Capabilities().size != SizeClass::Large;
    }
    REQUIRE(found);
    // Only the ladder
    std::vector<glm::vec3> corners;
    std::vector<uint8_t> jumps;
    bool reached = false;
    REQUIRE(built.nav.FindPath(low, high, corners, &reached, &jumps, NavMesh::kAllJumps | NavMesh::kLadder));
    CHECK(reached);
    CHECK(std::find(jumps.begin(), jumps.end(), uint8_t{2}) != jumps.end());
    for (const bool up : {true, false})
    {
        INFO((up ? "up" : "down"));
        const glm::vec3 from = up ? low : high;
        const glm::vec3 to = up ? high : low;
        Creature creature(built.scene, built.meshes, built.physics, &built.nav, traits, from);
        Noise noise;
        noise.kind = NoiseKind::Gunshot;
        noise.position = to;
        noise.reach = 70.0f;
        constexpr float dt = 1.0f / 60.0f;
        float time = 0.0f;
        bool arrived = false;
        bool onLadder = false; // seen halfway up it, at it
        const glm::vec3 hang = ladder.foot + ladder.out * 0.6f;
        for (int tick = 0; tick < 60 * 25 && !arrived; ++tick)
        {
            time += dt;
            CreatureSenses senses;
            if (tick == 1)
            {
                senses.noises = {noise};
            }
            creature.Update(senses, time, dt);
            const glm::vec3 at = creature.Position();
            arrived = glm::length(glm::vec2(at.x - to.x, at.z - to.z)) < 3.0f && std::abs(at.y - to.y) < 1.0f;
            onLadder = onLadder || (std::abs(at.y - (ladder.foot.y + ladder.height * 0.5f)) < 1.0f && glm::length(glm::vec2(at.x - hang.x, at.z - hang.z)) < 0.5f);
        }
        CHECK(arrived);
        CHECK(onLadder);
    }
}

TEST_CASE("One whose body fits the vents goes about by them and lies up in them, with nobody about", "[creature][facility][vents]")
{
    Built built(7);
    REQUIRE_FALSE(built.nav.CrawlMouths().empty());
    // A vent-sized body, from seeds
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 400 && seed == 0; ++candidate)
    {
        if (CreatureCapabilities::From(CreatureAnatomy::FromSeed(candidate)).fitsVents)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    CreatureTraits traits = Hunter(seed);
    glm::vec3 start;
    REQUIRE(built.nav.NearestPoint(built.nav.CrawlMouths().front() + glm::vec3(3.0f, 0.0f, 0.0f), 4.0f, start));
    Creature creature(built.scene, built.meshes, built.physics, &built.nav, traits, start);
    constexpr float dt = 1.0f / 30.0f;
    float time = 0.0f;
    float inVents = 0.0f;
    for (int tick = 0; tick < 30 * 600 && inVents < 4.0f; ++tick)
    {
        time += dt;
        CreatureSenses senses;
        creature.Update(senses, time, dt);
        if (built.nav.InCrawlspace(creature.Position()))
        {
            inVents += dt;
        }
    }
    INFO("seed " << seed << "; its mind: " << creature.Brain().CurrentGoal());
    CHECK(inVents >= 4.0f);
}
