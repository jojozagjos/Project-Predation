// The creature's tactics

#include "Game/Creature/CreatureBrain.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Navigation/NavMesh.h"

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pred
{
namespace
{
// Across the floor, whatever the difference in height of a block or a crouch
float Horizontal(const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 d = b - a;
    const float flat = std::sqrt(d.x * d.x + d.z * d.z);
    const float rise = std::abs(d.y);
    return rise > 2.8f ? flat + rise * 2.0f : flat;
}

glm::vec3 Flat(const glm::vec3& v)
{
    const glm::vec3 flat{v.x, 0.0f, v.z};
    const float length = glm::length(flat);
    return length > 1e-4f ? flat / length : glm::vec3(0.0f);
}

// How close the straight line from `from` to `to` passes `past`, on the floor
float Passes(const glm::vec3& from, const glm::vec3& to, const glm::vec3& past)
{
    const glm::vec2 a{from.x, from.z};
    const glm::vec2 along = glm::vec2(to.x, to.z) - a;
    const glm::vec2 p{past.x, past.z};
    const float length2 = glm::dot(along, along);
    const float t = length2 > 1e-4f ? std::clamp(glm::dot(p - a, along) / length2, 0.0f, 1.0f) : 0.0f;
    return glm::length(a + along * t - p);
}

std::string Format(const char* pattern, float a, float b = 0.0f)
{
    char line[160];
    std::snprintf(line, sizeof(line), pattern, a, b);
    return line;
}

} // namespace

float CreatureBrain::ShelterOf(const CreatureSenses& senses, const glm::vec3& point) const
{
    return senses.shelterAt ? std::clamp(senses.shelterAt(point), 0.0f, 1.0f) : 0.5f;
}

glm::vec3 CreatureBrain::WayToward(const CreatureSenses& senses, const glm::vec3& from, const glm::vec3& to) const
{
    // The first turn of the way there that is a few steps off
    if (senses.nav == nullptr)
    {
        return to;
    }
    std::vector<glm::vec3> corners;
    bool reached = false;
    senses.nav->FindPath(from, to, corners, &reached, nullptr, static_cast<uint16_t>(NavMesh::kAllJumps | senses.tall));
    for (const glm::vec3& corner : corners)
    {
        if (Horizontal(corner, from) > 1.5f)
        {
            return corner;
        }
    }
    return to;
}

bool CreatureBrain::TightCover(const CreatureSenses& senses, const glm::vec3& point, const glm::vec3& from) const
{
    if (!senses.clearLine)
    {
        return false;
    }
    const glm::vec3 body = point + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f);
    const glm::vec3 toward = from + glm::vec3(0.0f, 1.6f, 0.0f) - body;
    const float distance = glm::length(toward);
    if (distance < 1.5f)
    {
        return false;
    }
    // Within a couple of strides of it, towards them
    return !senses.clearLine(body, body + toward / distance * std::min(2.5f, distance - 0.5f));
}

bool CreatureBrain::OutOfItsReach(const CreatureSenses& senses, const SensedPlayer& player) const
{
    return !m_traits.fitsVents && senses.nav != nullptr && senses.nav->InCrawlspace(player.feet);
}

void CreatureBrain::RememberDanger(const glm::vec3& at, float until)
{
    for (Danger& danger : m_dangers)
    {
        if (Horizontal(danger.at, at) < 6.0f)
        {
            danger.at = at;
            danger.until = std::max(danger.until, until);
            return;
        }
    }
    if (m_dangers.size() >= 8)
    {
        m_dangers.erase(std::min_element(m_dangers.begin(), m_dangers.end(),
                                         [](const Danger& a, const Danger& b) { return a.until < b.until; }));
    }
    m_dangers.push_back({at, until});
}

bool CreatureBrain::NearDanger(const glm::vec3& point, float within, float now) const
{
    return std::any_of(m_dangers.begin(), m_dangers.end(), [&](const Danger& danger) {
        return danger.until > now && Horizontal(danger.at, point) < within;
    });
}

bool CreatureBrain::PlanAmbush(const CreatureSenses& senses, const Track& track, const SensedPlayer* player,
                               AmbushPlan& out) const
{
    out = AmbushPlan{};
    if (senses.nav == nullptr)
    {
        return false;
    }
    const glm::vec3 them = track.visible && player != nullptr ? player->feet : track.lastKnown;

    if (player != nullptr && OutOfItsReach(senses, *player))
    {
        const glm::vec3 heading = Flat(track.lastVelocity);
        float best = 0.0f;
        for (const glm::vec3& mouth : senses.nav->CrawlMouths())
        {
            const float distance = Horizontal(mouth, them);
            if (distance > 30.0f)
            {
                continue;
            }
            float score = 1.0f - distance / 35.0f;
            if (glm::length(heading) > 0.5f)
            {
                score *= 0.6f + 0.4f * std::max(glm::dot(heading, Flat(mouth - them)), 0.0f);
            }
            if (score <= best)
            {
                continue;
            }
            // Beside the opening
            const glm::vec3 along = Flat(mouth - them);
            const glm::vec3 side{-along.z, 0.0f, along.x};
            for (const float s : {1.0f, -1.0f})
            {
                glm::vec3 spot;
                if (senses.nav->NearestPoint(mouth + side * s * 1.3f + along * 0.3f, 1.0f, spot, senses.tall) &&
                    Horizontal(spot, mouth) > 0.6f && Horizontal(spot, mouth) < 2.4f)
                {
                    best = score;
                    out.valid = true;
                    out.kind = AmbushKind::Crawlspace;
                    out.point = spot;
                    out.watch = mouth;
                    out.target = track.id;
                    out.quality = 1.0f;
                    break;
                }
            }
        }
        if (out.valid)
        {
            return true;
        }
    }
    if (!PlanDoorAmbushNear(senses, them, out))
    {
        return false;
    }
    out.target = track.id;
    return true;
}

bool CreatureBrain::PlanDoorAmbushNear(const CreatureSenses& senses, const glm::vec3& them, AmbushPlan& out) const
{
    out = AmbushPlan{};
    if (senses.nav == nullptr)
    {
        return false;
    }
    float best = 0.0f;
    for (const DoorSense& door : senses.doors)
    {
        const glm::vec3 middle = (door.a + door.b) * 0.5f;
        const float away = Horizontal(middle, them);
        // A locked door is not a way out of anywhere
        if (door.locked || away > 16.0f)
        {
            continue;
        }
        const glm::vec3 along = Flat(door.b - door.a);
        const float half = Horizontal(door.a, door.b) * 0.5f;
        const glm::vec3 across{-along.z, 0.0f, along.x};
        const float theirSide = glm::dot(them - middle, across);
        if (std::abs(theirSide) < 0.6f)
        {
            continue; // standing in the doorway
        }
        const float sign = theirSide > 0.0f ? 1.0f : -1.0f;
        for (const float s : {1.0f, -1.0f})
        {
            // On the far side from them, flat against the wall beside the frame
            glm::vec3 spot;
            const glm::vec3 wanted = middle - across * sign * 0.75f + along * s * (half + 0.6f);
            if (!senses.nav->NearestPoint(wanted, 0.8f, spot, senses.tall) || Horizontal(spot, wanted) > 0.7f)
            {
                continue;
            }
            const bool theirSideToo = glm::dot(senses.position - middle, across) * theirSide > 0.0f;
            if (theirSideToo && Passes(senses.position, middle, them) < 3.0f)
            {
                continue;
            }
            const bool hidden = !senses.clearLine ||
                                !senses.clearLine(them + glm::vec3(0.0f, 1.6f, 0.0f), spot + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f));
            float score = hidden ? 1.0f : 0.15f;
            score *= 1.0f - 0.3f * away / 16.0f;
            score *= 0.8f + 0.2f * ShelterOf(senses, spot);
            // Near enough to get to before they move on
            score *= 1.0f - std::min(Horizontal(senses.position, spot) / 60.0f, 0.4f);
            if (score > best)
            {
                best = score;
                out.valid = true;
                out.kind = AmbushKind::Door;
                out.point = spot;
                out.watch = middle;
                out.door = door.index;
                out.quality = score;
            }
        }
    }
    return out.valid && out.quality > 0.2f;
}

bool CreatureBrain::PickFlankPoint(const CreatureSenses& senses, const glm::vec3& source, glm::vec3& out)
{
    if (senses.nav == nullptr)
    {
        return false;
    }
    const glm::vec3 direct = Flat(senses.position - source);
    float best = 0.0f;
    bool found = false;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    // Longer where there is little to choose from
    for (int i = 0; i < (found && best > 0.15f ? 32 : 96); ++i)
    {
        glm::vec3 candidate;
        if (!senses.nav->RandomPointNear(source, 15.0f, seed, candidate, senses.tall))
        {
            continue;
        }
        // On their floor
        const float distance = Horizontal(candidate, source);
        if (distance < 6.0f || distance > 14.0f || std::abs(candidate.y - source.y) > 1.5f)
        {
            continue;
        }
        // Whoever fired should not see it arrive
        const bool hidden = !senses.clearLine || !senses.clearLine(source + glm::vec3(0.0f, 1.5f, 0.0f),
                                                                   candidate + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f));
        float score = hidden ? 1.0f : 0.12f;
        if (glm::length(direct) > 0.5f)
        {
            const float along = glm::dot(direct, Flat(candidate - source));
            score *= 0.3f + 0.7f * std::sqrt(std::max(1.0f - along * along, 0.0f));
        }
        score *= 0.4f + 0.6f * ShelterOf(senses, candidate);
        score *= 1.0f - std::min(Horizontal(candidate, senses.position) / 50.0f, 0.6f);
        // Not reached by walking up to them first
        const float passes = Passes(senses.position, candidate, source);
        if (passes < 5.0f)
        {
            score *= 0.1f + 0.9f * passes / 5.0f;
        }
        // Near them by walking
        if (score > best)
        {
            std::vector<glm::vec3> corners;
            bool reached = false;
            senses.nav->FindPath(source, candidate, corners, &reached, nullptr, static_cast<uint16_t>(NavMesh::kAllJumps | senses.tall));
            float walk = 0.0f;
            for (size_t c = 1; c < corners.size(); ++c)
            {
                walk += glm::distance(corners[c - 1], corners[c]);
            }
            if (!reached || walk > distance * 1.7f + 4.0f)
            {
                continue;
            }
            best = score;
            out = candidate;
            found = true;
        }
    }
    return found && best > 0.15f;
}

bool CreatureBrain::PickVentPoint(const CreatureSenses& senses, const glm::vec3& near, float within, glm::vec3& out)
{
    if (senses.nav == nullptr || senses.crawl == 0)
    {
        return false;
    }
    std::vector<glm::vec3> mouths;
    for (const glm::vec3& mouth : senses.nav->CrawlMouths())
    {
        if (Horizontal(mouth, near) < within)
        {
            mouths.push_back(mouth);
        }
    }
    const uint16_t allowed = static_cast<uint16_t>(NavMesh::kCrawl | senses.tall);
    for (int tries = 0; tries < 8 && !mouths.empty(); ++tries)
    {
        const glm::vec3& mouth = mouths[static_cast<size_t>(m_random.Next() % mouths.size())];
        uint32_t seed = static_cast<uint32_t>(m_random.Next());
        glm::vec3 inside;
        if (senses.nav->RandomPointNear(mouth, 6.0f, seed, inside, allowed) && senses.nav->InCrawlspace(inside) &&
            Horizontal(inside, mouth) > 1.5f)
        {
            out = inside;
            return true;
        }
    }
    return false;
}

bool CreatureBrain::PickHidingSpot(const CreatureSenses& senses, const glm::vec3& awayFrom, glm::vec3& out)
{
    if (senses.nav == nullptr)
    {
        return false;
    }
    float best = 0.0f;
    bool found = false;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 24; ++i)
    {
        glm::vec3 candidate;
        if (!senses.nav->RandomPointNear(senses.position, 16.0f, seed, candidate, senses.tall))
        {
            continue;
        }
        const float distance = Horizontal(candidate, awayFrom);
        if (distance < 8.0f)
        {
            continue;
        }
        float score = SeenFrom(senses, candidate) ? 0.05f : 1.0f;
        // Up against something
        const float shelter = ShelterOf(senses, candidate);
        score *= 0.05f + 0.95f * shelter * shelter;
        if (TightCover(senses, candidate, awayFrom))
        {
            score *= 1.6f;
        }
        if (senses.lightAt)
        {
            score *= 1.1f - 0.5f * std::clamp(senses.lightAt(candidate + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        score *= 1.0f - std::min(Horizontal(candidate, senses.position) / 30.0f, 0.6f);
        if (Passes(senses.position, candidate, awayFrom) < 4.0f)
        {
            score *= 0.2f;
        }
        if (score > best)
        {
            best = score;
            out = candidate;
            found = true;
        }
    }
    return found && best > 0.1f;
}

std::string CreatureBrain::AmbushPlace(AmbushKind kind)
{
    return kind == AmbushKind::Bait ? "by what it left" : kind == AmbushKind::Crawlspace ? "at the crawlspace" : "by the door";
}

void CreatureBrain::ActDarken(const CreatureSenses& senses)
{
    const float now = senses.time;
    const CreatureSenses::Switch* goal = nullptr;
    for (const CreatureSenses::Switch& one : senses.switches)
    {
        const bool better = goal == nullptr || (one.people && !goal->people) || (one.people == goal->people && Horizontal(one.at, senses.position) < Horizontal(goal->at, senses.position));
        if (one.building == m_darkBuilding)
        {
            goal = &one;
            break;
        }
        if (one.on && m_darkBuilding < 0 && better)
        {
            goal = &one;
        }
    }
    if (goal == nullptr || (!goal->on && !m_putOut) || now - m_behaviorStarted > 45.0f)
    {
        Switch(m_target >= 0 ? Behavior::Stalk : Behavior::Roam, m_target, "no lights to put out", now);
        return;
    }
    m_darkBuilding = goal->building;
    if (m_atSwitchSince < 0.0f && (Horizontal(senses.position, goal->at) > 0.9f || std::abs(senses.position.y - goal->at.y) > 1.5f))
    {
        m_goal = "going to put the lights out";
        m_intent.move = true;
        m_intent.destination = goal->at;
        m_intent.speed = m_traits.walkSpeed * 1.5f;
        m_intent.crouch = 0.25f;
        return;
    }
    if (m_atSwitchSince < 0.0f)
    {
        m_atSwitchSince = now;
    }
    // A moment looking at it, then down on it
    m_goal = "at the switch";
    m_intent.face = true;
    m_intent.facePoint = goal->panel;
    m_intent.look = true;
    m_intent.lookAt = goal->panel;
    const float along = (now - m_atSwitchSince - 0.7f) / 0.8f;
    if (along > 0.0f)
    {
        m_intent.attack = AttackKind::Swipe;
        m_intent.attackPhase = std::min(along, 1.0f);
        m_intent.attackAt = goal->panel;
    }
    if (along >= 0.55f && !m_putOut)
    {
        m_putOut = true;
        m_intent.putOut = goal->building;
        Log(now, "puts the lights out");
    }
    if (along >= 1.0f)
    {
        Switch(m_target >= 0 ? Behavior::Stalk : Behavior::Roam, m_target, "the lights are out", now);
    }
}

bool CreatureBrain::PickLeaveSpot(const CreatureSenses& senses, const glm::vec3& them, glm::vec3& out)
{
    float best = 0.0f;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 60 && best < 0.7f && senses.nav != nullptr; ++i)
    {
        glm::vec3 at;
        if (!senses.nav->RandomPointNear(them, 18.0f, seed, at, senses.tall) || std::abs(at.y - them.y) > 2.0f)
        {
            continue;
        }
        const float away = Horizontal(at, them);
        if (away < 6.0f || away > 18.0f)
        {
            continue;
        }
        // Out in the open where it will be seen, but not seen being put there
        float score = (SeenFrom(senses, at) ? 0.05f : 1.0f) * (1.15f - 0.8f * ShelterOf(senses, at));
        if (senses.lightAt)
        {
            score *= 0.5f + 0.5f * std::clamp(senses.lightAt(at + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        if (Passes(senses.position, at, them) < 4.0f && Horizontal(senses.position, them) > 4.0f)
        {
            score *= 0.2f;
        }
        glm::vec3 wait;
        if (score > best && PickWaitSpot(senses, at, wait))
        {
            best = score;
            out = at;
        }
    }
    return best > 0.1f;
}

bool CreatureBrain::PickWaitSpot(const CreatureSenses& senses, const glm::vec3& by, glm::vec3& out)
{
    float best = 0.0f;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 14 && senses.nav != nullptr; ++i)
    {
        glm::vec3 at;
        if (!senses.nav->RandomPointNear(by, 8.0f, seed, at, senses.tall) || Horizontal(at, by) < 2.5f || Horizontal(at, by) > 8.0f || std::abs(at.y - by.y) > 1.0f)
        {
            continue;
        }
        // Round a corner from it, in the dark
        float score = (0.25f + 0.75f * ShelterOf(senses, at)) * (TightCover(senses, at, by) ? 1.0f : 0.3f);
        if (senses.lightAt)
        {
            score *= 1.1f - 0.6f * std::clamp(senses.lightAt(at + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        if (score > best)
        {
            best = score;
            out = at;
        }
    }
    return best > 0.12f;
}

bool CreatureBrain::PlayWith(const CreatureSenses& senses)
{
    const float now = senses.time;
    constexpr float kLight = 14.0f; // kilograms: any smaller could not lift much
    if (m_nextFancyAt < 0.0f)
    {
        m_nextFancyAt = now + m_random.Range(5.0f, 40.0f);
    }
    if (m_traits.curiosity < 0.4f || m_traits.mass < kLight || m_fatigue > 0.75f)
    {
        m_fancy = -1;
        m_intent.putDown = senses.carrying >= 0;
        return false;
    }
    if (senses.carrying >= 0)
    {
        // About with it for a while, until it tires of it
        if (!m_fancyTaken)
        {
            m_fancyTaken = true;
            m_fancyUntil = now + m_random.Range(15.0f, 60.0f);
            Log(now, "has picked something up, and goes about with it");
        }
        m_intent.keep = true;
        m_intent.putDown = now >= m_fancyUntil;
        return m_intent.putDown;
    }
    const auto done = [&](float least, float most)
    {
        m_fancy = -1;
        m_fancyTaken = false;
        m_nosedSince = -1.0f;
        m_nextFancyAt = now + m_random.Range(least, most);
        return false;
    };
    if (m_fancyTaken)
    {
        Log(now, "has put it down again");
        return done(90.0f, 240.0f);
    }
    if (m_fancy < 0)
    {
        if (now < m_nextFancyAt)
        {
            return false;
        }
        const CreatureSenses::Thing* nearest = nullptr;
        for (const CreatureSenses::Thing& one : senses.things)
        {
            if (Horizontal(one.at, senses.position) < 14.0f && HasWayTo(senses, one.at, true) &&
                (nearest == nullptr || Horizontal(one.at, senses.position) < Horizontal(nearest->at, senses.position)))
            {
                nearest = &one;
            }
        }
        if (nearest == nullptr)
        {
            m_nextFancyAt = now + 4.0f;
            return false;
        }
        m_fancy = nearest->index;
        m_nosedSince = -1.0f;
        m_fancyUntil = now + 25.0f;
        Log(now, "something lying there takes its fancy");
    }
    const auto thing = std::find_if(senses.things.begin(), senses.things.end(), [&](const CreatureSenses::Thing& one) { return one.index == m_fancy; });
    if (thing == senses.things.end() || now > m_fancyUntil)
    {
        return done(20.0f, 60.0f);
    }
    m_intent.look = true;
    m_intent.lookAt = thing->at;
    if (Horizontal(thing->at, senses.position) > 1.9f)
    {
        m_goal = "going to see what is lying there";
        m_intent.move = true;
        m_intent.destination = thing->at;
        m_intent.speed = m_traits.walkSpeed;
        return true;
    }
    // Its nose to it first, then taken or left
    if (m_nosedSince < 0.0f)
    {
        m_nosedSince = now;
        m_fancyUntil = now + 12.0f;
    }
    m_goal = "nosing at something";
    m_intent.face = true;
    m_intent.facePoint = thing->at;
    m_intent.crouch = 0.6f;
    if (now - m_nosedSince > 2.5f)
    {
        if (static_cast<float>(static_cast<uint32_t>(m_fancy) * 37u % 100u) * 0.01f > m_traits.curiosity)
        {
            return done(30.0f, 90.0f);
        }
        m_goal = "picking something up";
        m_intent.take = m_fancy;
        m_intent.keep = true;
    }
    return true;
}

void CreatureBrain::ActBait(const CreatureSenses& senses)
{
    const float now = senses.time;
    m_intent.keep = true;
    Track* track = FindTrack(m_target);
    const auto giveUp = [&](const char* why)
    {
        m_intent.putDown = senses.carrying >= 0;
        Switch(m_target >= 0 ? Behavior::Stalk : Behavior::Roam, m_target, why, now);
    };
    if (track == nullptr || now - m_behaviorStarted > 75.0f)
    {
        giveUp("nobody to leave it for");
        return;
    }
    if (senses.carrying < 0 && !m_laying)
    {
        const CreatureSenses::Thing* thing = nullptr;
        for (const CreatureSenses::Thing& one : senses.things)
        {
            if (one.index == m_fetching)
            {
                thing = &one;
                break;
            }
            if (m_fetching < 0 && HasWayTo(senses, one.at, true) && !SeenFrom(senses, one.at) &&
                (thing == nullptr || Horizontal(one.at, senses.position) < Horizontal(thing->at, senses.position)))
            {
                thing = &one;
            }
        }
        if (thing == nullptr)
        {
            giveUp("nothing to leave for them");
            return;
        }
        m_fetching = thing->index;
        m_goal = "fetching something to leave for " + track->name;
        if (Horizontal(senses.position, thing->at) > 1.3f)
        {
            m_intent.move = true;
            m_intent.destination = thing->at;
            m_intent.speed = m_traits.walkSpeed * 1.4f;
            return;
        }
        m_intent.look = true;
        m_intent.lookAt = thing->at;
        m_intent.crouch = 0.8f;
        m_intent.take = thing->index;
        return;
    }
    const glm::vec3 them = track->lastKnown;
    if (!m_haveLeaveSpot)
    {
        m_haveLeaveSpot = PickLeaveSpot(senses, them, m_leaveSpot);
        if (!m_haveLeaveSpot)
        {
            giveUp("nowhere to leave it");
            return;
        }
        Log(now, Format("has something in its mouth, to leave %.0f m from ", Horizontal(m_leaveSpot, them)) + track->name);
    }
    if (!m_laying && Horizontal(senses.position, m_leaveSpot) > 0.8f)
    {
        m_goal = "carrying something to where " + track->name + " will find it";
        m_intent.move = true;
        m_intent.destination = m_leaveSpot;
        m_intent.speed = m_traits.walkSpeed * 1.3f;
        m_intent.crouch = 0.3f;
        return;
    }
    m_intent.crouch = 0.8f;
    m_laying = true;
    if (senses.carrying >= 0)
    {
        m_goal = "putting it down";
        m_intent.putDown = true;
        return;
    }
    AmbushPlan plan;
    plan.kind = AmbushKind::Bait;
    plan.watch = m_leaveSpot;
    plan.target = track->id;
    plan.quality = 1.0f;
    plan.plannedAt = now;
    plan.valid = PickWaitSpot(senses, m_leaveSpot, plan.point);
    if (!plan.valid)
    {
        giveUp("nowhere to wait by it");
        return;
    }
    Switch(Behavior::Ambush, track->id, "leaves it there and waits", now);
    m_ambush = plan;
    m_ambushArrived = false;
    m_committedUntil = now + 6.0f;
}

void CreatureBrain::ActAmbush(const CreatureSenses& senses, float dt)
{
    (void)dt;
    const float now = senses.time;
    Track* track = m_ambush.target >= 0 ? FindTrack(m_ambush.target) : nullptr;
    const std::string who = track != nullptr ? track->name : std::string("whoever comes");
    if (!m_ambush.valid)
    {
        Switch(Behavior::Roam, -1, "nowhere to wait", now);
        return;
    }
    if (!m_ambushArrived)
    {
        if (Horizontal(senses.position, m_ambush.point) < 0.7f)
        {
            m_ambushArrived = true;
            m_ambushSince = now;
            Log(now, "lies in wait " + AmbushPlace(m_ambush.kind) + " for " + who);
        }
        else
        {
            const bool seen = SeenFrom(senses, senses.position);
            m_goal = (m_ambush.kind == AmbushKind::Crawlspace ? "going round to where " : "getting ahead of ") + who;
            m_intent.move = true;
            m_intent.destination = m_ambush.point;
            const bool close = Horizontal(senses.position, m_ambush.watch) < 10.0f;
            m_intent.speed = seen || !close ? m_traits.runSpeed * 0.8f : m_traits.walkSpeed * 1.3f;
            m_intent.crouch = close ? 0.6f : 0.0f;
            return;
        }
    }
    // Found out where it waits
    for (const Track& other : m_tracks)
    {
        const SensedPlayer* player = FindPlayer(senses, other.id);
        if (player == nullptr || !player->alive || player->hidden || (!other.inView && !(other.watching && m_ambush.kind != AmbushKind::Crawlspace)))
        {
            continue;
        }
        const float apart = Horizontal(senses.position, player->feet);
        if (other.inView && apart < std::max(m_traits.strikeReach * 2.2f, 3.0f))
        {
            m_ambush.valid = false;
            m_intent.climb = false;
            Switch(Behavior::Attack, other.id, "springs out of its wait at " + other.name, now);
            m_committedUntil = now + 1.2f;
            return;
        }
        if (other.watching && apart < 16.0f && now - m_ambushSince > 0.8f)
        {
            m_ambush.valid = false;
            m_intent.climb = false;
            if (m_traits.aggression > 0.5f && m_traits.temperament != Temperament::Timid)
            {
                Switch(Behavior::Hunt, other.id, "seen where it waits: goes for " + other.name, now);
                m_committedUntil = now + 1.5f;
            }
            else
            {
                Switch(Behavior::Retreat, -1, "seen where it waits: slips away from " + other.name, now);
                m_backOffUntil = now + m_random.Range(8.0f, 14.0f);
            }
            return;
        }
    }
    // Waiting: low, still, facing the way they will come
    m_goal = "waiting " + AmbushPlace(m_ambush.kind) + " for " + who;
    m_intent.crouch = 1.0f;
    m_intent.face = true;
    m_intent.facePoint = m_ambush.watch;
    // Not frozen on the doorway the whole time
    if (now >= m_nextGlanceAt)
    {
        m_glanceSide = m_random.Unit() < 0.5f ? -1.0f : 1.0f;
        m_glanceUntil = now + 1.5f;
        m_nextGlanceAt = now + m_random.Range(4.0f, 7.0f);
    }
    if (now < m_glanceUntil)
    {
        const glm::vec3 toWatch = m_ambush.watch - senses.position;
        const glm::vec3 turned = glm::angleAxis(1.15f * m_glanceSide, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(toWatch.x, 0.0f, toWatch.z);
        m_intent.facePoint = senses.position + turned;
    }
    m_intent.look = true;
    m_intent.lookAt = m_intent.facePoint + glm::vec3(0.0f, 0.8f, 0.0f);
    // One that climbs waits overhead, where nobody looks
    if (m_traits.climbs && senses.ceilingAt)
    {
        const float ceiling = senses.ceilingAt(senses.position);
        m_intent.climb = ceiling > 2.2f && ceiling < 4.8f;
    }
    // Longer for a patient one, and never for ever
    const float patience = Tuning().ambushPatience + Tuning().ambushPatienceRange * m_traits.patience;
    const bool movedOn = track != nullptr && !track->visible && track->confidence > 0.3f &&
                         Horizontal(track->lastKnown, m_ambush.watch) > 26.0f;
    if (now - m_ambushSince > patience || movedOn)
    {
        Log(now, movedOn ? who + " went somewhere else" : "gives up waiting for " + who);
        if (track != nullptr)
        {
            track->confidence = std::min(track->confidence, 0.5f);
        }
        m_ambush.valid = false;
        m_intent.climb = false;
        Switch(track != nullptr ? Behavior::Search : Behavior::Roam, track != nullptr ? track->id : -1,
               "the wait came to nothing", now);
    }
}

void CreatureBrain::ListenTo(int player, float now)
{
    if (std::find(m_voicesHeard.begin(), m_voicesHeard.end(), player) != m_voicesHeard.end())
    {
        return;
    }
    m_voicesHeard.push_back(player);
    if (m_traits.Mimics())
    {
        Log(now, "listens to somebody talking");
    }
}

int CreatureBrain::AnyVoice(const CreatureSenses& senses)
{
    std::vector<int> known;
    for (const int player : senses.voices)
    {
        if (std::find(m_voicesHeard.begin(), m_voicesHeard.end(), player) != m_voicesHeard.end() ||
            std::find(senses.overheard.begin(), senses.overheard.end(), player) != senses.overheard.end())
        {
            known.push_back(player);
        }
    }
    return known.empty() ? -1 : known[m_random.Next() % known.size()];
}

int CreatureBrain::VoiceFor(const CreatureSenses& senses, int target) const
{
    const auto usable = [&](int player)
    {
        const bool heard = std::find(m_voicesHeard.begin(), m_voicesHeard.end(), player) != m_voicesHeard.end() ||
                           std::find(senses.overheard.begin(), senses.overheard.end(), player) != senses.overheard.end();
        return heard && std::find(senses.voices.begin(), senses.voices.end(), player) != senses.voices.end();
    };
    const SensedPlayer* them = FindPlayer(senses, target);
    // A friend of theirs, best of all one who is not beside them
    int best = -1;
    float furthest = -1.0f;
    for (const SensedPlayer& player : senses.players)
    {
        if (player.id == target || !usable(player.id))
        {
            continue;
        }
        const float away = them != nullptr ? Horizontal(player.feet, them->feet) : 10.0f;
        if (away > furthest)
        {
            furthest = away;
            best = player.id;
        }
    }
    if (best >= 0)
    {
        return best;
    }
    // Alone, or only ever heard them
    return usable(target) ? target : -1;
}

bool CreatureBrain::PickLureSpot(const CreatureSenses& senses, const glm::vec3& them, glm::vec3& out)
{
    if (senses.nav == nullptr)
    {
        return false;
    }
    float best = 0.0f;
    bool found = false;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 28; ++i)
    {
        glm::vec3 candidate;
        if (!senses.nav->RandomPointNear(them, 15.0f, seed, candidate, senses.tall))
        {
            continue;
        }
        const float distance = Horizontal(candidate, them);
        if (distance < 6.0f || distance > 15.0f)
        {
            continue;
        }
        // Heard, not seen
        float score = SeenFrom(senses, candidate) ? 0.05f : 1.0f;
        score *= 0.3f + 0.7f * ShelterOf(senses, candidate);
        if (TightCover(senses, candidate, them))
        {
            score *= 1.4f;
        }
        if (senses.lightAt)
        {
            score *= 1.1f - 0.5f * std::clamp(senses.lightAt(candidate + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        score *= 1.0f - std::min(Horizontal(candidate, senses.position) / 45.0f, 0.6f);
        if (Passes(senses.position, candidate, them) < 4.0f && Horizontal(senses.position, them) > 4.0f)
        {
            score *= 0.2f;
        }
        if (score > best)
        {
            best = score;
            out = candidate;
            found = true;
        }
    }
    return found && best > 0.15f;
}

void CreatureBrain::ActLure(const CreatureSenses& senses, float dt)
{
    (void)dt;
    const float now = senses.time;
    Track* track = FindTrack(m_target);
    const SensedPlayer* player = FindPlayer(senses, m_target);
    if (track == nullptr || player == nullptr)
    {
        Switch(Behavior::Roam, -1, "nobody to lure", now);
        return;
    }
    const glm::vec3 them = track->visible ? player->feet : track->lastKnown;
    if (m_lureVoice < 0)
    {
        m_lureVoice = VoiceFor(senses, m_target);
        if (m_lureVoice < 0)
        {
            Switch(Behavior::Stalk, m_target, "has no voice to use", now);
            return;
        }
    }
    if (!m_haveLureSpot)
    {
        m_haveLureSpot = PickLureSpot(senses, them, m_lureSpot);
        if (!m_haveLureSpot)
        {
            Switch(Behavior::Stalk, m_target, "nowhere to call from", now);
            return;
        }
        Log(now, Format("goes somewhere out of sight %.0f m from ", Horizontal(m_lureSpot, them)) + track->name + " to call");
        m_nextMimicAt = now;
    }
    if (Horizontal(senses.position, m_lureSpot) > 0.8f)
    {
        m_goal = "creeping somewhere to call " + track->name + " from";
        m_intent.move = true;
        m_intent.destination = m_lureSpot;
        const bool close = Horizontal(senses.position, them) < 16.0f;
        m_intent.speed = close ? m_traits.walkSpeed * 1.3f : m_traits.runSpeed * 0.8f;
        m_intent.crouch = close ? 0.8f : 0.2f;
        return;
    }
    // There: low, still, facing the way they will come, and every so often
    m_goal = "calling " + track->name + " in a voice they know";
    m_intent.crouch = 1.0f;
    m_intent.face = true;
    m_intent.facePoint = them;
    if (m_traits.climbs && senses.ceilingAt)
    {
        const float ceiling = senses.ceilingAt(senses.position);
        m_intent.climb = ceiling > 2.2f && ceiling < 4.8f;
    }
    if (now >= m_nextMimicAt && m_lureSpoken < 2)
    {
        m_intent.mimic = m_lureVoice;
        ++m_lureSpoken;
        m_nextMimicAt = now + m_random.Range(11.0f, 22.0f);
        Log(now, "speaks in " + (m_lureVoice == m_target ? track->name + "'s own voice" : std::string("a friend's voice")));
    }
    // Twice, and a while to see whether anybody comes
    if (m_lureSpoken >= 2 && now >= m_nextMimicAt + 6.0f)
    {
        Switch(Behavior::Stalk, m_target, "nobody came", now);
    }
}

void CreatureBrain::ActFlank(const CreatureSenses& senses, float dt)
{
    (void)dt;
    const float now = senses.time;
    if (m_interest.resolved)
    {
        Switch(Behavior::Roam, -1, "nothing left to look into", now);
        return;
    }
    const glm::vec3 source = m_interest.position;
    // The shooting has moved
    if (m_flankStage > 0 && Horizontal(source, m_flankSource) > 7.0f)
    {
        m_flankStage = 0;
    }
    const float fromSource = Horizontal(senses.position, source);
    m_intent.look = true;
    m_intent.lookAt = source + glm::vec3(0.0f, 1.0f, 0.0f);
    switch (m_flankStage)
    {
    case 0:
        m_flankSource = source;
        m_flankHeard = m_interest.time;
        if (PickFlankPoint(senses, source, m_flankPoint))
        {
            m_flankStage = 1;
            Log(now, Format("goes round to the shooting, %.0f m off to the side of it", Horizontal(m_flankPoint, source)));
        }
        else
        {
            m_flankStage = 3;
            Log(now, "no way round to the shooting; goes in carefully");
        }
        break;

    case 1:
        m_goal = "going round to the " + m_interest.what + ", out of sight of it";
        if (Horizontal(senses.position, m_flankPoint) < 1.0f)
        {
            m_flankStage = 2;
            m_flankUntil = now + 2.0f + 3.5f * m_traits.patience + (m_traits.stealth > 0.55f ? 3.0f * m_traits.patience : 0.0f);
            m_lookBaseSet = false;
            Log(now, "stops to listen");
            break;
        }
        m_intent.move = true;
        m_intent.destination = m_flankPoint;
        m_intent.speed = fromSource > 18.0f ? m_traits.runSpeed * 0.8f : m_traits.walkSpeed * 1.4f;
        m_intent.crouch = fromSource < 18.0f ? 0.7f : 0.1f;
        break;

    case 2:
    {
        m_goal = "listening, out of sight of the " + m_interest.what;
        m_intent.crouch = 0.85f;
        // More shooting
        if (m_interest.time > m_flankHeard + 0.1f)
        {
            m_flankHeard = m_interest.time;
            m_flankUntil = std::min(std::max(m_flankUntil, now + 3.0f), now + 12.0f);
        }
        if (now < m_flankUntil)
        {
            break;
        }
        m_flankStage = 3;
        Log(now, "goes in");
        break;
    }

    case 3:
        m_goal = "creeping in to where the " + m_interest.what + " was";
        if (fromSource < 1.4f)
        {
            m_flankStage = 4;
            m_flankUntil = now + 3.0f;
            m_lookBaseSet = false;
            break;
        }
        m_intent.move = true;
        m_intent.destination = source;
        m_intent.speed = m_traits.walkSpeed * 1.15f;
        m_intent.crouch = 0.75f;
        break;

    default:
    {
        m_goal = "looking around where the shooting was";
        m_intent.look = false;
        // The same look round as anywhere else it arrives
        if (!m_lookBaseSet)
        {
            m_lookBase = glm::length(senses.forward) > 1e-4f ? senses.forward : glm::vec3(0.0f, 0.0f, -1.0f);
            m_lookBaseSet = true;
        }
        const float angle = std::sin((now - m_flankUntil) * 1.1f) * 1.15f;
        m_intent.look = true;
        m_intent.lookAt = senses.eye + glm::vec3(m_lookBase.x * std::cos(angle) - m_lookBase.z * std::sin(angle), -0.15f,
                                                 m_lookBase.x * std::sin(angle) + m_lookBase.z * std::cos(angle)) *
                                           4.0f;
        if (now >= m_flankUntil)
        {
            m_interest.resolved = true;
            m_interest.strength = 0.0f;
            Log(now, "found nobody where the shooting was");
        }
        break;
    }
    }
}

} // namespace pred
