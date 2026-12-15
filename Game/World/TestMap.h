#pragma once

#include <glm/vec4.hpp>

namespace pred
{
class Scene;
class MeshLibrary;
class PhysicsWorld;

// Builds the developer test map
void BuildTestMap(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics);

namespace TestMapSpec
{
// Movement calibration values, all in metres
inline constexpr float kGroundSize = 90.0f;
// The plain ground round it, out to this square
inline constexpr float kApronSize = 800.0f;
inline constexpr float kPlayerHeight = 1.8f;
inline constexpr float kPlayerRadius = 0.35f;
inline constexpr float kDoorHeight = 2.1f;

inline constexpr float kStepRises[] = {0.12f, 0.18f, 0.25f};   // shallow, normal, steep stairs
inline constexpr float kRampAngles[] = {15.0f, 25.0f, 35.0f, 45.0f};
inline constexpr float kLedgeHeights[] = {0.3f, 0.6f, 0.9f, 1.2f, 1.5f, 1.8f};
inline constexpr float kGapWidths[] = {1.2f, 0.9f, 0.7f, 0.55f, 0.45f};

inline constexpr float kSpawnZ = 16.0f;
inline constexpr float kBayZ = 8.6f;
inline constexpr float kEquipmentBayX = -13.5f; // everything you can pick up
inline constexpr float kInteractionBayX = 13.5f; // everything you can open or get inside
inline constexpr float kBayHalfWidth = 2.6f;
inline constexpr float kBenchTop = 0.92f; // items sit on this

// A row of low slabs, one per footstep surface, to walk along and hear them against each other
struct SurfacePad
{
    const char* surface;
    float centreX;
    float centreZ;
    float sizeX;
    float sizeZ;
};
inline constexpr float kSurfaceRowZ = 5.0f;

// The three metal panels, and the plane their front faces lie in
inline constexpr float kMirrorZ = kSurfaceRowZ - 2.6f;
inline constexpr float kMirrorThickness = 0.12f;
// xyz = the normal, pointing out of the mirrors towards the spawn
inline constexpr glm::vec4 kMirrorPlane{0.0f, 0.0f, -1.0f, kMirrorZ - kMirrorThickness * 0.5f};
inline constexpr float kSurfacePadDepth = 3.0f;
inline constexpr float kSurfacePadWidth = 1.8f;
inline constexpr float kSurfacePadHeight = 0.06f;

// The dark room
inline constexpr float kDarkRoomX = -13.0f;
inline constexpr float kDarkRoomZ = 17.5f;
inline constexpr float kDarkRoomWidth = 9.0f; // along X
inline constexpr float kDarkRoomDepth = 8.0f; // along Z
inline constexpr float kDarkRoomHeight = 3.4f;
inline constexpr float kDarkRoomDoorWidth = 1.8f;
inline constexpr float kDarkRoomWallThickness = 0.3f;

inline constexpr SurfacePad kSurfacePads[] = {
    {"concrete", -3.8f, kSurfaceRowZ, kSurfacePadWidth, kSurfacePadDepth},
    {"stone", -1.9f, kSurfaceRowZ, kSurfacePadWidth, kSurfacePadDepth},
    {"metal", 0.0f, kSurfaceRowZ, kSurfacePadWidth, kSurfacePadDepth},
    {"gravel", 1.9f, kSurfaceRowZ, kSurfacePadWidth, kSurfacePadDepth},
    {"wood", 3.8f, kSurfaceRowZ, kSurfacePadWidth, kSurfacePadDepth},
};
} // namespace TestMapSpec

// Which surface pad, if any, a world position is over
const char* SurfaceUnderfoot(float worldX, float worldZ);

} // namespace pred
