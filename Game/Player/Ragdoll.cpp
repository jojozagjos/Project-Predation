#include "Game/Player/Ragdoll.h"

#include "Game/Player/PlayerTypes.h"

#include "Engine/Physics/PhysicsWorld.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace pred
{
namespace
{
// Places a segment running from `a` to `b` with its local +Y along it
glm::mat4 SegmentFrame(const glm::vec3& a, const glm::vec3& b, const glm::vec3& reference)
{
    const glm::vec3 delta = b - a;
    const float length = glm::length(delta);
    if (length < 1e-5f)
    {
        return glm::translate(glm::mat4(1.0f), a);
    }
    const glm::vec3 up = delta / length;
    glm::vec3 right = glm::cross(reference, up);
    if (glm::dot(right, right) < 1e-4f)
    {
        right = glm::cross(std::abs(up.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f), up);
    }
    right = glm::normalize(right);
    const glm::vec3 forward = glm::cross(up, right);

    glm::mat4 frame(1.0f);
    frame[0] = glm::vec4(right, 0.0f);
    frame[1] = glm::vec4(up, 0.0f);
    frame[2] = glm::vec4(forward, 0.0f);
    frame[3] = glm::vec4(a, 1.0f);
    return frame;
}

// Every bone of a pose as a segment, each pointing at its first child
std::vector<glm::mat4> Segments(const Skeleton& skeleton, const Pose& pose, std::vector<float>* lengths = nullptr)
{
    const int bones = skeleton.BoneCount();
    std::vector<glm::mat4> out(static_cast<size_t>(bones));
    if (lengths != nullptr)
    {
        lengths->assign(static_cast<size_t>(bones), 0.0f);
    }
    for (int i = 0; i < bones; ++i)
    {
        const auto index = static_cast<BoneIndex>(i);
        const glm::vec3 at = pose.GlobalPosition(index);
        const BoneIndex parent = skeleton.GetBone(index).parent;
        glm::vec3 towards = parent != kInvalidBone ? at * 2.0f - pose.GlobalPosition(parent) : at + glm::vec3(0.0f, 0.1f, 0.0f);
        for (int j = i + 1; j < bones; ++j)
        {
            if (skeleton.GetBone(static_cast<BoneIndex>(j)).parent == index)
            {
                towards = pose.GlobalPosition(static_cast<BoneIndex>(j));
                if (lengths != nullptr)
                {
                    (*lengths)[static_cast<size_t>(i)] = glm::distance(at, towards);
                }
                break;
            }
        }
        out[static_cast<size_t>(i)] = SegmentFrame(at, towards, -glm::vec3(pose.Global(index)[2]));
    }
    return out;
}

// What each part of a body weighs, how far its joint goes aside, bends and twists, and how much of a blow it takes
struct Part
{
    std::string_view name;
    float mass;
    float aside;
    float bend;
    float twist;
    float struck;
    float thick; // against the joint's own thickness, across
};
constexpr Part kBody[] = {
    {"pelvis", 13.0f, 0.0f, 0.0f, 0.0f, 0.35f, 1.3f}, {"spine", 11.0f, 0.25f, 0.45f, 0.25f, 0.6f, 1.3f}, {"chest", 18.0f, 0.25f, 0.4f, 0.25f, 0.85f, 1.35f},
    {"neck", 4.0f, 0.35f, 0.4f, 0.35f, 0.8f, 1.0f},   {"head", 5.5f, 0.35f, 0.45f, 0.45f, 0.8f, 1.0f},   {"upper_arm", 3.2f, 1.2f, 1.4f, 0.7f, 0.6f, 1.0f},
    {"lower_arm", 2.2f, 0.12f, 1.2f, 0.5f, 0.4f, 1.0f}, {"hand", 1.0f, 0.5f, 0.8f, 0.3f, 0.3f, 1.0f},     {"upper_leg", 9.5f, 0.6f, 1.05f, 0.4f, 0.15f, 1.0f},
    {"lower_leg", 5.0f, 0.1f, 1.15f, 0.15f, 0.05f, 1.0f}, {"foot", 1.8f, 0.3f, 0.6f, 0.2f, 0.0f, 1.0f},
};

const Part* PartFor(std::string_view bone)
{
    for (const Part& part : kBody)
    {
        if (bone.starts_with(part.name))
        {
            return &part;
        }
    }
    return nullptr;
}

constexpr float kClear = 0.018f; // the physics lets it lie this far into the floor
} // namespace

void Ragdoll::Start(const Skeleton& skeleton, const Pose& pose, const Pose& before, float seconds, const glm::vec3& velocity, const glm::vec3& impulse)
{
    Stop();
    const int bones = skeleton.BoneCount();
    std::vector<float> lengths;
    m_frames = Segments(skeleton, pose, &lengths);
    const bool moving = before.Size() == pose.Size() && seconds > 1.0e-4f;
    const std::vector<glm::mat4> was = moving ? Segments(skeleton, before) : m_frames;
    Pose stood;
    stood.ResetToBind(skeleton);
    stood.ComputeGlobals(skeleton);
    const std::vector<glm::mat4> rest = Segments(skeleton, stood);

    m_carriedBy.assign(static_cast<size_t>(bones), -1);
    std::vector<int> pieceOf(static_cast<size_t>(bones), -1);
    std::vector<float> hung;
    for (int i = 0; i < bones; ++i)
    {
        const size_t b = static_cast<size_t>(i);
        const Bone& bone = skeleton.GetBone(static_cast<BoneIndex>(i));
        const Part* part = PartFor(bone.name);
        int parent = bone.parent;
        while (parent >= 0 && pieceOf[static_cast<size_t>(parent)] < 0)
        {
            parent = skeleton.GetBone(static_cast<BoneIndex>(parent)).parent;
        }
        if (part == nullptr || (i > 0 && parent < 0))
        {
            m_carriedBy[b] = std::max(parent, 0);
            continue;
        }
        const float radius = (b < m_jointRadius.size() ? m_jointRadius[b] : 0.06f) + kClear;
        const bool foot = part->name == "foot";
        const float length = lengths[b] > 0.02f ? lengths[b] : part->name == "head" ? 0.12f : foot ? 0.16f : 0.09f;
        LimpBody::Piece piece;
        piece.bone = i;
        piece.frame = m_frames[b];
        piece.start = glm::vec3(piece.frame[3]);
        piece.end = glm::vec3(piece.frame * glm::vec4(0.0f, length, 0.0f, 1.0f));
        piece.radius = radius;
        piece.mass = part->mass;
        piece.grip = 0.7f;
        // A barrel round the bone, rounded off at its ends
        std::vector<glm::vec3>& solid = piece.solids.emplace_back();
        const glm::vec3 front = foot ? glm::normalize(glm::vec3(pose.Global(static_cast<BoneIndex>(i))[2])) * -0.13f : glm::vec3(0.0f);
        for (const auto& [along, out] : {std::pair{-0.45f, 0.75f}, std::pair{0.0f, 1.0f}, std::pair{1.0f, 1.0f}, std::pair{1.45f, 0.75f}})
        {
            const float y = foot ? (along < 0.5f ? 0.0f : radius * 0.3f) : along <= 0.0f ? along * radius : length + (along - 1.0f) * radius;
            for (int k = 0; k < 10; ++k)
            {
                const float a = glm::two_pi<float>() * static_cast<float>(k) / 10.0f;
                const glm::vec3 at{std::cos(a) * radius * out * part->thick, y, std::sin(a) * radius * out};
                solid.push_back(glm::vec3(piece.frame * glm::vec4(at, 1.0f)) + (along > 0.5f ? front : glm::vec3(0.0f)));
            }
        }
        piece.GoOn(was[b], moving ? seconds : 0.0f, velocity, 5.0f, 9.0f);
        piece.velocity += impulse * part->struck;
        if (parent >= 0)
        {
            const size_t p = static_cast<size_t>(parent);
            piece.parent = pieceOf[p];
            // As it hangs off the one above, standing
            const glm::mat3 above(m_frames[p]);
            const glm::mat3 aboveRest(rest[p]);
            const glm::mat3 to = above * glm::transpose(aboveRest); // the way things were, standing, to the way they are now
            piece.joint.pivot = piece.start;
            piece.joint.along = glm::vec3(piece.frame[1]);
            piece.joint.front = glm::vec3(piece.frame[2]);
            glm::vec3 restAlong(rest[b][1]);
            glm::vec3 restFront(rest[b][2]);
            const glm::vec3 across{1.0f, 0.0f, 0.0f};
            if (part->name == "upper_leg" || part->name == "upper_arm")
            {
                // Forward further than back
                const glm::quat middle = glm::angleAxis(part->name == "upper_leg" ? 0.75f : 0.6f, across);
                restAlong = middle * restAlong;
                restFront = middle * restFront;
            }
            piece.joint.restAlong = to * restAlong;
            piece.joint.restFront = to * restFront;
            if (part->name == "lower_leg" || part->name == "lower_arm")
            {
                piece.Fold(glm::vec3(above[1]), glm::normalize(to * (part->name == "lower_leg" ? -across : across)), 1.2f);
            }
            piece.joint.aside = part->aside;
            piece.joint.bend = part->bend;
            piece.joint.twist = part->twist;
        }
        pieceOf[b] = static_cast<int>(m_pieces.size());
        m_pieces.push_back(std::move(piece));
        hung.push_back(part->mass);
    }
    for (size_t p = m_pieces.size(); p-- > 1;)
    {
        hung[static_cast<size_t>(std::max(m_pieces[p].parent, 0))] += hung[p];
    }
    for (size_t p = 0; p < m_pieces.size(); ++p)
    {
        LimpBody::Piece& piece = m_pieces[p];
        const float turning = hung[p] * 9.81f * glm::distance(piece.start, piece.end);
        const Part* part = PartFor(skeleton.GetBone(static_cast<BoneIndex>(piece.bone)).name);
        const bool leg = part != nullptr && part->name.ends_with("_leg");
        piece.joint.friction = 0.07f * turning;
        piece.brace = leg ? 110.0f : 0.35f * turning;
    }
    m_active = true;
    m_settled = false;
    ReadPoints();
}

void Ragdoll::Stop()
{
    if (m_physics != nullptr)
    {
        m_body.Stop(*m_physics);
    }
    m_pieces.clear();
    m_active = false;
    m_settled = false;
}

void Ragdoll::Step(PhysicsWorld& physics, float dt)
{
    if (!m_active || dt <= 0.0f)
    {
        return;
    }
    if (!m_pieces.empty())
    {
        m_physics = &physics;
        m_body.Start(physics, m_pieces, false, 0.4f);
        for (size_t b = 0; b < m_carriedBy.size(); ++b)
        {
            if (m_carriedBy[b] >= 0)
            {
                m_body.Carry(static_cast<int>(b), m_carriedBy[b], m_frames[b], m_frames[static_cast<size_t>(m_carriedBy[b])]);
            }
        }
        m_pieces.clear();
    }
    if (m_water != nullptr && m_water->depth)
    {
        m_body.Float(
            physics,
            [&](const glm::vec3& at, float& surface, glm::vec3& current)
            {
                const float deep = m_water->depth(at);
                surface = m_water->SurfaceAt(at);
                current = deep > 0.0f && m_water->current ? m_water->current(at, 0.4f) : glm::vec3(0.0f);
                return deep;
            },
            false, dt);
    }
    m_body.Update(physics, dt);
    m_body.TakeKnocks();
    m_body.Read(m_frames);
    m_settled = m_body.Settled(physics);
    ReadPoints();
}

void Ragdoll::ReadPoints()
{
    m_points.resize(m_frames.size());
    std::transform(m_frames.begin(), m_frames.end(), m_points.begin(), [](const glm::mat4& frame) { return glm::vec3(frame[3]); });
}

void Ragdoll::ApplyTo(const Skeleton& skeleton, Pose& pose) const
{
    for (size_t b = 0; b < m_frames.size(); ++b)
    {
        pose.SetGlobal(skeleton, static_cast<BoneIndex>(b), m_frames[b]);
    }
}

} // namespace pred
