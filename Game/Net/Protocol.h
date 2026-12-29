#pragma once

#include "Engine/Net/BitStream.h"
#include "Game/Player/PlayerTypes.h"

#include <array>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
// The wire format

// Bumped whenever the wire changes shape
inline constexpr uint16_t kProtocolVersion = 92;
// How many bits name a message type
inline constexpr uint32_t kMessageTypeBits = 5;
inline constexpr uint8_t kMaxPlayers = 4;
inline constexpr uint16_t kDefaultPort = 27015;

// Each input packet repeats the last few ticks of input
inline constexpr uint8_t kInputRedundancy = 3;

// How far a voice carries, in metres
inline constexpr float kVoiceRange = 28.0f;
// Where a voice is heard from: one far above or below carries further than one as far along
inline glm::vec3 VoiceFrom(const glm::vec3& ears, const glm::vec3& mouth)
{
    constexpr float kPlain = 5.0f;
    constexpr float kBeyond = 0.4f;
    const float up = mouth.y - ears.y;
    const float shown = std::abs(up) <= kPlain ? up : std::copysign(kPlain + (std::abs(up) - kPlain) * kBeyond, up);
    return {mouth.x, ears.y + shown, mouth.z};
}

enum class MessageType : uint8_t
{
    Join = 1,   // client to host, reliable
    Welcome,    // host to client, reliable
    Rejected,   // host to client, reliable
    PeerList,   // host to client, reliable
    Input,       // client to host, unreliable, every tick
    Snapshot,    // host to client, unreliable, at the send rate
    Leave,       // either direction, reliable
    WorldEvent,  // host to client, reliable
    Interact,    // client to host, reliable
    Shot,        // client to host, reliable
    WorldState,  // host to client, unreliable
    Drop,        // client to host, reliable
    // client to host, reliable
    Ready,
    // Voice, both directions, unreliable
    Voice,
    // Host to client, unreliable, at the world-state rate
    Creatures,
    // Client to host, reliable
    ItemUse,
    // Client to host, reliable
    Loadout,
    // Client to host, reliable, developer builds only
    Command,
    // Host to client, reliable
    Document,
    // Client to host, reliable
    Request,
    // Host to client, unreliable, ten times a second while a campaign is open
    Travel,
    // Both directions, reliable
    MapView,
    // Host to client, unreliable, at the world-state rate while it moves
    Limp,
    Count
};

// Discrete changes to the world
enum class WorldEventKind : uint8_t
{
    DoorMoved = 1,   // a door was opened or closed
    PickupTaken,     // something was picked up off the floor
    PickupSpawned,   // something was dropped onto it
    LockerUsed,      // somebody got into or out of a locker
    AmmoTaken,
    ShotFired,       // so everyone sees the flash and the tracer
    PlayerDamaged,   // health changed, and by whose hand
    PlayerDied,
    PlayerRespawned,
    Sound,
    ItemUsed,
    FlareThrown,     // a lit flare left somebody's hand
    DoorUnlocked,    // a locked door, opened with a keycard
    FacilityChanged,
    CorpseCarried,
    CorpseDropped,   // and put it down, at `position`
    CorpseBitten,
    DroneHit,        // a dead player's (`player`) drone struck
    EverybodyDown,   // everybody is down for good
    // How the mission stands (MissionState)
    Mission,
    // A cinematic started (`flag`) from `amount` seconds in, by the key of its name (`item`), the ship then of kind `index`
    Cinematic,
    // Where everybody is and how the ship stands
    ShipState,
    // The game's rules, as the host has set them in the lobby
    Rules,
    // Who has the navigation map
    MapHeld,
    // A lift (`index`)
    Lift,
    // The ship's terminal (PredationGameContracts.cpp)
    Terminal,
    // Who sits in each of the shuttle's four seats
    Seats,
    // A deposit on the site (`index`) and how much is left in it (`other`)
    Deposit,
    // A survey's markers
    Survey,
    // Something of a player's (`player`) used up in the world by the host
    ItemSpent,
    // Who is at a device worked up close (`index`, MissionProps::Device)
    DeviceHeld,
    // A giant's or a leviathan's sound (`item`, a sound's key) where it made it (`position`)
    GiantSound,
    // A shuttle's back door
    ShuttleDoors,
    // How everybody has their suit made up
    Suits,
    // A window (`index`) broken at `position`, its glass gone the way of `direction`
    WindowBroken,
    // Thin ice (`index`) cracked so far (`amount`, 1 once it has gone)
    IceCracked,
    // Sound ice shot at `position` for the first time, what may go of it `amount` across
    IceShot,
    // The gas in a room (`index`) gone up, that thick (`amount`); `quiet`, only how thick it is
    GasLit,
    // The power in a building (`index`) put out (`flag`) or back on
    PowerCut,
    // Somebody's hand put out to something they used, at `position`, holding it as `item` says (WorkGrip)
    Reached,
    // Out of the loadout locker to whoever asked, or back to them (`flag` for what they asked for, none of it when `other` is 0)
    LockerGave,
    Count
};

struct WorldEventMessage
{
    WorldEventKind kind = WorldEventKind::Count;
    // Which door, pickup, locker or crate
    uint16_t index = 0;
    uint8_t player = 0;
    uint8_t other = 0;    // the other party
    uint16_t item = 0;    // item id, for a pickup
    // What a spawned pickup is carrying, for a weapon
    uint16_t rounds = 511;
    uint16_t reserve = 511;
    uint8_t side = 15; // on its own side
    bool flag = false;    // open, or hit
    // For a shot
    bool flag2 = false;
    // Something that already happened, sent to catch a newcomer up
    bool quiet = false;
    float amount = 0.0f;  // damage, or remaining health
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f};
    std::array<uint32_t, 6> packed{}; // A survey's markers
    std::array<uint64_t, kMaxPlayers> suits{};
};

// Using what is in the hand
struct ItemUseMessage
{
    enum Phase : uint8_t
    {
        Start = 0,
        Finish = 1,
        Stop = 2,
        // The second half of a use that has one
        Throw = 3
    };
    uint8_t phase = Start;
    uint16_t item = 0;
    uint8_t target = 0xFF; // a player, or 0xFF for yourself
    static constexpr uint16_t kNoDoor = 0xFFFF;
    uint16_t door = kNoDoor;
    glm::vec3 position{0.0f}; // where a thrown flare leaves the hand
    glm::vec3 velocity{0.0f}; // and how fast
};
void WriteItemUse(BitWriter& writer, const ItemUseMessage& message);
bool ReadItemUse(BitReader& reader, ItemUseMessage& out);

// Something asked for at, or put back in, the loadout locker
struct LockerMessage
{
    uint16_t item = 0;
    uint8_t count = 0;
    bool back = false; // put back, not taken
    // What a weapon put back has in it
    uint16_t rounds = 511;
    uint16_t reserve = 511;
    uint8_t side = 15;
};
void WriteLocker(BitWriter& writer, const LockerMessage& message);
bool ReadLocker(BitReader& reader, LockerMessage& out);

// A document too big for one message (the campaign, as JSON), in parts
enum class DocumentKind : uint8_t
{
    Campaign = 0,
    // What a test site is made as, over its world
    SiteChoices = 1,
    // What falls at the site, held there by the host (site_weather)
    SiteWeather = 2,
    // What somebody has on them, slot by slot: a client's to the host as it changes, and back to them when they rejoin
    Kit = 3
};
struct DocumentPart
{
    static constexpr size_t kMaxBytes = 1000;
    DocumentKind kind = DocumentKind::Campaign;
    uint16_t serial = 0;
    uint8_t part = 0;
    uint8_t parts = 1;
    std::vector<uint8_t> bytes;
};
void WriteDocumentPart(BitWriter& writer, const DocumentPart& message);
bool ReadDocumentPart(BitReader& reader, DocumentPart& out);
// A document cut into the parts it is sent in
std::vector<DocumentPart> SplitDocument(DocumentKind kind, uint16_t serial, const std::string& text);

// Something a client asks of the campaign
struct CampaignRequest
{
    static constexpr size_t kMaxText = 64;
    uint8_t action = 0;
    int32_t a = 0;
    int32_t b = 0;
    std::string text;
};
void WriteCampaignRequest(BitWriter& writer, const CampaignRequest& message);
bool ReadCampaignRequest(BitReader& reader, CampaignRequest& out);

// How the ship stands in its system, often
struct TravelMessage
{
    double clock = 0.0;
    uint64_t system = 0;
    bool underway = false;
    bool landed = false; // the ship itself on the ground at a hub
    uint8_t pad = 0;     // on which of its pads
    int8_t target = -1;
    int8_t body = -1;
    int8_t region = -1;
    glm::dvec3 position{0.0};
    glm::vec3 velocity{0.0f};
    // Setting out from orbit, and the orbit it is in (CampaignState::Travel)
    int8_t from = -1;
    double setOut = 0.0;
    glm::vec3 departWay{0.0f};
    glm::vec3 orbitOut{0.0f};
    double orbitSince = 0.0;
    // Going round to be over where the shuttle goes down (CampaignState::Travel::overAt)
    glm::vec3 overFrom{0.0f};
    glm::vec3 overAt{0.0f};
    glm::vec3 overVia{0.0f};
    double overSince = 0.0;
    float overSeconds = 0.0f;
};
void WriteTravel(BitWriter& writer, const TravelMessage& message);
bool ReadTravel(BitReader& reader, TravelMessage& out);

// The shared navigation map
struct MapViewMessage
{
    uint8_t driver = 0;
    uint16_t serial = 0;
    uint8_t level = 1;
    uint64_t system = 0;
    int8_t selected = -1;
    int8_t region = -1;
    bool hasPickedSystem = false;
    uint64_t pickedSystem = 0;
    glm::vec3 focus{0.0f};
    float distance = 60.0f;
    float yaw = 0.6f;
    float pitch = 0.55f;
};
void WriteMapView(BitWriter& writer, const MapViewMessage& message);
bool ReadMapView(BitReader& reader, MapViewMessage& out);

// A console command line, printable ASCII, cut to the length a command needs
inline constexpr size_t kMaxCommandLength = 160;
void WriteCommand(BitWriter& writer, const std::string& line);
bool ReadCommand(BitReader& reader, std::string& out);

struct InteractMessage
{
    uint8_t kind = 0; // matches InteractionKind
    uint16_t index = 0;
    uint16_t item = 0; // the gun a crate is asked to fill
};

// A shot the client has already played for itself
struct ShotMessage
{
    uint32_t shotNumber = 0;
    // The host tick this client was drawing everyone else at when it pulled the trigger
    uint32_t renderTick = 0;
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f};
    // What this client saw it strike, and which part of that
    static constexpr uint8_t kGiant = 255;
    uint8_t beast = 0; // 0 none, kGiant, or a creature's NetId and one
    uint8_t part = 0;
};

// A client putting something down
struct DropMessage
{
    uint16_t item = 0;
    uint8_t count = 1;
    // What state the thing is in, for things that have any
    uint16_t rounds = 511;
    uint16_t reserve = 511;
    uint8_t side = 15;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
};

inline constexpr uint16_t kDefaultLoad = 511;

// Builds the event that tells everybody a pickup has appeared on the floor
WorldEventMessage PickupSpawnedEvent(uint16_t index, uint16_t item, uint8_t count, uint16_t rounds,
                                     uint16_t reserve, const glm::vec3& position,
                                     const glm::vec3& velocity, uint8_t side = 15);

inline constexpr uint8_t kMaxDynamicBodies = 32;

struct DynamicBodyState
{
    uint16_t id = 0;
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

// Who else is here and where they can be reached
struct PeerEntry
{
    uint8_t id = 0;
    std::string name;
};

struct PeerListMessage
{
    uint8_t count = 0;
    // Whether the host has started the game, or everybody is still in the lobby
    bool started = false;
    std::array<PeerEntry, kMaxPlayers> peers{};
};

struct WorldStateMessage
{
    uint8_t count = 0;
    std::array<DynamicBodyState, kMaxDynamicBodies> bodies{};
};

// The creatures, as the host's simulation has them
inline constexpr uint8_t kMaxCreatures = 8;
// Nobody has hold of this player
inline constexpr uint8_t kNotHeld = 0xFF;

struct CreatureSnapshot
{
    uint8_t id = 0;
    uint32_t seed = 0;
    glm::vec3 position{0.0f}; // at its feet
    float yaw = 0.0f;
    float speed = 0.0f;
    float windup = 0.0f;       // 0 to 1 through a strike's wind-up
    float health = 1.0f;       // as a fraction
    bool alive = true;
    // Lying as if dead while alive
    bool down = false;
    float crouch = 0.0f;       // 0 to 1, how low it is creeping
    // What it has in mind, as the brain's Behavior
    uint8_t behavior = 0;
    bool quiet = false;
    // What it is doing with its limbs and head
    uint8_t action = 0;
    float actionPhase = 0.0f;
    int8_t actionSide = 1;
    glm::vec3 actionTarget{0.0f};
    // How far through a jump it is, 0 on the ground
    float airborne = 0.0f;
    // What its head is turned to, when anything
    bool look = false;
    glm::vec3 lookAt{0.0f};
    uint8_t cling = 0;
    float wallYaw = 0.0f;
    // Up on its back legs (Creature::StandWanted)
    bool stand = false;
    // Which of the things lying about it is taking, and whether it has it yet
    int16_t holds = -1;
    bool has = false;
};

// The giant at a site, when there is one (Giant)
struct GiantSnapshot
{
    bool present = false;
    uint8_t kind = 0;   // GiantKind
    uint32_t seed = 0;
    glm::vec3 position{0.0f};
    float yaw = 0.0f;
    uint8_t mode = 0;   // Giant::Mode
    glm::vec3 lookAt{0.0f};
    float strike = 0.0f; // how far through a blow
    glm::vec3 strikeAt{0.0f};
    // What the host's thinking leaves its body to show (Giant::ShownExtras)
    float peek = 0.0f;
    uint8_t flags = 0;
    int8_t holding = -1;
    glm::vec3 reachDoor{0.0f};
    glm::vec3 reachInside{0.0f};
    float thrown = -1.0f;
    float pullOut = 0.0f;
    uint8_t signal = 0;
    float signalFor = 0.0f;
};

struct CreatureStateMessage
{
    uint16_t sequence = 0;
    uint8_t count = 0;
    std::array<CreatureSnapshot, kMaxCreatures> creatures{};
    GiantSnapshot giant;
};

// How something lying limp lies, a piece at a time
enum class LimpKind : uint8_t
{
    Player = 0,
    Creature,
    Giant,
    Count
};

inline constexpr size_t kMaxLimpPieces = 63;

struct LimpMessage
{
    LimpKind kind = LimpKind::Player;
    uint8_t id = 0;
    uint16_t sequence = 0;
    glm::vec3 at{0.0f};             // its first piece
    std::vector<glm::vec3> off;     // each from there
    std::vector<glm::quat> turn;
};

const char* MessageTypeName(MessageType type);

enum class JoinRejection : uint8_t
{
    None = 0,
    VersionMismatch,
    ServerFull,
    Count
};

// One frame of somebody talking
inline constexpr int kRadioChannels = 3;

struct VoiceMessage
{
    uint8_t speaker = 0;
    bool creature = false;
    // The hand radio's channel it was said on, heard by everybody carrying one set to it, however far; 0 if said aloud
    uint8_t radio = 0;
    uint16_t sequence = 0;
    std::vector<uint8_t> frame;
};

struct JoinMessage
{
    uint16_t protocolVersion = kProtocolVersion;
    std::string name;
    std::string key; // which player it is, the same each time they come back (net.player_key)
};

struct WelcomeMessage
{
    uint8_t playerId = 0;
    uint32_t tick = 0;
    uint16_t tickRate = 60;
    uint16_t snapshotRate = 30;
};

struct RejectedMessage
{
    JoinRejection reason = JoinRejection::None;
    uint16_t serverVersion = kProtocolVersion;
};

// A dead player's support drone, as its owner's machine has it
struct DroneState
{
    bool active = false;
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    float headYaw = 0.0f;
    float headPitch = 0.0f;
    float health = 100.0f;
    float rebootLeft = 0.0f; // shut down while above zero
    bool lightOn = false;
    uint8_t form = 0;       // DroneForm
    float deployAt = 7.2f;  // SupportDrone::DeployAt
    int dock = -1;          // of the shuttle's, while it comes out of one
};

struct InputCommand
{
    uint32_t sequence = 0;
    PlayerInput input;
};

struct InputMessage
{
    uint8_t count = 0;
    std::array<InputCommand, kInputRedundancy> commands{};
    // What this client has in its hands, and what its hands are doing
    uint8_t heldItem = 0;
    float aim = 0.0f;
    bool reloading = false;
    float reloadProgress = 0.0f;
    bool reloadEmpty = false;
    uint8_t side = 0; // rounds on the gun's side
    // Whether their torch is lit, which the host cannot work out for itself
    bool torchOn = false;
    // Dead, the drone they are driving
    DroneState drone;
    // The low bits of the last host tick this client saw, echoed straight back
    uint16_t ackTick = 0;
};

// What one player looks like from outside
struct PlayerSnapshot
{
    uint8_t playerId = 0;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    PlayerStance stance = PlayerStance::Standing;
    float leanAmount = 0.0f;
    float stridePhase = 0.0f;
    float health = 100.0f;
    bool grounded = true;
    bool alive = true;

    // What is in their hands, and what those hands are doing
    uint8_t heldItem = 0;
    // How far the sights are up
    float aim = 0.0f;
    bool reloading = false;
    float reloadProgress = 0.0f;
    bool reloadEmpty = false;
    uint8_t side = 0;
    bool torchOn = false;

    // Climbing
    bool mantling = false;
    // On a ladder, and which of the level's
    bool climbing = false;
    uint8_t ladder = 0;
    // Swimming: drawn lying forward in the water, stroking (PlayerBody)
    bool swimming = false;
    bool jetting = false; // afloat, on its suit's jets
    float mantlePhase = 0.0f;
    glm::vec3 mantleEdge{0.0f};

    // Their round trip to the host, in milliseconds, as the host measures it
    uint16_t pingMs = 0;

    // Held by a creature
    uint8_t heldBy = kNotHeld;
    // Carried in a lift's car by the host (NetHost::SetPlayerRiding)
    bool riding = false;
    // How close they are to working free of its grip, 0 to 1
    float struggle = 0.0f;

    // Dead, the drone they are driving, as their machine last said
    DroneState drone;
};

struct SnapshotMessage
{
    uint32_t tick = 0;
    uint32_t lastProcessedInput = 0;
    uint8_t count = 0;
    std::array<PlayerSnapshot, kMaxPlayers> players{};
};

// Writing

void WriteMessageHeader(BitWriter& writer, MessageType type);
void WriteJoin(BitWriter& writer, const JoinMessage& message);
void WriteWelcome(BitWriter& writer, const WelcomeMessage& message);
void WriteRejected(BitWriter& writer, const RejectedMessage& message);
// An input as it is once it has been sent, which is what both ends step with
PlayerInput AsSent(const PlayerInput& input);
void WriteInput(BitWriter& writer, const InputMessage& message);
void WriteSnapshot(BitWriter& writer, const SnapshotMessage& message);
void WriteWorldEvent(BitWriter& writer, const WorldEventMessage& message);
void WriteInteract(BitWriter& writer, const InteractMessage& message);
void WriteShot(BitWriter& writer, const ShotMessage& message);
void WriteWorldState(BitWriter& writer, const WorldStateMessage& message);
void WriteDrop(BitWriter& writer, const DropMessage& message);
void WritePeerList(BitWriter& writer, const PeerListMessage& message);
void WriteVoice(BitWriter& writer, const VoiceMessage& message);
void WriteCreatureState(BitWriter& writer, const CreatureStateMessage& message);
void WriteLimp(BitWriter& writer, const LimpMessage& message);

// Reading

bool ReadMessageHeader(BitReader& reader, MessageType& outType);
bool ReadJoin(BitReader& reader, JoinMessage& out);
bool ReadWelcome(BitReader& reader, WelcomeMessage& out);
bool ReadRejected(BitReader& reader, RejectedMessage& out);
bool ReadInput(BitReader& reader, InputMessage& out);
bool ReadSnapshot(BitReader& reader, SnapshotMessage& out);
bool ReadWorldEvent(BitReader& reader, WorldEventMessage& out);
bool ReadInteract(BitReader& reader, InteractMessage& out);
bool ReadShot(BitReader& reader, ShotMessage& out);
bool ReadWorldState(BitReader& reader, WorldStateMessage& out);
bool ReadDrop(BitReader& reader, DropMessage& out);
bool ReadPeerList(BitReader& reader, PeerListMessage& out);
bool ReadVoice(BitReader& reader, VoiceMessage& out);
bool ReadCreatureState(BitReader& reader, CreatureStateMessage& out);
bool ReadLimp(BitReader& reader, LimpMessage& out);

} // namespace pred
