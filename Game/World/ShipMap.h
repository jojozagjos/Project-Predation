#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Cinematic/Cinematic.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/LevelLights.h"
#include "Game/World/OutpostStyle.h"
#include "Game/World/ShipLayout.h"
#include "Game/World/Vehicles.h"
#include "Game/World/WayIn.h"
#include "Game/World/WorldObjects.h"

#include <glm/common.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pred
{

class MeshLibrary;

namespace ShipSpec
{
// Where the ship is in the world: well away from the testing area and the sites, in a space of its own. Wherever the
// eye is within kReach of it, the sky is space.
inline constexpr glm::vec3 kOrigin{-1500.0f, 0.0f, 0.0f};
// Landed at a hub, where the ground is under the ship (its legs reach down to it).
inline constexpr float kFieldGround = -2.6f;
inline constexpr float kReach = 600.0f;
// Its one deck, the top of its floor; the shuttle bay is twice as tall as the rest.
inline constexpr float kDeck = 0.0f;
// Where the shuttle rests in its bay, on the bay doors, in the ship's own frame.
inline constexpr glm::vec3 kShuttleHome{0.0f, 0.0f, 11.5f};
// Under way to a site the ship flies bow first at the planet: dead ahead, a touch low, in the cockpit's windows.
// Not quite a unit vector; normalise it.
inline constexpr glm::vec3 kTravelHeading{0.0f, -0.08f, -1.0f};
// The shuttle's cabin, from its lamp (shuttle.py: the lamp at 0 3.3 -1, the deck at 0.7, the inside of the roof 3.39, from the
// cockpit's nose to the airlock's outer door): all its lamp lights, so none of it comes through the roof.
inline constexpr glm::vec3 kShuttleCabinMin{-2.25f, -2.7f, -5.6f};
inline constexpr glm::vec3 kShuttleCabinMax{2.25f, 0.08f, 4.3f};
// The biggest ship there will be, as it stands at a pad (x0, z0, x1, z1 in the ship's frame): every kind's hull and its legs inside
// it (each kind is drawn up to fit: the bay where every ship has it, so they reach forward and out more than aft). Every pad a ship
// sets down on holds it, and nothing tall stands on it (a test).
inline constexpr glm::vec4 kLargestShip{-28.0f, -70.0f, 28.0f, 48.0f};
// The light of the shuttle's cabin lamp: the warm white of the panel in its ceiling it shines from (the model's
// fx_cabin_light). Only the light -- the panel is the model's own, so no fitting of its own as well.
inline int AddShuttleLamp(LevelLights& lights, const glm::vec3& at)
{
    return lights.AddLamp(at, glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(1.0f, 0.95f, 0.85f), 7.0f, 6.0f, 45.0f, 100.0f);
}
// That box round a shuttle's lamp where it now is, turned as the shuttle is.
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
// Where cinematics fly the ship: its outside again, in open space well away from where everybody is standing in it, so
// it can go off into the distance and come back without leaving anybody's rooms behind in space.
inline constexpr glm::vec3 kStage{-1500.0f, 300.0f, -2600.0f};
inline constexpr float kStageReach = 900.0f;
} // namespace ShipSpec

// A kind of ship (you, 2026-12-07: several kinds, each looking and feeling its own; the starter the worst of them): what it is
// called, who made it, and its models -- the hull's outside and what is in its rooms, made in Blender (Assets/Models/Source/Ships,
// a script each) and read as made, their empties where the game puts things (ShipMap::Fitting). The starter's rooms are laid by
// hand (ShipMap); every later ship's are read from the markers in its fittings' model (ShipLayout).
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
    bool starter = false;     // laid out by hand (ShipMap's own rooms), not from its model's markers
    // How many slots she has for modules (MASTER_PLAN, how the game progresses: a frame's compartments, each a module's room
    // when one is bought for it at a yard -- ArmouryRules::Module, CampaignState::modules). The starter has none.
    int slots = 0;
    // What she is best at, or worst (you, 2026-12-14: each worth having for something). How long everything takes her, flying, against an
    // even ship (Travel::Drive); what her hold's samples and salvage fetch; how far off her shuttle's launch is heard; and how much of
    // what losing the whole crew costs she lets off, their contract with it (none, or half of it and the contract kept).
    float pace = 1.0f;
    float trade = 1.0f;
    float launchNoise = 1.0f;
    bool rescue = false;
    const char* trait = ""; // the same, as the yard lists it
};
inline constexpr ShipKind kStarterShip{"promise", "MV Halloran's Promise", "the Promise", "Brennan-Holt BH-9 utility hauler", "promise_hull",
                                       "promise_interior", 0, "One deck. Cockpit, ops room, four bunks, galley, loadout room, bay, engine room. No slots.", true, 0, 2.2f, 1.0f, 1.0f, false,
                                       "Slow."};
// The later ships, smallest first, each its own shape (MASTER_PLAN, Phase 10; you, 2026-12-08): every one carries the same shuttle in
// the same sealed bay, but is built round it differently, and has its own way in.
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
// A kind by its id, or null.
const ShipKind* FindShipKind(const std::string& id);

// How the ship looks: its colours, and what its upgrades and modules have put on it. A different look is a new outside, and different
// modules new rooms in its slots.
struct ShipHullLook
{
    glm::vec3 primary{0.26f, 0.27f, 0.285f};
    glm::vec3 secondary{0.09f, 0.095f, 0.1f};
    glm::vec3 accent{0.92f, 0.52f, 0.14f};
    int drive = 0;   // engines: more of them and bigger with each tier
    int sensors = 0; // a mast; then a dish; then arrays
    std::vector<std::string> modules; // in each slot, its key (CampaignState::modules; none or "" for an empty one): its room and its part outside
    bool operator==(const ShipHullLook& other) const = default;
};

// Which outpost the ship stands at -- Kestrel Station, or another world's planned from its seed (Outpost) -- and the colours of
// that world's ground and rock.
struct FieldLook
{
    bool kestrel = true;
    uint32_t seed = 0;
    glm::vec3 ground{0.4f};
    glm::vec3 rock{0.3f};
    OutpostStyle style;
    bool operator==(const FieldLook& other) const = default;
};

// The crew's own ship: small, cramped, working, and where everybody is between expeditions.
//
// One deck, laid out along its spine in the ship's own frame with its bow towards -z, a section after another:
//   cockpit       the helm under the windows, two seats, the navigation table (the console the system map opens at) behind
//                 them, windows ahead and to either side
//   ops room      the crew's meeting room: the table with a chair for everybody, the two screens on its forward wall, the
//                 terminal desk, jump seats, a bench; the boarding hatch in its port side
//   crew section  a corridor between the bunks and the galley to port and the loadout room (the loadout locker, the suit
//                 locker, the gear locker, ammunition, the air tanks at its end) to starboard
//   shuttle bay   twice as tall and sealed, the shuttle parked on the bay doors in its floor
//   engine room   aft, the reactor and the machinery
// The engine lays out the rooms (walls, floors, doors, what is solid); the models made in Blender are the hull outside and
// the fittings inside (kStarterShip's hullModel and interiorModel), and the markers in them say where the screens, seats,
// lockers, lamps and the crew's places are. The hull is that model in the ship's look (HullModel), so a cinematic outside
// sees the ship everybody is standing in: the shuttle drops out through its belly, and the cockpit's windows are windows in
// it. Upgrades are to add sections along the spine; its outside is made again whenever its look changes.
class ShipMap
{
public:
    // Before the site is built: a site that is rebuilt takes away every lamp added after its own.
    void Build(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    // The kind of ship everybody is aboard (the campaign's, kShipKinds): its rooms, its outside and its fittings. Another kind is
    // built in its place -- the bay, the shuttle in it and the outpost round it staying as they are (every kind's bay is the same).
    static const ShipKind& Kind();
    void SetKind(Scene& scene, MeshLibrary& meshes, const std::string& id);
    // A later kind's rooms, as its model lays them out; null for the starter, whose rooms are laid out here by hand.
    static const ShipLayout* Layout();
    // Its ladders, in the world: climbed as a site's are (PlayerController::SetLadders).
    const std::vector<Ladder>& Ladders() const { return m_ladders; }
    // Its lifts, in the world: built and ridden as a site's are (PredationGame::BuildLifts), never without power.
    const std::vector<FacilityMap::Lift>& Lifts() const { return m_lifts; }
    // Its outside made again for a look (colours, engines, sensors, modules), and what is in its rooms where its modules are others;
    // nothing when it already looks so.
    void SetLook(Scene& scene, MeshLibrary& meshes, const ShipHullLook& look);
    const ShipHullLook& Look() const { return m_look; }
    // The outside for a look, in the ship's frame. The stage's has no rooms inside it, so it is filled: a dark core in every
    // section, the boarding door's hatch shut, and lit glass in the cockpit's windows -- or every gap in it was a hole to the sky.
    static ModelAsset HullModel(const ShipHullLook& look, bool stage = false);
    // Whether a part of a hull's model (or the rooms') is on a ship with this look, by the start of its name; the name left without it.
    static bool PartShown(std::string& name, const ShipHullLook& look);
    // Where each of her slots is, in her own frame: the middle of its room, up at its ceiling.
    static std::vector<glm::vec3> SlotPlaces();
    // What is in its rooms, the solid_ boxes with it: the interior's model, each slot as the look's module for it has it.
    static ModelAsset FittingsModel(const ShipHullLook& look);
    // The starter's boarding hatch in the ops room's port side: one door, no airlock (you, 2026-12-07 -- the ship sets down only at
    // outposts and Kestrel, which always have air). It slides aft into its pocket in the wall to open. A later kind has its own way
    // in instead (you, 2026-12-08: never the same stair): machinery in a hole in its floor (ShipLayout::Ramp, WayIn) --
    // the hatch's controls and its being open work them as they work the hatch.
    static ModelAsset HatchModel();
    // What has sounded as a later kind's way in worked since this was last asked, in the world (WayIn::Cue).
    std::vector<WayIn::Cue> TakeWayCues();
    void SetHatchOpen(bool open) { m_hatchOpen = open; }
    // It slides where it is asked to be, solid only when shut -- and, shutting, goes back open while anybody is in its doorway
    // (`blocked`) rather than shutting on them.
    void UpdateHatch(Scene& scene, MeshLibrary& meshes, float dt, bool blocked);
    // Where its controls are: 0 inside on the wall aft of it; 1 outside on the hull beside it.
    static constexpr int kHatchControls = 2;
    CinePose HatchControl(int which) const;
    // The pieces of one of them that light up (Assets/Models/Source/Ships/door_control.py): its lamp, its key that opens, its key that shuts.
    Entity HatchControlPart(int which, const char* name) const;
    // Whether her way in is on its way up or down.
    bool WayInMoving() const;
    // Out from the ship's way in, level: the way its outside control faces, to whoever comes to it.
    glm::vec3 WayOut() const;
    // The lamps kept ready for its rooms' ceilings (and its lifts' cars): enough for the biggest ship's (a test).
    static constexpr size_t kCeilingLamps = 320;

    // The shuttle bay is a sealed compartment (you, 2026-12-07: the shuttle leaving must never open the ship to space). A pressure
    // door in each of its bulkheads -- forward to the crew section, aft to the engine room -- stands open while the bay has air,
    // and shuts and locks before it is pumped down. The air is pumped back into tanks, never let out; the floor doors open only
    // once it is gone, and the pressure doors only once it is back. The launch and return cinematics drive it by their markers
    // (PredationGame::CineMarker, "bay"), so every machine runs it alike.
    // The pressure doors shut and lock.
    void SealBay();
    // Its air pumped out to the tanks over `seconds` (only while both pressure doors are shut), or back in. Back in, the doors
    // unlock and open once it is full.
    void PumpBay(bool out, float seconds);
    // No air in it, the doors shut and locked, now: the shuttle is away, and coming back to it.
    void EmptyBay();
    // Each frame: the pressure, the doors sliding (never shutting on anybody in a doorway: `blocked`), the warning beacons
    // turning while the bay is sealed. With no cinematic running (`settle`), a bay left sealed fills again by itself, so
    // nobody is ever shut out of it.
    void UpdateBay(Scene& scene, MeshLibrary& meshes, float dt, bool blocked, bool settle);
    // Its pressure: 1 a full atmosphere, 0 none.
    float BayPressure() const { return m_bayPressure; }
    bool BayLocked() const { return m_baySealed; }
    bool BayPumping() const { return m_bayRate > 0.0f; }
    bool BayFilling() const { return m_bayRate > 0.0f && m_bayTarget > m_bayPressure; }
    bool BayDoorsShut() const { return m_pressureDoors[0].slide <= 0.0f && m_pressureDoors[1].slide <= 0.0f; }
    // Whether a point is in a pressure door's way, where it shutting would catch somebody.
    static bool InBayDoorway(const glm::vec3& point);
    // A pressure door (0 forward, 1 aft): the slab, inside its bulkhead, that slides to port into it to open.
    static ModelAsset PressureDoorModel(int which);
    // The landing gear, wanted down or up, and the boarding stair, out or in: round the rooms (standing at an outpost) and on the
    // stage (as a cinematic has it). They fold and slide there (UpdateFittings) -- the first time at once. (A later kind's legs are
    // where its model has them, up to ShipLayout::kMaxLegs, stouter for a bigger ship; it has no stair.)
    void SetGear(bool rooms, bool stage);
    void SetStair(bool rooms, bool stage);
    // The stage's straight to how they are wanted: a cinematic starting finds its ship as it begins, not unfolding into it.
    void SnapStage();
    // Each leg folding down from its hinge under the belly to stand on, or up against it; the stair swinging down from the
    // boarding door to the ground, or up level and in under the floor. Solid only standing (the stair, all the way out).
    void UpdateFittings(Scene& scene, MeshLibrary& meshes, float dt);
    // And their pieces put where the ship is shown: each frame after a cinematic has moved it (FIX 840).
    void PlaceFittings(Scene& scene);
    // A leg's pieces (legs 0 to 3: forward to port and starboard, aft to port and starboard) -- its strut down from the hinge,
    // the piston that runs out of it, the foot on the end, a door of its pod -- and the stair's landing at the door and its
    // ramp, each about its own hinge or end, in the ship's frame: the strut hanging down, the ramp level.
    static ModelAsset GearStrutModel();
    static ModelAsset GearPistonModel();
    static ModelAsset GearFootModel();
    static ModelAsset PodDoorModel(int side);
    static ModelAsset StairLandingModel();
    static ModelAsset StairRampModel();
    // Where that is, out from the landing's edge, as far down as this: 0 level, 1 on the ground (in the ship's frame).
    static CinePose StairRampPose(float down);
    // The stair's rail along one side of the ramp (0 the door's forward side, 1 its aft), and the post at one side of the landing.
    static ModelAsset StairRailModel(int side);
    static ModelAsset StairPostModel(int side);
    // The flap over the stair's slot, in the hull's paint, about its hinge along its foot.
    static ModelAsset StairFlapModel(const glm::vec3& paint);
    static glm::vec3 GearHinge(int leg);
    static int LegCount();
    // The pods the legs fold into, under the belly: part of the hull.
    static void GearHousings(ModelAsset& hull);
    // Whether the ship is standing at an outpost: the outpost round it (Kestrel Station, or another world's), solid to walk on
    // and into, its lamps lit; built again only for another outpost or another world's colours.
    void SetField(Scene& scene, MeshLibrary& meshes, bool shown, const FieldLook& look);
    // For the cinematics of taking off and setting down: the stage where the ship stands, so the ship they fly comes down on the
    // outpost itself -- its world's ground, grass, weather and all -- the one everybody is standing in hidden meanwhile.
    void SetStageAtShip(bool atShip);
    bool FieldShown() const { return m_fieldShown; }
    const FieldLook& Field() const { return m_fieldLook; }
    bool Built() const { return m_built; }
    // The structure the outpost round it is part of (PhysicsWorld::SetOverlapGroup): what is built into it -- its buildings' insides
    // (OutpostInteriors) -- part of it too.
    uint32_t FieldGroup() const { return m_fieldGroup; }

    // Whether a point is near enough the ship that the sky round it is space.
    bool Contains(const glm::vec3& point) const;
    bool InHangar(const glm::vec3& point) const;
    // Whether a point is inside the ship's rooms (its own deck, not the station round it), and whether it is in the boarding
    // door's way -- the doorway, or just either side of it, where a hatch shutting would catch somebody.
    static bool Aboard(const glm::vec3& point);
    static bool InDoorway(const glm::vec3& point);
    // Where each player stands arriving aboard -- the briefing room, looking at its screen -- and which way that is.
    glm::vec3 Spawn(uint8_t player) const;
    float SpawnYaw() const;
    // The middle of the loadout locker's screen, in the loadout room, turned to face the room.
    CinePose LoadoutLocker() const;
    // Where the suit locker stands (Assets/Models/Source/Ships/suit_locker.py): its back to a wall, its front along the pose's +z.
    CinePose SuitLocker() const;
    const std::vector<BodyHandle>& SuitLockerBodies() const { return m_suitLockerBodies; }
    // Where the navigation console stands (the deployment console, without a campaign), facing where people stand at it.
    CinePose BriefingConsole() const;
    // The ship's lesser screens, each showing one thing (the game draws them, PredationGameShipPanels): where it is -- its
    // picture's face along the pose's +z -- its picture's size, and whether it lies flat in a console. Laid out per ship, so
    // a later ship puts its own where its own rooms want them (you, 2026-12-07: think where each screen goes).
    enum class PanelPage : uint8_t
    {
        Navigation,
        Comms,
        Bay,
        Chart // the navigation table's top: the system the ship is in, from over it
    };
    struct Panel
    {
        PanelPage page = PanelPage::Navigation;
        CinePose pose;
        glm::vec2 size{0.5f};
    };
    std::vector<Panel> Panels() const;
    // The middle of the helm's top, in the cockpit, between the seats.
    CinePose Helm() const;
    // The ship's terminal (Phase 4): the middle of its screen on the ops room's starboard wall, over its desk, facing the room; and
    // the screen's size.
    CinePose OpsTerminal() const;
    static constexpr float kTerminalWide = 1.5f;
    static constexpr float kTerminalHigh = 0.89f;
    // Where each of the two screens hangs, facing the room, and how wide it is.
    CinePose BriefingScreen(int index, float& width) const;
    // What WorldObjects puts aboard: the lockers and ammunition in the loadout room.
    const WorldObjects::Placements& Placements() const { return m_placements; }

    VehicleProp& Shuttle() { return m_shuttle; }
    // The lamp in its cabin: an index into the level's lights, or -1.
    int ShuttleLamp() const { return m_shuttleLamp; }
    const VehicleProp& Shuttle() const { return m_shuttle; }
    VehicleProp& BayDoors() { return m_bayDoors; }
    // The bay's floods over its floor doors: down through the opening onto the doors while they hang open, and stopped at the
    // deck while they are shut (else they lit the shut doors' outsides through them). Every frame: cheap when nothing changes.
    void LightBayDoors(Scene& scene, LevelLights& lights);
    const VehicleProp& BayDoors() const { return m_bayDoors; }
    // The outside of it, round the rooms; and the same outside on the stage, for cinematics to fly.
    VehicleProp& Hull() { return m_hull; }
    VehicleProp& StageHull() { return m_stageHull; }

    // Only the ship that belongs in the picture taken from `eye`: the one round the rooms, or the one on the stage. Each is
    // in the distance behind the other, so a shot of one showed the other in its background. On the title (`title`), neither: the
    // planet alone (you, 2026-12-08).
    void ShowFor(Scene& scene, const glm::vec3& eye, bool title = false);

    // Under way: specks of dust going past the windows at `speed` metres a second (0, none), which is how it is seen that
    // the ship is moving at all -- the stars are too far to. They stream straight down its length, bow to stern.
    void UpdateDust(Scene& scene, MeshLibrary& meshes, float speed, float dt);

    // The engines' glow: 0 cold, 1 at full burn. And the lift jets' under the belly, that hold it up off a pad, the same way.
    void SetEngines(Scene& scene, float burn);
    float Engines() const { return m_burn; }
    void SetLift(Scene& scene, float lift);
    float Lift() const { return m_lift; }

    // What a cinematic measures from aboard: the ship itself, the hangar, the cockpit, the briefing room.
    void Anchors(std::map<std::string, CinePose>& anchors) const;
    // Where the fittings' model puts something by name (a screen, a control, a spawn, an anchor), in the world.
    static CinePose Fitting(const std::string& name);
    // Every seat aboard (the fittings' "sit" markers): on the middle of its cushion, facing its way; how high that is over the floor;
    // and whether it is there now (a module's is only with it in its slot). Made again, and counted, with the fittings.
    struct Chair
    {
        CinePose at;
        float high = 0.0f;
        bool here = true;
    };
    const std::vector<Chair>& Chairs() const { return m_chairs; }
    int ChairsMade() const { return m_chairsMade; }

    static glm::vec3 ToWorld(const glm::vec3& local) { return ShipSpec::kOrigin + local; }
    // The rooms of a deck (0 lower, 1 upper), as rectangles in the ship's frame (x0, z0, x1, z1): its map. The hangar is
    // on both, being as tall as both.
    static std::vector<glm::vec4> DeckPlan(int deck);

private:
    bool m_built = false;
    // What the kind of ship it is now is built of, apart from what every kind shares (the bay's doors, the shuttle, the outpost):
    // built by BuildKind, taken away by ClearKind.
    void BuildKind(Scene& scene, MeshLibrary& meshes);
    void ClearKind(Scene& scene);
    std::vector<MeshHandle> m_meshes;
    MeshLibrary* m_meshLibrary = nullptr;
    std::vector<Ladder> m_ladders;
    std::vector<FacilityMap::Lift> m_lifts;
    std::vector<int> m_liftLamps;
    // Its lamps, kept ready when it is first built -- of each kind (ceiling, wall, flood) more than any ship has -- and put where
    // the kind of ship it is wants them (LevelLights::Refit), so changing it never moves the lights made after them (a site's).
    std::vector<int> m_lampPool[3];
    WorldObjects::Placements m_placements;
    VehicleProp m_shuttle;
    int m_shuttleLamp = -1;
    VehicleProp m_bayDoors;
    // What is in the rooms (FittingsModel), and its solid boxes.
    VehicleProp m_fittings;
    std::vector<BodyHandle> m_fittingBodies;
    VehicleProp m_suitLocker;
    VehicleProp m_hatchControls[kHatchControls];
    std::vector<BodyHandle> m_suitLockerBodies;
    std::vector<Chair> m_chairs;
    int m_chairsMade = 0;
    void BuildFittings(Scene& scene, MeshLibrary& meshes);
    void ClearFittings(Scene& scene);
    VehicleProp m_hull;
    VehicleProp m_stageHull;
    // The gear and the stair round the rooms ([0]) and on the stage ([1]): their pieces, how far down or out each is (0 to 1),
    // and how it is wanted; whether the stair round the rooms is solid now.
    VehicleProp m_struts[2][ShipLayout::kMaxLegs];
    VehicleProp m_pistons[2][ShipLayout::kMaxLegs];
    VehicleProp m_feet[2][ShipLayout::kMaxLegs];
    VehicleProp m_podDoors[2][ShipLayout::kMaxLegs][2];
    VehicleProp m_stairLanding[2];
    VehicleProp m_stairRamp[2];
    // Its rails either side of the ramp and either side of the landing, which fold flat before it goes in; and the flap over
    // the slot it goes into.
    VehicleProp m_stairRails[2][2];
    VehicleProp m_stairPosts[2][2];
    VehicleProp m_stairFlap[2];
    float m_gearDown[2] = {0.0f, 0.0f};
    float m_gearRising[2] = {0.0f, 0.0f}; // 1 folding away, 0 coming down, eased between: it settles only coming down
    bool m_gearWanted[2] = {false, false};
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
    // A later kind's ways in: each how far open it is (0 shut, 1 on the ground), its pieces, and their bodies -- solid all the way, shut, moving and
    // down (UpdateHatch).
    struct RampDoor
    {
        WayIn way;
        std::vector<VehicleProp> props;  // its pieces
        std::vector<BodyHandle> bodies;  // and their solids, in turn
        float down = 0.0f;
        float shutting = 0.0f; // 1 drawn up, 0 let down, eased between (WayIn::Piece::At)
        bool moving = false;
        bool shown = false;
    };
    // Its ramps' props made again (a new kind, or the hull's paint changed), each where it stands.
    void BuildRamps(Scene& scene, MeshLibrary& meshes);
    // The flap over the headroom cut in her skin past the way in, as one of its pieces (false: she has none).
    bool WayFlap(const ShipLayout::Ramp& ramp, WayIn::Piece& piece) const;
    void ClearRamps(Scene& scene);
    std::vector<RampDoor> m_ramps;
    void UpdateRamps(Scene& scene, float dt, bool blocked);
    std::vector<WayIn::Cue> m_wayCues;
    float m_wayClock = 0.0f;
    std::array<int, 2> m_wayLamps{-1, -1}; // the floodlights at it (WayIn::lamps)
    // The bay's pressure doors (forward, aft): how far open each is, 0 shut to 1, and whether it is solid now (all the way shut).
    struct PressureDoor
    {
        VehicleProp prop;
        float slide = 1.0f;
        bool solid = false;
    };
    PressureDoor m_pressureDoors[2];
    float m_bayPressure = 1.0f;
    float m_bayTarget = 1.0f;
    float m_bayRate = 0.0f; // of a full atmosphere a second; 0 when the pumps are still
    bool m_baySealed = false;
    // Its warning beacons: a lamp over each pressure door into the bay (indices into the level's lights), and their lenses.
    int m_bayWarnLamps[2] = {-1, -1};
    std::vector<Entity> m_bayBeacons;
    float m_bayBeaconClock = 0.0f;
    bool m_hatchOpen = false;
    bool m_hatchSolid = false;
    float m_hatchSlide = 0.0f; // 0 shut, 1 open
    VehicleProp m_fieldDressing;
    // The outpost's beacons: a light in each, flashing, each at its own moment.
    std::vector<Entity> m_fieldBeacons;
    float m_beaconClock = 0.0f;
    void ClearBeacons(Scene& scene);
    VehicleProp m_field;
    bool m_fieldShown = false;
    FieldLook m_fieldLook;
    // The lamps kept ready for whichever outpost it is, round the rooms (made with the ship, aimed as each
    // outpost has them: AimFieldLamps).
    std::vector<int> m_fieldLamps;
    ShipHullLook m_look;
    std::vector<Entity> m_entities;
    // The bay's flood lamps (indices into the level's lights): lighting down past the deck while the floor doors hang open.
    std::vector<int> m_bayFloods;
    bool m_bayLitOpen = false;
    std::vector<BodyHandle> m_bodies;
    float m_burn = 0.0f;
    float m_lift = 0.0f;
    // Which ship is being shown: the one round the rooms (false), or the one on the stage.
    bool m_showingStage = true;
    bool m_showingTitle = false;
    // Whether the stage is where the ship stands, for taking off and setting down (SetStageAtShip).
    bool m_stageAtShip = false;
    bool m_showSet = false;
    bool m_hullsFar = false;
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
