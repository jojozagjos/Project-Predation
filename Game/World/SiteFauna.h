#pragma once

#include "Game/Creature/CreatureAnatomy.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{
struct SitePlan;

// What lives at a site
struct SiteFauna
{
    // Nothing; something that lives here, its lair somewhere on the site
    enum class Presence : uint8_t
    {
        None,
        Lives,
        Passing
    };
    Presence presence = Presence::None;

    ColourFamily family = ColourFamily::Slate;
    CreatureSize size = CreatureSize::Usual;
    BodyPlan plan = BodyPlan::Quadruped;
    int count = 0;
    float danger = 0.0f;
    // As a scale for its health and its blows
    float Toughness() const { return 0.75f + 0.58f * danger; }
    uint32_t SeedOf(int one) const;

    // Where it lives
    enum class Lair : uint8_t
    {
        None,
        Building,
        Cave,
        Outside
    };
    Lair lair = Lair::None;
    glm::vec3 lairAt{0.0f};
    int lairBuilding = -1;
    int lairCave = -1;

    // What it is doing when the crew lands
    enum class Doing : uint8_t
    {
        Prowling,
        Sleeping,
        Feeding
    };
    Doing doing = Doing::Prowling;

    uint32_t seed = 0;

    // Or a giant (Giant)
    bool giant = false;
    bool giantSwims = false;
    uint32_t giantSeed = 0;
    glm::vec2 giantAt{0.0f};

    // What a test asks for (site_fauna), over what the site's seed draws
    struct Wanted
    {
        int presence = -1; // Presence
        int size = -1;     // CreatureSize
        int lair = -1;     // Lair: Building, Cave or Outside
        int doing = -1;
        int giant = -1;    // 0 none, 1 one
        // Work is wanted there
        bool work = false;
    };

    static SiteFauna Plan(const SitePlan& site, const std::string& biome, float farOut, uint32_t seed, const Wanted& wanted = {});

    bool Any() const { return giant || (presence != Presence::None && count > 0); }
    std::string Describe() const;
};

const char* SitePresenceName(SiteFauna::Presence presence);

} // namespace pred
