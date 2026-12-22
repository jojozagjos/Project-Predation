#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/CreatureAnatomy.h"
#include "Game/Creature/CreatureRig.h"
#include "Game/Creature/CreatureSkin.h"
#include "Game/Creature/Giant.h"
#include "MeshPieces.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>

using namespace pred;

namespace
{
std::string Said(const std::vector<pieces::Loose>& loose, const std::vector<MeshVertex>& rest, const pieces::Pieces& split)
{
    std::string out;
    for (const pieces::Loose& one : loose)
    {
        const glm::vec3 at = rest[split.held[static_cast<size_t>(one.piece)].front()].position;
        char line[160];
        std::snprintf(line, sizeof(line), "  %zu triangles %.1f cm off, at (%.2f %.2f %.2f)\n", one.triangles, one.gap * 100.0f, at.x, at.y, at.z);
        out += line;
    }
    return out;
}

struct Sea
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    GiantWorld world;
    explicit Sea(float floor)
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        world.ground = [floor](float, float) { return floor; };
        world.water = [](const glm::vec3& at, float& surface)
        {
            surface = 0.0f;
            return std::max(-at.y, 0.0f);
        };
        world.roofed = [](const glm::vec3&) { return false; };
        world.clear = [](const glm::vec3&, const glm::vec3&) { return true; };
        world.middle = {0.0f, 0.0f};
        world.reach = 400.0f;
    }
};
} // namespace

namespace
{
void NothingLoose(uint32_t from, uint32_t to)
{
    int bad = 0;
    std::string all;
    for (uint32_t seed = from; seed < to; ++seed)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed * 7u + 3u);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        const pieces::Pieces split = pieces::Split(skin.mesh);
        const float allow = skin.cell * 0.35f;
        const auto check = [&](const std::vector<MeshVertex>& vertices, const char* when)
        {
            const std::vector<pieces::Loose> loose = pieces::FindLoose(vertices, skin.mesh.indices, split, allow);
            if (!loose.empty())
            {
                ++bad;
                all += "seed " + std::to_string(seed * 7u + 3u) + " " + when + ": " + anatomy.Describe() + "\n" + Said(loose, skin.mesh.vertices, split);
            }
        };
        check(skin.mesh.vertices, "at rest");
        CreatureRig rig;
        rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
        RigInput input;
        input.dt = 1.0f / 60.0f;
        std::vector<MeshVertex> posed;
        AABB bounds;
        for (const auto& [action, name] : {std::pair{RigAction::None, "running round"}, std::pair{RigAction::Roar, "roaring"}, std::pair{RigAction::Stretch, "stretching"}})
        {
            for (int frame = 0; frame < 50; ++frame)
            {
                input.time += input.dt;
                input.velocity = action == RigAction::None ? glm::vec3(std::sin(-input.yaw), 0.0f, -std::cos(input.yaw)) * 4.0f : glm::vec3(0.0f);
                input.position += input.velocity * input.dt;
                input.yaw += action == RigAction::None ? 1.5f * input.dt : 0.0f;
                input.look = action == RigAction::None;
                input.lookAt = input.position + glm::vec3(5.0f, 0.3f, -2.0f);
                input.action = action;
                input.actionPhase = static_cast<float>(frame) / 100.0f;
                rig.Update(input);
            }
            SkinVertices(skin, rig.Skinning(), posed, bounds);
            check(posed, name);
        }
    }
    INFO(all);
    CHECK(bad == 0);
}

// How often its rush gets somebody going about in the water one way or another
void MostlyGets(int way)
{
    int strikes = 0;
    int hits = 0;
    std::string all;
    for (const float floor : {-60.0f, -22.0f})
    {
        for (const uint32_t seed : {7u, 77u, 5u, 55u})
        {
            Sea lab(floor);
            Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, floor * 0.5f, 40.0f}, 0.0f);
            GiantSensed swimmer;
            swimmer.id = 0;
            swimmer.inWater = true;
            swimmer.feet = {0.0f, -1.5f, -10.0f};
            giant.TakeDamage(1.0f, swimmer.id, 0.0f);
            const float dt = 1.0f / 30.0f;
            float time = 0.0f;
            int gone = 0;
            int got = 0;
            Giant::Mode was = giant.CurrentMode();
            for (int frame = 0; frame < 30 * 60; ++frame)
            {
                const glm::vec3 last = swimmer.feet;
                const float a = time * 0.25f;
                switch (way)
                {
                case 0: // Treading water at the top
                    break;
                case 1: // Swimming off
                    swimmer.feet.z -= 2.0f * dt;
                    break;
                case 2: // Round
                    swimmer.feet = {std::cos(a) * 9.0f, -4.0f + 2.0f * std::sin(time * 0.6f), -10.0f + std::sin(a) * 9.0f};
                    break;
                default: // On the floor
                    swimmer.feet = {std::sin(a) * 6.0f, floor, -10.0f};
                    break;
                }
                swimmer.velocity = frame > 0 ? (swimmer.feet - last) / dt : glm::vec3(0.0f);
                swimmer.look = {std::sin(time * 0.3f), 0.0f, -std::cos(time * 0.3f)};
                giant.Think(lab.world, {swimmer}, time, dt);
                giant.Animate(lab.world, time, dt);
                for (const Giant::Blow& blow : giant.TakeBlows())
                {
                    got += blow.damage > 0.0f ? 1 : 0;
                }
                if (giant.CurrentMode() == Giant::Mode::Strike && was != Giant::Mode::Strike)
                {
                    ++gone;
                }
                was = giant.CurrentMode();
                time += dt;
            }
            strikes += gone;
            hits += got;
            char line[160];
            std::snprintf(line, sizeof(line), "floor %.0f seed %u (%.0f m): %d of %d\n", floor, seed, giant.Size(), got, gone);
            all += line;
        }
    }
    INFO(all << "in all " << hits << " of " << strikes);
    CHECK(strikes >= 16);
    CHECK(hits * 10 >= strikes * 7);
}
} // namespace

TEST_CASE("No creature has a part floating off it, standing or moving (1)", "[creature][joined]") { NothingLoose(1, 9); }
TEST_CASE("No creature has a part floating off it, standing or moving (2)", "[creature][joined]") { NothingLoose(9, 17); }
TEST_CASE("No creature has a part floating off it, standing or moving (3)", "[creature][joined]") { NothingLoose(17, 25); }
TEST_CASE("No creature has a part floating off it, standing or moving (4)", "[creature][joined]") { NothingLoose(25, 33); }
TEST_CASE("No creature has a part floating off it, standing or moving (5)", "[creature][joined]") { NothingLoose(33, 41); }
TEST_CASE("No creature has a part floating off it, standing or moving (6)", "[creature][joined]") { NothingLoose(41, 49); }
TEST_CASE("A leviathan that goes for somebody treading water mostly gets them", "[giant][leviathan][aim]") { MostlyGets(0); }
TEST_CASE("A leviathan that goes for somebody swimming off mostly gets them", "[giant][leviathan][aim]") { MostlyGets(1); }
TEST_CASE("A leviathan that goes for somebody swimming round mostly gets them", "[giant][leviathan][aim]") { MostlyGets(2); }
TEST_CASE("A leviathan that goes for somebody on the floor mostly gets them", "[giant][leviathan][aim]") { MostlyGets(3); }

TEST_CASE("No giant has a part floating off it", "[giant][joined]")
{
    int bad = 0;
    std::string all;
    for (const GiantKind kind : {GiantKind::Walker, GiantKind::Swimmer})
    {
        Sea lab(kind == GiantKind::Walker ? 0.0f : -60.0f);
        for (uint32_t seed = 1; seed <= 12; ++seed)
        {
            Giant giant(lab.scene, lab.meshes, lab.physics, kind, seed * 11u, {0.0f, kind == GiantKind::Walker ? 0.0f : -30.0f, 0.0f}, 0.0f);
            const MeshData& rest = giant.RestSkin();
            const pieces::Pieces split = pieces::Split(rest);
            const std::vector<pieces::Loose> loose = pieces::FindLoose(rest.vertices, rest.indices, split, giant.Size() * 0.001f);
            if (!loose.empty())
            {
                ++bad;
                all += std::string(kind == GiantKind::Walker ? "strider " : "leviathan ") + std::to_string(seed * 11u) + ": " + giant.Describe() + "\n" +
                       Said(loose, rest.vertices, split);
            }
        }
    }
    INFO(all);
    CHECK(bad == 0);
}

TEST_CASE("A leviathan's head stays on its neck, however it turns", "[giant][leviathan][joined]")
{
    Sea lab(-60.0f);
    for (const uint32_t seed : {7u, 77u, 777u, 5u, 55u, 2u})
    {
        Giant giant(lab.scene, lab.meshes, lab.physics, GiantKind::Swimmer, seed, {0.0f, -20.0f, 30.0f}, 0.0f);
        const MeshData& rest = giant.RestSkin();
        const float L = giant.Size();
        GiantSensed swimmer;
        swimmer.id = 0;
        swimmer.inWater = true;
        giant.TakeDamage(1.0f, swimmer.id, 0.0f);
        const float dt = 1.0f / 30.0f;
        float time = 0.0f;
        float worst = 0.0f;
        float worstAt = 0.0f;
        for (int frame = 0; frame < 30 * 60; ++frame)
        {
            const float a = time * 0.25f;
            const glm::vec3 was = swimmer.feet;
            swimmer.feet = {std::cos(a) * 18.0f, -1.5f, -40.0f + std::sin(a) * 18.0f};
            swimmer.velocity = frame > 0 ? (swimmer.feet - was) / dt : glm::vec3(0.0f);
            swimmer.look = glm::normalize(glm::vec3(-std::sin(a), 0.0f, std::cos(a)));
            giant.Think(lab.world, {swimmer}, time, dt);
            giant.Animate(lab.world, time, dt);
            (void)giant.TakeBlows();
            time += dt;
            // Its neck's edges against how long they were made
            const std::vector<MeshVertex>& posed = giant.PosedSkin();
            float stretch = 0.0f;
            if (frame % 5 == 0)
            {
                std::vector<float> ratios;
                for (size_t i = 0; i + 2 < rest.indices.size(); i += 3)
                {
                    const uint32_t v0 = rest.indices[i], v1 = rest.indices[i + 1];
                    const glm::vec3& p0 = rest.vertices[v0].position;
                    const float before = glm::distance(p0, rest.vertices[v1].position);
                    if (p0.z > L * 0.1f && p0.z < L * 0.3f && before > L * 0.001f)
                    {
                        ratios.push_back(std::abs(glm::distance(posed[v0].position, posed[v1].position) / before - 1.0f));
                    }
                }
                std::nth_element(ratios.begin(), ratios.begin() + static_cast<std::ptrdiff_t>(ratios.size() * 95 / 100), ratios.end());
                stretch = ratios[ratios.size() * 95 / 100];
            }
            if (frame > 60 && stretch > worst)
            {
                worst = stretch;
                worstAt = time;
            }
        }
        INFO("seed " << seed << ": " << giant.Describe() << "; its neck pulled " << worst << " at " << worstAt << " s");
        CHECK(worst < 0.35f);
    }
}
