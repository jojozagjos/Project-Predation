// The creature, as the game runs it

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Game/World/Wound.h"

#include "Engine/Render/Primitives.h"
#include "Engine/Render/Sdf.h"

#include "Engine/Core/Background.h"
#include "Engine/Core/CVar.h"
#include "Engine/Animation/IK.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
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
#include <fstream>
#include <iterator>

namespace pred
{
CVar<bool> cv_aiMimic{"ai.mimic", true, "Creatures that can may say back what they have heard players say"};

namespace
{
// None, for now
CVar<int> cv_aiCreatures{"ai.creatures", 1, "How many creatures arrive on their own in a new game (0: none, use spawn_creature)"};
CVar<float> cv_aiReturn{"ai.return_seconds", 0.0f,
                        "After a creature dies, roughly how long before another comes, somewhere nobody is (0: never)"};
// For trying each kind out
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
// A strike's reach as the game checks it when the blow lands
constexpr float kStrikeGrace = 0.3f;

// Whether a blow from this creature could reach this person at all
bool SolidBetween(const PhysicsWorld& physics, const Creature& creature, const SensedPlayer& player)
{
    // From its head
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

// How closely a point is walled in, 0 to 1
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
        // Parts of vehicles not in use are kept far under the ground
        std::vector<glm::vec3> above;
        above.reserve(all.size());
        for (size_t i = 0; i + 2 < all.size(); i += 3)
        {
            if (std::min({all[i].y, all[i + 1].y, all[i + 2].y}) > -200.0f)
            {
                above.insert(above.end(), {all[i], all[i + 1], all[i + 2]});
            }
        }
        return above;
    }
    const bool site = NavOfSite();
    const SitePlan& plan = m_facility.Plan();
    constexpr float kSlack = 60.0f;
    // Nothing walks on the bed of a frozen lake
    const bool frozen = site && m_facility.GetLook().liquid == SiteMap::Look::Liquid::Ice && (m_facility.Terrain().HasWater() || m_facility.Terrain().HasStreams());
    const auto underIce = [&](const glm::vec3& at)
    {
        float surface = 0.0f;
        return m_facility.WaterAt(at, surface) > 0.3f && at.y < surface - 0.3f;
    };
    std::vector<glm::vec3> kept;
    kept.reserve(all.size());
    for (size_t i = 0; i + 2 < all.size(); i += 3)
    {
        const glm::vec3 middle = (all[i] + all[i + 1] + all[i + 2]) / 3.0f;
        // On the site, wholly within it, a margin round it
        const auto near = [&](const glm::vec3& corner)
        {
            const glm::vec3 local = corner - plan.origin;
            return local.x > -kSlack && local.z > -kSlack && local.x < plan.size + kSlack && local.z < plan.size + kSlack;
        };
        // Nor, anywhere, a triangle hundreds of metres across
        const float longest = std::max({glm::distance(all[i], all[i + 1]), glm::distance(all[i + 1], all[i + 2]), glm::distance(all[i + 2], all[i])});
        if (longest < 300.0f && m_facility.Contains(middle) == site && (!site || (m_facility.InReach(middle) && near(all[i]) && near(all[i + 1]) && near(all[i + 2]))) &&
            !(frozen && underIce(middle)))
        {
            kept.insert(kept.end(), {all[i], all[i + 1], all[i + 2]});
        }
    }
    return kept;
}

std::vector<NavMesh::Link> PredationGame::NavLinks() const
{
    std::vector<NavMesh::Link> links;
    if (!NavOfSite())
    {
        return links;
    }
    // From the floor in front of each ladder to the floor it reaches
    for (const Ladder& ladder : m_facility.Ladders())
    {
        NavMesh::Link link;
        link.from = ladder.foot + ladder.out * 0.6f;
        link.to = ladder.foot + ladder.out * (ladder.topInFront ? ladder.topOut + 0.05f : -0.8f) + glm::vec3(0.0f, ladder.height, 0.0f);
        links.push_back(link);
    }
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
    AddWindowLinks(links);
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
    // Nobody is left held by something that is not there any more
    while (!m_grips.empty())
    {
        ReleaseGrip(m_grips.begin()->first, "gone");
    }
    m_calls.clear();
    m_callsHeard.clear();
    m_doorBlows.clear();
    m_creatures.clear();
    m_faunaPlaced = false;
    ClearGiant();
    m_scentTrails.clear();
    m_arrivalsPending = 0;
    m_noises.clear();
    m_lastVoiceNoise.clear();
    m_mimicry.clear();
    m_spoken.clear();
    m_nextMimicry = 0.0f;
    if (m_campaignOpen)
    {
        m_learned.FromJson(m_campaign.learned);
    }
    else
    {
        m_learned.Reset();
    }
}

// Saying back what it heard

void PredationGame::OverhearVoice(int player, const std::vector<uint8_t>& frame, const glm::vec3& mouth, float peak)
{
    if (!IsAuthority() || m_creatures.empty() || m_screen != Screen::Playing)
    {
        return;
    }
    m_voiceMemory.Heard(static_cast<uint8_t>(player), frame, static_cast<float>(m_time));
    const float reach = VoiceReach(peak);
    if (reach <= 0.0f)
    {
        return;
    }
    MakeNoise(NoiseKind::Voice, mouth, reach, player);
    Spoken& spoken = m_spoken[player];
    if (m_creatureClock - spoken.when < 0.3f && m_creatureClock >= spoken.when)
    {
        return;
    }
    spoken = {mouth, m_creatureClock};
    // Listened to from further off than it draws them
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        if (creature->Alive() && glm::distance(creature->Position(), mouth) < std::max(reach, 24.0f) &&
            std::find(m_overheard.begin(), m_overheard.end(), player) == m_overheard.end())
        {
            m_overheard.push_back(player);
            PRED_LOG_INFO(AI, "Creature {} has heard player {} talking", creature->NetId(), player);
        }
    }
}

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
        // Dead in the middle of a sentence, it stops in the middle of it
        if (speaker == nullptr || !speaker->Alive() || saying.next >= saying.frames.size())
        {
            m_mimicry.erase(m_mimicry.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        // Twenty milliseconds a frame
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
        // Near there, then a little further, then anywhere walkable round it
        uint32_t pick = seed * 2654435761u + 7u;
        if (!m_nav.NearestPoint(*exactly, 4.0f, best) && !m_nav.NearestPoint(*exactly, 12.0f, best) && !m_nav.RandomPointNear(*exactly, 20.0f, pick, best))
        {
            return false;
        }
        bestDistance = Horizontal(best, awayFrom);
    }
    else
    {
        // Somewhere far from the players and on the mesh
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
    // A new arrival is contact enough
    m_lastContact = m_creatureClock;
    PRED_LOG_INFO(AI, "Creature spawned {:.0f} m away at {:.1f} {:.1f} {:.1f}: {}; {}; {}", bestDistance, best.x,
                  best.y, best.z, traits.Describe(), m_creatures.back()->Anatomy().Describe(),
                  m_creatures.back()->Capabilities().Describe());
    return true;
}

void PredationGame::SpawnCreatures()
{
    KeepSite();
    ClearCreatures();
    m_struckAt.clear();
    m_blowsBy.clear();
    m_creatureClock = 0.0f;
    m_creaturePeak = 0;
    if (!IsAuthority())
    {
        return;
    }
    // At a site, only what lives there or is passing through (PlaceSiteFauna)
    m_faunaPending = m_map == MapChoice::Facility && m_facility.Built();
    m_faunaNext = 0;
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
    // A fixed seed when one is set
    m_arrivalSeed = static_cast<uint32_t>(cv_aiSeed.Get());
    if (m_arrivalSeed == 0)
    {
        m_arrivalSeed = static_cast<uint32_t>(
            std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFFFFFF);
    }
    // Not yet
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
    // At a site, most come out of the buildings
    const bool site = AtSite();
    SeededRandom where(seed ^ 0x1D00F5u);
    const bool inside = site && where.Range(0.0f, 1.0f) < cv_aiArriveIndoors.Get();
    bool found = false;
    float best = -1.0e9f;
    const glm::vec3 reachTo = site ? m_facility.Plan().landing : eyes.front() - glm::vec3(0.0f, 1.6f, 0.0f);
    bool fallback = false;
    float fallbackScore = -1.0e9f;
    glm::vec3 fallbackAt{0.0f};
    // Out of sight above everything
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
            // Somewhere with a way to the players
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
    // Indoors, in any of the site's buildings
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
    // Otherwise about forty-five metres off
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
    // Not till their skins are made, on their own threads
    for (const std::future<void>& skin : m_skinsAhead)
    {
        if (skin.valid() && skin.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }
    }
    if (const nlohmann::json kept = KeptOfSite(); kept.is_object())
    {
        if (PlaceKeptFauna(kept))
        {
            m_faunaPending = false;
            m_faunaPlaced = true;
            m_skinsAhead.clear();
        }
        return;
    }
    const SiteFauna& fauna = m_facility.Fauna();
    if (!fauna.Any())
    {
        m_faunaPending = false;
        m_faunaPlaced = true;
        PRED_LOG_INFO(AI, "Nothing lives here");
        return;
    }
    if (fauna.giant)
    {
        m_faunaPending = false;
        m_faunaPlaced = true;
        // Out on the land on its feet, or in the sea at half its depth there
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
    // Where it is found, on the walkable surface
    glm::vec3 lair = fauna.lairAt;
    const bool lives = fauna.presence == SiteFauna::Presence::Lives && m_nav.NearestPoint(fauna.lairAt, 8.0f, lair);
    // One of them a tick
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
        // Settled: where it is found, a group close together there
        if (lives && (fauna.doing != SiteFauna::Doing::Prowling || (k > 0 && fauna.count > 2)))
        {
            const float angle = static_cast<float>(k) * 2.4f;
            placed = m_nav.NearestPoint(lair + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * (1.3f * static_cast<float>(k)), 4.0f, at);
        }
        if (!placed)
        {
            placed = FindUnseenPoint(seed, at);
        }
        // Near home, a hunter now and then something gentler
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
        // A group of them all of one mind
        groupTemperament = creature.Brain().Traits().temperament;
        if (lives)
        {
            // How it was before anybody came
            switch (fauna.doing)
            {
            case SiteFauna::Doing::Sleeping: creature.Brain().SetNeeds(random.Range(0.3f, 0.6f), 0.9f); break;
            case SiteFauna::Doing::Feeding: creature.Brain().SetNeeds(0.05f, random.Range(0.45f, 0.65f)); break;
            case SiteFauna::Doing::Prowling: creature.Brain().SetNeeds(random.Range(0.55f, 0.85f), random.Range(0.1f, 0.4f)); break;
            }
            if (fauna.doing == SiteFauna::Doing::Sleeping)
            {
                // It was here first, asleep
                creature.Brain().FallAsleep(m_creatureClock, random.Range(240.0f, 720.0f));
            }
        }
        return;
    }
    m_faunaPending = false;
    m_faunaPlaced = true;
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
    // At a site, what lives there, once the walkable surface is ready
    if (m_faunaPending && IsAuthority() && m_nav.Valid() && !m_navRebuilding)
    {
        PlaceSiteFauna();
    }
    if (m_map == MapChoice::Facility)
    {
        return;
    }
    // The numbers kept up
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
        return;
    }
    const uint32_t seed = m_arrivalSeed + static_cast<uint32_t>(m_creatures.size()) * 7919u;
    glm::vec3 at;
    if (FindUnseenPoint(seed, at) && SpawnCreature(seed, m_player.State().position, &at))
    {
        PRED_LOG_INFO(AI, "A creature has arrived, out of everybody's sight");
    }
    // Once, whether or not somewhere was found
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
    // Only where a creature is listening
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
    // Heard where it was made, on the floor under it
    noise.position = at;
    if (const RayHit floor = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.1f, 0.0f), {0.0f, -1.0f, 0.0f}, 2.6f))
    {
        noise.position.y = floor.position.y;
    }
    noise.reach = reach;
    noise.player = player;
    // Bounded: a flood of noises in one tick is a bug somewhere else
    if (m_noises.size() < 256)
    {
        m_noises.push_back(noise);
    }
}

bool PredationGame::OnShotResolved(ShotResult& result, const glm::vec3& origin, int shooter)
{
    MakeNoise(NoiseKind::Gunshot, origin, NoiseReach::kGunshot, shooter);
    m_downShot = m_downShot || (shooter >= 0 && AtSite());
    if (m_shotsHeard.size() < 32)
    {
        m_shotsHeard.push_back(origin);
    }
    GasSpark(origin, shooter);
    if (!result)
    {
        return false;
    }
    GasSpark(result.position + result.normal * 0.1f, shooter);
    // A dead teammate's drone
    if (const int owner = DroneOwnerOf(result.body); owner >= 0)
    {
        const glm::vec3 along = glm::normalize(result.position - origin + glm::vec3(0.0f, 1.0e-4f, 0.0f));
        HitDrone(static_cast<uint8_t>(owner), along * (result.damage * 0.5f), result.damage * 0.6f);
        result.surface = false;
        return true;
    }
    // The giant: felt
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
        // A round striking a wall is a sound of its own, somewhere else
        if (result.surface)
        {
            MakeNoise(NoiseKind::Impact, result.position, NoiseReach::kImpact, -1);
        }
        return false;
    }
    if (IsAuthority())
    {
        CreatureHurt(*creature, result.damage, shooter, origin, result.body, "shot");
    }
    result.surface = false;
    return true;
}

void PredationGame::CreatureHurt(Creature& creature, float amount, int by, const glm::vec3& from, BodyHandle hit, const char* how)
{
    const bool wasAlive = creature.Alive();
    creature.TakeDamage(amount, by, from, m_creatureClock, hit);
    if (!wasAlive)
    {
        return;
    }
    if (by >= 0)
    {
        m_learned.SawShoot(glm::distance(from, creature.Position()));
    }
    LearnFrom(creature, !creature.Alive() ? -2.0f : -std::min(amount / std::max(creature.MaxHealth(), 1.0f) * 6.0f, 1.0f), !creature.Alive() ? "killed" : how);
    for (const std::unique_ptr<Creature>& other : m_creatures)
    {
        const float apart = glm::distance(other->Eye(), creature.Eye());
        if (other.get() == &creature || !other->Alive() || apart > 25.0f || apart < 1e-3f)
        {
            continue;
        }
        const RayHit wall = m_app->GetPhysics().RayCastStatic(other->Eye(), (creature.Eye() - other->Eye()) / apart, apart);
        if (!wall)
        {
            other->Brain().OnKinHurt(by, amount, m_creatureClock, other->MaxHealth());
        }
    }
    // It cries out
    float& cried = m_hurtCryAt[creature.NetId()];
    if (creature.Alive() && m_creatureClock >= cried)
    {
        cried = m_creatureClock + 6.0f;
        m_calls.push_back({creature.Position(), creature.NetId()});
        PlaySound(m_sounds.death.Pick(), creature.Eye(), 0.7f, 0.7f);
    }
}

float PredationGame::NearestAvatarAlong(const glm::vec3& from, const glm::vec3& way, float within) const
{
    // Each as a standing column about as wide as a person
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
    const RayHit roof = m_app->GetPhysics().RayCast(feet + glm::vec3(0.0f, 1.7f, 0.0f),
                                                    glm::vec3(0.0f, 1.0f, 0.0f), 40.0f);
    float light = roof ? 0.18f : glm::mix(0.2f, 1.0f, m_openDaylight);
    // The lamps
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
    light = std::max({light, FlareLightAt(chest), FireLightAt(chest)});
    return torchOn ? std::max(light, 0.95f) : light;
}

float PredationGame::OpenDaylightAt(const glm::vec3& feet) const
{
    const RayHit roof = m_app->GetPhysics().RayCast(feet + glm::vec3(0.0f, 1.7f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 40.0f);
    return roof ? 0.0f : m_openDaylight;
}

void PredationGame::UpdateCreatures(float dt)
{
    // Paused alone, it waits too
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

    // Everybody it could see or hear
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
        me.halfAcross = glm::radians(cv_fov.Get()) * 0.5f;
        me.halfUp = std::atan(std::tan(me.halfAcross) / std::max(static_cast<float>(m_app->GetRenderer().Width()) / static_cast<float>(std::max<int>(m_app->GetRenderer().Height(), 1)), 0.5f));
        me.torchOn = m_torchOn || m_flareBurn > 0.0f;
        me.open = OpenDaylightAt(local.position);
        me.gunUp = m_weapon.HasWeapon() && m_weapon.aim > 0.5f;
        me.gunBusy = m_weapon.HasWeapon() && (m_weapon.IsReloading() || m_weapon.rounds <= 0);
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
            other.gunUp = remote.aim > 0.5f;
            other.gunBusy = remote.reloading;
            SenseSuit(other);
            other.forward = glm::vec3(std::sin(remote.yaw) * std::cos(remote.pitch), std::sin(remote.pitch),
                                      -std::cos(remote.yaw) * std::cos(remote.pitch));
            for (size_t i = 0; i < m_world.HidingSpots().size(); ++i)
            {
                const WorldObjects::HidingSpot& spot = m_world.HidingSpots()[i];
                // Their name on the locker is not enough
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

    LearnHabits(players, dt);

    // The lockers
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

    // The doors, as a creature knows them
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
        // Dead is dead
        if (!creature->Alive())
        {
            continue;
        }
        CreatureSenses senses;
        senses.players = players;
        senses.noises = m_noises;
        senses.doors = doors;
        // The others calling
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
            for (int pass = 0; pass < 7 && left > 0.0f; ++pass)
            {
                const RayHit hit = physics.RayCast(start, direction, left, self);
                if (!hit)
                {
                    return true;
                }
                if (CreatureForBody(hit.body) == nullptr && m_facility.WindowOf(hit.body) < 0)
                {
                    return false;
                }
                // Through the creature and on from the other side of it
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
            senses.overheard = m_overheard;
        }
        senses.shelterAt = [&physics](const glm::vec3& at) { return ShelterAt(physics, at); };
        senses.storm = m_stormNow;
        // Left alone a while and a long way from everybody
        if (m_map == MapChoice::Facility && m_creatureClock - m_lastContact > 20.0f && !creature->Brain().Withdrawing(m_creatureClock))
        {
            float nearest = 1.0e9f;
            for (const SensedPlayer& player : players)
            {
                const float away = Horizontal(player.feet, creature->Position());
                if (player.alive && away < nearest)
                {
                    nearest = away;
                    senses.drawnTo = player.feet;
                }
            }
            senses.drawn = nearest > 38.0f && nearest < 1.0e8f;
        }
        senses.ceilingAt = [&physics](const glm::vec3& at)
        {
            const RayHit roof = physics.RayCastStatic(at + glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 6.0f);
            return roof ? roof.distance + 0.4f : 0.0f;
        };
        senses.hidingPlaces = places;
        senses.learned = &m_learned;
        SensePower(senses, players);
        SenseThings(senses, *creature);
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

        // A locker pulled open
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
        if (!intent.echo.empty())
        {
            ShareSound(intent.echo, creature->Position() + glm::vec3(0.0f, 0.6f, 0.0f), 0.75f);
        }
        // Calling the others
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
            // Pulled to behind it
            if (const WorldObjects::Door* found = m_world.GetDoor(intent.closeDoor); found != nullptr && found->IsOpen() && !found->locked)
            {
                PerformInteraction(InteractionKind::Door, intent.closeDoor, kNoKiller);
            }
        }
        HandleThings(*creature, intent);
        if (intent.grabTarget >= 0)
        {
            TryGrab(*creature, intent.grabTarget, players);
        }
        // Seldom, whichever of them it is
        if (intent.mimic >= 0 && cv_aiMimic.Get() && m_creatureClock >= m_nextMimicry)
        {
            m_nextMimicry = m_creatureClock + 10.0f;
            StartMimicry(*creature, intent.mimic);
        }
        HandleCorpseIntents(*creature, intent, dt);

        // A strike landing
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
            // Somebody it has hold of is in reach whatever the numbers say
            const bool holdingThem = creature->Brain().Holding() == player.id;
            // Nobody is hurt while it has hold of them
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
            // Just struck, they are not struck again yet
            constexpr float kRespite = 2.5f;
            if (const auto struck = m_struckAt.find(player.id); struck != m_struckAt.end() && m_creatureClock - struck->second < kRespite)
            {
                PRED_LOG_INFO(AI, "Strike at {} (player {}) held: struck {:.1f} s ago", player.name, player.id, m_creatureClock - struck->second);
                break;
            }
            glm::vec3 blow = player.feet - creature->Position();
            blow.y = 0.0f;
            blow = glm::length(blow) > 1e-3f ? glm::normalize(blow) : creature->Forward();
            // Claws are quicker than teeth and do less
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
            // Two blows close together and it pulls back for a while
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

void PredationGame::PrintLearned() const
{
    Console& console = m_app->GetConsole();
    console.Print("What works on you, from -1 (never) to 1 (always):");
    for (int t = 0; t < TacticLearner::Count; ++t)
    {
        const auto tactic = static_cast<TacticLearner::Tactic>(t);
        console.Print(fmt::format("  {:<14} {:+.2f}, tried {} times, picked {:.0f}% as often as it would be", TacticLearner::Name(tactic), m_learned.Value(tactic), m_learned.Tries(tactic),
                                  m_learned.Weight(tactic) * 100.0f));
    }
    const TacticLearner::Habits& crew = m_learned.Crew();
    console.Print("What you do:");
    console.Print(fmt::format("  hide in lockers {:.0f}%, light on {:.0f}%, run {:.0f}% of the time you move", crew.hides * 100.0f, crew.lit * 100.0f, crew.runs * 100.0f));
    console.Print(crew.shots > 0 ? fmt::format("  shoot from about {:.0f} m ({} hits)", crew.range, crew.shots) : std::string("  have not shot one yet"));
    console.Print("Voices they can use:");
    bool any = false;
    for (int player = 0; player < static_cast<int>(kCreatureSpeaker); ++player)
    {
        if (const size_t count = m_voiceMemory.Count(static_cast<uint8_t>(player)); count > 0)
        {
            const bool heard = std::find(m_overheard.begin(), m_overheard.end(), player) != m_overheard.end();
            console.Print(fmt::format("  player {}: {} things said{}", player, count, heard ? "" : ", none of them near enough to be heard"));
            any = true;
        }
    }
    if (!any)
    {
        console.Print("  none yet");
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const TacticLearner::Tactic now = TacticLearner::Of(creature->Brain().RecentTactic(m_creatureClock));
        console.Print(fmt::format("  creature {}: {}{}", creature->NetId(), creature->Brain().Traits().Mimics() ? "can speak" : "cannot speak",
                                  now == TacticLearner::Count ? std::string() : std::string(", lately trying to ") + TacticLearner::Name(now)));
    }
}

void PredationGame::LearnHabits(const std::vector<SensedPlayer>& players, float dt)
{
    for (const SensedPlayer& player : players)
    {
        const bool was = std::exchange(m_wasHidden[player.id], player.hidden);
        const bool noticed = player.alive && std::any_of(m_creatures.begin(), m_creatures.end(), [&](const std::unique_ptr<Creature>& creature)
                                                         { return creature->Alive() && glm::distance(creature->Position(), player.feet) < 30.0f; });
        if (!noticed)
        {
            continue;
        }
        if (player.hidden && !was)
        {
            m_learned.SawHide();
        }
        if (const float speed = glm::length(glm::vec2(player.velocity.x, player.velocity.z)); speed > 0.8f)
        {
            m_learned.SawMoving(player.torchOn, speed > 4.0f, dt);
        }
    }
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
    // Their scent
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
    // Pressure: something close to somebody, and anything busy with somebody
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

    // Enough: the ones near the players are asked to give them room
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
            // Their scent, not them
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
// A strip of flesh, hanging from its top end
MeshData Strip()
{
    MeshData mesh;
    constexpr int kAround = 7;
    constexpr int kAlong = 9;
    for (int j = 0; j <= kAlong; ++j)
    {
        const float v = static_cast<float>(j) / kAlong;
        const float thick = (0.018f + 0.012f * std::sin(v * 7.0f + 1.0f)) * (1.0f - 0.75f * v * v * v);
        const glm::vec3 middle{0.016f * std::sin(v * 5.0f), 0.02f - 0.17f * v, 0.014f * std::sin(v * 3.4f + 1.3f)};
        for (int k = 0; k < kAround; ++k)
        {
            const float angle = static_cast<float>(k) / kAround * glm::two_pi<float>();
            const float ragged = 0.7f + 0.6f * Sdf::Hash(j, k, 3, 71u);
            const glm::vec3 out{std::cos(angle), 0.0f, std::sin(angle) * 0.5f};
            MeshVertex vertex;
            vertex.position = middle + out * (thick * ragged);
            vertex.normal = glm::normalize(out + glm::vec3(0.0f, v > 0.9f ? -0.6f : 0.05f, 0.0f));
            const float pale = k % 3 == 0 ? 0.6f : 0.0f;
            vertex.color = SkinColour(glm::mix(glm::vec3(0.22f, 0.012f, 0.012f), glm::vec3(0.45f, 0.09f, 0.06f), pale), 0.3f);
            mesh.vertices.push_back(vertex);
        }
    }
    for (int j = 0; j < kAlong; ++j)
    {
        for (int k = 0; k < kAround; ++k)
        {
            const uint32_t a = static_cast<uint32_t>(j * kAround + k);
            const uint32_t b = static_cast<uint32_t>(j * kAround + (k + 1) % kAround);
            const uint32_t c = a + kAround;
            const uint32_t d = b + kAround;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
        }
    }
    return mesh;
}

} // namespace

void PredationGame::MarkBite(Corpse& corpse, const glm::vec3& near)
{
    if (corpse.marks.size() >= kMostBites)
    {
        return;
    }
    // Where on the cloth, and not under a plate or a tank
    const auto local = [&](size_t part, const glm::vec3& at)
    {
        const Transform* where = m_scene.GetTransform(corpse.parts[part]);
        return where != nullptr ? glm::inverse(where->rotation) * (at - where->position) : glm::vec3(1.0e6f);
    };
    size_t bitten = corpse.parts.size();
    glm::vec3 spot = near;
    glm::vec3 out{0.0f, 1.0f, 0.0f};
    float best = 1.0e9f;
    for (int attempt = 0; attempt < 9; ++attempt)
    {
        const float turn = static_cast<float>(attempt) * 2.4f;
        const glm::vec3 aim = near + glm::vec3(std::cos(turn), 0.0f, std::sin(turn)) * (0.055f * static_cast<float>(attempt));
        for (size_t i = 0; i < corpse.made.size(); ++i)
        {
            if (!corpse.made[i].soft)
            {
                continue;
            }
            const Transform* where = m_scene.GetTransform(corpse.parts[i]);
            const NearestCorner found = FindCorner(corpse.made[i].shape, local(i, aim), glm::inverse(where->rotation) * glm::vec3(0.0f, 1.0f, 0.0f), -0.1f);
            if (found.away > 0.4f)
            {
                continue;
            }
            const glm::vec3 at = where->position + where->rotation * found.at;
            const glm::vec3 normal = where->rotation * found.normal;
            float covered = 0.0f;
            for (size_t k = 0; k < corpse.made.size(); ++k)
            {
                if (corpse.made[k].hard != nullptr)
                {
                    const float gap = FindCorner(*corpse.made[k].hard, local(k, at + normal * 0.04f), {0.0f, 1.0f, 0.0f}, -2.0f).away;
                    covered = std::max(covered, 1.0f - gap / 0.07f);
                }
            }
            // Nor where there is a hole already
            float eaten = 0.0f;
            for (size_t k = 0; k < corpse.marks.size(); ++k)
            {
                const Transform* piece = m_scene.GetTransform(corpse.parts[corpse.markPart[k]]);
                eaten = std::max(eaten, 1.0f - glm::distance(piece->position + piece->rotation * corpse.markAt[k], at) / 0.15f);
            }
            const float cost = glm::distance(at, near) + covered * 0.5f + eaten * 0.35f;
            if (cost < best)
            {
                best = cost;
                bitten = i;
                spot = at;
                out = normal;
            }
        }
    }
    if (bitten >= corpse.parts.size())
    {
        return;
    }
    const uint32_t seed = static_cast<uint32_t>(corpse.marks.size()) * 97u + static_cast<uint32_t>(corpse.id) * 13u + 1u;
    Bite bite;
    bite.at = local(bitten, spot);
    bite.radius = 0.06f + 0.045f * Sdf::Hash(static_cast<int>(seed), 1, 2, 5u);
    bite.deepest = bite.radius * 0.85f;
    bite.seed = seed;
    PlayerBody::CorpsePart& piece = corpse.made[bitten];
    const MeshData flesh = TakeBite(piece.shape, bite);
    if (flesh.indices.empty())
    {
        return;
    }
    MeshLibrary& meshes = m_app->GetMeshes();
    piece.own = meshes.Replace(piece.own, piece.shape);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(corpse.parts[bitten]))
    {
        renderer->mesh = piece.own;
    }
    static int s_bites = 0;
    const MeshHandle wound = meshes.Upload(flesh, "corpse_bite_" + std::to_string(s_bites++));
    Material raw = Material::Diffuse(glm::vec3(1.0f), 1.0f);
    raw.weathering = 0.0f;
    const Transform frame = *m_scene.GetTransform(corpse.parts[bitten]);
    corpse.marks.push_back(m_scene.CreateMeshEntity("corpse_bite", frame, wound, raw));
    corpse.markMeshes.push_back(wound);
    corpse.markPart.push_back(bitten);
    corpse.markAt.push_back(bite.at);
    Pool(corpse, spot);

    // Out of it, and under it
    Burst(spot + out * 0.02f, glm::normalize(out + glm::vec3(0.0f, 0.5f, 0.0f)), 9, Particles::BloodDrops());
    Burst(spot + out * 0.03f, out, 1, Particles::BloodMist());
    const float angle = Random01() * glm::two_pi<float>();
    const glm::vec3 way{std::cos(angle), 0.0f, std::sin(angle)};
    if (const RayHit ground = m_app->GetPhysics().RayCastStatic(spot + way * (0.5f + 0.5f * Random01()) + glm::vec3(0.0f, 0.3f, 0.0f), {0.0f, -1.0f, 0.0f}, 2.5f);
        ground && Random01() < 0.4f)
    {
        Stain(ground.position, ground.normal, way, 0.45f + 0.55f * Random01(), false);
    }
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
            *where = *m_scene.GetTransform(corpse.parts[corpse.markPart[i]]);
        }
    }
}

void PredationGame::HandleCorpseIntents(Creature& creature, const CreatureIntent& intent, float dt)
{
    (void)dt;
    const int self = creature.NetId();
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

void PredationGame::SendBite(const Corpse& corpse, const glm::vec3& at)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::CorpseBitten;
    event.amount = std::clamp(corpse.meat, 0.0f, 1.0f);
    event.position = at;
    m_host.Broadcast(event);
}

void PredationGame::UpdateMorsels(float dt)
{
    for (auto& [id, morsel] : m_morsels)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(morsel.entity))
        {
            renderer->visible = false;
        }
    }
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        const Creature::Action& action = creature->CurrentAction();
        const auto found = m_morsels.find(creature->NetId());
        if (action.kind != RigAction::Feed || action.side >= 0 || !creature->Alive())
        {
            if (found != m_morsels.end())
            {
                found->second.held = 0.0f;
            }
            continue;
        }
        if (found == m_morsels.end())
        {
            if (!m_morselMesh.IsValid())
            {
                m_morselMesh = m_app->GetMeshes().Upload(Strip(), "corpse_strip");
            }
            Material raw = Material::Diffuse(glm::vec3(1.0f), 1.0f);
            raw.weathering = 0.0f;
            m_morsels[creature->NetId()].entity = m_scene.CreateMeshEntity("corpse_strip", Transform{}, m_morselMesh, raw);
        }
        Morsel& morsel = m_morsels[creature->NetId()];
        morsel.held += dt;
        // Worked in, a little shorter with each chew
        const float left = 1.0f - std::clamp(morsel.held / 1.5f, 0.0f, 1.0f);
        Transform* where = m_scene.GetTransform(morsel.entity);
        MeshRenderer* renderer = m_scene.GetMeshRenderer(morsel.entity);
        if (where == nullptr || renderer == nullptr || left < 0.08f)
        {
            continue;
        }
        renderer->visible = true;
        where->position = creature->MouthAt();
        where->rotation = glm::angleAxis(-creature->Yaw(), glm::vec3(0.0f, 1.0f, 0.0f)) *
                          glm::angleAxis(0.35f * std::sin(morsel.held * 11.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        const float size = std::clamp(creature->Anatomy().headLength / 0.4f, 0.4f, 2.2f);
        where->scale = glm::vec3(size, size * left, size);
        if (Random01() < dt * 9.0f)
        {
            Burst(creature->MouthAt() - glm::vec3(0.0f, 0.1f * size * left, 0.0f), {0.0f, -1.0f, 0.0f}, 1, Particles::BloodDrops());
        }
    }
}

void PredationGame::UpdateCorpses(float dt)
{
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
        if (corpse == nullptr)
        {
            continue;
        }
        corpse->meat = std::max(corpse->meat - dt / 30.0f, 0.0f);
        corpse->sinceBite += dt;
        if (corpse->sinceBite > 1.7f && corpse->marks.size() < kMostBites)
        {
            corpse->sinceBite = 0.0f;
            MarkBite(*corpse, action.target);
            SendBite(*corpse, action.target);
        }
    }

    for (Corpse& corpse : m_corpses)
    {
        for (Corpse::Pool& pool : corpse.pools)
        {
            pool.shown += (pool.size - pool.shown) * std::min(dt * 0.5f, 1.0f);
            if (Transform* where = m_scene.GetTransform(pool.entity))
            {
                const float spread = pool.shown / std::max(pool.size, 0.01f);
                where->scale = {spread, 1.0f, spread};
            }
        }
        // In somebody's jaws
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
    }
}

void PredationGame::UpdateCreatureVisuals(float dt)
{
    UpdateCorpses(dt);
    UpdateMorsels(dt);
    if (!(m_paused && m_sessionMode == SessionMode::Offline))
    {
        UpdateGiant(dt);
        UpdateWindows(dt);
        UpdateIce(dt);
        UpdateGeysers(dt);
        UpdateGas(dt);
        // Shaking dies away, whatever set it off
        m_tremor = std::max(m_tremor - dt * 2.2f, 0.0f);
    }
    // A client's creatures have no mind here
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
            // Built from the same seed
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
        action.kind = shown.action <= static_cast<uint8_t>(RigAction::Stretch) ? static_cast<RigAction>(shown.action) : RigAction::None;
        action.phase = shown.actionPhase;
        action.side = shown.actionSide;
        action.target = shown.actionTarget;
        creature->SetShownAction(action, shown.airborne, shown.look, shown.lookAt);
        creature->SetShownCling(static_cast<Creature::Cling>(std::min<uint8_t>(shown.cling, 3)), shown.wallYaw);
        creature->SetShownStand(shown.stand);
        creature->SetShownBehavior(shown.behavior <= static_cast<uint8_t>(Behavior::Bait) ? static_cast<Behavior>(shown.behavior)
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
    // A marker is left out when the camera is inside or right beside it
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
            // The field of view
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

            for (const CreatureBrain::Track& track : brain.Tracks())
            {
                const float e = track.exposure;
                const uint32_t colour = track.visible ? Color::kRed
                                                      : Color::RGBA(static_cast<uint8_t>(90 + 150 * e),
                                                                    static_cast<uint8_t>(200 - 120 * e), 90, 200);
                const glm::vec3 end = track.lastKnown + glm::vec3(0.0f, 1.1f, 0.0f);
                // Not when it ends on the viewer
                if ((e > 0.01f || track.visible) && glm::distance(end, viewer) > 2.0f)
                {
                    draw.Line(eye, end, colour);
                }
                if (!track.visible && track.confidence > 0.05f)
                {
                    marker(track.lastKnown + glm::vec3(0.0f, 0.1f, 0.0f), 0.15f + 0.2f * track.confidence,
                                Color::kMagenta, 10);
                }
            }

            // What it has heard, as a ring where the sound was, fading
            for (const CreatureBrain::Heard& heard : brain.RecentNoises())
            {
                const float age = std::clamp((m_creatureClock - heard.time) / 12.0f, 0.0f, 1.0f);
                const auto alpha = static_cast<uint8_t>(220.0f * (1.0f - age));
                marker(heard.noise.position, 0.25f + heard.strength * 0.6f, Color::RGBA(90, 180, 255, alpha), 12);
            }
        }
        if (mind)
        {
            // Where it is going, and why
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

            // Its search, as a chain from where it is through the places still to look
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

            // Where it expects people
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

            // The cover it last weighed while stalking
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
            // Where it means to lie in wait, and what it will be watching
            if (brain.Current() == Behavior::Ambush && brain.Ambush().valid)
            {
                const CreatureBrain::AmbushPlan& plan = brain.Ambush();
                marker(plan.point + glm::vec3(0.0f, 0.15f, 0.0f), 0.5f, Color::RGBA(255, 70, 60, 230), 14);
                draw.Line(plan.point + glm::vec3(0.0f, 0.4f, 0.0f), plan.watch + glm::vec3(0.0f, 0.4f, 0.0f),
                          Color::RGBA(255, 120, 90, 200));
            }
            if (brain.Current() == Behavior::Flank && brain.HasFlankPoint())
            {
                marker(brain.FlankPoint() + glm::vec3(0.0f, 0.15f, 0.0f), 0.45f, Color::RGBA(120, 200, 255, 230), 12);
                draw.Line(brain.Interest().position + glm::vec3(0.0f, 0.3f, 0.0f),
                          brain.FlankPoint() + glm::vec3(0.0f, 0.3f, 0.0f), Color::RGBA(120, 200, 255, 140));
            }
            for (const CreatureBrain::Danger& danger : brain.Dangers())
            {
                if (danger.until > m_creatureClock)
                {
                    marker(danger.at + glm::vec3(0.0f, 0.1f, 0.0f), 3.0f, Color::RGBA(200, 60, 60, 110), 20);
                }
            }
        }
        // The mouths of the crawlspaces, where something too big to follow waits
        for (const glm::vec3& mouth : m_nav.CrawlMouths())
        {
            marker(mouth + glm::vec3(0.0f, 0.05f, 0.0f), 0.3f, Color::RGBA(255, 120, 220, 200), 8);
        }
    }
}

#if PRED_DEV_TOOLS
namespace
{
// The colours the inspector speaks in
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

// A bar with its number written on it and a colour of its own
void Meter(const char* label, float value, const ImVec4& colour, float width = -1.0f)
{
    char text[64];
    std::snprintf(text, sizeof(text), "%s %.2f", label, value);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, colour);
    ImGui::ProgressBar(std::clamp(value, 0.0f, 1.0f), ImVec2(width, 0.0f), text);
    ImGui::PopStyleColor();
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

void PredationGame::DrawMindMap(const glm::vec3& at, const glm::vec3& ahead, const Creature* creature, float span)
{
#if PRED_DEV_TOOLS
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    const float high = std::clamp(wide * 0.62f, 180.0f, 340.0f);
    ImGui::Dummy(ImVec2(wide, high));
    ImDrawList& draw = *ImGui::GetWindowDrawList();
    const ImVec2 end(corner.x + wide, corner.y + high);
    draw.AddRectFilled(corner, end, IM_COL32(12, 14, 18, 235), 4.0f);
    draw.PushClipRect(corner, end, true);
    const ImVec2 middle((corner.x + end.x) * 0.5f, (corner.y + end.y) * 0.5f);
    const float scale = high * 0.5f / span;
    const auto on = [&](const glm::vec3& point) { return ImVec2(middle.x + (point.x - at.x) * scale, middle.y + (point.z - at.z) * scale); };
    const auto fan = [&](const glm::vec3& point, const glm::vec3& way, float half, float length, ImU32 colour)
    {
        const float facing = std::atan2(way.z, way.x);
        const ImVec2 tip = on(point);
        draw.PathLineTo(tip);
        draw.PathArcTo(tip, length * scale, facing - half, facing + half, 24);
        draw.PathFillConvex(colour);
    };
    const auto name = [&](const ImVec2& where, const std::string& text, ImU32 colour) { draw.AddText(ImVec2(where.x + 8.0f, where.y - 7.0f), colour, text.c_str()); };
    // Rings to measure by
    const float step = span > 90.0f ? 50.0f : span > 40.0f ? 20.0f : 10.0f;
    for (float ring = step; ring < span * 2.0f; ring += step)
    {
        draw.AddCircle(middle, ring * scale, IM_COL32(255, 255, 255, 22), 48);
        draw.AddText(ImVec2(middle.x + 3.0f, middle.y - ring * scale), IM_COL32(255, 255, 255, 70), (std::to_string(static_cast<int>(ring)) + " m").c_str());
    }
    const std::vector<CreatureBrain::OnScreen> none;
    const std::vector<CreatureBrain::OnScreen>& screens = creature != nullptr ? creature->Brain().Screens() : none;
    // Everybody, and what their screens take in
    const auto person = [&](int id, const std::string& who, const glm::vec3& feet, const glm::vec3& looking)
    {
        const bool sees = std::any_of(screens.begin(), screens.end(), [&](const auto& screen) { return screen.id == id; });
        if (glm::length(glm::vec2(looking.x, looking.z)) > 0.05f)
        {
            fan(feet, looking, glm::radians(cv_fov.Get()) * 0.5f, 60.0f, sees ? IM_COL32(245, 110, 90, 46) : IM_COL32(120, 180, 255, 26));
        }
        draw.AddCircleFilled(on(feet), 4.5f, IM_COL32(140, 200, 255, 255));
        name(on(feet), who, IM_COL32(190, 220, 255, 255));
    };
    if (m_player.State().alive)
    {
        person(LocalPlayerId(), PlayerName(), m_player.State().position, m_player.View().Forward());
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (remote.id != LocalPlayerId() && remote.alive)
            {
                person(remote.id, remote.name, remote.position, glm::vec3(std::sin(remote.yaw), 0.0f, -std::cos(remote.yaw)));
            }
        }
    }
    for (const std::unique_ptr<Creature>& other : m_creatures)
    {
        if (other.get() != creature)
        {
            draw.AddCircleFilled(on(other->Position()), 3.5f, other->Alive() ? IM_COL32(235, 160, 90, 255) : IM_COL32(110, 110, 110, 255));
        }
    }
    if (m_giant && glm::distance(m_giant->Position(), at) > 1.0f)
    {
        draw.AddCircleFilled(on(m_giant->Position()), 6.0f, IM_COL32(230, 90, 80, 255));
        name(on(m_giant->Position()), "giant", IM_COL32(230, 140, 130, 255));
    }
    if (creature != nullptr)
    {
        const CreatureBrain& brain = creature->Brain();
        for (const CreatureBrain::Heard& heard : brain.RecentNoises())
        {
            const float age = m_creatureClock - heard.time;
            if (age < 8.0f)
            {
                draw.AddCircle(on(heard.noise.position), 5.0f + age * 4.0f, IM_COL32(250, 210, 110, static_cast<int>(200.0f * (1.0f - age / 8.0f))), 24, 1.5f);
            }
        }
        // Where it believes each of them is
        for (const CreatureBrain::Track& track : brain.Tracks())
        {
            if (track.confidence > 0.02f)
            {
                const ImVec2 where = on(track.lastKnown);
                const ImU32 colour = IM_COL32(250, 120, 100, static_cast<int>(70.0f + 185.0f * std::min(track.confidence, 1.0f)));
                draw.AddLine(ImVec2(where.x - 6.0f, where.y - 6.0f), ImVec2(where.x + 6.0f, where.y + 6.0f), colour, 2.0f);
                draw.AddLine(ImVec2(where.x - 6.0f, where.y + 6.0f), ImVec2(where.x + 6.0f, where.y - 6.0f), colour, 2.0f);
            }
        }
        if (brain.Intent().move)
        {
            draw.AddLine(middle, on(brain.Intent().destination), IM_COL32(130, 235, 145, 170), 1.5f);
            draw.AddCircle(on(brain.Intent().destination), 5.0f, IM_COL32(130, 235, 145, 220), 16, 1.5f);
        }
    }
    const ImVec2 nose(middle.x + ahead.x * 13.0f, middle.y + ahead.z * 13.0f);
    const ImVec2 left(middle.x - ahead.x * 7.0f + ahead.z * 7.0f, middle.y - ahead.z * 7.0f - ahead.x * 7.0f);
    const ImVec2 right(middle.x - ahead.x * 7.0f - ahead.z * 7.0f, middle.y - ahead.z * 7.0f + ahead.x * 7.0f);
    draw.AddTriangleFilled(nose, left, right, IM_COL32(130, 235, 145, 255));
    draw.PopClipRect();
    draw.AddRect(corner, end, IM_COL32(255, 255, 255, 40), 4.0f);
#endif
}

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
    if (giant.HasSearchlight())
    {
        const bool caught = giant.InBeam(me + glm::vec3(0.0f, 1.0f, 0.0f));
        ImGui::TextColored(caught ? kDanger : kQuiet, "%s (%d %s)", caught ? "You are in its light" : "Its light is not on you", static_cast<int>(giant.LampCount()),
                           giant.LampCount() == 1 ? "light" : "lights");
    }
    if (m_creatures.empty())
    {
        DrawMindMap(giant.Position(), glm::vec3(-std::sin(giant.Yaw()), 0.0f, -std::cos(giant.Yaw())), nullptr, std::clamp(glm::distance(giant.Position(), me) * 1.25f, 60.0f, 400.0f));
    }
    Meter("health", giant.Health() / std::max(giant.MaxHealth(), 1.0f), ImVec4(0.45f, 0.85f, 0.5f, 1.0f));
    Meter("playing rough", giant.Annoyed(), kDanger);
    for (const auto& [id, aware] : giant.Awareness())
    {
        Meter(("made out player " + std::to_string(id)).c_str(), std::min(aware, 1.0f), ImVec4(0.96f, 0.64f, 0.38f, 1.0f));
    }
    ImGui::TextColored(kQuiet, "Make it");
    for (const char* what : {"Roam", "Notice", "Approach", "Hunt", "Strike", "Linger"})
    {
        ImGui::SameLine();
        if (ImGui::SmallButton(what))
        {
            std::string word = what;
            word[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(word[0])));
            m_app->GetConsole().Execute("giant_do " + word);
        }
    }
    if (giant.Kind() == GiantKind::Swimmer)
    {
        ImGui::SameLine();
        if (ImGui::SmallButton("Surface"))
        {
            m_app->GetConsole().Execute("giant_do surface");
        }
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
        // The copies here have a brain object, but it never runs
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
    // The giant, when there is one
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

    // Which one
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
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 150.0f);
    if (ImGui::BeginCombo("##which", labelOf(*m_creatures[static_cast<size_t>(m_inspectedCreature)]).c_str()))
    {
        for (size_t i = 0; i < m_creatures.size(); ++i)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, BehaviorColour(m_creatures[i]->Brain().Current()));
            const std::string item = labelOf(*m_creatures[i]) + "###creature" + std::to_string(i);
            if (ImGui::Selectable(item.c_str(), static_cast<int>(i) == m_inspectedCreature))
            {
                m_inspectedCreature = static_cast<int>(i);
                m_brainFollowNearest = false;
            }
            ImGui::PopStyleColor();
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::Checkbox("Nearest", &m_brainFollowNearest);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Always show whichever living creature is nearest you.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Tools"))
    {
        ImGui::OpenPopup("##tools");
    }

    Creature& creature = *m_creatures[static_cast<size_t>(m_inspectedCreature)];
    const CreatureBrain& brain = creature.Brain();

    bool frozen = cv_aiFreeze.Get();
    if (ImGui::BeginPopup("##tools"))
    {
        if (ImGui::MenuItem("Pick the one I am looking at"))
        {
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
        if (ImGui::MenuItem("Go to it"))
        {
            // Behind it, a few metres off
            m_player.Teleport(creature.Position() - creature.Forward() * 4.0f + glm::vec3(0.0f, 0.2f, 0.0f));
        }
        if (ImGui::MenuItem("Freeze them all", nullptr, frozen))
        {
            frozen = !frozen;
            cv_aiFreeze.Set(frozen);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Hurt it by a quarter"))
        {
            creature.TakeDamage(creature.MaxHealth() * 0.25f / std::max(1.0f - creature.Capabilities().armour, 0.1f),
                                LocalPlayerId(), me + glm::vec3(0.0f, 1.5f, 0.0f), m_creatureClock);
        }
        if (ImGui::MenuItem("Kill it"))
        {
            creature.TakeDamage(creature.MaxHealth() * 50.0f, LocalPlayerId(), me + glm::vec3(0.0f, 1.5f, 0.0f), m_creatureClock);
        }
        if (ImGui::MenuItem("Write its mind to the log"))
        {
            m_app->GetConsole().Execute("creature_mind");
        }
        ImGui::EndPopup();
    }
    ImGui::Spacing();

    // Make it do something, at you
    if (creature.Alive() && ImGui::TreeNodeEx("Make it", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen))
    {
        const auto row = [&](const char* name, std::initializer_list<std::pair<const char*, const char*>> all)
        {
            ImGui::TextColored(kQuiet, "%s", name);
            for (const auto& [label, word] : all)
            {
                ImGui::SameLine();
                if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(label).x + 16.0f)
                {
                    ImGui::NewLine();
                }
                if (ImGui::SmallButton(label))
                {
                    m_app->GetConsole().Execute("creature_do " + std::string(word) + " " + std::to_string(m_inspectedCreature) + " " + std::to_string(m_makeSeconds));
                }
            }
        };
        row("Fight ", {{"Hunt", "hunt"}, {"Attack", "attack"}, {"Flank", "flank"}, {"Ambush", "ambush"}, {"Warn", "warn"}});
        row("Sneak ", {{"Stalk", "stalk"}, {"Watch", "observe"}, {"Lure", "lure"}, {"Search", "search"}, {"Look into", "investigate"}, {"Lights out", "darken"}, {"Leave bait", "bait"}});
        row("Calm  ", {{"Roam", "roam"}, {"Feed", "feed"}, {"Sleep", "sleep"}, {"Back off", "avoid"}, {"Flee", "retreat"}, {"Play dead", "playdead"}});
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderInt("for", &m_makeSeconds, 5, 120, "%d s");
        ImGui::SameLine();
        if (ImGui::SmallButton("Let it choose"))
        {
            creature.Brain().Force(brain.Current(), -1, m_creatureClock, 0.0f);
        }
    }
    // What it is doing, to whom, in a line or two
    {
        std::string target;
        for (const CreatureBrain::Track& track : brain.Tracks())
        {
            if (track.id == brain.CurrentTarget())
            {
                target = "  " + track.name;
            }
        }
        const char* state = brain.Dead()               ? "Dead"
                            : brain.Holding() >= 0     ? "Holding"
                            : creature.Down()          ? "Playing dead"
                            : brain.Asleep()           ? "Asleep"
                                                       : BehaviorName(brain.Current());
        ImGui::PushStyleColor(ImGuiCol_Text, brain.Dead() ? kDanger : BehaviorColour(brain.Current()));
        ImGui::SetWindowFontScale(1.6f);
        ImGui::Text("%s%s", state, target.c_str());
        ImGui::SetWindowFontScale(1.0f);
        ImGui::PopStyleColor();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(brain.CurrentGoal().c_str());
        const CreatureBrain::Option* chosen = nullptr;
        for (const CreatureBrain::Option& option : brain.Options())
        {
            if (option.behavior == brain.Current() && option.target == brain.CurrentTarget())
            {
                chosen = &option;
                break;
            }
        }
        if (chosen != nullptr && !chosen->considerations.empty())
        {
            const auto most = std::max_element(chosen->considerations.begin(), chosen->considerations.end(), [](const auto& a, const auto& b) { return a.value < b.value; });
            const auto least = std::min_element(chosen->considerations.begin(), chosen->considerations.end(), [](const auto& a, const auto& b) { return a.value < b.value; });
            ImGui::TextDisabled("For: %s.%s%s", most->name, least->value < 0.6f ? "  Against: " : "", least->value < 0.6f ? least->name : "");
        }
        if (brain.Screens().empty())
        {
            ImGui::TextColored(kChosen, "Nobody can see it (%.0f s)", brain.UnseenFor(m_creatureClock));
        }
        else
        {
            std::string who;
            for (const CreatureBrain::OnScreen& screen : brain.Screens())
            {
                const auto track = std::find_if(brain.Tracks().begin(), brain.Tracks().end(), [&](const auto& t) { return t.id == screen.id; });
                who += (who.empty() ? "" : ", ") + (track != brain.Tracks().end() ? track->name : "player " + std::to_string(screen.id));
            }
            ImGui::TextColored(kDanger, "Seen by %s", who.c_str());
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();

    // How it is
    if (ImGui::BeginTable("##state", 4, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthFixed, 64.0f);
        ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("c", ImGuiTableColumnFlags_WidthFixed, 64.0f);
        ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthStretch);
        const auto level = [](const char* name, float value, const ImVec4& colour)
        {
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name);
            ImGui::TableNextColumn();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetTextLineHeight() * 0.32f);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, colour);
            ImGui::ProgressBar(std::clamp(value, 0.0f, 1.0f), ImVec2(-8.0f, 6.0f), "");
            ImGui::PopStyleColor();
        };
        const CreatureBrain::State& feelings = brain.Feelings();
        const float fraction = creature.Health() / std::max(creature.MaxHealth(), 1.0f);
        level("Health", fraction, fraction > 0.5f ? kChosen : fraction > 0.25f ? kUnsure : kDanger);
        level("Fear", feelings.fear, ImVec4(0.62f, 0.70f, 0.98f, 1.0f));
        level("Pain", feelings.pain, kDanger);
        level("Roused", feelings.arousal, ImVec4(0.96f, 0.64f, 0.38f, 1.0f));
        level("Hunger", brain.Hunger(), ImVec4(0.86f, 0.42f, 0.42f, 1.0f));
        level("Tired", brain.Fatigue(), ImVec4(0.58f, 0.58f, 0.80f, 1.0f));
        ImGui::EndTable();
    }

    // Where it is, and where it thinks everybody else is
    {
        float reach = 14.0f;
        for (const CreatureBrain::Track& track : brain.Tracks())
        {
            reach = std::max(reach, glm::distance(track.lastKnown, creature.Position()));
        }
        DrawMindMap(creature.Position(), creature.Forward(), &creature, std::clamp(std::max(reach, glm::distance(me, creature.Position())) * 1.2f, 16.0f, 260.0f));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Green: it, and where it is going.\nRed cross: where it thinks they are.\nYellow: what it heard.");
        }
    }

    // Its last few changes of mind
    {
        int shownLines = 0;
        for (auto it = brain.Timeline().rbegin(); it != brain.Timeline().rend() && shownLines < 4; ++it)
        {
            const size_t arrow = it->what.find(" -> ");
            if (arrow == std::string::npos)
            {
                continue;
            }
            // Without its sums
            std::string what = it->what.substr(arrow + 4);
            if (const size_t sums = what.find(" ("); sums != std::string::npos)
            {
                what.resize(sums);
            }
            ImGui::TextDisabled("%-9s", Ago(m_creatureClock - it->time).c_str());
            ImGui::SameLine(90.0f);
            ImGui::TextWrapped("%s", what.c_str());
            ++shownLines;
        }
    }
    ImGui::Spacing();

    if (!m_brainTab.empty())
    {
        ImGui::SetNextItemOpen(m_brainTab != "now");
    }
    if (!ImGui::CollapsingHeader("Details"))
    {
        m_brainTab.clear();
        ImGui::End();
        return;
    }
    if (!ImGui::BeginTabBar("##brain"))
    {
        ImGui::End();
        return;
    }
    // A tab asked for from the console is selected once
    const std::string wantedTab = std::exchange(m_brainTab, std::string());
    const auto TabFlags = [&](const char* key)
    { return wantedTab == key ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };

    // Thinking: every option it weighed, best first, and why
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

            // The factors, each of which can zero the whole thing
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
                    // Nothing past the view is measured for somebody outside it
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

    // Memory: lockers, searching, where people go
    if (ImGui::BeginTabItem("Memory", nullptr, TabFlags("memory")))
    {
        if (brain.Current() == Behavior::Search)
        {
            ImGui::Text("Searching: stop %zu of %zu", brain.SearchStep() + 1, brain.SearchPlan().size());
        }
        ImGui::Text("Remembers %zu places where people have been.", brain.Heat().size());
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

    // Timeline: every change of mind, with the reason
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
                // A change of behaviour is the line that matters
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
            // What is asked for, in any order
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
            // A giant: one at a site, far enough off to be seen whole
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
            // A pack is one kind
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
                    // The ground still being mapped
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
                    m_app->GetConsole().PrintError(!m_nav.Valid() ? "Could not place one: nothing here to walk on (no creatures aboard the ship, or the place is still being made)."
                                                   : m_creatures.size() >= kMaxCreatures ? "Could not place one: there are already " + std::to_string(kMaxCreatures) + " (creature_clear)."
                                                                                         : std::string("Could not place one: no walkable ground within twenty metres of there."));
                    break;
                }
                ++made;
                Creature& creature = *m_creatures.back();
                // The rest of a pack of the first one's temperament
                temperament = creature.Brain().Traits().temperament;
                if (ahead)
                {
                    // Facing you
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
            // The (first) one just made is the one somebody wants to watch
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
            if (m_sessionMode == SessionMode::Client)
            {
                m_client.SendInteract(static_cast<uint8_t>(InteractionKind::HidingSpot), static_cast<uint16_t>(index));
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
    console.RegisterCommand("corpse_bite", "Mouthfuls out of the last body left lying: corpse_bite [how many]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_corpses.empty())
                                {
                                    m_app->GetConsole().PrintError("Nobody is lying dead");
                                    return;
                                }
                                Corpse& corpse = m_corpses.back();
                                const int count = args.size() > 1 ? std::atoi(args[1].c_str()) : 1;
                                const auto began = std::chrono::steady_clock::now();
                                for (int k = 0; k < count; ++k)
                                {
                                    const float angle = Random01() * glm::two_pi<float>();
                                    const glm::vec3 at = corpse.at + glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) * (0.45f * Random01());
                                    MarkBite(corpse, at);
                                    SendBite(corpse, at);
                                }
                                m_app->GetConsole().Print(fmt::format("{} bites in it now, {:.1f} ms each", corpse.marks.size(),
                                                                      std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count() /
                                                                          static_cast<float>(std::max(count, 1))));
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
        "ai_brain", "Show or hide the creature brain inspector, or open it at a tab: ai_brain [now|thinking|senses|memory|body|timeline]",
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
            // What a strider's feet stand on
            if (m_facility.Built() && !m_giant->Feet().empty())
            {
                const std::vector<glm::vec3> feet = m_giant->Feet();
                const std::vector<bool> stepping = m_giant->Stepping();
                std::string stands = "feet over what is under them:";
                for (size_t k = 0; k < feet.size(); ++k)
                {
                    const RayHit under = m_app->GetPhysics().RayCastStatic(feet[k] + glm::vec3(0.0f, 1.5f, 0.0f), {0.0f, -1.0f, 0.0f}, 200.0f);
                    char text[48];
                    std::snprintf(text, sizeof(text), " %.1f%s", under ? feet[k].y - under.position.y : 0.0f, stepping[k] ? " (stepping)" : "");
                    stands += text;
                }
                m_app->GetConsole().Print(stands);
            }
        },
        "giant_mind");
    console.RegisterCommand("ai_learned", "Everything the creatures have learnt about you: what works, what you do, whose voices they have",
                            [this](const std::vector<std::string>&) { PrintLearned(); });
    console.RegisterCommand("ai_hear", "Have the creatures hear a recording as if you had said it: ai_hear <sound under Assets/Audio, such as Creature/call/call_1>",
                            [this](const std::vector<std::string>& args)
                            {
                                SoundData said;
                                std::string error;
                                std::vector<char> bytes;
                                if (args.size() > 1)
                                {
                                    std::ifstream in(Paths::AssetsRoot() / ("Audio/" + args[1] + ".wav"), std::ios::binary);
                                    bytes.assign(std::istreambuf_iterator<char>(in), {});
                                }
                                if (bytes.empty() || !LoadWav(bytes.data(), bytes.size(), said, error) || said.samples.empty())
                                {
                                    m_app->GetConsole().PrintError("Usage: ai_hear <sound under Assets/Audio> (a wav, without the .wav)");
                                    return;
                                }
                                if (!m_voiceCodec.Ready() && !m_voiceCodec.Init(VoiceCodec::Settings{}))
                                {
                                    return;
                                }
                                std::vector<float> frame(m_voiceCodec.FrameSamples());
                                std::vector<uint8_t> packet;
                                const float step = static_cast<float>(said.sampleRate) / 48000.0f;
                                const size_t frames = static_cast<size_t>(static_cast<float>(said.samples.size()) / step) / frame.size();
                                const glm::vec3 mouth = m_player.State().position;
                                for (size_t f = 0; f < std::max<size_t>(frames, VoiceMemory::kShortest + 5); ++f)
                                {
                                    for (size_t i = 0; i < frame.size(); ++i)
                                    {
                                        frame[i] = said.samples[static_cast<size_t>(static_cast<float>(f * frame.size() + i) * step) % said.samples.size()] * 0.9f;
                                    }
                                    if (m_voiceCodec.Encode(frame.data(), frame.size(), packet))
                                    {
                                        OverhearVoice(LocalPlayerId(), packet, mouth, 0.5f);
                                    }
                                }
                                m_voiceMemory.Finish(LocalPlayerId());
                                PrintLearned();
                            });
    console.RegisterCommand("ai_say", "Have the creature nearest you say something back that it has heard: ai_say",
                            [this](const std::vector<std::string>&)
                            {
                                const Creature* nearest = nullptr;
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    if (creature->Alive() && (nearest == nullptr || glm::distance(creature->Position(), m_player.State().position) < glm::distance(nearest->Position(), m_player.State().position)))
                                    {
                                        nearest = creature.get();
                                    }
                                }
                                if (nearest == nullptr || !m_voiceMemory.Has(LocalPlayerId()))
                                {
                                    m_app->GetConsole().PrintError(nearest == nullptr ? "No creature about." : "They have heard nothing of yours yet. Talk near one, or ai_hear.");
                                    return;
                                }
                                m_voiceMemory.Finish(LocalPlayerId());
                                StartMimicry(*nearest, LocalPlayerId());
                            });
    console.RegisterCommand(
        "creature_do",
        "Make the creature nearest you (or number n) do something now, at you: creature_do <hunt|attack|stalk|ambush|flank|lure|retreat|search|"
        "observe|avoid|warn|playdead|investigate|feed|darken|bait|roam|sleep> [n] [seconds]",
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
            for (int b = 0; b <= static_cast<int>(Behavior::Bait); ++b)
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
        "giant_do", "Make the giant here do something now, at you: giant_do <roam|notice|approach|hunt|strike|linger|surface>",
        [this](const std::vector<std::string>& args)
        {
            if (!m_giant || args.size() < 2)
            {
                m_app->GetConsole().PrintError("Usage: giant_do <roam|notice|approach|hunt|strike|linger> (and a giant: spawn_creature giant|leviathan)");
                return;
            }
            if (args[1] == "surface")
            {
                m_giant->Force(Giant::Mode::Roam, LocalPlayerId(), m_player.State().position, m_creatureClock);
                m_giant->Surface(m_creatureClock);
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
        "giant_do <roam|notice|approach|hunt|strike|linger|surface>");
    console.SetCompleter("creature_do", [](size_t argument)
                         {
                             return argument == 1 ? std::vector<std::string>{"hunt", "attack", "stalk", "ambush", "flank", "lure", "retreat", "search", "observe", "avoid",
                                                                             "warn", "playdead", "investigate", "feed", "roam", "sleep"}
                                                  : std::vector<std::string>{};
                         });
    console.SetCompleter("giant_do", [](size_t argument)
                         { return argument == 1 ? std::vector<std::string>{"roam", "notice", "approach", "hunt", "strike", "linger", "surface"} : std::vector<std::string>{}; });
    console.RegisterCommand("giant_lamp", "Hold a strider's searchlights on or off: giant_lamp <on|off|auto> (it is given one if it has none), or have it flash them: giant_lamp <1 to 6>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_giant || args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("Usage: giant_lamp <on|off|auto|1 to 6> (and a strider: spawn_creature giant)");
                                    return;
                                }
                                if (const int flashes = std::atoi(args[1].c_str()); flashes > 0)
                                {
                                    m_giant->Signal(std::min(flashes, 6), m_creatureClock);
                                    return;
                                }
                                if (args[1] == "on")
                                {
                                    m_giant->SetSearches(true);
                                }
                                m_giant->HoldLamp(args[1] == "on" ? 1 : args[1] == "off" ? 0 : -1);
                            });
    console.SetCompleter("giant_lamp", [](size_t argument) { return argument == 1 ? std::vector<std::string>{"on", "off", "auto"} : std::vector<std::string>{}; });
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
        "giant_view", "Put the fly camera by the giant's head, looking at it: giant_view [side|front|quarter|above|below|strand] [metres]",
        [this](const std::vector<std::string>& args)
        {
            if (!m_giant)
            {
                m_app->GetConsole().Print("No giant here.");
                return;
            }
            const std::string where = args.size() >= 2 ? args[1] : "side";
            const float metres = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : m_giant->Size() * 0.12f;
            const std::vector<glm::vec3> strands = m_giant->StrandPoints();
            const size_t links = strands.size() / std::max<size_t>(m_giant->StrandCount(), 1);
            const glm::vec3 head = where == "strand" && links > 2 ? strands[links - 2] : where == "lamp" ? m_giant->LampAt() : where == "foot" && !m_giant->Feet().empty() ? m_giant->Feet().front() + glm::vec3(0.0f, m_giant->Size() * 0.02f, 0.0f) : m_giant->Head();
            glm::vec3 ahead = m_giant->HeadForward();
            // Level, whichever way its head points
            ahead = glm::length(glm::vec2(ahead.x, ahead.z)) > 0.2f ? glm::normalize(glm::vec3(ahead.x, 0.0f, ahead.z)) : glm::vec3(-std::sin(m_giant->Yaw()), 0.0f, -std::cos(m_giant->Yaw()));
            const glm::vec3 side{-ahead.z, 0.0f, ahead.x};
            const glm::vec3 pointing3 = m_giant->HeadForward();
            const glm::vec3 side3 = glm::normalize(glm::cross(pointing3, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-4f));
            const glm::vec3 offset = where == "mouth" ? ahead + side * 0.25f + glm::vec3(0.0f, -0.45f, 0.0f) : where == "quarter" ? side3 + pointing3 * 0.9f + glm::vec3(0.0f, 0.25f, 0.0f) : where == "front" ? ahead + glm::vec3(0.0f, 0.15f, 0.0f) : where == "above" ? glm::vec3(0.0f, 1.0f, 0.0f) + ahead * 0.3f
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
        "giant_view [side|front|quarter|above|below|strand] [metres]");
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

void PredationGame::RequestNavHere()
{
    if (m_navPlace != NavPlace())
    {
        RequestNavRebuild();
    }
}

void PredationGame::RequestNavRebuild()
{
    m_navPlace = NavPlace();
    if (m_navRebuilding)
    {
        // One at a time, and another straight after
        m_navRebuildAgain = true;
        return;
    }
    // The level's shape as it is now, taken here
    std::vector<glm::vec3> triangles = NavTriangles();
    std::vector<NavMesh::Link> links = NavLinks();
    m_navSpare = std::make_unique<NavMesh>();
    m_navRebuilding = true;
    NavMesh* spare = m_navSpare.get();
    m_navRebuild = std::async(std::launch::async,
                              [spare, triangles = std::move(triangles), links = std::move(links)]()
                              {
                                  const Background background;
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
        // Put in place between ticks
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
    // The ground mapped
    for (const std::string& line : std::exchange(m_spawnsWaiting, {}))
    {
        m_app->GetConsole().Execute(line);
    }
}

// Held, dragged and wrapped up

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
    // Dragged along the floor in front of it, by the jaws or the hands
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
        // One at a time, and not somebody who has just got free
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
        ShareSound("Creature/grab", creature.Eye(), 0.6f);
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
    // A few seconds where nothing can take them again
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
        // Struggling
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
            // Heard, now and then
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
        // Held, it bites
        if (m_creatureClock >= grip.nextBiteAt && !cv_debugGod.Get())
        {
            const bool mauling = creature->Brain().Mauling();
            const float damage = creature->Capabilities().strikeDamage * creature->Toughness() * (mauling ? 0.7f : 0.3f);
            ApplyPlayerDamage(player, damage, kNoKiller, creature->Forward(), "creature");
            ShareSound("Creature/bite", creature->Eye(), 0.9f);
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
    // Nor an airlock's already cycling
    if (found == nullptr || found->IsOpen() || found->locked || found->openIn >= 0.0f)
    {
        return;
    }
    // Through the same door as a player opening it
    PerformInteraction(InteractionKind::Door, door, kNoKiller);
}

void PredationGame::BashDoor(int door, const Creature& creature)
{
    WorldObjects::Door* found = m_world.GetDoor(door);
    if (found == nullptr)
    {
        return;
    }
    // Never an airlock's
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
    // Heard by everybody, as it is heard through the building
    ShareSound("World/door_bash", found->hinge + glm::vec3(0.0f, 1.0f, 0.0f), 1.0f);
    MakeNoise(NoiseKind::Door, found->hinge, NoiseReach::kDoor * 1.8f, kNoKiller);
    // Heavier things break it sooner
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
