#pragma once

#include "Engine/Application.h"
#include "Engine/Render/Camera.h"
#include "Engine/Scene/Scene.h"
#include "Game/Interaction/InteractionSystem.h"
#include "Game/Items/Inventory.h"
#include "Game/Items/ItemDatabase.h"
#include "Game/Items/ItemAppearance.h"
#include "Game/Items/ItemIcons.h"
#include "Game/Items/Loadout.h"
#include "Game/Player/Suit.h"
#include "Game/Player/SuitChoice.h"
#include "Engine/Audio/AudioEngine.h"
#include "Engine/Audio/VoiceCapture.h"
#include "Engine/Audio/VoiceCodec.h"
#include "Engine/Net/LobbyClient.h"
#include "Engine/Render/PlanetRenderer.h"
#include "Engine/Render/SpriteRenderer.h"
#include "Engine/Render/WaterRenderer.h"
#include "Game/Net/NetSession.h"
#include "Engine/Net/LanDiscovery.h"
#include "Engine/Net/PortMapper.h"
#include "Engine/Navigation/NavMesh.h"
#include "Game/Campaign/Campaign.h"
#include "Game/Campaign/Contracts.h"
#include "Game/Campaign/Difficulty.h"
#include "Game/Campaign/Firsts.h"
#include "Game/Campaign/Resources.h"
#include "Game/Campaign/ScreenModel.h"
#include "Game/Campaign/ShipTerminal.h"
#include "Game/Campaign/CampaignStore.h"
#include "Game/Campaign/SystemMap.h"
#include "Game/Campaign/Travel.h"
#include "Game/Campaign/Universe.h"
#include "Game/Creature/Creature.h"
#include "Game/Creature/Giant.h"
#include "Game/Creature/Noise.h"
#include "Game/Creature/VoiceMemory.h"
#include "Game/Creature/TacticLearner.h"
#include "Game/Creature/CreatureTuning.h"
#include "Game/Player/PlayerBody.h"
#include "Game/Player/PlayerController.h"
#include "Game/Mission/Briefing.h"
#include "Game/World/Particles.h"
#include "Game/World/Weather.h"
#include "Game/World/Footprints.h"
#include "Game/World/Splashes.h"
#include "Game/Mission/Mission.h"
#include "Game/Mission/Objectives.h"
#include "Game/Mission/MissionProps.h"
#include "Game/World/Lifts.h"
#include "Game/Mission/SiteNames.h"
#include "Game/Cinematic/Cinematic.h"
#include "Game/Cinematic/CinematicEditor.h"
#include "Game/Cinematic/CinematicPlayer.h"
#include "Game/Player/SupportDrone.h"
#include "Game/Weapons/BulletHole.h"
#include "Game/Weapons/ShotResolver.h"
#include "Game/Weapons/WeaponDatabase.h"
#include "Game/Weapons/WeaponSystem.h"
#include "Game/World/LevelLights.h"
#include "Game/World/TestMap.h"
#include "Game/World/LabMap.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Outpost.h"
#include "Game/World/OutpostInteriors.h"
#include "Game/World/ShipMap.h"
#include "Game/World/SiteMap.h"
#include "Game/World/Surfaces.h"
#include "Tools/ModelEditor/ModelEditor.h"
#include "Game/World/WorldObjects.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <future>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

struct ImDrawList;

namespace pred
{

struct ImageData;

// The key an action is on, as the player has it bound, for putting in a sentence.
std::string KeyFor(const Input& input, const char* action);

// One sound the game asks for, and every recording of it there happens to be.
//
// Most of these are synthesised at startup from a recipe, which is why the game ships with
// almost no audio: a few hundred kilobytes of samples built in a few milliseconds. A recipe is a
// stand-in though, and the way it shows is repetition -- the same gunshot, sample for sample,
// forty times a magazine.
//
// So a folder of recordings replaces one. Drop wav files into Assets/Audio/<name>/ and they are
// used instead of the recipe, and a different one is picked each time it plays. Nothing has to
// be registered anywhere: the folder is the registration.
struct SoundVariants
{
    std::vector<SoundId> ids;
    SoundId Pick() const
    {
        if (ids.empty())
        {
            return kInvalidSound;
        }
        if (ids.size() == 1)
        {
            return ids.front();
        }
        return ids[static_cast<size_t>(std::rand()) % ids.size()];
    }
};

// Milestone 3 game: a first-person player controller in the developer test map, with a free-flying
// inspection camera available on a key.
class PredationGame final : public Game, public CinematicPlayer::Host
{
public:
    bool OnInit(Application& app) override;
    void OnShutdown() override;
    void OnEvent(const SDL_Event& event) override;
    void OnFixedUpdate(double fixedDt) override;
    void OnUpdate(double dt, double alpha) override;
    void OnRender() override;
    void OnImGui() override;

private:
    struct DynamicProp
    {
        Entity entity;
        BodyHandle body;
    };

    void RegisterCommands();
    void DrawDebugOverlays();
    // What F3 adds in the public build: ping, or everybody's ping when hosting.
    void DrawConnectionReadout();

    // --- The creature --------------------------------------------------------------------------
    //
    // In PredationGameCreatures.cpp. Only the authority -- the host, or a game played alone -- runs a
    // creature's mind; everybody else is shown where it is.
    NavMesh m_nav;
    // Each one holds a reference to m_scene, which is declared further down and so is destroyed
    // first. OnShutdown clears these before that can matter.
    std::vector<std::unique_ptr<Creature>> m_creatures;
    // Sounds made since the creatures last listened. Reported by whatever made them, drained each
    // tick by the creatures' hearing.
    std::vector<Noise> m_noises;
    // Where shots were fired since the site's wildlife last heard: the birds near them put up (Wildlife).
    std::vector<glm::vec3> m_shotsHeard;
    // A test following one of the site's flocks with the free camera (wildlife_view): which, how far off (-1: none).
    int m_wildlifeFollow = -1;
    float m_wildlifeFollowMetres = 10.0f;
    float m_creatureClock = 0.0f;
    bool m_showBrain = false;
    int m_inspectedCreature = 0;
    // The inspector: keep it on whichever creature is nearest, and what its timeline is filtered by.
    bool m_brainFollowNearest = false;
    char m_brainFilter[64] = {};
    std::string m_brainTab;
    // When each player last made a voice noise, so talking is a sound every half second rather than
    // fifty times a second.
    std::map<int, float> m_lastVoiceNoise;
    // What the creatures have heard people say, on the host, and what they are saying back now: which
    // creature, the frames, how far through, and the clock that paces them at the speed they were said.
    VoiceMemory m_voiceMemory;
    struct Mimicry
    {
        uint8_t creature = 0;
        std::vector<std::vector<uint8_t>> frames;
        size_t next = 0;
        float clock = 0.0f;
    };
    std::vector<Mimicry> m_mimicry;
    uint16_t m_mimicSequence = 0;
    // A creature says something back in `player`'s voice, from where it is.
    void StartMimicry(const Creature& creature, int player);
    void UpdateMimicry(float dt);
    // The wire: the number the next creature the host makes will go by, the count its messages
    // carry, and which of the client's received messages has been applied.
    uint8_t m_nextCreatureId = 0;
    uint16_t m_creatureSequence = 0;
    uint32_t m_appliedCreatureStates = 0;
    // A game starts without its creature; it arrives a while later, somewhere nobody is looking.
    // How many are still to come, when, and the seed the first is made from.
    int m_arrivalsPending = 0;
    float m_arrivalAt = 0.0f;
    uint32_t m_arrivalSeed = 0;
    void UpdateArrivals();
    // A point on the walkable surface that no player can see and none is near, for something to
    // appear at without anybody watching it appear.
    bool FindUnseenPoint(uint32_t seed, glm::vec3& out) const;
    void SendCreatureState();
    void ApplyCreatureState(const CreatureStateMessage& state);
    void BuildNavigation();
    // Whether the players are at the mission site, rather than in the testing area: the host's own player
    // says, since the host is who runs the creatures.
    bool AtSite() const;
    // The level's shape, for navigation: only the part of the world the players are in, the site or the
    // testing area. The two are far apart and nothing walks between them; a mesh of both took four times
    // as long to build.
    std::vector<glm::vec3> NavTriangles() const;
    // And the ways between its floors that are not floor -- the site's ladders -- for the same mesh.
    std::vector<NavMesh::Link> NavLinks() const;
    void SpawnCreatures();
    // The giant at a site, if there is one (Giant; PredationGameGiants.cpp): made, thought for on the host and shown everywhere,
    // heard far off (PlayGiant) and felt through the ground (m_tremor); sent with the creatures (GiantSnapshot).
    std::unique_ptr<Giant> m_giant;
    float m_tremor = 0.0f;
    // Whom the giant has hold of (-1 nobody), how far they have struggled loose, and when the leviathan is next heard.
    int m_giantHeld = -1;
    float m_giantStruggle = 0.0f;
    bool m_giantJumpWasDown = false;
    float m_giantMoanAt = 20.0f;
    static constexpr uint8_t kGiantHolder = 0xFE; // (held, by the giant: PinPlayer)
    void UpdateGiantHold(float dt);
    bool InSiteShuttle(const glm::vec3& at) const; // (in the shuttle's cabin on its pad: beyond a giant)
    void DrawGiantMind(); // (the creature brain window's: the giant)
    void ReleaseGiantHold(const char* why);
    GiantWorld GiantWorldHere();
    bool SpawnGiant(GiantKind kind, uint32_t seed, const glm::vec3& at, float yaw);
    void ClearGiant();
    void UpdateGiant(float dt);
    void ShareGiant(const std::string& name, const glm::vec3& at, float gain, float pitch);
    void PlayGiant(const std::string& name, const glm::vec3& at, float gain, float pitch);
    void FillGiantState(GiantSnapshot& out) const;
    void ApplyGiantState(const GiantSnapshot& state);
    // At a site, what lives there (SiteFauna), there from the start -- in its lair, asleep or about, or passing through -- once the
    // walkable surface they need is ready: nothing arrives and nothing comes back. The host's.
    void PlaceSiteFauna();
    bool m_faunaPending = false;
    int m_faunaNext = 0; // which of them is placed next, one a tick; and what mind they are all of, the first one's
    Temperament m_faunaTemperament = Temperament::Count;
    std::vector<std::future<void>> m_skinsAhead; // what lives here, its skins made while the walkable surface is (Creature::MakeSkinAhead)
    // Somewhere far from `awayFrom`, or, when `exactly` is given, on the walkable surface nearest it.
    // (`temperament`: its own, from its seed, unless one is given -- a pack is all of one.)
    // A creature told of the world it is in: the water at the site, and which bodies are doors.
    void HookCreature(Creature& creature);
    bool SpawnCreature(uint32_t seed, const glm::vec3& awayFrom, const glm::vec3* exactly = nullptr, Temperament temperament = Temperament::Count,
                       float toughness = 1.0f);
    void ClearCreatures();
    void UpdateCreatures(float dt);
    // When each player was last struck by a creature: nobody is struck again straight after, so a blow is something
    // to get away from and not the first of four in three seconds.
    std::map<int, float> m_struckAt;
    // Each creature's blows lately (when the run began, and how many): two close together and it pulls back a while.
    std::map<uint8_t, std::pair<float, int>> m_blowsBy;
    // The director: pacing, over the creatures' heads. It knows where everybody is, and never tells a
    // creature -- only nudges one about where to look when nothing has happened for a while, and asks
    // the ones close to the players to give them room when the pressure has gone on long enough.
    void UpdateDirector(float dt, const std::vector<SensedPlayer>& players);
    // The dead, left where they fell when their player came back. Every machine leaves its own copy of
    // the body it was drawing, so nothing about them is sent. The oldest go when there are too many.
    // A body left where somebody died: the pieces it is drawn as, and what has been done to it since. Eaten,
    // it is bitten where the mouth is: raw bite marks left in it there, that piece darkened a little, and the
    // rest as it was. Nothing of it goes; what is used up is what there was to eat. Carried off, it moves with the jaws it is in. Each machine makes
    // its own when it sees the death, and eats it away from what it sees the creatures doing; the host says
    // who is carrying it off, by where it lies.
    struct Corpse
    {
        uint8_t player = 0;
        glm::vec3 at{0.0f};
        std::vector<Entity> parts;
        int id = 0;
        float meat = 1.0f;           // what is left of it all, 0 to 1
        std::vector<float> flesh;    // and of each piece
        int carriedBy = -1;
        float carryYaw = 0.0f;
        // Each piece as it was left: where it lies from the middle, which way, and how it looked.
        std::vector<glm::vec3> offsets;
        std::vector<glm::quat> turns;
        std::vector<Material> looks;
        std::vector<glm::vec3> sizes;
        // Bite marks, each where it was left on the body.
        std::vector<Entity> marks;
        std::vector<glm::vec3> markOffsets;
        std::vector<glm::quat> markTurns;
        std::vector<size_t> markPart; // which piece each is on
        float sinceMark = 0.0f;
        // Pieces torn off: only the far ends of it -- hands, feet, the ends of limbs -- and only a few.
        std::vector<bool> gone;
        int torn = 0;
    };
    std::vector<Corpse> m_corpses;
    int m_nextCorpseId = 1;
    // Each site made counts one on (ChangeFacility); each player's fall, the site it was on. A body that fell on a site since left
    // leaves nothing when its player is brought back: the site's bodies were cleared with it, and its corpse was left on the new one
    // -- where it lay on the old -- the helmet showing through the new site's floor (you, 2026-12-01).
    int m_siteEpoch = 0;
    std::map<uint8_t, int> m_fellInSite;
    // Bite wounds, a few ragged variations of a torn crater, made on first use.
    std::vector<MeshHandle> m_biteMeshes;
    // A bite mark on a body, on the face of `part` that looks most upward, towards `near`.
    void MarkBite(Corpse& corpse, size_t part, const glm::vec3& near);
    // A piece of it torn away where the mouth was, the stump left a wound; on every machine alike.
    void TearPart(Corpse& corpse, size_t part, const glm::vec3& near);
    // On the host: what a bite did, for everybody else to do the same.
    void SendBite(const Corpse& corpse, size_t part, const glm::vec3& at, bool torn);
    void LeaveCorpse(const PlayerBody& body, uint8_t player);
    void ClearCorpses();
    // Carried bodies following the jaws they are in, and bodies eaten where creatures are eating them. Every
    // machine, from what the creatures are seen doing.
    void UpdateCorpses(float dt);
    // What the creatures did to the bodies this tick, on the host: taking one up, putting one down.
    void HandleCorpseIntents(Creature& creature, const CreatureIntent& intent, float dt);
    Corpse* CorpseNear(const glm::vec3& at, float within);
    // Moves a body, every piece of it, so that its middle is at `to` and it has turned by `turn` since it lay.
    void PlaceCorpse(Corpse& corpse, const glm::vec3& to, float turn);
    float m_fearShown = 0.0f;       // how afraid the picture looks, eased
    // Being held: the creature doing it, when this machine knows; how long; the red flash at the
    // moment it took hold; the jolt of each struggle; and whether jump was down last frame.
    Creature* CreatureHoldingMe();
    void UpdateGrabbedView(float dt);
    bool m_wasHeld = false;
    float m_heldFor = 0.0f;
    float m_grabFlash = 0.0f;
    float m_struggleKick = 0.0f;
    float m_struggleSide = 1.0f;
    bool m_struggleJumpWasDown = false;
    float m_menace = 0.0f;          // how hard the players have been pressed lately, 0 to 1
    // What the brood has learnt this match about which tactics work against these players.
    TacticLearner m_learned;
    float m_torchAhead = -1.0f; // how far ahead the torch is aimed in at, eased
    // How light it is under the open sky, 0 (night) to 1 (full day), from the sky as it was last drawn: for how lit somebody outdoors
    // is (LightAt) and how far a creature sees them.
    float m_openDaylight = 1.0f;
    // Whether somebody standing here is under the open sky, and how much daylight that is (0 under a roof or at night).
    float OpenDaylightAt(const glm::vec3& feet) const;
    // Credit or blame for whatever the creature was doing when it happened.
    void LearnFrom(const Creature& creature, float reward, const char* what);
    float m_lastContact = 0.0f;     // on the creature clock
    float m_directorHintAt = 40.0f;
    // Where each player has been, a point every couple of metres with when (by the creatures' clock): their scent, for the
    // director to put a creature onto (PickUpScent).
    std::unordered_map<int, std::deque<std::pair<glm::vec3, float>>> m_scentTrails;
    float m_directorAskAt = 0.0f;
    void UpdateCreatureVisuals(float dt);
    void MakeNoise(NoiseKind kind, const glm::vec3& at, float reach, int player);
    // After the authority has worked out what a round hit: the creature hears the shot and the
    // impact, and takes the damage if it was what was hit -- in which case the result stops being a
    // surface, so no bullet hole is left on it. True when it struck a creature.
    bool OnShotResolved(ShotResult& result, const glm::vec3& origin, int shooter);
    float LightAt(const glm::vec3& feet, bool torchOn) const;
    // How far along a ray (from, unit way) the nearest other player stands, within `within` metres (within when none is): what a
    // torch beam meets first among the crew, who are not in the physics a ray is cast through.
    float NearestAvatarAlong(const glm::vec3& from, const glm::vec3& way, float within) const;
    Creature* CreatureForBody(BodyHandle body);
    Creature* CreatureById(uint8_t id);

    // Creatures with hold of players: who has whom, and how hard each is struggling.
    struct Grip
    {
        uint8_t creature = 0;
        float struggle = 0.0f;
        bool jumpWasDown = false;
        float struggleHeardAt = -10.0f;
        float nextBiteAt = 0.0f; // when it next bites them, held
    };
    std::map<uint8_t, Grip> m_grips;
    // Until when each player cannot be grabbed again, having just got free of something.
    std::map<uint8_t, float> m_grabImmunity;
    // What the player pressed this tick, for struggling in a grip.
    PlayerInput m_lastInput;
    // Blows each locked door has taken from a creature breaking it down.
    std::map<int, int> m_doorBlows;
    // Each creature, where it last moved from and since when: for noticing one that has stood still too long.
    struct Stillness
    {
        glm::vec3 at{0.0f};
        float since = 0.0f;
        bool reported = false;
    };
    std::map<uint16_t, Stillness> m_stillness;
    // Creatures calling to each other: made this tick, heard by the others the next.
    struct Call
    {
        glm::vec3 at{0.0f};
        uint8_t by = 0;
    };
    std::vector<Call> m_calls;
    std::vector<Call> m_callsHeard;
    // Rebuilding the walkable surface on a worker thread after the level has changed shape, and putting
    // it in place once it is ready.
    void RequestNavRebuild();
    void FinishNavRebuild();
    std::future<void> m_navRebuild;
    std::unique_ptr<NavMesh> m_navSpare;
    bool m_navRebuilding = false;
    // spawn_creature asked for while the ground was still being mapped: run again once it is (you, 2026-11-16: "no walkable
    // ground" just after loading a test site).
    std::vector<std::string> m_spawnsWaiting;
    // Asked for again while one was already being built: the level changed after that one looked at it.
    bool m_navRebuildAgain = false;
    // Where a creature holds somebody it has hold of, and which way they face.
    glm::vec3 GripPoint(const Creature& creature, float& yaw) const;
    // Pins (or lets go, `by` kNotHeld) a player where a creature has them, whoever's machine they are on.
    void PinPlayer(uint8_t player, uint8_t by, const glm::vec3& feet, float yaw);
    void TryGrab(Creature& creature, int target, const std::vector<SensedPlayer>& players);
    void ReleaseGrip(uint8_t player, const char* why);
    // A player who has gone: whatever the world was holding for them is let go of.
    void ForgetPlayer(uint8_t player);
    // Whether a creature has hold of this machine's player: no shooting, no reloading, no using anything while something has you.
    bool HeldLocally() const;
    void UpdateGrips(float dt);
    void OpenDoorForCreature(int door);
    void BashDoor(int door, const Creature& creature);
    void DrawBrainInspector();
    // The developer's windows over everything else, whatever else is open.
    void KeepDebugOnTop();
#if PRED_DEV_TOOLS
    // The F3 menu (PredationGameTools.cpp): one window of tabs, kept in the picture and sized with it.
    void DrawToolsWindow();
    void FitToolWindows();
    void DrawLightTools();
    void DrawPictureTools();
    void DrawWorldTools();
    void DrawCheatTools();
    void DrawCreatureTools();
    void DrawShowTools();
    void DrawSpeedTools();
    void DrawEverySetting();
    glm::vec2 m_toolsView{0.0f}; // how big the picture was when they were last fitted to it
    std::map<std::string, glm::vec4> m_toolsHomes; // where each window was put: its middle and its size, as parts of the picture
    int m_toolsPage = 0;
    std::string m_toolsAsked; // a page asked for from the console, by its name
    float m_toolsHour = 12.0f;
    float m_toolsWeather = 0.7f;
    int m_toolsBiome = 0;
    int m_toolsGround = 0;
    int m_toolsWater = 0;
    int m_toolsItem = 1;
    int m_toolsSize = 0;
    int m_toolsBody = 0;
    int m_toolsTemper = 0;
    int m_toolsMood = 0;
    int m_toolsPack = 1;
    char m_toolsFind[64] = {};
    bool m_toolsOnlyChanged = false;
#endif
    void DrawCreatureOverlays(DebugDraw& draw);
    void RegisterCreatureCommands();
    void RegisterDroneCommands();
    void RegisterMissionCommands();
    // perf_report: the frame's timings, draw calls and GPU time added up over some frames, then logged.
    void UpdatePerfReport();
    void SyncDynamicProps();
    void SpawnProp(bool sphere, float impulse);
    void ClearProps();

    void SampleLook(float dt);
    PlayerInput BuildPlayerInput();
    void TryInteract();
    // Every weapon's reload times from its model's reload clips, so an animation made in the editor
    // takes as long in the game as it does in the editor. At start, and after the editor saves.
    void ApplyWeaponClipTimings();
    // Opens or closes the model editor and hands the view and the mouse over to it.
    // The editor's own scene. Nothing of the game is in it: a model is looked at against an empty
    // floor rather than against whatever happens to be at the spawn point.
    Scene m_editorScene;
    // A body to hold what is being built. The only question that matters about a grip is where the
    // hand ends up, and that cannot be answered without someone to hold it.
    PlayerBody m_editorBody;
    PlayerState m_editorState;
    PlayerView m_editorView;
    float m_editorClock = 0.0f;
    bool m_editorBodyBuilt = false;
    int m_editorStance = 0;
    bool m_editorWalking = false;
    // What the preview is doing with the weapon. Driven from buttons, because there is no simulation
    // behind it: the point is to watch one movement at a time and as often as you like.
    float m_editorAim = 0.0f;
    float m_editorDraw = 1.0f;
    float m_editorKick = 0.0f;
    // Putting it away, so an unequip clip can be watched. Runs 1 to 0 and then holds.
    float m_editorHolster = 1.0f;
    bool m_editorHolstering = false;
    float m_editorReload = -1.0f; // negative when not reloading, matching WeaponPose
    bool m_editorReloadEmpty = false;
    // The first-person preview plays whatever clip the timeline has open, at the playhead, so a key
    // can be judged from the eyes it will be seen through while it is being set.
    bool m_benchFollowTimeline = true;
    // A clip being watched on demand, and where in it. Empty means the built-in movements play,
    // which is what happens in the game.
    std::string m_editorClip;
    float m_editorClipTime = 0.0f;
    bool m_editorClipPlaying = true;
    WeaponDefinition m_editorPreviewWeapon;
    void UpdateEditorBody(float frameDeltaSeconds);
    // The weapon bench: point a weapon at a model, play what it does, and see where the hands land
    // against the sockets. Open beside the editor, because placing a grip means looking at where
    // the hand ends up and there is no other way to find out.
    void DrawWeaponBench();
    // Points a weapon at the model open in the editor, for the rest of this run. One function so
    // the button and the console command do exactly the same thing, and so the thing the button
    // does can be run without a button.
    void AssignModelToWeapon(WeaponId weapon);
    bool m_benchSockets = true;
    int m_benchWeapon = 0;
    // Placing something that is not a weapon in the hand: which one, and whether it is held.
    // Which item the bench is holding, or -1 for the model being edited. One choice, because one
    // pair of hands holds one thing.
    int m_benchItem = -1;
    bool m_benchItemHeld = false;
    // Its use, shaped on the bench: playing (seconds in, or negative when not), which half of it, and
    // where the scrubber stands when it is not playing.
    float m_benchUseTime = -1.0f;
    bool m_benchUseSecond = false;
    float m_benchUseScrub = 0.0f;

    // A first-person window onto the editor's own body.
    //
    // Everything else in the editor looks at the model from outside, and outside is not where the
    // player is: a grip that reads perfectly in the viewport can put the receiver across half the
    // screen from behind the eye, and there was no way to find that out without leaving the editor,
    // starting a game and picking the thing up. The body is already here and already holding it, so
    // this is its own eye rendered into a panel.
    void RenderEditorFirstPerson();
    void DrawEditorFirstPerson();
    void DestroyEditorFirstPerson();
    bool m_editorFirstPerson = true;
    // Crosshairs over the panel, for lining a sight up on the view axis by something other than eye.
    bool m_editorEyeReticle = true;
    bgfx::FrameBufferHandle m_editorEyeBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_editorEyeTexture = BGFX_INVALID_HANDLE;
    // The panel is the shape of the game window, so a hold lined up in it is lined up in the game.
    uint16_t m_editorEyeHeightPixels = 360;
    // Equips whatever weapon the selected inventory slot carries, or nothing if it carries none.
    void SyncEquippedWeapon();
    // Applies the rounds fired this tick. Only the authority may call this; it is the one place a
    // shot turns into an effect on the world.
    void ResolveShots();
    // Fades the drawn tracers. Presentation only.
    void AgeTracers(float dt);
    const WeaponDefinition* EquippedWeapon() const;
    // What somebody is holding, as this machine knows it: our own weapon, or the one the host was
    // told a remote player has out. Null for an empty hand or somebody we cannot find.
    const WeaponDefinition* WeaponHeldBy(uint8_t player) const;
    // A sound by the name of its folder in Assets/Audio; silence for one that is not there.
    const SoundVariants& Sounds(const std::string& name) const;
    const SoundVariants& GunshotFor(const WeaponDefinition* weapon) const;
    // Where a round starts: just in front of the eye, so what is under the crosshair is what is hit.
    // Not where the barrel is drawn -- see DrawnMuzzle.
    glm::vec3 MuzzlePosition() const;
    // Where the barrel is drawn, which is where a tracer and anybody else's view of the shot start.
    glm::vec3 DrawnMuzzle() const;
    glm::vec2 AimAngles() const;
    void ApplyRecoilToView();
    glm::vec3 AimDirection() const;
    void DropSelected();
    // Puts one thing on the floor. A client asks the host and waits; the host does it and tells
    // everyone. `rounds` and `reserve` are negative for anything with no state of its own.
    void DropIntoWorld(ItemId item, int count, int rounds, int reserve, const glm::vec3& origin,
                       const glm::vec3& velocity);
    // Everything in the bag, scattered where the player fell.
    void DropEverything();
    // Refills the spare rounds for the equipped weapon from a crate in the world.
    void TakeAmmunition(int crateIndex);
    // Whether there is any point asking for more: false when the weapon is already carrying full spares.
    bool CanTakeAmmunition() const;
    // Puts the rounds in, once whoever decides has decided.
    void GiveAmmunition(int crateIndex);
    void EnterHidingSpot(int index);
    void LeaveHidingSpot();
    // Health and stamina, bottom left. Bars rather than numbers: both are things to glance at.
    // Takes no ImGui types, so this header does not have to know that ImGui exists.
    // (On the inside of the visor: PredationGameSuitHud.cpp.)
    void DrawCondition();
    void DrawBelt();
    float BeltTop() const;
    void DrawRounds(const WeaponDefinition& weapon);
    glm::vec2 VisorDrift() const;
    struct HudGauge
    {
        float there = 0.0f; // how much of it shows, coming and going
        float value = 1.0f; // as drawn, on its way to what it is
        float was = 1.0f;   // what it was a moment ago, running down after it
    };
    std::array<HudGauge, 6> m_hudGauges{};
    glm::vec2 m_visorShift{0.0f}; // the helmet's, behind the head (halves of the picture, across and up)
    glm::vec2 m_visorLooked{0.0f}; // the way the head was looking, the picture before
    void DrawHud();
    // Who else is in the game, down the side: name, connection and whether they are still up.
    void DrawPlayerList();
    void DrawInventoryPanel();
    // Every step of the mission known so far, beside the belt in the Tab screen (FIX 744): its right edge, top and height.
    void DrawMissionNotes(float right, float top, float high);
    // Dragging one slot of the bag onto another, with a weapon in the hands keeping its magazine.
    void MoveInventorySlot(int from, int to);
    // Draws the item as it actually looks, from the offscreen atlas. Falls back to nothing rather
    // than a stand-in shape: an icon that disagrees with the object is worse than no icon.
    void DrawItemIcon(ItemId item, float boxSize) const;
    // An item's icon drawn into a draw list where it is wanted, square, so faded (the inventory's dragged thing among others).
    // What a thing is, for the inventory's and the loadout's eye: its kind's name and the colour it is marked in.
    struct ItemKindLook
    {
        const char* name;
        uint32_t colour; // (ImU32)
    };
    ItemKindLook KindLookOf(ItemId id) const;
    void DrawItemIconAt(ImDrawList* list, ItemId item, glm::vec2 min, float size, float alpha) const;
    // The inventory's drag (FIX 740): the slot pressed on, where, and whether it has become a drag.
    int m_invPressed = -1;
    glm::vec2 m_invPressAt{0.0f};
    bool m_invDragging = false;
    void UpdateMouseCapture();
    // Logs any level geometry that intersects other level geometry. Overlapping static solids read
    // as modelling errors from inside and can shove the player, so the build reports its own.
    void ReportMapOverlaps(float minPenetration);
    // Best-effort name for a physics body, by finding the nearest scene entity. Bodies are not
    // named, and several can belong to one entity, so this is a diagnostic aid rather than a lookup.
    std::string DescribeBody(BodyHandle body) const;
    void ReloadPlayerConfig();
    void DrawPlayerPanel();

    // --- The front end -------------------------------------------------------------------------
    // Where the player is: at the menu, or in the world. The world is built and simulating either
    // way, so the menu has something to sit in front of and starting a game is instant.
    enum class Screen : uint8_t
    {
        Title,
        Playing,
        // The model editor, which is a separate place rather than something switched on in the middle
        // of a game. It has its own scene, so the level is not standing behind whatever is being
        // built, and nothing in the world simulates while it is open.
        Editor
    };
    // The in-game pause menu: an overlay on the world rather than a place, so leaving it puts the
    // player back exactly where they were. In a session nothing stops simulating, because a shared
    // world cannot be paused by one person in it.
    // The settings panel, drawn inside the menu and inside the pause screen alike.

    // Joining: a code from a friend, or a game on this network from its list, rather than a page of
    // questions about ports and addresses.
    void DrawTitleBrowse();
    // The campaign pages and the lobby (PredationGameTitle.cpp).
    void DrawTitleNewCampaign();
    void DrawTitleLoadCampaign();
    void DrawHostingChoice();
    // The chosen campaign begun at once, on your own (it is opened to others from the pause menu: OpenToMultiplayer).
    void PlayChosenCampaign();
    // A game being played on your own opened to others, there and then: hosting it, already started, its invite shown.
    void OpenToMultiplayer();
    void ContinueCampaign();
    void ReadCampaignSlots();
    // Where a campaign's ship is, in words: "In orbit of KEPLER-217 IV".
    std::string WhereIs(uint64_t universeSeed, uint64_t system, int body, bool underway, bool landed = false);
    // What this machine's game is called in everybody else's list. Falls back to the player's own
    // name, because an unnamed row still needs the one thing that tells it apart: whose it is.
    std::string LobbyName() const;
    // Finding games on your own network: a beacon, which costs nothing. Anywhere else a game is
    // joined by its code.
    void StartBrowsing();
    void StopBrowsing();
    void UpdateDiscovery(float frameDeltaSeconds);
    // Hosting. One button, and every way in at once: the network beacon, a code from the lobby
    // server, and the router asked to let people straight in. Goes to the lobby, where the host
    // waits for everybody and then starts the game.
    void StartHosting();
    bool LobbyServerConfigured() const;
    // Joining. By address, by code, or whichever of those was typed into the box; each says why if
    // it did not work.
    bool JoinAddress(const std::string& address, int port);
    bool JoinCode(uint32_t code);
    bool JoinTyped(const std::string& text);
    // A join by code, while it is still finding its way to the host: the lobby server introduces
    // this machine, and then the two punch through to each other before the game connects.
    void UpdateJoining(float frameDeltaSeconds);
    // Everybody together before the game: the code, who is here, and the host's Start button.
    void DrawLobby();
    // The game's rules, set by the host in the lobby: drawn there (to change, for the host; to read, for everybody
    // else), sent to whoever joins and to everybody when one changes, and taken on by a client when told.
    void DrawLobbyRules();
    void SendRules(int player = -1);
    void ApplyRules(const WorldEventMessage& event);
    void DrawLobbyPlayers();
    // The code and the other ways in, for the lobby and the pause menu.
    void DrawInvite();
    // Leaving the lobby for the game, for the host and everybody with it.
    void StartTheGame();
    void DrawSettings();
    void DrawKeyBindings();
    void UpdateRebinding();
    std::vector<std::string> ChangedActions() const;
    void DrawPauseMenu();
    // Where the weapon sits relative to the eye, for comparing the editor with the game.
    void ReportHold();
    // How far through a reload the local player is, 0 to 1. One place, because the pose and the wire
    // each had their own and only one of them was a fraction.
    float ReloadProgress() const;
    void DrawTitleScreen();
    void EnterWorld();
    // Takes the game to one of the places in the world: everybody in it, when it is a game with others.
    enum class MapChoice : uint8_t
    {
        TestMap,
        Lab,
        Facility,
        Ship // where everybody is between deployments
    };
    void GoToMap(MapChoice map);
    // Rebuilds the generated facility from a new seed, and everything in the world that can be used up
    // with it: its doors, lockers and items belong to it. The host tells everybody.
    void ChangeFacility(uint16_t seed);
    void EnterEditor(const std::string& modelName);
    // A file dragged onto the window. A model opens the editor on itself; anything else says so
    // rather than being quietly ignored, because a file that vanishes when you drop it is worse
    // than one that is refused.
    void OnFileDropped(const std::string& path);
    void ReturnToTitle();
    // Slowly circles the camera around the spawn area behind the menu.
    void UpdateTitleCamera(float frameDeltaSeconds);
    // Puts the level back to how it started, so a new game is a new game.
    void ResetWorld();

    // --- World replication ----------------------------------------------------------------------
    //
    // The host owns the world. A client asks for a door and applies what it is told; it never
    // decides. Offline the local player is the host, which is what keeps single player and hosting
    // on exactly one code path.
    bool IsAuthority() const { return m_sessionMode != SessionMode::Client; }
    uint8_t LocalPlayerId() const;

    // Carrying out an interaction, whoever asked for it. Returns false when it could not be done,
    // which for a request from a client is an answer in itself.
    bool PerformInteraction(InteractionKind kind, int index, uint8_t player);
    // Requests from clients, checked against the world before anything happens.
    void ServeClientRequests();
    // Changes the host has made, applied to this machine's copy of the world.
    void ApplyWorldEvent(const WorldEventMessage& event);
    // The drawn stand-in for another player, or null if they have none here yet. Declared after
    // RemoteAvatar in the class, so the definition is in the source file.
    struct RemoteAvatar;
    RemoteAvatar* AvatarFor(uint8_t id);
    void SendDynamicBodies();
    void ApplyDynamicBodies(const WorldStateMessage& state);
    // Everything a player who has just joined needs in order to see the world as it now is.
    void SendWorldToPlayer(uint8_t player);
    // Where somebody arriving now belongs: in their place aboard, in the shuttle at the site, or at the spawn.
    glm::vec3 ArrivalFor(uint8_t player) const;
    // The host tells everybody (or one newcomer) the map, the site the ship is over and whether the shuttle is ready:
    // sent whenever any of it changes, so nobody is left in a different place from everybody else.
    void SendShipState(int player = -1);
    uint64_t m_shipStateSent = ~0ull;
    // The journey to a site: the ship leaves (ship_depart), everybody has the run of it for the length of the burn --
    // the dust going past the windows, the planet coming up ahead -- and it arrives (ship_arrive). Seconds left of it (0
    // when not under way) and how long it is, the host's clock, followed everywhere.
    float m_shipTravel = 0.0f;
    float m_shipTravelTotal = 0.0f;
    void UpdateShipTravel(float dt);

    // Where a player is, for checking they are close enough to what they are asking for.
    glm::vec3 PlayerPosition(uint8_t player) const;
    // The same question asked honestly: false when there is nobody here by that number, rather than
    // quietly answering with our own position.
    bool PlayerPositionIfKnown(uint8_t player, glm::vec3& out) const;
    // Everyone, where they are this instant.
    // Where a player's weapon is being drawn here, for the line a round leaves along.
    glm::vec3 MuzzleOf(uint8_t player, const glm::vec3& eye, const glm::vec3& direction) const;
    std::vector<NetHost::PlayerPose> PosesNow() const;

    // --- Damage ---------------------------------------------------------------------------------
    // Runs the rounds fired this tick against the world and against the other players. Host only:
    // this is the one place a shot turns into damage.
    // `poses` is who was where at the moment the shot was aimed, which for a client is a rewound
    // moment and for the host is now.
    void ResolvePlayerHits(const FireEvent& shot, uint8_t shooter, ShotResult& worldHit,
                           const std::vector<NetHost::PlayerPose>& poses);
    // `killer` is a player id, or kNoKiller when it was not a player. `cause` is for the log.
    static constexpr uint8_t kNoKiller = 0xFF;
    void ApplyPlayerDamage(uint8_t player, float amount, uint8_t killer, const glm::vec3& direction,
                           const char* cause = "gunfire");
    void KillPlayer(uint8_t player, const glm::vec3& direction);
    // Death is a pause. The authority runs the clock and says when somebody comes back.
    // The host left: the game is over for everybody else.
    void UpdateHostLost();
    void UpdateRespawns(float dt);
    // Dead, you watch a teammate through their own eyes. Never a free camera: that would show you
    // where the creature is, which is the one thing being dead must not tell you.
    void UpdateSpectating();

    // --- The support drone (PredationGameDrone.cpp) --------------------------------------------
    // Dead, a player drives a support drone about the level. In the facility that death is for the
    // rest of the deployment; in the testing area it lasts only until they come back.
    bool DeathIsPermanent() const;
    float RespawnSecondsForDeath() const;
    void UpdateDrone(const PlayerInput& input, float dt);
    void UpdateDroneVisuals(float dt);
    // The host's: creatures swiping drones out of their way, and drones heard moving.
    void UpdateDroneThreats(float dt);
    // Everybody down for good: the deployment is over.
    void UpdateWipe(float dt);
    // The interact key, whatever it means at the moment: use something, come back, or watch somebody else.
    void PressInteract();
    void RemoveAllDrones();
    DroneState LocalDroneState() const;
    // Whose drone a body is, or -1.
    int DroneOwnerOf(BodyHandle body) const;
    // Where a player's drone is looking from, when they are driving one.
    bool DroneOf(uint8_t player, glm::vec3& eye) const;
    // The authority's: a drone struck, wherever its owner is.
    void HitDrone(uint8_t owner, const glm::vec3& impulse, float damage);
    void OnDroneHitEvent(const WorldEventMessage& event);
    bool DroneLamp(PunctualLight& light) const;
    void DroneLampFor(const SupportDrone& drone, PunctualLight& light) const;
    void DrawDroneHud();

    // --- The mission (PredationGameMission.cpp) --------------------------------------------------
    //
    // Planned from the site, run by the host, shown everywhere: see Game/Mission/Mission.h.
    void ResetMission();
    // The site's lifts (PredationGameLifts.cpp): built with the site; a button pressed (on the host); what the host said of one; how
    // they all stand, told to somebody joining; each tick, run, and whoever is in a car carried in it.
    void BuildLifts();
    // A creature riding a lift (Creature::LiftRide): the lift called to its stop, it put in the car when the doors are open there,
    // sent to its stop, carried with the car, and let off there -- or given up on (no power, too long).
    void RideLift(Creature& creature, float dt);
    bool LiftPowered(size_t lift) const;
    bool PerformLiftInteraction(int payload, uint8_t player);
    void ApplyLiftEvent(const WorldEventMessage& event);
    void SendLiftsTo(uint8_t player);
    void UpdateLifts(float dt);
    void TakeLiftRiders(size_t lift);
    void CarryLiftRiders(size_t lift, float rise, bool release);
    void EndLiftRides();
    // The mission's steps laid over this mission, from its template (the download mission's, so far): Objectives.
    void LayObjectives();
    void UpdateMission(float dt);
    // The terminal, a breaker panel or the launch console, used by `player`. The host's to decide.
    bool PerformMissionInteraction(InteractionKind kind, int index, uint8_t player);
    // A mission thing worked by hand (MissionRules::Worked): heard, and false when nothing came of it. `opened`: the sound of its door or lid.
    bool SoundWorked(MissionRules::Worked worked, const glm::vec3& at, uint8_t player, const char* opened);
    // Up close to a mission device: the camera brought to it and the pointer freed (EnterDevice), and back (LeaveDevice);
    // every frame, what is under the pointer lit and a click on it worked (UpdateDevice); and the camera eased between the
    // eye and the device (DeviceCamera).
    void EnterDevice(MissionProps::Device device);
    void LeaveDevice();
    void UpdateDevice(float dt);
    void DeviceCamera(glm::mat4& view, glm::vec3& eye) const;
    bool DeviceOpen() const { return m_device != MissionProps::Device::None; }
    // One at a time at a device worked up close (FIX 759): the host keeps who is at each and tells everybody. (The ship's terminal and
    // a note are only looked at: anybody.)
    static bool SharedDevice(MissionProps::Device device);
    void HoldDevice(int device, uint8_t player, bool hold);
    void SendDeviceHolder(int device, int player);
    void ApplyDeviceHeld(int device, uint8_t player);
    // A control worked by hand: asked of the host, or done here as the host -- a station's switch with no power only clicks.
    void WorkControl(InteractionKind kind, int payload);
    // Where the camera stands to work a device up close, and what it looks at: a site's (MissionProps) or the ship's terminal.
    bool DeviceView(MissionProps::Device device, glm::vec3& eye, glm::vec3& target) const;

    // The host telling everybody how the mission stands; and a machine being told.
    void BroadcastMission(bool quiet = false, int player = -1);
    void ApplyMissionEvent(const WorldEventMessage& event);
    // Where the mission's breaker is (the middle of the panel) and which way it faces: on its building's wall. False when there is
    // none.
    bool MissionBreakerAt(glm::vec3& at, float& yaw) const;
    // How things stand onto the terminal, the panels, the console and the lamps of the terminal's building.
    void ShowMission();
    // The shuttle has gone, here: the drive goes with the Company or is lost, and the result is shown.
    void OnMissionOver();
    void DrawMissionHud();
    // What the briefing's Deploy does: the site planned from `site`, and the ship on its way there (or, not aboard,
    // everybody straight down to it).
    void DeployTo(uint16_t site);
    // --- Things carried for finding the way (PredationGameDevices.cpp) ---------------------------------------------
    // Where what is to be done next is, for somebody standing at `here`: the terminal (or its breaker, found dead),
    // the shuttle with the drive, the shuttle or the console aboard. False when there is nothing.
    // Where the objective tracker points from `here`: only to what the crew has seen (FIX 742; PredationGameDiscovery.cpp) -- before,
    // the building it is in by the name on its sign (`label`), with a map -- and the raw answer, whatever has been seen.
    bool ObjectiveTargetFrom(const glm::vec3& here, glm::vec3& at, std::string* label = nullptr) const;
    bool ObjectiveTargetRaw(const glm::vec3& here, glm::vec3& at) const;
    // Every place the mission still wants that the crew knows of (the tracker's upgrade: FIX 766).
    std::vector<glm::vec3> ObjectivePlaces() const;
    // What has been seen of the mission's things (MissionState::seen): where each is (false: not part of this mission), which building
    // a point is in, and the host's watch over everybody's eyes.
    bool ThingAt(int bit, glm::vec3& at) const;
    int BuildingOf(const glm::vec3& at) const;
    void UpdateSeen(float dt);
    float m_discoveryIn = 0.0f;
    // Each device's screen, painted for somebody standing at `here` facing `yaw`: the map (the walls around them, north
    // up) and the tracker (the way to the objective, lit up by its beep as `flash` fades from 1).
    void DrawMapScreen(ImageData& out, const glm::vec3& here, float yaw) const;
    void DrawTrackerScreen(ImageData& out, const glm::vec3& here, float yaw, float flash, bool wide) const;
    // The direction finder (Phase 6, signals tracked down): a dial, its needle towards the signal -- swinging wide far off, steadier the
    // nearer -- and its strength in a bar. How strong a signal is where somebody stands (0: none to hear), and which way it seems.
    void DrawFinderScreen(ImageData& out, const glm::vec3& here, float yaw, float flash) const;
    // The motion tracker's (Phase 8): a fan ahead, and what moves in it out to its reach, lit at each pulse and fading after.
    void DrawMotionScreen(ImageData& out, const glm::vec3& here, float yaw, float flash) const;
    float SignalStrength(const glm::vec3& here, float yaw, float& seems) const;
    void UpdateDevices(float dt);
    // The devices' screens as they look when nobody holds them: for their icons, and on a bench.
    void BuildDeviceFaces();
    // Arriving at the site (the intercom's first line), and the intercom's lines as the mission goes.
    void UpdateArrivalAndIntercom(float dt);
    // Queues what the intercom says for a moment (IntercomLines::Moments), after `delay` seconds.
    void Say(const std::string& moment, float delay = 0.0f);
    // The landing brief on the arrival card: what is wanted here, and whether there is a map.
    std::vector<std::string> LandingBrief() const;
    // F3's Mission window: the site, its mission as it stands, the campaign's contracts and leads, and a few shortcuts.
    void DrawMissionPanel();
    // What the place being gone to or stood on is: its name, its world, the hour there and its weather, in words.
    struct SiteStats
    {
        std::string site;
        std::string planet;
        std::string localTime;
        std::string temperature;
        std::string wind;
        std::string visibility;
    };
    SiteStats SiteStatsNow();
    // The screen on the front of each shuttle's console (the hangar's and the one on the pad): the site's stats, what is wanted
    // there, and whether there is a map -- in place of a card over the picture.
    void UpdateShuttleScreens(float dt);
    TextureHandle m_shuttleScreenTexture;
    Entity m_shuttleScreens[2];
    float m_shuttleScreenIn = 0.0f;

    // --- Sitting down, in the shuttle and aboard the ship (PredationGameSeats.cpp) ---
    static constexpr int kSeats = 4;
    static constexpr uint8_t kNoSeat = 0xFF;
    // And every other seat aboard the ship (ShipMap::Chairs: the helm's, the mess's, a desk's stool): numbered on from here.
    static constexpr int kChairs = 2 * kSeats;
    // Which seat each player is in (kNoSeat: standing): the host's, told everybody. 0 to 3 the shuttle's, the same four whichever
    // shuttle -- the hangar's or the site's -- since everybody is in the one there is where they are; kChairs on, the ship's.
    std::array<uint8_t, kMaxPlayers> m_seats{kNoSeat, kNoSeat, kNoSeat, kNoSeat};
    static_assert(kMaxPlayers == 4, "m_seats, and the four bytes it is sent in");
    // Where each sat down from, their feet: where they get up to again, out of one of the ship's seats.
    std::array<glm::vec3, kMaxPlayers> m_satFrom{};
    // This player's seat (-1: standing); looking round from it (against the seat), the eye easing down into it from where it
    // stood; the host's count down to setting out once everybody sits; and the seats' parts, offered to sit in (the hangar's
    // shuttle's, the site's).
    int m_mySeat = -1;
    float m_seatLookYaw = 0.0f;
    float m_seatLookPitch = 0.0f;
    float m_sitBlend = 1.0f;
    glm::vec3 m_sitFrom{0.0f};
    glm::quat m_sitFromTurn{1.0f, 0.0f, 0.0f, 0.0f};
    // Getting up: from the seat's eye (as last seen) to the standing one.
    float m_standBlend = 1.0f;
    glm::vec3 m_standFrom{0.0f};
    glm::quat m_standFromTurn{1.0f, 0.0f, 0.0f, 0.0f};
    float m_seatLaunchIn = -1.0f;
    // The bay being sealed and pumped down for the shuttle to set out (UpdateBayLaunch), and when the pumps were last heard.
    bool m_bayLaunching = false;
    float m_bayHissIn = 0.0f;
    Entity m_seatParts[2][kSeats];
    // The ship's seats offered, and as of which of its fittings (ShipMap::ChairsMade).
    std::vector<Entity> m_chairParts;
    int m_chairsMade = 0;
    VehicleProp& SeatShuttle();
    // A seat's eye, how it is turned (facing the shuttle's front), and where to stand up from it, as the shuttle is now.
    bool SeatPose(int seat, glm::vec3& eye, glm::quat& turn, glm::vec3& stand);
    // Where a seated body's hips go, how the seat is turned, and how high those hips are over the floor its feet are on.
    bool SeatHips(int seat, glm::vec3& hips, glm::quat& turn, float& high);
    void RegisterSeats(int shuttle);
    void RegisterChairs();
    // The seat a player is in (-1: standing), and who is in a seat (kNoSeat: nobody).
    int SeatOf(uint8_t player) const { return player < kMaxPlayers && m_seats[player] != kNoSeat ? m_seats[player] : -1; }
    uint8_t SitterIn(int seat) const;
    // In the shuttle's seats, that is -- not one of the ship's.
    bool Seated(uint8_t player) const { return SeatOf(player) >= 0 && SeatOf(player) < kSeats; }
    bool PerformSeatInteraction(int payload, uint8_t player);
    // The host: somebody into a seat (-1: up out of theirs); and everybody aboard into the free seats as the shuttle goes.
    void SeatPlayer(uint8_t player, int seat);
    void SeatAboard(uint8_t aboard);
    void BroadcastSeats(int player = -1);
    void ApplySeatsEvent(const WorldEventMessage& event);
    void ApplySeats(const std::array<uint8_t, kMaxPlayers>& seats);
    void UpdateSeats(float dt);
    // Everybody alive seated in the shuttle, with the ship over a site and the briefing seen: the shuttle sets out.
    bool ReadyToLaunch() const;
    // On every machine alike, from the seats everybody shares: while everybody is seated the bay's pressure doors shut and it is
    // pumped down, and the shuttle sets out once it is empty (you, 2026-12-07: no cutscene for it); anybody getting up, it fills
    // again.
    void UpdateBayLaunch(float dt);
    void SeatLook(const glm::vec2& delta, float sensitivity, float vertical);
    bool SeatedCamera(glm::mat4& view, glm::vec3& eye);
    // The shuttles' back doors (PredationGameShuttle.cpp), [0] the hangar's and [1] the site's: the ramp, the airlock's outer
    // door, and its inner door, worked by hand at three controls -- in the airlock, outside by the ramp, in the cabin -- and never
    // open together. Which way they are wanted is the host's, told everybody; each machine moves them there alike.
    struct ShuttleDoors
    {
        BodyHandle swinging; // the ramp's slab while it moves (at rest it is one of the shuttle's own solid parts)
        bool shut = false;   // wanted: the ramp up
        float at = 0.0f;     // how far along Shuttle::kDoorsClip they stand
        float was = -1.0f;   // and last frame (what is heard starting)
        Entity controls[Shuttle::kDoorControls];
    };
    std::array<ShuttleDoors, 2> m_shuttleDoors;
    std::array<Entity, 2> m_shuttleLockers{};
    VehicleProp& DoorShuttle(int shuttle) { return shuttle == 0 ? m_ship.Shuttle() : m_facility.Shuttle(); }
    void RegisterShuttleDoors(int shuttle);
    bool PerformShuttleDoorInteraction(int payload, uint8_t player);
    // The host: one wanted shut or open (atOnce: there already, as a cinematic leaves it), and everybody told.
    void SetShuttleDoors(int shuttle, bool shut, bool atOnce);
    void BroadcastShuttleDoors(int shuttle, int player = -1);
    void ApplyShuttleDoorsEvent(const WorldEventMessage& event);
    void UpdateShuttleDoors(float dt);
    // Its ramp up: it may fly.
    bool ShuttleShut(int shuttle) const { return m_shuttleDoors[static_cast<size_t>(shuttle)].shut && m_shuttleDoors[static_cast<size_t>(shuttle)].at >= Shuttle::kRampShut; }
    // A player's seat given up (leaving the game, or a newcomer given their number).
    void FreeSeatOf(uint8_t player);
    // Rain on the site shuttle's windscreen (drops streaked by the air in flight, running down it landed).
    void UpdateWindscreenRain(float dt);
    // The site shuttle's landing lights, on coming down to the pad and lifting off from it.
    void GatherShuttleLights(std::vector<PunctualLight>& lights, float dt);
    float m_landingLights = 0.0f;
    struct RainDrop
    {
        glm::vec2 at{0.0f};  // where on the glass, in its picture's pixels (up the glass is up the rows)
        float r = 1.0f;      // its radius, in those pixels
        float speed = 0.0f;  // how fast it is running down, pixels a second (0 beaded, still)
        float wander = 0.0f; // which way its run drifts, a little
    };
    // A sheet of rain laid over some of the windows' panes (PredationGameRain.cpp): its picture of drops, and the drops.
    struct RainGlass
    {
        Entity film;
        TextureHandle texture;
        glm::vec2 blow{0.0f, 1.0f}; // which way the air going past drives drops across it, in its picture
        float share = 1.0f;         // its share of what lands, by how much glass it is
        float spawn = 0.0f;
        std::vector<RainDrop> drops;
        std::vector<uint8_t> wet; // the wet trails runs leave on it, drying
        uint32_t seed = 12345u;
        ImageData picture; // as last painted, till it is handed to the card
    };
    static void StepRainGlass(RainGlass& glass, int which, float dt, float rain, float air);
    static void PaintRainGlass(RainGlass& glass, int which, float seconds, float air);
    std::array<RainGlass, 2> m_rainGlass; // the windscreen and its corners; the side windows
    // Its drops moved and its pictures painted on another thread, twenty times a second: the sheets are that thread's while it runs.
    std::future<void> m_rainWork;
    void FinishRainWork();
    bool m_rainOnGlass = false; // whether there was a drop on either when it last finished
    int m_rainSend = 2;         // which sheet's picture goes to the card next (2: both gone)
    bool BuildRainGlass(VehicleProp& shuttle);
    float m_rainClock = 0.0f;
    float m_rainDrawn = -1.0f;
    float m_rainAirflow = 0.0f;    // how hard the air going past drives them, 0 to 1
    glm::vec3 m_rainGlassAt{0.0f}; // where the windscreen was last frame
    void DrawSubtitle();
    // The deployment console.
    void LoadMissionData();
    void BuildDeployConsole();

    // --- The loadout locker (PredationGameLoadout.cpp) ------------------------------------------------------------------
    // In the gear room: everybody chooses their own kit on a screen of their own and draws it, handing back whatever they
    // had from it before. Nothing is shared, so it is done here and the host told what was taken, to keep count of.
    void BuildLoadoutLocker();
    void RegisterLoadoutCommands();

    // --- The world's console commands, from a client (developer builds) --------------------------------------------
    // On a client, sends the command to the host to be run where the world is, and says so: true when it did. On the
    // host, who a command is being run for -- themselves, or the client who sent it -- and where they are and look.
    bool ForwardToHost(const std::vector<std::string>& args);
    // Where something put down from `eye` towards `wanted` can go: short of anything solid on the way.
    glm::vec3 ClearDropPoint(const glm::vec3& eye, const glm::vec3& wanted) const;
    uint8_t CommandPlayer() const;
    glm::vec3 CommandPosition() const;
    glm::vec3 CommandForward() const;
    uint8_t m_commandFrom = 0xFF; // 0xFF: this machine's own player
    void OpenLoadout();
    void CloseLoadout();
    void DrawLoadoutPanel();
    void DrawKit(const Loadout& kit);
    // Where the nearest locker is that a kit can be drawn from.
    glm::vec3 LockerBy(const glm::vec3& from) const;
    // The armoury's things put down aboard taken back into it (FIX 756).
    void UpdateStowing(float dt);
    // Whether the briefing says to take it (MissionPlan::KitWanted, for the site ordered): the locker picks and marks it.
    bool KitWanted(ItemId item) const;
    // The briefing in a campaign (FIX 753; PredationGameBriefing.cpp): it comes in once the ship is over somewhere with work and plays
    // on the briefing room's screens when somebody starts it. Watching it is up to the crew: the shuttle does not wait for it, and
    // there is nothing to press to skip it (you, 2026-12-07).
    void UpdateCampaignBriefing();
    // Why something cannot be taken: hands full with something big, or no room on the belt.
    std::string NoRoomFor(ItemId item) const;
    // The belt as long as the Webbing upgrade makes it (six slots, and one or two more): kept so as the campaign goes.
    void FitBelt();
    // The host: a client's kit, drawn.
    void ServeLoadout(uint8_t player, const LoadoutMessage& kit);

    // --- Orders and the briefing (PredationGameBriefing.cpp) --------------------------------------------------------
    // A briefing, played only when there is one to play (the orders command now; CIRRA's contracts when they come): anybody
    // plays it at the console, on the briefing room's screens, with its voice-over; then the console deploys. Nothing
    // comes in on its own any more -- in a campaign the crew choose where to go.
    enum class OrderState : uint8_t
    {
        None,
        Incoming,
        Briefing,
        Ready
    };
    void LoadBriefing();
    void BuildBriefingScreens();
    void ClearOrders();
    void IssueOrder(uint16_t site); // 0: a site of its own choosing
    void StartBriefing();
    void PrepareBriefing(uint16_t site);
    void UpdateOrders(float dt);
    void DrawBriefingScreens();
    // The ship's lesser screens (ShipMap::Panels), drawn from its state (PredationGameShipPanels).
    void BuildShipPanels();
    void DrawShipPanels();
    void DrawChart(ScreenCanvas& canvas, const std::string& state);
    struct ShipPanelScreen
    {
        ShipMap::PanelPage page = ShipMap::PanelPage::Navigation;
        TextureHandle texture;
        int wide = 256;
        int high = 128;
        float drawnAt = -10.0f;
    };
    std::vector<ShipPanelScreen> m_shipPanels;
    // The helm's screen: the course plotted or under way, and how long is left.
    void DrawHelmScreen(const std::string& clock);
    // One screen aboard drawn a frame, at most: whichever asks first, and the rest the next frames (several falling due together were
    // a stutter twice a second).
    bool ScreensTurn();
    uint64_t m_screenDrawnFrame = 0;

    // --- Cinematics (PredationGameCinematics.cpp) ------------------------------------------------
    //
    // Assets/Cinematics, played by m_cine: see Game/Cinematic/Cinematic.h. The game is its host -- it finds the
    // things a cinematic binds to, plays its sounds and acts on its markers.
    void LoadCinematics();
    void RegisterCinematicCommands();
    // Everything a cinematic can be measured from, where it is now: the site's, the mission's, the ship's.
    CinematicBindings CinematicBindingsNow() const;
    // Plays one, from so many seconds in; the host has everybody else play it too. In the game one only happens round the
    // players -- its vehicles flown, its sounds, its words, its markers -- each of them seeing it from where they are, in the ship
    // or in their seat: it never has the picture, the black or the players. `film` is a developer playing one to look at it
    // (cine_play, the Cinematic window): then it is filmed, through its own cameras, as it was made.
    // A cinematic begun here, the host's own or told of by it (`own`: what follows it is this machine's to start).
    void StartCinematic(const std::string& name, float from, bool film, bool own);
    bool PlayCinematic(const std::string& name, float from = 0.0f, bool film = false);
    // One playing that has the picture (a developer's).
    bool CinematicFilmed() const { return m_cine.Active() && m_cineFilm; }
    void StopCinematic(bool handBack);
    void UpdateCinematic(float dt);
    // The picture while one plays, or while it is handed back to the player's eyes. False when it is not ours.
    bool CinematicCamera(glm::mat4& view, glm::vec3& eye, float dt, float gameplayFov);
    // Whether the players are held -- no moving, no looking -- and whether the world is.
    bool CinematicHoldsPlayers() const;
    bool CinematicHoldsWorld() const;
    void DrawCinematicOverlay();
    void DrawCinematicDebug();
    void DrawCinematicPaths(DebugDraw& draw);
    // The cinematic editor (a development build's): one being edited plays here, in the world as it is, and is looked at
    // through its own cameras or a free one. See Game/Cinematic/CinematicEditor.h.
    void OpenCinematicEditor(const std::string& name);
    void CloseCinematicEditor();
    void UpdateCinematicEditor(float dt);
    void DrawCinematicEditor();
    CinematicEditor::Context CinematicEditorContext();
    // Plays one for editing: nobody else sees it, and it is measured from wherever the game is now.
    void PlayForEditing(const Cinematic& cinematic, float from);
    // The vehicles a cinematic moves, back where they rest: before one starts, and when one ends.
    void ParkVehicles();
    // Every menu and panel over the world closed, and the mouse taken back: a cinematic starting.
    void CloseOverlays();

    // Whether creatures come to where everybody is: a site, or the creature lab. Never the ship.
    bool CreaturesBelongHere() const;

    // --- The ship's part of a deployment (PredationGameShip.cpp) --------------------------------------------------
    // Who is up, and how many of them are aboard the ship's shuttle.
    void ShuttleAboard(int& aboard, int& everybody) const;
    // A site chosen: the burn there, which arrives over it.
    void BeginTransit();
    void ArriveOverSite();
    // Down to the site in the shuttle, everybody aboard: the host's, from its controls.
    bool LaunchFromShip(uint8_t player);
    // Where a player is put arriving aboard, and facing: the shuttle's cabin, coming back in it; the briefing room else.
    glm::vec3 ShipArrival(uint8_t player, float& yaw) const;
    void UpdateShip();
    void RegisterShipCommands();
    void DrawShipHud();
    void RecoverFallen();
    // Where a player stands when they arrive at the site: in the shuttle, side by side, facing its ramp.
    glm::vec3 MissionArrival(uint8_t player) const;
    // Whether a cinematic of that name is there to be played.
    bool HasCinematic(const std::string& name) const { return m_cinematics.count(name) != 0; }
    // The vehicles' lamps put up (once for each time the site is built) and kept where their vehicles are shown.
    void AttachVehicleLamps();
    void UpdateVehicleLamps();
    bool CineFindBound(const std::string& bind, CinePose& where) override;
    void CineMoveBound(const std::string& bind, const CinePose& pose) override;
    void CinePoseBound(const std::string& bind, const std::string& clip, float clipTime) override;
    void CineSound(const SoundEvent& sound, const glm::vec3* at) override;
    void CineMarker(const pred::Marker& marker) override;
    void CineParticle(const ParticleEvent& particle, const glm::vec3& at) override;
    void CineLight(const std::string& light, float intensity) override;
    // Whether this player is carrying the drive, or `player` is by the host's reckoning.
    bool CarriesDrive(uint8_t player) const;
    // Whether somebody has one of these on them (the host's tally for a guest).
    bool Carries(uint8_t player, ItemId item) const;
    // Whether anybody in the crew carries one: you; the others as the host keeps count of them; or, on a client (which is not told
    // what the others carry), none of it lying anywhere in the world -- somebody has it.
    bool CrewCarries(ItemId item) const;
    // What a circuit tester reads off a device's part (Phase 5, diagnosis): empty for a part it reads nothing off.
    std::string TesterReading(InteractionKind kind, int payload) const;
    // The shuttle's tool case: its tools put on its bench (the host, as a mission is laid).
    void PutToolsInShuttle();
    // The optional goal's records drive, on its bench in another building (MissionPlan::extra): the host's, for everybody.
    void PutRecordsOnSite();
    // Something big to carry off, on some sites (MissionPlan::Salvage), once.
    void PutSalvageOnSite();
    // What has been brought back of it, into the hold (RecordExpedition).
    void StowSalvage(const std::string& area);
    // Whether an item is aboard the shuttle as it goes: carried by somebody aboard (`aboard`, a bit a player), or lying in its cabin.
    bool AboardShuttle(ItemId item, uint8_t aboard) const;
    // Whether the records drive is still lying anywhere on the site (not carried, not gone).
    bool RecordsLying(glm::vec3* at = nullptr) const;
    float TorchIntensity() const;
    float TorchRange() const;
    float TorchInnerAngle() const;
    float TorchOuterAngle() const;

    // --- The campaign (PredationGameCampaign.cpp) -------------------------------------------------------------------
    // What a crew has, has found and has done (Game/Campaign): kept by the host and saved on its machine, sent whole to
    // everybody else whenever it changes. The universe it is played in is made again from its seed wherever it is
    // needed. A game with no campaign open (a test map from the console) has none of it, and nothing of it shows.
    void LoadUniverseData();
    bool OpenCampaign(const std::string& folder, std::string& error);
    bool BeginCampaign(const std::string& name, uint64_t seed, std::string& error);
    // The one chosen on the title: opened, or begun.
    bool OpenChosenCampaign(std::string& error);
    // Saved, if it is this machine's, and put away.
    void CloseCampaign();
    void SaveCampaign(bool autosave, const char* why);
    // Something in it changed: everybody else is sent it in a moment.
    void CampaignChanged();
    void UpdateCampaign(float dt);
    void SendCampaign(int player = -1);
    void ApplyCampaignDocument(const std::string& text);
    // The documents come from the host, whichever they are (the campaign, a test site's choices).
    void ApplyDocument(DocumentKind kind, const std::string& text);
    void SendSiteChoices(int player = -1);
    // What falls at the site and round the outpost, held so (site_weather) -- on the host, sent to everybody (or to one who joins).
    void HoldSiteWeather(const std::string& kind, float amount);
    void SendSiteWeather(int player = -1);
    void ServeCampaignRequests();
    void DrawCampaignNotice();
    // A line under the middle of the screen for a moment: why something asked for cannot be done.
    void ShowCampaignNotice(const std::string& text);
    // Setting out on the course plotted (the helm, the map): asked of the host, or why not said.
    void SetOut();
    void RegisterCampaignCommands();
    UniverseData m_universeData;
    Universe m_universe;
    CampaignState m_campaign;
    std::unique_ptr<CampaignStore> m_campaignStore;
    std::string m_campaignFolder; // where this machine saves it; empty on a client
    bool m_campaignOpen = false;
    bool m_campaignDirty = false;
    float m_campaignSendIn = 0.0f;
    float m_campaignClockIn = 0.0f;
    // "Saved", in the corner for a moment.
    std::string m_campaignNotice;
    float m_campaignNoticeFor = 0.0f;
    bool m_campaignNoticeCentred = false;
    // The title's list of campaigns, read when the page opens; which is chosen (-1: a new one), the new one's name and
    // seed, and which one the Delete button has been pressed once for.
    std::vector<CampaignSlot> m_campaignSlots;
    std::vector<std::string> m_campaignSlotWhere;
    bool m_campaignSlotsRead = false;
    int m_campaignChoice = -1;
    char m_newCampaignName[32] = "";
    char m_newCampaignSeed[24] = "";
    std::string m_campaignDeleteArmed;

    // --- The system map and travel (PredationGameMap.cpp) -------------------------------------------------------------
    // The navigation console opens the map, on this machine; what is done with it -- a course, where to go down -- is
    // asked of the host. What everybody is pointing at is shown to everybody.
    enum class CampaignAction : uint8_t
    {
        None = 0,
        SetCourse,    // a = body, b = landing region
        CancelCourse,
        SetRegion,    // a = landing region
        SetSystemCourse, // a, b = the low and high halves of the system's number
        PlotCourse,      // a = body, b = landing region: plotted, not flown
        PlotSystem,      // a, b = the system's number, as SetSystemCourse
        Depart,          // set out on the course plotted
        Door,            // a = 1 open the boarding door, 0 shut it
        HoldMap,         // a = 1 take the navigation map, 0 give it up: one player at a time has it
        PlotOnward,      // a = a body of the system just plotted for (PlotSystem), to fly on to once there
        // The ship's terminal (PredationGameContracts.cpp): its page for everybody (a = the page and the row picked, b = the
        // scroll); a contract taken on, and one given up (a = its id).
        TerminalView,
        AcceptContract,
        GiveUpContract,
        // The hold sold, at an outpost (Resources).
        SellCargo,
        // At an outpost (Phase 8, PredationGameArmoury.cpp): a pack of a good bought into the armoury (a = the good), an upgrade's
        // next tier fitted (a = the upgrade).
        BuyGood,
        FitUpgrade,
        BuySuit, // a part for the crew's suits (a = which, ArmouryRules::SuitThings)
        // At a Laboratory's bench: a sample of a kind not yet analysed (a = which, of the kinds of sample there are).
        StudySample,
        // At a Workshop's bench: supplies made out of samples in the hold (a = which of ShipTerminal::Recipes).
        MakeSupply,
        // At an outpost's ship yard: a ship bought, or one of theirs taken out instead (a = its row, kShipKinds); a module bought (a = the
        // module, ArmouryRules::Modules); one of theirs put in a slot (a = the slot, b = the module) or taken out of one (a = the slot);
        // and part of the ship painted (a = the part, b = the colour, ShipTerminal::kPaints).
        TakeShip,
        BuyModule,
        InstallModule,
        RemoveModule,
        PaintShip,
        // How this player has their suit made up (a and b: SuitChoice::Bits, low half and high, the top bit in work clothes): WorldEventKind::Suits.
        WearSuit
    };
    // --- Contracts, leads, the debrief and the ship's terminal (PredationGameContracts.cpp, Phase 4) ---
    void LoadContractRules();
    // The host: the set contracts of the home system one at a time, then others every few minutes.
    void UpdateContracts(float dt);
    void OfferContract(uint64_t system, int body, int region, int set, const Contracts::Terms& terms, const std::string& after = {});
    void AnnounceContract();
    // Somewhere with work to do -- not an outpost or a wreck, not been to, nothing already on it -- in this system or one the drive
    // reaches; for a lead, nor one already a lead.
    bool PickArea(uint64_t& system, int& body, int& region, bool forLead);
    float ContractDice();
    // Whether a contract's term has been kept so far this time down (Contracts::Rules::bonuses): the host's count.
    bool TermKept(const std::string& term) const;
    // What a contract pays in kind, by name (CampaignState::Contract::thing).
    // What a contract pays, in a few words: credits, the thing it pays with, or both.
    std::string PayText(const CampaignState::Contract& contract) const;
    std::string PayName(const std::string& thing) const;
    // The outposts in a system, by their areas' keys; and the crew's best standing at any of them.
    std::vector<std::string> OutpostsIn(uint64_t system);
    int StandingIn(uint64_t system);
    // A milestone reached (Firsts): in the log and the debrief, its paint theirs.
    void ReachFirst(const char* key, CampaignState::Debrief* debrief = nullptr);
    // (`submerged`: on an ocean world, its sites on the sea's floor -- MissionPlan::KindFor.)
    static std::string MissionTemplateOf(const LandingRegion& region, bool submerged = false);
    // The host, when the shuttle has gone from a site: the debrief, the contract there paid, sometimes a lead, all logged.
    void RecordExpedition();
    const LandingRegion* FindArea(uint64_t system, int body, int region);
    std::string AreaName(uint64_t system, int body, int region);
    // Whether a world's sites are on the sea's floor (an ocean world's: SiteMap's Water::Seabed).
    bool SeaFloorWorld(uint64_t system, int body);
    std::string WorldName(uint64_t system, int body);
    // What is open at an area: a contract offered or taken on; a lead not yet followed.
    const CampaignState::Contract* ContractAt(uint64_t system, int body, int region) const;
    const CampaignState::LogEntry* LeadAt(uint64_t system, int body, int region) const;
    // The terminal on the ops room's wall: built with the ship, drawn when it changes, worked with the pointer up close.
    void BuildShipTerminal();
    void UpdateShipTerminal(float dt);
    bool TerminalPose(glm::vec3& eye, glm::vec3& target) const;
    ShipTerminal::Words TerminalWords();
    void TerminalPointer(const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel);
    void PressTerminal(const ShipTerminal::Press& press);
    // What a press of any of these screens asks of the host, and how its view is after it.
    ShipTerminal::View PressScreen(ShipTerminal::View view, const ShipTerminal::Press& press);
    // An outpost's stands out on its ground -- stores, workshop, shipyard -- and the benches' screens aboard (PredationGameWorkshop.cpp).
    struct Stand
    {
        struct Part
        {
            Entity entity;
            glm::vec3 at{0.0f}; // from the middle of its screen, which faces +z
            bool about = false; // faces -z itself, as a screen's picture does: turned about
        };
        ShipTerminal screen;
        ShipTerminal::View view;
        TextureHandle texture;
        Entity face;
        std::vector<Part> parts;
        CinePose at;
        bool shown = false;
        CinePose bench; // a bench's place aboard, and whether the module it is of is in her
        bool fitted = false;
        glm::ivec2 hover{-1, -1};
        bool dirty = true;
        bool mine = false; // somebody here is at it: awake
        float redrawIn = 0.0f;
    };
    void BuildStands();
    void UpdateStands(float dt);
    void DirtyStands();
    void PlaceStand(Stand& stand, bool here, const CinePose& at);
    Stand* StandOf(MissionProps::Device device);
    const Stand* StandOf(MissionProps::Device device) const;
    bool StandUsable(MissionProps::Device device) const;
    bool StandView(MissionProps::Device device, glm::vec3& eye, glm::vec3& target) const;
    void StandPointer(MissionProps::Device device, const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel);
    void PressStand(MissionProps::Device device, const ShipTerminal::Press& press);
    bool DoTerminalAction(uint8_t player, CampaignAction action, int a, int b);
    void BroadcastTerminal(int player = -1);
    void ApplyTerminalEvent(const WorldEventMessage& event);
    // The boarding door's controls, inside and out.
    void BuildHatchControls();
    // A door's control lit by how its door is (door_control.py; a ship's, a shuttle's): its lamp amber and flashing while it moves, red while
    // it cannot be worked, green ready; the key that would do something lit, the other dark.
    void LightDoorControl(Entity lamp, Entity open, Entity shut, bool moving, bool locked, bool isShut);
    Entity m_hatchControls[ShipMap::kHatchControls];
    // What a plotted course is to, in a few words ("KEPLER-91 IV"); empty for none.
    std::string PlanName();
    // The sky's part of the scene's environment -- its light, air, stars and what hangs in it -- for going over from one sky to
    // another (the world's to space, lifting off) rather than cutting.
    struct SkyState
    {
        glm::vec3 sunDirection{0.0f, -1.0f, 0.0f};
        glm::vec3 skySunDirection{0.0f};
        glm::vec3 sunColor{1.0f};
        float sunIntensity = 0.0f;
        glm::vec3 ambientSky{0.0f};
        glm::vec3 ambientGround{0.0f};
        glm::vec3 fogColor{0.0f};
        float fogStart = 0.0f;
        float fogEnd = 0.0f;
        float stars = 0.0f;
        float skyAir = 0.0f;
        glm::vec3 skyAirColor{0.0f};
        float sunDisc = 0.0f;
        float skySun = 1.0f;
        float planetRadius = 0.0f;
        glm::vec3 planetDirection{0.0f, -1.0f, 0.0f};

        static SkyState Of(const Environment& environment);
        SkyState Toward(const SkyState& other, float amount) const;
        void Into(Environment& environment) const;
    };
    // Who has the navigation map, the host deciding: the first to open it, until they close it (or leave). Nobody: 255.
    static constexpr uint8_t kNobody = 0xFF;
    uint8_t m_mapHolder = kNobody;
    void SendMapHolder(int player = -1);
    // What a player in the game is called, by number.
    std::string NameOfPlayer(uint8_t player) const;
    // How long until the ship is in orbit where it is going (Travel::TimeLeft), worked out every so often rather than every frame.
    float TravelTimeLeft();
    float m_timeLeft = 0.0f;
    double m_timeLeftAt = -1.0;
    // Everything the game puts on the ship's fittings -- the deploy console, the terminal, the helm, the hatch controls, the
    // loadout locker, the briefing screens, the panels -- made together and kept as a list, so a ship of another kind (bought at a
    // yard: ShipMap::SetKind) has them put on its own fittings instead.
    void BuildShipControls();
    void ClearShipControls();
    std::vector<Entity> m_shipControls;
    // The ship the campaign has, made if it is not the one there is: its controls, lockers and crates with it; whoever was aboard
    // put at a spawn in the new one.
    void ApplyShipKind(const std::string& id);
    // Every ladder there is to climb: the site's, then the ship's (PlayerController::SetLadders), gathered each frame.
    std::vector<Ladder> m_ladders;
    // What can be used up, as it was made: the doors, lockers, crates and items of the ship and the site, every one made again.
    void RebuildWorldObjects();
    // The helm, in the cockpit: where a plotted course is set out on.
    void BuildHelm();
    Entity m_helm;
    Entity m_helmScreen;
    TextureHandle m_helmTexture;
    // The map's three scales: the galaxy (systems as stars, without end), one system (its star, planets, moons and
    // stations), and one body (the globe, with the areas found on it to go down to).
    enum class MapLevel : uint8_t
    {
        Galaxy,
        System,
        Body
    };
    // Going to a scale: diving towards it (or pulling back) through a quick fade, then easing in. Apply* goes at once.
    void ShowMapGalaxy(const glm::vec3& focus, float distance);
    void ShowMapSystem(uint64_t system, int body);
    void ShowMapBody(int body);
    void ApplyMapGalaxy(const glm::vec3& focus, float distance);
    void ApplyMapSystem(uint64_t system, int body);
    void ApplyMapBody(int body, int region = -1);
    // A contract's place from anywhere on the map: its world's globe, turned to the area.
    void ShowMapPlace(uint64_t system, int body, int region);
    void QueueMap(MapLevel level, uint64_t system, int body, const glm::vec3& focus, float distance, const glm::vec3& dive, bool inward, int region = -1);
    struct MapTransition
    {
        bool active = false;
        float time = 0.0f;
        MapLevel to = MapLevel::System;
        uint64_t system = 0;
        int body = -1;
        int region = -1;
        glm::vec3 focus{0.0f};
        float distance = 0.0f;
        glm::vec3 dive{0.0f};
        bool inward = true;
    };
    MapTransition m_mapTransition;
    float m_mapFadeIn = 0.0f;
    // Space as the windows show it (PredationGameSpace.cpp): which way the ship faces in its system -- held to its orbit, turned
    // as it sets out, turned at a ship's pace under way -- and from that the system's directions turned into the world's; the
    // orbit it last settled into, and how it was facing as it came in; the star's light where it is, for the bodies it lights.
    uint64_t m_spaceSystem = 0;
    glm::quat m_spaceAttitude{1.0f, 0.0f, 0.0f, 0.0f};
    bool m_spaceAttitudeSet = false;
    // When (the campaign's clock) it was last worked out: away from the ship a while -- a site -- it is worked out afresh (FIX 841).
    double m_spaceAttitudeAt = -1.0e9;
    // Between the stars last we looked, and just come into a system from there: its star dead ahead as it was coming, turned
    // from there to where it is going rather than all at once.
    bool m_spaceCrossing = false;
    bool m_spaceArrived = false;
    float m_spaceTurnSpeed = 0.0f;
    int m_spaceOrbitBody = -1;
    double m_spaceOrbitSince = -1.0;
    glm::quat m_spaceSettleFrom{1.0f, 0.0f, 0.0f, 0.0f};
    // Coming into orbit: how far out it was (astronomical units) when it last was under way to that world, so it is drawn
    // settling down to the orbit's height over the settle rather than dropped onto it.
    float m_spaceApproachReach = 0.0f;
    int m_spaceApproachTo = -1;
    float m_spaceArriveReach = 0.0f;
    glm::mat3 m_spaceToWorld{1.0f};
    // How the stars last lay (Environment::starTurn): kept between the stars, where the ship holds its heading.
    glm::mat3 m_spaceStarTurn{1.0f};
    glm::vec3 m_spaceSunLight{1.0f};
    // The planets and moons near enough to have a size: which, which way (in the world), how big (radians from middle to
    // edge), how far (astronomical units) and how far off they are drawn.
    struct SpaceBody
    {
        int index = -1;
        glm::vec3 direction{0.0f};
        float angle = 0.0f;
        float distance = 0.0f;
        float depth = 0.0f;
    };
    std::vector<SpaceBody> m_spaceBodies;
    // The lens the picture is taken with, for the bodies' view to match it.
    float m_renderVerticalFov = 1.0f;
    float m_renderAspect = 16.0f / 9.0f;
    void RenderMapGalaxy(bgfx::ViewId sky, bgfx::ViewId lines, const glm::mat4& view, const glm::mat4& projection);
    void RenderMapSystem(const StarSystem& system, bgfx::ViewId sky, bgfx::ViewId bodies, bgfx::ViewId glow, bgfx::ViewId lines,
                         const glm::mat4& view, const glm::mat4& projection);
    void RenderMapBody(const StarSystem& system, bgfx::ViewId sky, bgfx::ViewId bodies, bgfx::ViewId glow, const glm::mat4& view,
                       const glm::mat4& projection);
    void DrawMapBars(const StarSystem* shown);
    void DrawMapGalaxyPanels();
    // The contracts taken on, over whatever the map shows; and the one taken on in a system (or on a body of it), if there is one.
    void DrawMapJobs();
    const CampaignState::Contract* Job(uint64_t system, int body = -1) const;
    void DrawMapSystemPanels(const StarSystem& system);
    void DrawMapBodyPanels(const StarSystem& system);
    // Where an area of a body is on its globe (unit sphere, the body's own frame), and whether it is day there now.
    static glm::vec3 AreaOnGlobe(const LandingRegion& region);
    bool AreaInDaylight(const StarSystem& system, const Body& body, const LandingRegion& region);
    glm::vec3 SunOverBody(const StarSystem& system, const Body& body);
    // Where the ship is drawn on the globe of the body it is going round: where it really is round it, a little up.
    glm::vec3 ShipOverGlobe(const Body& body);
    // Asks for a course to another system.
    void AskSystemCourse(uint64_t system);
    // Whether a system is on the ship's charts: within ChartRange of somewhere it has been, or of the ship.
    bool SystemCharted(uint64_t system);
    // The galaxy's charted places, worked out again when the campaign's knowledge changes.
    std::vector<glm::vec3> m_mapChartCentres;
    size_t m_mapChartKnown = static_cast<size_t>(-1);
    // How the ship stands, in a line: "Under way to ...", "Docked at ...".
    std::string ShipStatus();
    std::vector<SystemId> m_mapListed;   // the galaxy panel's list: systems near the ship, or found by name
    glm::vec3 m_mapListedFrom{1.0e9f};
    std::string m_mapListedFor;
    MapLevel m_mapLevel = MapLevel::System;
    uint64_t m_mapSystem = 0;          // the system shown (System and Body), or last looked at
    uint64_t m_mapPickedSystem = 0;    // the system picked out on the galaxy map
    bool m_mapHasPickedSystem = false;
    uint64_t m_mapHoverSystem = 0;
    bool m_mapHasHoverSystem = false;
    int m_mapRegion = -1;              // the area picked out on a body
    int m_mapHoverRegion = -1;
    char m_mapSearch[32] = "";
    int m_mapDragButton = -1;          // which button is dragging the view, or -1
    float m_mapDragged = 0.0f;         // how far it has moved, in pixels: a click is one that has not
    std::vector<SystemId> m_mapNearSystems; // the galaxy's systems near the camera, worked out now and then
    glm::vec3 m_mapNearFrom{1.0e9f};
    float m_mapNearRadius = 0.0f;
    void OpenSystemMap();
    void CloseSystemMap();
    // Whether the map open here is only watched: somebody else has it (in a crew game), and what they do on it is shown here.
    bool MapWatched() const;
    void RenderSystemMap();
    void DrawSystemMap();
    void DestroySystemMapTarget();
    void UpdateTravel(float dt);
    void AskCampaign(CampaignAction action, int a = 0, int b = 0);
    bool DoCampaignAction(uint8_t player, CampaignAction action, int a, int b);
    // In orbit of a body at last: where to go down chosen. The host's.
    // (Come there under way, `arriving`: filmed coming into orbit, ship_arrive. Not carrying on a campaign already there.)
    void ArriveAtBody(bool arriving = false);
    void ChooseLandingRegion(int region);
    const StarSystem* CurrentSystem();
    int DriveTier() const;
    // Her drive as she flies: its tier, at the ship's pace (ShipKind::pace).
    Travel::Drive ShipDrive() const { return {DriveTier(), Travel::Pace(m_campaign)}; }
    int SensorTier() const;
    // Every place on a world is known from the start (there is no scanning for them): one of its places, then.
    bool RegionKnown(const Body& body, int region) const;
    bool RegionLandable(const Body& body, int region) const;
    std::string SummaryOf(const Body& body) const;
    // What the place being gone to or stood on is called, and its conditions, for title cards: the campaign's body and
    // region when there is a campaign, the old seeded names when not.
    SiteTitle PlaceTitle();
    SiteConditions PlaceConditions(float fogEnd);
    static PlanetLook LookOf(const Body& body);
    // Space out of the windows in a campaign: the star, the planets and moons as bodies or points, from where the ship is.
    void SetSpaceSky(Environment& environment);
    // The planets and moons near enough to have a size, drawn over the sky (Renderer::kViewSkyBodies).
    void DrawSpaceBodies();
    // The world a site is on as a globe, in the site's own frame (SetSkyOver's: east, up, south): its body's frame turned into the
    // site's, where its middle is (under the middle of the site) and how big it is (metres). False with no campaign's site.
    bool SiteGlobe(glm::mat3& bodyToSite, glm::vec3& centre, float& radius);
    // The land round the site as it is seen from high up, one colour in the light: what the globe is drawn as round the site, and
    // what the land fades into coming down, so the one is the other (PlanetRenderer::SetSite). Its colour, and the globe's ground
    // that is seen as it there.
    glm::vec3 SiteFarSeen();
    glm::vec3 SiteFarColour();
    // The globe round it lit as from space (the star's light where the world is), for the land's colour to be drawn in on it.
    glm::vec3 GlobeLight(const StarSystem& system, const Body& body) const;
    // Diving at the site out of the bay (ship_launch, riding it): how the shuttle is turned coming into the site's sky (its first
    // moment of surface_insertion) against how it is turned leaving the ship's, and where the eye starts there. Once a launch.
    bool DiveFrame(glm::quat& leaving, CinePose& start, glm::vec3& pad);
    bool m_diveKnown = false;
    glm::quat m_diveLeaving{1.0f, 0.0f, 0.0f, 0.0f};
    CinePose m_diveStart;
    glm::vec3 m_divePad{0.0f};
    // This frame's dive (SetSpaceSky): where the eye is in the site's frame, and how far the place under it has come out of the world
    // seen from space, and its sky out of the dark -- each from nothing far off to all of it where the site's own sky takes over.
    bool m_diveShown = false;
    glm::vec3 m_diveEye{0.0f};
    float m_diveGround = 0.0f;
    float m_diveSky = 0.0f;
    // The world under `eye` (in the site's frame) drawn next as the site's land goes on over it: its far land, its air, its cloud
    // opening over the place (PlanetRenderer::SetSite, SetBehind, SetFarLand). `toSite` from the way the picture lies to the site's frame,
    // `depth` what it is drawn at, `ground` and `sky` as above.
    void SetFarWorld(const Body& body, const glm::dvec3& eye, const glm::vec3& centre, float radius, const glm::mat3& toSite, float depth, float everywhere, float ground,
                     float sky, const Environment& environment);
    // The site's own cloud and weather on the world it is on, out to a thousand kilometres and more round it (PlanetRenderer::SetFarDeck).
    void SetFarClouds(const Body& body, float radius, const Environment& environment);
    static glm::vec2 SiteFarOffset(uint32_t seed);
    // The heading the shuttle comes in to the site on (radians, turned about the pad from surface_insertion's own): the one it is
    // already diving on, so it falls into the world nose down, never swinging round sideways -- and turns onto the pad's own over
    // it, hovering, before it sets down (CineMoveBound). Chosen once a launch, as the dive starts.
    float m_diveApproach = 0.0f;
    bool m_diveApproachSet = false;
    glm::quat DiveApproach(float time) const;
    // The world under a site, round its land to the horizon, drawn as the worlds out of the windows are (DrawSpaceBodies) -- the
    // one the shuttle dived at, the land coming up out of it.
    void DrawSiteGlobe();
    // Standing at a hub: the world's own sky over the ship, at the time of day it is there.
    void SetGroundSky(Environment& environment);
    // The sky over a place on a body, at the hour it is there: the star's light and colour, the sky's, the haze.
    void SetSkyOver(const StarSystem& system, const Body& body, int region, Environment& environment);
    // The cloud over a site, by its world and its weather (Environment::deckCover and the rest of the deck); returned, how far a spell of weather has gathered.
    static float SiteClouds(const Body& body, const SiteMap& ground, Environment& environment);
    // The hour of the day at a landing region, by where its star stands over it: 12 at noon, 6 at sunrise.
    float LocalHour(const StarSystem& system, const Body& body, int region);
    // A site that is no place on a world (test_site): the hour its own sky is set to (day_hour), or below 0 as it was made.
    float m_siteHour = -1.0f;
    // How foggy it is at the site just now, 0 to 1 (by the weather, the place, the hour: the site's sky).
    float m_fogginess = 0.0f;
    // A new campaign starts in clear weather (you, 2026-11-16): none at all for its first twenty minutes, coming in over the next ten.
    static float FirstDaysClear(double clock) { return glm::smoothstep(1200.0f, 1800.0f, static_cast<float>(clock)); }
    // Held by a creature: the point the view is turned to, eased (UpdateGrabbedView).
    glm::vec3 m_heldLookAt{0.0f};
    // How warm it is at a landing region, degrees Celsius: the world's, colder towards its poles.
    static float RegionTemperature(const Body& body, const LandingRegion& region);
    // How the site the shuttle goes down to looks (its world's ground, rock and snow), and what kind of place an area is.
    SiteMap::Look SiteLookHere();
    static SitePlan::SiteKind SiteKindOf(const LandingRegion& region);
    // The site a landing region is built as (its seed, carrying its kind), the same as going down there makes.
    static uint16_t SiteSeedOf(const LandingRegion& region);
    // The orbit scan's one-line read of a region (Phase 4): what its kind says of it, with what the place is for.
    std::string RegionRead(const LandingRegion& region) const;
    // How plain the signs of the organism are at a region (0 to 1): faint near home, plainer further out -- the stand-in for
    // how hard a place is until sites have a difficulty of their own, read as the threat by better sensors.
    float RegionSigns(const StarSystem& system, int body, int region) const;
    // How much trouble the mission down at the campaign's landing area may have (MissionPlan::Generate's budget; FIX 741): little on
    // the first set contracts near home, more the further out; none to it (everything) away from a campaign's own area -- a test.
    float ComplicationBudget();
    // How hard going down there looks from the ship (Difficulty): on the map and the terminal.
    int RegionRisk(const StarSystem& system, int body, int region) const;
    // The ship itself on the ground (at a hub's field), not in orbit.
    bool ShipLanded() const;
    // Why the ship cannot leave the ground just now, or nothing: somebody is not aboard. And whether anybody is in the
    // boarding door's way. Checked by the host before it does either, and by whoever asks, to say why not.
    std::string LeavingBlocked() const;
    // (Or, given another doorway, anybody in that one's way: a bay pressure door's, ShipMap::InBayDoorway.)
    bool DoorwayBlocked(bool (*inDoorway)(const glm::vec3&) = &ShipMap::InDoorway) const;
    // Whether a region is one the ship itself sets down at (a hub's field) rather than the shuttle.
    bool RegionIsPort(const Body& body, int region) const;
    // Whether a cinematic of the ship on the ground is playing (taking off from a hub, setting down at one).
    bool GroundCinematic() const;
    // How far into its dive at the planet the shuttle is, out of the ship's bay (0 before it, 1 at the switch to the site's sky),
    // or still down in it coming back up to the ship.
    float LaunchDive() const;
    // How long that dive takes, seconds.
    float LaunchDiveSeconds() const;
    // Whether the shuttle is flying, a cinematic carrying it: down out of the bay, in to the site, back up, docking.
    bool ShuttleFlying() const;
    // The site gone to in the shuttle, coming down out of the sky to it (surface_insertion), not straight there.
    bool m_arriveFlying = false;
    // The air burning round the shuttle as it goes into the atmosphere (or out of it): an envelope round it, by the cinematic's heat.
    void UpdatePlasma(float dt);

    // Resources (PredationGameResources.cpp): deposits on the site, samples taken out of them, stowed in the hold aboard, sold at
    // an outpost.
    ResourceRules m_resourceRules;
    std::vector<Deposit> m_deposits;
    struct DepositProp
    {
        Entity rock;
        std::vector<Entity> parts;
        std::vector<Entity> seams;
    };
    std::vector<DepositProp> m_depositProps;
    void LoadResourceRules();
    void BuildDeposits();
    void ClearDeposits();
    void ShowDeposit(int index);
    bool PerformDepositInteraction(int index, uint8_t player);
    void SendDeposit(int index, int player = -1);
    void ApplyDepositEvent(const WorldEventMessage& event);
    bool IsSample(ItemId item) const;
    void StowSamples(uint8_t aboard);
    bool CanSellCargo() const;
    void SellCargo();
    // The armoury and refit (Phase 8, PredationGameArmoury.cpp): its rules; the armoury's stock (a new campaign's, when it has none
    // yet); the outpost the ship stands at (empty: none); what a thing in the armoury is called; a good bought and an upgrade fitted
    // (the host); the campaign as it is written down, what the crew carries of the armoury's back in it; and the fee for a wipe.
    ArmouryRules m_armouryRules;
    void LoadArmouryRules();
    std::map<std::string, int>& Stock();
    std::string OutpostHere() const;
    std::string StockName(const std::string& key) const;
    bool BuyGood(uint8_t player, int good);
    bool FitUpgrade(uint8_t player, int upgrade);
    bool BuySuit(uint8_t player, int thing);
    // A module going into a slot, seen and heard from outside the ship.
    void ShowFitting(float dt);
    std::string m_fitShip;
    std::vector<std::string> m_fitSeen;
    glm::vec3 m_fitAt{0.0f};
    float m_fitLeft = 0.0f;
    bool TakeShip(uint8_t player, int row);
    bool BuyModule(uint8_t player, int module);
    bool PaintShip(uint8_t player, int part, int colour);
    // How far on one of the ship's upgrades is, refits and modules together (ArmouryRules::Level; 0 with no campaign).
    // The suit's lamp with its last refit: a low light from it still with the battery flat.
    bool LampGlows() const { return m_campaignOpen && m_campaign.Upgrade("lamp") >= 3; }
    int ShipLevel(const char* upgrade) const { return m_campaignOpen ? m_armouryRules.Level(m_campaign, upgrade) : 0; }
    bool InstallModule(uint8_t player, int slot, int module);
    bool RemoveModule(uint8_t player, int slot);
    bool StudySample(uint8_t player, int sample);
    bool MakeSupply(uint8_t player, int recipe);
    // So many of something out of the hold, if there are that many.
    bool TakeFromHold(const std::string& key, int count);
    // Research's: which of what has been studied is found on a world of that biome, the likeliest first (Resources' biomes).
    std::vector<std::string> StudiedFoundOn(const std::string& biome) const;
    // The kinds of world a resource is found most on, as the Laboratory lists them.
    std::string FoundOn(const ResourceDef& resource) const;
    CampaignState CampaignToSave();
    void ChargeWipe(CampaignState::Debrief& debrief, const std::string& area, const std::string& key);
    // The air burning round the craft going in (UpdatePlasma; drawn over the picture by the post pass): how hard it burns now,
    // and which way the craft flies, for it to stream out from.
    float m_plasmaClock = 0.0f;
    float m_cameraLight = 0.0f; // a lamp on the camera, for looking at dark places with (cam_light)
    float m_plasmaHeat = 0.0f;
    glm::vec3 m_plasmaFlying{0.0f};
    glm::vec3 m_plasmaGlowAt{0.0f};  // and where that glow is, inside
    // The ship's surroundings as the campaign has it: standing at an outpost (the outpost, its signs, the boarding door open)
    // or not.
    void UpdateShipGround();
    // The signs at the outpost the ship stands at: Kestrel's (made once), or another outpost's with its name on (made again
    // for each outpost).
    void UpdateHubSigns(bool shown, const FieldLook& field, const std::vector<std::string>& name);
    void BuildOutpostGround(const FieldLook& field);
    // The outpost's buildings' insides and their doors taken away (m_outpostInteriors), before anything else is made again.
    void ClearOutpostInteriors();
    // An outpost as its owner has it (universe.json "owners"): how it looks, and who the map says runs it ("CIRRA",
    // "Independent operator 0417", "Operator unknown"); its operator number as its signs show it, empty where it has none.
    OutpostStyle StyleOf(const LandingRegion& region) const;
    std::string OperatorOf(const LandingRegion& region) const;
    std::string OperatorNumber(const LandingRegion& region) const;
    // What the globe says under an outpost: "OUTPOST, CIRRA".
    std::string OutpostTag(const LandingRegion& region) const;
    // Another outpost's owner, for outpost_preview (empty: as its seed would have it).
    std::string m_outpostPreviewOwner;
    // The ground the next site is built on instead of its world's (site_terrain): a terrain id, or empty for the world's own.
    std::string m_siteTerrainPreview;
    // And on this world's biome rather than its own (site_biome): what lies about on it, its ground and rock (dev).
    std::string m_siteBiomePreview;
    // And its water (site_water): none, lakes, coast or island; empty for the world's own.
    std::string m_siteWaterPreview;
    // And how warm it is there (site_temperature), freezing its water below -2: NaN for the place's own.
    float m_siteTemperaturePreview = std::numeric_limits<float>::quiet_NaN();
    // And how plain its organism signs are (site_signs): below 0 for the place's own.
    float m_siteSignsPreview = -1.0f;
    // And what lives there (site_fauna).
    SiteFauna::Wanted m_siteFaunaPreview;
    // And its main building flooded (site_flood).
    bool m_siteFloodPreview = false;
    float m_siteFloodLevelPreview = -1.0f; // (and how high, over its lowest floor: -1 as it comes)
    glm::vec4 m_deckPreview{-1.0f, 0.0f, 0.0f, 0.0f}; // a test's cloud deck: cover, base, thickness, density (x < 0: the weather's)
    Entity MakeSign(const KestrelStation::Sign& sign, const std::string& meshName, TextureHandle texture, int wide, int high, int textureWide, int textureHigh,
                    MeshHandle& mesh);
    std::vector<Entity> m_hubSigns;
    std::vector<Entity> m_outpostSigns;
    std::vector<MeshHandle> m_outpostSignMeshes;
    bool m_outpostSignsBuilt = false;
    // Another outpost shown round the ship instead of the one there (outpost_preview, a developer's command); 0 for none.
    uint32_t m_outpostPreview = 0;
    uint32_t m_outpostSignsSeed = 0;
    std::vector<std::string> m_outpostSignsName;
    OutpostStyle m_outpostSignsStyle;
    void PlayLeaving(bool fromGround);
    // The body and place the ship last stood at, for the ground and the sky while it leaves or arrives.
    int m_groundBody = -1;
    int m_groundRegion = -1;
    // A cinematic to play when the one playing ends.
    std::string m_cineAfter;
    // The stage ship's gear, as a cinematic puts it ("gear" markers): down at the start of taking off, until it is put up.
    bool m_stageGear = false;
    // The stage ship's boarding stair, as a cinematic puts it ("stair" markers): out at the start of taking off until it is
    // put away, and out once it has set down.
    bool m_stageStair = false;
    PlanetRenderer m_planets;
    // Soft blended sprites over the picture: the weather (Weather).
    SpriteRenderer m_sprites;
    // What the sprites draw this frame: the weather's and the vents' plumes.
    std::vector<Sprite> m_airSprites;
    WaterRenderer m_water;
    // The clock the wind gusts by, for the plants.
    float m_windClock = 0.0f;
    // How far the wind has carried the air along the ground, metres, a little each frame as it blows then: what lifted snow
    // is blown along by. (Clock times wind would throw it metres back and forth with every gust.)
    // How wet the site is and how much snow lies on it (Environment::wetness, snowCover), coming and going as the weather
    // does; and which site it is for -- arriving somewhere, it has been raining there all along.
    float m_surfaceWet = 0.0f;
    float m_surfaceSnow = 0.0f;
    uint32_t m_surfaceWeatherSite = 0;
    // The site's weather as its world has it (SiteLookHere): how much comes down, usually -- the spells of it come and go round
    // that (Weather::SpellAt) -- or held as it is while site_weather has set it by hand.
    float m_climateAmount = 0.0f;
    float m_stormNow = 0.0f; // how hard the weather is falling out there now (0 none, 1 its worst)
    bool m_weatherHeld = false;
    // The shuttle out in it: how long since it came down (Material::weathering), and how wet and snowed on the ground under
    // it was then (Environment::shelterWet, shelterSnow).
    float m_shuttleOut = 0.0f;
    float m_shelterWet = 0.0f;
    float m_shelterSnow = 0.0f;
    // Lightning (UpdateLightning): how long since the last strike (below nought, none going), how
    // far off it is and its shape's seed; and what it is this frame.
    float m_lightningIn = 1.0f;  // a strike asked for when it reaches nought (lightning_now)
    double m_lightningClock = -1.0; // the campaign clock when it last looked for strikes
    float m_lightningAge = -1.0f;
    float m_lightningDistance = 0.0f;
    float m_lightningSeed = 0.0f;
    float m_lightningFlash = 0.0f;
    glm::vec4 m_lightningBolt{0.0f};
    // The next strike's way round (degrees, as yaw) and how far, when asked for one (lightning_now); below nought, anywhere.
    glm::vec2 m_lightningAim{-1.0f};
    SystemMapView m_mapView;
    bool m_mapOpen = false;
    bool m_mapFramed = false;
    std::set<uint32_t> m_mapJobsSeen; // the contracts taken on that the map has opened at already
    int m_mapSelected = -1;
    int m_mapHovered = -1;
    bgfx::FrameBufferHandle m_mapBuffer = BGFX_INVALID_HANDLE;
    // The picture of the world picked out on the map, when it is on file (in the records, or been to): a small globe of it,
    // lit from its star's side (RenderMapPhoto), on its panel.
    bgfx::FrameBufferHandle m_photoBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_photoTexture = BGFX_INVALID_HANDLE;
    bool m_photoReady = false;
    void RenderMapPhoto(const StarSystem& system, const Body& body);
    bool OnFile(const StarSystem& system, const Body& body) const;
    bgfx::TextureHandle m_mapTexture = BGFX_INVALID_HANDLE;
    uint16_t m_mapWidth = 0;
    uint16_t m_mapHeight = 0;
    float m_travelSendIn = 0.0f;
    uint32_t m_appliedTravels = 0;
    // The map everybody shares (PredationGameMapView.cpp): as it was last sent or applied, so a move of this player's own can
    // be told from one applied from somebody else's; this player's count of moves and when the next may go; the newest move
    // applied from each player; and who moved it last, for a moment, to say so.
    MapViewMessage m_mapShared;
    bool m_mapSharedSet = false;
    uint16_t m_mapSerial = 0;
    float m_mapSendIn = 0.0f;
    bool m_mapSendPending = false;
    std::array<int, kMaxPlayers> m_mapSerialSeen{-1, -1, -1, -1};
    int m_mapMovedBy = -1;
    float m_mapMovedFor = 0.0f;
    MapViewMessage MapSnapshot() const;
    // What CIRRA has on file of a system, in a few words.
    std::string MapRecordsText(uint64_t system);
    void ApplyMapShared(const MapViewMessage& view);
    void UpdateSharedMap(float dt);
    // What the intercom last saw of the ship's travel, for saying what has just changed.
    bool m_travelSeen = false;
    bool m_travelSeenUnderway = false;
    int m_travelSeenTarget = -1;

    // --- Multiplayer ---------------------------------------------------------------------------
    void RegisterNetCommands();
    void StopSession();
    // Runs the host or the client for one tick. Returns true when it has already stepped the local
    // player, which a client does inside prediction so the replay uses the same code path.
    bool StepSession(const PlayerInput& input, float dt);
    // Builds a body for anyone who has appeared and animates everyone from their replicated state.
    void SyncRemoteAvatars(float frameDeltaSeconds);
    void DrawNetworkPanel();
    const std::vector<RemotePlayerView>& RemotePlayers() const;
    // Brings the local player back: upright, standing, and not still wearing their own corpse.
    // Puts what is in the hands away for a climb and takes it back out at the top.
    // Footsteps, landings and where the ears are. Called once a frame.
    void UpdateSounds(float dt);

    // --- The sounds of things happening (PredationGameSounds.cpp) -------------------------------------
    static uint16_t SoundKey(const std::string& name);
    // (Both say which voice it is, for a sound that is to be moved while it plays.)
    VoiceId PlayNamed(const std::string& name, const glm::vec3& at, float gain = 1.0f, float pitch = 1.0f,
                      bool positioned = true);
    // Heard here and, when hosting, by everybody else: for the sounds nothing else already carries.
    void ShareSound(const std::string& name, const glm::vec3& at, float gain = 1.0f);
    void HearSharedSound(const WorldEventMessage& event);
    // A sound from a player: in your own head when it is yours, from their body when it is not.
    void PlayerSound(uint8_t player, const std::string& name, float gain);
    void QueueSound(float delay, const std::string& name, const glm::vec3& at, float gain, bool positioned = true);
    void PlayReloadCues(const WeaponDefinition* weapon, bool empty, float from, float to, const glm::vec3& at,
                        bool positioned, float gain, int player);
    void UpdateWorldSounds(float dt);
    void UpdateCreatureSounds(float dt);
    void UpdateAmbience(float dt);
    // The shuttle's and the ship's engines, heard running as long as they run (a loop, turned up and down).
    void UpdateEngineSounds(float dt);
    VoiceId m_shuttleEngine = kInvalidVoice;
    VoiceId m_shipEngine = kInvalidVoice;
    float m_shuttleEngineLevel = 0.0f;
    float m_shipEngineLevel = 0.0f;
    float m_shuttleEnginePace = 0.0f;
    glm::vec3 m_shuttleEngineAt{0.0f};
    // Lightning in a storm (`storm` 0 none, 1 the worst): now and then a strike somewhere round about -- its flash in a
    // few strokes, the bolt in the sky, thunder after it as long as the sound takes to come -- into m_lightningFlash and
    // m_lightningBolt for the picture (Environment::lightning, bolt).
    void UpdateLightning(float dt, float storm);
    // The tension layer: a drone that rises with the danger, your own heartbeat when you are afraid,
    // and a sting when something close turns on you.
    void UpdateTension(float dt);
    // The title's music: in over the boot cards and the title, out as a game starts.
    void UpdateMusic(float dt);
    // The front end's small sounds: the pointer finding a button, a press, a menu opening and closing.
    void MenuSounds();
    // How much of the level is between the ears and a sound there, 0 to 1, for muffling it.
    float OcclusionAt(const glm::vec3& at) const;
    VoiceId PlaySound(SoundId sound, const glm::vec3& at, float gain = 1.0f, float pitch = 1.0f,
                      bool positioned = true, bool helmet = false);
    // Reads Data/footsteps.json and the clips it names. Missing or broken leaves the synthesised
    // footstep in place rather than making the game silent underfoot.
    void LoadFootsteps(AudioEngine& audio);

    // --- Proximity voice --------------------------------------------------------------------------
    //
    // Push to talk opens the microphone, and closing it again when the key comes up is the whole
    // privacy story: the operating system indicator means what it says because nothing holds the
    // device open when nobody is speaking.
    //
    // Each speaker gets a stream in the mixer and a voice positioned where they are standing, so the
    // attenuation, the panning and the distance cut are the same machinery a footstep goes through.
    void UpdateVoice(float dt);
    // The loopback test: the microphone through the same gate, played back out of the speakers.
    void UpdateMicrophoneTest(float dt);
    void StopTalking();
    // Plays or updates a speaker's stream. `at` is where they are, in the world.
    // Plays a voice frame from where its speaker is (unless only measured: play false) and says how loud it was, its peak, 0 to 1.
    float HearVoice(uint8_t speaker, const std::vector<uint8_t>& frame, bool play = true);
    // A voice is heard by the creatures only raised (you, 2026-11-17: only loud talking): how far off, by how loud, 0 for not at all.
    static float VoiceReach(float peak);
    // One clip from the given surface, and that surface's loudness folded into `gain`.
    SoundId PickFootstep(float& gain, int surfaceIndex) const;
    // Which surface a position is standing on. The test map has a row of them; everywhere else
    // there is nothing to go on yet, so whatever the sound panel last chose stands.
    int SurfaceIndexAt(const glm::vec3& position) const;
    // The world's own ground a place is on: the site's, or the ground round the outpost the ship stands at; null for neither.
    const SiteMap* GroundHere(const glm::vec3& at) const;
    // The sound panel: master volume, what the mixer is doing, and somewhere to audition footsteps.
    // A footstep is judged in a sequence, so this can walk on the spot at a chosen cadence rather
    // than only playing one.
    void DrawSoundPanel();
    void UpdateMantleStow();
    // Whether the hands are busy with something that is not the inventory. Nothing changes hands
    // while both of them are on a ledge.
    // (Not sitting, either: nothing is taken out in a seat -- you, 2026-11-16.)
    bool HandsAreFree() const { return !m_mantleStowing && m_mySeat < 0; }
    void RespawnLocalPlayer(const glm::vec3& position);
    // The name to join or host under: whatever is in the box, trimmed, never empty.
    std::string PlayerName() const;

    Application* m_app = nullptr;
    Scene m_scene;

    PlayerController m_player;
    PlayerBody m_body;
    glm::vec3 m_spawnPoint{0.0f, 0.5f, TestMapSpec::kSpawnZ};
    // Where this frame is drawn from: the eye, the free camera, or whoever is being spectated.
    glm::vec3 m_renderEye{0.0f};
    // And which way the picture looks: where the ears face.
    glm::vec3 m_renderForward{0.0f, 0.0f, -1.0f};
    // How far out in the open air that eye is, 0 under a roof to 1 outside: eased across a doorway, not switched, with where
    // it was last frame to tell a step from a cut.
    float m_eyeOutdoors = 1.0f;
    glm::vec3 m_eyeOutdoorsAt{0.0f};

    ItemDatabase m_items;
    ItemIcons m_itemIcons;
    Inventory m_inventory;
    static constexpr int kBeltSlots = 6; // (and the Webbing upgrade's one or two more: FitBelt)

    // The weapon simulation is deliberately separate from the controller. It is a pure function of
    // state, input and time, which is what lets a client run it the instant the trigger goes down
    // and a host run the identical code to decide what the round hit.
    WeaponDatabase m_weaponData;
    WeaponState m_weapon;
    std::vector<FireEvent> m_shots;
    // Where the last few rounds went, purely so they can be drawn. Never read by the simulation.
    struct Tracer
    {
        // Where the round is drawn from: the muzzle, so it looks like it came out of the gun.
        glm::vec3 from{0.0f};
        // Where it was really traced from: the eye, so the crosshair tells the truth. The two
        // differ by most of an arm's length, which is why the debug view draws both. For somebody
        // else's round this is the muzzle as well, because their eye never crosses the wire.
        glm::vec3 origin{0.0f};
        glm::vec3 to{0.0f};
        bool hit = false;
        // Which way the surface it hit faces, so the hole can be laid flat on it.
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        float age = 0.0f;
        // Whether what it struck was a fixed surface. A round that stops in a person leaves no
        // hole: they walk away and it would hang in the air where they were standing.
        bool surface = false;
        // What it struck, so a mark left on something that moves can move with it. Invalid when the
        // round landed on the level itself, which needs no following.
        BodyHandle body;
        // Set once the round has arrived and its hole has been placed, so it is placed once rather
        // than every frame for as long as the tracer lives.
        bool marked = false;
        // Where on the body it struck, in that body's own frame at the moment of the shot.
        //
        // The hole goes down when the drawn round arrives, which is a few frames after the shot was
        // resolved -- and the shove from the hit is applied at once. A ball struck by a round has
        // already rolled away by the time its hole is placed, and a hole placed at the world point
        // where the ball used to be hangs beside it for the rest of its life. Kept in the body's
        // frame, the point goes wherever the body went.
        bool anchored = false;
        glm::vec3 localTo{0.0f};
        glm::vec3 localNormal{0.0f, 1.0f, 0.0f};
    };
    // Records where a tracer's round struck in the frame of the body it struck, if that body moves.
    // Called as a tracer is made, before anything has had a chance to shove the body.
    void AnchorTracer(Tracer& tracer) const;
    std::vector<Tracer> m_tracers;
    // Heard where a round landed: stone and steel, or flesh.
    void PlayImpact(const Tracer& tracer);

    // Bullet holes, as a ring of entities that are moved rather than created and destroyed.
    //
    // A hole is a mark on a wall and it should stay there: an impact that flashes and vanishes says
    // a round arrived, and a hole says a round arrived and where, which is the thing a player reads
    // a room with. Fixed count because they must not grow without limit over a long match -- the
    // oldest is reused, so a wall somebody empties a magazine into keeps the last of them.
    static constexpr size_t kMaxBulletHoles = 96;
    std::vector<Entity> m_bulletHoles;
    // What each hole is stuck to, and where on it.
    //
    // A hole on a wall never moves, and for a long time every hole was treated that way. Shoot a
    // crate or a dropped weapon and the mark stayed at the point in the world where the round
    // arrived while the thing it hit slid out from under it -- a black disc hanging in the air. So a
    // hole now remembers the body it landed on and where it sits in that body's own frame, and rides
    // it. An invalid handle means it landed on the level itself and needs no further thought.
    struct HoleAttachment
    {
        BodyHandle body;
        glm::vec3 localPosition{0.0f};
        glm::quat localRotation{1.0f, 0.0f, 0.0f, 0.0f};
    };
    std::vector<HoleAttachment> m_bulletHoleAttachments;
    size_t m_nextBulletHole = 0;
    // The crater every hole starts from, and one mesh per slot in the ring.
    //
    // One shared mesh used to do for all of them, because every hole was the same flat disc. A hole
    // that wraps what it landed on is a different shape on every surface, so each slot owns its own
    // and it is rewritten when the slot is reused -- sixty-one vertices, a few times a second at
    // most, against a ring that never grows.
    MeshData m_bulletHoleShape;
    std::vector<MeshHandle> m_bulletHoleMeshes;
    void PlaceBulletHole(const glm::vec3& at, const glm::vec3& normal, BodyHandle on = {});
    void ClearBulletHoles();
    void FollowBulletHoles();
    InteractionSystem m_interactions;
    WorldObjects m_world;
    // -1 when not hidden. While hidden the player holds still inside the locker.
    // What is carried in the hand when it is not a weapon.
    ItemId m_heldItem = kInvalidItem;

    // --- Using what is in the hand (PredationGameItems.cpp) -------------------------------------
    //
    // Fire, with an item in the hand rather than a weapon, uses it: a medical kit patches you up, a
    // battery goes into the torch, a keycard opens a locked door, a flare is struck and then thrown,
    // and a sample container is turned over and looked at. Each use takes a while and moves the hand,
    // which everybody sees; what it does is the host's to decide.
    struct ItemUseState
    {
        bool active = false;
        ItemId item = kInvalidItem;
        bool second = false;   // the second half of a use: a lit flare being thrown
        bool released = false; // the flare has left the hand
        float time = 0.0f;
        float seconds = 1.0f;
        uint8_t target = 0xFF; // who is being patched up, 0xFF for yourself
        uint8_t door = 0xFF;   // which door is being opened
    };
    ItemUseState m_itemUse;
    void UpdateItemUse(float dt);
    void StartItemUse(const ItemDefinition& item);
    void FinishItemUse();
    void StopItemUse();
    // The host deciding what a use did, for anybody: patching somebody up, opening a door, a flare
    // lit or thrown, one of something used up.
    void HandleItemUse(uint8_t player, const ItemUseMessage& use);
    void ApplyHeal(uint8_t user, uint8_t target, float amount);
    void UnlockDoor(int door, uint8_t player);
    void OnItemUsedEvent(const WorldEventMessage& event);
    void TellItemUse(uint8_t phase, const ItemDefinition& item, float amount = 0.0f);
    // Other people's uses in progress, for their hands, and who is holding a lit flare and for how long.
    struct RemoteUse
    {
        ItemId item = kInvalidItem;
        bool second = false;
        float time = 0.0f;
        float seconds = 1.0f;
    };
    std::map<uint8_t, RemoteUse> m_remoteUses;
    std::map<uint8_t, float> m_flareHeldBy;
    void UpdateRemoteItemUse(RemoteAvatar& avatar, uint8_t id, float dt);
    // The torch's cell: 1 full, 0 flat. It runs down while the torch is on, dims as it goes, and a
    // battery fills it again.
    float m_torchCharge = 1.0f;
    // This time down, the host's: how long since the shuttle landed, whether a shot has been fired, whether anybody has been hurt.
    float m_downFor = 0.0f;
    bool m_downShot = false;
    bool m_downHurt = false;
    float TorchStrength() const;
    // Seconds left on the flare burning in this player's own hand, 0 when there is none.
    float m_flareBurn = 0.0f;
    // And the slot it was struck from: whichever is in the hand when it goes, it is that one that is used up.
    int m_flareSlot = -1;
    // Flares burning where they were thrown, on every machine.
    struct BurningFlare
    {
        Entity entity;
        BodyHandle body;
        float burn = 0.0f;
        float spent = 0.0f;
        float noiseIn = 0.8f;
        VoiceId hiss = kInvalidVoice;
    };
    std::vector<BurningFlare> m_burningFlares;
    MeshHandle m_flareMesh;
    void ThrowFlare(uint8_t player, const glm::vec3& from, const glm::vec3& velocity, float burn, bool announce);
    void UpdateFlares(float dt);
    void ClearFlares();
    void GatherItemLights(std::vector<PunctualLight>& lights) const;
    // How lit a point is by flares, burning or held, 0 to 1: what a creature sees by.
    float FlareLightAt(const glm::vec3& point) const;
    int m_hidingSpot = -1;
    bool m_inventoryOpen = false;
    // What the hotbar last named over itself, and for how much longer (the name shown on picking something out).
    int m_namedSlot = -2;
    ItemId m_namedItem = kInvalidItem;
    float m_namedFor = 0.0f;

    // First person for play, third person for watching the body animate, fly to inspect the level.
    enum class CameraMode : uint8_t
    {
        FirstPerson,
        ThirdPerson,
        Fly
    };
    CameraMode m_cameraMode = CameraMode::FirstPerson;
    float m_thirdPersonDistance = 3.2f;
    // Where the body was last posed from (PlayerView::renderPosition): the third-person camera is placed before the body is
    // posed for the frame, so it frames last frame's pose moved on by as far as the body has moved since -- not a frame behind.
    glm::vec3 m_bodyPosedAt{0.0f};
    // Third-person orbit, applied on top of the look angles. Holding the look button turns the
    // camera around the character without turning the character, so the animation can be inspected
    // from any side.
    float m_orbitYaw = 0.0f;
    float m_orbitPitch = 0.0f;

    void SetCameraMode(CameraMode mode);
    const char* CameraModeName() const;

    FlyCamera m_camera;

    // The model and animation editor. It runs inside the game so that what is built in it is drawn
    // by the same renderer and the same shader the world uses.
    ModelEditor m_editor;

    // Mouse capture has exactly one owner. `m_wantMouseCaptured` is the player's intent, toggled by
    // Escape and by clicking back into the world. The effective state additionally requires window
    // focus and that no debug UI is using the pointer, so the console and the tuning panels are
    // always reachable.
    bool m_wantMouseCaptured = true;
    bool m_mouseCaptured = false;
    bool m_windowFocused = true;
    // The first motion event after relative mode is enabled can carry the whole distance from
    // wherever the cursor was, which would snap the view. Swallow one frame of delta.
    bool m_discardNextMouseDelta = false;

    // Look angles are sampled every frame, outside the fixed tick, so aiming is never limited by
    // the simulation rate.
    float m_lookYaw = 0.0f;
    float m_lookPitch = 0.0f;

    // Latched between frames so a press that happens between two ticks is never dropped.
    bool m_jumpLatch = false;
    bool m_crouchPressLatch = false;
    bool m_pronePressLatch = false;
    // Debug stance override, so stances can be inspected without holding a key.
    glm::vec2 m_debugMove{0.0f};
    // feet_check: seconds left to watch the feet, and what they did while the player stood still.
    float m_feetCheckLeft = 0.0f;
    float m_feetCheckMoved = 0.0f;
    float m_feetCheckRose = 0.0f;
    float m_feetCheckStill = 0.0f;
    bool m_feetCheckHad = false;
    float m_feetCheckEye = 0.0f;
    float m_feetCheckEyeJump = 0.0f;
    glm::vec3 m_feetCheckLast[2]{};
    // A reload request holds for a moment rather than a single tick, so pressing it while the
    // trigger is down or mid-shot still reloads as soon as the weapon can accept it.
    int m_reloadLatch = 0;
    // A fire press seen by the frame, held until the next fixed tick has used it.
    bool m_firePressLatch = false;
    // Console-driven trigger, so firing can be exercised in a headless capture.
    int m_debugTriggerTicks = 0;
    // Visual recoil: one on the frame a round leaves, decaying away. Separate from the weapon's own
    // recoil, which moves the aim; this only moves the model.
    float m_weaponKick = 0.0f;
    // Runs 0 to 1 as a weapon is brought up. Reset whenever what is held changes, so swapping is a
    // movement rather than one model being substituted for another.
    float m_weaponDraw = 1.0f;
    // How far a weapon in the hands has been put away: 1 while it is out, 0 once it has gone. A
    // swap waits for this to run down, so an authored unequip has a moment to happen in.
    float m_weaponHolster = 1.0f;
    // The last frame's length, for presentation timers that live outside the fixed tick.
    float m_lastFrameSeconds = 1.0f / 60.0f;
    // Which inventory slot the equipped weapon's magazine belongs to, so it can be put back there
    // when something else comes out. Inventory::kNoSlot when nothing is in hand.
    int m_ammoSlot = -1;
    // Console-driven aim, so the sighted hold can be inspected in a headless capture.
    bool m_debugAim = false;
    // True only while the right button is held in the editor, which is when the mouse belongs to the
    // camera rather than to the panels.
    bool m_editorLooking = false;
    bool m_forceCrouch = false;
    bool m_forceProne = false;
    // A lean held from the console, for testing without a keyboard. Off unless `lean` set it.
    bool m_forceLeanOn = false;
    float m_forceLean = 0.0f;
    bool m_crouchToggleState = false;
    bool m_toggleSwimming = false; // swimming as the toggles were last read back (they are let go of out of the water)
    bool m_proneToggleState = false;
    bool m_sprintToggleState = false;

    // Another player's body on this machine. It is driven entirely from replicated state through
    // the same procedural animation the local body uses, so a remote player walks, crouches and
    // leans the way the local one does without any of it being sent: only where they are and what
    // they are doing crosses the wire.
    struct RemoteAvatar
    {
        uint8_t id = 0xFF;
        // Hidden while a cinematic has the picture and they are not sitting in the shuttle (UpdateCinematic).
        bool cineHidden = false;
        PlayerBody body;
        PlayerState state;
        PlayerView view;
        bool built = false;
        bool collapsed = false;
        uint8_t heldItem = 0xFF; // 0xFF forces the first sync to put something in their hands
        // Firing is an event, not a state: the snapshot cannot carry it, because the frame a shot
        // was fired on is usually not a frame a snapshot went out on. The shot event sets this to
        // one and it decays the same way the local one does, which is what makes somebody else's
        // weapon flash and recoil instead of firing silently.
        float weaponKick = 0.0f;
        // Whether their torch is lit, straight off the wire, so the light it throws is in this
        // machine.s scene too. See where the environment lights are chosen.
        bool torchOn = false;
        // Raised the moment something arrives in their hands, so a remote weapon is brought up
        // rather than appearing already shouldered.
        float weaponDraw = 1.0f;
        // Where their body is actually drawn, eased towards where the wire says they are.
        //
        // On the host, everyone else's published position is rebuilt once per simulation tick while
        // the screen draws whenever it likes, so an avatar taken straight from it moves in steps.
        // From inside their head, spectating, those steps are the camera jumping back and forth; the
        // body they are attached to smears with them, which is the double image.
        glm::vec3 drawn{0.0f};
        bool drawnValid = false;
        // And where they are looking, eased the same way and for the same reason: on the host the
        // published angles step once a tick, which from inside their head is the view jumping.
        float lookYaw = 0.0f;
        float lookPitch = 0.0f;
        bool lookValid = false;
        // Where their last climb ended and how far through it was.
        //
        // The snapshot only carries these while somebody is climbing, and the hands go on fading
        // off the ledge for a moment after they stop: reading the wire's zero during that fade
        // pulled their weapon towards the world origin at full strength and then let it snap back,
        // which is the gun everyone saw fly away from a player pulling themselves over a wall.
        glm::vec3 mantleEdge{0.0f};
        float mantlePhase = 0.0f;
        // Their walk cycle last frame, for their footsteps.
        float lastStridePhase = 0.0f;
    };
    Screen m_screen = Screen::Title;
    bool m_paused = false;
    // Whether the settings panel is showing, on whichever screen is up. One flag, because only one
    // of those screens is ever on at a time.
    bool m_settingsOpen = false;
    // A settings tab asked for from outside, pushed into the tab bar once. Empty when none is.
    std::string m_settingsTab;
    // Which page of the menu is showing. There used to be four, one per way of reaching a game,
    // and the player had to know which of them their situation was before they could look at
    // anything. Now there are two: a list of games, and the page for making one.
    enum class TitlePage : uint8_t
    {
        Root,
        Browse,        // joining somebody else's game
        NewCampaign,   // beginning one, and hosting it
        LoadCampaign   // carrying one on, and hosting it
    };
    TitlePage m_titlePage = TitlePage::Root;
    // The title's first choice: on your own, or with others -- the game then opened to them the moment it starts (friends join
    // with its code, shown in the pause menu, or from the same network).
    enum class TitleMode : uint8_t
    {
        Choose,
        Solo,
        Multiplayer
    };
    TitleMode m_titleMode = TitleMode::Choose;
    bool m_openWhenPlaying = false;
    // Finding games on this network, and the beacon that puts this machine in everybody else's
    // list while it is hosting one.
    LanListener m_browser;
    LanBeacon m_beacon;
    // This machine's lobby: the host's registration and introductions, or a guest's way in.
    LobbyClient m_lobby;
    // A guest's transport while it is still finding the host, before the game has it. The lobby
    // server has seen this socket and the holes are punched for it, so it is this one the game
    // connects over, not a new one.
    std::unique_ptr<Transport> m_joinTransport;
    // What this machine's game is called in the list on other machines on this network, and to whoever
    // joins it by its code.
    char m_lobbyName[24] = "";
    // Which games on the network have already been mentioned in the log, so appearing and going
    // are each said once rather than every frame.
    std::vector<std::string> m_seenOnLan;
    // Asks the router to let people straight in, as one more way to reach a host whose router
    // cannot be punched through. Best effort and silent: the code is the way in either way.
    PortMapper m_ports;
    bool m_portsAnnounced = false;
    // The host is in the lobby, waiting for everybody, and has not started the game.
    bool m_inLobby = false;
    bool m_micTest = false;
    // Whether the microphone.s output is actually leaving this machine this frame, as opposed to the
    // microphone merely being open. The two are different whenever the gate is shut, and the
    // difference is the thing somebody setting a threshold needs to see.
    // Whether anything has gone out recently, rather than whether anything went out this frame.
    //
    // A voice frame is twenty milliseconds and the game draws at two hundred a second, so a packet
    // leaves on about one frame in twelve. Read per frame, the label under the meter said "sending"
    // for one frame and "open, gate shut" for eleven, which at that rate is not a flicker anybody
    // resolves as a flicker -- it reads as two different labels drawn on top of each other, both
    // half faded. That is what "I can see the text under it fade and see 2 text at once" was.
    //
    // Held for a fifth of a second after the last packet, which is longer than the gap between them
    // and far shorter than anybody's idea of "just now".
    float m_voiceSendingFor = 0.0f;
    bool m_voiceSending = false;
    // Which action is waiting for a key, empty when none is. A name rather than an index, so it
    // cannot go stale if the list is reordered.
    std::string m_rebinding;
    StreamId m_micTestStream = kInvalidStream;
    float m_micTestLevel = 4.0f;
    bool m_torchOn = false;

    // What was pasted into the join box: a lobby code, or an address for a game on this network.
    char m_joinInput[1400] = "";
    // Frames left before a deferred hold report. Commands from --exec all run before the first
    // frame, when nothing is equipped, so a report taken then is about an empty hand.
    int m_holdReportIn = 0;
    float m_titleClock = 0.0f;
    float m_titleStep = 0.0f; // the title camera's even step (UpdateTitleCamera)
    float m_titleShownFor = 0.0f; // seconds since the title's own things began to fade in, after the boot cards
    // Which way round the ship the title's camera looks from, on average.
    static constexpr float kTitleAngle = 0.6f;
    // The boot screen shown once, when the game starts, and the title's "press any key", which the menu waits behind.
    float m_bootClock = 0.0f;
    bool m_bootDone = false;
    bool m_titleAwake = false;
    bool m_bootForced = false; // the boot command: shown even in a scripted run
    int m_bootCard = 0;        // which of its cards is up
    bool DrawBootScreen();
    void DrawTitleSplash();
    // The title's own menu: the name, and a few words to choose between, drawn over the planet rather than in a box.
    void DrawTitleMenu();
    // How far each of its entries has come up under the pointer, 0 to 1, for easing it in and out.
    std::map<std::string, float> m_titleHover;
    std::string m_titleHoveredEntry; // the entry the pointer is on, for its hover sound
    // Kept between visits to the menu so rejoining the same friend does not mean typing the address
    // again. Sized for an address and a port; anything longer is not an address.
    char m_joinAddress[64] = "127.0.0.1";
    int m_joinPort = kDefaultPort;
    int m_hostPort = kDefaultPort;
    // What other players see this one called. Short on purpose: a player list is a narrow panel.
    char m_playerName[24] = "operator";
    std::string m_titleStatus;

    SessionMode m_sessionMode = SessionMode::Offline;
    NetHost m_host;
    // The water there is to swim in where the player is (WaterQuery), the site's; and whether it is set for a site.
    WaterQuery m_swimWater;
    bool m_swimWaterSet = false;
    // The sea's waves at the site, as its wind and weather raise them, and their clock (the campaign's, an hour round).
    Waves m_seaWaves;
    float m_waveClock = 0.0f;
    void UpdateWater();
    // How far under the water the eye is, 0 to 1 (just under: all of it): the picture murky and the sound dull while it is.
    float m_underwater = 0.0f;
    // The picture's under water, apart from the head's (m_underwater: breath, what is heard): only once the whole lens is under the
    // surface; at it, the picture is the air's, with the water's line across it where the surface stands at the eye (post.waterline)
    // -- a wave passing the eye washes up across the view, not the whole picture flipping under and back (you, 2026-11-17).
    float m_viewUnder = 0.0f;
    float m_wetLens = 0.0f; // water on the visor: all of it coming up out of the water, running off over a few seconds
    glm::vec4 m_waterline{0.0f}; // x = the surface over the eye; yz = how it slopes (x, z); w = 1 at the surface, 0 away from it
    // And whether it is in a dry room of a building on the sea's floor: the sea round it, behind everything, and no sky.
    bool m_eyeSealed = false;
    // Where the site's own doors begin among the world's (WorldObjects::Doors): its lockouts' doors are counted from there (UpdateLockouts).
    size_t m_facilityDoorsFirst = 0;
    // How full of the sea each of the site's lockouts is now, from its doors -- open to the sea, open to the building, or cycling.
    void UpdateLockouts(float dt);
    // The door of an airlock behind whoever is in it, shut by itself once they are all clear of it (the host's, shared as any door is).
    void UpdateAirlocks(float dt);
    std::vector<float> m_airlockHeld; // how long each of the site's airlocks has had somebody in it clear of its open door
    std::vector<uint8_t> m_airlockOpen; // how each airlock's open door was opened: 0 shut, 1 from outside (coming in), 2 from inside
    int m_debugCompanion = 0; // sky_companion: 0 as the system has it, 1 a close pair's second sun, 2 a far one's
    // The site's water's own colour, deep, and how clear it is (metres to see a third of the way down): a sea blue-green and
    // clear, a lake browner, a jungle's murky, acid thick.
    void SiteWaterLook(glm::vec3& tint, float& clarity) const;
    // How far the day reaches down through the site's water (Environment::waterReach): the sea's far, a lake's a couple of metres.
    float SiteLightReach() const;
    // Under water, the flecks of what the water carries round the eye, drifting, caught in the torch's beam (as weather is drawn).
    void MarineSnow(std::vector<Sprite>& out) const;
    NetClient m_client;
    std::vector<std::unique_ptr<RemoteAvatar>> m_avatars;
    uint32_t m_networkTick = 0;
    // Which way the blow that killed the local player came from, so the body goes down that way.
    float m_worldStateTimer = 0.0f;
    glm::vec3 m_deathImpulse{0.0f};
    float m_respawnTimer = 0.0f;
    std::map<uint8_t, float> m_remoteRespawnTimers;
    // Dead, the drone this player drives; how long until it arrives (below zero: not counting); and
    // whether this death is for the rest of the deployment.
    SupportDrone m_supportDrone;
    float m_droneArrivesIn = -1.0f;
    bool m_deadForGood = false;
    // In a drone by the `drone` command: nothing ends because this player is down.
    bool m_playingDrone = false;
    // Everybody else's drones, where their machines say they are.
    std::map<uint8_t, SupportDrone> m_remoteDrones;
    // The host's: how long before each drone can be swiped at again, and where each was last heard.
    std::map<uint8_t, float> m_droneSwatCooldown;
    std::map<uint8_t, glm::vec3> m_droneHeardAt;
    // How long everybody has been down for good, and, on every machine, how long until they are back.
    float m_wipeTimer = 0.0f;
    float m_everybodyDownFor = 0.0f;
    // The mission: its plan, how it stands, and its things in the world. The host sends how it stands every half second
    // while something is counting (m_missionSendIn), and the terminal is heard working now and then.
    MissionPlan m_missionPlan;
    // What the mission is for, step by step, as data (Assets/Data/missions.json), and that laid over this one: what the
    // objective shows (DrawMissionHud).
    Objectives::Library m_objectiveLibrary;
    Objectives::Graph m_objectives;
    MissionState m_mission;
    MissionProps m_missionProps;
    // A survey set up by hand (Phase 6; PredationGameSurvey.cpp): its markers into their crate in the shuttle, a marker planted or
    // one of its controls worked (on the host), its markers knocked over and pinging, and how they stand told to everybody.
    void PutMarkersInShuttle();
    bool PerformSurveyInteraction(int index, uint8_t player);
    void UpdateSurvey(float dt);
    void BroadcastSurvey(bool quiet, int player);
    void ApplySurveyEvent(const WorldEventMessage& event);
    // Something a player carries used up in the world (a marker planted, a board fitted, a copy unit connected): out of their hands --
    // here, or told to their machine (WorldEventKind::ItemSpent). And one of something out of this player's own.
    void SpendItem(uint8_t player, ItemId item);
    void RemoveOne(ItemId item);
    // A server rack's drive bay worked (Phase 6; PredationGameRack.cpp): on the host; and the copy unit put in the shuttle.
    bool PerformRackInteraction(int control, uint8_t player);
    void PutCopyUnitInShuttle();
    // Something the work wants, lying in its place in the shuttle's crate until it is taken.
    void PutInCrate(ItemId item, size_t slot);
    void LieInCrate(int pickup, size_t slot);
    // A plant's chain worked (Phase 6; PredationGamePlant.cpp): its filler, its pump, its valves -- on the host.
    bool PerformPlantInteraction(int control, uint8_t player);
    ItemId m_fuelItem = kInvalidItem;
    // A beacon and samples (Phase 6; PredationGameKinds.cpp): the beacon's place found on the land, its parts put in the crate, worked;
    // samples' core drill worked, its bit cooled and the cores in its rack kept cold (on the host).
    glm::vec3 HighGround() const;
    void PutBeaconParts();
    bool PerformBeaconInteraction(int control, uint8_t player);
    bool PerformSampleInteraction(int control, uint8_t player);
    void UpdateSamples(float dt);
    std::array<ItemId, 3> m_beaconItems{kInvalidItem, kInvalidItem, kInvalidItem};
    ItemId m_drillItem = kInvalidItem;
    float m_drillCoolIn = 0.0f;
    ItemId m_boardItem = kInvalidItem;
    ItemId m_copyItem = kInvalidItem;
    uint8_t DealGround();
    // How many of something are aboard the shuttle: carried by those aboard (`aboard`, a bit a player) or lying in it.
    int CountAboard(ItemId item, uint8_t aboard) const;
    ItemId m_markerItem = kInvalidItem;
    uint64_t m_surveyDice = 0x2545F4914F6CDD1Dull;
    float m_surveyPingIn = 0.0f;
    float m_surveySendIn = 0.0f;
    MissionState m_surveySent;
    // Up close to a mission device (FIX 306): which, how far the camera has come up to it (0 to 1), whether it is on its way
    // back, and how long there has been nothing left to do at it.
    MissionProps::Device m_device = MissionProps::Device::None;
    std::array<uint8_t, 32> m_deviceHolder{}; // by MissionProps::Device: who is at it, plus one; 0 nobody
    int m_deviceStowedSlot = -1;
    // The host: who of the others it holds in a seat, and where they get up from it (FIX 760).
    float m_hostBudget = -1.0f; // a client: the host's complication budget for the site's mission (FIX 765)
    bool m_hostBudgetSet = false;
    float m_torchNear = 0.0f;
    Entity m_promptEntity;     // what the interaction prompt is on, and how far it has eased in (FIX 770)
    float m_promptShown = 0.0f; // how far off what the torch lights is, eased (FIX 764)
    std::array<bool, kMaxPlayers> m_seatPinned{};
    std::array<glm::vec3, kMaxPlayers> m_seatPinnedAt{};              // what was in the hand going up to one: back in it after
    float m_deviceBlend = 0.0f;
    float m_deviceOpenFor = 0.0f;
    std::map<uint16_t, float> m_hurtCryAt; // when each creature may cry out again, hurt (FIX 802)
    bool m_worldHeld = false;
    // How many more samples the ship's hold takes (its upgrade, Phase 8).
    int HoldRoom() const; // paused alone: the world's simulation, sounds and clocks held (FIX 800)
    // The time a frame moves the world on by: none while it is held.
    float WorldSeconds(float seconds) const { return m_worldHeld ? 0.0f : seconds; } // seconds a locked terminal's code has been looked for (its hint: FIX 797) // seconds since it was come up to (its controls shown glowing at first: FIX 792)
    bool m_deviceLeaving = false;
    float m_deviceDoneFor = 0.0f;
    // Contracts' rules (Assets/Data/contracts.json) and the host's dice for them; the ship's terminal -- its screen, the page
    // everybody sees, and what is under this player's pointer on it.
    Contracts::Rules m_contractRules;
    uint64_t m_contractDice = 0x9E3779B97F4A7C15ull;
    ShipTerminal m_shipTerminal;
    ShipTerminal::View m_terminalView;
    TextureHandle m_terminalTexture;
    Entity m_terminalFrame;
    Entity m_terminalScreen;
    bool m_terminalDirty = true;
    bool m_terminalMine = false; // somebody here is at it: awake
    float m_terminalRedrawIn = 0.0f;
    glm::ivec2 m_terminalHover{-1, -1};
    // What the screens show turning, by what it is, made the first time it is looked at (PredationGamePictures.cpp).
    std::map<std::string, std::unique_ptr<ScreenModel>> m_screenPictures;
    const ScreenModel* ScreenPicture(const std::string& what);
    std::vector<Stand> m_stands;
    std::string m_standsFor; // the ship and her modules the benches were last placed for
    Lifts m_lifts;
    // Who is in each lift's car while it goes; and each one's phase as last seen, to
    // hear its doors whatever started them.
    struct LiftRider
    {
        uint8_t player = 0;
    };
    std::vector<std::vector<LiftRider>> m_liftRiders;
    std::vector<LiftState::Phase> m_liftPhases;
    float m_missionSendIn = 0.0f;
    float m_missionHumIn = 0.0f;
    // Once it is over: how long the result has been on screen.
    float m_missionOverFor = 0.0f;
    // And whether the shuttle has docked since: the result is shown only then, back aboard (you, 2026-11-12), not on the way up.
    bool m_missionDocked = false;
    // Somebody here has tried the terminal without power, so the objective says what to do about it.
    bool m_missionFoundNoPower = false;
    // Up close to a device: what the tester reads off the part under the pointer, and a line about something wanted (a tool), with
    // how long it stays up.
    std::string m_testerReading;
    std::string m_deviceNote;
    float m_deviceNoteFor = 0.0f;
    // The note by a locked terminal read (FIX 824): what it says is kept under the objective from then on.
    bool m_hintRead = false;
    // The held devices' screens, one for each player holding one -- theirs as well as ours, so everybody sees what is
    // on everybody's: the texture it is painted into, its next beep, and when it was last painted, and with what.
    struct DeviceScreen
    {
        TextureHandle texture;
        float beepIn = 0.0f;
        float beepAt = -10.0f;
        float drawnAt = -10.0f;
        std::string device;
    };
    float m_deviceClock = 0.0f;
    std::map<uint8_t, DeviceScreen> m_deviceScreens;
    // What sites are called, and what the ship's intercom says (Assets/Data/sites.json, intercom.json).
    SiteNames m_siteNames;
    IntercomLines m_intercom;
    // Whether this player was at the site last tick, which is what arriving is noticed by.
    bool m_wasAtSite = false;
    // The line the intercom is saying: its subtitle and how long it stays; and the moments waiting to be said, with
    // how long until each is.
    std::string m_subtitle;
    float m_subtitleLeft = 0.0f;
    std::vector<std::pair<std::string, float>> m_intercomQueue;
    // How the mission stood last tick, for noticing what has just happened.
    MissionState m_missionSeen;
    bool m_foundNoPowerSeen = false;
    // The deployment console in the briefing room.
    Entity m_deployConsole;
    std::array<Entity, 2> m_briefingPlay; // the briefing room's screens, pressed to play what is in
    // The loadout locker's screen, and the kit being chosen on it while it is open.
    Entity m_loadoutScreen;
    TextureHandle m_loadoutTexture;
    std::string m_loadoutFrontKey; // what the locker's front last showed (redrawn when it changes: FIX 813)
    void DrawLoadoutFront();
    bool m_loadoutOpen = false;
    Loadout m_loadoutChoice;
    std::map<int, float> m_stowSince; // a pickup's index: how long nobody has been near it, aboard
    // Orders: how they stand, for which site, and (the host's) when the next come in; the briefing's place, its script,
    // what it says about the site and when; and the two screens it plays on.
    OrderState m_order = OrderState::None;
    uint16_t m_orderSite = 0;
    uint16_t m_orderHeard = 0;
    float m_orderClock = 0.0f;
    float m_briefingAt = 0.0f;
    size_t m_briefingCue = 0;
    BriefingScript m_briefingScript;
    BriefingFacts m_briefingFacts;
    BriefingTimeline m_briefingTimeline;
    SitePlan m_briefingPlan;
    uint16_t m_briefingFor = 0;
    Entity m_briefingScreens[2];
    TextureHandle m_briefingTextures[2];
    std::array<float, 3> m_briefingDrawnAt{-10.0f, -10.0f, -10.0f}; // the two briefing screens, and the helm's
    // Snow, at a site, round whoever is looking; and sparks, chips and sprays where things happen.
    Weather m_weather;
    // The prints left walking over soft ground at a site (UpdateWorldSounds lays them with the steps).
    Footprints m_footprints;
    // Water thrown up by feet and strokes (Splashes), drawn with the weather.
    Splashes m_splashes;
    double m_splashClock = 0.0; // when strokes were last looked at, for their beat
    double m_exhaleAt = 0.0;    // when the suit next lets its breath out, under water
    // Who was swimming when last looked at, by player id: going into the water is a splash, heard.
    std::map<int, bool> m_wasSwimming;
    float m_underwaterBefore = 0.0f; // (and the eye under it, last frame: coming up is heard)
    std::vector<float> m_airlockWas; // each door's WorldObjects::Door::openIn last frame: an airlock starting and ending its cycle is heard
    // Rings on the water from what moves in it -- a step, a stroke, somebody wading through it (WaterRenderer::Look::ripples):
    // where, when (the campaign's clock) and how hard. Gone after a few seconds.
    struct Ripple
    {
        glm::vec2 at{0.0f};
        double born = 0.0;
        float strength = 0.0f;
    };
    std::vector<Ripple> m_ripples;
    void AddRipple(const glm::vec3& at, float strength, float after = 0.0f); // (`after`: so many seconds from now, a drop still falling)
    // The nearest of them to the eye, as the water draws them.
    std::vector<glm::vec4> RipplesNear(const glm::vec3& eye) const;
    Particles m_particles;
    // A burst at `at`, the ground under it found for them to land on.
    void Burst(const glm::vec3& at, const glm::vec3& direction, int count, const ParticleLook& look);
    // Cinematics: those there are, by name; the one playing; the picture being handed back to the player's eyes after
    // one (the last picture, and how long is left of the handing back); the field of view and far plane it wants this
    // frame (0 for the game's own); and whether the debugging panel is up.
    std::map<std::string, Cinematic> m_cinematics;
    CinematicPlayer m_cine;
    CameraState m_cineHandBackFrom;
    float m_cineHandBack = 0.0f;
    float m_cineHandBackTotal = 1.0f;
    float m_cineFov = 0.0f;
    float m_cineFar = 0.0f;
    bool m_cineDebug = false;
    bool m_cineHolds = false;
    bool m_cineFilm = false; // PlayCinematic
    // A cinematic's sounds made at something of its own that moves (the shuttle's engines): each kept at it as it flies, for as
    // long as it sounds -- heard from it, and round those riding in it, all the way; through going from the ship to the site
    // and back too, where the next cinematic has the same thing. (Left where they began, the shuttle flew out from under them
    // and they were gone in a second.)
    struct CineVoice
    {
        VoiceId voice = kInvalidVoice;
        std::string at;
    };
    std::vector<CineVoice> m_cineVoices;
    CinematicEditor m_cineEditor;
    bool m_cineEditorLooking = false;
    // The clips each model a cinematic brings has, read once, for the editor to offer.
    std::map<std::string, std::vector<std::string>> m_cineClipNames;
    // Your own body hidden while a cinematic has the picture (a developer's: CinematicFilmed) and you are not sitting in the
    // shuttle: aboard something it is outside of.
    bool m_cineHidBodies = false;
    bool m_missionLeaving = false;
    // The lamps that go with the vehicles: which vehicle, which of its sockets, and which of the level's lights it is.
    struct VehicleLamp
    {
        std::string vehicle;
        std::string socket;
        int light = -1;
    };
    std::vector<VehicleLamp> m_vehicleLamps;
    uint32_t m_vehicleLampsOf = 0; // the level lights' generation they were put up in
    // After a cinematic that ends in black, the picture coming back up from it.
    float m_cineFadeIn = 0.0f;
    // A place's name typed out low on the picture as it is come to, over the player's own view (the world the ship has come
    // into orbit of): its lines, and how long it has been up (below 0: not yet).
    std::vector<std::string> m_placeCard;
    float m_placeCardAge = 0.0f;
    void ShowPlaceCard(std::vector<std::string> lines, float delay = 0.0f);
    // Joining a game already under way: the picture covered while the world is caught up and until the host has put us where
    // everybody is (below 0: waiting, for so many seconds at most), then uncovered (above 0: fading).
    float m_joinVeil = 0.0f;
    // Puffs a cinematic leaves in the air: exhaust, thrown snow.
    ItemId m_driveItem = kInvalidItem;
    // The optional goal's records drive (MissionPlan::extra), and whether it is still lying where it was left (for the HUD and the
    // map: nobody has picked it up yet).
    ItemId m_recordsItem = kInvalidItem;
    // Where the players are, and which way they face arriving there.
    MapChoice m_map = MapChoice::Ship;
    // GoToMap going in from the menu: EnterWorld is not starting a new game aboard, but going to that map.
    bool m_enteringMap = false;
    float m_spawnYaw = 3.14159265f;
    // Whose eyes we are watching through while dead. -1 when alive or when nobody is left.
    // What was in the hands when a climb started, and whether a climb has hold of them. kNoSlot
    // when there was nothing to put away.
    int m_mantleStowedSlot = -1;
    bool m_mantleStowing = false;
    // Every sound the game plays, looked up by name once rather than on every shot.
    struct SoundSet
    {
        SoundVariants gunshot;
        SoundVariants dryFire;
        SoundVariants reloadOut;
        SoundVariants reloadIn;
        SoundVariants step;
        SoundVariants land;
        SoundVariants door;
        SoundVariants locker;
        SoundVariants pickup;
        SoundVariants drop;
        SoundVariants hurt;
        SoundVariants death;
    };
    SoundSet m_sounds;
    // Every other folder in Assets/Audio, by its name.
    std::map<std::string, SoundVariants> m_soundBank;
    // The same names by the key a Sound event carries.
    std::map<uint16_t, std::string> m_soundKeys;
    struct QueuedSound
    {
        float at = 0.0f;
        std::string name;
        glm::vec3 position{0.0f};
        float gain = 1.0f;
        bool positioned = true;
    };
    std::vector<QueuedSound> m_queuedSounds;
    float m_soundClock = 0.0f;
    // What each other player was doing last frame, so the sounds of it changing can be made here.
    struct HeardPlayer
    {
        bool known = false;
        bool reloading = false;
        float reload = 0.0f;
        uint8_t held = 0;
        bool torch = false;
        bool grounded = true;
        float fall = 0.0f;
    };
    std::map<uint8_t, HeardPlayer> m_heardPlayers;
    // And the same for this player's own hands and lungs.
    WeaponId m_soundWeapon = kInvalidWeapon;
    bool m_soundReloading = false;
    float m_soundReload = 0.0f;
    bool m_soundGrounded = true;
    std::array<bool, kMaxPlayers> m_breathless{};  // by player: out of breath (the host keeps everybody's; a client its own)
    std::array<float, kMaxPlayers> m_breathNext{}; // and when the next breaths are heard
    bool m_dryTriggerWas = false;
    // Each creature as it was last heard: what its body was doing, how hurt, and when it next breathes.
    struct HeardCreature
    {
        bool known = false;
        RigAction action = RigAction::None;
        float health = 1.0f;
        bool alive = true;
        float breathAt = 0.0f;
        float clickAt = 0.0f;
        float voiceAt = 0.0f;
        float hurtAt = -10.0f;
        Behavior doing = Behavior::Roam;
    };
    std::map<uint8_t, HeardCreature> m_heardCreatures;
    std::vector<float> m_crateLids;
    // The level's own lamps, and the buzz of the nearest failing one.
    LevelLights m_levelLights;
    // Which doors were moving last frame: a door that has just stopped has the lamps round it drawn once more.
    std::vector<bool> m_doorWasMoving;
    bool m_wayWasMoving = false;     // the ship's way in
    float m_lightClock = 0.0f;
    // The generated facility, between the test map and the lab.
    // The mission site: its buildings, the ground between and the rock round it, from a seed.
    SiteMap m_facility;
    // The world's own ground round an outpost the ship stands at (not Kestrel, which has its own): made for each outpost while
    // the ship is there (BuildOutpostGround), the outpost's slab levelled into it.
    SiteMap m_outpostGround;
    // The outpost's buildings to go into (OutpostInteriors): stood in for once it is there, then built inside one after another, every
    // so many frames, in their order; their doors added to the world's last of all, from this one (none: SIZE_MAX); for this outpost.
    OutpostInteriors m_outpostInteriors;
    size_t m_interiorDoorsFrom = SIZE_MAX;
    FieldLook m_interiorsLook;
    int m_interiorWait = 0;
    uint32_t m_outpostGroundSeed = 0;
    std::vector<Outpost::Layout::Roof> m_outpostRoofs; // in the world (BuildOutpostGround)
    std::vector<Vents::Vent> m_outpostSmoke; // its stacks' smoke and its roofs' steam, in the world
    std::vector<Vents::Vent> m_outpostSteam;
    // Whether a point is under cover at the outpost the ship stands at: under one of its roofs, or aboard the ship, within
    // `margin` of it.
    bool UnderOutpostRoof(const glm::vec3& at, float margin) const;
    // The ship, and the site whose planet it is over (0: out in space, over none).
    ShipMap m_ship;
    uint16_t m_shipOrbiting = 0;
    // The site picked on the map, built only once the shuttle is launched for it (a frame or two into the launch, where a
    // held frame is part of the shot): built when picked, it held the map for a second under the click. 0: none waiting.
    uint16_t m_siteToBuild = 0;
    int m_siteBuildIn = 0;
    // Over the site chosen, the shuttle waiting to take everybody down.
    bool m_shipReady = false;
    // Where a cinematic's marker has sent everybody, done once the cinematic has finished its frame: a marker that starts
    // another cinematic from inside the one playing would pull that one out from under itself.
    std::optional<MapChoice> m_cineGoTo;
    // And the cinematic of getting there, played on arriving; and whether it is the shuttle coming back with the ones
    // who made it aboard.
    std::string m_cineThen;
    bool m_dockingReturn = false;
    // Whether the site's own sky is the one in the scene, so it can be put back on leaving.
    bool m_skyAtSite = false;
    bool m_skyInShip = false;
    // The most creatures alive at once this game: how many the game keeps coming back to.
    int m_creaturePeak = 0;
    int m_perfFramesLeft = 0;
    int m_perfFrames = 0;
    std::map<std::string, double> m_perfTimings;
    std::map<std::string, double> m_perfTimingsWorst;
    double m_perfHandOver = 0.0; // bgfx's own thread: handing the frame over to the card, and waiting for this one
    double m_perfHandIdle = 0.0;
    // Each group of views' time on the GPU over the report (the profiler on meanwhile: Renderer::SetProfiling).
    std::map<std::string, std::vector<float>> m_perfGpuViews; // (each frame's, for the middle one: something else on the card takes it up now and then)
    std::vector<float> m_perfFrameTimes;
    std::vector<float> m_perfGpuTimes;
    std::map<std::string, double> m_perfGpuWorst; // and the most each took in any one frame
    double m_perfGpuWorstFrame = 0.0;
    double m_perfFrameMs = 0.0;
    double m_perfWorstMs = 0.0;
    double m_perfGpuMs = 0.0;
    double m_perfDraws = 0.0;
    // The main camera's view and projection, last frame: for putting HUD text on things in the world.
    glm::mat4 m_viewProjection{1.0f};
    VoiceId m_buzz = kInvalidVoice;
    // How lit each lamp was last frame, so one failing that cuts out can be seen to spark (UpdateAmbience).
    std::vector<float> m_sparkLevels;
    // How long until a drop of water next falls from the ceiling somewhere in sight, where it is damp (UpdateAmbience).
    float m_dripIn = 3.0f;
    VoiceId m_drone = kInvalidVoice;
    VoiceId m_titleMusic = kInvalidVoice;
    float m_titleMusicLevel = 0.0f;
    float m_droneLevel = 0.0f;
    float m_heartbeatAt = 0.0f;
    // The loops that make up where you are, each faded in by how much you are there: a room, the air in
    // its ducts, the open air, the inside of a vent, near a creature's lair; and the weather -- rain, light and heavy, rain on a roof over you
    // and on the shuttle's cabin round you, a gale, a sandstorm, a blizzard -- muffled as much as a roof or a hull is between
    // you and it (`occlusion`). See UpdateAmbience.
    struct AmbienceLoop
    {
        const char* name;
        float gain;          // at full strength
        VoiceId voice = kInvalidVoice;
        float weight = 0.0f; // how much of it is heard now, eased
        float occlusion = 0.0f;
    };
    static constexpr int kAmbienceLoops = 14;
    AmbienceLoop m_ambienceLoops[kAmbienceLoops] = {{"Ambience/room_tone", 0.3f},
                                       {"Ambience/vent", 0.14f},
                                       {"Weather/wind", 0.25f},
                                       {"Ambience/vent_close", 0.32f},
                                       {"Weather/rain", 0.5f},
                                       {"Weather/rain_heavy", 0.5f},
                                       {"Weather/rain_roof", 0.38f},
                                       {"Weather/rain_cabin", 0.5f},
                                       {"Weather/gale", 0.35f},
                                       {"Weather/sandstorm", 0.4f},
                                       {"Weather/blizzard", 0.4f},
                                       {"Ambience/shore", 0.4f},
                                       {"Ambience/flood_lap", 0.5f},
                                       {"Ambience/underwater", 0.5f}};
    // Where the listener is, measured a few times a second: under a roof, in somewhere tight.
    float m_zoneProbeAt = 0.0f;
    // How much of the weather outside reaches the ears: none in a building on the sea's floor.
    float m_weatherHeard = 1.0f;
    float m_zoneIndoor = 1.0f;
    // The ears out in space, outside the ship (a cinematic's camera): no wind and no building noises out there (a cinematic's
    // own sounds still play: the engines and the ramps are what it is about).
    bool m_earInVacuum = false;
    float m_zoneTight = 0.0f;
    float m_zoneShore = 0.0f; // how near open water is, 0 to 1
    float m_zoneFlood = 0.0f; // how near the water standing in a flooded building is, 0 to 1
    float m_ambienceClock = 0.0f;
    float m_ambienceNext = 25.0f;
    bool m_menuWasPaused = false;
    int m_menuWasScreen = -1;

    // Recorded footsteps, one group of clips per surface.
    //
    // The rest of the game's sounds are synthesised from a recipe, and footsteps are where that
    // stops being enough: a footstep is a physical event with a texture. Which surface is underfoot
    // is one value for the whole world today, because the test map is one floor; when the map has
    // more than one kind of ground under it, this is what the ground will pick.
    struct FootstepSurface
    {
        std::string name;
        float gain = 1.0f;
        std::vector<SoundId> clips;
    };
    std::vector<FootstepSurface> m_footsteps;
    int m_footstepSurface = 0;
    // Which clip was used last, so the same one is not heard twice running.
    mutable SoundId m_lastFootstep = kInvalidSound;
    // Deliberately not the simulation's random source: what a footstep sounds like must never be
    // able to change where a bullet goes.
    mutable std::minstd_rand m_footstepRandom{20260914u};
    // Walking on the spot from the sound panel: seconds since the last step, and how far apart they
    // are. Zero means not walking.
    float m_footstepAudition = 0.0f;
    float m_footstepCadence = 0.55f;

    // Proximity voice. The microphone, the codec, and one stream per person talking.
    VoiceCapture m_microphone;
    VoiceCodec m_voiceCodec;
    bool m_talking = false;
    uint16_t m_voiceSequence = 0;
    float m_voiceLevel = 0.0f;
    struct Speaker
    {
        uint8_t id = 0;
        StreamId stream = kInvalidStream;
        VoiceId voice = kInvalidVoice;
        VoiceCodec codec;
        // The last sequence played, so a frame that arrives out of order can be dropped and a gap
        // can be told from a reordering. One decoder per speaker, because a codec carries the state
        // of the conversation it is decoding and two people through one would be nonsense.
        uint16_t lastSequence = 0;
        bool started = false;
        float silentFor = 0.0f;
        // How much their voice is being brought up by, eased: see OnVoiceFrame.
        float level = 4.0f;
        // Where their body was the last time we could find it. A speaker we cannot place must not be
        // played at our own head, which is the loudest place there is: see SpeakerPosition.
        glm::vec3 at{0.0f};
        bool located = false;
    };
    std::vector<std::unique_ptr<Speaker>> m_speakers;
    // Where to play a speaker from, remembering the last place we could put them.
    glm::vec3 SpeakerPosition(Speaker& speaker) const;
    // Speakers from this number up are creatures saying back what they heard: the creature's own number
    // added to it. Players are under it.
    static constexpr uint8_t kCreatureSpeaker = 32;

    // Where the walk cycle had got to last frame, so a footfall is heard as the foot passes rather
    // than on a clock of its own.
    float m_lastStridePhase = 0.0f;
    int m_spectating = -1;
    // Set when a dead player asks to watch somebody else. Consumed on the next spectator update.
    bool m_spectateNext = false;
    // Eased like your own eye height, so a watched player crouching is a sink rather than a snap.
    float m_spectateEyeHeight = 0.0f;
    bool m_localCollapsed = false;
    NetConditions m_simulatedConditions;

    std::vector<DynamicProp> m_props;
    MeshHandle m_propSphereMesh;
    MeshHandle m_propBoxMesh;
    double m_time = 0.0;
    // When the player was last told they were at the edge of how far round a site they may go.
    double m_roamToldAt = -100.0;
    // Where the player last stood in water shallow enough to wade, to be put back to from the deep.
    glm::vec3 m_lastWadable{0.0f};
    // Burns from acid or lava not yet dealt, each player's: given out a few times a second, not every frame.
    std::unordered_map<uint8_t, float> m_liquidBurns;

    // --- The suit (PredationGameSuit.cpp, Phase 9) ----------------------------------------------------------------------
    // How each player has theirs made up: mine (kept in a setting), anybody's, and put on a body.
    SuitChoice MySuit() const;
    std::string SuitCampaign() const; // which campaign a suit is made up for, as player.suit_made has it
    void SetMySuit(const SuitChoice& choice);
    SuitChoice SuitOf(uint8_t player) const;
    // What it does as it is made up (nothing, in work clothes); everybody's put to work on how they move; and on how they are sensed.
    SuitFit SuitFitOf(uint8_t player) const;
    void FitSuits();
    void SenseSuit(SensedPlayer& sensed) const;
    // Out of the work clothes a campaign begins in and into the suit, or back (only by a command: once on, it stays on).
    void PutSuitOn(bool on);
    bool SuitWorn(uint8_t player) const;
    std::map<std::string, int> SuitTiersOf(uint8_t player) const;
    void DressBody(PlayerBody& body, uint8_t player);
    // Mine told to everybody when it changes; somebody's, told to the host; and everybody's from it.
    void UpdateSuitChoices();
    void WearSuit(uint8_t player, uint64_t bits);
    void BroadcastSuits(int player = -1);
    void ApplySuitsEvent(const WorldEventMessage& event);
    // The suit against the world: what a place throws at whoever is there, and everybody's suit stepped (the harm given out by whoever
    // decides what hurts; on a client, only its own player's, for the visor and the sounds).
    SuitConditions SuitConditionsAt(const glm::vec3& at) const;
    SuitRatings SuitRatingsOf(uint8_t player) const;
    void UpdateSuits(float dt);
    void UpdateSuitSounds(float dt);
    void ShowVisor(PostProcess::Settings& post, bool throughIt);
    // The suit locker (PredationGameSuitLocker.cpp): the one aboard, its screen over a camera brought round to it, and the suit in it.
    void BuildSuitLocker();
    void OpenSuitLocker();
    void CloseSuitLocker();
    void UpdateSuitLocker(float dt);
    void SuitLockerCamera(glm::mat4& view, glm::vec3& eye);
    bool SuitLockerLamps(PunctualLight& key, PunctualLight& rim) const;
    void DrawSuitLockerPanel();
    void RegisterSuitLockerCommands();
    bool LockerOpen() const { return m_loadoutOpen || m_suitLockerOpen; }
    bool m_suitLockerOpen = false;
    float m_suitLockerBlend = 0.0f; // the camera's way to it, nought to one
    float m_suitLockerFov = 90.0f;
    float m_suitTurn = 0.0f;        // how far round the suit has been turned, radians
    enum class SuitHeld : uint8_t { Nothing, Suit, Wheel, Bright }; // what the pointer has hold of
    SuitHeld m_suitHeld = SuitHeld::Nothing;
    int m_suitPaint = 0;            // which of its colours the wheel is for (SuitChoice::Painted)
    SuitLook m_suitTried;           // as it was last shown while one is being picked, and when
    double m_suitTriedAt = 0.0;
    SuitChoice m_suitDraft;
    PlayerBody m_lockerSuit;
    bool m_workClothes = false;
    std::array<uint64_t, kMaxPlayers> m_suitBits{};
    uint64_t m_suitTold = ~0ull;
    SessionMode m_suitToldTo = SessionMode::Offline;
    std::map<uint8_t, SuitState> m_suits;
    std::map<uint8_t, float> m_suitHarm; // harm owed, given out a few at a time
    SuitConditions m_suitOutside;        // what is round this player now, and what it is doing to them
    SuitHarm m_suitOut;
    float m_suitHealthSeen = 100.0f; // a client's own health last time, to tear its suit when hurt
    float m_suitHissIn = 0.0f;
    float m_suitAlarmIn = 0.0f;
};

} // namespace pred
