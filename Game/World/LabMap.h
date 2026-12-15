#pragma once

#include <glm/vec3.hpp>

namespace pred
{
class Scene;
class MeshLibrary;
class PhysicsWorld;
class LevelLights;

// The creature lab
namespace LabSpec
{
inline constexpr float kX = 0.0f;
inline constexpr float kZ = -77.0f; // its south wall on the test map's north edge
// The gate onto the test map, in the middle of the south wall
inline constexpr float kGateHalfWidth = 3.0f;
inline constexpr float kHalf = 32.0f;
inline constexpr float kWallHeight = 5.0f;

// Where to stand when you arrive, looking north into it
inline constexpr glm::vec3 kSpawn{kX, 0.5f, kZ + 27.0f};

// The lair at the far end, and how far it reaches from its middle
inline constexpr glm::vec3 kLair{kX, 0.0f, kZ - 22.0f};
inline constexpr float kLairRadius = 1.8f;

// The bench by the spawn, with the weapons on it, and the ammunition beside it
inline constexpr glm::vec3 kBench{kX - 5.0f, 0.0f, kZ + 30.2f};
inline constexpr float kBenchTop = 0.92f;
inline constexpr glm::vec3 kAmmo{kX - 8.0f, 0.0f, kZ + 30.2f};

// The crate yard
inline constexpr float kBlockHeights[] = {0.5f, 1.0f, 1.5f, 2.0f, 2.6f, 3.4f};
inline constexpr float kBlockRowZ = kZ + 13.0f;
inline constexpr float kBlockRowX = kX - 28.0f;
inline constexpr float kBlockSpacing = 3.6f;
inline constexpr float kBlockSize = 2.2f;

// The corridor of doors, and the rooms off it
inline constexpr float kCorridorWest = kX + 10.0f;
inline constexpr float kCorridorEast = kX + 13.0f;
inline constexpr float kCorridorSouth = kZ + 18.0f;
inline constexpr float kCorridorNorth = kZ + 0.0f;
inline constexpr float kRoomEast = kX + 30.0f;
inline constexpr float kRoomSplit = kZ + 10.0f;
inline constexpr float kDoorWidth = 1.2f;
inline constexpr float kDoorHeight = 2.2f;
inline constexpr float kCorridorDoorX = kX + 11.5f;
inline constexpr float kLockerDoorZ = kZ + 14.0f;
inline constexpr float kStoreDoorZ = kZ + 5.0f;

// Lockers along the south wall of the locker room, opening north into it
inline constexpr glm::vec3 kLockers[] = {{kX + 17.0f, 0.0f, kZ + 17.2f},
                                         {kX + 19.2f, 0.0f, kZ + 17.2f},
                                         {kX + 21.4f, 0.0f, kZ + 17.2f},
                                         {kX + 23.6f, 0.0f, kZ + 17.2f}};

// The balcony and the drop off it
inline constexpr float kBalconyHeight = 2.4f;
inline constexpr float kBalconyWest = kX - 31.75f;
inline constexpr float kBalconyEast = kX - 18.0f;
inline constexpr float kBalconyNorth = kZ - 10.0f;
inline constexpr float kBalconySouth = kZ + 2.0f;
} // namespace LabSpec

// Builds the lab's level
void BuildLabMap(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, LevelLights* lights = nullptr);

} // namespace pred
