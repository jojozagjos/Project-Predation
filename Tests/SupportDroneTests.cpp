#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Engine/Net/BitStream.h"
#include "Game/Net/Protocol.h"
#include "Game/Player/SupportDrone.h"

#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>

using namespace pred;

// The drone a dead player drives

namespace
{
struct Floor
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;

    Floor()
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        Transform slab;
        slab.position = {0.0f, -0.5f, 0.0f};
        physics.CreateBox({30.0f, 0.5f, 30.0f}, slab, BodyMotion::Static);
        physics.OptimizeBroadPhase();
    }

    void Run(SupportDrone& drone, const SupportDrone::Controls& controls, float seconds)
    {
        constexpr float dt = 1.0f / 60.0f;
        for (int i = 0; i < static_cast<int>(seconds / dt); ++i)
        {
            drone.Step(physics, controls, dt);
            physics.Step(dt);
            drone.UpdateVisual(scene, physics, dt);
        }
    }
};

// Put down, and left until it is its driver's
void Awake(Floor& floor, SupportDrone& drone, const glm::vec3& at, float yaw = 0.0f)
{
    drone.Deploy(floor.scene, floor.meshes, floor.physics, at, yaw);
    floor.Run(drone, {}, SupportDrone::kAwakeAt);
}

glm::vec3 UpOf(const SupportDrone& drone)
{
    return drone.Rotation() * glm::vec3(0.0f, 1.0f, 0.0f);
}

bool Upright(const SupportDrone& drone)
{
    return (drone.Rotation() * glm::vec3(0.0f, 1.0f, 0.0f)).y > 0.9f;
}

} // namespace

TEST_CASE("A support drone settles on its tracks and drives where its driver looks", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    REQUIRE(drone.Active());
    floor.Run(drone, {}, 1.0f);
    CHECK(Upright(drone));
    // Resting on the floor
    CHECK(drone.Position().y > 0.05f);
    CHECK(drone.Position().y < 0.15f);
    CHECK(drone.Eye().y > 0.3f);
    CHECK(drone.Eye().y < 0.55f);

    // Looking a quarter turn right and pushed forward
    SupportDrone::Controls controls;
    controls.move = {0.0f, 1.0f};
    controls.lookYaw = glm::half_pi<float>();
    const glm::vec3 start = drone.Position();
    floor.Run(drone, controls, 3.0f);
    const glm::vec3 moved = drone.Position() - start;
    INFO("moved " << moved.x << ", " << moved.z);
    CHECK(moved.x > 3.5f);
    CHECK(std::abs(moved.z) < 1.0f);
    CHECK(Upright(drone));
    CHECK(drone.LookDirection().x > 0.95f);

    // Pulled back, it reverses
    controls.move = {0.0f, -1.0f};
    const glm::vec3 before = drone.Position();
    floor.Run(drone, controls, 1.5f);
    CHECK(drone.Position().x < before.x - 1.5f);
    CHECK(drone.LookDirection().x > 0.95f);

    // Let go, it stops
    floor.Run(drone, {}, 0.2f);
    const glm::vec3 stopped = drone.Position();
    SupportDrone::Controls idle;
    idle.lookYaw = glm::half_pi<float>();
    floor.Run(drone, idle, 1.0f);
    CHECK(glm::distance(drone.Position(), stopped) < 0.1f);
}

TEST_CASE("A support drone driven at a ledge too high to ride up climbs it, and drives on along the top", "[drone]")
{
    Floor floor;
    // Knee high to a person, a little over twice the drone's own height
    Transform ledge;
    ledge.position = {0.0f, 0.25f, -4.5f};
    floor.physics.CreateBox({2.0f, 0.25f, 3.5f}, ledge, BodyMotion::Static);
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});

    SupportDrone::Controls forward;
    forward.move = {0.0f, 1.0f};
    bool crawled = false;
    for (int i = 0; i < 30; ++i)
    {
        floor.Run(drone, forward, 0.1f);
        crawled = crawled || drone.Form() == DroneForm::Crawl;
    }
    INFO("at " << drone.Position().y << " up, " << drone.Position().z);
    CHECK(crawled);
    CHECK(drone.Position().y > 0.5f);
    CHECK(drone.Position().y < 0.75f);
    CHECK(drone.Position().z < -2.0f);
    CHECK(Upright(drone));
    CHECK(drone.Form() == DroneForm::Drive);
}

TEST_CASE("A support drone climbs a wall, holds on to it, and goes on along the ceiling", "[drone]")
{
    Floor floor;
    Transform wall;
    wall.position = {0.0f, 1.5f, -2.5f};
    floor.physics.CreateBox({4.0f, 1.5f, 0.5f}, wall, BodyMotion::Static);
    Transform ceiling;
    ceiling.position = {0.0f, 3.2f, 0.0f};
    floor.physics.CreateBox({4.0f, 0.2f, 5.0f}, ceiling, BodyMotion::Static);
    floor.physics.OptimizeBroadPhase();
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});

    SupportDrone::Controls forward;
    forward.move = {0.0f, 1.0f};
    floor.Run(drone, forward, 2.4f);
    INFO("up the wall at " << drone.Position().y << " up, " << drone.Position().z);
    REQUIRE(drone.Clinging());
    CHECK(drone.Position().y > 0.6f);
    CHECK(UpOf(drone).z > 0.9f);
    // Its camera stays level
    CHECK(drone.LookDirection().z < -0.95f);

    // Left alone, it stays where it is
    const glm::vec3 held = drone.Position();
    floor.Run(drone, {}, 2.0f);
    CHECK(glm::distance(drone.Position(), held) < 0.1f);

    // Along the wall
    SupportDrone::Controls right;
    right.move = {1.0f, 0.0f};
    floor.Run(drone, right, 0.8f);
    CHECK(drone.Position().x > held.x + 0.5f);
    CHECK(std::abs(drone.Position().y - held.y) < 0.15f);

    // Up it, and on across the ceiling, away from the wall, for as long as it is pushed
    for (int i = 0; i < 40 && UpOf(drone).y > -0.95f; ++i)
    {
        floor.Run(drone, forward, 0.1f);
    }
    floor.Run(drone, forward, 0.5f);
    INFO("on the ceiling at " << drone.Position().y << " up, " << drone.Position().z);
    CHECK(UpOf(drone).y < -0.95f);
    CHECK(drone.Position().z > -1.6f);
    CHECK(drone.Position().y > 2.7f);

    // Let go, it lands on its wheels
    SupportDrone::Controls down;
    down.sink = true;
    floor.Run(drone, down, 0.2f);
    CHECK_FALSE(drone.Clinging());
    floor.Run(drone, {}, 2.0f);
    INFO("down at " << drone.Position().y << " up");
    CHECK(Upright(drone));
    CHECK(drone.Position().y < 0.2f);
    CHECK(drone.Form() == DroneForm::Drive);
}

TEST_CASE("A support drone goes where its driver looks, at once on the flat and up, down and along a wall", "[drone]")
{
    Floor floor;
    Transform wall;
    wall.position = {0.0f, 3.0f, -2.5f};
    floor.physics.CreateBox({9.0f, 3.0f, 0.5f}, wall, BodyMotion::Static);
    floor.physics.OptimizeBroadPhase();
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    floor.Run(drone, {}, 0.5f);

    // Looking a quarter turn off its nose, it goes that way before it has turned round
    SupportDrone::Controls go;
    go.move = {0.0f, 1.0f};
    go.lookYaw = -glm::half_pi<float>();
    const glm::vec3 start = drone.Position();
    floor.Run(drone, go, 0.25f);
    CHECK(drone.Position().x < start.x - 0.3f);
    CHECK(std::abs(drone.Position().z - start.z) < 0.1f);

    // Looked straight at, up it
    go.lookYaw = 0.0f;
    floor.Run(drone, go, 2.6f);
    REQUIRE(drone.Clinging());
    const glm::vec3 up = drone.Position();
    CHECK(up.y > 1.0f);
    // Looked down, down it
    go.lookPitch = -glm::radians(55.0f);
    floor.Run(drone, go, 0.4f);
    REQUIRE(drone.Clinging());
    CHECK(drone.Position().y < up.y - 0.4f);
    // Looking along it, along it
    go.lookPitch = 0.0f;
    go.lookYaw = glm::radians(85.0f);
    const glm::vec3 from = drone.Position();
    floor.Run(drone, go, 0.6f);
    REQUIRE(drone.Clinging());
    CHECK(drone.Position().x > from.x + 0.7f);
    CHECK(std::abs(drone.Position().y - from.y) < 0.3f);
}

TEST_CASE("A support drone climbs out of the water onto a deck, by a ladder and by one of its legs", "[drone]")
{
    Floor floor;
    // A deck over the sea, a leg under it a way in, and a ladder down its edge into the water
    constexpr float kDeck = 5.0f;
    constexpr float kSea = 3.0f;
    Transform deck;
    deck.position = {0.0f, kDeck - 0.125f, -6.0f};
    floor.physics.CreateBox({4.0f, 0.125f, 4.0f}, deck, BodyMotion::Static);
    Transform leg;
    leg.position = {-2.0f, kDeck * 0.5f - 0.125f, -3.5f};
    floor.physics.CreateBox({0.5f, kDeck * 0.5f - 0.125f, 0.5f}, leg, BodyMotion::Static);
    floor.physics.OptimizeBroadPhase();
    Ladder ladder;
    ladder.foot = {1.5f, 0.8f, -2.0f};
    ladder.out = {0.0f, 0.0f, 1.0f};
    ladder.height = kDeck - 0.8f;
    const std::vector<Ladder> ladders{ladder};

    for (const float x : {1.5f, -2.0f})
    {
        SupportDrone drone;
        Awake(floor, drone, {x, 1.6f, 0.0f});
        SupportDrone::Controls go;
        go.fast = true;
        go.ladders = &ladders;
        go.surface = kSea;
        go.inWater = true;
        go.jump = true;
        for (int i = 0; i < 40 && drone.Position().y < 2.0f; ++i)
        {
            go.underBy = kSea - drone.Position().y;
            floor.Run(drone, go, 0.1f);
        }
        go.jump = false;
        go.move = {0.0f, 1.0f};
        bool held = false;
        for (int i = 0; i < 160 && !(drone.Position().y > kDeck && drone.Form() == DroneForm::Drive); ++i)
        {
            go.underBy = kSea - drone.Position().y;
            floor.Run(drone, go, 0.1f);
            held = held || (drone.Clinging() && drone.Position().y < kSea - 0.2f);
        }
        INFO("from x " << x << ", at " << drone.Position().x << " " << drone.Position().y << " " << drone.Position().z);
        CHECK(held);
        CHECK(drone.Position().y > kDeck);
        CHECK(drone.Position().z < -2.0f);
        drone.Remove(floor.scene, floor.physics);
    }
}

TEST_CASE("A support drone's folded wheels stay on their own side of each foot as it crawls", "[drone]")
{
    Floor floor;
    DroneRig rig;
    DroneRig::Doing doing;
    doing.form = DroneForm::Crawl;
    doing.position = {0.0f, 0.17f, 0.0f};
    rig.Reset(doing);
    std::array<glm::vec3, DroneRig::kLegs> was{};
    float worst = 0.0f;
    constexpr float dt = 1.0f / 120.0f;
    for (int i = 0; i < 1800; ++i)
    {
        // All ways across it, turning now and then
        const float at = static_cast<float>(i) * dt;
        doing.position += glm::vec3(std::cos(at * 0.9f), 0.0f, std::sin(at * 0.9f)) * (1.8f * dt);
        doing.rotation = glm::angleAxis(1.2f * std::sin(at * 0.7f), glm::vec3(0.0f, 1.0f, 0.0f));
        rig.Update(&floor.physics, doing, dt);
        for (int leg = 0; leg < DroneRig::kLegs; ++leg)
        {
            const auto piece = [&](int which) { return glm::vec3(rig.Of(DroneRig::FirstLeg + leg * DroneRig::kPerLeg + which)[3]); };
            const glm::vec3 wheel = glm::inverse(doing.rotation) * (piece(DroneRig::Wheel) - piece(DroneRig::Fork));
            if (i > 60)
            {
                worst = std::max(worst, glm::distance(wheel, was[static_cast<size_t>(leg)]));
            }
            was[static_cast<size_t>(leg)] = wheel;
        }
    }
    CHECK(worst < 0.04f);
}

TEST_CASE("A support drone swims as fast as it is told a person does, the way its driver looks", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    SupportDrone::Controls swim;
    swim.surface = 60.0f;
    swim.underBy = 30.0f;
    swim.inWater = true;
    swim.move = {0.0f, 1.0f};
    swim.lookPitch = glm::radians(30.0f);
    for (const auto& [fast, speed] : {std::pair{false, 1.9f}, std::pair{true, 2.8f}})
    {
        swim.fast = fast;
        floor.Run(drone, swim, 1.0f);
        const glm::vec3 before = drone.Position();
        floor.Run(drone, swim, 1.0f);
        const glm::vec3 moved = drone.Position() - before;
        CHECK(std::abs(glm::length(moved) - speed) < 0.15f);
        CHECK(std::abs(moved.y / glm::length(moved) - 0.5f) < 0.05f);
    }
}

TEST_CASE("A support drone comes up and floats with its camera out of the water, swimming all the while", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    SupportDrone::Controls swim;
    swim.inWater = true;
    swim.jump = true;
    float lowest = 1.0f;
    for (int i = 0; i < 200; ++i)
    {
        // Under waves
        swim.surface = 4.0f + 0.2f * std::sin(static_cast<float>(i) * 0.15f);
        swim.underBy = swim.surface - drone.Position().y;
        swim.jump = i < 60;
        swim.move = {0.0f, i > 100 ? 1.0f : 0.0f};
        floor.Run(drone, swim, 0.1f);
        CHECK(drone.Form() == DroneForm::Swim);
        if (i > 60)
        {
            lowest = std::min(lowest, drone.Eye().y - swim.surface);
        }
    }
    CHECK(lowest > 0.03f);
}

TEST_CASE("A swimming support drone turns its nose the way it is sent, and backs only when told to", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    SupportDrone::Controls swim;
    swim.inWater = true;
    swim.surface = 60.0f;
    swim.underBy = 30.0f;
    swim.move = {0.0f, 1.0f};
    for (const float turn : {0.0f, 3.0f, 0.4f, 2.6f, 5.5f})
    {
        swim.lookYaw = turn;
        floor.Run(drone, swim, 1.6f);
        const glm::vec3 nose = drone.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f);
        CHECK(glm::dot(nose, glm::vec3(std::sin(turn), 0.0f, -std::cos(turn))) > 0.95f);
    }
    const glm::vec3 from = drone.Position();
    swim.move = {0.0f, -1.0f};
    floor.Run(drone, swim, 1.6f);
    const glm::vec3 nose = drone.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f);
    CHECK(glm::dot(nose, drone.Position() - from) < -1.5f);
    CHECK(glm::dot(nose, glm::vec3(std::sin(swim.lookYaw), 0.0f, -std::cos(swim.lookYaw))) > 0.95f);
}

TEST_CASE("A support drone leaps off a wall, and takes hold of the one across from it", "[drone]")
{
    Floor floor;
    for (const float z : {-2.5f, 1.6f})
    {
        Transform wall;
        wall.position = {0.0f, 2.0f, z};
        floor.physics.CreateBox({4.0f, 2.0f, 0.5f}, wall, BodyMotion::Static);
    }
    floor.physics.OptimizeBroadPhase();
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    SupportDrone::Controls forward;
    forward.move = {0.0f, 1.0f};
    floor.Run(drone, forward, 2.8f);
    REQUIRE(drone.Clinging());
    // Looking back across, and off
    SupportDrone::Controls leap;
    leap.lookYaw = glm::pi<float>();
    leap.jump = true;
    floor.Run(drone, leap, 0.05f);
    CHECK_FALSE(drone.Clinging());
    leap.jump = false;
    floor.Run(drone, leap, 1.0f);
    INFO("at " << drone.Position().y << " up, " << drone.Position().z);
    CHECK(drone.Clinging());
    CHECK(UpOf(drone).z < -0.9f);
    CHECK(drone.Position().y > 0.5f);
}

TEST_CASE("A support drone comes out of its dock folded, is let go, and is its driver's once it stands", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    const glm::vec3 stowed{0.0f, 0.88f, 0.0f};
    drone.DeployFrom(floor.scene, floor.meshes, floor.physics, stowed, 0.0f, {1.0f, 0.0f, 0.0f}, 1);
    REQUIRE(drone.Active());
    CHECK(drone.Dock() == 1);
    SupportDrone::Controls forward;
    forward.move = {0.0f, 1.0f};
    floor.Run(drone, forward, SupportDrone::kCradleAt);
    CHECK(glm::distance(drone.Position(), stowed) < 0.01f);
    CHECK(drone.Form() == DroneForm::Folded);
    CHECK(drone.InsideShare() == 0.0f);
    floor.Run(drone, forward, SupportDrone::kUnfoldAt - SupportDrone::kCradleAt);
    CHECK(std::abs(drone.Position().x - SupportDrone::kCradleReach) < 0.01f);
    CHECK(std::abs(drone.Position().y - stowed.y) < 0.01f);
    floor.Run(drone, forward, SupportDrone::kAwakeAt - SupportDrone::kUnfoldAt - 0.1f);
    CHECK(Upright(drone));
    CHECK(drone.Position().y < 0.15f);
    CHECK(std::abs(drone.Position().z) < 0.3f);
    CHECK(drone.InsideShare() > 0.99f);
    floor.Run(drone, forward, 1.5f);
    CHECK_FALSE(drone.Deploying());
    CHECK(drone.Position().z < -1.5f);
}

TEST_CASE("Nothing of a support drone goes through its dock's tray, folded, unfolding or leaving it", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    const glm::vec3 stowed{0.0f, 1.02f, 0.0f};
    drone.DeployFrom(floor.scene, floor.meshes, floor.physics, stowed, 0.0f, {1.0f, 0.0f, 0.0f}, 1);
    // The tray under it (shuttle.py): its top, and how far it goes each way from the drone's middle
    constexpr float kTop = 0.09f;
    constexpr float kAcross = 0.165f;
    constexpr float kAlong = 0.24f;
    std::array<std::vector<glm::vec3>, DroneRig::kPieces> outlines;
    for (int piece = 0; piece < DroneRig::kPieces; ++piece)
    {
        outlines[static_cast<size_t>(piece)] = DroneRig::Outline(DroneRig::ModelOf(piece));
        REQUIRE(outlines[static_cast<size_t>(piece)].size() > 7);
    }
    bool wheelsDown = false;
    float cleared = 0.0f;
    while (drone.Deploying())
    {
        floor.Run(drone, {}, 1.0f / 60.0f);
        const glm::vec3 tray = stowed + glm::vec3(SupportDrone::kCradleReach * SupportDrone::CradleOut(drone.DeployAt()), -kTop, 0.0f);
        for (int piece = 0; piece < DroneRig::kPieces; ++piece)
        {
            for (const glm::vec3& p : outlines[static_cast<size_t>(piece)])
            {
                const glm::vec3 at = glm::vec3(drone.Rig().Of(piece) * glm::vec4(p, 1.0f)) - tray;
                if (std::abs(at.x) < kAcross && std::abs(at.z) < kAlong && drone.DeployAt() < SupportDrone::kLetGoAt + 0.45f)
                {
                    INFO("piece " << piece << " (" << DroneRig::ModelOf(piece) << ") at " << drone.DeployAt() << " s, " << at.x << " " << at.y << " " << at.z);
                    CHECK(at.y > -0.004f);
                }
            }
        }
        if (drone.DeployAt() > SupportDrone::kLetGoAt - 0.1f && drone.DeployAt() < SupportDrone::kLetGoAt)
        {
            for (int leg = 0; leg < DroneRig::kLegs; ++leg)
            {
                const glm::vec3 wheel = glm::vec3(drone.Rig().Of(DroneRig::FirstLeg + leg * DroneRig::kPerLeg + DroneRig::Wheel)[3]) - tray;
                CHECK(std::abs(wheel.y - 0.05f) < 0.006f);
                CHECK(std::abs(wheel.x) < kAcross);
                CHECK(std::abs(wheel.z) < kAlong - 0.05f);
                wheelsDown = true;
            }
        }
        if (std::abs(drone.DeployAt() - SupportDrone::kLetGoAt - 0.3f) < 0.02f)
        {
            cleared = drone.Position().x - tray.x;
        }
    }
    CHECK(wheelsDown);
    CHECK(cleared > kAcross + 0.18f);
}

TEST_CASE("A support drone's legs reach what it stands on in every form, and no piece leaves its body", "[drone]")
{
    Floor floor;
    for (int form = 0; form < kDroneForms; ++form)
    {
        DroneRig rig;
        DroneRig::Doing doing;
        doing.form = static_cast<DroneForm>(form);
        doing.position = {0.0f, doing.form == DroneForm::Crawl ? 0.17f : doing.form == DroneForm::Drive ? 0.09f : 1.0f, 0.0f};
        rig.Reset(doing);
        for (int i = 0; i < 60; ++i)
        {
            rig.Update(&floor.physics, doing, 1.0f / 60.0f);
        }
        for (int piece = 0; piece < DroneRig::kPieces; ++piece)
        {
            const glm::vec3 at{rig.Of(piece)[3]};
            INFO("form " << form << " piece " << piece << " at " << at.x << " " << at.y << " " << at.z);
            CHECK(glm::distance(at, doing.position) < 0.5f);
            CHECK(std::isfinite(at.x));
        }
        for (int leg = 0; leg < DroneRig::kLegs; ++leg)
        {
            const int first = DroneRig::FirstLeg + leg * DroneRig::kPerLeg;
            const glm::mat4 shin = rig.Of(first + DroneRig::Shin);
            const glm::vec3 ankle{shin * glm::vec4(0.0f, -0.13f, 0.0f, 1.0f)};
            INFO("form " << form << " leg " << leg);
            // The knee between the hip and the ankle, and the wheel's arm on the ankle
            const glm::vec3 knee{rig.Of(first + DroneRig::Thigh) * glm::vec4(0.0f, -0.15f, 0.0f, 1.0f)};
            CHECK(glm::distance(knee, glm::vec3(shin[3])) < 0.002f);
            CHECK(glm::distance(ankle, glm::vec3(rig.Of(first + DroneRig::Fork)[3])) < 0.002f);
            if (doing.form == DroneForm::Drive)
            {
                CHECK(std::abs(rig.Of(first + DroneRig::Wheel)[3].y - 0.05f) < 0.006f);
            }
            if (doing.form == DroneForm::Crawl)
            {
                CHECK(std::abs(ankle.y - 0.013f) < 0.006f);
            }
        }
    }
}

TEST_CASE("A support drone knocked over rights itself, and its picture goes over with it", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    floor.Run(drone, {}, 0.5f);

    // Laid on its side
    Transform side;
    side.position = {0.0f, 0.25f, 0.0f};
    side.rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    floor.physics.SetTransform(drone.Body(), side);
    floor.physics.SetLinearVelocity(drone.Body(), glm::vec3(0.0f));
    floor.physics.SetAngularVelocity(drone.Body(), glm::vec3(0.0f));
    floor.Run(drone, {}, 1.0f);
    REQUIRE_FALSE(Upright(drone));
    CHECK(drone.Upended());
    // On its side, the camera's up is along the floor
    const glm::mat4 view = drone.ViewMatrix();
    const glm::vec3 cameraUp{view[0][1], view[1][1], view[2][1]};
    CHECK(std::abs(cameraUp.y) < 0.5f);

    // Asked, it kicks itself back over
    SupportDrone::Controls right;
    right.rightItself = true;
    floor.Run(drone, right, 0.1f);
    floor.Run(drone, {}, 2.0f);
    CHECK(Upright(drone));

    // On its back, left alone, it gets up by itself in a few seconds
    Transform back;
    back.position = {0.0f, 0.3f, 0.0f};
    back.rotation = glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    floor.physics.SetTransform(drone.Body(), back);
    floor.physics.SetLinearVelocity(drone.Body(), glm::vec3(0.0f));
    floor.physics.SetAngularVelocity(drone.Body(), glm::vec3(0.0f));
    floor.Run(drone, {}, 10.0f);
    CHECK(Upright(drone));
}

TEST_CASE("A support drone hurt enough shuts down, reboots, and comes back part mended", "[drone]")
{
    Floor floor;
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    floor.Run(drone, {}, 0.5f);

    // Struck: shoved along and hurt
    const glm::vec3 before = drone.Position();
    drone.Hit(floor.physics, {40.0f, 10.0f, 0.0f}, 40.0f);
    floor.Run(drone, {}, 1.0f);
    CHECK(drone.Position().x > before.x + 0.5f);
    CHECK(drone.Health() == SupportDrone::kMaxHealth - 40.0f);
    CHECK_FALSE(drone.Disabled());

    // Struck again, harder than it has left
    drone.Hit(floor.physics, glm::vec3(0.0f), 80.0f);
    REQUIRE(drone.Disabled());
    CHECK(drone.Health() == 0.0f);
    floor.Run(drone, {}, 3.0f);
    const glm::vec3 out = drone.Position();
    SupportDrone::Controls drive;
    drive.move = {0.0f, 1.0f};
    floor.Run(drone, drive, 2.0f);
    CHECK(glm::distance(drone.Position(), out) < 0.2f);
    CHECK(drone.RebootProgress() > 0.4f);
    CHECK(drone.RebootProgress() < 0.6f);

    // Rebooted, it is back with some of its health and drives again
    floor.Run(drone, {}, SupportDrone::kRebootSeconds);
    CHECK_FALSE(drone.Disabled());
    CHECK(drone.Health() == SupportDrone::kHealthAfterReboot);
}

TEST_CASE("A support drone's state reaches the host with its owner's input, and everybody else in snapshots",
          "[drone][net][protocol]")
{
    DroneState drone;
    drone.active = true;
    drone.position = {12.5f, 3.2f, -40.25f};
    // On its side, turned
    drone.rotation = glm::angleAxis(1.2f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                     glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
    drone.headYaw = -0.8f;
    drone.headPitch = 0.5f;
    drone.health = 42.0f;
    drone.rebootLeft = 6.5f;
    drone.lightOn = true;
    drone.form = static_cast<uint8_t>(DroneForm::Crawl);
    drone.deployAt = 3.4f;
    drone.dock = 2;

    const auto same = [&](const DroneState& back)
    {
        CHECK(back.active);
        CHECK(glm::distance(back.position, drone.position) < 0.01f);
        // The same way up and the same way round
        CHECK(std::abs(glm::dot(back.rotation, drone.rotation)) > 0.999f);
        CHECK(std::abs(back.headYaw - drone.headYaw) < 0.02f);
        CHECK(std::abs(back.headPitch - drone.headPitch) < 0.02f);
        CHECK(std::abs(back.health - drone.health) < 1.0f);
        CHECK(std::abs(back.rebootLeft - drone.rebootLeft) < 0.2f);
        CHECK(back.lightOn);
        CHECK(back.form == drone.form);
        CHECK(std::abs(back.deployAt - drone.deployAt) < 0.06f);
        CHECK(back.dock == 2);
    };

    InputMessage input;
    input.count = 1;
    input.drone = drone;
    BitWriter up;
    WriteInput(up, input);
    const std::vector<uint8_t>& upBytes = up.Finish();
    BitReader upReader(upBytes.data(), upBytes.size());
    InputMessage upBack;
    REQUIRE(ReadInput(upReader, upBack));
    same(upBack.drone);

    SnapshotMessage snapshot;
    snapshot.count = 2;
    snapshot.players[0].playerId = 0;
    snapshot.players[1].playerId = 2;
    snapshot.players[1].alive = false;
    snapshot.players[1].drone = drone;
    BitWriter down;
    WriteSnapshot(down, snapshot);
    const std::vector<uint8_t>& downBytes = down.Finish();
    BitReader downReader(downBytes.data(), downBytes.size());
    SnapshotMessage downBack;
    REQUIRE(ReadSnapshot(downReader, downBack));
    CHECK_FALSE(downBack.players[0].drone.active);
    same(downBack.players[1].drone);
}

TEST_CASE("A drone struck, and a death that is for good, reach everybody", "[drone][net][protocol]")
{
    const auto roundTrip = [](const WorldEventMessage& sent)
    {
        BitWriter writer;
        WriteMessageHeader(writer, MessageType::WorldEvent);
        WriteWorldEvent(writer, sent);
        const std::vector<uint8_t>& bytes = writer.Finish();
        BitReader reader(bytes.data(), bytes.size());
        MessageType type = MessageType::Count;
        REQUIRE(ReadMessageHeader(reader, type));
        WorldEventMessage received;
        REQUIRE(ReadWorldEvent(reader, received));
        return received;
    };

    WorldEventMessage hit;
    hit.kind = WorldEventKind::DroneHit;
    hit.player = 3;
    hit.direction = {-30.0f, 22.0f, 12.5f};
    hit.amount = 34.0f;
    const WorldEventMessage hitBack = roundTrip(hit);
    CHECK(hitBack.kind == WorldEventKind::DroneHit);
    CHECK(hitBack.player == 3);
    CHECK(glm::distance(hitBack.direction, hit.direction) < 0.1f);
    CHECK(std::abs(hitBack.amount - 34.0f) < 0.5f);

    WorldEventMessage died;
    died.kind = WorldEventKind::PlayerDied;
    died.player = 1;
    died.amount = 0.0f;
    died.flag = true;
    CHECK(roundTrip(died).flag);
    died.flag = false;
    died.amount = 6.0f;
    const WorldEventMessage back = roundTrip(died);
    CHECK_FALSE(back.flag);
    CHECK(back.amount == 6.0f);
}

TEST_CASE("Somebody else's drone is shown where their machine says, and follows it", "[drone]")
{
    Floor floor;
    SupportDrone proxy;
    const glm::quat turned = glm::angleAxis(0.7f, glm::vec3(0.0f, 1.0f, 0.0f));
    proxy.DeployProxy(floor.scene, floor.meshes, floor.physics, {2.0f, 0.09f, 3.0f}, turned);
    REQUIRE(proxy.Active());
    REQUIRE(proxy.IsProxy());
    constexpr float dt = 1.0f / 60.0f;
    const glm::vec3 there{4.0f, 0.09f, 3.5f};
    for (int i = 0; i < 60; ++i)
    {
        proxy.SetPose(there, turned, 0.4f, -0.2f);
        proxy.SetStatus(55.0f, 0.0f);
        proxy.lightOn = true;
        floor.physics.Step(dt);
        proxy.UpdateVisual(floor.scene, floor.physics, dt);
    }
    CHECK(glm::distance(proxy.Position(), there) < 0.05f);
    CHECK(proxy.Health() == 55.0f);
    // Its body went with it
    const RayHit hit = floor.physics.RayCast(there + glm::vec3(0.0f, 2.0f, 0.0f), {0.0f, -1.0f, 0.0f}, 3.0f);
    REQUIRE(hit);
    CHECK(hit.body == proxy.Body());
    proxy.Remove(floor.scene, floor.physics);
    CHECK_FALSE(proxy.Active());
}

TEST_CASE("A support drone driven up stairs rides up them by itself", "[drone]")
{
    Floor floor;
    for (int step = 0; step < 6; ++step)
    {
        Transform tread;
        const float top = 0.18f * static_cast<float>(step + 1);
        tread.position = {0.0f, top * 0.5f, -1.5f - 0.3f * static_cast<float>(step) - 1.5f};
        floor.physics.CreateBox({1.0f, top * 0.5f, 1.5f}, tread, BodyMotion::Static);
    }
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    floor.Run(drone, {}, 0.5f);
    SupportDrone::Controls forward;
    forward.move = {0.0f, 1.0f};
    // Up to the top, a tenth of a second at a time, upright all the way
    float highest = 0.0f;
    bool stayedUpright = true;
    for (int i = 0; i < 40 && highest < 1.1f; ++i)
    {
        floor.Run(drone, forward, 0.1f);
        highest = std::max(highest, drone.Position().y);
        stayedUpright = stayedUpright && Upright(drone);
    }
    INFO("highest " << highest << ", at " << drone.Position().y << " up, " << drone.Position().z);
    CHECK(highest > 1.0f);
    CHECK(stayedUpright);
}

TEST_CASE("A support drone climbs a whole flight of the ship's steeper stairs, and drives off a stair it has stopped on",
          "[drone]")
{
    // The ship's stairs
    Floor floor;
    constexpr int kSteps = 10;
    for (int step = 0; step < kSteps; ++step)
    {
        Transform tread;
        const float top = 0.2f * static_cast<float>(step + 1);
        tread.position = {0.0f, top * 0.5f, -1.0f - 0.28f * static_cast<float>(step) - 1.5f};
        floor.physics.CreateBox({1.0f, top * 0.5f, 1.5f}, tread, BodyMotion::Static);
    }
    SupportDrone drone;
    Awake(floor, drone, {0.0f, 0.0f, 0.0f});
    floor.Run(drone, {}, 0.5f);
    SupportDrone::Controls forward;
    forward.move = {0.0f, 1.0f};
    float highest = 0.0f;
    for (int i = 0; i < 80 && highest < 0.2f * kSteps; ++i)
    {
        floor.Run(drone, forward, 0.1f);
        highest = std::max(highest, drone.Position().y);
    }
    INFO("highest " << highest << ", at " << drone.Position().y << " up, " << drone.Position().z);
    CHECK(highest > 0.2f * kSteps - 0.1f);

    // Stopped part way down, and driven again
    SupportDrone::Controls back;
    back.move = {0.0f, -1.0f};
    floor.Run(drone, back, 0.9f);
    floor.Run(drone, {}, 1.0f);
    const glm::vec3 stopped = drone.Position();
    floor.Run(drone, back, 1.5f);
    INFO("stopped at " << stopped.y << " up, " << stopped.z << "; now " << drone.Position().y << ", " << drone.Position().z);
    CHECK(glm::distance(drone.Position(), stopped) > 0.5f);
}
