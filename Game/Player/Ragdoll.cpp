#include "Game/Player/Ragdoll.h"

#include "Engine/Physics/PhysicsWorld.h"

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{

// Places a segment running from `a` to `b` with its local +Y along it, which is how every drawn
// part is built. `up` resolves the spin about that axis, which a segment alone cannot.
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
    if (glm::dot(right, right) < 1e-6f)
    {
        right = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), up);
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

// How fast a joint climbs onto a floor that has come up under it, in metres a second. Fast enough
// that a body settling on a step looks like it has settled on the step, slow enough that a limb
// being dragged across one is carried rather than flicked.
constexpr float kFloorRise = 1.6f;

} // namespace

void Ragdoll::AddConstraint(int a, int b)
{
    if (a < 0 || b < 0 || a >= static_cast<int>(m_positions.size()) ||
        b >= static_cast<int>(m_positions.size()) || a == b)
    {
        return;
    }
    Constraint constraint;
    constraint.a = a;
    constraint.b = b;
    constraint.length = glm::distance(m_positions[static_cast<size_t>(a)],
                                      m_positions[static_cast<size_t>(b)]);
    m_constraints.push_back(constraint);
}

void Ragdoll::AddSpacer(int a, int b, float fraction)
{
    // A constraint that only pushes. Distance constraints alone let a body fold through itself: an
    // elbow closes to nothing, a knee inverts, the chest packs down into the hips, and what should
    // be a person on the floor becomes a knot. A minimum separation across each joint and across
    // the torso is what stops it, and it costs the same as a distance constraint.
    if (a < 0 || b < 0 || a >= static_cast<int>(m_positions.size()) ||
        b >= static_cast<int>(m_positions.size()) || a == b)
    {
        return;
    }
    Constraint constraint;
    constraint.a = a;
    constraint.b = b;
    constraint.length = glm::distance(m_positions[static_cast<size_t>(a)],
                                      m_positions[static_cast<size_t>(b)]) *
                        fraction;
    constraint.pushOnly = true;
    m_constraints.push_back(constraint);
}

void Ragdoll::Start(const Skeleton& skeleton, const Pose& pose, const glm::vec3& impulse)
{
    const int bones = skeleton.BoneCount();
    m_positions.resize(static_cast<size_t>(bones));
    m_previous.resize(static_cast<size_t>(bones));
    m_groundHeight.assign(static_cast<size_t>(bones), -1000.0f);
    m_groundTarget.assign(static_cast<size_t>(bones), -1000.0f);
    m_groundSampledAt.assign(static_cast<size_t>(bones), glm::vec3(1e6f));
    m_constraints.clear();
    m_boneFront.assign(static_cast<size_t>(bones), glm::vec3(0.0f, 0.0f, -1.0f));

    for (int i = 0; i < bones; ++i)
    {
        m_positions[static_cast<size_t>(i)] = pose.GlobalPosition(static_cast<BoneIndex>(i));
        m_previous[static_cast<size_t>(i)] = m_positions[static_cast<size_t>(i)];
        // The way each bone was already facing when the body stopped being animated. Carried from
        // here rather than worked out fresh each frame from a fixed direction: a bone that happens
        // to point along that direction has no defined spin about its own length, and a body lying
        // face down has several of them pointing very near it. What the player sees when one crosses
        // it is a forearm turning over for no reason, which is most of the limbs snapping.
        const glm::mat3 frame(pose.Global(static_cast<BoneIndex>(i)));
        m_boneFront[static_cast<size_t>(i)] = -frame[2];
    }

    // Along the bones. This is what keeps limbs the length they were.
    for (int i = 0; i < bones; ++i)
    {
        const BoneIndex parent = skeleton.GetBone(static_cast<BoneIndex>(i)).parent;
        if (parent != kInvalidBone)
        {
            AddConstraint(static_cast<int>(parent), i);
        }
    }

    // And across the torso. Without these the chest folds flat the moment it lands, because a chain
    // of points in a line has nothing holding its shape.
    const auto boneNamed = [&](const char* name)
    {
        for (int i = 0; i < bones; ++i)
        {
            if (skeleton.GetBone(static_cast<BoneIndex>(i)).name == name)
            {
                return i;
            }
        }
        return -1;
    };

    const int pelvis = boneNamed("pelvis");
    const int chest = boneNamed("chest");
    const int neck = boneNamed("neck");
    const int shoulderLeft = boneNamed("shoulder_left");
    const int shoulderRight = boneNamed("shoulder_right");
    const int hipLeft = boneNamed("upper_leg_left");
    const int hipRight = boneNamed("upper_leg_right");

    AddConstraint(shoulderLeft, shoulderRight);
    AddConstraint(hipLeft, hipRight);
    AddConstraint(shoulderLeft, hipRight);
    AddConstraint(shoulderRight, hipLeft);
    AddConstraint(pelvis, chest);
    AddConstraint(pelvis, neck);
    AddConstraint(shoulderLeft, pelvis);
    AddConstraint(shoulderRight, pelvis);

    // And the joints are given room. A hip to an ankle at two thirds of its straight length is a
    // knee that can bend but not fold flat or invert; the same across each elbow. Across the torso
    // it stops the chest packing down into the hips, which is what turned a body on the floor into
    // a heap rather than a shape.
    const int ankleLeft = boneNamed("foot_left");
    const int ankleRight = boneNamed("foot_right");
    const int handLeft = boneNamed("hand_left");
    const int handRight = boneNamed("hand_right");
    const int head = boneNamed("head");

    // 0.71 of full extension is a joint bent to a right angle, by the cosine rule on two equal
    // segments. That is about as far as a knee or an elbow goes before something stops it.
    AddSpacer(hipLeft, ankleLeft, 0.71f);
    AddSpacer(hipRight, ankleRight, 0.71f);
    AddSpacer(shoulderLeft, handLeft, 0.71f);
    AddSpacer(shoulderRight, handRight, 0.71f);
    // And the hips themselves only fold so far. Without these the knees come up to the chest and
    // the whole body curls into a ball, which is what a collapsed ragdoll looked like: every joint
    // within its limit and the shape still wrong.
    AddSpacer(chest, ankleLeft, 0.66f);
    AddSpacer(chest, ankleRight, 0.66f);
    AddSpacer(pelvis, handLeft, 0.45f);
    AddSpacer(pelvis, handRight, 0.45f);
    AddSpacer(pelvis, chest, 0.92f);
    AddSpacer(pelvis, neck, 0.90f);
    AddSpacer(chest, head, 0.85f);
    AddSpacer(hipLeft, shoulderLeft, 0.88f);
    AddSpacer(hipRight, shoulderRight, 0.88f);
    // The legs keep out of each other, which is most of what stops a corpse tying itself in a knot.
    AddSpacer(ankleLeft, ankleRight, 0.55f);
    AddSpacer(hipLeft, hipRight, 0.95f);

    // The blow lands on the chest and the rest follows through the constraints, which is what makes
    // a body go down the way it was hit rather than dropping straight through itself.
    if (chest >= 0)
    {
        m_previous[static_cast<size_t>(chest)] -= impulse * (1.0f / 60.0f);
    }

    m_age = 0.0f;
    m_stillFor = 0.0f;
    m_active = true;
    m_settled = false;
}

namespace
{
constexpr float kRestAfter = 5.0f; // seconds after it fell
}

void Ragdoll::Step(PhysicsWorld& physics, float dt)
{
    if (!m_active || m_settled || dt <= 0.0f)
    {
        return;
    }
    m_age += dt;

    // Verlet: the velocity is wherever the point was last step, so a constraint that moves a point
    // also changes its velocity for free. That is the whole reason to integrate this way here.
    float fastest = 0.0f;
    for (size_t i = 0; i < m_positions.size(); ++i)
    {
        const glm::vec3 velocity = (m_positions[i] - m_previous[i]) * m_settings.damping;
        fastest = std::max(fastest, glm::length(velocity) / dt);
        m_previous[i] = m_positions[i];
        m_positions[i] += velocity + glm::vec3(0.0f, m_settings.gravity, 0.0f) * dt * dt;

        // And into the scenery, not only onto it.
        //
        // The only collision here was a floor height, so a limb thrown at a wall went straight
        // through it and a body that came to rest against a crate came to rest inside it. Each
        // joint is swept from where it was to where its own speed has taken it, which is one ray per
        // moving joint and none at all once the body has stopped.
        //
        // Its own speed, and not the constraint passes below. Those relax by a centimetre or two a
        // step for as long as a body is settling, in whatever direction the solver happens to want,
        // and sweeping that meant a joint resting on the floor was picked up and put back on it
        // every step for ever. The body never went still, so it never settled, so it was simulated
        // for the rest of the round.
        const glm::vec3 moved = m_positions[i] - m_previous[i];
        const float travel = glm::length(moved);
        const float clearance = i < m_jointRadius.size() ? m_jointRadius[i] : m_settings.radius;
        if (travel > 0.01f)
        {
            const RayHit blocked = physics.RayCast(m_previous[i], moved / travel, travel + clearance);
            // Only what it is running into. A surface it is already leaving is behind it.
            if (blocked && glm::dot(blocked.normal, moved) < 0.0f)
            {
                m_positions[i] = blocked.position + blocked.normal * clearance;
                // Whatever speed it had into the surface is gone; what it had along the surface is
                // kept, less friction. Taking all of it glues a body to the first thing it touches.
                const glm::vec3 along = moved - blocked.normal * glm::dot(moved, blocked.normal);
                m_previous[i] = m_positions[i] - along * (1.0f - m_settings.friction);
            }
        }
    }

    const std::vector<glm::vec3> swept = m_positions;
    for (int pass = 0; pass < m_settings.iterations; ++pass)
    {
        for (const Constraint& constraint : m_constraints)
        {
            glm::vec3& a = m_positions[static_cast<size_t>(constraint.a)];
            glm::vec3& b = m_positions[static_cast<size_t>(constraint.b)];
            const glm::vec3 delta = b - a;
            const float distance = glm::length(delta);
            if (distance < 1e-5f)
            {
                continue;
            }
            // A push-only constraint does nothing while the two are far enough apart. That is the
            // difference between a bone and a joint limit.
            if (constraint.pushOnly && distance >= constraint.length)
            {
                continue;
            }
            const glm::vec3 correction = delta * ((distance - constraint.length) / distance) * 0.5f;
            a += correction;
            b -= correction;
        }
    }
    // And not pushed back into a wall by them. The sweep above kept each joint out of what its own speed carried it into, and then
    // the limbs, pulled straight, dragged a hand or a foot on through the wall it had just stopped at (a body knocked against a
    // wall lay with a foot ten centimetres into it). Walls only: the floor is the trace below, and putting a joint back on it here
    // is the endless settling the sweep above is careful to avoid.
    for (size_t i = 0; i < m_positions.size(); ++i)
    {
        const glm::vec3 pulled = m_positions[i] - swept[i];
        const float distance = glm::length(pulled);
        if (distance < 0.005f)
        {
            continue;
        }
        const float clearance = i < m_jointRadius.size() ? m_jointRadius[i] : m_settings.radius;
        const RayHit wall = physics.RayCast(swept[i], pulled / distance, distance + clearance);
        if (wall && std::abs(wall.normal.y) < 0.7f && glm::dot(wall.normal, pulled) < 0.0f)
        {
            // Back out across the floor only, never up: put back along a wall's slant, a joint dragged against the side of a crate
            // was lifted up it.
            const glm::vec3 across = glm::normalize(glm::vec3(wall.normal.x, 0.0f, wall.normal.z));
            const float inside = glm::dot(wall.position + wall.normal * clearance - m_positions[i], across);
            if (inside > 0.0f)
            {
                m_positions[i] += across * inside;
            }
        }
    }

    // The floor. Traced once per point per step from above it, so a body lands on a crate or a
    // stair rather than on whatever height the level happens to start at.
    for (size_t i = 0; i < m_positions.size(); ++i)
    {
        // The floor under a joint is re-traced only when that joint has moved somewhere new. A body
        // has about twenty of them and it takes a second or two to come to rest, so tracing every
        // one every step was a couple of thousand raycasts per corpse for an answer that barely
        // changes. Fifteen centimetres is well inside the width of anything you can lie on.
        const glm::vec3 flat{m_positions[i].x, 0.0f, m_positions[i].z};
        if (glm::distance(flat, m_groundSampledAt[i]) > 0.15f || m_groundHeight[i] < -900.0f)
        {
            // From just under whatever is over it, not from a metre above it. A body that died
            // under a table, in a crawlspace or in a locker has the underside of something within
            // that metre, and a trace started above it found the top of the thing and called that
            // the floor -- which is the corpse rising slowly up through the table.
            glm::vec3 from = m_positions[i] + glm::vec3(0.0f, 1.0f, 0.0f);
            const RayHit over = physics.RayCast(m_positions[i], glm::vec3(0.0f, 1.0f, 0.0f), 1.0f);
            // A hit at no distance is a joint already inside something, and for that the old way is
            // right: the top of what it is inside is where it has to go.
            if (over && over.distance > 0.02f)
            {
                from = over.position - glm::vec3(0.0f, 0.02f, 0.0f);
            }
            RayHit hit =
                physics.RayCast(from, glm::vec3(0.0f, -1.0f, 0.0f), from.y - m_positions[i].y + 2.0f);
            // Never a floor well above the joint: that is the top of something it has been pushed into
            // -- a ceiling it was thrown up against -- and taking it for the floor lifted the whole body
            // up through the ceiling onto the floor above, where it lay stuck in the wall. A step up is
            // allowed; anything higher, the floor is looked for from the joint itself, downwards.
            if (hit && hit.position.y > m_positions[i].y + 0.35f)
            {
                hit = physics.RayCast(m_positions[i] + glm::vec3(0.0f, 0.05f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 3.0f);
            }
            m_groundTarget[i] = hit ? hit.position.y : -1000.0f;
            m_groundSampledAt[i] = flat;
            if (m_groundHeight[i] < -900.0f)
            {
                m_groundHeight[i] = m_groundTarget[i];
            }
        }

        // Down at once, up over a moment.
        //
        // The trace is only redone when a joint has moved somewhere new, so its answer arrives in
        // steps: drag an arm off the edge of a crate and the floor under it drops half a metre
        // between one reading and the next. Dropping is safe to take outright, because a joint that
        // finds itself above its floor simply falls. Rising is not: the new floor is already under
        // the joint and shoves it up there in a single frame, which is the limb snapping to
        // somewhere it has never been. So a floor that has come up is climbed rather than jumped to.
        m_groundHeight[i] = m_groundTarget[i] < m_groundHeight[i]
                                ? m_groundTarget[i]
                                : std::min(m_groundHeight[i] + kFloorRise * dt, m_groundTarget[i]);

        const float clearance =
            i < m_jointRadius.size() ? m_jointRadius[i] : m_settings.radius;

        const float floor = m_groundHeight[i] + clearance;
        if (m_positions[i].y >= floor)
        {
            continue;
        }
        m_positions[i].y = floor;

        // Friction, applied by dragging the previous position towards the current one: with Verlet
        // that is the same as taking speed out, and it is what stops a body skating.
        const glm::vec3 velocity = m_positions[i] - m_previous[i];
        m_previous[i].x = m_positions[i].x - velocity.x * (1.0f - m_settings.friction);
        m_previous[i].z = m_positions[i].z - velocity.z * (1.0f - m_settings.friction);
        m_previous[i].y = m_positions[i].y + velocity.y * m_settings.bounce;
    }

    // (And at rest after a few seconds whatever: on uneven ground -- a site's land -- a limb kept creeping and twitching down the
    // slope under it, now and then jumping, and the body was never still.)
    if (m_age > kRestAfter)
    {
        m_settled = true;
        return;
    }
    if (fastest < m_settings.settleSpeed)
    {
        m_stillFor += dt;
        if (m_stillFor >= m_settings.settleSeconds)
        {
            // Stopped moving. Left where it lies rather than integrated for the rest of the round.
            m_settled = true;
        }
    }
    else
    {
        m_stillFor = 0.0f;
    }
}

void Ragdoll::ApplyTo(const Skeleton& skeleton, Pose& pose)
{
    if (m_positions.empty())
    {
        return;
    }

    // Written parent first, because writing a bone's global transform rebuilds everything after it.
    const int bones = skeleton.BoneCount();
    for (int i = 0; i < bones; ++i)
    {
        const auto index = static_cast<BoneIndex>(i);
        const glm::vec3 position = m_positions[static_cast<size_t>(i)];

        // A bone points at its first child. A bone with no children keeps its parent's direction,
        // because there is nothing to point at.
        int child = -1;
        for (int j = i + 1; j < bones; ++j)
        {
            if (skeleton.GetBone(static_cast<BoneIndex>(j)).parent == index)
            {
                child = j;
                break;
            }
        }

        glm::vec3 towards = position + glm::vec3(0.0f, 0.1f, 0.0f);
        if (child >= 0)
        {
            towards = m_positions[static_cast<size_t>(child)];
        }
        else if (skeleton.GetBone(index).parent != kInvalidBone)
        {
            const glm::vec3 parent =
                m_positions[static_cast<size_t>(skeleton.GetBone(index).parent)];
            towards = position + (position - parent);
        }

        // The spin about the bone's own length comes from where it was facing last frame, projected
        // square to wherever it is pointing now. A fixed reference cannot answer for a bone that
        // points along it, and the reference used to be a world axis that a body lying down has
        // several bones very near: crossing it turned a limb over in one frame.
        glm::vec3& front = m_boneFront[static_cast<size_t>(i)];
        const glm::vec3 delta = towards - position;
        const float length = glm::length(delta);
        if (length > 1e-5f)
        {
            const glm::vec3 along = delta / length;
            glm::vec3 carried = front - along * glm::dot(front, along);
            if (glm::dot(carried, carried) < 1e-6f)
            {
                // Only when the bone has turned to point exactly where it was facing, which takes a
                // frame-perfect coincidence. Any perpendicular will do and the next frame carries on
                // from it.
                const glm::vec3 fallback = std::abs(along.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f)
                                                                    : glm::vec3(1.0f, 0.0f, 0.0f);
                carried = fallback - along * glm::dot(fallback, along);
            }
            front = glm::normalize(carried);
        }

        pose.SetGlobal(skeleton, index, SegmentFrame(position, towards, front));
    }
}

} // namespace pred
