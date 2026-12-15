#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/SiteTerrain.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
struct SitePlan;

namespace Landmark
{
enum class Kind : uint8_t
{
    None,
    Arch,
    Spire,
    Butte,
    BalancedRock,
    GreatTree,
    Crystals,
    IceTower,
    Mast,
    Icefall
};

struct Placed
{
    Kind kind = Kind::None;
    glm::vec3 at{0.0f};  // its foot, on the ground
    float yaw = 0.0f;    // radians
    float size = 0.0f;   // metres: how high (a butte, how wide)
    float radius = 0.0f;
    uint32_t seed = 0;   // its own shape's
    glm::vec3 tint{1.0f}; // its own shade of the world's rock
};

// Which, and where, over the land round the site out to where it is drawn
std::vector<Placed> Scatter(uint32_t seed, const std::string& biome, SiteTerrain::Shape shape, const SitePlan& plan, const SiteTerrain& terrain);

// Its shape where it stands, in the world (no transform)
MeshData Shape(const Placed& placed, const SiteTerrain* terrain = nullptr);

const char* Name(Kind kind);

// The making of rock shapes, shared with Signs
void Sweep(MeshData& mesh, const std::vector<glm::vec3>& path, const std::vector<float>& radii, int sides, const glm::vec3& across,
           float rough, float strata, uint32_t seed, bool capStart = true, bool capEnd = true, float outline = 0.0f);
void SmoothNormals(MeshData& mesh);

std::vector<glm::vec3> Strikes(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain);
// The glass it left at one
MeshData Strike(const glm::vec3& at, uint32_t seed, const SiteTerrain& terrain);

} // namespace Landmark

} // namespace pred
