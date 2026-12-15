#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
struct SitePlan;
struct SiteFauna;
class SiteTerrain;

// Signs of the organism in the land beyond the creatures
namespace Signs
{
struct Formation
{
    glm::vec3 at{0.0f}; // its knot, on the ground
    float size = 10.0f; // metres its branches reach
    float yaw = 0.0f;
    uint32_t seed = 0;
    float scale = 1.0f; // how much thicker its branches
};

// Where they are on a site with signs of `strength` (none at 0), by what lives there
std::vector<Formation> Make(uint32_t seed, float strength, const SitePlan& plan, const SiteTerrain& terrain, const SiteFauna& fauna);

// One formation's rock, in the world, white for its material to colour
MeshData Rock(const Formation& formation, float strength, const SiteTerrain& terrain, const SitePlan& plan);

// The rhythm, 0 to 1
float Pulse(double seconds, float rhythm);

} // namespace Signs

} // namespace pred
