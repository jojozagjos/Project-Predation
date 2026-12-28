#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/CreatureAnatomy.h"
#include "Game/Creature/CreatureBrain.h"
#include "Game/Creature/CreatureRagdoll.h"
#include "Game/Creature/CreatureRig.h"
#include "Game/Creature/CreatureSkin.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pred
{
class MeshLibrary;
class NavMesh;

// The creature in the world
class Creature
{
public:
    // `healthScale` multiplies the health its body gives it, for tuning without touching the body
    Creature(Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, const NavMesh* nav,
             const CreatureTraits& traits, const glm::vec3& spawn, float healthScale = 1.0f);
    ~Creature();
    // Its skin made on another thread, ahead of it being made
    static std::future<void> MakeSkinAhead(uint32_t seed);
    // Whether that is done, setting it going if nobody has
    static bool SkinReady(uint32_t seed);
    Creature(const Creature&) = delete;
    Creature& operator=(const Creature&) = delete;

    // One tick
    void Update(CreatureSenses senses, float time, float dt);
    void UpdateVisual(float dt);

    // Shot, or otherwise hurt
    void TakeDamage(float amount, int byPlayer, const glm::vec3& from, float time, BodyHandle hit = {});
    float DamageScale(BodyHandle body) const;
    // Which bone a body is, -1 for none of them
    int BoneOf(BodyHandle body) const;
    // Whether a physics body is part of this creature
    bool Owns(BodyHandle body) const;
    // Which part of it a body is, the same on every machine (-1 none), and back
    int PartOf(BodyHandle body) const;
    BodyHandle Part(int part) const;

    // For the game, which applies strikes and runs the inspector
    const CreatureBrain& Brain() const { return m_brain; }
    CreatureBrain& Brain() { return m_brain; }
    // Riding a lift (NavMesh::kLift)
    struct LiftRide
    {
        bool active = false;
        glm::vec3 from{0.0f};
        glm::vec3 to{0.0f};
        int lift = -1;
        int stopFrom = 0;
        int stopTo = 0;
        int phase = 0;      // 0 waiting at its doors, 1 in the car, going
        float since = 0.0f; // seconds at it
        float pressed = -1.0f;
    };
    const glm::vec3& Position() const { return m_position; }
    // A lift ride the game is working for it (PredationGame::RideLift)
    LiftRide& Lift() { return m_lift; }
    void PlaceForLift(const glm::vec3& at) { m_position = at; }
    void EndLift(bool arrived, float now);
    float Yaw() const { return m_yaw; }
    glm::vec3 Forward() const;
    const glm::vec3& Velocity() const { return m_velocity; }
    glm::vec3 Eye() const;
    // The highest its hips, its shoulders and its head come, as it is drawn
    const std::array<glm::vec3, 3>& Tops() const { return m_rig.Tops(); }
    // Between its eyes, as it is drawn
    glm::vec3 HeadAt() const { return m_headAt; }
    // What it carries sits here, held in its jaws
    glm::vec3 MouthAt() const { return m_mouthAt; }
    // Going down to take something at a place, or to put it down there
    void Reach(const glm::vec3& at);
    void StopReaching() { m_reach = Reaching::No; }
    // How far through that it is, 0 until it stands right for it: at a half it has hold of it, or lets go
    float Reached() const;
    float ReachSeconds() const { return Handed() ? 1.7f : 1.15f; }
    // What it is taking, that thick, and whether it has it
    void Bear(float thick, bool has);
    bool Handed() const { return m_anatomy.person; }
    // Where a thing is held, in its jaws or its hand: by its handle, where it has one (`handle`, in its own frame)
    Transform Held(const glm::vec3& size, const std::optional<glm::vec3>& handle) const;
    // The thickest its jaws close on
    float Mouthful() const;
    // On the ground, where its head comes down to
    glm::vec3 Before() const;
    // It is saying something this loud (0 to 1) just now, to somebody there
    void Speak(float loud, const glm::vec3& to);
    BodyHandle Body() const { return m_body; }
    // Moved a certain way for a moment, to look at it
    void Show(RigAction action);
    // Its whole body starting at something over there, 0 to 1
    void Start(const glm::vec3& from, float strength);
    float Health() const { return m_health; }
    float MaxHealth() const { return m_maxHealth; }
    bool Alive() const { return m_health > 0.0f; }
    // 0 to 1, how badly, from about half its health down
    float Hurt() const { return Alive() ? std::clamp((0.55f - m_health / std::max(m_maxHealth, 1.0f)) / 0.35f, 0.0f, 1.0f) : 0.0f; }
    // How much of what falls has settled on it (Material::weathering)
    void SetSettled(float settled);
    // As it was left, for one met again
    void SetHealth(float health) { m_health = std::clamp(health, 0.0f, m_maxHealth); }
    // Once as it comes to a window it is going through: where, and which way
    bool TakeWindowLeap(glm::vec3& at, glm::vec3& way);
    // Gone through the ice: down into the water and out again on to `bank`
    void Plunge(const glm::vec3& bank);
    float Speed() const { return m_speed; }
    // How much harder it is than its body alone makes it
    void SetToughness(float toughness) { m_toughness = toughness; }
    float Toughness() const { return m_toughness; }
    const CreatureAnatomy& Anatomy() const { return m_anatomy; }
    const CreatureCapabilities& Capabilities() const { return m_caps; }
    const CreatureSkin& Skin() const { return *m_skin; }
    const CreatureRig& Rig() const { return m_rig; }
    std::vector<glm::vec3> TakeFootfalls() { return m_rig.TakeFootfalls(); }
    // Its skin as it stands now, in its drawn thing's frame
    const std::vector<MeshVertex>& PosedSkin() const { return m_skinned; }
    const std::vector<uint32_t>& SkinTriangles() const { return m_skin->mesh.indices; }
    Entity SkinEntity() const { return m_skinEntity; }
    bool Ragdolled() const { return m_ragdoll.Active(); }
    LimpBody& Limp() { return m_ragdoll.Body(); }
    // Where a bone is in the world right now, drawn or lying
    glm::mat4 BoneWorld(int bone) const;
    // A place somewhere on its body, `pick` 0 to 1
    glm::vec3 OnBody(float pick) const;

    // What the body is doing beyond walking, for everybody else to be shown
    struct Action
    {
        RigAction kind = RigAction::None;
        float phase = 0.0f;
        int side = 1;
        glm::vec3 target{0.0f};
    };
    const Action& CurrentAction() const { return m_action; }
    // How far through a jump it is, 0 on the ground
    float Airborne() const { return m_airborne; }
    // What its head is turned towards, when anything
    bool Looking() const { return m_look; }
    const glm::vec3& LookingAt() const { return m_lookAt; }

    // Set from outside, for a creature this machine only shows
    void SetShownState(const glm::vec3& position, float yaw, float speed, float windup, bool alive,
                       bool down = false, float crouch = 0.0f);
    // What it is doing with its limbs and head, and whether it is in the air
    void SetShownAction(const Action& action, float airborne, bool look, const glm::vec3& lookAt);
    // What it has in mind
    Behavior Doing() const { return m_hasReceived ? m_shownBehavior : m_brain.Current(); }
    void SetShownBehavior(Behavior behavior) { m_shownBehavior = behavior; }
    // Whether it has a reason to make no sound (CreatureBrain::KeepsQuiet)
    bool Quiet() const { return m_hasReceived ? m_shownQuiet : m_brain.KeepsQuiet(); }
    void SetShownQuiet(bool quiet) { m_shownQuiet = quiet; }
    // Where it climbs nothing: a middle, and how far round it in w
    void SetNoClimb(const glm::vec4& place) { m_noClimb = place; }
    bool StandWanted() const { return m_standWanted; }
    void SetShownStand(bool stand) { m_standWanted = stand; }

    // Lying as if dead
    bool Down() const { return !Alive() || m_down; }
    // Where it is clinging
    enum class Cling : uint8_t
    {
        Floor,
        Wall,
        Ceiling,
        Dropping
    };
    Cling Clinging() const { return m_cling; }
    // The floor under it, on the navigation mesh
    const glm::vec3& Anchor() const { return m_anchor; }
    // The wall it is on, as the way the wall faces, in the same sense as a yaw
    float WallYaw() const { return std::atan2(m_wallNormal.x, -m_wallNormal.z); }
    // For a creature this machine only shows
    void SetShownCling(Cling cling, float wallYaw);
    // The turn from the world to its body as drawn
    glm::quat Orientation() const;
    // For looking at climbing and for its tests
    void SetClimbOverride(int climb) { m_climbOverride = climb; }

    // How low it is carrying itself, 0 to 1, and how flat to its belly, 0 to 1, to fit a crawlspace
    float Crouch() const { return m_crouchTarget; }

    // Which creature this is on the wire
    uint8_t NetId() const { return m_netId; }
    void SetNetId(uint8_t id) { m_netId = id; }
    // The walkable surface it plans over
    void SetNav(const NavMesh* nav) { m_nav = nav; }

    // On a machine that is only shown it
    void Receive(const glm::vec3& position, float yaw, float speed, float windup, float healthFraction,
                 bool alive, bool down = false, float crouch = 0.0f);
    void FollowReceived(float dt);

    // Where it is and how it is lying, with where its torso is drawn, for the console
    std::string DescribePose() const;

    void Destroy();

private:
    void Move(const CreatureIntent& asked, const std::vector<glm::vec3>& others, const std::vector<DoorSense>& doors, float dt);
    glm::vec3 StepOnFloor(const glm::vec3& step, uint16_t crawl) const;
    // Where it is, moved off any wall its body would be in
    glm::vec3 KeptOffWalls(const glm::vec3& at, uint16_t crawl) const;
public:
    void SetWater(std::function<float(const glm::vec3&, float&)> water) { m_water = std::move(water); }
    // Which bodies are doors
    void SetDoorTest(std::function<bool(BodyHandle)> isDoor) { m_isDoor = std::move(isDoor); }
private:
    // Along a line, the nearest of the level and any door met
    RayHit SolidRay(const glm::vec3& from, const glm::vec3& direction, float reach) const;
    std::function<float(const glm::vec3&, float&)> m_water;
    std::function<bool(BodyHandle)> m_isDoor;
    float m_floatLift = 0.0f;
    float m_upright = 0.0f;
    float m_speaking = 0.0f;
    float m_speakTo = 0.0f; // the level of the last of it
    float m_spokenFor = 0.0f;
    glm::vec3 m_spokenTo{0.0f};
    glm::vec3 m_headAt{0.0f};
    glm::vec3 m_mouthAt{0.0f};
    float m_bears = 0.0f;
    bool m_has = false;
    enum class Reaching
    {
        No,
        Coming, // still getting to where it can
        Down
    };
    Reaching m_reach = Reaching::No;
    float m_reachFrom = 0.0f;
    float ReachOut() const;
    void StandToReach(CreatureIntent& intent, float dt);
    glm::vec3 m_reachAt{0.0f};
    // Stooping under a doorway or a low ceiling
    void Duck(float dt);
    float m_eyeRoof = 100.0f; // as high as its eyes come under what is over it
    float m_tooTall = 0.0f;   // how far it still has to come down
    float m_duck = 0.0f;
    float m_duckWanted = 0.0f;
    float m_duckCheck = 0.0f;
    struct Overhead
    {
        glm::vec3 at{0.0f};
        float height = 0.0f;
    };
    std::vector<Overhead> m_overhead;
    bool m_standWanted = false;
    float m_toughness = 1.0f;
    float m_standIdleAt = 0.0f;
    float DoorRadius() const;
    // Whether it is getting anywhere
    glm::vec3 m_progressFrom{0.0f};
    float m_progressCheckAt = 0.0f;
    // Seconds in a row of trying to move and getting nowhere
    int m_stalled = 0;
    float m_ignoreDoorsUntil = -1.0f;
    glm::vec3 AroundDoors(const glm::vec3& heading, const std::vector<DoorSense>& doors) const;
    // Up a wall, across a ceiling, or dropping from it, for one that climbs
    void MoveClinging(const CreatureIntent& intent, float dt);
    bool FindWall();
    // Letting go of the wall or the ceiling, to land on the floor at `onto` or as near it as it can
    void StartDrop(const glm::vec3& onto);
    // How high the ceiling is over a point on the floor, or 0 where there is none within six metres
    float CeilingAbove(const glm::vec3& floor) const;
    // Its heading about the up of whatever it is on, for the rig
    float SurfaceYaw() const;
    void BuildVisual(MeshLibrary& meshes);
    // The traits it was made with, with what its body decides written over them
    static CreatureTraits WithBody(CreatureTraits traits, const CreatureCapabilities& caps);
    void SyncBody(float dt);
    // Falling limp, and getting up again
    void GoLimp();
    void GetUp();
    // The capsules rounds find, onto the bones, or out of the way when it is lying as a ragdoll
    void PlaceHitboxes(const std::vector<glm::mat4>& local, bool away);

    Scene& m_scene;
    PhysicsWorld& m_physics;
    MeshLibrary* m_meshes = nullptr;
    const NavMesh* m_nav = nullptr;
    // Declared before the brain
    CreatureAnatomy m_anatomy;
    CreatureCapabilities m_caps;
    CreatureAnatomy::RestPose m_rest;
    CreatureBrain m_brain;

    glm::vec3 m_position{0.0f};
    float m_yaw = 0.0f;
    // How fast it is turning, radians a second
    float m_yawRate = 0.0f;
    float m_speed = 0.0f;
    glm::vec3 m_velocity{0.0f};
    glm::vec3 m_lastShown{0.0f};
    bool m_shownOnce = false;
    float m_health = 160.0f;
    float m_maxHealth = 160.0f;
    float m_windup = 0.0f;
    // How much of its health went in the last second or so, and how lame its legs have been shot
    float m_burst = 0.0f;
    float m_lame = 0.0f;
    float m_staggerUntil = -1.0f;
    int m_staggerSide = 1;
    // Something its body does of its own accord, standing about
    RigAction m_fidget = RigAction::None;
    float m_fidgetFrom = 0.0f;
    float m_fidgetUntil = -1.0f;
    float m_nextFidget = 6.0f;
    uint32_t m_fidgets = 0;
    bool m_rears = false;
    bool m_shown = false;
    RigAction Fidget(const CreatureIntent& intent, float time);
    // What it does standing about, by who it is
    RigAction Habit(uint32_t pick) const;
    float m_nextStagger = 0.0f;
    bool m_down = false;
    // Lying there and pulling itself along, in jerks, towards here
    bool m_crawling = false;
    // Where it stood when it went down
    glm::vec3 m_limpFrom{0.0f};
    glm::vec3 m_drawOffset{0.0f};
    glm::vec3 m_lastDrawn{0.0f};
    bool m_haveDrawn = false;
    // Off the ceiling the way it got on
    bool DescendNearestWall();
    // Whether the place it is going has a ceiling it could hang from, checked a couple of times a second
    bool m_ceilingAhead = true;
    float m_ceilingAheadCheck = 0.0f;
    glm::vec3 m_crawlTo{0.0f};
    float m_crawlClock = 0.0f;
    float m_crouch = 0.0f;
    float m_crouchTarget = 0.0f;
    float m_shownTime = 0.0f;
    float m_time = 0.0f;
    Action m_action;
    float m_airborne = 0.0f;
    bool m_look = false;
    glm::vec3 m_lookAt{0.0f};

    // The route and when it was worked out
    std::vector<glm::vec3> m_route;
    glm::vec3 m_routeGoal{0.0f};
    float m_routeAge = 1.0e9f;
    // Which corners of the route are the take-off of a jump, and whether the route gets all the way
    std::vector<uint8_t> m_routeJumps;
    bool m_routeReached = true;
    // A jump in progress
    bool m_jumping = false;
    glm::vec3 m_jumpFrom{0.0f};
    glm::vec3 m_jumpTo{0.0f};
    float m_jumpTime = 0.0f;
    float m_jumpDuration = 0.5f;
    // When it is a ladder it is going up or down (NavMesh::kLadder)
    bool m_jumpClimbs = false;
    // Or a window, not yet come to
    bool m_jumpWindow = false;
    bool m_windowAhead = false;
    // Or through the ice, down and out again
    bool m_plunging = false;
    // Whether it can go through one, and would break one to
    bool FitsWindows() const;
    uint16_t WindowsNow() const;
    LiftRide m_lift;
    float m_noLiftUntil = -1.0f; // Given up on one
    // How long its calls and its blows against a door go on being shown
    float m_roarUntil = -1.0f;
    float m_roarFor = 1.3f;
    float m_bashStarted = -1.0f;
    // The jumps its body can make, as the navigation mesh names them, and crawlspaces when it fits them
    uint16_t m_jumps = 0;
    // Climbing
    Cling m_cling = Cling::Floor;
    glm::vec3 m_anchor{0.0f};
    glm::vec3 m_wallFoot{0.0f};
    glm::vec3 m_wallNormal{0.0f, 0.0f, 1.0f};
    float m_wallDepth = 0.4f;
    float m_wallTop = 0.0f;
    // Where it is on the wall, sideways from the foot it started at, in metres
    float m_wallAlong = 0.0f;
    glm::vec3 m_wallHeading{0.0f, 1.0f, 0.0f};
    // Going round a corner, from a floor onto a wall and the like
    struct Corner
    {
        bool active = false;
        glm::vec3 from{0.0f};
        glm::vec3 by{0.0f};
        glm::vec3 to{0.0f};
        glm::vec3 upFrom{0.0f, 1.0f, 0.0f};
        glm::vec3 upTo{0.0f, 1.0f, 0.0f};
        Cling onto = Cling::Floor;
        float t = 0.0f;
        float seconds = 0.5f;
    } m_corner;
    float WallLowest() const;
    float WallHighest() const;
    void TurnCorner(const glm::vec3& from, const glm::vec3& by, const glm::vec3& to, const glm::vec3& upFrom, const glm::vec3& upTo, Cling onto);
    void StepCorner(float dt);
    // Up at the top where there is no ceiling to go over onto
    bool m_wallBack = false;
    // Not up another wall before this
    float m_noClimbUntil = -1.0f;
    float m_wallSince = 0.0f;
    // Whether the floor here is flat along a wall running this way
    bool LevelFloorAt(const glm::vec3& at, const glm::vec3& across) const;
    bool m_haveWall = false;
    float m_wallSearchAt = 0.0f;
    // How far up the wall, or down through the drop, 0 to 1, and the drop's ends and length
    float m_climbT = 0.0f;
    glm::vec3 m_dropFrom{0.0f};
    glm::vec3 m_dropTo{0.0f};
    float m_dropDuration = 0.5f;
    // The ceiling's height over where it is, checked now and then
    float m_ceilingHeight = 0.0f;
    float m_ceilingCheck = 0.0f;
    // Its body turned to what it is on, eased towards `m_surfaceUp`
    glm::quat m_surface{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 m_surfaceUp{0.0f, 1.0f, 0.0f};
    mutable float m_lastSurfaceYaw = 0.0f;
    int m_climbOverride = -1;
    // Whether it is in a crawlspace now, when it was last asked, and how flat it is lying to fit
    bool m_inCrawlspace = false;
    float m_crawlCheck = 0.0f;
    float m_squeeze = 0.0f;

    uint8_t m_netId = 0;
    struct Received
    {
        glm::vec3 position{0.0f};
        float yaw = 0.0f;
        float speed = 0.0f;
        float windup = 0.0f;
        bool alive = true;
        bool down = false;
        float crouch = 0.0f;
    };
    Received m_received;
    float m_receivedAge = 0.0f;
    bool m_hasReceived = false;
    bool m_followedOnce = false;
    Behavior m_shownBehavior = Behavior::Roam;
    bool m_shownQuiet = false;
    glm::vec4 m_noClimb{0.0f};

    BodyHandle m_body;
    glm::vec3 m_bodyHalfExtents{0.2f};
    glm::vec3 m_bodyCentre{0.0f};
    struct Hitbox
    {
        BodyHandle body;
        int bone = -1;
    };
    std::vector<Hitbox> m_hitboxes;

    // The body: one skin, shared between every creature of the same seed
    std::shared_ptr<const CreatureSkin> m_skin;
    CreatureRig m_rig;
    CreatureRagdoll m_ragdoll;
    Entity m_skinEntity;
    Entity m_glintEntity;
    // Its eyes, each turning in its socket under its lids (LookAbout)
    struct EyeBall
    {
        glm::vec3 middle{0.0f}; // in its head at rest
        glm::vec3 facing{0.0f, 0.0f, -1.0f};
        glm::vec3 across{1.0f, 0.0f, 0.0f};
        glm::vec3 gaze{0.0f, 0.0f, -1.0f};
        float size = 0.02f;
        float closed = 0.0f; // how far its lids are over it
    };
    std::vector<EyeBall> m_eyes;
    Entity m_lidEntity;
    MeshHandle m_lidMesh;
    MeshData m_eyeShape;
    MeshData m_lidShape;
    float m_pupil = 0.13f;
    float m_pupilDrawn = -1.0f;
    float m_blink = 0.0f;
    float m_blinkAt = 2.0f;
    float m_film = 0.0f;   // the clear third lid, across and back
    float m_filmAt = 3.0f;
    float m_startle = 0.0f; // it has just seen somebody
    float m_startled = 0.0f;
    bool m_lookedLast = false;
    float m_glanceAt = 0.0f;
    glm::vec3 m_glance{0.0f, 0.0f, -1.0f};
    uint32_t m_eyeRandom = 1;
    void MakeEyes(MeshLibrary& meshes, const std::string& prefix);
    void LookAbout(const glm::mat4& head, bool dead, float dt);
    MeshHandle m_skinMesh;
    MeshHandle m_glintMesh;
    glm::vec3 m_glow{0.0f};
    float m_lit = 1.0f; // how much of that is left in its eyes, down
    std::vector<MeshVertex> m_skinned;
    // What of its body glows (CreatureSkin::glow), bent with it, lit from inside
    std::vector<glm::mat4> m_pose;
    // Getting up out of a heap
    std::vector<glm::mat4> m_fallen;
    // Its bones as last drawn alive and the time before, and how long there was between them
    std::vector<glm::mat4> m_worldNow;
    std::vector<glm::mat4> m_worldBefore;
    float m_worldSeconds = 0.0f;
    // What there is of it on each bone, in the bone's frame
    std::vector<std::vector<glm::vec3>> m_solids;
    float m_getUp = 0.0f;
    // The push the last hit gave it, for which way it falls
    int m_lastHitBone = -1;
    glm::vec3 m_lastHitPush{0.0f};
};

} // namespace pred
