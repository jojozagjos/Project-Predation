#pragma once

#include "Engine/Animation/Skeleton.h"
#include "Engine/Scene/Scene.h"
#include "Game/Items/ItemAppearance.h"
#include "Game/Items/ItemHold.h"
#include "Game/Player/HandFit.h"
#include "Game/Player/HeldPose.h"
#include "Game/Player/PlayerTypes.h"
#include "Game/Player/Ragdoll.h"
#include "Game/Player/SuitAsset.h"
#include "Game/Weapons/WeaponAppearance.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
class MeshLibrary;
class PhysicsWorld;
class DebugDraw;
struct PlayerView;

// Named joints of the humanoid rig
struct HumanoidRig
{
    BoneIndex pelvis = kInvalidBone;
    BoneIndex spine = kInvalidBone;
    BoneIndex chest = kInvalidBone;
    BoneIndex neck = kInvalidBone;
    BoneIndex head = kInvalidBone;

    std::array<BoneIndex, 2> shoulder{kInvalidBone, kInvalidBone};
    std::array<BoneIndex, 2> upperArm{kInvalidBone, kInvalidBone};
    std::array<BoneIndex, 2> lowerArm{kInvalidBone, kInvalidBone};
    std::array<BoneIndex, 2> hand{kInvalidBone, kInvalidBone};

    std::array<BoneIndex, 2> upperLeg{kInvalidBone, kInvalidBone};
    std::array<BoneIndex, 2> lowerLeg{kInvalidBone, kInvalidBone};
    std::array<BoneIndex, 2> foot{kInvalidBone, kInvalidBone};

    float upperLegLength = 0.44f;
    float lowerLegLength = 0.44f;
    float upperArmLength = 0.33f;
    float lowerArmLength = 0.26f;
    float ankleHeight = 0.07f;
    float height = 1.8f;
};

// The player's own body, visible when looking down
class PlayerBody
{
public:
    struct Config
    {
        float stepHeight = 0.14f; // how far a swinging foot lifts
        // How much of that is left when the body is right down
        float crouchStepScale = 0.50f;
        // Stopped with a foot this far from where it stands (of the height)
        float settleDistance = 0.07f;
        float settleWait = 0.8f;
        float settleTime = 0.28f;
        float settleTurn = 20.0f;
        float footPlantSmoothing = 22.0f;
        float weaponHandSmoothing = 26.0f;
        // Where the trigger grip sits when a weapon is carried
        float weaponReadyRight = 0.145f;
        float weaponReadyDown = -0.190f;
        float weaponReadyForward = 0.38f;
        float weaponAimForward = 0.42f;
        // How that carry changes for something short
        float weaponShortForward = 0.07f;  // further out
        float weaponShortRise = 0.06f;     // and higher
        float weaponShortRight = 0.0f;
        // Sighted, a short one is held out on straighter arms
        float weaponShortAimForward = 0.06f;
        float weaponReadyInward = 7.0f;
        // How far the torso blades towards the weapon while one is held
        float weaponCarryTurnDegrees = 7.0f;
        float weaponShoulderForward = 0.075f;
        float weaponShoulderIn = 0.030f;
        float weaponAimMinForward = 0.30f;
        float reloadFollowThrough = 0.28f;
        // How much of the view pitch a carried weapon follows
        float weaponCarryPitchFollow = 1.0f;
        // How much of it a weapon follows downwards while the body is flat
        float weaponPronePitchFollow = 0.22f;
        // How far up a carried weapon may point, in degrees
        float weaponCarryRise = 1.0f;
        float weaponCarryPitchKnee = 24.0f;
        float weaponCarryPitchMaxUp = 89.0f;
        float weaponCarryPitchMaxUpNearWall = 40.0f;
        // How far ahead a wall counts as near
        float weaponWallAheadRange = 1.0f;
        float weaponHoldPitchKnee = 20.0f;
        float weaponHoldPitchMaxUp = 30.0f;
        float weaponSwayAmount = 0.34f;
        float weaponSwayRecover = 11.0f;  // how fast it catches up again
        float weaponBreatheAmount = 0.018f;
        float weaponWalkAmount = 0.018f;
        // Against a wall a long weapon comes in and comes up
        float wallCheckDistance = 1.10f;
        float wallCheckSpeed = 12.0f;
        float weaponWallForward = 0.34f;  // how far forward it still reaches when crowded
        float weaponMinForward = 0.20f;
        float weaponRearMinForward = 0.11f;
        // How far the muzzle drops when there is a wall in front of it
        float weaponWallLower = 14.0f;
        float weaponWallTipMax = 67.0f;
        // How far the hold comes down as it tips
        float weaponWallTipDrop = 0.80f;
        // How far below the eye the hands are held at the very most
        float weaponHoldEyeMargin = 0.06f;
        float weaponGroundLiftMax = 0.10f;
        float weaponWallTipSpeed = 13.0f;
        // How much barrel may be inside something before the drop starts
        float weaponWallTipProbe = 0.09f;
        float weaponWallTipSlack = 0.02f;
        float weaponWallTipFade = 0.20f;
        float weaponAimAllowance = 0.10f;
        float weaponAimHysteresis = 0.12f;
        // How fast the sights come down when the room for them runs out
        float weaponAimBreakSpeed = 9.0f;

        // The pull-back above is a soft rule measured along the view
        float muzzleClearance = 0.05f;
        float heldItemClearance = 0.11f;
        // A swinging foot follows an already-smooth arc
        float footSwingSmoothing = 70.0f;
        // How much of the reachable leg length a step is allowed to use
        float stepReachMargin = 0.99f;
        // How far the knee pole tips downwards as the leg folds
        float kneeDropWhenFolded = 1.35f;
        // How far above the player a foot may be planted
        float maxFootRise = 0.45f;
        // How far below
        float maxFootDrop = 0.40f;
        float hipSwayAmount = 0.016f; // side to side
        float hipBobAmount = 0.02f;

        // Posture
        float leanPerSpeed = 1.1f;    // degrees of forward lean per m/s
        float maxLean = 8.0f;
        float armSwingDegrees = 22.0f;
        // Splays the arms clear of the thighs
        float armRestDegrees = 13.0f;

        // One posture per stance, blended between
        struct StancePose
        {
            float pelvisPitchDeg = 0.0f;  // tips the whole body
            float spineLeanDeg = 0.0f;    // torso folds forward over the hips
            float footBackRatio = 0.0f;
            float footSpread = 1.0f;      // stance width multiplier
            float armForwardDeg = 0.0f;
        };

        // Crouching folds at the hip and knee with the pelvis kept upright
        StancePose stand{0.0f, 0.0f, 0.00f, 1.00f, 0.0f};
        StancePose crouch{0.0f, 46.0f, 0.15f, 1.20f, 10.0f};
        // Prone lays the pelvis flat so the spine continues horizontally
        StancePose prone{87.0f, 0.0f, 0.97f, 0.80f, 0.0f};

        float stanceBlendSpeed = 7.0f;

        // Hips follow the direction of travel
        float hipTurnSpeedMoving = 9.0f;
        float hipTurnSpeedIdle = 6.0f;
        float maxTorsoTwistDegrees = 55.0f; // past this, the hips turn to catch up
        float squareAfter = 1.0f;           // seconds stood twisted before they square up anyway

        // Crawling
        float crawlCycleLength = 0.84f;
        float crawlLift = 0.11f;
        float crawlElbowOut = 0.17f;
        float crawlHandClearance = 0.09f;
        float crawlLegDraw = 0.40f;
        float crawlShoulderRollDegrees = 10.0f; // the shoulder of the arm that reaches, up
        float crawlBendDegrees = 11.0f;
        // The hips turn the other way
        float crawlHipTwistDegrees = 6.0f;
        float proneBreatheDegrees = 1.9f;
        float proneBreatheRate = 1.15f;
        // How fast the body settles onto the slope it is lying on, per second
        float proneGroundFollow = 6.0f;
        float proneTurnSpeed = 30.0f;
        // Turned further than this from the way the body is lying
        float pronePivotSpeed = 4.2f;
        float pronePivotDegrees = 55.0f;

        // Climbing

        float mantleGripSpread = 0.13f;
        float mantleReleaseAt = 0.78f;   // how far through the climb the hands let go
        // How long the hands take to come off the ledge after the climb ends
        float mantleArmFadeSeconds = 0.28f;
        // What the legs do while the arms are on the ledge
        float mantleKneeAt = 0.42f;
        float mantleTrailingFoot = 0.18f;
        float mantleFootAhead = 0.10f;
        // How far through the climb the feet let go of the lip again
        float mantleLegRelease = 0.70f;
        float mantleFoldDegrees = 50.0f;

        // In the air
        float airBlendSpeed = 9.0f;
        float airRiseReference = 4.5f;
        float airTuck = 0.30f;
        float airReach = 0.16f;         // how far they stretch down when falling
        float airArmDegrees = 46.0f;    // how far the arms come out
        float airLeanDegrees = 9.0f;    // torso tips back rising, forward falling

        // Leaning to peek round cover
        float leanBodyScale = 2.0f;

        // Presentation
        float responsiveness = 14.0f; // smoothing rate for posture changes
        // Where the camera sits relative to the head bone
        float eyeForwardOfHead = 0.070f;
        // Added on top of that as the view pitches down
        float eyeForwardLookingDown = 0.115f;
        float eyeAboveHead = 0.085f;
        // Almost nothing
        float skullBehindEye = 0.006f;

        // Crouching folds the torso forward, and the head is pinned to the camera
        float crouchBodyForward = 0.12f;
        bool hideHead = true; // the camera lives inside it
        // Looking through a scope, none of the body or the weapon is drawn to the camera
        bool scoped = false;
        bool visible = true;
        // What is held is already shown where it goes
        bool itemAway = false;
    };

    // The crew suit's colours (SuitLook)
    void SetSuitLook(Scene& scene, const SuitLook& look);
    // In the suit, or in the work clothes worn without it
    void SetSuited(bool suited) { m_suited = suited; }
    // Shown on a stand (the suit locker's), turned whole about where it stands (radians)
    void SetOnStand(float turn)
    {
        m_onStand = true;
        m_standTurn = turn;
    }
    void SetSuitTiers(const std::map<std::string, int>& tiers) { m_suitTiers = tiers; }
    // What the suit's patches print beside the company's mark
    void SetSuitPrint(Scene& scene, const std::string& name, int number);
    // The helmet lamp's lens lit, as the torch is on
    void SetLampLit(Scene& scene, bool lit);
    // Where the lens is, or nothing with no helmet on
    std::optional<glm::vec3> LampPoint(const Scene& scene) const;
    void Build(Scene& scene, MeshLibrary& meshes, const PlayerConfig& playerConfig);
    // Skeleton only, with nothing to draw
    void BuildForSimulation(const PlayerConfig& playerConfig);
    void Destroy(Scene& scene);

    // Runs once per frame after the view is updated
    void Update(Scene& scene, const PlayerState& state, const PlayerView& view,
                const PlayerConfig& playerConfig, PhysicsWorld& physics, float dt);
    // In something's hold: the hands at its head, or at what is round it
    void SetHeldBy(const std::optional<HeldPose>& pose) { m_heldBy = pose; }
    // Sitting in a seat (a shuttle's)
    // How far the hips are from standing to sitting, over the floor and down, `in` of the way through it
    static void SitPath(float in, float& across, float& down, float& lean);
    static constexpr float kSitSeconds = 0.85f;
    void SetSeat(bool seated, const glm::vec3& hips, const glm::quat& turn, float floorBelow);

    void Collapse(const glm::vec3& impulse);
    void Revive();
    struct CorpsePart
    {
        Entity entity;
        MeshHandle own;                 // a mesh nobody else draws, to be given back
        MeshData shape;                 // and what is in it
        bool soft = false;              // teeth go into it
        const MeshData* hard = nullptr; // they do not go into this
    };
    // A still copy of every drawn piece exactly where it is now
    std::vector<CorpsePart> LeaveCorpse(Scene& scene, glm::vec3& middle) const;
    bool IsCollapsed() const { return m_ragdoll.Active(); }
    const Ragdoll& GetRagdoll() const { return m_ragdoll; }
    Ragdoll& GetRagdoll() { return m_ragdoll; }
    void SetWater(const WaterQuery* water) { m_ragdoll.SetWater(water); }

    void DebugDraw(class DebugDraw& draw) const;

    Config& Tuning() { return m_config; }
    const Config& Tuning() const { return m_config; }
    const Skeleton& GetSkeleton() const { return m_skeleton; }
    // A bone as the suit shows it
    const glm::mat4& SuitFrame(BoneIndex bone) const { return m_suitFrames[static_cast<size_t>(bone)]; }
    const Pose& GetPose() const { return m_pose; }
    const HumanoidRig& Rig() const { return m_rig; }

    // Shown or hidden by the game (in a cinematic, say)
    void SetVisible(Scene& scene, bool visible);
    // What it has picked up off the ground (Material::soil), its visor kept clear
    void SetSoiled(Scene& scene, const glm::vec4& soil, float from, float over);
    // How wet it is (Material::drenched)
    void SetDrenched(Scene& scene, float drenched, float up);
    // How much of what falls has settled on it (Material::weathering), its visor kept clear
    void SetSettled(Scene& scene, float settled);
    // Its tuning's `visible` changed
    void RefreshVisible(Scene& scene) { SetVisible(scene, m_shown); }

    // How the weapon is being held this frame
    struct WeaponPose
    {
        float aim = 0.0f;    // 0 held ready, 1 sighted
        float reload = 0.0f; // 0 at the start of a reload, 1 at the end
        float kick = 0.0f;   // 0 to 1, decaying after each shot
        float draw = 1.0f;
        // The other way
        float holster = 1.0f;
        bool reloading = false;
        // The magazine was empty when this reload began
        bool reloadEmpty = false;
        // Run dry and not reloading
        bool emptyHold = false;
        // How far through working the action after a shot, 1 when done
        float cycle = 1.0f;
        // Loaded a round at a time, and how many are on its side to load from
        bool singly = false;
        int side = 0;
        // In it now, and when full
        int rounds = 1;
        int magazine = 1;

        std::string clip;
        float clipProgress = 0.0f;
    };

    // Puts a weapon in the character's hands, built from its data entry
    // A magazine thrown clear of the weapon, for the world to take on
    struct ThrownMagazine
    {
        struct Piece
        {
            MeshHandle mesh;
            Material material;
        };
        std::vector<Piece> pieces;
        glm::vec3 centre{0.0f}; // of the box round it, in its own frame
        glm::vec3 half{0.0f};
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 spin{0.0f};
    };
    std::vector<ThrownMagazine> TakeThrown() { return std::exchange(m_thrown, {}); }

    void SetWeapon(Scene& scene, MeshLibrary& meshes, const WeaponDefinition* definition);
    // All of them made ahead of being drawn
    void PrepareWeapons(Scene& scene, MeshLibrary& meshes, std::span<const WeaponDefinition> weapons);
    // Puts a model in the hands directly, without going through the weapon database or the disk
    void SetWeaponFromModel(Scene& scene, MeshLibrary& meshes, const WeaponDefinition& definition,
                            const ModelAsset& model);
    // Rereads the sockets of a model already in the hands, without rebuilding a thing that is drawn
    void RefreshWeaponSockets(const WeaponDefinition& definition, const ModelAsset& model);
    void SetTextureLibrary(TextureLibrary& textures) { m_textures = &textures; }
    // The same, with nothing to draw
    void SetWeaponForSimulation(const WeaponDefinition* definition);
    // The same, but taking the sockets from a real model instead of the generated box
    void SetWeaponModelForSimulation(const WeaponDefinition& definition, const ModelAsset& model);
    void SetWeaponPose(const WeaponPose& pose) { m_weaponPose = pose; }
    // Something that is not a weapon, carried in one hand
    void SetHeldItem(Scene& scene, MeshLibrary& meshes, const std::string& name, const std::vector<ItemPart>& parts);
    void ClearHeldItem(Scene& scene);
    // Where a carried item is, and how it is held
    void SetHeldItemHold(const ItemHold& hold) { m_itemHold = hold; }
    // Where a move has the item right now, on top of where it is carried. One move runs into the next
    void SetHeldItemPose(ItemPose pose);
    // A hand put out to something in the world and taken back: `into` the way it goes in, `hold` how long it stays there
    void ReachTo(const glm::vec3& at, const glm::vec3& into, WorkGrip grip, float hold = 0.16f);
    // The same with one hand, for as long as it is asked for every frame (0 left, 1 right)
    void ReachWith(int side, const glm::vec3& at, const glm::vec3& into, WorkGrip grip, float hold = 0.05f);
    // What it closes its fingers on there, asked for with it
    // A bar it closes round, the way that runs; and how far it has rolled over with what it turns, in radians
    void ReachAlong(int side, const glm::vec3& axis);
    void ReachRoll(int side, float radians);
    void ReachRound(int side, std::shared_ptr<const SolidShape> shape, const glm::mat4& placed);
    // What the hands are doing with a weapon or an item just now: how it is moved (metres) and turned (degrees, x y z), and
    // where the hand working it has got to. Nothing while it is only held, or fired
    struct Doing
    {
        glm::vec3 shift{0.0f};
        glm::vec3 turn{0.0f};
        glm::vec3 hand{0.0f};
        bool any = false;
    };
    Doing HandsDoing() const;
    // How far a hand is out (0 to 1)
    float Reaching(int side) const { return m_reach[static_cast<size_t>(side)].out; }
    // How brightly the carried item glows
    void SetHeldItemGlow(Scene& scene, const glm::vec3& emissive);
    // What the carried item is drawn with, for a device to paint its screen on
    MeshRenderer* HeldItemRenderer(Scene& scene);
    // The same, with nothing to draw
    void SetHeldItemForSimulation(bool held)
    {
        m_carried += held && !m_hasHeldItem ? 1 : 0;
        m_itemFresh = m_itemFresh || (held && !m_hasHeldItem);
        m_hasHeldItem = held;
    }
    // Where the carried item is drawn
    glm::vec3 HeldItemOrigin() const { return m_heldItemTransform.position; }
    const Transform& HeldItemPlace() const { return m_heldItemTransform; }
    bool HasWeapon() const { return m_hasWeapon; }
    // Where a round would appear to leave the model, for the muzzle flash
    glm::vec3 MuzzlePoint() const;
    // Where a burner's pilot flame is, if that is what is held and shown
    bool PilotPoint(glm::vec3& out, glm::vec3& along) const;
    // Where the gas comes out of its pack, blown out `along`: high and low on either side
    std::array<glm::vec3, 4> Nozzles() const;
    // How many times a hand has taken hold of something, afloat, since this was last asked
    int TakeGrips() { return std::exchange(m_grips, 0); }
    // And whether its legs have pushed off
    bool TakePush() { return std::exchange(m_pushed, false); }
    // Where the weapon is held
    glm::vec3 WeaponOrigin() const { return m_weaponTransform.position; }
    // The point on the weapon the carry tuning actually places
    glm::vec3 HoldPoint() const { return m_weaponHold; }
    // How far the muzzle is currently dropped to stay out of what is in front of it, in degrees
    float MuzzleTipDegrees() const { return glm::degrees(m_muzzleTip); }
    // Whether there is room in front of the player to put the sights up
    bool AimHasRoom() const { return !m_aimBlocked; }
    // How long the held weapon's clip of that name runs, 0 when it has none
    float WeaponClipSeconds(const std::string& name) const;
    // Whether a climb still has hold of the arms
    bool ArmsAreClimbing() const { return m_mantleFade > 0.001f || m_ladderFade > 0.001f; }
    // Which way the held weapon is turned
    glm::quat WeaponRotation() const { return m_weaponTransform.rotation; }
    // What is being held, for the weapon bench
    const WeaponVisual& Weapon() const { return m_weaponVisual; }
    // Where the sight line leaves the weapon
    glm::vec3 SightPoint() const
    {
        return m_weaponTransform.position + m_weaponTransform.rotation * m_weaponVisual.sightPoint;
    }
    // How far a joint keeps off the floor once the body is a ragdoll, sized to what is drawn at it
    float BoneRadius(BoneIndex bone) const
    {
        return bone != kInvalidBone && static_cast<size_t>(bone) < m_boneRadius.size()
                   ? m_boneRadius[static_cast<size_t>(bone)]
                   : 0.0f;
    }
    glm::vec3 DebugSkullCentre() const;
    // Where the support hand pressed
    glm::vec3 m_debugContact{0.0f};

    // Which way the body is lying or facing
    float BodyYaw() const { return m_bodyYaw; }

private:
    // How a piece of gear is oriented
    enum class PartFrame : uint8_t
    {
        BodyYaw,  // upright, facing the way the body faces
        BoneFrame
    };

    // One drawn piece
    struct Part
    {
        BoneIndex from = kInvalidBone;
        BoneIndex to = kInvalidBone;
        glm::vec3 size{0.1f};
        glm::vec3 offset{0.0f};
        PartFrame frame = PartFrame::BodyYaw;
        Entity entity;
        MeshHandle mesh;
        float bindLength = 0.0f;
        bool hiddenInFirstPerson = false;
    };

    struct FootState
    {
        glm::vec3 position{0.0f};  // smoothed, and what actually gets drawn
        glm::vec3 plant{0.0f};     // the world point this foot is standing on
        glm::vec3 swingFrom{0.0f}; // where the current step started
        bool inSwing = false;
        bool planted = true;
        // Whether this foot has been left standing where it was put
        bool holding = false;
        // The height of the surface this foot last landed on
        float groundY = 0.0f;
        bool standing = false;
        // Stopped with this foot out of place, a step to where it stands
        float settle = -1.0f;
        // How long since it last stepped into place
        float settleRest = 0.0f;
        // Which way the body faced when this foot was put down standing (level)
        glm::vec3 plantFacing{0.0f, 0.0f, -1.0f};
        glm::vec3 pointing{0.0f, 0.0f, -1.0f};
    };

    void BuildSkeleton(const PlayerConfig& playerConfig);
    void BuildParts(Scene& scene, MeshLibrary& meshes);
    // Places the weapon and puts both hands on it
    bool UpdateWeaponHold(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics,
                          float dt);
    // One entity per weapon part, however the visual was arrived at
    void BuildWeaponEntities(Scene& scene, MeshLibrary& meshes, const WeaponDefinition& definition);
    // Which way a bone's front faces, carried between frames so a limb's roll can never flip
    glm::vec3 RollFront(BoneIndex bone, const glm::vec3& axis, const glm::vec3& hinge);
    // Places a limb bone from `a` to `b`, rolled so its front faces the way its joint bends
    glm::mat4 SegmentFrame(BoneIndex bone, const glm::vec3& a, const glm::vec3& b,
                           const glm::vec3& hinge);
    glm::vec3 ClearOfWorld(PhysicsWorld& physics, const glm::vec3& eye, glm::vec3 wanted,
                           float clearance) const;
    void DestroyWeapon(Scene& scene);
    // Every gun as it was first made, for the next time it is drawn
    struct MadeWeapon;
    void KeepWeapon(const WeaponDefinition& definition, const Scene& scene, const MeshLibrary& meshes) const;
    bool TakeKeptWeapon(Scene& scene, const MeshLibrary& meshes, const WeaponDefinition& definition);
    // The reach-and-pull crawl
    void UpdateCrawlArms(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics,
                         float dt, bool supportArmOnly);
    void UpdatePosture(const PlayerState& state, const PlayerView& view, const PlayerConfig& playerConfig,
                       float dt);
    // Arms are solved before legs on purpose
    void UpdateClimbFades(const PlayerState& state, float dt);
    void UpdateArms(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics, float dt);
    // A hand out to what is being used
    void UpdateReach(const PlayerView& view, float dt);
    // The arms going over from what they had to what they have
    void SeamArms(bool free, bool swimming, float dt);
    // Poses the right arm to carry a held item and puts the item in the hand
    bool HoldingWithBoth() const;
    void UpdateHeldItem(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics,
                        float dt);
    // Both hands on the lip of the ledge for the pull, then released as the body comes over
    void UpdateMantleArms(const PlayerState& state, float weight);
    // The legs, which draw a knee up onto the ledge and stand on it
    void UpdateMantleLegs(const PlayerState& state, float weight);
    // Up and down a ladder
    void UpdateLadderArms(const PlayerState& state, float weight);
    void UpdateLadderLegs(const PlayerState& state, float weight);
    // Swimming: the whole body posed for it, in place of the posture, arms and legs (see the definition)
    void UpdateSwim(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics, float dt);
    void UpdateHeldBy(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics, float dt);
    // What it does next is eased into from the pose it has
    void CarryPoseOn();
    // Sitting in a seat (SetSeat)
    void UpdateSit(const PlayerView& view);
    void UpdateLegs(const PlayerState& state, const PlayerView& view, const PlayerConfig& playerConfig,
                    PhysicsWorld& physics, float dt);
    void PushToScene(Scene& scene);
    // Into or out of the water
    void HandOff(float dt);

    Skeleton m_skeleton;
    Pose m_pose;
    HumanoidRig m_rig;
    Config m_config;
    std::vector<Part> m_parts;

    // The crew suit (SuitAsset), when it could be read
    struct SuitPiece
    {
        const SuitPartAsset* asset = nullptr;
        Entity entity;
        MeshHandle mesh;
        BoneIndex bone = kInvalidBone; // rigid: the bone it rides
        bool hiddenInFirstPerson = false;
        MeshData coloured;             // skinned: as modelled, in this body's look
        std::vector<SkinWeights> weights; // its own, where a forearm's twist is shared out along it
        int twists = -1;               // rigid on a forearm by the wrist: the side it turns with
    };
    // The forearms turned with the hands, more the nearer the wrist
    void ShareTwist(SuitPiece& piece, const SuitAsset& suit);
    std::array<float, 2> m_forearmTwist{};
    // The lag, breath and stride of what is carried, as turns right and up
    glm::vec2 CarrySway(const PlayerView& view, float aim, float dt, float steps = 1.0f);
    void BuildSuit(Scene& scene, MeshLibrary& meshes, const SuitAsset& suit);
    void DestroySuit(Scene& scene);
    // The port on the right sleeve, out of it along +y
    glm::mat4 ArmPort() const;
    void PushSuit(Scene& scene);
    bool SuitPieceShown(const SuitPiece& piece) const;
    void PrintSuit(Scene& scene);
    // The head as the suit is drawn on it
    glm::mat4 SuitHead() const;
    // Each bone as the suit takes it this frame (m_suitFrames)
    void SuitFrames();
    void SkinSuitPiece(const SuitPiece& piece, const glm::vec3& origin, std::vector<MeshVertex>& out, AABB& bounds) const;
    // How far each hand is closed (0 open, 1 gripping), eased to what it is doing
    void UpdateGrip(float dt, bool swimming);
    std::vector<SuitPiece> m_suit;
    std::vector<Entity> m_armPort;
    glm::mat4 m_cartridgeMoved{1.0f}; // from where it lies in the item to where it is
    std::vector<BoneIndex> m_suitBones;     // the suit asset's bones, as this skeleton's
    std::vector<glm::mat4> m_suitBind;        // by this skeleton's bones
    std::vector<glm::mat4> m_suitInverseBind; // and undone
    std::vector<glm::mat4> m_suitFrames;      // by this skeleton's bones
    // Which way each hand's palm is to face this frame, set by whatever is holding the hand
    std::array<glm::vec3, 2> m_palmFace{};
    std::vector<glm::mat4> m_suitSkinning;  // by the asset's bones, this frame
    std::vector<MeshVertex> m_suitScratch;
    // Its cloth being bent this frame, and that shared out
    struct SuitBend
    {
        const SuitPiece* piece = nullptr;
        glm::vec3 origin{0.0f};
        size_t at = 0; // in m_suitScratch
        size_t lots = 0;
    };
    struct SuitLot
    {
        size_t bend = 0;
        size_t first = 0;
        AABB box;
    };
    std::vector<SuitBend> m_suitBends;
    std::vector<SuitLot> m_suitLots;
    SuitLook m_suitLook = SuitLook::Issued();
    bool m_suited = true;
    std::map<std::string, int> m_suitTiers;
    std::string m_suitName = "operator";
    std::string m_suitNumber = "01";
    std::string m_suitPrinted;
    bool m_lampLit = false;
    // How far each hand's fingers, index finger and thumb are closed, left then right
    std::array<float, 2> m_grip{0.0f, 0.0f};
    std::array<float, 2> m_gripIndex{0.0f, 0.0f};
    std::array<float, 2> m_gripThumb{0.0f, 0.0f};
    // Closed onto the thing held, as it was last worked out and from where
    struct FingerFit
    {
        FingerClose close{};
        FingerClose touch{};
        glm::mat4 from{0.0f};
        std::array<float, 5> rest{};
        const SolidShape* on = nullptr;
        float weight = 0.0f;
    };
    std::array<FingerFit, 2> m_fingerFit;
    SolidShape m_heldShape;
    // The weapon where each hand holds it, and each part of it a hand takes hold of, in that part's frame
    struct GunShape
    {
        SolidShape shape;
        int part = -1; // -1: goes with the whole weapon
    };
    std::array<GunShape, 2> m_gunAt;
    std::vector<GunShape> m_gunParts;
    // How far each palm has been brought onto the part it has hold of
    std::array<float, 2> m_palmOnto{};
    void BuildGunShapes();
    const GunShape* GunPartAt(const glm::vec3& at, float within, const SolidShape* had) const;
    void FitToGun(int side, const glm::mat4& hand, float dt);
    // How far each hand is off the weapon, a clip having it elsewhere
    std::array<float, 2> m_handAway{};
    MeshLibrary* m_meshes = nullptr;

    std::vector<Entity> m_weaponParts;
    // The rounds in the magazine drawn down to each row of them, and how full it has to be for that row
    struct RoundsShown
    {
        size_t part = 0;
        std::vector<std::pair<float, MeshHandle>> rows;
    };
    std::vector<RoundsShown> m_roundsShown;
    void BuildRoundsShown(MeshLibrary& meshes, const std::string& key);
    std::vector<ThrownMagazine> m_thrown;
    void ThrowMagazine(Scene& scene);
    std::vector<Transform> m_weaponPartTransforms;
    Entity m_weaponEntity;  // the first part, and what HasWeapon asks about
    Transform m_weaponTransform;
    // Where the carry tuning put the hold this frame, in world space
    glm::vec3 m_weaponHold{0.0f};
    // Where the shoulders sit in the chest when nothing is being held
    std::array<glm::vec3, 2> m_shoulderRest{glm::vec3(0.0f), glm::vec3(0.0f)};
    std::string m_weaponFitting;
    float m_flashShown = 1.0f;
    float m_muzzleFlash = 0.0f;
 public:
    // Set when a shot is fired
    void SetMuzzleFlashShape(float roll, float spread)
    {
        m_muzzleFlashRoll = roll;
        m_muzzleFlashSpread = spread;
    }
    // How bright the flash is this frame, 0 to 1, for the light that goes with it
    float MuzzleFlashStrength() const { return m_muzzleFlash; }
    float MuzzleFlashRoll() const { return m_muzzleFlashRoll; }
 private:
    // Rolled and stretched differently every shot
    float m_muzzleFlashRoll = 0.0f;
    float m_muzzleFlashSpread = 1.0f;
    WeaponVisual m_weaponVisual;
    WeaponId m_weaponId = kInvalidWeapon;
    bool m_hasWeapon = false;
    WeaponPose m_weaponPose;
    // The weapon lags the view a little when the player turns, then catches up
    glm::vec2 m_weaponSway{0.0f};
    float m_lastViewYaw = 0.0f;
    float m_lastViewPitch = 0.0f;
    glm::vec2 m_viewRate{0.0f};
    float m_swayClock = 0.0f;   // drives the breathing movement
    // What each stage of the weapon hold did this frame, in degrees and metres
public:
    struct HoldTrace
    {
        float holdPitchDeg = 0.0f;   // the frame the weapon is positioned in
        float carryPitchDeg = 0.0f;  // the frame it points along
        float tipDeg = 0.0f;         // muzzle correction at a wall
        float tipDropM = 0.0f;       // how far the hands came down with it
        float groundLiftM = 0.0f;
        float holdAboveEyeM = 0.0f;  // where the grip ended up
    };
    const HoldTrace& LastHoldTrace() const { return m_holdTrace; }

private:
    HoldTrace m_holdTrace;
    // Which way the ground under the player faces, eased
    glm::vec3 m_groundNormal{0.0f, 1.0f, 0.0f};
    std::array<FootState, 2> m_feet;
    std::array<FootState, 2> m_hands; // same shape
    // How far each joint keeps off the floor as a ragdoll, sized to what is drawn there
    std::vector<float> m_boneRadius;
    // Which way each bone was facing last frame
    std::vector<glm::vec3> m_boneFront;
    TextureLibrary* m_textures = nullptr;
    // How far through the reload movement, kept separately from the reload itself
    float m_reloadPlay = 0.0f;
    // Where the clip playing has the weapon and the hands, and where the one before left them
    struct ClipPose
    {
        glm::vec3 shift{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        std::array<glm::vec3, 2> hand{};
        std::array<glm::quat, 2> handTurn{glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
        std::array<bool, 2> handMoved{};
    };
    ClipPose m_seamShown;
    ClipPose m_seamFrom;
    const void* m_seamAsset = nullptr;
    const void* m_seamClip = nullptr;
    float m_seamAt = 0.0f;
    float m_seam = 1.0f;
    float m_seamSeconds = 0.2f;
    // How far the support hand has got back onto the weapon since it let go of it, 0 to 1
    float m_supportRejoin = 1.0f;
    // How the support hand was last turned in the reload, against the weapon, to come back from smoothly
    glm::vec3 m_rejoinAt{0.0f}; // where the support hand comes back to the weapon from, about the chest
    bool m_weaponFresh = false; // just come up into the hands
    glm::quat m_rejoinFrom{1.0f, 0.0f, 0.0f, 0.0f};
    float m_rejoinTurn = 1.0f;
    // The same for the hand a crawl uses
    float m_crawlHandReturn = 1.0f;
    // Where that hand was when the reload let go of it
    glm::vec3 m_crawlHandRelease{0.0f};
    // Where the reloading hand is, in the carry frame
    glm::vec3 m_reloadHandLocal{0.0f};
    bool m_reloadHandValid = false;
    bool m_reloadRunning = false;
    // Loading singly: how far the weapon is rolled over for it, 0 to 1, over all the rounds of it
    float m_feedLean = 0.0f;
    // Rounds left in the rack on its side (-1 not counted yet), and the one being taken now
    int m_rack = -1;
    bool m_rackTaken = false;
    bool m_fromPouch = false;
    float m_feedLast = 1.0f;
    glm::vec3 m_rackReach{0.0f};
    // A block of chambers stepping through the weapon: how many steps from its middle
    float m_blockStep = 0.0f;
    void UpdateRack();
    // The clip being shown, and where the weapon is for it
    std::string m_shownClip;
    float m_shownClipAt = 0.0f;
    glm::mat4 m_weaponMatrix{1.0f};
    glm::vec3 m_blockShift{0.0f};
    glm::vec3 m_carriedVelocity{0.0f};
    glm::vec3 m_wentFrom{0.0f}; // where it was last drawn
    float m_going = 1.0f;       // how much of its speed it is really getting
    bool m_magazineThrown = false;
    float m_flatness = 0.0f;            // 0 upright, 1 fully prone
    // How far through the crouch, 0 standing to 1 fully down
    float m_crouchness = 0.0f;
    float m_airborne = 0.0f;          // 0 on the ground, 1 fully in the air
    float m_airRise = 0.0f;           // +1 rising, -1 falling
    // Shuffling round on the spot while prone
    bool m_pronePivoting = false;
    float m_pronePivotSign = 1.0f;

    glm::quat BodyRotation() const;
public:
    // The same rotation, for a test that has to ask how the body is lying
    glm::quat BodyRotationForTest() const { return BodyRotation(); }
private:

    glm::vec3 m_rootPosition{0.0f};
    float m_bodyYaw = 0.0f;
    bool m_turningRound = false; // the hips on their way round to where the eyes look
    float m_twistedFor = 0.0f;
    float m_lean = 0.0f;
    // Whether the crawl had the arms last frame
    bool m_crawlArmsOn = false;
    // How the suit's arms were turned when last shown: upper, forearm and hand
    std::array<std::array<glm::quat, 3>, 2> m_armShown{};
    bool m_armShownSet = false;
    // How long the arms still turn no faster than arms can, getting down and up
    float m_armEase = 0.0f;
    float m_frameSeconds = 0.0f;
    void SetSuitBind(float armDegrees, float legDegrees);
    // The live posture, smoothed towards the target stance so transitions animate
    Config::StancePose m_pose_blend;
    bool m_offFloor = false; // on its way up from lying down, or down to it
    float m_stridePhase = 0.0f;
    // Signed distance crawled along the body
    float m_crawlDistance = 0.0f;
    // Which way the crawl reaches, in the body's own frame
    glm::vec2 m_crawlWay{0.0f, 1.0f};
    // Swimming: how far over the body lies, how far it leans to the side
    float m_swimLie = 0.0f;
    float m_swimAdrift = 0.0f; // with no weight rather than in water
    // Afloat, a hand on something it pulls itself along by
    struct Grip
    {
        glm::vec3 at{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        glm::vec3 from{0.0f};
        bool held = false;
        float reached = 1.0f; // from where it was to there
        float in = 0.0f;
        float wait = 0.0f;
        // What it last let go of, and how long ago
        glm::vec3 last{0.0f};
        float since = 9.0f;
    };
    std::array<Grip, 2> m_floatGrip;
    // The left hand let go of what it helps hold, to swim or pull along with, 0 to 1
    float m_swimFree = 0.0f;
    int m_grips = 0;
    bool m_pushed = false;
    // And its feet on what they push off from
    glm::vec3 m_pushAt{0.0f};
    glm::vec3 m_pushNormal{0.0f, 1.0f, 0.0f};
    float m_pushFor = 9.0f;
    glm::vec3 m_floatWas{0.0f};
    bool m_floated = false;
    // The left hand has something to do with what is held
    bool SupportBusy() const;
    void UpdateGrips(const PlayerState& state, PhysicsWorld& physics, const glm::vec3& front, const glm::vec3& right, float dt);
    float m_swimRoll = 0.0f;
    float m_swimStroking = 0.0f;
    float m_swimStroke = 0.0f;
    float m_swimFloor = 0.0f;
    float m_swimTread = 0.0f;
    bool m_swimming = false;
    std::optional<HeldPose> m_heldBy;
    bool m_wasHeldBy = false;
    float m_heldClock = 0.0f;
    // Sitting (SetSeat)
    bool m_seated = false;
    bool m_wasSeated = false;
    // Let down into it from standing, and up out of it again
    glm::vec3 m_sitFromHips{0.0f};
    glm::quat m_sitFromTurn{1.0f, 0.0f, 0.0f, 0.0f};
    float m_sitIn = 1.0f;
    bool m_rising = false;
    glm::vec3 m_seatHips{0.0f};
    glm::quat m_seatTurn{1.0f, 0.0f, 0.0f, 0.0f};
    float m_seatFloor = 0.45f;
    std::vector<glm::mat4> m_handoffPose; // each bone about the body
    float m_handoff = 0.0f;               // how much of it is left, 1 to 0
    bool m_onStand = false;
    float m_standTurn = 0.0f;
    glm::mat4 m_lastRoot{1.0f};           // the body's own frame last frame
    // How much of the arms the climb owns
    float m_mantleFade = 0.0f;
    // On a ladder (PlayerState::climbing)
    float m_ladderFade = 0.0f;
    // How much extra sway injury is adding to a held weapon
    float m_injurySway = 0.0f;
    // 1 when nothing is in front of the eye, 0 when a wall is right against it
    float m_wallClearance = 1.0f;
    // How far the muzzle is currently dropped to keep the barrel out of whatever is in front of it
    float m_muzzleTip = 0.0f;
    // How close a wall is straight ahead, 0 to 1
    float m_wallAhead = 0.0f;
    // Whether there is room in front to put the sights up, and how far down they have got
    bool m_aimBlocked = false;
    float m_aimRoom = 1.0f;
    // Set when the body has just been put somewhere
    bool m_placeLimbs = true;
    Ragdoll m_ragdoll;
    Pose m_poseBefore; // a frame ago
    std::vector<Entity> m_heldItemParts;
    // What each moves as, about where, and whether it is what lights up
    struct HeldPiece
    {
        std::string moves;
        glm::vec3 pivot{0.0f};
        bool glows = false;
    };
    std::vector<HeldPiece> m_heldItemPieces;
    // How the thing in the hand sits there, from its own definition
    ItemHold m_itemHold;
    bool m_itemFresh = false; // just taken in hand
    ItemPose m_itemPose; // as shown
    ItemPose m_itemPoseTo;
    ItemPose m_itemPoseFrom;
    float m_itemSeam = 1.0f;
    // An arm by its joints, and how each of its bones is turned
    struct ArmPlace
    {
        glm::vec3 shoulder{0.0f};
        glm::vec3 elbow{0.0f};
        glm::vec3 wrist{0.0f};
        glm::quat upper{1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat lower{1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat hand{1.0f, 0.0f, 0.0f, 0.0f};
        ArmPlace In(const glm::mat4& frame) const;
    };
    ArmPlace ArmNow(int side) const;
    // Between two places the wrist goes straight and the hand turns the short way, the elbow following
    void PlaceArm(int side, const ArmPlace& from, const ArmPlace& to, float share);
    // Against the chest, as last shown, and as they were when what is carried changed
    std::array<ArmPlace, 2> m_armPosed{};
    std::array<ArmPlace, 2> m_armFrom{};
    float m_armSeam = 1.0f;
    int m_carried = 0; // counts every item taken in hand
    int m_carriedWas = -1;
    struct Reach
    {
        glm::vec3 at{0.0f};
        glm::vec3 into{0.0f, 0.0f, -1.0f};
        WorkGrip grip = WorkGrip::Point;
        float hold = 0.0f; // seconds left of it
        bool asked = false; // since it was last posed
        std::shared_ptr<const SolidShape> round;
        glm::mat4 roundAt{1.0f};
        glm::vec3 axis{0.0f}; // of a bar, or nought
        float roll = 0.0f;
        float slid = 0.0f; // along the edge it is on, to have the thumb clear of the face
        float off = 0.0f;  // backed off what it has let go of, before it comes away
        float out = 0.0f;
    };
    std::array<Reach, 2> m_reach;
    // A pointing finger's tip, in its hand's own frame
    std::array<glm::vec3, 2> m_pointTip{};
    // And where its finger and thumb meet
    std::array<glm::vec3, 2> m_pinchTip{};
    bool m_hasHeldItem = false;
    Transform m_heldItemTransform;
    float m_gaitWeight = 0.0f;
    bool m_built = false;
    bool m_shown = true; // SetVisible
};

} // namespace pred
