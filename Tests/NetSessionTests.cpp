#include "Engine/Net/Transport.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Game/Net/NetSession.h"
#include "Game/Net/Prediction.h"
#include "Game/Net/Protocol.h"
#include "Game/Player/PlayerController.h"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>

#include <memory>
#include <vector>

using namespace pred;

// A host and a client in one process, over a transport that can be made as bad as we like
namespace
{
constexpr float kTick = 1.0f / 60.0f;

// One machine
struct Machine
{
    PhysicsWorld physics;
    PlayerController player;
    PlayerConfig config;

    explicit Machine(const glm::vec3& spawn = {0.0f, 0.05f, 0.0f})
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        physics.CreateBox({60.0f, 0.5f, 60.0f}, Transform{{0.0f, -0.5f, 0.0f}}, BodyMotion::Static);
        physics.OptimizeBroadPhase();
        REQUIRE(player.Init(physics, config, spawn));
    }

    ~Machine()
    {
        player.Shutdown();
        physics.Shutdown();
    }

    void Step(const PlayerInput& input)
    {
        physics.Step(kTick);
        player.Step(input, kTick);
    }
};

PlayerInput WalkForward()
{
    PlayerInput input;
    input.move = {0.0f, 1.0f};
    return input;
}

PlayerInput WalkBackward()
{
    PlayerInput input;
    input.move = {0.0f, -1.0f};
    return input;
}

// Runs both ends for `ticks` fixed ticks, with the client predicting and the host authoritative
struct Link
{
    Machine hostMachine;
    Machine clientMachine;
    NetHost host;
    NetClient client;
    uint32_t tick = 0;

    Link(uint16_t port, const NetConditions& conditions)
    {
        auto hostTransport = CreateLoopbackTransport(1234u);
        auto clientTransport = CreateLoopbackTransport(5678u);
        hostTransport->SetConditions(conditions);
        clientTransport->SetConditions(conditions);

        NetHost::Config hostConfig;
        hostConfig.port = port;
        REQUIRE(host.Start(std::move(hostTransport), hostConfig, hostMachine.physics, hostMachine.config,
                           {0.0f, 0.05f, 0.0f}));

        NetClient::Config clientConfig;
        REQUIRE(client.Connect(std::move(clientTransport), "loopback", port, "tester", clientConfig, "key-of-tester"));
    }

    void Run(int ticks, const PlayerInput& clientInput, const PlayerInput& hostInput = {})
    {
        for (int i = 0; i < ticks; ++i)
        {
            ++tick;
            hostMachine.Step(hostInput);
            host.Tick(tick, hostMachine.player.State(), kTick);

            clientMachine.physics.Step(kTick);
            client.Tick(clientInput, clientMachine.player, kTick);
            client.UpdateInterpolation(kTick);
        }
    }

    glm::vec3 HostViewOfClient() const
    {
        REQUIRE(host.Remotes().size() == 1);
        return host.Remotes()[0].position;
    }
};

} // namespace

// The prediction buffer

TEST_CASE("The prediction buffer keeps ticks in order and forgets settled ones", "[net][prediction]")
{
    PredictionBuffer buffer;
    PlayerInput input;
    PlayerState state;

    for (uint32_t i = 1; i <= 10; ++i)
    {
        state.position.x = static_cast<float>(i);
        buffer.Record(i, input, state);
    }
    CHECK(buffer.Size() == 10);
    CHECK(buffer.OldestSequence() == 1);
    CHECK(buffer.NewestSequence() == 10);

    REQUIRE(buffer.Find(4) != nullptr);
    CHECK(buffer.Find(4)->state.position.x == 4.0f);
    CHECK(buffer.Find(99) == nullptr);

    const std::vector<PredictedTick> after = buffer.After(7);
    REQUIRE(after.size() == 3);
    CHECK(after[0].sequence == 8);
    CHECK(after[2].sequence == 10);

    buffer.DropTo(7);
    CHECK(buffer.Size() == 3);
    CHECK(buffer.OldestSequence() == 8);
    CHECK(buffer.Find(4) == nullptr);
}

TEST_CASE("The prediction buffer never grows past its capacity", "[net][prediction]")
{
    PredictionBuffer buffer;
    PlayerInput input;
    PlayerState state;
    for (uint32_t i = 1; i <= PredictionBuffer::kCapacity * 2; ++i)
    {
        buffer.Record(i, input, state);
    }
    CHECK(buffer.Size() == PredictionBuffer::kCapacity);
    CHECK(buffer.NewestSequence() == PredictionBuffer::kCapacity * 2);
    // The oldest ticks are the ones dropped
    CHECK(buffer.OldestSequence() == PredictionBuffer::kCapacity + 1);
}

TEST_CASE("Replaying a tick replaces what was remembered about it", "[net][prediction]")
{
    PredictionBuffer buffer;
    PlayerInput input;
    PlayerState state;
    state.position.x = 1.0f;
    buffer.Record(5, input, state);

    state.position.x = 2.0f;
    buffer.UpdateState(5, state);
    REQUIRE(buffer.Find(5) != nullptr);
    CHECK(buffer.Find(5)->state.position.x == 2.0f);
    CHECK(buffer.Size() == 1);
}

// Joining

TEST_CASE("A client joins and is given a player slot", "[net][session]")
{
    NetConditions perfect;
    Link link(41001, perfect);

    CHECK_FALSE(link.client.Connected());
    link.Run(4, PlayerInput{});

    CHECK(link.client.Connected());
    CHECK(link.client.PlayerId() == 1);
    CHECK(link.host.ConnectedCount() == 1);
}

TEST_CASE("A fifth player is turned away rather than squeezed in", "[net][session]")
{
    Machine hostMachine;
    NetHost host;
    NetHost::Config config;
    config.port = 41002;
    REQUIRE(host.Start(CreateLoopbackTransport(), config, hostMachine.physics, hostMachine.config,
                       {0.0f, 0.05f, 0.0f}));

    std::vector<std::unique_ptr<NetClient>> clients;
    for (int i = 0; i < 4; ++i)
    {
        auto client = std::make_unique<NetClient>();
        REQUIRE(client->Connect(CreateLoopbackTransport(), "loopback", 41002, "extra", NetClient::Config{}));
        clients.push_back(std::move(client));
    }

    Machine clientMachine;
    for (int i = 0; i < 8; ++i)
    {
        host.Tick(static_cast<uint32_t>(i + 1), hostMachine.player.State(), kTick);
        for (auto& client : clients)
        {
            client->Tick(PlayerInput{}, clientMachine.player, kTick);
        }
    }

    // Three clients plus the host is a full game
    CHECK(host.ConnectedCount() == 3);
    int refused = 0;
    for (auto& client : clients)
    {
        if (client->Rejection() == JoinRejection::ServerFull)
        {
            ++refused;
        }
    }
    CHECK(refused == 1);
}

// Prediction

TEST_CASE("A client moves at once rather than waiting for the host", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 80.0f;
    Link link(41003, laggy);

    link.Run(12, PlayerInput{});
    REQUIRE(link.client.Connected());

    const glm::vec3 before = link.clientMachine.player.State().position;
    link.Run(6, WalkForward()); // a tenth of a second, less than one round trip
    const glm::vec3 after = link.clientMachine.player.State().position;

    CHECK(glm::length(after - before) > 0.02f);
}

TEST_CASE("The host arrives at the same place the client predicted", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 60.0f;
    laggy.jitterMs = 20.0f;
    Link link(41004, laggy);

    link.Run(20, PlayerInput{});
    REQUIRE(link.client.Connected());

    link.Run(120, WalkForward()); // two seconds of walking
    link.Run(40, PlayerInput{});

    const glm::vec3 predicted = link.clientMachine.player.State().position;
    const glm::vec3 authoritative = link.HostViewOfClient();

    // Both ran the same movement code over the same inputs
    INFO("predicted " << predicted.z << " authoritative " << authoritative.z);
    CHECK(glm::length(predicted - authoritative) < 0.25f);
    CHECK(predicted.z < -1.0f); // forward is negative Z
}

TEST_CASE("A jittery line does not pull a client about", "[net][session]")
{
    NetConditions rough;
    rough.latencyMs = 45.0f;
    rough.jitterMs = 25.0f;
    rough.lossPercent = 2.0f;
    Link link(41044, rough);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());
    const uint32_t before = link.client.CorrectionCount();
    for (int t = 0; t < 600; ++t)
    {
        PlayerInput input = WalkForward();
        input.yaw = 0.7f * std::sin(static_cast<float>(t) * 0.031f);
        input.speedScale = 0.63f;
        input.sprint = t % 200 > 120;
        link.Run(1, input);
    }
    INFO("corrections " << link.client.CorrectionCount() - before << ", starved " << link.host.StarvedTicks());
    CHECK(link.client.CorrectionCount() - before <= 3);
}

TEST_CASE("A wrong guess is corrected and the remaining inputs replayed", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 70.0f;
    Link link(41005, laggy);
    link.Run(20, PlayerInput{});
    REQUIRE(link.client.Connected());

    link.Run(30, WalkForward());

    // Shove the client's prediction somewhere the host never put it
    PlayerState wrong = link.clientMachine.player.State();
    wrong.position += glm::vec3(0.0f, 0.0f, -1.5f);
    link.clientMachine.player.RestoreState(wrong);

    const uint32_t before = link.client.CorrectionCount();
    link.Run(30, WalkForward());

    CHECK(link.client.CorrectionCount() > before);

    // Standing still lets the host run everything it has buffered
    link.Run(40, PlayerInput{});
    const glm::vec3 predicted = link.clientMachine.player.State().position;
    INFO("predicted " << predicted.z << " authoritative " << link.HostViewOfClient().z);
    CHECK(glm::length(predicted - link.HostViewOfClient()) < 0.1f);
}

TEST_CASE("A correction is hidden in the drawing rather than snapping the camera", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 70.0f;
    Link link(41006, laggy);
    link.Run(20, PlayerInput{});
    REQUIRE(link.client.Connected());
    link.Run(20, WalkForward());

    PlayerState wrong = link.clientMachine.player.State();
    wrong.position += glm::vec3(0.0f, 0.0f, -0.4f);
    link.clientMachine.player.RestoreState(wrong);
    const uint32_t before = link.client.CorrectionCount();
    link.Run(20, WalkForward());

    REQUIRE(link.client.CorrectionCount() > before);
    const float carried = glm::length(link.client.VisualOffset());
    link.Run(40, WalkForward());
    CHECK(glm::length(link.client.VisualOffset()) < carried);
}

TEST_CASE("Losing input packets does not stop the player", "[net][session]")
{
    NetConditions lossy;
    lossy.latencyMs = 50.0f;
    lossy.jitterMs = 30.0f;
    lossy.lossPercent = 25.0f;
    Link link(41007, lossy);

    link.Run(30, PlayerInput{});
    REQUIRE(link.client.Connected());

    link.Run(180, WalkForward());
    link.Run(60, PlayerInput{});

    // Every input packet repeats the last three ticks
    const glm::vec3 authoritative = link.HostViewOfClient();
    CHECK(authoritative.z < -3.0f);
    CHECK(glm::length(link.clientMachine.player.State().position - authoritative) < 0.6f);
}

// Seeing other people

TEST_CASE("A client sees the host move, interpolated and slightly behind", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 40.0f;
    Link link(41008, laggy);
    link.Run(20, PlayerInput{});
    REQUIRE(link.client.Connected());

    link.Run(120, PlayerInput{}, WalkForward()); // the host walks, the client stands still

    REQUIRE(link.client.Remotes().size() == 1);
    const RemotePlayerView& hostView = link.client.Remotes()[0];
    CHECK(hostView.id == 0);

    const glm::vec3 truth = link.hostMachine.player.State().position;
    CHECK(hostView.position.z > truth.z);
    CHECK(hostView.position.z - truth.z < 1.0f);
    CHECK(hostView.position.z < -1.0f);
}

TEST_CASE("A client is never shown its own body as a remote player", "[net][session]")
{
    NetConditions perfect;
    Link link(41009, perfect);
    link.Run(30, WalkForward(), WalkForward());

    for (const RemotePlayerView& view : link.client.Remotes())
    {
        CHECK(view.id != link.client.PlayerId());
    }
}

TEST_CASE("A disconnecting client is dropped by the host", "[net][session]")
{
    NetConditions perfect;
    Link link(41010, perfect);
    link.Run(10, PlayerInput{});
    REQUIRE(link.host.ConnectedCount() == 1);

    link.client.Disconnect();
    for (int i = 0; i < 10; ++i)
    {
        ++link.tick;
        link.host.Tick(link.tick, link.hostMachine.player.State(), kTick);
    }
    CHECK(link.host.ConnectedCount() == 0);
    CHECK(link.host.Remotes().empty());
}

TEST_CASE("World changes reach every client, and losses do not lose them", "[net][session]")
{
    // A door opening is an event
    NetConditions awful;
    awful.latencyMs = 40.0f;
    awful.jitterMs = 30.0f;
    awful.lossPercent = 33.0f;
    Link link(41011, awful);

    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    for (uint8_t i = 0; i < 6; ++i)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::DoorMoved;
        event.index = i;
        event.flag = i % 2 == 0;
        link.host.Broadcast(event);
    }

    std::vector<WorldEventMessage> received;
    for (int i = 0; i < 400 && received.size() < 6; ++i)
    {
        link.Run(1, PlayerInput{});
        for (const WorldEventMessage& event : link.client.TakeWorldEvents())
        {
            received.push_back(event);
        }
    }

    REQUIRE(received.size() == 6);
    for (uint8_t i = 0; i < 6; ++i)
    {
        INFO("event " << static_cast<int>(i));
        CHECK(received[i].kind == WorldEventKind::DoorMoved);
        CHECK(received[i].index == i); // in the order they happened
        CHECK(received[i].flag == (i % 2 == 0));
    }
}

TEST_CASE("A client asks the host to open things rather than opening them", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 50.0f;
    Link link(41012, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    link.client.SendInteract(1 /* door */, 3);
    link.Run(30, PlayerInput{});

    const std::vector<NetHost::InteractRequest> requests = link.host.TakeInteractRequests();
    REQUIRE(requests.size() == 1);
    CHECK(requests[0].player == link.client.PlayerId());
    CHECK(requests[0].kind == 1);
    CHECK(requests[0].index == 3);

    // Reading them clears them
    CHECK(link.host.TakeInteractRequests().empty());
}

TEST_CASE("A shot reaches the host with its aim intact", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 60.0f;
    laggy.lossPercent = 20.0f;
    Link link(41013, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    ShotMessage shot;
    shot.shotNumber = 7;
    shot.origin = {1.0f, 1.6f, -2.0f};
    shot.direction = glm::normalize(glm::vec3(0.1f, 0.0f, -1.0f));
    link.client.SendShot(shot);

    std::vector<NetHost::ShotRequest> requests;
    for (int i = 0; i < 200 && requests.empty(); ++i)
    {
        link.Run(1, PlayerInput{});
        requests = link.host.TakeShotRequests();
    }

    REQUIRE(requests.size() == 1);
    CHECK(requests[0].player == link.client.PlayerId());
    CHECK(requests[0].shot.shotNumber == 7);
    CHECK(glm::distance(requests[0].shot.direction, shot.direction) < 0.01f);
}

TEST_CASE("Loose objects are replicated as state", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 30.0f;
    laggy.lossPercent = 15.0f;
    Link link(41014, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    WorldStateMessage state;
    state.count = 3;
    for (uint8_t i = 0; i < 3; ++i)
    {
        state.bodies[i].id = i;
        state.bodies[i].position = {static_cast<float>(i) * 2.0f, 0.5f, -1.0f};
    }
    for (int i = 0; i < 100 && !link.client.HasWorldState(); ++i)
    {
        link.host.SendWorldState(state);
        link.Run(1, PlayerInput{});
    }

    REQUIRE(link.client.HasWorldState());
    const WorldStateMessage& got = link.client.LatestWorldState();
    REQUIRE(got.count == 3);
    CHECK(got.bodies[2].position.x == Catch::Approx(4.0f).margin(0.002));
}

TEST_CASE("The host's creatures reach a client, and an old packet does not pull one back", "[net][session][creature]")
{
    NetConditions laggy;
    laggy.latencyMs = 30.0f;
    laggy.lossPercent = 15.0f;
    Link link(41015, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    CreatureStateMessage state;
    state.sequence = 10;
    state.count = 1;
    state.creatures[0].id = 3;
    state.creatures[0].seed = 777;
    state.creatures[0].position = {4.0f, 0.0f, -6.0f};
    state.creatures[0].alive = true;
    for (int i = 0; i < 100 && link.client.CreatureStatesReceived() == 0; ++i)
    {
        link.host.SendCreatureState(state);
        link.Run(1, PlayerInput{});
    }
    REQUIRE(link.client.CreatureStatesReceived() > 0);
    CHECK(link.client.LatestCreatureState().creatures[0].seed == 777);
    CHECK(link.client.LatestCreatureState().creatures[0].position.x == Catch::Approx(4.0f).margin(0.002));

    // One that left the host before the one already here, arriving after it
    const uint32_t before = link.client.CreatureStatesReceived();
    CreatureStateMessage stale = state;
    stale.sequence = 9;
    stale.creatures[0].position = {-30.0f, 0.0f, 0.0f};
    for (int i = 0; i < 20; ++i)
    {
        link.host.SendCreatureState(stale);
        link.Run(1, PlayerInput{});
    }
    CHECK(link.client.CreatureStatesReceived() == before);
    CHECK(link.client.LatestCreatureState().creatures[0].position.x == Catch::Approx(4.0f).margin(0.002));

    CreatureStateMessage gone;
    gone.sequence = 11;
    for (int i = 0; i < 100 && link.client.LatestCreatureState().count != 0; ++i)
    {
        link.host.SendCreatureState(gone);
        link.Run(1, PlayerInput{});
    }
    CHECK(link.client.LatestCreatureState().count == 0);
}

TEST_CASE("The host can rewind to where a client was looking", "[net][session][lag]")
{
    // A client draws everyone else a fixed delay behind the newest snapshot
    NetConditions laggy;
    laggy.latencyMs = 90.0f;
    Link link(41015, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    // The host walks steadily while the client stands still and watches
    link.Run(150, PlayerInput{}, WalkForward());

    const uint32_t renderTick = link.client.RenderTick();
    REQUIRE(renderTick > 0);

    const std::vector<NetHost::PlayerPose> then = link.host.PosesAt(renderTick);
    const std::vector<NetHost::PlayerPose> now = link.host.PosesAt(link.host.CurrentTick());
    REQUIRE_FALSE(then.empty());
    REQUIRE_FALSE(now.empty());

    // The host is player zero in both
    const float thenZ = then[0].position.z;
    const float nowZ = now[0].position.z;
    INFO("client was looking at z " << thenZ << ", host is now at z " << nowZ);

    // The rewind actually goes back
    CHECK(nowZ < thenZ - 0.05f);

    // It matches where the client is actually drawing the host
    REQUIRE(link.client.Remotes().size() == 1);
    const float drawnZ = link.client.Remotes()[0].position.z;
    INFO("client is drawing the host at z " << drawnZ);
    CHECK(std::abs(drawnZ - thenZ) < 0.15f);
}

TEST_CASE("A rewind further back than anyone could need is refused", "[net][session][lag]")
{
    NetConditions laggy;
    laggy.latencyMs = 40.0f;
    Link link(41016, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());
    link.Run(120, PlayerInput{}, WalkForward());

    const uint32_t now = link.host.CurrentTick();
    const std::vector<NetHost::PlayerPose> honest = link.host.PosesAt(now - 10);
    const std::vector<NetHost::PlayerPose> absurd = link.host.PosesAt(1); // "I was looking at the start"
    REQUIRE_FALSE(honest.empty());
    REQUIRE_FALSE(absurd.empty());

    // The absurd claim is answered with the oldest rewind anyone is allowed
    const std::vector<NetHost::PlayerPose> limit = link.host.PosesAt(now - 15);
    INFO("absurd " << absurd[0].position.z << ", limit " << limit[0].position.z);
    CHECK(std::abs(absurd[0].position.z - limit[0].position.z) < 0.01f);
    // The honest one is more recent than the limit
    CHECK(honest[0].position.z < limit[0].position.z - 0.01f);
}

TEST_CASE("What a client holds reaches the host and the other clients", "[net][session]")
{
    NetConditions laggy;
    laggy.latencyMs = 45.0f;
    laggy.lossPercent = 10.0f;
    Link link(41017, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    // A rifle, half raised, mid-reload
    link.client.SetHeld(7, 0.5f, true, 0.4f);
    link.Run(60, PlayerInput{});

    REQUIRE(link.host.Remotes().size() == 1);
    const RemotePlayerView& seen = link.host.Remotes()[0];
    INFO("host sees item " << static_cast<int>(seen.heldItem) << " aim " << seen.aim);
    CHECK(seen.heldItem == 7);
    CHECK(seen.aim == Catch::Approx(0.5f).margin(0.05));
    CHECK(seen.reloading);
    CHECK(seen.reloadProgress == Catch::Approx(0.4f).margin(0.05));

    // Putting it away is seen too
    link.client.SetHeld(0, 0.0f, false, 0.0f);
    link.Run(60, PlayerInput{});
    CHECK(link.host.Remotes()[0].heldItem == 0);
    CHECK(link.host.Remotes()[0].aim == Catch::Approx(0.0f).margin(0.05));
}

TEST_CASE("Aim reaches other players as a number, not a switch", "[net][session]")
{
    // Sights come up over a fifth of a second
    NetConditions laggy;
    laggy.latencyMs = 40.0f;
    Link link(41018, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    std::vector<float> seen;
    for (int i = 0; i <= 10; ++i)
    {
        link.client.SetHeld(3, static_cast<float>(i) / 10.0f, false, 0.0f);
        link.Run(12, PlayerInput{});
        seen.push_back(link.host.Remotes()[0].aim);
    }

    // It climbed rather than jumping from nothing to everything
    int distinct = 0;
    for (size_t i = 1; i < seen.size(); ++i)
    {
        if (std::abs(seen[i] - seen[i - 1]) > 0.02f)
        {
            ++distinct;
        }
    }
    INFO("saw " << distinct << " separate steps between hip and sights");
    CHECK(distinct >= 6);
}

TEST_CASE("A climb is visible to everyone else", "[net][session]")
{
    // A climb moves the character along a fixed path
    NetConditions laggy;
    laggy.latencyMs = 40.0f;
    Link link(41019, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    // Put the host mid-climb by hand
    PlayerState& state = link.hostMachine.player.State();
    state.mantling = true;
    state.mantleTime = 0.4f;
    state.mantleDuration = 0.8f;
    state.mantleEdge = {1.5f, 1.1f, -2.5f};

    for (int i = 0; i < 40; ++i)
    {
        link.Run(1, PlayerInput{});
        state.mantling = true;
        state.mantleTime = 0.4f;
        state.mantleDuration = 0.8f;
        state.mantleEdge = {1.5f, 1.1f, -2.5f};
    }

    REQUIRE(link.client.Remotes().size() == 1);
    const RemotePlayerView& seen = link.client.Remotes()[0];
    INFO("client sees mantling=" << seen.mantling << " phase " << seen.mantlePhase << " edge "
                                 << seen.mantleEdge.x << "," << seen.mantleEdge.y);
    CHECK(seen.mantling);
    CHECK(seen.mantlePhase == Catch::Approx(0.5f).margin(0.05));
    CHECK(seen.mantleEdge.x == Catch::Approx(1.5f).margin(0.01));
    CHECK(seen.mantleEdge.y == Catch::Approx(1.1f).margin(0.01));
}

TEST_CASE("Everyone is told who else is here, by name", "[net][session]")
{
    // The roster
    NetConditions perfect;
    Link link(41020, perfect);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());

    const std::vector<NetClient::KnownPeer>& peers = link.client.Peers();
    REQUIRE_FALSE(peers.empty());

    CHECK(peers[0].id == 0);
    CHECK_FALSE(peers[0].name.empty());

    // This client
    const auto self = std::find_if(peers.begin(), peers.end(),
                                   [&](const NetClient::KnownPeer& peer)
                                   { return peer.id == link.client.PlayerId(); });
    REQUIRE(self != peers.end());
    CHECK(self->name == "tester");
}

TEST_CASE("Every client knows when the host has gone", "[net][session]")
{
    // The game is the host's
    Machine hostMachine;
    NetHost host;
    NetHost::Config config;
    config.port = 41021;
    REQUIRE(host.Start(CreateLoopbackTransport(), config, hostMachine.physics, hostMachine.config,
                       {0.0f, 0.05f, 0.0f}));

    std::vector<std::unique_ptr<NetClient>> clients;
    for (int i = 0; i < 3; ++i)
    {
        auto client = std::make_unique<NetClient>();
        REQUIRE(client->Connect(CreateLoopbackTransport(), "loopback", 41021, "player",
                                NetClient::Config{}));
        clients.push_back(std::move(client));
    }

    Machine clientMachine;
    const auto pump = [&](int ticks)
    {
        for (int i = 0; i < ticks; ++i)
        {
            host.Tick(static_cast<uint32_t>(i + 1), hostMachine.player.State(), kTick);
            for (auto& client : clients)
            {
                client->Tick(PlayerInput{}, clientMachine.player, kTick);
            }
        }
    };
    pump(40);
    for (auto& client : clients)
    {
        REQUIRE(client->Connected());
    }

    // The host goes
    host.Stop();
    pump(40);

    for (auto& client : clients)
    {
        CHECK(client->HostLost());
        CHECK_FALSE(client->Connected());
    }
}

TEST_CASE("A joining client is caught up only once it asks", "[net][session]")
{
    NetConditions perfect;
    Link link(41031, perfect);
    link.Run(6, PlayerInput{});
    REQUIRE(link.client.Connected());

    // Nothing yet
    CHECK(link.host.TakeJoined().empty());

    link.client.SendReady();
    link.Run(6, PlayerInput{});

    const std::vector<uint8_t> joined = link.host.TakeJoined();
    REQUIRE(joined.size() == 1);
    CHECK(joined[0] == link.client.PlayerId());
    // And known again by what they say they are
    CHECK(link.host.KeyOf(joined[0]) == "key-of-tester");
    CHECK(link.host.KeyOf(9).empty());
}

TEST_CASE("The host is told what a client has on them", "[net][session]")
{
    NetConditions perfect;
    Link link(41033, perfect);
    link.Run(6, PlayerInput{});
    REQUIRE(link.client.Connected());
    const std::string kit = R"({"slots":[[0,"sidearm",1,8,24,-1]],"selected":0})";
    link.client.SendKit(kit);
    // More than it takes is not sent in pieces
    link.client.SendKit(std::string(4000, 'x'));
    link.Run(6, PlayerInput{});
    const std::vector<NetHost::KitTold> told = link.host.TakeKits();
    REQUIRE(told.size() == 1);
    CHECK(told[0].player == link.client.PlayerId());
    CHECK(told[0].text == kit);
}

TEST_CASE("What a departing player was carrying is handed back", "[net][session]")
{
    // It came out of the world and it belongs to the world
    NetConditions perfect;
    Link link(41032, perfect);
    link.Run(10, PlayerInput{});
    REQUIRE(link.host.ConnectedCount() == 1);

    constexpr uint16_t kKeycard = 4;
    link.host.NoteCarried(link.client.PlayerId(), kKeycard, 1);

    link.client.Disconnect();
    for (int i = 0; i < 10; ++i)
    {
        ++link.tick;
        link.host.Tick(link.tick, link.hostMachine.player.State(), kTick);
    }

    const std::vector<NetHost::Departure> departed = link.host.TakeDeparted();
    REQUIRE(departed.size() == 1);
    REQUIRE(departed[0].carried.size() == 1);
    CHECK(departed[0].carried[0].first == kKeycard);
    CHECK(departed[0].carried[0].second == 1);
    CHECK(departed[0].name == "tester");
    CHECK(departed[0].alive);
    CHECK(departed[0].health == 100.0f);
}

TEST_CASE("The host times everybody's round trip and tells everybody", "[net][session][ping]")
{
    // Nobody can measure their own connection from one end
    NetConditions slow;
    slow.latencyMs = 60.0f; // one way, so a round trip of about 120 ms
    Link link(41030, slow);
    link.Run(240, PlayerInput{});
    REQUIRE(link.client.Connected());

    // What the client reads back off its own row in the snapshot
    const int measured = static_cast<int>(link.client.PingMs());
    INFO("client reads its ping as " << measured << " ms, against 120 ms of simulated round trip");
    CHECK(measured >= 100);
    CHECK(measured <= 220);

    REQUIRE_FALSE(link.host.Remotes().empty());
    const int asHostSeesIt = static_cast<int>(link.host.Remotes()[0].pingMs);
    INFO("host has that client at " << asHostSeesIt << " ms");
    CHECK(asHostSeesIt >= 100);
    CHECK(asHostSeesIt <= 220);
}

TEST_CASE("Hosting on your own costs nothing per tick", "[net][session]")
{
    Machine machine;
    NetHost host;
    NetHost::Config config;
    config.port = 41031;
    REQUIRE(host.Start(CreateLoopbackTransport(), config, machine.physics, machine.config,
                       {0.0f, 0.05f, 0.0f}));

    for (uint32_t i = 1; i <= 120; ++i)
    {
        machine.Step(PlayerInput{});
        host.Tick(i, machine.player.State(), kTick);
    }

    CHECK(host.Remotes().empty());
    CHECK(host.CurrentTick() == 120);
    CHECK(host.PosesAt(119).empty());

    CHECK(host.Running());
}

// Proximity voice

TEST_CASE("Voice reaches the people near the speaker and nobody else", "[net][session][voice]")
{
    Machine hostMachine;
    Machine closeMachine({2.0f, 0.05f, 0.0f});
    Machine walkerMachine({4.0f, 0.05f, 0.0f});
    NetHost host;
    NetClient beside;
    NetClient walker;

    NetHost::Config hostConfig;
    hostConfig.port = 41032;
    REQUIRE(host.Start(CreateLoopbackTransport(11u), hostConfig, hostMachine.physics, hostMachine.config,
                       {0.0f, 0.05f, 0.0f}));
    NetClient::Config clientConfig;
    REQUIRE(beside.Connect(CreateLoopbackTransport(22u), "loopback", hostConfig.port, "beside", clientConfig));
    REQUIRE(walker.Connect(CreateLoopbackTransport(33u), "loopback", hostConfig.port, "walker", clientConfig));

    uint32_t tick = 0;
    const auto run = [&](int ticks, const PlayerInput& walkerInput)
    {
        for (int i = 0; i < ticks; ++i)
        {
            ++tick;
            hostMachine.Step(PlayerInput{});
            host.Tick(tick, hostMachine.player.State(), kTick);

            closeMachine.physics.Step(kTick);
            beside.Tick(PlayerInput{}, closeMachine.player, kTick);
            beside.UpdateInterpolation(kTick);

            walkerMachine.physics.Step(kTick);
            walker.Tick(walkerInput, walkerMachine.player, kTick);
            walker.UpdateInterpolation(kTick);
        }
    };

    run(40, PlayerInput{});
    REQUIRE(beside.Connected());
    REQUIRE(walker.Connected());
    const uint8_t besideId = beside.PlayerId();
    const uint8_t walkerId = walker.PlayerId();

    const auto walkerRange = [&]()
    {
        for (const RemotePlayerView& remote : host.Remotes())
        {
            if (remote.id == walkerId)
            {
                return glm::length(remote.position - hostMachine.player.State().position);
            }
        }
        return 0.0f;
    };

    const std::vector<uint8_t> frame(48, 0xA5);
    const auto heardBy = [&](NetClient& client)
    {
        std::vector<uint8_t> speakers;
        for (const NetClient::VoiceHeard& heard : client.TakeVoice())
        {
            speakers.push_back(heard.speaker);
        }
        return speakers;
    };
    const auto heardByHost = [&]()
    {
        std::vector<uint8_t> speakers;
        for (const NetHost::VoiceHeard& heard : host.TakeVoice())
        {
            // What the host plays out loud
            if (heard.audible)
            {
                speakers.push_back(heard.speaker);
            }
        }
        return speakers;
    };

    // Everybody is standing together
    host.SendVoice(1, frame, hostMachine.player.State().position);
    beside.SendVoice(1, frame);
    walker.SendVoice(1, frame);
    run(20, PlayerInput{});
    REQUIRE(walkerRange() < kVoiceRange);
    CHECK(heardByHost().size() == 2);
    CHECK(heardBy(beside).size() == 2);
    CHECK(heardBy(walker).size() == 2);

    // One of them walks off until the host has it well out of earshot
    for (int guard = 0; guard < 20 && walkerRange() < kVoiceRange + 6.0f; ++guard)
    {
        run(60, WalkForward());
    }
    INFO("the walker is " << walkerRange() << " m from the host");
    REQUIRE(walkerRange() > kVoiceRange);
    heardBy(beside);
    heardBy(walker);
    heardByHost();

    // The host speaks
    host.SendVoice(2, frame, hostMachine.player.State().position);
    run(20, PlayerInput{});
    CHECK(heardBy(beside) == std::vector<uint8_t>{0});
    CHECK(heardBy(walker).empty());

    beside.SendVoice(2, frame);
    run(20, PlayerInput{});
    CHECK(heardByHost() == std::vector<uint8_t>{besideId});
    CHECK(heardBy(walker).empty());
    CHECK(heardBy(beside).empty()); // and never your own voice back

    // The one across the map speaks and is heard by nobody at all
    walker.SendVoice(2, frame);
    run(20, PlayerInput{});
    CHECK(heardByHost().empty());
    CHECK(heardBy(beside).empty());

    // Once it has walked back, the same words arrive
    for (int guard = 0; guard < 20 && walkerRange() > 6.0f; ++guard)
    {
        run(60, WalkBackward());
    }
    REQUIRE(walkerRange() < kVoiceRange);
    heardBy(beside);
    heardBy(walker);
    heardByHost();
    beside.SendVoice(3, frame);
    walker.SendVoice(3, frame);
    run(20, PlayerInput{});
    CHECK(heardByHost().size() == 2);
    CHECK(heardBy(beside) == std::vector<uint8_t>{walkerId});
    CHECK(heardBy(walker) == std::vector<uint8_t>{besideId});
}

TEST_CASE("The host does not fall further behind a client with every hiccup", "[net][session]")
{
    NetConditions steady;
    steady.latencyMs = 40.0f;
    steady.jitterMs = 10.0f;
    Link link(41033, steady);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());
    link.Run(180, WalkForward());
    const auto unrun = [&] { return static_cast<int>(link.client.Sequence() - link.client.LastAcknowledged()); };
    const int before = unrun();

    // The host stalls for half a second
    for (int i = 0; i < 30; ++i)
    {
        link.clientMachine.physics.Step(kTick);
        link.client.Tick(WalkForward(), link.clientMachine.player, kTick);
        link.client.UpdateInterpolation(kTick);
    }
    link.Run(300, WalkForward());
    const int after = unrun();

    INFO("inputs not yet run by the host: " << before << " before the hiccup, " << after << " five seconds after");
    CHECK(after <= before + 3);
}

TEST_CASE("Somebody on a ladder is seen on it, on the same ladder, by everyone else", "[net][session][ladder]")
{
    NetConditions laggy;
    laggy.latencyMs = 40.0f;
    Link link(41033, laggy);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());
    // The host's player on the fourth of the level's ladders
    std::vector<Ladder> ladders(4);
    for (Ladder& ladder : ladders)
    {
        ladder.foot = link.hostMachine.player.State().position + glm::vec3(0.0f, 0.0f, -0.4f);
    }
    link.hostMachine.player.SetLadders(&ladders);
    PlayerState& state = link.hostMachine.player.State();
    state.climbing = true;
    state.ladder = 3;
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Remotes().size() == 1);
    CHECK(link.client.Remotes()[0].climbing);
    CHECK(link.client.Remotes()[0].ladder == 3);
    state.climbing = false;
    state.ladder = -1;
    link.Run(40, PlayerInput{});
    CHECK_FALSE(link.client.Remotes()[0].climbing);
}

TEST_CASE("A client carried up in a lift is not corrected on the way, and both ends have it at the top", "[net][session][lift]")
{
    // The car goes on each machine's own clock
    NetConditions laggy;
    laggy.latencyMs = 60.0f;
    laggy.jitterMs = 10.0f;
    Link link(41031, laggy);
    // Its car's floor, under where the client stands, in both worlds
    const auto platform = [](Machine& machine)
    {
        const BodyHandle body = machine.physics.CreateBox({1.2f, 0.06f, 1.2f}, Transform{{0.0f, -0.06f, 0.0f}}, BodyMotion::Kinematic);
        machine.physics.OptimizeBroadPhase();
        return body;
    };
    const BodyHandle hostCar = platform(link.hostMachine);
    const BodyHandle clientCar = platform(link.clientMachine);
    link.Run(40, PlayerInput{});
    REQUIRE(link.client.Connected());
    const uint8_t id = link.client.PlayerId();

    constexpr int kTrip = 150;
    constexpr int kLate = 5;
    const auto car = [&](int t) { return 3.6f * std::clamp(static_cast<float>(t) / kTrip, 0.0f, 1.0f); };
    const uint32_t before = link.client.CorrectionCount();
    for (int t = 1; t <= kTrip + kLate; ++t)
    {
        link.hostMachine.physics.SetTransform(hostCar, Transform{{0.0f, car(t) - 0.06f, 0.0f}});
        link.clientMachine.physics.SetTransform(clientCar, Transform{{0.0f, car(t - kLate) - 0.06f, 0.0f}});
        link.host.SetPlayerRiding(id, t <= kTrip, glm::vec3(0.0f, car(t) - car(t - 1), 0.0f));
        link.client.SetRiding(t > kLate && t < kTrip + kLate);
        if (t > kLate)
        {
            link.clientMachine.player.Carry(glm::vec3(0.0f, car(t - kLate) - car(t - kLate - 1), 0.0f));
        }
        link.Run(1, PlayerInput{});
    }
    CHECK(link.client.CorrectionCount() == before);
    link.Run(60, PlayerInput{});
    const glm::vec3 predicted = link.clientMachine.player.State().position;
    const glm::vec3 authoritative = link.HostViewOfClient();
    INFO("predicted " << predicted.y << " authoritative " << authoritative.y);
    CHECK(std::abs(predicted.y - 3.6f) < 0.1f);
    CHECK(glm::length(predicted - authoritative) < 0.1f);
    CHECK(link.clientMachine.player.State().grounded);
}
