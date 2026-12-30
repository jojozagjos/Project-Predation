#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Cinematic/Cinematic.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/LevelLights.h"
#include "Game/World/OutpostProps.h"
#include "Game/World/OutpostStyle.h"
#include "Game/World/ShipLayout.h"
#include "Game/World/ShipPanels.h"
#include "Game/World/Vehicles.h"
#include "Game/World/WayIn.h"
#include "Game/World/WorldObjects.h"

#include <glm/common.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
struct Sprite;
class MeshLibrary;

namespace ShipSpec
{
// Where the ship is in the world
inline constexpr glm::vec3 kOrigin{-1500.0f, 0.0f, 0.0f};
// Landed at a hub, where the ground is under the ship
inline constexpr float kFieldGround = -2.6f;
inline constexpr float kReach = 600.0f;
// Its one deck, the top of its floor
inline constexpr float kDeck = 0.0f;
// Where the shuttle rests in its bay, on the bay doors, in the ship's own frame
inline constexpr glm::vec3 kShuttleHome{0.0f, 0.0f, 13.3f};
// Under way to a site the ship flies bow first at the planet
inline constexpr glm::vec3 kTravelHeading{0.0f, -0.08f, -1.0f};
// The shuttle's cabin, from its lamp
inline constexpr glm::vec3 kShuttleCabinMin{-2.25f, -2.7f, -6.6f};
inline constexpr glm::vec3 kShuttleCabinMax{2.25f, 0.08f, 4.55f};
// Round the biggest ship there is, as it stands at a pad
inline constexpr glm::vec4 kLargestShip{-19.0f, -25.0f, 19.0f, 40.0f};
// The light of the shuttle's cabin lamp
inline int AddShuttleLamp(LevelLights& lights, const glm::vec3& at)
{
    return lights.AddLamp(at, glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f, 0.95f, 0.85f), 26.0f, 9.0f, 45.0f, 100.0f);
}
inline void ShuttleCabinBounds(const CinePose& lamp, glm::vec3& min, glm::vec3& max)
{
    min = glm::vec3(1e9f);
    max = glm::vec3(-1e9f);
    for (int corner = 0; corner < 8; ++corner)
    {
        const glm::vec3 local{(corner & 1) ? kShuttleCabinMax.x : kShuttleCabinMin.x, (corner & 2) ? kShuttleCabinMax.y : kShuttleCabinMin.y,
                              (corner & 4) ? kShuttleCabinMax.z : kShuttleCabinMin.z};
        const glm::vec3 at = lamp.position + lamp.rotation * local;
        min = glm::min(min, at);
        max = glm::max(max, at);
    }
}
// Where cinematics fly the ship
inline constexpr glm::vec3 kStage{-1500.0f, 300.0f, -2600.0f};
inline constexpr float kStageReach = 900.0f;
} // namespace ShipSpec

// A kind of ship
struct ShipKind
{
    const char* id;
    const char* registered; // painted on the hull, and on the screens
    const char* nickname;   // what its crews call it
    const char* maker;
    const char* hullModel;
    const char* interiorModel;
    int64_t price = 0;        // new, at a ship yard
    const char* summary = ""; // what it has, as the yard lists it
    bool starter = false;
    // How many slots she has for modules
    int slots = 0;
    // What she is best at, or worst
    float pace = 1.0f;
    float trade = 1.0f;
    float launchNoise = 1.0f;
    bool rescue = false;
    const char* trait = ""; // the same, as the yard lists it
};
inline constexpr ShipKind kStarterShip{"promise", "MV Halloran's Promise", "the Promise", "Brennan-Holt BH-9 utility hauler", "promise_hull",
                                       "promise_interior", 0, "One deck. Cockpit, ops room, four bunks, galley, loadout room, bay, engine room. No slots.", true, 0, 2.2f, 1.0f, 1.0f, false,
                                       "Slow."};
// The later ships, smallest first, each its own shape
inline const ShipKind kShipKinds[] = {
    kStarterShip,
    {"lantern", "CSV Corwin's Lantern", "the Lamp", "Sable-class freighter", "lantern_hull", "lantern_interior", 7500,
     "Freighter, two decks forward. A folding stair under her nose into the entry hall, the flight deck over it, a bunk room; three module rooms off the spine; the bay aft.", false, 3, 0.8f, 1.0f, 1.0f, false, "Fastest of the fleet."},
    {"galloway", "MV Galloway Star", "Gally", "Tarrant T-60 hauler", "galloway_hull", "galloway_interior", 15000,
     "Hauler, all on one deck. A boarding ladder out of her port side into the hall; the bridge, briefing room and bunks forward; four module rooms; the bay and engine room aft.", false, 4, 1.4f, 1.15f, 1.0f, false, "Samples and salvage sell for 15% more."},
    {"longwatch", "ESV Long Watch", "the Watch", "Meridian-class twin hull", "longwatch_hull", "longwatch_interior", 26000,
     "Twin hull, all on one deck. A gangway out of the port hull's bow into the entry; the bridge and hall in the middle, the bay behind; three module rooms down each side hull.", false, 6, 1.1f, 1.0f, 0.4f, false, "Quiet shuttle launches."},
    {"atlas", "CHV Atlas Benedict", "Big Ben", "Atlas-class carrier", "atlas_hull", "atlas_interior", 42000,
     "Carrier, two decks. A wide ramp out of her port side into the fore hall; the briefing room and bunks forward, the bridge up a stair; eight module rooms round the bay; a sensor tower to starboard.", false, 8, 1.3f, 1.0f, 1.0f, true, "Recovery crew aboard. A lost crew costs half and keeps its contract."},
};
// A kind by its id, or null
const ShipKind* FindShipKind(const std::string& id);

// How the ship looks
struct ShipHullLook
{
    glm::vec3 primary{0.26f, 0.27f, 0.285f};
    glm::vec3 secondary{0.09f, 0.095f, 0.1f};
    glm::vec3 accent{0.92f, 0.52f, 0.14f};
    int pattern = 0; // HullPattern::kNames
    int drive = 0;
    int sensors = 0; // a mast; then a dish
    std::vector<std::string> modules; // in each slot, its key
    bool operator==(const ShipHullLook& other) const = default;
};

// Which outpost the ship stands at
struct FieldLook
{
    uint32_t seed = 0;
    glm::vec3 ground{0.4f};
    glm::vec3 rock{0.3f};
    OutpostStyle style;
    int berth = 0; // on which of its pads
    Outpost::Trees trees = Outpost::Trees::Any;
    std::string land; // a test's own shape of land and its water
    bool operator==(const FieldLook& other) const = default;
};

// The crew's own ship
class ShipMap
{
public:
    // Before the site is built
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    // The kind of ship everybody is aboard (the campaign's, kShipKinds)
    static const ShipKind& Kind();
    void SetKind(Scene& scene, MeshLibrary& meshes, const std::string& id);
    // A later kind's rooms, as its model lays them out
    static const ShipLayout* Layout();
    // Its ladders, in the world
    const std::vector<Ladder>& Ladders() const { return m_ladders; }
    // Its lifts, in the world
    const std::vector<FacilityMap::Lift>& Lifts() const { return m_lifts; }
    // Its outside made again for a look (colours, engines, sensors, modules)
    // `aside`: made on another thread first, and shown once it is
    void SetLook(Scene& scene, MeshLibrary& meshes, const ShipHullLook& look, bool aside = false);
    const ShipHullLook& Look() const { return m_look; }
    // The outside for a look, in the ship's frame
    static ModelAsset HullModel(const ShipHullLook& look, bool stage = false);
    // Another of these ships, its outside shut up, and its legs down
    static ModelAsset VisitorHull(const ShipKind& kind, const ShipHullLook& look);
    // Every ship's models read on another thread, so none is read when it is first wanted
    static void ReadModels();
    static ModelAsset VisitorLegs(const ShipKind& kind, const ShipHullLook& look, bool feet);
    // A hull seen from right over it, its bow at the top: `size` square, four bytes a point. Any thread
    static std::vector<uint8_t> TopView(const ModelAsset& hull, int size);
    // Whether a part of a hull's model (or the rooms') is on a ship with this look
    static bool PartShown(std::string& name, const ShipHullLook& look);
    // Where each of her slots is, in her own frame
    static std::vector<glm::vec3> SlotPlaces();
    // What is in its rooms, the solid_ boxes with it
    static ModelAsset FittingsModel(const ShipHullLook& look);
    // The starter's boarding hatch in the ops room's port side
    static ModelAsset HatchModel();
    // What has sounded as a later kind's way in worked since this was last asked
    std::vector<WayIn::Cue> TakeWayCues();
    void SetHatchOpen(bool open) { m_hatchOpen = open; }
    // It slides where it is asked to be, solid only when shut
    void UpdateHatch(Scene& scene, MeshLibrary& meshes, float dt, bool blocked);
    static constexpr int kHatchControls = 2;
    CinePose HatchControl(int which) const;
    // The pieces of one of them that light up (Assets/Models/Source/Ships/door_control.py)
    Entity HatchControlPart(int which, const char* name) const;
    // Whether her way in is on its way up or down
    bool WayInMoving() const;
    // Out from the ship's way in, level
    glm::vec3 WayOut() const;
    // The middle of the foot of a later kind's way in, on the ground; false on the first ship
    bool WayFoot(glm::vec3& foot) const;
    // How high her hull is over the ground she stands on, at a place in her own frame, and a great deal where there is none of it
    float Under(const glm::vec2& at) const;
    // What stands round her at a station, moved off by so much, and seen before she is there
    void MoveField(Scene& scene, const glm::vec3& off);
    void SetFieldHeld(Scene& scene, bool held);
    // Where each lift jet of the ship shown on the stage blows from, in the world
    std::vector<glm::vec3> LiftJets(const Scene& scene) const;
    // What her engines and lift jets are throwing out
    void Plumes(const Scene& scene, double seconds, float air, const glm::vec3& smoke, float ground, std::vector<Sprite>& sprites) const;
    // The lamps kept ready for its rooms' ceilings (and its lifts' cars)
    static constexpr size_t kCeilingLamps = 320;

    // The shuttle bay is a sealed compartment
    void SealBay();
    // Its air pumped out to the tanks over `seconds`, or back in
    void PumpBay(bool out, float seconds);
    // No air in it, the doors shut and locked, now
    void EmptyBay();
    // Each frame
    void UpdateBay(Scene& scene, MeshLibrary& meshes, float dt, bool blocked, bool settle);
    // Its pressure
    float BayPressure() const { return m_bayPressure; }
    bool BayLocked() const { return m_baySealed; }
    bool BayPumping() const { return m_bayRate > 0.0f; }
    bool BayFilling() const { return m_bayRate > 0.0f && m_bayTarget > m_bayPressure; }
    bool BayDoorsShut() const { return m_pressureDoors[0].slide <= 0.0f && m_pressureDoors[1].slide <= 0.0f; }
    // Whether a point is in a pressure door's way, where it shutting would catch somebody
    static bool InBayDoorway(const glm::vec3& point);
    // A pressure door (0 forward, 1 aft)
    static ModelAsset PressureDoorModel(int which);
    // The landing gear, wanted down or up, and the boarding stair, out or in
    void SetGear(bool rooms, bool stage);
    // How far the stage ship's feet are out past where they stand, with less weight on them or more
    void SetGearReach(float metres) { m_gearReach = metres; }
    // How high the stage ship is where it stands
    float StageStands() const { return (m_stageAtShip ? ShipSpec::kOrigin : ShipSpec::kStage).y; }
    static constexpr float kGearTravel = 0.24f;
    void SetStair(bool rooms, bool stage);
    // The stage's straight to how they are wanted
    void SnapStage();
    // Each leg folding down from its hinge under the belly to stand on, or up against it
    void UpdateFittings(Scene& scene, MeshLibrary& meshes, float dt);
    // Their pieces put where the ship is shown
    void PlaceFittings(Scene& scene);
    // A leg's pieces
    static ModelAsset GearStrutModel();
    static ModelAsset GearPistonModel();
    static ModelAsset GearFootModel();
    static ModelAsset PodDoorModel(int side);
    static ModelAsset StairLandingModel();
    static ModelAsset StairRampModel();
    // Where that is, out from the landing's edge, as far down as this
    static CinePose StairRampPose(float down);
    // The stair's rail along one side of the ramp, and the post at one side of the landing
    static ModelAsset StairRailModel(int side);
    static ModelAsset StairPostModel(int side);
    // The flap over the stair's slot, in the hull's paint, about its hinge along its foot
    static ModelAsset StairFlapModel(const glm::vec3& paint);
    static glm::vec3 GearHinge(int leg);
    static int LegCount();
    // The flap over the way in, or false with none
    static bool WayFlap(const ShipLayout::Ramp& ramp, const ShipHullLook& look, WayIn::Piece& piece);
    // The pods the legs fold into, under the belly
    static void GearHousings(ModelAsset& hull, const glm::vec3& shell);
    void PaintGear(Scene& scene);
    // Whether the ship is standing at an outpost
    void SetField(Scene& scene, MeshLibrary& meshes, bool shown, const FieldLook& look);
    // The outpost's streets and yards made, not shown yet, for the ship on its way down to it
    void MakeField(Scene& scene, MeshLibrary& meshes, const FieldLook& look);
    // Not wanted after all: gone the next time it is set
    void DropField() { m_fieldAhead = false; }
    // For the cinematics of taking off and setting down
    void SetStageAtShip(bool atShip);
    const FieldLook& Field() const { return m_fieldLook; }
    bool Built() const { return m_built; }
    // The structure the outpost round it is part of (PhysicsWorld::SetOverlapGroup)
    uint32_t FieldGroup() const { return m_fieldGroup; }

    // Whether a point is near enough the ship that the sky round it is space
    bool Contains(const glm::vec3& point) const;
    // Round everything in the ship's rooms, in the world
    static void RoomBounds(glm::vec3& low, glm::vec3& high);
    bool InHangar(const glm::vec3& point) const;
    // Whether a point is inside the ship's rooms, and whether it is in the boarding door's way
    static bool Aboard(const glm::vec3& point);
    // Within its hull or that close to it, where no weather gets
    static bool Enclosed(const glm::vec3& point, float margin);
    static bool InDoorway(const glm::vec3& point);
    // Where each player stands arriving aboard
    glm::vec3 Spawn(uint8_t player) const;
    float SpawnYaw() const;
    // The middle of the loadout locker's screen, in the loadout room, turned to face the room
    CinePose LoadoutLocker() const;
    // Where the suit locker stands (Assets/Models/Source/Ships/suit_locker.py)
    CinePose SuitLocker() const;
    const std::vector<BodyHandle>& SuitLockerBodies() const { return m_suitLockerBodies; }
    // Where the navigation console stands, facing where people stand at it
    CinePose BriefingConsole() const;
    // The ship's lesser screens, each showing one thing
    enum class PanelPage : uint8_t
    {
        Navigation,
        Comms,
        Bay,
        Chart // the navigation table's top
    };
    struct Panel
    {
        PanelPage page = PanelPage::Navigation;
        CinePose pose;
        glm::vec2 size{0.5f};
    };
    std::vector<Panel> Panels() const;
    // A later ship's rooms' panelling, in the ship's frame
    static std::vector<ShipPanels::Piece> PanelsOf(const ShipLayout& layout, const ModelAsset& fittings);
    // The middle of the helm's top, in the cockpit, between the seats
    CinePose Helm() const;
    // The ship's terminal
    CinePose OpsTerminal() const;
    static constexpr float kTerminalWide = 1.5f;
    static constexpr float kTerminalHigh = 0.89f;
    // A half of the briefing screen (0 the top), and how wide it is
    CinePose BriefingScreen(int index, float& width) const;
    // How high a half is for its width (BriefingPicture's kHigh over kWide)
    static constexpr float kBriefingAspect = 364.0f / 1056.0f;
    static constexpr float kBriefingWide = 1.8f;
    // What WorldObjects puts aboard
    const WorldObjects::Placements& Placements() const { return m_placements; }

    VehicleProp& Shuttle() { return m_shuttle; }
    // The lamp in its cabin
    // The lamps of the briefing room turned down to a share
    void DimBriefing(float share);
    // The outpost's lamps under the open sky, by how strong the sun is on the ground
    void LightField(float sun, float dt);
    int ShuttleLamp() const { return m_shuttleLamp; }
    const VehicleProp& Shuttle() const { return m_shuttle; }
    VehicleProp& BayDoors() { return m_bayDoors; }
    // The bay's floods over its floor doors
    void LightBayDoors(Scene& scene, LevelLights& lights);
    const VehicleProp& BayDoors() const { return m_bayDoors; }
    // The outside of it, round the rooms
    VehicleProp& Hull() { return m_hull; }
    VehicleProp& StageHull() { return m_stageHull; }

    // Only the ship that belongs in the picture taken from `eye`
    void ShowFor(Scene& scene, const glm::vec3& eye, bool title = false);

    // Under way: specks of dust going past the windows at `speed` metres a second (0, none)
    void UpdateDust(Scene& scene, MeshLibrary& meshes, float speed, float dt);

    // The engines' glow
    void SetEngines(Scene& scene, float burn);
    float Engines() const { return m_burn; }
    void SetLift(Scene& scene, float lift);
    float Lift() const { return m_lift; }

    // What a cinematic measures from aboard
    void Anchors(std::map<std::string, CinePose>& anchors) const;
    // Where the fittings' model puts something by name, in the world
    static CinePose Fitting(const std::string& name);
    // Every seat aboard (the fittings' "sit" markers)
    struct Chair
    {
        CinePose at;
        float high = 0.0f;
        bool here = true;
    };
    const std::vector<Chair>& Chairs() const { return m_chairs; }
    int ChairsMade() const { return m_chairsMade; }

    static glm::vec3 ToWorld(const glm::vec3& local) { return ShipSpec::kOrigin + local; }
    // The rooms of a deck (0 lower, 1 upper), as rectangles in the ship's frame (x0, z0, x1, z1)
    static std::vector<glm::vec4> DeckPlan(int deck);

private:
    bool m_built = false;
    // What the kind of ship it is now is built of, apart from what every kind shares
    void BuildKind(Scene& scene, MeshLibrary& meshes);
    void ClearKind(Scene& scene);
    std::vector<MeshHandle> m_meshes;
    MeshLibrary* m_meshLibrary = nullptr;
    std::vector<Ladder> m_ladders;
    std::vector<FacilityMap::Lift> m_lifts;
    std::vector<int> m_liftLamps;
    std::vector<int> m_briefingLamps;
    // Its lamps, kept ready when it is first built
    std::vector<int> m_lampPool[3];
    WorldObjects::Placements m_placements;
    VehicleProp m_shuttle;
    int m_shuttleLamp = -1;
    VehicleProp m_bayDoors;
    // What is in the rooms (FittingsModel), and its solid boxes
    VehicleProp m_fittings;
    std::vector<BodyHandle> m_fittingBodies;
    VehicleProp m_suitLocker;
    VehicleProp m_hatchControls[kHatchControls];
    std::vector<BodyHandle> m_suitLockerBodies;
    std::vector<Chair> m_chairs;
    int m_chairsMade = 0;
    void BuildFittings(Scene& scene, MeshLibrary& meshes, std::shared_ptr<ModelAsset> made = nullptr);
    void ClearFittings(Scene& scene);
    VehicleProp m_hull;
    VehicleProp m_panes; // the glass in its windows
    // Its outside solid as it is shaped
    BodyHandle m_hullBody{};
    void MakeHullSolid(const PhysicsWorld::PreparedMesh& shell);
    VehicleProp m_stageHull;
    // The gear and the stair round the rooms ([0]) and on the stage ([1])
    VehicleProp m_struts[2][ShipLayout::kMaxLegs];
    VehicleProp m_pistons[2][ShipLayout::kMaxLegs];
    VehicleProp m_feet[2][ShipLayout::kMaxLegs];
    VehicleProp m_podDoors[2][ShipLayout::kMaxLegs][2];
    VehicleProp m_stairLanding[2];
    VehicleProp m_stairRamp[2];
    // Its rails either side of the ramp and either side of the landing, which fold flat before it goes in
    VehicleProp m_stairRails[2][2];
    VehicleProp m_stairPosts[2][2];
    VehicleProp m_stairFlap[2];
    float m_gearDown[2] = {0.0f, 0.0f};
    float m_gearRising[2] = {0.0f, 0.0f}; // 1 folding away, 0 coming down, eased between
    bool m_gearWanted[2] = {false, false};
    float m_gearReach = 0.0f;
    float m_stairOut[2] = {0.0f, 0.0f};
    bool m_stairWanted[2] = {false, false};
    bool m_stairSolid = false;
    bool m_fittingsSet = false;
    void ShowFittings(Scene& scene, int which);
    static void FarVisible(Scene& scene, VehicleProp& prop);
    PhysicsWorld* m_physics = nullptr;
    LevelLights* m_lights = nullptr;
    uint32_t m_group = 0;
    uint32_t m_fieldGroup = 0;
    VehicleProp m_hatch;
    // A later kind's ways in
    struct RampDoor
    {
        WayIn way;
        std::vector<VehicleProp> props;  // its pieces
        std::vector<BodyHandle> bodies;  // and their solids, in turn
        float down = 0.0f;
        float shutting = 0.0f;
        bool moving = false;
        bool shown = false;
    };
    // Its ramps' props made again, each where it stands
    void BuildRamps(Scene& scene, MeshLibrary& meshes);
    // The flap over the headroom cut in her skin past the way in, as one of its pieces
    void ClearRamps(Scene& scene);
    std::vector<RampDoor> m_ramps;
    void UpdateRamps(Scene& scene, float dt, bool blocked);
    std::vector<WayIn::Cue> m_wayCues;
    float m_wayClock = 0.0f;
    std::array<int, 2> m_wayLamps{-1, -1}; // the floodlights at it (WayIn::lamps)
    // The bay's pressure doors (forward, aft)
    struct PressureDoor
    {
        VehicleProp prop;
        float slide = 1.0f;
        bool solid = false;
    };
    PressureDoor m_pressureDoors[2];
    float m_bayPressure = 1.0f;
    float m_bayTarget = 1.0f;
    float m_bayRate = 0.0f; // of a full atmosphere a second
    bool m_baySealed = false;
    // Its warning beacons
    int m_bayWarnLamps[2] = {-1, -1};
    std::vector<Entity> m_bayBeacons;
    float m_bayBeaconClock = 0.0f;
    bool m_hatchOpen = false;
    bool m_hatchSolid = false;
    float m_hatchSlide = 0.0f; // 0 shut, 1 open
    VehicleProp m_fieldDressing;
    // The outpost's beacons
    std::vector<Entity> m_fieldBeacons;
    float m_beaconClock = 0.0f;
    void ClearBeacons(Scene& scene);
    VehicleProp m_field;
    OutpostProps m_fieldThings;
    bool m_fieldShown = false;
    bool m_fieldAhead = false;
    FieldLook m_fieldLook;
    // The lamps kept ready for whichever outpost it is, round the rooms
    std::vector<int> m_fieldLamps;
    std::vector<bool> m_fieldLampsOpen; // whether each is under the open sky, empty until looked at
    float m_fieldLit = -1.0f;
    ShipHullLook m_look;
    // Her outsides, and her rooms where a module changed, for the look being made
    struct Making
    {
        std::shared_ptr<ModelAsset> hull;
        std::shared_ptr<ModelAsset> stage;
        std::shared_ptr<ModelAsset> fittings;
        PhysicsWorld::PreparedMesh solid; // where what is solid of her changed
    };
    std::future<Making> m_making;
    ShipHullLook m_makingLook;
    const ShipKind* m_makingKind = nullptr;
    std::vector<Entity> m_entities;
    // The bay's flood lamps
    std::vector<int> m_bayFloods;
    bool m_bayLitOpen = false;
    std::vector<BodyHandle> m_bodies;
    float m_burn = 0.0f;
    float m_lift = 0.0f;
    // Which ship is being shown
    bool m_showingStage = true;
    bool m_showingTitle = false;
    // Whether the stage is where the ship stands, for taking off and setting down (SetStageAtShip)
    bool m_stageAtShip = false;
    bool m_showSet = false;
    bool m_hullsFar = false;
    bool m_fieldAway = false; // a station's, off from where the ship is
    struct Speck
    {
        Entity entity;
        glm::vec3 at{0.0f}; // in the ship's frame
    };
    std::vector<Speck> m_dust;
    bool m_dustShown = false;
    AABB m_dustHull{glm::vec3(-8.0f, -4.0f, -24.0f), glm::vec3(8.0f, 9.0f, 34.0f)}; // her outside, where none of it goes
    const ModelAsset* m_dustHullOf = nullptr; // and which hull that was measured off
    uint32_t m_dustSeed = 12345u;
};

} // namespace pred
