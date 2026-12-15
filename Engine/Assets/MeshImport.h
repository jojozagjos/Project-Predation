#pragma once

#include "Engine/Render/Mesh.h"

#include <filesystem>

namespace pred
{
// Reads a Wavefront OBJ into engine geometry
bool LoadObjMesh(const std::filesystem::path& file, MeshData& out);

// Scales and centres geometry so it fits inside a box of `targetSize` metres
float NormalizeMeshScale(MeshData& mesh, float targetSize);

} // namespace pred
