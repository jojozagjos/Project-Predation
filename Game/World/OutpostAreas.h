#pragma once

#include "Game/World/OutpostKit.h"

#include <glm/vec2.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace pred
{
// What there is outside at an outpost besides its buildings. Each is laid out with its front at v = 0 and its middle at u = 0.
namespace OutpostAreas
{
using Outpost::Works;

enum class Kind : uint8_t
{
    Garden,
    Market,
    Boneyard,
    Containers,
    Tanks,
    Range,
    Solar,
    Comms,
    Vehicles,
    Power,
    Headframe,
    Terrace,
    Cooling,
    Silos,
    Court,
    Slipway,
    Growhouses,
    Count, // of those in the town
    // Only out at the end of the road
    Drill,
    Wells,
    OldPad,
    All
};

struct Size
{
    float wide = 20.0f;
    float deep = 20.0f;
    bool tall = false; // higher than a ship coming in over it would like
};
Size SizeOf(Kind kind);
const char* NameOf(Kind kind);
void Build(Works& w, Kind kind);
// One by itself on its own poured ground and long left, its front's middle at the origin, turned `yaw` degrees
std::shared_ptr<Outpost::Layout> Alone(Kind kind, uint32_t seed, float yaw);
constexpr float kAloneTop = 0.1f;

// A bed with a kerb round it, and what grows in it
void Bed(Works& w, const glm::vec4& rect, bool trees, float high = 0.45f);

// A bridge over a road on foot: `span` clear between its stairs, along u, the road running along v under it at u = 0
constexpr float kBridgeHigh = 5.4f;
constexpr float kBridgeDeep = 13.5f;
void Bridge(Works& w, float span);
// A piece of a ship's hull, cut out of it, lying on its belly to be walked through
void HullPiece(Works& w, const glm::vec3& at, float turn, float radius, float length, float open, const glm::vec3& paint);
void EngineBell(Works& w, const glm::vec3& at, float tip, float turn, float radius);

} // namespace OutpostAreas
} // namespace pred
