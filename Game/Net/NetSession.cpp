#include "Game/Net/NetSession.h"

#include "Engine/Core/Log.h"
#include "Game/Player/PlayerController.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <map>
#include <utility>
#include <cmath>

namespace pred
{
namespace
{
float WrapAngle(float radians)
{
    while (radians > glm::pi<float>())
    {
        radians -= glm::two_pi<float>();
    }
    while (radians < -glm::pi<float>())
    {
        radians += glm::two_pi<float>();
    }
    return radians;
}

// Takes the short way round
float LerpAngle(float from, float to, float t)
{
    return from + WrapAngle(to - from) * t;
}

PlayerSnapshot SnapshotOf(uint8_t id, const PlayerState& state)
{
    PlayerSnapshot snapshot;
    snapshot.playerId = id;
    snapshot.position = state.position;
    snapshot.velocity = state.velocity;
    snapshot.yaw = WrapAngle(state.yaw);
    snapshot.pitch = state.pitch;
    snapshot.stance = state.stance;
    snapshot.leanAmount = state.leanAmount;
    snapshot.stridePhase = state.stridePhase;
    snapshot.mantling = state.mantling;
    snapshot.climbing = state.climbing && state.ladder >= 0 && state.ladder < 256;
    snapshot.ladder = snapshot.climbing ? static_cast<uint8_t>(state.ladder) : 0;
    snapshot.swimming = state.swimming;
    snapshot.mantlePhase = state.mantleDuration > 0.0f
                               ? std::clamp(state.mantleTime / state.mantleDuration, 0.0f, 1.0f)
                               : 0.0f;
    snapshot.mantleEdge = state.mantleEdge;
    snapshot.health = state.health;
    snapshot.grounded = state.grounded;
    snapshot.alive = state.alive;
    return snapshot;
}

void ApplySnapshot(RemotePlayerView& view, const PlayerSnapshot& snapshot)
{
    view.id = snapshot.playerId;
    view.position = snapshot.position;
    view.velocity = snapshot.velocity;
    view.yaw = snapshot.yaw;
    view.pitch = snapshot.pitch;
    view.stance = snapshot.stance;
    view.leanAmount = snapshot.leanAmount;
    view.stridePhase = snapshot.stridePhase;
    view.health = snapshot.health;
    view.grounded = snapshot.grounded;
    view.alive = snapshot.alive;
    view.heldItem = snapshot.heldItem;
    view.torchOn = snapshot.torchOn;
    view.drone = snapshot.drone;
    view.aim = snapshot.aim;
    view.reloading = snapshot.reloading;
    view.reloadProgress = snapshot.reloadProgress;
    view.reloadEmpty = snapshot.reloadEmpty;
    view.side = snapshot.side;
    view.mantling = snapshot.mantling;
    view.climbing = snapshot.climbing;
    view.ladder = snapshot.ladder;
    view.swimming = snapshot.swimming;
    view.mantlePhase = snapshot.mantlePhase;
    view.mantleEdge = snapshot.mantleEdge;
    view.pingMs = snapshot.pingMs;
    view.heldBy = snapshot.heldBy;
}

void SendPacket(Transport& transport, PeerId peer, Channel channel, BitWriter& writer)
{
    const std::vector<uint8_t>& bytes = writer.Finish();
    transport.Send(peer, channel, bytes.data(), bytes.size());
}

} // namespace

const char* SessionModeName(SessionMode mode)
{
    switch (mode)
    {
    case SessionMode::Offline: return "offline";
    case SessionMode::Host: return "host";
    case SessionMode::Client: return "client";
    }
    return "unknown";
}

// The host

struct NetHost::Client
{
    PeerId peer = kInvalidPeer;
    uint8_t playerId = 0;
    std::string name;
    std::string key;
    bool welcomed = false;
    // Inputs the host has been sent but not yet run, oldest first
    std::vector<InputCommand> pending;
    uint32_t lastProcessed = 0;
    // The buffer has to fill before the first input is run
    bool started = false;
    PlayerInput lastInput;
    PlayerController controller;
    // What they are holding
    uint8_t heldItem = 0;
    float aim = 0.0f;
    bool reloading = false;
    float reloadProgress = 0.0f;
    bool reloadEmpty = false;
    uint8_t side = 0;
    bool torchOn = false;
    int starved = 0; // ticks in a row with nothing from them
    DroneState drone;
    uint8_t heldBy = kNotHeld;
    bool riding = false; // in a lift's car, carried (SetPlayerRiding)
    float struggle = 0.0f;
    int jumpPresses = 0;
    // What this client has taken out of the world
    std::map<uint16_t, int> carried;
    // Their round trip, smoothed
    float pingMs = 0.0f;
    bool pingSeen = false;
    uint16_t pingEcho = 0;       // the last tick echoed
    uint16_t pingFrom = 0;       // since when the quickest is kept
    float pingLeast = 1.0e6f;
};

NetHost::NetHost() = default;
NetHost::~NetHost()
{
    Stop();
}

bool NetHost::Start(std::unique_ptr<Transport> transport, const Config& config, PhysicsWorld& physics,
                    const PlayerConfig& playerConfig, const glm::vec3& spawn)
{
    if (transport == nullptr)
    {
        return false;
    }
    if (!transport->Listen(config.port))
    {
        return false;
    }

    m_transport = std::move(transport);
    m_config = config;
    m_physics = &physics;
    m_playerConfig = playerConfig;
    m_spawn = spawn;
    m_snapshotTimer = 0.0f;
    m_starvedTicks = 0;
    m_started = false;
    m_running = true;
    PRED_LOG_INFO(Network, "Hosting on port {} at {} Hz snapshots", config.port, config.snapshotHz);
    return true;
}

void NetHost::Stop()
{
    if (!m_running)
    {
        return;
    }
    for (auto& client : m_clients)
    {
        if (m_transport != nullptr)
        {
            m_transport->Disconnect(client->peer);
        }
        client->controller.Shutdown();
    }
    m_clients.clear();
    m_views.clear();
    m_transport.reset();
    m_running = false;
    PRED_LOG_INFO(Network, "Stopped hosting");
}

size_t NetHost::ConnectedCount() const
{
    return std::count_if(m_clients.begin(), m_clients.end(),
                         [](const std::unique_ptr<Client>& client) { return client->welcomed; });
}

NetHost::Client* NetHost::FindClient(PeerId peer)
{
    const auto found = std::find_if(m_clients.begin(), m_clients.end(),
                                    [&](const std::unique_ptr<Client>& client) { return client->peer == peer; });
    return found == m_clients.end() ? nullptr : found->get();
}

uint8_t NetHost::AllocatePlayerId() const
{
    // Zero is always the host
    for (uint8_t id = 1; id < kMaxPlayers; ++id)
    {
        const bool taken = std::any_of(m_clients.begin(), m_clients.end(),
                                       [&](const std::unique_ptr<Client>& client)
                                       { return client->playerId == id; });
        if (!taken)
        {
            return id;
        }
    }
    return kMaxPlayers;
}

void NetHost::SetWater(const WaterQuery* water)
{
    m_water = water;
    for (const std::unique_ptr<Client>& client : m_clients)
    {
        client->controller.SetWater(water);
    }
}

void NetHost::SetRestful(const RestQuery* restful)
{
    m_restful = restful;
    for (auto& client : m_clients)
    {
        client->controller.SetRestful(restful);
    }
}

void NetHost::SetLadders(const std::vector<Ladder>* ladders)
{
    m_ladders = ladders;
    for (const std::unique_ptr<Client>& client : m_clients)
    {
        client->controller.SetLadders(ladders);
    }
}

void NetHost::SendRejection(PeerId peer, JoinRejection reason)
{
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Rejected);
    RejectedMessage message;
    message.reason = reason;
    WriteRejected(writer, message);
    SendPacket(*m_transport, peer, Channel::Reliable, writer);
}

void NetHost::HandleJoin(PeerId peer, BitReader& reader)
{
    JoinMessage join;
    if (!ReadJoin(reader, join))
    {
        PRED_LOG_WARN(Network, "Malformed join from peer {}", peer);
        return;
    }
    if (join.protocolVersion != kProtocolVersion)
    {
        PRED_LOG_WARN(Network, "Peer {} speaks protocol {}, we speak {}", peer, join.protocolVersion,
                      kProtocolVersion);
        SendRejection(peer, JoinRejection::VersionMismatch);
        return;
    }
    if (FindClient(peer) != nullptr)
    {
        return;
    }

    const uint8_t playerId = AllocatePlayerId();
    if (playerId >= kMaxPlayers)
    {
        SendRejection(peer, JoinRejection::ServerFull);
        return;
    }

    auto client = std::make_unique<Client>();
    client->peer = peer;
    client->playerId = playerId;
    client->name = join.name.empty() ? "operator" : join.name;
    client->key = join.key;
    if (!client->controller.Init(*m_physics, m_playerConfig, m_spawnFor ? m_spawnFor(playerId) : m_spawn))
    {
        PRED_LOG_ERROR(Network, "Could not create a body for peer {}", peer);
        SendRejection(peer, JoinRejection::ServerFull);
        return;
    }
    client->controller.SetWater(m_water);
    client->controller.SetRestful(m_restful);
    client->controller.SetLadders(m_ladders);
    client->welcomed = true;

    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Welcome);
    WelcomeMessage welcome;
    welcome.playerId = playerId;
    welcome.tickRate = m_config.tickHz;
    welcome.snapshotRate = m_config.snapshotHz;
    WriteWelcome(writer, welcome);
    SendPacket(*m_transport, peer, Channel::Reliable, writer);

    PRED_LOG_INFO(Network, "{} joined as player {}", client->name, playerId);
    m_clients.push_back(std::move(client));
    // After the new client is on the list
    BroadcastPeerList();
}

void NetHost::HandlePacket(const NetPacket& packet)
{
    BitReader reader(packet.bytes.data(), packet.bytes.size());
    MessageType type = MessageType::Count;
    if (!ReadMessageHeader(reader, type))
    {
        return;
    }

    switch (type)
    {
    case MessageType::Join:
        HandleJoin(packet.peer, reader);
        break;

    case MessageType::Voice:
    {
        Client* client = FindClient(packet.peer);
        if (client == nullptr || !client->welcomed)
        {
            return;
        }
        VoiceMessage message;
        if (!ReadVoice(reader, message))
        {
            return;
        }
        // Whose voice it is, is the host's to say
        const glm::vec3 from =
            client->drone.active ? client->drone.position : client->controller.State().position;
        ForwardVoice(client->playerId, false, message.radio, message.sequence, message.frame, from);
        // The host's own ears, if it is close enough to hear it
        VoiceHeard heard;
        heard.speaker = client->playerId;
        heard.sequence = message.sequence;
        heard.frame = std::move(message.frame);
        heard.radio = message.radio;
        heard.audible = m_voiceEverywhere || message.radio != 0 || glm::distance(m_localPosition, VoiceFrom(m_localPosition, from)) <= kVoiceRange;
        m_voiceHeard.push_back(std::move(heard));
        return;
    }

    case MessageType::Input:
    {
        Client* client = FindClient(packet.peer);
        if (client == nullptr)
        {
            return; // input before a join is nothing to act on
        }
        InputMessage message;
        if (!ReadInput(reader, message))
        {
            PRED_LOG_WARN(Network, "Malformed input from player {}", client->playerId);
            return;
        }
        for (uint8_t i = 0; i < message.count; ++i)
        {
            const InputCommand& command = message.commands[i];
            if (client->started && command.sequence <= client->lastProcessed)
            {
                continue;
            }
            const bool known = std::any_of(client->pending.begin(), client->pending.end(),
                                           [&](const InputCommand& held)
                                           { return held.sequence == command.sequence; });
            if (!known)
            {
                client->pending.push_back(command);
            }
        }
        // What they are holding rides along with the input
        SetPlayerTorch(client->playerId, message.torchOn);
        SetPlayerDrone(client->playerId, message.drone);
        SetPlayerHeld(client->playerId, message.heldItem, message.aim, message.reloading,
                      message.reloadProgress, message.reloadEmpty, message.side);

        // Their round trip, from the tick they echoed back
        {
            const uint16_t now = static_cast<uint16_t>(m_tick & 0xFFFFu);
            const uint16_t elapsed = static_cast<uint16_t>(now - message.ackTick);
            constexpr uint16_t kMaxTicksBehind = 600; // ten seconds at sixty
            // Only the first echo of a tick: the rest only say how long ago it was
            if (elapsed <= kMaxTicksBehind && message.ackTick != client->pingEcho)
            {
                client->pingEcho = message.ackTick;
                const float hz = std::max<float>(m_config.tickHz, 1.0f);
                const float sample = std::max(static_cast<float>(elapsed), 1.0f) * 1000.0f / hz;
                client->pingLeast = std::min(client->pingLeast, sample);
                // The quickest of each second is the line; the others waited for a slow frame at one end
                if (!client->pingSeen || static_cast<float>(static_cast<uint16_t>(now - client->pingFrom)) >= hz)
                {
                    client->pingMs = client->pingSeen ? glm::mix(client->pingMs, client->pingLeast, 0.6f) : client->pingLeast;
                    client->pingSeen = true;
                    client->pingFrom = now;
                    client->pingLeast = 1.0e6f;
                }
            }
        }

        std::sort(client->pending.begin(), client->pending.end(),
                  [](const InputCommand& a, const InputCommand& b) { return a.sequence < b.sequence; });
        constexpr size_t kMaxPending = 32;
        if (client->pending.size() > kMaxPending)
        {
            client->pending.erase(client->pending.begin(),
                                  client->pending.end() - static_cast<ptrdiff_t>(kMaxPending));
        }
        break;
    }

    case MessageType::Interact:
    {
        const Client* client = FindClient(packet.peer);
        InteractMessage message;
        if (client == nullptr || !ReadInteract(reader, message))
        {
            return;
        }
        // Queued rather than acted on
        InteractRequest request;
        request.player = client->playerId;
        request.kind = message.kind;
        request.index = message.index;
        request.item = message.item;
        m_interactRequests.push_back(request);
        break;
    }

    case MessageType::Shot:
    {
        const Client* client = FindClient(packet.peer);
        ShotMessage message;
        if (client == nullptr || !ReadShot(reader, message))
        {
            return;
        }
        ShotRequest request;
        request.player = client->playerId;
        request.shot = message;
        m_shotRequests.push_back(request);
        break;
    }

    case MessageType::Ready:
    {
        // Now, not when they were let in
        if (const Client* client = FindClient(packet.peer); client != nullptr)
        {
            m_joined.push_back(client->playerId);
        }
        break;
    }

    case MessageType::Drop:
    {
        const Client* client = FindClient(packet.peer);
        DropMessage message;
        if (client == nullptr || !ReadDrop(reader, message))
        {
            return;
        }
        DropRequest request;
        request.player = client->playerId;
        request.drop = message;
        m_dropRequests.push_back(request);
        break;
    }

    case MessageType::ItemUse:
    {
        const Client* client = FindClient(packet.peer);
        ItemUseMessage message;
        if (client == nullptr || !client->welcomed || !ReadItemUse(reader, message))
        {
            return;
        }
        m_itemUses.push_back({client->playerId, message});
        break;
    }

    case MessageType::Loadout:
    {
        const Client* client = FindClient(packet.peer);
        LoadoutMessage message;
        if (client == nullptr || !client->welcomed || !ReadLoadout(reader, message))
        {
            return;
        }
        m_loadouts.push_back({client->playerId, std::move(message)});
        break;
    }

    case MessageType::Document:
    {
        const Client* client = FindClient(packet.peer);
        DocumentPart part;
        if (client != nullptr && client->welcomed && ReadDocumentPart(reader, part) && part.kind == DocumentKind::Kit && part.parts == 1)
        {
            m_kits.push_back({client->playerId, std::string(part.bytes.begin(), part.bytes.end())});
        }
        break;
    }

    case MessageType::Command:
    {
        const Client* client = FindClient(packet.peer);
        std::string line;
        if (client == nullptr || !client->welcomed || !ReadCommand(reader, line))
        {
            return;
        }
        m_commands.push_back({client->playerId, std::move(line)});
        break;
    }

    case MessageType::Request:
    {
        const Client* client = FindClient(packet.peer);
        CampaignRequest request;
        if (client == nullptr || !client->welcomed || !ReadCampaignRequest(reader, request))
        {
            return;
        }
        m_campaignRequests.push_back({client->playerId, std::move(request)});
        break;
    }

    case MessageType::MapView:
    {
        const Client* client = FindClient(packet.peer);
        MapViewMessage view;
        if (client == nullptr || !client->welcomed || !ReadMapView(reader, view))
        {
            return;
        }
        // Whoever sent it moved it, whatever it says
        view.driver = client->playerId;
        m_mapViews.push_back(view);
        break;
    }

    case MessageType::Leave:
        RemoveClient(packet.peer);
        break;

    default:
        break;
    }
}

void NetHost::HealPlayer(uint8_t playerId, float amount)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->controller.Heal(amount);
            return;
        }
    }
}

void NetHost::NoteCarried(uint8_t player, uint16_t item, int count)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == player)
        {
            client->carried[item] += count;
            return;
        }
    }
}

void NetHost::SetCarried(uint8_t player, uint16_t item, int count)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == player)
        {
            if (count > 0)
            {
                client->carried[item] = count;
            }
            else
            {
                client->carried.erase(item);
            }
            return;
        }
    }
}

int NetHost::CarriedCount(uint8_t player, uint16_t item) const
{
    for (const auto& client : m_clients)
    {
        if (client->playerId == player)
        {
            const auto found = client->carried.find(item);
            return found != client->carried.end() ? found->second : 0;
        }
    }
    return 0;
}

bool NetHost::TakeCarried(uint8_t player, uint16_t item, int count)
{
    for (auto& client : m_clients)
    {
        if (client->playerId != player)
        {
            continue;
        }
        const auto found = client->carried.find(item);
        if (found == client->carried.end() || found->second < count)
        {
            PRED_LOG_WARN(Network, "Player {} tried to put down something they never picked up",
                          player);
            return false;
        }
        found->second -= count;
        return true;
    }
    return false;
}

std::vector<NetHost::PlayerPose> NetHost::PosesAt(uint32_t tick) const
{
    if (m_history.empty())
    {
        return {};
    }

    // Clamped before it is trusted
    const uint32_t oldest = m_tick > kMaxRewindTicks ? m_tick - kMaxRewindTicks : 0;
    const uint32_t wanted = std::clamp(tick, oldest, m_tick);

    const HistoryEntry* best = &m_history.front();
    uint32_t bestDistance = std::numeric_limits<uint32_t>::max();
    for (const HistoryEntry& entry : m_history)
    {
        const uint32_t distance = entry.tick > wanted ? entry.tick - wanted : wanted - entry.tick;
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = &entry;
        }
    }
    return best->poses;
}

void NetHost::ApplyDamageTo(uint8_t playerId, float amount, const char* cause)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->controller.ApplyDamage(amount, cause);
            return;
        }
    }
}

void NetHost::SetFitOf(uint8_t playerId, const SuitFit& fit)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->controller.SetFit(fit);
            return;
        }
    }
}

void NetHost::RespawnPlayer(uint8_t playerId, const glm::vec3& position)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->controller.Respawn(position);
            return;
        }
    }
}

float NetHost::StaminaOf(uint8_t playerId) const
{
    for (const auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            return client->controller.State().stamina;
        }
    }
    return 1.0f;
}

float NetHost::HealthOf(uint8_t playerId) const
{
    for (const auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            return client->controller.State().health;
        }
    }
    return 0.0f;
}

std::vector<NetHost::VoiceHeard> NetHost::TakeVoice()
{
    return std::exchange(m_voiceHeard, {});
}

void NetHost::ForwardVoice(uint8_t speaker, bool creature, uint8_t radio, uint16_t sequence, const std::vector<uint8_t>& frame,
                           const glm::vec3& from)
{
    if (frame.empty())
    {
        return;
    }
    VoiceMessage message;
    message.speaker = speaker;
    message.creature = creature;
    message.radio = radio;
    message.sequence = sequence;
    message.frame = frame;

    BitWriter writer(frame.size() + 8);
    WriteMessageHeader(writer, MessageType::Voice);
    WriteVoice(writer, message);
    const std::vector<uint8_t>& bytes = writer.Finish();

    for (const std::unique_ptr<Client>& client : m_clients)
    {
        if (!client->welcomed || (!creature && client->playerId == speaker))
        {
            continue;
        }
        // Only to people who could actually hear it
        const glm::vec3 to = client->drone.active ? client->drone.position : client->controller.State().position;
        if (!m_voiceEverywhere && radio == 0 && glm::distance(to, VoiceFrom(to, from)) > kVoiceRange)
        {
            continue;
        }
        m_transport->Send(client->peer, Channel::Unreliable, bytes.data(), bytes.size());
    }
}

void NetHost::SendVoice(uint16_t sequence, const std::vector<uint8_t>& frame, const glm::vec3& from, uint8_t radio)
{
    // Player zero is the host
    ForwardVoice(0, false, radio, sequence, frame, from);
}

void NetHost::SendCreatureVoice(uint8_t creature, uint16_t sequence, const std::vector<uint8_t>& frame,
                                const glm::vec3& from)
{
    // To everybody in earshot of it
    ForwardVoice(creature, true, 0, sequence, frame, from);
}

void NetHost::BroadcastPeerList()
{
    if (m_transport == nullptr)
    {
        return;
    }
    // Sent whenever the roster changes, and only then
    PeerListMessage list;
    list.started = m_started;
    // The host goes in first, with no address
    {
        PeerEntry& self = list.peers[list.count++];
        self.id = 0;
        self.name = m_config.name;
    }
    for (const auto& client : m_clients)
    {
        if (client->welcomed && list.count < kMaxPlayers)
        {
            PeerEntry& entry = list.peers[list.count++];
            entry.id = client->playerId;
            entry.name = client->name;
        }
    }

    BitWriter writer;
    WriteMessageHeader(writer, MessageType::PeerList);
    WritePeerList(writer, list);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Reliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SetStarted(bool started)
{
    if (m_started == started)
    {
        return;
    }
    m_started = started;
    BroadcastPeerList();
}

void NetHost::Broadcast(const WorldEventMessage& event)
{
    if (m_transport == nullptr)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::WorldEvent);
    WriteWorldEvent(writer, event);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Reliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SendDocument(int playerId, DocumentKind kind, const std::string& text)
{
    if (m_transport == nullptr)
    {
        return;
    }
    const std::vector<DocumentPart> parts = SplitDocument(kind, ++m_documentSerial, text);
    if (parts.empty())
    {
        PRED_LOG_ERROR(Network, "A document of {} bytes is too big to send", text.size());
        return;
    }
    for (const auto& client : m_clients)
    {
        if (!client->welcomed || (playerId >= 0 && client->playerId != playerId))
        {
            continue;
        }
        for (const DocumentPart& part : parts)
        {
            BitWriter writer;
            WriteMessageHeader(writer, MessageType::Document);
            WriteDocumentPart(writer, part);
            const std::vector<uint8_t>& bytes = writer.Finish();
            m_transport->Send(client->peer, Channel::Reliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SendTravel(const TravelMessage& travel)
{
    if (m_transport == nullptr)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Travel);
    WriteTravel(writer, travel);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Unreliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SendMapView(const MapViewMessage& view)
{
    if (m_transport == nullptr)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::MapView);
    WriteMapView(writer, view);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Reliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SendTo(uint8_t playerId, const WorldEventMessage& event)
{
    if (m_transport == nullptr)
    {
        return;
    }
    for (const auto& client : m_clients)
    {
        if (client->welcomed && client->playerId == playerId)
        {
            BitWriter writer;
            WriteMessageHeader(writer, MessageType::WorldEvent);
            WriteWorldEvent(writer, event);
            const std::vector<uint8_t>& bytes = writer.Finish();
            m_transport->Send(client->peer, Channel::Reliable, bytes.data(), bytes.size());
            return;
        }
    }
}

void NetHost::SendCreatureState(const CreatureStateMessage& state)
{
    // Even with none
    if (m_transport == nullptr)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Creatures);
    WriteCreatureState(writer, state);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Unreliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SendLimp(const LimpMessage& limp)
{
    if (m_transport == nullptr || limp.turn.empty())
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Limp);
    WriteLimp(writer, limp);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Unreliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SendWorldState(const WorldStateMessage& state)
{
    if (m_transport == nullptr || state.count == 0)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::WorldState);
    WriteWorldState(writer, state);
    const std::vector<uint8_t>& bytes = writer.Finish();
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            m_transport->Send(client->peer, Channel::Unreliable, bytes.data(), bytes.size());
        }
    }
}

void NetHost::SetPlayerHeld(uint8_t playerId, uint8_t heldItem, float aim, bool reloading,
                            float progress, bool reloadEmpty, uint8_t side)
{
    if (playerId == 0)
    {
        m_localHeldItem = heldItem;
        m_localAim = aim;
        m_localReloading = reloading;
        m_localReloadProgress = progress;
        m_localReloadEmpty = reloadEmpty;
        m_localSide = side;
        return;
    }
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->heldItem = heldItem;
            client->aim = aim;
            client->reloading = reloading;
            client->reloadProgress = progress;
            client->reloadEmpty = reloadEmpty;
            client->side = side;
            return;
        }
    }
}

void NetHost::SetPlayerTorch(uint8_t playerId, bool on)
{
    if (playerId == 0)
    {
        m_localTorch = on;
        return;
    }
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->torchOn = on;
            return;
        }
    }
}

void NetHost::SetPlayerDrone(uint8_t playerId, const DroneState& drone)
{
    if (playerId == 0)
    {
        m_localDrone = drone;
        return;
    }
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->drone = drone;
            return;
        }
    }
}

void NetHost::PinPlayer(uint8_t playerId, bool pinned, const glm::vec3& feet, float yaw)
{
    if (playerId == 0)
    {
        return;
    }
    for (auto& client : m_clients)
    {
        if (client->playerId != playerId)
        {
            continue;
        }
        if (pinned)
        {
            client->controller.Attach(feet, yaw);
        }
        else if (client->controller.IsAttached())
        {
            client->controller.Detach(feet);
        }
        return;
    }
}

void NetHost::SetPlayerRiding(uint8_t playerId, bool riding, const glm::vec3& carried)
{
    for (auto& client : m_clients)
    {
        if (client->playerId != playerId)
        {
            continue;
        }
        client->riding = riding;
        if (riding)
        {
            client->controller.Carry(carried);
        }
        return;
    }
}

void NetHost::SetPlayerGrabbed(uint8_t playerId, uint8_t by, const glm::vec3& feet, float yaw)
{
    if (playerId == 0)
    {
        m_localHeldBy = by;
        return;
    }
    for (auto& client : m_clients)
    {
        if (client->playerId != playerId)
        {
            continue;
        }
        const bool wasHeld = client->heldBy != kNotHeld;
        client->heldBy = by;
        if (by != kNotHeld)
        {
            client->controller.Attach(feet, yaw);
        }
        else if (wasHeld)
        {
            client->controller.Detach(feet);
        }
        return;
    }
}

int NetHost::TakeJumpPresses(uint8_t playerId)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            const int presses = client->jumpPresses;
            client->jumpPresses = 0;
            return presses;
        }
    }
    return 0;
}

void NetHost::SetStruggle(uint8_t playerId, float struggle)
{
    for (auto& client : m_clients)
    {
        if (client->playerId == playerId)
        {
            client->struggle = struggle;
        }
    }
}

std::string NetHost::KeyOf(uint8_t player) const
{
    for (const auto& client : m_clients)
    {
        if (client->playerId == player)
        {
            return client->key;
        }
    }
    return {};
}

void NetHost::RemoveClient(PeerId peer)
{
    const auto found = std::find_if(m_clients.begin(), m_clients.end(),
                                    [&](const std::unique_ptr<Client>& client) { return client->peer == peer; });
    if (found == m_clients.end())
    {
        return;
    }
    PRED_LOG_INFO(Network, "{} left", (*found)->name);

    // What the host handed them goes back to the world, at their feet
    Departure departure;
    departure.player = (*found)->playerId;
    const PlayerState& state = (*found)->controller.State();
    departure.position = state.position;
    departure.yaw = state.yaw;
    departure.pitch = state.pitch;
    departure.health = state.health;
    departure.alive = state.alive;
    departure.name = (*found)->name;
    for (const auto& [item, count] : (*found)->carried)
    {
        if (count > 0)
        {
            departure.carried.emplace_back(item, count);
        }
    }
    m_departed.push_back(std::move(departure));

    (*found)->controller.Shutdown();
    m_clients.erase(found);
    BroadcastPeerList();
}

void NetHost::Tick(uint32_t tick, const PlayerState& localState, float dt)
{
    if (!m_running || m_transport == nullptr)
    {
        return;
    }

    m_transport->Poll(dt, m_incoming);
    for (const NetPacket& packet : m_incoming)
    {
        HandlePacket(packet);
    }
    m_transport->TakeConnected();
    for (const PeerId peer : m_transport->TakeDisconnected())
    {
        RemoveClient(peer);
    }

    for (auto& client : m_clients)
    {
        if (!client->welcomed)
        {
            continue;
        }

        if (!client->started && client->pending.size() > m_config.inputBufferTicks)
        {
            client->started = true;
        }

        if (client->started && !client->pending.empty())
        {
            int steps = 1;
            const size_t target = static_cast<size_t>(m_config.inputBufferTicks) + 1;
            if (client->pending.size() > target)
            {
                steps += std::min<int>(2, static_cast<int>(client->pending.size() - target));
            }
            for (int i = 0; i < steps && !client->pending.empty(); ++i)
            {
                const InputCommand command = client->pending.front();
                client->pending.erase(client->pending.begin());
                client->lastProcessed = command.sequence;
                if (command.input.jump && !client->lastInput.jump)
                {
                    ++client->jumpPresses;
                }
                client->lastInput = command.input;
                client->controller.Step(command.input, dt);
                client->starved = 0;
            }
        }
        else if (client->started)
        {
            // Nothing arrived in time: waited for, as a guessed step here is a step too many there
            constexpr int kWaited = 15;
            if (++client->starved > kWaited)
            {
                // Gone quiet: standing, but still falling
                PlayerInput still;
                still.yaw = client->lastInput.yaw;
                still.pitch = client->lastInput.pitch;
                still.crouchHeld = client->lastInput.crouchHeld;
                still.proneHeld = client->lastInput.proneHeld;
                client->controller.Step(still, dt);
            }
            ++m_starvedTicks;
        }
    }

    // Hosting on your own costs the socket and nothing else
    if (m_clients.empty())
    {
        m_tick = tick;
        m_history.clear();
        m_views.clear();
        m_snapshotTimer = 0.0f;
        return;
    }

    BuildViews(localState);

    m_tick = tick;
    HistoryEntry entry;
    entry.tick = tick;
    m_localPosition = localState.position;
    entry.poses.push_back({0, localState.position, localState.stance, localState.alive});
    for (const auto& client : m_clients)
    {
        if (client->welcomed)
        {
            const PlayerState& state = client->controller.State();
            entry.poses.push_back({client->playerId, state.position, state.stance, state.alive});
        }
    }
    m_history.push_back(std::move(entry));
    if (m_history.size() > kHistoryTicks)
    {
        m_history.erase(m_history.begin());
    }

    const float interval = 1.0f / std::max<float>(m_config.snapshotHz, 1);
    m_snapshotTimer += dt;
    if (m_snapshotTimer >= interval)
    {
        m_snapshotTimer = std::fmod(m_snapshotTimer, interval);
        SendSnapshots(tick, localState);
    }
}

void NetHost::BuildViews(const PlayerState& localState)
{
    (void)localState;
    m_views.clear();
    for (const auto& client : m_clients)
    {
        if (!client->welcomed)
        {
            continue;
        }
        RemotePlayerView view;
        ApplySnapshot(view, SnapshotOf(client->playerId, client->controller.State()));
        view.name = client->name;
        view.heldItem = client->heldItem;
        view.torchOn = client->torchOn;
        view.drone = client->drone;
        view.heldBy = client->heldBy;
        view.aim = client->aim;
        view.reloading = client->reloading;
        view.reloadProgress = client->reloadProgress;
        view.reloadEmpty = client->reloadEmpty;
        view.side = client->side;
        view.pingMs = static_cast<uint16_t>(std::lround(client->pingMs));
        m_views.push_back(std::move(view));
    }
}

void NetHost::SendSnapshots(uint32_t tick, const PlayerState& localState)
{
    SnapshotMessage snapshot;
    snapshot.tick = tick;
    snapshot.players[0] = SnapshotOf(0, localState);
    snapshot.players[0].heldItem = m_localHeldItem;
    snapshot.players[0].aim = m_localAim;
    snapshot.players[0].reloading = m_localReloading;
    snapshot.players[0].reloadProgress = m_localReloadProgress;
    snapshot.players[0].reloadEmpty = m_localReloadEmpty;
    snapshot.players[0].side = m_localSide;
    snapshot.players[0].torchOn = m_localTorch;
    snapshot.players[0].drone = m_localDrone;
    snapshot.players[0].heldBy = m_localHeldBy;
    snapshot.count = 1;
    for (const auto& client : m_clients)
    {
        if (client->welcomed && snapshot.count < kMaxPlayers)
        {
            PlayerSnapshot& entry = snapshot.players[snapshot.count++];
            entry = SnapshotOf(client->playerId, client->controller.State());
            entry.heldItem = client->heldItem;
            entry.aim = client->aim;
            entry.reloading = client->reloading;
            entry.reloadProgress = client->reloadProgress;
            entry.reloadEmpty = client->reloadEmpty;
            entry.side = client->side;
            entry.torchOn = client->torchOn;
            entry.drone = client->drone;
            entry.heldBy = client->heldBy;
            entry.riding = client->riding;
            entry.struggle = client->struggle;
            entry.pingMs = static_cast<uint16_t>(std::lround(client->pingMs));
        }
    }

    // One snapshot per client
    for (const auto& client : m_clients)
    {
        if (!client->welcomed)
        {
            continue;
        }
        snapshot.lastProcessedInput = client->lastProcessed;
        BitWriter writer;
        WriteMessageHeader(writer, MessageType::Snapshot);
        WriteSnapshot(writer, snapshot);
        SendPacket(*m_transport, client->peer, Channel::Unreliable, writer);
    }
}

// The client

NetClient::NetClient() = default;
NetClient::~NetClient()
{
    Disconnect();
}

bool NetClient::Connect(std::unique_ptr<Transport> transport, const std::string& address, uint16_t port,
                        const std::string& name, const Config& config, const std::string& key)
{
    if (transport == nullptr || !transport->Connect(address, port))
    {
        return false;
    }

    m_transport = std::move(transport);
    m_config = config;
    m_name = name;
    m_key = key;
    m_welcomed = false;
    m_rejection = JoinRejection::None;
    m_sequence = 0;
    m_lastAcknowledged = 0;
    m_corrections = 0;
    m_clock = 0.0f;
    m_hostLost = false;
    m_peers.clear();
    m_hostStarted = false;
    m_visualError = glm::vec3(0.0f);
    m_history.Clear();
    m_snapshots.clear();
    m_views.clear();
    m_joinTimer = 0.0f;
    // The last session's creatures are not this one's
    m_creatureState = CreatureStateMessage{};
    m_limps.clear();
    m_limpSequence = {};
    m_creatureStatesReceived = 0;

    // The join is not sent here
    PRED_LOG_INFO(Network, "Joining {}:{} as {}", address, port, name);
    return true;
}

void NetClient::SendJoin()
{
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Join);
    JoinMessage join;
    join.name = m_name;
    join.key = m_key;
    WriteJoin(writer, join);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::Disconnect()
{
    if (m_transport == nullptr)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Leave);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
    m_transport->Disconnect(kHostPeer);
    m_transport.reset();
    m_welcomed = false;
    m_history.Clear();
    m_snapshots.clear();
    m_views.clear();
}

void NetClient::HandlePacket(const NetPacket& packet)
{
    BitReader reader(packet.bytes.data(), packet.bytes.size());
    MessageType type = MessageType::Count;
    if (!ReadMessageHeader(reader, type))
    {
        return;
    }

    switch (type)
    {
    case MessageType::Welcome:
    {
        WelcomeMessage welcome;
        if (!ReadWelcome(reader, welcome))
        {
            return;
        }
        m_playerId = welcome.playerId;
        m_welcomed = true;
        PRED_LOG_INFO(Network, "Joined as player {}", m_playerId);
        break;
    }

    case MessageType::Rejected:
    {
        RejectedMessage rejected;
        if (!ReadRejected(reader, rejected))
        {
            return;
        }
        m_rejection = rejected.reason;
        PRED_LOG_WARN(Network, "Join refused, reason {}", static_cast<int>(rejected.reason));
        break;
    }

    case MessageType::Snapshot:
    {
        SnapshotRecord record;
        record.time = m_clock;
        if (!ReadSnapshot(reader, record.message))
        {
            return;
        }
        // Snapshots can overtake each other on the way here
        if (!m_snapshots.empty() && record.message.tick <= m_snapshots.back().message.tick)
        {
            return;
        }
        m_lastSnapshotTick = record.message.tick;
        // This machine's own row carries the round trip the host measured for it
        for (uint8_t i = 0; i < record.message.count; ++i)
        {
            if (record.message.players[i].playerId == m_playerId)
            {
                m_pingMs = record.message.players[i].pingMs;
                break;
            }
        }
        m_snapshots.push_back(std::move(record));
        m_snapshotArrived = true;
        constexpr size_t kKeep = 16;
        if (m_snapshots.size() > kKeep)
        {
            m_snapshots.erase(m_snapshots.begin());
        }
        break;
    }

    case MessageType::PeerList:
    {
        PeerListMessage list;
        if (ReadPeerList(reader, list))
        {
            m_hostStarted = list.started;
            m_peers.clear();
            for (uint8_t i = 0; i < list.count; ++i)
            {
                m_peers.push_back({list.peers[i].id, list.peers[i].name});
            }
        }
        break;
    }

    case MessageType::WorldEvent:
    {
        WorldEventMessage event;
        if (ReadWorldEvent(reader, event))
        {
            // Queued rather than applied here
            m_worldEvents.push_back(event);
        }
        break;
    }

    case MessageType::Travel:
    {
        TravelMessage travel;
        // An older one overtaken on the way is no use
        if (ReadTravel(reader, travel) && (m_travelsReceived == 0 || travel.clock >= m_travel.clock))
        {
            m_travel = travel;
            ++m_travelsReceived;
        }
        break;
    }

    case MessageType::MapView:
    {
        MapViewMessage view;
        if (ReadMapView(reader, view))
        {
            m_mapViews.push_back(view);
        }
        break;
    }

    case MessageType::Document:
    {
        DocumentPart part;
        if (!ReadDocumentPart(reader, part))
        {
            break;
        }
        DocumentAssembly& assembly = m_documentParts[static_cast<uint8_t>(part.kind)];
        if (part.part == 0)
        {
            assembly = DocumentAssembly{};
            assembly.serial = part.serial;
        }
        else if (part.serial != assembly.serial || part.part != assembly.next)
        {
            break;
        }
        assembly.text.append(part.bytes.begin(), part.bytes.end());
        assembly.next = static_cast<uint8_t>(part.part + 1);
        if (assembly.next == part.parts)
        {
            m_documents.push_back({part.kind, std::move(assembly.text)});
            assembly = DocumentAssembly{};
            assembly.serial = static_cast<uint16_t>(part.serial + 1);
            assembly.next = 0xFF;
        }
        break;
    }

    case MessageType::WorldState:
    {
        WorldStateMessage state;
        if (ReadWorldState(reader, state))
        {
            m_worldState = state;
            m_hasWorldState = true;
        }
        break;
    }

    case MessageType::Creatures:
    {
        CreatureStateMessage state;
        if (!ReadCreatureState(reader, state))
        {
            break;
        }
        // Older than the one already held means it was overtaken on the way
        const auto ahead = static_cast<int16_t>(static_cast<uint16_t>(state.sequence - m_creatureState.sequence));
        if (m_creatureStatesReceived == 0 || ahead > 0)
        {
            m_creatureState = state;
            ++m_creatureStatesReceived;
        }
        break;
    }

    case MessageType::Limp:
    {
        LimpMessage limp;
        if (!ReadLimp(reader, limp))
        {
            break;
        }
        uint16_t& newest = m_limpSequence[static_cast<size_t>(limp.kind)][limp.id];
        if (newest == 0 || static_cast<int16_t>(static_cast<uint16_t>(limp.sequence - newest)) > 0)
        {
            newest = limp.sequence;
            m_limps.push_back(std::move(limp));
        }
        break;
    }

    case MessageType::Voice:
    {
        VoiceMessage message;
        if (!ReadVoice(reader, message) || (!message.creature && message.speaker == m_playerId))
        {
            // Never our own voice back
            break;
        }
        VoiceHeard heard;
        heard.speaker = message.speaker;
        heard.sequence = message.sequence;
        heard.frame = std::move(message.frame);
        heard.creature = message.creature;
        heard.radio = message.radio;
        m_voiceIn.push_back(std::move(heard));
        break;
    }

    default:
        break;
    }
}

void NetClient::SendInteract(uint8_t kind, uint16_t index, uint16_t item)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Interact);
    InteractMessage message;
    message.kind = kind;
    message.index = index;
    message.item = item;
    WriteInteract(writer, message);
    // Reliable: opening a door is a thing that happens once
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendReady()
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Ready);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendVoice(uint16_t sequence, const std::vector<uint8_t>& frame, uint8_t radio)
{
    if (m_transport == nullptr || !Connected() || frame.empty())
    {
        return;
    }
    VoiceMessage message;
    // The speaker is left at zero
    message.radio = radio;
    message.sequence = sequence;
    message.frame = frame;

    BitWriter writer(frame.size() + 8);
    WriteMessageHeader(writer, MessageType::Voice);
    WriteVoice(writer, message);
    SendPacket(*m_transport, kHostPeer, Channel::Unreliable, writer);
}

std::vector<NetClient::VoiceHeard> NetClient::TakeVoice()
{
    return std::exchange(m_voiceIn, {});
}

void NetClient::SendItemUse(const ItemUseMessage& use)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::ItemUse);
    WriteItemUse(writer, use);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendLoadout(const LoadoutMessage& kit)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Loadout);
    WriteLoadout(writer, kit);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendKit(const std::string& text)
{
    if (m_transport == nullptr || !m_welcomed || text.empty() || text.size() > DocumentPart::kMaxBytes)
    {
        return;
    }
    for (const DocumentPart& part : SplitDocument(DocumentKind::Kit, 0, text))
    {
        BitWriter writer;
        WriteMessageHeader(writer, MessageType::Document);
        WriteDocumentPart(writer, part);
        SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
    }
}

void NetClient::SendCommand(const std::string& line)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Command);
    WriteCommand(writer, line);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendMapView(const MapViewMessage& view)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::MapView);
    WriteMapView(writer, view);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendCampaignRequest(const CampaignRequest& request)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Request);
    WriteCampaignRequest(writer, request);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendDrop(const DropMessage& drop)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Drop);
    WriteDrop(writer, drop);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::SendShot(const ShotMessage& shot)
{
    if (m_transport == nullptr || !m_welcomed)
    {
        return;
    }
    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Shot);
    WriteShot(writer, shot);
    SendPacket(*m_transport, kHostPeer, Channel::Reliable, writer);
}

void NetClient::Tick(const PlayerInput& input, PlayerController& local, float dt)
{
    if (m_transport == nullptr)
    {
        return;
    }

    m_snapshotArrived = false;
    m_transport->Poll(dt, m_incoming);
    for (const NetPacket& packet : m_incoming)
    {
        HandlePacket(packet);
    }
    if (!m_transport->TakeDisconnected().empty())
    {
        // Only a host that was actually reached can be lost
        const bool wasInGame = m_welcomed;
        m_welcomed = false;
        m_transport.reset();
        m_hostLost = wasInGame;
        PRED_LOG_WARN(Network, "Lost the connection to the host");
        return;
    }

    if (!m_welcomed)
    {
        // Ask to be let in as soon as there is a connection to ask over
        m_transport->TakeConnected();
        if (!m_transport->Peers().empty())
        {
            m_joinTimer -= dt;
            if (m_joinTimer <= 0.0f)
            {
                SendJoin();
                m_joinTimer = 1.0f;
            }
        }
        return;
    }

    // Settle up with the host before guessing again
    if (m_snapshotArrived && !m_snapshots.empty())
    {
        Reconcile(m_snapshots.back().message, local, dt);
    }

    ++m_sequence;
    const PlayerInput sent = AsSent(input);
    local.Step(sent, dt);
    m_history.Record(m_sequence, sent, local.State());
    SendInput();
}

std::string NetClient::NameOf(uint8_t id) const
{
    for (const KnownPeer& peer : m_peers)
    {
        if (peer.id == id)
        {
            return peer.name;
        }
    }
    // Somebody who has arrived since the last roster went out
    return "player " + std::to_string(static_cast<int>(id) + 1);
}

void NetClient::SetTorch(bool on)
{
    m_torchOn = on;
}

void NetClient::SetDrone(const DroneState& drone)
{
    m_drone = drone;
}

void NetClient::SetHeld(uint8_t heldItem, float aim, bool reloading, float progress, bool reloadEmpty, uint8_t side)
{
    m_heldSide = side;
    m_heldItem = heldItem;
    m_heldAim = aim;
    m_heldReloading = reloading;
    m_heldReloadProgress = progress;
    m_heldReloadEmpty = reloadEmpty;
}

void NetClient::SendInput()
{
    const std::vector<PredictedTick> recent = m_history.After(m_lastAcknowledged);
    if (recent.empty())
    {
        return;
    }

    InputMessage message;
    const size_t count = std::min<size_t>(recent.size(), kInputRedundancy);
    const size_t first = recent.size() - count;
    for (size_t i = 0; i < count; ++i)
    {
        message.commands[i].sequence = recent[first + i].sequence;
        message.commands[i].input = recent[first + i].input;
    }
    message.count = static_cast<uint8_t>(count);
    message.heldItem = m_heldItem;
    message.aim = m_heldAim;
    message.reloading = m_heldReloading;
    message.reloadProgress = m_heldReloadProgress;
    message.reloadEmpty = m_heldReloadEmpty;
    message.side = m_heldSide;
    message.torchOn = m_torchOn;
    message.drone = m_drone;
    message.ackTick = static_cast<uint16_t>(m_lastSnapshotTick & 0xFFFFu);

    BitWriter writer;
    WriteMessageHeader(writer, MessageType::Input);
    WriteInput(writer, message);
    SendPacket(*m_transport, kHostPeer, Channel::Unreliable, writer);
}

void NetClient::Reconcile(const SnapshotMessage& snapshot, PlayerController& local, float dt)
{
    m_lastReconciliation = ReconciliationResult{};

    // Held by a creature
    for (uint8_t i = 0; i < snapshot.count; ++i)
    {
        const PlayerSnapshot& entry = snapshot.players[i];
        if (entry.playerId != m_playerId)
        {
            continue;
        }
        if (entry.heldBy != kNotHeld)
        {
            local.Attach(entry.position, entry.yaw);
            m_heldByHost = true;
            m_heldByCreature = entry.heldBy;
            m_struggleFromHost = entry.struggle;
            m_history.Clear();
            m_lastAcknowledged = std::max(m_lastAcknowledged, snapshot.lastProcessedInput);
            return;
        }
        if (m_heldByHost)
        {
            m_heldByHost = false;
            local.Detach(entry.position);
            m_history.Clear();
            m_lastAcknowledged = std::max(m_lastAcknowledged, snapshot.lastProcessedInput);
            return;
        }
        break;
    }

    // Riding a lift, by this machine's say or the host's
    const bool riddenByHost = std::any_of(snapshot.players.begin(), snapshot.players.begin() + snapshot.count,
                                          [&](const PlayerSnapshot& entry) { return entry.playerId == m_playerId && entry.riding; });
    if (m_riding || riddenByHost)
    {
        m_history.Clear();
        m_lastAcknowledged = std::max(m_lastAcknowledged, snapshot.lastProcessedInput);
        return;
    }

    if (snapshot.lastProcessedInput <= m_lastAcknowledged)
    {
        return; // the host has not run anything new for us
    }

    const PlayerSnapshot* mine = nullptr;
    for (uint8_t i = 0; i < snapshot.count; ++i)
    {
        if (snapshot.players[i].playerId == m_playerId)
        {
            mine = &snapshot.players[i];
            break;
        }
    }
    if (mine == nullptr)
    {
        return;
    }

    const PredictedTick* predicted = m_history.Find(snapshot.lastProcessedInput);
    if (predicted == nullptr)
    {
        PlayerState state = local.State();
        // Where it is already
        const bool moved = glm::length(state.position - mine->position) > m_config.reconciliation.positionTolerance;
        state.position = mine->position;
        state.velocity = mine->velocity;
        state.stance = mine->stance;
        state.health = mine->health;
        local.RestoreState(state);
        m_history.Clear();
        m_lastAcknowledged = snapshot.lastProcessedInput;
        m_lastReconciliation.corrected = moved;
        m_lastReconciliation.snapped = moved;
        m_corrections += moved ? 1 : 0;
        return;
    }

    glm::vec3 apart = mine->position - predicted->state.position;
    if (predicted->state.swimming && std::abs(apart.y) < 0.5f)
    {
        apart.y = 0.0f;
    }
    const float error = glm::length(apart);
    m_lastReconciliation.errorDistance = error;

    if (error > m_config.reconciliation.positionTolerance)
    {
        const glm::vec3 wasAt = local.State().position;

        PlayerState corrected = predicted->state;
        corrected.position = mine->position;
        corrected.velocity = mine->velocity;
        corrected.stance = mine->stance;
        corrected.grounded = mine->grounded;
        corrected.health = mine->health;
        corrected.alive = mine->alive;
        local.RestoreState(corrected);

        // Replay everything the host had not seen when it sent this
        const std::vector<PredictedTick> replay = m_history.After(snapshot.lastProcessedInput);
        local.SetReplaying(true);
        for (const PredictedTick& tick : replay)
        {
            local.Step(tick.input, dt);
            m_history.UpdateState(tick.sequence, local.State());
        }
        local.SetReplaying(false);

        m_lastReconciliation.corrected = true;
        m_lastReconciliation.replayedTicks = static_cast<uint32_t>(replay.size());
        ++m_corrections;

        m_visualError += wasAt - local.State().position;
        if (glm::length(m_visualError) > m_config.reconciliation.snapDistance)
        {
            m_visualError = glm::vec3(0.0f);
            m_lastReconciliation.snapped = true;
        }
    }

    m_lastAcknowledged = snapshot.lastProcessedInput;
    m_history.DropTo(snapshot.lastProcessedInput);
}

void NetClient::UpdateInterpolation(float frameDeltaSeconds)
{
    m_clock += frameDeltaSeconds;

    const float decay = std::exp(-m_config.reconciliation.errorDecayRate * frameDeltaSeconds);
    m_visualError *= decay;
    if (glm::length(m_visualError) < 1e-4f)
    {
        m_visualError = glm::vec3(0.0f);
    }

    if (m_snapshots.empty())
    {
        m_views.clear();
        return;
    }

    const float renderTime = m_clock - m_config.interpolationDelay;

    const SnapshotRecord* older = nullptr;
    const SnapshotRecord* newer = nullptr;
    for (size_t i = 0; i + 1 < m_snapshots.size(); ++i)
    {
        if (m_snapshots[i].time <= renderTime && m_snapshots[i + 1].time >= renderTime)
        {
            older = &m_snapshots[i];
            newer = &m_snapshots[i + 1];
            break;
        }
    }

    m_views.clear();
    if (older == nullptr || newer == nullptr)
    {
        const SnapshotMessage& latest = m_snapshots.back().message;
        m_renderTick = latest.tick;
        for (uint8_t i = 0; i < latest.count; ++i)
        {
            if (latest.players[i].playerId == m_playerId)
            {
                continue;
            }
            RemotePlayerView view;
            ApplySnapshot(view, latest.players[i]);
            view.name = NameOf(view.id);
            m_views.push_back(view);
        }
        return;
    }

    const float span = std::max(newer->time - older->time, 1e-5f);
    const float t = std::clamp((renderTime - older->time) / span, 0.0f, 1.0f);

    // Which host tick is on screen right now
    m_renderTick = static_cast<uint32_t>(
        glm::mix(static_cast<float>(older->message.tick), static_cast<float>(newer->message.tick), t));

    for (uint8_t i = 0; i < newer->message.count; ++i)
    {
        const PlayerSnapshot& to = newer->message.players[i];
        if (to.playerId == m_playerId)
        {
            continue;
        }

        RemotePlayerView view;
        ApplySnapshot(view, to);
        // Names never cross in a snapshot
        view.name = NameOf(view.id);

        for (uint8_t j = 0; j < older->message.count; ++j)
        {
            const PlayerSnapshot& from = older->message.players[j];
            if (from.playerId != to.playerId)
            {
                continue;
            }
            view.position = glm::mix(from.position, to.position, t);
            view.velocity = glm::mix(from.velocity, to.velocity, t);
            view.yaw = LerpAngle(from.yaw, to.yaw, t);
            view.pitch = glm::mix(from.pitch, to.pitch, t);
            view.leanAmount = glm::mix(from.leanAmount, to.leanAmount, t);
            const float phaseDelta = to.stridePhase - from.stridePhase;
            const float shortest = phaseDelta - std::floor(phaseDelta + 0.5f);
            float phase = std::fmod(from.stridePhase + shortest * t, 1.0f);
            view.stridePhase = phase < 0.0f ? phase + 1.0f : phase;
            // Stance is a choice
            view.stance = t < 0.5f ? from.stance : to.stance;
            break;
        }

        m_views.push_back(view);
    }
}

} // namespace pred
