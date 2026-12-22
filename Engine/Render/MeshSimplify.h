#pragma once

#include "Engine/Render/Mesh.h"

#include <cstdint>
#include <vector>

namespace pred
{
// Fewer triangles for the same shape
MeshData SimplifyMesh(const MeshData& mesh, size_t targetTriangles, float maxError, std::vector<uint32_t>& kept);

// The largest joined piece of a mesh, without the scraps standing off it
MeshData LargestPiece(const MeshData& mesh);

} // namespace pred
