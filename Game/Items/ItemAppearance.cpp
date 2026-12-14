#include "Game/Items/ItemAppearance.h"

#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponDatabase.h"

#include <cmath>
#include <map>
#include <string>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace pred
{

namespace
{

// A device: a case lying flat, its screen on its top face mapped to the whole of its texture, every other face mapped to
// the texture's corner, which is painted the case's colour; and a grip under the tracker, held like a pistol.
MeshData DeviceMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 size = definition.size;
    const auto caseUv = [](MeshData piece)
    {
        for (MeshVertex& vertex : piece.vertices)
        {
            vertex.uv = {0.004f, 0.004f};
        }
        return piece;
    };
    mesh.Append(caseUv(Primitives::Box(size)), glm::mat4(1.0f));
    // The screen: a little proud of the top, inset from its edges.
    const float w = size.x * 0.43f;
    const float d = size.z * 0.42f;
    const float y = size.y * 0.5f + 0.002f;
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    mesh.vertices.push_back(MeshVertex{{-w, y, -d}, up, {0.02f, 0.02f}});
    mesh.vertices.push_back(MeshVertex{{w, y, -d}, up, {0.98f, 0.02f}});
    mesh.vertices.push_back(MeshVertex{{w, y, d}, up, {0.98f, 0.98f}});
    mesh.vertices.push_back(MeshVertex{{-w, y, d}, up, {0.02f, 0.98f}});
    mesh.indices.insert(mesh.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
    if (definition.device == "finder")
    {
        // A grip under it, and its aerial up out of its far end.
        const glm::vec3 grip{size.x * 0.28f, size.x * 0.75f, size.z * 0.34f};
        mesh.Append(caseUv(Primitives::Box(grip)),
                    glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -size.y * 0.5f - grip.y * 0.45f, size.z * 0.12f)) *
                        glm::mat4_cast(glm::angleAxis(glm::radians(-18.0f), glm::vec3(1.0f, 0.0f, 0.0f))));
        mesh.Append(caseUv(Primitives::Box({0.008f, 0.008f, 0.22f})), glm::translate(glm::mat4(1.0f), glm::vec3(size.x * 0.32f, size.y * 0.3f, -size.z * 0.5f - 0.1f)));
    }
    if (definition.device == "tracker")
    {
        const glm::vec3 grip{size.x * 0.28f, size.x * 0.75f, size.z * 0.34f};
        mesh.Append(caseUv(Primitives::Box(grip)),
                    glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -size.y * 0.5f - grip.y * 0.45f, size.z * 0.12f)) *
                        glm::mat4_cast(glm::angleAxis(glm::radians(-18.0f), glm::vec3(1.0f, 0.0f, 0.0f))));
    }
    return mesh;
}

// A box `size` with its middle at `at`, added to `mesh`.
void AddBox(MeshData& mesh, const glm::vec3& size, const glm::vec3& at)
{
    mesh.Append(Primitives::Box(size), glm::translate(glm::mat4(1.0f), at));
}

// The tools (Phase 5), each within its size: a multitool -- two handles side by side and the pliers' jaws out of the front; a circuit
// tester -- its case, the screen proud of its top, and its two probes out of the front.
MeshData ToolMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 size = definition.size;
    if (definition.key == "multitool")
    {
        const float handle = size.z * 0.68f;
        AddBox(mesh, {size.x * 0.46f, size.y, handle}, {size.x * 0.26f, 0.0f, size.z * 0.5f - handle * 0.5f});
        AddBox(mesh, {size.x * 0.46f, size.y, handle}, {-size.x * 0.26f, 0.0f, size.z * 0.5f - handle * 0.5f});
        const float jaw = size.z - handle;
        AddBox(mesh, {size.x * 0.22f, size.y * 0.7f, jaw}, {size.x * 0.12f, 0.0f, -size.z * 0.5f + jaw * 0.5f});
        AddBox(mesh, {size.x * 0.22f, size.y * 0.7f, jaw}, {-size.x * 0.12f, 0.0f, -size.z * 0.5f + jaw * 0.5f});
        return mesh;
    }
    const float body = size.z * 0.7f;
    AddBox(mesh, {size.x, size.y, body}, {0.0f, 0.0f, size.z * 0.5f - body * 0.5f});
    AddBox(mesh, {size.x * 0.7f, 0.004f, body * 0.34f}, {0.0f, size.y * 0.5f + 0.002f, size.z * 0.5f - body * 0.3f});
    const float probe = size.z - body;
    AddBox(mesh, {0.006f, 0.006f, probe}, {size.x * 0.28f, 0.0f, -size.z * 0.5f + probe * 0.5f});
    AddBox(mesh, {0.006f, 0.006f, probe}, {-size.x * 0.28f, 0.0f, -size.z * 0.5f + probe * 0.5f});
    return mesh;
}

// A survey marker, folded (Phase 6), lying along its length (z): its stake, its head at one end, the collar and its three legs
// folded along the stake.
MeshData MarkerMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const glm::vec3 size = definition.size;
    const float head = 0.12f;
    AddBox(mesh, {0.034f, 0.034f, size.z - head}, {0.0f, 0.0f, -head * 0.5f});
    AddBox(mesh, {size.x, size.y * 0.85f, head}, {0.0f, 0.0f, size.z * 0.5f - head * 0.5f});
    AddBox(mesh, {0.075f, 0.075f, 0.055f}, {0.0f, 0.0f, size.z * 0.5f - head - 0.25f});
    for (int leg = 0; leg < 3; ++leg)
    {
        const float angle = static_cast<float>(leg) * 2.0944f;
        AddBox(mesh, {0.022f, 0.022f, 0.74f}, {std::sin(angle) * 0.042f, std::cos(angle) * 0.042f, size.z * 0.5f - head - 0.25f - 0.37f});
    }
    return mesh;
}

// A medical kit: a case standing on its edge as it is carried by the handle along its top, its corners cut, the line where it opens
// round its middle, two catches, and a red cross on each face. Its colours on its corners, over a white material.
MeshData MedkitMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const auto add = [&mesh](const glm::vec3& size, const glm::vec3& at, uint32_t colour)
    {
        MeshData piece = Primitives::Box(size);
        for (MeshVertex& vertex : piece.vertices)
        {
            vertex.color = colour;
        }
        mesh.Append(piece, glm::translate(glm::mat4(1.0f), at));
    };
    constexpr uint32_t kCase = 0xFFFFFFFFu;
    constexpr uint32_t kDark = 0xFF2E2A28u;
    constexpr uint32_t kRed = 0xFF1C1CB4u;
    const glm::vec3 size = definition.size;
    // (The case two boxes crossed, so its corners are stepped in; the handle takes the top of its height.)
    const float tall = size.z - 0.032f;
    const float z = 0.016f;
    const float half = size.y * 0.5f - 0.004f;
    for (const float side : {-1.0f, 1.0f})
    {
        add({size.x, half - 0.002f, tall - 0.024f}, {0.0f, side * (half * 0.5f + 0.001f), z}, kCase);
        add({size.x - 0.024f, half - 0.002f, tall}, {0.0f, side * (half * 0.5f + 0.001f), z}, kCase);
        // (The cross, and its raised panel.)
        add({size.x - 0.06f, 0.003f, tall - 0.04f}, {0.0f, side * (half + 0.0005f), z}, kCase);
        add({0.078f, 0.003f, 0.026f}, {0.0f, side * (half + 0.0022f), z}, kRed);
        add({0.026f, 0.003f, 0.078f}, {0.0f, side * (half + 0.0022f), z}, kRed);
        // (A catch on the top edge, either side of the handle.)
        add({0.026f, 0.034f, 0.008f}, {side * size.x * 0.36f, 0.0f, z - tall * 0.5f - 0.002f}, kDark);
        // (The handle's posts.)
        add({0.012f, 0.02f, 0.026f}, {side * 0.05f, 0.0f, z - tall * 0.5f - 0.012f}, kDark);
    }
    add({size.x - 0.01f, 0.006f, tall - 0.01f}, {0.0f, 0.0f, z}, kDark);
    add({0.112f, 0.022f, 0.012f}, {0.0f, 0.0f, z - tall * 0.5f - 0.026f}, kDark);
    return mesh;
}

} // namespace

MeshData ItemMesh(const ItemDefinition& definition, const WeaponDatabase* weapons)
{
    if (definition.key == "multitool" || definition.key == "circuit_tester")
    {
        return ToolMesh(definition);
    }
    if (definition.key == "medkit")
    {
        return MedkitMesh(definition);
    }
    if (definition.key == "survey_marker")
    {
        return MarkerMesh(definition);
    }
    if (!definition.device.empty())
    {
        return DeviceMesh(definition);
    }
    if (weapons != nullptr)
    {
        if (const WeaponDefinition* weapon = weapons->Get(weapons->ForItem(definition.key)))
        {
            // The real model, magazine included, so a dropped rifle and its inventory icon are the
            // same object the player was just holding.
            return BuildWeaponVisual(*weapon).Combined();
        }
    }

    switch (definition.shape)
    {
    case ItemShape::Cylinder:
        return Primitives::Cylinder(definition.size.x * 0.5f, definition.size.y, 16);
    case ItemShape::Sphere:
        return Primitives::Sphere(definition.size.x * 0.5f, 16, 12);
    case ItemShape::Box:
    default:
        return Primitives::Box(definition.size);
    }
}

std::vector<ItemPart> ItemParts(const ItemDefinition& definition, const WeaponDatabase* weapons,
                                TextureLibrary* textures)
{
    std::vector<ItemPart> parts;
    if (weapons != nullptr)
    {
        if (const WeaponDefinition* weapon = weapons->Get(weapons->ForItem(definition.key)))
        {
            WeaponVisual visual = BuildWeaponVisual(*weapon, textures);
            parts.reserve(visual.parts.size());
            for (WeaponVisual::Part& part : visual.parts)
            {
                parts.push_back({std::move(part.mesh), part.material, part.rest});
            }
            if (!parts.empty())
            {
                return parts;
            }
        }
    }
    parts.push_back({ItemMesh(definition, nullptr), ItemMaterial(definition), glm::mat4(1.0f)});
    return parts;
}

namespace
{

std::map<std::string, TextureHandle>& DeviceFaces()
{
    static std::map<std::string, TextureHandle> faces;
    return faces;
}

} // namespace

void SetDeviceFace(const std::string& device, TextureHandle face)
{
    DeviceFaces()[device] = face;
}

Material ItemMaterial(const ItemDefinition& definition)
{
    Material material;
    material.baseColor = definition.color;
    material.roughness = definition.roughness;
    material.metallic = definition.metallic;
    material.emissive = definition.color * definition.emissive;
    // A device: its case and its screen both from its face, the screen glowing by its picture.
    if (!definition.device.empty())
    {
        const auto found = DeviceFaces().find(definition.device);
        if (found != DeviceFaces().end() && found->second.IsValid())
        {
            material.baseColor = glm::vec3(1.0f);
            material.baseColorTexture = found->second;
            material.emissive = glm::vec3(1.1f);
            material.emissiveTextured = true;
        }
    }
    return material;
}

} // namespace pred
