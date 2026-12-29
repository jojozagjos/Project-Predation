#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
struct SitePlan;
class SiteTerrain;

// What lies about on a site's ground, by the world it is on
namespace SiteScatter
{
enum class Kind : uint8_t
{
    Boulder,
    Spire,
    IceShard,
    Crystal,
    Basalt,
    Shrub,
    Tree,
    DeadTree,
    Grass,
    Count
};

// One thing on the ground
struct Item
{
    Kind kind = Kind::Boulder;
    int variant = 0;
    glm::vec3 at{0.0f};
    float yaw = 0.0f;
    float tip = 0.0f;
    glm::vec3 scale{1.0f};
    bool over = false; // on the land over a cavern: after all the others
};

inline constexpr int kVariants = 4;
// How far past the site's open ground Plan's own trees go (every leaf of them)
inline constexpr float kTreeReach = 250.0f;
// And from the edge of a cavern's hole, on the land over it
inline constexpr float kRimTrees = 70.0f;

// How far out from its middle it stands solid (a tree's trunk and roots)
float Room(const Item& item);

// What lies on a site of this world
std::vector<Item> Plan(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain,
                       const std::vector<glm::vec3>& clearings = {});

// The rocks of the land round the site past kTreeReach, as FarTrees has its trees
MeshData FarScatter(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain, const glm::vec3& rock,
                    const std::vector<glm::vec3>& clearings = {}, bool airless = false);

// A kind's shape, about a metre across, its foot at the origin, faceted
MeshData Shape(Kind kind, int variant, uint32_t seed);

// Its leaves, on cards cut out by the foliage atlas
MeshData Leaves(Kind kind, int variant, uint32_t seed, const glm::vec3& growth);
// How far a tree's or a bush's vertices go in a gale, by how high up it they are, kept in their alpha (Material::bends)
void Bends(MeshData& mesh, Kind kind, float metres);
// A sprig of broad leaves about a metre across (`seed` its own)
MeshData Sprig(uint32_t seed, const glm::vec3& growth);
// One flat card of the foliage picture's `cell` (Foliage), round `centre`
void FoliageCard(MeshData& mesh, const glm::vec3& centre, const glm::vec3& right, const glm::vec3& up, int cell, uint32_t colour);

// How wooded a place is on a world, 0 to 1
float Woodland(uint32_t seed, const std::string& biome, float x, float z);

// The trees of the land round the site past kTreeReach (Plan has those nearer)
MeshData FarTrees(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain, const glm::vec3& growth,
                  const std::vector<glm::vec3>& clearings = {});

// Whether one of a kind is solid at this size
bool Solid(Kind kind, const glm::vec3& scale);

} // namespace SiteScatter

} // namespace pred
