#include "Game/World/ScreenHousing.h"

#include "Engine/Render/Primitives.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cstdio>
#include <string>

namespace pred
{

namespace
{

// A box between two corners, added to the mesh.
void AddBox(MeshData& mesh, const glm::vec3& lo, const glm::vec3& hi)
{
    mesh.Append(Primitives::Box(hi - lo), glm::translate(glm::mat4(1.0f), (lo + hi) * 0.5f));
}

// A frame round an opening: four bars, the sides full height and the top and bottom between them, so no two overlap
// (overlapping faces in the same place flicker).
void AddRing(MeshData& mesh, const glm::vec2& opening, float side, float top, float bottom, float z0, float z1)
{
    const float x = opening.x * 0.5f;
    const float y = opening.y * 0.5f;
    AddBox(mesh, {-x - side, -y - bottom, z0}, {-x, y + top, z1});
    AddBox(mesh, {x, -y - bottom, z0}, {x + side, y + top, z1});
    AddBox(mesh, {-x, y, z0}, {x, y + top, z1});
    AddBox(mesh, {-x, -y - bottom, z0}, {x, -y, z1});
}

constexpr float kLip = 0.008f;     // the step down from the bezel to the glass
constexpr float kProud = 0.012f;   // how far the bezel stands in front of the glass
constexpr float kLipProud = 0.004f;

} // namespace

MeshData ScreenBezelMesh(const glm::vec2& size, const ScreenHousingStyle& style)
{
    MeshData mesh;
    // The lip: a narrow step just round the glass, lower than the bezel, so the glass sits down in the housing rather
    // than flush with its face.
    AddRing(mesh, size, kLip, kLip, kLip, -style.depth, kLipProud);
    // The bezel itself, round the lip.
    const glm::vec2 inner = size + glm::vec2(2.0f * kLip);
    const float side = std::max(style.border - kLip, 0.005f);
    const float chin = std::max(style.chin - kLip, 0.005f);
    AddRing(mesh, inner, side, side, chin, -style.depth, kProud);
    // Behind the glass, so nothing behind it shows through at its edges.
    AddBox(mesh, {-size.x * 0.5f, -size.y * 0.5f, -style.depth}, {size.x * 0.5f, size.y * 0.5f, -0.003f});
    // The case behind, a little smaller than the bezel: the depth a screen has seen from the side.
    const float top = size.y * 0.5f + style.border - 0.03f;
    const float bottom = -size.y * 0.5f - style.chin + 0.03f;
    const float across = size.x * 0.5f + style.border - 0.03f;
    AddBox(mesh, {-across, bottom, -style.depth - 0.03f}, {across, top, -style.depth});
    return mesh;
}

MeshData ScreenLightMesh(const glm::vec2& size, const ScreenHousingStyle& style)
{
    MeshData mesh;
    const float x = size.x * 0.5f + style.border - 0.05f;
    const float y = -size.y * 0.5f - style.chin * 0.5f;
    AddBox(mesh, {x - 0.009f, y - 0.0035f, kProud}, {x + 0.009f, y + 0.0035f, kProud + 0.003f});
    return mesh;
}

Material ScreenBezelMaterial()
{
    // Dark moulded casing, a little sheen on it.
    Material material = Material::Diffuse({0.045f, 0.047f, 0.052f}, 0.45f);
    material.weathering = 0.0f;
    return material;
}

Material ScreenLightMaterial()
{
    Material material = Material::Diffuse({0.1f, 0.6f, 0.25f}, 0.3f);
    material.emissive = {0.25f, 1.6f, 0.55f};
    material.weathering = 0.0f;
    return material;
}

void MakeScreenGlass(Material& picture, float roughness)
{
    // Smooth glass catches the lights in the room as a glint across its face, which is most of what tells a screen from a
    // lit panel.
    picture.roughness = roughness;
    picture.weathering = 0.0f;
}

Entity AddScreenHousing(Scene& scene, MeshLibrary& meshes, const Transform& picture, const glm::vec2& size,
                        const ScreenHousingStyle& style)
{
    // Meshes are named by size, so screens of the same size share one.
    char key[64];
    std::snprintf(key, sizeof(key), "screen_bezel_%dx%d_%d", static_cast<int>(size.x * 1000.0f), static_cast<int>(size.y * 1000.0f),
                  static_cast<int>(style.depth * 1000.0f));
    const Entity bezel = scene.CreateMeshEntity("screen_bezel", picture, meshes.Upload(ScreenBezelMesh(size, style), key),
                                                ScreenBezelMaterial());
    if (style.light)
    {
        const Entity light = scene.CreateMeshEntity("screen_light", picture,
                                                    meshes.Upload(ScreenLightMesh(size, style), std::string(key) + "_light"),
                                                    ScreenLightMaterial());
        if (MeshRenderer* renderer = scene.GetMeshRenderer(light))
        {
            renderer->castsShadow = false;
        }
    }
    return bezel;
}

} // namespace pred
