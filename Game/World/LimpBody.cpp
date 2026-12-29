#include "Game/World/LimpBody.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
glm::mat4 Placed(const Transform& transform)
{
    return glm::translate(glm::mat4(1.0f), transform.position) * glm::mat4_cast(transform.rotation);
}

glm::quat TurnOf(const glm::mat4& frame)
{
    glm::mat3 m(frame);
    for (int c = 0; c < 3; ++c)
    {
        const float length = glm::length(m[c]);
        m[c] = length > 1e-6f ? m[c] / length : glm::mat3(1.0f)[c];
    }
    return glm::normalize(glm::quat_cast(m));
}

// Long enough to have come to rest, and longer for one the size of a house
constexpr float kSlowsAfter = 5.0f;
constexpr float kSlowsAfterBig = 9.0f;
constexpr float kRestsAfter = 2.0f; // and that long again, a big one is part of the ground
} // namespace

glm::vec3 LimpBody::Piece::Middle() const
{
    glm::vec3 low(1.0e9f);
    glm::vec3 high(-1.0e9f);
    for (const std::vector<glm::vec3>& hull : solids)
    {
        for (const glm::vec3& at : hull)
        {
            low = glm::min(low, at);
            high = glm::max(high, at);
        }
    }
    return low.x < high.x ? (low + high) * 0.5f : (start + end) * 0.5f;
}

void LimpBody::Piece::GoOn(const glm::mat4& before, float seconds, const glm::vec3& whole, float mostOwn, float mostSpin)
{
    velocity = whole;
    if (seconds < 1.0e-4f)
    {
        return;
    }
    const glm::vec3 middle = Middle();
    const glm::vec3 was = glm::vec3(before * glm::inverse(frame) * glm::vec4(middle, 1.0f));
    glm::vec3 own = (middle - was) / seconds - whole;
    const float quick = glm::length(own);
    velocity += own * (quick > mostOwn ? mostOwn / quick : 1.0f);
    glm::quat turned = TurnOf(frame) * glm::inverse(TurnOf(before));
    turned = turned.w < 0.0f ? -turned : turned;
    const float angle = glm::angle(turned);
    spin = angle > 1.0e-3f ? glm::axis(turned) * std::min(angle / seconds, mostSpin) : glm::vec3(0.0f);
}

void LimpBody::Piece::Fold(const glm::vec3& above, const glm::vec3& about, float middle)
{
    const glm::vec3 from = glm::normalize(above);
    const glm::vec3 along = glm::normalize(joint.along);
    const glm::quat rest = glm::angleAxis(middle, about);
    joint.front = glm::cross(about, along);
    joint.restAlong = rest * from;
    joint.restFront = rest * glm::cross(about, from);
}

void LimpBody::Start(PhysicsWorld& physics, const std::vector<Piece>& pieces, bool solid, float braced)
{
    Stop(physics);
    m_age = 0.0f;
    m_braced = braced;
    for (const Piece& piece : pieces)
    {
        m_braced = std::max(m_braced, piece.holds);
    }
    m_solid = solid;
    m_slowsAfter = solid ? kSlowsAfterBig : kSlowsAfter;
    const PhysicsLayer layer = solid ? PhysicsLayer::Carcass : PhysicsLayer::Ragdoll;
    std::vector<int> partOf(pieces.size(), -1);
    std::vector<BodyHandle> bodies;
    std::vector<std::pair<int, int>> joined;
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        const Piece& piece = pieces[p];
        Part part;
        part.bone = piece.bone;
        Transform where;
        if (!piece.solids.empty())
        {
            where.rotation = TurnOf(piece.frame);
            const glm::quat into = glm::inverse(where.rotation);
            std::vector<std::vector<glm::vec3>> own = piece.solids;
            glm::vec3 low(1.0e9f);
            glm::vec3 high(-1.0e9f);
            for (std::vector<glm::vec3>& hull : own)
            {
                for (glm::vec3& at : hull)
                {
                    at = into * at;
                    low = glm::min(low, at);
                    high = glm::max(high, at);
                }
            }
            const glm::vec3 middle = low.x < high.x ? (low + high) * 0.5f : glm::vec3(0.0f);
            for (std::vector<glm::vec3>& hull : own)
            {
                for (glm::vec3& at : hull)
                {
                    at -= middle;
                }
            }
            where.position = where.rotation * middle;
            part.half = glm::max((high - low) * 0.5f, glm::vec3(0.01f));
            part.body = physics.CreateHulls(own, where, BodyMotion::Dynamic, 450.0f, layer);
        }
        if (!part.body.IsValid())
        {
            const glm::vec3 along = piece.end - piece.start;
            const float length = glm::length(along);
            const float radius = std::max(std::min(piece.radius, std::max(length * 0.6f, 0.015f)), 0.012f);
            where.position = (piece.start + piece.end) * 0.5f;
            where.rotation = length > 1e-4f ? glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), along / length) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            const float half = std::max(length * 0.5f - radius * 0.5f, 0.004f);
            part.half = {radius, half + radius, radius};
            part.body = physics.CreateCapsule(half, radius, where, BodyMotion::Dynamic, 450.0f, layer);
        }
        if (!part.body.IsValid())
        {
            continue;
        }
        physics.SetMass(part.body, piece.mass);
        physics.SetFriction(part.body, piece.grip);
        if (solid)
        {
            physics.SetDamping(part.body, 0.02f, 0.06f);
        }
        physics.SetLinearVelocity(part.body, piece.velocity);
        physics.SetAngularVelocity(part.body, piece.spin);
        part.offset = glm::inverse(Placed(where)) * piece.frame;
        part.shown = where;
        part.falling = std::min(piece.velocity.y, 0.0f);
        partOf[p] = static_cast<int>(m_parts.size());
        if (const int parent = piece.parent >= 0 && static_cast<size_t>(piece.parent) < p ? partOf[static_cast<size_t>(piece.parent)] : -1; parent >= 0)
        {
            PhysicsWorld::SwingTwist joint = piece.joint;
            // Never made with it already past what it may do
            const float off = std::acos(std::clamp(glm::dot(glm::normalize(joint.along), glm::normalize(joint.restAlong)), -1.0f, 1.0f));
            joint.bend = std::min(std::max(joint.bend, off + 0.05f), 3.0f);
            joint.friction = piece.joint.friction + piece.brace;
            part.friction = piece.joint.friction;
            part.brace = piece.brace;
            part.holds = piece.holds > 0.0f ? piece.holds : braced;
            part.joint = physics.AddSwingTwistJoint(m_parts[static_cast<size_t>(parent)].body, part.body, joint);
            joined.emplace_back(parent, partOf[p]);
        }
        bodies.push_back(part.body);
        m_parts.push_back(part);
    }
    physics.CollideTogether(bodies, joined);
}

void LimpBody::Carry(int bone, int on, const glm::mat4& frame, const glm::mat4& onFrame)
{
    m_riders.push_back({bone, on, glm::inverse(onFrame) * frame});
}

void LimpBody::Stop(PhysicsWorld& physics)
{
    for (const Part& part : m_parts)
    {
        physics.DestroyBody(part.body);
    }
    m_parts.clear();
    m_riders.clear();
    m_knocks.clear();
    m_wanted = {};
    m_following = m_held = m_slowed = m_resting = m_afloat = false;
}

void LimpBody::Update(PhysicsWorld& physics, float dt)
{
    m_age += std::max(dt, 0.0f);
    if (m_following && !m_held)
    {
        m_held = true;
        for (Part& part : m_parts)
        {
            physics.RemoveJoint(part.joint);
            part.joint = 0;
            physics.SetHeld(part.body, true);
        }
    }
    if (m_braced > 0.0f && !m_held)
    {
        for (const Part& part : m_parts)
        {
            const float left = part.holds > 0.0f ? 1.0f - glm::smoothstep(part.holds * 0.5f, part.holds, m_age) : 0.0f;
            physics.SetJointFriction(part.joint, part.friction + part.brace * left);
        }
        m_braced = m_age < m_braced ? m_braced : 0.0f;
    }
    if (m_age > m_slowsAfter && !m_slowed && !m_held)
    {
        m_slowed = true;
        for (const Part& part : m_parts)
        {
            physics.SetDamping(part.body, 0.8f, 3.5f);
            physics.SetFriction(part.body, 0.95f);
            physics.SetJointFriction(part.joint, part.friction * 6.0f);
        }
    }
    if (m_solid && !m_resting && !m_afloat && !m_held && m_age > m_slowsAfter + kRestsAfter)
    {
        m_resting = std::all_of(m_parts.begin(), m_parts.end(), [&](const Part& part) { return glm::length(physics.GetLinearVelocity(part.body)) < 1.0f; });
        for (const Part& part : m_parts)
        {
            if (m_resting)
            {
                physics.SetHeld(part.body, true);
            }
            else
            {
                // Still sliding: harder to move the longer it goes on
                const float late = m_age - m_slowsAfter - kRestsAfter;
                physics.SetDamping(part.body, 0.8f + 6.0f * late, 3.5f + 10.0f * late);
            }
        }
    }
    const float follow = 1.0f - std::exp(-(m_held ? 14.0f : 55.0f) * dt);
    for (size_t k = 0; k < m_parts.size(); ++k)
    {
        Part& part = m_parts[k];
        Transform to;
        if (m_held)
        {
            to.position = m_wanted.at + m_wanted.off[k];
            to.rotation = m_wanted.turn[k];
        }
        else
        {
            to = physics.GetTransform(part.body);
        }
        const glm::vec3 was = part.shown.position;
        // Eased between the steps the physics takes
        const float eased = glm::distance(to.position, was) > 6.0f ? 1.0f : follow;
        part.shown.position += (to.position - was) * eased;
        part.shown.rotation = glm::normalize(glm::slerp(part.shown.rotation, to.rotation, eased));
        if (m_held)
        {
            physics.SetTransform(part.body, part.shown);
        }
        const float falling = m_held ? (dt > 0.0f ? (part.shown.position.y - was.y) / dt : 0.0f) : physics.GetLinearVelocity(part.body).y;
        if (part.falling < -2.0f && falling > part.falling * 0.35f)
        {
            if (m_knocks.size() < 16)
            {
                m_knocks.push_back({part.bone, part.shown.position, -part.falling});
            }
            part.falling = 0.0f;
        }
        else
        {
            part.falling = std::min(falling, glm::mix(part.falling, falling, 1.0f - std::exp(-12.0f * dt)));
        }
    }
}

void LimpBody::Read(std::vector<glm::mat4>& frames) const
{
    for (const Part& part : m_parts)
    {
        if (part.bone >= 0 && static_cast<size_t>(part.bone) < frames.size())
        {
            frames[static_cast<size_t>(part.bone)] = Placed(part.shown) * part.offset;
        }
    }
    // In order: a rider on a rider
    for (const Rider& rider : m_riders)
    {
        frames[static_cast<size_t>(rider.bone)] = frames[static_cast<size_t>(rider.on)] * rider.offset;
    }
}

bool LimpBody::Settled(const PhysicsWorld& physics) const
{
    if (m_held || m_resting)
    {
        return m_resting;
    }
    return std::none_of(m_parts.begin(), m_parts.end(), [&](const Part& part) { return physics.IsActive(part.body); });
}

LimpPose LimpBody::Pose(const PhysicsWorld& physics) const
{
    LimpPose pose;
    for (const Part& part : m_parts)
    {
        const Transform at = m_held ? part.shown : physics.GetTransform(part.body);
        if (pose.turn.empty())
        {
            pose.at = at.position;
        }
        pose.off.push_back(at.position - pose.at);
        pose.turn.push_back(at.rotation);
    }
    return pose;
}

void LimpBody::Follow(const LimpPose& pose)
{
    // Made of the same pieces on every machine
    if (!m_parts.empty() && pose.Valid() && pose.turn.size() == m_parts.size())
    {
        m_wanted = pose;
        m_following = true;
    }
}

int LimpBody::BoneOf(BodyHandle body) const
{
    for (const Part& part : m_parts)
    {
        if (part.body == body)
        {
            return part.bone;
        }
    }
    return -1;
}

void LimpBody::Push(PhysicsWorld& physics, BodyHandle body, const glm::vec3& impulse)
{
    if (!m_held && !m_resting && BoneOf(body) >= 0)
    {
        physics.AddImpulse(body, impulse);
    }
}

void LimpBody::Pull(PhysicsWorld& physics, int bone, const glm::vec3& velocity)
{
    for (const Part& part : m_parts)
    {
        if (part.bone == bone && !m_held && !m_resting)
        {
            physics.SetLinearVelocity(part.body, physics.GetLinearVelocity(part.body) + velocity);
        }
    }
}

void LimpBody::Float(PhysicsWorld& physics, const Water& water, bool sinks, float dt)
{
    if (!water || m_held || m_resting)
    {
        return;
    }
    m_afloat = false;
    for (const Part& part : m_parts)
    {
        const glm::vec3 at = physics.GetTransform(part.body).position;
        float surface = 0.0f;
        glm::vec3 current{0.0f};
        const float tall = std::max(part.half.x, std::min(part.half.y, part.half.z));
        if (water(at, surface, current) <= 0.0f || at.y - tall > surface)
        {
            continue;
        }
        m_afloat = true;
        const float under = std::clamp((surface - at.y + tall) / std::max(tall * 2.0f, 0.05f), 0.0f, 1.0f);
        glm::vec3 velocity = physics.GetLinearVelocity(part.body);
        velocity.y -= physics.GetGravity().y * (sinks ? 0.65f : 1.3f) * under * dt;
        velocity += (current - velocity) * std::min(1.5f * under * dt, 1.0f);
        physics.SetLinearVelocity(part.body, velocity);
        physics.SetAngularVelocity(part.body, physics.GetAngularVelocity(part.body) * std::max(1.0f - 1.5f * under * dt, 0.0f));
    }
}

glm::vec3 LimpBody::Off(glm::vec3 at, float apart) const
{
    for (const Part& part : m_parts)
    {
        // Each as a rod down its length
        const int axis = part.half.x > part.half.y && part.half.x > part.half.z ? 0 : part.half.y > part.half.z ? 1 : 2;
        const float radius = 0.45f * (part.half.x + part.half.y + part.half.z - part.half[axis]);
        const glm::vec3 local = glm::inverse(part.shown.rotation) * (at - part.shown.position);
        glm::vec3 on{0.0f};
        const float run = std::max(part.half[axis] - radius, 0.0f);
        on[axis] = std::clamp(local[axis], -run, run);
        const glm::vec3 out = local - on;
        const float far = glm::length(out);
        if (far < radius + apart)
        {
            const glm::vec3 way = far > 0.01f ? out / far : glm::inverse(part.shown.rotation) * glm::vec3(0.0f, 1.0f, 0.0f);
            at = part.shown.position + part.shown.rotation * (on + way * (radius + apart));
        }
    }
    return at;
}

bool LimpBody::ComingDownOn(const PhysicsWorld& physics, const glm::vec3& at, float radius, float speed) const
{
    return std::any_of(m_parts.begin(), m_parts.end(),
                       [&](const Part& part)
                       {
                           const float down = m_held ? part.falling : physics.GetLinearVelocity(part.body).y;
                           const glm::vec3 off = glm::abs(glm::inverse(part.shown.rotation) * (at - part.shown.position));
                           return down < -speed && glm::length(glm::max(off - part.half * 0.85f, glm::vec3(0.0f))) < radius;
                       });
}

} // namespace pred
