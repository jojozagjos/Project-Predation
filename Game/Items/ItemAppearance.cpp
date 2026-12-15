#include "Game/Items/ItemAppearance.h"

#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponDatabase.h"
#include "Game/World/PropKit.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>

#include <glm/glm.hpp>

namespace pred
{

namespace
{

// An item's model (PropKit: items.py), about its middle.
std::string ModelOf(const ItemDefinition& definition)
{
    return "item_" + definition.key;
}

// A device's screen: the middle of its case's top, a little proud of it, the whole of its picture on it.
MeshData ScreenMesh(const ItemDefinition& definition)
{
    MeshData mesh;
    const float w = definition.size.x * 0.43f;
    const float d = definition.size.z * 0.42f;
    const float y = definition.size.y * 0.5f + 0.002f;
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    mesh.vertices.push_back(MeshVertex{{-w, y, -d}, up, {0.02f, 0.02f}});
    mesh.vertices.push_back(MeshVertex{{w, y, -d}, up, {0.98f, 0.02f}});
    mesh.vertices.push_back(MeshVertex{{w, y, d}, up, {0.98f, 0.98f}});
    mesh.vertices.push_back(MeshVertex{{-w, y, d}, up, {0.02f, 0.98f}});
    mesh.indices = {0, 2, 1, 0, 3, 2};
    return mesh;
}

uint32_t Scaled(uint32_t colour, const glm::vec3& by)
{
    const auto part = [&](int shift, float k) { return static_cast<uint32_t>(std::lround(std::min(static_cast<float>((colour >> shift) & 0xffu) * k, 255.0f))) << shift; };
    return (colour & 0xff000000u) | part(0, by.r) | part(8, by.g) | part(16, by.b);
}

} // namespace

MeshData ItemMesh(const ItemDefinition& definition, const WeaponDatabase* weapons)
{
    if (PropKit::Has(ModelOf(definition)))
    {
        // All of it in one, what each part is made of in its colour alone.
        MeshData whole;
        for (const PropKit::Part& part : PropKit::Find(ModelOf(definition)))
        {
            MeshData piece = part.mesh;
            const glm::vec3 colour = part.kind == FacilityMap::Piece::Kind::Own ? definition.color : FacilityMap::PartMaterial(part.kind).baseColor;
            for (MeshVertex& vertex : piece.vertices)
            {
                vertex.color = Scaled(vertex.color, colour);
            }
            whole.Append(piece, glm::mat4(1.0f));
        }
        return whole;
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
    // Its model, each part in what it is made of. (A device's screen first: that is the one its picture is drawn on.)
    if (PropKit::Has(ModelOf(definition)))
    {
        if (!definition.device.empty())
        {
            parts.push_back({ScreenMesh(definition), ItemMaterial(definition), glm::mat4(1.0f)});
        }
        for (const PropKit::Part& part : PropKit::Find(ModelOf(definition)))
        {
            Material material = part.kind == FacilityMap::Piece::Kind::Own ? ItemMaterial(definition) : FacilityMap::PartMaterial(part.kind);
            material.surfaceOnThing = true;
            parts.push_back({part.mesh, material, glm::mat4(1.0f)});
        }
        return parts;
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
    // A device: its screen from its face, glowing by its picture.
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
