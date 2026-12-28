#pragma once

#include "Game/Creature/CreatureTraits.h"
#include "Game/Creature/Noise.h"

#include <glm/vec3.hpp>

#include <algorithm>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
class NavMesh;
class TacticLearner;
// What a creature is doing
enum class Behavior : uint8_t;

// A player, as the creature's senses are given them each tick
struct SensedPlayer
{
    int id = 0;
    std::string name;
    glm::vec3 feet{0.0f};
    glm::vec3 velocity{0.0f};
    // How tall they are right now
    float height = 1.8f;
    bool alive = true;
    // Inside a locker
    bool hidden = false;
    // How lit they are where they stand, 0 to 1
    float light = 1.0f;
    // Which way they are looking
    glm::vec3 forward{0.0f, 0.0f, -1.0f};
    // Half of what their screen takes in, across and up, in radians
    float halfAcross = 0.87f;
    float halfUp = 0.6f;
    // Carrying a light
    bool torchOn = false;
    // Which hiding place they are in, -1 when none
    int hidingPlace = -1;
    // How much they stand in open daylight, 0 to 1
    float open = 0.0f;
    // What they wear (SuitFit)
    float seen = 1.0f;
    // A gun up at their eye, and one that cannot fire just now
    bool gunUp = false;
    bool gunBusy = false;
};

// Somewhere a player can hide
struct HidingPlace
{
    glm::vec3 front{0.0f};
    glm::vec3 inside{0.0f};
    bool shut = false;
};

// A door as the brain knows it
struct DoorSense
{
    int index = -1;
    glm::vec3 a{0.0f}; // one end of the shut panel, at the floor
    glm::vec3 b{0.0f}; // the other end
    // Where the panel's free edge is now, at the floor
    glm::vec3 tip{0.0f};
    bool shut = false;
    // Still opening or closing
    bool swinging = false;
    bool locked = false;
    // One of an airlock's two doors
    bool airlock = false;
    // An airlock's door cycling
    bool cycling = false;
};

// A body lying somewhere, as a creature knows it
struct BodySense
{
    glm::vec3 at{0.0f};
    float meat = 1.0f;
    int id = -1;
    int carriedBy = -1; // a creature's net id, or -1
    BodySense() = default;
    BodySense(const glm::vec3& where) : at(where) {} // NOLINT(google-explicit-constructor)
};

// The ways it has of hurting somebody
enum class AttackKind : uint8_t
{
    None,
    Swipe, // a claw raked across
    Bite,  // the jaws: slower, and worse
    Lunge,
    Grab
};

const char* AttackKindName(AttackKind kind);

// Everything the brain gets to know this tick
struct CreatureSenses
{
    float time = 0.0f;                // seconds since it was made
    glm::vec3 position{0.0f};         // at its feet
    glm::vec3 eye{0.0f};
    glm::vec3 forward{0.0f, 0.0f, -1.0f};
    float healthFraction = 1.0f;
    std::vector<SensedPlayer> players;
    // Sounds made since the last tick
    std::vector<Noise> noises;
    // Whether anything solid is between two points
    std::function<bool(const glm::vec3&, const glm::vec3&)> clearLine;
    // How lit a point is, 0 to 1, for choosing somewhere dark to wait
    std::function<float(const glm::vec3&)> lightAt;
    // How closely a point is walled in, 0 to 1
    std::function<float(const glm::vec3&)> shelterAt;
    // The newest print somebody has left in soft ground near here, if it is newer than so many seconds; gives where and how old
    std::function<bool(int, const glm::vec3&, float, glm::vec3&, float&)> trail;
    // How far above a point the ceiling is, or 0 where there is none it could reach
    std::function<float(const glm::vec3&)> ceilingAt;
    // How hard the weather is coming down out in the open
    float storm = 0.0f;
    // Whether it is up on the ceiling now
    bool onCeiling = false;
    // Whose voices there is something of to say back
    std::vector<int> voices;
    // A building's power: where its switch is stood at, whether it could be put out now, and whether anybody is in there
    struct Switch
    {
        int building = -1;
        glm::vec3 at{0.0f};
        glm::vec3 panel{0.0f};
        bool on = false;
        bool people = false;
    };
    std::vector<Switch> switches;
    // What lies about that it could carry off, and what it has of that
    struct Thing
    {
        int index = -1;
        glm::vec3 at{0.0f};
    };
    std::vector<Thing> things;
    int carrying = -1;
    // Those any of them has listened to
    std::vector<int> overheard;
    // Every hiding place in the level
    std::vector<HidingPlace> hidingPlaces;
    // Where the other creatures are, standing or fallen
    std::vector<glm::vec3> others;
    // What the living ones are doing, as another of its kind would read it from their bearing
    struct Kin
    {
        glm::vec3 position{0.0f};
        Behavior doing{};
        int target = -1;
        bool knowsWhere = false;
        glm::vec3 targetAt{0.0f};
    };
    std::vector<Kin> kin;
    // What the brood has learnt this match about which ways of getting at these people work
    const TacticLearner* learned = nullptr;
    // Where the dead lie, and how much of each is left
    std::vector<BodySense> bodies;
    // Its own net id, to tell a body in its own jaws from one in another's
    int selfId = -1;
    const NavMesh* nav = nullptr;
    // NavMesh::kCrawl when its body fits the crawlspaces
    uint16_t crawl = 0;
    // NavMesh::kTall when it is too big for a door
    uint16_t tall = 0;
    // The doors in the level, shut or open
    std::vector<DoorSense> doors;
    // Every way its body can go (NavMesh's flags), 0 before it knows
    uint16_t ways = 0;
    // Whether the last route it was sent along gets all the way there
    bool routeReached = true;
    // How far above its own feet it can strike, rearing up
    float verticalReach = 1.5f;
    // Where people are about, roughly, when it has been a long way from any of them
    bool drawn = false;
    glm::vec3 drawnTo{0.0f};
};

struct CreatureIntent
{
    bool move = false;
    glm::vec3 destination{0.0f};
    float speed = 0.0f;
    // Where to look, when that is not where it is going
    bool face = false;
    glm::vec3 facePoint{0.0f};
    // Set on the one tick a strike lands
    int strikeTarget = -1;
    // How far through the wind-up of a strike it is, 0 when not striking
    float windup = 0.0f;
    // How low it carries itself, 0 to 1
    float crouch = 0.0f;
    // Lying still as if dead
    bool down = false;
    // Set on the one tick it pulls open a hiding place
    int openHidingPlace = -1;
    // Where its head is turned, whatever the body is doing
    bool look = false;
    glm::vec3 lookAt{0.0f};
    AttackKind attack = AttackKind::None;
    float attackPhase = 0.0f;
    int attackSide = 1;
    glm::vec3 attackAt{0.0f};
    // What kind of blow `strikeTarget` is, on the tick it lands
    AttackKind strikeKind = AttackKind::None;
    // Set on the one tick it closes its hands on somebody
    int grabTarget = -1;
    // Who it is holding, while it holds them
    int holding = -1;
    bool roar = false;
    // A threat display at somebody, on the tick it starts one
    bool display = false;
    // A door: set on the tick it pulls one open, and on each blow against one that is locked
    int openDoor = -1;
    int bashDoor = -1;
    // Set on the tick it pulls a door shut behind it, going quietly
    int closeDoor = -1;
    bool bashing = false;
    // Up the nearest wall and onto the ceiling, for one that climbs
    bool climb = false;
    bool drop = false;
    glm::vec3 dropAt{0.0f};
    // Set on the tick it says something back in somebody's voice
    int mimic = -1;
    std::string echo;
    // Set on the tick it puts a building's power out, picks something up, and puts it down again
    int putOut = -1;
    int take = -1;
    bool keep = false; // and it means to hold on to it
    bool putDown = false;
    // Leaping: up to speed at once
    bool leap = false;
    // Eating a body this tick, which one, head down at `attackAt`
    int eat = -1;
    int carry = -1;
    // Still at it, but its head up for a moment to look round
    bool eatLifted = false;
    // Asleep (RigAction::Sleep)
    float sleep = -1.0f;
};

enum class Behavior : uint8_t
{
    Roam,
    Investigate,
    Hunt,
    Attack,
    Retreat,
    // Shadowing somebody from out of their sight, waiting for them to look away or be alone
    Stalk,
    // Lying still as if dead, badly hurt, until somebody comes close enough or turns their back
    PlayDead,
    // Going through the places somebody it lost could have gone, lockers among them
    Search,
    // Curious, not hungry
    Observe,
    // Carrying somebody it has hold of away from the others, to kill them
    Drag,
    Avoid,
    // Standing its ground and showing it, at somebody on its ground
    Warn,
    // Lying in wait somewhere they will have to come past
    Ambush,
    // Going round to where shooting came from, out of sight of it, and listening before it goes in
    Flank,
    // Hidden near somebody, saying something back in the voice of somebody they know
    Lure,
    // At a body: feeding on it, head down and not watching as it should
    Feed,
    // At the switch of the building they are in, to put its lights out
    Darken,
    // Fetching something of theirs, leaving it in a hall for them to find, and lying in wait by it
    Bait
};

const char* BehaviorName(Behavior behavior);

// The creature's mind
class CreatureBrain
{
public:
    explicit CreatureBrain(const CreatureTraits& traits);

    // Perceives, decides and acts
    void Update(const CreatureSenses& senses, float dt);

    // Somebody hurt it
    void OnDamaged(float amount, int byPlayer, const glm::vec3& from, float time, float maxHealth = 160.0f);
    // Another of its kind near it was hurt by somebody
    void OnKinHurt(int byPlayer, float amount, float time, float maxHealth = 160.0f);
    // Another of its kind was killed: in front of it, or only heard
    void OnKinKilled(int byPlayer, const glm::vec3& from, const glm::vec3& body, bool seen, float time);
    // A round went by it or struck beside it
    void OnShotPast(int byPlayer, const glm::vec3& from, float time);
    // Whether it has them in sight
    bool Sees(int player) const { return std::any_of(m_tracks.begin(), m_tracks.end(), [player](const Track& track) { return track.id == player && track.visible; }); }
    // Whether it has no idea of them
    bool Unaware(int player) const { return std::none_of(m_tracks.begin(), m_tracks.end(), [player](const Track& track) { return track.id == player && (track.visible || track.confidence > 0.3f); }); }
    // A bang or a flash: it starts at it, less each time, on top of whatever it is doing
    void OnBang(const glm::vec3& from, float strength, const char* what, float time);
    // The lights where it is went on or out, at this switch
    void OnLights(bool on, const glm::vec3& at, float time);
    // Whether it has started at something since the last time anybody asked
    bool TakeStart(glm::vec3& from, float& strength);
    // Whether it has a reason to make no sound
    bool KeepsQuiet() const;
    // It is dead, really
    void OnDied(float time);
    bool Dead() const { return m_dead; }
    // The game closed its hands on somebody for it
    void OnGrabbed(int player, float time);
    // The director's nudge, when nothing has found the players for a while
    void PickUpScent(const std::vector<glm::vec3>& trail, const std::string& whose, float time);
    bool OnScent() const { return !m_trail.empty(); }
    // The director asking it to give the players some room for a while
    bool AskToWithdraw(float seconds, float time, bool insist = false);
    bool Withdrawing(float time) const { return time < m_withdrawUntil; }
    // Whether being shot has taught it to be careful of people
    bool Wary() const { return m_wary; }
    // Whose light it is standing in, or -1
    int LitBy() const { return m_litBy; }
    bool LightShy() const { return m_lightShy; }
    // Feeding at a body just now
    bool Feeding() const { return m_behavior == Behavior::Feed && m_feedStarted >= 0.0f && !m_baiting; }
    // Asleep, wherever it lay down
    void FallAsleep(float now, float seconds);
    // For testing (creature_do)
    void Force(Behavior behavior, int target, float time, float seconds = 25.0f);
    bool Asleep() const { return m_asleep; }
    void WakeUp(float now, const char* why);
    float Hunger() const { return m_hunger; }
    float Fatigue() const { return m_fatigue; }
    void SetNeeds(float hunger, float fatigue)
    {
        m_hunger = std::clamp(hunger, 0.0f, 1.0f);
        m_fatigue = std::clamp(fatigue, 0.0f, 1.0f);
    }
    // The way of going about somebody it is using, or used within the last few seconds
    Behavior RecentTactic(float time) const;
    // Its body has been trying to get where it is going and getting nowhere
    void OnStuck(float time);
    // It lost hold of them
    void OnReleased(float time, const std::string& why);
    int Holding() const { return m_holding; }
    // Has whoever it holds where it was taking them
    bool Mauling() const { return m_holding >= 0 && m_behavior == Behavior::Drag && m_dragArrived; }
    AttackKind CurrentAttack() const { return m_attack; }

    const CreatureIntent& Intent() const { return m_intent; }
    const CreatureTraits& Traits() const { return m_traits; }
    // How far its eyes reach, in metres
    float SightRange() const;
    static float CloseSense();
    Behavior Current() const { return m_behavior; }
    bool MindMadeUp(float time) const { return time < std::max(m_chargeUntil, m_boltUntil); }
    int CurrentTarget() const { return m_target; }
    // Where it believes whoever it is after to be, when it has any idea
    bool TargetKnownAt(glm::vec3& out) const;

private:
    // Somewhere worth going to, wandering, and what to do on getting there
    bool PickPlaceOfInterest(const CreatureSenses& senses, glm::vec3& out);
    void StartPastime(const CreatureSenses& senses, float now);

public:
    const std::string& CurrentGoal() const { return m_goal; }

    // What the inspector reads

    struct Consideration
    {
        const char* name = "";
        float value = 1.0f;
    };
    struct Option
    {
        Behavior behavior = Behavior::Roam;
        int target = -1;
        std::string label;
        float score = 0.0f;
        std::vector<Consideration> considerations;
    };
    // Every option weighed at the last decision, best first
    const std::vector<Option>& Options() const { return m_options; }

    // A player as the creature remembers them
    struct Track
    {
        int id = 0;
        std::string name;
        glm::vec3 lastKnown{0.0f};
        glm::vec3 lastVelocity{0.0f};
        // Which way they were last seen facing, for getting round behind them
        glm::vec3 lastForward{0.0f};
        // How sure it is they are still near the last known place
        float confidence = 0.0f;
        // How long it has been watching them, 0 to 1
        float exposure = 0.0f;
        float lastSeen = -1.0f;
        float lastHeard = -1.0f;
        bool visible = false;
        float heldUntil = -1.0f;
        // How much they have hurt it
        float harm = 0.0f;
        // Whether they are looking at it, with nothing in the way
        bool watching = false;
        bool watchKnown = false;
        // Whether it can make them out at all at this moment, however faintly
        bool inView = false;
        float lookedAt = -1.0e9f;
        bool lookedLooking = false;
        // How far they are from the nearest other living player, in metres
        float isolation = 99.0f;
        float stalked = 0.0f;
        // Since when there has been no way for it to get at them, or -1
        float noWaySince = -1.0f;
        float wayLookedAt = -1.0e9f;
        // Its body could not get to them, until when it leaves off trying
        float stuckUntil = -1.0f;
        // Seconds it has spent just watching them
        float observed = 0.0f;
        struct Step
        {
            glm::vec3 at{0.0f};
            float height = 1.8f;
            float time = 0.0f;
        };
        std::deque<Step> trail;
        bool hostile = false;
        // When they last hurt it, which turns anything against them for a while
        float provokedAt = -1.0e9f;
        float warnedAt = -1.0e9f;
        float trespass = 0.0f;

        // Why it can or cannot see them at this moment, factor by factor
        struct SightCheck
        {
            const char* verdict = "not looked for yet";
            float distance = 0.0f;
            float field = 0.0f;
            int clear = 0;         // of three lines to them
            float nearness = 0.0f; // 1 close, 0 at the limit of its sight
            float size = 0.0f;     // standing is 1
            float motion = 0.0f;   // moving catches the eye
            float light = 0.0f;    // how lit they are, to eyes that need light
            float visibility = 0.0f;
        };
        SightCheck sight;
    };
    const std::vector<Track>& Tracks() const { return m_tracks; }

    // Whose screens it is on now, with nothing between
    struct OnScreen
    {
        int id = -1;
        float off = 0.0f; // 0 in the middle of it, 1 at its edge
        float distance = 0.0f;
    };
    const std::vector<OnScreen>& Screens() const { return m_screens; }
    // Seconds it has been on somebody's, or off everybody's
    float SeenFor(float now) const { return m_screens.empty() ? 0.0f : now - m_screensSince; }
    float UnseenFor(float now) const { return m_screens.empty() ? now - m_screensSince : 0.0f; }
    // Holding still at the edge of one
    bool HoldingStill() const { return m_holdingStill; }

    // Something worth going to look at
    struct Stimulus
    {
        glm::vec3 position{0.0f};
        float strength = 0.0f;
        float time = -1.0f;
        std::string what;
        bool resolved = true;
        // What made it, when it was heard
        bool gunfire = false;
        // How many more shots it has heard from about the same place since
        int shots = 0;
    };
    const Stimulus& Interest() const { return m_interest; }

    // Heard recently, for the inspector and the overlay
    struct Heard
    {
        Noise noise;
        float strength = 0.0f;
        float time = 0.0f;
    };
    const std::deque<Heard>& RecentNoises() const { return m_heard; }

    // How it feels
    struct State
    {
        float pain = 0.0f;
        float fear = 0.0f;
        float arousal = 0.0f;
    };
    const State& Feelings() const { return m_state; }
    // How angry it still is, 0 to 1
    float Anger(float time) const { return std::clamp((m_angeredUntil - time) / 18.0f, 0.0f, 1.0f); }

    struct TimelineEntry
    {
        float time = 0.0f;
        std::string what;
    };
    const std::deque<TimelineEntry>& Timeline() const { return m_timeline; }

    // The places it last weighed as cover, scored, for the overlay
    struct CoverCandidate
    {
        glm::vec3 position{0.0f};
        float score = 0.0f;
        bool hidden = false; // out of every known player's sight
    };
    const std::vector<CoverCandidate>& Cover() const { return m_cover; }

    // What it believes about each hiding place, from what it has heard, seen and found
    struct PlaceMemory
    {
        float suspicion = 0.0f;
        int suspect = -1;       // who, when it has a particular person in mind
        float checkedAt = -1.0e9f;
        bool seenShut = false;
    };
    const std::vector<PlaceMemory>& Places() const { return m_places; }
    // What it has learnt this match about lockers
    float ShutMeansSomebody() const { return m_shutMeansSomebody; }
    int FoundHiding() const { return m_foundHiding; }
    // Where it is going to look, in order, while searching
    struct SearchStop
    {
        glm::vec3 point{0.0f};
        int place = -1;
    };
    const std::vector<SearchStop>& SearchPlan() const { return m_searchPlan; }
    size_t SearchStep() const { return m_searchStep; }

    // Where it has come to expect players
    static constexpr float kHeatCell = 4.0f;
    struct HeatCell
    {
        int x = 0;
        int z = 0;
        float heat = 0.0f;
    };
    const std::vector<HeatCell>& Heat() const { return m_heat; }

    // Where it means to lie in wait, and for whom, for the inspector and the overlay
    enum class AmbushKind : uint8_t
    {
        Door,      // beside a doorway, on the far side from them
        Crawlspace,
        Bait // by something left for them
    };
    static std::string AmbushPlace(AmbushKind kind);
    struct AmbushPlan
    {
        bool valid = false;
        AmbushKind kind = AmbushKind::Door;
        glm::vec3 point{0.0f}; // where it waits
        glm::vec3 watch{0.0f}; // what it watches
        int door = -1;
        int target = -1;
        float quality = 0.0f;
        float plannedAt = -1.0e9f;
    };
    const AmbushPlan& Ambush() const { return m_ambush; }
    bool PlanDoorAmbushNear(const CreatureSenses& senses, const glm::vec3& them, AmbushPlan& out) const;
    // Where it is going round to, before going in to look at shooting
    bool HasFlankPoint() const { return m_flankStage >= 1 && m_flankStage <= 2; }
    const glm::vec3& FlankPoint() const { return m_flankPoint; }
    // Places it has recently found somebody it wants nothing to do with, and keeps clear of for a while
    struct Danger
    {
        glm::vec3 at{0.0f};
        float until = 0.0f;
    };
    const std::vector<Danger>& Dangers() const { return m_dangers; }
    bool HasCoverPoint() const { return m_haveStalkPoint; }
    const glm::vec3& CoverPoint() const { return m_stalkPoint; }

    // Where the body is being sent and the route there, filled in by the body, for the overlay
    std::vector<glm::vec3>& Route() { return m_route; }
    const std::vector<glm::vec3>& Route() const { return m_route; }

public:
    // How far its ground reaches, for the territorial ones, in metres from its home
    static constexpr float kTerritory = 16.0f;
    const glm::vec3& Home() const { return m_home; }

private:
    void Perceive(const CreatureSenses& senses, float dt);
    void FindScreens(const CreatureSenses& senses);
    // Within what their screen takes in, whatever stands between
    bool Faced(const SensedPlayer& player, const glm::vec3& body, OnScreen& screen) const;
    const OnScreen* ScreenOf(int id) const;
    // Somewhere within reach of where people are, out of their sight
    bool PickNearPeople(const CreatureSenses& senses, glm::vec3& out);
    std::vector<OnScreen> m_screens;
    float m_screensSince = 0.0f;
    bool m_holdingStill = false;
    float m_heldStill = 0.0f;
    float m_feltEyesAt = -100.0f;
    // Who it means harm, from its temperament and what each person has done
    void UpdateHostility(const CreatureSenses& senses, float dt);
    void Decide(const CreatureSenses& senses);
    void Act(const CreatureSenses& senses, float dt);

    Track& TrackFor(const SensedPlayer& player);
    Track* FindTrack(int id);
    const SensedPlayer* FindPlayer(const CreatureSenses& senses, int id) const;
    void Log(float time, std::string what);
    void Switch(Behavior behavior, int target, const std::string& reason, float time);
    // Whether a point is behind somebody, out of the way they face
    static bool BehindThem(const glm::vec3& at, const SensedPlayer& player);
public:
    // Creeping up behind somebody, stalking
    bool Creeping() const { return m_creeping; }
private:
    bool PickFleePoint(const CreatureSenses& senses, glm::vec3& out);
    // Whether it can get to where it can strike them
    bool HasWayTo(const CreatureSenses& senses, const glm::vec3& at, bool feet) const;
    // Somewhere with a ceiling it can climb onto, out of sight
    bool PickCeilingSpot(const CreatureSenses& senses, glm::vec3& out);
    // Closes whatever it was going to look into near `where`, now that it knows who was there
    void ResolveInterestNear(const glm::vec3& where);
    // Somewhere near `target` that none of the players it knows about can see
    bool FindCover(const CreatureSenses& senses, const Track& target, const SensedPlayer* player,
                   glm::vec3& out);
    // Whether any player it knows about has a clear line to it standing at this point
    bool SeenFrom(const CreatureSenses& senses, const glm::vec3& point) const;
    // How good a moment it is to go for somebody, 0 to 1
    float Opening(const Track& track, float distance) const;
    // Playing dead
    void UpdatePlayingDead(const CreatureSenses& senses);
    // Hiding places
    void PerceivePlaces(const CreatureSenses& senses, float dt);
    // Something happened at or near a hiding place
    void Suspect(int place, float suspicion, int who);
    // The places to go through for somebody lost
    void PlanSearch(const CreatureSenses& senses, const Track& track);
    // Going to a hiding place and pulling it open
    bool OpenPlace(const CreatureSenses& senses, int place);
    // How much it has come to expect people to hide, 0 to 1, from lockers heard and people found
    float HidingHabit() const;
    // Somebody was here
    void Warm(const glm::vec3& where, float amount);
    // Somewhere warm to wander towards, chosen with a weight on how warm
    bool PickWarmPlace(const CreatureSenses& senses, glm::vec3& out);

    float ShelterOf(const CreatureSenses& senses, const glm::vec3& point) const;
    // Whether something solid stands between a point and `from`, close to the point
    glm::vec3 WayToward(const CreatureSenses& senses, const glm::vec3& from, const glm::vec3& to) const;
    glm::vec3 m_wayToward{0.0f};
    // Watching somebody who came right up to it
    glm::vec3 m_shyTo{0.0f};
    float m_shyUntil = -1.0f;
    float m_wayTowardAt = -1.0f;
    bool TightCover(const CreatureSenses& senses, const glm::vec3& point, const glm::vec3& from) const;
    // Somewhere to lie in wait for somebody
    bool PlanAmbush(const CreatureSenses& senses, const Track& track, const SensedPlayer* player, AmbushPlan& out) const;
    // Somewhere off to one side of where shots came from, out of sight of it, to go to before going in
    bool PickFlankPoint(const CreatureSenses& senses, const glm::vec3& source, glm::vec3& out);
    // Somewhere out of everybody's sight and against something, a little way off
    bool PickHidingSpot(const CreatureSenses& senses, const glm::vec3& awayFrom, glm::vec3& out);
    // Somewhere a few metres into one of the vents (the crawlspaces), near a point
    bool PickVentPoint(const CreatureSenses& senses, const glm::vec3& near, float within, glm::vec3& out);
    void ActAmbush(const CreatureSenses& senses, float dt);
    void ActLure(const CreatureSenses& senses, float dt);
    // Whose voice to use on somebody
    int VoiceFor(const CreatureSenses& senses, int target) const;
    bool PickLureSpot(const CreatureSenses& senses, const glm::vec3& them, glm::vec3& out);
    void ActFlank(const CreatureSenses& senses, float dt);
    // A place to keep clear of for a while
    void RememberDanger(const glm::vec3& at, float until);
    bool NearDanger(const glm::vec3& point, float within, float now) const;
    // Whether somebody is where it cannot follow them
    bool OutOfItsReach(const CreatureSenses& senses, const SensedPlayer& player) const;
    CreatureTraits m_traits;
    SeededRandom m_random;
    CreatureIntent m_intent;

    Behavior m_behavior = Behavior::Roam;
    int m_target = -1;
    std::string m_goal;
    float m_behaviorStarted = 0.0f;

    std::vector<Track> m_tracks;
    Stimulus m_interest;
    std::deque<Heard> m_heard;
    State m_state;
    std::vector<Option> m_options;
    std::deque<TimelineEntry> m_timeline;
    std::vector<glm::vec3> m_route;

    // The rates it thinks at
    float m_perceiveTimer = 0.0f;
    float m_decideTimer = 0.0f;
    float m_lastTime = 0.0f;
    glm::vec3 m_lastPosition{0.0f};

    // Noises that arrived since perception last ran
    std::vector<Noise> m_pendingNoises;

    // Something catching its eye that it has not made out yet
    glm::vec3 m_alertPoint{0.0f};
    float m_alertUntil = -1.0f;
    float m_alertStarted = -1.0f;
    float m_alertIgnoreUntil = -1.0f;
    glm::vec3 m_alertFeet{0.0f};

    float m_hunger = 0.35f;
    float m_fatigue = 0.2f;
    // On its way to somewhere near by to sleep
    bool m_goingHome = false;
    // Asleep (FallAsleep), and until when at the longest
    bool m_asleep = false;
    float m_sleepUntil = 0.0f;
    // Settling down to sleep
    float m_sleepSince = 0.0f;
    glm::vec3 m_sleepAt{0.0f};
    bool m_sleepPlaced = false;

    // Behaviour-specific working state
    glm::vec3 m_roamPoint{0.0f};
    bool m_haveRoamPoint = false;
    float m_pauseUntil = 0.0f;
    // When it set out for there, and what for
    float m_roamSince = -1.0e9f;
    std::string m_roamGoal;
    // Places its body could not get to, until when it leaves them be
    struct Blocked
    {
        glm::vec3 at{0.0f};
        float until = 0.0f;
    };
    std::vector<Blocked> m_blocked;
    bool IsBlocked(const glm::vec3& at, float now) const;
    void Block(const glm::vec3& at, float now);
    // What it does when it stops somewhere, wandering
    enum class Pastime : uint8_t
    {
        LookAround,
        Listen,
        Sniff,
        Rest,
        Watch
    };
    Pastime m_pastime = Pastime::LookAround;
    glm::vec3 m_watchPoint{0.0f};
    // What the place it is heading for is, for its goal and for what it does on arriving
    const char* m_roamWhy = "wandering";
    float m_roamPace = 1.0f;
    float m_lookAroundUntil = 0.0f;
    bool m_arrived = false;
    // What it had got to, investigating
    glm::vec3 m_investigated{0.0f};
    glm::vec3 m_fleePoint{0.0f};
    bool m_haveFleePoint = false;
    // Its ground, for the territorial ones
    glm::vec3 m_home{0.0f};
    bool m_haveHome = false;
    // Seconds spent keeping away from somebody who keeps coming
    float m_cornered = 0.0f;
    glm::vec3 m_threat{0.0f};
    float m_retreatUntil = 0.0f;
    float m_retreatCooldownUntil = 0.0f;
    // Somebody close enough, or recent enough, that its wounds are something to be afraid about
    bool m_threatened = false;
    float m_attackCooldownUntil = 0.0f;
    float m_windupStarted = -1.0f;

    // Stalking: the cover it is going to or waiting in, and when to check that it still is cover
    glm::vec3 m_stalkPoint{0.0f};
    bool m_haveStalkPoint = false;
    float m_stalkCheckAt = 0.0f;
    bool m_stalkExposed = false;
    // Leaning out of cover to look
    bool m_peeking = false;
    glm::vec3 m_peekPoint{0.0f};
    float m_peekUntil = -1.0f;
    float m_nextPeekAt = 0.0f;
    std::vector<CoverCandidate> m_cover;

    // Playing dead
    float m_lastHurt = -1.0e9f;
    float m_playDeadUntil = 0.0f;
    int m_playDeadCount = 0;
    bool m_hurtWhileDown = false;
    // Lying there
    int m_downHits = 0;
    float m_downDamage = 0.0f;
    int m_downHurtBy = -1;
    float m_downClearSince = -1.0f;
    // Up from playing dead unseen
    bool m_slinking = false;
    // A scent it is following (PickUpScent)
    std::vector<glm::vec3> m_trail;
    size_t m_trailIndex = 0;
    float m_sniffUntil = -1.0f;
    // Looking into something
    float m_orientUntil = -1.0f;
    float m_orientFor = -2.0f;
    bool m_peeked = false;
    // Found nothing
    float m_uneasyUntil = -1.0f;
    glm::vec3 m_uneasyAt{0.0f};
    std::string m_uneasyWhy;
    int m_searchStopIndex = -1;
    float m_searchStopSince = 0.0f;
    // Lying there, dragging itself towards somewhere out of sight while nobody is looking at it
    glm::vec3 m_crawlSpot{0.0f};
    bool m_haveCrawlSpot = false;
    bool m_crawlLogged = false;
    // Whether anybody has stood looking at it lying there
    bool m_downWatched = false;
    // Giving the players room somewhere they cannot go or do not look
    enum class Backstage : uint8_t
    {
        None,
        Crawlspace,
        Ceiling
    };
    Backstage m_backstage = Backstage::None;
    // Habits: when it last knocked
    float m_nextKnockAt = 0.0f;
    bool m_shriekPending = false;
    // Shaken by what it has seen done to its own, wearing off
    float m_dread = 0.0f;
    bool m_roamOverhead = false;
    float m_backstageMoveAt = 0.0f;
    // Going up onto the ceiling out of the way
    float m_ceilingSince = 0.0f;
    float m_ceilingArrived = -1.0f;
    int m_ceilingTries = 0;
    // Caught in somebody's light
    glm::vec3 m_meal{0.0f};
    int m_mealId = -1;
    // Where it is taking the body before it eats
    bool m_carryingBody = false;
    bool m_bodyPlaced = false;
    bool m_bodyShareDecided = false;
    bool m_toFriends = false;
    glm::vec3 m_bodyTo{0.0f};
    // Where on the body its head is down, and when it last changed
    glm::vec3 m_biteAt{0.0f};
    float m_biteMovedAt = -1.0e9f;
    float m_fedUntil = -1.0e9f;
    float m_feedStarted = -1.0f;
    bool m_baiting = false;
    glm::vec3 m_baitSpot{0.0f};
    int m_litBy = -1;
    float m_litAt = -100.0f;
    int m_litThenShot = 0;
    float m_lastLitAt = -100.0f;
    bool m_litCounted = false;
    bool m_lightShy = false;
    // Until when it sees through what it has started
    float m_committedUntil = 0.0f;
    Behavior m_forced = Behavior::Roam;
    int m_forcedTarget = -1;
    float m_forcedUntil = -1.0f;

    // Hiding places and searching
    std::vector<PlaceMemory> m_places;
    float m_shutMeansSomebody = 0.0f;
    int m_foundHiding = 0;
    int m_lockersHeard = 0;
    std::vector<SearchStop> m_searchPlan;
    size_t m_searchStep = 0;
    // Following prints: whose, when the last it went to was made, where that is, and since when
    int m_trailOf = -1;
    float m_trailMade = -1.0f;
    glm::vec3 m_trailAt{0.0f};
    bool m_onTrail = false;
    float m_trailSince = 0.0f;
    bool FollowTrail(const CreatureSenses& senses, Track& track);
    // The hiding place it is going to or opening, and when it took hold of the door
    int m_opening = -1;
    float m_openStarted = -1.0f;

    std::vector<HeatCell> m_heat;
    // Attacking: which blow, when it started, whether it has landed, and which arm
    void StartAttack(AttackKind kind, const glm::vec3& at, float time);
    AttackKind m_attack = AttackKind::None;
    float m_attackStarted = -1.0f;
    bool m_attackLanded = false;
    int m_attackSide = 1;
    float m_lungeReadyAt = 0.0f;
    // Holding somebody
    int m_holding = -1;
    float m_holdDamage = 0.0f;
    float m_holdStarted = 0.0f;
    glm::vec3 m_dragPoint{0.0f};
    bool m_haveDragPoint = false;
    bool m_dragArrived = false;
    bool PickDragPoint(const CreatureSenses& senses, int victim, glm::vec3& out);
    // Building: where, and when it started work
    glm::vec3 m_lookBase{0.0f, 0.0f, -1.0f};
    bool m_lookBaseSet = false;
    // Somebody up out of reach
    float m_unreachableSince = -1.0f;
    // How long it has been unable to reach whom it is after, on and off
    float m_outOfReachSince = -1.0f;
    float m_outOfReachLast = -1.0f;
    float m_nextPaceAt = 0.0f;
    glm::vec3 m_pacePoint{0.0f};
    float m_nextRoarAt = 0.0f;
    // A door it opened, and which side of it it was on
    int m_openedDoor = -1;
    glm::vec3 m_openedFrom{0.0f};
    float m_openedAt = -1.0e9f;
    // A door in the way
    int m_door = -1;
    float m_doorStarted = -1.0f;
    float m_doorOpenAfter = 2.0f;
    // A door it has pulled at and pulled at and that has stayed shut (an airlock's, cycling)
    int m_doorPulled = -1;
    int m_doorPulls = 0;
    float m_doorPullsSince = 0.0f;
    int m_doorGivenUp = -1;
    float m_doorWallAt = 0.0f; // when it next finds that one in its way again
    float m_doorGivenUpUntil = 0.0f;
    float m_nextBash = 0.0f;
    // Whether a door stands between it and the next corner of its route
    bool DoorInTheWay(const CreatureSenses& senses, DoorSense& door) const;

    Behavior m_leftBehavior = Behavior::Roam;
    int m_leftTarget = -1;
    float m_leftAt = -1.0e9f;
    std::vector<Danger> m_dangers;
    // Lying in wait
    AmbushPlan m_ambush;
    bool m_ambushArrived = false;
    float m_ambushSince = 0.0f;
    float m_glanceUntil = -1.0f;
    float m_nextGlanceAt = 0.0f;
    float m_glanceSide = 1.0f;
    // Going round to shooting
    int m_flankStage = 0;
    glm::vec3 m_flankPoint{0.0f};
    glm::vec3 m_flankSource{0.0f};
    float m_flankUntil = 0.0f;
    float m_flankHeard = 0.0f;
    // Letting go of the ceiling onto somebody, once
    bool m_dropping = false;
    // Keeping away
    bool m_avoidFleeing = false;
    // Hunting together
    bool m_pincer = false;
    float m_packRoarAt = 0.0f;
    // Coming in at somebody watching it (Hunt)
    float m_weaveSide = 1.0f;
    float m_weaveUntil = 0.0f;
    // A door it gave up on more than once, the longer each time (DoorInTheWay)
    int m_doorGivenUpTimes = 0;
    // Creeping up behind somebody turned away from it
    bool m_creeping = false;
    // Stalking unseen
    float m_stalkSpotted = 0.0f;
    float m_angerAt = -1.0f;
    float m_angeredUntil = -1.0f;
    int m_angeredBy = -1;
    float m_backOffUntil = -1.0f;
    // In the vents
    float m_nextVentNoiseAt = 0.0f;
    float m_nextCreepAt = 0.0f;
    // Giving the players room, until then
    float m_withdrawUntil = -1.0f;
    // Pulled back because it insisted on it (see AskToWithdraw)
    bool m_withdrawInsisted = false;
    // Hit and run
    bool m_hitAndRunReady = false;
    bool m_strikeThenFlee = false;
    int m_comeBackFor = -1;
    // Off after its blow, it sees the running through for a few seconds
    float m_awayAfterBlowUntil = -1.0f;
    float m_nextHitAndRunAt = -1.0f;
    float m_shotAt = -1.0e9f;
    // When a round last went by it
    float m_passedAt = -1.0e9f;
    // Started at something: what at, how hard, until when it stands and stares, and whether its body has shown it yet
    glm::vec3 m_startFrom{0.0f};
    float m_startStrength = 0.0f;
    float m_startUntil = -1.0f;
    float m_startAt = -1.0e9f;
    bool m_startPending = false;
    Behavior m_shotDuring{};
    int m_shotBy = -1;
    // Shot while running from it
    int m_hitsWhileRunning = 0;
    float m_firstRunningHit = -1.0e9f;
    // What it has learnt
    int m_timesShot = 0;
    // The share of its health shot off it lately, and when it last broke off for it
    float m_underFire = 0.0f;
    float m_brokeOffAt = -100.0f;
    // Shot at from close enough to get to them: it goes for them and does not turn back on the way, or, without the nerve, it is gone at once
    float m_chargeFrom = -100.0f;
    float m_chargeUntil = -100.0f;
    float m_boltUntil = -100.0f;
    float m_tookCoverAt = -1.0e9f;
    float m_lastShotAt = -100.0f;
    bool m_wary = false;
    // Searching the same place again, it searches it closer
    glm::vec3 m_lastSearchCentre{0.0f};
    float m_lastSearchAt = -1.0e9f;
    int m_searchRound = 0;
    // Copying somebody it is curious about
    float m_lastEchoAt = -100.0f;
    // Walking the way somebody it watched walked
    bool m_retracing = false;
    bool m_retraceDecided = false;
    size_t m_retraceStep = 0;
    float m_retraceWaitUntil = -1.0f;
    // Whether it was in somebody's sight, looked at, the last tick it stalked
    bool m_stareWasExposed = false;
    int m_avoidPushed = 0;
    float m_avoidLastAt = -1.0e9f;
    // Whose voices it has heard, and luring
    std::vector<int> m_voicesHeard;
    glm::vec3 m_lureSpot{0.0f};
    bool m_haveLureSpot = false;
    int m_lureVoice = -1;
    int m_lureSpoken = 0;
    float m_nextMimicAt = 0.0f;
    float m_nextMutterAt = -1.0f;
    // A trick it has in mind, thought of now and then
    enum class Trick : uint8_t
    {
        None,
        Dark,
        Bait
    };
    Trick m_trick = Trick::None;
    float m_nextTrickAt = -1.0f;
    int m_darkBuilding = -1;
    float m_atSwitchSince = -1.0f;
    bool m_putOut = false;
    int m_fetching = -1;
    bool m_haveLeaveSpot = false;
    bool m_laying = false; // putting it down
    // Something lying about that has taken its fancy
    bool PlayWith(const CreatureSenses& senses);
    int m_fancy = -1;
    bool m_fancyTaken = false;
    float m_fancyUntil = 0.0f;
    float m_nosedSince = -1.0f;
    float m_nextFancyAt = -1.0f;
    glm::vec3 m_leaveSpot{0.0f};
    void ActDarken(const CreatureSenses& senses);
    void ActBait(const CreatureSenses& senses);
    bool PickLeaveSpot(const CreatureSenses& senses, const glm::vec3& them, glm::vec3& out);
    bool PickWaitSpot(const CreatureSenses& senses, const glm::vec3& by, glm::vec3& out);
    float m_lastLureAt = -1.0e9f;
public:
    const std::vector<int>& VoicesHeard() const { return m_voicesHeard; }
    void ListenTo(int player, float now);
    // Somebody it can say something of, or -1
    int AnyVoice(const CreatureSenses& senses);
    int LureVoice() const { return m_lureVoice; }
private:

    bool m_dead = false;
};

} // namespace pred
