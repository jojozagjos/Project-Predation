#include "Game/World/WorldObjects.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/PropKit.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/ItemAppearance.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/Weapons/WeaponDatabase.h"
#include "Game/World/TestMap.h"
#include "Game/World/LabMap.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace pred
{
namespace
{
// A vent's hatch
const Material kHatchMaterial = Material::Metal({0.58f, 0.6f, 0.61f}, 0.55f);

Transform MakeTransform(const glm::vec3& position, float yaw)
{
    Transform transform;
    transform.position = position;
    transform.rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    return transform;
}

} // namespace

bool WorldObjects::Door::IsOpen() const
{
    return std::abs(angle - closedYaw) > std::abs(openYaw - closedYaw) * 0.5f;
}

bool WorldObjects::Door::IsMoving() const
{
    return std::abs(target - angle) > 1e-3f;
}

namespace
{
// Part of the level, for the lamps' kept shadows (see MeshRenderer::levelGeometry)
void MarkLevel(Scene& scene, Entity entity)
{
    if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
    {
        renderer->levelGeometry = true;
    }
}

// What stands indoors, to an eye outside
void SeenFromOutside(Scene& scene, const std::vector<Entity>& parts)
{
    for (const Entity part : parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->outdoorDistance = FacilityMap::kSeenIndoors;
        }
    }
}

// A model's parts in the world (PropKit, doors.py), one entity each, all at `at`
std::vector<Entity> DrawModel(Scene& scene, MeshLibrary& meshes, const std::string& model, const Transform& at, const glm::mat4& fit, const std::string& name)
{
    std::vector<Entity> made;
    int n = 0;
    for (const PropKit::Part& part : PropKit::Find(model))
    {
        MeshData mesh;
        mesh.Append(part.mesh, fit);
        const bool glass = part.kind == FacilityMap::Piece::Kind::Glass;
        Material material = FacilityMap::PartMaterial(part.kind);
        material.surfaceOnThing = true;
        const Entity entity = scene.CreateMeshEntity(name, at, meshes.Upload(mesh, name + "_" + std::to_string(n++)), material);
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->levelGeometry = true;
            renderer->castsShadow = !glass;
        }
        made.push_back(entity);
    }
    if (made.empty()) // the model is missing
    {
        const MeshData box = Primitives::Box(glm::vec3(0.3f));
        made.push_back(scene.CreateMeshEntity(name, at, meshes.Upload(box, name + "_missing"), FacilityMap::PartMaterial(FacilityMap::Piece::Kind::Enamel)));
    }
    return made;
}

} // namespace

namespace
{
// How far a roller shutter has rolled up, 0 to 1
float Rolled(const WorldObjects::Door& door, float angle)
{
    const float span = door.openYaw - door.closedYaw;
    return std::abs(span) > 1.0e-4f ? std::clamp((angle - door.closedYaw) / span, 0.0f, 1.0f) : 0.0f;
}

// How far a pressure door has slid into its wall
float SlidBy(const WorldObjects::Door& door, float angle)
{
    return Rolled(door, angle) * door.panelOffset.x * 2.0f * 0.9f;
}

} // namespace

Transform WorldObjects::DoorBodyTransform(const Door& door)
{
    Transform transform = DoorPanelTransform(door, door.angle);
    if (door.rollUp)
    {
        const float high = door.panelOffset.y * 2.0f;
        transform.scale = glm::vec3(1.0f);
        transform.position = door.hinge + transform.rotation * glm::vec3(door.panelOffset.x, 0.0f, door.panelOffset.z) +
                             glm::vec3(0.0f, door.panelOffset.y + Rolled(door, door.angle) * high, 0.0f);
    }
    return transform;
}

Transform WorldObjects::DoorPanelTransform(const Door& door, float angle)
{
    // A roller shutter
    if (door.rollUp)
    {
        const float high = door.panelOffset.y * 2.0f;
        const float shown = 1.0f - 0.94f * Rolled(door, angle);
        Transform transform;
        transform.rotation = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
        transform.position = door.hinge + transform.rotation * glm::vec3(door.panelOffset.x, 0.0f, door.panelOffset.z) +
                             glm::vec3(0.0f, high - high * shown * 0.5f, 0.0f);
        transform.scale = glm::vec3(1.0f, shown, 1.0f);
        return transform;
    }
    // A pressure door
    if (door.slides)
    {
        Transform transform;
        transform.rotation = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
        transform.position = door.hinge + transform.rotation * (door.panelOffset - glm::vec3(SlidBy(door, angle), 0.0f, 0.0f));
        return transform;
    }
    const glm::quat rotation = door.flat ? door.flatTurn * glm::angleAxis(angle, glm::vec3(0.0f, 1.0f, 0.0f))
                                         : glm::angleAxis(angle, glm::vec3(0.0f, 1.0f, 0.0f));
    Transform transform;
    transform.rotation = rotation;
    transform.position = door.hinge + rotation * door.panelOffset;
    return transform;
}

int WorldObjects::AddDoor(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                          InteractionSystem& interactions, const glm::vec3& hinge, float closedYaw,
                          float openYaw, const glm::vec3& panelSize, const std::string& name,
                          bool registerInteractable, const std::string& model, const MeshData* shape)
{
    Door door;
    door.hinge = hinge;
    door.closedYaw = closedYaw;
    door.openYaw = openYaw;
    door.angle = door.was = door.shown = door.put = closedYaw;
    door.target = closedYaw;
    // Hinge at one edge
    door.panelOffset = glm::vec3(panelSize.x * 0.5f, panelSize.y * 0.5f, 0.0f);

    // Drawn as its model, made to fit it across and up, or as the shape given
    const Transform transform = DoorPanelTransform(door, door.angle);
    if (shape != nullptr)
    {
        door.entity = scene.CreateMeshEntity(name, transform, meshes.Upload(*shape, name + "_panel"), kHatchMaterial);
        MarkLevel(scene, door.entity);
    }
    else
    {
        glm::vec3 lo{0.0f};
        glm::vec3 hi{0.0f};
        for (const PropKit::Part& part : PropKit::Find(model))
        {
            // Its own size, not what stands out from it
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                lo = glm::min(lo, vertex.position);
                hi = glm::max(hi, vertex.position);
            }
        }
        // A little over the size of its panel
        const bool fits = model == "locker_door" || model == "door_shutter" || model == "stall_door" || model == "shower_door";
        const float across = fits ? 1.0f : (panelSize.x + 0.02f) / 1.2f;
        const float up = fits ? 1.0f : (panelSize.y + 0.01f) / std::max(hi.y, 0.1f);
        const glm::mat4 fit = glm::scale(glm::translate(glm::mat4(1.0f), {0.0f, -panelSize.y * 0.5f, 0.0f}), {across, up, 1.0f});
        door.parts = DrawModel(scene, meshes, model, transform, fit, name);
        door.entity = door.parts.empty() ? scene.CreateMeshEntity(name, transform, meshes.Upload(Primitives::Box(panelSize), name + "_panel"), kHatchMaterial) : door.parts.front();
    }
    door.body = physics.CreateBox(panelSize * 0.5f, transform, BodyMotion::Kinematic);

    const auto index = static_cast<int>(m_doors.size());
    m_doors.push_back(door);

    if (registerInteractable)
    {
        Interactable interactable;
        interactable.entity = door.entity;
        interactable.kind = InteractionKind::Door;
        interactable.verb = "Open";
        interactable.name = "";
        interactable.payload = index;
        interactable.range = 2.6f;
        interactable.boxMin = panelSize * -0.5f - glm::vec3(0.02f);
        interactable.boxMax = panelSize * 0.5f + glm::vec3(0.02f);
        interactable.broad = true;
        interactions.Register(interactable);
    }
    return index;
}

namespace
{
MeshData VentGrille(const glm::vec3& size)
{
    constexpr float kFrame = 0.05f;
    constexpr int kSlats = 9;
    MeshData mesh;
    const float bottom = -size.y * 0.5f;
    const auto piece = [&](float x0, float x1, float y0, float y1, float depth, float tilt)
    {
        mesh.Append(Primitives::Box({x1 - x0, y1 - y0, depth}),
                    glm::translate(glm::mat4(1.0f), glm::vec3((x0 + x1) * 0.5f, bottom + (y0 + y1) * 0.5f, 0.0f)) *
                        glm::rotate(glm::mat4(1.0f), tilt, glm::vec3(1.0f, 0.0f, 0.0f)));
    };
    const float half = size.x * 0.5f;
    piece(-half, half, 0.0f, kFrame, size.z, 0.0f);
    piece(-half, half, size.y - kFrame, size.y, size.z, 0.0f);
    piece(-half, -half + kFrame, kFrame, size.y - kFrame, size.z, 0.0f);
    piece(half - kFrame, half, kFrame, size.y - kFrame, size.z, 0.0f);
    const float pitch = (size.y - 2.0f * kFrame) / static_cast<float>(kSlats);
    for (int i = 0; i < kSlats; ++i)
    {
        const float y = kFrame + pitch * (static_cast<float>(i) + 0.5f);
        piece(-half + kFrame, half - kFrame, y - pitch * 0.3f, y + pitch * 0.3f, size.z * 0.3f, glm::radians(-30.0f));
    }
    return mesh;
}

} // namespace

int WorldObjects::AddLocker(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                            const glm::vec3& position, float yaw, const glm::quat& lean)
{
    // Its door on its own -Z face
    const glm::vec3 lockerSize{1.06f, 2.05f, 0.88f};
    constexpr float panelHalfThickness = 0.06f;
    const float lockerInnerHalfWidth = lockerSize.x * 0.5f - panelHalfThickness * 2.0f;
    const glm::quat turn = lean * glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    const auto stands = [&](const glm::vec3& where)
    {
        Transform transform = MakeTransform(where, 0.0f);
        transform.rotation = turn;
        return transform;
    };
    const auto at = [&](const glm::vec3& local) { return position + turn * local; };

    HidingSpot spot;
    // The shell is a visual and a collider
    spot.parts = DrawModel(scene, meshes, "locker", stands(at({0.0f, lockerSize.y * 0.5f, 0.0f})),
                           glm::translate(glm::mat4(1.0f), {0.0f, -lockerSize.y * 0.5f, 0.0f}), "locker");
    spot.entity = spot.parts.front();
    // Back, fitted between the two sides
    spot.bodies.push_back(physics.CreateBox({lockerInnerHalfWidth, lockerSize.y * 0.5f, panelHalfThickness},
                      stands(at({0.0f, lockerSize.y * 0.5f, lockerSize.z * 0.5f - panelHalfThickness})),
                      BodyMotion::Static));
    spot.bodies.push_back(physics.CreateBox({panelHalfThickness, lockerSize.y * 0.5f, lockerSize.z * 0.5f},
                      stands(at({-lockerSize.x * 0.5f + panelHalfThickness, lockerSize.y * 0.5f, 0.0f})),
                      BodyMotion::Static));
    spot.bodies.push_back(physics.CreateBox({panelHalfThickness, lockerSize.y * 0.5f, lockerSize.z * 0.5f},
                      stands(at({lockerSize.x * 0.5f - panelHalfThickness, lockerSize.y * 0.5f, 0.0f})),
                      BodyMotion::Static));
    {
        const float front = -lockerSize.z * 0.5f + 0.07f;
        const float back = lockerSize.z * 0.5f - panelHalfThickness * 2.0f - 0.005f;
        spot.bodies.push_back(physics.CreateBox({lockerInnerHalfWidth - 0.005f, panelHalfThickness, (back - front) * 0.5f},
                          stands(at({0.0f, lockerSize.y - panelHalfThickness, (front + back) * 0.5f})),
                          BodyMotion::Static));
    }

    spot.insidePosition = at({0.0f, 0.0f, -panelHalfThickness * 0.5f});
    spot.exitPosition = at({0.0f, 0.0f, -1.25f});
    // As a look, which turns the other way to a thing
    spot.insideYaw = -yaw;
    // The door fills the clear opening between the sides
    const glm::vec3 doorSize{lockerInnerHalfWidth * 2.0f, lockerSize.y, 0.06f};
    spot.doorIndex = AddDoor(scene, meshes, physics, interactions, at({-lockerInnerHalfWidth, 0.0f, -lockerSize.z * 0.5f}), yaw,
                             yaw + glm::radians(105.0f), doorSize, "locker_door", false, "locker_door");
    spot.doorEntity = m_doors[static_cast<size_t>(spot.doorIndex)].entity;
    if (std::abs(lean.w) < 0.99999f)
    {
        Door& leaning = m_doors[static_cast<size_t>(spot.doorIndex)];
        leaning.flat = true;
        leaning.flatTurn = lean;
    }
    SetDoorOpen(spot.doorIndex, true, interactions);

    const auto index = static_cast<int>(m_hidingSpots.size());
    m_hidingSpots.push_back(spot);

    Interactable interactable;
    interactable.entity = spot.entity;
    interactable.kind = InteractionKind::HidingSpot;
    interactable.verb = "Hide";
    interactable.name = "";
    interactable.payload = index;
    interactable.range = 2.4f;
    // In the middle of its open doorway, at the height of a look into it
    interactable.focusOffset = glm::vec3(0.0f, 0.1f, -0.4f);
    interactable.own = spot.bodies;
    interactable.own.push_back(m_doors[static_cast<size_t>(spot.doorIndex)].body);
    interactions.Register(interactable);
    return index;
}

void WorldObjects::ShowAmmoLeft(Scene& scene, const AmmoCrate& crate)
{
    const int lit = crate.loads < 0 ? static_cast<int>(crate.lamps.size()) : crate.loads;
    for (size_t lamp = 0; lamp < crate.lamps.size(); ++lamp)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(crate.lamps[lamp]))
        {
            renderer->castsShadow = false;
            renderer->material.emissive = static_cast<int>(lamp) < lit ? glm::vec3(0.12f, 1.0f, 0.25f) * 1.6f : glm::vec3(0.0f);
        }
    }
}

int WorldObjects::AddAmmoCrate(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const glm::vec3& position,
                               float yaw, int loads, const glm::quat& lean)
{
    constexpr glm::vec3 crateSize{0.72f, 0.44f, 0.46f};
    constexpr float lidThickness = 0.05f;
    AmmoCrate crate;
    const float bodyHeight = crateSize.y - lidThickness;
    const glm::quat turn = lean * glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    const auto stands = [&](const glm::vec3& where)
    {
        Transform transform = MakeTransform(where, 0.0f);
        transform.rotation = turn;
        return transform;
    };
    crate.parts = DrawModel(scene, meshes, "ammo_crate", stands(position + turn * glm::vec3(0.0f, bodyHeight * 0.5f, 0.0f)),
                            glm::translate(glm::mat4(1.0f), {0.0f, -bodyHeight * 0.5f, 0.0f}), "ammo_crate");
    crate.entity = crate.parts.front();
    crate.lidRest = position + turn * glm::vec3(0.0f, bodyHeight + lidThickness * 0.5f, 0.0f);
    crate.lidParts = DrawModel(scene, meshes, "ammo_crate_lid", stands(crate.lidRest), glm::translate(glm::mat4(1.0f), {0.0f, -lidThickness * 0.5f, 0.0f}), "ammo_crate_lid");
    crate.turn = turn;
    crate.loads = loads;
    crate.body = physics.CreateBox({crateSize.x * 0.5f, crateSize.y * 0.5f, crateSize.z * 0.5f},
                      stands(position + turn * glm::vec3(0.0f, crateSize.y * 0.5f, 0.0f)), BodyMotion::Static);

    // Its count, on the front
    for (size_t lamp = 0; lamp < crate.lamps.size(); ++lamp)
    {
        Transform at;
        at.rotation = turn * glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
        at.position = position + turn * glm::vec3(0.06f * (1.0f - static_cast<float>(lamp)), 0.3f, -crateSize.z * 0.5f - 0.003f);
        crate.lamps[lamp] = scene.CreateMeshEntity("ammo_crate_lamp", at, meshes.Upload(Primitives::Cylinder(0.014f, 0.012f, 16), "ammo_crate_lamp"),
                                                   Material::Diffuse({0.05f, 0.06f, 0.05f}, 0.4f));
    }
    ShowAmmoLeft(scene, crate);

    const auto index = static_cast<int>(m_ammoCrates.size());
    m_ammoCrates.push_back(crate);

    Interactable interactable;
    interactable.entity = crate.entity;
    interactable.kind = InteractionKind::AmmoCrate;
    interactable.verb = "Take";
    interactable.name = "Ammunition";
    interactable.enabled = loads != 0;
    interactable.payload = index;
    interactable.range = 2.2f;
    interactable.focusOffset = {0.0f, crateSize.y * 0.4f, 0.0f};
    interactions.Register(interactable);
    return index;
}

void WorldObjects::AddFacility(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                               const ItemDatabase& items, const Placements& placements)
{
    for (const PlacedDoor& door : placements.doors)
    {
        int index = -1;
        if (door.hatch)
        {
            const glm::vec3 size{door.width, door.height, 0.03f};
            const MeshData grille = VentGrille(size);
            index = AddDoor(scene, meshes, physics, interactions, door.hinge, door.closedYaw, door.openYaw, size,
                            // Its own name for each size
                            door.flat ? "vent_hatch_ceiling" : "vent_hatch", true, "", &grille);
            // A ceiling vent's
            if (door.flat)
            {
                Door& lying = m_doors[static_cast<size_t>(index)];
                lying.flat = true;
                lying.flatTurn = glm::angleAxis(door.flatYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
                const Transform placed = DoorPanelTransform(lying, lying.angle);
                if (Transform* transform = scene.GetTransform(lying.entity))
                {
                    *transform = placed;
                }
                physics.SetTransform(lying.body, placed);
            }
        }
        else
        {
            using Style = PlacedDoor::Style;
            const bool fitted = door.style == Style::Stall || door.style == Style::Shower;
            const glm::vec3 size{door.width, door.height, door.rollUp ? 0.06f : door.slides ? 0.1f : door.style == Style::Heavy ? 0.13f : fitted ? 0.026f : 0.09f};
            const char* model = door.rollUp ? "door_shutter" : door.slides ? "door_pressure" : door.style == Style::Security ? "door_security" : door.style == Style::Heavy ? "door_heavy"
                              : door.style == Style::Exit ? "door_exit" : door.style == Style::Airlock ? "door_airlock" : door.style == Style::Stall ? "stall_door"
                              : door.style == Style::Shower ? "shower_door" : "door_room";
            // Named by its kind and its size
            const std::string name = std::string("facility_") + model + "_" + std::to_string(static_cast<int>(std::lround(size.x * 100.0f))) + "x" +
                                     std::to_string(static_cast<int>(std::lround(size.y * 100.0f)));
            index = AddDoor(scene, meshes, physics, interactions, door.hinge, door.closedYaw, door.openYaw, size, name, true, model);
        }
        m_doors[static_cast<size_t>(index)].locked = door.locked;
        // One between rooms
        if (!door.hatch && !door.rollUp && !door.slides && door.style != PlacedDoor::Style::Exit && door.style != PlacedDoor::Style::Airlock)
        {
            SeenFromOutside(scene, m_doors[static_cast<size_t>(index)].parts);
        }
        // A pressure door
        m_doors[static_cast<size_t>(index)].slides = door.slides && !door.rollUp && !door.hatch;
        m_doors[static_cast<size_t>(index)].speed = door.style == PlacedDoor::Style::Airlock ? 1.5f : door.style == PlacedDoor::Style::Heavy ? 2.0f : 4.5f;
        // A roller shutter
        if (door.rollUp)
        {
            Door& shutter = m_doors[static_cast<size_t>(index)];
            shutter.rollUp = true;
            shutter.speed = 0.5f * std::abs(shutter.openYaw - shutter.closedYaw);
            if (Interactable* interactable = interactions.Find(shutter.entity))
            {
                interactable->range = 3.4f;
            }
        }
    }
    // An airlock's two doors, each told of the other
    const size_t first = m_doors.size() - placements.doors.size();
    for (size_t i = 0; i < placements.doors.size(); ++i)
    {
        const int partner = placements.doors[i].partner;
        if (partner >= 0 && static_cast<size_t>(partner) < placements.doors.size())
        {
            m_doors[first + i].partner = static_cast<int>(first) + partner;
        }
    }
    for (size_t i = first; i < m_doors.size(); ++i)
    {
        Door& door = m_doors[i];
        if (door.partner < 0)
        {
            continue;
        }
        const PlacedDoor& placed = placements.doors[i - first];
        door.outside = placed.outside;
        door.air = placed.outside ? 1.0f : 0.0f;
        FitAirlock(scene, meshes, physics, interactions, static_cast<int>(i), placed.width);
        if (placed.outside && !m_doors[static_cast<size_t>(door.partner)].outside)
        {
            FitChamber(scene, meshes, physics, door.partner, static_cast<int>(i), placed.width);
        }
    }
    for (const PlacedThing& locker : placements.lockers)
    {
        const HidingSpot& spot = m_hidingSpots[static_cast<size_t>(AddLocker(scene, meshes, physics, interactions, locker.position, locker.yaw, locker.lean))];
        SeenFromOutside(scene, spot.parts);
        SeenFromOutside(scene, m_doors[static_cast<size_t>(spot.doorIndex)].parts);
    }
    for (const PlacedThing& crate : placements.ammoCrates)
    {
        if (crate.armoury)
        {
            AddAmmoCrate(scene, meshes, physics, interactions, crate.position, crate.yaw, -1, crate.lean);
            continue;
        }
        // Left behind: a magazine or three, the same on every machine
        uint32_t roll = static_cast<uint32_t>(std::lround(crate.position.x * 7.0f)) * 73856093u ^ static_cast<uint32_t>(std::lround(crate.position.z * 7.0f)) * 19349663u ^
                        static_cast<uint32_t>(std::lround(crate.position.y * 7.0f)) * 83492791u;
        roll = (roll ^ (roll >> 15)) * 2246822519u;
        roll ^= roll >> 13;
        AddAmmoCrate(scene, meshes, physics, interactions, crate.position, crate.yaw, roll % 9u == 0u ? 0 : 1 + static_cast<int>((roll >> 8) % 3u), crate.lean);
    }
    for (const PlacedItem& item : placements.items)
    {
        const ItemId id = items.IdOf(item.key);
        const ItemDefinition* definition = items.Get(id);
        if (definition == nullptr)
        {
            continue;
        }
        SpawnPickup(scene, meshes, physics, interactions, items, id, item.count,
                    item.position + glm::vec3(0.0f, definition->size.y * 0.5f + 0.005f, 0.0f), glm::vec3(0.0f), -1, -1, m_placed++);
    }
    PRED_LOG_INFO(Gameplay, "Facility objects: {} doors, {} lockers, {} ammunition crates, {} items", placements.doors.size(),
                  placements.lockers.size(), placements.ammoCrates.size(), placements.items.size());
}

void WorldObjects::Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                         InteractionSystem& interactions, const ItemDatabase& items,
                         const WeaponDatabase* weapons)
{
    using namespace TestMapSpec;
    m_weapons = weapons;

    // Doors, hung in the two frames at the front of the interaction bay
    const float doorFrameZ = kBayZ - 2.1f;
    AddDoor(scene, meshes, physics, interactions,
            {kInteractionBayX - 1.55f - 0.565f, 0.0f, doorFrameZ}, 0.0f, glm::radians(-100.0f),
            {1.13f, 2.08f, 0.09f}, "door_a", true);
    AddDoor(scene, meshes, physics, interactions,
            {kInteractionBayX + 1.55f + 0.565f, 0.0f, doorFrameZ}, glm::radians(180.0f),
            glm::radians(80.0f), {1.13f, 2.08f, 0.09f}, "door_b", true);

    // The creature lab's doors
    {
        using namespace LabSpec;
        AddDoor(scene, meshes, physics, interactions, {kCorridorDoorX - kDoorWidth * 0.5f + 0.01f, 0.0f, kCorridorSouth + 0.15f},
                0.0f, glm::radians(100.0f), {kDoorWidth - 0.02f, LabSpec::kDoorHeight - 0.02f, 0.09f}, "lab_door_corridor", true);
        AddDoor(scene, meshes, physics, interactions, {kCorridorEast + 0.15f, 0.0f, kLockerDoorZ + kDoorWidth * 0.5f - 0.01f},
                glm::radians(90.0f), glm::radians(-10.0f), {kDoorWidth - 0.02f, LabSpec::kDoorHeight - 0.02f, 0.09f}, "lab_door_lockers", true);
        const int store = AddDoor(scene, meshes, physics, interactions,
                                  {kCorridorEast + 0.15f, 0.0f, kStoreDoorZ + kDoorWidth * 0.5f - 0.01f}, glm::radians(90.0f),
                                  glm::radians(-10.0f), {kDoorWidth - 0.02f, LabSpec::kDoorHeight - 0.02f, 0.09f}, "lab_door_store", true);
        m_doors[static_cast<size_t>(store)].locked = true;
    }

    // Lockers to hide in
    const glm::vec3 lockerPositions[] = {{kInteractionBayX - 1.3f, 0.0f, kBayZ + 0.9f},
                                         {kInteractionBayX + 1.3f, 0.0f, kBayZ + 0.9f},
                                         LabSpec::kLockers[0], LabSpec::kLockers[1], LabSpec::kLockers[2],
                                         LabSpec::kLockers[3]};
    for (const glm::vec3& position : lockerPositions)
    {
        AddLocker(scene, meshes, physics, interactions, position, 0.0f);
    }

    // Ammunition crates, either side of the loadout
    {
        const glm::vec3 cratePositions[] = {{kEquipmentBayX - 1.5f, 0.0f, kBayZ + 0.3f},
                                            {kEquipmentBayX + 1.5f, 0.0f, kBayZ + 0.3f}, LabSpec::kAmmo};

        for (const glm::vec3& position : cratePositions)
        {
            AddAmmoCrate(scene, meshes, physics, interactions, position, 0.0f);
        }
    }

    PRED_LOG_INFO(Gameplay, "World objects: {} doors, {} pickups, {} hiding spots", m_doors.size(),
                  m_pickups.size(), m_hidingSpots.size());
}

void WorldObjects::ShowPickup(Scene& scene, int index, const Transform& at) const
{
    const Pickup& pickup = m_pickups[static_cast<size_t>(index)];
    for (size_t part = 0; part < pickup.parts.size() && part < pickup.partRest.size(); ++part)
    {
        if (Transform* transform = scene.GetTransform(pickup.parts[part]))
        {
            const glm::mat4 world = glm::translate(glm::mat4(1.0f), at.position) * glm::mat4_cast(at.rotation) * pickup.partRest[part];
            transform->position = glm::vec3(world[3]);
            transform->rotation = glm::quat_cast(glm::mat3(world));
            transform->scale = glm::vec3(1.0f);
        }
    }
}

int WorldObjects::SpawnPickup(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                              InteractionSystem& interactions, const ItemDatabase& items, ItemId item,
                              int count, const glm::vec3& position, const glm::vec3& velocity,
                              int rounds, int reserve, int atIndex, int side)
{
    const ItemDefinition* definition = items.Get(item);
    if (definition == nullptr || count <= 0)
    {
        return -1;
    }

    Pickup pickup;
    pickup.item = item;
    pickup.count = count;
    pickup.rounds = rounds;
    pickup.reserve = reserve;
    pickup.side = side;

    Transform transform;
    transform.position = position;
    {
        ++m_dropSerial;
        const uint32_t seed = static_cast<uint32_t>(atIndex + 1) * 2654435761u +
                              static_cast<uint32_t>(item) * 40503u + m_dropSerial * 0x85EBCA6Bu;
        const auto unit = [seed](int which)
        {
            const uint32_t mixed = (seed + static_cast<uint32_t>(which) * 0x9E3779B9u) * 1103515245u;
            return static_cast<float>((mixed >> 8) & 0xFFFFu) / 65535.0f;
        };
        constexpr float kMaxTiltDegrees = 14.0f;
        // The heading it left the hand on, when it was thrown
        const glm::vec2 flat{velocity.x, velocity.z};
        const float heading = glm::length(flat) > 0.1f ? std::atan2(flat.x, flat.y)
                                                        : unit(3) * glm::two_pi<float>();
        const float spin = heading + (unit(0) - 0.5f) * glm::pi<float>();
        transform.rotation =
            glm::angleAxis(spin, glm::vec3(0.0f, 1.0f, 0.0f)) *
            glm::angleAxis(glm::radians((unit(1) - 0.5f) * 2.0f * kMaxTiltDegrees),
                           glm::vec3(1.0f, 0.0f, 0.0f)) *
            glm::angleAxis(glm::radians((unit(2) - 0.5f) * 2.0f * kMaxTiltDegrees),
                           glm::vec3(0.0f, 0.0f, 1.0f));
    }

    const WeaponDefinition* weapon =
        m_weapons != nullptr ? m_weapons->Get(m_weapons->ForItem(definition->key)) : nullptr;
    const auto [kept, fresh] = m_loose.try_emplace(definition->key + (weapon != nullptr ? "+" + weapon->fitting : std::string()));
    std::vector<LoosePart>& look = kept->second;
    if (fresh && weapon != nullptr)
    {
        const WeaponVisual visual = BuildWeaponVisual(*weapon, m_textures);
        for (size_t part = 0; part < visual.parts.size(); ++part)
        {
            if (!visual.parts[part].spare)
            {
                // Parts may share a name
                look.push_back({meshes.Upload(visual.parts[part].mesh, "pickup_" + definition->key + "_" + std::to_string(part)), visual.parts[part].material,
                                visual.parts[part].rest, visual.parts[part].rack});
            }
        }
    }
    if (look.empty())
    {
        const std::vector<ItemPart> parts = ItemParts(*definition, nullptr, nullptr);
        for (size_t part = 0; part < parts.size(); ++part)
        {
            look.push_back({meshes.Upload(parts[part].mesh, "item_" + definition->key + "_" + std::to_string(part)), parts[part].material, parts[part].transform, 0});
        }
    }
    for (const LoosePart& part : look)
    {
        if (side < 0 || part.rack <= side)
        {
            pickup.parts.push_back(scene.CreateMeshEntity("pickup_" + definition->key, transform, part.mesh, part.material));
            pickup.partRest.push_back(part.rest);
        }
    }
    pickup.entity = pickup.parts.front();
    pickup.body = physics.CreateBox(definition->size * 0.5f, transform, BodyMotion::Dynamic,
                                    std::max(definition->mass, 0.01f) * 400.0f, PhysicsLayer::Debris);
    if (pickup.body.IsValid() && glm::length(velocity) > 0.0f)
    {
        physics.SetLinearVelocity(pickup.body, velocity);
    }

    // The index is the name everyone uses for this thing afterwards
    int index = atIndex;
    if (index < 0)
    {
        index = std::max(kLooseFrom, m_placed);
        while (static_cast<size_t>(index) < m_pickups.size() && m_pickups[static_cast<size_t>(index)].alive)
        {
            ++index;
        }
    }
    if (static_cast<size_t>(index) >= m_pickups.size())
    {
        Pickup empty;
        empty.alive = false;
        m_pickups.resize(static_cast<size_t>(index) + 1, empty);
    }
    else if (m_pickups[static_cast<size_t>(index)].alive)
    {
        // Something is already there
        ConsumePickup(index, scene, physics, interactions);
    }
    m_pickups[static_cast<size_t>(index)] = pickup;

    Interactable interactable;
    interactable.entity = pickup.entity;
    interactable.kind = InteractionKind::Pickup;
    interactable.verb = "Take";
    interactable.name = count > 1 ? definition->name + " x" + std::to_string(count) : definition->name;
    interactable.payload = index;
    interactable.range = 2.2f;
    interactions.Register(interactable);

    return index;
}

void WorldObjects::Despawn(Pickup& pickup, Scene& scene, PhysicsWorld& physics,
                           InteractionSystem& interactions)
{
    interactions.Unregister(pickup.entity);
    physics.DestroyBody(pickup.body);
    for (const Entity part : pickup.parts)
    {
        scene.Destroy(part);
    }
    pickup.parts.clear();
    pickup.partRest.clear();
    pickup.alive = false;
    pickup.item = kInvalidItem;
    pickup.count = 0;
    pickup.body = BodyHandle{};
}

bool WorldObjects::ConsumePickup(int index, Scene& scene, PhysicsWorld& physics,
                                 InteractionSystem& interactions)
{
    Pickup* pickup = GetPickup(index);
    if (pickup == nullptr)
    {
        return false;
    }
    Despawn(*pickup, scene, physics, interactions);
    return true;
}

void WorldObjects::SlideOut(int index, PhysicsWorld& physics, const glm::vec3& from, const glm::vec3& to, const glm::quat& turn, bool already)
{
    Pickup* pickup = GetPickup(index);
    if (pickup == nullptr || !pickup->body.IsValid())
    {
        return;
    }
    pickup->slide = already ? 1.0f : 0.0f;
    pickup->slideFrom = from;
    pickup->slideTo = to;
    pickup->slideTurn = turn;
    physics.SetHeld(pickup->body, true);
}

void WorldObjects::SetNetworkState(int index, const glm::vec3& position, const glm::quat& rotation)
{
    if (index < 0 || static_cast<size_t>(index) >= m_pickups.size())
    {
        return;
    }
    Pickup& pickup = m_pickups[static_cast<size_t>(index)];
    if (!pickup.netValid || glm::distance(pickup.netPosition, position) > 0.004f || std::abs(glm::dot(pickup.netRotation, rotation)) < 0.99995f)
    {
        pickup.netStill = 0.0f;
    }
    pickup.netPosition = position;
    pickup.netRotation = rotation;
    pickup.netValid = true;
}

void WorldObjects::FollowNetworkState(PhysicsWorld& physics, float dt)
{
    if (dt <= 0.0f)
    {
        return;
    }

    for (Pickup& pickup : m_pickups)
    {
        if (!pickup.alive || !pickup.netValid || pickup.slide >= 0.0f || !physics.IsValid(pickup.body))
        {
            continue;
        }

        // Falling and tumbling as it would here, drawn towards where the host has it; at rest, held just there
        pickup.netStill += dt;
        const bool still = pickup.netStill > 0.12f;
        const Transform current = physics.GetTransform(pickup.body);
        if (still)
        {
            physics.SetLinearVelocity(pickup.body, glm::vec3(0.0f));
            physics.SetAngularVelocity(pickup.body, glm::vec3(0.0f));
        }
        else if (glm::distance(current.position, pickup.netPosition) < 0.06f)
        {
            continue;
        }
        const float blend = 1.0f - std::exp((still ? -18.0f : -5.0f) * dt);
        Transform next;
        // A long way out means it was just spawned or teleported
        const bool far = glm::distance(current.position, pickup.netPosition) > 1.5f;
        next.position = far ? pickup.netPosition : glm::mix(current.position, pickup.netPosition, blend);
        next.rotation = far ? pickup.netRotation : glm::slerp(current.rotation, pickup.netRotation, blend);
        next.scale = current.scale;
        physics.SetTransform(pickup.body, next);
    }
}

float WorldObjects::Chamber::Cycling(const std::vector<Door>& doors) const
{
    const Door& in = doors[static_cast<size_t>(inner)];
    const Door& out = doors[static_cast<size_t>(outer)];
    if (in.angle != in.closedYaw || out.angle != out.closedYaw)
    {
        return -1.0f;
    }
    return in.openIn > kAirlockBolts ? in.air : out.openIn > kAirlockBolts ? out.air : -1.0f;
}

bool WorldObjects::Chamber::Filling(const std::vector<Door>& doors) const
{
    return doors[static_cast<size_t>(inner)].openIn >= 0.0f;
}

void WorldObjects::FitAirlock(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, int index, float width)
{
    Door& door = m_doors[static_cast<size_t>(index)];
    const glm::vec3 along{std::cos(door.closedYaw), 0.0f, -std::sin(door.closedYaw)};
    const glm::vec3 normal{along.z, 0.0f, -along.x};
    constexpr float kHigh = 1.32f;
    for (int s = 0; s < 2; ++s)
    {
        const glm::vec3 side = normal * (s == 0 ? 1.0f : -1.0f);
        const auto place = [&](const glm::vec3& face, const glm::vec3& out)
        {
            Station& station = door.stations[s];
            station.rest.position = face;
            station.rest.rotation = glm::angleAxis(std::atan2(-out.x, -out.z), glm::vec3(0.0f, 1.0f, 0.0f));
            const std::vector<PropKit::Part>& model = PropKit::Find("airlock_station");
            station.parts = DrawModel(scene, meshes, "airlock_station", station.rest, glm::mat4(1.0f), "airlock_station");
            for (size_t p = 0; p < model.size() && p < station.parts.size(); ++p)
            {
                if (model[p].moves == "needle")
                {
                    station.needle = station.parts[p];
                    station.needleAt = model[p].pivot;
                }
                else if (model[p].moves == "lever")
                {
                    station.levers.push_back(station.parts[p]);
                    station.leverAt = model[p].pivot;
                }
                else if (model[p].moves == "lamp")
                {
                    station.lamp = station.parts[p];
                }
                else if (model[p].moves.empty() && !station.handle.IsValid())
                {
                    station.handle = station.parts[p];
                }
            }
            if (!station.handle.IsValid())
            {
                station.handle = station.parts.front();
            }
            station.reads = door.outside ? 1.0f - door.air : door.air;
            Interactable interactable;
            interactable.entity = station.handle;
            interactable.kind = InteractionKind::Door;
            interactable.verb = "Open";
            interactable.name = "";
            interactable.payload = index;
            interactable.range = 2.2f;
            interactable.boxMin = {-0.17f, -0.3f, -0.22f};
            interactable.boxMax = {0.17f, 0.3f, 0.02f};
            interactable.faces = out;
            interactions.Register(interactable);
        };
        // The whole of its back on one wall, and nothing in front of it
        const auto onWall = [&](const glm::vec3& middle, const glm::vec3& out, glm::vec3& face)
        {
            const glm::vec3 level{out.z, 0.0f, -out.x};
            for (const glm::vec2 corner : {glm::vec2(0.0f, 0.0f), glm::vec2(-0.15f, -0.28f), glm::vec2(0.15f, -0.28f), glm::vec2(-0.12f, 0.74f), glm::vec2(0.12f, 0.74f)})
            {
                const glm::vec3 at = middle + level * corner.x + glm::vec3(0.0f, corner.y, 0.0f);
                const RayHit wall = physics.RayCastStatic(at + out * 0.75f, -out, 0.95f);
                if (!wall || glm::dot(wall.normal, out) < 0.7f)
                {
                    return false;
                }
                if (corner == glm::vec2(0.0f))
                {
                    face = wall.position;
                }
                if (std::abs(glm::dot(wall.position - face, out)) >= 0.02f)
                {
                    return false;
                }
            }
            return true;
        };
        // Beside it, away from its hinge or the wall it slides into; or the other side, or a little further along
        glm::vec3 face{0.0f};
        bool placed = false;
        for (const float beside : {width + 0.36f, -0.36f, width + 0.6f, -0.6f, width + 0.9f, -0.9f})
        {
            if (!placed && onWall(door.hinge + along * beside + glm::vec3(0.0f, kHigh, 0.0f), side, face))
            {
                place(face, side);
                placed = true;
            }
        }
        // Or on a wall that comes out by it
        const glm::vec3 before = door.hinge + along * (width * 0.5f) + glm::vec3(0.0f, kHigh, 0.0f);
        for (const float ahead : {0.5f, 0.8f, 1.1f})
        {
            for (const float way : {1.0f, -1.0f})
            {
                const RayHit wall = placed ? RayHit{} : physics.RayCastStatic(before + side * ahead, along * way, width * 0.5f + 1.3f);
                if (wall && onWall(wall.position, along * -way, face))
                {
                    place(face, along * -way);
                    placed = true;
                }
            }
        }
        if (!placed)
        {
            // Or on a post of its own
            const glm::vec3 at = door.hinge + along * (width + 0.4f) + side * 0.42f;
            Transform post;
            post.position = at + glm::vec3(0.0f, 1.03f, 0.0f) - side * 0.045f;
            post.rotation = glm::angleAxis(std::atan2(-side.x, -side.z), glm::vec3(0.0f, 1.0f, 0.0f));
            place(at + glm::vec3(0.0f, kHigh, 0.0f), side);
            door.stations[s].parts.push_back(scene.CreateMeshEntity("airlock_post", post, meshes.Upload(Primitives::Box({0.3f, 2.06f, 0.09f}), "airlock_post"), Material::Metal({0.24f, 0.25f, 0.26f}, 0.5f)));
        }
    }
    // Worked by its levers, not by hand
    interactions.Unregister(door.entity);
}

void WorldObjects::FitChamber(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, int inner, int outer, float width)
{
    const Door& in = m_doors[static_cast<size_t>(inner)];
    const Door& out = m_doors[static_cast<size_t>(outer)];
    const auto doorway = [&](const Door& door) { return door.hinge + glm::vec3(std::cos(door.closedYaw), 0.0f, -std::sin(door.closedYaw)) * (width * 0.5f); };
    const glm::vec3 from = doorway(in);
    const glm::vec3 to = doorway(out);
    if (glm::distance(from, to) < 0.5f)
    {
        return;
    }
    Chamber chamber;
    chamber.inner = inner;
    chamber.outer = outer;
    chamber.middle = (from + to) * 0.5f;
    const glm::vec3 through = glm::normalize(glm::vec3(to.x - from.x, 0.0f, to.z - from.z));
    chamber.across = {through.z, 0.0f, -through.x};
    for (int s = 0; s < 2; ++s)
    {
        const glm::vec3 way = chamber.across * (s == 0 ? -1.0f : 1.0f);
        const glm::vec3 low = chamber.middle + glm::vec3(0.0f, 0.44f, 0.0f);
        const RayHit wall = physics.RayCastStatic(low, way, 6.0f);
        chamber.vents[s] = wall ? wall.position : low + way * 1.5f;
    }
    // Out from the middle, where the room's own lamp hangs
    const glm::vec3 under = chamber.middle + through * (glm::distance(from, to) * 0.22f);
    const RayHit ceiling = physics.RayCastStatic(under + glm::vec3(0.0f, 1.0f, 0.0f), {0.0f, 1.0f, 0.0f}, 4.0f);
    chamber.beacon = under + glm::vec3(0.0f, 2.5f, 0.0f);
    if (ceiling)
    {
        chamber.beacon = ceiling.position - glm::vec3(0.0f, 0.012f, 0.0f);
        Transform at;
        at.position = chamber.beacon;
        chamber.parts = DrawModel(scene, meshes, "airlock_beacon", at, glm::mat4(1.0f), "airlock_beacon");
        const std::vector<PropKit::Part>& model = PropKit::Find("airlock_beacon");
        for (size_t p = 0; p < model.size() && p < chamber.parts.size(); ++p)
        {
            if (model[p].moves == "lamp")
            {
                chamber.lamp = chamber.parts[p];
            }
            // Its own light is inside it
            if (MeshRenderer* renderer = scene.GetMeshRenderer(chamber.parts[p]))
            {
                renderer->castsShadow = false;
            }
        }
    }
    m_chambers.push_back(std::move(chamber));
}

void WorldObjects::UpdateAirlocks(Scene& scene, InteractionSystem& interactions, float dt)
{
    m_clock += dt;
    for (Door& door : m_doors)
    {
        if (door.partner < 0 || static_cast<size_t>(door.partner) >= m_doors.size())
        {
            continue;
        }
        Door& other = m_doors[static_cast<size_t>(door.partner)];
        if (door.openIn >= 0.0f && other.angle == other.closedYaw && door.angle == door.closedYaw)
        {
            door.openIn -= dt;
            door.air = std::max(door.air, 1.0f - std::max(door.openIn - kAirlockBolts, 0.0f) / kAirlockCycle);
            other.air = 1.0f - door.air;
            if (door.openIn < 0.0f)
            {
                door.air = 1.0f;
                other.air = 0.0f;
                door.target = door.openYaw;
            }
        }
        const bool waiting = door.openIn >= 0.0f;
        const bool cycling = waiting || other.openIn >= 0.0f;
        const float beat = 0.5f + 0.5f * std::sin(m_clock * 8.0f);
        const glm::vec3 colour = cycling ? glm::vec3(3.4f, 1.3f, 0.08f) * (0.15f + 0.85f * beat)
                                 : door.angle != door.closedYaw || door.air > 0.999f ? glm::vec3(0.16f, 2.2f, 0.4f)
                                                                                    : glm::vec3(2.4f, 0.1f, 0.05f);
        const bool thrown = waiting || door.target != door.closedYaw;
        const float inside = m_noAir ? 0.0f : door.outside ? other.air : door.air;
        for (Station& station : door.stations)
        {
            if (station.parts.empty())
            {
                continue;
            }
            if (MeshRenderer* renderer = scene.GetMeshRenderer(station.lamp))
            {
                renderer->material.baseColor = glm::min(colour * 0.35f, glm::vec3(0.8f));
                renderer->material.emissive = colour;
            }
            station.thrown += std::clamp((thrown ? 1.0f : 0.0f) - station.thrown, -5.0f * dt, 5.0f * dt);
            station.reads += std::clamp(inside - station.reads, -1.5f * dt, 1.5f * dt);
            const float shake = cycling && other.angle == other.closedYaw ? 1.6f * std::sin(m_clock * 41.0f) * std::sin(m_clock * 17.0f) : 0.0f;
            const auto turned = [&](const glm::vec3& pivot, const glm::quat& turn)
            {
                Transform at = station.rest;
                at.rotation = station.rest.rotation * turn;
                at.position = station.rest.position + station.rest.rotation * (pivot - turn * pivot);
                return at;
            };
            if (Transform* needle = scene.GetTransform(station.needle))
            {
                *needle = turned(station.needleAt, glm::angleAxis(glm::radians(glm::mix(-115.0f, 105.0f, station.reads) + shake), glm::vec3(0.0f, 0.0f, 1.0f)));
            }
            const float swung = glm::smoothstep(0.0f, 1.0f, station.thrown);
            const glm::quat pull = glm::angleAxis(glm::radians(glm::mix(48.0f, -48.0f, swung)), glm::vec3(1.0f, 0.0f, 0.0f));
            for (const Entity part : station.levers)
            {
                if (Transform* lever = scene.GetTransform(part))
                {
                    *lever = turned(station.leverAt, pull);
                }
            }
            if (Interactable* interactable = interactions.Find(station.handle))
            {
                interactable->verb = door.IsOpen() ? "Close" : "Open";
            }
        }
    }
    for (Chamber& chamber : m_chambers)
    {
        const bool cycling = !m_noAir && (m_doors[static_cast<size_t>(chamber.inner)].openIn >= 0.0f || m_doors[static_cast<size_t>(chamber.outer)].openIn >= 0.0f);
        chamber.turning += std::clamp((cycling ? 1.0f : 0.0f) - chamber.turning, -2.5f * dt, 5.0f * dt);
        if (MeshRenderer* renderer = scene.GetMeshRenderer(chamber.lamp))
        {
            renderer->material.baseColor = {0.55f, 0.2f, 0.02f};
            renderer->material.emissive = glm::vec3(3.4f, 1.35f, 0.1f) * chamber.turning;
        }
    }
}

void WorldObjects::Show(Scene& scene, float share)
{
    for (Door& door : m_doors)
    {
        const float angle = glm::mix(door.was, door.angle, share);
        if (angle == door.shown)
        {
            continue;
        }
        door.shown = angle;
        const Transform transform = DoorPanelTransform(door, angle);
        if (Transform* panel = scene.GetTransform(door.entity))
        {
            *panel = transform;
        }
        for (const Entity part : door.parts)
        {
            if (Transform* piece = scene.GetTransform(part))
            {
                *piece = transform;
            }
        }
    }
    for (size_t i = 0; i < m_pickups.size(); ++i)
    {
        const Pickup& pickup = m_pickups[i];
        if (pickup.alive && pickup.moving)
        {
            Transform at = pickup.now;
            at.position = glm::mix(pickup.was.position, pickup.now.position, share);
            at.rotation = glm::slerp(pickup.was.rotation, pickup.now.rotation, share);
            ShowPickup(scene, static_cast<int>(i), at);
        }
    }
}

void WorldObjects::Update(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions,
                          float dt)
{
    UpdateAirlocks(scene, interactions, dt);
    for (Door& door : m_doors)
    {
        door.was = door.angle;
        if (door.IsMoving())
        {
            // A heavy door
            const float ease = door.speed < 3.0f ? std::clamp(std::abs(door.target - door.angle) / 0.4f, 0.2f, 1.0f) : 1.0f;
            const float step = door.speed * ease * dt;
            const float delta = door.target - door.angle;
            door.angle += std::clamp(delta, -step, step);
            if (std::abs(door.target - door.angle) < 1e-3f)
            {
                door.angle = door.target;
            }
        }

        // Left alone once it has stood a while
        door.still = door.angle == door.put ? std::min(door.still + 1, 3) : 0;
        door.put = door.angle;
        if (door.still < 3)
        {
            physics.MoveKinematic(door.body, DoorBodyTransform(door), dt);
        }
    }

    // Crate lids
    for (AmmoCrate& crate : m_ammoCrates)
    {
        constexpr float kOpenSpeed = 7.0f;
        constexpr float kCloseSpeed = 2.4f;
        const bool opening = crate.lidTarget > crate.lidAngle;
        const float step = (opening ? kOpenSpeed : kCloseSpeed) * dt;
        crate.lidAngle += std::clamp(crate.lidTarget - crate.lidAngle, -step, step);
        if (opening && crate.lidTarget - crate.lidAngle < 1e-3f)
        {
            crate.lidTarget = 0.0f;
        }

        for (const Entity part : crate.lidParts)
        {
            Transform* transform = scene.GetTransform(part);
            if (transform == nullptr)
            {
                continue;
            }
            constexpr float kHalfDepth = 0.23f;
            const float lift = std::sin(crate.lidAngle) * kHalfDepth;
            const float back = (1.0f - std::cos(crate.lidAngle)) * kHalfDepth;
            const glm::quat& turn = crate.turn;
            // Up on its hinges along the back (+z)
            transform->rotation = turn * glm::angleAxis(crate.lidAngle, glm::vec3(1.0f, 0.0f, 0.0f));
            transform->position = crate.lidRest + turn * glm::vec3(0.0f, lift, back);
        }
    }

    for (Pickup& pickup : m_pickups)
    {
        if (!pickup.alive || !pickup.body.IsValid() || (!physics.IsActive(pickup.body) && pickup.slide < 0.0f))
        {
            // Drawn where it came to rest, then left alone
            pickup.moving = pickup.moving && (pickup.was.position != pickup.now.position || pickup.was.rotation != pickup.now.rotation);
            pickup.was = pickup.now;
            continue;
        }
        if (pickup.slide >= 0.0f)
        {
            // A push, then the last of it slower
            pickup.slide = std::min(pickup.slide + dt / kSlideSeconds, 1.0f);
            Transform slid;
            slid.position = glm::mix(pickup.slideFrom, pickup.slideTo, 1.0f - std::pow(1.0f - pickup.slide, 2.2f));
            slid.rotation = pickup.slideTurn;
            physics.SetTransform(pickup.body, slid);
        }
        const Transform body = physics.GetTransform(pickup.body);
        pickup.was = pickup.moving ? pickup.now : body;
        pickup.now = body;
        pickup.moving = true;

        // Anything that has fallen out of the level is gone
        if (body.position.y < -25.0f)
        {
            Despawn(pickup, scene, physics, interactions);
        }
    }

    for (size_t i = 0; i < m_doors.size(); ++i)
    {
        const Door& door = m_doors[i];
        if (Interactable* interactable = interactions.Find(door.entity))
        {
            interactable->verb = door.locked ? (m_haveKeycard ? "Unlock" : "Locked") : (door.IsOpen() ? "Close" : "Open");
            // A pressure door slid away into its wall
            if (door.slides)
            {
                interactable->focusOffset = glm::vec3(SlidBy(door, door.angle), 0.0f, 0.0f);
            }
        }
    }
}

bool WorldObjects::ToggleDoor(int index, InteractionSystem& interactions)
{
    Door* door = GetDoor(index);
    if (door == nullptr || door->locked)
    {
        return false;
    }
    SetDoorOpen(index, !door->IsOpen(), interactions);
    return true;
}

void WorldObjects::SetDoorOpen(int index, bool open, InteractionSystem& interactions, bool settled)
{
    Door* door = GetDoor(index);
    if (door == nullptr)
    {
        return;
    }
    // An airlock's door
    door->openIn = -1.0f;
    if (open && door->partner >= 0)
    {
        if (Door* other = GetDoor(door->partner))
        {
            other->target = other->closedYaw;
            other->openIn = -1.0f;
            door->locked = false;
            if (settled)
            {
                door->air = 1.0f;
                other->air = 0.0f;
                other->angle = other->closedYaw;
                door->angle = door->target = door->openYaw;
                return;
            }
            if (door->IsOpen())
            {
                door->target = door->openYaw;
                return;
            }
            door->target = door->closedYaw;
            door->openIn = kAirlockBolts + (m_noAir ? 0.0f : kAirlockCycle * (1.0f - door->air));
            return;
        }
    }
    door->target = open ? door->openYaw : door->closedYaw;
    // A door that is open is not locked, whoever opened it
    if (open)
    {
        door->locked = false;
    }
    if (Interactable* interactable = interactions.Find(door->entity))
    {
        interactable->verb = open ? "Close" : "Open";
    }
}

WorldObjects::Door* WorldObjects::GetDoor(int index)
{
    if (index < 0 || index >= static_cast<int>(m_doors.size()))
    {
        return nullptr;
    }
    return &m_doors[static_cast<size_t>(index)];
}

WorldObjects::Pickup* WorldObjects::GetPickup(int index)
{
    if (index < 0 || index >= static_cast<int>(m_pickups.size()))
    {
        return nullptr;
    }
    Pickup* pickup = &m_pickups[static_cast<size_t>(index)];
    return pickup->alive ? pickup : nullptr;
}

WorldObjects::AmmoCrate* WorldObjects::GetAmmoCrate(int index)
{
    if (index < 0 || index >= static_cast<int>(m_ammoCrates.size()))
    {
        return nullptr;
    }
    return &m_ammoCrates[static_cast<size_t>(index)];
}

bool WorldObjects::DrawFromAmmoCrate(int index, int loads, InteractionSystem& interactions, Scene& scene)
{
    AmmoCrate* crate = GetAmmoCrate(index);
    if (crate == nullptr || crate->loads == 0)
    {
        return false;
    }
    if (crate->loads > 0)
    {
        crate->loads = std::max(crate->loads - loads, 0);
    }

    ShowAmmoLeft(scene, *crate);

    // The lid tips open and falls shut again on its own
    crate->lidTarget = glm::radians(62.0f);

    if (Interactable* interactable = interactions.Find(crate->entity); interactable != nullptr && crate->loads == 0)
    {
        interactable->enabled = false;
    }
    return true;
}

WorldObjects::HidingSpot* WorldObjects::GetHidingSpot(int index)
{
    if (index < 0 || index >= static_cast<int>(m_hidingSpots.size()))
    {
        return nullptr;
    }
    return &m_hidingSpots[static_cast<size_t>(index)];
}

void WorldObjects::RemoveDoorsFrom(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions, size_t first)
{
    for (size_t i = first; i < m_doors.size(); ++i)
    {
        Door& door = m_doors[i];
        interactions.Unregister(door.entity);
        for (const Station& station : door.stations)
        {
            if (station.handle.IsValid())
            {
                interactions.Unregister(station.handle);
            }
            for (const Entity part : station.parts)
            {
                scene.Destroy(part);
            }
        }
        physics.DestroyBody(door.body);
        for (const Entity part : door.parts)
        {
            scene.Destroy(part);
        }
        scene.Destroy(door.entity);
    }
    for (const Chamber& chamber : m_chambers)
    {
        if (static_cast<size_t>(chamber.inner) >= first)
        {
            for (const Entity part : chamber.parts)
            {
                scene.Destroy(part);
            }
        }
    }
    std::erase_if(m_chambers, [&](const Chamber& chamber) { return static_cast<size_t>(chamber.inner) >= first; });
    m_doors.resize(std::min(first, m_doors.size()));
}

void WorldObjects::Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions, const std::function<bool(const glm::vec3&)>& keep)
{
    RemoveDoorsFrom(scene, physics, interactions, 0);
    // Through the same teardown a single pickup goes through
    bool kept = false;
    for (size_t i = 0; i < m_pickups.size(); ++i)
    {
        Pickup& pickup = m_pickups[i];
        const Transform* at = pickup.alive && keep && i >= static_cast<size_t>(kLooseFrom) ? scene.GetTransform(pickup.entity) : nullptr;
        if (at != nullptr && keep(at->position))
        {
            kept = true;
        }
        else if (pickup.alive)
        {
            Despawn(pickup, scene, physics, interactions);
            pickup.alive = false;
        }
    }
    m_placed = 0;
    for (HidingSpot& spot : m_hidingSpots)
    {
        interactions.Unregister(spot.entity);
        for (const Entity part : spot.parts)
        {
            scene.Destroy(part);
        }
        for (const BodyHandle body : spot.bodies)
        {
            physics.DestroyBody(body);
        }
    }
    for (AmmoCrate& crate : m_ammoCrates)
    {
        interactions.Unregister(crate.entity);
        physics.DestroyBody(crate.body);
        for (const Entity lamp : crate.lamps)
        {
            scene.Destroy(lamp);
        }
        for (const std::vector<Entity>* parts : {&crate.lidParts, &crate.parts})
        {
            for (const Entity part : *parts)
            {
                scene.Destroy(part);
            }
        }
    }
    m_doors.clear();
    if (!kept)
    {
        m_pickups.clear();
    }
    m_hidingSpots.clear();
    m_ammoCrates.clear();
    m_itemMeshes.clear();
}

} // namespace pred
