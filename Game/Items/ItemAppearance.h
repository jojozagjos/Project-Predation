#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Items/ItemDatabase.h"

namespace pred
{
class TextureLibrary;
class WeaponDatabase;

// What an item looks like, derived from its data entry
MeshData ItemMesh(const ItemDefinition& definition, const WeaponDatabase* weapons = nullptr);
Material ItemMaterial(const ItemDefinition& definition);
// How wide and high a device's screen is
glm::vec2 ScreenSize(const ItemDefinition& definition);
// A device's screen as it looks when nobody is holding it
void SetDeviceFace(const std::string& device, TextureHandle face);

// The same item as the parts it is made of, each with its own material and its own place
struct ItemPart
{
    MeshData mesh;
    Material material;
    glm::mat4 transform{1.0f};
    // What it moves as while the item is used, about where
    std::string moves;
    glm::vec3 pivot{0.0f};
    // It is what lights up on the item
    bool glows = false;
};
std::vector<ItemPart> ItemParts(const ItemDefinition& definition, const WeaponDatabase* weapons,
                                TextureLibrary* textures);

} // namespace pred
