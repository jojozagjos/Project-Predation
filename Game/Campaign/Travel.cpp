#include "Game/Campaign/Travel.h"

#include "Game/World/ShipMap.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace Travel
{
namespace
{
constexpr float kTau = 6.28318530718f;
constexpr float kEarthRadiusAu = 4.26e-5f;
// Setting out
constexpr float kDepartStep = 0.1f;   // seconds a step of the way out
constexpr float kDepartMost = 90.0f;  // seconds
constexpr float kDepartPace = 0.24f;  // orbit radii a second, at most
constexpr float kDepartTurn = 0.2f;   // radians a second, at most
constexpr float kDepartTurnEase = 0.07f;
constexpr float kDepartUsual = 17.0f; // seconds, about
// Within this many orbits' heights of the world it leaves it goes straight out the way it set out
constexpr float kDepartReach = 25.0f;
// Into orbit within this much of the orbit's height
constexpr float kArriveShare = 0.05f;
constexpr float kArriveLeast = 2.0e-7f;

// How a body is moving, from where it is a moment either side
glm::vec3 BodyVelocity(const StarSystem& system, int body, double clock)
{
    constexpr double kStep = 0.5;
    return glm::vec3((system.PositionD(body, clock + kStep) - system.PositionD(body, clock - kStep)) / (kStep * 2.0));
}

// How hard a body is being turned in its orbit
float BodyPull(const StarSystem& system, int body, double clock)
{
    constexpr double kStep = 0.5;
    const glm::dvec3 before = system.PositionD(body, clock - kStep);
    const glm::dvec3 now = system.PositionD(body, clock);
    const glm::dvec3 after = system.PositionD(body, clock + kStep);
    return static_cast<float>(glm::length((after - now * 2.0 + before) / (kStep * kStep)));
}

glm::vec3 Unit(const glm::vec3& v, const glm::vec3& otherwise)
{
    const float length = glm::length(v);
    return length > 1.0e-12f ? v / length : otherwise;
}

struct Obstacle
{
    glm::vec3 centre{0.0f};
    float clearance = 0.0f;
};

// How far a course keeps from a world it is passing
float WorldClearance(const Body& body)
{
    return OrbitRadius(body) * 0.9f;
}

// Where to steer for, to go from one place to another without passing through anything
glm::vec3 AimPoint(const glm::vec3& from, const glm::vec3& to, const std::vector<Obstacle>& obstacles)
{
    const glm::vec3 way = to - from;
    const float length2 = glm::dot(way, way);
    if (length2 < 1.0e-24f)
    {
        return to;
    }
    float first = 2.0f;
    glm::vec3 aim = to;
    for (const Obstacle& obstacle : obstacles)
    {
        if (glm::length(from - obstacle.centre) <= obstacle.clearance || glm::length(to - obstacle.centre) <= obstacle.clearance)
        {
            continue;
        }
        const float t = std::clamp(glm::dot(obstacle.centre - from, way) / length2, 0.0f, 1.0f);
        const glm::vec3 closest = from + way * t;
        const float distance = glm::length(closest - obstacle.centre);
        if (distance >= obstacle.clearance || t <= 0.0f || t >= 1.0f || t >= first)
        {
            continue;
        }
        // Out from its middle through where the line comes closest
        glm::vec3 out = distance > obstacle.clearance * 1.0e-4f ? (closest - obstacle.centre) / distance : glm::cross(way, glm::vec3(0.0f, 1.0f, 0.0f));
        out = glm::length(out) > 1.0e-12f ? glm::normalize(out) : glm::vec3(1.0f, 0.0f, 0.0f);
        first = t;
        aim = obstacle.centre + out * (obstacle.clearance * 1.3f);
    }
    return aim;
}

// Everything to keep clear of on the way from one place to another, where each is as the step begins
std::vector<Obstacle> Obstacles(const StarSystem& system, double clock, const glm::dvec3& origin, const glm::vec3& from, const glm::vec3& to)
{
    std::vector<Obstacle> obstacles;
    obstacles.reserve(system.bodies.size() + 1);
    obstacles.push_back({glm::vec3(-origin), StarClearance(system, glm::vec3(origin) + from, glm::vec3(origin) + to)});
    for (const Body& body : system.bodies)
    {
        obstacles.push_back({glm::vec3(system.PositionD(body.index, clock) - origin), WorldClearance(body)});
    }
    return obstacles;
}

// Never inside a world
void KeepOut(CampaignState::Travel& travel, const StarSystem& system, double clock)
{
    for (const Body& body : system.bodies)
    {
        const float least = std::max(body.radius, 0.02f) * kEarthRadiusAu * 1.1f;
        const glm::dvec3 centre = system.PositionD(body.index, clock);
        const glm::vec3 off = glm::vec3(travel.position - centre);
        const float distance = glm::length(off);
        if (distance >= least)
        {
            continue;
        }
        const glm::vec3 out = distance > least * 1.0e-4f ? off / distance : glm::vec3(0.0f, 1.0f, 0.0f);
        travel.position = centre + glm::dvec3(out * least);
        const glm::vec3 moving = BodyVelocity(system, body.index, clock);
        const float inward = glm::dot(travel.velocity - moving, out);
        if (inward < 0.0f)
        {
            travel.velocity -= out * inward;
        }
    }
}

} // namespace

float StarClearance(const StarSystem& system, const glm::vec3& from, const glm::vec3& to)
{
    // Further from a brighter star
    const float wanted = std::clamp(0.14f * std::sqrt(std::max(system.luminosity, 0.01f)), 0.05f, 0.7f);
    return std::min(wanted, 0.75f * std::min(glm::length(from), glm::length(to)));
}

float Pace(const CampaignState& campaign)
{
    const ShipKind* ship = FindShipKind(campaign.ship);
    return ship != nullptr ? ship->pace : 1.0f;
}

float Acceleration(Drive drive)
{
    // A first drive makes an astronomical unit in about a minute and a half
    return 4.0e-4f * std::pow(2.5f, static_cast<float>(std::clamp(drive.tier, 0, kFastestTier))) / (drive.pace * drive.pace);
}

float Cruise(Drive drive)
{
    // The most it goes at, so a world twice as far is about twice the trip
    return 80.0f * Acceleration(drive);
}

float Seconds(float distance, Drive drive)
{
    // Up to speed and down from it at full push, at speed between, and the gentle going near each end
    const float gentle = std::sqrt(Gentleness(drive));
    const float accel = Acceleration(drive);
    const float top = Cruise(drive);
    distance = std::max(distance, 0.0f);
    const float pushed = distance <= top * top / accel ? 2.0f * std::sqrt(distance / accel) : top / accel + distance / top;
    return pushed + 11.0f / gentle +
           drive.pace * kDepartUsual / (1.0f + 0.2f * static_cast<float>(std::clamp(drive.tier, 0, kFastestTier)));
}

float Gentleness(Drive drive)
{
    return 0.04f * std::pow(2.5f, static_cast<float>(std::clamp(drive.tier, 0, kFastestTier))) / (drive.pace * drive.pace);
}

float OrbitRadius(const Body& body)
{
    return std::max(body.radius, 0.02f) * kEarthRadiusAu * (body.gas ? 1.8f : 2.3f);
}

void Lift(CampaignState& campaign)
{
    if (!campaign.landed)
    {
        return;
    }
    campaign.landed = false;
    campaign.travel.orbitOut = glm::vec3(0.0f);
    campaign.travel.orbitSince = campaign.clock;
}

namespace
{
constexpr float kSteerStep = 0.01f; // radians over the globe a step
constexpr float kSteerTurn = 3.0f;  // radians of turn a radian gone, at most
constexpr int kSteerMost = 2000;

struct Steered
{
    glm::vec3 at{0.0f};      // where over the globe (unit)
    glm::vec3 heading{0.0f};
    float gone = 0.0f;       // how far it has come
    bool there = false;
};

Steered SteerStart(const CampaignState::Travel& travel)
{
    Steered steered;
    steered.at = Unit(travel.overFrom, glm::vec3(1.0f, 0.0f, 0.0f));
    // Which way it was going as it set off
    glm::vec3 heading = travel.overVia - steered.at * glm::dot(travel.overVia, steered.at);
    if (glm::length(heading) < 1.0e-4f)
    {
        heading = travel.overAt - steered.at * glm::dot(travel.overAt, steered.at);
    }
    steered.heading = Unit(heading, Unit(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), steered.at), glm::vec3(0.0f, 0.0f, 1.0f)));
    steered.there = std::acos(std::clamp(glm::dot(steered.at, Unit(travel.overAt, steered.at)), -1.0f, 1.0f)) < 1.0e-4f;
    return steered;
}

void SteerStep(Steered& steered, const glm::vec3& to, float step)
{
    // Turned towards the place, about the point it is over
    glm::vec3 want = to - steered.at * glm::dot(to, steered.at);
    want = glm::length(want) > 1.0e-6f ? glm::normalize(want) : steered.heading;
    const float apart = std::acos(std::clamp(glm::dot(steered.heading, want), -1.0f, 1.0f));
    const float side = glm::dot(glm::cross(steered.heading, want), steered.at) >= 0.0f ? 1.0f : -1.0f;
    // Near the place, more sharply
    const float left = std::max(std::acos(std::clamp(glm::dot(steered.at, to), -1.0f, 1.0f)), 0.02f);
    const float turn = std::min(apart, std::max(kSteerTurn, 1.5f * apart / left) * step) * side;
    steered.heading = steered.heading * std::cos(turn) + glm::cross(steered.at, steered.heading) * std::sin(turn);
    // On along the globe, the heading carried with it
    const glm::vec3 next = glm::normalize(steered.at * std::cos(step) + steered.heading * std::sin(step));
    steered.heading = steered.heading * std::cos(step) - steered.at * std::sin(step);
    steered.heading = glm::normalize(steered.heading - next * glm::dot(steered.heading, next));
    steered.at = next;
    steered.gone += step;
}

// Along it so far
Steered SteerAlong(const CampaignState::Travel& travel, float distance)
{
    const glm::vec3 to = Unit(travel.overAt, glm::vec3(1.0f, 0.0f, 0.0f));
    Steered steered = SteerStart(travel);
    for (int i = 0; i < kSteerMost && !steered.there && steered.gone < distance; ++i)
    {
        const float left = std::acos(std::clamp(glm::dot(steered.at, to), -1.0f, 1.0f));
        const float step = std::min(kSteerStep, distance - steered.gone);
        // Close enough to step onto, facing it or not: a site right behind would otherwise be circled for ever
        const bool facing = glm::dot(steered.heading, to - steered.at) > 0.0f;
        if (left <= kSteerStep && (facing || left <= kSteerStep * 0.75f))
        {
            // Nearly there
            const float last = std::min(left, distance - steered.gone);
            const glm::vec3 way = to - steered.at * glm::dot(to, steered.at);
            if (glm::length(way) > 1.0e-7f && left > 1.0e-6f)
            {
                const glm::vec3 onto = glm::normalize(way);
                steered.at = glm::normalize(steered.at * std::cos(last) + onto * std::sin(last));
                const glm::vec3 keep = facing ? onto : steered.heading;
                steered.heading = glm::normalize(keep - steered.at * glm::dot(keep, steered.at));
            }
            steered.gone += last;
            steered.there = last >= left - 1.0e-6f;
            if (steered.there)
            {
                steered.at = to;
            }
            break;
        }
        SteerStep(steered, to, step);
    }
    return steered;
}

float SteerLength(const CampaignState::Travel& travel) { return SteerAlong(travel, 1.0e9f).gone; }

// From its orbit's own pace, gathering way over the first few seconds, on at an even pace
constexpr float kOverEase = 10.0f;
float OrbitRate() { return static_cast<float>(kTau / kOrbitSeconds); }

// How far along the way round it has gone, t seconds into seconds, over a way length long
float GoneAlong(float length, float t, float seconds)
{
    if (seconds <= 0.0f || length <= 1.0e-5f)
    {
        return length;
    }
    t = std::clamp(t, 0.0f, seconds);
    const float ease = std::min(kOverEase, seconds / 3.0f);
    const float start = std::min(OrbitRate(), length / seconds);
    // The pace on its way, from how long the whole of it takes
    const float pace = std::max((length - start * ease * 0.5f) / std::max(seconds - ease, 1.0e-3f), 0.0f);
    float gone = 0.0f;
    if (t < ease)
    {
        gone = start * t + (pace - start) * t * t / (2.0f * ease);
    }
    else if (t < seconds - ease)
    {
        gone = (start + pace) * ease * 0.5f + pace * (t - ease);
    }
    else
    {
        const float left = seconds - t;
        gone = length - pace * left * left / (2.0f * ease);
    }
    return std::clamp(gone, 0.0f, length);
}

// Where it is on the way round, and which way it is going, at a moment
Steered SteeredAt(const CampaignState::Travel& travel, double clock)
{
    const float length = SteerLength(travel);
    return SteerAlong(travel, GoneAlong(length, static_cast<float>(clock - travel.overSince), travel.overSeconds));
}

} // namespace

void MoveOver(CampaignState& campaign, const StarSystem& system, int body, const glm::vec3& at, Drive drive)
{
    if (system.Find(body) == nullptr || glm::length(at) < 0.5f)
    {
        return;
    }
    // From where it is round its orbit now, as seen on the globe
    glm::vec3 out;
    glm::vec3 along;
    OrbitFrame(campaign, system, body, campaign.clock, out, along);
    const glm::vec3 from = Unit(system.Over(body, out, campaign.clock), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::vec3 to = Unit(at, glm::vec3(1.0f, 0.0f, 0.0f));
    glm::vec3 ahead = system.Over(body, along, campaign.clock);
    ahead -= from * glm::dot(ahead, from);
    CampaignState::Travel& travel = campaign.travel;
    travel.overFrom = from;
    travel.overAt = to;
    travel.overVia = glm::length(ahead) > 1.0e-4f ? glm::normalize(ahead) : glm::vec3(0.0f);
    travel.overSince = campaign.clock;
    // As long as the way round takes at a ship's pace in orbit
    const float length = SteerLength(travel);
    const float pace = std::max(0.07f * (1.0f + 0.2f * static_cast<float>(std::clamp(drive.tier, 0, kFastestTier))), length / 80.0f) / drive.pace;
    travel.overSeconds = std::max(kOverEase + (length - OrbitRate() * kOverEase * 0.5f) / pace, 6.0f);
}

float SecondsToOver(const CampaignState& campaign)
{
    const CampaignState::Travel& travel = campaign.travel;
    if (glm::length(travel.overAt) < 0.5f)
    {
        return 0.0f;
    }
    return std::max(static_cast<float>(travel.overSince + static_cast<double>(travel.overSeconds) - campaign.clock), 0.0f);
}

glm::vec3 OverGlobe(const CampaignState& campaign, double clock)
{
    const CampaignState::Travel& travel = campaign.travel;
    if (glm::length(travel.overAt) < 0.5f)
    {
        return glm::vec3(0.0f);
    }
    return SteeredAt(travel, clock).at;
}

void OrbitFrame(const CampaignState& campaign, const StarSystem& system, int body, double clock, glm::vec3& out, glm::vec3& along)
{
    const CampaignState::Travel& travel = campaign.travel;
    // Beside a station or a ship, nothing to go round
    const Body* about = system.Find(body);
    const bool still = about != nullptr && about->kind == BodyKind::Station;
    // Going round to be over somewhere, or held over it
    if (glm::length(travel.overAt) > 0.5f && about != nullptr && !still)
    {
        const Steered steered = SteeredAt(travel, clock);
        out = Unit(system.FromOver(body, steered.at, clock), glm::vec3(1.0f, 0.0f, 0.0f));
        // Going the way it is going on its way round
        glm::vec3 way = system.FromOver(body, steered.heading, clock);
        way -= out * glm::dot(way, out);
        along = Unit(way, Unit(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), out), glm::vec3(0.0f, 0.0f, 1.0f)));
        return;
    }
    glm::vec3 first = travel.orbitOut;
    if (glm::length(first) < 0.5f)
    {
        // Nowhere set
        const glm::vec3 centre = system.Position(body, travel.orbitSince);
        const glm::vec3 sunward = Unit(-centre, glm::vec3(1.0f, 0.0f, 0.0f));
        const glm::vec3 side = Unit(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), sunward), glm::vec3(0.0f, 0.0f, 1.0f));
        first = sunward + side * 0.8f;
    }
    first = Unit(first, glm::vec3(1.0f, 0.0f, 0.0f));
    glm::vec3 way = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), first);
    way = glm::length(way) > 1.0e-4f ? way : glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), first);
    way = Unit(way - first * glm::dot(way, first), glm::vec3(0.0f, 0.0f, 1.0f));
    const double turns = still ? 0.0 : (clock - travel.orbitSince) / kOrbitSeconds;
    const float angle = static_cast<float>((turns - std::floor(turns)) * static_cast<double>(kTau));
    out = first * std::cos(angle) + way * std::sin(angle);
    along = -first * std::sin(angle) + way * std::cos(angle);
}

namespace
{
// The way out of orbit: on round it, curving onto the course and gathering way
struct Departing
{
    glm::vec3 at{0.0f};      // from the world's middle, in orbit radii
    glm::vec3 heading{0.0f};
    float speed = 0.0f;      // orbit radii a second
};

struct Departure
{
    // What it was worked out from
    uint64_t system = 0;
    int from = -1;
    double setOut = 0.0;
    float quick = 0.0f;
    glm::vec3 out{0.0f};
    glm::vec3 along{0.0f};
    glm::vec3 way{0.0f};
    std::vector<Departing> steps;
};

// The way to steer from `at` to leave along `way`, keeping `clear` of the world's middle
glm::vec3 DepartAim(const Departing& ship, const glm::vec3& way, float clear, bool& open)
{
    const float far = std::max(glm::length(ship.at), 1.0e-3f);
    const glm::vec3 up = ship.at / far;
    const float ahead = glm::dot(ship.at, way);
    open = ahead >= 0.0f || std::sqrt(std::max(far * far - ahead * ahead, 0.0f)) >= clear;
    if (open)
    {
        return way;
    }
    // Round the edge of it, on the side the course is
    glm::vec3 side = way - up * glm::dot(way, up);
    side = glm::length(side) > 0.05f ? glm::normalize(side) : Unit(ship.heading - up * glm::dot(ship.heading, up), way);
    const float edge = std::asin(std::clamp(clear / far, 0.0f, 1.0f));
    return -up * std::cos(edge) + side * std::sin(edge);
}

const Departure& DepartureOf(const CampaignState& campaign, const StarSystem& system)
{
    thread_local Departure kept;
    const CampaignState::Travel& travel = campaign.travel;
    const Body* from = system.Find(travel.from);
    if (from == nullptr)
    {
        kept = Departure{};
        return kept;
    }
    const int tier = std::clamp(campaign.Upgrade("travel"), 0, kFastestTier);
    const float quick = (1.0f + 0.2f * static_cast<float>(tier)) / Pace(campaign);
    glm::vec3 out;
    glm::vec3 along;
    OrbitFrame(campaign, system, travel.from, travel.setOut, out, along);
    const glm::vec3 way = Unit(travel.departWay, out);
    if (!kept.steps.empty() && kept.system == system.id.Packed() && kept.from == travel.from && kept.setOut == travel.setOut && kept.quick == quick &&
        kept.out == out && kept.along == along && kept.way == way)
    {
        return kept;
    }
    kept = Departure{system.id.Packed(), travel.from, travel.setOut, quick, out, along, way, {}};
    constexpr float kClear = 0.93f;
    Departing ship{out, along, OrbitRate()};
    float turning = 0.0f;
    kept.steps.push_back(ship);
    for (float t = 0.0f; t < kDepartMost; t += kDepartStep)
    {
        bool open = false;
        const glm::vec3 aim = DepartAim(ship, way, kClear, open);
        const float apart = std::acos(std::clamp(glm::dot(ship.heading, aim), -1.0f, 1.0f));
        if (open && apart < 0.004f && glm::dot(ship.at, way) >= 0.0f)
        {
            break;
        }
        // Easing into the turn and out of it
        const float most = std::min(kDepartTurn * quick, std::sqrt(2.0f * kDepartTurnEase * quick * quick * apart));
        turning = std::min(turning + kDepartTurnEase * quick * quick * kDepartStep, most);
        // The wrong way about, it turns outwards
        glm::vec3 axis = glm::cross(ship.heading, aim);
        if (apart > 2.6f)
        {
            axis += glm::cross(ship.heading, Unit(ship.at, out)) * 0.5f;
        }
        if (glm::length(axis) > 1.0e-7f)
        {
            ship.heading = glm::normalize(glm::angleAxis(std::min(turning * kDepartStep, apart), glm::normalize(axis)) * ship.heading);
        }
        const float push = 0.04f * quick * quick * glm::smoothstep(0.0f, 5.0f, t * quick);
        ship.speed = std::min(ship.speed + push * kDepartStep, kDepartPace * quick);
        ship.at += ship.heading * (ship.speed * kDepartStep);
        // Never lower than it may pass
        if (const float far = glm::length(ship.at); far < kClear && far > 1.0e-3f)
        {
            ship.at *= kClear / far;
        }
        kept.steps.push_back(ship);
    }
    kept.steps.back().heading = way;
    return kept;
}

Departing DepartingAt(const Departure& departure, float seconds)
{
    const float step = std::clamp(seconds / kDepartStep, 0.0f, static_cast<float>(departure.steps.size() - 1));
    const size_t i = std::min(static_cast<size_t>(step), departure.steps.size() - 1);
    const size_t next = std::min(i + 1, departure.steps.size() - 1);
    const float part = step - static_cast<float>(i);
    Departing ship;
    ship.at = glm::mix(departure.steps[i].at, departure.steps[next].at, part);
    ship.heading = Unit(glm::mix(departure.steps[i].heading, departure.steps[next].heading, part), departure.way);
    ship.speed = glm::mix(departure.steps[i].speed, departure.steps[next].speed, part);
    return ship;
}

} // namespace

float AlignSeconds(const CampaignState& campaign, const StarSystem& system)
{
    const Departure& departure = DepartureOf(campaign, system);
    return departure.steps.empty() ? 0.0f : kDepartStep * static_cast<float>(departure.steps.size() - 1);
}

float AlignDone(const CampaignState& campaign, const StarSystem& system)
{
    const CampaignState::Travel& travel = campaign.travel;
    const float seconds = AlignSeconds(campaign, system);
    if (!travel.underway || seconds <= 0.0f)
    {
        return 1.0f;
    }
    return std::clamp(static_cast<float>(campaign.clock - travel.setOut) / seconds, 0.0f, 1.0f);
}

glm::vec3 AlignOffset(const CampaignState& campaign, const StarSystem& system, double clock, glm::vec3* heading)
{
    const Body* from = system.Find(campaign.travel.from);
    const Departure& departure = DepartureOf(campaign, system);
    if (from == nullptr || departure.steps.empty())
    {
        return glm::vec3(0.0f);
    }
    const Departing ship = DepartingAt(departure, static_cast<float>(clock - campaign.travel.setOut));
    if (heading != nullptr)
    {
        *heading = ship.heading;
    }
    return ship.at * OrbitRadius(*from);
}

float RelativeSpeed(const CampaignState& campaign, const StarSystem& system)
{
    const CampaignState::Travel& travel = campaign.travel;
    if (!travel.underway || travel.interstellar)
    {
        return 0.0f;
    }
    // Against the nearer of what it left and where it is going
    float best = 1.0e9f;
    float speed = glm::length(travel.velocity);
    for (const int body : {travel.from, travel.target})
    {
        if (system.Find(body) == nullptr)
        {
            continue;
        }
        const float distance = static_cast<float>(glm::length(system.PositionD(body, campaign.clock) - travel.position));
        if (distance < best)
        {
            best = distance;
            speed = glm::length(travel.velocity - BodyVelocity(system, body, campaign.clock));
        }
    }
    return speed;
}

bool Burning(const CampaignState& campaign, const StarSystem& system)
{
    // Lit as it starts to gather way
    return campaign.travel.underway && !campaign.travel.interstellar &&
           (campaign.clock - campaign.travel.setOut > 2.0 || AlignDone(campaign, system) >= 1.0f);
}

glm::vec3 ShipPosition(const CampaignState& campaign, const StarSystem& system)
{
    if (campaign.travel.underway || campaign.body < 0)
    {
        return glm::vec3(campaign.travel.position);
    }
    return system.Position(campaign.body, campaign.clock);
}

bool SetCourse(CampaignState& campaign, const StarSystem& system, int body)
{
    if ((body >= 0 && system.Find(body) == nullptr) || campaign.travel.interstellar)
    {
        return false;
    }
    if (!campaign.travel.underway)
    {
        if (body < 0 || body == campaign.body)
        {
            return false;
        }
        Lift(campaign);
        // Leaving a body
        if (campaign.body >= 0)
        {
            const glm::vec3 centre = system.Position(campaign.body, campaign.clock);
            glm::vec3 out;
            glm::vec3 along;
            OrbitFrame(campaign, system, campaign.body, campaign.clock, out, along);
            campaign.travel.from = campaign.body;
            campaign.travel.setOut = campaign.clock;
            campaign.travel.departWay = Unit(system.Position(body, campaign.clock) - centre, out);
            campaign.travel.position = system.PositionD(campaign.body, campaign.clock) + glm::dvec3(out * OrbitRadius(*system.Find(campaign.body)));
            campaign.travel.velocity = BodyVelocity(system, campaign.body, campaign.clock);
        }
        campaign.travel.underway = true;
        campaign.body = -1;
        campaign.region = -1;
        campaign.landed = false;
        campaign.doorOpen = false;
    }
    campaign.travel.target = body;
    return true;
}

bool Step(CampaignState& campaign, const StarSystem& system, float dt, Drive drive)
{
    CampaignState::Travel& travel = campaign.travel;
    if (!travel.underway || dt <= 0.0f)
    {
        return false;
    }
    const float accel = Acceleration(drive);
    const float gentle = Gentleness(drive);
    // Never so gently it cannot keep up with where it is going
    const float keepUp = system.Find(travel.target) != nullptr ? 2.0f * BodyPull(system, travel.target, campaign.clock) : 0.0f;
    float limit = accel;
    // Setting out
    if (const Body* from = system.Find(travel.from))
    {
        const glm::dvec3 centre = system.PositionD(from->index, campaign.clock);
        if (AlignDone(campaign, system) < 1.0f)
        {
            const Departing ship = DepartingAt(DepartureOf(campaign, system), static_cast<float>(campaign.clock - travel.setOut));
            travel.position = centre + glm::dvec3(ship.at * OrbitRadius(*from));
            travel.velocity = BodyVelocity(system, from->index, campaign.clock) + ship.heading * (ship.speed * OrbitRadius(*from));
            return false;
        }
        const glm::dvec3 began = system.PositionD(from->index, campaign.clock - static_cast<double>(dt));
        // Out, gently near it and harder the further it gets
        const float distance = static_cast<float>(glm::length(travel.position - began));
        const float reach = OrbitRadius(*from);
        limit = std::min(limit, std::max(gentle * std::max(distance, reach), keepUp));
        float clear = reach * kDepartReach;
        if (system.Find(travel.target) != nullptr)
        {
            clear = std::min(clear, 0.5f * glm::length(system.Position(travel.target, travel.setOut) - system.Position(from->index, travel.setOut)));
        }
        const double outFor = AlignSeconds(campaign, system) + 4.0 / std::sqrt(static_cast<double>(gentle));
        if (distance < clear && travel.target >= 0 && campaign.clock < travel.setOut + outFor)
        {
            // Out the way it set out
            const glm::vec3 way = Unit(travel.departWay, glm::vec3(0.0f, 0.0f, -1.0f));
            const glm::vec3 ahead = way * (clear - distance + reach);
            const glm::vec3 aim = AimPoint(glm::vec3(0.0f), ahead, Obstacles(system, campaign.clock, travel.position, glm::vec3(0.0f), ahead));
            travel.velocity += Unit(aim, way) * limit * dt;
            travel.position += glm::dvec3(travel.velocity) * static_cast<double>(dt);
            KeepOut(travel, system, campaign.clock);
            return false;
        }
        if (gentle * distance >= accel)
        {
            travel.from = -1;
        }
    }
    const float most = limit * dt;
    if (travel.target < 0)
    {
        // Nowhere to go
        const float speed = glm::length(travel.velocity);
        if (speed <= most)
        {
            travel.velocity = glm::vec3(0.0f);
            travel.underway = false;
            return true;
        }
        travel.velocity -= travel.velocity / speed * most;
        travel.position += glm::dvec3(travel.velocity) * static_cast<double>(dt);
        return false;
    }

    // Steer by how the ship is moving against the body
    const Body* target = system.Find(travel.target);
    // Where it is as the step begins
    const double begun = campaign.clock - static_cast<double>(dt);
    const glm::dvec3 there = system.PositionD(travel.target, begun);
    const glm::vec3 moving = BodyVelocity(system, travel.target, begun + static_cast<double>(dt) * 0.5);
    const glm::vec3 fromThere = glm::vec3(travel.position - there);
    const float distance = std::max(glm::length(fromThere), 1.0e-12f);
    const float height = OrbitRadius(*target);
    if (distance <= height + std::max(height * kArriveShare, kArriveLeast))
    {
        // Into orbit where it came in
        travel.orbitOut = fromThere / distance;
        travel.overAt = glm::vec3(0.0f);
        travel.orbitSince = campaign.clock;
        travel.position = system.PositionD(travel.target, campaign.clock);
        travel.velocity = moving;
        travel.underway = false;
        travel.from = -1;
        campaign.body = travel.target;
        campaign.region = -1;
        travel.target = -1;
        return true;
    }
    // Measured from the ship
    const glm::vec3 toShell = -fromThere * (1.0f - height / distance);
    const glm::vec3 aim = AimPoint(glm::vec3(0.0f), toShell, Obstacles(system, begun, travel.position, glm::vec3(0.0f), toShell));
    const glm::vec3 shell = toShell;
    const glm::vec3 to = aim;
    const float toAim = std::max(glm::length(to), 1.0e-12f);
    const float remaining = toAim + (aim == shell ? 0.0f : glm::length(shell - aim));
    const float push = std::min(most, std::max(gentle * std::max(distance, height), keepUp) * dt);
    const glm::vec3 relative = travel.velocity - moving;
    const float gentleFrom = accel / gentle;
    const float closing = std::min(0.9f * (remaining <= gentleFrom ? std::sqrt(gentle) * remaining
                                                                   : std::sqrt(gentle * gentleFrom * gentleFrom + 2.0f * accel * (remaining - gentleFrom))),
                                   Cruise(drive));
    const glm::vec3 wanted = to / toAim * closing;
    glm::vec3 change = wanted - relative;
    const float size = glm::length(change);
    if (size > push)
    {
        change *= push / size;
    }
    travel.velocity += change;
    // Moved as it moves against where it is going, carried along with it
    travel.position = system.PositionD(travel.target, campaign.clock) + glm::dvec3(fromThere) + glm::dvec3(travel.velocity - moving) * static_cast<double>(dt);
    KeepOut(travel, system, campaign.clock);
    return false;
}

std::vector<glm::vec3> Preview(const CampaignState& campaign, const StarSystem& system, Drive drive, int points)
{
    std::vector<glm::vec3> path;
    if (!campaign.travel.underway || campaign.travel.interstellar || campaign.travel.target < 0 || points < 2)
    {
        return path;
    }
    // Flown ahead on a copy, in steps sized to the trip
    CampaignState ahead;
    ahead.clock = campaign.clock;
    ahead.body = campaign.body;
    ahead.travel = campaign.travel;
    const float distance = glm::length(system.Position(campaign.travel.target, campaign.clock) - glm::vec3(campaign.travel.position));
    const float dt = std::max(Seconds(distance * 1.5f, drive) / 300.0f, 0.05f);
    ahead.upgrades = campaign.upgrades;
    constexpr int kSteps = 600;
    const int every = std::max(kSteps / points, 1);
    path.push_back(glm::vec3(ahead.travel.position));
    for (int i = 1; i <= kSteps; ++i)
    {
        ahead.clock += dt;
        const bool arrived = Step(ahead, system, dt, drive);
        if (arrived || i % every == 0)
        {
            path.push_back(glm::vec3(ahead.travel.position));
        }
        if (arrived || !ahead.travel.underway)
        {
            break;
        }
    }
    return path;
}

float TimeLeft(const CampaignState& campaign, const StarSystem& system, Drive drive)
{
    if (!campaign.travel.underway || campaign.travel.interstellar || system.Find(campaign.travel.target) == nullptr)
    {
        return 0.0f;
    }
    CampaignState ahead;
    ahead.clock = campaign.clock;
    ahead.body = campaign.body;
    ahead.travel = campaign.travel;
    ahead.upgrades = campaign.upgrades;
    // In steps sized to the trip, finer as it closes in
    const float distance = glm::length(system.Position(campaign.travel.target, campaign.clock) - glm::vec3(campaign.travel.position));
    const float guess = Seconds(distance, drive);
    for (int i = 0; i < 6000; ++i)
    {
        const float left = static_cast<float>(ahead.clock - campaign.clock);
        const float dt = std::clamp((guess - left) / 300.0f, 0.05f, 2.0f);
        ahead.clock += dt;
        if (Step(ahead, system, dt, drive))
        {
            return static_cast<float>(ahead.clock - campaign.clock);
        }
        if (!ahead.travel.underway)
        {
            break;
        }
    }
    return guess;
}

float CrossingRange(int tier)
{
    return tier < kCrossingTier ? 0.0f : 14.0f + 10.0f * static_cast<float>(tier - kCrossingTier);
}

float ChartRange(int sensorTier)
{
    return 22.0f + 14.0f * static_cast<float>(std::clamp(sensorTier, 0, 8));
}

float InterstellarSeconds(float lightYears, Drive drive)
{
    return drive.pace * (60.0f + 12.0f * std::max(lightYears, 0.0f) / (1.0f + 0.5f * static_cast<float>(std::clamp(drive.tier, 0, 12))));
}

glm::vec3 GalaxyPosition(const CampaignState& campaign, Universe& universe)
{
    if (!campaign.travel.interstellar)
    {
        return universe.SystemPosition(SystemId::Unpack(campaign.system));
    }
    const float t = CrossingDone(campaign);
    // Easing in and out of it, as the drive takes up and gives up
    const float eased = t * t * (3.0f - 2.0f * t);
    return glm::mix(campaign.travel.fromGalaxy, campaign.travel.toGalaxy, eased);
}

float CrossingDone(const CampaignState& campaign)
{
    if (!campaign.travel.interstellar || campaign.travel.duration <= 0.0f)
    {
        return campaign.travel.interstellar ? 1.0f : 0.0f;
    }
    return static_cast<float>(std::clamp((campaign.clock - campaign.travel.departed) / static_cast<double>(campaign.travel.duration), 0.0, 1.0));
}

float LeavingDone(const CampaignState& campaign)
{
    if (!campaign.travel.interstellar)
    {
        return 1.0f;
    }
    return static_cast<float>(std::clamp((campaign.clock - campaign.travel.departed) / static_cast<double>(kLeaveSeconds), 0.0, 1.0));
}

glm::vec3 LeavingOffset(const CampaignState& campaign)
{
    // The way of the star it is going to, across the system's plane
    glm::vec3 way = campaign.travel.toGalaxy - campaign.travel.fromGalaxy;
    way.y = 0.0f;
    way = Unit(way, glm::vec3(0.0f, 0.0f, -1.0f));
    const float burning = std::max(static_cast<float>(campaign.clock - campaign.travel.departed) - 4.0f, 0.0f);
    return way * (0.5f * 0.003f * burning * burning);
}

bool SetSystemCourse(CampaignState& campaign, Universe& universe, uint64_t toSystem, Drive drive)
{
    if (drive.tier < kCrossingTier || universe.System(toSystem) == nullptr || (!campaign.travel.interstellar && toSystem == campaign.system) ||
        (campaign.travel.interstellar && toSystem == campaign.travel.toSystem))
    {
        return false;
    }
    const glm::vec3 from = GalaxyPosition(campaign, universe);
    const glm::vec3 to = universe.SystemPosition(SystemId::Unpack(toSystem));
    if (glm::length(to - from) > CrossingRange(drive.tier))
    {
        return false;
    }
    // Leaving from the world it was at, if it was at one (LeavingOffset)
    campaign.travel.from = campaign.body;
    campaign.travel.interstellar = true;
    campaign.travel.underway = true;
    campaign.travel.toSystem = toSystem;
    campaign.travel.fromGalaxy = from;
    campaign.travel.toGalaxy = to;
    campaign.travel.departed = campaign.clock;
    campaign.travel.duration = InterstellarSeconds(glm::length(to - from), drive);
    campaign.travel.target = -1;
    campaign.travel.region = -1;
    campaign.travel.velocity = glm::vec3(0.0f);
    campaign.body = -1;
    campaign.region = -1;
    campaign.landed = false;
    campaign.doorOpen = false;
    return true;
}

bool StepInterstellar(CampaignState& campaign, Universe& universe)
{
    CampaignState::Travel& travel = campaign.travel;
    if (!travel.interstellar || CrossingDone(campaign) < 1.0f)
    {
        return false;
    }
    const StarSystem* arrived = universe.System(travel.toSystem);
    if (arrived == nullptr)
    {
        travel.interstellar = false;
        travel.underway = false;
        travel.from = -1;
        return true;
    }
    float outermost = 1.0f;
    for (const Body& body : arrived->bodies)
    {
        if (body.kind == BodyKind::Planet)
        {
            outermost = std::max(outermost, body.orbit);
        }
    }
    glm::vec3 back = travel.fromGalaxy - travel.toGalaxy;
    back.y = 0.0f;
    back = glm::length(back) > 1.0e-4f ? glm::normalize(back) : glm::vec3(1.0f, 0.0f, 0.0f);
    campaign.system = travel.toSystem;
    campaign.body = -1;
    campaign.region = -1;
    travel.position = glm::dvec3(back * (outermost * 1.25f));
    travel.velocity = glm::vec3(0.0f);
    travel.from = -1;
    travel.interstellar = false;
    travel.underway = false;
    travel.target = -1;
    travel.region = -1;
    return true;
}

} // namespace Travel

} // namespace pred
