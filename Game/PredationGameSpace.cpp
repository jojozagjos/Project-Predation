// Space out of the windows, in a campaign

#include "Game/PredationGame.h"

#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/Renderer.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr float kEarthRadiusAu = 4.26e-5f;
// How far its nose is pitched down from the way it goes round
constexpr float kOrbitPitch = 1.2f; // At 2.3 radii out
// Under way, how it turns to a new heading
constexpr float kSunriseAngle = 0.12f; // how far past a world's edge the sun is before all its light is on the ship
constexpr float kSunriseSeconds = 2.5f;
constexpr float kTurnRate = 0.18f;
// Coming down out of orbit in the shuttle
constexpr float kDiveGather = 4.0f;
constexpr float kDiveSink = 0.08f;
constexpr float kDiveUnderHorizon = 0.14f;
constexpr float kTurnEase = 0.08f;
// Leaving orbit, how long its nose takes to come up
constexpr float kNoseUp = 7.0f;
// How far it leans into a turn for how fast it turns, a slow turn not at all, and how quickly it rolls into it
constexpr float kBank = 0.6f;
constexpr float kBankFrom = 0.06f;
constexpr float kBankMost = 0.08f;
constexpr float kBankEase = 0.7f;
// Coming into orbit, how long it takes to settle from the way it came in to the orbit's facing
constexpr double kSettleSeconds = 7.0;
// Smaller than this across, a body is a point of light in the sky
constexpr float kBodyAngle = 0.0035f;
// How far off the nearest body is drawn, in the bodies' view
constexpr float kNearestDrawn = 1000.0f;

float RadiusAu(const Body& body)
{
    return std::max(body.radius, 0.02f) * kEarthRadiusAu;
}

// An attitude facing `forward`, its top towards `upHint`
glm::quat Facing(const glm::vec3& forward, const glm::vec3& upHint)
{
    const glm::vec3 f = glm::length(forward) > 1.0e-9f ? glm::normalize(forward) : glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 r = glm::cross(f, upHint);
    if (glm::length(r) < 1.0e-4f)
    {
        r = glm::cross(f, glm::vec3(1.0f, 0.0f, 0.0f));
    }
    r = glm::normalize(r);
    const glm::vec3 u = glm::cross(r, f);
    return glm::quat_cast(glm::mat3(r, u, -f));
}

// The way between two directions, along the great circle from one to the other
glm::vec3 Between(const glm::vec3& a, const glm::vec3& b, float s)
{
    const float cosine = std::clamp(glm::dot(a, b), -1.0f, 1.0f);
    const float angle = std::acos(cosine);
    if (angle < 1.0e-4f)
    {
        return b;
    }
    glm::vec3 axis = glm::cross(a, b);
    axis = glm::length(axis) > 1.0e-6f ? glm::normalize(axis) : glm::normalize(glm::cross(a, std::abs(a.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f)));
    return glm::angleAxis(angle * s, axis) * a;
}

// From one attitude to another as a ship turns
glm::quat Turning(const glm::quat& from, const glm::quat& to, float s)
{
    const glm::vec3 forward = Between(from * glm::vec3(0.0f, 0.0f, -1.0f), to * glm::vec3(0.0f, 0.0f, -1.0f), s);
    const glm::vec3 up = Between(from * glm::vec3(0.0f, 1.0f, 0.0f), to * glm::vec3(0.0f, 1.0f, 0.0f), s);
    return Facing(forward, up);
}

} // namespace

void PredationGame::PreviewCompanion(Environment& environment, const glm::vec3& first, const glm::vec3& starLight) const
{
    const bool close = m_debugCompanion == 1;
    const glm::vec3 colour{1.0f, 0.62f, 0.42f};
    const glm::vec3 side = glm::normalize(glm::cross(first, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1.0e-4f, 0.0f, 0.0f));
    environment.secondSun = glm::vec4(glm::normalize(first + side * (close ? 0.09f : 1.4f) + glm::vec3(0.0f, close ? 0.02f : 0.3f, 0.0f)), close ? 0.0035f : 0.0008f);
    environment.secondSunColor = glm::vec4(colour, close ? 0.35f : 0.03f);
    environment.secondSunShare = close ? colour * 0.5f / starLight : glm::vec3(0.0f);
}

void PredationGame::SetSpaceSky(Environment& environment)
{
    const StarSystem* system = CurrentSystem();
    m_spaceBodies.clear();
    if (system == nullptr)
    {
        return;
    }
    for (glm::vec4& body : environment.skyBodies)
    {
        body = glm::vec4(0.0f);
    }
    environment.planetRadius = 0.0f;
    m_diveShown = false;
    const float dt = std::clamp(m_lastFrameSeconds, 0.0f, 0.1f);
    const glm::vec3 bow = glm::normalize(ShipSpec::kTravelHeading);
    const glm::vec3 starboard = glm::normalize(glm::cross(bow, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 overhead = glm::cross(starboard, bow);
    if (system->id.Packed() != m_spaceSystem)
    {
        m_spaceSystem = system->id.Packed();
        m_spaceAttitudeSet = false;
        m_spaceOrbitBody = -1;
        m_spaceArrived = m_spaceCrossing;
    }

    // Between the stars
    const Body* leaving = m_campaign.travel.interstellar && Travel::LeavingDone(m_campaign) < 1.0f ? system->Find(m_campaign.travel.from) : nullptr;
    m_spaceCrossing = m_campaign.travel.interstellar && leaving == nullptr;
    if (m_campaign.travel.interstellar && leaving == nullptr)
    {
        m_spaceAttitudeSet = false;
        const SystemGlance& ahead = m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem));
        const glm::vec3 behindColour = system->starColor;
        const float done = Travel::CrossingDone(m_campaign);
        const bool nearerAhead = done >= 0.5f;
        const float near = nearerAhead ? (done - 0.5f) * 2.0f : 1.0f - done * 2.0f;
        const glm::vec3 astern = -bow;
        const glm::vec3 lit = nearerAhead ? bow : astern;
        environment.sunDirection = -glm::normalize(lit + overhead * 0.04f);
        environment.sunColor = glm::mix(nearerAhead ? ahead.starColor : behindColour, glm::vec3(1.0f), 0.15f);
        environment.sunIntensity = glm::mix(0.25f, 1.1f, near * near);
        // The other star, as a point
        const glm::vec3 other = nearerAhead ? astern : bow;
        const glm::vec3 otherColour = nearerAhead ? behindColour : ahead.starColor;
        environment.skyBodies[0] = glm::vec4(glm::normalize(other) * 2.0f, 1.0e-6f);
        environment.skyBodies[1] = glm::vec4(glm::mix(otherColour, glm::vec3(1.0f), 0.4f) * 3.0f, 0.0f);
        // The stars as they lay setting out
        environment.starTurn = m_spaceStarTurn;
        return;
    }

    const double clock = m_campaign.clock;
    const CampaignState::Travel& travel = m_campaign.travel;
    int reference = -1;
    glm::vec3 offset{0.0f};
    glm::vec3 wantForward{0.0f};
    // Under way its top is to the system's north
    glm::vec3 wantUp{0.0f, 1.0f, 0.0f};
    bool held = false;
    // The way it is going and its top, for how it banks
    glm::vec3 course{0.0f};
    glm::vec3 courseUp{0.0f, 1.0f, 0.0f};
    const Body* at = travel.underway ? nullptr : system->Find(m_campaign.body);
    if (leaving != nullptr)
    {
        // Leaving across the stars (Travel::LeavingOffset)
        glm::vec3 out;
        glm::vec3 along;
        Travel::OrbitFrame(m_campaign, *system, leaving->index, travel.departed, out, along);
        reference = leaving->index;
        offset = out * Travel::OrbitRadius(*leaving) + Travel::LeavingOffset(m_campaign);
        glm::vec3 way = travel.toGalaxy - travel.fromGalaxy;
        way.y = 0.0f;
        wantForward = glm::length(way) > 1.0e-6f ? way : along;
    }
    else if (at != nullptr)
    {
        glm::vec3 out;
        glm::vec3 along;
        Travel::OrbitFrame(m_campaign, *system, at->index, clock, out, along);
        reference = at->index;
        offset = out * Travel::OrbitRadius(*at);
        wantForward = along * std::cos(kOrbitPitch) - out * std::sin(kOrbitPitch);
        wantUp = out * std::cos(kOrbitPitch) + along * std::sin(kOrbitPitch);
        if (at->kind == BodyKind::Station)
        {
            // Lying still beside it, the sun off her starboard bow and over it
            const glm::vec3 sunward = glm::normalize(glm::vec3(-system->PositionD(at->index, clock)));
            const glm::vec3 seen = glm::normalize(glm::vec3(0.87f, 0.09f, -0.49f));
            const glm::quat first = glm::normalize(glm::quat(seen, sunward));
            const glm::vec3 top = first * glm::vec3(0.0f, 1.0f, 0.0f);
            const auto across = [&](const glm::vec3& v) { return glm::normalize(v - sunward * glm::dot(v, sunward) + glm::vec3(1.0e-6f, 0.0f, 0.0f)); };
            const glm::vec3 a = across(top);
            const glm::vec3 b = across(glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::quat lies = glm::angleAxis(std::atan2(glm::dot(glm::cross(a, b), sunward), glm::dot(a, b)), sunward) * first;
            wantForward = lies * glm::vec3(0.0f, 0.0f, -1.0f);
            wantUp = lies * glm::vec3(0.0f, 1.0f, 0.0f);
            along = wantForward;
            out = wantUp;
        }
        course = along;
        courseUp = out;
        held = true;
        // Just come into orbit
        if (m_spaceOrbitBody != at->index || m_spaceOrbitSince != travel.orbitSince)
        {
            m_spaceOrbitBody = at->index;
            m_spaceOrbitSince = travel.orbitSince;
            // Not while a cinematic films it (a developer's)
            m_spaceSettleFrom = m_spaceAttitudeSet && clock - travel.orbitSince < kSettleSeconds && !CinematicFilmed() ? m_spaceAttitude
                                                                                                                      : Facing(wantForward, wantUp);
            m_spaceArriveReach = m_spaceApproachTo == at->index && clock - travel.orbitSince < kSettleSeconds ? m_spaceApproachReach : 0.0f;
        }
        // Down from how far out it came in to the orbit's height
        if (m_spaceArriveReach > 0.0f && clock - travel.orbitSince < kSettleSeconds && clock >= travel.orbitSince && !CinematicFilmed())
        {
            const float s = static_cast<float>((clock - travel.orbitSince) / kSettleSeconds);
            offset = out * glm::mix(m_spaceArriveReach, Travel::OrbitRadius(*at), s * s * (3.0f - 2.0f * s));
        }
    }
    else if (const Body* from = travel.underway ? system->Find(travel.from) : nullptr; from != nullptr && Travel::AlignDone(m_campaign, *system) < 1.0f)
    {
        // Setting out: its nose comes up off the world onto the way it is going
        glm::vec3 out;
        glm::vec3 along;
        Travel::OrbitFrame(m_campaign, *system, from->index, travel.setOut, out, along);
        reference = from->index;
        offset = Travel::AlignOffset(m_campaign, *system, clock, &course);
        const float since = static_cast<float>(clock - travel.setOut);
        const float whole = Travel::AlignSeconds(m_campaign, *system);
        const float up = glm::smoothstep(0.0f, std::min(kNoseUp, whole * 0.8f), since);
        const float level = glm::smoothstep(0.0f, std::min(kNoseUp * 1.6f, whole), since);
        const glm::quat start = Facing(along * std::cos(kOrbitPitch) - out * std::sin(kOrbitPitch), out * std::cos(kOrbitPitch) + along * std::sin(kOrbitPitch));
        courseUp = glm::vec3(0.0f, 1.0f, 0.0f) + glm::normalize(offset) * (0.4f * (1.0f - level));
        wantForward = Between(start * glm::vec3(0.0f, 0.0f, -1.0f), course, up);
        wantUp = glm::normalize(Between(start * glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(courseUp), level));
        held = true;
    }
    else if (travel.underway)
    {
        // Under way: nose on where it is going, or, coming to a stop
        float nearest = 1.0e9f;
        for (const int body : {travel.from, travel.target})
        {
            if (system->Find(body) == nullptr)
            {
                continue;
            }
            const float distance = static_cast<float>(glm::length(system->PositionD(body, clock) - travel.position));
            if (distance < nearest)
            {
                nearest = distance;
                reference = body;
            }
        }
        if (reference >= 0)
        {
            offset = glm::vec3(travel.position - system->PositionD(reference, clock));
        }
        if (const Body* to = system->Find(travel.target))
        {
            m_spaceApproachTo = to->index;
            m_spaceApproachReach = static_cast<float>(glm::length(travel.position - system->PositionD(to->index, clock)));
            // Nose along its course, and on the place itself as it comes in
            wantForward = glm::vec3(system->PositionD(to->index, clock) - travel.position);
            const double step = 0.5;
            const int against = reference >= 0 ? reference : to->index;
            const glm::vec3 moving = travel.velocity - glm::vec3((system->PositionD(against, clock + step) - system->PositionD(against, clock - step)) / (2.0 * step));
            const float straight = glm::length(moving) > 1.0e-12f ? glm::dot(glm::normalize(moving), glm::normalize(wantForward)) : -1.0f;
            if (straight > 0.2f)
            {
                const float far = m_spaceApproachReach / std::max(Travel::OrbitRadius(*to), 1.0e-9f);
                wantForward = Between(glm::normalize(wantForward), glm::normalize(moving), glm::smoothstep(6.0f, 30.0f, far));
            }
        }
        else
        {
            wantForward = travel.velocity;
        }
    }
    glm::vec3 ship = glm::vec3(reference >= 0 ? system->PositionD(reference, clock) + glm::dvec3(offset) : travel.position);

    // Held exactly to what it wants in orbit and setting out
    if (m_spaceArrived && glm::length(ship) > 1.0e-6f)
    {
        m_spaceAttitude = Facing(-ship, glm::vec3(0.0f, 1.0f, 0.0f));
        m_spaceAttitudeSet = true;
        m_spaceTurnSpeed = 0.0f;
    }
    m_spaceArrived = false;
    if (m_spaceAttitudeSet && clock - m_spaceAttitudeAt > 2.0)
    {
        m_spaceAttitudeSet = false;
    }
    m_spaceAttitudeAt = clock;
    if (glm::length(wantForward) > 1.0e-12f)
    {
        const glm::quat want = Facing(wantForward, wantUp);
        // Held to it
        const float jump = m_spaceAttitudeSet ? 2.0f * std::acos(std::min(std::abs(glm::dot(m_spaceAttitude, want)), 1.0f)) : 0.0f;
        const bool settling = at != nullptr && clock - travel.orbitSince < kSettleSeconds && clock >= travel.orbitSince;
        if ((held && (jump < 0.05f || settling || CinematicFilmed())) || !m_spaceAttitudeSet)
        {
            m_spaceAttitude = want;
            m_spaceTurnSpeed = 0.0f;
            if (at != nullptr && clock - travel.orbitSince < kSettleSeconds && clock >= travel.orbitSince && !CinematicFilmed())
            {
                const float s = static_cast<float>((clock - travel.orbitSince) / kSettleSeconds);
                m_spaceAttitude = Turning(m_spaceSettleFrom, want, s * s * (3.0f - 2.0f * s));
            }
            m_spaceAttitudeSet = true;
        }
        else
        {
            const float cosine = std::min(std::abs(glm::dot(m_spaceAttitude, want)), 1.0f);
            const float apart = 2.0f * std::acos(cosine);
            const float wanted = std::min(kTurnRate, std::sqrt(2.0f * kTurnEase * apart));
            m_spaceTurnSpeed = m_spaceTurnSpeed < wanted ? std::min(wanted, m_spaceTurnSpeed + kTurnEase * dt) : wanted;
            if (apart > 1.0e-5f)
            {
                m_spaceAttitude = glm::normalize(glm::slerp(m_spaceAttitude, want, std::min(1.0f, m_spaceTurnSpeed * dt / apart)));
            }
        }
    }
    // Banked into its turns
    if (glm::length(course) < 0.5f && m_spaceAttitudeSet)
    {
        course = m_spaceAttitude * glm::vec3(0.0f, 0.0f, -1.0f);
    }
    const int leg = at != nullptr ? 1 : held ? 2 : 3;
    const float passed = static_cast<float>(clock - m_spaceBankAt);
    if (leg != m_spaceLeg || passed < 0.0f || passed > 1.0f || glm::length(course) < 0.5f)
    {
        m_spaceLeg = leg;
        m_spaceCourse = course;
        if (passed < 0.0f || passed > 1.0f)
        {
            m_spaceBank = 0.0f;
            m_spaceBankWanted = 0.0f;
        }
        m_spaceBankAt = clock;
    }
    else if (passed > 1.0e-4f)
    {
        course = glm::normalize(course);
        const glm::vec3 side = glm::cross(course, glm::normalize(courseUp));
        const float turning = glm::length(side) > 0.05f ? glm::dot(course - m_spaceCourse, glm::normalize(side)) / passed : 0.0f;
        const float quick = std::max(std::abs(turning) - kBankFrom, 0.0f);
        const float wanted = std::copysign(std::min(quick * kBank, kBankMost), turning);
        const float ease = 1.0f - std::exp(-passed * kBankEase);
        m_spaceBankWanted += (wanted - m_spaceBankWanted) * ease;
        m_spaceBank += (m_spaceBankWanted - m_spaceBank) * ease;
        m_spaceCourse = course;
        m_spaceBankAt = clock;
    }
    const glm::quat banked = glm::length(course) > 0.5f && !CinematicFilmed() ? glm::normalize(glm::angleAxis(m_spaceBank, glm::normalize(course)) * m_spaceAttitude) : m_spaceAttitude;
    // From the system's directions to the world's
    m_spaceToWorld = glm::mat3(starboard, overhead, -bow) * glm::transpose(glm::mat3_cast(banked));
    // Diving at the site out of the bay, riding the shuttle (ship_launch)
    if (const float dive = LaunchDive(); dive > 0.0f && at != nullptr && at->index == m_campaign.body && reference == at->index &&
                                         m_mySeat >= 0 && m_cameraMode == CameraMode::FirstPerson)
    {
        glm::mat3 bodyToSite;
        glm::vec3 centre;
        float radiusMetres = 0.0f;
        glm::quat leavingTurn;
        CinePose start;
        glm::vec3 pad;
        if (SiteGlobe(bodyToSite, centre, radiusMetres) && DiveFrame(leavingTurn, start, pad))
        {
            glm::mat3 fromBody;
            for (int i = 0; i < 3; ++i)
            {
                glm::vec3 axis{0.0f};
                axis[i] = 1.0f;
                fromBody[i] = system->FromOver(at->index, axis, clock);
            }
            const float radiusAu = RadiusAu(*at);
            const float auPerMetre = radiusAu / radiusMetres;
            // How the body is turned in the world as it is from the ship
            const glm::quat fromTurn = glm::quat_cast(m_spaceToWorld * fromBody);
            const glm::quat bodyTurn = glm::quat_cast(bodyToSite);
            const auto onHeading = [&](float heading)
            { return glm::normalize(leavingTurn * glm::inverse(glm::angleAxis(heading, glm::vec3(0.0f, 1.0f, 0.0f)) * start.rotation) * bodyTurn); };
            if (!m_diveApproachSet)
            {
                float nearest = 10.0f;
                // From half a turn one way to half the other
                for (int step = -180; step < 180; ++step)
                {
                    const float heading = glm::radians(static_cast<float>(step));
                    const float apart = 2.0f * std::acos(std::min(std::abs(glm::dot(fromTurn, onHeading(heading))), 1.0f));
                    if (apart < nearest)
                    {
                        nearest = apart;
                        m_diveApproach = heading;
                    }
                }
                m_diveApproachSet = true;
            }
            const glm::quat approach = glm::angleAxis(m_diveApproach, glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 siteEye = pad + approach * (start.position - pad);
            // The way a craft comes in from orbit
            const float seconds = dive * LaunchDiveSeconds();
            const float left = std::max(LaunchDiveSeconds() - seconds, 0.0f);
            const float whole = LaunchDiveSeconds() - kDiveGather * 0.5f;
            const float eased = seconds < kDiveGather ? whole - seconds * seconds / (2.0f * kDiveGather) : left;
            // Its height by how long is left, in proportion
            const float metres = radiusMetres;
            const float endHigh = std::max(glm::length(siteEye - centre) - metres, 1.0f);
            const float fromHigh = std::max(glm::length(glm::transpose(fromBody) * offset) / auPerMetre - metres, endHigh * 1.01f);
            const float climb = std::log(fromHigh / endHigh);
            const float first = std::min(kDiveSink, 0.8f * climb / whole);
            const float second = (climb - first * whole) / (whole * whole);
            const float high = endHigh * std::exp(first * eased + second * eased * eased);
            // Behind the site by about half as far again as it is high
            const glm::vec3 siteUp = glm::normalize(siteEye - centre);
            const glm::vec3 out = siteEye - pad;
            const float endBehind = glm::length(glm::vec2(out.x, out.z));
            const float most = std::max(metres * 0.35f, endBehind);
            float behind = endBehind * std::pow(high / endHigh, 0.92f) * (1.0f - glm::smoothstep(3.0e5f, 4.0e6f, high));
            behind = behind < endBehind ? behind : endBehind + (most - endBehind) * (1.0f - std::exp(-(behind - endBehind) / std::max(most - endBehind, 1.0f)));
            const glm::vec3 level = glm::normalize(glm::vec3(out.x, 0.0f, out.z));
            const glm::vec3 axis = glm::normalize(glm::cross(siteUp, level));
            const glm::vec3 pathWay = glm::angleAxis((behind - endBehind) / metres, axis) * siteUp;
            // From over where the ship is to that, while it is still high
            const glm::mat3 toSite = bodyToSite * glm::transpose(fromBody);
            const glm::vec3 fromWay = glm::normalize(toSite * offset);
            const float joined = glm::smoothstep(0.0f, 0.5f, dive);
            const glm::vec3 way = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(fromWay, pathWay), joined) * fromWay);
            // Its nose: on the way to the site, held a little under the horizon
            const float dip = std::acos(std::clamp(metres / (metres + high), 0.0f, 1.0f));
            const glm::vec3 ahead = glm::normalize(way * glm::dot(level, way) - level);
            const float down = dip + kDiveUnderHorizon;
            const glm::quat gliding = Facing(ahead * std::cos(down) - way * std::sin(down), way);
            const glm::quat ended = glm::normalize(approach * start.rotation);
            const glm::quat nose = glm::normalize(glm::slerp(gliding, ended, 1.0f - glm::smoothstep(0.0f, 9.0f, left)));
            const glm::quat flown = m_cine.Sampler().Actor("shuttle", m_cine.Time()).rotation;
            const glm::quat toTurn = glm::normalize(flown * glm::inverse(nose) * glm::quat_cast(toSite));
            const glm::quat turn = glm::normalize(glm::slerp(glm::quat_cast(m_spaceToWorld), toTurn, glm::smoothstep(0.0f, 0.42f, dive)));
            offset = glm::transpose(toSite) * (way * (metres + high)) * auPerMetre;
            ship = glm::vec3(system->PositionD(reference, clock) + glm::dvec3(offset));
            m_spaceToWorld = glm::mat3_cast(turn);
            Environment site = environment;
            SetSkyOver(*system, *at, m_campaign.travel.region, site);
            environment.ambientGround = glm::mix(environment.ambientGround, site.ambientGround, dive * dive);
            // The place coming out of the world under it, and its sky out of the dark
            const auto coming = [&](float from) { return 1.0f - glm::smoothstep(0.0f, 1.0f, std::log(high / endHigh) / std::log(std::max(from / endHigh, 1.01f))); };
            m_diveShown = true;
            m_diveEye = centre + way * (metres + high);
            m_diveGround = coming(1.6e6f);
            m_diveSky = at->air >= 0.015f ? coming(3.2e5f) : 0.0f;
            environment.farColor = SiteFarSeen();
            environment.farOffset = SiteFarOffset(m_facility.Seed());
            environment.farHaze = glm::vec4(m_app->GetSkyRenderer().Horizon(site), at->air >= 0.015f ? m_diveGround : 0.0f);
            environment.fogHeight = 1100.0f;
            if (m_diveSky > 0.0f)
            {
                environment.skyUp = glm::normalize(m_spaceToWorld * glm::transpose(toSite) * way);
                environment.horizonDip = std::sqrt(std::max(high * (2.0f * metres + high), 0.0f)) / (metres + high);
                environment.skyAbove = glm::mix(0.0f, std::exp(-high / 7000.0f), m_diveSky);
                environment.skyAir = site.skyAir * m_diveSky;
                environment.skyAirColor = site.skyAirColor;
                environment.ambientSky = glm::mix(environment.ambientSky, site.ambientSky, m_diveSky);
                environment.fogColor = glm::mix(environment.fogColor, site.fogColor, m_diveSky);
                environment.sunColor = glm::mix(environment.sunColor, site.sunColor, m_diveSky);
            }
        }
    }
    // On a station beside her, all of it as it lies from there
    if (m_map == MapChoice::Facility && m_facility.Built() && m_facility.Plan().InSpace() && FindStation())
    {
        m_spaceToWorld = glm::mat3_cast(glm::inverse(m_stationAt.rotation)) * m_spaceToWorld;
    }
    const auto toWorld = [&](const glm::vec3& v) { return m_spaceToWorld * v; };
    // The stars with it
    environment.starTurn = glm::transpose(m_spaceToWorld);
    m_spaceStarTurn = environment.starTurn;
    const glm::dvec3 origin = reference >= 0 ? system->PositionD(reference, clock) : travel.position;
    const auto fromShip = [&](int index) { return glm::vec3(system->PositionD(index, clock) - origin) - (reference >= 0 ? offset : glm::vec3(0.0f)); };

    // The star
    const float fromStar = std::max(glm::length(ship), 0.05f);
    const glm::vec3 towardsStar = glm::normalize(toWorld(-ship));
    environment.sunDirection = -towardsStar;
    environment.sunColor = glm::mix(system->LightColor(), glm::vec3(1.0f), 0.15f);
    // No brighter than a clear noon on the ground, however near the star
    environment.sunIntensity = 1.7f * std::clamp(std::sqrt(system->luminosity) / fromStar, 0.35f, 1.3f);
    // As big as the star is from here
    environment.sunDisc = std::clamp(0.00465f * std::max(system->starRadius, 0.1f) / fromStar * 1.3f, 0.0042f, 0.06f);

    m_spaceSunLight = environment.sunColor * environment.sunIntensity;
    // A companion star, where the system has one (StarSystem::companion)
    environment.secondSun = glm::vec4(0.0f);
    environment.secondSunColor = glm::vec4(0.0f);
    environment.secondSunShare = glm::vec3(0.0f);
    if (m_debugCompanion != 0)
    {
        PreviewCompanion(environment, towardsStar, environment.sunColor);
    }
    else if (system->HasCompanion())
    {
        const glm::vec3 apart = system->CompanionAt(clock) - ship;
        const float distance = std::max(glm::length(apart), 0.01f);
        const bool close = system->companionApart < 1.0f;
        const float first = std::max(system->luminosity - (close ? system->companionLuminosity : 0.0f), 0.001f);
        const float ratio = system->companionLuminosity / first * (fromStar * fromStar) / (distance * distance);
        environment.secondSun = glm::vec4(glm::normalize(toWorld(apart)), std::clamp(0.00465f * system->companionRadius / distance * 1.3f, 0.0009f, 0.06f));
        environment.secondSunColor = glm::vec4(glm::mix(system->companionColor, glm::vec3(1.0f), 0.15f), 0.55f * std::clamp(ratio, 0.012f, 1.0f));
        environment.secondSunShare = glm::clamp(glm::mix(system->companionColor, glm::vec3(1.0f), 0.15f) * system->SecondShare() / environment.sunColor, glm::vec3(0.0f), glm::vec3(1.0f));
    }

    std::vector<std::pair<float, int>> points;
    float shade = 1.0f;
    for (const Body& body : system->bodies)
    {
        const glm::vec3 there = system->Position(body.index, clock);
        const glm::vec3 v = fromShip(body.index);
        const float distance = glm::length(v);
        if (distance < 1.0e-12f || body.kind == BodyKind::Station)
        {
            continue;
        }
        // The one below, as the shuttle dives at it out of the bay
        const float angle = std::asin(std::min(RadiusAu(body) / distance, 0.99999994f));
        const glm::vec3 way = glm::normalize(toWorld(v));
        if (angle > kBodyAngle)
        {
            m_spaceBodies.push_back({body.index, way, angle, distance});
            // Between the ship and the star, it hides it
            const float apart = std::acos(std::clamp(glm::dot(towardsStar, way), -1.0f, 1.0f));
            // up slowly from behind it, through its air
            shade = std::min(shade, glm::smoothstep(angle - environment.sunDisc, angle + environment.sunDisc + kSunriseAngle, apart));
            continue;
        }
        const float fromItsStar = std::max(glm::length(there), 0.05f);
        const float flux = body.radius * body.radius * system->luminosity / (fromItsStar * fromItsStar * distance * distance);
        points.emplace_back(-flux, body.index);
    }
    // Never all at once, however fast she goes round
    m_spaceShade = m_spaceShade < 0.0f || CinematicFilmed() ? shade : m_spaceShade + (shade - m_spaceShade) * (1.0f - std::exp(-dt / kSunriseSeconds));
    environment.sunIntensity *= glm::mix(0.06f, 1.0f, m_spaceShade);
    environment.eclipse = 1.0f - m_spaceShade;
    std::sort(m_spaceBodies.begin(), m_spaceBodies.end(), [](const SpaceBody& a, const SpaceBody& b) { return a.distance < b.distance; });
    if (!m_spaceBodies.empty())
    {
        const float nearest = m_spaceBodies.front().distance;
        for (SpaceBody& body : m_spaceBodies)
        {
            body.depth = std::min(kNearestDrawn * std::sqrt(body.distance / nearest), 1.5e6f);
        }
    }
    std::sort(points.begin(), points.end());
    for (int i = 0; i < Environment::kSkyBodies && i < static_cast<int>(points.size()); ++i)
    {
        const Body& body = system->bodies[static_cast<size_t>(points[static_cast<size_t>(i)].second)];
        const float distance = glm::length(fromShip(body.index));
        const glm::vec3 way = toWorld(fromShip(body.index));
        // As bright as it is big, lit and near
        const float bright = std::clamp(1.0f + 0.28f * std::log10(std::max(-points[static_cast<size_t>(i)].first, 1.0e-12f)), 0.35f, 2.4f);
        environment.skyBodies[i * 2] = glm::vec4(glm::normalize(way) * bright, std::asin(std::min(RadiusAu(body) / distance, 0.95f)));
        environment.skyBodies[i * 2 + 1] = glm::vec4(glm::mix(body.groundA, body.cloudColor, body.clouds * 0.6f), body.air);
    }
}

void PredationGame::DrawSpaceBodies()
{
    const StarSystem* system = CurrentSystem();
    if (m_spaceBodies.empty() || system == nullptr || !m_planets.IsValid() || !m_skyInShip || m_screen == Screen::Title)
    {
        return;
    }
    const Renderer& renderer = m_app->GetRenderer();
    glm::mat4 view = renderer.ViewMatrix();
    view[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    const glm::mat4 projection = Depth::Perspective(m_renderVerticalFov, m_renderAspect, 1.0e-3f, 4.0e6f);
    bgfx::setViewTransform(Renderer::kViewSkyBodies, glm::value_ptr(view), glm::value_ptr(projection));
    m_planets.SetOutput(true, Depth::Test());
    m_planets.SetCamera(glm::vec3(0.0f), 1.0f, static_cast<float>(renderer.Height()) / std::max(m_renderVerticalFov, 0.1f));
    const float time = static_cast<float>(std::fmod(m_campaign.clock, 100000.0));
    const glm::mat4 turn(m_spaceToWorld);
    const glm::vec3 light = m_spaceSunLight / (3.14159265f * 1.6f);
    for (const SpaceBody& drawn : m_spaceBodies)
    {
        const Body* body = system->Find(drawn.index);
        if (body == nullptr)
        {
            continue;
        }
        // As big as it really looks, wherever it is drawn
        const float radius = drawn.depth * std::sin(drawn.angle);
        float spin = 0.0f;
        system->SunOver(body->index, m_campaign.clock, &spin);
        glm::mat4 frame = glm::translate(glm::mat4(1.0f), drawn.direction * drawn.depth) * turn;
        frame = glm::rotate(frame, body->tilt, glm::vec3(0.0f, 0.0f, 1.0f));
        const glm::mat4 rings = glm::scale(frame, glm::vec3(radius));
        const glm::mat4 model = glm::scale(glm::rotate(frame, spin, glm::vec3(0.0f, 1.0f, 0.0f)), glm::vec3(radius));
        const glm::vec3 there = system->Position(body->index, m_campaign.clock);
        const glm::vec3 towardsStar = glm::length(there) > 1.0e-9f ? glm::normalize(m_spaceToWorld * -there) : glm::vec3(0.0f, 1.0f, 0.0f);
        const PlanetLook look = LookNow(*body);
        // The site being dived at, the colour of its land from up there
        glm::mat3 bodyToSite;
        glm::vec3 centre;
        float metres = 0.0f;
        // The site's own weather on the world from before the dive starts
        const bool going = m_cine.Active() && (m_cine.Playing().name == "ship_launch" || m_cine.Playing().name == "ship_docking");
        if (body->index == m_campaign.body && (m_diveShown || going) && SiteGlobe(bodyToSite, centre, metres))
        {
            const float z = std::max(drawn.depth - radius, 0.01f);
            const glm::vec4 clip = projection * glm::vec4(0.0f, 0.0f, -z, 1.0f);
            if (!m_diveShown)
            {
                m_planets.SetSite(AreaOnGlobe(body->regions[static_cast<size_t>(m_campaign.travel.region)]), glm::vec3(0.0f), 0.0f, 0.0f);
                m_planets.SetBehind(true, clip.z / clip.w, glm::vec4(0.0f), 0.0f, 1.0f);
                SetFarClouds(*body, metres, m_scene.GetEnvironment());
            }
            else
            {
                SetFarWorld(*body, glm::dvec3(m_diveEye), centre, metres, bodyToSite * glm::transpose(glm::mat3(model) / radius), clip.z / clip.w, 0.0f, m_diveGround,
                            m_diveSky, m_scene.GetEnvironment());
            }
        }
        m_planets.Body(Renderer::kViewSkyBodies, model, look, towardsStar, light, time * 0.02f);
        m_planets.ClearSite();
        m_planets.SetBehind(false, 0.0f);
        m_planets.Rings(Renderer::kViewSkyBodies, rings, look, towardsStar, light);
    }
    // Back as the map wants it
    m_planets.SetOutput(false, BGFX_STATE_DEPTH_TEST_LESS);
}

bool PredationGame::SiteGlobe(glm::mat3& bodyToSite, glm::vec3& centre, float& radius)
{
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    const int region = m_campaign.travel.region;
    if (body == nullptr || region < 0 || region >= static_cast<int>(body->regions.size()) || !m_facility.Built() || m_facility.Plan().InSpace())
    {
        return false;
    }
    // As SetSkyOver has it
    const glm::vec3 up = AreaOnGlobe(body->regions[static_cast<size_t>(region)]);
    glm::vec3 east = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), up);
    east = glm::length(east) > 1.0e-4f ? glm::normalize(east) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 north = glm::cross(up, east);
    bodyToSite = glm::transpose(glm::mat3(east, up, -north));
    radius = std::max(body->radius, 0.02f) * 6.371e6f;
    // Its ground where the land made round the site ends
    const SitePlan& site = m_facility.Plan();
    const float reach = m_facility.FarRimReach();
    const float top = m_facility.FarRimHeight() + reach * reach / (2.0f * radius);
    centre = glm::vec3(site.origin.x + site.size * 0.5f, top - radius, site.origin.z + site.size * 0.5f);
    return true;
}

glm::vec3 PredationGame::GlobeLight(const StarSystem& system, const Body& body) const
{
    // As SetSpaceSky lights the worlds out of the windows
    const float fromStar = std::max(glm::length(system.Position(body.index, m_campaign.clock)), 0.05f);
    const glm::vec3 colour = glm::mix(system.starColor, glm::vec3(1.0f), 0.15f);
    const float intensity = 1.7f * std::clamp(std::sqrt(system.luminosity) / fromStar, 0.35f, 1.3f);
    return colour * intensity / (3.14159265f * 1.6f);
}

glm::vec3 PredationGame::SiteFarSeen()
{
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    const int region = m_campaign.travel.region;
    if (body == nullptr || region < 0 || region >= static_cast<int>(body->regions.size()))
    {
        return glm::vec3(0.1f);
    }
    // The land's own sky worked out (SetSkyOver), and its ground in it far off
    Environment sky = m_scene.GetEnvironment();
    SetSkyOver(*system, *body, region, sky);
    const glm::vec3 world = m_facility.Built() ? m_facility.FarAverage() : glm::mix(body->groundA, body->groundB, 0.4f);
    // From high up a land is duller and darker than its ground is underfoot
    const glm::vec3 seen = glm::mix(world, glm::dot(world, glm::vec3(0.3f, 0.59f, 0.11f)) * glm::vec3(1.07f, 1.0f, 0.86f), 0.4f) * 0.72f;
    const float sunUp = std::max(-sky.sunDirection.y, 0.0f);
    glm::vec3 lit = seen * (sky.sunColor * sky.sunIntensity * glm::mix(0.15f, 0.55f, sunUp) + sky.ambientSky);
    // Out to sea
    if (m_facility.Built())
    {
        const SiteTerrain::Water water = m_facility.GetLook().water;
        if (water == SiteTerrain::Water::Island || water == SiteTerrain::Water::Seabed || water == SiteTerrain::Water::Coast)
        {
            glm::vec3 tint{0.0f};
            float clarity = 1.0f;
            SiteWaterLook(tint, clarity);
            const glm::vec3 deep = tint * (sky.ambientSky + sky.sunColor * sky.sunIntensity * 0.15f * sunUp);
            const glm::vec3 sea = glm::mix(deep, sky.fogColor * 2.1f, 0.08f);
            lit = glm::mix(lit, sea, water == SiteTerrain::Water::Coast ? 0.6f : 1.0f);
        }
    }
    return lit;
}

glm::vec3 PredationGame::SiteFarColour()
{
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    const int region = m_campaign.travel.region;
    if (body == nullptr || region < 0 || region >= static_cast<int>(body->regions.size()))
    {
        return glm::vec3(0.3f);
    }
    // What the globe's ground must be for the land to be seen as it is there
    const glm::vec3 up = AreaOnGlobe(body->regions[static_cast<size_t>(region)]);
    const float lit = glm::smoothstep(-0.1f, 0.3f, glm::dot(up, SunOverBody(*system, *body)));
    const glm::vec3 light = GlobeLight(*system, *body) * 1.6f;
    return glm::clamp(SiteFarSeen() / (light * lit + glm::vec3(0.05f)), glm::vec3(0.0f), glm::vec3(60.0f));
}

glm::quat PredationGame::DiveApproach(float time) const
{
    // On the heading it dived on until it is over the pad, hovering
    const float on = 1.0f - glm::smoothstep(35.0f, 40.0f, time);
    return glm::angleAxis(m_diveApproach * on, glm::vec3(0.0f, 1.0f, 0.0f));
}

bool PredationGame::DiveFrame(glm::quat& leaving, CinePose& start, glm::vec3& pad)
{
    if (!m_cine.Active() || m_cine.Playing().name != "ship_launch")
    {
        m_diveKnown = false;
        return false;
    }
    if (!m_diveKnown)
    {
        const auto found = m_cinematics.find(SiteFlight("surface_insertion"));
        if (found == m_cinematics.end() || !m_facility.Built())
        {
            return false;
        }
        // The shuttle as surface_insertion starts it in the site's sky
        m_diveStart = CinematicSampler(found->second, CinematicBindingsNow()).Actor("shuttle", 0.0f);
        m_diveApproach = 0.0f;
        m_diveApproachSet = false;
        float switchAt = m_cine.Playing().duration;
        for (const Marker& marker : m_cine.Playing().markers)
        {
            if (marker.name == "go_to_site")
            {
                switchAt = marker.time;
            }
        }
        m_diveLeaving = m_cine.Sampler().Actor("shuttle", switchAt).rotation;
        m_divePad = m_facility.Plan().ShuttleBase();
        m_diveKnown = true;
    }
    leaving = m_diveLeaving;
    start = m_diveStart;
    pad = m_divePad;
    return true;
}

glm::vec2 PredationGame::SiteFarOffset(uint32_t seed)
{
    return {static_cast<float>(seed & 63u) * 3137.0f, static_cast<float>((seed >> 6) & 63u) * 2953.0f};
}

void PredationGame::SetFarWorld(const Body& body, const glm::dvec3& eye, const glm::vec3& centre, float radius, const glm::mat3& toSite, float depth, float everywhere,
                                float ground, float sky, const Environment& environment)
{
    const StarSystem* system = CurrentSystem();
    const int region = m_campaign.travel.region;
    if (system == nullptr || region < 0 || region >= static_cast<int>(body.regions.size()))
    {
        return;
    }
    // Round the site, the colour its land is far off
    const bool air = body.air >= 0.015f;
    // Given way to over as much of the world as is in sight, from however high
    const float high = static_cast<float>(std::max(glm::length(eye - glm::dvec3(centre)) - static_cast<double>(radius), 0.0));
    const float gone = std::max(air ? 300000.0f : 40000.0f, high * 2.2f);
    m_planets.SetSite(AreaOnGlobe(body.regions[static_cast<size_t>(region)]), SiteFarColour(), air ? 60000.0f / radius : 11500.0f / radius, gone / radius);
    m_planets.SetBehind(true, depth, glm::vec4(environment.farColor, ground), everywhere, 1.0f - sky);
    // Not that one colour but the land its own comes round to at its rim
    const glm::dvec3 apart = eye - glm::dvec3(centre);
    const double distance = glm::length(apart);
    const glm::dvec3 up = apart / std::max(distance, 1.0);
    const double level = std::sqrt(up.x * up.x + up.z * up.z);
    const double round = level > 1.0e-12 ? std::atan2(level, up.y) * static_cast<double>(radius) / level : static_cast<double>(radius);
    const glm::vec3 axis{static_cast<float>(-up.z), 0.0f, static_cast<float>(up.x)};
    const glm::mat3 lean = level > 1.0e-9 ? glm::mat3_cast(glm::angleAxis(static_cast<float>(std::atan2(level, up.y)), glm::normalize(axis))) : glm::mat3(1.0f);
    const SiteTerrain::Water water = m_facility.GetLook().water;
    const bool sea = water == SiteTerrain::Water::Coast || water == SiteTerrain::Water::Island || water == SiteTerrain::Water::Seabed;
    m_planets.SetFarLand(glm::vec4(static_cast<float>(centre.x + up.x * round) + environment.farOffset.x, static_cast<float>(std::max(distance - radius, 1.0)),
                                   static_cast<float>(centre.z + up.z * round) + environment.farOffset.y, sea ? 0.0f : 1.0f),
                         glm::vec4(environment.fogStart, environment.fogEnd, environment.fogHeight > 1.0f ? 1.0f / environment.fogHeight : 0.0f, radius),
                         environment.farHaze, environment.fogColor, lean * toSite);
    SetFarClouds(body, radius, environment);
}

void PredationGame::SetFarClouds(const Body& body, float radius, const Environment& environment)
{
    const StarSystem* system = CurrentSystem();
    const int region = m_campaign.travel.region;
    if (system == nullptr || region < 0 || region >= static_cast<int>(body.regions.size()) || !m_facility.Built())
    {
        return;
    }
    Environment clouds = environment;
    SetSkyOver(*system, body, region, clouds);
    SiteClouds(body, m_facility, clouds);
    const float ground = m_facility.Plan().origin.y;
    // Lit as the deck is from over it (fs_post_final), its tops in the sun
    const glm::vec3 sky = clouds.ambientSky * glm::mix(1.6f, 0.7f, clouds.cloudDark) + clouds.fogColor * 0.25f;
    const glm::vec3 lit = clouds.sunColor * clouds.sunIntensity * 0.34f + sky * 0.65f;
    m_planets.SetFarDeck(glm::vec4(clouds.deckBase + ground, clouds.deckTop + ground, clouds.deckCover, static_cast<float>(std::fmod(m_campaign.clock, 20000.0) * 3.0)),
                         glm::vec4(environment.farOffset.x, environment.farOffset.y, clouds.deckDensity, DeckNear()), lit,
                         std::min(800000.0f / radius, 0.25f), std::min(1900000.0f / radius, 0.6f));
}

float PredationGame::DeckNear() const
{
    if (m_map != MapChoice::Facility)
    {
        return 0.0f;
    }
    if (m_cine.Active() && m_mySeat >= 0 && m_cine.Playing().name.starts_with("surface_insertion"))
    {
        return glm::smoothstep(0.0f, kHandOver, m_cine.Time());
    }
    if (m_cine.Active() && m_mySeat >= 0 && m_cine.Playing().name.starts_with("surface_extraction"))
    {
        return 1.0f - glm::smoothstep(m_cine.Playing().duration - kHandOver, m_cine.Playing().duration - 0.1f, m_cine.Time());
    }
    return 1.0f;
}

void PredationGame::HandOverSky(Environment& now)
{
    const VehicleProp& craft = m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle();
    const glm::quat craftTurn = craft.Built() ? craft.Shown().rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    if (m_skyMap != m_map)
    {
        m_skyMap = m_map;
        m_skyFrom = m_skyLast;
        if (m_skyFrom)
        {
            // The world lies another way round the craft there
            m_skyFrom->sunDirection = craftTurn * glm::inverse(m_skyCraft) * m_skyFrom->sunDirection;
        }
    }
    // Between the ship and a station the sky is one and the same
    if (m_facility.Built() && m_facility.Plan().InSpace())
    {
        m_skyCraft = craftTurn;
        m_skyFrom = nullptr;
        m_skyLast = nullptr;
        return;
    }
    // The same from all round the cabin at the moment it changes
    const auto even = [&](float amount)
    {
        const glm::vec3 all = (now.ambientSky + now.ambientGround) * 0.5f;
        now.ambientSky = glm::mix(now.ambientSky, all, amount);
        now.ambientGround = glm::mix(now.ambientGround, all, amount);
    };
    const bool flown = m_cine.Active() && m_mySeat >= 0 &&
                       (m_map == MapChoice::Facility ? m_cine.Playing().name.starts_with("surface_insertion") : m_cine.Playing().name.starts_with("ship_docking"));
    if (flown && m_cine.Time() < kHandOver && m_skyFrom)
    {
        const Environment& from = *m_skyFrom;
        const float k = glm::smoothstep(0.0f, kHandOver, m_cine.Time());
        const auto ease = [k](auto& to, const auto& was) { to = glm::mix(was, to, k); };
        ease(now.sunColor, from.sunColor);
        // Two suns apart: one down to nothing, then the other up
        if (glm::dot(now.sunDirection, from.sunDirection) > 0.9f)
        {
            now.sunDirection = glm::normalize(glm::mix(from.sunDirection, now.sunDirection, k));
            ease(now.sunIntensity, from.sunIntensity);
        }
        else if (k < 0.5f)
        {
            now.sunDirection = from.sunDirection;
            now.sunIntensity = from.sunIntensity * (1.0f - 2.0f * k);
        }
        else
        {
            now.sunIntensity *= 2.0f * k - 1.0f;
        }
        ease(now.ambientSky, from.ambientSky);
        ease(now.ambientGround, from.ambientGround);
        ease(now.fogColor, from.fogColor);
        ease(now.fogStart, from.fogStart);
        ease(now.fogEnd, from.fogEnd);
        ease(now.fogHeight, from.fogHeight);
        ease(now.farHaze, from.farHaze);
        ease(now.stars, from.stars);
        ease(now.skyHaze, from.skyHaze);
        ease(now.skyAbove, from.skyAbove);
        ease(now.skyAir, from.skyAir);
        ease(now.skyAirColor, from.skyAirColor);
        even(1.0f - k);
    }
    else if (m_cine.Active() && m_mySeat >= 0 && m_cine.Playing().name == (m_map == MapChoice::Facility ? "surface_extraction" : "ship_launch"))
    {
        even(glm::smoothstep(m_cine.Playing().duration - kHandOver, m_cine.Playing().duration - 0.1f, m_cine.Time()));
    }
    m_skyCraft = craftTurn;
    m_skyLast = m_cine.Active() && m_mySeat >= 0 ? std::make_shared<Environment>(now) : nullptr;
}

void PredationGame::DrawSiteGlobe()
{
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    glm::mat3 bodyToSite;
    glm::vec3 centre;
    float radius = 0.0f;
    if (m_map != MapChoice::Facility || body == nullptr || body->gas || !m_planets.IsValid() || m_screen == Screen::Title ||
        !SiteGlobe(bodyToSite, centre, radius))
    {
        return;
    }
    // Low down nothing of it is past the land but a line along the horizon
    if (m_renderEye.y - m_facility.Plan().origin.y < 140.0f)
    {
        return;
    }
    // As the worlds out of the windows are drawn (DrawSpaceBodies)
    const glm::vec3 apart = centre - m_renderEye;
    const float distance = std::max(glm::length(apart), radius * 1.0000001f);
    const glm::vec3 direction = apart / glm::length(apart);
    const float angle = std::asin(std::min(radius / distance, 0.99999994f));
    constexpr float kDrawnAt = 1000.0f;
    const Renderer& renderer = m_app->GetRenderer();
    glm::mat4 view = renderer.ViewMatrix();
    view[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    const glm::mat4 projection = Depth::Perspective(m_renderVerticalFov, m_renderAspect, 1.0e-3f, 4.0e6f);
    bgfx::setViewTransform(Renderer::kViewSkyBodies, glm::value_ptr(view), glm::value_ptr(projection));
    m_planets.SetOutput(true, Depth::Test());
    m_planets.SetCamera(glm::vec3(0.0f), 1.0f, static_cast<float>(renderer.Height()) / std::max(m_renderVerticalFov, 0.1f));
    const glm::mat4 model = glm::scale(glm::translate(glm::mat4(1.0f), direction * kDrawnAt) * glm::mat4(bodyToSite), glm::vec3(kDrawnAt * std::sin(angle)));
    const Environment& environment = m_scene.GetEnvironment();
    const glm::vec3 towardsStar = glm::normalize(bodyToSite * SunOverBody(*system, *body));
    const glm::vec3 light = GlobeLight(*system, *body);
    const float time = static_cast<float>(std::fmod(m_campaign.clock, 100000.0));
    const float high = m_renderEye.y - m_facility.Plan().origin.y;
    SetFarWorld(*body, glm::dvec3(m_renderEye), centre, radius, glm::mat3(1.0f), Depth::Reversed() ? 1.0e-9f : 1.0f - 1.0e-7f,
                1.0f - glm::smoothstep(3000.0f, 15000.0f, high), 1.0f, 1.0f, environment);
    m_planets.Body(Renderer::kViewSkyBodies, model, LookOf(*body), towardsStar, light, time * 0.02f);
    m_planets.SetBehind(false, 0.0f);
    m_planets.ClearSite();
    m_planets.SetOutput(false, BGFX_STATE_DEPTH_TEST_LESS);
}

} // namespace pred
