#pragma once

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"

#include <glm/vec2.hpp>

namespace pred
{
class MeshLibrary;

struct ScreenHousingStyle
{
    float border = 0.045f; // the bezel round the glass, each side
    float chin = 0.065f;   // the bezel under it
    float depth = 0.045f;  // how far the case goes back behind the glass
    bool light = true;     // the status light on the chin
};

// The bezel, its lip and the case behind it, as one mesh
MeshData ScreenBezelMesh(const glm::vec2& size, const ScreenHousingStyle& style = {});
// The status light
MeshData ScreenLightMesh(const glm::vec2& size, const ScreenHousingStyle& style = {});
Material ScreenBezelMaterial();
Material ScreenLightMaterial();
// The glass the picture is behind
void MakeScreenGlass(Material& picture, float roughness = 0.22f);

Entity AddScreenHousing(Scene& scene, MeshLibrary& meshes, const Transform& picture, const glm::vec2& size,
                        const ScreenHousingStyle& style = {});

} // namespace pred
