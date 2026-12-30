#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Primitives.h"
#include "Game/Player/PlayerController.h"
#include "Game/World/PropKit.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace pred;

namespace
{
constexpr float kTick = 1.0f / 60.0f;

Transform At(float x, float y, float z)
{
    Transform transform;
    transform.position = {x, y, z};
    return transform;
}

// A minimal world with flat ground, driven exactly the way Application drives the real one
struct PlayerHarness
{
    PhysicsWorld physics;
    PlayerController player;
    PlayerConfig config;

    PlayerHarness()
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1; // deterministic and cheap for tests
        REQUIRE(physics.Init(settings));
        // Ground slab whose top face is exactly y = 0
        physics.CreateBox({60.0f, 0.5f, 60.0f}, At(0.0f, -0.5f, 0.0f), BodyMotion::Static);
    }

    ~PlayerHarness()
    {
        player.Shutdown();
        physics.Shutdown();
    }

    void AddStaticBox(const glm::vec3& halfExtents, const glm::vec3& centre)
    {
        physics.CreateBox(halfExtents, At(centre.x, centre.y, centre.z), BodyMotion::Static);
    }

    void Spawn(const glm::vec3& position = {0.0f, 0.05f, 0.0f})
    {
        physics.OptimizeBroadPhase();
        REQUIRE(player.Init(physics, config, position));
    }

    void Simulate(const PlayerInput& input, int ticks)
    {
        for (int i = 0; i < ticks; ++i)
        {
            player.Step(input, kTick);
            physics.Step(kTick);
        }
    }

    // Runs until the player is standing on something
    void Settle(int ticks = 30)
    {
        Simulate(PlayerInput{}, ticks);
    }

    const PlayerState& State() const { return player.State(); }
};

PlayerInput ForwardInput()
{
    PlayerInput input;
    input.move = {0.0f, 1.0f};
    return input;
}

} // namespace

TEST_CASE("Player settles on the ground and stays there", "[player]")
{
    PlayerHarness harness;
    harness.Spawn({0.0f, 2.0f, 0.0f});

    harness.Simulate(PlayerInput{}, 120);

    REQUIRE(harness.State().grounded);
    REQUIRE(harness.State().position.y == Catch::Approx(0.0f).margin(0.05));
    REQUIRE(std::abs(harness.State().velocity.y) < 0.5f);
}

TEST_CASE("Player accelerates to the configured speed and stops when input stops", "[player]")
{
    PlayerHarness harness;
    harness.Spawn();
    harness.Settle();

    const float startZ = harness.State().position.z;
    harness.Simulate(ForwardInput(), 90);

    REQUIRE(harness.State().grounded);
    REQUIRE(harness.State().HorizontalSpeed() == Catch::Approx(harness.config.moveSpeed).epsilon(0.06));
    // Yaw 0 faces -Z
    REQUIRE(harness.State().position.z < startZ - 2.0f);

    // Releasing input must bring the player to a stop
    harness.Simulate(PlayerInput{}, 40);
    REQUIRE(harness.State().HorizontalSpeed() < 0.05f);
}

TEST_CASE("Sprinting is faster than walking, and only forwards", "[player]")
{
    PlayerHarness harness;
    harness.Spawn();
    harness.Settle();

    PlayerInput sprintForward = ForwardInput();
    sprintForward.sprint = true;
    harness.Simulate(sprintForward, 120);
    const float forwardSprintSpeed = harness.State().HorizontalSpeed();
    REQUIRE(forwardSprintSpeed == Catch::Approx(harness.config.sprintSpeed).epsilon(0.06));

    // Holding sprint while walking backwards must not grant sprint speed
    PlayerInput sprintBackward;
    sprintBackward.move = {0.0f, -1.0f};
    sprintBackward.sprint = true;
    harness.Simulate(sprintBackward, 120);
    const float backwardSpeed = harness.State().HorizontalSpeed();
    REQUIRE(backwardSpeed < harness.config.moveSpeed);
    REQUIRE(backwardSpeed == Catch::Approx(harness.config.moveSpeed * harness.config.backwardScale)
                                 .epsilon(0.08));
}

TEST_CASE("Jump reaches roughly the configured height and lands again", "[player]")
{
    PlayerHarness harness;
    harness.Spawn();
    harness.Settle();

    const float groundY = harness.State().position.y;

    PlayerInput jump;
    jump.jump = true;
    harness.Simulate(jump, 1);
    REQUIRE(harness.State().jumpedThisTick);

    float peak = groundY;
    PlayerInput idle;
    for (int i = 0; i < 180; ++i)
    {
        harness.Simulate(idle, 1);
        peak = std::max(peak, harness.State().position.y);
        if (harness.State().grounded && i > 10)
        {
            break;
        }
    }

    REQUIRE(peak - groundY == Catch::Approx(harness.config.jumpHeight).epsilon(0.18));
    REQUIRE(harness.State().grounded);
}

TEST_CASE("Jump input is buffered so a slightly early press still fires on landing", "[player]")
{
    PlayerHarness harness;
    harness.Spawn({0.0f, 1.5f, 0.0f});

    // Hold jump the whole way down
    PlayerInput jump;
    jump.jump = true;

    bool jumpedAfterLanding = false;
    for (int i = 0; i < 200; ++i)
    {
        harness.Simulate(jump, 1);
        if (harness.State().jumpedThisTick)
        {
            jumpedAfterLanding = true;
            break;
        }
    }
    REQUIRE(jumpedAfterLanding);
}

TEST_CASE("Crouching shrinks the player and slows them down", "[player]")
{
    PlayerHarness harness;
    harness.Spawn();
    harness.Settle();

    PlayerInput crouchForward = ForwardInput();
    crouchForward.crouchHeld = true;
    harness.Simulate(crouchForward, 90);

    REQUIRE(harness.State().stance == PlayerStance::Crouching);
    REQUIRE_FALSE(harness.State().stanceBlocked);
    REQUIRE(harness.State().HorizontalSpeed() == Catch::Approx(harness.config.crouchSpeed).epsilon(0.08));
    REQUIRE(harness.State().HorizontalSpeed() < harness.config.moveSpeed);

    // Standing up again in the open must succeed
    harness.Simulate(ForwardInput(), 60);
    REQUIRE(harness.State().stance == PlayerStance::Standing);
}

// Prone is shorter than the standing capsule is wide
TEST_CASE("Going prone produces a valid shape and does not abort", "[player][prone]")
{
    PlayerHarness harness;
    harness.Spawn();
    harness.Settle();

    REQUIRE(harness.config.proneHeight < 2.0f * harness.config.radius);

    PlayerInput prone;
    prone.proneHeld = true;
    harness.Simulate(prone, 30);

    REQUIRE(harness.State().stance == PlayerStance::Prone);
    REQUIRE_FALSE(harness.State().stanceBlocked);

    REQUIRE(harness.State().grounded);
    REQUIRE(harness.State().position.y == Catch::Approx(0.0f).margin(0.1));

    PlayerInput proneForward = prone;
    proneForward.move = {0.0f, 1.0f};
    harness.Simulate(proneForward, 90);
    REQUIRE(harness.State().HorizontalSpeed() == Catch::Approx(harness.config.proneSpeed).epsilon(0.15));

    // Back up again in the open
    harness.Simulate(PlayerInput{}, 40);
    REQUIRE(harness.State().stance == PlayerStance::Standing);
}

TEST_CASE("Character shapes stay valid at awkward dimensions", "[player][physics]")
{
    // Every one of these has a height at or below twice the radius
    const float heights[] = {0.60f, 0.50f, 0.40f, 0.30f, 0.10f, 0.02f};

    for (const float height : heights)
    {
        PlayerHarness harness;
        harness.config.proneHeight = height;
        harness.Spawn();
        harness.Settle(10);

        PlayerInput prone;
        prone.proneHeld = true;
        harness.Simulate(prone, 20);

        INFO("prone height " << height);
        REQUIRE(harness.State().stance == PlayerStance::Prone);
        REQUIRE(harness.State().position.y == Catch::Approx(0.0f).margin(0.2));
    }
}

TEST_CASE("Prone is lower and slower than crouching", "[player][prone]")
{
    PlayerHarness harness;
    harness.Spawn();
    harness.Settle();

    PlayerInput crouch;
    crouch.crouchHeld = true;
    crouch.move = {0.0f, 1.0f};
    harness.Simulate(crouch, 90);
    const float crouchSpeed = harness.State().HorizontalSpeed();

    PlayerInput prone;
    prone.proneHeld = true;
    prone.move = {0.0f, 1.0f};
    harness.Simulate(prone, 90);
    const float proneSpeed = harness.State().HorizontalSpeed();

    REQUIRE(proneSpeed < crouchSpeed);
    REQUIRE(harness.config.proneHeight < harness.config.crouchHeight);
}

TEST_CASE("Player cannot stand up under a low ceiling", "[player]")
{
    PlayerHarness harness;
    // A slab spanning y = 1.55 to 1.90, ten metres along +X
    const float gap = (harness.config.crouchHeight + harness.config.standHeight) * 0.5f;
    REQUIRE(gap > harness.config.crouchHeight);
    REQUIRE(gap < harness.config.standHeight);
    harness.AddStaticBox({3.0f, 0.225f, 3.0f}, {10.0f, gap + 0.225f, 0.0f});
    harness.Spawn();
    harness.Settle();

    PlayerInput crouch;
    crouch.crouchHeld = true;
    harness.Simulate(crouch, 20);
    REQUIRE(harness.State().stance == PlayerStance::Crouching);

    // Move under the slab while still crouched
    harness.player.Teleport({10.0f, 0.05f, 0.0f});
    harness.Simulate(crouch, 20);
    REQUIRE(harness.State().stance == PlayerStance::Crouching);

    harness.Simulate(PlayerInput{}, 20);
    REQUIRE(harness.State().stance == PlayerStance::Crouching);
    REQUIRE(harness.State().stanceBlocked);

    // Stepping back into the open, the player stands up on their own
    harness.player.Teleport({0.0f, 0.05f, 0.0f});
    harness.Simulate(PlayerInput{}, 20);
    REQUIRE(harness.State().stance == PlayerStance::Standing);
    REQUIRE_FALSE(harness.State().stanceBlocked);
}

TEST_CASE("Player walks up stairs without jumping", "[player]")
{
    PlayerHarness harness;

    const MeshData stairs = Primitives::Stairs(10, 4.0f, 0.18f, 0.30f);
    Transform stairTransform;
    stairTransform.position = {0.0f, 0.0f, -2.0f};
    stairTransform.rotation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    harness.physics.CreateMeshBody(stairs, stairTransform);

    harness.Spawn();
    harness.Settle();
    const float startY = harness.State().position.y;

    // Track the highest point reached *while still standing on something*
    float highestGroundedY = startY;
    for (int i = 0; i < 180; ++i)
    {
        harness.Simulate(ForwardInput(), 1);
        if (harness.State().grounded)
        {
            highestGroundedY = std::max(highestGroundedY, harness.State().position.y);
        }
    }

    // Ten steps of 0.18 m is 1.8 m of climb
    REQUIRE(highestGroundedY > startY + 1.0f);
}

TEST_CASE("A player walks in upright at the ways into the vehicles", "[player][vehicle]")
{
    struct Way
    {
        const char* name;
        std::vector<glm::vec3> by;
    };
    const Way ways[] = {
        {"vehicle_hauler", {{0.0f, 0.0f, 7.0f}, {0.0f, 1.15f, 3.0f}, {0.0f, 1.15f, 0.0f}, {0.0f, 1.15f, -2.1f}}},
        {"vehicle_crawler", {{0.0f, 0.0f, 6.2f}, {0.0f, 1.15f, 2.2f}, {0.0f, 1.15f, 0.0f}, {0.0f, 1.15f, -2.2f}}},
        {"vehicle_carrier", {{3.2f, 0.0f, -1.7f}, {0.0f, 0.86f, -1.7f}, {0.0f, 0.86f, 2.6f}}},
    };
    for (const Way& way : ways)
    {
        INFO(way.name);
        PlayerHarness harness;
        for (const PropKit::Part& part : PropKit::Find(way.name))
        {
            harness.physics.CreateMeshBody(part.mesh, Transform{});
        }
        harness.Spawn(way.by.front() + glm::vec3(0.0f, 0.05f, 0.0f));
        harness.Settle();
        for (size_t i = 1; i < way.by.size(); ++i)
        {
            const glm::vec3& to = way.by[i];
            for (int tick = 0; tick < 300 && glm::distance(glm::vec2(to.x, to.z), glm::vec2(harness.State().position.x, harness.State().position.z)) > 0.15f; ++tick)
            {
                const glm::vec3 along = to - harness.State().position;
                PlayerInput input = ForwardInput();
                input.yaw = std::atan2(along.x, -along.z);
                harness.Simulate(input, 1);
            }
            const glm::vec3 at = harness.State().position;
            INFO("to " << to.x << " " << to.y << " " << to.z << ", at " << at.x << " " << at.y << " " << at.z);
            CHECK(glm::distance(to, at) < 0.35f);
            CHECK(harness.State().stance == PlayerStance::Standing);
        }
    }
}

TEST_CASE("The eye goes up and down stairs without a jump", "[player]")
{
    for (const bool down : {true, false})
    {
        for (const bool sprint : {false, true})
        {
            for (const float run : {0.26f, 0.30f})
            {
                CAPTURE(down, sprint, run);
                PlayerHarness harness;
                constexpr int kSteps = 22;
                constexpr float kRise = 0.18f;
                const MeshData stairs = Primitives::Stairs(kSteps, 4.0f, kRise, run);
                Transform where;
                where.position = {0.0f, 0.0f, -2.0f};
                where.rotation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
                harness.physics.CreateMeshBody(stairs, where);
                const float top = kSteps * kRise;
                const float far = -2.0f - kSteps * run;
                harness.AddStaticBox({4.0f, 0.1f, 12.0f}, {0.0f, top - 0.1f, far - 12.0f});
                harness.Spawn(down ? glm::vec3(0.0f, top + 0.05f, far - 3.0f) : glm::vec3(0.0f, 0.05f, 1.0f));
                harness.Settle();
                PlayerInput input = ForwardInput();
                input.yaw = down ? glm::pi<float>() : 0.0f;
                input.sprint = sprint;
                constexpr int kFrames = 3; // drawn between two ticks
                float before = 0.0f;
                float fastest = 0.0f;
                float jolt = 0.0f;
                float speedBefore = 0.0f;
                int seen = 0;
                for (int tick = 0; tick < 200; ++tick)
                {
                    harness.Simulate(input, 1);
                    for (int frame = 0; frame < kFrames; ++frame)
                    {
                        harness.player.UpdateView(kTick / kFrames, (static_cast<float>(frame) + 0.5f) / kFrames);
                        const float eye = harness.player.View().eyePosition.y;
                        const float speed = (eye - before) / (kTick / kFrames);
                        if (seen > 1)
                        {
                            fastest = std::max(fastest, std::abs(speed));
                            jolt = std::max(jolt, std::abs(speed - speedBefore));
                        }
                        before = eye;
                        speedBefore = speed;
                        ++seen;
                    }
                }
                CHECK((down ? harness.State().position.y < 0.1f : harness.State().position.y > top - 0.1f));
                CAPTURE(fastest, jolt);
                CHECK(fastest < 6.5f);
                CHECK(jolt < 2.5f);
            }
        }
    }
}

TEST_CASE("Steep slopes are not walkable", "[player]")
{
    PlayerHarness harness;
    harness.config.maxSlopeAngle = 46.0f;

    // A 60 degree ramp, well beyond the walkable limit
    const MeshData ramp = Primitives::Ramp(6.0f, 4.0f, 4.0f * std::tan(glm::radians(60.0f)));
    Transform rampTransform;
    rampTransform.position = {0.0f, 0.0f, -2.0f};
    rampTransform.rotation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    harness.physics.CreateMeshBody(ramp, rampTransform);

    harness.Spawn();
    harness.Settle();
    const float startY = harness.State().position.y;

    harness.Simulate(ForwardInput(), 180);

    // The player should be stopped by it
    REQUIRE(harness.State().position.y < startY + 0.6f);
}

TEST_CASE("Falling far enough causes damage, and a short drop does not", "[player]")
{
    SECTION("short drop is harmless")
    {
        PlayerHarness harness;
        harness.Spawn({0.0f, 1.5f, 0.0f});
        harness.Simulate(PlayerInput{}, 180);
        REQUIRE(harness.State().grounded);
        REQUIRE(harness.State().health == Catch::Approx(100.0f));
        REQUIRE(harness.State().alive);
    }

    SECTION("long drop hurts")
    {
        PlayerHarness harness;
        harness.Spawn({0.0f, 14.0f, 0.0f});
        harness.Simulate(PlayerInput{}, 300);
        REQUIRE(harness.State().grounded);
        REQUIRE(harness.State().health < 100.0f);
        REQUIRE(harness.State().landingImpactSpeed > harness.config.fallDamageMinSpeed);
    }

    SECTION("fall damage can be turned off")
    {
        PlayerHarness harness;
        harness.config.fallDamageEnabled = false;
        harness.Spawn({0.0f, 14.0f, 0.0f});
        harness.Simulate(PlayerInput{}, 300);
        REQUIRE(harness.State().health == Catch::Approx(100.0f));
    }
}

TEST_CASE("Let go of from high up by what held them, somebody is hurt but lives, jumping as they are let go or not", "[player][grab]")
{
    for (const bool jumping : {false, true})
    {
        PlayerHarness harness;
        harness.Spawn({0.0f, 0.05f, 0.0f});
        harness.Simulate(PlayerInput{}, 60);
        REQUIRE(harness.State().grounded);
        for (int i = 0; i < 90; ++i)
        {
            harness.player.Attach({0.0f, static_cast<float>(i) * 0.35f, 0.0f}, 0.0f);
            harness.Simulate(PlayerInput{}, 1);
        }
        harness.player.Detach({0.0f, 31.0f, 0.0f});
        PlayerInput input;
        for (int i = 0; i < 400; ++i)
        {
            input.jump = jumping && i % 12 < 6;
            harness.Simulate(input, 1);
        }
        harness.Simulate(PlayerInput{}, 90);
        INFO("jumping " << jumping << ", health " << harness.State().health);
        CHECK(harness.State().grounded);
        CHECK(harness.State().alive);
        CHECK(harness.State().health >= 64.9f);
        CHECK(harness.State().health < 100.0f);
    }
}

TEST_CASE("Respawn restores health, position and stance", "[player]")
{
    PlayerHarness harness;
    harness.Spawn({0.0f, 20.0f, 0.0f});
    harness.Simulate(PlayerInput{}, 300);
    REQUIRE(harness.State().health < 100.0f);

    harness.player.Respawn({3.0f, 0.05f, 4.0f});
    REQUIRE(harness.State().health == Catch::Approx(100.0f));
    REQUIRE(harness.State().alive);
    REQUIRE(harness.State().stance == PlayerStance::Standing);
    REQUIRE(harness.State().position.x == Catch::Approx(3.0f));
    REQUIRE(harness.State().position.z == Catch::Approx(4.0f));
}

TEST_CASE("Player config selects the right speed for each stance", "[player][config]")
{
    PlayerConfig config;
    REQUIRE(config.SpeedForStance(PlayerStance::Standing, false, false) == config.moveSpeed);
    REQUIRE(config.SpeedForStance(PlayerStance::Standing, true, false) == config.sprintSpeed);
    REQUIRE(config.SpeedForStance(PlayerStance::Standing, false, true) == config.walkSpeed);
    REQUIRE(config.SpeedForStance(PlayerStance::Standing, true, true) == config.walkSpeed);
    // Sprint and walk are meaningless off the feet
    REQUIRE(config.SpeedForStance(PlayerStance::Crouching, true, false) == config.crouchSpeed);
    REQUIRE(config.SpeedForStance(PlayerStance::Prone, true, false) == config.proneSpeed);

    REQUIRE(config.HeightForStance(PlayerStance::Standing) == config.standHeight);
    REQUIRE(config.HeightForStance(PlayerStance::Crouching) == config.crouchHeight);
    REQUIRE(config.HeightForStance(PlayerStance::Prone) == config.proneHeight);
}

TEST_CASE("Player config round-trips through JSON", "[player][config]")
{
    PlayerConfig original;
    original.moveSpeed = 4.25f;
    original.sprintSpeed = 7.5f;
    original.jumpHeight = 1.33f;
    original.crouchHeight = 1.05f;
    original.bobAmount = 0.055f;
    original.fallDamageEnabled = false;

    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / "predation_player_config_test.json";
    REQUIRE(original.SaveToFile(file));

    PlayerConfig loaded;
    REQUIRE(loaded.LoadFromFile(file));
    REQUIRE(loaded.moveSpeed == Catch::Approx(original.moveSpeed));
    REQUIRE(loaded.sprintSpeed == Catch::Approx(original.sprintSpeed));
    REQUIRE(loaded.jumpHeight == Catch::Approx(original.jumpHeight));
    REQUIRE(loaded.crouchHeight == Catch::Approx(original.crouchHeight));
    REQUIRE(loaded.bobAmount == Catch::Approx(original.bobAmount));
    REQUIRE(loaded.fallDamageEnabled == false);

    std::filesystem::remove(file);
}

TEST_CASE("A partial player config overrides only the fields it names", "[player][config]")
{
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / "predation_player_partial_test.json";
    {
        std::ofstream stream(file);
        stream << R"({"speeds": {"sprint": 9.5}})";
    }

    PlayerConfig config;
    const float defaultMove = config.moveSpeed;
    REQUIRE(config.LoadFromFile(file));
    REQUIRE(config.sprintSpeed == Catch::Approx(9.5f));
    REQUIRE(config.moveSpeed == Catch::Approx(defaultMove));

    std::filesystem::remove(file);
}

TEST_CASE("An attached player holds still inside geometry that would push them out", "[player][attach]")
{
    // Hiding in a locker
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);

    PlayerConfig config;
    const float clearance = config.radius * 0.8f;
    physics.CreateBox({0.06f, 1.0f, 0.5f}, Transform{{-clearance, 1.0f, 0.0f}}, BodyMotion::Static);
    physics.CreateBox({0.06f, 1.0f, 0.5f}, Transform{{clearance, 1.0f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 4.0f, 0.0f}));

    const glm::vec3 inside{0.0f, 0.0f, 0.0f};
    player.Attach(inside, 0.0f);
    REQUIRE(player.IsAttached());

    PlayerInput input;
    for (int i = 0; i < 300; ++i)
    {
        player.Step(input, 1.0f / 60.0f);
        physics.Step(1.0f / 60.0f);
    }

    INFO("ended at " << player.State().position.x << ", " << player.State().position.y << ", "
                     << player.State().position.z);
    REQUIRE(glm::length(player.State().position - inside) < 0.001f);
    REQUIRE(glm::length(player.State().velocity) < 0.001f);

    player.Detach({0.0f, 0.0f, -2.0f});
    REQUIRE_FALSE(player.IsAttached());
    for (int i = 0; i < 60; ++i)
    {
        player.Step(input, 1.0f / 60.0f);
        physics.Step(1.0f / 60.0f);
    }
    REQUIRE(player.State().position.z == Catch::Approx(-2.0f).margin(0.1));

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("Mantling climbs the ledges it should and refuses the rest", "[player][mantle]")
{
    // The test map has ledges from 0.3 to 1.8 m for exactly this
    const auto climb = [](float ledgeHeight)
    {
        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
        physics.CreateBox({2.0f, ledgeHeight * 0.5f, 9.0f},
                          Transform{{0.0f, ledgeHeight * 0.5f, -10.0f}}, BodyMotion::Static);
        physics.OptimizeBroadPhase();

        PlayerConfig config;
        PlayerController player;
        REQUIRE(player.Init(physics, config, {0.0f, 0.05f, -0.6f}));

        PlayerInput input;
        input.move = {0.0f, 1.0f}; // forward is -Z at yaw 0, straight at the block

        // Walk into it, then press jump
        for (int i = 0; i < 120; ++i)
        {
            physics.Step(1.0f / 60.0f);
            player.Step(input, 1.0f / 60.0f);
        }
        input.jump = true;
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
        input.jump = false;

        const bool started = player.State().mantling;
        for (int i = 0; i < 180; ++i)
        {
            physics.Step(1.0f / 60.0f);
            player.Step(input, 1.0f / 60.0f);
        }

        const float ended = player.State().position.y;
        player.Shutdown();
        physics.Shutdown();
        return std::make_pair(started, ended);
    };

    SECTION("a knee-high step is walked up, not climbed")
    {
        const auto [started, height] = climb(0.30f);
        INFO("ended at " << height);
        CHECK_FALSE(started);
        CHECK(height > 0.25f); // it still got up there, by stepping
    }

    SECTION("a waist-high ledge is climbed")
    {
        const auto [started, height] = climb(1.00f);
        INFO("ended at " << height);
        CHECK(started);
        CHECK(height > 0.95f);
    }

    SECTION("a chest-high ledge is climbed")
    {
        const auto [started, height] = climb(1.50f);
        INFO("ended at " << height);
        CHECK(started);
        CHECK(height > 1.45f);
    }

    SECTION("a wall above head height is not")
    {
        const auto [started, height] = climb(2.40f);
        INFO("ended at " << height);
        CHECK_FALSE(started);
        CHECK(height < 0.5f);
    }
}

TEST_CASE("A climb takes time and cannot be steered out of", "[player][mantle]")
{
    // The cost of the shortcut is that you are committed
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.CreateBox({2.0f, 0.6f, 2.0f}, Transform{{0.0f, 0.6f, -3.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, -0.6f}));

    PlayerInput input;
    input.move = {0.0f, 1.0f};
    for (int i = 0; i < 120; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }
    input.jump = true;
    physics.Step(1.0f / 60.0f);
    player.Step(input, 1.0f / 60.0f);
    REQUIRE(player.State().mantling);

    // Let go of everything and try to walk backwards out of it
    input.jump = false;
    input.move = {0.0f, -1.0f};

    int ticks = 0;
    float highest = player.State().position.y;
    while (player.State().mantling && ticks < 240)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
        highest = std::max(highest, player.State().position.y);
        ++ticks;
    }

    const float seconds = static_cast<float>(ticks) / 60.0f;
    INFO("climb took " << seconds << " s and reached " << highest);
    CHECK(seconds > 0.2f);
    CHECK(seconds < 1.2f);
    CHECK(highest > 1.15f);

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("You can crouch in the air but not lie down in it", "[player][stance]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {-0.30f, 0.05f, 0.0f}));

    PlayerInput input;
    for (int i = 0; i < 30; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }

    input.jump = true;
    physics.Step(1.0f / 60.0f);
    player.Step(input, 1.0f / 60.0f);
    input.jump = false;

    // A few ticks into the jump, well clear of the floor
    for (int i = 0; i < 8; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }
    REQUIRE_FALSE(player.State().grounded);

    input.crouchHeld = true;
    physics.Step(1.0f / 60.0f);
    player.Step(input, 1.0f / 60.0f);
    CHECK(player.State().stance == PlayerStance::Crouching);

    input.crouchHeld = false;
    input.proneHeld = true;
    physics.Step(1.0f / 60.0f);
    player.Step(input, 1.0f / 60.0f);
    INFO("asked to lie down in the air and got " << PlayerStanceName(player.State().stance));
    CHECK(player.State().stance == PlayerStance::Crouching);

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("A refused stance change says so", "[player][stance]")
{
    // The game keeps its toggle in step with the body by watching this
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    PlayerConfig config;
    // A lintel low enough to crouch under and not to stand under
    const float gap = (config.crouchHeight + config.standHeight) * 0.5f;
    physics.CreateBox({2.0f, 0.2f, 2.0f}, Transform{{0.0f, gap + 0.2f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerController player;
    REQUIRE(player.Init(physics, config, {-0.30f, 0.05f, 0.0f}));

    PlayerInput input;
    input.crouchHeld = true;
    for (int i = 0; i < 30; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }
    REQUIRE(player.State().stance == PlayerStance::Crouching);
    CHECK_FALSE(player.State().stanceBlocked);

    input.crouchHeld = false;
    for (int i = 0; i < 10; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }
    CHECK(player.State().stance == PlayerStance::Crouching);
    CHECK(player.State().stanceBlocked);

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("Sprinting runs out and comes back", "[player][stamina]")
{
    // Running out is the point
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({80.0f, 0.5f, 80.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 30.0f}));

    PlayerInput input;
    input.move = {0.0f, 1.0f};
    input.sprint = true;

    const auto run = [&](int ticks)
    {
        for (int i = 0; i < ticks; ++i)
        {
            physics.Step(1.0f / 60.0f);
            player.Step(input, 1.0f / 60.0f);
        }
    };

    // A moment of sprinting
    run(60);
    const float sprintSpeed = player.State().HorizontalSpeed();
    INFO("sprinting at " << sprintSpeed << " with " << player.State().stamina << " left");
    CHECK(sprintSpeed > config.moveSpeed + 0.5f);
    CHECK(player.State().stamina < 0.95f);

    // Keep going past the end of it
    run(static_cast<int>(config.sprintSeconds * 60.0f) + 60);
    // It hit zero and stopped the sprint
    CHECK(player.State().winded);
    CHECK(player.State().stamina < config.staminaSprintAgain);
    const float windedSpeed = player.State().HorizontalSpeed();
    INFO("winded, moving at " << windedSpeed);
    CHECK(windedSpeed < config.moveSpeed + 0.3f);

    run(30);
    CHECK(player.State().winded);

    // Let go and it comes back
    input.sprint = false;
    input.move = glm::vec2(0.0f);
    run(static_cast<int>((config.staminaRecoverDelay + config.staminaRecoverSeconds) * 60.0f) + 60);
    CHECK(player.State().stamina > 0.95f);
    CHECK_FALSE(player.State().winded);

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("Being hurt slows you down", "[player][injury]")
{
    // Health that does nothing until it reaches zero is an accounting entry
    const auto speedAtHealth = [](float health)
    {
        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        physics.CreateBox({80.0f, 0.5f, 80.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
        physics.OptimizeBroadPhase();

        PlayerConfig config;
        PlayerController player;
        REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 30.0f}));
        player.State().health = health;

        PlayerInput input;
        input.move = {0.0f, 1.0f};
        for (int i = 0; i < 90; ++i)
        {
            physics.Step(1.0f / 60.0f);
            player.Step(input, 1.0f / 60.0f);
        }
        const float speed = player.State().HorizontalSpeed();
        player.Shutdown();
        physics.Shutdown();
        return speed;
    };

    const float healthy = speedAtHealth(100.0f);
    const float grazed = speedAtHealth(70.0f);
    const float badly = speedAtHealth(15.0f);

    INFO("healthy " << healthy << ", grazed " << grazed << ", badly hurt " << badly);
    // Above the threshold a scratch costs nothing
    CHECK(grazed == Catch::Approx(healthy).margin(0.05));
    // Near death it is a limp
    CHECK(badly < healthy * 0.75f);
    CHECK(badly > 0.4f); // still moving, not frozen
}

TEST_CASE("Crouching is never refused by the floor being there", "[player][stance]")
{
    for (int step = 0; step <= 20; ++step)
    {
        const float crouchHeight = 1.00f + 0.04f * static_cast<float>(step);

        PhysicsWorld physics;
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
        physics.OptimizeBroadPhase();

        PlayerConfig config;
        config.crouchHeight = crouchHeight;
        PlayerController player;
        REQUIRE(player.Init(physics, config, {-0.30f, 0.05f, 0.0f}));

        // Settled first, standing
        PlayerInput idle;
        for (int i = 0; i < 180; ++i)
        {
            player.Step(idle, 1.0f / 60.0f);
            physics.Step(1.0f / 60.0f);
        }

        PlayerInput crouch;
        crouch.crouchHeld = true;
        for (int i = 0; i < 30; ++i)
        {
            player.Step(crouch, 1.0f / 60.0f);
            physics.Step(1.0f / 60.0f);
        }

        INFO("crouch height " << crouchHeight);
        CHECK(player.State().stance == PlayerStance::Crouching);
        CHECK_FALSE(player.State().stanceBlocked);

        player.Shutdown();
        physics.Shutdown();
    }
}

TEST_CASE("Standing up is never refused by the floor being there", "[player][stance]")
{
    // The mirror of the crouch case
    for (int step = 0; step <= 12; ++step)
    {
        const float crouchHeight = 1.10f + 0.03f * static_cast<float>(step);

        for (const bool fromProne : {false, true})
        {
            PhysicsWorld physics;
            PhysicsWorld::Settings settings;
            settings.workerThreads = 1;
            REQUIRE(physics.Init(settings));
            physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
            physics.OptimizeBroadPhase();

            PlayerConfig config;
            config.crouchHeight = crouchHeight;
            PlayerController player;
            REQUIRE(player.Init(physics, config, {-0.30f, 0.05f, 0.0f}));

            PlayerInput down;
            down.crouchHeld = !fromProne;
            down.proneHeld = fromProne;
            for (int i = 0; i < 180; ++i)
            {
                player.Step(down, 1.0f / 60.0f);
                physics.Step(1.0f / 60.0f);
            }
            REQUIRE(player.State().stance ==
                    (fromProne ? PlayerStance::Prone : PlayerStance::Crouching));

            PlayerInput up;
            for (int i = 0; i < 120; ++i)
            {
                player.Step(up, 1.0f / 60.0f);
                physics.Step(1.0f / 60.0f);
            }

            INFO("crouch height " << crouchHeight << (fromProne ? ", from prone" : ", from crouch"));
            CHECK(player.State().stance == PlayerStance::Standing);
            CHECK_FALSE(player.State().stanceBlocked);

            player.Shutdown();
            physics.Shutdown();
        }
    }
}

TEST_CASE("The camera is never left inside the world", "[player][camera]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    // A thin wall running along Z
    const float wallFace = 0.36f;
    physics.CreateBox({0.08f, 2.0f, 8.0f}, Transform{{wallFace + 0.08f, 2.0f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    config.leanSideOffset = 0.70f; // twice the capsule radius
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 0.0f}));

    PlayerInput input;
    input.lean = 1.0f; // hard right, which is +X at yaw 0
    for (int i = 0; i < 120; ++i)
    {
        player.Step(input, 1.0f / 60.0f);
        physics.Step(1.0f / 60.0f);
        player.UpdateView(1.0f / 60.0f, 1.0f);
    }

    INFO("eye at x " << player.View().eyePosition.x << ", wall face at " << wallFace);
    CHECK(player.View().eyePosition.x < wallFace);
    // It went as far as it could
    CHECK(player.View().eyePosition.x > 0.15f);
    CHECK(player.State().leanAmount > 0.9f);

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("Leaning in the open still moves the eye", "[player][camera]")
{
    // The guard above must not turn into a lean that does nothing
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 0.0f}));

    PlayerInput input;
    input.lean = 1.0f;
    for (int i = 0; i < 120; ++i)
    {
        player.Step(input, 1.0f / 60.0f);
        physics.Step(1.0f / 60.0f);
        player.UpdateView(1.0f / 60.0f, 1.0f);
    }

    INFO("eye at x " << player.View().eyePosition.x);
    CHECK(player.View().eyePosition.x == Catch::Approx(config.leanSideOffset).margin(0.02));

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("A client does not decide its own health", "[player][net]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({40.0f, 0.5f, 40.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 0.0f}));

    // On its own, damage lands and enough of it is fatal
    player.ApplyDamage(40.0f, "test");
    CHECK(player.State().health == Catch::Approx(60.0f).margin(0.01));
    player.ApplyDamage(100.0f, "test");
    CHECK_FALSE(player.State().alive);

    // As a client, the same damage does nothing at all
    PlayerController joined;
    REQUIRE(joined.Init(physics, config, {0.0f, 0.05f, 0.0f}));
    joined.SetDecidesDamage(false);
    joined.ApplyDamage(1000.0f, "test");
    CHECK(joined.State().health == Catch::Approx(100.0f).margin(0.01));
    CHECK(joined.State().alive);

    physics.Shutdown();
}

TEST_CASE("A climbable ledge behind a wall is not a way through the wall", "[player][mantle]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.CreateBox({6.0f, 1.4f, 0.08f}, Transform{{0.0f, 1.4f, -1.0f}}, BodyMotion::Static);
    // A crate on the far side of it, at a height anybody could climb
    physics.CreateBox({2.0f, 0.5f, 2.0f}, Transform{{0.0f, 0.5f, -3.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 0.4f}));

    PlayerInput input;
    input.move = {0.0f, 1.0f}; // straight at the wall

    bool started = false;
    for (int i = 0; i < 240 && !started; ++i)
    {
        input.jump = i % 20 == 0;
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
        input.jump = false;
        started = player.State().mantling;
    }

    const glm::vec3 ended = player.State().position;
    player.Shutdown();
    physics.Shutdown();

    INFO("the climb " << (started ? "started" : "did not start") << " and the player ended at z "
                      << ended.z << ", with the wall at z -1");
    CHECK_FALSE(started);
    // Still on this side of it
    CHECK(ended.z > -1.0f);
}

TEST_CASE("You cannot lie down in mid air", "[player][stance]")
{
    // Lying down is a thing you do to a floor
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({20.0f, 0.5f, 20.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerConfig config;
    PlayerController player;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 0.0f}));

    PlayerInput input;
    for (int i = 0; i < 30; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }
    REQUIRE(player.State().grounded);

    // Jump, then ask to go prone on the way up
    input.jump = true;
    physics.Step(1.0f / 60.0f);
    player.Step(input, 1.0f / 60.0f);
    input.jump = false;
    input.proneHeld = true;
    for (int i = 0; i < 20; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }

    INFO("airborne at y " << player.State().position.y << " in stance "
                          << PlayerStanceName(player.State().stance));
    REQUIRE_FALSE(player.State().grounded);
    CHECK(player.State().stance != PlayerStance::Prone);

    // It takes on landing, without the key being pressed again
    for (int i = 0; i < 120; ++i)
    {
        physics.Step(1.0f / 60.0f);
        player.Step(input, 1.0f / 60.0f);
    }
    INFO("after landing, stance is " << PlayerStanceName(player.State().stance) << ", desired "
                                     << PlayerStanceName(player.State().desiredStance) << ", blocked "
                                     << player.State().stanceBlocked << ", grounded "
                                     << player.State().grounded << ", y " << player.State().position.y);
    CHECK(player.State().grounded);
    CHECK(player.State().stance == PlayerStance::Prone);

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("A ladder is climbed by walking into it, stepped off at the top, and gone back down", "[player][ladder]")
{
    PlayerHarness harness;
    harness.AddStaticBox({3.0f, 1.8f, 2.5f}, {0.0f, 1.8f, -2.4f});
    std::vector<Ladder> ladders(1);
    ladders[0].foot = {0.0f, 0.0f, 0.1f};
    ladders[0].out = {0.0f, 0.0f, 1.0f};
    ladders[0].height = 3.6f;
    harness.player.SetLadders(&ladders);
    harness.Spawn({0.0f, 0.05f, 1.3f});
    harness.Settle();

    // Facing it and pushing forward
    PlayerInput up = ForwardInput();
    harness.Simulate(up, 30);
    REQUIRE(harness.State().climbing);
    CHECK(harness.State().position.y > 0.3f);
    CHECK(std::abs(harness.State().position.z - (0.1f + harness.config.ladderStandOff)) < 0.1f);
    // All the way, and over the top onto the block
    harness.Simulate(up, 150);
    CHECK_FALSE(harness.State().climbing);
    CHECK_FALSE(harness.State().mantling);
    CHECK(harness.State().position.y > 3.5f);
    CHECK(harness.State().position.z < 0.0f);
    harness.Simulate(PlayerInput{}, 30);
    CHECK(harness.State().position.y > 3.5f); // standing on it

    // Walking back out over its top takes hold of it again
    PlayerInput back = ForwardInput();
    back.yaw = glm::pi<float>();
    back.pitch = glm::radians(-50.0f);
    harness.Simulate(back, 40);
    REQUIRE(harness.State().climbing);
    const float held = harness.State().position.y;
    harness.Simulate(back, 30);
    CHECK(harness.State().climbing);
    CHECK(std::abs(harness.State().position.y - held) < 0.05f);
    PlayerInput down = back;
    down.move = {0.0f, -1.0f};
    harness.Simulate(down, 180);
    CHECK_FALSE(harness.State().climbing);
    CHECK(harness.State().position.y < 0.2f);

    // Let go of halfway up by jumping
    harness.Simulate(up, 20);
    harness.Simulate(up, 60);
    REQUIRE(harness.State().climbing);
    PlayerInput jump = up;
    jump.jump = true;
    harness.Simulate(jump, 1);
    CHECK_FALSE(harness.State().climbing);
    harness.Simulate(PlayerInput{}, 120);
    CHECK(harness.State().grounded);
    CHECK(harness.State().position.y < 0.2f);
    CHECK(harness.State().position.z > 0.5f);
}

TEST_CASE("Walking past a ladder, or backing into it, does not take hold of it", "[player][ladder]")
{
    PlayerHarness harness;
    harness.AddStaticBox({3.0f, 1.8f, 2.5f}, {0.0f, 1.8f, -2.4f});
    std::vector<Ladder> ladders(1);
    ladders[0].foot = {0.0f, 0.0f, 0.1f};
    ladders[0].out = {0.0f, 0.0f, 1.0f};
    harness.player.SetLadders(&ladders);
    harness.Spawn({-2.0f, 0.05f, 0.8f});
    harness.Settle();
    // Along the wall, across the ladder's foot
    PlayerInput past = ForwardInput();
    past.yaw = glm::half_pi<float>();
    harness.Simulate(past, 90);
    CHECK_FALSE(harness.State().climbing);
    CHECK(harness.State().position.x > 1.0f);
}

TEST_CASE("With no weight the floor is pushed off from, and a ceiling takes the gas", "[player][swim]")
{
    PlayerHarness harness;
    // A ceiling five metres up
    harness.AddStaticBox({20.0f, 0.5f, 20.0f}, {0.0f, 5.5f, 0.0f});
    WaterQuery space;
    space.weightless = [](const glm::vec3&) { return true; };
    harness.player.SetWater(&space);
    harness.Spawn();
    harness.Simulate(PlayerInput{}, 10);
    REQUIRE(harness.State().floating);

    // Off the floor and up, though it looks along it, and on no gas
    PlayerInput push;
    push.jump = push.jumpHeld = true;
    harness.Simulate(push, 1);
    push.jump = false;
    CHECK(harness.State().velocity.y > 0.8f);
    bool jetted = false;
    for (int i = 0; i < 40; ++i)
    {
        harness.Simulate(push, 1);
        jetted = jetted || harness.State().jetting;
    }
    CHECK_FALSE(jetted);
    CHECK(harness.State().position.y > 0.8f);

    // Up at the ceiling nothing to push off from, only the gas
    PlayerInput up;
    up.jumpHeld = true;
    harness.Simulate(up, 400);
    CHECK(harness.State().position.y > 3.5f);
    const glm::vec3 held = harness.State().velocity;
    PlayerInput kick;
    kick.jump = true;
    harness.Simulate(kick, 1);
    CHECK(glm::length(harness.State().velocity - held) < 0.5f);
    PlayerInput along;
    along.move = {0.0f, 1.0f};
    harness.Simulate(along, 30);
    CHECK(harness.State().jetting);
}

TEST_CASE("Deep water is swum in: floated at its surface, dived under, swum across, and walked out of", "[player][swim]")
{
    PlayerHarness harness;
    // The floor at y = 0 and water over it to y = 3
    WaterQuery water;
    water.level = 3.0f;
    water.depth = [](const glm::vec3& at) { return at.z < 0.2f ? 3.0f : 1.3f; };
    harness.player.SetWater(&water);
    const float floating = water.level + harness.config.swimEyeAbove - harness.config.swimEyeHeight;
    // Come into it near its top
    harness.Spawn({0.0f, floating - 0.4f, -10.0f});
    harness.Simulate(PlayerInput{}, 240);
    REQUIRE(harness.State().swimming);
    CHECK(harness.State().position.y == Catch::Approx(floating).margin(0.05f));

    // Under, holding the crouch key
    PlayerInput dive;
    dive.crouchDown = true;
    harness.Simulate(dive, 60);
    const float under = harness.State().position.y;
    CHECK(under < floating - 0.8f);
    // Gliding on a little after the key is let go, then still
    harness.Simulate(PlayerInput{}, 60);
    const float glided = harness.State().position.y;
    CHECK(glided > under - 0.6f);
    harness.Simulate(PlayerInput{}, 120);
    CHECK(harness.State().position.y == Catch::Approx(glided).margin(0.05f));
    // Crouch toggled on does not dive
    PlayerInput toggled;
    toggled.crouchHeld = true;
    const float before = harness.State().position.y;
    harness.Simulate(toggled, 60);
    CHECK(harness.State().position.y == Catch::Approx(before).margin(0.05f));
    // Swum the way it looks
    PlayerInput down = ForwardInput();
    down.pitch = -0.8f;
    harness.Simulate(down, 30);
    CHECK(harness.State().position.y < before - 0.3f);
    PlayerInput up = ForwardInput();
    up.pitch = 0.9f;
    const float deeper = harness.State().position.y;
    harness.Simulate(up, 60);
    CHECK(harness.State().position.y > deeper + 0.3f);
    // Held still on the bottom, it stays put
    harness.Simulate(dive, 240);
    const glm::vec3 bottom = harness.State().position;
    harness.Simulate(PlayerInput{}, 120);
    CHECK(glm::length(glm::vec2(harness.State().position.x - bottom.x, harness.State().position.z - bottom.z)) < 0.1f);
    // Up again with jump held
    PlayerInput rise;
    rise.jumpHeld = true;
    harness.Simulate(rise, 300);
    CHECK(harness.State().position.y == Catch::Approx(floating).margin(0.05f));

    // Across it at swimming pace
    PlayerInput across = ForwardInput();
    across.yaw = glm::pi<float>(); // towards +z, the shore
    harness.Simulate(across, 60);
    CHECK(harness.State().HorizontalSpeed() == Catch::Approx(harness.config.swimSpeed).margin(0.2f));

    // Onto the shelf, where it is shallow enough to stand
    harness.AddStaticBox({5.0f, 0.85f, 5.0f}, {0.0f, 0.85f, 5.2f}); // the shelf, its top at y = 1.7
    harness.Simulate(across, 480);
    CAPTURE(harness.State().position.x, harness.State().position.y, harness.State().position.z);
    CHECK_FALSE(harness.State().swimming);
}

TEST_CASE("Up into a moon pool and out of it by its ladder onto the floor", "[player][swim][ladder]")
{
    PlayerHarness harness;
    // A floor 0.3 m thick, its top at y = 2.4, round a hole 2.2 m across
    harness.AddStaticBox({5.0f, 0.15f, 2.0f}, {0.0f, 2.25f, -3.1f});
    harness.AddStaticBox({5.0f, 0.15f, 2.0f}, {0.0f, 2.25f, 3.1f});
    harness.AddStaticBox({2.0f, 0.15f, 1.1f}, {-3.1f, 2.25f, 0.0f});
    harness.AddStaticBox({2.0f, 0.15f, 1.1f}, {3.1f, 2.25f, 0.0f});
    WaterQuery water;
    water.level = 2.05f;
    water.depth = [](const glm::vec3& at)
    {
        const bool hole = std::abs(at.x) < 1.1f && std::abs(at.z) < 1.1f;
        return hole || at.y < 2.05f ? 6.0f : -1.0f;
    };
    harness.player.SetWater(&water);
    // Its ladder down the hole's -z side, out over the water
    std::vector<Ladder> ladders(1);
    ladders[0].foot = {0.0f, 2.4f - 2.7f, -1.1f};
    ladders[0].out = {0.0f, 0.0f, 1.0f};
    ladders[0].height = 2.7f;
    ladders[0].width = 0.55f;
    harness.player.SetLadders(&ladders);
    const float floating = water.level + harness.config.swimEyeAbove - harness.config.swimEyeHeight;
    harness.Spawn({0.0f, floating, 0.5f});
    harness.Simulate(PlayerInput{}, 60);
    REQUIRE(harness.State().swimming);
    // Swum at the ladder
    PlayerInput toward = ForwardInput();
    bool climbed = false;
    for (int tick = 0; tick < 260; ++tick)
    {
        harness.Simulate(toward, 1);
        climbed = climbed || harness.State().climbing;
        if (climbed && !harness.State().climbing && !harness.State().mantling && harness.State().grounded)
        {
            break; // Out, and on its feet
        }
    }
    CHECK(climbed);
    harness.Simulate(PlayerInput{}, 30);
    CAPTURE(harness.State().position.x, harness.State().position.y, harness.State().position.z);
    CHECK_FALSE(harness.State().climbing);
    CHECK_FALSE(harness.State().swimming);
    CHECK(harness.State().position.y > 2.3f);
    CHECK(harness.State().position.z < -1.1f);
}

TEST_CASE("Gone into deep water off a deck over it, the eye falls on into it -- never dropped to the surface in one go", "[player][swim]")
{
    PlayerHarness harness;
    WaterQuery water;
    water.level = 6.0f;
    water.depth = [](const glm::vec3&) { return 8.0f; };
    harness.player.SetWater(&water);
    // Off a deck 0.9 m over the water
    for (const bool jump : {false, true})
    {
        INFO("jump " << jump);
        harness.Spawn({0.0f, water.level + 0.9f, 0.0f});
        harness.player.UpdateView(kTick, 1.0f);
        float eye = harness.player.View().eyePosition.y;
        float worst = 0.0f;
        bool swam = false;
        float lowest = 1.0e9f;
        for (int i = 0; i < 180; ++i)
        {
            PlayerInput input;
            input.jump = jump && i == 0;
            harness.Simulate(input, 1);
            harness.player.UpdateView(kTick, 1.0f);
            const float now = harness.player.View().eyePosition.y;
            worst = std::max(worst, eye - now);
            eye = now;
            swam = swam || harness.State().swimming;
            lowest = std::min(lowest, harness.State().position.y);
        }
        CHECK(swam);
        CHECK(worst < 0.2f);
        CHECK(lowest < water.level - 0.4f);
    }
}

TEST_CASE("Jumped into deep water, the swimmer plunges under with what it came in with and floats back up gently", "[player][swim]")
{
    PlayerHarness harness;
    WaterQuery water;
    water.level = 6.0f;
    water.depth = [](const glm::vec3&) { return 6.0f; };
    harness.player.SetWater(&water);
    const float floating = water.level + harness.config.swimEyeAbove - harness.config.swimEyeHeight;
    // Dropped in from three metres over it
    harness.Spawn({0.0f, water.level + 3.0f, 0.0f});
    float lowest = 1.0e9f;
    for (int i = 0; i < 120; ++i)
    {
        harness.Simulate(PlayerInput{}, 1);
        lowest = std::min(lowest, harness.State().position.y);
    }
    REQUIRE(harness.State().swimming);
    CHECK(lowest < floating - 0.5f);
    float fastest = 0.0f;
    for (int i = 0; i < 360; ++i)
    {
        const float was = harness.State().position.y;
        harness.Simulate(PlayerInput{}, 1);
        fastest = std::max(fastest, (harness.State().position.y - was) / kTick);
    }
    CHECK(harness.State().position.y == Catch::Approx(floating).margin(0.05f));
    CHECK(fastest <= harness.config.swimVerticalSpeed + 0.01f);

    // A short dive, let go
    PlayerInput dive;
    dive.crouchDown = true;
    harness.Simulate(dive, 20);
    REQUIRE(harness.State().position.y < floating - 0.2f);
    REQUIRE(harness.State().position.y > floating - 0.55f);
    fastest = 0.0f;
    harness.Simulate(PlayerInput{}, 10);
    for (int i = 0; i < 240; ++i)
    {
        const float was = harness.State().position.y;
        harness.Simulate(PlayerInput{}, 1);
        fastest = std::max(fastest, (harness.State().position.y - was) / kTick);
    }
    CHECK(fastest < 0.6f);
    CHECK(harness.State().position.y == Catch::Approx(floating).margin(0.05f));
}

TEST_CASE("Swum up onto a step in water that is deep elsewhere -- a flooded basement's stair -- the swimmer stands", "[player][swim]")
{
    PlayerHarness harness;
    WaterQuery water;
    water.level = 3.0f;
    water.depth = [](const glm::vec3&) { return 3.0f; };
    harness.player.SetWater(&water);
    harness.AddStaticBox({5.0f, 1.4f, 30.0f}, {0.0f, 1.4f, 30.2f}); // the landing, its top at y = 2.8
    harness.Spawn({0.0f, 2.5f, -3.0f});
    harness.Simulate(PlayerInput{}, 120);
    REQUIRE(harness.State().swimming);
    PlayerInput across = ForwardInput();
    across.yaw = glm::pi<float>();
    harness.Simulate(across, 480);
    CAPTURE(harness.State().position.y, harness.State().position.z);
    CHECK_FALSE(harness.State().swimming);
    CHECK(harness.State().stance == PlayerStance::Standing);
}

TEST_CASE("Crouching where the water would be over the eye is refused: stood in it, not swum", "[player][swim]")
{
    PlayerHarness harness;
    // Water 1.3 m deep everywhere
    WaterQuery water;
    water.level = 1.3f;
    water.depth = [](const glm::vec3&) { return 1.3f; };
    harness.player.SetWater(&water);
    harness.Spawn();
    harness.Settle();
    REQUIRE_FALSE(harness.State().swimming);

    PlayerInput crouch;
    crouch.crouchHeld = true;
    harness.Simulate(crouch, 60);
    CHECK_FALSE(harness.State().swimming);
    CHECK(harness.State().stance == PlayerStance::Standing);
}

TEST_CASE("Out of the water on your feet, whatever the crouch and prone keys were doing while swimming", "[player][swim]")
{
    PlayerHarness harness;
    // Deep water to z = 0.2, then a shelf a hand under the surface
    WaterQuery water;
    water.level = 3.0f;
    water.depth = [](const glm::vec3& at) { return at.z < 0.2f ? 3.0f : 0.2f; };
    harness.player.SetWater(&water);
    harness.AddStaticBox({5.0f, 1.4f, 30.0f}, {0.0f, 1.4f, 30.2f}); // the shelf, its top at y = 2.8
    harness.Spawn({0.0f, 2.5f, -3.0f});
    harness.Simulate(PlayerInput{}, 120);
    REQUIRE(harness.State().swimming);

    // Swum up onto the shelf with prone held
    PlayerInput across = ForwardInput();
    across.yaw = glm::pi<float>();
    across.proneHeld = true;
    harness.Simulate(across, 480);
    REQUIRE_FALSE(harness.State().swimming);
    CHECK(harness.State().stance == PlayerStance::Standing);
    // Let go and asked for again, it is lying down as ever
    harness.Simulate(ForwardInput(), 10);
    PlayerInput prone;
    prone.proneHeld = true;
    harness.Simulate(prone, 60);
    CHECK(harness.State().stance == PlayerStance::Prone);
}

TEST_CASE("Lying down where the water would be over the eye is refused, never flickering; where it is shallow, allowed", "[player][swim]")
{
    // Water a metre deep everywhere
    PlayerHarness harness;
    WaterQuery water;
    water.level = 1.0f;
    water.depth = [](const glm::vec3&) { return 1.0f; };
    harness.player.SetWater(&water);
    harness.Spawn();
    harness.Settle();
    REQUIRE_FALSE(harness.State().swimming);

    // Prone asked for (held, or toggled on)
    PlayerInput prone;
    prone.proneHeld = true;
    const float eye = harness.player.View().eyePosition.y;
    for (int i = 0; i < 180; ++i)
    {
        harness.Simulate(prone, 1);
        CHECK_FALSE(harness.State().swimming);
        CHECK(harness.State().stance == PlayerStance::Standing);
        CHECK(harness.player.View().eyePosition.y == Catch::Approx(eye).margin(0.02f));
    }

    // In shallows a hand deep
    PlayerHarness shallows;
    WaterQuery puddle;
    puddle.level = 0.1f;
    puddle.depth = [](const glm::vec3&) { return 0.1f; };
    shallows.player.SetWater(&puddle);
    shallows.Spawn();
    shallows.Settle();
    shallows.Simulate(prone, 90);
    CHECK_FALSE(shallows.State().swimming);
    CHECK(shallows.State().stance == PlayerStance::Prone);
}

TEST_CASE("Into a crawlspace under the water and along it, swum, not crawled along its bottom", "[player][swim]")
{
    PlayerHarness harness;
    // Water two metres deep
    WaterQuery water;
    water.level = 2.0f;
    water.depth = [](const glm::vec3&) { return 2.0f; };
    harness.player.SetWater(&water);
    harness.AddStaticBox({5.0f, 0.1f, 30.0f}, {0.0f, 0.95f, 30.5f});
    harness.Spawn({0.0f, 0.0f, -3.0f});
    harness.Simulate(PlayerInput{}, 120);
    REQUIRE(harness.State().swimming);
    // Down and in
    PlayerInput dive = ForwardInput();
    dive.yaw = glm::pi<float>();
    dive.crouchHeld = true;
    dive.pitch = -0.8f;
    harness.Simulate(dive, 240);
    PlayerInput along = ForwardInput();
    along.yaw = glm::pi<float>();
    for (int i = 0; i < 6; ++i)
    {
        harness.Simulate(along, 40);
        CAPTURE(i, harness.State().position.y, harness.State().position.z);
        CHECK(harness.State().swimming);
    }
    CHECK(harness.State().position.z > 3.0f);
    CHECK(harness.State().position.y < 0.85f);
}
