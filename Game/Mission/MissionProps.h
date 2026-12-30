#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/Interactable.h"
#include "Game/Mission/Mission.h"
#include "Game/Player/HandFit.h"
#include "Game/World/Vehicles.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
class InteractionSystem;
class MeshLibrary;

// The mission's things in the world
class MissionProps
{
public:
    // `shuttle` is the site's, on the pad
    void Build(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
               const SitePlan& site, const MissionPlan& plan, const VehicleProp& shuttle);
    void Clear(Scene& scene, PhysicsWorld& physics, InteractionSystem& interactions);
    void Show(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time);
    // The breaker box of a building no mission works at: opened and tripped while its power is out, and then switched back on (`payload` when used)
    int AddBox(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions, const glm::vec3& at, float yaw, int payload, const glm::quat& lean = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    void ShowBox(Scene& scene, InteractionSystem& interactions, int box, bool out, float time, float dt);
    // Every frame
    void Reach(InteractionSystem& interactions, bool aboard, float reach = 2.2f);

    // The things worked up close
    enum class Device : uint8_t
    {
        None,
        Board,
        Console,
        Transmitter,
        ShipTerminal, // Not a site's
        Keypad,
        Note,
        FuseBox,
        Cabinet,
        Rack,
        Donor,
        Filler,     // a plant's generator filler on a wall, its cap
        Pump,       // its hand pump, its lever and its gauge
        Valves,
        Beacon,     // a beacon's control box on its mast
        Workshop,
        Drill,      // samples' core drill set up on an outcrop
        Stores,     // An outpost's stores, across its street
        Shipyard,   // Laboratory's benches aboard
        Fabricator,
        Laboratory,
        Marker, // A survey's markers up to MissionSpec::kMaxMarkers of them, one after another
        ColdCase = Marker + MissionSpec::kMaxMarkers
    };
    // A survey's crate in the shuttle
    struct CrateSlot
    {
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    };
    const std::vector<CrateSlot>& CrateSlots() const { return m_crateSlots; }
    // The crate itself, drawn where the shuttle is
    void CarryCrate(Scene& scene, const CinePose& shuttle, bool hidden) const;
    glm::vec3 ColdCaseAt() const { return m_coldCase.at; }
    // Where the copy unit stands connected to a rack (its middle)
    glm::vec3 UnitAt() const;
    // Where the camera stands to work it, and the point it looks at
    bool View(Device device, glm::vec3& eye, glm::vec3& target) const;
    Entity HintNote() const { return m_hintNote; }
    const std::string& HintText() const { return m_hintText; }
    Device DeviceOf(Entity entity) const;
    // Which survey marker a close-up is of, or -1
    static int MarkerOf(Device device);
    // What is carried is drawn over its place there
    bool TakesHeld(Device device) const { return (device == Device::Beacon && m_beacon.seen >= 0) || (device == Device::ColdCase && m_carriesCore); }
    // How a hand takes hold of a device's control
    WorkGrip GripOf(Entity entity) const;
    // A door, a lid or a cover: its free edge, the way out from its hinge there, and how far it has got (0 shut, 1 open)
    struct Edge
    {
        glm::vec3 at{0.0f};
        glm::vec3 away{1.0f, 0.0f, 0.0f};
        glm::vec3 top{0.0f}; // from a lid to the hand over it; nought for a door
        // A flap let down on its lower edge: its outside, and out of it; nought for the rest
        glm::vec3 faceAt{0.0f};
        glm::vec3 face{0.0f};
        float open = 0.0f;
        bool moving = false;
    };
    std::optional<Edge> EdgeOf(const Scene& scene, Entity entity) const;
    // A lever's bar or a handwheel's rim: where a hand closes on it, the way it runs there and how thick it is, in the thing's own frame
    struct Bar
    {
        glm::vec3 at{0.0f};
        glm::vec3 axis{0.0f, 0.0f, 1.0f};
        float thick = 0.02f;
        bool rim = false;
        bool swung = false; // pushed right over, the hand kept as it is
    };
    // `focus`: where it is worked, in its frame; `from`: the way to the hand, in the world
    // What is taken hold of to work it: the lever on a switch
    Entity HandleOf(Entity entity) const { return entity.IsValid() && entity == m_board.mainBase ? m_board.main.entity : entity; }
    std::optional<Bar> BarOf(const Scene& scene, Entity entity, const glm::vec3& focus, const glm::vec3& from) const;
    // A thing's bounds in its own frame, all its materials' parts
    AABB BoxOf(const Scene& scene, Entity entity) const;
    static SolidShape ShapeOf(const Bar& bar);
    // What a hand at `at` closes on, in the thing's own frame. Shut, a cover's edge goes on back into what it is on
    SolidShape HoldOf(const Scene& scene, Entity entity, const glm::vec3& at, const glm::vec3& eye, bool shut) const;
    // Where each of a device's controls is, in the world
    std::vector<glm::vec3> ControlPoints(Device device, const Scene& scene, const InteractionSystem& interactions) const;
    std::vector<std::pair<Entity, glm::vec3>> Controls(Device device, const Scene& scene, const InteractionSystem& interactions, bool workableOnly) const;
    // Whether there is anything to do at it now
    bool Workable(Device device, const MissionState& state) const;
    // Whether it has a door or a lid to open and shut, done or not
    bool Openable(Device device, const MissionState& state) const;
    // The control under the pointer, lit a little
    void Hover(Scene& scene, Entity entity);
    // Every control of a device glowing a little, `strength` 0 to 1
    void ShowControls(Scene& scene, Device device, float strength);
    // Colour-blind safe lamps (the setting, ui.colour_safe)
    void SetColourSafe(bool safe) { m_colourSafe = safe; }
    // What whoever plays here carries: the core drill, a core, the beacon's next part
    void SetCarried(bool drill, bool core, bool beaconPart)
    {
        m_carriesDrill = drill;
        m_carriesCore = core;
        m_carriesPart = beaconPart;
    }
    // What whoever plays here is up close to, and whether anybody is at the cold case
    void SetWorked(Device device, bool caseOpen)
    {
        m_worked = device;
        m_caseOpen = caseOpen;
    }

private:
    // A part that turns about a pivot
    struct Moving
    {
        Entity entity;
        glm::vec3 at{0.0f};          // the thing it is on
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f}; // and how that is turned
        glm::vec3 pivot{0.0f};       // in the thing's frame
        glm::vec3 axis{1.0f, 0.0f, 0.0f};
        float off = 0.0f;            // its angle, off and on (radians)
        float on = 0.0f;
        float speed = 9.0f;          // how fast it goes over, a whole swing a second
        float t = -1.0f;             // where it is between them
    };

    Entity Part(Scene& scene, const char* name, MeshHandle mesh, const Material& material, const glm::vec3& at, const glm::quat& turn,
                const glm::vec3& local, bool shadow = true);
    Moving Mover(Scene& scene, const char* name, MeshHandle mesh, const Material& material, const glm::vec3& at, const glm::quat& turn,
                 const glm::vec3& pivot, const glm::vec3& axis, float off, float on, float speed);
    // The same of a model made in Blender
    Entity Model(Scene& scene, const char* name, const Material& own, const glm::vec3& at, const glm::quat& turn, const glm::vec3& local, bool shadow = true);
    Entity Model(Scene& scene, const char* name, const glm::vec3& at, const glm::quat& turn, const glm::vec3& local, bool shadow = true);
    Moving Mover(Scene& scene, const char* name, const Material& own, const glm::vec3& at, const glm::quat& turn, const glm::vec3& pivot,
                 const glm::vec3& axis, float off, float on, float speed);
    Moving Mover(Scene& scene, const char* name, const glm::vec3& at, const glm::quat& turn, const glm::vec3& pivot, const glm::vec3& axis, float off, float on,
                 float speed);
    static Moving Turning(Entity entity, const glm::vec3& at, const glm::quat& turn, const glm::vec3& pivot, const glm::vec3& axis, float off, float on, float speed);
    void CarryRiders(Scene& scene);
    void Swing(Scene& scene, Moving& part, bool on, float dt);
    // The same to anywhere between (0 off, 1 on)
    void SwingTo(Scene& scene, Moving& part, float target, float dt);
    void Control(const Scene& scene, InteractionSystem& interactions, Entity entity, InteractionKind kind, int payload, const glm::vec3& focus, float range,
                 bool closeUp = false);
    BodyHandle Collider(PhysicsWorld& physics, const glm::vec3& size, const glm::vec3& at, const glm::quat& turn);

    void BuildBoard(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                    const glm::vec3& at, float yaw, const glm::quat& lean);
    void BuildTerminal(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                       const MissionPlan& plan);
    void BuildTransmitter(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions,
                          const glm::vec3& foot, uint32_t seed);
    void BuildKeypad(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const SitePlan& site,
                     const MissionPlan& plan);
    void BuildFuseBox(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan);
    void ShowFuseBox(Scene& scene, InteractionSystem& interactions, const MissionState& state, float dt);
    void BuildCabinet(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan);
    void ShowCabinet(Scene& scene, InteractionSystem& interactions, const MissionState& state, float dt);
    void ShowBoard(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt);
    void ShowTerminal(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time, float dt);
    void ShowTransmitter(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt);
    void BuildMarkers(Scene& scene, MeshLibrary& meshes, InteractionSystem& interactions, const MissionPlan& plan);
    void BuildRack(Scene& scene, MeshLibrary& meshes, InteractionSystem& interactions, const MissionPlan& plan);
    void ShowRack(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt);
    void BuildPlant(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan);
    void ShowPlant(Scene& scene, InteractionSystem& interactions, const MissionState& state, float dt);
    void BuildBeacon(Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, InteractionSystem& interactions, const MissionPlan& plan);
    void ShowBeacon(Scene& scene, InteractionSystem& interactions, TextureLibrary* textures, const MissionState& state, float time, float dt);
    void BuildOutcrops(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, InteractionSystem& interactions, const MissionPlan& plan, const VehicleProp& shuttle);
    void ShowOutcrops(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt);
    void BuildCrate(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const VehicleProp& shuttle, const MissionPlan& plan);
    void ShowMarkers(Scene& scene, InteractionSystem& interactions, const MissionState& state, float time, float dt);
    void PlaceOn(Scene& scene, Entity entity, const glm::vec3& foot, const glm::quat& frame, const glm::vec3& local, const glm::quat& spin) const;
    void DrawScreen(TextureLibrary* textures, const MissionState& state, float time);

    // Everything built, to be taken away again
    std::vector<Entity> m_parts;
    struct Rider
    {
        Entity entity;
        Entity leader;
        bool glows = true;
        glm::vec3 light{0.0f}; // And what light it has of its own
    };
    std::vector<Rider> m_riders;
    // A cover, the space it takes in its own frame, and which way it goes: from its hinge, and through it
    struct Slab
    {
        const Moving* cover = nullptr;
        AABB box;
        int across = 0;
        int thick = 2;
    };
    std::optional<Slab> SlabOf(const Scene& scene, Entity entity) const;
    MeshLibrary* m_meshes = nullptr;
    std::vector<BodyHandle> m_colliders;
    std::vector<Entity> m_controls;
    Entity m_hintNote;
    std::string m_hintText;

    // The breaker board of the terminal's building, where its power is out (and only then)
    struct Board
    {
        bool built = false;
        Moving door;
        Moving main;
        std::array<Moving, MissionSpec::kBoardBreakers> levers;
        std::array<Entity, MissionSpec::kBoardBreakers> breakers; // What is pressed
        std::array<Entity, MissionSpec::kBoardBreakers> leds;
        Entity box; // What is pressed to come up to it
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        Entity mainBase;
        Entity mainLamp;
        bool opened = false;
    } m_board;
    std::vector<Board> m_boxes;
    void DressBoard(Board& board, Scene& scene, MeshLibrary& meshes, TextureLibrary* textures, PhysicsWorld& physics, const glm::vec3& at, float yaw, const glm::quat& lean);

    // The terminal
    struct Terminal
    {
        Entity body;
        Entity screen;
        std::array<Moving, MissionRules::kConsoleSystems> levers;
        std::array<Entity, MissionRules::kConsoleSystems> plates;
        Entity slotLamp;
        std::string drawn; // what the screen last had drawn on it
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_terminal;

    // A secured terminal's keypad and its lamp
    struct Keypad
    {
        Entity body; // What is pressed to come up to it
        std::array<Entity, MissionRules::kKeys> keys;
        Entity lamp;
    } m_keypad;
    struct Note
    {
        Entity paper;
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_note;
    bool m_secured = false;

    // A faulted terminal's supply box
    struct FuseBox
    {
        bool built = false;
        Entity body; // What is pressed to come up to it
        Moving cover;
        Moving spare;
        std::array<Entity, 4> screws;
        Moving isolator;
        std::array<Moving, MissionSpec::kFuses> carriers;
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_fuseBox;

    // A cut feed's cabinet
    struct Cabinet
    {
        bool built = false;
        Entity body; // What is pressed to come up to it
        Moving door;
        Moving doorPlate;
        Moving doorWords;
        Moving main;
        Moving standby;
        Moving changeover;
        Entity mainLamp;
        Entity standbyLamp;
        Entity busLamp;
        glm::vec3 at{0.0f}; // Its foot
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_cabinet;

    // A survey's markers
    struct SurveyMarker
    {
        glm::vec3 foot{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        Entity pin;
        Entity flag;
        Entity stake;
        Entity collar;
        Entity head;
        Entity lamp;
        Entity switchBase;
        Entity lever;
        Entity vial;
        Entity ring;
        Entity bubble;
        std::array<Entity, MissionSpec::kMarkerLegs> sleeves;
        std::array<Entity, MissionSpec::kMarkerLegs> clamps;
        std::array<Entity, MissionSpec::kMarkerLegs> slides;
        float plant = -1.0f; // Below nought
        float fall = 0.0f;
        float lever01 = 0.0f;
        std::array<float, MissionSpec::kMarkerLegs> out{};
        std::array<float, MissionSpec::kMarkerLegs> reach{};
        glm::vec2 lean{0.0f};
        bool shown = false;
        glm::vec3 stands{0.0f}; // its foot and its frame as last drawn
        glm::quat frame{1.0f, 0.0f, 0.0f, 0.0f};
    };
    std::vector<SurveyMarker> m_survey;
    // A server rack's drive bay
    struct RackBay
    {
        bool built = false;
        bool damaged = false;
        bool archive = false;
        Entity housing;
        Moving cover;
        Entity sled;
        Entity board;
        Entity led;
        Entity port;
        Entity unit;
        Entity unitLed;
        Entity cable;
        float sledOut = 0.0f;
        bool unitShown = false;
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_rack;
    struct DonorBay
    {
        bool built = false;
        Entity housing;
        Moving hatch;
        Entity board;
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_donor;
    // A plant's chain
    struct Plant
    {
        bool built = false;
        Entity tank;
        Moving cap;
        Entity mouth;
        Entity fuelLamp;
        bool scrubber = false;
        Entity spent;
        Entity fresh;
        Entity pumpBody;
        Moving lever;
        Moving needle;
        uint8_t strokesShown = 0;
        float stroke = 1.0f; // 0 to 1 through a stroke
        Entity manifold;
        std::array<Moving, MissionSpec::kPlantValves> wheels;
        glm::vec3 fillerAt{0.0f};
        glm::quat fillerTurn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 pumpAt{0.0f};
        glm::quat pumpTurn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 valvesAt{0.0f};
        glm::quat valvesTurn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_plant;
    TextureHandle m_valvePlate;
    // A beacon: its place's flag
    struct BeaconRig
    {
        bool built = false;
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        Entity pin;
        Entity flag;
        // All that is on its mast, in the mast's frame from its foot
        struct OnMast
        {
            Entity entity;
            glm::vec3 local{0.0f};
            glm::quat spin{1.0f, 0.0f, 0.0f, 0.0f};
        };
        std::vector<OnMast> rig;
        std::vector<Entity> guys;
        Entity mast;
        Entity prop;
        // How far home each part is, a little past one once it is; under nought before it is first drawn
        std::array<float, MissionSpec::kBeaconParts> seat{-1.0f, -1.0f, -1.0f};
        float up = 0.0f;
        int fitting = -1; // the part held to its place up close
        int seen = -1;    // and the one looked at
        glm::quat frame{1.0f, 0.0f, 0.0f, 0.0f};
        Entity dish;
        Entity cell;
        Entity box;
        Entity bearingKnob;
        Entity tiltKnob;
        Moving lever;
        Entity switchBase;
        Entity lamp;
        Entity readout;
        float shownBearing = 0.0f;
        float shownTilt = 0.0f;
        int drawn = -1;
        uint8_t aimBearing = 0; // As its plate says
        uint8_t aimTilt = 0;
    } m_beacon;
    TextureHandle m_beaconPlate;
    TextureHandle m_beaconReadout;
    // Samples: each outcrop's rock, its flag, and the hole drilled in it
    struct Outcrop
    {
        Entity rock;
        Entity pin;
        Entity flag;
        Entity hole;
    };
    std::vector<Outcrop> m_outcrops;
    std::vector<glm::vec3> m_outcropAt;
    std::vector<glm::quat> m_outcropTurn;
    // The core drill
    struct DrillPart
    {
        Entity entity;
        glm::vec3 local{0.0f};
        glm::quat spin{1.0f, 0.0f, 0.0f, 0.0f};
        bool onCarriage = false;
    };
    struct DrillRig
    {
        bool built = false;
        std::vector<DrillPart> parts;
        Entity carriage;
        Entity switchBase;
        Entity switchLever;
        Entity feedLever;
        Entity latch;
        Entity lamp;
        Entity handle;
        Entity core; // drilled, stood in its clip to be taken
        float shownDrop = 0.0f;
        float feedSwing = 0.0f;
        float switchShown = 0.0f;
        uint8_t lastDepth = 0;
        int drawnAt = -1; // The outcrop it was last drawn on
    } m_drill;
    struct ColdCase
    {
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        Entity body;
        Moving lid;
        std::array<Entity, MissionSpec::kSampleSites> lamps{};
        std::array<Entity, MissionSpec::kSampleSites> cores{};
        std::array<float, MissionSpec::kSampleSites> seat{-1.0f, -1.0f, -1.0f};
    } m_coldCase;
    // Its crate, on the shuttle's right-hand bench at the back
    std::vector<CrateSlot> m_crateSlots;
    std::vector<std::pair<Entity, CinePose>> m_crateParts; // and where each is in the shuttle

    // A signal's transmitter
    struct Transmitter
    {
        bool built = false;
        Moving lid;
        Moving sender;
        Moving power;
        Entity senderBase;
        Entity powerBase;
        Entity beacon;
        Entity senderLed;
        Entity powerLed;
        Entity body; // What is pressed to come up to it
        glm::vec3 at{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    } m_transmitter;

    // The shuttle's console, and its screen
    Entity m_console;
    Entity m_consoleScreen;
    bool m_consoleLive = false; // What Show last made of it

    TextureHandle m_screenTexture; // the terminal's screen
    TextureHandle m_boardTexture;  // the board's plate, its labels
    TextureHandle m_caseTexture;   // the transmitter's panel, its labels
    MissionPlan::Kind m_kind = MissionPlan::Kind::Download;
    bool m_hull = false;
    float m_lastTime = -1.0f;
    Entity m_hovered; // Lit under the pointer
    bool m_colourSafe = false;
    bool m_carriesDrill = false;
    bool m_carriesCore = false;
    bool m_carriesPart = false;
    Device m_worked = Device::None;
    bool m_caseOpen = false;
    glm::vec3 Good() const;
    glm::vec3 Bad() const;
};

} // namespace pred
