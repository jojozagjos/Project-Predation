#pragma once

#include "Engine/Render/Mesh.h"

#include <cstdint>
#include <vector>

namespace pred
{
// Fewer triangles for the same shape
MeshData SimplifyMesh(const MeshData& mesh, size_t targetTriangles, float maxError, std::vector<uint32_t>& kept);

} // namespace pred
