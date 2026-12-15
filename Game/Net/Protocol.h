#pragma once

#include "Engine/Net/BitStream.h"
#include "Game/Player/PlayerTypes.h"

#include <array>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace pred
{

// The wire format. Everything that crosses between machines is written and read here and nowhere
// else, so there is one place to look when a packet is wrong and one place to change when the
// format moves on.
//
// Two rules hold throughout:
//   - Every read is checked. A packet is attacker-controlled input, so a reader that believes a
//     count field it was handed will happily be told to allocate four billion players.
//   - Values are quantised to what the game can actually perceive. A position good to two
//     millimetres is indistinguishable from a full float and costs less than half as much.

// Bumped whenever the wire changes shape. Two ends that disagree are refused at the door rather
// than left to misread each other, which is what a wire mismatch actually looks like from inside.
inline constexpr uint16_t kProtocolVersion = 66; // (66: parts for the suits bought, and the terminal's pages with them -- FIX 1031. 65: what is asked of a campaign reordered, the crew's new contracts and stands -- FIX 1004 on)
// How many bits name a message type. Five, so there is room to add one.
inline constexpr uint32_t kMessageTypeBits = 5;
inline constexpr uint8_t kMaxPlayers = 4;
inline constexpr uint16_t kDefaultPort = 27015;

// Each input packet repeats the last few ticks of input. Losing one then costs nothing, because
// the next packet still carries what the lost one held. Redundancy is far cheaper than a resend:
// an input is only useful for a few milliseconds, and by the time a resend arrived it would be a
// tick the host had already run past.
inline constexpr uint8_t kInputRedundancy = 3;

// How far a voice carries, in metres.
//
// The host refuses to forward speech to anybody further away than this, so a player never receives
// audio they are not entitled to hear. That matters in a game where listening is how you find
// people: forwarding everything and letting each listener attenuate it would work and would also
// mean the whole conversation was on every machine, which is a thing somebody could read.
//
// Shorter than the mixer silences a sound at, so the cut always happens because of this rather than
// because a voice faded to nothing. Past it the mixer is doing nothing anyway.
inline constexpr float kVoiceRange = 28.0f;

enum class MessageType : uint8_t
{
    Join = 1,   // client to host, reliable: let me in, here is who I am
    Welcome,    // host to client, reliable: you are player N and here is the tick
    Rejected,   // host to client, reliable: no, and this is why
    PeerList,   // host to client, reliable: who else is here
    Input,       // client to host, unreliable, every tick
    Snapshot,    // host to client, unreliable, at the send rate
    Leave,       // either direction, reliable
    WorldEvent,  // host to client, reliable: something in the world changed
    Interact,    // client to host, reliable: I want to use that
    Shot,        // client to host, reliable: I pulled the trigger
    WorldState,  // host to client, unreliable: where the loose physics has got to
    Drop,        // client to host, reliable: I am putting this down
    // client to host, reliable: my world is built, tell me what has already happened.
    //
    // The host used to send that the moment it let somebody in, which is a moment too early: a
    // client builds its world when it leaves the title screen, a frame or more after the welcome
    // arrives, so every door that had been opened and every item that had been taken was applied to
    // a world that was then thrown away and rebuilt from the map. Only the client knows when it is
    // ready, so only the client can ask.
    Ready,
    // Voice, both directions, unreliable.
    //
    // A client sends its own frames to the host and the host passes them on to whoever is close
    // enough to hear. Unreliable on purpose: a frame is useful for a twentieth of a second and a
    // resend would arrive after the word it belonged to, and the codec fills a gap better than a
    // late packet would anyway.
    Voice,
    // Host to client, unreliable, at the world-state rate: where each creature is and what its body
    // is doing. Its mind runs on the host alone.
    Creatures,
    // Client to host, reliable: I have started using what is in my hand, finished, or stopped.
    ItemUse,
    // Client to host, reliable: the kit I have just drawn at the loadout locker, so the host can keep count of it.
    Loadout,
    // Client to host, reliable, developer builds only: one of the world's console commands (a creature, say), to be
    // run where the world is. The host runs only the ones it lists as the world's.
    Command,
    // Host to client, reliable: part of a document too big for one message -- the campaign -- sent whole and put back
    // together at the far end (DocumentPart).
    Document,
    // Client to host, reliable: something asked of the campaign -- a course set, an upgrade bought, an entry marked --
    // for the host to check and do (CampaignRequest).
    Request,
    // Host to client, unreliable, ten times a second while a campaign is open: the campaign's clock and the ship under way
    // (TravelMessage).
    Travel,
    // Both directions, reliable: the navigation map, which everybody shares -- what it shows and from where. Whoever moves
    // it sends it to the host, and the host to everybody (MapViewMessage).
    MapView,
    Count
};

// Discrete changes to the world. Reliable, because each one is a thing that happened rather than a
// value that will be sent again: missing "the door opened" leaves the door shut for that player for
// ever, where missing a snapshot costs a thirtieth of a second.
enum class WorldEventKind : uint8_t
{
    DoorMoved = 1,   // a door was opened or closed
    PickupTaken,     // something was picked up off the floor
    PickupSpawned,   // something was dropped onto it
    LockerUsed,      // somebody got into or out of a locker
    AmmoTaken,       // a crate was drawn from
    ShotFired,       // so everyone sees the flash and the tracer
    PlayerDamaged,   // health changed, and by whose hand
    PlayerDied,      // with the direction of the blow, for the ragdoll
    PlayerRespawned,
    Sound,           // a sound somewhere, by the key of its name, for what nothing else carries
    ItemUsed,        // somebody started, finished or stopped using what they are holding
    FlareThrown,     // a lit flare left somebody's hand: where, how fast, how long it has left
    DoorUnlocked,    // a locked door, opened with a keycard
    FacilityChanged, // the generated facility is now the one planned from this seed (in `item`)
    CorpseCarried,   // a creature (`index`) has taken the body lying at `position` in its jaws
    CorpseDropped,   // and put it down, at `position`
    CorpseBitten,    // the body at `position` bitten there, in its part `index` -- torn off, with `flag` -- and
                     // `amount` of it left
    DroneHit,        // a dead player's (`player`) drone struck: shoved by `direction` (an impulse), hurt by `amount`
    EverybodyDown,   // everybody is down for good: the deployment is over, and everybody is back in `amount` seconds
    // How the mission stands (MissionState): its stage in `index`, power in `flag`, somebody at the terminal in
    // `flag2`, the download's progress in `amount`, the launch countdown in tenths of a second in `item` (0 when
    // nobody has launched), and once it is over whether the drive left (`rounds` 1) and who was aboard (`other`); a survey's readings
    // taken (`direction.x`, a bit a marker) and a rack's drive bay (`direction.y`, MissionState::rack).
    Mission,
    // A cinematic started (`flag`) from `amount` seconds in, by the key of its name (`item`), or the one playing stopped.
    Cinematic,
    // Where everybody is and how the ship stands: the map (`index`), the site the ship is over (`item`, 0 for none),
    // whether the shuttle is ready to go down (`flag`), and whether it is under way (`flag2`): the seconds left of the
    // journey (`amount`) out of how long it is (`direction.x`); and the orders: how they stand (`other`), for which site
    // (`rounds`), and how far into their briefing (`direction.y`).
    ShipState,
    // The game's rules, as the host has set them in the lobby: friendly fire (`flag`). Room in it for more.
    Rules,
    // Who has the navigation map (`player`; 255 nobody): one at a time, the first to open it.
    MapHeld,
    // A lift (`index`): off from a stop (`other`) to another (`item`) when `flag`; or else its doors opening at `item` -- or, told
    // somebody joining (`flag2`), standing there with them shut.
    Lift,
    // The ship's terminal (PredationGameContracts.cpp): the page everybody sees (`index`), its row picked out (`item`) and how far
    // its list is scrolled (`rounds`).
    Terminal,
    // Who sits in each of the shuttle's four seats (`item`: four bits a seat, a player's number or fifteen for nobody).
    Seats,
    // A deposit on the site (`index`) and how much is left in it (`other`): told as a sample is taken out, and to somebody joining.
    Deposit,
    // A survey's markers (MissionState::survey, Phase 6): how many (`index`), each packed into a word of `packed` -- its setup, its
    // legs' lengths, the ground under them and how far its reading has got.
    Survey,
    // Something of a player's (`player`) used up in the world by the host -- a marker planted, a board fitted, a copy unit connected
    // (`item`): out of that player's hands, on their own machine.
    ItemSpent,
    // Who is at a device worked up close (`index`, MissionProps::Device): `player`, or 15 for nobody -- one at a time (FIX 759).
    DeviceHeld,
    // A giant's or a leviathan's sound (`item`, a sound's key) where it made it (`position`), its gain (`amount`) and pitch
    // (`direction.x`): heard a long way off, as the host hears it (FIX 762).
    GiantSound,
    // A shuttle's back door (`index`: the hangar's 0, the site's 1): wanted shut (`flag`), and -- put there at once (`flag2`: a
    // cinematic's, or somebody joining) -- how far along its doors stand (`amount`, Shuttle::kDoorsClip).
    ShuttleDoors,
    // How everybody has their suit made up (`suits`: SuitChoice::Bits each, the top bit set in work clothes).
    Suits,
    Count
};

struct WorldEventMessage
{
    WorldEventKind kind = WorldEventKind::Count;
    // Which door, pickup, locker or crate. (Sixteen bits: a big site has more than 255 doors, and the pickups of a few sites run
    // past that -- cut to eight, the 256th door opened the first on everybody else's machine: FIX 837.)
    uint16_t index = 0;
    uint8_t player = 0;   // who did it, or who it happened to
    uint8_t other = 0;    // the other party: an occupant, a killer, a stack count
    uint16_t item = 0;    // item id, for a pickup
    // What a spawned pickup is carrying, for a weapon. kDefaultLoad when it has no particular state.
    uint16_t rounds = 511;
    uint16_t reserve = 511;
    bool flag = false;    // open, or hit
    // For a shot: whether what it struck was a fixed surface, as opposed to a person. A hole put on
    // somebody is left hanging in the air the moment they move, so this decides whether one is left
    // at all. Separate from `flag` because a round that hits a player has still hit something.
    bool flag2 = false;
    // Something that already happened, sent to catch a newcomer up rather than happening now. Applied
    // the same and heard not at all: a player joining a game used to arrive to the sound of every door
    // that had been opened and every item that had been dropped, all at once.
    bool quiet = false;
    float amount = 0.0f;  // damage, or remaining health
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f};
    std::array<uint32_t, 6> packed{}; // (a survey's markers: Survey)
    std::array<uint64_t, kMaxPlayers> suits{};
};

// Using what is in the hand: started, finished or stopped, on what (the item), and on whom or what --
// the person being patched up, the door being opened. The host checks all of it before anything happens.
struct ItemUseMessage
{
    enum Phase : uint8_t
    {
        Start = 0,
        Finish = 1,
        Stop = 2,
        // The second half of a use that has one: a lit flare, thrown.
        Throw = 3
    };
    uint8_t phase = Start;
    uint16_t item = 0;
    uint8_t target = 0xFF; // a player, or 0xFF for yourself
    uint8_t door = 0xFF;   // a door, or 0xFF for none
    glm::vec3 position{0.0f}; // where a thrown flare leaves the hand
    glm::vec3 velocity{0.0f}; // and how fast
};
void WriteItemUse(BitWriter& writer, const ItemUseMessage& message);
bool ReadItemUse(BitReader& reader, ItemUseMessage& out);

// A kit drawn at the loadout locker: what, and how many of each. Everything issued that the player had before is handed
// back, so this is all of it.
struct LoadoutMessage
{
    static constexpr size_t kMaxPicks = 15;
    struct Pick
    {
        uint16_t item = 0;
        uint8_t count = 0;
    };
    std::vector<Pick> picks;
    // And the rounds handed back in the weapons that went back into the armoury (Phase 8), by the weapon's item: the host knows what
    // somebody carries, not what is left in it.
    static constexpr size_t kMaxBack = 4;
    struct Back
    {
        uint16_t item = 0;
        uint16_t rounds = 0;
    };
    std::vector<Back> back;
};
void WriteLoadout(BitWriter& writer, const LoadoutMessage& message);
bool ReadLoadout(BitReader& reader, LoadoutMessage& out);

// A document too big for one message (the campaign, as JSON), in parts: which kind of document, which sending of it,
// which part of how many, and that part's bytes. Reliable messages arrive in order, so the parts are simply put end to
// end; a part of a newer sending starts again.
enum class DocumentKind : uint8_t
{
    Campaign = 0,
    // What a test site is made as, over its world (test_site and the site_ commands, on the host): "biome\nground\nwater", each empty
    // for the world's own -- sent before the site, so everybody makes the same one.
    SiteChoices = 1,
    // What falls at the site, held there by the host (site_weather): "kind\namount" -- everybody under the same sky.
    SiteWeather = 2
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
// A document cut into the parts it is sent in: none for one too big to send (over 255 parts).
std::vector<DocumentPart> SplitDocument(DocumentKind kind, uint16_t serial, const std::string& text);

// Something a client asks of the campaign: what (an action the game numbers), two numbers and a short text for it.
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

// How the ship stands in its system, often: the part of the campaign that changes every moment, which the whole campaign is
// not sent for.
struct TravelMessage
{
    double clock = 0.0;
    uint64_t system = 0;
    bool underway = false;
    bool landed = false; // the ship itself on the ground at a hub
    int8_t target = -1;
    int8_t body = -1;
    int8_t region = -1;
    glm::dvec3 position{0.0};
    glm::vec3 velocity{0.0f};
    // Setting out from orbit, and the orbit it is in (CampaignState::Travel), so every machine flies and draws the same.
    int8_t from = -1;
    double setOut = 0.0;
    glm::vec3 departWay{0.0f};
    glm::vec3 orbitOut{0.0f};
    double orbitSince = 0.0;
    // Going round to be over where the shuttle goes down (CampaignState::Travel::overAt).
    glm::vec3 overFrom{0.0f};
    glm::vec3 overAt{0.0f};
    glm::vec3 overVia{0.0f};
    double overSince = 0.0;
    float overSeconds = 0.0f;
};
void WriteTravel(BitWriter& writer, const TravelMessage& message);
bool ReadTravel(BitReader& reader, TravelMessage& out);

// The shared navigation map: which scale it is at (0 the galaxy, 1 a system, 2 a body), which system and what in it is picked
// out (a body, an area on it, a system on the galaxy), and the camera -- what it looks at, from how far, turned how. Who moved it
// last, and their count of moves, so an older move overtaken on the way is not applied over a newer one.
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

// A console command line, printable ASCII, cut to the length a command needs.
inline constexpr size_t kMaxCommandLength = 160;
void WriteCommand(BitWriter& writer, const std::string& line);
bool ReadCommand(BitReader& reader, std::string& out);

// What a client asks the host to do. It is a request: the host checks the player is close enough
// and that the thing is still there before anything happens.
struct InteractMessage
{
    uint8_t kind = 0; // matches InteractionKind
    uint16_t index = 0; // (sixteen bits, as WorldEventMessage's: FIX 837)
};

// A shot the client has already played for itself. The host re-runs it: it owns the ammunition, the
// fire rate and what the round hit.
struct ShotMessage
{
    uint32_t shotNumber = 0;
    // The host tick this client was drawing everyone else at when it pulled the trigger. Remote
    // players are shown a fixed delay in the past, so this is the only moment at which the shot
    // was aimed at anything, and it is the moment the host has to rewind to.
    uint32_t renderTick = 0;
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f};
};

// A client putting something down. It is a request like any other: the host spawns the item and
// tells everybody, and the client waits to be told rather than dropping one of its own. A client
// that dropped locally created an item nobody else had, which could not then be picked up and
// could be dropped again for a second copy.
struct DropMessage
{
    uint16_t item = 0;
    uint8_t count = 1;
    // What state the thing is in, for things that have any: a weapon keeps the magazine it was
    // carrying. 511 means "whatever it starts with", which is what everything else sends.
    uint16_t rounds = 511;
    uint16_t reserve = 511;
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
};

// The value that means "no particular state; use whatever this item starts with". Nine bits on the
// wire, so it is the largest number those bits can carry.
inline constexpr uint16_t kDefaultLoad = 511;

// Builds the event that tells everybody a pickup has appeared on the floor.
//
// One function because there are two callers -- the host putting its own item down, and the host
// serving a client's request to put one down -- and written out by hand they drifted: the second
// filled in everything except what the weapon was carrying, so the field kept its default, which
// means "whatever this item starts with". Every machine but the host then put a full magazine on
// the floor, and a weapon dropped by anybody other than the host was picked up full.
//
// A dropped weapon keeping its magazine is a rule about the game, not about either call site, so it
// is written once where it cannot be half-remembered.
WorldEventMessage PickupSpawnedEvent(uint8_t index, uint16_t item, uint8_t count, uint16_t rounds,
                                     uint16_t reserve, const glm::vec3& position,
                                     const glm::vec3& velocity);

// Where the loose rigid bodies have got to. Unreliable and periodic, because a crate sliding across
// the floor is a value that will be sent again rather than an event.
inline constexpr uint8_t kMaxDynamicBodies = 32;

struct DynamicBodyState
{
    uint16_t id = 0; // (the pickup: sixteen bits, as WorldEventMessage::index -- FIX 837)
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

// Who else is here and where they can be reached. Sent by the host whenever the roster changes.
//
// It exists for one reason: when the host goes, whoever is left has to find each other, and by
// then there is nobody to ask. The addresses are the ones the host saw, so on one network they are
// the machines' own addresses and work; through a router they are the hole that router punched,
// which stays open only as long as it stays open.
struct PeerEntry
{
    uint8_t id = 0;
    std::string name;
};

struct PeerListMessage
{
    uint8_t count = 0;
    // Whether the host has started the game, or everybody is still in the lobby. A guest waits in
    // the lobby until this is set, and goes in when it is.
    bool started = false;
    std::array<PeerEntry, kMaxPlayers> peers{};
};

struct WorldStateMessage
{
    uint8_t count = 0;
    std::array<DynamicBodyState, kMaxDynamicBodies> bodies{};
};

// The creatures, as the host's simulation has them.
//
// State rather than events, like the loose bodies: a creature is only shown on every machine but
// the host's, so all anybody else needs is where it is and what its body is doing, and a lost packet
// is replaced a thirtieth of a second later. Sent even when there are none, so that a creature the
// host has removed disappears everywhere else too.
inline constexpr uint8_t kMaxCreatures = 8;
// Nobody has hold of this player.
inline constexpr uint8_t kNotHeld = 0xFF;

struct CreatureSnapshot
{
    uint8_t id = 0;
    // What it was made from, so every machine builds the same animal. In every packet rather than
    // once: something sent once can be missed, and a late joiner never had the chance to receive it.
    uint32_t seed = 0;
    glm::vec3 position{0.0f}; // at its feet
    float yaw = 0.0f;
    float speed = 0.0f;        // metres a second, for the walk cycle and for guessing ahead
    float windup = 0.0f;       // 0 to 1 through a strike's wind-up
    float health = 1.0f;       // as a fraction
    bool alive = true;
    // Lying as if dead while alive -- playing it. Drawn exactly as a death.
    bool down = false;
    float crouch = 0.0f;       // 0 to 1, how low it is creeping
    // What it has in mind, as the brain's Behavior. Only the host has a brain that runs; everybody else
    // needs this to make the sounds that go with it -- a growl while it hunts, a chitter while it looks.
    uint8_t behavior = 0;
    // What it is doing with its limbs and head: a blow, a grab, carrying somebody, a call, a door. Which,
    // how far through, which arm, and aimed where. Sent only when it is doing one.
    uint8_t action = 0;
    float actionPhase = 0.0f;
    int8_t actionSide = 1;
    glm::vec3 actionTarget{0.0f};
    // How far through a jump it is, 0 on the ground.
    float airborne = 0.0f;
    // What its head is turned to, when anything.
    bool look = false;
    glm::vec3 lookAt{0.0f};
    // What it is clinging to -- the floor, a wall, the ceiling, or falling from it (Creature::Cling) --
    // and, up a wall, which way the wall faces. Its position is where its feet are, wherever that is.
    uint8_t cling = 0;
    float wallYaw = 0.0f;
    // Up on its back legs (Creature::StandWanted).
    bool stand = false;
};

// The giant at a site, when there is one (Giant): what it is made from, where it is and what it is doing. Its body is posed on
// every machine from these.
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
    // What the host's thinking leaves its body to show (Giant::ShownExtras).
    float peek = 0.0f;
    uint8_t flags = 0; // 1 frozen, 2 reaching in, 4 eating, 8 lowering to throw
    int8_t holding = -1;
    glm::vec3 reachDoor{0.0f};
    glm::vec3 reachInside{0.0f};
    float thrown = -1.0f;
    float pullOut = 0.0f;
};

struct CreatureStateMessage
{
    // Counts up with every message, so a packet that arrives after a newer one is recognised as old
    // and ignored instead of pulling the creature back to where it was.
    uint16_t sequence = 0;
    uint8_t count = 0;
    std::array<CreatureSnapshot, kMaxCreatures> creatures{};
    GiantSnapshot giant;
};

const char* MessageTypeName(MessageType type);

enum class JoinRejection : uint8_t
{
    None = 0,
    VersionMismatch,
    ServerFull,
    Count
};

// One frame of somebody talking.
//
// `speaker` is filled in by the host on the way out. A client sending its own voice leaves it
// alone: the host knows perfectly well who a packet came from, and trusting a client to say would
// let one talk as somebody else.
//
// The sequence is what lets the far end tell a lost frame from a late one, so it can ask the codec
// to invent the gap rather than play a stale frame out of order.
struct VoiceMessage
{
    // A player's number, or -- when `creature` is set -- a creature's: one saying back something it heard.
    uint8_t speaker = 0;
    bool creature = false;
    uint16_t sequence = 0;
    std::vector<uint8_t> frame;
};

struct JoinMessage
{
    uint16_t protocolVersion = kProtocolVersion;
    std::string name;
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

// A dead player's support drone, as its owner's machine has it: where it is, which way its camera is
// looking, and how it is. Its owner simulates it, so it rides with their input to the host and with their
// snapshot from the host to everybody else. Inactive, it is one bit.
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
};

// One tick of intent, with the tick it belongs to. The host replies with the last sequence it ran,
// which is how the client knows which of its predicted ticks are settled and which it must replay.
struct InputCommand
{
    uint32_t sequence = 0;
    PlayerInput input;
};

struct InputMessage
{
    uint8_t count = 0;
    std::array<InputCommand, kInputRedundancy> commands{};
    // What this client has in its hands, and what its hands are doing. It rides along with the
    // input because it changes at about the same rate and there is nowhere cheaper to put it. The
    // host cannot know any of it otherwise, which is why only the host was ever seen holding
    // anything.
    uint8_t heldItem = 0;
    float aim = 0.0f;
    bool reloading = false;
    float reloadProgress = 0.0f;
    bool reloadEmpty = false; // from an empty magazine, which has its own animation
    // Whether their torch is lit, which the host cannot work out for itself: it is a key this
    // client pressed and nothing else in the protocol implies it. Without it everybody's torch is
    // visible only to themselves, so two players standing in the same dark room see two different
    // rooms -- one lit, one not.
    bool torchOn = false;
    // Dead, the drone they are driving.
    DroneState drone;
    // The low bits of the last host tick this client saw, echoed straight back.
    //
    // That echo is the whole of how a ping is measured. The host knows when it sent every tick
    // because it counts them itself, so the gap between the tick it is on and the tick coming back
    // to it is the round trip, and nothing has to carry a clock or agree about what time it is.
    // Sixteen bits wraps every eighteen minutes at sixty ticks a second, which unsigned subtraction
    // handles without being told.
    uint16_t ackTick = 0;
};

// What one player looks like from outside. Deliberately smaller than PlayerState: a remote player
// needs to be drawn and heard, not simulated, so timers and buffers stay on the host.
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

    // What is in their hands, and what those hands are doing. Sent as the item rather than the
    // weapon so a medical kit shows up as well as a rifle: from outside, holding something is
    // holding something.
    uint8_t heldItem = 0;
    // How far the sights are up, not whether they are. Sights come up over a fifth of a second, and
    // sending a yes or no makes everyone else watch them snap.
    float aim = 0.0f;
    bool reloading = false;
    float reloadProgress = 0.0f;
    bool reloadEmpty = false; // from an empty magazine, which has its own animation
    // And whether their torch is lit, so the light it throws is in everybody's scene rather than
    // only in its owner's.
    bool torchOn = false;

    // Climbing. Sent as a flag, how far through it is, and where the ledge is, so everyone else
    // sees the climb rather than a body sliding up a wall. Only while it is happening, which is
    // under a second at a time.
    bool mantling = false;
    // On a ladder, and which of the level's (the same list on every machine): posed on its rungs.
    bool climbing = false;
    uint8_t ladder = 0;
    // Swimming: drawn lying forward in the water, stroking (PlayerBody).
    bool swimming = false;
    float mantlePhase = 0.0f;
    glm::vec3 mantleEdge{0.0f};

    // Their round trip to the host, in milliseconds, as the host measures it. Sent for everybody
    // rather than only for whoever is being written to, because a player list shows the whole
    // table: nobody else can measure a third party's connection, so the host has to say.
    uint16_t pingMs = 0;

    // Held by a creature -- being dragged off -- and which creature. The host
    // pins them where it says; their own machine has to stop guessing where their legs are taking them.
    uint8_t heldBy = kNotHeld;
    // Carried in a lift's car by the host (NetHost::SetPlayerRiding): not corrected by the client meanwhile.
    bool riding = false;
    // How close they are to working free of its grip, 0 to 1: the bar on their own screen.
    float struggle = 0.0f;

    // Dead, the drone they are driving, as their machine last said.
    DroneState drone;
};

struct SnapshotMessage
{
    uint32_t tick = 0;
    // The last input sequence the host ran for the client this snapshot is addressed to. Every
    // client gets a different value here, which is why a snapshot is written per client rather
    // than once and broadcast.
    uint32_t lastProcessedInput = 0;
    uint8_t count = 0;
    std::array<PlayerSnapshot, kMaxPlayers> players{};
};

// --- Writing -----------------------------------------------------------------------------------

void WriteMessageHeader(BitWriter& writer, MessageType type);
void WriteJoin(BitWriter& writer, const JoinMessage& message);
void WriteWelcome(BitWriter& writer, const WelcomeMessage& message);
void WriteRejected(BitWriter& writer, const RejectedMessage& message);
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

// --- Reading -----------------------------------------------------------------------------------
//
// Every one of these returns false on a malformed, truncated or implausible packet. The caller
// drops the packet; it never half-applies one.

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

} // namespace pred
