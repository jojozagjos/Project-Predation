#pragma once

#include "Engine/Core/SystemInfo.h"
#include "Engine/Application.h"
#include "Engine/Core/SlicedWork.h"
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
#include "Game/Player/ViewMotion.h"
#include "Game/Player/PlayerController.h"
#include "Game/Mission/Briefing.h"
#include "Game/World/PaneBreak.h"
#include "Game/World/Particles.h"
#include "Game/World/Flames.h"
#include "Game/World/GasLeaks.h"
#include "Game/World/WeatherField.h"
#include "Game/World/Weather.h"
#include "Game/World/GroundMarks.h"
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
#include "Game/World/OutpostLife.h"
#include "Game/World/ShipMap.h"
#include "Game/World/Station.h"
#include "Game/World/HangarGate.h"
#include "Game/World/StationPort.h"
#include "Game/World/Suspension.h"
#include "Game/World/SiteMap.h"
#include "Game/World/Surfaces.h"
#include "Tools/ModelEditor/ModelEditor.h"
#include "Game/World/WorldObjects.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <atomic>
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
struct ImVec2;

namespace pred
{
struct ImageData;

// The key an action is on, as the player has it bound, for putting in a sentence
std::string KeyFor(const Input& input, const char* action);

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

// Milestone 3 game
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
    void RegisterCommands();
    void DrawDebugOverlays();
    // What F3 adds in the public build
    void DrawConnectionReadout();

    // The creature
    NavMesh m_nav;
    // Each one holds a reference to m_scene
    std::vector<std::unique_ptr<Creature>> m_creatures;
    // Sounds made since the creatures last listened
    std::vector<Noise> m_noises;
    // The shots fired since the site's wildlife last heard, whoever fired them
    std::vector<Wildlife::Shot> m_shotsHeard;
    void DisturbWildlife(float dt, float daylight, float storm);
    // A test following one of the site's flocks with the free camera (wildlife_view)
    int m_wildlifeFollow = -1;
    float m_wildlifeFollowMetres = 10.0f;
    float m_creatureClock = 0.0f;
    bool m_showBrain = false;
    int m_inspectedCreature = 0;
    bool m_inspectGiant = false;
    float m_brainSpan = 20.0f; // how far the mind map reaches
    // The inspector
    bool m_brainFollowNearest = false;
    char m_brainFilter[64] = {};
    std::string m_brainTab;
    std::map<int, float> m_lastVoiceNoise;
    // What the creatures have heard people say, on the host, and what they are saying back now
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
    void StartMimicry(const Creature& creature, int player);
    void UpdateMimicry(float dt);
    // The buildings' power, and what creatures carry off (PredationGamePower.cpp)
    struct PowerSwitch
    {
        int building = -1;
        std::vector<int> circuits;
        glm::vec3 at{0.0f};
        float yaw = 0.0f;
        bool board = false; // a mission's breaker board does for it
        bool off = false;
        int box = -1;
    };
    static constexpr int kSwitchPayload = 1000;
    std::vector<PowerSwitch> m_switches;
    float m_nextPowerCut = 0.0f;
    // By creature, the pickup it is taking or has
    struct Taken
    {
        int pickup = -1;
        bool has = false;
        bool layingDown = false;
        bool kept = false; // until it is told to put it down (creature_take)
        float eased = 0.0f; // from where it lay to where it is held
        Transform from;
    };
    std::map<uint8_t, Taken> m_taken;
    void BuildPower();
    void ClearPower();
    void UpdatePower(float dt);
    bool PowerCut(int building) const;
    bool CanCutPower(const PowerSwitch& one) const;
    bool CutPower(int building, int by);
    bool RestorePower(int index, int player);
    void PowerIsBack(int building);
    // What is in a building notices its lights go on or out, but for whichever did it
    void NoticeLights(int building, bool on, int by);
    void ShowPowerCut(int building, bool off, bool quiet);
    void SendPowerCut(int building, bool off, int to = -1);
    void SendPowerTo(int player);
    void SensePower(CreatureSenses& senses, const std::vector<SensedPlayer>& players) const;
    void SenseThings(CreatureSenses& senses, const Creature& creature) const;
    // Nothing between it and a thing lying near it
    bool ReachesTo(const Creature& creature, const glm::vec3& at) const;
    void PlaceTaken(float dt);
    // How a creature holds it, and how thick it is there
    static Transform HeldBy(const Creature& creature, const ItemDefinition& item, float& thick);
    void HandleThings(Creature& creature, const CreatureIntent& intent);
    void CarryTaken();
    // Something of a player's voice on a site, for whatever is there to hear it
    void OverhearVoice(int player, const std::vector<uint8_t>& frame, const glm::vec3& mouth, float peak);
    struct Spoken
    {
        glm::vec3 at{0.0f};
        float when = -100.0f;
    };
    std::map<int, Spoken> m_spoken;
    float m_nextMimicry = 0.0f;
    std::vector<int> m_overheard; // whose voices any creature has listened to
    void PrintLearned() const;
    void LearnHabits(const std::vector<SensedPlayer>& players, float dt);
    std::map<int, bool> m_wasHidden;
    // The wire: the number the next creature the host makes will go by, the count its messages carry
    uint8_t m_nextCreatureId = 0;
    uint16_t m_creatureSequence = 0;
    uint32_t m_appliedCreatureStates = 0;
    // A game starts without its creature
    int m_arrivalsPending = 0;
    float m_arrivalAt = 0.0f;
    uint32_t m_arrivalSeed = 0;
    void UpdateArrivals();
    // A point on the walkable surface that no player can see and none is near
    bool FindUnseenPoint(uint32_t seed, glm::vec3& out) const;
    void SendCreatureState();
    // How everything lying limp lies, from the host, and on a client
    void SendLimps(float seconds);
    void ApplyLimps();
    LimpBody* LimpFor(LimpKind kind, uint8_t id);
    uint16_t m_limpSequence = 0;
    float m_limpStill = 0.0f; // since the still ones were last sent
    bool m_limpTurn = false;  // the moving ones every other time
    void ApplyCreatureState(const CreatureStateMessage& state);
    void BuildNavigation();
    // Whether the players are at the mission site
    bool AtSite() const;
    // The level's shape, for navigation
    // For another thread to gather, and for this one to know when it no longer reads the site
    std::function<std::vector<glm::vec3>()> NavTriangles() const;
    // The ways between its floors that are not floor
    std::vector<NavMesh::Link> NavLinks() const;
    NavSettings NavShape() const;
    void SpawnCreatures();
    // The giant at a site, if there is one
    std::unique_ptr<Giant> m_giant;
    float m_tremor = 0.0f;
    // Whom the giant has hold of (-1 nobody), how far they have struggled loose
    int m_giantHeld = -1;
    float m_giantStruggle = 0.0f;
    bool m_giantJumpWasDown = false;
    RestQuery m_restful; // Where nobody tires
    void BuildModelYard();
    // Whether a crate gives out of the ship's stock
    bool FromStock(int loads) const { return loads < 0 && m_campaignOpen && m_map != MapChoice::TestMap && m_map != MapChoice::Lab; }
    float m_giantMoanAt = 20.0f;
    static constexpr uint8_t kGiantHolder = 0xFE; // Held, by the giant
    void UpdateGiantHold(float dt);
    // What a foot of its throws up, `hard` 0 to 1
    void GiantStep(const glm::vec3& at, float hard);
    bool InSiteShuttle(const glm::vec3& at) const;
    // Inside a shuttle's cabin
    bool InShuttle(const VehicleProp& shuttle, const glm::vec3& at) const; // In the shuttle's cabin on its pad
    void DrawGiantMind(); // The creature brain window's
    // A map of what is round it, drawn in the same window
    void DrawMindMap(const glm::vec3& at, const glm::vec3& ahead, const Creature* creature, float span);
    void ReleaseGiantHold(const char* why);
    GiantWorld GiantWorldHere();
    bool SpawnGiant(GiantKind kind, uint32_t seed, const glm::vec3& at, float yaw);
    void ClearGiant();
    // Its searchlight, as a lamp and as the shaft of it in the air
    bool GiantLamp(size_t which, PunctualLight& lamp) const;
    void GiantBeam(std::vector<Sprite>& out, const glm::vec3& eye) const;
    void UpdateGiant(float dt);
    void ShareGiant(const std::string& name, const glm::vec3& at, float gain, float pitch);
    void PlayGiant(const std::string& name, const glm::vec3& at, float gain, float pitch);
    void FillGiantState(GiantSnapshot& out) const;
    void ApplyGiantState(const GiantSnapshot& state);
    // At a site, what lives there (SiteFauna), there from the start
    void PlaceSiteFauna();
    bool m_faunaPending = false;
    int m_faunaNext = 0; // which of them is placed next, one a tick
    // A site as it was left (PredationGameSiteKept.cpp), in the campaign or, with none, till the game is closed
    nlohmann::json KeptOfSite() const;
    void KeepSite();
    void RestoreWindows();
    // One of what was here before a tick, true when all are
    bool PlaceKeptFauna(const nlohmann::json& kept);
    bool m_faunaAsLeft = false; // where they were too, the game resumed as it was saved
    // The moment a campaign is saved at, and the crew who left and may come back (PredationGameMoment)
    std::string MyKey();
    std::string CrewKey(uint8_t player);
    bool FromLocker(ItemId item) const;
    bool WorkingAtSite() const;
    nlohmann::json MyKit() const;
    void WearKit(const nlohmann::json& kit);
    nlohmann::json CountedKit(uint8_t player, std::map<ItemId, int> left) const;
    // The job's own things taken out of a kit, to be left where its owner stood
    std::vector<std::pair<uint16_t, int>> PartKit(nlohmann::json& one) const;
    nlohmann::json KeepPlayer(uint8_t player, const glm::vec3& at, float yaw, float pitch, float health, bool alive, const std::string& name) const;
    void RestoreSuit(uint8_t player, const nlohmann::json& one);
    nlohmann::json SiteFingerprint() const;
    nlohmann::json KeepWork() const;
    bool RestoreWork(const nlohmann::json& work);
    nlohmann::json KeepMoment(std::map<std::string, int>& stock);
    void ResumeMoment();
    // Somebody gone: what of theirs is left on the ground
    std::vector<std::pair<uint16_t, int>> KeepLeaver(const NetHost::Departure& departure);
    void BringBack(uint8_t player);
    // Whether they last told the host they had that many on them
    bool ToldToHave(uint8_t player, ItemId item, int count) const;
    void PutPlayer(uint8_t player, const glm::vec3& at);
    void CrewBackAboard();
    bool SafeToStand(const glm::vec3& at) const;
    std::optional<glm::vec3> PlaceKept(const nlohmann::json& one) const;
    void UpdateMoment(float dt);
    void ForgetMoment();
    nlohmann::json m_crewAway = nlohmann::json::object(); // by key
    std::map<uint8_t, std::string> m_crewKeys;
    std::map<uint8_t, nlohmann::json> m_crewKits; // as each client last told it
    std::string m_kitTold;
    float m_kitTellIn = 0.0f;
    float m_autosaveIn = 240.0f;
    bool m_faunaPlaced = false;
    std::string m_siteKey; // its area in the campaign's changes, empty outside one
    std::map<uint16_t, nlohmann::json> m_sitesKept;
    Temperament m_faunaTemperament = Temperament::Count;
    std::vector<std::future<void>> m_skinsAhead;
    // Somewhere far from `awayFrom`, or, when `exactly` is given, on the walkable surface nearest it
    void HookCreature(Creature& creature);
    bool SpawnCreature(uint32_t seed, const glm::vec3& awayFrom, const glm::vec3* exactly = nullptr, Temperament temperament = Temperament::Count,
                       float toughness = 1.0f);
    void ClearCreatures();
    void UpdateCreatures(float dt);
    // When each player was last struck by a creature
    std::map<int, float> m_struckAt;
    // Each creature's blows lately
    std::map<uint8_t, std::pair<float, int>> m_blowsBy;
    // The director
    void UpdateDirector(float dt, const std::vector<SensedPlayer>& players);
    // The dead, left where they fell when their player came back
    struct Corpse
    {
        uint8_t player = 0;
        glm::vec3 at{0.0f};
        std::vector<Entity> parts;
        int id = 0;
        float meat = 1.0f; // what is left of it, 0 to 1
        int carriedBy = -1;
        float carryYaw = 0.0f;
        // Each piece as it was left
        std::vector<glm::vec3> offsets;
        std::vector<glm::quat> turns;
        // What each is made of, and whether teeth go into it
        std::vector<PlayerBody::CorpsePart> made;
        // The flesh showing in each bite, held in the frame of the piece it is in
        std::vector<Entity> marks;
        std::vector<MeshHandle> markMeshes;
        std::vector<size_t> markPart;
        std::vector<glm::vec3> markAt; // and where, by the piece
        float sinceBite = 0.0f;
        // What has run out of it onto the ground, wherever it has lain
        struct Pool
        {
            float age = 0.0f;
            Entity entity;
            MeshHandle mesh;
            glm::vec3 at{0.0f};
            int bites = 0;
            float size = 0.0f;
            float shown = 0.0f;
        };
        std::vector<Pool> pools;
    };
    void Pool(Corpse& corpse, const glm::vec3& at);
    MeshData m_poolShape;
    std::vector<Corpse> m_corpses;
    int m_nextCorpseId = 1;
    // Each site made counts one on (ChangeFacility)
    int m_siteEpoch = 0;
    std::map<uint8_t, int> m_fellInSite;
    static constexpr size_t kMostBites = 18;
    // A mouthful out of a body, from the cloth nearest `near`
    void MarkBite(Corpse& corpse, const glm::vec3& near);
    void SendBite(const Corpse& corpse, const glm::vec3& at);
    void DestroyCorpse(Corpse& corpse);
    // What hangs from a feeding one's jaws as it lifts its head to swallow
    struct Morsel
    {
        Entity entity;
        float held = 0.0f;
    };
    std::map<int, Morsel> m_morsels;
    MeshHandle m_morselMesh;
    void UpdateMorsels(float dt);
    void LeaveCorpse(const PlayerBody& body, uint8_t player);
    void ClearCorpses();
    // Carried bodies following the jaws they are in, and bodies eaten where creatures are eating them
    void UpdateCorpses(float dt);
    // Badly hurt creatures leave a trail, until it stops running
    void UpdateBleeding(float dt);
    // What the creatures did to the bodies this tick, on the host
    void HandleCorpseIntents(Creature& creature, const CreatureIntent& intent, float dt);
    Corpse* CorpseNear(const glm::vec3& at, float within);
    void PlaceCorpse(Corpse& corpse, const glm::vec3& to, float turn);
    float m_fearShown = 0.0f;       // how afraid the picture looks, eased
    // Being held
    Creature* CreatureHoldingMe();
    // How somebody in the hold of `by` hangs in it; nothing in nobody's
    std::optional<HeldPose> HeldPoseOf(uint8_t by, const glm::vec3& feet, float yaw);
    void UpdateGrabbedView(float dt);
    bool m_wasHeld = false;
    float m_heldFor = 0.0f;
    float m_grabFlash = 0.0f;
    float m_struggleKick = 0.0f;
    float m_struggleSide = 1.0f;
    bool m_struggleJumpWasDown = false;
    float m_menace = 0.0f;          // how hard the players have been pressed lately
    // What the brood has learnt this match about which tactics work against these players
    TacticLearner m_learned;
    // At a new site, by what lives there, when crews are known to hide in them
    void OpenKnownLockers(uint32_t seed);
    float m_torchAhead = -1.0f; // how far ahead the torch is aimed in at, eased
    // How light it is under the open sky, 0 (night) to 1 (full day), from the sky as it was last drawn
    float m_openDaylight = 1.0f;
    float OpenDaylightAt(const glm::vec3& feet) const;
    // Credit or blame for whatever the creature was doing when it happened
    void LearnFrom(const Creature& creature, float reward, const char* what);
    float m_lastContact = 0.0f;     // on the creature clock
    float m_directorHintAt = 40.0f;
    // Where each player has been, a point every couple of metres with when (by the creatures' clock)
    std::unordered_map<int, std::deque<std::pair<glm::vec3, float>>> m_scentTrails;
    float m_directorAskAt = 0.0f;
    void UpdateCreatureVisuals(float dt);
    void MakeNoise(NoiseKind kind, const glm::vec3& at, float reach, int player);
    // After the authority has worked out what a round hit
    bool OnShotResolved(ShotResult& result, const glm::vec3& origin, int shooter);
    // What a client saw its shot strike, had it moved on since
    void AsClientSaw(const ShotMessage& sent, const FireEvent& shot, ShotResult& result);
    float LightAt(const glm::vec3& feet, bool torchOn) const;
    // How far along a ray (from, unit way) the nearest other player stands
    float NearestAvatarAlong(const glm::vec3& from, const glm::vec3& way, float within) const;
    Creature* CreatureForBody(BodyHandle body);
    // A creature's, or the giant's
    bool Living(BodyHandle body);
    Creature* CreatureById(uint8_t id);

    // Creatures with hold of players
    struct Grip
    {
        uint8_t creature = 0;
        float struggle = 0.0f;
        bool jumpWasDown = false;
        float struggleHeardAt = -10.0f;
        float nextBiteAt = 0.0f; // when it next bites them, held
    };
    std::map<uint8_t, Grip> m_grips;
    // Until when each player cannot be grabbed again, having just got free of something
    std::map<uint8_t, float> m_grabImmunity;
    // What the player pressed this tick, for struggling in a grip
    PlayerInput m_lastInput;
    // Blows each locked door has taken from a creature breaking it down
    std::map<int, int> m_doorBlows;
    struct Stillness
    {
        glm::vec3 at{0.0f};
        float since = 0.0f;
        bool reported = false;
    };
    std::map<uint16_t, Stillness> m_stillness;
    // Creatures calling to each other
    struct Call
    {
        glm::vec3 at{0.0f};
        uint8_t by = 0;
    };
    std::vector<Call> m_calls;
    std::vector<Call> m_callsHeard;
    // Rebuilding the walkable surface on a worker thread after the level has changed shape
    void RequestNavRebuild();
    // The ways through where everybody is, unless they are made already
    void RequestNavHere();
    // Aboard the ship the site is mapped, to be ready when the shuttle gets there
    bool NavOfSite() const { return m_facility.Built() && (AtSite() || m_map == MapChoice::Ship); }
    int NavPlace() const { return NavOfSite() ? m_siteEpoch : -1 - static_cast<int>(m_map); }
    int m_navPlace = -1000;
    void FinishNavRebuild();
    std::future<void> m_navRebuild;
    std::shared_ptr<std::atomic<bool>> m_navGathered;
    std::unique_ptr<NavMesh> m_navSpare;
    bool m_navRebuilding = false;
    // spawn_creature asked for while the ground was still being mapped
    std::vector<std::string> m_spawnsWaiting;
    // Asked for again while one was already being built
    bool m_navRebuildAgain = false;
    // Where a creature holds somebody it has hold of, and which way they face
    glm::vec3 GripPoint(const Creature& creature, float& yaw) const;
    // Pins a player where a creature has them, whoever's machine they are on
    void PinPlayer(uint8_t player, uint8_t by, const glm::vec3& feet, float yaw);
    void TryGrab(Creature& creature, int target, const std::vector<SensedPlayer>& players);
    void ReleaseGrip(uint8_t player, const char* why);
    // A player who has gone
    void ForgetPlayer(uint8_t player);
    // Whether a creature has hold of this machine's player
    bool HeldLocally() const;
    void UpdateGrips(float dt);
    void OpenDoorForCreature(int door);
    void BashDoor(int door, const Creature& creature);
    void DrawBrainInspector();
    // The developer's windows over everything else, whatever else is open
    void KeepDebugOnTop();
#if PRED_DEV_TOOLS
    // The F3 menu (PredationGameTools.cpp)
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
    glm::vec2 m_toolsView{0.0f};
    std::map<std::string, glm::vec4> m_toolsHomes; // where each window was put
    int m_toolsPage = 0;
    std::string m_toolsAsked;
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
    void RegisterSiteCommands();
    // The buildings to go into where the player is, a site's or an outpost's
    std::vector<const FacilityLayout*> StandingBuildings() const;
    void RegisterPerfCommands();
    void RegisterMissionCommands();
    // perf_report
    void UpdatePerfReport();
    // Magazines thrown out of weapons, lying where they fell
    struct FallenMagazine
    {
        std::vector<Entity> pieces;
        BodyHandle body;
        glm::vec3 centre{0.0f};
        float age = 0.0f;
        float speed = 0.0f;
        bool landed = false;
    };
    std::vector<FallenMagazine> m_fallenMagazines;
    void TakeThrownMagazines(PlayerBody& body);
    void UpdateFallenMagazines(float dt);
    void ClearFallenMagazines();

    void SampleLook(float dt);
    PlayerInput BuildPlayerInput();
    void TryInteract();
    // Every weapon's reload times from its model's reload clips
    void ApplyWeaponClipTimings();
    // Opens or closes the model editor and hands the view and the mouse over to it
    Scene m_editorScene;
    // A body to hold what is being built
    PlayerBody m_editorBody;
    PlayerState m_editorState;
    PlayerView m_editorView;
    float m_editorClock = 0.0f;
    bool m_editorBodyBuilt = false;
    int m_editorStance = 0;
    bool m_editorWalking = false;
    // What the preview is doing with the weapon
    float m_editorAim = 0.0f;
    float m_editorDraw = 1.0f;
    float m_editorKick = 0.0f;
    // Putting it away
    float m_editorHolster = 1.0f;
    bool m_editorHolstering = false;
    float m_editorReload = -1.0f;
    bool m_editorReloadEmpty = false;
    // The first-person preview plays whatever clip the timeline has open, at the playhead
    bool m_benchFollowTimeline = true;
    // A clip being watched on demand, and where in it
    std::string m_editorClip;
    float m_editorClipTime = 0.0f;
    bool m_editorClipPlaying = true;
    WeaponDefinition m_editorPreviewWeapon;
    void UpdateEditorBody(float frameDeltaSeconds);
    // The weapon bench
    void DrawWeaponBench();
    // Points a weapon at the model open in the editor, for the rest of this run
    void AssignModelToWeapon(WeaponId weapon);
    bool m_benchSockets = true;
    int m_benchWeapon = 0;
    // Placing something that is not a weapon in the hand
    int m_benchItem = -1;
    bool m_benchItemHeld = false;
    // Its use, shaped on the bench
    float m_benchUseTime = -1.0f;
    bool m_benchUseSecond = false;
    float m_benchUseScrub = 0.0f;

    // A first-person window onto the editor's own body
    void RenderEditorFirstPerson();
    void DrawEditorFirstPerson();
    void DestroyEditorFirstPerson();
    bool m_editorFirstPerson = true;
    // Crosshairs over the panel, for lining a sight up on the view axis by something other than eye
    bool m_editorEyeReticle = true;
    bgfx::FrameBufferHandle m_editorEyeBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_editorEyeTexture = BGFX_INVALID_HANDLE;
    // The panel is the shape of the game window
    uint16_t m_editorEyeHeightPixels = 360;
    // Equips whatever weapon the selected inventory slot carries, or nothing if it carries none
    void SyncEquippedWeapon();
    // Applies the rounds fired this tick
    void ResolveShots();
    // Fades the drawn tracers
    void AgeTracers(float dt);
    const WeaponDefinition* EquippedWeapon() const;
    // What somebody is holding, as this machine knows it
    const WeaponDefinition* WeaponHeldBy(uint8_t player) const;
    // A sound by the name of its folder in Assets/Audio
    const SoundVariants& Sounds(const std::string& name) const;
    const SoundVariants& GunshotFor(const WeaponDefinition* weapon) const;
    // Somebody's shot; your own is heard in both ears
    void PlayGunshot(const WeaponDefinition* weapon, const glm::vec3& at, bool own);
    // Where a round starts
    glm::vec3 MuzzlePosition() const;
    // Where the barrel is drawn
    glm::vec3 DrawnMuzzle() const;
    glm::vec2 AimAngles() const;
    void ApplyRecoilToView();
    glm::vec3 AimDirection() const;
    void DropSelected();
    // Puts one thing on the floor
    int DropIntoWorld(ItemId item, int count, int rounds, int reserve, const glm::vec3& origin,
                      const glm::vec3& velocity, int side = -1);
    // As the host, one thing straight into somebody's bag, or on the floor at `origin` with no room in it
    void HandTo(uint8_t player, ItemId item, const glm::vec3& origin);
    // The mission's drive in its terminal's slot, where a pickup was put there
    void SettleDrive(int pickup, const glm::vec3& at);
    // Everything in the bag, scattered where the player fell
    void DropEverything();
    // What this player's guns are short of: the one in the hands first, then those carried
    struct AmmoNeed
    {
        ItemId gun = kInvalidItem;
        int rounds = 0;
    };
    AmmoNeed AmmunitionShort() const;
    const WeaponDefinition* WeaponOf(ItemId item) const;
    // What a crate has to give of what is asked (a ship's, out of its armoury)
    int RoundsInCrate(int crateIndex, const WeaponDefinition& weapon, int asked);
    // The host's: rounds out of a crate for a player, and everybody told
    bool ServeAmmunition(int crateIndex, uint8_t player, int asked, ItemId gun);
    // What a client last said it was short of, as it asked a crate
    int m_ammoAsked = 0;
    ItemId m_ammoAskedFor = kInvalidItem;
    ItemId m_ammoWanted = kInvalidItem;
    // Puts the rounds in, once whoever decides has decided
    void GiveAmmunition(int crateIndex, int rounds, ItemId gun);
    // What is said of an ammunition box, and how much is left in it
    std::pair<std::string, std::string> AmmunitionPrompt(int crateIndex);
    void EnterHidingSpot(int index);
    void LeaveHidingSpot();
    // Health and stamina, bottom left
    void DrawCondition();
    void DrawReport();
    void DrawBelt();
    float BeltTop() const;
    void DrawRounds(const WeaponDefinition& weapon);
    glm::vec2 VisorDrift() const;
    struct HudGauge
    {
        float there = 0.0f; // how much of it shows, coming and going
        float value = 1.0f;
        float was = 1.0f;
    };
    std::array<HudGauge, 6> m_hudGauges{};
    glm::vec2 m_visorShift{0.0f}; // the helmet's, behind the head
    glm::vec2 m_visorLooked{0.0f};
    void DrawHud();
    // Who else is in the game, down the side
    void DrawPlayerList();
    void DrawInventoryPanel();
    // Every step of the mission known so far, beside the belt in the Tab screen
    // What there is to do, line by line: the screen and the inventory both show this
    struct ObjectiveNote
    {
        enum class Look : uint8_t { Heading, Done, Now, Later, Small, Warning };
        Look look = Look::Now;
        std::string text;
    };
    // `all`: every step known, not only the one in hand
    std::vector<ObjectiveNote> ObjectiveNotes(bool all);
    std::vector<ObjectiveNote> ShipNotes();
    void MissionNotes(std::vector<ObjectiveNote>& notes, bool all) const;
    void CoreNotes(std::vector<ObjectiveNote>& notes) const;
    bool MissionNotesShown() const;
    void DrawObjectiveNotes(const std::vector<ObjectiveNote>& notes) const;
    void DrawObjectivePanel(const std::vector<ObjectiveNote>& notes, float left, float top, float wide, float high);
    // Dragging one slot of the bag onto another, with a weapon in the hands keeping its magazine
    void MoveInventorySlot(int from, int to);
    // An item's icon drawn into a draw list where it is wanted, square
    struct ItemKindLook
    {
        const char* name;
        uint32_t colour; // ImU32
    };
    ItemKindLook KindLookOf(ItemId id) const;
    void DrawItemIconAt(ImDrawList* list, ItemId item, glm::vec2 min, float size, float alpha) const;
    // The inventory's drag
    int m_invPressed = -1;
    glm::vec2 m_invPressAt{0.0f};
    bool m_invDragging = false;
    void UpdateMouseCapture();
    // Logs any level geometry that intersects other level geometry
    void ReportMapOverlaps(float minPenetration);
    // Best-effort name for a physics body, by finding the nearest scene entity
    std::string DescribeBody(BodyHandle body) const;
    void ReloadPlayerConfig();
    void DrawPlayerPanel();

    enum class Screen : uint8_t
    {
        Title,
        Playing,
        Editor
    };
    // The in-game pause menu

    // Joining: a code from a friend, or a game on this network from its list
    void DrawTitleBrowse();
    // The campaign pages and the lobby (PredationGameTitle.cpp)
    void DrawTitleNewCampaign();
    void DrawTitleLoadCampaign();
    void DrawTitleCredits();
    void DrawHostingChoice();
    // The chosen campaign begun at once, on your own
    void PlayChosenCampaign();
    // A game being played on your own opened to others, there and then
    void OpenToMultiplayer();
    void ContinueCampaign();
    void ReadCampaignSlots();
    // Where a campaign's ship is, in words
    std::string WhereIs(uint64_t universeSeed, uint64_t system, int body, bool underway, bool landed = false);
    // What this machine's game is called in everybody else's list
    std::string LobbyName() const;
    // Finding games on your own network
    void StartBrowsing();
    void StopBrowsing();
    void UpdateDiscovery(float frameDeltaSeconds);
    // Hosting
    void StartHosting();
    bool LobbyServerConfigured() const;
    // Joining
    bool JoinAddress(const std::string& address, int port);
    bool JoinCode(uint32_t code);
    bool JoinTyped(const std::string& text);
    // A join by code, while it is still finding its way to the host
    void UpdateJoining(float frameDeltaSeconds);
    // Everybody together before the game
    void DrawLobby();
    // The game's rules, set by the host in the lobby
    void DrawLobbyRules();
    void SendRules(int player = -1);
    void ApplyRules(const WorldEventMessage& event);
    void DrawLobbyPlayers();
    // The code and the other ways in, for the lobby and the pause menu
    void DrawInvite();
    // Leaving the lobby for the game, for the host and everybody with it
    void StartTheGame();
    void StartTheGameNow();
    void DrawSettings();
    void UseRecommendedGraphics();
    const SystemInfo::GraphicsCard& Card();
    SystemInfo::GraphicsCard m_card;
    void DrawKeyBindings();
    void UpdateRebinding();
    std::vector<std::string> ChangedActions() const;
    void DrawPauseMenu();
    void ActOnPause(int chosen);
    // Where the weapon sits relative to the eye, for comparing the editor with the game
    // How far through a reload the local player is, 0 to 1
    float ReloadProgress() const;
    void DrawTitleScreen();
    void EnterWorld();
    // Takes the game to one of the places in the world
    enum class MapChoice : uint8_t
    {
        TestMap,
        Lab,
        Facility,
        Ship // where everybody is between deployments
    };
    void GoToMap(MapChoice map);
    // Rebuilds the generated facility from a new seed
    // (`slowly`, a little each frame, while everybody is aboard the ship)
    void ChangeFacility(uint16_t seed, bool slowly = false);
    void UpdateSiteWork();
    // Whatever is left of making it done at once
    void FinishSite();
    void SiteMade();
    // In two frames when it is done between them
    void SiteObjects();
    bool SiteComing() const { return m_siteWork.Running() || m_siteHalfMade; }
    bool m_siteHalfMade = false;
    // Whether what a world event tells of is part of the site
    bool OfTheSite(const WorldEventMessage& event) const;
    void EnterEditor(const std::string& modelName);
    // A file dragged onto the window
    void OnFileDropped(const std::string& path);
    void ReturnToTitle();
    // Slowly circles the camera around the spawn area behind the menu
    void UpdateTitleCamera(float frameDeltaSeconds);
    // Puts the level back to how it started
    void ResetWorld();

    // World replication
    bool IsAuthority() const { return m_sessionMode != SessionMode::Client; }
    uint8_t LocalPlayerId() const;

    // Carrying out an interaction, whoever asked for it
    bool PerformInteraction(InteractionKind kind, int index, uint8_t player);
    // Requests from clients, checked against the world before anything happens
    void ServeClientRequests();
    // Changes the host has made, applied to this machine's copy of the world
    void ApplyWorldEvent(const WorldEventMessage& event);
    // The drawn stand-in for another player, or null if they have none here yet
    struct RemoteAvatar;
    RemoteAvatar* AvatarFor(uint8_t id);
    // Somebody's hand put out to what they are using, for everybody to see
    void ShowReach(uint8_t player, const glm::vec3& at, WorkGrip grip);
    void ShareReach(uint8_t player, const glm::vec3& at, WorkGrip grip);
    void SendDynamicBodies();
    void ApplyDynamicBodies(const WorldStateMessage& state);
    void SendWorldToPlayer(uint8_t player);
    // Where somebody arriving now belongs
    glm::vec3 ArrivalFor(uint8_t player) const;
    // The host tells everybody (or one newcomer) the map
    void SendShipState(int player = -1);
    uint64_t m_shipStateSent = ~0ull;
    // The journey to a site
    float m_shipTravel = 0.0f;
    float m_shipTravelTotal = 0.0f;
    void UpdateShipTravel(float dt);

    glm::vec3 PlayerPosition(uint8_t player) const;
    // The same question asked honestly
    bool PlayerPositionIfKnown(uint8_t player, glm::vec3& out) const;
    // Everyone, where they are this instant
    glm::vec3 MuzzleOf(uint8_t player, const glm::vec3& eye, const glm::vec3& direction) const;
    std::vector<NetHost::PlayerPose> PosesNow() const;

    void ResolvePlayerHits(const FireEvent& shot, uint8_t shooter, ShotResult& worldHit,
                           const std::vector<NetHost::PlayerPose>& poses);
    // `killer` is a player id, or kNoKiller when it was not a player
    static constexpr uint8_t kNoKiller = 0xFF;
    void ApplyPlayerDamage(uint8_t player, float amount, uint8_t killer, const glm::vec3& direction,
                           const char* cause = "gunfire");
    void KillPlayer(uint8_t player, const glm::vec3& direction);
    // Death is a pause
    void UpdateHostLost();
    void UpdateRespawns(float dt);
    // Dead, you watch a teammate through their own eyes
    void UpdateSpectating();

    // The support drone (PredationGameDrone.cpp) -------------------------------------------- Dead
    bool DeathIsPermanent() const;
    float RespawnSecondsForDeath() const;
    void UpdateDrone(const PlayerInput& input, float dt);
    void UpdateDroneVisuals(float dt);
    // The host's
    void UpdateDroneThreats(float dt);
    // Everybody down for good
    void UpdateWipe(float dt);
    // The interact key, whatever it means at the moment
    void PressInteract();
    void GetUp();
    void RemoveAllDrones();
    DroneState LocalDroneState() const;
    // Out of one of the shuttle's docks, where there is one to come out of
    bool DeployDroneFromDock(int dock);
    void UpdateDroneDocks();
    void DroneSounds(uint8_t owner, SupportDrone& drone, float before);
    std::array<float, 4> m_dockAt{{99.0f, 99.0f, 99.0f, 99.0f}};
    // How far under water it is
    float m_droneUnderBy = 0.0f;
    // What was left of it when last drawn, and how badly its picture is torn
    float m_droneHudHealth = -1.0f;
    float m_droneJolt = 0.0f;
    // By owner, how far into coming out it was heard, and the form it was last heard in
    std::map<uint8_t, float> m_droneWas;
    // Which way it was looking when the free camera took the mouse
    glm::vec2 m_droneLook{0.0f};
    // What the drone can work: doors, lifts, ramps and devices, nothing it would have to carry or get into
    static bool DroneWorks(InteractionKind kind);
    // Alive, or in a drone that is up and about
    bool Hands() const { return m_player.State().alive || (m_supportDrone.Active() && !m_supportDrone.Deploying() && !m_supportDrone.Disabled()); }
    // Where somebody reaches from: their eyes, about, or their drone's
    glm::vec3 ReachesFrom(uint8_t player) const;
    std::map<uint8_t, DroneForm> m_droneForms;
    // Whose drone a body is, or -1
    int DroneOwnerOf(BodyHandle body) const;
    // Where a player's drone is looking from, when they are driving one
    bool DroneOf(uint8_t player, glm::vec3& eye) const;
    // The authority's
    void HitDrone(uint8_t owner, const glm::vec3& impulse, float damage);
    void OnDroneHitEvent(const WorldEventMessage& event);
    bool DroneLamp(PunctualLight& light);
    void DroneLampFor(uint8_t owner, const SupportDrone& drone, PunctualLight& light);
    // How far it is to what a torch lights, through any window
    float TorchMeets(const glm::vec3& from, const glm::vec3& way, float reach, bool still) const;
    // How much a torch is turned down for what is close in front of it
    static float TorchDimmed(float toLit);
    // How quickly
    static constexpr float kTorchDims = 18.0f;
    // How far off each drone's lamp last lit something, and everybody else's torch, eased
    std::map<uint8_t, float> m_droneLampNear;
    std::map<uint8_t, float> m_othersTorchNear;
    // Bubbles, spray, dust, sparks and smoke, from how a drone moves
    struct DroneTrail
    {
        bool known = false;
        bool under = false;
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        float health = 0.0f;
        float wet = 0.0f;  // seconds it still drips
        float owed = 0.0f; // particles, not a whole one yet
        float airFor = 0.0f;
        float rippled = 0.0f;
        float owedMotes = 0.0f;
        float turning = 0.0f; // radians a second
        glm::quat faced{1.0f, 0.0f, 0.0f, 0.0f};
        int wheel = 0;
        struct Tyre
        {
            bool down = false;
            glm::vec2 at{0.0f};
            float rolled = 0.0f;
        };
        std::array<Tyre, DroneRig::kLegs> tyres{};
    };
    std::map<uint8_t, DroneTrail> m_droneTrails;
    void DroneEffects(uint8_t owner, const SupportDrone& drone, float dt);
    // Its motors, heard for as long as they turn
    struct DroneMotors
    {
        VoiceId wheels = kInvalidVoice;
        VoiceId roll = kInvalidVoice;
        VoiceId fans = kInvalidVoice;
        VoiceId mast = kInvalidVoice;
        std::array<float, 4> level{};
        float pitch = 0.6f;
        float headYaw = 0.0f;
        float headPitch = 0.0f;
        bool dead = false;
    };
    std::map<uint8_t, DroneMotors> m_droneMotors;
    void DroneHum(uint8_t owner, SupportDrone& drone, float dt);
    void QuietDrone(uint8_t owner);
    void DrawDroneHud();
    void DrawDronePlan(float middleX, float middleY, float u);

    // The mission (PredationGameMission.cpp)
    void ResetMission();
    // The site's lifts (PredationGameLifts.cpp)
    void BuildLifts();
    // A creature riding a lift (Creature::LiftRide)
    void RideLift(Creature& creature, float dt);
    bool LiftPowered(size_t lift) const;
    bool PerformLiftInteraction(int payload, uint8_t player);
    void ApplyLiftEvent(const WorldEventMessage& event);
    void SendLiftsTo(uint8_t player);
    void UpdateLifts(float dt);
    void TakeLiftRiders(size_t lift);
    void CarryLiftRiders(size_t lift, float rise, bool release);
    void EndLiftRides();
    // The mission's steps laid over this mission, from its template
    void LayObjectives();
    void UpdateMission(float dt);
    // The terminal, a breaker panel or the launch console, used by `player`
    bool PerformMissionInteraction(InteractionKind kind, int index, uint8_t player);
    // A mission thing worked by hand (MissionRules::Worked)
    bool SoundWorked(MissionRules::Worked worked, const glm::vec3& at, uint8_t player, const char* opened);
    // Up close to a mission device
    void EnterDevice(MissionProps::Device device);
    void LeaveDevice();
    void UpdateDevice(float dt);
    void DeviceCamera(glm::mat4& view, glm::vec3& eye) const;
    bool DeviceOpen() const { return m_device != MissionProps::Device::None; }
    // One at a time at a device worked up close
    void HoldDevice(int device, uint8_t player, bool hold);
    void SendDeviceHolder(int device, int player);
    void TellDevice(MissionProps::Device device, bool at);
    // A control worked by hand
    void WorkControl(InteractionKind kind, int payload);
    // Where the camera stands to work a device up close, and what it looks at
    bool DeviceView(MissionProps::Device device, glm::vec3& eye, glm::vec3& target) const;
    float DeviceEase() const;

    // The host telling everybody how the mission stands
    void BroadcastMission(bool quiet = false, int player = -1);
    void ApplyMissionEvent(const WorldEventMessage& event);
    // Where the mission's breaker is and which way it faces
    bool MissionBreakerAt(glm::vec3& at, float& yaw) const;
    // How things stand onto the terminal, the panels
    void ShowMission();
    // The shuttle has gone, here
    void HandInJobThings();
    void OnMissionOver();
    void DrawMissionHud();
    void DeployTo(uint16_t site);
    bool ObjectiveTargetFrom(const glm::vec3& here, glm::vec3& at, std::string* label = nullptr) const;
    bool ObjectiveTargetRaw(const glm::vec3& here, glm::vec3& at) const;
    std::vector<glm::vec3> ObjectivePlaces() const;
    // What has been seen of the mission's things (MissionState::seen)
    bool ThingAt(int bit, glm::vec3& at) const;
    int BuildingOf(const glm::vec3& at) const;
    void UpdateSeen(float dt);
    float m_discoveryIn = 0.0f;
    // Each device's screen, painted for somebody standing at `here` facing `yaw`
    void DrawMapScreen(ImageData& out, int high, const glm::vec3& here, float yaw) const;
    void DrawTrackerScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const;
    // Every place there is, all the way round, and a list of them
    void DrawWideScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const;
    // The direction finder
    // The ore tracker's: every deposit in its reach, nearest first
    struct OreMark
    {
        const ResourceDef* ore = nullptr;
        float metres = 0.0f;
        float bearing = 0.0f; // right of the way it is pointed
        float strength = 0.0f; // 0 to 1, stronger straight ahead
    };
    std::vector<OreMark> OreMarks(const glm::vec3& here, float yaw) const;
    // The ore a deposit still has, and every kind left on the site
    const ResourceDef* OreIn(const Deposit& deposit) const;
    std::vector<const ResourceDef*> OreKinds() const;
    void DrawOreScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const;
    void DrawFinderScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const;
    // The motion tracker's
    void DrawMotionScreen(ImageData& out, int high, const glm::vec3& here, float yaw, float flash) const;
    float SignalStrength(const glm::vec3& here, float yaw, float& seems) const;
    void UpdateDevices(float dt);
    // The devices' screens as they look when nobody holds them
    void BuildDeviceFaces();
    // Arriving at the site (the intercom's first line), and the intercom's lines as the mission goes
    void UpdateArrivalAndIntercom(float dt);
    // Queues what the intercom says for a moment (IntercomLines::Moments), after `delay` seconds
    void Say(const std::string& moment, float delay = 0.0f);
    // The landing brief on the arrival card
    std::vector<std::string> LandingBrief() const;
    // F3's Mission window
    void DrawMissionPanel();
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
    // The screen on the front of each shuttle's console
    void UpdateShuttleScreens(float dt);
    void CarryInShuttles();
    std::array<bool, 2> m_shuttleAway{};
    TextureHandle m_shuttleScreenTexture;
    Entity m_shuttleScreens[2];
    float m_shuttleScreenIn = 0.0f;
    // The cabin's pressure, on the wall over the ramp's control in each
    void UpdateAirScreens();
    std::array<TextureHandle, 2> m_airScreenTextures;
    std::array<Entity, 2> m_airScreens;
    std::array<Entity, 2> m_airCases;
    std::array<int, 2> m_airScreenShows{-1, -1};

    // Sitting down, in the shuttle and aboard the ship (PredationGameSeats.cpp)
    static constexpr int kSeats = 4;
    // A crate asked for over the wire: its index under so many bits, what is short above
    static constexpr int kAmmoCrateBits = 9;
    static constexpr int kAmmoCrateIndices = 1 << kAmmoCrateBits;
    static constexpr uint16_t kNoSeat = 0xFFFF;
    // Every other seat, aboard the ship or in a site's buildings
    static constexpr int kChairs = 2 * kSeats;
    // Which seat each player is in
    std::array<uint16_t, kMaxPlayers> m_seats{kNoSeat, kNoSeat, kNoSeat, kNoSeat};
    static_assert(kMaxPlayers == 4, "m_seats, and the two numbers it is sent in");
    // Where each gets up to from a chair
    std::array<glm::vec3, kMaxPlayers> m_standTo{};
    // Somewhere clear beside a chair, on the side `from` is if it can be
    glm::vec3 BesideChair(const ShipMap::Chair& chair, const glm::vec3& from) const;
    // This player's seat
    int m_mySeat = -1;
    float m_seatLookYaw = 0.0f;
    float m_seatLookPitch = 0.0f;
    float m_sitBlend = 1.0f;
    glm::vec3 m_sitFrom{0.0f};
    glm::quat m_sitFromTurn{1.0f, 0.0f, 0.0f, 0.0f};
    // Getting up
    float m_standBlend = 1.0f;
    glm::vec3 m_standFrom{0.0f};
    glm::quat m_standFromTurn{1.0f, 0.0f, 0.0f, 0.0f};
    float m_seatLaunchIn = -1.0f;
    // The bay being sealed and pumped down for the shuttle to set out (UpdateBayLaunch)
    bool m_bayLaunching = false;
    float m_bayHissIn = 0.0f;
    Entity m_seatParts[2][kSeats];
    // The seats there are where everybody is: the ship's or the site's
    std::vector<ShipMap::Chair> m_chairs;
    std::vector<Entity> m_chairParts;
    int m_chairsMade = 0;
    MapChoice m_chairsOf = MapChoice::TestMap;
    const ShipMap::Chair* ChairAt(int seat) const;
    VehicleProp& SeatShuttle();
    // A seat's eye, how it is turned (facing the shuttle's front), and where to stand up from it
    bool SeatPose(int seat, glm::vec3& eye, glm::quat& turn, glm::vec3& stand);
    // Where a seated body's hips go, how the seat is turned
    bool SeatHips(int seat, glm::vec3& hips, glm::quat& turn, float& high);
    void RegisterSeats(int shuttle);
    void RegisterChairs();
    // The seat a player is in
    int SeatOf(uint8_t player) const { return player < kMaxPlayers && m_seats[player] != kNoSeat ? m_seats[player] : -1; }
    // Nobody: kMaxPlayers
    uint8_t SitterIn(int seat) const;
    bool Seated(uint8_t player) const { return SeatOf(player) >= 0 && SeatOf(player) < kSeats; }
    bool PerformSeatInteraction(int payload, uint8_t player);
    // The host: somebody into a seat
    void SeatPlayer(uint8_t player, int seat);
    void SeatAboard(uint8_t aboard);
    void BroadcastSeats(int player = -1);
    void ApplySeatsEvent(const WorldEventMessage& event);
    void ApplySeats(const std::array<uint16_t, kMaxPlayers>& seats);
    void UpdateSeats(float dt);
    // Everybody alive seated in the shuttle, with the ship over a site and the briefing seen
    bool ReadyToLaunch() const;
    // The launch button on the ship's own shuttle, pressed and not taken back
    bool PressShipLaunch(uint8_t player);
    bool m_launchAsked = false;
    // On every machine alike, from the seats everybody shares
    void UpdateBayLaunch(float dt);
    void SeatLook(const glm::vec2& delta, float sensitivity, float vertical);
    bool SeatedCamera(glm::mat4& view, glm::vec3& eye);
    // The shuttles' back doors (PredationGameShuttle.cpp), [0] the hangar's and [1] the site's
    struct ShuttleDoors
    {
        BodyHandle swinging; // the ramp's slab while it moves
        bool shut = false;   // wanted: the ramp up
        float at = 0.0f;     // how far along Shuttle::kDoorsClip they stand
        float was = -1.0f;   // and last frame (what is heard starting)
        float hiss = -1.0f;  // since it cracked open, seconds
        float landed = -1.0f; // since it came down on the ground
        float turning = 0.0f; // how long it has been moving
        float air = 1.0f;     // in its cabin, where there is none outside
        Entity controls[Shuttle::kDoorControls];
    };
    std::array<ShuttleDoors, 2> m_shuttleDoors;
    std::array<Entity, 2> m_shuttleLockers{};
    Entity m_shipLaunch; // the launch button of the ship's shuttle
    std::vector<Entity> m_testMap;
    bool m_testMapShown = true;
    glm::vec3 m_shuttleWasAt{0.0f}; // the site's, last frame
    // What the rain on its glass is pushed by, and where that has taken it (Material::slid)
    glm::vec3 m_shuttleWent{0.0f};
    glm::vec3 m_glassPush{0.0f};
    glm::vec3 m_glassSlid{0.0f};
    VehicleProp& DoorShuttle(int shuttle) { return shuttle == 0 ? m_ship.Shuttle() : m_facility.Shuttle(); }
    void RegisterShuttleDoors(int shuttle);
    void RampSteam(std::vector<Sprite>& out) const;
    void RampLights(std::vector<PunctualLight>& lights);
    bool PerformShuttleDoorInteraction(int payload, uint8_t player);
    // The host: one wanted shut or open, and everybody told
    void SetShuttleDoors(int shuttle, bool shut, bool atOnce);
    void BroadcastShuttleDoors(int shuttle, int player = -1);
    void ApplyShuttleDoorsEvent(const WorldEventMessage& event);
    void UpdateShuttleDoors(float dt);
    // Its ramp up
    bool ShuttleShut(int shuttle) const { return m_shuttleDoors[static_cast<size_t>(shuttle)].shut && m_shuttleDoors[static_cast<size_t>(shuttle)].at >= Shuttle::kRampShut; }
    // A player's seat given up
    void FreeSeatOf(uint8_t player);
    // The site shuttle's landing lights, on coming down to the pad and lifting off from it
    void GatherShuttleLights(std::vector<PunctualLight>& lights, float dt);
    float m_landingLights = 0.0f;
    void DrawSubtitle();
    // The deployment console
    void LoadMissionData();
    void BuildDeployConsole();

    void BuildLoadoutLocker();
    void RegisterLoadoutCommands();

    bool ForwardToHost(const std::vector<std::string>& args);
    // Where something put down from `eye` towards `wanted` can go
    glm::vec3 ClearDropPoint(const glm::vec3& eye, const glm::vec3& wanted) const;
    uint8_t CommandPlayer() const;
    glm::vec3 CommandPosition() const;
    glm::vec3 CommandForward() const;
    uint8_t m_commandFrom = 0xFF; // 0xFF: this machine's own player
    void OpenLoadout();
    void CloseLoadout();
    void DrawLoadoutPanel();
    // The locker's other tab: what goes on the guns aboard, between these two corners
    void DrawAttachments(ImDrawList* list, glm::vec2 min, glm::vec2 max, float s, const std::vector<ItemId>& guns);
    void RenderAttachmentGun();
    void DrawKit(const Loadout& kit);
    // One thing at a time out of the locker, onto the belt at `slot` where that is free, and back into it
    bool TakeFromLocker(ItemId item, int count, int slot = -1);
    bool PutInLocker(int slot, int count);
    // The host or somebody alone: what the locker gives this player, and what it has back from them
    Inventory::Slot IssueFromLocker(uint8_t player, ItemId item, int count);
    // How many of it went in: the shuttle's holds only so much
    int ReturnToLocker(uint8_t player, const Inventory::Slot& what);
    // Whether the locker by somebody is a shuttle's own, and what it holds (CampaignState::shuttleKit)
    bool AtShuttleLocker(const glm::vec3& from) const;
    // Whether the locker has any to do with it, and how many more of it there are to take
    bool LockerTakes(ItemId item) const;
    int LockerHas(ItemId item);
    void PutOnBelt(const Inventory::Slot& what, int slot);
    glm::vec3 LockerBy(const glm::vec3& from, bool* shuttles = nullptr) const;
    // The armoury's things lying about aboard, into `stock`
    void StowLoose(std::map<std::string, int>& stock) const;
    // Whether the briefing says to take it
    bool KitWanted(ItemId item) const;
    // The briefing in a campaign
    void UpdateCampaignBriefing();
    // Why something cannot be taken
    std::string NoRoomFor(ItemId item) const;
    // The belt as long as the Webbing upgrade makes it
    void FitBelt();
    void ServeLocker(uint8_t player, const LockerMessage& ask);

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
    void StartBriefing(int part = 0);
    void JumpBriefing(float to);
    void PrepareBriefing(uint16_t site);
    std::string m_briefingMade; // what the briefing was last made from
    int m_hostHazard = 0;       // the hazard class the host has for it
    void UpdateOrders(float dt);
    void DrawBriefingScreens();
    // The ship's lesser screens (ShipMap::Panels), drawn from its state (PredationGameShipPanels)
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
    // The helm's screen
    void DrawHelmScreen(const std::string& clock);
    // One screen aboard drawn a frame, at most
    bool ShipScreensSeen() const;
    bool ScreensTurn();
    uint64_t m_screenDrawnFrame = 0;

    // Cinematics (PredationGameCinematics.cpp)
    void LoadCinematics();
    void RegisterCinematicCommands();
    // Everything a cinematic can be measured from, where it is now
    CinematicBindings CinematicBindingsNow() const;
    // Plays one, from so many seconds in
    void StartCinematic(const std::string& name, float from, bool film);
    bool PlayCinematic(const std::string& name, float from = 0.0f, bool film = false);
    // One playing that has the picture (a developer's)
    bool CinematicFilmed() const { return m_cine.Active() && m_cineFilm; }
    void StopCinematic(bool handBack);
    void UpdateCinematic(float dt);
    // The picture while one plays, or while it is handed back to the player's eyes
    bool CinematicCamera(glm::mat4& view, glm::vec3& eye, float dt, float gameplayFov);
    // Whether the players are held
    bool CinematicHoldsPlayers() const;
    bool CinematicHoldsWorld() const;
    void DrawCinematicOverlay();
    void DrawCinematicDebug();
    void DrawCinematicPaths(DebugDraw& draw);
    // The cinematic editor (a development build's)
    void OpenCinematicEditor(const std::string& name);
    void CloseCinematicEditor();
    void UpdateCinematicEditor(float dt);
    void DrawCinematicEditor();
    CinematicEditor::Context CinematicEditorContext();
    // Plays one for editing
    void PlayForEditing(const Cinematic& cinematic, float from);
    // The vehicles a cinematic moves, back where they rest
    void ParkVehicles();
    // Every menu and panel over the world closed, and the mouse taken back
    void CloseOverlays();

    bool CreaturesBelongHere() const;

    void ShuttleAboard(int& aboard, int& everybody) const;
    // A site chosen
    void BeginTransit();
    void ArriveOverSite();
    // Down to the site in the shuttle, everybody aboard
    bool LaunchFromShip(uint8_t player);
    // Where a player is put arriving aboard, and facing
    glm::vec3 ShipArrival(uint8_t player, float& yaw) const;
    void UpdateShip();
    void RegisterShipCommands();
    void RecoverFallen();
    // Where a player stands when they arrive at the site
    glm::vec3 MissionArrival(uint8_t player) const;
    // Whether a cinematic of that name is there to be played
    bool HasCinematic(const std::string& name) const { return m_cinematics.count(name) != 0; }
    // The vehicles' lamps put up and kept where their vehicles are shown
    void AttachVehicleLamps();
    void UpdateVehicleLamps();
    bool CineFindBound(const std::string& bind, CinePose& where) override;
    void CineMoveBound(const std::string& bind, const CinePose& pose) override;
    void CinePoseBound(const std::string& bind, const std::string& clip, float clipTime) override;
    void CineSound(const SoundEvent& sound, const glm::vec3* at) override;
    void CineMarker(const pred::Marker& marker) override;
    void CineParticle(const ParticleEvent& particle, const glm::vec3& at) override;
    void CineLight(const std::string& light, float intensity) override;
    // Whether somebody has one of these on them
    bool Carries(uint8_t player, ItemId item) const;
    // Whether anybody in the crew carries one
    bool CrewCarries(ItemId item) const;
    // What a circuit tester reads off a device's part
    std::string TesterReading(InteractionKind kind, int payload) const;
    // The shuttle's tool case
    void PutToolsInShuttle();
    // One set down on the tool shelf, lying straight on it
    void LayAlongShelf(int pickup);
    void TakeBackTools();
    // The optional goal's records drive, on its bench in another building (MissionPlan::extra)
    void PutRecordsOnSite();
    // Something big to carry off, on some sites (MissionPlan::Salvage), once
    void PutSalvageOnSite();
    int SalvageTaken(const std::string& area) const;
    // What has been brought back of it, into the hold (RecordExpedition)
    void StowSalvage(const std::string& area);
    // Whether an item is aboard the shuttle as it goes
    bool AboardShuttle(ItemId item, uint8_t aboard) const;
    // Whether the records drive is still lying anywhere on the site (not carried
    bool RecordsLying(glm::vec3* at = nullptr) const;
    float TorchIntensity() const;
    float TorchRange() const;
    float TorchInnerAngle() const;
    float TorchOuterAngle() const;

    void LoadUniverseData();
    bool OpenCampaign(const std::string& folder, std::string& error);
    bool BeginCampaign(const std::string& name, uint64_t seed, std::string& error);
    // The one chosen on the title
    bool OpenChosenCampaign(std::string& error);
    // Saved, if it is this machine's, and put away
    void CloseCampaign();
    void SaveCampaign(bool autosave, const char* why);
    // Something in it changed
    void CampaignChanged();
    void UpdateCampaign(float dt);
    void SendCampaign(int player = -1);
    void ApplyCampaignDocument(const std::string& text);
    void ApplyDocument(DocumentKind kind, const std::string& text);
    void SendSiteChoices(int player = -1);
    // What falls at the site and round the outpost, held so (site_weather)
    // Coming on over a while, or there at once
    void HoldSiteWeather(const std::string& kind, float amount, bool atOnce = true);
    void EaseHeldWeather(SiteMap& place, float dt) const;
    // The same, left to come in fronts
    void LetSiteWeather(const std::string& kind, float climate);
    void SendSiteWeather(int player = -1, bool atOnce = false);
    void ServeCampaignRequests();
    void DrawCampaignNotice();
    // A line under the middle of the screen for a moment
    void ShowCampaignNotice(const std::string& text);
    // Setting out on the course plotted (the helm, the map)
    void SetOut();
    void RegisterCampaignCommands();
    UniverseData m_universeData;
    Universe m_universe;
    CampaignState m_campaign;
    std::unique_ptr<CampaignStore> m_campaignStore;
    std::string m_campaignFolder; // where this machine saves it
    bool m_campaignOpen = false;
    bool m_campaignDirty = false;
    float m_campaignSendIn = 0.0f;
    float m_campaignClockIn = 0.0f;
    // "Saved", in the corner for a moment
    std::string m_campaignNotice;
    float m_campaignNoticeFor = 0.0f;
    bool m_campaignNoticeCentred = false;
    // The title's list of campaigns, read when the page opens
    std::vector<CampaignSlot> m_campaignSlots;
    struct SlotShown
    {
        std::string where;
        std::string system;
    };
    std::vector<SlotShown> m_campaignSlotShown;
    bool m_campaignSlotsRead = false;
    int m_campaignChoice = -1;
    char m_newCampaignName[32] = "";
    char m_newCampaignSeed[24] = "";

    enum class CampaignAction : uint8_t
    {
        None = 0,
        SetCourse,    // a = body, b = landing region
        CancelCourse,
        SetRegion,    // a = landing region
        SetSystemCourse,
        PlotCourse,      // a = body, b = landing region
        PlotSystem,
        Depart,          // set out on the course plotted
        Door,            // a = 1 open the boarding door, 0 shut it
        HoldMap,         // a = 1 take the navigation map, 0 give it up
        PlotOnward,
        // The ship's terminal (PredationGameContracts.cpp)
        TerminalView,
        AcceptContract,
        GiveUpContract,
        // The hold sold, at an outpost (Resources)
        SellCargo,
        // At an outpost
        BuyGood,
        FitUpgrade,
        BuySuit,
        BuyGun,
        FitGun, // aboard: one of them on or off its gun
        // At a Laboratory's bench
        StudySample,
        // At a Workshop's bench
        MakeSupply,
        // At an outpost's ship yard
        TakeShip,
        BuyModule,
        InstallModule,
        RemoveModule,
        PaintShip,
        // How this player has their suit made up
        WearSuit,
        // What an outpost stand or bench shows: a = which, b = its page, picked and scroll
        StandView
    };
    // Contracts, leads, the debrief and the ship's terminal
    void LoadContractRules();
    // The host: the set contracts of the home system one at a time, then others every few minutes
    void UpdateContracts(float dt);
    void OfferContract(uint64_t system, int body, int region, int set, const Contracts::Terms& terms, const std::string& after = {});
    void AnnounceContract();
    bool PickArea(uint64_t& system, int& body, int& region, bool forLead);
    float ContractDice();
    // Whether a contract's term has been kept so far this time down (Contracts::Rules::bonuses)
    bool TermKept(const std::string& term) const;
    // What a contract pays in kind, by name (CampaignState::Contract::thing)
    std::string PayText(const CampaignState::Contract& contract) const;
    std::string PayName(const std::string& thing) const;
    // The outposts in a system, by their areas' keys
    // `submerged`
    static std::string MissionTemplateOf(const LandingRegion& region, bool submerged = false);
    // The host, when the shuttle has gone from a site
    void RecordExpedition();
    const LandingRegion* FindArea(uint64_t system, int body, int region);
    std::string AreaName(uint64_t system, int body, int region);
    // Whether a world's sites are on the sea's floor
    bool SeaFloorWorld(uint64_t system, int body);
    std::string WorldName(uint64_t system, int body);
    // Where a station or a ship adrift is, in words
    static std::string StationWhere(const StarSystem& system, const Body& body);
    // What is open at an area
    const CampaignState::Contract* ContractAt(uint64_t system, int body, int region) const;
    const CampaignState::LogEntry* LeadAt(uint64_t system, int body, int region) const;
    // The terminal on the ops room's wall
    void BuildShipTerminal();
    void UpdateShipTerminal(float dt);
    bool TerminalPose(glm::vec3& eye, glm::vec3& target) const;
    // How far off a world is and about how long the ship takes to it, for a screen
    std::pair<std::string, std::string> Journey(uint64_t system, int body);
    ShipTerminal::Words TerminalWords();
    void TerminalPointer(const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel);
    void PressTerminal(const ShipTerminal::Press& press);
    // What a press of any of these screens asks of the host, and how its view is after it
    ShipTerminal::View PressScreen(ShipTerminal::View view, const ShipTerminal::Press& press);
    // An outpost's stands out on its ground
    struct Stand
    {
        struct Part
        {
            Entity entity;
            glm::vec3 at{0.0f}; // from the middle of its screen, which faces +z
            bool about = false;
        };
        ShipTerminal screen;
        ShipTerminal::View view;
        TextureHandle texture;
        Entity face;
        std::vector<Part> parts;
        std::vector<BodyHandle> bodies;
        CinePose at;
        bool shown = false;
        CinePose bench;
        bool fitted = false;
        glm::ivec2 hover{-1, -1};
        bool dirty = true;
        bool mine = false; // somebody here is at it
        bool used = false; // anybody is
        // The colour last sent from its wheel, and when
        int painted = -1;
        float paintedAt = 0.0f;
        // And the one pointed at, shown at once while the crew's own catches up
        int preview = -1;
        float previewAt = -10.0f;
        float pressedAt = -10.0f;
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
    void ShareStand(size_t which);
    // The keyboard, while somebody here types in the stores' search box
    void TypeSearch();
    // Whether a screen's scroll bar is held
    bool DragScreenBar(ShipTerminal& screen, const glm::ivec2& hover, bool clicked);
    bool m_barHeld = false;
    bool m_searching = false;
    std::array<char, ShipTerminal::kSearchLetters + 1> m_searchText{};
    bool DoTerminalAction(uint8_t player, CampaignAction action, int a, int b);
    void BroadcastTerminal(int player = -1);
    // What a stand shows, for everybody else to see over the shoulder of whoever is at it
    void BroadcastStand(size_t stand);
    static int PackView(const ShipTerminal::View& view) { return static_cast<int>(view.page) | (std::clamp(view.selected, 0, 1023) << 4) | (std::clamp(view.scroll, 0, 1023) << 14) | (std::clamp(view.count, 1, 63) << 24); }
    static ShipTerminal::View UnpackView(int packed)
    {
        return {static_cast<ShipTerminal::Page>(std::min(packed & 0xF, static_cast<int>(ShipTerminal::Page::Count) - 1)), (packed >> 4) & 1023, (packed >> 14) & 1023, (packed >> 24) & 63};
    }
    void ApplyTerminalEvent(const WorldEventMessage& event);
    // The boarding door's controls, inside and out
    void BuildHatchControls();
    void LightDoorControl(Entity lamp, Entity open, Entity shut, bool moving, bool locked, bool isShut);
    Entity m_hatchControls[ShipMap::kHatchControls];
    // What a plotted course is to, in a few words ("KEPLER-91 IV")
    std::string PlanName();
    // The sky's part of the scene's environment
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
    };
    // Who has the navigation map, the host deciding
    static constexpr uint8_t kNobody = 0xFF;
    uint8_t m_mapHolder = kNobody;
    // On the host, everybody at the map, the first to come to it first: it is theirs
    std::vector<uint8_t> m_mapAt;
    void LeaveMap(uint8_t player);
    void SendMapHolder(int player = -1);
    // What a player in the game is called, by number
    std::string NameOfPlayer(uint8_t player) const;
    // How long until the ship is in orbit where it is going (Travel::TimeLeft)
    float TravelTimeLeft();
    float m_timeLeft = 0.0f;
    double m_timeLeftAt = -1.0;
    // Everything the game puts on the ship's fittings
    void BuildShipControls();
    void ClearShipControls();
    std::vector<Entity> m_shipControls;
    void ApplyShipKind(const std::string& id);
    // Every ladder there is to climb
    std::vector<Ladder> m_ladders; // the site's, the ship's, then the outpost's
    // What can be used up
    void RebuildWorldObjects(bool keepLoose = false);
    // The helm, in the cockpit
    void BuildHelm();
    Entity m_helm;
    Entity m_helmScreen;
    TextureHandle m_helmTexture;
    // The map's three scales
    enum class MapLevel : uint8_t
    {
        Galaxy,
        System,
        Body
    };
    // Going to a scale
    void ShowMapGalaxy(const glm::vec3& focus, float distance);
    void ShowMapSystem(uint64_t system, int body);
    void ShowMapBody(int body);
    void ApplyMapGalaxy(const glm::vec3& focus, float distance);
    void ApplyMapSystem(uint64_t system, int body);
    void ApplyMapBody(int body, int region = -1);
    // A contract's place from anywhere on the map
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
    // Space as the windows show it (PredationGameSpace.cpp)
    uint64_t m_spaceSystem = 0;
    glm::quat m_spaceAttitude{1.0f, 0.0f, 0.0f, 0.0f};
    bool m_spaceAttitudeSet = false;
    // When (the campaign's clock) it was last worked out
    double m_spaceAttitudeAt = -1.0e9;
    // Between the stars last we looked, and just come into a system from there
    bool m_spaceCrossing = false;
    bool m_spaceArrived = false;
    float m_spaceTurnSpeed = 0.0f;
    // Leaning into its turns
    float m_spaceBank = 0.0f;
    float m_spaceBankWanted = 0.0f;
    glm::vec3 m_spaceCourse{0.0f};
    double m_spaceBankAt = -1.0e9;
    int m_spaceLeg = 0;
    int m_spaceOrbitBody = -1;
    double m_spaceOrbitSince = -1.0;
    glm::quat m_spaceSettleFrom{1.0f, 0.0f, 0.0f, 0.0f};
    // Coming into orbit
    float m_spaceApproachReach = 0.0f;
    int m_spaceApproachTo = -1;
    float m_spaceArriveReach = 0.0f;
    glm::mat3 m_spaceToWorld{1.0f};
    // How the stars last lay (Environment::starTurn)
    glm::mat3 m_spaceStarTurn{1.0f};
    float m_spaceShade = -1.0f; // how much of the sun is on the ship in space, or -1 before it is known
    glm::vec3 m_spaceSunLight{1.0f};
    // The planets and moons near enough to have a size
    struct SpaceBody
    {
        int index = -1;
        glm::vec3 direction{0.0f};
        float angle = 0.0f;
        float distance = 0.0f;
        float depth = 0.0f;
    };
    std::vector<SpaceBody> m_spaceBodies;
    // The lens the picture is taken with, for the bodies' view to match it
    float m_renderVerticalFov = 1.0f;
    float m_renderAspect = 16.0f / 9.0f;
    void RenderMapGalaxy(bgfx::ViewId sky, bgfx::ViewId lines, const glm::mat4& view, const glm::mat4& projection);
    void RenderMapSystem(const StarSystem& system, bgfx::ViewId sky, bgfx::ViewId bodies, bgfx::ViewId glow, bgfx::ViewId lines,
                         const glm::mat4& view, const glm::mat4& projection);
    void RenderMapBody(const StarSystem& system, bgfx::ViewId sky, bgfx::ViewId bodies, bgfx::ViewId glow, const glm::mat4& view,
                       const glm::mat4& projection);
    void DrawMapBars(const StarSystem* shown);
    void DrawMapGalaxyPanels();
    // The contracts taken on, over whatever the map shows
    void DrawMapJobs();
    const CampaignState::Contract* Job(uint64_t system, int body = -1) const;
    void DrawMapSystemPanels(const StarSystem& system);
    void DrawMapBodyPanels(const StarSystem& system);
    // Where an area of a body is on its globe, and whether it is day there now
    static glm::vec3 AreaOnGlobe(const LandingRegion& region);
    glm::vec3 SunOverBody(const StarSystem& system, const Body& body);
    // Where the ship is drawn on the globe of the body it is going round
    glm::vec3 ShipOverGlobe(const Body& body);
    // Asks for a course to another system
    void AskSystemCourse(uint64_t system);
    // Whether a system is on the ship's charts
    bool SystemCharted(uint64_t system);
    // The galaxy's charted places, worked out again when the campaign's knowledge changes
    std::vector<glm::vec3> m_mapChartCentres;
    size_t m_mapChartKnown = static_cast<size_t>(-1);
    // How the ship stands, in a line
    std::string ShipStatus();
    std::vector<SystemId> m_mapListed;   // the galaxy panel's list
    glm::vec3 m_mapListedFrom{1.0e9f};
    std::string m_mapListedFor;
    MapLevel m_mapLevel = MapLevel::System;
    uint64_t m_mapSystem = 0;
    uint64_t m_mapPickedSystem = 0;    // the system picked out on the galaxy map
    bool m_mapHasPickedSystem = false;
    uint64_t m_mapHoverSystem = 0;
    bool m_mapHasHoverSystem = false;
    int m_mapRegion = -1;              // the area picked out on a body
    int m_mapHoverRegion = -1;
    char m_mapSearch[32] = "";
    int m_mapDragButton = -1;          // which button is dragging the view, or -1
    float m_mapDragged = 0.0f;         // how far it has moved, in pixels
    std::vector<SystemId> m_mapNearSystems;
    glm::vec3 m_mapNearFrom{1.0e9f};
    float m_mapNearRadius = 0.0f;
    void OpenSystemMap();
    void CloseSystemMap();
    // Whether the map open here is only watched
    bool MapWatched() const;
    void RenderSystemMap();
    void DrawSystemMap();
    void DestroySystemMapTarget();
    void UpdateTravel(float dt);
    void AskCampaign(CampaignAction action, int a = 0, int b = 0, const std::string& text = {});
    bool DoCampaignAction(uint8_t player, CampaignAction action, int a, int b, const std::string& text = {});
    // In orbit of a body at last
    void ArriveAtBody(bool arriving = false);
    void ChooseLandingRegion(int region);
    const StarSystem* CurrentSystem();
    int DriveTier() const;
    // Her drive as she flies
    Travel::Drive ShipDrive() const { return {DriveTier(), Travel::Pace(m_campaign)}; }
    int SensorTier() const;
    // Every place on a world is known from the start
    bool RegionKnown(const Body& body, int region) const;
    bool RegionLandable(const Body& body, int region) const;
    // A station or a ship, up over the world
    bool RegionInSpace(const Body& body, int region) const;
    std::string SummaryOf(const Body& body) const;
    // What the place being gone to or stood on is called, and its conditions, for title cards
    SiteTitle PlaceTitle();
    SiteConditions PlaceConditions(float fogEnd);
    static PlanetLook LookOf(const Body& body);
    // Where the crew are, for the loading screen
    LoadingPlace PlaceToLoad();
    // Where the last one is kept
    static std::filesystem::path LastLoadingPlace();
    // And with the weather over each of its landing regions just now
    PlanetLook LookNow(const Body& body) const;
    // Space out of the windows in a campaign
    void SetSpaceSky(Environment& environment);
    // The planets and moons near enough to have a size, drawn over the sky (Renderer::kViewSkyBodies)
    // A station from its seed, for looking at
    StationOutside m_stationShown;
    uint16_t m_stationSeed = 0;     // the site in space seen beside the ship, or 0
    Transform m_stationAt;          // where it lies off her
    uint16_t m_stationAtOf = 0;     // and which it was worked out for
    bool FindStation();
    float m_stationNear = 0.0f;     // how far come up on, 0 to 1
    float m_stationMoved = -1.0f;
    float m_gateOpen = 0.0f;
    void ShowStation(float dt);
    void DrawSpaceBodies();
    // The world a site is on as a globe, in the site's own frame
    bool SiteGlobe(glm::mat3& bodyToSite, glm::vec3& centre, float& radius);
    // The land round the site as it is seen from high up, one colour in the light
    glm::vec3 SiteFarSeen();
    glm::vec3 SiteFarColour();
    // The globe round it lit as from space, for the land's colour to be drawn in on it
    glm::vec3 GlobeLight(const StarSystem& system, const Body& body) const;
    // Diving at the site out of the bay (ship_launch, riding it)
    bool DiveFrame(glm::quat& leaving, CinePose& start, glm::vec3& pad);
    bool m_diveKnown = false;
    glm::quat m_diveLeaving{1.0f, 0.0f, 0.0f, 0.0f};
    CinePose m_diveStart;
    glm::vec3 m_divePad{0.0f};
    // This frame's dive (SetSpaceSky)
    bool m_diveShown = false;
    glm::vec3 m_diveEye{0.0f};
    float m_diveGround = 0.0f;
    float m_diveSky = 0.0f;
    // The world under `eye` (in the site's frame) drawn next as the site's land goes on over it
    void SetFarWorld(const Body& body, const glm::dvec3& eye, const glm::vec3& centre, float radius, const glm::mat3& toSite, float depth, float everywhere, float ground,
                     float sky, const Environment& environment);
    // The site's own cloud and weather on the world it is on
    void SetFarClouds(const Body& body, float radius, const Environment& environment);
    static glm::vec2 SiteFarOffset(uint32_t seed);
    // The heading the shuttle comes in to the site on
    float m_diveApproach = 0.0f;
    bool m_diveApproachSet = false;
    glm::quat DiveApproach(float time) const;
    // The world under a site, round its land to the horizon
    void DrawSiteGlobe();
    // Standing at a hub
    void SetGroundSky(Environment& environment);
    // The sky over a place on a body, at the hour it is there
    void SetSkyOver(const StarSystem& system, const Body& body, int region, Environment& environment);
    // The cloud over a site, by its world and its weather
    static float SiteClouds(const Body& body, const SiteMap& ground, Environment& environment);
    // The hour of the day at a landing region, by where its star stands over it
    float LocalHour(const StarSystem& system, const Body& body, int region);
    // A site that is no place on a world (test_site)
    float m_siteHour = -1.0f;
    float m_wallHour = 11.0f;  // what its clocks show
    // How foggy it is at the site just now, 0 to 1
    float m_fogginess = 0.0f;
    // A new campaign starts in clear weather
    static float FirstDaysClear(double clock) { return glm::smoothstep(1200.0f, 1800.0f, static_cast<float>(clock)); }
    // Held by a creature
    glm::vec3 m_heldLookAt{0.0f};
    // How warm it is at a landing region, degrees Celsius
    static float RegionTemperature(const Body& body, const LandingRegion& region);
    SiteMap::Look SiteLookHere(uint16_t seed = 0);
    static SitePlan::SiteKind SiteKindOf(const LandingRegion& region);
    // The site a landing region is built as, the same as going down there makes
    static uint16_t SiteSeedOf(const LandingRegion& region);
    // The orbit scan's one-line read of a region
    std::string RegionRead(const LandingRegion& region) const;
    // How plain the signs of the organism are at a region (0 to 1)
    bool StartingWorld(const StarSystem& system, int body) const;
    float RegionSigns(const StarSystem& system, int body, int region) const;
    float ComplicationBudget();
    // How hard going down there looks from the ship (Difficulty)
    int RegionRisk(const StarSystem& system, int body, int region) const;
    // The ship itself on the ground (at a hub's field)
    bool ShipLanded() const;
    // Why the ship cannot leave the ground just now, or nothing
    std::string LeavingBlocked() const;
    // Or, given another doorway, anybody in that one's way
    bool DoorwayBlocked(bool (*inDoorway)(const glm::vec3&) = &ShipMap::InDoorway) const;
    // Whether a region is one the ship itself sets down at (a hub's field)
    bool RegionIsPort(const Body& body, int region) const;
    // Whether a cinematic of the ship on the ground is playing
    bool GroundCinematic() const;
    // Filmed where she is, her own outside away for the stage's (ShipMap::SetStageAtShip)
    bool StageAtShip() const;
    // The film of coming in beside a station or a ship adrift
    bool ComingAlongside() const { return m_cine.Active() && m_cine.Playing().name.starts_with("ship_arrive_"); }
    // How far into its dive at the planet the shuttle is, out of the ship's bay
    float LaunchDive() const;
    // Riding the shuttle between space and a site, what each draws its own way eased from one to the other: the light and the air, and the
    // clouds from a picture on the world (0) to the deck near to (1)
    static constexpr float kHandOver = 4.5f;
    void HandOverSky(Environment& now);
    float DeckNear() const;
    MapChoice m_skyMap = MapChoice::TestMap;
    int m_terminalOpen = -1; // how many contracts its screen last said it has
    std::shared_ptr<Environment> m_skyLast;
    std::shared_ptr<Environment> m_skyFrom;
    glm::quat m_skyCraft{1.0f, 0.0f, 0.0f, 0.0f};
    // How long that dive takes, seconds
    float LaunchDiveSeconds() const;
    // Whether the shuttle is flying, a cinematic carrying it
    bool ShuttleFlying() const;
    // The site gone to in the shuttle, coming down out of the sky to it (surface_insertion)
    bool m_arriveFlying = false;
    // The air burning round the shuttle as it goes into the atmosphere (or out of it)
    void UpdatePlasma(float dt);

    // Resources (PredationGameResources.cpp)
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
    // The armoury and refit
    ArmouryRules m_armouryRules;
    void LoadArmouryRules();
    std::map<std::string, int>& Stock();
    std::string OutpostHere() const;
    std::string StockName(const std::string& key) const;
    bool BuyGood(uint8_t player, int good, int count);
    bool FitUpgrade(uint8_t player, int upgrade);
    bool BuySuit(uint8_t player, int thing);
    bool BuyGun(uint8_t player, int thing, bool onlyFit);
    // The crew's guns with what the campaign has on them
    void FitGuns();
    // A module going into a slot, seen and heard from outside the ship
    void ShowFitting(float dt);
    std::string m_fitShip;
    std::vector<std::string> m_fitSeen;
    glm::vec3 m_fitAt{0.0f};
    float m_fitLeft = 0.0f;
    bool TakeShip(uint8_t player, int row);
    // The campaign's new ship flown in to the pad, everybody watching
    void BringShip();
    bool BuyModule(uint8_t player, int module);
    bool PaintShip(uint8_t player, int part, int colour);
    // How far on one of the ship's upgrades is, refits and modules together
    bool LampGlows() const { return m_campaignOpen && m_campaign.Upgrade("lamp") >= 3; }
    int ShipLevel(const char* upgrade) const { return m_campaignOpen ? m_armouryRules.Level(m_campaign, upgrade) : 0; }
    bool InstallModule(uint8_t player, int slot, int module);
    bool RemoveModule(uint8_t player, int slot);
    bool StudySample(uint8_t player, int sample);
    bool MakeSupply(uint8_t player, int recipe);
    // Many of something out of the hold, if there are that many
    bool TakeFromHold(const std::string& key, int count);
    // Research's
    std::vector<std::string> StudiedFoundOn(const std::string& biome) const;
    // The kinds of world a resource is found most on, as the Laboratory lists them
    std::string FoundOn(const ResourceDef& resource) const;
    CampaignState CampaignToSave();
    void ChargeWipe(CampaignState::Debrief& debrief, const std::string& area, const std::string& key);
    // The air burning round the craft going in
    float m_plasmaClock = 0.0f;
    float m_cameraLight = 0.0f;
    float m_plasmaHeat = 0.0f;
    glm::vec3 m_plasmaFlying{0.0f};
    glm::vec3 m_plasmaGlowAt{0.0f};  // and where that glow is, inside
    // The ship's surroundings as the campaign has it
    void UpdateShipGround();
    // The signs at the outpost the ship stands at
    void MakeHubSigns(const FieldLook& field, const std::vector<std::string>& name);
    void UpdateHubSigns(bool shown, const FieldLook& field, const std::vector<std::string>& name);
    void BuildOutpostGround(const FieldLook& field);
    // What there is at the outpost whose ground is made (outpost_find)
    std::vector<Outpost::Layout::Place> OutpostPlaces() const;
    // The outpost's buildings' insides and their doors taken away (m_outpostInteriors)
    void ClearOutpostInteriors();
    // An outpost as its owner has it (universe.json "owners")
    OutpostStyle StyleOf(const LandingRegion& region) const;
    std::string OperatorOf(const LandingRegion& region) const;
    std::string OperatorNumber(const LandingRegion& region) const;
    // What the globe says under an outpost
    std::string OutpostTag(const LandingRegion& region) const;
    // Which outpost is at a place, and what its sign says
    FieldLook FieldAt(const StarSystem* system, int body, int region, std::vector<std::string>* name = nullptr);
    // The one the ship sets down at: a pad with nobody on it, another than the last where there is one
    int OpenPad(const StarSystem* system, int body, int region);
    bool PadTaken(int body, int region);
    // Another outpost than the one there, round the ship (test_outpost)
    struct OutpostTest
    {
        uint32_t seed = 0; // none without one
        int pad = 0;
        std::string owner;
    };
    OutpostTest m_outpostTest;
    // The ground the next site is built on instead of its world's (site_terrain)
    std::string m_siteTerrainPreview;
    // On this world's biome
    std::string m_siteBiomePreview;
    // Its water (site_water)
    std::string m_siteWaterPreview;
    // How warm it is there (site_temperature), freezing its water below -2
    float m_siteTemperaturePreview = std::numeric_limits<float>::quiet_NaN();
    // How plain its organism signs are (site_signs)
    float m_siteSignsPreview = -1.0f;
    // What lives there (site_fauna)
    SiteFauna::Wanted m_siteFaunaPreview;
    // Its main building flooded (site_flood)
    bool m_siteFloodPreview = false;
    float m_siteFloodLevelPreview = -1.0f; // And how high, over its lowest floor
    glm::vec4 m_deckPreview{-1.0f, 0.0f, 0.0f, 0.0f}; // a test's cloud deck
    void MakeSign(const KestrelStation::Sign& sign, const std::string& name);
    std::vector<Entity> m_outpostSigns;
    std::vector<MeshHandle> m_outpostSignMeshes;
    bool m_outpostSignsBuilt = false;
    FieldLook m_outpostSignsField;
    std::vector<std::string> m_outpostSignsName;
    void PlayLeaving(bool fromGround);
    // The body and place the ship last stood at, for the ground and the sky while it leaves or arrives
    int m_groundBody = -1;
    int m_groundRegion = -1;
    // A cinematic to play when the one playing ends
    std::string m_cineAfter;
    // The stage ship's gear, as a cinematic puts it ("gear" markers)
    bool m_stageGear = false;
    // The stage ship's boarding stair, as a cinematic puts it ("stair" markers)
    bool m_stageStair = false;
    PlanetRenderer m_planets;
    // Soft blended sprites over the picture
    SpriteRenderer m_sprites;
    // What the sprites draw this frame
    std::vector<Sprite> m_airSprites;
    WaterRenderer m_water;
    // The clock the wind gusts by, for the plants
    float m_windClock = 0.0f;
    // How far the wind has carried the air along the ground, metres, a little each frame as it blows then
    float m_surfaceWet = 0.0f;
    float m_surfaceSnow = 0.0f;
    uint32_t m_surfaceWeatherSite = 0;
    // The site's weather as its world has it (SiteLookHere)
    float m_climateAmount = 0.0f;
    // How much of a site's weather is coming down at a time, and the storm coming to it if there is one
    float SiteWeatherAt(const SiteMap& site, double clock) const;
    // Lit by the light there is
    glm::vec3 WeatherColour(const SiteMap::Look& look) const;
    Weather::Front SiteFront(const SiteMap& site, double clock) const;
    float m_stormNow = 0.0f; // how hard the weather is falling out there now
    bool m_weatherHeld = false;
    std::string m_weatherWanted;
    float m_weatherWantedAmount = 0.0f;
    bool m_weatherSet = false; // chosen by a command, so sent to whoever joins
    // The shuttle out in it
    float m_shuttleOut = 0.0f;
    float m_rampOut = 0.0f; // since its ramp came down
    float m_shelterWet = 0.0f;
    float m_shelterSnow = 0.0f;
    // Lightning (UpdateLightning)
    float m_lightningIn = 1.0f;
    double m_lightningClock = -1.0;
    float m_lightningAge = -1.0f;
    float m_lightningDistance = 0.0f;
    float m_lightningSeed = 0.0f;
    float m_lightningFlash = 0.0f;
    glm::vec4 m_lightningBolt{0.0f};
    // The next strike's way round (degrees, as yaw) and how far, when asked for one (lightning_now)
    glm::vec2 m_lightningAim{-1.0f};
    SystemMapView m_mapView;
    bool m_mapOpen = false;
    bool m_mapFramed = false;
    std::set<uint32_t> m_mapJobsSeen;
    int m_mapSelected = -1;
    int m_mapHovered = -1;
    bgfx::FrameBufferHandle m_mapBuffer = BGFX_INVALID_HANDLE;
    // The picture of the world picked out on the map, when it is on file
    bgfx::FrameBufferHandle m_photoBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_photoTexture = BGFX_INVALID_HANDLE;
    bool m_photoReady = false;
    void RenderMapPhoto(const StarSystem& system, const Body& body, float turn);
    // The crew's own ship from over it, as the map marks it (ShipMap::TopView)
    void ShipMark(ImDrawList* draw, const ImVec2& at, const glm::vec2& way, float length, float fade = 1.0f);
    void UpdateShipMark();
    bgfx::TextureHandle m_shipMark = BGFX_INVALID_HANDLE;
    std::future<std::vector<uint8_t>> m_shipMarkMaking;
    std::string m_shipMarkKind;
    ShipHullLook m_shipMarkLook;
    // The same world on a terminal's page, read back from the card
    bgfx::TextureHandle m_shotRead = BGFX_INVALID_HANDLE;
    std::vector<uint8_t> m_shotPixels;
    std::string m_shotWanted;    // the picture asked for (ScreenPicture)
    int m_shotWantedFor = 0;     // frames it is still wanted
    double m_shotFrom = 0.0;     // and since when
    std::string m_shotFor;       // the one being read
    int m_shotReadIn = 0;        // frames until it is
    void RenderPlanetShot();
    void ExhaustSprites(std::vector<Sprite>& sprites) const;
    // The water thrown up where a leviathan's back breaks it
    void GiantWake(float dt);
    std::vector<glm::vec3> m_wakeWas; // its spine a moment ago
    float m_wakeIn = 0.0f;
    size_t m_wakeStep = 0;
    int m_makeSeconds = 25; // how long the inspector's orders last
    bool OnFile(const StarSystem& system, const Body& body) const;
    bgfx::TextureHandle m_mapTexture = BGFX_INVALID_HANDLE;
    uint16_t m_mapWidth = 0;
    uint16_t m_mapHeight = 0;
    float m_travelSendIn = 0.0f;
    uint32_t m_appliedTravels = 0;
    // The map everybody shares (PredationGameMapView.cpp)
    MapViewMessage m_mapShared;
    bool m_mapSharedSet = false;
    uint16_t m_mapSerial = 0;
    float m_mapSendIn = 0.0f;
    bool m_mapSendPending = false;
    std::array<int, kMaxPlayers> m_mapSerialSeen{-1, -1, -1, -1};
    int m_mapMovedBy = -1;
    float m_mapMovedFor = 0.0f;
    MapViewMessage MapSnapshot() const;
    // What CIRRA has on file of a system, in a few words
    std::string MapRecordsText(uint64_t system);
    void ApplyMapShared(const MapViewMessage& view);
    void UpdateSharedMap(float dt);
    // What the intercom last saw of the ship's travel, for saying what has just changed
    bool m_travelSeen = false;
    bool m_travelSeenUnderway = false;
    int m_travelSeenTarget = -1;

    // Multiplayer
    void RegisterNetCommands();
    void StopSession();
    // Runs the host or the client for one tick
    bool StepSession(const PlayerInput& input, float dt);
    // Builds a body for anyone who has appeared and animates everyone from their replicated state
    void SyncRemoteAvatars(float frameDeltaSeconds);
    void DrawNetworkPanel();
    const std::vector<RemotePlayerView>& RemotePlayers() const;
    // Brings the local player back
    void UpdateSounds(float dt);

    // The sounds of things happening (PredationGameSounds.cpp)
    static uint16_t SoundKey(const std::string& name);
    // Both say which voice it is, for a sound that is to be moved while it plays
    VoiceId PlayNamed(const std::string& name, const glm::vec3& at, float gain = 1.0f, float pitch = 1.0f,
                      bool positioned = true);
    // Heard here and, when hosting, by everybody else
    void ShareSound(const std::string& name, const glm::vec3& at, float gain = 1.0f);
    void HearSharedSound(const WorldEventMessage& event);
    // A sound from a player
    void PlayerSound(uint8_t player, const std::string& name, float gain);
    void QueueSound(float delay, const std::string& name, const glm::vec3& at, float gain, bool positioned = true);
    // 0 to 1, how far into looking through a scope
    float ScopeView() const;
    void DrawScope();
    void PlayReloadCues(const WeaponDefinition* weapon, bool empty, float from, float to, const glm::vec3& at,
                        bool positioned, float gain, int player);
    void PlayCues(const std::vector<WeaponSoundCue>& cues, float from, float to, const glm::vec3& at, bool positioned,
                  float gain, int player);
    void UpdateWorldSounds(float dt);
    void UpdateCreatureSounds(float dt);
    void UpdateAmbience(float dt);
    // The shuttle's and the ship's engines, heard running as long as they run
    void UpdateEngineSounds(float dt);
    // The birds calling from where they fly, and crickets in the grass at night
    void UpdateWildlifeSounds(float dt);
    // The nearest machine running, where a site has power
    void UpdateMachineSound(float dt);
    struct MachineHum
    {
        VoiceId voice = kInvalidVoice;
        const char* sound = "";
        glm::vec3 at{0.0f};
        float level = 0.0f;
    };
    MachineHum m_machineHum;
    float m_machineLook = 0.0f;
    std::vector<float> m_callsDue;
    struct Singer
    {
        glm::vec3 at{0.0f};
        float due = 0.0f;
        float pitch = 1.0f;
        bool there = false;
    };
    std::array<Singer, 4> m_singers;
    VoiceId m_shuttleEngine = kInvalidVoice;
    VoiceId m_shipEngine = kInvalidVoice;
    VoiceId m_visitorEngine = kInvalidVoice;
    float m_visitorEngineLevel = 0.0f;
    glm::vec3 m_visitorEngineAt{0.0f};
    float m_shuttleEngineLevel = 0.0f;
    VoiceId m_fallVoice = kInvalidVoice;
    float m_fallLevel = 0.0f;
    glm::vec3 m_fallAt{0.0f};
    float m_shipEngineLevel = 0.0f;
    // The ship as she was before this player had drives put on her, until it is shown
    std::optional<ShipHullLook> m_refitFrom;
    float m_shipLookFor = 0.0f; // how long the ship has stood as she looks
    VoiceId m_shipDrive = kInvalidVoice;
    float m_shipDriveLevel = 0.0f;
    float m_shipPush = 0.0f; // how hard the ship is pushing, eased
    bool m_shipBurning = false;
    float m_shuttleEnginePace = 0.0f;
    glm::vec3 m_shuttleEngineAt{0.0f};
    // Lightning in a storm
    void UpdateLightning(float dt, float storm);
    // The tension layer
    void UpdateTension(float dt);
    // The title's music
    void UpdateMusic(float dt);
    // The front end's small sounds
    void MenuSounds();
    // How much of the level is between the ears and a sound there, 0 to 1, for muffling it
    float OcclusionAt(const glm::vec3& at) const;
    // How much of a voice from a mouth there gets through what is between: a floor most of it, a wall less
    float VoiceOcclusionAt(const glm::vec3& mouth) const;
    VoiceId PlaySound(SoundId sound, const glm::vec3& at, float gain = 1.0f, float pitch = 1.0f,
                      bool positioned = true, bool helmet = false);
    // Reads Data/footsteps.json and the clips it names
    void LoadFootsteps(AudioEngine& audio);

    // Proximity voice
    void UpdateVoice(float dt);
    // On your own, with something about that can hear the microphone
    bool ListenedToAlone() const;
    // The loopback test
    void UpdateMicrophoneTest(float dt);
    void StopTalking();
    // Plays or updates a speaker's stream
    float HearVoice(uint8_t speaker, const std::vector<uint8_t>& frame, bool play = true, uint8_t radio = 0, int sequence = -1);
    // The channel this player's radio is on, the one it is turned to next, and who was last heard over it
    int m_radioChannel = 1;
    int m_radioStep = 1;
    uint8_t m_radioFrom = 0xFF;
    float m_radioHeard = 0.0f;
    VoiceId m_radioStatic = kInvalidVoice;
    // Fires left burning at a wreck, and its torn cables
    void UpdateWreckFires(float dt);
    float m_wreckFireIn = 0.0f;
    float m_wreckSparkIn = 0.0f;
    void DrawRadioScreen(ImageData& out, int high, const glm::vec3& here) const;
    // How well a radio at one place is heard at another: far off, through the ground and in a storm less
    float RadioStrength(const glm::vec3& from, const glm::vec3& to) const;
    // Talking with the hand radio held up
    bool TalkingOnRadio() const;
    // How far up to the helmet the radio has been brought, and where that is from where it is carried
    float m_radioRaise = 0.0f;
    float m_radioTalked = 0.0f; // seconds yet that it stays up between words
    float m_radioKnob = 0.0f;   // how far round its knob is, degrees
    // The radio in the hand: its knob at the channel, and up at the helmet as far as it has been brought
    ItemPose WithRadio(ItemPose pose) const;
    // A voice is heard by the creatures only raised
    static float VoiceReach(float peak);
    // One clip from the given surface, and that surface's loudness folded into `gain`
    SoundId PickFootstep(float& gain, int surfaceIndex) const;
    // Which surface a position is standing on
    int SurfaceIndexAt(const glm::vec3& position) const;
    // The world's own ground a place is on
    const SiteMap* GroundHere(const glm::vec3& at) const;
    // The land whose water is the one about: the outpost's by the ship, else the site's
    const SiteMap& WaterLand() const { return m_map == MapChoice::Ship && OutpostStanding() ? m_outpostGround : m_facility; }
    // Which ground everybody is on, a site's or an outpost's
    uint32_t GroundSeed() const { return m_map == MapChoice::Ship && OutpostStanding() ? 0x10000u | m_outpostGround.Seed() : m_facility.Built() ? m_facility.Seed() : 0u; }
    // The sound panel
    void DrawSoundPanel();
    void UpdateMantleStow();
    // Whether the hands are busy with something that is not the inventory
    bool HandsAreFree() const { return !m_mantleStowing && m_mySeat < 0; }
    void RespawnLocalPlayer(const glm::vec3& position);
    // The name to join or host under
    std::string PlayerName() const;

    Application* m_app = nullptr;
    Scene m_scene;

    PlayerController m_player;
    PlayerBody m_body;
    glm::vec3 m_spawnPoint{0.0f, 0.5f, TestMapSpec::kSpawnZ};
    glm::vec3 m_renderEye{0.0f};
    // Which way the picture looks
    glm::vec3 m_renderForward{0.0f, 0.0f, -1.0f};
    // How far out in the open air that eye is, 0 under a roof to 1 outside
    float m_eyeOutdoors = 1.0f;
    float m_outdoorsShare = 1.0f; // the same before it is eased, 0 to 1 at an even pace
    float m_stormShown = 1.0f;    // how much of the storm's air is seen, and how near it comes
    float m_stormNear = 1.0f;
    glm::vec3 m_cavernSky{0.0f}; // the sky's light over the cave a site stands in
    float m_zoneCave = 0.0f; // the ears in the cave a site stands in
    glm::vec3 m_eyeOutdoorsAt{0.0f};

    ItemDatabase m_items;
    ItemIcons m_itemIcons;
    Inventory m_inventory;
    static constexpr int kBeltSlots = 6; // And the Webbing upgrade's one or two more

    // The weapon simulation is deliberately separate from the controller
    WeaponDatabase m_weaponData;
    WeaponState m_weapon;
    std::vector<FireEvent> m_shots;
    // Where the last few rounds went, purely so they can be drawn
    struct Tracer
    {
        glm::vec3 from{0.0f};
        glm::vec3 origin{0.0f};
        glm::vec3 to{0.0f};
        bool hit = false;
        // Which way the surface it hit faces
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        float age = 0.0f;
        // Whether what it struck was a fixed surface
        bool surface = false;
        // What it struck
        BodyHandle body;
        // Set once the round has arrived and its hole has been placed
        bool marked = false;
        bool anchored = false;
        glm::vec3 localTo{0.0f};
        glm::vec3 localNormal{0.0f, 1.0f, 0.0f};
    };
    // Records where a tracer's round struck in the frame of the body it struck, if that body moves
    void AnchorTracer(Tracer& tracer) const;
    void AddTracer(Tracer& tracer);
    std::vector<Tracer> m_tracers;
    // Heard where a round landed
    void PlayImpact(const Tracer& tracer);
    bool DroneNear(const glm::vec3& at) const;
    // Out of something shot, `way` the round was going
    void Bleed(const glm::vec3& at, const glm::vec3& way, const glm::vec3& off);
    // Blood left on a surface, the oldest going when there is too much
    struct BloodStain
    {
        Entity entity;
        MeshHandle mesh;
        float age = 0.0f;
    };
    // The mesh of a mark: its own shape laid on what is solid, or a flat one where it is thrown on by the picture's depth
    BulletHolePlacement LayMark(const MeshData& shape, const glm::vec3& at, const glm::vec3& out, float spin, float size) const;
    enum class Splash : uint8_t
    {
        Splat,
        Drop,
        Drips // several drops close together, as off something walking
    };
    void Stain(const glm::vec3& at, const glm::vec3& normal, const glm::vec3& way, float size, Splash kind);
    struct Bleeding
    {
        float health = -1.0f;
        float left = 0.0f; // seconds
        float next = 0.0f; // metres
        float still = 0.0f;
        glm::vec3 at{0.0f};
    };
    std::unordered_map<int, Bleeding> m_bleeding; // by the creature's net id
    void ClearStains();
    std::vector<BloodStain> m_stains;
    std::vector<MeshData> m_stainShapes;
    size_t m_nextStain = 0;
    void UpdateParticles(float dt);
    void MuzzleSmoke(const glm::vec3& at, const glm::vec3& way);
    // Flashes and rounds in flight
    void ShotSprites(std::vector<Sprite>& out) const;
    // The light there is on something in the air
    glm::vec3 AirLight(const glm::vec3& at) const;

    // Bullet holes, as a ring of entities that are moved
    static constexpr size_t kMaxBulletHoles = 256;
    std::vector<Entity> m_bulletHoles;
    // What each hole is stuck to, and where on it
    struct HoleAttachment
    {
        BodyHandle body;
        glm::vec3 localPosition{0.0f};
        glm::quat localRotation{1.0f, 0.0f, 0.0f, 0.0f};
    };
    std::vector<HoleAttachment> m_bulletHoleAttachments;
    size_t m_nextBulletHole = 0;
    // The crater every hole starts from, and one mesh per slot in the ring
    MeshData m_bulletHoleShape;
    std::vector<MeshHandle> m_bulletHoleMeshes;
    void PlaceBulletHole(const glm::vec3& at, const glm::vec3& normal, BodyHandle on = {});
    void ClearBulletHoles();
    void FollowBulletHoles();
    InteractionSystem m_interactions;
    WorldObjects m_world;
    // -1 when not hidden
    ItemId m_heldItem = kInvalidItem;
    float m_itemDraw = 1.0f; // how far it has been taken out
    float m_itemStow = 1.0f; // and how much of putting it away is left
    float m_useAsked = 0.0f; // seconds a use pressed while it was coming out is still wanted
    // The sounds of a motion between two moments of it
    // What is heard of it since, and how hard the view is pushed with that
    glm::vec3 PlayCues(const ItemUse& motion, float before, float now, const glm::vec3& at, float gain);

    // Using what is in the hand (PredationGameItems.cpp)
    struct ItemUseState
    {
        bool active = false;
        ItemId item = kInvalidItem;
        bool second = false;   // the second half of a use
        bool released = false; // the flare has left the hand
        float time = 0.0f;
        float seconds = 1.0f;
        uint8_t target = 0xFF; // who is being patched up, 0xFF for yourself
        uint16_t door = ItemUseMessage::kNoDoor; // which is being opened
    };
    ItemUseState m_itemUse;
    void UpdateItemUse(float dt);
    void StartItemUse(const ItemDefinition& item);
    void FinishItemUse();
    void StopItemUse();
    // The host deciding what a use did, for anybody
    void HandleItemUse(uint8_t player, const ItemUseMessage& use);
    void ApplyHeal(uint8_t user, uint8_t target, float amount);
    void UnlockDoor(int door, uint8_t player);
    void OnItemUsedEvent(const WorldEventMessage& event);
    void TellItemUse(uint8_t phase, const ItemDefinition& item, float amount = 0.0f);
    // Other people's uses in progress, for their hands, and who is holding a lit flare and for how long
    struct RemoteUse
    {
        ItemId item = kInvalidItem;
        bool second = false;
        float time = 0.0f;
        float seconds = 1.0f;
        bool onOther = false;
    };
    std::map<uint8_t, RemoteUse> m_remoteUses;
    std::map<uint8_t, float> m_flareHeldBy;
    void UpdateRemoteItemUse(RemoteAvatar& avatar, uint8_t id, float dt);
    // The torch's cell
    float m_torchCharge = 1.0f;
    // This time down, the host's
    float m_downFor = 0.0f;
    bool m_downShot = false;
    bool m_downHurt = false;
    float TorchStrength() const;
    // Seconds left on the flare burning in this player's own hand, 0 when there is none
    float m_flareBurn = 0.0f;
    int m_flareSlot = -1;
    // Flares burning where they were thrown, on every machine
    // How a loose thing was moving a tick ago, to hear it strike what it lands on
    struct Knock
    {
        glm::vec3 velocity{0.0f};
        float quiet = 0.0f;
        bool moving = false;
        bool wet = false;
    };
    std::vector<Knock> m_pickupKnocks;
    void UpdateKnocks(float dt);
    void HearKnock(Knock& knock, BodyHandle body, float mass, float dt);
    struct BurningFlare
    {
        // Its case, and the tip that burns
        std::vector<Entity> parts;
        Entity tip;
        BodyHandle body;
        float burn = 0.0f;
        float spent = 0.0f;
        float noiseIn = 0.8f;
        VoiceId hiss = kInvalidVoice;
        Knock knock;
    };
    std::vector<BurningFlare> m_burningFlares;
    // Things loose in water borne up as much as they are in it, and slowed by it
    void UpdateFloating(float dt);
    std::vector<MeshHandle> m_flareMeshes;
    void ThrowFlare(uint8_t player, const glm::vec3& from, const glm::vec3& velocity, float burn, bool announce);
    void UpdateFlares(float dt);
    void ClearFlares();
    // Whether the flare in this player's hand is alight, from the moment it is struck
    bool FlareLit() const;
    // Each burning flare's end, and how strongly it burns
    void FlareEnds(const std::function<void(const Transform&, float)>& each) const;
    void GatherItemLights(std::vector<PunctualLight>& lights) const;
    // How lit a point is by flares, burning or held, 0 to 1
    float FlareLightAt(const glm::vec3& point) const;

    // Burners and what they set alight (PredationGameFire.cpp), run alike on every machine; the host alone hurts anybody
    struct Burner
    {
        float left = 0.0f; // seconds since its last puff, counting down
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        float noiseIn = 0.0f;
        VoiceId roar = kInvalidVoice;
        VoiceId hiss = kInvalidVoice;
    };
    struct Alight
    {
        float left = 0.0f;
        int by = -1;
        glm::vec3 from{0.0f};
        float owed = 0.0f; // harm not yet done
        float tick = 0.0f;
        float licks = 0.0f;
        // Where on the giant
        glm::vec3 at{0.0f};
        BodyHandle body;
        // Where the creature was last, once it has been anywhere
        glm::vec3 was{0.0f};
        bool placed = false;
    };
    static constexpr uint16_t kGiantAlight = 0xFFFF;
    Flames m_flames;
    std::map<uint8_t, Burner> m_burners;
    std::map<uint16_t, Alight> m_alight; // creatures, by their net id
    std::map<uint8_t, float> m_fireBurns;
    VoiceId m_fireVoice = kInvalidVoice;
    void FlamePuff(uint8_t player, const WeaponDefinition& weapon, const glm::vec3& from, const glm::vec3& origin, const glm::vec3& to, bool surface,
                   const glm::vec3& normal, BodyHandle body);
    void BurnThings(float dt);
    void UpdateFire(float dt);
    void FireSprites(std::vector<Sprite>& out) const;
    void GatherFireLights(std::vector<PunctualLight>& lights) const;
    float FireLightAt(const glm::vec3& point) const;
    void ClearFire();
    // Under the water there is to swim in
    bool Drowned(const glm::vec3& at) const;
    // A creature hurt by somebody: what it, and those of its kind watching, make of it
    void CreatureHurt(Creature& creature, float amount, int by, const glm::vec3& from, BodyHandle hit, const char* how);
    int m_hidingSpot = -1;
    // Stepping into a locker, or shoved out of it by its door
    struct LockerStep
    {
        float t = -1.0f;
        bool leaving = false;
        int door = -1;
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        float fromYaw = 0.0f;
        float toYaw = 0.0f;
    };
    LockerStep m_lockerStep;
    void UpdateLockerStep(float dt);
    glm::vec3 LockerOut(const WorldObjects::HidingSpot& spot) const;
    bool m_inventoryOpen = false;
    // What the hotbar last named over itself, and for how much longer
    int m_namedSlot = -2;
    ItemId m_namedItem = kInvalidItem;
    float m_namedFor = 0.0f;

    // First person for play, third person for watching the body animate, fly to inspect the level
    enum class CameraMode : uint8_t
    {
        FirstPerson,
        ThirdPerson,
        Fly
    };
    CameraMode m_cameraMode = CameraMode::FirstPerson;
    float m_thirdPersonDistance = 3.2f;
    // Where the body was last posed from (PlayerView::renderPosition)
    glm::vec3 m_bodyPosedAt{0.0f};
    // Third-person orbit, applied on top of the look angles
    float m_orbitYaw = 0.0f;
    float m_orbitPitch = 0.0f;

    void SetCameraMode(CameraMode mode);
    // First person, third person, free
    void NextCamera();
    const char* CameraModeName() const;

    FlyCamera m_camera;

    // The model and animation editor
    ModelEditor m_editor;

    // Mouse capture has exactly one owner
    bool m_wantMouseCaptured = true;
    bool m_mouseCaptured = false;
    bool m_windowFocused = true;
    bool m_discardNextMouseDelta = false;

    // Look angles are sampled every frame, outside the fixed tick
    float m_lookYaw = 0.0f;
    float m_lookPitch = 0.0f;

    // Latched between frames so a press that happens between two ticks is never dropped
    bool m_jumpLatch = false;
    bool m_crouchPressLatch = false;
    bool m_pronePressLatch = false;
    // Debug stance override
    glm::vec2 m_debugMove{0.0f};
    // feet_check
    // A reload request holds for a moment
    int m_reloadLatch = 0;
    // A fire press seen by the frame, held until the next fixed tick has used it
    bool m_firePressLatch = false;
    bool m_clickSpent = false; // on a menu, until it is let go of
    // Console-driven trigger
    int m_debugTriggerTicks = 0;
    // The camera going with the hands
    ViewMotion m_viewMotion;
    // An item's click or catch, felt as it is heard
    // How long what is in the hands takes to go away before they climb
    static constexpr float kClimbStowSeconds = 0.14f;
    float m_aimWas = 0.0f;
    void UpdateViewMotion(float dt);
    // Visual recoil
    float m_weaponKick = 0.0f;
    // Runs 0 to 1 as a weapon is brought up
    float m_weaponDraw = 1.0f;
    // A clip held still, to look at it
    std::string m_heldClip;
    float m_heldClipAt = 0.0f;
    // How far a weapon in the hands has been put away
    float m_weaponHolster = 1.0f;
    // The last frame's length, for presentation timers that live outside the fixed tick
    float m_lastFrameSeconds = 1.0f / 60.0f;
    int m_ammoSlot = -1;
    // Console-driven aim
    bool m_debugAim = false;
    // True only while the right button is held in the editor
    bool m_editorLooking = false;
    bool m_forceCrouch = false;
    bool m_forceProne = false;
    // A lean held from the console, for testing without a keyboard
    bool m_forceLeanOn = false;
    float m_forceLean = 0.0f;
    bool m_crouchToggleState = false;
    bool m_toggleSwimming = false; // swimming as the toggles were last read back
    bool m_proneToggleState = false;
    bool m_sprintToggleState = false;

    // Another player's body on this machine
    struct RemoteAvatar
    {
        uint8_t id = 0xFF;
        bool cineHidden = false;
        PlayerBody body;
        PlayerState state;
        PlayerView view;
        HeldFollow hold;
        bool built = false;
        bool collapsed = false;
        glm::vec3 deathPush{0.0f};
        uint8_t heldItem = 0xFF;
        float itemDraw = 1.0f;
        float radioRaise = 0.0f;
        float radioTalked = 0.0f;
        float itemStow = 1.0f;
        // Firing is an event
        float weaponKick = 0.0f;
        float weaponCycle = 1.0f;
        // Whether their torch is lit, straight off the wire
        bool torchOn = false;
        // Raised the moment something arrives in their hands
        float weaponDraw = 1.0f;
        float weaponHolster = 1.0f; // how much of putting it away is left
        glm::vec3 drawn{0.0f};
        bool drawnValid = false;
        // Where they are looking, eased the same way and for the same reason
        float lookYaw = 0.0f;
        float lookPitch = 0.0f;
        bool lookValid = false;
        glm::vec3 mantleEdge{0.0f};
        float mantlePhase = 0.0f;
        // Their walk cycle last frame, for their footsteps
        float lastStridePhase = 0.0f;
        float fallingAt = 0.0f; // metres a second, last frame
    };
    Screen m_screen = Screen::Title;
    bool m_paused = false;
    // Whether the settings panel is showing, on whichever screen is up
    bool m_settingsOpen = false;
    // A settings tab asked for from outside, pushed into the tab bar once
    std::string m_settingsTab;
    int m_settingsPage = 0;
    float m_codeCopiedFor = 0.0f;
    glm::vec3 m_lensAt{0.0f};
    float m_lensUnder = 0.0f;
    // The craft ridden in, as it was last frame
    glm::dmat4 m_craftWas{1.0};
    bool m_ridingBefore = false;
    bool m_aimToggleState = false;
    float m_leanToggleState = 0.0f;
    // Which page of the menu is showing
    enum class TitlePage : uint8_t
    {
        Root,
        Browse,        // joining somebody else's game
        NewCampaign,   // beginning one, and hosting it
        LoadCampaign,  // carrying one on, and hosting it
        Credits
    };
    TitlePage m_titlePage = TitlePage::Root;
    // The title's first choice
    enum class TitleMode : uint8_t
    {
        Choose,
        Solo,
        Multiplayer
    };
    TitleMode m_titleMode = TitleMode::Choose;
    bool m_openWhenPlaying = false;
    LanListener m_browser;
    LanBeacon m_beacon;
    // This machine's lobby
    LobbyClient m_lobby;
    // A guest's transport while it is still finding the host, before the game has it
    std::unique_ptr<Transport> m_joinTransport;
    // What this machine's game is called in the list on other machines on this network
    char m_lobbyName[24] = "";
    // Which games on the network have already been mentioned in the log
    std::vector<std::string> m_seenOnLan;
    PortMapper m_ports;
    bool m_portsAnnounced = false;
    // The host is in the lobby, waiting for everybody, and has not started the game
    bool m_inLobby = false;
    bool m_micTest = false;
    // Whether the microphone.s output is actually leaving this machine this frame
    float m_voiceSendingFor = 0.0f;
    bool m_voiceSending = false;
    std::string m_rebinding;
    StreamId m_micTestStream = kInvalidStream;
    float m_micTestLevel = 4.0f;
    bool m_torchOn = false;

    // What was pasted into the join box
    char m_joinInput[1400] = "";
    // Frames left before a deferred hold report
    float m_titleClock = 0.0f;
    float m_titleStep = 0.0f;
    float m_titleShownFor = 0.0f;
    // Which way round the ship the title's camera looks from, on average
    static constexpr float kTitleAngle = 0.6f;
    // The boot screen shown once, when the game starts, and the title's "press any key"
    float m_bootClock = 0.0f;
    bool m_bootDone = false;
    bool m_titleAwake = false;
    bool m_bootForced = false; // the boot command
    int m_bootCard = 0;        // which of its cards is up
    bool DrawBootScreen();
    void DrawTitleSplash();
    // The title's own menu
    void DrawTitleMenu();
    // How far each of its entries has come up under the pointer, 0 to 1, for easing it in and out
    std::map<std::string, float> m_titleHover;
    std::string m_titleHoveredEntry;
    // Kept between visits to the menu so rejoining the same friend does not mean typing the address again
    char m_joinAddress[64] = "127.0.0.1";
    int m_joinPort = kDefaultPort;
    int m_hostPort = kDefaultPort;
    // What other players see this one called
    char m_playerName[24] = "operator";
    std::string m_titleStatus;

    SessionMode m_sessionMode = SessionMode::Offline;
    NetHost m_host;
    // The water there is to swim in where the player is (WaterQuery), the site's
    WaterQuery m_swimWater;
    bool m_swimWaterSet = false;
    // What runs in a site in space, worked out from its power and its console
    struct HullState
    {
        bool power = true;
        bool gravity = true;
        bool air = true;
    };
    HullState HullNow() const;
    // In the site's shuttle with its ramp up: her own weight and air, whatever the station has
    void UpdateHull(float dt);
    bool m_hullWeight = true; // no part of the place in space without any
    bool m_hullBack = false;  // its power, and so the weight, back
    uint32_t m_hullOf = 0;    // whose rooms the physics has as weightless
    bool Adrift(const glm::vec3& at) const;
    // Whether there is no air at a place at a site
    bool NoAirAt(const glm::vec3& at) const;
    // Or nothing for a fire to burn on: under water too
    bool Smothered(const glm::vec3& at) const { return Drowned(at) || NoAirAt(at); }
    // What somebody afloat hears through their own suit
    void HearAfloat(float dt);
    VoiceId m_jetVoice = kInvalidVoice;
    float m_jetHeard = 0.0f;
    void ShowAdrift(float dt);
    float m_adriftSpark = 1.0f;
    // What is left loose in a hull with no weight, drifting about its rooms until its weight is back
    struct Floater
    {
        std::vector<Entity> parts;
        BodyHandle body;
        glm::vec3 centre{0.0f};
    };
    std::vector<Floater> m_floaters;
    bool m_cabinHeld = true; // the shuttle has its weight
    uint32_t m_floatersOf = 0;
    float m_floaterNudge = 0.0f;
    void MakeFloaters();
    void ClearFloaters();
    void UpdateFloaters(float dt);
    struct JetFeel
    {
        float strength = 0.0f;
        glm::vec3 was{0.0f};
        glm::vec3 push{0.0f};
    };
    std::array<JetFeel, 256> m_jetFeel{};
    // The gas out of each suit's pack, fixed to it
    void JetSprites(std::vector<Sprite>& out) const;
    float m_gripHeard = 0.0f; // seconds until another is heard
    bool m_smotheredWas = false;
    // How far into a hull's own light the eye is, eased
    float m_hullInside = 0.0f;
    float m_skyClear = 0.0f; // out in space, nothing overhead shading what is under it
    std::array<bool, 256> m_jetsSpent{};
    float m_hullSettling = 0.0f; // seconds left of its weight coming back
    float m_wading = 1.0f; // how the water it stands in slows it, 1 for not at all
    // The sea's waves at the site, as its wind and weather raise them, and their clock
    Waves m_seaWaves;
    float m_waveClock = 0.0f;
    void UpdateWater();
    // How far under the water the eye is, 0 to 1
    float m_underwater = 0.0f;
    // The picture's under water, apart from the head's
    float m_viewUnder = 0.0f;
    float m_wetLens = 0.0f; // water on the visor
    float m_visorRain = 0.0f;
    glm::vec4 m_waterline{0.0f}; // x = the surface over the eye
    // Whether it is in a dry room of a building on the sea's floor
    bool m_eyeSealed = false;
    // Where the site's own doors begin among the world's (WorldObjects::Doors)
    size_t m_facilityDoorsFirst = 0;
    // How full of the sea each of the site's lockouts is now, from its doors
    void UpdateLockouts();
    // The room round the eye no daylight gets into, with the shuttle where it is drawn
    void SetShutRoom();
    // The door of an airlock behind whoever is in it, shut by itself once they are all clear of it
    void UpdateAirlocks(float dt);
    void AirlockLights(std::vector<PunctualLight>& lights) const;
    void AirlockSteam(std::vector<Sprite>& out) const;
    // How far the air is gone from an airlock where the ears are, 0 to 1
    float AirlockEmptied(const glm::vec3& at) const;
    std::vector<float> m_airlockHeld;
    std::vector<uint8_t> m_airlockOpen; // how each airlock's open door was opened
    int m_debugCompanion = 0; // sky_companion
    std::string m_debugPlanetWeather; // planet_weather
    float m_debugEclipse = 0.0f; // sky_eclipse
    void PreviewCompanion(Environment& environment, const glm::vec3& first, const glm::vec3& starLight) const;
    void SiteWaterLook(glm::vec3& tint, float& clarity) const;
    // How far the day reaches down through the site's water (Environment::waterReach)
    float SiteLightReach() const;
    // Under water, the flecks of what the water carries round the eye, drifting
    void MarineSnow(std::vector<Sprite>& out) const;
    NetClient m_client;
    std::vector<std::unique_ptr<RemoteAvatar>> m_avatars;
    uint32_t m_networkTick = 0;
    float m_worldStateTimer = 0.0f;
    size_t m_movingSentTo = 0; // which pickup the next message starts from
    size_t m_stillSentTo = 0;
    glm::vec3 m_deathImpulse{0.0f};
    float m_respawnTimer = 0.0f;
    std::map<uint8_t, float> m_remoteRespawnTimers;
    // Dead, the drone this player drives
    SupportDrone m_supportDrone;
    float m_droneArrivesIn = -1.0f;
    bool m_deadForGood = false;
    // In a drone by the `drone` command
    bool m_playingDrone = false;
    std::map<uint8_t, SupportDrone> m_remoteDrones;
    std::vector<glm::vec3> m_shadowWas; // where what casts a shadow as it moves was a frame ago
    // The host's
    std::map<uint8_t, float> m_droneSwatCooldown;
    std::map<uint8_t, glm::vec3> m_droneHeardAt;
    // How long everybody has been down for good, and, on every machine, how long until they are back
    float m_wipeTimer = 0.0f;
    float m_everybodyDownFor = 0.0f;
    // The mission
    MissionPlan m_missionPlan;
    // What the mission is for, step by step, as data (Assets/Data/missions.json)
    Objectives::Library m_objectiveLibrary;
    Objectives::Graph m_objectives;
    MissionState m_mission;
    MissionProps m_missionProps;
    // A survey set up by hand
    void PutMarkersInShuttle();
    bool PerformSurveyInteraction(int index, uint8_t player);
    void UpdateSurvey(float dt);
    void BroadcastSurvey(bool quiet, int player);
    void ApplySurveyEvent(const WorldEventMessage& event);
    // Something a player carries used up in the world
    void SpendItem(uint8_t player, ItemId item);
    void RemoveOne(ItemId item);
    // A server rack's drive bay worked
    bool PerformRackInteraction(int control, uint8_t player);
    void PutCopyUnitInShuttle();
    // Something the work wants, lying in its place in the shuttle's crate until it is taken
    void PutInCrate(ItemId item, size_t slot);
    void LieInCrate(int pickup, size_t slot);
    // A plant's chain worked
    bool PerformPlantInteraction(int control, uint8_t player);
    ItemId m_fuelItem = kInvalidItem;
    // A beacon and samples
    glm::vec3 HighGround() const;
    void PutBeaconParts();
    bool PerformBeaconInteraction(int control, uint8_t player);
    bool PerformSampleInteraction(int control, uint8_t player);
    void UpdateSamples(float dt);
    std::array<ItemId, 3> m_beaconItems{kInvalidItem, kInvalidItem, kInvalidItem};
    ItemId m_drillItem = kInvalidItem;
    ItemId m_coreItem = kInvalidItem;
    float m_drillCoolIn = 0.0f;
    ItemId m_boardItem = kInvalidItem;
    ItemId m_copyItem = kInvalidItem;
    ItemId m_hotItem = kInvalidItem; // the one that gives off radiation
    std::vector<glm::vec3> m_hotDrums;
    // Where each of the crew has just been, for what grows to stand up again behind them
    std::unordered_map<int, glm::vec3> m_brushed;
    void BrushCover(float deltaSeconds);
    uint8_t DealGround();
    // How many of something are aboard the shuttle
    int CountAboard(ItemId item, uint8_t aboard) const;
    ItemId m_markerItem = kInvalidItem;
    uint64_t m_surveyDice = 0x2545F4914F6CDD1Dull;
    float m_surveyPingIn = 0.0f;
    float m_surveySendIn = 0.0f;
    MissionState m_surveySent;
    // Up close to a mission device
    MissionProps::Device m_device = MissionProps::Device::None;
    // The hand working it: which, and how far into a press it is (1 to 0)
    int m_deviceSide = 1;
    float m_devicePress = 0.0f;
    // What the hand is on its way to, worked once it is there
    struct DeviceWork
    {
        InteractionKind kind{};
        int payload = 0;
    };
    std::optional<DeviceWork> m_deviceWork;
    bool m_deviceOpening = false;
    // What the hand closes on, and whether that is a cover shut
    std::optional<MissionProps::Bar> m_deviceBar; // what the hand closes on, where it is one
    glm::quat m_deviceTurned{1.0f, 0.0f, 0.0f, 0.0f}; // how the control was turned as it was taken hold of
    glm::quat m_deviceTurnWas{1.0f, 0.0f, 0.0f, 0.0f}; // and a frame ago
    std::shared_ptr<const SolidShape> m_deviceHold;
    bool m_deviceHoldShut = false;
    void DoDeviceWork();
    void FollowDevice(float dt);
    Entity m_deviceWorked;
    WorkGrip m_deviceGrip = WorkGrip::Point;
    float m_loadingPreview = -1.0f; // loading_preview
    // mission_hand
    int m_deviceTry = -1;
    bool m_deviceTryPress = false;
    std::array<uint8_t, 32> m_deviceUsers{}; // who is at each, a bit a player, by MissionProps::Device
    float m_mapReleaseIn = 0.0f;
    int m_deviceStowedSlot = -1;
    // The host: who of the others it holds in a seat, and where they get up from it
    float m_hostBudget = -1.0f;
    bool m_hostBudgetSet = false;
    float m_torchNear = 0.0f;
    Entity m_promptEntity;
    float m_promptShown = 0.0f; // how far off what the torch lights is, eased
    std::array<bool, kMaxPlayers> m_seatPinned{};
    std::array<glm::vec3, kMaxPlayers> m_seatPinnedAt{};              // what was in the hand going up to one
    float m_deviceBlend = 0.0f;
    glm::vec3 m_deviceLean{0.0f}; // to what is worked, further than the eye is
    glm::vec3 m_deviceCover{0.0f}; // the edge of a cover being shut, and how much it is looked at
    float m_deviceCoverSeen = 0.0f;
    float m_devicePace = 0.0f;
    glm::vec3 m_deviceEye{0.0f};
    glm::vec3 m_deviceTarget{0.0f};
    float m_deviceOpenFor = 0.0f;
    // A use held still at this moment of it, for looking at; under nought for not
    float m_holdUse = -1.0f;
    std::map<uint16_t, float> m_hurtCryAt; // when each creature may cry out again, hurt
    bool m_worldHeld = false;
    // How many more samples the ship's hold takes
    int HoldRoom() const; // paused alone
    float WorldSeconds(float seconds) const { return m_worldHeld ? 0.0f : seconds; }
    bool m_deviceLeaving = false;
    float m_deviceDoneFor = 0.0f;
    bool m_deviceForDoor = false; // come to only to open or shut it, its work done
    // Contracts' rules (Assets/Data/contracts.json) and the host's dice for them
    Contracts::Rules m_contractRules;
    uint64_t m_contractDice = 0x9E3779B97F4A7C15ull;
    ShipTerminal m_shipTerminal;
    ShipTerminal::View m_terminalView;
    TextureHandle m_terminalTexture;
    Entity m_terminalFrame;
    Entity m_terminalScreen;
    bool m_terminalDirty = true;
    bool m_terminalMine = false; // somebody here is at it
    bool m_terminalUsed = false; // anybody is
    float m_terminalRedrawIn = 0.0f;
    glm::ivec2 m_terminalHover{-1, -1};
    std::map<std::string, std::unique_ptr<ScreenModel>> m_screenPictures;
    const ScreenModel* ScreenPicture(const std::string& what);
    std::vector<Stand> m_stands;
    std::string m_standsFor;
    Lifts m_lifts;
    // Who is in each lift's car while it goes
    struct LiftRider
    {
        uint8_t player = 0;
    };
    std::vector<std::vector<LiftRider>> m_liftRiders;
    std::vector<LiftState::Phase> m_liftPhases;
    float m_missionSendIn = 0.0f;
    float m_missionHumIn = 0.0f;
    // Once it is over
    float m_missionOverFor = 0.0f;
    int m_reportLit = 0; // how much of the suit's report has come up (DrawReport)
    // Whether the shuttle has docked since
    bool m_missionDocked = false;
    // Somebody here has tried the terminal without power
    bool m_missionFoundNoPower = false;
    // Up close to a device
    std::string m_testerReading;
    std::string m_deviceNote;
    float m_deviceNoteFor = 0.0f;
    // The note by a locked terminal read
    bool m_hintRead = false;
    // The held devices' screens, one for each player holding one
    struct DeviceScreen
    {
        std::map<std::string, TextureHandle> textures; // one for each kind of device
        float beepIn = 0.0f;
        float beepAt = -10.0f;
        float drawnAt = -10.0f;
        std::string device;
    };
    float m_deviceClock = 0.0f;
    std::map<uint8_t, DeviceScreen> m_deviceScreens;
    // What sites are called, and what the ship's intercom says (Assets/Data/sites.json, intercom.json)
    SiteNames m_siteNames;
    IntercomLines m_intercom;
    // Whether this player was at the site last tick
    bool m_wasAtSite = false;
    // The line the intercom is saying
    std::string m_subtitle;
    float m_subtitleLeft = 0.0f;
    std::vector<std::pair<std::string, float>> m_intercomQueue;
    // How the mission stood last tick, for noticing what has just happened
    MissionState m_missionSeen;
    bool m_foundNoPowerSeen = false;
    // The deployment console in the briefing room
    Entity m_deployConsole;
    std::array<Entity, 2> m_briefingPlay;
    // Its parts along the foot of the screen, each played from
    static constexpr int kBriefingParts = 8;
    static constexpr int kBriefingPartPayload = 10;
    std::array<Entity, kBriefingParts> m_briefingParts;
    VoiceId m_briefingVoice = kInvalidVoice;
    // The loadout locker's screen, and the kit being chosen on it while it is open
    Entity m_loadoutScreen;
    // The test map's two, with everything on them
    std::array<Entity, 2> m_testLoadouts;
    TextureHandle m_testLoadoutTexture;
    static std::array<CinePose, 2> TestLoadoutPoses();
    Entity AddLoadoutScreen(const CinePose& at, TextureHandle picture, const char* name);
    Loadouts::Source KitFrom() const;
    TextureHandle m_loadoutTexture;
    std::string m_loadoutFrontKey; // what the locker's front last showed
    void DrawLoadoutFront();
    bool m_loadoutOpen = false;
    ItemId m_loadoutShown = kInvalidItem; // the one last pointed at
    ItemId m_loadoutHeld = kInvalidItem;  // pressed on, and dragged once the pointer has moved
    // Everything there has been to take since it was opened, how many there were last, and how lately that changed
    struct LoadoutCard
    {
        int had = 0;
        float glow = 0.0f;
        float changed = 0.0f;
    };
    std::map<ItemId, LoadoutCard> m_loadoutCards;
    std::vector<int> m_lockerSlots; // where what a client has asked for goes, in order
    float m_loadoutScroll = 0.0f;
    float m_loadoutScrolled = 0.0f; // as drawn, following it
    bool m_loadoutScrolling = false; // the bar is held
    bool m_loadoutGuns = false; // on the attachments' tab
    ItemId m_gunShown = kInvalidItem;
    std::string m_gunPicture; // which picture of it (ItemIcons::Turning)
    bool m_gunPictured = false;
    float m_gunTurn = 0.6f;
    bool m_gunDragged = false;
    // Orders: how they stand, for which site, and (the host's) when the next come in
    OrderState m_order = OrderState::None;
    uint16_t m_orderSite = 0;
    uint16_t m_orderHeard = 0;
    float m_orderClock = 0.0f;
    // When a hover or scroll tick last sounded, so a fast sweep is not a rattle
    float m_uiTickAt = -1.0f;
    void PlayUiTick(const char* name, float gain, float pitch);
    float m_briefingAt = 0.0f;
    size_t m_briefingCue = 0;
    BriefingScript m_briefingScript;
    BriefingFacts m_briefingFacts;
    BriefingTimeline m_briefingTimeline;
    SitePlan m_briefingPlan;
    uint16_t m_briefingFor = 0;
    Entity m_briefingScreens[2];
    // What each of the two last drew, the slide before it and which slide it is on
    std::array<ImageData, 2> m_briefingLast;
    std::array<ImageData, 2> m_briefingBefore;
    std::array<std::string, 2> m_briefingShown;
    float m_briefingDim = 1.0f;
    TextureHandle m_briefingTextures[2];
    std::array<float, 3> m_briefingDrawnAt{-10.0f, -10.0f, -10.0f}; // the two briefing screens, and the helm's
    // Snow, at a site, round whoever is looking
    Weather m_weather;
    // The weather over the land round the place the eye is at, and as thick as it is there
    WeatherField m_weatherField;
    bgfx::TextureHandle DrawWeatherField();
    // The day coming down into the cave a site stands in, the eye `in` it so far
    // The torch and the lamps about, for their light in the air
    void GatherBeams(Environment& environment);
    bgfx::TextureHandle DrawCavernDay(float in);
    // The prints left walking over soft ground at a site
    // What is pressed into soft ground, and by what
    struct Soft
    {
        float depth = 0.0f; // how far a person's boot goes in, none on what is hard
        double lasts = 600.0;
        // How much of what is pressed out is heaped up round it, and how steep its sides stand
        float moves = 0.3f;
        float steep = 2.5f;
        float fallen = 0.0f; // how much had come down, where that is what gives
        void Give(GroundMarks::Mark& mark) const
        {
            mark.fallen = fallen;
            mark.lasts = lasts;
            mark.moves = moves;
            mark.steep = steep;
        }
    };
    struct Pressed
    {
        bool known = false;
        glm::vec2 at{0.0f};
        glm::vec2 way{0.0f, 1.0f};
        float falling = 0.0f;
    };
    Soft SoftAt(const glm::vec3& at) const;
    void PressFoot(const glm::vec3& at, float yaw, bool left, float hard, uint8_t owner = 255);
    // A creature's foot come down (its net id), or a giant's (-1): pressed as it is underneath once its toes are flat
    struct Landing
    {
        int of = -1;
        glm::vec3 at{0.0f};
        float in = 0.0f;
        float reach = 0.3f;
        float hard = 1.0f;
    };
    std::vector<Landing> m_landings;
    // The parts of a creature that trail along the ground (its net id and a bone)
    std::unordered_map<uint32_t, Pressed> m_trailed;
    // What lies dead, by its net id (-1 a giant): where it was, how long it has lain, and once it is pressed in
    struct Lain
    {
        glm::vec3 at{0.0f};
        float still = 0.0f;
        bool pressed = false;
    };
    std::unordered_map<int, Lain> m_lain;
    // What everybody has picked up on their suit, by player
    struct Soiled
    {
        bool snowy = false;
        bool known = false;
        glm::vec2 at{0.0f};
        glm::vec3 colour{0.0f};
        float up = 0.0f;
        float over = 0.0f;
        float wet = 0.0f;
        float wetUp = 0.0f;  // how far up from the feet, metres
        float pours = 0.0f;  // the water still running off it, 0 to 1
        float dripIn = 0.0f;
    };
    std::unordered_map<uint8_t, Soiled> m_soiled;
    void UpdateSoil(PlayerBody& body, uint8_t player, const PlayerState& state, float dt);
    void PressTrailing(const Creature& creature);
    void PressLying(int of, const std::vector<MeshVertex>& skin, const Transform& placed, float reach, float hard, float dt);
    void PressLandings(float dt);
    // Where what lives at the site had walked before anybody came, pressed with its own feet
    void PressOldSteps(float dt);
    // Told to stand where they are (ai.freeze)
    static bool CreaturesFrozen();
    float m_oldStepsIn = 0.0f; // seconds left to wait for it, under nought once done
    void PressPaw(const glm::vec3& at, float yaw, float wide, int toes, float hard);
    // Struck by a shot or a blow; false where the ground is too hard for it to show
    bool PressBlow(const glm::vec3& at, float wide, float deep);
    void PressDrones(uint8_t owner, const SupportDrone& drone);
    void PressBodies();
    void PressCrawling(uint8_t player, const PlayerState& state);
    void UpdateGroundMarks(float dt);
    // Rain, and snow a little at a time, settling on what is loose: what is lying about, people, creatures, drones and the dead
    bool m_coverSnowy = true;
    glm::vec4 m_coverColour{0.78f, 0.8f, 0.84f, 1.0f}; // w = 1 it is snow
    struct Settled
    {
        float amount = 0.0f;
        glm::vec3 at{0.0f};
        bool kept = false;
    };
    void UpdateSettling(float dt);
    // Nothing left on them: a new suit
    void CleanPerson(uint8_t player);
    std::unordered_map<uint64_t, Settled> m_settled;
    float m_settleIn = 0.0f;
    uint32_t m_settledGround = 0;
    GroundMarks m_groundMarks;
    // What has weathered them, in seconds of still air, and the campaign's clock when that was last counted
    double m_groundAge = 0.0;
    double m_groundAgedAt = -1.0;
    uint32_t m_marksGround = 0;
    std::map<uint32_t, Pressed> m_pressedBy;
    std::map<uint8_t, Pressed> m_crawled;
    // What the sound has had trouble with, as last logged
    void NoteAudio(float dt);
    AudioEngine::Stats m_audioNoted;
    float m_audioNoteIn = 5.0f;
    std::string m_audioCaptureName;
    // Water thrown up by feet and strokes (Splashes), drawn with the weather
    Splashes m_splashes;
    double m_splashClock = 0.0;
    double m_exhaleAt = 0.0;
    // Who was swimming when last looked at, by player id
    std::map<int, bool> m_wasSwimming;
    float m_underwaterBefore = 0.0f; // And the eye under it, last frame
    struct AirlockHeard
    {
        float through = -1.0f;
        bool asked[2] = {false, false};
        bool open[2] = {false, false};
        bool shut[2] = {true, true};
    };
    std::vector<AirlockHeard> m_airlockWas;
    // Rings on the water from what moves in it
    struct Ripple
    {
        glm::vec2 at{0.0f};
        double born = 0.0;
        float strength = 0.0f;
    };
    std::vector<Ripple> m_ripples;
    // White water left behind something big, this far across its middle
    void AddWake(const glm::vec3& at, float radius);
    void AddRipple(const glm::vec3& at, float strength, float after = 0.0f);
    // The nearest of them to the eye, as the water draws them
    std::vector<glm::vec4> RipplesNear(const glm::vec3& eye) const;
    Particles m_particles;
    // A burst at `at`, the ground under it found for them to land on
    void Burst(const glm::vec3& at, const glm::vec3& direction, int count, const ParticleLook& look);

    // The windows (PredationGameWindows.cpp)
    RayHit RayCastPastGlass(const glm::vec3& from, const glm::vec3& way, float reach, bool level, BodyHandle ignore = {}) const;
    // A round, on through any window it breaks
    ShotResult ShotThroughGlass(FireEvent shot, int shooter);
    // The windows of where everybody is: the site's, or those of the outpost's buildings
    // The eye in a shuttle that is flying
    bool InMovingShuttle() const;
    bool GlassAtOutpost() const { return m_map == MapChoice::Ship && m_outpostInteriors.Planned() && !m_outpostHeld; }
    int PaneCount() const { return GlassAtOutpost() ? m_outpostInteriors.WindowCount() : m_facility.WindowCount(); }
    const FacilityMap::Glass* Pane(int window) const { return GlassAtOutpost() ? m_outpostInteriors.Window(window) : m_facility.Window(window); }
    int PaneOf(BodyHandle body) const { return GlassAtOutpost() ? m_outpostInteriors.WindowOf(body) : m_facility.WindowOf(body); }
    void ShowPaneDown(int window, float share, bool teeth);
    // The host: broken for everybody, and heard
    void BreakWindow(int window, const glm::vec3& at, const glm::vec3& push, int by);
    bool ShowWindowBroken(int window, const glm::vec3& at, const glm::vec3& push, bool quiet);
    void SendWindowsTo(int player);
    // `strong`: for something that breaks a reinforced one too
    int WindowNear(const glm::vec3& at, float reach, bool whole, bool strong = false) const;
    // How far the outside comes in to somewhere under a roof through its broken windows, 0 to 1 at one
    float OpenToOutside(const glm::vec3& at) const;
    // The way in through a window from outside
    glm::vec3 WindowInward(const FacilityMap::Glass& glass) const;
    // What comes in by broken windows, and on a world with no air what goes out
    void UpdateWindowAir(float dt, const glm::vec3& wind, Weather::Kind kind, float amount, const glm::vec3& ground);
    void ClearWindowAir();
    // Where the weather gets in: a broken window, a door left open, the shuttle's ramp; and what it has left inside
    struct Opening
    {
        glm::vec3 centre{0.0f};
        glm::vec3 in{0.0f, 0.0f, 1.0f};
        float wide = 1.0f;
        float high = 1.0f;
        float floor = -1.0e9f;
        float lain = 0.0f; // 0 to 1
        float wet = 0.0f;
        bool open = false;
    };
    std::unordered_map<uint32_t, Opening> m_openings;
    float m_openingsIn = 0.0f;
    void UpdateBlownIn(float dt, const glm::vec3& wind, Weather::Kind kind, float amount, bool anew);
    void FindOpenings();
    struct AirRush
    {
        glm::vec3 at{0.0f};
        glm::vec3 in{0.0f};
        float floor = 0.0f;
        float age = 0.0f;
        float due = 0.0f;
        VoiceId sound = kInvalidVoice;
    };
    std::vector<AirRush> m_airRushes;
    // Panes coming apart
    struct BreakingPane
    {
        int window = -1;
        std::unique_ptr<PaneBreak> pane;
        int pieces = 0;
        int down = 0;
        float quiet = 0.0f; // until the next piece is heard to land
        bool still = false; // only what the frame holds is left
    };
    std::vector<BreakingPane> m_breakingPanes;
    void UpdateBreakingPanes(float dt);
    void ShootStandingGlass(const glm::vec3& from, const glm::vec3& to);
    float m_blownDue = 0.0f;
    float m_openAir = 0.0f; // OpenToOutside where the ears are
    void UpdateWindows(float dt);
    void AddWindowLinks(std::vector<NavMesh::Link>& links) const;
    float m_windowsNavIn = 0.0f;
    // Thin ice (PredationGameIce.cpp)
    void UpdateIce(float dt);
    // The host: as far gone as it is now, for everybody
    void ShareIce(int place, int player, bool quiet);
    // A round into it
    void HitIce(const ShotResult& hit, float damage);
    int AddShotIce(const glm::vec2& at, float reach);
    void ShowIce(int place, float strain, bool quiet);
    void SendIceTo(int player);
    std::vector<glm::vec4> IceNear() const;
    std::map<int, bool> m_iceFeet;
    // Gas leaking at a refinery (PredationGameGas.cpp)
    struct Gas
    {
        GasLeak leak;
        float burst = 1.0e6f; // seconds since it went up
        float burstThick = 0.0f;
        VoiceId hiss = kInvalidVoice;
    };
    std::vector<Gas> m_gas;
    void BuildGas();
    // Whether the site's plan and positions are out of reach, its network down and nobody at its terminal yet
    bool SiteOffline() const;
    void ClearGas();
    void UpdateGas(float dt);
    // Something hot enough to light it, at `at`
    void GasSpark(const glm::vec3& at, int by);
    void LightGas(int index, int by);
    void ShowGasLit(int index, float thick);
    void SendGasTo(int player);
    void HearGas(int index, float thick, bool quiet);
    void GasSprites(std::vector<Sprite>& out) const;
    void GatherGasLights(std::vector<PunctualLight>& lights) const;
    // Geysers (PredationGameGeysers.cpp)
    void UpdateGeysers(float dt);
    float VentWarmth(const glm::vec3& at) const;
    std::vector<int> m_geyserRounds;
    float m_geyserTick = 0.0f;
    // Cinematics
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
    bool m_wayInShown = false; // ship_new: the ship itself seen, not the stage's
    float m_cineLift = 0.0f;   // how hard its lift jets blow
    // The legs of what stands on some: the site's shuttle, the ship's, and the stage ship
    std::array<Suspension, 3> m_sprung;
    std::array<float, 3> m_sprungAt{};
    VehicleProp* Sprung(size_t which);
    // One of them `height` over where it stands, on its legs
    void ShowSprung(size_t which, const CinePose& pose, float dt);
    void ResetSprung();
    float m_liftDustIn = 0.0f;
    int m_liftDust = 0;
    void BlowLiftDust(float dt);
    // A cinematic's sounds made at something of its own that moves (the shuttle's engines)
    struct CineVoice
    {
        VoiceId voice = kInvalidVoice;
        std::string at;
    };
    std::vector<CineVoice> m_cineVoices;
    CinematicEditor m_cineEditor;
    bool m_cineEditorLooking = false;
    // The clips each model a cinematic brings has, read once, for the editor to offer
    std::map<std::string, std::vector<std::string>> m_cineClipNames;
    // Your own body hidden while a cinematic has the picture
    bool m_cineHidBodies = false;
    bool m_missionLeaving = false;
    // The lamps that go with the vehicles
    struct VehicleLamp
    {
        std::string vehicle;
        std::string socket;
        int light = -1;
    };
    std::vector<VehicleLamp> m_vehicleLamps;
    uint32_t m_vehicleLampsOf = 0;
    // After a cinematic that ends in black, the picture coming back up from it
    float m_cineFadeIn = 0.0f;
    // A place's name typed out low on the picture as it is come to, over the player's own view
    std::vector<std::string> m_placeCard;
    float m_placeCardAge = 0.0f;
    void ShowPlaceCard(std::vector<std::string> lines, float delay = 0.0f);
    // Joining a game already under way
    float m_joinVeil = 0.0f;
    // Up over a world just come into until it runs evenly: for how long, and how many even frames so far
    float m_settling = 0.0f;
    bool m_worldEven = false;
    int m_evenFrames = 0;
    // Puffs a cinematic leaves in the air
    ItemId m_driveItem = kInvalidItem;
    // The optional goal's records drive (MissionPlan::extra)
    ItemId m_recordsItem = kInvalidItem;
    // Where the players are, and which way they face arriving there
    MapChoice m_map = MapChoice::Ship;
    // GoToMap going in from the menu
    bool m_enteringMap = false;
    float m_spawnYaw = 3.14159265f;
    // Whose eyes we are watching through while dead
    int m_mantleStowedSlot = -1;
    bool m_mantleStowing = false;
    // Every sound the game plays, looked up by name once
    struct SoundSet
    {
        SoundVariants gunshot;
        SoundVariants step;
        SoundVariants land;
        SoundVariants door;
        SoundVariants locker;
        SoundVariants pickup;
        SoundVariants hurt;
        SoundVariants death;
    };
    SoundSet m_sounds;
    // Every other folder in Assets/Audio, by its name
    std::map<std::string, SoundVariants> m_soundBank;
    // The same names by the key a Sound event carries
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
    // What each other player was doing last frame
    struct HeardPlayer
    {
        bool known = false;
        bool reloading = false;
        float reload = 0.0f;
        float cycle = 1.0f;
        uint8_t held = 0;
        bool torch = false;
        bool grounded = true;
        float fall = 0.0f;
    };
    std::map<uint8_t, HeardPlayer> m_heardPlayers;
    // The same for this player's own hands and lungs
    WeaponId m_soundWeapon = kInvalidWeapon;
    bool m_soundReloading = false;
    float m_soundReload = 0.0f;
    float m_soundCycle = 1.0f;
    std::array<bool, kMaxPlayers> m_breathless{};  // by player: out of breath
    std::array<float, kMaxPlayers> m_breathNext{}; // and when the next breaths are heard
    bool m_dryTriggerWas = false;
    // Each creature as it was last heard
    struct HeardCreature
    {
        bool known = false;
        RigAction action = RigAction::None;
        float health = 1.0f;
        bool alive = true;
        float breathAt = 0.0f;
        float stepAt = 0.0f;
        float voiceAt = 0.0f;
        float hurtAt = -10.0f;
        float eatAt = 0.0f;
        Behavior doing = Behavior::Roam;
    };
    std::map<uint8_t, HeardCreature> m_heardCreatures;
    std::vector<float> m_crateLids;
    // The level's own lamps, and the buzz of the nearest failing one
    LevelLights m_levelLights;
    // Which doors were moving last frame
    std::vector<bool> m_doorWasMoving;
    bool m_wayWasMoving = false;     // the ship's way in
    float m_lightClock = 0.0f;
    // The generated facility, between the test map and the lab
    SiteMap m_facility;
    // The world's own ground round an outpost the ship stands at
    SiteMap m_outpostGround;
    // The outpost's buildings to go into (OutpostInteriors)
    OutpostInteriors m_outpostInteriors;
    size_t m_interiorDoorsFrom = SIZE_MAX;
    // Told broken in a building not yet built here
    std::vector<WorldEventMessage> m_panesToBreak;
    size_t m_outpostSeats = 0;
    FieldLook m_interiorsLook;
    // Where this outpost's stands are (UpdateStands)
    Outpost::StandPlaces m_standPlaces;
    FieldLook m_standPlacesLook;
    bool m_standPlacesKnown = false;
    bool m_standsYard = true; // the workshop's pages are an outpost's
    FieldLook m_outpostGroundLook;
    // An outpost is made a little at a time while the ship is on its way down to it, and held back until it is there
    SlicedWork m_outpostWork;
    FieldLook m_outpostMaking;
    std::vector<Entity> m_outpostMade;
    bool m_outpostHeld = false;
    bool m_outpostGroundMade = false;
    bool m_outpostStop = false;
    bool m_outpostAtOnce = false; // come to with no flight down to it
    int m_padRegion = -1;         // whose pad is picked already
    void MakeOutpost(const FieldLook& field, const std::vector<std::string>& name);
    void StepOutpost(double milliseconds);
    void StopOutpost();
    void ClearOutpost();
    void ShowOutpost();
    // Whether the ship is at an outpost, its ground made
    bool OutpostStanding() const { return m_outpostGroundMade && !m_outpostHeld && !m_outpostGroundLook.style.station; }
    // A station people work at (StationPort), the ship in its hangar (PredationGamePort.cpp)
    int m_sightTest = -1; // a developer's, whatever the system has
    // The great thing far off to be seen from a system
    SkySight SightOf(uint64_t packed, uint64_t seed) const;
    // It and the system's nebula, behind the system map
    void MapSky(Environment& space, const StarSystem& system) const;
    glm::quat m_stationHeld{1.0f, 0.0f, 0.0f, 0.0f}; // how the ship lay while beside it
    bool m_groundStation = false; // where the ship stands is one
    bool Docked() const { return m_groundStation && ShipLanded(); }
    // Ships are sold and worked on at outposts, not at stations
    bool ShipyardHere() const { return !m_groundStation && !OutpostHere().empty(); }
    // On a world's ground, or on the way down to it or up
    bool OnGround() const { return !m_groundStation && (ShipLanded() || GroundCinematic()); }
    // Whether her way in may be opened: down, and any gate shut on what is outside
    bool WayInMeets() const { return ShipLanded() && (!m_groundStation || (m_portGateAt[0] <= 0.0f && m_portGateAt[1] <= 0.0f)); }
    // How long the ship is coming up to one
    static constexpr float kPortApproach = 12.0f;
    StationOutside m_portRound;
    VehicleProp m_portShell;
    // The gate at her stern, and the one ahead of her
    std::array<HangarGate, 2> m_portGates;
    // The hangar beside it, and the doors and lamps of the airlock into it
    std::array<HangarGate, 2> m_bayGates;
    std::array<Entity, 2> m_bayDoors;
    std::array<Entity, 2> m_bayLamps;
    std::array<BodyHandle, 2> m_bayDoorBodies;
    std::array<float, 2> m_bayDoorAt{};
    int m_bayDoorLast = 0; // the one that opened last
    float m_bayAir = 1.0f;
    float m_bayLockAir = 1.0f;
    void UpdateBay(float dt, const glm::vec3& off, bool landed);
    std::array<float, 2> m_portGateAt{};
    std::array<float, 2> m_portGateWants{};
    void PortGate(const std::string& what);
    std::shared_ptr<const Outpost::Layout> m_portLayout;
    bool m_portMade = false;
    float m_portNear = 0.0f; // 1 alongside
    bool m_portLeft = false; // been in it since it was come to
    glm::vec3 m_portOff{1.0e9f};
    void MakePort(const FieldLook& field);
    void UpdatePort(float dt, bool landed, bool coming);
    void ClearPort();
    // The ships that call there and what turns there
    OutpostLife m_outpostLife;
    double m_outpostLifeShift = 0.0; // a developer's, to see one come or go
    float m_visitorDustIn = 0.0f;
    uint32_t m_visitorDust = 0;
    void UpdateOutpostLife(float dt);
    std::vector<Outpost::Layout::Roof> m_outpostRoofs; // in the world (BuildOutpostGround)
    std::vector<Vents::Vent> m_outpostSmoke;
    std::vector<Vents::Vent> m_outpostSteam;
    // Whether a point is under cover at the outpost the ship stands at
    // `open`: or a roof with nothing round its sides
    bool UnderOutpostRoof(const glm::vec3& at, float margin, bool open = false) const;
    // The shuttle's flight to or from the site: its own where it goes down through a cave's hole
    std::string SiteFlight(const char* flight) const;
    // The ship, and the site whose planet it is over
    ShipMap m_ship;
    uint16_t m_shipOrbiting = 0;
    // The site picked on the map, built only once the shuttle is launched for it
    uint16_t m_siteToBuild = 0;
    SlicedWork m_siteWork;
    std::chrono::steady_clock::time_point m_siteBegun;
    double m_siteBuildTime = 0.0;
    // What the host told of the site before it was made here
    std::vector<WorldEventMessage> m_siteEvents;
    // A hub's field the ship is going round the orbit to be over, to set down on once there (-1 none)
    int m_portToLand = -1;
    // The coming in beside a dead station or ship, filmed once there is something there to see
    bool m_arriveBeside = false;
    void LandAtPort(const Body& body, int region);
    int m_siteBuildIn = 0;
    // Over the site chosen, the shuttle waiting to take everybody down
    bool m_shipReady = false;
    // Where a cinematic's marker has sent everybody, done once the cinematic has finished its frame
    std::optional<MapChoice> m_cineGoTo;
    // The cinematic of getting there, played on arriving
    std::string m_cineThen;
    bool m_dockingReturn = false;
    // Whether the site's own sky is the one in the scene
    bool m_skyAtSite = false;
    bool m_skyInShip = false;
    // The most creatures alive at once this game
    int m_creaturePeak = 0;
    int m_perfFramesLeft = 0;
    int m_perfFrames = 0;
    std::map<std::string, double> m_perfTimings;
    std::map<std::string, double> m_perfTimingsWorst;
    double m_perfHandOver = 0.0; // bgfx's own thread
    double m_perfHandIdle = 0.0;
    // Each group of views' time on the GPU over the report
    std::map<std::string, std::vector<float>> m_perfGpuViews; // Each frame's, for the middle one
    std::vector<float> m_perfFrameTimes;
    std::vector<float> m_perfGpuTimes;
    std::map<std::string, double> m_perfGpuWorst; // and the most each took in any one frame
    double m_perfGpuWorstFrame = 0.0;
    double m_perfFrameMs = 0.0;
    double m_perfWorstMs = 0.0;
    double m_perfGpuMs = 0.0;
    double m_perfDraws = 0.0;
    // The main camera's view and projection, last frame
    glm::mat4 m_viewProjection{1.0f};
    VoiceId m_buzz = kInvalidVoice;
    std::vector<float> m_sparkLevels;
    double m_sparkHeard = -100.0;
    // How long until a drop of water next falls from the ceiling somewhere in sight
    float m_dripIn = 3.0f;
    VoiceId m_drone = kInvalidVoice;
    VoiceId m_titleMusic = kInvalidVoice;
    float m_titleMusicLevel = 0.0f;
    float m_droneLevel = 0.0f;
    float m_heartbeatAt = 0.0f;
    // The loops that make up where you are, each faded in by how much you are there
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
    // Where the listener is, measured a few times a second
    float m_zoneProbeAt = 0.0f;
    // How much of the weather outside reaches the ears
    float m_weatherHeard = 1.0f;
    float m_zoneIndoor = 1.0f;
    // The ears out in space, outside the ship (a cinematic's camera)
    bool m_earInVacuum = false;
    float m_zoneTight = 0.0f;
    float m_zoneShore = 0.0f; // how near open water is, 0 to 1
    float m_zoneFlood = 0.0f;
    float m_ambienceClock = 0.0f;
    float m_ambienceNext = 25.0f;
    bool m_menuWasPaused = false;
    int m_menuWasScreen = -1;

    // Recorded footsteps, one group of clips per surface
    struct FootstepSurface
    {
        std::string name;
        float gain = 1.0f;
        std::vector<SoundId> clips;
    };
    std::vector<FootstepSurface> m_footsteps;
    int m_footstepSurface = 0;
    // Which clip was used last
    mutable SoundId m_lastFootstep = kInvalidSound;
    // Deliberately not the simulation's random source
    mutable std::minstd_rand m_footstepRandom{20260914u};
    // Walking on the spot from the sound panel
    float m_footstepAudition = 0.0f;
    float m_footstepCadence = 0.55f;

    // Proximity voice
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
        int sequence = -1; // The last frame of it heard
        float silentFor = 0.0f;
        // How much their voice is being brought up by, eased
        float level = 4.0f;
        // Where their body was the last time we could find it
        glm::vec3 at{0.0f};
        bool located = false;
        // Still coming over a radio for so long, and whether it is heard that way
        float radioFor = 0.0f;
        bool radioOn = false;
    };
    std::vector<std::unique_ptr<Speaker>> m_speakers;
    // Where to play a speaker from, remembering the last place we could put them
    glm::vec3 SpeakerPosition(Speaker& speaker) const;
    // How far over where a speaker is their mouth is
    float MouthOver(uint8_t speaker) const;
    bool m_voiceLinked = false;
    // Speakers from this number up are creatures saying back what they heard
    static constexpr uint8_t kCreatureSpeaker = 32;
    static constexpr float kTalkReach = 9.0f; // metres, talking quietly

    float m_lastStridePhase = 0.0f;
    // Landing: when last, and when a fall last hurt and how badly
    double m_landedAt = -1.0;
    double m_fallHurtAt = -100.0;
    float m_fallHurt = 0.0f;
    int m_spectating = -1;
    // Set when a dead player asks to watch somebody else
    bool m_spectateNext = false;
    // Eased like your own eye height
    float m_spectateEyeHeight = 0.0f;
    bool m_localCollapsed = false;
    NetConditions m_simulatedConditions;

    double m_time = 0.0;
    // When the player was last told they were at the edge of how far round a site they may go
    double m_roamToldAt = -100.0;
    // Where the player last stood in water shallow enough to wade, to be put back to from the deep
    glm::vec3 m_lastWadable{0.0f};
    // Standing in what burns (PredationGameAcid.cpp)
    struct LiquidBurn
    {
        float on = 0.0f;   // how much of it is on them, 0 to 1
        float owed = 0.0f; // not yet dealt
        float puff = 0.0f;
        VoiceId hiss = kInvalidVoice;
    };
    void UpdateLiquidBurns(float dt);
    void ClearBurns();
    void AcidFumes(std::vector<Sprite>& out, const glm::vec3& eye);
    std::unordered_map<uint8_t, LiquidBurn> m_liquidBurns;
    std::vector<glm::vec3> m_fumeCells; // on the lake, where they rise
    bool m_fumesFound = false;

    SuitChoice MySuit() const;
    std::string SuitCampaign() const;
    void SetMySuit(const SuitChoice& choice);
    SuitChoice SuitOf(uint8_t player) const;
    // What it does as it is made up (nothing, in work clothes)
    SuitFit SuitFitOf(uint8_t player) const;
    void FitSuits();
    void SenseSuit(SensedPlayer& sensed) const;
    // Out of the work clothes a campaign begins in and into the suit, or back
    void PutSuitOn(bool on);
    bool SuitWorn(uint8_t player) const;
    std::map<std::string, int> SuitTiersOf(uint8_t player) const;
    void DressBody(PlayerBody& body, uint8_t player);
    // Mine told to everybody when it changes
    void UpdateSuitChoices();
    void WearSuit(uint8_t player, uint64_t bits);
    void BroadcastSuits(int player = -1);
    void ApplySuitsEvent(const WorldEventMessage& event);
    // The suit against the world
    SuitConditions SuitConditionsAt(const glm::vec3& at, bool carryingHot) const;
    // How much radiation falls there from the things that give it off, for one carrying one or not, 0 to 1
    float RadiationAt(const glm::vec3& chest, bool carrying) const;
    SuitRatings SuitRatingsOf(uint8_t player) const;
    void UpdateSuits(float dt);
    void UpdateSuitSounds(float dt);
    void ShowVisor(PostProcess::Settings& post, bool throughIt);
    // The suit locker (PredationGameSuitLocker.cpp)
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
    float m_suitTurn = 0.0f;
    int m_suitTierPreview = -1; // every part of every suit at this tier, to look at
    bool m_suitTurning = false; // turning by itself to the part being chosen
    int m_suitPart = -1;        // the one open in the list, the visor after the rest
    float m_suitLookHigh = 1.12f;
    float m_suitLookShown = 2.3f;
    bool m_suitPointing = false;
    SuitChoice m_suitPointed; // with what is pointed at on it
    enum class SuitHeld : uint8_t { Nothing, Suit, Wheel, Bright };
    SuitHeld m_suitHeld = SuitHeld::Nothing;
    int m_suitPaint = 0;
    SuitLook m_suitTried;
    double m_suitTriedAt = 0.0;
    SuitChoice m_suitDraft;
    PlayerBody m_lockerSuit;
    bool m_workClothes = false;
    std::array<uint64_t, kMaxPlayers> m_suitBits{};
    uint64_t m_suitTold = ~0ull;
    SessionMode m_suitToldTo = SessionMode::Offline;
    std::map<uint8_t, SuitState> m_suits;
    std::map<uint8_t, float> m_suitHarm; // harm owed, given out a few at a time
    SuitConditions m_suitOutside;
    SuitHarm m_suitOut;
    float m_suitHealthSeen = 100.0f;
    float m_suitHissIn = 0.0f;
    float m_suitVapourIn = 0.0f;
    float m_suitTornSide = 1.0f; // which side of it the tear is on
    float m_suitTorn = 0.0f;     // the tear as last seen
    double m_suitSealedAt = -100.0;
    float m_suitTickIn = 0.0f;
    float m_suitAlarmIn = 0.0f;
};

} // namespace pred
