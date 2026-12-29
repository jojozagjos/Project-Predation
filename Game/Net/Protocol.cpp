#include "Game/Net/Protocol.h"

#include "Game/Interaction/Interactable.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

namespace pred
{
namespace
{
// How much precision each field is given
constexpr float kPositionMin = -16384.0f;
constexpr float kPositionMax = 16384.0f;
constexpr int kPositionBits = 25; // about 1 mm across 32 km

constexpr float kVelocityMin = -64.0f;
constexpr float kVelocityMax = 64.0f;
constexpr int kVelocityBits = 12;

constexpr int kYawBits = 13;   // about a twentieth of a degree
constexpr int kPitchBits = 12;
constexpr int kUnitBits = 10;  // for values in [-1, 1]
constexpr int kLeanBits = 8;
constexpr int kPhaseBits = 8;
constexpr int kHealthBits = 8;
constexpr int kSpeedScaleBits = 7;
constexpr int kStanceBits = 2;
constexpr int kSequenceDeltaBits = 6;
constexpr size_t kMaxNameLength = 24;
// The tick a client echoes back so the host can time the round trip
constexpr int kAckTickBits = 12;
// The round trip itself, in four-millisecond steps up to about a second
constexpr int kPingBits = 8;
constexpr uint16_t kPingStepMs = 4;
constexpr uint16_t kMaxPingMs = ((1 << kPingBits) - 1) * kPingStepMs;

void WritePosition(BitWriter& writer, const glm::vec3& value)
{
    writer.WriteQuantised(value.x, kPositionMin, kPositionMax, kPositionBits);
    writer.WriteQuantised(value.y, kPositionMin, kPositionMax, kPositionBits);
    writer.WriteQuantised(value.z, kPositionMin, kPositionMax, kPositionBits);
}

glm::vec3 ReadPosition(BitReader& reader)
{
    const float x = reader.ReadQuantised(kPositionMin, kPositionMax, kPositionBits);
    const float y = reader.ReadQuantised(kPositionMin, kPositionMax, kPositionBits);
    const float z = reader.ReadQuantised(kPositionMin, kPositionMax, kPositionBits);
    return {x, y, z};
}

void WriteVelocity(BitWriter& writer, const glm::vec3& value)
{
    writer.WriteQuantised(value.x, kVelocityMin, kVelocityMax, kVelocityBits);
    writer.WriteQuantised(value.y, kVelocityMin, kVelocityMax, kVelocityBits);
    writer.WriteQuantised(value.z, kVelocityMin, kVelocityMax, kVelocityBits);
}

glm::vec3 ReadVelocity(BitReader& reader)
{
    const float x = reader.ReadQuantised(kVelocityMin, kVelocityMax, kVelocityBits);
    const float y = reader.ReadQuantised(kVelocityMin, kVelocityMax, kVelocityBits);
    const float z = reader.ReadQuantised(kVelocityMin, kVelocityMax, kVelocityBits);
    return {x, y, z};
}

void WriteLookAngles(BitWriter& writer, float yaw, float pitch)
{
    writer.WriteQuantised(yaw, -glm::pi<float>(), glm::pi<float>(), kYawBits);
    writer.WriteQuantised(pitch, -glm::half_pi<float>(), glm::half_pi<float>(), kPitchBits);
}

void ReadLookAngles(BitReader& reader, float& yaw, float& pitch)
{
    yaw = reader.ReadQuantised(-glm::pi<float>(), glm::pi<float>(), kYawBits);
    pitch = reader.ReadQuantised(-glm::half_pi<float>(), glm::half_pi<float>(), kPitchBits);
}

void WritePlayerInput(BitWriter& writer, const PlayerInput& input)
{
    writer.WriteQuantised(input.move.x, -1.0f, 1.0f, kUnitBits);
    writer.WriteQuantised(input.move.y, -1.0f, 1.0f, kUnitBits);
    WriteLookAngles(writer, input.yaw, input.pitch);
    writer.WriteBool(input.jump);
    writer.WriteBool(input.sprint);
    writer.WriteBool(input.walk);
    writer.WriteBool(input.crouchHeld);
    writer.WriteBool(input.proneHeld);
    writer.WriteBool(input.jumpHeld);
    writer.WriteBool(input.crouchDown);
    writer.WriteQuantised(input.lean, -1.0f, 1.0f, 4);
    writer.WriteQuantised(input.speedScale, 0.0f, 2.0f, kSpeedScaleBits);
}

PlayerInput ReadPlayerInput(BitReader& reader)
{
    PlayerInput input;
    input.move.x = reader.ReadQuantised(-1.0f, 1.0f, kUnitBits);
    input.move.y = reader.ReadQuantised(-1.0f, 1.0f, kUnitBits);
    ReadLookAngles(reader, input.yaw, input.pitch);
    input.jump = reader.ReadBool();
    input.sprint = reader.ReadBool();
    input.walk = reader.ReadBool();
    input.crouchHeld = reader.ReadBool();
    input.proneHeld = reader.ReadBool();
    input.jumpHeld = reader.ReadBool();
    input.crouchDown = reader.ReadBool();
    input.lean = reader.ReadQuantised(-1.0f, 1.0f, 4);
    input.speedScale = reader.ReadQuantised(0.0f, 2.0f, kSpeedScaleBits);

    // The move vector is clamped
    const float length = glm::length(input.move);
    if (length > 1.0f)
    {
        input.move /= length;
    }
    return input;
}

void WriteDroneState(BitWriter& writer, const DroneState& drone)
{
    writer.WriteBool(drone.active);
    if (!drone.active)
    {
        return;
    }
    WritePosition(writer, drone.position);
    glm::quat rotation = glm::normalize(drone.rotation);
    if (rotation.w < 0.0f)
    {
        rotation = -rotation;
    }
    writer.WriteQuantised(rotation.x, -1.0f, 1.0f, 12);
    writer.WriteQuantised(rotation.y, -1.0f, 1.0f, 12);
    writer.WriteQuantised(rotation.z, -1.0f, 1.0f, 12);
    writer.WriteQuantised(drone.headYaw, -glm::pi<float>(), glm::pi<float>(), 9);
    writer.WriteQuantised(drone.headPitch, -1.4f, 1.4f, 8);
    writer.WriteQuantised(drone.health, 0.0f, 100.0f, 7);
    writer.WriteQuantised(drone.rebootLeft, 0.0f, 16.0f, 7);
    writer.WriteBool(drone.lightOn);
    writer.WriteBits(drone.form, 3);
    writer.WriteQuantised(drone.deployAt, 0.0f, 7.2f, 7);
    writer.WriteBits(static_cast<uint32_t>(drone.dock + 1), 3);
}

DroneState ReadDroneState(BitReader& reader)
{
    DroneState drone;
    drone.active = reader.ReadBool();
    if (!drone.active)
    {
        return drone;
    }
    drone.position = ReadPosition(reader);
    const float x = reader.ReadQuantised(-1.0f, 1.0f, 12);
    const float y = reader.ReadQuantised(-1.0f, 1.0f, 12);
    const float z = reader.ReadQuantised(-1.0f, 1.0f, 12);
    const float w = std::sqrt(std::max(0.0f, 1.0f - x * x - y * y - z * z));
    drone.rotation = glm::normalize(glm::quat(w, x, y, z));
    drone.headYaw = reader.ReadQuantised(-glm::pi<float>(), glm::pi<float>(), 9);
    drone.headPitch = reader.ReadQuantised(-1.4f, 1.4f, 8);
    drone.health = reader.ReadQuantised(0.0f, 100.0f, 7);
    drone.rebootLeft = reader.ReadQuantised(0.0f, 16.0f, 7);
    drone.lightOn = reader.ReadBool();
    drone.form = static_cast<uint8_t>(std::min(reader.ReadBits(3), 4u));
    drone.deployAt = reader.ReadQuantised(0.0f, 7.2f, 7);
    drone.dock = static_cast<int>(std::min(reader.ReadBits(3), 4u)) - 1;
    return drone;
}

} // namespace

const char* MessageTypeName(MessageType type)
{
    switch (type)
    {
    case MessageType::Join: return "Join";
    case MessageType::Welcome: return "Welcome";
    case MessageType::Rejected: return "Rejected";
    case MessageType::PeerList: return "PeerList";
    case MessageType::Input: return "Input";
    case MessageType::Snapshot: return "Snapshot";
    case MessageType::Leave: return "Leave";
    case MessageType::WorldEvent: return "WorldEvent";
    case MessageType::Interact: return "Interact";
    case MessageType::Shot: return "Shot";
    case MessageType::WorldState: return "WorldState";
    case MessageType::Drop: return "Drop";
    case MessageType::Ready: return "Ready";
    case MessageType::Voice: return "Voice";
    case MessageType::Creatures: return "Creatures";
    case MessageType::Limp: return "Limp";
    case MessageType::Count: break;
    }
    return "Unknown";
}

// Five bits, not four
void WriteMessageHeader(BitWriter& writer, MessageType type)
{
    writer.WriteBits(static_cast<uint32_t>(type), kMessageTypeBits);
}

bool ReadMessageHeader(BitReader& reader, MessageType& outType)
{
    const uint32_t raw = reader.ReadBits(kMessageTypeBits);
    if (reader.Overran() || raw == 0 || raw >= static_cast<uint32_t>(MessageType::Count))
    {
        return false;
    }
    outType = static_cast<MessageType>(raw);
    return true;
}

void WriteJoin(BitWriter& writer, const JoinMessage& message)
{
    writer.WriteBits(message.protocolVersion, 16);
    const size_t length = std::min(message.name.size(), kMaxNameLength);
    writer.WriteBits(static_cast<uint32_t>(length), 5);
    for (size_t i = 0; i < length; ++i)
    {
        writer.WriteByte(static_cast<uint8_t>(message.name[i]));
    }
    const size_t key = std::min(message.key.size(), kMaxNameLength);
    writer.WriteBits(static_cast<uint32_t>(key), 5);
    for (size_t i = 0; i < key; ++i)
    {
        writer.WriteByte(static_cast<uint8_t>(message.key[i]));
    }
}

bool ReadJoin(BitReader& reader, JoinMessage& out)
{
    out.protocolVersion = static_cast<uint16_t>(reader.ReadBits(16));
    const uint32_t length = reader.ReadBits(5);
    if (length > kMaxNameLength)
    {
        return false;
    }
    out.name.clear();
    out.name.reserve(length);
    for (uint32_t i = 0; i < length; ++i)
    {
        const uint8_t byte = reader.ReadByte();
        out.name.push_back(byte >= 32 && byte < 127 ? static_cast<char>(byte) : '?');
    }
    const uint32_t key = reader.ReadBits(5);
    if (reader.Overran() || key > kMaxNameLength)
    {
        return false;
    }
    out.key.clear();
    for (uint32_t i = 0; i < key; ++i)
    {
        const uint8_t byte = reader.ReadByte();
        out.key.push_back(byte > 32 && byte < 127 ? static_cast<char>(byte) : '?');
    }
    return !reader.Overran();
}

void WriteWelcome(BitWriter& writer, const WelcomeMessage& message)
{
    writer.WriteBits(message.playerId, 3);
    writer.WriteUInt(message.tick);
    writer.WriteBits(message.tickRate, 10);
    writer.WriteBits(message.snapshotRate, 10);
}

bool ReadWelcome(BitReader& reader, WelcomeMessage& out)
{
    out.playerId = static_cast<uint8_t>(reader.ReadBits(3));
    out.tick = reader.ReadUInt();
    out.tickRate = static_cast<uint16_t>(reader.ReadBits(10));
    out.snapshotRate = static_cast<uint16_t>(reader.ReadBits(10));
    if (reader.Overran() || out.playerId >= kMaxPlayers || out.tickRate == 0 || out.snapshotRate == 0)
    {
        return false;
    }
    return true;
}

void WriteRejected(BitWriter& writer, const RejectedMessage& message)
{
    writer.WriteBits(static_cast<uint32_t>(message.reason), 3);
    writer.WriteBits(message.serverVersion, 16);
}

bool ReadRejected(BitReader& reader, RejectedMessage& out)
{
    const uint32_t reason = reader.ReadBits(3);
    out.serverVersion = static_cast<uint16_t>(reader.ReadBits(16));
    if (reader.Overran() || reason >= static_cast<uint32_t>(JoinRejection::Count))
    {
        return false;
    }
    out.reason = static_cast<JoinRejection>(reason);
    return true;
}

PlayerInput AsSent(const PlayerInput& input)
{
    BitWriter writer(16);
    WritePlayerInput(writer, input);
    const std::vector<uint8_t>& bytes = writer.Finish();
    BitReader reader(bytes.data(), bytes.size());
    return ReadPlayerInput(reader);
}

void WriteInput(BitWriter& writer, const InputMessage& message)
{
    const uint8_t count = std::clamp<uint8_t>(message.count, 1, kInputRedundancy);
    writer.WriteBits(count, 2);

    // The first sequence in full, the rest as gaps from it
    const uint32_t base = message.commands[0].sequence;
    writer.WriteUInt(base);
    WritePlayerInput(writer, message.commands[0].input);

    for (uint8_t i = 1; i < count; ++i)
    {
        const uint32_t sequence = message.commands[i].sequence;
        const uint32_t delta = sequence - base;
        const bool small = delta < (1u << kSequenceDeltaBits);
        writer.WriteBool(small);
        if (small)
        {
            writer.WriteBits(delta, kSequenceDeltaBits);
        }
        else
        {
            writer.WriteUInt(sequence);
        }
        WritePlayerInput(writer, message.commands[i].input);
    }

    // What is in their hands
    writer.WriteBits(message.heldItem, 6);
    writer.WriteQuantised(message.aim, 0.0f, 1.0f, 5);
    writer.WriteBool(message.reloading);
    if (message.reloading)
    {
        writer.WriteQuantised(message.reloadProgress, 0.0f, 1.0f, 6);
    }
    // Always, for one bit
    writer.WriteBool(message.reloadEmpty);
    writer.WriteBits(std::min<uint32_t>(message.side, 7), 3);
    writer.WriteBool(message.torchOn);
    WriteDroneState(writer, message.drone);
    writer.WriteBits(message.ackTick & 0xFFFu, kAckTickBits);
}

bool ReadInput(BitReader& reader, InputMessage& out)
{
    const uint32_t count = reader.ReadBits(2);
    if (count == 0 || count > kInputRedundancy)
    {
        return false;
    }
    out.count = static_cast<uint8_t>(count);

    const uint32_t base = reader.ReadUInt();
    out.commands[0].sequence = base;
    out.commands[0].input = ReadPlayerInput(reader);

    for (uint32_t i = 1; i < count; ++i)
    {
        const bool small = reader.ReadBool();
        out.commands[i].sequence = small ? base + reader.ReadBits(kSequenceDeltaBits) : reader.ReadUInt();
        out.commands[i].input = ReadPlayerInput(reader);
    }

    out.heldItem = static_cast<uint8_t>(reader.ReadBits(6));
    out.aim = reader.ReadQuantised(0.0f, 1.0f, 5);
    out.reloading = reader.ReadBool();
    out.reloadProgress = out.reloading ? reader.ReadQuantised(0.0f, 1.0f, 6) : 0.0f;
    out.reloadEmpty = reader.ReadBool();
    out.side = static_cast<uint8_t>(reader.ReadBits(3));
    out.torchOn = reader.ReadBool();
    out.drone = ReadDroneState(reader);
    out.ackTick = static_cast<uint16_t>(reader.ReadBits(kAckTickBits));
    return !reader.Overran();
}

void WriteSnapshot(BitWriter& writer, const SnapshotMessage& message)
{
    writer.WriteUInt(message.tick);
    writer.WriteUInt(message.lastProcessedInput);
    const uint8_t count = std::min<uint8_t>(message.count, kMaxPlayers);
    writer.WriteBits(count, 3);

    for (uint8_t i = 0; i < count; ++i)
    {
        const PlayerSnapshot& player = message.players[i];
        writer.WriteBits(player.playerId, 3);
        writer.WriteBool(player.alive);
        WritePosition(writer, player.position);
        WriteVelocity(writer, player.velocity);
        WriteLookAngles(writer, player.yaw, player.pitch);
        writer.WriteBits(static_cast<uint32_t>(player.stance), kStanceBits);
        writer.WriteQuantised(player.leanAmount, -1.0f, 1.0f, kLeanBits);
        writer.WriteQuantised(player.stridePhase, 0.0f, 1.0f, kPhaseBits);
        writer.WriteQuantised(player.health, 0.0f, 100.0f, kHealthBits);
        writer.WriteBool(player.grounded);
        writer.WriteBits(player.heldItem, 6);
        writer.WriteQuantised(player.aim, 0.0f, 1.0f, 5);
        writer.WriteBool(player.reloading);
        if (player.reloading)
        {
            writer.WriteQuantised(player.reloadProgress, 0.0f, 1.0f, 6);
        }
        writer.WriteBool(player.reloadEmpty); // from empty, or empty now
        writer.WriteBits(std::min<uint32_t>(player.side, 7), 3);
        writer.WriteBool(player.torchOn);
        writer.WriteBool(player.swimming);
        if (player.swimming)
        {
            writer.WriteBool(player.jetting);
        }
        writer.WriteBool(player.climbing);
        if (player.climbing)
        {
            writer.WriteBits(player.ladder, 8);
        }
        writer.WriteBool(player.mantling);
        if (player.mantling)
        {
            writer.WriteQuantised(player.mantlePhase, 0.0f, 1.0f, 6);
            WritePosition(writer, player.mantleEdge);
        }
        // Rounded up, so only a round trip not measured yet reads as nothing
        writer.WriteBits((std::min<uint16_t>(player.pingMs, kMaxPingMs) + kPingStepMs - 1) / kPingStepMs, kPingBits);
        writer.WriteBool(player.riding);
        writer.WriteBool(player.heldBy != kNotHeld);
        if (player.heldBy != kNotHeld)
        {
            writer.WriteBits(player.heldBy, 8);
            writer.WriteQuantised(player.struggle, 0.0f, 1.0f, 6);
        }
        WriteDroneState(writer, player.drone);
    }
}

bool ReadSnapshot(BitReader& reader, SnapshotMessage& out)
{
    out.tick = reader.ReadUInt();
    out.lastProcessedInput = reader.ReadUInt();
    const uint32_t count = reader.ReadBits(3);
    if (count > kMaxPlayers)
    {
        return false;
    }
    out.count = static_cast<uint8_t>(count);

    for (uint32_t i = 0; i < count; ++i)
    {
        PlayerSnapshot& player = out.players[i];
        player.playerId = static_cast<uint8_t>(reader.ReadBits(3));
        player.alive = reader.ReadBool();
        player.position = ReadPosition(reader);
        player.velocity = ReadVelocity(reader);
        ReadLookAngles(reader, player.yaw, player.pitch);
        const uint32_t stance = reader.ReadBits(kStanceBits);
        player.leanAmount = reader.ReadQuantised(-1.0f, 1.0f, kLeanBits);
        player.stridePhase = reader.ReadQuantised(0.0f, 1.0f, kPhaseBits);
        player.health = reader.ReadQuantised(0.0f, 100.0f, kHealthBits);
        player.grounded = reader.ReadBool();
        player.heldItem = static_cast<uint8_t>(reader.ReadBits(6));
        player.aim = reader.ReadQuantised(0.0f, 1.0f, 5);
        player.reloading = reader.ReadBool();
        player.reloadProgress = player.reloading ? reader.ReadQuantised(0.0f, 1.0f, 6) : 0.0f;
        player.reloadEmpty = reader.ReadBool();
        player.side = static_cast<uint8_t>(reader.ReadBits(3));
        player.torchOn = reader.ReadBool();
        player.swimming = reader.ReadBool();
        player.jetting = player.swimming && reader.ReadBool();
        player.climbing = reader.ReadBool();
        player.ladder = player.climbing ? static_cast<uint8_t>(reader.ReadBits(8)) : 0;
        player.mantling = reader.ReadBool();
        player.mantlePhase = player.mantling ? reader.ReadQuantised(0.0f, 1.0f, 6) : 0.0f;
        player.mantleEdge = player.mantling ? ReadPosition(reader) : glm::vec3(0.0f);
        player.pingMs = static_cast<uint16_t>(reader.ReadBits(kPingBits) * kPingStepMs);
        player.riding = reader.ReadBool();
        player.heldBy = kNotHeld;
        if (reader.ReadBool())
        {
            player.heldBy = static_cast<uint8_t>(reader.ReadBits(8));
            player.struggle = reader.ReadQuantised(0.0f, 1.0f, 6);
        }
        player.drone = ReadDroneState(reader);

        if (player.playerId >= kMaxPlayers || stance > static_cast<uint32_t>(PlayerStance::Prone))
        {
            return false;
        }
        player.stance = static_cast<PlayerStance>(stance);
    }
    return !reader.Overran();
}

// World events

void WriteWorldEvent(BitWriter& writer, const WorldEventMessage& message)
{
    writer.WriteBits(static_cast<uint32_t>(message.kind), 6); // 6 bits: room for 63 kinds
    writer.WriteBool(message.quiet);
    switch (message.kind)
    {
    case WorldEventKind::DoorMoved:
        writer.WriteBits(message.index, 16);
        writer.WriteBool(message.flag);
        break;

    case WorldEventKind::PickupTaken:
        writer.WriteBits(message.index, 16);
        writer.WriteBits(message.player, 3);
        break;

    case WorldEventKind::PickupSpawned:
        writer.WriteBits(message.index, 16);
        writer.WriteBits(message.item, 8);
        writer.WriteBits(message.other, 6);
        writer.WriteBits(std::min<uint32_t>(message.rounds, kDefaultLoad), 9);
        writer.WriteBits(std::min<uint32_t>(message.reserve, kDefaultLoad), 9);
        writer.WriteBits(std::min<uint32_t>(message.side, 15), 4);
        WritePosition(writer, message.position);
        WriteVelocity(writer, message.direction);
        break;

    case WorldEventKind::LockerUsed:
        writer.WriteBits(message.index, 16);
        writer.WriteBits(message.player, 3);
        writer.WriteBool(message.flag); // getting in, or getting out
        break;

    case WorldEventKind::AmmoTaken:
        writer.WriteBits(message.index, 16);
        writer.WriteBits(message.player, 3);
        writer.WriteBits(std::min<uint32_t>(message.item, 511), 9);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.amount + 0.5f, 0.0f, 63.0f)), 6);
        break;

    case WorldEventKind::ShotFired:
        writer.WriteBits(message.player, 3);
        WritePosition(writer, message.position);
        WritePosition(writer, message.direction); // the far end of the trace
        writer.WriteBool(message.flag);
        writer.WriteBool(message.flag2);
        // One of a shot's other pellets
        writer.WriteBool(message.amount > 0.5f);
        break;

    case WorldEventKind::PlayerDamaged:
        writer.WriteBits(message.player, 3);
        writer.WriteBits(message.other, 3);
        writer.WriteQuantised(message.amount, 0.0f, 100.0f, 8);
        break;

    case WorldEventKind::PlayerDied:
        writer.WriteBits(message.player, 3);
        writer.WriteBits(message.other, 3);
        WriteVelocity(writer, message.direction);
        // How long until they are back, in whole seconds
        writer.WriteBits(std::min<uint32_t>(static_cast<uint32_t>(std::max(message.amount, 0.0f) + 0.5f), 63), 6);
        // Or not coming back at all, this deployment
        writer.WriteBool(message.flag);
        break;

    case WorldEventKind::PlayerRespawned:
        writer.WriteBits(message.player, 3);
        WritePosition(writer, message.position);
        break;

    // Who has the navigation map
    case WorldEventKind::MapHeld:
        writer.WriteBool(message.player != 0xFFu);
        writer.WriteBits(message.player & 0x7u, 3);
        break;

    case WorldEventKind::Rules:
        writer.WriteBits(message.flag ? 1u : 0u, 1);
        writer.WriteBits(std::min<uint32_t>(message.index, 7u), 3);
        writer.WriteQuantised(std::clamp(message.amount, 0.25f, 4.0f), 0.25f, 4.0f, 8);
        writer.WriteBits(message.flag2 ? 1u : 0u, 1);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.direction.x, 1.0f, 60.0f) + 0.5f), 6);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.direction.y, 5.0f, 1000.0f) + 0.5f), 10);
        break;

    case WorldEventKind::Terminal:
        writer.WriteBits(message.index & 0xFu, 4);
        writer.WriteBits(message.other & 0xFu, 4);
        writer.WriteBits(std::min<uint32_t>(message.item, 4095u), 12);
        writer.WriteBits(message.rounds, 16);
        // The stores' search, when there is one
        writer.WriteBool(message.packed[0] != 0);
        for (size_t i = 0; message.packed[0] != 0 && i < 4; ++i)
        {
            writer.WriteBits(message.packed[i], 32);
        }
        break;

    case WorldEventKind::Deposit:
        writer.WriteBits(message.index, 16);
        writer.WriteBits(message.other, 8);
        break;

    case WorldEventKind::Survey:
        writer.WriteBits(std::min<uint32_t>(message.index, 6u), 3);
        for (uint32_t m = 0; m < std::min<uint32_t>(message.index, 6u); ++m)
        {
            writer.WriteBits(message.packed[m] & 0x7FFFFFFu, 27);
        }
        break;

    case WorldEventKind::ItemSpent:
        writer.WriteBits(message.player & 0x7u, 3);
        writer.WriteBits(message.item, 16);
        break;

    case WorldEventKind::PowerCut:
        writer.WriteBits(message.index & 0x3Fu, 6);
        writer.WriteBool(message.flag);
        writer.WriteBool(message.quiet);
        break;

    case WorldEventKind::LockerGave:
        writer.WriteBits(message.item, 10);
        writer.WriteBits(message.other, 6);
        writer.WriteBool(message.flag);
        writer.WriteBits(std::min<uint32_t>(message.rounds, kDefaultLoad), 9);
        writer.WriteBits(std::min<uint32_t>(message.reserve, kDefaultLoad), 9);
        writer.WriteBits(std::min<uint32_t>(message.side, 15), 4);
        break;

    case WorldEventKind::Reached:
        writer.WriteBits(message.player & 0xFu, 4);
        writer.WriteBits(message.item & 0x3u, 2);
        WritePosition(writer, message.position);
        break;

    case WorldEventKind::DeviceHeld:
        writer.WriteBits(message.index & 0x1Fu, 5);
        writer.WriteBits(message.player & 0xFu, 4);
        break;

    case WorldEventKind::GiantSound:
        writer.WriteBits(message.item, 16);
        writer.WriteQuantised(message.amount, 0.0f, 2.0f, 6);
        writer.WriteQuantised(message.direction.x, 0.0f, 2.0f, 8);
        WritePosition(writer, message.position);
        break;

    case WorldEventKind::Seats:
        writer.WriteBits(message.packed[0], 32);
        writer.WriteBits(message.packed[1], 32);
        break;

    case WorldEventKind::Suits:
        for (size_t player = 0; player < kMaxPlayers; ++player)
        {
            writer.WriteBits(static_cast<uint32_t>(message.suits[player]), 32);
            writer.WriteBits(static_cast<uint32_t>(message.suits[player] >> 32), 32);
        }
        break;

    case WorldEventKind::ShuttleDoors:
        writer.WriteBits(message.index & 0x1u, 1);
        writer.WriteBits(message.flag ? 1u : 0u, 1);
        writer.WriteBits(message.flag2 ? 1u : 0u, 1);
        writer.WriteQuantised(std::clamp(message.amount, 0.0f, 4.0f), 0.0f, 4.0f, 8);
        break;

    case WorldEventKind::Lift:
        writer.WriteBits(std::min<uint32_t>(message.index, 15u), 4);
        writer.WriteBits(std::min<uint32_t>(message.item, 15u), 4);
        writer.WriteBits(std::min<uint32_t>(message.other, 15u), 4);
        writer.WriteBool(message.flag);
        writer.WriteBool(message.flag2);
        break;

    case WorldEventKind::ItemUsed:
        writer.WriteBits(message.player, 3);
        writer.WriteBits(message.item, 10);
        writer.WriteBits(message.index, 2);
        writer.WriteBits(message.other, 8);
        writer.WriteQuantised(message.amount, 0.0f, 128.0f, 10);
        break;

    case WorldEventKind::FlareThrown:
        writer.WriteBits(message.player, 3);
        WritePosition(writer, message.position);
        WriteVelocity(writer, message.direction);
        writer.WriteQuantised(message.amount, 0.0f, 128.0f, 10);
        break;

    case WorldEventKind::DoorUnlocked:
        writer.WriteBits(message.index, 16);
        writer.WriteBits(message.player, 3);
        break;

    case WorldEventKind::Sound:
        writer.WriteBits(message.item, 16);
        writer.WriteQuantised(message.amount, 0.0f, 2.0f, 6);
        WritePosition(writer, message.position);
        writer.WriteBits(message.other & 0xFu, 4); // Whose it is, plus one
        break;

    case WorldEventKind::FacilityChanged:
        writer.WriteBits(message.item, 16);
        writer.WriteQuantised(message.amount, -1.0f, 15.0f, 12);
        break;

    case WorldEventKind::CorpseCarried:
    case WorldEventKind::CorpseDropped:
        writer.WriteByte(static_cast<uint8_t>(message.index));
        WritePosition(writer, message.position);
        break;

    case WorldEventKind::CorpseBitten:
        writer.WriteByte(static_cast<uint8_t>(message.index));
        writer.WriteBool(message.flag);
        writer.WriteQuantised(message.amount, 0.0f, 1.0f, 8);
        WritePosition(writer, message.position);
        break;

    case WorldEventKind::EverybodyDown:
        writer.WriteBits(std::min<uint32_t>(static_cast<uint32_t>(std::max(message.amount, 0.0f) + 0.5f), 63), 6);
        break;

    case WorldEventKind::WindowBroken:
        writer.WriteBits(message.index, 12);
        writer.WriteBool(message.quiet);
        WritePosition(writer, message.position);
        WriteVelocity(writer, message.direction);
        break;

    case WorldEventKind::IceCracked:
        WritePosition(writer, message.position);
        [[fallthrough]];
    case WorldEventKind::GasLit:
        writer.WriteBits(message.index, 6);
        writer.WriteBool(message.quiet);
        writer.WriteQuantised(message.amount, 0.0f, 1.0f, 6);
        break;

    case WorldEventKind::IceShot:
        WritePosition(writer, message.position);
        writer.WriteQuantised(message.amount, 0.0f, 8.0f, 8);
        break;

    case WorldEventKind::DroneHit:
        writer.WriteBits(message.player, 3);
        WriteVelocity(writer, message.direction);
        writer.WriteQuantised(message.amount, 0.0f, 100.0f, 8);
        break;

    case WorldEventKind::Mission:
        writer.WriteBits(message.index & 0x7u, 3);
        writer.WriteBool(message.flag);
        writer.WriteBool(message.flag2);
        writer.WriteBool(message.rounds != 0);
        writer.WriteBits(message.other & 0xFu, 4);
        writer.WriteQuantised(message.amount, 0.0f, 1.0f, 10);
        writer.WriteBits(std::min<uint32_t>(message.item, 511), 9);
        // A survey's readings taken, a bit a marker
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.direction.x, 0.0f, 255.0f)), 8);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.direction.y, 0.0f, 255.0f)), 8);
        // What is worked by hand
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.direction.z, 0.0f, 4095.0f)), 12);
        writer.WriteBits(message.reserve & 0x1FFu, 9); // The terminal found, where there was no map
        // A secured terminal's keypad
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.position.x, 0.0f, 9999.0f)), 14);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.position.y, 0.0f, 4.0f)), 3);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.position.z, 0.0f, 65535.0f)), 16);
        // A plant's chain
        writer.WriteBits(message.packed[0] & 0xFFFu, 12);
        writer.WriteBits(message.packed[1] & 0x1FFFFFFFu, 29);
        writer.WriteBits(message.packed[2] & 0x1FFFFFu, 21); // What the crew has seen
        break;

    case WorldEventKind::Cinematic:
        writer.WriteBits(message.item, 16);
        writer.WriteBool(message.flag);
        writer.WriteBool(message.flag2);
        writer.WriteQuantised(message.amount, 0.0f, 600.0f, 16);
        writer.WriteBits(message.index & 0xFu, 4);
        break;

    case WorldEventKind::ShipState:
        writer.WriteBits(message.index & 0x3u, 2);
        writer.WriteBits(message.item, 16);
        writer.WriteBool(message.flag);
        writer.WriteBool(message.flag2);
        if (message.flag2)
        {
            writer.WriteQuantised(message.amount, 0.0f, 1200.0f, 16);
            writer.WriteQuantised(message.direction.x, 0.0f, 1200.0f, 16);
        }
        writer.WriteBits(message.other & 0x3u, 2);
        writer.WriteBits(message.rounds, 16);
        writer.WriteQuantised(message.direction.y, 0.0f, 600.0f, 14);
        writer.WriteBits(static_cast<uint32_t>(std::clamp(message.direction.z, 0.0f, 255.0f)), 8); // The hazard class of the orders, and the launch button
        break;

    case WorldEventKind::Count:
        break;
    }
}

bool ReadWorldEvent(BitReader& reader, WorldEventMessage& out)
{
    const uint32_t kind = reader.ReadBits(6);
    if (kind == 0 || kind >= static_cast<uint32_t>(WorldEventKind::Count))
    {
        return false;
    }
    out.kind = static_cast<WorldEventKind>(kind);
    out.quiet = reader.ReadBool();

    switch (out.kind)
    {
    case WorldEventKind::DoorMoved:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.flag = reader.ReadBool();
        break;

    case WorldEventKind::PickupTaken:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        break;

    case WorldEventKind::PickupSpawned:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.item = reader.ReadByte();
        out.other = static_cast<uint8_t>(reader.ReadBits(6));
        out.rounds = static_cast<uint16_t>(reader.ReadBits(9));
        out.reserve = static_cast<uint16_t>(reader.ReadBits(9));
        out.side = static_cast<uint8_t>(reader.ReadBits(4));
        out.position = ReadPosition(reader);
        out.direction = ReadVelocity(reader);
        break;

    case WorldEventKind::LockerUsed:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.flag = reader.ReadBool();
        break;

    case WorldEventKind::AmmoTaken:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.item = static_cast<uint16_t>(reader.ReadBits(9));
        out.amount = static_cast<float>(reader.ReadBits(6));
        break;

    case WorldEventKind::ShotFired:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.position = ReadPosition(reader);
        out.direction = ReadPosition(reader);
        out.flag = reader.ReadBool();
        out.flag2 = reader.ReadBool();
        out.amount = reader.ReadBool() ? 1.0f : 0.0f;
        break;

    case WorldEventKind::PlayerDamaged:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.other = static_cast<uint8_t>(reader.ReadBits(3));
        out.amount = reader.ReadQuantised(0.0f, 100.0f, 8);
        break;

    case WorldEventKind::PlayerDied:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.other = static_cast<uint8_t>(reader.ReadBits(3));
        out.direction = ReadVelocity(reader);
        out.amount = static_cast<float>(reader.ReadBits(6));
        out.flag = reader.ReadBool();
        break;

    case WorldEventKind::PlayerRespawned:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.position = ReadPosition(reader);
        break;

    case WorldEventKind::ItemUsed:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.item = static_cast<uint16_t>(reader.ReadBits(10));
        out.index = static_cast<uint16_t>(reader.ReadBits(2));
        out.other = static_cast<uint8_t>(reader.ReadBits(8));
        out.amount = reader.ReadQuantised(0.0f, 128.0f, 10);
        break;

    case WorldEventKind::FlareThrown:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.position = ReadPosition(reader);
        out.direction = ReadVelocity(reader);
        out.amount = reader.ReadQuantised(0.0f, 128.0f, 10);
        break;

    case WorldEventKind::DoorUnlocked:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        break;

    case WorldEventKind::Terminal:
        out.index = static_cast<uint16_t>(reader.ReadBits(4));
        out.other = static_cast<uint8_t>(reader.ReadBits(4));
        out.item = static_cast<uint16_t>(reader.ReadBits(12));
        out.rounds = static_cast<uint16_t>(reader.ReadBits(16));
        if (reader.ReadBool())
        {
            for (size_t i = 0; i < 4; ++i)
            {
                out.packed[i] = reader.ReadBits(32);
            }
        }
        break;

    case WorldEventKind::Deposit:
        out.index = static_cast<uint16_t>(reader.ReadBits(16));
        out.other = static_cast<uint8_t>(reader.ReadBits(8));
        break;

    case WorldEventKind::Survey:
        out.index = static_cast<uint16_t>(std::min<uint32_t>(reader.ReadBits(3), 6u));
        for (uint32_t m = 0; m < out.index; ++m)
        {
            out.packed[m] = reader.ReadBits(27);
        }
        break;

    case WorldEventKind::ItemSpent:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.item = static_cast<uint16_t>(reader.ReadBits(16));
        break;

    case WorldEventKind::PowerCut:
        out.index = static_cast<uint16_t>(reader.ReadBits(6));
        out.flag = reader.ReadBool();
        out.quiet = reader.ReadBool();
        break;

    case WorldEventKind::LockerGave:
        out.item = static_cast<uint16_t>(reader.ReadBits(10));
        out.other = static_cast<uint8_t>(reader.ReadBits(6));
        out.flag = reader.ReadBool();
        out.rounds = static_cast<uint16_t>(reader.ReadBits(9));
        out.reserve = static_cast<uint16_t>(reader.ReadBits(9));
        out.side = static_cast<uint8_t>(reader.ReadBits(4));
        break;

    case WorldEventKind::Reached:
        out.player = static_cast<uint8_t>(reader.ReadBits(4));
        out.item = static_cast<uint16_t>(reader.ReadBits(2));
        out.position = ReadPosition(reader);
        break;

    case WorldEventKind::DeviceHeld:
        out.index = static_cast<uint16_t>(reader.ReadBits(5));
        out.player = static_cast<uint8_t>(reader.ReadBits(4));
        break;

    case WorldEventKind::GiantSound:
        out.item = static_cast<uint16_t>(reader.ReadBits(16));
        out.amount = reader.ReadQuantised(0.0f, 2.0f, 6);
        out.direction.x = reader.ReadQuantised(0.0f, 2.0f, 8);
        out.position = ReadPosition(reader);
        break;

    case WorldEventKind::Seats:
        out.packed[0] = reader.ReadBits(32);
        out.packed[1] = reader.ReadBits(32);
        break;

    case WorldEventKind::Suits:
        for (size_t player = 0; player < kMaxPlayers; ++player)
        {
            out.suits[player] = reader.ReadBits(32);
            out.suits[player] |= static_cast<uint64_t>(reader.ReadBits(32)) << 32;
        }
        break;

    case WorldEventKind::ShuttleDoors:
        out.index = static_cast<uint16_t>(reader.ReadBits(1));
        out.flag = reader.ReadBits(1) != 0;
        out.flag2 = reader.ReadBits(1) != 0;
        out.amount = reader.ReadQuantised(0.0f, 4.0f, 8);
        break;

    case WorldEventKind::Lift:
        out.index = static_cast<uint16_t>(reader.ReadBits(4));
        out.item = static_cast<uint16_t>(reader.ReadBits(4));
        out.other = static_cast<uint8_t>(reader.ReadBits(4));
        out.flag = reader.ReadBool();
        out.flag2 = reader.ReadBool();
        break;

    case WorldEventKind::MapHeld:
    {
        const bool held = reader.ReadBool();
        const uint8_t who = static_cast<uint8_t>(reader.ReadBits(3));
        out.player = held ? who : 0xFFu;
        break;
    }

    case WorldEventKind::Rules:
        out.flag = reader.ReadBits(1) != 0;
        out.index = static_cast<uint16_t>(reader.ReadBits(3));
        out.amount = reader.ReadQuantised(0.25f, 4.0f, 8);
        out.flag2 = reader.ReadBits(1) != 0;
        out.direction.x = static_cast<float>(reader.ReadBits(6));
        out.direction.y = static_cast<float>(reader.ReadBits(10));
        break;

    case WorldEventKind::Sound:
        out.item = static_cast<uint16_t>(reader.ReadBits(16));
        out.amount = reader.ReadQuantised(0.0f, 2.0f, 6);
        out.position = ReadPosition(reader);
        out.other = static_cast<uint8_t>(reader.ReadBits(4));
        break;

    case WorldEventKind::FacilityChanged:
        out.item = static_cast<uint16_t>(reader.ReadBits(16));
        out.amount = reader.ReadQuantised(-1.0f, 15.0f, 12);
        break;

    case WorldEventKind::CorpseCarried:
    case WorldEventKind::CorpseDropped:
        out.index = reader.ReadByte();
        out.position = ReadPosition(reader);
        break;

    case WorldEventKind::CorpseBitten:
        out.index = reader.ReadByte();
        out.flag = reader.ReadBool();
        out.amount = reader.ReadQuantised(0.0f, 1.0f, 8);
        out.position = ReadPosition(reader);
        break;

    case WorldEventKind::EverybodyDown:
        out.amount = static_cast<float>(reader.ReadBits(6));
        break;

    case WorldEventKind::WindowBroken:
        out.index = static_cast<uint16_t>(reader.ReadBits(12));
        out.quiet = reader.ReadBool();
        out.position = ReadPosition(reader);
        out.direction = ReadVelocity(reader);
        break;

    case WorldEventKind::IceCracked:
        out.position = ReadPosition(reader);
        [[fallthrough]];
    case WorldEventKind::GasLit:
        out.index = static_cast<uint16_t>(reader.ReadBits(6));
        out.quiet = reader.ReadBool();
        out.amount = reader.ReadQuantised(0.0f, 1.0f, 6);
        break;

    case WorldEventKind::IceShot:
        out.position = ReadPosition(reader);
        out.amount = reader.ReadQuantised(0.0f, 8.0f, 8);
        break;

    case WorldEventKind::DroneHit:
        out.player = static_cast<uint8_t>(reader.ReadBits(3));
        out.direction = ReadVelocity(reader);
        out.amount = reader.ReadQuantised(0.0f, 100.0f, 8);
        break;

    case WorldEventKind::Mission:
        out.index = static_cast<uint16_t>(reader.ReadBits(3));
        out.flag = reader.ReadBool();
        out.flag2 = reader.ReadBool();
        out.rounds = reader.ReadBool() ? 1 : 0;
        out.other = static_cast<uint8_t>(reader.ReadBits(4));
        out.amount = reader.ReadQuantised(0.0f, 1.0f, 10);
        out.item = static_cast<uint16_t>(reader.ReadBits(9));
        out.direction.x = static_cast<float>(reader.ReadBits(8));
        out.direction.y = static_cast<float>(reader.ReadBits(8));
        out.direction.z = static_cast<float>(reader.ReadBits(12));
        out.reserve = static_cast<uint16_t>(reader.ReadBits(9));
        out.position.x = static_cast<float>(reader.ReadBits(14));
        out.position.y = static_cast<float>(reader.ReadBits(3));
        out.position.z = static_cast<float>(reader.ReadBits(16));
        out.packed[0] = reader.ReadBits(12);
        out.packed[1] = reader.ReadBits(29);
        out.packed[2] = reader.ReadBits(21);
        break;

    case WorldEventKind::Cinematic:
        out.item = static_cast<uint16_t>(reader.ReadBits(16));
        out.flag = reader.ReadBool();
        out.flag2 = reader.ReadBool();
        out.amount = reader.ReadQuantised(0.0f, 600.0f, 16);
        out.index = static_cast<uint16_t>(reader.ReadBits(4));
        break;

    case WorldEventKind::ShipState:
        out.index = static_cast<uint16_t>(reader.ReadBits(2));
        out.item = static_cast<uint16_t>(reader.ReadBits(16));
        out.flag = reader.ReadBool();
        out.flag2 = reader.ReadBool();
        if (out.flag2)
        {
            out.amount = reader.ReadQuantised(0.0f, 1200.0f, 16);
            out.direction.x = reader.ReadQuantised(0.0f, 1200.0f, 16);
        }
        out.other = static_cast<uint8_t>(reader.ReadBits(2));
        out.rounds = static_cast<uint16_t>(reader.ReadBits(16));
        out.direction.y = reader.ReadQuantised(0.0f, 600.0f, 14);
        out.direction.z = static_cast<float>(reader.ReadBits(8));
        break;

    case WorldEventKind::Count:
        return false;
    }

    // Nobody -- 0xFF
    return !reader.Overran() && (out.player < kMaxPlayers || (out.kind == WorldEventKind::MapHeld && out.player == 0xFFu));
}

void WriteItemUse(BitWriter& writer, const ItemUseMessage& message)
{
    writer.WriteBits(message.phase, 2);
    writer.WriteBits(message.item, 10);
    writer.WriteByte(message.target);
    writer.WriteBits(message.door, 16);
    if (message.phase == ItemUseMessage::Throw)
    {
        WritePosition(writer, message.position);
        WriteVelocity(writer, message.velocity);
    }
}

bool ReadItemUse(BitReader& reader, ItemUseMessage& out)
{
    out.phase = static_cast<uint8_t>(reader.ReadBits(2));
    out.item = static_cast<uint16_t>(reader.ReadBits(10));
    out.target = reader.ReadByte();
    out.door = static_cast<uint16_t>(reader.ReadBits(16));
    if (out.phase == ItemUseMessage::Throw)
    {
        out.position = ReadPosition(reader);
        out.velocity = ReadVelocity(reader);
    }
    return !reader.Overran() && (out.target == 0xFF || out.target < kMaxPlayers);
}

static_assert(static_cast<int>(InteractionKind::Loadout) < 32, "an interaction kind is sent in five bits");
static_assert(static_cast<int>(WorldEventKind::Count) <= 64, "a world event kind is sent in six bits");

void WriteLocker(BitWriter& writer, const LockerMessage& message)
{
    writer.WriteBits(message.item, 10);
    writer.WriteBits(std::min<uint32_t>(message.count, 63), 6);
    writer.WriteBool(message.back);
    if (message.back)
    {
        writer.WriteBits(std::min<uint32_t>(message.rounds, kDefaultLoad), 9);
        writer.WriteBits(std::min<uint32_t>(message.reserve, kDefaultLoad), 9);
        writer.WriteBits(std::min<uint32_t>(message.side, 15), 4);
    }
}

void WriteCommand(BitWriter& writer, const std::string& line)
{
    const size_t length = std::min(line.size(), kMaxCommandLength);
    writer.WriteBits(static_cast<uint32_t>(length), 8);
    for (size_t i = 0; i < length; ++i)
    {
        writer.WriteByte(static_cast<uint8_t>(line[i]));
    }
}

bool ReadCommand(BitReader& reader, std::string& out)
{
    const uint32_t length = reader.ReadBits(8);
    if (length > kMaxCommandLength)
    {
        return false;
    }
    out.clear();
    for (uint32_t i = 0; i < length; ++i)
    {
        const uint8_t byte = reader.ReadByte();
        out.push_back(byte >= 32 && byte < 127 ? static_cast<char>(byte) : ' ');
    }
    return !reader.Overran();
}

void WriteDocumentPart(BitWriter& writer, const DocumentPart& message)
{
    writer.WriteBits(static_cast<uint32_t>(message.kind), 4);
    writer.WriteBits(message.serial, 16);
    writer.WriteBits(message.part, 8);
    writer.WriteBits(message.parts, 8);
    const size_t length = std::min(message.bytes.size(), DocumentPart::kMaxBytes);
    writer.WriteBits(static_cast<uint32_t>(length), 10);
    for (size_t i = 0; i < length; ++i)
    {
        writer.WriteByte(message.bytes[i]);
    }
}

bool ReadDocumentPart(BitReader& reader, DocumentPart& out)
{
    out.kind = static_cast<DocumentKind>(reader.ReadBits(4));
    out.serial = static_cast<uint16_t>(reader.ReadBits(16));
    out.part = static_cast<uint8_t>(reader.ReadBits(8));
    out.parts = static_cast<uint8_t>(reader.ReadBits(8));
    const uint32_t length = reader.ReadBits(10);
    if (length > DocumentPart::kMaxBytes || out.parts == 0 || out.part >= out.parts)
    {
        return false;
    }
    out.bytes.resize(length);
    for (uint32_t i = 0; i < length; ++i)
    {
        out.bytes[i] = reader.ReadByte();
    }
    return !reader.Overran();
}

std::vector<DocumentPart> SplitDocument(DocumentKind kind, uint16_t serial, const std::string& text)
{
    const size_t parts = std::max<size_t>((text.size() + DocumentPart::kMaxBytes - 1) / DocumentPart::kMaxBytes, 1);
    std::vector<DocumentPart> out;
    if (parts > 255)
    {
        return out;
    }
    for (size_t i = 0; i < parts; ++i)
    {
        DocumentPart part;
        part.kind = kind;
        part.serial = serial;
        part.part = static_cast<uint8_t>(i);
        part.parts = static_cast<uint8_t>(parts);
        const size_t from = i * DocumentPart::kMaxBytes;
        const size_t to = std::min(from + DocumentPart::kMaxBytes, text.size());
        part.bytes.assign(text.begin() + static_cast<std::ptrdiff_t>(from), text.begin() + static_cast<std::ptrdiff_t>(to));
        out.push_back(std::move(part));
    }
    return out;
}

void WriteCampaignRequest(BitWriter& writer, const CampaignRequest& message)
{
    writer.WriteBits(message.action, 8);
    writer.WriteBits(static_cast<uint32_t>(message.a), 32);
    writer.WriteBits(static_cast<uint32_t>(message.b), 32);
    const size_t length = std::min(message.text.size(), CampaignRequest::kMaxText);
    writer.WriteBits(static_cast<uint32_t>(length), 7);
    for (size_t i = 0; i < length; ++i)
    {
        writer.WriteByte(static_cast<uint8_t>(message.text[i]));
    }
}

bool ReadCampaignRequest(BitReader& reader, CampaignRequest& out)
{
    out.action = static_cast<uint8_t>(reader.ReadBits(8));
    out.a = static_cast<int32_t>(reader.ReadBits(32));
    out.b = static_cast<int32_t>(reader.ReadBits(32));
    const uint32_t length = reader.ReadBits(7);
    if (length > CampaignRequest::kMaxText)
    {
        return false;
    }
    out.text.clear();
    for (uint32_t i = 0; i < length; ++i)
    {
        const uint8_t byte = reader.ReadByte();
        out.text.push_back(byte >= 32 && byte < 127 ? static_cast<char>(byte) : ' ');
    }
    return !reader.Overran();
}

void WriteMapView(BitWriter& writer, const MapViewMessage& message)
{
    writer.WriteBits(message.driver, 8);
    writer.WriteBits(message.serial, 16);
    writer.WriteBits(message.level, 2);
    writer.WriteUInt(static_cast<uint32_t>(message.system & 0xFFFFFFFFu));
    writer.WriteUInt(static_cast<uint32_t>(message.system >> 32));
    writer.WriteSignedBits(message.selected, 8);
    writer.WriteSignedBits(message.region, 8);
    writer.WriteBool(message.hasPickedSystem);
    writer.WriteUInt(static_cast<uint32_t>(message.pickedSystem & 0xFFFFFFFFu));
    writer.WriteUInt(static_cast<uint32_t>(message.pickedSystem >> 32));
    for (int i = 0; i < 3; ++i)
    {
        writer.WriteFloat(message.focus[i]);
    }
    writer.WriteFloat(message.distance);
    writer.WriteFloat(message.yaw);
    writer.WriteFloat(message.pitch);
}

bool ReadMapView(BitReader& reader, MapViewMessage& out)
{
    out.driver = static_cast<uint8_t>(reader.ReadBits(8));
    out.serial = static_cast<uint16_t>(reader.ReadBits(16));
    out.level = static_cast<uint8_t>(reader.ReadBits(2));
    const uint64_t systemLow = reader.ReadUInt();
    const uint64_t systemHigh = reader.ReadUInt();
    out.system = systemLow | (systemHigh << 32);
    out.selected = static_cast<int8_t>(reader.ReadSignedBits(8));
    out.region = static_cast<int8_t>(reader.ReadSignedBits(8));
    out.hasPickedSystem = reader.ReadBool();
    const uint64_t pickedLow = reader.ReadUInt();
    const uint64_t pickedHigh = reader.ReadUInt();
    out.pickedSystem = pickedLow | (pickedHigh << 32);
    for (int i = 0; i < 3; ++i)
    {
        out.focus[i] = reader.ReadFloat();
    }
    out.distance = reader.ReadFloat();
    out.yaw = reader.ReadFloat();
    out.pitch = reader.ReadFloat();
    if (out.level > 2 || !std::isfinite(out.focus.x) || !std::isfinite(out.focus.y) || !std::isfinite(out.focus.z) || !std::isfinite(out.distance) ||
        !std::isfinite(out.yaw) || !std::isfinite(out.pitch) || out.distance <= 0.0f)
    {
        return false;
    }
    return !reader.Overran();
}

namespace
{
void WriteDouble(BitWriter& writer, double value)
{
    uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    writer.WriteUInt(static_cast<uint32_t>(bits & 0xFFFFFFFFu));
    writer.WriteUInt(static_cast<uint32_t>(bits >> 32));
}

double ReadDouble(BitReader& reader)
{
    const uint64_t low = reader.ReadUInt();
    const uint64_t high = reader.ReadUInt();
    const uint64_t bits = low | (high << 32);
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(bits));
    return value;
}

bool Finite(const glm::vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

void WriteTravel(BitWriter& writer, const TravelMessage& message)
{
    WriteDouble(writer, message.clock);
    writer.WriteUInt(static_cast<uint32_t>(message.system & 0xFFFFFFFFu));
    writer.WriteUInt(static_cast<uint32_t>(message.system >> 32));
    writer.WriteBool(message.underway);
    writer.WriteBool(message.landed);
    writer.WriteBits(message.pad, 6);
    writer.WriteSignedBits(message.target, 8);
    writer.WriteSignedBits(message.body, 8);
    writer.WriteSignedBits(message.region, 8);
    for (int i = 0; i < 3; ++i)
    {
        WriteDouble(writer, message.position[i]);
    }
    for (int i = 0; i < 3; ++i)
    {
        writer.WriteFloat(message.velocity[i]);
    }
    writer.WriteSignedBits(message.from, 8);
    WriteDouble(writer, message.setOut);
    WriteDouble(writer, message.orbitSince);
    for (int i = 0; i < 3; ++i)
    {
        writer.WriteFloat(message.departWay[i]);
    }
    for (int i = 0; i < 3; ++i)
    {
        writer.WriteFloat(message.orbitOut[i]);
    }
    for (int i = 0; i < 3; ++i)
    {
        writer.WriteFloat(message.overFrom[i]);
        writer.WriteFloat(message.overAt[i]);
        writer.WriteFloat(message.overVia[i]);
    }
    WriteDouble(writer, message.overSince);
    writer.WriteFloat(message.overSeconds);
}

bool ReadTravel(BitReader& reader, TravelMessage& out)
{
    out.clock = ReadDouble(reader);
    const uint64_t systemLow = reader.ReadUInt();
    const uint64_t systemHigh = reader.ReadUInt();
    out.system = systemLow | (systemHigh << 32);
    out.underway = reader.ReadBool();
    out.landed = reader.ReadBool();
    out.pad = static_cast<uint8_t>(reader.ReadBits(6));
    out.target = static_cast<int8_t>(reader.ReadSignedBits(8));
    out.body = static_cast<int8_t>(reader.ReadSignedBits(8));
    out.region = static_cast<int8_t>(reader.ReadSignedBits(8));
    for (int i = 0; i < 3; ++i)
    {
        out.position[i] = ReadDouble(reader);
    }
    for (int i = 0; i < 3; ++i)
    {
        out.velocity[i] = reader.ReadFloat();
    }
    out.from = static_cast<int8_t>(reader.ReadSignedBits(8));
    out.setOut = ReadDouble(reader);
    out.orbitSince = ReadDouble(reader);
    for (int i = 0; i < 3; ++i)
    {
        out.departWay[i] = reader.ReadFloat();
    }
    for (int i = 0; i < 3; ++i)
    {
        out.orbitOut[i] = reader.ReadFloat();
    }
    for (int i = 0; i < 3; ++i)
    {
        out.overFrom[i] = reader.ReadFloat();
        out.overAt[i] = reader.ReadFloat();
        out.overVia[i] = reader.ReadFloat();
    }
    out.overSince = ReadDouble(reader);
    out.overSeconds = reader.ReadFloat();
    if (!std::isfinite(out.clock) || !std::isfinite(out.setOut) || !std::isfinite(out.orbitSince) || !std::isfinite(out.position.x) || !std::isfinite(out.position.y) || !std::isfinite(out.position.z) ||
        !Finite(out.velocity) || !Finite(out.departWay) || !Finite(out.orbitOut) || !Finite(out.overFrom) || !Finite(out.overAt) || !Finite(out.overVia) ||
        !std::isfinite(out.overSince) || !std::isfinite(out.overSeconds))
    {
        return false;
    }
    return !reader.Overran();
}

bool ReadLocker(BitReader& reader, LockerMessage& out)
{
    out = LockerMessage{};
    out.item = static_cast<uint16_t>(reader.ReadBits(10));
    out.count = static_cast<uint8_t>(reader.ReadBits(6));
    out.back = reader.ReadBool();
    if (out.back)
    {
        out.rounds = static_cast<uint16_t>(reader.ReadBits(9));
        out.reserve = static_cast<uint16_t>(reader.ReadBits(9));
        out.side = static_cast<uint8_t>(reader.ReadBits(4));
    }
    return !reader.Overran() && out.count > 0;
}

void WriteInteract(BitWriter& writer, const InteractMessage& message)
{
    // Five bits: there are more than eight kinds
    writer.WriteBits(message.kind, 5);
    writer.WriteBits(message.index, 16);
    writer.WriteBits(message.item, 10);
}

bool ReadInteract(BitReader& reader, InteractMessage& out)
{
    out.kind = static_cast<uint8_t>(reader.ReadBits(5));
    out.index = static_cast<uint16_t>(reader.ReadBits(16));
    out.item = static_cast<uint16_t>(reader.ReadBits(10));
    return !reader.Overran();
}

void WriteShot(BitWriter& writer, const ShotMessage& message)
{
    writer.WriteUInt(message.shotNumber);
    writer.WriteUInt(message.renderTick);
    WritePosition(writer, message.origin);
    writer.WriteQuaternion(glm::quat(glm::vec3(0.0f, 0.0f, 1.0f), message.direction));
    writer.WriteBool(message.beast != 0);
    if (message.beast != 0)
    {
        writer.WriteBits(message.beast, 8);
        writer.WriteBits(message.part, 8);
    }
}

bool ReadShot(BitReader& reader, ShotMessage& out)
{
    out.shotNumber = reader.ReadUInt();
    out.renderTick = reader.ReadUInt();
    out.origin = ReadPosition(reader);
    const glm::quat rotation = reader.ReadQuaternion();
    out.direction = glm::normalize(rotation * glm::vec3(0.0f, 0.0f, 1.0f));
    const bool struck = reader.ReadBool();
    out.beast = struck ? static_cast<uint8_t>(reader.ReadBits(8)) : uint8_t{0};
    out.part = struck ? static_cast<uint8_t>(reader.ReadBits(8)) : uint8_t{0};
    return !reader.Overran();
}

void WriteWorldState(BitWriter& writer, const WorldStateMessage& message)
{
    const uint8_t count = std::min<uint8_t>(message.count, kMaxDynamicBodies);
    writer.WriteBits(count, 6);
    for (uint8_t i = 0; i < count; ++i)
    {
        writer.WriteBits(message.bodies[i].id, 16);
        WritePosition(writer, message.bodies[i].position);
        writer.WriteQuaternion(message.bodies[i].rotation);
    }
}

bool ReadWorldState(BitReader& reader, WorldStateMessage& out)
{
    const uint32_t count = reader.ReadBits(6);
    if (count > kMaxDynamicBodies)
    {
        return false;
    }
    out.count = static_cast<uint8_t>(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        out.bodies[i].id = static_cast<uint16_t>(reader.ReadBits(16));
        out.bodies[i].position = ReadPosition(reader);
        out.bodies[i].rotation = reader.ReadQuaternion();
    }
    return !reader.Overran();
}

void WriteDrop(BitWriter& writer, const DropMessage& message)
{
    writer.WriteBits(message.item, 8);
    writer.WriteBits(message.count, 6);
    writer.WriteBits(std::min<uint32_t>(message.rounds, kDefaultLoad), 9);
    writer.WriteBits(std::min<uint32_t>(message.reserve, kDefaultLoad), 9);
    writer.WriteBits(std::min<uint32_t>(message.side, 15), 4);
    WritePosition(writer, message.position);
    WriteVelocity(writer, message.velocity);
}

bool ReadDrop(BitReader& reader, DropMessage& out)
{
    out.item = reader.ReadByte();
    out.count = static_cast<uint8_t>(reader.ReadBits(6));
    out.rounds = static_cast<uint16_t>(reader.ReadBits(9));
    out.reserve = static_cast<uint16_t>(reader.ReadBits(9));
    out.side = static_cast<uint8_t>(reader.ReadBits(4));
    out.position = ReadPosition(reader);
    out.velocity = ReadVelocity(reader);
    return !reader.Overran() && out.count > 0;
}

namespace
{
void WriteText(BitWriter& writer, const std::string& text, size_t limit)
{
    const size_t length = std::min(text.size(), limit);
    writer.WriteBits(static_cast<uint32_t>(length), 6);
    for (size_t i = 0; i < length; ++i)
    {
        writer.WriteByte(static_cast<uint8_t>(text[i]));
    }
}

bool ReadText(BitReader& reader, std::string& out, size_t limit)
{
    const uint32_t length = reader.ReadBits(6);
    if (length > limit)
    {
        return false;
    }
    out.clear();
    out.reserve(length);
    for (uint32_t i = 0; i < length; ++i)
    {
        const uint8_t byte = reader.ReadByte();
        out.push_back(byte >= 32 && byte < 127 ? static_cast<char>(byte) : '?');
    }
    return !reader.Overran();
}
} // namespace

// The most one voice frame may carry
constexpr size_t kMaxVoiceBytes = 320;

void WriteVoice(BitWriter& writer, const VoiceMessage& message)
{
    writer.WriteBool(message.creature);
    writer.WriteBits(message.radio, 4);
    writer.WriteBits(message.speaker, message.creature ? 8 : 3);
    writer.WriteBits(message.sequence, 16);
    const auto length = static_cast<uint32_t>(std::min(message.frame.size(), kMaxVoiceBytes));
    writer.WriteBits(length, 9); // 511, comfortably over the cap
    for (uint32_t i = 0; i < length; ++i)
    {
        writer.WriteByte(message.frame[i]);
    }
}

bool ReadVoice(BitReader& reader, VoiceMessage& out)
{
    out.creature = reader.ReadBool();
    out.radio = static_cast<uint8_t>(reader.ReadBits(4));
    out.speaker = static_cast<uint8_t>(reader.ReadBits(out.creature ? 8 : 3));
    out.sequence = static_cast<uint16_t>(reader.ReadBits(16));
    const uint32_t length = reader.ReadBits(9);
    if ((!out.creature && out.speaker >= kMaxPlayers) || out.radio > kRadioChannels || length > kMaxVoiceBytes)
    {
        return false;
    }
    // Checked against what is actually present before anything is reserved
    if (reader.BitsRemaining() < static_cast<size_t>(length) * 8)
    {
        return false;
    }
    out.frame.resize(length);
    for (uint32_t i = 0; i < length; ++i)
    {
        out.frame[i] = reader.ReadByte();
    }
    return !reader.Overran();
}

namespace
{
// A creature runs at six metres a second at most
constexpr float kCreatureSpeedMax = 8.0f;
constexpr int kCreatureSpeedBits = 7;
constexpr int kCreatureCountBits = 4;
} // namespace

void WriteCreatureState(BitWriter& writer, const CreatureStateMessage& message)
{
    writer.WriteBits(message.sequence, 16);
    const uint8_t count = std::min<uint8_t>(message.count, kMaxCreatures);
    writer.WriteBits(count, kCreatureCountBits);
    for (uint8_t i = 0; i < count; ++i)
    {
        const CreatureSnapshot& creature = message.creatures[i];
        writer.WriteByte(creature.id);
        writer.WriteUInt(creature.seed);
        WritePosition(writer, creature.position);
        // Wrapped into [-pi, pi] first
        writer.WriteQuantised(std::remainder(creature.yaw, glm::two_pi<float>()), -glm::pi<float>(),
                              glm::pi<float>(), kYawBits);
        writer.WriteQuantised(creature.speed, 0.0f, kCreatureSpeedMax, kCreatureSpeedBits);
        writer.WriteQuantised(creature.windup, 0.0f, 1.0f, 5);
        writer.WriteQuantised(creature.health, 0.0f, 1.0f, 7);
        writer.WriteBool(creature.alive);
        writer.WriteBool(creature.down);
        writer.WriteQuantised(creature.crouch, 0.0f, 1.0f, 3);
        writer.WriteBits(creature.behavior, 5);
        writer.WriteBool(creature.quiet);
        writer.WriteBits(creature.action, 5);
        if (creature.action != 0)
        {
            writer.WriteQuantised(creature.actionPhase, 0.0f, 1.0f, 6);
            writer.WriteBool(creature.actionSide > 0);
            WritePosition(writer, creature.actionTarget);
        }
        writer.WriteQuantised(creature.airborne, 0.0f, 1.0f, 6);
        writer.WriteBool(creature.look);
        if (creature.look)
        {
            WritePosition(writer, creature.lookAt);
        }
        writer.WriteBits(creature.cling, 2);
        if (creature.cling == 1)
        {
            writer.WriteQuantised(std::remainder(creature.wallYaw, glm::two_pi<float>()), -glm::pi<float>(), glm::pi<float>(), 7);
        }
        writer.WriteBool(creature.stand);
        writer.WriteBool(creature.holds >= 0);
        if (creature.holds >= 0)
        {
            writer.WriteBits(static_cast<uint32_t>(creature.holds), 15);
            writer.WriteBool(creature.has);
        }
    }
    writer.WriteBool(message.giant.present);
    if (message.giant.present)
    {
        const GiantSnapshot& giant = message.giant;
        writer.WriteBits(giant.kind, 1);
        writer.WriteUInt(giant.seed);
        WritePosition(writer, giant.position);
        writer.WriteQuantised(std::remainder(giant.yaw, glm::two_pi<float>()), -glm::pi<float>(), glm::pi<float>(), kYawBits);
        writer.WriteBits(giant.mode, 4);
        WritePosition(writer, giant.lookAt);
        writer.WriteQuantised(giant.strike, 0.0f, 1.0f, 7);
        WritePosition(writer, giant.strikeAt);
        writer.WriteQuantised(giant.peek, 0.0f, 1.0f, 6);
        writer.WriteBits(giant.flags & 0xFu, 4);
        writer.WriteBits(static_cast<uint32_t>(giant.holding + 1) & 0x7u, 3);
        const bool reaching = (giant.flags & 2u) != 0u || giant.pullOut > 0.0f;
        writer.WriteBool(reaching);
        if (reaching)
        {
            WritePosition(writer, giant.reachDoor);
            WritePosition(writer, giant.reachInside);
        }
        writer.WriteQuantised(std::clamp(giant.thrown + 1.0f, 0.0f, 15.0f), 0.0f, 15.0f, 8);
        writer.WriteQuantised(std::clamp(giant.pullOut, 0.0f, 4.0f), 0.0f, 4.0f, 6);
        writer.WriteBits(giant.signal, 3);
        writer.WriteQuantised(std::clamp(giant.signalFor, 0.0f, 8.0f), 0.0f, 8.0f, 8);
    }
}

void WriteLimp(BitWriter& writer, const LimpMessage& message)
{
    const size_t count = std::min({message.off.size(), message.turn.size(), kMaxLimpPieces});
    float reach = 0.5f;
    for (size_t k = 0; k < count; ++k)
    {
        const glm::vec3 far = glm::abs(message.off[k]);
        reach = std::max({reach, far.x, far.y, far.z});
    }
    writer.WriteBits(static_cast<uint32_t>(message.kind), 2);
    writer.WriteByte(message.id);
    writer.WriteBits(message.sequence, 16);
    writer.WriteVec3(message.at);
    writer.WriteFloat(reach);
    writer.WriteBits(static_cast<uint32_t>(count), 6);
    for (size_t k = 0; k < count; ++k)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            writer.WriteQuantised(message.off[k][axis], -reach, reach, 14);
        }
        writer.WriteQuaternion(message.turn[k]);
    }
}

bool ReadLimp(BitReader& reader, LimpMessage& out)
{
    const uint32_t kind = reader.ReadBits(2);
    out.id = reader.ReadByte();
    out.sequence = static_cast<uint16_t>(reader.ReadBits(16));
    out.at = reader.ReadVec3();
    const float reach = reader.ReadFloat();
    const uint32_t count = reader.ReadBits(6);
    const auto sound = [](const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    if (reader.Overran() || kind >= static_cast<uint32_t>(LimpKind::Count) || !sound(out.at) || !std::isfinite(reach) || reach <= 0.0f || reach > 1000.0f)
    {
        return false;
    }
    out.kind = static_cast<LimpKind>(kind);
    out.off.resize(count);
    out.turn.resize(count);
    for (uint32_t k = 0; k < count; ++k)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            out.off[k][axis] = reader.ReadQuantised(-reach, reach, 14);
        }
        out.turn[k] = reader.ReadQuaternion();
    }
    return !reader.Overran();
}

bool ReadCreatureState(BitReader& reader, CreatureStateMessage& out)
{
    out.sequence = static_cast<uint16_t>(reader.ReadBits(16));
    const uint32_t count = reader.ReadBits(kCreatureCountBits);
    if (count > kMaxCreatures)
    {
        return false;
    }
    out.count = static_cast<uint8_t>(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        CreatureSnapshot& creature = out.creatures[i];
        creature.id = reader.ReadByte();
        creature.seed = reader.ReadUInt();
        creature.position = ReadPosition(reader);
        creature.yaw = reader.ReadQuantised(-glm::pi<float>(), glm::pi<float>(), kYawBits);
        creature.speed = reader.ReadQuantised(0.0f, kCreatureSpeedMax, kCreatureSpeedBits);
        creature.windup = reader.ReadQuantised(0.0f, 1.0f, 5);
        creature.health = reader.ReadQuantised(0.0f, 1.0f, 7);
        creature.alive = reader.ReadBool();
        creature.down = reader.ReadBool();
        creature.crouch = reader.ReadQuantised(0.0f, 1.0f, 3);
        creature.behavior = static_cast<uint8_t>(reader.ReadBits(5));
        creature.quiet = reader.ReadBool();
        creature.action = static_cast<uint8_t>(reader.ReadBits(5));
        if (creature.action != 0)
        {
            creature.actionPhase = reader.ReadQuantised(0.0f, 1.0f, 6);
            creature.actionSide = reader.ReadBool() ? 1 : -1;
            creature.actionTarget = ReadPosition(reader);
        }
        creature.airborne = reader.ReadQuantised(0.0f, 1.0f, 6);
        creature.look = reader.ReadBool();
        if (creature.look)
        {
            creature.lookAt = ReadPosition(reader);
        }
        creature.cling = static_cast<uint8_t>(reader.ReadBits(2));
        if (creature.cling == 1)
        {
            creature.wallYaw = reader.ReadQuantised(-glm::pi<float>(), glm::pi<float>(), 7);
        }
        creature.stand = reader.ReadBool();
        creature.holds = reader.ReadBool() ? static_cast<int16_t>(reader.ReadBits(15)) : static_cast<int16_t>(-1);
        creature.has = creature.holds >= 0 && reader.ReadBool();
    }
    out.giant = GiantSnapshot{};
    out.giant.present = reader.ReadBool();
    if (out.giant.present)
    {
        GiantSnapshot& giant = out.giant;
        giant.kind = static_cast<uint8_t>(reader.ReadBits(1));
        giant.seed = reader.ReadUInt();
        giant.position = ReadPosition(reader);
        giant.yaw = reader.ReadQuantised(-glm::pi<float>(), glm::pi<float>(), kYawBits);
        giant.mode = static_cast<uint8_t>(reader.ReadBits(4));
        giant.lookAt = ReadPosition(reader);
        giant.strike = reader.ReadQuantised(0.0f, 1.0f, 7);
        giant.strikeAt = ReadPosition(reader);
        giant.peek = reader.ReadQuantised(0.0f, 1.0f, 6);
        giant.flags = static_cast<uint8_t>(reader.ReadBits(4));
        giant.holding = static_cast<int8_t>(static_cast<int>(reader.ReadBits(3)) - 1);
        if (reader.ReadBool())
        {
            giant.reachDoor = ReadPosition(reader);
            giant.reachInside = ReadPosition(reader);
        }
        giant.thrown = reader.ReadQuantised(0.0f, 15.0f, 8) - 1.0f;
        giant.thrown = giant.thrown < -0.5f ? -1.0f : std::max(giant.thrown, 0.0f);
        giant.pullOut = reader.ReadQuantised(0.0f, 4.0f, 6);
        giant.signal = static_cast<uint8_t>(reader.ReadBits(3));
        giant.signalFor = reader.ReadQuantised(0.0f, 8.0f, 8);
    }
    return !reader.Overran();
}

void WritePeerList(BitWriter& writer, const PeerListMessage& message)
{
    const uint8_t count = std::min<uint8_t>(message.count, kMaxPlayers);
    writer.WriteBits(count, 3);
    writer.WriteBool(message.started);
    for (uint8_t i = 0; i < count; ++i)
    {
        writer.WriteBits(message.peers[i].id, 3);
        WriteText(writer, message.peers[i].name, kMaxNameLength);
    }
}

bool ReadPeerList(BitReader& reader, PeerListMessage& out)
{
    const uint32_t count = reader.ReadBits(3);
    if (count > kMaxPlayers)
    {
        return false;
    }
    out.count = static_cast<uint8_t>(count);
    out.started = reader.ReadBool();
    for (uint32_t i = 0; i < count; ++i)
    {
        out.peers[i].id = static_cast<uint8_t>(reader.ReadBits(3));
        if (!ReadText(reader, out.peers[i].name, kMaxNameLength))
        {
            return false;
        }
    }
    return !reader.Overran();
}

WorldEventMessage PickupSpawnedEvent(uint16_t index, uint16_t item, uint8_t count, uint16_t rounds,
                                     uint16_t reserve, const glm::vec3& position,
                                     const glm::vec3& velocity, uint8_t side)
{
    WorldEventMessage event;
    event.kind = WorldEventKind::PickupSpawned;
    event.side = side;
    event.index = index;
    event.item = item;
    // `other` carries the stack count for this event
    event.other = count;
    event.rounds = rounds;
    event.reserve = reserve;
    event.position = position;
    event.direction = velocity;
    return event;
}

} // namespace pred
