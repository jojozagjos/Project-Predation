#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"

#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{
namespace Outpost
{
// One thing standing about at an outpost: a prop (PropKit) by name, or something growing ("tree", "dead tree", "shrub", "grass")
struct Standing
{
    std::string name;
    glm::vec3 at{0.0f}; // in the ship's frame
    float yaw = 0.0f;   // degrees about up
    float tip = 0.0f;   // then its +z down by that many
    bool solid = true;
    bool shaped = false; // solid as it is shaped, to be got into, not a box round it
    glm::vec3 tint{1.0f}; // its paint's colour, or as it is made
    float size = 1.0f;
    float along = 1.0f; // stretched that much along its own x
    int variant = 0;
};

// What trees do in the ground of the world it is on
enum class Trees : uint8_t
{
    Any,
    Firs,      // where it is cold
    Broadleaf, // where it is hot
    None       // where nothing grows of itself: bushes in the beds
};

// One of them as it is drawn, where it stands
std::vector<std::pair<Material, MeshData>> PartsOf(const Standing& thing, const glm::vec3& growth);
} // namespace Outpost

// Those of an outpost, drawn in batches
class OutpostProps
{
public:
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld* physics, const std::vector<Outpost::Standing>& things, const glm::vec3& growth, Outpost::Trees trees, const glm::vec3& origin, uint32_t structure);
    void Clear(Scene& scene, PhysicsWorld* physics);
    void SetHidden(Scene& scene, bool hidden);
    bool Built() const { return !m_entities.empty(); }

private:
    std::vector<Entity> m_entities;
    std::vector<BodyHandle> m_bodies;
    std::vector<MeshHandle> m_meshHandles;
    MeshLibrary* m_meshes = nullptr;
    bool m_hidden = false;
    int m_number = 0;
};

} // namespace pred
