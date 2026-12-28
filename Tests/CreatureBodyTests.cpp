#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/Creature.h"
#include "Game/Creature/CreatureRig.h"
#include "Game/Creature/CreatureSkin.h"
#include "Game/World/TestMap.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace pred;

// The creature's body

TEST_CASE("A creature's skin is one mesh over its skeleton, the same for the same seed", "[creature][skin]")
{
    for (const uint32_t seed : {1u, 4u, 13u, 21u})
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        INFO("seed " << seed << ": " << anatomy.Describe());
        REQUIRE_FALSE(skin.mesh.vertices.empty());
        REQUIRE(skin.weights.size() == skin.mesh.vertices.size());
        CHECK(skin.mesh.TriangleCount() > 4000);
        CHECK(skin.mesh.TriangleCount() < 40000);
        CHECK(skin.head >= 0);
        CHECK(skin.jaw >= 0);
        CHECK(skin.limbs.size() == anatomy.Rest().legs.size());

        // Every vertex follows bones that exist, by weights that add up
        for (size_t v = 0; v < skin.weights.size(); v += 17)
        {
            float total = 0.0f;
            for (size_t k = 0; k < 4; ++k)
            {
                CHECK(skin.weights[v].bone[k] < skin.bones.size());
                total += skin.weights[v].weight[k];
            }
            CHECK(total == Catch::Approx(1.0f).margin(1e-3));
            CHECK(glm::length(skin.mesh.vertices[v].normal) == Catch::Approx(1.0f).margin(1e-2));
        }

        // Standing on the ground under it, no lower
        AABB bounds = skin.mesh.ComputeBounds();
        CHECK(bounds.min.y > -0.06f);
        CHECK(bounds.max.y > anatomy.hipHeight);

        // The same seed, the same skin
        const CreatureSkin again = CreatureSkin::Build(anatomy);
        CHECK(again.mesh.vertices.size() == skin.mesh.vertices.size());
        CHECK(again.mesh.indices == skin.mesh.indices);
    }
}

TEST_CASE("At rest the skeleton leaves the skin where it was built", "[creature][skin]")
{
    const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(13);
    const CreatureSkin skin = CreatureSkin::Build(anatomy);
    CreatureRig rig;
    rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
    RigInput input;
    input.dt = 0.0f;
    rig.Update(input);
    std::vector<MeshVertex> posed;
    AABB bounds;
    SkinVertices(skin, rig.Skinning(), posed, bounds);
    // Breathing and a small idle sway move it a little
    float furthest = 0.0f;
    for (size_t v = 0; v < posed.size(); ++v)
    {
        furthest = std::max(furthest, glm::distance(posed[v].position, skin.mesh.vertices[v].position));
    }
    // The arms it carries work a little
    CHECK(furthest < 0.16f);
}

TEST_CASE("Turning on the spot, a creature steps round rather than spinning on planted feet", "[creature][rig]")
{
    const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(13);
    const CreatureSkin skin = CreatureSkin::Build(anatomy);
    CreatureRig rig;
    rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
    const std::vector<CreatureRig::Foot> start = rig.Feet();

    RigInput input;
    input.dt = 1.0f / 60.0f;
    // A small turn
    for (int i = 0; i < 10; ++i)
    {
        input.yaw += 0.01f;
        input.time += input.dt;
        rig.Update(input);
    }
    const CreatureAnatomy::RestPose pose = anatomy.Rest();
    const auto carried = [&](size_t f) { return pose.legs[f].pair->held; };
    for (size_t f = 0; f < start.size(); ++f)
    {
        if (carried(f))
        {
            continue;
        }
        CHECK(glm::distance(rig.Feet()[f].planted, start[f].planted) < 1e-4f);
    }
    // A half turn
    for (int i = 0; i < 180; ++i)
    {
        input.yaw = std::min(input.yaw + 0.03f, glm::pi<float>());
        input.time += input.dt;
        rig.Update(input);
    }
    for (int i = 0; i < 60; ++i)
    {
        input.time += input.dt;
        rig.Update(input);
    }
    for (size_t f = 0; f < start.size(); ++f)
    {
        INFO("foot " << f);
        if (carried(f))
        {
            continue;
        }
        CHECK(glm::distance(rig.Feet()[f].planted, start[f].planted) > 0.05f);
        CHECK(std::abs(std::remainder(rig.Feet()[f].yaw - glm::pi<float>(), glm::two_pi<float>())) < 0.35f);
        CHECK_FALSE(rig.Feet()[f].stepping);
    }
}

TEST_CASE("Walking and running, a creature never has every foot off the ground at once for long: it does not hop", "[creature][rig]")
{
    for (const uint32_t seed : {4u, 11u, 23u, 37u, 58u})
    {
        INFO("seed " << seed);
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        CreatureRig rig;
        rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
        RigInput input;
        input.dt = 1.0f / 60.0f;
        int allUp = 0;
        int frames = 0;
        for (const float speed : {1.2f, 3.5f})
        {
            input.velocity = glm::vec3(0.0f, 0.0f, -speed);
            for (int i = 0; i < 360; ++i)
            {
                input.position += input.velocity * input.dt;
                input.time += input.dt;
                rig.Update(input);
                bool down = false;
                for (const CreatureRig::Foot& foot : rig.Feet())
                {
                    down = down || !foot.stepping;
                }
                allUp += down ? 0 : 1;
                ++frames;
            }
        }
        CHECK(static_cast<float>(allUp) / static_cast<float>(frames) < 0.05f);
    }
}

TEST_CASE("Running, its feet land as far ahead of its hips as they are left behind them", "[creature][rig]")
{
    for (const uint32_t seed : {4u, 7u, 11u, 23u, 31u, 37u, 58u})
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        const CreatureAnatomy::RestPose pose = anatomy.Rest();
        for (const float speed : {1.5f, 3.5f, 6.0f})
        {
            CreatureRig rig;
            rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
            RigInput input;
            input.dt = 1.0f / 60.0f;
            input.velocity = glm::vec3(0.0f, 0.0f, -speed);
            float behind = 0.0f;
            float legs = 0.0f;
            int counted = 0;
            for (int i = 0; i < 480; ++i)
            {
                input.position += input.velocity * input.dt;
                input.time += input.dt;
                rig.Update(input);
                for (size_t f = 0; i > 120 && f < rig.Feet().size(); ++f)
                {
                    const CreatureRig::Foot& foot = rig.Feet()[f];
                    if (!foot.stepping && !foot.reaching)
                    {
                        behind += foot.planted.z - (input.position.z + pose.legs[f].foot.z);
                        legs += pose.legs[f].pair->upper + pose.legs[f].pair->lower;
                        ++counted;
                    }
                }
            }
            REQUIRE(counted > 0);
            INFO("seed " << seed << " at " << speed << " m/s: " << behind / static_cast<float>(counted) << " m behind, legs " << legs / static_cast<float>(counted));
            CHECK(std::abs(behind) < 0.16f * legs);
        }
    }
}

namespace
{
// The first few seeds whose bodies answer to `want`
template <typename Want>
std::vector<uint32_t> SeedsWith(size_t count, const Want& want)
{
    std::vector<uint32_t> seeds;
    for (uint32_t seed = 1; seed < 4000 && seeds.size() < count; ++seed)
    {
        if (want(CreatureAnatomy::FromSeed(seed)))
        {
            seeds.push_back(seed);
        }
    }
    return seeds;
}
} // namespace

TEST_CASE("Asleep, a creature lies on the ground, not over it or in it", "[creature][rig]")
{
    std::vector<uint32_t> seeds = SeedsWith(2, [](const CreatureAnatomy& a) { return a.person; });
    for (const uint32_t seed : SeedsWith(2, [](const CreatureAnatomy& a) { return a.plan == BodyPlan::Biped && !a.person; }))
    {
        seeds.push_back(seed);
    }
    for (const uint32_t seed : SeedsWith(2, [](const CreatureAnatomy& a) { return a.Rest().legs.size() >= 6; }))
    {
        seeds.push_back(seed);
    }
    REQUIRE(seeds.size() >= 5);
    for (const uint32_t seed : seeds)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        CreatureRig rig;
        rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
        RigInput input;
        input.dt = 1.0f / 60.0f;
        input.action = RigAction::Sleep;
        input.actionPhase = 1.0f;
        // Never sunk into it on the way down
        float deepest = 0.0f;
        for (int i = 0; i < 600; ++i)
        {
            input.time += input.dt;
            rig.Update(input);
            for (const int bone : skin.spine)
            {
                deepest = std::min(deepest, rig.Bones()[static_cast<size_t>(bone)][3].y);
            }
        }
        CHECK(deepest >= 0.0f);
        const float hips = rig.Bones()[static_cast<size_t>(skin.pelvis)][3].y;
        const float chest = rig.Bones()[static_cast<size_t>(skin.chest)][3].y;
        std::vector<float> heights;
        float highest = 0.0f;
        for (size_t v = 0; v < skin.weights.size(); v += 5)
        {
            glm::vec3 at(0.0f);
            float onTrunk = 0.0f;
            for (size_t k = 0; k < 4; ++k)
            {
                const int bone = skin.weights[v].bone[k];
                at += skin.weights[v].weight[k] * glm::vec3(rig.Skinning()[static_cast<size_t>(bone)] * glm::vec4(skin.mesh.vertices[v].position, 1.0f));
                onTrunk += std::find(skin.spine.begin(), skin.spine.end(), bone) != skin.spine.end() ? skin.weights[v].weight[k] : 0.0f;
            }
            if (onTrunk > 0.6f)
            {
                heights.push_back(at.y);
            }
            highest = std::max(highest, at.y);
        }
        // Not counting the odd lump on it
        std::sort(heights.begin(), heights.end());
        const float trunk = heights[heights.size() / 50];
        INFO("seed " << seed << ": " << anatomy.Describe() << ", trunk " << trunk << " m off the ground, top " << highest << " m, hips stand at " << anatomy.hipHeight << ", lie at " << hips << " and chest at " << chest);
        CHECK(std::abs(hips - chest) < 0.3f * anatomy.length);
        CHECK(std::abs(trunk) < 0.06f * std::max(anatomy.hipHeight, 0.6f));
        CHECK(highest < anatomy.hipHeight * 1.6f + anatomy.depth);
    }
}

TEST_CASE("Running, turning and stopping, a tail bends in a curve and never folds", "[creature][rig]")
{
    std::vector<uint32_t> seeds = SeedsWith(4, [](const CreatureAnatomy& a) { return a.plan == BodyPlan::Biped && a.tailLength > 0.2f; });
    for (const uint32_t seed : SeedsWith(4, [](const CreatureAnatomy& a) { return a.plan != BodyPlan::Biped && a.tailLength > 0.2f; }))
    {
        seeds.push_back(seed);
    }
    REQUIRE(seeds.size() == 8);
    for (const uint32_t seed : seeds)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        CreatureRig rig;
        rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
        RigInput input;
        input.dt = 1.0f / 60.0f;
        float sharpest = 0.0f;
        int when = 0;
        float low = 1.0e6f;
        float high = -1.0e6f;
        for (int i = 0; i < 600; ++i)
        {
            const float speed = i % 200 < 150 ? 7.0f : 0.0f;
            input.yaw += (i / 60) % 2 == 0 ? 0.03f : -0.03f;
            input.velocity = glm::vec3(std::sin(input.yaw), 0.0f, -std::cos(input.yaw)) * speed;
            input.position += input.velocity * input.dt;
            input.time += input.dt;
            rig.Update(input);
            const float tip = rig.Bones()[static_cast<size_t>(skin.tail.back())][3].y;
            low = i > 60 ? std::min(low, tip) : low;
            high = i > 60 ? std::max(high, tip) : high;
            for (size_t k = 0; k < skin.tail.size(); ++k)
            {
                // Each bone against how it is held on the one before
                const size_t bone = static_cast<size_t>(skin.tail[k]);
                const size_t before = static_cast<size_t>(k == 0 ? skin.pelvis : skin.tail[k - 1]);
                const glm::mat4 rest = skin.bones[before].restInverse * glm::inverse(skin.bones[bone].restInverse);
                const glm::vec3 held = glm::normalize(glm::vec3(rig.Bones()[before] * glm::vec4(glm::vec3(rest[1]), 0.0f)));
                const float bend = std::acos(std::clamp(glm::dot(held, glm::normalize(glm::vec3(rig.Bones()[bone][1]))), -1.0f, 1.0f));
                if (bend > sharpest)
                {
                    sharpest = bend;
                    when = i;
                }
            }
        }
        INFO("seed " << seed << ": " << glm::degrees(sharpest) << " degrees at frame " << when << ", its end between " << low << " and " << high << " m up, " << anatomy.tailLength << " m long");
        CHECK(sharpest < glm::radians(40.0f));
        // Its own swing, and the little the whole body rises and falls
        CHECK(high - low < 0.8f * anatomy.tailLength + 0.05f);
    }
}

TEST_CASE("Badly hurt, it spares one leg, and that one only", "[creature][rig]")
{
    for (const uint32_t seed : {4u, 7u, 11u, 23u, 31u, 58u})
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        const auto shareDown = [&](float hurt)
        {
            CreatureRig rig;
            rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
            RigInput input;
            input.dt = 1.0f / 60.0f;
            input.hurt = hurt;
            input.velocity = glm::vec3(0.0f, 0.0f, -1.5f);
            std::vector<float> down;
            for (int i = 0; i < 900; ++i)
            {
                input.position += input.velocity * input.dt;
                input.time += input.dt;
                rig.Update(input);
                down.resize(rig.Feet().size(), 0.0f);
                for (size_t f = 0; i >= 300 && f < down.size(); ++f)
                {
                    down[f] += rig.Feet()[f].stepping || rig.Feet()[f].reaching ? 0.0f : 1.0f / 600.0f;
                }
            }
            return down;
        };
        const std::vector<float> well = shareDown(0.0f);
        const std::vector<float> hurt = shareDown(1.0f);
        int spared = 0;
        std::string shares;
        for (size_t f = 0; f < well.size(); ++f)
        {
            shares += " foot " + std::to_string(f) + ": down " + std::to_string(well[f]) + " of the time well, " + std::to_string(hurt[f]) + " hurt;";
            spared += hurt[f] < well[f] - 0.1f ? 1 : 0;
        }
        INFO("seed " << seed << shares);
        CHECK(spared == 1);
    }
}

TEST_CASE("Badly hurt and out of the way, it turns its mouth to one of its own legs", "[creature][rig]")
{
    for (const uint32_t seed : {4u, 7u, 11u, 23u, 31u, 58u})
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        const auto nearest = [&](RigAction action)
        {
            CreatureRig rig;
            rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
            RigInput input;
            input.dt = 1.0f / 60.0f;
            input.hurt = 1.0f;
            input.action = action;
            float side = 0.0f;
            for (int i = 0; i < 300; ++i)
            {
                input.time += input.dt;
                input.actionPhase = 0.5f;
                rig.Update(input);
                side = i < 200 ? 0.0f : side + rig.Bite()[3].x / 100.0f;
            }
            return std::abs(side);
        };
        INFO("seed " << seed);
        CHECK(nearest(RigAction::Tend) > nearest(RigAction::None) + 0.03f);
    }
}

TEST_CASE("Walking, feet stay on the ground while planted and keep up with the body", "[creature][rig]")
{
    const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(4);
    const CreatureSkin skin = CreatureSkin::Build(anatomy);
    CreatureRig rig;
    rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
    RigInput input;
    input.dt = 1.0f / 60.0f;
    input.velocity = {0.0f, 0.0f, -2.0f};
    float furthest = 0.0f;
    for (int i = 0; i < 240; ++i)
    {
        input.position += input.velocity * input.dt;
        input.time += input.dt;
        rig.Update(input);
        for (const CreatureRig::Foot& foot : rig.Feet())
        {
            if (!foot.stepping && !foot.reaching)
            {
                CHECK(foot.planted.y == Catch::Approx(0.0f).margin(1e-4));
            }
            furthest = std::max(furthest, glm::length(glm::vec2(foot.planted.x - input.position.x, foot.planted.z - input.position.z)));
        }
    }
    // Eight metres walked, and no foot left more than a body length behind
    CHECK(furthest < anatomy.OverallLength() + 0.5f);
}

TEST_CASE("Creatures carry themselves their own ways: how they walk, stand and are startled", "[creature][rig]")
{
    std::set<int> starts;
    int pacing = 0;
    float lowest = 1.0f;
    float highest = -1.0f;
    float shortest = 9.0f;
    float longest = 0.0f;
    for (uint32_t seed = 1; seed <= 60; ++seed)
    {
        const CreatureManner manner = CreatureManner::FromSeed(seed);
        starts.insert(static_cast<int>(manner.start));
        pacing += manner.paces ? 1 : 0;
        lowest = std::min(lowest, manner.carriage);
        highest = std::max(highest, manner.carriage);
        shortest = std::min(shortest, manner.stepLift);
        longest = std::max(longest, manner.stepLift);
        CHECK(CreatureManner::FromSeed(seed).carriage == manner.carriage);
    }
    CHECK(starts.size() == 4);
    CHECK(pacing > 8);
    CHECK(pacing < 40);
    CHECK(highest - lowest > 0.5f);
    CHECK(longest > shortest * 1.8f);

    // Startled, its head goes somewhere, and it is back as it was within two seconds
    for (uint32_t seed = 1; seed <= 12; ++seed)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        const auto head = [&](bool startled)
        {
            CreatureRig rig;
            rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
            RigInput input;
            input.dt = 1.0f / 60.0f;
            std::vector<glm::vec3> path;
            for (int i = 0; i < 300; ++i)
            {
                if (startled && i == 60)
                {
                    rig.Startle(1.0f);
                }
                input.time += input.dt;
                rig.Update(input);
                path.push_back(glm::vec3(rig.Bones()[static_cast<size_t>(skin.head)][3]));
            }
            return path;
        };
        const std::vector<glm::vec3> calm = head(false);
        const std::vector<glm::vec3> started = head(true);
        float most = 0.0f;
        for (size_t i = 60; i < 130; ++i)
        {
            most = std::max(most, glm::distance(calm[i], started[i]));
        }
        INFO("seed " << seed << " moved " << most);
        CHECK(most > 0.01f * anatomy.OverallLength());
        CHECK(glm::distance(calm.back(), started.back()) < 0.03f * anatomy.OverallLength());
    }
}

TEST_CASE("The head turns towards what it is looking at, within what a neck can do", "[creature][rig]")
{
    const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(13);
    const CreatureSkin skin = CreatureSkin::Build(anatomy);
    CreatureRig rig;
    rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
    RigInput input;
    input.dt = 1.0f / 60.0f;
    input.look = true;
    input.lookAt = {5.0f, 1.0f, -1.0f}; // off to its right
    for (int i = 0; i < 90; ++i)
    {
        input.time += input.dt;
        rig.Update(input);
    }
    CHECK(rig.HeadTurn() > 0.6f);
    CHECK(rig.HeadTurn() < 1.4f);
    input.lookAt = {-5.0f, 1.0f, -1.0f};
    for (int i = 0; i < 90; ++i)
    {
        input.time += input.dt;
        rig.Update(input);
    }
    CHECK(rig.HeadTurn() < -0.6f);
}

TEST_CASE("Up against a wall, a creature turns its head or leans back, and never draws it into its body", "[creature][rig]")
{
    for (uint32_t seed = 1; seed <= 40; ++seed)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        const auto stand = [&](float gap, float& shortest, float& deepest)
        {
            CreatureRig rig;
            rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
            RigInput input;
            input.dt = 1.0f / 60.0f;
            input.look = true;
            float wall = -1.0e6f;
            const auto probe = [&wall](const glm::vec3& from, const glm::vec3& direction, float reach, glm::vec3& hit)
            {
                // A floor, and a wall across its way
                float nearest = reach;
                bool found = false;
                if (direction.y < -1.0e-4f && from.y / -direction.y < nearest && from.y > 0.0f)
                {
                    nearest = from.y / -direction.y;
                    found = true;
                }
                if (direction.z < -1.0e-4f && (from.z - wall) / -direction.z < nearest && from.z > wall)
                {
                    nearest = (from.z - wall) / -direction.z;
                    found = true;
                }
                hit = from + direction * nearest;
                return found;
            };
            input.probe = probe;
            input.headProbe = probe;
            input.lookAt = {0.0f, anatomy.hipHeight, -20.0f};
            for (int i = 0; i < 60; ++i)
            {
                input.time += input.dt;
                rig.Update(input);
            }
            const auto nose = [&] { return glm::vec3(rig.Root() * rig.Bones()[static_cast<size_t>(skin.head)] * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)); };
            const float free = rig.NeckOut();
            // The wall comes up to it slowly, as it would walking up to one
            const float from = nose().z - anatomy.headLength - 0.4f;
            shortest = 1.0f;
            for (int i = 0; i < 240; ++i)
            {
                wall = glm::mix(from, from + gap, std::min(static_cast<float>(i) / 120.0f, 1.0f));
                input.time += input.dt;
                input.position += rig.Shoved() * 3.0f * input.dt;
                rig.Update(input);
                shortest = std::min(shortest, rig.NeckOut() / std::max(free, 0.01f));
            }
            deepest = wall - nose().z;
        };
        float shortest = 1.0f;
        float deepest = 0.0f;
        stand(0.4f + anatomy.headLength * 0.8f, shortest, deepest);
        INFO("seed " << seed << ": its neck at " << shortest << " of its length, the back of its head " << deepest << " m past the wall");
        CHECK(shortest > 0.8f);
        CHECK(deepest < 0.0f);
    }
}

TEST_CASE("Killed, a creature falls as a ragdoll onto the floor and is still hit where it lies", "[creature][ragdoll]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    BuildTestMap(scene, meshes, &physics);
    NavMesh nav;
    REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}));
    Creature creature(scene, meshes, physics, &nav, CreatureTraits::FromSeed(13), {0.0f, 0.0f, 0.0f});
    constexpr float dt = 1.0f / 60.0f;
    for (int i = 0; i < 20; ++i)
    {
        creature.UpdateVisual(dt);
        physics.Step(dt);
    }
    const float standing = glm::vec3(creature.BoneWorld(creature.Skin().chest)[3]).y;
    creature.TakeDamage(1.0e6f, 1, {0.0f, 1.0f, 5.0f}, 1.0f);
    REQUIRE_FALSE(creature.Alive());
    for (int i = 0; i < 240; ++i)
    {
        creature.UpdateVisual(dt);
        physics.Step(dt);
    }
    REQUIRE(creature.Ragdolled());
    const float lying = glm::vec3(creature.BoneWorld(creature.Skin().chest)[3]).y;
    INFO("chest at " << standing << " standing and " << lying << " lying");
    CHECK(lying < standing - 0.2f);
    CHECK(lying > -0.05f); // on the floor, not through it

    // A round aimed at where it lies finds it
    const glm::vec3 chest = glm::vec3(creature.BoneWorld(creature.Skin().chest)[3]);
    const RayHit hit = physics.RayCast(chest + glm::vec3(0.0f, 2.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 2.5f);
    REQUIRE(hit);
    CHECK(creature.Owns(hit.body));
}

TEST_CASE("A round in the head counts for more than one in a hand", "[creature][hitbox]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    Creature creature(scene, meshes, physics, nullptr, CreatureTraits::FromSeed(13), {0.0f, 0.0f, 0.0f});
    creature.UpdateVisual(1.0f / 60.0f);
    physics.Step(1.0f / 60.0f);

    // Straight down onto the skull from above it
    const glm::vec3 head = glm::vec3(creature.BoneWorld(creature.Skin().head)[3]);
    const glm::vec3 skullTop = glm::vec3(creature.BoneWorld(creature.Skin().head) * glm::vec4(0.0f, 0.08f, 0.0f, 1.0f));
    const RayHit hit = physics.RayCast(skullTop + glm::vec3(0.0f, 1.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 3.0f);
    REQUIRE(hit);
    INFO("head at " << head.x << " " << head.y << " " << head.z);
    REQUIRE(creature.Owns(hit.body));
    CHECK(creature.DamageScale(hit.body) > 1.5f);

    const int hand = creature.Skin().limbs.front().end;
    const glm::vec3 wrist = glm::vec3(creature.BoneWorld(hand) * glm::vec4(0.0f, 0.05f, 0.0f, 1.0f));
    const RayHit low = physics.RayCast(wrist + glm::vec3(0.0f, 0.0f, -1.5f), {0.0f, 0.0f, 1.0f}, 1.5f);
    REQUIRE(low);
    REQUIRE(creature.Owns(low.body));
    CHECK(creature.DamageScale(low.body) < 1.0f);
}

TEST_CASE("Every new part of a body's outline turns up, and each makes a sound skin standing on the ground", "[creature][skin]")
{
    // The first seed with each of them, built
    struct Wanted
    {
        const char* name;
        bool (*has)(const CreatureAnatomy&);
    };
    const Wanted wanted[] = {
        {"a fan", [](const CreatureAnatomy& a) { return a.tailEnd == TailEnd::Fan; }},
        {"spikes", [](const CreatureAnatomy& a) { return a.tailEnd == TailEnd::Spikes; }},
        {"tusks", [](const CreatureAnatomy& a) { return a.tusks > 0; }},
        {"quills", [](const CreatureAnatomy& a) { return a.quills > 0; }},
        {"spurs", [](const CreatureAnatomy& a) { return a.spurs; }},
        {"fins", [](const CreatureAnatomy& a) { return a.fins > 0; }},
        {"a belly", [](const CreatureAnatomy& a) { return a.belly > 0.0f; }},
        {"rows of arms", [](const CreatureAnatomy& a) { return a.deformity == Deformity::ManyArms; }},
        {"a swollen body", [](const CreatureAnatomy& a) { return a.deformity == Deformity::Swollen; }},
    };
    for (const Wanted& want : wanted)
    {
        int count = 0;
        uint32_t first = 0;
        for (uint32_t seed = 1; seed <= 1000; ++seed)
        {
            if (want.has(CreatureAnatomy::FromSeed(seed)))
            {
                first = first == 0 ? seed : first;
                ++count;
            }
        }
        INFO(want.name << ": " << count << " in a thousand");
        CHECK(count >= 40);
        REQUIRE(first != 0);
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(first);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        INFO("seed " << first << ": " << anatomy.Describe());
        REQUIRE(skin.weights.size() == skin.mesh.vertices.size());
        CHECK(skin.mesh.TriangleCount() < 40000);
        for (size_t v = 0; v < skin.weights.size(); ++v)
        {
            REQUIRE(skin.weights[v].bone[0] < skin.bones.size());
        }
        CHECK(skin.mesh.ComputeBounds().min.y > -0.06f);
    }
}

TEST_CASE("Rows of arms are never walked on", "[creature][skin]")
{
    int armed = 0;
    for (uint32_t seed = 1; seed <= 400 && armed < 4; ++seed)
    {
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        INFO("seed " << seed << ": " << anatomy.Describe());
        if (anatomy.deformity == Deformity::ManyArms)
        {
            ++armed;
            const auto held = std::count_if(anatomy.legs.begin(), anatomy.legs.end(), [](const LegPair& pair) { return pair.held; });
            CHECK(held >= 2);
            CHECK(anatomy.legs.size() > static_cast<size_t>(held));
        }
    }
    CHECK(armed == 4);
}

TEST_CASE("Walking and running, a foot put down is not lifted again the moment it lands: no skipped steps", "[creature][rig]")
{
    for (const uint32_t seed : {4u, 11u, 23u, 37u, 58u, 71u})
    {
        INFO("seed " << seed);
        const CreatureAnatomy anatomy = CreatureAnatomy::FromSeed(seed);
        const CreatureSkin skin = CreatureSkin::Build(anatomy);
        CreatureRig rig;
        rig.Init(anatomy, skin, glm::vec3(0.0f), 0.0f);
        RigInput input;
        input.dt = 1.0f / 60.0f;
        std::vector<bool> was(rig.Feet().size(), false);
        std::vector<float> landedAt(rig.Feet().size(), -10.0f);
        int skips = 0;
        int steps = 0;
        for (const float speed : {0.8f, 1.6f, 3.0f, 5.0f})
        {
            input.velocity = glm::vec3(0.0f, 0.0f, -speed);
            for (int i = 0; i < 300; ++i)
            {
                input.position += input.velocity * input.dt;
                input.time += input.dt;
                rig.Update(input);
                for (size_t f = 0; f < rig.Feet().size(); ++f)
                {
                    const bool up = rig.Feet()[f].stepping;
                    if (was[f] && !up)
                    {
                        landedAt[f] = input.time;
                    }
                    if (!was[f] && up)
                    {
                        ++steps;
                        skips += input.time - landedAt[f] < 0.05f ? 1 : 0;
                    }
                    was[f] = up;
                }
            }
        }
        INFO(skips << " of " << steps << " steps lifted again within a twentieth of a second of landing");
        CHECK(steps > 20);
        CHECK(skips == 0);
    }
}

TEST_CASE("Some six-legged builds are many-legged runners: four to seven pairs, longer and quicker", "[creature][anatomy]")
{
    int many = 0;
    uint32_t example = 0;
    for (uint32_t r = 1; r <= 200; ++r)
    {
        const uint32_t seed = CreatureSeed::Chosen(r * 2654435761u, ColourFamily::Slate, CreatureSize::Usual, BodyPlan::Hexapod);
        const CreatureAnatomy a = CreatureAnatomy::FromSeed(seed);
        REQUIRE(a.plan == BodyPlan::Hexapod);
        const auto walkedOn = std::count_if(a.legs.begin(), a.legs.end(), [](const LegPair& pair) { return !pair.held; });
        if (walkedOn > 3)
        {
            ++many;
            example = example == 0 ? seed : example;
            CHECK(walkedOn <= 7);
            CHECK(a.Describe().find("many-legged") != std::string::npos);
        }
    }
    INFO("a many-legged seed: " << example);
    CHECK(many > 20);
    CHECK(many < 180);
}

TEST_CASE("A round finds a creature wherever its skin is seen, and nothing past it", "[creature][hits]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    REQUIRE(physics.Init(settings));
    double skinAll = 0.0;
    double skinMissed = 0.0;
    int past = 0;
    int asked = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        const CreatureSkin skin = CreatureSkin::Build(CreatureAnatomy::FromSeed(seed));
        std::vector<BodyHandle> bodies;
        for (size_t b = 0; b < skin.bones.size(); ++b)
        {
            const BodyHandle body = physics.CreateHull(HitPieces(skin.mesh, skin.weights, static_cast<int>(b), 1).front(), Transform{}, BodyMotion::Kinematic, 1000.0f, PhysicsLayer::Hitbox);
            if (body.IsValid())
            {
                bodies.push_back(body);
            }
        }
        physics.OptimizeBroadPhase();
        for (size_t t = 0; t + 2 < skin.mesh.indices.size(); t += 3 * 17)
        {
            const glm::vec3 a = skin.mesh.vertices[skin.mesh.indices[t]].position;
            const glm::vec3 b = skin.mesh.vertices[skin.mesh.indices[t + 1]].position;
            const glm::vec3 c = skin.mesh.vertices[skin.mesh.indices[t + 2]].position;
            const glm::vec3 across = glm::cross(b - a, c - a);
            const float area = glm::length(across) * 0.5f;
            if (area < 1.0e-9f)
            {
                continue;
            }
            const glm::vec3 out = across / (area * 2.0f);
            const glm::vec3 at = (a + b + c) / 3.0f;
            skinAll += area;
            skinMissed += physics.RayCast(at + out * 0.3f, -out, 0.34f) ? 0.0 : area;
        }
        // Past it: from outside its bounds all round, no hit where the skin is well clear
        AABB bounds;
        for (const MeshVertex& vertex : skin.mesh.vertices)
        {
            bounds.Expand(vertex.position);
        }
        const glm::vec3 size = bounds.max - bounds.min;
        for (int u = 0; u < 24; ++u)
        {
            for (int v = 0; v < 24; ++v)
            {
                const glm::vec3 from = bounds.min + glm::vec3(-0.5f, size.y * (static_cast<float>(v) + 0.5f) / 24.0f, size.z * (static_cast<float>(u) + 0.5f) / 24.0f);
                float nearest = 1.0e9f;
                for (const MeshVertex& vertex : skin.mesh.vertices)
                {
                    nearest = std::min(nearest, std::hypot(vertex.position.y - from.y, vertex.position.z - from.z));
                }
                if (nearest > 0.08f)
                {
                    ++asked;
                    past += physics.RayCast(from, glm::vec3(1.0f, 0.0f, 0.0f), size.x + 1.0f) ? 1 : 0;
                }
            }
        }
        for (const BodyHandle body : bodies)
        {
            physics.DestroyBody(body);
        }
    }
    INFO(skinMissed / skinAll << " of the skin not hit; " << past << " of " << asked << " rays past it hit");
    CHECK(skinMissed / skinAll < 0.02);
    CHECK(past < asked / 25);
}
