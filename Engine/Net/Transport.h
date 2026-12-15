#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
using PeerId = uint32_t;
inline constexpr PeerId kInvalidPeer = 0;
inline constexpr PeerId kHostPeer = 1;

enum class Channel : uint8_t
{
    Reliable,  // discrete events
    Unreliable // snapshots and inputs
};

struct NetPacket
{
    PeerId peer = kInvalidPeer;
    Channel channel = Channel::Unreliable;
    std::vector<uint8_t> bytes;
};

struct NetConditions
{
    float latencyMs = 0.0f;      // one way, before jitter
    float jitterMs = 0.0f;       // added, uniform, in [0, jitterMs]
    float lossPercent = 0.0f;    // unreliable packets thrown away
    float duplicatePercent = 0.0f;
};

// Counters for the network overlay, and for tests that want to know a packet really was dropped
struct NetStats
{
    uint64_t packetsSent = 0;
    uint64_t packetsReceived = 0;
    uint64_t packetsDropped = 0;
    uint64_t packetsDuplicated = 0;
    uint64_t bytesSent = 0;
    uint64_t bytesReceived = 0;
};

class Transport
{
public:
    virtual ~Transport() = default;

    virtual bool Listen(uint16_t port) = 0;
    virtual bool Connect(const std::string& address, uint16_t port) = 0;
    virtual void Disconnect(PeerId peer) = 0;
    virtual void Send(PeerId peer, Channel channel, const uint8_t* data, size_t bytes) = 0;
    // Delivers everything that has arrived since the last call
    virtual void Poll(float dt, std::vector<NetPacket>& out) = 0;

    virtual void SetConditions(const NetConditions& conditions) = 0;
    virtual const NetConditions& Conditions() const = 0;
    virtual const NetStats& Stats() const = 0;

    // Peers that arrived or left since the last call
    virtual std::vector<PeerId> TakeConnected() = 0;
    virtual std::vector<PeerId> TakeDisconnected() = 0;

    virtual std::string AddressOf(PeerId peer) const = 0;

    virtual std::vector<PeerId> Peers() const = 0;
    virtual bool IsListening() const = 0;

    // The side door
    struct UnframedDatagram
    {
        std::string address; // "a.b.c.d"
        uint16_t port = 0;
        std::vector<uint8_t> bytes;
    };
    // Opens the socket on `port` without listening or connecting
    virtual bool Open(uint16_t port)
    {
        (void)port;
        return false;
    }
    // To a dotted address
    virtual bool SendUnframed(const std::string& address, uint16_t port, const uint8_t* data, size_t bytes)
    {
        (void)address;
        (void)port;
        (void)data;
        (void)bytes;
        return false;
    }
    // Everything that arrived that was not the game's since the last call
    virtual std::vector<UnframedDatagram> TakeUnframed() { return {}; }
    // Which port the socket is on, or 0 when there is none
    virtual uint16_t LocalPort() const { return 0; }
};

// A transport with no network under it
std::unique_ptr<Transport> CreateLoopbackTransport(uint32_t seed = 0x9E3779B9u);

// The real one, over UDP
std::unique_ptr<Transport> CreateUdpTransport(uint32_t seed = 0x9E3779B9u);

// Every address on this machine that another machine on the same network could reach it on
std::vector<std::string> LocalNetworkAddresses();

// Somewhere for datagrams to go that is not a socket of this transport's own
class DatagramCarrier
{
public:
    virtual ~DatagramCarrier() = default;

    virtual size_t Links() const = 0;
    virtual bool Send(size_t link, const uint8_t* data, size_t bytes) = 0;
    // The oldest datagram waiting on any link, and which link it arrived on
    virtual bool Receive(size_t& link, std::vector<uint8_t>& out) = 0;
    // False once that far end has gone or was never reached
    virtual bool Live(size_t link) const = 0;
};

// The same transport, over a carrier
std::unique_ptr<Transport> CreateCarrierTransport(std::shared_ptr<DatagramCarrier> carrier,
                                                  uint32_t seed = 0x9E3779B9u);

} // namespace pred
