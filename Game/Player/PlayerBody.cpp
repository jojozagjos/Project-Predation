#include "Game/Player/PlayerBody.h"

#include "Engine/Animation/IK.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Workers.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"
#include "Game/Player/PlayerController.h"
#include "Game/World/PropKit.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

namespace pred
{
namespace
{
constexpr int kLeft = 0;
constexpr int kRight = 1;

// How long rolling a weapon over to load it takes
constexpr float kFeedLeanSeconds = 0.2f;

// When in a clip a part comes into sight
float ShownFrom(const AnimationClip& clip, const char* part)
{
    for (const AnimationTrack& track : clip.tracks)
    {
        if (track.part != part)
        {
            continue;
        }
        for (const AnimationKey& key : track.keys)
        {
            if (key.visible > 0.5f)
            {
                return key.time;
            }
        }
    }
    return clip.duration;
}

// A point on a closed loop through `keys`, at `t` of the cycle
struct LoopKey
{
    float t;
    glm::vec3 at;
};
template <size_t N> glm::vec3 AroundLoop(const LoopKey (&keys)[N], float t)
{
    t -= std::floor(t);
    size_t i = N - 1;
    for (size_t k = 0; k + 1 < N; ++k)
    {
        if (t >= keys[k].t && t < keys[k + 1].t)
        {
            i = k;
            break;
        }
    }
    const size_t j = (i + 1) % N;
    const float from = keys[i].t;
    const float to = j == 0 ? keys[0].t + 1.0f : keys[j].t;
    const float u = std::clamp(((t < from ? t + 1.0f : t) - from) / std::max(to - from, 1.0e-4f), 0.0f, 1.0f);
    // Catmull-Rom through the key before, these two and the one after
    const glm::vec3& p0 = keys[(i + N - 1) % N].at;
    const glm::vec3& p1 = keys[i].at;
    const glm::vec3& p2 = keys[j].at;
    const glm::vec3& p3 = keys[(j + 1) % N].at;
    const float u2 = u * u;
    const float u3 = u2 * u;
    return 0.5f * (2.0f * p1 + (p2 - p0) * u + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * u2 + (3.0f * p1 - p0 - 3.0f * p2 + p3) * u3);
}

// Anthropometric ratios, expressed as fractions of total standing height
namespace Ratio
{
constexpr float kPelvisHeight = 0.530f;
constexpr float kHipHalfWidth = 0.055f;
// A little longer than a tape measure says, and deliberately
constexpr float kUpperLeg = 0.2512f;
constexpr float kLowerLeg = 0.2522f;
constexpr float kAnkle = 0.039f;
// Heights up the torso, each measured from the joint below it, as fractions of standing height
constexpr float kSpine = 0.090f; // pelvis to the waist
constexpr float kChest = 0.170f;
constexpr float kNeck = 0.035f;  // ribcage to the base of the neck
constexpr float kHead = 0.048f;  // neck to the jaw
constexpr float kShoulderHalfWidth = 0.115f;
constexpr float kShoulderRise = 0.028f;
constexpr float kUpperArm = 0.186f;
constexpr float kLowerArm = 0.146f;

// How thick each part is drawn, as fractions of standing height
constexpr float kHipsWide = 0.150f, kHipsDeep = 0.108f;
constexpr float kAbdomenWide = 0.160f, kAbdomenDeep = 0.112f;
constexpr float kChestWide = 0.215f, kChestDeep = 0.120f;
constexpr float kNeckWide = 0.050f, kNeckDeep = 0.050f;
constexpr float kHeadWide = 0.098f, kHeadTall = 0.132f, kHeadDeep = 0.118f;
constexpr float kUpperArmWide = 0.060f, kUpperArmDeep = 0.060f;
constexpr float kLowerArmWide = 0.050f, kLowerArmDeep = 0.050f;
constexpr float kHandWide = 0.050f, kHandTall = 0.082f, kHandDeep = 0.046f;
constexpr float kThighWide = 0.086f, kThighDeep = 0.086f;
constexpr float kShinWide = 0.068f, kShinDeep = 0.068f;
constexpr float kBootWide = 0.074f, kBootDeep = 0.160f;
} // namespace Ratio

float WrapAngle(float radians)
{
    while (radians > glm::pi<float>())
    {
        radians -= glm::two_pi<float>();
    }
    while (radians <= -glm::pi<float>())
    {
        radians += glm::two_pi<float>();
    }
    return radians;
}

Transform LocalOffset(float x, float y, float z)
{
    Transform transform;
    transform.position = {x, y, z};
    return transform;
}

// A matrix placing a segment that runs from `a` to `b`
glm::mat4 SegmentMatrix(const glm::vec3& a, const glm::vec3& b, const glm::vec3& front)
{
    return glm::translate(glm::mat4(1.0f), a) * glm::mat4_cast(AlignYWithRoll(b - a, front));
}

// A hand's frame at the wrist: along it to the knuckles, and the way its palm faces
constexpr float kPointClose = 0.08f; // a pointing finger, nearly straight

glm::mat4 HandFrame(const glm::vec3& wrist, const glm::vec3& along, const glm::vec3& palm, int side)
{
    const glm::vec3 y = glm::normalize(along + glm::vec3(1e-6f));
    glm::vec3 x = palm * (side == 0 ? 1.0f : -1.0f);
    x -= y * glm::dot(x, y);
    x = glm::length(x) > 1e-4f ? glm::normalize(x) : glm::normalize(glm::cross(y, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-6f));
    return glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(glm::cross(x, y), 0.0f), glm::vec4(wrist, 1.0f));
}

// An elbow behind the hand it carries, so the wrist is not bent more than it has to be
glm::vec3 BehindHand(const glm::vec3& pole, const glm::vec3& along, const glm::vec3& reach)
{
    const glm::vec3 out = glm::normalize(reach + glm::vec3(1e-6f));
    glm::vec3 behind = out * glm::dot(along, out) - along;
    // Never lifting the elbow
    behind.y = std::min(behind.y, 0.0f);
    const float bent = glm::length(behind);
    return bent > 0.05f ? glm::normalize(glm::mix(pole, behind / bent, 0.3f * glm::smoothstep(0.05f, 0.5f, bent)) + glm::vec3(1e-6f)) : pole;
}

// A hand out to something used, and back
constexpr float kReachOutSeconds = 0.13f;
constexpr float kReachBackSeconds = 0.24f;

// How far along the hand from the wrist the middle of the palm is, and how far the palm's face is from the bone
CVar<float> cv_palmFromWrist{"hand.palm_from_wrist", 0.06f, "How far along the hand the palm's middle is from the wrist"};
CVar<float> cv_palmUnderBone{"hand.palm_under_bone", 0.022f, "How far the palm's face is from the hand's bone"};
// The support hand on a long gun: how far its fingers run forward and across, the palm's roll, how far it closes, and where it presses
CVar<float> cv_supportForward{"hand.support_forward", 0.5f, "Support hand on a long gun: fingers forward"};
CVar<float> cv_supportAcross{"hand.support_across", 1.0f, "Support hand on a long gun: fingers across"};
CVar<float> cv_supportRoll{"hand.support_roll", -0.3f, "Support hand on a long gun: palm rolled to the right (+) or left (-)"};
CVar<float> cv_supportDown{"hand.support_down", 0.0f, "Support hand on a long gun: pressed this far below the underside"};
CVar<float> cv_supportRight{"hand.support_right", -0.025f, "Support hand on a long gun: pressed this far right of the middle"};
// On a pistol
CVar<float> cv_cupForward{"hand.cup_forward", 0.9f, "Support hand on a pistol: fingers forward"};
CVar<float> cv_cupDown{"hand.cup_down", -0.3f, "Support hand on a pistol: fingers down"};
CVar<float> cv_cupAcross{"hand.cup_across", 0.7f, "Support hand on a pistol: fingers in across the front"};
CVar<float> cv_cupOut{"hand.cup_out", 0.002f, "Support hand on a pistol: this far off the grip's side, over the firing hand's fingers"};
CVar<float> cv_cupAhead{"hand.cup_ahead", 0.024f, "Support hand on a pistol: this far ahead of the grip's middle"};
CVar<float> cv_cupLow{"hand.cup_low", 0.02f, "Support hand on a pistol: this far below the firing hand"};
// The firing hand, on every weapon
CVar<float> cv_gripIn{"hand.grip_in", 0.1f, "Firing hand: fingers turned in round the grip"};
CVar<float> cv_gripDown{"hand.grip_down", 0.25f, "Firing hand: fingers down"};
CVar<float> cv_gripOut{"hand.grip_out", -0.007f, "Firing hand: this far off the grip's side"};
CVar<float> cv_gripBack{"hand.grip_back", 0.014f, "Firing hand: this far behind the grip's middle"};
CVar<float> cv_gripLow{"hand.grip_low", -0.012f, "Firing hand: this far below the grip's point"};
// On a pistol, from behind it: the web of the thumb high under the slide
CVar<float> cv_pistolIn{"hand.pistol_in", -0.35f, "Firing hand on a pistol: fingers turned in round the grip, or out from it (-)"};
CVar<float> cv_pistolDown{"hand.pistol_down", 0.35f, "Firing hand on a pistol: fingers down"};
CVar<float> cv_pistolBack{"hand.pistol_back", 0.03f, "Firing hand on a pistol: this far behind the grip's middle"};
CVar<float> cv_pistolLow{"hand.pistol_low", -0.002f, "Firing hand on a pistol: this far below the grip's point"};
CVar<float> cv_cupClose{"hand.cup_close", 0.85f, "How far the support hand closes on a pistol"};
CVar<float> cv_fingerFitWide{"hand.finger_fit_wide", 0.0f, "How thick a thing the fingers close fully round, metres"};
CVar<float> cv_fingerFitRate{"hand.finger_fit_rate", 9.0f, "How much less they close for each metre thicker"};
CVar<float> cv_triggerIndex{"hand.trigger_index", 0.3f, "How far the trigger finger curls resting on the trigger"};
CVar<float> cv_triggerPull{"hand.trigger_pull", 0.12f, "How much further it curls firing"};
CVar<float> cv_triggerThumb{"hand.trigger_thumb", 0.3f, "How far the firing hand's thumb wraps"};
CVar<float> cv_supportThumb{"hand.support_thumb", 0.35f, "How far the support hand's thumb closes along a handguard"};
CVar<float> cv_awayClose{"hand.away_close", 0.62f, "How far the firing hand closes on a bolt or a round, off the grip"};
CVar<float> cv_pinchClose{"hand.pinch_close", 0.5f, "How far the support hand closes on a round or a magazine"};
CVar<float> cv_pinchThumb{"hand.pinch_thumb", 0.6f, "And its thumb"};
CVar<float> cv_awayThumb{"hand.away_thumb", 0.6f, "And its thumb"};
// Things that are not weapons
CVar<float> cv_edgeIn{"hand.edge_in", 0.03f, "Holding a flat thing by its edge: how far in from the edge the palm is"};
CVar<float> cv_edgeGap{"hand.edge_gap", 0.006f, "Holding a flat thing by its edge: how far behind it the palm is"};
CVar<float> cv_edgeUp{"hand.edge_up", 0.75f, "Holding a flat thing by its edge: fingers up it"};
CVar<float> cv_edgeAcross{"hand.edge_across", 0.65f, "Holding a flat thing by its edge: fingers across its back"};
CVar<float> cv_edgeClose{"hand.edge_close", 0.05f, "Holding a flat thing by its edge: how far the fingers close"};
CVar<float> cv_edgeThumb{"hand.edge_thumb", 0.5f, "Holding a flat thing by its edge: how far the thumb closes over the front"};
// The left hand working a held thing
CVar<float> cv_fistRound{"hand.fist_round", 0.02f, "The left hand closed on a held thing: its palm this far from the point"};
CVar<float> cv_portRight{"hand.port_right", -0.12f, "The right wrist as its port is held up, right of the eye"};
CVar<float> cv_portUp{"hand.port_up", -0.12f, "The right wrist as its port is held up, over the eye"};
CVar<float> cv_portAhead{"hand.port_ahead", 0.42f, "The right wrist as its port is held up, in front of the eye"};
CVar<float> cv_pinchReach{"hand.pinch_reach", 0.075f, "The left hand's finger and thumb on a held thing: the point this far past its palm"};
CVar<float> cv_pinchUnder{"hand.pinch_under", 0.03f, "And this far under it"};
CVar<float> cv_pointReach{"hand.point_reach", 0.14f, "The left hand's one finger on a held thing: the point this far past its palm"};
CVar<float> cv_pointUnder{"hand.point_under", 0.056f, "And this far under it"};
CVar<float> cv_workClose{"hand.work_close", 0.42f, "And how far its fingers close"};
CVar<float> cv_sideIn{"hand.side_in", 0.15f, "Holding a box by its side: fingers in round the front"};
CVar<float> cv_sideUp{"hand.side_up", 0.1f, "Holding a box by its side: fingers up"};
CVar<float> cv_sideUnder{"hand.side_under", 0.35f, "Holding a box by its side: palm turned up under it"};
CVar<float> cv_sideClose{"hand.side_close", 0.3f, "Holding a box by its side: how far the fingers close"};
CVar<float> cv_cupThumb{"hand.cup_thumb", 0.2f, "How far the support hand's thumb closes on a pistol"};

// How far a flat thing is small enough to close the fingers round its other edge
float NarrowEdge(const glm::vec3& size)
{
    return 1.0f - glm::smoothstep(0.1f, 0.12f, size.x);
}

// A foot's frame at the ankle
glm::mat4 FootFrame(const glm::vec3& at, const glm::vec3& toes, const glm::vec3& up)
{
    const glm::vec3 back = -glm::normalize(toes + glm::vec3(1e-6f));
    glm::vec3 top = up - back * glm::dot(up, back);
    if (glm::length(top) < 1e-4f)
    {
        top = glm::vec3(0.0f, 1.0f, 0.0f) - back * back.y;
        if (glm::length(top) < 1e-4f)
        {
            top = glm::vec3(0.0f, 0.0f, 1.0f) - back * back.z;
        }
    }
    top = glm::normalize(top);
    glm::mat4 frame(glm::vec4(glm::cross(top, back), 0.0f), glm::vec4(top, 0.0f), glm::vec4(back, 0.0f), glm::vec4(at, 1.0f));
    return frame;
}

constexpr float kSupportReturnSeconds = 0.22f;
// From one weapon clip into the next
constexpr float kSeamSeconds = 0.2f;
// An arm all the way up from hanging, or down
constexpr float kArmSeamSeconds = 0.3f;
// Down out of sight, with no weight
constexpr float kArmDipSeconds = 0.11f;
// The wrist keeps turning a little after the hand is back
constexpr float kSupportTurnSeconds = 0.5f;
// How far the support shoulder comes forward so the hand can stay where it holds the weapon
constexpr float kShoulderReach = 0.12f;
// And the other, which has the handguard to hold whichever way the weapon points
constexpr float kSupportReach = 0.24f;
// Longer for the one that goes back to the floor
constexpr float kCrawlReturnSeconds = 0.34f;

// Neutral grey work kit
const Material kSuitMaterial = Material::Diffuse({0.215f, 0.230f, 0.265f}, 0.88f);
const Material kGearMaterial = Material::Diffuse({0.170f, 0.180f, 0.210f}, 0.84f);
const Material kGloveMaterial = Material::Diffuse({0.115f, 0.120f, 0.140f}, 0.72f);
const Material kHelmetMaterial = Material::Diffuse({0.190f, 0.200f, 0.230f}, 0.62f);

} // namespace

void PlayerBody::BuildSkeleton(const PlayerConfig& playerConfig)
{
    const float h = playerConfig.standHeight;
    m_rig = HumanoidRig{};
    m_rig.height = h;
    m_rig.upperLegLength = Ratio::kUpperLeg * h;
    m_rig.lowerLegLength = Ratio::kLowerLeg * h;
    m_rig.upperArmLength = Ratio::kUpperArm * h;
    m_rig.lowerArmLength = Ratio::kLowerArm * h;
    m_rig.ankleHeight = Ratio::kAnkle * h;

    m_skeleton = Skeleton{};

    // Torso chain
    m_rig.pelvis = m_skeleton.AddBone("pelvis", kInvalidBone, LocalOffset(0.0f, 0.0f, 0.0f));
    m_rig.spine = m_skeleton.AddBone("spine", m_rig.pelvis, LocalOffset(0.0f, Ratio::kSpine * h, 0.0f));
    m_rig.chest = m_skeleton.AddBone("chest", m_rig.spine, LocalOffset(0.0f, Ratio::kChest * h, 0.0f));
    m_rig.neck = m_skeleton.AddBone("neck", m_rig.chest, LocalOffset(0.0f, Ratio::kNeck * h, 0.0f));
    m_rig.head = m_skeleton.AddBone("head", m_rig.neck, LocalOffset(0.0f, Ratio::kHead * h, 0.0f));

    const char* sideName[2] = {"left", "right"};
    const float sideSign[2] = {-1.0f, 1.0f};

    for (int side = 0; side < 2; ++side)
    {
        const std::string suffix = std::string("_") + sideName[side];
        const float sign = sideSign[side];

        m_rig.shoulder[side] = m_skeleton.AddBone(
            "shoulder" + suffix, m_rig.chest,
            LocalOffset(sign * Ratio::kShoulderHalfWidth * h, Ratio::kShoulderRise * h, 0.0f));
        m_shoulderRest[static_cast<size_t>(side)] = {sign * Ratio::kShoulderHalfWidth * h,
                                                     Ratio::kShoulderRise * h, 0.0f};
        m_rig.upperArm[side] = m_skeleton.AddBone("upper_arm" + suffix, m_rig.shoulder[side],
                                                  LocalOffset(0.0f, 0.0f, 0.0f));
        m_rig.lowerArm[side] = m_skeleton.AddBone("lower_arm" + suffix, m_rig.upperArm[side],
                                                  LocalOffset(0.0f, -m_rig.upperArmLength, 0.0f));
        Transform handRest = LocalOffset(0.0f, -m_rig.lowerArmLength, 0.0f);
        handRest.rotation = glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
        m_rig.hand[side] = m_skeleton.AddBone("hand" + suffix, m_rig.lowerArm[side], handRest);
    }

    for (int side = 0; side < 2; ++side)
    {
        const std::string suffix = std::string("_") + sideName[side];
        const float sign = sideSign[side];

        m_rig.upperLeg[side] = m_skeleton.AddBone("upper_leg" + suffix, m_rig.pelvis,
                                                  LocalOffset(sign * Ratio::kHipHalfWidth * h, 0.0f, 0.0f));
        m_rig.lowerLeg[side] = m_skeleton.AddBone("lower_leg" + suffix, m_rig.upperLeg[side],
                                                  LocalOffset(0.0f, -m_rig.upperLegLength, 0.0f));
        m_rig.foot[side] = m_skeleton.AddBone("foot" + suffix, m_rig.lowerLeg[side],
                                              LocalOffset(0.0f, -m_rig.lowerLegLength, 0.0f));
    }

    if (!m_skeleton.ValidateOrdering())
    {
        PRED_LOG_ERROR(Animation, "Humanoid skeleton is not in parent-before-child order");
    }
    m_pose.ResetToBind(m_skeleton);

    // How far each joint has to keep off the floor once the body is a ragdoll
    const auto radius = [](float wide, float deep) { return (wide + deep) * 0.25f; };
    m_boneRadius.assign(static_cast<size_t>(m_skeleton.BoneCount()), Ratio::kNeckWide * 0.5f * h);
    const auto setRadius = [&](BoneIndex bone, float value)
    {
        if (bone != kInvalidBone && static_cast<size_t>(bone) < m_boneRadius.size())
        {
            m_boneRadius[static_cast<size_t>(bone)] = value;
        }
    };
    setRadius(m_rig.pelvis, radius(Ratio::kHipsWide, Ratio::kHipsDeep) * h);
    setRadius(m_rig.spine, radius(Ratio::kAbdomenWide, Ratio::kAbdomenDeep) * h);
    setRadius(m_rig.chest, radius(Ratio::kChestWide, Ratio::kChestDeep) * h);
    setRadius(m_rig.neck, radius(Ratio::kNeckWide, Ratio::kNeckDeep) * h);
    setRadius(m_rig.head, radius(Ratio::kHeadWide, Ratio::kHeadDeep) * h);
    for (int side = 0; side < 2; ++side)
    {
        setRadius(m_rig.shoulder[side], radius(Ratio::kUpperArmWide, Ratio::kUpperArmDeep) * h);
        setRadius(m_rig.upperArm[side], radius(Ratio::kUpperArmWide, Ratio::kUpperArmDeep) * h);
        setRadius(m_rig.lowerArm[side], radius(Ratio::kLowerArmWide, Ratio::kLowerArmDeep) * h);
        setRadius(m_rig.hand[side], radius(Ratio::kHandWide, Ratio::kHandDeep) * h);
        setRadius(m_rig.upperLeg[side], radius(Ratio::kThighWide, Ratio::kThighDeep) * h);
        setRadius(m_rig.lowerLeg[side], radius(Ratio::kShinWide, Ratio::kShinDeep) * h);
        // A boot rests on its sole
        setRadius(m_rig.foot[side], m_rig.ankleHeight);
    }
    m_ragdoll.SetJointRadii(m_boneRadius);
    m_boneFront.assign(static_cast<size_t>(m_skeleton.BoneCount()), glm::vec3(0.0f, 0.0f, -1.0f));
}

void PlayerBody::BuildParts(Scene& scene, MeshLibrary& meshes)
{
    const float h = m_rig.height;
    m_parts.clear();
    m_pose.ComputeGlobals(m_skeleton, glm::mat4(1.0f));
    // The crew suit, modelled
    if (const SuitAsset* suit = SharedSuitAsset(); suit != nullptr && m_textures != nullptr)
    {
        BuildSuit(scene, meshes, *suit);
        return;
    }

    struct PartSpec
    {
        const char* name;
        BoneIndex from;
        BoneIndex to;      // kInvalidBone for a fixed piece of equipment
        glm::vec3 size;
        glm::vec3 offset;  // equipment only, in the part's own frame
        PartFrame frame;
        const Material* material;
        bool hiddenInFirstPerson;
    };

    std::vector<PartSpec> specs;

    auto limb = [&](const char* name, BoneIndex from, BoneIndex to, float width, float depth,
                    const Material& material, bool hidden = false)
    {
        specs.push_back({name, from, to, {width, 0.0f, depth}, glm::vec3(0.0f), PartFrame::BodyYaw,
                         &material, hidden});
    };
    auto gear = [&](const char* name, BoneIndex bone, const glm::vec3& size, const glm::vec3& offset,
                    const Material& material, PartFrame frame = PartFrame::BodyYaw, bool hidden = false)
    {
        specs.push_back({name, bone, kInvalidBone, size, offset, frame, &material, hidden});
    };

    // A deliberately plain figure
    limb("hips", m_rig.pelvis, m_rig.spine, Ratio::kHipsWide * h, Ratio::kHipsDeep * h, kSuitMaterial);
    limb("abdomen", m_rig.spine, m_rig.chest, Ratio::kAbdomenWide * h, Ratio::kAbdomenDeep * h,
         kSuitMaterial);
    // The shoulder yoke
    limb("chest", m_rig.chest, m_rig.neck, Ratio::kChestWide * h, Ratio::kChestDeep * h, kGearMaterial);
    // Hidden in first person
    limb("neck", m_rig.neck, m_rig.head, Ratio::kNeckWide * h, Ratio::kNeckDeep * h, kSuitMaterial, true);

    gear("head", m_rig.head, {Ratio::kHeadWide * h, Ratio::kHeadTall * h, Ratio::kHeadDeep * h},
         {0.0f, 0.063f * h, 0.004f * h + m_config.skullBehindEye},
         kHelmetMaterial, PartFrame::BoneFrame, true);

    for (int side = 0; side < 2; ++side)
    {
        const char* upper = side == kLeft ? "upper_arm_left" : "upper_arm_right";
        const char* fore = side == kLeft ? "forearm_left" : "forearm_right";
        const char* glove = side == kLeft ? "hand_left" : "hand_right";

        // Hung off the upper arm bone
        limb(upper, m_rig.upperArm[side], m_rig.lowerArm[side], Ratio::kUpperArmWide * h,
             Ratio::kUpperArmDeep * h, kSuitMaterial);
        limb(fore, m_rig.lowerArm[side], m_rig.hand[side], Ratio::kLowerArmWide * h,
             Ratio::kLowerArmDeep * h, kSuitMaterial);
        gear(glove, m_rig.hand[side], {Ratio::kHandWide * h, Ratio::kHandTall * h, Ratio::kHandDeep * h},
             {0.0f, Ratio::kHandTall * 0.34f * h, 0.0f}, kGloveMaterial, PartFrame::BoneFrame);
    }

    for (int side = 0; side < 2; ++side)
    {
        const char* thigh = side == kLeft ? "thigh_left" : "thigh_right";
        const char* shin = side == kLeft ? "shin_left" : "shin_right";
        const char* boot = side == kLeft ? "boot_left" : "boot_right";

        limb(thigh, m_rig.upperLeg[side], m_rig.lowerLeg[side], Ratio::kThighWide * h,
             Ratio::kThighDeep * h, kSuitMaterial);
        limb(shin, m_rig.lowerLeg[side], m_rig.foot[side], Ratio::kShinWide * h,
             Ratio::kShinDeep * h, kSuitMaterial);
        const float bootHeight = m_rig.ankleHeight * 1.35f;
        gear(boot, m_rig.foot[side], {Ratio::kBootWide * h, bootHeight, Ratio::kBootDeep * h},
             {0.0f, bootHeight * 0.5f - m_rig.ankleHeight, -0.026f * h}, kGloveMaterial);
    }

    for (const PartSpec& spec : specs)
    {
        Part part;
        part.from = spec.from;
        part.to = spec.to;
        part.size = spec.size;
        part.offset = spec.offset;
        part.frame = spec.frame;
        part.hiddenInFirstPerson = spec.hiddenInFirstPerson;

        glm::vec3 boxSize = spec.size;
        if (spec.to != kInvalidBone)
        {
            const float length =
                std::max(glm::length(m_pose.GlobalPosition(spec.to) - m_pose.GlobalPosition(spec.from)),
                         0.02f);
            part.bindLength = length;
            boxSize = {spec.size.x, length, spec.size.z};
        }

        // A mesh per part, sized to that part
        part.mesh = meshes.Upload(Primitives::Box(boxSize), std::string("player_") + spec.name);
        // Not rained or snowed on
        Material material = *spec.material;
        material.weathering = 0.0f;
        part.entity = scene.CreateMeshEntity(std::string("player_") + spec.name, Transform{}, part.mesh,
                                             material);
        m_parts.push_back(part);
    }
}

void PlayerBody::Build(Scene& scene, MeshLibrary& meshes, const PlayerConfig& playerConfig)
{
    BuildSkeleton(playerConfig);
    BuildParts(scene, meshes);
    for (FootState& foot : m_feet)
    {
        foot = FootState{};
    }
    m_built = true;
    PRED_LOG_INFO(Animation, "Player body built: {} bones, {} drawn parts", m_skeleton.BoneCount(),
                  m_parts.size());
}

void PlayerBody::SetSuitBind(float armDegrees, float legDegrees)
{
    // The pose it was modelled in
    Pose bind = m_pose;
    bind.ResetToBind(m_skeleton);
    const float sideSign[2] = {-1.0f, 1.0f};
    for (int side = 0; side < 2; ++side)
    {
        Transform& arm = bind.Local(m_rig.upperArm[side]);
        arm.rotation = glm::angleAxis(sideSign[side] * glm::radians(armDegrees), glm::vec3(0.0f, 0.0f, 1.0f)) * arm.rotation;
        Transform& leg = bind.Local(m_rig.upperLeg[side]);
        leg.rotation = glm::angleAxis(sideSign[side] * glm::radians(legDegrees), glm::vec3(0.0f, 0.0f, 1.0f)) * leg.rotation;
    }
    bind.ComputeGlobals(m_skeleton, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, Ratio::kPelvisHeight * m_rig.height, 0.0f)));
    m_suitBind.resize(static_cast<size_t>(m_skeleton.BoneCount()));
    m_suitInverseBind.resize(m_suitBind.size());
    for (int b = 0; b < m_skeleton.BoneCount(); ++b)
    {
        m_suitBind[static_cast<size_t>(b)] = bind.Global(static_cast<BoneIndex>(b));
        m_suitInverseBind[static_cast<size_t>(b)] = glm::inverse(m_suitBind[static_cast<size_t>(b)]);
    }
}

void PlayerBody::BuildForSimulation(const PlayerConfig& playerConfig)
{
    BuildSkeleton(playerConfig);
    SetSuitBind(SuitAsset{}.armDegrees, SuitAsset{}.legDegrees);
    m_parts.clear();
    for (FootState& foot : m_feet)
    {
        foot = FootState{};
    }
    m_built = true;
}

void PlayerBody::Destroy(Scene& scene)
{
    m_ragdoll.Stop();
    // The hands go with the body
    DestroyWeapon(scene);
    ClearHeldItem(scene);
    for (const Part& part : m_parts)
    {
        scene.Destroy(part.entity);
    }
    m_parts.clear();
    DestroySuit(scene);
    m_built = false;
}

void PlayerBody::DestroySuit(Scene& scene)
{
    const bool last = !m_suit.empty() && m_textures != nullptr && ShedSuitLook(m_suitLook, *m_textures);
    for (const SuitPiece& piece : m_suit)
    {
        scene.Destroy(piece.entity);
        // A skinned piece's mesh is this body's own
        if ((last || piece.bone == kInvalidBone) && m_meshes != nullptr)
        {
            m_meshes->Release(piece.mesh);
        }
    }
    m_suit.clear();
    for (const Entity part : m_armPort)
    {
        scene.Destroy(part);
    }
    m_armPort.clear();
}

glm::mat4 PlayerBody::ArmPort() const
{
    constexpr float kAlong = 0.45f; // of the way down the forearm
    constexpr float kOut = 0.057f;  // the sleeve's own thickness
    const glm::vec3 elbow = m_pose.GlobalPosition(m_rig.lowerArm[kRight]);
    const glm::vec3 wrist = m_pose.GlobalPosition(m_rig.hand[kRight]);
    const glm::vec3 along = glm::normalize(wrist - elbow + glm::vec3(1e-6f));
    glm::vec3 out = glm::vec3(m_pose.Global(m_rig.hand[kRight])[0]);
    out -= along * glm::dot(out, along);
    out = glm::length(out) > 1e-4f ? glm::normalize(out) : glm::vec3(0.0f, 1.0f, 0.0f);
    return glm::mat4(glm::vec4(glm::cross(out, along), 0.0f), glm::vec4(out, 0.0f), glm::vec4(along, 0.0f), glm::vec4(glm::mix(elbow, wrist, kAlong) + out * kOut, 1.0f));
}

void PlayerBody::SetSuitLook(Scene& scene, const SuitLook& look)
{
    if (look.Key() == m_suitLook.Key())
    {
        return;
    }
    const SuitAsset* suit = SharedSuitAsset();
    if (m_suit.empty() || m_meshes == nullptr || suit == nullptr)
    {
        m_suitLook = look;
        return;
    }
    DestroySuit(scene);
    m_suitLook = look;
    BuildSuit(scene, *m_meshes, *suit);
    const bool lit = m_lampLit;
    m_lampLit = false;
    SetLampLit(scene, lit);
    PushSuit(scene);
}

void PlayerBody::SetVisible(Scene& scene, bool visible)
{
    m_shown = visible;
    const bool drawn = visible && m_config.visible;
    for (const Part& part : m_parts)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part.entity))
        {
            // Hidden from the camera
            renderer->visible = drawn;
            renderer->hiddenFromCamera = (part.hiddenInFirstPerson && m_config.hideHead || m_config.scoped) && !m_ragdoll.Active();
            // A body casts a sun shadow and not a sky one
            renderer->blocksSky = false;
        }
    }
    for (const SuitPiece& piece : m_suit)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(piece.entity))
        {
            renderer->visible = drawn && SuitPieceShown(piece);
            renderer->hiddenFromCamera = (piece.hiddenInFirstPerson && m_config.hideHead || m_config.scoped) && !m_ragdoll.Active();
            renderer->blocksSky = false;
        }
    }
}

void PlayerBody::SetSoiled(Scene& scene, const glm::vec4& soil, float from, float over)
{
    const auto lay = [&](Entity entity)
    {
        MeshRenderer* renderer = scene.GetMeshRenderer(entity);
        if (renderer != nullptr && renderer->material.glass <= 0.0f && renderer->material.roughness > 0.3f)
        {
            renderer->material.soil = soil;
            renderer->material.soilFrom = from;
            renderer->material.soilOver = over;
        }
    };
    for (const Part& part : m_parts)
    {
        lay(part.entity);
    }
    for (const SuitPiece& piece : m_suit)
    {
        lay(piece.entity);
    }
}

void PlayerBody::SetDrenched(Scene& scene, float drenched, float up)
{
    const auto lay = [&](Entity entity)
    {
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity); renderer != nullptr && renderer->material.glass <= 0.0f)
        {
            renderer->material.drenched = drenched;
            renderer->material.drenchedUp = up;
        }
    };
    for (const Part& part : m_parts)
    {
        lay(part.entity);
    }
    for (const SuitPiece& piece : m_suit)
    {
        lay(piece.entity);
    }
}

void PlayerBody::SetSettled(Scene& scene, float settled)
{
    const auto lay = [&](Entity entity)
    {
        MeshRenderer* renderer = scene.GetMeshRenderer(entity);
        if (renderer != nullptr && renderer->material.glass <= 0.0f && renderer->material.roughness > 0.3f)
        {
            renderer->material.weathering = settled;
        }
    };
    for (const Part& part : m_parts)
    {
        lay(part.entity);
    }
    for (const SuitPiece& piece : m_suit)
    {
        lay(piece.entity);
    }
}

void PlayerBody::UpdatePosture(const PlayerState& state, const PlayerView& view,
                               const PlayerConfig& playerConfig, float dt)
{
    const glm::vec3 flat{state.velocity.x, 0.0f, state.velocity.z};
    const float planarSpeed = glm::length(flat);
    const bool moving = planarSpeed > 0.35f && state.grounded;

    const bool prone = m_flatness > 0.5f;
    if (prone)
    {
        // The heading only changes when you crawl
        const float signedTwist = WrapAngle(view.yaw - m_bodyYaw);
        const float twist = std::abs(signedTwist);

        // How far over you are follows how far round you are looking
        if (twist > glm::radians(m_config.pronePivotDegrees))
        {
            if (!m_pronePivoting)
            {
                m_pronePivoting = true;
                m_pronePivotSign = signedTwist > 0.0f ? 1.0f : -1.0f;
            }
            const float excess = twist - glm::radians(m_config.pronePivotDegrees);
            m_bodyYaw = WrapAngle(m_bodyYaw + m_pronePivotSign *
                                                  std::min(excess, m_config.pronePivotSpeed * dt));
        }
        else
        {
            m_pronePivoting = false;
        }

        if (moving)
        {
            // Crawling, the body lies straight out behind the eye
            m_bodyYaw = WrapAngle(m_bodyYaw + WrapAngle(view.yaw - m_bodyYaw) * (1.0f - std::exp(-m_config.proneTurnSpeed * dt)));
        }
    }
    else
    {
        m_pronePivoting = false;
    }

    float hipTarget = m_bodyYaw;
    float turnSpeed = m_config.hipTurnSpeedIdle;
    if (prone)
    {
        // Already settled above
        turnSpeed = 0.0f;
    }
    else if (moving)
    {
        // atan2 inverted to match the engine's convention that yaw 0 faces -Z
        float moveYaw = std::atan2(flat.x, -flat.z);

        // Hips align to the *line* of travel
        float offset = WrapAngle(moveYaw - view.yaw);
        if (std::abs(offset) > glm::radians(135.0f))
        {
            moveYaw = WrapAngle(moveYaw + glm::pi<float>());
            offset = WrapAngle(moveYaw - view.yaw);
        }

        const float maxOffset = glm::radians(m_config.maxTorsoTwistDegrees * 0.9f);
        hipTarget = view.yaw + std::clamp(offset, -maxOffset, maxOffset);
        turnSpeed = m_config.hipTurnSpeedMoving;
        m_turningRound = false;
        m_twistedFor = 0.0f;
    }
    else
    {
        // Turned far enough, or stood twisted long enough, they go all the way round
        const float twist = std::abs(WrapAngle(view.yaw - m_bodyYaw));
        m_twistedFor = twist > glm::radians(18.0f) ? m_twistedFor + dt : 0.0f;
        m_turningRound = twist > glm::radians(m_config.maxTorsoTwistDegrees) || m_twistedFor > m_config.squareAfter ||
                         (m_turningRound && twist > glm::radians(3.0f));
        if (m_turningRound)
        {
            hipTarget = view.yaw;
        }
    }
    // On a ladder, square to it, whichever way the head turns
    if (state.climbing && glm::length(state.ladderOut) > 0.5f)
    {
        hipTarget = std::atan2(-state.ladderOut.x, state.ladderOut.z);
        turnSpeed = 14.0f;
    }
    m_bodyYaw = m_bodyYaw + WrapAngle(hipTarget - m_bodyYaw) * (1.0f - std::exp(-turnSpeed * dt));
    m_bodyYaw = WrapAngle(m_bodyYaw);

    // Whatever the hips did not cover, the spine makes up
    const float twistLimit = glm::radians(m_config.maxTorsoTwistDegrees) *
                             glm::mix(1.4f, 0.55f, m_flatness);
    const float torsoTwist = std::clamp(WrapAngle(view.yaw - m_bodyYaw), -twistLimit, twistLimit);

    // Blend the whole posture towards the target stance
    const Config::StancePose& target = state.stance == PlayerStance::Crouching ? m_config.crouch
                                       : state.stance == PlayerStance::Prone   ? m_config.prone
                                                                               : m_config.stand;
    const float blend = m_config.stanceBlendSpeed;
    m_pose_blend.pelvisPitchDeg =
        SmoothTowards(m_pose_blend.pelvisPitchDeg, target.pelvisPitchDeg, blend, dt);
    m_pose_blend.spineLeanDeg = SmoothTowards(m_pose_blend.spineLeanDeg, target.spineLeanDeg, blend, dt);
    m_pose_blend.footBackRatio = SmoothTowards(m_pose_blend.footBackRatio, target.footBackRatio, blend, dt);
    m_pose_blend.footSpread = SmoothTowards(m_pose_blend.footSpread, target.footSpread, blend, dt);
    m_pose_blend.armForwardDeg = SmoothTowards(m_pose_blend.armForwardDeg, target.armForwardDeg, blend, dt);

    // No more upright than leaves the hips over the floor
    m_offFloor = (m_offFloor || state.stance == PlayerStance::Prone) && !state.swimming && !state.climbing && !state.mantling &&
                 (state.stance == PlayerStance::Prone || view.eyeHeight < playerConfig.crouchEyeHeight - 0.02f);
    if (m_offFloor)
    {
        const float up = std::clamp((view.eyeHeight - playerConfig.proneEyeHeight) / std::max(playerConfig.crouchEyeHeight - playerConfig.proneEyeHeight, 0.1f), 0.0f, 1.0f);
        const float hips = glm::mix(0.16f, 0.45f, up);
        const float over = glm::degrees(std::acos(std::clamp((view.eyeHeight - hips) / (m_rig.height * 0.445f), 0.0f, 1.0f)));
        m_pose_blend.pelvisPitchDeg = std::max(m_pose_blend.pelvisPitchDeg, std::min(over, m_config.prone.pelvisPitchDeg));
        const float lying = m_pose_blend.pelvisPitchDeg / 90.0f;
        m_pose_blend.footBackRatio = std::max(m_pose_blend.footBackRatio, m_config.prone.footBackRatio * glm::smoothstep(0.15f, 1.0f, lying));
        m_pose_blend.spineLeanDeg = std::min(m_pose_blend.spineLeanDeg, m_config.crouch.spineLeanDeg * (1.0f - lying));
    }

    const float pelvisPitch = glm::radians(m_pose_blend.pelvisPitchDeg);
    const float spineLean = glm::radians(m_pose_blend.spineLeanDeg);
    m_flatness = std::clamp(m_pose_blend.pelvisPitchDeg / 90.0f, 0.0f, 1.0f);
    // How far through the crouch
    m_crouchness = m_config.crouch.spineLeanDeg > 0.01f
                       ? std::clamp(m_pose_blend.spineLeanDeg / m_config.crouch.spineLeanDeg, 0.0f, 1.0f)
                       : 0.0f;

    // Provisional placement only
    m_rootPosition = view.renderPosition + glm::vec3(0.0f, m_rig.height * 0.53f, 0.0f);

    // Measured against the speed this stance normally travels at
    const float speed = state.HorizontalSpeed();
    const float referenceSpeed = std::max(playerConfig.SpeedForStance(state.stance, false, false), 0.1f);
    m_gaitWeight =
        SmoothTowards(m_gaitWeight,
                      state.grounded ? std::clamp(speed / referenceSpeed, 0.0f, 1.6f) : 0.0f,
                      m_config.responsiveness, dt);

    // Airborne
    m_airborne = SmoothTowards(m_airborne, state.grounded ? 0.0f : 1.0f, m_config.airBlendSpeed, dt);
    m_airRise = SmoothTowards(m_airRise, std::clamp(state.velocity.y / m_config.airRiseReference, -1.0f, 1.0f),
                              m_config.airBlendSpeed, dt);

    // Running tips the torso forward
    const float targetLean =
        std::clamp(speed * m_config.leanPerSpeed, 0.0f, m_config.maxLean) * (state.grounded ? 1.0f : 0.3f) -
        m_config.airLeanDegrees * m_airborne * m_airRise;
    m_lean = SmoothTowards(m_lean, targetLean, m_config.responsiveness * 0.5f, dt);

    {
        const float healthFraction = std::clamp(state.health / 100.0f, 0.0f, 1.0f);
        const float threshold = std::max(playerConfig.injuryThreshold, 0.01f);
        const float hurt = healthFraction < threshold ? (1.0f - healthFraction / threshold) : 0.0f;
        m_injurySway = SmoothTowards(m_injurySway, hurt * (playerConfig.injuredSwayScale - 1.0f),
                                     2.5f, dt);
    }

    m_stridePhase = state.stridePhase;

    {
        const glm::vec3 facing{std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw)};
        const glm::vec3 side{std::cos(m_bodyYaw), 0.0f, std::sin(m_bodyYaw)};
        const float along = glm::dot(flat, facing);
        const float across = glm::dot(flat, side);
        const bool backing = along < -0.25f * planarSpeed;
        m_crawlDistance += (backing ? -planarSpeed : planarSpeed) * dt;
        if (planarSpeed > 0.05f)
        {
            const glm::vec2 way = glm::vec2(across, along) / planarSpeed * (backing ? -1.0f : 1.0f);
            m_crawlWay = glm::mix(m_crawlWay, way, 1.0f - std::exp(-8.0f * dt));
            m_crawlWay = glm::length(m_crawlWay) > 1e-3f ? glm::normalize(m_crawlWay) : glm::vec2(0.0f, 1.0f);
        }
    }

    // The clock the breathing runs on
    m_swayClock += dt;

    m_pose.ResetToBind(m_skeleton);

    const float phase = m_stridePhase * glm::two_pi<float>();
    const float sway = std::sin(phase) * m_config.hipSwayAmount * m_gaitWeight;
    const float bob = -std::abs(std::cos(phase)) * m_config.hipBobAmount * m_gaitWeight;

    const float crawlPhase =
        m_crawlDistance / std::max(m_config.crawlCycleLength, 0.05f) * glm::two_pi<float>();
    // Bent round the knee that is drawn up, the other shoulder reaching past
    const float crawling = m_gaitWeight * m_flatness;
    const float crawlSide = std::sin(crawlPhase) * crawling;
    const float crawlBend = -crawlSide * glm::radians(m_config.crawlBendDegrees);
    // The hip over that knee up off the floor, and the shoulder of the arm that reaches
    const float crawlHipTwist = -crawlSide * glm::radians(m_config.crawlHipTwistDegrees);
    const float crawlChestTwist = crawlSide * glm::radians(m_config.crawlShoulderRollDegrees) - crawlHipTwist;
    // Carried on in pulls, a little up over each
    const float crawlSurge = std::sin(crawlPhase * 2.0f - 0.6f) * 0.016f * crawling;
    const float crawlHeave = (0.5f - 0.5f * std::cos(crawlPhase * 2.0f)) * 0.014f * crawling;

    // A prone body holding still breathes
    const float proneStill = m_flatness * (1.0f - glm::clamp(m_gaitWeight, 0.0f, 1.0f));
    const float proneBreath = std::sin(m_swayClock * m_config.proneBreatheRate) *
                              glm::radians(m_config.proneBreatheDegrees) * proneStill;

    Transform& pelvis = m_pose.Local(m_rig.pelvis);
    pelvis.position = glm::vec3(glm::mix(sway, -crawlSide * 0.018f, m_flatness), bob * (1.0f - m_flatness) + crawlHeave, -crawlSurge);
    // Pelvis pitch lays the body down for prone

    pelvis.rotation = glm::angleAxis(-pelvisPitch, glm::vec3(1.0f, 0.0f, 0.0f)) *
                      glm::angleAxis(crawlHipTwist, glm::vec3(0.0f, 1.0f, 0.0f)) *
                      glm::angleAxis(glm::radians(sway * 60.0f), glm::vec3(0.0f, 0.0f, 1.0f));

    float climbFold = 0.0f;
    if (state.mantling || m_mantleFade > 0.001f)
    {
        const float duration = std::max(state.mantleDuration, 0.05f);
        const float t = std::clamp(state.mantleTime / duration, 0.0f, 1.0f);
        climbFold = glm::radians(m_config.mantleFoldDegrees) *
                    std::sin(std::pow(t, 1.2f) * glm::pi<float>()) * std::max(m_mantleFade, state.mantling ? 1.0f : 0.0f);
    }

    const float runLean = glm::radians(m_lean) + climbFold;
    const float peek = state.leanAmount * glm::radians(playerConfig.leanAngleDegrees) * m_config.leanBodyScale * (1.0f - m_flatness);

    // Bent at the waist, the chest coming a little of the way back
    constexpr float kWaist = 0.8f;
    constexpr float kChestBack = 0.12f;
    const float chestTip = peek * (kWaist - kChestBack);

    // A bladed stance while a weapon is up
    const float carryBlade =
        m_hasWeapon ? glm::radians(m_config.weaponCarryTurnDegrees) * (1.0f - m_flatness) : 0.0f;

    const float carryReach = m_hasWeapon ? (1.0f - m_flatness) : 0.0f;
    m_pose.Local(m_rig.shoulder[kLeft]).position =
        m_shoulderRest[kLeft] + glm::vec3(m_config.weaponShoulderIn * carryReach, 0.0f,
                                          -m_config.weaponShoulderForward * carryReach);
    m_pose.Local(m_rig.shoulder[kRight]).position =
        m_shoulderRest[kRight] +
        glm::vec3(0.0f, 0.0f, m_config.weaponShoulderForward * carryReach * 0.35f);

    // The breath goes in as pitch on the spine and chest
    m_pose.Local(m_rig.spine).rotation =
        glm::angleAxis(-torsoTwist * 0.45f - carryBlade * 0.4f + crawlChestTwist * 0.45f, glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::angleAxis(-(spineLean * 0.65f + runLean * 0.6f) + proneBreath * 0.6f,
                       glm::vec3(1.0f, 0.0f, 0.0f)) *
        glm::angleAxis(-peek * kWaist + crawlBend * 0.6f, glm::vec3(0.0f, 0.0f, 1.0f));
    m_pose.Local(m_rig.chest).rotation =
        glm::angleAxis(-torsoTwist * 0.55f - carryBlade * 0.6f + crawlChestTwist * 0.55f, glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::angleAxis(-(spineLean * 0.35f + runLean * 0.2f) + proneBreath * 0.4f,
                       glm::vec3(1.0f, 0.0f, 0.0f)) *
        glm::angleAxis(peek * kChestBack + crawlBend * 0.4f, glm::vec3(0.0f, 0.0f, 1.0f));

    // The neck and head undo whatever the pelvis and spine did
    const float torsoPitch = pelvisPitch + spineLean + runLean * 0.8f;
    constexpr float pitchSign = 1.0f;
    const float peekPastView = chestTip - state.leanAmount * glm::radians(playerConfig.leanAngleDegrees) * (1.0f - m_flatness);
    m_pose.Local(m_rig.neck).rotation =
        glm::angleAxis(-(crawlChestTwist + crawlHipTwist) * 0.85f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-crawlBend * 0.8f, glm::vec3(0.0f, 0.0f, 1.0f)) *
        glm::angleAxis(pitchSign * torsoPitch * 0.55f + view.pitch * 0.35f, glm::vec3(1.0f, 0.0f, 0.0f)) *
        glm::angleAxis(peekPastView, glm::vec3(0.0f, 0.0f, 1.0f));
    m_pose.Local(m_rig.head).rotation =
        glm::angleAxis(pitchSign * torsoPitch * 0.45f + view.pitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));

    // Arms swing opposite the legs
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const float swing = std::sin(phase + (side == kLeft ? 0.0f : glm::pi<float>())) *
                            glm::radians(m_config.armSwingDegrees) * m_gaitWeight;
        const float rest = glm::radians(m_config.armRestDegrees);

        const float airSpread = glm::radians(m_config.airArmDegrees) * m_airborne;
        const float airLift = glm::radians(m_config.airArmDegrees * 0.45f) * m_airborne * m_airRise;

        const bool leantTo = sideSign * peek > 0.0f;
        const float leaning = glm::smoothstep(0.0f, glm::radians(20.0f), std::abs(peek));
        const float hang = chestTip * (leantTo ? 1.0f : 0.3f);
        const float forearmHang = leantTo ? 0.0f : chestTip * 0.45f;
        const float out = rest * glm::mix(1.0f, leantTo ? 0.5f : 0.75f, leaning);
        const float elbow = glm::radians(leantTo ? 12.0f : 20.0f) * leaning;

        m_pose.Local(m_rig.upperArm[side]).rotation =
            glm::angleAxis(hang, glm::vec3(0.0f, 0.0f, 1.0f)) *
            glm::angleAxis(swing + glm::radians(m_pose_blend.armForwardDeg) - airLift,
                           glm::vec3(1.0f, 0.0f, 0.0f)) *
            glm::angleAxis(sideSign * (out + airSpread), glm::vec3(0.0f, 0.0f, 1.0f));
        // A permanently straight elbow reads as a mannequin
        m_pose.Local(m_rig.lowerArm[side]).rotation =
            glm::angleAxis(forearmHang, glm::vec3(0.0f, 0.0f, 1.0f)) *
            glm::angleAxis(glm::radians(12.0f) + elbow + std::abs(swing) * 0.5f + airSpread * 0.45f,
                           glm::vec3(1.0f, 0.0f, 0.0f));
    }

    glm::mat4 root = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation());
    m_pose.ComputeGlobals(m_skeleton, root);

    const float lookingDown =
        glm::smoothstep(0.0f, 1.0f, std::clamp(-view.pitch / glm::half_pi<float>(), 0.0f, 1.0f));

    const glm::vec3 bodyFacing{std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw)};
    const glm::vec3 viewFacing{std::sin(view.yaw), 0.0f, -std::cos(view.yaw)};
    // Negative, because this offset is subtracted
    const glm::vec3 offset = bodyFacing * m_config.eyeForwardOfHead +
                             viewFacing * (m_config.eyeForwardLookingDown * lookingDown) -
                             bodyFacing * (m_config.crouchBodyForward * m_crouchness);

    const glm::vec3 desiredHead =
        view.eyePosition - offset - glm::vec3(0.0f, m_config.eyeAboveHead, 0.0f);
    m_rootPosition += desiredHead - m_pose.GlobalPosition(m_rig.head);

    root = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation());
    m_pose.ComputeGlobals(m_skeleton, root);
}

// The direction a bone's front faces, carried forward from the last frame so it can never flip
glm::vec3 PlayerBody::RollFront(BoneIndex bone, const glm::vec3& axis, const glm::vec3& hinge)
{
    const size_t index = static_cast<size_t>(bone);
    const glm::vec3 preferred = glm::cross(hinge, axis);
    const float trust = glm::length(preferred);

    glm::vec3 carried = index < m_boneFront.size() ? m_boneFront[index] : glm::vec3(0.0f);
    carried -= axis * glm::dot(carried, axis);
    if (glm::length(carried) < 1e-3f)
    {
        carried = trust > 1e-3f ? preferred : glm::vec3(0.0f, 0.0f, -1.0f) - axis * -axis.z;
    }
    if (glm::length(carried) < 1e-3f)
    {
        carried = glm::vec3(1.0f, 0.0f, 0.0f) - axis * axis.x;
    }
    carried = glm::normalize(carried);

    if (trust > 1e-3f)
    {
        const glm::vec3 blended =
            glm::mix(carried, preferred / trust, std::clamp(trust, 0.0f, 1.0f) * 0.25f);
        if (glm::length(blended) > 1e-4f)
        {
            carried = glm::normalize(blended);
        }
    }

    if (index < m_boneFront.size())
    {
        m_boneFront[index] = carried;
    }
    return carried;
}

// Places a limb bone from `a` to `b`, rolled so its front faces the way the joint bends
glm::mat4 PlayerBody::SegmentFrame(BoneIndex bone, const glm::vec3& a, const glm::vec3& b,
                                   const glm::vec3& hinge)
{
    const glm::vec3 delta = b - a;
    const float length = glm::length(delta);
    if (length < 1e-5f)
    {
        return glm::translate(glm::mat4(1.0f), a);
    }
    return SegmentMatrix(a, b, RollFront(bone, delta / length, hinge));
}

glm::vec3 PlayerBody::DebugSkullCentre() const
{
    const glm::mat4 head = m_pose.Global(m_rig.head);
    const glm::quat frame = glm::normalize(glm::quat_cast(glm::mat3(head)));
    const float h = m_rig.height;
    return glm::vec3(head[3]) +
           frame * glm::vec3(0.0f, 0.063f * h, 0.004f * h + m_config.skullBehindEye);
}

glm::quat PlayerBody::BodyRotation() const
{
    // Yaw zero looks down -Z, and yaw increases turning right
    const glm::quat facing = glm::angleAxis(-m_bodyYaw, glm::vec3(0.0f, 1.0f, 0.0f));
    if (m_flatness < 0.001f)
    {
        return facing;
    }

    // Lying down, the body lies along whatever it is lying on
    const glm::quat toGround = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), m_groundNormal);
    return glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), toGround,
                      glm::clamp(m_flatness, 0.0f, 1.0f)) *
           facing;
}

void PlayerBody::DestroyWeapon(Scene& scene)
{
    for (Entity entity : m_weaponParts)
    {
        scene.Destroy(entity);
    }
    m_weaponParts.clear();
    m_weaponPartTransforms.clear();
    m_weaponEntity = Entity{};
    m_weaponId = kInvalidWeapon;
    m_hasWeapon = false;
}

void PlayerBody::SetWeaponForSimulation(const WeaponDefinition* definition)
{
    if (definition == nullptr || definition->id == kInvalidWeapon)
    {
        m_weaponVisual = WeaponVisual{};
        m_weaponId = kInvalidWeapon;
        m_hasWeapon = false;
        m_muzzleFlash = 0.0f;
        return;
    }
    if (definition->id == m_weaponId && m_hasWeapon)
    {
        return;
    }
    m_weaponId = definition->id;
    m_weaponVisual = BuildWeaponVisual(*definition);
    m_hasWeapon = true;
    m_supportRejoin = 0.0f;
    m_weaponFresh = true;
}

void PlayerBody::SetWeaponModelForSimulation(const WeaponDefinition& definition,
                                             const ModelAsset& model)
{
    m_weaponId = definition.id;
    m_weaponVisual = BuildWeaponVisualFrom(model, definition, m_textures);
    m_hasWeapon = true;
    m_supportRejoin = 0.0f;
    m_weaponFresh = true;
}

// Puts a model in the hands directly, without going through the weapon database or the disk
void PlayerBody::SetWeaponFromModel(Scene& scene, MeshLibrary& meshes,
                                    const WeaponDefinition& definition, const ModelAsset& model)
{
    DestroyWeapon(scene);
    m_weaponId = definition.id;
    m_weaponVisual = BuildWeaponVisualFrom(model, definition, m_textures);
    BuildWeaponEntities(scene, meshes, definition);
}

void PlayerBody::RefreshWeaponSockets(const WeaponDefinition& definition, const ModelAsset& model)
{
    if (!m_hasWeapon)
    {
        return;
    }
    ApplyWeaponSockets(m_weaponVisual, model, definition);
    // The clips, which change without anything drawn changing
    m_weaponVisual.asset = AnimationCopy(model);
}

void PlayerBody::SetWeapon(Scene& scene, MeshLibrary& meshes, const WeaponDefinition* definition)
{
    if (definition == nullptr || definition->id == kInvalidWeapon)
    {
        if (m_weaponEntity.IsValid())
        {
            DestroyWeapon(scene);
        }
        return;
    }
    if (definition->id == m_weaponId && definition->fitting == m_weaponFitting && m_weaponEntity.IsValid())
    {
        return;
    }
    DestroyWeapon(scene);

    m_weaponId = definition->id;
    m_weaponFitting = definition->fitting;
    m_flashShown = definition->hidesFlash ? 0.05f : 1.0f;
    if (TakeKeptWeapon(scene, meshes, *definition))
    {
        return;
    }
    m_weaponVisual = BuildWeaponVisual(*definition, m_textures);
    BuildWeaponEntities(scene, meshes, *definition);
    KeepWeapon(*definition, scene, meshes);
}

struct PlayerBody::MadeWeapon
{
    uint32_t forgotten = 0;
    const MeshLibrary* library = nullptr;
    WeaponVisual visual; // without its meshes, which are uploaded
    std::vector<MeshHandle> meshes;
    std::vector<Material> materials;
    std::vector<RoundsShown> rounds;
    std::array<GunShape, 2> at;
    std::vector<GunShape> parts;

    static std::map<std::string, MadeWeapon>& All()
    {
        static std::map<std::string, MadeWeapon> all;
        return all;
    }
};

void PlayerBody::KeepWeapon(const WeaponDefinition& definition, const Scene& scene, const MeshLibrary& meshes) const
{
    MadeWeapon made;
    made.forgotten = WeaponModelsForgotten();
    made.library = &meshes;
    made.visual = m_weaponVisual;
    for (WeaponVisual::Part& part : made.visual.parts)
    {
        part.mesh = MeshData{};
    }
    for (const Entity part : m_weaponParts)
    {
        const MeshRenderer* renderer = scene.GetMeshRenderer(part);
        if (renderer == nullptr || !renderer->mesh.IsValid())
        {
            return;
        }
        made.meshes.push_back(renderer->mesh);
        made.materials.push_back(renderer->material);
    }
    made.rounds = m_roundsShown;
    made.at = m_gunAt;
    made.parts = m_gunParts;
    MadeWeapon::All()[definition.key + definition.fitting] = std::move(made);
}

bool PlayerBody::TakeKeptWeapon(Scene& scene, const MeshLibrary& meshes, const WeaponDefinition& definition)
{
    const auto found = MadeWeapon::All().find(definition.key + definition.fitting);
    if (found == MadeWeapon::All().end() || found->second.forgotten != WeaponModelsForgotten() || found->second.library != &meshes)
    {
        return false;
    }
    const MadeWeapon& made = found->second;
    m_weaponVisual = made.visual;
    for (size_t i = 0; i < made.meshes.size(); ++i)
    {
        m_weaponParts.push_back(scene.CreateMeshEntity("weapon_" + definition.key + "_" + made.visual.parts[i].name, Transform{}, made.meshes[i], made.materials[i]));
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_weaponParts.back()))
        {
            renderer->blocksSky = false; // MeshRenderer::blocksSky
        }
        m_weaponPartTransforms.emplace_back();
    }
    m_roundsShown = made.rounds;
    m_gunAt = made.at;
    m_gunParts = made.parts;
    m_fingerFit = {};
    m_weaponEntity = m_weaponParts.empty() ? Entity{} : m_weaponParts.front();
    m_hasWeapon = true;
    m_supportRejoin = 0.0f;
    m_weaponFresh = true;
    return true;
}

void PlayerBody::PrepareWeapons(Scene& scene, MeshLibrary& meshes, std::span<const WeaponDefinition> weapons)
{
    for (const WeaponDefinition& weapon : weapons)
    {
        SetWeapon(scene, meshes, &weapon);
    }
    SetWeapon(scene, meshes, nullptr);
}

float PlayerBody::WeaponClipSeconds(const std::string& name) const
{
    const AnimationClip* clip = m_weaponVisual.asset != nullptr ? m_weaponVisual.asset->FindClip(name) : nullptr;
    return clip != nullptr ? clip->duration : 0.0f;
}

// One entity per part, however the visual was arrived at
void PlayerBody::BuildWeaponEntities(Scene& scene, MeshLibrary& meshes,
                                     const WeaponDefinition& definition)
{
    const std::string key = "weapon_" + definition.key;
    for (const WeaponVisual::Part& part : m_weaponVisual.parts)
    {
        // Parts may share a name, so each is stored under its place in the model too
        const MeshHandle mesh = meshes.Upload(part.mesh, key + "_" + std::to_string(m_weaponParts.size()) + "_" + part.name);
        Material material = part.material;
        material.weathering = 0.0f;
        m_weaponParts.push_back(scene.CreateMeshEntity(key + "_" + part.name, Transform{}, mesh,
                                                       material));
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_weaponParts.back()))
        {
            renderer->blocksSky = false; // MeshRenderer::blocksSky
        }
        m_weaponPartTransforms.emplace_back();
    }
    BuildRoundsShown(meshes, key);
    BuildGunShapes();
    m_weaponEntity = m_weaponParts.empty() ? Entity{} : m_weaponParts.front();
    m_hasWeapon = true;
    // The same here, where a weapon built from a model arrives
    m_supportRejoin = 0.0f;
    m_weaponFresh = true;
}

void PlayerBody::BuildRoundsShown(MeshLibrary& meshes, const std::string& key)
{
    m_roundsShown.clear();
    const std::vector<WeaponVisual::Part>& parts = m_weaponVisual.parts;
    const auto box = std::find_if(parts.begin(), parts.end(), [](const WeaponVisual::Part& part) { return part.name == "magazine"; });
    if (box == parts.end() || box->mesh.vertices.empty())
    {
        return;
    }
    float top = -1.0e9f;
    float bottom = 1.0e9f;
    for (const MeshVertex& vertex : box->mesh.vertices)
    {
        top = std::max(top, vertex.position.y);
        bottom = std::min(bottom, vertex.position.y);
    }
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const MeshData& mesh = parts[i].mesh;
        if (!parts[i].rounds || parts[i].spare || mesh.indices.empty())
        {
            continue;
        }
        // Which round each corner belongs to: those joined by a triangle, or in the same place
        std::vector<uint32_t> joined(mesh.vertices.size());
        std::iota(joined.begin(), joined.end(), 0u);
        const auto root = [&](uint32_t v)
        {
            while (joined[v] != v)
            {
                joined[v] = joined[joined[v]];
                v = joined[v];
            }
            return v;
        };
        std::map<std::array<int, 3>, uint32_t> places;
        for (uint32_t v = 0; v < mesh.vertices.size(); ++v)
        {
            const glm::ivec3 at = glm::ivec3(glm::round(mesh.vertices[v].position * 1.0e5f));
            joined[root(v)] = root(places.try_emplace({at.x, at.y, at.z}, v).first->second);
        }
        for (size_t k = 0; k + 2 < mesh.indices.size(); k += 3)
        {
            joined[root(mesh.indices[k + 1])] = root(mesh.indices[k]);
            joined[root(mesh.indices[k + 2])] = root(mesh.indices[k]);
        }
        std::map<uint32_t, glm::vec2> spans;
        for (uint32_t v = 0; v < mesh.vertices.size(); ++v)
        {
            const float y = mesh.vertices[v].position.y;
            glm::vec2& span = spans.try_emplace(root(v), y, y).first->second;
            span = {std::min(span.x, y), std::max(span.y, y)};
        }
        const auto height = [&](uint32_t v)
        {
            const glm::vec2 span = spans.at(root(v));
            return (span.x + span.y) * 0.5f;
        };
        // The rows of them from the top down
        std::vector<float> rows;
        for (const auto& [round, span] : spans)
        {
            rows.push_back((span.x + span.y) * 0.5f);
        }
        std::sort(rows.begin(), rows.end(), std::greater<>());
        rows.erase(std::unique(rows.begin(), rows.end(), [](float a, float b) { return a - b < 0.002f; }), rows.end());
        RoundsShown& shown = m_roundsShown.emplace_back();
        shown.part = i;
        for (size_t row = 0; row < rows.size(); ++row)
        {
            MeshData down;
            down.vertices = mesh.vertices;
            for (size_t k = 0; k + 2 < mesh.indices.size(); k += 3)
            {
                if (height(mesh.indices[k]) > rows[row] - 0.002f)
                {
                    down.indices.insert(down.indices.end(), {mesh.indices[k], mesh.indices[k + 1], mesh.indices[k + 2]});
                }
            }
            constexpr float kFilled = 0.92f;
            shown.rows.push_back({std::clamp((top - rows[row]) / std::max((top - bottom) * kFilled, 1.0e-3f), 0.0f, 0.99f),
                                  meshes.Upload(down, key + "_" + std::to_string(i) + "_row_" + std::to_string(row))});
        }
    }
}

void PlayerBody::BuildGunShapes()
{
    m_fingerFit = {};
    m_gunParts.clear();
    const std::vector<WeaponVisual::Part>& parts = m_weaponVisual.parts;
    for (int side = 0; side < 2; ++side)
    {
        GunShape& at = m_gunAt[static_cast<size_t>(side)];
        at.shape.Clear();
        at.part = -1;
        const glm::vec3 middle = side == kRight ? m_weaponVisual.triggerGrip : m_weaponVisual.supportGrip;
        const glm::vec3 reach{0.12f, 0.13f, side == kRight ? 0.09f : 0.13f};
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (parts[i].spare || parts[i].name == "trigger" || parts[i].name == "shell")
            {
                continue;
            }
            at.part = side == kLeft && parts[i].name == "pump" ? static_cast<int>(i) : at.part;
            at.shape.Add(parts[i].mesh, parts[i].rest, middle - reach, middle + reach);
        }
        at.shape.Close();
    }
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const std::string& name = parts[i].name;
        const bool taken = parts[i].spare || name == "magazine" || name == "charger" || name == "bolt" || name == "shell" || name == "block" || name == "slide" || name == "catch";
        if (taken && !parts[i].rounds)
        {
            GunShape& part = m_gunParts.emplace_back();
            part.part = static_cast<int>(i);
            part.shape.Add(parts[i].mesh, glm::mat4(1.0f));
            part.shape.Close();
        }
    }
}

namespace
{
// How far a hand has shifted on what it holds, at its fingertips
float ShiftedOn(const glm::mat4& now, const glm::mat4& was)
{
    float moved = glm::length(now[3] - was[3]);
    for (int k = 0; k < 3; ++k)
    {
        moved = std::max(moved, 0.12f * glm::length(now[k] - was[k]));
    }
    return moved;
}
} // namespace

// The part of it nearest a place, the one it had hold of kept unless another is well nearer
const PlayerBody::GunShape* PlayerBody::GunPartAt(const glm::vec3& at, float within, const SolidShape* had) const
{
    const GunShape* found = nullptr;
    for (const GunShape& part : m_gunParts)
    {
        const Transform& place = m_weaponPartTransforms[static_cast<size_t>(part.part)];
        if (place.scale.x < 0.5f || part.shape.Empty())
        {
            continue;
        }
        const glm::vec3 in = glm::vec3(glm::inverse(place.Matrix()) * glm::vec4(at, 1.0f)) - part.shape.Middle();
        const float away = glm::length(glm::max(glm::abs(in) - part.shape.Half(), glm::vec3(0.0f))) - (&part.shape == had ? 0.02f : 0.0f);
        if (away < within)
        {
            within = away;
            found = &part;
        }
    }
    return found;
}

// A hand's fingers closed on the weapon, or on whatever part of it the hand has hold of
void PlayerBody::FitToGun(int side, const glm::mat4& hand, float dt)
{
    const size_t one = static_cast<size_t>(side);
    FingerFit& fit = m_fingerFit[one];
    const GunShape* on = &m_gunAt[one];
    if (m_handAway[one] > 0.5f)
    {
        // The nearest part to where finger and thumb meet
        const glm::mat4& frame = m_suitFrames[static_cast<size_t>(m_rig.hand[side])];
        on = GunPartAt(glm::vec3(frame[3]) + glm::normalize(glm::vec3(frame[1])) * 0.09f + m_palmFace[one] * 0.03f, 0.05f, fit.on);
    }
    const std::array<float, 5> rest{m_gripThumb[one], m_gripIndex[one], m_grip[one], m_grip[one], m_grip[one]};
    FingerClose wanted;
    for (size_t digit = 0; digit < 5; ++digit)
    {
        wanted[digit].fill(rest[digit]);
    }
    if (on != nullptr && !on->shape.Empty())
    {
        glm::mat4 frame = m_weaponMatrix;
        if (on->part >= 0)
        {
            const size_t part = static_cast<size_t>(on->part);
            frame = m_weaponPartTransforms[part].Matrix() * (on == &m_gunAt[one] ? glm::inverse(m_weaponVisual.parts[part].rest) : glm::mat4(1.0f));
        }
        const glm::mat4 from = glm::inverse(frame) * hand;
        if (&on->shape != fit.on || ShiftedOn(from, fit.from) > 0.004f)
        {
            fit.on = &on->shape;
            fit.from = from;
            fit.rest = rest;
            fit.touch = FitFingers(*SharedSuitAsset(), side, from, on->shape, rest, 1.0f);
        }
        wanted = fit.touch;
        // The trigger finger is the trigger's
        if (side == kRight && on == &m_gunAt[one])
        {
            wanted[1].fill(rest[1]);
        }
    }
    else
    {
        fit.on = nullptr;
    }
    const float ease = std::min(dt * 16.0f, 1.0f);
    for (size_t digit = 0; digit < 5; ++digit)
    {
        for (size_t link = 0; link < 3; ++link)
        {
            fit.close[digit][link] += (wanted[digit][link] - fit.close[digit][link]) * (side == kRight && digit == 1 ? 1.0f : ease);
        }
    }
}

glm::vec3 PlayerBody::MuzzlePoint() const
{
    return m_weaponTransform.position + m_weaponTransform.rotation * m_weaponVisual.muzzle;
}

bool PlayerBody::PilotPoint(glm::vec3& out, glm::vec3& along) const
{
    if (!HasWeapon() || !m_weaponVisual.hasPilot || !m_shown)
    {
        return false;
    }
    out = glm::vec3(m_weaponMatrix * glm::vec4(m_weaponVisual.pilot, 1.0f));
    along = glm::normalize(glm::vec3(m_weaponMatrix[2]));
    return true;
}

std::array<glm::vec3, 4> PlayerBody::Nozzles() const
{
    // The four corners of the pack on its back, where it is modelled
    const glm::mat4 chest = m_pose.Global(m_rig.chest) * m_suitInverseBind[static_cast<size_t>(m_rig.chest)];
    const auto at = [&](float side, float y) { return glm::vec3(chest * glm::vec4(side * 0.135f, y, 0.19f, 1.0f)); };
    return {at(-1.0f, 1.43f), at(1.0f, 1.43f), at(-1.0f, 1.1f), at(1.0f, 1.1f)};
}

// Two failures with one cause
glm::vec3 PlayerBody::ClearOfWorld(PhysicsWorld& physics, const glm::vec3& eye, glm::vec3 wanted,
                                   float clearance) const
{
    const glm::vec3 toHold = wanted - eye;
    const float distance = glm::length(toHold);
    if (distance > 1e-4f)
    {
        const glm::vec3 direction = toHold / distance;
        const RayHit blocked = physics.RayCast(eye, direction, distance + clearance);
        if (blocked)
        {
            wanted = eye + direction * std::max(blocked.distance - clearance, 0.0f);
        }
    }

    // Traced rather than compared against the player's own feet
    constexpr float kProbeAbove = 0.12f;
    const float probe = kProbeAbove + clearance + 0.24f;
    const RayHit ground = physics.RayCast(wanted + glm::vec3(0.0f, kProbeAbove, 0.0f),
                                          glm::vec3(0.0f, -1.0f, 0.0f), probe);
    if (ground)
    {
        wanted.y = std::max(wanted.y, ground.position.y + clearance);
    }
    return wanted;
}

glm::vec2 PlayerBody::CarrySway(const PlayerView& view, float aim, float dt, float steps)
{
    if (dt > 1e-5f)
    {
        m_viewRate = glm::vec2(WrapAngle(view.yaw - m_lastViewYaw) / dt, (view.pitch - m_lastViewPitch) / dt);
    }
    m_lastViewYaw = view.yaw;
    m_lastViewPitch = view.pitch;

    // Down the sights it all but stops
    const float swayScale = (1.0f - aim * 0.95f) * m_config.weaponSwayAmount;
    const glm::vec2 lagTarget = glm::clamp(-m_viewRate * swayScale * 0.12f, glm::vec2(-0.10f), glm::vec2(0.10f));
    const float breathe = (1.0f - aim * 0.97f) * m_config.weaponBreatheAmount * (1.0f + m_injurySway);
    const glm::vec2 idle{std::sin(m_swayClock * 0.9f) * breathe, std::sin(m_swayClock * 1.7f + 1.1f) * breathe * 0.6f};
    // Walking swings it with the stride, on the same phase the legs use
    const float walkPhase = m_stridePhase * glm::two_pi<float>();
    const float walk = m_gaitWeight * (1.0f - aim * 0.92f) * m_config.weaponWalkAmount * steps;
    const glm::vec2 stride{std::sin(walkPhase) * walk, -std::abs(std::cos(walkPhase)) * walk * 0.8f};
    m_weaponSway = glm::vec2(SmoothTowards(m_weaponSway.x, lagTarget.x, m_config.weaponSwayRecover, dt),
                             SmoothTowards(m_weaponSway.y, lagTarget.y, m_config.weaponSwayRecover, dt));
    return m_weaponSway + idle + stride;
}

bool PlayerBody::UpdateWeaponHold(const PlayerState& state, const PlayerView& view,
                                  PhysicsWorld& physics, float dt)
{
    if (!m_hasWeapon)
    {
        return false;
    }

    // Swimming, a weapon stays in both hands, up in front as it is on foot
    const float flatness = state.swimming ? 0.0f : m_flatness;
    const bool flat = flatness > 0.5f;

    // How boxed in the weapon is, from the trace taken once a frame in Update
    const float crowded = 1.0f - m_wallClearance;

    // You cannot aim into a wall
    const float wantedAim =
        glm::clamp(m_weaponPose.aim, 0.0f, 1.0f) * (1.0f - m_mantleFade) * m_aimRoom;
    const float aim = wantedAim;

    const glm::vec2 sway = CarrySway(view, aim, dt);

    const glm::vec3 yawRight{std::cos(view.yaw), 0.0f, std::sin(view.yaw)};

    // How much of the view's pitch the carry follows
    const float pitchFollow =
        view.pitch < 0.0f ? glm::mix(m_config.weaponCarryPitchFollow, m_config.weaponPronePitchFollow,
                                     flatness)
                          : m_config.weaponCarryPitchFollow;
    float carryPitch = view.pitch * glm::mix(pitchFollow, 1.0f, aim);
    // Kept before the upward limit below is applied to it
    const float holdPitchRaw = carryPitch;

    // A wall straight ahead keeps the carry down, whether or not the weapon is touching it yet
    {
        const glm::vec3 level{std::sin(view.yaw), 0.0f, -std::cos(view.yaw)};
        const RayHit ahead = physics.RayCast(view.eyePosition, level, m_config.weaponWallAheadRange);
        const float near = ahead && ahead.normal.y < 0.5f
                               ? 1.0f - glm::smoothstep(m_config.weaponWallAheadRange * 0.6f, m_config.weaponWallAheadRange, ahead.distance)
                               : 0.0f;
        m_wallAhead = SmoothTowards(m_wallAhead, near, m_config.weaponWallTipSpeed, dt);
    }
    const float wallness = std::max(
        glm::clamp(m_muzzleTip / glm::radians(std::max(m_config.weaponWallTipMax, 1.0f)), 0.0f, 1.0f), m_wallAhead);
    const float maxUp = glm::mix(m_config.weaponCarryPitchMaxUp,
                                 m_config.weaponCarryPitchMaxUpNearWall, wallness);
    const float knee = glm::radians(std::min(m_config.weaponCarryPitchKnee, maxUp));
    const float carryLimit = glm::radians(maxUp);
    if (carryPitch > knee)
    {
        const float room = std::max(carryLimit - knee, 1e-4f);
        const float over = carryPitch - knee;
        const float eased = knee + room * (1.0f - std::exp(-over / room));
        carryPitch = glm::mix(eased, carryPitch, aim);
    }
    const float cp = std::cos(carryPitch);
    const glm::vec3 carryForward{std::sin(view.yaw) * cp, std::sin(carryPitch), -std::cos(view.yaw) * cp};
    const glm::vec3 carryRight = yawRight;
    const glm::vec3 carryUp = glm::cross(carryRight, carryForward);

    // A second frame, less pitched than the first
    float holdPitch = holdPitchRaw * glm::mix(m_config.weaponCarryRise, 1.0f, aim);
    {
        const float holdKnee = glm::radians(m_config.weaponHoldPitchKnee);
        // The cap is above the knee by construction
        const float cap = glm::radians(std::max(m_config.weaponHoldPitchMaxUp,
                                                m_config.weaponHoldPitchKnee + 1.0f));
        if (holdPitch > holdKnee)
        {
            const float room = std::max(cap - holdKnee, 1e-4f);
            const float eased = holdKnee + room * (1.0f - std::exp(-(holdPitch - holdKnee) / room));
            holdPitch = glm::mix(eased, holdPitch, aim);
        }
    }
    m_holdTrace.holdPitchDeg = glm::degrees(holdPitch);
    m_holdTrace.carryPitchDeg = glm::degrees(carryPitch);
    const float hp = std::cos(holdPitch);
    const glm::vec3 holdForward{std::sin(view.yaw) * hp, std::sin(holdPitch), -std::cos(view.yaw) * hp};
    const glm::vec3 holdRight = carryRight;
    const glm::vec3 holdUp = glm::cross(holdRight, holdForward);

    // The aim frame, which the barrel is pointed down
    const float ap = std::cos(view.pitch);
    const glm::vec3 aimForward{std::sin(view.yaw) * ap, std::sin(view.pitch), -std::cos(view.yaw) * ap};
    const glm::quat leanRoll = glm::angleAxis(view.leanRoll, aimForward);
    const glm::vec3 aimRight = leanRoll * yawRight;
    const glm::vec3 aimUp = glm::cross(aimRight, aimForward);

    const float forwardScale =
        glm::mix(glm::mix(1.0f, m_config.weaponWallForward, crowded), 1.0f, wantedAim);

    const float weaponLength =
        std::max(m_weaponVisual.muzzle.z - m_weaponVisual.rearPoint.z, 0.05f);
    const float shortness = glm::clamp((0.52f - weaponLength) / 0.30f, 0.0f, 1.0f);

    const glm::vec3 readyOffset =
        holdRight * (m_config.weaponReadyRight + m_config.weaponShortRight * shortness) +
        holdUp * (m_config.weaponReadyDown + m_config.weaponShortRise * shortness) +
        holdForward *
            ((m_config.weaponReadyForward + m_config.weaponShortForward * shortness) * forwardScale);
    // How far out the sights sit, and it is not simply `weaponAimForward`
    const float sightAhead =
        std::max(m_weaponVisual.sightPoint.z - m_weaponVisual.carryPoint.z, 0.0f);
    const float aimForwardWanted =
        std::max(m_config.weaponAimForward + m_config.weaponShortAimForward * shortness, m_config.weaponReadyForward + sightAhead);
    // Held to the cheek, the eye is at the weapon's own eye point
    const float aimForwardDistance =
        m_weaponVisual.hasEye ? 0.0f : std::max(aimForwardWanted * forwardScale, m_config.weaponAimMinForward);
    const glm::vec3 sightedOffset = aimForward * aimForwardDistance;

    // Prone puts it down beside the body, muzzle forward
    const glm::vec3 proneOffset = holdRight * 0.11f + holdUp * -0.26f + holdForward * 0.36f;

    glm::vec3 offset = glm::mix(readyOffset, sightedOffset, aim);
    if (flat)
    {
        // Only what is left over after aiming
        const float prone = glm::clamp((flatness - 0.5f) * 2.0f, 0.0f, 1.0f) * (1.0f - aim);
        offset = glm::mix(offset, proneOffset, prone);

    }

    if (view.pitch < 0.0f)
    {
        const float steep = glm::clamp(-view.pitch / glm::radians(75.0f), 0.0f, 1.0f);
        // Shortened only, and only along the aim axis
        const float shorten = std::min(m_config.weaponAimForward * 0.55f * steep * aim,
                                       std::max(aimForwardDistance - m_config.weaponAimMinForward, 0.0f));
        offset -= aimForward * shorten;
    }

    // Bringing a weapon up
    const float draw = glm::clamp(m_weaponPose.draw, 0.0f, 1.0f);

    // Which way it points
    const glm::quat sighted = LookRotation(aimForward, aimUp);
    const glm::quat ready =
        LookRotation(carryForward, carryUp) *
        glm::angleAxis(glm::radians(-9.0f + m_config.weaponWallLower * crowded),
                       glm::vec3(1.0f, 0.0f, 0.0f)) *
        glm::angleAxis(glm::radians(-4.0f), glm::vec3(0.0f, 0.0f, 1.0f)) *
        // Turned in across the body
        glm::angleAxis(glm::radians(-m_config.weaponReadyInward), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::quat rotation = glm::slerp(ready, sighted, aim);

    // Peeking rolls the weapon with the head
    if (std::abs(view.leanRoll) > 1e-4f && aim < 0.999f)
    {
        rotation = glm::slerp(glm::angleAxis(view.leanRoll, carryForward), glm::quat(1, 0, 0, 0), aim) *
                   rotation;
    }
    // Fire kick
    const float kick = glm::clamp(m_weaponPose.kick, 0.0f, 1.0f);
    if (kick > 0.0f)
    {
        offset -= aimForward * (0.055f * kick);
    }

    // Sway is applied last, entirely in the carry frame
    rotation = glm::angleAxis(sway.x, carryUp) * glm::angleAxis(sway.y, carryRight) * rotation;
    offset += carryRight * (sway.x * 0.16f) + carryUp * (sway.y * 0.16f);

    // The offset says where the *hold* goes
    const glm::vec3 carriedGrip = m_weaponVisual.carryPoint;
    const glm::vec3 holdPoint = glm::mix(carriedGrip, m_weaponVisual.hasEye ? m_weaponVisual.eyePoint : m_weaponVisual.sightPoint, aim);
    const glm::quat holdTurn =
        glm::slerp(m_weaponVisual.gripRotation, m_weaponVisual.sightRotation, aim);
    rotation = rotation * holdTurn;
    m_weaponTransform.position = view.eyePosition + offset - rotation * holdPoint;
    m_weaponTransform.rotation = rotation;
    m_weaponTransform.scale = glm::vec3(1.0f);

    // The barrel out of the wall, by turning
    m_holdTrace.tipDeg = 0.0f;
    m_holdTrace.tipDropM = 0.0f;
    m_holdTrace.groundLiftM = 0.0f;
    const float tipApplied = m_mantleFade <= 0.001f ? m_muzzleTip : 0.0f;
    if (tipApplied > 1e-4f)
    {
        const glm::vec3 hold = m_weaponTransform.position + rotation * holdPoint;
        rotation = rotation * glm::angleAxis(tipApplied, glm::vec3(1.0f, 0.0f, 0.0f));
        m_weaponTransform.rotation = rotation;
        m_weaponTransform.position = hold - rotation * holdPoint;
    }

    // The barrel out of the scenery
    if (m_mantleFade <= 0.001f)
    {
        // Measured on the weapon with the wall turn taken back off it
        const glm::quat untipped =
            m_weaponTransform.rotation * glm::angleAxis(-tipApplied, glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 muzzle = m_weaponTransform.position + untipped * m_weaponVisual.muzzle;
        const glm::vec3 clear =
            ClearOfWorld(physics, view.eyePosition, muzzle, m_config.muzzleClearance);
        // Straight back, and only back
        const glm::vec3 rearWorld = m_weaponTransform.position + untipped * m_weaponVisual.rearPoint;
        const glm::vec3 alongWeapon = muzzle - rearWorld;
        const float barrelSpan = glm::length(alongWeapon);
        float bodyBack = 0.0f;
        if (barrelSpan > 1e-4f)
        {
            const glm::vec3 barrelDirection = alongWeapon / barrelSpan;
            const RayHit through = physics.RayCast(rearWorld, barrelDirection, barrelSpan);
            // Floors are somebody else's problem
            if (through && through.normal.y < 0.70f)
            {
                const float past = barrelSpan - through.distance + m_config.muzzleClearance;
                const float alongCarry = glm::dot(barrelDirection, carryForward);
                bodyBack = past / std::max(alongCarry, 0.35f);
            }
        }

        // Whichever of the two needs the weapon further in
        const float back = std::max(glm::dot(clear - muzzle, -holdForward), bodyBack);
        if (back > 0.0f)
        {
            m_weaponTransform.position -= holdForward * back;
        }
    }

    // Never so close to the eye that the camera is inside it
    {
        // A weapon put to the cheek has its eye point at the eye, and its stock past it
        const bool cheek = m_weaponVisual.hasEye;
        const float floorDistance =
            glm::mix(m_config.weaponMinForward, cheek ? 0.0f : m_config.weaponAimMinForward, aim);
        // Along the hold frame
        const glm::vec3 along = aim > 0.5f ? aimForward : holdForward;
        const glm::vec3 held = m_weaponTransform.position + m_weaponTransform.rotation * holdPoint;
        const glm::vec3 rear =
            m_weaponTransform.position + m_weaponTransform.rotation * m_weaponVisual.rearPoint;
        // Two floors, whichever needs the bigger push
        const float rearFloor = glm::mix(-0.30f, cheek ? -2.0f : m_config.weaponRearMinForward, wantedAim);
        const float push = std::max(floorDistance - glm::dot(held - view.eyePosition, along),
                                    rearFloor - glm::dot(rear - view.eyePosition, along));
        if (push > 0.0f)
        {
            m_weaponTransform.position += along * push;
        }
    }

    {
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[kRight]);
        // The shoulder rolls forward to reach as far as it has to
        const float reach = (m_rig.upperArmLength + m_rig.lowerArmLength) * 0.94f + kShoulderReach;
        // The grip, not the origin
        const glm::vec3 gripOffset = m_weaponTransform.rotation * carriedGrip;

        if (aim > 0.5f)
        {
            const glm::vec3 fromShoulder = m_weaponTransform.position + gripOffset - shoulder;
            const float along = glm::dot(fromShoulder, aimForward);
            const float outside = glm::dot(fromShoulder, fromShoulder) - reach * reach;
            const float inside = along * along - outside;
            if (outside > 0.0f && inside >= 0.0f)
            {
                const float back = along - std::sqrt(inside);
                if (back > 0.0f)
                {
                    m_weaponTransform.position -= aimForward * back;
                }
            }
        }

        const glm::vec3 toGrip = m_weaponTransform.position + gripOffset - shoulder;
        const float distance = glm::length(toGrip);
        if (distance > reach && distance > 1e-4f)
        {
            m_weaponTransform.position = shoulder + toGrip * (reach / distance) - gripOffset;
        }
    }

    if (m_mantleFade <= 0.001f)
    {
        const glm::vec3 hold = m_weaponTransform.position + m_weaponTransform.rotation * holdPoint;
        const glm::quat base =
            m_weaponTransform.rotation * glm::angleAxis(-tipApplied, glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 span = base * (m_weaponVisual.muzzle - holdPoint);
        const glm::vec3 muzzle = hold + span;
        float wanted = 0.0f;

        const glm::vec3 toMuzzle = muzzle - view.eyePosition;
        const float range = glm::length(toMuzzle);
        if (range > 1e-4f)
        {
            const glm::vec3 lift = base * glm::vec3(0.0f, 1.0f, 0.0f);
            constexpr int kProbes = 9;
            RayHit blocked;
            float deepest = -std::numeric_limits<float>::max();
            int reached = 0;
            for (int probe = 0; probe < kProbes; ++probe)
            {
                const float across =
                    (static_cast<float>(probe) / (kProbes - 1) * 2.0f - 1.0f) * m_config.weaponWallTipProbe;
                const glm::vec3 target = muzzle + lift * across;
                const glm::vec3 toTarget = target - view.eyePosition;
                const float reach = glm::length(toTarget);
                if (reach < 1e-4f)
                {
                    continue;
                }
                const RayHit hit = physics.RayCast(view.eyePosition, toTarget / reach,
                                                   reach + m_config.muzzleClearance);
                if (!hit || hit.normal.y >= 0.5f)
                {
                    continue;
                }
                ++reached;
                // The deepest one describes the wall for the solve below
                const float depth = -glm::dot(target - hit.position, hit.normal);
                if (depth > deepest)
                {
                    deepest = depth;
                    blocked = hit;
                }
            }
            const float coverage = static_cast<float>(reached) / static_cast<float>(kProbes);

            if (blocked && blocked.normal.y < 0.5f)
            {
                // Positive turns about the weapon's own right axis drop the muzzle
                const glm::vec3 axis = base * glm::vec3(1.0f, 0.0f, 0.0f);
                const glm::vec3 normal = blocked.normal;
                const float alongAxis = glm::dot(axis, span);
                const float turning = alongAxis * glm::dot(axis, normal);
                const float a = glm::dot(span, normal) - turning;
                const float b = glm::dot(glm::cross(axis, span), normal);
                const float needed = m_config.muzzleClearance -
                                     glm::dot(hold - blocked.position, normal) - turning;
                const float radius = std::sqrt(a * a + b * b);
                const float limit = glm::radians(m_config.weaponWallTipMax);
                // The angle that takes the muzzle furthest out of the surface
                const float phase = std::atan2(b, a);
                // The angles that clear the wall are an arc
                constexpr float kTurn = glm::two_pi<float>();
                bool solved = false;
                if (radius > 1e-5f && needed <= radius)
                {
                    const float spread = std::acos(glm::clamp(needed / radius, -1.0f, 1.0f));
                    for (int wrap = 0; wrap <= 1 && !solved; ++wrap)
                    {
                        const float from = phase - spread + static_cast<float>(wrap) * kTurn;
                        const float to = phase + spread + static_cast<float>(wrap) * kTurn;
                        if (to < 0.0f)
                        {
                            continue;
                        }
                        // Inside the arc already means the barrel is clear without turning at all
                        const float least = from <= 0.0f ? 0.0f : from;
                        if (least <= limit)
                        {
                            wanted = least;
                            solved = true;
                        }
                    }
                }
                if (!solved)
                {
                    // Nothing it is allowed to reach clears the wall
                    wanted = glm::clamp(phase < 0.0f ? phase + kTurn : phase, 0.0f, limit);
                }

                // Faded in over the first few centimetres of barrel
                const float depth = -glm::dot(muzzle - blocked.position, normal);
                wanted *= glm::smoothstep(m_config.weaponWallTipSlack,
                                          m_config.weaponWallTipSlack + m_config.weaponWallTipFade,
                                          depth);
                // By how much of the fan found the wall at all
                wanted *= coverage;
            }
        }

        // Smoothed, because one ray flickers on the edge of anything it grazes
        m_muzzleTip = SmoothTowards(m_muzzleTip, wanted * (1.0f - aim), m_config.weaponWallTipSpeed, dt);
        const float remaining = m_muzzleTip - tipApplied;
        if (std::abs(remaining) > 1e-5f)
        {
            m_weaponTransform.rotation =
                m_weaponTransform.rotation * glm::angleAxis(remaining, glm::vec3(1.0f, 0.0f, 0.0f));
            m_weaponTransform.position = hold - m_weaponTransform.rotation * holdPoint;
        }
        const glm::quat untipped =
            m_weaponTransform.rotation * glm::angleAxis(-m_muzzleTip, glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 rearFromGrip = m_weaponVisual.rearPoint - holdPoint;
        const float rose = glm::dot(m_weaponTransform.rotation * rearFromGrip - untipped * rearFromGrip,
                                    holdUp);
        const float drop = m_config.weaponWallTipDrop * std::max(rose, 0.0f);
        m_weaponTransform.position -= holdUp * drop;
        m_holdTrace.tipDeg = glm::degrees(m_muzzleTip);
        m_holdTrace.tipDropM = drop;
        rotation = m_weaponTransform.rotation;
    }
    else
    {
        m_muzzleTip = 0.0f;
    }

    if (m_mantleFade <= 0.001f)
    {
        const glm::vec3 grip = m_weaponTransform.position + m_weaponTransform.rotation * holdPoint;
        glm::vec3 muzzle = m_weaponTransform.position + m_weaponTransform.rotation * m_weaponVisual.muzzle;
        constexpr float kLook = 0.45f;
        const RayHit ground = physics.RayCast(muzzle + glm::vec3(0.0f, kLook, 0.0f),
                                              glm::vec3(0.0f, -1.0f, 0.0f), kLook * 2.0f);
        // Only something that is actually a floor
        if (ground && ground.normal.y > 0.5f)
        {
            const float under = ground.position.y + m_config.muzzleClearance - muzzle.y;
            if (under > 0.0f)
            {
                const float arm = glm::length(muzzle - grip);
                if (m_muzzleTip > 1e-4f && arm > 0.05f)
                {
                    const float rise = std::min(under / arm, 1.0f);
                    const float relax = std::min(std::asin(rise), m_muzzleTip);
                    m_muzzleTip -= relax;
                    m_weaponTransform.rotation =
                        m_weaponTransform.rotation * glm::angleAxis(-relax, glm::vec3(1.0f, 0.0f, 0.0f));
                    m_weaponTransform.position = grip - m_weaponTransform.rotation * holdPoint;
                    muzzle = m_weaponTransform.position +
                             m_weaponTransform.rotation * m_weaponVisual.muzzle;
                    m_holdTrace.tipDeg = glm::degrees(m_muzzleTip);
                }

                // Whatever is still in the floor after that, and only a little of it
                const float left = ground.position.y + m_config.muzzleClearance - muzzle.y;
                if (left > 0.0f)
                {
                    const float lift = std::min(left, m_config.weaponGroundLiftMax);
                    m_weaponTransform.position.y += lift;
                    m_holdTrace.groundLiftM = lift;
                }
            }
        }
    }

    m_weaponHold = m_weaponTransform.position + m_weaponTransform.rotation * holdPoint;
    m_holdTrace.holdAboveEyeM = m_weaponHold.y - view.eyePosition.y;

    // Every part rides the weapon's frame
    const AnimationClip* clip = nullptr;
    const AnimationClip* emptyHold = nullptr;
    float clipTime = 0.0f;
    // Rolled over to load once, however many rounds go in
    UpdateRack();
    const bool feeding = m_weaponPose.singly && m_reloadRunning && !m_weaponPose.reloadEmpty;
    m_feedLean = feeding ? std::min(m_feedLean + dt / kFeedLeanSeconds, 1.0f) : std::max(m_feedLean - dt / kFeedLeanSeconds, 0.0f);
    float clipWeight = 1.0f;
    float clipProgress = 0.0f;
    if (m_weaponVisual.asset != nullptr)
    {
        if (!m_weaponPose.clip.empty())
        {
            clip = m_weaponVisual.asset->FindClip(m_weaponPose.clip);
            clipProgress = glm::clamp(m_weaponPose.clipProgress, 0.0f, 1.0f);
        }
        else if (m_reloadRunning)
        {
            // From empty, its own clip when the model has one
            clip = m_weaponPose.reloadEmpty ? m_weaponVisual.asset->FindClip("reload_empty") : nullptr;
            if (clip == nullptr)
            {
                clip = m_fromPouch ? m_weaponVisual.asset->FindClip("reload_pouch") : nullptr;
                clip = clip != nullptr ? clip : m_weaponVisual.asset->FindClip("reload");
            }
            clipProgress = glm::clamp(m_reloadPlay, 0.0f, 1.0f);
            clipWeight = feeding ? glm::smoothstep(0.0f, 1.0f, m_feedLean) : 1.0f;
        }
        else if (m_feedLean > 0.0f && m_weaponPose.holster >= 1.0f)
        {
            clip = m_weaponVisual.asset->FindClip("reload");
            clipProgress = 1.0f;
            clipWeight = glm::smoothstep(0.0f, 1.0f, m_feedLean);
        }
        else if (m_weaponPose.holster < 1.0f)
        {
            // Going away, not coming out
            clip = m_weaponVisual.asset->FindClip("unequip");
            clipProgress = 1.0f - glm::clamp(m_weaponPose.holster, 0.0f, 1.0f);
            if (clip == nullptr)
            {
                clip = m_weaponVisual.asset->FindClip("equip");
                clipProgress = glm::clamp(m_weaponPose.holster, 0.0f, 1.0f);
            }
        }
        else if (draw < 1.0f)
        {
            clip = m_weaponVisual.asset->FindClip("equip");
            clipProgress = draw;
        }
        // Run dry, the slide or bolt stays back until a reload lets it go
        if (clip == nullptr && m_weaponPose.emptyHold)
        {
            clip = m_weaponVisual.asset->FindClip("empty");
            clipProgress = 1.0f;
        }
        // A bolt or pump worked between shots
        if (clip == nullptr && m_weaponPose.cycle < 1.0f)
        {
            clip = m_weaponVisual.asset->FindClip("cycle");
            clipProgress = glm::clamp(m_weaponPose.cycle, 0.0f, 1.0f);
        }
        // Firing is the one that layers
        if (clip == nullptr && m_weaponPose.kick > 0.001f)
        {
            clip = m_weaponVisual.asset->FindClip("fire");
            clipProgress = 1.0f - glm::clamp(m_weaponPose.kick, 0.0f, 1.0f);
        }
        if (clip != nullptr)
        {
            clipTime = clipProgress * clip->duration;
        }
        // Empty, and something else playing
        if (m_weaponPose.emptyHold && clip != nullptr)
        {
            emptyHold = m_weaponVisual.asset->FindClip("empty");
            if (emptyHold == clip)
            {
                emptyHold = nullptr;
            }
        }
    }

    // Towards the round the hand is after in the rack, wherever along it that is
    glm::vec3 reach{0.0f};
    if (clip != nullptr && glm::length(m_rackReach) > 1e-4f && m_reloadRunning)
    {
        const float grab = ShownFrom(*clip, "shell");
        reach = m_rackReach * (glm::smoothstep(0.0f, grab, clipTime) * (1.0f - glm::smoothstep(grab + 0.05f, grab + 0.18f, clipTime)));
    }

    // From one clip to the next, or to none, eased from wherever the last had the weapon and the hands
    if (m_weaponVisual.asset.get() != m_seamAsset)
    {
        m_seamAsset = m_weaponVisual.asset.get();
        m_seamShown = {};
        m_seam = 1.0f;
    }
    else if (clip != m_seamClip || (clip != nullptr && clipTime < m_seamAt - 0.05f && clip->name != "fire"))
    {
        // A shot kicks at once
        if (clip == nullptr || clip->name != "fire")
        {
            m_seamFrom = m_seamShown;
            m_seam = 0.0f;
            // The further to come, the longer over it
            float far = 0.0f;
            for (size_t side = 0; side < 2; ++side)
            {
                const float turned = 2.0f * std::acos(std::min(std::abs(m_seamFrom.handTurn[side].w), 1.0f));
                far = std::max({far, glm::length(m_seamFrom.hand[side]) / 0.5f, turned / glm::pi<float>()});
            }
            m_seamSeconds = kSeamSeconds + 0.4f * std::min(far, 1.0f);
        }
        else
        {
            m_seam = 1.0f;
        }
    }
    m_seamClip = clip;
    m_seamAt = clipTime;
    m_seam = std::min(m_seam + dt / m_seamSeconds, 1.0f);
    const float seamed = glm::smoothstep(0.0f, 1.0f, m_seam);
    glm::vec3 rootShift{0.0f};
    glm::quat rootTurn{1.0f, 0.0f, 0.0f, 0.0f};

    // A track named "root" moves the whole weapon
    if (clip != nullptr)
    {
        const auto root = std::find_if(clip->tracks.begin(), clip->tracks.end(),
                                       [](const AnimationTrack& track) { return track.part == "root"; });
        if (root != clip->tracks.end() && !root->keys.empty())
        {
            ModelPart origin;
            origin.name = "root";
            const glm::mat4 local = m_weaponVisual.asset->PartMatrixAt(origin, clip, clipTime, nullptr);
            rootShift = glm::vec3(local[3]) * clipWeight;
            rootTurn = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat_cast(glm::mat3(local)), clipWeight);
        }
    }
    if (m_seam < 1.0f)
    {
        rootShift = glm::mix(m_seamFrom.shift, rootShift, seamed);
        rootTurn = glm::slerp(m_seamFrom.turn, rootTurn, seamed);
    }
    m_seamShown.shift = rootShift;
    m_seamShown.turn = rootTurn;
    m_weaponTransform.position += carryRight * rootShift.x + carryUp * rootShift.y + carryForward * rootShift.z;
    rotation = rotation * rootTurn;

    const glm::mat4 weaponMatrix =
        glm::translate(glm::mat4(1.0f), m_weaponTransform.position) * glm::mat4_cast(rotation);
    // The block of chambers steps on as the bolt goes home
    glm::vec3 blockShift{0.0f};
    if (const ModelSocket* step = m_weaponVisual.asset != nullptr ? m_weaponVisual.asset->FindSocket("step") : nullptr)
    {
        const float wanted = static_cast<float>(std::max(m_weaponPose.rounds, 1)) - 0.5f * static_cast<float>(m_weaponPose.magazine + 1);
        const bool working = m_weaponPose.cycle < 0.42f && !m_reloadRunning;
        if (!working && m_weaponPose.kick <= 0.001f)
        {
            const float most = m_weaponPose.cycle < 1.0f ? dt * 12.0f : 100.0f;
            m_blockStep += std::clamp(wanted - m_blockStep, -most, most);
        }
        blockShift = step->position * m_blockStep;
    }
    m_shownClip = clip != nullptr && m_reloadRunning && m_weaponPose.clip.empty() ? clip->name : std::string();
    m_shownClipAt = clipTime;
    m_weaponMatrix = weaponMatrix;
    m_blockShift = blockShift;
    // How far the pump has gone, which the hand on it goes with
    glm::vec3 pumpShift{0.0f};
    for (size_t i = 0; i < m_weaponVisual.parts.size() && i < m_weaponPartTransforms.size(); ++i)
    {
        const WeaponVisual::Part& part = m_weaponVisual.parts[i];
        glm::mat4 local = part.rest;
        float visible = 1.0f;

        if (clip != nullptr && m_weaponVisual.asset != nullptr)
        {
            const auto& modelParts = m_weaponVisual.asset->parts;
            const auto found = std::find_if(modelParts.begin(), modelParts.end(),
                                            [&](const ModelPart& candidate)
                                            { return candidate.name == part.name; });
            if (found != modelParts.end())
            {
                const glm::vec3 handRest[2] = {m_weaponVisual.supportGrip, m_weaponVisual.triggerGrip};
                const auto moves = [&](const AnimationClip* candidate)
                {
                    return candidate != nullptr &&
                           std::any_of(candidate->tracks.begin(), candidate->tracks.end(),
                                       [&](const AnimationTrack& track) { return track.part == part.name && !track.keys.empty(); });
                };
                if (emptyHold != nullptr && !moves(clip) && moves(emptyHold))
                {
                    local = m_weaponVisual.asset->PartMatrixAt(*found, emptyHold, emptyHold->duration, &visible, handRest);
                }
                else
                {
                    local = m_weaponVisual.asset->PartMatrixAt(*found, clip, clipTime, &visible, handRest);
                }
            }
        }

        if (part.name == "block")
        {
            local = glm::translate(glm::mat4(1.0f), blockShift) * local;
        }
        else if (part.spare && (clip == nullptr || std::none_of(clip->tracks.begin(), clip->tracks.end(), [&](const AnimationTrack& track) { return track.part == part.moves; })))
        {
            visible = 0.0f;
        }
        else if (part.rounds && m_weaponPose.rounds <= 0)
        {
            visible = 0.0f;
        }
        if (part.name == "pump")
        {
            pumpShift = glm::vec3(local[3]) - glm::vec3(part.rest[3]);
        }
        if (part.name == "shell")
        {
            local = glm::translate(glm::mat4(1.0f), reach) * local;
        }
        else if (part.name.rfind("rack_", 0) == 0 && std::atoi(part.name.c_str() + 5) > m_rack)
        {
            visible = 0.0f;
        }
        const glm::mat4 world = weaponMatrix * local;
        Transform& transform = m_weaponPartTransforms[i];
        transform.position = glm::vec3(world[3]);
        transform.rotation = glm::quat_cast(glm::mat3(world));
        transform.scale = glm::vec3(visible > 0.01f ? 1.0f : 0.0f);
    }

    const float flash = glm::clamp((kick - 0.62f) / 0.38f, 0.0f, 1.0f);
    // Cubed, so the tail is short and the peak is brief
    m_muzzleFlash = flash * flash * flash * (0.75f + 0.5f * m_muzzleFlashSpread) * m_flashShown;

    const float armSpan = (m_rig.upperArmLength + m_rig.lowerArmLength) * 0.94f;
    // A socket is where the palm closes, and the arm chain ends at the wrist
    constexpr float kWristBack = 0.075f;
    const auto wristFor = [](const glm::vec3& socket, const glm::vec3& shoulder)
    {
        const glm::vec3 out = socket - shoulder;
        const float distance = glm::length(out);
        return distance > 1e-4f ? socket - out * (kWristBack / distance) : socket;
    };
    const glm::vec3 barrel = rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 weaponUp = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 weaponRight = glm::cross(barrel, weaponUp);

    // How a hand on the weapon is rolled about its own length
    const auto weaponRoll = [&](const glm::vec3& along)
    {
        const float lengthSquared = glm::dot(along, along);
        if (lengthSquared < 1e-8f)
        {
            return weaponRight;
        }
        const glm::vec3 unit = along / std::sqrt(lengthSquared);
        // The weapon's frame with its up axis turned down the barrel
        const glm::quat held = rotation * glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0));
        const glm::vec3 restAxis = held * glm::vec3(0.0f, 1.0f, 0.0f);
        const float cosine = glm::dot(restAxis, unit);
        glm::quat swing{1.0f, 0.0f, 0.0f, 0.0f};
        if (cosine < -0.99999f)
        {
            // Pointing exactly backwards, where no shortest turn exists
            swing = glm::angleAxis(glm::pi<float>(), glm::normalize(glm::cross(restAxis, weaponUp)));
        }
        else
        {
            const glm::vec3 axis = glm::cross(restAxis, unit);
            swing = glm::normalize(glm::quat(1.0f + cosine, axis.x, axis.y, axis.z));
        }
        const glm::vec3 front = swing * (held * glm::vec3(0.0f, 0.0f, -1.0f));
        return glm::cross(unit, front);
    };

    glm::vec3 gripPoints[2] = {
        m_weaponTransform.position + rotation * m_weaponVisual.supportGrip, // left, the support hand
        m_weaponTransform.position + rotation * m_weaponVisual.triggerGrip  // right, the trigger hand
    };

    // A clip that moves a hand moves it from here, in the weapon's frame
    bool handAuthored[2] = {false, false};
    glm::quat handTurn[2] = {glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
    glm::vec3 handShift[2] = {glm::vec3(0.0f), glm::vec3(0.0f)};
    for (int side = kLeft; side <= kRight; ++side)
    {
        const size_t one = static_cast<size_t>(side);
        glm::vec3 handOffset{0.0f};
        if (clip != nullptr && m_weaponVisual.asset != nullptr && m_weaponVisual.asset->HandAt(clip, side == kLeft ? 0 : 1, clipTime, handOffset, handTurn[side]))
        {
            handAuthored[side] = true;
            handOffset = handOffset * clipWeight + (side == kLeft ? reach : glm::vec3(0.0f));
            handTurn[side] = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), handTurn[side], clipWeight);
        }
        if (m_seam < 1.0f && (handAuthored[side] || m_seamFrom.handMoved[one]))
        {
            handAuthored[side] = true;
            handOffset = glm::mix(m_seamFrom.hand[one], handOffset, seamed);
            handTurn[side] = glm::slerp(m_seamFrom.handTurn[one], handTurn[side], seamed);
        }
        m_seamShown.hand[one] = handOffset;
        m_seamShown.handTurn[one] = handTurn[side];
        m_seamShown.handMoved[one] = handAuthored[side];
        handShift[side] = rotation * handOffset;
        gripPoints[side] += handShift[side];
    }

    // Crawling, the support hand lets go and reaches for the ground
    const int firstSide = flat && !handAuthored[kLeft] ? kRight : kLeft;
    // A reload the right hand does alone leaves the left where it is
    const bool supportHandFree =
        !handAuthored[kLeft] && (flat || (!handAuthored[kRight] && m_reloadRunning && m_reloadPlay > 0.10f && m_reloadPlay < 0.94f));

    // How far back onto the weapon the support hand has got since it let go
    const glm::mat4 chestNow = m_pose.Global(m_rig.chest);
    if (std::exchange(m_weaponFresh, false))
    {
        // From where the hand was seen last
        const ArmPlace& last = m_armPosed[static_cast<size_t>(kLeft)];
        m_rejoinAt = last.wrist;
        m_rejoinFrom = glm::normalize(glm::inverse(rotation) * glm::normalize(glm::quat_cast(glm::mat3(chestNow))) * last.hand);
        m_rejoinTurn = 0.0f;
        m_hands[static_cast<size_t>(kLeft)].position = glm::vec3(chestNow * glm::vec4(m_rejoinAt, 1.0f));
    }
    if (supportHandFree)
    {
        m_supportRejoin = 0.0f;
        m_rejoinAt = glm::vec3(glm::inverse(chestNow) * glm::vec4(m_hands[static_cast<size_t>(kLeft)].position, 1.0f));
    }
    else
    {
        m_reloadHandValid = false;
        if (m_supportRejoin < 1.0f)
        {
            m_supportRejoin = std::min(m_supportRejoin + dt / kSupportReturnSeconds, 1.0f);
        }
        m_rejoinTurn = std::min(m_rejoinTurn + dt / kSupportTurnSeconds, 1.0f);
    }

    if (supportHandFree && m_reloadRunning)
    {
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[kLeft]);
        const glm::vec3 magazineWorld =
            m_weaponTransform.position + rotation * m_weaponVisual.magazineSeated;
        glm::vec3 target = magazineWorld + weaponRight * -0.03f;

        // Between letting the old magazine go and bringing the new one up
        const float fetch = glm::smoothstep(0.26f, 0.42f, m_reloadPlay) *
                            (1.0f - glm::smoothstep(0.52f, 0.66f, m_reloadPlay));
        if (fetch > 0.001f)
        {
            // Standing, the belt is a third of a body height below the eye
            const float drop = glm::mix(0.34f, 0.05f, flatness);
            const float across = glm::mix(0.11f, 0.24f, flatness);
            const float ahead = glm::mix(0.05f, -0.06f, flatness);
            const glm::vec3 belt = view.eyePosition - carryUp * (m_rig.height * drop) -
                                   carryRight * (m_rig.height * across) +
                                   carryForward * (m_rig.height * ahead);
            target = glm::mix(target, belt, fetch);
        }

        {
            constexpr float kWristClearance = 0.06f;
            const float floorY = view.renderPosition.y + kWristClearance;
            target.y = std::max(target.y, floorY);
        }

        FootState& hand = m_hands[static_cast<size_t>(kLeft)];
        // Smoothed in the carry frame
        const auto intoFrame = [&](const glm::vec3& at)
        {
            const glm::vec3 local = at - view.eyePosition;
            return glm::vec3(glm::dot(local, carryRight), glm::dot(local, carryUp),
                             glm::dot(local, carryForward));
        };
        const glm::vec3 wantedLocal = intoFrame(target);
        if (!m_reloadHandValid)
        {
            m_reloadHandLocal = intoFrame(hand.position);
            m_reloadHandValid = true;
        }
        m_reloadHandLocal =
            SmoothTowards(m_reloadHandLocal, wantedLocal, m_config.weaponHandSmoothing, dt);
        hand.position = view.eyePosition + carryRight * m_reloadHandLocal.x +
                        carryUp * m_reloadHandLocal.y + carryForward * m_reloadHandLocal.z;
        hand.position.y = std::max(hand.position.y, view.renderPosition.y + 0.06f);
        m_crawlHandRelease = hand.position - shoulder;
        m_rejoinAt = glm::vec3(glm::inverse(chestNow) * glm::vec4(hand.position, 1.0f));

        // Where the elbow goes while the magazine is being changed
        const glm::vec3 bodyFacing{std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw)};
        const glm::vec3 bodyRight{std::cos(m_bodyYaw), 0.0f, std::sin(m_bodyYaw)};
        const glm::vec3 uprightPole = -carryUp * 1.0f - carryRight * 0.9f - carryForward * 0.25f;
        const glm::vec3 flatPole = -bodyFacing * 0.6f - bodyRight * 0.8f + glm::vec3(0.0f, 0.4f, 0.0f);
        const glm::vec3 poleWanted = glm::mix(uprightPole, flatPole, flatness);
        const glm::vec3 elbowPole =
            glm::length(poleWanted) > 1e-4f ? glm::normalize(poleWanted) : uprightPole;
        const TwoBoneIKResult ik = SolveTwoBoneIK(shoulder, hand.position, elbowPole,
                                                  m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 hinge =
            glm::cross(ik.jointPosition - shoulder, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[kLeft],
                         SegmentFrame(m_rig.upperArm[kLeft], shoulder, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[kLeft],
                         SegmentFrame(m_rig.lowerArm[kLeft], ik.jointPosition, ik.endPosition, hinge));
        // On along the forearm, the palm turned to the magazine and to the belt as it goes
        {
            const glm::vec3 forearm = glm::normalize(ik.endPosition - ik.jointPosition + glm::vec3(1e-6f));
            const glm::vec3 toMagazine = magazineWorld - ik.endPosition;
            glm::vec3 palm = glm::mix(glm::length(toMagazine) > 1e-3f ? glm::normalize(toMagazine) : carryRight, carryRight, fetch);
            palm -= forearm * glm::dot(palm, forearm);
            palm = glm::length(palm) > 1e-3f ? glm::normalize(palm) : carryRight;
            const glm::mat4 reloadFrame = HandFrame(ik.endPosition, forearm, palm, kLeft);
            m_pose.SetGlobal(m_skeleton, m_rig.hand[kLeft], reloadFrame);
            m_rejoinFrom = glm::inverse(rotation) * glm::normalize(glm::quat_cast(glm::mat3(reloadFrame)));
            m_rejoinTurn = 0.0f;
            m_palmFace[static_cast<size_t>(kLeft)] = palm;
        }
    }

    for (int side = firstSide; side < 2; ++side)
    {
        if (side == kLeft && supportHandFree)
        {
            continue;
        }
        glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        const float sideSign = side == kLeft ? -1.0f : 1.0f;

        FootState& hand = m_hands[static_cast<size_t>(side)];
        // Placed, not smoothed
        glm::vec3 wanted = wristFor(gripPoints[side], shoulder);
        // The support hand by its own frame: where the palm presses, the way the hand runs and the way the palm faces
        const bool longGun = m_weaponVisual.supportGrip.z - m_weaponVisual.triggerGrip.z > 0.08f;
        const bool framed = side == kLeft || m_weaponVisual.gripWide > 0.0f;
        glm::vec3 handAlong{0.0f, 1.0f, 0.0f};
        glm::vec3 palm{1.0f, 0.0f, 0.0f};
        // On the handguard still, however a clip has it, until the clip takes it away
        const float onGun = handAuthored[side] ? 1.0f - glm::smoothstep(0.0f, 0.05f, glm::length(handShift[side] - (side == kLeft ? rotation * pumpShift : glm::vec3(0.0f)))) : 1.0f;
        m_handAway[static_cast<size_t>(side)] = 1.0f - onGun;
        if (framed)
        {
            glm::vec3 contact;
            if (side == kRight)
            {
                // Round the grip from its right, the web of the thumb behind it
                const float in = longGun ? cv_gripIn.Get() : cv_pistolIn.Get();
                const float back = longGun ? cv_gripBack.Get() : cv_pistolBack.Get();
                const float low = longGun ? cv_gripLow.Get() : cv_pistolLow.Get();
                const float down = longGun ? cv_gripDown.Get() : cv_pistolDown.Get();
                contact = m_weaponTransform.position + rotation * glm::vec3(-m_weaponVisual.gripWide * 0.5f - cv_gripOut.Get(), m_weaponVisual.triggerGrip.y - low,
                                                                            m_weaponVisual.triggerGrip.z - back);
                handAlong = glm::normalize(barrel - weaponUp * down - weaponRight * in);
                palm = glm::normalize(-weaponRight - barrel * in);
            }
            else if (longGun)
            {
                // Under the handguard, the fingers across it and up its far side, the thumb along the near side
                contact = m_weaponTransform.position + rotation * m_weaponVisual.supportUnder - weaponUp * cv_supportDown.Get() + weaponRight * cv_supportRight.Get();
                palm = glm::normalize(weaponUp + weaponRight * cv_supportRoll.Get());
                handAlong = glm::normalize(barrel * cv_supportForward.Get() + weaponRight * cv_supportAcross.Get());
            }
            else
            {
                // Against the grip's open side, the fingers round the front of the firing hand
                contact = m_weaponTransform.position + rotation * glm::vec3(m_weaponVisual.gripWide * 0.5f + cv_cupOut.Get(), m_weaponVisual.triggerGrip.y - cv_cupLow.Get(),
                                                                            m_weaponVisual.triggerGrip.z + cv_cupAhead.Get());
                handAlong = glm::normalize(barrel * cv_cupForward.Get() - weaponUp * cv_cupDown.Get() + weaponRight * cv_cupAcross.Get());
                palm = glm::normalize(weaponRight * cv_cupForward.Get() - barrel * cv_cupAcross.Get());
            }
            if (handAuthored[side])
            {
                const glm::quat worldTurn = rotation * handTurn[side] * glm::inverse(rotation);
                contact += handShift[side];
                handAlong = glm::normalize(worldTurn * handAlong);
                palm = glm::normalize(worldTurn * palm);
            }
            // Its palm against what it has hold of
            {
                float onto = 0.0f;
                const GunShape* part = m_handAway[static_cast<size_t>(side)] > 0.5f ? GunPartAt(contact, 0.045f, m_fingerFit[static_cast<size_t>(side)].on) : nullptr;
                if (part != nullptr)
                {
                    const glm::mat4 into = glm::inverse(m_weaponPartTransforms[static_cast<size_t>(part->part)].Matrix());
                    for (float far = -0.03f; far <= 0.06f; far += 0.003f)
                    {
                        if (part->shape.Inside(glm::vec3(into * glm::vec4(contact + palm * far, 1.0f))))
                        {
                            onto = far;
                            break;
                        }
                    }
                }
                float& shown = m_palmOnto[static_cast<size_t>(side)];
                shown += (onto - shown) * std::min(dt * 14.0f, 1.0f);
                contact += palm * shown;
            }
            const auto wristAt = [&](const glm::vec3& at) { return at - handAlong * cv_palmFromWrist.Get() - palm * cv_palmUnderBone.Get(); };
            gripPoints[side] = contact;
            wanted = wristAt(contact);
            if (side == kLeft)
            {
                m_debugContact = contact;
            }
        }
        if (side == kLeft && m_supportRejoin < 1.0f)
        {
            wanted = glm::mix(glm::vec3(chestNow * glm::vec4(m_rejoinAt, 1.0f)), wanted, glm::smoothstep(0.0f, 1.0f, m_supportRejoin));
        }
        // Forward from the shoulder, as far as the hand on the weapon needs
        {
            const glm::vec3 out = wanted - shoulder;
            const float distance = glm::length(out);
            const float shift = std::min(std::clamp(distance - armSpan, 0.0f, side == kLeft ? kSupportReach : kShoulderReach), std::max(distance - 1e-3f, 0.0f));
            if (shift > 0.0f)
            {
                shoulder += out * (shift / distance);
                glm::mat4 moved = m_pose.Global(m_rig.shoulder[side]);
                moved[3] = glm::vec4(shoulder, 1.0f);
                m_pose.SetGlobal(m_skeleton, m_rig.shoulder[side], moved);
            }
        }
        hand.position = wanted;
        // A clip can send a hand to a pouch on the belt
        if (handAuthored[side])
        {
            hand.position.y = std::max(hand.position.y, view.renderPosition.y + 0.06f);
        }
        // Never further out than the arm goes
        {
            const glm::vec3 toWrist = hand.position - shoulder;
            const float outTo = glm::length(toWrist);
            if (outTo > armSpan && outTo > 1e-4f)
            {
                hand.position = shoulder + toWrist * (armSpan / outTo);
            }
        }
        hand.planted = true;

        // Elbows drop and swing outwards, away from the ribs, and back past them looking down
        const float down = glm::smoothstep(0.15f, 0.9f, -view.pitch) * (1.0f - flatness);
        const glm::vec3 behind = glm::vec3(-std::sin(view.yaw), -0.35f, std::cos(view.yaw)) + carryRight * (sideSign * 0.25f);
        glm::vec3 elbowPole = glm::normalize(glm::mix(
            glm::normalize(-carryUp + carryRight * (sideSign * (0.85f - 0.45f * aim)) - carryForward * 0.35f), glm::normalize(behind), down));
        if (framed)
        {
            elbowPole = BehindHand(elbowPole, handAlong, hand.position - shoulder);
        }
        const TwoBoneIKResult ik = SolveTwoBoneIK(shoulder, hand.position, elbowPole,
                                                  m_rig.upperArmLength, m_rig.lowerArmLength);

        const glm::vec3 hinge =
            glm::cross(ik.jointPosition - shoulder, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side],
                         SegmentFrame(m_rig.upperArm[side], shoulder, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side],
                         SegmentFrame(m_rig.lowerArm[side], ik.jointPosition, ik.endPosition, hinge));
        glm::mat4 handFrame;
        if (framed)
        {
            handFrame = HandFrame(ik.endPosition, handAlong, palm, side);
            // Turned back onto the weapon from how the reload left it
            if (side == kLeft && m_rejoinTurn < 1.0f)
            {
                const float back = glm::smoothstep(0.0f, 1.0f, m_rejoinTurn);
                const glm::quat to = glm::normalize(glm::quat_cast(glm::mat3(handFrame)));
                const glm::mat4 turned = glm::mat4_cast(glm::slerp(glm::normalize(rotation * m_rejoinFrom), to, back));
                handFrame = glm::mat4(turned[0], turned[1], turned[2], handFrame[3]);
            }
            m_palmFace[static_cast<size_t>(side)] = glm::vec3(handFrame[0]) * (side == kLeft ? 1.0f : -1.0f);
        }
        else
        {
            // The hand takes its roll from the weapon
            const glm::vec3 fingers = gripPoints[side];
            handFrame = SegmentFrame(m_rig.hand[side], ik.endPosition, fingers, weaponRoll(fingers - ik.endPosition));
        }
        if (handAuthored[side] && !framed)
        {
            // The clip's turn of the wrist
            const glm::quat worldTurn = rotation * handTurn[side] * glm::inverse(rotation);
            handFrame = glm::translate(glm::mat4(1.0f), ik.endPosition) * glm::mat4_cast(worldTurn) *
                        glm::translate(glm::mat4(1.0f), -ik.endPosition) * handFrame;
        }
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], handFrame);
        // The palm on the weapon, or turned with the wrist by a clip
        if (!framed)
        {
            const float sure = side == kLeft && !handAuthored[side] ? glm::smoothstep(0.0f, 1.0f, m_supportRejoin) : 1.0f;
            glm::vec3 palmFace = glm::normalize(side == kRight ? -weaponRight : weaponUp + weaponRight * 0.45f);
            if (handAuthored[side])
            {
                palmFace = (rotation * handTurn[side] * glm::inverse(rotation)) * palmFace;
            }
            m_palmFace[static_cast<size_t>(side)] = palmFace * sure;
        }
    }

    return true;
}

void PlayerBody::UpdateRack()
{
    int slots = 0;
    glm::vec3 last{0.0f};
    for (const WeaponVisual::Part& part : m_weaponVisual.parts)
    {
        if (part.name.rfind("rack_", 0) == 0)
        {
            const int slot = std::atoi(part.name.c_str() + 5);
            if (slot > slots)
            {
                slots = slot;
                last = glm::vec3(part.rest[3]);
            }
        }
    }
    if (m_rack < 0 || !m_reloadRunning || m_weaponPose.draw < 0.02f)
    {
        m_rack = std::clamp(m_weaponPose.side, 0, slots);
    }
    if (slots == 0 || !m_reloadRunning)
    {
        m_feedLast = 1.0f;
        return;
    }
    // Another round begun
    if (m_reloadPlay < m_feedLast)
    {
        m_rackTaken = false;
        m_fromPouch = m_rack <= 0;
        m_rackReach = glm::vec3(0.0f);
        for (const WeaponVisual::Part& part : m_weaponVisual.parts)
        {
            if (part.name == "rack_" + std::to_string(m_rack))
            {
                m_rackReach = glm::vec3(part.rest[3]) - last;
            }
        }
    }
    m_feedLast = m_reloadPlay;
    const AnimationClip* clip = m_weaponVisual.asset != nullptr ? m_weaponVisual.asset->FindClip(m_weaponPose.reloadEmpty ? "reload_empty" : "reload") : nullptr;
    if (clip != nullptr && !m_rackTaken && !m_fromPouch && m_reloadPlay * clip->duration >= ShownFrom(*clip, "shell"))
    {
        m_rackTaken = true;
        --m_rack;
    }
}

void PlayerBody::UpdateClimbFades(const PlayerState& state, float dt)
{
    // Climbing takes both hands, whatever is in them
    // Once what was in them has been put away
    const bool empty = !m_hasWeapon && !m_hasHeldItem;
    const float mantleTarget = state.mantling && (empty || m_mantleFade > 0.0f) ? 1.0f : 0.0f;
    const float fadeStep = dt / std::max(m_config.mantleArmFadeSeconds, 0.01f);
    m_mantleFade = mantleTarget > m_mantleFade ? std::min(m_mantleFade + fadeStep * 3.0f, 1.0f)
                                               : std::max(m_mantleFade - fadeStep, 0.0f);
    // A ladder the same way
    const bool onLadder = state.climbing && glm::length(state.ladderOut) > 0.5f && (empty || m_ladderFade > 0.0f);
    m_ladderFade = onLadder ? std::min(m_ladderFade + fadeStep * 3.0f, 1.0f) : std::max(m_ladderFade - fadeStep, 0.0f);
}

PlayerBody::ArmPlace PlayerBody::ArmPlace::In(const glm::mat4& frame) const
{
    const glm::quat turn = glm::normalize(glm::quat_cast(glm::mat3(frame)));
    const auto at = [&](const glm::vec3& point) { return glm::vec3(frame * glm::vec4(point, 1.0f)); };
    return {at(shoulder), at(elbow), at(wrist), turn * upper, turn * lower, turn * hand};
}

PlayerBody::ArmPlace PlayerBody::ArmNow(int side) const
{
    const glm::mat4& upper = m_pose.Global(m_rig.upperArm[side]);
    const glm::mat4& lower = m_pose.Global(m_rig.lowerArm[side]);
    const glm::mat4& hand = m_pose.Global(m_rig.hand[side]);
    const auto turnOf = [](const glm::mat4& frame) { return glm::normalize(glm::quat_cast(glm::mat3(frame))); };
    return {glm::vec3(upper[3]), glm::vec3(lower[3]), glm::vec3(hand[3]), turnOf(upper), turnOf(lower), turnOf(hand)};
}

void PlayerBody::PlaceArm(int side, const ArmPlace& from, const ArmPlace& to, float share)
{
    const glm::vec3 shoulder = glm::mix(from.shoulder, to.shoulder, share);
    glm::vec3 wrist = glm::mix(from.wrist, to.wrist, share);
    const float reach = (m_rig.upperArmLength + m_rig.lowerArmLength) * 0.995f;
    if (const float out = glm::distance(wrist, shoulder); out > reach)
    {
        wrist = shoulder + (wrist - shoulder) * (reach / out);
    }
    // The way each has its elbow out from the line of the arm
    const auto bend = [](const ArmPlace& arm)
    {
        const glm::vec3 line = glm::normalize(arm.wrist - arm.shoulder + glm::vec3(1e-6f));
        const glm::vec3 off = arm.elbow - arm.shoulder;
        return off - line * glm::dot(off, line);
    };
    const glm::vec3 pole = glm::mix(bend(from), bend(to), share);
    const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, wrist, glm::length(pole) > 1e-4f ? glm::normalize(pole) : glm::vec3(0.0f, -1.0f, 0.0f), m_rig.upperArmLength,
                                               m_rig.lowerArmLength);
    // Each bone's roll eased from the one to the other, then laid along where it now runs
    const auto along = [&](const glm::quat& a, const glm::quat& b, const glm::vec3& way)
    {
        const glm::quat turn = glm::normalize(glm::slerp(a, b, share));
        return glm::normalize(glm::rotation(glm::normalize(turn * glm::vec3(0.0f, 1.0f, 0.0f)), glm::normalize(way + glm::vec3(1e-6f))) * turn);
    };
    const auto frame = [](const glm::vec3& at, const glm::quat& turn) { return glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn); };
    m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], frame(shoulder, along(from.upper, to.upper, arm.jointPosition - shoulder)));
    m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], frame(arm.jointPosition, along(from.lower, to.lower, arm.endPosition - arm.jointPosition)));
    m_pose.SetGlobal(m_skeleton, m_rig.hand[side], frame(arm.endPosition, glm::normalize(glm::slerp(from.hand, to.hand, share))));
}

void PlayerBody::SeamArms(bool free, bool swimming, float dt)
{
    const int carrying = m_hasWeapon ? -2 : m_hasHeldItem ? 1 + m_carried : 0;
    if (carrying != m_carriedWas && m_carriedWas != -1)
    {
        m_armFrom = m_armPosed;
        m_armSeam = 0.0f;
    }
    m_carriedWas = carrying;
    // A weapon comes up with its own hands on it
    m_armSeam = free && (!m_hasWeapon || swimming) ? std::min(m_armSeam + dt / (swimming && m_hasWeapon ? kArmDipSeconds : kArmSeamSeconds), 1.0f) : 1.0f;
    const float share = glm::smoothstep(0.0f, 1.0f, m_armSeam);
    const glm::mat4 chest = m_pose.Global(m_rig.chest);
    const glm::mat4 holdingHand = m_pose.Global(m_rig.hand[kRight]);
    // Both read before either is moved: moving one poses every bone after it again
    const std::array<ArmPlace, 2> wanted{ArmNow(kLeft), ArmNow(kRight)};
    // Hands out in front of the eye, with no weight: down out of sight first, and up again with what they hold
    const bool dips = swimming && (m_hasWeapon || m_hasHeldItem);
    const float down = m_hasWeapon ? 1.0f : kArmDipSeconds / kArmSeamSeconds;
    const float raised = glm::smoothstep(down, 1.0f, m_armSeam);
    const glm::vec3 under = glm::vec3(chest * glm::vec4(0.0f, -0.42f, 0.12f, 0.0f));
    if (m_armSeam < 1.0f && dips)
    {
        const bool falling = m_armSeam < down;
        for (int side = 0; side < 2; ++side)
        {
            const ArmPlace held = wanted[static_cast<size_t>(side)];
            const ArmPlace from = falling ? m_armFrom[static_cast<size_t>(side)].In(chest) : held;
            ArmPlace low = from;
            low.wrist += under;
            low.elbow += under * 0.5f;
            PlaceArm(side, from, low, falling ? glm::smoothstep(0.0f, down, m_armSeam) : 1.0f - raised);
        }
    }
    else if (m_armSeam < 1.0f)
    {
        for (int side = 0; side < 2; ++side)
        {
            PlaceArm(side, m_armFrom[static_cast<size_t>(side)].In(chest), wanted[static_cast<size_t>(side)], share);
        }
    }
    const glm::mat4 toChest = glm::inverse(chest);
    for (int side = 0; side < 2; ++side)
    {
        m_armPosed[static_cast<size_t>(side)] = (m_armSeam < 1.0f ? ArmNow(side) : wanted[static_cast<size_t>(side)]).In(toChest);
    }
    if (m_armSeam >= 1.0f)
    {
        return;
    }
    // What is held stays in the hand as it is shown; what takes both comes up between them
    if (dips)
    {
        if (m_hasHeldItem && !m_hasWeapon)
        {
            m_heldItemTransform.position += under * (1.0f - raised) * (m_armSeam < down ? 2.0f : 1.0f);
        }
    }
    else if (m_hasHeldItem && !m_hasWeapon && m_itemHold.support)
    {
        m_heldItemTransform.position.y -= 0.45f * (1.0f - share);
    }
    else if (m_hasHeldItem && !m_hasWeapon)
    {
        const glm::mat4 moved = m_pose.Global(m_rig.hand[kRight]) * glm::inverse(holdingHand);
        m_heldItemTransform.position = glm::vec3(moved * glm::vec4(m_heldItemTransform.position, 1.0f));
        m_heldItemTransform.rotation = glm::normalize(glm::quat_cast(glm::mat3(moved)) * m_heldItemTransform.rotation);
    }
}

void PlayerBody::UpdateArms(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics,
                            float dt)
{
    // A weapon takes the arms over
    const bool holding = m_hasWeapon;
    // Swimming, a hand with nothing in it goes on as UpdateSwim put it
    if (!state.swimming)
    {
        m_palmFace = {glm::vec3(0.0f), glm::vec3(0.0f)};
    }

    if (m_weaponPose.reloading && holding)
    {
        m_reloadPlay = glm::clamp(m_weaponPose.reload, 0.0f, 1.0f);
        m_reloadRunning = true;
    }
    else if (m_reloadRunning)
    {
        m_reloadPlay += dt / std::max(m_config.reloadFollowThrough, 0.05f);
        // Broken off, the rest of it is not played: the hands come back from where they are
        if (m_reloadPlay >= 1.0f || m_reloadPlay < 0.9f || !holding)
        {
            m_reloadPlay = 1.0f;
            m_reloadRunning = false;
        }
    }

    // Whether the reload has borrowed the arm a crawl would otherwise be using
    const bool reloadHasCrawlArm = holding && m_reloadRunning;
    m_crawlHandReturn = reloadHasCrawlArm
                            ? 0.0f
                            : std::min(m_crawlHandReturn + dt / kCrawlReturnSeconds, 1.0f);

    // Not while reloading with a weapon in hand
    if (m_flatness >= 0.02f && !reloadHasCrawlArm && !state.swimming)
    {
        // Starting from where the hands are now
        if (!m_crawlArmsOn)
        {
            for (int side = 0; side < 2; ++side)
            {
                m_hands[static_cast<size_t>(side)].position = m_pose.GlobalPosition(m_rig.hand[side]);
            }
        }
        m_crawlArmsOn = true;
        if (holding && m_flatness <= 0.5f && m_supportRejoin >= 1.0f)
        {
            // Still on the weapon: it goes to the floor from there
            m_crawlHandReturn = 0.0f;
        }
        UpdateCrawlArms(state, view, physics, dt, holding);
    }
    else
    {
        m_crawlArmsOn = false;
    }
    if (holding)
    {
        UpdateWeaponHold(state, view, physics, dt);
    }
    else if (m_hasHeldItem)
    {
        UpdateHeldItem(state, view, physics, dt);
    }

    if (holding && m_flatness <= 0.5f && !m_reloadRunning)
    {
        m_crawlHandRelease = m_pose.GlobalPosition(m_rig.hand[kLeft]) - m_pose.GlobalPosition(m_rig.shoulder[kLeft]);
    }

    SeamArms(m_mantleFade <= 0.001f && m_ladderFade <= 0.001f, state.swimming, dt);
    UpdateReach(view, dt);

    // Last, and blended over whatever the arms were already doing
    const float climbing = std::max(m_mantleFade, m_ladderFade);
    for (glm::vec3& palm : m_palmFace)
    {
        palm *= 1.0f - std::clamp(climbing, 0.0f, 1.0f);
    }
    if (m_mantleFade > 0.001f)
    {
        UpdateMantleArms(state, m_mantleFade);
    }
    if (m_ladderFade > 0.001f)
    {
        UpdateLadderArms(state, m_ladderFade);
    }
}

void PlayerBody::SetHeldItem(Scene& scene, MeshLibrary& meshes, const std::string& name, const std::vector<ItemPart>& parts)
{
    ClearHeldItem(scene);
    m_heldShape.Clear();
    for (size_t i = 0; i < parts.size(); ++i)
    {
        m_heldShape.Add(parts[i].mesh, glm::mat4(1.0f));
        Material held = parts[i].material;
        held.weathering = 0.0f;
        const Entity entity = scene.CreateMeshEntity("held_" + name, Transform{}, meshes.Upload(parts[i].mesh, "held_" + name + "_" + std::to_string(i)), held);
        if (MeshRenderer* renderer = scene.GetMeshRenderer(entity))
        {
            renderer->blocksSky = false;
        }
        m_heldItemParts.push_back(entity);
        m_heldItemPieces.push_back({parts[i].moves, parts[i].pivot, parts[i].glows});
    }
    m_heldShape.Close();
    m_fingerFit = {};
    m_hasHeldItem = true;
    m_itemFresh = true;
    ++m_carried;
    m_itemPose = m_itemPoseTo = {};
    m_itemSeam = 1.0f;
}

void PlayerBody::SetHeldItemPose(ItemPose pose)
{
    if (m_itemFresh)
    {
        m_itemPose = pose;
    }
    else if (pose.move != m_itemPoseTo.move)
    {
        m_itemPoseFrom = m_itemPose;
        m_itemSeam = 0.0f;
    }
    m_itemPoseTo = std::move(pose);
}

MeshRenderer* PlayerBody::HeldItemRenderer(Scene& scene)
{
    return m_heldItemParts.empty() ? nullptr : scene.GetMeshRenderer(m_heldItemParts.front());
}

void PlayerBody::SetHeldItemGlow(Scene& scene, const glm::vec3& emissive)
{
    for (size_t i = 0; i < m_heldItemParts.size(); ++i)
    {
        if (MeshRenderer* renderer = m_heldItemPieces[i].glows ? scene.GetMeshRenderer(m_heldItemParts[i]) : nullptr)
        {
            renderer->material.emissive = emissive;
        }
    }
}

void PlayerBody::ClearHeldItem(Scene& scene)
{
    for (const Entity part : m_heldItemParts)
    {
        scene.Destroy(part);
    }
    m_heldItemParts.clear();
    m_heldItemPieces.clear();
    m_hasHeldItem = false;
}

// Both hands on what is carried
void PlayerBody::ReachTo(const glm::vec3& at, const glm::vec3& into, WorkGrip grip, float hold)
{
    // The hand with nothing in it
    const bool busy = m_hasWeapon || m_hasHeldItem;
    ReachWith(busy ? kLeft : kRight, at, into, grip, hold);
}

void PlayerBody::ReachWith(int side, const glm::vec3& at, const glm::vec3& into, WorkGrip grip, float hold)
{
    Reach& reach = m_reach[static_cast<size_t>(side)];
    reach.at = at;
    reach.into = glm::length(into) > 1e-4f ? glm::normalize(into) : glm::vec3(0.0f, 0.0f, -1.0f);
    reach.grip = grip;
    reach.asked = true;
    reach.round = nullptr;
    reach.axis = glm::vec3(0.0f);
    reach.roll = 0.0f;
    // Its way there on top
    reach.hold = std::max(reach.hold, hold + (1.0f - reach.out) * kReachOutSeconds);
}

void PlayerBody::ReachAlong(int side, const glm::vec3& axis)
{
    m_reach[static_cast<size_t>(side)].axis = axis;
}

void PlayerBody::ReachRoll(int side, float radians)
{
    m_reach[static_cast<size_t>(side)].roll = radians;
}

PlayerBody::Doing PlayerBody::HandsDoing() const
{
    Doing doing;
    if (m_hasWeapon)
    {
        doing.any = m_weaponPose.reloading || m_weaponPose.draw < 1.0f || m_weaponPose.holster < 1.0f || m_weaponPose.cycle < 1.0f;
        if (doing.any)
        {
            doing.shift = m_seamShown.shift;
            doing.turn = glm::degrees(glm::eulerAngles(m_seamShown.turn));
            // Whichever of them has gone furthest
            doing.hand = glm::length(m_seamShown.hand[kLeft]) > glm::length(m_seamShown.hand[kRight]) ? m_seamShown.hand[kLeft] : m_seamShown.hand[kRight];
        }
    }
    else if (m_hasHeldItem)
    {
        doing.any = glm::length(m_itemPose.offset) + glm::length(m_itemPose.turn) * 0.01f + m_itemPose.left > 0.01f;
        doing.shift = m_itemPose.offset;
        doing.turn = m_itemPose.turn;
        doing.hand = m_itemPose.leftAt * m_itemPose.left;
    }
    return doing;
}

void PlayerBody::ReachRound(int side, std::shared_ptr<const SolidShape> shape, const glm::mat4& placed)
{
    Reach& reach = m_reach[static_cast<size_t>(side)];
    reach.round = shape != nullptr && !shape->Empty() ? std::move(shape) : nullptr;
    reach.roundAt = placed;
}

void PlayerBody::UpdateReach(const PlayerView& view, float dt)
{
    const glm::vec3 right{std::cos(view.yaw), 0.0f, std::sin(view.yaw)};
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    for (int side = 0; side < 2; ++side)
    {
        Reach& reach = m_reach[static_cast<size_t>(side)];
        const bool free = !(m_hasWeapon && m_reloadRunning) && m_mantleFade <= 0.001f && m_ladderFade <= 0.001f;
        // However long a frame is, a hand still asked for stays out
        reach.hold = !free ? 0.0f : reach.asked ? std::max(reach.hold - dt, 0.001f) : reach.hold - dt;
        reach.asked = false;
        const bool on = reach.hold > 0.0f;
        const bool round = reach.grip == WorkGrip::Fist && glm::length(reach.axis) > 0.5f;
        reach.off = std::clamp(reach.off + (on || !round ? -dt : dt) / 0.12f, 0.0f, 1.0f);
        reach.out = std::clamp(reach.out + (on ? dt / kReachOutSeconds : round && reach.off < 0.7f ? 0.0f : -dt / kReachBackSeconds), 0.0f, 1.0f);
        if (reach.out <= 0.0f)
        {
            reach.off = 0.0f;
            reach.hold = 0.0f;
            reach.slid = 0.0f;
            continue;
        }
        const float weight = glm::smoothstep(0.0f, 1.0f, reach.out);
        const glm::vec3 inward = right * (side == kLeft ? 1.0f : -1.0f);
        glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        // Where the palm goes, the way the hand runs and the way it faces
        glm::vec3 along;
        glm::vec3 palm;
        glm::vec3 contact;
        // Turned no further than its wrist bends, `ahead` and `under` the palm to what it is on
        // A bar end on to the arm is taken with the wrist cocked over
        const float bend = glm::radians(round && std::abs(glm::dot(reach.axis, glm::normalize(reach.at - shoulder))) > 0.6f ? 58.0f : 36.0f);
        const auto withinBend = [&](float ahead, float under)
        {
            for (int step = 0; step < 3; ++step)
            {
                const glm::vec3 wrist = reach.at - palm * (under + cv_palmUnderBone.Get()) - along * (cv_palmFromWrist.Get() + ahead);
                const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, wrist, glm::normalize(-up - inward * 0.7f), m_rig.upperArmLength, m_rig.lowerArmLength);
                const glm::vec3 fore = glm::normalize(arm.endPosition - arm.jointPosition + glm::vec3(1e-6f));
                const float bent = std::acos(std::clamp(glm::dot(fore, along), -1.0f, 1.0f));
                const glm::vec3 about = glm::cross(along, fore);
                if (bent <= bend || glm::length(about) < 1e-4f)
                {
                    break;
                }
                const glm::quat eased = glm::angleAxis(bent - bend, glm::normalize(about));
                along = eased * along;
                palm = eased * palm;
            }
        };
        // Its fingers' own tips on it, or by rule with no suit read
        const auto tipOn = [&](const glm::vec3& tip, float ahead, float under)
        {
            return glm::length(tip) < 0.05f ? reach.at - along * ahead - palm * under
                                            : reach.at - glm::mat3(HandFrame(glm::vec3(0.0f), along, palm, side)) * tip + along * cv_palmFromWrist.Get() + palm * cv_palmUnderBone.Get();
        };
        if (reach.grip == WorkGrip::Point)
        {
            along = glm::normalize(reach.into + inward * 0.25f + up * 0.12f);
            palm = glm::normalize(-up * 0.8f + inward * 0.6f);
            palm = glm::normalize(palm - along * glm::dot(palm, along));
            withinBend(cv_pointReach.Get(), cv_pointUnder.Get());
            contact = tipOn(m_pointTip[static_cast<size_t>(side)], cv_pointReach.Get(), cv_pointUnder.Get());
        }
        else if (reach.grip == WorkGrip::Fist)
        {
            along = glm::normalize(up * 0.75f + reach.into * 0.5f + inward * 0.35f);
            palm = glm::normalize(reach.into - along * glm::dot(reach.into, along));
            // Across a bar, the fingers round it
            if (const glm::vec3 onto = reach.into - reach.axis * glm::dot(reach.into, reach.axis); glm::length(reach.axis) > 0.5f && glm::length(onto) > 0.05f)
            {
                palm = glm::normalize(onto);
                const glm::vec3 over = glm::cross(reach.axis, palm);
                along = glm::dot(over, glm::normalize(reach.at - shoulder) + inward * 0.6f + up * 0.2f) < 0.0f ? -over : over;
            }
            contact = reach.at - palm * cv_fistRound.Get();
            if (round)
            {
                // In the fingers rather than the heel of the hand
                withinBend(0.03f, cv_fistRound.Get());
                contact = reach.at - palm * (cv_fistRound.Get() + 0.04f * reach.off) - along * (0.03f + 0.07f * reach.off);
            }
        }
        else if (reach.grip == WorkGrip::Side)
        {
            palm = reach.into;
            along = glm::normalize(reach.at - shoulder) * 0.6f + up * 0.7f;
            along = glm::normalize(along - palm * glm::dot(palm, along));
            const FingerFit& fit = m_fingerFit[static_cast<size_t>(side)];
            if (fit.weight > 0.0f && fit.touch[0][0] <= kFingerOpenest)
            {
                reach.slid = std::min(reach.slid + dt * 0.2f, 0.055f);
            }
            contact = reach.at - palm * 0.01f + glm::cross(along, palm) * (side == kLeft ? -reach.slid : reach.slid);
        }
        else
        {
            along = glm::normalize(glm::normalize(reach.at - shoulder + up * 0.15f) + inward * 0.3f - up * 0.15f);
            palm = glm::normalize(-up * 0.7f + inward * 0.7f);
            palm = glm::normalize(palm - along * glm::dot(palm, along));
            palm = glm::angleAxis(reach.roll, along) * palm;
            withinBend(cv_pinchReach.Get(), cv_pinchUnder.Get());
            contact = tipOn(m_pinchTip[static_cast<size_t>(side)], cv_pinchReach.Get(), cv_pinchUnder.Get());
        }
        const glm::mat4 before = m_pose.Global(m_rig.hand[side]);
        const glm::mat4 there = HandFrame(contact - along * cv_palmFromWrist.Get() - palm * cv_palmUnderBone.Get(), along, palm, side);
        glm::vec3 wrist = glm::mix(glm::vec3(before[3]), glm::vec3(there[3]), weight);
        const float longest = (m_rig.upperArmLength + m_rig.lowerArmLength) * 0.96f;
        // The shoulder comes forward for the last of it
        if (const float beyond = glm::length(wrist - shoulder) - longest; beyond > 0.0f)
        {
            shoulder += glm::normalize(wrist - shoulder) * std::min(beyond, 0.13f);
        }
        if (const float away = glm::length(wrist - shoulder); away > longest)
        {
            wrist = shoulder + (wrist - shoulder) * (longest / away);
        }
        const glm::quat turn = glm::slerp(glm::normalize(glm::quat_cast(glm::mat3(before))), glm::normalize(glm::quat_cast(glm::mat3(there))), weight);
        const glm::vec3 pole = BehindHand(glm::normalize(-up - inward * 0.7f - reach.into * 0.3f), turn * up, wrist - shoulder);
        // From the bend it had
        const glm::vec3 elbowNow = m_pose.GlobalPosition(m_rig.lowerArm[side]) - (shoulder + wrist) * 0.5f;
        const glm::vec3 bendTo = glm::normalize(glm::mix(glm::length(elbowNow) > 1e-3f ? glm::normalize(elbowNow) : pole, pole, weight) + glm::vec3(1e-6f));
        const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, wrist, bendTo, m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 hinge = glm::cross(arm.jointPosition - shoulder, arm.endPosition - arm.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], SegmentFrame(m_rig.upperArm[side], shoulder, arm.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], SegmentFrame(m_rig.lowerArm[side], arm.jointPosition, arm.endPosition, hinge));
        // A wrist bends only so far
        const glm::vec3 fore = glm::normalize(arm.endPosition - arm.jointPosition + glm::vec3(1e-6f));
        const glm::vec3 hand = turn * up;
        const float bent = std::acos(std::clamp(glm::dot(fore, hand), -1.0f, 1.0f));
        const float most = bend + glm::radians(2.0f);
        const glm::vec3 about = glm::cross(hand, fore);
        const glm::quat held = bent > most && glm::length(about) > 1e-4f ? glm::angleAxis((bent - most) * weight, glm::normalize(about)) * turn : turn;
        const glm::mat4 frame = glm::translate(glm::mat4(1.0f), arm.endPosition) * glm::mat4_cast(held);
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], frame);
        m_hands[static_cast<size_t>(side)].position = arm.endPosition;
        m_palmFace[static_cast<size_t>(side)] = glm::vec3(frame[0]) * (side == kLeft ? 1.0f : -1.0f);
    }
}

bool PlayerBody::HoldingWithBoth() const
{
    return m_hasHeldItem && m_itemHold.support.has_value() && m_flatness < 0.5f;
}

void PlayerBody::UpdateHeldItem(const PlayerState& state, const PlayerView& view,
                                PhysicsWorld& physics, float dt)
{
    // Carried in the trigger hand, out in front and a little to the side
    const glm::vec3 forward = view.Forward();
    const glm::vec3 yawRight{std::cos(view.yaw), 0.0f, std::sin(view.yaw)};
    const glm::vec3 up = glm::cross(yawRight, forward);

    const float crowded = 1.0f - m_wallClearance;
    glm::vec3 target = view.eyePosition + forward * glm::mix(0.52f, 0.26f, crowded) +
                       yawRight * 0.24f + up * -0.25f;
    // Wherever the item has the hand held, and wherever a use has taken it
    target += yawRight * m_itemHold.hand.x + up * m_itemHold.hand.y + forward * m_itemHold.hand.z;
    target += yawRight * m_itemPose.offset.x + up * m_itemPose.offset.y + forward * m_itemPose.offset.z;
    if (m_config.itemAway)
    {
        target -= up * 0.4f;
    }
    // Lagging the view, heavier things more
    // What is read off is held steady, whatever the legs are doing
    const bool read = m_itemHold.grip == HoldGrip::Edge;
    const glm::vec2 sway = CarrySway(view, read ? 0.75f : 0.0f, dt, read ? 0.35f : 0.5f) * 1.25f;
    target += yawRight * (sway.x * 0.35f) + up * (sway.y * 0.35f);

    // Out of the wall in front and off the floor below
    if (m_mantleFade <= 0.001f)
    {
        target = ClearOfWorld(physics, view.eyePosition, target, m_config.heldItemClearance);
    }

    const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[kRight]);

    const glm::quat rotation = glm::angleAxis(sway.x, up) * glm::angleAxis(sway.y, yawRight) * glm::angleAxis(-sway.x * 0.6f, forward) *
                               glm::quat_cast(glm::mat3(glm::vec3(yawRight), up, -forward));
    const glm::quat itemTurn = glm::quat(glm::radians(m_itemHold.rotation));
    m_heldItemTransform.rotation = rotation * glm::quat(glm::radians(m_itemPose.turn)) * itemTurn;

    m_heldItemTransform.position = target + m_heldItemTransform.rotation * m_itemHold.offset;

    // Gripped as it is held at rest, and carried round with it from there
    const glm::quat atRest = rotation * itemTurn;
    const glm::quat carried = m_heldItemTransform.rotation * glm::inverse(atRest);

    // Where a palm presses on it, the way that hand runs and the way its palm faces
    struct Grasp
    {
        glm::vec3 contact;
        glm::vec3 along;
        glm::vec3 palm;
        glm::vec3 Wrist() const { return contact - along * cv_palmFromWrist.Get() - palm * cv_palmUnderBone.Get(); }
    };
    const glm::vec3 half = glm::max(m_itemHold.size * 0.5f, glm::vec3(0.004f));
    const glm::mat3 axes = glm::mat3_cast(atRest);
    const auto grasp = [&](int side, const glm::vec3& at)
    {
        const glm::vec3 middle = axes * at;
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        // Its surface from the middle, that way
        const auto outTo = [&](const glm::vec3& way)
        {
            const glm::vec3 local = glm::abs(glm::transpose(axes) * way);
            return std::min({half.x / std::max(local.x, 1e-3f), half.y / std::max(local.y, 1e-3f), half.z / std::max(local.z, 1e-3f)});
        };
        const auto flatOn = [](const glm::vec3& way, const glm::vec3& normal, const glm::vec3& otherwise)
        {
            const glm::vec3 flat = way - normal * glm::dot(way, normal);
            return glm::length(flat) > 1e-3f ? glm::normalize(flat) : otherwise;
        };
        Grasp held;
        if (m_itemHold.grip == HoldGrip::Fist)
        {
            // Round it from the outside, the knuckles ahead
            const int longest = half.x > half.y && half.x > half.z ? 0 : half.y >= half.z ? 1 : 2;
            glm::vec3 axis = axes[longest];
            axis *= glm::dot(axis, up + forward * 0.5f) < 0.0f ? -1.0f : 1.0f;
            // A pole lying across is held from under it
            const bool across = std::abs(glm::dot(axis, yawRight)) > 0.7f;
            const glm::vec3 outward = flatOn(across ? -up : yawRight * sideSign, axis, up);
            const glm::vec3 ahead = flatOn(forward, axis, up);
            if (across)
            {
                axis = yawRight * -sideSign;
            }
            held.contact = middle + outward * (outTo(outward) + cv_gripOut.Get()) - ahead * cv_gripBack.Get();
            held.along = glm::normalize(ahead - axis * cv_gripDown.Get() - outward * cv_gripIn.Get());
            held.palm = glm::normalize(-outward - ahead * cv_gripIn.Get());
        }
        else if (m_itemHold.grip == HoldGrip::Edge)
        {
            // Behind it, the fingers up across its back
            const int thinnest = half.x < half.y && half.x < half.z ? 0 : half.y <= half.z ? 1 : 2;
            glm::vec3 face = axes[thinnest];
            face *= glm::dot(face, up - forward) < 0.0f ? -1.0f : 1.0f;
            const glm::vec3 outward = flatOn(yawRight * sideSign, face, up);
            const glm::vec3 higher = flatOn(up + forward, face, forward);
            held.contact = middle + outward * (outTo(outward) - cv_edgeIn.Get()) - face * (half[thinnest] + cv_edgeGap.Get());
            const float narrow = NarrowEdge(m_itemHold.size);
            held.along = glm::normalize(higher * glm::mix(cv_edgeUp.Get(), 0.3f, narrow) - outward * glm::mix(cv_edgeAcross.Get(), 0.95f, narrow));
            held.palm = face;
        }
        else
        {
            // Against its side and a little under it, or right under what is too low to have a side
            const glm::vec3 outward = flatOn(yawRight * sideSign, up, yawRight * sideSign);
            const float tall = outTo(up);
            const float low = 1.0f - glm::smoothstep(0.03f, 0.075f, tall);
            held.contact = middle + outward * (outTo(outward) - 0.035f * low) - up * (tall * low);
            held.along = glm::normalize(forward - outward * (cv_sideIn.Get() + 0.4f * low) + up * cv_sideUp.Get());
            held.palm = glm::normalize(-outward * (1.0f - 0.75f * low) + up * (cv_sideUnder.Get() + low));
        }
        held.contact = m_heldItemTransform.position + carried * held.contact;
        held.along = carried * held.along;
        held.palm = carried * held.palm;
        return held;
    };

    // No further out than the arm goes, and the thing with it
    const float reach = (m_rig.upperArmLength + m_rig.lowerArmLength) * 0.94f;
    glm::vec3 wrist = grasp(kRight, m_itemHold.at).Wrist();
    if (const glm::vec3 toWrist = wrist - shoulder; glm::length(toWrist) > reach)
    {
        m_heldItemTransform.position += toWrist * (reach / glm::length(toWrist) - 1.0f);
    }

    const auto place = [&](int side, const glm::vec3& from, const Grasp& held)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        glm::vec3 end = held.Wrist();
        const glm::vec3 toWrist = end - from;
        const float away = glm::length(toWrist);
        if (away > reach)
        {
            end = from + toWrist * (reach / away);
        }
        const glm::vec3 pole = BehindHand(glm::normalize(-up + yawRight * (sideSign * 0.8f) - forward * 0.3f), held.along, end - from);
        const TwoBoneIKResult arm = SolveTwoBoneIK(from, end, pole, m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 bend = glm::cross(arm.jointPosition - from, arm.endPosition - arm.jointPosition);
        m_hands[static_cast<size_t>(side)].position = end;
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], SegmentFrame(m_rig.upperArm[side], from, arm.jointPosition, bend));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], SegmentFrame(m_rig.lowerArm[side], arm.jointPosition, arm.endPosition, bend));
        const glm::mat4 frame = HandFrame(arm.endPosition, held.along, held.palm, side);
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], frame);
        m_palmFace[static_cast<size_t>(side)] = glm::vec3(frame[0]) * (side == kLeft ? 1.0f : -1.0f);
    };
    // The right forearm brought up across in front, its port to the eye, before the left hand goes to it
    const float raised = m_flatness < 0.5f && !m_itemPose.onOther ? glm::clamp(m_itemPose.arm, 0.0f, 1.0f) : 0.0f;
    if (raised > 0.001f)
    {
        place(kRight, shoulder, grasp(kRight, m_itemHold.at));
        const ArmPlace from = ArmNow(kRight);
        const glm::vec3 end = view.eyePosition + yawRight * cv_portRight.Get() + up * cv_portUp.Get() + forward * cv_portAhead.Get();
        const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, end, glm::normalize(yawRight * 0.9f - up * 0.35f + forward * 0.25f), m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 bend = glm::cross(arm.jointPosition - shoulder, arm.endPosition - arm.jointPosition);
        const glm::vec3 along = glm::normalize(arm.endPosition - arm.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[kRight], SegmentFrame(m_rig.upperArm[kRight], shoulder, arm.jointPosition, bend));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[kRight], SegmentFrame(m_rig.lowerArm[kRight], arm.jointPosition, arm.endPosition, bend));
        m_pose.SetGlobal(m_skeleton, m_rig.hand[kRight], HandFrame(arm.endPosition, along, glm::normalize(forward * 0.55f - up), kRight));
        PlaceArm(kRight, from, ArmNow(kRight), raised);
        const glm::mat4 shown = m_pose.Global(m_rig.hand[kRight]);
        m_hands[static_cast<size_t>(kRight)].position = glm::vec3(shown[3]);
        m_palmFace[static_cast<size_t>(kRight)] = -glm::vec3(shown[0]);
    }
    const std::array<BoneIndex, 3> rightArm{m_rig.upperArm[kRight], m_rig.lowerArm[kRight], m_rig.hand[kRight]};
    const std::array<glm::mat4, 3> rightAt{m_pose.Global(rightArm[0]), m_pose.Global(rightArm[1]), m_pose.Global(rightArm[2])};
    // Where the cartridge is
    glm::vec3 into{0.0f, 1.0f, 0.0f};
    m_cartridgeMoved = glm::mat4(1.0f);
    if (m_itemPose.port != nullptr && m_itemPose.place > 0.0f)
    {
        const ItemPort& port = *m_itemPose.port;
        const auto framed = [](const glm::vec3& at, const glm::quat& turn) { return std::pair(at, turn); };
        const auto fromEye = [&](const glm::vec3& at) { return view.eyePosition + yawRight * at.x + up * at.y + forward * at.z; };
        const glm::quat lying = m_heldItemTransform.rotation * glm::quat_cast(glm::mat3(0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f));
        const glm::mat4 socket = m_itemPose.onOther ? glm::mat4(glm::vec4(-yawRight, 0.0f), glm::vec4(-forward, 0.0f), glm::vec4(up, 0.0f), glm::vec4(fromEye({0.03f, -0.1f, 0.6f}), 1.0f)) : ArmPort();
        const glm::quat plugged = glm::normalize(glm::quat_cast(glm::mat3(socket)));
        into = glm::vec3(socket[1]);
        const std::array<std::pair<glm::vec3, glm::quat>, 4> places{framed(m_heldItemTransform.position + m_heldItemTransform.rotation * port.nose, lying), framed(fromEye(port.ready), plugged),
                                                                    framed(glm::vec3(socket[3]) + into * m_itemPose.out, plugged * glm::angleAxis(glm::radians(m_itemPose.twist), glm::vec3(0.0f, 1.0f, 0.0f))),
                                                                    framed(fromEye(port.away), plugged)};
        const float at = glm::clamp(m_itemPose.place, 0.0f, 3.0f);
        const size_t before = std::min(static_cast<size_t>(at), size_t{2});
        const float share = at - static_cast<float>(before);
        const auto& [fromAt, fromTurn] = places[before];
        const auto& [toAt, toTurn] = places[before + 1];
        const glm::mat4 now = glm::translate(glm::mat4(1.0f), glm::mix(fromAt, toAt, share)) * glm::mat4_cast(glm::slerp(fromTurn, toTurn, share));
        m_cartridgeMoved = now * glm::inverse(glm::translate(glm::mat4(1.0f), places[0].first) * glm::mat4_cast(lying));
    }
    // The left arm before the right: on the thing with the other, or come over to work it
    const float coming = m_flatness < 0.5f ? glm::clamp(m_itemPose.left, 0.0f, 1.0f) : 0.0f;
    if (HoldingWithBoth() || coming > 0.001f)
    {
        const glm::vec3 leftShoulder = m_pose.GlobalPosition(m_rig.shoulder[kLeft]);
        if (HoldingWithBoth())
        {
            place(kLeft, leftShoulder, grasp(kLeft, *m_itemHold.support));
        }
        if (coming > 0.001f)
        {
            const ArmPlace from = ArmNow(kLeft);
            const glm::vec3 point = glm::vec3(m_cartridgeMoved * glm::vec4(m_heldItemTransform.position + m_heldItemTransform.rotation * m_itemPose.leftAt, 1.0f));
            Grasp work;
            if (m_itemPose.leftGrip == WorkGrip::Point)
            {
                // One finger out, the hand low and to the left, clear of what is being looked at
                work.along = glm::normalize(yawRight * 0.85f + forward * 0.45f + up * 0.25f);
                work.palm = glm::normalize(glm::cross(work.along, glm::normalize(glm::cross(forward * 0.6f - up * 0.8f, work.along))));
                work.contact = point - work.along * cv_pointReach.Get() - work.palm * cv_pointUnder.Get();
            }
            else if (m_itemPose.leftGrip == WorkGrip::Fist)
            {
                work.along = glm::normalize(forward * 0.8f + yawRight * 0.5f + up * 0.1f);
                work.palm = glm::normalize(yawRight * 0.8f - forward * 0.5f - up * 0.1f);
                work.contact = point - work.palm * cv_fistRound.Get();
            }
            else
            {
                // Between the finger and the thumb, the hand from the left and above
                const glm::vec3 elbow = m_pose.GlobalPosition(m_rig.shoulder[kLeft]) - up * (m_rig.upperArmLength * 0.85f) - yawRight * 0.06f;
                work.along = glm::normalize(glm::normalize(point - elbow) + yawRight * 0.3f - up * 0.3f);
                work.palm = glm::normalize(glm::cross(work.along, glm::normalize(glm::cross(-up + yawRight * 0.35f, work.along))));
                // Round with what it twists
                const glm::quat round = glm::angleAxis(glm::radians(m_itemPose.twist * 0.5f), into);
                work.along = round * work.along;
                work.palm = round * work.palm;
                work.contact = point - work.along * cv_pinchReach.Get() - work.palm * cv_pinchUnder.Get();
            }
            place(kLeft, leftShoulder, work);
            if (coming < 1.0f)
            {
                PlaceArm(kLeft, from, ArmNow(kLeft), coming);
                const glm::mat4 shown = m_pose.Global(m_rig.hand[kLeft]);
                m_hands[static_cast<size_t>(kLeft)].position = glm::vec3(shown[3]);
                m_palmFace[static_cast<size_t>(kLeft)] = glm::vec3(shown[0]);
            }
        }
    }
    if (raised <= 0.001f)
    {
        place(kRight, shoulder, grasp(kRight, m_itemHold.at));
    }
    else
    {
        // Moving the left arm posed every bone after it again
        for (size_t part = 0; part < rightArm.size(); ++part)
        {
            m_pose.SetGlobal(m_skeleton, rightArm[part], rightAt[part]);
        }
    }
}

void PlayerBody::UpdateMantleArms(const PlayerState& state, float weight)
{
    const float duration = std::max(state.mantleDuration, 0.05f);
    const float t = std::clamp(state.mantleTime / duration, 0.0f, 1.0f);

    const glm::vec3 travel = state.mantleTo - state.mantleFrom;
    const glm::vec3 flat{travel.x, 0.0f, travel.z};
    const glm::vec3 forward =
        glm::length(flat) > 1e-4f ? glm::normalize(flat) : glm::vec3(std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw));
    const glm::vec3 right{-forward.z, 0.0f, forward.x};
    const glm::vec3 lip = state.mantleEdge;

    // Held for the pull, then released as the body comes over
    const float release = glm::smoothstep(m_config.mantleReleaseAt, 1.0f, t);
    const float grip = (1.0f - release) * weight;

    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);

        // The wrist just short of the edge and a little over it
        const glm::vec3 held = lip + right * (sideSign * m_config.mantleGripSpread * m_rig.height) - forward * 0.03f + glm::vec3(0.0f, 0.04f, 0.0f);
        const glm::vec3 natural = m_pose.GlobalPosition(m_rig.hand[side]);
        const glm::vec3 target = glm::mix(natural, held, grip);

        FootState& hand = m_hands[static_cast<size_t>(side)];
        hand.position = target;
        hand.planted = grip > 0.5f;

        const float pushing = glm::smoothstep(-0.05f, 0.25f, shoulder.y - lip.y);
        const glm::vec3 elbowPole = glm::normalize(glm::mix(right * (sideSign * 1.0f) - glm::vec3(0.0f, 0.7f, 0.0f) - forward * 0.3f,
                                                            right * (sideSign * 0.35f) - forward * 1.0f, pushing));
        const TwoBoneIKResult ik = SolveTwoBoneIK(shoulder, hand.position, elbowPole,
                                                  m_rig.upperArmLength, m_rig.lowerArmLength);

        const glm::vec3 hinge =
            glm::cross(ik.jointPosition - shoulder, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side],
                         SegmentFrame(m_rig.upperArm[side], shoulder, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side],
                         SegmentFrame(m_rig.lowerArm[side], ik.jointPosition, ik.endPosition, hinge));
        // Holding, the hand laid forward over the top, palm down on it
        const glm::vec3 forearm = ik.endPosition - ik.jointPosition;
        const glm::vec3 over = glm::normalize(forward - glm::vec3(0.0f, 0.2f, 0.0f));
        const glm::vec3 along = glm::length(forearm) > 1e-5f ? glm::normalize(glm::mix(glm::normalize(forearm), over, grip)) : over;
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], SegmentFrame(m_rig.hand[side], ik.endPosition, ik.endPosition + along, hinge));
        m_palmFace[static_cast<size_t>(side)] += glm::vec3(0.0f, -1.0f, 0.0f) * grip;
    }
}

void PlayerBody::UpdateMantleLegs(const PlayerState& state, float weight)
{
    // What the legs do while the arms are on a ledge
    const float duration = std::max(state.mantleDuration, 0.05f);
    const float t = std::clamp(state.mantleTime / duration, 0.0f, 1.0f);

    const glm::vec3 travel = state.mantleTo - state.mantleFrom;
    const glm::vec3 flat{travel.x, 0.0f, travel.z};
    const glm::vec3 forward = glm::length(flat) > 1e-4f
                                  ? glm::normalize(flat)
                                  : glm::vec3(std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw));
    const glm::vec3 right{-forward.z, 0.0f, forward.x};
    const glm::vec3 lip = state.mantleEdge;

    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const glm::vec3 hip = m_pose.GlobalPosition(m_rig.upperLeg[side]);
        const float legSpan = m_rig.upperLegLength + m_rig.lowerLegLength;

        // The leading leg goes first
        const float lead = side == kRight ? 0.0f : m_config.mantleTrailingFoot;
        const float up = glm::smoothstep(m_config.mantleKneeAt + lead,
                                         m_config.mantleKneeAt + lead + 0.26f, t);

        // Hanging nearly straight, the toes against the wall under the hands
        const glm::vec3 hanging = hip - glm::vec3(0.0f, legSpan * (side == kRight ? 0.86f : 0.9f), 0.0f) +
                                  forward * (side == kRight ? 0.16f : 0.08f);
        const glm::vec3 planted = lip + forward * (m_config.mantleFootAhead * m_rig.height) +
                                  right * (sideSign * Ratio::kHipHalfWidth * m_rig.height) +
                                  glm::vec3(0.0f, m_rig.ankleHeight, 0.0f);
        const glm::vec3 wanted = glm::mix(hanging, planted, up);

        // Let go before the climb is over
        const float release = 1.0f - glm::smoothstep(m_config.mantleLegRelease, 0.96f, t);

        FootState& foot = m_feet[static_cast<size_t>(side)];
        // Blended onto whatever the legs were already doing
        const float hold = weight * release;
        if (hold <= 0.001f)
        {
            continue;
        }
        foot.position = glm::mix(foot.position, wanted, hold);
        foot.planted = up > 0.5f;
        foot.plant = foot.position;
        foot.holding = false;
        foot.standing = false;

        // The knee goes forward and up towards the ledge while the leg is folded
        const glm::vec3 kneePole = glm::normalize(forward * 1.0f + glm::vec3(0.0f, glm::mix(-0.25f, 0.55f, up), 0.0f) +
                                                  right * (sideSign * 0.25f));
        const TwoBoneIKResult ik = SolveTwoBoneIK(hip, foot.position, kneePole,
                                                  m_rig.upperLegLength, m_rig.lowerLegLength);
        const glm::vec3 hinge = glm::cross(ik.jointPosition - hip, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperLeg[side],
                         SegmentFrame(m_rig.upperLeg[side], hip, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerLeg[side],
                         SegmentFrame(m_rig.lowerLeg[side], ik.jointPosition, ik.endPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.foot[side], FootFrame(ik.endPosition, forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    }
}

namespace
{
// A ladder's frame for a climber on it
struct LadderRungs
{
    glm::vec3 foot{0.0f};
    glm::vec3 out{0.0f, 0.0f, 1.0f};
    glm::vec3 right{1.0f, 0.0f, 0.0f};

    explicit LadderRungs(const PlayerState& state) : foot(state.ladderFoot)
    {
        out = glm::normalize(glm::vec3(state.ladderOut.x, 0.0f, state.ladderOut.z));
        // Facing it (-out)
        right = {out.z, 0.0f, -out.x};
    }
    glm::vec3 At(float rung, float side, float across) const
    {
        return foot + out * Ladder::kRungOut + right * (side * across) + glm::vec3(0.0f, rung * Ladder::kRungSpacing, 0.0f);
    }
    // How far up it a climber is, in rungs from its foot
    float Up(const PlayerState& state) const { return (state.position.y - foot.y) / Ladder::kRungSpacing; }
};

// One limb's grip on a ladder
glm::vec3 OnRungs(const LadderRungs& rungs, float phase, float offset, float side, float across)
{
    const float n = std::floor(phase);
    const float f = phase - n;
    const float reach = glm::smoothstep(0.6f, 1.0f, f);
    const float rung = 2.0f * n + offset + 2.0f * reach;
    return rungs.At(rung, side, across) + rungs.out * (std::sin(reach * glm::pi<float>()) * 0.09f);
}

} // namespace

void PlayerBody::UpdateLadderArms(const PlayerState& state, float weight)
{
    // Hand over hand
    const LadderRungs rungs(state);
    const float up = rungs.Up(state);
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const float lag = side == kLeft ? 0.0f : 1.0f;
        glm::vec3 held = OnRungs(rungs, (up + lag) * 0.5f, 6.0f - lag, sideSign, 0.19f);
        // Above its last rung
        const float top = rungs.foot.y + state.ladderHeight;
        if (state.ladderHeight > 0.0f && held.y > top - 0.25f)
        {
            held = rungs.At(0.0f, sideSign, 0.25f) + glm::vec3(0.0f, std::clamp(held.y, top + 0.35f, top + 0.9f) - rungs.foot.y, 0.0f);
            // As it steps back off them, with them, until it lets go
            if (state.ladderExit >= 0.0f)
            {
                held = glm::mix(held, m_pose.GlobalPosition(m_rig.hand[side]), glm::smoothstep(0.6f, 1.0f, state.ladderExit));
            }
        }
        // The wrist in front of the rung and a little under it, the hand over it
        const bool onRails = state.ladderHeight > 0.0f && held.y > top + 0.3f;
        if (!onRails)
        {
            held += rungs.out * 0.06f - glm::vec3(0.0f, 0.03f, 0.0f);
        }
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        const glm::vec3 natural = m_pose.GlobalPosition(m_rig.hand[side]);
        FootState& hand = m_hands[static_cast<size_t>(side)];
        hand.position = glm::mix(natural, held, weight);
        hand.planted = weight > 0.5f;
        // Elbows out and down, back from the ladder
        const glm::vec3 elbowPole = glm::normalize(rungs.right * sideSign - glm::vec3(0.0f, 0.6f, 0.0f) + rungs.out * 0.4f);
        const TwoBoneIKResult ik = SolveTwoBoneIK(shoulder, hand.position, elbowPole, m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 hinge = glm::cross(ik.jointPosition - shoulder, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], SegmentFrame(m_rig.upperArm[side], shoulder, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], SegmentFrame(m_rig.lowerArm[side], ik.jointPosition, ik.endPosition, hinge));
        // Over the rung, the fingers towards the ladder and up
        const glm::vec3 forearm = ik.endPosition - ik.jointPosition;
        const glm::vec3 grip = onRails ? glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) - rungs.out * 0.3f) : glm::normalize(glm::vec3(0.0f, 0.6f, 0.0f) - rungs.out * 0.8f);
        const glm::vec3 along = glm::length(forearm) > 1e-5f ? glm::normalize(glm::mix(glm::normalize(forearm), grip, weight)) : grip;
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], SegmentFrame(m_rig.hand[side], ik.endPosition, ik.endPosition + along, hinge));
        const glm::vec3 palm = onRails ? -rungs.right * sideSign : glm::normalize(-rungs.out * 0.6f - glm::vec3(0.0f, 0.8f, 0.0f));
        m_palmFace[static_cast<size_t>(side)] += palm * weight;
    }
}

void PlayerBody::UpdateLadderLegs(const PlayerState& state, float weight)
{
    const LadderRungs rungs(state);
    const float up = rungs.Up(state);
    const glm::vec3 forward = -rungs.out;
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const float lag = side == kLeft ? 1.0f : 0.0f;
        glm::vec3 stood = OnRungs(rungs, (up + lag) * 0.5f, 1.0f - lag, sideSign, 0.13f) + glm::vec3(0.0f, m_rig.ankleHeight, 0.0f);
        // Level with the floor it reaches (no rung there)
        const float top = rungs.foot.y + state.ladderHeight;
        if (state.ladderHeight > 0.0f && state.position.y > top - 0.1f)
        {
            stood = glm::vec3(state.position.x, top + m_rig.ankleHeight, state.position.z) + rungs.right * (sideSign * 0.12f);
        }
        const glm::vec3 hip = m_pose.GlobalPosition(m_rig.upperLeg[side]);
        FootState& foot = m_feet[static_cast<size_t>(side)];
        foot.position = glm::mix(foot.position, stood, weight);
        foot.planted = weight > 0.5f;
        foot.plant = foot.position;
        foot.holding = false;
        foot.standing = false;
        const glm::vec3 kneePole = glm::normalize(forward + glm::vec3(0.0f, 0.4f, 0.0f) + rungs.right * (sideSign * 0.2f));
        const TwoBoneIKResult ik = SolveTwoBoneIK(hip, foot.position, kneePole, m_rig.upperLegLength, m_rig.lowerLegLength);
        const glm::vec3 hinge = glm::cross(ik.jointPosition - hip, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperLeg[side], SegmentFrame(m_rig.upperLeg[side], hip, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerLeg[side], SegmentFrame(m_rig.lowerLeg[side], ik.jointPosition, ik.endPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.foot[side], FootFrame(ik.endPosition, forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    }
}

void PlayerBody::UpdateCrawlArms(const PlayerState& state, const PlayerView& view,
                                 PhysicsWorld& physics, float dt, bool supportArmOnly)
{
    const glm::vec3 facing{std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw)};
    const glm::vec3 right{std::cos(m_bodyYaw), 0.0f, std::sin(m_bodyYaw)};

    // Crawling runs on its own cycle, opposite the legs
    const float cycleLength =
        m_config.crawlCycleLength * (supportArmOnly ? 0.55f : 1.0f);
    const float crawlPhase = m_crawlDistance / std::max(cycleLength, 0.05f) * glm::two_pi<float>();

    const int firstSide = supportArmOnly ? kLeft : 0;
    const int lastSide = supportArmOnly ? kLeft : 1;

    for (int side = firstSide; side <= lastSide; ++side)
    {
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        // A low crawl on the forearms
        constexpr float kInAir = 0.55f;
        const float cycle = glm::fract(crawlPhase / glm::two_pi<float>() + (side == kLeft ? 0.0f : 0.5f));
        const float stroke = cycleLength * (1.0f - kInAir);
        const glm::vec3 out = right * (sideSign * m_config.crawlElbowOut);
        // Reaching the way the body is going
        const glm::vec3 way = right * m_crawlWay.x + facing * m_crawlWay.y;
        const glm::vec3 ahead = shoulder + facing * 0.02f + way * (stroke * 0.5f) + out;
        const glm::vec3 behind = shoulder + facing * 0.02f - way * (stroke * 0.5f) + out * 1.1f;
        glm::vec3 elbow;
        float lift = 0.0f;
        float open = 0.0f;
        float fingers = 0.0f;
        if (cycle < kInAir)
        {
            const float swing = cycle / kInAir;
            const float up = std::sin(swing * glm::pi<float>());
            elbow = glm::mix(behind, ahead, glm::smoothstep(0.0f, 1.0f, swing));
            lift = up * up * m_config.crawlLift;
            open = up * up * m_gaitWeight;
            fingers = (-0.55f * std::sin(std::min(swing / 0.65f, 1.0f) * glm::pi<float>()) +
                       0.3f * std::sin(std::clamp((swing - 0.55f) / 0.45f, 0.0f, 1.0f) * glm::pi<float>())) * m_gaitWeight;
        }
        else
        {
            elbow = glm::mix(ahead, behind, (cycle - kInAir) / (1.0f - kInAir));
        }
        const glm::vec3 still = shoulder + facing * 0.10f + out;
        elbow = glm::mix(still, elbow, m_gaitWeight);
        lift *= m_gaitWeight;
        const glm::vec3 inward = glm::normalize(facing * 0.85f - right * (sideSign * glm::mix(0.5f, -0.2f, open)));
        glm::vec3 target = elbow + inward * (m_rig.lowerArmLength * 0.95f);
        // On whatever is under the hand, a forearm's thickness over it
        const float floor = view.renderPosition.y;
        target.y = floor + 0.045f + lift * 1.1f;
        elbow.y = floor + 0.05f + lift;
        if (const RayHit hit = physics.RayCast(target + glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 1.2f))
        {
            target.y = std::max(target.y, hit.position.y + 0.045f + lift * 1.1f);
        }
        if (const RayHit hit = physics.RayCast(elbow + glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 1.2f))
        {
            elbow.y = std::max(elbow.y, hit.position.y + 0.05f + lift);
        }

        // Out of the walls
        {
            const glm::vec3 toTarget = target - shoulder;
            const float span = glm::length(toTarget);
            if (span > 0.02f)
            {
                const glm::vec3 direction = toTarget / span;
                const RayHit blocked =
                    physics.RayCast(shoulder, direction, span + m_config.crawlHandClearance);
                if (blocked)
                {
                    target = shoulder +
                             direction * std::max(blocked.distance - m_config.crawlHandClearance, 0.0f);
                }
            }
        }

        FootState& hand = m_hands[static_cast<size_t>(side)];
        // Hanging straight down from the shoulder, however far over the body has gone
        const glm::vec3 spine = glm::normalize(glm::vec3(m_pose.Global(m_rig.chest)[1]));
        const float over = std::atan2(glm::dot(spine, facing), spine.y) * glm::smoothstep(0.0f, 0.3f, m_flatness);
        const glm::mat4 undo = glm::translate(glm::mat4(1.0f), shoulder) * glm::mat4_cast(glm::angleAxis(over, right)) * glm::translate(glm::mat4(1.0f), -shoulder);
        // Pointed down the limb, as SegmentFrame has them
        const glm::mat4 downLimb = glm::mat4_cast(glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
        const std::array<glm::mat4, 3> upright{undo * m_pose.Global(m_rig.upperArm[side]) * downLimb, undo * m_pose.Global(m_rig.lowerArm[side]) * downLimb, undo * m_pose.Global(m_rig.hand[side])};
        const glm::vec3 restHand{upright[2][3]};
        glm::vec3 blended = glm::mix(restHand, target, m_flatness);
        blended.y = std::max(blended.y, floor + 0.045f);

        // Kept inside what the arm can actually reach
        {
            const float armReach = (m_rig.upperArmLength + m_rig.lowerArmLength) * 0.96f;
            const glm::vec3 fromShoulder = blended - shoulder;
            const float span = glm::length(fromShoulder);
            if (span > armReach && span > 1e-4f)
            {
                blended = shoulder + fromShoulder * (armReach / span);
            }
        }
        // Coming back from a reload the hand is carried
        if (side == kLeft && m_crawlHandReturn < 1.0f)
        {
            hand.position = glm::mix(shoulder + m_crawlHandRelease, blended,
                                     glm::smoothstep(0.0f, 1.0f, m_crawlHandReturn));
        }
        else if (m_placeLimbs)
        {
            hand.position = blended;
        }
        else
        {
            hand.position = SmoothTowards(hand.position, blended, m_config.footPlantSmoothing, dt);
        }
        hand.planted = lift < 0.01f;

        glm::vec3 elbowPole = elbow - (shoulder + hand.position) * 0.5f;
        // Up off the floor, the elbow over to where it hangs
        const float crawling = glm::smoothstep(0.02f, 0.55f, m_flatness);
        const glm::vec3 hungPole = glm::vec3(upright[1][3]) - (shoulder + restHand) * 0.5f;
        if (crawling < 1.0f && glm::length(hungPole) > 1e-3f && glm::length(elbowPole) > 1e-3f)
        {
            elbowPole = glm::normalize(glm::mix(glm::normalize(hungPole), glm::normalize(elbowPole), crawling) + glm::vec3(1e-4f)) * 0.2f;
        }
        TwoBoneIKResult ik = SolveTwoBoneIK(shoulder, hand.position, elbowPole,
                                            m_rig.upperArmLength, m_rig.lowerArmLength);
        const float under = std::clamp((floor + 0.08f - ik.jointPosition.y) / 0.06f, 0.0f, 1.0f);
        if (under > 0.0f)
        {
            glm::vec3 level{elbowPole.x, 0.0f, elbowPole.z};
            if (glm::length(level) < 1e-4f)
            {
                level = out;
            }
            const glm::vec3 eased = glm::mix(elbowPole, level, glm::smoothstep(0.0f, 1.0f, under));
            ik = SolveTwoBoneIK(shoulder, hand.position, glm::length(eased) > 1e-4f ? eased : out, m_rig.upperArmLength, m_rig.lowerArmLength);
        }

        const glm::vec3 hinge =
            glm::cross(ik.jointPosition - shoulder, ik.endPosition - ik.jointPosition);
        // Turned about its own length as it hangs, and as it lies
        const auto turned = [&](const glm::mat4& hung, const glm::vec3& was, const glm::vec3& now, const glm::mat4& laid)
        {
            if (crawling >= 1.0f || glm::length(was) < 1e-4f || glm::length(now) < 1e-4f)
            {
                return laid;
            }
            const glm::quat hanging = glm::rotation(glm::normalize(was), glm::normalize(now)) * glm::normalize(glm::quat_cast(glm::mat3(hung)));
            return glm::translate(glm::mat4(1.0f), glm::vec3(laid[3])) *
                   glm::mat4_cast(glm::slerp(hanging, glm::normalize(glm::quat_cast(glm::mat3(laid))), crawling));
        };
        const glm::vec3 forearm = ik.endPosition - ik.jointPosition;
        const glm::vec3 hungForearm = glm::vec3(upright[2][3] - upright[1][3]);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side],
                         turned(upright[0], glm::vec3(upright[1][3] - upright[0][3]), ik.jointPosition - shoulder,
                                SegmentFrame(m_rig.upperArm[side], shoulder, ik.jointPosition, hinge)));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side],
                         turned(upright[1], hungForearm, forearm, SegmentFrame(m_rig.lowerArm[side], ik.jointPosition, ik.endPosition, hinge)));
        glm::vec3 along = forearm - glm::vec3(0.0f, forearm.y, 0.0f);
        along = glm::length(along) > 1e-4f ? glm::normalize(along) : facing;
        along = glm::normalize(along + glm::vec3(0.0f, fingers, 0.0f));
        const glm::vec3 palmFront = glm::normalize(glm::cross(along, glm::vec3(0.0f, side == kLeft ? -1.0f : 1.0f, 0.0f)));
        // Only as the body comes down onto the floor
        const glm::mat4 carried = turned(upright[2], hungForearm, forearm, m_pose.Global(m_rig.hand[side]));
        const glm::mat4 flat = SegmentFrame(m_rig.hand[side], ik.endPosition, ik.endPosition + along, glm::cross(along, palmFront));
        const float down = glm::smoothstep(0.35f, 0.9f, m_flatness);
        const glm::quat turn = glm::slerp(glm::normalize(glm::quat_cast(glm::mat3(carried))), glm::normalize(glm::quat_cast(glm::mat3(flat))), down);
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], glm::translate(glm::mat4(1.0f), ik.endPosition) * glm::mat4_cast(turn));
        // Set surely as well, for the suit
        m_palmFace[static_cast<size_t>(side)] = glm::vec3(0.0f, -1.0f, 0.0f) * (m_crawlHandReturn * down);
    }
}

void PlayerBody::UpdateLegs(const PlayerState& state, const PlayerView& view,
                            const PlayerConfig& playerConfig, PhysicsWorld& physics, float dt)
{
    const glm::vec3 flatVelocity{state.velocity.x, 0.0f, state.velocity.z};
    const float speed = glm::length(flatVelocity);
    const bool travelling = speed > 0.05f;
    const glm::vec3 travel = travelling ? flatVelocity / speed : glm::vec3(0.0f);

    const glm::vec3 facing{std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw)};
    const glm::vec3 right{std::cos(m_bodyYaw), 0.0f, std::sin(m_bodyYaw)};
    const glm::quat bodyRotation = BodyRotation();
    const float legSpan = m_rig.upperLegLength + m_rig.lowerLegLength;

    const glm::vec3 pelvisForward =
        glm::normalize(glm::vec3(m_pose.Global(m_rig.pelvis) * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));

    // A foot on the ground stays where it is, in world space
    const float stanceShare = std::clamp(playerConfig.StanceFraction(speed), 0.2f, 0.9f);
    const float stride = playerConfig.StrideLength(speed, state.stance);
    // Below a slow walk there is no cycle worth playing
    const float gait = std::clamp((m_gaitWeight - 0.10f) / 0.30f, 0.0f, 1.0f);
    const bool walking = gait > 0.0f && travelling;

    // Crawling has its own cycle
    const float crawlPhase =
        m_crawlDistance / std::max(m_config.crawlCycleLength, 0.05f) * glm::two_pi<float>();

    for (int side = 0; side < 2; ++side)
    {
        const glm::vec3 hip = m_pose.GlobalPosition(m_rig.upperLeg[side]);
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const glm::vec3 spread =
            right * (sideSign * (m_pose_blend.footSpread - 1.0f) * Ratio::kHipHalfWidth * m_rig.height);
        // Where this foot would stand if the player were not going anywhere
        const glm::vec3 stance = view.renderPosition +
                                 right * (sideSign * Ratio::kHipHalfWidth * m_rig.height);
        const glm::vec3 rest = stance - facing * (m_pose_blend.footBackRatio * legSpan) + spread;

        FootState& foot = m_feet[static_cast<size_t>(side)];
        const float cycle = glm::fract(m_stridePhase + (side == kLeft ? 0.0f : 0.5f));
        const bool inSwing = walking && cycle >= stanceShare;

        glm::vec3 target = rest;
        // Standing still, a foot stays where it was put
        float settleLift = 0.0f;
        if (!walking && m_flatness < 0.5f)
        {
            if (m_onStand)
            {
                foot.plant = rest;
                foot.holding = true;
                foot.plantFacing = facing;
            }
            if (!foot.holding)
            {
                foot.plant = glm::vec3(foot.position.x, rest.y, foot.position.z);
                foot.holding = true;
                foot.plantFacing = facing;
            }
            const glm::vec2 fromRest{foot.plant.x - rest.x, foot.plant.z - rest.z};
            const bool otherStepping = m_feet[static_cast<size_t>(1 - side)].settle >= 0.0f;
            const float outOfPlace = glm::length(fromRest) / std::max(m_config.settleDistance * m_rig.height, 1e-3f);
            // How far the body has turned since this foot was put down
            const float turned = std::acos(std::clamp(glm::dot(facing, foot.plantFacing), -1.0f, 1.0f));
            const float turnedOut = turned / glm::radians(std::max(m_config.settleTurn, 1.0f));
            const glm::vec3 fromMiddle = foot.plant - view.renderPosition;
            // Never at its own rest
            const bool crossed = outOfPlace > 0.25f &&
                                 sideSign * glm::dot(glm::vec3(fromMiddle.x, 0.0f, fromMiddle.z), right) < 0.25f * Ratio::kHipHalfWidth * m_rig.height;
            foot.settleRest += dt;
            const bool due = outOfPlace > 2.0f || turnedOut > 2.0f || crossed ||
                             ((outOfPlace > 1.0f || turnedOut > 1.0f) && foot.settleRest > m_config.settleWait);
            if (foot.settle < 0.0f && !otherStepping && due)
            {
                foot.settle = 0.0f;
                foot.swingFrom = foot.plant;
            }
            if (foot.settle >= 0.0f)
            {
                foot.settle = std::min(foot.settle + dt / std::max(m_config.settleTime, 0.05f), 1.0f);
                foot.plant = glm::mix(foot.swingFrom, rest, glm::smoothstep(0.0f, 1.0f, foot.settle));
                settleLift = std::sin(foot.settle * glm::pi<float>()) * m_config.stepHeight * 0.6f;
                if (foot.settle >= 1.0f)
                {
                    foot.settle = -1.0f;
                    foot.settleRest = 0.0f;
                    foot.plantFacing = facing;
                    // The surface under it is asked about again
                    foot.standing = false;
                }
            }
            target = glm::vec3(foot.plant.x, rest.y, foot.plant.z);
        }
        else
        {
            foot.holding = false;
            foot.settle = -1.0f;
        }
        // Which way it points
        if (foot.holding)
        {
            const glm::vec3 turning = glm::mix(foot.plantFacing, facing, foot.settle >= 0.0f ? glm::smoothstep(0.0f, 1.0f, foot.settle) : 0.0f);
            foot.pointing = glm::length(turning) > 1e-3f ? glm::normalize(turning) : facing;
        }
        else
        {
            foot.pointing = facing;
        }
        float lift = settleLift;
        // Where this foot goes while the body is up on its side
        float rollRise = 0.0f;
        float proneFootY = hip.y;
        if (walking)
        {
            const float lead = stride * stanceShare * 0.5f;

            if (inSwing && !foot.inSwing)
            {
                foot.swingFrom = foot.plant;
            }
            else if (!inSwing && foot.inSwing)
            {
                // Planted where the step was aimed
                foot.plant = rest + travel * lead;
            }

            if (inSwing)
            {
                const float t = (cycle - stanceShare) / (1.0f - stanceShare);
                const float remaining = stride * (1.0f - stanceShare) * (1.0f - t);
                const glm::vec3 landing = rest + travel * (remaining + lead);
                target = glm::mix(foot.swingFrom, landing, glm::smoothstep(0.0f, 1.0f, t));
                // Lower the more the body is crouched
                const float height =
                    m_config.stepHeight * glm::mix(1.0f, m_config.crouchStepScale, m_crouchness);
                lift = std::sin(t * glm::pi<float>()) * height;
            }
            else
            {
                target = foot.plant;
            }
            target = glm::mix(rest, target, gait);
        }
        else if (!foot.holding)
        {
            // A held foot keeps its plant
            foot.plant = rest;
        }
        foot.inSwing = inSwing;

        // Crawling replaces the step entirely as the body goes flat
        if (m_flatness > 0.001f)
        {
            // Opposite arm, opposite leg
            const float legCycle = glm::fract(crawlPhase / glm::two_pi<float>() + (side == kLeft ? 0.5f : 0.0f));
            const float drawn = (legCycle < 0.5f ? glm::smoothstep(0.0f, 1.0f, legCycle / 0.5f) : 1.0f - (legCycle - 0.5f) / 0.5f) * m_gaitWeight;
            // Drawn up by as much as the body goes in half a cycle
            const float stroke = std::min(m_config.crawlCycleLength * 0.5f, 0.45f * legSpan);
            const float back = 0.96f * legSpan - drawn * stroke * std::max(m_crawlWay.y, 0.0f);

            // How far this foot sits out to the side of the body
            const float lateral = m_crawlWay.x * (drawn - 0.5f * m_gaitWeight) * stroke +
                                  sideSign * drawn * m_config.crawlLegDraw * legSpan * (0.4f + 0.6f * std::max(m_crawlWay.y, 0.0f)) +
                                  sideSign * (m_pose_blend.footSpread - 1.0f) * Ratio::kHipHalfWidth *
                                      m_rig.height;

            // Rolling over turns the whole body about its own length
            const glm::vec3 crawlTarget = hip - facing * back +
                                          right * lateral;
            rollRise = 0.0f;
            // The hips themselves are already stacked by the pelvis roll
            proneFootY = hip.y + rollRise;

            target = glm::mix(target, crawlTarget, m_flatness);
            lift *= 1.0f - m_flatness;
        }

        // Keep the foot out of walls
        {
            // Cast at knee height, deliberately
            const float kneeHeight =
                std::min(m_config.maxFootRise, std::max((hip.y - view.renderPosition.y) * 0.5f, 0.12f));
            const glm::vec3 knee{hip.x, view.renderPosition.y + kneeHeight, hip.z};
            const glm::vec3 toTarget{target.x - knee.x, 0.0f, target.z - knee.z};
            const float span = glm::length(toTarget);
            if (span > 0.02f && !m_onStand)
            {
                const RayHit blocked = physics.RayCast(knee, toTarget / span, span + 0.10f);
                if (blocked && blocked.distance < span)
                {
                    const float allowed = std::max(blocked.distance - 0.10f, 0.0f);
                    target.x = knee.x + toTarget.x / span * allowed;
                    target.z = knee.z + toTarget.z / span * allowed;
                    // Not while standing
                    if (!inSwing && !foot.holding)
                    {
                        foot.plant = target;
                    }
                }
            }
        }

        glm::vec3 traceStart{target.x, view.renderPosition.y + 0.9f, target.z};
        // From under whatever is over the foot
        {
            const glm::vec3 low{target.x, std::min(hip.y, traceStart.y), target.z};
            const RayHit over = physics.RayCast(low, glm::vec3(0.0f, 1.0f, 0.0f), traceStart.y - low.y);
            if (over && over.distance > 0.02f)
            {
                traceStart.y = over.position.y - 0.02f;
            }
        }
        RayHit hit = m_onStand ? RayHit{} : physics.RayCast(traceStart, glm::vec3(0.0f, -1.0f, 0.0f), 2.0f);
        const float base = view.renderPosition.y;
        // Too high to have stepped onto: a table's top. The floor under it
        if (hit && hit.position.y > base + m_config.maxFootRise + 0.04f)
        {
            traceStart.y = base + m_config.maxFootRise;
            hit = physics.RayCast(traceStart, glm::vec3(0.0f, -1.0f, 0.0f), 2.0f);
            if (hit && hit.distance < 0.01f)
            {
                hit = RayHit{};
            }
        }
        // Clamped to what the character could actually have stepped onto
        const glm::vec3 groundNormal = hit ? hit.normal : glm::vec3(0.0f, 1.0f, 0.0f);
        // How far above the body's own base a foot is allowed to be placed
        float rise = m_config.maxFootRise;
        if (m_flatness > 0.001f)
        {
            const float ny = std::max(groundNormal.y, 0.2f);
            const float gradient = std::sqrt(std::max(1.0f - ny * ny, 0.0f)) / ny;
            const glm::vec3 fromBase{target.x - view.renderPosition.x, 0.0f,
                                     target.z - view.renderPosition.z};
            const float flatRise = 0.10f + glm::length(fromBase) * gradient;
            rise = glm::mix(m_config.maxFootRise, flatRise, m_flatness);
        }
        float groundY =
            hit ? std::clamp(hit.position.y, base - m_config.maxFootDrop, base + rise) : base;
        // How far down the real ground is, before that clamp and without pinning
        const float toGround = hit ? std::max(base - hit.position.y, 0.0f) : m_config.maxFootDrop * 2.0f;

        if (!state.grounded)
        {
            foot.standing = false;
        }

        constexpr float kGroundEase = 14.0f;
        if (!foot.standing)
        {
            foot.groundY = groundY;
            foot.standing = true;
        }
        else
        {
            foot.groundY = SmoothTowards(foot.groundY, groundY, kGroundEase, dt);
        }
        groundY = foot.groundY;
        const float groundedY = groundY + m_rig.ankleHeight + lift + rollRise;
        constexpr float sideness = 0.0f;
        target.y = glm::mix(groundedY, proneFootY, sideness);

        if (m_airborne > 0.001f)
        {
            const float airborne = m_airborne * std::clamp((toGround - 0.12f) / 0.35f, 0.0f, 1.0f);
            if (airborne > 0.001f)
            {
                const float tuck = std::max(m_airRise, 0.0f);
                const float reach = std::max(-m_airRise, 0.0f);
                glm::vec3 airTarget = hip + spread + facing * (m_config.airTuck * tuck * legSpan * 0.5f);
                airTarget.y =
                    hip.y - legSpan * (0.62f - m_config.airTuck * tuck + m_config.airReach * reach);
                target = glm::mix(target, airTarget, airborne);
                foot.plant = target;
            }
        }

        // Never ask for a foot the leg cannot reach
        const float drop = hip.y - target.y;
        const float maxReach = legSpan * m_config.stepReachMargin;
        const float maxHorizontal = std::sqrt(std::max(maxReach * maxReach - drop * drop, 0.0f));
        const glm::vec2 offset{target.x - hip.x, target.z - hip.z};
        const float horizontal = glm::length(offset);
        if (horizontal > maxHorizontal)
        {
            const float scale = maxHorizontal / std::max(horizontal, 1e-4f);
            const glm::vec2 moved{hip.x + offset.x * scale - target.x,
                                  hip.z + offset.y * scale - target.z};
            target.x += moved.x;
            target.z += moved.y;
            // The height follows it across the slope it is standing on
            if (std::abs(groundNormal.y) > 0.1f)
            {
                target.y -= (moved.x * groundNormal.x + moved.y * groundNormal.z) / groundNormal.y;
            }
            // The foot has slipped
            if (!inSwing && !foot.holding)
            {
                foot.plant = target;
            }
        }

        foot.position =
            m_placeLimbs ? target
                         : SmoothTowards(foot.position, target,
                                         inSwing ? m_config.footSwingSmoothing
                                                 : m_config.footPlantSmoothing,
                                         dt);
        foot.planted = !inSwing;

        // Knees bend towards the body's front while upright
        constexpr float rollSign = 1.0f;
        // Level, a little up
        const glm::vec3 pronePole = glm::normalize(right * (sideSign * rollSign * 0.95f) +
                                                   glm::vec3(0.0f, 0.08f * rollSign, 0.0f));
        const float fold =
            1.0f - std::clamp(glm::distance(hip, foot.position) / legSpan, 0.0f, 1.0f);
        const glm::vec3 uprightPole = glm::normalize(
            pelvisForward - glm::vec3(0.0f, m_config.kneeDropWhenFolded * fold, 0.0f) + glm::vec3(1e-4f));
        const glm::vec3 kneePole =
            glm::normalize(glm::mix(uprightPole, pronePole, m_flatness) + glm::vec3(1e-4f));

        // Limb lengths are constant in every stance
        const TwoBoneIKResult ik = SolveTwoBoneIK(hip, foot.position, kneePole, m_rig.upperLegLength,
                                                  m_rig.lowerLegLength);

        // Write the solved chain straight into the pose's globals
        const glm::vec3 hinge = glm::cross(ik.jointPosition - hip, ik.endPosition - ik.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperLeg[side],
                         SegmentFrame(m_rig.upperLeg[side], hip, ik.jointPosition, hinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerLeg[side],
                         SegmentFrame(m_rig.lowerLeg[side], ik.jointPosition, ik.endPosition, hinge));
        // Turned about the upright from the body's way to the way it points
        const float footTurn = std::atan2(glm::dot(glm::cross(facing, foot.pointing), glm::vec3(0.0f, 1.0f, 0.0f)), glm::dot(facing, foot.pointing));
        glm::quat footRotation = glm::angleAxis(footTurn, glm::vec3(0.0f, 1.0f, 0.0f)) * bodyRotation;
        // Lying down, the ankle stretched out along the shin
        if (m_flatness > 0.001f)
        {
            const glm::vec3 shin = ik.endPosition - ik.jointPosition;
            const glm::vec3 toes = glm::normalize((glm::length(shin) > 1e-4f ? glm::normalize(shin) : -facing) + glm::vec3(0.0f, -0.45f, 0.0f));
            glm::vec3 instep = glm::vec3(0.0f, -1.0f, 0.0f) - toes * -toes.y;
            instep = glm::length(instep) > 1e-4f ? glm::normalize(instep) : facing;
            const glm::mat3 lying(glm::cross(instep, -toes), instep, -toes);
            footRotation = glm::slerp(footRotation, glm::normalize(glm::quat_cast(lying)), glm::smoothstep(0.3f, 0.9f, m_flatness));
        }
        m_pose.SetGlobal(m_skeleton, m_rig.foot[side],
                         glm::translate(glm::mat4(1.0f), ik.endPosition) * glm::mat4_cast(footRotation));
    }
}

void PlayerBody::ThrowMagazine(Scene& scene)
{
    const AnimationClip* clip = m_shownClip.empty() || m_weaponVisual.asset == nullptr ? nullptr : m_weaponVisual.asset->FindClip(m_shownClip);
    if (clip == nullptr)
    {
        m_magazineThrown = false;
        return;
    }
    for (const char* name : {"magazine", "block"})
    {
        const auto track = std::find_if(clip->tracks.begin(), clip->tracks.end(), [&](const AnimationTrack& candidate) { return candidate.part == name; });
        const ModelPart* moved = m_weaponVisual.asset->FindPart(name);
        if (track == clip->tracks.end() || moved == nullptr)
        {
            continue;
        }
        // Let go of where the clip stops showing it
        const auto gone = std::find_if(track->keys.begin(), track->keys.end(), [](const AnimationKey& key) { return key.visible < 0.5f; });
        if (gone == track->keys.end() || m_shownClipAt < gone->time)
        {
            m_magazineThrown = false;
            continue;
        }
        if (m_magazineThrown)
        {
            continue;
        }
        m_magazineThrown = true;
        constexpr float kApart = 0.02f;
        const glm::mat4 before = m_weaponVisual.asset->PartMatrixAt(*moved, clip, gone->time - 0.001f - kApart);
        const glm::mat4 last = m_weaponVisual.asset->PartMatrixAt(*moved, clip, gone->time - 0.001f);
        const glm::mat3 weaponTurn(m_weaponMatrix);
        const glm::vec3 shift = std::string_view(name) == "block" ? m_blockShift : glm::vec3(0.0f);
        ThrownMagazine thrown;
        thrown.position = glm::vec3(m_weaponMatrix * glm::vec4(glm::vec3(last[3]) + shift, 1.0f));
        thrown.rotation = glm::normalize(glm::quat_cast(weaponTurn * glm::mat3(last)));
        thrown.velocity = m_carriedVelocity + weaponTurn * (glm::vec3(last[3]) - glm::vec3(before[3])) / kApart;
        glm::quat turned = glm::quat_cast(glm::mat3(last) * glm::transpose(glm::mat3(before)));
        turned = turned.w < 0.0f ? -turned : turned;
        const float angle = glm::angle(turned);
        thrown.spin = angle > 1.0e-4f ? weaponTurn * glm::axis(turned) * (angle / kApart) : glm::vec3(0.0f);
        glm::vec3 low{1.0e9f};
        glm::vec3 high{-1.0e9f};
        for (size_t i = 0; i < m_weaponVisual.parts.size() && i < m_weaponParts.size(); ++i)
        {
            const WeaponVisual::Part& part = m_weaponVisual.parts[i];
            const MeshRenderer* renderer = scene.GetMeshRenderer(m_weaponParts[i]);
            if (part.moves != name || renderer == nullptr || part.rounds && (m_weaponPose.rounds <= 0 || !renderer->visible))
            {
                continue;
            }
            thrown.pieces.push_back({renderer->mesh, renderer->material});
            low = glm::min(low, part.low);
            high = glm::max(high, part.high);
        }
        if (!thrown.pieces.empty())
        {
            thrown.centre = (low + high) * 0.5f;
            thrown.half = (high - low) * 0.5f;
            m_thrown.push_back(std::move(thrown));
        }
    }
}

void PlayerBody::PushToScene(Scene& scene)
{
    for (size_t i = 0; i < m_heldItemParts.size(); ++i)
    {
        const auto& [moves, pivot, glows] = m_heldItemPieces[i];
        Transform at = m_heldItemTransform;
        // Not until the hand has got to it
        const bool cartridge = m_itemPose.port != nullptr && m_itemPose.place > 0.0f &&
                               std::find(m_itemPose.port->pieces.begin(), m_itemPose.port->pieces.end(), moves) != m_itemPose.port->pieces.end();
        bool shown = (m_itemPose.shown || cartridge) && m_armSeam >= 0.5f;
        for (const ItemPose::Piece& piece : m_itemPose.pieces)
        {
            if (!moves.empty() && piece.name == moves)
            {
                const glm::quat turn = glm::quat(glm::radians(piece.turn));
                at.position += m_heldItemTransform.rotation * (pivot + piece.offset - turn * pivot);
                at.rotation = m_heldItemTransform.rotation * turn;
                shown = shown && piece.shown;
            }
        }
        if (cartridge)
        {
            at.position = glm::vec3(m_cartridgeMoved * glm::vec4(at.position, 1.0f));
            at.rotation = glm::normalize(glm::quat_cast(glm::mat3(m_cartridgeMoved)) * at.rotation);
        }
        if (Transform* transform = scene.GetTransform(m_heldItemParts[i]))
        {
            *transform = at;
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_heldItemParts[i]))
        {
            renderer->visible = shown && m_config.visible && m_shown && !m_config.itemAway && !m_ragdoll.Active();
        }
    }

    for (size_t i = 0; i < m_weaponParts.size() && i < m_weaponPartTransforms.size(); ++i)
    {
        if (Transform* transform = scene.GetTransform(m_weaponParts[i]))
        {
            *transform = m_weaponPartTransforms[i];
        }
        // Hidden with the body
        if (MeshRenderer* renderer = scene.GetMeshRenderer(m_weaponParts[i]))
        {
            renderer->visible = m_config.visible && m_shown;
            renderer->hiddenFromCamera = m_config.scoped;
        }
    }
    for (const RoundsShown& shown : m_roundsShown)
    {
        MeshRenderer* renderer = shown.part < m_weaponParts.size() ? scene.GetMeshRenderer(m_weaponParts[shown.part]) : nullptr;
        if (renderer == nullptr)
        {
            continue;
        }
        const float full = static_cast<float>(m_weaponPose.rounds) / static_cast<float>(std::max(m_weaponPose.magazine, 1));
        const auto last = std::find_if(shown.rows.rbegin(), shown.rows.rend(), [&](const auto& row) { return row.first < full; });
        renderer->visible = renderer->visible && last != shown.rows.rend();
        if (last != shown.rows.rend())
        {
            renderer->mesh = last->second;
        }
    }
    ThrowMagazine(scene);

    const glm::quat bodyRotation = BodyRotation();
    // Torso segments must inherit the chest's twist
    const glm::vec3 bodyForward =
        glm::normalize(-glm::vec3(m_pose.Global(m_rig.chest)[2]) + glm::vec3(1e-5f));

    for (const Part& part : m_parts)
    {
        Transform* transform = scene.GetTransform(part.entity);
        MeshRenderer* renderer = scene.GetMeshRenderer(part.entity);
        if (transform == nullptr || renderer == nullptr)
        {
            continue;
        }

        renderer->visible = m_config.visible && m_shown;
        renderer->hiddenFromCamera = (part.hiddenInFirstPerson && m_config.hideHead || m_config.scoped) && !m_ragdoll.Active();
        renderer->blocksSky = false;
        if (!renderer->visible)
        {
            continue;
        }

        if (part.to == kInvalidBone)
        {
            // Equipment: a fixed box hanging at a joint
            const glm::quat frame =
                part.frame == PartFrame::BoneFrame
                    ? glm::normalize(glm::quat_cast(glm::mat3(m_pose.Global(part.from))))
                    : bodyRotation;
            transform->position = m_pose.GlobalPosition(part.from) + frame * part.offset;
            transform->rotation = frame;
            transform->scale = glm::vec3(1.0f);
            continue;
        }

        const glm::vec3 a = m_pose.GlobalPosition(part.from);
        const glm::vec3 b = m_pose.GlobalPosition(part.to);
        const glm::vec3 delta = b - a;
        const float length = glm::length(delta);

        // Box meshes are built centred on their own origin
        const glm::vec3 boneFront = -glm::vec3(m_pose.Global(part.from)[2]);
        transform->position = (a + b) * 0.5f;
        transform->rotation = AlignYWithRoll(delta, boneFront);
        // Parts are built at their bind length
        transform->scale = glm::vec3(1.0f, part.bindLength > 1e-4f ? length / part.bindLength : 1.0f, 1.0f);
    }
    PushSuit(scene);
}

void PlayerBody::Update(Scene& scene, const PlayerState& given, const PlayerView& view,
                        const PlayerConfig& playerConfig, PhysicsWorld& physics, float dt)
{
    if (!m_built || dt <= 0.0f)
    {
        return;
    }
    PlayerState state = given;
    {
        // Pushing against something it does not get past, it does not walk
        const glm::vec3 went = view.renderPosition - m_wentFrom;
        m_wentFrom = view.renderPosition;
        const float wanted = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
        const float got = glm::length(glm::vec2(went.x, went.z)) / dt;
        const float share = wanted > 0.2f ? glm::smoothstep(0.1f, 0.35f, got / wanted) : 1.0f;
        m_going = SmoothTowards(m_going, share, share < m_going ? 9.0f : 25.0f, dt);
        state.velocity.x *= m_going;
        state.velocity.z *= m_going;
    }
    m_carriedVelocity = state.velocity;
    m_frameSeconds = dt;
    m_itemSeam = std::min(m_itemSeam + dt / kSeamSeconds, 1.0f);
    m_itemPose = m_itemSeam < 1.0f ? BlendPoses(m_itemPoseFrom, m_itemPoseTo, glm::smoothstep(0.0f, 1.0f, m_itemSeam)) : m_itemPoseTo;
    UpdateGrip(dt, state.swimming);
    // A dead body is not posed, it falls
    if (m_ragdoll.Active())
    {
        m_ragdoll.Step(physics, dt);
        m_ragdoll.ApplyTo(m_skeleton, m_pose);
        PushToScene(scene);
        return;
    }
    m_poseBefore = m_pose;

    {
        const glm::vec3 from = view.renderPosition + glm::vec3(0.0f, 0.6f, 0.0f);
        const RayHit hit = physics.RayCast(from, glm::vec3(0.0f, -1.0f, 0.0f), 2.0f);
        const glm::vec3 wanted =
            hit && hit.normal.y > 0.35f ? glm::normalize(hit.normal) : glm::vec3(0.0f, 1.0f, 0.0f);
        const float follow = 1.0f - std::exp(-m_config.proneGroundFollow * dt);
        m_groundNormal = glm::normalize(glm::mix(m_groundNormal, wanted, follow) +
                                        glm::vec3(0.0f, 1e-5f, 0.0f));
    }

    {
        const glm::vec3 forward = view.Forward();
        const float reach = m_config.wallCheckDistance;
        const RayHit hit = physics.RayCast(view.eyePosition, forward, reach);
        const float free = hit ? std::clamp(hit.distance / std::max(reach, 0.01f), 0.0f, 1.0f) : 1.0f;
        // Eased, so brushing past a doorframe does not jerk the weapon in and out
        m_wallClearance = SmoothTowards(m_wallClearance, free, m_config.wallCheckSpeed, dt);

        // Whether there is room to put the sights up at all
        if (m_hasWeapon)
        {
            const float sightToMuzzle =
                std::max(m_weaponVisual.muzzle.z - m_weaponVisual.sightPoint.z, 0.0f);
            const float needed = m_weaponVisual.hasEye
                                     ? std::max(m_weaponVisual.muzzle.z - m_weaponVisual.eyePoint.z, 0.0f) - m_config.weaponAimAllowance
                                     : m_config.weaponAimForward + sightToMuzzle - m_config.weaponAimAllowance;
            // Nothing in the way is all the room there is
            const float room = hit ? hit.distance : std::numeric_limits<float>::max();
            m_aimBlocked = m_aimBlocked ? room < needed + m_config.weaponAimHysteresis : room < needed;
        }
        else
        {
            m_aimBlocked = false;
        }
        m_aimRoom = SmoothTowards(m_aimRoom, m_aimBlocked ? 0.0f : 1.0f, m_config.weaponAimBreakSpeed, dt);
    }

    UpdateClimbFades(state, dt);
    if (m_seated != m_wasSeated && m_pose.Size() > 0)
    {
        m_wasSeated = m_seated;
        m_rising = !m_seated && state.alive && !state.swimming;
        m_placeLimbs = !m_seated;
        if (m_seated)
        {
            m_sitFromHips = m_pose.GlobalPosition(m_rig.pelvis);
            m_sitFromTurn = glm::normalize(glm::quat_cast(glm::mat3(m_lastRoot)));
            m_sitIn = 0.0f;
        }
    }
    bool risen = false;
    if (m_rising)
    {
        m_sitIn -= dt / kSitSeconds;
        risen = m_sitIn <= 0.0f || !state.alive;
        m_rising = !risen;
    }
    if (risen)
    {
        CarryPoseOn();
        m_placeLimbs = true;
    }
    if (m_seated || m_rising)
    {
        if (m_seated)
        {
            m_sitIn = std::min(m_sitIn + dt / kSitSeconds, 1.0f);
        }
        else
        {
            // Up to where it stands, which may already be walking off
            m_sitFromTurn = glm::angleAxis(-view.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            m_sitFromHips = view.renderPosition + glm::vec3(0.0f, (m_rig.upperLegLength + m_rig.lowerLegLength) * 0.97f + m_rig.ankleHeight, 0.0f);
        }
        UpdateSit(view);
        PushToScene(scene);
        return;
    }
    const bool heldBy = m_heldBy.has_value() && state.alive;
    if ((state.swimming != m_swimming || heldBy != m_wasHeldBy) && m_pose.Size() > 0)
    {
        CarryPoseOn();
    }
    if (heldBy)
    {
        m_wasHeldBy = true;
        UpdateHeldBy(state, view, physics, dt);
        HandOff(dt);
        PushToScene(scene);
        return;
    }
    if (m_wasHeldBy)
    {
        m_wasHeldBy = false;
        m_placeLimbs = true;
    }
    if (state.swimming)
    {
        m_swimming = true;
        UpdateSwim(state, view, physics, dt);
        HandOff(dt);
        PushToScene(scene);
        return;
    }
    if (m_swimming)
    {
        m_swimming = false;
        m_placeLimbs = true;
    }

    if (m_onStand)
    {
        m_bodyYaw = view.yaw;
    }
    { PRED_PROFILE_SCOPE("Body: posture"); UpdatePosture(state, view, playerConfig, dt); }
    { PRED_PROFILE_SCOPE("Body: arms"); UpdateArms(state, view, physics, dt); }
    { PRED_PROFILE_SCOPE("Body: legs"); UpdateLegs(state, view, playerConfig, physics, dt); }
    if (m_mantleFade > 0.001f)
    {
        UpdateMantleLegs(state, m_mantleFade);
    }
    if (m_ladderFade > 0.001f)
    {
        UpdateLadderLegs(state, m_ladderFade);
    }
    HandOff(dt);
    if (m_onStand)
    {
        const glm::mat4 turn = glm::translate(glm::mat4(1.0f), view.renderPosition) *
                               glm::mat4_cast(glm::angleAxis(m_standTurn, glm::vec3(0.0f, 1.0f, 0.0f))) * glm::translate(glm::mat4(1.0f), -view.renderPosition);
        for (int i = 0; i < m_pose.Size(); ++i)
        {
            m_pose.OverwriteGlobal(static_cast<BoneIndex>(i), turn * m_pose.Global(static_cast<BoneIndex>(i)));
        }
    }
    { PRED_PROFILE_SCOPE("Body: to scene"); PushToScene(scene); }
    // One frame of placing
    m_placeLimbs = false;
}

void PlayerBody::CarryPoseOn()
{
    const glm::mat4 from = glm::inverse(m_lastRoot);
    m_handoffPose.resize(static_cast<size_t>(m_pose.Size()));
    for (int i = 0; i < m_pose.Size(); ++i)
    {
        m_handoffPose[static_cast<size_t>(i)] = from * m_pose.Global(static_cast<BoneIndex>(i));
    }
    m_handoff = 1.0f;
}

void PlayerBody::HandOff(float dt)
{
    // The body's own frame now
    const glm::mat4 root = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation());
    m_lastRoot = root;
    if (m_handoff <= 0.0f || m_handoffPose.size() != static_cast<size_t>(m_pose.Size()))
    {
        m_handoff = 0.0f;
        return;
    }
    // A third of a second, eased in and out
    m_handoff = std::max(m_handoff - dt / 0.35f, 0.0f);
    const float now = glm::smoothstep(0.0f, 1.0f, 1.0f - m_handoff);
    for (int i = 0; i < m_pose.Size(); ++i)
    {
        const auto bone = static_cast<BoneIndex>(i);
        const glm::mat4 held = root * m_handoffPose[static_cast<size_t>(i)];
        const glm::mat4& current = m_pose.Global(bone);
        const glm::quat turn = glm::slerp(glm::normalize(glm::quat_cast(glm::mat3(held))), glm::normalize(glm::quat_cast(glm::mat3(current))), now);
        const glm::vec3 at = glm::mix(glm::vec3(held[3]), glm::vec3(current[3]), now);
        m_pose.OverwriteGlobal(bone, glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn));
    }
}

void PlayerBody::UpdateHeldBy(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics, float dt)
{
    const HeldPose& held = *m_heldBy;
    m_heldClock += dt;
    m_bodyYaw = held.yaw;
    m_flatness = 0.0f;
    m_crouchness = 0.0f;
    m_palmFace = {glm::vec3(0.0f), glm::vec3(0.0f)};
    m_groundNormal = glm::vec3(0.0f, 1.0f, 0.0f);

    // Thrown back and twisting in it
    m_pose.ResetToBind(m_skeleton);
    const glm::quat leaning = glm::angleAxis(held.lean, glm::vec3(1.0f, 0.0f, 0.0f));
    const float twist = 0.09f * std::sin(m_heldClock * 4.3f) + 0.05f * std::sin(m_heldClock * 7.1f);
    const glm::quat spine = glm::angleAxis(twist, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-0.1f * held.lean, glm::vec3(1.0f, 0.0f, 0.0f));
    m_pose.Local(m_rig.pelvis).rotation = leaning;
    m_pose.Local(m_rig.spine).rotation = spine;
    m_pose.Local(m_rig.chest).rotation = spine;
    const glm::vec3 look = glm::inverse(BodyRotation() * leaning * spine * spine) * view.Forward();
    const float turnHead = std::clamp(std::atan2(-look.x, -look.z), -1.2f, 1.2f);
    const float nod = std::clamp(std::asin(std::clamp(look.y, -1.0f, 1.0f)), -0.9f, 0.7f);
    m_pose.Local(m_rig.neck).rotation = glm::angleAxis(turnHead * 0.45f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(nod * 0.45f, glm::vec3(1.0f, 0.0f, 0.0f));
    m_pose.Local(m_rig.head).rotation = glm::angleAxis(turnHead * 0.55f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(nod * 0.55f, glm::vec3(1.0f, 0.0f, 0.0f));

    // Placed by its chest
    m_rootPosition = held.Hips();
    m_pose.ComputeGlobals(m_skeleton, glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation()));
    m_rootPosition += held.Hips() - m_pose.GlobalPosition(m_rig.pelvis);
    m_pose.ComputeGlobals(m_skeleton, glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation()));

    const glm::vec3 up = held.Up();
    const glm::vec3 front = held.Front();
    const glm::vec3 right = held.Right();
    const glm::vec3 facing = held.Facing();
    if (m_hasWeapon || m_hasHeldItem)
    {
        UpdateArms(state, view, physics, dt);
    }
    else
    {
        // Pushing at it, one hand and then the other
        for (int side = 0; side < 2; ++side)
        {
            const float sideSign = side == kLeft ? -1.0f : 1.0f;
            const float shove = std::sin(m_heldClock * 6.0f + (side == kLeft ? 0.0f : 2.2f));
            const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
            const glm::vec3 hand = held.grip + front * (0.1f + 0.05f * shove) + right * (sideSign * 0.13f) + up * (0.03f + 0.04f * shove);
            const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, hand, glm::normalize(right * sideSign * 0.9f - up * 0.5f), m_rig.upperArmLength, m_rig.lowerArmLength);
            const glm::vec3 hinge = glm::cross(arm.jointPosition - shoulder, arm.endPosition - arm.jointPosition);
            m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], SegmentFrame(m_rig.upperArm[side], shoulder, arm.jointPosition, hinge));
            m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], SegmentFrame(m_rig.lowerArm[side], arm.jointPosition, arm.endPosition, hinge));
            const glm::vec3 palm = glm::normalize(front * 0.45f - right * (sideSign * 0.9f));
            glm::vec3 along = glm::normalize(front * 0.7f - up * 0.5f);
            along = glm::normalize(along - palm * glm::dot(along, palm));
            m_pose.SetGlobal(m_skeleton, m_rig.hand[side], HandFrame(arm.endPosition, along, palm, side));
            m_palmFace[static_cast<size_t>(side)] = palm;
            m_hands[static_cast<size_t>(side)].position = arm.endPosition;
        }
    }
    // Heels scraping for a hold, or kicking at the air
    const float span = m_rig.upperLegLength + m_rig.lowerLegLength;
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const glm::vec3 hip = m_pose.GlobalPosition(m_rig.upperLeg[side]);
        const float kick = m_heldClock * 7.0f + (side == kLeft ? 0.0f : 2.7f);
        const float lift = std::max(std::sin(kick), 0.0f);
        const float drop = hip.y - held.floor - m_rig.ankleHeight;
        const bool hanging = drop > span * 0.96f;
        glm::vec3 foot;
        if (hanging)
        {
            foot = hip - glm::vec3(0.0f, span * (0.9f - 0.22f * lift), 0.0f) + facing * (span * 0.22f * std::cos(kick)) + right * (sideSign * 0.06f);
            foot.y = std::max(foot.y, held.floor + m_rig.ankleHeight);
        }
        else
        {
            const float reach = std::sqrt(std::max(span * span * 0.84f - drop * drop, 0.0f));
            foot = hip + facing * (reach * (0.72f + 0.2f * std::cos(kick))) + right * (sideSign * (0.08f + 0.12f * held.lean));
            foot.y = held.floor + m_rig.ankleHeight + 0.07f * lift;
        }
        const glm::vec3 pole = glm::normalize(facing * std::cos(held.lean) + glm::vec3(0.0f, 0.2f + std::sin(held.lean), 0.0f) + right * (sideSign * 0.3f));
        const TwoBoneIKResult leg = SolveTwoBoneIK(hip, foot, pole, m_rig.upperLegLength, m_rig.lowerLegLength);
        const glm::vec3 kneeHinge = glm::cross(leg.jointPosition - hip, leg.endPosition - leg.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperLeg[side], SegmentFrame(m_rig.upperLeg[side], hip, leg.jointPosition, kneeHinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerLeg[side], SegmentFrame(m_rig.lowerLeg[side], leg.jointPosition, leg.endPosition, kneeHinge));
        const glm::vec3 shin = glm::normalize(leg.endPosition - leg.jointPosition + glm::vec3(1e-6f));
        const glm::vec3 toes = glm::normalize(hanging ? facing * 0.8f + shin * 0.6f : facing + glm::vec3(0.0f, 0.5f * lift + 0.25f * held.lean, 0.0f));
        m_pose.SetGlobal(m_skeleton, m_rig.foot[side], FootFrame(leg.endPosition, toes, -shin));
        FootState& placed = m_feet[static_cast<size_t>(side)];
        placed.position = placed.plant = placed.swingFrom = leg.endPosition;
        placed.planted = false;
        placed.holding = false;
        placed.inSwing = false;
    }
}

bool PlayerBody::SupportBusy() const
{
    if (m_hasWeapon)
    {
        return m_reloadRunning || m_weaponPose.reloading || m_weaponPose.aim > 0.05f || m_weaponPose.kick > 0.05f || m_weaponPose.draw < 1.0f || m_weaponPose.holster < 1.0f || m_weaponPose.cycle < 1.0f;
    }
    return m_hasHeldItem && (m_itemPose.left > 0.01f || glm::length(m_itemPose.offset) > 0.01f || m_itemPose.port != nullptr);
}

void PlayerBody::UpdateGrips(const PlayerState& state, PhysicsWorld& physics, const glm::vec3& front, const glm::vec3& right, float dt)
{
    const glm::vec3 gained = m_floated ? state.velocity - m_floatWas : glm::vec3(0.0f);
    m_floatWas = state.velocity;
    m_floated = state.floating;
    m_pushFor = state.floating ? std::min(m_pushFor + dt, 9.0f) : 9.0f;
    const auto holdable = [](const RayHit& hit) { return hit && hit.normal.y > -0.4f; };
    // Off at a jump and not on its jets: it has pushed off, from what is behind it
    if (state.floating && state.alive && !state.jetting && m_pushFor > 0.6f && glm::length(gained) > 1.2f && glm::dot(gained, state.velocity) > 0.5f)
    {
        const glm::vec3 back = -glm::normalize(gained);
        const glm::vec3 hips = m_pose.GlobalPosition(m_rig.pelvis);
        float nearest = 1.3f;
        for (const glm::vec3& way : {back, glm::normalize(back + glm::vec3(0.0f, -1.0f, 0.0f)), glm::vec3(0.0f, -1.0f, 0.0f), glm::normalize(back + right), glm::normalize(back - right)})
        {
            if (const RayHit hit = physics.RayCastStatic(hips, way, nearest); holdable(hit))
            {
                nearest = hit.distance;
                m_pushAt = hit.position + hit.normal * m_rig.ankleHeight;
                m_pushNormal = hit.normal;
                m_pushFor = 0.0f;
            }
        }
        m_pushed = m_pushed || m_pushFor == 0.0f;
    }

    const bool free = state.floating && state.alive && !state.jetting && m_pushFor > 0.45f;
    const float span = m_rig.upperArmLength + m_rig.lowerArmLength + kShoulderReach;
    const float speed = glm::length(state.velocity);
    const glm::vec3 going = speed > 0.15f ? state.velocity / speed : glm::vec3(0.0f);
    constexpr float kReaches = 0.25f;
    for (int side = 0; side < 2; ++side)
    {
        Grip& grip = m_floatGrip[static_cast<size_t>(side)];
        const Grip& other = m_floatGrip[static_cast<size_t>(1 - side)];
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        const glm::vec3 out = right * (side == kLeft ? -1.0f : 1.0f);
        // Something in the right hand leaves the left one to pull with
        const bool can = free && ((!m_hasWeapon && !m_hasHeldItem) || (side == kLeft && !SupportBusy()));
        grip.wait = std::max(grip.wait - dt, 0.0f);
        grip.since = std::min(grip.since + dt, 9.0f);
        if (grip.held)
        {
            grip.reached = std::min(grip.reached + dt / kReaches, 1.0f);
            const glm::vec3 to = grip.at - shoulder;
            // Let go of once it is behind, or out of reach
            if (!can || (grip.reached >= 1.0f && glm::length(to) > span + 0.15f) || glm::dot(to, going) < -0.15f || glm::dot(to, out) < -0.22f)
            {
                grip.held = false;
                grip.wait = 0.02f;
                grip.last = grip.at;
                grip.since = 0.0f;
            }
        }
        else if (can && grip.wait <= 0.0f && (!other.held || other.reached > 0.7f))
        {
            // As far ahead as it reaches, where the eyes can see it
            float best = 1.0e9f;
            // From where the shoulder will be by the time the hand is there
            glm::vec3 then = shoulder + going * (speed * kReaches * 1.35f);
            // Not from inside of what is in the way
            if (const float on = glm::distance(then, shoulder); on > 0.01f)
            {
                if (const RayHit hit = physics.RayCastStatic(shoulder, going, on + 0.15f))
                {
                    then = shoulder + going * std::max(hit.distance - 0.15f, 0.0f);
                }
            }
            const glm::vec3 high(0.0f, 0.12f, 0.0f);
            const glm::vec3 low(0.0f, -0.8f, 0.0f);
            // Nothing between the shoulder and it
            const auto open = [&](const glm::vec3& at)
            {
                const glm::vec3 to = at - shoulder;
                const float far = glm::length(to);
                return far < 0.01f || !physics.RayCastStatic(shoulder, to / far, far);
            };
            for (const glm::vec3& way : {out, glm::normalize(out + going * 0.6f + high), glm::normalize(out + going + high), glm::normalize(out * 0.75f + going + high), glm::normalize(out * 0.55f + going + high),
                                         glm::normalize(out * 0.4f + going + high), glm::normalize(front + out * 0.3f + high), glm::normalize(out * 0.4f - glm::vec3(0.0f, 1.0f, 0.0f)), glm::normalize(out * 0.4f + going + low),
                                         glm::normalize(front + out * 0.3f + low)})
            {
                const RayHit hit = physics.RayCastStatic(then, way, span * 0.95f);
                const float worth = 0.4f * hit.distance - glm::dot(way, going);
                // Not the place it has just let go of, nor one it would let go of at once
                const glm::vec3 from = hit.position - then;
                const bool again = grip.since < 1.2f && glm::distance(hit.position, grip.last) < 0.35f;
                const bool lasts = glm::dot(from, going) > -0.05f && glm::dot(from, out) > -0.15f;
                if (holdable(hit) && hit.distance > 0.16f && worth < best && lasts && !again && open(hit.position + hit.normal * 0.05f))
                {
                    best = worth;
                    grip.at = hit.position + hit.normal * 0.05f;
                    grip.normal = hit.normal;
                    grip.held = true;
                }
            }
            grip.wait = 0.1f;
            if (grip.held)
            {
                grip.from = m_hands[static_cast<size_t>(side)].position;
                grip.reached = 0.0f;
                ++m_grips;
            }
        }
        grip.in = std::clamp(grip.in + (grip.held ? dt : -dt) / 0.22f, 0.0f, 1.0f);
    }
}

void PlayerBody::UpdateSwim(const PlayerState& state, const PlayerView& view, PhysicsWorld& physics, float dt)
{
    // The whole body posed for swimming, in place of the posture
    m_bodyYaw = WrapAngle(m_bodyYaw + WrapAngle(view.yaw - m_bodyYaw) * (1.0f - std::exp(-12.0f * dt)));
    const glm::vec3 facing{std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw)};
    const glm::vec3 across{std::cos(m_bodyYaw), 0.0f, std::sin(m_bodyYaw)};
    const glm::vec3 velocity = state.velocity;
    const float speed = glm::length(velocity);
    const float ahead = glm::dot(velocity, facing);
    const float aside = glm::dot(velocity, across);
    const float going = glm::smoothstep(0.25f, 1.0f, speed);
    float lie = 0.2f;
    float roll = 0.0f;
    float stroking = 0.0f;
    if (speed > 0.05f)
    {
        if (ahead > -0.3f * speed)
        {
            // From up (0) through ahead (a right angle) to straight down (a half turn)
            const float along = glm::smoothstep(0.2f, 0.6f, (std::max(ahead, 0.0f) + std::abs(velocity.y)) / std::max(speed, 1.0e-3f));
            lie = glm::mix(0.2f, std::min(std::atan2(std::max(ahead, 0.0f), velocity.y), 2.7f), going * along);
            stroking = going * along;
        }
        else
        {
            lie = glm::mix(0.2f, -0.3f, going);
        }
        roll = -std::clamp(aside / std::max(speed, 0.5f), -1.0f, 1.0f) * 0.35f * going;
    }
    // Looking down steeply, head first, as a diver turns down to look down
    {
        const float down = std::clamp((-view.pitch - 0.35f) / 0.85f, 0.0f, 1.0f);
        lie = glm::mix(lie, std::max(lie, std::min(glm::half_pi<float>() - view.pitch, 2.7f)), down * down * (3.0f - 2.0f * down));
    }
    // How near the floor is under the eye
    const RayHit below = physics.RayCastStatic(view.eyePosition, glm::vec3(0.0f, -1.0f, 0.0f), 2.4f);
    const float nearFloor = below ? 1.0f - glm::smoothstep(0.9f, 1.9f, below.distance) : 0.0f;
    m_swimFloor += (nearFloor - m_swimFloor) * (1.0f - std::exp(-4.0f * dt));
    if (!state.floating)
    {
        lie = glm::mix(lie, 1.45f, m_swimFloor);
    }
    // And what is over it: no steeper head down than leaves room for the legs
    const RayHit above = physics.RayCastStatic(view.eyePosition, glm::vec3(0.0f, 1.0f, 0.0f), 2.4f);
    const float roof = above ? above.position.y : 1.0e9f;
    if (above)
    {
        constexpr float kEyeToFeet = 1.55f;
        const float room = std::clamp((above.distance - 0.3f) / kEyeToFeet, -0.12f, 1.0f);
        lie = std::min(lie, glm::half_pi<float>() + std::asin(room));
    }
    // Afloat with no weight: hanging loose, turning a little of itself, leaning the way it goes
    m_swimAdrift += ((state.floating ? 1.0f : 0.0f) - m_swimAdrift) * (1.0f - std::exp(-5.0f * dt));
    if (state.floating)
    {
        stroking = 0.0f;
        const float lean = 0.24f + 0.09f * std::sin(m_swimTread * 0.55f) + std::clamp(ahead, -1.5f, 3.0f) * 0.16f;
        lie = glm::mix(std::max(lean, std::min(lie, lean + 0.35f)), lie, glm::smoothstep(0.6f, 1.2f, -view.pitch));
        if (below)
        {
            // Over as far as its legs need to clear the floor
            lie = std::max(lie, std::acos(std::clamp((below.distance - 0.12f) / 1.55f, 0.1f, 1.0f)));
        }
        roll = 0.07f * std::sin(m_swimTread * 0.37f + 1.0f) - std::clamp(aside, -2.0f, 2.0f) * 0.09f;
    }
    const float ease = 1.0f - std::exp(-(state.floating ? 1.6f : 3.0f) * dt);
    m_swimLie += (lie - m_swimLie) * ease;
    m_swimRoll += (roll - m_swimRoll) * ease;
    m_swimStroking += (stroking - m_swimStroking) * (1.0f - std::exp(-4.0f * dt));
    m_swimStroke += (0.5f + 0.22f * speed) * dt;
    m_swimStroke -= std::floor(m_swimStroke);
    m_swimTread += dt;
    m_flatness = std::clamp(m_swimLie / glm::half_pi<float>(), 0.0f, 1.0f);
    m_crouchness = 0.0f;
    m_palmFace = {glm::vec3(0.0f), glm::vec3(0.0f)};
    m_groundNormal = glm::vec3(0.0f, 1.0f, 0.0f);
    m_swayClock += dt;

    m_pose.ResetToBind(m_skeleton);
    const float lift = std::sin(glm::two_pi<float>() * (m_swimStroke - 0.3f)) * 0.07f * m_swimStroking;
    m_pose.Local(m_rig.pelvis).rotation = glm::angleAxis(-m_swimLie, glm::vec3(1.0f, 0.0f, 0.0f)) *
                                          glm::angleAxis(m_swimRoll, glm::vec3(0.0f, 0.0f, 1.0f));
    m_pose.Local(m_rig.spine).rotation = glm::angleAxis(lift * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
    m_pose.Local(m_rig.chest).rotation = glm::angleAxis(lift, glm::vec3(1.0f, 0.0f, 0.0f));
    const float lookUp = std::clamp(m_swimLie + view.pitch * 0.9f - lift * 1.5f, -1.0f, 1.75f);
    m_pose.Local(m_rig.neck).rotation = glm::angleAxis(lookUp * 0.55f, glm::vec3(1.0f, 0.0f, 0.0f));
    m_pose.Local(m_rig.head).rotation = glm::angleAxis(lookUp * 0.45f, glm::vec3(1.0f, 0.0f, 0.0f));

    // Placed so the head is at the eye, as on land (UpdatePosture)
    m_rootPosition = view.renderPosition + glm::vec3(0.0f, m_rig.height * 0.53f, 0.0f);
    glm::mat4 root = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation());
    m_pose.ComputeGlobals(m_skeleton, root);
    const glm::vec3 desiredHead = view.eyePosition - facing * m_config.eyeForwardOfHead - glm::vec3(0.0f, m_config.eyeAboveHead, 0.0f);
    m_rootPosition += desiredHead - m_pose.GlobalPosition(m_rig.head);
    root = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(BodyRotation());
    m_pose.ComputeGlobals(m_skeleton, root);

    // The body's own axes now
    const glm::quat turned = BodyRotation() * m_pose.Local(m_rig.pelvis).rotation;
    const glm::vec3 up = turned * glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 front = turned * glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 right = turned * glm::vec3(1.0f, 0.0f, 0.0f);

    UpdateGrips(state, physics, front, right, dt);

    // A hand or a foot kept out of the floor and the ceiling
    const auto aboveFloor = [&](glm::vec3 at)
    {
        if (above)
        {
            const float from = std::min(at.y, view.eyePosition.y) - 0.1f;
            const RayHit over = physics.RayCastStatic({at.x, from, at.z}, glm::vec3(0.0f, 1.0f, 0.0f), 2.6f);
            at.y = std::min(at.y, (over ? over.position.y : roof) - 0.12f);
        }
        if (m_swimFloor > 0.01f)
        {
            if (const RayHit floor = physics.RayCastStatic(at + glm::vec3(0.0f, 0.8f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 1.6f))
            {
                at.y = std::max(at.y, floor.position.y + 0.07f);
            }
        }
        return at;
    };

    static const LoopKey kArm[] = {
        {0.00f, {0.96f, 0.04f, 0.07f}}, {0.18f, {0.80f, 0.12f, 0.42f}}, {0.40f, {0.30f, 0.50f, 0.30f}},
        {0.55f, {0.28f, 0.40f, 0.06f}}, {0.72f, {0.85f, 0.12f, 0.05f}},
    };
    static const LoopKey kLeg[] = {
        {0.00f, {-0.97f, 0.00f, 0.05f}}, {0.45f, {-0.97f, 0.00f, 0.05f}}, {0.62f, {-0.50f, -0.30f, 0.18f}},
        {0.76f, {-0.78f, -0.10f, 0.42f}}, {0.88f, {-0.97f, 0.00f, 0.05f}},
    };
    const float armSpan = m_rig.upperArmLength + m_rig.lowerArmLength;
    const float legSpan = m_rig.upperLegLength + m_rig.lowerLegLength;
    const auto across3 = [&](const glm::vec3& key, float sideSign) { return up * key.x + front * key.y + right * (sideSign * key.z); };

    // Every arm before either leg
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        // Stroking: the breaststroke
        glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        const glm::vec3 stroke = shoulder + across3(AroundLoop(kArm, m_swimStroke), sideSign) * armSpan;
        const float scull = m_swimTread * 3.2f;
        const glm::vec3 tread = shoulder + front * (armSpan * 0.62f) - up * (armSpan * 0.3f) +
                                right * (sideSign * armSpan * (0.22f + 0.17f * std::sin(scull))) + up * (armSpan * 0.06f * std::cos(scull));
        // Arms out loose before it, bent, each going its own slow way
        const float slow = m_swimTread * 0.7f + sideSign * 0.9f;
        const glm::vec3 loose = shoulder + front * (armSpan * (0.6f + 0.05f * std::sin(slow))) - up * (armSpan * (0.36f + 0.06f * std::cos(slow * 0.8f))) +
                                right * (sideSign * armSpan * (0.3f + 0.05f * std::sin(slow * 1.3f)));
        const Grip& grip = m_floatGrip[static_cast<size_t>(side)];
        const float gripped = glm::smoothstep(0.0f, 1.0f, grip.in);
        const float there = glm::smoothstep(0.0f, 1.0f, grip.reached);
        const glm::vec3 onto = glm::mix(grip.from, grip.at, there) + grip.normal * (0.1f * std::sin(glm::pi<float>() * there));
        const glm::vec3 hand = glm::mix(aboveFloor(glm::mix(glm::mix(tread, loose, m_swimAdrift), stroke, m_swimStroking)), onto, gripped);
        // The shoulder goes with a hand that reaches for something
        if (const float over = glm::distance(hand, shoulder) - armSpan * 0.985f; over > 0.0f && gripped > 0.0f)
        {
            shoulder += glm::normalize(hand - shoulder) * std::min(over, kShoulderReach) * gripped;
            glm::mat4 moved = m_pose.Global(m_rig.shoulder[side]);
            moved[3] = glm::vec4(shoulder, 1.0f);
            m_pose.SetGlobal(m_skeleton, m_rig.shoulder[side], moved);
        }
        // The elbows out and up, behind the hands, as they pull
        const glm::vec3 elbowPole =
            glm::normalize(glm::mix(right * sideSign - up * 0.5f, right * sideSign - front * 0.5f, m_swimStroking));
        const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, hand, elbowPole, m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 elbowHinge = glm::cross(arm.jointPosition - shoulder, arm.endPosition - arm.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], SegmentFrame(m_rig.upperArm[side], shoulder, arm.jointPosition, elbowHinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], SegmentFrame(m_rig.lowerArm[side], arm.jointPosition, arm.endPosition, elbowHinge));
        // Laid along what it has hold of
        glm::vec3 fingers = glm::normalize(arm.endPosition - arm.jointPosition);
        if (gripped > 0.0f)
        {
            const glm::vec3 flat = fingers - grip.normal * glm::dot(fingers, grip.normal) + front * 0.35f - grip.normal * (0.35f * glm::dot(front, grip.normal));
            fingers = glm::normalize(glm::mix(fingers, glm::normalize(flat + glm::vec3(1.0e-5f)), gripped * there));
        }
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side], SegmentFrame(m_rig.hand[side], arm.endPosition, arm.endPosition + fingers, elbowHinge));
        m_hands[static_cast<size_t>(side)].position = arm.endPosition;
        // The palms down, treading water, sculling it
        const glm::vec3 treadPalm = glm::normalize(glm::mix(glm::vec3(0.0f, -1.0f, 0.0f), glm::normalize(front * 0.4f - up * 0.7f - right * (sideSign * 0.5f)), m_swimAdrift));
        const glm::vec3 strokePalm = glm::normalize(front * 0.7f + right * (sideSign * 0.7f) - up * 0.2f);
        m_palmFace[static_cast<size_t>(side)] = glm::normalize(glm::mix(glm::mix(treadPalm, strokePalm, m_swimStroking), -grip.normal, gripped * 0.98f));
    }
    // Something in its hands
    const bool carries = m_hasWeapon || HoldingWithBoth();
    const bool pulls = carries && !SupportBusy() && (speed > 0.35f || m_floatGrip[kLeft].held);
    m_swimFree = std::clamp(m_swimFree + (pulls ? dt / 0.35f : -dt / 0.25f), 0.0f, 1.0f);
    if (m_hasWeapon || m_hasHeldItem)
    {
        const ArmPlace loose = ArmNow(kLeft);
        const glm::vec3 palm = m_palmFace[kLeft];
        UpdateArms(state, view, physics, dt);
        if (carries && m_swimFree > 0.0f)
        {
            PlaceArm(kLeft, ArmNow(kLeft), loose, glm::smoothstep(0.0f, 1.0f, m_swimFree));
            m_palmFace[kLeft] = palm * glm::smoothstep(0.5f, 1.0f, m_swimFree);
            m_hands[kLeft].position = m_pose.GlobalPosition(m_rig.hand[kLeft]);
        }
    }
    else
    {
        SeamArms(true, true, dt);
    }
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        // Stroking: the breaststroke's kick
        const glm::vec3 hip = m_pose.GlobalPosition(m_rig.upperLeg[side]);
        const glm::vec3 legKey = AroundLoop(kLeg, m_swimStroke);
        const glm::vec3 kick = hip + across3(legKey, sideSign) * legSpan;
        const float circle = m_swimTread * 4.0f + (side == kLeft ? 0.0f : glm::pi<float>());
        const glm::vec3 treading = hip - up * (legSpan * 0.7f) + front * (legSpan * 0.15f) +
                                   (right * (sideSign * std::cos(circle)) + front * std::sin(circle)) * (legSpan * 0.15f) +
                                   right * (sideSign * legSpan * 0.12f);
        // Legs hanging behind it, the knees bent, one more than the other
        const float swing = m_swimTread * 0.6f + (side == kLeft ? 0.0f : 2.1f);
        const glm::vec3 trailing = hip - up * (legSpan * (side == kLeft ? 0.83f : 0.74f)) - front * (legSpan * (0.24f + 0.05f * std::sin(swing))) +
                                   right * (sideSign * legSpan * (0.1f + 0.03f * std::cos(swing)));
        // Both feet on what it pushes off from, the legs straightening as it goes, then let trail
        const float planted = glm::smoothstep(0.0f, 0.07f, m_pushFor) * (1.0f - glm::smoothstep(0.2f, 0.5f, m_pushFor));
        const glm::vec3 foot = glm::mix(aboveFloor(glm::mix(glm::mix(treading, trailing, m_swimAdrift), kick, m_swimStroking)),
                                        m_pushAt + right * (sideSign * 0.13f), planted);
        // The knees down and out as the heels come up
        const glm::vec3 kneePole =
            glm::normalize(glm::mix(front + right * (sideSign * 0.6f), front * 0.8f + right * (sideSign * 0.6f), m_swimStroking));
        const TwoBoneIKResult leg = SolveTwoBoneIK(hip, foot, kneePole, m_rig.upperLegLength, m_rig.lowerLegLength);
        const glm::vec3 kneeHinge = glm::cross(leg.jointPosition - hip, leg.endPosition - leg.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperLeg[side], SegmentFrame(m_rig.upperLeg[side], hip, leg.jointPosition, kneeHinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerLeg[side], SegmentFrame(m_rig.lowerLeg[side], leg.jointPosition, leg.endPosition, kneeHinge));
        // Pointed, long and together
        const float kicking = glm::smoothstep(0.0f, 0.3f, legKey.x + 0.97f);
        const glm::vec3 pointed = glm::normalize(glm::mix(-up, front * 0.3f + right * (sideSign * 0.8f) - up * 0.2f, kicking));
        const glm::vec3 toes = glm::normalize(glm::mix(glm::normalize(front - up * m_swimAdrift), pointed, m_swimStroking));
        m_pose.SetGlobal(m_skeleton, m_rig.foot[side], FootFrame(leg.endPosition, toes, up + front));
        FootState& placed = m_feet[static_cast<size_t>(side)];
        placed.position = placed.plant = placed.swingFrom = leg.endPosition;
        placed.planted = false;
        placed.holding = false;
        placed.inSwing = false;
    }
}

void PlayerBody::SetSeat(bool seated, const glm::vec3& hips, const glm::quat& turn, float floorBelow)
{
    m_seated = seated;
    // Kept while it gets up out of it
    if (!seated)
    {
        return;
    }
    m_seatHips = hips;
    m_seatTurn = turn;
    m_seatFloor = floorBelow;
}

void PlayerBody::SitPath(float in, float& across, float& down, float& lean)
{
    // Down onto it: back over the seat as the knees bend. Up from it: forward first, then up
    in = std::clamp(in, 0.0f, 1.0f);
    across = glm::smoothstep(0.1f, 0.9f, in);
    down = glm::smoothstep(0.0f, 0.95f, in);
    lean = std::sin(glm::pi<float>() * std::pow(in, 1.25f)) * 0.6f;
}

void PlayerBody::UpdateSit(const PlayerView& view)
{
    // Sitting: the hips on the seat, the back upright against its back
    m_pose.ResetToBind(m_skeleton);
    m_flatness = 0.0f;
    m_crouchness = 0.0f;
    m_groundNormal = glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 seatFront = m_seatTurn * glm::vec3(0.0f, 0.0f, -1.0f);
    m_bodyYaw = std::atan2(seatFront.x, -seatFront.z);
    // The head where the view looks, against the seat
    const glm::vec3 look = glm::inverse(m_seatTurn) * glm::vec3(std::sin(view.yaw) * std::cos(view.pitch), std::sin(view.pitch),
                                                                -std::cos(view.yaw) * std::cos(view.pitch));
    const float turnHead = std::clamp(std::atan2(-look.x, -look.z), -1.3f, 1.3f);
    const float nod = std::clamp(std::asin(std::clamp(look.y, -1.0f, 1.0f)), -0.8f, 0.7f);
    m_pose.Local(m_rig.neck).rotation = glm::angleAxis(turnHead * 0.45f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(nod * 0.45f, glm::vec3(1.0f, 0.0f, 0.0f));
    m_pose.Local(m_rig.head).rotation = glm::angleAxis(turnHead * 0.55f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(nod * 0.55f, glm::vec3(1.0f, 0.0f, 0.0f));

    // Placed in the seat's frame
    float across = 1.0f;
    float down = 1.0f;
    float lean = 0.0f;
    SitPath(m_sitIn, across, down, lean);
    const glm::quat turned = glm::normalize(glm::slerp(m_sitFromTurn, m_seatTurn, glm::smoothstep(0.0f, 0.7f, m_sitIn)));
    const glm::vec3 seatHips = glm::mix(m_sitFromHips, m_seatHips, glm::vec3(across, down, across));
    // Bent forward from the hips on the way
    const glm::quat bent = turned * glm::angleAxis(-lean, glm::vec3(1.0f, 0.0f, 0.0f));
    m_rootPosition = seatHips;
    m_pose.ComputeGlobals(m_skeleton, glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(bent));
    m_rootPosition += seatHips - m_pose.GlobalPosition(m_rig.pelvis);
    const glm::mat4 root = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(bent);
    m_pose.ComputeGlobals(m_skeleton, root);
    m_lastRoot = glm::translate(glm::mat4(1.0f), m_rootPosition) * glm::mat4_cast(turned);

    const glm::vec3 up = turned * glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 front = turned * glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 right = turned * glm::vec3(1.0f, 0.0f, 0.0f);
    // The hands on the thighs, a little forward of the hips
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const glm::vec3 shoulder = m_pose.GlobalPosition(m_rig.shoulder[side]);
        const glm::vec3 hand = seatHips + front * (m_rig.upperLegLength * 0.62f) + right * (sideSign * 0.17f) + up * 0.12f;
        const glm::vec3 elbowPole = glm::normalize(-front * 0.6f + right * (sideSign * 0.5f) - up * 0.3f);
        const TwoBoneIKResult arm = SolveTwoBoneIK(shoulder, hand, elbowPole, m_rig.upperArmLength, m_rig.lowerArmLength);
        const glm::vec3 elbowHinge = glm::cross(arm.jointPosition - shoulder, arm.endPosition - arm.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperArm[side], SegmentFrame(m_rig.upperArm[side], shoulder, arm.jointPosition, elbowHinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerArm[side], SegmentFrame(m_rig.lowerArm[side], arm.jointPosition, arm.endPosition, elbowHinge));
        // Palm down on the thigh, the fingers on along it towards the knee
        const glm::vec3 along = glm::normalize(front - up * 0.25f);
        const glm::vec3 palmFront = glm::cross(along, up * (side == kLeft ? -1.0f : 1.0f));
        m_pose.SetGlobal(m_skeleton, m_rig.hand[side],
                         SegmentFrame(m_rig.hand[side], arm.endPosition, arm.endPosition + along * 0.1f, glm::cross(along, palmFront)));
        m_palmFace[static_cast<size_t>(side)] = -up;
        m_hands[static_cast<size_t>(side)].position = arm.endPosition;
    }
    // The legs: the knees forward over the seat's edge
    for (int side = 0; side < 2; ++side)
    {
        const float sideSign = side == kLeft ? -1.0f : 1.0f;
        const glm::vec3 hip = m_pose.GlobalPosition(m_rig.upperLeg[side]);
        // Planted between where it stood and where it sits
        const glm::vec3 seated = hip + front * (m_rig.upperLegLength * 0.92f) + right * (sideSign * 0.04f) - up * std::max(m_seatFloor - m_rig.ankleHeight, 0.2f);
        glm::vec3 stood = m_sitFromHips + right * (sideSign * 0.11f);
        stood.y = m_seatHips.y - m_seatFloor + m_rig.ankleHeight;
        const float step = glm::smoothstep(side == kLeft ? 0.0f : 0.2f, side == kLeft ? 0.6f : 0.8f, m_sitIn);
        glm::vec3 foot = m_sitIn >= 1.0f ? seated : glm::mix(stood, seated, step);
        if (m_sitIn < 1.0f)
        {
            foot.y = std::max(foot.y, stood.y) + 0.05f * std::sin(glm::pi<float>() * step);
        }
        const glm::vec3 kneePole = glm::normalize(front + up * 0.4f);
        const TwoBoneIKResult leg = SolveTwoBoneIK(hip, foot, kneePole, m_rig.upperLegLength, m_rig.lowerLegLength);
        const glm::vec3 kneeHinge = glm::cross(leg.jointPosition - hip, leg.endPosition - leg.jointPosition);
        m_pose.SetGlobal(m_skeleton, m_rig.upperLeg[side], SegmentFrame(m_rig.upperLeg[side], hip, leg.jointPosition, kneeHinge));
        m_pose.SetGlobal(m_skeleton, m_rig.lowerLeg[side], SegmentFrame(m_rig.lowerLeg[side], leg.jointPosition, leg.endPosition, kneeHinge));
        m_pose.SetGlobal(m_skeleton, m_rig.foot[side], FootFrame(leg.endPosition, front, up));
        FootState& placed = m_feet[static_cast<size_t>(side)];
        placed.position = placed.plant = placed.swingFrom = leg.endPosition;
        placed.planted = false;
        placed.holding = false;
        placed.inSwing = false;
    }
}

void PlayerBody::Collapse(const glm::vec3& impulse)
{
    if (!m_built || m_ragdoll.Active())
    {
        return;
    }
    m_ragdoll.Start(m_skeleton, m_pose, m_poseBefore, m_frameSeconds, m_carriedVelocity, impulse);
}

std::vector<PlayerBody::CorpsePart> PlayerBody::LeaveCorpse(Scene& scene, glm::vec3& middle) const
{
    std::vector<CorpsePart> left;
    glm::vec3 sum{0.0f};
    for (const Part& part : m_parts)
    {
        const Transform* where = scene.GetTransform(part.entity);
        const MeshRenderer* renderer = scene.GetMeshRenderer(part.entity);
        if (where == nullptr || renderer == nullptr || !renderer->visible)
        {
            continue;
        }
        const Transform copy = *where;
        const MeshHandle mesh = renderer->mesh;
        const Material material = renderer->material;
        CorpsePart piece;
        piece.entity = scene.CreateMeshEntity("corpse", copy, mesh, material);
        left.push_back(std::move(piece));
        sum += copy.position;
    }
    // The suit's pieces
    static int s_corpses = 0;
    for (const SuitPiece& worn : m_suit)
    {
        const Transform* where = scene.GetTransform(worn.entity);
        const MeshRenderer* renderer = scene.GetMeshRenderer(worn.entity);
        if (where == nullptr || renderer == nullptr || !renderer->visible)
        {
            continue;
        }
        const Transform copy = *where;
        const Material material = renderer->material;
        MeshHandle mesh = renderer->mesh;
        CorpsePart piece;
        if (worn.bone == kInvalidBone && m_meshes != nullptr && !m_suitSkinning.empty())
        {
            piece.shape = worn.coloured;
            AABB bounds;
            SkinSuitPiece(worn, copy.position, piece.shape.vertices, bounds);
            mesh = m_meshes->Upload(piece.shape, "corpse_suit_" + std::to_string(s_corpses++));
            piece.own = mesh;
            // The cloth, or the clothes under it
            piece.soft = worn.asset != nullptr && worn.asset->print.empty() && (worn.asset->atlas == 1 || worn.asset->atlas == 3);
        }
        else if (worn.asset != nullptr && worn.asset->print.empty())
        {
            piece.hard = &worn.asset->mesh;
        }
        piece.entity = scene.CreateMeshEntity("corpse", copy, mesh, material);
        left.push_back(std::move(piece));
        sum += copy.position;
    }
    middle = left.empty() ? glm::vec3(0.0f) : sum / static_cast<float>(left.size());
    return left;
}

// The crew suit
void PlayerBody::BuildSuit(Scene& scene, MeshLibrary& meshes, const SuitAsset& suit)
{
    m_meshes = &meshes;
    // Its bones, by name, as this skeleton's
    m_suitBones.assign(suit.bones.size(), kInvalidBone);
    for (size_t i = 0; i < suit.bones.size(); ++i)
    {
        m_suitBones[i] = m_skeleton.Find(suit.bones[i]);
    }
    SetSuitBind(suit.armDegrees, suit.legDegrees);
    for (int side = 0; side < 2; ++side)
    {
        const auto tipOf = [&](int digit, float close) -> std::optional<glm::vec3>
        {
            std::array<const SuitJoint*, 3> joints{};
            for (const SuitJoint& joint : suit.joints)
            {
                if (joint.hand == side && joint.digit == digit && joint.link >= 0 && joint.link < 3)
                {
                    joints[static_cast<size_t>(joint.link)] = &joint;
                }
            }
            if (joints[0] == nullptr || joints[1] == nullptr || joints[2] == nullptr)
            {
                return std::nullopt;
            }
            const glm::vec3 last = joints[2]->at - joints[1]->at;
            const glm::vec3 tip = joints[2]->at + last * 0.8f + glm::normalize(last) * 0.006f;
            const glm::mat4 bent = joints[0]->Turned(close) * joints[1]->Turned(close) * joints[2]->Turned(close);
            return glm::vec3(m_suitInverseBind[static_cast<size_t>(m_rig.hand[side])] * bent * glm::vec4(tip, 1.0f));
        };
        m_pointTip[static_cast<size_t>(side)] = tipOf(1, kPointClose).value_or(glm::vec3(0.0f));
        const std::optional<glm::vec3> finger = tipOf(1, cv_workClose.Get());
        const std::optional<glm::vec3> thumb = tipOf(0, cv_pinchThumb.Get());
        m_pinchTip[static_cast<size_t>(side)] = finger.has_value() && thumb.has_value() ? (*finger + *thumb) * 0.5f : glm::vec3(0.0f);
    }
    WearSuitLook(m_suitLook);
    static int s_bodies = 0;
    const int self = s_bodies++;
    const std::string look = m_suitLook.Key();
    for (const SuitPartAsset& part : suit.parts)
    {
        SuitPiece piece;
        piece.asset = &part;
        const Material material = SuitMaterial(part, m_suitLook, *m_textures);
        if (part.bone >= 0 && static_cast<size_t>(part.bone) < m_suitBones.size())
        {
            // Rigid: one mesh for every body in the same look
            piece.bone = m_suitBones[static_cast<size_t>(part.bone)];
            piece.mesh = meshes.Upload(SuitMesh(suit, part, m_suitLook), "suit_" + part.name + "_" + look);
        }
        else
        {
            piece.coloured = SuitMesh(suit, part, m_suitLook);
            if (part.atlas == 3)
            {
                // The coverall's top, round the neck and down the breast
                constexpr float kFrom = 1.46f;
                constexpr float kHalfWidth = 0.17f;
                SuitPiece top = piece;
                top.coloured.indices.clear();
                std::vector<uint32_t> rest;
                rest.reserve(piece.coloured.indices.size());
                for (size_t i = 0; i + 2 < piece.coloured.indices.size(); i += 3)
                {
                    bool high = true;
                    for (size_t k = 0; k < 3; ++k)
                    {
                        const glm::vec3& at = piece.coloured.vertices[piece.coloured.indices[i + k]].position;
                        high = high && at.y > kFrom && std::abs(at.x) < kHalfWidth;
                    }
                    std::vector<uint32_t>& to = high ? top.coloured.indices : rest;
                    to.insert(to.end(), piece.coloured.indices.begin() + static_cast<std::ptrdiff_t>(i), piece.coloured.indices.begin() + static_cast<std::ptrdiff_t>(i + 3));
                }
                piece.coloured.indices = std::move(rest);
                top.mesh = meshes.CreateSkinned(top.coloured, "suit_" + part.name + "_top_" + std::to_string(self));
                top.entity = scene.CreateMeshEntity("suit_" + part.name + "_top", Transform{}, top.mesh, material);
                top.hiddenInFirstPerson = true;
                m_suit.push_back(std::move(top));
            }
            piece.mesh = meshes.CreateSkinned(piece.coloured, "suit_" + part.name + "_" + std::to_string(self));
        }
        ShareTwist(piece, suit);
        piece.entity = scene.CreateMeshEntity("suit_" + part.name, Transform{}, piece.mesh, material);
        // Nobody sees their own helmet from inside it, nor the seal under it
        piece.hiddenInFirstPerson = piece.bone == m_rig.head || piece.bone == m_rig.neck || part.name == "NeckGaiter" || part.name == "WorkHood" || part.name == "WorkWarmer";
        m_suit.push_back(std::move(piece));
    }
    for (const PropKit::Part& part : PropKit::Find("suit_port"))
    {
        const std::string name = "suit_port_" + std::to_string(m_armPort.size());
        m_armPort.push_back(scene.CreateMeshEntity(name, Transform{}, meshes.Upload(part.mesh, name), FacilityMap::PartMaterial(part.kind)));
    }
    m_suitPrinted.clear();
    PrintSuit(scene);
    PRED_LOG_INFO(Animation, "Player body: the crew suit, {} pieces", m_suit.size());
}

namespace
{
// How many places along a forearm turn, each a little further than the one before
constexpr size_t kForearmTwists = 4;
} // namespace

void PlayerBody::ShareTwist(SuitPiece& piece, const SuitAsset& suit)
{
    for (int side = 0; side < 2; ++side)
    {
        const BoneIndex fore = m_rig.lowerArm[side];
        const auto found = std::find(m_suitBones.begin(), m_suitBones.end(), fore);
        if (found == m_suitBones.end())
        {
            continue;
        }
        const auto from = static_cast<uint8_t>(found - m_suitBones.begin());
        const size_t first = suit.bones.size() + static_cast<size_t>(side) * kForearmTwists;
        const glm::vec3 elbow = glm::vec3(m_suitBind[static_cast<size_t>(fore)][3]);
        const glm::vec3 wrist = glm::vec3(m_suitBind[static_cast<size_t>(m_rig.hand[side])][3]);
        const glm::vec3 along = wrist - elbow;
        const auto share = [&](const glm::vec3& at) { return glm::smoothstep(0.12f, 0.8f, glm::dot(at - elbow, along) / std::max(glm::dot(along, along), 1e-6f)); };
        if (piece.bone == fore)
        {
            const AABB bounds = piece.asset->mesh.ComputeBounds();
            piece.twists = share((bounds.min + bounds.max) * 0.5f) > 0.6f ? side : -1;
            continue;
        }
        if (piece.bone != kInvalidBone)
        {
            continue;
        }
        const std::vector<SkinWeights>& was = piece.weights.empty() ? piece.asset->weights : piece.weights;
        if (std::none_of(was.begin(), was.end(), [&](const SkinWeights& w) { return std::any_of(w.bone.begin(), w.bone.end(), [&](uint8_t b) { return b == from; }); }))
        {
            continue;
        }
        std::vector<SkinWeights> now = was;
        // Armour and seals turn as one, not along their length
        const bool stiff = piece.asset->upgrade == "plating" || piece.asset->upgrade == "seals";
        glm::vec3 middle(0.0f);
        float counted = 0.0f;
        for (size_t v = 0; stiff && v < now.size() && v < piece.coloured.vertices.size(); ++v)
        {
            for (size_t k = 0; k < 4; ++k)
            {
                if (now[v].bone[k] == from && now[v].weight[k] > 0.5f)
                {
                    middle += piece.coloured.vertices[v].position;
                    counted += 1.0f;
                }
            }
        }
        middle /= std::max(counted, 1.0f);
        for (size_t v = 0; v < now.size() && v < piece.coloured.vertices.size(); ++v)
        {
            // Between two of the turns along it, the first of them the forearm's own
            const float along4 = share(stiff && counted > 0.0f ? middle : piece.coloured.vertices[v].position) * static_cast<float>(kForearmTwists);
            const size_t under = std::min(static_cast<size_t>(along4), kForearmTwists - 1);
            const float part = along4 - static_cast<float>(under);
            const uint8_t low = under == 0 ? from : static_cast<uint8_t>(first + under - 1);
            const auto to = static_cast<uint8_t>(first + under);
            for (size_t k = 0; k < 4; ++k)
            {
                if (now[v].bone[k] != from || now[v].weight[k] <= 0.0f)
                {
                    continue;
                }
                const float moved = now[v].weight[k] * part;
                const size_t least = static_cast<size_t>(std::min_element(now[v].weight.begin(), now[v].weight.end()) - now[v].weight.begin());
                if (least == k || now[v].weight[least] > 0.02f)
                {
                    // No room for both: whichever it is more of
                    now[v].bone[k] = part > 0.5f ? to : low;
                }
                else
                {
                    now[v].bone[k] = low;
                    now[v].weight[k] += now[v].weight[least] - moved;
                    now[v].bone[least] = to;
                    now[v].weight[least] = moved;
                }
                break;
            }
        }
        piece.weights = std::move(now);
    }
}

void PlayerBody::SetSuitPrint(Scene& scene, const std::string& name, int number)
{
    char text[8];
    std::snprintf(text, sizeof(text), "%02d", std::clamp(number, 0, 99));
    if (name == m_suitName && text == m_suitNumber)
    {
        return;
    }
    m_suitName = name;
    m_suitNumber = text;
    PrintSuit(scene);
}

void PlayerBody::SetLampLit(Scene& scene, bool lit)
{
    if (lit == m_lampLit)
    {
        return;
    }
    m_lampLit = lit;
    for (const SuitPiece& piece : m_suit)
    {
        if (piece.asset->finish != SuitPartAsset::Finish::Lit)
        {
            continue;
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(piece.entity))
        {
            renderer->material.emissive = lit ? glm::vec3(3.2f, 3.1f, 2.8f) : glm::vec3(0.0f);
        }
    }
}

std::optional<glm::vec3> PlayerBody::LampPoint(const Scene& scene) const
{
    for (const SuitPiece& piece : m_suit)
    {
        const Transform* at = piece.asset->finish == SuitPartAsset::Finish::Lit && piece.bone != kInvalidBone && SuitPieceShown(piece) ? scene.GetTransform(piece.entity) : nullptr;
        if (at == nullptr || piece.asset->mesh.vertices.empty())
        {
            continue;
        }
        const AABB box = piece.asset->mesh.ComputeBounds();
        return at->position + at->rotation * ((box.min + box.max) * 0.5f);
    }
    return std::nullopt;
}

void PlayerBody::PrintSuit(Scene& scene)
{
    // Each printed patch's print
    if (m_textures == nullptr)
    {
        return;
    }
    const std::string printed = m_suitName + "|" + m_suitNumber;
    if (printed == m_suitPrinted)
    {
        return;
    }
    m_suitPrinted = printed;
    for (const SuitPiece& piece : m_suit)
    {
        const std::string& print = piece.asset->print;
        MeshRenderer* renderer = print.empty() ? nullptr : scene.GetMeshRenderer(piece.entity);
        if (renderer == nullptr)
        {
            continue;
        }
        const std::string& text = print == "name" ? m_suitName : print == "number" ? m_suitNumber : std::string();
        renderer->material.baseColorTexture = SuitPrint(print, text, piece.asset->printAspect, *m_textures);
    }
}

bool PlayerBody::SuitPieceShown(const SuitPiece& piece) const
{
    // The work clothes and the bare head only without the suit
    if (piece.asset != nullptr && piece.asset->WorkClothes() == m_suited)
    {
        return false;
    }
    if (piece.asset == nullptr || piece.asset->upgrade.empty())
    {
        return true;
    }
    const auto found = m_suitTiers.find(piece.asset->upgrade);
    const int tier = found != m_suitTiers.end() ? found->second : 0;
    return tier >= piece.asset->tierMin && tier <= piece.asset->tierMax;
}

glm::mat4 PlayerBody::SuitHead() const
{
    // The head's turn against the chest, as posed and as modelled
    constexpr float kMostDown = glm::radians(45.0f);
    constexpr float kMostOther = glm::radians(75.0f);
    const glm::mat4 chest = m_pose.Global(m_rig.chest);
    const glm::mat4 head = m_pose.Global(m_rig.head);
    const glm::mat4 bindChest = glm::inverse(m_suitInverseBind[static_cast<size_t>(m_rig.chest)]);
    const glm::mat4 bindHead = glm::inverse(m_suitInverseBind[static_cast<size_t>(m_rig.head)]);
    const glm::mat4 restRelative = glm::inverse(bindChest) * bindHead;
    const glm::mat4 nowRelative = glm::inverse(chest) * head;
    glm::quat turn = glm::normalize(glm::quat_cast(glm::mat3(nowRelative)) * glm::inverse(glm::quat_cast(glm::mat3(restRelative))));
    if (turn.w < 0.0f)
    {
        turn = -turn;
    }
    const float angle = 2.0f * std::acos(std::min(turn.w, 1.0f));
    const bool chinDown = turn.x < 0.0f && std::abs(turn.x) > 0.5f * glm::length(glm::vec3(turn.x, turn.y, turn.z));
    const float most = chinDown ? kMostDown : kMostOther;
    if (angle > most)
    {
        turn = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), turn, most / angle));
    }
    glm::mat4 held = glm::mat4_cast(turn * glm::quat_cast(glm::mat3(restRelative)));
    held[3] = nowRelative[3];
    return chest * held;
}

void PlayerBody::SkinSuitPiece(const SuitPiece& piece, const glm::vec3& origin, std::vector<MeshVertex>& out, AABB& bounds) const
{
    SkinMesh(piece.coloured, piece.weights.empty() ? piece.asset->weights : piece.weights, m_suitSkinning, out, bounds);
    for (MeshVertex& vertex : out)
    {
        vertex.position -= origin;
    }
    bounds.min -= origin;
    bounds.max -= origin;
}

void PlayerBody::UpdateGrip(float dt, bool swimming)
{
    // What each hand closes on
    const bool climbing = ArmsAreClimbing();
    const bool lying = m_ragdoll.Active();
    constexpr float kRungClose = 0.75f;
    float want[2] = {0.0f, 0.0f};
    want[1] = climbing || m_hasWeapon ? kRungClose : 0.0f;
    const bool longGun = m_weaponVisual.supportGrip.z - m_weaponVisual.triggerGrip.z > 0.08f;
    want[0] = climbing ? kRungClose : m_hasWeapon ? cv_cupClose.Get() * m_supportRejoin : 0.0f;
    // The index finger and thumb go with the rest unless the weapon says otherwise
    float wantIndex[2] = {want[0], want[1]};
    float wantThumb[2] = {want[0], want[1]};
    // Wrapped round as far as the thing's own thickness lets them, never through it
    const auto closeOn = [](float wide) { return std::clamp(1.0f - (wide - cv_fingerFitWide.Get()) * cv_fingerFitRate.Get(), 0.35f, 1.0f); };
    if (m_hasWeapon && !climbing)
    {
        want[1] = closeOn(m_weaponVisual.gripWide);
        wantThumb[1] = cv_triggerThumb.Get();
        // Along the trigger, and through it while firing
        wantIndex[1] = cv_triggerIndex.Get() + cv_triggerPull.Get() * glm::clamp(m_weaponPose.kick * 1.6f, 0.0f, 1.0f);
        // Off the grip it takes hold of the bolt or a round, every finger alike
        want[1] = glm::mix(want[1], cv_awayClose.Get(), m_handAway[1]);
        wantIndex[1] = glm::mix(wantIndex[1], cv_awayClose.Get(), m_handAway[1]);
        wantThumb[1] = glm::mix(wantThumb[1], cv_awayThumb.Get(), m_handAway[1]);
        if (longGun)
        {
            want[0] = glm::mix(closeOn(m_weaponVisual.supportWide) * m_supportRejoin, cv_pinchClose.Get(), m_handAway[0]);
            wantIndex[0] = want[0];
            wantThumb[0] = glm::mix(cv_supportThumb.Get() * m_supportRejoin, cv_pinchThumb.Get(), m_handAway[0]);
        }
        else
        {
            want[0] = glm::mix(want[0], cv_pinchClose.Get(), m_handAway[0]);
            wantIndex[0] = want[0];
            wantThumb[0] = glm::mix(cv_cupThumb.Get() * m_supportRejoin, cv_pinchThumb.Get(), m_handAway[0]);
        }
    }
    else if (m_hasHeldItem && !climbing)
    {
        const glm::vec3& size = m_itemHold.size;
        const float middling = size.x + size.y + size.z - std::max({size.x, size.y, size.z}) - std::min({size.x, size.y, size.z});
        const bool edge = m_itemHold.grip == HoldGrip::Edge;
        const float fingers = m_itemHold.grip == HoldGrip::Fist ? closeOn(middling) : edge ? glm::mix(cv_edgeClose.Get(), std::min(0.42f, std::min({size.x, size.y, size.z}) * 12.0f), NarrowEdge(size)) : cv_sideClose.Get();
        const float thumb = edge ? cv_edgeThumb.Get() * (1.0f - 0.5f * NarrowEdge(size) * glm::smoothstep(0.02f, 0.035f, std::min({size.x, size.y, size.z}))) : fingers;
        for (int side = HoldingWithBoth() ? kLeft : kRight; side <= kRight; ++side)
        {
            want[side] = wantIndex[side] = fingers;
            wantThumb[side] = thumb;
        }
        if (m_itemPose.left > 0.4f)
        {
            want[kLeft] = wantIndex[kLeft] = m_itemPose.leftGrip == WorkGrip::Fist ? 0.65f : m_itemPose.leftGrip == WorkGrip::Point ? 0.85f : cv_workClose.Get();
            wantThumb[kLeft] = m_itemPose.leftGrip == WorkGrip::Fist ? 0.6f : m_itemPose.leftGrip == WorkGrip::Point ? 0.7f : cv_pinchThumb.Get();
            if (m_itemPose.leftGrip == WorkGrip::Point)
            {
                wantIndex[kLeft] = 0.08f;
            }
        }
        // Its fist closed as the forearm is held up
        if (m_itemPose.arm > 0.3f)
        {
            want[kRight] = wantIndex[kRight] = 0.7f;
            wantThumb[kRight] = 0.6f;
        }
    }
    // It comes up already held
    const bool fresh = std::exchange(m_itemFresh, false) && m_hasHeldItem && !climbing;
    for (int side = 0; side < 2; ++side)
    {
        // Off the gun, to swim with
        if (swimming && side == kLeft && m_hasWeapon && m_swimFree >= 0.5f)
        {
            want[side] = 0.0f;
        }
        // Swimming, an empty hand cupped a little, the fingers together
        if (swimming && want[side] < 0.12f)
        {
            want[side] = 0.12f;
        }
        if (lying)
        {
            want[side] = 0.3f;
        }
        // Flat on a forearm crawling, the fingers relaxed and together
        if (m_flatness > 0.5f && want[side] < 0.05f)
        {
            want[side] = 0.05f;
        }
        // Sitting, resting on the thighs
        if (m_seated || m_rising)
        {
            want[side] = 0.2f;
        }
        // Out to something being used
        const Reach& reach = m_reach[static_cast<size_t>(side)];
        const bool reaching = reach.out > 0.25f && !lying;
        if (reaching)
        {
            const bool there = reach.out > 0.9f && reach.off <= 0.0f;
            want[side] = reach.grip == WorkGrip::Point ? 0.85f : there ? (reach.grip == WorkGrip::Fist ? 0.65f : reach.grip == WorkGrip::Side ? 0.22f : cv_workClose.Get()) : 0.15f;
            wantIndex[side] = reach.grip == WorkGrip::Point ? kPointClose : want[side];
            wantThumb[side] = reach.grip == WorkGrip::Point ? 0.7f : there ? cv_pinchThumb.Get() : 0.15f;
        }
        // Whatever overrides the hand as a whole closes the index finger and thumb with it
        const bool onGun = m_hasWeapon && !climbing && !lying && !m_seated && !m_rising && (side == kRight || (swimming ? m_swimFree < 0.5f : m_flatness <= 0.5f));
        if (!onGun && (swimming || lying || m_flatness > 0.5f || m_seated || m_rising))
        {
            wantIndex[side] = want[side];
            wantThumb[side] = want[side];
        }
        // On the thing held, as far as its own shape lets each finger
        const bool onItem = m_hasHeldItem && !m_hasWeapon && !climbing && !swimming && !lying && m_flatness < 0.5f && !m_seated && !m_rising && !m_heldShape.Empty() &&
                            (side == kRight ? m_itemPose.shown && m_itemPose.arm <= 0.3f : HoldingWithBoth() || (m_itemPose.left > 0.4f && m_itemPose.place <= 0.0f));
        // A pistol's support hand is round the firing hand, not the weapon
        const bool cupping = side == kLeft && m_weaponVisual.supportGrip.z - m_weaponVisual.triggerGrip.z <= 0.08f && m_handAway[kLeft] < 0.5f;
        const bool fitted = (reaching && reach.out > 0.8f && reach.off <= 0.0f && reach.round != nullptr) || (onItem && !reaching) || (!reaching && onGun && !m_gunAt[static_cast<size_t>(side)].shape.Empty() && !cupping && (side == kRight || m_supportRejoin > 0.6f));
        float& weight = m_fingerFit[static_cast<size_t>(side)].weight;
        weight = fresh && onItem ? 1.0f : std::clamp(weight + (fitted ? dt : -dt) * 8.0f, 0.0f, 1.0f);
        // A hand closes in about a tenth of a second and opens a little slower
        const auto ease = [&](float& value, float target, float closeRate)
        {
            const float rate = target > value ? closeRate : 7.0f;
            value += (target - value) * (fresh ? 1.0f : std::min(dt * rate, 1.0f));
        };
        ease(m_grip[static_cast<size_t>(side)], want[side], 12.0f);
        ease(m_gripThumb[static_cast<size_t>(side)], wantThumb[side], 12.0f);
        // A trigger finger is quick
        ease(m_gripIndex[static_cast<size_t>(side)], wantIndex[side], 30.0f);
    }
}

void PlayerBody::SuitFrames()
{
    // Each bone as the suit takes it now
    m_suitFrames.resize(static_cast<size_t>(m_skeleton.BoneCount()));
    for (int b = 0; b < m_skeleton.BoneCount(); ++b)
    {
        m_suitFrames[static_cast<size_t>(b)] = m_pose.Global(static_cast<BoneIndex>(b));
    }
    if (m_skeleton.IsValid(m_rig.head))
    {
        m_suitFrames[static_cast<size_t>(m_rig.head)] = SuitHead();
    }
    const auto at = [](const glm::mat4& m) { return glm::vec3(m[3]); };
    const auto rotationOf = [](const glm::mat4& m) { return glm::normalize(glm::quat_cast(glm::mat3(m))); };
    // A bone set turned as \`turn\` from the model, where it is now
    const auto setTurned = [&](BoneIndex bone, const glm::quat& turn)
    {
        glm::mat4 frame = glm::mat4_cast(glm::normalize(turn * rotationOf(m_suitBind[static_cast<size_t>(bone)])));
        frame[3] = glm::vec4(at(m_pose.Global(bone)), 1.0f);
        m_suitFrames[static_cast<size_t>(bone)] = frame;
    };
    const auto turnOf = [&](BoneIndex bone)
    {
        return glm::normalize(rotationOf(m_suitFrames[static_cast<size_t>(bone)]) * glm::inverse(rotationOf(m_suitBind[static_cast<size_t>(bone)])));
    };
    if (m_ragdoll.Active())
    {
        // Fallen, every bone's frame is the ragdoll's, pointed at its first child
        const auto basis = [](glm::vec3 up, glm::vec3 across)
        {
            up = glm::normalize(up + glm::vec3(1e-6f));
            across = across - up * glm::dot(across, up);
            across = glm::length(across) > 1e-5f ? glm::normalize(across) : glm::vec3(1.0f, 0.0f, 0.0f);
            return glm::normalize(glm::quat_cast(glm::mat3(across, up, glm::cross(across, up))));
        };
        const auto bindAt = [&](BoneIndex bone) { return at(m_suitBind[static_cast<size_t>(bone)]); };
        const auto nowAt = [&](BoneIndex bone) { return at(m_pose.Global(bone)); };
        const auto trunk = [&](BoneIndex bone, BoneIndex up, BoneIndex acrossFrom, BoneIndex acrossTo)
        {
            if (!m_skeleton.IsValid(bone) || !m_skeleton.IsValid(up) || !m_skeleton.IsValid(acrossFrom) || !m_skeleton.IsValid(acrossTo))
            {
                return;
            }
            const glm::quat then = basis(bindAt(up) - bindAt(bone), bindAt(acrossTo) - bindAt(acrossFrom));
            const glm::quat now = basis(nowAt(up) - nowAt(bone), nowAt(acrossTo) - nowAt(acrossFrom));
            setTurned(bone, now * glm::inverse(then));
        };
        trunk(m_rig.pelvis, m_rig.spine, m_rig.upperLeg[0], m_rig.upperLeg[1]);
        trunk(m_rig.spine, m_rig.chest, m_rig.shoulder[0], m_rig.shoulder[1]);
        trunk(m_rig.chest, m_rig.neck, m_rig.shoulder[0], m_rig.shoulder[1]);
        trunk(m_rig.neck, m_rig.head, m_rig.shoulder[0], m_rig.shoulder[1]);
        if (m_skeleton.IsValid(m_rig.head) && m_skeleton.IsValid(m_rig.neck))
        {
            setTurned(m_rig.head, turnOf(m_rig.neck));
        }
        for (int side = 0; side < 2; ++side)
        {
            if (m_skeleton.IsValid(m_rig.shoulder[side]) && m_skeleton.IsValid(m_rig.chest))
            {
                setTurned(m_rig.shoulder[side], turnOf(m_rig.chest));
            }
        }
    }
    else if (m_flatness < 0.99f)
    {
        // Reaching with one shoulder turns the chest that way and leans it in
        constexpr float kChestTurn = 0.62f;
        constexpr float kChestLean = 0.07f;
        const auto chest = static_cast<size_t>(m_rig.chest);
        const glm::mat4 was = m_suitFrames[chest];
        const glm::mat4 into = glm::inverse(was);
        const auto placed = [&](int side) { return glm::vec3(into * glm::vec4(at(m_pose.Global(m_rig.shoulder[side])), 1.0f)); };
        const auto rest = [&](int side) { return m_skeleton.GetBone(m_rig.shoulder[side]).bindLocal.position; };
        const float upright = 1.0f - m_flatness;
        const glm::vec3 across = placed(kRight) - placed(kLeft);
        glm::quat turn = glm::rotation(glm::normalize(rest(kRight) - rest(kLeft)), glm::normalize(across + glm::vec3(1e-6f, 0.0f, 0.0f)));
        const float angle = glm::angle(turn);
        turn = glm::angle(turn) > 1e-4f ? glm::angleAxis(std::min(angle, kChestTurn) * upright, glm::axis(turn)) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::vec3 lean = (placed(kLeft) + placed(kRight)) * 0.5f - turn * ((rest(kLeft) + rest(kRight)) * 0.5f);
        lean *= upright * std::min(1.0f, kChestLean / std::max(glm::length(lean), 1e-4f));
        m_suitFrames[chest] = was * glm::translate(glm::mat4(1.0f), lean) * glm::mat4_cast(turn);
        const glm::quat carried = turnOf(m_rig.chest);
        setTurned(m_rig.shoulder[kLeft], carried);
        setTurned(m_rig.shoulder[kRight], carried);
        // The waist goes half way with it
        glm::mat4& waist = m_suitFrames[static_cast<size_t>(m_rig.spine)];
        waist = waist * glm::translate(glm::mat4(1.0f), lean * 0.4f) * glm::mat4_cast(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), turn, 0.5f));
    }
    // An arm swings from how it hangs, not from along a body lying down
    const glm::vec3 across{std::cos(m_bodyYaw), 0.0f, std::sin(m_bodyYaw)};
    const glm::vec3 spine = glm::normalize(glm::vec3(m_pose.Global(m_rig.chest)[1]));
    const float over = std::atan2(glm::dot(spine, glm::vec3(std::sin(m_bodyYaw), 0.0f, -std::cos(m_bodyYaw))), spine.y);
    const glm::quat unbent = m_ragdoll.Active() ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f) : glm::angleAxis(over * glm::smoothstep(0.0f, 0.3f, m_flatness), across);
    // A bone carried on from the one above
    const auto carry = [&](BoneIndex bone, BoneIndex parent, const glm::vec3& thenWay, const glm::vec3& nowWay)
    {
        const size_t b = static_cast<size_t>(bone);
        const size_t p = static_cast<size_t>(parent);
        // How the bone above has turned since the model
        const bool shoulder = parent == m_rig.shoulder[0] || parent == m_rig.shoulder[1];
        const glm::quat parentTurn = glm::normalize((shoulder ? unbent : glm::quat(1.0f, 0.0f, 0.0f, 0.0f)) * glm::quat_cast(glm::mat3(m_suitFrames[p])) * glm::inverse(glm::quat_cast(glm::mat3(m_suitBind[p]))));
        const glm::vec3 then = parentTurn * glm::normalize(thenWay + glm::vec3(1e-6f));
        const glm::vec3 now = glm::normalize(nowWay + glm::vec3(1e-6f));
        // Swung the least way from the one to the other
        const glm::quat turn = glm::rotation(then, now) * parentTurn;
        glm::mat4 frame = glm::mat4_cast(glm::normalize(turn * glm::quat_cast(glm::mat3(m_suitBind[b]))));
        frame[3] = glm::vec4(at(m_pose.Global(bone)), 1.0f);
        m_suitFrames[b] = frame;
    };
    // A long bone
    const auto carryLimb = [&](BoneIndex bone, BoneIndex child, BoneIndex parent)
    {
        if (m_skeleton.IsValid(bone) && m_skeleton.IsValid(child) && m_skeleton.IsValid(parent))
        {
            carry(bone, parent, at(m_suitBind[static_cast<size_t>(child)]) - at(m_suitBind[static_cast<size_t>(bone)]),
                  at(m_pose.Global(child)) - at(m_pose.Global(bone)));
        }
    };
    for (int side = 0; side < 2; ++side)
    {
        carryLimb(m_rig.upperLeg[side], m_rig.lowerLeg[side], m_rig.pelvis);
        carryLimb(m_rig.lowerLeg[side], m_rig.foot[side], m_rig.upperLeg[side]);
        carryLimb(m_rig.upperArm[side], m_rig.lowerArm[side], m_rig.shoulder[side]);
        // Lying down, the arms are out to the sides and the forearms ahead
        if (m_flatness > 0.01f && !m_ragdoll.Active() && m_skeleton.IsValid(m_rig.hand[side]))
        {
            const glm::vec3 joint = at(m_pose.Global(m_rig.lowerArm[side]));
            const glm::vec3 upper = glm::normalize(joint - at(m_pose.Global(m_rig.upperArm[side])) + glm::vec3(1e-6f));
            const glm::vec3 fore = glm::normalize(at(m_pose.Global(m_rig.hand[side])) - joint + glm::vec3(1e-6f));
            const glm::vec3 bends = glm::cross(upper, fore);
            const float bent = glm::length(bends);
            const glm::quat turned = turnOf(m_rig.upperArm[side]);
            glm::vec3 crease = turned * glm::vec3(1.0f, 0.0f, 0.0f);
            crease -= upper * glm::dot(crease, upper);
            if (bent > 0.05f && glm::length(crease) > 0.05f)
            {
                const glm::vec3 wanted = bends / bent;
                crease = glm::normalize(crease);
                const float angle = std::atan2(glm::dot(glm::cross(crease, wanted), upper), glm::dot(crease, wanted));
                const float share = glm::smoothstep(0.05f, 0.9f, m_flatness) * glm::smoothstep(0.05f, 0.35f, bent);
                setTurned(m_rig.upperArm[side], glm::angleAxis(angle * share, upper) * turned);
            }
        }
        carryLimb(m_rig.lowerArm[side], m_rig.hand[side], m_rig.upperArm[side]);
        // The foot, by the way its toes point (its front)
        const BoneIndex foot = m_rig.foot[side];
        if (m_skeleton.IsValid(foot) && m_skeleton.IsValid(m_rig.lowerLeg[side]))
        {
            carry(foot, m_rig.lowerLeg[side], -glm::vec3(m_suitBind[static_cast<size_t>(foot)][2]), -glm::vec3(m_pose.Global(foot)[2]));
        }
        // A hand turned about its own length
        const BoneIndex hand = m_rig.hand[side];
        const float sure = glm::length(m_palmFace[static_cast<size_t>(side)]);
        if (!m_ragdoll.Active() && m_skeleton.IsValid(hand) && sure > 1e-3f)
        {
            glm::mat4& frame = m_suitFrames[static_cast<size_t>(hand)];
            const glm::vec3 along = glm::normalize(glm::vec3(frame[1]));
            glm::vec3 face = m_palmFace[static_cast<size_t>(side)] / sure;
            face -= along * glm::dot(face, along);
            if (glm::length(face) > 0.2f)
            {
                const glm::vec3 wanted = glm::normalize(face) * (side == kLeft ? 1.0f : -1.0f);
                const glm::vec3 mixed = glm::mix(glm::normalize(glm::vec3(frame[0])), wanted, std::min(sure, 1.0f));
                const glm::vec3 x = glm::length(mixed) > 1e-3f ? mixed : wanted;
                const glm::vec3 xSquare = glm::normalize(x - along * glm::dot(x, along));
                frame[0] = glm::vec4(xSquare, 0.0f);
                frame[1] = glm::vec4(along, 0.0f);
                frame[2] = glm::vec4(glm::cross(xSquare, along), 0.0f);
            }
        }
        if (m_ragdoll.Active())
        {
            if (m_skeleton.IsValid(m_rig.hand[side]) && m_skeleton.IsValid(m_rig.lowerArm[side]))
            {
                setTurned(m_rig.hand[side], turnOf(m_rig.lowerArm[side]));
            }
            if (m_skeleton.IsValid(foot) && m_skeleton.IsValid(m_rig.lowerLeg[side]))
            {
                setTurned(foot, turnOf(m_rig.lowerLeg[side]));
            }
        }
    }
    // Getting down and up, each part goes with the one above it and turns no faster than an arm can
    m_armEase = m_flatness > 0.01f ? 0.5f : std::max(m_armEase - m_frameSeconds, 0.0f);
    for (int side = 0; side < 2; ++side)
    {
        const std::array<BoneIndex, 3> parts{m_rig.upperArm[side], m_rig.lowerArm[side], m_rig.hand[side]};
        std::array<glm::quat, 3>& shown = m_armShown[static_cast<size_t>(side)];
        glm::quat above(1.0f, 0.0f, 0.0f, 0.0f);
        for (size_t part = 0; part < 3; ++part)
        {
            glm::mat4& frame = m_suitFrames[static_cast<size_t>(parts[part])];
            const glm::quat wanted = rotationOf(frame);
            glm::quat now = wanted;
            if (m_armShownSet && m_armEase > 0.0f && !m_placeLimbs && !m_ragdoll.Active())
            {
                const glm::vec3 y{0.0f, 1.0f, 0.0f};
                const glm::quat along = part < 2 ? glm::normalize(glm::rotation(glm::normalize(shown[part] * y), glm::normalize(wanted * y)) * shown[part]) : glm::normalize(above * shown[part]);
                const float apart = 2.0f * std::acos(std::min(std::abs(glm::dot(along, wanted)), 1.0f));
                const float most = 8.0f * m_frameSeconds;
                now = apart > most ? glm::normalize(glm::slerp(along, wanted, most / apart)) : wanted;
                const glm::vec4 place = frame[3];
                frame = glm::mat4_cast(now);
                frame[3] = place;
            }
            above = glm::normalize(now * glm::inverse(shown[part]));
            shown[part] = now;
        }
    }
    m_armShownSet = true;
}

void PlayerBody::PushSuit(Scene& scene)
{
    if (m_suit.empty() || m_meshes == nullptr)
    {
        if (!m_suitBind.empty())
        {
            SuitFrames();
        }
        return;
    }
    const SuitAsset* suit = SharedSuitAsset();
    SuitFrames();
    m_suitSkinning.assign(suit->bones.size() + 2 * kForearmTwists, glm::mat4(1.0f));
    for (size_t i = 0; i < suit->bones.size(); ++i)
    {
        const BoneIndex bone = m_suitBones[i];
        if (m_skeleton.IsValid(bone))
        {
            m_suitSkinning[i] = m_suitFrames[static_cast<size_t>(bone)] * m_suitInverseBind[static_cast<size_t>(bone)];
        }
    }
    // Each forearm turned about its length as far as its hand is
    glm::mat4 twisted[2] = {glm::mat4(1.0f), glm::mat4(1.0f)};
    for (int side = 0; side < 2; ++side)
    {
        const size_t fore = static_cast<size_t>(m_rig.lowerArm[side]);
        const size_t hand = static_cast<size_t>(m_rig.hand[side]);
        const glm::mat4 carried = m_suitFrames[fore] * m_suitInverseBind[fore];
        const glm::quat turn = glm::inverse(glm::normalize(glm::quat_cast(glm::mat3(carried)))) *
                               glm::normalize(glm::quat_cast(glm::mat3(m_suitFrames[hand] * m_suitInverseBind[hand])));
        const glm::vec3 elbow = glm::vec3(m_suitBind[fore][3]);
        const glm::vec3 axis = glm::normalize(glm::vec3(m_suitBind[hand][3]) - elbow);
        const float angle = WrapAngle(2.0f * std::atan2(glm::dot(glm::vec3(turn.x, turn.y, turn.z), axis), turn.w));
        // The same way round as it was, near half a turn
        float& kept = m_forearmTwist[static_cast<size_t>(side)];
        kept = std::clamp(kept + WrapAngle(angle - kept), -2.9f, 2.9f);
        for (size_t k = 0; k < kForearmTwists; ++k)
        {
            const float part = kept * 0.92f * static_cast<float>(k + 1) / static_cast<float>(kForearmTwists);
            twisted[side] = glm::translate(glm::mat4(1.0f), elbow) * glm::mat4_cast(glm::angleAxis(part, axis)) * glm::translate(glm::mat4(1.0f), -elbow);
            m_suitSkinning[suit->bones.size() + static_cast<size_t>(side) * kForearmTwists + k] = carried * twisted[side];
        }
    }
    // The fingers, each joint on the one before it
    for (int side = kLeft; side <= kRight; ++side)
    {
        const size_t hand = static_cast<size_t>(side);
        FingerFit& fit = m_fingerFit[hand];
        const auto knuckle = std::find_if(suit->joints.begin(), suit->joints.end(), [side](const SuitJoint& joint) { return joint.hand == side && joint.link == 0; });
        const Reach& reach = m_reach[hand];
        const bool working = reach.out > 0.0f && reach.round != nullptr;
        // Let go of, they open from where they were
        if (reach.out > 0.0f && !working)
        {
            continue;
        }
        if (fit.weight > 0.0f && m_hasWeapon && !working && knuckle != suit->joints.end())
        {
            FitToGun(side, m_suitSkinning[static_cast<size_t>(knuckle->parent)], m_frameSeconds);
            continue;
        }
        if (fit.weight <= 0.0f || !(m_hasHeldItem || working) || knuckle == suit->joints.end())
        {
            continue;
        }
        const SolidShape& shape = working ? *reach.round : m_heldShape;
        const glm::mat4 from = glm::inverse(working ? reach.roundAt : m_heldItemTransform.Matrix()) * m_suitSkinning[static_cast<size_t>(knuckle->parent)];
        const std::array<float, 5> rest{m_gripThumb[hand], m_gripIndex[hand], m_grip[hand], m_grip[hand], m_grip[hand]};
        // Worked out again only once the hand has shifted on it
        float moved = ShiftedOn(from, fit.from);
        for (size_t k = 0; k < rest.size(); ++k)
        {
            moved = std::max(moved, std::abs(rest[k] - fit.rest[k]) * 0.1f);
        }
        const bool taken = fit.weight < 0.05f;
        if (moved > 0.006f || taken || fit.on != &shape)
        {
            fit.on = &shape;
            fit.from = from;
            fit.rest = rest;
            // The left hand working it closes no more than its task has it
            const bool light = !working && side == kLeft && !HoldingWithBoth();
            fit.touch = FitFingers(*suit, side, from, shape, rest, light ? std::max(rest[2], rest[0]) : 1.0f);
        }
        const float ease = taken ? 1.0f : std::min(m_frameSeconds * 12.0f, 1.0f);
        for (size_t digit = 0; digit < 5; ++digit)
        {
            for (size_t link = 0; link < 3; ++link)
            {
                fit.close[digit][link] += (fit.touch[digit][link] - fit.close[digit][link]) * ease;
            }
        }
    }
    for (const SuitJoint& joint : suit->joints)
    {
        const size_t hand = static_cast<size_t>(joint.hand);
        const float loose = joint.digit == 0 ? m_gripThumb[hand] : joint.digit == 1 ? m_gripIndex[hand] : m_grip[hand];
        const float closed = glm::mix(loose, m_fingerFit[hand].close[static_cast<size_t>(joint.digit)][static_cast<size_t>(joint.link)], m_fingerFit[hand].weight);
        m_suitSkinning[static_cast<size_t>(joint.bone)] = m_suitSkinning[static_cast<size_t>(joint.parent)] * joint.Turned(closed);
    }
    const glm::mat4 port = ArmPort();
    for (const Entity part : m_armPort)
    {
        if (Transform* transform = scene.GetTransform(part))
        {
            transform->position = glm::vec3(port[3]);
            transform->rotation = glm::normalize(glm::quat_cast(glm::mat3(port)));
        }
        if (MeshRenderer* renderer = scene.GetMeshRenderer(part))
        {
            renderer->visible = m_config.visible && m_shown && m_suited;
            renderer->hiddenFromCamera = m_config.scoped && !m_ragdoll.Active();
            renderer->blocksSky = false;
        }
    }
    m_suitBends.clear();
    size_t bent = 0;
    for (const SuitPiece& piece : m_suit)
    {
        Transform* transform = scene.GetTransform(piece.entity);
        MeshRenderer* renderer = scene.GetMeshRenderer(piece.entity);
        if (transform == nullptr || renderer == nullptr)
        {
            continue;
        }
        renderer->visible = m_config.visible && m_shown && SuitPieceShown(piece);
        renderer->hiddenFromCamera = (piece.hiddenInFirstPerson && m_config.hideHead || m_config.scoped) && !m_ragdoll.Active();
        renderer->blocksSky = false;
        if (!renderer->visible)
        {
            continue;
        }
        if (piece.bone != kInvalidBone)
        {
            const glm::mat4 carried = m_suitFrames[static_cast<size_t>(piece.bone)] * m_suitInverseBind[static_cast<size_t>(piece.bone)] *
                                      (piece.twists >= 0 ? twisted[piece.twists] : glm::mat4(1.0f));
            transform->position = glm::vec3(carried[3]);
            transform->rotation = glm::normalize(glm::quat_cast(glm::mat3(carried)));
            transform->scale = glm::vec3(1.0f);
            continue;
        }
        *transform = Transform{};
        transform->position = m_pose.GlobalPosition(m_rig.pelvis);
        m_suitBends.push_back({&piece, transform->position, bent, 0});
        bent += piece.coloured.vertices.size();
    }
    // All of the cloth together, some to a thread
    constexpr size_t kAtOnce = 1024;
    m_suitScratch.resize(std::max(m_suitScratch.size(), bent));
    m_suitLots.clear();
    for (size_t i = 0; i < m_suitBends.size(); ++i)
    {
        m_suitBends[i].lots = m_suitLots.size();
        for (size_t first = 0; first < m_suitBends[i].piece->coloured.vertices.size(); first += kAtOnce)
        {
            m_suitLots.push_back({i, first, {}});
        }
    }
    Workers::Get().Run(static_cast<int>(m_suitLots.size()),
        [&](int which)
        {
            SuitLot& lot = m_suitLots[static_cast<size_t>(which)];
            const SuitBend& bend = m_suitBends[lot.bend];
            const SuitPiece& piece = *bend.piece;
            SkinRange(piece.coloured, piece.weights.empty() ? piece.asset->weights : piece.weights, m_suitSkinning, bend.origin, lot.first,
                      std::min(kAtOnce, piece.coloured.vertices.size() - lot.first), m_suitScratch.data() + bend.at, lot.box);
        });
    for (size_t i = 0; i < m_suitBends.size(); ++i)
    {
        const SuitBend& bend = m_suitBends[i];
        AABB bounds;
        for (size_t lot = bend.lots; lot < m_suitLots.size() && m_suitLots[lot].bend == i; ++lot)
        {
            bounds.Expand(m_suitLots[lot].box);
        }
        m_meshes->UpdateDynamic(bend.piece->mesh, m_suitScratch.data() + bend.at, bend.piece->coloured.vertices.size(), bounds);
    }
}

void PlayerBody::Revive()
{
    m_ragdoll.Stop();
    m_pose.ResetToBind(m_skeleton);
    // The limbs forget where the corpse left them
    for (FootState& foot : m_feet)
    {
        foot = FootState{};
    }
    for (FootState& hand : m_hands)
    {
        hand = FootState{};
    }
    m_placeLimbs = true;
    m_reloadRunning = false;
    m_reloadHandValid = false;
    m_supportRejoin = 1.0f;
    m_rejoinTurn = 1.0f;
    m_crawlHandReturn = 1.0f;
    m_mantleFade = 0.0f;
    m_muzzleTip = 0.0f;
    m_wallAhead = 0.0f;
    m_flatness = 0.0f;
    m_crouchness = 0.0f;
    m_airborne = 0.0f;
    m_airRise = 0.0f;
}

void PlayerBody::DebugDraw(class DebugDraw& draw) const
{
    if (!m_built)
    {
        return;
    }

    for (int i = 0; i < m_skeleton.BoneCount(); ++i)
    {
        const BoneIndex index = static_cast<BoneIndex>(i);
        const BoneIndex parent = m_skeleton.GetBone(index).parent;
        const glm::vec3 position = m_pose.GlobalPosition(index);

        if (parent != kInvalidBone)
        {
            draw.Line(m_pose.GlobalPosition(parent), position, Color::kCyan);
        }
        draw.Sphere(position, 0.018f, Color::kWhite, 6);
    }

    // Foot targets, and whether each is planted
    for (int side = 0; side < 2; ++side)
    {
        const FootState& foot = m_feet[static_cast<size_t>(side)];
        draw.Sphere(foot.position, 0.045f, foot.planted ? Color::kGreen : Color::kYellow, 10);
    }
    // The support hand: where it presses, and its frame
    if (m_hasWeapon)
    {
        const glm::mat4 hand = m_pose.Global(m_rig.hand[kLeft]);
        const glm::vec3 wrist = glm::vec3(hand[3]);
        draw.Sphere(m_debugContact, 0.012f, Color::kYellow, 8);
        draw.Line(wrist, wrist + glm::vec3(hand[0]) * 0.08f, Color::kRed);
        draw.Line(wrist, wrist + glm::vec3(hand[1]) * 0.08f, Color::kGreen);
        const glm::quat rotation = m_weaponTransform.rotation;
        for (const glm::vec3& socket : {m_weaponVisual.supportGrip, m_weaponVisual.triggerGrip, m_weaponVisual.muzzle})
        {
            draw.Sphere(m_weaponTransform.position + rotation * socket, 0.01f, Color::kMagenta, 6);
        }
    }
}

} // namespace pred
