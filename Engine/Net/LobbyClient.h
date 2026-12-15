#pragma once

#include "Engine/Net/Http.h"
#include "Engine/Net/LobbyProtocol.h"

#include <cstdint>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace pred
{
class Transport;

// This machine's half of a lobby
class LobbyClient
{
public:
    enum class Role : uint8_t
    {
        None,
        Host,
        Guest
    };

    enum class State : uint8_t
    {
        Idle,
        Resolving,
        Contacting, // asked the lobby server
        Open,       // host: the lobby is open with a code
        Punching,
        Reached,    // guest: the host answered
        Failed      // Message() says why, in words for a player
    };

    // Asks the lobby server something
    using Requester =
        std::function<std::future<HttpResult>(const std::string& method, const std::string& url, const std::string& body)>;

    struct Settings
    {
        std::string server;
        // Free public STUN servers
        std::vector<std::string> stunServers{"stun.cloudflare.com:3478", "stun.l.google.com:19302"};
        uint16_t version = 0;          // the game's protocol version
        float answerSeconds = 8.0f;    // how long to wait for the lobby server
        float punchSeconds = 12.0f;    // how long to try to reach the other player
        Requester request;             // empty: real web requests
    };

    LobbyClient() = default;
    ~LobbyClient();
    LobbyClient(const LobbyClient&) = delete;
    LobbyClient& operator=(const LobbyClient&) = delete;

    // Opens a lobby for the game listening on `gamePort` of the transport that will be polled
    bool Host(const Settings& settings, const std::string& name, uint8_t maxPlayers, uint16_t gamePort);
    // Asks to join a code, from a transport whose socket is on `localPort`
    bool Join(const Settings& settings, uint32_t code, uint16_t localPort);
    void Close();

    // Reads what arrived on the transport's side door, and sends whatever is due
    void Poll(float dt, Transport* transport);

    // Host: what to tell the server about the game, as it changes
    void SetStatus(uint8_t players, bool started, const std::string& name);
    // Host: one more address a guest might reach this machine at
    void AddCandidate(const LobbyEndpoint& candidate);

    Role GetRole() const { return m_role; }
    State Status() const { return m_state; }
    bool Active() const { return m_role != Role::None; }
    uint32_t Code() const { return m_code; }
    std::string CodeText() const { return m_code != 0 ? DecodeLobbyCode(m_code) : std::string(); }
    const std::string& Message() const { return m_message; }
    // How the STUN servers see this machine's game socket
    const LobbyEndpoint& SeenAs() const { return m_seenAs; }
    // Whether this router gives a different outside port to every destination
    bool StrictRouter() const { return m_strictRouter; }
    // Guest: where the host answered from, once State is Reached
    const LobbyEndpoint& Reached() const { return m_reached; }
    // Guest: what the host's lobby is called
    const std::string& LobbyName() const { return m_lobbyName; }
    // Host: guests the server has introduced in the last few seconds and not yet reached
    int Arriving() const;

private:
    struct Punch
    {
        uint32_t token = 0;
        std::vector<LobbyEndpoint> candidates;
        float remaining = 0.0f;
        float sendTimer = 0.0f;
        bool reached = false;
    };

    // One STUN server being asked
    struct StunQuery
    {
        std::string host;
        uint16_t port = 0;
        std::future<uint32_t> resolving;
        LobbyEndpoint server;
        StunTransaction transaction{};
        float sendTimer = 0.0f;
        bool answered = false;
        LobbyEndpoint mapped;
    };

    bool Begin(Role role, const Settings& settings);
    void StartDiscovery();
    void UpdateDiscovery(float dt, Transport* transport);
    void Ask(const std::string& method, const std::string& path, const std::string& body);
    void HandleAnswer(const HttpResult& answer);
    void HandlePeer(Transport* transport, const LobbyPacket& packet, const LobbyEndpoint& from);
    void SendTo(Transport* transport, const LobbyEndpoint& to, const LobbyPacket& packet);
    void Fail(const std::string& message);
    // Everything this machine might be reached at, as the lobby server wants it
    std::vector<std::string> Candidates(uint16_t port) const;
    std::string HostBody() const;

    Role m_role = Role::None;
    State m_state = State::Idle;
    Settings m_settings;

    // The STUN questions, and how long they have been going
    std::vector<StunQuery> m_stun;
    float m_stunElapsed = 0.0f;
    bool m_discovering = false;
    LobbyEndpoint m_seenAs;
    bool m_strictRouter = false;

    std::future<HttpResult> m_pending;
    std::string m_pendingWhat;
    float m_elapsed = 0.0f;   // since the server last answered
    float m_sendTimer = 0.0f; // until the next request is due
    int m_failures = 0;       // requests in a row with no answer
    std::string m_message;

    uint32_t m_code = 0;
    std::string m_secret;
    std::string m_name;
    bool m_started = false;
    uint8_t m_players = 1;
    uint8_t m_maxPlayers = 4;
    uint16_t m_gamePort = 0;
    std::vector<LobbyEndpoint> m_extraCandidates;
    std::vector<Punch> m_punches;

    uint32_t m_joinCode = 0;
    uint16_t m_localPort = 0;
    uint32_t m_token = 0;
    float m_probeTimer = 0.0f;
    float m_punchElapsed = 0.0f; // since the host's addresses were first tried
    std::vector<LobbyEndpoint> m_hostCandidates;
    LobbyEndpoint m_reached;
    std::string m_lobbyName;
};

} // namespace pred
