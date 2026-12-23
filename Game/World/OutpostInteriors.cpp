#include "Game/World/OutpostInteriors.h"

#include "Engine/Core/Denormals.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/FacilityMall.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <chrono>
#include <string>

namespace pred
{
void OutpostInteriors::Set(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, std::vector<Outpost::Layout::Building> buildings,
                           const glm::vec3& origin, uint32_t structure)
{
    Clear(scene, physics, lights);
    m_meshes = &meshes;
    m_structure = structure;
    m_planned = true;
    // The door shut in each, steel painted dark
    Material shut = Material::Diffuse({0.2f, 0.21f, 0.22f}, 0.45f);
    shut.metallic = 0.5f;
    for (size_t i = 0; i < buildings.size(); ++i)
    {
        Entry entry;
        entry.plan = std::move(buildings[i]);
        FacilityLayout& layout = entry.plan.layout;
        layout.origin += origin;
        entry.plan.box += glm::vec4(origin.x, origin.z, origin.x, origin.z);
        entry.plan.floor += origin.y;
        entry.plan.roof += origin.y;
        // Its lamps on circuits of their own
        for (FacilityLayout::Lamp& lamp : layout.lamps)
        {
            lamp.circuit += 5000 + 100 * static_cast<int>(i);
        }
        // Its stand-in
        const glm::vec4& box = entry.plan.box;
        const glm::vec3 size{box.z - box.x, entry.plan.roof - entry.plan.floor, box.w - box.y};
        Transform transform;
        transform.position = {(box.x + box.z) * 0.5f, (entry.plan.floor + entry.plan.roof) * 0.5f, (box.y + box.w) * 0.5f};
        MeshData shape;
        for (const FacilityMall::Part& part : FacilityMall::Parts(layout))
        {
            constexpr float kPast = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
            const glm::vec3 lo{layout.origin.x + static_cast<float>(part.cells.x) * FacilityLayout::kCell - kPast, entry.plan.floor, layout.origin.z + static_cast<float>(part.cells.y) * FacilityLayout::kCell - kPast};
            const glm::vec3 hi{layout.origin.x + static_cast<float>(part.cells.z) * FacilityLayout::kCell + kPast, entry.plan.floor + static_cast<float>(part.storeys) * FacilityLayout::kStorey,
                               layout.origin.z + static_cast<float>(part.cells.w) * FacilityLayout::kCell + kPast};
            shape.Append(Primitives::Box(hi - lo), glm::translate(glm::mat4(1.0f), (lo + hi) * 0.5f - transform.position));
        }
        const MeshHandle mesh = meshes.Upload(shape, "outpost_standin_" + std::to_string(i));
        m_meshHandles.push_back(mesh);
        entry.standIn = scene.CreateMeshEntity("outpost_standin", transform, mesh, FacilityMap::OutsideOf(layout.outside, FacilityMap::Piece::Kind::Cladding));
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entry.standIn))
        {
            renderer->levelGeometry = true;
            renderer->farVisible = true;
        }
        entry.body = physics.CreateBox(size * 0.5f, transform, BodyMotion::Static);
        physics.SetOverlapGroup(entry.body, structure);
        if (!layout.exits.empty())
        {
            const FacilityLayout::Exit& exit = layout.exits.front();
            const float wide = FacilitySpec::ExitWidth(exit);
            const float high = FacilitySpec::ExitHeight(exit);
            Transform door;
            door.position = FacilityMap::ExitOutside(layout, exit, 0.03f) + glm::vec3(0.0f, high * 0.5f, 0.0f);
            door.rotation = glm::angleAxis(exit.side < 2 ? glm::half_pi<float>() : 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
            const MeshHandle panel = meshes.Upload(Primitives::Box({wide, high, 0.04f}), "outpost_standin_door_" + std::to_string(i));
            m_meshHandles.push_back(panel);
            entry.door = scene.CreateMeshEntity("outpost_standin_door", door, panel, shut);
        }
        m_entries.push_back(std::move(entry));
    }
    PRED_LOG_INFO(Gameplay, "Outpost: {} buildings to go into", m_entries.size());
    for (const Entry& entry : m_entries)
    {
        const glm::vec3 door = entry.plan.layout.exits.empty() ? glm::vec3(0.0f) : FacilityMap::ExitOutside(entry.plan.layout, entry.plan.layout.exits.front(), 1.0f);
        PRED_LOG_INFO(Gameplay, "Outpost building at {:.0f} {:.0f} to {:.0f} {:.0f}, {} storeys, its way in at {:.1f} {:.1f} {:.1f} facing {}", entry.plan.box.x, entry.plan.box.y, entry.plan.box.z,
                      entry.plan.box.w, entry.plan.layout.floors, door.x, door.y, door.z, entry.plan.layout.exits.empty() ? -1 : entry.plan.layout.exits.front().side);
    }
    PrepareNext();
}

void OutpostInteriors::PrepareNext()
{
    if (Done())
    {
        return;
    }
    m_prepared = std::async(std::launch::async,
                            [layout = m_entries[m_next].plan.layout]
                            {
                                FlushDenormals();
                                return FacilityMap::Prepare(layout);
                            });
}

bool OutpostInteriors::Ready() const
{
    return m_prepared.valid() && m_prepared.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

bool OutpostInteriors::BuildNext(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, WorldObjects::Placements& doors)
{
    if (Done())
    {
        return false;
    }
    const size_t index = m_next++;
    Entry& entry = m_entries[index];
    RemoveStandIn(scene, physics, entry);
    entry.map = std::make_unique<FacilityMap>();
    entry.map->Build(entry.plan.layout, entry.plan.layout.seed, scene, meshes, physics, lights, "outpost_b" + std::to_string(index) + "_", m_structure,
                     m_prepared.valid() ? m_prepared.get() : FacilityMap::Prepare(entry.plan.layout));
    PrepareNext();
    // Only its doors
    doors = WorldObjects::Placements{};
    doors.doors = entry.map->Placements().doors;
    return true;
}

void OutpostInteriors::RemoveStandIn(Scene& scene, PhysicsWorld& physics, Entry& entry)
{
    scene.Destroy(entry.standIn);
    scene.Destroy(entry.door);
    if (entry.body.IsValid())
    {
        physics.DestroyBody(entry.body);
    }
    entry.standIn = Entity{};
    entry.door = Entity{};
    entry.body = BodyHandle{};
}

std::vector<std::pair<glm::vec3, glm::vec3>> OutpostInteriors::Mirrors() const
{
    std::vector<std::pair<glm::vec3, glm::vec3>> all;
    for (const Entry& entry : m_entries)
    {
        if (entry.map != nullptr)
        {
            all.insert(all.end(), entry.map->Mirrors().begin(), entry.map->Mirrors().end());
        }
    }
    return all;
}

void OutpostInteriors::Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights)
{
    if (m_prepared.valid())
    {
        m_prepared.get();
    }
    // The last built first
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        if (it->map != nullptr)
        {
            it->map->Clear(scene, physics, lights);
        }
        RemoveStandIn(scene, physics, *it);
    }
    m_entries.clear();
    if (m_meshes != nullptr)
    {
        for (const MeshHandle mesh : m_meshHandles)
        {
            m_meshes->Release(mesh);
        }
    }
    m_meshHandles.clear();
    m_next = 0;
    m_planned = false;
}

} // namespace pred
