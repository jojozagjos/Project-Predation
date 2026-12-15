#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// Finding a game on your own network, with nothing typed and nothing forwarded
inline constexpr uint16_t kLanDiscoveryPort = 27016;
inline constexpr size_t kLanMaxNameLength = 24;
// How long a lobby stays in the list after its last beacon
inline constexpr float kLanForgetSeconds = 4.0f;

// What a host says about itself
struct LanLobby
{
    std::string name;
    // Where to connect
    std::string address;
    uint16_t port = 0;
    uint8_t players = 0;
    uint8_t maxPlayers = 0;
    bool started = false;
    // The game build
    uint16_t protocol = 0;
    // Since the last beacon from this host, for expiry
    float silentFor = 0.0f;
};

// The host half
class LanBeacon
{
public:
    LanBeacon();
    ~LanBeacon();
    LanBeacon(const LanBeacon&) = delete;
    LanBeacon& operator=(const LanBeacon&) = delete;

    // Starts shouting
    bool Start();
    void Stop();
    bool Running() const;

    // What to say
    void Describe(const LanLobby& lobby);
    // Sends if enough time has passed
    void Tick(float dt);

    const std::string& Message() const { return m_message; }
    // Only answering whoever asks, never announcing itself to the whole network
    void SetQuiet(bool quiet) { m_quiet = quiet; }

private:
    struct Impl;
    Impl* m_impl = nullptr;
    std::string m_message;
    bool m_quiet = false;
};

// The browsing half
class LanListener
{
public:
    LanListener();
    ~LanListener();
    LanListener(const LanListener&) = delete;
    LanListener& operator=(const LanListener&) = delete;

    bool Start();
    void Stop();
    bool Running() const;

    // Drains the socket and ages the list
    void Tick(float dt);
    const std::vector<LanLobby>& Lobbies() const { return m_lobbies; }
    const std::string& Message() const { return m_message; }

private:
    struct Impl;
    Impl* m_impl = nullptr;
    std::vector<LanLobby> m_lobbies;
    std::string m_message;
};

// The wire

std::vector<uint8_t> EncodeLanBeacon(const LanLobby& lobby);
// `out.address` is left alone
bool DecodeLanBeacon(const uint8_t* data, size_t bytes, LanLobby& out);
// Folds a heard beacon into a list, replacing an entry from the same address and port
void MergeLanLobby(std::vector<LanLobby>& lobbies, const LanLobby& heard);
void AgeLanLobbies(std::vector<LanLobby>& lobbies, float dt);

// "Is anybody hosting?" A browser asks this once a second as well as listening
std::vector<uint8_t> EncodeLanQuery();
bool IsLanQuery(const uint8_t* data, size_t bytes);

} // namespace pred
