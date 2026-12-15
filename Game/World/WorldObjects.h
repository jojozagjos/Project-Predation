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

// The usable things in a level: doors that swing, items lying about, and places to hide.
//
// Each kind keeps its own list and the interactable's payload is an index into it. That is enough
// while the counts are small and keeps the lookup trivial; a general entity-component store is the
// answer if this grows to a dozen kinds.
class WorldObjects
{
public:
    // How long an airlock takes to cycle its air before its door opens (SetDoorOpen), seconds -- or a lockout on the sea's floor its
    // water (PredationGame::UpdateLockouts).
    static constexpr float kAirlockCycle = 2.2f;
    struct Door
    {
        Entity entity;
        std::vector<Entity> parts; // all it is drawn as, the entity above the first of them (none: that alone)
        BodyHandle body;
        glm::vec3 hinge{0.0f};      // world position of the hinge axis
        glm::vec3 panelOffset{0.0f}; // hinge to panel centre, in the door's closed frame
        float closedYaw = 0.0f;
        float openYaw = 0.0f;
        float angle = 0.0f;  // current, radians
        float target = 0.0f; // where it is heading
        float speed = 4.5f;  // radians per second
        int partner = -1;      // an airlock's other door (PlacedDoor::partner), by index here
        float openIn = -1.0f;  // seconds until it opens, the air cycling (-1: not waiting to)
        // An airlock door's warning lights, one over it on each side (lit by Update: red cycling, green open, amber shut): what
        // glows, and what holds it.
        Entity lamps[2];
        Entity lampHousings[2];
        glm::vec3 lampAt[2]{};
        bool locked = false;
        // A roller shutter's (PlacedDoor::rollUp): it rolls up into its drum over the doorway as it opens, from closedYaw to openYaw
        // the way up it is (Door::angle, as a hinged door's swing), not swung.
        bool rollUp = false;
        // A pressure door's (PlacedDoor::slides): slid along the wall into it as it opens, from closedYaw to openYaw the way along
        // it is (Door::angle, as a hinged door's swing), not swung.
        bool slides = false;
        // Lying flat, swung about its hinge from there (PlacedDoor::flat): how it lies when closed.
        bool flat = false;
        glm::quat flatTurn{1.0f, 0.0f, 0.0f, 0.0f};

        bool IsOpen() const;
        bool IsMoving() const;
    };

    struct Pickup
    {
        // The first drawn piece, which is what the interaction system points at. A weapon is drawn
        // as the same set of parts the player was holding, so a dropped rifle looks like the rifle
        // rather than like one flat-coloured lump of it, and every piece keeps its own texture.
        Entity entity;
        std::vector<Entity> parts;
        // Where each piece sits in the pickup's own frame, so they move together with the body.
        std::vector<glm::mat4> partRest;
        BodyHandle body;
        ItemId item = kInvalidItem;
        int count = 1;
        // What it is carrying, for a weapon somebody dropped. Negative means it has never been
        // fired and comes with its own starting load.
        int rounds = -1;
        int reserve = -1;
        // Where the host last said this is, on a machine that is not the host. Followed rather than
        // simulated: two machines running their own physics for a dropped rifle disagree within a
        // second. Followed smoothly rather than set, because the host speaks thirty times a second
        // and the screen draws twice that: teleporting to each new answer is what made a dropped
        // item fall in visible steps.
        glm::vec3 netPosition{0.0f};
        glm::quat netRotation{1.0f, 0.0f, 0.0f, 0.0f};
        bool netValid = false;
        bool alive = true;
    };

    // A place to refill magazines. The developer map leaves it unlimited so weapons can be
    // exercised without walking back and forth; a real map will give each one a fixed number of
    // refills, because ammunition you can always get more of is not a decision.
    struct AmmoCrate
    {
        Entity entity; // the first of its parts
        std::vector<Entity> parts;
        std::vector<Entity> lidParts;
        glm::vec3 lidRest{0.0f}; // where the lid sits closed
        int refillsLeft = -1;    // -1 is unlimited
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
        // Who is inside, so the interaction can tell "get out" from "somebody else is in there".
        // Without it a locker could only ever be entered, which is why leaving one was never sent
        // to anybody and everybody else saw it shut for the rest of the game.
        uint8_t occupant = 0;
        // Its shell's colliders, so a new game can take them away with it rather than leaving a second
        // set on top of the first.
        std::vector<BodyHandle> bodies;
    };

    // `weapons` is optional and only affects appearance: with it, a dropped rifle looks like the
    // rifle rather than like a block.
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
               const ItemDatabase& items, const WeaponDatabase* weapons = nullptr);
    void Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);
    // How many doors there are; and every door from `first` on taken away (an outpost's buildings' doors, added after everything
    // else: OutpostInteriors), as Clear takes each.
    size_t DoorCount() const { return m_doors.size(); }
    void RemoveDoorsFrom(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions, size_t first);

    // What a generated facility puts in the world, after everything Build does: doors in its doorways,
    // lockers against its walls, ammunition crates, and items to find.
    struct PlacedDoor
    {
        // What kind of door it is, each its own model (doors.py): a room's own -- painted, a strip of glass to see through, a lever
        // handle, a kick plate; a security door, plain steel with a card reader, for what is kept locked; a heavy one, thick steel,
        // hazard-striped at its foot, for the machinery and the ways down under the ground; a way out's, with its push bar; and an
        // airlock's, steel with a round port, hazard-striped up its edges.
        enum class Style : uint8_t
        {
            Room,
            Security,
            Heavy,
            Exit,
            Airlock
        };
        glm::vec3 hinge{0.0f};
        float closedYaw = 0.0f;
        float openYaw = 0.0f;
        float width = 1.1f;
        float height = 2.05f;
        bool locked = false;
        bool hatch = false; // a vent's grille hatch over a crawlspace's mouth, not a doorway's door
        // Lying flat (a ceiling vent's grille: FacilityLayout::drops), not standing: its hinge along the world's way `flatYaw` turns
        // +z to, the panel reaching along the way it turns +x to; closedYaw and openYaw then how far it is swung down off flat.
        bool flat = false;
        float flatYaw = 0.0f;
        bool rollUp = false; // a roller shutter, a vehicle bay's (FacilityLayout::Exit::bay), whatever its style: rolled up, not swung
        // A pressure door, a way out's airlock's (FacilityMap's Vestibule): a thick steel slab slid sideways into the wall on its
        // hinge's side, not swung.
        bool slides = false;
        Style style = Style::Room;
        // The airlock's other door, as an index into the same Placements' doors (-1: none): the two are never open together --
        // opening one shuts the other, and it opens when that one is shut and the air has cycled.
        int partner = -1;
    };
    struct PlacedThing
    {
        glm::vec3 position{0.0f};
        float yaw = 0.0f; // which way it faces out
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

    // Advances door swings. Called from the fixed update, before physics steps.
    void Update(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions, float dt);

    bool ToggleDoor(int index, InteractionSystem& interactions);
    // Whether the player here has a keycard in hand, so a locked door says it can be unlocked.
    void SetHaveKeycard(bool have) { m_haveKeycard = have; }
    void SetDoorOpen(int index, bool open, InteractionSystem& interactions);

    Door* GetDoor(int index);
    Pickup* GetPickup(int index);
    HidingSpot* GetHidingSpot(int index);
    AmmoCrate* GetAmmoCrate(int index);
    // Takes one refill. False when the crate has nothing left, so the caller can say so rather than
    // silently doing nothing.
    bool DrawFromAmmoCrate(int index, InteractionSystem& interactions);

    // Removes a pickup from the world, for when it goes into a bag.
    bool ConsumePickup(int index, Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);

    // Creates a new pickup, for when something is dropped back out.
    // `rounds` and `reserve` are what a dropped weapon is carrying; negative means it uses whatever
    // the weapon starts with, which is what everything that is not a weapon passes.
    int SpawnPickup(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics,
                    InteractionSystem& interactions, const ItemDatabase& items, ItemId item, int count,
                    const glm::vec3& position, const glm::vec3& velocity, int rounds = -1,
                    int reserve = -1, int atIndex = -1);

    // Which record a new pickup goes into: the one the host asked for, or the first free one, or a
    // new one on the end. Separated out because it is the part two machines have to agree on and
    // everything else about spawning a pickup needs a renderer.
    static int ChooseSlot(const std::vector<Pickup>& existing, int requested);

    // Eases every replicated pickup towards where the host last said it was. Called on machines that
    // are not the host, once a frame.
    void FollowNetworkState(PhysicsWorld& physics, float dt);
    // Records where the host says a pickup is. Nothing moves until FollowNetworkState runs.
    void SetNetworkState(int index, const glm::vec3& position, const glm::quat& rotation);

    const std::vector<Door>& Doors() const { return m_doors; }
    const std::vector<Pickup>& Pickups() const { return m_pickups; }
    const std::vector<HidingSpot>& HidingSpots() const { return m_hidingSpots; }
    const std::vector<AmmoCrate>& AmmoCrates() const { return m_ammoCrates; }

private:
    Transform DoorPanelTransform(const Door& door) const;
    // Where its solid body is: the panel's, but for a roller shutter's, which slides on up past the doorway's head as it rolls, out of
    // the way, the drawn panel shrinking into its drum.
    Transform DoorBodyTransform(const Door& door) const;
    int AddDoor(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                const glm::vec3& hinge, float closedYaw, float openYaw, const glm::vec3& panelSize,
                const std::string& name, bool registerInteractable, const std::string& model = "door_room", const MeshData* shape = nullptr);
    int AddLocker(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions,
                  const glm::vec3& position, float yaw);
    int AddAmmoCrate(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const glm::vec3& position,
                     float yaw);
    // Removes a pickup from the world, whether it was taken or fell out of the level.
    void Despawn(Pickup& pickup, Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);

    std::vector<Door> m_doors;
    float m_clock = 0.0f; // (for the airlocks' lights' pulse)
    bool m_haveKeycard = false;
    std::vector<Pickup> m_pickups;
    // Every pickup ever spawned, counted, so a reused slot does not land the same way twice.
    uint32_t m_dropSerial = 0;
    std::vector<HidingSpot> m_hidingSpots;
    std::vector<AmmoCrate> m_ammoCrates;
    // Held only so pickups can be built with the real weapon models. Appearance, never behaviour.
    const WeaponDatabase* m_weapons = nullptr;
    // Where the images a dropped weapon's parts name are loaded from. Null in a headless test,
    // which then draws them in their material colours.
    TextureLibrary* m_textures = nullptr;

public:
    void SetTextures(TextureLibrary& textures) { m_textures = &textures; }

private:
    // Meshes reused by pickups spawned at runtime.
    std::vector<MeshHandle> m_itemMeshes;
};

} // namespace pred
