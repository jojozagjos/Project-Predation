#include "Game/Creature/CreatureRagdoll.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
glm::mat4 Unscaled(const glm::mat4& m)
{
    glm::mat4 out = m;
    for (int c = 0; c < 3; ++c)
    {
        const float length = glm::length(glm::vec3(m[c]));
        if (length > 1e-6f)
        {
            out[c] = m[c] / length;
        }
    }
    return out;
}

// How far each kind of joint goes from how it is at rest: aside, bent, twisted
glm::vec3 LimitsFor(BoneKind kind)
{
    switch (kind)
    {
    case BoneKind::Spine:
    case BoneKind::Chest: return {0.3f, 0.45f, 0.2f};
    case BoneKind::Neck: return {0.5f, 0.6f, 0.3f};
    case BoneKind::Head: return {0.5f, 0.6f, 0.4f};
    case BoneKind::Upper: return {0.8f, 1.1f, 0.35f};
    case BoneKind::Lower: return {0.12f, 1.2f, 0.12f};
    case BoneKind::End: return {0.35f, 0.65f, 0.2f};
    case BoneKind::Tail: return {0.45f, 0.45f, 0.15f};
    default: return {0.3f, 0.3f, 0.1f};
    }
}

constexpr float kFlesh = 480.0f; // kilograms a cubic metre
} // namespace

void CreatureRagdoll::Start(PhysicsWorld& physics, const CreatureSkin& skin, const std::vector<std::vector<glm::vec3>>& solids, const Fall& fall)
{
    m_body.Stop(physics);
    const size_t count = skin.bones.size();
    m_world.resize(count);
    for (size_t b = 0; b < count; ++b)
    {
        m_world[b] = Unscaled(fall.world[b]);
    }
    const bool moving = fall.before.size() == count && fall.seconds > 1.0e-4f;
    std::vector<LimpBody::Piece> pieces;
    std::vector<int> pieceOf(count, -1);
    float whole = 0.0f;
    for (size_t b = 0; b < count; ++b)
    {
        const SkinBone& bone = skin.bones[b];
        // The jaw hangs off the skull
        if (bone.kind == BoneKind::Jaw)
        {
            continue;
        }
        const glm::mat4& frame = m_world[b];
        const float length = std::max(glm::distance(bone.head, bone.tail), 0.02f);
        LimpBody::Piece piece;
        piece.bone = static_cast<int>(b);
        piece.frame = frame;
        piece.start = glm::vec3(frame[3]);
        piece.end = glm::vec3(frame * glm::vec4(0.0f, length, 0.0f, 1.0f));
        piece.radius = bone.radius;
        float room = glm::pi<float>() * bone.radius * bone.radius * length;
        if (b < solids.size() && solids[b].size() >= 8)
        {
            glm::vec3 low(1.0e9f);
            glm::vec3 high(-1.0e9f);
            piece.solids.resize(1);
            for (const glm::vec3& at : solids[b])
            {
                piece.solids.front().push_back(glm::vec3(frame * glm::vec4(at, 1.0f)));
                low = glm::min(low, at);
                high = glm::max(high, at);
            }
            const glm::vec3 size = high - low;
            room = size.x * size.y * size.z * 0.45f;
        }
        piece.mass = std::max(room * kFlesh, 0.05f);
        int parent = bone.parent;
        while (parent >= 0 && pieceOf[static_cast<size_t>(parent)] < 0)
        {
            parent = skin.bones[static_cast<size_t>(parent)].parent;
        }
        // Every limb goes on as it was going
        piece.GoOn(moving ? Unscaled(fall.before[b]) : frame, moving ? fall.seconds : 0.0f, fall.velocity, 5.0f, 7.0f);
        if (parent >= 0)
        {
            piece.parent = pieceOf[static_cast<size_t>(parent)];
            // No part so light on another that the joint between them shakes
            piece.mass = std::max(piece.mass, pieces[static_cast<size_t>(piece.parent)].mass * 0.12f);
            const glm::mat4& above = m_world[static_cast<size_t>(parent)];
            const glm::mat3 rest(skin.bones[static_cast<size_t>(parent)].restInverse * bone.rest); // as it hangs off the one above at rest
            const glm::vec3 limits = LimitsFor(bone.kind);
            const glm::vec3 hinge = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(rest[1]));
            piece.joint.pivot = piece.start;
            piece.joint.along = glm::vec3(frame[1]);
            piece.joint.front = glm::vec3(frame[2]);
            piece.joint.restAlong = glm::mat3(above) * rest[1];
            piece.joint.restFront = glm::mat3(above) * rest[2];
            if (bone.kind == BoneKind::Lower && glm::length(hinge) > 0.05f)
            {
                piece.Fold(glm::vec3(above[1]), glm::normalize(glm::mat3(above) * hinge), 1.25f);
            }
            piece.joint.aside = limits.x;
            piece.joint.bend = limits.y;
            piece.joint.twist = limits.z;
        }
        whole += piece.mass;
        pieceOf[b] = static_cast<int>(pieces.size());
        pieces.push_back(piece);
    }

    // As stiff as dead flesh, its legs giving way under it
    std::vector<float> hung(pieces.size(), 0.0f);
    int legs = 0;
    for (size_t p = pieces.size(); p-- > 0;)
    {
        hung[p] += pieces[p].mass;
        if (pieces[p].parent >= 0)
        {
            hung[static_cast<size_t>(pieces[p].parent)] += hung[p];
        }
        legs += skin.bones[static_cast<size_t>(pieces[p].bone)].kind == BoneKind::Lower ? 1 : 0;
    }
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        const BoneKind kind = skin.bones[static_cast<size_t>(pieces[p].bone)].kind;
        const float length = glm::distance(pieces[p].start, pieces[p].end);
        pieces[p].joint.friction = 0.1f * hung[p] * 9.81f * length;
        const bool leg = kind == BoneKind::Upper || kind == BoneKind::Lower;
        pieces[p].brace = leg ? 0.5f * whole / static_cast<float>(std::max(legs, 1)) * 9.81f * length : 0.3f * hung[p] * 9.81f * length;
    }
    m_body.Start(physics, pieces, false, 0.45f);
    for (size_t b = 0; b < count; ++b)
    {
        const int parent = skin.bones[b].parent;
        if (pieceOf[b] < 0 && parent >= 0)
        {
            m_body.Carry(static_cast<int>(b), parent, m_world[b], m_world[static_cast<size_t>(parent)]);
        }
    }
    if (fall.pushedBone >= 0)
    {
        // The round's push, into what it struck and the rest of it after
        const int struck = pieceOf[static_cast<size_t>(std::min<size_t>(static_cast<size_t>(fall.pushedBone), count - 1))];
        if (struck >= 0)
        {
            m_body.Pull(physics, fall.pushedBone, fall.push / std::max(pieces[static_cast<size_t>(struck)].mass, whole * 0.08f));
        }
    }
}

void CreatureRagdoll::Update(PhysicsWorld& physics, float dt)
{
    m_body.Update(physics, dt);
    m_body.Read(m_world);
}

} // namespace pred
