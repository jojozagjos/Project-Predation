#include "Game/World/Signs.h"

#include "Engine/Render/MeshSimplify.h"
#include "Engine/Render/Sdf.h"
#include "Engine/Render/SurfaceNets.h"
#include "Game/World/SiteFauna.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{

namespace Signs
{

namespace
{

constexpr float kTau = 6.28318530718f;

// SplitMix64, as the sites are planned with: the same sequence on every machine.
struct Random
{
    uint64_t state;
    explicit Random(uint64_t seed) : state(seed) {}
    uint64_t Next()
    {
        uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float Unit() { return static_cast<float>(Next() >> 40) / static_cast<float>(1ull << 24); }
    float Range(float a, float b) { return a + (b - a) * Unit(); }
};

} // namespace

std::vector<Formation> Make(uint32_t seed, float strength, const SitePlan& plan, const SiteTerrain& terrain, const SiteFauna& fauna)
{
    std::vector<Formation> formations;
    if (strength <= 0.0f || !fauna.Any())
    {
        return formations;
    }
    Random random((static_cast<uint64_t>(seed) << 35) ^ 0x516A5ull);
    // Where they gather: round the lair -- out on the land, the lair itself; in a building or a cave, the ground outside its way in --
    // or, for one only passing, along a line across the site.
    glm::vec3 centre = plan.origin + glm::vec3(plan.size * 0.5f, 0.0f, plan.size * 0.5f);
    glm::vec3 along{1.0f, 0.0f, 0.0f};
    bool knot = false;
    if (fauna.lair == SiteFauna::Lair::Outside)
    {
        centre = fauna.lairAt;
        knot = true;
    }
    else if (fauna.lair == SiteFauna::Lair::Cave && fauna.lairCave >= 0 && fauna.lairCave < static_cast<int>(plan.caves.size()))
    {
        const SitePlan::Cave& cave = plan.caves[static_cast<size_t>(fauna.lairCave)];
        centre = cave.mouth + cave.out * 14.0f;
    }
    else if (fauna.lair == SiteFauna::Lair::Building && fauna.lairBuilding >= 0)
    {
        // Outside the building, the side towards its lair.
        const glm::vec3 lair = fauna.lairAt;
        const glm::vec3 away = glm::vec3(lair.x - centre.x, 0.0f, lair.z - centre.z);
        centre = lair + (glm::length(away) > 1.0f ? glm::normalize(away) : glm::vec3(1.0f, 0.0f, 0.0f)) * 22.0f;
    }
    else
    {
        const float angle = random.Range(0.0f, kTau);
        along = {std::cos(angle), 0.0f, std::sin(angle)};
    }
    const bool passing = fauna.presence == SiteFauna::Presence::Passing;
    const int wanted = passing ? 1 + static_cast<int>(random.Unit() * 2.0f) : 2 + static_cast<int>(strength * 2.5f * random.Unit() + strength);
    const float reach = SiteTerrain::kRoam + 10.0f;
    for (int tries = 0; tries < wanted * 40 && static_cast<int>(formations.size()) < wanted; ++tries)
    {
        glm::vec2 at;
        if (passing)
        {
            // Along its way across, a little either side of it.
            const float t = random.Range(-0.45f, 0.45f) * plan.size;
            at = glm::vec2(centre.x + along.x * t - along.z * random.Range(-8.0f, 8.0f), centre.z + along.z * t + along.x * random.Range(-8.0f, 8.0f));
        }
        else
        {
            // The first by where it lives (its knot, a few metres off: not over it), the rest round it.
            const float out = formations.empty() && knot ? random.Range(6.0f, 10.0f) : random.Range(12.0f, 38.0f);
            const float angle = random.Range(0.0f, kTau);
            at = glm::vec2(centre.x + std::cos(angle) * out, centre.z + std::sin(angle) * out);
        }
        if (at.x < plan.origin.x - reach || at.y < plan.origin.z - reach || at.x > plan.origin.x + plan.size + reach || at.y > plan.origin.z + plan.size + reach)
        {
            continue;
        }
        // (On the site's own ground as much as the wild round it -- it lives here -- but not on the shuttle's pad, nor up a slope, in
        // water, in a building or far past where anybody goes.)
        if (terrain.GroundNormal(at.x, at.y).y < 0.7f || terrain.WaterDepth(at.x, at.y) > -0.5f || terrain.PastRoam(at.x, at.y) > 10.0f ||
            glm::distance(at, glm::vec2(plan.landing.x, plan.landing.z)) < 22.0f ||
            plan.Indoors(glm::vec3(at.x, terrain.GroundHeight(at.x, at.y), at.y), 3.0f))
        {
            continue;
        }
        bool clear = true;
        for (const Formation& other : formations)
        {
            clear = clear && glm::distance(glm::vec2(other.at.x, other.at.z), at) > 14.0f;
        }
        if (!clear)
        {
            continue;
        }
        Formation formation;
        formation.at = {at.x, terrain.GroundHeight(at.x, at.y), at.y};
        // The knot at the lair the biggest; the rest smaller, the fainter the smaller.
        const float big = formations.empty() && knot ? 1.15f : 1.0f;
        formation.size = glm::mix(4.0f, 22.0f, strength) * random.Range(0.75f, 1.2f) * big * (passing ? 0.6f : 1.0f);
        formation.yaw = random.Range(0.0f, kTau);
        formation.seed = static_cast<uint32_t>(random.Next());
        formations.push_back(formation);
    }
    // Where a giant lives, its signs as big as it is (you, 2026-11-16): two or three formations three times the size, their branches
    // as thick as a trunk, along its way in from where it keeps to the site -- out on the land for a strider, on the sea's floor for a
    // leviathan.
    if (fauna.giant)
    {
        const glm::vec2 from = fauna.giantAt;
        const glm::vec2 middle{centre.x, centre.z};
        const int giantSigns = 2 + static_cast<int>(random.Unit() * 2.0f);
        int made = 0;
        for (int tries = 0; tries < 40 && made < giantSigns; ++tries)
        {
            const float t = std::clamp(static_cast<float>(made) / static_cast<float>(giantSigns) + random.Range(-0.08f, 0.12f), 0.0f, 0.85f);
            glm::vec2 at = glm::mix(from, middle, t);
            const glm::vec2 way = glm::normalize(middle - from + glm::vec2(1e-4f));
            at += glm::vec2(-way.y, way.x) * random.Range(-20.0f, 20.0f);
            const bool wet = terrain.WaterDepth(at.x, at.y) > -0.5f;
            if (terrain.GroundNormal(at.x, at.y).y < 0.75f || (wet && !fauna.giantSwims) || glm::distance(at, glm::vec2(plan.landing.x, plan.landing.z)) < 45.0f ||
                plan.Indoors(glm::vec3(at.x, terrain.GroundHeight(at.x, at.y), at.y), 12.0f))
            {
                continue;
            }
            bool clear = true;
            for (const Formation& other : formations)
            {
                clear = clear && glm::distance(glm::vec2(other.at.x, other.at.z), at) > 30.0f;
            }
            if (!clear)
            {
                continue;
            }
            Formation formation;
            formation.at = {at.x, terrain.GroundHeight(at.x, at.y), at.y};
            formation.size = glm::mix(30.0f, 55.0f, strength) * random.Range(0.85f, 1.15f);
            formation.scale = 3.0f;
            formation.yaw = random.Range(0.0f, kTau);
            formation.seed = static_cast<uint32_t>(random.Next());
            formations.push_back(formation);
            ++made;
        }
    }
    return formations;
}

MeshData Rock(const Formation& formation, float strength, const SiteTerrain& terrain, const SitePlan& plan)
{
    // From a knot half sunk in the ground, branches running out over it as roots do -- rising out of it, arching along and
    // dipping back under, forking and thinning as they go -- low over the ground, nothing standing up out of it. Too regular a
    // branching for rock, if anybody looked at it long enough.
    //
    // One surface, the knot and every branch and fork blended into each other as one thing grown (a distance field sculpted and
    // meshed: Sdf, SurfaceNets): made of tubes swept along each branch and a swell for the knot, it was pieces stuck into each
    // other -- seams where they met, and the swell running out along it broke at every one.
    Random random((static_cast<uint64_t>(formation.seed) << 13) ^ 0xB2A2Cull);
    const float thick = glm::mix(0.25f, 1.2f, strength) * formation.scale;
    const float cell = std::clamp(thick * 0.22f, 0.06f, 0.3f * formation.scale);
    // A tube of the field between two rings, with how far out from the knot each end is.
    struct Segment
    {
        glm::vec3 a;
        glm::vec3 b;
        float ra;
        float rb;
        float alongA;
        float alongB;
    };
    std::vector<Segment> segments;
    struct Branch
    {
        glm::vec3 from;
        float heading;
        float length;
        float radius;
        int depth;
        float along; // how far out from the knot it starts, along the branches it grows from
    };
    std::vector<Branch> branches;
    // The buildings within its reach (you, 2026-11-15: wrapped round everything, buildings too): what a branch climbs when it meets
    // one -- up the wall, along it a little, and over the edge of the roof.
    struct Block
    {
        glm::vec2 lo;
        glm::vec2 hi;
        float top;
        bool building = false; // a building's cell (what is inside it never to show)
    };
    std::vector<Block> blocks;
    // (Each of its cells that stands over the ground, as high as it stands there -- not the whole of its footprint as high as its
    // floors: one bigger under the ground than over it, or buried but for its entrance, had a sign climbing walls that are not there,
    // bent round a box of nothing: you, 2026-11-17.)
    for (const FacilityLayout& building : plan.buildings)
    {
        glm::vec2 lo;
        glm::vec2 hi;
        SitePlan::Footprint(building, 0.0f, lo, hi);
        const glm::vec2 nearestAll = glm::clamp(glm::vec2(formation.at.x, formation.at.z), lo, hi);
        if (glm::distance(nearestAll, glm::vec2(formation.at.x, formation.at.z)) > formation.size * 1.1f + FacilityLayout::kCell)
        {
            continue;
        }
        for (int cx = 0; cx < building.width; ++cx)
        {
            for (int cz = 0; cz < building.depth; ++cz)
            {
                const int high = building.Height(cx, cz);
                if (high <= building.ground)
                {
                    continue;
                }
                Block block;
                block.lo = glm::vec2(building.origin.x, building.origin.z) + glm::vec2(static_cast<float>(cx), static_cast<float>(cz)) * FacilityLayout::kCell;
                block.hi = block.lo + glm::vec2(FacilityLayout::kCell);
                block.top = building.origin.y + static_cast<float>(high) * FacilityLayout::kStorey;
                block.building = true;
                const glm::vec2 nearest = glm::clamp(glm::vec2(formation.at.x, formation.at.z), block.lo, block.hi);
                if (glm::distance(nearest, glm::vec2(formation.at.x, formation.at.z)) < formation.size * 1.1f)
                {
                    blocks.push_back(block);
                }
            }
        }
    }
    // And whatever else stands in its way that it would grow over, not through (you, 2026-11-24; FIX 747): the covered ways between
    // buildings (a run of each, as wide and high as its shell), and the site's standing things -- a tank, a mast's foot, a crate stack.
    const auto inReach = [&](const glm::vec2& lo, const glm::vec2& hi)
    {
        const glm::vec2 nearest = glm::clamp(glm::vec2(formation.at.x, formation.at.z), lo, hi);
        return glm::distance(nearest, glm::vec2(formation.at.x, formation.at.z)) < formation.size * 1.1f;
    };
    for (const SitePlan::Tube& tube : plan.tubes)
    {
        const float floorAt = tube.points.empty() ? 0.0f : tube.points.front().y;
        for (size_t w = 0; w + 1 < tube.points.size(); ++w)
        {
            const glm::vec2 a{tube.points[w].x, tube.points[w].z};
            const glm::vec2 c{tube.points[w + 1].x, tube.points[w + 1].z};
            Block block;
            block.lo = glm::min(a, c) - glm::vec2(1.6f);
            block.hi = glm::max(a, c) + glm::vec2(1.6f);
            block.top = floorAt + 3.0f;
            if (inReach(block.lo, block.hi))
            {
                blocks.push_back(block);
            }
        }
    }
    for (const SitePlan::Block& thing : plan.blocks)
    {
        // (Only what is a solid box: a container, a tank. A fence is round an open yard, a pipe or a gantry up over open ground, a mast or
        // a dish a frame -- taken as a block as high as each, a branch climbed nothing and grew out over its top in the air, forking at
        // its end, a great hand held out over the ground: you, 2026-11-30; FIX 788.)
        if (thing.size.y < 0.6f || (thing.kind != SitePlan::BlockKind::Container && thing.kind != SitePlan::BlockKind::Tank))
        {
            continue;
        }
        // (Its footprint as it is turned, not a square as wide as its longest side.)
        const glm::vec2 half{0.5f * (std::abs(std::cos(thing.yaw)) * thing.size.x + std::abs(std::sin(thing.yaw)) * thing.size.z),
                             0.5f * (std::abs(std::sin(thing.yaw)) * thing.size.x + std::abs(std::cos(thing.yaw)) * thing.size.z)};
        Block block;
        block.lo = glm::vec2(thing.centre.x, thing.centre.z) - half;
        block.hi = glm::vec2(thing.centre.x, thing.centre.z) + half;
        block.top = thing.centre.y + thing.size.y * 0.5f;
        if (inReach(block.lo, block.hi))
        {
            blocks.push_back(block);
        }
    }
    const auto inside = [&](const glm::vec2& p, float pad) -> const Block*
    {
        for (const Block& block : blocks)
        {
            if (p.x > block.lo.x - pad && p.y > block.lo.y - pad && p.x < block.hi.x + pad && p.y < block.hi.y + pad)
            {
                return &block;
            }
        }
        return nullptr;
    };
    const int arms = 3 + static_cast<int>(random.Unit() * 4.0f);
    for (int a = 0; a < arms; ++a)
    {
        float heading = formation.yaw + kTau * (static_cast<float>(a) + random.Range(0.0f, 0.6f)) / static_cast<float>(arms);
        // One of them, often, made for the nearest building in reach: it grows towards walls.
        if (a == 0 && !blocks.empty() && random.Unit() < 0.8f)
        {
            // (Towards the nearest of the cells it could climb.)
            glm::vec2 to{1.0f, 0.0f};
            float nearest = 1.0e9f;
            for (const Block& block : blocks)
            {
                const glm::vec2 way = glm::clamp(glm::vec2(formation.at.x, formation.at.z), block.lo, block.hi) - glm::vec2(formation.at.x, formation.at.z);
                if (glm::length(way) < nearest)
                {
                    nearest = glm::length(way);
                    to = way;
                }
            }
            heading = std::atan2(to.y, to.x) + random.Range(-0.2f, 0.2f);
        }
        branches.push_back({formation.at, heading, formation.size * random.Range(0.6f, 1.0f), thick * random.Range(0.7f, 1.0f), 0, 0.0f});
    }
    for (size_t b = 0; b < branches.size() && b < 90; ++b)
    {
        const Branch branch = branches[b];
        glm::vec2 p{branch.from.x, branch.from.z};
        float heading = branch.heading;
        constexpr int kSteps = 12;
        // How many times along it it rises out of the ground and dips back: the branch's own.
        const float waves = random.Range(1.0f, 2.5f);
        glm::vec3 last{0.0f};
        float lastR = 0.0f;
        // Climbing a wall: how high up it, and which wall (and the roof it comes over onto).
        const Block* wall = nullptr;
        float climbed = 0.0f;
        bool onRoof = false;
        for (int i = 0; i <= kSteps; ++i)
        {
            const float t = static_cast<float>(i) / kSteps;
            // Never thinner than the field can hold (a third of a cell less would break into beads).
            const float r = std::max(branch.radius * (1.0f - 0.8f * t), cell * 0.75f);
            const float ground = terrain.GroundHeight(p.x, p.y);
            const float showing = std::sin(t * 3.14159265f * waves) * 0.5f + 0.2f;
            float y = ground + r * showing;
            if (branch.depth > 0 && wall == nullptr)
            {
                // A fork grows out of the middle of the branch it leaves, and settles to its own height over its first steps.
                y = glm::mix(branch.from.y, y, glm::smoothstep(0.0f, 0.2f, t));
            }
            if (wall != nullptr && !onRoof)
            {
                // Up the face of the wall, pressed to it.
                y = ground + climbed;
            }
            else if (onRoof && wall != nullptr)
            {
                // Over the roof's edge and across it, low on it.
                y = wall->top + r * 0.4f;
            }
            const glm::vec3 at{p.x, y, p.y};
            if (i > 0)
            {
                const float step = branch.length / kSteps;
                segments.push_back({last, at, lastR, r, branch.along + step * static_cast<float>(i - 1), branch.along + step * static_cast<float>(i)});
            }
            last = at;
            lastR = r;
            heading += random.Range(-0.35f, 0.35f) * std::min(1.0f, (branch.length / kSteps) / std::max(2.0f * r, 0.01f));
            const float stepLength = branch.length / kSteps;
            const glm::vec2 next = p + glm::vec2(std::cos(heading), std::sin(heading)) * stepLength;
            if (wall == nullptr && !onRoof)
            {
                if (const Block* met = inside(next, r))
                {
                    // At a wall: held against it, and up it from here on.
                    wall = met;
                    climbed = std::max(y - ground, r);
                    const glm::vec2 lo = met->lo - glm::vec2(r * 0.6f);
                    const glm::vec2 hi = met->hi + glm::vec2(r * 0.6f);
                    // Onto the nearest face, outside it.
                    const float dx0 = std::abs(p.x - lo.x);
                    const float dx1 = std::abs(hi.x - p.x);
                    const float dz0 = std::abs(p.y - lo.y);
                    const float dz1 = std::abs(hi.y - p.y);
                    const float least = std::min(std::min(dx0, dx1), std::min(dz0, dz1));
                    p.x = least == dx0 ? lo.x : least == dx1 ? hi.x : std::clamp(p.x, lo.x, hi.x);
                    p.y = least == dz0 ? lo.y : least == dz1 ? hi.y : std::clamp(p.y, lo.y, hi.y);
                    continue;
                }
                p = next;
            }
            else if (!onRoof)
            {
                // Up, wandering a little along the face.
                climbed += stepLength * 0.85f;
                const glm::vec2 tangent = std::abs(p.x - wall->lo.x) < 0.01f || std::abs(p.x - wall->hi.x) < 0.01f || p.x <= wall->lo.x || p.x >= wall->hi.x
                                              ? glm::vec2(0.0f, 1.0f)
                                              : glm::vec2(1.0f, 0.0f);
                p += tangent * random.Range(-0.3f, 0.3f) * stepLength;
                if (terrain.GroundHeight(p.x, p.y) + climbed >= wall->top)
                {
                    // Over the top: onto the roof, heading in.
                    onRoof = true;
                    const glm::vec2 middle = (wall->lo + wall->hi) * 0.5f;
                    const glm::vec2 in = middle - p;
                    heading = std::atan2(in.y, in.x) + random.Range(-0.4f, 0.4f);
                    p += glm::normalize(in + glm::vec2(1e-4f)) * r * 1.5f;
                }
            }
            else
            {
                p = next;
            }
            if (wall == nullptr && branch.depth < 2 && i > 2 && i < kSteps - 1 && random.Unit() < 0.18f)
            {
                branches.push_back({at, heading + random.Range(0.5f, 1.1f) * (random.Unit() < 0.5f ? -1.0f : 1.0f), branch.length * random.Range(0.35f, 0.6f),
                                    r * 0.85f, branch.depth + 1, branch.along + branch.length * t});
            }
        }
    }

    // The knot: a swell half sunk, the branches growing out of it.
    const glm::vec3 knot = formation.at + glm::vec3(0.0f, -thick * 0.25f, 0.0f);
    const glm::vec3 knotRadii{thick * 2.2f, thick * 1.35f, thick * 2.2f};
    // How far into each other the parts melt: the forks and the knot's foot as one growth.
    const float blend = thick * 0.45f;

    // The segments by where they are, so a point asks only the few near it.
    glm::vec3 lo = knot - knotRadii;
    glm::vec3 hi = knot + knotRadii;
    float widest = 0.0f;
    for (const Segment& s : segments)
    {
        lo = glm::min(lo, glm::min(s.a, s.b) - glm::vec3(s.ra));
        hi = glm::max(hi, glm::max(s.a, s.b) + glm::vec3(s.ra));
        widest = std::max(widest, std::max(s.ra, s.rb));
    }
    lo -= glm::vec3(blend + cell * 3.0f);
    hi += glm::vec3(blend + cell * 3.0f);
    constexpr float kBucket = 2.0f;
    const int bucketsX = std::max(1, static_cast<int>(std::ceil((hi.x - lo.x) / kBucket)));
    const int bucketsZ = std::max(1, static_cast<int>(std::ceil((hi.z - lo.z) / kBucket)));
    std::vector<std::vector<uint32_t>> buckets(static_cast<size_t>(bucketsX * bucketsZ));
    // Asked of anything within this of a point: far enough that what is coarsely sampled between is still the right side.
    const float reach = widest + blend + cell * 6.0f;
    for (size_t i = 0; i < segments.size(); ++i)
    {
        const Segment& s = segments[i];
        const glm::vec3 a = glm::min(s.a, s.b) - glm::vec3(reach);
        const glm::vec3 b = glm::max(s.a, s.b) + glm::vec3(reach);
        for (int z = std::max(0, static_cast<int>((a.z - lo.z) / kBucket)); z <= std::min(bucketsZ - 1, static_cast<int>((b.z - lo.z) / kBucket)); ++z)
        {
            for (int x = std::max(0, static_cast<int>((a.x - lo.x) / kBucket)); x <= std::min(bucketsX - 1, static_cast<int>((b.x - lo.x) / kBucket)); ++x)
            {
                buckets[static_cast<size_t>(x + z * bucketsX)].push_back(static_cast<uint32_t>(i));
            }
        }
    }
    const auto near = [&](const glm::vec3& p) -> const std::vector<uint32_t>&
    {
        const int x = std::clamp(static_cast<int>((p.x - lo.x) / kBucket), 0, bucketsX - 1);
        const int z = std::clamp(static_cast<int>((p.z - lo.z) / kBucket), 0, bucketsZ - 1);
        return buckets[static_cast<size_t>(x + z * bucketsX)];
    };
    const uint32_t lumps = formation.seed * 7u + 3u;
    const auto field = [&](const glm::vec3& p)
    {
        float d = Sdf::Ellipsoid(p - knot, knotRadii);
        for (const uint32_t i : near(p))
        {
            const Segment& s = segments[i];
            d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, s.a, s.b, s.ra, s.rb), blend * std::min(1.0f, (s.ra + s.rb) / thick));
        }
        // Lumped a little, as grown things are: never as much as a boulder.
        return d + (Sdf::Fbm(p / (thick * 1.6f), lumps, 2) - 0.5f) * thick * 0.18f;
    };

    const DistanceGrid grid = SampleDistance(lo, hi, cell, field);
    MeshData surface = SurfaceNets(grid);

    // Onto the surface itself, its normal from the shape; and for the swell running out along it (Material::organic), how far out
    // from the knot each point is (x) and how thick it is there (y), blended between the parts near it as the shape is.
    const auto normalAt = [&](const glm::vec3& p)
    {
        const float h = cell * 0.5f;
        const glm::vec3 n{field(p + glm::vec3(h, 0, 0)) - field(p - glm::vec3(h, 0, 0)), field(p + glm::vec3(0, h, 0)) - field(p - glm::vec3(0, h, 0)),
                          field(p + glm::vec3(0, 0, h)) - field(p - glm::vec3(0, 0, h))};
        const float length = glm::length(n);
        return length > 1e-6f ? n / length : glm::vec3(0.0f, 1.0f, 0.0f);
    };
    for (MeshVertex& vertex : surface.vertices)
    {
        glm::vec3 p = vertex.position;
        p -= normalAt(p) * field(p);
        vertex.position = p;
        vertex.normal = normalAt(p);
        const float knotDistance = std::max(Sdf::Ellipsoid(p - knot, knotRadii), 0.0f);
        float weight = std::exp(-knotDistance / std::max(blend * 0.5f, 0.01f));
        float along = 0.0f;
        float height = thick * 0.6f * weight;
        for (const uint32_t i : near(p))
        {
            const Segment& s = segments[i];
            const glm::vec3 ab = s.b - s.a;
            const float t = std::clamp(glm::dot(p - s.a, ab) / std::max(glm::dot(ab, ab), 1e-6f), 0.0f, 1.0f);
            const float r = glm::mix(s.ra, s.rb, t);
            const float d = std::max(glm::distance(p, s.a + ab * t) - r, 0.0f);
            const float w = std::exp(-d / std::max(blend * 0.5f, 0.01f));
            weight += w;
            along += glm::mix(s.alongA, s.alongB, t) * w;
            height += r * w;
        }
        vertex.uv = weight > 0.0f ? glm::vec2(along / weight, height / weight) : glm::vec2(0.0f, thick * 0.6f);
        vertex.color = 0xffffffffu;
    }

    // Nor what has come inside a building: up its wall and over its roof the growth is pressed to them, and its far side went in
    // through them -- a lump of it hanging under a ceiling, through a wall into a room (you, 2026-11-30; FIX 796). Left out wherever
    // it is in a building's cell under its roof's top: what is left is cut off inside the wall or the roof, never seen.
    {
        std::vector<uint32_t> kept;
        kept.reserve(surface.indices.size());
        for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
        {
            const glm::vec3 c = (surface.vertices[surface.indices[t]].position + surface.vertices[surface.indices[t + 1]].position +
                                 surface.vertices[surface.indices[t + 2]].position) / 3.0f;
            bool within = false;
            for (const Block& block : blocks)
            {
                within = within || (block.building && c.x > block.lo.x && c.x < block.hi.x && c.z > block.lo.y && c.z < block.hi.y && c.y < block.top - 0.05f);
            }
            if (!within)
            {
                kept.insert(kept.end(), {surface.indices[t], surface.indices[t + 1], surface.indices[t + 2]});
            }
        }
        surface.indices = std::move(kept);
    }
    // What lies well under the ground is never seen: left out, before it is made simpler.
    {
        std::vector<uint32_t> kept;
        kept.reserve(surface.indices.size());
        for (size_t t = 0; t + 2 < surface.indices.size(); t += 3)
        {
            bool buried = true;
            for (size_t k = 0; k < 3 && buried; ++k)
            {
                const glm::vec3& v = surface.vertices[surface.indices[t + k]].position;
                buried = v.y < terrain.GroundHeight(v.x, v.z) - cell * 1.5f;
            }
            if (!buried)
            {
                kept.insert(kept.end(), {surface.indices[t], surface.indices[t + 1], surface.indices[t + 2]});
            }
        }
        surface.indices = std::move(kept);
    }
    std::vector<uint32_t> kept;
    const size_t target = static_cast<size_t>(std::clamp(formation.size * 450.0f, 3000.0f, 14000.0f));
    return SimplifyMesh(surface, target, cell * 0.08f, kept);
}

float Pulse(double seconds, float rhythm)
{
    // A soft swell, rising over a second or so and dying away over a few more, once in each `rhythm`.
    const double cycle = seconds / std::max(static_cast<double>(rhythm), 1.0);
    const auto p = static_cast<float>(cycle - std::floor(cycle));
    const float span = 5.0f / std::max(rhythm, 6.0f);
    return glm::smoothstep(0.0f, span * 0.25f, p) * (1.0f - glm::smoothstep(span * 0.25f, span, p));
}

} // namespace Signs

} // namespace pred
