#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/SitePlan.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{
class SiteTerrain;

// The way in for vehicles: from a valley's end to the main building's door, and from there to the pad
namespace SiteRoad
{
// The site's roads, round what is built there; none where nobody drove
std::vector<SitePlan::Road> Plan(const SitePlan& plan, uint32_t seed);

// How far a point is from the middle of the nearest of them, less half its width
float From(const std::vector<SitePlan::Road>& roads, const glm::vec2& at);
} // namespace SiteRoad
} // namespace pred
