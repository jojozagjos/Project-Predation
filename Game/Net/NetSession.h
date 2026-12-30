#pragma once

#include "Engine/Net/Transport.h"
#include "Game/Net/Prediction.h"
#include "Game/Net/Protocol.h"
#include "Game/Player/PlayerTypes.h"

#include <glm/vec3.hpp>

#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <string>
#include <vector>

namespace pred
{
class PhysicsWorld;
class PlayerController;
struct SuitFit;

enum class SessionMode : uint8_t
{
    Offline,
    Host,
    Client
};

const char* SessionModeName(SessionMode mode);

// Somebody else, as this machine knows them
struct RemotePlayerView
{
    uint8_t id = 0;
    std::string name;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    PlayerStance stance = PlayerStance::Standing;
    float leanAmount = 0.0f;
    float stridePhase = 0.0f;
    float health = 100.0f;
    bool grounded = true;
    bool alive = true;

    // What they are carrying and what their hands are doing with it
    uint8_t heldItem = 0;
    float aim = 0.0f;
    bool reloading = false;
    float reloadProgress = 0.0f;
    bool reloadEmpty = false;
    uint8_t side = 0;
    bool torchOn = false;

    DroneState drone;

    // Held by a creature
    uint8_t heldBy = kNotHeld;

    // Climbing, so a remote player is seen hauling themselves over a ledge rather than sliding up a wall
    bool mantling = false;
    bool climbing = false; // on a ladder, the level's `ladder`
    uint8_t ladder = 0;
    bool swimming = false;
    bool jetting = false;
    float mantlePhase = 0.0f;
    glm::vec3 mantleEdge{0.0f};

    // Their round trip to the host in milliseconds, as the host measures it
    uint16_t pingMs = 0;
};

// The host

// Runs the real simulation for everybody
class NetHost
{
public:
    struct Config
    {
        uint16_t port = kDefaultPort;
        uint16_t snapshotHz = 30; // how often clients hear back
        uint16_t tickHz = 60;
        // How many ticks of input to hold before running any
        uint8_t inputBufferTicks = 2;
        // What to call this machine on everyone else's player list
        std::string name = "host";
    };

    NetHost();
    ~NetHost();
    NetHost(const NetHost&) = delete;
    NetHost& operator=(const NetHost&) = delete;

    bool Start(std::unique_ptr<Transport> transport, const Config& config, PhysicsWorld& physics,
               const PlayerConfig& playerConfig, const glm::vec3& spawn);
    void Stop();
    bool Running() const { return m_running; }
    // Where the game wants somebody who joins now, by their number
    void SetSpawnFor(std::function<glm::vec3(uint8_t)> spawnFor) { m_spawnFor = std::move(spawnFor); }
    void SetWater(const WaterQuery* water);
    void SetRestful(const RestQuery* restful);
    // The ladders there are to climb, the same
    void SetLadders(const std::vector<Ladder>* ladders);

    // Once per fixed tick, after the local player has been stepped
    void Tick(uint32_t tick, const PlayerState& localState, float dt);

    // The world

    struct InteractRequest
    {
        uint8_t player = 0;
        uint8_t kind = 0;
        uint16_t index = 0;
        uint16_t item = 0;
    };

    struct ShotRequest
    {
        uint8_t player = 0;
        ShotMessage shot;
    };

    struct DropRequest
    {
        uint8_t player = 0;
        DropMessage drop;
    };

    struct PlayerPose
    {
        uint8_t id = 0;
        glm::vec3 position{0.0f};
        PlayerStance stance = PlayerStance::Standing;
        bool alive = true;
    };

    // Everyone's position at a tick in the recent past, for deciding what a shot hit
    std::vector<PlayerPose> PosesAt(uint32_t tick) const;
    uint32_t CurrentTick() const { return m_tick; }

    std::vector<InteractRequest> TakeInteractRequests() { return std::exchange(m_interactRequests, {}); }
    std::vector<ShotRequest> TakeShotRequests() { return std::exchange(m_shotRequests, {}); }
    std::vector<DropRequest> TakeDropRequests() { return std::exchange(m_dropRequests, {}); }
    // Somebody using what is in their hand, with who they are filled in by the host
    struct ItemUseRequest
    {
        uint8_t player = 0;
        ItemUseMessage use;
    };
    std::vector<ItemUseRequest> TakeItemUses() { return std::exchange(m_itemUses, {}); }
    // What was asked for at, or put back in, the loadout locker, with who drew them filled in by the host
    struct LockerRequest
    {
        uint8_t player = 0;
        LockerMessage ask;
    };
    std::vector<LockerRequest> TakeLockerAsks() { return std::exchange(m_lockerAsks, {}); }
    // Console commands a client has asked the world to run (developer builds), with who asked
    struct CommandRequest
    {
        uint8_t player = 0;
        std::string line;
    };
    std::vector<CommandRequest> TakeCommands() { return std::exchange(m_commands, {}); }
    // Things clients have asked of the campaign, with who asked
    struct CampaignAsk
    {
        uint8_t player = 0;
        CampaignRequest request;
    };
    std::vector<CampaignAsk> TakeCampaignRequests() { return std::exchange(m_campaignRequests, {}); }
    // A document (the campaign) sent whole, in parts, to one player or (-1) to everybody let in
    void SendDocument(int playerId, DocumentKind kind, const std::string& text);
    // How the ship stands, to everybody let in
    void SendTravel(const TravelMessage& travel);
    // The shared map, as somebody has just moved it, to everybody let in
    void SendMapView(const MapViewMessage& view);
    // The map as clients have moved it, oldest first, each with its driver set to who sent it
    std::vector<MapViewMessage> TakeMapViews() { return std::exchange(m_mapViews, {}); }
    // Health back, into the controller the host simulates for them
    void HealPlayer(uint8_t playerId, float amount);
    // The host keeps a tally of what each client has picked up
    void NoteCarried(uint8_t player, uint16_t item, int count);
    bool TakeCarried(uint8_t player, uint16_t item, int count);
    int CarriedCount(uint8_t player, uint16_t item) const;
    void SetVoiceEverywhere(bool everywhere) { m_voiceEverywhere = everywhere; }
    // What they now have of something, outright
    void SetCarried(uint8_t player, uint16_t item, int count);
    // Players who have just been let in
    std::vector<uint8_t> TakeJoined() { return std::exchange(m_joined, {}); }
    // Which player that is, the same each time they come back (JoinMessage::key); empty if they never said
    std::string KeyOf(uint8_t player) const;
    // What clients last said they have on them, with who
    struct KitTold
    {
        uint8_t player = 0;
        std::string text;
    };
    std::vector<KitTold> TakeKits() { return std::exchange(m_kits, {}); }

    // Somebody who has gone, and what they were carrying when they went
    struct Departure
    {
        uint8_t player = 0;
        glm::vec3 position{0.0f};
        float yaw = 0.0f;
        float pitch = 0.0f;
        float health = 100.0f;
        bool alive = true;
        std::string name;
        std::vector<std::pair<uint16_t, int>> carried;
    };
    std::vector<Departure> TakeDeparted() { return std::exchange(m_departed, {}); }

    // Voice heard from somebody else, waiting to be played
    struct VoiceHeard
    {
        uint8_t speaker = 0;
        uint16_t sequence = 0;
        std::vector<uint8_t> frame;
        bool audible = true;
        uint8_t radio = 0;
    };
    std::vector<VoiceHeard> TakeVoice();

    // The host talking
    void SendVoice(uint16_t sequence, const std::vector<uint8_t>& frame, const glm::vec3& from, uint8_t radio = 0);
    void SendCreatureVoice(uint8_t creature, uint16_t sequence, const std::vector<uint8_t>& frame, const glm::vec3& from);

    void Broadcast(const WorldEventMessage& event);
    void BroadcastPeerList();
    // Into the game from the lobby, or back
    void SetStarted(bool started);
    bool Started() const { return m_started; }
    void SendTo(uint8_t playerId, const WorldEventMessage& event);
    void SendWorldState(const WorldStateMessage& state);
    void SendCreatureState(const CreatureStateMessage& state);
    void SendLimp(const LimpMessage& limp);

    // What a client is holding and doing with it
    void SetPlayerHeld(uint8_t playerId, uint8_t heldItem, float aim, bool reloading, float progress,
                       bool reloadEmpty = false, uint8_t side = 0);
    // Whether their torch is lit
    void SetPlayerTorch(uint8_t playerId, bool on);
    // A dead player's drone, as their machine says
    void SetPlayerDrone(uint8_t playerId, const DroneState& drone);
    // A creature has hold of a player, or has let go (`by` kNotHeld)
    void SetPlayerGrabbed(uint8_t playerId, uint8_t by, const glm::vec3& feet, float yaw);
    void PinPlayer(uint8_t playerId, bool pinned, const glm::vec3& feet, float yaw);
    // Riding in a lift's car (Lifts)
    void SetPlayerRiding(uint8_t playerId, bool riding, const glm::vec3& carried = glm::vec3(0.0f));
    // How many times a client has pressed jump since this was last asked
    int TakeJumpPresses(uint8_t playerId);
    // How close a held player is to working free, sent to them for their bar
    void SetStruggle(uint8_t playerId, float struggle);
    // Damage a client
    void ApplyDamageTo(uint8_t playerId, float amount, const char* cause = "gunfire");
    void RespawnPlayer(uint8_t playerId, const glm::vec3& position);
    // What a client's suit does to how they move (PlayerController::SetFit)
    void SetFitOf(uint8_t playerId, const SuitFit& fit);
    float HealthOf(uint8_t playerId) const;
    float StaminaOf(uint8_t playerId) const;

    Transport* GetTransport() { return m_transport.get(); }
    const std::vector<RemotePlayerView>& Remotes() const { return m_views; }
    size_t ConnectedCount() const;
    // Ticks a client had no input for and the host had to repeat the last one
    uint32_t StarvedTicks() const { return m_starvedTicks; }

private:
    struct Client;

    void HandlePacket(const NetPacket& packet);
    void HandleJoin(PeerId peer, BitReader& reader);
    void SendRejection(PeerId peer, JoinRejection reason);
    void RemoveClient(PeerId peer);
    Client* FindClient(PeerId peer);
    void BuildViews(const PlayerState& localState);
    void SendSnapshots(uint32_t tick, const PlayerState& localState);
    uint8_t AllocatePlayerId() const;

    std::unique_ptr<Transport> m_transport;
    std::vector<std::unique_ptr<Client>> m_clients;
    std::vector<RemotePlayerView> m_views;
    std::vector<NetPacket> m_incoming;
    std::vector<InteractRequest> m_interactRequests;
    std::vector<ShotRequest> m_shotRequests;
    std::vector<DropRequest> m_dropRequests;
    std::vector<VoiceHeard> m_voiceHeard;
    std::vector<ItemUseRequest> m_itemUses;
    std::vector<LockerRequest> m_lockerAsks;
    std::vector<CommandRequest> m_commands;
    std::vector<CampaignAsk> m_campaignRequests;
    std::vector<MapViewMessage> m_mapViews;
    uint16_t m_documentSerial = 0;
    glm::vec3 m_localPosition{0.0f};
    // One place that decides who hears a frame and sends it to them
    bool m_voiceEverywhere = false;
    void ForwardVoice(uint8_t speaker, bool creature, uint8_t radio, uint16_t sequence, const std::vector<uint8_t>& frame,
                      const glm::vec3& from);
    struct HistoryEntry
    {
        uint32_t tick = 0;
        std::vector<PlayerPose> poses;
    };
    // A second of it
    static constexpr size_t kHistoryTicks = 60;
    // How far back a client is allowed to claim it was looking
    static constexpr uint32_t kMaxRewindTicks = 15;
    std::vector<HistoryEntry> m_history;
    uint32_t m_tick = 0;
    std::vector<uint8_t> m_joined;
    std::vector<Departure> m_departed;
    std::vector<KitTold> m_kits;
    Config m_config;
    PhysicsWorld* m_physics = nullptr;
    PlayerConfig m_playerConfig;
    const WaterQuery* m_water = nullptr;
    const RestQuery* m_restful = nullptr;
    const std::vector<Ladder>* m_ladders = nullptr;
    glm::vec3 m_spawn{0.0f};
    std::function<glm::vec3(uint8_t)> m_spawnFor;
    float m_snapshotTimer = 0.0f;
    uint32_t m_starvedTicks = 0;
    // Whether the game has started or everybody is still in the lobby
    bool m_started = false;
    uint8_t m_localHeldItem = 0;
    float m_localAim = 0.0f;
    bool m_localReloading = false;
    float m_localReloadProgress = 0.0f;
    bool m_localReloadEmpty = false;
    uint8_t m_localSide = 0;
    bool m_localTorch = false;
    DroneState m_localDrone;
    uint8_t m_localHeldBy = kNotHeld;
    bool m_running = false;
};

// The client

// Predicts its own movement and interpolates everyone else
class NetClient
{
public:
    // Whether a creature has hold of this player, as the host last said
    bool HeldByHost() const { return m_heldByHost; }
    // Which creature, by its network id, while held
    uint8_t HeldByCreature() const { return m_heldByCreature; }
    float StruggleFromHost() const { return m_struggleFromHost; }
    // Riding in a lift's car
    void SetRiding(bool riding) { m_riding = riding; }
    struct Config
    {
        // Two snapshot intervals at 30 Hz
        float interpolationDelay = 0.066f;
        ReconciliationSettings reconciliation;
    };

    NetClient();
    ~NetClient();
    NetClient(const NetClient&) = delete;
    NetClient& operator=(const NetClient&) = delete;

    bool Connect(std::unique_ptr<Transport> transport, const std::string& address, uint16_t port,
                 const std::string& name, const Config& config, const std::string& key = {});
    void Disconnect();
    // What is on them, slot by slot, for the host to keep
    void SendKit(const std::string& text);

    bool Connecting() const { return m_transport != nullptr && !m_welcomed; }
    bool Connected() const { return m_welcomed; }
    uint8_t PlayerId() const { return m_playerId; }
    // Asked to be let in, and nobody answered
    bool Unanswered() const { return m_transport == nullptr && !m_welcomed; }
    JoinRejection Rejection() const { return m_rejection; }

    // Once per fixed tick
    void SetHeld(uint8_t heldItem, float aim, bool reloading, float progress, bool reloadEmpty = false, uint8_t side = 0);
    // Whether this machine.s torch is lit
    void SetTorch(bool on);
    // The drone this player is driving, dead, sent with every input
    void SetDrone(const DroneState& drone);

    void Tick(const PlayerInput& input, PlayerController& local, float dt);

    // Once per frame
    void UpdateInterpolation(float frameDeltaSeconds);

    // Added to the local player's drawn position
    const glm::vec3& VisualOffset() const { return m_visualError; }

    // The world

    // Everyone else in the game, as the host last described them
    struct KnownPeer
    {
        uint8_t id = 0;
        std::string name;
    };
    const std::vector<KnownPeer>& Peers() const { return m_peers; }
    // Whether the host has started the game
    bool HostStarted() const { return m_hostStarted; }
    // What to call a player, from the roster
    std::string NameOf(uint8_t id) const;
    const std::string& Name() const { return m_name; }
    // True once the host this client was playing with has gone
    bool HostLost() const { return m_hostLost; }

    std::vector<WorldEventMessage> TakeWorldEvents() { return std::exchange(m_worldEvents, {}); }
    const WorldStateMessage& LatestWorldState() const { return m_worldState; }
    bool HasWorldState() const { return m_hasWorldState; }
    // The newest creature state, and a count of how many have arrived
    const CreatureStateMessage& LatestCreatureState() const { return m_creatureState; }
    uint32_t CreatureStatesReceived() const { return m_creatureStatesReceived; }
    // How what lies limp lies, since last asked, the newest of each last
    std::vector<LimpMessage> TakeLimps() { return std::exchange(m_limps, {}); }

    void SendInteract(uint8_t kind, uint16_t index, uint16_t item = 0);
    // Sent once, after this machine has built its world
    void SendReady();
    void SendDrop(const DropMessage& drop);
    void SendItemUse(const ItemUseMessage& use);
    void SendLocker(const LockerMessage& ask);
    void SendCommand(const std::string& line);
    void SendCampaignRequest(const CampaignRequest& request);
    // The shared map, as this player has just moved it
    void SendMapView(const MapViewMessage& view);
    // The map as the host has passed it on, oldest first
    std::vector<MapViewMessage> TakeMapViews() { return std::exchange(m_mapViews, {}); }
    // Documents the host has sent that have arrived whole since last asked, oldest first
    struct Document
    {
        DocumentKind kind = DocumentKind::Campaign;
        std::string text;
    };
    std::vector<Document> TakeDocuments() { return std::exchange(m_documents, {}); }
    // The newest word of the ship, and how many have come
    const TravelMessage& LatestTravel() const { return m_travel; }
    uint32_t TravelsReceived() const { return m_travelsReceived; }
    // My microphone, on its way to the host, which decides who is close enough to hear it
    void SendVoice(uint16_t sequence, const std::vector<uint8_t>& frame, uint8_t radio = 0);
    // Voice from other people, waiting to be played
    struct VoiceHeard
    {
        uint8_t speaker = 0;
        uint16_t sequence = 0;
        std::vector<uint8_t> frame;
        bool creature = false;
        uint8_t radio = 0;
    };
    std::vector<VoiceHeard> TakeVoice();
    void SendShot(const ShotMessage& shot);

    const std::vector<RemotePlayerView>& Remotes() const { return m_views; }
    const ReconciliationResult& LastReconciliation() const { return m_lastReconciliation; }
    // How many times the host has disagreed
    uint32_t CorrectionCount() const { return m_corrections; }
    uint32_t Sequence() const { return m_sequence; }
    // The newest of this client's inputs the host says it has run
    uint32_t LastAcknowledged() const { return m_lastAcknowledged; }
    // The host tick this client is drawing everyone else at
    uint32_t RenderTick() const { return m_renderTick; }
    // This machine's round trip to the host in milliseconds, as the host measured it
    uint16_t PingMs() const { return m_pingMs; }
    Transport* GetTransport() { return m_transport.get(); }

private:
    struct SnapshotRecord
    {
        float time = 0.0f;
        SnapshotMessage message;
    };

    void HandlePacket(const NetPacket& packet);
    void SendJoin();
    void SendInput();
    void Reconcile(const SnapshotMessage& snapshot, PlayerController& local, float dt);

    std::unique_ptr<Transport> m_transport;
    std::vector<NetPacket> m_incoming;
    std::vector<SnapshotRecord> m_snapshots;
    std::vector<RemotePlayerView> m_views;
    std::vector<KnownPeer> m_peers;
    bool m_hostStarted = false;
    std::vector<WorldEventMessage> m_worldEvents;
    // Documents arriving
    struct DocumentAssembly
    {
        uint16_t serial = 0;
        uint8_t next = 0;
        std::string text;
    };
    std::map<uint8_t, DocumentAssembly> m_documentParts;
    std::vector<Document> m_documents;
    TravelMessage m_travel;
    uint32_t m_travelsReceived = 0;
    std::vector<MapViewMessage> m_mapViews;
    std::vector<VoiceHeard> m_voiceIn;
    WorldStateMessage m_worldState;
    CreatureStateMessage m_creatureState;
    std::vector<LimpMessage> m_limps;
    std::array<std::array<uint16_t, 256>, static_cast<size_t>(LimpKind::Count)> m_limpSequence{};
    uint32_t m_creatureStatesReceived = 0;
    PredictionBuffer m_history;
    bool m_heldByHost = false;
    uint8_t m_heldByCreature = 0xFF;
    float m_struggleFromHost = 0.0f;
    bool m_riding = false;
    Config m_config;
    ReconciliationResult m_lastReconciliation;
    glm::vec3 m_visualError{0.0f};
    std::string m_name;
    std::string m_key;
    float m_clock = 0.0f;
    float m_joinTimer = 0.0f;
    uint32_t m_sequence = 0;
    uint32_t m_lastAcknowledged = 0;
    uint32_t m_corrections = 0;
    uint8_t m_heldItem = 0;
    float m_heldAim = 0.0f;
    bool m_heldReloading = false;
    float m_heldReloadProgress = 0.0f;
    bool m_heldReloadEmpty = false;
    uint8_t m_heldSide = 0;
    bool m_torchOn = false;
    DroneState m_drone;
    uint32_t m_renderTick = 0;
    uint32_t m_lastSnapshotTick = 0;
    uint16_t m_pingMs = 0;
    uint8_t m_playerId = 0;
    bool m_snapshotArrived = false;
    bool m_hasWorldState = false;
    bool m_hostLost = false;
    JoinRejection m_rejection = JoinRejection::None;
    bool m_welcomed = false;
};

} // namespace pred
