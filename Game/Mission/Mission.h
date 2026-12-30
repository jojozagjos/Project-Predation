#pragma once

#include "Game/World/SitePlan.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace pred
{
namespace MissionSpec
{
// The terminal standing on its bench, the breaker panel on its wall
inline constexpr glm::vec3 kTerminalSize{0.56f, 0.42f, 0.36f};
// The slot its drive slides out of: how far under its middle, and how far out of its front the drive's own middle is, in and out
inline constexpr float kSlotDrop = 0.153f;
inline constexpr float kDriveIn = -0.062f;
inline constexpr float kDriveOut = 0.03f;
// A survey station's stand, down a cave (MissionPlan::cave)
inline constexpr float kStandHeight = 0.9f;
inline constexpr glm::vec3 kStandTop{1.1f, 0.05f, 0.7f};
inline constexpr glm::vec3 kBreakerSize{0.6f, 0.8f, 0.14f};
inline constexpr float kBreakerHeight = 1.2f; // its middle, up the wall
// From somebody pressing launch to the shuttle leaving
inline constexpr float kLaunchSeconds = 30.0f;
// How long the result is shown before everybody is back aboard the ship
inline constexpr float kResultSeconds = 8.0f;
inline constexpr float kReportSeconds = 12.0f; // the suit's report of it, once back aboard
// A survey (MissionPlan::Kind::Survey), set up by hand
inline constexpr int kMaxMarkers = 6;
inline constexpr int kMarkerLegs = 3;
inline constexpr int kLegSteps = 4;
inline constexpr int kMarkersNeeded = 3;
inline constexpr float kMarkerReadSeconds = 40.0f;
// A server rack's drive bay
inline constexpr glm::vec3 kBaySize{0.48f, 0.18f, 0.16f};
inline constexpr float kBayHeight = 1.25f;
inline constexpr float kArchiveSeconds = 90.0f;
// A plant got running as a chain
inline constexpr glm::vec3 kFillerSize{0.5f, 0.36f, 0.22f};
inline constexpr glm::vec3 kPumpSize{0.22f, 0.42f, 0.16f};
inline constexpr glm::vec3 kManifoldSize{0.9f, 0.3f, 0.12f};
inline constexpr int kPrimeStrokes = 8;
inline constexpr int kPlantValves = 4;
// A beacon: its parts
inline constexpr int kBeaconParts = 3;
inline constexpr int kAimSteps = 24;
inline constexpr int kTiltSteps = 6;
inline constexpr int kSampleSites = 3;
inline constexpr int kCoreDepth = 6;
inline constexpr int kDrillBinds = 3;
inline constexpr float kDrillCoolSeconds = 1.5f;
inline constexpr float kLaunchReach = 110.0f;
inline constexpr float kSalvageChance = 0.45f;
// A signal's transmitter (MissionPlan::Kind::Signal)
inline constexpr glm::vec3 kTransmitterSize{0.7f, 0.45f, 0.5f};
inline constexpr float kAerialHeight = 2.2f;
// A breaker board's breakers, under its main switch
inline constexpr int kBoardBreakers = 6;
inline constexpr uint8_t kBoardAll = (1u << kBoardBreakers) - 1u;
// The terminal's supply box
inline constexpr glm::vec3 kFuseBoxSize{0.36f, 0.52f, 0.1f};
inline constexpr int kFuses = 4;
inline constexpr uint8_t kFusesAll = (1u << kFuses) - 1u;
// A building's feeder cabinet
inline constexpr glm::vec3 kCabinetSize{0.8f, 1.25f, 0.38f};
inline constexpr float kCabinetPlinth = 0.15f;
} // namespace MissionSpec

struct MissionPlan
{
    enum class Kind : uint8_t
    {
        Download,
        Restore,  // a station's
        Survey,   // readings at markers across the site
        Signal,
        Activate, // a facility's
        Revive,   // a signal gone dead
        Explore,  // no work there
        Beacon,   // survey ground's, now and then
        Samples,  // survey ground's, now and then
        Recorder  // a ship come down: what her flight recorder holds
    };
    // A place gone down to with no contract and no finding there
    static MissionPlan Exploring(uint32_t seed);
    // What there is worth taking back, where each lies
    static std::vector<glm::vec3> Salvage(const SitePlan& site, uint32_t seed, int notIn);
    Kind kind = Kind::Download;
    // Which the mission at a site is, from the site's own seed
    static Kind KindFor(uint32_t siteSeed, bool submerged = false);
    // Carried home on a drive out of a terminal
    bool HasDrive() const { return kind == Kind::Download || kind == Kind::Recorder; }
    // Worked at a control console, its systems started in turn (a station's, a facility's)
    static bool AtConsole(Kind kind) { return kind == Kind::Restore || kind == Kind::Activate; }
    bool AtConsole() const { return AtConsole(kind); }
    // Worked at a transmitter out on the site
    static bool AtTransmitter(Kind kind) { return kind == Kind::Signal || kind == Kind::Revive; }
    bool AtTransmitter() const { return AtTransmitter(kind); }
    // A survey's markers, each where it stands
    std::vector<glm::vec3> markers;
    // Where the data is in a server rack
    enum class Data : uint8_t
    {
        Terminal,
        Pull,
        Damaged,
        Archive
    };
    Data data = Data::Terminal;
    bool AtRack() const { return data != Data::Terminal; }
    glm::vec3 donor{0.0f};
    float donorYaw = 0.0f;
    // A plant to get running (Activate) as a chain
    bool chain = false;
    // In space, its console starting other things
    bool hull = false;
    glm::vec3 fuelCan{0.0f};
    glm::vec3 filler{0.0f};
    float fillerYaw = 0.0f;
    glm::vec3 pump{0.0f};
    float pumpYaw = 0.0f;
    glm::vec3 valves{0.0f};
    float valvesYaw = 0.0f;
    uint8_t lineUp = 0;
    uint8_t valvesFound = 0;
    // A beacon's aim (Beacon)
    uint8_t aimBearing = 0;
    uint8_t aimTilt = 0;
    // Worked at markers (a survey's, a signal's)
    bool AtMarkers() const { return kind == Kind::Survey || AtTransmitter(); }
    // Whether an objective tracker has anywhere to point before the site's terminal is found
    bool TrackerWorks() const { return mapGiven || AtMarkers() || kind == Kind::Samples || kind == Kind::Beacon; }
    // Which markers (a bit each) already stand at their height
    uint8_t heightSet = 0;
    uint32_t seed = 0;
    int building = -1;
    int room = -1;     // and which of its rooms
    int floor = 0;
    glm::vec3 terminal{0.0f}; // the middle of the terminal, on its bench
    float terminalYaw = 0.0f;
    glm::quat lean{1.0f, 0.0f, 0.0f, 0.0f}; // of the deck it stands on
    // Where the drive comes out
    glm::vec3 driveAt{0.0f};
    bool powerOut = false;
    std::vector<int> circuits;
    bool mapGiven = true;       // the briefing came with a map of the site
    // The breaker board, where the power is out
    uint8_t boardTripped = 0;
    int boardFault = -1;
    float downloadSeconds = 45.0f;
    // Down a cave
    int cave = -1;
    // On a stand of its own, not on a bench
    bool stand = false;
    // The terminal secured
    uint16_t code = 0;
    glm::vec3 clue{0.0f};
    float clueYaw = 0.0f;
    int clueRoom = -1; // Its room, and which floor
    int clueFloor = 0;
    int clueBuilding = -1;
    int fuelBuilding = -1;
    bool Secured() const { return code != 0; }
    // The terminal's supply faulted
    int blownFuse = -1;
    glm::vec3 fuseBox{0.0f};
    float fuseBoxYaw = 0.0f;
    bool Faulted() const { return blownFuse >= 0; }
    // What to take from the loadout locker for it, by item key
    std::vector<std::string> KitWanted() const;
    // Where the power is out, now and then its feed cut as well
    bool feedCut = false;
    glm::vec3 cabinet{0.0f};
    float cabinetYaw = 0.0f;
    // An optional goal, now and then
    int extraBuilding = -1;
    glm::vec3 extra{0.0f};
    bool HasExtra() const { return extraBuilding >= 0; }

    // The same mission from the same site and seed, on every machine
    static MissionPlan Generate(const SitePlan& site, uint32_t seed, float budget = -1.0f);
    // What its complications cost together, as the budget counts them
    float Complexity() const;
    bool Valid() const { return building >= 0 || !markers.empty() || kind == Kind::Explore; }
};

// Where a building's breaker panel is and which way it faces, as a thing is turned
bool BreakerPanel(const FacilityLayout& building, glm::vec3& at, float& yaw);

// How the mission stands
struct MissionState
{
    enum class Stage : uint8_t
    {
        None,        // no mission
        Find,        // the data is still on the terminal
        Downloading, // being copied onto a drive
        Carry,       // on a drive, to be taken to the shuttle
        Over         // the shuttle has gone
    };
    Stage stage = Stage::None;
    bool powered = true;     // the terminal's building has power
    float progress = 0.0f;   // of the download, 0 to 1
    bool attended = false;   // somebody is at the terminal
    float launchIn = -1.0f;  // counting down to the shuttle leaving
    bool recovered = false;  // once it is over
    uint8_t aboard = 0;      // once it is over
    // A survey's
    uint8_t readings = 0;
    // Its markers, how many, and each as it stands
    struct Marker
    {
        uint8_t setup = 0;
        uint8_t legs = 0;
        uint8_t ground = 0;
        float read = 0.0f;
    };
    std::array<Marker, MissionSpec::kMaxMarkers> survey{};
    uint8_t markers = 0;
    static constexpr uint8_t kPlanted = 1;
    static constexpr uint8_t kLegOut = 2; // Shifted by which leg
    static constexpr uint8_t kOn = 16;
    static constexpr uint8_t kFallen = 32;
    static constexpr uint8_t kPacked = 64;
    // A rack's drive bay (MissionPlan::AtRack)
    uint8_t rack = 0;
    static constexpr uint8_t kRackCover = 1;
    static constexpr uint8_t kRackSled = 2;
    static constexpr uint8_t kRackBoard = 4;
    static constexpr uint8_t kRackUnit = 8;
    static constexpr uint8_t kDonorHatch = 16;
    static constexpr uint8_t kDonorTaken = 32;
    // A plant's chain (MissionPlan::chain)
    uint8_t plant = 0;
    uint8_t primed = 0;
    uint8_t valves = 0;
    static constexpr uint8_t kFillerOpen = 1;
    static constexpr uint8_t kFueled = 2;
    static constexpr uint8_t kLinedUp = 4;
    static constexpr uint8_t kSpentOut = 8;
    // What the crew has seen of the mission's things
    enum Seen : uint16_t
    {
        kSeenTerminal = 1u << 0,
        kSeenBoard = 1u << 1,
        kSeenBox = 1u << 2,
        kSeenCabinet = 1u << 3,
        kSeenFiller = 1u << 4,
        kSeenPump = 1u << 5,
        kSeenValves = 1u << 6,
        kSeenFuel = 1u << 7,
        kSeenNote = 1u << 8,
        kSeenDonor = 1u << 9,
        kSeenTransmitter = 1u << 10,
        kSeenExtra = 1u << 11,
        kSeenCount = 12
    };
    uint16_t seen = 0;
    // A beacon (Beacon)
    uint8_t beacon = 0;
    uint8_t bearing = 0;
    uint8_t tilt = 0;
    static constexpr uint8_t kBeaconOn = 8;
    // Samples (Samples)
    uint8_t cored = 0;
    uint8_t cased = 0;
    uint8_t drillAt = 0;
    uint8_t depth = 0;
    uint8_t heat = 0;
    bool motor = false;
    bool bound = false;
    // The breaker board of the terminal's building
    bool boardOpen = false;
    bool boardMain = true;
    uint8_t boardOn = MissionSpec::kBoardAll;
    // What the mission is worked at by hand
    uint8_t device = 0;
    // Where there was no map
    bool found = false;
    // A secured terminal's keypad
    uint16_t typed = 0;
    uint8_t typedCount = 0;
    bool unlocked = true;
    // The terminal's supply (MissionPlan::blownFuse)
    bool supplied = true;
    uint8_t boxScrews = 0;
    bool boxIsolator = true;
    uint8_t boxFuses = MissionSpec::kFusesAll;
    bool boxSpared = false;
    // The building's feed (MissionPlan::feedCut)
    bool fed = true;
    bool cabinetOpen = false;
    bool feedMain = true;
    bool feedStandby = false;
    uint8_t changeover = 0;
    bool changeoverBack = false;
    // Once it is over
    bool extra = false;
    static constexpr uint8_t kLidOpen = 1;
    static constexpr uint8_t kSenderOff = 2;
    static constexpr uint8_t kPowerOff = 4;
    // A console that has tripped, until a system is next started
    static constexpr uint8_t kConsoleTripped = 8;
    bool Launching() const { return launchIn >= 0.0f; }
    // As far as the work has got, by name, for a save; what is only of the moment (a countdown, who is at what) is left out
    nlohmann::json ToJson() const;
    // What it does not say is left as it is
    void Read(const nlohmann::json& json);
};

namespace MissionRules
{
MissionState Start(const MissionPlan& plan);
bool CanDownload(const MissionState& state);
bool CanRestorePower(const MissionState& state);
// Somebody at the terminal pressing it
bool StartDownload(MissionState& state);

enum class Worked : uint8_t
{
    Nothing,  // not to be worked now, or not that way
    Opened,   // a door or a lid swung open
    Switched, // a switch thrown, and nothing more
    Tripped,  // thrown wrongly
    Done      // and that was the last of it
};
// The breaker board, worked by hand
inline constexpr int kBoardDoor = 0;
inline constexpr int kBoardMain = 1;
inline constexpr int kBoardBreaker = 2;
Worked WorkBoard(MissionState& state, const MissionPlan& plan, int control);
// A breaker's circuit live
bool BreakerLive(const MissionState& state, int breaker);
// Which breaker one of the building's lamp circuits
int BreakerOf(const MissionPlan& plan, size_t circuit);
// A station's life support, restarted at its console by hand
inline constexpr int kConsoleSystems = 3;
Worked WorkConsole(MissionState& state, const MissionPlan& plan, int system);
// How far a restart may get with what is switched on
float ConsoleCap(const MissionState& state);
// A signal's transmitter, shut down by hand
inline constexpr int kCaseLid = 0;
inline constexpr int kCaseSender = 1;
inline constexpr int kCasePower = 2;
Worked WorkTransmitter(MissionState& state, const MissionPlan& plan, int control);
// A secured terminal's keypad, worked by hand
inline constexpr int kKeyClear = 10;
inline constexpr int kKeyEnter = 11;
inline constexpr int kKeys = 12;
inline constexpr int kKeyPayload = 100;
Worked WorkKeypad(MissionState& state, const MissionPlan& plan, int key);
// A faulted terminal's supply box, worked by hand
inline constexpr int kBoxScrew = 0;
inline constexpr int kBoxIsolator = 4;
inline constexpr int kBoxFuse = 5;
inline constexpr int kBoxControls = kBoxFuse + MissionSpec::kFuses;
inline constexpr int kBoxPayload = 120;
Worked WorkBox(MissionState& state, const MissionPlan& plan, int control, bool tool);
// The cover off
inline bool BoxOpen(const MissionState& state) { return state.boxScrews == 0xFu; }
// A cut feed's cabinet, worked by hand
inline constexpr int kCabinetDoor = 0;
inline constexpr int kCabinetMain = 1;
inline constexpr int kCabinetStandby = 2;
inline constexpr int kCabinetChangeover = 3;
inline constexpr int kCabinetControls = 4;
inline constexpr int kCabinetPayload = 140;
Worked WorkCabinet(MissionState& state, const MissionPlan& plan, int control);
// A survey's markers, set up by hand
inline constexpr int kMarkerStake = 0;
inline constexpr int kMarkerLeg = 1;
inline constexpr int kMarkerClamp = 4;
inline constexpr int kMarkerSwitch = 7;
inline constexpr int kMarkerControls = 8;
// A server rack's drive bay, worked by hand
inline constexpr int kRackCover = 0;
inline constexpr int kRackSled = 1;
inline constexpr int kRackSlot = 2;
inline constexpr int kRackPort = 3;
inline constexpr int kRackUnit = 4;
inline constexpr int kDonorHatch = 5;
inline constexpr int kDonorBoard = 6;
inline constexpr int kRackControls = 7;
inline constexpr int kRackPayload = 160;
Worked WorkRack(MissionState& state, const MissionPlan& plan, int control, bool carrying);
// A plant's chain, worked by hand
inline constexpr int kFillerCap = 0;
inline constexpr int kFillerPour = 1;
inline constexpr int kPumpLever = 2;
inline constexpr int kValve = 3;
inline constexpr int kPlantControls = kValve + MissionSpec::kPlantValves;
inline constexpr int kPlantPayload = 180;
Worked WorkPlant(MissionState& state, const MissionPlan& plan, int control, bool carrying);
// Fuelled, primed and lined up
bool PlantReady(const MissionState& state, const MissionPlan& plan);
// A beacon, put together and aimed by hand
inline constexpr int kBeaconFit = 0;
inline constexpr int kBeaconBearing = 1;
inline constexpr int kBeaconTilt = 2;
inline constexpr int kBeaconSwitch = 3;
inline constexpr int kBeaconControls = 4;
inline constexpr int kBeaconPayload = 200;
Worked WorkBeacon(MissionState& state, const MissionPlan& plan, int control, bool carrying);
// Which of its parts it wants next
int NextBeaconPart(const MissionState& state);
bool BeaconAimed(const MissionState& state, const MissionPlan& plan);
// Samples, with the core drill carried out from the shuttle
inline constexpr int kSampleSet = 0;
inline constexpr int kDrillMotor = MissionSpec::kSampleSites;
inline constexpr int kDrillFeed = kDrillMotor + 1;
inline constexpr int kDrillCore = kDrillMotor + 2;
inline constexpr int kDrillPack = kDrillMotor + 3;
inline constexpr int kColdCase = kDrillMotor + 4;
inline constexpr int kSampleControls = kDrillMotor + 5;
inline constexpr int kSamplePayload = 210;
// `cores`: how many whoever works it carries
Worked WorkSamples(MissionState& state, const MissionPlan& plan, int control, bool carrying, int cores = 0);
bool CoolDrill(MissionState& state);
// The cores taken and not yet in the cold case (a bit a site)
uint8_t LooseCores(const MissionState& state);
// A core drilled and up in the drill, to be taken
bool CoreUp(const MissionState& state);
// Planted at its point
Worked PlantMarker(MissionState& state, const MissionPlan& plan, int marker, uint8_t ground);
// One of its controls worked
Worked WorkMarker(MissionState& state, const MissionPlan& plan, int marker, int control, uint8_t ground);
// Knocked over (something walked into it)
bool KnockMarker(MissionState& state, int marker);
int LegLength(const MissionState::Marker& marker, int leg);
int GroundUnder(const MissionState::Marker& marker, int leg);
// Its feet all bearing alike
bool MarkerLevel(const MissionState::Marker& marker);
// Planted, standing, its legs out, level and switched on
bool MarkerWorking(const MissionState::Marker& marker);
int MarkersWorking(const MissionState& state);
// Its reading taken, its switch off, its legs in, standing
bool MarkerPackable(const MissionState& state, int marker);
// Which way its head leans, in its own frame (x, z)
glm::vec2 MarkerLean(const MissionState::Marker& marker);
glm::vec2 LegWay(int leg);
// Every reading of the survey taken
bool AllReadings(const MissionState& state, const MissionPlan& plan);
// Somebody aboard pressing the console
bool ToggleLaunch(MissionState& state, float seconds = MissionSpec::kLaunchSeconds);

// What happened in a tick
struct Ticked
{
    bool downloaded = false; // the drive is ready
    bool read = false;       // a survey's reading is taken
    bool launched = false;   // the shuttle has gone
};
// A tick of the mission, on the host
Ticked Tick(MissionState& state, const MissionPlan& plan, float dt, bool attended);
// The shuttle has gone
void Finish(MissionState& state, bool driveAboard, uint8_t aboard, bool extraAboard = false);

} // namespace MissionRules

} // namespace pred
