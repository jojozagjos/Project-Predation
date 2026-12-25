#pragma once

#include "Engine/Core/Math.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Entity.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/Items/ItemDatabase.h"

#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{
class Scene;
class MeshLibrary;
class InteractionSystem;
class WeaponDatabase;

// The usable things in a level
class WorldObjects
{
public:
    // How long an airlock takes to cycle its air before its door opens (SetDoorOpen), seconds
    static constexpr float kAirlockCycle = 2.2f;
    struct Door
    {
        Entity entity;
        std::vector<Entity> parts;
        BodyHandle body;
        glm::vec3 hinge{0.0f};      // world position of the hinge axis
        glm::vec3 panelOffset{0.0f};
        float closedYaw = 0.0f;
        float openYaw = 0.0f;
        float angle = 0.0f;  // current, radians
        float target = 0.0f; // where it is heading
        float speed = 4.5f;  // radians per second
        int partner = -1;      // an airlock's other door (PlacedDoor::partner)
        float openIn = -1.0f;  // seconds until it opens, the air cycling
        // An airlock door's warning lights, one over it on each side
        Entity lamps[2];
        Entity lampHousings[2];
        glm::vec3 lampAt[2]{};
        bool locked = false;
        // A roller shutter's (PlacedDoor::rollUp)
        bool rollUp = false;
        // A pressure door's (PlacedDoor::slides)
        bool slides = false;
        // Lying flat, swung about its hinge from there (PlacedDoor::flat)
        bool flat = false;
        glm::quat flatTurn{1.0f, 0.0f, 0.0f, 0.0f};

        bool IsOpen() const;
        bool IsMoving() const;
    };

    struct Pickup
    {
        // The first drawn piece
        Entity entity;
        std::vector<Entity> parts;
        // Where each piece sits in the pickup's own frame
        std::vector<glm::mat4> partRest;
        BodyHandle body;
        ItemId item = kInvalidItem;
        int count = 1;
        // What it is carrying, for a weapon somebody dropped
        int rounds = -1;
        int reserve = -1;
        int side = -1;
        // Where the host last said this is, on a machine that is not the host
        glm::vec3 netPosition{0.0f};
        glm::quat netRotation{1.0f, 0.0f, 0.0f, 0.0f};
        bool netValid = false;
        float netStill = 0.0f; // how long it has lain there, seconds
        bool alive = true;
        // Sliding out of what it was in (SlideOut), then held there until it is taken
        float slide = -1.0f;
        glm::vec3 slideFrom{0.0f};
        glm::vec3 slideTo{0.0f};
        glm::quat slideTurn{1.0f, 0.0f, 0.0f, 0.0f};
    };

    // A place to refill magazines
    struct AmmoCrate
    {
        Entity entity; // the first of its parts
        std::vector<Entity> parts;
        std::vector<Entity> lidParts;
        glm::vec3 lidRest{0.0f}; // where the lid sits closed
        int loads = -1;          // magazines' worth left in it, for whatever gun; -1 for the ship's, out of its armoury
        float lidAngle = 0.0f;
        float lidTarget = 0.0f;
        float yaw = 0.0f;
        BodyHandle body;
    };

    struct HidingSpot
    {
        Entity entity; // the first of its parts
        std::vector<Entity> parts;
        Entity doorEntity;         // the panel that swings open when it is used
        glm::vec3 insidePosition{0.0f};
        glm::vec3 exitPosition{0.0f};
        float insideYaw = 0.0f;
        int doorIndex = -1;
        bool occupied = false;
        uint8_t occupant = 0;
        std::vector<BodyHandle> bodies;
    };

    // `weapons` is optional and only affects appearance
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
               const ItemDatabase& items, const WeaponDatabase* weapons = nullptr);
    void Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);
    size_t DoorCount() const { return m_doors.size(); }
    void RemoveDoorsFrom(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions, size_t first);

    struct PlacedDoor
    {
        // What kind of door it is, each its own model (doors.py)
        enum class Style : uint8_t
        {
            Room,
            Security,
            Heavy,
            Exit,
            Airlock,
            // A toilet cubicle's or a shower's, hung from the fitting
            Stall,
            Shower
        };
        glm::vec3 hinge{0.0f};
        float closedYaw = 0.0f;
        float openYaw = 0.0f;
        float width = 1.1f;
        float height = 2.05f;
        bool locked = false;
        bool hatch = false;
        // Lying flat, not standing
        bool flat = false;
        float flatYaw = 0.0f;
        bool rollUp = false;
        // A pressure door, a way out's airlock's (FacilityMap's Vestibule)
        bool slides = false;
        Style style = Style::Room;
        int partner = -1;
    };
    struct PlacedThing
    {
        glm::vec3 position{0.0f};
        float yaw = 0.0f; // which way it faces out
        // An ammunition crate that is the ship's armoury's, and not a few magazines found
        bool armoury = false;
    };
    struct PlacedItem
    {
        std::string key;
        int count = 1;
        glm::vec3 position{0.0f}; // where its bottom rests
    };
    struct Placements
    {
        std::vector<PlacedDoor> doors;
        std::vector<PlacedThing> lockers;
        std::vector<PlacedThing> ammoCrates;
        std::vector<PlacedItem> items;
    };
    void AddFacility(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                     const ItemDatabase& items, const Placements& placements);

    // Advances door swings
    void Update(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions, float dt);

    bool ToggleDoor(int index, InteractionSystem& interactions);
    // Whether the player here has a keycard in hand
    void SetHaveKeycard(bool have) { m_haveKeycard = have; }
    void SetDoorOpen(int index, bool open, InteractionSystem& interactions);

    Door* GetDoor(int index);
    Pickup* GetPickup(int index);
    HidingSpot* GetHidingSpot(int index);
    AmmoCrate* GetAmmoCrate(int index);
    // Takes rounds out of it
    bool DrawFromAmmoCrate(int index, int loads, InteractionSystem& interactions);

    // Removes a pickup from the world, for when it goes into a bag
    bool ConsumePickup(int index, Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);

    // Creates a new pickup, for when something is dropped back out
    // Drawn there until the next Update, whatever holds it
    void ShowPickup(Scene& scene, int index, const Transform& at) const;
    int SpawnPickup(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                    InteractionSystem& interactions, const ItemDatabase& items, ItemId item, int count,
                    const glm::vec3& position, const glm::vec3& velocity, int rounds = -1,
                    int reserve = -1, int atIndex = -1, int side = -1);

    // A pickup sliding out of a machine
    static constexpr float kSlideSeconds = 1.3f;
    void SlideOut(int index, PhysicsWorld& physics, const glm::vec3& from, const glm::vec3& to, const glm::quat& turn, bool already);

    static int ChooseSlot(const std::vector<Pickup>& existing, int requested);

    void FollowNetworkState(PhysicsWorld& physics, float dt);
    void SetNetworkState(int index, const glm::vec3& position, const glm::quat& rotation);

    const std::vector<Door>& Doors() const { return m_doors; }
    const std::vector<Pickup>& Pickups() const { return m_pickups; }
    const std::vector<HidingSpot>& HidingSpots() const { return m_hidingSpots; }
    const std::vector<AmmoCrate>& AmmoCrates() const { return m_ammoCrates; }

private:
    Transform DoorPanelTransform(const Door& door) const;
    Transform DoorBodyTransform(const Door& door) const;
    int AddDoor(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                const glm::vec3& hinge, float closedYaw, float openYaw, const glm::vec3& panelSize,
                const std::string& name, bool registerInteractable, const std::string& model = "door_room", const MeshData* shape = nullptr);
    int AddLocker(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                  const glm::vec3& position, float yaw);
    int AddAmmoCrate(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const glm::vec3& position,
                     float yaw, int loads = -1);
    // Removes a pickup from the world, whether it was taken or fell out of the level
    void Despawn(Pickup& pickup, Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);

    std::vector<Door> m_doors;
    float m_clock = 0.0f; // For the airlocks' lights' pulse
    bool m_haveKeycard = false;
    std::vector<Pickup> m_pickups;
    // Every pickup ever spawned, counted
    uint32_t m_dropSerial = 0;
    std::vector<HidingSpot> m_hidingSpots;
    std::vector<AmmoCrate> m_ammoCrates;
    // Held only so pickups can be built with the real weapon models
    const WeaponDatabase* m_weapons = nullptr;
    TextureLibrary* m_textures = nullptr;

public:
    void SetTextures(TextureLibrary& textures) { m_textures = &textures; }

private:
    // Meshes reused by pickups spawned at runtime
    std::vector<MeshHandle> m_itemMeshes;
    // How each thing lying about looks, kept once it has been made: by its key, and what is fitted to it
    struct LoosePart
    {
        MeshHandle mesh;
        Material material;
        glm::mat4 rest{1.0f};
        int rack = 0;
    };
    std::unordered_map<std::string, std::vector<LoosePart>> m_loose;
};

} // namespace pred
