#include "Game/World/OutpostInteriors.h"

#include "Engine/Core/Denormals.h"
#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/FacilityMall.h"
#include "Game/World/SiteMap.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <thread>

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
    PrepareAhead();
}

void OutpostInteriors::PrepareAhead()
{
    const size_t most = std::clamp<size_t>(std::thread::hardware_concurrency() / 3, 1, 4);
    for (size_t i = m_next; i < std::min(m_next + most, m_entries.size()); ++i)
    {
        if (!m_entries[i].prepared.valid())
        {
            m_entries[i].prepared = LoadingThread(
                [layout = m_entries[i].plan.layout]
                {
                    FlushDenormals();
                    return FacilityMap::Prepare(layout);
                });
        }
    }
}

bool OutpostInteriors::BuildNext(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, WorldObjects::Placements& doors)
{
    if (Done())
    {
        return false;
    }
    const size_t index = m_next;
    PrepareAhead();
    const std::shared_ptr<FacilityMap::Prepared> prepared = LoadingAwait(m_entries[index].prepared);
    ++m_next;
    PrepareAhead();
    Entry& entry = m_entries[index];
    RemoveStandIn(scene, physics, entry);
    entry.map = std::make_unique<FacilityMap>();
    entry.map->Build(entry.plan.layout, entry.plan.layout.seed, scene, meshes, physics, lights, "outpost_b" + std::to_string(index) + "_", m_structure, prepared);
    // Nothing lying about in it to be had for nothing
    doors = WorldObjects::Placements{};
    doors.doors = entry.map->Placements().doors;
    m_ladders.insert(m_ladders.end(), entry.map->Ladders().begin(), entry.map->Ladders().end());
    m_seats.insert(m_seats.end(), entry.map->Seats().begin(), entry.map->Seats().end());
    for (FacilityMap::Lift shaft : entry.map->Lifts())
    {
        shaft.building = -1;
        shaft.lamp = SiteMap::AddLiftLamp(shaft, lights);
        m_lifts.push_back(shaft);
    }
    return true;
}

std::vector<WorldObjects::Placements> OutpostInteriors::Doors() const
{
    std::vector<WorldObjects::Placements> all;
    for (const Entry& entry : m_entries)
    {
        if (entry.map != nullptr)
        {
            all.emplace_back().doors = entry.map->Placements().doors;
        }
    }
    return all;
}

void OutpostInteriors::SetClocks(Scene& scene, float hour) const
{
    for (const Entry& entry : m_entries)
    {
        if (entry.map != nullptr)
        {
            entry.map->SetClocks(scene, hour);
        }
    }
}

// The building a window is in, `window` then its number there
FacilityMap* OutpostInteriors::MapOf(int& window) const
{
    for (const Entry& entry : m_entries)
    {
        const int here = entry.map != nullptr ? static_cast<int>(entry.map->Windows().size()) : 0;
        if (window >= 0 && window < here)
        {
            return entry.map.get();
        }
        window -= here;
    }
    return nullptr;
}

int OutpostInteriors::WindowCount() const
{
    int count = 0;
    for (const Entry& entry : m_entries)
    {
        count += entry.map != nullptr ? static_cast<int>(entry.map->Windows().size()) : 0;
    }
    return count;
}

const FacilityMap::Glass* OutpostInteriors::Window(int window) const
{
    const FacilityMap* in = MapOf(window);
    return in != nullptr ? &in->Windows()[static_cast<size_t>(window)] : nullptr;
}

int OutpostInteriors::WindowOf(BodyHandle body) const
{
    int before = 0;
    for (const Entry& entry : m_entries)
    {
        if (entry.map == nullptr || !body.IsValid())
        {
            continue;
        }
        if (const int found = entry.map->WindowOf(body); found >= 0)
        {
            return before + found;
        }
        before += static_cast<int>(entry.map->Windows().size());
    }
    return -1;
}

bool OutpostInteriors::BreakWindow(Scene& scene, PhysicsWorld& physics, int window, const glm::vec3& push)
{
    FacilityMap* in = MapOf(window);
    return in != nullptr && in->BreakWindow(scene, physics, window, push);
}

void OutpostInteriors::ShowGlassDown(Scene& scene, int window, float share, bool teeth)
{
    if (FacilityMap* in = MapOf(window))
    {
        in->ShowGlassDown(scene, window, share, teeth);
    }
}

void OutpostInteriors::FillOccluders(OcclusionBuffer& into, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye) const
{
    std::vector<const FacilityMap*> built;
    for (const Entry& entry : m_entries)
    {
        if (entry.map != nullptr)
        {
            built.push_back(entry.map.get());
        }
    }
    SiteMap::FillOccludersOf(built, into, view, projection, eye);
}

bool OutpostInteriors::BoxRound(const glm::vec3& at, glm::vec2& low, glm::vec2& high) const
{
    return std::any_of(m_entries.begin(), m_entries.end(), [&](const Entry& entry)
                       {
                           low = glm::vec2(entry.plan.box.x, entry.plan.box.y) - 1.0f;
                           high = glm::vec2(entry.plan.box.z, entry.plan.box.w) + 1.0f;
                           return at.x > low.x && at.x < high.x && at.z > low.y && at.z < high.y;
                       });
}

bool OutpostInteriors::Indoors(const glm::vec3& at) const
{
    return std::any_of(m_entries.begin(), m_entries.end(), [&](const Entry& entry)
                       {
                           if (at.x <= entry.plan.box.x || at.x >= entry.plan.box.z || at.z <= entry.plan.box.y || at.z >= entry.plan.box.w || at.y < entry.plan.floor - 0.5f || at.y > entry.plan.roof)
                           {
                               return false;
                           }
                           const FacilityLayout& layout = entry.plan.layout;
                           const glm::ivec2 cell(glm::floor(glm::vec2(at.x - layout.origin.x, at.z - layout.origin.z) / FacilityLayout::kCell));
                           const FacilityLayout::Cell here = layout.At(std::clamp(static_cast<int>(std::floor((at.y - layout.origin.y + 0.3f) / FacilityLayout::kStorey)), 0, layout.floors - 1), cell.x, cell.y);
                           return here != FacilityLayout::Cell::Solid && here != FacilityLayout::Cell::Outside;
                       });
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
    m_ladders.clear();
    m_lifts.clear();
    m_seats.clear();
    m_next = 0;
    m_planned = false;
}

} // namespace pred
