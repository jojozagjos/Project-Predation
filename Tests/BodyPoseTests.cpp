#include "Engine/Animation/IK.h"
#include "Engine/Core/Paths.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/Player/PlayerBody.h"
#include "Game/Player/PlayerController.h"
#include "Game/Player/ViewMotion.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Engine/Assets/ModelAsset.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponDatabase.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

using namespace pred;

// Poses are checked numerically
namespace
{
constexpr float kTick = 1.0f / 60.0f;

float WrapAngle(float radians)
{
    while (radians > glm::pi<float>())
    {
        radians -= glm::two_pi<float>();
    }
    while (radians <= -glm::pi<float>())
    {
        radians += glm::two_pi<float>();
    }
    return radians;
}

// Runs the real controller and feeds its output to the body, with no renderer and no meshes
struct BodyHarness
{
    PhysicsWorld physics;
    Scene scene;
    PlayerBody body;
    PlayerController player;
    PlayerConfig config;
    PlayerInput input;

    // `slopeDegrees` tilts the ground about X
    explicit BodyHarness(float slopeDegrees = 0.0f)
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        Transform ground{{0.0f, -0.5f, 0.0f}};
        if (slopeDegrees != 0.0f)
        {
            ground.rotation =
                glm::angleAxis(glm::radians(slopeDegrees), glm::vec3(1.0f, 0.0f, 0.0f));
        }
        physics.CreateBox({60.0f, 0.5f, 60.0f}, ground, BodyMotion::Static);
        physics.OptimizeBroadPhase();

        body.BuildForSimulation(config);
        REQUIRE(player.Init(physics, config, {0.0f, 0.60f, 0.0f}));
    }

    ~BodyHarness()
    {
        player.Shutdown();
        physics.Shutdown();
    }

    void Tick()
    {
        player.Step(input, kTick);
        physics.Step(kTick);
        player.UpdateView(kTick, 1.0f);
        body.Update(scene, player.State(), player.View(), config, physics, kTick);
    }

    // One rendered frame between simulation steps, the way the game does it
    void Render(float alpha, float dt)
    {
        player.UpdateView(dt, alpha);
        body.Update(scene, player.State(), player.View(), config, physics, dt);
    }

    // Long enough for a stance change or a change of direction to settle
    void Settle(int ticks = 240)
    {
        for (int i = 0; i < ticks; ++i)
        {
            Tick();
        }
    }

    // Changes the tuning in both places it lives
    template <typename Fn>
    void Retune(Fn&& change)
    {
        change(config);
        change(player.Config());
    }

    void SetStance(PlayerStance stance)
    {
        input.crouchHeld = stance == PlayerStance::Crouching;
        input.proneHeld = stance == PlayerStance::Prone;
    }

    void SetTravel(const glm::vec3& direction)
    {
        if (glm::length(direction) < 1e-4f)
        {
            input.move = glm::vec2(0.0f);
            return;
        }
        const glm::vec3 forward{std::sin(input.yaw), 0.0f, -std::cos(input.yaw)};
        const glm::vec3 right{std::cos(input.yaw), 0.0f, std::sin(input.yaw)};
        const glm::vec3 unit = glm::normalize(direction);
        input.move = glm::vec2(glm::dot(unit, right), glm::dot(unit, forward));
    }

    const PlayerState& State() const { return player.State(); }
    const PlayerView& View() const { return player.View(); }

    glm::vec3 Bone(BoneIndex index) const { return body.GetPose().GlobalPosition(index); }
    const HumanoidRig& Rig() const { return body.Rig(); }

    glm::vec3 Local(BoneIndex index) const { return Bone(index) - State().position; }

    float ForwardOf(BoneIndex index) const { return -Local(index).z; }
};

// The carbine the player actually holds, from the files the game reads
void EquipSynthetic(BodyHarness& harness, const WeaponDefinition& weapon)
{
    const ModelAsset model = StarterWeaponModel(weapon);
    harness.body.SetWeaponModelForSimulation(weapon, model);
}

bool LoadShippedCarbine(BodyHarness& harness, WeaponDefinition& definition, ModelAsset& model)
{
    // The model is found by name
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    WeaponDatabase weapons;
    const std::filesystem::path weaponFile =
        std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "weapons.json";
    if (!weapons.LoadFromFile(weaponFile))
    {
        return false;
    }
    const WeaponDefinition* found = weapons.Find("carbine");
    if (found == nullptr)
    {
        return false;
    }
    definition = *found;

    const std::filesystem::path modelFile =
        ModelPath(definition.model);
    if (!model.LoadFromFile(modelFile))
    {
        return false;
    }
    harness.body.SetWeaponModelForSimulation(definition, model);
    return true;
}

} // namespace

TEST_CASE("Standing holds the body upright over the feet", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();

    const glm::vec3 pelvis = harness.Bone(harness.Rig().pelvis);
    const glm::vec3 chest = harness.Bone(harness.Rig().chest);
    const glm::vec3 head = harness.Bone(harness.Rig().head);

    REQUIRE(pelvis.y == Catch::Approx(0.53f * harness.config.standHeight).margin(0.06));
    REQUIRE(chest.y > pelvis.y);
    REQUIRE(head.y > chest.y);

    // Upright means the chest sits essentially over the pelvis
    REQUIRE(std::abs(harness.ForwardOf(harness.Rig().chest) - harness.ForwardOf(harness.Rig().pelvis)) <
            0.08f);
}

TEST_CASE("Crouching lowers the hips and folds the torso forwards, never backwards", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();
    const float standingPelvisY = harness.Bone(harness.Rig().pelvis).y;
    const float standingHeadY = harness.Bone(harness.Rig().head).y;

    harness.SetStance(PlayerStance::Crouching);
    harness.Settle();
    const glm::vec3 pelvis = harness.Bone(harness.Rig().pelvis);
    const glm::vec3 chest = harness.Bone(harness.Rig().chest);
    const glm::vec3 head = harness.Bone(harness.Rig().head);

    // Hips and head both come down
    REQUIRE(pelvis.y < standingPelvisY - 0.15f);
    REQUIRE(head.y < standingHeadY - 0.2f);

    // The torso leans FORWARD over the hips
    REQUIRE(harness.ForwardOf(harness.Rig().chest) > harness.ForwardOf(harness.Rig().pelvis) + 0.04f);
    REQUIRE(head.y > chest.y); // still the right way up

    // Feet stay on the ground and roughly under the body
    for (int side = 0; side < 2; ++side)
    {
        const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);
        INFO("foot side " << side);
        REQUIRE(foot.y == Catch::Approx(harness.Rig().ankleHeight).margin(0.09));
        REQUIRE(std::abs(foot.z - pelvis.z) < 0.45f);
    }
}

TEST_CASE("A prone body holding still still moves", "[body][pose][prone]")
{
    // Every other motion in the pose is scaled by how fast the body is going
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(180);

    // Sampled over a couple of seconds of standing perfectly still
    float lowest = std::numeric_limits<float>::max();
    float highest = -std::numeric_limits<float>::max();
    for (int i = 0; i < 180; ++i)
    {
        harness.Tick();
        const float chest = harness.Bone(harness.Rig().chest).y;
        lowest = std::min(lowest, chest);
        highest = std::max(highest, chest);
    }

    const float breath = highest - lowest;
    INFO("the chest moved " << breath * 1000.0f << " mm while lying still");
    // Enough to see, and nowhere near enough to look like the body is heaving
    CHECK(breath > 0.002f);
    CHECK(breath < 0.05f);
}

TEST_CASE("Prone lays the body flat and face down with the legs trailing behind", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();
    const float standingChestY = harness.Bone(harness.Rig().chest).y;

    harness.SetStance(PlayerStance::Prone);
    harness.Settle();
    const glm::vec3 pelvis = harness.Bone(harness.Rig().pelvis);
    const glm::vec3 chest = harness.Bone(harness.Rig().chest);
    const glm::vec3 head = harness.Bone(harness.Rig().head);

    // Everything comes near the floor
    REQUIRE(pelvis.y < 0.45f);
    REQUIRE(chest.y < 0.55f);
    REQUIRE(chest.y < standingChestY - 0.7f);

    // The spine runs forwards along the ground
    REQUIRE(harness.ForwardOf(harness.Rig().chest) > harness.ForwardOf(harness.Rig().pelvis) + 0.25f);
    REQUIRE(std::abs(chest.y - pelvis.y) < 0.22f);

    // Head ahead of the chest and still off the floor
    REQUIRE(harness.ForwardOf(harness.Rig().head) > harness.ForwardOf(harness.Rig().chest));
    REQUIRE(head.y > 0.05f);

    // Legs trail out behind, near the floor
    for (int side = 0; side < 2; ++side)
    {
        const glm::vec3 knee = harness.Bone(harness.Rig().lowerLeg[side]);
        const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);
        INFO("leg side " << side);
        // Behind the hips
        REQUIRE(-foot.z < harness.ForwardOf(harness.Rig().pelvis) - 0.3f);
        REQUIRE(foot.y < 0.35f);
        REQUIRE(knee.y < 0.5f);
    }
}

TEST_CASE("Arms hang clear of the legs", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();

    for (int side = 0; side < 2; ++side)
    {
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[side]);
        const glm::vec3 knee = harness.Bone(harness.Rig().lowerLeg[side]);
        INFO("side " << side);
        REQUIRE(std::abs(hand.x) > std::abs(knee.x) + 0.04f);
        // On the correct side of the body
        REQUIRE((hand.x < 0.0f) == (knee.x < 0.0f));
    }
}

TEST_CASE("Strafing turns the hips while the torso stays aimed", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();

    // Looking straight down -Z while travelling to the right
    harness.SetTravel(glm::vec3(1.0f, 0.0f, 0.0f));
    harness.Settle(240);

    // The local -Z axis of each bone is where that part of the body faces
    const auto facingOf = [&](BoneIndex bone)
    { return glm::normalize(-glm::vec3(harness.body.GetPose().Global(bone)[2])); };

    const glm::vec3 hips = facingOf(harness.Rig().pelvis);
    const glm::vec3 chest = facingOf(harness.Rig().chest);

    // Hips swing towards the direction of travel, +X
    REQUIRE(hips.x > 0.45f);
    REQUIRE(-chest.z > -hips.z + 0.25f);
    REQUIRE(chest.x < hips.x - 0.25f);
}

TEST_CASE("A planted crawling hand stays put while the body goes over it", "[body][pose][prone]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.input.move = {0.0f, 1.0f};
    harness.Settle(240);

    float handTravel = 0.0f;
    float bodyTravel = 0.0f;
    int plantedSamples = 0;
    glm::vec3 previousHand = harness.Bone(harness.Rig().hand[0]);
    glm::vec3 previousBody = harness.View().renderPosition;
    float lowest = std::numeric_limits<float>::max();
    float highest = -std::numeric_limits<float>::max();
    for (int i = 0; i < 240; ++i)
    {
        harness.Tick();
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[0]);
        lowest = std::min(lowest, hand.y);
        highest = std::max(highest, hand.y);
        previousHand = hand;
        previousBody = harness.View().renderPosition;
    }
    // The hand really does leave the floor and come back
    INFO("the hand swung through " << (highest - lowest) * 1000.0f << " mm of height");
    REQUIRE(highest - lowest > 0.01f);

    const float plantedBelow = lowest + (highest - lowest) * 0.25f;
    previousHand = harness.Bone(harness.Rig().hand[0]);
    previousBody = harness.View().renderPosition;
    for (int i = 0; i < 240; ++i)
    {
        harness.Tick();
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[0]);
        const glm::vec3 body = harness.View().renderPosition;
        if (hand.y <= plantedBelow)
        {
            handTravel += glm::length(glm::vec2(hand.x - previousHand.x, hand.z - previousHand.z));
            bodyTravel += glm::length(glm::vec2(body.x - previousBody.x, body.z - previousBody.z));
            ++plantedSamples;
        }
        previousHand = hand;
        previousBody = body;
    }

    REQUIRE(plantedSamples > 20);
    REQUIRE(bodyTravel > 0.05f);
    INFO("while planted the hand moved " << handTravel << " m and the body moved " << bodyTravel);
    // A hand that is planted is a hand the world is going past
    CHECK(handTravel < bodyTravel * 0.75f);
}

TEST_CASE("Crawling reaches the hands forward and cycles them", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.Settle();

    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));

    // Measured against the shoulder
    float minReach = 1e9f;
    float maxReach = -1e9f;
    float highestHand = -1e9f;
    float minKneeOut = 1e9f;
    float maxKneeOut = -1e9f;

    for (int i = 0; i < 400; ++i)
    {
        harness.Tick();

        const glm::vec3 shoulder = harness.Bone(harness.Rig().shoulder[0]);
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[0]);
        const float reach = shoulder.z - hand.z; // forward is -Z, so positive means out in front
        minReach = std::min(minReach, reach);
        maxReach = std::max(maxReach, reach);
        highestHand = std::max(highestHand, hand.y - harness.State().position.y);

        const glm::vec3 knee = harness.Bone(harness.Rig().lowerLeg[0]);
        const float out = knee.x - harness.State().position.x;
        minKneeOut = std::min(minKneeOut, out);
        maxKneeOut = std::max(maxKneeOut, out);
    }

    REQUIRE(maxReach - minReach > 0.15f);
    // Stay near the ground
    REQUIRE(highestHand < 0.6f);
    // Hands reach out in front of the shoulders
    REQUIRE(maxReach > 0.2f);
    // The knees work sideways as well as backwards
    REQUIRE(maxKneeOut - minKneeOut > 0.08f);
}

TEST_CASE("A hard landing's dip settles even when frames come slowly", "[player][view]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({60.0f, 0.5f, 60.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerController player;
    PlayerConfig config;
    // Dropped from high so it lands hard
    REQUIRE(player.Init(physics, config, {0.0f, 3.0f, 0.0f}));
    PlayerInput input;
    for (int i = 0; i < 120; ++i)
    {
        player.Step(input, kTick);
        physics.Step(kTick);
        // A quarter of a second a frame
        player.UpdateView(0.25f, 1.0f);
        INFO("frame " << i << " eye " << player.View().eyePosition.y);
        REQUIRE(std::abs(player.View().landingDip) <= config.landingDipMax + 1.0e-4f);
    }
    REQUIRE(std::abs(player.View().landingDip) < 0.01f);
}

TEST_CASE("Leaning rolls and shifts the view without moving the feet", "[player][lean]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    physics.CreateBox({60.0f, 0.5f, 60.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
    physics.OptimizeBroadPhase();

    PlayerController player;
    PlayerConfig config;
    REQUIRE(player.Init(physics, config, {0.0f, 0.05f, 0.0f}));

    PlayerInput input;
    for (int i = 0; i < 30; ++i)
    {
        player.Step(input, kTick);
        physics.Step(kTick);
    }
    player.UpdateView(kTick, 1.0f);
    const glm::vec3 uprightEye = player.View().eyePosition;
    const glm::vec3 uprightFeet = player.State().position;

    input.lean = 1.0f;
    for (int i = 0; i < 90; ++i)
    {
        player.Step(input, kTick);
        physics.Step(kTick);
        player.UpdateView(kTick, 1.0f);
    }

    REQUIRE(player.State().leanAmount == Catch::Approx(1.0f).margin(0.05));

    REQUIRE(player.View().eyePosition.x - uprightEye.x > 0.2f);
    REQUIRE(player.View().leanRoll > glm::radians(10.0f));

    const glm::vec3 up = glm::vec3(glm::inverse(player.View().ViewMatrix())[1]);
    INFO("camera up " << up.x << ", " << up.y << ", " << up.z);
    REQUIRE(up.x > 0.15f);
    REQUIRE(up.y > 0.8f);
    // The feet stay put
    REQUIRE(glm::length(player.State().position - uprightFeet) < 0.05f);

    // Releasing returns to upright
    input.lean = 0.0f;
    for (int i = 0; i < 120; ++i)
    {
        player.Step(input, kTick);
        physics.Step(kTick);
    }
    REQUIRE(player.State().leanAmount == Catch::Approx(0.0f).margin(0.05));

    player.Shutdown();
    physics.Shutdown();
}

TEST_CASE("Stance changes blend rather than snapping", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();
    const float standingPelvisY = harness.Bone(harness.Rig().pelvis).y;

    harness.SetStance(PlayerStance::Prone);
    harness.Tick();
    const float afterOneTick = harness.Bone(harness.Rig().pelvis).y;
    REQUIRE(afterOneTick < standingPelvisY);
    REQUIRE(afterOneTick > standingPelvisY - 0.25f);

    // It must actually arrive
    harness.SetStance(PlayerStance::Prone);
    harness.Settle();
    REQUIRE(harness.Bone(harness.Rig().pelvis).y < 0.45f);
}

TEST_CASE("Every stance puts the head on the camera", "[body][pose]")
{
    // The whole first-person body rests on this
    const PlayerStance stances[] = {PlayerStance::Standing, PlayerStance::Crouching, PlayerStance::Prone};
    for (const PlayerStance stance : stances)
    {
        BodyHarness harness;
        harness.SetStance(stance);
        harness.Settle();

        const glm::vec3 head = harness.Bone(harness.Rig().head);
        const glm::vec3 pelvis = harness.Bone(harness.Rig().pelvis);
        const glm::vec3 eye = harness.View().eyePosition;

        INFO("stance " << PlayerStanceName(stance) << " eye " << harness.View().eyeHeight << " head "
                       << head.y << " pelvis " << pelvis.y);
        REQUIRE(std::abs(head.y - (eye.y - 0.085f)) < 0.01f);
        // Crouching is the exception, and deliberately
        const float expected =
            stance == PlayerStance::Crouching ? harness.body.Tuning().crouchBodyForward - 0.070f : 0.070f;
        REQUIRE(glm::length(glm::vec2(head.x - eye.x, head.z - eye.z)) ==
                Catch::Approx(expected).margin(0.012));

        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);
            INFO("foot side " << side << " at " << foot.y);
            REQUIRE(foot.y < harness.Rig().ankleHeight + 0.12f);
        }
    }
}

TEST_CASE("The head stays on the camera through every direction of travel", "[body][pose]")
{
    struct Case
    {
        const char* name;
        glm::vec3 velocity;
    };
    const Case cases[] = {{"strafe right", {4.0f, 0.0f, 0.0f}},
                          {"strafe left", {-4.0f, 0.0f, 0.0f}},
                          {"backwards", {0.0f, 0.0f, 4.0f}},
                          {"forwards", {0.0f, 0.0f, -4.0f}}};

    for (const Case& testCase : cases)
    {
        BodyHarness harness;
        harness.SetStance(PlayerStance::Standing);
    harness.Settle();
        harness.SetTravel(testCase.velocity);
        harness.SetStance(PlayerStance::Standing);
    harness.Settle(120);

        const glm::vec3 head = harness.Bone(harness.Rig().head);
        const glm::vec3 eye = harness.View().eyePosition;
        const float horizontal = glm::length(glm::vec2(head.x - eye.x, head.z - eye.z));
        INFO(testCase.name << ": head at " << head.x << ", " << head.y << ", " << head.z
                           << ", horizontally " << horizontal << " m from the eye");
        // The head sits a fixed distance behind the eye
        REQUIRE(horizontal == Catch::Approx(0.070f).margin(0.012));
        REQUIRE(std::abs(head.y - (eye.y - 0.085f)) < 0.01f);
    }
}

TEST_CASE("Walking backwards keeps the body facing the way the player looks", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle();
    harness.SetTravel(glm::vec3(0.0f, 0.0f, 4.0f)); // straight backwards
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(240);

    const auto facingOf = [&](BoneIndex bone)
    { return glm::normalize(-glm::vec3(harness.body.GetPose().Global(bone)[2])); };

    // The hips still point roughly where the player is looking
    REQUIRE(-facingOf(harness.Rig().pelvis).z > 0.5f);
    REQUIRE(-facingOf(harness.Rig().chest).z > 0.8f);
}

TEST_CASE("A foot on the ground stays where it is put", "[body][gait]")
{
    // The single thing that separates a walk from a skate
    struct Case
    {
        const char* name;
        glm::vec3 velocity;
    };
    const Case cases[] = {{"forwards", {0.0f, 0.0f, -3.4f}},
                          {"backwards", {0.0f, 0.0f, 3.4f}},
                          {"strafe right", {3.4f, 0.0f, 0.0f}},
                          {"diagonal", {2.4f, 0.0f, -2.4f}}};

    for (const Case& testCase : cases)
    {
        BodyHarness harness;
        harness.SetStance(PlayerStance::Standing);
    harness.Settle();
        harness.SetTravel(testCase.velocity);
        harness.SetStance(PlayerStance::Standing);
    harness.Settle(90); // let the gait reach a steady state

        const float bodyStep = glm::length(glm::vec2(testCase.velocity.x, testCase.velocity.z)) * kTick;

        // Only the ticks where the foot is actually touching the ground count
        std::vector<float> slips;
        glm::vec3 previous = harness.Bone(harness.Rig().foot[0]);
        for (int i = 0; i < 240; ++i)
        {
            harness.Tick();
            const glm::vec3 current = harness.Bone(harness.Rig().foot[0]);
            if (current.y - harness.State().position.y < harness.Rig().ankleHeight + 0.02f)
            {
                slips.push_back(glm::length(glm::vec2(current.x - previous.x, current.z - previous.z)));
            }
            previous = current;
        }

        REQUIRE(slips.size() > 60); // a foot that is never down is not walking
        std::sort(slips.begin(), slips.end());
        const float median = slips[slips.size() / 2];

        INFO(testCase.name << ": median movement of a planted foot " << median
                           << " m/tick against a body step of " << bodyStep);
        REQUIRE(median < bodyStep * 0.15f);
    }
}

TEST_CASE("Feet stop at a wall instead of climbing it", "[body][gait]")
{
    BodyHarness harness;
    harness.physics.CreateBox({4.0f, 1.6f, 0.2f}, Transform{{0.0f, 1.6f, -1.0f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.SetStance(PlayerStance::Standing);
    harness.Settle(60);
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f)); // straight at it
    harness.Settle(180);

    constexpr float kWallFace = -0.8f;
    for (int i = 0; i < 120; ++i)
    {
        harness.Tick();
        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);
            INFO("foot " << side << " at " << foot.x << ", " << foot.y << ", " << foot.z);
            // Never standing part way up the wall
            REQUIRE(foot.y < harness.State().position.y + 0.5f);
            // Never inside or beyond it
            REQUIRE(foot.z > kWallFace);
        }
    }

    // The player really did reach the wall, or the test proved nothing
    REQUIRE(harness.State().position.z < 0.0f);
}

TEST_CASE("Airborne legs stop reaching for a floor that is not there", "[body][gait]")
{
    // Off the ground, the ground trace can be metres below
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(60);

    const float legSpan = harness.Rig().upperLegLength + harness.Rig().lowerLegLength;

    // Straight up, well clear of the ground
    harness.player.Teleport({0.0f, 3.0f, 0.0f});
    harness.input.jump = true;
    harness.Settle(20);
    harness.input.jump = false;
    harness.Settle(20);

    REQUIRE_FALSE(harness.State().grounded);

    const glm::vec3 hip = harness.Bone(harness.Rig().upperLeg[0]);
    const glm::vec3 foot = harness.Bone(harness.Rig().foot[0]);
    const float drop = hip.y - foot.y;
    INFO("hip " << hip.y << " foot " << foot.y << " drop " << drop << " of a " << legSpan << " leg");

    REQUIRE(drop < legSpan * 0.97f);
    // The foot is nowhere near the floor
    REQUIRE(foot.y > 1.5f);
}

TEST_CASE("Turning on the spot leaves the body where it is", "[body][pose]")
{
    // In first person you look down and see your own body
    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(120);

    const glm::vec3 start = harness.Local(harness.Rig().pelvis);
    float worst = 0.0f;

    // A full turn, at a speed a mouse can easily produce
    for (int i = 0; i < 240; ++i)
    {
        harness.input.yaw = WrapAngle(harness.input.yaw + glm::radians(1.5f));
        harness.Tick();
        const glm::vec3 pelvis = harness.Local(harness.Rig().pelvis);
        worst = std::max(worst, glm::length(glm::vec2(pelvis.x - start.x, pelvis.z - start.z)));
    }

    INFO("worst horizontal drift of the hips " << worst << " m");
    REQUIRE(worst < 0.16f);
}

TEST_CASE("The trigger hand keeps hold of the weapon while crawling", "[body][pose]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};

    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);
    EquipSynthetic(harness, weapon);
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(180);

    const glm::vec3 hand = harness.Bone(harness.Rig().hand[1]);
    const glm::vec3 muzzle = harness.body.MuzzlePoint();
    const glm::vec3 grip = harness.body.WeaponOrigin();
    INFO("right hand " << hand.x << ", " << hand.y << ", " << hand.z << "  grip " << grip.x << ", "
                       << grip.y << ", " << grip.z);
    REQUIRE(glm::distance(hand, grip) < 0.12f);

    // The weapon is out in front
    INFO("muzzle " << muzzle.x << ", " << muzzle.y << ", " << muzzle.z);
    REQUIRE(muzzle.z < grip.z);
}

TEST_CASE("The arms hang from the shoulders, not from the middle of the ribcage", "[body][pose]")
{
    // Standard anthropometry, as fractions of standing height
    BodyHarness harness;
    harness.Settle(120);

    const float height = harness.config.standHeight;
    const float feet = harness.State().position.y;

    for (int side = 0; side < 2; ++side)
    {
        const float shoulder =
            (harness.Bone(harness.Rig().shoulder[static_cast<size_t>(side)]).y - feet) / height;
        INFO("side " << side << " shoulder at " << shoulder << " of standing height");
        CHECK(shoulder > 0.79f);
        CHECK(shoulder < 0.85f);
    }

    const float neck = (harness.Bone(harness.Rig().neck).y - feet) / height;
    INFO("neck base at " << neck);
    CHECK(neck > 0.80f);
    CHECK(neck < 0.87f);

    // The shoulder sits below the base of the neck, never above it
    CHECK(harness.Bone(harness.Rig().shoulder[0]).y < harness.Bone(harness.Rig().neck).y);

    // Below the chin
    CHECK(harness.Bone(harness.Rig().neck).y < harness.Bone(harness.Rig().head).y);
}

TEST_CASE("Crawling backwards keeps the body facing forward", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(300);

    const float facingBefore = harness.body.BodyYaw();

    // Push straight backwards for two seconds
    harness.input.move = {0.0f, -1.0f};
    harness.Settle(120);

    const float turned = std::abs(WrapAngle(harness.body.BodyYaw() - facingBefore));
    INFO("body turned " << glm::degrees(turned) << " degrees while backing up");
    CHECK(turned < glm::radians(25.0f));

    // It really did move backwards
    CHECK(harness.State().position.z > 0.15f);
}

TEST_CASE("The crawl cycle runs backwards when you back up", "[body][pose]")
{
    const auto handTravel = [](float forward)
    {
        BodyHarness harness;
        harness.SetStance(PlayerStance::Prone);
        harness.Settle(300);
        harness.input.move = {0.0f, forward};
        harness.Settle(40);

        // Which way the left hand goes, along the body, while it is lifted
        std::vector<glm::vec3> hands;
        std::vector<glm::vec3> shoulders;
        for (int i = 0; i < 240; ++i)
        {
            harness.Settle(1);
            hands.push_back(harness.Bone(harness.Rig().hand[0]));
            shoulders.push_back(harness.Bone(harness.Rig().shoulder[0]));
        }
        float lowest = hands.front().y;
        for (const glm::vec3& hand : hands)
        {
            lowest = std::min(lowest, hand.y);
        }
        float reach = 0.0f;
        for (size_t i = 1; i < hands.size(); ++i)
        {
            const float along = -((hands[i].z - shoulders[i].z) - (hands[i - 1].z - shoulders[i - 1].z));
            reach += (hands[i].y - lowest) * along;
        }
        return reach;
    };

    const float forwards = handTravel(1.0f);
    const float backwards = handTravel(-1.0f);
    INFO("lifted hand swept " << forwards << " crawling forwards and " << backwards << " backing up");
    CHECK(std::abs(forwards) > 1e-6f);
    CHECK(std::abs(backwards) > 1e-6f);
    CHECK(forwards * backwards < 0.0f);
}

TEST_CASE("The trigger hand stays on the weapon through a reload", "[body][pose][weapon]")
{
    // Writing a bone's global transform rebuilds every bone after it
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_carbine";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);
    harness.Settle(120);

    float worst = 0.0f;
    float worstAt = 0.0f;
    for (int step = 0; step <= 20; ++step)
    {
        PlayerBody::WeaponPose pose;
        pose.reloading = true;
        pose.reload = static_cast<float>(step) / 20.0f;
        harness.body.SetWeaponPose(pose);
        harness.Tick();

        const glm::vec3 hand = harness.Bone(harness.Rig().hand[1]); // right, the trigger hand
        const float distance = glm::length(hand - harness.body.WeaponOrigin());
        if (distance > worst)
        {
            worst = distance;
            worstAt = pose.reload;
        }
    }

    INFO("trigger hand was " << worst << " m from the grip, worst at reload " << worstAt);
    CHECK(worst < 0.20f);
}

TEST_CASE("A dead body falls over and keeps its bones the length they were", "[body][ragdoll]")
{
    BodyHarness harness;
    harness.Settle(120);

    // Bone lengths before
    std::vector<float> before;
    for (int i = 0; i < harness.body.GetSkeleton().BoneCount(); ++i)
    {
        const BoneIndex bone = static_cast<BoneIndex>(i);
        const BoneIndex parent = harness.body.GetSkeleton().GetBone(bone).parent;
        before.push_back(parent == kInvalidBone
                             ? 0.0f
                             : glm::distance(harness.Bone(bone), harness.Bone(parent)));
    }

    const float headBefore = harness.Bone(harness.Rig().head).y;
    harness.body.Collapse(glm::vec3(0.0f, 1.0f, -6.0f));
    CHECK(harness.body.IsCollapsed());

    for (int i = 0; i < 240; ++i)
    {
        harness.Tick();
    }

    // It went down
    const float headAfter = harness.Bone(harness.Rig().head).y;
    INFO("head fell from " << headBefore << " to " << headAfter);
    CHECK(headAfter < headBefore - 0.6f);

    // It did not sink through the floor
    CHECK(headAfter > harness.State().position.y - 0.2f);

    float worstStretch = 0.0f;
    for (int i = 0; i < harness.body.GetSkeleton().BoneCount(); ++i)
    {
        const BoneIndex bone = static_cast<BoneIndex>(i);
        const BoneIndex parent = harness.body.GetSkeleton().GetBone(bone).parent;
        if (parent == kInvalidBone || before[static_cast<size_t>(i)] < 1e-3f)
        {
            continue;
        }
        const float now = glm::distance(harness.Bone(bone), harness.Bone(parent));
        worstStretch = std::max(worstStretch, std::abs(now - before[static_cast<size_t>(i)]));
    }
    INFO("worst bone length change " << worstStretch << " m");
    CHECK(worstStretch < 0.02f);
}

TEST_CASE("A ragdoll settles instead of being simulated for ever", "[body][ragdoll]")
{
    BodyHarness harness;
    harness.Settle(120);
    harness.body.Collapse(glm::vec3(0.0f, 0.0f, -3.0f));

    for (int i = 0; i < 600 && !harness.body.GetRagdoll().Settled(); ++i)
    {
        harness.Tick();
    }
    INFO("settled after " << harness.body.GetRagdoll().Age() << " seconds");
    CHECK(harness.body.GetRagdoll().Settled());
    CHECK(harness.body.GetRagdoll().Age() < 8.0f);
}

TEST_CASE("A body goes down the way it was hit", "[body][ragdoll]")
{
    // Forward is -Z, so a round from in front drives the body backwards
    const auto fallDirection = [](const glm::vec3& impulse)
    {
        BodyHarness harness;
        harness.Settle(120);
        const glm::vec3 start = harness.Bone(harness.Rig().chest);
        harness.body.Collapse(impulse);
        for (int i = 0; i < 120; ++i)
        {
            harness.Tick();
        }
        return harness.Bone(harness.Rig().chest) - start;
    };

    const glm::vec3 pushedBack = fallDirection(glm::vec3(0.0f, 1.0f, 8.0f));
    const glm::vec3 pushedForward = fallDirection(glm::vec3(0.0f, 1.0f, -8.0f));
    INFO("back " << pushedBack.z << ", forward " << pushedForward.z);
    CHECK(pushedBack.z > 0.15f);
    CHECK(pushedForward.z < -0.15f);
}

TEST_CASE("The drawn skull sits over the neck, not behind it", "[body][pose]")
{
    BodyHarness harness;
    harness.Settle(180);

    const glm::vec3 skull = harness.body.DebugSkullCentre();
    const glm::vec3 neck = harness.Bone(harness.Rig().neck);
    const float behind = skull.z - neck.z; // forward is -Z, so positive is behind

    INFO("skull is " << behind << " m behind the neck, " << (skull.y - neck.y) << " m above it");
    CHECK(std::abs(behind) < 0.02f);
    // Above it, because that is where a head goes
    CHECK(skull.y > neck.y);
}

TEST_CASE("A prone body turned right round shuffles after you without flipping", "[body][pose]")
{
    // Rolling onto your back is gone
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(300);

    const auto chestFacing = [&]
    { return glm::normalize(-glm::vec3(harness.body.GetPose().Global(harness.Rig().chest)[2])); };
    const auto headFacing = [&]
    { return glm::normalize(-glm::vec3(harness.body.GetPose().Global(harness.Rig().head)[2])); };

    glm::vec3 previousChest = chestFacing();
    glm::vec3 previousHead = headFacing();
    float worstChestStep = 0.0f;
    float worstHeadStep = 0.0f;

    for (int i = 0; i < 400; ++i)
    {
        harness.input.yaw = WrapAngle(harness.input.yaw + glm::radians(120.0f) * kTick);
        harness.Tick();
        worstChestStep = std::max(worstChestStep, glm::distance(chestFacing(), previousChest));
        worstHeadStep = std::max(worstHeadStep, glm::distance(headFacing(), previousHead));
        previousChest = chestFacing();
        previousHead = headFacing();
    }

    INFO("worst single-tick change: chest " << worstChestStep << ", head " << worstHeadStep);
    // A flip is a change of about two units in one tick
    CHECK(worstChestStep < 0.15f);
    CHECK(worstHeadStep < 0.15f);
}

TEST_CASE("A prone body ends up facing where you turned", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(300);

    const float before = harness.body.BodyYaw();
    harness.input.yaw = WrapAngle(before + glm::radians(150.0f));
    harness.Settle(400);

    const float turned = WrapAngle(harness.body.BodyYaw() - before);
    INFO("body turned " << glm::degrees(turned) << " degrees");
    // It shuffles round to within the slack it is allowed to leave
    CHECK(turned > glm::radians(60.0f));
    CHECK(turned < glm::radians(160.0f));
}

TEST_CASE("The torso sits behind the eye, the way a chest sits behind a face", "[body][pose]")
{
    BodyHarness harness;
    harness.Settle(180);

    const glm::vec3 eye = harness.View().eyePosition;
    const glm::vec3 chest = harness.Bone(harness.Rig().chest);
    const glm::vec3 pelvis = harness.Bone(harness.Rig().pelvis);

    // Forward is -Z at yaw 0
    INFO("chest is " << (chest.z - eye.z) << " m behind the eye, pelvis " << (pelvis.z - eye.z));
    CHECK(chest.z - eye.z > 0.04f);
    CHECK(chest.z - eye.z < 0.18f);
    CHECK(pelvis.z - eye.z > 0.04f);
}

TEST_CASE("Turning your head does not drag the body sideways", "[body][pose]")
{
    // The reason the eye offset is measured along the body and not the view
    BodyHarness harness;
    harness.Settle(180);
    const glm::vec3 before = harness.Bone(harness.Rig().pelvis);

    // Look ninety degrees to the side, slowly, without moving
    for (int i = 0; i < 90; ++i)
    {
        harness.input.yaw = glm::radians(static_cast<float>(i));
        harness.Tick();
    }

    const glm::vec3 after = harness.Bone(harness.Rig().pelvis);
    const float drift = glm::length(glm::vec2(after.x - before.x, after.z - before.z));
    INFO("pelvis drifted " << drift << " m while looking around");
    CHECK(drift < 0.09f);
}

TEST_CASE("Climbing puts both hands on the ledge", "[body][pose][mantle]")
{
    // The only part of a climb you can see from inside it
    BodyHarness harness;
    harness.Settle(120);

    // Drive a climb directly
    PlayerState& state = const_cast<PlayerState&>(harness.State());
    const glm::vec3 from = state.position;
    const glm::vec3 to = from + glm::vec3(0.0f, 1.0f, -0.9f);
    state.mantling = true;
    state.mantleTime = 0.0f;
    state.mantleDuration = 0.7f;
    state.mantleFrom = from;
    state.mantleTo = to;
    const glm::vec3 edge = from + glm::vec3(0.0f, 1.0f, -0.35f);
    state.mantleEdge = edge;

    float closest = 100.0f;
    for (int i = 0; i < 20; ++i)
    {
        state.mantleTime = 0.7f * 0.3f; // early, while the hands are taking the weight
        harness.body.Update(harness.scene, state, harness.View(), harness.config, harness.physics,
                            kTick);
        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 hand = harness.Bone(harness.Rig().hand[side]);
            closest = std::min(closest, glm::length(glm::vec2(hand.y - edge.y, hand.z - edge.z)));
        }
    }

    INFO("nearest hand came within " << closest << " m of the ledge edge");
    CHECK(closest < 0.35f);
}

TEST_CASE("A ragdoll keeps its shape instead of folding into a knot", "[body][ragdoll]")
{
    // Distance constraints alone let a body fold through itself
    BodyHarness harness;
    harness.Settle(120);

    const float standingSpan =
        glm::distance(harness.Bone(harness.Rig().head), harness.Bone(harness.Rig().foot[0]));

    harness.body.Collapse(glm::vec3(0.0f, 1.0f, -5.0f));
    for (int i = 0; i < 420; ++i)
    {
        harness.Tick();
    }

    // Head to foot
    const float span =
        glm::distance(harness.Bone(harness.Rig().head), harness.Bone(harness.Rig().foot[0]));
    INFO("standing span " << standingSpan << ", settled span " << span);
    CHECK(span > standingSpan * 0.62f);

    // Joints still open
    for (int side = 0; side < 2; ++side)
    {
        const float knee = glm::distance(harness.Bone(harness.Rig().upperLeg[side]),
                                         harness.Bone(harness.Rig().foot[side]));
        const float elbow = glm::distance(harness.Bone(harness.Rig().shoulder[side]),
                                          harness.Bone(harness.Rig().hand[side]));
        INFO("side " << side << " hip to ankle " << knee << ", shoulder to hand " << elbow);
        CHECK(knee > 0.45f);
        CHECK(elbow > 0.28f);
    }

    // The torso has not concertinaed
    const float torso =
        glm::distance(harness.Bone(harness.Rig().pelvis), harness.Bone(harness.Rig().neck));
    INFO("pelvis to neck " << torso);
    CHECK(torso > 0.42f);
}

TEST_CASE("Crouching squats over the feet instead of sitting on nothing", "[body][pose]")
{
    // The failure this pins down
    BodyHarness harness;
    harness.SetStance(PlayerStance::Crouching);
    harness.Settle(240);

    const glm::vec3 base = harness.State().position;
    for (int side = 0; side < 2; ++side)
    {
        const glm::vec3 hip = harness.Bone(harness.Rig().upperLeg[side]);
        const glm::vec3 knee = harness.Bone(harness.Rig().lowerLeg[side]);
        const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);

        const float thigh = glm::degrees(
            std::acos(std::clamp(-(knee.y - hip.y) / glm::length(knee - hip), -1.0f, 1.0f)));
        const float shin = glm::degrees(
            std::acos(std::clamp(-(foot.y - knee.y) / glm::length(foot - knee), -1.0f, 1.0f)));

        INFO("side " << side << " thigh " << thigh << " deg, shin " << shin << " deg");
        // Neither segment goes flat
        CHECK(thigh < 62.0f);
        CHECK(shin < 62.0f);
        // They share the fold
        CHECK(std::abs(thigh - shin) < 20.0f);
        // The knee stays below the hip and comes forward
        CHECK(knee.y < hip.y);
        CHECK(-(knee.z - base.z) > -(hip.z - base.z));

        // The foot is under the hip
        const float hipForward = -(hip.z - base.z);
        const float footForward = -(foot.z - base.z);
        INFO("hip forward " << hipForward << " foot forward " << footForward);
        CHECK(std::abs(footForward - hipForward) < 0.12f);

        CHECK(std::abs(hipForward) < harness.config.radius);
        CHECK(std::abs(-(knee.z - base.z)) < harness.config.radius);
    }
}

TEST_CASE("A held weapon stops at a wall it is looking sideways at", "[body][pose]")
{
    // The pull-back this replaces traced along the view
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    // A wall across the player's front
    const float wallZ = -0.32f;
    harness.physics.CreateBox({8.0f, 3.0f, 1.0f}, Transform{{0.0f, 1.5f, wallZ - 1.0f}},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    // Walk into it, then turn to look along it
    harness.input.yaw = 0.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(150);
    harness.input.move = glm::vec2(0.0f);
    harness.input.yaw = glm::radians(40.0f);
    harness.Settle(90);

    const glm::vec3 muzzle = harness.body.MuzzlePoint();
    INFO("muzzle at " << muzzle.x << ", " << muzzle.y << ", " << muzzle.z << ", player z "
                      << harness.State().position.z << ", wall face at " << wallZ);

    // Nearly out of it
    CHECK(muzzle.z > wallZ - 0.07f);

    // It comes in as well as down
    const glm::vec3 barrel = glm::normalize(muzzle - harness.body.HoldPoint());
    INFO("barrel points " << barrel.x << ", " << barrel.y << ", " << barrel.z);
    const float along = glm::dot(harness.body.HoldPoint() - harness.View().eyePosition,
                                 harness.View().Forward());
    INFO("the hold sits " << along << " m down the view axis, of "
                          << harness.body.Tuning().weaponReadyForward << " in the open");
    CHECK(along < harness.body.Tuning().weaponReadyForward - 0.03f);
}

TEST_CASE("Lying down does not put what is in the hands through the floor", "[body][pose]")
{
    BodyHarness harness;
    harness.body.SetHeldItemForSimulation(true);

    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(120);

    const glm::vec3 item = harness.body.HeldItemOrigin();
    INFO("item at " << item.x << ", " << item.y << ", " << item.z);
    // Not merely above zero
    CHECK(item.y > 0.08f);

    // The hand holding it is above the floor too
    const glm::vec3 hand = harness.Bone(harness.Rig().hand[1]);
    INFO("carrying hand y " << hand.y);
    CHECK(hand.y > 0.0f);
}

TEST_CASE("Whatever is taken out, put away or used, its hand never jumps", "[body][pose][items]")
{
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json"));
    for (const ItemDefinition& item : items.All())
    {
        if (item.draw.motion.empty())
        {
            continue;
        }
        BodyHarness harness;
        harness.body.SetHeldItemForSimulation(true);
        harness.body.SetHeldItemHold(item.Hold());
        harness.Settle(20);
        glm::vec3 was = harness.body.HeldItemOrigin();
        glm::quat turned = harness.body.HeldItemPlace().rotation;
        float far = 0.0f;
        float round = 0.0f;
        const auto play = [&](const ItemUse* move, float from, float to, int ticks)
        {
            for (int i = 0; i < ticks; ++i)
            {
                harness.body.SetHeldItemPose(move != nullptr ? PoseOf(*move, false, glm::mix(from, to, static_cast<float>(i) / static_cast<float>(ticks))) : ItemPose{});
                harness.Tick();
                far = std::max(far, glm::distance(harness.body.HeldItemOrigin(), was));
                round = std::max(round, glm::degrees(2.0f * std::acos(std::min(std::abs(glm::dot(harness.body.HeldItemPlace().rotation, turned)), 1.0f))));
                was = harness.body.HeldItemOrigin();
                turned = harness.body.HeldItemPlace().rotation;
            }
        };
        const auto ticks = [](const ItemUse& move, float share) { return std::max(static_cast<int>(move.seconds * share * 60.0f), 1); };
        // Held, put away halfway, thought better of, taken out halfway, put away, taken out, used and held again
        play(nullptr, 0.0f, 0.0f, 5);
        play(&item.stow, 0.0f, 0.5f, ticks(item.stow, 0.5f));
        play(nullptr, 0.0f, 0.0f, 15);
        play(&item.stow, 0.0f, 1.0f, ticks(item.stow, 1.0f));
        play(&item.draw, 0.0f, 0.5f, ticks(item.draw, 0.5f));
        play(&item.stow, 0.0f, 1.0f, ticks(item.stow, 1.0f));
        play(&item.draw, 0.0f, 0.85f, ticks(item.draw, 0.85f));
        if (item.use.kind != ItemUseKind::None)
        {
            play(&item.use, 0.0f, 1.0f, ticks(item.use, 1.0f));
        }
        play(nullptr, 0.0f, 0.0f, 15);
        INFO(item.key << ": " << far << " m and " << round << " degrees in a frame");
        CHECK(far < 0.09f);
        CHECK(round < 45.0f);
    }
}

TEST_CASE("The view goes with the hands, not after them, and only a little", "[body][camera]")
{
    ViewMotion motion;
    const auto wanted = [](float t) { return 2.0f * std::sin(t * 6.0f); };
    float behind = 0.0f;
    for (int i = 0; i < 240; ++i)
    {
        const float t = static_cast<float>(i) * kTick;
        motion.turnTo = glm::vec3(wanted(t), 0.0f, 0.0f);
        motion.Update(kTick);
        if (i > 20)
        {
            behind = std::max(behind, std::abs(motion.Turn().x - wanted(t)));
        }
    }
    // A tenth of a second late would be over a degree out
    CHECK(behind < 0.5f);
    // Pushed as hard as anything pushes it, still under a degree on the screen
    motion.Clear();
    float most = 0.0f;
    for (int i = 0; i < 60; ++i)
    {
        motion.turnTo = glm::vec3(20.0f, -20.0f, 20.0f);
        if (i == 5)
        {
            motion.Kick({-30.0f, 0.0f, 30.0f});
        }
        motion.Update(kTick);
        const glm::mat4 turned = motion.On(glm::mat4(1.0f), 1.0f);
        most = std::max(most, glm::degrees(std::acos(std::clamp(turned[2][2], -1.0f, 1.0f))));
    }
    INFO(most << " degrees");
    CHECK(most < 1.3f);
}

TEST_CASE("The arms go over from something in the hand to nothing, and back, without a jump", "[body][pose][items]")
{
    BodyHarness harness;
    harness.Settle(60);
    std::array<glm::vec3, 2> was{harness.Bone(harness.Rig().hand[0]), harness.Bone(harness.Rig().hand[1])};
    float most = 0.0f;
    for (int i = 0; i < 120; ++i)
    {
        harness.body.SetHeldItemForSimulation(i >= 10 && i < 60);
        harness.Tick();
        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 now = harness.Bone(harness.Rig().hand[side]);
            most = std::max(most, glm::distance(now, was[static_cast<size_t>(side)]));
            was[static_cast<size_t>(side)] = now;
        }
    }
    INFO("a hand went " << most << " m in a frame");
    CHECK(most < 0.12f);
}

TEST_CASE("What is taken in hand stays in it while the arm comes up", "[body][pose][items]")
{
    BodyHarness harness;
    harness.Settle(60);
    std::vector<glm::vec3> places;
    for (int i = 0; i < 90; ++i)
    {
        harness.body.SetHeldItemForSimulation(true);
        harness.Tick();
        const glm::mat4 hand = harness.body.GetPose().Global(harness.Rig().hand[1]);
        places.push_back(glm::vec3(glm::inverse(hand) * glm::vec4(harness.body.HeldItemOrigin(), 1.0f)));
    }
    float most = 0.0f;
    for (const glm::vec3& place : places)
    {
        most = std::max(most, glm::distance(place, places.back()));
    }
    INFO("it was " << most << " m from its place in the hand");
    CHECK(most < 0.03f);
}

TEST_CASE("A crouch walk shuffles instead of flinging its legs", "[body][pose]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Crouching);
    harness.Settle(200);
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(120);

    float lowest = 999.0f;
    float highest = -999.0f;
    float lift = 0.0f;
    for (int i = 0; i < 120; ++i)
    {
        harness.Tick();
        const glm::vec3 hip = harness.Bone(harness.Rig().upperLeg[0]);
        const glm::vec3 knee = harness.Bone(harness.Rig().lowerLeg[0]);
        const glm::vec3 foot = harness.Bone(harness.Rig().foot[0]);
        const float thigh = glm::degrees(
            std::acos(std::clamp(-(knee.y - hip.y) / glm::length(knee - hip), -1.0f, 1.0f)));
        lowest = std::min(lowest, thigh);
        highest = std::max(highest, thigh);
        lift = std::max(lift, foot.y - harness.State().position.y - harness.Rig().ankleHeight);
    }

    INFO("thigh swings between " << lowest << " and " << highest << " degrees, foot lifts " << lift);
    CHECK(highest - lowest < 45.0f);
    CHECK(highest < 78.0f);
    // The foot skims
    CHECK(lift < 0.08f);
}

TEST_CASE("A settled ragdoll lies on the floor rather than in it", "[body][ragdoll]")
{
    BodyHarness harness;
    harness.Settle(120);
    harness.body.Collapse(glm::vec3(0.0f, 1.0f, -5.0f));
    for (int i = 0; i < 480; ++i)
    {
        harness.Tick();
    }

    const HumanoidRig& rig = harness.Rig();
    const BoneIndex bones[] = {rig.pelvis,      rig.spine,        rig.chest,       rig.neck,
                               rig.head,        rig.upperArm[0],  rig.lowerArm[0], rig.hand[0],
                               rig.upperLeg[0], rig.lowerLeg[0],  rig.foot[0]};
    for (const BoneIndex bone : bones)
    {
        const float y = harness.Bone(bone).y;
        const float radius = harness.body.BoneRadius(bone);
        INFO("bone at " << y << " with radius " << radius);
        REQUIRE(radius > 0.0f);
        CHECK(y > radius - 0.001f);
    }

    // The torso really is thicker than the wrist
    CHECK(harness.body.BoneRadius(rig.chest) > harness.body.BoneRadius(rig.hand[0]) * 1.5f);
}

TEST_CASE("The shipped crouch tuning leaves the legs somewhere to go", "[body][pose]")
{
    // Every other pose test runs on the defaults compiled into PlayerConfig
    PlayerConfig shipped;
    const std::filesystem::path file =
        std::filesystem::path(PRED_SOURCE_DIR) / "Assets" / "Data" / "player.json";
    INFO("loading " << file.string());
    REQUIRE(shipped.LoadFromFile(file));

    BodyHarness harness;
    harness.Retune([&](PlayerConfig& config) { config = shipped; });
    harness.SetStance(PlayerStance::Crouching);
    harness.Settle(240);

    const auto thighAngle = [&](int side)
    {
        const glm::vec3 hip = harness.Bone(harness.Rig().upperLeg[side]);
        const glm::vec3 knee = harness.Bone(harness.Rig().lowerLeg[side]);
        return glm::degrees(
            std::acos(std::clamp(-(knee.y - hip.y) / glm::length(knee - hip), -1.0f, 1.0f)));
    };

    INFO("crouch eye height " << shipped.crouchEyeHeight << ", hip at "
                              << harness.Bone(harness.Rig().upperLeg[0]).y);
    CHECK(thighAngle(0) < 55.0f);

    // Through a stride
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(120);
    float steepest = 0.0f;
    for (int i = 0; i < 150; ++i)
    {
        harness.Tick();
        steepest = std::max(steepest, std::max(thighAngle(0), thighAngle(1)));
    }
    INFO("steepest thigh through a crouch walk: " << steepest << " degrees");
    CHECK(steepest < 75.0f);
}

TEST_CASE("Limbs keep their roll through a stride", "[body][pose]")
{
    // Bones are drawn as boxes aligned to the segment
    struct Case
    {
        const char* label;
        PlayerStance stance;
    };
    const Case cases[] = {{"standing", PlayerStance::Standing},
                          {"crouching", PlayerStance::Crouching},
                          {"prone", PlayerStance::Prone}};

    for (const Case& c : cases)
    {
        BodyHarness harness;
        harness.SetStance(c.stance);
        harness.Settle(200);
        harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
        harness.Settle(120);

        const HumanoidRig& rig = harness.Rig();
        const BoneIndex limbs[] = {rig.upperLeg[0], rig.lowerLeg[0], rig.upperLeg[1],
                                   rig.lowerLeg[1], rig.upperArm[0], rig.lowerArm[0]};

        std::vector<glm::vec3> previous(std::size(limbs), glm::vec3(0.0f));
        float worst = 0.0f;
        const char* worstName = "";
        for (int i = 0; i < 150; ++i)
        {
            harness.Tick();
            for (size_t limb = 0; limb < std::size(limbs); ++limb)
            {
                const glm::vec3 front = -glm::normalize(glm::vec3(harness.body.GetPose().Global(limbs[limb])[2]));
                if (i > 0)
                {
                    const float turn = glm::degrees(
                        std::acos(std::clamp(glm::dot(previous[limb], front), -1.0f, 1.0f)));
                    if (turn > worst)
                    {
                        worst = turn;
                        worstName = limb < 4 ? "leg" : "arm";
                    }
                }
                previous[limb] = front;
            }
        }

        INFO(c.label << ": worst one-tick turn was " << worst << " degrees on a " << worstName);
        // A sixtieth of a second cannot turn a limb far
        CHECK(worst < 25.0f);
    }
}

TEST_CASE("A weapon stays in the hand beside a wall", "[body][pose]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    harness.physics.CreateBox({1.5f, 0.6f, 0.5f}, Transform{{0.0f, 0.6f, -0.85f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.input.yaw = 0.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(150);
    harness.input.move = glm::vec2(0.0f);

    float worst = 0.0f;
    for (int step = 0; step <= 24; ++step)
    {
        harness.input.pitch = glm::radians(-60.0f + 5.0f * static_cast<float>(step));
        harness.Settle(12);
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[1]);
        const glm::vec3 grip = harness.body.WeaponOrigin();
        worst = std::max(worst, glm::distance(hand, grip));
    }

    INFO("furthest the trigger hand got from the grip: " << worst);
    CHECK(worst < 0.14f);

    const float armReach = (harness.Rig().upperArmLength + harness.Rig().lowerArmLength) * 0.94f;
    float furthest = 0.0f;
    for (int step = 0; step <= 24; ++step)
    {
        harness.input.pitch = glm::radians(-60.0f + 5.0f * static_cast<float>(step));
        harness.Settle(12);
        const glm::vec3 shoulder = harness.Bone(harness.Rig().shoulder[1]);
        furthest = std::max(furthest, glm::distance(shoulder, harness.body.WeaponOrigin()));
    }
    INFO("furthest the grip got from the shoulder: " << furthest << ", arm reaches " << armReach);
    // The shoulder rolling forward to the hand may leave the origin a few millimetres off its line
    CHECK(furthest <= armReach + 0.005f);
}

TEST_CASE("Aiming puts the sights on the view axis, whatever the pitch", "[body][pose]")
{
    // Aiming means one thing
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    PlayerBody::WeaponPose pose;
    pose.aim = 1.0f;
    harness.body.SetWeaponPose(pose);

    float worst = 0.0f;
    float steepest = 0.0f;
    for (int step = 0; step <= 20; ++step)
    {
        const float pitch = glm::radians(-80.0f + 8.0f * static_cast<float>(step));
        harness.input.pitch = pitch;
        harness.Settle(20);
        harness.body.SetWeaponPose(pose);
        harness.Settle(10);

        const glm::vec3 eye = harness.View().eyePosition;
        const glm::vec3 forward = harness.View().Forward();
        const glm::vec3 toSight = harness.body.SightPoint() - eye;
        // How far off the line the sight sits
        const float across = glm::length(toSight - forward * glm::dot(toSight, forward));
        if (across > worst)
        {
            worst = across;
            steepest = glm::degrees(pitch);
        }
    }

    INFO("worst miss " << worst << " m, at " << steepest << " degrees of pitch");
    CHECK(worst < 0.02f);
}

TEST_CASE("A weapon against a wall comes back rather than into the camera", "[body][pose]")
{
    // A long weapon and a near wall cannot both be satisfied

    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    harness.physics.CreateBox({4.0f, 3.0f, 0.5f}, Transform{{0.0f, 1.5f, -0.82f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    PlayerBody::WeaponPose pose;
    pose.aim = 1.0f;
    harness.body.SetWeaponPose(pose);
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(150);
    harness.input.move = glm::vec2(0.0f);
    for (int i = 0; i < 30; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.Settle(4);
    }

    const glm::vec3 eye = harness.View().eyePosition;
    // The hold, not the origin
    const float along = glm::dot(harness.body.HoldPoint() - eye, harness.View().Forward());
    INFO("the hold sits " << along << " m down the view axis");
    // Far enough out that the near plane, at five centimetres
    CHECK(along > harness.body.Tuning().weaponMinForward - 0.02f);

    // The back of the weapon is still in front of the near plane
    const glm::vec3 rear =
        harness.body.WeaponOrigin() + harness.body.WeaponRotation() * harness.body.Weapon().rearPoint;
    const float behind = glm::dot(rear - eye, harness.View().Forward());
    INFO("the back of the weapon sits " << behind << " m down the view axis");
    CHECK(behind > harness.body.Tuning().weaponRearMinForward - 0.02f);
}

TEST_CASE("Crawling keeps the hands inside a vent", "[body][pose]")
{
    BodyHarness harness;

    // A duct 0.8 m wide, running along the way the player is going
    const float halfWidth = 0.40f;
    harness.physics.CreateBox({0.5f, 1.0f, 8.0f}, Transform{{halfWidth + 0.5f, 1.0f, 0.0f}},
                              BodyMotion::Static);
    harness.physics.CreateBox({0.5f, 1.0f, 8.0f}, Transform{{-halfWidth - 0.5f, 1.0f, 0.0f}},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(120);

    float worst = 0.0f;
    for (int i = 0; i < 180; ++i)
    {
        harness.Tick();
        for (int side = 0; side < 2; ++side)
        {
            worst = std::max(worst, std::abs(harness.Bone(harness.Rig().hand[side]).x));
        }
    }

    INFO("furthest a hand reached sideways: " << worst << " m, walls at " << halfWidth);
    CHECK(worst < halfWidth);
}

TEST_CASE("A carried item sits in the hand carrying it", "[body][pose]")
{
    BodyHarness harness;
    harness.body.SetHeldItemForSimulation(true);
    harness.Settle(120);

    float worst = 0.0f;
    float at = 0.0f;
    for (int step = 0; step <= 20; ++step)
    {
        harness.input.pitch = glm::radians(-80.0f + 8.0f * static_cast<float>(step));
        harness.Settle(15);
        const float gap = glm::distance(harness.Bone(harness.Rig().hand[1]),
                                        harness.body.HeldItemOrigin());
        if (gap > worst)
        {
            worst = gap;
            at = glm::degrees(harness.input.pitch);
        }
    }

    INFO("furthest the item got from the hand: " << worst << " m, at " << at << " degrees");
    CHECK(worst < 0.12f);
}

TEST_CASE("Both hands reach the grips on a carbine and a pistol", "[body][pose][weapons]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ForgetWeaponModels();

    struct Shape
    {
        const char* key;
        glm::vec3 size;
        glm::vec3 grip;
        glm::vec3 support;
        float barrel;
    };
    const Shape shapes[] = {
        {"grip_reach_carbine", {0.065f, 0.28f, 0.86f}, {0.0f, -0.056f, -0.10f}, {0.0f, -0.030f, 0.06f}, 0.43f},
        {"grip_reach_pistol", {0.040f, 0.14f, 0.21f}, {0.0f, -0.011f, -0.065f}, {0.0f, -0.015f, -0.030f}, 0.10f},
    };

    std::vector<std::filesystem::path> written;
    for (const Shape& shape : shapes)
    {
        ModelAsset model;
        model.name = shape.key;
        ModelPart body;
        body.name = "body";
        body.shape = PartShape::Box;
        body.size = shape.size;
        model.parts.push_back(body);
        const auto socket = [&](const char* name, const glm::vec3& position)
        {
            ModelSocket entry;
            entry.name = name;
            entry.position = position;
            model.sockets.push_back(entry);
        };
        socket("grip", shape.grip);
        socket("support", shape.support);
        socket("muzzle", {0.0f, 0.0f, shape.barrel});
        const std::filesystem::path file = ModelDirectory() / (std::string(shape.key) + ".json");
        REQUIRE(model.SaveToFile(file));
        written.push_back(file);
    }

    for (const Shape& shape : shapes)
    {
        WeaponDefinition made;
        made.id = 1;
        made.key = shape.key;
        made.model = shape.key;
        made.size = shape.size;
        const WeaponDefinition* definition = &made;
        const char* key = shape.key;

        BodyHarness harness;
        harness.SetStance(PlayerStance::Standing);
        harness.Settle(120);
        harness.body.SetWeaponForSimulation(definition);
        harness.Settle(120);

        const WeaponVisual& visual = harness.body.Weapon();
        const glm::vec3 origin = harness.body.WeaponOrigin();
        const glm::quat hold = harness.body.WeaponRotation();
        const glm::vec3 triggerSocket = origin + hold * visual.triggerGrip;
        const glm::vec3 supportSocket = origin + hold * visual.supportGrip;
        const glm::vec3 trigger = harness.Bone(harness.Rig().hand[1]);
        const glm::vec3 support = harness.Bone(harness.Rig().hand[0]);

        const glm::vec3 leftShoulder = harness.Bone(harness.Rig().shoulder[0]);
        INFO(key << ": trigger hand off by " << glm::distance(trigger, triggerSocket) * 100.0f
                 << " cm, support hand off by " << glm::distance(support, supportSocket) * 100.0f
                 << " cm");
        const glm::vec3 eye = harness.View().eyePosition;
        const glm::vec3 holdLocal = harness.body.HoldPoint() - eye;
        const glm::vec3 shoulderLocal = leftShoulder - eye;
        INFO(key << ": hold at " << holdLocal.x << ", " << holdLocal.y << ", " << holdLocal.z
                 << " from the eye; left shoulder at " << shoulderLocal.x << ", " << shoulderLocal.y
                 << ", " << shoulderLocal.z);
        INFO(key << ": left shoulder to support socket " << glm::distance(leftShoulder, supportSocket)
                 << " m, to the weapon origin " << glm::distance(leftShoulder, origin)
                 << " m, arm span " << (harness.Rig().upperArmLength + harness.Rig().lowerArmLength)
                 << " m");
        INFO(key << ": support socket in weapon space " << visual.supportGrip.x << ", "
                 << visual.supportGrip.y << ", " << visual.supportGrip.z << "  trigger "
                 << visual.triggerGrip.x << ", " << visual.triggerGrip.y << ", "
                 << visual.triggerGrip.z);

        // The trigger hand is rigid
        CHECK(glm::distance(trigger, triggerSocket) < 0.10f);

        const glm::vec3 barrel = hold * glm::vec3(0.0f, 0.0f, 1.0f);
        const float along = glm::dot(support - origin, barrel);
        const glm::vec3 onLine = origin + barrel * along;
        INFO(key << ": support hand sits " << glm::distance(support, onLine) * 100.0f
                 << " cm off the barrel line, " << along * 100.0f << " cm along it");
        // On a long gun the palm is under the handguard, so the wrist is a palm's length from there
        const bool longGun = visual.supportGrip.z - visual.triggerGrip.z > 0.08f;
        const glm::vec3 held = longGun ? origin + hold * visual.supportUnder : onLine;
        CHECK(glm::distance(support, held) < 0.10f);

        const float triggerAlong = glm::dot(trigger - origin, barrel);
        INFO(key << ": support wrist at " << along * 100.0f << " cm along the barrel, trigger wrist at "
                 << triggerAlong * 100.0f << " cm");
        CHECK(along > triggerAlong + 0.03f);

        // Not stretched straight
        const float reach = glm::distance(support, harness.Bone(harness.Rig().shoulder[0]));
        const float span = harness.Rig().upperArmLength + harness.Rig().lowerArmLength;
        INFO(key << ": support arm reaching " << reach << " m of " << span << " m");
        CHECK(reach < span * 0.97f);
    }

    for (const std::filesystem::path& file : written)
    {
        std::filesystem::remove(file);
    }
    ForgetWeaponModels();
}

TEST_CASE("Sighted, the whole weapon stays in front of the near plane", "[body][pose][weapons]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    PlayerBody::WeaponPose pose;
    pose.aim = 1.0f;
    for (int i = 0; i < 60; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.Settle(4);
    }

    const glm::vec3 eye = harness.View().eyePosition;
    const glm::vec3 forward = harness.View().Forward();
    const glm::vec3 rear =
        harness.body.WeaponOrigin() + harness.body.WeaponRotation() * harness.body.Weapon().rearPoint;
    const float along = glm::dot(rear - eye, forward);
    INFO("the back of the weapon sits " << along << " m down the view axis");
    CHECK(along > harness.body.Tuning().weaponRearMinForward - 0.005f);

    const glm::vec3 toSight = harness.body.SightPoint() - eye;
    const float across = glm::length(toSight - forward * glm::dot(toSight, forward));
    INFO("the sight sits " << across << " m off the view axis");
    CHECK(across < 0.02f);
}

TEST_CASE("Turning the grip socket turns the weapon in the hand", "[body][pose][weapons]")
{
    // The only way to right a model that was exported lying on its side
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    ModelAsset model;
    model.name = "grip_turn_test";
    ModelPart body;
    body.name = "body";
    body.shape = PartShape::Box;
    body.size = {0.05f, 0.10f, 0.70f};
    model.parts.push_back(body);
    ModelSocket grip;
    grip.name = "grip";
    grip.position = {0.0f, -0.04f, -0.20f};
    model.sockets.push_back(grip);
    ModelSocket muzzle;
    muzzle.name = "muzzle";
    muzzle.position = {0.0f, 0.0f, 0.35f};
    model.sockets.push_back(muzzle);

    const std::filesystem::path file = ModelDirectory() / "grip_turn_test.json";
    REQUIRE(model.SaveToFile(file));

    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "grip_turn_test";
    weapon.model = "grip_turn_test";
    weapon.size = {0.05f, 0.10f, 0.70f};

    const auto measure = [&](float turnDegrees)
    {
        ModelAsset turned = model;
        turned.sockets[0].rotation = {0.0f, turnDegrees, 0.0f};
        REQUIRE(turned.SaveToFile(file));
        ForgetWeaponModels();

        BodyHarness harness;
        harness.SetStance(PlayerStance::Standing);
        harness.Settle(120);
        harness.body.SetWeaponForSimulation(&weapon);
        harness.Settle(120);

        struct Reading
        {
            glm::vec3 hold;
            glm::vec3 barrel;
        };
        return Reading{harness.body.HoldPoint(),
                       glm::normalize(harness.body.MuzzlePoint() - harness.body.HoldPoint())};
    };

    const auto square = measure(0.0f);
    const auto quarter = measure(90.0f);
    std::filesystem::remove(file);
    ForgetWeaponModels();

    // The hold does not move
    INFO("hold square at " << square.hold.x << ", " << square.hold.y << ", " << square.hold.z
                           << " and turned at " << quarter.hold.x << ", " << quarter.hold.y << ", "
                           << quarter.hold.z);
    CHECK(glm::distance(square.hold, quarter.hold) < 0.01f);

    // The weapon has turned about a quarter
    const float turned = glm::degrees(std::acos(
        glm::clamp(glm::dot(square.barrel, quarter.barrel), -1.0f, 1.0f)));
    INFO("the barrel turned " << turned << " degrees");
    CHECK(turned > 75.0f);
    CHECK(turned < 105.0f);
}

TEST_CASE("Aiming and turning does not make the hold jitter", "[body][pose][weapons]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    PlayerBody::WeaponPose pose;
    pose.aim = 1.0f;
    harness.body.SetWeaponPose(pose);
    harness.Settle(120);

    // Turning steadily, a hand held on a weapon moves smoothly
    glm::vec3 previous = harness.body.HoldPoint() - harness.View().eyePosition;
    glm::vec3 lastStep{0.0f};
    float worst = 0.0f;
    float at = 0.0f;
    for (int i = 0; i < 200; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.input.yaw += glm::radians(0.6f);
        harness.input.pitch = glm::radians(-70.0f + static_cast<float>(i) * 0.7f);
        harness.Tick();

        const glm::vec3 now = harness.body.HoldPoint() - harness.View().eyePosition;
        const glm::vec3 step = now - previous;
        if (i > 4)
        {
            const float jerk = glm::length(step - lastStep);
            if (jerk > worst)
            {
                worst = jerk;
                at = glm::degrees(harness.input.pitch);
            }
        }
        lastStep = step;
        previous = now;
    }

    // A fifth of the step the old clamp took
    INFO("worst change in the hold's movement: " << worst * 1000.0f << " mm per tick, at " << at
                                                 << " degrees of pitch");
    CHECK(worst < 0.004f);
}

TEST_CASE("The support hand comes back onto the weapon rather than snapping to it",
          "[body][pose][weapons]")
{
    // A hand on a weapon is placed
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    weapon.reloadSeconds = 2.2f;
    EquipSynthetic(harness, weapon);
    harness.Settle(120);

    PlayerBody::WeaponPose pose;
    pose.reloading = true;
    float worst = 0.0f;
    float at = 0.0f;
    glm::vec3 previous = harness.Bone(harness.Rig().hand[0]);
    for (int i = 0; i <= 260; ++i)
    {
        const float play = static_cast<float>(i) / 200.0f;
        pose.reloading = play <= 1.0f;
        pose.reload = std::min(play, 1.0f);
        harness.body.SetWeaponPose(pose);
        harness.Tick();

        const glm::vec3 now = harness.Bone(harness.Rig().hand[0]);
        // Only the moment it comes back
        if (play > 0.90f)
        {
            const float step = glm::distance(now, previous);
            if (step > worst)
            {
                worst = step;
                at = play;
            }
        }
        previous = now;
    }

    // A hand crossing forty centimetres in one tick is the snap; one swung back eases there over several
    INFO("furthest the support hand moved in one tick: " << worst * 100.0f << " cm, at " << at
                                                         << " through the reload");
    CHECK(worst < 0.04f);
}

TEST_CASE("Aiming does not pull the weapon back towards the eye", "[body][pose][weapons][ads]")
{
    // Reported twice
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    const auto settleAt = [&](float aim)
    {
        PlayerBody::WeaponPose pose;
        pose.aim = aim;
        for (int i = 0; i < 150; ++i)
        {
            harness.body.SetWeaponPose(pose);
            harness.Tick();
        }
        const glm::vec3 eye = harness.View().eyePosition;
        const glm::vec3 forward = harness.View().Forward();
        const WeaponVisual& visual = harness.body.Weapon();
        const glm::quat hold = harness.body.WeaponRotation();
        const glm::vec3 origin = harness.body.WeaponOrigin();
        struct Where
        {
            float origin;
            float rear;
            float muzzle;
            float hold;
        };
        return Where{glm::dot(origin - eye, forward),
                     glm::dot(origin + hold * visual.rearPoint - eye, forward),
                     glm::dot(origin + hold * visual.muzzle - eye, forward),
                     glm::dot(harness.body.HoldPoint() - eye, forward)};
    };

    const auto hip = settleAt(0.0f);
    const auto sighted = settleAt(1.0f);

    INFO("hip fire: origin " << hip.origin << " m, back of it " << hip.rear << " m, muzzle "
                             << hip.muzzle << " m, hold " << hip.hold << " m");
    INFO("sighted:  origin " << sighted.origin << " m, back of it " << sighted.rear << " m, muzzle "
                             << sighted.muzzle << " m, hold " << sighted.hold << " m");

    CHECK(sighted.rear >= hip.rear - 0.01f);
    CHECK(sighted.muzzle >= hip.muzzle - 0.01f);
}

TEST_CASE("Crouching does not put more of the body under the camera", "[body][pose]")
{
    BodyHarness harness;

    const auto forwardOfEye = [&](BoneIndex bone)
    {
        const glm::vec3 eye = harness.View().eyePosition;
        const glm::vec3 at = harness.Bone(bone);
        return -(at.z - eye.z); // forward is -Z at yaw zero
    };

    harness.input.pitch = glm::radians(-80.0f);
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(240);
    const float standChest = forwardOfEye(harness.Rig().chest);
    const float standPelvis = forwardOfEye(harness.Rig().pelvis);

    harness.SetStance(PlayerStance::Crouching);
    harness.Settle(240);
    const float crouchChest = forwardOfEye(harness.Rig().chest);
    const float crouchPelvis = forwardOfEye(harness.Rig().pelvis);

    INFO("standing: chest " << standChest << " m in front of the eye, pelvis " << standPelvis
                            << " m; crouched: chest " << crouchChest << " m, pelvis " << crouchPelvis
                            << " m");
    // Some difference is honest
    CHECK(crouchChest < standChest + 0.08f);
}

TEST_CASE("The carry socket moves the weapon and the grip socket moves the hand",
          "[body][pose][weapons]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");

    ModelAsset model;
    model.name = "carry_socket_test";
    ModelPart part;
    part.name = "body";
    part.shape = PartShape::Box;
    part.size = {0.05f, 0.10f, 0.70f};
    model.parts.push_back(part);
    const auto socket = [&](const char* name, const glm::vec3& at)
    {
        ModelSocket entry;
        entry.name = name;
        entry.position = at;
        model.sockets.push_back(entry);
    };
    socket("carry", {0.0f, 0.0f, 0.0f});
    socket("grip", {0.0f, -0.04f, -0.15f});
    socket("muzzle", {0.0f, 0.0f, 0.35f});

    const std::filesystem::path file = ModelDirectory() / "carry_socket_test.json";
    REQUIRE(model.SaveToFile(file));
    ForgetWeaponModels();

    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "carry_socket_test";
    weapon.model = "carry_socket_test";
    weapon.size = part.size;

    BodyHarness harness;
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(90);
    harness.body.SetWeaponForSimulation(&weapon);
    harness.Settle(90);

    struct Reading
    {
        glm::vec3 hand;
        glm::vec3 origin;
    };
    const auto read = [&]
    { return Reading{harness.Bone(harness.Rig().hand[1]), harness.body.WeaponOrigin()}; };
    const auto settleWith = [&](const ModelAsset& changed)
    {
        harness.body.RefreshWeaponSockets(weapon, changed);
        harness.Settle(90);
        return read();
    };

    const Reading start = read();

    ModelAsset gripMoved = model;
    gripMoved.sockets[1].position.z = 0.05f;
    const Reading afterGrip = settleWith(gripMoved);
    INFO("grip moved: hand by " << glm::distance(start.hand, afterGrip.hand) * 100.0f
                                << " cm, weapon by "
                                << glm::distance(start.origin, afterGrip.origin) * 100.0f << " cm");
    CHECK(glm::distance(start.hand, afterGrip.hand) > 0.10f);
    CHECK(glm::distance(start.origin, afterGrip.origin) < 0.02f);

    ModelAsset carryMoved = gripMoved;
    carryMoved.sockets[0].position.y = 0.12f;
    const Reading afterCarry = settleWith(carryMoved);
    const glm::vec3 heldBefore = afterGrip.hand - afterGrip.origin;
    const glm::vec3 heldAfter = afterCarry.hand - afterCarry.origin;
    INFO("carry moved: weapon by " << glm::distance(afterGrip.origin, afterCarry.origin) * 100.0f
                                   << " cm, the hand's place on it by "
                                   << glm::distance(heldBefore, heldAfter) * 100.0f << " cm");
    CHECK(glm::distance(afterGrip.origin, afterCarry.origin) > 0.10f);
    CHECK(glm::distance(heldBefore, heldAfter) < 0.02f);

    std::filesystem::remove(file);
    ForgetWeaponModels();
}

TEST_CASE("A hand on a weapon keeps the same grip on it while the player turns",
          "[body][pose][weapons]")
{
    // Every bone rolls about the plane its own joint bends in
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);
    harness.Settle(150);

    // How the hand is turned relative to the weapon
    const auto gripOnWeapon = [&](int side)
    {
        const glm::mat3 hand{harness.body.GetPose().Global(harness.Rig().hand[side])};
        return glm::normalize(glm::inverse(harness.body.WeaponRotation()) *
                              glm::quat_cast(glm::mat3(glm::normalize(hand[0]), glm::normalize(hand[1]),
                                                       glm::normalize(hand[2]))));
    };

    const glm::quat trigger = gripOnWeapon(1);
    const glm::quat support = gripOnWeapon(0);

    float worstTrigger = 0.0f;
    float worstSupport = 0.0f;
    for (int step = 1; step <= 24; ++step)
    {
        harness.input.yaw = glm::radians(static_cast<float>(step) * 15.0f);
        harness.Settle(30);
        const auto angle = [](const glm::quat& a, const glm::quat& b)
        {
            const float dot = std::abs(glm::dot(a, b));
            return glm::degrees(2.0f * std::acos(glm::clamp(dot, -1.0f, 1.0f)));
        };
        worstTrigger = std::max(worstTrigger, angle(trigger, gripOnWeapon(1)));
        worstSupport = std::max(worstSupport, angle(support, gripOnWeapon(0)));
    }

    INFO("through a full turn the trigger hand's grip moved " << worstTrigger
                                                              << " degrees and the support hand's "
                                                              << worstSupport << " degrees");
    // Some change is honest
    CHECK(worstTrigger < 25.0f);
    CHECK(worstSupport < 25.0f);
}

TEST_CASE("Reloading while turning keeps the hand on the magazine well", "[body][pose][weapons]")
{
    // The reloading hand eased towards its target in world space
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    weapon.reloadSeconds = 2.2f;
    EquipSynthetic(harness, weapon);
    harness.Settle(120);

    PlayerBody::WeaponPose pose;
    pose.reloading = true;
    float worst = 0.0f;
    float at = 0.0f;
    for (int i = 0; i <= 200; ++i)
    {
        const float play = static_cast<float>(i) / 200.0f;
        pose.reload = play;
        harness.body.SetWeaponPose(pose);
        if (play > 0.70f)
        {
            harness.input.yaw += glm::radians(6.0f); // 360 degrees a second, a normal mouse flick
        }
        harness.Tick();

        // Only while the hand is meant to be at the well
        if (play > 0.72f && play < 0.92f)
        {
            const glm::vec3 well = harness.body.WeaponOrigin() +
                                   harness.body.WeaponRotation() * harness.body.Weapon().magazineSeated;
            const float gap = glm::distance(harness.Bone(harness.Rig().hand[0]), well);
            if (gap > worst)
            {
                worst = gap;
                at = play;
            }
        }
    }

    // A wrist sits a hand's length from what it holds
    INFO("furthest the reloading hand got from the magazine well while turning: " << worst * 100.0f
                                                                                 << " cm, at " << at);
    CHECK(worst < 0.06f);
}

namespace
{
// How far one orientation is from another, in degrees
float DegreesBetween(const glm::quat& a, const glm::quat& b)
{
    const float d = std::clamp(std::abs(glm::dot(glm::normalize(a), glm::normalize(b))), 0.0f, 1.0f);
    return glm::degrees(2.0f * std::acos(d));
}

glm::quat BoneRotation(const PlayerBody& body, BoneIndex bone)
{
    return glm::normalize(glm::quat_cast(glm::mat3(body.GetPose().Global(bone))));
}

} // namespace

TEST_CASE("The support hand does not spin as it comes back from a reload",
          "[body][pose][weapons][reload]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    weapon.reloadSeconds = 2.2f;
    EquipSynthetic(harness, weapon);
    harness.Settle(120);

    PlayerBody::WeaponPose pose;
    float worst = 0.0f;
    float at = 0.0f;
    glm::quat previous = BoneRotation(harness.body, harness.Rig().hand[0]);
    for (int i = 0; i <= 280; ++i)
    {
        const float play = static_cast<float>(i) / 200.0f;
        pose.reloading = play <= 1.0f;
        pose.reload = std::min(play, 1.0f);
        harness.body.SetWeaponPose(pose);
        harness.Tick();

        const glm::quat now = BoneRotation(harness.body, harness.Rig().hand[0]);
        if (play > 0.92f)
        {
            const float turn = DegreesBetween(previous, now);
            if (turn > worst)
            {
                worst = turn;
                at = play;
            }
        }
        previous = now;
    }

    INFO("fastest the support hand turned: " << worst << " degrees in one tick, at " << at);
    CHECK(worst < 6.0f);
}

TEST_CASE("Each of our own guns: no hand snaps anywhere in a reload, or as it ends", "[body][pose][weapons][reload][snap]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ForgetWeaponModels();
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json"));
    for (const char* key : {"sidearm", "carbine", "rifle", "shotgun", "flamethrower"})
    {
        const WeaponDefinition* listed = weapons.Get(weapons.IdOf(key));
        REQUIRE(listed != nullptr);
        // As long as the game takes over it
        WeaponDefinition timed = *listed;
        ApplyClipTimings(timed, *LoadWeaponModel(listed->model));
        const WeaponDefinition* weapon = &timed;
        // To its end, and broken off half way
        for (const auto& [empty, share] : {std::pair{false, 1.0f}, std::pair{true, 1.0f}, std::pair{false, 0.5f}, std::pair{true, 0.62f}})
        {
            BodyHarness harness;
            harness.body.SetWeaponForSimulation(weapon);
            harness.Settle(150);
            PlayerBody::WeaponPose pose;
            pose.singly = weapon->loadSingly;
            pose.magazine = weapon->magazineSize;
            pose.rounds = 1;
            const float seconds = empty && weapon->reloadEmptySeconds > 0.0f ? weapon->reloadEmptySeconds : weapon->reloadSeconds;
            glm::vec3 before[2];
            glm::quat turned[2];
            float worst[2] = {0.0f, 0.0f};
            float worstAt[2] = {0.0f, 0.0f};
            float spun[2] = {0.0f, 0.0f};
            float spunAt[2] = {0.0f, 0.0f};
            // On the weapon, over a quarter of a second
            std::vector<glm::quat> onGun[2];
            float swung[2] = {0.0f, 0.0f};
            float swungAt[2] = {0.0f, 0.0f};
            for (float t = 0.0f; t < seconds + 0.9f; t += kTick)
            {
                pose.reloading = t < seconds * share;
                pose.reloadEmpty = empty;
                pose.reload = pose.reloading ? t / seconds : -1.0f;
                harness.body.SetWeaponPose(pose);
                harness.Tick();
                for (int side = 0; side < 2; ++side)
                {
                    const glm::vec3 now = harness.Bone(harness.Rig().hand[side]);
                    const glm::quat turn = BoneRotation(harness.body, harness.Rig().hand[side]);
                    if (t > 0.0f)
                    {
                        if (const float step = glm::distance(now, before[side]); step > worst[side])
                        {
                            worst[side] = step;
                            worstAt[side] = t;
                        }
                        if (const float step = DegreesBetween(turned[side], turn); step > spun[side])
                        {
                            spun[side] = step;
                            spunAt[side] = t;
                        }
                    }
                    before[side] = now;
                    turned[side] = turn;
                    onGun[side].push_back(glm::inverse(harness.body.WeaponRotation()) * turn);
                    const size_t back = static_cast<size_t>(0.25f / kTick);
                    if (onGun[side].size() > back)
                    {
                        if (const float over = DegreesBetween(onGun[side][onGun[side].size() - 1 - back], onGun[side].back()); over > swung[side])
                        {
                            swung[side] = over;
                            swungAt[side] = t;
                        }
                    }
                }
            }
            UNSCOPED_INFO(key << (empty ? " from empty" : "") << ", " << share << ": swung " << swung[0] << " by " << swungAt[0] << "; right " << swung[1] << " by " << swungAt[1]);
            CHECK(swung[0] < 130.0f);
            CHECK(swung[1] < 130.0f);
            INFO(key << (empty ? " from empty" : "") << ", " << share << " of " << seconds << " s: left " << worst[0] * 100.0f << " cm at " << worstAt[0] << " s, turned " << spun[0] << " at "
                     << spunAt[0] << "; right " << worst[1] * 100.0f << " cm at " << worstAt[1] << ", turned " << spun[1] << " at " << spunAt[1]);
            CHECK(worst[0] < 0.1f);
            CHECK(worst[1] < 0.1f);
            CHECK(spun[0] < 20.0f);
            CHECK(spun[1] < 20.0f);
        }
    }
}

TEST_CASE("Each of our own guns: the suit's shoulders stay near where they join the chest", "[body][pose][weapons][suit]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ForgetWeaponModels();
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json"));
    for (const char* key : {"sidearm", "carbine", "rifle", "shotgun", "flamethrower"})
    {
        const WeaponDefinition* weapon = weapons.Get(weapons.IdOf(key));
        REQUIRE(weapon != nullptr);
        for (const float pitch : {-60.0f, -25.0f, 0.0f, 25.0f, 60.0f})
        {
            BodyHarness harness;
            harness.body.SetWeaponForSimulation(weapon);
            harness.input.pitch = glm::radians(pitch);
            harness.Settle(200);
            for (int side = 0; side < 2; ++side)
            {
                const BoneIndex chest = harness.Rig().chest;
                const BoneIndex shoulder = harness.Rig().shoulder[side];
                const glm::vec3 drawn = glm::vec3(glm::inverse(harness.body.SuitFrame(chest)) * harness.body.SuitFrame(shoulder)[3]);
                const float apart = glm::length(drawn - harness.body.GetSkeleton().GetBone(shoulder).bindLocal.position);
                INFO(key << ", looking " << pitch << ", " << (side == 0 ? "left" : "right") << " shoulder " << apart << " m from its place");
                CHECK(apart < 0.11f);
            }
        }
    }
}

TEST_CASE("Each of our own guns: sighted, its sights are on the middle of the screen, whichever way it is looked", "[body][pose][weapons][ads]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ForgetWeaponModels();
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json"));
    for (const char* key : {"sidearm", "carbine", "rifle", "shotgun", "flamethrower"})
    {
        const WeaponDefinition* weapon = weapons.Get(weapons.IdOf(key));
        REQUIRE(weapon != nullptr);
        for (const float pitch : {-60.0f, -25.0f, 0.0f, 25.0f, 60.0f})
        {
            for (const PlayerStance stance : {PlayerStance::Standing, PlayerStance::Crouching})
            {
                BodyHarness harness;
                harness.body.SetWeaponForSimulation(weapon);
                harness.SetStance(stance);
                harness.input.pitch = glm::radians(pitch);
                PlayerBody::WeaponPose pose;
                pose.aim = 1.0f;
                harness.body.SetWeaponPose(pose);
                harness.Settle(200);
                const WeaponVisual& visual = harness.body.Weapon();
                const glm::vec3 eye = harness.View().eyePosition;
                const glm::vec3 forward = harness.View().Forward();
                const glm::vec3 sight = harness.body.WeaponOrigin() + harness.body.WeaponRotation() * visual.sightPoint;
                const glm::vec3 to = sight - eye;
                const float off = glm::degrees(std::acos(glm::clamp(glm::dot(glm::normalize(to), forward), -1.0f, 1.0f)));
                const float barrel = glm::degrees(std::acos(glm::clamp(glm::dot(harness.body.WeaponRotation() * glm::vec3(0.0f, 0.0f, 1.0f), forward), -1.0f, 1.0f)));
                INFO(key << ", looking " << pitch << (stance == PlayerStance::Crouching ? " crouched" : "") << ": sights " << off << " degrees off the middle, " << glm::length(to)
                         << " m out; barrel " << barrel << " degrees off");
                CHECK(off < 0.6f);
                CHECK(barrel < 0.6f);
            }
        }
    }
}

TEST_CASE("A prone reload puts the arm back on the floor rather than through it",
          "[body][pose][weapons][reload]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    weapon.reloadSeconds = 2.2f;
    EquipSynthetic(harness, weapon);
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);

    PlayerBody::WeaponPose pose;
    float lowestHand = 10.0f;
    float lowestElbow = 10.0f;
    float worstStep = 0.0f;
    float at = 0.0f;
    glm::vec3 previous = harness.Bone(harness.Rig().hand[0]);
    for (int i = 0; i <= 300; ++i)
    {
        const float play = static_cast<float>(i) / 200.0f;
        pose.reloading = play <= 1.0f;
        pose.reload = std::min(play, 1.0f);
        harness.body.SetWeaponPose(pose);
        harness.Tick();

        const glm::vec3 hand = harness.Bone(harness.Rig().hand[0]);
        const glm::vec3 elbow = harness.Bone(harness.Rig().lowerArm[0]);
        if (play > 0.90f)
        {
            lowestHand = std::min(lowestHand, hand.y);
            lowestElbow = std::min(lowestElbow, elbow.y);
            const float step = glm::distance(hand, previous);
            if (step > worstStep)
            {
                worstStep = step;
                at = play;
            }
        }
        previous = hand;
    }

    INFO("lowest the wrist got: " << lowestHand << " m, elbow " << lowestElbow
                                  << " m, furthest it moved in a tick " << worstStep * 100.0f
                                  << " cm at " << at);
    CHECK(lowestHand > 0.0f);
    CHECK(lowestElbow > 0.0f);
    CHECK(worstStep < 0.05f);
}

TEST_CASE("Getting down to crawl and up again, the arms do not spin round", "[body][pose][prone]")
{
    for (const bool armed : {false, true})
    {
        for (const float pitch : {0.0f, -40.0f, 25.0f})
        {
            BodyHarness harness;
            if (armed)
            {
                WeaponDefinition weapon;
                weapon.id = 1;
                weapon.key = "test_rifle";
                weapon.size = {0.06f, 0.16f, 0.62f};
                EquipSynthetic(harness, weapon);
            }
            harness.input.pitch = glm::radians(pitch);
            harness.Settle(120);
            const std::array<BoneIndex, 6> bones{harness.Rig().upperArm[0], harness.Rig().lowerArm[0], harness.Rig().hand[0],
                                                 harness.Rig().upperArm[1], harness.Rig().lowerArm[1], harness.Rig().hand[1]};
            static const char* const kNames[6] = {"left upper arm", "left forearm", "left hand", "right upper arm", "right forearm", "right hand"};
            for (const PlayerStance to : {PlayerStance::Prone, PlayerStance::Standing, PlayerStance::Prone, PlayerStance::Crouching})
            {
                std::array<glm::quat, 6> last{};
                std::array<float, 6> most{};
                std::array<float, 6> turned{};
                for (size_t b = 0; b < 6; ++b)
                {
                    last[b] = glm::normalize(glm::quat_cast(glm::mat3(harness.body.SuitFrame(bones[b]))));
                }
                harness.SetStance(to);
                for (int i = 0; i < 150; ++i)
                {
                    harness.Tick();
                    for (size_t b = 0; b < 6; ++b)
                    {
                        const glm::quat now = glm::normalize(glm::quat_cast(glm::mat3(harness.body.SuitFrame(bones[b]))));
                        const float by = glm::degrees(2.0f * std::acos(std::min(std::abs(glm::dot(now, last[b])), 1.0f)));
                        most[b] = std::max(most[b], by);
                        turned[b] += by;
                        last[b] = now;
                    }
                }
                for (size_t b = 0; b < 6; ++b)
                {
                    INFO((armed ? "armed" : "empty handed") << ", looking " << pitch << ", to stance " << static_cast<int>(to) << ", the " << kNames[b] << " turned "
                                                            << turned[b] << " degrees in all, " << most[b] << " in one tick");
                    CHECK(turned[b] < 420.0f);
                    CHECK(most[b] < 32.0f);
                }
            }
        }
    }
}

TEST_CASE("Walking into a wall keeps the barrel out of it", "[body][pose][weapons][walls]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    const float wallZ = -0.32f;
    harness.physics.CreateBox({8.0f, 3.0f, 1.0f}, Transform{{0.0f, 1.5f, wallZ - 1.0f}},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(200);

    const glm::vec3 muzzle = harness.body.MuzzlePoint();
    INFO("muzzle " << (wallZ - muzzle.z) * 100.0f << " cm inside the wall, at " << muzzle.x << ", "
                   << muzzle.y << ", " << muzzle.z << ", player z " << harness.State().position.z
                   << ", muzzle dropped " << harness.body.MuzzleTipDegrees() << " degrees, hold "
                   << glm::dot(harness.body.HoldPoint() - harness.View().eyePosition,
                               harness.View().Forward())
                   << " m down the view");
    CHECK(muzzle.z > wallZ - 0.13f);
}

TEST_CASE("The sights do not come up against a wall", "[body][pose][weapons][walls][ads]")
{
    // There is no honest way to aim at a wall a hand's length away
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    const float wallZ = -0.32f;
    harness.physics.CreateBox({8.0f, 3.0f, 1.0f}, Transform{{0.0f, 1.5f, wallZ - 1.0f}},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    PlayerBody::WeaponPose pose;
    pose.aim = 1.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    for (int i = 0; i < 200; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.Tick();
    }

    const glm::vec3 muzzle = harness.body.MuzzlePoint();
    const glm::vec3 eye = harness.View().eyePosition;
    INFO("muzzle " << (wallZ - muzzle.z) * 100.0f << " cm inside the wall, hold "
                   << glm::dot(harness.body.HoldPoint() - eye, harness.View().Forward())
                   << " m out, sights " << (harness.body.AimHasRoom() ? "allowed" : "refused"));

    CHECK_FALSE(harness.body.AimHasRoom());
    CHECK(muzzle.z > wallZ - 0.13f);

    // They come back the moment there is room
    harness.SetTravel(glm::vec3(0.0f, 0.0f, 1.0f));
    for (int i = 0; i < 120; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.Tick();
    }
    INFO("after backing off to z " << harness.State().position.z << " the sights are "
                                   << (harness.body.AimHasRoom() ? "allowed" : "refused"));
    CHECK(harness.body.AimHasRoom());
}

TEST_CASE("Walking up to a wall does not make the weapon hunt", "[body][pose][weapons][walls]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    harness.physics.CreateBox({8.0f, 3.0f, 1.0f}, Transform{{0.0f, 1.5f, -1.32f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    // How far the muzzle is dropped, settled, at each distance from the wall
    std::vector<std::pair<float, float>> settled;
    for (float gap = 0.34f; gap <= 1.20f; gap += 0.01f)
    {
        harness.player.Teleport({0.0f, 0.05f, -1.32f + 1.0f + gap});
        harness.Settle(90);
        settled.emplace_back(gap, harness.body.MuzzleTipDegrees());
    }

    float worstStep = 0.0f;
    float at = 0.0f;
    std::string trace;
    for (size_t i = 1; i < settled.size(); ++i)
    {
        const float step = std::abs(settled[i].second - settled[i - 1].second);
        if (step > worstStep)
        {
            worstStep = step;
            at = settled[i].first;
        }
        if (i % 6 == 0)
        {
            trace += std::to_string(static_cast<int>(settled[i].second)) + " ";
        }
    }

    INFO("drop against distance, every six centimetres: " << trace);
    INFO("the biggest step between two centimetres apart was " << worstStep << " degrees, at " << at
         << " m from the wall");
    CHECK(worstStep < 6.0f);

    // It settles
    harness.player.Teleport({0.0f, 0.05f, 0.0f});
    harness.Settle(120);
    float lowest = 360.0f;
    float highest = -360.0f;
    for (int i = 0; i < 180; ++i)
    {
        harness.Tick();
        lowest = std::min(lowest, harness.body.MuzzleTipDegrees());
        highest = std::max(highest, harness.body.MuzzleTipDegrees());
    }
    INFO("standing still, the drop ranged over " << (highest - lowest) << " degrees");
    CHECK(highest - lowest < 2.0f);
}

TEST_CASE("Falling off a ledge does not leave the legs reaching up for it", "[body][pose][air]")
{
    // A foot keeps the height of the surface it last landed on
    BodyHarness harness;

    // A platform to walk off, with a long drop beside it
    harness.physics.CreateBox({2.0f, 2.0f, 2.0f}, Transform{{0.0f, 6.0f, 0.0f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.player.Teleport({0.0f, 8.05f, 0.0f});
    harness.Settle(60);
    REQUIRE(harness.State().grounded);

    // Off the edge, and falling
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    float worstAboveHip = -10.0f;
    float at = 0.0f;
    for (int i = 0; i < 150; ++i)
    {
        harness.Tick();
        if (harness.State().grounded || harness.State().position.y > 5.9f)
        {
            continue;
        }
        for (int side = 0; side < 2; ++side)
        {
            const float above = harness.Bone(harness.Rig().foot[side]).y -
                                harness.Bone(harness.Rig().pelvis).y;
            if (above > worstAboveHip)
            {
                worstAboveHip = above;
                at = harness.State().position.y;
            }
        }
    }

    INFO("the highest a foot got, relative to the hips, was " << worstAboveHip << " m, at y " << at);
    // Feet belong under the hips in a fall
    CHECK(worstAboveHip < -0.05f);
}

TEST_CASE("Climbing puts a foot on the ledge rather than dangling", "[body][pose][mantle]")
{
    // The arms went to the lip and the legs carried on with the airborne pose
    BodyHarness harness;
    harness.Settle(60);

    PlayerState state = harness.State();
    state.mantling = true;
    state.mantleDuration = 0.6f;
    state.mantleFrom = {0.0f, 0.0f, 0.0f};
    state.mantleTo = {0.0f, 1.1f, -0.9f};
    state.mantleEdge = {0.0f, 1.1f, -0.55f};

    float highestFoot = -10.0f;
    for (int i = 0; i <= 60; ++i)
    {
        state.mantleTime = static_cast<float>(i) / 60.0f * state.mantleDuration;
        PlayerView view = harness.View();
        const float t = state.mantleTime / state.mantleDuration;
        state.position = glm::mix(state.mantleFrom, state.mantleTo, t);
        view.renderPosition = state.position;
        view.eyePosition = state.position + glm::vec3(0.0f, 1.66f, 0.0f);
        harness.body.Update(harness.scene, state, view, harness.config, harness.physics, kTick);

        // Only while the body is still on its way up
        if (state.position.y < 0.9f)
        {
            for (int side = 0; side < 2; ++side)
            {
                highestFoot = std::max(highestFoot, harness.Bone(harness.Rig().foot[side]).y);
            }
        }
    }

    INFO("while still climbing, the highest a foot reached was y " << highestFoot
                                                                  << ", with the ledge at 1.1");
    // A foot is up on the ledge before the body arrives there
    CHECK(highestFoot > 1.08f);
}

TEST_CASE("A ragdoll stays out of the walls beside it", "[body][ragdoll]")
{
    // The only collision a falling body had was a floor height
    BodyHarness harness;
    // A wall a little way to the right of the spawn
    const float wallX = 0.55f;
    harness.physics.CreateBox({0.5f, 2.0f, 4.0f}, Transform{{wallX + 0.5f, 2.0f, 0.0f}},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.Settle(60);

    // Knocked hard into it
    harness.body.Collapse({14.0f, 1.0f, 0.0f});
    float deepest = 0.0f;
    for (int i = 0; i < 240; ++i)
    {
        harness.Tick();
        for (const glm::vec3& joint : harness.body.GetRagdoll().Points())
        {
            deepest = std::max(deepest, joint.x - wallX);
        }
    }

    INFO("the furthest a joint got past the wall face was " << deepest * 100.0f << " cm");
    CHECK(deepest < 0.02f);
}

TEST_CASE("A ragdoll limb is not flicked onto a step it is dragged over", "[body][ragdoll]")
{
    BodyHarness harness;
    harness.physics.CreateBox({1.0f, 0.25f, 4.0f}, Transform{{1.4f, 0.25f, 0.0f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.Settle(60);

    harness.body.Collapse({11.0f, 2.0f, 0.0f});
    std::vector<glm::vec3> previous = harness.body.GetRagdoll().Points();
    float worst = 0.0f;
    for (int i = 0; i < 300; ++i)
    {
        harness.Tick();
        const std::vector<glm::vec3>& now = harness.body.GetRagdoll().Points();
        if (now.size() == previous.size())
        {
            for (size_t j = 0; j < now.size(); ++j)
            {
                worst = std::max(worst, now[j].y - previous[j].y);
            }
        }
        previous = now;
    }

    INFO("the furthest a joint rose in one tick was " << worst * 1000.0f << " mm");
    // A joint riding up onto a step climbs it
    CHECK(worst < 0.09f);
}

TEST_CASE("The legs come back under you at the top of a climb", "[body][pose][mantle]")
{
    // Getting up is only half of it
    BodyHarness harness;
    harness.physics.CreateBox({2.0f, 0.55f, 2.0f}, Transform{{0.0f, 0.55f, -2.6f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.Settle(60);

    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    bool climbed = false;
    for (int i = 0; i < 400 && !climbed; ++i)
    {
        // Climbing is on the jump key
        harness.input.jump = i % 20 == 0;
        harness.Tick();
        harness.input.jump = false;
        climbed = harness.State().mantling;
    }
    REQUIRE(climbed);
    // Through the top of the climb and out the other side
    float worst = 0.0f;
    float at = 0.0f;
    float lowest = 10.0f;
    int sinceTop = -1;
    for (int i = 0; i < 150; ++i)
    {
        harness.Tick();
        if (!harness.State().mantling && sinceTop < 0)
        {
            sinceTop = 0;
        }
        else if (sinceTop >= 0)
        {
            ++sinceTop;
        }
        const glm::vec3 body = harness.State().position;
        // Only over the handover
        if (body.y < 1.05f || sinceTop < 0 || sinceTop > 30)
        {
            continue;
        }
        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);
            const glm::vec2 out{foot.x - body.x, foot.z - body.z};
            if (glm::length(out) > worst)
            {
                worst = glm::length(out);
                at = static_cast<float>(i) / 60.0f;
            }
            lowest = std::min(lowest, foot.y - body.y);
        }
    }

    INFO("over the handover at the top, the furthest a foot got from under the body was "
         << worst << " m, " << at << " s in, and the lowest was " << lowest << " m below it");
    CHECK(worst < 0.56f);
    CHECK(lowest > -0.20f);
}

TEST_CASE("Lying down and looking at the floor keeps the barrel out of it",
          "[body][pose][weapons][prone]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);

    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);
    REQUIRE(harness.State().stance == PlayerStance::Prone);

    float deepest = 0.0f;
    float at = 0.0f;
    float worstTip = 0.0f;
    for (int step = 0; step <= 20; ++step)
    {
        const float pitch = -glm::radians(4.5f) * static_cast<float>(step); // down to -90
        harness.input.pitch = pitch;
        harness.Settle(30);

        const glm::vec3 muzzle = harness.body.MuzzlePoint();
        if (-muzzle.y > deepest)
        {
            deepest = -muzzle.y;
            at = glm::degrees(pitch);
        }
        worstTip = std::max(worstTip, harness.body.MuzzleTipDegrees());
    }

    INFO("the muzzle got " << deepest * 100.0f << " cm under the floor, looking " << at
                           << " degrees down, and the drop reached " << worstTip << " degrees");
    // The floor is at zero
    CHECK(deepest < 0.02f);
    // The weapon is not being swung about to get there
    CHECK(worstTip < 20.0f);
}

TEST_CASE("Standing on a slope puts both feet on the slope", "[body][pose]")
{
    // A foot keeps the height of the surface it landed on
    BodyHarness harness;
    const float tilt = glm::radians(18.0f);
    harness.physics.CreateBox({6.0f, 0.5f, 6.0f},
                              Transform{{0.0f, 0.0f, -3.0f}, glm::angleAxis(tilt, glm::vec3(0, 0, 1))},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.player.Teleport({0.0f, 1.2f, -3.0f});
    harness.Settle(180);
    REQUIRE(harness.State().grounded);

    float worstGap = 0.0f;
    float at = 0.0f;
    for (int step = 0; step <= 24; ++step)
    {
        harness.input.yaw = glm::radians(15.0f) * static_cast<float>(step);
        harness.Settle(180); // Any step it takes for the turn done with

        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 foot = harness.Bone(harness.Rig().foot[side]);
            // What is actually under that foot
            const RayHit under = harness.physics.RayCast(foot + glm::vec3(0.0f, 1.0f, 0.0f),
                                                         glm::vec3(0.0f, -1.0f, 0.0f), 3.0f);
            if (!under)
            {
                continue;
            }
            const float gap = std::abs(foot.y - under.position.y - harness.Rig().ankleHeight);
            if (gap > worstGap)
            {
                worstGap = gap;
                at = glm::degrees(harness.input.yaw);
            }
        }
    }

    INFO("the worst a foot sat from the surface under it was " << worstGap * 100.0f
         << " cm, facing " << at << " degrees");
    // An ankle's height above whatever is under it, all the way round
    CHECK(worstGap < 0.03f);
}

TEST_CASE("Walking up a slope does not rock the hips from side to side", "[body][gait][slope]")
{
    // The hips tilt to follow the ground across them
    BodyHarness harness(15.0f);
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(180);

    // Up the slope, which is forward
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(120);

    // The pelvis's own up axis, against the world's
    const auto rollOf = [&]()
    {
        const glm::vec3 up = glm::normalize(glm::vec3(harness.body.GetPose().Global(harness.Rig().pelvis)[1]));
        const glm::vec3 right{std::cos(harness.input.yaw), 0.0f, std::sin(harness.input.yaw)};
        return std::asin(std::clamp(glm::dot(up, right), -1.0f, 1.0f));
    };

    // Two full strides is plenty
    float lowest = 1.0f;
    float highest = -1.0f;
    bool stepped = false;
    const float startPhase = harness.State().stridePhase;
    for (int i = 0; i < 180; ++i)
    {
        harness.Tick();
        const float roll = rollOf();
        lowest = std::min(lowest, roll);
        highest = std::max(highest, roll);
        if (i > 30 && std::abs(harness.State().stridePhase - startPhase) > 0.4f)
        {
            stepped = true;
        }
    }

    // The gait really did run, or this measured a statue and proves nothing
    REQUIRE(stepped);
    const float slopeSwing = glm::degrees(highest - lowest);

    // A walk sways its hips on purpose, and that sway is in this reading too
    BodyHarness flat;
    flat.SetStance(PlayerStance::Standing);
    flat.Settle(180);
    flat.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    flat.Settle(120);
    float flatLow = 1.0f;
    float flatHigh = -1.0f;
    for (int i = 0; i < 180; ++i)
    {
        flat.Tick();
        const glm::vec3 up =
            glm::normalize(glm::vec3(flat.body.GetPose().Global(flat.Rig().pelvis)[1]));
        const glm::vec3 right{std::cos(flat.input.yaw), 0.0f, std::sin(flat.input.yaw)};
        const float roll = std::asin(std::clamp(glm::dot(up, right), -1.0f, 1.0f));
        flatLow = std::min(flatLow, roll);
        flatHigh = std::max(flatHigh, roll);
    }
    const float flatSwing = glm::degrees(flatHigh - flatLow);

    INFO("hip roll swung " << slopeSwing << " degrees on the slope and " << flatSwing
                           << " on the flat");
    // Reading the slope off the feet added roll on top of that sway
    CHECK(slopeSwing < flatSwing + 1.0f);
}

TEST_CASE("The hips stay level on a cross slope", "[body][gait][slope]")
{
    BodyHarness harness(15.0f);
    harness.SetStance(PlayerStance::Standing);
    harness.input.yaw = glm::half_pi<float>();
    harness.Settle(240);

    const glm::vec3 up = glm::normalize(glm::vec3(harness.body.GetPose().Global(harness.Rig().pelvis)[1]));
    const glm::vec3 right{std::cos(harness.input.yaw), 0.0f, std::sin(harness.input.yaw)};
    const float rollDegrees = glm::degrees(std::asin(std::clamp(glm::dot(up, right), -1.0f, 1.0f)));

    INFO("hip roll on a 15 degree cross slope: " << rollDegrees << " degrees");
    CHECK(std::abs(rollDegrees) < 1.0f);
}

TEST_CASE("Both feet still reach the ground across a slope", "[body][gait][slope]")
{
    // The cost of holding the hips level
    const float slope = GENERATE(15.0f, 25.0f, 35.0f);
    BodyHarness harness(slope);
    harness.SetStance(PlayerStance::Standing);
    harness.input.yaw = glm::half_pi<float>();
    harness.Settle(240);

    // Straight down from each ankle to whatever is under it
    const auto clearance = [&](BoneIndex bone)
    {
        const glm::vec3 foot = harness.Bone(bone);
        const RayHit hit = harness.physics.RayCast(foot + glm::vec3(0.0f, 1.0f, 0.0f),
                                                  glm::vec3(0.0f, -1.0f, 0.0f), 4.0f);
        REQUIRE(hit);
        return foot.y - hit.position.y;
    };

    const float left = clearance(harness.Rig().foot[0]);
    const float right = clearance(harness.Rig().foot[1]);
    INFO("on a " << slope << " degree cross slope the ankles sit " << left << " m and " << right
                 << " m above it");
    // An ankle sits above the sole
    CHECK(std::abs(left - right) < 0.04f);
    CHECK(left < harness.Rig().ankleHeight + 0.04f);
    CHECK(right < harness.Rig().ankleHeight + 0.04f);
}

TEST_CASE("Reloading on your front keeps both hands above the floor", "[body][pose][weapon][prone]")
{
    BodyHarness harness(0.0f);
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_carbine";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(300);
    REQUIRE(harness.State().stance == PlayerStance::Prone);

    constexpr float kUnderTheFloor = -0.01f;
    float lowest = 10.0f;
    float lowestAt = 0.0f;
    for (int step = 0; step <= 40; ++step)
    {
        PlayerBody::WeaponPose pose;
        pose.reloading = true;
        pose.reload = static_cast<float>(step) / 40.0f;
        harness.body.SetWeaponPose(pose);
        harness.Tick();

        for (int side = 0; side < 2; ++side)
        {
            const float y = harness.Bone(harness.Rig().hand[static_cast<size_t>(side)]).y;
            if (y < lowest)
            {
                lowest = y;
                lowestAt = pose.reload;
            }
        }
    }

    INFO("lowest hand was at y = " << lowest << " during reload " << lowestAt);
    CHECK(lowest > kUnderTheFloor);
}

TEST_CASE("The weapon stays put on screen as the view pitches", "[body][pose][weapon]")
{
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }
    harness.Settle(120);

    const auto inView = [&]()
    {
        const float yaw = harness.input.yaw;
        const float pitch = harness.input.pitch;
        const glm::vec3 forward{std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                                -std::cos(yaw) * std::cos(pitch)};
        const glm::vec3 right{std::cos(yaw), 0.0f, std::sin(yaw)};
        const glm::vec3 up = glm::cross(right, forward);
        const glm::vec3 offset = harness.body.WeaponOrigin() - harness.View().eyePosition;
        return glm::vec3(glm::dot(offset, right), glm::dot(offset, up), glm::dot(offset, forward));
    };

    harness.input.pitch = 0.0f;
    harness.Settle(60);
    const glm::vec3 level = inView();

    float worst = 0.0f;
    float worstAt = 0.0f;
    // Up to fifty-five degrees
    for (float look = -70.0f; look <= 55.0f; look += 10.0f)
    {
        harness.input.pitch = glm::radians(look);
        harness.Settle(60);
        const glm::vec3 now = inView();
        const float moved = glm::length(now - level);
        if (moved > worst)
        {
            worst = moved;
            worstAt = look;
        }
    }

    INFO("the weapon moved " << worst << " m in the view frame, worst at " << worstAt
                             << " degrees; level offset was " << level.x << ", " << level.y << ", "
                             << level.z);
    // Some movement is wanted
    CHECK(worst < 0.22f);
}

TEST_CASE("Looking near straight up keeps the firing hand low and the other where it holds the weapon",
          "[body][pose][weapon]")
{
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }
    harness.Settle(120);

    const auto heightAboveEye = [&](float lookDegrees)
    {
        harness.input.pitch = glm::radians(lookDegrees);
        harness.Settle(90);
        return harness.Bone(harness.Rig().hand[1]).y - harness.View().eyePosition.y;
    };
    const auto supportOnWeapon = [&]
    { return glm::inverse(harness.body.WeaponRotation()) * (harness.Bone(harness.Rig().hand[0]) - harness.body.WeaponOrigin()); };

    // Level, and at the top of the range
    const float atLevel = heightAboveEye(0.0f);
    const glm::vec3 heldLevel = supportOnWeapon();
    const float atSteep = heightAboveEye(85.0f);
    const float slid = glm::distance(supportOnWeapon(), heldLevel);
    INFO("the firing hand sat " << atLevel * 100.0f << " cm above the eye level, and " << atSteep * 100.0f
                                << " cm looking up 85 degrees; the other slid " << slid * 100.0f << " cm on the weapon");
    CHECK(atLevel < 0.0f);
    CHECK(atSteep < 0.0f);
    CHECK(slid < 0.02f);

    harness.input.pitch = glm::radians(85.0f);
    harness.Settle(90);
    const float steepHold = harness.body.WeaponOrigin().y - harness.View().eyePosition.y;
    harness.input.pitch = 0.0f;
    harness.Settle(90);
    const float levelHold = harness.body.WeaponOrigin().y - harness.View().eyePosition.y;
    INFO("weapon origin sat " << levelHold << " m below the eye level, " << steepHold
                              << " m looking up");
    CHECK(steepHold > levelHold);
}

TEST_CASE("Diagnostic: the weapon's height against a low wall", "[.][body][weapon][diag]")
{
    // The player's report is about where the weapon *is*
    std::string table = "\n  wall top   look   origin-eye (m)   muzzle-eye (m)\n";
    for (float top = 0.90f; top <= 1.80f; top += 0.30f)
    {
        BodyHarness harness;
        WeaponDefinition definition;
        ModelAsset model;
        if (!LoadShippedCarbine(harness, definition, model))
        {
            WARN("no shipped carbine to test against");
            return;
        }
        harness.Settle(90);
        const float half = top * 0.5f;
        harness.physics.CreateBox({2.0f, half, 0.4f}, Transform{{0.0f, half, -0.9f}}, BodyMotion::Static);
        harness.physics.OptimizeBroadPhase();
        harness.input.yaw = 0.0f;
        harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
        harness.Settle(150);

        for (float look = 0.0f; look <= 80.0f; look += 20.0f)
        {
            harness.input.pitch = glm::radians(look);
            harness.Settle(60);
            const float eye = harness.View().eyePosition.y;
            table += "    " + std::to_string(top) + "    " + std::to_string(look) + "    " +
                     std::to_string(harness.body.WeaponOrigin().y - eye) + "    " +
                     std::to_string(harness.body.MuzzlePoint().y - eye) + "\n";
        }
    }
    WARN(table);
}

TEST_CASE("Diagnostic: where the muzzle correction jumps", "[.][body][weapon][diag]")
{
    // Sweeps the height of a wall's top edge and, for each
    std::string table = "\n  wall top   worst step (deg)   at look\n";
    for (float top = 1.10f; top <= 2.30f; top += 0.15f)
    {
        BodyHarness harness;
        WeaponDefinition definition;
        ModelAsset model;
        if (!LoadShippedCarbine(harness, definition, model))
        {
            WARN("no shipped carbine to test against");
            return;
        }
        harness.Settle(90);

        const float halfHeight = top * 0.5f;
        harness.physics.CreateBox({2.0f, halfHeight, 0.4f},
                                  Transform{{0.0f, halfHeight, -0.9f}}, BodyMotion::Static);
        harness.physics.OptimizeBroadPhase();
        harness.input.yaw = 0.0f;
        harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
        harness.Settle(150);

        float previous = 0.0f;
        float worst = 0.0f;
        float worstAt = 0.0f;
        bool first = true;
        for (float look = -30.0f; look <= 60.0f; look += 1.0f)
        {
            harness.input.pitch = glm::radians(look);
            harness.Settle(40);
            const glm::vec3 barrel =
                glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
            const float degrees = glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
            if (!first && std::abs(degrees - previous) > worst)
            {
                worst = std::abs(degrees - previous);
                worstAt = look;
            }
            first = false;
            previous = degrees;
        }
        table += "    " + std::to_string(top) + "      " + std::to_string(worst) + "        " +
                 std::to_string(worstAt) + "\n";
    }
    WARN(table);
}

TEST_CASE("The weapon does not jump as the barrel passes a wall's top edge", "[body][pose][weapon]")
{
    // Standing against something and looking slowly up
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }
    harness.Settle(120);

    // A wall with its top edge just above where the barrel sits
    harness.physics.CreateBox({2.0f, 0.7f, 0.4f}, Transform{{0.0f, 0.7f, -0.9f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.input.yaw = 0.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(150);

    // Sweep the view up through the crossing in small steps
    float previous = 0.0f;
    float worst = 0.0f;
    float worstAt = 0.0f;
    bool first = true;
    for (float look = -20.0f; look <= 45.0f; look += 1.0f)
    {
        harness.input.pitch = glm::radians(look);
        harness.Settle(40);
        const glm::vec3 barrel =
            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
        const float degrees = glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
        if (!first && std::abs(degrees - previous) > worst)
        {
            worst = std::abs(degrees - previous);
            worstAt = look;
        }
        first = false;
        previous = degrees;
    }

    INFO("the barrel moved at most " << worst << " degrees for one degree of looking up, at " << worstAt);
    // It was forty-five
    CHECK(worst < 15.0f);
}

TEST_CASE("Looking up keeps raising the weapon without standing it on end", "[body][pose][weapon]")
{
    // Two failures at once, from opposite directions
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }
    harness.Settle(120);

    const auto barrelDegrees = [&](float lookDegrees)
    {
        harness.input.pitch = glm::radians(lookDegrees);
        harness.Settle(90);
        const glm::vec3 barrel =
            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
        return glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
    };

    float previous = barrelDegrees(0.0f);
    float highest = previous;
    for (float look = 10.0f; look <= 85.0f; look += 15.0f)
    {
        const float now = barrelDegrees(look);
        INFO("looking up " << look << " degrees puts the barrel at " << now
                           << ", from " << previous);
        // Still rising
        CHECK(now > previous + 0.1f);
        previous = now;
        highest = std::max(highest, now);
    }

    INFO("the barrel reached " << highest << " degrees above horizontal");
    // Still not presenting arms
    CHECK(highest < 80.0f);
    CHECK(highest > 60.0f);
}

TEST_CASE("Against a wall the barrel stays where the correction still works", "[body][pose][weapon]")
{
    // The other half of the limit above
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }
    harness.physics.CreateBox({4.0f, 1.6f, 0.15f}, Transform{{0.0f, 1.6f, -1.0f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.Settle(120);

    // What matters is not how high it gets but that it never jumps
    float previous = 0.0f;
    bool first = true;
    float worstJump = 0.0f;
    float worstAt = 0.0f;
    for (float look = 0.0f; look <= 85.0f; look += 2.5f)
    {
        harness.input.pitch = glm::radians(look);
        harness.Settle(90);
        const glm::vec3 barrel =
            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
        const float now = glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
        if (!first)
        {
            const float jump = std::abs(now - previous);
            if (jump > worstJump)
            {
                worstJump = jump;
                worstAt = look;
            }
        }
        previous = now;
        first = false;
    }
    INFO("worst barrel step was " << worstJump << " degrees, at a look of " << worstAt);
    CHECK(worstJump < 10.0f);
}

TEST_CASE("Pressed against a tall wall the weapon never goes above the eye", "[body][pose][weapon]")
{
    // The reported case, as geometry
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }
    // Taller than the player and right in front of them
    harness.physics.CreateBox({3.0f, 1.2f, 1.5f}, Transform{{0.0f, 1.2f, -2.0f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    // Walk into it and stay there
    harness.input.move = {0.0f, 1.0f};
    harness.Settle(180);

    float worstAboveEye = -10.0f;
    float worstAt = 0.0f;
    for (float look = -20.0f; look <= 85.0f; look += 5.0f)
    {
        harness.input.pitch = glm::radians(look);
        harness.Settle(90);
        const float eye = harness.View().eyePosition.y;
        // The hands, which is what was reported
        const float highest = std::max(harness.Bone(harness.Rig().hand[0]).y,
                                       harness.Bone(harness.Rig().hand[1]).y);
        const float above = highest - eye;
        if (above > worstAboveEye)
        {
            worstAboveEye = above;
            worstAt = look;
        }
    }

    INFO("the hands reached " << worstAboveEye * 100.0f << " cm above the eye, looking up "
                              << worstAt << " degrees");
    // Hands belong in front of the chest
    CHECK(worstAboveEye < 0.0f);
}

TEST_CASE("Walking into a wall leaves the weapon in front of the player", "[body][pose][weapon]")
{
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    EquipSynthetic(harness, weapon);
    harness.Settle(120);

    // A crate, chest high, right where the player is walking
    harness.physics.CreateBox({1.2f, 0.75f, 1.2f}, Transform{{0.0f, 0.75f, -1.6f}},
                              BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.input.yaw = 0.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(180);
    harness.input.move = glm::vec2(0.0f);
    harness.Settle(60);

    const glm::vec3 origin = harness.body.WeaponOrigin();
    const glm::vec3 muzzle = harness.body.MuzzlePoint();
    const glm::vec3 eye = harness.View().eyePosition;
    const glm::vec3 barrel = glm::normalize(muzzle - origin);
    const glm::vec3 look{std::sin(harness.input.yaw), 0.0f, -std::cos(harness.input.yaw)};

    INFO("weapon origin " << origin.x << ", " << origin.y << ", " << origin.z << "; muzzle "
                          << muzzle.x << ", " << muzzle.y << ", " << muzzle.z << "; eye "
                          << eye.x << ", " << eye.y << ", " << eye.z);

    // In front of the eye
    CHECK(glm::dot(origin - eye, look) > -0.15f);
    // Not standing on end
    CHECK(std::abs(barrel.y) < 0.87f);
    // Still pointing more or less where the player is looking
    CHECK(glm::dot(glm::vec3(barrel.x, 0.0f, barrel.z), look) > 0.0f);
}

TEST_CASE("No wall and no angle stands the weapon on end", "[body][pose][weapon]")
{
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    REQUIRE(LoadShippedCarbine(harness, definition, model));

    harness.physics.CreateBox({4.0f, 2.0f, 0.5f}, Transform{{0.0f, 2.0f, -1.3f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.input.yaw = 0.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(180);
    harness.input.move = glm::vec2(0.0f);

    const auto elevationOf = [&]()
    {
        const glm::vec3 barrel =
            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
        return glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
    };

    float highest = -180.0f;
    float highestAt = 0.0f;
    PlayerBody::HoldTrace highestTrace;
    float worstJump = 0.0f;
    float worstJumpAt = 0.0f;
    float previous = 0.0f;
    bool first = true;
    for (int step = 0; step <= 32; ++step)
    {
        const float pitch = -80.0f + 5.0f * static_cast<float>(step);
        harness.input.pitch = glm::radians(pitch);
        harness.Settle(40);
        const float elevation = elevationOf();
        if (elevation > highest)
        {
            highest = elevation;
            highestAt = pitch;
            highestTrace = harness.body.LastHoldTrace();
        }
        if (!first && std::abs(elevation - previous) > worstJump)
        {
            worstJump = std::abs(elevation - previous);
            worstJumpAt = pitch;
        }
        previous = elevation;
        first = false;
    }

    INFO("barrel reached " << highest << " degrees at look " << highestAt
                           << ", and moved at most " << worstJump << " degrees per five of look, at "
                           << worstJumpAt << "; there the carry was pitched " << highestTrace.carryPitchDeg << ", the tip "
                           << highestTrace.tipDeg);
    // Never pointing at the sky
    CHECK(highest < 25.0f);
    // No cliff
    CHECK(worstJump < 20.0f);
}

TEST_CASE("Which way the muzzle goes at a wall", "[.][body][weapon][diagnose]")
{
    // Not run by default
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    REQUIRE(LoadShippedCarbine(harness, definition, model));

    harness.physics.CreateBox({4.0f, 2.0f, 0.5f}, Transform{{0.0f, 2.0f, -1.3f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.input.yaw = 0.0f;
    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(180);
    harness.input.move = glm::vec2(0.0f);

    std::string table = "\n  look   barrel   tip\n";
    for (int step = 0; step <= 16; ++step)
    {
        harness.input.pitch = glm::radians(-80.0f + 10.0f * static_cast<float>(step));
        harness.Settle(40);
        const glm::vec3 barrel =
            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
        const float elevation = glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
        table += "  " + std::to_string(static_cast<int>(glm::degrees(harness.input.pitch))) +
                 "     " + std::to_string(static_cast<int>(elevation)) + "     " +
                 std::to_string(static_cast<int>(harness.body.MuzzleTipDegrees())) + "\n";
    }
    WARN(table);
}

TEST_CASE("Standing on a slope holds still", "[.][body][gait][slope][diagnose]")
{
    // Not run by default
    BodyHarness harness(15.0f);
    harness.SetStance(PlayerStance::Standing);
    harness.Settle(300);

    std::string table = "\n   eye      Lfoot     Rfoot     pos.y\n";
    for (int i = 0; i < 30; ++i)
    {
        harness.Tick();
        const float eye = harness.View().eyePosition.y;
        const float left = harness.Bone(harness.Rig().foot[0]).y;
        const float right = harness.Bone(harness.Rig().foot[1]).y;
        table += "  " + std::to_string(eye).substr(0, 7) + "  " + std::to_string(left).substr(0, 7) +
                 "  " + std::to_string(right).substr(0, 7) + "  " +
                 std::to_string(harness.State().position.y).substr(0, 7) + "\n";
    }
    WARN(table);
}

TEST_CASE("Standing on the real ramp geometry", "[.][body][gait][slope][diagnose]")
{
    // Not run by default
    BodyHarness harness;
    constexpr float rampLength = 6.0f;
    const float height = rampLength * std::tan(glm::radians(25.0f));
    const MeshData rampData = Primitives::Ramp(3.0f, rampLength, height);
    // The ramp rises towards +Z, from z = 1 to z = 7
    harness.physics.CreateMeshBody(rampData, Transform{{0.0f, 0.0f, 1.0f}});
    harness.physics.OptimizeBroadPhase();

    // Walk onto it and then stop
    harness.input.yaw = glm::pi<float>();
    harness.SetTravel(glm::vec3(0.0f, 0.0f, 1.0f));
    harness.Settle(150);
    harness.input.move = glm::vec2(0.0f);
    harness.Settle(120);

    std::string table = "\n   eye      Lfoot     Rfoot     pos.y    grounded\n";
    for (int i = 0; i < 30; ++i)
    {
        harness.Tick();
        table += "  " + std::to_string(harness.View().eyePosition.y).substr(0, 7) + "  " +
                 std::to_string(harness.Bone(harness.Rig().foot[0]).y).substr(0, 7) + "  " +
                 std::to_string(harness.Bone(harness.Rig().foot[1]).y).substr(0, 7) + "  " +
                 std::to_string(harness.State().position.y).substr(0, 7) + "  " +
                 (harness.State().grounded ? "yes" : "NO") + "\n";
    }
    WARN(table);
}

TEST_CASE("Walking up a ramp with the frame rate above the tick rate", "[.][body][gait][slope][diagnose]")
{
    // Not run by default
    BodyHarness harness;
    constexpr float rampLength = 6.0f;
    const float height = rampLength * std::tan(glm::radians(25.0f));
    const MeshData rampData = Primitives::Ramp(3.0f, rampLength, height);
    harness.physics.CreateMeshBody(rampData, Transform{{0.0f, 0.0f, 1.0f}});
    harness.physics.OptimizeBroadPhase();

    harness.input.yaw = glm::pi<float>();
    harness.SetTravel(glm::vec3(0.0f, 0.0f, 1.0f));
    harness.Settle(120);

    std::string table = "\n  alpha    eye      Lfoot     Rfoot\n";
    for (int step = 0; step < 12; ++step)
    {
        harness.player.Step(harness.input, kTick);
        harness.physics.Step(kTick);
        for (int sub = 1; sub <= 3; ++sub)
        {
            const float alpha = static_cast<float>(sub) / 3.0f;
            harness.Render(alpha, kTick / 3.0f);
            table += "   " + std::to_string(alpha).substr(0, 4) + "   " +
                     std::to_string(harness.View().eyePosition.y).substr(0, 7) + "  " +
                     std::to_string(harness.Bone(harness.Rig().foot[0]).y).substr(0, 7) + "  " +
                     std::to_string(harness.Bone(harness.Rig().foot[1]).y).substr(0, 7) + "\n";
        }
    }
    WARN(table);
}

TEST_CASE("Walking up a ramp does not judder at high frame rates", "[body][gait][slope]")
{
    // The simulation runs at sixty and the game draws as fast as it can
    BodyHarness harness;
    constexpr float rampLength = 6.0f;
    const float height = rampLength * std::tan(glm::radians(25.0f));
    const MeshData rampData = Primitives::Ramp(3.0f, rampLength, height);
    harness.physics.CreateMeshBody(rampData, Transform{{0.0f, 0.0f, 1.0f}});
    harness.physics.OptimizeBroadPhase();

    // The ramp rises towards +Z
    harness.input.yaw = glm::pi<float>();
    harness.SetTravel(glm::vec3(0.0f, 0.0f, 1.0f));
    harness.Settle(120);

    float worstDrop = 0.0f;
    float previous = harness.View().eyePosition.y;
    for (int step = 0; step < 24; ++step)
    {
        harness.player.Step(harness.input, kTick);
        harness.physics.Step(kTick);
        for (int sub = 1; sub <= 3; ++sub)
        {
            harness.Render(static_cast<float>(sub) / 3.0f, kTick / 3.0f);
            const float eye = harness.View().eyePosition.y;
            worstDrop = std::max(worstDrop, previous - eye);
            previous = eye;
        }
    }

    INFO("worst backward step of the eye while climbing: " << worstDrop * 1000.0f << " mm");
    // Climbing steadily, the eye only rises
    CHECK(worstDrop < 0.001f);
}

TEST_CASE("How fast the legs cycle on a slope", "[.][body][gait][slope][diagnose]")
{
    // Not run by default
    const auto measure = [](float slopeDegrees, bool uphill)
    {
        BodyHarness harness(slopeDegrees);
        harness.SetStance(PlayerStance::Standing);
        harness.input.yaw = uphill ? 0.0f : glm::pi<float>();
        // The harness tilts the ground about X so that -Z is uphill
        harness.SetTravel(glm::vec3(0.0f, 0.0f, uphill ? -1.0f : 1.0f));
        harness.Settle(180);

        const float startPhase = harness.State().strideDistance;
        float speed = 0.0f;
        constexpr int kTicks = 120;
        for (int i = 0; i < kTicks; ++i)
        {
            harness.Tick();
            speed += glm::length(glm::vec2(harness.State().velocity.x, harness.State().velocity.z));
        }
        const float ticks = static_cast<float>(kTicks);
        return std::make_pair((harness.State().strideDistance - startPhase) / (ticks * kTick),
                              speed / ticks);
    };

    std::string table = "\n  case          stride m/s   horizontal m/s\n";
    const auto row = [&](const char* name, std::pair<float, float> result)
    {
        table += "  " + std::string(name) + "   " + std::to_string(result.first).substr(0, 6) +
                 "      " + std::to_string(result.second).substr(0, 6) + "\n";
    };
    row("flat    ", measure(0.0f, true));
    row("up 15   ", measure(15.0f, true));
    row("down 15 ", measure(15.0f, false));
    row("up 25   ", measure(25.0f, true));
    row("down 25 ", measure(25.0f, false));
    WARN(table);
}

TEST_CASE("How far the feet travel on a slope", "[.][body][gait][slope][diagnose]")
{
    // Not run by default
    const auto measure = [](float slopeDegrees, bool uphill)
    {
        BodyHarness harness(slopeDegrees);
        harness.SetStance(PlayerStance::Standing);
        harness.input.yaw = uphill ? 0.0f : glm::pi<float>();
        harness.SetTravel(glm::vec3(0.0f, 0.0f, uphill ? -1.0f : 1.0f));
        harness.Settle(180);

        float widest = 0.0f;
        for (int i = 0; i < 120; ++i)
        {
            harness.Tick();
            const glm::vec3 left = harness.Bone(harness.Rig().foot[0]);
            const glm::vec3 right = harness.Bone(harness.Rig().foot[1]);
            // Along the direction of travel
            widest = std::max(widest, std::abs(left.z - right.z));
        }
        return widest;
    };

    std::string table = "\n  case        widest stride (m)\n";
    table += "  flat        " + std::to_string(measure(0.0f, true)).substr(0, 6) + "\n";
    table += "  up 15       " + std::to_string(measure(15.0f, true)).substr(0, 6) + "\n";
    table += "  down 15     " + std::to_string(measure(15.0f, false)).substr(0, 6) + "\n";
    table += "  up 25       " + std::to_string(measure(25.0f, true)).substr(0, 6) + "\n";
    table += "  down 25     " + std::to_string(measure(25.0f, false)).substr(0, 6) + "\n";
    WARN(table);
}

TEST_CASE("Whether the legs run out of reach on a slope", "[.][body][gait][slope][diagnose]")
{
    // Not run by default
    const auto measure = [](float slopeDegrees, bool uphill)
    {
        BodyHarness harness(slopeDegrees);
        harness.SetStance(PlayerStance::Standing);
        harness.input.yaw = uphill ? 0.0f : glm::pi<float>();
        harness.SetTravel(glm::vec3(0.0f, 0.0f, uphill ? -1.0f : 1.0f));
        harness.Settle(180);

        const float legLength = harness.Rig().upperLegLength + harness.Rig().lowerLegLength;
        float worst = 0.0f;
        for (int i = 0; i < 120; ++i)
        {
            harness.Tick();
            for (int side = 0; side < 2; ++side)
            {
                const glm::vec3 hip = harness.Bone(harness.Rig().upperLeg[static_cast<size_t>(side)]);
                const glm::vec3 foot = harness.Bone(harness.Rig().foot[static_cast<size_t>(side)]);
                worst = std::max(worst, glm::length(foot - hip) / legLength);
            }
        }
        return worst;
    };

    std::string table = "\n  case        most extended leg (1.0 = straight)\n";
    table += "  flat        " + std::to_string(measure(0.0f, true)).substr(0, 5) + "\n";
    table += "  up 15       " + std::to_string(measure(15.0f, true)).substr(0, 5) + "\n";
    table += "  down 15     " + std::to_string(measure(15.0f, false)).substr(0, 5) + "\n";
    table += "  up 25       " + std::to_string(measure(25.0f, true)).substr(0, 5) + "\n";
    table += "  down 25     " + std::to_string(measure(25.0f, false)).substr(0, 5) + "\n";
    WARN(table);
}

TEST_CASE("The legs are not at full stretch walking up a slope", "[body][gait][slope]")
{
    // The proportions leave almost nothing spare
    const auto worstExtension = [](float slopeDegrees, bool uphill)
    {
        BodyHarness harness(slopeDegrees);
        harness.SetStance(PlayerStance::Standing);
        harness.input.yaw = uphill ? 0.0f : glm::pi<float>();
        harness.SetTravel(glm::vec3(0.0f, 0.0f, uphill ? -1.0f : 1.0f));
        harness.Settle(180);

        const float legLength = harness.Rig().upperLegLength + harness.Rig().lowerLegLength;
        float worst = 0.0f;
        for (int i = 0; i < 120; ++i)
        {
            harness.Tick();
            for (int side = 0; side < 2; ++side)
            {
                const glm::vec3 hip = harness.Bone(harness.Rig().upperLeg[static_cast<size_t>(side)]);
                const glm::vec3 foot = harness.Bone(harness.Rig().foot[static_cast<size_t>(side)]);
                worst = std::max(worst, glm::length(foot - hip) / legLength);
            }
        }
        return worst;
    };

    const float flat = worstExtension(0.0f, true);
    const float up15 = worstExtension(15.0f, true);
    const float up25 = worstExtension(25.0f, true);
    INFO("worst leg extension: flat " << flat << ", up 15 " << up15 << ", up 25 " << up25);

    // Not straight
    CHECK(up15 < 0.985f);
    CHECK(up25 < 0.985f);
    CHECK(up15 <= flat + 0.01f);
}

TEST_CASE("Hunting for any pose that points the barrel at the sky", "[.][body][weapon][diagnose]")
{
    // Not run by default
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    REQUIRE(LoadShippedCarbine(harness, definition, model));

    harness.physics.CreateBox({4.0f, 2.0f, 0.5f}, Transform{{0.0f, 2.0f, -1.3f}}, BodyMotion::Static);
    harness.physics.CreateBox({0.8f, 0.8f, 0.8f}, Transform{{1.4f, 0.8f, 0.4f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();

    harness.SetTravel(glm::vec3(0.0f, 0.0f, -1.0f));
    harness.Settle(180);
    harness.input.move = glm::vec2(0.0f);

    float best[2] = {-180.0f, -180.0f};
    std::string where[2];
    for (int aiming = 0; aiming < 2; ++aiming)
    {
        for (int crouch = 0; crouch < 2; ++crouch)
        {
            harness.SetStance(crouch != 0 ? PlayerStance::Crouching : PlayerStance::Standing);
            for (int leanStep = -1; leanStep <= 1; ++leanStep)
            {
                harness.input.lean = static_cast<float>(leanStep);
                for (int yawStep = 0; yawStep < 8; ++yawStep)
                {
                    harness.input.yaw = glm::radians(45.0f * static_cast<float>(yawStep));
                    for (int pitchStep = 0; pitchStep <= 10; ++pitchStep)
                    {
                        PlayerBody::WeaponPose pose;
                        pose.aim = aiming != 0 ? 1.0f : 0.0f;
                        harness.body.SetWeaponPose(pose);
                        harness.input.pitch =
                            glm::radians(-80.0f + 16.0f * static_cast<float>(pitchStep));
                        harness.Settle(25);

                        const glm::vec3 barrel =
                            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
                        const float elevation =
                            glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
                        if (elevation > best[aiming])
                        {
                            best[aiming] = elevation;
                            where[aiming] = std::string(crouch ? "crouched" : "standing") +
                                            " lean " + std::to_string(leanStep) + " yaw " +
                                            std::to_string(static_cast<int>(45 * yawStep)) +
                                            " pitch " +
                                            std::to_string(static_cast<int>(-80 + 16 * pitchStep));
                        }
                    }
                }
            }
        }
    }

    WARN("\n  carried, highest: " + std::to_string(best[0]) + " degrees at " + where[0] +
         "\n  aiming,  highest: " + std::to_string(best[1]) + " degrees at " + where[1] + "\n");
}
TEST_CASE("The barrel follows the view up, standing and prone", "[body][pose][weapon]")
{
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }

    const auto barrelAt = [&](float lookDegrees)
    {
        harness.input.pitch = glm::radians(lookDegrees);
        harness.Settle(120);
        const glm::vec3 barrel =
            glm::normalize(harness.body.MuzzlePoint() - harness.body.WeaponOrigin());
        return glm::degrees(std::asin(std::clamp(barrel.y, -1.0f, 1.0f)));
    };

    harness.SetStance(PlayerStance::Standing);
    harness.Settle(120);
    const float standingHigh = barrelAt(85.0f);
    INFO("standing, an 85 degree look puts the barrel at " << standingHigh);
    CHECK(standingHigh > 70.0f);

    harness.SetStance(PlayerStance::Prone);
    harness.Settle(180);
    const float proneLevel = barrelAt(0.0f);
    const float proneHigh = barrelAt(80.0f);
    INFO("prone, the barrel went from " << proneLevel << " to " << proneHigh);
    // Lying down there is nothing above you to stop the muzzle
    CHECK(proneHigh > proneLevel + 55.0f);
    CHECK(proneHigh > 65.0f);
}
TEST_CASE("A body lying on a slope lies along it", "[body][pose][prone]")
{
    // A person walking up a ramp stays upright
    BodyHarness harness(25.0f); // the ground itself is a 25 degree slope
    harness.Settle(120);

    const auto bodyTilt = [&]()
    {
        // How far the body's own up axis is off vertical, in degrees
        const glm::vec3 up = harness.body.BodyRotationForTest() * glm::vec3(0.0f, 1.0f, 0.0f);
        return glm::degrees(std::acos(std::clamp(up.y, -1.0f, 1.0f)));
    };

    harness.SetStance(PlayerStance::Standing);
    harness.Settle(180);
    const float standing = bodyTilt();
    INFO("standing on a 25 degree slope the body is " << standing << " degrees off vertical");
    CHECK(standing < 3.0f);

    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);
    const float prone = bodyTilt();
    INFO("prone on a 25 degree slope the body is " << prone << " degrees off vertical");
    // Most of the way onto the slope
    CHECK(prone > 15.0f);
    CHECK(prone < 32.0f);
}
TEST_CASE("Diagnostic: which correction lifts the weapon at a wall", "[.][body][weapon][diag]")
{
    // Not an assertion
    BodyHarness harness;
    WeaponDefinition definition;
    ModelAsset model;
    if (!LoadShippedCarbine(harness, definition, model))
    {
        WARN("no shipped carbine to test against");
        return;
    }

    const bool withWall = GENERATE(false, true);
    if (withWall)
    {
        // Taller than the player, right in front
        harness.physics.CreateBox({3.0f, 1.4f, 1.0f}, Transform{{0.0f, 1.4f, -1.8f}},
                                  BodyMotion::Static);
        harness.physics.OptimizeBroadPhase();
    }
    harness.input.move = {0.0f, 1.0f};
    harness.Settle(200);

    WARN(std::string(withWall ? "PRESSED AGAINST A TALL WALL" : "IN THE OPEN"));
    std::string table =
        "\n look | hold | carry |  tip | tipDrop | groundLift | grip-eye | hands-eye\n";
    for (float look = 0.0f; look <= 85.0f; look += 10.0f)
    {
        harness.input.pitch = glm::radians(look);
        harness.Settle(100);
        const PlayerBody::HoldTrace& trace = harness.body.LastHoldTrace();
        const float eye = harness.View().eyePosition.y;
        const float hands = std::max(harness.Bone(harness.Rig().hand[0]).y,
                                     harness.Bone(harness.Rig().hand[1]).y) -
                            eye;
        char row[200];
        std::snprintf(row, sizeof(row),
                      "%5.0f | %4.0f | %5.0f | %4.0f | %7.3f | %10.3f | %8.3f | %8.3f\n", look,
                      trace.holdPitchDeg, trace.carryPitchDeg, trace.tipDeg, trace.tipDropM,
                      trace.groundLiftM, trace.holdAboveEyeM, hands);
        table += row;
    }
    WARN(table);
}

TEST_CASE("A crawling arm never locks straight", "[body][pose][prone]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.input.move = {0.0f, 1.0f};
    harness.Settle(240);

    float straightest = 0.0f;
    float biggestStep = 0.0f;
    float previous = -1.0f;
    for (int i = 0; i < 300; ++i)
    {
        harness.Tick();
        const glm::vec3 shoulder = harness.Bone(harness.Rig().shoulder[0]);
        const glm::vec3 elbow = harness.Bone(harness.Rig().lowerArm[0]);
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[0]);
        const glm::vec3 upper = glm::normalize(elbow - shoulder + glm::vec3(1e-6f));
        const glm::vec3 fore = glm::normalize(hand - elbow + glm::vec3(1e-6f));
        const float bend = glm::degrees(std::acos(std::clamp(glm::dot(upper, fore), -1.0f, 1.0f)));
        // 0 is straight through, 180 is folded right back
        const float straight = 180.0f - bend;
        straightest = std::max(straightest, straight);
        if (previous >= 0.0f)
        {
            biggestStep = std::max(biggestStep, std::abs(straight - previous));
        }
        previous = straight;
    }

    INFO("the arm got to " << straightest << " degrees of straight, worst step "
                           << biggestStep);
    // Never quite locked out
    CHECK(straightest < 179.0f);
    CHECK(biggestStep < 12.0f);
}

TEST_CASE("A reload clip with a hand in it moves that hand, and gives it back at the end", "[body][pose][reload]")
{
    // A reload made in the editor is the reload
    BodyHarness harness;
    WeaponDefinition weapon;
    weapon.id = 1;
    weapon.key = "test_rifle";
    weapon.size = {0.06f, 0.16f, 0.62f};
    ModelAsset model = StarterWeaponModel(weapon);
    AnimationClip clip;
    clip.name = "reload";
    clip.duration = 2.0f;
    AnimationTrack hand;
    hand.part = kLeftHandTrack;
    for (const auto& [time, offset] : {std::pair{0.0f, glm::vec3(0.0f)}, std::pair{1.0f, glm::vec3(0.0f, -0.25f, -0.1f)},
                                       std::pair{2.0f, glm::vec3(0.0f)}})
    {
        AnimationKey key;
        key.time = time;
        key.position = offset;
        hand.keys.push_back(key);
    }
    clip.tracks.push_back(hand);
    model.clips.push_back(clip);
    harness.body.SetWeaponModelForSimulation(weapon, model);

    PlayerBody::WeaponPose pose;
    harness.body.SetWeaponPose(pose);
    harness.Settle(40);
    const glm::vec3 left = harness.Bone(harness.Rig().hand[0]);
    const glm::vec3 right = harness.Bone(harness.Rig().hand[1]);

    // Half way through the reload is a second into the clip
    pose.reloading = true;
    pose.reload = 0.5f;
    for (int i = 0; i < 10; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.Settle(2);
    }
    const glm::vec3 reaching = harness.Bone(harness.Rig().hand[0]);
    INFO("left hand from " << left.y << " to " << reaching.y);
    CHECK(reaching.y < left.y - 0.12f);
    // The trigger hand has no track
    CHECK(glm::distance(harness.Bone(harness.Rig().hand[1]), right) < 0.04f);

    // At the end, back on the gun
    pose.reload = 1.0f;
    for (int i = 0; i < 10; ++i)
    {
        harness.body.SetWeaponPose(pose);
        harness.Settle(2);
    }
    CHECK(glm::distance(harness.Bone(harness.Rig().hand[0]), left) < 0.04f);
}

TEST_CASE("A body that dies under something stays under it", "[body][ragdoll]")
{
    BodyHarness harness;
    harness.SetStance(PlayerStance::Prone);
    harness.Settle(240);
    harness.physics.CreateBox({2.0f, 0.05f, 2.0f}, Transform{{0.0f, 1.05f, 0.0f}}, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    harness.body.Collapse(glm::vec3(0.0f, 0.5f, -1.0f));
    for (int i = 0; i < 480; ++i)
    {
        harness.Tick();
    }
    const HumanoidRig& rig = harness.Rig();
    for (const BoneIndex bone : {rig.pelvis, rig.chest, rig.head, rig.hand[0], rig.hand[1], rig.foot[0]})
    {
        INFO("bone at " << harness.Bone(bone).y);
        CHECK(harness.Bone(bone).y < 1.0f);
    }
}

TEST_CASE("Standing still after a walk, the feet settle once and then stay", "[body][gait]")
{
    struct Case
    {
        float yaw;
        glm::vec3 travel;
        float lean;
        bool wall = false;
        float slope = 0.0f;
    };
    const Case cases[] = {{0.0f, {0.0f, 0.0f, -1.0f}, 0.0f}, {30.0f, {0.0f, 0.0f, -1.0f}, 0.0f}, {0.0f, {1.0f, 0.0f, -1.0f}, 0.0f},
                          {45.0f, {-1.0f, 0.0f, -1.0f}, 0.0f}, {0.0f, {1.0f, 0.0f, 1.0f}, 0.0f}, {0.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
                          {0.0f, {1.0f, 0.0f, -1.0f}, 0.0f, true}, {20.0f, {1.0f, 0.0f, -0.4f}, 0.0f, true},
                          {0.0f, {1.0f, 0.0f, -1.0f}, 0.0f, false, 12.0f}, {60.0f, {-1.0f, 0.0f, 1.0f}, 0.0f, false, 18.0f},
                          {90.0f, {0.3f, 0.0f, -1.0f}, 0.0f, false, 15.0f}};
    for (const Case& walk : cases)
    {
        BodyHarness harness(walk.slope);
        if (walk.wall)
        {
            // Walked into at an angle and stopped against
            harness.physics.CreateBox({0.2f, 1.5f, 10.0f}, Transform{{1.2f, 1.5f, 0.0f}}, BodyMotion::Static);
            harness.physics.OptimizeBroadPhase();
        }
        harness.input.yaw = glm::radians(walk.yaw);
        harness.Settle();
        harness.SetTravel(walk.travel);
        harness.Settle(100);
        harness.SetTravel(glm::vec3(0.0f));
        harness.input.lean = walk.lean;
        harness.Settle(240); // the stop, squaring up, and the settling steps it takes

        float moved = 0.0f;
        float rose = 0.0f;
        glm::vec3 previous[2] = {harness.Bone(harness.Rig().foot[0]), harness.Bone(harness.Rig().foot[1])};
        for (int i = 0; i < 600; ++i)
        {
            harness.Tick();
            for (const float alpha : {0.3f, 0.6f, 0.9f})
            {
                harness.Render(alpha, kTick / 3.0f);
                for (int side = 0; side < 2; ++side)
                {
                    const glm::vec3 now = harness.Bone(harness.Rig().foot[side]);
                    moved += glm::length(now - previous[side]);
                    rose += std::abs(now.y - previous[side].y);
                    previous[side] = now;
                }
            }
        }
        INFO("yaw " << walk.yaw << ", travel " << walk.travel.x << " " << walk.travel.z << ", lean " << walk.lean << (walk.wall ? ", by a wall" : "") << ", slope " << walk.slope << ": feet moved "
                    << moved << " m (" << rose << " m up and down) in ten seconds of standing still");
        CHECK(moved < 0.02f);
    }
}

TEST_CASE("Turned on the spot, the whole body comes round", "[body][gait]")
{
    for (const float yaw : {180.0f, 75.0f, -60.0f, 40.0f, -25.0f})
    {
        BodyHarness harness;
        harness.Settle();
        harness.input.yaw = glm::radians(yaw);
        harness.Settle(240);
        const float off = std::remainder(glm::degrees(harness.body.BodyYaw()) - yaw, 360.0f);
        INFO("turned to " << yaw << ", the hips " << off << " degrees off");
        CHECK(std::abs(off) < 5.0f);
    }
}

TEST_CASE("Leaning from standing still leaves the feet where they stand", "[body][lean]")
{
    for (const float lean : {1.0f, -1.0f})
    {
        BodyHarness harness;
        harness.Settle();
        const glm::vec3 before[2] = {harness.Bone(harness.Rig().foot[0]), harness.Bone(harness.Rig().foot[1])};
        const glm::vec3 headBefore = harness.Bone(harness.Rig().head);
        harness.input.lean = lean;
        harness.Settle(120);
        for (int side = 0; side < 2; ++side)
        {
            const glm::vec3 now = harness.Bone(harness.Rig().foot[side]);
            INFO("lean " << lean << ", foot " << side << " moved " << (now.x - before[side].x) << ", " << (now.y - before[side].y) << ", "
                         << (now.z - before[side].z) << "; head moved " << (harness.Bone(harness.Rig().head).x - headBefore.x));
            CHECK(glm::length(now - before[side]) < 0.03f);
        }
        // The head did go with the eye
        CHECK(lean * (harness.Bone(harness.Rig().head).x - headBefore.x) > 0.2f);
    }
}

TEST_CASE("A hand goes out to what is used, touches it and comes back", "[body][reach]")
{
    for (const WorkGrip grip : {WorkGrip::Point, WorkGrip::Fist, WorkGrip::Pinch})
    {
        BodyHarness harness;
        for (int i = 0; i < 60; ++i)
        {
            harness.Tick();
        }
        const auto hand = [&] { return harness.body.GetPose().GlobalPosition(harness.body.Rig().hand[1]); };
        const glm::vec3 resting = hand();
        const PlayerView& view = harness.player.View();
        const glm::vec3 at = view.eyePosition + view.Forward() * 0.55f + glm::vec3(0.1f, -0.15f, 0.0f);
        harness.body.ReachTo(at, view.Forward(), grip);
        float nearest = 10.0f;
        float furthest = 0.0f;
        glm::vec3 last = resting;
        for (int i = 0; i < 60; ++i)
        {
            harness.Tick();
            nearest = std::min(nearest, glm::distance(hand(), at));
            furthest = std::max(furthest, glm::distance(hand(), last));
            last = hand();
        }
        INFO("grip " << static_cast<int>(grip));
        CHECK(nearest < 0.23f); // The wrist, a hand's length off it
        CHECK(furthest < 0.16f); // In a frame: quick, never a jump
        CHECK(harness.body.Reaching(1) == 0.0f);
        CHECK(glm::distance(hand(), resting) < 0.03f);
    }
}

namespace
{
// What a hand does over a change of what is in it, as the eye sees it
struct HandTrack
{
    float turned = 0.0f; // degrees, all of it added up
    float apart = 0.0f;  // the furthest from how it began
    float spin = 0.0f;   // the most in a second, in the picture
    float speed = 0.0f;  // metres a second, in the picture
    glm::vec3 at{0.0f};
    glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    glm::quat first{1.0f, 0.0f, 0.0f, 0.0f};
    bool begun = false;
};

struct HandsWatch
{
    std::array<HandTrack, 2> hands;

    void See(const BodyHarness& harness)
    {
        const PlayerView& view = harness.View();
        const glm::vec3 forward = view.Forward();
        const glm::vec3 right{std::cos(view.yaw), 0.0f, std::sin(view.yaw)};
        const glm::vec3 up = glm::cross(right, forward);
        for (int side = 0; side < 2; ++side)
        {
            HandTrack& hand = hands[static_cast<size_t>(side)];
            const glm::vec3 from = harness.Bone(harness.Rig().hand[side]) - view.eyePosition;
            const glm::vec3 at{glm::dot(from, right), glm::dot(from, up), glm::dot(from, forward)};
            const glm::quat turn = BoneRotation(harness.body, harness.Rig().hand[side]);
            // A hand's length allowed for
            const bool shown = at.z > 0.0f && std::abs(at.x) < at.z + 0.1f && std::abs(at.y) < at.z * 0.5625f + 0.12f;
            if (hand.begun)
            {
                const float step = DegreesBetween(hand.turn, turn);
                hand.turned += step;
                hand.apart = std::max(hand.apart, DegreesBetween(hand.first, turn));
                if (shown)
                {
                    hand.spin = std::max(hand.spin, step / kTick);
                    hand.speed = std::max(hand.speed, glm::distance(at, hand.at) / kTick);
                }
            }
            else
            {
                hand.first = turn;
                hand.begun = true;
            }
            hand.at = at;
            hand.turn = turn;
        }
    }

    // There, or there and back for a hand that only came over to work a part of it; a gun tips its hands over as well
    void Check(bool comesOver, bool gun) const
    {
        for (size_t side = 0; side < 2; ++side)
        {
            const HandTrack& hand = hands[side];
            INFO((side == 0 ? "left" : "right") << " hand turned " << hand.turned << ", apart " << hand.apart << ", spin " << hand.spin << " a second, speed " << hand.speed);
            CHECK(hand.turned < hand.apart * (side == 0 && comesOver ? 2.3f : 1.35f) + (gun ? 95.0f : 60.0f));
            CHECK(hand.spin < 750.0f);
            CHECK(hand.speed < 5.0f);
        }
    }
};

// A body taking one thing after another in hand, as the game has it do
struct Carrier
{
    BodyHarness harness;
    const ItemDefinition* item = nullptr;
    const WeaponDefinition* weapon = nullptr;
    float muzzleFirst = 0.0f; // under the picture as a gun begins to move, and as it is done
    float muzzleLast = 0.0f;

    Carrier() { harness.Settle(60); }

    void PlayItem(const ItemUse& move, float share, HandsWatch& watch)
    {
        const int ticks = std::max(static_cast<int>(move.seconds * share * 60.0f), 1);
        for (int i = 0; i <= ticks; ++i)
        {
            harness.body.SetHeldItemPose(PoseOf(move, false, static_cast<float>(i) / static_cast<float>(ticks)));
            harness.Tick();
            watch.See(harness);
        }
    }

    void PlayWeapon(bool drawing, float share, HandsWatch& watch)
    {
        PlayerBody::WeaponPose pose;
        const int ticks = std::max(static_cast<int>(harness.body.WeaponClipSeconds(drawing ? "equip" : "unequip") * share * 60.0f), 1);
        for (int i = 0; i <= ticks; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(ticks);
            pose.draw = drawing ? t : 1.0f;
            pose.holster = drawing ? 1.0f : 1.0f - t;
            harness.body.SetWeaponPose(pose);
            harness.Tick();
            watch.See(harness);
            muzzleLast = MuzzleUnder();
            muzzleFirst = i == 0 ? muzzleLast : muzzleFirst;
        }
    }

    void PutAway(HandsWatch& watch, bool swapping)
    {
        if (weapon != nullptr)
        {
            PlayWeapon(false, swapping ? 0.75f : 1.0f, watch);
            harness.body.SetWeaponForSimulation(nullptr);
        }
        else if (item != nullptr)
        {
            PlayItem(item->stow, 1.0f, watch);
            harness.body.SetHeldItemForSimulation(false);
        }
        weapon = nullptr;
        item = nullptr;
    }

    void Take(const ItemDefinition& what, HandsWatch& watch)
    {
        item = &what;
        harness.body.SetHeldItemForSimulation(true);
        harness.body.SetHeldItemHold(what.Hold());
        PlayItem(what.draw, 1.0f, watch);
        harness.body.SetHeldItemPose(ItemPose{});
    }

    void Take(const WeaponDefinition& what, const ModelAsset& model, HandsWatch& watch)
    {
        weapon = &what;
        harness.body.SetWeaponModelForSimulation(what, model);
        PlayWeapon(true, 1.0f, watch);
    }

    // How far under the bottom of the picture the muzzle is
    float MuzzleUnder() const
    {
        const PlayerView& view = harness.View();
        const glm::vec3 from = harness.body.MuzzlePoint() - view.eyePosition;
        const glm::vec3 up = glm::cross(glm::vec3(std::cos(view.yaw), 0.0f, std::sin(view.yaw)), view.Forward());
        return -glm::dot(from, up) - glm::dot(from, view.Forward()) * 0.5625f;
    }

    void Watch(int ticks, HandsWatch& watch)
    {
        for (int i = 0; i < ticks; ++i)
        {
            harness.Tick();
            watch.See(harness);
        }
    }
};
}

TEST_CASE("No hand spins or flings as things are taken out, put away and changed", "[body][items][weapons]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json"));
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json"));
    std::vector<const ItemDefinition*> held;
    for (const ItemDefinition& item : items.All())
    {
        if (!item.draw.motion.empty())
        {
            held.push_back(&item);
        }
    }
    REQUIRE(held.size() > 30);
    std::vector<std::pair<const WeaponDefinition*, ModelAsset>> guns;
    for (const char* key : {"sidearm", "carbine", "rifle", "shotgun", "flamethrower"})
    {
        const WeaponDefinition* weapon = weapons.Find(key);
        REQUIRE(weapon != nullptr);
        ModelAsset model;
        REQUIRE(model.LoadFromFile(ModelPath(weapon->model)));
        guns.emplace_back(weapon, std::move(model));
    }
    const auto comesOver = [](const ItemUse& move) { return !move.left.empty(); };

    // Out into empty hands, and away to them
    for (const ItemDefinition* item : held)
    {
        INFO(item->key);
        Carrier carrier;
        HandsWatch out;
        out.See(carrier.harness);
        carrier.Take(*item, out);
        out.Check(comesOver(item->draw), false);
        carrier.harness.Settle(30);
        HandsWatch away;
        away.See(carrier.harness);
        carrier.PutAway(away, false);
        carrier.Watch(40, away);
        away.Check(comesOver(item->stow), false);
    }
    for (const auto& [weapon, model] : guns)
    {
        INFO(weapon->key);
        Carrier carrier;
        HandsWatch out;
        out.See(carrier.harness);
        carrier.Take(*weapon, model, out);
        out.Check(false, true);
        CHECK(carrier.muzzleFirst > 0.03f);
        carrier.harness.Settle(40);
        HandsWatch away;
        away.See(carrier.harness);
        carrier.PutAway(away, false);
        carrier.Watch(40, away);
        away.Check(false, true);
        CHECK(carrier.muzzleLast > 0.03f);
    }

    // One for another: each item for the next, and each gun for an item, back, and for the next gun
    const auto changed = [](Carrier& carrier, const auto& take)
    {
        carrier.harness.Settle(30);
        HandsWatch watch;
        watch.See(carrier.harness);
        carrier.PutAway(watch, true);
        take(watch);
        // How far it turns is up to the two of them; how fast is not
        for (const HandTrack& hand : watch.hands)
        {
            INFO("turned " << hand.turned << ", spin " << hand.spin << " a second, speed " << hand.speed);
            CHECK(hand.spin < 750.0f);
            CHECK(hand.speed < 5.0f);
        }
    };
    HandsWatch unread;
    Carrier along;
    along.Take(*held.front(), unread);
    for (size_t i = 1; i < held.size(); ++i)
    {
        INFO(held[i - 1]->key << " to " << held[i]->key);
        changed(along, [&](HandsWatch& watch) { along.Take(*held[i], watch); });
    }
    for (size_t i = 0; i < guns.size(); ++i)
    {
        for (const char* key : {"sample_container", "objective_tracker", "medkit"})
        {
            const ItemDefinition* item = items.Find(key);
            REQUIRE(item != nullptr);
            INFO(guns[i].first->key << " and " << key);
            Carrier carrier;
            carrier.Take(*guns[i].first, guns[i].second, unread);
            changed(carrier, [&](HandsWatch& watch) { carrier.Take(*item, watch); });
            changed(carrier, [&](HandsWatch& watch) { carrier.Take(*guns[i].first, guns[i].second, watch); });
            const auto& [next, model] = guns[(i + 1) % guns.size()];
            changed(carrier, [&](HandsWatch& watch) { carrier.Take(*next, model, watch); });
        }
    }
}

TEST_CASE("Climbing leaves the hands on what they hold until it is put away", "[body][items][mantle]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json"));
    const bool ladder = GENERATE(false, true);
    Carrier carrier;
    HandsWatch watch;
    carrier.Take(*items.Find("ore_tracker"), watch);
    carrier.harness.Settle(30);
    BodyHarness& harness = carrier.harness;
    const auto wrist = [&] { return harness.Bone(harness.Rig().hand[1]) - harness.View().eyePosition; };
    const glm::vec3 resting = wrist();
    PlayerState state = harness.State();
    state.mantling = !ladder;
    state.climbing = ladder;
    state.ladderOut = {0.0f, 0.0f, 1.0f};
    state.mantleDuration = 0.6f;
    state.mantleFrom = state.position;
    state.mantleTo = state.position + glm::vec3(0.0f, 1.1f, -0.9f);
    state.mantleEdge = state.position + glm::vec3(0.0f, 1.1f, -0.55f);
    const auto tick = [&] { harness.body.Update(harness.scene, state, harness.View(), harness.config, harness.physics, kTick); };
    for (int i = 0; i < 8; ++i)
    {
        tick();
        CHECK(glm::distance(wrist(), resting) < 0.1f);
    }
    // Its hands free, they go to the climb
    harness.body.SetHeldItemForSimulation(false);
    for (int i = 0; i < 12; ++i)
    {
        tick();
    }
    CHECK(glm::distance(wrist(), resting) > 0.15f);
}

TEST_CASE("A med kit's cartridge goes into the port on the raised arm, the left hand on it", "[body][items][use]")
{
    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json"));
    const ItemDefinition& kit = *items.Find("medkit");
    Carrier carrier;
    HandsWatch taken;
    carrier.Take(kit, taken);
    HandsWatch used;
    used.See(carrier.harness);
    BodyHarness& harness = carrier.harness;
    const int ticks = static_cast<int>(kit.use.seconds * 60.0f);
    for (int i = 0; i <= ticks; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(ticks);
        harness.body.SetHeldItemPose(PoseOf(kit.use, false, t));
        harness.Tick();
        used.See(harness);
        if (t > 0.6f && t < 0.83f)
        {
            // Seen, and the hand over the middle of the forearm
            const PlayerView& view = harness.View();
            const glm::vec3 wrist = harness.Bone(harness.Rig().hand[1]);
            const glm::vec3 forearm = glm::mix(harness.Bone(harness.Rig().lowerArm[1]), wrist, 0.45f);
            CHECK(glm::dot(wrist - view.eyePosition, view.Forward()) > 0.3f);
            CHECK(wrist.y > view.eyePosition.y - 0.25f);
            CHECK(glm::distance(harness.Bone(harness.Rig().hand[0]), forearm) < 0.32f);
        }
    }
    for (const HandTrack& hand : used.hands)
    {
        INFO("spin " << hand.spin << " a second, speed " << hand.speed);
        CHECK(hand.spin < 750.0f);
        CHECK(hand.speed < 5.0f);
    }
}

TEST_CASE("The view is punched as far as asked, and never far", "[body][view]")
{
    ViewMotion motion;
    motion.Punch({0.5f, -0.2f, 0.3f});
    glm::vec3 most{0.0f};
    for (int i = 0; i < 60; ++i)
    {
        motion.Update(kTick);
        const glm::mat4 seen = motion.On(glm::mat4(1.0f), 1.0f);
        most.x = std::max(most.x, glm::degrees(std::asin(std::abs(seen[1][2]))));
        most.y = std::max(most.y, glm::degrees(std::asin(std::abs(seen[0][2]))));
        most.z = std::max(most.z, glm::degrees(std::asin(std::abs(seen[0][1]))));
    }
    CHECK(most.x == Catch::Approx(0.5f).margin(0.06f));
    CHECK(most.y == Catch::Approx(0.2f).margin(0.04f));
    CHECK(most.z == Catch::Approx(0.3f).margin(0.06f));

    Paths::Init(nullptr, std::filesystem::path(PRED_SOURCE_DIR) / "Assets");
    ItemDatabase items;
    REQUIRE(items.LoadFromFile(Paths::AssetsRoot() / "Data" / "items.json"));
    WeaponDatabase weapons;
    REQUIRE(weapons.LoadFromFile(Paths::AssetsRoot() / "Data" / "weapons.json"));
    for (const ItemDefinition& item : items.All())
    {
        for (const ItemUse* move : {&item.draw, &item.stow, &item.use})
        {
            for (const ItemUse::Cue& cue : move->cues)
            {
                INFO(item.key << " at " << cue.at);
                CHECK(glm::length(cue.push) < 1.0f);
            }
        }
    }
    int pushes = 0;
    for (const char* key : {"sidearm", "carbine", "rifle", "shotgun", "flamethrower"})
    {
        const WeaponDefinition& weapon = *weapons.Find(key);
        for (const auto* cues : {&weapon.reloadSounds, &weapon.reloadEmptySounds, &weapon.cycleSounds})
        {
            for (const WeaponSoundCue& cue : *cues)
            {
                INFO(key << " at " << cue.at);
                CHECK(glm::length(cue.push) < 1.0f);
                CHECK((!cue.sound.empty() || glm::length(cue.push) > 0.0f));
                pushes += glm::length(cue.push) > 0.0f ? 1 : 0;
            }
        }
    }
    CHECK(pushes > 25);
}

TEST_CASE("Afloat beside a wall the hands pull along it, ahead of the eye and never through it", "[body][pose][swim]")
{
    BodyHarness harness;
    constexpr float kFace = 0.55f;
    Transform wall{{kFace + 0.5f, 1.5f, 0.0f}};
    harness.physics.CreateBox({0.5f, 3.0f, 40.0f}, wall, BodyMotion::Static);
    harness.physics.OptimizeBroadPhase();
    WaterQuery space;
    space.weightless = [](const glm::vec3&) { return true; };
    harness.player.SetWater(&space);
    harness.Settle(60);
    REQUIRE(harness.State().floating);

    harness.input.move = {0.0f, 1.0f};
    harness.Settle(90);
    int touching = 0;
    int seen = 0;
    int grips = 0;
    harness.body.TakeGrips();
    float furthest = -1.0f;
    constexpr int kTicks = 360;
    for (int i = 0; i < kTicks; ++i)
    {
        harness.Tick();
        grips += harness.body.TakeGrips();
        const glm::vec3 hand = harness.Bone(harness.Rig().hand[1]);
        const glm::vec3 from = hand - harness.View().eyePosition;
        CHECK(hand.x < kFace - 0.02f);
        touching += kFace - hand.x < 0.09f ? 1 : 0;
        // Its fingers go on past the wrist
        const float ahead = -from.z + 0.12f;
        furthest = std::max(furthest, ahead);
        seen += std::abs(from.x) < ahead * 1.2f && std::abs(from.y) < ahead * 0.7f ? 1 : 0;
    }
    INFO("touching " << touching << " seen " << seen << " grips " << grips << " furthest " << furthest << " speed " << glm::length(harness.State().velocity));
    CHECK_FALSE(harness.State().jetting);
    CHECK(grips >= 5);
    CHECK(touching > kTicks / 2);
    CHECK(seen > kTicks / 8);
}
