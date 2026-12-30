#include "Game/World/TestMap.h"

#include "Game/World/MapBuilder.h"

#include "Engine/Core/Log.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Scene/Scene.h"

#include <glm/gtc/constants.hpp>
#include <glm/vector_relational.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
namespace
{
using namespace TestMapSpec;

// A restrained, cold palette
const Material kFloorMaterial = Material::Diffuse({0.30f, 0.31f, 0.34f}, 0.92f);
const Material kStairMaterial = Material::Diffuse({0.42f, 0.38f, 0.30f}, 0.85f);
const Material kRampMaterial = Material::Diffuse({0.30f, 0.38f, 0.42f}, 0.85f);
const Material kLedgeMaterial = Material::Diffuse({0.44f, 0.32f, 0.32f}, 0.80f);
const Material kWallMaterial = Material::Diffuse({0.26f, 0.27f, 0.30f}, 0.95f);
const Material kPillarMaterial = Material::Metal({0.55f, 0.56f, 0.60f}, 0.42f);

Transform AtPosition(float x, float y, float z)
{
    Transform transform;
    transform.position = {x, y, z};
    return transform;
}

Transform AtPositionYaw(float x, float y, float z, float yawDegrees)
{
    Transform transform = AtPosition(x, y, z);
    transform.rotation = glm::angleAxis(glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    return transform;
}

// A part of the floor in a colour of its own
struct Zone
{
    glm::vec2 low;
    glm::vec2 high;
    glm::vec3 tint;
};

// The floor, cut along the edges of its zones
MeshData Ground(const std::vector<Zone>& zones)
{
    constexpr float half = kGroundSize * 0.5f;
    std::array<std::vector<float>, 2> cuts;
    for (int axis = 0; axis < 2; ++axis)
    {
        std::vector<float>& along = cuts[static_cast<size_t>(axis)];
        for (int k = 0; k <= 45; ++k)
        {
            along.push_back(-half + kGroundSize * static_cast<float>(k) / 45.0f);
        }
        for (const Zone& zone : zones)
        {
            along.push_back(std::clamp(zone.low[axis], -half, half));
            along.push_back(std::clamp(zone.high[axis], -half, half));
        }
        std::sort(along.begin(), along.end());
        along.erase(std::unique(along.begin(), along.end(), [](float a, float b) { return b - a < 1.0e-3f; }), along.end());
    }
    MeshData mesh;
    for (size_t z = 0; z + 1 < cuts[1].size(); ++z)
    {
        for (size_t x = 0; x + 1 < cuts[0].size(); ++x)
        {
            const glm::vec2 low{cuts[0][x], cuts[1][z]};
            const glm::vec2 high{cuts[0][x + 1], cuts[1][z + 1]};
            const glm::vec2 middle = (low + high) * 0.5f;
            glm::vec3 tint = kFloorMaterial.baseColor;
            for (const Zone& zone : zones)
            {
                if (glm::all(glm::greaterThan(middle, zone.low)) && glm::all(glm::lessThan(middle, zone.high)))
                {
                    tint = zone.tint;
                }
            }
            const auto channel = [](float v) { return static_cast<uint32_t>(std::lround(v * 255.0f)); };
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (const glm::vec2& at : {low, glm::vec2(high.x, low.y), glm::vec2(low.x, high.y), high})
            {
                MeshVertex vertex;
                vertex.position = {at.x, 0.0f, at.y};
                vertex.uv = at + half;
                vertex.color = channel(tint.r) | (channel(tint.g) << 8) | (channel(tint.b) << 16) | (255u << 24);
                mesh.vertices.push_back(vertex);
            }
            mesh.indices.insert(mesh.indices.end(), {first, first + 2, first + 1, first + 1, first + 2, first + 3});
        }
    }
    return mesh;
}

} // namespace

void BuildTestMap(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics)
{
    MapBuilder builder(scene, meshes, physics);
    builder.BeginBatching();

    // Ground
    {
        constexpr float half = kGroundSize * 0.5f;
        constexpr float apronHalf = kApronSize * 0.5f;
        constexpr float deep = apronHalf - half;
        MeshData apron;
        apron.Append(Primitives::Plane({kApronSize, deep}, 8), glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, -(half + deep * 0.5f)}));
        apron.Append(Primitives::Plane({kApronSize, deep}, 8), glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, half + deep * 0.5f}));
        apron.Append(Primitives::Plane({deep, kGroundSize}, 8), glm::translate(glm::mat4(1.0f), {-(half + deep * 0.5f), 0.0f, 0.0f}));
        apron.Append(Primitives::Plane({deep, kGroundSize}, 8), glm::translate(glm::mat4(1.0f), {half + deep * 0.5f, 0.0f, 0.0f}));
        scene.CreateMeshEntity("ground_apron", AtPosition(0.0f, -0.02f, 0.0f), meshes.Upload(apron, "ground_apron"), kFloorMaterial);
    }
    if (physics != nullptr)
    {
        constexpr float slabHalfThickness = 0.5f;
        physics->CreateBox({kGroundSize * 0.5f, slabHalfThickness, kGroundSize * 0.5f},
                           AtPosition(0.0f, -slabHalfThickness, 0.0f), BodyMotion::Static);
    }

    std::vector<Zone> zones;
    const auto zone = [&zones](float centreX, float centreZ, float sizeX, float sizeZ, const glm::vec3& tint)
    { zones.push_back({{centreX - sizeX * 0.5f, centreZ - sizeZ * 0.5f}, {centreX + sizeX * 0.5f, centreZ + sizeZ * 0.5f}, tint}); };

    // Origin: the spawn plaza
    zone(0.0f, 15.6f, 8.0f, 8.0f, {0.30f, 0.32f, 0.36f});

    // +X: staircases
    zone(13.0f, -1.0f, 16.0f, 12.0f, {0.34f, 0.31f, 0.25f});
    float stairX = 8.0f;
    for (const float rise : kStepRises)
    {
        const int steps = static_cast<int>(std::round(2.4f / rise));
        const MeshData stairData = Primitives::Stairs(steps, 3.0f, rise, 0.30f);
        builder.AddMesh("stairs_" + std::to_string(static_cast<int>(rise * 100.0f)),
                        AtPosition(stairX, 0.0f, -4.0f), stairData, kStairMaterial);

        // A landing at the top
        const float topHeight = rise * static_cast<float>(steps);
        builder.AddBox("stair_landing",
                       AtPosition(stairX, topHeight * 0.5f, -4.0f + 0.30f * static_cast<float>(steps) + 1.5f),
                       {3.0f, topHeight, 3.0f}, kStairMaterial);
        stairX += 5.0f;
    }

    // -X: ramps at increasing angles
    zone(-15.5f, -1.0f, 21.0f, 12.0f, {0.24f, 0.30f, 0.34f});
    float rampX = -8.0f;
    for (const float angleDegrees : kRampAngles)
    {
        constexpr float rampLength = 6.0f;
        const float height = rampLength * std::tan(glm::radians(angleDegrees));
        const MeshData rampData = Primitives::Ramp(3.0f, rampLength, height);
        builder.AddMesh("ramp_" + std::to_string(static_cast<int>(angleDegrees)),
                        AtPosition(rampX, 0.0f, -4.0f), rampData, kRampMaterial);

        rampX -= 5.0f;
    }

    // +Z: ledges at mantle-relevant heights, in one rising row
    zone(0.0f, 10.0f, 19.0f, 3.0f, {0.34f, 0.26f, 0.26f});
    float ledgeX = -7.5f;
    for (const float height : kLedgeHeights)
    {
        builder.AddBox("ledge_" + std::to_string(static_cast<int>(height * 100.0f)),
                       AtPosition(ledgeX, height * 0.5f, 10.0f), {2.4f, height, 2.4f}, kLedgeMaterial);
        ledgeX += 3.0f;
    }

    // Between the ledges and the stairs
    zone(0.0f, kSurfaceRowZ, 10.4f, kSurfacePadDepth + 0.6f, {0.28f, 0.28f, 0.30f});
    {
        const Material padMaterials[] = {
            Material::Diffuse({0.46f, 0.46f, 0.45f}, 0.94f), // concrete: flat grey
            Material::Diffuse({0.55f, 0.54f, 0.50f}, 0.78f), // stone: paler, harder
            Material::Diffuse({0.40f, 0.44f, 0.48f}, 0.35f), // metal: blue-grey and shiny
            Material::Diffuse({0.40f, 0.36f, 0.30f}, 0.98f), // gravel: brown and rough
            Material::Diffuse({0.44f, 0.31f, 0.19f}, 0.85f), // wood: warm
        };
        static_assert(std::size(padMaterials) == std::size(kSurfacePads),
                      "every surface pad needs a material");
        for (size_t i = 0; i < std::size(kSurfacePads); ++i)
        {
            const SurfacePad& pad = kSurfacePads[i];
            builder.AddBox(std::string("surface_") + pad.surface,
                           AtPosition(pad.centreX, kSurfacePadHeight * 0.5f, pad.centreZ),
                           {pad.sizeX, kSurfacePadHeight, pad.sizeZ}, padMaterials[i]);
        }
    }

    // Three panels of the same metal at three roughnesses
    {
        constexpr float kMirrorHeight = 2.0f;
        const float roughnesses[] = {0.03f, 0.18f, 0.45f};
        const float reflectivity[] = {0.90f, 0.45f, 0.0f};
        const char* names[] = {"mirror_polished", "mirror_brushed", "mirror_matte"};
        for (int i = 0; i < 3; ++i)
        {
            Material panel = Material::Metal({0.92f, 0.93f, 0.95f}, roughnesses[i]);
            panel.reflectivity = reflectivity[i];
            const float x = -2.2f + 2.2f * static_cast<float>(i);
            constexpr float kHalf = kMirrorThickness * 0.5f;
            builder.AddBox(names[i], AtPosition(x, kMirrorHeight * 0.5f, kMirrorZ - kHalf * 0.5f), {1.9f, kMirrorHeight, kHalf}, panel);
            // Its back is plain
            builder.AddBox("mirror_back", AtPosition(x, kMirrorHeight * 0.5f, kMirrorZ + kHalf * 0.5f), {1.9f, kMirrorHeight, kHalf},
                           Material::Diffuse({0.13f, 0.135f, 0.14f}, 0.8f));
        }
    }

    // A room with no light in it
    {
        const Material kDarkWall = Material::Diffuse({0.20f, 0.20f, 0.22f}, 0.92f);
        const float halfX = kDarkRoomWidth * 0.5f;
        const float halfZ = kDarkRoomDepth * 0.5f;
        const float t = kDarkRoomWallThickness;
        const float h = kDarkRoomHeight;

        builder.AddBox("dark_floor", AtPosition(kDarkRoomX, 0.03f, kDarkRoomZ),
                       {kDarkRoomWidth - t, 0.06f, kDarkRoomDepth - t}, kDarkWall);
        // Thick, so the top of the walls inside is not read as under the open sky
        constexpr float kRoof = 0.6f;
        builder.AddBox("dark_roof", AtPosition(kDarkRoomX, h + kRoof * 0.5f, kDarkRoomZ),
                       {kDarkRoomWidth + t * 2.0f, kRoof, kDarkRoomDepth + t * 2.0f}, kDarkWall);

        // Back and sides
        builder.AddBox("dark_wall_w", AtPosition(kDarkRoomX - halfX, h * 0.5f, kDarkRoomZ),
                       {t, h, kDarkRoomDepth + t * 2.0f}, kDarkWall);
        builder.AddBox("dark_wall_n", AtPosition(kDarkRoomX, h * 0.5f, kDarkRoomZ - halfZ),
                       {kDarkRoomWidth - t, h, t}, kDarkWall);
        builder.AddBox("dark_wall_s", AtPosition(kDarkRoomX, h * 0.5f, kDarkRoomZ + halfZ),
                       {kDarkRoomWidth - t, h, t}, kDarkWall);

        // The east wall, with a doorway in the middle of it facing the spawn
        const float postWidth = (kDarkRoomDepth + t * 2.0f - kDarkRoomDoorWidth) * 0.5f;
        const float postCentre = (kDarkRoomDoorWidth + postWidth) * 0.5f;
        builder.AddBox("dark_door_a", AtPosition(kDarkRoomX + halfX, h * 0.5f, kDarkRoomZ - postCentre),
                       {t, h, postWidth}, kDarkWall);
        builder.AddBox("dark_door_b", AtPosition(kDarkRoomX + halfX, h * 0.5f, kDarkRoomZ + postCentre),
                       {t, h, postWidth}, kDarkWall);
        const float lintelHeight = h - kDoorHeight;
        builder.AddBox("dark_lintel",
                       AtPosition(kDarkRoomX + halfX, kDoorHeight + lintelHeight * 0.5f, kDarkRoomZ),
                       {t, lintelHeight, kDarkRoomDoorWidth}, kDarkWall);

        // Something inside to point a torch at
        builder.AddBox("dark_crate", AtPosition(kDarkRoomX - 1.6f, 0.51f, kDarkRoomZ - 1.4f),
                       {0.9f, 0.9f, 0.9f}, Material::Diffuse({0.38f, 0.34f, 0.28f}, 0.85f));
        builder.AddMesh("dark_pillar",
                        AtPosition(kDarkRoomX + 1.8f, 1.36f, kDarkRoomZ + 1.2f),
                        Primitives::Cylinder(0.28f, 2.6f, 16), kPillarMaterial);
        builder.AddMesh("dark_sphere", AtPosition(kDarkRoomX, 0.68f, kDarkRoomZ + 2.4f),
                        Primitives::Sphere(0.55f, 24, 16),
                        Material::Metal({0.62f, 0.63f, 0.66f}, 0.30f));
    }
    // -Z: a corridor whose doorways narrow, for collision and squeeze tuning
    constexpr float corridorZ = -14.0f;
    constexpr float wallThickness = 0.4f;
    constexpr float wallHeight = 3.2f;
    constexpr float sideWidth = 2.4f;
    constexpr float segmentLength = 7.5f;

    zone(0.0f, corridorZ, 42.0f, 4.0f, {0.26f, 0.27f, 0.31f});

    const glm::vec3 sideWallSize{sideWidth, wallHeight, wallThickness};
    const MeshHandle sideWallMesh = meshes.Upload(Primitives::Box(sideWallSize), "corridor_wall");

    float gapX = -15.0f;
    for (const float gap : kGapWidths)
    {
        const float halfGap = gap * 0.5f;

        builder.AddBoxInstance("gap_wall_left",
                               AtPosition(gapX - halfGap - sideWidth * 0.5f, wallHeight * 0.5f, corridorZ),
                               sideWallMesh, sideWallSize, kWallMaterial);
        builder.AddBoxInstance("gap_wall_right",
                               AtPosition(gapX + halfGap + sideWidth * 0.5f, wallHeight * 0.5f, corridorZ),
                               sideWallMesh, sideWallSize, kWallMaterial);

        // Lintel above, so it reads as a doorway rather than an open slot
        const float lintelHeight = wallHeight - kDoorHeight;
        builder.AddBox("gap_lintel", AtPosition(gapX, kDoorHeight + lintelHeight * 0.5f, corridorZ),
                       {gap, lintelHeight, wallThickness}, kWallMaterial);
        gapX += segmentLength;
    }

    // Equipment bay
    zone(kEquipmentBayX, kBayZ, kBayHalfWidth * 2.0f + 1.4f, 5.6f, {0.24f, 0.32f, 0.26f});
    builder.AddBox("equipment_backboard", AtPosition(kEquipmentBayX, 1.35f, kBayZ + 1.95f),
                   {kBayHalfWidth * 2.0f + 0.6f, 2.7f, 0.2f}, kWallMaterial);

    // Interaction bay
    zone(kInteractionBayX, kBayZ, kBayHalfWidth * 2.0f + 1.4f, 5.6f, {0.30f, 0.26f, 0.34f});
    builder.AddBox("locker_backboard", AtPosition(kInteractionBayX, 1.35f, kBayZ + 1.95f),
                   {kBayHalfWidth * 2.0f + 0.6f, 2.7f, 0.2f}, kWallMaterial);

    for (int side = 0; side < 2; ++side)
    {
        const float frameX = kInteractionBayX + (side == 0 ? -1.55f : 1.55f);
        constexpr float openingWidth = 1.15f;
        constexpr float frameHeight = 2.6f;
        constexpr float postWidth = 0.35f;
        const float frameZ = kBayZ - 2.1f;
        for (int post = 0; post < 2; ++post)
        {
            const float postX = frameX + (post == 0 ? -1.0f : 1.0f) * (openingWidth + postWidth) * 0.5f;
            builder.AddBox("door_post", AtPosition(postX, frameHeight * 0.5f, frameZ),
                           {postWidth, frameHeight, 0.28f}, kWallMaterial);
        }
        builder.AddBox("door_lintel", AtPosition(frameX, (frameHeight + kDoorHeight) * 0.5f, frameZ),
                       {openingWidth, frameHeight - kDoorHeight, 0.28f}, kWallMaterial);
    }

    // Pillars: occlusion, cover, and future line-of-sight tests
    const MeshData pillarData = Primitives::Cylinder(0.35f, 4.5f, 20);
    const MeshHandle pillarMesh = meshes.Upload(pillarData, "pillar");
    const float pillarPositions[][2] = {{-6.0f, 17.5f},  {6.0f, 17.5f},   {-14.0f, -22.0f},
                                        {14.0f, -22.0f}, {-22.0f, 12.0f}, {22.0f, 12.0f}};
    for (const auto& position : pillarPositions)
    {
        builder.AddMeshInstance("pillar", AtPosition(position[0], 2.25f, position[1]), pillarMesh, pillarData,
                                kPillarMaterial);
    }

    builder.AddBox("angled_block", AtPositionYaw(0.0f, 0.5f, 20.5f, 35.0f), {2.0f, 1.0f, 4.0f},
                   kLedgeMaterial);

    scene.CreateMeshEntity("ground", Transform{}, meshes.Upload(Ground(zones), "ground"), Material::Diffuse(glm::vec3(1.0f), kFloorMaterial.roughness));

    if (physics != nullptr)
    {
        // The level is static and fully built at this point
        physics->OptimizeBroadPhase();
    }

    PRED_LOG_INFO(Gameplay, "Test map built: {} entities, {} meshes, {} physics bodies", scene.EntityCount(),
                  meshes.Count(), physics != nullptr ? physics->GetStats().bodyCount : 0u);
}

const char* SurfaceUnderfoot(float worldX, float worldZ)
{
    for (const TestMapSpec::SurfacePad& pad : TestMapSpec::kSurfacePads)
    {
        if (std::abs(worldX - pad.centreX) <= pad.sizeX * 0.5f &&
            std::abs(worldZ - pad.centreZ) <= pad.sizeZ * 0.5f)
        {
            return pad.surface;
        }
    }
    return nullptr;
}
} // namespace pred
