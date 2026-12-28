#include "Game/Creature/CreatureRig.h"

#include "Engine/Core/Math.h"
#include "Engine/Animation/IK.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace pred
{
namespace
{
float Wrap(float angle)
{
    return std::remainder(angle, glm::two_pi<float>());
}

float Smooth(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// How much of the gap to close this frame, for something easing towards a target at `rate`
float Ease(float rate, float dt)
{
    return 1.0f - std::exp(-rate * std::max(dt, 0.0f));
}

// `from` turned towards `to` by at most `most` radians, about `about` when they are opposite; all unit
glm::vec3 Turned(const glm::vec3& from, const glm::vec3& to, float most, const glm::vec3& about)
{
    const float angle = std::acos(std::clamp(glm::dot(from, to), -1.0f, 1.0f));
    if (angle <= most)
    {
        return to;
    }
    const glm::vec3 axis = glm::cross(from, to);
    return glm::angleAxis(most, glm::length(axis) > 1e-3f ? glm::normalize(axis) : about) * from;
}

glm::vec3 Apply(const glm::mat4& m, const glm::vec3& p)
{
    return glm::vec3(m * glm::vec4(p, 1.0f));
}

// How far each joint of a tail bends from how it is held, in radians
constexpr float kTailBend = 0.4f;

// The turn from one direction to another
glm::quat Turned(const glm::vec3& from, const glm::vec3& to)
{
    const glm::vec3 axis = glm::cross(from, to);
    const float w = 1.0f + glm::dot(from, to);
    return w < 1.0e-4f ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f) : glm::normalize(glm::quat(w, axis.x, axis.y, axis.z));
}

// A direction brought to within `most` of another
glm::vec3 Within(const glm::vec3& of, const glm::vec3& way, float most)
{
    const float cosine = std::clamp(glm::dot(of, way), -1.0f, 1.0f);
    if (std::acos(cosine) <= most)
    {
        return way;
    }
    glm::vec3 side = way - of * cosine;
    if (glm::length(side) < 1.0e-4f)
    {
        side = glm::cross(of, std::abs(of.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f));
    }
    return of * std::cos(most) + glm::normalize(side) * std::sin(most);
}

// A rotation about a point
glm::mat4 RotateAbout(const glm::vec3& pivot, const glm::quat& turn)
{
    return glm::translate(glm::mat4(1.0f), pivot) * glm::mat4_cast(turn) * glm::translate(glm::mat4(1.0f), -pivot);
}

// A frame without the stretch breathing puts in it, for carrying other things rigidly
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

uint32_t Next(uint32_t& state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

float Unit(uint32_t& state)
{
    return static_cast<float>(Next(state) & 0xFFFFFFu) / 16777215.0f;
}

} // namespace

const char* RigActionName(RigAction action)
{
    switch (action)
    {
    case RigAction::None:
        return "none";
    case RigAction::Swipe:
        return "swipe";
    case RigAction::Lunge:
        return "lunge";
    case RigAction::Bite:
        return "bite";
    case RigAction::Grab:
        return "grab";
    case RigAction::Carry:
        return "carry";
    case RigAction::Roar:
        return "roar";
    case RigAction::Bash:
        return "bash";
    case RigAction::Feed:
        return "feed";
    case RigAction::Sleep:
        return "sleep";
    case RigAction::Stagger:
        return "stagger";
    case RigAction::Rear:
        return "rear";
    case RigAction::Shake:
        return "shake";
    case RigAction::Scratch:
        return "scratch";
    case RigAction::Paw:
        return "paw";
    case RigAction::Stretch:
        return "stretch";
    case RigAction::Take:
        return "take";
    case RigAction::Tend:
        return "tend";
    case RigAction::Listen:
        return "listen";
    case RigAction::Cast:
        return "cast";
    case RigAction::Rock:
        return "rock";
    case RigAction::Count:
        break;
    }
    return "?";
}

CreatureManner CreatureManner::FromSeed(uint32_t seed)
{
    uint32_t state = seed * 3266489917u + 0x2545F491u;
    state ^= state >> 15;
    const auto between = [&](float low, float high) { return low + (high - low) * Unit(state); };
    CreatureManner m;
    m.start = static_cast<Start>(static_cast<int>(Unit(state) * 3.999f));
    m.paces = Unit(state) < 0.35f;
    m.carriage = between(-0.42f, 0.32f);
    m.ride = between(-0.12f, 0.03f);
    m.cadence = between(0.84f, 1.2f);
    m.stepLift = Unit(state) < 0.3f ? between(1.6f, 2.2f) : between(0.7f, 1.25f);
    m.waddle = between(0.02f, 0.1f);
    m.slink = Unit(state) < 0.45f ? between(0.05f, 0.13f) : between(0.0f, 0.03f);
    m.nod = Unit(state) < 0.4f ? between(0.05f, 0.11f) : 0.0f;
    m.snaps = Unit(state) < 0.4f;
    m.glance = between(0.1f, 0.6f);
    m.glanceRate = between(0.6f, 1.7f);
    m.shifts = between(0.5f, 2.2f);
    return m;
}

void CreatureRig::Startle(float strength)
{
    m_startled = 1.0f;
    m_startStrength = std::clamp(strength, 0.0f, 1.0f);
}

void CreatureRig::Init(const CreatureAnatomy& anatomy, const CreatureSkin& skin, const glm::vec3& position, float yaw)
{
    m_anatomy = &anatomy;
    m_skin = &skin;
    m_rest = anatomy.Rest();
    m_manner = CreatureManner::FromSeed(anatomy.seed);
    m_bones.resize(skin.bones.size());
    m_skinning.assign(skin.bones.size(), glm::mat4(1.0f));
    for (size_t b = 0; b < skin.bones.size(); ++b)
    {
        m_bones[b] = skin.bones[b].rest;
    }
    m_root = glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(glm::angleAxis(-yaw, glm::vec3(0.0f, 1.0f, 0.0f)));
    m_feet.assign(m_rest.legs.size(), Foot{});
    for (size_t i = 0; i < m_rest.legs.size(); ++i)
    {
        const CreatureAnatomy::Leg& leg = m_rest.legs[i];
        Foot& foot = m_feet[i];
        foot.planted = Apply(m_root, leg.foot);
        foot.yaw = yaw;
        foot.group = (static_cast<int>(i / 2) + (leg.side > 0.0f ? 1 : 0)) % 2;
    }
    m_trunk.clear();
    for (size_t v = 0; v < skin.weights.size(); v += 13)
    {
        float held = 0.0f;
        for (size_t k = 0; k < 4; ++k)
        {
            held += std::find(skin.spine.begin(), skin.spine.end(), static_cast<int>(skin.weights[v].bone[k])) != skin.spine.end() ? skin.weights[v].weight[k] : 0.0f;
        }
        if (held > 0.6f)
        {
            m_trunk.push_back(static_cast<uint32_t>(v));
        }
    }
    m_tailPoints.clear();
    m_tailVelocity.clear();
    if (!skin.tail.empty())
    {
        m_tailPoints.push_back(Apply(m_root, skin.bones[static_cast<size_t>(skin.tail.front())].head));
        for (const int bone : skin.tail)
        {
            m_tailPoints.push_back(Apply(m_root, skin.bones[static_cast<size_t>(bone)].tail));
        }
        m_tailVelocity.assign(m_tailPoints.size(), glm::vec3(0.0f));
    }
    m_lastYaw = yaw;
    m_random = anatomy.seed * 2654435761u + 1u;
    m_twitchAt = 1.5f + Unit(m_random) * 3.0f;
    {
        uint32_t h = anatomy.seed * 2246822519u + 0x9E3779B9u;
        h ^= h >> 13;
        h *= 0x85EBCA6Bu;
        h ^= h >> 16;
        m_strange = std::clamp((static_cast<float>(h % 1000u) / 1000.0f - 0.33f) / 0.67f, 0.0f, 1.0f);
    }
    m_nextTiltAt = 2.0f + Unit(m_random) * 4.0f;
    m_nextStillAt = 8.0f + Unit(m_random) * 12.0f;
    m_nextShudderAt = 12.0f + Unit(m_random) * 30.0f;
    m_nextSniffAt = 3.0f + Unit(m_random) * 6.0f;
    m_initialised = true;
}

void CreatureRig::Flinch(int bone, const glm::vec3& direction, float strength)
{
    if (!m_initialised)
    {
        return;
    }
    // Knocked away from the hit, about an axis square to it
    const glm::vec3 local = glm::vec3(glm::inverse(m_root) * glm::vec4(direction, 0.0f));
    glm::vec3 axis = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), local);
    if (glm::length(axis) < 1e-4f)
    {
        axis = glm::vec3(1.0f, 0.0f, 0.0f);
    }
    const bool head = bone >= 0 && static_cast<size_t>(bone) < m_skin->bones.size() &&
                      (m_skin->bones[static_cast<size_t>(bone)].kind == BoneKind::Head ||
                       m_skin->bones[static_cast<size_t>(bone)].kind == BoneKind::Neck);
    m_flinchVelocity += glm::normalize(axis) * strength * (head ? 9.0f : 5.0f);
}

void CreatureRig::PlaceFeet(const RigInput& input, float legScale)
{
    const float dt = std::max(input.dt, 0.0f);
    // Up, for the body
    const glm::vec3 surfaceUp = input.surface * glm::vec3(0.0f, 1.0f, 0.0f);
    const bool onFloor = surfaceUp.y > 0.95f;
    const glm::vec3 flatVelocity = input.velocity - surfaceUp * glm::dot(input.velocity, surfaceUp);
    const float speed = glm::length(flatVelocity);
    // A quicker step the faster it goes, and further ahead of the hip
    const float turning = std::abs(m_turnRate);
    const float quickest = std::clamp(0.1f * std::sqrt(legScale / 0.9f), 0.04f, 0.1f);
    const float stepTime = std::clamp(0.34f * legScale / (0.35f + speed * 0.5f + turning * 0.35f) * m_manner.cadence, quickest, 0.36f);
    // How fast it goes for its size
    const float legsPerSecond = speed / std::max(legScale, 0.05f);
    const glm::quat turnAhead = glm::angleAxis(-m_turnRate * stepTime * 0.6f, glm::vec3(0.0f, 1.0f, 0.0f));
    // Down a moment once it is down, its weight on it
    const float settling = std::max(stepTime * 0.35f, 0.05f);
    // Put down as far ahead of its hip as it is behind it when it lifts
    const float reach = legScale * (0.45f + 0.3f * std::clamp((legsPerSecond - 3.0f) / 6.0f, 0.0f, 1.0f));
    const float ahead = std::min(speed * (stepTime + settling) * 0.5f, reach);
    const glm::vec3 going = speed > 1e-3f ? flatVelocity / speed : glm::vec3(0.0f);
    const float threshold = legScale * (speed > 0.2f ? 0.16f : 0.12f);
    // Running flat out on four legs, the front pair and the back pair by turns
    const bool gallops = m_feet.size() == 4 && !m_anatomy->person && m_anatomy->plan != BodyPlan::Biped && m_upright < 0.1f && onFloor;
    m_galloping = gallops && m_lame < 0.5f && legsPerSecond > (m_galloping ? 3.2f : 3.9f);
    const bool paces = m_manner.paces && m_feet.size() == 4 && !m_anatomy->person && onFloor;
    for (size_t i = 0; i < m_feet.size(); ++i)
    {
        const int side = m_rest.legs[i].side > 0.0f ? 1 : 0;
        const int pair = static_cast<int>(i / 2);
        m_feet[i].group = m_galloping ? pair % 2 : paces ? side : (pair + side) % 2;
    }

    int steppingGroup[2] = {0, 0};
    for (const Foot& foot : m_feet)
    {
        if (foot.stepping)
        {
            ++steppingGroup[foot.group];
        }
    }

    for (size_t i = 0; i < m_feet.size(); ++i)
    {
        Foot& foot = m_feet[i];
        const CreatureAnatomy::Leg& leg = m_rest.legs[i];
        // Asleep, its feet drawn in under it
        const float tuck = 1.0f - 0.35f * Smooth(m_sleep);
        glm::vec3 desired = Apply(m_root, turnAhead * glm::vec3(leg.foot.x * tuck, 0.0f, leg.foot.z * (0.85f + 0.15f * tuck)));
        // One of a pair a little before the other
        const float uneven = m_galloping ? (leg.side > 0.0f ? 0.16f : -0.16f) * ahead : 0.0f;
        // The leg it is lame on barely reaches out, is hardly stood on, and is up again at once
        const float lame = static_cast<int>(i) == m_lameLeg ? m_lame : 0.0f;
        const glm::vec3 lead = going * (ahead * (1.0f - 0.55f * lame) + uneven + speed * (foot.stepping ? (1.0f - foot.progress) * foot.duration : stepTime));
        desired += lead;
        if (!onFloor)
        {
            // On a wall or a ceiling
            glm::vec3 hit;
            if (input.probe && input.probe(desired + surfaceUp * (m_anatomy->hipHeight + 0.3f), -surfaceUp,
                                           m_anatomy->hipHeight * 2.5f + 0.6f, hit))
            {
                desired = hit;
            }
        }
        else if (input.ground)
        {
            // Not on the far side of a wall it is standing against
            if (input.probe)
            {
                const glm::vec3 middle = input.position + glm::vec3(0.0f, m_anatomy->hipHeight * 0.6f, 0.0f);
                const glm::vec3 out{desired.x - middle.x, 0.0f, desired.z - middle.z};
                const float length = glm::length(out);
                glm::vec3 met;
                if (length > 0.05f && input.probe(middle, out / length, length + 0.1f, met))
                {
                    const float keep = std::max(glm::distance(glm::vec2(met.x, met.z), glm::vec2(middle.x, middle.z)) - 0.12f, 0.0f);
                    desired.x = middle.x + out.x / length * keep;
                    desired.z = middle.z + out.z / length * keep;
                }
            }
            float height = 0.0f;
            if (input.ground(desired + glm::vec3(0.0f, m_anatomy->hipHeight + 0.3f, 0.0f), m_anatomy->hipHeight * 2.5f + 0.6f,
                             height))
            {
                desired.y = height;
            }
            else
            {
                desired.y = input.position.y;
            }
        }
        else
        {
            desired.y = input.position.y;
        }

        if (input.airborne > 0.0f)
        {
            // In the air
            foot.reaching = true;
            foot.stepping = false;
            continue;
        }
        if (leg.pair->held)
        {
            foot.reaching = true;
            foot.stepping = false;
            continue;
        }
        if (m_upright > 0.3f && (leg.pair->arm || (leg.pair->along < 0.2f && m_anatomy->plan != BodyPlan::Biped)))
        {
            // Up on its back legs
            foot.reaching = true;
            foot.stepping = false;
            continue;
        }
        if (foot.reaching)
        {
            // Back from a reach or a jump
            foot.reaching = false;
            foot.stepping = true;
            foot.progress = 0.0f;
            foot.duration = 0.16f;
            foot.from = foot.planted;
            foot.to = desired;
            foot.fromYaw = foot.yaw;
            foot.toYaw = input.yaw;
            continue;
        }
        if (foot.stepping)
        {
            foot.progress += dt / std::max(foot.duration, 0.05f);
            // Where it is coming down kept up with where it should
            if (foot.progress < 0.75f)
            {
                foot.to += (desired - foot.to) * std::min(dt * 12.0f, 1.0f);
            }
            if (foot.progress >= 1.0f)
            {
                foot.stepping = false;
                foot.down = 0.0f;
                foot.planted = foot.to;
                // Its weight onto it: kept off a bad leg, and dropped on the next
                m_weightDipSpeed -= m_anatomy->hipHeight * (0.35f + 0.9f * std::clamp(speed / 3.0f, 0.0f, 1.0f)) * (lame > 0.0f ? 1.0f - 1.7f * lame : 1.0f + 0.8f * m_lame);
                // Kept for whoever listens, and only so many
                if (m_footfalls.size() < 16)
                {
                    m_footfalls.push_back(foot.to);
                }
                foot.yaw = foot.toYaw;
                --steppingGroup[foot.group];
            }
            continue;
        }
        foot.down += dt;
        glm::vec3 apart = desired - foot.planted;
        const float heightApart = glm::dot(apart, surfaceUp);
        apart -= surfaceUp * heightApart;
        // How far its hip has gone on past it, and how far off to the side it is
        apart -= lead;
        const float past = glm::dot(apart, going);
        const float distance = speed > 0.2f ? std::max(glm::length(apart - going * past), std::max(past * threshold / std::max(ahead * 0.92f, threshold), -past - ahead * 1.3f)) : glm::length(apart + lead);
        const float twist = std::abs(Wrap(input.yaw - foot.yaw));
        const bool wants = distance > threshold * (1.0f - 0.6f * lame) || twist > 0.35f || std::abs(heightApart) > legScale * 0.35f;
        const bool mustNow = distance > threshold * (speed > 0.2f ? 2.0f : 3.5f) || twist > 1.3f;
        const bool otherDown = steppingGroup[1 - foot.group] == 0;
        const bool settled = foot.down > settling * (1.0f - 0.7f * lame);
        if ((wants && otherDown && settled) || mustNow)
        {
            foot.stepping = true;
            foot.progress = 0.0f;
            foot.duration = stepTime * (1.0f + 0.6f * lame);
            foot.from = foot.planted;
            foot.to = desired;
            foot.fromYaw = foot.yaw;
            foot.toYaw = input.yaw;
            ++steppingGroup[foot.group];
        }
    }
}

void CreatureRig::Update(const RigInput& input)
{
    if (!m_initialised)
    {
        return;
    }
    const CreatureAnatomy& a = *m_anatomy;
    const CreatureSkin& skin = *m_skin;
    const float dt = std::max(input.dt, 0.0f);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    const glm::vec3 surfaceUp = input.surface * up;
    m_root = glm::translate(glm::mat4(1.0f), input.position) * glm::mat4_cast(input.surface * glm::angleAxis(-input.yaw, up));
    const glm::mat4 rootInverse = glm::inverse(m_root);

    float legScale = 0.0f;
    float walkedOn = 0.0f;
    bool hasHands = false;
    for (const LegPair& pair : a.legs)
    {
        legScale += pair.held ? 0.0f : pair.upper + pair.lower;
        walkedOn += pair.held ? 0.0f : 1.0f;
        hasHands = hasHands || pair.held;
    }
    legScale /= std::max(walkedOn, 1.0f);
    // Which leg, by who it is
    if (m_lameLeg < 0)
    {
        std::vector<int> stoodOn;
        for (size_t i = 0; i < m_rest.legs.size(); ++i)
        {
            if (!m_rest.legs[i].pair->held && !m_rest.legs[i].pair->arm)
            {
                stoodOn.push_back(static_cast<int>(i));
            }
        }
        m_lameLeg = stoodOn.empty() ? 0 : stoodOn[(a.seed / 7u) % stoodOn.size()];
    }
    m_lame += (std::clamp(input.hurt, 0.0f, 1.0f) - m_lame) * Ease(1.5f, dt);
    m_upright = std::clamp(input.upright, 0.0f, 1.0f) * (a.uprightLean > 0.0f ? 1.0f : 0.0f);
    // Asleep: lain down over a second and a half, up again in a moment
    const bool lying = input.action == RigAction::Sleep && input.actionPhase >= 1.0f;
    m_sleep += ((lying ? 1.0f : 0.0f) - m_sleep) * Ease(lying ? 1.3f : 4.5f, dt);
    const float sleep = Smooth(m_sleep);
    m_upright *= 1.0f - sleep;
    const float sleepSide = (a.seed & 1u) != 0u ? 1.0f : -1.0f;
    const glm::vec3 flatVelocity = input.velocity - surfaceUp * glm::dot(input.velocity, surfaceUp);
    const float speed = glm::length(flatVelocity);
    const float pace = std::clamp(speed / 1.2f, 0.0f, 1.0f);

    // Life on top of what it is doing
    const float t = input.time;
    const bool idleAction = input.action == RigAction::None;
    m_exertion = std::clamp(m_exertion + (speed > 3.2f ? 0.22f : -0.06f) * dt, 0.0f, 1.0f);
    m_breath = std::fmod(m_breath + (1.1f + 0.7f * pace + input.windup + 2.2f * m_exertion) * dt, glm::two_pi<float>());
    const bool lyingNow = input.action == RigAction::Sleep;
    if (t >= m_nextStillAt)
    {
        if (m_strange > 0.25f && speed < 0.3f && idleAction && !lyingNow)
        {
            m_stillUntil = t + 1.5f + 2.5f * Unit(m_random);
        }
        m_nextStillAt = t + (26.0f - 16.0f * m_strange) + 20.0f * Unit(m_random);
    }
    const float still = (t < m_stillUntil && speed < 0.3f && idleAction) ? 1.0f : 0.0f;
    if (t >= m_nextShudderAt)
    {
        if (!lyingNow)
        {
            m_shudderUntil = t + 0.25f + 0.3f * Unit(m_random);
        }
        m_nextShudderAt = t + (55.0f - 38.0f * m_strange) + 30.0f * Unit(m_random);
    }
    const float shudder = t < m_shudderUntil ? std::sin(glm::pi<float>() * (m_shudderUntil - t) / 0.55f) : 0.0f;
    if (t >= m_nextSniffAt)
    {
        if (!input.look && speed < 1.4f && input.crouch < 0.6f && idleAction && !lyingNow)
        {
            m_sniffUntil = t + 1.2f + 1.4f * Unit(m_random);
        }
        m_nextSniffAt = t + 5.0f + 9.0f * Unit(m_random);
    }
    const float sniff = t < m_sniffUntil && idleAction ? Smooth(std::min((m_sniffUntil - t) * 3.0f, 1.0f)) : 0.0f;
    if (t >= m_nextTiltAt)
    {
        const bool watching = input.look && speed < 0.8f && idleAction && !lyingNow;
        m_tiltWanted = watching ? (Unit(m_random) < 0.5f ? -1.0f : 1.0f) * (0.22f + 0.5f * m_strange) * (0.6f + 0.4f * Unit(m_random)) : 0.0f;
        m_tiltUntil = t + 1.2f + 2.5f * Unit(m_random);
        m_nextTiltAt = m_tiltUntil + 2.0f + 5.0f * Unit(m_random);
    }
    if (t >= m_tiltUntil || !input.look || !idleAction)
    {
        m_tiltWanted = 0.0f;
    }
    // Over and back as an animal turns its head
    m_tilt += (m_tiltWanted - m_tilt) * Ease(m_strange > 0.55f ? 12.0f : 3.0f, dt);

    // Turning: how fast, smoothed, and the spine bent into it
    const float turned = Wrap(input.yaw - m_lastYaw);
    m_lastYaw = input.yaw;
    const float rate = dt > 1e-5f ? turned / dt : 0.0f;
    m_turnRate += (rate - m_turnRate) * Ease(8.0f, dt);
    m_bend += (std::clamp(m_turnRate * 0.1f, -0.22f, 0.22f) - m_bend) * Ease(6.0f, dt);
    m_stride += speed * dt;
    // Its weight: over into a turn taken at speed, and back or forward as it stops or sets off
    m_lean += (std::clamp(m_turnRate * speed * 0.012f, -0.07f, 0.07f) - m_lean) * Ease(4.0f, dt);
    const float gained = dt > 1e-5f ? (speed - m_lastPace) / dt : 0.0f;
    m_lastPace = speed;
    m_brace += (std::clamp(-gained / 10.0f, -1.0f, 1.0f) - m_brace) * Ease(7.0f, dt);

    PlaceFeet(input, legScale);

    // Where each foot is now, in the world
    std::vector<glm::vec3> footWorld(m_feet.size());
    std::vector<float> footYaw(m_feet.size());
    for (size_t i = 0; i < m_feet.size(); ++i)
    {
        const Foot& foot = m_feet[i];
        if (foot.stepping)
        {
            const float s = Smooth(foot.progress);
            const float lift = legScale * 0.13f * (surfaceUp.y > 0.95f ? m_manner.stepLift : 1.0f) + 0.02f;
            footWorld[i] = glm::mix(foot.from, foot.to, s) + surfaceUp * (lift * std::sin(glm::pi<float>() * std::clamp(foot.progress, 0.0f, 1.0f)));
            footYaw[i] = foot.fromYaw + Wrap(foot.toYaw - foot.fromYaw) * s;
        }
        else
        {
            // Standing, a bad one kept just off the ground
            const float spared = static_cast<int>(i) == m_lameLeg ? m_lame * (1.0f - pace) * (1.0f - sleep) : 0.0f;
            footWorld[i] = foot.planted + surfaceUp * (0.09f * legScale * spared);
            footYaw[i] = foot.yaw;
        }
    }

    // How high the body rides
    float footHeight = 0.0f;
    float frontHeight = 0.0f;
    float backHeight = 0.0f;
    int front = 0;
    int back = 0;
    int counted = 0;
    for (size_t i = 0; i < m_feet.size(); ++i)
    {
        if (m_feet[i].reaching)
        {
            continue;
        }
        const glm::vec3 footAt = m_feet[i].stepping ? glm::mix(m_feet[i].from, m_feet[i].to, Smooth(m_feet[i].progress)) : footWorld[i];
        const float height = glm::dot(footAt - input.position, surfaceUp);
        footHeight += height;
        ++counted;
        if (m_rest.legs[i].pair->along < 0.5f)
        {
            frontHeight += height;
            ++front;
        }
        else
        {
            backHeight += height;
            ++back;
        }
    }
    footHeight = counted > 0 ? footHeight / static_cast<float>(counted) : 0.0f;
    m_lift += (std::clamp(footHeight, -0.5f, 0.5f) * 0.7f - m_lift) * Ease(10.0f, dt);
    float pitchTarget = 0.0f;
    if (front > 0 && back > 0)
    {
        pitchTarget = std::atan2(frontHeight / static_cast<float>(front) - backHeight / static_cast<float>(back),
                                 std::max(a.length, 0.3f));
    }

    const float stepLength = std::max(legScale * 0.6f, 0.2f);
    // Its height going with its feet
    SpringTo(m_weightDip, m_weightDipSpeed, 0.0f, 60.0f, 10.0f, dt);
    m_weightDip = std::clamp(m_weightDip, -a.hipHeight * 0.08f, a.hipHeight * 0.04f);
    const float bob = std::abs(std::sin(m_stride * glm::pi<float>() / stepLength)) * 0.012f * a.hipHeight * pace + m_weightDip;
    // Over onto the side of the feet that are down
    {
        float side = 0.0f;
        for (size_t i = 0; i < m_feet.size() && i < m_rest.legs.size(); ++i)
        {
            if (m_feet[i].stepping)
            {
                side -= m_rest.legs[i].foot.x > 0.0f ? 1.0f : -1.0f;
            }
        }
        m_standingSide += (std::clamp(side, -1.0f, 1.0f) - m_standingSide) * Ease(9.0f, dt);
        float fore = 0.0f;
        for (size_t i = 0; i < std::min<size_t>(m_feet.size(), 2) && i < m_rest.legs.size(); ++i)
        {
            fore -= m_feet[i].stepping ? (m_rest.legs[i].foot.x > 0.0f ? 1.0f : -1.0f) : 0.0f;
        }
        m_foreSide += (std::clamp(fore, -1.0f, 1.0f) - m_foreSide) * Ease(7.0f, dt);
    }
    // Its back leaned down first, then its knees
    const float duck = std::clamp(input.duck, 0.0f, 1.0f);
    const float crouchDrop = a.hipHeight * std::max(0.35f * input.crouch + 0.32f * input.squeeze, 0.42f * duck * duck);
    // Lain down: its belly on the ground, over a little onto one side
    const float sleepBreath = std::sin(input.time * 0.95f + static_cast<float>(a.seed % 13u));
    const float lieDrop = std::max(a.hipHeight - a.depth * 0.6f - crouchDrop, 0.0f) * sleep - 0.012f * a.hipHeight * sleepBreath * sleep;
    const float draw = std::max(a.headLength * 2.0f, 0.6f);
    float forward = -0.25f * input.windup * draw * 0.4f; // drawn back before a strike
    float rise = 0.1f * input.windup * draw * 0.4f;
    const float phase = std::clamp(input.actionPhase, 0.0f, 1.0f);
    const float swing = std::sin(glm::pi<float>() * phase);
    // Into a pose, held, and out of it
    const float held = Smooth(phase / 0.25f) * (1.0f - Smooth((phase - 0.75f) / 0.25f));
    const float shaking = input.action == RigAction::Shake ? std::sin(phase * glm::two_pi<float>() * 5.5f) * swing : 0.0f;
    float actionRoll = shaking * 0.17f;
    // Going about its own business, it carries itself its own way
    const float easy = std::clamp(1.0f - 2.0f * std::max({input.crouch, input.squeeze, duck, input.windup, m_feed, m_upright}), 0.0f, 1.0f) * (1.0f - sleep) *
                       (idleAction ? 1.0f : 1.0f - held);
    rise += m_manner.ride * a.hipHeight * easy;
    m_startled = std::max(m_startled - dt / 1.1f, 0.0f);
    const float start = Smooth(std::min((1.0f - m_startled) / 0.09f, 1.0f)) * Smooth(std::min(m_startled / 0.6f, 1.0f)) * m_startStrength * (1.0f - sleep) * (1.0f - duck);
    float startHead = 0.0f;
    float startShiver = 0.0f;
    if (start > 0.0f)
    {
        switch (m_manner.start)
        {
        case CreatureManner::Start::Recoil:
            forward -= 0.16f * a.length * start;
            pitchTarget += 0.16f * start;
            startHead = 0.35f * start;
            break;
        case CreatureManner::Start::Flatten:
            rise -= 0.3f * a.hipHeight * start;
            startHead = -0.3f * start;
            break;
        case CreatureManner::Start::Rise:
            rise += 0.08f * a.hipHeight * start;
            startHead = 0.5f * start;
            break;
        case CreatureManner::Start::Shiver:
            rise -= 0.06f * a.hipHeight * start;
            startShiver = start;
            break;
        case CreatureManner::Start::Count:
            break;
        }
    }
    float rearing = 0.0f;
    switch (input.action)
    {
    case RigAction::Lunge:
        // Down and back to gather, then flung forward
        forward += phase < 0.3f ? -0.1f * a.length * (phase / 0.3f) : 0.45f * a.length * Smooth((phase - 0.3f) / 0.3f) * (1.0f - Smooth((phase - 0.75f) / 0.25f));
        rise += phase < 0.3f ? -0.12f * a.hipHeight * (phase / 0.3f) : 0.0f;
        pitchTarget -= 0.15f * swing;
        break;
    case RigAction::Roar:
        pitchTarget += 0.35f * swing;
        rise += 0.12f * a.hipHeight * swing;
        break;
    case RigAction::Bash:
        forward += 0.22f * a.length * Smooth(phase / 0.4f) * (1.0f - Smooth((phase - 0.5f) / 0.5f));
        break;
    case RigAction::Swipe:
        pitchTarget += 0.08f * swing;
        break;
    case RigAction::Stagger:
    {
        // Thrown over to one side, its legs giving, and caught
        const float blow = Smooth(phase / 0.22f) * (1.0f - Smooth((phase - 0.3f) / 0.7f));
        actionRoll += static_cast<float>(input.actionSide) * 0.34f * blow;
        rise -= 0.2f * a.hipHeight * blow;
        pitchTarget -= 0.14f * blow;
        break;
    }
    case RigAction::Rear:
        rearing = 0.72f * held + 0.05f * std::sin(t * 7.0f) * held;
        break;
    case RigAction::Paw:
        rise -= 0.07f * a.hipHeight * held;
        pitchTarget -= 0.12f * held;
        break;
    case RigAction::Scratch:
        rise -= 0.05f * a.hipHeight * held;
        actionRoll -= static_cast<float>(input.actionSide) * 0.08f * held;
        break;
    case RigAction::Tend:
        rise -= 0.16f * a.hipHeight * held;
        pitchTarget -= 0.1f * held;
        break;
    case RigAction::Listen:
        rise += 0.05f * a.hipHeight * held;
        pitchTarget += 0.06f * held;
        break;
    case RigAction::Cast:
        rise -= 0.14f * a.hipHeight * held;
        pitchTarget -= 0.14f * held;
        break;
    case RigAction::Rock:
        actionRoll += 0.11f * std::sin(phase * glm::two_pi<float>() * 3.0f) * held;
        rise -= 0.05f * a.hipHeight * held;
        break;
    case RigAction::Stretch:
        rise -= 0.1f * a.hipHeight * held;
        pitchTarget -= 0.42f * held;
        forward -= 0.12f * a.length * held;
        break;
    default:
        break;
    }
    // Down over what it is eating
    {
        const bool eating = input.action == RigAction::Feed;
        const bool taking = input.action == RigAction::Take;
        const float bent = Smooth(phase / 0.4f) * (1.0f - Smooth((phase - 0.6f) / 0.4f));
        if (eating || taking)
        {
            if (m_feed < 0.02f)
            {
                m_feedAt = input.actionTarget;
            }
            m_feedAt += (input.actionTarget - m_feedAt) * Ease(taking ? 12.0f : 2.5f, dt);
        }
        m_feed += ((eating ? 1.0f : taking ? 0.85f * bent : 0.0f) - m_feed) * Ease(taking ? 11.0f : eating ? 2.2f : 1.6f, dt);
        m_feedReach += ((input.actionSide <= 0 ? 0.0f : eating ? 1.0f : taking ? bent : 0.0f) - m_feedReach) * Ease(taking ? 14.0f : 3.0f, dt);
        rise -= 0.38f * a.hipHeight * m_feed;
        pitchTarget -= 0.55f * m_feed;
        forward += 0.08f * a.length * m_feed;
    }
    if (input.airborne > 0.0f)
    {
        // Nose up leaving the ground, nose down coming back to it
        pitchTarget += 0.35f * std::cos(input.airborne * glm::pi<float>());
    }
    // Not under a door's frame, where there is no room to
    const float room = 1.0f - std::clamp(std::max(duck, input.squeeze) * 10.0f, 0.0f, 1.0f);
    pitchTarget += m_brace * (m_brace > 0.0f ? 0.2f : 0.1f) * room;
    rise -= 0.09f * a.hipHeight * std::abs(m_brace);
    m_pitch += (std::clamp(pitchTarget, -0.6f, 0.6f) - m_pitch) * Ease(7.0f, dt);
    // Its front thrown up off its back legs and down again, stride by stride
    {
        float frontUp = 0.0f;
        for (size_t i = 0; m_galloping && i < m_feet.size(); ++i)
        {
            frontUp += m_feet[i].stepping ? (i < 2 ? 0.5f : -0.5f) : 0.0f;
        }
        m_rock += (frontUp - m_rock) * Ease(12.0f, dt);
    }
    // Standing, its weight shifting from side to side a little
    const float weightShift = 0.03f * m_manner.shifts * std::sin(t * 0.55f + static_cast<float>(a.seed % 31u)) * (1.0f - pace) * (1.0f - still) * (1.0f - sleep);
    const float roll = m_standingSide * m_manner.waddle * pace + 0.2f * sleepSide * sleep + weightShift + actionRoll - m_lean - (m_rest.legs.empty() ? 0.0f : m_rest.legs[static_cast<size_t>(m_lameLeg)].side) * 0.07f * m_lame * (1.0f - sleep);
    const glm::vec3 jitter = glm::vec3(std::sin(t * 67.0f), 0.5f * std::sin(t * 53.0f), std::sin(t * 71.0f)) * (0.014f * a.hipHeight * std::max(shudder, startShiver));

    const glm::vec3 pivot{0.0f, a.hipHeight * 0.6f, 0.0f};
    // Up on its back legs
    const float restSlope = std::atan2(m_rest.shoulders.y - m_rest.rump.y, std::max(m_rest.rump.z - m_rest.shoulders.z, 0.1f));
    // One built as a person bends at the hips to get down to the ground, and any lies flat
    const float stoop = std::max(Smooth(std::min(duck * 1.3f, 1.0f)), std::max(a.person ? Smooth(m_feed) : 0.0f, sleep));
    const float uprightAngle = glm::mix(std::max(Smooth(m_upright) * std::max(a.uprightLean - restSlope, 0.0f), rearing), std::min(-restSlope * 0.85f, 0.0f), stoop);
    glm::mat4 standUp(1.0f);
    // One built as a person lies on its side
    glm::mat4 onSide(1.0f);
    if (std::abs(uprightAngle) > 1e-4f)
    {
        float hindmost = 0.0f;
        for (const LegPair& pair : a.legs)
        {
            hindmost = std::max(hindmost, pair.along);
        }
        const glm::vec3 hips{0.0f, a.HipY(hindmost), -a.length * 0.5f + a.length * hindmost};
        standUp = RotateAbout(hips, glm::angleAxis(uprightAngle, glm::vec3(1.0f, 0.0f, 0.0f)));
        if (a.person && sleep > 0.0f)
        {
            onSide = RotateAbout(hips, glm::angleAxis(1.3f * sleepSide * sleep, glm::vec3(0.0f, 0.0f, 1.0f)));
        }
        rise += 0.08f * a.hipHeight * std::max(Smooth(m_upright), held * (rearing > 0.0f ? 1.0f : 0.0f)) * (1.0f - duck);
    }
    const glm::mat4 body = glm::translate(glm::mat4(1.0f), glm::vec3(m_shove.x, m_lift + bob - crouchDrop - lieDrop - m_restDown + rise, m_shove.y - forward) + jitter) * RotateAbout(pivot, glm::angleAxis(m_restTip, glm::vec3(1.0f, 0.0f, 0.0f))) * onSide * standUp *
                           RotateAbout(pivot, glm::angleAxis(m_pitch + 0.11f * m_rock * room, glm::vec3(1.0f, 0.0f, 0.0f)) *
                                                  glm::angleAxis(roll, glm::vec3(0.0f, 0.0f, 1.0f)));

    // The flinch, settling back on a spring
    SpringTo(m_flinch, m_flinchVelocity, decltype(m_flinch)(0.0f), 90.0f, 12.0f, dt);
    if (glm::length(m_flinch) > 0.6f)
    {
        m_flinch = glm::normalize(m_flinch) * 0.6f;
    }
    const float flinchAngle = glm::length(m_flinch);
    const glm::quat flinch = flinchAngle > 1e-5f ? glm::angleAxis(flinchAngle, m_flinch / flinchAngle) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

    // The spine: carried by the body, bent into a turn, the chest breathing
    const std::vector<int>& spine = skin.spine;
    std::array<glm::vec3, 4> joints{skin.bones[static_cast<size_t>(spine[0])].head, skin.bones[static_cast<size_t>(spine[1])].head,
                                    skin.bones[static_cast<size_t>(spine[2])].head, skin.bones[static_cast<size_t>(spine[2])].tail};
    const float middle = (joints[0].z + joints[3].z) * 0.5f;
    const std::array<float, 4> bendShare{-0.45f, -0.1f, 0.45f, 1.0f};
    for (size_t k = 0; k < joints.size(); ++k)
    {
        glm::vec3 p = joints[k];
        // Curled round to one side, asleep
        p = Apply(RotateAbout(glm::vec3(0.0f, p.y, middle), glm::angleAxis(-(m_bend + m_manner.slink * m_foreSide * pace * easy + (a.person ? 0.0f : 0.42f) * sleepSide * sleep) * bendShare[k], up)), p);
        if (a.person && k > 1)
        {
            // Its back rounded, its chest drawn in towards its knees
            p = Apply(RotateAbout(skin.bones[static_cast<size_t>(spine[1])].head, glm::angleAxis((k == 2 ? -0.35f : -0.55f) * sleep, glm::vec3(1.0f, 0.0f, 0.0f))), p);
        }
        joints[k] = Apply(body, p);
    }
    joints[3] = joints[2] + flinch * (joints[3] - joints[2]);
    const glm::vec3 bodyUp = glm::normalize(glm::vec3(body * glm::vec4(up, 0.0f)));
    for (size_t k = 0; k < 3; ++k)
    {
        m_bones[static_cast<size_t>(spine[k])] = BoneFrame(joints[k], joints[k + 1], bodyUp);
    }
    std::vector<glm::mat4> rigid(skin.bones.size(), glm::mat4(1.0f));
    for (size_t k = 0; k < 3; ++k)
    {
        const size_t b = static_cast<size_t>(spine[k]);
        rigid[b] = m_bones[b] * skin.bones[b].restInverse;
    }
    // Asleep, slow and deep
    const float breath = glm::mix(std::sin(m_breath) * (0.018f + 0.008f * pace + 0.025f * m_exertion),
                                  sleepBreath * 0.04f, sleep) *
                         (1.0f - still);
    {
        glm::mat4& chest = m_bones[static_cast<size_t>(skin.chest)];
        chest[0] *= 1.0f + breath;
        chest[2] *= 1.0f + breath;
    }

    // The neck and head
    const glm::mat4& chestRigid = rigid[static_cast<size_t>(skin.chest)];
    const SkinBone& neckLow = skin.bones[static_cast<size_t>(skin.neck[0])];
    const SkinBone& neckHigh = skin.bones[static_cast<size_t>(skin.neck[1])];
    const SkinBone& headBone = skin.bones[static_cast<size_t>(skin.head)];
    const SkinBone& jawBone = skin.bones[static_cast<size_t>(skin.jaw)];
    std::array<glm::vec3, 4> neck{Apply(chestRigid, neckLow.head), Apply(chestRigid, neckLow.tail),
                                  Apply(chestRigid, neckHigh.tail), Apply(chestRigid, headBone.tail)};
    glm::vec3 hinge = Apply(chestRigid, jawBone.head);
    glm::vec3 chin = Apply(chestRigid, jawBone.tail);
    glm::vec3 headUp = glm::normalize(glm::vec3(chestRigid * glm::vec4(up, 0.0f)));

    float about = std::sin(input.time * 0.37f * m_manner.glanceRate + static_cast<float>(a.seed % 17u));
    if (m_manner.snaps)
    {
        about = std::round(about * 2.0f) * 0.5f;
    }
    float yawTarget = m_manner.glance * (1.0f - 0.6f * pace) * about - m_manner.slink * m_foreSide * pace;
    float pitchTarget2 = 0.05f * std::sin(input.time * 0.23f) - uprightAngle * 0.9f + (m_manner.carriage + m_manner.nod * m_foreSide * pace) * easy;
    if (input.look)
    {
        const glm::vec3 local = Apply(rootInverse, input.lookAt) - neck[2];
        const float horizontal = glm::length(glm::vec2(local.x, local.z));
        if (horizontal > 0.15f || std::abs(local.y) > 0.15f)
        {
            yawTarget = std::atan2(local.x, -local.z);
            pitchTarget2 = std::atan2(local.y, std::max(horizontal, 0.05f)) - m_pitch - uprightAngle;
        }
    }
    if (input.action == RigAction::Tend && !m_rest.legs.empty())
    {
        // Round and down to the leg it is lame on, lapping
        const CreatureAnatomy::Leg& bad = m_rest.legs[static_cast<size_t>(m_lameLeg)];
        const glm::vec3 local = glm::vec3(bad.foot.x, a.hipHeight * 0.3f, bad.foot.z) - neck[2];
        const float flat = std::max(glm::length(glm::vec2(local.x, local.z)), 0.05f);
        const float lap = 0.07f * std::sin(t * 6.0f) * held;
        yawTarget = glm::mix(yawTarget, std::atan2(local.x, -local.z), held);
        pitchTarget2 = glm::mix(pitchTarget2, std::atan2(local.y, flat) - m_pitch - uprightAngle, held) + lap;
    }
    if (input.action == RigAction::Listen)
    {
        const float way = static_cast<float>(input.actionSide) * (phase < 0.5f ? 1.0f : -1.0f);
        yawTarget = glm::mix(yawTarget, 0.75f * way, held);
        pitchTarget2 = glm::mix(pitchTarget2, 0.3f, held);
        m_tilt += (0.4f * way * held - m_tilt) * Ease(6.0f, dt);
    }
    else if (input.action == RigAction::Cast)
    {
        yawTarget = glm::mix(yawTarget, 0.7f * std::sin(phase * glm::two_pi<float>() * 2.0f), held);
        pitchTarget2 = glm::mix(pitchTarget2, -0.7f + 0.05f * std::sin(t * 9.0f), held);
    }
    else if (input.action == RigAction::Rock)
    {
        yawTarget = glm::mix(yawTarget, 0.4f * std::sin(phase * glm::two_pi<float>() * 3.0f - 0.8f), held);
        pitchTarget2 = glm::mix(pitchTarget2, -0.45f, held);
    }
    pitchTarget2 += startHead;
    // Now and then, a twitch
    if (input.time >= m_twitchAt)
    {
        m_twitch = {(Unit(m_random) - 0.5f) * 0.35f, (Unit(m_random) - 0.5f) * 0.22f};
        m_twitchUntil = input.time + 0.3f + Unit(m_random) * 0.4f;
        m_twitchAt = input.time + 3.0f + Unit(m_random) * 7.0f;
    }
    if (input.time < m_twitchUntil)
    {
        // Asleep, a dreamer's twitch
        yawTarget += m_twitch.x * (1.0f - 0.7f * sleep);
        pitchTarget2 += m_twitch.y * (1.0f - 0.7f * sleep);
    }
    // Nose to the ground, working at a scent
    pitchTarget2 -= sniff * (0.38f + 0.04f * std::sin(t * 9.0f));
    yawTarget += sniff * 0.12f * std::sin(t * 2.3f);
    yawTarget += 0.05f * std::sin(t * 17.0f) * shudder;
    // Asleep, its head laid down and round along its flank, the way it curls
    yawTarget = glm::mix(yawTarget, a.person ? 0.0f : 1.05f * sleepSide, sleep);
    pitchTarget2 = glm::mix(pitchTarget2, a.person ? -0.45f : -0.55f, sleep);
    yawTarget = std::clamp(Wrap(yawTarget), -1.35f, 1.35f);
    pitchTarget2 = std::clamp(pitchTarget2, -0.8f - 0.65f * m_feed - uprightAngle, 0.85f);
    // Turned with weight
    const float headRate = input.time < m_twitchUntil || start > 0.0f ? 7.0f : 4.5f;
    const float swingAtMost = std::clamp(3.2f / std::sqrt(std::max(a.OverallLength() * 0.5f, 0.5f)), 1.1f, 3.6f) * dt;
    if (still > 0.0f)
    {
        // nothing: held
    }
    else
    {
        m_headYaw += std::clamp((yawTarget - m_headYaw) * Ease(headRate, dt), -swingAtMost, swingAtMost);
        m_headPitch += std::clamp((pitchTarget2 - m_headPitch) * Ease(headRate, dt), -swingAtMost * 0.8f, swingAtMost * 0.8f);
    }

    // Strikes with the head
    glm::vec3 thrust{0.0f};
    const glm::vec3 headAhead = glm::normalize(neck[3] - neck[2]);
    if (input.action == RigAction::Bite || input.action == RigAction::Lunge)
    {
        const float s = phase < 0.4f ? -0.5f * Smooth(phase / 0.4f) : -0.5f + 1.5f * Smooth((phase - 0.4f) / 0.25f) * (1.0f - Smooth((phase - 0.7f) / 0.3f));
        thrust = headAhead * (s * a.neckLength * 0.9f);
    }
    else if (input.action == RigAction::Roar)
    {
        m_headPitch = glm::mix(m_headPitch, 0.7f, swing);
    }
    else if (input.action == RigAction::Stagger)
    {
        m_headPitch = glm::mix(m_headPitch, -0.55f, swing);
        m_headYaw = glm::mix(m_headYaw, static_cast<float>(input.actionSide) * 0.6f, swing);
    }
    else if (input.action == RigAction::Shake)
    {
        m_headYaw = glm::mix(m_headYaw, std::sin(phase * glm::two_pi<float>() * 5.5f - 0.7f) * 0.45f, swing);
    }
    else if (input.action == RigAction::Scratch)
    {
        m_headPitch = glm::mix(m_headPitch, -0.45f, held);
        m_headYaw = glm::mix(m_headYaw, static_cast<float>(input.actionSide) * 0.35f, held);
    }
    else if (input.action == RigAction::Paw)
    {
        m_headPitch = glm::mix(m_headPitch, -0.4f, held);
    }
    else if (input.action == RigAction::Stretch)
    {
        m_headPitch = glm::mix(m_headPitch, 0.55f, held);
    }
    else if (input.action == RigAction::Feed)
    {
        // Head bent down into what it is eating and tearing at it
        const float tear = std::sin(phase * glm::two_pi<float>());
        const glm::vec3 across = glm::normalize(glm::cross(headAhead, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-4f, 0.0f, 0.0f));
        thrust = (-headAhead * (0.1f * a.headLength * std::max(tear, 0.0f)) +
                  across * (0.05f * a.headLength * std::sin(phase * glm::two_pi<float>() * 2.0f)) +
                  glm::vec3(0.0f, 0.08f * a.headLength * std::max(tear, 0.0f), 0.0f)) *
                 m_feedReach;
    }
    thrust += glm::vec3(0.0f, 0.12f, 0.2f) * input.windup * a.headLength;
    for (size_t k = 1; k < neck.size(); ++k)
    {
        neck[k] += thrust * (static_cast<float>(k) / 3.0f);
    }
    hinge += thrust;
    chin += thrust;

    // Turned in three parts
    struct Held
    {
        std::array<glm::vec3, 4> neck;
        glm::vec3 hinge;
        glm::vec3 chin;
        glm::vec3 up;
    };
    const auto posed = [&](Held at, float yaw, float pitch)
    {
        const std::array<float, 3> share{0.3f, 0.3f, 0.4f};
        for (size_t k = 0; k < 3; ++k)
        {
            const glm::quat turn = glm::angleAxis(-yaw * share[k], up) * glm::angleAxis(pitch * share[k] + duck * (k == 0 ? -0.8f : k == 2 ? 0.7f : 0.0f), glm::vec3(1.0f, 0.0f, 0.0f)) *
                                   (k == 2 ? glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), flinch, 0.7f) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
            const glm::mat4 about = RotateAbout(at.neck[k], turn);
            for (size_t j = k + 1; j < at.neck.size(); ++j)
            {
                at.neck[j] = Apply(about, at.neck[j]);
            }
            at.hinge = Apply(about, at.hinge);
            at.chin = Apply(about, at.chin);
            at.up = glm::normalize(turn * at.up);
        }
        return at;
    };
    const Held aimed{neck, hinge, chin, headUp};
    const auto& headProbe = input.headProbe ? input.headProbe : input.probe;
    const float past = 0.06f + a.headLength * 0.2f; // left between its nose and a wall
    // How much further it could go than its nose, and less than nothing when that is in something
    const auto clear = [&](const Held& at, float further)
    {
        const glm::vec3 base = Apply(m_root, at.neck[0]);
        const glm::vec3 nose = Apply(m_root, at.neck[3]);
        const glm::vec3 side = glm::mat3(m_root) * (glm::normalize(glm::cross(at.neck[3] - at.neck[2] + glm::vec3(0.0f, 0.0f, -1.0e-4f), at.up)) * a.headWidth * 0.45f);
        float least = further;
        for (const float s : {0.0f, 1.0f, -1.0f})
        {
            const glm::vec3 way = nose + side * s - base;
            const float length = glm::length(way);
            glm::vec3 met;
            if (length > 0.05f && headProbe(base, way / length, length + past + further, met))
            {
                least = std::min(least, glm::distance(base, met) - length - past);
            }
        }
        return least;
    };
    // Turned aside or lifted from what is in its way, at its full length
    const bool careful = headProbe && still <= 0.0f && m_feedReach < 0.05f && sleep < 0.05f;
    if (careful)
    {
        glm::vec2 wanted{0.0f};
        if (clear(posed(aimed, m_headYaw, m_headPitch), 0.05f) < 0.0f)
        {
            static constexpr std::array<glm::vec2, 14> kWays{{{0.0f, 0.4f}, {0.4f, 0.0f}, {-0.4f, 0.0f}, {0.0f, 0.75f}, {0.75f, 0.0f}, {-0.75f, 0.0f}, {0.75f, 0.35f}, {-0.75f, 0.35f},
                                                              {1.15f, 0.0f}, {-1.15f, 0.0f}, {1.6f, 0.0f}, {-1.6f, 0.0f}, {1.6f, 0.35f}, {-1.6f, 0.35f}}};
            float best = 1.0e9f;
            for (const glm::vec2& way : kWays)
            {
                const float yaw = m_headYaw + way.x;
                const float pitch = m_headPitch + way.y;
                if (std::abs(yaw) > 1.75f || pitch > 1.1f)
                {
                    continue;
                }
                const float in = std::max(-clear(posed(aimed, yaw, pitch), 0.0f), 0.0f);
                const float cost = std::abs(way.x) + 1.1f * way.y + 8.0f * in / std::max(a.neckLength + a.headLength, 0.1f) + (way.x * m_aside.x < -0.01f ? 0.5f : 0.0f);
                if (cost < best)
                {
                    best = cost;
                    wanted = way;
                }
            }
        }
        const glm::vec2 by = (wanted - m_aside) * Ease(7.0f, dt);
        m_aside += glm::clamp(by, glm::vec2(-4.0f * dt), glm::vec2(4.0f * dt));
    }
    else
    {
        m_aside *= 1.0f - Ease(5.0f, dt);
    }
    {
        const Held at = posed(aimed, std::clamp(m_headYaw + m_aside.x, -1.75f, 1.75f), m_headPitch + m_aside.y);
        neck = at.neck;
        hinge = at.hinge;
        chin = at.chin;
        headUp = at.up;
    }
    // Its mouth in what it is eating
    if (m_feedReach > 0.01f)
    {
        glm::vec3 mouthAt = Apply(rootInverse, m_feedAt) + glm::vec3(0.0f, 0.04f, 0.0f);
        const float first = glm::distance(neck[0], neck[2]);
        const float second = glm::distance(neck[2], neck[3]);
        const float toMiddle = glm::distance(neck[0], neck[1]);
        // Always somewhere in front of where the neck leaves the body and below it
        const float reachAll = first + second;
        mouthAt.z = std::min(mouthAt.z, neck[0].z - 0.35f * reachAll);
        mouthAt.x = std::clamp(mouthAt.x, neck[0].x - 0.3f * reachAll, neck[0].x + 0.3f * reachAll);
        mouthAt.y = std::min(mouthAt.y, neck[0].y);
        const TwoBoneIKResult bent =
            SolveTwoBoneIK(neck[0], mouthAt, glm::vec3(0.0f, 1.0f, 0.3f), std::max(first, 0.01f), std::max(second, 0.01f));
        const glm::vec3 oldHead = neck[3] - neck[2];
        const glm::vec3 bentMiddle = glm::mix(neck[2], bent.jointPosition, m_feedReach);
        const glm::vec3 bentFront = glm::mix(neck[3], bent.endPosition, m_feedReach);
        const glm::vec3 newHead = bentFront - bentMiddle;
        glm::quat headTurn(1.0f, 0.0f, 0.0f, 0.0f);
        if (glm::length(oldHead) > 1e-4f && glm::length(newHead) > 1e-4f)
        {
            const glm::vec3 side{1.0f, 0.0f, 0.0f};
            const auto frame = [&](const glm::vec3& along)
            {
                const glm::vec3 forward = glm::normalize(along);
                glm::vec3 up = glm::cross(side, forward);
                up = glm::length(up) > 1e-3f ? glm::normalize(up) : glm::vec3(0.0f, 1.0f, 0.0f);
                return glm::mat3(glm::cross(up, forward), up, forward);
            };
            headTurn = glm::normalize(glm::quat_cast(frame(newHead) * glm::transpose(frame(oldHead))));
        }
        hinge = bentMiddle + headTurn * (hinge - neck[2]);
        chin = bentMiddle + headTurn * (chin - neck[2]);
        headUp = glm::normalize(headTurn * headUp);
        const glm::vec3 along = bentMiddle - neck[0];
        neck[1] = neck[0] + (glm::length(along) > 1e-4f ? glm::normalize(along) * toMiddle : neck[1] - neck[0]);
        neck[2] = bentMiddle;
        neck[3] = bentFront;
    }
    // Still in something: its whole body leans away over its feet, and Creature steps it back (Shoved)
    if (careful)
    {
        const float gap = clear({neck, hinge, chin, headUp}, 0.4f);
        const glm::vec2 way{neck[3].x - neck[0].x, neck[3].z - neck[0].z};
        const float flat = glm::length(way);
        glm::vec2 wanted = m_shove;
        if (gap < 0.0f && flat > 1.0e-3f)
        {
            wanted += way / flat * gap;
        }
        else if (const float shoved = glm::length(m_shove); shoved > 1.0e-4f)
        {
            wanted *= std::max(shoved - std::max(gap - 0.02f, 0.0f), 0.0f) / shoved;
        }
        const float most = 0.32f * a.hipHeight + 0.1f * a.length;
        if (const float far = glm::length(wanted); far > most)
        {
            wanted *= most / far;
        }
        m_shove += (wanted - m_shove) * Ease(9.0f, dt);
        // The little that is left in the moment it takes
        const glm::vec3 along = neck[3] - neck[0];
        const float length = glm::length(along);
        m_shorter += (std::clamp(-gap, 0.0f, 0.12f * length) - m_shorter) * Ease(12.0f, dt);
        const glm::vec3 pullBack = along / std::max(length, 1.0e-3f) * -m_shorter;
        neck[1] += pullBack * 0.35f;
        neck[2] += pullBack * 0.75f;
        neck[3] += pullBack;
        hinge += pullBack;
        chin += pullBack;
    }
    else
    {
        m_shove *= 1.0f - Ease(4.0f, dt);
        m_shorter = 0.0f;
    }
    {
        const float spines = a.spines > 0 ? a.spineLength * 0.5f : 0.0f;
        const glm::vec3 over(0.0f, a.depth * 0.5f + spines, 0.0f);
        const glm::vec3 brow = glm::mix(neck[2], neck[3], 0.4f) + headUp * (a.headDepth * 0.55f + (a.horns > 0 ? a.hornLength * a.headLength * 0.5f : 0.0f));
        m_tops = {Apply(m_root, joints[0] + over), Apply(m_root, joints[3] + over), Apply(m_root, brow)};
        m_tops[2].y = std::max(m_tops[2].y, Apply(m_root, neck[3]).y + a.headDepth * 0.2f);
    }
    m_neckOut = glm::distance(neck[0], neck[3]);
    m_bones[static_cast<size_t>(skin.neck[0])] = BoneFrame(neck[0], neck[1], headUp);
    m_bones[static_cast<size_t>(skin.neck[1])] = BoneFrame(neck[1], neck[2], headUp);
    // Its head tipped over to one side, watching (Life, above)
    if (std::abs(m_tilt) > 1e-3f && glm::length(neck[3] - neck[2]) > 1e-4f)
    {
        const glm::quat tip = glm::angleAxis(m_tilt, glm::normalize(neck[3] - neck[2]));
        headUp = glm::normalize(tip * headUp);
        hinge = neck[2] + tip * (hinge - neck[2]);
        chin = neck[2] + tip * (chin - neck[2]);
    }
    m_bones[static_cast<size_t>(skin.head)] = BoneFrame(neck[2], neck[3], headUp);

    // The jaw: hanging as open as this one's hangs, breathing
    float gape = 1.5f + 9.0f * a.gape * a.gape + (a.headShape == HeadShape::Maw ? 10.0f : 0.0f) + 30.0f * input.windup +
                 std::sin(input.time * 1.9f + static_cast<float>(a.seed % 97u)) * 1.5f * (1.0f - still) +
                 // Panting, its mouth open and working with its breath
                 m_exertion * (10.0f + 5.0f * std::sin(m_breath)) + sniff * 3.0f * std::sin(t * 12.0f) +
                 // Working its jaw round words it was not made for
                 input.speak * (24.0f + 5.0f * std::sin(t * 31.0f));
    switch (input.action)
    {
    case RigAction::Bite:
        gape += phase < 0.55f ? 40.0f * Smooth(phase / 0.4f) : 40.0f * (1.0f - Smooth((phase - 0.55f) / 0.1f)) - 8.0f;
        break;
    case RigAction::Lunge:
    case RigAction::Roar:
        gape += 45.0f * swing;
        break;
    case RigAction::Rear:
        gape += 38.0f * held;
        break;
    case RigAction::Tend:
        gape += (7.0f + 6.0f * std::sin(t * 6.0f + 1.2f)) * held;
        break;
    case RigAction::Feed:
        // Wide, shut on it, and dragged back with a mouthful; and the head up, chewing it down
        gape += input.actionSide > 0 ? 34.0f * Smooth((phase - 0.62f) / 0.2f) * (1.0f - Smooth((phase - 0.88f) / 0.1f)) + 6.0f
                                     : 5.0f + 11.0f * std::abs(std::sin(t * 7.5f));
        break;
    case RigAction::Stretch:
        gape += 34.0f * Smooth((phase - 0.2f) / 0.25f) * (1.0f - Smooth((phase - 0.7f) / 0.2f));
        break;
    case RigAction::Stagger:
        gape += 26.0f * swing;
        break;
    case RigAction::Swipe:
    case RigAction::Grab:
        gape += 15.0f * swing;
        break;
    default:
        break;
    }
    const float jawLength = glm::distance(jawBone.head, jawBone.tail);
    gape *= std::clamp(0.3f / std::max(jawLength, 0.05f), 0.35f, 1.0f);
    // Round what it has in its mouth, and wider coming to it
    const float biteAt = std::max(jawLength * 0.7f, 0.02f);
    m_biteAt = biteAt;
    if (input.bite > 0.0f && (input.bitten || (input.action == RigAction::Take && input.actionSide > 0)))
    {
        const float round = glm::degrees(2.0f * std::asin(std::clamp(input.bite * 0.5f / biteAt, 0.0f, 0.5f)));
        gape = input.bitten ? round : glm::mix(gape, round + 14.0f, Smooth(phase / 0.3f));
    }
    gape = std::max(gape, glm::degrees(skin.leastGape));
    const glm::vec3 headSide = glm::normalize(glm::vec3(m_bones[static_cast<size_t>(skin.head)][0]));
    const float jawDrop = glm::radians(gape) - skin.restGape;
    const glm::vec3 shut = Apply(RotateAbout(hinge, glm::angleAxis(skin.restGape, headSide)), chin);
    chin = Apply(RotateAbout(hinge, glm::angleAxis(-jawDrop, headSide)), chin);
    {
        const glm::vec3 out = glm::normalize(glm::normalize(shut - hinge) + glm::normalize(chin - hinge));
        const glm::vec3 between = hinge + out * biteAt + headUp * (a.headDepth * 0.09f);
        m_bite = BoneFrame(between, between + out * 0.1f, headUp);
    }
    m_bones[static_cast<size_t>(skin.jaw)] = BoneFrame(hinge, chin, headUp);
    // The tail: points in the world swinging after the body on springs
    if (!skin.tail.empty())
    {
        const glm::mat4& pelvisRigid = rigid[static_cast<size_t>(skin.pelvis)];
        const float wag = (0.05f + 0.1f * pace + 0.15f * input.windup) * a.tailLength * (1.0f - still);
        // Creeping, the end of it flicking, as a cat's does stalking
        const float flick = 0.07f * a.tailLength * std::clamp((input.crouch - 0.4f) / 0.4f, 0.0f, 1.0f) * (1.0f - still);
        std::vector<glm::vec3> target(m_tailPoints.size());
        target[0] = Apply(m_root, Apply(pelvisRigid, skin.bones[static_cast<size_t>(skin.tail.front())].head));
        for (size_t k = 0; k < skin.tail.size(); ++k)
        {
            const float u = static_cast<float>(k + 1) / static_cast<float>(skin.tail.size());
            const glm::vec3 rest = Apply(pelvisRigid, skin.bones[static_cast<size_t>(skin.tail[k])].tail);
            const glm::vec3 side = glm::vec3(std::sin(input.time * 1.4f - u * 2.0f) * wag * u * u +
                                                 (u > 0.6f ? std::sin(input.time * 9.0f + u * 3.0f) * flick * u : 0.0f),
                                             0.0f, 0.0f);
            target[k + 1] = Apply(m_root, rest + side);
        }
        m_tailPoints[0] = target[0];
        for (size_t k = 1; k < m_tailPoints.size(); ++k)
        {
            const float stiffness = 60.0f - 30.0f * static_cast<float>(k) / static_cast<float>(m_tailPoints.size());
            m_tailVelocity[k] += input.velocity * (0.92f * 7.0f * dt);
            SpringTo(m_tailPoints[k], m_tailVelocity[k], target[k] + input.velocity * dt, stiffness, 7.0f, dt);
            const SkinBone& bone = skin.bones[static_cast<size_t>(skin.tail[k - 1])];
            const float length = glm::distance(bone.head, bone.tail);
            const glm::vec3 along = m_tailPoints[k] - m_tailPoints[k - 1];
            const float have = glm::length(along);
            m_tailPoints[k] = m_tailPoints[k - 1] + (have > 1e-5f ? along / have : glm::normalize(target[k] - target[k - 1])) * length;
            // Each joint bends only so far
            {
                glm::vec3 straight = glm::normalize(target[k] - target[k - 1]);
                if (k > 1)
                {
                    const glm::vec3 before = glm::normalize(m_tailPoints[k - 1] - m_tailPoints[k - 2]);
                    straight = Turned(glm::normalize(target[k - 1] - target[k - 2]), before) * straight;
                }
                const glm::vec3 now = glm::normalize(m_tailPoints[k] - m_tailPoints[k - 1]);
                const glm::vec3 kept = Within(straight, now, kTailBend);
                if (glm::dot(kept, now) < 0.9999f)
                {
                    m_tailPoints[k] = m_tailPoints[k - 1] + kept * length;
                    m_tailVelocity[k] *= std::exp(-20.0f * dt);
                }
            }
            // Dragged along whatever it is on
            const float above = glm::dot(m_tailPoints[k] - input.position, surfaceUp);
            if (above < bone.radius * 0.8f)
            {
                m_tailPoints[k] += surfaceUp * (bone.radius * 0.8f - above);
            }
            if (glm::distance(m_tailPoints[k], target[k]) > a.tailLength * 1.5f)
            {
                m_tailPoints[k] = target[k];
                m_tailVelocity[k] = glm::vec3(0.0f);
            }
        }
        for (size_t k = 0; k < skin.tail.size(); ++k)
        {
            m_bones[static_cast<size_t>(skin.tail[k])] =
                BoneFrame(Apply(rootInverse, m_tailPoints[k]), Apply(rootInverse, m_tailPoints[k + 1]), bodyUp);
        }
    }

    // How far out its legs stand, for the hands to hang outside them
    float thighs = 0.0f;
    for (size_t i = 0; i < skin.limbs.size(); ++i)
    {
        const LegPair& pair = *m_rest.legs[i].pair;
        if (!pair.arm && !pair.held && pair.along > 0.5f)
        {
            const SkinBone& upper = skin.bones[static_cast<size_t>(skin.limbs[i].upper)];
            thighs = std::max(thighs, std::abs(Apply(rigid[static_cast<size_t>(upper.parent)], upper.head).x) + pair.thickness * 1.6f + 0.06f);
        }
    }
    for (size_t i = 0; i < skin.limbs.size(); ++i)
    {
        const CreatureSkin::Limb& limb = skin.limbs[i];
        const SkinBone& upper = skin.bones[static_cast<size_t>(limb.upper)];
        const SkinBone& lower = skin.bones[static_cast<size_t>(limb.lower)];
        const SkinBone& end = skin.bones[static_cast<size_t>(limb.end)];
        const CreatureAnatomy::Leg& leg = m_rest.legs[i];
        const LegPair& pair = *leg.pair;
        const glm::vec3 hip = Apply(rigid[static_cast<size_t>(upper.parent)], upper.head);
        glm::vec3 foot = Apply(rootInverse, footWorld[i]);
        // How far this hand hangs from its arm, rather than standing on the ground
        float hanging = 0.0f;
        glm::vec3 toeForward{std::sin(footYaw[i] - input.yaw), 0.0f, -std::cos(footYaw[i] - input.yaw)};

        // An action takes a front limb off the floor
        const bool forelimb = pair.arm || (pair.along < 0.2f && a.plan != BodyPlan::Biped && !hasHands);
        glm::vec3 target = Apply(rootInverse, input.action == RigAction::Feed ? m_feedAt : input.actionTarget);
        // Struck and grabbed at from its own side and before it, never with an arm across its own chest or behind it
        if (input.action == RigAction::Swipe || input.action == RigAction::Lunge || input.action == RigAction::Grab)
        {
            const float side = leg.side > 0.0f ? 1.0f : -1.0f;
            const float span = pair.upper + pair.lower;
            target.x = side * std::max(side * target.x, -0.12f * span);
            target.z = std::min(target.z, hip.z - 0.3f * span);
        }
        float reach = 0.0f;
        glm::vec3 reachTo = foot;
        if (forelimb && input.action != RigAction::None && input.action != RigAction::Bite && input.action != RigAction::Roar)
        {
            const int side = leg.side > 0.0f ? 1 : -1;
            const glm::vec3 shoulder = hip;
            const float span = pair.upper + pair.lower;
            const auto clampReach = [&](const glm::vec3& want)
            {
                const glm::vec3 d = want - shoulder;
                const float length = glm::length(d);
                return length > span * 0.97f ? shoulder + d / length * span * 0.97f : want;
            };
            switch (input.action)
            {
            case RigAction::Swipe:
                if (side == input.actionSide)
                {
                    // Drawn up and back, raked across, and down again
                    const glm::vec3 raised = shoulder + glm::vec3(side * span * 0.35f, span * 0.45f, span * 0.1f);
                    const glm::vec3 through = target + glm::vec3(-side * span * 0.35f, -span * 0.1f, 0.0f);
                    if (phase < 0.4f)
                    {
                        reachTo = glm::mix(foot, raised, Smooth(phase / 0.4f));
                    }
                    else if (phase < 0.65f)
                    {
                        reachTo = glm::mix(raised, through, Smooth((phase - 0.4f) / 0.25f));
                    }
                    else
                    {
                        reachTo = glm::mix(through, foot, Smooth((phase - 0.65f) / 0.35f));
                    }
                    reach = 1.0f;
                }
                break;
            case RigAction::Lunge:
                reachTo = glm::mix(foot, target + glm::vec3(side * 0.18f, 0.2f, 0.0f), Smooth((phase - 0.25f) / 0.3f));
                reach = phase > 0.25f && phase < 0.9f ? 1.0f : 0.0f;
                break;
            case RigAction::Grab:
            case RigAction::Carry:
            {
                // Each hand on its own side of what it is holding
                const glm::vec3 hold = input.action == RigAction::Carry
                                           ? shoulder + glm::vec3(side * span * 0.16f, -span * 0.3f, -span * 0.6f)
                                           : target + glm::vec3(side * 0.18f, 0.05f, 0.0f);
                reachTo = glm::mix(foot, hold, input.action == RigAction::Carry ? 1.0f : Smooth(phase / 0.35f));
                reach = 1.0f;
                break;
            }
            case RigAction::Take:
                if (input.actionSide < 0 && side > 0 && pair.along < 0.05f)
                {
                    const float out = Smooth(phase / 0.4f) * (1.0f - Smooth((phase - 0.6f) / 0.4f));
                    reachTo = glm::mix(foot, target + glm::vec3(0.0f, pair.foot * 0.45f, pair.foot * 0.35f), out);
                    reach = out > 0.02f ? 1.0f : 0.0f;
                }
                break;
            case RigAction::Bash:
                reachTo = glm::mix(foot, shoulder + glm::vec3(side * 0.1f, -span * 0.2f, -span * 0.75f), swing);
                reach = swing > 0.1f ? 1.0f : 0.0f;
                break;
            case RigAction::Rear:
            {
                // Beating at the air by turns
                const float beat = std::sin(t * 8.5f + (side > 0 ? 0.0f : glm::pi<float>()));
                reachTo = glm::mix(foot, shoulder + glm::vec3(side * span * 0.14f, span * (-0.28f + 0.22f * beat), -span * (0.55f + 0.12f * beat)), held);
                reach = held > 0.02f ? 1.0f : 0.0f;
                break;
            }
            case RigAction::Scratch:
                if (side == input.actionSide)
                {
                    const float rub = std::sin(phase * glm::two_pi<float>() * 7.0f);
                    const glm::vec3 cheek = glm::mix(neck[2], neck[3], 0.45f + 0.2f * rub) + glm::vec3(side * a.headLength * 0.22f, -0.05f * a.headLength * rub, 0.0f);
                    reachTo = glm::mix(foot, cheek, held);
                    reach = held > 0.02f ? 1.0f : 0.0f;
                }
                break;
            case RigAction::Paw:
                if (side == input.actionSide)
                {
                    // Lifted, put out ahead, and dragged back, three times
                    const float u = glm::fract(phase * 3.0f);
                    const float out = u < 0.4f ? Smooth(u / 0.4f) : 1.0f - Smooth((u - 0.45f) / 0.55f);
                    const float lifted = u < 0.4f ? std::sin(glm::pi<float>() * u / 0.4f) : 0.0f;
                    reachTo = foot + glm::vec3(0.0f, span * 0.16f * lifted, -span * (0.34f * out - 0.12f)) * Smooth(std::min(phase, 1.0f - phase) * 8.0f);
                    reach = 1.0f;
                }
                break;
            case RigAction::Stretch:
                reachTo = foot + glm::vec3(0.0f, 0.0f, -span * 0.38f * held);
                reach = held > 0.02f ? 1.0f : 0.0f;
                break;
            case RigAction::Feed:
            {
                const glm::vec3 below{shoulder.x, target.y, shoulder.z};
                const float height = std::max(shoulder.y - target.y, 0.0f);
                const float comfortable = span * 0.66f;
                const float ahead = std::sqrt(std::max(comfortable * comfortable - height * height, 0.04f));
                reachTo = glm::vec3(static_cast<float>(side) * (std::max(std::abs(shoulder.x), 0.2f) + 0.2f), target.y + 0.02f,
                                    shoulder.z - ahead);
                reach = 1.0f;
                break;
            }
            default:
                break;
            }
            // Feeding moves slowly
            if (input.action == RigAction::Feed && reach > 0.0f)
            {
                Foot& state = m_feet[i];
                const glm::vec3 wanted = Apply(m_root, clampReach(reachTo));
                if (state.gentle < 0.01f)
                {
                    state.gentleAt = Apply(m_root, foot);
                }
                state.gentleAt += (wanted - state.gentleAt) * Ease(4.0f, dt);
                state.gentle += (1.0f - state.gentle) * Ease(3.0f, dt);
                reachTo = glm::mix(foot, Apply(rootInverse, state.gentleAt), state.gentle);
            }
            else
            {
                m_feet[i].gentle = 0.0f;
            }
            if (reach > 0.0f)
            {
                reachTo = clampReach(reachTo);
                foot = reachTo;
                const glm::vec3 toward = target - reachTo;
                if (glm::length(glm::vec2(toward.x, toward.z)) > 0.05f)
                {
                    toeForward = glm::normalize(glm::vec3(toward.x, 0.0f, toward.z));
                }
                if (input.action == RigAction::Take)
                {
                    toeForward = glm::normalize(glm::vec3(0.0f, -0.8f, -0.6f));
                }
                m_feet[i].reaching = true;
            }
        }
        // Done feeding
        if (forelimb && input.action == RigAction::None && m_feet[i].gentle > 0.0f && input.airborne <= 0.0f)
        {
            Foot& state = m_feet[i];
            state.gentle -= state.gentle * Ease(3.0f, dt);
            if (state.gentle < 0.03f)
            {
                state.gentle = 0.0f;
            }
            else
            {
                foot = glm::mix(foot, Apply(rootInverse, state.gentleAt), state.gentle);
                reach = 1.0f;
                state.reaching = true;
            }
        }
        // Folded before it, working a little as it breathes and swinging with its stride
        if (pair.held && reach <= 0.0f && input.airborne <= 0.0f)
        {
            const float span = pair.upper + pair.lower;
            const float beat = std::sin(input.time * 1.7f + leg.side * 0.9f - pair.along * 6.0f) * 0.02f + std::sin(m_stride * glm::pi<float>() / stepLength + (leg.side > 0.0f ? 0.0f : glm::pi<float>())) * 0.05f * pace;
            const float fidget = std::max(std::sin(input.time * 0.61f + leg.side * 1.3f - pair.along * 4.0f) - 0.82f, 0.0f) * 0.55f * (1.0f - still);
            foot = hip + CreatureAnatomy::HeldAt(pair, leg.side) + glm::vec3(0.0f, span * (beat + fidget * 0.5f), -span * (beat * 0.6f + fidget));
            if (a.person && pair.along < 0.05f)
            {
                // Hanging at its sides, swung by its stride, and drawn up the lower it goes
                const float sway = std::sin(m_stride * glm::pi<float>() / stepLength + (leg.side > 0.0f ? 0.0f : glm::pi<float>())) * 0.16f * span * pace;
                glm::vec3 hang = hip + glm::vec3(leg.side * 0.07f * span, -span * 0.93f, -0.05f * span + sway - 0.22f * span * fidget);
                hang.x = leg.side * std::max(leg.side * hang.x, thighs + 0.1f * span);
                hang.y = std::max(hang.y, pair.foot + 0.05f);
                hanging = Smooth(std::clamp((m_upright - 0.45f) / 0.4f, 0.0f, 1.0f));
                foot = glm::mix(foot, hang, hanging);
                // Bent right down, its free hand on its thigh
                const glm::vec3 thigh{leg.side * (thighs + 0.05f * span), std::max(a.hipHeight * 0.45f, 0.25f), hip.z + 0.5f * span};
                foot = glm::mix(foot, thigh, m_feed * (1.0f - hanging));
            }
            reach = 1.0f;
        }
        // Up on its back legs and its hands not busy
        if (forelimb && !pair.held && m_upright > 0.0f && reach <= 0.0f && input.airborne <= 0.0f)
        {
            const float side = leg.side;
            const float span = pair.upper + pair.lower;
            const float sway = std::sin(m_stride * glm::pi<float>() / stepLength + (side > 0.0f ? 0.0f : glm::pi<float>())) * 0.14f * span * pace;
            glm::vec3 hang = hip + glm::vec3(side * 0.06f * span, -span * 0.9f, -0.1f * span + sway);
            hang.x = side * std::max(side * hang.x, thighs + 0.06f * span);
            // Arms longer than it is tall to its shoulders
            const float lowest = pair.thickness + 0.08f;
            if (hang.y < lowest)
            {
                hang.z -= std::min(lowest - hang.y, span * 0.3f) * 0.6f;
                hang.y = lowest;
            }
            const float how = std::clamp(m_upright / 0.35f, 0.0f, 1.0f);
            hanging = Smooth(how);
            foot = glm::mix(foot, hang, hanging);
            if (m_feet[i].reaching)
            {
                m_feet[i].planted = Apply(m_root, foot);
                reach = 1.0f;
            }
        }
        if (input.airborne > 0.0f)
        {
            // Tucked up under the body in the air
            const float tuck = std::sin(glm::pi<float>() * std::clamp(input.airborne, 0.0f, 1.0f));
            foot = hip + glm::vec3(0.0f, -(pair.upper + pair.lower) * (0.85f - 0.35f * tuck), pair.arm ? -0.15f * tuck : 0.1f * tuck);
            foot.y -= pair.thickness;
            m_feet[i].reaching = true;
            m_feet[i].planted = Apply(m_root, foot);
        }
        else if (reach > 0.0f)
        {
            m_feet[i].planted = Apply(m_root, glm::vec3(foot.x, foot.y - pair.thickness, foot.z));
        }

        // Asleep: one built as a person with its knees and hands drawn up before it, one on two legs sat down on them
        const bool folded = sleep > 0.001f && (a.person || (a.plan == BodyPlan::Biped && !pair.held && !pair.arm));
        glm::vec3 foldedPole{0.0f};
        if (folded && a.person)
        {
            const glm::vec3 belly = glm::normalize(glm::vec3(body * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
            const glm::vec3 legsWay = glm::normalize(glm::vec3(body * glm::vec4(0.0f, -1.0f, 0.0f, 0.0f)));
            const bool hand = pair.along < 0.5f;
            glm::vec3 drawn = hand ? hip + belly * (0.62f * pair.upper) - legsWay * std::max(0.1f * pair.upper, 0.75f * (pair.lower - pair.upper))
                                   : hip + belly * (0.8f * pair.upper - 0.55f * pair.lower) + legsWay * (0.55f * pair.upper + 0.8f * pair.lower);
            // The upper of the two laid down in front of the lower
            drawn += belly * (leg.side * sleepSide < 0.0f ? 0.0f : 0.3f * pair.upper);
            drawn.y = pair.thickness;
            foot = glm::mix(foot, drawn, sleep);
            hanging *= 1.0f - sleep;
            foldedPole = hand ? legsWay + belly * 0.4f : belly;
            toeForward = glm::normalize(glm::mix(toeForward, hand ? belly * 0.4f - legsWay : belly * 0.6f + legsWay * 0.5f, sleep) + glm::vec3(1.0e-4f));
        }
        else if (folded)
        {
            foot = glm::mix(foot, glm::vec3(leg.side * std::max(std::abs(hip.x) + pair.thickness, a.width * 0.55f + pair.foot * 0.35f), std::min(foot.y, hip.y), hip.z - 0.15f * pair.lower), sleep);
            foldedPole = glm::vec3(leg.side * 0.3f, -0.15f, 1.0f);
        }

        glm::vec3 ankleTarget = reach > 0.0f || input.airborne > 0.0f || (folded && a.person) ? foot : foot + glm::vec3(0.0f, pair.thickness, 0.0f);
        // Nothing through a wall
        if (input.probe && !folded)
        {
            const glm::vec3 from = Apply(m_root, hip);
            const glm::vec3 to = Apply(m_root, ankleTarget);
            const glm::vec3 along = to - from;
            const float length = glm::length(along);
            glm::vec3 met;
            if (length > 0.1f && input.probe(from, along / length, length, met) && glm::distance(met, to) > 0.06f)
            {
                ankleTarget = Apply(rootInverse, met - along / length * (pair.thickness + 0.03f));
            }
        }
        Foot& drawing = m_feet[i];
        // Never from one place to another at once: what it was off by is carried over and let go
        {
            const float span = pair.upper + pair.lower;
            if (!drawing.drawn || glm::distance(ankleTarget, drawing.meant) > span * 4.0f)
            {
                drawing.off = glm::vec3(0.0f);
            }
            else if (glm::distance(ankleTarget, drawing.meant) > span * (0.03f + 22.0f * dt))
            {
                drawing.off += drawing.meant - ankleTarget;
            }
            drawing.meant = ankleTarget;
            drawing.off *= std::exp(-10.0f * dt);
            ankleTarget += drawing.off;
        }
        glm::vec3 pole = forelimb && m_feed > 0.05f
                             ? glm::normalize(glm::mix(LimbPole(a, leg), glm::vec3(leg.side, -0.35f, 0.35f), std::min(m_feed * 1.5f, 1.0f)))
                             : LimbPole(a, leg);
        // Striking, grabbing, carrying, bashing
        if (forelimb && reach > 0.0f && input.action != RigAction::Feed)
        {
            pole = glm::normalize(glm::vec3(leg.side * glm::mix(0.7f, 0.3f, hanging), -0.25f, 0.7f));
        }
        if (folded)
        {
            pole = glm::normalize(glm::mix(pole, glm::normalize(foldedPole), sleep) + glm::vec3(0.0f, 1.0e-4f, 0.0f));
        }
        Foot& twistState = m_feet[i];
        const glm::vec3 limbAxis = glm::length(ankleTarget - hip) > 1e-4f ? glm::normalize(ankleTarget - hip) : glm::vec3(0.0f, -1.0f, 0.0f);
        // Its joint swung round to where it is wanted, about the limb
        {
            const glm::vec3 wanted = pole - limbAxis * glm::dot(pole, limbAxis);
            const glm::vec3 was = drawing.pole - limbAxis * glm::dot(drawing.pole, limbAxis);
            const bool kept = drawing.drawn && glm::length(was) > 0.05f;
            const glm::vec3 to = glm::length(wanted) > 0.15f || !kept ? glm::normalize(wanted + glm::vec3(1e-5f, 0.0f, 0.0f)) : glm::normalize(was);
            pole = kept ? Turned(glm::normalize(was), to, 9.0f * dt, limbAxis) : to;
            drawing.pole = pole;
        }
        const auto swungPole = [&](float angle) { return glm::angleAxis(angle, limbAxis) * pole; };
        if (input.probe && !folded)
        {
            const auto intoWall = [&](float angle)
            {
                const TwoBoneIKResult solved = SolveTwoBoneIK(hip, ankleTarget, swungPole(angle), pair.upper, pair.lower);
                glm::vec3 met;
                const glm::vec3 from = Apply(m_root, hip);
                const glm::vec3 joint = Apply(m_root, solved.jointPosition);
                const glm::vec3 d = joint - from;
                const float l = glm::length(d);
                return l > 0.05f && input.probe(from, d / l, l, met);
            };
            if (intoWall(twistState.twistWanted))
            {
                // The nearest clear angle to where it is now, either way round
                float best = twistState.twistWanted;
                bool found = false;
                for (const float step : {0.6f, 1.2f, 1.8f, 2.6f})
                {
                    for (const float sign : {1.0f, -1.0f})
                    {
                        const float angle = twistState.twistWanted + sign * step;
                        if (!found && !intoWall(angle))
                        {
                            best = angle;
                            found = true;
                        }
                    }
                }
                twistState.twistWanted = found ? best : twistState.twistWanted;
            }
            else if (std::abs(twistState.twistWanted) > 1e-3f && !intoWall(0.0f))
            {
                twistState.twistWanted = 0.0f; // the wall has gone
            }
        }
        else
        {
            twistState.twistWanted = 0.0f;
        }
        twistState.twist += std::clamp(twistState.twistWanted - twistState.twist, -5.0f * dt, 5.0f * dt);
        TwoBoneIKResult ik = SolveTwoBoneIK(hip, ankleTarget, swungPole(twistState.twist), pair.upper, pair.lower);
        const glm::vec3 knee = ik.jointPosition;
        const glm::vec3 ankle = ik.endPosition;
        // Square to the way its joint goes, which holds as it straightens
        glm::vec3 bend = glm::cross(swungPole(twistState.twist), limbAxis);
        bend = glm::length(bend) > 1e-3f ? glm::normalize(bend) : limb.bend;
        glm::vec3 across = bend;
        if (hanging > 0.0f)
        {
            // Loose at the wrist, the palm in towards the thigh
            const glm::vec3 down = glm::normalize(glm::normalize(ankle - knee) + glm::vec3(0.0f, 0.0f, -0.22f));
            toeForward = glm::normalize(glm::mix(toeForward, down, hanging) + glm::vec3(0.0f, 0.0f, -1e-3f));
            const glm::vec3 inward = glm::angleAxis(-leg.side * 0.95f, glm::vec3(0.0f, 1.0f, 0.0f)) * limb.bend;
            across = glm::normalize(glm::mix(bend, inward, hanging) + glm::vec3(1e-4f));
        }
        const glm::vec3 fore = glm::length(ankle - knee) > 1e-4f ? glm::normalize(ankle - knee) : limbAxis;
        if (reach > 0.0f && !folded)
        {
            // Bent at the wrist no further than one bends
            toeForward = Turned(fore, glm::normalize(toeForward), input.action == RigAction::Feed || drawing.gentle > 0.0f ? 1.55f : 1.0f, bend);
        }
        toeForward = drawing.drawn ? Turned(drawing.toe, glm::normalize(toeForward), 13.0f * dt, bend) : glm::normalize(toeForward);
        {
            const glm::vec3 wanted = across - toeForward * glm::dot(across, toeForward);
            const glm::vec3 was = drawing.across - toeForward * glm::dot(drawing.across, toeForward);
            const bool kept = drawing.drawn && glm::length(was) > 0.05f;
            const glm::vec3 to = glm::length(wanted) > 0.1f || !kept ? glm::normalize(wanted + glm::vec3(1e-5f, 0.0f, 0.0f)) : glm::normalize(was);
            across = kept ? Turned(glm::normalize(was), to, 11.0f * dt, toeForward) : to;
        }
        drawing.toe = toeForward;
        drawing.across = across;
        drawing.drawn = true;
        const glm::vec3 toe = ankle + glm::vec3(0.0f, reach > 0.0f ? 0.0f : -pair.thickness * 0.5f, 0.0f) + toeForward * pair.foot;
        m_bones[static_cast<size_t>(limb.upper)] = BoneFrame(hip, knee, bend);
        m_bones[static_cast<size_t>(limb.lower)] = BoneFrame(knee, ankle, bend);
        m_bones[static_cast<size_t>(limb.end)] = BoneFrame(ankle, toe, across);
        if (a.person && pair.along < 0.05f && leg.side > 0.0f)
        {
            m_hand = m_bones[static_cast<size_t>(limb.end)];
            m_hand[3] = glm::vec4(ankle + glm::vec3(m_hand[1]) * (pair.foot * 0.5f) + glm::vec3(m_hand[0]) * (pair.thickness * 0.35f), 1.0f);
        }
        (void)lower;
        (void)end;
    }

    for (size_t b = 0; b < skin.bones.size(); ++b)
    {
        m_skinning[b] = m_bones[b] * skin.bones[b].restInverse;
    }
    // Its weight let down onto whatever of it is lowest
    if (sleep > 0.0f && !m_trunk.empty())
    {
        float frontLow = 1.0e6f;
        float rearLow = 1.0e6f;
        for (const uint32_t v : m_trunk)
        {
            float height = 0.0f;
            for (size_t k = 0; k < 4; ++k)
            {
                height += skin.weights[v].weight[k] * Apply(m_skinning[skin.weights[v].bone[k]], skin.mesh.vertices[v].position).y;
            }
            float& end = skin.mesh.vertices[v].position.z < middle ? frontLow : rearLow;
            end = std::min(end, height);
        }
        const float lowest = std::min(frontLow, rearLow);
        if (m_sleep < 0.01f)
        {
            m_bellyUp = lowest;
            m_restDown = 0.0f;
            m_restTip = 0.0f;
        }
        else
        {
            const float wanted = glm::mix(m_bellyUp, -0.015f * a.hipHeight, sleep);
            m_restDown += (lowest - wanted) * Ease(14.0f, dt);
            const float tip = m_restTip + std::clamp((rearLow - frontLow) / a.length, -0.5f, 0.5f);
            m_restTip += (std::clamp(tip, -0.4f, 0.4f) * sleep - m_restTip) * Ease(5.0f, dt);
        }
    }
}

} // namespace pred
