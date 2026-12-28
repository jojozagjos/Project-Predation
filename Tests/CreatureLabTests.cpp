#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/Creature.h"
#include "Game/World/LabMap.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <memory>
#include <string>

using namespace pred;

// Creatures in the creature lab
namespace
{
// A hunter from this seed, whatever temperament the seed itself would give it
CreatureTraits Hunter(uint32_t seed)
{
    CreatureTraits traits = CreatureTraits::FromSeed(seed);
    traits.temperament = Temperament::Predator;
    return traits;
}

struct Lab
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    NavMesh nav;

    Lab()
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        BuildLabMap(scene, meshes, &physics);
        REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}));
    }

    glm::vec3 At(float lx, float lz) const
    {
        glm::vec3 out;
        REQUIRE(nav.NearestPoint({LabSpec::kX + lx, 0.0f, LabSpec::kZ + lz}, 1.5f, out));
        return out;
    }

    bool ReachesBlock(const glm::vec3& from, size_t block, uint16_t jumps) const
    {
        const glm::vec3 top{LabSpec::kBlockRowX + LabSpec::kBlockSpacing * static_cast<float>(block),
                            LabSpec::kBlockHeights[block], LabSpec::kBlockRowZ};
        std::vector<glm::vec3> corners;
        bool reached = false;
        nav.FindPath(from, top, corners, &reached, nullptr, jumps);
        return reached && !corners.empty() && std::abs(corners.back().y - top.y) < 0.3f;
    }
};

float Horizontal2(const glm::vec3& a, const glm::vec3& b)
{
    return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
}

std::string MindOf(const Creature& creature)
{
    std::string mind;
    for (const CreatureBrain::TimelineEntry& entry : creature.Brain().Timeline())
    {
        mind += "\n  " + std::to_string(entry.time).substr(0, 5) + "  " + entry.what;
    }
    return mind;
}

} // namespace

TEST_CASE("In the lab, what can jump onto what is decided by how high it jumps", "[creature][lab][navigation]")
{
    Lab lab;
    CHECK(lab.nav.JumpCount() > 20);
    const glm::vec3 yard = lab.At(-19.0f, 17.0f);

    // Walking alone reaches none of the blocks
    CHECK_FALSE(lab.ReachesBlock(yard, 1, 0));
    CHECK(lab.ReachesBlock(yard, 1, NavMesh::kJumpLow));      // a metre
    CHECK_FALSE(lab.ReachesBlock(yard, 3, NavMesh::kJumpLow)); // two metres is too high for a low jump
    CHECK(lab.ReachesBlock(yard, 3, NavMesh::kJumpLow | NavMesh::kJumpMid | NavMesh::kJumpHigh));
    // Three and a half metres is beyond anything
    CHECK_FALSE(lab.ReachesBlock(yard, 5, NavMesh::kAllJumps));

    // The watchtower is up a stair too narrow for anything but a person
    glm::vec3 towerTop;
    REQUIRE(lab.nav.NearestPoint({LabSpec::kX - 16.0f, 3.4f, LabSpec::kZ + 5.0f}, 1.0f, towerTop));
    std::vector<glm::vec3> corners;
    bool reached = true;
    lab.nav.FindPath(yard, towerTop, corners, &reached, nullptr, NavMesh::kAllJumps);
    CHECK_FALSE(reached);
}

TEST_CASE("A creature jumps up onto a block to get at somebody standing on it", "[creature][lab][jump]")
{
    Lab lab;
    // A crawler that jumps high enough for the two-metre block
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 400 && seed == 0; ++candidate)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(candidate);
        const CreatureCapabilities caps = CreatureCapabilities::From(anatomy);
        const CreatureTraits traits = Hunter(candidate);
        if (caps.jump >= 2.6f && anatomy.eyes > 0 && traits.aggression > 0.6f && traits.fear < 0.5f)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    const glm::vec3 blockTop{LabSpec::kBlockRowX + LabSpec::kBlockSpacing * 3.0f, LabSpec::kBlockHeights[3], LabSpec::kBlockRowZ};
    const glm::vec3 start = lab.At(-17.2f, 20.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), start);
    SensedPlayer player;
    player.id = 1;
    player.name = "Up There";
    player.feet = blockTop;

    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    bool jumped = false;
    float highest = start.y;
    for (int tick = 0; tick < 60 * 12; ++tick)
    {
        time += dt;
        CreatureSenses senses;
        senses.players = {player};
        creature.Update(senses, time, dt);
        creature.UpdateVisual(dt);
        lab.physics.Step(dt);
        jumped = jumped || creature.Airborne() > 0.0f;
        highest = std::max(highest, creature.Position().y);
    }
    INFO("seed " << seed << ", got as high as " << highest << "; its mind:" << MindOf(creature));
    CHECK(jumped);
    CHECK(highest > LabSpec::kBlockHeights[3] - 0.3f);
}

TEST_CASE("A creature opens a shut door in its way, and breaks down a locked one", "[creature][lab][door]")
{
    Lab lab;
    // The corridor's own door, across the way in from the south, shut
    const float doorX = LabSpec::kCorridorDoorX;
    const float doorZ = LabSpec::kCorridorSouth + 0.15f;
    DoorSense door;
    door.index = 3;
    door.a = {doorX - 0.55f, 0.0f, doorZ};
    door.b = {doorX + 0.55f, 0.0f, doorZ};
    door.shut = true;

    for (const bool locked : {false, true})
    {
        INFO((locked ? "locked" : "not locked"));
        door.locked = locked;
        const glm::vec3 outside = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX, LabSpec::kCorridorSouth - LabSpec::kZ + 2.5f);
        Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(5), outside);
        // Somebody heard inside
        Noise noise;
        noise.kind = NoiseKind::Gunshot;
        noise.position = {doorX, 0.0f, LabSpec::kCorridorSouth - 6.0f};
        noise.reach = 70.0f;
        constexpr float dt = 1.0f / 60.0f;
        float time = 0.0f;
        bool opened = false;
        int blows = 0;
        for (int tick = 0; tick < 60 * 10 && !opened && blows < 2; ++tick)
        {
            time += dt;
            CreatureSenses senses;
            senses.doors = {door};
            if (tick == 1)
            {
                senses.noises = {noise};
            }
            creature.Update(senses, time, dt);
            creature.UpdateVisual(dt);
            opened = opened || creature.Brain().Intent().openDoor == door.index;
            blows += creature.Brain().Intent().bashDoor == door.index ? 1 : 0;
            // It never walks through the shut door
            CHECK(creature.Position().z > doorZ - 0.2f);
            CHECK(creature.Eye().z > doorZ + 0.05f);
        }
        INFO("its mind:" << MindOf(creature));
        if (locked)
        {
            CHECK_FALSE(opened);
            CHECK(blows >= 2);
        }
        else
        {
            CHECK(opened);
        }
    }
}

TEST_CASE("What a creature can do goes by its size: a small one breaks no doors, a heavy one hangs from no ceiling", "[creature][lab][door]")
{
    Lab lab;
    DoorSense door;
    door.index = 3;
    const float doorX = LabSpec::kCorridorDoorX;
    const float doorZ = LabSpec::kCorridorSouth + 0.15f;
    door.a = {doorX - 0.55f, 0.0f, doorZ};
    door.b = {doorX + 0.55f, 0.0f, doorZ};
    door.shut = true;
    door.locked = true;
    const glm::vec3 outside = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX, LabSpec::kCorridorSouth - LabSpec::kZ + 2.5f);
    int small = 0;
    for (uint32_t base = 1; base < 60 && small < 3; ++base)
    {
        const uint32_t seed = CreatureSeed::Chosen(base * 2654435761u, ColourFamily::Count, CreatureSize::Tiny, BodyPlan::Count);
        if (CreatureCapabilities::From(CreatureAnatomy::FromSeed(seed)).mass >= CreatureTraits::kBreaksFrom)
        {
            continue;
        }
        ++small;
        Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), outside);
        Noise noise;
        noise.kind = NoiseKind::Gunshot;
        noise.position = {doorX, 0.0f, LabSpec::kCorridorSouth - 6.0f};
        noise.reach = 70.0f;
        constexpr float dt = 1.0f / 60.0f;
        float time = 0.0f;
        int blows = 0;
        for (int tick = 0; tick < 60 * 12; ++tick)
        {
            time += dt;
            CreatureSenses senses;
            senses.doors = {door};
            if (tick % 120 == 1)
            {
                senses.noises = {noise};
            }
            creature.Update(senses, time, dt);
            blows += creature.Brain().Intent().bashDoor >= 0 ? 1 : 0;
        }
        INFO("seed " << seed << ", its mind:" << MindOf(creature));
        CHECK(blows == 0);
        CHECK(creature.Position().z > doorZ - 0.2f);
    }
    CHECK(small == 3);
    for (uint32_t base = 1; base < 400; ++base)
    {
        const CreatureCapabilities caps = CreatureCapabilities::From(CreatureAnatomy::FromSeed(CreatureSeed::Chosen(base * 2654435761u, ColourFamily::Count, CreatureSize::Big, BodyPlan::Count)));
        if (caps.mass > 260.0f)
        {
            CHECK_FALSE(caps.climbs);
        }
    }
}

TEST_CASE("Holding somebody, a creature takes them off away from the others and mauls them there, never letting go", "[creature][lab][grab]")
{
    Lab lab;
    int mauling = 0;
    for (int attempt = 0; attempt < 6; ++attempt)
    {
        // A different creature each time
        const glm::vec3 start = lab.At(0.0f, -4.0f + static_cast<float>(attempt) * 0.2f);
        Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(13 + attempt * 7), start);
        SensedPlayer victim;
        victim.id = 2;
        victim.name = "Caught";
        constexpr float dt = 1.0f / 60.0f;
        float time = 0.0f;
        creature.Brain().OnGrabbed(victim.id, time);
        REQUIRE(creature.Brain().Current() == Behavior::Drag);

        bool mauled = false;
        float mauledFor = 0.0f;
        for (int tick = 0; tick < 60 * 30 && mauledFor < 3.0f; ++tick)
        {
            time += dt;
            // Carried along in front of it, as the game carries them
            victim.feet = creature.Position() + creature.Forward() * 1.2f;
            CreatureSenses senses;
            senses.players = {victim};
            creature.Update(senses, time, dt);
            // It keeps hold of them throughout
            CHECK(creature.Brain().Intent().holding == victim.id);
            CHECK(creature.Brain().Intent().strikeTarget != victim.id);
            if (creature.Brain().Mauling())
            {
                mauled = true;
                mauledFor += dt;
            }
        }
        INFO("attempt " << attempt << "; its mind:" << MindOf(creature));
        CHECK(mauled);
        CHECK(creature.Brain().Holding() == victim.id);
        // Taken somewhere away from where it caught them
        CHECK(glm::distance(creature.Position(), start) > 1.5f);
        mauling += mauled ? 1 : 0;
    }
    CHECK(mauling == 6);
}

TEST_CASE("Shot enough while it holds somebody, a creature lets go", "[creature][grab]")
{
    Lab lab;
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(13), lab.At(0.0f, 0.0f));
    creature.Brain().OnGrabbed(2, 0.0f);
    REQUIRE(creature.Brain().Holding() == 2);
    // A few rounds is not enough
    creature.TakeDamage(creature.MaxHealth() * 0.02f, 1, creature.Position() + glm::vec3(0.0f, 1.0f, 5.0f), 0.1f);
    CHECK(creature.Brain().Holding() == 2);
    creature.TakeDamage(creature.MaxHealth() * 0.06f, 1, creature.Position() + glm::vec3(0.0f, 1.0f, 5.0f), 0.2f);
    CHECK(creature.Brain().Holding() < 0);
    CHECK(creature.Brain().Current() != Behavior::Drag);
}

TEST_CASE("A crawlspace is in the mesh, marked, and only a body that fits is routed along it", "[creature][lab][navigation][crawl]")
{
    Lab lab;
    // The crawlspace runs north to south down the middle of the lab
    const glm::vec3 inside{LabSpec::kX, 0.0f, LabSpec::kZ + 11.0f};
    const glm::vec3 onRoof{LabSpec::kX, 1.9f, LabSpec::kZ + 11.0f};
    CHECK(lab.nav.InCrawlspace(inside));
    CHECK_FALSE(lab.nav.InCrawlspace(onRoof));
    CHECK_FALSE(lab.nav.InCrawlspace(lab.At(6.0f, 11.0f)));

    // Its two ends are openings onto standing floor
    int ends = 0;
    for (const glm::vec3& mouth : lab.nav.CrawlMouths())
    {
        if (std::abs(mouth.x - LabSpec::kX) < 1.5f &&
            (std::abs(mouth.z - (LabSpec::kZ + 6.0f)) < 1.2f || std::abs(mouth.z - (LabSpec::kZ + 16.0f)) < 1.2f))
        {
            ++ends;
        }
    }
    INFO(lab.nav.CrawlMouths().size() << " openings in all");
    CHECK(ends >= 2);

    // Something that cannot crawl gets no nearer than the mouth
    const glm::vec3 outside = lab.At(0.0f, 2.0f);
    std::vector<glm::vec3> route;
    bool reached = true;
    lab.nav.FindPath(outside, inside, route, &reached, nullptr, NavMesh::kAllJumps);
    CHECK_FALSE(reached);
    // Something that can goes all the way in
    lab.nav.FindPath(outside, inside, route, &reached, nullptr, NavMesh::kAllJumps | NavMesh::kCrawl);
    CHECK(reached);
    REQUIRE_FALSE(route.empty());
    CHECK(glm::distance(route.back(), inside) < 0.6f);
    // Moving along the floor in there works for it
    glm::vec3 moved;
    glm::vec3 crawlStart;
    REQUIRE(lab.nav.NearestPoint(inside, 1.0f, crawlStart, NavMesh::kCrawl));
    CHECK(lab.nav.MoveAlongSurface(crawlStart, crawlStart + glm::vec3(0.0f, 0.0f, 0.5f), moved, NavMesh::kCrawl));
}

namespace
{
// Somebody lying in the middle of the crawlspace, and a creature from the seed that `fits` picks
struct CrawlChase
{
    uint32_t seed = 0;
    glm::vec3 end{0.0f};
    bool onRoof = false;
    Behavior doing = Behavior::Roam;
    std::string mind;
};

CrawlChase ChaseIntoCrawlspace(bool fits)
{
    Lab lab;
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 600 && seed == 0; ++candidate)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(candidate);
        const CreatureCapabilities caps = CreatureCapabilities::From(anatomy);
        const CreatureTraits traits = Hunter(candidate);
        if (caps.fitsVents == fits && anatomy.eyes > 0 && traits.aggression > 0.55f && traits.fear < 0.5f)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    // South of it, facing north up the tunnel at them
    const glm::vec3 start = lab.At(-3.0f, 21.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), start);
    SensedPlayer player;
    player.id = 1;
    player.name = "Crawling";
    player.feet = {LabSpec::kX, 0.0f, LabSpec::kZ + 11.0f};
    player.height = 0.45f;

    CrawlChase result;
    result.seed = seed;
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    for (int tick = 0; tick < 60 * 20; ++tick)
    {
        time += dt;
        CreatureSenses senses;
        senses.players = {player};
        creature.Update(senses, time, dt);
        creature.UpdateVisual(dt);
        const glm::vec3 at = creature.Position();
        const bool overTunnel = std::abs(at.x - LabSpec::kX) < 1.5f && at.z > LabSpec::kZ + 6.2f && at.z < LabSpec::kZ + 15.8f;
        result.onRoof = result.onRoof || (overTunnel && at.y > 1.0f);
    }
    result.end = creature.Position();
    result.doing = creature.Brain().Current();
    result.mind = MindOf(creature);
    return result;
}

} // namespace

TEST_CASE("Something too big for the crawlspace waits at its mouth rather than climbing on top of it",
          "[creature][lab][crawl]")
{
    const CrawlChase chase = ChaseIntoCrawlspace(false);
    INFO("seed " << chase.seed << " ended at " << chase.end.x << ", " << chase.end.y << ", " << chase.end.z << chase.mind);
    CHECK_FALSE(chase.onRoof);
    CHECK(chase.doing == Behavior::Ambush);
    // Beside one of the two ends
    const float north = glm::length(glm::vec2(chase.end.x - LabSpec::kX, chase.end.z - (LabSpec::kZ + 6.0f)));
    const float south = glm::length(glm::vec2(chase.end.x - LabSpec::kX, chase.end.z - (LabSpec::kZ + 16.0f)));
    CHECK(std::min(north, south) < 3.5f);
}

TEST_CASE("Something small enough crawls into the crawlspace after them", "[creature][lab][crawl]")
{
    const CrawlChase chase = ChaseIntoCrawlspace(true);
    INFO("seed " << chase.seed << " ended at " << chase.end.x << ", " << chase.end.y << ", " << chase.end.z << chase.mind);
    CHECK_FALSE(chase.onRoof);
    const float gap = glm::length(glm::vec2(chase.end.x - LabSpec::kX, chase.end.z - (LabSpec::kZ + 11.0f)));
    CHECK(gap < 3.0f);
}

TEST_CASE("A patient creature that loses somebody through a door waits beside it, on the far side from them",
          "[creature][lab][ambush]")
{
    Lab lab;
    const float doorX = LabSpec::kCorridorDoorX;
    const float doorZ = LabSpec::kCorridorSouth + 0.15f;
    DoorSense door;
    door.index = 3;
    door.a = {doorX - 0.55f, 0.0f, doorZ};
    door.b = {doorX + 0.55f, 0.0f, doorZ};
    door.shut = false;

    CreatureTraits traits = Hunter(5);
    traits.stealth = 0.9f;
    traits.patience = 0.9f;
    traits.aggression = 0.5f;
    traits.fear = 0.2f;
    const glm::vec3 outside = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX - 1.0f, LabSpec::kCorridorSouth - LabSpec::kZ + 12.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, traits, outside);

    SensedPlayer player;
    player.id = 1;
    player.name = "Through The Door";
    player.feet = {doorX, 0.0f, doorZ - 2.0f}; // just inside, seen through the doorway
    player.forward = {0.0f, 0.0f, 1.0f};        // backing in, watching the way it would come
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    int tick = 0;
    const auto clear = [&](const glm::vec3& from, const glm::vec3& to)
    {
        if (tick >= 90 && glm::distance(glm::vec2(to.x, to.z), glm::vec2(player.feet.x, player.feet.z)) < 0.6f)
        {
            return false;
        }
        const glm::vec3 along = to - from;
        const float length = glm::length(along);
        return length < 0.4f || !lab.physics.RayCastStatic(from, along / length, length - 0.3f);
    };
    bool waited = false;
    for (tick = 0; tick < 60 * 20; ++tick)
    {
        time += dt;
        // Seen through the doorway for a second and a half, then gone further in
        if (tick == 90)
        {
            player.feet = {doorX, 0.0f, LabSpec::kCorridorSouth - 6.0f};
        }
        CreatureSenses senses;
        senses.players = {player};
        senses.doors = {door};
        senses.clearLine = clear;
        creature.Update(senses, time, dt);
        creature.UpdateVisual(dt);
        const CreatureBrain::AmbushPlan& plan = creature.Brain().Ambush();
        if (creature.Brain().Current() == Behavior::Ambush && plan.valid && plan.kind == CreatureBrain::AmbushKind::Door &&
            Horizontal2(creature.Position(), plan.point) < 0.8f)
        {
            waited = true;
            // Beside the doorway, on its own side of it
            CHECK(plan.point.z > doorZ + 0.3f);
            CHECK(std::abs(plan.point.x - doorX) > 0.7f);
        }
    }
    std::string options;
    for (const CreatureBrain::Option& option : creature.Brain().Options())
    {
        options += "\n  " + option.label + " " + std::to_string(option.score);
    }
    INFO("it ended at " << creature.Position().x << ", " << creature.Position().z << "; the door is at " << doorX
                        << ", " << doorZ);
    INFO("options at the end:" << options << "\n ambush plan " << creature.Brain().Ambush().valid << " at "
                               << creature.Brain().Ambush().point.x << ", " << creature.Brain().Ambush().point.z);
    INFO("its mind:" << MindOf(creature));
    CHECK(waited);
}

TEST_CASE("A creature that climbs goes up a pillar onto the ceiling, upside down, and climbs back down",
          "[creature][lab][climb]")
{
    Lab lab;
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 600 && seed == 0; ++candidate)
    {
        if (CreatureCapabilities::From(CreatureAnatomy::FromSeed(candidate)).climbs)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    // Among the pillars, under the pillar forest's roof
    const glm::vec3 start = lab.At(19.5f, -6.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), start);
    creature.SetClimbOverride(1);
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    bool wentUpAWall = false;
    bool hung = false;
    for (int tick = 0; tick < 60 * 6 && !hung; ++tick)
    {
        time += dt;
        creature.Update(CreatureSenses{}, time, dt);
        creature.UpdateVisual(dt);
        wentUpAWall = wentUpAWall || creature.Clinging() == Creature::Cling::Wall;
        // Settled on the ceiling
        const glm::vec3 up = creature.Orientation() * glm::vec3(0.0f, 1.0f, 0.0f);
        hung = creature.Clinging() == Creature::Cling::Ceiling && creature.Position().y > start.y + 4.0f && up.y < -0.9f &&
               std::abs(creature.Anchor().y - start.y) < 0.3f && creature.Eye().y > start.y + 2.5f;
    }
    INFO("seed " << seed << ", at " << creature.Position().x << ", " << creature.Position().y << ", " << creature.Position().z);
    CHECK(wentUpAWall);
    REQUIRE(hung);

    // Down again
    creature.SetClimbOverride(0);
    bool climbedDown = false;
    for (int tick = 0; tick < 60 * 6; ++tick)
    {
        time += dt;
        creature.Update(CreatureSenses{}, time, dt);
        creature.UpdateVisual(dt);
        climbedDown = climbedDown || creature.Clinging() == Creature::Cling::Wall;
    }
    CHECK(climbedDown);
    CHECK(creature.Clinging() == Creature::Cling::Floor);
    CHECK(std::abs(creature.Position().y - start.y) < 0.3f);
    const glm::vec3 upright = creature.Orientation() * glm::vec3(0.0f, 1.0f, 0.0f);
    CHECK(upright.y > 0.9f);
}

TEST_CASE("Beside a doorway, on the far side from somebody in the room, is where it would wait", "[creature][lab][ambush]")
{
    Lab lab;
    const float doorX = LabSpec::kCorridorDoorX;
    const float doorZ = LabSpec::kCorridorSouth + 0.15f;
    DoorSense door;
    door.index = 3;
    door.a = {doorX - 0.55f, 0.0f, doorZ};
    door.b = {doorX + 0.55f, 0.0f, doorZ};
    const glm::vec3 outside = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX - 1.0f, LabSpec::kCorridorSouth - LabSpec::kZ + 12.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(5), outside);
    CreatureSenses senses;
    senses.position = outside;
    senses.nav = &lab.nav;
    senses.doors = {door};
    senses.clearLine = [&](const glm::vec3& from, const glm::vec3& to)
    {
        const glm::vec3 along = to - from;
        const float length = glm::length(along);
        return length < 0.4f || !lab.physics.RayCastStatic(from, along / length, length - 0.3f);
    };
    // Somebody two metres into the corridor
    const glm::vec3 them{doorX, 0.0f, doorZ - 2.0f};
    CreatureBrain::AmbushPlan plan;
    REQUIRE(creature.Brain().PlanDoorAmbushNear(senses, them, plan));
    INFO("waits at " << plan.point.x << ", " << plan.point.z);
    CHECK(plan.point.z > doorZ + 0.3f);
    CHECK(std::abs(plan.point.x - doorX) > 0.7f);
    CHECK(glm::distance(plan.watch, (door.a + door.b) * 0.5f) < 0.1f);

    // From inside with them, it would have to go out past them
    senses.position = glm::vec3(doorX, 0.0f, doorZ - 4.0f);
    const glm::vec3 nearDoor{doorX, 0.0f, doorZ - 1.0f};
    CreatureBrain::AmbushPlan inside;
    CHECK_FALSE(creature.Brain().PlanDoorAmbushNear(senses, nearDoor, inside));
}

TEST_CASE("Something small enough that loses somebody at a crawlspace goes down it after them", "[creature][lab][crawl]")
{
    Lab lab;
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 600 && seed == 0; ++candidate)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(candidate);
        const CreatureTraits traits = Hunter(candidate);
        if (CreatureCapabilities::From(anatomy).fitsVents && anatomy.eyes > 0 && traits.aggression > 0.55f &&
            traits.fear < 0.5f && traits.persistence > 14.0f)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), lab.At(-2.0f, 0.0f));
    // They are seen at the north mouth, then crawl in out of its sight
    const glm::vec3 mouth{LabSpec::kX, 0.0f, LabSpec::kZ + 5.2f};
    const glm::vec3 hideout{LabSpec::kX, 0.0f, LabSpec::kZ + 12.0f};
    SensedPlayer player;
    player.id = 1;
    player.name = "Crawling";
    player.forward = {0.0f, 0.0f, 1.0f};
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    float closest = 1.0e9f;
    for (int tick = 0; tick < 60 * 45; ++tick)
    {
        time += dt;
        const bool gone = time > 4.0f;
        player.feet = gone ? hideout : mouth;
        player.height = gone ? 0.45f : 1.8f;
        CreatureSenses senses;
        senses.players = {player};
        // Heard at the mouth
        if (tick % 30 == 0 && !gone)
        {
            Noise step;
            step.kind = NoiseKind::Footstep;
            step.reach = 20.0f;
            step.position = mouth;
            step.player = 1;
            senses.noises = {step};
        }
        // Nothing sees into the crawlspace from outside it, nor out of it from in
        senses.clearLine = [&](const glm::vec3& from, const glm::vec3& to)
        { return lab.nav.InCrawlspace({from.x, 0.0f, from.z}) == lab.nav.InCrawlspace({to.x, 0.0f, to.z}); };
        creature.Update(senses, time, dt);
        creature.UpdateVisual(dt);
        // In there with them
        if (gone && lab.nav.InCrawlspace(creature.Position()))
        {
            closest = std::min(closest, Horizontal2(creature.Position(), hideout));
        }
    }
    INFO("seed " << seed << ", closest " << closest << MindOf(creature));
    CHECK(closest < 3.0f);
}

TEST_CASE("Asked to give the players room, it goes backstage: down a crawlspace, or up on the ceiling",
          "[creature][lab][director]")
{
    Lab lab;
    std::string trace;
    const auto withdrawn = [&](bool fits, bool climbs, bool& inCrawlspace, bool& onCeiling, std::string& mind)
    {
        uint32_t seed = 0;
        for (uint32_t candidate = 1; candidate < 800 && seed == 0; ++candidate)
        {
            const CreatureCapabilities caps = CreatureCapabilities::From(CreatureAnatomy::FromSeed(candidate));
            if (caps.fitsVents == fits && caps.climbs == climbs)
            {
                seed = candidate;
            }
        }
        REQUIRE(seed != 0);
        Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), lab.At(-4.0f, 2.0f));
        constexpr float dt = 1.0f / 60.0f;
        float time = 0.0f;
        for (int tick = 0; tick < 60 * 30; ++tick)
        {
            time += dt;
            if (tick == 30)
            {
                REQUIRE(creature.Brain().AskToWithdraw(60.0f, time));
            }
            CreatureSenses senses;
            // Where the ceilings are, as the game answers it
            senses.ceilingAt = [&lab](const glm::vec3& at)
            {
                const RayHit roof = lab.physics.RayCastStatic(at + glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 6.0f);
                return roof ? roof.distance + 0.4f : 0.0f;
            };
            creature.Update(senses, time, dt);
            creature.UpdateVisual(dt);
            inCrawlspace = inCrawlspace || lab.nav.InCrawlspace(creature.Position());
            onCeiling = onCeiling || creature.Clinging() == Creature::Cling::Ceiling;
            if (tick % 120 == 0)
            {
                trace += "\n  " + std::to_string(time).substr(0, 4) + " " + creature.Brain().CurrentGoal() + " at " + std::to_string(creature.Position().x).substr(0, 5) + "," +
                         std::to_string(creature.Position().y).substr(0, 4) + "," + std::to_string(creature.Position().z).substr(0, 5) + " cling " +
                         std::to_string(static_cast<int>(creature.Clinging())) + (creature.Brain().Intent().climb ? " climb" : "");
            }
        }
        mind = MindOf(creature) + "\n what it was doing:" + trace;
        trace.clear();
    };
    bool inCrawlspace = false;
    bool onCeiling = false;
    std::string mind;
    withdrawn(true, false, inCrawlspace, onCeiling, mind);
    INFO("small one:" << mind);
    CHECK(inCrawlspace);

    inCrawlspace = false;
    onCeiling = false;
    withdrawn(false, true, inCrawlspace, onCeiling, mind);
    INFO("climber:" << mind);
    CHECK(onCeiling);
}

TEST_CASE("Somebody up on a block it cannot get onto is paced under and called about a while, then run off from, to come back", "[creature][lab][decide]")
{
    Lab lab;
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 600 && seed == 0; ++candidate)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(candidate);
        const CreatureCapabilities caps = CreatureCapabilities::From(anatomy);
        const CreatureTraits traits = Hunter(candidate);
        if (caps.jump < 1.8f && !caps.climbs && anatomy.eyes > 0 && traits.aggression > 0.6f && traits.fear < 0.5f)
        {
            seed = candidate;
        }
    }
    REQUIRE(seed != 0);
    const glm::vec3 blockTop{LabSpec::kBlockRowX + LabSpec::kBlockSpacing * 4.0f, LabSpec::kBlockHeights[4], LabSpec::kBlockRowZ};
    const glm::vec3 start = lab.At(-17.2f, 20.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(seed), start);
    SensedPlayer player;
    player.id = 1;
    player.name = "Up There";
    player.feet = blockTop;

    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    bool ran = false;
    float furthest = 0.0f;
    for (int tick = 0; tick < 60 * 22; ++tick)
    {
        time += dt;
        CreatureSenses senses;
        senses.players = {player};
        creature.Update(senses, time, dt);
        creature.UpdateVisual(dt);
        lab.physics.Step(dt);
        ran = ran || creature.Brain().Current() == Behavior::Retreat;
        if (time > 6.0f && !ran)
        {
            furthest = std::max(furthest, Horizontal2(creature.Position(), blockTop));
        }
    }
    INFO("seed " << seed << MindOf(creature));
    CHECK(ran);
    CHECK(furthest < 7.0f);
    CHECK(MindOf(creature).find("cannot reach") != std::string::npos);
    CHECK(MindOf(creature).find("runs off") != std::string::npos);
}

TEST_CASE("A creature goes round a door standing open in its way, not through it", "[creature][lab][door]")
{
    Lab lab;
    const glm::vec3 start = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX, LabSpec::kCorridorSouth - LabSpec::kZ + 2.5f);
    const glm::vec3 goal = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX, LabSpec::kCorridorSouth - LabSpec::kZ + 12.0f);
    // An open panel stood square across the way between them
    const float middleZ = start.z + 2.2f;
    DoorSense door;
    door.index = 3;
    door.a = {start.x - 0.9f, start.y, middleZ};
    door.b = door.a;
    door.tip = {start.x + 0.4f, start.y, middleZ};
    door.shut = false;

    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, Hunter(5), start);
    Noise noise;
    noise.kind = NoiseKind::Gunshot;
    noise.position = goal;
    noise.reach = 70.0f;
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    bool crossed = false;
    bool past = false;
    glm::vec3 was = creature.Position();
    for (int tick = 0; tick < 60 * 12 && !past; ++tick)
    {
        time += dt;
        CreatureSenses senses;
        senses.doors = {door};
        if (tick == 1)
        {
            senses.noises = {noise};
        }
        creature.Update(senses, time, dt);
        const glm::vec3 now = creature.Position();
        // Stepped from one side of the panel to the other, somewhere along it
        const bool along = now.x > door.a.x && now.x < door.tip.x && was.x > door.a.x && was.x < door.tip.x;
        crossed = crossed || (along && (was.z - middleZ) * (now.z - middleZ) < 0.0f);
        past = now.z > middleZ + 1.0f;
        was = now;
    }
    INFO("its mind:" << MindOf(creature));
    INFO("start " << start.x << "," << start.z << " goal " << goal.x << "," << goal.z << " at " << was.x << "," << was.z);
    CHECK_FALSE(crossed);
    CHECK(past);
}

TEST_CASE("A creature lying in wait by a door, found there -- looked straight at from near by -- does not go on waiting", "[creature][lab][ambush]")
{
    Lab lab;
    const float doorX = LabSpec::kCorridorDoorX;
    const float doorZ = LabSpec::kCorridorSouth + 0.15f;
    DoorSense door;
    door.index = 3;
    door.a = {doorX - 0.55f, 0.0f, doorZ};
    door.b = {doorX + 0.55f, 0.0f, doorZ};
    door.shut = false;
    CreatureTraits traits = Hunter(5);
    traits.stealth = 0.9f;
    traits.patience = 0.9f;
    traits.aggression = 0.5f;
    traits.fear = 0.2f;
    const glm::vec3 outside = lab.At(LabSpec::kCorridorDoorX - LabSpec::kX - 1.0f, LabSpec::kCorridorSouth - LabSpec::kZ + 12.0f);
    Creature creature(lab.scene, lab.meshes, lab.physics, &lab.nav, traits, outside);
    SensedPlayer player;
    player.id = 1;
    player.name = "Through The Door";
    player.feet = {doorX, 0.0f, doorZ - 2.0f};
    player.forward = {0.0f, 0.0f, 1.0f};
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    int tick = 0;
    bool hidden = true;
    const auto clear = [&](const glm::vec3& from, const glm::vec3& to)
    {
        if (tick >= 90 && hidden && glm::distance(glm::vec2(to.x, to.z), glm::vec2(player.feet.x, player.feet.z)) < 0.6f)
        {
            return false;
        }
        const glm::vec3 along = to - from;
        const float length = glm::length(along);
        return length < 0.4f || !lab.physics.RayCastStatic(from, along / length, length - 0.3f);
    };
    float waitingSince = -1.0f;
    float foundAt = -1.0f;
    bool stillWaiting = false;
    for (tick = 0; tick < 60 * 30; ++tick)
    {
        time += dt;
        if (tick == 90)
        {
            player.feet = {doorX, 0.0f, LabSpec::kCorridorSouth - 6.0f};
        }
        CreatureSenses senses;
        senses.players = {player};
        senses.doors = {door};
        senses.clearLine = clear;
        creature.Update(senses, time, dt);
        creature.UpdateVisual(dt);
        const bool waiting = creature.Brain().Current() == Behavior::Ambush && creature.Brain().Ambush().valid &&
                             Horizontal2(creature.Position(), creature.Brain().Ambush().point) < 0.8f;
        if (waiting && waitingSince < 0.0f)
        {
            waitingSince = time;
        }
        // Two seconds into its wait
        if (waitingSince > 0.0f && foundAt < 0.0f && time - waitingSince > 2.0f)
        {
            foundAt = time;
            hidden = false;
            const glm::vec3 at = creature.Position();
            // Off to one side of the way it watches
            const glm::vec3 watch = creature.Brain().Ambush().watch;
            const glm::vec3 ahead = glm::normalize(glm::vec3(watch.x - at.x, 0.0f, watch.z - at.z));
            glm::vec3 stand = at;
            bool open = false;
            for (const float side : {1.4f, -1.4f, 0.9f, -0.9f})
            {
                for (const float away : {8.0f, 6.0f, 4.5f})
                {
                    const glm::vec3 off = glm::normalize(ahead + glm::vec3(-ahead.z, 0.0f, ahead.x) * side);
                    open = open || (lab.nav.NearestPoint(at + off * away, 1.0f, stand) &&
                                    clear(at + glm::vec3(0.0f, 1.0f, 0.0f), stand + glm::vec3(0.0f, 1.5f, 0.0f)));
                }
            }
            REQUIRE(open);
            player.feet = stand;
            player.forward = glm::normalize(glm::vec3(at.x - stand.x, 0.0f, at.z - stand.z));
        }
        if (foundAt > 0.0f && time - foundAt > 3.0f)
        {
            stillWaiting = creature.Brain().Current() == Behavior::Ambush;
            break;
        }
    }
    INFO("its mind:" << MindOf(creature));
    REQUIRE(waitingSince > 0.0f);
    CHECK_FALSE(stillWaiting);
}
