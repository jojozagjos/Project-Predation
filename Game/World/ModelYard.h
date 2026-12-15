#pragma once

#include <glm/vec3.hpp>

#include <string>
#include <utility>
#include <vector>

namespace pred
{

class ItemDatabase;
class MeshLibrary;
class PhysicsWorld;
class Scene;
class TextureLibrary;
class WeaponDatabase;

// Every model in the game laid out in rows beside the test map, each with its name on a board in front of it.
namespace ModelYard
{

// The edge of the test map it is walked onto from, and the first row's end.
inline constexpr float kWest = 45.0f;
inline constexpr float kFirst = 38.0f;

void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, TextureLibrary* textures, const ItemDatabase& items, const WeaponDatabase& weapons);

// Where each one is: the middle of its foot. Empty until it is built.
struct Place
{
    std::string name;
    glm::vec3 at{0.0f};
    glm::vec3 size{1.0f};
};
const std::vector<Place>& Places();

} // namespace ModelYard

} // namespace pred
