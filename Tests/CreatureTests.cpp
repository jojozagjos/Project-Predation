#include "Engine/Navigation/NavMesh.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Scene.h"
#include "Game/Creature/SpawnWords.h"
#include "Game/Creature/Creature.h"
#include "Game/Creature/Giant.h"
#include "Game/World/TestMap.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <set>

using namespace pred;
using namespace pred::TestMapSpec;

// The creature on the real test map, brain and body together
namespace
{
// A hunter from this seed, whatever temperament the seed itself would give it
CreatureTraits Hunter(uint32_t seed)
{
    CreatureTraits traits = CreatureTraits::FromSeed(seed);
    traits.temperament = Temperament::Predator;
    return traits;
}

struct CreatureHarness
{
    PhysicsWorld physics;
    Scene scene;
    MeshLibrary meshes;
    NavMesh nav;
    std::unique_ptr<Creature> creature;
    float time = 0.0f;

    explicit CreatureHarness(uint32_t seed = 7, glm::vec3 spawn = {0.0f, 0.0f, 0.0f}, float yaw = 0.0f)
        : CreatureHarness(Hunter(seed), spawn, yaw)
    {
    }
    explicit CreatureHarness(const CreatureTraits& traits, glm::vec3 spawn = {0.0f, 0.0f, 0.0f}, float yaw = 0.0f)
    {
        PhysicsWorld::Settings settings;
        settings.workerThreads = 1;
        REQUIRE(physics.Init(settings));
        meshes.SetHeadless(true);
        BuildTestMap(scene, meshes, &physics);
        REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}));
        creature = std::make_unique<Creature>(scene, meshes, physics, &nav, traits, spawn);
        creature->SetShownState(creature->Position(), yaw, 0.0f, 0.0f, true);
    }

    // The same question the game answers
    bool Clear(const glm::vec3& from, const glm::vec3& to) const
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
            const RayHit hit = physics.RayCast(start, direction, left, creature->Body());
            if (!hit)
            {
                return true;
            }
            const bool creatureBody = creature->Owns(hit.body) ||
                                      std::any_of(seeThrough.begin(), seeThrough.end(),
                                                  [&](const Creature* other) { return other->Owns(hit.body); });
            if (!creatureBody)
            {
                return false;
            }
            const float past = hit.distance + 0.05f;
            start += direction * past;
            left -= past;
        }
        return true;
    }
    // Other creatures, whose bodies sight passes through, as its own
    std::vector<const Creature*> seeThrough;

    CreatureSenses Senses(const std::vector<SensedPlayer>& players, const std::vector<Noise>& noises = {})
    {
        CreatureSenses senses;
        senses.players = players;
        senses.noises = noises;
        senses.clearLine = [this](const glm::vec3& a, const glm::vec3& b) { return Clear(a, b); };
        senses.hidingPlaces = places;
        senses.bodies = bodies;
        senses.trail = trail;
        return senses;
    }

    // Lockers, as the game describes them
    std::vector<HidingPlace> places;
    std::vector<BodySense> bodies;
    std::function<bool(int, const glm::vec3&, float, glm::vec3&, float&)> trail;

    // Runs for a while at the game's tick
    template <typename Watch>
    void Run(float seconds, const std::vector<SensedPlayer>& players, std::vector<Noise> noises,
             Watch&& watch)
    {
        constexpr float dt = 1.0f / 60.0f;
        for (float t = 0.0f; t < seconds; t += dt)
        {
            time += dt;
            creature->Update(Senses(players, noises), time, dt);
            noises.clear();
            watch(*creature);
        }
    }
    void Run(float seconds, const std::vector<SensedPlayer>& players, std::vector<Noise> noises = {})
    {
        Run(seconds, players, std::move(noises), [](const Creature&) {});
    }

    template <typename Players, typename Watch>
    void RunLive(float seconds, Players&& players, Watch&& watch)
    {
        constexpr float dt = 1.0f / 60.0f;
        for (float t = 0.0f; t < seconds; t += dt)
        {
            time += dt;
            creature->Update(Senses(players(*creature)), time, dt);
            watch(*creature);
        }
    }

    const CreatureBrain::Track* TrackOf(int id) const
    {
        for (const CreatureBrain::Track& track : creature->Brain().Tracks())
        {
            if (track.id == id)
            {
                return &track;
            }
        }
        return nullptr;
    }
};

// Damage as a share of what this creature can take, after its plates
float Share(const Creature& creature, float oldAmount)
{
    return oldAmount / 160.0f * creature.MaxHealth() / std::max(1.0f - creature.Capabilities().armour, 0.1f);
}

SensedPlayer Somebody(int id, const glm::vec3& feet, float height = 1.8f, float light = 1.0f)
{
    SensedPlayer player;
    player.id = id;
    player.name = "player" + std::to_string(id);
    player.feet = feet;
    player.height = height;
    player.light = light;
    return player;
}

// A place in open ground with a clear view a given distance ahead of a creature facing -Z
bool OpenView(CreatureHarness& harness, float distance, glm::vec3& creatureAt, glm::vec3& playerAt)
{
    for (float x = -6.0f; x <= 6.0f; x += 1.5f)
    {
        for (float z = 6.0f; z >= -2.0f; z -= 1.0f)
        {
            glm::vec3 start;
            glm::vec3 end;
            if (!harness.nav.NearestPoint({x, 0.0f, z}, 0.5f, start) ||
                !harness.nav.NearestPoint({x, 0.0f, z - distance}, 0.5f, end))
            {
                continue;
            }
            if (std::abs(end.z - (z - distance)) > 0.3f || std::abs(start.y - end.y) > 0.1f)
            {
                continue;
            }
            harness.creature->SetShownState(start, 0.0f, 0.0f, 0.0f, true);
            bool clear = true;
            for (const float at : {0.3f, 0.6f, 0.92f})
            {
                clear = clear && harness.Clear(harness.creature->Eye(), end + glm::vec3(0.0f, 1.8f * at, 0.0f));
            }
            if (clear && harness.nav.StraightWalk(start, end))
            {
                creatureAt = start;
                playerAt = end;
                return true;
            }
        }
    }
    return false;
}

} // namespace

TEST_CASE("A creature's temperament comes from its seed", "[creature]")
{
    const CreatureTraits a = CreatureTraits::FromSeed(42);
    const CreatureTraits b = CreatureTraits::FromSeed(42);
    CHECK(a.aggression == b.aggression);
    CHECK(a.fear == b.fear);
    CHECK(a.curiosity == b.curiosity);
    CHECK(a.persistence == b.persistence);
    CHECK(a.perception == b.perception);
    CHECK(a.runSpeed == b.runSpeed);

    // Different seeds are different animals
    const CreatureTraits c = CreatureTraits::FromSeed(43);
    CHECK((c.aggression != a.aggression || c.fear != a.fear || c.curiosity != a.curiosity));

    // Every trait inside its range, across a spread of seeds
    for (uint32_t seed = 0; seed < 200; ++seed)
    {
        const CreatureTraits t = CreatureTraits::FromSeed(seed);
        CHECK(t.aggression >= 0.25f);
        CHECK(t.aggression <= 0.95f);
        CHECK(t.runSpeed >= 4.4f);
        CHECK(t.runSpeed <= 6.0f);
    }
}

TEST_CASE("A glimpse is not a sighting; a steady look is", "[creature][senses]")
{
    CreatureHarness harness;
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 8.0f, at, player));
    const std::vector<SensedPlayer> players{Somebody(1, player)};

    harness.Run(0.15f, players);
    const CreatureBrain::Track* track = harness.TrackOf(1);
    REQUIRE(track != nullptr);
    INFO("exposure after a glimpse " << track->exposure);
    CHECK_FALSE(track->visible);
    CHECK(track->exposure > 0.0f);

    harness.Run(1.5f, players);
    track = harness.TrackOf(1);
    INFO("exposure after a steady look " << track->exposure);
    CHECK(track->visible);
    // Hunting them, or already on them
    const Behavior now = harness.creature->Brain().Current();
    CHECK((now == Behavior::Hunt || now == Behavior::Attack));
}

TEST_CASE("It does not see through walls", "[creature][senses]")
{
    const glm::vec3 inside{kDarkRoomX, 0.06f, kDarkRoomZ};
    CreatureHarness harness(7, inside, glm::radians(-90.0f)); // yaw -90: facing -X, the back wall
    const glm::vec3 behindWall{kDarkRoomX - kDarkRoomWidth * 0.5f - 3.0f, 0.0f, kDarkRoomZ};
    REQUIRE_FALSE(harness.Clear(harness.creature->Eye(), behindWall + glm::vec3(0.0f, 1.1f, 0.0f)));

    harness.Run(3.0f, {Somebody(1, behindWall)});
    const CreatureBrain::Track* track = harness.TrackOf(1);
    REQUIRE(track != nullptr);
    CHECK_FALSE(track->visible);
    CHECK(track->exposure == 0.0f);
}

TEST_CASE("Crouched in the dark is harder to see than standing in the light", "[creature][senses]")
{
    float lit = 0.0f;
    float dim = 0.0f;
    for (const bool dark : {false, true})
    {
        CreatureHarness harness;
        glm::vec3 at;
        glm::vec3 player;
        REQUIRE(OpenView(harness, 10.0f, at, player));
        harness.Run(0.2f, {Somebody(1, player, dark ? 1.1f : 1.8f, dark ? 0.15f : 1.0f)});
        (dark ? dim : lit) = harness.TrackOf(1)->exposure;
    }
    INFO("exposure after 0.2 s: standing in the light " << lit << ", crouched in the dark " << dim);
    CHECK(dim < lit * 0.25f);
}

TEST_CASE("Lying low in the dark a few metres in front of it is harder to see, not invisible", "[creature][senses]")
{
    CreatureHarness harness;
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 6.0f, at, player));
    // Prone in a dark duct, near enough to touch in a few strides
    harness.Run(4.0f, {Somebody(1, player, 0.45f, 0.05f)});
    INFO("exposure " << harness.TrackOf(1)->exposure << "; " << harness.TrackOf(1)->sight.verdict);
    CHECK(harness.TrackOf(1)->exposure >= 1.0f);
}

TEST_CASE("Standing right behind one, out of its view, is felt", "[creature][senses]")
{
    CreatureHarness harness;
    glm::vec3 at;
    glm::vec3 ahead;
    REQUIRE(OpenView(harness, 6.0f, at, ahead));
    // Behind it, two and a half metres back
    glm::vec3 behind;
    REQUIRE(harness.nav.NearestPoint(at + glm::vec3(0.0f, 0.0f, 2.5f), 0.8f, behind));
    harness.Run(3.0f, {Somebody(1, behind, 1.8f, 0.1f)});
    INFO("exposure " << harness.TrackOf(1)->exposure << "; " << harness.TrackOf(1)->sight.verdict);
    CHECK(harness.TrackOf(1)->exposure >= 1.0f);
}

TEST_CASE("Somebody it can see stays seen through a moment behind something", "[creature][senses]")
{
    CreatureHarness harness;
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 10.0f, at, player));
    harness.Run(1.5f, {Somebody(1, player)});
    REQUIRE(harness.TrackOf(1)->visible);
    // A pillar between them for a third of a second
    bool lost = false;
    constexpr float dt = 1.0f / 60.0f;
    for (float t = 0.0f; t < 0.33f; t += dt)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({Somebody(1, player)});
        senses.clearLine = [](const glm::vec3&, const glm::vec3&) { return false; };
        harness.creature->Update(senses, harness.time, dt);
        lost = lost || !harness.TrackOf(1)->visible;
    }
    CHECK_FALSE(lost);
    // For long enough, it is gone
    for (float t = 0.0f; t < 1.5f; t += dt)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({Somebody(1, player)});
        senses.clearLine = [](const glm::vec3&, const glm::vec3&) { return false; };
        harness.creature->Update(senses, harness.time, dt);
    }
    CHECK_FALSE(harness.TrackOf(1)->visible);
}

TEST_CASE("A gunshot draws it to look", "[creature][hearing]")
{
    // Across temperaments
    const uint32_t seed = GENERATE(1u, 5u, 7u, 23u, 42u, 99u);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    const glm::vec3 start = harness.creature->Position();
    // Somewhere it cannot see, far enough that it has to walk
    Noise shot;
    shot.kind = NoiseKind::Gunshot;
    shot.reach = NoiseReach::kGunshot;
    shot.position = {kDarkRoomX, 0.5f, kDarkRoomZ};
    const float before = glm::distance(start, shot.position);

    harness.Run(0.3f, {}, {shot});
    std::string mind;
    for (const CreatureBrain::TimelineEntry& entry : harness.creature->Brain().Timeline())
    {
        mind += "\n  " + std::to_string(entry.time).substr(0, 5) + "  " + entry.what;
    }
    for (const CreatureBrain::Option& option : harness.creature->Brain().Options())
    {
        mind += "\n  option " + option.label + " " + std::to_string(option.score).substr(0, 5);
    }
    INFO("its mind:" << mind);
    const Behavior doing = harness.creature->Brain().Current();
    CHECK((doing == Behavior::Investigate || doing == Behavior::Flank));
    CHECK_FALSE(harness.creature->Brain().Interest().resolved);

    harness.Run(5.0f, {});
    const float after = glm::distance(harness.creature->Position(), shot.position);
    INFO("from " << before << " m to " << after << " m away from the shot");
    CHECK(after < before - 4.0f);
}

TEST_CASE("Shot in the back, it goes for the shooter rather than the sound", "[creature][hearing]")
{
    // What happened the first time it was shot in the game
    const uint32_t seed = GENERATE(1u, 5u, 7u, 23u, 42u, 99u);
    const bool missedFirst = GENERATE(false, true);
    INFO("seed " << seed << ": " << Hunter(seed).Describe()
                 << (missedFirst ? ", first round missed" : ""));
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 8.0f, at, player));
    // Turned round, so the shooter is behind it and it has not seen them
    harness.creature->SetShownState(at, glm::pi<float>(), 0.0f, 0.0f, true);
    const std::vector<SensedPlayer> players{Somebody(1, player)};
    harness.Run(0.3f, players);
    REQUIRE(harness.TrackOf(1)->exposure == 0.0f);

    const glm::vec3 muzzle = player + glm::vec3(0.0f, 1.5f, 0.0f);
    Noise shot;
    shot.kind = NoiseKind::Gunshot;
    shot.reach = NoiseReach::kGunshot;
    shot.position = muzzle;
    shot.player = 1;
    if (missedFirst)
    {
        harness.Run(0.25f, players, {shot});
    }
    harness.creature->TakeDamage(Share(*harness.creature, 21.0f), 1, muzzle, harness.time);

    // Given a decision's worth of time to change its mind
    const float hitAt = harness.time;
    bool investigated = false;
    harness.Run(1.0f, players, {shot},
                [&](const Creature& creature)
                {
                    investigated = investigated || (harness.time > hitAt + 0.25f &&
                                                    creature.Brain().Current() == Behavior::Investigate);
                });
    std::string mind;
    for (const CreatureBrain::TimelineEntry& entry : harness.creature->Brain().Timeline())
    {
        mind += "\n  " + std::to_string(entry.time).substr(0, 5) + "  " + entry.what;
    }
    INFO("its mind:" << mind);
    CHECK_FALSE(investigated);
    const Behavior now = harness.creature->Brain().Current();
    CHECK((now == Behavior::Hunt || now == Behavior::Attack || now == Behavior::Retreat));
}

namespace
{
std::string MindOf(const Creature& creature);
}

TEST_CASE("It hunts somebody it sees and strikes when it reaches them", "[creature][attack]")
{
    const uint32_t seed = GENERATE(1u, 5u, 11u, 23u, 42u, 99u);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 7.0f, at, player));
    const std::vector<SensedPlayer> players{Somebody(1, player)};

    bool hunted = false;
    bool attacked = false;
    bool struck = false;
    float closest = 1.0e9f;
    harness.Run(10.0f, players, {},
                [&](const Creature& creature)
                {
                    hunted = hunted || creature.Brain().Current() == Behavior::Hunt || creature.Brain().Creeping();
                    attacked = attacked || creature.Brain().Current() == Behavior::Attack;
                    struck = struck || creature.Brain().Intent().strikeTarget == 1;
                    closest = std::min(closest, glm::distance(creature.Position(), player));
                });
    INFO("got within " << closest << " m; its mind:" << MindOf(*harness.creature));
    CHECK(hunted);
    CHECK(attacked);
    CHECK(struck);
    // Within its own reach, which its neck and head decide
    CHECK(closest < harness.creature->Capabilities().strikeReach + 0.2f);
}

TEST_CASE("Badly hurt, it gets away from whoever hurt it", "[creature][retreat]")
{
    // A timid one, so a few hits are enough
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 500; ++candidate)
    {
        if (Hunter(candidate).fear > 0.75f)
        {
            seed = candidate;
            break;
        }
    }
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 9.0f, at, player));
    const std::vector<SensedPlayer> players{Somebody(1, player)};

    // It sees them, then they shoot it three times
    harness.Run(1.0f, players);
    for (int i = 0; i < 3; ++i)
    {
        harness.creature->TakeDamage(Share(*harness.creature, 30.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
        harness.Run(0.2f, players);
    }
    const float before = glm::distance(harness.creature->Position(), player);

    bool retreated = false;
    harness.Run(6.0f, players, {},
                [&](const Creature& creature)
                { retreated = retreated || creature.Brain().Current() == Behavior::Retreat; });
    const float after = glm::distance(harness.creature->Position(), player);
    INFO("fear " << harness.creature->Brain().Feelings().fear << ", from " << before << " m to " << after
                 << " m from the shooter; its mind:" << MindOf(*harness.creature));
    CHECK(retreated);
    CHECK(after > before + 5.0f);

    // Every change of mind is on the timeline with its reason
    bool logged = false;
    for (const CreatureBrain::TimelineEntry& entry : harness.creature->Brain().Timeline())
    {
        logged = logged || entry.what.find("-> Retreat") != std::string::npos || entry.what.find("-> out of their fire") != std::string::npos ||
                 entry.what.find("-> shot; bolts") != std::string::npos;
    }
    CHECK(logged);
}

TEST_CASE("A creature shown from the host's state keeps up smoothly, and dies there too", "[creature][net]")
{
    CreatureTraits bold = Hunter(5);
    bold.stealth = 0.05f;
    bold.fear = 0.1f;
    bold.aggression = 0.9f;
    CreatureHarness harness(bold);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 12.0f, at, player));
    Creature shown(harness.scene, harness.meshes, harness.physics, &harness.nav, Hunter(5), at);
    harness.seeThrough.push_back(&shown);
    const std::vector<SensedPlayer> players{Somebody(1, player)};
    harness.Run(0.1f, players, {});
    harness.creature->Brain().OnDamaged(1.0f, 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);

    constexpr float dt = 1.0f / 60.0f;
    int tick = 0;
    float furthestBehind = 0.0f;
    float biggestStep = 0.0f;
    float fastest = 0.0f;
    glm::vec3 last = shown.Position();
    const auto follow = [&](const Creature& host)
    {
        if (tick++ % 2 == 0)
        {
            shown.Receive(host.Position(), host.Yaw(), host.Speed(), host.Brain().Intent().windup,
                          host.Health() / host.MaxHealth(), host.Alive());
        }
        shown.FollowReceived(dt);
        shown.UpdateVisual(dt);
        fastest = std::max(fastest, host.Speed());
        if (tick > 30)
        {
            furthestBehind = std::max(furthestBehind, glm::distance(shown.Position(), host.Position()));
            biggestStep = std::max(biggestStep, glm::distance(shown.Position(), last));
        }
        last = shown.Position();
    };
    harness.Run(3.0f, players, {}, follow);

    INFO("host creature up to " << fastest << " m/s; the copy was at most " << furthestBehind
                                << " m off and moved at most " << biggestStep << " m in a frame");
    INFO("its mind:" << MindOf(*harness.creature));
    REQUIRE(fastest > 3.0f); // it did run, or this proves nothing
    // Close enough that a round aimed at the copy hits the host's creature
    CHECK(furthestBehind < 0.4f);
    CHECK(biggestStep < fastest * dt * 1.6f);

    // Killed on the host, and the copy goes down with it
    harness.creature->TakeDamage(Share(*harness.creature, 1000.0f), 1, player, harness.time);
    harness.Run(1.0f, players, {}, follow);
    CHECK_FALSE(shown.Alive());
    CHECK(shown.Health() == 0.0f);
}

namespace
{
// The first seed whose temperament passes a test
template <typename Want>
uint32_t SeedWhere(Want&& want)
{
    for (uint32_t seed = 1; seed < 5000; ++seed)
    {
        if (want(Hunter(seed)) && CreatureAnatomy::FromSeed(seed).eyes > 0)
        {
            return seed;
        }
    }
    return 0;
}

// Somebody standing at `feet` and looking at `at`
SensedPlayer Watching(int id, const glm::vec3& feet, const glm::vec3& at)
{
    SensedPlayer player = Somebody(id, feet);
    const glm::vec3 eye = feet + glm::vec3(0.0f, 1.67f, 0.0f);
    player.forward = glm::normalize(at + glm::vec3(0.0f, 0.7f, 0.0f) - eye);
    return player;
}

std::string MindOf(const Creature& creature)
{
    std::string mind;
    for (const CreatureBrain::TimelineEntry& entry : creature.Brain().Timeline())
    {
        mind += "\n  " + std::to_string(entry.time).substr(0, 5) + "  " + entry.what;
    }
    for (const CreatureBrain::Option& option : creature.Brain().Options())
    {
        mind += "\n  option " + option.label + " " + std::to_string(option.score).substr(0, 5);
    }
    int hidden = 0;
    for (const CreatureBrain::CoverCandidate& candidate : creature.Brain().Cover())
    {
        hidden += candidate.hidden ? 1 : 0;
    }
    mind += "\n  cover weighed: " + std::to_string(creature.Brain().Cover().size()) + ", of which hidden " +
            std::to_string(hidden);
    mind += "\n  goal: " + creature.Brain().CurrentGoal();
    if (creature.Brain().HasCoverPoint())
    {
        const glm::vec3 point = creature.Brain().CoverPoint();
        mind += "\n  cover point " + std::to_string(point.x) + ", " + std::to_string(point.z) + ", " +
                std::to_string(glm::distance(point, creature.Position())) + " m away; at " +
                std::to_string(creature.Position().x) + ", " + std::to_string(creature.Position().z);
    }
    return mind;
}

// Cunning beating timid by a clear margin is what makes lying still win over running
uint32_t CunningSeed()
{
    return SeedWhere(
        [](const CreatureTraits& t)
        {
            const float cunning = 0.3f + 0.45f * t.stealth + 0.45f * t.patience;
            const float timid = 0.6f + 0.6f * t.fear;
            return cunning > timid + 0.15f && t.aggression > 0.5f;
        });
}

} // namespace

TEST_CASE("A round past it is known for what it is: whose, and roughly where from", "[creature][hearing]")
{
    const uint32_t seed = GENERATE(1u, 5u, 7u, 23u, 42u, 99u);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 8.0f, at, player));
    harness.creature->SetShownState(at, glm::pi<float>(), 0.0f, 0.0f, true);
    const std::vector<SensedPlayer> players{Somebody(1, player)};
    harness.Run(0.3f, players);
    REQUIRE(harness.TrackOf(1)->exposure == 0.0f);
    REQUIRE_FALSE(harness.creature->Brain().Sees(1));

    const glm::vec3 muzzle = player + glm::vec3(0.0f, 1.5f, 0.0f);
    harness.creature->Brain().OnShotPast(1, muzzle, harness.time);
    const CreatureBrain::Track* track = harness.TrackOf(1);
    REQUIRE(track != nullptr);
    CHECK(track->confidence >= 0.7f);
    CHECK(glm::distance(glm::vec2(track->lastKnown.x, track->lastKnown.z), glm::vec2(muzzle.x, muzzle.z)) < 3.0f);
    // Not carrying on as if nothing had happened
    harness.Run(0.5f, players);
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(harness.creature->Brain().Current() != Behavior::Roam);
    CHECK(harness.creature->Brain().Current() != Behavior::Feed);
}

TEST_CASE("A suppressed shot across the site goes unheard, and a near one is only roughly placed", "[creature][hearing]")
{
    const uint32_t seed = GENERATE(1u, 5u, 23u, 99u);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    const auto quiet = [](const glm::vec3& at)
    {
        Noise shot;
        shot.kind = NoiseKind::Gunshot;
        shot.reach = NoiseReach::kGunshot * 0.15f;
        shot.position = at;
        shot.muffled = true;
        return shot;
    };
    CreatureHarness far(seed);
    const glm::vec3 start = far.creature->Position();
    far.Run(0.5f, {}, {quiet(start + glm::vec3(60.0f, 0.5f, 0.0f))});
    CHECK(far.creature->Brain().Interest().resolved);

    CreatureHarness near(seed);
    near.Run(0.3f, {}, {quiet(start + glm::vec3(4.0f, 0.5f, 0.0f))});
    CHECK_FALSE(near.creature->Brain().Interest().resolved);
}

TEST_CASE("Only the first shot at something that has not found you is one it never saw coming", "[creature][hearing]")
{
    CreatureHarness unknowing(5);
    unknowing.Run(0.5f, {});
    CHECK(unknowing.creature->Brain().Unaware(1));
    unknowing.creature->TakeDamage(1.0f, 1, unknowing.creature->Position() + glm::vec3(12.0f, 1.0f, 0.0f), unknowing.time);
    CHECK_FALSE(unknowing.creature->Brain().Unaware(1));

    CreatureHarness watching(5);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(watching, 6.0f, at, player));
    watching.Run(2.0f, {Somebody(1, player)});
    CHECK_FALSE(watching.creature->Brain().Unaware(1));
}

TEST_CASE("Dead is dead: its mind stops, and a strike it was winding up never lands", "[creature][death]")
{
    CreatureHarness harness(5);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 1.8f, at, player));
    const std::vector<SensedPlayer> players{Somebody(1, player)};

    // Until it is part way through a wind-up
    bool windingUp = false;
    for (int i = 0; i < 600 && !windingUp; ++i)
    {
        harness.Run(1.0f / 60.0f, players);
        windingUp = harness.creature->Brain().Intent().windup > 0.3f;
    }
    REQUIRE(windingUp);

    harness.creature->TakeDamage(Share(*harness.creature, 1000.0f), 1, player, harness.time);
    REQUIRE_FALSE(harness.creature->Alive());
    CHECK(harness.creature->Brain().Dead());
    const size_t timeline = harness.creature->Brain().Timeline().size();
    const glm::vec3 where = harness.creature->Position();
    const Behavior doing = harness.creature->Brain().Current();

    bool struck = false;
    bool moved = false;
    Noise shot;
    shot.kind = NoiseKind::Gunshot;
    shot.reach = NoiseReach::kGunshot;
    shot.position = player;
    shot.player = 1;
    harness.Run(3.0f, players, {shot},
                [&](const Creature& creature)
                {
                    struck = struck || creature.Brain().Intent().strikeTarget >= 0;
                    moved = moved || creature.Brain().Intent().move;
                });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK_FALSE(struck);
    CHECK_FALSE(moved);
    CHECK(harness.creature->Brain().Timeline().size() == timeline);
    CHECK(harness.creature->Brain().Current() == doing);
    CHECK(glm::distance(harness.creature->Position(), where) < 1e-4f);
    CHECK(harness.creature->Down());
}

TEST_CASE("A stealthy creature being watched stalks from cover, and comes when they look away",
          "[creature][stalk]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth > 0.85f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));

    // Somebody standing in the open looking straight at it
    bool charged = false;
    bool stalked = false;
    harness.RunLive(8.0f, [&](const Creature& c) { return std::vector<SensedPlayer>{Watching(1, player, c.Position())}; },
                [&](const Creature& creature)
                {
                    const Behavior now = creature.Brain().Current();
                    charged = charged || now == Behavior::Hunt || now == Behavior::Attack;
                    stalked = stalked || now == Behavior::Stalk;
                });
    const glm::vec3 eye = player + glm::vec3(0.0f, 1.67f, 0.0f);
    const bool inTheirSight =
        harness.Clear(eye, harness.creature->Position() + glm::vec3(0.0f, harness.creature->Brain().Traits().bodyMiddle, 0.0f));
    INFO("its mind:" << MindOf(*harness.creature));
    INFO("ended " << glm::distance(harness.creature->Position(), player) << " m from them, "
                  << (inTheirSight ? "in their sight" : "out of their sight"));
    CHECK(stalked);
    CHECK_FALSE(charged);
    CHECK_FALSE(inTheirSight);
    CHECK(harness.creature->Brain().Intent().crouch > 0.5f);

    // They turn their back
    SensedPlayer away = Somebody(1, player);
    away.forward = glm::normalize(player - at);
    // In its own time
    bool came = false;
    harness.Run(16.0f, {away}, {},
                [&](const Creature& creature)
                {
                    const Behavior now = creature.Brain().Current();
                    came = came || now == Behavior::Hunt || now == Behavior::Attack || creature.Brain().Creeping();
                });
    INFO("after they looked away:" << MindOf(*harness.creature));
    CHECK(came);
}

TEST_CASE("A brazen creature comes whether it is watched or not", "[creature][stalk]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth < 0.2f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 12.0f, at, player));
    bool came = false;
    harness.RunLive(3.0f, [&](const Creature& c) { return std::vector<SensedPlayer>{Watching(1, player, c.Position())}; },
                [&](const Creature& creature)
                {
                    const Behavior now = creature.Brain().Current();
                    came = came || now == Behavior::Hunt || now == Behavior::Attack;
                });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(came);
}

TEST_CASE("A stalker's patience runs out, and then any moment will do", "[creature][stalk]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth > 0.8f && t.patience < 0.3f && t.aggression > 0.5f &&
                                             t.fear < 0.6f; });
    REQUIRE(seed != 0);
    const CreatureTraits traits = Hunter(seed);
    INFO("seed " << seed << ": " << traits.Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));

    // Watched the whole time
    float firstCame = -1.0f;
    harness.RunLive(traits.StalkPatienceSeconds() + 8.0f, [&](const Creature& c) { return std::vector<SensedPlayer>{Watching(1, player, c.Position())}; },
                [&](const Creature& creature)
                {
                    const Behavior now = creature.Brain().Current();
                    if (firstCame < 0.0f && (now == Behavior::Hunt || now == Behavior::Attack))
                    {
                        firstCame = harness.time;
                    }
                });
    INFO("its mind:" << MindOf(*harness.creature));
    INFO("patience " << traits.StalkPatienceSeconds() << " s; first came at " << firstCame << " s");
    REQUIRE(firstCame > 0.0f);
    // Not straight away
    CHECK(firstCame > 3.0f);
    CHECK(firstCame < traits.StalkPatienceSeconds() + 8.0f);
}

TEST_CASE("Badly hurt, a cunning creature plays dead -- alive underneath -- and springs when they come close",
          "[creature][playdead]")
{
    const uint32_t seed = CunningSeed();
    REQUIRE(seed != 0);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 6.0f, at, player));
    harness.Run(1.0f, {Somebody(1, player)});

    harness.creature->TakeDamage(Share(*harness.creature, 85.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    harness.Run(0.5f, {Somebody(1, player)});
    INFO("its mind:" << MindOf(*harness.creature));
    REQUIRE(harness.creature->Brain().Current() == Behavior::PlayDead);
    CHECK(harness.creature->Alive());
    CHECK(harness.creature->Down());
    CHECK_FALSE(harness.creature->Brain().Dead());

    // Lying there while they stand off watching
    harness.Run(3.0f, {Watching(1, player, at)});
    CHECK(harness.creature->Brain().Current() == Behavior::PlayDead);

    // They walk up to it
    const glm::vec3 close =
        harness.creature->Position() + glm::normalize(player - harness.creature->Position()) * 1.6f;
    bool sprang = false;
    bool struck = false;
    harness.Run(3.0f, {Watching(1, close, harness.creature->Position())}, {},
                [&](const Creature& creature)
                {
                    sprang = sprang || creature.Brain().Current() == Behavior::Attack;
                    struck = struck || creature.Brain().Intent().strikeTarget == 1;
                });
    INFO("after they came close:" << MindOf(*harness.creature));
    CHECK(sprang);
    CHECK(struck);
    CHECK_FALSE(harness.creature->Down());
}

TEST_CASE("Shot again and again while playing dead, it gives up the act and runs", "[creature][playdead]")
{
    const uint32_t seed = CunningSeed();
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 7.0f, at, player));
    harness.Run(1.0f, {Somebody(1, player)});
    harness.creature->TakeDamage(Share(*harness.creature, 85.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    harness.Run(0.5f, {Somebody(1, player)});
    REQUIRE(harness.creature->Brain().Current() == Behavior::PlayDead);

    // Somebody making sure, round after round
    for (int round = 0; round < 5 && harness.creature->Brain().Current() == Behavior::PlayDead; ++round)
    {
        harness.creature->TakeDamage(Share(*harness.creature, 10.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
        harness.Run(0.5f, {Watching(1, player, at)});
    }
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(harness.creature->Brain().Current() == Behavior::Retreat);
    CHECK(harness.creature->Alive());
}

TEST_CASE("The same seed in the same situation makes the same creature, decision for decision",
          "[creature][seed]")
{
    // The exit criterion for Milestone 9
    const uint32_t seed = GENERATE(3u, 17u, 256u);
    std::vector<std::string> minds;
    std::vector<glm::vec3> ends;
    for (int run = 0; run < 2; ++run)
    {
        CreatureHarness harness(seed);
        glm::vec3 at;
        glm::vec3 player;
        REQUIRE(OpenView(harness, 12.0f, at, player));
        Noise shot;
        shot.kind = NoiseKind::Gunshot;
        shot.reach = NoiseReach::kGunshot;
        shot.position = player + glm::vec3(4.0f, 0.5f, -3.0f);
        harness.Run(3.0f, {}, {shot});
        harness.Run(6.0f, {Watching(1, player, at)});
        harness.creature->TakeDamage(Share(*harness.creature, 40.0f), 1, player, harness.time);
        harness.Run(4.0f, {Somebody(1, player)});
        std::string mind;
        for (const CreatureBrain::TimelineEntry& entry : harness.creature->Brain().Timeline())
        {
            mind += std::to_string(entry.time) + " " + entry.what + "\n";
        }
        minds.push_back(mind);
        ends.push_back(harness.creature->Position());
    }
    INFO("seed " << seed << "\nfirst run:\n" << minds[0] << "\nsecond run:\n" << minds[1]);
    CHECK(minds[0] == minds[1]);
    CHECK(glm::distance(ends[0], ends[1]) < 1e-4f);
    CHECK(minds[0].size() > 20); // it did something worth comparing
}

namespace
{
// Distance across the ground, ignoring height
float Horizontal(const glm::vec3& a, const glm::vec3& b)
{
    return glm::length(glm::vec2(b.x - a.x, b.z - a.z));
}

// A locker standing on open ground at `front`, its back to the direction `away` points
HidingPlace LockerAt(const glm::vec3& front, const glm::vec3& away, bool shut)
{
    HidingPlace place;
    place.front = front;
    place.inside = front + glm::normalize(glm::vec3(away.x, 0.0f, away.z)) * 1.4f;
    place.shut = shut;
    return place;
}

// Somebody inside locker `index`
SensedPlayer InLocker(int id, const HidingPlace& place, int index)
{
    SensedPlayer player = Somebody(id, place.inside);
    player.hidden = true;
    player.hidingPlace = index;
    return player;
}

} // namespace

TEST_CASE("It loses somebody, searches where they could have gone, and in the end gives up", "[creature][search]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth < 0.4f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 12.0f, at, player));

    // Seen, then gone
    harness.Run(1.5f, {Somebody(1, player)});
    REQUIRE(harness.TrackOf(1)->lastSeen >= 0.0f);
    const std::vector<SensedPlayer> gone{Somebody(1, glm::vec3(40.0f, 0.0f, 40.0f))};

    bool searched = false;
    size_t furthestStep = 0;
    bool gaveUp = false;
    std::string goals;
    std::string lastGoal;
    harness.Run(60.0f, gone, {},
                [&](const Creature& creature)
                {
                    if (creature.Brain().Current() == Behavior::Search)
                    {
                        searched = true;
                        furthestStep = std::max(furthestStep, creature.Brain().SearchStep());
                    }
                    else if (searched && creature.Brain().Current() == Behavior::Roam)
                    {
                        gaveUp = true;
                    }
                    if (creature.Brain().CurrentGoal() != lastGoal)
                    {
                        lastGoal = creature.Brain().CurrentGoal();
                        goals += "\n  " + std::to_string(harness.time).substr(0, 5) + " " + lastGoal + " at " +
                                 std::to_string(creature.Position().x).substr(0, 5) + "," + std::to_string(creature.Position().z).substr(0, 5);
                    }
                });
    INFO("its mind:" << MindOf(*harness.creature) << "\n what it was doing:" << goals);
    CHECK(searched);
    CHECK(furthestStep >= 2);
    CHECK(gaveUp);
}

TEST_CASE("It follows the prints somebody left where it lost them, to where they end", "[creature][search]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth < 0.4f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 12.0f, at, player));
    harness.Run(1.5f, {Somebody(1, player)});
    REQUIRE(harness.TrackOf(1)->lastSeen >= 0.0f);

    // Off to one side from there, a print every stride
    glm::vec3 way{0.0f};
    for (int i = 0; i < 16; ++i)
    {
        const float a = 0.3927f * static_cast<float>(i);
        const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
        const glm::vec3 up{0.0f, 0.5f, 0.0f};
        if (harness.Clear(player + up, player + out * 9.0f + up) && std::abs(glm::dot(out, glm::normalize(at - player))) < 0.75f)
        {
            way = out;
            break;
        }
    }
    REQUIRE(glm::length(way) > 0.5f);
    const float left = harness.time;
    harness.trail = [&](int id, const glm::vec3& near, float within, glm::vec3& print, float& age)
    {
        bool found = false;
        for (int i = 0; i < 12 && id == 1; ++i)
        {
            const glm::vec3 step = player + way * (0.7f * static_cast<float>(i));
            const float old = harness.time - (left + 0.3f * static_cast<float>(i));
            if (glm::distance(glm::vec2(step.x, step.z), glm::vec2(near.x, near.z)) < 6.0f && old < within)
            {
                print = step;
                age = old;
                found = true;
            }
        }
        return found;
    };
    const glm::vec3 last = player + way * 7.7f;
    bool followed = false;
    float nearest = 1.0e9f;
    harness.Run(30.0f, {Somebody(1, glm::vec3(40.0f, 0.0f, 40.0f))}, {},
                [&](const Creature& creature)
                {
                    followed = followed || creature.Brain().CurrentGoal().find("following the prints") != std::string::npos;
                    nearest = std::min(nearest, glm::distance(creature.Position(), last));
                });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(followed);
    CHECK(nearest < 2.0f);
}

TEST_CASE("It hears a locker door, goes to it, and pulls out whoever is inside", "[creature][search][locker]")
{
    CreatureHarness harness(5);
    glm::vec3 at;
    glm::vec3 near;
    REQUIRE(OpenView(harness, 7.0f, at, near));
    harness.places = {LockerAt(near, near - at, true)};

    bool pulledOut = false;
    bool opened = false;
    bool wentForThem = false;
    Noise slam;
    slam.kind = NoiseKind::Door;
    slam.reach = NoiseReach::kDoor * 0.7f;
    slam.position = harness.places[0].inside;
    slam.player = 1;
    // Somebody it never saw, getting into a locker it can hear
    harness.Run(0.1f, {InLocker(1, harness.places[0], 0)}, {slam});
    harness.RunLive(
        12.0f,
        [&](const Creature&)
        {
            return pulledOut ? std::vector<SensedPlayer>{Somebody(1, harness.places[0].front)}
                             : std::vector<SensedPlayer>{InLocker(1, harness.places[0], 0)};
        },
        [&](const Creature& creature)
        {
            if (creature.Brain().Intent().openHidingPlace == 0)
            {
                opened = true;
                pulledOut = true;
            }
            wentForThem = wentForThem || (pulledOut && creature.Brain().Current() == Behavior::Attack &&
                                          creature.Brain().CurrentTarget() == 1);
        });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(opened);
    CHECK(wentForThem);
    CHECK(harness.creature->Brain().FoundHiding() == 1);
}

TEST_CASE("Seen stepping up to a locker and vanishing, it checks that locker first", "[creature][search][locker]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth < 0.4f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 12.0f, at, player));
    harness.places = {LockerAt(player, player - at, false)};

    // In plain sight, standing at the locker
    harness.Run(1.2f, {Somebody(1, player)});
    harness.places[0].shut = true;
    int firstOpened = -1;
    bool pulledOut = false;
    harness.RunLive(
        20.0f,
        [&](const Creature&)
        {
            return pulledOut ? std::vector<SensedPlayer>{Somebody(1, harness.places[0].front)}
                             : std::vector<SensedPlayer>{InLocker(1, harness.places[0], 0)};
        },
        [&](const Creature& creature)
        {
            if (firstOpened < 0 && creature.Brain().Intent().openHidingPlace >= 0)
            {
                firstOpened = creature.Brain().Intent().openHidingPlace;
                pulledOut = true;
            }
        });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(firstOpened == 0);
    CHECK(harness.creature->Brain().FoundHiding() == 1);
}

TEST_CASE("A shut locker means little to it -- until it has found somebody in one", "[creature][locker][learn]")
{
    // Two lockers in view, both shut
    CreatureHarness harness(5);
    glm::vec3 at;
    glm::vec3 near;
    REQUIRE(OpenView(harness, 7.0f, at, near));
    const glm::vec3 across{near.z - at.z, 0.0f, at.x - near.x}; // sideways from the line between them
    glm::vec3 other;
    REQUIRE(harness.nav.NearestPoint(near + glm::normalize(across) * 3.0f, 1.0f, other));
    harness.places = {LockerAt(near, near - at, true), LockerAt(other, near - at, true)};

    harness.Run(1.0f, {});
    const float before = harness.creature->Brain().Places()[1].suspicion;
    CHECK(harness.creature->Brain().ShutMeansSomebody() == 0.0f);

    // A slam at the first
    Noise slam;
    slam.kind = NoiseKind::Door;
    slam.reach = NoiseReach::kDoor * 1.5f;
    slam.position = harness.places[0].inside;
    slam.player = 1;
    bool pulledOut = false;
    harness.Run(0.1f, {InLocker(1, harness.places[0], 0)}, {slam});
    harness.RunLive(
        12.0f,
        [&](const Creature&)
        {
            return pulledOut ? std::vector<SensedPlayer>{Somebody(1, harness.places[0].front)}
                             : std::vector<SensedPlayer>{InLocker(1, harness.places[0], 0)};
        },
        [&](const Creature& creature) { pulledOut = pulledOut || creature.Brain().Intent().openHidingPlace == 0; });
    REQUIRE(harness.creature->Brain().FoundHiding() == 1);
    harness.Run(0.5f, {});
    const float after = harness.creature->Brain().Places()[1].suspicion;
    INFO("the other shut locker: suspicion " << before << " before, " << after << " after; a shut door means "
                                             << harness.creature->Brain().ShutMeansSomebody());
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(before < 0.2f);
    CHECK(after > 0.5f);
}

TEST_CASE("A curious, gentle creature watches from a distance, gives ground, and in time gets bored",
          "[creature][curiosity]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.curiosity > 0.8f && t.aggression < 0.4f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    // Curious by nature
    CreatureTraits traits = CreatureTraits::FromSeed(seed);
    traits.temperament = Temperament::Curious;
    INFO("seed " << seed << ": " << traits.Describe());
    CreatureHarness harness(traits);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));

    // Somebody standing in the open
    bool watched = false;
    bool attacked = false;
    harness.Run(10.0f, {Somebody(1, player)}, {},
                [&](const Creature& creature)
                {
                    watched = watched || creature.Brain().Current() == Behavior::Observe;
                    attacked = attacked || creature.Brain().Current() == Behavior::Attack ||
                               creature.Brain().Current() == Behavior::Hunt;
                });
    const float watching = Horizontal(harness.creature->Position(), player);
    INFO("its mind:" << MindOf(*harness.creature));
    INFO("watching from " << watching << " m");
    CHECK(watched);
    CHECK_FALSE(attacked);
    CHECK(watching > 4.0f);
    CHECK(watching < 12.0f);

    // They walk right up to it
    glm::vec3 toward = harness.creature->Position() - player;
    toward.y = 0.0f;
    glm::vec3 close;
    REQUIRE(harness.nav.NearestPoint(harness.creature->Position() - glm::normalize(toward) * 2.5f, 1.0f, close));
    harness.Run(2.5f, {Somebody(1, close)});
    const float afterApproach = Horizontal(harness.creature->Position(), close);
    INFO("walked up to within 2.5 m; two and a half seconds later it was " << afterApproach << " m off");
    INFO("after they walked up:" << MindOf(*harness.creature));
    CHECK(afterApproach > 3.5f);

    // In the end it has seen enough
    bool stoppedWatching = false;
    harness.Run(traits.BoredomSeconds() + 5.0f, {Somebody(1, close)}, {},
                [&](const Creature& creature)
                { stoppedWatching = stoppedWatching || creature.Brain().Current() != Behavior::Observe; });
    CHECK(stoppedWatching);
}

TEST_CASE("It remembers where it found people, prowls back there, and forgets in time", "[creature][memory]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.stealth < 0.4f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    INFO("seed " << seed << ": " << Hunter(seed).Describe());
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));

    const auto heatAt = [&](const glm::vec3& where)
    {
        const int x = static_cast<int>(std::floor(where.x / CreatureBrain::kHeatCell));
        const int z = static_cast<int>(std::floor(where.z / CreatureBrain::kHeatCell));
        for (const CreatureBrain::HeatCell& cell : harness.creature->Brain().Heat())
        {
            if (cell.x == x && cell.z == z)
            {
                return cell.heat;
            }
        }
        return 0.0f;
    };

    harness.Run(3.0f, {Somebody(1, player)});
    const float warmth = heatAt(player);
    INFO("warmth where they stood: " << warmth);
    CHECK(warmth > 1.0f);

    // Searched for and given up on, it goes back to prowling
    const std::vector<SensedPlayer> gone{Somebody(1, glm::vec3(40.0f, 0.0f, 40.0f))};
    int prowls = 0;
    bool prowledThere = false;
    glm::vec3 lastDestination{1.0e9f};
    // Long enough to search the place over, closer each time, and give up
    harness.Run(260.0f, gone, {},
                [&](const Creature& creature)
                {
                    const CreatureIntent& intent = creature.Brain().Intent();
                    if (creature.Brain().Current() == Behavior::Roam && intent.move &&
                        creature.Brain().CurrentGoal() == "prowling where people go" &&
                        glm::distance(intent.destination, lastDestination) > 0.5f)
                    {
                        lastDestination = intent.destination;
                        ++prowls;
                        prowledThere = prowledThere || Horizontal(intent.destination, player) < 6.0f;
                    }
                });
    INFO("its mind:" << MindOf(*harness.creature));
    INFO(prowls << " prowls");
    CHECK(prowledThere);

    // Left alone long enough, the memory fades
    harness.Run(400.0f, gone);
    CHECK(heatAt(player) < warmth * 0.25f);
}

TEST_CASE("Eight creatures at once keep out of each other, all keep thinking, and cost little",
          "[creature][pack]")
{
    PhysicsWorld physics;
    PhysicsWorld::Settings settings;
    settings.workerThreads = 1;
    REQUIRE(physics.Init(settings));
    Scene scene;
    MeshLibrary meshes;
    meshes.SetHeadless(true);
    BuildTestMap(scene, meshes, &physics);
    NavMesh nav;
    REQUIRE(nav.Build(physics.StaticTriangles(), NavSettings{}));
    glm::vec3 spot;
    glm::vec3 player;
    REQUIRE(nav.NearestPoint({-6.0f, 0.0f, 5.0f}, 1.0f, spot));
    REQUIRE(nav.NearestPoint({-6.0f, 0.0f, -7.0f}, 1.0f, player));

    std::vector<std::unique_ptr<Creature>> pack;
    for (uint8_t i = 0; i < 8; ++i)
    {
        pack.push_back(std::make_unique<Creature>(scene, meshes, physics, &nav, Hunter(100u + i), spot));
        pack.back()->SetNetId(i);
    }

    const std::vector<SensedPlayer> players{Somebody(1, player)};
    constexpr float dt = 1.0f / 60.0f;
    float time = 0.0f;
    double spent = 0.0;
    int ticks = 0;
    for (; time < 6.0f; time += dt, ++ticks)
    {
        const auto start = std::chrono::steady_clock::now();
        for (const std::unique_ptr<Creature>& creature : pack)
        {
            CreatureSenses senses;
            senses.players = players;
            senses.clearLine = [&physics, &pack](const glm::vec3& a, const glm::vec3& b)
            {
                // Through creatures, as the game sees
                const glm::vec3 along = b - a;
                const float length = glm::length(along);
                if (length < 0.4f)
                {
                    return true;
                }
                glm::vec3 start = a;
                float left = length - 0.35f;
                for (int pass = 0; pass < 8 && left > 0.0f; ++pass)
                {
                    const RayHit hit = physics.RayCast(start, along / length, left);
                    if (!hit)
                    {
                        return true;
                    }
                    const bool creatureBody = std::any_of(pack.begin(), pack.end(), [&](const std::unique_ptr<Creature>& c)
                                                          { return c->Owns(hit.body); });
                    if (!creatureBody)
                    {
                        return false;
                    }
                    start += along / length * (hit.distance + 0.05f);
                    left -= hit.distance + 0.05f;
                }
                return true;
            };
            for (const std::unique_ptr<Creature>& other : pack)
            {
                if (other.get() != creature.get())
                {
                    senses.others.push_back(other->Position());
                }
            }
            creature->Update(std::move(senses), time, dt);
        }
        spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }

    float closest = 1.0e9f;
    int moved = 0;
    int noticed = 0;
    for (size_t i = 0; i < pack.size(); ++i)
    {
        moved += Horizontal(pack[i]->Position(), spot) > 1.0f ? 1 : 0;
        noticed += pack[i]->Brain().Current() != Behavior::Roam ? 1 : 0;
        for (size_t j = i + 1; j < pack.size(); ++j)
        {
            closest = std::min(closest, Horizontal(pack[i]->Position(), pack[j]->Position()));
        }
    }
    const double perTick = spent / static_cast<double>(ticks);
    std::string each;
    for (const std::unique_ptr<Creature>& creature : pack)
    {
        each += "\n  " + std::to_string(Horizontal(creature->Position(), spot)) + " m off, " + std::to_string(Horizontal(creature->Position(), player)) + " m from them, " +
                creature->Brain().CurrentGoal() + (creature->Brain().Intent().move ? ", going" : ", staying");
    }
    INFO("each:" << each);
    INFO("closest pair " << closest << " m apart; " << moved << " moved off the spot; " << noticed
                         << " doing something about the player; " << perTick << " ms a tick for all eight");
    CHECK(closest > 1.0f);
    // One may stay to watch from where it is
    CHECK(moved >= 7);
    // Not all of them
    CHECK(noticed >= 4);
    // A frame at sixty is 16.7 ms
    CHECK(perTick < 3.0);
}

TEST_CASE("A creature that ran away comes back out rather than running for ever", "[creature][retreat]")
{
    // Reported as "they go retreat and get stuck retreating"
    uint32_t seed = 0;
    for (uint32_t candidate = 1; candidate < 500; ++candidate)
    {
        // Very timid, and not the sort to lie down and pretend instead
        const CreatureTraits traits = Hunter(candidate);
        if (traits.fear > 0.85f && traits.stealth < 0.5f && traits.patience < 0.5f)
        {
            seed = candidate;
            break;
        }
    }
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 9.0f, at, player));
    const std::vector<SensedPlayer> players{Somebody(1, player)};
    harness.Run(1.0f, players);
    for (int i = 0; i < 4; ++i)
    {
        harness.creature->TakeDamage(Share(*harness.creature, 35.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f),
                                     harness.time);
        harness.Run(0.2f, players);
    }
    harness.Run(4.0f, players);
    REQUIRE(harness.creature->Brain().Current() == Behavior::Retreat);

    // The shooter goes
    const float hurt = harness.creature->Health();
    float retreatingLate = 0.0f;
    float late = 0.0f;
    const float start = harness.time;
    harness.Run(150.0f, {}, {},
                [&](const Creature& creature)
                {
                    if (harness.time - start > 90.0f)
                    {
                        late += 1.0f / 60.0f;
                        if (creature.Brain().Current() == Behavior::Retreat)
                        {
                            retreatingLate += 1.0f / 60.0f;
                        }
                    }
                });
    INFO("its mind:" << MindOf(*harness.creature));
    INFO("fear " << harness.creature->Brain().Feelings().fear << ", retreating for " << retreatingLate
                 << " s of the last " << late << " s");
    CHECK(harness.creature->Health() <= hurt);
    CHECK(retreatingLate < late * 0.25f);
    CHECK(harness.creature->Brain().Current() != Behavior::Retreat);
}

// Temperament

namespace
{
CreatureTraits WithTemperament(uint32_t seed, Temperament temperament)
{
    CreatureTraits traits = Hunter(seed);
    traits.temperament = temperament;
    return traits;
}

bool GoingFor(const Creature& creature)
{
    const Behavior now = creature.Brain().Current();
    return now == Behavior::Hunt || now == Behavior::Attack || now == Behavior::Stalk || now == Behavior::Search ||
           creature.Brain().Intent().strikeTarget >= 0;
}

} // namespace

TEST_CASE("Most creatures hunt, and the rest are a spread of the other temperaments", "[creature][temperament]")
{
    int counts[static_cast<int>(Temperament::Count)] = {};
    constexpr int kSeeds = 4000;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed)
    {
        ++counts[static_cast<int>(CreatureTraits::FromSeed(seed).temperament)];
    }
    INFO("predator " << counts[0] << ", territorial " << counts[1] << ", timid " << counts[2] << ", curious "
                     << counts[3]);
    CHECK(counts[0] > kSeeds * 0.45f);
    CHECK(counts[0] < kSeeds * 0.72f);
    for (int i = 1; i < 4; ++i)
    {
        CHECK(counts[i] > kSeeds * 0.05f);
    }
    // The timid ones are the frightened ones
    float timidFear = 0.0f;
    float otherFear = 0.0f;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed)
    {
        const CreatureTraits traits = CreatureTraits::FromSeed(seed);
        (traits.temperament == Temperament::Timid ? timidFear : otherFear) += traits.fear;
    }
    CHECK(timidFear / counts[2] > otherFear / (kSeeds - counts[2]) + 0.05f);
}

TEST_CASE("A timid creature keeps its distance and never goes for somebody who leaves it be",
          "[creature][temperament]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.fear > 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(WithTemperament(seed, Temperament::Timid));
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 8.0f, at, player));

    bool kept = false;
    bool went = false;
    float furthest = 0.0f;
    harness.Run(20.0f, {Somebody(1, player)}, {},
                [&](const Creature& creature)
                {
                    kept = kept || creature.Brain().Current() == Behavior::Avoid;
                    went = went || GoingFor(creature);
                    furthest = std::max(furthest, glm::distance(creature.Position(), player));
                });
    INFO("its mind:" << MindOf(*harness.creature));
    INFO("got " << furthest << " m away, having started 8 m away");
    CHECK(kept);
    CHECK_FALSE(went);
    CHECK(furthest > 10.0f);
}

TEST_CASE("A timid creature hurt and followed closely enough turns and fights", "[creature][temperament]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.fear > 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(WithTemperament(seed, Temperament::Timid));
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 4.0f, at, player));
    harness.Run(0.6f, {Somebody(1, player)});
    harness.creature->TakeDamage(Share(*harness.creature, 12.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f),
                                 harness.time);

    // Whoever shot it stays on top of it, wherever it goes
    bool struck = false;
    harness.RunLive(
        6.0f,
        [&](const Creature& creature)
        {
            const glm::vec3 close = creature.Position() + creature.Forward() * 1.3f;
            return std::vector<SensedPlayer>{Watching(1, close, creature.Position())};
        },
        [&](const Creature& creature) { struck = struck || creature.Brain().Intent().strikeTarget == 1; });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(struck);
}

TEST_CASE("A curious creature watches, and turns only on somebody who hurts it", "[creature][temperament]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.curiosity > 0.7f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(WithTemperament(seed, Temperament::Curious));
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 8.0f, at, player));

    bool watched = false;
    bool went = false;
    harness.Run(20.0f, {Somebody(1, player)}, {},
                [&](const Creature& creature)
                {
                    watched = watched || creature.Brain().Current() == Behavior::Observe;
                    went = went || GoingFor(creature);
                });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(watched);
    CHECK_FALSE(went);

    // Shot, it is somebody else's animal
    harness.creature->TakeDamage(Share(*harness.creature, 15.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f),
                                 harness.time);
    bool turned = false;
    harness.Run(6.0f, {Somebody(1, player)}, {},
                [&](const Creature& creature) { turned = turned || GoingFor(creature); });
    CHECK(turned);
}

TEST_CASE("A territorial creature warns somebody off its ground before it fights them", "[creature][temperament]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(WithTemperament(seed, Temperament::Territorial));
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 9.0f, at, player));

    float warnedAt = -1.0f;
    float wentAt = -1.0f;
    bool displayed = false;
    harness.Run(14.0f, {Somebody(1, player)}, {},
                [&](const Creature& creature)
                {
                    if (warnedAt < 0.0f && creature.Brain().Current() == Behavior::Warn)
                    {
                        warnedAt = harness.time;
                    }
                    displayed = displayed || creature.Brain().Intent().display;
                    if (wentAt < 0.0f && GoingFor(creature))
                    {
                        wentAt = harness.time;
                    }
                });
    INFO("its mind:" << MindOf(*harness.creature));
    INFO("warned at " << warnedAt << ", went for them at " << wentAt);
    REQUIRE(warnedAt >= 0.0f);
    CHECK(displayed);
    // It fought, in the end, for somebody who would not leave
    REQUIRE(wentAt >= 0.0f);
    CHECK(wentAt > warnedAt + 2.0f);
}

TEST_CASE("A territorial creature leaves alone somebody who is not on its ground", "[creature][temperament]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(WithTemperament(seed, Temperament::Territorial));

    glm::vec3 home;
    bool found = false;
    uint32_t pick = 99u;
    for (int i = 0; i < 200 && !found; ++i)
    {
        found = harness.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 60.0f, pick, home) &&
                glm::length(glm::vec2(home.x, home.z)) > CreatureBrain::kTerritory + 14.0f;
    }
    REQUIRE(found);
    harness.creature->SetShownState(home, 0.0f, 0.0f, 0.0f, true);
    harness.Run(0.2f, {});
    REQUIRE(glm::distance(harness.creature->Brain().Home(), home) < 1.0f);

    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 7.0f, at, player));
    bool went = false;
    bool warned = false;
    harness.Run(12.0f, {Somebody(1, player)}, {},
                [&](const Creature& creature)
                {
                    went = went || GoingFor(creature);
                    warned = warned || creature.Brain().Current() == Behavior::Warn;
                });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK_FALSE(went);
    CHECK_FALSE(warned);
}

TEST_CASE("Only some creatures take people; the rest only fight", "[creature][temperament][grab]")
{
    const auto grabsIn = [](uint32_t seed)
    {
        CreatureHarness harness(seed);
        glm::vec3 at;
        glm::vec3 player;
        REQUIRE(OpenView(harness, 3.0f, at, player));
        int grabs = 0;
        AttackKind last = AttackKind::None;
        harness.RunLive(
            25.0f,
            [&](const Creature& creature)
            {
                const glm::vec3 close = creature.Position() + creature.Forward() * 1.2f;
                return std::vector<SensedPlayer>{Somebody(1, close)};
            },
            [&](const Creature& creature)
            {
                const AttackKind now = creature.Brain().CurrentAttack();
                if (now == AttackKind::Grab && last != AttackKind::Grab)
                {
                    ++grabs;
                }
                last = now;
            });
        return grabs;
    };
    const uint32_t taker = SeedWhere([](const CreatureTraits& t) { return t.Captures() && t.aggression > 0.6f; });
    const uint32_t fighter = SeedWhere([](const CreatureTraits& t) { return !t.Captures() && t.aggression > 0.6f; });
    REQUIRE(taker != 0);
    REQUIRE(fighter != 0);
    CHECK(grabsIn(taker) > 0);
    CHECK(grabsIn(fighter) == 0);
}

TEST_CASE("A careful creature goes round to shooting, out of sight of it, rather than straight at it", "[creature][hearing][flank]")
{
    CreatureTraits traits = Hunter(23);
    traits.stealth = 0.8f;
    traits.aggression = 0.45f;
    traits.patience = 0.3f;
    CreatureHarness harness(traits);
    const glm::vec3 start = harness.creature->Position();
    Noise shot;
    shot.kind = NoiseKind::Gunshot;
    shot.reach = NoiseReach::kGunshot;
    shot.position = {kDarkRoomX, 0.5f, kDarkRoomZ};
    harness.Run(0.5f, {}, {shot});
    INFO(MindOf(*harness.creature));
    REQUIRE(harness.creature->Brain().Current() == Behavior::Flank);
    REQUIRE(harness.creature->Brain().HasFlankPoint());
    const glm::vec3 flank = harness.creature->Brain().FlankPoint();
    // Off to the side of the way straight in
    const glm::vec2 straight = glm::normalize(glm::vec2(start.x - shot.position.x, start.z - shot.position.z));
    const glm::vec2 round = glm::normalize(glm::vec2(flank.x - shot.position.x, flank.z - shot.position.z));
    INFO("flank point " << flank.x << ", " << flank.z << "; " << glm::dot(straight, round) << " along the way in");
    CHECK(glm::dot(straight, round) < 0.85f);
    const float away = glm::length(glm::vec2(flank.x - shot.position.x, flank.z - shot.position.z));
    CHECK(away > 5.5f);
    CHECK(away < 14.5f);

    // In the end it does go in, having listened first
    harness.Run(30.0f, {});
    INFO("after: " << MindOf(*harness.creature) << " at " << harness.creature->Position().x << ", " << harness.creature->Position().z);
    bool listened = false;
    for (const CreatureBrain::TimelineEntry& entry : harness.creature->Brain().Timeline())
    {
        listened = listened || entry.what.find("listen") != std::string::npos;
    }
    CHECK(listened);
}

TEST_CASE("It does not go straight back to what it has only just given up", "[creature][decide]")
{
    // A timid one near somebody
    CreatureTraits traits = CreatureTraits::FromSeed(11);
    traits.temperament = Temperament::Timid;
    traits.fear = 0.8f;
    traits.curiosity = 0.9f;
    CreatureHarness harness(traits);
    const glm::vec3 at = harness.creature->Position();
    SensedPlayer player;
    player.id = 1;
    player.name = "Near";
    player.feet = at + glm::vec3(0.0f, 0.0f, -7.0f);
    player.light = 1.0f;
    player.forward = {0.0f, 0.0f, 1.0f};
    std::vector<Behavior> seen;
    Noise step;
    step.kind = NoiseKind::Footstep;
    step.reach = NoiseReach::kFootstepSprint;
    step.player = 1;
    for (int second = 0; second < 30; ++second)
    {
        step.position = player.feet;
        // Visible for the first few seconds, then only heard
        std::vector<SensedPlayer> players{player};
        if (second > 4)
        {
            players.front().feet = player.feet;
            players.front().hidden = false;
        }
        harness.Run(1.0f, second <= 4 ? players : std::vector<SensedPlayer>{player}, {step});
        seen.push_back(harness.creature->Brain().Current());
    }
    int changes = 0;
    for (size_t i = 1; i < seen.size(); ++i)
    {
        changes += seen[i] != seen[i - 1] ? 1 : 0;
    }
    INFO(MindOf(*harness.creature));
    CHECK(changes <= 6);
}

TEST_CASE("A creature that mimics hides near somebody and calls them in a friend's voice", "[creature][mimic]")
{
    // A cunning one that has heard the friend talking
    CreatureTraits traits = Hunter(9);
    traits.stealth = 0.85f;
    traits.curiosity = 0.8f;
    traits.patience = 0.8f;
    traits.fear = 0.2f;
    REQUIRE(traits.Mimics());
    CreatureHarness harness(traits);
    const glm::vec3 at = harness.creature->Position();

    SensedPlayer target;
    target.id = 1;
    target.name = "Target";
    target.feet = at + glm::vec3(0.0f, 0.0f, -10.0f);
    target.forward = {0.0f, 0.0f, 1.0f};
    SensedPlayer friendOf;
    friendOf.id = 2;
    friendOf.name = "Friend";
    friendOf.feet = at + glm::vec3(6.0f, 0.0f, 4.0f);
    friendOf.hidden = true; // out of the way, talking

    Noise talking;
    talking.kind = NoiseKind::Voice;
    talking.reach = 40.0f;
    talking.player = 2;
    talking.position = friendOf.feet;

    int mimicked = -1;
    constexpr float dt = 1.0f / 60.0f;
    for (int tick = 0; tick < 60 * 40 && mimicked < 0; ++tick)
    {
        harness.time += dt;
        // Seen for a moment, then out of its sight behind the others
        std::vector<SensedPlayer> players{target, friendOf};
        players[0].hidden = tick > 150;
        CreatureSenses senses = harness.Senses(players, tick == 5 ? std::vector<Noise>{talking} : std::vector<Noise>{});
        senses.voices = {1, 2};
        harness.creature->Update(senses, harness.time, dt);
        mimicked = harness.creature->Brain().Intent().mimic;
    }
    INFO(MindOf(*harness.creature));
    // It used the friend's voice
    CHECK(mimicked == 2);
}

TEST_CASE("Left to itself a creature does more than wander: it listens, noses about, lies low, watches ways in",
          "[creature][roam]")
{
    CreatureHarness harness(7);
    std::set<std::string> pastimes;
    int purposeful = 0;
    std::string lastGoal;
    harness.Run(240.0f, {}, {},
                [&](const Creature& creature)
                {
                    const std::string& goal = creature.Brain().CurrentGoal();
                    for (const char* pastime : {"listening", "nosing at the floor", "lying low", "watching", "pausing"})
                    {
                        if (goal.rfind(pastime, 0) == 0)
                        {
                            pastimes.insert(pastime);
                        }
                    }
                    if (goal != lastGoal && goal.rfind("going to", 0) == 0)
                    {
                        ++purposeful;
                    }
                    lastGoal = goal;
                });
    std::string seen;
    for (const std::string& pastime : pastimes)
    {
        seen += pastime + "; ";
    }
    INFO("it did: " << seen << purposeful << " trips somewhere in particular" << MindOf(*harness.creature));
    CHECK(pastimes.size() >= 3);
}

TEST_CASE("Tired, with nobody about, it lies down somewhere near and sleeps; rested, it is up again", "[creature][needs]")
{
    CreatureHarness harness(7);
    const glm::vec3 start = harness.creature->Position();
    harness.creature->Brain().SetNeeds(0.2f, 0.95f);
    bool slept = false;
    bool nearWhenAsleep = false;
    harness.Run(120.0f, {}, {},
                [&](const Creature& creature)
                {
                    if (creature.Brain().Asleep() && !slept)
                    {
                        slept = true;
                        nearWhenAsleep = Horizontal(creature.Position(), start) < 30.0f;
                    }
                });
    INFO("its mind:" << MindOf(*harness.creature));
    REQUIRE(slept);
    CHECK(nearWhenAsleep);
    // Asleep, it rests
    harness.Run(250.0f, {});
    CHECK_FALSE(harness.creature->Brain().Asleep());
    CHECK(harness.creature->Brain().Fatigue() < 0.5f);
}

TEST_CASE("Put on somebody's scent, it noses along the way they came, to where it goes cold, and stays uneasy there",
          "[creature][scent]")
{
    CreatureHarness harness(7);
    // A way somebody walked
    std::vector<glm::vec3> trail;
    glm::vec3 end;
    uint32_t pick = 77u;
    bool found = false;
    for (int i = 0; i < 200 && !found; ++i)
    {
        found = harness.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 30.0f, pick, end) && Horizontal(end, {0.0f, 0.0f, 0.0f}) > 14.0f;
    }
    REQUIRE(found);
    std::vector<glm::vec3> route;
    REQUIRE(harness.nav.FindPath(harness.creature->Position(), end, route));
    for (size_t i = 1; i < route.size(); ++i)
    {
        const float length = glm::distance(route[i - 1], route[i]);
        for (float d = 0.0f; d < length; d += 2.0f)
        {
            trail.push_back(glm::mix(route[i - 1], route[i], d / std::max(length, 0.01f)));
        }
    }
    trail.push_back(route.back());
    REQUIRE(trail.size() >= 4);
    harness.creature->Brain().PickUpScent(trail, "player1", harness.time);
    bool followed = false;
    bool sniffed = false;
    bool cold = false;
    harness.Run(60.0f, {}, {},
                [&](const Creature& creature)
                {
                    const std::string& goal = creature.Brain().CurrentGoal();
                    followed = followed || goal == "following a scent";
                    sniffed = sniffed || goal == "sniffing at the scent";
                    cold = cold || (!creature.Brain().OnScent() && followed);
                });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(followed);
    CHECK(sniffed);
    CHECK(cold);
    // It got to the end of it, and is uneasy about the place, keeping near it
    CHECK(Horizontal(harness.creature->Position(), trail.back()) < 16.0f);
    CHECK(MindOf(*harness.creature).find("uneasy") != std::string::npos);
}

TEST_CASE("Hungry, it hunts somebody harder than when it has just fed", "[creature][needs]")
{
    // The same creature, the same somebody at the edge of its notice
    const auto huntScore = [](float hunger)
    {
        CreatureHarness harness(7);
        harness.creature->Brain().SetNeeds(hunger, 0.1f);
        glm::vec3 at;
        glm::vec3 player;
        REQUIRE(OpenView(harness, 8.0f, at, player));
        harness.Run(2.0f, {Somebody(1, player)});
        float best = 0.0f;
        for (const CreatureBrain::Option& option : harness.creature->Brain().Options())
        {
            if (option.behavior == Behavior::Hunt)
            {
                best = std::max(best, option.score);
            }
        }
        return best;
    };
    const float hungry = huntScore(1.0f);
    const float fed = huntScore(0.0f);
    INFO("hungry " << hungry << ", fed " << fed);
    CHECK(hungry > fed * 1.2f);
}

TEST_CASE("Playing dead, a patient one takes one small shot without a twitch, and runs from the next",
          "[creature][playdead]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    {
                                        const float cunning = 0.3f + 0.45f * t.stealth + 0.45f * t.patience;
                                        return cunning > 0.6f + 0.6f * t.fear + 0.15f && t.aggression > 0.5f &&
                                               t.patience + t.stealth > 1.1f;
                                    });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 7.0f, at, player));
    harness.Run(1.0f, {Somebody(1, player)});
    harness.creature->TakeDamage(Share(*harness.creature, 85.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    harness.Run(0.5f, {Somebody(1, player)});
    REQUIRE(harness.creature->Brain().Current() == Behavior::PlayDead);

    // A round to make sure
    harness.creature->TakeDamage(harness.creature->MaxHealth() * 0.02f, 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    harness.Run(0.5f, {Watching(1, player, at)});
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(harness.creature->Brain().Current() == Behavior::PlayDead);

    // More: past what it can bear, the act is over
    for (int round = 0; round < 4 && harness.creature->Brain().Current() == Behavior::PlayDead; ++round)
    {
        harness.creature->TakeDamage(harness.creature->MaxHealth() * 0.02f, 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
        harness.Run(0.5f, {Watching(1, player, at)});
    }
    CHECK(harness.creature->Brain().Current() == Behavior::Retreat);
}

TEST_CASE("Playing dead, it waits for everybody to go before it gets up, and then slips away",
          "[creature][playdead]")
{
    const uint32_t seed = CunningSeed();
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 7.0f, at, player));
    harness.Run(1.0f, {Somebody(1, player)});
    harness.creature->TakeDamage(Share(*harness.creature, 85.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    harness.Run(0.5f, {Somebody(1, player)});
    REQUIRE(harness.creature->Brain().Current() == Behavior::PlayDead);

    // Watched for a long while, well past what it would lie there for alone
    harness.Run(10.0f, {Watching(1, player, at)});
    CHECK(harness.creature->Brain().Current() == Behavior::PlayDead);

    // They go, far away
    bool slinking = false;
    harness.Run(8.0f, {Somebody(1, glm::vec3(60.0f, 0.0f, 60.0f))}, {},
                [&](const Creature& creature)
                { slinking = slinking || creature.Brain().CurrentGoal() == "slinking away"; });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(harness.creature->Brain().Current() != Behavior::PlayDead);
    CHECK(slinking);
}

TEST_CASE("Caught in a torch beam, a nervous one gets out of it; lit and shot twice over, any learns to fear it",
          "[creature][light]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.fear > 0.7f && t.aggression > 0.3f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 8.0f, at, player));
    const auto beam = [&](const Creature& c)
    {
        SensedPlayer shining = Watching(1, player, c.Position());
        shining.torchOn = true;
        // At the middle of it, however near it has come
        shining.forward = glm::normalize(c.Position() + glm::vec3(0.0f, c.Anatomy().hipHeight * 0.8f, 0.0f) - (player + glm::vec3(0.0f, shining.height * 0.9f, 0.0f)));
        return std::vector<SensedPlayer>{shining};
    };
    bool lit = false;
    bool gotOut = false;
    harness.RunLive(4.0f, beam,
                    [&](const Creature& creature)
                    {
                        lit = lit || creature.Brain().LitBy() == 1;
                        gotOut = gotOut || creature.Brain().Current() == Behavior::Retreat;
                    });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(lit);
    CHECK(gotOut);

    // Lit, then shot
    const uint32_t bold = SeedWhere([](const CreatureTraits& t) { return t.fear < 0.3f && t.aggression > 0.6f; });
    REQUIRE(bold != 0);
    CreatureHarness second(bold);
    REQUIRE(OpenView(second, 8.0f, at, player));
    for (int round = 0; round < 2; ++round)
    {
        second.RunLive(1.0f, beam, [](const Creature&) {});
        second.creature->TakeDamage(second.creature->MaxHealth() * 0.02f, 1, player + glm::vec3(0.0f, 1.5f, 0.0f), second.time);
        second.RunLive(0.2f, beam, [](const Creature&) {});
        second.Run(1.0f, {Somebody(1, player)});
    }
    INFO("second's mind:" << MindOf(*second.creature));
    CHECK(second.creature->Brain().LightShy());
}

TEST_CASE("A hungry one finds a body and feeds on it, and feeding it sees and hears much less", "[creature][corpse]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.temperament == Temperament::Predator && t.aggression > 0.6f && t.fear < 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 body;
    REQUIRE(OpenView(harness, 6.0f, at, body));
    harness.bodies = {body};

    bool fed = false;
    harness.Run(12.0f, {}, {}, [&](const Creature& creature) { fed = fed || creature.Brain().Feeding(); });
    INFO("its mind:" << MindOf(*harness.creature));
    REQUIRE(fed);
    CHECK(Horizontal(harness.creature->Position(), body) < 1.8f);

    // Somebody walking past at eleven metres, lit, in the open
    CHECK(harness.creature->Brain().Feeding());
    const glm::vec3 past = body + glm::vec3(11.0f, 0.0f, 0.0f);
    glm::vec3 onMesh;
    REQUIRE(harness.nav.NearestPoint(past, 2.0f, onMesh));
    harness.Run(1.5f, {Somebody(1, onMesh)});
    const CreatureBrain::Track* track = harness.TrackOf(1);
    CHECK((track == nullptr || track->lastSeen < 0.0f));
}

TEST_CASE("Chasing somebody who ducks out of sight, it does not stop for a body on the way", "[creature][decide]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.stealth < 0.4f && t.aggression > 0.6f && t.fear < 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 12.0f, at, player));
    // A body a few metres off to one side
    glm::vec3 body;
    REQUIRE(harness.nav.NearestPoint(at + glm::vec3(3.0f, 0.0f, -2.0f), 2.0f, body));
    // Heard first, so it turns to them whatever it was doing
    Noise step;
    step.kind = NoiseKind::Footstep;
    step.reach = 20.0f;
    step.position = player;
    step.player = 1;
    harness.Run(3.0f, {Somebody(1, player)}, {step});
    INFO("start:" << MindOf(*harness.creature) << " exposure " << harness.TrackOf(1)->exposure << " " << harness.TrackOf(1)->sight.verdict << " field " << harness.TrackOf(1)->sight.field << " clear " << harness.TrackOf(1)->sight.clear << " seed " << seed << " " << Hunter(seed).Describe());
    REQUIRE(harness.TrackOf(1)->visible);
    harness.bodies = {body};

    // Round a corner
    const glm::vec3 round = player + glm::vec3(4.0f, 0.0f, 0.0f);
    bool fed = false;
    constexpr float dt = 1.0f / 60.0f;
    for (float t = 0.0f; t < 6.0f; t += dt)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({Somebody(1, round)});
        senses.clearLine = [](const glm::vec3&, const glm::vec3&) { return false; };
        harness.creature->Update(senses, harness.time, dt);
        fed = fed || harness.creature->Brain().Current() == Behavior::Feed;
    }
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK_FALSE(fed);
}

TEST_CASE("Shot in its cover, a stalker does not stay in it", "[creature][decide][stalk]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.stealth > 0.85f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));
    const auto watching = [&](const Creature& c) { return std::vector<SensedPlayer>{Watching(1, player, c.Position())}; };
    harness.RunLive(8.0f, watching, [](const Creature&) {});
    REQUIRE(harness.creature->Brain().Current() == Behavior::Stalk);
    const glm::vec3 hidden = harness.creature->Position();

    harness.creature->TakeDamage(Share(*harness.creature, 12.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    float furthest = 0.0f;
    bool answered = false;
    harness.RunLive(3.0f, watching,
                    [&](const Creature& creature)
                    {
                        furthest = std::max(furthest, glm::length(glm::vec2(creature.Position().x - hidden.x, creature.Position().z - hidden.z)));
                        const Behavior now = creature.Brain().Current();
                        answered = answered || now == Behavior::Hunt || now == Behavior::Attack || now == Behavior::Retreat;
                    });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(answered);
    CHECK(furthest > 2.0f);
}

TEST_CASE("Playing dead, a cunning one drags itself towards cover while nobody looks, and freezes when they do",
          "[creature][playdead]")
{
    const uint32_t seed = SeedWhere(
        [](const CreatureTraits& t)
        {
            const float cunning = 0.3f + 0.45f * t.stealth + 0.45f * t.patience;
            return cunning > 0.6f + 0.6f * t.fear + 0.15f && t.patience + t.stealth > 1.0f && t.aggression <= 0.5f;
        });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 7.0f, at, player));
    harness.Run(1.0f, {Somebody(1, player)});
    harness.creature->TakeDamage(Share(*harness.creature, 85.0f), 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
    harness.Run(0.5f, {Somebody(1, player)});
    INFO("its mind:" << MindOf(*harness.creature));
    REQUIRE(harness.creature->Brain().Current() == Behavior::PlayDead);

    // Looked at for a while
    bool movedWatched = false;
    harness.Run(3.0f, {Watching(1, player, at)}, {},
                [&](const Creature& creature) { movedWatched = movedWatched || creature.Brain().Intent().move; });
    CHECK_FALSE(movedWatched);

    SensedPlayer away = Watching(1, player, player + (player - at));
    bool crawled = false;
    harness.Run(3.0f, {away}, {},
                [&](const Creature& creature)
                {
                    crawled = crawled || (creature.Brain().Intent().move && creature.Brain().Intent().down);
                });
    CHECK(crawled);

    // They look back
    harness.Run(0.5f, {Watching(1, player, at)});
    bool movedAgain = false;
    harness.Run(1.5f, {Watching(1, player, at)}, {},
                [&](const Creature& creature) { movedAgain = movedAgain || creature.Brain().Intent().move; });
    CHECK_FALSE(movedAgain);
}

namespace
{
// The game's part in feeding, for a creature on its own
void TendBodies(CreatureHarness& harness, float dt)
{
    const CreatureIntent& intent = harness.creature->Brain().Intent();
    const int self = harness.creature->NetId();
    for (BodySense& body : harness.bodies)
    {
        if (intent.eat == body.id)
        {
            body.meat = std::max(body.meat - dt / 30.0f, 0.0f);
        }
        if (intent.carry == body.id)
        {
            body.carriedBy = self;
            body.at = harness.creature->Position() + harness.creature->Forward() * 1.0f;
        }
        else if (body.carriedBy == self)
        {
            body.carriedBy = -1;
        }
    }
}

template <typename Watch>
void RunFeeding(CreatureHarness& harness, float seconds, const std::vector<SensedPlayer>& players, Watch&& watch)
{
    constexpr float dt = 1.0f / 60.0f;
    for (float t = 0.0f; t < seconds; t += dt)
    {
        harness.time += dt;
        harness.creature->Update(harness.Senses(players), harness.time, dt);
        TendBodies(harness, dt);
        watch(*harness.creature);
    }
}

} // namespace

TEST_CASE("Eating a body uses it up -- it mends nothing -- and one picked clean is left alone", "[creature][corpse]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.temperament == Temperament::Predator && t.aggression > 0.6f && t.fear < 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 where;
    REQUIRE(OpenView(harness, 6.0f, at, where));
    harness.creature->TakeDamage(Share(*harness.creature, 50.0f), -1, where, harness.time);
    const float hurt = harness.creature->Health();
    BodySense body(where);
    body.id = 7;
    harness.bodies = {body};

    bool ate = false;
    RunFeeding(harness, 70.0f, {}, [&](const Creature& creature) { ate = ate || creature.Brain().Intent().eat == 7; });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(ate);
    CHECK(harness.creature->Health() <= hurt);
    CHECK(harness.bodies[0].meat < 0.3f);

    bool again = false;
    RunFeeding(harness, 20.0f, {}, [&](const Creature& creature) { again = again || creature.Brain().Intent().eat == 7; });
    CHECK_FALSE(again);
}

TEST_CASE("Feeding, and somebody turns up a way off: it drags the body away out of their sight", "[creature][corpse]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t)
                                    { return t.temperament == Temperament::Predator && t.aggression > 0.6f && t.fear < 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 where;
    REQUIRE(OpenView(harness, 6.0f, at, where));
    BodySense body(where);
    body.id = 3;
    harness.bodies = {body};
    RunFeeding(harness, 8.0f, {}, [](const Creature&) {});
    REQUIRE(harness.creature->Brain().Feeding());

    // Somebody ten metres off, heard, looking elsewhere
    glm::vec3 them;
    REQUIRE(harness.nav.NearestPoint(where + glm::vec3(0.0f, 0.0f, -10.0f), 3.0f, them));
    SensedPlayer somebody = Somebody(1, them);
    somebody.forward = glm::vec3(0.0f, 0.0f, -1.0f);
    Noise step;
    step.kind = NoiseKind::Footstep;
    step.reach = 20.0f;
    step.position = them;
    step.player = 1;
    harness.Run(0.1f, {somebody}, {step});
    bool carried = false;
    RunFeeding(harness, 10.0f, {somebody}, [&](const Creature& creature) { carried = carried || creature.Brain().Intent().carry == 3; });
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(carried);
    CHECK(glm::length(glm::vec2(harness.bodies[0].at.x - where.x, harness.bodies[0].at.z - where.z)) > 3.0f);
}

TEST_CASE("Somebody walking straight up to one gets a reaction before they are on top of it", "[creature][close]")
{
    // Any creature, of any temperament
    const int mode = GENERATE(0, 1, 2);
    const float pace = mode == 1 ? 5.0f : (mode == 2 ? 0.9f : 1.6f);
    const float stepReach = mode == 1 ? NoiseReach::kFootstepSprint : (mode == 2 ? NoiseReach::kFootstepCrouch : NoiseReach::kFootstepWalk);
    const float stepEvery = mode == 1 ? 0.3f : 0.5f;
    const float sighted = mode == 2 ? 1.0f : (mode == 1 ? 0.6f : 2.0f);
    INFO((mode == 0 ? "walking" : (mode == 1 ? "running" : "creeping, crouched in the dark")));
    int quiet = 0;
    std::string who;
    for (uint32_t seed = 1; seed <= 30; ++seed)
    {
        CreatureHarness harness(CreatureTraits::FromSeed(seed));
        glm::vec3 at;
        glm::vec3 start;
        if (!OpenView(harness, 12.0f, at, start))
        {
            continue;
        }
        glm::vec3 feet = start;
        glm::vec3 creatureWas = harness.creature->Position();
        bool reacted = false;
        float reactedAt = 1.0e9f;
        float closestUnanswered = 1.0e9f;
        std::string doing;
        constexpr float dt = 1.0f / 60.0f;
        float sinceStep = 0.0f;
        float clearFor = 1.0f;
        for (float t = 0.0f; t < 12.0f; t += dt)
        {
            harness.time += dt;
            const Creature& creature = *harness.creature;
            // Walking at it, looking at it, until they are a stride off
            glm::vec3 toward{creature.Position().x - feet.x, 0.0f, creature.Position().z - feet.z};
            const float gap = glm::length(toward);
            SensedPlayer player = mode == 2 ? Somebody(1, feet, 1.1f, 0.25f) : Somebody(1, feet);
            std::vector<Noise> noises;
            if (gap > 1.2f && !reacted)
            {
                const glm::vec3 step = toward / gap * (pace * dt);
                feet += step;
                player.velocity = step / dt;
                sinceStep += dt;
                if (sinceStep > stepEvery)
                {
                    sinceStep = 0.0f;
                    Noise footstep;
                    footstep.kind = NoiseKind::Footstep;
                    footstep.position = feet;
                    footstep.reach = stepReach;
                    footstep.player = 1;
                    noises.push_back(footstep);
                }
            }
            player.feet = feet;
            player.forward = gap > 1e-3f ? toward / gap : glm::vec3(0.0f, 0.0f, -1.0f);
            harness.creature->Update(harness.Senses({player}, noises), harness.time, dt);

            const Behavior now = creature.Brain().Current();
            const float after = glm::length(glm::vec2(creature.Position().x - feet.x, creature.Position().z - feet.z));
            const bool moved = glm::distance(creature.Position(), creatureWas) > 0.8f;
            const bool answering = now == Behavior::Attack || now == Behavior::Hunt || now == Behavior::Retreat ||
                                   now == Behavior::Avoid || now == Behavior::Warn || creature.Brain().Intent().strikeTarget == 1 ||
                                   creature.Brain().CurrentGoal().rfind("getting away", 0) == 0 ||
                                   creature.Brain().CurrentGoal().rfind("backing away", 0) == 0;
            (void)moved;
            if (!reacted && answering)
            {
                reacted = true;
                reactedAt = after;
            }
            doing = BehaviorName(now);
            // Nothing stops this player walking through a wall, so only with none between them
            const glm::vec3 chest = feet + glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::vec3 toEye = creature.Eye() - chest;
            const bool walled = glm::length(toEye) > 0.05f && harness.physics.RayCastStatic(chest, glm::normalize(toEye), glm::length(toEye));
            clearFor = walled ? 0.0f : clearFor + dt;
            closestUnanswered = reacted || clearFor < 0.45f ? closestUnanswered : std::min(closestUnanswered, after);
        }
        if (closestUnanswered < sighted)
        {
            ++quiet;
            who += "\n  seed " + std::to_string(seed) + " (" + CreatureTraits::FromSeed(seed).Describe() + "): " +
                   (reacted ? "only at " + std::to_string(reactedAt).substr(0, 4) + " m" : "never, still " + doing);
            for (const CreatureBrain::TimelineEntry& entry : harness.creature->Brain().Timeline())
            {
                who += "\n      " + std::to_string(entry.time).substr(0, 5) + "  " + entry.what;
            }
            if (const CreatureBrain::Track* track = harness.TrackOf(1))
            {
                who += std::string("\n      sight: ") + track->sight.verdict + " eyes " + std::to_string(harness.creature->Anatomy().eyes);
            }
        }
    }
    INFO("let them walk right up:" << who);
    CHECK(quiet == 0);
}

TEST_CASE("Hunting together: with another of its kind at them, a stalker goes round behind them, the far side from the other", "[creature][stalk][pack]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.stealth > 0.85f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));
    const auto watching = [&](const Creature& c) { return std::vector<SensedPlayer>{Watching(1, player, c.Position())}; };
    harness.RunLive(8.0f, watching, [](const Creature&) {});
    REQUIRE(harness.creature->Brain().Current() == Behavior::Stalk);
    // Another of its kind at them, out in front of them
    const glm::vec3 toThis = glm::normalize(glm::vec3(harness.creature->Position().x - player.x, 0.0f, harness.creature->Position().z - player.z));
    const glm::vec3 side{-toThis.z, 0.0f, toThis.x};
    CreatureSenses::Kin partner;
    partner.position = player + side * 3.0f;
    partner.doing = Behavior::Attack;
    partner.target = 1;
    partner.knowsWhere = true;
    partner.targetAt = player;
    constexpr float dt = 1.0f / 60.0f;
    bool behind = false;
    for (float t = 0.0f; t < 4.0f && !behind; t += dt)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses(watching(*harness.creature));
        senses.kin = {partner};
        harness.creature->Update(senses, harness.time, dt);
        const CreatureBrain& brain = harness.creature->Brain();
        if (brain.Current() == Behavior::Stalk && brain.HasCoverPoint())
        {
            const glm::vec3 to = brain.CoverPoint() - player;
            behind = glm::dot(glm::normalize(glm::vec3(to.x, 0.0f, to.z) + glm::vec3(1e-4f)), side) < -0.5f;
        }
    }
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(behind);
}

TEST_CASE("A long way from everybody, a hunter works its way back to within reach of them", "[creature][roam]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.aggression > 0.5f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 people;
    REQUIRE(OpenView(harness, 14.0f, at, people));
    // As far from there as the map lets it start
    glm::vec3 start = harness.creature->Position();
    uint32_t draw = 5;
    for (int i = 0; i < 200; ++i)
    {
        glm::vec3 point;
        if (harness.nav.RandomPointNear({0.0f, 0.0f, 0.0f}, 60.0f, draw, point) && Horizontal(point, people) > Horizontal(start, people))
        {
            start = point;
        }
    }
    REQUIRE(Horizontal(start, people) > 34.0f);
    harness.creature->SetShownState(start, 0.0f, 0.0f, 0.0f, true);
    constexpr float dt = 1.0f / 60.0f;
    float nearest = 1.0e9f;
    for (float t = 0.0f; t < 45.0f && nearest > 32.0f; t += dt)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({});
        senses.drawn = true;
        senses.drawnTo = people;
        harness.creature->Update(senses, harness.time, dt);
        nearest = std::min(nearest, Horizontal(harness.creature->Position(), people));
    }
    INFO("from " << Horizontal(start, people) << " m; its mind:" << MindOf(*harness.creature));
    CHECK(nearest <= 32.0f);
}

TEST_CASE("In the dark at the edge of somebody's view, a stalker holds dead still, and not for ever", "[creature][stalk]")
{
    const uint32_t seed = SeedWhere([](const CreatureTraits& t) { return t.stealth > 0.85f && t.aggression > 0.5f && t.fear < 0.6f; });
    REQUIRE(seed != 0);
    CreatureHarness harness(seed);
    glm::vec3 at;
    glm::vec3 player;
    REQUIRE(OpenView(harness, 14.0f, at, player));
    constexpr float dt = 1.0f / 60.0f;
    float held = 0.0f;
    float longest = 0.0f;
    float moved = 0.0f;
    for (float t = 0.0f; t < 25.0f; t += dt)
    {
        harness.time += dt;
        const glm::vec3 before = harness.creature->Position();
        // Looking a little to one side of it, whatever it does
        SensedPlayer person = Watching(1, player, before);
        person.forward = glm::angleAxis(glm::radians(32.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * person.forward;
        CreatureSenses senses = harness.Senses({person});
        senses.lightAt = [](const glm::vec3&) { return 0.05f; };
        harness.creature->Update(senses, harness.time, dt);
        const bool holding = harness.creature->Brain().HoldingStill() && harness.creature->Brain().Current() == Behavior::Stalk;
        held = holding ? held + dt : 0.0f;
        longest = std::max(longest, held);
        // Once it has had time to stop
        if (held > 0.6f)
        {
            moved += Horizontal(before, harness.creature->Position());
        }
    }
    INFO("held for " << longest << " s, moved " << moved << " m; its mind:" << MindOf(*harness.creature));
    CHECK(longest > 1.0f);
    CHECK(longest < 6.0f);
    CHECK(moved < 0.3f);
}

TEST_CASE("In a storm, a creature goes in under a roof and keeps in", "[creature][weather]")
{
    CreatureHarness harness(7);
    const auto ceilingAt = [&](const glm::vec3& at)
    {
        const RayHit roof = harness.physics.RayCastStatic(at + glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 6.0f);
        return roof ? roof.distance + 0.4f : 0.0f;
    };
    REQUIRE(ceilingAt(harness.creature->Position()) < 1.9f);
    constexpr float dt = 1.0f / 60.0f;
    bool inside = false;
    for (float t = 0.0f; t < 40.0f && !inside; t += dt)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({});
        senses.storm = 1.0f;
        senses.ceilingAt = ceilingAt;
        harness.creature->Update(senses, harness.time, dt);
        inside = ceilingAt(harness.creature->Position()) > 1.9f;
    }
    INFO("its mind:" << MindOf(*harness.creature));
    CHECK(inside);
}

TEST_CASE("Shot at in the open, a big hunter goes for the shooter without changing its mind on the way", "[creature][decide]")
{
    int tried = 0;
    for (uint32_t seed = 1; seed < 4000 && tried < 6; ++seed)
    {
        if (CreatureCapabilities::From(CreatureAnatomy::FromSeed(seed)).size != SizeClass::Large)
        {
            continue;
        }
        ++tried;
        CreatureTraits traits = CreatureTraits::FromSeed(seed);
        traits.temperament = Temperament::Predator;
        CreatureHarness harness(traits, {0.0f, 0.0f, -30.0f});
        SensedPlayer player = Somebody(0, {0.0f, 0.0f, 0.0f});
        player.open = 1.0f;
        float nextShot = 3.0f;
        float firstAttack = -1.0f;
        int changes = 0;
        Behavior last = harness.creature->Brain().Current();
        while (harness.time < 30.0f && firstAttack < 0.0f)
        {
            const glm::vec3 at = harness.creature->Position();
            player.forward = glm::normalize(glm::vec3(at.x, 0.0f, at.z) + glm::vec3(1e-4f));
            harness.Run(1.0f / 60.0f, {player});
            if (harness.time > nextShot && Horizontal(at, player.feet) < 40.0f)
            {
                harness.creature->TakeDamage(harness.creature->MaxHealth() * 0.025f, 0, player.feet + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
                nextShot = harness.time + 1.5f;
            }
            const Behavior now = harness.creature->Brain().Current();
            // From the first shot at it
            changes += now != last && nextShot > 3.1f ? 1 : 0;
            last = now;
            if (now == Behavior::Attack)
            {
                firstAttack = harness.time;
            }
        }
        INFO("seed " << seed << ", " << changes << " changes of mind" << MindOf(*harness.creature));
        CHECK(firstAttack > 0.0f);
        CHECK(firstAttack < 14.0f);
        CHECK(changes <= 2);
    }
    CHECK(tried == 6);
}

TEST_CASE("A leap at somebody gets there by the time its blow lands", "[creature][attack]")
{
    int leaps = 0;
    int landed = 0;
    for (const uint32_t seed : {2u, 5u, 8u, 11u, 23u, 31u, 42u, 57u})
    {
        CreatureHarness harness(seed);
        const float reach = harness.creature->Capabilities().strikeReach;
        glm::vec3 at;
        glm::vec3 player;
        REQUIRE(OpenView(harness, std::max(reach + 2.0f, 4.0f), at, player));
        harness.creature->Brain().Force(Behavior::Attack, 1, harness.time, 6.0f);
        harness.Run(3.0f, {Somebody(1, player)}, {},
                    [&](const Creature& creature)
                    {
                        const CreatureIntent& intent = creature.Brain().Intent();
                        if (intent.strikeTarget == 1 && intent.strikeKind == AttackKind::Lunge)
                        {
                            ++leaps;
                            const glm::vec3 apart = creature.Position() - player;
                            landed += glm::length(glm::vec2(apart.x, apart.z)) < reach + 0.8f ? 1 : 0;
                        }
                    });
    }
    INFO(landed << " of " << leaps << " leaps landed");
    CHECK(leaps >= 4);
    CHECK(landed == leaps);
}

TEST_CASE("One that has it in mind goes to the switch and puts the lights out, once", "[creature][power]")
{
    CreatureHarness harness(5);
    glm::vec3 at;
    glm::vec3 there;
    REQUIRE(OpenView(harness, 6.0f, at, there));
    CreatureSenses::Switch power;
    power.building = 3;
    power.at = there;
    power.panel = there + glm::vec3(0.0f, 1.3f, -0.75f);
    power.on = true;
    power.people = true;
    harness.creature->Brain().Force(Behavior::Darken, -1, harness.time, 30.0f);
    int times = 0;
    float from = 1.0e9f;
    constexpr float dt = 1.0f / 60.0f;
    for (int tick = 0; tick < 60 * 20; ++tick)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({});
        senses.switches = {power};
        harness.creature->Update(senses, harness.time, dt);
        if (harness.creature->Brain().Intent().putOut == 3)
        {
            ++times;
            power.on = false;
            from = glm::distance(harness.creature->Position(), there);
        }
    }
    INFO(MindOf(*harness.creature));
    CHECK(times == 1);
    CHECK(from < 1.6f);
    CHECK(harness.creature->Brain().Current() != Behavior::Darken);
}

TEST_CASE("One leaves something of theirs where they will come by it, and waits out of sight of it", "[creature][bait]")
{
    CreatureHarness harness(5);
    glm::vec3 at;
    glm::vec3 lies;
    REQUIRE(OpenView(harness, 5.0f, at, lies));
    SensedPlayer player = Somebody(1, lies);
    // Known to be about, out of its sight
    glm::vec3 them{0.0f};
    bool hidden = false;
    uint32_t pick = 3;
    for (int i = 0; i < 400 && !hidden; ++i)
    {
        hidden = harness.nav.RandomPointNear(lies, 16.0f, pick, them) && glm::distance(them, lies) > 8.0f && glm::distance(them, lies) < 18.0f && them.y < 0.5f &&
                 !harness.Clear(them + glm::vec3(0.0f, 1.6f, 0.0f), lies + glm::vec3(0.0f, 0.5f, 0.0f)) &&
                 !harness.Clear(them + glm::vec3(0.0f, 1.6f, 0.0f), lies + glm::vec3(0.0f, 1.4f, 0.0f));
    }
    REQUIRE(hidden);
    player.feet = them;
    player.hidden = true;
    CreatureSenses::Thing thing{4, lies};
    // Heard about there first, so that it knows where they are
    Noise steps;
    steps.kind = NoiseKind::Footstep;
    steps.reach = 45.0f;
    steps.player = 1;
    steps.position = them;
    harness.Run(0.6f, {player}, {steps});
    harness.creature->SetShownState(at, 0.0f, 0.0f, 0.0f, true);
    harness.creature->Brain().Force(Behavior::Bait, 1, harness.time, 40.0f);
    int carrying = -1;
    bool taken = false;
    bool left = false;
    bool waited = false;
    constexpr float dt = 1.0f / 60.0f;
    for (int tick = 0; tick < 60 * 60 && !waited; ++tick)
    {
        harness.time += dt;
        CreatureSenses senses = harness.Senses({player}, tick % 60 == 0 && !left ? std::vector<Noise>{steps} : std::vector<Noise>{});
        senses.carrying = carrying;
        if (carrying < 0)
        {
            senses.things = {thing};
        }
        harness.creature->Update(senses, harness.time, dt);
        const CreatureIntent& intent = harness.creature->Brain().Intent();
        if (intent.take == 4)
        {
            CHECK(glm::distance(harness.creature->Position(), thing.at) < 3.0f);
            carrying = 4;
            taken = true;
        }
        if (intent.putDown && carrying >= 0)
        {
            carrying = -1;
            left = true;
            thing.at = harness.creature->Position();
        }
        waited = left && harness.creature->Brain().Current() == Behavior::Ambush;
    }
    INFO(MindOf(*harness.creature));
    INFO("they are at " << them.x << " " << them.y << " " << them.z << ", it lay at " << lies.x << " " << lies.y << " " << lies.z);
    CHECK(taken);
    CHECK(left);
    CHECK(waited);
    const float away = glm::distance(thing.at, them);
    CHECK(away > 5.0f);
    CHECK(away < 19.0f);
}

TEST_CASE("What spawn_creature offers next fits what is typed already", "[creature][console]")
{
    const auto offered = [](std::vector<std::string> typed)
    {
        typed.insert(typed.begin(), "spawn_creature");
        std::vector<std::string> words;
        for (const Console::CommandInfo& each : SpawnWords(typed))
        {
            CHECK_FALSE(each.description.empty());
            CHECK(std::find(words.begin(), words.end(), each.name) == words.end());
            words.push_back(each.name);
        }
        return words;
    };
    const auto in = [](const std::vector<std::string>& words, const std::string& word) { return std::find(words.begin(), words.end(), word) != words.end(); };
    const std::vector<std::string> first = offered({});
    for (const char* word : {"giant", "leviathan", "tiny", "person", "asleep", "pack", "ahead", "ember"})
    {
        INFO(word);
        CHECK(in(first, word));
    }
    // One size, one body
    CHECK_FALSE(in(offered({"big"}), "small"));
    CHECK_FALSE(in(offered({"big"}), "giant"));
    CHECK(in(offered({"big"}), "crawler"));
    // A giant's own shapes and nothing of a creature's
    const std::vector<std::string> giant = offered({"giant"});
    CHECK(in(giant, "heavy"));
    CHECK(in(giant, "light"));
    CHECK_FALSE(in(giant, "tiny"));
    CHECK_FALSE(in(giant, "eel"));
    const std::vector<std::string> leviathan = offered({"leviathan"});
    CHECK(in(leviathan, "eel"));
    CHECK_FALSE(in(leviathan, "light"));
    for (const std::string& word : Giant::Shapes(GiantKind::Walker))
    {
        CHECK(Giant::IsShape(word));
    }
    CHECK(offered({"pack"}) == std::vector<std::string>{"2", "3", "4", "5"});
    CHECK(in(offered({"giant", "ahead"}), "90"));
}

TEST_CASE("No creature has a stub of a tail or anything hanging behind", "[creature][anatomy]")
{
    for (uint32_t seed = 1; seed <= 3000; ++seed)
    {
        const CreatureAnatomy a = CreatureAnatomy::FromSeed(seed);
        INFO("seed " << seed);
        CHECK((a.tailLength == 0.0f || a.tailLength >= 0.85f * a.length));
        for (const LegPair& pair : a.legs)
        {
            CHECK((!pair.held || pair.along <= 0.6f));
        }
    }
}

TEST_CASE("Giants and leviathans come in many shapes", "[creature][giant]")
{
    for (const GiantKind kind : {GiantKind::Walker, GiantKind::Swimmer})
    {
        std::map<std::string, int> found;
        for (uint32_t seed = 1; seed <= 2000; ++seed)
        {
            ++found[Giant::ShapeOf(kind, seed * 7919u)];
        }
        CHECK(found.size() == Giant::Shapes(kind).size());
        for (const auto& [shape, count] : found)
        {
            INFO(shape << " " << count);
            CHECK(count < (kind == GiantKind::Walker ? 2000 * 2 / 5 : 2000 / 5));
        }
    }
}

TEST_CASE("Shot at while it watches somebody, a creature goes for them or is gone, and does not stand there", "[creature][decide]")
{
    std::string text;
    int stood = 0;
    int many = 0;
    int wentFor = 0;
    int reached = 0;
    for (uint32_t seed = 1; seed <= 40; ++seed)
    {
        CreatureHarness harness(CreatureTraits::FromSeed(seed));
        glm::vec3 at;
        glm::vec3 player;
        if (!OpenView(harness, 11.0f, at, player))
        {
            continue;
        }
        std::vector<SensedPlayer> players{Somebody(1, player)};
        // Watched, it knows they are there
        const auto facing = [&] { players[0].gunUp = true; players[0].forward = glm::normalize(harness.creature->Position() + glm::vec3(0.0f, 0.8f, 0.0f) - players[0].feet - glm::vec3(0.0f, 1.6f, 0.0f)); };
        facing();
        bool quiet = false;
        for (int step = 0; step < 60 && !quiet; ++step)
        {
            harness.Run(0.1f, players);
            facing();
            const Behavior now = harness.creature->Brain().Current();
            quiet = step > 8 && (now == Behavior::Observe || now == Behavior::Stalk || now == Behavior::Warn || now == Behavior::Avoid || now == Behavior::Ambush);
        }
        if (!quiet)
        {
            continue;
        }
        ++many;
        const Behavior was = harness.creature->Brain().Current();
        const glm::vec3 from = harness.creature->Position();
        float moved2 = 0.0f;
        std::string did;
        Behavior last = was;
        float died = -1.0f;
        bool went = false;
        bool struck = false;
        for (int shot = 0; shot < 30 && died < 0.0f; ++shot)
        {
            harness.creature->TakeDamage(harness.creature->MaxHealth() * 0.045f, 1, player + glm::vec3(0.0f, 1.5f, 0.0f), harness.time);
            Noise bang;
            bang.kind = NoiseKind::Gunshot;
            bang.reach = NoiseReach::kGunshot;
            bang.position = player + glm::vec3(0.0f, 1.5f, 0.0f);
            bang.player = 1;
            harness.Run(0.25f, players, {bang});
            facing();
            const Behavior now = harness.creature->Brain().Current();
            went = went || (shot < 2 && now == Behavior::Hunt);
            struck = struck || now == Behavior::Attack;
            if (now != last)
            {
                did += std::string(" ") + std::to_string(shot * 0.25f).substr(0, 4) + ":" + BehaviorName(now);
                last = now;
            }
            moved2 = shot == 7 ? Horizontal(harness.creature->Position(), from) : moved2;
            died = harness.creature->Alive() ? -1.0f : shot * 0.25f;
        }
        wentFor += went ? 1 : 0;
        reached += went && struck ? 1 : 0;
        stood += moved2 < 1.5f ? 1 : 0;
        text += std::to_string(seed) + " " + BehaviorName(was) + " moved in 2 s " + std::to_string(moved2).substr(0, 4) + (moved2 < 1.5f ? " STOOD" : "") + did + " died " + std::to_string(died).substr(0, 4) + " " +
                harness.creature->Brain().Traits().Describe().substr(0, 60) + "\n";
    }
    INFO(stood << " of " << many << " stood; " << reached << " of " << wentFor << " that went for them got there\n" << text);
    CHECK(many >= 20);
    CHECK(stood <= many / 10);
    CHECK(wentFor >= many / 2);
    CHECK(reached >= wentFor * 7 / 10);
}
