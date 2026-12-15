#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// Finding each other over the internet, and then talking directly

inline constexpr char kLobbyCodeAlphabet[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
inline constexpr int kLobbyCodeLength = 6;

// Text to a code and back
bool EncodeLobbyCode(const std::string& text, uint32_t& out);
std::string DecodeLobbyCode(uint32_t value);

// An IPv4 address and a port, in host byte order
struct LobbyEndpoint
{
    uint32_t address = 0;
    uint16_t port = 0;

    bool Valid() const { return address != 0 && port != 0; }
    bool operator==(const LobbyEndpoint& other) const
    {
        return address == other.address && port == other.port;
    }
    bool operator!=(const LobbyEndpoint& other) const { return !(*this == other); }
    // "a.b.c.d", without the port
    std::string AddressText() const;
    // "a.b.c.d:port"
    std::string ToString() const;
    // From "a.b.c.d"
    static bool Parse(const std::string& address, uint16_t port, LobbyEndpoint& out);
    // From "a.b.c.d:port"
    static bool ParseWithPort(const std::string& text, LobbyEndpoint& out);
};

inline constexpr size_t kLobbyMaxCandidates = 6;
inline constexpr size_t kLobbyMaxNameLength = 24;

// Why the lobby server said no. Its answers are words in JSON
enum class LobbyRejection : uint8_t
{
    None = 0,
    NoSuchLobby,
    LobbyFull,
    WrongVersion, // that lobby is running a different build
    ServerFull,
    TooFast,
    Malformed
};

const char* Describe(LobbyRejection reason);
LobbyRejection RejectionFromText(const std::string& error);

// Probes: one game to another, straight through the holes

enum class LobbyMessage : uint8_t
{
    Probe = 32, // are you there?
    ProbeReply
};

struct LobbyPacket
{
    LobbyMessage kind = LobbyMessage::Probe;
    uint32_t token = 0;
};

std::vector<uint8_t> EncodeLobby(const LobbyPacket& packet);
bool DecodeLobby(const uint8_t* data, size_t bytes, LobbyPacket& out);
bool IsLobbyDatagram(const uint8_t* data, size_t bytes);

// STUN: what this socket looks like from outside

using StunTransaction = std::array<uint8_t, 12>;

std::vector<uint8_t> EncodeStunRequest(const StunTransaction& transaction);
bool IsStunDatagram(const uint8_t* data, size_t bytes);
// The answer to `transaction`
bool DecodeStunResponse(const uint8_t* data, size_t bytes, const StunTransaction& transaction,
                        LobbyEndpoint& mapped);
// The server's half, for tests
bool DecodeStunRequest(const uint8_t* data, size_t bytes, StunTransaction& transaction);
std::vector<uint8_t> EncodeStunResponse(const StunTransaction& transaction, const LobbyEndpoint& mapped);

} // namespace pred
