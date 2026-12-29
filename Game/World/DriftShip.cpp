#include "Game/World/DriftShip.h"

#include "Engine/Core/Loading.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/Vehicles.h"

#include <glm/geometric.hpp>

#include <algorithm>

namespace pred
{
std::vector<HullShell> DriftShells(const AdriftPlan& ship)
{
    std::vector<HullShell> shells;
    const ModelAsset whole = ship.Hull();
    for (const ModelPart& part : whole.parts)
    {
        if (!part.visible || part.name.starts_with("solid_"))
        {
            continue;
        }
        LoadingRest();
        const Material material = Vehicles::MaterialOf(part, part.color);
        const bool lamp = part.emissive > 0.0f;
        auto shell = std::find_if(shells.begin(), shells.end(), [&](const HullShell& other) { return other.lamp == lamp && Vehicles::SameMaterial(other.material, material); });
        if (shell == shells.end())
        {
            shells.push_back({material, MeshData{}, lamp});
            shell = shells.end() - 1;
        }
        shell->mesh.Append(whole.BuildPartMesh(part), whole.PartMatrixAt(part, nullptr, 0.0f));
    }
    return shells;
}
} // namespace pred
