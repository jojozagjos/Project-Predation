#include "Game/Creature/CreatureBrain.h"
#include "Game/Creature/TacticLearner.h"

#include <catch2/catch_test_macros.hpp>

using namespace pred;

// What the brood learns over a match

TEST_CASE("The brood leans towards what has worked and away from what has cost it", "[creature][learning]")
{
    TacticLearner learned;
    CHECK(learned.Weight(TacticLearner::Charge) == 1.0f);
    CHECK(learned.Weight(TacticLearner::Of(Behavior::Roam)) == 1.0f);

    // Charging gets them shot
    for (int i = 0; i < 6; ++i)
    {
        learned.Reward(TacticLearner::Of(Behavior::Hunt), -1.0f);
        learned.Reward(TacticLearner::Of(Behavior::Stalk), 1.0f);
    }
    CHECK(learned.Weight(TacticLearner::Charge) < 0.85f);
    CHECK(learned.Weight(TacticLearner::Shadow) > 1.15f);
    // Never written off, never certain
    CHECK(learned.Weight(TacticLearner::Charge) >= 0.6f);
    CHECK(learned.Weight(TacticLearner::Shadow) <= 1.4f);
    // What was never tried is left alone
    CHECK(learned.Weight(TacticLearner::LieInWait) == 1.0f);
    CHECK(learned.Tries(TacticLearner::Shadow) == 6);

    for (int i = 0; i < 12; ++i)
    {
        learned.Reward(TacticLearner::Charge, 1.0f);
    }
    CHECK(learned.Weight(TacticLearner::Charge) > 1.1f);

    learned.Reset();
    CHECK(learned.Weight(TacticLearner::Charge) == 1.0f);
}

#include "Game/Creature/CreatureTraits.h"
#include "Game/Creature/CreatureTuning.h"

#include <bitset>
#include <map>

TEST_CASE("Every creature has habits of its own, as many and as likely as creatures.json says", "[creature][quirks]")
{
    const CreatureTuning original = Tuning();
    std::map<uint16_t, int> kinds;
    for (uint32_t seed = 1; seed <= 400; ++seed)
    {
        const CreatureTraits traits = CreatureTraits::FromSeed(seed);
        INFO("seed " << seed);
        CHECK(std::bitset<16>(traits.quirks).count() == 2);
        CHECK_FALSE((traits.Has(Quirk::Silent) && traits.Has(Quirk::Knocker)));
        CHECK_FALSE((traits.Has(Quirk::LightChaser) && traits.Has(Quirk::LightShy)));
        ++kinds[traits.quirks];
        // The same seed, the same habits, every time
        CHECK(CreatureTraits::FromSeed(seed).quirks == traits.quirks);
    }
    // Plenty of different pairs among four hundred
    CHECK(kinds.size() > 30);

    // A habit weighted 0 is had by nobody
    CreatureTuning tuned = original;
    tuned.quirkWeights[static_cast<size_t>(Quirk::Knocker)] = 0.0f;
    tuned.quirksPerCreature = 1;
    SetTuning(tuned);
    for (uint32_t seed = 1; seed <= 200; ++seed)
    {
        const CreatureTraits traits = CreatureTraits::FromSeed(seed);
        CHECK_FALSE(traits.Has(Quirk::Knocker));
        CHECK(std::bitset<16>(traits.quirks).count() == 1);
    }
    SetTuning(original);
}

TEST_CASE("The creatures learn what people do, and it is kept", "[creature][learn]")
{
    TacticLearner learned;
    for (int i = 0; i < 40; ++i)
    {
        learned.SawShoot(25.0f);
        learned.SawMoving(true, true, 10.0f);
    }
    learned.SawHide();
    learned.SawHide();
    CHECK(learned.Crew().range > 20.0f);
    CHECK(learned.Crew().hides > 0.35f);
    CHECK(learned.Suits(Behavior::Hunt) < 0.85f);
    CHECK(learned.Suits(Behavior::Flank) > 1.15f);
    CHECK(learned.Suits(Behavior::Ambush) > 1.2f);
    TacticLearner again;
    again.FromJson(learned.ToJson());
    CHECK(std::abs(again.Crew().range - learned.Crew().range) < 0.01f);
    CHECK(again.Crew().shots == 40);
    again.Reset();
    CHECK(again.Suits(Behavior::Hunt) == 1.0f);
}

TEST_CASE("A crew that keeps hiding in lockers finds more of them opened at the next place", "[creature]")
{
    TacticLearner learned;
    CHECK(TacticLearner::LockersOpened(learned.Crew().hides) == 0.0f);
    float was = 0.0f;
    for (int i = 0; i < 8; ++i)
    {
        learned.SawHide();
        const float share = TacticLearner::LockersOpened(learned.Crew().hides);
        CHECK(share >= was);
        was = share;
    }
    // Most of them, never all
    CHECK(was > 0.5f);
    CHECK(was <= 0.8f);
}
