#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/Giant.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

using namespace pred;

// The giants on their own, in a world of nothing but functions
TEST_CASE("A leviathan swims round the floating pad between it and its prey, never through the pad or its moorings", "[giant]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);

    // Sixty metres of sea
    const glm::vec2 pad{0.0f, -120.0f};
    const float padRadius = 20.0f;
    GiantWorld world;
    world.ground = [](float, float) { return -60.0f; };
    world.water = [](const glm::vec3& at, float& surface)
    {
        surface = 0.0f;
        return std::max(-at.y, 0.0f);
    };
    world.roofed = [](const glm::vec3&) { return false; };
    world.clear = [](const glm::vec3&, const glm::vec3&) { return true; };
    world.builtUp = [&](float x, float z) { return glm::distance(glm::vec2(x, z), pad) < padRadius ? 62.0f : 0.0f; };
    world.middle = {0.0f, -120.0f};
    world.reach = 400.0f;

    Giant giant(scene, meshes, physics, GiantKind::Swimmer, 0x9E3779B9u, {0.0f, -30.0f, 0.0f}, 0.0f);
    GiantSensed swimmer;
    swimmer.id = 0;
    swimmer.feet = {0.0f, -1.5f, -240.0f};
    swimmer.inWater = true;
    swimmer.light = 1.0f;

    // Shot by them
    giant.TakeDamage(1.0f, swimmer.id, 0.0f);
    float nearest = 1.0e9f;
    float closestToPrey = 1.0e9f;
    float time = 0.0f;
    const float dt = 1.0f / 30.0f;
    for (int frame = 0; frame < 30 * 90; ++frame)
    {
        giant.Think(world, {swimmer}, time, dt);
        (void)giant.TakeBlows();
        time += dt;
        const glm::vec3 at = giant.Position();
        nearest = std::min(nearest, glm::distance(glm::vec2(at.x, at.z), pad));
        closestToPrey = std::min(closestToPrey, glm::distance(glm::vec2(at.x, at.z), glm::vec2(swimmer.feet.x, swimmer.feet.z)));
    }
    // It went for them
    CHECK(closestToPrey < 80.0f);
    CHECK(nearest > padRadius);
}

namespace
{
struct GiantLab
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    GiantWorld world;
    GiantLab(bool sea)
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        world.ground = [sea](float, float) { return sea ? -60.0f : 0.0f; };
        world.water = [sea](const glm::vec3& at, float& surface)
        {
            surface = 0.0f;
            return sea ? std::max(-at.y, 0.0f) : 0.0f;
        };
        world.roofed = [](const glm::vec3&) { return false; };
        world.clear = [](const glm::vec3&, const glm::vec3&) { return true; };
        world.middle = {0.0f, -60.0f};
        world.reach = 400.0f;
    }
};

} // namespace

TEST_CASE("A strider picks somebody up with its strands and lets go only for a reason -- or, with none, stamps on them", "[giant]")
{
    GiantLab lab(false);
    for (const uint32_t seed : {11u, 222u, 3333u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -18.0f};
        giant.TakeDamage(1.0f, person.id, 0.0f);
        float time = 0.0f;
        const float dt = 1.0f / 30.0f;
        bool grabbed = false;
        bool stamped = false;
        bool released = false;
        float grabbedAt = -1.0f;
        float releasedAt = -1.0f;
        std::string why;
        for (int frame = 0; frame < 30 * 60 && !released && !stamped; ++frame)
        {
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            for (const Giant::Blow& blow : giant.TakeBlows())
            {
                if (!blow.grab && blow.damage > 0.0f)
                {
                    stamped = true;
                }
                if (blow.grab && !grabbed)
                {
                    grabbed = true;
                    grabbedAt = time;
                }
                if (blow.release)
                {
                    released = true;
                    releasedAt = time;
                    why = giant.Goal();
                }
            }
            // Held: where it holds them
            if (giant.Holding() == person.id)
            {
                person.feet = giant.HoldPoint() - glm::vec3(0.0f, 1.0f, 0.0f);
            }
            time += dt;
        }
        INFO("its goal: " << giant.Goal() << "; " << giant.Describe());
        // Taken only by its strands
        if (!giant.HasStrands())
        {
            CHECK(stamped);
            CHECK(!grabbed);
            continue;
        }
        REQUIRE(grabbed);
        // Looked at for a while first, never dropped for nothing in the meantime
        if (released)
        {
            CHECK(releasedAt - grabbedAt > 5.0f);
            CHECK((why.find("threw") != std::string::npos || why.find("finished") != std::string::npos));
        }
        else
        {
            CHECK(giant.Holding() == person.id);
        }
        // Killed while it holds somebody
        if (giant.Holding() >= 0)
        {
            giant.TakeDamage(giant.MaxHealth() * 2.0f, person.id, time);
            bool letGo = false;
            for (const Giant::Blow& blow : giant.TakeBlows())
            {
                letGo = letGo || blow.release;
            }
            CHECK(letGo);
        }
        else
        {
            giant.TakeDamage(giant.MaxHealth() * 2.0f, person.id, time);
        }
        CHECK(giant.Dead());
        CHECK(giant.Holding() < 0);
    }
}

TEST_CASE("A leviathan opens its jaws to bite somebody swimming in passing, and never takes them", "[giant]")
{
    GiantLab lab(true);
    int bitten = 0;
    for (const uint32_t seed : {5u, 55u, 555u, 5555u, 7u, 77u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 0.0f}, 0.0f);
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, -6.0f, -25.0f};
        person.inWater = true;
        giant.TakeDamage(1.0f, person.id, 0.0f);
        float time = 0.0f;
        const float dt = 1.0f / 30.0f;
        bool hurt = false;
        bool gaped = false;
        // Two minutes
        for (int frame = 0; frame < 30 * 120 && !hurt; ++frame)
        {
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            for (const Giant::Blow& blow : giant.TakeBlows())
            {
                CHECK_FALSE(blow.grab);
                hurt = hurt || blow.damage > 0.0f;
            }
            CHECK(giant.Holding() < 0);
            gaped = gaped || giant.Gape() > 0.6f;
            time += dt;
        }
        INFO(giant.Describe() << "; " << Giant::ModeName(giant.CurrentMode()) << " -- " << giant.Goal());
        bitten += hurt ? 1 : 0;
        CHECK((!hurt || gaped));
        CHECK_FALSE(giant.Dead());
    }
    CHECK(bitten >= 2);
}

TEST_CASE("A leviathan's body moves smoothly as it swims: nothing of it jerks from one frame to the next", "[giant][leviathan]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    GiantWorld world;
    world.ground = [](float, float) { return -60.0f; };
    world.water = [](const glm::vec3& at, float& surface)
    {
        surface = 0.0f;
        return std::max(-at.y, 0.0f);
    };
    world.roofed = [](const glm::vec3&) { return false; };
    world.clear = [](const glm::vec3&, const glm::vec3&) { return true; };
    world.middle = {0.0f, 0.0f};
    world.reach = 300.0f;
    for (const uint32_t seed : {1u, 2u, 6u})
    {
        Giant giant(scene, meshes, physics, GiantKind::Swimmer, seed, {0.0f, -30.0f, 0.0f}, 0.0f);
        const float dt = 1.0f / 60.0f;
        float time = 0.0f;
        std::vector<glm::vec3> before;
        std::vector<glm::vec3> last;
        float worst = 0.0f;
        int worstAt = -1;
        float worstTime = 0.0f;
        std::string worstLine;
        glm::vec3 p0{0.0f}, p1{0.0f};
        float headWorst = 0.0f;
        float headWorstAt = 0.0f;
        for (int frame = 0; frame < 60 * 30; ++frame)
        {
            giant.Think(world, {}, time, dt);
            giant.Animate(world, time, dt);
            time += dt;
            {
                const glm::vec3 p = giant.Position();
                const float j = glm::length(p - 2.0f * p1 + p0) / (dt * dt);
                if (time > 3.0f && j > headWorst)
                {
                    headWorst = j;
                    headWorstAt = time;
                }
                p0 = p1;
                p1 = p;
            }
            const std::vector<glm::vec3>& spine = giant.Spine();
            if (time > 1.0f && before.size() == spine.size() && last.size() == spine.size())
            {
                for (size_t k = 0; k < spine.size(); ++k)
                {
                    const float jerk = glm::length(spine[k] - 2.0f * last[k] + before[k]) / (dt * dt);
                    if (jerk > worst)
                    {
                        worst = jerk;
                        worstAt = static_cast<int>(k);
                        worstTime = time;
                        char line[400];
                        std::snprintf(line, sizeof(line), "b %.3f %.3f %.3f l %.3f %.3f %.3f n %.3f %.3f %.3f; k-1 %.3f %.3f %.3f -> %.3f %.3f %.3f", before[k].x, before[k].y, before[k].z, last[k].x, last[k].y, last[k].z,
                                      spine[k].x, spine[k].y, spine[k].z, last[k > 0 ? k - 1 : 0].x, last[k > 0 ? k - 1 : 0].y, last[k > 0 ? k - 1 : 0].z, spine[k > 0 ? k - 1 : 0].x, spine[k > 0 ? k - 1 : 0].y, spine[k > 0 ? k - 1 : 0].z);
                        worstLine = line;
                    }
                }
            }
            before = last;
            last = spine;
        }
        INFO("seed " << seed << ": " << giant.Describe() << "; worst " << worst << " m/s2 at joint " << worstAt << " of " << last.size() << " at " << worstTime << " s; its front " << headWorst << " at " << headWorstAt << "; " << worstLine);
        // Anything over a few g, frame to frame, is a twitch the eye sees
        CHECK(worst < 40.0f);
    }
}

TEST_CASE("A strider's strands move smoothly, reaching, striking and hanging: none of them flings about from one frame to the next", "[giant][strands]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    GiantWorld world;
    world.ground = [](float, float) { return 0.0f; };
    world.water = [](const glm::vec3&, float& surface)
    {
        surface = -100.0f;
        return 0.0f;
    };
    world.roofed = [](const glm::vec3&) { return false; };
    world.clear = [](const glm::vec3&, const glm::vec3&) { return true; };
    world.middle = {0.0f, 0.0f};
    world.reach = 300.0f;
    for (const uint32_t seed : {7u, 8u, 14u})
    {
        Giant giant(scene, meshes, physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        if (!giant.HasStrands())
        {
            continue;
        }
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -40.0f};
        person.light = 1.0f;
        const float dt = 1.0f / 60.0f;
        float time = 0.0f;
        std::vector<glm::vec3> before;
        std::vector<glm::vec3> last;
        float worst = 0.0f;
        float worstAt = 0.0f;
        std::string worstMode;
        giant.Force(Giant::Mode::Hunt, 0, person.feet, time);
        for (int frame = 0; frame < 60 * 25; ++frame)
        {
            // Somebody walking slowly round it
            person.feet = glm::vec3(std::sin(time * 0.1f) * 40.0f, 0.0f, -std::cos(time * 0.1f) * 40.0f);
            giant.Think(world, {person}, time, dt);
            (void)giant.TakeBlows();
            giant.Animate(world, time, dt);
            time += dt;
            std::vector<glm::vec3> points = giant.StrandPoints();
            points.push_back(giant.Position());
            if (time > 2.0f && before.size() == points.size() && last.size() == points.size())
            {
                for (size_t k = 0; k < points.size(); ++k)
                {
                    const float jerk = glm::length(points[k] - 2.0f * last[k] + before[k]) / (dt * dt);
                    if (jerk > worst)
                    {
                        worst = jerk;
                        worstAt = time;
                        worstMode = giant.Goal() + " link " + std::to_string(k) + " moved " + std::to_string(glm::length(points[k] - last[k])) + " then " + std::to_string(glm::length(last[k] - before[k]));
                    }
                }
            }
            before = last;
            last = points;
        }
        INFO("seed " << seed << ": " << giant.Describe() << "; worst " << worst << " m/s2 at " << worstAt << " s, " << worstMode);
        // Nothing shakes
        CHECK(worst < (worstMode.find("reaching down") != std::string::npos ? 1500.0f : 400.0f));
    }
}

TEST_CASE("A strider's strand follows somebody until it comes down, and misses somebody who turns aside at the last", "[giant][strands]")
{
    int took = 0;
    int missed = 0;
    int tried = 0;
    for (const bool dodging : {false, true})
    {
        // Of a size to reach as far as somebody gets
        for (const uint32_t seed : {1u, 6u, 9u})
        {
            GiantLab lab(false);
            Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
            if (!giant.HasStrands())
            {
                continue;
            }
            GiantSensed person;
            person.id = 0;
            person.feet = {0.0f, 0.0f, -18.0f};
            person.light = 1.0f;
            giant.TakeDamage(1.0f, person.id, 0.0f);
            const float dt = 1.0f / 30.0f;
            float struckAt = -1.0f;
            bool grabbed = false;
            float time = 0.0f;
            for (; time < 40.0f && !(struckAt >= 0.0f && time > struckAt + 2.3f); time += dt)
            {
                if (giant.CurrentMode() == Giant::Mode::Strike && struckAt < 0.0f)
                {
                    struckAt = time;
                }
                // Running one way, then hard the other as it comes down
                const bool turned = struckAt >= 0.0f && time > struckAt + 1.45f;
                person.velocity = struckAt < 0.0f ? glm::vec3(0.0f) : glm::vec3(turned && dodging ? -5.5f : 3.0f, 0.0f, 0.0f);
                person.feet += person.velocity * dt;
                giant.Think(lab.world, {person}, time, dt);
                giant.Animate(lab.world, time, dt);
                for (const Giant::Blow& blow : giant.TakeBlows())
                {
                    grabbed = grabbed || blow.grab;
                }
            }
            INFO("seed " << seed << (dodging ? " dodging" : " running on") << ": " << giant.Goal());
            CHECK(struckAt >= 0.0f);
            tried += dodging ? 0 : 1;
            took += !dodging && grabbed ? 1 : 0;
            missed += dodging && !grabbed ? 1 : 0;
        }
    }
    INFO("of " << tried << ": took " << took << " who ran on, missed " << missed << " who turned");
    CHECK(tried > 0);
    CHECK(took == tried);
    CHECK(missed == tried);
}

TEST_CASE("A strider's strand goes in at an open door, feels round the room, and finds somebody running about in it", "[giant][strands]")
{
    int felt = 0;
    int found = 0;
    for (const uint32_t seed : {7u, 8u, 14u})
    {
        GiantLab lab(false);
        const auto within = [](const glm::vec3& at) { return at.x > -6.0f && at.x < 6.0f && at.z > -30.0f && at.z < -20.0f; };
        lab.world.roofed = within;
        lab.world.builtUp = [](float x, float z) { return x > -8.0f && x < 8.0f && z > -32.0f && z < -18.0f ? 4.0f : 0.0f; };
        lab.world.roof = [](float x, float z) { return x > -6.0f && x < 6.0f && z > -30.0f && z < -20.0f ? 4.0f : -1.0e9f; };
        // A door a metre and a half wide in its south wall
        lab.world.clear = [](const glm::vec3& from, const glm::vec3& to)
        {
            if ((from.z > -20.0f) == (to.z > -20.0f))
            {
                return true;
            }
            const float t = (-20.0f - from.z) / (to.z - from.z);
            const glm::vec3 at = glm::mix(from, to, t);
            return std::abs(at.x) < 0.8f && at.y < 2.4f;
        };
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 4.0f}, 0.0f);
        if (!giant.HasStrands())
        {
            continue;
        }
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -15.0f};
        giant.TakeDamage(1.0f, person.id, 0.0f);
        const float dt = 1.0f / 30.0f;
        bool reached = false;
        float furthest = 0.0f;
        for (float time = 0.0f; time < 90.0f; time += dt)
        {
            if (time > 1.0f)
            {
                // Up and down the back of the room
                person.roofed = true;
                person.feet = {4.0f * std::sin(time * 1.1f), 0.0f, -24.0f};
                person.velocity = {4.4f * std::cos(time * 1.1f), 0.0f, 0.0f};
            }
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            if (giant.CurrentMode() == Giant::Mode::Feel)
            {
                reached = true;
                for (const glm::vec3& point : giant.StrandPoints())
                {
                    if (within(point) && point.y < 3.0f)
                    {
                        furthest = std::max(furthest, -20.0f - point.z);
                    }
                }
            }
            for (const Giant::Blow& blow : giant.TakeBlows())
            {
                found += blow.grab ? 1 : 0;
            }
        }
        INFO("seed " << seed << ": " << giant.Goal() << ", " << furthest << " m in");
        CHECK(reached);
        CHECK(furthest > 1.0f);
        ++felt;
    }
    CHECK(felt > 0);
    CHECK(found > 0);
}

TEST_CASE("A strider's strand caught on a building comes free of it, and is never drawn out long and thin", "[giant][strands]")
{
    int tried = 0;
    for (const uint32_t seed : {7u, 8u, 14u})
    {
        GiantLab lab(false);
        const glm::vec2 low{-9.0f, -34.0f};
        const glm::vec2 high{9.0f, -20.0f};
        const float top = 7.0f;
        lab.world.builtUp = [=](float x, float z) { return x > low.x - 2.0f && x < high.x + 2.0f && z > low.y - 2.0f && z < high.y + 2.0f ? top : 0.0f; };
        lab.world.roof = [=](float x, float z) { return x > low.x && x < high.x && z > low.y && z < high.y ? top : -1.0e9f; };
        lab.world.outOf = [=](const glm::vec3& at, float pad, const glm::vec3& from)
        {
            glm::vec3 p = at;
            const glm::vec2 l = low - pad;
            const glm::vec2 h = high + pad;
            if (p.x <= l.x || p.x >= h.x || p.z <= l.y || p.z >= h.y || p.y >= top + pad)
            {
                return p;
            }
            const float shut = 1.0e9f;
            const bool over = from.y >= top + pad - 0.03f;
            const bool ofWest = from.x <= l.x + 0.03f;
            const bool ofEast = from.x >= h.x - 0.03f;
            const bool ofNorth = from.z <= l.y + 0.03f;
            const bool ofSouth = from.z >= h.y - 0.03f;
            const bool in = !over && !ofWest && !ofEast && !ofNorth && !ofSouth;
            const float ways[5] = {in || over ? top + pad - p.y : shut, in || ofWest ? p.x - l.x : shut, in || ofEast ? h.x - p.x : shut, in || ofNorth ? p.z - l.y : shut,
                                   in || ofSouth ? h.y - p.z : shut};
            switch (std::min_element(std::begin(ways), std::end(ways)) - std::begin(ways))
            {
            case 0: p.y = top + pad; break;
            case 1: p.x = l.x; break;
            case 2: p.x = h.x; break;
            case 3: p.z = l.y; break;
            default: p.z = h.y; break;
            }
            return p;
        };
        lab.world.slide = [outOf = lab.world.outOf](const glm::vec3& from, const glm::vec3& to, float thick)
        {
            // Stopped at the first of it that is in the way
            glm::vec3 at = from;
            for (int k = 1; k <= 24; ++k)
            {
                const glm::vec3 next = glm::mix(from, to, static_cast<float>(k) / 24.0f);
                if (glm::distance(outOf(next, thick * 0.5f, at), next) > 1.0e-3f)
                {
                    return at;
                }
                at = next;
            }
            return to;
        };
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        if (!giant.HasStrands())
        {
            continue;
        }
        ++tried;
        GiantSensed person;
        person.id = 0;
        person.light = 1.0f;
        const float dt = 1.0f / 30.0f;
        float worst = 0.0f;
        std::string worstAt;
        giant.TakeDamage(1.0f, person.id, 0.0f);
        for (float time = 0.0f; time < 60.0f; time += dt)
        {
            // Round and round the building, close in, and then all the way across to the other side of it
            const float round = time * 0.35f;
            const float wide = std::fmod(time, 20.0f) < 14.0f ? 14.0f : 60.0f;
            person.feet = {std::sin(round) * wide, 0.0f, -27.0f + std::cos(round) * wide};
            giant.Think(lab.world, {person}, time, dt);
            (void)giant.TakeBlows();
            giant.Animate(lab.world, time, dt);
            if (time > 1.0f && giant.StrandStrain() > worst)
            {
                worst = giant.StrandStrain();
                worstAt = std::to_string(time) + " s, " + giant.Goal();
            }
        }
        INFO("seed " << seed << ": " << worst << " at " << worstAt);
        CHECK(worst < 1.7f);
    }
    CHECK(tried > 0);
}

TEST_CASE("A strider's strands grow from its flanks, clear of its face and its hips", "[giant][strands]")
{
    int strands = 0;
    for (uint32_t seed = 1; seed <= 14; ++seed)
    {
        GiantLab lab(false);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        INFO("seed " << seed << ": " << giant.Describe());
        for (const glm::vec3& root : giant.StrandRoots())
        {
            ++strands;
            CHECK(glm::distance(root, giant.NeckAt()) > giant.Size() * 0.06f);
            // Out at one side, not under the middle of it
            CHECK(std::abs(root.x) > giant.Size() * 0.015f);
        }
    }
    CHECK(strands > 5);
}

TEST_CASE("Somebody held by a strider is never drawn into what stands in the way", "[giant][strands]")
{
    int held = 0;
    for (uint32_t seed = 1; seed <= 40 && held == 0; ++seed)
    {
        GiantLab lab(false);
        // A wall right behind them, between them and it
        lab.world.slide = [](const glm::vec3& from, const glm::vec3& to, float thick)
        {
            const float face = -12.0f - thick;
            // On top of it, as solid
            if (from.y >= 9.0f && to.y < 9.5f && to.z > face && to.z < -11.0f)
            {
                return glm::vec3(to.x, 9.5f, to.z);
            }
            // And from their side of it
            if (from.z >= -11.01f && to.z < -11.0f && to.y < 9.0f)
            {
                return glm::vec3(to.x, to.y, -11.0f);
            }
            return from.z <= face + 0.01f && to.z > face && to.y < 9.0f ? glm::vec3(to.x, to.y, std::min(to.z, face)) : to;
        };
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        if (!giant.HasStrands())
        {
            continue;
        }
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -14.0f};
        person.light = 1.0f;
        giant.TakeDamage(1.0f, person.id, 0.0f);
        const float dt = 1.0f / 30.0f;
        for (float time = 0.0f; time < 40.0f; time += dt)
        {
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            (void)giant.TakeBlows();
            if (giant.CurrentMode() == Giant::Mode::Hold)
            {
                ++held;
                person.feet = giant.HoldPoint();
                INFO("seed " << seed << " at " << time << " s: " << person.feet.y << ", " << person.feet.z << "; " << giant.Describe());
                const bool within = person.feet.z > -12.5f && person.feet.z < -11.5f && person.feet.y < 7.0f;
                CHECK_FALSE(within);
            }
        }
    }
    CHECK(held > 0);
}

TEST_CASE("Some striders carry a light, and somebody still in the dark is found far sooner in it", "[giant][searchlight]")
{
    int with = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        GiantLab lab(false);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        with += giant.HasSearchlight() ? 1 : 0;
    }
    CHECK(with > 4);
    CHECK(with < 20);

    // Standing still in the dark, a long way ahead of it
    const auto foundAfter = [](uint32_t seed, bool light, bool& lit)
    {
        GiantLab lab(false);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        giant.SetSearches(light);
        giant.HoldLamp(light ? 1 : -1);
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -110.0f};
        person.light = 0.02f;
        float time = 0.0f;
        const float dt = 1.0f / 30.0f;
        while (time < 30.0f && giant.Target() < 0)
        {
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            lit = lit || giant.InBeam(person.feet + glm::vec3(0.0f, 1.0f, 0.0f));
            time += dt;
        }
        return time;
    };
    int lit = 0;
    int sooner = 0;
    float with11 = 0.0f;
    float without11 = 0.0f;
    std::string each;
    for (uint32_t seed = 11; seed < 19; ++seed)
    {
        bool litWith = false;
        bool litWithout = false;
        const float a = foundAfter(seed, true, litWith);
        const float b = foundAfter(seed, false, litWithout);
        each += std::to_string(seed) + ": " + std::to_string(a) + (litWith ? " lit" : " unlit") + " / " + std::to_string(b) + "; ";
        CHECK_FALSE(litWithout);
        lit += litWith ? 1 : 0;
        sooner += a < b ? 1 : 0;
        with11 += a;
        without11 += b;
    }
    INFO(each);
    CHECK(lit >= 6);
    CHECK(sooner >= 6);
    CHECK(with11 < without11);
}

TEST_CASE("A strider waiting where somebody went in never stamps at the building, and never reaches in through a shut door", "[giant]")
{
    GiantLab lab(false);
    // A building, its doorway in the middle of its south wall
    lab.world.roofed = [](const glm::vec3& at) { return at.x > -10.0f && at.x < 10.0f && at.z > -40.0f && at.z < -20.0f; };
    lab.world.builtUp = [](float x, float z) { return x > -16.0f && x < 16.0f && z > -46.0f && z < -14.0f ? 8.0f : 0.0f; };
    lab.world.roof = [](float x, float z) { return x > -10.0f && x < 10.0f && z > -40.0f && z < -20.0f ? 8.0f : -1.0e9f; };
    lab.world.clear = [](const glm::vec3& from, const glm::vec3& to) { return (from.z > -20.0f) == (to.z > -20.0f); };
    int strandless = 0;
    for (const uint32_t seed : {11u, 222u, 3333u, 44u, 505u, 6006u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 30.0f}, 0.0f);
        strandless += giant.HasStrands() ? 0 : 1;
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -12.0f};
        giant.TakeDamage(1.0f, person.id, 0.0f);
        float time = 0.0f;
        const float dt = 1.0f / 30.0f;
        bool harmed = false;
        bool grabbed = false;
        bool waited = false;
        for (int frame = 0; frame < 30 * 70; ++frame)
        {
            // In, three metres past the doorway, a moment after it knows of them
            if (time > 1.0f)
            {
                person.feet = {0.0f, 0.0f, -23.0f};
                person.roofed = true;
            }
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            waited = waited || giant.CurrentMode() == Giant::Mode::Linger;
            for (const Giant::Blow& blow : giant.TakeBlows())
            {
                grabbed = grabbed || blow.grab;
                harmed = harmed || (!blow.grab && blow.damage > 0.0f && person.roofed);
            }
            time += dt;
        }
        INFO(giant.Goal() << "; " << giant.Describe());
        CHECK(waited);
        CHECK_FALSE(grabbed);
        CHECK_FALSE(harmed);
    }
    CHECK(strandless > 0);
}

TEST_CASE("A leviathan already close, or where somebody is not looking, comes straight in rather than going off round out of sight", "[giant][leviathan]")
{
    GiantLab lab(true);
    for (const uint32_t seed : {7u, 77u, 777u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 0.0f}, 0.0f);
        GiantSensed swimmer;
        swimmer.id = 0;
        swimmer.feet = {0.0f, -1.5f, -30.0f};
        swimmer.inWater = true;
        swimmer.look = {0.0f, 0.0f, -1.0f}; // Away from it
        giant.TakeDamage(1.0f, swimmer.id, 0.0f);
        float time = 0.0f;
        const float dt = 1.0f / 30.0f;
        bool wentOff = false;
        float struckAt = -1.0f;
        for (int frame = 0; frame < 30 * 20 && struckAt < 0.0f; ++frame)
        {
            giant.Think(lab.world, {swimmer}, time, dt);
            (void)giant.TakeBlows();
            wentOff = wentOff || giant.Goal().find("murk") != std::string::npos || giant.Goal().find("going round") != std::string::npos;
            if (giant.CurrentMode() == Giant::Mode::Strike)
            {
                struckAt = time;
            }
            time += dt;
        }
        INFO(giant.Goal());
        CHECK_FALSE(wentOff);
        CHECK(struckAt > 0.0f);
    }
}

TEST_CASE("A leviathan turns in arcs as it swims, never round on the spot -- chasing somebody, and missing them", "[giant][leviathan]")
{
    GiantLab lab(true);
    for (const uint32_t seed : {7u, 77u, 777u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 30.0f}, 0.0f);
        GiantSensed swimmer;
        swimmer.id = 0;
        swimmer.inWater = true;
        giant.TakeDamage(1.0f, swimmer.id, 0.0f);
        const float dt = 1.0f / 30.0f;
        float time = 0.0f;
        std::vector<glm::vec3> heads;
        std::vector<glm::vec3> ways;
        for (int frame = 0; frame < 30 * 70; ++frame)
        {
            // Swimming round in a circle, dodging it as it comes
            const float a = time * 0.25f;
            const glm::vec3 was = swimmer.feet;
            swimmer.feet = {std::cos(a) * 18.0f, -1.5f, -40.0f + std::sin(a) * 18.0f};
            swimmer.velocity = (swimmer.feet - was) / dt;
            swimmer.look = glm::normalize(glm::vec3(-std::sin(a), 0.0f, std::cos(a)));
            giant.Think(lab.world, {swimmer}, time, dt);
            giant.Animate(lab.world, time, dt);
            (void)giant.TakeBlows();
            heads.push_back(giant.Head());
            const glm::vec3 way = giant.HeadForward();
            ways.push_back(glm::normalize(glm::vec3(way.x, 0.0f, way.z) + glm::vec3(1e-5f)));
            time += dt;
        }
        int spins = 0;
        for (size_t i = 30; i < heads.size(); i += 15)
        {
            const float turned = std::acos(std::clamp(glm::dot(ways[i], ways[i - 30]), -1.0f, 1.0f));
            const float moved = glm::distance(glm::vec2(heads[i].x, heads[i].z), glm::vec2(heads[i - 30].x, heads[i - 30].z));
            spins += turned > glm::radians(140.0f) && moved < 8.0f ? 1 : 0;
        }
        CHECK(spins == 0);
    }
}

TEST_CASE("A leviathan never rushes at somebody up out of its reach over the water, and does go for them once they are down at it", "[giant][leviathan]")
{
    GiantLab lab(true);
    for (const uint32_t seed : {7u, 77u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 0.0f}, 0.0f);
        GiantSensed onRoof;
        onRoof.id = 0;
        onRoof.feet = {0.0f, 12.0f, -30.0f}; // Twelve metres up over the sea
        onRoof.look = {0.0f, 0.0f, 1.0f};
        onRoof.light = 1.0f;
        giant.TakeDamage(1.0f, onRoof.id, 0.0f);
        float time = 0.0f;
        const float dt = 1.0f / 30.0f;
        bool struck = false;
        for (int frame = 0; frame < 30 * 30; ++frame)
        {
            giant.Think(lab.world, {onRoof}, time, dt);
            (void)giant.TakeBlows();
            struck = struck || giant.CurrentMode() == Giant::Mode::Strike;
            time += dt;
        }
        INFO(giant.Goal());
        CHECK_FALSE(struck);
        // Down in the water now
        GiantSensed swimming = onRoof;
        swimming.feet = {0.0f, -1.5f, -30.0f};
        swimming.inWater = true;
        giant.TakeDamage(1.0f, swimming.id, time);
        for (int frame = 0; frame < 30 * 25 && !struck; ++frame)
        {
            giant.Think(lab.world, {swimming}, time, dt);
            (void)giant.TakeBlows();
            struck = giant.CurrentMode() == Giant::Mode::Strike;
            time += dt;
        }
        CHECK(struck);
    }
}

TEST_CASE("A leviathan keeps the whole of itself out of what is built on the sea's floor, however it swims by it", "[giant][leviathan]")
{
    GiantLab lab(true);
    // A building, forty by thirty, on a floor sixty metres down
    const glm::vec2 low{-20.0f, -75.0f};
    const glm::vec2 high{20.0f, -45.0f};
    const float roof = -46.0f;
    lab.world.ground = [](float, float) { return -60.0f; };
    lab.world.builtUp = [&](float x, float z) { return x > low.x - 6.0f && x < high.x + 6.0f && z > low.y - 6.0f && z < high.y + 6.0f ? roof + 60.0f : 0.0f; };
    lab.world.outOf = [&](const glm::vec3& at, float pad, const glm::vec3& from)
    {
        glm::vec3 p = at;
        if (p.y > roof + pad || p.x < low.x - pad || p.x > high.x + pad || p.z < low.y - pad || p.z > high.y + pad)
        {
            return p;
        }
        const float ways[5] = {from.y >= roof + pad - 0.05f ? 0.0f : roof + pad - p.y, p.x - low.x + pad, high.x + pad - p.x, p.z - low.y + pad, high.y + pad - p.z};
        switch (std::min_element(std::begin(ways), std::end(ways)) - std::begin(ways))
        {
        case 0: p.y = roof + pad; break;
        case 1: p.x = low.x - pad; break;
        case 2: p.x = high.x + pad; break;
        case 3: p.z = low.y - pad; break;
        default: p.z = high.y + pad; break;
        }
        return p;
    };
    for (const uint32_t seed : {7u, 12u, 77u})
    {
        INFO("seed " << seed);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -50.0f, 0.0f}, 0.0f);
        // Somebody on the far side of it, going from end to end
        GiantSensed swimmer;
        swimmer.id = 0;
        swimmer.inWater = true;
        const float dt = 1.0f / 30.0f;
        float time = 0.0f;
        float deepest = 0.0f;
        giant.TakeDamage(1.0f, swimmer.id, 0.0f);
        for (int frame = 0; frame < 30 * 50; ++frame)
        {
            swimmer.feet = {28.0f * std::sin(time * 0.2f), -52.0f, -84.0f};
            giant.Think(lab.world, {swimmer}, time, dt);
            giant.Animate(lab.world, time, dt);
            (void)giant.TakeBlows();
            for (const glm::vec3& p : giant.Spine())
            {
                if (time > 2.0f && p.y < roof)
                {
                    deepest = std::max(deepest, std::min({p.x - low.x, high.x - p.x, p.z - low.y, high.y - p.z, roof - p.y}));
                }
            }
            time += dt;
        }
        // Its middle line never in through a wall
        CHECK(deepest < 1.0f);
    }
}

TEST_CASE("A leviathan that lies in wait goes under the silt, and comes up out of it at whoever comes by", "[giant][leviathan]")
{
    GiantLab lab(true);
    lab.world.ground = [](float, float) { return -30.0f; };
    uint32_t seed = 1;
    while (true)
    {
        const Giant one(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 0.0f}, 0.0f);
        if (one.HuntsBy() == Giant::Way::Lier)
        {
            break;
        }
        ++seed;
        REQUIRE(seed < 40);
    }
    Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 0.0f}, 0.0f);
    const float dt = 1.0f / 30.0f;
    float time = 0.0f;
    for (; time < 170.0f && !giant.Lying(); time += dt)
    {
        giant.Think(lab.world, {}, time, dt);
        giant.Animate(lab.world, time, dt);
    }
    REQUIRE(giant.Lying());
    for (const float until = time + 14.0f; time < until; time += dt)
    {
        giant.Think(lab.world, {}, time, dt);
        giant.Animate(lab.world, time, dt);
    }
    // All of it down on the bed, half in it
    for (size_t k = 0; k < giant.Spine().size(); ++k)
    {
        CHECK(giant.Spine()[k].y < -30.0f + giant.SpineRadii()[k] * 0.8f);
    }
    GiantSensed swimmer;
    swimmer.id = 0;
    swimmer.inWater = true;
    swimmer.feet = giant.Head() + glm::vec3(3.0f, 9.0f, 0.0f);
    giant.Think(lab.world, {swimmer}, time, dt);
    giant.Animate(lab.world, time, dt);
    CHECK(giant.CurrentMode() == Giant::Mode::Strike);
    CHECK_FALSE(giant.TakeSilt().empty());
}

TEST_CASE("A giant's body worked out ahead is the one it would have had", "[giant][ahead]")
{
    GiantLab lab(false);
    for (const GiantKind kind : {GiantKind::Walker, GiantKind::Swimmer})
    {
        for (const uint32_t seed : {7u, 21u, 1234567u})
        {
            const Giant before(lab.scene, lab.meshes, lab.physics, kind, seed, glm::vec3(0.0f), 0.0f);
            Giant::MakeAhead(kind, seed).get();
            const Giant after(lab.scene, lab.meshes, lab.physics, kind, seed, glm::vec3(0.0f), 0.0f);
            const MeshData& a = before.RestSkin();
            const MeshData& b = after.RestSkin();
            INFO("seed " << seed << ", " << before.Describe());
            REQUIRE(a.vertices.size() == b.vertices.size());
            REQUIRE(a.indices == b.indices);
            float furthest = 0.0f;
            for (size_t v = 0; v < a.vertices.size(); ++v)
            {
                furthest = std::max(furthest, glm::distance(a.vertices[v].position, b.vertices[v].position));
            }
            CHECK(furthest < 1.0e-4f);
        }
    }
}

TEST_CASE("Killed, a strider comes down and lies on the ground, whole, solid, and still", "[giant][ragdoll]")
{
    for (const uint32_t seed : {5u, 77u, 4242u})
    {
        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        physics.CreateBox({400.0f, 1.0f, 400.0f}, Transform{{0.0f, -1.0f, 0.0f}}, BodyMotion::Static);
        Scene scene;
        MeshLibrary meshes;
        meshes.SetHeadless(true);
        GiantWorld world;
        world.ground = [](float, float) { return 0.0f; };
        world.reach = 400.0f;
        Giant giant(scene, meshes, physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        INFO("seed " << seed << ": " << giant.Describe());
        const float dt = 1.0f / 60.0f;
        float time = 0.0f;
        const auto run = [&](int frames)
        {
            for (int k = 0; k < frames; ++k, time += dt)
            {
                giant.Think(world, {}, time, dt);
                giant.Animate(world, time, dt);
                physics.Step(dt);
            }
        };
        run(30);
        const float standing = giant.Head().y;
        giant.TakeDamage(giant.MaxHealth() * 3.0f, -1, time);
        REQUIRE(giant.Dead());
        run(60 * 14);
        REQUIRE(giant.Limp().Active());
        const LimpPose lying = giant.Limp().Pose(physics);
        run(60);
        const LimpPose after = giant.Limp().Pose(physics);
        float moved = glm::distance(lying.at, after.at);
        float lowest = 1.0e9f;
        float highest = -1.0e9f;
        size_t under = 0;
        for (size_t k = 0; k < after.off.size(); ++k)
        {
            moved = std::max(moved, glm::distance(lying.at + lying.off[k], after.at + after.off[k]));
            under = after.at.y + after.off[k].y < lowest ? k : under;
            lowest = std::min(lowest, after.at.y + after.off[k].y);
            highest = std::max(highest, after.at.y + after.off[k].y);
        }
        INFO("its head from " << standing << " to " << giant.Head().y << "; its pieces between " << lowest << " (piece " << under << " of " << after.off.size() << ")" << " and " << highest << "; moved " << moved << " in a second");
        CHECK(giant.Head().y < standing * 0.6f);
        CHECK(lowest > -giant.Size() * 0.008f);
        CHECK(highest < giant.Size());
        CHECK(moved < 0.4f);
        CHECK(giant.TakeSlams().size() == 1);
        // In the way of anybody walking into it
        const RayHit hit = physics.RayCast(after.at + glm::vec3(0.0f, giant.Size(), 0.0f), {0.0f, -1.0f, 0.0f}, giant.Size() * 2.0f);
        REQUIRE(hit);
        CHECK(giant.Owns(hit.body));
    }
}

TEST_CASE("Giants go over when they die, some forward, some back, some to a side, not straight down", "[giant][ragdoll]")
{
    int ways[4] = {};
    int over = 0;
    for (const uint32_t seed : {5u, 77u, 4242u, 12u, 31u, 900u, 1501u, 64u})
    {
        GiantLab lab(false);
        lab.physics.CreateBox({400.0f, 1.0f, 400.0f}, Transform{{0.0f, -1.0f, 0.0f}}, BodyMotion::Static);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        const float dt = 1.0f / 60.0f;
        float time = 0.0f;
        const auto run = [&](int frames)
        {
            for (int k = 0; k < frames; ++k, time += dt)
            {
                giant.Think(lab.world, {}, time, dt);
                giant.Animate(lab.world, time, dt);
                lab.physics.Step(dt);
            }
        };
        run(5);
        giant.TakeDamage(giant.MaxHealth() * 3.0f, -1, time);
        run(1);
        REQUIRE(giant.Limp().Active());
        const glm::vec3 stood = giant.Limp().Centre();
        float landed = 0.0f;
        for (int k = 0; k < 60 * 8 && landed == 0.0f; ++k)
        {
            run(1);
            landed = giant.TakeSlams().empty() ? 0.0f : time;
        }
        run(60);
        const glm::vec3 gone = giant.Limp().Centre() - stood;
        const float far = glm::length(glm::vec2(gone.x, gone.z));
        UNSCOPED_INFO("seed " << seed << ", " << giant.Size() << " m tall: " << gone.x << " " << gone.y << " " << gone.z << ", down after " << landed);
        CHECK(landed > 0.0f);
        over += far > giant.Size() * 0.2f ? 1 : 0;
        ++ways[std::abs(gone.x) > std::abs(gone.z) ? (gone.x > 0.0f ? 0 : 1) : (gone.z > 0.0f ? 2 : 3)];
    }
    CHECK(over >= 6);
    CHECK(std::count_if(std::begin(ways), std::end(ways), [](int n) { return n > 0; }) >= 3);
}

TEST_CASE("Shot while it looks somebody over, a giant strikes", "[giant]")
{
    for (const uint32_t seed : {3u, 11u, 22u, 222u, 3333u})
    {
        GiantLab lab(false);
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Walker, seed, {0.0f, 0.0f, 0.0f}, 0.0f);
        GiantSensed person;
        person.id = 0;
        person.feet = {0.0f, 0.0f, -26.0f};
        person.light = 1.0f;
        giant.TakeDamage(1.0f, person.id, 0.0f);
        const float dt = 1.0f / 30.0f;
        float shotAt = -1.0f;
        float struckAt = -1.0f;
        float nextShot = 0.0f;
        for (float time = 0.0f; time < 40.0f && struckAt < 0.0f; time += dt)
        {
            giant.Think(lab.world, {person}, time, dt);
            giant.Animate(lab.world, time, dt);
            (void)giant.TakeBlows();
            const Giant::Mode mode = giant.CurrentMode();
            shotAt = shotAt < 0.0f && mode == Giant::Mode::Hunt ? time : shotAt;
            if (shotAt >= 0.0f && time >= nextShot)
            {
                giant.TakeDamage(20.0f, person.id, time);
                nextShot = time + 0.15f;
            }
            if (shotAt >= 0.0f && (mode == Giant::Mode::Strike || mode == Giant::Mode::Hold))
            {
                struckAt = time;
            }
        }
        INFO("seed " << seed << ": shot from " << shotAt << ", struck at " << struckAt << "; " << giant.Describe());
        CHECK(shotAt >= 0.0f);
        CHECK(struckAt >= 0.0f);
        CHECK(struckAt - shotAt < 3.0f);
    }
}
