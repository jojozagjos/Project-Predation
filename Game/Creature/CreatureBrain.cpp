#include "Game/Creature/CreatureBrain.h"
#include "Game/Creature/TacticLearner.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Navigation/NavMesh.h"

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace pred
{
namespace
{
constexpr float kPerceiveInterval = 1.0f / 15.0f;
constexpr float kDecideInterval = 1.0f / 10.0f;

// Striking

// How long each blow takes from start to finish, and how far through it lands
struct AttackTiming
{
    float duration;
    float lands;
};
AttackTiming TimingOf(AttackKind kind)
{
    switch (kind)
    {
    case AttackKind::Swipe:
        return {0.55f, 0.45f};
    case AttackKind::Bite:
        return {0.62f, 0.5f};
    case AttackKind::Lunge:
        return {0.95f, 0.55f};
    case AttackKind::Grab:
        return {0.6f, 0.5f};
    case AttackKind::None:
        break;
    }
    return {0.5f, 0.5f};
}

// A decision already being carried out needs this much of a lead to be abandoned

constexpr size_t kTimelineLength = 64;
// How much further than its reach a leap takes it, and the fastest one
constexpr float kLeapPast = 3.2f;
constexpr float kLeapSpeed = 14.0f;
constexpr float kHeardMemorySeconds = 12.0f;

// Across the floor, whatever the difference in height of a block or a crouch
float Horizontal(const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 d = b - a;
    const float flat = std::sqrt(d.x * d.x + d.z * d.z);
    const float rise = std::abs(d.y);
    return rise > 2.8f ? flat + rise * 2.0f : flat;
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

glm::vec3 Flat(const glm::vec3& v)
{
    const glm::vec3 flat{v.x, 0.0f, v.z};
    const float length = glm::length(flat);
    return length > 1e-4f ? flat / length : glm::vec3(0.0f);
}

// What it was, with "the"
std::string The(const std::string& what)
{
    return "the " + (what.rfind("a ", 0) == 0 ? what.substr(2) : what);
}

std::string Format(const char* pattern, float a, float b = 0.0f)
{
    char line[160];
    std::snprintf(line, sizeof(line), pattern, a, b);
    return line;
}

} // namespace

const char* AttackKindName(AttackKind kind)
{
    switch (kind)
    {
    case AttackKind::None:
        return "none";
    case AttackKind::Swipe:
        return "swipe";
    case AttackKind::Bite:
        return "bite";
    case AttackKind::Lunge:
        return "lunge";
    case AttackKind::Grab:
        return "grab";
    }
    return "?";
}

const char* BehaviorName(Behavior behavior)
{
    switch (behavior)
    {
    case Behavior::Roam:
        return "Roam";
    case Behavior::Investigate:
        return "Investigate";
    case Behavior::Hunt:
        return "Hunt";
    case Behavior::Attack:
        return "Attack";
    case Behavior::Retreat:
        return "Retreat";
    case Behavior::Stalk:
        return "Stalk";
    case Behavior::PlayDead:
        return "PlayDead";
    case Behavior::Search:
        return "Search";
    case Behavior::Observe:
        return "Observe";
    case Behavior::Drag:
        return "Drag";
    case Behavior::Avoid:
        return "Avoid";
    case Behavior::Warn:
        return "Warn";
    case Behavior::Ambush:
        return "Ambush";
    case Behavior::Flank:
        return "Flank";
    case Behavior::Lure:
        return "Lure";
    case Behavior::Feed:
        return "Feed";
    case Behavior::Darken:
        return "Darken";
    case Behavior::Bait:
        return "Bait";
    }
    return "?";
}

CreatureBrain::CreatureBrain(const CreatureTraits& traits)
    : m_traits(traits), m_random(static_cast<uint64_t>(traits.seed) * 0x2545F4914F6CDD1Dull + 1u)
{
    m_goal = "wandering";
}

void CreatureBrain::Log(float time, std::string what)
{
    m_timeline.push_back({time, std::move(what)});
    while (m_timeline.size() > kTimelineLength)
    {
        m_timeline.pop_front();
    }
}

Behavior CreatureBrain::RecentTactic(float time) const
{
    if (TacticLearner::Of(m_behavior) != TacticLearner::Count)
    {
        return m_behavior;
    }
    if (time - m_leftAt < 4.0f && TacticLearner::Of(m_leftBehavior) != TacticLearner::Count)
    {
        return m_leftBehavior;
    }
    return Behavior::Roam;
}

const CreatureBrain::OnScreen* CreatureBrain::ScreenOf(int id) const
{
    for (const OnScreen& screen : m_screens)
    {
        if (screen.id == id)
        {
            return &screen;
        }
    }
    return nullptr;
}

bool CreatureBrain::Faced(const SensedPlayer& player, const glm::vec3& body, OnScreen& screen) const
{
    if (!player.alive || player.hidden || glm::length(player.forward) < 1e-4f)
    {
        return false;
    }
    const glm::vec3 eye = player.feet + glm::vec3(0.0f, player.height * 0.93f, 0.0f);
    const glm::vec3 toMe = body - eye;
    const float distance = glm::length(toMe);
    if (distance < 1e-3f || distance > 90.0f)
    {
        return false;
    }
    const glm::vec3 ahead = glm::normalize(player.forward);
    glm::vec3 right = glm::cross(ahead, glm::vec3(0.0f, 1.0f, 0.0f));
    right = glm::length(right) > 1e-3f ? glm::normalize(right) : glm::vec3(1.0f, 0.0f, 0.0f);
    const float in = glm::dot(toMe, ahead);
    // Its own size, seen from there
    const float wide = std::atan(0.6f / distance);
    const float across = std::abs(std::atan2(glm::dot(toMe, right), in));
    const float up = std::abs(std::atan2(glm::dot(toMe, glm::cross(right, ahead)), in));
    if (in <= 0.0f || across > player.halfAcross + wide || up > player.halfUp + wide)
    {
        return false;
    }
    screen.id = player.id;
    screen.off = std::clamp(std::max(across / player.halfAcross, up / player.halfUp), 0.0f, 1.0f);
    screen.distance = distance;
    return true;
}

void CreatureBrain::FindScreens(const CreatureSenses& senses)
{
    const bool before = !m_screens.empty();
    m_screens.clear();
    const glm::vec3 body = senses.onCeiling ? senses.eye : senses.position + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f);
    for (const SensedPlayer& player : senses.players)
    {
        OnScreen screen;
        if (!Faced(player, body, screen))
        {
            continue;
        }
        const glm::vec3 eye = player.feet + glm::vec3(0.0f, player.height * 0.93f, 0.0f);
        if (senses.clearLine && !senses.clearLine(eye, body) && !senses.clearLine(eye, senses.eye))
        {
            continue;
        }
        m_screens.push_back(screen);
    }
    if (before != !m_screens.empty())
    {
        m_screensSince = senses.time;
    }
}

bool CreatureBrain::PickNearPeople(const CreatureSenses& senses, glm::vec3& out)
{
    const float gap = Horizontal(senses.drawnTo, senses.position);
    if (senses.nav == nullptr || gap < 1.0f)
    {
        return false;
    }
    const glm::vec3 back = Flat(senses.position - senses.drawnTo) / gap;
    // A long way off, a leg of it at a time
    const bool far = gap > 90.0f;
    const glm::vec3 eye = senses.drawnTo + glm::vec3(0.0f, 1.6f, 0.0f);
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    bool found = false;
    for (int tries = 0; tries < 14; ++tries)
    {
        const float turn = m_random.Range(-1.1f, 1.1f) * (far ? 0.4f : 1.0f);
        const glm::vec3 way{back.x * std::cos(turn) - back.z * std::sin(turn), 0.0f, back.x * std::sin(turn) + back.z * std::cos(turn)};
        const glm::vec3 around = senses.drawnTo + way * (far ? gap - 50.0f : m_random.Range(20.0f, 32.0f));
        glm::vec3 point;
        if (!senses.nav->RandomPointNear(around, 9.0f, seed, point, senses.tall) || Horizontal(point, senses.drawnTo) < 14.0f)
        {
            continue;
        }
        out = point;
        found = true;
        if (far || !senses.clearLine || !senses.clearLine(eye, point + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f)))
        {
            break;
        }
    }
    return found;
}

bool CreatureBrain::PickPlaceOfInterest(const CreatureSenses& senses, glm::vec3& out)
{
    // Somewhere that means something to a hunting animal
    if (senses.nav == nullptr)
    {
        return false;
    }
    struct Place
    {
        glm::vec3 at;
        glm::vec3 watch;
        const char* what;
    };
    std::vector<Place> places;
    for (const DoorSense& door : senses.doors)
    {
        const glm::vec3 middle = (door.a + door.b) * 0.5f;
        places.push_back({middle, middle, "a doorway"});
    }
    for (const glm::vec3& mouth : senses.nav->CrawlMouths())
    {
        // A way into the vents, in a building, under its ceiling
        const float above = senses.ceilingAt ? senses.ceilingAt(mouth) : 0.0f;
        if (above > 1.9f && above < 6.0f)
        {
            places.push_back({mouth, mouth, "the mouth of a crawlspace"});
        }
    }
    if (HidingHabit() > 0.2f || m_traits.curiosity > 0.6f)
    {
        for (const HidingPlace& place : senses.hidingPlaces)
        {
            places.push_back({place.front, place.inside, "a locker"});
        }
    }
    // Near enough to be a walk
    std::vector<const Place*> near;
    for (const Place& place : places)
    {
        const float away = Horizontal(place.at, senses.position);
        if (away > 3.0f && away < 26.0f)
        {
            near.push_back(&place);
        }
    }
    if (near.empty())
    {
        return false;
    }
    const Place& chosen = *near[static_cast<size_t>(m_random.Unit() * static_cast<float>(near.size())) % near.size()];
    // Standing off it a little, facing it
    glm::vec3 stand = chosen.at;
    const glm::vec3 back = Flat(senses.position - chosen.at);
    if (glm::length(back) > 1e-3f)
    {
        stand += glm::normalize(back) * 1.6f;
    }
    if (!senses.nav->NearestPoint(stand, 2.0f, out, senses.tall))
    {
        return false;
    }
    m_watchPoint = chosen.watch;
    m_roamWhy = chosen.what;
    return true;
}

void CreatureBrain::StartPastime(const CreatureSenses& senses, float now)
{
    m_lookBaseSet = false;
    const bool somewhere = std::string(m_roamWhy) != "somewhere";
    const float dark = senses.lightAt ? 1.0f - std::clamp(senses.lightAt(senses.position + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f) : 0.5f;
    const float listen = 0.25f + 0.5f * m_traits.hearing / 1.6f;
    const float sniff = 0.3f + 0.4f * m_traits.curiosity;
    // Not straight after it has had somebody and lost them
    const bool restless = std::any_of(m_tracks.begin(), m_tracks.end(),
                                      [&](const Track& track) { return track.lastSeen >= 0.0f && now - track.lastSeen < 90.0f; });
    const float rest = restless ? 0.0f : (0.1f + 0.4f * m_traits.patience) * (0.3f + dark);
    const float watch = somewhere ? (0.6f + 0.6f * m_traits.patience) * (m_traits.Has(Quirk::Watcher) ? 2.5f : 1.0f) : 0.0f;
    const float look = 0.35f;
    float roll = m_random.Unit() * (listen + sniff + rest + watch + look);
    if ((roll -= watch) < 0.0f)
    {
        m_pastime = Pastime::Watch;
        m_pauseUntil = now + m_random.Range(3.0f, 6.0f + 7.0f * m_traits.patience);
    }
    else if ((roll -= rest) < 0.0f)
    {
        m_pastime = Pastime::Rest;
        m_pauseUntil = now + m_random.Range(6.0f, 10.0f + 12.0f * m_traits.patience);
    }
    else if ((roll -= listen) < 0.0f)
    {
        m_pastime = Pastime::Listen;
        m_pauseUntil = now + m_random.Range(2.5f, 6.0f);
    }
    else if ((roll -= sniff) < 0.0f)
    {
        m_pastime = Pastime::Sniff;
        m_pauseUntil = now + m_random.Range(2.0f, 4.5f);
    }
    else
    {
        m_pastime = Pastime::LookAround;
        m_pauseUntil = now + m_random.Range(1.5f, 3.5f);
    }
    m_lookAroundUntil = m_pauseUntil;
}

bool CreatureBrain::TargetKnownAt(glm::vec3& out) const
{
    for (const Track& track : m_tracks)
    {
        if (track.id == m_target && track.confidence > 0.3f)
        {
            out = track.lastKnown;
            return true;
        }
    }
    return false;
}

CreatureBrain::Track* CreatureBrain::FindTrack(int id)
{
    for (Track& track : m_tracks)
    {
        if (track.id == id)
        {
            return &track;
        }
    }
    return nullptr;
}

CreatureBrain::Track& CreatureBrain::TrackFor(const SensedPlayer& player)
{
    if (Track* found = FindTrack(player.id))
    {
        found->name = player.name;
        return *found;
    }
    Track fresh;
    fresh.id = player.id;
    fresh.name = player.name;
    fresh.lastKnown = player.feet;
    m_tracks.push_back(fresh);
    return m_tracks.back();
}

const SensedPlayer* CreatureBrain::FindPlayer(const CreatureSenses& senses, int id) const
{
    for (const SensedPlayer& player : senses.players)
    {
        if (player.id == id)
        {
            return &player;
        }
    }
    return nullptr;
}

void CreatureBrain::OnDamaged(float amount, int byPlayer, const glm::vec3& from, float time, float maxHealth)
{
    WakeUp(time, "hurt");
    if (m_dead)
    {
        return;
    }
    m_lastHurt = time;
    if (m_behavior == Behavior::PlayDead)
    {
        m_hurtWhileDown = true;
        ++m_downHits;
        m_downDamage += amount / std::max(maxHealth, 1.0f);
        m_downHurtBy = byPlayer;
    }
    const float scale = 160.0f / std::max(maxHealth, 1.0f);
    m_state.pain = std::min(m_state.pain + amount * scale / 60.0f, 2.0f);
    // Frightened by it at once, for what it decides now
    m_state.fear = std::max(m_state.fear, std::clamp(m_state.pain * (0.4f + m_traits.fear), 0.0f, 1.0f));
    m_state.arousal = std::min(m_state.arousal + 0.5f, 1.0f);
    m_threat = from;
    // Shot by somebody it had not even noticed
    if (byPlayer >= 0 && FindTrack(byPlayer) == nullptr)
    {
        Track fresh;
        fresh.id = byPlayer;
        fresh.name = "whoever shot it";
        fresh.lastKnown = from;
        m_tracks.push_back(fresh);
    }
    if (Track* track = FindTrack(byPlayer))
    {
        track->harm += amount * scale / 100.0f;
        track->provokedAt = time;
        track->confidence = 1.0f;
        track->lastKnown = from;
        ResolveInterestNear(from);
    }
    Log(time, Format("hurt for %.0f", amount) +
                  (FindTrack(byPlayer) != nullptr ? " by " + FindTrack(byPlayer)->name : ""));
    // Lit up and then shot, twice over
    if (time - m_lastLitAt < 2.0f && byPlayer >= 0 && !m_litCounted)
    {
        m_litCounted = true;
        if (++m_litThenShot >= 2 && !m_lightShy)
        {
            m_lightShy = true;
            Log(time, "has learnt that the light comes before the shooting");
        }
    }
    // Shot in one encounter after another, it learns
    if (byPlayer >= 0)
    {
        if (time - m_lastShotAt > 30.0f)
        {
            ++m_timesShot;
            if (m_timesShot >= 3 && !m_wary)
            {
                m_wary = true;
                Log(time, "has learnt to be careful of them");
            }
        }
        m_underFire = m_underFire * std::exp(-(time - m_lastShotAt) * 0.4f) + amount / std::max(maxHealth, 1.0f);
        m_lastShotAt = time;
    }

    m_shotAt = time;
    m_shotDuring = m_behavior;
    m_shotBy = byPlayer;
    m_decideTimer = 1.0f;
    const bool toCover = m_behavior == Behavior::Retreat && time - m_tookCoverAt < 8.0f;
    // Not once it is as badly hurt as that
    const bool hurtBadly = m_state.pain > 1.0f || amount > maxHealth * 0.2f;
    if (time < m_chargeUntil && m_behavior == Behavior::Hunt && !hurtBadly)
    {
        m_chargeUntil = std::clamp(time + 2.2f, m_chargeUntil, m_chargeFrom + 8.0f);
    }
    if (Track* track = FindTrack(byPlayer); track != nullptr && !hurtBadly && time > std::max(m_chargeUntil, m_boltUntil) + 5.0f && m_attack == AttackKind::None && m_holding < 0 &&
                                            m_behavior != Behavior::PlayDead && m_behavior != Behavior::Retreat && m_behavior != Behavior::Drag)
    {
        const bool nerve = m_traits.temperament != Temperament::Timid && m_traits.aggression + (m_traits.Has(Quirk::Vengeful) ? 0.4f : 0.0f) > m_traits.fear * (m_traits.large ? 0.35f : 0.7f);
        const bool canGetTo = track->noWaySince < 0.0f && time > track->stuckUntil && glm::distance(from, m_lastPosition) < 5.0f + m_traits.runSpeed * 2.2f;
        if (nerve && canGetTo)
        {
            m_chargeFrom = time;
            m_chargeUntil = time + 3.4f;
            track->hostile = true;
            if (m_behavior != Behavior::Hunt)
            {
                Switch(Behavior::Hunt, byPlayer, "shot; goes straight for " + track->name, time);
            }
        }
        else if (!nerve)
        {
            m_boltUntil = time + 3.4f;
            m_brokeOffAt = time;
            m_haveFleePoint = false;
            Switch(Behavior::Retreat, -1, "shot; bolts", time);
            m_comeBackFor = m_traits.temperament != Temperament::Timid ? byPlayer : -1;
        }
    }
    const bool decided = time < std::max(m_chargeUntil, m_boltUntil);
    if (m_attack == AttackKind::None && !toCover)
    {
        m_committedUntil = std::min(m_committedUntil, time);
    }
    if (m_behavior == Behavior::Stalk || m_behavior == Behavior::Ambush || m_behavior == Behavior::Lure)
    {
        m_haveStalkPoint = false;
        m_peeking = false;
    }
    if (m_behavior == Behavior::Feed)
    {
        m_fedUntil = time + 20.0f;
    }
    // Shot while it runs
    if (m_behavior == Behavior::Retreat)
    {
        m_haveFleePoint = false;
        if (time - m_firstRunningHit > 4.0f)
        {
            m_firstRunningHit = time;
            m_hitsWhileRunning = 0;
        }
        ++m_hitsWhileRunning;
        const Track* shooter = FindTrack(byPlayer);
        if (shooter != nullptr && !toCover && m_hitsWhileRunning >= 2 && glm::distance(from, m_lastPosition) < 6.0f &&
            m_traits.aggression > 0.35f)
        {
            m_hitsWhileRunning = 0;
            Switch(Behavior::Attack, byPlayer, "cornered; turns on " + shooter->name, time);
            m_committedUntil = time + 1.2f;
        }
    }
    // Hit after hit from too far off to do anything about; one great blow is for its fear to answer
    else if (const float farOff = glm::distance(from, m_lastPosition);
             byPlayer >= 0 && !decided && m_holding < 0 && m_behavior != Behavior::PlayDead &&
             ((m_underFire > 0.16f + 0.1f * m_traits.aggression && m_underFire < 0.4f && time - m_brokeOffAt > 14.0f && farOff > 7.0f) ||
              // From too far off to get to before the next one
              (farOff > ((m_traits.aggression > 0.7f && m_traits.fear < 0.6f) || m_traits.large ? 42.0f : 20.0f) && time - m_brokeOffAt > 6.0f)))
    {
        m_brokeOffAt = time;
        m_underFire = 0.0f;
        const bool comesBack = m_traits.temperament != Temperament::Timid;
        Switch(Behavior::Retreat, -1, std::string(comesBack ? "out of their fire, meaning to come back" : "runs from the shooting"), time);
        m_comeBackFor = comesBack ? byPlayer : -1;
        m_committedUntil = time + 2.5f;
    }

    if (m_holding >= 0)
    {
        m_holdDamage += amount;
        if (m_holdDamage > maxHealth * 0.06f)
        {
            m_state.fear = std::min(m_state.fear + 0.35f, 1.0f);
            OnReleased(time, "shot off them");
        }
    }
}

void CreatureBrain::OnKinHurt(int byPlayer, float amount, float time, float maxHealth)
{
    if (m_dead)
    {
        return;
    }
    if (Track* track = FindTrack(byPlayer); track != nullptr)
    {
        const float scale = 160.0f / std::max(maxHealth, 1.0f);
        if (track->harm <= 0.0f)
        {
            Log(time, "sees " + track->name + " hurt one of its kind");
        }
        track->harm += amount * scale / 100.0f * 0.3f;
        track->provokedAt = time;
    }
}

void CreatureBrain::OnKinKilled(int byPlayer, const glm::vec3& from, const glm::vec3& body, bool seen, float time)
{
    if (m_dead)
    {
        return;
    }
    WakeUp(time, "one of its kind killed");
    m_state.arousal = 1.0f;
    if (!seen || byPlayer < 0)
    {
        // Heard: it goes to see
        if (m_target < 0 || m_behavior == Behavior::Search)
        {
            m_interest = {body, 0.9f, time, "one of its own", false};
            Log(time, "hears one of its kind die");
        }
        return;
    }
    Track* track = FindTrack(byPlayer);
    if (track == nullptr)
    {
        Track fresh;
        fresh.id = byPlayer;
        fresh.name = "whoever killed it";
        m_tracks.push_back(fresh);
        track = &m_tracks.back();
    }
    track->harm += m_traits.Has(Quirk::Vengeful) ? 1.5f : 0.7f;
    track->provokedAt = time;
    track->hostile = m_traits.temperament != Temperament::Timid;
    if (!track->visible)
    {
        track->lastKnown = from;
        track->confidence = std::max(track->confidence, 0.85f);
        track->lastSeen = std::max(track->lastSeen, time - 2.0f);
    }
    if (m_holding >= 0 || m_attack != AttackKind::None || m_behavior == Behavior::PlayDead)
    {
        return;
    }
    const std::string who = track->name;
    m_dread = std::max(m_dread, 0.55f * m_traits.fear);
    const float nerve = m_traits.aggression - 0.75f * m_traits.fear + (m_traits.Has(Quirk::Vengeful) ? 0.6f : 0.0f);
    const float away = glm::distance(from, m_lastPosition);
    if (m_traits.temperament == Temperament::Timid || nerve < 0.0f)
    {
        m_dread = std::max(m_dread, 0.5f);
        m_threat = from;
        Switch(Behavior::Retreat, -1, "saw " + who + " kill one of its kind; runs", time);
        m_committedUntil = time + 3.0f;
    }
    else if (away < 12.0f || (nerve > 0.3f && away < 34.0f))
    {
        m_shriekPending = true;
        m_angeredUntil = time + 18.0f;
        m_angeredBy = byPlayer;
        Switch(Behavior::Hunt, byPlayer, "saw " + who + " kill one of its kind; comes for them", time);
        m_committedUntil = time + 2.5f;
    }
    else
    {
        m_threat = from;
        Switch(Behavior::Retreat, -1, "saw " + who + " kill one of its kind; out of their sight, meaning to come back", time);
        m_comeBackFor = byPlayer;
        m_committedUntil = time + 2.5f;
    }
}

void CreatureBrain::OnShotPast(int byPlayer, const glm::vec3& from, float time)
{
    if (m_dead || m_behavior == Behavior::PlayDead)
    {
        return;
    }
    WakeUp(time, "shot at");
    m_passedAt = time;
    m_state.arousal = std::min(m_state.arousal + 0.4f, 1.0f);
    m_threat = from;
    Track* track = FindTrack(byPlayer);
    const bool knew = track != nullptr && track->confidence > 0.5f;
    if (track == nullptr)
    {
        Track fresh;
        fresh.id = byPlayer;
        fresh.name = "whoever shot at it";
        fresh.lastKnown = from;
        m_tracks.push_back(fresh);
        track = &m_tracks.back();
    }
    track->provokedAt = time;
    track->harm = std::max(track->harm, 0.05f);
    if (!track->visible)
    {
        // The way it came from, not quite where from
        const float spread = 0.12f * glm::distance(from, m_lastPosition);
        track->lastKnown = from + glm::vec3(m_random.Range(-spread, spread), 0.0f, m_random.Range(-spread, spread));
        track->confidence = std::max(track->confidence, 0.7f);
    }
    m_decideTimer = 1.0f;
    if (!knew)
    {
        Log(time, "a shot goes past it");
        const bool idle = m_behavior == Behavior::Roam || m_behavior == Behavior::Investigate || m_behavior == Behavior::Feed || m_behavior == Behavior::Observe;
        if (idle && time - m_brokeOffAt > 6.0f)
        {
            m_brokeOffAt = time;
            Switch(Behavior::Retreat, -1, "shot at; out of the open", time);
            m_comeBackFor = m_traits.temperament != Temperament::Timid ? byPlayer : -1;
            m_committedUntil = time + 2.0f;
        }
    }
}

void CreatureBrain::OnBang(const glm::vec3& from, float strength, const char* what, float time)
{
    // Hit or narrowly missed, it is already about that
    if (m_dead || m_behavior == Behavior::PlayDead || time - std::max(m_shotAt, m_passedAt) < 1.0f)
    {
        return;
    }
    strength *= 1.0f - 0.75f * std::exp(-(time - m_startAt) / 5.0f);
    m_startAt = time;
    if (strength < 0.12f)
    {
        return;
    }
    if (m_asleep)
    {
        WakeUp(time, what);
    }
    m_state.arousal = std::min(m_state.arousal + 0.4f * strength, 1.0f);
    m_startFrom = from;
    m_startStrength = strength;
    m_startPending = true;
    // Busy with somebody, it is felt and no more
    const bool busy = m_holding >= 0 || m_attack != AttackKind::None || m_behavior == Behavior::Hunt || m_behavior == Behavior::Attack ||
                      m_behavior == Behavior::Drag || m_behavior == Behavior::Retreat;
    if (!busy)
    {
        m_startUntil = time + 0.3f + strength * (0.35f + 0.6f * m_traits.fear);
        Log(time, std::string("starts at ") + what);
    }
}

void CreatureBrain::OnLights(bool on, const glm::vec3& at, float time)
{
    OnBang(at, on ? 0.6f : 0.45f, on ? "the lights coming on" : "the lights going out", time);
    if (on && !m_dead && (m_interest.resolved || m_interest.strength < 0.5f))
    {
        m_interest = {at, 0.5f, time, "a light coming on", false};
    }
}

bool CreatureBrain::TakeStart(glm::vec3& from, float& strength)
{
    from = m_startFrom;
    strength = m_startStrength;
    return std::exchange(m_startPending, false);
}

bool CreatureBrain::KeepsQuiet() const
{
    switch (m_behavior)
    {
    case Behavior::Stalk:
    case Behavior::Ambush:
    case Behavior::Lure:
    case Behavior::Flank:
    case Behavior::Search:
    case Behavior::Observe:
    case Behavior::Darken:
    case Behavior::Bait:
    case Behavior::PlayDead: return true;
    case Behavior::Attack:
    case Behavior::Drag:
    case Behavior::Warn: return false;
    // Hiding, it is not found by its breathing
    case Behavior::Retreat: return !m_intent.move;
    default: break;
    }
    // Somebody near who does not know it is there
    return m_traits.stealth > 0.3f && std::any_of(m_tracks.begin(), m_tracks.end(), [&](const Track& track) {
               return track.hostile && track.confidence > 0.2f && !track.watching && m_lastTime - track.provokedAt > 5.0f && Horizontal(track.lastKnown, m_lastPosition) < 45.0f;
           });
}

bool CreatureBrain::IsBlocked(const glm::vec3& at, float now) const
{
    return std::any_of(m_blocked.begin(), m_blocked.end(), [&](const Blocked& place) { return place.until > now && Horizontal(place.at, at) < 4.0f; });
}

void CreatureBrain::Block(const glm::vec3& at, float now)
{
    std::erase_if(m_blocked, [&](const Blocked& place) { return place.until <= now; });
    if (m_blocked.size() < 12)
    {
        m_blocked.push_back({at, now + 90.0f});
    }
}

void CreatureBrain::OnGrabbed(int player, float time)
{
    if (m_dead)
    {
        return;
    }
    m_holding = player;
    m_holdStarted = time;
    m_holdDamage = 0.0f;
    m_haveDragPoint = false;
    m_dragArrived = false;
    const Track* track = FindTrack(player);
    Switch(Behavior::Drag, player, "has hold of " + (track != nullptr ? track->name : std::string("somebody")), time);
}

void CreatureBrain::PickUpScent(const std::vector<glm::vec3>& trail, const std::string& whose, float time)
{
    if (trail.empty() || (!m_interest.resolved && m_interest.strength > 0.45f))
    {
        return; // it has something better to go on
    }
    m_trail = trail;
    m_trailIndex = 0;
    m_sniffUntil = -1.0f;
    m_interest = {trail.front(), 0.45f, time, "a scent", false};
    Log(time, "picks up " + whose + "'s scent");
}

bool CreatureBrain::AskToWithdraw(float seconds, float time, bool insist)
{
    // Commitment
    bool busy = false;
    switch (m_behavior)
    {
    case Behavior::Investigate:
    case Behavior::Stalk:
    case Behavior::Search:
    case Behavior::Attack:
    case Behavior::Drag:
    case Behavior::Ambush:
    case Behavior::Flank:
    case Behavior::Lure:
    case Behavior::PlayDead:
        busy = true;
        break;
    case Behavior::Hunt:
        busy = std::any_of(m_tracks.begin(), m_tracks.end(), [&](const Track& track) { return track.id == m_target && track.visible; });
        break;
    default:
        break;
    }
    if ((busy && !insist) || m_dead)
    {
        return false;
    }
    m_withdrawUntil = time + seconds;
    m_withdrawInsisted = insist;
    Log(time, Format("slips away out of sight for %.0f s", seconds));
    return true;
}

void CreatureBrain::OnStuck(float time)
{
    Log(time, "cannot get to where it is going");
    switch (m_behavior)
    {
    case Behavior::Roam:
        Block(m_roamPoint, time);
        m_haveRoamPoint = false;
        m_pauseUntil = time + 1.0f;
        break;
    case Behavior::Investigate:
        m_interest.resolved = true;
        [[fallthrough]];
    case Behavior::Search:
    case Behavior::Observe:
    case Behavior::Stalk:
    case Behavior::Ambush:
    case Behavior::Lure:
    case Behavior::Darken:
    case Behavior::Bait:
    case Behavior::Avoid:
        Block(m_intent.destination, time);
        m_ambush.valid = false;
        Switch(Behavior::Roam, -1, "could not get there", time);
        m_haveRoamPoint = false;
        break;
    case Behavior::Feed:
        m_fedUntil = time + 60.0f;
        Switch(Behavior::Roam, -1, "cannot get to the body", time);
        break;
    case Behavior::Retreat:
        m_haveFleePoint = false;
        break;
    case Behavior::Hunt:
    case Behavior::Attack:
        // Not the same wall again and again: it waits for them, or comes another way
        if (Track* track = FindTrack(m_target))
        {
            track->stuckUntil = time + 25.0f;
            m_tookCoverAt = time;
            if (!track->visible)
            {
                track->confidence = std::min(track->confidence, 0.45f);
            }
        }
        break;
    case Behavior::Flank:
        // No way to the place out to the side of it after all (shut off from here)
        if (m_flankStage == 1)
        {
            m_flankStage = 3;
            Log(time, "no way round to the shooting; goes in carefully");
        }
        else
        {
            Block(m_intent.destination, time);
            m_interest.resolved = true;
            Switch(Behavior::Roam, -1, "no way in to the shooting", time);
            m_haveRoamPoint = false;
        }
        break;
    default:
        // Hunting, fleeing, going home
        break;
    }
}

void CreatureBrain::OnReleased(float time, const std::string& why)
{
    if (m_holding < 0)
    {
        return;
    }
    const int was = m_holding;
    m_holding = -1;
    m_intent.holding = -1;
    Log(time, "lets go: " + why);
    if (m_behavior == Behavior::Drag)
    {
        Switch(Behavior::Hunt, was, "lost its hold", time);
    }
}

void CreatureBrain::StartAttack(AttackKind kind, const glm::vec3& at, float time)
{
    m_attack = kind;
    m_attackStarted = time;
    m_attackLanded = false;
    m_attackSide = m_random.Unit() < 0.5f ? 1 : -1;
    (void)at;
}

bool CreatureBrain::PickDragPoint(const CreatureSenses& senses, int victim, glm::vec3& out)
{
    if (senses.nav == nullptr)
    {
        return false;
    }
    // Otherwise away from everybody else
    float bestScore = -1.0e9f;
    bool found = false;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 20; ++i)
    {
        glm::vec3 candidate;
        if (!senses.nav->RandomPointNear(senses.position, 22.0f, seed, candidate, senses.tall))
        {
            continue;
        }
        const float far = Horizontal(candidate, senses.position);
        if (far < 7.0f)
        {
            continue;
        }
        float nearestOther = 60.0f;
        bool seen = false;
        for (const SensedPlayer& player : senses.players)
        {
            if (player.id == victim || !player.alive)
            {
                continue;
            }
            nearestOther = std::min(nearestOther, Horizontal(candidate, player.feet));
            if (senses.clearLine && senses.clearLine(player.feet + glm::vec3(0.0f, 1.6f, 0.0f), candidate + glm::vec3(0.0f, 0.9f, 0.0f)))
            {
                seen = true;
            }
        }
        const float score = nearestOther - far * 0.3f + (seen ? 0.0f : 10.0f);
        if (score > bestScore)
        {
            bestScore = score;
            out = candidate;
            found = true;
        }
    }
    return found;
}

bool CreatureBrain::DoorInTheWay(const CreatureSenses& senses, DoorSense& door) const
{
    if (!m_intent.move)
    {
        return false;
    }
    // From here towards the next corner of the route
    glm::vec3 next = m_route.empty() ? m_intent.destination : m_route.front();
    glm::vec2 from{senses.position.x, senses.position.z};
    glm::vec2 to{next.x, next.z};
    const glm::vec2 along = to - from;
    const float length = glm::length(along);
    if (length < 1e-3f)
    {
        return false;
    }
    to = from + along / length * std::min(length, std::max({1.6f, m_traits.strikeReach + 0.6f, m_traits.headAhead + 1.0f}));
    const auto cross = [](const glm::vec2& a, const glm::vec2& b) { return a.x * b.y - a.y * b.x; };
    for (const DoorSense& candidate : senses.doors)
    {
        if (!candidate.shut || std::abs(candidate.a.y - senses.position.y) > 1.5f)
        {
            continue;
        }
        const glm::vec2 p{candidate.a.x, candidate.a.z};
        const glm::vec2 q{candidate.b.x, candidate.b.z};
        const glm::vec2 r = to - from;
        const glm::vec2 s = q - p;
        const float denominator = cross(r, s);
        if (std::abs(denominator) < 1e-6f)
        {
            continue;
        }
        const float t = cross(p - from, s) / denominator;
        const float u = cross(p - from, r) / denominator;
        if (t >= 0.0f && t <= 1.0f && u >= -0.05f && u <= 1.05f)
        {
            door = candidate;
            return true;
        }
    }
    return false;
}

void CreatureBrain::OnDied(float time)
{
    if (m_dead)
    {
        return;
    }
    m_dead = true;
    // Everything it meant to do goes with it
    m_intent = CreatureIntent{};
    m_goal = "dead";
    Log(time, "died");
}

void CreatureBrain::ResolveInterestNear(const glm::vec3& where)
{
    // Something it was going to look into has been explained
    if (!m_interest.resolved && glm::distance(m_interest.position, where) < 6.0f)
    {
        m_interest.resolved = true;
    }
}

void CreatureBrain::FallAsleep(float now, float seconds)
{
    if (m_dead)
    {
        return;
    }
    m_asleep = true;
    m_sleepUntil = now + std::max(seconds, 1.0f);
    m_sleepSince = now;
    m_sleepPlaced = false;
    m_behavior = Behavior::Roam;
    Log(now, Format("asleep, for up to %.0f s", seconds));
}

void CreatureBrain::Force(Behavior behavior, int target, float time, float seconds)
{
    if (m_dead)
    {
        return;
    }
    WakeUp(time, "made to (creature_do)");
    m_forced = behavior;
    m_forcedTarget = target;
    m_forcedUntil = time + seconds;
    if (target >= 0)
    {
        if (FindTrack(target) == nullptr)
        {
            Track fresh;
            fresh.id = target;
            fresh.name = "whoever it was set on";
            m_tracks.push_back(fresh);
        }
        Track* track = FindTrack(target);
        track->hostile = true;
        track->confidence = std::max(track->confidence, 0.9f);
        track->provokedAt = time;
    }
    // Straight into it where it needs nothing first
    const bool plain = behavior == Behavior::Roam || behavior == Behavior::Hunt || behavior == Behavior::Attack || behavior == Behavior::Retreat ||
                       behavior == Behavior::Stalk || behavior == Behavior::Search || behavior == Behavior::Observe || behavior == Behavior::Avoid ||
                       behavior == Behavior::Warn || behavior == Behavior::PlayDead || behavior == Behavior::Investigate ||
                       behavior == Behavior::Darken || behavior == Behavior::Bait;
    if (plain)
    {
        Switch(behavior, target, "made to (creature_do)", time);
        m_committedUntil = time + 3.0f;
    }
    m_decideTimer = kDecideInterval;
    Log(time, std::string("made to: ") + BehaviorName(behavior));
}

void CreatureBrain::WakeUp(float now, const char* why)
{
    if (!m_asleep)
    {
        return;
    }
    m_asleep = false;
    m_intent.sleep = -1.0f;
    m_intent.crouch = 0.0f;
    // Woken, it is wide awake at once, and keyed up
    m_state.arousal = std::max(m_state.arousal, 0.7f);
    m_decideTimer = kDecideInterval;
    Log(now, std::string("wakes: ") + why);
}

void CreatureBrain::Update(const CreatureSenses& senses, float dt)
{
    if (m_dead)
    {
        return;
    }
    if (m_traits.Has(Quirk::LightShy))
    {
        m_lightShy = true;
    }
    m_lastTime = senses.time;
    m_lastPosition = senses.position;
    m_intent.strikeTarget = -1;
    // Lain down only while asleep
    m_intent.sleep = -1.0f;
    m_intent.openHidingPlace = -1;
    // One memory per hiding place, before anything reads them
    m_places.resize(senses.hidingPlaces.size());
    m_pendingNoises.insert(m_pendingNoises.end(), senses.noises.begin(), senses.noises.end());

    // Its ground
    if (!m_haveHome)
    {
        m_home = senses.position;
        m_haveHome = true;
    }

    m_perceiveTimer += dt;
    if (m_perceiveTimer >= kPerceiveInterval)
    {
        Perceive(senses, m_perceiveTimer);
        UpdateHostility(senses, m_perceiveTimer);
        m_perceiveTimer = 0.0f;
        m_pendingNoises.clear();
    }
    // Its needs: hunger over some ten minutes, faster on a hunt
    {
        const bool hard = m_behavior == Behavior::Hunt || m_behavior == Behavior::Attack || m_behavior == Behavior::Retreat ||
                          m_behavior == Behavior::Drag || m_behavior == Behavior::Flank;
        m_hunger = std::min(m_hunger + dt / (hard ? 300.0f : 600.0f), 1.0f);
        m_fatigue = m_asleep ? std::max(m_fatigue - dt / 120.0f, 0.0f) : std::min(m_fatigue + dt / (hard ? 90.0f : 900.0f), 1.0f);
    }
    // Asleep: nothing decided, nothing done, until something wakes it
    if (m_asleep)
    {
        const bool someone = std::any_of(m_tracks.begin(), m_tracks.end(), [](const Track& track) { return track.confidence > 0.25f; });
        if (someone)
        {
            WakeUp(senses.time, "somebody is about");
        }
        else if (!m_interest.resolved && senses.time - m_interest.time < 1.0f && m_interest.strength > 0.15f)
        {
            WakeUp(senses.time, m_interest.what.c_str());
        }
        else if (senses.time >= m_sleepUntil)
        {
            WakeUp(senses.time, "slept enough");
        }
        else
        {
            // Settling first
            if (!m_sleepPlaced)
            {
                m_sleepPlaced = true;
                m_sleepAt = senses.position;
            }
            constexpr float kSettle = 3.2f;
            const float settling = (senses.time - m_sleepSince) / kSettle;
            m_intent = CreatureIntent{};
            m_intent.sleep = std::min(settling, 1.0f);
            if (settling < 1.0f)
            {
                m_goal = "settling down to sleep";
                const float turn = settling * glm::two_pi<float>() * 0.85f;
                m_intent.move = true;
                m_intent.destination = m_sleepAt + glm::vec3(std::sin(turn), 0.0f, -std::cos(turn)) * 0.45f;
                m_intent.speed = m_traits.walkSpeed * 0.45f;
                m_intent.crouch = 0.4f * settling;
            }
            else
            {
                m_goal = "asleep";
                m_intent.crouch = 1.0f;
            }
            return;
        }
    }
    m_decideTimer += dt;
    if (m_decideTimer >= kDecideInterval)
    {
        Decide(senses);
        m_decideTimer = 0.0f;
    }
    Act(senses, dt);
    // Being shot, whatever it is doing it does at a run
    if (m_intent.move && !m_intent.climb && senses.time - m_lastShotAt < 4.0f && m_holding < 0 && m_behavior != Behavior::PlayDead && m_attack == AttackKind::None)
    {
        m_intent.speed = std::max(m_intent.speed, m_traits.runSpeed * 1.1f);
        m_intent.crouch = 0.0f;
    }
}

void CreatureBrain::Perceive(const CreatureSenses& senses, float dt)
{
    // Its eyes decide how far it sees
    const bool hasEyes = m_traits.sight > 0.0f;
    // Head down in a body, it sees and hears a good deal less
    const bool feeding = Feeding();
    // Asleep its eyes are shut
    const float baseSight = m_asleep ? 0.0f : SightRange() * (feeding ? 0.45f : 1.0f);
    const bool fighting = m_behavior == Behavior::Hunt || m_behavior == Behavior::Attack || m_behavior == Behavior::Drag;
    const float closeSense = Tuning().closeSense * (fighting ? 2.8f : 1.0f);
    const float presence = Tuning().presenceRange * (fighting ? 1.5f : 1.0f) * (feeding ? 0.6f : 1.0f) * (m_asleep ? 0.45f : 1.0f);
    // Whoever it is busy with it keeps its head on
    const bool followsTarget = m_behavior == Behavior::Hunt || m_behavior == Behavior::Attack ||
                               m_behavior == Behavior::Stalk || m_behavior == Behavior::Observe ||
                               m_behavior == Behavior::Warn || m_behavior == Behavior::Avoid;
    const float cosHalfField = std::cos(glm::radians(Tuning().halfFieldDegrees));
    glm::vec3 flatForward{senses.forward.x, 0.0f, senses.forward.z};
    flatForward = glm::length(flatForward) > 1e-4f ? glm::normalize(flatForward) : glm::vec3(0, 0, -1);

    for (const SensedPlayer& player : senses.players)
    {
        Track& track = TrackFor(player);
        const bool wasVisible = track.visible;
        float visibility = 0.0f;
        Track::SightCheck check;
        check.verdict = !player.alive ? "dead" : "hidden in a locker";
        // Somebody out in open daylight seen from more than twice as far
        const float sightRange = baseSight * (1.0f + 1.3f * std::clamp(player.open, 0.0f, 1.0f)) * player.seen;
        const float senseRange = std::max({sightRange, closeSense, presence});
        if (player.alive && !player.hidden)
        {
            const glm::vec3 chest = player.feet + glm::vec3(0.0f, player.height * 0.6f, 0.0f);
            const glm::vec3 toward = chest - senses.eye;
            const float distance = glm::length(toward);
            check.distance = distance;
            check.verdict = "too far away";
            if (distance < senseRange && distance > 1e-3f)
            {
                glm::vec3 flat{toward.x, 0.0f, toward.z};
                const float flatLength = glm::length(flat);
                const float facing = flatLength > 1e-4f ? glm::dot(flat / flatLength, flatForward) : 1.0f;
                float field = 0.0f;
                const bool headOnThem = followsTarget && player.id == m_target && track.lastSeen >= 0.0f &&
                                        senses.time - track.lastSeen < 3.0f;
                if (hasEyes && distance < sightRange && (facing >= cosHalfField || headOnThem))
                {
                    // Full in the middle of the view, falling to the edge value at the rim
                    const float across = headOnThem ? 0.0f : (1.0f - facing) / (1.0f - cosHalfField);
                    field = 1.0f - (1.0f - Tuning().edgeOfView) * across;
                }
                const bool touching = distance < closeSense;
                const bool felt = distance < presence;
                if (touching || felt)
                {
                    field = std::max(field, 0.5f);
                }
                check.field = field;
                check.verdict = !hasEyes ? "no eyes, and not close enough to touch"
                                : distance >= sightRange ? "beyond what its eyes can reach"
                                                         : "outside its field of view";

                if (field > 0.0f)
                {
                    // Head, chest and hips
                    int clear = 0;
                    for (const float at : {0.92f, 0.6f, 0.3f})
                    {
                        const glm::vec3 point = player.feet + glm::vec3(0.0f, player.height * at, 0.0f);
                        if (!senses.clearLine || senses.clearLine(senses.eye, point))
                        {
                            ++clear;
                        }
                    }
                    const float exposed = static_cast<float>(clear) / 3.0f;
                    const float nearness =
                        touching || distance >= sightRange ? 1.0f : 1.0f - (distance / sightRange) * (distance / sightRange);
                    const float size = std::clamp(player.height / 1.8f, Tuning().smallSight, 1.0f);
                    const float speed = glm::length(glm::vec3(player.velocity.x, 0.0f, player.velocity.z));
                    const float motion = std::clamp(0.7f + speed * 0.12f, 0.7f, 1.3f);
                    const float light = hasEyes ? std::clamp(player.light, Tuning().darkSight, 1.0f) : 1.0f;
                    visibility = hasEyes && distance < sightRange ? field * exposed * nearness * size * motion * light : 0.0f;
                    // Close by, felt
                    if (clear > 0 && felt)
                    {
                        const float closeness = 1.0f - distance / presence;
                        visibility = std::max(visibility, closeness * (0.35f + 0.25f * std::clamp(speed, 0.0f, 2.0f)));
                    }
                    if (clear > 0 && touching)
                    {
                        visibility = 1.0f;
                    }
                    // A couple of metres in front of its eyes is seen
                    if (clear > 0 && hasEyes && distance < 2.2f && field > 0.3f)
                    {
                        visibility = std::max(visibility, 0.9f);
                    }
                    check.clear = clear;
                    check.nearness = nearness;
                    check.size = size;
                    check.motion = motion;
                    check.light = light;
                    check.verdict = clear == 0 ? "something solid in the way" : "in view";
                }
            }
        }
        check.visibility = visibility;

        track.visible = false;
        track.inView = visibility > 0.001f;
        if (visibility > 0.001f)
        {
            track.exposure = std::min(track.exposure + visibility * Tuning().exposureGain * (check.distance < closeSense ? 2.0f : 1.0f) * dt, 1.0f);
            if (track.exposure < 1.0f && senses.time >= m_alertIgnoreUntil && hasEyes)
            {
                // Not made out yet, but something is there
                if (senses.time > m_alertUntil)
                {
                    m_alertStarted = senses.time;
                }
                m_alertPoint = player.feet + glm::vec3(0.0f, player.height * 0.6f, 0.0f);
                m_alertFeet = player.feet;
                m_alertUntil = senses.time + 0.6f;
            }
        }
        else
        {
            track.exposure = std::max(track.exposure - Tuning().exposureDecay * dt, 0.0f);
        }

        if (visibility > 0.001f)
        {
            check.verdict = track.exposure >= 1.0f ? "seen" : "making them out";
        }
        track.sight = check;

        // Made out a moment ago and not now
        const bool held = visibility <= 0.001f && wasVisible && senses.time < track.heldUntil && player.alive && !player.hidden &&
                          Horizontal(player.feet, track.lastKnown) < 1.5f + 1.2f * glm::length(track.lastVelocity) &&
                          glm::distance(player.feet, senses.eye) < std::max(sightRange, presence);
        if (track.exposure >= 1.0f && visibility > 0.001f)
        {
            track.heldUntil = senses.time + Tuning().sightHold;
        }
        if (held)
        {
            track.visible = true;
            track.inView = true;
            track.lastKnown = player.feet;
            track.lastVelocity = player.velocity;
            track.confidence = 1.0f;
            check.verdict = "just lost from view; still following";
            track.sight = check;
        }
        if (track.exposure >= 1.0f && visibility > 0.001f)
        {
            if (track.lastSeen < 0.0f || senses.time - track.lastSeen > 3.0f)
            {
                Log(senses.time, "sees " + player.name);
                if (m_traits.Has(Quirk::Shrieker) && track.hostile)
                {
                    m_shriekPending = true;
                }
            }
            track.visible = true;
            track.confidence = 1.0f;
            track.lastKnown = player.feet;
            if (!m_interest.resolved && glm::distance(m_interest.position, player.feet) < 5.0f)
            {
                m_interest.resolved = true;
            }
            track.lastVelocity = player.velocity;
            track.lastForward = player.forward;
            track.lastSeen = senses.time;
            // The way they go, as it watches them go
            if (track.trail.empty() || Horizontal(track.trail.back().at, player.feet) > 0.9f ||
                senses.time - track.trail.back().time > 1.5f)
            {
                track.trail.push_back({player.feet, player.height, senses.time});
                while (track.trail.size() > 48)
                {
                    track.trail.pop_front();
                }
            }
            Warm(player.feet, dt);
            m_state.arousal = std::min(m_state.arousal + 0.2f * dt * 10.0f, 1.0f);
        }
        else if (track.exposure >= Tuning().suspicion && visibility > 0.001f &&
                 ((track.lastSeen >= 0.0f && senses.time - track.lastSeen < 6.0f) || senses.time - track.provokedAt < 10.0f) &&
                 Horizontal(player.feet, track.lastKnown) < 6.0f + 2.0f * glm::length(track.lastVelocity))
        {
            // Half made out, about where somebody it is already after was a moment ago
            track.lastKnown = player.feet;
            track.confidence = std::max(track.confidence, 0.85f);
        }
        else if (track.exposure >= Tuning().suspicion && visibility > 0.001f)
        {
            // Not sure yet
            const float strength = 0.35f + 0.4f * track.exposure;
            if (m_interest.resolved || strength > m_interest.strength)
            {
                if (m_interest.resolved)
                {
                    Log(senses.time, "glimpsed something near " + player.name);
                }
                m_interest = {player.feet, strength, senses.time, "a glimpse", false};
            }
        }

        if (!track.visible)
        {
            // Half as fast for somebody it is stalking
            const bool stalkingThem = m_behavior == Behavior::Stalk && m_target == track.id;
            const bool waitingForThem = m_behavior == Behavior::Ambush && m_target == track.id;
            // Slower still for somebody who has hurt it
            const float remembers = 1.0f + std::min(track.harm, 2.0f) * 0.5f;
            track.confidence = std::max(
                track.confidence - dt / (m_traits.persistence * remembers) * (waitingForThem ? 0.25f : stalkingThem ? 0.5f : 1.0f), 0.0f);
        }

        // Gone from sight just now, beside a hiding place
        if (wasVisible && !track.visible)
        {
            for (size_t i = 0; i < senses.hidingPlaces.size(); ++i)
            {
                const float distance = Horizontal(track.lastKnown, senses.hidingPlaces[i].inside);
                if (distance < 1.5f)
                {
                    Suspect(static_cast<int>(i), 0.9f, track.id);
                }
                else if (distance < 3.5f)
                {
                    Suspect(static_cast<int>(i), 0.35f + 0.35f * HidingHabit(), track.id);
                }
            }
        }
    }

    // Being watched, and who is alone
    FindScreens(senses);
    const glm::vec3 body = senses.onCeiling ? senses.eye : senses.position + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f);
    for (const SensedPlayer& player : senses.players)
    {
        Track* track = FindTrack(player.id);
        if (track == nullptr)
        {
            continue;
        }
        // On their screen, it knows; and looking at them, that it is not
        if (player.alive && !player.hidden && (track->inView || ScreenOf(player.id) != nullptr))
        {
            OnScreen facing;
            track->lookedLooking = Faced(player, body, facing) && facing.distance < 60.0f;
            track->lookedAt = senses.time;
        }
        track->watchKnown = senses.time - track->lookedAt < 4.0f;
        track->watching = track->watchKnown && track->lookedLooking;
        track->isolation = 99.0f;
        for (const SensedPlayer& other : senses.players)
        {
            if (other.id != player.id && other.alive)
            {
                track->isolation = std::min(track->isolation, Horizontal(player.feet, other.feet));
            }
        }
    }

    // Hearing
    for (const Noise& noise : m_pendingNoises)
    {
        float reach = noise.reach * m_traits.perception * m_traits.hearing * (feeding ? 0.55f : 1.0f) * (m_asleep ? 0.33f : 1.0f);
        const glm::vec3 ear = senses.eye;
        const bool walled = senses.clearLine && !senses.clearLine(noise.position + glm::vec3(0.0f, 0.3f, 0.0f), ear);
        if (walled)
        {
            // Through a wall
            reach *= Tuning().throughWalls;
        }
        const float distance = glm::distance(noise.position, ear);
        const bool gunshot = noise.kind == NoiseKind::Gunshot;
        if (distance >= reach)
        {
            // Too far off to hear, its flash seen in the dark
            const glm::vec3 to{noise.position.x - ear.x, 0.0f, noise.position.z - ear.z};
            if (gunshot && !noise.muffled && !walled && hasEyes && !m_asleep && !feeding && distance < 90.0f && glm::length(to) > 1.0f && glm::dot(glm::normalize(to), flatForward) > cosHalfField &&
                senses.lightAt && senses.lightAt(noise.position) < 0.35f && (m_interest.resolved || m_interest.strength < 0.3f))
            {
                OnBang(noise.position, 0.35f, "a flash far off", senses.time);
                m_interest = {noise.position, 0.3f, senses.time, "a flash", false, true};
            }
            continue;
        }
        glm::vec3 where = noise.position;
        {
            const float spread = std::min(distance * (walled ? 0.25f : 0.1f), walled ? 5.0f : 2.5f) * (noise.muffled ? 2.5f : 1.0f);
            const float angle = m_random.Unit() * glm::two_pi<float>();
            const float out = spread * std::sqrt(m_random.Unit());
            where += glm::vec3(std::cos(angle) * out, 0.0f, std::sin(angle) * out);
            glm::vec3 onFloor;
            if (senses.nav != nullptr && senses.nav->NearestPoint(where, 2.0f, onFloor, senses.tall) && std::abs(onFloor.y - noise.position.y) < 1.5f)
            {
                where = onFloor;
            }
            else
            {
                where = noise.position;
            }
        }
        Noise heardAs = noise;
        heardAs.position = where;
        const float strength = std::clamp(std::sqrt(1.0f - distance / reach), 0.05f, 1.0f);
        m_heard.push_back({heardAs, strength, senses.time});
        if (noise.kind == NoiseKind::Voice && noise.player >= 0)
        {
            ListenTo(noise.player, senses.time);
        }
        if (noise.player >= 0)
        {
            Warm(where, 0.3f * strength);
        }
        m_state.arousal = std::min(m_state.arousal + strength * 0.3f, 1.0f);

        // Shooting, or something banged or broken close by
        if (gunshot || ((noise.kind == NoiseKind::Impact || noise.kind == NoiseKind::Door) && strength > 0.55f && distance > 1.5f))
        {
            OnBang(where, gunshot ? 0.4f + 0.6f * strength : 0.7f * strength, gunshot ? "a gunshot" : noise.kind == NoiseKind::Door ? "a door" : "a crash", senses.time);
        }
        // The nervous run from shooting near them, whoever it was at
        const bool idle = m_behavior == Behavior::Roam || m_behavior == Behavior::Investigate || m_behavior == Behavior::Feed || m_behavior == Behavior::Observe || m_behavior == Behavior::Flank;
        if (gunshot && noise.player >= 0 && distance < 25.0f && idle && !m_asleep && m_holding < 0 && (m_traits.temperament == Temperament::Timid || m_traits.fear > 0.7f) &&
            senses.time - m_brokeOffAt > 6.0f && senses.time - std::max(m_shotAt, m_passedAt) > 1.0f)
        {
            m_brokeOffAt = senses.time;
            m_threat = where;
            Switch(Behavior::Retreat, -1, "runs from the shooting", senses.time);
            m_comeBackFor = m_traits.temperament != Temperament::Timid ? noise.player : -1;
            m_committedUntil = senses.time + 2.0f;
        }

        // Whose it was, when it was somebody's
        bool knownSource = false;
        if (noise.player >= 0)
        {
            if (Track* track = FindTrack(noise.player); track != nullptr)
            {
                knownSource = track->visible || track->harm > 0.0f;
                if (!track->visible)
                {
                    track->lastKnown = where;
                    track->lastHeard = senses.time;
                    const float floor = knownSource ? 0.5f + 0.5f * strength : 0.3f + 0.4f * strength;
                    track->confidence = std::max(track->confidence, floor);
                }
                if (knownSource && noise.kind == NoiseKind::Gunshot)
                {
                    Log(senses.time, "heard " + track->name + " fire" + Format(" (%.0f%%)", strength * 100.0f));
                }
            }
        }
        // A locker door, heard and not seen
        if (noise.kind == NoiseKind::Door)
        {
            const Track* source = noise.player >= 0 ? FindTrack(noise.player) : nullptr;
            const bool seen = source != nullptr && source->visible;
            for (size_t i = 0; i < senses.hidingPlaces.size() && !seen; ++i)
            {
                if (glm::distance(noise.position, senses.hidingPlaces[i].inside) < 1.5f)
                {
                    Suspect(static_cast<int>(i), 0.9f, noise.player);
                    ++m_lockersHeard;
                    Log(senses.time, "heard a locker door");
                }
            }
        }

        if (knownSource)
        {
            ResolveInterestNear(where);
            continue;
        }

        // A gunshot or a door is worth more than a footstep at the same loudness
        const float weight = noise.kind == NoiseKind::Gunshot  ? 1.0f
                             : noise.kind == NoiseKind::Impact ? 0.7f
                             : noise.kind == NoiseKind::Door   ? 0.8f
                                                               : 0.6f;
        const float pull = strength * weight;
        const float current = m_interest.resolved
                                  ? 0.0f
                                  : m_interest.strength *
                                        std::max(0.0f, 1.0f - (senses.time - m_interest.time) * 0.05f);
        if (gunshot && (m_traits.temperament == Temperament::Timid || m_traits.fear > 0.7f))
        {
            RememberDanger(where, senses.time + 40.0f);
        }
        // The same shooting again
        const bool again = !m_interest.resolved && m_interest.gunfire && gunshot &&
                           Horizontal(m_interest.position, where) < 8.0f && senses.time - m_interest.time < 8.0f;
        if (pull > current)
        {
            if (m_interest.resolved || pull > current + 0.2f)
            {
                Log(senses.time, std::string("heard a ") + NoiseKindName(noise.kind) +
                                     Format(" (%.0f%%)", pull * 100.0f));
            }
            m_interest = {where, pull, senses.time, NoiseKindName(noise.kind), false, gunshot,
                          again ? m_interest.shots + 1 : 0};
        }
        else if (again)
        {
            ++m_interest.shots;
            m_interest.time = senses.time;
        }
    }
    while (!m_heard.empty() && senses.time - m_heard.front().time > kHeardMemorySeconds)
    {
        m_heard.pop_front();
    }

    // Being lit
    {
        const int was = m_litBy;
        m_litBy = -1;
        const glm::vec3 middle = senses.onCeiling ? senses.eye : senses.position + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f);
        for (const SensedPlayer& player : senses.players)
        {
            if (!player.alive || player.hidden || !player.torchOn || glm::length(player.forward) < 1e-4f)
            {
                continue;
            }
            const glm::vec3 eye = player.feet + glm::vec3(0.0f, player.height * 0.9f, 0.0f);
            const glm::vec3 toMe = middle - eye;
            const float distance = glm::length(toMe);
            if (distance > 14.0f || distance < 1e-3f ||
                glm::dot(glm::normalize(player.forward), toMe / distance) < std::cos(glm::radians(22.0f)) ||
                (senses.clearLine && !senses.clearLine(eye, middle)))
            {
                continue;
            }
            m_litBy = player.id;
            m_lastLitAt = senses.time;
            if (was != player.id)
            {
                m_litAt = senses.time;
                m_litCounted = false;
                Log(senses.time, "caught in " + player.name + "'s light");
            }
            // Its eyes, dazzled
            m_state.arousal = std::min(m_state.arousal + 0.4f * dt, 1.0f);
            if (m_traits.fear > 0.6f || m_lightShy)
            {
                m_state.fear = std::min(m_state.fear + 0.25f * dt, 1.0f);
            }
            break;
        }
    }

    // The others of its kind
    for (const CreatureSenses::Kin& other : senses.kin)
    {
        const bool onToSomebody = other.target >= 0 && other.knowsWhere &&
                                  (other.doing == Behavior::Hunt || other.doing == Behavior::Attack ||
                                   other.doing == Behavior::Stalk || other.doing == Behavior::Drag);
        if (!onToSomebody || glm::distance(other.position, senses.position) > 30.0f ||
            (senses.clearLine && !senses.clearLine(senses.eye, other.position + glm::vec3(0.0f, 0.5f, 0.0f))))
        {
            continue;
        }
        const SensedPlayer* player = FindPlayer(senses, other.target);
        if (player == nullptr || !player->alive)
        {
            continue;
        }
        Track& track = TrackFor(*player);
        if (!track.visible && track.confidence < 0.55f)
        {
            if (track.confidence < 0.2f)
            {
                Log(senses.time, "sees another of its kind after " + track.name);
            }
            track.lastKnown = other.targetAt;
            track.lastHeard = senses.time;
            track.confidence = 0.55f;
            if (track.lastSeen < 0.0f)
            {
                // Enough to go after them as if it had glimpsed them itself
                track.lastSeen = senses.time - 5.0f;
            }
        }
    }

    PerceivePlaces(senses, dt);

    // Where people go, cooling
    for (HeatCell& cell : m_heat)
    {
        cell.heat -= cell.heat * dt / 150.0f;
    }
    std::erase_if(m_heat, [](const HeatCell& cell) { return cell.heat < 0.02f; });

    // Feelings
    m_state.pain = std::max(m_state.pain - 0.06f * dt, 0.0f);
    m_state.arousal = std::max(m_state.arousal - 0.1f * dt, 0.0f);
    const float injury = 1.0f - std::clamp(senses.healthFraction, 0.0f, 1.0f);
    // A wound frightens it while whatever gave it the wound is about
    m_threatened = senses.time - m_lastHurt < 20.0f;
    for (const Track& track : m_tracks)
    {
        if (track.visible && Horizontal(senses.position, track.lastKnown) < 14.0f)
        {
            m_threatened = true;
        }
    }
    const float woundFear = injury * m_traits.fear * (m_threatened ? 0.5f : 0.12f);
    m_dread = std::max(m_dread - 0.025f * dt, 0.0f);
    m_state.fear = std::clamp(m_state.pain * (0.4f + m_traits.fear) + woundFear + m_dread, 0.0f, 1.0f);
}

void CreatureBrain::UpdateHostility(const CreatureSenses& senses, float dt)
{
    const float now = senses.time;
    for (Track& track : m_tracks)
    {
        const SensedPlayer* player = FindPlayer(senses, track.id);
        const bool was = track.hostile;
        if (player == nullptr || !player->alive)
        {
            track.hostile = false;
            continue;
        }
        const glm::vec3 them = track.visible ? player->feet : track.lastKnown;
        const float distance = Horizontal(senses.position, them);
        // Hurt by them in the last minute
        const bool provoked = now - track.provokedAt < (m_traits.Has(Quirk::Vengeful) ? 1.0e6f : 60.0f);
        bool hostile = true;
        switch (m_traits.temperament)
        {
        case Temperament::Predator:
            hostile = true;
            break;
        case Temperament::Curious:
            hostile = provoked;
            break;
        case Temperament::Timid:
            hostile = distance < m_traits.strikeReach + 0.8f && (provoked || m_cornered > 2.5f);
            break;
        case Temperament::Territorial:
        {
            const bool onGround = Horizontal(them, m_home) < kTerritory;
            if (onGround && track.visible && now - track.warnedAt < 30.0f)
            {
                track.trespass += dt;
            }
            else if (!onGround)
            {
                track.trespass = std::max(track.trespass - dt * 0.5f, 0.0f);
            }
            const bool pressing = onGround && (distance < 5.0f || track.trespass > 5.0f);
            // Chased off its ground and a little beyond it, but not across the map
            const bool nearGround = Horizontal(them, m_home) < kTerritory + 12.0f;
            hostile = provoked || pressing || (was && nearGround);
            break;
        }
        case Temperament::Count:
            break;
        }
        track.hostile = hostile;
        if (hostile != was)
        {
            Log(now, hostile ? track.name + " is a threat to it" : "leaves " + track.name + " be");
        }
    }
}

void CreatureBrain::Decide(const CreatureSenses& senses)
{
    // Lying still is not weighed tick by tick against everything else
    if (m_behavior == Behavior::PlayDead)
    {
        return;
    }
    // Nor is a blow it has already started
    if (senses.time < m_committedUntil || (m_behavior == Behavior::Attack && m_attack != AttackKind::None))
    {
        return;
    }
    // Nor carrying somebody off
    if (m_behavior == Behavior::Drag && m_holding >= 0)
    {
        return;
    }
    m_options.clear();
    const float now = senses.time;
    const auto add = [this](Behavior behavior, int target, std::string label,
                            std::vector<Consideration> considerations)
    {
        Option option;
        option.behavior = behavior;
        option.target = target;
        option.label = std::move(label);
        option.considerations = std::move(considerations);
        option.score = 1.0f;
        for (const Consideration& c : option.considerations)
        {
            option.score *= c.value;
        }
        m_options.push_back(std::move(option));
    };

    const float calm = 1.0f - m_state.fear;

    // Wandering is always there, and always poor
    add(Behavior::Roam, -1, "Roam", {{"nothing better", 0.15f}});
    // On its way to the switch, it sees that through, whoever it was for lost or not
    if (m_behavior == Behavior::Darken && !senses.switches.empty())
    {
        add(Behavior::Darken, m_target, "Put the lights out", {{"on its way to", 0.5f}});
    }

    // Going to look at whatever it last noticed
    if (!m_interest.resolved)
    {
        const float age = now - m_interest.time;
        const float recent = std::clamp(1.0f - age / 20.0f, 0.0f, 1.0f);
        float wary = 1.0f;
        if (m_traits.temperament == Temperament::Timid)
        {
            for (const Track& track : m_tracks)
            {
                if (track.lastSeen >= 0.0f && now - track.lastSeen < 25.0f &&
                    Horizontal(track.lastKnown, m_interest.position) < 12.0f)
                {
                    wary = 0.1f;
                }
            }
        }
        // Anywhere it has lately been frightened
        if (NearDanger(m_interest.position, 14.0f, now))
        {
            wary = std::min(wary, m_traits.temperament == Temperament::Timid ? 0.1f : 0.5f);
        }
        // Shooting is not walked straight at by anything with sense
        const float caution = std::max(m_traits.stealth, 0.8f * m_traits.fear + 0.3f * (1.0f - m_traits.aggression));
        const bool goRound = m_interest.gunfire && caution > 0.3f &&
                             (Horizontal(senses.position, m_interest.position) > 9.0f || m_behavior == Behavior::Flank);
        const float fight = m_interest.shots >= 2 ? 1.0f - 0.6f * m_traits.fear : 1.0f;
        if (goRound)
        {
            add(Behavior::Flank, -1, "Go round to the " + m_interest.what,
                {{"how strong", m_interest.strength},
                 {"wants to know", 0.45f + 0.55f * std::max(m_traits.curiosity, m_traits.aggression)},
                 {"not afraid", 0.3f + 0.7f * calm},
                 {"recent", std::max(recent, m_behavior == Behavior::Flank ? 0.6f : 0.0f)},
                 {"not them again", wary},
                 {"a fight", fight}});
        }
        else
        {
            add(Behavior::Investigate, -1, "Investigate " + m_interest.what,
                {{"how strong", m_interest.strength},
                 {"curiosity", 0.4f + 0.6f * m_traits.curiosity},
                 {"not afraid", 0.3f + 0.7f * calm},
                 {"recent", recent},
                 {"not them again", wary},
                 {"a fight", fight}});
        }
    }

    // The nearest of everybody it means harm to and knows where to find
    float nearestThreat = 1.0e9f;
    for (const Track& track : m_tracks)
    {
        if (track.hostile && track.confidence > 0.3f)
        {
            nearestThreat = std::min(nearestThreat, Horizontal(senses.position, track.lastKnown));
        }
    }

    // Shot at by somebody it cannot get to, it gets out of their sight
    for (Track& track : m_tracks)
    {
        const SensedPlayer* player = FindPlayer(senses, track.id);
        if (player == nullptr || !player->alive || !track.hostile || track.confidence < 0.3f || OutOfItsReach(senses, *player))
        {
            track.noWaySince = -1.0f;
            continue;
        }
        if (now - track.wayLookedAt > 0.8f)
        {
            track.wayLookedAt = now;
            const bool way = senses.onCeiling || HasWayTo(senses, track.visible ? player->feet : track.lastKnown, track.visible);
            if (!way && track.noWaySince < 0.0f)
            {
                Log(now, "finds no way to " + track.name);
            }
            track.noWaySince = way ? -1.0f : track.noWaySince < 0.0f ? now : track.noWaySince;
        }
        const bool shotAt = m_shotBy == track.id && now - m_shotAt < 5.0f;
        const bool aimedAt = track.watching && player->gunUp && Horizontal(player->feet, senses.position) < 35.0f;
        if (track.noWaySince >= 0.0f && now - track.noWaySince > 0.7f && (shotAt || aimedAt) && m_behavior != Behavior::Retreat && m_behavior != Behavior::PlayDead &&
            m_holding < 0 && now - m_tookCoverAt > 3.0f)
        {
            m_tookCoverAt = now;
            m_threat = player->feet;
            const int who = track.id;
            Switch(Behavior::Retreat, -1, "cannot get at " + track.name + " there, and they can shoot it; out of their sight", now);
            m_comeBackFor = m_traits.temperament != Temperament::Timid ? who : -1;
            m_committedUntil = now + 2.5f;
            return;
        }
    }

    // Each person it knows of, separately
    for (const Track& track : m_tracks)
    {
        const SensedPlayer* player = FindPlayer(senses, track.id);
        const bool searchingThem = m_behavior == Behavior::Search && m_target == track.id;
        const bool ambushingThem = (m_behavior == Behavior::Ambush || (m_behavior == Behavior::Bait && senses.carrying >= 0)) && m_target == track.id;
        if (player == nullptr || !player->alive || (track.confidence <= 0.05f && !searchingThem && !ambushingThem))
        {
            continue;
        }
        const float distance = Horizontal(senses.position, track.visible ? player->feet : track.lastKnown);

        // Keeping away from them
        const bool keptAway = m_behavior == Behavior::Avoid && m_target == track.id && now - track.lastSeen < 12.0f;
        if (m_traits.temperament == Temperament::Timid && !track.hostile && distance < 18.0f &&
            (track.visible || keptAway || (track.confidence > 0.6f && distance < 10.0f)))
        {
            add(Behavior::Avoid, track.id, "Keep away from " + track.name,
                {{"timid", 0.6f + 0.4f * m_traits.fear},
                 {"too close", std::clamp(1.3f - distance / 18.0f, 0.3f, 1.0f)}});
        }
        // Warning them off
        if (m_traits.temperament == Temperament::Territorial && !track.hostile && track.visible &&
            distance < 14.0f && Horizontal(player->feet, m_home) < kTerritory)
        {
            add(Behavior::Warn, track.id, "Warn off " + track.name,
                {{"on its ground", 1.0f},
                 {"close", std::clamp(1.2f - distance / 14.0f, 0.4f, 1.0f)},
                 {"not afraid", 0.4f + 0.6f * calm}});
        }

        const bool chases = track.hostile && m_traits.temperament != Temperament::Timid;

        const float closeness = distance < m_traits.strikeReach ? 0.5f : std::clamp(1.2f - distance / 30.0f, 0.4f, 1.0f);
        // Whoever hurt it most is who it wants most, and it does not let that go
        const float grudge = std::min(1.0f + track.harm * (m_traits.Has(Quirk::Vengeful) ? 1.2f : 0.6f), m_traits.Has(Quirk::Vengeful) ? 2.6f : 2.0f);
        // How much it cares that this is a good moment
        const float opening = Opening(track, distance);
        const float timing = 1.0f - m_traits.stealth * (1.0f - opening);
        // In a crawlspace too small for it
        const bool beyond = OutOfItsReach(senses, *player);
        // Out of its reach, and it has been shot at from there
        const bool noWay = (track.noWaySince >= 0.0f && now - m_tookCoverAt < 45.0f) || now < track.stuckUntil;
        const float follow = beyond || noWay ? 0.15f : 1.0f;
        // Through a door it has given up on, close by, with them on its far side
        bool barred = false;
        if (now < m_doorGivenUpUntil)
        {
            for (const DoorSense& door : senses.doors)
            {
                if (door.index != m_doorGivenUp)
                {
                    continue;
                }
                const glm::vec3 middle = (door.a + door.b) * 0.5f;
                const glm::vec3 along = Flat(door.b - door.a);
                const glm::vec3 across{-along.z, 0.0f, along.x};
                barred = Horizontal(middle, senses.position) < 10.0f &&
                         glm::dot(track.lastKnown - middle, across) * glm::dot(senses.position - middle, across) < 0.0f;
            }
        }
        // Somebody nearer than them is the more pressing
        const float nearer = std::clamp(0.55f + 0.45f * (nearestThreat + 1.0f) / (distance + 1.0f), 0.55f, 1.0f);
        // Another of its kind already going straight at them, and closer
        bool driven = false;
        for (const CreatureSenses::Kin& other : senses.kin)
        {
            if (other.target == track.id && (other.doing == Behavior::Hunt || other.doing == Behavior::Attack) &&
                Horizontal(other.position, player->feet) + 1.0f < distance && distance > 6.0f)
            {
                driven = true;
            }
        }
        if (chases)
        {
            add(Behavior::Hunt, track.id, "Hunt " + track.name,
                {{"sure where", track.confidence},
                 {"aggression", 0.35f + 0.65f * m_traits.aggression},
                 {"hungry", 0.8f + 0.4f * m_hunger},
                 {"not afraid", calm},
                 {"still to close", closeness},
                 {"grudge", grudge},
                 {"the moment", timing},
                 {"can follow", follow},
                 {"nearest of them", nearer},
                 {"another drives them", driven ? 0.55f : 1.0f},
                 {"learnt to be careful", m_wary ? 0.7f : 1.0f},
                 // Somebody shining a light in its face
                 {"into the light", m_litBy == track.id ? (m_lightShy ? 0.5f : (m_traits.aggression > 0.7f || m_traits.Has(Quirk::LightChaser) ? 1.3f : 1.0f)) : 1.0f},
                 {"a weakness", m_traits.Has(Quirk::Opportunist) ? (player->gunBusy && distance < 20.0f ? 1.8f : track.isolation > 15.0f && !player->gunUp ? 1.15f : 0.75f) : 1.0f},
                 {"carries a light", m_traits.Has(Quirk::LightChaser) && player->torchOn ? 1.4f : 1.0f},
                 // Not while it is creeping up on them from behind
                 {"creeping instead", m_creeping && m_behavior == Behavior::Stalk && m_target == track.id && distance > 4.5f ? 0.35f : 1.0f},
                 {"creeps up instead", m_traits.stealth > 0.55f && track.visible && !track.watching && distance > 5.0f && !beyond && now >= m_angeredUntil &&
                                              BehindThem(senses.position, *player) ? 0.45f : 1.0f},
                 {"angered by being stared at", now < m_angeredUntil && m_angeredBy == track.id ? 2.5f : 1.0f},
                 {"a door it cannot open between", barred && !track.visible ? 0.3f : 1.0f}});
        }

        // Lying in wait for them, where they will have to come
        const bool waitingForThem = m_behavior == Behavior::Ambush && m_ambush.valid && m_ambush.target == track.id;
        if (chases && !player->hidden && (beyond || barred || noWay || (!track.visible && track.lastSeen >= 0.0f && now - track.lastSeen > 1.5f &&
                                                               track.confidence > 0.3f && m_traits.stealth > 0.35f) ||
                                          waitingForThem))
        {
            if (!waitingForThem && now - m_ambush.plannedAt > 1.5f)
            {
                AmbushPlan plan;
                if (PlanAmbush(senses, track, player, plan))
                {
                    plan.plannedAt = now;
                    m_ambush = plan;
                }
                else
                {
                    m_ambush.valid = false;
                    m_ambush.plannedAt = now;
                }
            }
            if (m_ambush.valid && m_ambush.target == track.id)
            {
                const float waited = waitingForThem && m_ambushArrived ? now - m_ambushSince : 0.0f;
                add(Behavior::Ambush, track.id, std::string(m_ambush.kind == AmbushKind::Bait ? "Wait by what it left for " : m_ambush.kind == AmbushKind::Crawlspace ? "Wait at the crawlspace for "
                                                                                                    : "Wait by the door for ") +
                                                    track.name,
                    {{"sure where", std::max(track.confidence, beyond ? 0.9f : 0.0f)},
                     {beyond || noWay ? "cannot follow" : "stealthy", beyond || noWay ? 1.0f : 0.35f + 0.65f * m_traits.stealth},
                     {"a door it cannot open between", barred && m_ambush.door == m_doorGivenUp ? 2.0f : 1.0f},
                     {"patient", 0.4f + 0.6f * m_traits.patience},
                     {"the others drive them to it", driven ? 1.4f : 1.0f},
                     {"learnt to be careful", m_wary ? 1.25f : 1.0f},
                     {"a way they must come", std::max(m_ambush.quality, 0.3f)},
                     {"not afraid", 0.3f + 0.7f * calm},
                     {"still waiting", std::clamp(1.0f - waited / (Tuning().ambushPatience + Tuning().ambushPatienceRange * m_traits.patience), 0.1f, 1.0f)}});
            }
        }

        // Their lights put out, or something of theirs left for them to find
        if (chases && !beyond && m_traits.stealth > 0.4f && m_traits.mass > 20.0f)
        {
            const bool darkening = m_behavior == Behavior::Darken;
            const bool baiting = m_behavior == Behavior::Bait;
            if (m_nextTrickAt < 0.0f)
            {
                m_nextTrickAt = now + m_random.Range(15.0f, 40.0f);
            }
            else if (now >= m_nextTrickAt && !darkening && !baiting)
            {
                m_nextTrickAt = now + m_random.Range(50.0f, 90.0f);
                const float roll = m_random.Unit();
                m_trick = roll < 0.3f ? Trick::Dark : roll < 0.55f && m_traits.curiosity > 0.3f && m_traits.mass > 30.0f ? Trick::Bait : Trick::None;
            }
            const float unseen = track.visible ? (distance > 14.0f ? 0.6f : 0.2f) : 1.0f;
            if ((m_trick == Trick::Dark || darkening) &&
                std::any_of(senses.switches.begin(), senses.switches.end(), [&](const CreatureSenses::Switch& one) { return (one.on && one.people) || (darkening && one.building == m_darkBuilding); }))
            {
                add(Behavior::Darken, track.id, "Put the lights out on " + track.name,
                    {{"has it in mind", 1.3f},
                     {"cunning", 0.55f + 0.45f * m_traits.stealth},
                     {"not in front of them", unseen},
                     {"not afraid", 0.4f + 0.6f * calm},
                     {"on its way to", darkening ? 1.4f : 1.0f}});
            }
            if ((m_trick == Trick::Bait || baiting) && (senses.carrying >= 0 || !senses.things.empty()) && (track.confidence > 0.15f || baiting))
            {
                add(Behavior::Bait, track.id, "Leave something for " + track.name,
                    {{"has it in mind", 1.3f},
                     {"cunning", 0.55f + 0.45f * m_traits.stealth},
                     {"not in front of them", unseen},
                     {"patient", 0.5f + 0.5f * m_traits.patience},
                     {"not afraid", 0.3f + 0.7f * calm},
                     {"has hold of it", senses.carrying >= 0 ? 1.7f : baiting ? 1.4f : 1.0f}});
            }
        }

        // Drawing them to it with a voice they know
        const bool luring = m_behavior == Behavior::Lure && m_target == track.id;
        if (chases && m_traits.Mimics() && !beyond && track.lastSeen >= 0.0f &&
            (luring || ((!track.visible || distance > 14.0f) && now - m_lastLureAt > Tuning().lureEvery)))
        {
            const int voice = luring ? m_lureVoice : VoiceFor(senses, track.id);
            if (voice >= 0)
            {
                add(Behavior::Lure, track.id, "Lure " + track.name,
                    {{"sure where", std::max(track.confidence, 0.4f)},
                     {"cunning", 0.4f + 0.6f * m_traits.stealth},
                     {"a voice they know", voice != track.id ? 1.0f : 0.85f},
                     {"patient", 0.5f + 0.5f * m_traits.patience},
                     {"not afraid", 0.3f + 0.7f * calm},
                     {"still at it", luring ? std::clamp(1.0f - static_cast<float>(m_lureSpoken) / 5.0f, 0.2f, 1.0f) : 1.0f},
                     // On its way to somewhere to call from, it sees that through
                     {"on its way to call", luring && m_lureSpoken == 0 && m_haveLureSpot ? 1.35f : 1.0f}});
            }
        }

        // Shadowing them from cover instead
        if (chases && !player->hidden && track.lastSeen >= 0.0f && track.confidence > 0.3f && distance < 35.0f &&
            distance > m_traits.strikeReach + 0.4f)
        {
            const float patienceLeft = noWay ? 1.0f : std::clamp(1.0f - track.stalked / m_traits.StalkPatienceSeconds(), 0.05f, 1.0f);
            const bool creepingOnThem = m_creeping && m_behavior == Behavior::Stalk && m_target == track.id;
            add(Behavior::Stalk, track.id, "Stalk " + track.name,
                {{"creeping up on them", creepingOnThem ? 1.6f : 1.0f},
                 {"waits for them to come down", noWay ? 2.2f : 1.0f},
                 {"the others drive them", driven ? 1.3f : 1.0f},
                 {"learnt to be careful", m_wary ? 1.25f : 1.0f},
                 {"sure where", track.confidence},
                 {"stealthy", 0.2f + 0.8f * m_traits.stealth},
                 {"not afraid", 0.3f + 0.7f * calm},
                 {"patience left", patienceLeft},
                 // A stealthy one takes its chance by creeping
                 {"waiting for a chance", noWay || m_traits.stealth > 0.55f && BehindThem(senses.position, *player) ? 1.0f : 1.0f - 0.8f * opening},
                 {"angered", now < m_angeredUntil && m_angeredBy == track.id ? 0.15f : 1.0f},
                 // Being shot at by them, there is no creeping up on them
                 {"under their fire", !noWay && now - track.provokedAt < 6.0f && now - m_shotAt < 6.0f && m_shotBy == track.id ? 0.3f : 1.0f},
                 {"can follow", beyond ? 0.3f : 1.0f},
                 // Shadowing is for somebody it can see
                 {"in sight", track.visible || now - track.lastSeen < 2.0f || !m_ambush.valid || m_ambush.target != track.id
                                  ? 1.0f
                                  : std::max(0.35f, 1.0f - 0.13f * (now - track.lastSeen - 2.0f))}});
        }

        // Watching them, out of curiosity
        const bool watchingThem = m_behavior == Behavior::Observe && m_target == track.id &&
                                  now - track.lastSeen < 3.0f;
        if ((track.visible || watchingThem) && track.harm <= 0.0f)
        {
            add(Behavior::Observe, track.id, "Watch " + track.name,
                {{"curious", 0.3f + 0.7f * m_traits.curiosity},
                 {"not hungry", 0.2f + 0.8f * (1.0f - m_traits.aggression) * (1.0f - 0.7f * m_hunger)},
                 {"not a hunter", m_traits.temperament == Temperament::Predator ? 0.8f : 1.0f},
                 {"not afraid", 0.3f + 0.7f * calm},
                 {"still new", std::clamp(1.0f - track.observed / m_traits.BoredomSeconds(), 0.0f, 1.0f)}});
        }

        // Searching for them
        if (chases && !track.visible && track.lastSeen >= 0.0f &&
            ((track.confidence > 0.05f && track.confidence < 0.65f) || searchingThem))
        {
            const float since = now - std::max(track.lastSeen, track.lastHeard);
            add(Behavior::Search, track.id, "Search for " + track.name,
                {{"can follow", follow},
                 {"lost them", std::max(1.0f - track.confidence, 0.5f)},
                 {"persistent", 0.4f + 0.6f * std::min(m_traits.persistence / 24.0f, 1.0f)},
                 {"wants them", 0.5f + 0.5f * m_traits.aggression},
                 {"not afraid", 0.3f + 0.7f * calm},
                 {"fresh", std::clamp(1.0f - since / (m_traits.persistence * 3.0f), 0.0f, 1.0f)}});
        }

        // Going for them
        const float rise = player->feet.y - senses.position.y;
        const bool canRise = rise < senses.verticalReach && rise > -1.6f;
        const float gap = Horizontal(senses.position, player->feet);
        // Nothing solid between
        const bool clearToThem = !senses.clearLine ||
                                 senses.clearLine(senses.eye, player->feet + glm::vec3(0.0f, player->height * 0.6f, 0.0f));
// In a crawlspace it cannot get into, only somebody right at the mouth is in reach
        // opening
        bool atTheMouth = !beyond;
        if (beyond && senses.nav != nullptr)
        {
            for (const glm::vec3& mouth : senses.nav->CrawlMouths())
            {
                atTheMouth = atTheMouth || (Horizontal(mouth, senses.position) < 1.6f && Horizontal(mouth, player->feet) < m_traits.strikeReach);
            }
        }
        const bool inReach = gap < m_traits.strikeReach + 0.4f && clearToThem && atTheMouth;
        const bool pounce = gap > 2.6f && gap < m_traits.strikeReach + kLeapPast && std::abs(rise) < 0.8f && now >= m_lungeReadyAt && !beyond && clearToThem;
        if (track.hostile && track.visible && canRise && (inReach || (pounce && chases)))
        {
            add(Behavior::Attack, track.id, "Attack " + track.name,
                {{inReach ? "in reach" : "pounce", inReach ? 1.0f : 0.55f + 0.4f * m_traits.aggression},
                 {"nearest of them", inReach ? 1.0f : nearer},
                 {"not while watched", inReach || !track.watching ? 1.0f : 1.0f - 0.6f * m_traits.stealth},
                 {"aggression", 0.3f + 0.7f * m_traits.aggression},
                 {"not afraid", 0.2f + 0.8f * calm},
                 // Out of hiding at somebody who has walked into it
                 {"from hiding", m_behavior == Behavior::Ambush || m_behavior == Behavior::Stalk ||
                                         m_behavior == Behavior::Lure
                                     ? 1.4f
                                     : 1.0f}});
        }
    }

    // A body: something to eat, for the hungry sort
    {
        const bool atIt = m_behavior == Behavior::Feed;
        // Something left on it
        const BodySense* nearest = nullptr;
        for (const BodySense& body : senses.bodies)
        {
            if (body.meat > 0.1f && (body.carriedBy < 0 || body.carriedBy == senses.selfId) &&
                Horizontal(body.at, senses.position) < 30.0f &&
                (nearest == nullptr || Horizontal(body.at, senses.position) < Horizontal(nearest->at, senses.position)))
            {
                nearest = &body;
            }
        }
        const bool eats = m_traits.temperament == Temperament::Predator || m_traits.temperament == Temperament::Territorial;
        if (nearest != nullptr && eats && (atIt || now >= m_fedUntil))
        {
            // Nobody about, not merely nobody in sight
            float quiet = 1.0f;
            for (const Track& track : m_tracks)
            {
                if (track.visible)
                {
                    quiet = std::min(quiet, 0.1f);
                }
                else if (track.confidence > 0.3f && Horizontal(track.lastKnown, senses.position) < 25.0f)
                {
                    quiet = std::min(quiet, 0.2f);
                }
                if (track.hostile && track.lastSeen >= 0.0f)
                {
                    quiet = std::min(quiet, 0.15f + 0.85f * std::clamp((now - std::max(track.lastSeen, track.lastHeard) - 5.0f) / 25.0f, 0.0f, 1.0f));
                }
            }
            // Nor in the middle of going through where they could have gone
            if (m_behavior == Behavior::Search)
            {
                quiet *= 0.5f;
            }
            // Already at it, and whoever has turned up is not close
            if (atIt)
            {
                float nearestThem = 1.0e9f;
                for (const Track& track : m_tracks)
                {
                    if (track.visible || track.confidence > 0.35f)
                    {
                        nearestThem = std::min(nearestThem, Horizontal(track.lastKnown, nearest->at));
                    }
                }
                if (nearestThem > 8.0f)
                {
                    quiet = std::max(quiet, 0.5f);
                }
            }
            if (!atIt)
            {
                m_meal = nearest->at;
                m_mealId = nearest->id;
            }
            add(Behavior::Feed, -1, "Feed on a body",
                {{"hungry", 0.35f + 0.5f * m_traits.aggression},
                 {"nobody about", quiet},
                 {"not being shot at", now - m_lastHurt < 10.0f ? 0.15f : 1.0f},
                 {"not afraid", 0.3f + 0.7f * calm},
                 {"at it", atIt ? 1.3f : 1.0f}});
        }
    }

    // Getting away
    const bool retreating = m_behavior == Behavior::Retreat && now < m_retreatUntil;
    if (m_behavior == Behavior::Retreat && !retreating && now >= m_retreatCooldownUntil)
    {
        m_retreatCooldownUntil = now + 12.0f;
    }
    if (retreating || (m_state.fear > 0.3f && now >= m_retreatCooldownUntil))
    {
        add(Behavior::Retreat, -1, "Retreat",
            {{"afraid", retreating ? std::max(m_state.fear, 0.6f) : m_state.fear},
             {"timid", 0.6f + 0.6f * m_traits.fear}});
    }

    // Giving them room
    if (now < m_withdrawUntil)
    {
        add(Behavior::Retreat, -1, "Withdraw", {{m_withdrawInsisted ? "had its fill for now" : "giving them room", m_withdrawInsisted ? 3.0f : 0.5f}});
    }

    // Out of the light
    if (m_litBy >= 0 && (m_traits.fear > 0.6f || m_lightShy || (m_traits.stealth > 0.7f && m_behavior == Behavior::Stalk)))
    {
        add(Behavior::Retreat, -1, "Out of the light",
            {{"lit up", 0.5f + 0.3f * m_traits.fear + (m_lightShy ? 0.25f : 0.0f)},
             {"not cornered", m_cornered > 2.5f ? 0.3f : 1.0f}});
    }

    // Dropping as if dead
    float nearest = 1.0e9f;
    for (const Track& track : m_tracks)
    {
        if (track.confidence > 0.3f)
        {
            nearest = std::min(nearest, Horizontal(senses.position, track.lastKnown));
        }
    }
    const bool faker = m_traits.Has(Quirk::Faker);
    if (m_playDeadCount < (faker ? 4 : 2) && now - m_lastHurt < 1.2f && senses.healthFraction < (faker ? 0.85f : 0.6f) && nearest < 15.0f)
    {
        add(Behavior::PlayDead, -1, "Play dead",
            {{"afraid", faker ? std::max(m_state.fear, 0.7f) : m_state.fear},
             {"a faker", faker ? 1.5f : 1.0f},
             {"cunning", 0.3f + 0.45f * m_traits.stealth + 0.45f * m_traits.patience},
             {"badly hurt", std::clamp(1.5f - senses.healthFraction, 0.5f, 1.0f)},
             {"cannot outrun them", nearest < 8.0f ? 1.0f : 0.6f}});
    }

    // What the brood has learnt works against these people
    if (senses.learned != nullptr)
    {
        for (Option& option : m_options)
        {
            const float lean = senses.learned->Weight(TacticLearner::Of(option.behavior));
            if (std::abs(lean - 1.0f) > 0.01f)
            {
                option.considerations.push_back({"what the brood has learnt", lean});
                option.score *= lean;
            }
            const float suits = senses.learned->Suits(option.behavior);
            if (std::abs(suits - 1.0f) > 0.01f)
            {
                option.considerations.push_back({"how these people go about", suits});
                option.score *= suits;
            }
        }
    }

    // In the middle of a charge at somebody it can see
    {
        const SensedPlayer* them = m_target >= 0 ? FindPlayer(senses, m_target) : nullptr;
        const Track* track = m_target >= 0 ? FindTrack(m_target) : nullptr;
        const bool charging = (m_behavior == Behavior::Hunt || m_behavior == Behavior::Attack) && them != nullptr &&
                              track != nullptr && them->alive && track->visible && senses.routeReached &&
                              Horizontal(senses.position, them->feet) < 10.0f && !OutOfItsReach(senses, *them);
        if (charging)
        {
            const float hold = m_state.fear > 0.75f ? 0.8f : 0.4f;
            for (Option& option : m_options)
            {
                if ((option.behavior == Behavior::Hunt || option.behavior == Behavior::Attack) && option.target == m_target)
                {
                    continue;
                }
                option.considerations.push_back({"in the middle of a charge", hold});
                option.score *= hold;
            }
        }
    }
    // Set on getting to whoever shot it, or away
    if (now < std::max(m_chargeUntil, m_boltUntil))
    {
        for (Option& option : m_options)
        {
            if (option.behavior == Behavior::PlayDead)
            {
                continue;
            }
            const bool meant = now < m_chargeUntil ? (option.behavior == Behavior::Hunt || option.behavior == Behavior::Attack) && option.target == m_shotBy : option.behavior == Behavior::Retreat;
            option.considerations.push_back({"its mind made up", meant ? 2.5f : 0.05f});
            option.score *= meant ? 2.5f : 0.05f;
        }
    }
    // Off after a blow
    if (m_behavior == Behavior::Retreat && now < m_awayAfterBlowUntil)
    {
        for (Option& option : m_options)
        {
            if (option.behavior == Behavior::Retreat)
            {
                option.considerations.push_back({"off after its blow", 3.0f});
                option.score *= 3.0f;
            }
        }
    }
    // Shot where it was waiting, watching, eating or wandering
    if (now - m_shotAt < 4.0f)
    {
        const Behavior was = m_shotDuring;
        const bool foundOut = was == Behavior::Stalk || was == Behavior::Ambush || was == Behavior::Observe ||
                              was == Behavior::Lure || was == Behavior::Feed || was == Behavior::Warn ||
                              was == Behavior::Roam || was == Behavior::Investigate || was == Behavior::Search ||
                              was == Behavior::Avoid;
        for (Option& option : m_options)
        {
            float change = 1.0f;
            const char* why = "";
            if (foundOut && option.behavior == was)
            {
                change = 0.25f;
                why = "shot where it was";
            }
            else if ((option.behavior == Behavior::Hunt || option.behavior == Behavior::Attack) && option.target == m_shotBy &&
                     m_traits.temperament != Temperament::Timid)
            {
                change = senses.healthFraction > 0.6f ? 1.2f + 0.6f * m_traits.aggression : 1.0f;
                why = "goes for whoever shot it";
            }
            else if (option.behavior == Behavior::Retreat)
            {
                change = 1.0f + 0.5f * m_traits.fear;
                why = "shot";
            }
            if (change != 1.0f)
            {
                option.considerations.push_back({why, change});
                option.score *= change;
            }
        }
    }

    const float sinceLeft = now - m_leftAt;
    if (sinceLeft < 8.0f && m_leftBehavior != m_behavior && m_leftBehavior != Behavior::Attack &&
        m_leftBehavior != Behavior::Roam)
    {
        for (Option& option : m_options)
        {
            if (option.behavior == m_leftBehavior && option.target == m_leftTarget)
            {
                const float settle = 0.6f + 0.4f * sinceLeft / 8.0f;
                option.considerations.push_back({"only just gave it up", settle});
                option.score *= settle;
            }
        }
    }

    // Made to (Force, a test's)
    if (senses.time < m_forcedUntil)
    {
        for (Option& option : m_options)
        {
            if (option.behavior == m_forced && (m_forcedTarget < 0 || option.target == m_forcedTarget))
            {
                option.score = option.score * 25.0f + 10.0f;
                option.considerations.push_back({"made to (creature_do)", 25.0f});
            }
        }
    }
    std::sort(m_options.begin(), m_options.end(),
              [](const Option& a, const Option& b) { return a.score > b.score; });

    // What it is doing now gets a head start
    const Option* current = nullptr;
    for (const Option& option : m_options)
    {
        if (option.behavior == m_behavior && option.target == m_target)
        {
            current = &option;
            break;
        }
    }
    const Option& best = m_options.front();
    // No head start for wandering
    const float commitment = m_behavior == Behavior::Roam ? 0.0f : Tuning().commitment;
    if (current != nullptr && (current == &best || best.score < current->score + commitment))
    {
        return;
    }
    // Nor a new mind every moment, with nothing pressing
    const bool pressing = best.behavior == Behavior::Attack || best.behavior == Behavior::Retreat || now - m_shotAt < 1.5f || m_behavior == Behavior::Roam || !m_screens.empty();
    if (current != nullptr && !pressing && now - m_leftAt < 2.5f && best.score < current->score * 1.7f)
    {
        return;
    }
    // From one person to another only after a while on the first
    constexpr float kHoldOnSomebody = 4.0f;
    constexpr float kMuchBetter = 0.35f;
    if (current != nullptr && m_target >= 0 && best.target >= 0 && best.target != m_target && now - m_leftAt < kHoldOnSomebody &&
        best.score < current->score + kMuchBetter)
    {
        return;
    }

    // The reason is the considerations of the winner, the strongest first
    std::string reason = Format("%.2f", best.score);
    std::vector<Consideration> ordered = best.considerations;
    std::sort(ordered.begin(), ordered.end(),
              [](const Consideration& a, const Consideration& b) { return a.value > b.value; });
    for (size_t i = 0; i < ordered.size() && i < 3; ++i)
    {
        reason += std::string(i == 0 ? " (" : ", ") + ordered[i].name + Format(" %.2f", ordered[i].value);
    }
    if (!ordered.empty())
    {
        reason += ")";
    }
    Switch(best.behavior, best.target, best.label + " " + reason, now);
}

void CreatureBrain::Switch(Behavior behavior, int target, const std::string& reason, float time)
{
    const Behavior previous = m_behavior;
    if (previous != behavior || m_target != target)
    {
        m_leftBehavior = previous;
        m_leftTarget = m_target;
        m_leftAt = time;
    }
    m_behavior = behavior;
    m_target = target;
    m_behaviorStarted = time;
    m_creeping = false;
    m_arrived = false;
    m_windupStarted = -1.0f;
    m_haveRoamPoint = m_haveRoamPoint && time - m_roamSince < 30.0f;
    m_opening = -1;
    m_openStarted = -1.0f;
    m_searchPlan.clear();
    m_searchStep = 0;
    m_trailOf = -1;
    m_onTrail = false;
    m_lookAroundUntil = 0.0f;
    m_attack = AttackKind::None;
    m_lookBaseSet = false;
    m_unreachableSince = -1.0f;
    m_door = -1;
    if (behavior == Behavior::Retreat)
    {
        m_haveFleePoint = false;
        m_backstage = Backstage::None;
        m_retreatUntil = std::max(time + 6.0f + 6.0f * m_traits.fear, m_withdrawUntil);
        // Going, it may take one swing at whoever is in reach on the way
        m_hitAndRunReady = previous != Behavior::Attack && (m_wary || m_traits.aggression > 0.55f || m_traits.Has(Quirk::HitAndRun));
    }
    if (behavior == Behavior::PlayDead)
    {
        m_haveCrawlSpot = false;
        m_crawlLogged = false;
        m_downWatched = false;
    }
    if (behavior == Behavior::Stalk)
    {
        m_haveStalkPoint = false;
        m_stalkCheckAt = time;
        m_peeking = false;
        m_nextPeekAt = time + 2.0f;
    }
    if (behavior == Behavior::Observe && previous != Behavior::Observe)
    {
        m_retracing = false;
        m_retraceDecided = false;
    }
    if (behavior == Behavior::Attack)
    {
        // It went for them
        if (Track* track = FindTrack(target))
        {
            track->stalked = 0.0f;
        }
    }
    if (behavior == Behavior::Ambush && previous != Behavior::Ambush)
    {
        m_ambushArrived = false;
    }
    if (behavior == Behavior::Flank)
    {
        m_flankStage = 0;
    }
    if (behavior == Behavior::Avoid && previous != Behavior::Avoid)
    {
        m_avoidFleeing = false;
        // A while since it last had to, it is willing to stand and watch again
        if (time - m_avoidLastAt > 60.0f)
        {
            m_avoidPushed = 0;
        }
    }
    if (previous == Behavior::Avoid)
    {
        m_avoidLastAt = time;
    }
    if (behavior == Behavior::Lure && previous != Behavior::Lure)
    {
        m_haveLureSpot = false;
        m_lureSpoken = 0;
        m_lureVoice = -1;
    }
    if (previous == Behavior::Lure && behavior != Behavior::Lure)
    {
        // A trick used is not used again for a while
        m_lastLureAt = m_lureSpoken > 0 ? time : time - Tuning().lureEvery + 8.0f;
    }
    if (behavior == Behavior::Darken && previous != Behavior::Darken)
    {
        m_darkBuilding = -1;
        m_atSwitchSince = -1.0f;
        m_putOut = false;
    }
    if (behavior == Behavior::Bait && previous != Behavior::Bait)
    {
        m_fetching = -1;
        m_haveLeaveSpot = false;
        m_laying = false;
    }
    if ((previous == Behavior::Darken || previous == Behavior::Bait) && behavior != previous)
    {
        m_trick = Trick::None;
    }
    if (behavior == Behavior::PlayDead)
    {
        m_playDeadUntil = time + 12.0f + 25.0f * m_traits.patience;
        ++m_playDeadCount;
        m_hurtWhileDown = false;
        m_downHits = 0;
        m_downDamage = 0.0f;
        m_downHurtBy = -1;
        m_downClearSince = -1.0f;
    }
    if (behavior != Behavior::Retreat)
    {
        m_slinking = false;
    }
    if (previous == Behavior::Feed && behavior != Behavior::Feed)
    {
        // Fed: sated, and soon sleepy
        m_hunger = std::max(m_hunger - 0.7f, 0.0f);
        m_fatigue = std::min(m_fatigue + 0.3f, 1.0f);
    }
    if (behavior == Behavior::Feed && previous != Behavior::Feed)
    {
        m_feedStarted = -1.0f;
        m_baiting = false;
        m_carryingBody = false;
        m_bodyPlaced = false;
        m_bodyShareDecided = false;
        m_toFriends = false;
    }
    if (previous == Behavior::Feed && behavior != Behavior::Feed && m_feedStarted >= 0.0f)
    {
        m_fedUntil = time + 240.0f;
    }
    if (previous == Behavior::Retreat && behavior != Behavior::Retreat)
    {
        m_retreatCooldownUntil = time + 12.0f;
    }
    Log(time, std::string(BehaviorName(previous)) + " -> " + reason);
}

bool CreatureBrain::HasWayTo(const CreatureSenses& senses, const glm::vec3& at, bool feet) const
{
    if (senses.nav == nullptr || senses.ways == 0)
    {
        return true;
    }
    if (m_traits.climbs && senses.ceilingAt)
    {
        const float above = senses.ceilingAt(at);
        if (above > 2.0f && above < 5.2f)
        {
            return true;
        }
    }
    std::vector<glm::vec3> corners;
    if (!senses.nav->FindPath(senses.position, at, corners, nullptr, nullptr, senses.ways) || corners.empty())
    {
        return false;
    }
    const glm::vec3& end = corners.back();
    // Where it only heard or was shot from may be as high as a gun is held
    const float rise = at.y - end.y - (feet ? 0.0f : 1.6f);
    return Horizontal(end, at) < m_traits.strikeReach + 0.2f && rise < senses.verticalReach && rise > -3.2f;
}

bool CreatureBrain::PickFleePoint(const CreatureSenses& senses, glm::vec3& out)
{
    if (senses.nav == nullptr)
    {
        return false;
    }
    float bestScore = -1.0f;
    bool found = false;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 28; ++i)
    {
        glm::vec3 candidate;
        if (!senses.nav->RandomPointNear(senses.position, i < 14 ? 30.0f : i < 22 ? 14.0f : 60.0f, seed, candidate, senses.tall) || IsBlocked(candidate, senses.time))
        {
            continue;
        }
        const float away = Horizontal(candidate, m_threat);
        if (away < 7.0f)
        {
            continue;
        }
        float score = SeenFrom(senses, candidate) ? 0.04f : 1.0f;
        score *= std::clamp(away / 20.0f, 0.3f, 1.0f);
        score *= 0.3f + 0.7f * ShelterOf(senses, candidate);
        if (senses.lightAt)
        {
            score *= 1.1f - 0.5f * std::clamp(senses.lightAt(candidate + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        score *= 1.0f - std::min(Horizontal(candidate, senses.position) / 45.0f, 0.5f);
        // Not past them to get there
        if (Passes(senses.position, candidate, m_threat) < 4.0f)
        {
            score *= 0.15f;
        }
        if (score > bestScore)
        {
            bestScore = score;
            out = candidate;
            found = true;
        }
    }
    return found;
}

bool CreatureBrain::PickCeilingSpot(const CreatureSenses& senses, glm::vec3& out)
{
    // Somewhere with a ceiling it can get up onto, out of everybody's sight
    if (!senses.ceilingAt || senses.nav == nullptr)
    {
        return PickFleePoint(senses, out);
    }
    float best = 0.0f;
    bool found = false;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 32; ++i)
    {
        glm::vec3 candidate;
        if (!senses.nav->RandomPointNear(senses.position, 25.0f, seed, candidate, senses.tall))
        {
            continue;
        }
        const float ceiling = senses.ceilingAt(candidate);
        if (ceiling < 2.2f || ceiling > 4.8f)
        {
            continue;
        }
        float score = SeenFrom(senses, candidate) ? 0.1f : 1.0f;
        score *= 1.0f - std::min(Horizontal(candidate, senses.position) / 40.0f, 0.6f);
        if (senses.lightAt)
        {
            score *= 1.1f - 0.5f * std::clamp(senses.lightAt(candidate + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        if (score > best)
        {
            best = score;
            out = candidate;
            found = true;
        }
    }
    return found;
}

float CreatureBrain::SightRange() const
{
    return Tuning().sightRange * m_traits.perception * std::max(m_traits.sight, 0.0f);
}

float CreatureBrain::CloseSense()
{
    return Tuning().closeSense;
}

float CreatureBrain::Opening(const Track& track, float distance) const
{
    float opening = 1.0f;
    // Looking straight at it
    if (track.watching)
    {
        opening *= 0.2f;
    }
    else if (!track.watchKnown)
    {
        opening *= 0.6f;
    }
    // On somebody else's screen
    if (std::any_of(m_screens.begin(), m_screens.end(), [&](const OnScreen& screen) { return screen.id != track.id; }))
    {
        opening *= 0.6f;
    }
    // With somebody nearby, who would see it happen and come
    if (track.isolation < 10.0f)
    {
        opening *= 1.0f - 0.7f * m_traits.isolationPreference;
    }
    // Close enough that waiting gains nothing
    if (distance < 4.0f)
    {
        opening = 1.0f;
    }
    // Past the end of its patience, any moment is the moment
    const float impatience = std::clamp(track.stalked / m_traits.StalkPatienceSeconds(), 0.0f, 1.0f);
    return std::max(opening, impatience);
}

bool CreatureBrain::SeenFrom(const CreatureSenses& senses, const glm::vec3& point) const
{
    if (!senses.clearLine)
    {
        return false;
    }
    const glm::vec3 body = point + glm::vec3(0.0f, m_traits.bodyMiddle, 0.0f);
    const glm::vec3 top = point + glm::vec3(0.0f, std::max(m_traits.eyeHeight, m_traits.bodyMiddle * 1.5f), 0.0f);
    for (const Track& track : m_tracks)
    {
        if (track.confidence < 0.2f)
        {
            continue;
        }
        const glm::vec3 eye = track.lastKnown + glm::vec3(0.0f, 1.6f, 0.0f);
        if (glm::distance(eye, body) < 45.0f && (senses.clearLine(eye, body) || senses.clearLine(eye, top)))
        {
            return true;
        }
    }
    return false;
}

bool CreatureBrain::BehindThem(const glm::vec3& at, const SensedPlayer& player)
{
    const glm::vec3 fromThem = Flat(at - player.feet);
    const glm::vec3 facing = Flat(player.forward);
    const float gap = glm::length(fromThem);
    return gap > 1e-3f && glm::length(facing) > 1e-3f && glm::dot(glm::normalize(facing), fromThem / gap) < -0.25f;
}

bool CreatureBrain::FindCover(const CreatureSenses& senses, const Track& target, const SensedPlayer* player,
                              glm::vec3& out)
{
    m_cover.clear();
    if (senses.nav == nullptr)
    {
        return false;
    }
    // Where they will be in a moment
    glm::vec3 centre = target.visible && player != nullptr ? player->feet : target.lastKnown;
    const glm::vec3 moving{target.lastVelocity.x, 0.0f, target.lastVelocity.z};
    const float pace = glm::length(moving);
    if (target.visible && pace > 0.5f)
    {
        glm::vec3 ahead;
        if (senses.nav->NearestPoint(centre + moving * 1.5f, 2.0f, ahead, senses.tall))
        {
            centre = ahead;
        }
    }
    glm::vec3 facing{0.0f};
    if (player != nullptr && target.visible)
    {
        facing = glm::vec3(player->forward.x, 0.0f, player->forward.z);
    }
    else if (senses.time - target.lastSeen < 8.0f)
    {
        facing = glm::vec3(target.lastForward.x, 0.0f, target.lastForward.z);
    }
    if (glm::length(facing) > 1e-3f)
    {
        facing = glm::normalize(facing);
    }

    std::vector<glm::vec3> candidates;
    uint32_t seed = static_cast<uint32_t>(m_random.Next());
    for (int i = 0; i < 48; ++i)
    {
        glm::vec3 candidate;
        const bool nearThem = i < 32;
        if (senses.nav->RandomPointNear(nearThem ? centre : senses.position, nearThem ? 22.0f : 12.0f, seed,
                                        candidate, senses.tall))
        {
            candidates.push_back(candidate);
        }
    }
    // One whose body fits the vents hides in them too
    for (int i = 0; i < 6 && senses.crawl != 0; ++i)
    {
        glm::vec3 vent;
        if (PickVentPoint(senses, centre, 22.0f, vent))
        {
            candidates.push_back(vent);
        }
    }
    if (m_haveStalkPoint)
    {
        candidates.push_back(m_stalkPoint);
    }

    float best = 0.0f;
    bool found = false;
    for (const glm::vec3& candidate : candidates)
    {
        const float distance = Horizontal(candidate, centre);
        // Seen a moment ago, it keeps further off for a while
        const bool backingOff = senses.time < m_backOffUntil;
        if (distance < (backingOff ? 10.0f : 6.0f) || distance > (backingOff ? 28.0f : 20.0f))
        {
            continue;
        }
        CoverCandidate scored;
        scored.position = candidate;
        scored.hidden = !SeenFrom(senses, candidate);
        // Out of sight is nearly everything
        float score = scored.hidden ? 1.0f : 0.01f;
        // About eleven metres
        score *= 1.0f - std::min(std::abs(distance - (backingOff ? 18.0f : 11.0f)) / 12.0f, 0.7f);
        // In the dark
        if (senses.lightAt)
        {
            score *= 1.1f - 0.5f * std::clamp(senses.lightAt(candidate + glm::vec3(0.0f, 0.5f, 0.0f)), 0.0f, 1.0f);
        }
        // Behind them rather than in front
        if (glm::length(facing) > 1e-3f)
        {
            const glm::vec3 away = glm::normalize(glm::vec3(candidate.x - centre.x, 0.0f, candidate.z - centre.z));
            // Well behind them is worth a good deal more than somewhere in front
            score *= 0.65f - 0.35f * glm::dot(facing, away);
        }
        // Not on the far side of the map
        score *= 1.0f - std::min(Horizontal(candidate, senses.position) / 40.0f, 0.6f);
        // Against something
        const float shelter = ShelterOf(senses, candidate);
        score *= 0.05f + 0.95f * shelter * shelter;
        if (senses.crawl != 0 && senses.nav->InCrawlspace(candidate))
        {
            score *= 1.5f;
        }
        if (TightCover(senses, candidate, centre))
        {
            score *= 1.6f;
        }
        // The patient wait ahead of somebody on the move, where they are going
        if (pace > 1.0f && m_traits.patience > 0.55f)
        {
            score *= 0.8f + 0.4f * std::max(glm::dot(moving / pace, Flat(candidate - centre)), 0.0f);
        }
        // Not on the far side of them
        {
            const glm::vec2 from{senses.position.x, senses.position.z};
            const glm::vec2 to{candidate.x, candidate.z};
            const glm::vec2 them{centre.x, centre.z};
            const glm::vec2 along = to - from;
            const float length2 = glm::dot(along, along);
            const float t = length2 > 1e-4f ? std::clamp(glm::dot(them - from, along) / length2, 0.0f, 1.0f) : 0.0f;
            const float passes = glm::length(from + along * t - them);
            if (passes < 8.0f)
            {
                const float share = passes / 8.0f;
                score *= 0.02f + 0.98f * share * share;
            }
        }
        if (m_haveStalkPoint && Horizontal(candidate, m_stalkPoint) < 0.5f)
        {
            score *= 1.15f;
        }
        scored.score = score;
        m_cover.push_back(scored);
        if (score > best)
        {
            best = score;
            out = candidate;
            found = true;
        }
    }
    return found;
}

void CreatureBrain::Warm(const glm::vec3& where, float amount)
{
    const int x = static_cast<int>(std::floor(where.x / kHeatCell));
    const int z = static_cast<int>(std::floor(where.z / kHeatCell));
    for (HeatCell& cell : m_heat)
    {
        if (cell.x == x && cell.z == z)
        {
            cell.heat = std::min(cell.heat + amount, 10.0f);
            return;
        }
    }
    // Bounded: a match is not long enough to fill it
    if (m_heat.size() < 512)
    {
        m_heat.push_back({x, z, std::min(amount, 10.0f)});
    }
}

bool CreatureBrain::PickWarmPlace(const CreatureSenses& senses, glm::vec3& out)
{
    if (senses.nav == nullptr)
    {
        return false;
    }
    float total = 0.0f;
    for (const HeatCell& cell : m_heat)
    {
        const glm::vec3 centre{(static_cast<float>(cell.x) + 0.5f) * kHeatCell, senses.position.y,
                               (static_cast<float>(cell.z) + 0.5f) * kHeatCell};
        if (cell.heat > 0.3f && Horizontal(centre, senses.position) < 45.0f)
        {
            total += cell.heat;
        }
    }
    if (total <= 0.0f)
    {
        return false;
    }
    float pick = m_random.Unit() * total;
    for (const HeatCell& cell : m_heat)
    {
        const glm::vec3 centre{(static_cast<float>(cell.x) + 0.5f) * kHeatCell, senses.position.y,
                               (static_cast<float>(cell.z) + 0.5f) * kHeatCell};
        if (cell.heat <= 0.3f || Horizontal(centre, senses.position) >= 45.0f)
        {
            continue;
        }
        pick -= cell.heat;
        if (pick <= 0.0f)
        {
            uint32_t seed = static_cast<uint32_t>(m_random.Next());
            return senses.nav->RandomPointNear(centre, kHeatCell * 0.6f, seed, out, senses.tall);
        }
    }
    return false;
}

float CreatureBrain::HidingHabit() const
{
    return std::min(1.0f, 0.25f * static_cast<float>(m_foundHiding) + 0.1f * static_cast<float>(m_lockersHeard));
}

void CreatureBrain::Suspect(int place, float suspicion, int who)
{
    if (place < 0 || static_cast<size_t>(place) >= m_places.size())
    {
        return;
    }
    PlaceMemory& memory = m_places[static_cast<size_t>(place)];
    if (suspicion > memory.suspicion)
    {
        memory.suspicion = suspicion;
        if (who >= 0)
        {
            memory.suspect = who;
        }
    }
}

void CreatureBrain::PerceivePlaces(const CreatureSenses& senses, float dt)
{
    for (size_t i = 0; i < senses.hidingPlaces.size(); ++i)
    {
        const HidingPlace& place = senses.hidingPlaces[i];
        PlaceMemory& memory = m_places[i];
        memory.suspicion = std::max(memory.suspicion - 0.012f * dt, 0.0f);

        // What it can see of it
        const glm::vec3 door = place.front + glm::vec3(0.0f, 1.0f, 0.0f);
        if (glm::distance(senses.eye, door) > 18.0f || !senses.clearLine || !senses.clearLine(senses.eye, door))
        {
            continue;
        }
        if (!place.shut)
        {
            // Standing open
            memory.suspicion = 0.0f;
            memory.suspect = -1;
            memory.seenShut = false;
            continue;
        }
        if (!memory.seenShut)
        {
            memory.seenShut = true;
            if (m_shutMeansSomebody > 0.3f)
            {
                Log(senses.time, "sees a shut locker");
            }
        }
        Suspect(static_cast<int>(i), 0.1f + 0.8f * m_shutMeansSomebody, -1);
    }
}

bool CreatureBrain::FollowTrail(const CreatureSenses& senses, Track& track)
{
    if (!senses.trail)
    {
        return false;
    }
    if (m_trailOf != track.id)
    {
        // Only what they have trodden since it last had them
        m_trailOf = track.id;
        m_trailMade = std::max(track.lastSeen, track.lastHeard) - 1.0f;
        m_trailSince = senses.time;
        m_onTrail = false;
    }
    // It tires of it in the end
    if (senses.time - m_trailSince > 25.0f + m_traits.persistence)
    {
        m_onTrail = false;
        return false;
    }
    if (!m_onTrail || Horizontal(senses.position, m_trailAt) < 1.3f)
    {
        glm::vec3 print;
        float age = 0.0f;
        if (!senses.trail(track.id, m_onTrail ? m_trailAt : senses.position, senses.time - m_trailMade - 0.05f, print, age))
        {
            if (m_onTrail)
            {
                Log(senses.time, "the prints give out");
                m_searchPlan.clear();
                m_searchStep = 0;
            }
            m_onTrail = false;
            return false;
        }
        if (!m_onTrail)
        {
            Log(senses.time, "finds the prints " + track.name + " left, and follows them");
        }
        m_onTrail = true;
        m_trailAt = print;
        m_trailMade = senses.time - age;
        track.lastKnown = print;
    }
    if (!m_arrived && senses.time - m_trailSince > 3.0f && !senses.routeReached)
    {
        m_onTrail = false;
        m_trailSince = -1.0e6f;
        return false;
    }
    m_goal = "following the prints " + track.name + " left";
    m_intent.move = true;
    m_intent.destination = m_trailAt;
    m_intent.speed = std::min(m_traits.walkSpeed * 1.7f, m_traits.runSpeed);
    // Its head down over them
    m_intent.look = true;
    m_intent.lookAt = m_trailAt;
    return true;
}

void CreatureBrain::PlanSearch(const CreatureSenses& senses, const Track& track)
{
    m_searchPlan.clear();
    m_searchStep = 0;

    // Lockers first, the likeliest first
    std::vector<std::pair<float, int>> places;
    const float habit = std::max(HidingHabit(), senses.learned != nullptr ? senses.learned->Crew().hides * 0.8f : 0.0f);
    for (size_t i = 0; i < senses.hidingPlaces.size(); ++i)
    {
        const PlaceMemory& memory = m_places[i];
        const float distance = Horizontal(senses.hidingPlaces[i].front, track.lastKnown);
        if (distance > 15.0f)
        {
            continue;
        }
        float likely = memory.suspicion;
        if (memory.suspect == track.id)
        {
            likely += 0.3f;
        }
        // Any shut locker on a whim
        if (distance < 5.0f && m_random.Unit() < 0.06f + 0.5f * habit)
        {
            likely = std::max(likely, 0.3f);
        }
        if (likely > 0.25f)
        {
            places.push_back({likely - distance * 0.02f, static_cast<int>(i)});
        }
    }
    std::sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [likely, place] : places)
    {
        m_searchPlan.push_back({senses.hidingPlaces[static_cast<size_t>(place)].front, place});
    }

    // The ground they could have covered
    if (senses.nav != nullptr)
    {
        const glm::vec3 heading = track.lastKnown + track.lastVelocity * 2.0f;
        glm::vec3 centre = track.lastKnown;
        senses.nav->NearestPoint(heading, 3.0f, centre, static_cast<uint16_t>(senses.crawl | senses.tall));
        // One that fits the crawlspaces thinks of them too
        if ((senses.crawl & NavMesh::kCrawl) != 0)
        {
            // The mouth nearest where they were, and down it
            const glm::vec3* nearestMouth = nullptr;
            for (const glm::vec3& mouth : senses.nav->CrawlMouths())
            {
                if (Horizontal(mouth, track.lastKnown) < 10.0f &&
                    (nearestMouth == nullptr || Horizontal(mouth, track.lastKnown) < Horizontal(*nearestMouth, track.lastKnown)))
                {
                    nearestMouth = &mouth;
                }
            }
            if (nearestMouth != nullptr)
            {
                const glm::vec3 mouth = *nearestMouth;
                glm::vec3 near = mouth;
                glm::vec3 deep = mouth;
                float nearest = 1.0e9f;
                float furthest = 0.0f;
                for (int probe = 0; probe < 64; ++probe)
                {
                    const float angle = static_cast<float>(probe % 8) * (glm::two_pi<float>() / 8.0f);
                    const float reach = 1.0f + static_cast<float>(probe / 8);
                    glm::vec3 candidate;
                    if (senses.nav->NearestPoint(mouth + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * reach, 0.8f, candidate, static_cast<uint16_t>(NavMesh::kCrawl | senses.tall)) &&
                        senses.nav->InCrawlspace(candidate))
                    {
                        const float in = Horizontal(candidate, mouth);
                        if (in < nearest)
                        {
                            nearest = in;
                            near = candidate;
                        }
                        if (in > furthest)
                        {
                            furthest = in;
                            deep = candidate;
                        }
                    }
                }
                if (furthest > nearest + 2.0f)
                {
                    m_searchPlan.insert(m_searchPlan.begin(), SearchStop{deep, -1});
                }
                m_searchPlan.insert(m_searchPlan.begin(), SearchStop{near, -1});
                Log(senses.time, Format("means to look down the crawlspace, %.0f m in", std::max(furthest, nearest)) +
                                     (senses.nav->InCrawlspace(near) ? "" : " (only the mouth)"));
            }
        }
        // Back searching the same place, it searches it closer and more thoroughly
        const bool again = Horizontal(centre, m_lastSearchCentre) < 8.0f && senses.time - m_lastSearchAt < 120.0f;
        m_searchRound = again ? std::min(m_searchRound + 1, 3) : 0;
        m_lastSearchCentre = centre;
        m_lastSearchAt = senses.time;
        const float radius = 9.0f / (1.0f + 0.6f * static_cast<float>(m_searchRound));
        const float apart = std::max(4.0f / (1.0f + 0.4f * static_cast<float>(m_searchRound)), 2.0f);
        uint32_t seed = static_cast<uint32_t>(m_random.Next());
        for (int i = 0; i < 16 && m_searchPlan.size() < places.size() + 3 + static_cast<size_t>(m_searchRound); ++i)
        {
            glm::vec3 point;
            if (!senses.nav->RandomPointNear(centre, radius, seed, point, static_cast<uint16_t>(senses.crawl | senses.tall)))
            {
                continue;
            }
            // Spread out
            bool spread = Horizontal(point, senses.position) > apart * 0.75f;
            for (const SearchStop& stop : m_searchPlan)
            {
                spread = spread && Horizontal(point, stop.point) > apart;
            }
            if (spread)
            {
                m_searchPlan.push_back({point, -1});
            }
        }
    }
    Log(senses.time, "searching for " + track.name + Format(": %.0f places, ", static_cast<float>(m_searchPlan.size())) +
                         Format("%.0f of them lockers", static_cast<float>(places.size())));
}

bool CreatureBrain::OpenPlace(const CreatureSenses& senses, int place)
{
    if (place < 0 || static_cast<size_t>(place) >= senses.hidingPlaces.size())
    {
        return false;
    }
    const float now = senses.time;
    const HidingPlace& hidingPlace = senses.hidingPlaces[static_cast<size_t>(place)];
    m_goal = "going to check a locker";
    if (Horizontal(senses.position, hidingPlace.front) > 0.9f)
    {
        m_openStarted = -1.0f;
        m_intent.move = true;
        m_intent.destination = hidingPlace.front;
        m_intent.speed = m_traits.walkSpeed * 1.6f;
        return true;
    }

    // At the door
    m_goal = "opening a locker";
    m_intent.face = true;
    m_intent.facePoint = hidingPlace.inside;
    if (m_openStarted < 0.0f)
    {
        m_openStarted = now;
    }
    m_intent.windup = std::clamp((now - m_openStarted) / 0.6f, 0.0f, 1.0f);
    if (now - m_openStarted < 0.6f)
    {
        return true;
    }
    m_openStarted = -1.0f;
    m_intent.openHidingPlace = place;
    PlaceMemory& memory = m_places[static_cast<size_t>(place)];
    memory.suspicion = 0.0f;
    memory.suspect = -1;
    memory.checkedAt = now;

    // Only now, with the door open, does it know who is inside
    for (const SensedPlayer& player : senses.players)
    {
        if (player.hidden && player.hidingPlace == place && player.alive)
        {
            ++m_foundHiding;
            if (hidingPlace.shut)
            {
                // The lesson
                m_shutMeansSomebody = std::min(1.0f, m_shutMeansSomebody + 0.6f);
            }
            Track& track = TrackFor(player);
            track.confidence = 1.0f;
            track.lastKnown = hidingPlace.front;
            Switch(Behavior::Attack, player.id, "pulls " + player.name + " out of the locker", now);
            m_committedUntil = now + 1.5f;
            return false;
        }
    }
    Log(now, "opens a locker: empty");
    return false;
}

void CreatureBrain::UpdatePlayingDead(const CreatureSenses& senses)
{
    const float now = senses.time;
    m_intent.down = true;
    m_goal = "playing dead";

    const SensedPlayer* closest = nullptr;
    float closestDistance = 1.0e9f;
    int watching = 0;
    int near = 0;
    for (const SensedPlayer& player : senses.players)
    {
        if (!player.alive || player.hidden)
        {
            continue;
        }
        const float distance = Horizontal(senses.position, player.feet);
        if (distance < closestDistance)
        {
            closestDistance = distance;
            closest = &player;
        }
        if (distance < 20.0f)
        {
            ++near;
        }
        if (const Track* track = FindTrack(player.id); track != nullptr && track->watching && distance < 20.0f)
        {
            ++watching;
        }
    }
    const bool seen = near > 0 && SeenFrom(senses, senses.position + glm::vec3(0.0f, 0.3f, 0.0f));

    // Shot lying there
    if (m_hurtWhileDown)
    {
        m_hurtWhileDown = false;
        const float cunning = m_traits.patience + m_traits.stealth;
        const bool faker = m_traits.Has(Quirk::Faker);
        const int canTake = (cunning > 0.9f ? 1 : 0) + (cunning > 1.3f ? 1 : 0) + (faker ? 1 : 0);
        const float canBear = 0.05f + 0.04f * cunning + (faker ? 0.06f : 0.0f);
        if (m_downHits <= canTake && m_downDamage < canBear)
        {
            Log(now, m_downHits == 1 ? "takes the shot without a twitch" : "takes another without a twitch");
            return;
        }
        m_playDeadCount = 99; // and it will not be believed again
        m_haveCrawlSpot = false;
        const SensedPlayer* shooter = m_downHurtBy >= 0 ? FindPlayer(senses, m_downHurtBy) : nullptr;
        const float gap = shooter != nullptr ? Horizontal(senses.position, shooter->feet) : 1.0e9f;
        if (shooter != nullptr && shooter->alive && gap < 5.5f && m_traits.aggression > 0.4f)
        {
            Switch(Behavior::Attack, shooter->id, "shot again; springs at " + shooter->name, now);
            m_committedUntil = now + 1.5f;
            return;
        }
        const bool comesBack = shooter != nullptr && (m_traits.aggression > 0.45f || cunning > 1.2f);
        Switch(Behavior::Retreat, -1, comesBack ? "shot again; bolts, meaning to come back" : "shot again; gives up the act and runs", now);
        m_comeBackFor = comesBack ? shooter->id : -1;
        return;
    }

    // Somebody right over it
    if (closest != nullptr && closestDistance < 2.4f)
    {
        const Track* track = FindTrack(closest->id);
        const bool looking = track != nullptr && track->watching;
        const bool others = watching > (looking ? 1 : 0);
        if (closestDistance < 1.3f || !looking || (!others && m_traits.aggression > 0.4f))
        {
            Switch(Behavior::Attack, closest->id, "springs up at " + closest->name, now);
            m_committedUntil = now + 1.5f;
            return;
        }
        m_goal = "playing dead, somebody standing over it";
    }

    // Somebody near who was looking at it turned their back on it
    if (watching > 0)
    {
        m_downWatched = true;
    }
    if (closest != nullptr && closestDistance < 7.0f && m_traits.aggression > 0.5f && watching == 0 && m_downWatched &&
        now - m_behaviorStarted > 2.0f)
    {
        const Track* track = FindTrack(closest->id);
        if (track != nullptr && track->watchKnown && !track->lookedLooking && track->isolation > 4.0f)
        {
            Switch(Behavior::Attack, closest->id, closest->name + " turns their back; it springs", now);
            m_committedUntil = now + 1.5f;
            return;
        }
    }

    // Seen lying there, but nobody looking at it this moment
    bool lookedAway = near > 0;
    for (const SensedPlayer& player : senses.players)
    {
        const Track* track = FindTrack(player.id);
        if (player.alive && !player.hidden && Horizontal(senses.position, player.feet) < 20.0f &&
            (track == nullptr || !track->watchKnown || track->lookedLooking))
        {
            lookedAway = false;
        }
    }
    const float cunning = m_traits.patience + m_traits.stealth;
    if (seen && lookedAway && now - m_behaviorStarted > 2.0f && (cunning > 1.0f || m_traits.Has(Quirk::Faker)) &&
        closestDistance > 3.0f)
    {
        if (!m_haveCrawlSpot && closest != nullptr && senses.nav != nullptr)
        {
            uint32_t seed = static_cast<uint32_t>(m_random.Next());
            float best = 0.0f;
            for (int i = 0; i < 16; ++i)
            {
                glm::vec3 spot;
                if (!senses.nav->RandomPointNear(senses.position, 6.0f, seed, spot, senses.tall))
                {
                    continue;
                }
                float score = SeenFrom(senses, spot) ? 0.1f : 1.0f;
                score *= std::clamp(Horizontal(spot, closest->feet) - closestDistance + 1.0f, 0.1f, 4.0f);
                score *= 0.3f + 0.7f * ShelterOf(senses, spot);
                if (score > best)
                {
                    best = score;
                    m_crawlSpot = spot;
                    m_haveCrawlSpot = true;
                }
            }
        }
        if (m_haveCrawlSpot && Horizontal(senses.position, m_crawlSpot) > 0.6f)
        {
            if (!m_crawlLogged)
            {
                m_crawlLogged = true;
                Log(now, "drags itself away while nobody is looking");
            }
            m_goal = "playing dead, dragging itself towards cover";
            m_intent.move = true;
            m_intent.destination = m_crawlSpot;
            m_intent.speed = 0.4f;
        }
    }

    // Getting up only when nobody can see it, and has not for a few seconds
    if (seen || watching > 0)
    {
        m_downClearSince = -1.0f;
    }
    else if (m_downClearSince < 0.0f)
    {
        m_downClearSince = now;
    }
    const bool clear = m_downClearSince >= 0.0f && now - m_downClearSince > 3.0f;
    const bool waited = now >= m_playDeadUntil || closestDistance > 25.0f || near == 0;
    if (clear && (waited || now - m_behaviorStarted > 6.0f))
    {
        // Up, and then
        for (const Track& track : m_tracks)
        {
            const SensedPlayer* player = FindPlayer(senses, track.id);
            if (player != nullptr && player->alive && track.hostile && !track.watching && track.isolation > 8.0f &&
                Horizontal(senses.position, player->feet) < 18.0f && m_traits.aggression > 0.55f && m_traits.fear < 0.6f)
            {
                Switch(Behavior::Stalk, track.id, "gets up behind " + track.name, now);
                return;
            }
        }
        Switch(Behavior::Retreat, -1, "gets up unseen and slips away", now);
        m_slinking = true;
        return;
    }
    // Watched for far longer than it can bear
    if (now >= m_playDeadUntil + 25.0f)
    {
        Switch(Behavior::Retreat, -1, "cannot keep it up any longer; bolts", now);
    }
}

void CreatureBrain::Act(const CreatureSenses& senses, float dt)
{
    const float now = senses.time;
    m_intent.move = false;
    m_intent.face = false;
    m_intent.look = false;
    m_intent.windup = 0.0f;
    m_intent.crouch = 0.0f;
    m_intent.down = false;
    m_intent.attack = AttackKind::None;
    m_intent.attackPhase = 0.0f;
    m_intent.strikeKind = AttackKind::None;
    m_intent.grabTarget = -1;
    m_intent.roar = false;
    m_intent.display = false;
    m_intent.openDoor = -1;
    m_intent.closeDoor = -1;
    m_intent.bashDoor = -1;
    m_intent.bashing = false;
    m_intent.holding = m_holding;
    m_intent.climb = false;
    m_intent.drop = false;
    m_intent.mimic = -1;
    m_intent.echo.clear();
    m_intent.putOut = -1;
    m_intent.take = -1;
    m_intent.keep = false;
    m_intent.putDown = false;
    m_intent.leap = false;
    m_intent.eat = -1;
    m_intent.carry = -1;
    m_intent.eatLifted = false;
    // Mending is something it does this tick, like everything else here

    const glm::vec3 eye = senses.eye;
    const auto lookAround = [&](float until)
    {
        if (!m_lookBaseSet)
        {
            m_lookBase = glm::length(senses.forward) > 1e-4f ? senses.forward : glm::vec3(0.0f, 0.0f, -1.0f);
            m_lookBaseSet = true;
        }
        const float angle = std::sin((now - m_behaviorStarted) * 1.1f) * 1.15f;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        m_intent.look = true;
        m_intent.lookAt = eye + glm::vec3(m_lookBase.x * c - m_lookBase.z * s, -0.15f, m_lookBase.x * s + m_lookBase.z * c) * 4.0f;
        return now < until;
    };
    // Its eyes on whoever it is after, when it can see them
    const auto watch = [&](const SensedPlayer& player)
    {
        m_intent.look = true;
        m_intent.lookAt = player.feet + glm::vec3(0.0f, std::max(player.height - 0.25f, 0.3f), 0.0f);
    };

    switch (m_behavior)
    {
    case Behavior::Roam:
    {
        // Trying over to itself what it has heard said
        if (m_traits.Mimics())
        {
            if (m_nextMutterAt < 0.0f)
            {
                m_nextMutterAt = now + m_random.Range(120.0f, 300.0f);
            }
            else if (now >= m_nextMutterAt)
            {
                m_nextMutterAt = now + m_random.Range(240.0f, 540.0f);
                m_intent.mimic = AnyVoice(senses);
            }
        }
        if (PlayWith(senses))
        {
            break;
        }
        if (!m_haveRoamPoint && now >= m_pauseUntil && senses.nav != nullptr)
        {
            // More often than not, towards somewhere it has found people before
            const Temperament temperament = m_traits.temperament;
            const bool prowls = temperament == Temperament::Predator || temperament == Temperament::Curious;
            m_goingHome = false;
            bool hurrying = false;
            // A storm out there
            const bool sheltering = senses.storm > 0.6f && senses.tall == 0 && senses.ceilingAt;
            if (sheltering && senses.ceilingAt(senses.position) < 1.9f)
            {
                uint32_t seed = static_cast<uint32_t>(m_random.Next());
                for (int tries = 0; tries < 400 && !m_haveRoamPoint; ++tries)
                {
                    glm::vec3 point;
                    if (senses.nav->RandomPointNear(senses.position, 60.0f, seed, point, senses.tall) && senses.ceilingAt(point) > 1.9f &&
                        senses.ceilingAt(point) < 6.0f)
                    {
                        m_roamPoint = point;
                        m_haveRoamPoint = true;
                        m_roamWhy = "out of the storm";
                        m_goal = "going in out of the storm";
                        Log(now, "goes in out of the storm");
                    }
                }
            }
            if (m_haveRoamPoint)
            {
                m_goingHome = false;
            }
            else if (m_fatigue > 0.75f)
            {
                // Tired, and nothing about
                const bool shaken = now - m_lastHurt < 240.0f;
                glm::vec3 nook;
                if (PickHidingSpot(senses, shaken ? m_threat : senses.position, nook) && Horizontal(nook, senses.position) < 25.0f &&
                    (!shaken || (Horizontal(nook, m_threat) > 25.0f && ShelterOf(senses, nook) > 0.5f)))
                {
                    m_roamPoint = nook;
                    m_haveRoamPoint = true;
                    m_goingHome = true;
                    m_roamWhy = "somewhere to sleep";
                    m_goal = shaken ? "hurt and tired; going to ground well away" : "tired; looking for somewhere to sleep";
                }
                else if (shaken)
                {
                    uint32_t seed = static_cast<uint32_t>(m_random.Next());
                    const glm::vec3 away = senses.position + Flat(senses.position - m_threat) * (22.0f / std::max(Horizontal(senses.position, m_threat), 1.0f));
                    m_haveRoamPoint = senses.nav->RandomPointNear(away, 10.0f, seed, m_roamPoint, senses.tall);
                    m_roamWhy = "away from where it was hurt";
                    m_goal = "hurt; going well away before it rests";
                }
                else
                {
                    FallAsleep(now, m_random.Range(90.0f, 240.0f));
                    m_goal = "asleep";
                    break;
                }
            }
            else if (now < m_uneasyUntil)
            {
                // Uneasy: about the place where it found nothing, slowly
                uint32_t seed = static_cast<uint32_t>(m_random.Next());
                m_haveRoamPoint = senses.nav->RandomPointNear(m_uneasyAt, 9.0f, seed, m_roamPoint, senses.tall);
                m_roamWhy = "uneasy";
                m_goal = "uneasy, keeping near where " + The(m_uneasyWhy) + " was";
            }
            else if (senses.drawn && (prowls || (temperament == Temperament::Territorial && m_haveHome && Horizontal(m_home, senses.drawnTo) > 60.0f)) &&
                     (m_random.Unit() < 0.85f || Horizontal(senses.position, senses.drawnTo) > 70.0f) && PickNearPeople(senses, m_roamPoint))
            {
                // Never so far off that it is no danger to anybody
                m_haveRoamPoint = true;
                m_roamWhy = "people";
                m_goal = "keeping within reach of people";
                hurrying = Horizontal(senses.position, senses.drawnTo) > 60.0f;
                if (temperament == Temperament::Territorial)
                {
                    m_home = m_roamPoint;
                    m_goal = "moving to other ground";
                }
            }
            else if (temperament == Temperament::Territorial && m_haveHome)
            {
                uint32_t seed = static_cast<uint32_t>(m_random.Next());
                m_haveRoamPoint = senses.nav->RandomPointNear(m_home, kTerritory * 0.75f, seed, m_roamPoint, senses.tall);
                m_goal = "walking its ground";
            }
            else if (!sheltering && senses.crawl != 0 && m_random.Unit() < 0.3f && [&]
                     {
                         // Near itself, or near where people go
                         glm::vec3 near = senses.position;
                         glm::vec3 warm;
                         if (prowls && m_random.Unit() < 0.5f && PickWarmPlace(senses, warm))
                         {
                             near = warm;
                         }
                         return PickVentPoint(senses, near, 45.0f, m_roamPoint);
                     }())
            {
                // Its body fits the vents
                m_haveRoamPoint = true;
                m_roamWhy = "the vents";
                m_goal = "going through the vents";
            }
            else if (prowls && m_random.Unit() < 0.45f + 0.4f * m_hunger && PickWarmPlace(senses, m_roamPoint))
            {
                m_haveRoamPoint = true;
                m_goal = "prowling where people go";
            }
            else if (m_random.Unit() < 0.55f && PickPlaceOfInterest(senses, m_roamPoint))
            {
                m_haveRoamPoint = true;
                m_goal = std::string("going to ") + m_roamWhy;
            }
            else
            {
                uint32_t seed = static_cast<uint32_t>(m_random.Next());
                // On the way it is already facing, rather than back on itself
                float most = -1.0e9f;
                for (int tries = 0; tries < 3; ++tries)
                {
                    glm::vec3 point;
                    if (senses.nav->RandomPointNear(senses.position, 14.0f, seed, point, senses.tall))
                    {
                        const float score = glm::dot(Flat(point - senses.position), senses.forward) + (Horizontal(point, senses.position) < 2.5f ? -1.0f : 0.0f);
                        if (score > most)
                        {
                            most = score;
                            m_roamPoint = point;
                            m_haveRoamPoint = true;
                        }
                    }
                }
                m_roamWhy = "somewhere";
                m_goal = "wandering";
            }
            // A ceiling-dweller takes most legs of it overhead
            m_roamSince = now;
            m_roamGoal = m_goal;
            const auto roofed = [&](const glm::vec3& at)
            {
                const float above = senses.ceilingAt ? senses.ceilingAt(at) : 0.0f;
                return above > 2.2f && above < 4.8f;
            };
            m_roamOverhead = m_traits.Has(Quirk::CeilingDweller) && m_random.Unit() < 0.7f && m_haveRoamPoint &&
                             roofed(senses.position) && roofed(m_roamPoint);
            // Its own pace for this leg of it
            const float pace = m_random.Unit();
            m_roamPace = hurrying ? 2.1f : pace < 0.35f ? 0.65f : pace < 0.85f ? 1.0f : 1.35f;
            // Somewhere another of its kind already is, it leaves to that one
            for (int attempt = 0; m_haveRoamPoint && !m_goingHome && attempt < 4; ++attempt)
            {
                const bool crowded = IsBlocked(m_roamPoint, now) || std::any_of(senses.kin.begin(), senses.kin.end(), [&](const CreatureSenses::Kin& other) {
                    return Horizontal(other.position, m_roamPoint) < 7.0f;
                });
                if (!crowded)
                {
                    break;
                }
                uint32_t seed = static_cast<uint32_t>(m_random.Next());
                m_haveRoamPoint = senses.nav->RandomPointNear(senses.position, 18.0f, seed, m_roamPoint, senses.tall);
            }
        }
        // Sheltering from a storm, under a roof
        if (m_haveRoamPoint && senses.storm > 0.6f && senses.tall == 0 && senses.ceilingAt && senses.ceilingAt(senses.position) > 1.9f &&
            senses.ceilingAt(m_roamPoint) < 1.9f)
        {
            m_haveRoamPoint = false;
            m_pauseUntil = now + 2.0f;
            m_goal = "keeping in out of the storm";
        }
        if (m_haveRoamPoint)
        {
            if (Horizontal(senses.position, m_roamPoint) < 0.8f)
            {
                m_haveRoamPoint = false;
                if (m_goingHome)
                {
                    // There: curled up, asleep
                    m_goingHome = false;
                    FallAsleep(now, m_random.Range(90.0f, 240.0f));
                    break;
                }
                // Up in the vents
                if (senses.crawl != 0 && senses.nav != nullptr && senses.nav->InCrawlspace(senses.position))
                {
                    m_pauseUntil = now + m_random.Range(8.0f, 22.0f);
                    m_goal = "lying up in the vents, listening";
                    Log(now, "lies up in the vents");
                    break;
                }
                StartPastime(senses, now);
            }
            else
            {
                m_goal = m_roamGoal;
                m_intent.move = true;
                m_intent.destination = m_roamPoint;
                m_intent.speed = m_traits.walkSpeed * m_roamPace;
                // Low and quiet on the way, the sneaking sort, even with nobody about
                m_intent.crouch = m_traits.stealth > 0.75f ? 0.4f : 0.0f;
            }
        }
        else if (now < m_pauseUntil)
        {
            switch (m_pastime)
            {
            case Pastime::Listen:
                m_goal = "listening";
                m_intent.look = true;
                m_intent.lookAt = eye + glm::vec3(senses.forward.x, 0.25f, senses.forward.z) * 4.0f +
                                  glm::cross(senses.forward, glm::vec3(0.0f, 1.0f, 0.0f)) * (0.8f * std::sin((now - m_behaviorStarted) * 0.35f));
                break;
            case Pastime::Sniff:
            {
                // Nose to the floor in front of it, working from side to side
                m_goal = "nosing at the floor";
                m_intent.crouch = 0.8f;
                const glm::vec3 across = glm::cross(senses.forward, glm::vec3(0.0f, 1.0f, 0.0f));
                m_intent.look = true;
                m_intent.lookAt = senses.position + senses.forward * 0.9f + across * (0.5f * std::sin((now - m_behaviorStarted) * 2.3f));
                break;
            }
            case Pastime::Rest:
                // Settled down low somewhere dark, head up now and then
                m_goal = "lying low";
                m_intent.crouch = 1.0f;
                if (std::fmod(now - m_behaviorStarted, 7.0f) > 5.5f)
                {
                    lookAround(m_pauseUntil);
                }
                break;
            case Pastime::Watch:
                m_goal = std::string("watching ") + m_roamWhy;
                m_intent.crouch = 0.5f;
                m_intent.face = true;
                m_intent.facePoint = m_watchPoint;
                m_intent.look = true;
                m_intent.lookAt = m_watchPoint + glm::vec3(0.0f, 1.0f, 0.0f);
                break;
            case Pastime::LookAround:
                m_goal = "pausing";
                lookAround(m_pauseUntil);
                break;
            }
        }
        // Eyes on it: it stops, and looks back for them
        if (!m_screens.empty() && m_traits.stealth > 0.35f && !m_asleep)
        {
            if (now - m_feltEyesAt > 25.0f && SeenFor(now) > 0.5f && m_screens.front().distance < 45.0f)
            {
                m_feltEyesAt = now;
                Log(now, "feels eyes on it");
            }
            const SensedPlayer* player = FindPlayer(senses, m_screens.front().id);
            if (now - m_feltEyesAt < 1.4f && player != nullptr)
            {
                m_goal = "feels eyes on it";
                m_intent.move = false;
                m_intent.crouch = 0.6f;
                m_intent.face = true;
                m_intent.facePoint = player->feet;
                watch(*player);
            }
        }
        break;
    }

    case Behavior::Investigate:
    {
        m_goal = "going to look at " + m_interest.what;
        // A scent: along the way they came, nose down, a step at a time
        if (!m_trail.empty())
        {
            if (m_trailIndex >= m_trail.size())
            {
                Log(now, "the scent goes cold");
                m_interest.position = m_trail.back();
                m_trail.clear();
                m_arrived = false;
            }
            else
            {
                const glm::vec3& next = m_trail[m_trailIndex];
                m_interest.position = next;
                const glm::vec3 across = glm::cross(senses.forward, glm::vec3(0.0f, 1.0f, 0.0f));
                m_intent.look = true;
                m_intent.crouch = 0.55f;
                if (now < m_sniffUntil)
                {
                    m_goal = "sniffing at the scent";
                    m_intent.crouch = 0.85f;
                    m_intent.lookAt = senses.position + senses.forward * 0.8f + across * (0.45f * std::sin(now * 2.6f));
                    break;
                }
                if (Horizontal(senses.position, next) < 1.6f)
                {
                    // Fresh again with every step of it
                    ++m_trailIndex;
                    m_interest.time = now;
                    if (m_random.Unit() < 0.3f)
                    {
                        m_sniffUntil = now + m_random.Range(0.8f, 1.8f);
                    }
                    break;
                }
                m_goal = "following a scent";
                m_intent.move = true;
                m_intent.destination = next;
                m_intent.speed = m_traits.walkSpeed * (1.0f + 0.25f * m_hunger);
                m_intent.lookAt = senses.position + Flat(next - senses.position) * 1.2f + across * (0.3f * std::sin(now * 1.7f));
                break;
            }
        }
        // Something new to place
        if (m_orientFor != m_interest.time)
        {
            m_orientFor = m_interest.time;
            m_peeked = false;
            const bool far = Horizontal(senses.position, m_interest.position) > 4.0f;
            // A glimpse it has already stopped and stared at
            const bool heard = m_interest.what != "call" && m_interest.what != "a scent" && m_interest.what != "a glimpse";
            m_orientUntil = far && heard ? now + 0.35f + 0.7f * m_traits.patience : -1.0f;
        }
        if (now < m_orientUntil)
        {
            m_goal = m_peeked ? "peering at where " + The(m_interest.what) + " was" : "turning towards " + The(m_interest.what);
            m_intent.look = true;
            m_intent.lookAt = m_interest.position + glm::vec3(0.0f, 0.8f, 0.0f);
            m_intent.face = true;
            m_intent.facePoint = m_interest.position;
            break;
        }
        // Something new to look at, somewhere else
        if (m_arrived && Horizontal(m_interest.position, m_investigated) > 2.0f)
        {
            m_arrived = false;
            m_opening = -1;
        }
        if (!m_arrived && Horizontal(senses.position, m_interest.position) < 1.4f)
        {
            m_arrived = true;
            m_investigated = m_interest.position;
            m_lookAroundUntil = now + 3.0f;
            m_lookBaseSet = false;
            Log(now, "arrived at " + The(m_interest.what) + ", looking around");
        }
        if (m_arrived && m_opening == -1)
        {
            // Come to look at a noise that was a locker door
            for (size_t i = 0; i < senses.hidingPlaces.size() && m_opening == -1; ++i)
            {
                if (m_places[i].suspicion > 0.3f &&
                    Horizontal(senses.hidingPlaces[i].front, m_interest.position) < 2.5f)
                {
                    m_opening = static_cast<int>(i);
                }
            }
        }
        if (m_arrived && m_opening >= 0)
        {
            if (!OpenPlace(senses, m_opening))
            {
                m_opening = -2; // done with it, whatever it found
                m_lookAroundUntil = now + 2.0f;
            }
        }
        else if (m_arrived)
        {
            m_goal = "looking around";
            if (!lookAround(m_lookAroundUntil) && !m_interest.resolved)
            {
                m_interest.resolved = true;
                m_interest.strength = 0.0f;
                // Nothing -- but it does not believe it
                m_uneasyUntil = now + m_random.Range(18.0f, 40.0f) * (0.6f + 0.6f * m_traits.patience);
                m_uneasyAt = senses.position;
                m_uneasyWhy = m_interest.what;
                Log(now, "found nothing; uneasy");
            }
        }
        else
        {
            // A few metres short, where it can see the place
            const float away = Horizontal(senses.position, m_interest.position);
            if (!m_peeked && m_interest.what != "a glimpse" && away < 4.5f && away > 1.8f && senses.clearLine &&
                senses.clearLine(senses.eye, m_interest.position + glm::vec3(0.0f, 0.7f, 0.0f)))
            {
                m_peeked = true;
                m_orientUntil = now + 0.8f + 0.8f * m_traits.patience;
                Log(now, "peers at where " + The(m_interest.what) + " was");
                break;
            }
            m_intent.move = true;
            m_intent.destination = m_interest.position;
            // A call from one of its own is answered at a run, shooting at a lope
            m_intent.speed = m_interest.what == "call" ? m_traits.runSpeed * 0.9f
                             : m_interest.gunfire      ? std::max(m_traits.walkSpeed * 1.6f, m_traits.runSpeed * 0.65f)
                                                       : m_traits.walkSpeed * 1.4f;
            m_intent.crouch = !m_interest.gunfire && m_traits.stealth > 0.6f ? 0.4f : 0.0f;
            if (m_interest.what == "a glimpse")
            {
                // The stealthy creep over to it
                const bool creeps = m_traits.stealth > 0.45f;
                m_goal = creeps ? "creeping over to what it glimpsed" : "going to see what it glimpsed";
                m_intent.speed = m_traits.walkSpeed * (creeps ? 0.85f : 1.5f);
                m_intent.crouch = creeps ? 0.6f : 0.0f;
            }
            m_intent.look = true;
            m_intent.lookAt = m_interest.position + glm::vec3(0.0f, 0.8f, 0.0f);
        }
        break;
    }

    case Behavior::Hunt:
    {
        Track* track = FindTrack(m_target);
        const SensedPlayer* player = FindPlayer(senses, m_target);
        if (track == nullptr || player == nullptr)
        {
            break;
        }
        if (track->visible)
        {
            m_goal = "chasing " + track->name;
            m_arrived = false;
            watch(*player);
            const float rise = player->feet.y - senses.position.y;
            const float gap = Horizontal(senses.position, player->feet);
            // Up on something it cannot get onto and cannot reach
            const bool tooHigh = rise > senses.verticalReach && gap < 8.0f;
            if (tooHigh && m_traits.climbs)
            {
                m_intent.move = true;
                m_intent.destination = player->feet;
                m_intent.climb = true;
                m_intent.speed = m_traits.runSpeed;
                m_goal = "climbing up after " + track->name;
                break;
            }
            const bool unreachable = gap < 6.0f && rise > 0.45f &&
                                     (tooHigh || (!senses.routeReached && gap > m_traits.strikeReach + 0.3f));
            if (unreachable)
            {
                if (m_unreachableSince < 0.0f)
                {
                    m_unreachableSince = now;
                }
                if (m_outOfReachSince < 0.0f || now - m_outOfReachLast > 2.0f)
                {
                    m_outOfReachSince = now;
                    Log(now, "cannot reach " + track->name + " up there");
                }
                m_outOfReachLast = now;
                m_goal = "pacing under " + track->name + ", out of reach";
                if (now >= m_nextPaceAt && senses.nav != nullptr)
                {
                    // Round the foot of what they are on, at its own level
                    m_pacePoint = senses.position;
                    for (int attempt = 0; attempt < 8; ++attempt)
                    {
                        uint32_t seed = static_cast<uint32_t>(m_random.Next());
                        const glm::vec3 round = senses.position + glm::vec3(m_random.Range(-3.0f, 3.0f), 0.0f, m_random.Range(-3.0f, 3.0f));
                        glm::vec3 point;
                        if (senses.nav->RandomPointNear(round, 2.0f, seed, point, senses.tall) && std::abs(point.y - senses.position.y) < 0.6f &&
                            Horizontal(point, player->feet) > 1.5f)
                        {
                            m_pacePoint = point;
                            break;
                        }
                    }
                    m_nextPaceAt = now + m_random.Range(1.2f, 2.4f);
                }
                if (Horizontal(senses.position, m_pacePoint) > 0.5f)
                {
                    m_intent.move = true;
                    m_intent.destination = m_pacePoint;
                    m_intent.speed = m_traits.walkSpeed * 1.5f;
                }
                if (now >= m_nextRoarAt)
                {
                    m_intent.roar = true;
                    m_nextRoarAt = now + m_random.Range(5.0f, 9.0f);
                    Log(now, "calls the others");
                }
                // A few moments of it, then it gives it up and runs off
                if (now - m_outOfReachSince > 5.0f)
                {
                    m_outOfReachSince = -1.0f;
                    const int who = m_target;
                    Switch(Behavior::Retreat, -1, "cannot get at " + track->name + "; runs off, meaning to come back", now);
                    m_comeBackFor = who;
                    m_committedUntil = now + 3.0f;
                }
                break;
            }
            m_unreachableSince = -1.0f;
            // Up to them, not onto them
            const bool charging = (m_leftBehavior == Behavior::Stalk || m_leftBehavior == Behavior::Ambush ||
                                   m_leftBehavior == Behavior::Lure) && now - m_behaviorStarted < 2.5f;
            if (gap > m_traits.strikeReach * 0.8f)
            {
                m_intent.move = true;
                m_intent.destination = player->feet;
                // It has been shot before and knows a gun held up, and one with nothing in it
                const bool knowsGuns = m_timesShot > 0;
                const bool rushes = knowsGuns && player->gunBusy;
                const bool dodges = knowsGuns && player->gunUp && !player->gunBusy;
                const bool shotAt = now - m_shotAt < 6.0f;
                m_intent.speed = m_traits.runSpeed * (now < m_chargeUntil ? 1.45f : charging || rushes || (shotAt && gap > 12.0f) ? 1.3f : dodges ? 1.15f : 1.0f);
                // Coming in under their eyes it does not run straight down their sights
                const glm::vec3 fromThem = Flat(senses.position - player->feet);
                const bool watched = glm::dot(Flat(player->forward), fromThem) > 0.55f;
                if (watched && !rushes && std::abs(senses.position.y - player->feet.y) < 2.0f && gap > (dodges ? 4.0f : 6.0f) && gap < (shotAt ? 90.0f : 30.0f) && !charging && now >= m_chargeUntil && senses.nav != nullptr)
                {
                    if (now >= m_weaveUntil)
                    {
                        m_weaveSide = m_random.Unit() < 0.8f ? -m_weaveSide : m_weaveSide;
                        m_weaveUntil = now + (dodges ? m_random.Range(0.9f, 1.8f) : m_random.Range(2.0f, 3.5f));
                    }
                    const glm::vec3 slant = glm::angleAxis(glm::radians(dodges ? 58.0f : 40.0f) * m_weaveSide, glm::vec3(0.0f, 1.0f, 0.0f)) * fromThem;
                    glm::vec3 onMesh;
                    if (senses.nav->NearestPoint(player->feet + slant * std::max(gap * 0.6f, 2.5f), 2.0f, onMesh, senses.tall) &&
                        std::abs(onMesh.y - player->feet.y) < 1.5f)
                    {
                        m_intent.destination = onMesh;
                        m_goal = "chasing " + track->name + (dodges ? ", out of their sights" : ", on a slant");
                        // Close, it keeps its eyes on them as it goes
                        if (gap < 14.0f)
                        {
                            m_intent.face = true;
                            m_intent.facePoint = player->feet;
                        }
                    }
                }
            }
            if (gap < 6.0f)
            {
                m_intent.face = true;
                m_intent.facePoint = player->feet;
            }
        }
        else
        {
            // Where they were, pushed a second along the way they were going
            glm::vec3 guess = track->lastKnown + track->lastVelocity * 1.0f;
            glm::vec3 onMesh;
            if (senses.nav != nullptr && senses.nav->NearestPoint(guess, 2.0f, onMesh, static_cast<uint16_t>(senses.crawl | senses.tall)))
            {
                guess = onMesh;
            }
            if (!m_arrived && Horizontal(senses.position, guess) < 1.2f)
            {
                m_arrived = true;
                m_lookAroundUntil = now + 2.5f;
                m_lookBaseSet = false;
                track->lastVelocity = glm::vec3(0.0f);
                // They are not here
                track->confidence = std::min(track->confidence, 0.45f);
                Log(now, "lost " + track->name + ", searching");
            }
            if (m_arrived)
            {
                m_goal = "searching for " + track->name;
                lookAround(m_lookAroundUntil);
            }
            else
            {
                m_goal = "going where " + track->name + " was";
                m_intent.move = true;
                m_intent.destination = guess;
                m_intent.speed = track->confidence > 0.5f ? m_traits.runSpeed : m_traits.walkSpeed * 1.6f;
            }
        }
        break;
    }

    case Behavior::Attack:
    {
        const SensedPlayer* player = FindPlayer(senses, m_target);
        Track* track = FindTrack(m_target);
        if (player == nullptr)
        {
            m_attack = AttackKind::None;
            break;
        }
        const float gap = Horizontal(senses.position, player->feet);
        const float rise = player->feet.y - senses.position.y;
        m_goal = std::string(m_attack == AttackKind::None ? "going for " : "attacking ") + player->name;
        // Hunting together
        if (m_attack == AttackKind::None && now >= m_packRoarAt &&
            std::any_of(senses.kin.begin(), senses.kin.end(), [&](const CreatureSenses::Kin& other) { return other.target == m_target && other.doing == Behavior::Stalk; }))
        {
            m_packRoarAt = now + m_random.Range(5.0f, 9.0f);
            m_intent.roar = true;
            m_goal = "keeping " + player->name + " looking at it, for the other";
            Log(now, "roars at " + player->name + ", holding their eyes while another comes round");
        }
        watch(*player);
        if (senses.onCeiling)
        {
            // Up on the ceiling, going for somebody is letting go on top of them
            m_goal = "dropping onto " + player->name;
            m_intent.climb = true;
            m_intent.drop = true;
            m_intent.dropAt = player->feet;
            if (!m_dropping)
            {
                Log(now, "drops from the ceiling onto " + player->name);
                m_dropping = true;
            }
            break;
        }
        m_dropping = false;
        if (gap > 0.6f)
        {
            m_intent.face = true;
            m_intent.facePoint = player->feet;
        }
        // A blow already under way runs its course
        const float pace = 1.12f - 0.25f * m_traits.aggression;
        if (m_attack != AttackKind::None)
        {
            const AttackTiming timing = TimingOf(m_attack);
            const float t = (now - m_attackStarted) / (timing.duration * pace);
            m_intent.attack = m_attack;
            m_intent.attackPhase = std::clamp(t, 0.0f, 1.0f);
            m_intent.attackSide = m_attackSide;
            m_intent.attackAt = player->feet + glm::vec3(0.0f, std::max(player->height * 0.6f, 0.4f), 0.0f);
            m_intent.windup = t < timing.lands ? t / timing.lands : 0.0f;
            if (m_attack == AttackKind::Lunge && t > 0.3f && t < 0.62f && gap > 0.9f)
            {
                // The leap itself, to be there when the blow lands
                const float left = std::max((timing.lands - t) * timing.duration * pace, 0.05f);
                m_intent.move = true;
                m_intent.leap = true;
                m_intent.destination = player->feet;
                m_intent.speed = std::clamp((gap - 0.9f) / left, m_traits.runSpeed, kLeapSpeed);
            }
            if (!m_attackLanded && t >= timing.lands)
            {
                // The game decides whether it connects
                m_attackLanded = true;
                if (m_attack == AttackKind::Grab)
                {
                    m_intent.grabTarget = m_target;
                }
                else
                {
                    m_intent.strikeTarget = m_target;
                    m_intent.strikeKind = m_attack;
                }
                Log(now, std::string(AttackKindName(m_attack)) + " at " + player->name);
            }
            if (t >= 1.0f)
            {
                if (m_attack == AttackKind::Lunge)
                {
                    m_lungeReadyAt = now + m_random.Range(3.5f, 6.0f);
                }
                // Barely a pause between blows for something that means it
                m_attackCooldownUntil = now + (m_attack == AttackKind::Lunge ? 0.5f : 0.12f + 0.35f * (1.0f - m_traits.aggression));
                m_attack = AttackKind::None;
                if (m_strikeThenFlee || (m_traits.Has(Quirk::HitAndRun) && m_attackLanded && gap < m_traits.strikeReach + 0.8f && now >= m_nextHitAndRunAt && m_random.Unit() < 0.7f))
                {
                    m_strikeThenFlee = false;
                    const int victim = m_target;
                    Switch(Behavior::Retreat, -1, "and away, out of their sight", now);
                    m_retreatUntil = now + m_random.Range(5.0f, 8.0f);
                    m_awayAfterBlowUntil = now + 3.5f;
                    m_nextHitAndRunAt = now + m_random.Range(14.0f, 22.0f);
                    m_comeBackFor = m_traits.aggression > 0.35f ? victim : -1;
                }
            }
            break;
        }

        const bool canRise = rise < senses.verticalReach && rise > -1.6f;
        if (now >= m_attackCooldownUntil && canRise)
        {
            if (gap < m_traits.strikeReach)
            {
                // Somebody on their own is somebody to take away
                const bool alone = track != nullptr && track->isolation > 6.0f;
                const float grabChance = (alone ? 0.4f : 0.12f) * (0.5f + m_traits.isolationPreference) *
                                         (player->feet.y - senses.position.y < 0.6f ? 1.0f : 0.0f);
                if (m_traits.Captures() && m_holding < 0 && !player->hidden && m_random.Unit() < grabChance)
                {
                    StartAttack(AttackKind::Grab, player->feet, now);
                }
                else
                {
                    StartAttack(m_random.Unit() < 0.55f ? AttackKind::Swipe : AttackKind::Bite, player->feet, now);
                }
                m_committedUntil = now + TimingOf(m_attack).duration * pace;
                break;
            }
            const glm::vec3 toward = player->feet - senses.position;
            const bool facing = glm::dot(glm::normalize(glm::vec3(toward.x, 0.0f, toward.z)), senses.forward) > 0.8f;
            if (gap > 2.6f && gap < m_traits.strikeReach + kLeapPast && now >= m_lungeReadyAt && std::abs(rise) < 0.8f && facing && !OutOfItsReach(senses, *player) &&
                (!senses.clearLine || senses.clearLine(eye, player->feet + glm::vec3(0.0f, 1.0f, 0.0f))))
            {
                StartAttack(AttackKind::Lunge, player->feet, now);
                m_committedUntil = now + TimingOf(AttackKind::Lunge).duration * pace;
                break;
            }
        }
        if (gap > m_traits.strikeReach * 0.8f)
        {
            m_intent.move = true;
            m_intent.destination = player->feet;
            m_intent.speed = m_traits.runSpeed;
        }
        break;
    }

    case Behavior::Drag:
    {
        const SensedPlayer* victim = FindPlayer(senses, m_holding);
        if (victim == nullptr || !victim->alive)
        {
            OnReleased(now, "nothing left to hold");
            break;
        }
        m_intent.holding = m_holding;
        if (!m_haveDragPoint)
        {
            m_haveDragPoint = PickDragPoint(senses, m_holding, m_dragPoint);
            if (!m_haveDragPoint)
            {
                m_dragArrived = true;
            }
            else
            {
                Log(now, "drags " + victim->name + Format(" away, %.0f m", Horizontal(senses.position, m_dragPoint)));
            }
        }
        if (!m_dragArrived && (Horizontal(senses.position, m_dragPoint) < 1.3f || now - m_holdStarted > 16.0f))
        {
            m_dragArrived = true;
            Log(now, "arrived with " + victim->name);
        }
        if (!m_dragArrived)
        {
            m_goal = "dragging " + victim->name + " away";
            m_intent.move = true;
            m_intent.destination = m_dragPoint;
            m_intent.speed = m_traits.runSpeed * 0.9f;
            break;
        }
        // Away from the others it pins them down and mauls them, there
        if (m_goal.rfind("mauling", 0) != 0)
        {
            Log(now, "pins " + victim->name + " down");
        }
        m_goal = "mauling " + victim->name;
        m_intent.crouch = 0.7f;
        m_intent.face = true;
        m_intent.facePoint = victim->feet;
        break;
    }

    case Behavior::Retreat:
    {
        if (m_hitAndRunReady && now - m_behaviorStarted < 2.5f)
        {
            for (const Track& track : m_tracks)
            {
                const SensedPlayer* player = FindPlayer(senses, track.id);
                if (player == nullptr || !player->alive || !track.visible || !track.hostile ||
                    Horizontal(senses.position, player->feet) > m_traits.strikeReach + 0.3f ||
                    (senses.clearLine && !senses.clearLine(senses.eye, player->feet + glm::vec3(0.0f, 1.0f, 0.0f))))
                {
                    continue;
                }
                m_hitAndRunReady = false;
                m_strikeThenFlee = true;
                const int who = track.id;
                const glm::vec3 feet = player->feet;
                Switch(Behavior::Attack, who, "one blow on the way out", now);
                StartAttack(AttackKind::Swipe, feet, now);
                m_committedUntil = now + TimingOf(AttackKind::Swipe).duration;
                break;
            }
            if (m_behavior != Behavior::Retreat)
            {
                break;
            }
        }
        // Withdrawing at the director's asking, and whole
        if (!m_haveFleePoint && now < m_withdrawUntil && senses.healthFraction > 0.5f && senses.nav != nullptr)
        {
            m_backstage = Backstage::None;
            if ((senses.crawl & NavMesh::kCrawl) != 0)
            {
                const glm::vec3* mouth = nullptr;
                for (const glm::vec3& candidate : senses.nav->CrawlMouths())
                {
                    if (Horizontal(candidate, senses.position) < 40.0f &&
                        (mouth == nullptr || Horizontal(candidate, senses.position) < Horizontal(*mouth, senses.position)))
                    {
                        mouth = &candidate;
                    }
                }
                for (int probe = 0; mouth != nullptr && probe < 64 && m_backstage == Backstage::None; ++probe)
                {
                    const float angle = static_cast<float>(probe % 8) * (glm::two_pi<float>() / 8.0f);
                    const float reach = 6.0f - static_cast<float>(probe / 8) * 0.6f;
                    glm::vec3 inside;
                    if (senses.nav->NearestPoint(*mouth + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * reach, 0.8f, inside, static_cast<uint16_t>(NavMesh::kCrawl | senses.tall)) &&
                        senses.nav->InCrawlspace(inside))
                    {
                        m_fleePoint = inside;
                        m_haveFleePoint = true;
                        m_backstage = Backstage::Crawlspace;
                        Log(now, "goes down a crawlspace, out of the way");
                    }
                }
            }
            if (m_backstage == Backstage::None && m_traits.climbs && m_ceilingTries < 3 && PickCeilingSpot(senses, m_fleePoint))
            {
                m_haveFleePoint = true;
                m_backstage = Backstage::Ceiling;
                m_ceilingSince = now;
                m_ceilingArrived = -1.0f;
                ++m_ceilingTries;
                Log(now, "goes up out of the way, onto the ceiling");
            }
        }
        if (now >= m_withdrawUntil)
        {
            m_backstage = Backstage::None;
        }
        if (m_backstage == Backstage::Ceiling)
        {
            m_intent.climb = true;
            // Not up there yet, long after setting off
            if (senses.onCeiling)
            {
                m_ceilingTries = 0;
            }
            else if (Horizontal(senses.position, m_fleePoint) > 1.5f && now - m_ceilingSince > 40.0f)
            {
                m_ceilingSince = now - 34.0f; // As good as there
            }
            else if (Horizontal(senses.position, m_fleePoint) <= 1.5f && now - m_ceilingSince > 6.0f && m_ceilingArrived < 0.0f)
            {
                m_ceilingArrived = now;
            }
            else if (m_ceilingArrived >= 0.0f && now - m_ceilingArrived > 6.0f)
            {
                Log(now, "cannot get up onto the ceiling there; somewhere else");
                m_backstage = Backstage::None;
                m_haveFleePoint = false;
                m_intent.climb = false;
            }
        }
        // Backstage and arrived
        if (m_backstage != Backstage::None && m_haveFleePoint && Horizontal(senses.position, m_fleePoint) <= 1.0f &&
            now >= m_backstageMoveAt && senses.nav != nullptr && (m_backstage != Backstage::Ceiling || senses.onCeiling))
        {
            m_backstageMoveAt = now + m_random.Range(6.0f, 14.0f);
            uint32_t seed = static_cast<uint32_t>(m_random.Next());
            glm::vec3 next;
            const uint16_t allowed = m_backstage == Backstage::Crawlspace ? NavMesh::kCrawl : 0;
            if (senses.nav->RandomPointNear(senses.position, 5.0f, seed, next, static_cast<uint16_t>(allowed | senses.tall)) &&
                (m_backstage != Backstage::Crawlspace || senses.nav->InCrawlspace(next)))
            {
                m_fleePoint = next;
            }
        }
        // Away after a blow, meaning to come back
        if (!m_haveFleePoint && m_comeBackFor >= 0 && now >= m_boltUntil)
        {
            const Track* victim = FindTrack(m_comeBackFor);
            if (victim != nullptr && PickHidingSpot(senses, victim->lastKnown, m_fleePoint))
            {
                m_haveFleePoint = true;
            }
        }
        // Got there, or run long enough
        if (m_comeBackFor >= 0 && ((m_haveFleePoint && Horizontal(senses.position, m_fleePoint) <= 1.2f) || now >= m_retreatUntil) &&
            senses.healthFraction > 0.3f && now >= m_boltUntil + 2.0f)
        {
            const int who = m_comeBackFor;
            m_comeBackFor = -1;
            if (const Track* victim = FindTrack(who); victim != nullptr && victim->confidence > 0.2f)
            {
                Switch(Behavior::Stalk, who, "comes round at " + victim->name + " again", now);
                break;
            }
        }
        if (!m_haveFleePoint)
        {
            m_haveFleePoint = PickFleePoint(senses, m_fleePoint);
            if (m_haveFleePoint)
            {
                Log(now, Format("retreating to %.0f, %.0f", m_fleePoint.x, m_fleePoint.z));
            }
        }
        // Right under where it means to go up
        const float near = m_backstage == Backstage::Ceiling && !senses.onCeiling ? 0.35f : 1.0f;
        if (m_haveFleePoint && Horizontal(senses.position, m_fleePoint) > near)
        {
            m_goal = m_backstage != Backstage::None ? "moving about out of the way" : m_slinking ? "slinking away" : "getting away";
            m_intent.move = true;
            m_intent.destination = m_fleePoint;
            // At a run until it is well away and out of everybody's sight
            const bool pressed = now - m_lastHurt < 6.0f || !m_screens.empty() || SeenFrom(senses, senses.position) ||
                                 std::any_of(senses.players.begin(), senses.players.end(), [&](const SensedPlayer& player) {
                                     return player.alive && !m_slinking && Horizontal(player.feet, senses.position) < 16.0f;
                                 });
            m_intent.speed = now < m_boltUntil ? m_traits.runSpeed * 1.4f : pressed ? m_traits.runSpeed * 1.15f : m_slinking || now < m_withdrawUntil ? m_traits.walkSpeed * 1.2f : m_traits.runSpeed * 1.1f;
            m_intent.crouch = m_slinking && !pressed ? 0.8f : 0.0f;
        }
        else
        {
            // Arrived, and they can see it here after all
            if (m_backstage == Backstage::None && now >= m_stalkCheckAt && senses.nav != nullptr)
            {
                m_stalkCheckAt = now + 0.8f;
                if (SeenFrom(senses, senses.position) && (m_threatened || m_comeBackFor >= 0 || now - m_lastHurt < 15.0f))
                {
                    glm::vec3 better;
                    if (PickFleePoint(senses, better) && Horizontal(better, senses.position) > 2.0f)
                    {
                        m_fleePoint = better;
                        Log(now, "seen where it is hiding; moves on");
                        break;
                    }
                }
            }
            m_goal = m_backstage == Backstage::Crawlspace ? "in the crawlspace, out of the way"
                     : m_backstage == Backstage::Ceiling    ? "up on the ceiling, out of the way"
                                                            : "hiding";
            lookAround(1.0e9f);
        }
        break;
    }

    case Behavior::Stalk:
    {
        Track* track = FindTrack(m_target);
        const SensedPlayer* player = FindPlayer(senses, m_target);
        if (track == nullptr || player == nullptr)
        {
            break;
        }
        track->stalked += dt;
        m_intent.crouch = 1.0f;
        const glm::vec3 them = track->visible ? player->feet : track->lastKnown;
        if (track->visible)
        {
            watch(*player);
        }

        // Whether where it is waiting is still cover
        if (now >= m_stalkCheckAt)
        {
            m_stalkCheckAt = now + (track->visible ? 0.3f : 0.7f);
            if (senses.onCeiling)
            {
                // Overhead, nobody sees it who is not looking up at it
                m_stalkExposed = std::any_of(m_tracks.begin(), m_tracks.end(), [&](const Track& other) {
                    return other.watching && Horizontal(other.lastKnown, senses.position) < 25.0f;
                });
            }
            else
            {
                m_stalkExposed = SeenFrom(senses, senses.position) || m_litBy >= 0;
            }
            const float fromThem = m_haveStalkPoint ? Horizontal(m_stalkPoint, them) : 0.0f;
            // Hunting together
            const CreatureSenses::Kin* partner = nullptr;
            for (const CreatureSenses::Kin& other : senses.kin)
            {
                if (other.target == m_target && (other.doing == Behavior::Attack || other.doing == Behavior::Hunt) &&
                    Horizontal(other.position, them) < Horizontal(senses.position, them) + 4.0f)
                {
                    partner = &other;
                }
            }
            glm::vec3 behind;
            if (partner != nullptr && senses.nav != nullptr &&
                senses.nav->NearestPoint(them + Flat(them - partner->position) * (8.0f / std::max(Horizontal(them, partner->position), 0.5f)), 3.0f, behind, senses.tall))
            {
                if (!m_pincer)
                {
                    Log(now, "goes round behind " + track->name + " while another keeps them busy");
                }
                m_pincer = true;
                m_stalkPoint = behind;
                m_haveStalkPoint = true;
                m_goal = "going round behind " + track->name + ", the other in front of them";
            }
            else
            {
                m_pincer = false;
            }
            if (!m_pincer && (!m_haveStalkPoint || fromThem < 5.0f || fromThem > (now < m_backOffUntil ? 30.0f : 22.0f) || SeenFrom(senses, m_stalkPoint)))
            {
                glm::vec3 point;
                if (FindCover(senses, *track, player, point))
                {
                    if (!m_haveStalkPoint || Horizontal(point, m_stalkPoint) > 1.0f)
                    {
                        Log(now, Format("moving to cover %.0f m from ", Horizontal(point, them)) + track->name);
                    }
                    m_stalkPoint = point;
                    m_haveStalkPoint = true;
                }
            }
        }

        // Out at the edge of their screen in the dark, only its moving would be noticed
        {
            const OnScreen* screen = ScreenOf(track->id);
            if (screen == nullptr)
            {
                m_heldStill = std::max(m_heldStill - dt * 0.5f, 0.0f);
            }
            const bool dim = senses.lightAt && m_litBy < 0 && screen != nullptr && senses.lightAt(senses.position + glm::vec3(0.0f, 0.5f, 0.0f)) < 0.4f;
            const bool holds = dim && screen->off > 0.4f && screen->distance > 8.0f && m_heldStill < 3.5f && !m_pincer && !senses.onCeiling &&
                               m_angerAt < 0.0f;
            if (holds != m_holdingStill && holds)
            {
                Log(now, "holds dead still at the edge of " + track->name + "'s view");
            }
            m_holdingStill = holds;
            if (holds)
            {
                m_heldStill += dt;
                m_goal = "holding dead still at the edge of " + track->name + "'s view";
                m_intent.face = true;
                m_intent.facePoint = them;
                break;
            }
        }

        // Seen: it is not there to be looked at
        {
            const float away = Horizontal(senses.position, them);
            // Not going round behind them while another of its kind holds their eyes
            const bool spotted = m_stalkExposed && track->visible && track->watching && !m_pincer;
            if (spotted)
            {
                if (!m_stareWasExposed)
                {
                    Log(now, track->name + " sees it; it slips away");
                    m_backOffUntil = now + m_random.Range(8.0f, 14.0f);
                    m_haveStalkPoint = false;
                    m_stalkCheckAt = now;
                }
                m_stalkSpotted += dt;
            }
            else
            {
                m_stalkSpotted = std::max(m_stalkSpotted - dt * 0.15f, 0.0f);
            }
            m_stareWasExposed = spotted;
            const float bears = 4.0f + 3.0f * m_traits.patience;
            if (m_angerAt < 0.0f && spotted && (m_stalkSpotted > bears || (away < 4.0f && now - m_behaviorStarted > 2.0f)))
            {
                m_angerAt = now + m_random.Range(0.6f, 1.1f);
                Log(now, Format("stared at too long (%.1f s): it stops, and stares back at ", m_stalkSpotted) + track->name);
            }
            if (m_angerAt >= 0.0f)
            {
                if (now >= m_angerAt)
                {
                    m_angerAt = -1.0f;
                    m_stalkSpotted = 0.0f;
                    m_angeredUntil = now + 15.0f;
                    m_angeredBy = track->id;
                    m_intent.roar = true;
                    Switch(Behavior::Hunt, track->id, "angered by being stared at: it comes for " + track->name, now);
                    break;
                }
                m_goal = "staring back at " + track->name;
                m_intent.crouch = 0.2f;
                m_intent.face = true;
                m_intent.facePoint = them;
                watch(*player);
                break;
            }
        }

        // Creeping up behind them
        {
            // How far, measured
            const glm::vec3 fromThem = Flat(senses.position - them);
            const float gap = Horizontal(senses.position, them);
            const glm::vec3 theirFacing = Flat(player->forward);
            const float behindness = gap > 1e-3f && glm::length(theirFacing) > 1e-3f ? glm::dot(theirFacing, fromThem) : 1.0f;
            const bool canCreep = track->visible && !track->watching && behindness < -0.25f && gap < 16.0f &&
                                  gap > m_traits.strikeReach && !senses.onCeiling && !OutOfItsReach(senses, *player);
            if (m_creeping && (!track->visible || track->watching || behindness > 0.15f))
            {
                m_creeping = false;
                m_nextCreepAt = now + m_random.Range(2.0f, 4.0f);
                if (track->watching)
                {
                    // Caught in the open
                    m_haveStalkPoint = false;
                    m_stalkCheckAt = now;
                    m_backOffUntil = now + m_random.Range(8.0f, 14.0f);
                    Log(now, track->name + " turns round; it slips away");
                }
            }
            else if (!m_creeping && canCreep && now >= m_nextCreepAt && now - m_behaviorStarted > 0.25f)
            {
                m_creeping = true;
                m_peeking = false;
                Log(now, "creeps up behind " + track->name);
            }
            if (m_creeping)
            {
                m_goal = "creeping up behind " + track->name;
                m_intent.move = true;
                m_intent.destination = them;
                // Quicker over the open ground while it is on nobody's screen
                m_intent.speed = m_traits.walkSpeed * (gap > 7.0f ? (UnseenFor(now) > 0.4f ? 1.7f : 1.15f) : 0.8f);
                m_intent.crouch = 1.0f;
                watch(*player);
                break;
            }
        }

        // A knocker, hidden, raps on the wall now and then
        if (m_traits.Has(Quirk::Knocker) && !m_stalkExposed && !track->visible && now >= m_nextKnockAt)
        {
            m_nextKnockAt = now + m_random.Range(10.0f, 20.0f);
            m_intent.echo = "World/door_bash";
            Log(now, "knocks on the wall");
        }

        // Peeking
        const bool inCover = m_haveStalkPoint && Horizontal(senses.position, m_stalkPoint) <= 1.3f && !m_stalkExposed;
        const auto overhead = [&](const glm::vec3& point)
        {
            if (!m_traits.climbs || !senses.ceilingAt)
            {
                return false;
            }
            const float ceiling = senses.ceilingAt(point);
            return ceiling > 2.2f && ceiling < 4.8f;
        };
        if (senses.onCeiling && m_haveStalkPoint && overhead(m_stalkPoint))
        {
            m_intent.climb = true;
        }
        // Not while they were looking its way when it last saw them
        const bool lookingThisWay = track->watchKnown && track->lookedLooking && now - track->lastSeen < 3.0f;
        if (!m_peeking && inCover && !senses.onCeiling && !m_stalkExposed && !lookingThisWay && now >= m_nextPeekAt &&
            senses.nav != nullptr && senses.clearLine)
        {
            const glm::vec3 theirEye = them + glm::vec3(0.0f, 1.6f, 0.0f);
            uint32_t seed = static_cast<uint32_t>(m_random.Next());
            float nearest = 1.0e9f;
            for (int i = 0; i < 10; ++i)
            {
                glm::vec3 spot;
                if (senses.nav->RandomPointNear(m_stalkPoint, 3.0f, seed, spot, senses.tall) &&
                    senses.clearLine(spot + glm::vec3(0.0f, m_traits.eyeHeight, 0.0f), theirEye) &&
                    Horizontal(spot, m_stalkPoint) < nearest)
                {
                    nearest = Horizontal(spot, m_stalkPoint);
                    m_peekPoint = spot;
                    m_peeking = true;
                }
            }
            m_peekUntil = -1.0f;
            m_nextPeekAt = now + m_random.Range(2.5f, 5.0f);
            if (m_peeking)
            {
                Log(now, "peeks out at " + track->name);
            }
        }
        if (m_peeking && track->watching)
        {
            // Caught looking
            m_peeking = false;
            m_nextPeekAt = now + m_random.Range(3.5f, 7.0f);
            Log(now, track->name + " is looking this way; it ducks back");
        }
        if (m_peeking)
        {
            m_goal = "peeking at " + track->name;
            m_intent.crouch = 1.0f;
            if (Horizontal(senses.position, m_peekPoint) > 0.5f && m_peekUntil < 0.0f)
            {
                m_intent.move = true;
                m_intent.destination = m_peekPoint;
                m_intent.speed = m_traits.walkSpeed;
            }
            else
            {
                if (m_peekUntil < 0.0f)
                {
                    m_peekUntil = now + 1.2f;
                }
                m_intent.face = true;
                m_intent.facePoint = them;
                if (now >= m_peekUntil)
                {
                    m_peeking = false;
                    m_nextPeekAt = now + m_random.Range(2.5f, 5.0f);
                }
            }
        }
        else if (m_haveStalkPoint && Horizontal(senses.position, m_stalkPoint) > (m_stalkExposed ? 0.3f : 1.3f))
        {
            // Out in the open where they can see it, it gets out of sight, fast
            m_intent.move = true;
            m_intent.destination = m_stalkPoint;
            if (m_stalkExposed)
            {
                m_goal = "getting out of " + track->name + "'s sight";
                m_intent.speed = m_traits.runSpeed * 0.95f;
                m_intent.crouch = 0.4f;
            }
            else
            {
                m_goal = "creeping to cover near " + track->name;
                m_intent.speed = m_traits.walkSpeed * 1.3f;
            }
        }
        else if (!m_haveStalkPoint && m_stalkExposed)
        {
            // No cover anywhere near them, and in their sight where it stands
            glm::vec3 spot;
            if (now >= m_stalkCheckAt - 0.35f && PickHidingSpot(senses, them, spot))
            {
                m_stalkPoint = spot;
                m_haveStalkPoint = true;
                Log(now, "no cover near " + track->name + "; backs off out of sight");
            }
            m_goal = "no cover near " + track->name + ", backing off";
            m_intent.face = true;
            m_intent.facePoint = them;
        }
        else
        {
            m_goal = m_haveStalkPoint ? "watching " + track->name + " from cover"
                                      : "holding still out of sight, watching " + track->name;
            m_intent.face = true;
            // Out of their sight, facing the way they would come
            if (!track->visible && now >= m_wayTowardAt)
            {
                m_wayTowardAt = now + 0.5f;
                m_wayToward = WayToward(senses, senses.position, them);
            }
            m_intent.facePoint = track->visible ? them : m_wayToward;
            if (!track->visible)
            {
                m_intent.look = true;
                m_intent.lookAt = m_intent.facePoint + glm::vec3(0.0f, 1.0f, 0.0f);
            }
            // One that climbs watches from overhead where it can, where nobody looks
            if (m_haveStalkPoint && overhead(senses.position))
            {
                m_intent.climb = true;
            }
        }
        break;
    }

    case Behavior::PlayDead:
        UpdatePlayingDead(senses);
        break;

    case Behavior::Darken:
        ActDarken(senses);
        break;

    case Behavior::Bait:
        ActBait(senses);
        break;

    case Behavior::Feed:
    {
        if (m_baiting)
        {
            // Lying low near the body, watching it
            m_goal = "lying in wait by a body";
            m_intent.crouch = 1.0f;
            if (Horizontal(senses.position, m_baitSpot) > 0.8f)
            {
                m_intent.move = true;
                m_intent.destination = m_baitSpot;
                m_intent.speed = m_traits.walkSpeed;
            }
            else
            {
                m_intent.face = true;
                m_intent.facePoint = m_meal;
                m_intent.look = true;
                m_intent.lookAt = m_meal + glm::vec3(0.0f, 0.3f, 0.0f);
            }
            if (now - m_feedStarted > 45.0f + 60.0f * m_traits.patience)
            {
                Switch(Behavior::Roam, -1, "nobody came for the body", now);
            }
            break;
        }
        // The body as it is now
        const BodySense* meal = nullptr;
        for (const BodySense& body : senses.bodies)
        {
            if ((m_mealId >= 0 && body.id == m_mealId) || (m_mealId < 0 && Horizontal(body.at, m_meal) < 2.0f))
            {
                meal = &body;
            }
        }
        if (meal == nullptr || meal->meat <= 0.06f || (meal->carriedBy >= 0 && meal->carriedBy != senses.selfId))
        {
            m_carryingBody = false;
            const bool gone = meal == nullptr || meal->meat <= 0.06f;
            if (m_feedStarted >= 0.0f)
            {
                m_fedUntil = now + 90.0f;
            }
            Switch(Behavior::Roam, -1, gone ? "nothing left of the body" : "another of its kind has taken the body", now);
            break;
        }
        m_meal = meal->at;
        const bool inMyJaws = meal->carriedBy == senses.selfId && senses.selfId >= 0;

        // Is it safe to eat here?
        float threatGap = 1.0e9f;
        glm::vec3 threatAt{0.0f};
        for (const Track& track : m_tracks)
        {
            if (!(track.visible || (track.confidence > 0.35f && now - std::max(track.lastSeen, track.lastHeard) < 15.0f)))
            {
                continue;
            }
            const float gap = Horizontal(track.lastKnown, m_meal);
            if (gap < threatGap)
            {
                threatGap = gap;
                threatAt = track.lastKnown;
            }
        }
        const bool unsafe = threatGap < 22.0f;

        // Where to eat it
        if (!m_carryingBody && !m_bodyPlaced && Horizontal(senses.position, m_meal) < 2.5f)
        {
            const bool canDrag = m_traits.mass >= CreatureTraits::kDragsFrom;
            if (!m_bodyShareDecided && canDrag)
            {
                m_bodyShareDecided = true;
                const CreatureSenses::Kin* friendNear = nullptr;
                for (const CreatureSenses::Kin& other : senses.kin)
                {
                    if (Horizontal(other.position, m_meal) < 35.0f && Horizontal(other.position, m_meal) > 4.0f &&
                        (friendNear == nullptr || Horizontal(other.position, m_meal) < Horizontal(friendNear->position, m_meal)))
                    {
                        friendNear = &other;
                    }
                }
                const float share = 0.4f / std::sqrt(static_cast<float>(std::max<size_t>(senses.kin.size(), 1)));
                if (friendNear != nullptr && m_traits.temperament != Temperament::Territorial && m_random.Unit() < share &&
                    senses.nav != nullptr && senses.nav->NearestPoint(friendNear->position + Flat(m_meal - friendNear->position) * 2.0f, 2.5f, m_bodyTo, senses.tall))
                {
                    m_carryingBody = true;
                    m_toFriends = true;
                    Log(now, "takes the body to another of its kind");
                }
            }
            if (!m_carryingBody && unsafe && canDrag)
            {
                if (PickHidingSpot(senses, threatAt, m_bodyTo))
                {
                    m_carryingBody = true;
                    Log(now, "not safe here; drags the body away out of sight");
                }
            }
        }
        if (m_carryingBody)
        {
            // Somebody right on top of it
            if (threatGap < 5.0f && m_feedStarted < 0.0f && !inMyJaws)
            {
                m_carryingBody = false;
            }
            else if (!inMyJaws && Horizontal(senses.position, m_meal) > 1.3f)
            {
                m_goal = "going to a body";
                m_intent.move = true;
                m_intent.destination = m_meal;
                m_intent.speed = m_traits.walkSpeed * 1.5f;
                break;
            }
            else
            {
                m_intent.carry = meal->id;
                m_goal = m_toFriends ? "taking a body to the others" : "dragging a body away";
                m_intent.move = true;
                m_intent.destination = m_bodyTo;
                // It is heavy
                m_intent.speed = m_traits.walkSpeed * 1.25f;
                m_intent.crouch = 0.6f;
                if (Horizontal(senses.position, m_bodyTo) < 1.4f)
                {
                    m_carryingBody = false;
                    m_bodyPlaced = true;
                    m_intent.carry = -1; // put down here
                    m_intent.move = false;
                    Log(now, "puts the body down");
                }
                break;
            }
        }

        // Up to it, near enough to get its head down in it
        const float eatFrom = std::clamp((m_traits.strikeReach - 1.0f) * 0.8f, 0.45f, 1.2f);
        if (Horizontal(senses.position, m_meal) > eatFrom + 0.2f)
        {
            m_goal = "going to a body";
            m_intent.move = true;
            m_intent.destination = m_meal;
            m_intent.speed = m_traits.walkSpeed * 1.4f;
            break;
        }
        if (m_feedStarted < 0.0f)
        {
            m_feedStarted = now;
            m_biteMovedAt = -1.0e9f;
            Log(now, "feeds on a body");
        }
        // Head down in it, tearing, moving about the body now and then
        if (now - m_biteMovedAt > 3.0f)
        {
            const bool first = m_biteMovedAt < 0.0f;
            m_biteMovedAt = now;
            const float angle = m_random.Unit() * glm::two_pi<float>();
            const glm::vec3 from = first ? m_meal : m_biteAt;
            glm::vec3 next = from + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * m_random.Range(0.1f, 0.25f);
            const glm::vec3 off = next - m_meal;
            if (glm::length(glm::vec2(off.x, off.z)) > 0.45f)
            {
                next = m_meal + glm::normalize(glm::vec3(off.x, 0.0f, off.z)) * 0.45f;
            }
            m_biteAt = glm::vec3(next.x, m_meal.y, next.z);
        }
        m_goal = "feeding";
        m_intent.crouch = 1.0f;
        m_intent.face = true;
        m_intent.facePoint = m_biteAt;
        // Mostly head down and tearing
        const float cycle = std::fmod(now - m_feedStarted, 7.0f);
        m_intent.eat = meal->id;
        m_intent.attackAt = m_biteAt + glm::vec3(0.0f, 0.1f, 0.0f);
        if (cycle < 5.4f)
        {
            m_intent.look = true;
            m_intent.lookAt = m_biteAt;
            if (std::fmod(now - m_feedStarted, 2.4f) < 0.02f)
            {
                m_intent.echo = "Creature/bite";
            }
        }
        else
        {
            m_intent.eatLifted = true;
            lookAround(now + 1.0f);
        }
        if (now - m_feedStarted > 18.0f + 20.0f * m_traits.aggression || meal->meat <= 0.08f)
        {
            glm::vec3 spot;
            if (meal->meat > 0.08f && ((m_traits.stealth > 0.55f && m_traits.patience > 0.45f) || m_traits.Has(Quirk::Baiter)) &&
                PickHidingSpot(senses, m_meal, spot))
            {
                m_baiting = true;
                m_baitSpot = spot;
                m_feedStarted = now;
                Log(now, "leaves the body, and lies low near it");
            }
            else
            {
                Switch(Behavior::Roam, -1, meal->meat <= 0.08f ? "has picked the body clean" : "has fed", now);
            }
        }
        break;
    }

    case Behavior::Ambush:
        ActAmbush(senses, dt);
        break;

    case Behavior::Flank:
        ActFlank(senses, dt);
        break;

    case Behavior::Lure:
        ActLure(senses, dt);
        break;

    case Behavior::Observe:
    {
        Track* track = FindTrack(m_target);
        const SensedPlayer* player = FindPlayer(senses, m_target);
        if (track == nullptr || player == nullptr)
        {
            break;
        }
        track->observed += dt;
        const float distance = Horizontal(senses.position, player->feet);
        watch(*player);
        m_intent.face = true;
        m_intent.facePoint = player->feet;
        // Pressed: they have come right up to it for all its giving ground
        if (now < m_shyUntil && senses.nav != nullptr)
        {
            // Getting away from somebody who pressed it
            m_goal = "getting away from " + track->name;
            m_intent.face = false;
            m_intent.move = true;
            m_intent.destination = m_shyTo;
            m_intent.speed = m_traits.runSpeed * 0.8f;
            if (Horizontal(senses.position, m_shyTo) < 1.0f)
            {
                m_shyUntil = -1.0f;
            }
            break;
        }
        if (distance < 3.0f && senses.nav != nullptr)
        {
            glm::vec3 away = Flat(senses.position - player->feet);
            away = glm::length(away) > 1e-3f ? glm::normalize(away) : glm::vec3(0.0f, 0.0f, 1.0f);
            glm::vec3 room;
            const bool cornered = !senses.nav->NearestPoint(senses.position + away * 4.0f, 1.0f, room, senses.tall) ||
                                  Horizontal(room, senses.position) < 2.5f;
            if ((m_traits.aggression > 0.5f || cornered) && track->noWaySince < 0.0f)
            {
                track->hostile = true;
                Switch(Behavior::Attack, track->id, track->name + " came too close" + std::string(cornered ? ", and it is cornered" : ""), now);
                return;
            }
            glm::vec3 to;
            if (senses.nav->NearestPoint(senses.position + away * 8.0f, 3.0f, to, senses.tall))
            {
                m_shyTo = to;
                m_shyUntil = now + 4.0f;
                Log(now, track->name + " came too close; it gets away");
            }
            break;
        }
        // Near enough to see them well
        if (distance < 5.0f && senses.nav != nullptr)
        {
            m_goal = "backing away from " + track->name;
            glm::vec3 away = senses.position - player->feet;
            away.y = 0.0f;
            away = glm::length(away) > 1e-3f ? glm::normalize(away) : glm::vec3(0.0f, 0.0f, 1.0f);
            glm::vec3 back;
            // Backwards, still facing them
            if (senses.nav->NearestPoint(senses.position + away * 3.0f, 2.0f, back, senses.tall))
            {
                m_intent.move = true;
                m_intent.destination = back;
                m_intent.speed = m_traits.walkSpeed * 1.3f;
            }
        }
        else if (distance > 10.0f || m_retracing)
        {
            // Gone on ahead
            if (!m_retraceDecided)
            {
                m_retraceDecided = true;
                m_retracing = m_traits.curiosity > 0.45f && track->trail.size() >= 6 && m_random.Unit() < 0.35f + 0.4f * m_traits.curiosity;
                if (m_retracing)
                {
                    // From the step nearest it, onwards
                    m_retraceStep = 0;
                    float nearest = 1.0e9f;
                    for (size_t k = 0; k < track->trail.size(); ++k)
                    {
                        const float gap = Horizontal(track->trail[k].at, senses.position);
                        if (gap < nearest)
                        {
                            nearest = gap;
                            m_retraceStep = k;
                        }
                    }
                    m_retraceWaitUntil = -1.0f;
                    Log(now, "walks where " + track->name + " walked, step for step");
                }
            }
            if (m_retracing && m_retraceStep < track->trail.size() && distance > 4.0f)
            {
                const Track::Step& step = track->trail[m_retraceStep];
                m_goal = "following in " + track->name + "'s footsteps";
                m_intent.face = false;
                m_intent.crouch = step.height < 1.35f ? 1.0f : 0.0f;
                if (now < m_retraceWaitUntil)
                {
                    // Stood where they stood, as long as they stood there
                    m_goal = "standing where " + track->name + " stood";
                    watch(*player);
                    break;
                }
                if (Horizontal(senses.position, step.at) < 0.6f)
                {
                    // Their pause at this step, if they paused
                    if (m_retraceStep + 1 < track->trail.size())
                    {
                        const Track::Step& next = track->trail[m_retraceStep + 1];
                        if (Horizontal(next.at, step.at) < 0.5f)
                        {
                            m_retraceWaitUntil = now + std::min(next.time - step.time, 6.0f);
                        }
                    }
                    ++m_retraceStep;
                    break;
                }
                m_intent.move = true;
                m_intent.destination = step.at;
                // As fast as they went between these two steps, as near as it can
                float pace = m_traits.walkSpeed;
                if (m_retraceStep > 0)
                {
                    const Track::Step& before = track->trail[m_retraceStep - 1];
                    const float took = std::max(step.time - before.time, 0.2f);
                    pace = std::clamp(Horizontal(step.at, before.at) / took, m_traits.walkSpeed * 0.5f, m_traits.runSpeed * 0.7f);
                }
                m_intent.speed = pace;
                break;
            }
            m_retracing = false;
            m_goal = "following " + track->name + ", watching";
            m_intent.move = true;
            m_intent.destination = player->feet;
            m_intent.speed = m_traits.walkSpeed;
            m_intent.face = false;
        }
        else
        {
            // Copying them
            m_goal = m_litBy == track->id ? "staring into " + track->name + "'s light" : "watching " + track->name;
            const bool copies = m_traits.curiosity > 0.45f;
            if (copies)
            {
                if (player->height < 1.35f)
                {
                    m_intent.crouch = 1.0f;
                    m_goal = "getting down as " + track->name + " does";
                }
                glm::vec3 pace = Flat(player->velocity) * glm::length(glm::vec2(player->velocity.x, player->velocity.z));
                // Looked at, it is their reflection
                const bool reflection = track->watching;
                if (reflection)
                {
                    const glm::vec3 between = Flat(senses.position - player->feet);
                    if (glm::length(between) > 1e-3f)
                    {
                        pace -= 2.0f * between * glm::dot(pace, between);
                    }
                }
                const float speed = glm::length(pace);
                glm::vec3 step;
                if (speed > 0.6f && senses.nav != nullptr && senses.nav->NearestPoint(senses.position + pace * 0.8f, 1.5f, step, senses.tall))
                {
                    m_intent.move = true;
                    m_intent.destination = step;
                    m_intent.speed = std::min(speed, m_traits.walkSpeed * 1.4f);
                    m_goal = reflection ? "moving as " + track->name + "'s reflection would" : "moving as " + track->name + " moves";
                }
                else if (speed < 0.2f)
                {
                    // Head on one side
                    const glm::vec3 across = glm::cross(Flat(player->feet - senses.position), glm::vec3(0.0f, 1.0f, 0.0f));
                    if (glm::length(across) > 1e-3f)
                    {
                        m_intent.lookAt += glm::normalize(across) * 0.35f * std::sin(now * 0.7f);
                    }
                }
                for (const Heard& heard : m_heard)
                {
                    if (heard.noise.player == track->id && heard.time > m_lastEchoAt + 0.5f && now - heard.time > 0.8f &&
                        now - heard.time < 2.5f && now - m_lastEchoAt > 6.0f &&
                        (heard.noise.kind == NoiseKind::Door || heard.noise.kind == NoiseKind::Item ||
                         heard.noise.kind == NoiseKind::Impact))
                    {
                        m_intent.echo = heard.noise.kind == NoiseKind::Door   ? "World/door_slam"
                                        : heard.noise.kind == NoiseKind::Item ? "World/drop"
                                                                              : "World/door_bash";
                        m_lastEchoAt = now;
                        Log(now, "makes back the sound " + track->name + " made");
                        break;
                    }
                }
            }
        }
        break;
    }

    case Behavior::Avoid:
    {
        Track* track = FindTrack(m_target);
        const SensedPlayer* player = FindPlayer(senses, m_target);
        if (track == nullptr || player == nullptr)
        {
            break;
        }
        const glm::vec3 them = track->visible ? player->feet : track->lastKnown;
        const float distance = Horizontal(senses.position, them);
        m_threat = them;
        // Wherever they are is somewhere to keep clear of for a while after
        RememberDanger(them, now + 45.0f);
        if (!m_avoidFleeing && distance < 10.0f)
        {
            m_avoidFleeing = true;
            m_haveFleePoint = false;
            ++m_avoidPushed;
            if (m_avoidPushed == 3)
            {
                Log(now, "has had enough of " + track->name + " and leaves");
                RememberDanger(them, now + 120.0f);
            }
        }
        else if (m_avoidFleeing && (distance > 18.0f || (!track->visible && distance > 12.0f)))
        {
            m_avoidFleeing = false;
        }
        const bool leaving = m_avoidPushed >= 3;
        const bool stale = m_haveFleePoint && (Horizontal(m_fleePoint, them) < distance + 2.0f ||
                                               Horizontal(senses.position, m_fleePoint) < 1.0f);
        if ((m_avoidFleeing || leaving) && (!m_haveFleePoint || stale))
        {
            m_haveFleePoint = PickFleePoint(senses, m_fleePoint);
        }
        if ((m_avoidFleeing || leaving) && m_haveFleePoint)
        {
            m_goal = leaving ? "leaving, away from " + track->name : "keeping away from " + track->name;
            m_intent.move = true;
            m_intent.destination = m_fleePoint;
            m_intent.speed = distance < 12.0f || track->watching ? m_traits.runSpeed : m_traits.walkSpeed * 1.4f;
        }
        else
        {
            // Far enough
            m_goal = "watching " + track->name + " from a distance";
            watch(*player);
            m_intent.face = true;
            m_intent.facePoint = them;
        }
        // Cornered: they are close and staying close, and it is getting nowhere
        m_cornered = distance < 3.0f ? m_cornered + dt : std::max(m_cornered - dt, 0.0f);
        break;
    }

    case Behavior::Warn:
    {
        Track* track = FindTrack(m_target);
        const SensedPlayer* player = FindPlayer(senses, m_target);
        if (track == nullptr || player == nullptr)
        {
            break;
        }
        // Up on its legs, facing them, holding its ground
        m_goal = "warning " + track->name + " off its ground";
        watch(*player);
        m_intent.face = true;
        m_intent.facePoint = player->feet;
        m_intent.crouch = 0.0f;
        if (now - track->warnedAt > 3.5f)
        {
            if (now - track->warnedAt > 30.0f)
            {
                Log(now, "warns " + track->name + " off its ground");
            }
            track->warnedAt = now;
            m_intent.display = true;
        }
        break;
    }

    case Behavior::Search:
    {
        Track* track = FindTrack(m_target);
        if (track == nullptr)
        {
            break;
        }
        if (FollowTrail(senses, *track))
        {
            break;
        }
        if (m_searchPlan.empty() && m_searchStep == 0)
        {
            PlanSearch(senses, *track);
            if (m_searchPlan.empty())
            {
                m_searchStep = 1; // nowhere to look
            }
        }
        if (m_searchStep >= m_searchPlan.size())
        {
            // Everywhere it could think of, and nothing
            if (m_searchRound < 2 && m_traits.persistence > 16.0f && !m_searchPlan.empty())
            {
                Log(now, "not satisfied; looks again, closer");
                PlanSearch(senses, *track);
                if (!m_searchPlan.empty())
                {
                    break;
                }
            }
            Log(now, "gives up looking for " + track->name);
            track->confidence = 0.0f;
            Switch(Behavior::Roam, -1, "nothing found", now);
            break;
        }
        const SearchStop& stop = m_searchPlan[m_searchStep];
        if (stop.place >= 0)
        {
            if (!OpenPlace(senses, stop.place))
            {
                if (m_behavior != Behavior::Search)
                {
                    break; // it found somebody, and is going for them
                }
                ++m_searchStep;
                m_arrived = false;
            }
            break;
        }
        m_goal = "searching for " + track->name;
        if (m_searchStopIndex != static_cast<int>(m_searchStep))
        {
            m_searchStopIndex = static_cast<int>(m_searchStep);
            m_searchStopSince = now;
        }
        const float allowed = 6.0f + Horizontal(senses.position, stop.point) / std::max(m_traits.walkSpeed * 1.6f, 0.5f) * 1.5f;
        const bool unreachable = !m_arrived && !senses.routeReached && now - m_searchStopSince > 2.0f;
        if (!m_arrived && (unreachable || now - m_searchStopSince > std::max(allowed, 12.0f)))
        {
            Log(now, unreachable ? "cannot get to one of the places; on to the next" : "taking too long to get there; on to the next");
            ++m_searchStep;
            m_searchStopIndex = -1;
            break;
        }
        // There, and at the same height
        if (!m_arrived && Horizontal(senses.position, stop.point) < 1.2f && std::abs(senses.position.y - stop.point.y) < 1.0f)
        {
            m_arrived = true;
            m_lookAroundUntil = now + 1.6f;
            m_lookBaseSet = false;
        }
        if (m_arrived)
        {
            if (!lookAround(m_lookAroundUntil))
            {
                ++m_searchStep;
                m_arrived = false;
            }
        }
        else
        {
            m_intent.move = true;
            m_intent.destination = stop.point;
            // Far off, it hurries there
            const float far = glm::smoothstep(6.0f, 14.0f, Horizontal(senses.position, stop.point));
            m_intent.speed = glm::mix(m_traits.walkSpeed * 1.6f, std::max(m_traits.walkSpeed * 1.6f, m_traits.runSpeed * 0.7f), far);
        }
        break;
    }
    }

    if ((m_behavior == Behavior::Roam || m_behavior == Behavior::Investigate) && now < m_alertUntil &&
        now - m_alertStarted > 0.5f + 1.2f * m_traits.stealth + 0.9f * m_traits.patience)
    {
        m_alertUntil = -1.0f;
        m_alertIgnoreUntil = now + 10.0f;
        // Not when it already knows who is over there
        const bool known = std::any_of(m_tracks.begin(), m_tracks.end(), [&](const Track& track) {
            return track.confidence > 0.5f && Horizontal(track.lastKnown, m_alertFeet) < 5.0f;
        });
        if (!known && (m_interest.resolved || m_interest.strength < 0.6f))
        {
            m_interest = {m_alertFeet, 0.6f, now, "a glimpse", false};
            Log(now, "cannot make it out; goes to look");
        }
    }
    if ((m_behavior == Behavior::Roam || m_behavior == Behavior::Investigate) && now < m_alertUntil)
    {
        m_intent.move = false;
        m_intent.look = true;
        m_intent.lookAt = m_alertPoint + glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::vec3 toward = m_alertPoint - senses.position;
        const glm::vec3 flat{toward.x, 0.0f, toward.z};
        if (glm::length(flat) > 0.5f && glm::dot(glm::normalize(flat), senses.forward) < 0.3f)
        {
            m_intent.face = true;
            m_intent.facePoint = m_alertPoint;
        }
        m_goal = "something caught its eye";
    }

    // Started at something: stock still a moment, staring at where it was
    if (now < m_startUntil)
    {
        const bool still = m_behavior == Behavior::Roam || m_behavior == Behavior::Investigate || m_behavior == Behavior::Observe || m_behavior == Behavior::Feed ||
                           m_behavior == Behavior::Search || m_behavior == Behavior::Darken || m_behavior == Behavior::Bait;
        const bool over = m_behavior == Behavior::Hunt || m_behavior == Behavior::Attack || m_behavior == Behavior::Drag || m_behavior == Behavior::Retreat ||
                          m_behavior == Behavior::PlayDead || m_attack != AttackKind::None || m_holding >= 0;
        if (over)
        {
            m_startUntil = -1.0f;
        }
        else
        {
            m_intent.look = true;
            m_intent.lookAt = m_startFrom + glm::vec3(0.0f, 1.2f, 0.0f);
            if (still)
            {
                m_intent.move = false;
                m_intent.face = false;
                m_intent.eatLifted = m_intent.eat >= 0;
                m_intent.crouch = std::max(m_intent.crouch, 0.45f * m_startStrength);
                m_goal = "startled";
            }
        }
    }

    // A shrieker, having seen somebody
    if (m_shriekPending)
    {
        m_shriekPending = false;
        m_intent.roar = true;
        Log(now, "shrieks");
    }
    // A ceiling-dweller goes about overhead when it wanders
    if (m_behavior == Behavior::Roam && m_roamOverhead && m_traits.climbs)
    {
        m_intent.climb = true;
    }
    if (m_behavior == Behavior::Hunt && m_traits.climbs && m_intent.move && now - m_shotAt < 8.0f && senses.ceilingAt)
    {
        const auto roofed = [&](const glm::vec3& at)
        {
            const float above = senses.ceilingAt(at);
            return above > 2.2f && above < 4.8f;
        };
        if (roofed(senses.position) && roofed(m_intent.destination))
        {
            if (!senses.onCeiling && !m_intent.climb)
            {
                m_goal += "; up overhead, out of the line of fire";
            }
            m_intent.climb = true;
        }
    }

    // A shut door across its way
    DoorSense door;
    // Too big for a door, it leaves doors alone
    const bool doorAhead = m_intent.move && senses.tall == 0 && DoorInTheWay(senses, door);
    if (doorAhead && door.index == m_doorGivenUp && now < m_doorGivenUpUntil)
    {
        // One it has given up on is as good as a wall
        if (now >= m_doorWallAt)
        {
            OnStuck(now);
            m_doorWallAt = now + 1.0f;
        }
        m_intent.move = false;
        m_door = -1;
    }
    else if (doorAhead && (!door.locked || door.airlock) && door.index == m_doorPulled && m_doorPulls >= 3 && now - m_doorPullsSince < 15.0f)
    {
        // Pulled at three times and still shut
        m_doorGivenUpTimes = door.index == m_doorGivenUp && now < m_doorGivenUpUntil + 120.0f ? m_doorGivenUpTimes + 1 : 0;
        Log(now, m_doorGivenUpTimes > 0 ? "the door will not open, again; leaves it be" : "the door will not open; gives it up");
        m_doorGivenUp = door.index;
        m_doorGivenUpUntil = now + 30.0f * static_cast<float>(1 << std::min(m_doorGivenUpTimes * 2, 4));
        m_doorPulled = -1;
        m_doorPulls = 0;
        OnStuck(now);
        m_intent.move = false;
    }
    else if (doorAhead && door.locked && !door.airlock && m_traits.mass < CreatureTraits::kBreaksFrom)
    {
        Log(now, "a locked door, and too small to break it");
        m_doorGivenUp = door.index;
        m_doorGivenUpUntil = now + 120.0f;
        OnStuck(now);
        m_intent.move = false;
    }
    else if (doorAhead && door.airlock && door.cycling)
    {
        // An airlock cycling, its air changing over
        const glm::vec3 middle = (door.a + door.b) * 0.5f;
        m_intent.move = false;
        m_intent.face = true;
        m_intent.facePoint = middle;
        m_goal = "waiting for the airlock to cycle";
        m_door = -1;
        m_doorStarted = now;
    }
    else if (doorAhead)
    {
        if (m_door != door.index)
        {
            m_door = door.index;
            m_doorStarted = now;
            m_nextBash = now + 0.8f;
            // How long a shut door holds it
            m_doorOpenAfter = m_random.Range(0.6f, 1.2f) * (m_traits.climbs ? 0.85f : 1.15f);
            Log(now, door.locked ? "a locked door in the way" : "a door in the way");
        }
        const glm::vec3 middle = (door.a + door.b) * 0.5f;
        m_intent.move = false;
        m_intent.face = true;
        m_intent.facePoint = middle;
        m_intent.look = true;
        m_intent.lookAt = middle + glm::vec3(0.0f, 1.0f, 0.0f);
        if (!door.locked || door.airlock)
        {
            m_goal = "pulling a door open";
            if (now - m_doorStarted > m_doorOpenAfter)
            {
                if (m_doorPulled != door.index || now - m_doorPullsSince > 15.0f)
                {
                    m_doorPulled = door.index;
                    m_doorPulls = 0;
                    m_doorPullsSince = now;
                }
                ++m_doorPulls;
                m_intent.openDoor = door.index;
                m_openedDoor = door.index;
                m_openedFrom = senses.position;
                m_openedAt = now;
                m_door = -1;
            }
        }
        else
        {
            m_goal = "breaking a door down";
            m_intent.bashing = true;
            if (now >= m_nextBash)
            {
                m_intent.bashDoor = door.index;
                m_nextBash = now + m_random.Range(1.1f, 1.5f);
            }
        }
    }
    else if (!m_intent.move)
    {
        m_door = -1;
    }

    // Through a door it opened, going carefully
    if (m_openedDoor >= 0)
    {
        const DoorSense* opened = nullptr;
        for (const DoorSense& candidate : senses.doors)
        {
            if (candidate.index == m_openedDoor)
            {
                opened = &candidate;
            }
        }
        const bool careful = m_behavior == Behavior::Stalk || m_behavior == Behavior::Retreat || m_behavior == Behavior::Ambush ||
                             m_behavior == Behavior::Flank || m_behavior == Behavior::Lure || m_behavior == Behavior::Search ||
                             m_behavior == Behavior::Roam;
        if (opened == nullptr || now - m_openedAt > 10.0f)
        {
            m_openedDoor = -1;
        }
        else if (!opened->shut)
        {
            const glm::vec3 middle = (opened->a + opened->b) * 0.5f;
            const bool through = glm::dot(Flat(senses.position - middle), Flat(m_openedFrom - middle)) < 0.0f;
            const float away = Horizontal(senses.position, middle);
            if (through && away > 1.7f && away < 4.0f)
            {
                if (careful && m_traits.stealth > 0.45f && m_random.Unit() < 0.4f + 0.6f * m_traits.stealth)
                {
                    m_intent.closeDoor = m_openedDoor;
                    Log(now, "pulls the door shut behind it");
                }
                m_openedDoor = -1;
            }
        }
    }

    if (m_intent.move)
    {
        m_lookBaseSet = false;
    }

    // Moving in the vents, it is heard
    if (m_intent.move && m_intent.echo.empty() && senses.crawl != 0 && senses.nav != nullptr && now >= m_nextVentNoiseAt)
    {
        m_nextVentNoiseAt = now + 0.8f;
        if (!m_creeping && !KeepsQuiet() && senses.nav->InCrawlspace(senses.position))
        {
            const bool careful = m_behavior == Behavior::Stalk || m_behavior == Behavior::Ambush;
            if (m_random.Unit() < (careful ? 0.35f * (1.0f - m_traits.stealth) : 0.55f))
            {
                m_intent.echo = "World/vent_thump";
                m_nextVentNoiseAt = now + m_random.Range(1.2f, 3.5f);
            }
        }
    }
}

} // namespace pred
