#pragma once

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"

#include <vector>

namespace pred
{
struct AdriftPlan;

// The hull of a ship left drifting as she is drawn from far off, in her own frame
struct HullShell
{
    Material material;
    MeshData mesh;
    bool lamp = false;
};
std::vector<HullShell> DriftShells(const AdriftPlan& ship);
} // namespace pred
