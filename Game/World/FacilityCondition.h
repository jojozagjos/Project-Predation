#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

namespace pred
{
// What has become of a building, drawn in it
namespace FacilityCondition
{
void Dress(const FacilityLayout& layout, FacilityMap::Blueprint& out);

// A Patch's mesh (FacilityMap::Dressing::Form::Patch), a stain
MeshData StainMesh(float wide, float high, const glm::vec3& tint, float fade, uint32_t shape, float from = 0.0f);

// A mirror struck and cracked (a Patch on a mirror whose `from` is kCracked): its cracks, and the pieces gone out of it
inline constexpr float kCracked = 2.0f;
MeshData CrackMesh(float wide, float high, uint32_t shape);

// Ice along the foot of a wall (a Patch of frost)
MeshData DriftMesh(float wide, float high, uint32_t shape);

} // namespace FacilityCondition

} // namespace pred
