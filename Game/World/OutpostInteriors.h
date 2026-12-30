#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/OcclusionBuffer.h"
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

    bool Planned() const { return m_planned; }
    bool Done() const { return m_next >= m_entries.size(); }
    size_t Count() const { return m_entries.size(); }
    // The doors of those built
    std::vector<WorldObjects::Placements> Doors() const;
    // Its mirrors: the middle of each and the way it faces
    std::vector<std::pair<glm::vec3, glm::vec3>> Mirrors() const;
    // What the crew can use in those built, one building's after another's
    const std::vector<Ladder>& Ladders() const { return m_ladders; }
    const std::vector<FacilityMap::Lift>& Lifts() const { return m_lifts; }
    const std::vector<FacilityMap::Blueprint::Seat>& Seats() const { return m_seats; }
    void SetClocks(Scene& scene, float hour) const;
    // Their windows, counted through all of them (SiteMap's)
    int WindowCount() const;
    const FacilityMap::Glass* Window(int window) const;
    int WindowOf(BodyHandle body) const;
    bool BreakWindow(Scene& scene, PhysicsWorld& physics, int window, const glm::vec3& push);
    void ShowGlassDown(Scene& scene, int window, float share, bool teeth = true);
    // The walls and floors that hide the most from the eye
    void FillOccluders(OcclusionBuffer& into, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye) const;
    // Under one of their roofs
    bool Indoors(const glm::vec3& at) const;
    // The ground plan of the building it is in or over
    bool BoxRound(const glm::vec3& at, glm::vec2& low, glm::vec2& high) const;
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
        std::future<std::shared_ptr<FacilityMap::Prepared>> prepared;
    };
    FacilityMap* MapOf(int& window) const;
    void RemoveStandIn(Scene& scene, PhysicsWorld& physics, Entry& entry);

    // The next few worked out on other threads
    void PrepareAhead();

    std::vector<Entry> m_entries;
    size_t m_next = 0;
    uint32_t m_structure = 0;
    MeshLibrary* m_meshes = nullptr;
    std::vector<MeshHandle> m_meshHandles;
    std::vector<Ladder> m_ladders;
    std::vector<FacilityMap::Lift> m_lifts;
    std::vector<FacilityMap::Blueprint::Seat> m_seats;
    bool m_planned = false;
};

} // namespace pred
