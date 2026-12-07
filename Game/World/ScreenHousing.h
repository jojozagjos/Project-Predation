#pragma once

// The case a screen sits in, shared by every screen in the game so they all look like screens and improve together
// (you, 2026-12-07: "make them look more like a screen"). A flat glowing panel on a wall reads as a painted rectangle;
// what makes a screen read as one is its housing -- a bezel standing proud of the glass, a lip stepping down into it, a
// case with some depth behind, and a small status light -- and glass that catches the room's light.
//
// Everything here is in the picture's own frame: the picture lies at z = 0, facing +z, `size` metres across and high.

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
    float chin = 0.065f;   // the bezel under it: a little deeper, where the status light is
    float depth = 0.045f;  // how far the case goes back behind the glass
    bool light = true;     // the status light on the chin
};

// The bezel, its lip and the case behind it, as one mesh.
MeshData ScreenBezelMesh(const glm::vec2& size, const ScreenHousingStyle& style = {});
// The status light: a small lens on the chin, to the right.
MeshData ScreenLightMesh(const glm::vec2& size, const ScreenHousingStyle& style = {});
Material ScreenBezelMaterial();
Material ScreenLightMaterial();
// The glass the picture is behind: smooth, so the room's lights glint on it.
void MakeScreenGlass(Material& picture, float roughness = 0.22f);

// The housing put in the scene round a picture standing at `picture` (its +z the way the picture faces). Returns the
// bezel's entity; the light, when there is one, is a second entity beside it. Neither needs anything after: a screen's
// housing lasts as long as its screen.
Entity AddScreenHousing(Scene& scene, MeshLibrary& meshes, const Transform& picture, const glm::vec2& size,
                        const ScreenHousingStyle& style = {});

} // namespace pred
