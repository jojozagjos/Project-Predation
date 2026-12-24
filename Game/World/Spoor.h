#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{
struct SitePlan;
struct SiteFauna;
class SiteTerrain;

// The marks what lives at a site leaves
namespace Spoor
{
// The marks, in two meshes in the world
struct Marks
{
    MeshData stains;
    MeshData solid;
    // Where each foot of what walked here came down, and which way it was going
    struct Step
    {
        glm::vec2 at{0.0f};
        glm::vec2 way{0.0f, -1.0f};
        bool left = false;
    };
    std::vector<Step> steps;
};
// `covered` says whether anything stands on the ground at a point
Marks Make(uint32_t seed, const SitePlan& plan, const SiteTerrain& terrain, const SiteFauna& fauna,
           const std::function<glm::vec3(float, float)>& groundTint, const std::function<bool(float, float)>& covered = {});

} // namespace Spoor

} // namespace pred
