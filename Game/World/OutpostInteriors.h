#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/LevelLights.h"
#include "Game/World/Outpost.h"
#include "Game/World/WorldObjects.h"

#include <glm/vec3.hpp>

#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <utility>
#include <vector>

namespace pred
{
// The buildings at an outpost to be gone into (Outpost::Layout::buildings)
class OutpostInteriors
{
public:
    // Its buildings, planned in the ship's frame, put in the world at `origin` (ShipSpec::kOrigin)
    void Set(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, std::vector<Outpost::Layout::Building> buildings,
             const glm::vec3& origin, uint32_t structure);
    // The next not yet built built, its stand-in gone
    bool BuildNext(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, WorldObjects::Placements& doors);
    void Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights);

    // Whether the next is worked out, for BuildNext not to wait on it
    bool Ready() const;
    bool Planned() const { return m_planned; }
    bool Done() const { return m_next >= m_entries.size(); }
    size_t Count() const { return m_entries.size(); }
    // Its mirrors: the middle of each and the way it faces
    std::vector<std::pair<glm::vec3, glm::vec3>> Mirrors() const;
    // Its buildings as planned, in the world
    const FacilityLayout& Layout(size_t index) const { return m_entries[index].plan.layout; }

private:
    struct Entry
    {
        Outpost::Layout::Building plan;
        Entity standIn;
        Entity door;
        BodyHandle body;
        std::unique_ptr<FacilityMap> map;
    };
    void RemoveStandIn(Scene& scene, PhysicsWorld& physics, Entry& entry);

    void PrepareNext();

    std::vector<Entry> m_entries;
    std::future<std::shared_ptr<FacilityMap::Prepared>> m_prepared; // the next one's
    size_t m_next = 0;
    uint32_t m_structure = 0;
    MeshLibrary* m_meshes = nullptr;
    std::vector<MeshHandle> m_meshHandles;
    bool m_planned = false;
};

} // namespace pred
