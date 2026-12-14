// The creature, as the game runs it: navigation, spawning, senses, noises, strikes, and the tools for
// looking inside its head.
//
// A separate file from PredationGame.cpp because that file is already the length of a short book,
// and this is one subject with a clear edge: everything here is about the creature and nothing else
// needs to read it.

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/Primitives.h"
#include "Engine/Render/Sdf.h"

#include "Engine/Core/CVar.h"
#include "Engine/Animation/IK.h"
#include "Engine/Core/Log.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Render/DebugDraw.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace pred
{
namespace
{

// None, for now: a game starts empty and a creature is made on purpose with spawn_creature. Set this
// to have them arrive on their own again, the way a real round will.
CVar<int> cv_aiCreatures{"ai.creatures", 1, "How many creatures arrive on their own in a new game (0: none, use spawn_creature)"};
CVar<float> cv_aiReturn{"ai.return_seconds", 0.0f,
                        "After a creature dies, roughly how long before another comes, somewhere nobody is (0: never)"};
// For trying each kind out: every new creature is made this temperament, whatever its seed would give.
CVar<std::string> cv_aiTemperament{"ai.temperament", "",
                                   "Make every new creature predator, territorial, timid or curious whatever its seed says; "
                                   "empty for the seed's own"};
CVar<int> cv_aiSeed{"ai.seed", 0,
                    "The seed a new game's creature is made from; 0 picks a different one each game"};
CVar<float> cv_aiArrival{"ai.arrival_seconds", 40.0f,
                         "Roughly how long into a game the creature arrives; 0 for straight away"};
CVar<float> cv_aiArriveIndoors{"ai.arrive_indoors", 0.75f,
                               "At a site, how often a creature arriving comes out somewhere inside a building rather than anywhere (0 to 1)"};

CVar<float> cv_aiHealthScale{"ai.health_scale", 1.0f,
                             "Multiplies how much health a creature's body gives it, for tuning"};
CVar<bool> cv_aiFreeze{"ai.freeze", false,
                        "Creatures stand where they are and do nothing, for looking at them: ai.freeze 1"};
CVar<bool> cv_debugGod{"debug.god", false, "Creatures cannot hurt the players, for watching them at length"};
CVar<float> cv_aiReportStill{"ai.report_still", 10.0f,
                             "Log a creature that has stood in one place this many seconds, with what it was doing (0: never)"};
CVar<bool> cv_aiDirector{"ai.director", true,
                          "Pace the creatures: nudge them towards the players' area when it is quiet, ease them off after a lot of pressure"};
CVar<bool> cv_aiMimic{"ai.mimic", true, "Creatures that can may say back what they have heard players say"};
// A strike's reach as the game checks it when the blow lands: the body's own reach and a little more,
// because the brain decided to swing when somebody was in reach and they get this much room to have
// stepped back during the wind-up before it misses. How hard it hits is the body's too.
constexpr float kStrikeGrace = 0.3f;

// Whether a blow from this creature could reach this person at all: something solid between its head and
// every part of them stops it. Reach alone let it hit somebody lying in a crawlspace through the roof of
// the thing, standing on top of it.
bool SolidBetween(const PhysicsWorld& physics, const Creature& creature, const SensedPlayer& player)
{
    // From its head -- and from its body too: a big one's head pushed through a wall it was pressed against was on the far side of it,
    // and from there it bit and took hold of somebody beside the wall through the wall. Both have to be able to reach them.
    const auto reaches = [&](const glm::vec3& from)
    {
        for (const float at : {0.3f, 0.6f, 0.92f})
        {
            const glm::vec3 to = player.feet + glm::vec3(0.0f, player.height * at, 0.0f);
            const glm::vec3 along = to - from;
            const float length = glm::length(along);
            if (length < 0.2f || !physics.RayCastStatic(from, along / length, length - 0.1f))
            {
                return true;
            }
        }
        return false;
    };
    const glm::vec3 body = creature.Position() + glm::vec3(0.0f, std::max(creature.Anatomy().hipHeight + creature.Anatomy().depth * 0.5f, 0.3f), 0.0f);
    return !reaches(creature.Eye()) || !reaches(body);
}

// How closely a point is walled in, 0 to 1: of eight directions round it at the height of a body, how
// many meet something solid within a stride and a half. Against a wall is about three eighths, in a
// corner about a half, in a doorway or a narrow gap more; in the middle of an empty floor, nothing.
float ShelterAt(const PhysicsWorld& physics, const glm::vec3& at)
{
    const glm::vec3 from = at + glm::vec3(0.0f, 0.8f, 0.0f);
    int blocked = 0;
    for (int i = 0; i < 8; ++i)
    {
        const float angle = static_cast<float>(i) * (glm::two_pi<float>() / 8.0f);
        if (physics.RayCastStatic(from, glm::vec3(std::cos(angle), 0.0f, std::sin(angle)), 1.5f))
        {
            ++blocked;
        }
    }
    return std::min(static_cast<float>(blocked) / 5.0f, 1.0f);
}

float Horizontal(const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 d = b - a;
    return std::sqrt(d.x * d.x + d.z * d.z);
}

} // namespace

bool PredationGame::AtSite() const
{
    return m_facility.Built() && m_facility.Contains(m_player.State().position);
}

std::vector<glm::vec3> PredationGame::NavTriangles() const
{
    std::vector<glm::vec3> all = m_app->GetPhysics().StaticTriangles();
    if (!m_facility.Built())
    {
        return all;
    }
    const bool site = AtSite();
    const SitePlan& plan = m_facility.Plan();
    constexpr float kSlack = 60.0f;
    std::vector<glm::vec3> kept;
    kept.reserve(all.size());
    for (size_t i = 0; i + 2 < all.size(); i += 3)
    {
        const glm::vec3 middle = (all[i] + all[i + 1] + all[i + 2]) / 3.0f;
        // (And on the site, wholly within it, a margin round it: a frozen stream's ribbon runs out to the horizon in long lengths, and one
        // starting inside it reached twelve kilometres out -- the navigation was set to cover twenty-four kilometres square, never
        // finished, and the game hung on the way out waiting for it.)
        const auto near = [&](const glm::vec3& corner)
        {
            const glm::vec3 local = corner - plan.origin;
            return local.x > -kSlack && local.z > -kSlack && local.x < plan.size + kSlack && local.z < plan.size + kSlack;
        };
        // (Nor, anywhere, a triangle hundreds of metres across: nothing walked between buildings is, and one is the land or the ice far off.)
        const float longest = std::max({glm::distance(all[i], all[i + 1]), glm::distance(all[i + 1], all[i + 2]), glm::distance(all[i + 2], all[i])});
        if (longest < 300.0f && m_facility.Contains(middle) == site && (!site || (m_facility.InReach(middle) && near(all[i]) && near(all[i + 1]) && near(all[i + 2]))))
        {
            kept.insert(kept.end(), {all[i], all[i + 1], all[i + 2]});
        }
    }
    return kept;
}

std::vector<NavMesh::Link> PredationGame::NavLinks() const
{
    std::vector<NavMesh::Link> links;
    if (!m_facility.Built() || !AtSite())
    {
        return links;
    }
    // From the floor in front of each ladder to the floor it reaches, where a climber steps off.
    for (const Ladder& ladder : m_facility.Ladders())
    {
        NavMesh::Link link;
        link.from = ladder.foot + ladder.out * 0.6f;
        link.to = ladder.foot + ladder.out * (ladder.topInFront ? ladder.topOut + 0.05f : -0.8f) + glm::vec3(0.0f, ladder.height, 0.0f);
        links.push_back(link);
    }
    // And each lift, from in front of its doors at one stop to in front of them at another: ridden (you, 2026-11-03: creatures ride
    // the lifts in the AI rework).
    for (size_t lift = 0; lift < m_lifts.Count(); ++lift)
    {
        const FacilityMap::Lift& def = m_lifts.Def(lift);
        for (size_t a = 0; a < def.stops.size(); ++a)
        {
            for (size_t b = a + 1; b < def.stops.size(); ++b)
            {
                NavMesh::Link link;
                link.from = m_lifts.Doorway(lift, static_cast<int>(a)) + def.out * 1.0f;
                link.to = m_lifts.Doorway(lift, static_cast<int>(b)) + def.out * 1.0f;
                link.flag = NavMesh::kLift;
                links.push_back(link);
            }
        }
    }
    return links;
}

void PredationGame::BuildNavigation()
{
    std::string error;
    if (!m_nav.Build(NavTriangles(), NavSettings{}, &error, NavLinks()))
    {
        PRED_LOG_ERROR(AI, "No navigation mesh, so no creature can move: {}", error);
    }
}

void PredationGame::ClearCreatures()
{
    // Nobody is left held by something that is not there any more.
    while (!m_grips.empty())
    {
        ReleaseGrip(m_grips.begin()->first, "gone");
    }
    m_calls.clear();
    m_callsHeard.clear();
    m_doorBlows.clear();
    m_creatures.clear();
    ClearGiant();
    m_scentTrails.clear();
    m_arrivalsPending = 0;
    m_noises.clear();
    m_lastVoiceNoise.clear();
    m_mimicry.clear();
    m_voiceMemory.Clear();
    // (In a campaign, all it has learnt is kept with it, from site to site -- you, 2026-11-17: learning shared by all of them.)
    if (m_campaignOpen)
    {
        m_learned.FromJson(m_campaign.learned);
    }
    else
    {
        m_learned.Reset();
    }
}

// --- Saying back what it heard ------------------------------------------------------------------
//
// A creature that mimics says a phrase it heard in somebody's voice by sending the very frames that
// arrived, at the pace they were spoken, as its own voice: every machine decodes them and plays them
// from its mouth. Nothing is changed in them. The uncanny part is where they come from.

void PredationGame::StartMimicry(const Creature& creature, int player)
{
    if (player < 0 || std::any_of(m_mimicry.begin(), m_mimicry.end(),
                                  [&](const Mimicry& saying) { return saying.creature == creature.NetId(); }))
    {
        return;
    }
    const VoiceMemory::Phrase* phrase =
        m_voiceMemory.Pick(static_cast<uint8_t>(player), static_cast<uint32_t>(std::rand()));
    if (phrase == nullptr)
    {
        return;
    }
    Mimicry saying;
    saying.creature = creature.NetId();
    saying.frames = phrase->frames;
    m_mimicry.push_back(std::move(saying));
    PRED_LOG_INFO(AI, "Creature {} says something back in player {}'s voice ({:.1f} s)", creature.NetId(), player,
                  static_cast<float>(phrase->frames.size()) * 0.02f);
}

void PredationGame::UpdateMimicry(float dt)
{
    for (size_t i = 0; i < m_mimicry.size();)
    {
        Mimicry& saying = m_mimicry[i];
        const Creature* speaker = nullptr;
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (creature->NetId() == saying.creature)
            {
                speaker = creature.get();
            }
        }
        // Dead in the middle of a sentence, it stops in the middle of it.
        if (speaker == nullptr || !speaker->Alive() || saying.next >= saying.frames.size())
        {
            m_mimicry.erase(m_mimicry.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        // Twenty milliseconds a frame, as it was said. A long frame waits for more than one to be due.
        saying.clock += dt;
        for (int guard = 0; guard < 8 && saying.clock >= 0.02f && saying.next < saying.frames.size(); ++guard)
        {
            saying.clock -= 0.02f;
            const std::vector<uint8_t>& frame = saying.frames[saying.next++];
            HearVoice(static_cast<uint8_t>(kCreatureSpeaker + saying.creature), frame);
            if (m_sessionMode == SessionMode::Host)
            {
                m_host.SendCreatureVoice(saying.creature, ++m_mimicSequence, frame, speaker->Eye());
            }
        }
        ++i;
    }
}

void PredationGame::HookCreature(Creature& creature)
{
    if (m_facility.Built() && m_map == MapChoice::Facility)
    {
        const SiteMap& site = m_facility;
        creature.SetWater([&site](const glm::vec3& at, float& surface) { return site.WaterAt(at, surface); });
    }
    creature.SetDoorTest([this](BodyHandle body)
    {
        const std::vector<WorldObjects::Door>& doors = m_world.Doors();
        return std::any_of(doors.begin(), doors.end(), [body](const WorldObjects::Door& door) { return door.body == body; });
    });
}

bool PredationGame::SpawnCreature(uint32_t seed, const glm::vec3& awayFrom, const glm::vec3* exactly, Temperament temperament, float toughness)
{
    if (!m_nav.Valid())
    {
        return false;
    }
    glm::vec3 best{0.0f};
    float bestDistance = -1.0f;
    if (exactly != nullptr)
    {
        // (Near there, then a little further, then anywhere walkable round it: asked for a spot on a crate or over a drop, it gave up.)
        uint32_t pick = seed * 2654435761u + 7u;
        if (!m_nav.NearestPoint(*exactly, 4.0f, best) && !m_nav.NearestPoint(*exactly, 12.0f, best) && !m_nav.RandomPointNear(*exactly, 20.0f, pick, best))
        {
            return false;
        }
        bestDistance = Horizontal(best, awayFrom);
    }
    else
    {
        // Somewhere far from the players and on the mesh: several candidates, the furthest wins. A
        // creature that starts in sight of the spawn is a creature met in the first second, which is
        // the opposite of the game.
        uint32_t pick = seed * 747796405u + 2891336453u;
        for (int i = 0; i < 24; ++i)
        {
            glm::vec3 candidate;
            if (m_nav.RandomPointNear(awayFrom, 40.0f, pick, candidate))
            {
                const float distance = Horizontal(candidate, awayFrom);
                if (distance > bestDistance)
                {
                    bestDistance = distance;
                    best = candidate;
                }
            }
        }
        if (bestDistance < 0.0f)
        {
            return false;
        }
    }
    if (m_creatures.size() >= kMaxCreatures)
    {
        return false;
    }
    CreatureTraits traits = CreatureTraits::FromSeed(seed);
    if (temperament != Temperament::Count)
    {
        traits.temperament = temperament;
    }
    for (int i = 0; i < static_cast<int>(Temperament::Count); ++i)
    {
        if (cv_aiTemperament.Get() == TemperamentName(static_cast<Temperament>(i)))
        {
            traits.temperament = static_cast<Temperament>(i);
        }
    }
    m_creatures.push_back(std::make_unique<Creature>(m_scene, m_app->GetMeshes(), m_app->GetPhysics(),
                                                     &m_nav, traits, best, cv_aiHealthScale.Get() * toughness));
    m_creatures.back()->SetNetId(m_nextCreatureId++);
    m_creatures.back()->SetToughness(toughness);
    HookCreature(*m_creatures.back());
    // A new arrival is contact enough: the quiet the director fills starts again from now, so a creature
    // just put in the level is not sent straight off towards whoever is there.
    m_lastContact = m_creatureClock;
    PRED_LOG_INFO(AI, "Creature spawned {:.0f} m away at {:.1f} {:.1f} {:.1f}: {}; {}; {}", bestDistance, best.x,
                  best.y, best.z, traits.Describe(), m_creatures.back()->Anatomy().Describe(),
                  m_creatures.back()->Capabilities().Describe());
    return true;
}

void PredationGame::SpawnCreatures()
{
    ClearCreatures();
    m_struckAt.clear();
    m_blowsBy.clear();
    m_creatureClock = 0.0f;
    m_creaturePeak = 0;
    if (!IsAuthority())
    {
        return;
    }
    // At a site, only what lives there or is passing through (PlaceSiteFauna), there from the start; in the lab kept for watching
    // them, the ones that arrive (ai.creatures). Nothing comes aboard the ship, or into the testing area.
    m_faunaPending = m_map == MapChoice::Facility && m_facility.Built();
    m_faunaNext = 0;
    // Their skins made now, on other threads, while the walkable surface is (a second or two): made when they are placed, three
    // at once held the game still for a sixth of a second.
    m_skinsAhead.clear();
    if (m_faunaPending)
    {
        const SiteFauna& fauna = m_facility.Fauna();
        for (int k = 0; fauna.Any() && k < fauna.count; ++k)
        {
            m_skinsAhead.push_back(Creature::MakeSkinAhead(fauna.SeedOf(k)));
        }
    }
    m_arrivalsPending = m_map == MapChoice::Lab ? std::clamp(cv_aiCreatures.Get(), 0, static_cast<int>(kMaxCreatures)) : 0;
    // A fixed seed when one is set, so a strange behaviour can be had again; otherwise the clock, so
    // every game is a different animal.
    m_arrivalSeed = static_cast<uint32_t>(cv_aiSeed.Get());
    if (m_arrivalSeed == 0)
    {
        m_arrivalSeed = static_cast<uint32_t>(
            std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFFFFFF);
    }
    // Not yet. A creature standing in the level when the game begins has always been there, and so
    // has nothing to arrive from; one that turns up later, from somewhere, is a thing that happened
    // to the players. When is varied a little from the seed so it cannot be timed.
    SeededRandom jitter(m_arrivalSeed ^ 0xA5A5A5A5u);
    m_arrivalAt = std::max(cv_aiArrival.Get(), 0.0f) * jitter.Range(0.75f, 1.25f);
    if (m_arrivalsPending > 0)
    {
        PRED_LOG_INFO(AI, "{} creature(s) to arrive in about {:.0f} s", m_arrivalsPending, m_arrivalAt);
    }
}

bool PredationGame::FindUnseenPoint(uint32_t seed, glm::vec3& out) const
{
    if (!m_nav.Valid())
    {
        return false;
    }
    // Everybody it has to stay out of sight of.
    std::vector<glm::vec3> eyes;
    eyes.push_back(m_player.View().eyePosition);
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.alive)
            {
                eyes.push_back(remote.position + glm::vec3(0.0f, 1.6f, 0.0f));
            }
        }
    }

    const PhysicsWorld& physics = m_app->GetPhysics();
    uint32_t pick = seed * 2654435761u + 97u;
    // At a site, most come out of the buildings -- where the dark is, and where the players have to go -- and the rest
    // from anywhere, across the open ground included.
    const bool site = AtSite();
    SeededRandom where(seed ^ 0x1D00F5u);
    const bool inside = site && where.Range(0.0f, 1.0f) < cv_aiArriveIndoors.Get();
    bool found = false;
    float best = -1.0e9f;
    // (The way to the players, at a site, is to the pad: aboard the shuttle as they come down, nobody stands on the walkable ground, and
    // a route to them was never found -- what lived there was never put anywhere: you, 2026-11-24; FIX 731. And should there be no route
    // to anywhere at all, the best place found all the same, rather than none.)
    const glm::vec3 reachTo = site ? m_facility.Plan().landing : eyes.front() - glm::vec3(0.0f, 1.6f, 0.0f);
    bool fallback = false;
    float fallbackScore = -1.0e9f;
    glm::vec3 fallbackAt{0.0f};
    // Out of sight above everything, not within thirty metres of anybody; and where wanted, indoors. `around` is where
    // to look, and `idealDistance` how far off is best (none: anywhere far enough will do).
    const auto search = [&](const glm::vec3& around, float radius, float idealDistance)
    {
        for (int i = 0; i < 96; ++i)
        {
            glm::vec3 candidate;
            if (!m_nav.RandomPointNear(around, radius, pick, candidate))
            {
                continue;
            }
            float nearest = 1.0e9f;
            bool seen = false;
            const glm::vec3 body = candidate + glm::vec3(0.0f, 0.7f, 0.0f);
            for (const glm::vec3& eye : eyes)
            {
                nearest = std::min(nearest, Horizontal(candidate, eye));
                const glm::vec3 along = body - eye;
                const float length = glm::length(along);
                if (length > 1e-3f && !physics.RayCast(eye, along / length, length))
                {
                    seen = true;
                }
            }
            if (nearest < 30.0f)
            {
                continue;
            }
            const float indoors = inside && m_facility.Plan().Indoors(candidate) ? 50.0f : 0.0f;
            const float score = (seen ? 0.0f : 100.0f) + indoors - (idealDistance > 0.0f ? std::abs(nearest - idealDistance) : 0.0f);
            // And somewhere with a way to the players. The walkable surface has pockets nobody can reach -- a roof, a
            // sealed room, a gap inside a wall -- and one that arrived in them was out of the game for good. Asked only
            // of a place that would win, since a route costs more than the rest together.
            if (score > fallbackScore && (!inside || !site || m_facility.Plan().Indoors(candidate)))
            {
                fallbackScore = score;
                fallbackAt = candidate;
                fallback = true;
            }
            if (score > best)
            {
                std::vector<glm::vec3> route;
                bool reached = false;
                if (!m_nav.FindPath(candidate, reachTo, route, &reached) || !reached)
                {
                    continue;
                }
                best = score;
                out = candidate;
                found = true;
            }
        }
    };
    // Indoors, in any of the site's buildings -- whichever, not only the one everybody is in or near: somewhere in it,
    // unseen.
    if (inside && !m_facility.Plan().buildings.empty())
    {
        const std::vector<FacilityLayout>& buildings = m_facility.Plan().buildings;
        const size_t which = std::min(static_cast<size_t>(where.Range(0.0f, static_cast<float>(buildings.size()))), buildings.size() - 1);
        glm::vec2 lo;
        glm::vec2 hi;
        SitePlan::Footprint(buildings[which], 0.0f, lo, hi);
        const glm::vec2 middle = (lo + hi) * 0.5f;
        search({middle.x, buildings[which].GroundLevel(), middle.y}, glm::length(hi - lo) * 0.5f, 0.0f);
        if (found && !m_facility.Plan().Indoors(out))
        {
            found = false;
            best = -1.0e9f;
        }
    }
    // Otherwise about forty-five metres off: far enough to have come from somewhere and not to be on top of anybody,
    // near enough that it arrives into the game rather than into an empty corner.
    if (!found)
    {
        search(eyes.front(), inside ? 80.0f : 55.0f, 45.0f);
    }
    if (!found && fallback)
    {
        out = fallbackAt;
        found = true;
    }
    return found;
}

bool PredationGame::CreaturesBelongHere() const
{
    return m_map == MapChoice::Facility || m_map == MapChoice::Lab;
}

void PredationGame::PlaceSiteFauna()
{
    // (Not till their skins are made, on their own threads, rather than the game held still for them.)
    for (const std::future<void>& skin : m_skinsAhead)
    {
        if (skin.valid() && skin.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }
    }
    const SiteFauna& fauna = m_facility.Fauna();
    if (!fauna.Any())
    {
        m_faunaPending = false;
        PRED_LOG_INFO(AI, "Nothing lives here");
        return;
    }
    if (fauna.giant)
    {
        m_faunaPending = false;
        // Out on the land on its feet, or in the sea at half its depth there.
        glm::vec3 at{fauna.giantAt.x, m_facility.Terrain().GroundHeight(fauna.giantAt.x, fauna.giantAt.y), fauna.giantAt.y};
        if (fauna.giantSwims)
        {
            float surface = 0.0f;
            const float depth = m_facility.WaterAt(at + glm::vec3(0.0f, 0.5f, 0.0f), surface);
            at.y += depth > 0.0f ? depth * 0.5f : 0.0f;
        }
        const glm::vec2 middle = glm::vec2(m_facility.Plan().origin.x, m_facility.Plan().origin.z) + glm::vec2(m_facility.Plan().size * 0.5f);
        SpawnGiant(fauna.giantSwims ? GiantKind::Swimmer : GiantKind::Walker, fauna.giantSeed, at,
                   std::atan2(-(middle.x - at.x), -(middle.y - at.z)) + 1.2f);
        PRED_LOG_INFO(AI, "What lives here: {}", fauna.Describe());
        return;
    }
    // Where it is found, on the walkable surface (where its signs are thickest: it has no lair to go back to -- you, 2026-11-15).
    glm::vec3 lair = fauna.lairAt;
    const bool lives = fauna.presence == SiteFauna::Presence::Lives && m_nav.NearestPoint(fauna.lairAt, 8.0f, lair);
    // One of them a tick: somewhere found for it and its body made, a group all at once held the game still for a fifth of a second.
    const int k = m_faunaNext++;
    if (k == 0)
    {
        m_faunaTemperament = Temperament::Count;
    }
    if (k < fauna.count)
    {
        SeededRandom random(static_cast<uint64_t>(fauna.seed) * 977u + 13u + static_cast<uint64_t>(k) * 7919u);
        Temperament& groupTemperament = m_faunaTemperament;
        const uint32_t seed = fauna.SeedOf(k);
        glm::vec3 at{0.0f};
        bool placed = false;
        // Settled: where it is found, a group close together there. About: out of everybody's sight, wherever.
        if (lives && (fauna.doing != SiteFauna::Doing::Prowling || (k > 0 && fauna.count > 2)))
        {
            const float angle = static_cast<float>(k) * 2.4f;
            placed = m_nav.NearestPoint(lair + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * (1.3f * static_cast<float>(k)), 4.0f, at);
        }
        if (!placed)
        {
            placed = FindUnseenPoint(seed, at);
        }
        // (Near home, a hunter now and then something gentler -- curious, or keeping to its own ground: the group follows the first.)
        if (k == 0 && fauna.danger < 0.35f && CreatureTraits::FromSeed(seed).temperament == Temperament::Predator &&
            random.Unit() < (0.35f - fauna.danger) * 2.0f)
        {
            groupTemperament = random.Unit() < 0.5f ? Temperament::Curious : Temperament::Territorial;
        }
        if (!placed || !SpawnCreature(seed, m_player.State().position, &at, groupTemperament, fauna.Toughness()))
        {
            PRED_LOG_WARN(AI, "One of what lives here found nowhere to be");
            return;
        }
        Creature& creature = *m_creatures.back();
        // (A group of them all of one mind: the first one's.)
        groupTemperament = creature.Brain().Traits().temperament;
        if (lives)
        {
            // How it was before anybody came: a sleeper tired out, a feeder fed and soon to want its sleep, a prowler hungry.
            switch (fauna.doing)
            {
            case SiteFauna::Doing::Sleeping: creature.Brain().SetNeeds(random.Range(0.3f, 0.6f), 0.9f); break;
            case SiteFauna::Doing::Feeding: creature.Brain().SetNeeds(0.05f, random.Range(0.45f, 0.65f)); break;
            case SiteFauna::Doing::Prowling: creature.Brain().SetNeeds(random.Range(0.55f, 0.85f), random.Range(0.1f, 0.4f)); break;
            }
            if (fauna.doing == SiteFauna::Doing::Sleeping)
            {
                // It was here first, asleep: minutes yet, if nothing wakes it.
                creature.Brain().FallAsleep(m_creatureClock, random.Range(240.0f, 720.0f));
            }
        }
        return;
    }
    m_faunaPending = false;
    m_skinsAhead.clear();
    PRED_LOG_INFO(AI, "What lives here: {}", fauna.Describe());
}

void PredationGame::UpdateArrivals()
{
    if (!CreaturesBelongHere())
    {
        m_arrivalsPending = 0;
        return;
    }
    // At a site, what lives there, once the walkable surface is ready (and not one about to be replaced).
    if (m_faunaPending && IsAuthority() && m_nav.Valid() && !m_navRebuilding)
    {
        PlaceSiteFauna();
    }
    if (m_map == MapChoice::Facility)
    {
        return;
    }
    // The numbers kept up: as many as there have been this game, or as the game wants, whichever is more. One that
    // dies is made good after a while, arriving somewhere out of everybody's sight and well away from them.
    int living = 0;
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        living += creature->Alive() ? 1 : 0;
    }
    m_creaturePeak = std::max(m_creaturePeak, living);
    const int wanted = std::max(std::clamp(cv_aiCreatures.Get(), 0, static_cast<int>(kMaxCreatures)), m_creaturePeak);
    if (m_arrivalsPending <= 0 && living < wanted && cv_aiReturn.Get() > 0.0f)
    {
        SeededRandom jitter(m_arrivalSeed ^ static_cast<uint32_t>(m_creatureClock * 10.0f));
        m_arrivalsPending = wanted - living;
        m_arrivalAt = m_creatureClock + cv_aiReturn.Get() * jitter.Range(0.8f, 1.25f);
        PRED_LOG_INFO(AI, "{} creature(s) to come back in about {:.0f} s", m_arrivalsPending, m_arrivalAt - m_creatureClock);
    }
    if (m_arrivalsPending <= 0 || m_creatureClock < m_arrivalAt || m_navRebuilding)
    {
        return; // and not onto a walkable surface that is about to be replaced by the one being built
    }
    const uint32_t seed = m_arrivalSeed + static_cast<uint32_t>(m_creatures.size()) * 7919u;
    glm::vec3 at;
    if (FindUnseenPoint(seed, at) && SpawnCreature(seed, m_player.State().position, &at))
    {
        PRED_LOG_INFO(AI, "A creature has arrived, out of everybody's sight");
    }
    // Once, whether or not somewhere was found: a level with nowhere unseen is not going to grow one.
    --m_arrivalsPending;
    m_arrivalAt = m_creatureClock + 5.0f;
}

Creature* PredationGame::CreatureForBody(BodyHandle body)
{
    if (!body.IsValid())
    {
        return nullptr;
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Owns(body))
        {
            return creature.get();
        }
    }
    return nullptr;
}

void PredationGame::MakeNoise(NoiseKind kind, const glm::vec3& at, float reach, int player)
{
    // Only where a creature is listening. On a client this is a no-op: the host hears everything
    // that happens, including what the client did, because it is the host that resolves it.
    if (!IsAuthority() || m_creatures.empty() || m_screen != Screen::Playing)
    {
        return;
    }
    if (kind == NoiseKind::Voice && player >= 0)
    {
        float& last = m_lastVoiceNoise[player];
        if (m_creatureClock - last < 0.5f)
        {
            return;
        }
        last = m_creatureClock;
    }
    Noise noise;
    noise.kind = kind;
    // Heard where it was made, on the floor under it: a shot is fired from the height of somebody's eyes,
    // and from there, on the floor below, it was a floor away and not straight over their heads.
    noise.position = at;
    if (const RayHit floor = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.1f, 0.0f), {0.0f, -1.0f, 0.0f}, 2.6f))
    {
        noise.position.y = floor.position.y;
    }
    noise.reach = reach;
    noise.player = player;
    // Bounded: a flood of noises in one tick is a bug somewhere else, and should not become a stall.
    if (m_noises.size() < 256)
    {
        m_noises.push_back(noise);
    }
}

bool PredationGame::OnShotResolved(ShotResult& result, const glm::vec3& origin, int shooter)
{
    // A gunshot is the loudest thing a player can do, and is heard from the shooter's position:
    // where it hit says nothing about where it came from.
    MakeNoise(NoiseKind::Gunshot, origin, NoiseReach::kGunshot, shooter);
    m_downShot = m_downShot || (shooter >= 0 && AtSite());
    if (m_shotsHeard.size() < 32)
    {
        m_shotsHeard.push_back(origin);
    }
    if (!result)
    {
        return false;
    }
    // A dead teammate's drone: knocked along the way the round went, and hurt by it.
    if (const int owner = DroneOwnerOf(result.body); owner >= 0)
    {
        const glm::vec3 along = glm::normalize(result.position - origin + glm::vec3(0.0f, 1.0e-4f, 0.0f));
        HitDrone(static_cast<uint8_t>(owner), along * (result.damage * 0.5f), result.damage * 0.6f);
        result.surface = false;
        return true;
    }
    // The giant: felt, not feared (Giant::TakeDamage).
    if (m_giant && result.body.IsValid() && m_giant->Owns(result.body))
    {
        if (IsAuthority())
        {
            m_giant->TakeDamage(result.damage, shooter, m_creatureClock, result.body);
        }
        result.surface = false;
        return true;
    }
    Creature* creature = CreatureForBody(result.body);
    if (creature == nullptr)
    {
        // A round striking a wall is a sound of its own, somewhere else: enough to turn a head
        // towards the wrong place, which is a thing a player can use.
        if (result.surface)
        {
            MakeNoise(NoiseKind::Impact, result.position, NoiseReach::kImpact, -1);
        }
        return false;
    }
    if (IsAuthority())
    {
        const bool wasAlive = creature->Alive();
        creature->TakeDamage(result.damage, shooter, origin, m_creatureClock, result.body);
        // Shot while going about somebody some way: that way costs. Killed at it, it costs a great deal.
        if (wasAlive)
        {
            LearnFrom(*creature, !creature->Alive() ? -2.0f : -std::min(result.damage / std::max(creature->MaxHealth(), 1.0f) * 6.0f, 1.0f),
                      !creature->Alive() ? "killed" : "shot");
            // The others near it that could see it happen hold it against whoever did it.
            for (const std::unique_ptr<Creature>& other : m_creatures)
            {
                const float apart = glm::distance(other->Eye(), creature->Eye());
                if (other.get() == creature || !other->Alive() || apart > 25.0f || apart < 1e-3f)
                {
                    continue;
                }
                const RayHit wall = m_app->GetPhysics().RayCastStatic(other->Eye(), (creature->Eye() - other->Eye()) / apart, apart);
                if (!wall)
                {
                    other->Brain().OnKinHurt(shooter, result.damage, m_creatureClock, other->MaxHealth());
                }
            }
            // And it cries out (you, 2026-11-30: one attacked should tell the others; FIX 802): a call the rest hear as any of them
            // calling -- out of sight, through walls, as far as a call carries -- and come to. Once in a while, not at every round.
            float& cried = m_hurtCryAt[creature->NetId()];
            if (creature->Alive() && m_creatureClock >= cried)
            {
                cried = m_creatureClock + 6.0f;
                m_calls.push_back({creature->Position(), creature->NetId()});
                PlaySound(m_sounds.death.Pick(), creature->Eye(), 0.7f, 0.7f);
            }
        }
    }
    result.surface = false;
    return true;
}

float PredationGame::NearestAvatarAlong(const glm::vec3& from, const glm::vec3& way, float within) const
{
    // Each as a standing column about as wide as a person: where the ray passes closest to its middle line, if that is inside it.
    float nearest = within;
    for (const auto& avatar : m_avatars)
    {
        if (avatar == nullptr || !avatar->built || !avatar->state.alive)
        {
            continue;
        }
        const glm::vec3 feet = avatar->drawnValid ? avatar->drawn : avatar->state.position;
        const glm::vec3 middle = feet + glm::vec3(0.0f, 0.9f, 0.0f);
        const float along = glm::dot(middle - from, way);
        if (along <= 0.0f || along >= nearest)
        {
            continue;
        }
        const glm::vec3 closest = from + way * along;
        const glm::vec2 aside{closest.x - middle.x, closest.z - middle.z};
        if (glm::length(aside) < 0.4f && std::abs(closest.y - middle.y) < 0.95f)
        {
            nearest = std::max(along - 0.3f, 0.0f);
        }
    }
    return nearest;
}

float PredationGame::LightAt(const glm::vec3& feet, bool torchOn) const
{
    // Under a roof is dark and under the sky is not. Crude, and right for the level there is: the dark
    // room is dark because it has a roof, and nothing else in it pretends otherwise. A torch that is
    // on makes whoever carries it the brightest thing in any room.
    const RayHit roof = m_app->GetPhysics().RayCast(feet + glm::vec3(0.0f, 1.7f, 0.0f),
                                                    glm::vec3(0.0f, 1.0f, 0.0f), 40.0f);
    // (Under the sky as light as the sky is: at night out in the open is dark too.)
    float light = roof ? 0.18f : glm::mix(0.2f, 1.0f, m_openDaylight);
    // And the lamps: somebody standing under a working light is lit, whatever the roof says. Only the
    // ones with a clear line to them -- a lamp on the far side of a wall lights nothing here.
    const glm::vec3 chest = feet + glm::vec3(0.0f, 1.2f, 0.0f);
    for (const LevelLights::Light& lamp : m_levelLights.Lights())
    {
        if (lamp.level <= 0.05f || light >= 1.0f)
        {
            continue;
        }
        const glm::vec3 toward = chest - lamp.position;
        const float distance = glm::length(toward);
        if (distance >= lamp.range || distance < 1e-3f)
        {
            continue;
        }
        const float window = 1.0f - (distance / lamp.range) * (distance / lamp.range);
        const float strength = lamp.intensity * lamp.level / std::max(distance * distance, 1.0f) * 0.5f * window;
        if (strength <= light)
        {
            continue;
        }
        const RayHit blocked = m_app->GetPhysics().RayCastStatic(lamp.position, toward / distance, distance - 0.3f);
        if (!blocked)
        {
            light = std::min(strength, 1.0f);
        }
    }
    light = std::max(light, FlareLightAt(chest));
    return torchOn ? std::max(light, 0.95f) : light;
}

float PredationGame::OpenDaylightAt(const glm::vec3& feet) const
{
    const RayHit roof = m_app->GetPhysics().RayCast(feet + glm::vec3(0.0f, 1.7f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 40.0f);
    return roof ? 0.0f : m_openDaylight;
}

void PredationGame::UpdateCreatures(float dt)
{
    // Paused alone, it waits too. The pause menu does not stop the world -- with other people in it,
    // it cannot -- but a game played alone is nobody else's, and being eaten in the settings menu is
    // not a thing that should happen to anybody.
    const bool pausedAlone = m_paused && m_sessionMode == SessionMode::Offline;
    if (!IsAuthority() || m_screen != Screen::Playing || pausedAlone)
    {
        m_noises.clear();
        return;
    }
    m_creatureClock += dt;
    UpdateArrivals();
    if (m_creatures.empty())
    {
        m_noises.clear();
        return;
    }

    // Everybody it could see or hear: this machine's player, and, when hosting, everybody else.
    std::vector<SensedPlayer> players;
    {
        const PlayerState& local = m_player.State();
        SensedPlayer me;
        me.id = LocalPlayerId();
        me.name = PlayerName();
        me.feet = local.position;
        me.velocity = local.velocity;
        me.height = BodyHeight(local.stance);
        me.alive = local.alive;
        me.hidden = m_hidingSpot >= 0;
        me.hidingPlace = m_hidingSpot;
        me.light = LightAt(local.position, m_torchOn || m_flareBurn > 0.0f);
        me.forward = m_player.View().Forward();
        me.torchOn = m_torchOn || m_flareBurn > 0.0f;
        me.open = OpenDaylightAt(local.position);
        SenseSuit(me);
        players.push_back(me);
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id == LocalPlayerId())
            {
                continue;
            }
            SensedPlayer other;
            other.id = remote.id;
            other.name = remote.name;
            other.feet = remote.position;
            other.velocity = remote.velocity;
            other.height = BodyHeight(remote.stance);
            other.alive = remote.alive;
            other.light = LightAt(remote.position, remote.torchOn || m_flareHeldBy.count(remote.id) != 0);
            other.torchOn = remote.torchOn || m_flareHeldBy.count(remote.id) != 0;
            other.open = OpenDaylightAt(remote.position);
            SenseSuit(other);
            other.forward = glm::vec3(std::sin(remote.yaw) * std::cos(remote.pitch), std::sin(remote.pitch),
                                      -std::cos(remote.yaw) * std::cos(remote.pitch));
            for (size_t i = 0; i < m_world.HidingSpots().size(); ++i)
            {
                const WorldObjects::HidingSpot& spot = m_world.HidingSpots()[i];
                // Their name on the locker is not enough: their body has to be in it. A record that
                // says somebody is hidden while they are walking about in the open is a player
                // nothing can ever see, which is worse than a player nothing should see being seen.
                if (spot.occupied && spot.occupant == remote.id &&
                    glm::distance(remote.position, spot.insidePosition) < 1.5f)
                {
                    other.hidden = true;
                    other.hidingPlace = static_cast<int>(i);
                }
            }
            players.push_back(other);
        }
    }

    // The lockers: where to stand to open one -- a step further out than where somebody climbing out
    // stands, so whoever is dragged out is not dropped on top of it -- and whether each is shut.
    std::vector<HidingPlace> places;
    for (const WorldObjects::HidingSpot& spot : m_world.HidingSpots())
    {
        HidingPlace place;
        glm::vec3 out = spot.exitPosition - spot.insidePosition;
        out.y = 0.0f;
        out = glm::length(out) > 1e-3f ? glm::normalize(out) : glm::vec3(0.0f, 0.0f, 1.0f);
        place.front = spot.exitPosition + out * 0.9f;
        place.inside = spot.insidePosition;
        place.shut = spot.occupied;
        places.push_back(place);
    }

    // The doors, as a creature knows them: where each stands shut, whether it is, and whether it is
    // locked. Not the lockers' doors, which are inside lockers and in nobody's way.
    std::vector<DoorSense> doors;
    for (size_t d = 0; d < m_world.Doors().size(); ++d)
    {
        const bool locker = std::any_of(m_world.HidingSpots().begin(), m_world.HidingSpots().end(),
                                        [&](const WorldObjects::HidingSpot& spot) { return spot.doorIndex == static_cast<int>(d); });
        if (locker)
        {
            continue;
        }
        const WorldObjects::Door& door = m_world.Doors()[d];
        const glm::quat closed = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::vec3 across = closed * glm::vec3(door.panelOffset.x * 2.0f, 0.0f, door.panelOffset.z * 2.0f);
        DoorSense sense;
        sense.index = static_cast<int>(d);
        sense.a = {door.hinge.x, door.hinge.y, door.hinge.z};
        sense.b = sense.a + glm::vec3(across.x, 0.0f, across.z);
        const glm::vec3 now = glm::angleAxis(door.angle, glm::vec3(0.0f, 1.0f, 0.0f)) *
                              glm::vec3(door.panelOffset.x * 2.0f, 0.0f, door.panelOffset.z * 2.0f);
        sense.tip = sense.a + glm::vec3(now.x, 0.0f, now.z);
        sense.shut = std::abs(door.angle - door.closedYaw) < 0.35f;
        sense.swinging = door.IsMoving();
        sense.locked = door.locked;
        if (m_facility.Built())
        {
            for (const SiteMap::Lockout& airlock : m_facility.Airlocks())
            {
                sense.airlock = sense.airlock || airlock.inner == d || airlock.outer == d;
            }
        }
        if (sense.airlock)
        {
            const WorldObjects::Door* other = door.partner >= 0 ? m_world.GetDoor(door.partner) : nullptr;
            sense.cycling = door.openIn >= 0.0f || (other != nullptr && other->openIn >= 0.0f);
        }
        doors.push_back(sense);
    }

    PhysicsWorld& physics = m_app->GetPhysics();
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        // Dead is dead: no senses, no thoughts, no strikes. (Lying still on purpose is a different
        // thing, and is still alive -- its brain runs, watching.)
        if (!creature->Alive())
        {
            continue;
        }
        CreatureSenses senses;
        senses.players = players;
        senses.noises = m_noises;
        senses.doors = doors;
        // The others calling. Not its own call, which it knows it made.
        for (const Call& call : m_callsHeard)
        {
            if (call.by != creature->NetId())
            {
                Noise noise;
                noise.kind = NoiseKind::Call;
                noise.position = call.at;
                noise.reach = NoiseReach::kCall;
                senses.noises.push_back(noise);
            }
        }
        const BodyHandle self = creature->Body();
        // Whether anything solid is between two points, stopping a little short of the far end, which
        // is usually somebody with a shape of their own.
        //
        // Creatures do not block it, its own body or any other. Its eyes are inside its own box, and
        // two big bodies of a pack standing close put one's head inside the other's box -- which, with
        // a ray that starts inside something counting as a hit, blinded it completely.
        senses.clearLine = [this, &physics, self](const glm::vec3& from, const glm::vec3& to)
        {
            const glm::vec3 along = to - from;
            const float length = glm::length(along);
            if (length < 0.4f)
            {
                return true;
            }
            const glm::vec3 direction = along / length;
            glm::vec3 start = from;
            float left = length - 0.35f;
            for (int pass = 0; pass < 4 && left > 0.0f; ++pass)
            {
                const RayHit hit = physics.RayCast(start, direction, left, self);
                if (!hit)
                {
                    return true;
                }
                if (CreatureForBody(hit.body) == nullptr)
                {
                    return false;
                }
                // Through the creature and on from the other side of it.
                const float past = hit.distance + 0.05f;
                start += direction * past;
                left -= past;
            }
            return true;
        };
        senses.lightAt = [this](const glm::vec3& at) { return LightAt(at, false); };
        if (cv_aiMimic.Get())
        {
            for (const SensedPlayer& player : players)
            {
                if (m_voiceMemory.Has(static_cast<uint8_t>(player.id)))
                {
                    senses.voices.push_back(player.id);
                }
            }
        }
        senses.shelterAt = [&physics](const glm::vec3& at) { return ShelterAt(physics, at); };
        senses.storm = m_stormNow;
        senses.ceilingAt = [&physics](const glm::vec3& at)
        {
            const RayHit roof = physics.RayCastStatic(at + glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 6.0f);
            return roof ? roof.distance + 0.4f : 0.0f;
        };
        senses.hidingPlaces = places;
        senses.learned = &m_learned;
        for (const Corpse& corpse : m_corpses)
        {
            BodySense body;
            body.at = corpse.at;
            body.meat = corpse.meat;
            body.id = corpse.id;
            body.carriedBy = corpse.carriedBy;
            senses.bodies.push_back(body);
        }
        for (const std::unique_ptr<Creature>& other : m_creatures)
        {
            if (other.get() != creature.get())
            {
                senses.others.push_back(other->Position());
                if (other->Alive() && !other->Down())
                {
                    CreatureSenses::Kin kin;
                    kin.position = other->Position();
                    kin.doing = other->Brain().Current();
                    kin.target = other->Brain().CurrentTarget();
                    kin.knowsWhere = other->Brain().TargetKnownAt(kin.targetAt);
                    senses.kin.push_back(kin);
                }
            }
        }
        if (cv_aiFreeze.Get())
        {
            continue;
        }
        creature->Update(std::move(senses), m_creatureClock, dt);
        RideLift(*creature, dt);

        // Standing in one place for a long while, outside the things that are about standing still: worth
        // a line in the log, with what it was doing, because it is what a stuck creature looks like.
        {
            Stillness& still = m_stillness[creature->NetId()];
            if (glm::distance(still.at, creature->Position()) > 1.0f)
            {
                still.at = creature->Position();
                still.since = m_creatureClock;
                still.reported = false;
            }
            const Behavior doing = creature->Brain().Current();
            const bool meantToBeStill = doing == Behavior::PlayDead || doing == Behavior::Ambush ||
                                        doing == Behavior::Observe || doing == Behavior::Warn || doing == Behavior::Feed;
            const float limit = cv_aiReportStill.Get();
            if (limit > 0.0f && !still.reported && !meantToBeStill && m_creatureClock - still.since > limit)
            {
                still.reported = true;
                PRED_LOG_WARN(AI, "Creature {} has stood still {:.0f} s: {} -- {}{}", creature->NetId(), m_creatureClock - still.since,
                              BehaviorName(doing), creature->Brain().CurrentGoal(),
                              creature->Brain().Intent().move ? " (trying to move)" : "");
            }
        }

        // A locker pulled open. Whoever is inside comes out by the same path as climbing out -- so the
        // door, the sound, and everybody else's machines all follow -- and the creature, which knows
        // now, is already going for them.
        if (const int opened = creature->Brain().Intent().openHidingPlace; opened >= 0)
        {
            if (const WorldObjects::HidingSpot* spot = m_world.GetHidingSpot(opened); spot != nullptr)
            {
                if (spot->occupied)
                {
                    const uint8_t occupant = spot->occupant;
                    PRED_LOG_INFO(AI, "Creature pulled player {} out of locker {}", occupant, opened);
                    PerformInteraction(InteractionKind::HidingSpot, opened, occupant);
                }
                else
                {
                    PlaySound(m_sounds.locker.Pick(), spot->insidePosition, 0.7f, 0.9f);
                }
            }
        }

        const CreatureIntent& intent = creature->Brain().Intent();
        // Making back a sound somebody made, from where it is. Not a noise to the others: it is only
        // copying.
        if (!intent.echo.empty())
        {
            ShareSound(intent.echo, creature->Position() + glm::vec3(0.0f, 0.6f, 0.0f), 0.75f);
        }
        // Calling the others: heard by them next tick.
        if (intent.roar)
        {
            m_calls.push_back({creature->Position(), creature->NetId()});
            PlaySound(m_sounds.death.Pick(), creature->Eye(), 0.6f, 0.55f);
        }
        if (intent.openDoor >= 0)
        {
            OpenDoorForCreature(intent.openDoor);
        }
        if (intent.bashDoor >= 0)
        {
            BashDoor(intent.bashDoor, *creature);
        }
        if (intent.closeDoor >= 0)
        {
            // Pulled to behind it: the same as anybody closing it, so everybody sees and hears it.
            if (const WorldObjects::Door* found = m_world.GetDoor(intent.closeDoor); found != nullptr && found->IsOpen() && !found->locked)
            {
                PerformInteraction(InteractionKind::Door, intent.closeDoor, kNoKiller);
            }
        }
        if (intent.grabTarget >= 0)
        {
            TryGrab(*creature, intent.grabTarget, players);
        }
        if (intent.mimic >= 0 && cv_aiMimic.Get())
        {
            StartMimicry(*creature, intent.mimic);
        }
        HandleCorpseIntents(*creature, intent, dt);

        // A strike landing. Checked again here rather than trusted: somebody who stepped back
        // during the wind-up is out of reach now, and that is the whole reason there is one.
        const int target = creature->Brain().Intent().strikeTarget;
        if (target < 0)
        {
            continue;
        }
        for (const SensedPlayer& player : players)
        {
            if (player.id != target || !player.alive)
            {
                continue;
            }
            // Somebody it has hold of is in reach whatever the numbers say. A lunge carries it further; up
            // on something, it can reach as high as it can rear.
            const bool holdingThem = creature->Brain().Holding() == player.id;
            // Nobody is hurt while it has hold of them: it lets go first, away from the others.
            if (holdingThem || cv_debugGod.Get())
            {
                break;
            }
            const float reach = Horizontal(creature->Position(), player.feet);
            const float rise = player.feet.y - creature->Position().y;
            const float reachLimit = creature->Capabilities().strikeReach + kStrikeGrace +
                                     (intent.strikeKind == AttackKind::Lunge ? 0.8f : 0.0f);
            if (!holdingThem && (reach > reachLimit || rise > creature->Capabilities().verticalReach || rise < -1.6f ||
                                 SolidBetween(m_app->GetPhysics(), *creature, player)))
            {
                PRED_LOG_INFO(AI, "Strike at {} (player {}) missed: {:.1f} m away", player.name, player.id, reach);
                break;
            }
            // Just struck, they are not struck again yet: a moment to get away, the breath back to run.
            constexpr float kRespite = 2.5f;
            if (const auto struck = m_struckAt.find(player.id); struck != m_struckAt.end() && m_creatureClock - struck->second < kRespite)
            {
                PRED_LOG_INFO(AI, "Strike at {} (player {}) held: struck {:.1f} s ago", player.name, player.id, m_creatureClock - struck->second);
                break;
            }
            // Through the same door as a bullet, so everything that follows from being hurt follows
            // from this too: the victim is told (their health bar, their hurt sound), and a blow that
            // kills them kills them properly -- ragdoll, dropped kit, respawn. Taking health off
            // directly did none of that, and a client struck by it never saw their health fall.
            glm::vec3 blow = player.feet - creature->Position();
            blow.y = 0.0f;
            blow = glm::length(blow) > 1e-3f ? glm::normalize(blow) : creature->Forward();
            // Claws are quicker than teeth and do less; teeth into somebody it is holding down do most.
            float damage = creature->Capabilities().strikeDamage * creature->Toughness();
            switch (intent.strikeKind)
            {
            case AttackKind::Swipe:
                damage *= 0.75f;
                break;
            case AttackKind::Bite:
                damage *= holdingThem ? 1.5f : 1.15f;
                break;
            case AttackKind::Lunge:
                damage *= 1.05f;
                break;
            default:
                break;
            }
            ApplyPlayerDamage(static_cast<uint8_t>(player.id), damage, kNoKiller, blow, "creature");
            m_struckAt[player.id] = m_creatureClock;
            // Two blows close together and it pulls back for a while: hurt, and then left to get away, rather than
            // worried to death where they stand.
            {
                auto& [since, count] = m_blowsBy[creature->NetId()];
                if (m_creatureClock - since > 12.0f)
                {
                    since = m_creatureClock;
                    count = 0;
                }
                if (++count >= 2 && creature->Brain().AskToWithdraw(8.0f + 6.0f * (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)), m_creatureClock, true))
                {
                    count = 0;
                    PRED_LOG_INFO(AI, "Creature {} pulls back after two blows", creature->NetId());
                }
            }
            if (player.id == LocalPlayerId())
            {
                m_player.State().stamina = 1.0f;
                m_player.State().winded = false;
            }
            m_menace = std::min(m_menace + Tuning().director.perBlow, 1.0f);
            LearnFrom(*creature, 1.0f, "landed a blow");
            PlaySound(m_sounds.hurt.Pick(), player.feet + glm::vec3(0.0f, 1.2f, 0.0f), 0.9f, 0.85f);
            PRED_LOG_INFO(AI, "Strike at {} (player {}) landed", player.name, player.id);
            break;
        }
    }
    UpdateDirector(dt, players);
    m_noises.clear();
    m_callsHeard = std::move(m_calls);
    m_calls.clear();
    UpdateGrips(dt);
}

void PredationGame::LearnFrom(const Creature& creature, float reward, const char* what)
{
    const TacticLearner::Tactic tactic = TacticLearner::Of(creature.Brain().RecentTactic(m_creatureClock));
    if (tactic == TacticLearner::Count)
    {
        return;
    }
    m_learned.Reward(tactic, reward);
    if (m_campaignOpen && IsAuthority())
    {
        m_campaign.learned = m_learned.ToJson();
        m_campaignDirty = true;
    }
    PRED_LOG_INFO(AI, "The brood learns: {} {} ({:+.1f}); now {}", TacticLearner::Name(tactic), what, reward, m_learned.Describe());
}

void PredationGame::UpdateDirector(float dt, const std::vector<SensedPlayer>& players)
{
    if (!cv_aiDirector.Get())
    {
        return;
    }
    const CreatureTuning::Director& tune = Tuning().director;
    // Their scent: where each has been, the last few minutes of it.
    for (const SensedPlayer& player : players)
    {
        std::deque<std::pair<glm::vec3, float>>& trail = m_scentTrails[player.id];
        if (player.alive && (trail.empty() || glm::distance(trail.back().first, player.feet) > 2.0f))
        {
            trail.emplace_back(player.feet, m_creatureClock);
        }
        while (!trail.empty() && m_creatureClock - trail.front().second > 240.0f)
        {
            trail.pop_front();
        }
    }
    // Pressure: something close to somebody, and anything busy with somebody. It builds over a minute or
    // two of that and drains away over a couple of quiet minutes.
    float close = 0.0f;
    bool contact = false;
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (!creature->Alive() || creature->Down())
        {
            continue;
        }
        for (const SensedPlayer& player : players)
        {
            if (player.alive)
            {
                close = std::max(close, 1.0f - glm::distance(creature->Position(), player.feet) / std::max(tune.closeRange, 1.0f));
            }
        }
        switch (creature->Brain().Current())
        {
        case Behavior::Hunt:
        case Behavior::Attack:
        case Behavior::Stalk:
        case Behavior::Drag:
        case Behavior::Ambush:
        case Behavior::Flank:
        case Behavior::Lure:
            contact = true;
            break;
        default:
            break;
        }
    }
    if (contact || close > 0.3f)
    {
        m_lastContact = m_creatureClock;
    }
    if (close > 0.05f || contact)
    {
        m_menace = std::min(m_menace + dt * (tune.buildClose * close + (contact ? tune.buildBusy : 0.0f)), 1.0f);
    }
    else
    {
        m_menace = std::max(m_menace - dt * tune.drain, 0.0f);
    }

    // Enough: the ones near the players are asked to give them room. Only those not in the middle of
    // something about somebody say yes; the rest are asked again in a moment.
    if (m_menace >= 1.0f && m_creatureClock >= m_directorAskAt)
    {
        m_directorAskAt = m_creatureClock + 2.0f;
        bool eased = false;
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            bool near = false;
            for (const SensedPlayer& player : players)
            {
                near = near || (player.alive && glm::distance(creature->Position(), player.feet) < 25.0f);
            }
            if (near && creature->Alive() && !creature->Down() &&
                creature->Brain().AskToWithdraw(tune.withdrawSeconds + tune.withdrawSecondsRange * (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)), m_creatureClock))
            {
                eased = true;
            }
        }
        if (eased)
        {
            m_menace = tune.afterEasing;
            PRED_LOG_INFO(AI, "Director: the players have been pressed long enough; easing off");
        }
    }

    // Too quiet: one creature with nothing to do is sent about where somebody is -- somewhere near them,
    // not them. It has to find them itself, with its own eyes and ears.
    if (m_creatureClock - m_lastContact > tune.quietSeconds && m_creatureClock >= m_directorHintAt && m_nav.Valid())
    {
        m_directorHintAt = m_creatureClock + tune.nudgeEvery + tune.nudgeEveryRange * (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX));
        std::vector<const SensedPlayer*> living;
        for (const SensedPlayer& player : players)
        {
            if (player.alive)
            {
                living.push_back(&player);
            }
        }
        Creature* idle = nullptr;
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (creature->Alive() && !creature->Down() && creature->Brain().Current() == Behavior::Roam &&
                !creature->Brain().Withdrawing(m_creatureClock))
            {
                idle = creature.get();
                break;
            }
        }
        if (idle != nullptr && !living.empty())
        {
            const SensedPlayer& who = *living[static_cast<size_t>((static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * static_cast<float>(living.size())) % living.size()];
            // Their scent, not them: the way they came, from where it passes nearest the creature (somewhere they were a minute or
            // more ago) on to where they were a little while ago -- so it has to find them itself at the end of it. Sent too near
            // them, it found them straight away, which read as it knowing.
            const std::deque<std::pair<glm::vec3, float>>& trail = m_scentTrails[who.id];
            size_t start = trail.size();
            float nearest = 1.0e9f;
            for (size_t i = 0; i < trail.size(); ++i)
            {
                const float gap = glm::distance(trail[i].first, idle->Position());
                if (m_creatureClock - trail[i].second > 60.0f && gap < nearest)
                {
                    nearest = gap;
                    start = i;
                }
            }
            std::vector<glm::vec3> scent;
            for (size_t i = start; i < trail.size() && m_creatureClock - trail[i].second > tune.scentFresh; ++i)
            {
                scent.push_back(trail[i].first);
            }
            if (scent.size() >= 3 && nearest < 60.0f)
            {
                idle->Brain().PickUpScent(scent, who.name, m_creatureClock);
                PRED_LOG_INFO(AI, "Director: creature {} put on {}'s scent, {} points of it", idle->NetId(), who.name, scent.size());
            }
        }
    }
}

PredationGame::Corpse* PredationGame::CorpseNear(const glm::vec3& at, float within)
{
    Corpse* best = nullptr;
    for (Corpse& corpse : m_corpses)
    {
        const float gap = glm::distance(corpse.at, at);
        if (gap < within && (best == nullptr || gap < glm::distance(best->at, at)))
        {
            best = &corpse;
        }
    }
    return best;
}

namespace
{

uint32_t WoundColour(const glm::vec3& colour, float wet)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return channel(colour.r) | (channel(colour.g) << 8) | (channel(colour.b) << 16) | (channel(wet) << 24);
}

// A bite wound, in its own frame: a crater a unit across lying on y = 0 -- a ragged lip of torn raw flesh
// standing a little proud, falling away inside to a centre so dark it reads as a hole going in -- and two
// arcs of punctures round it where the teeth went in. Painted per vertex; the material is white.
MeshData BiteWound(uint32_t variant)
{
    MeshData mesh;
    constexpr int kAround = 18;
    // Rings from the middle out: how far out, how high, and what colour.
    struct Ring
    {
        float out;
        float height;
        glm::vec3 colour;
        float wet;
    };
    const Ring rings[] = {{0.0f, -0.02f, {0.03f, 0.004f, 0.004f}, 0.25f},
                          {0.35f, 0.0f, {0.07f, 0.008f, 0.008f}, 0.3f},
                          {0.62f, 0.06f, {0.28f, 0.03f, 0.03f}, 0.35f},
                          {0.8f, 0.12f, {0.42f, 0.07f, 0.06f}, 0.45f},
                          {1.0f, 0.0f, {0.3f, 0.06f, 0.05f}, 0.6f}};
    const auto ragged = [&](int k, int r)
    {
        const float x = static_cast<float>(k * 131 + r * 57 + static_cast<int>(variant) * 311);
        return 0.78f + 0.44f * (0.5f + 0.5f * std::sin(x * 12.9898f) * std::cos(x * 4.1414f));
    };
    for (size_t r = 0; r < std::size(rings); ++r)
    {
        for (int k = 0; k < kAround; ++k)
        {
            const float angle = static_cast<float>(k) / kAround * glm::two_pi<float>();
            const float out = rings[r].out * (r == 0 ? 1.0f : ragged(k, static_cast<int>(r)));
            MeshVertex vertex;
            vertex.position = {std::cos(angle) * out, rings[r].height * (r >= 2 ? ragged(k, 9) : 1.0f), std::sin(angle) * out * 0.8f};
            vertex.normal = {0.0f, 1.0f, 0.0f};
            vertex.color = WoundColour(rings[r].colour, rings[r].wet);
            mesh.vertices.push_back(vertex);
        }
    }
    for (size_t r = 0; r + 1 < std::size(rings); ++r)
    {
        for (int k = 0; k < kAround; ++k)
        {
            const uint32_t a = static_cast<uint32_t>(r * kAround + k);
            const uint32_t b = static_cast<uint32_t>(r * kAround + (k + 1) % kAround);
            const uint32_t c = static_cast<uint32_t>((r + 1) * kAround + k);
            const uint32_t d = static_cast<uint32_t>((r + 1) * kAround + (k + 1) % kAround);
            mesh.indices.insert(mesh.indices.end(), {a, d, c, a, b, d});
        }
    }
    // Tooth punctures: small dark holes in two arcs, the upper jaw's and the lower's.
    for (int t = 0; t < 10; ++t)
    {
        const bool upper = t < 5;
        const float spread = (static_cast<float>(t % 5) - 2.0f) * 0.32f;
        const float angle = (upper ? -glm::half_pi<float>() : glm::half_pi<float>()) + spread;
        const float out = 1.18f + 0.08f * std::sin(static_cast<float>(t * 7 + static_cast<int>(variant) * 3));
        const glm::vec3 at{std::cos(angle) * out, 0.012f, std::sin(angle) * out * 0.8f};
        const float size = 0.07f + 0.03f * (t % 3 == 0 ? 1.0f : 0.0f);
        const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        MeshVertex middle;
        middle.position = at;
        middle.color = WoundColour({0.04f, 0.005f, 0.005f}, 0.3f);
        mesh.vertices.push_back(middle);
        for (int k = 0; k < 6; ++k)
        {
            const float around = static_cast<float>(k) / 6.0f * glm::two_pi<float>();
            MeshVertex edge;
            edge.position = at + glm::vec3(std::cos(around) * size, -0.004f, std::sin(around) * size);
            edge.color = WoundColour({0.3f, 0.05f, 0.05f}, 0.5f);
            mesh.vertices.push_back(edge);
        }
        for (uint32_t k = 0; k < 6; ++k)
        {
            mesh.indices.insert(mesh.indices.end(), {first, first + 1 + (k + 1) % 6, first + 1 + k});
        }
    }
    return mesh;
}

} // namespace

void PredationGame::MarkBite(Corpse& corpse, size_t part, const glm::vec3& near)
{
    const Transform* where = part < corpse.parts.size() && !corpse.gone[part] ? m_scene.GetTransform(corpse.parts[part]) : nullptr;
    const MeshRenderer* renderer = part < corpse.parts.size() ? m_scene.GetMeshRenderer(corpse.parts[part]) : nullptr;
    const Mesh* mesh = renderer != nullptr ? m_app->GetMeshes().Get(renderer->mesh) : nullptr;
    if (where == nullptr || mesh == nullptr || !mesh->bounds.IsValid())
    {
        return;
    }
    if (m_biteMeshes.empty())
    {
        for (uint32_t variant = 0; variant < 4; ++variant)
        {
            m_biteMeshes.push_back(m_app->GetMeshes().Upload(BiteWound(variant), "corpse_bite_" + std::to_string(variant)));
        }
    }
    // The face of the piece that looks most upward, as it lies: that is where a mouth gets at it.
    const glm::vec3 centre = (mesh->bounds.min + mesh->bounds.max) * 0.5f;
    const glm::vec3 half = (mesh->bounds.max - mesh->bounds.min) * 0.5f * where->scale;
    const glm::vec3 axes[3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    int best = 1;
    float bestUp = -2.0f;
    float sign = 1.0f;
    for (int k = 0; k < 3; ++k)
    {
        const float up = (where->rotation * axes[k]).y;
        if (std::abs(up) > bestUp)
        {
            bestUp = std::abs(up);
            best = k;
            sign = up >= 0.0f ? 1.0f : -1.0f;
        }
    }
    const glm::vec3 normal = where->rotation * (axes[best] * sign);
    // On that face, towards where it bit, not past its edges.
    // As big as the face allows, and wholly on it: a wound hanging off the edge of an arm is in the air.
    float narrowest = 1.0e9f;
    for (int k = 0; k < 3; ++k)
    {
        if (k != best)
        {
            narrowest = std::min(narrowest, half[k]);
        }
    }
    const float radius = std::min(0.06f, narrowest * 0.36f);
    glm::vec3 local = centre * where->scale + axes[best] * (sign * half[best]);
    const glm::vec3 toward = glm::inverse(where->rotation) * (near - where->position);
    for (int k = 0; k < 3; ++k)
    {
        if (k != best)
        {
            const float room = std::max(half[k] - radius * 1.3f, 0.0f);
            const float jitter = std::sin(static_cast<float>(corpse.marks.size()) * 2.3f + static_cast<float>(k)) * 0.35f;
            local[k] = std::clamp(toward[k] - centre[k] * where->scale[k] + jitter * half[k], -room, room) + centre[k] * where->scale[k];
        }
    }
    Transform mark;
    mark.position = where->position + where->rotation * local;
    mark.rotation = RotationBetween(glm::vec3(0.0f, 1.0f, 0.0f), normal) *
                    glm::angleAxis(static_cast<float>(corpse.marks.size()) * 1.7f, glm::vec3(0.0f, 1.0f, 0.0f));
    const float size = 0.8f + 0.4f * std::abs(std::sin(static_cast<float>(corpse.marks.size()) * 3.1f));
    // Lying just on the surface, a bite across: the crater's lip standing proud of it, its middle sunk.
    mark.position += normal * 0.003f;
    mark.scale = glm::vec3(radius) * std::min(size, 1.0f);
    const MeshHandle wound = m_biteMeshes[corpse.marks.size() % m_biteMeshes.size()];
    const Entity entity = m_scene.CreateMeshEntity("corpse_bite", mark, wound, Material::Diffuse({1.0f, 1.0f, 1.0f}, 0.6f));
    if (MeshRenderer* shown = m_scene.GetMeshRenderer(entity))
    {
        shown->castsShadow = false;
    }
    corpse.marks.push_back(entity);
    corpse.markOffsets.push_back(mark.position - corpse.at);
    corpse.markTurns.push_back(mark.rotation);
    corpse.markPart.push_back(part);
}

void PredationGame::PlaceCorpse(Corpse& corpse, const glm::vec3& to, float turn)
{
    corpse.at = to;
    const glm::quat spin = glm::angleAxis(-turn, glm::vec3(0.0f, 1.0f, 0.0f));
    for (size_t i = 0; i < corpse.parts.size() && i < corpse.offsets.size(); ++i)
    {
        if (Transform* where = m_scene.GetTransform(corpse.parts[i]))
        {
            where->position = to + spin * corpse.offsets[i];
            where->rotation = spin * corpse.turns[i];
        }
    }
    for (size_t i = 0; i < corpse.marks.size(); ++i)
    {
        if (Transform* where = m_scene.GetTransform(corpse.marks[i]))
        {
            where->position = to + spin * corpse.markOffsets[i];
            where->rotation = spin * corpse.markTurns[i];
        }
    }
}

void PredationGame::HandleCorpseIntents(Creature& creature, const CreatureIntent& intent, float dt)
{
    (void)dt;
    const int self = creature.NetId();
    // Taking one up, and putting it down: whichever it held that it no longer asks for, it has let go of.
    for (Corpse& corpse : m_corpses)
    {
        const bool wanted = corpse.id == intent.carry && creature.Alive() && !creature.Down();
        if (wanted && corpse.carriedBy < 0)
        {
            corpse.carriedBy = self;
            corpse.carryYaw = creature.Yaw();
            if (m_sessionMode == SessionMode::Host)
            {
                WorldEventMessage event;
                event.kind = WorldEventKind::CorpseCarried;
                event.index = static_cast<uint8_t>(self);
                event.position = corpse.at;
                m_host.Broadcast(event);
            }
        }
        else if (!wanted && corpse.carriedBy == self)
        {
            corpse.carriedBy = -1;
            glm::vec3 down = corpse.at;
            glm::vec3 onMesh;
            if (m_nav.Valid() && m_nav.NearestPoint(down, 1.5f, onMesh))
            {
                down.y = onMesh.y;
            }
            PlaceCorpse(corpse, down, creature.Yaw() - corpse.carryYaw);
            corpse.offsets = {};
            for (const Entity part : corpse.parts)
            {
                const Transform* where = m_scene.GetTransform(part);
                corpse.offsets.push_back(where != nullptr ? where->position - down : glm::vec3(0.0f));
            }
            for (size_t i = 0; i < corpse.parts.size() && i < corpse.turns.size(); ++i)
            {
                if (const Transform* where = m_scene.GetTransform(corpse.parts[i]))
                {
                    corpse.turns[i] = where->rotation;
                }
            }
            for (size_t i = 0; i < corpse.marks.size(); ++i)
            {
                if (const Transform* where = m_scene.GetTransform(corpse.marks[i]))
                {
                    corpse.markOffsets[i] = where->position - down;
                    corpse.markTurns[i] = where->rotation;
                }
            }
            if (m_sessionMode == SessionMode::Host)
            {
                WorldEventMessage event;
                event.kind = WorldEventKind::CorpseDropped;
                event.index = static_cast<uint8_t>(self);
                event.position = down;
                m_host.Broadcast(event);
            }
        }
    }
}

void PredationGame::SendBite(const Corpse& corpse, size_t part, const glm::vec3& at, bool torn)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::CorpseBitten;
    event.index = static_cast<uint8_t>(std::min<size_t>(part, 255));
    event.flag = torn;
    event.amount = std::clamp(corpse.meat, 0.0f, 1.0f);
    event.position = at;
    m_host.Broadcast(event);
}

void PredationGame::TearPart(Corpse& corpse, size_t part, const glm::vec3& near)
{
    if (part >= corpse.parts.size() || part >= corpse.gone.size() || corpse.gone[part])
    {
        return;
    }
    corpse.gone[part] = true;
    ++corpse.torn;
    const Transform* lost = m_scene.GetTransform(corpse.parts[part]);
    const glm::vec3 where = lost != nullptr ? lost->position : near;
    size_t stump = corpse.parts.size();
    float closest = 1.0e9f;
    for (size_t k = 0; k < corpse.parts.size(); ++k)
    {
        const Transform* other = m_scene.GetTransform(corpse.parts[k]);
        if (k != part && !corpse.gone[k] && other != nullptr && glm::distance(other->position, where) < closest)
        {
            closest = glm::distance(other->position, where);
            stump = k;
        }
    }
    if (Transform* piece = m_scene.GetTransform(corpse.parts[part]))
    {
        piece->scale = glm::vec3(0.0f);
    }
    // And whatever wounds were on it went with it.
    for (size_t m = 0; m < corpse.marks.size() && m < corpse.markPart.size(); ++m)
    {
        if (corpse.markPart[m] == part)
        {
            if (Transform* mark = m_scene.GetTransform(corpse.marks[m]))
            {
                mark->scale = glm::vec3(0.0f);
            }
        }
    }
    if (stump < corpse.parts.size())
    {
        MarkBite(corpse, stump, where);
    }
}

void PredationGame::UpdateCorpses(float dt)
{
    // Eaten where the mouth is -- on the host, which decides every mouthful and tells everybody where it
    // bit, and what came away. Left to each machine to eat the body the same way by itself from what the
    // creature's body was doing, the bites and the torn-off pieces came out different on every screen.
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (!IsAuthority())
        {
            break;
        }
        const Creature::Action& action = creature->CurrentAction();
        if (action.kind != RigAction::Feed || action.side <= 0 || !creature->Alive())
        {
            continue;
        }
        Corpse* corpse = CorpseNear(action.target, 2.0f);
        if (corpse == nullptr || corpse->flesh.empty())
        {
            continue;
        }
        size_t bitten = corpse->flesh.size();
        float nearest = 1.0e9f;
        for (size_t i = 0; i < corpse->parts.size() && i < corpse->flesh.size(); ++i)
        {
            const Transform* where = m_scene.GetTransform(corpse->parts[i]);
            if (where == nullptr || corpse->flesh[i] <= 0.0f)
            {
                continue;
            }
            const float gap = glm::distance(where->position, action.target);
            if (gap < nearest)
            {
                nearest = gap;
                bitten = i;
            }
        }
        if (bitten < corpse->flesh.size())
        {
            const float taken = std::min(dt * static_cast<float>(corpse->flesh.size()) / 30.0f, corpse->flesh[bitten]);
            corpse->flesh[bitten] -= taken;
            // A mark for every mouthful or so, where it bit.
            corpse->sinceMark += taken;
            if (corpse->sinceMark > 0.5f && corpse->marks.size() < 18)
            {
                corpse->sinceMark = 0.0f;
                MarkBite(*corpse, bitten, action.target);
                SendBite(*corpse, bitten, action.target, false);
            }
            // Chewed through at the far end of a limb: that piece comes away, and the stump is a wound. Never
            // more than three, and never the middle of it: the body stays a body.
            if (corpse->flesh[bitten] <= 0.0f && !corpse->gone[bitten] && corpse->torn < 3)
            {
                const float reach = glm::length(glm::vec2(corpse->offsets[bitten].x, corpse->offsets[bitten].z));
                size_t further = 0;
                for (const glm::vec3& offset : corpse->offsets)
                {
                    further += glm::length(glm::vec2(offset.x, offset.z)) > reach ? 1 : 0;
                }
                if (static_cast<float>(further) < static_cast<float>(corpse->offsets.size()) * 0.35f)
                {
                    TearPart(*corpse, bitten, action.target);
                    SendBite(*corpse, bitten, action.target, true);
                }
            }
        }
        float left = 0.0f;
        for (const float f : corpse->flesh)
        {
            left += f;
        }
        corpse->meat = left / static_cast<float>(corpse->flesh.size());
    }

    for (Corpse& corpse : m_corpses)
    {
        // In somebody's jaws: dragged along in front of them, turned as they turn.
        if (corpse.carriedBy >= 0)
        {
            const Creature* carrier = nullptr;
            for (const std::unique_ptr<Creature>& creature : m_creatures)
            {
                if (creature->NetId() == corpse.carriedBy)
                {
                    carrier = creature.get();
                }
            }
            if (carrier == nullptr || !carrier->Alive())
            {
                corpse.carriedBy = -1;
            }
            else
            {
                const glm::vec3 ahead = carrier->Position() + carrier->Forward() * (carrier->Anatomy().length * 0.55f + 0.45f);
                PlaceCorpse(corpse, glm::vec3(ahead.x, carrier->Position().y + 0.05f, ahead.z), carrier->Yaw() - corpse.carryYaw);
            }
        }
        // A piece that has been bitten at a good deal is darker and wetter for it, a little; the marks say the
        // rest. Nothing goes, and nothing untouched changes.
        for (size_t i = 0; i < corpse.parts.size() && i < corpse.flesh.size(); ++i)
        {
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(corpse.parts[i]))
            {
                Material look = corpse.looks[i];
                const float raw = std::min((1.0f - corpse.flesh[i]) * 0.4f, 0.3f);
                look.baseColor = glm::mix(look.baseColor, glm::vec3(0.22f, 0.03f, 0.03f), raw);
                look.roughness = glm::mix(look.roughness, 0.35f, raw);
                renderer->material = look;
            }
        }
    }
}

void PredationGame::UpdateCreatureVisuals(float dt)
{
    UpdateCorpses(dt);
    if (!(m_paused && m_sessionMode == SessionMode::Offline))
    {
        UpdateGiant(dt);
    }
    // A client's creatures have no mind here. They are eased towards what the host last said.
    const bool shownOnly = !IsAuthority();
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (shownOnly)
        {
            creature->FollowReceived(dt);
        }
        creature->UpdateVisual(dt);
    }
}

void PredationGame::SendCreatureState()
{
    CreatureStateMessage state;
    state.sequence = ++m_creatureSequence;
    FillGiantState(state.giant);
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (state.count >= kMaxCreatures)
        {
            break;
        }
        CreatureSnapshot& entry = state.creatures[state.count++];
        entry.id = creature->NetId();
        entry.seed = creature->Brain().Traits().seed;
        entry.position = creature->Position();
        entry.yaw = creature->Yaw();
        entry.speed = creature->Speed();
        entry.windup = creature->Brain().Intent().windup;
        entry.health = creature->Health() / creature->MaxHealth();
        entry.alive = creature->Alive();
        // Whether it is really dead is not sent separately from whether it is lying there: a client
        // draws both the same, and that is the trick.
        entry.down = creature->Down() && creature->Alive();
        entry.crouch = creature->Crouch();
        entry.behavior = static_cast<uint8_t>(creature->Brain().Current());
        const Creature::Action& action = creature->CurrentAction();
        entry.action = static_cast<uint8_t>(action.kind);
        entry.actionPhase = action.phase;
        entry.actionSide = static_cast<int8_t>(action.side > 0 ? 1 : -1);
        entry.actionTarget = action.target;
        entry.airborne = creature->Airborne();
        entry.look = creature->Looking();
        entry.lookAt = creature->LookingAt();
        entry.cling = static_cast<uint8_t>(creature->Clinging());
        entry.wallYaw = creature->WallYaw();
        entry.stand = creature->StandWanted();
    }
    m_host.SendCreatureState(state);
}

void PredationGame::ApplyCreatureState(const CreatureStateMessage& state)
{
    ApplyGiantState(state.giant);
    // Whatever the host no longer has goes. Matched on the seed as well as the number, because the
    // host numbers creatures from nought again each game: the same number with a different seed is a
    // different animal, and has to be built as one.
    std::erase_if(m_creatures,
                  [&](const std::unique_ptr<Creature>& creature)
                  {
                      for (uint8_t i = 0; i < state.count; ++i)
                      {
                          if (state.creatures[i].id == creature->NetId() &&
                              state.creatures[i].seed == creature->Brain().Traits().seed)
                          {
                              return false;
                          }
                      }
                      return true;
                  });

    for (uint8_t i = 0; i < state.count; ++i)
    {
        const CreatureSnapshot& shown = state.creatures[i];
        Creature* creature = nullptr;
        for (const std::unique_ptr<Creature>& existing : m_creatures)
        {
            if (existing->NetId() == shown.id)
            {
                creature = existing.get();
                break;
            }
        }
        if (creature == nullptr)
        {
            // Built from the same seed, so it is the same animal the host has -- which matters more
            // once its body is generated from that seed rather than from boxes.
            m_creatures.push_back(std::make_unique<Creature>(m_scene, m_app->GetMeshes(), m_app->GetPhysics(),
                                                             &m_nav, CreatureTraits::FromSeed(shown.seed),
                                                             shown.position, cv_aiHealthScale.Get()));
            creature = m_creatures.back().get();
            creature->SetNetId(shown.id);
            HookCreature(*creature);
            PRED_LOG_INFO(AI, "Shown the host's creature {} (seed {})", shown.id, shown.seed);
        }
        creature->Receive(shown.position, shown.yaw, shown.speed, shown.windup, shown.health, shown.alive,
                          shown.down, shown.crouch);
        Creature::Action action;
        action.kind = shown.action <= static_cast<uint8_t>(RigAction::Sleep) ? static_cast<RigAction>(shown.action) : RigAction::None;
        action.phase = shown.actionPhase;
        action.side = shown.actionSide;
        action.target = shown.actionTarget;
        creature->SetShownAction(action, shown.airborne, shown.look, shown.lookAt);
        creature->SetShownCling(static_cast<Creature::Cling>(std::min<uint8_t>(shown.cling, 3)), shown.wallYaw);
        creature->SetShownStand(shown.stand);
        creature->SetShownBehavior(shown.behavior <= static_cast<uint8_t>(Behavior::Feed) ? static_cast<Behavior>(shown.behavior)
                                                                                         : Behavior::Roam);
    }
}

void PredationGame::DrawCreatureOverlays(DebugDraw& draw)
{
    if (DebugCategories::IsEnabled(DebugCategory::Navigation))
    {
        m_nav.Draw(draw);
    }
    const bool mind = DebugCategories::IsEnabled(DebugCategory::AI) || m_showBrain;
    const bool senses = DebugCategories::IsEnabled(DebugCategory::Perception) || m_showBrain;
    if (!mind && !senses)
    {
        return;
    }
    // A marker is left out when the camera is inside or right beside it. Most of them are about the
    // player -- where it heard them, where it thinks they are -- so in first person they sit on your
    // own head, and a wire sphere drawn round the camera is lines across the whole screen that say
    // nothing.
    // Where the picture is taken from, worked out the way the renderer does it.
    const glm::vec3 viewer =
        m_cameraMode == CameraMode::Fly ? m_camera.position : m_player.View().eyePosition;
    const auto marker = [&](const glm::vec3& centre, float radius, uint32_t colour, int segments)
    {
        if (glm::distance(centre, viewer) > radius + 1.5f)
        {
            draw.Sphere(centre, radius, colour, segments);
        }
    };

    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const CreatureBrain& brain = creature->Brain();
        const glm::vec3 eye = creature->Eye();
        if (senses)
        {
            // The field of view: its two edges and an arc at the range it sees to, level with its eye.
            const float range = std::max(brain.SightRange(), CreatureBrain::CloseSense());
            const float half = glm::radians(65.0f);
            const float yaw = creature->Yaw();
            const auto along = [&](float angle)
            { return glm::vec3(std::sin(yaw + angle), 0.0f, -std::cos(yaw + angle)); };
            const uint32_t cone = Color::RGBA(240, 200, 90, 150);
            draw.Line(eye, eye + along(-half) * range, cone);
            draw.Line(eye, eye + along(half) * range, cone);
            glm::vec3 previous = eye + along(-half) * range;
            for (int i = 1; i <= 16; ++i)
            {
                const glm::vec3 next = eye + along(-half + 2.0f * half * static_cast<float>(i) / 16.0f) * range;
                draw.Line(previous, next, cone);
                previous = next;
            }

            // Each player it knows of: a line coloured by how much of a sighting it has, and a marker
            // where it thinks they are.
            for (const CreatureBrain::Track& track : brain.Tracks())
            {
                const float e = track.exposure;
                const uint32_t colour = track.visible ? Color::kRed
                                                      : Color::RGBA(static_cast<uint8_t>(90 + 150 * e),
                                                                    static_cast<uint8_t>(200 - 120 * e), 90, 200);
                const glm::vec3 end = track.lastKnown + glm::vec3(0.0f, 1.1f, 0.0f);
                // Not when it ends on the viewer: a line into the camera is a streak across the view.
                if ((e > 0.01f || track.visible) && glm::distance(end, viewer) > 2.0f)
                {
                    draw.Line(eye, end, colour);
                }
                // Only once they are out of sight, which is when "where it thinks they are" and
                // "where they are" can differ. While it can see them the marker is on their feet --
                // and drawn at your own feet it slices through the whole first-person view.
                if (!track.visible && track.confidence > 0.05f)
                {
                    marker(track.lastKnown + glm::vec3(0.0f, 0.1f, 0.0f), 0.15f + 0.2f * track.confidence,
                                Color::kMagenta, 10);
                }
            }

            // What it has heard, as a ring where the sound was, fading.
            for (const CreatureBrain::Heard& heard : brain.RecentNoises())
            {
                const float age = std::clamp((m_creatureClock - heard.time) / 12.0f, 0.0f, 1.0f);
                const auto alpha = static_cast<uint8_t>(220.0f * (1.0f - age));
                marker(heard.noise.position, 0.25f + heard.strength * 0.6f, Color::RGBA(90, 180, 255, alpha), 12);
            }
        }
        if (mind)
        {
            // Where it is going, and why: the route, and what it is interested in.
            const std::vector<glm::vec3>& route = brain.Route();
            glm::vec3 from = creature->Position() + glm::vec3(0.0f, 0.1f, 0.0f);
            for (const glm::vec3& corner : route)
            {
                const glm::vec3 to = corner + glm::vec3(0.0f, 0.1f, 0.0f);
                draw.Line(from, to, Color::kGreen);
                from = to;
            }
            if (!brain.Interest().resolved)
            {
                marker(brain.Interest().position + glm::vec3(0.0f, 0.3f, 0.0f), 0.3f, Color::kCyan, 10);
            }

            // Its search, as a chain from where it is through the places still to look, lockers marked.
            if (brain.Current() == Behavior::Search)
            {
                glm::vec3 chain = creature->Position() + glm::vec3(0.0f, 0.3f, 0.0f);
                for (size_t i = brain.SearchStep(); i < brain.SearchPlan().size(); ++i)
                {
                    const CreatureBrain::SearchStop& stop = brain.SearchPlan()[i];
                    const glm::vec3 to = stop.point + glm::vec3(0.0f, 0.3f, 0.0f);
                    draw.Line(chain, to, Color::kYellow);
                    marker(to, stop.place >= 0 ? 0.35f : 0.2f, stop.place >= 0 ? Color::kRed : Color::kYellow, 8);
                    chain = to;
                }
            }

            // Where it expects people: a square on the ground for each warm cell, redder for warmer.
            for (const CreatureBrain::HeatCell& cell : brain.Heat())
            {
                const float x0 = static_cast<float>(cell.x) * CreatureBrain::kHeatCell;
                const float z0 = static_cast<float>(cell.z) * CreatureBrain::kHeatCell;
                const float x1 = x0 + CreatureBrain::kHeatCell;
                const float z1 = z0 + CreatureBrain::kHeatCell;
                const float y = creature->Position().y + 0.05f;
                const float warm = std::clamp(cell.heat / 5.0f, 0.1f, 1.0f);
                const uint32_t colour =
                    Color::RGBA(255, static_cast<uint8_t>(200 - 160 * warm), 60, static_cast<uint8_t>(60 + 150 * warm));
                draw.Line({x0, y, z0}, {x1, y, z0}, colour);
                draw.Line({x1, y, z0}, {x1, y, z1}, colour);
                draw.Line({x1, y, z1}, {x0, y, z1}, colour);
                draw.Line({x0, y, z1}, {x0, y, z0}, colour);
            }

            // The cover it last weighed while stalking: a post at each candidate, as tall as it scored,
            // purple where a player could see it and orange where none could, and the one it chose
            // ringed. Why it waits where it waits, at a glance.
            if (brain.Current() == Behavior::Stalk)
            {
                for (const CreatureBrain::CoverCandidate& candidate : brain.Cover())
                {
                    const uint32_t colour =
                        candidate.hidden ? Color::RGBA(240, 150, 60, 220) : Color::RGBA(150, 90, 200, 160);
                    draw.Line(candidate.position, candidate.position + glm::vec3(0.0f, 0.2f + 2.0f * candidate.score, 0.0f),
                              colour);
                }
                if (brain.HasCoverPoint())
                {
                    marker(brain.CoverPoint() + glm::vec3(0.0f, 0.2f, 0.0f), 0.45f, Color::kYellow, 12);
                }
            }
            // Where it means to lie in wait, and what it will be watching: a red ring and a line to the
            // doorway or the opening.
            if (brain.Current() == Behavior::Ambush && brain.Ambush().valid)
            {
                const CreatureBrain::AmbushPlan& plan = brain.Ambush();
                marker(plan.point + glm::vec3(0.0f, 0.15f, 0.0f), 0.5f, Color::RGBA(255, 70, 60, 230), 14);
                draw.Line(plan.point + glm::vec3(0.0f, 0.4f, 0.0f), plan.watch + glm::vec3(0.0f, 0.4f, 0.0f),
                          Color::RGBA(255, 120, 90, 200));
            }
            // Where it is going round to, from where the shooting was.
            if (brain.Current() == Behavior::Flank && brain.HasFlankPoint())
            {
                marker(brain.FlankPoint() + glm::vec3(0.0f, 0.15f, 0.0f), 0.45f, Color::RGBA(120, 200, 255, 230), 12);
                draw.Line(brain.Interest().position + glm::vec3(0.0f, 0.3f, 0.0f),
                          brain.FlankPoint() + glm::vec3(0.0f, 0.3f, 0.0f), Color::RGBA(120, 200, 255, 140));
            }
            // Where it is keeping clear of: a dim red ring round each place it was frightened.
            for (const CreatureBrain::Danger& danger : brain.Dangers())
            {
                if (danger.until > m_creatureClock)
                {
                    marker(danger.at + glm::vec3(0.0f, 0.1f, 0.0f), 3.0f, Color::RGBA(200, 60, 60, 110), 20);
                }
            }
        }
        // The mouths of the crawlspaces, where something too big to follow waits.
        for (const glm::vec3& mouth : m_nav.CrawlMouths())
        {
            marker(mouth + glm::vec3(0.0f, 0.05f, 0.0f), 0.3f, Color::RGBA(255, 120, 220, 200), 8);
        }
    }
}

#if PRED_DEV_TOOLS
namespace
{

// The colours the inspector speaks in. One meaning each, used everywhere, so a glance at a colour is
// already half the reading: green is what it chose or can see, amber is uncertain, red is danger or
// damage, grey is detail.
const ImVec4 kChosen{0.50f, 0.92f, 0.56f, 1.0f};
const ImVec4 kUnsure{0.98f, 0.78f, 0.36f, 1.0f};
const ImVec4 kDanger{0.96f, 0.46f, 0.40f, 1.0f};
const ImVec4 kQuiet{0.58f, 0.60f, 0.64f, 1.0f};

ImVec4 BehaviorColour(Behavior behavior)
{
    switch (behavior)
    {
    case Behavior::Attack:
    case Behavior::Drag: return kDanger;
    case Behavior::Hunt:
    case Behavior::Stalk:
    case Behavior::Search: return ImVec4(0.96f, 0.64f, 0.38f, 1.0f);
    case Behavior::Investigate:
    case Behavior::Observe: return kUnsure;
    case Behavior::Retreat:
    case Behavior::PlayDead: return ImVec4(0.62f, 0.70f, 0.98f, 1.0f);
    case Behavior::Ambush:
    case Behavior::Flank: return ImVec4(0.96f, 0.64f, 0.38f, 1.0f);
    case Behavior::Avoid:
    case Behavior::Warn: return kUnsure;
    case Behavior::Roam: break;
    }
    return kQuiet;
}

// A bar with its number written on it and a colour of its own, so three feelings side by side are
// three things rather than three identical grey strips.
void Meter(const char* label, float value, const ImVec4& colour, float width = -1.0f)
{
    char text[64];
    std::snprintf(text, sizeof(text), "%s %.2f", label, value);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, colour);
    ImGui::ProgressBar(std::clamp(value, 0.0f, 1.0f), ImVec2(width, 0.0f), text);
    ImGui::PopStyleColor();
}

// A small coloured tag for a state that matters more than a line of text does.
void Chip(const char* text, const ImVec4& colour)
{
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(colour.x * 0.35f, colour.y * 0.35f, colour.z * 0.35f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(colour.x * 0.35f, colour.y * 0.35f, colour.z * 0.35f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(colour.x * 0.35f, colour.y * 0.35f, colour.z * 0.35f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::SmallButton(text);
    ImGui::PopStyleColor(4);
    ImGui::SameLine();
}

std::string Ago(float seconds)
{
    if (seconds < 0.0f || seconds > 1.0e8f)
    {
        return "never";
    }
    char text[32];
    if (seconds < 60.0f)
    {
        std::snprintf(text, sizeof(text), "%.1fs ago", seconds);
    }
    else
    {
        std::snprintf(text, sizeof(text), "%dm %02ds ago", static_cast<int>(seconds) / 60, static_cast<int>(seconds) % 60);
    }
    return text;
}

} // namespace
#endif

void PredationGame::DrawGiantMind()
{
#if PRED_DEV_TOOLS
    Giant& giant = *m_giant;
    const glm::vec3 me = m_player.State().position;
    ImGui::TextColored(kWarning, "GIANT");
    ImGui::SameLine();
    ImGui::TextWrapped("%s", giant.Describe().c_str());
    ImGui::Text("%s -- %s", Giant::ModeName(giant.CurrentMode()), giant.Goal().c_str());
    ImGui::Text("%.0f m from you%s", glm::distance(giant.Position(), me),
                giant.Holding() >= 0 ? ("; holding player " + std::to_string(giant.Holding())).c_str() : "");
    if (giant.Target() >= 0)
    {
        ImGui::Text("After player %d", giant.Target());
    }
    Meter("health", giant.Health() / std::max(giant.MaxHealth(), 1.0f), ImVec4(0.45f, 0.85f, 0.5f, 1.0f));
    Meter("playing rough", giant.Annoyed(), kDanger);
    for (const auto& [id, aware] : giant.Awareness())
    {
        Meter(("made out player " + std::to_string(id)).c_str(), std::min(aware, 1.0f), ImVec4(0.96f, 0.64f, 0.38f, 1.0f));
    }
    if (ImGui::SmallButton("Hurt 200"))
    {
        giant.TakeDamage(200.0f, LocalPlayerId(), m_creatureClock);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Drop them"))
    {
        giant.Drop(m_creatureClock);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Go to it"))
    {
        const glm::vec3 off = glm::normalize(glm::vec3(me.x - giant.Position().x, 0.0f, me.z - giant.Position().z) + glm::vec3(1e-4f));
        glm::vec3 to = giant.Position() + off * (giant.Size() * 1.2f);
        to.y = m_facility.Built() ? m_facility.Terrain().GroundHeight(to.x, to.z) + 0.2f : to.y;
        m_player.Teleport(to);
    }
#endif
}

void PredationGame::DrawBrainInspector()
{
#if PRED_DEV_TOOLS
    // Open when asked for with ai_brain, or with the AI category on while the overlay is up.
    const bool byCategory = DebugCategories::IsEnabled(DebugCategory::AI) && m_app->IsOverlayVisible();
    if (!m_showBrain && !byCategory)
    {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->WorkSize.x - 560.0f, 60.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(540.0f, 720.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(420.0f, 300.0f), ImVec2(FLT_MAX, FLT_MAX));
    bool open = true;
    const bool shown = ImGui::Begin("Creature brain", &open);
    if (!open)
    {
        m_showBrain = false;
        DebugCategories::SetEnabled(DebugCategory::AI, false);
    }
    if (!shown)
    {
        ImGui::End();
        return;
    }
    if (!IsAuthority())
    {
        // The copies here have a brain object, but it never runs: showing it would be showing a mind
        // that is not thinking. What this machine does know is what it is being shown.
        ImGui::TextWrapped("The host runs the creatures; their minds are on the host's machine. This one "
                           "is only shown where they are.");
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            ImGui::Text("#%u  seed %u  %s  %.1f m/s  %s", creature->NetId(), creature->Brain().Traits().seed,
                        creature->Alive() ? "alive" : "dead", creature->Speed(),
                        RigActionName(creature->CurrentAction().kind));
            ImGui::ProgressBar(creature->Health() / creature->MaxHealth(), ImVec2(-1.0f, 0.0f), "health");
        }
        ImGui::End();
        return;
    }
    // The giant, when there is one: what it is, what it is doing and whom it is after, how far it has made each of them out.
    if (m_giant)
    {
        DrawGiantMind();
        ImGui::Separator();
    }
    if (m_creatures.empty())
    {
        if (m_arrivalsPending > 0)
        {
            ImGui::Text("Arrives in %.0f s, somewhere nobody is looking.",
                        std::max(m_arrivalAt - m_creatureClock, 0.0f));
        }
        else
        {
            ImGui::TextUnformatted("No creatures. None arrive on their own (ai.creatures is 0).");
        }
        if (ImGui::Button("Make one in front of me"))
        {
            m_app->GetConsole().Execute("spawn_creature 0 ahead");
        }
        ImGui::SameLine();
        ImGui::TextDisabled("spawn_creature [seed] [ahead]");
        ImGui::End();
        return;
    }

    // --- Which one --------------------------------------------------------------------------------
    //
    // By what it is and what it is doing, not by an index: "#3 crawler, 12 m, Hunt" is a creature you
    // can find on the screen, and "2" is not.
    const glm::vec3 me = m_player.State().position;
    const auto nearestTo = [&](const glm::vec3& point)
    {
        int best = 0;
        float bestDistance = 1.0e9f;
        for (size_t i = 0; i < m_creatures.size(); ++i)
        {
            const float away = glm::distance(m_creatures[i]->Position(), point);
            if (m_creatures[i]->Alive() && away < bestDistance)
            {
                bestDistance = away;
                best = static_cast<int>(i);
            }
        }
        return best;
    };
    if (m_brainFollowNearest)
    {
        m_inspectedCreature = nearestTo(me);
    }
    m_inspectedCreature = std::clamp(m_inspectedCreature, 0, static_cast<int>(m_creatures.size()) - 1);
    const auto labelOf = [&](const Creature& c)
    {
        char label[128];
        std::snprintf(label, sizeof(label), "#%u  %s %s %s  %.0f m  %s%s", c.NetId(),
                      TemperamentName(c.Brain().Traits().temperament), SizeClassName(c.Capabilities().size),
                      BodyPlanName(c.Anatomy().plan), glm::distance(c.Position(), me), BehaviorName(c.Brain().Current()),
                      c.Alive() ? "" : "  (dead)");
        return std::string(label);
    };
    // A list always open, a few rows high, not a drop-down: the drop-down's list would not take a pick (you, 2026-11-23, twice) --
    // FIX 713.
    const float rowsHigh = static_cast<float>(std::min<size_t>(m_creatures.size(), 6)) * ImGui::GetTextLineHeightWithSpacing() + 6.0f;
    if (ImGui::BeginListBox("##which", ImVec2(-1.0f, rowsHigh)))
    {
        for (size_t i = 0; i < m_creatures.size(); ++i)
        {
            const bool selected = static_cast<int>(i) == m_inspectedCreature;
            ImGui::PushStyleColor(ImGuiCol_Text, BehaviorColour(m_creatures[i]->Brain().Current()));
            // (Its label changes as it goes -- how far, what it is doing -- so its identity is its index: with the label as its identity
            // a click began on one label and ended on another, and nothing was picked -- you, 2026-11-23.)
            const std::string item = labelOf(*m_creatures[i]) + "###creature" + std::to_string(i);
            if (ImGui::Selectable(item.c_str(), selected))
            {
                m_inspectedCreature = static_cast<int>(i);
                m_brainFollowNearest = false;
            }
            ImGui::PopStyleColor();
            if (selected && m_brainFollowNearest)
            {
                ImGui::SetScrollHereY();
            }
        }
        ImGui::EndListBox();
    }
    if (ImGui::Button("Nearest"))
    {
        m_inspectedCreature = nearestTo(me);
    }
    ImGui::SameLine();
    if (ImGui::Button("Looked at"))
    {
        // Whichever is nearest the middle of the screen, within a cone: the one you are pointing at.
        const glm::vec3 from = m_camera.position;
        const glm::vec3 forward = m_camera.Forward();
        float best = std::cos(glm::radians(14.0f));
        for (size_t i = 0; i < m_creatures.size(); ++i)
        {
            const glm::vec3 to = m_creatures[i]->Eye() - from;
            const float length = glm::length(to);
            const float along = length > 1e-3f ? glm::dot(to / length, forward) : 0.0f;
            if (along > best)
            {
                best = along;
                m_inspectedCreature = static_cast<int>(i);
                m_brainFollowNearest = false;
            }
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("Follow", &m_brainFollowNearest);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Always show whichever living creature is nearest you.");
    }

    Creature& creature = *m_creatures[static_cast<size_t>(m_inspectedCreature)];
    const CreatureBrain& brain = creature.Brain();

    // --- Hands on -----------------------------------------------------------------------------------
    bool frozen = cv_aiFreeze.Get();
    ImGui::SameLine();
    if (ImGui::Checkbox("Freeze all", &frozen))
    {
        cv_aiFreeze.Set(frozen);
    }
    if (ImGui::SmallButton("Hurt 25%"))
    {
        creature.TakeDamage(creature.MaxHealth() * 0.25f / std::max(1.0f - creature.Capabilities().armour, 0.1f),
                            LocalPlayerId(), me + glm::vec3(0.0f, 1.5f, 0.0f), m_creatureClock);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Kill"))
    {
        creature.TakeDamage(creature.MaxHealth() * 50.0f, LocalPlayerId(), me + glm::vec3(0.0f, 1.5f, 0.0f), m_creatureClock);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Go to it"))
    {
        // Behind it, a few metres off, rather than inside it.
        m_player.Teleport(creature.Position() - creature.Forward() * 4.0f + glm::vec3(0.0f, 0.2f, 0.0f));
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Log mind"))
    {
        m_app->GetConsole().Execute("creature_mind");
    }

    ImGui::Separator();

    // --- At a glance --------------------------------------------------------------------------------
    {
        char health[64];
        std::snprintf(health, sizeof(health), "%.0f / %.0f", creature.Health(), creature.MaxHealth());
        const float fraction = creature.Health() / std::max(creature.MaxHealth(), 1.0f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, fraction > 0.5f ? kChosen : fraction > 0.25f ? kUnsure : kDanger);
        ImGui::ProgressBar(fraction, ImVec2(-1.0f, 0.0f), health);
        ImGui::PopStyleColor();

        {
            // What sort of animal it is, before anything about what it is doing.
            const Temperament temperament = brain.Traits().temperament;
            char kind[48];
            std::snprintf(kind, sizeof(kind), "%s%s", TemperamentName(temperament),
                          brain.Traits().Captures() ? ", takes people" : "");
            for (char* c = kind; *c != '\0'; ++c)
            {
                *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
            }
            Chip(kind, temperament == Temperament::Predator ? kDanger
                       : temperament == Temperament::Territorial ? ImVec4(0.96f, 0.64f, 0.38f, 1.0f)
                       : temperament == Temperament::Timid ? ImVec4(0.62f, 0.70f, 0.98f, 1.0f)
                                                            : kUnsure);
        }
        if (brain.Dead())
        {
            Chip("DEAD", kDanger);
        }
        else if (creature.Down())
        {
            Chip("PLAYING DEAD", ImVec4(0.62f, 0.70f, 0.98f, 1.0f));
        }
        if (creature.Ragdolled())
        {
            Chip("RAGDOLL", kQuiet);
        }
        if (creature.Airborne() > 0.0f)
        {
            Chip("JUMPING", kUnsure);
        }
        if (brain.Holding() >= 0)
        {
            char holding[48];
            std::snprintf(holding, sizeof(holding), "HOLDING PLAYER %d", brain.Holding());
            Chip(holding, kDanger);
        }
        if (frozen)
        {
            Chip("FROZEN", ImVec4(0.55f, 0.80f, 0.98f, 1.0f));
        }
        ImGui::TextDisabled("%.1f m/s, %.0f m from you", creature.Speed(), glm::distance(creature.Position(), me));

        // What it is doing, in its own colour, with who at and what for.
        ImGui::PushStyleColor(ImGuiCol_Text, BehaviorColour(brain.Current()));
        ImGui::SetWindowFontScale(1.25f);
        ImGui::TextUnformatted(BehaviorName(brain.Current()));
        ImGui::SetWindowFontScale(1.0f);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        std::string target;
        for (const CreatureBrain::Track& track : brain.Tracks())
        {
            if (track.id == brain.CurrentTarget())
            {
                target = " -> " + track.name;
            }
        }
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s  %s", target.c_str(), brain.CurrentGoal().c_str());
        const Creature::Action& action = creature.CurrentAction();
        if (action.kind != RigAction::None)
        {
            char phase[64];
            std::snprintf(phase, sizeof(phase), "%s%s%s", RigActionName(action.kind),
                          brain.CurrentAttack() != AttackKind::None ? ": " : "",
                          brain.CurrentAttack() != AttackKind::None ? AttackKindName(brain.CurrentAttack()) : "");
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kDanger);
            ImGui::ProgressBar(action.phase, ImVec2(-1.0f, 0.0f), phase);
            ImGui::PopStyleColor();
        }

        const CreatureBrain::State& feelings = brain.Feelings();
        const float third = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.0f) / 3.0f;
        Meter("pain", std::min(feelings.pain, 1.0f), kDanger, third);
        ImGui::SameLine();
        Meter("fear", feelings.fear, ImVec4(0.62f, 0.70f, 0.98f, 1.0f), third);
        ImGui::SameLine();
        Meter("arousal", feelings.arousal, ImVec4(0.96f, 0.64f, 0.38f, 1.0f), third);
        // What it needs: hungry, it hunts harder; tired, it goes home to sleep.
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2.0f;
        Meter("hunger", brain.Hunger(), ImVec4(0.86f, 0.42f, 0.42f, 1.0f), half);
        ImGui::SameLine();
        Meter(brain.Asleep() ? "tired (asleep)" : "tired", brain.Fatigue(), ImVec4(0.58f, 0.58f, 0.80f, 1.0f), half);
    }

    if (!ImGui::BeginTabBar("##brain"))
    {
        ImGui::End();
        return;
    }
    // A tab asked for from the console is selected once, and then left to the mouse.
    const std::string wantedTab = std::exchange(m_brainTab, std::string());
    const auto TabFlags = [&](const char* key)
    { return wantedTab == key ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };

    // --- Thinking: every option it weighed, best first, and why -------------------------------------
    if (ImGui::BeginTabItem("Thinking", nullptr, TabFlags("thinking")))
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Each score is its considerations multiplied together. Open a row to see them.");
        ImGui::PopTextWrapPos();
        if (ImGui::BeginTable("##options", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("option", ImGuiTableColumnFlags_WidthStretch, 0.55f);
            ImGui::TableSetupColumn("score", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            const float top = brain.Options().empty() ? 1.0f : std::max(brain.Options().front().score, 0.01f);
            for (const CreatureBrain::Option& option : brain.Options())
            {
                const bool chosen = option.behavior == brain.Current() && option.target == brain.CurrentTarget();
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(&option);
                ImGui::PushStyleColor(ImGuiCol_Text, chosen ? kChosen : BehaviorColour(option.behavior));
                const bool expanded = ImGui::TreeNodeEx(option.label.c_str(), ImGuiTreeNodeFlags_SpanFullWidth);
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                char score[32];
                std::snprintf(score, sizeof(score), "%.3f%s", option.score, chosen ? "  chosen" : "");
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, chosen ? kChosen : kQuiet);
                ImGui::ProgressBar(option.score / top, ImVec2(-1.0f, 0.0f), score);
                ImGui::PopStyleColor();
                if (expanded)
                {
                    for (const CreatureBrain::Consideration& c : option.considerations)
                    {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::Indent();
                        ImGui::TextDisabled("x %s", c.name);
                        ImGui::Unindent();
                        ImGui::TableNextColumn();
                        Meter("", c.value, c.value < 0.3f ? kDanger : c.value < 0.7f ? kUnsure : kChosen);
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    // --- Senses: who it can see and hear, and why not ----------------------------------------------
    if (ImGui::BeginTabItem("Senses", nullptr, TabFlags("senses")))
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Sees %.0f m, hears x%.2f. Somebody counts as seen once \"made out\" fills; the six "
                            "factors are multiplied, so any one at nought is why it cannot see them.",
                            brain.SightRange(), brain.Traits().hearing);
        ImGui::PopTextWrapPos();
        for (const CreatureBrain::Track& track : brain.Tracks())
        {
            ImGui::PushID(track.id);
            ImGui::SeparatorText(track.name.c_str());
            const CreatureBrain::Track::SightCheck& sight = track.sight;
            const bool seen = track.visible;
            const bool blind = sight.visibility <= 0.001f;
            ImGui::PushStyleColor(ImGuiCol_Text, seen ? kChosen : blind ? kDanger : kUnsure);
            ImGui::Text("%s", sight.verdict);
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::TextDisabled("%.1f m", sight.distance);
            ImGui::SameLine();
            if (track.hostile)
            {
                ImGui::TextColored(kDanger, "  means them harm");
            }
            else
            {
                ImGui::TextDisabled("  leaves them be");
            }
            if (track.harm > 0.0f)
            {
                ImGui::SameLine();
                ImGui::TextColored(kDanger, "  hurt it %.0f", track.harm * 100.0f);
            }

            // The factors, each of which can zero the whole thing.
            if (ImGui::BeginTable("##factors", 6, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV))
            {
                const char* names[] = {"view", "lines", "near", "size", "moving", "light"};
                const float values[] = {sight.field, static_cast<float>(sight.clear) / 3.0f, sight.nearness, sight.size,
                                        sight.motion / 1.3f, sight.light};
                for (int i = 0; i < 6; ++i)
                {
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", names[i]);
                }
                for (int i = 0; i < 6; ++i)
                {
                    ImGui::TableNextColumn();
                    // Nothing past the view is measured for somebody outside it: a dash, not a nought
                    // that would read as the reason.
                    if (i > 0 && sight.field <= 0.0f)
                    {
                        ImGui::TextDisabled("-");
                        continue;
                    }
                    const float v = values[i];
                    ImGui::TextColored(v <= 0.001f ? kDanger : v < 0.35f ? kUnsure : kChosen,
                                       i == 1 ? "%.0f/3" : "%.2f", i == 1 ? static_cast<float>(sight.clear) : v);
                }
                ImGui::EndTable();
            }
            const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
            Meter("made out", track.exposure, seen ? kChosen : kUnsure, half);
            ImGui::SameLine();
            Meter("sure where", track.confidence, kQuiet, half);
            ImGui::TextDisabled("seen %s, heard %s. %s, %s, stalked %.0f of %.0f s", Ago(m_creatureClock - track.lastSeen).c_str(),
                                Ago(m_creatureClock - track.lastHeard).c_str(),
                                track.watching ? "WATCHING IT" : "not looking at it",
                                track.isolation > 10.0f ? "alone" : "with company", track.stalked,
                                brain.Traits().StalkPatienceSeconds());
            ImGui::PopID();
        }

        ImGui::SeparatorText("Heard");
        if (brain.RecentNoises().empty())
        {
            ImGui::TextDisabled("Nothing lately.");
        }
        for (auto it = brain.RecentNoises().rbegin(); it != brain.RecentNoises().rend(); ++it)
        {
            ImGui::Text("%-10s", NoiseKindName(it->noise.kind));
            ImGui::SameLine();
            Meter("", it->strength, kUnsure, 120.0f);
            ImGui::SameLine();
            ImGui::TextDisabled("%s%s", Ago(m_creatureClock - it->time).c_str(),
                                it->noise.player >= 0 ? (", player " + std::to_string(it->noise.player)).c_str() : "");
        }
        if (!brain.Interest().resolved)
        {
            ImGui::TextColored(kUnsure, "Wants to look into %s (%.0f%%)", brain.Interest().what.c_str(),
                               brain.Interest().strength * 100.0f);
        }
        ImGui::EndTabItem();
    }

    // --- Memory: lockers, searching, where people go ------------------------------------------------
    if (ImGui::BeginTabItem("Memory", nullptr, TabFlags("memory")))
    {
        if (brain.Current() == Behavior::Search)
        {
            ImGui::Text("Searching: stop %zu of %zu", brain.SearchStep() + 1, brain.SearchPlan().size());
        }
        ImGui::Text("Remembers %zu places where people have been.", brain.Heat().size());
        // What it has learnt, and what the brood has.
        ImGui::SeparatorText("Learnt");
        ImGui::TextDisabled("%s. Heard %zu people talking%s.", brain.Wary() ? "Careful of people: it has been shot too often"
                                                                             : "Not yet taught to be careful",
                            brain.VoicesHeard().size(), brain.LureVoice() >= 0 ? ", and is using one of them" : "");
        for (int t = 0; t < TacticLearner::Count; ++t)
        {
            const auto tactic = static_cast<TacticLearner::Tactic>(t);
            ImGui::TextDisabled("  %-14s %+.2f  x%.2f  (%d tries)", TacticLearner::Name(tactic), m_learned.Value(tactic),
                                m_learned.Weight(tactic), m_learned.Tries(tactic));
        }
        if (!brain.Places().empty())
        {
            ImGui::SeparatorText("Lockers");
            ImGui::TextDisabled("Found %d people hiding. A shut door means somebody: %.0f%%", brain.FoundHiding(),
                                brain.ShutMeansSomebody() * 100.0f);
            for (size_t i = 0; i < brain.Places().size(); ++i)
            {
                const CreatureBrain::PlaceMemory& place = brain.Places()[i];
                char label[96];
                std::snprintf(label, sizeof(label), "#%zu%s%s  %.0f%%", i, place.seenShut ? "  shut" : "",
                              place.suspect >= 0 ? "  (somebody in mind)" : "", place.suspicion * 100.0f);
                Meter(label, place.suspicion, place.suspicion > 0.5f ? kDanger : kUnsure);
            }
        }
        ImGui::EndTabItem();
    }

    // --- Body: what it is, and what that lets it do -------------------------------------------------
    if (ImGui::BeginTabItem("Body", nullptr, TabFlags("body")))
    {
        const CreatureCapabilities& caps = creature.Capabilities();
        const CreatureTraits& traits = brain.Traits();
        ImGui::Text("Seed %u: %s %s, %d eyes", traits.seed, SizeClassName(caps.size), BodyPlanName(creature.Anatomy().plan),
                    creature.Anatomy().eyes);
        if (ImGui::BeginTable("##caps", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame))
        {
            const auto row = [](const char* name, const char* format, float value)
            {
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", name);
                ImGui::TableNextColumn();
                ImGui::Text(format, value);
            };
            row("run", "%.1f m/s", caps.runSpeed);
            row("walk", "%.1f m/s", caps.walkSpeed);
            row("mass", "%.0f kg", caps.mass);
            row("armour", "%.0f%%", caps.armour * 100.0f);
            row("strike", "%.0f dmg", caps.strikeDamage);
            row("reach", "%.1f m", caps.strikeReach);
            row("sight", "x%.2f", caps.sight);
            row("hearing", "x%.2f", caps.hearing);
            row("jump", "x%.2f", caps.jump);
            row("climbs to", "%.1f m", caps.verticalReach);
            ImGui::TableNextColumn();
            ImGui::TextDisabled("vents");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(caps.fitsVents ? "fits" : "no");
            ImGui::EndTable();
        }
        ImGui::SeparatorText("Temperament");
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        Meter("aggression", traits.aggression, kDanger, half);
        ImGui::SameLine();
        Meter("fear", traits.fear, ImVec4(0.62f, 0.70f, 0.98f, 1.0f), half);
        Meter("curiosity", traits.curiosity, kUnsure, half);
        ImGui::SameLine();
        Meter("patience", traits.patience, kQuiet, half);
        Meter("stealth", traits.stealth, kQuiet, half);
        ImGui::SameLine();
        Meter("carrying off", traits.carrying, ImVec4(0.78f, 0.62f, 0.90f, 1.0f), half);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", traits.Describe().c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTabItem();
    }

    // --- Timeline: every change of mind, with the reason --------------------------------------------
    if (ImGui::BeginTabItem("Timeline", nullptr, TabFlags("timeline")))
    {
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##filter", "filter, e.g. Hunt or sees", m_brainFilter, sizeof(m_brainFilter));
        const std::string filter = m_brainFilter;
        if (ImGui::BeginTable("##timeline", 2,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                              ImVec2(0.0f, ImGui::GetContentRegionAvail().y)))
        {
            ImGui::TableSetupColumn("when", ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
            const auto& timeline = brain.Timeline();
            for (auto it = timeline.rbegin(); it != timeline.rend(); ++it)
            {
                if (!filter.empty() && it->what.find(filter) == std::string::npos)
                {
                    continue;
                }
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", Ago(m_creatureClock - it->time).c_str());
                ImGui::TableNextColumn();
                // A change of behaviour is the line that matters; everything else is what led to it.
                const bool change = it->what.find(" -> ") != std::string::npos;
                ImGui::PushTextWrapPos(0.0f);
                if (change)
                {
                    ImGui::TextColored(kChosen, "%s", it->what.c_str());
                }
                else
                {
                    ImGui::TextUnformatted(it->what.c_str());
                }
                ImGui::PopTextWrapPos();
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    ImGui::EndTabBar();
    ImGui::End();
#endif
}

void PredationGame::RegisterCreatureCommands()
{
#if PRED_DEV_TOOLS
    Console& console = m_app->GetConsole();
    console.RegisterCommand(
        "spawn_creature",
        "Make a creature (or several of a kind): spawn_creature [seed] [ahead [metres [turn degrees]]] "
        "[tiny|small|usual|big] [giant|leviathan] [four|six|two|crawler] [predator|territorial|timid|curious] [a colour family: ember, blood, ochre, abyss, bone, moss, toxic, violet, "
        "ice, sand, iridescent, flesh, amber, jungle, slate, obsidian] [pack <how many>] [asleep|hungry|tired]",
        [this](const std::vector<std::string>& args)
        {
            if (ForwardToHost(args))
            {
                return;
            }
            // What is asked for, in any order: a seed (a number), where (ahead, how far, turned how far), and the kind -- its size,
            // its body, its colours -- how many of it together, and how they are to start.
            uint32_t seed = 0;
            bool seeded = false;
            bool ahead = false;
            float howFar = 7.0f;
            float turnDegrees = 0.0f;
            int numbersAfterAhead = 0;
            CreatureSize size = CreatureSize::Any;
            BodyPlan plan = BodyPlan::Count;
            ColourFamily family = ColourFamily::Count;
            bool kind = false;
            int pack = 1;
            Temperament temperament = Temperament::Count;
            int giant = 0; // 1 a strider on land, 2 a leviathan in the sea
            std::string mood;
            const auto number = [](const std::string& word) { return !word.empty() && std::all_of(word.begin(), word.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == '.' || c == '-'; }); };
            for (size_t i = 1; i < args.size(); ++i)
            {
                const std::string& word = args[i];
                if (word == "ahead")
                {
                    ahead = true;
                }
                else if (number(word) && ahead && numbersAfterAhead < 2)
                {
                    (numbersAfterAhead++ == 0 ? howFar : turnDegrees) = std::strtof(word.c_str(), nullptr);
                }
                else if (number(word) && !seeded)
                {
                    seed = static_cast<uint32_t>(std::strtoul(word.c_str(), nullptr, 10));
                    seeded = true;
                }
                else if (word == "pack" && i + 1 < args.size())
                {
                    pack = std::clamp(std::atoi(args[++i].c_str()), 1, static_cast<int>(kMaxCreatures));
                }
                else if (word == "predator" || word == "territorial" || word == "timid" || word == "curious")
                {
                    temperament = word == "predator" ? Temperament::Predator : word == "territorial" ? Temperament::Territorial
                                  : word == "timid"  ? Temperament::Timid    : Temperament::Curious;
                }
                else if (word == "asleep" || word == "hungry" || word == "tired")
                {
                    mood = word;
                }
                else if (word == "giant" || word == "leviathan")
                {
                    giant = word == "giant" ? 1 : 2;
                }
                else if (word == "tiny" || word == "small" || word == "usual" || word == "big")
                {
                    size = word == "tiny" ? CreatureSize::Tiny : word == "small" ? CreatureSize::Small : word == "usual" ? CreatureSize::Usual : CreatureSize::Big;
                    kind = true;
                }
                else if (word == "four" || word == "six" || word == "two" || word == "crawler")
                {
                    plan = word == "four" ? BodyPlan::Quadruped : word == "six" ? BodyPlan::Hexapod : word == "two" ? BodyPlan::Biped : BodyPlan::Crawler;
                    kind = true;
                }
                else
                {
                    bool named = false;
                    for (uint8_t k = 0; k < static_cast<uint8_t>(ColourFamily::Count) && !named; ++k)
                    {
                        const std::string name = ColourFamilyName(static_cast<ColourFamily>(k));
                        if (name == word || name.rfind(word + " ", 0) == 0)
                        {
                            family = static_cast<ColourFamily>(k);
                            named = kind = true;
                        }
                    }
                    if (!named)
                    {
                        m_app->GetConsole().PrintError("Not a word spawn_creature knows: " + word);
                        return;
                    }
                }
            }
            // A giant: one at a site, far enough off to be seen whole (a strider sixty metres off, a leviathan in the sea near by).
            if (giant != 0)
            {
                const glm::vec3 forward = CommandForward();
                const glm::vec3 flat = glm::normalize(glm::vec3(forward.x, 0.0f, forward.z) + glm::vec3(0.0f, 0.0f, 1e-4f));
                const float off = ahead ? std::clamp(howFar, 10.0f, 400.0f) : (giant == 1 ? 90.0f : 45.0f);
                glm::vec3 at = CommandPosition() + flat * off;
                if (giant == 1)
                {
                    at.y = m_facility.Built() ? m_facility.Terrain().GroundHeight(at.x, at.z) : at.y;
                }
                else if (m_facility.Built())
                {
                    // (In the sea at half its depth there, as one placed with the site is -- not at the height of whoever asked, up on the
                    // pad: it was made in the air and its body ran along under the surface from there.)
                    const float floor = m_facility.Terrain().GroundHeight(at.x, at.z);
                    float surface = 0.0f;
                    const float depth = m_facility.WaterAt(glm::vec3(at.x, floor + 0.5f, at.z), surface);
                    if (depth > 0.0f)
                    {
                        at.y = floor + 0.5f + depth * 0.5f;
                    }
                }
                const uint32_t one = seeded ? seed : CreatureSeed::Chosen(static_cast<uint32_t>(std::rand()) * 7919u + static_cast<uint32_t>(std::rand()), family,
                                                                          CreatureSize::Big, BodyPlan::Count);
                const glm::vec3 toYou = CommandPosition() - at;
                if (!SpawnGiant(giant == 1 ? GiantKind::Walker : GiantKind::Swimmer, one, at, std::atan2(-toYou.x, -toYou.z)))
                {
                    m_app->GetConsole().PrintError("A giant is only made at a site.");
                    return;
                }
                m_app->GetConsole().Print("Giant " + std::to_string(one) + ": " + m_giant->Describe());
                return;
            }
            howFar = std::clamp(howFar, 1.5f, 40.0f);
            const glm::vec3 forward = CommandForward();
            const glm::vec3 flat = glm::normalize(glm::vec3(forward.x, 0.0f, forward.z) + glm::vec3(0.0f, 0.0f, 1e-4f));
            const glm::vec3 from = CommandPosition();
            const glm::vec3 middle = from + flat * howFar;
            // A pack is one kind: the same size, body and colours -- each its own animal of it.
            uint32_t random = static_cast<uint32_t>(std::rand()) * 7919u + static_cast<uint32_t>(std::rand());
            if (pack > 1 && family == ColourFamily::Count)
            {
                family = static_cast<ColourFamily>(random % static_cast<uint32_t>(ColourFamily::Count));
            }
            int made = 0;
            for (int k = 0; k < pack; ++k)
            {
                const uint32_t one = seeded ? seed
                                     : (kind || pack > 1) ? CreatureSeed::Chosen((random & ~0x7u) | (static_cast<uint32_t>(k) & 0x7u), family, size, plan)
                                                          : static_cast<uint32_t>(std::rand());
                // Close together, round where they were asked for: a pack stands as one.
                glm::vec3 at = middle;
                if (k > 0)
                {
                    const float angle = static_cast<float>(k) * 2.4f;
                    glm::vec3 near;
                    if (m_nav.NearestPoint(middle + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * (1.4f * std::sqrt(static_cast<float>(k)) + 0.6f), 3.0f, near))
                    {
                        at = near;
                    }
                }
                if (!SpawnCreature(one, from, ahead || pack > 1 ? &at : nullptr, temperament))
                {
                    // The ground still being mapped (a site just made, its navigation building in the background): asked again as
                    // soon as it is, rather than refused.
                    if ((m_navRebuilding || m_navRebuildAgain || !m_nav.Valid()) && made == 0 && m_creatures.size() < kMaxCreatures && m_spawnsWaiting.size() < 8)
                    {
                        std::string line;
                        for (const std::string& word : args)
                        {
                            line += (line.empty() ? "" : " ") + word;
                        }
                        m_spawnsWaiting.push_back(line);
                        m_app->GetConsole().Print("The ground here is still being mapped: it will come as soon as it is.");
                        break;
                    }
                    // (Which it was: one message for three reasons left nobody the wiser.)
                    m_app->GetConsole().PrintError(!m_nav.Valid() ? "Could not place one: nothing here to walk on (no creatures aboard the ship, or the place is still being made)."
                                                   : m_creatures.size() >= kMaxCreatures ? "Could not place one: there are already " + std::to_string(kMaxCreatures) + " (creature_clear)."
                                                                                         : std::string("Could not place one: no walkable ground within twenty metres of there."));
                    break;
                }
                ++made;
                Creature& creature = *m_creatures.back();
                // (The rest of a pack of the first one's temperament: one kind of animal, all of a mind.)
                temperament = creature.Brain().Traits().temperament;
                if (ahead)
                {
                    // Facing you: one put in front of you to be looked at is there to look back (or turned, to see it from the side).
                    const glm::vec3 toYou = from - creature.Position();
                    creature.SetShownState(creature.Position(), std::atan2(toYou.x, -toYou.z) + glm::radians(turnDegrees), 0.0f, 0.0f, true);
                }
                if (mood == "hungry")
                {
                    creature.Brain().SetNeeds(1.0f, 0.1f);
                }
                else if (mood == "tired")
                {
                    creature.Brain().SetNeeds(0.3f, 0.95f);
                }
                else if (mood == "asleep")
                {
                    creature.Brain().SetNeeds(0.4f, 0.9f);
                    creature.Brain().FallAsleep(m_creatureClock, 600.0f);
                }
                m_app->GetConsole().Print("Creature " + std::to_string(one) + ": " + creature.Brain().Traits().Describe() + "; " +
                                          creature.Anatomy().Describe());
            }
            // The (first) one just made is the one somebody wants to watch.
            if (made > 0)
            {
                m_inspectedCreature = static_cast<int>(m_creatures.size()) - made;
            }
        },
        "spawn_creature [seed] [ahead [metres [turn]]] [tiny|small|usual|big] [giant|leviathan] [four|six|two|crawler] [predator|territorial|timid|curious] [colour] [pack N] [lair] [asleep|hungry|tired]");
    console.RegisterCommand(
        "hide", "Get into a locker, or out of the one you are in, as pressing interact at it does: hide [index]",
        [this](const std::vector<std::string>& args)
        {
            const int index = m_hidingSpot >= 0 ? m_hidingSpot
                                                : (args.size() >= 2 ? std::atoi(args[1].c_str()) : 0);
            if (m_world.GetHidingSpot(index) == nullptr)
            {
                m_app->GetConsole().PrintError("No locker " + std::to_string(index));
                return;
            }
            // The real interaction, so everything that follows from using a locker follows: the door,
            // the sound, the noise the creature hears, and everybody else being told. A client asks the
            // host, exactly as pressing the key does.
            if (m_sessionMode == SessionMode::Client)
            {
                m_client.SendInteract(static_cast<uint8_t>(InteractionKind::HidingSpot), static_cast<uint8_t>(index));
                return;
            }
            if (!PerformInteraction(InteractionKind::HidingSpot, index, LocalPlayerId()))
            {
                m_app->GetConsole().PrintError("Somebody else is in that one.");
            }
        },
        "hide [index]");
    console.RegisterCommand(
        "creature_mind", "Print the inspected creature's timeline and what it is weighing, to the console and the log",
        [this](const std::vector<std::string>&)
        {
            if (m_creatures.empty())
            {
                return;
            }
            const int which = std::clamp(m_inspectedCreature, 0, static_cast<int>(m_creatures.size()) - 1);
            const CreatureBrain& brain = m_creatures[static_cast<size_t>(which)]->Brain();
            const auto say = [this](const std::string& line)
            {
                m_app->GetConsole().Print(line);
                PRED_LOG_INFO(AI, "{}", line);
            };
            say(std::string("mind: ") + BehaviorName(brain.Current()) + " -- " + brain.CurrentGoal());
            for (const CreatureBrain::TimelineEntry& entry : brain.Timeline())
            {
                char line[256];
                std::snprintf(line, sizeof(line), "  %7.2f  %s", entry.time, entry.what.c_str());
                say(line);
            }
            for (const CreatureBrain::Option& option : brain.Options())
            {
                char line[160];
                std::snprintf(line, sizeof(line), "  option %-28s %.2f", option.label.c_str(), option.score);
                say(line);
            }
        });
    console.RegisterCommand(
        "view_head",
        "Put the free camera on the creature being watched, looking at its head: view_head [degrees round from its "
        "face, 90 its right side] [metres]",
        [this](const std::vector<std::string>& args)
        {
            if (m_creatures.empty())
            {
                m_app->GetConsole().PrintError("No creature to look at.");
                return;
            }
            const size_t which = static_cast<size_t>(std::clamp(m_inspectedCreature, 0, static_cast<int>(m_creatures.size()) - 1));
            const Creature& creature = *m_creatures[which];
            const float round = args.size() >= 2 ? glm::radians(std::strtof(args[1].c_str(), nullptr)) : 0.0f;
            const float distance = args.size() >= 3 ? std::clamp(std::strtof(args[2].c_str(), nullptr), 0.2f, 20.0f) : 0.9f;
            const glm::vec3 head = creature.Eye();
            const float yaw = creature.Yaw() + round;
            const glm::vec3 from = head + glm::vec3(std::sin(yaw), 0.0f, -std::cos(yaw)) * distance + glm::vec3(0.0f, 0.06f, 0.0f);
            const glm::vec3 look = head - from;
            m_camera.position = from;
            m_cameraMode = CameraMode::Fly;
            // (The free camera's own place too, as giant_view does: without it the camera stayed where it was.)
            m_editor.Camera().position = from;
            m_lookYaw = std::atan2(look.x, -look.z);
            m_lookPitch = std::atan2(look.y, std::max(glm::length(glm::vec2(look.x, look.z)), 1e-4f));
        },
        "view_head [degrees] [metres]");
    console.RegisterCommand("creature_pose", "Where each creature is, how it is lying, and where it is drawn",
                            [this](const std::vector<std::string>&)
                            {
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    const std::string line = "creature " + std::to_string(creature->NetId()) +
                                                             ": " + creature->DescribePose();
                                    m_app->GetConsole().Print(line);
                                    PRED_LOG_INFO(AI, "{}", line);
                                }
                            });
    console.RegisterCommand("grab_me", "The nearest creature takes hold of you, to see what being held is like",
                            [this](const std::vector<std::string>& args)
                            {
                                if (ForwardToHost(args))
                                {
                                    return;
                                }
                                Creature* nearest = nullptr;
                                float best = 1.0e9f;
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    const float away = glm::distance(creature->Position(), CommandPosition());
                                    if (creature->Alive() && away < best)
                                    {
                                        best = away;
                                        nearest = creature.get();
                                    }
                                }
                                if (nearest == nullptr)
                                {
                                    m_app->GetConsole().PrintError("No creature to do it.");
                                    return;
                                }
                                m_grips[CommandPlayer()] = Grip{nearest->NetId(), 0.0f, false};
                                nearest->Brain().OnGrabbed(CommandPlayer(), m_creatureClock);
                            });
    console.RegisterCommand("creature_clear", "Remove every creature",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!ForwardToHost(args))
                                {
                                    ClearCreatures();
                                }
                            });
    console.RegisterCommand("creature_climb",
                            "Send every creature that climbs up onto the ceiling, or down, or back to its own mind: "
                            "creature_climb [up|down|auto]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (ForwardToHost(args))
                                {
                                    return;
                                }
                                const std::string how = args.size() >= 2 ? args[1] : "up";
                                const int climb = how == "down" ? 0 : (how == "auto" ? -1 : 1);
                                int climbers = 0;
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    creature->SetClimbOverride(climb);
                                    climbers += creature->Capabilities().climbs ? 1 : 0;
                                }
                                m_app->GetConsole().Print(std::to_string(climbers) + " of " + std::to_string(m_creatures.size()) +
                                                          " creature(s) can climb");
                            });
    console.RegisterCommand(
        "ai_brain", "Show or hide the creature brain inspector, or open it at a tab: ai_brain [thinking|senses|memory|body|timeline]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 2)
            {
                m_showBrain = true;
                m_brainTab = args[1];
                return;
            }
            m_showBrain = !m_showBrain;
        });
    console.RegisterCommand(
        "giant_mind", "Print what the giant at this site is, where it is and what it has in mind",
        [this](const std::vector<std::string>&)
        {
            if (!m_giant)
            {
                m_app->GetConsole().Print("No giant here.");
                return;
            }
            const glm::vec3 at = m_giant->Position();
            const std::string line = m_giant->Describe() + "; at " + std::to_string(static_cast<int>(at.x)) + " " + std::to_string(static_cast<int>(at.y)) + " " +
                                     std::to_string(static_cast<int>(at.z)) + ", " + std::to_string(static_cast<int>(glm::distance(at, m_player.State().position))) +
                                     " m from you; " + Giant::ModeName(m_giant->CurrentMode()) + " -- " + m_giant->Goal() +
                                     (m_giant->Target() >= 0 ? "; after player " + std::to_string(m_giant->Target()) : std::string()) +
                                     "; head at " + std::to_string(static_cast<int>(m_giant->Head().x)) + " " + std::to_string(static_cast<int>(m_giant->Head().y)) + " " +
                                     std::to_string(static_cast<int>(m_giant->Head().z));
            m_app->GetConsole().Print(line);
            PRED_LOG_INFO(AI, "giant: {}", line);
            // (And how many of a strider's feet stand up on something -- a roof -- rather than on the ground.)
            if (m_facility.Built())
            {
                int up = 0;
                for (const glm::vec3& foot : m_giant->Feet())
                {
                    up += foot.y > m_facility.Terrain().GroundHeight(foot.x, foot.z) + 1.0f ? 1 : 0;
                }
                m_app->GetConsole().Print("feet on roofs: " + std::to_string(up));
            }
        },
        "giant_mind");
    // Testing what they do (you, 2026-11-16: something to make testing easier -- Docs/CREATURE_TESTING.md lists it all).
    console.RegisterCommand(
        "creature_do",
        "Make the creature nearest you (or number n) do something now, at you: creature_do <hunt|attack|stalk|ambush|flank|lure|retreat|search|"
        "observe|avoid|warn|playdead|investigate|feed|roam|sleep> [n] [seconds]",
        [this](const std::vector<std::string>& args)
        {
            if (m_creatures.empty() || args.size() < 2)
            {
                m_app->GetConsole().PrintError("Usage: creature_do <behaviour> [n] [seconds] (and a creature about: spawn_creature)");
                return;
            }
            int which = -1;
            float nearest = 1.0e9f;
            for (size_t i = 0; i < m_creatures.size(); ++i)
            {
                const float away = glm::distance(m_creatures[i]->Position(), m_player.State().position);
                if (m_creatures[i]->Alive() && away < nearest)
                {
                    nearest = away;
                    which = static_cast<int>(i);
                }
            }
            if (args.size() >= 3)
            {
                which = std::clamp(std::atoi(args[2].c_str()), 0, static_cast<int>(m_creatures.size()) - 1);
            }
            if (which < 0)
            {
                return;
            }
            const float seconds = args.size() >= 4 ? std::strtof(args[3].c_str(), nullptr) : 25.0f;
            CreatureBrain& brain = m_creatures[static_cast<size_t>(which)]->Brain();
            std::string word = args[1];
            std::transform(word.begin(), word.end(), word.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (word == "sleep")
            {
                brain.FallAsleep(m_creatureClock, seconds);
                m_app->GetConsole().Print("Creature " + std::to_string(which) + " lies down to sleep.");
                return;
            }
            for (int b = 0; b <= static_cast<int>(Behavior::Feed); ++b)
            {
                std::string name = BehaviorName(static_cast<Behavior>(b));
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (name == word)
                {
                    brain.Force(static_cast<Behavior>(b), LocalPlayerId(), m_creatureClock, seconds);
                    m_inspectedCreature = which;
                    m_app->GetConsole().Print("Creature " + std::to_string(which) + " made to " + word + " for " + std::to_string(static_cast<int>(seconds)) +
                                              " s (creature_mind shows what it is doing).");
                    return;
                }
            }
            m_app->GetConsole().PrintError("No such behaviour: " + word);
        },
        "creature_do <behaviour> [n] [seconds]");
    console.RegisterCommand(
        "giant_do", "Make the giant here do something now, at you: giant_do <roam|notice|approach|hunt|strike|linger>",
        [this](const std::vector<std::string>& args)
        {
            if (!m_giant || args.size() < 2)
            {
                m_app->GetConsole().PrintError("Usage: giant_do <roam|notice|approach|hunt|strike|linger> (and a giant: spawn_creature giant|leviathan)");
                return;
            }
            for (int m = 0; m < static_cast<int>(Giant::Mode::Dead); ++m)
            {
                if (args[1] == Giant::ModeName(static_cast<Giant::Mode>(m)))
                {
                    m_giant->Force(static_cast<Giant::Mode>(m), LocalPlayerId(), m_player.State().position, m_creatureClock);
                    m_app->GetConsole().Print(std::string("The giant made to ") + args[1] + " (giant_mind shows what it is doing).");
                    return;
                }
            }
            m_app->GetConsole().PrintError("No such mode: " + args[1]);
        },
        "giant_do <roam|notice|approach|hunt|strike|linger>");
    console.SetCompleter("creature_do", [](size_t argument)
                         {
                             return argument == 1 ? std::vector<std::string>{"hunt", "attack", "stalk", "ambush", "flank", "lure", "retreat", "search", "observe", "avoid",
                                                                             "warn", "playdead", "investigate", "feed", "roam", "sleep"}
                                                  : std::vector<std::string>{};
                         });
    console.SetCompleter("giant_do", [](size_t argument)
                         { return argument == 1 ? std::vector<std::string>{"roam", "notice", "approach", "hunt", "strike", "linger"} : std::vector<std::string>{}; });
    console.RegisterCommand("giant_gape", "Hold a leviathan's jaw open, to look at its mouth: giant_gape <0 to 1> | giant_gape off",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_giant || args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("Usage: giant_gape <0 to 1> | off (and a leviathan: spawn_creature leviathan)");
                                    return;
                                }
                                m_giant->HoldGape(args[1] == "off" ? -1.0f : std::clamp(std::strtof(args[1].c_str(), nullptr), 0.0f, 1.0f));
                            });
    console.SetCompleter("giant_gape", [](size_t argument) { return argument == 1 ? std::vector<std::string>{"0", "0.5", "1", "off"} : std::vector<std::string>{}; });
    console.RegisterCommand(
        "giant_view", "Put the fly camera by the giant's head, looking at it: giant_view [side|front|quarter|above|below] [metres]",
        [this](const std::vector<std::string>& args)
        {
            if (!m_giant)
            {
                m_app->GetConsole().Print("No giant here.");
                return;
            }
            const std::string where = args.size() >= 2 ? args[1] : "side";
            const float metres = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : m_giant->Size() * 0.12f;
            const glm::vec3 head = m_giant->Head();
            glm::vec3 ahead = m_giant->HeadForward();
            // (Level, whichever way its head points: diving, its head straight down, there was no side to look from.)
            ahead = glm::length(glm::vec2(ahead.x, ahead.z)) > 0.2f ? glm::normalize(glm::vec3(ahead.x, 0.0f, ahead.z)) : glm::vec3(-std::sin(m_giant->Yaw()), 0.0f, -std::cos(m_giant->Yaw()));
            const glm::vec3 side{-ahead.z, 0.0f, ahead.x};
            // (Three quarters on, from in front and to one side of where its head truly points, tilted or not.)
            const glm::vec3 pointing3 = m_giant->HeadForward();
            const glm::vec3 side3 = glm::normalize(glm::cross(pointing3, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-4f));
            const glm::vec3 offset = where == "quarter" ? side3 + pointing3 * 0.9f + glm::vec3(0.0f, 0.25f, 0.0f) : where == "front" ? ahead + glm::vec3(0.0f, 0.15f, 0.0f) : where == "above" ? glm::vec3(0.0f, 1.0f, 0.0f) + ahead * 0.3f
                                   : where == "below" ? glm::vec3(0.0f, -1.0f, 0.0f) + ahead * 0.3f : side + ahead * 0.35f + glm::vec3(0.0f, 0.1f, 0.0f);
            m_camera.position = head + glm::normalize(offset) * metres;
            m_cameraMode = CameraMode::Fly;
            m_editor.Camera().position = m_camera.position;
            const glm::vec3 look = glm::normalize(head - m_camera.position);
            m_lookYaw = std::atan2(look.x, -look.z);
            m_lookPitch = std::asin(std::clamp(look.y, -1.0f, 1.0f));
            const glm::vec3 pointing = m_giant->HeadForward();
            char line[200];
            std::snprintf(line, sizeof(line), "head %.1f %.1f %.1f pointing %.2f %.2f %.2f; camera %.1f %.1f %.1f", head.x, head.y, head.z, pointing.x, pointing.y, pointing.z,
                          m_camera.position.x, m_camera.position.y, m_camera.position.z);
            m_app->GetConsole().Print(line);
        },
        "giant_view [side|front|quarter|above|below] [metres]");
    console.RegisterCommand("giant_hurt", "As the host, hurt the giant at this site, as if you shot it: giant_hurt [amount] (all of its health: kill it)",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_giant || !IsAuthority())
                                {
                                    m_app->GetConsole().PrintError("No giant here (or not the host).");
                                    return;
                                }
                                const float amount = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : m_giant->MaxHealth();
                                m_giant->TakeDamage(amount, LocalPlayerId(), m_creatureClock);
                                m_app->GetConsole().Print(m_giant->Describe());
                            });
    console.RegisterCommand(
        "creature_hurt", "Hurt the first creature as though you had shot it: creature_hurt [amount]",
        [this](const std::vector<std::string>& args)
        {
            if (m_creatures.empty())
            {
                return;
            }
            const float amount = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 30.0f;
            m_creatures.front()->TakeDamage(amount, LocalPlayerId(),
                                            m_player.View().eyePosition, m_creatureClock);
        },
        "creature_hurt [amount]");
#endif
}



void PredationGame::RequestNavRebuild()
{
    if (m_navRebuilding)
    {
        // One at a time, and another straight after: this one looked at the level before it changed.
        m_navRebuildAgain = true;
        return;
    }
    // The level's shape as it is now, taken here rather than on the worker: the physics world is the
    // main thread's.
    std::vector<glm::vec3> triangles = NavTriangles();
    std::vector<NavMesh::Link> links = NavLinks();
    m_navSpare = std::make_unique<NavMesh>();
    m_navRebuilding = true;
    NavMesh* spare = m_navSpare.get();
    m_navRebuild = std::async(std::launch::async,
                              [spare, triangles = std::move(triangles), links = std::move(links)]()
                              {
                                  std::string error;
                                  if (!spare->Build(triangles, NavSettings{}, &error, links))
                                  {
                                      PRED_LOG_ERROR(AI, "Could not rebuild navigation: {}", error);
                                  }
                              });
}

void PredationGame::FinishNavRebuild()
{
    if (!m_navRebuilding || !m_navRebuild.valid() ||
        m_navRebuild.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return;
    }
    m_navRebuild.get();
    m_navRebuilding = false;
    if (m_navSpare && m_navSpare->Valid())
    {
        // Put in place between ticks. Everything holds a pointer to m_nav itself, which does not move.
        m_nav.Swap(*m_navSpare);
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            creature->SetNav(&m_nav);
        }
        PRED_LOG_INFO(AI, "Navigation rebuilt");
    }
    m_navSpare.reset();
    if (m_navRebuildAgain)
    {
        m_navRebuildAgain = false;
        RequestNavRebuild();
        return;
    }
    // The ground mapped: whatever was asked for meanwhile.
    for (const std::string& line : std::exchange(m_spawnsWaiting, {}))
    {
        m_app->GetConsole().Execute(line);
    }
}

// --- Held, dragged and wrapped up --------------------------------------------------------------------

Creature* PredationGame::CreatureById(uint8_t id)
{
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->NetId() == id)
        {
            return creature.get();
        }
    }
    return nullptr;
}

glm::vec3 PredationGame::GripPoint(const Creature& creature, float& yaw) const
{
    // Dragged along the floor in front of it, by the jaws or the hands, facing it: the last thing a
    // person being taken sees is what is taking them.
    const CreatureAnatomy& a = creature.Anatomy();
    const float ahead = a.length * 0.5f + a.neckLength + a.headLength * 0.7f + 0.2f;
    glm::vec3 feet = creature.Position() + creature.Forward() * ahead;
    glm::vec3 onMesh;
    if (m_nav.NearestPoint(feet, 1.0f, onMesh) && std::abs(onMesh.y - feet.y) < 0.6f)
    {
        feet.y = onMesh.y;
    }
    yaw = creature.Yaw() + glm::pi<float>();
    return feet;
}

void PredationGame::PinPlayer(uint8_t player, uint8_t by, const glm::vec3& feet, float yaw)
{
    const bool release = by == kNotHeld;
    if (player == LocalPlayerId())
    {
        if (release)
        {
            if (m_player.IsAttached() && m_hidingSpot < 0)
            {
                m_player.Detach(feet);
            }
        }
        else
        {
            m_player.Attach(feet, yaw);
        }
    }
    if (m_sessionMode == SessionMode::Host)
    {
        m_host.SetPlayerGrabbed(player, by, feet, yaw);
    }
}

bool PredationGame::HeldLocally() const
{
    if (m_sessionMode == SessionMode::Client)
    {
        return m_client.HeldByHost();
    }
    return m_grips.count(LocalPlayerId()) != 0 || m_giantHeld == static_cast<int>(LocalPlayerId());
}

void PredationGame::TryGrab(Creature& creature, int target, const std::vector<SensedPlayer>& players)
{
    for (const SensedPlayer& player : players)
    {
        if (player.id != target || !player.alive || player.hidden)
        {
            continue;
        }
        const uint8_t id = static_cast<uint8_t>(player.id);
        const float reach = Horizontal(creature.Position(), player.feet);
        const float rise = player.feet.y - creature.Position().y;
        // One at a time, and not somebody who has just got free: being taken again the instant you break
        // loose is not a fight, it is a cutscene.
        const bool taken = m_grips.count(id) != 0;
        const bool busy = std::any_of(m_grips.begin(), m_grips.end(),
                                      [&](const auto& entry) { return entry.second.creature == creature.NetId(); });
        const auto safe = m_grabImmunity.find(id);
        const bool justFree = safe != m_grabImmunity.end() && m_creatureClock < safe->second;
        if (taken || busy || justFree || reach > creature.Capabilities().strikeReach + kStrikeGrace ||
            std::abs(rise) > 1.0f || SolidBetween(m_app->GetPhysics(), creature, player))
        {
            PRED_LOG_INFO(AI, "Grab at {} (player {}) missed: {:.1f} m away", player.name, player.id, reach);
            return;
        }
        m_grips[id] = Grip{creature.NetId(), 0.0f, false, -10.0f, m_creatureClock + 1.6f};
        if (m_sessionMode == SessionMode::Host && id != LocalPlayerId())
        {
            m_host.TakeJumpPresses(id); // jumps from before it had them do not count
        }
        creature.Brain().OnGrabbed(player.id, m_creatureClock);
        PlaySound(m_sounds.hurt.Pick(), player.feet + glm::vec3(0.0f, 1.2f, 0.0f), 0.9f, 0.7f);
        ShareSound("Creature/grab", creature.Eye(), 0.6f); // (heard by everybody: decided only here -- FIX 762)
        PRED_LOG_INFO(AI, "Creature {} has hold of {} (player {})", creature.NetId(), player.name, player.id);
        LearnFrom(creature, 1.5f, "took somebody");
        if (id == LocalPlayerId())
        {
            m_app->GetConsole().Print("Something has you. Struggle -- jump, over and over -- or hope somebody shoots it off you.");
        }
        return;
    }
}

void PredationGame::ReleaseGrip(uint8_t player, const char* why)
{
    const auto found = m_grips.find(player);
    if (found == m_grips.end())
    {
        return;
    }
    Creature* creature = CreatureById(found->second.creature);
    glm::vec3 feet = m_player.State().position;
    float yaw = 0.0f;
    if (creature != nullptr)
    {
        feet = GripPoint(*creature, yaw);
        creature->Brain().OnReleased(m_creatureClock, why);
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.id == player)
        {
            feet = remote.position;
        }
    }
    if (player == LocalPlayerId())
    {
        feet = m_player.State().position;
    }
    m_grips.erase(found);
    // A few seconds where nothing can take them again: long enough to run, or to be pulled up.
    m_grabImmunity[player] = m_creatureClock + 7.0f;
    PinPlayer(player, kNotHeld, feet, yaw);
    PRED_LOG_INFO(AI, "Player {} let go: {}", player, why);
}

void PredationGame::UpdateGrips(float dt)
{
    (void)dt;
    std::vector<uint8_t> letGo;
    std::vector<const char*> reasons;
    for (auto& [player, grip] : m_grips)
    {
        Creature* creature = CreatureById(grip.creature);
        bool alive = true;
        if (player == LocalPlayerId())
        {
            alive = m_player.State().alive;
        }
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id == player)
            {
                alive = remote.alive;
            }
        }
        if (creature == nullptr || !creature->Alive() || creature->Down() || creature->Brain().Holding() != player || !alive)
        {
            letGo.push_back(player);
            reasons.push_back(!alive ? "they died" : "it let go");
            continue;
        }
        // Struggling: every fresh press of jump works a hand free a little. Enough of them, quickly, and
        // they are out of its grip -- which is worth knowing, and worth being told.
        int presses = 0;
        if (player == LocalPlayerId())
        {
            presses = m_lastInput.jump && !grip.jumpWasDown ? 1 : 0;
            grip.jumpWasDown = m_lastInput.jump;
        }
        else if (m_sessionMode == SessionMode::Host)
        {
            presses = m_host.TakeJumpPresses(player);
        }
        if (presses > 0)
        {
            grip.struggle += 0.09f * static_cast<float>(presses);
            // Heard, now and then: a struggle is a noise.
            if (m_soundClock - grip.struggleHeardAt > 0.45f)
            {
                grip.struggleHeardAt = m_soundClock;
                glm::vec3 at;
                if (PlayerPositionIfKnown(player, at))
                {
                    ShareSound("Player/struggle", at + glm::vec3(0.0f, 1.4f, 0.0f), 0.8f);
                }
            }
        }
        grip.struggle = std::max(grip.struggle - 0.05f * dt, 0.0f);
        if (m_sessionMode == SessionMode::Host && player != LocalPlayerId())
        {
            m_host.SetStruggle(player, std::min(grip.struggle, 1.0f));
        }
        if (grip.struggle >= 1.0f)
        {
            letGo.push_back(player);
            reasons.push_back("struggled free");
            continue;
        }
        float yaw = 0.0f;
        const glm::vec3 feet = GripPoint(*creature, yaw);
        PinPlayer(player, grip.creature, feet, yaw);
        // Held, it bites: now and then as it drags them off, and once it has them where it wanted them, again and again -- enough to
        // kill somebody nobody helps who does not fight free (you, 2026-11-17: make grabs matter).
        if (m_creatureClock >= grip.nextBiteAt && !cv_debugGod.Get())
        {
            const bool mauling = creature->Brain().Mauling();
            const float damage = creature->Capabilities().strikeDamage * creature->Toughness() * (mauling ? 0.7f : 0.3f);
            ApplyPlayerDamage(player, damage, kNoKiller, creature->Forward(), "creature");
            ShareSound("Creature/bite", creature->Eye(), 0.9f); // (heard by everybody: decided only here -- FIX 762)
            const float jitter = 0.8f + 0.4f * static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
            grip.nextBiteAt = m_creatureClock + (mauling ? 1.3f : 2.8f) * jitter;
            PRED_LOG_INFO(AI, "Creature {} bites {} it holds for {:.0f}{}", creature->NetId(), player, damage, mauling ? " (mauling)" : "");
        }
    }
    for (size_t i = 0; i < letGo.size(); ++i)
    {
        ReleaseGrip(letGo[i], reasons[i]);
    }
}

void PredationGame::OpenDoorForCreature(int door)
{
    const WorldObjects::Door* found = m_world.GetDoor(door);
    // (Nor an airlock's already cycling: asked again while it cycled, it was asked to shut.)
    if (found == nullptr || found->IsOpen() || found->locked || found->openIn >= 0.0f)
    {
        return;
    }
    // Through the same door as a player opening it, so the sound, the noise and the message to everybody
    // else all follow.
    PerformInteraction(InteractionKind::Door, door, kNoKiller);
}

void PredationGame::BashDoor(int door, const Creature& creature)
{
    WorldObjects::Door* found = m_world.GetDoor(door);
    if (found == nullptr)
    {
        return;
    }
    // (Never an airlock's: broken open, the airlock was broken -- both doors open to the sea, or the air -- with it.)
    if (m_facility.Built())
    {
        for (const SiteMap::Lockout& airlock : m_facility.Airlocks())
        {
            if (airlock.inner == static_cast<size_t>(door) || airlock.outer == static_cast<size_t>(door))
            {
                return;
            }
        }
    }
    // Heard by everybody, as it is heard through the building: that is the point of it.
    ShareSound("World/door_bash", found->hinge + glm::vec3(0.0f, 1.0f, 0.0f), 1.0f);
    MakeNoise(NoiseKind::Door, found->hinge, NoiseReach::kDoor * 1.8f, kNoKiller);
    // Heavier things break it sooner -- but a locked door holds a good while (you, 2026-11-15): eight blows to eighteen.
    const int needed = std::clamp(static_cast<int>(18.0f - creature.Capabilities().mass / 30.0f), 8, 18);
    if (++m_doorBlows[door] >= needed)
    {
        found->locked = false;
        m_doorBlows.erase(door);
        PRED_LOG_INFO(AI, "Creature {} broke door {} open", creature.NetId(), door);
        ShareSound("World/door_slam", found->hinge + glm::vec3(0.0f, 1.0f, 0.0f), 1.0f);
        PerformInteraction(InteractionKind::Door, door, kNoKiller);
    }
}

} // namespace pred
