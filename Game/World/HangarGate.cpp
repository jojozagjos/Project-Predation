#include "Game/World/HangarGate.h"

#include "Game/World/FacilityMap.h"
#include "Game/World/PropKit.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

namespace pred
{
void HangarGate::Build(Scene& scene, MeshLibrary& meshes, const std::string& model, const glm::vec3& sill, float out, float wide)
{
    Clear(scene);
    m_sill = sill;
    m_out = out;
    m_wide = wide;
    const std::vector<PropKit::Part>& parts = PropKit::Find(model);
    for (const int side : {-1, 1})
    {
        for (int place = 0; place < 2; ++place)
        {
            for (size_t k = 0; k < parts.size(); ++k)
            {
                const Entity entity = scene.CreateMeshEntity("hangar_gate", Transform{}, meshes.Upload(parts[k].mesh, model + "_" + std::to_string(k)), FacilityMap::PartMaterial(parts[k].kind));
                m_leaves.push_back({entity, side, place});
            }
        }
    }
    m_open = -1.0f;
    Set(scene, 0.0f);
}

void HangarGate::Clear(Scene& scene)
{
    for (const Leaf& leaf : m_leaves)
    {
        scene.Destroy(leaf.entity);
    }
    m_leaves.clear();
}

void HangarGate::Set(Scene& scene, float open, const glm::vec3& off)
{
    if (open == m_open && off == m_off)
    {
        return;
    }
    m_open = open;
    m_off = off;
    const float leaf = m_wide * 0.25f;
    for (const Leaf& one : m_leaves)
    {
        if (Transform* transform = scene.GetTransform(one.entity))
        {
            const float along = leaf * (static_cast<float>(one.place) + 0.5f + open * static_cast<float>(2 - one.place));
            transform->position = m_sill + off + glm::vec3(static_cast<float>(one.side) * along, 0.0f, m_out * (one.place == 0 ? 0.95f : 1.85f));
            transform->rotation = glm::angleAxis(m_out > 0.0f ? 0.0f : glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
        }
    }
}

void HangarGate::SetHeld(Scene& scene, bool held)
{
    for (const Leaf& leaf : m_leaves)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(leaf.entity))
        {
            renderer->held = held;
        }
    }
}
} // namespace pred
