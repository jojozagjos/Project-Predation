#include "Game/World/SiteTerrain.h"

#include "Engine/Core/Background.h"

#include "Game/World/FacilityMap.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/SiteStructures.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cstdint>
#include <array>
#include <cmath>
#include <future>
#include <iterator>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <thread>
#include <unordered_map>

namespace pred
{
namespace
{
class Random
{
public:
    explicit Random(uint64_t seed) : m_state(seed) {}
    uint64_t Next()
    {
        uint64_t z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    float Unit() { return static_cast<float>(Next() >> 40) / static_cast<float>(1ull << 24); }
    float Range(float low, float high) { return low + (high - low) * Unit(); }

private:
    uint64_t m_state;
};

float Hash(int x, int z, uint32_t seed)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^ static_cast<uint32_t>(z) * 0xD8163841u ^ seed * 0xCB1AB31Fu;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0xFFFFFFu);
}

// Smooth noise, 0 to 1, a feature every unit
float Noise(float x, float z, uint32_t seed)
{
    const float fx = std::floor(x);
    const float fz = std::floor(z);
    const int ix = static_cast<int>(fx);
    const int iz = static_cast<int>(fz);
    float tx = x - fx;
    float tz = z - fz;
    tx = tx * tx * tx * (tx * (tx * 6.0f - 15.0f) + 10.0f);
    tz = tz * tz * tz * (tz * (tz * 6.0f - 15.0f) + 10.0f);
    const float a = Hash(ix, iz, seed);
    const float b = Hash(ix + 1, iz, seed);
    const float c = Hash(ix, iz + 1, seed);
    const float d = Hash(ix + 1, iz + 1, seed);
    return glm::mix(glm::mix(a, b, tx), glm::mix(c, d, tx), tz);
}

// Several octaves of it, -1 to 1, its largest features `scale` metres across
float Fbm(float x, float z, float scale, int octaves, uint32_t seed)
{
    float sum = 0.0f;
    float weight = 0.5f;
    float total = 0.0f;
    float frequency = 1.0f / scale;
    for (int i = 0; i < octaves; ++i)
    {
        sum += (Noise(x * frequency, z * frequency, seed + static_cast<uint32_t>(i) * 101u) * 2.0f - 1.0f) * weight;
        total += weight;
        weight *= 0.5f;
        frequency *= 2.03f;
    }
    return sum / total;
}

// Ridges: crests where the noise crosses its middle, 0 to 1
float Ridged(float x, float z, float scale, int octaves, uint32_t seed)
{
    const float f = Fbm(x, z, scale, octaves, seed);
    const float n = 1.0f - std::sqrt(f * f + 0.012f);
    return n * n;
}

float Smooth(float edge0, float edge1, float x)
{
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// How far a point is from a rectangle (0 inside it)
float FromRect(const glm::vec2& p, const glm::vec2& min, const glm::vec2& max)
{
    const glm::vec2 out = glm::max(glm::max(min - p, p - max), glm::vec2(0.0f));
    return glm::length(out);
}

glm::vec2 FromBack(const FacilityLayout& building, glm::vec2 p)
{
    glm::vec2 min;
    glm::vec2 max;
    SitePlan::Footprint(building, 0.0f, min, max);
    const int side = building.bank.side;
    const float forward = side == 0 ? p.x - min.x : side == 1 ? max.x - p.x : side == 2 ? p.y - min.y : max.y - p.y;
    const float lateral = side >= 2 ? std::max({min.x - p.x, p.x - max.x, 0.0f}) : std::max({min.y - p.y, p.y - max.y, 0.0f});
    return {forward, lateral};
}

// How far the land rises at a place round a building set into a hillside, over its ground floor
float HillRise(const FacilityLayout& building, glm::vec2 p)
{
    const FacilityLayout::Bank& bank = building.bank;
    const glm::vec2 at = FromBack(building, p);
    const float hold = bank.hold + at.y * 0.3f;
    const float run = bank.run + at.y * 0.9f;
    const float rise = 1.0f - Smooth(hold, hold + run, at.x);
    const float up = 1.0f + 0.4f * Smooth(6.0f, 22.0f, -at.x);
    const float out = (1.0f - Smooth(8.0f, 38.0f, at.y)) * (1.0f - Smooth(24.0f, 60.0f, -at.x));
    return bank.height * rise * up * out;
}

float FromSegment(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b)
{
    const glm::vec2 ab = b - a;
    const float t = std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1.0e-6f), 0.0f, 1.0f);
    return glm::length(p - (a + ab * t));
}

// Runs `row` for every row from 0 to `last`, the rows shared out across the machine's threads
template <typename Row>
void ForRows(int last, const Row& row)
{
    const int threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, 16);
    const int each = (last + threads) / threads;
    const bool quiet = Background::On();
    std::vector<std::future<void>> work;
    for (int from = 0; from <= last; from += each)
    {
        const int to = std::min(from + each - 1, last);
        work.push_back(std::async(std::launch::async, [&row, from, to, quiet]
                                  {
                                      const Background background(quiet);
                                      for (int j = from; j <= to; ++j)
                                      {
                                          row(j);
                                      }
                                  }));
    }
    for (std::future<void>& done : work)
    {
        done.get();
    }
}

// Levelled ground reaches this far past what is built
constexpr float kLevelled = 4.0f;
constexpr float kBlend = 18.0f;
// The walls round the edge

} // namespace

SiteTerrain::Shape SiteTerrain::ShapeOf(const std::string& terrain)
{
    if (terrain == "rolling" || terrain == "islands")
    {
        return Shape::Rolling;
    }
    if (terrain == "mountainous" || terrain == "broken")
    {
        return Shape::Mountainous;
    }
    if (terrain == "canyons")
    {
        return Shape::Canyons;
    }
    if (terrain == "icesheet")
    {
        return Shape::IceSheet;
    }
    if (terrain == "glacial")
    {
        return Shape::Glacial;
    }
    if (terrain == "lavaplain")
    {
        return Shape::LavaPlain;
    }
    if (terrain == "karst")
    {
        return Shape::Karst;
    }
    if (terrain == "highlands")
    {
        return Shape::Highlands;
    }
    if (terrain == "cratered")
    {
        return Shape::Cratered;
    }
    if (terrain == "mesas")
    {
        return Shape::Mesas;
    }
    if (terrain == "pillars")
    {
        return Shape::Pillars;
    }
    if (terrain == "crystalfields")
    {
        return Shape::Crystals;
    }
    return Shape::Flat;
}

float SiteTerrain::Natural(float x, float z) const
{
    const uint32_t s = m_seed;
    float h = 0.0f;
    switch (m_shape)
    {
    case Shape::Flat:
        h = 1.2f * Fbm(x, z, 90.0f, 3, s);
        break;
    case Shape::Rolling:
        h = 8.0f * Fbm(x, z, 140.0f, 3, s) + 1.6f * Fbm(x, z, 35.0f, 2, s + 7u);
        break;
    case Shape::Mountainous:
        h = 24.0f * (Ridged(x, z, 170.0f, 4, s) - 0.45f) + 5.0f * Fbm(x, z, 45.0f, 3, s + 7u);
        break;
    case Shape::Canyons:
    {
        h = 4.0f * Fbm(x, z, 120.0f, 3, s);
        // Sides about as steep as can be climbed
        const float c = std::abs(Fbm(x, z, 150.0f, 2, s + 13u));
        h -= 10.0f * (1.0f - Smooth(0.03f, 0.22f, c));
        break;
    }
    case Shape::IceSheet:
    {
        h = 0.8f * Fbm(x, z, 90.0f, 3, s);
        const float across = x * std::cos(m_duneAngle) + z * std::sin(m_duneAngle);
        const float bend = 4.0f * Fbm(x, z, 160.0f, 2, s + 31u);
        const float ridge = 1.0f - std::abs(std::sin(across / 26.0f + bend));
        h += 1.8f * std::pow(ridge, 8.0f) * (0.5f + Fbm(x, z, 70.0f, 2, s + 32u));
        const float crack = std::abs(Fbm(x, z, 60.0f, 2, s + 33u));
        h -= 1.1f * (1.0f - Smooth(0.0f, 0.03f, crack)) * Smooth(0.45f, 0.6f, Noise(x / 120.0f, z / 120.0f, s + 34u));
        break;
    }
    case Shape::Glacial:
        // A valley floor the ice left
        h = 2.5f * Fbm(x, z, 110.0f, 3, s) + 2.0f * std::pow(1.0f - std::abs(std::sin((x * std::cos(m_duneAngle) + z * std::sin(m_duneAngle)) / 60.0f +
                                                                                        2.0f * Fbm(x, z, 200.0f, 2, s + 41u))), 6.0f);
        break;
    case Shape::LavaPlain:
    {
        // Old flows gone cold
        h = 1.4f * Fbm(x, z, 26.0f, 3, s) + 2.0f * Fbm(x, z, 140.0f, 2, s + 51u);
        const float blister = std::max(Noise(x / 34.0f, z / 34.0f, s + 52u) - 0.62f, 0.0f) * 2.6f;
        h += 3.5f * blister * blister;
        break;
    }
    case Shape::Karst:
        // Rolling limestone, pitted with sinkholes
        h = 5.0f * Fbm(x, z, 120.0f, 3, s) + 1.0f * Fbm(x, z, 30.0f, 2, s + 61u);
        for (const Crater& hole : m_craters)
        {
            if (std::abs(x - hole.at.x) > hole.radius || std::abs(z - hole.at.y) > hole.radius)
            {
                continue;
            }
            const float d = glm::length(glm::vec2(x, z) - hole.at) / hole.radius;
            h -= hole.radius * 0.55f * (1.0f - Smooth(0.25f, 1.0f, d));
        }
        break;
    case Shape::Highlands:
    {
        // High moor: broad rolling ground, and tors
        h = 6.0f * Fbm(x, z, 150.0f, 3, s) + 1.2f * Fbm(x, z, 35.0f, 2, s + 71u);
        const float tor = std::max(Noise(x / 45.0f, z / 45.0f, s + 72u) - 0.7f, 0.0f) * 3.3f;
        h += 6.0f * tor * tor * tor;
        break;
    }
    case Shape::Mesas:
    {
        // The land stepping down in benches, as layered rock wears back
        const float v = 7.0f * Fbm(x, z, 170.0f, 3, s) + 0.8f * Fbm(x, z, 40.0f, 2, s + 91u);
        constexpr float kStep = 1.8f;
        const float k = v / kStep;
        const float tread = std::floor(k);
        h = (tread + Smooth(0.7f, 0.95f, k - tread)) * kStep;
        break;
    }
    case Shape::Pillars:
    {
        // Badlands: low bare ground cut by gullies a couple of metres deep
        h = 3.0f * Fbm(x, z, 90.0f, 3, s) + 0.6f * Fbm(x, z, 25.0f, 2, s + 92u);
        const float gully = std::abs(Fbm(x, z, 70.0f, 2, s + 93u));
        h -= 2.2f * (1.0f - Smooth(0.02f, 0.11f, gully));
        break;
    }
    case Shape::Crystals:
        // Low ground in gentle swells, the crystal grown out of it
        h = 2.2f * Fbm(x, z, 110.0f, 3, s) + 0.5f * Fbm(x, z, 30.0f, 2, s + 94u);
        break;
    case Shape::Cratered:
        h = 2.0f * Fbm(x, z, 80.0f, 3, s);
        for (const Crater& crater : m_craters)
        {
            // Nothing of it this far off
            if (std::abs(x - crater.at.x) > crater.radius * 2.5f || std::abs(z - crater.at.y) > crater.radius * 2.5f)
            {
                continue;
            }
            const float d = glm::length(glm::vec2(x, z) - crater.at) / crater.radius;
            if (d < 1.0f)
            {
                h += crater.radius * 0.38f * (d * d - 1.0f);
            }
            h += crater.radius * 0.1f * std::exp(-(d - 1.0f) * (d - 1.0f) / (d < 1.0f ? 0.02f : 0.18f));
        }
        break;
    }
    if (m_dunes)
    {
        // Drifted into long ridges across the wind, wandering a little
        const float across = x * std::cos(m_duneAngle) + z * std::sin(m_duneAngle);
        const float wave = std::sin(across / 16.0f + 3.0f * Fbm(x, z, 70.0f, 2, s + 29u)) * 0.5f + 0.5f;
        h += 3.2f * wave * wave;
        // A sea of great dunes under them
        const float bend = 0.9f * Fbm(x, z, 260.0f, 2, s + 81u);
        const float phase = across / 140.0f + bend;
        const float f = phase - std::floor(phase);
        const float profile = f < 0.55f ? Smooth(0.0f, 0.55f, f) : 1.0f - Smooth(0.55f, 1.0f, f);
        const float tall = 8.0f + 7.0f * Smooth(-0.3f, 0.5f, Fbm(x, z, 300.0f, 2, s + 82u));
        h += tall * profile;
    }
    // Further off, the land the site sits in
    const float fromMiddle = glm::length(glm::vec2(x, z) - (m_origin + glm::vec2(m_size * 0.5f)));
    // Gentler where anybody may go
    h += (Macro(x, z) - m_macroHere) * Smooth(150.0f, 700.0f, fromMiddle) * (0.3f + 0.7f * Smooth(-20.0f, 80.0f, PastRoam(x, z)));
    // None of it standing up where the ground is kept low
    for (const glm::vec4& low : m_keepLow)
    {
        const glm::vec2 out = glm::max(glm::max(glm::vec2(low.x, low.y) - glm::vec2(x, z), glm::vec2(x, z) - glm::vec2(low.z, low.w)), glm::vec2(0.0f));
        const float kept = 1.0f - Smooth(0.0f, 60.0f, glm::length(out));
        h = glm::mix(h, std::min(h, 2.0f), kept);
    }
    // What each way out of the site does to the land along it
    h += Passages(x, z);
    // The land going down under the sea past the site
    if (m_water == Water::Coast || m_water == Water::Island)
    {
        const glm::vec2 local = glm::vec2(x, z) - (m_origin + glm::vec2(m_size * 0.5f));
        // An island's shore just past where anybody may go, all of it
        float out = m_water == Water::Coast ? glm::dot(local, m_coastWay) - m_size * 0.5f : PastRoam(x, z) + 20.0f;
        if (m_water == Water::Coast)
        {
            // Not a ruler line
            const float along = std::abs(glm::dot(local, glm::vec2(-m_coastWay.y, m_coastWay.x)));
            const float farAlong = Smooth(m_size * 0.5f, m_size * 1.5f, along);
            out -= 25.0f + 45.0f * Fbm(x, z, 260.0f, 3, s + 71u) + farAlong * (60.0f + 260.0f * Fbm(x, z, 1100.0f, 2, s + 73u));
        }
        const float shore = 24.0f + 10.0f * Fbm(x, z, 140.0f, 2, s + 61u);
        const float floor = -4.0f - 0.15f * std::max(out - shore, 0.0f) - 34.0f * Smooth(shore, shore + 300.0f, out);
        const float sea = Smooth(shore - 30.0f, shore + 8.0f, out);
        h = glm::mix(h, floor, sea);
        // No cliffs out there
        return h + Edge(x, z) * (1.0f - sea);
    }
    // On the sea's floor
    if (m_water == Water::Seabed)
    {
        const float out = PastRoam(x, z) + 30.0f;
        const float under = m_waterLevel > -1.0e8f ? m_waterLevel - m_base - 4.0f : 1.0e9f;
        // A little further, the shelf's edge
        return std::min(h - 0.12f * std::max(out, 0.0f) - 25.0f * Smooth(0.0f, 400.0f, out) - 200.0f * Smooth(120.0f, 420.0f, out), under);
    }
    // The floor of a cave, rising a little to its walls
    if (m_cavern.There())
    {
        const float wall = m_cavern.Wall(x, z);
        if (wall < 24.0f)
        {
            const float foot = Smooth(-30.0f, 2.0f, wall);
            const float floor = 2.4f * Fbm(x, z, 55.0f, 3, s + 401u) + 0.7f * Fbm(x, z, 14.0f, 2, s + 402u) + 4.5f * foot * foot;
            h = glm::mix(floor, std::max(h, -3.0f), Smooth(0.0f, 14.0f, wall));
        }
    }
    return h + Edge(x, z);
}

void SiteTerrain::Nothing(const SitePlan& plan)
{
    *this = SiteTerrain{};
    m_seed = plan.seed;
    m_origin = {plan.origin.x, plan.origin.z};
    m_size = plan.size;
    m_min = m_origin;
    m_base = plan.origin.y - 400.0f;
    m_openEdge = true;
}

float SiteTerrain::LandOver(float x, float z) const
{
    // Out past the rim its own ground; over the cave, that eased across
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    const float low = 3.0f * Fbm(x, z, 90.0f, 3, m_seed + 403u) + 2.0f;
    const float wall = m_cavern.Wall(x, z);
    if (wall < -40.0f)
    {
        return m_base + SiteCavern::kLand + low;
    }
    // The ground as it is on the rim that way
    const glm::vec2 out = glm::vec2(x, z) - middle;
    const glm::vec2 at = wall < 16.0f ? glm::vec2(x, z) + glm::normalize(out) * (16.0f - wall) : glm::vec2(x, z);
    return m_base + SiteCavern::kLand + glm::mix(low, std::max(Natural(at.x, at.y) - Edge(at.x, at.y), -3.0f), Smooth(-40.0f, 14.0f, wall));
}

bool SiteTerrain::InRock(float x, float z) const
{
    if (!m_cavern.There())
    {
        return false;
    }
    const float wall = m_cavern.Wall(x, z);
    return (wall > -8.0f && wall < 19.0f) || (wall <= -8.0f && m_cavern.OnPillar({x, z}, 1.0f));
}

float SiteTerrain::Daylight(float x, float z) const
{
    return m_cavern.There() && m_cavern.Wall(x, z) < 10.0f ? m_cavern.Lit(x, z) : 1.0f;
}

float SiteTerrain::SeabedDepth(uint32_t seed)
{
    Random random((static_cast<uint64_t>(seed) << 16) ^ 0x5EABEDull);
    return random.Unit() < 0.5f ? random.Range(12.0f, 25.0f) : random.Range(40.0f, 55.0f);
}

float SiteTerrain::PastRoam(float x, float z, float rounded) const
{
    if (m_cavern.There())
    {
        return m_cavern.Wall(x, z) - 1.0f;
    }
    const glm::vec2 at{x, z};
    const glm::vec2 local = at - (m_origin + glm::vec2(m_size * 0.5f));
    const glm::vec2 q = glm::abs(local) - glm::vec2(m_size * 0.5f);
    float past = glm::length(glm::max(q, glm::vec2(0.0f))) + std::min(std::max(q.x, q.y), 0.0f) - kRoam;
    const float angle = std::atan2(local.y, local.x);
    past -= 10.0f * std::sin(3.0f * angle + m_edgeWaves[0].y) + 6.0f * std::sin(5.0f * angle + m_edgeWaves[1].y);
    // The valleys out of it
    for (const Arm& arm : m_arms)
    {
        float nearest = glm::distance(at, arm.end) - arm.bowl;
        for (size_t i = 0; i + 1 < arm.line.size(); ++i)
        {
            const glm::vec2 a = arm.line[i];
            const glm::vec2 b = arm.line[i + 1];
            const glm::vec2 ab = b - a;
            const float t = std::clamp(glm::dot(at - a, ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
            nearest = std::min(nearest, glm::distance(at, a + ab * t) - arm.halfWidth);
        }
        const float close = rounded > 0.0f ? std::max(rounded - std::abs(past - nearest), 0.0f) / rounded : 0.0f;
        past = std::min(past, nearest) - close * close * rounded * 0.25f;
    }
    return past;
}

float SiteTerrain::Passages(float x, float z, float* openness) const
{
    const glm::vec2 at{x, z};
    float h = 0.0f;
    float open = 0.0f;
    for (const Arm& arm : m_arms)
    {
        if (arm.kind == Passage::Canyon || arm.line.size() < 2)
        {
            continue;
        }
        // How far from its line, and how far along it
        float nearest = 1.0e9f;
        float along = 0.0f;
        float walked = 0.0f;
        for (size_t i = 0; i + 1 < arm.line.size(); ++i)
        {
            const glm::vec2 a = arm.line[i];
            const glm::vec2 ab = arm.line[i + 1] - a;
            const float length = glm::length(ab);
            const float t = std::clamp(glm::dot(at - a, ab) / std::max(length * length, 1.0e-4f), 0.0f, 1.0f);
            const float d = glm::distance(at, a + ab * t);
            if (d < nearest)
            {
                nearest = d;
                along = walked + t * length;
            }
            walked += length;
        }
        const float w = arm.halfWidth;
        const float bowl = glm::distance(at, arm.end) - arm.bowl + w;
        if (bowl < nearest)
        {
            nearest = bowl;
            along = walked;
        }
        // Coming up out of the site's own ground over its first tens of metres
        const float grown = Smooth(0.0f, 45.0f, along);
        switch (arm.kind)
        {
        case Passage::Pass:
            // Hills either side, rising steep from where anybody may go
            h += 22.0f * grown * (Smooth(w + 2.0f, w + 17.0f, nearest) - Smooth(w + 60.0f, w + 170.0f, nearest));
            break;
        case Passage::Riverbed:
        {
            // A dry channel down its middle, a few metres deep: cut steep on the outside of each bend, a shelving bar on the inside
            const float bank = Fbm(x, z, 46.0f, 2, m_seed + 113u);
            const float lip = w * (0.96f + 0.1f * bank);
            const float foot = lip - glm::mix(5.5f, std::max(w * 0.7f, 7.0f), Smooth(-0.25f, 0.35f, bank));
            const float out = std::clamp((nearest - foot) / (lip - foot), 0.0f, 1.0f);
            h -= 5.0f * grown * (1.0f - glm::mix(out, Smooth(0.0f, 1.0f, out), 0.6f));
            h -= 0.5f * grown * (1.0f - Smooth(0.0f, w * 0.35f, std::abs(nearest - w * 0.3f * (1.0f + bank))));
            break;
        }
        case Passage::Ridge:
            h += 12.0f * grown * (1.0f - Smooth(w * 0.85f, w * 1.3f, nearest));
            break;
        default: break;
        }
        // No cliff along it once it is out of the site's rim
        open = std::max(open, (1.0f - Smooth(w + 40.0f, w + 80.0f, nearest)) * Smooth(10.0f, 50.0f, along));
    }
    if (openness != nullptr)
    {
        *openness = open;
    }
    return h;
}

float SiteTerrain::Edge(float x, float z) const
{
    // Up behind a cave's wall to the land over it
    if (m_cavern.There())
    {
        return SiteCavern::kLand * Smooth(5.0f, 13.5f, m_cavern.Wall(x, z));
    }
    // Round an island the sea is the edge all the way round
    if (m_water == Water::Island || m_water == Water::Seabed || m_openEdge)
    {
        return 0.0f;
    }
    const glm::vec2 local = glm::vec2(x, z) - (m_origin + glm::vec2(m_size * 0.5f));
    constexpr float kFrom = 40.0f;
    const float past = PastRoam(x, z, 40.0f) + kFrom;
    if (past <= 0.0f)
    {
        return 0.0f;
    }
    // Which it is, going round
    const float angle = std::atan2(local.y, local.x);
    float kind = 0.0f;
    float sum = 0.0f;
    for (size_t i = 0; i < m_edgeWaves.size(); ++i)
    {
        kind += m_edgeWaves[i].x * std::sin(static_cast<float>(i + 1) * angle + m_edgeWaves[i].y);
        sum += m_edgeWaves[i].x;
    }
    kind /= std::max(sum, 1.0e-3f);
    // Not on the sea's side of a coast
    const float fromPass = std::abs(std::remainder(angle - m_edgeWaves[2].y, 6.2831853f));
    const float open = Smooth(0.2f, 0.5f, fromPass) *
                       (m_water == Water::Coast ? 1.0f - Smooth(0.2f, 0.6f, glm::dot(glm::normalize(local), m_coastWay)) : 1.0f);
    const bool ravines = m_shape == Shape::Canyons || m_shape == Shape::Mountainous;
    const uint32_t s = m_seed + 211u;
    const float wander = Fbm(x, z, 70.0f, 2, s);
    float h = 0.0f;
    float passage = 0.0f;
    Passages(x, z, &passage);
    const float cliff = (ravines ? Smooth(-0.2f, 0.25f, kind) : Smooth(-0.7f, -0.1f, kind)) * open * (1.0f - passage);
    if (cliff > 0.0f)
    {
        float tall = 14.0f;
        switch (m_shape)
        {
        case Shape::Flat: tall = 17.0f; break;
        case Shape::Rolling: tall = 22.0f; break;
        case Shape::Mountainous: tall = 42.0f; break;
        case Shape::Canyons: tall = 28.0f; break;
        case Shape::Cratered: tall = 18.0f; break;
        case Shape::IceSheet: tall = 12.0f; break;
        case Shape::Glacial: tall = 30.0f; break;
        case Shape::LavaPlain: tall = 14.0f; break;
        case Shape::Karst: tall = 22.0f; break;
        case Shape::Highlands: tall = 20.0f; break;
        case Shape::Mesas: tall = 30.0f; break;
        case Shape::Pillars: tall = 22.0f; break;
        case Shape::Crystals: tall = 20.0f; break;
        }
        // Higher and lower along it, never one even wall
        tall *= (0.8f + 0.4f * Noise(angle * 3.0f + 11.0f, 0.5f, s + 1u)) * std::max(0.85f + 0.45f * Fbm(x, z, 90.0f, 3, s + 4u), 0.65f);
        const float foot = std::max(24.0f + 18.0f * Fbm(x, z, 130.0f, 2, s + 5u) + 8.0f * wander + 6.0f * std::sin(angle * 5.0f + m_edgeWaves[0].y), kFrom - 4.0f);
        // The steep face of a ridge, its back falling away again past it
        h += cliff * tall * (Smooth(foot, foot + 8.0f, past) - Smooth(foot + 30.0f, foot + 200.0f, past));
        // Its face broken into ledges and buttresses
        const float face = Smooth(foot - 2.0f, foot + 4.0f, past) * (1.0f - Smooth(foot + 8.0f, foot + 18.0f, past));
        h += cliff * face * tall * 0.18f * Fbm(x, z, 9.0f, 2, s + 3u);
    }
    // On canyon and mountain worlds, ravines between
    if (ravines)
    {
        const float ravine = (1.0f - Smooth(-0.25f, 0.2f, kind)) * open * (1.0f - passage);
        const float lip = kFrom + 2.0f + 3.0f * std::abs(wander);
        // Deep enough that its floor is lost in the dark down there
        const float deep = 40.0f + 25.0f * Noise(angle * 3.0f + 5.0f, 1.5f, s + 2u);
        h -= ravine * deep * (Smooth(lip, lip + 5.0f, past) - Smooth(lip + 22.0f, lip + 30.0f, past));
    }
    return h;
}

float SiteTerrain::Macro(float x, float z) const
{
    const uint32_t s = m_seed + 101u;
    switch (m_shape)
    {
    case Shape::Flat:
        // Long low swells, a plain going away
        return 7.0f * Fbm(x, z, 900.0f, 3, s);
    case Shape::Rolling:
        // Hills, and further, higher ones
        return 40.0f * Fbm(x, z, 700.0f, 4, s) + 12.0f;
    case Shape::Mountainous:
        // A range: ridged peaks a couple of hundred metres high, valleys between
        return 330.0f * (Ridged(x, z, 1400.0f, 4, s) - 0.3f);
    case Shape::Canyons:
    {
        // Mesas: flat-topped and steep-sided, the land between them low
        const float v = Fbm(x, z, 900.0f, 3, s);
        return 75.0f * Smooth(0.04f, 0.1f, v) + 25.0f * Smooth(0.18f, 0.24f, v) - 15.0f;
    }
    case Shape::IceSheet:
    {
        const float peak = std::max(Ridged(x, z, 1800.0f, 3, s) - 0.72f, 0.0f);
        return 5.0f * Fbm(x, z, 1500.0f, 2, s) + 900.0f * peak * peak;
    }
    case Shape::Glacial:
    {
        // The site on the floor of a broad valley the ice wore into a U
        const glm::vec2 local = glm::vec2(x, z) - (m_origin + glm::vec2(m_size * 0.5f));
        const glm::vec2 along{std::cos(m_duneAngle + 1.5707963f), std::sin(m_duneAngle + 1.5707963f)};
        const float wander = 180.0f * Fbm(glm::dot(local, along), 0.0f, 1600.0f, 2, s + 7u);
        const float out = std::abs(glm::dot(local, glm::vec2(-along.y, along.x)) - wander);
        const float wall = Smooth(380.0f, 1100.0f, out);
        return 340.0f * wall * wall * (0.75f + 0.5f * Ridged(x, z, 900.0f, 3, s)) + 12.0f * Fbm(x, z, 800.0f, 2, s + 9u);
    }
    case Shape::LavaPlain:
    {
        // Flows to the horizon, a little rising and falling
        const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
        const glm::vec2 cone = middle + glm::vec2(std::cos(m_duneAngle * 2.0f), std::sin(m_duneAngle * 2.0f)) * 2600.0f;
        const float d = glm::length(glm::vec2(x, z) - cone);
        const float rise = 520.0f * std::exp(-d / 900.0f) - 160.0f * std::exp(-(d * d) / (220.0f * 220.0f));
        return 14.0f * Fbm(x, z, 1100.0f, 3, s) + rise;
    }
    case Shape::Karst:
    {
        // Rolling land, and out of it towers of limestone
        constexpr float kSpan = 420.0f;
        const int cx = static_cast<int>(std::floor(x / kSpan));
        const int cz = static_cast<int>(std::floor(z / kSpan));
        float h = 25.0f * Fbm(x, z, 900.0f, 3, s);
        for (int dz = -1; dz <= 1; ++dz)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (Hash(cx + dx, cz + dz, s + 11u) > 0.55f)
                {
                    continue;
                }
                const glm::vec2 at{(static_cast<float>(cx + dx) + 0.2f + 0.6f * Hash(cx + dx, cz + dz, s + 12u)) * kSpan,
                                   (static_cast<float>(cz + dz) + 0.2f + 0.6f * Hash(cx + dx, cz + dz, s + 13u)) * kSpan};
                const float radius = 45.0f + 70.0f * Hash(cx + dx, cz + dz, s + 14u);
                const float tall = 70.0f + 160.0f * Hash(cx + dx, cz + dz, s + 15u);
                // None standing where anybody may go
                if (PastRoam(at.x, at.y) < radius + 40.0f)
                {
                    continue;
                }
                const float d = glm::length(glm::vec2(x, z) - at) / radius;
                h = std::max(h, tall * (1.0f - Smooth(0.55f, 1.0f, d)) * (1.0f - 0.25f * d * d));
            }
        }
        return h;
    }
    case Shape::Highlands:
    {
        // A high plateau
        const glm::vec2 local = glm::vec2(x, z) - (m_origin + glm::vec2(m_size * 0.5f));
        const float edge = 1100.0f + 300.0f * Fbm(std::atan2(local.y, local.x) * 200.0f, 0.0f, 120.0f, 2, s + 17u);
        return 30.0f * Fbm(x, z, 700.0f, 3, s) - 260.0f * Smooth(edge, edge + 500.0f, glm::length(local));
    }
    case Shape::Mesas:
    {
        // Mesa country
        const float v = Fbm(x, z, 650.0f, 3, s);
        const float table = 70.0f * Smooth(0.02f, 0.06f, v) + 55.0f * Smooth(0.17f, 0.21f, v);
        const float butte = std::max(Fbm(x, z, 260.0f, 2, s + 5u) - 0.32f, 0.0f);
        return std::max(table, 90.0f * Smooth(0.0f, 0.03f, butte)) + 8.0f * Fbm(x, z, 900.0f, 2, s + 6u) - 18.0f;
    }
    case Shape::Pillars:
        // Broad badland country, rising and falling gently
        return 22.0f * Fbm(x, z, 800.0f, 3, s);
    case Shape::Crystals:
    {
        // Low land, and ridges standing up out of it further off
        const float ridge = std::max(Ridged(x, z, 1300.0f, 3, s) - 0.45f, 0.0f);
        return 12.0f * Fbm(x, z, 900.0f, 3, s) + 260.0f * ridge * ridge;
    }
    case Shape::Cratered:
    {
        constexpr float kSpan = 800.0f;
        const int cx = static_cast<int>(std::floor(x / kSpan));
        const int cz = static_cast<int>(std::floor(z / kSpan));
        float h = 6.0f * Fbm(x, z, 700.0f, 3, s);
        for (int dz = -1; dz <= 1; ++dz)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (Hash(cx + dx, cz + dz, s + 1u) > 0.6f)
                {
                    continue;
                }
                const glm::vec2 at{(static_cast<float>(cx + dx) + Hash(cx + dx, cz + dz, s + 2u)) * kSpan,
                                   (static_cast<float>(cz + dz) + Hash(cx + dx, cz + dz, s + 3u)) * kSpan};
                const float radius = 140.0f + 220.0f * Hash(cx + dx, cz + dz, s + 4u);
                const float d = glm::length(glm::vec2(x, z) - at) / radius;
                if (d < 1.0f)
                {
                    h += radius * 0.12f * (d * d - 1.0f);
                }
                h += radius * 0.06f * std::exp(-(d - 1.0f) * (d - 1.0f) / 0.05f);
            }
        }
        return h;
    }
    }
    return 0.0f;
}

float SiteTerrain::RangeRise(float x, float z) const
{
    if (m_water == Water::Seabed)
    {
        return 0.0f;
    }
    const uint32_t s = m_seed + 701u;
    const glm::vec2 local = glm::vec2(x, z) - (m_origin + glm::vec2(m_size * 0.5f));
    const float d = glm::length(local);
    if (d < kRangeFrom || d > kRangeTo)
    {
        return 0.0f;
    }
    const glm::vec2 way = local / d;
    // How high the land goes there, how much of the way round, and how cut up it is
    float tall = 900.0f;
    float share = 0.45f;
    enum class Kind : uint8_t
    {
        Peaks,
        Tables,
        Cones,
        Worn
    };
    Kind kind = Kind::Peaks;
    switch (m_shape)
    {
    case Shape::Mountainous: tall = 1900.0f; share = 0.95f; break;
    case Shape::Glacial: tall = 1700.0f; share = 0.9f; break;
    case Shape::IceSheet: tall = 1000.0f; share = 0.4f; break;
    case Shape::Rolling: tall = 850.0f; share = 0.5f; break;
    case Shape::Highlands: tall = 1000.0f; share = 0.55f; break;
    case Shape::Karst: tall = 800.0f; share = 0.55f; break;
    case Shape::Crystals: tall = 1100.0f; share = 0.6f; break;
    case Shape::Canyons:
    case Shape::Mesas: tall = 520.0f; share = 0.75f; kind = Kind::Tables; break;
    case Shape::Pillars: tall = 420.0f; share = 0.7f; kind = Kind::Tables; break;
    case Shape::LavaPlain: tall = 1300.0f; share = 1.0f; kind = Kind::Cones; break;
    case Shape::Cratered: tall = 620.0f; share = 0.8f; kind = Kind::Worn; break;
    case Shape::Flat: break;
    }
    // Round the skyline: high here, a gap there
    const float round = Fbm(way.x * 1000.0f, way.y * 1000.0f, 850.0f, 3, s);
    // Here and there a world shows nothing but its own level land to the horizon, or a rise or two far off
    const float open = Hash(3, 17, s);
    if (kind != Kind::Cones && open < (m_shape == Shape::Mountainous || m_shape == Shape::Glacial ? 0.12f : 0.4f))
    {
        if (open < (m_shape == Shape::Mountainous || m_shape == Shape::Glacial ? 0.0f : 0.25f))
        {
            return 0.0f;
        }
        share = std::min(share, 0.18f);
        tall *= 0.6f;
    }
    float here = Smooth(0.42f - share, 0.8f - share, round);
    if (m_water == Water::Coast)
    {
        here *= Smooth(-0.05f, 0.45f, -glm::dot(way, m_coastWay));
    }
    else if (m_water == Water::Island)
    {
        // Another island now and then
        here = Smooth(0.18f, 0.4f, round);
        tall *= 0.45f;
    }
    const float start = kRangeFrom + 300.0f + 1500.0f * Noise(way.x * 2.2f + 9.0f, way.y * 2.2f + 9.0f, s + 3u);
    const float foot = Smooth(start, start + 3400.0f, d) * (1.0f - Smooth(kRangeTo - 1500.0f, kRangeTo, d));
    if (here * foot <= 0.0f && kind != Kind::Cones)
    {
        return 0.0f;
    }
    // Bent about, so no line of it runs straight
    const glm::vec2 p{x + 520.0f * Fbm(x, z, 2300.0f, 2, s + 5u), z + 520.0f * Fbm(x, z, 2300.0f, 2, s + 6u)};
    switch (kind)
    {
    case Kind::Peaks:
    {
        // Ridges on ridges, the small ones only high on the great ones
        float sum = 0.0f;
        float weight = 1.0f;
        float size = 0.55f;
        float scale = 3000.0f;
        for (uint32_t octave = 0; octave < 6; ++octave)
        {
            // Its crests worn round
            constexpr float kWorn = 0.14f;
            const float v = Noise(p.x / scale, p.y / scale, s + 11u + octave) * 2.0f - 1.0f;
            float n = 1.0f - (std::sqrt(v * v + kWorn * kWorn) - kWorn);
            n *= n;
            sum += n * weight * size;
            weight = std::clamp(n * 1.6f, 0.0f, 1.0f);
            size *= 0.5f;
            scale *= 0.47f;
        }
        return tall * here * foot * std::pow(sum, 1.25f);
    }
    case Kind::Tables:
    {
        // Flat-topped in two or three steps, with loose slopes under each cliff
        const float v = 0.5f + 0.5f * Fbm(p.x, p.y, 1700.0f, 4, s + 11u);
        const float k = std::max(v * 6.5f - 2.4f, 0.0f);
        const float step = std::floor(k);
        const float in = k - step;
        const float h = step + 0.3f * Smooth(0.0f, 0.5f, in) + 0.7f * Smooth(0.5f, 0.62f, in);
        return tall * 0.36f * here * foot * h;
    }
    case Kind::Cones:
    {
        float h = 0.0f;
        for (int i = 0; i < 5; ++i)
        {
            const float at = 6.2831853f * (static_cast<float>(i) + 0.8f * Hash(i, 3, s)) / 5.0f;
            const float out = 5600.0f + 3000.0f * Hash(i, 5, s);
            const float wide = 700.0f + 900.0f * Hash(i, 7, s);
            const glm::vec2 off = local - glm::vec2(std::cos(at), std::sin(at)) * out;
            const float r = glm::length(off) * (1.0f + 0.12f * Fbm(x, z, 500.0f, 3, s + 21u));
            // Gullied down its sides, its top blown out
            const float gully = Fbm(std::atan2(off.y, off.x) * 700.0f, static_cast<float>(i) * 977.0f, 90.0f, 2, s + 23u);
            const float cone = std::exp(-r / wide) * (1.0f + 0.08f * gully);
            const float crater = 0.32f * std::exp(-(r * r) / (wide * wide * 0.045f));
            h = std::max(h, (cone - crater) * wide / 1600.0f - 0.04f);
        }
        return std::max(tall * h * 1.35f, 0.0f);
    }
    case Kind::Worn:
    {
        const float v = 0.5f + 0.5f * Fbm(p.x, p.y, 2400.0f, 5, s + 11u);
        return tall * here * foot * 1.5f * v * v;
    }
    }
    return 0.0f;
}

std::vector<MeshData> SiteTerrain::InSquares(const MeshData& mesh)
{
    constexpr float kSquare = 3000.0f;
    struct Square
    {
        MeshData mesh;
        std::unordered_map<uint32_t, uint32_t> placed;
    };
    std::map<std::pair<int, int>, Square> squares;
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        const glm::vec3 middle = (mesh.vertices[mesh.indices[t]].position + mesh.vertices[mesh.indices[t + 1]].position + mesh.vertices[mesh.indices[t + 2]].position) / 3.0f;
        Square& square = squares[{static_cast<int>(std::floor(middle.x / kSquare)), static_cast<int>(std::floor(middle.z / kSquare))}];
        for (size_t k = 0; k < 3; ++k)
        {
            const uint32_t index = mesh.indices[t + k];
            const auto [at, fresh] = square.placed.try_emplace(index, static_cast<uint32_t>(square.mesh.vertices.size()));
            if (fresh)
            {
                square.mesh.vertices.push_back(mesh.vertices[index]);
            }
            square.mesh.indices.push_back(at->second);
        }
    }
    std::vector<MeshData> out;
    for (auto& [key, square] : squares)
    {
        out.push_back(std::move(square.mesh));
    }
    return out;
}

MeshData SiteTerrain::RangeMesh(const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown, float snowLine) const
{
    MeshData mesh;
    if (m_heights.empty() || m_water == Water::Seabed)
    {
        return mesh;
    }
    // Rings about the site, closest together where the land is highest
    constexpr int kRound = 1280;
    constexpr int kOut = 220;
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    struct Corner
    {
        glm::vec3 at{0.0f};
        float rise = 0.0f;
    };
    std::vector<Corner> corners(static_cast<size_t>(kRound) * (kOut + 1));
    const auto corner = [&](int i, int j) -> Corner& { return corners[static_cast<size_t>(j) * kRound + static_cast<size_t>((i + kRound) % kRound)]; };
    ForRows(kOut, [&](int j)
            {
                const float out = kRangeFrom + (kRangeTo - kRangeFrom) * static_cast<float>(j) / kOut;
                for (int i = 0; i < kRound; ++i)
                {
                    const float angle = 6.2831853f * static_cast<float>(i) / kRound;
                    const glm::vec2 at = middle + glm::vec2(std::cos(angle), std::sin(angle)) * out;
                    Corner& one = corner(i, j);
                    one.rise = RangeRise(at.x, at.y);
                    // Its foot well under the land it stands on, which is drawn in far bigger pieces
                    one.at = {at.x, DrawnFar(at.x, at.y, true) + one.rise - 25.0f * (1.0f - Smooth(20.0f, 120.0f, one.rise)), at.y};
                }
            });
    const glm::vec3 paint = RangePaint(ground, rock);
    const glm::vec3 snow{0.86f, 0.88f, 0.92f};
    std::vector<uint32_t> placed(corners.size(), 0xFFFFFFFFu);
    const auto place = [&](int i, int j) -> uint32_t
    {
        const size_t index = static_cast<size_t>(j) * kRound + static_cast<size_t>((i + kRound) % kRound);
        if (placed[index] != 0xFFFFFFFFu)
        {
            return placed[index];
        }
        const Corner& one = corners[index];
        const glm::vec3 across = corner(i + 1, j).at - corner(i - 1, j).at;
        const glm::vec3 outward = corner(i, std::min(j + 1, kOut)).at - corner(i, std::max(j - 1, 0)).at;
        MeshVertex vertex;
        vertex.position = one.at;
        vertex.normal = glm::normalize(glm::cross(across, outward));
        if (vertex.normal.y < 0.0f)
        {
            vertex.normal = -vertex.normal;
        }
        vertex.uv = {0.4f, kLeanKnown};
        const float steep = 1.0f - Smooth(0.72f, 0.9f, vertex.normal.y);
        const glm::vec3 soil = grown != nullptr ? glm::mix(*grown, ground, Smooth(180.0f, 520.0f, one.rise)) : ground;
        glm::vec3 colour = glm::mix(soil, rock, std::max(steep, Smooth(350.0f, 900.0f, one.rise) * 0.7f));
        const float line = snowLine + 160.0f * Fbm(one.at.x, one.at.z, 700.0f, 3, m_seed + 777u);
        const float lies = Smooth(line - 60.0f, line + 120.0f, one.rise) * Smooth(0.5f, 0.72f, vertex.normal.y);
        colour = glm::clamp(glm::mix(colour, snow, lies) / paint, glm::vec3(0.0f), glm::vec3(1.0f));
        const auto channel = [](float v) { return static_cast<uint32_t>(v * 255.0f + 0.5f); };
        vertex.color = channel(colour.r) | (channel(colour.g) << 8) | (channel(colour.b) << 16) | (255u << 24);
        placed[index] = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(vertex);
        return placed[index];
    };
    for (int j = 0; j < kOut; ++j)
    {
        for (int i = 0; i < kRound; ++i)
        {
            if (std::max({corner(i, j).rise, corner(i + 1, j).rise, corner(i, j + 1).rise, corner(i + 1, j + 1).rise}) < 12.0f)
            {
                continue;
            }
            const uint32_t a = place(i, j);
            const uint32_t b = place(i + 1, j);
            const uint32_t c = place(i, j + 1);
            const uint32_t d = place(i + 1, j + 1);
            mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
        }
    }
    return mesh;
}

void SiteTerrain::Plan(const SitePlan& plan, Shape shape, bool dunes, Water water, bool stream)
{
    m_shape = shape;
    m_dunes = dunes;
    m_seed = plan.seed * 2654435761u + 0x7E44u;
    m_base = plan.origin.y - 0.02f;
    m_origin = {plan.origin.x, plan.origin.z};
    m_size = plan.size;
    m_min = m_origin - glm::vec2(kMargin);
    m_cells = static_cast<int>(std::ceil((plan.size + kMargin * 2.0f) / kCell));

    Random random((static_cast<uint64_t>(m_seed) << 8) ^ 0xC4A7E45ull);
    m_duneAngle = random.Range(0.0f, 3.14159265f);
    {
        float side = std::floor(random.Range(0.0f, 3.999f));
        const float turn = random.Range(-0.2f, 0.2f);
        const glm::vec2 middle = glm::vec2(plan.origin.x, plan.origin.z) + glm::vec2(plan.size * 0.5f);
        const auto worst = [&](float s)
        {
            const glm::vec2 out{std::cos(s * 1.5707963f), std::sin(s * 1.5707963f)};
            float most = -1.0f;
            for (const SitePlan::Valley& valley : plan.valleys)
            {
                const glm::vec2 to = valley.end - middle;
                most = std::max(most, glm::length(to) > 1.0e-3f ? glm::dot(out, to / glm::length(to)) : -1.0f);
            }
            // Nor where an outpost's road goes out
            for (const SitePlan::Road& road : plan.openEdge ? plan.roads : std::vector<SitePlan::Road>{})
            {
                const glm::vec2 to = road.line.empty() ? glm::vec2(0.0f) : road.line.back() - middle;
                most = std::max(most, glm::length(to) > 1.0e-3f ? glm::dot(out, to / glm::length(to)) : -1.0f);
            }
            return most;
        };
        if (worst(side) > 0.3f)
        {
            for (float other = 0.0f; other < 4.0f; other += 1.0f)
            {
                side = worst(other) < worst(side) ? other : side;
            }
        }
        const float way = side * 1.5707963f + turn;
        m_coastWay = {std::cos(way), std::sin(way)};
    }
    // Lakes lie only in some places, even where things grow
    if (water == Water::Lakes && random.Unit() < 0.5f)
    {
        water = Water::None;
    }
    m_cavern = plan.cavern;
    if (m_cavern.There())
    {
        water = Water::None;
        stream = false;
    }
    m_water = water;
    // Where the land stops anybody going further (Edge)
    for (glm::vec2& wave : m_edgeWaves)
    {
        wave = {random.Range(0.6f, 1.0f), random.Range(0.0f, 6.2831853f)};
    }
    // The valleys out into the land from the site's ground (PastRoam)
    m_arms.clear();
    m_keepLow = plan.keepLow;
    m_openEdge = plan.openEdge;
    for (const SitePlan::Valley& valley : plan.valleys)
    {
        m_arms.push_back({valley.line, valley.halfWidth, valley.end, valley.bowl});
    }
    // Whether a stream or a river runs across it
    stream = stream && Random((static_cast<uint64_t>(m_seed) << 12) ^ 0x57EAull).Unit() < 0.65f;
    // Each way out as its land would have it
    {
        std::vector<Passage> kinds;
        switch (m_shape)
        {
        case Shape::Canyons: kinds = {Passage::Riverbed, Passage::Pass}; break;
        case Shape::Mountainous: kinds = {Passage::Pass, Passage::Ridge}; break;
        case Shape::Glacial: kinds = {Passage::Pass, Passage::Ridge}; break;
        case Shape::IceSheet: kinds = {Passage::Pass, Passage::Ridge, Passage::Riverbed}; break;
        case Shape::LavaPlain: kinds = {Passage::Ridge, Passage::Pass}; break;
        case Shape::Cratered: kinds = {Passage::Pass, Passage::Ridge}; break;
        case Shape::Flat: kinds = {Passage::Riverbed, Passage::Pass}; break;
        case Shape::Mesas: kinds = {Passage::Riverbed, Passage::Pass}; break;
        case Shape::Pillars: kinds = {Passage::Riverbed, Passage::Pass}; break;
        case Shape::Crystals: kinds = {Passage::Riverbed, Passage::Pass}; break;
        default: kinds = {Passage::Pass, Passage::Ridge, Passage::Riverbed}; break;
        }
        // A site with a river running through it has no dry riverbed beside it
        if (stream)
        {
            kinds.erase(std::remove(kinds.begin(), kinds.end(), Passage::Riverbed), kinds.end());
        }
        for (size_t i = kinds.size(); i > 1; --i)
        {
            std::swap(kinds[i - 1], kinds[std::min(static_cast<size_t>(random.Range(0.0f, static_cast<float>(i))), i - 1)]);
        }
        // Cut into the cliffs only where something is built at its end; the rest lead out
        for (size_t i = 0; i < m_arms.size(); ++i)
        {
            m_arms[i].kind = plan.valleys[i].built ? Passage::Canyon : kinds[i % kinds.size()];
        }
    }
    // A sea a little under the site
    m_waterLevel = water == Water::None     ? -1.0e9f
                   : water == Water::Seabed ? m_base + SeabedDepth(plan.seed)
                                            : m_base + (water == Water::Lakes ? -6.0f : -3.0f);
    m_craters.clear();
    m_macroHere = Macro(m_origin.x + m_size * 0.5f, m_origin.y + m_size * 0.5f);
    if (shape == Shape::Cratered)
    {
        const float across = (plan.size + kMargin * 2.0f) / 480.0f;
        const int count = static_cast<int>((160.0f + random.Unit() * 60.0f) * across * across);
        for (int i = 0; i < count; ++i)
        {
            const float size = std::min(4.0f * std::pow(std::max(random.Unit(), 0.004f), -0.55f), 45.0f);
            m_craters.push_back({m_min + glm::vec2(random.Unit(), random.Unit()) * (plan.size + kMargin * 2.0f), size});
        }
    }
    // Karst's sinkholes, as many to the square metre as fit
    if (shape == Shape::Karst)
    {
        const float across = (plan.size + kMargin * 2.0f) / 480.0f;
        const int count = static_cast<int>((22.0f + random.Unit() * 12.0f) * across * across);
        for (int i = 0; i < count; ++i)
        {
            m_craters.push_back({m_min + glm::vec2(random.Unit(), random.Unit()) * (plan.size + kMargin * 2.0f), random.Range(4.0f, 12.0f)});
        }
    }

    // What people built, and the ways between
    std::vector<std::pair<glm::vec2, glm::vec2>> rects;
    m_holes.clear();
    std::vector<std::pair<glm::vec2, glm::vec2>> paths;
    for (const FacilityLayout& building : plan.buildings)
    {
        glm::vec2 min;
        glm::vec2 max;
        // Levelled round only what stands above the ground
        if (!SitePlan::StandingFootprint(building, 0.0f, min, max))
        {
            min = max = glm::vec2(building.origin.x, building.origin.z);
        }
        rects.emplace_back(min, max);
        if (building.ground > 0)
        {
            // The ground left out under it
            for (int z = 0; z < building.depth; ++z)
            {
                int start = -1;
                for (int x = 0; x <= building.width; ++x)
                {
                    bool deep = x < building.width;
                    for (int dz = -1; dz <= 1 && deep; ++dz)
                    {
                        for (int dx = -1; dx <= 1 && deep; ++dx)
                        {
                            deep = building.Height(x + dx, z + dz) > building.ground; // The land drawn over a buried part
                        }
                    }
                    if (deep && start < 0)
                    {
                        start = x;
                    }
                    if (!deep && start >= 0)
                    {
                        const glm::vec2 corner{building.origin.x, building.origin.z};
                        m_holes.emplace_back(corner + glm::vec2(static_cast<float>(start), static_cast<float>(z)) * FacilityLayout::kCell,
                                             corner + glm::vec2(static_cast<float>(x), static_cast<float>(z + 1)) * FacilityLayout::kCell);
                        start = -1;
                    }
                }
            }
            // Wherever a way up or down goes through the ground floor
            for (const FacilityLayout::Stairwell& well : building.stairwells)
            {
                bool standing = true;
                for (int z = well.min.y; z <= well.max.y && standing; ++z)
                {
                    for (int x = well.min.x; x <= well.max.x && standing; ++x)
                    {
                        standing = building.Height(x, z) > building.ground;
                    }
                }
                if (standing && well.floor < building.ground && well.Top() >= building.ground)
                {
                    const glm::vec2 corner{building.origin.x, building.origin.z};
                    m_holes.emplace_back(corner + glm::vec2(well.min) * FacilityLayout::kCell, corner + glm::vec2(well.max + glm::ivec2(1)) * FacilityLayout::kCell);
                }
            }
        }
        if (!building.exits.empty())
        {
            const glm::vec3 door = FacilityMap::ExitOutside(building, building.exits.front(), 2.0f);
            paths.emplace_back(glm::vec2(plan.landing.x, plan.landing.z), glm::vec2(door.x, door.z));
        }
    }
    // The trails worn in the ground
    m_trails = paths;
    m_roads = plan.roads;
    m_burns = plan.burns;
    m_furrow = plan.furrow;
    for (const SitePlan::Valley& valley : plan.valleys)
    {
        glm::vec2 from{plan.landing.x, plan.landing.z};
        for (const glm::vec2& at : valley.line)
        {
            m_trails.emplace_back(from, at);
            from = at;
        }
        m_trails.emplace_back(from, valley.end);
    }
    // What the plan has levelled as it is (an outpost's poured ground)
    for (const glm::vec4& rect : plan.levelled)
    {
        rects.emplace_back(glm::vec2(rect.x, rect.y), glm::vec2(rect.z, rect.w));
    }
    // Off the foot of the ramp, where everybody gathers
    {
        const glm::vec2 foot{plan.rampFoot.position.x, plan.rampFoot.position.z};
        rects.emplace_back(foot - glm::vec2(3.0f), foot + glm::vec2(3.0f));
    }
    // The pad, and what is built on to it
    const auto padRect = [&](const glm::vec2& lo, const glm::vec2& hi)
    {
        glm::vec2 min{std::numeric_limits<float>::max()};
        glm::vec2 max{std::numeric_limits<float>::lowest()};
        for (const glm::vec2& corner : {lo, glm::vec2(hi.x, lo.y), hi, glm::vec2(lo.x, hi.y)})
        {
            const glm::vec2 at = plan.OffPad(corner);
            min = glm::min(min, at);
            max = glm::max(max, at);
        }
        rects.emplace_back(min, max);
    };
    if (!plan.pad.outline.empty())
    {
        padRect(-plan.pad.half, plan.pad.half);
        for (const SitePads::Deck& deck : plan.pad.decks)
        {
            padRect(deck.lo, deck.hi);
        }
    }
    for (const SitePlan::Block& block : plan.blocks)
    {
        using Kind = SitePlan::BlockKind;
        if ((block.kind == Kind::Container || block.kind == Kind::Tank || block.kind == Kind::Mast ||
            block.kind == Kind::PipeX || block.kind == Kind::PipeZ || block.kind == Kind::Support || (SiteStructures::Is(block.kind) && block.kind != Kind::SpoilHeap)))
        {
            // A headframe's winder house stands behind it, its own way
            const bool head = block.kind == Kind::Headframe;
            const float back = head ? SiteStructures::HouseBack(block.size) : 0.0f;
            const float half = std::max(block.size.x, block.size.z) * 0.5f + back * 0.5f;
            const glm::vec2 at = glm::vec2(block.centre.x, block.centre.z) - glm::vec2(std::sin(block.yaw), std::cos(block.yaw)) * (back * 0.5f);
            rects.emplace_back(at - glm::vec2(half), at + glm::vec2(half));
        }
    }

    // How flat the land is laid goes by the whole of each building
    std::vector<std::pair<glm::vec2, glm::vec2>> levelRects = rects;
    for (size_t b = 0; b < plan.buildings.size() && b < levelRects.size(); ++b)
    {
        SitePlan::Footprint(plan.buildings[b], 0.0f, levelRects[b].first, levelRects[b].second);
    }
    const size_t side = static_cast<size_t>(m_cells + 1);
    const auto overBuried = [&](glm::vec2 p)
    {
        for (const FacilityLayout& building : plan.buildings)
        {
            if (building.ground <= 0)
            {
                continue;
            }
            const glm::vec2 corner{building.origin.x, building.origin.z};
            const glm::vec2 local = (p - corner) / FacilityLayout::kCell;
            const int x = static_cast<int>(std::floor(local.x));
            const int z = static_cast<int>(std::floor(local.y));
            bool over = false;
            for (int dz = -1; dz <= 1; ++dz)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int h = building.Height(x + dx, z + dz);
                    if (h <= 0)
                    {
                        continue;
                    }
                    const glm::vec2 lo = corner + glm::vec2(static_cast<float>(x + dx), static_cast<float>(z + dz)) * FacilityLayout::kCell;
                    const float apart = glm::distance(p, glm::clamp(p, lo, lo + glm::vec2(FacilityLayout::kCell)));
                    if (h > building.ground && apart < 0.1f)
                    {
                        return 0.0f;
                    }
                    over = over || (h == building.ground && apart < 1.0f);
                }
            }
            if (over)
            {
                return 0.05f;
            }
        }
        return 0.0f;
    };
    // The land round a building set into a hillside (FacilityLayout::Bank)
    std::vector<size_t> hills;
    for (size_t b = 0; b < plan.buildings.size(); ++b)
    {
        if (plan.buildings[b].bank.side >= 0)
        {
            hills.push_back(b);
        }
    }
    const auto hillAt = [&](glm::vec2 p, float& grown)
    {
        float total = 0.0f;
        for (const size_t b : hills)
        {
            const float near = FromRect(p, levelRects[b].first, levelRects[b].second);
            if (near <= 0.0f)
            {
                continue;
            }
            float others = 1.0e9f;
            for (size_t r = 0; r < rects.size(); ++r)
            {
                others = r == b ? others : std::min(others, FromRect(p, levelRects[r].first, levelRects[r].second));
            }
            for (const auto& [a, z] : paths)
            {
                others = std::min(others, FromSegment(p, a, z) - 1.5f);
            }
            const float rise = HillRise(plan.buildings[b], p) * Smooth(2.4f, 5.6f, near) * Smooth(3.0f, 12.0f, others);
            total += rise;
            grown = std::max(grown, Smooth(0.3f, 2.0f, rise) * Smooth(5.0f, 9.0f, near));
        }
        return total;
    };
    m_heights.assign(side * side, m_base);
    m_wild.assign(side * side, 1.0f);
    std::vector<float> level(side * side, 1.0f);
    m_bed.assign(side * side, 0.0f);
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            float nearest = 1.0e9f;
            float nearestLevel = 1.0e9f;
            for (size_t r = 0; r < rects.size(); ++r)
            {
                nearest = std::min(nearest, FromRect(p, rects[r].first, rects[r].second));
                nearestLevel = std::min(nearestLevel, FromRect(p, levelRects[r].first, levelRects[r].second));
            }
            for (const auto& [a, b] : paths)
            {
                nearest = std::min(nearest, FromSegment(p, a, b) - 1.5f);
                nearestLevel = std::min(nearestLevel, FromSegment(p, a, b) - 1.5f);
            }
            const size_t index = static_cast<size_t>(j) * side + static_cast<size_t>(i);
            m_wild[index] = Smooth(kLevelled, kLevelled + kBlend, nearest);
            const float wild = Smooth(kLevelled, kLevelled + kBlend, nearestLevel);
            level[index] = wild;
            // The edge and the ways out's sides left out of the smoothing below
            m_heights[index] = m_base + (Natural(p.x, p.y) - Edge(p.x, p.y) - Passages(p.x, p.y)) * wild;
        }
    });

    // The roads graded into the land
    for (const SitePlan::Road& road : m_roads)
    {
        std::vector<glm::vec2> points;
        for (size_t k = 0; k + 1 < road.line.size(); ++k)
        {
            const float length = glm::distance(road.line[k], road.line[k + 1]);
            for (float t = 0.0f; t < length; t += 4.0f)
            {
                points.push_back(road.line[k] + (road.line[k + 1] - road.line[k]) * (t / std::max(length, 1.0e-3f)));
            }
        }
        if (road.line.size() < 2 || points.empty())
        {
            continue;
        }
        points.push_back(road.line.back());
        const auto cellAt = [&](const glm::vec2& p, const std::vector<float>& grid)
        {
            const float u = std::clamp((p.x - m_min.x) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
            const float v = std::clamp((p.y - m_min.y) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
            const int i = static_cast<int>(u);
            const int j = static_cast<int>(v);
            const auto g = [&](int a, int b) { return grid[static_cast<size_t>(b) * side + static_cast<size_t>(a)]; };
            const float fx = u - static_cast<float>(i);
            const float fz = v - static_cast<float>(j);
            return glm::mix(glm::mix(g(i, j), g(i + 1, j), fx), glm::mix(g(i, j + 1), g(i + 1, j + 1), fx), fz);
        };
        std::vector<float> grade(points.size());
        for (size_t k = 0; k < points.size(); ++k)
        {
            grade[k] = cellAt(points[k], m_heights);
        }
        // Eased over forty metres either way, three times over
        for (int pass = 0; pass < 3; ++pass)
        {
            std::vector<float> eased(grade.size());
            for (size_t k = 0; k < grade.size(); ++k)
            {
                float sum = 0.0f;
                float count = 0.0f;
                for (size_t m = k >= 10 ? k - 10 : 0; m <= std::min(k + 10, grade.size() - 1); ++m)
                {
                    sum += grade[m];
                    count += 1.0f;
                }
                eased[k] = sum / count;
            }
            grade.swap(eased);
        }
        for (size_t k = 0; k < points.size(); ++k)
        {
            grade[k] = m_base + (grade[k] - m_base) * cellAt(points[k], m_wild);
        }
        const float half = road.width * 0.5f;
        glm::vec2 low{1.0e9f};
        glm::vec2 high{-1.0e9f};
        for (const glm::vec2& p : points)
        {
            low = glm::min(low, p);
            high = glm::max(high, p);
        }
        const int i0 = std::max(0, static_cast<int>((low.x - half - 14.0f - m_min.x) / kCell));
        const int i1 = std::min(m_cells, static_cast<int>((high.x + half + 14.0f - m_min.x) / kCell) + 1);
        const int j0 = std::max(0, static_cast<int>((low.y - half - 14.0f - m_min.y) / kCell));
        const int j1 = std::min(m_cells, static_cast<int>((high.y + half + 14.0f - m_min.y) / kCell) + 1);
        for (int j = j0; j <= j1; ++j)
        {
            for (int i = i0; i <= i1; ++i)
            {
                const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
                float nearest = 1.0e9f;
                float at = m_base;
                for (size_t k = 0; k + 1 < points.size(); ++k)
                {
                    const glm::vec2 ab = points[k + 1] - points[k];
                    const float t = std::clamp(glm::dot(p - points[k], ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
                    const float d = glm::distance(p, points[k] + ab * t);
                    if (d < nearest)
                    {
                        nearest = d;
                        at = glm::mix(grade[k], grade[k + 1], t);
                    }
                }
                const size_t index = static_cast<size_t>(j) * side + static_cast<size_t>(i);
                m_heights[index] = glm::mix(at, m_heights[index], Smooth(half + 1.0f, half + 12.0f, nearest));
            }
        }
    }

    std::vector<float> smoothed(m_heights.size());
    // A crater field only lightly
    const int passes = m_shape == Shape::Cratered ? 1 : 3;
    for (int pass = 0; pass < passes; ++pass)
    {
        ForRows(m_cells, [&](int j)
        {
            for (int i = 0; i <= m_cells; ++i)
            {
                float sum = 0.0f;
                float weight = 0.0f;
                for (int dj = -1; dj <= 1; ++dj)
                {
                    for (int di = -1; di <= 1; ++di)
                    {
                        const int u = std::clamp(i + di, 0, m_cells);
                        const int v = std::clamp(j + dj, 0, m_cells);
                        const float w = (di == 0 ? 2.0f : 1.0f) * (dj == 0 ? 2.0f : 1.0f);
                        sum += At(u, v) * w;
                        weight += w;
                    }
                }
                const size_t index = static_cast<size_t>(j) * side + static_cast<size_t>(i);
                smoothed[index] = m_base + (sum / weight - m_base) * Smooth(0.0f, 0.15f, level[index]);
            }
        });
        m_heights.swap(smoothed);
    }
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            const size_t index = static_cast<size_t>(j) * side + static_cast<size_t>(i);
            m_heights[index] += (Edge(p.x, p.y) + Passages(p.x, p.y)) * level[index];
            // Over a buried building's floors, the land over its roof
            m_heights[index] += overBuried(p);
            if (!hills.empty())
            {
                m_heights[index] += hillAt(p, m_wild[index]);
            }
        }
    });
    if (plan.furrow.There())
    {
        LayFurrow(plan);
    }
    if (plan.ShipDown())
    {
        LayShip(plan);
    }
    if (plan.furrow.There())
    {
        HeapEarth(plan);
    }
    m_lake = glm::vec3(0.0f);
    if (m_water == Water::Lakes)
    {
        PlanLake(plan, levelRects, (static_cast<uint64_t>(m_seed) << 16) ^ 0x1A4Eull);
    }
    m_ravine = {};
    if (m_water == Water::None && !stream && !m_cavern.There())
    {
        PlanRavine(plan, levelRects, (static_cast<uint64_t>(m_seed) << 18) ^ 0x4A71ull);
    }
    m_farLines = FarLines();
    // How each corner lies against the ground a few steps and a stone's throw round it
    m_lie.assign(m_heights.size(), 0.0f);
    ForRows(m_cells, [&](int j)
            {
                for (int i = 0; i <= m_cells; ++i)
                {
                    const float here = At(i, j);
                    const auto over = [&](int reach)
                    {
                        float sum = 0.0f;
                        const int slant = std::max(reach * 7 / 10, 1);
                        for (const glm::ivec2 way : {glm::ivec2(reach, 0), glm::ivec2(-reach, 0), glm::ivec2(0, reach), glm::ivec2(0, -reach), glm::ivec2(slant, slant),
                                                     glm::ivec2(-slant, slant), glm::ivec2(slant, -slant), glm::ivec2(-slant, -slant)})
                        {
                            sum += At(std::clamp(i + way.x, 0, m_cells), std::clamp(j + way.y, 0, m_cells));
                        }
                        return here - sum * 0.125f;
                    };
                    const float slope = Smooth(0.985f, 0.88f, VertexNormal(i, j).y);
                    m_lie[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)] =
                        std::clamp(over(4) * 0.9f + over(13) * 0.3f + slope * 0.45f, -1.0f, 1.0f);
                }
            });
    // The stream across it, where it has one (as decided above)
    m_streams.clear();
    m_falls.clear();
    if (stream)
    {
        PlanStream(plan, (static_cast<uint64_t>(m_seed) << 20) ^ 0x5717EA4ull);
    }
    {
        const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
        const float inner = Extent() * 0.5f;
        ForRows(m_cells, [&](int j)
        {
            for (int i = 0; i <= m_cells; ++i)
            {
                const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
                const glm::vec2 local = glm::abs(p - middle);
                const float toEdge = inner - std::max(local.x, local.y);
                const float t = 1.0f - Smooth(0.0f, kEdgeEase, toEdge);
                if (t > 0.0f)
                {
                    const size_t index = static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i);
                    m_heights[index] = glm::mix(m_heights[index], DrawnFar(p.x, p.y), t);
                }
            }
        });
    }
    // A cave's mouth in the open
    m_openings.assign(plan.caves.size(), {glm::vec2(0.0f), glm::vec2(0.0f)});
    for (size_t c = 0; c < plan.caves.size(); ++c)
    {
        const SitePlan::Cave& cave = plan.caves[c];
        glm::vec2 lo{1.0e9f};
        glm::vec2 hi{-1.0e9f};
        for (const int index : cave.opening)
        {
            const SitePlan::Cave::Passage& passage = cave.passages[static_cast<size_t>(index)];
            for (int s = 0; s <= 16; ++s)
            {
                const glm::vec3 q = glm::mix(passage.a, passage.b, static_cast<float>(s) / 16.0f);
                const float ground = Height(q.x, q.z);
                if (q.y + passage.radius > ground - 2.6f && q.y - passage.radius < ground + 0.5f)
                {
                    lo = glm::min(lo, glm::vec2(q.x, q.z) - glm::vec2(passage.radius + 4.0f));
                    hi = glm::max(hi, glm::vec2(q.x, q.z) + glm::vec2(passage.radius + 4.0f));
                }
            }
        }
        if (lo.x > hi.x || WaterDepth((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f) > 0.0f)
        {
            continue;
        }
        lo = m_min + glm::floor((lo - m_min) / kCell) * kCell;
        hi = m_min + glm::ceil((hi - m_min) / kCell) * kCell;
        m_openings[c] = {lo, hi};
        m_holes.emplace_back(lo, hi);
    }
}

glm::vec2 SiteTerrain::OnFurrow(const glm::vec2& at) const
{
    const glm::vec2 way = glm::normalize(m_furrow.to - m_furrow.from);
    const glm::vec2 off = at - m_furrow.from;
    const float along = glm::dot(off, way);
    const float wander = 1.6f * std::sin(along * 0.21f + static_cast<float>(m_seed % 97u)) * std::clamp(along / 20.0f, 0.0f, 1.0f);
    return {along, off.x * way.y - off.y * way.x + wander};
}

float SiteTerrain::FurrowHalf(float along) const
{
    return m_furrow.half * glm::mix(1.0f, 0.55f, std::clamp(along / glm::distance(m_furrow.from, m_furrow.to), 0.0f, 1.0f));
}

float SiteTerrain::FurrowDepth(float along) const
{
    const float length = glm::distance(m_furrow.from, m_furrow.to);
    return Smooth(-4.0f, 6.0f, along) * (1.0f - Smooth(length * 0.55f, length, along));
}

void SiteTerrain::LayFurrow(const SitePlan& plan)
{
    m_furrow = plan.furrow;
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            float& height = m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)];
            const glm::vec2 on = OnFurrow(p);
            const float half = FurrowHalf(on.x);
            const float deep = FurrowDepth(on.x);
            const float beside = std::abs(on.y);
            // Thrown up in clods, more to one side and then the other
            const float heave = 0.7f + 0.55f * std::sin(on.x * 0.9f + beside) * std::sin(on.x * 0.37f) + 0.25f * std::sin(on.x * 0.16f + (on.y > 0.0f ? 0.0f : 2.4f));
            height -= 1.9f * deep * (0.85f + 0.15f * std::sin(on.x * 0.7f)) * (1.0f - Smooth(half * 0.35f, half, beside));
            height += 1.55f * deep * heave * Smooth(half * 0.7f, half * 1.15f, beside) * (1.0f - Smooth(half * 1.15f, half * 1.15f + 5.5f, beside));
        }
    });
}

// The earth it pushed up in front of it, against its other side
void SiteTerrain::HeapEarth(const SitePlan& plan)
{
    const glm::vec2 lead = glm::normalize(plan.furrow.from - plan.furrow.to);
    const FacilityLayout& building = plan.buildings.front();
    glm::vec2 low{building.origin.x, building.origin.z};
    glm::vec2 high = low + glm::vec2(static_cast<float>(building.width), static_cast<float>(building.depth)) * FacilityLayout::kCell;
    if (plan.StationDown())
    {
        // Its skin stands off its rooms
        low -= 2.5f;
        high += 2.5f;
    }
    const glm::vec2 middle = (low + high) * 0.5f;
    const glm::vec2 torn{plan.hull.dockLow.x, plan.hull.dockLow.z};
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            float away = FromRect(p, low, high);
            if (plan.ShipDown())
            {
                const glm::vec3 local = plan.hull.Local({p.x, plan.hull.at.y, p.y});
                away = FromRect({local.x, local.z}, {plan.hull.ship->low.x, plan.hull.ship->low.z}, {plan.hull.ship->high.x, plan.hull.ship->high.z});
            }
            if (away <= 0.0f || away > 13.0f)
            {
                continue;
            }
            const float ahead = Smooth(0.45f, 0.9f, glm::dot(glm::normalize(p - middle), lead));
            const float clods = 0.8f + 0.35f * Fbm(p.x, p.y, 5.0f, 2, m_seed + 211u);
            m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)] +=
                1.7f * ahead * clods * Smooth(1.0f, 3.5f, away) * (1.0f - Smooth(4.5f, 12.0f, away)) * Smooth(6.0f, 12.0f, glm::distance(p, torn));
        }
    });
}

float SiteTerrain::Burnt(float x, float z) const
{
    float burnt = 0.0f;
    for (const SitePlan::Burn& burn : m_burns)
    {
        const float away = glm::distance(glm::vec2(x, z), burn.at) / burn.radius;
        if (away < 1.5f)
        {
            const float edge = away + 0.45f * (Noise(x / 2.7f, z / 2.7f, m_seed + 95u) - 0.5f);
            burnt = std::max(burnt, burn.black * (1.0f - Smooth(0.45f, 1.15f, edge)));
        }
    }
    return burnt;
}

float SiteTerrain::Ploughed(float x, float z) const
{
    if (!m_furrow.There())
    {
        return 0.0f;
    }
    const glm::vec2 on = OnFurrow({x, z});
    const float ragged = 1.5f * (Noise(x / 2.2f, z / 2.2f, m_seed + 96u) - 0.5f);
    return Smooth(0.0f, 0.35f, FurrowDepth(on.x)) * (1.0f - Smooth(1.5f, 3.8f, std::abs(on.y) - FurrowHalf(on.x) * 1.15f + ragged));
}

float SiteTerrain::PastFurrow(const glm::vec2& at, glm::vec2& pushed) const
{
    pushed = glm::vec2(0.0f);
    if (!m_furrow.There())
    {
        return 1.0e9f;
    }
    const glm::vec2 on = OnFurrow(at);
    if (on.x < 2.0f || on.x > glm::distance(m_furrow.from, m_furrow.to) * 0.95f)
    {
        return 1.0e9f;
    }
    const glm::vec2 way = glm::normalize(m_furrow.to - m_furrow.from);
    pushed = glm::normalize(-way + glm::vec2(way.y, -way.x) * (on.y > 0.0f ? 0.7f : -0.7f));
    return std::abs(on.y) - FurrowHalf(on.x) * 1.15f;
}

void SiteTerrain::LayShip(const SitePlan& plan)
{
    constexpr float kUnder = 0.16f; // the ground under her deck, at the most and where there is a way through it
    constexpr float kDeep = 1.3f;   // and at the least
    const AdriftPlan& ship = *plan.hull.ship;
    const glm::mat3 basis = glm::mat3_cast(plan.hull.turn);
    const glm::vec2 across{basis[0].x, basis[0].z};
    const glm::vec2 back{basis[2].x, basis[2].z};
    const float turned = across.x * back.y - across.y * back.x;
    const glm::vec2 torn{ship.breach.at.x + ship.breach.side * ship.breach.gap, ship.breach.at.z};
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            float& height = m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)];
            // Where it is on her deck
            const glm::vec2 off = p - glm::vec2(plan.hull.at.x, plan.hull.at.z);
            const glm::vec2 local{(off.x * back.y - off.y * back.x) / turned, (across.x * off.y - across.y * off.x) / turned};
            const glm::vec2 low{ship.low.x, ship.low.z};
            const glm::vec2 high{ship.high.x, ship.high.z};
            const float away = FromRect(local, low, high);
            if (away > 12.0f)
            {
                continue;
            }
            const glm::vec2 on = glm::clamp(local, low, high);
            const float deck = plan.hull.at.y + basis[0].y * on.x + basis[2].y * on.y;
            float open = glm::distance(local, torn) - 2.5f;
            for (const glm::vec4& hole : ship.holes)
            {
                open = std::min(open, FromRect(local, {hole.x, hole.y}, {hole.z, hole.w}));
            }
            const float least = glm::mix(kUnder, kDeep, Smooth(0.0f, 4.0f, open));
            height = glm::mix(std::clamp(height, deck - least, deck - kUnder), height, Smooth(3.0f, 12.0f, away));
        }
    });
}

float SiteTerrain::Clearance(const SitePlan& plan, const std::vector<std::pair<glm::vec2, glm::vec2>>& built, const glm::vec2& p, bool trails) const
{
    float nearest = FromRoad(p.x, p.y);
    for (const auto& [low, high] : built)
    {
        nearest = std::min(nearest, FromRect(p, low, high));
    }
    for (size_t k = 0; trails && k < m_trails.size(); ++k)
    {
        nearest = std::min(nearest, FromSegment(p, m_trails[k].first, m_trails[k].second) - 2.0f);
    }
    for (const SitePlan::Block& block : plan.blocks)
    {
        if (block.kind != SitePlan::BlockKind::Rock)
        {
            nearest = std::min(nearest, glm::distance(p, glm::vec2(block.centre.x, block.centre.z)) - std::max(block.size.x, block.size.z) * 0.5f);
        }
    }
    for (const SitePlan::Outlying& piece : plan.outlying)
    {
        nearest = std::min(nearest, glm::distance(p, piece.at) - piece.reach);
    }
    for (const SitePlan::Tunnel& tunnel : plan.tunnels)
    {
        for (const glm::ivec2& cell : tunnel.cells)
        {
            nearest = std::min(nearest, glm::distance(p, m_origin + (glm::vec2(cell) + 0.5f) * FacilityLayout::kCell) - 4.0f);
        }
    }
    for (const SitePlan::Cave& cave : plan.caves)
    {
        for (const SitePlan::Cave::Passage& passage : cave.passages)
        {
            if (std::max(passage.a.y, passage.b.y) + passage.radius > m_base - 16.0f)
            {
                nearest = std::min(nearest, FromSegment(p, {passage.a.x, passage.a.z}, {passage.b.x, passage.b.z}) - passage.radius - 2.0f);
            }
        }
        for (const glm::vec4& chamber : cave.chambers)
        {
            if (chamber.y + chamber.w > m_base - 16.0f)
            {
                nearest = std::min(nearest, glm::distance(p, glm::vec2(chamber.x, chamber.z)) - chamber.w - 2.0f);
            }
        }
    }
    return nearest;
}

void SiteTerrain::PlanRavine(const SitePlan& plan, const std::vector<std::pair<glm::vec2, glm::vec2>>& built, uint64_t seed)
{
    Random random(seed);
    const float likely = m_shape == Shape::Canyons || m_shape == Shape::Mesas || m_shape == Shape::LavaPlain ? 0.7f
                         : m_shape == Shape::Glacial || m_shape == Shape::IceSheet || m_shape == Shape::Karst ? 0.6f
                         : m_shape == Shape::Flat || m_shape == Shape::Rolling                                ? 0.25f
                                                                                                              : 0.45f;
    if (random.Unit() > likely)
    {
        return;
    }
    const glm::vec2 landing{plan.landing.x, plan.landing.z};
    const float half = random.Range(2.6f, 4.6f);
    const float deep = random.Range(8.0f, 12.5f);
    constexpr float kStep = 5.0f;
    const auto open = [&](const glm::vec2& p)
    {
        return OnField(p.x, p.y) && PastRoam(p.x, p.y) < 15.0f && Wildness(p.x, p.y) > 0.9f && glm::distance(p, landing) > 32.0f + half && Clearance(plan, built, p, false) > half + 5.0f;
    };
    const auto boulder = [&](const glm::vec2& p)
    {
        return std::any_of(plan.blocks.begin(), plan.blocks.end(), [&](const SitePlan::Block& block)
                           { return block.kind == SitePlan::BlockKind::Rock && glm::distance(p, glm::vec2(block.centre.x, block.centre.z)) < half + 4.0f + std::max(block.size.x, block.size.z) * 0.5f; });
    };
    // The longest way across open ground, best where people walk
    Ravine best;
    float most = 0.0f;
    std::vector<std::pair<glm::vec2, glm::vec2>> crossed; // where a trail goes over it, and which way it runs there
    for (int attempt = 0; attempt < 160; ++attempt)
    {
        std::vector<glm::vec2> line{m_origin + glm::vec2(random.Range(-20.0f, m_size + 20.0f), random.Range(-20.0f, m_size + 20.0f))};
        if (!open(line.front()))
        {
            continue;
        }
        const float wanted = random.Range(75.0f, 140.0f);
        for (int end = 0; end < 2; ++end)
        {
            float heading = end == 0 ? random.Range(0.0f, 6.2831853f) : 0.0f;
            if (end == 1)
            {
                if (line.size() < 2)
                {
                    break;
                }
                std::reverse(line.begin(), line.end());
                const glm::vec2 on = line.back() - line[line.size() - 2];
                heading = std::atan2(on.y, on.x);
            }
            const float upTo = end == 0 ? wanted * 0.5f : wanted;
            while (static_cast<float>(line.size()) * kStep < upTo)
            {
                glm::vec2 next{0.0f};
                bool found = false;
                for (int turn = 0; turn < 6 && !found; ++turn)
                {
                    const float way = heading + random.Range(-0.3f, 0.3f) * (1.0f + 0.4f * static_cast<float>(turn));
                    next = line.back() + glm::vec2(std::cos(way), std::sin(way)) * kStep;
                    // Not up or down a cliff
                    found = open(next) && !boulder(next) && std::abs(Height(next.x, next.y) - Height(line.back().x, line.back().y)) < kStep * 0.5f;
                    heading = found ? way : heading;
                }
                if (!found)
                {
                    break;
                }
                line.push_back(next);
            }
        }
        const float length = static_cast<float>(line.size() - 1) * kStep;
        if (length < 60.0f)
        {
            continue;
        }
        std::vector<std::pair<glm::vec2, glm::vec2>> over;
        bool fair = true;
        for (const auto& [from, to] : m_trails)
        {
            for (size_t k = 0; k + 1 < line.size(); ++k)
            {
                const glm::vec2 r = line[k + 1] - line[k];
                const glm::vec2 s = to - from;
                const float turned = r.x * s.y - r.y * s.x;
                if (std::abs(turned) < 1.0e-4f)
                {
                    continue;
                }
                const glm::vec2 q = from - line[k];
                const float u = (q.x * s.y - q.y * s.x) / turned;
                const float v = (q.x * r.y - q.y * r.x) / turned;
                if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)
                {
                    continue;
                }
                const glm::vec2 where = line[k] + r * u;
                const bool apart = std::none_of(over.begin(), over.end(), [&](const auto& other) { return glm::distance(other.first, where) < 9.0f; });
                if (apart)
                {
                    over.emplace_back(where, glm::normalize(r));
                }
            }
        }
        fair = over.size() <= 3;
        const float score = length + (over.empty() ? 0.0f : 45.0f) - 0.12f * glm::distance(line[line.size() / 2], m_origin + glm::vec2(m_size * 0.5f));
        if (fair && score > most)
        {
            most = score;
            best.line = line;
            crossed = over;
        }
    }
    if (best.line.empty())
    {
        return;
    }
    const float length = static_cast<float>(best.line.size() - 1) * kStep;
    for (size_t k = 0; k < best.line.size(); ++k)
    {
        // Rising and closing at both ends, so it can be walked out of
        const float along = static_cast<float>(k) * kStep;
        const float in = std::min(along, length - along);
        best.half.push_back(half * (0.4f + 0.6f * Smooth(0.0f, 24.0f, in)));
        best.depth.push_back(deep * Smooth(-2.0f, 34.0f, in));
    }
    if (crossed.size() < 2)
    {
        const size_t k = best.line.size() / 2 + static_cast<size_t>(random.Range(0.0f, 4.0f)) - 2;
        const glm::vec2 where = best.line[k];
        if (std::none_of(crossed.begin(), crossed.end(), [&](const auto& other) { return glm::distance(other.first, where) < 18.0f; }))
        {
            crossed.emplace_back(where, glm::normalize(best.line[k + 1] - best.line[k]));
        }
    }
    m_ravine = best;
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            float wide = 0.0f;
            float down = 0.0f;
            const float out = FromRavine(p, wide, down);
            if (out > 14.0f)
            {
                continue;
            }
            const float edge = out - wide * (1.0f + 0.5f * Fbm(p.x, p.y, 13.0f, 3, m_seed + 91u));
            // No steeper than the ground's own grid can show without stepping
            const float up = std::clamp((edge + 1.2f) / 4.8f, 0.0f, 1.0f);
            const float wall = 1.0f - glm::mix(up, Smooth(0.0f, 1.0f, up), 0.35f);
            const float worn = 0.5f * std::exp(-std::max(edge, 0.0f) / 2.5f) * std::min(down / 6.0f, 1.0f);
            m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)] -=
                wall * (down + 0.9f * Fbm(p.x, p.y, 8.0f, 2, m_seed + 92u) * std::min(down / 6.0f, 1.0f)) + worn * (1.0f - wall);
        }
    });
    // Rock left standing over it, where the trails cross
    for (const auto& [where, way] : crossed)
    {
        float wide = 0.0f;
        float down = 0.0f;
        FromRavine(where, wide, down);
        const glm::vec2 across{-way.y, way.x};
        const float reach = wide * 1.35f + 4.2f;
        m_ravine.spans.push_back({where - across * reach, where + across * reach, random.Range(2.3f, 3.3f)});
    }
}

float SiteTerrain::FromRavine(const glm::vec2& p, float& wide, float& down) const
{
    float nearest = 1.0e9f;
    for (size_t k = 0; k + 1 < m_ravine.line.size(); ++k)
    {
        const glm::vec2 a = m_ravine.line[k];
        const glm::vec2 run = m_ravine.line[k + 1] - a;
        const float t = std::clamp(glm::dot(p - a, run) / std::max(glm::dot(run, run), 1.0e-4f), 0.0f, 1.0f);
        const float out = glm::distance(p, a + run * t);
        if (out < nearest)
        {
            nearest = out;
            wide = glm::mix(m_ravine.half[k], m_ravine.half[k + 1], t);
            down = glm::mix(m_ravine.depth[k], m_ravine.depth[k + 1], t);
        }
    }
    return nearest;
}

MeshData SiteTerrain::RoadMesh(const SitePlan::Road& road, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    MeshData mesh;
    if (road.line.size() < 2)
    {
        return mesh;
    }
    struct Across
    {
        float out;   // of its half
        float over;  // the land
        float tone;
        float green;
    };
    static constexpr Across kAcross[] = {{-1.28f, -0.14f, 0.95f, 0.6f}, {-1.0f, 0.03f, 0.95f, 0.3f}, {-0.72f, 0.10f, 1.05f, 0.05f}, {-0.52f, 0.085f, 0.95f, 0.0f}, {-0.45f, 0.03f, 0.66f, 0.0f},
                                         {-0.25f, 0.03f, 0.66f, 0.0f}, {-0.18f, 0.09f, 0.95f, 0.1f}, {0.0f, 0.115f, 1.0f, 0.55f},  {0.18f, 0.09f, 0.95f, 0.1f},  {0.25f, 0.03f, 0.66f, 0.0f},
                                         {0.45f, 0.03f, 0.66f, 0.0f},  {0.52f, 0.085f, 0.95f, 0.0f}, {0.72f, 0.10f, 1.05f, 0.05f}, {1.0f, 0.03f, 0.95f, 0.3f},   {1.28f, -0.14f, 0.95f, 0.6f}};
    constexpr auto kSides = static_cast<uint32_t>(std::size(kAcross));
    const glm::vec3 gravel = glm::mix(ground * 0.8f, rock * 0.9f, 0.45f) + glm::vec3(0.03f);
    const float half = road.width * 0.5f;
    uint32_t rings = 0;
    for (size_t k = 0; k + 1 < road.line.size(); ++k)
    {
        const glm::vec2 a = road.line[k];
        const glm::vec2 b = road.line[k + 1];
        const glm::vec2 way0 = glm::normalize(b - road.line[k > 0 ? k - 1 : 0]);
        const glm::vec2 way1 = glm::normalize(road.line[std::min(k + 2, road.line.size() - 1)] - a);
        const int steps = std::max(1, static_cast<int>(glm::distance(a, b) / 0.7f));
        for (int i = 0; i < steps + (k + 2 == road.line.size() ? 1 : 0); ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const glm::vec2 on = glm::mix(a, b, t);
            const glm::vec2 way = glm::normalize(glm::mix(way0, way1, t));
            const glm::vec2 side{-way.y, way.x};
            // Nobody drives quite the same line twice
            const float drift = 0.35f * (Noise(on.x / 9.0f, on.y / 9.0f, m_seed + 501u) - 0.5f);
            for (const Across& each : kAcross)
            {
                const bool edge = std::abs(each.out) > 0.9f;
                const float ragged = edge ? 0.9f * (Noise(on.x / 1.7f, on.y / 1.7f, m_seed + (each.out < 0.0f ? 502u : 503u)) - 0.5f) * (each.out < 0.0f ? -1.0f : 1.0f) : 0.0f;
                const glm::vec2 at = on + side * (each.out * half + ragged + (edge ? 0.0f : drift));
                const float rough = Noise(at.x / 0.9f, at.y / 0.9f, m_seed + 504u) - 0.5f;
                MeshVertex vertex;
                vertex.position = {at.x, Height(at.x, at.y) + each.over + (each.over > 0.05f ? 0.03f * rough : 0.0f), at.y};
                glm::vec3 colour = gravel * each.tone * (1.0f + 0.22f * rough) * (0.9f + 0.2f * Noise(at.x / 6.0f, at.y / 6.0f, m_seed + 505u));
                if (grown != nullptr)
                {
                    colour = glm::mix(colour, *grown, each.green * std::clamp(0.3f + 1.4f * Noise(at.x / 2.3f, at.y / 2.3f, m_seed + 506u), 0.0f, 1.0f));
                }
                else
                {
                    colour = glm::mix(colour, ground, each.green * 0.6f);
                }
                const glm::vec3 c = glm::clamp(colour, glm::vec3(0.0f), glm::vec3(1.0f));
                const auto channel = [](float v) { return static_cast<uint32_t>(v * 255.0f + 0.5f); };
                vertex.color = channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (255u << 24);
                mesh.vertices.push_back(vertex);
            }
            ++rings;
        }
    }
    for (uint32_t k = 0; k + 1 < rings; ++k)
    {
        for (uint32_t s = 0; s + 1 < kSides; ++s)
        {
            const uint32_t a = k * kSides + s;
            const uint32_t c = a + kSides;
            mesh.indices.insert(mesh.indices.end(), {a, a + 1, c, a + 1, c + 1, c});
        }
    }
    for (MeshVertex& vertex : mesh.vertices)
    {
        vertex.normal = glm::vec3(0.0f);
    }
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    {
        MeshVertex& a = mesh.vertices[mesh.indices[t]];
        MeshVertex& b = mesh.vertices[mesh.indices[t + 1]];
        MeshVertex& c = mesh.vertices[mesh.indices[t + 2]];
        const glm::vec3 n = glm::cross(b.position - a.position, c.position - a.position);
        a.normal += n;
        b.normal += n;
        c.normal += n;
    }
    for (MeshVertex& vertex : mesh.vertices)
    {
        vertex.normal = glm::normalize(vertex.normal + glm::vec3(0.0f, 1.0e-5f, 0.0f));
    }
    return mesh;
}

glm::vec2 SiteTerrain::SpanMiddle(const Span& span, float t, float& out, float& wide) const
{
    const glm::vec2 run = span.b - span.a;
    const float length = std::max(glm::length(run), 1.0e-3f);
    const glm::vec2 along = run / length;
    const uint32_t s = m_seed + 300u + static_cast<uint32_t>(std::abs(span.a.x) * 7.0f);
    const float inner = 1.0f - std::abs(t * 2.0f - 1.0f);
    const glm::vec2 middle = span.a + run * t + glm::vec2(-along.y, along.x) * (1.1f * Fbm(t * length, 3.0f, 11.0f, 2, s) * Smooth(0.0f, 0.5f, inner));
    float half = 1.0f;
    float down = 0.0f;
    out = FromRavine(middle, half, down) / (half + 1.0f);
    const float flare = std::clamp(out, 0.0f, 1.25f);
    wide = span.half * (1.15f + 0.28f * flare * flare) + 0.5f * Fbm(t * length, 11.0f, 4.0f, 2, s + 1u);
    return middle;
}

float SiteTerrain::SpanTop(const Span& span, float t, float side) const
{
    float out = 0.0f;
    float wide = 0.0f;
    const glm::vec2 middle = SpanMiddle(span, t, out, wide);
    const glm::vec2 along = glm::normalize(span.b - span.a);
    const glm::vec2 across{-along.y, along.x};
    const glm::vec2 at = middle + across * (side * wide);
    const glm::vec2 a = span.a + across * (side * wide);
    const glm::vec2 b = span.b + across * (side * wide);
    // Worn down along its middle, crowned to each side, and lower half way over
    const float past = std::abs(side);
    const float level = glm::mix(Height(a.x, a.y), Height(b.x, b.y), t) + 0.12f - 0.3f * (1.0f - Smooth(0.0f, 0.9f, out)) + 0.14f * Smooth(0.15f, 0.55f, past) +
                        0.16f * Fbm(at.x, at.y, 2.6f, 2, m_seed + 331u);
    const float land = Height(at.x, at.y) + 0.05f;
    // Off its edges, and into the land at its ends
    const float end = std::abs(t * 2.0f - 1.0f);
    return glm::mix(land, level, Smooth(0.3f, 1.3f, level - land)) - 0.42f * Smooth(0.72f, 1.0f, past) - 0.4f * Smooth(0.86f, 1.0f, end);
}

bool SiteTerrain::OnSpan(float x, float z, float& top) const
{
    for (const Span& span : m_ravine.spans)
    {
        const glm::vec2 run = span.b - span.a;
        const glm::vec2 off = glm::vec2(x, z) - span.a;
        const float t = glm::dot(off, run) / std::max(glm::dot(run, run), 1.0e-3f);
        if (t < 0.0f || t > 1.0f)
        {
            continue;
        }
        float out = 0.0f;
        float wide = 0.0f;
        const glm::vec2 middle = SpanMiddle(span, t, out, wide);
        const glm::vec2 along = glm::normalize(run);
        const float side = glm::dot(glm::vec2(x, z) - middle, glm::vec2(-along.y, along.x)) / wide;
        if (out < 1.2f && std::abs(side) < 0.86f)
        {
            top = SpanTop(span, t, side);
            return true;
        }
    }
    return false;
}

MeshData SiteTerrain::SpanMesh(size_t index, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    const Span& span = m_ravine.spans[index];
    MeshData mesh;
    const glm::vec2 run = span.b - span.a;
    const float length = glm::length(run);
    const glm::vec2 along = run / std::max(length, 1.0e-3f);
    const glm::vec2 across{-along.y, along.x};
    const uint32_t s = m_seed + 340u + static_cast<uint32_t>(index) * 7u;
    float half = 1.0f;
    float down = 0.0f;
    const glm::vec2 over = (span.a + span.b) * 0.5f;
    FromRavine(over, half, down);
    // Its top from one edge to the other, then down one side, along under it and up the other
    constexpr uint32_t kTop = 15;
    constexpr uint32_t kUnder = kSpanRound - kTop;
    const auto steps = static_cast<uint32_t>(std::max(length / 0.42f, 16.0f));
    for (uint32_t k = 0; k <= steps; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(steps);
        float out = 0.0f;
        float wide = 0.0f;
        const glm::vec2 middle = SpanMiddle(span, t, out, wide);
        // Thin in the middle of the arch, and down the walls of the crack at each end of it
        const float bow = std::min(out, 1.35f);
        const float thick = 1.25f + 0.3f * Fbm(t * length, 5.0f, 3.5f, 2, s) + (0.2f + 0.62f * down) * bow * bow * bow;
        const float left = SpanTop(span, t, -1.0f);
        const float right = SpanTop(span, t, 1.0f);
        for (uint32_t r = 0; r < kSpanRound; ++r)
        {
            MeshVertex vertex;
            if (r < kTop)
            {
                const float side = 1.0f - 2.0f * static_cast<float>(r) / static_cast<float>(kTop - 1u);
                const glm::vec2 at = middle + across * (side * wide);
                vertex.position = {at.x, SpanTop(span, t, side), at.y};
            }
            else
            {
                const float u = static_cast<float>(r - kTop + 1u) / static_cast<float>(kUnder + 1u);
                const float angle = 3.1415927f * u;
                // Square at its shoulders, drawn in under them
                const float side = -std::copysign(std::pow(std::abs(std::cos(angle)), 0.5f), std::cos(angle));
                const float deep = std::pow(std::sin(angle), 0.7f);
                const float edge = glm::mix(left, right, side * 0.5f + 0.5f);
                const float y = edge - thick * deep;
                // In beds, the harder ones standing out
                const glm::vec2 near = middle + across * (side * wide);
                const float bed = Noise(y * 1.35f + 0.15f * near.x, 0.12f * near.y + 5.0f, s + 3u);
                const float ledge = 0.75f * (Smooth(0.35f, 0.6f, bed) - 0.5f) * std::min(deep * 2.0f, 1.0f);
                const float rough = Fbm(near.x + y, near.y - y * 0.7f, 1.8f, 3, s + 4u);
                const float drawn = 1.0f - 0.3f * deep * deep * (1.0f - Smooth(0.4f, 1.1f, out));
                const glm::vec2 at = middle + across * (side * (wide * drawn + ledge + 0.3f * rough * deep)) + along * (0.3f * rough * deep);
                vertex.position = {at.x, y - 0.4f * rough * deep, at.y};
            }
            mesh.vertices.push_back(vertex);
        }
    }
    for (uint32_t k = 0; k < steps; ++k)
    {
        for (uint32_t r = 0; r < kSpanRound; ++r)
        {
            const uint32_t n = (r + 1) % kSpanRound;
            const uint32_t a = k * kSpanRound;
            const uint32_t b = a + kSpanRound;
            mesh.indices.insert(mesh.indices.end(), {a + r, b + r, a + n, a + n, b + r, b + n});
        }
    }
    std::vector<glm::vec3> normals(mesh.vertices.size(), glm::vec3(0.0f));
    for (size_t k = 0; k + 2 < mesh.indices.size(); k += 3)
    {
        const glm::vec3 p = mesh.vertices[mesh.indices[k]].position;
        const glm::vec3 face = glm::cross(mesh.vertices[mesh.indices[k + 1]].position - p, mesh.vertices[mesh.indices[k + 2]].position - p);
        for (size_t c = 0; c < 3; ++c)
        {
            normals[mesh.indices[k + c]] += face;
        }
    }
    const glm::vec3 paint = Paint(ground, rock);
    for (size_t v = 0; v < normals.size(); ++v)
    {
        MeshVertex& vertex = mesh.vertices[v];
        vertex.normal = glm::length(normals[v]) > 1.0e-8f ? glm::normalize(normals[v]) : glm::vec3(0.0f, 1.0f, 0.0f);
        // The soil of the land at each end of it carried across
        const glm::vec2 at{vertex.position.x, vertex.position.z};
        const float t = std::clamp(glm::dot(at - span.a, along) / std::max(length, 1.0e-3f), 0.0f, 1.0f);
        const glm::vec2 a = at - along * (t * length + 1.5f);
        const glm::vec2 b = at + along * ((1.0f - t) * length + 1.5f);
        const glm::vec3 soil = glm::mix(DrawnColour(a.x, a.y, ground, rock, grown), DrawnColour(b.x, b.y, ground, rock, grown), Smooth(0.2f, 0.8f, t));
        const float bed = Noise(vertex.position.y * 1.35f + 0.15f * at.x, 0.12f * at.y + 5.0f, s + 3u);
        const float bare = Smooth(0.62f, 0.86f, vertex.normal.y + 0.12f * Fbm(at.x, at.y, 1.4f, 2, s + 6u));
        const glm::vec3 stone = rock / paint * (0.72f + 0.42f * bed) * (vertex.normal.y < -0.2f ? 0.8f : 1.0f);
        const glm::vec3 c = glm::clamp(glm::mix(stone, soil, bare), glm::vec3(0.0f), glm::vec3(1.0f));
        const auto channel = [](float value) { return static_cast<uint32_t>(value * 255.0f + 0.5f); };
        vertex.color = channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (255u << 24);
    }
    return mesh;
}

void SiteTerrain::PlanLake(const SitePlan& plan, const std::vector<std::pair<glm::vec2, glm::vec2>>& built, uint64_t seed)
{
    Random random(seed);
    const auto clear = [&](const glm::vec2& p) { return Clearance(plan, built, p, true); };
    // Its level: under the ways about the site, and with little of the land round it under water
    std::vector<float> heights;
    for (float z = -kRoam; z < m_size + kRoam; z += 8.0f)
    {
        for (float x = -kRoam; x < m_size + kRoam; x += 8.0f)
        {
            const glm::vec2 p = m_origin + glm::vec2(x, z);
            if (PastRoam(p.x, p.y) < 0.0f && Wildness(p.x, p.y) > 0.5f)
            {
                heights.push_back(Height(p.x, p.y));
            }
        }
    }
    if (heights.size() < 50)
    {
        return;
    }
    const size_t low = heights.size() / 14;
    std::nth_element(heights.begin(), heights.begin() + static_cast<std::ptrdiff_t>(low), heights.end());
    float level = std::min(heights[low], m_base - 1.2f);
    const auto under = [&](const glm::vec2& a, const glm::vec2& b)
    {
        const int steps = std::max(static_cast<int>(glm::distance(a, b) / 4.0f), 1);
        for (int k = 0; k <= steps; ++k)
        {
            const glm::vec2 p = glm::mix(a, b, static_cast<float>(k) / static_cast<float>(steps));
            level = PastRoam(p.x, p.y) < 0.0f ? std::min(level, Height(p.x, p.y) - 0.4f) : level;
        }
    };
    for (const auto& [a, b] : m_trails)
    {
        under(a, b);
    }
    for (const SitePlan::Road& road : m_roads)
    {
        for (size_t k = 0; k + 1 < road.line.size(); ++k)
        {
            under(road.line[k], road.line[k + 1]);
        }
    }
    if (level < m_base - 5.5f)
    {
        return;
    }
    constexpr float kShore = 0.27f;
    const float bank = (m_base - level) / kShore + 5.0f;
    // The roomiest of a good many places, on ground near its level
    glm::vec2 heart{0.0f};
    float best = 0.0f;
    float room = 0.0f;
    for (int attempt = 0; attempt < 420; ++attempt)
    {
        const glm::vec2 p = m_origin + glm::vec2(random.Range(-30.0f, m_size + 30.0f), random.Range(-30.0f, m_size + 30.0f));
        if (PastRoam(p.x, p.y) > -12.0f)
        {
            continue;
        }
        const float here = std::min(clear(p) - bank, 40.0f);
        const float score = here - 2.5f * std::max(Height(p.x, p.y) - level - 2.0f, 0.0f);
        if (here > 11.0f && score > best)
        {
            best = score;
            room = here;
            heart = p;
        }
    }
    if (best <= 0.0f)
    {
        return;
    }
    // Two or three rounds of water run together
    std::vector<glm::vec3> rounds{{heart.x, heart.y, room * 0.92f}};
    const float turn = random.Range(0.0f, 6.2831853f);
    for (int k = 0; k < 2; ++k)
    {
        const float a = turn + static_cast<float>(k) * random.Range(1.7f, 3.6f);
        const glm::vec2 p = heart + glm::vec2(std::cos(a), std::sin(a)) * (room * random.Range(0.75f, 1.05f));
        const float space = std::min(clear(p) - bank, room * 0.8f);
        if (space > 6.0f && PastRoam(p.x, p.y) < 25.0f)
        {
            rounds.push_back({p.x, p.y, space * 0.92f});
        }
    }
    const float deepest = std::clamp(room * 0.17f, 3.0f, 6.5f);
    m_waterLevel = level;
    m_lake = {heart.x, heart.y, room};
    ForRows(m_cells, [&](int j)
    {
        for (int i = 0; i <= m_cells; ++i)
        {
            const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            float out = 1.0e9f;
            for (const glm::vec3& round : rounds)
            {
                const float d = glm::distance(p, glm::vec2(round)) - round.z;
                const float h = std::clamp(0.5f + 0.5f * (out - d) / 9.0f, 0.0f, 1.0f);
                out = glm::mix(out, d, h) - 9.0f * h * (1.0f - h) * (out < 1.0e8f ? 1.0f : 0.0f);
            }
            if (out > 60.0f)
            {
                continue;
            }
            out += 4.0f * Fbm(p.x, p.y, 26.0f, 3, m_seed + 77u);
            const float bed = out > 0.0f ? level + out * kShore
                                         : level - deepest * (1.0f - std::exp(out * 0.36f / deepest)) + 0.3f * Fbm(p.x, p.y, 9.0f, 2, m_seed + 78u) * Smooth(0.0f, 6.0f, -out);
            float& height = m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)];
            // The lower of the two, eased where they meet
            const float h = std::clamp(0.5f + 0.5f * (height - bed) / 0.7f, 0.0f, 1.0f);
            height = glm::mix(height, bed, h) - 0.7f * h * (1.0f - h);
        }
    });
}

void SiteTerrain::PlanStream(const SitePlan& plan, uint64_t seed)
{
    Random random(seed);
    constexpr float kStep = 4.0f;
    // A stream to wade, or a river to swim
    const bool river = random.Unit() < 0.45f;
    const float half = river ? random.Range(6.0f, 9.5f) : random.Range(2.6f, 3.6f);
    const float water = river ? random.Range(1.6f, 2.2f) : 0.45f;
    const float bank = river ? water + 0.9f : 1.1f;
    const glm::vec2 landing{plan.landing.x, plan.landing.z};
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    const float reachOut = Extent() * 0.5f - 6.0f;
    // Over the world's own ground, banks and all, clear of the pad
    const auto open = [&](const glm::vec2& p)
    {
        if (!OnField(p.x, p.y) || glm::distance(p, landing) < 35.0f + half ||
            std::any_of(plan.outlying.begin(), plan.outlying.end(), [&](const SitePlan::Outlying& piece) { return glm::distance(p, piece.at) < 2.0f * half + piece.reach + 2.0f; }))
        {
            return false;
        }
        for (int r = 0; r < 9; ++r)
        {
            const float a = 0.785398f * static_cast<float>(r);
            const glm::vec2 q = r == 8 ? p : p + glm::vec2(std::cos(a), std::sin(a)) * (1.6f * half);
            if (OnField(q.x, q.y) && Wildness(q.x, q.y) < 0.97f)
            {
                return false;
            }
        }
        return true;
    };
    // The lowest ground across it at a place, bank to bank and a little past
    const auto lowest = [&](const glm::vec2& p, const glm::vec2& way)
    {
        const glm::vec2 across{-way.y, way.x};
        float low = Height(p.x, p.y);
        for (const float o : {-1.7f, -0.85f, 0.85f, 1.7f})
        {
            const glm::vec2 q = p + across * (o * half);
            low = std::min(low, Height(q.x, q.y));
        }
        return low;
    };
    // Where water already lies
    const auto intoWater = [&](const glm::vec2& p) { return m_water != Water::None && m_waterLevel - Height(p.x, p.y) > 0.4f; };

    // Its whole way planned at once over a grid of the site's ground
    constexpr float kGrid = 6.0f;
    const int cells = static_cast<int>(Extent() / kGrid);
    const auto cellAt = [&](int i, int j) { return m_min + glm::vec2((static_cast<float>(i) + 0.5f) * kGrid, (static_cast<float>(j) + 0.5f) * kGrid); };
    std::vector<uint8_t> passable(static_cast<size_t>(cells) * static_cast<size_t>(cells));
    std::vector<float> ground(passable.size());
    std::vector<float> valley(passable.size(), 0.0f);
    const auto nearArm = [&](const glm::vec2& p)
    {
        float nearest = 1.0e9f;
        for (const Arm& arm : m_arms)
        {
            glm::vec2 from{plan.landing.x, plan.landing.z};
            std::vector<glm::vec2> points = arm.line;
            points.push_back(arm.end);
            for (const glm::vec2& to : points)
            {
                const glm::vec2 ab = to - from;
                const float t = std::clamp(glm::dot(p - from, ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
                nearest = std::min(nearest, glm::distance(p, from + ab * t) - arm.halfWidth);
                from = to;
            }
        }
        return nearest;
    };
    for (int j = 0; j < cells; ++j)
    {
        for (int i = 0; i < cells; ++i)
        {
            const glm::vec2 p = cellAt(i, j);
            const size_t index = static_cast<size_t>(j) * static_cast<size_t>(cells) + static_cast<size_t>(i);
            passable[index] = open(p) ? 1 : 0;
            ground[index] = Height(p.x, p.y);
            valley[index] = 1.0f - Smooth(0.0f, 40.0f, nearArm(p));
        }
    }
    // In from the edge of the site's ground where it is highest
    std::vector<std::pair<float, float>> ways;
    for (int i = 0; i < 32; ++i)
    {
        const float a = (static_cast<float>(i) + random.Unit()) * 6.2831853f / 32.0f;
        const glm::vec2 out{std::cos(a), std::sin(a)};
        const glm::vec2 at = middle + out * (reachOut / std::max(std::abs(out.x), std::abs(out.y)));
        ways.emplace_back(Height(at.x, at.y) + random.Range(0.0f, 3.0f), a);
    }
    std::sort(ways.begin(), ways.end(), [](const auto& p, const auto& q) { return p.first > q.first; });
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const float a = ways[static_cast<size_t>(attempt)].second;
        const glm::vec2 out{std::cos(a), std::sin(a)};
        const glm::vec2 start = middle + out * (reachOut / std::max(std::abs(out.x), std::abs(out.y)));
        const int si = std::clamp(static_cast<int>((start.x - m_min.x) / kGrid), 0, cells - 1);
        const int sj = std::clamp(static_cast<int>((start.y - m_min.y) / kGrid), 0, cells - 1);
        const auto startIndex = static_cast<size_t>(sj) * static_cast<size_t>(cells) + static_cast<size_t>(si);
        if (!passable[startIndex])
        {
            continue;
        }
        std::vector<float> cost(passable.size(), 1.0e30f);
        std::vector<int> from(passable.size(), -1);
        using Entry = std::pair<float, size_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open2;
        cost[startIndex] = 0.0f;
        open2.emplace(0.0f, startIndex);
        size_t goal = SIZE_MAX;
        bool ends = false;
        while (!open2.empty())
        {
            const auto [spent, index] = open2.top();
            open2.pop();
            if (spent > cost[index])
            {
                continue;
            }
            const int i = static_cast<int>(index % static_cast<size_t>(cells));
            const int j = static_cast<int>(index / static_cast<size_t>(cells));
            const glm::vec2 p = cellAt(i, j);
            // Done: into the sea or a lake, or at the far side's edge
            if (intoWater(p))
            {
                goal = index;
                ends = true;
                break;
            }
            const bool edge = i <= 1 || j <= 1 || i >= cells - 2 || j >= cells - 2;
            if (edge && glm::dot(glm::normalize(p - middle), out) < -0.3f)
            {
                goal = index;
                break;
            }
            for (int dj = -1; dj <= 1; ++dj)
            {
                for (int di = -1; di <= 1; ++di)
                {
                    const int u = i + di;
                    const int v = j + dj;
                    if ((di == 0 && dj == 0) || u < 0 || v < 0 || u >= cells || v >= cells)
                    {
                        continue;
                    }
                    const size_t next = static_cast<size_t>(v) * static_cast<size_t>(cells) + static_cast<size_t>(u);
                    if (!passable[next])
                    {
                        continue;
                    }
                    const glm::vec2 q = cellAt(u, v);
                    const float length = (di != 0 && dj != 0) ? kGrid * 1.4142f : kGrid;
                    const float rise = std::max(ground[next] - ground[index], 0.0f);
                    // Dear outside where anybody may go
                    const float outside = PastRoam(q.x, q.y) > 0.0f ? 2.5f : 0.0f;
                    const float step = length * (1.0f + outside + 3.0f * valley[next]) + rise * 25.0f;
                    if (cost[index] + step < cost[next])
                    {
                        cost[next] = cost[index] + step;
                        from[next] = static_cast<int>(index);
                        open2.emplace(cost[next], next);
                    }
                }
            }
        }
        if (goal == SIZE_MAX)
        {
            continue;
        }
        std::vector<glm::vec2> path;
        for (int index = static_cast<int>(goal); index >= 0; index = from[static_cast<size_t>(index)])
        {
            path.push_back(cellAt(index % cells, index / cells));
        }
        std::reverse(path.begin(), path.end());
        path.front() = start;
        // Smoothed (corners cut, twice over) and laid out a few metres apart
        for (int pass = 0; pass < 3; ++pass)
        {
            std::vector<glm::vec2> cut{path.front()};
            for (size_t k = 0; k + 1 < path.size(); ++k)
            {
                cut.push_back(glm::mix(path[k], path[k + 1], 0.25f));
                cut.push_back(glm::mix(path[k], path[k + 1], 0.75f));
            }
            cut.push_back(path.back());
            path.swap(cut);
        }
        std::vector<glm::vec2> line{path.front()};
        float travelled = 0.0f;
        const float wiggle = random.Range(0.0f, 6.2831853f);
        for (size_t k = 1; k < path.size(); ++k)
        {
            const glm::vec2 a2 = path[k - 1];
            const glm::vec2 b2 = path[k];
            const float length = glm::distance(a2, b2);
            for (float s = kStep - std::fmod(travelled, kStep); s <= length; s += kStep)
            {
                const glm::vec2 at = glm::mix(a2, b2, s / std::max(length, 1.0e-3f));
                const glm::vec2 way = glm::normalize(b2 - a2);
                const float along = travelled + s;
                const glm::vec2 wound = at + glm::vec2(-way.y, way.x) * (std::sin(along / 37.0f + wiggle) * half * 0.6f);
                line.push_back(open(wound) ? wound : at);
            }
            travelled += length;
        }
        line.push_back(path.back());
        int inside = 0;
        for (const glm::vec2& p : line)
        {
            inside += PastRoam(p.x, p.y) < 0.0f ? 1 : 0;
        }
        if (line.size() < 4 || static_cast<float>(inside) * kStep < 60.0f)
        {
            continue;
        }
        // Its bed, falling as it goes
        std::vector<float> bed(line.size());
        for (size_t k = 0; k < line.size(); ++k)
        {
            const glm::vec2 way = glm::normalize(line[std::min(k + 1, line.size() - 1)] - line[k > 0 ? k - 1 : 0]);
            bed[k] = lowest(line[k], way) - bank;
            if (k > 0)
            {
                bed[k] = std::min(bed[k], bed[k - 1]);
            }
        }
        Stream stream;
        stream.line = line;
        stream.water = water;
        stream.bank = bank;
        for (size_t k = 0; k < line.size(); ++k)
        {
            stream.half.push_back(half);
            stream.surface.push_back(bed[k] + water);
        }
        // On over the land far off, where it is only seen
        const auto onward = [&](glm::vec2 at, glm::vec2 way)
        {
            std::vector<glm::vec2> far{at};
            const float away = std::atan2(way.y, way.x);
            float h = away;
            for (int step = 0; step < 160; ++step)
            {
                h += random.Range(-0.12f, 0.12f);
                h = away + std::clamp(std::remainder(h - away, 6.2831853f), -0.9f, 0.9f);
                at += glm::vec2(std::cos(h), std::sin(h)) * 12.0f;
                if (glm::distance(at, middle) > kFar * 0.75f)
                {
                    break;
                }
                far.push_back(at);
            }
            return far;
        };
        stream.upstream = onward(line.front(), glm::normalize(line.front() - middle));
        std::reverse(stream.upstream.begin(), stream.upstream.end());
        if (!ends)
        {
            stream.downstream = onward(line.back(), glm::normalize(line.back() - middle));
        }
        // Its bed carved in
        const size_t n = line.size();
        // As far out as its banks and a gorge's walls go up to the ground
        const float reach = half + 8.0f / 0.34f + 30.0f / 1.2f;
        const size_t side = static_cast<size_t>(m_cells + 1);
        std::vector<float> nearest(m_heights.size(), 1.0e9f);
        std::vector<float> carved(m_heights.size(), 1.0e9f);
        for (size_t k = 0; k + 1 < n; ++k)
        {
            const glm::vec2 lo = glm::min(line[k], line[k + 1]) - glm::vec2(reach);
            const glm::vec2 hi = glm::max(line[k], line[k + 1]) + glm::vec2(reach);
            const int i0 = std::max(0, static_cast<int>((lo.x - m_min.x) / kCell));
            const int i1 = std::min(m_cells, static_cast<int>((hi.x - m_min.x) / kCell) + 1);
            const int j0 = std::max(0, static_cast<int>((lo.y - m_min.y) / kCell));
            const int j1 = std::min(m_cells, static_cast<int>((hi.y - m_min.y) / kCell) + 1);
            const glm::vec2 ab = line[k + 1] - line[k];
            for (int j = j0; j <= j1; ++j)
            {
                for (int i = i0; i <= i1; ++i)
                {
                    const glm::vec2 p = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
                    const float t = std::clamp(glm::dot(p - line[k], ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
                    const float d = glm::distance(p, line[k] + ab * t);
                    const size_t index = static_cast<size_t>(j) * side + static_cast<size_t>(i);
                    if (d > reach || d >= nearest[index])
                    {
                        continue;
                    }
                    nearest[index] = d;
                    const float floor = glm::mix(stream.surface[k], stream.surface[k + 1], t) - water;
                    const float x = d / half;
                    // Its bed rising to its banks over its own width
                    const float up = std::max(x - 1.0f, 0.0f) * half;
                    carved[index] = floor + bank * std::min(x, 1.0f) * std::min(x, 1.0f) + std::min(up * 0.34f, 8.0f) + std::max(up - 8.0f / 0.34f, 0.0f) * 1.2f;
                    // To its water's edge and a little up its banks
                    m_bed[index] = std::max(m_bed[index], 1.0f - Smooth(0.7f, 1.15f, x));
                }
            }
        }
        for (size_t index = 0; index < m_heights.size(); ++index)
        {
            m_heights[index] = std::min(m_heights[index], carved[index]);
        }
        m_streams.push_back(std::move(stream));
        return;
    }
}

float SiteTerrain::BedAt(float x, float z) const
{
    if (m_bed.empty() || !OnField(x, z))
    {
        return 0.0f;
    }
    const float u = std::clamp((x - m_min.x) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const float v = std::clamp((z - m_min.y) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const int i = static_cast<int>(u);
    const int j = static_cast<int>(v);
    const auto at = [&](int a, int b) { return m_bed[static_cast<size_t>(b) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(a)]; };
    const float fx = u - static_cast<float>(i);
    const float fz = v - static_cast<float>(j);
    return glm::mix(glm::mix(at(i, j), at(i + 1, j), fx), glm::mix(at(i, j + 1), at(i + 1, j + 1), fx), fz);
}

float SiteTerrain::WaterSurface(float x, float z) const
{
    const float main = m_water == Water::None ? -1.0e9f : m_waterLevel;
    // The stream's surface across from the nearest of its line
    const glm::vec2 p{x, z};
    float nearest = 1.0e9f;
    float stream = -1.0e9f;
    float deepest = 0.0f;
    for (const Stream& each : m_streams)
    {
        for (size_t k = 0; k + 1 < each.line.size(); ++k)
        {
            const glm::vec2 a = each.line[k];
            const glm::vec2 ab = each.line[k + 1] - a;
            const float reach = std::max(each.half[k], each.half[k + 1]) * 3.0f;
            if (std::abs(p.x - a.x) > reach + 4.0f || std::abs(p.y - a.y) > reach + 4.0f)
            {
                continue;
            }
            // Where it falls, only the pool at its foot
            const bool falls = each.surface[k] - each.surface[k + 1] > kFalls;
            if (falls && ((k + 2 < each.line.size() && each.surface[k + 1] - each.surface[k + 2] > kFalls) || Height(x, z) >= each.surface[k + 1]))
            {
                continue;
            }
            const float t = std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
            const float d = glm::distance(p, a + ab * t);
            const float half = glm::mix(each.half[k], each.half[k + 1], t);
            if (d < std::min(half * 3.0f, half + 2.5f) && d < nearest)
            {
                nearest = d;
                stream = falls ? each.surface[k + 1] : glm::mix(each.surface[k], each.surface[k + 1], t);
                deepest = each.water + 1.2f;
            }
        }
    }
    // Nor stream water deeper than that stream is anywhere
    if (stream > -1.0e8f && stream - Height(x, z) > deepest)
    {
        stream = -1.0e9f;
    }
    return std::max(main, stream);
}

float SiteTerrain::Height(float x, float z) const
{
    if (m_heights.empty())
    {
        return m_base;
    }
    const float u = std::clamp((x - m_min.x) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const float v = std::clamp((z - m_min.y) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const int i = static_cast<int>(u);
    const int j = static_cast<int>(v);
    const float tx = u - static_cast<float>(i);
    const float tz = v - static_cast<float>(j);
    const float a = At(i, j);
    const float b = At(i + 1, j);
    const float c = At(i, j + 1);
    const float d = At(i + 1, j + 1);
    if (OtherWay(i, j))
    {
        return tx >= tz ? a + (b - a) * tx + (d - b) * tz : a + (d - c) * tx + (c - a) * tz;
    }
    return tx + tz <= 1.0f ? a + (b - a) * tx + (c - a) * tz : d + (c - d) * (1.0f - tx) + (b - d) * (1.0f - tz);
}

bool SiteTerrain::OtherWay(int i, int j) const
{
    return std::abs(At(i, j) - At(i + 1, j + 1)) + 0.05f < std::abs(At(i + 1, j) - At(i, j + 1));
}

glm::vec3 SiteTerrain::Normal(float x, float z) const
{
    const float e = kCell;
    const float dx = Height(x + e, z) - Height(x - e, z);
    const float dz = Height(x, z + e) - Height(x, z - e);
    return glm::normalize(glm::vec3(-dx, 2.0f * e, -dz));
}

glm::vec3 SiteTerrain::VertexNormal(int i, int j) const
{
    const int il = std::max(i - 1, 0);
    const int ir = std::min(i + 1, m_cells);
    const int jd = std::max(j - 1, 0);
    const int ju = std::min(j + 1, m_cells);
    // Over the corners beside it too, so a wall running aslant the grid is lit as one wall
    const float dx = ((At(ir, j) - At(il, j)) * 0.5f + (At(ir, jd) - At(il, jd) + At(ir, ju) - At(il, ju)) * 0.25f) / (static_cast<float>(ir - il) * kCell);
    const float dz = ((At(i, ju) - At(i, jd)) * 0.5f + (At(il, ju) - At(il, jd) + At(ir, ju) - At(ir, jd)) * 0.25f) / (static_cast<float>(ju - jd) * kCell);
    return glm::normalize(glm::vec3(-dx, 1.0f, -dz));
}

void SiteTerrain::DrawnCorners(float x, float z, int (&i)[3], int (&j)[3], float (&weight)[3]) const
{
    // As Height divides a cell
    const float u = std::clamp((x - m_min.x) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const float v = std::clamp((z - m_min.y) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const int ci = static_cast<int>(u);
    const int cj = static_cast<int>(v);
    const float tx = u - static_cast<float>(ci);
    const float tz = v - static_cast<float>(cj);
    if (OtherWay(ci, cj))
    {
        i[0] = ci;     j[0] = cj;     weight[0] = 1.0f - std::max(tx, tz);
        i[1] = tx >= tz ? ci + 1 : ci; j[1] = tx >= tz ? cj : cj + 1; weight[1] = std::abs(tx - tz);
        i[2] = ci + 1; j[2] = cj + 1; weight[2] = std::min(tx, tz);
    }
    else if (tx + tz <= 1.0f)
    {
        i[0] = ci;     j[0] = cj;     weight[0] = 1.0f - tx - tz;
        i[1] = ci + 1; j[1] = cj;     weight[1] = tx;
        i[2] = ci;     j[2] = cj + 1; weight[2] = tz;
    }
    else
    {
        i[0] = ci + 1; j[0] = cj + 1; weight[0] = tx + tz - 1.0f;
        i[1] = ci;     j[1] = cj + 1; weight[1] = 1.0f - tx;
        i[2] = ci + 1; j[2] = cj;     weight[2] = 1.0f - tz;
    }
}

glm::vec3 SiteTerrain::DrawnNormal(float x, float z) const
{
    if (m_heights.empty())
    {
        return {0.0f, 1.0f, 0.0f};
    }
    int i[3];
    int j[3];
    float weight[3];
    DrawnCorners(x, z, i, j, weight);
    glm::vec3 normal{0.0f};
    for (int k = 0; k < 3; ++k)
    {
        normal += VertexNormal(i[k], j[k]) * weight[k];
    }
    return glm::normalize(normal);
}

glm::vec3 SiteTerrain::DrawnColour(float x, float z, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    if (m_heights.empty())
    {
        return Colour(x, z, Normal(x, z), ground, rock, grown);
    }
    int i[3];
    int j[3];
    float weight[3];
    DrawnCorners(x, z, i, j, weight);
    glm::vec3 colour{0.0f};
    for (int k = 0; k < 3; ++k)
    {
        const float cx = m_min.x + static_cast<float>(i[k]) * kCell;
        const float cz = m_min.y + static_cast<float>(j[k]) * kCell;
        colour += Colour(cx, cz, VertexNormal(i[k], j[k]), ground, rock, grown) * weight[k];
    }
    return colour;
}

float SiteTerrain::Wildness(float x, float z) const
{
    if (m_wild.empty())
    {
        return 1.0f;
    }
    const int i = std::clamp(static_cast<int>(std::round((x - m_min.x) / kCell)), 0, m_cells);
    const int j = std::clamp(static_cast<int>(std::round((z - m_min.y) / kCell)), 0, m_cells);
    float wild = m_wild[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)];
    wild = std::min(wild, 1.0f - Worn(x, z));
    if (!m_burns.empty())
    {
        wild = std::min(wild, 1.0f - std::max(Burnt(x, z), Ploughed(x, z)));
    }
    return m_roads.empty() ? wild : std::min(wild, Smooth(1.0f, 5.0f, FromRoad(x, z)));
}

float SiteTerrain::Lie(float x, float z) const
{
    if (m_lie.empty() || !OnField(x, z))
    {
        // By the shape of the great landforms past the field
        constexpr float e = 90.0f;
        const float here = Macro(x, z);
        const float round = (Macro(x + e, z) + Macro(x - e, z) + Macro(x, z + e) + Macro(x, z - e)) * 0.25f;
        return std::clamp((here - round) * 0.12f, -1.0f, 1.0f);
    }
    const float u = std::clamp((x - m_min.x) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const float v = std::clamp((z - m_min.y) / kCell, 0.0f, static_cast<float>(m_cells) - 1.0e-3f);
    const int i = static_cast<int>(u);
    const int j = static_cast<int>(v);
    const auto at = [&](int a, int b) { return m_lie[static_cast<size_t>(b) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(a)]; };
    return glm::mix(glm::mix(at(i, j), at(i + 1, j), u - static_cast<float>(i)), glm::mix(at(i, j + 1), at(i + 1, j + 1), u - static_cast<float>(i)),
                    v - static_cast<float>(j));
}

bool SiteTerrain::NearOpening(float x, float z, float pad) const
{
    for (const auto& [lo, hi] : m_openings)
    {
        if (hi.x > lo.x && x > lo.x - pad && x < hi.x + pad && z > lo.y - pad && z < hi.y + pad)
        {
            return true;
        }
    }
    return false;
}

bool SiteTerrain::Holed(const glm::vec2& at) const
{
    return std::any_of(m_holes.begin(), m_holes.end(), [&](const auto& hole)
                       { return at.x > hole.first.x && at.x < hole.second.x && at.y > hole.first.y && at.y < hole.second.y; });
}

bool SiteTerrain::LeftOut(int i, int j) const
{
    // Every corner of it in some hole
    const glm::vec2 low = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
    const glm::vec2 high = low + glm::vec2(kCell);
    const auto inHole = [&](glm::vec2 p)
    {
        return std::any_of(m_holes.begin(), m_holes.end(), [&](const auto& hole)
                           { return p.x >= hole.first.x && p.y >= hole.first.y && p.x <= hole.second.x && p.y <= hole.second.y; });
    };
    return inHole(low) && inHole(high) && inHole({low.x, high.y}) && inHole({high.x, low.y});
}

bool SiteTerrain::InReach(int chunkX, int chunkZ) const
{
    // Anywhere anybody may go (PastRoam), with room to spare
    const glm::vec2 low = m_min + glm::vec2(static_cast<float>(chunkX), static_cast<float>(chunkZ)) * (kCell * kChunkCells);
    constexpr int kLooks = 6;
    const float apart = kCell * kChunkCells / static_cast<float>(kLooks);
    for (int j = 0; j <= kLooks; ++j)
    {
        for (int i = 0; i <= kLooks; ++i)
        {
            if (PastRoam(low.x + static_cast<float>(i) * apart, low.y + static_cast<float>(j) * apart) < 10.0f + apart)
            {
                return true;
            }
        }
    }
    return false;
}

float SiteTerrain::Rockiness(const glm::vec3& normal)
{
    // Ground on the gentle, the rock showing through as it steepens
    return 1.0f - Smooth(kSteepCosine - 0.06f, 0.94f, normal.y);
}

MeshData SiteTerrain::Mesh(int chunkX, int chunkZ, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    MeshData mesh;
    const int i0 = chunkX * kChunkCells;
    const int j0 = chunkZ * kChunkCells;
    const int i1 = std::min(i0 + kChunkCells, m_cells);
    const int j1 = std::min(j0 + kChunkCells, m_cells);
    if (i0 >= i1 || j0 >= j1)
    {
        return mesh;
    }
    const auto pack = [](const glm::vec3& c, float bed)
    {
        const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        // Its alpha how much of it is a stream's bed
        return channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (channel(1.0f - 0.6f * bed) << 24);
    };
    const int across = i1 - i0 + 1;
    for (int j = j0; j <= j1; ++j)
    {
        for (int i = i0; i <= i1; ++i)
        {
            const float x = m_min.x + static_cast<float>(i) * kCell;
            const float z = m_min.y + static_cast<float>(j) * kCell;
            MeshVertex vertex;
            vertex.position = {x, At(i, j), z};
            vertex.normal = VertexNormal(i, j);
            vertex.uv = {SecondLean(x, z), kLeanKnown};
            vertex.color = pack(Colour(x, z, vertex.normal, ground, rock, grown), m_bed[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)]);
            mesh.vertices.push_back(vertex);
        }
    }
    // A point inside a cell, as the cell has it
    const auto inside = [&](int i, int j, float x, float z)
    {
        const float u = std::clamp((x - (m_min.x + static_cast<float>(i) * kCell)) / kCell, 0.0f, 1.0f);
        const float v = std::clamp((z - (m_min.y + static_cast<float>(j) * kCell)) / kCell, 0.0f, 1.0f);
        const auto blend = [&](auto a, auto b, auto c, auto d) { return (a * (1.0f - u) + b * u) * (1.0f - v) + (c * (1.0f - u) + d * u) * v; };
        const auto bedAt = [&](int ii, int jj) { return m_bed[static_cast<size_t>(jj) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(ii)]; };
        MeshVertex vertex;
        vertex.position = {x, blend(At(i, j), At(i + 1, j), At(i, j + 1), At(i + 1, j + 1)), z};
        vertex.normal = glm::normalize(blend(VertexNormal(i, j), VertexNormal(i + 1, j), VertexNormal(i, j + 1), VertexNormal(i + 1, j + 1)));
        vertex.uv = {SecondLean(x, z), kLeanKnown};
        vertex.color = pack(Colour(x, z, vertex.normal, ground, rock, grown), blend(bedAt(i, j), bedAt(i + 1, j), bedAt(i, j + 1), bedAt(i + 1, j + 1)));
        return vertex;
    };
    for (int j = j0; j < j1; ++j)
    {
        for (int i = i0; i < i1; ++i)
        {
            // None where a building with basements stands
            if (LeftOut(i, j))
            {
                continue;
            }
            const glm::vec2 low = m_min + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kCell;
            const glm::vec2 high = low + glm::vec2(kCell);
            // Partly over one
            std::vector<float> xs{low.x, high.x};
            std::vector<float> zs{low.y, high.y};
            for (const auto& [from, to] : m_holes)
            {
                if (from.x < high.x && to.x > low.x && from.y < high.y && to.y > low.y)
                {
                    for (const float x : {from.x, to.x})
                    {
                        if (x > low.x && x < high.x)
                        {
                            xs.push_back(x);
                        }
                    }
                    for (const float z : {from.y, to.y})
                    {
                        if (z > low.y && z < high.y)
                        {
                            zs.push_back(z);
                        }
                    }
                }
            }
            if (xs.size() == 2 && zs.size() == 2)
            {
                // Two triangles, wound to face up
                const uint32_t a = static_cast<uint32_t>((j - j0) * across + (i - i0));
                const uint32_t b = a + 1;
                const uint32_t c = a + static_cast<uint32_t>(across);
                const uint32_t d = c + 1;
                if (OtherWay(i, j))
                {
                    mesh.indices.insert(mesh.indices.end(), {a, c, d, a, d, b});
                }
                else
                {
                    mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
                }
                continue;
            }
            std::sort(xs.begin(), xs.end());
            std::sort(zs.begin(), zs.end());
            for (size_t zi = 0; zi + 1 < zs.size(); ++zi)
            {
                for (size_t xi = 0; xi + 1 < xs.size(); ++xi)
                {
                    if (xs[xi + 1] - xs[xi] < 1e-3f || zs[zi + 1] - zs[zi] < 1e-3f)
                    {
                        continue;
                    }
                    if (Holed({(xs[xi] + xs[xi + 1]) * 0.5f, (zs[zi] + zs[zi + 1]) * 0.5f}))
                    {
                        continue;
                    }
                    const uint32_t a = static_cast<uint32_t>(mesh.vertices.size());
                    mesh.vertices.push_back(inside(i, j, xs[xi], zs[zi]));
                    mesh.vertices.push_back(inside(i, j, xs[xi + 1], zs[zi]));
                    mesh.vertices.push_back(inside(i, j, xs[xi], zs[zi + 1]));
                    mesh.vertices.push_back(inside(i, j, xs[xi + 1], zs[zi + 1]));
                    mesh.indices.insert(mesh.indices.end(), {a, a + 2, a + 1, a + 1, a + 2, a + 3});
                }
            }
        }
    }
    return mesh;
}

MeshData SiteTerrain::Bank(const FacilityLayout& building, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    MeshData mesh;
    if (building.bank.side < 0 || m_heights.empty())
    {
        return mesh;
    }
    // A grid half a metre fine round the building, on the lines of its walls
    constexpr float kStep = 0.5f;
    constexpr float kOver = 0.03f;
    glm::vec2 min;
    glm::vec2 max;
    SitePlan::Footprint(building, 0.0f, min, max);
    const glm::vec2 from = min - glm::vec2(kBankOut);
    const int nx = static_cast<int>(std::round((max.x - min.x + 2.0f * kBankOut) / kStep));
    const int nz = static_cast<int>(std::round((max.y - min.y + 2.0f * kBankOut) / kStep));
    const float floor = building.GroundLevel();
    // Its surface at a place, and whether it stands over the land there
    const auto surface = [&](glm::vec2 p, bool* raised)
    {
        const glm::vec2 wall = glm::clamp(p, min, max);
        const float out = glm::length(p - wall);
        const float land = Height(p.x, p.y) + kOver;
        float at = land;
        if (out < kBankOut)
        {
            // From its height against the wall, curving down to the land kBankOut out
            const glm::vec2 edge = out > 1.0e-4f ? wall + (p - wall) / out * kBankOut : wall;
            const float far = Height(edge.x, edge.y) + kOver;
            const float top = floor + building.BankAt(wall);
            at = top + (far - top) * std::pow(out / kBankOut, 1.6f);
            // Lumpy as earth thrown up is, a little
            at += Fbm(p.x, p.y, 3.0f, 3, m_seed + 0xBA4Cu) * 0.16f * Smooth(0.5f, 2.0f, out) * Smooth(0.0f, 0.4f, at - land);
            at = std::max(at, land);
        }
        if (raised != nullptr)
        {
            *raised = at > land + 0.002f;
        }
        return at;
    };
    const auto pack = [](const glm::vec3& c)
    {
        const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (255u << 24);
    };
    std::vector<bool> raised(static_cast<size_t>((nx + 1) * (nz + 1)));
    std::vector<bool> inside(raised.size());
    for (int j = 0; j <= nz; ++j)
    {
        for (int i = 0; i <= nx; ++i)
        {
            const glm::vec2 p = from + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * kStep;
            const size_t k = static_cast<size_t>(j * (nx + 1) + i);
            bool up = false;
            MeshVertex vertex;
            vertex.position = {p.x, surface(p, &up), p.y};
            raised[k] = up;
            inside[k] = p.x > min.x + 0.01f && p.x < max.x - 0.01f && p.y > min.y + 0.01f && p.y < max.y - 0.01f;
            // Where it is the land's, the land's own normal and colour as drawn there
            if (up)
            {
                const float e = kStep * 0.5f;
                const float dx = surface(p + glm::vec2(e, 0.0f), nullptr) - surface(p - glm::vec2(e, 0.0f), nullptr);
                const float dz = surface(p + glm::vec2(0.0f, e), nullptr) - surface(p - glm::vec2(0.0f, e), nullptr);
                vertex.normal = glm::normalize(glm::vec3(-dx, 2.0f * e, -dz));
                vertex.color = pack(Colour(p.x, p.y, vertex.normal, ground, rock, grown));
            }
            else
            {
                vertex.normal = DrawnNormal(p.x, p.y);
                vertex.color = pack(DrawnColour(p.x, p.y, ground, rock, grown));
            }
            vertex.uv = p;
            mesh.vertices.push_back(vertex);
        }
    }
    // A square wherever any corner of it stands over the land
    for (int j = 0; j < nz; ++j)
    {
        for (int i = 0; i < nx; ++i)
        {
            const uint32_t a = static_cast<uint32_t>(j * (nx + 1) + i);
            const uint32_t b = a + 1;
            const uint32_t c = a + static_cast<uint32_t>(nx + 1);
            const uint32_t d = c + 1;
            if (inside[a] || inside[b] || inside[c] || inside[d] || !(raised[a] || raised[b] || raised[c] || raised[d]))
            {
                continue;
            }
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    if (mesh.indices.empty())
    {
        mesh.vertices.clear();
    }
    return mesh;
}

std::vector<float> SiteTerrain::FarLines() const
{
    // Lines across it a cell or so apart near the site
    const float inner = Extent() * 0.5f;
    std::vector<float> offsets{0.0f};
    for (float o = 0.0f; o < kFar;)
    {
        o += o < inner ? 16.0f : std::clamp(o * 0.035f, 10.0f, 320.0f);
        offsets.push_back(std::min(o, kFar));
    }
    std::vector<float> lines;
    for (auto it = offsets.rbegin(); it != offsets.rend(); ++it)
    {
        lines.push_back(-*it);
    }
    lines.insert(lines.end(), offsets.begin() + 1, offsets.end());
    return lines;
}

float SiteTerrain::FarHeight(float x, float z) const
{
    // Under the height field where they overlap
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    const float inner = Extent() * 0.5f;
    const glm::vec2 local = glm::abs(glm::vec2(x, z) - middle);
    // Not on the field's own edge, where the two meet
    const float under = local.x < inner - 1.0f && local.y < inner - 1.0f ? 0.8f : 0.0f;
    return FarSurface(x, z) - under;
}

float SiteTerrain::FarSurface(float x, float z) const
{
    // The land far off as it is, and a stream's valley out over it
    float valley = 0.0f;
    if (!m_streams.empty())
    {
        const glm::vec2 p{x, z};
        for (const Stream& stream : m_streams)
        {
            const float wide = std::max(stream.half.empty() ? 3.0f : stream.half.front(), 4.0f) * 6.0f;
            for (const std::vector<glm::vec2>* far : {&stream.upstream, &stream.downstream})
            {
                for (size_t k = 0; k + 1 < far->size(); ++k)
                {
                    const glm::vec2 a = (*far)[k];
                    const glm::vec2 ab = (*far)[k + 1] - a;
                    if (std::abs(p.x - a.x) > wide + 40.0f || std::abs(p.y - a.y) > wide + 40.0f)
                    {
                        continue;
                    }
                    const float t = std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
                    valley = std::max(valley, 5.0f * (1.0f - Smooth(wide * 0.3f, wide, glm::distance(p, a + ab * t))));
                }
            }
        }
    }
    return m_base + Natural(x, z) - valley;
}

bool SiteTerrain::OnField(float x, float z) const
{
    const glm::vec2 local = glm::vec2(x, z) - m_min;
    return local.x >= 0.0f && local.y >= 0.0f && local.x <= Extent() && local.y <= Extent();
}

float SiteTerrain::GroundHeight(float x, float z) const
{
    if (m_heights.empty() || OnField(x, z))
    {
        return Height(x, z);
    }
    // Past the field, the land round it as it is drawn (FarMesh)
    return DrawnFar(x, z, true);
}

float SiteTerrain::DrawnFar(float x, float z, bool lowered) const
{
    if (m_farLines.size() < 2)
    {
        return lowered ? FarHeight(x, z) : FarSurface(x, z);
    }
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    const auto cell = [&](float offset, float& t)
    {
        const auto above = std::upper_bound(m_farLines.begin(), m_farLines.end(), offset);
        const auto i = static_cast<size_t>(std::clamp<std::ptrdiff_t>(above - m_farLines.begin() - 1, 0, static_cast<std::ptrdiff_t>(m_farLines.size()) - 2));
        t = std::clamp((offset - m_farLines[i]) / std::max(m_farLines[i + 1] - m_farLines[i], 1.0e-3f), 0.0f, 1.0f);
        return i;
    };
    float tx = 0.0f;
    float tz = 0.0f;
    const size_t i = cell(x - middle.x, tx);
    const size_t j = cell(z - middle.y, tz);
    const float x0 = middle.x + m_farLines[i];
    const float x1 = middle.x + m_farLines[i + 1];
    const float z0 = middle.y + m_farLines[j];
    const float z1 = middle.y + m_farLines[j + 1];
    const auto at = [&](float px, float pz) { return lowered ? FarHeight(px, pz) : FarSurface(px, pz); };
    const float a = at(x0, z0);
    const float b = at(x1, z0);
    const float c = at(x0, z1);
    const float d = at(x1, z1);
    return tx + tz <= 1.0f ? a + (b - a) * tx + (c - a) * tz : d + (c - d) * (1.0f - tx) + (b - d) * (1.0f - tz);
}

glm::vec3 SiteTerrain::GroundNormal(float x, float z) const
{
    if (m_heights.empty() || OnField(x, z))
    {
        return Normal(x, z);
    }
    constexpr float e = 4.0f;
    return glm::normalize(glm::vec3(-(Natural(x + e, z) - Natural(x - e, z)), 2.0f * e, -(Natural(x, z + e) - Natural(x, z - e))));
}

MeshData SiteTerrain::FarMesh(const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    MeshData mesh;
    if (m_heights.empty())
    {
        return mesh;
    }
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    const float inner = Extent() * 0.5f;
    const std::vector<float> lines = FarLines();
    const auto n = static_cast<int>(lines.size());
    const auto pack = [](const glm::vec3& c, float bed)
    {
        const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        // Its alpha how much of it is a stream's bed
        return channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | (channel(1.0f - 0.6f * bed) << 24);
    };
    mesh.vertices.resize(static_cast<size_t>(n) * static_cast<size_t>(n));
    ForRows(n - 1, [&](int j)
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = middle.x + lines[static_cast<size_t>(i)];
            const float z = middle.y + lines[static_cast<size_t>(j)];
            const float e = std::max(4.0f, std::abs(lines[static_cast<size_t>(std::min(i + 1, n - 1))] - lines[static_cast<size_t>(i)]) * 0.5f);
            MeshVertex vertex;
            vertex.position = {x, FarHeight(x, z), z};
            vertex.normal = glm::normalize(glm::vec3(-(Natural(x + e, z) - Natural(x - e, z)), 2.0f * e, -(Natural(x, z + e) - Natural(x, z - e))));
            vertex.uv = {SecondLean(x, z), kLeanKnown};
            vertex.color = pack(Colour(x, z, vertex.normal, ground, rock, grown), 0.0f);
            mesh.vertices[static_cast<size_t>(j) * static_cast<size_t>(n) + static_cast<size_t>(i)] = vertex;
        }
    });
    // Every square of it but those wholly inside the height field
    const float hole = inner - 6.0f;
    for (int j = 0; j + 1 < n; ++j)
    {
        for (int i = 0; i + 1 < n; ++i)
        {
            const float x0 = lines[static_cast<size_t>(i)];
            const float x1 = lines[static_cast<size_t>(i + 1)];
            const float z0 = lines[static_cast<size_t>(j)];
            const float z1 = lines[static_cast<size_t>(j + 1)];
            if (x0 >= -hole && x1 <= hole && z0 >= -hole && z1 <= hole)
            {
                continue;
            }
            const auto a = static_cast<uint32_t>(j * n + i);
            const uint32_t b = a + 1;
            const auto c = static_cast<uint32_t>(a + static_cast<uint32_t>(n));
            const uint32_t d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    return mesh;
}

glm::vec2 SiteTerrain::Current(float x, float z) const
{
    const glm::vec2 p{x, z};
    float nearest = 1.0e9f;
    glm::vec2 current{0.0f};
    for (const Stream& each : m_streams)
    {
        for (size_t k = 0; k + 1 < each.line.size(); ++k)
        {
            const glm::vec2 a = each.line[k];
            const glm::vec2 ab = each.line[k + 1] - a;
            const float half = each.half[k];
            if (std::abs(p.x - a.x) > half + 8.0f || std::abs(p.y - a.y) > half + 8.0f)
            {
                continue;
            }
            const float long2 = std::max(glm::dot(ab, ab), 1.0e-4f);
            const float d = glm::distance(p, a + ab * std::clamp(glm::dot(p - a, ab) / long2, 0.0f, 1.0f));
            if (d < half && d < nearest)
            {
                nearest = d;
                // Quickest down its middle, and where it runs steep
                const float across = d / half;
                const float steep = std::clamp((each.surface[k] - each.surface[k + 1]) / std::sqrt(long2), 0.0f, 0.5f);
                current = ab / std::sqrt(long2) * ((0.55f + 3.5f * steep) * (1.0f - across * across));
            }
        }
    }
    // Slack where it runs into standing water
    return m_water != Water::None && nearest < 1.0e8f && Height(x, z) < m_waterLevel ? glm::vec2(0.0f) : current;
}

void SiteTerrain::FindFalls()
{
    m_falls.clear();
    for (size_t s = 0; s < m_streams.size(); ++s)
    {
        const Stream& stream = m_streams[s];
        const auto drop = [&](size_t k) { return stream.surface[k] - stream.surface[k + 1]; };
        for (size_t k = 0; k + 1 < stream.line.size(); ++k)
        {
            if (drop(k) <= kFalls)
            {
                continue;
            }
            // The run, from its lip to its foot
            size_t to = k + 1;
            float steepest = drop(k);
            while (to + 1 < stream.line.size() && drop(to) > kFalls)
            {
                steepest = std::max(steepest, drop(to));
                ++to;
            }
            const float total = glm::distance(stream.line[k], stream.line[to]);
            if (steepest >= 2.5f && total > 0.5f)
            {
                Fall fall;
                fall.stream = s;
                fall.from = k;
                fall.to = to;
                fall.lip = {stream.line[k].x, stream.surface[k], stream.line[k].y};
                fall.foot = {stream.line[to].x, stream.surface[to], stream.line[to].y};
                fall.way = (stream.line[to] - stream.line[k]) / total;
                fall.half = stream.half[k] * 0.92f;
                fall.halfFoot = std::max(stream.half[to], stream.half[k]) * 0.98f;
                fall.steps = std::clamp(static_cast<int>(std::ceil(fall.Drop() / 0.5f)), 4, 90);
                constexpr int kLanes = Fall::kLanes;
                fall.out.assign(static_cast<size_t>((fall.steps + 1) * kLanes), 0.0f);
                const auto cell = [&](int row, int lane) -> float& { return fall.out[static_cast<size_t>(row * kLanes + lane)]; };
                // Down the face lane by lane, never back in under it
                for (int lane = 0; lane < kLanes; ++lane)
                {
                    float out = 0.0f;
                    for (int row = 1; row <= fall.steps; ++row)
                    {
                        for (;; out += 0.2f)
                        {
                            cell(row, lane) = out;
                            const glm::vec3 at = fall.At(row, lane);
                            if (out > total + 4.0f || Height(at.x, at.z) < at.y - 0.1f)
                            {
                                break;
                            }
                        }
                        cell(row, lane) = std::max(out + 0.18f, std::min(0.3f * std::sqrt(fall.Drop() * static_cast<float>(row) / static_cast<float>(fall.steps)), 0.45f));
                    }
                }
                // Smooth over the rock's ledges, never into it
                for (int pass = 0; pass < 6; ++pass)
                {
                    const std::vector<float> was = fall.out;
                    const auto old = [&](int row, int lane) { return was[static_cast<size_t>(std::clamp(row, 0, fall.steps) * kLanes + std::clamp(lane, 0, kLanes - 1))]; };
                    for (int row = 1; row <= fall.steps; ++row)
                    {
                        for (int lane = 0; lane < kLanes; ++lane)
                        {
                            const float round = (old(row - 1, lane) + old(row + 1, lane) + old(row, lane - 1) + old(row, lane + 1)) * 0.25f;
                            cell(row, lane) = std::max(old(row, lane), round);
                        }
                    }
                }
                m_falls.push_back(std::move(fall));
            }
            k = to - 1;
        }
    }
}

float SiteTerrain::WaterDepth(float x, float z) const
{
    const float surface = WaterSurface(x, z);
    if (surface < -1.0e8f)
    {
        return -1.0e9f;
    }
    // On the height field where it is (what is walked on)
    return surface - (OnField(x, z) ? Height(x, z) : m_base + Natural(x, z));
}

float SiteTerrain::WaterLineSpacing(float x, float z) const
{
    // As WaterMesh lays them
    const glm::vec2 off = glm::abs(glm::vec2(x, z) - WaterMiddle());
    const float away = std::max(off.x, off.y);
    // Eased from the one to the other over the outer half of the fine reach
    return glm::mix(kCell, std::clamp(away * 0.03f, 4.0f, 220.0f), glm::smoothstep(WaterFineReach() * 0.5f, WaterFineReach(), away));
}

MeshData SiteTerrain::WaterMesh() const
{
    MeshData mesh;
    if (m_heights.empty())
    {
        return mesh;
    }
    // Each stream a ribbon down its line, wider than its banks
    const auto ribbons = [&]()
    {
        // One ribbon
        struct Ring
        {
            glm::vec2 at;
            glm::vec2 way;
            float half;
            float surface;
            float white; // how much of it is white water
            bool far;
        };
        constexpr float kAcross[] = {-3.0f, -2.2f, -1.5f, -0.75f, 0.0f, 0.75f, 1.5f, 2.2f, 3.0f};
        const auto draw = [&](const std::vector<Ring>& rings, float deepest)
        {
            if (rings.size() < 2)
            {
                return;
            }
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            float previous = 0.0f;
            // How far down it each ring is, metres, the way it runs and falls
            float down = 0.0f;
            for (size_t k = 0; k < rings.size(); ++k)
            {
                const Ring& ring = rings[k];
                float angle = std::atan2(ring.way.y, ring.way.x);
                if (k > 0)
                {
                    angle = previous + std::remainder(angle - previous, 6.2831853f);
                }
                previous = angle;
                if (k > 0)
                {
                    down += glm::distance(glm::vec3(ring.at.x, ring.surface, ring.at.y), glm::vec3(rings[k - 1].at.x, rings[k - 1].surface, rings[k - 1].at.y));
                }
                const glm::vec2 across{-ring.way.y, ring.way.x};
                for (const float o : kAcross)
                {
                    const float out = ring.far ? std::clamp(o, -1.0f, 1.0f) * ring.half * 0.65f : std::min(std::abs(o) * ring.half, ring.half + 2.5f) * (o < 0.0f ? -1.0f : 1.0f);
                    glm::vec2 at = ring.at + across * out;
                    float y = ring.surface;
                    float depth = 0.0f;
                    if (ring.far)
                    {
                        // Far off, lying on the land as it is drawn there, there all across
                        y = GroundHeight(at.x, at.y) + 0.8f;
                        depth = 0.8f;
                    }
                    else
                    {
                        const glm::vec2 local = glm::abs(at - (m_origin + glm::vec2(m_size * 0.5f)));
                        const float eased = 1.0f - Smooth(0.0f, kEdgeEase, Extent() * 0.5f - std::max(local.x, local.y));
                        if (eased > 0.0f)
                        {
                            y = glm::mix(y, DrawnFar(at.x, at.y) + 0.8f, eased);
                        }
                        if (ring.white > 0.99f)
                        {
                            // White water down a steep bed, as wide as the stream
                            depth = std::abs(o) < 1.0f ? std::max(y - Height(at.x, at.y), 0.4f) : -0.6f;
                        }
                        else
                        {
                            depth = y - Height(at.x, at.y);
                            depth = depth > deepest ? -0.5f : depth;
                        }
                        if (m_water != Water::None && Height(at.x, at.y) < m_waterLevel && y <= m_waterLevel + 0.3f)
                        {
                            depth = -0.4f;
                        }
                    }
                    MeshVertex vertex;
                    vertex.position = {at.x, y, at.y};
                    vertex.normal = {ring.white, out, down};
                    vertex.uv = {std::clamp(depth, -8.0f, 80.0f), angle + 100.0f};
                    mesh.vertices.push_back(vertex);
                }
            }
            constexpr auto kSides = static_cast<uint32_t>(std::size(kAcross));
            for (uint32_t k = 0; k + 1 < static_cast<uint32_t>(rings.size()); ++k)
            {
                for (uint32_t s = 0; s + 1 < kSides; ++s)
                {
                    const uint32_t a = first + k * kSides + s;
                    const uint32_t b = a + 1;
                    const uint32_t c = a + kSides;
                    const uint32_t d = c + 1;
                    mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
                }
            }
        };
        const auto wayAt = [](const std::vector<glm::vec2>& line, size_t k)
        {
            const glm::vec2 d = line[std::min(k + 1, line.size() - 1)] - line[k > 0 ? k - 1 : 0];
            return glm::length(d) > 1.0e-4f ? glm::normalize(d) : glm::vec2(1.0f, 0.0f);
        };
        for (const Stream& stream : m_streams)
        {
            const float half = stream.half.empty() ? 3.0f : stream.half.front();
            // Far off, coming in, and going on out
            for (const std::vector<glm::vec2>* far : {&stream.upstream, &stream.downstream})
            {
                std::vector<Ring> rings;
                for (size_t k = 0; k < far->size(); ++k)
                {
                    rings.push_back({(*far)[k], wayAt(*far, k), half, 0.0f, 0.0f, true});
                }
                draw(rings, 1.0e9f);
            }
            std::vector<Ring> rings;
            const auto& line = stream.line;
            const size_t count = line.size();
            const auto drop = [&](size_t k) { return stream.surface[k] - stream.surface[k + 1]; };
            const auto index = static_cast<size_t>(&stream - m_streams.data());
            // White above a fall and below it, less and less further off
            const auto churned = [&](size_t k)
            {
                float white = 0.0f;
                if (m_frozenFalls)
                {
                    return white;
                }
                for (const Fall& fall : m_falls)
                {
                    if (fall.stream == index && (k <= fall.from || k >= fall.to))
                    {
                        const glm::vec3& end = k <= fall.from ? fall.lip : fall.foot;
                        const float reach = k <= fall.from ? 2.0f : 4.0f + 9.0f * fall.Power();
                        white = std::max(white, 0.85f * std::exp(-glm::distance(line[k], glm::vec2(end.x, end.z)) / reach));
                    }
                }
                return white > 0.03f ? white : 0.0f;
            };
            for (size_t k = 0; k < count; ++k)
            {
                const auto fall = std::find_if(m_falls.begin(), m_falls.end(), [&](const Fall& one) { return one.stream == index && one.from == k; });
                const bool steep = (k + 1 < count && drop(k) > kFalls) || (k > 0 && drop(k - 1) > kFalls);
                rings.push_back({line[k], wayAt(line, k), stream.half[k], stream.surface[k], fall != m_falls.end() ? (m_frozenFalls ? 0.0f : 0.85f) : steep && churned(k) <= 0.0f ? 1.0f : churned(k), false});
                if (fall == m_falls.end())
                {
                    continue;
                }
                draw(rings, stream.water + 1.2f);
                rings.clear();
                if (m_frozenFalls)
                {
                    k = fall->to - 1;
                    continue;
                }
                // The sheet of it, and the pool it lands in out to where the stream goes on
                const auto sheet = static_cast<uint32_t>(mesh.vertices.size());
                const float total = glm::distance(line[fall->from], line[fall->to]);
                const float turn = std::atan2(fall->way.y, fall->way.x) + 100.0f;
                const float started = 0.0f;
                for (int row = 0; row <= fall->steps + 1; ++row)
                {
                    const int level = std::min(row, fall->steps);
                    const float fallen = static_cast<float>(level) / static_cast<float>(fall->steps);
                    for (int lane = 0; lane < Fall::kLanes; ++lane)
                    {
                        const float o = static_cast<float>(lane) / static_cast<float>(Fall::kLanes - 1) * 2.0f - 1.0f;
                        const float wide = glm::mix(fall->half, fall->halfFoot, fallen);
                        glm::vec3 at = fall->At(level, lane);
                        float down = started + fall->Drop() * fallen;
                        if (row > fall->steps)
                        {
                            const float more = std::max(total - fall->out[static_cast<size_t>(level * Fall::kLanes + lane)], 0.0f) + 0.5f;
                            at += glm::vec3(fall->way.x, 0.0f, fall->way.y) * more;
                            down += more;
                        }
                        MeshVertex vertex;
                        vertex.position = at;
                        vertex.normal = {row > fall->steps ? 0.85f : 1.0f, o * wide, down};
                        // How far in from its edge
                        vertex.uv = {std::max((1.0f - std::abs(o)) * wide, 0.02f), turn};
                        mesh.vertices.push_back(vertex);
                    }
                }
                constexpr auto kSides = static_cast<uint32_t>(Fall::kLanes);
                for (uint32_t row = 0; row <= static_cast<uint32_t>(fall->steps); ++row)
                {
                    for (uint32_t lane = 0; lane + 1 < kSides; ++lane)
                    {
                        const uint32_t c = sheet + row * kSides + lane;
                        mesh.indices.insert(mesh.indices.end(), {c, c + 1, c + kSides, c + 1, c + kSides + 1, c + kSides});
                    }
                }
                k = fall->to - 1;
            }
            draw(rings, stream.water + 1.2f);
        }
    };
    if (m_water == Water::None)
    {
        ribbons();
        return mesh;
    }
    // Over the height field, on its own lines
    const glm::vec2 middle = m_origin + glm::vec2(m_size * 0.5f);
    // The field's corner from the middle, the same along x and z
    const float fieldFrom = m_min.x - middle.x;
    const float fieldTo = fieldFrom + Extent();
    std::vector<float> lines;
    for (int k = 0; k <= m_cells; ++k)
    {
        lines.push_back(fieldFrom + static_cast<float>(k) * kCell);
    }
    std::vector<float> before;
    for (float o = fieldFrom; o > -kFar;)
    {
        o -= std::clamp(-o * 0.03f, 4.0f, 220.0f);
        before.push_back(std::max(o, -kFar));
    }
    lines.insert(lines.begin(), before.rbegin(), before.rend());
    for (float o = fieldTo; o < kFar;)
    {
        o += std::clamp(o * 0.03f, 4.0f, 220.0f);
        lines.push_back(std::min(o, kFar));
    }
    const auto n = static_cast<int>(lines.size());
    std::vector<float> depths(static_cast<size_t>(n) * static_cast<size_t>(n));
    for (int j = 0; j < n; ++j)
    {
        for (int i = 0; i < n; ++i)
        {
            const float x = middle.x + lines[static_cast<size_t>(i)];
            const float z = middle.y + lines[static_cast<size_t>(j)];
            // The sea's or the lake's only
            depths[static_cast<size_t>(j * n + i)] = m_waterLevel - (OnField(x, z) ? Height(x, z) : m_base + Natural(x, z));
        }
    }
    // Only the squares with water under some of them, each corner made once
    std::vector<uint32_t> made(depths.size(), UINT32_MAX);
    const auto corner = [&](int i, int j)
    {
        const size_t at = static_cast<size_t>(j * n + i);
        if (made[at] == UINT32_MAX)
        {
            made[at] = static_cast<uint32_t>(mesh.vertices.size());
            MeshVertex vertex;
            vertex.position = {middle.x + lines[static_cast<size_t>(i)], m_waterLevel, middle.y + lines[static_cast<size_t>(j)]};
            vertex.normal = {0.0f, 1.0f, 0.0f};
            vertex.uv = {std::clamp(depths[at], -8.0f, 80.0f), 0.0f};
            mesh.vertices.push_back(vertex);
        }
        return made[at];
    };
    for (int j = 0; j + 1 < n; ++j)
    {
        for (int i = 0; i + 1 < n; ++i)
        {
            const float deepest = std::max(std::max(depths[static_cast<size_t>(j * n + i)], depths[static_cast<size_t>(j * n + i + 1)]),
                                           std::max(depths[static_cast<size_t>((j + 1) * n + i)], depths[static_cast<size_t>((j + 1) * n + i + 1)]));
            if (deepest <= 0.0f)
            {
                continue;
            }
            const uint32_t a = corner(i, j);
            const uint32_t b = corner(i + 1, j);
            const uint32_t c = corner(i, j + 1);
            const uint32_t d = corner(i + 1, j + 1);
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
    ribbons();
    return mesh;
}

float SiteTerrain::FromRoad(float x, float z, float* made) const
{
    const glm::vec2 at{x, z};
    float nearest = 1.0e9f;
    for (const SitePlan::Road& road : m_roads)
    {
        for (size_t k = 0; k + 1 < road.line.size(); ++k)
        {
            const glm::vec2 a = road.line[k];
            const glm::vec2 ab = road.line[k + 1] - a;
            const float t = std::clamp(glm::dot(at - a, ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
            if (const float away = glm::distance(at, a + ab * t) - road.width * 0.5f; away < nearest)
            {
                nearest = away;
                if (made != nullptr)
                {
                    *made = road.made;
                }
            }
        }
    }
    return std::max(nearest, 0.0f);
}

float SiteTerrain::Road(float x, float z) const
{
    if (m_roads.empty())
    {
        return 0.0f;
    }
    // Gravel to its edges, ragged there, the verge a little worn
    float made = 0.0f;
    const float from = FromRoad(x, z, &made);
    return (1.0f - Smooth(0.0f, 1.2f, from + 0.6f * (Noise(x / 2.5f, z / 2.5f, m_seed + 93u) - 0.5f))) * made;
}

float SiteTerrain::Worn(float x, float z) const
{
    // A metre and a half or so across, its edges ragged
    const glm::vec2 at{x, z};
    float nearest = 1.0e9f;
    for (const auto& [a, b] : m_trails)
    {
        const glm::vec2 ab = b - a;
        const float t = std::clamp(glm::dot(at - a, ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
        nearest = std::min(nearest, glm::distance(at, a + ab * t));
    }
    // Wandering a little either side of the straight line between
    const float wander = 0.9f * Fbm(x, z, 18.0f, 2, m_seed + 91u);
    return 1.0f - Smooth(0.5f, 1.6f + 0.5f * Noise(x / 3.0f, z / 3.0f, m_seed + 92u), std::abs(nearest + wander));
}

glm::vec3 SiteTerrain::Colour(float x, float z, const glm::vec3& normal, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const
{
    // Grown over where it is the world's own ground
    glm::vec3 soil = ground;
    if (grown != nullptr)
    {
        const float patchy = 0.55f + 0.45f * std::sin(x * 0.13f + std::sin(z * 0.09f) * 2.0f) * std::sin(z * 0.11f + 1.7f);
        const float wild = std::clamp(Wildness(x, z) * 1.6f - 0.3f, 0.0f, 1.0f);
        soil = glm::mix(ground, *grown, glm::mix(0.82f, 1.0f, wild) * (0.6f + 0.35f * patchy));
    }
    if (OnField(x, z))
    {
        // By how the land lies
        float round = 0.0f;
        for (const glm::vec2 way : {glm::vec2(5.0f, 0.0f), glm::vec2(-5.0f, 0.0f), glm::vec2(0.0f, 5.0f), glm::vec2(0.0f, -5.0f)})
        {
            round += Height(x + way.x, z + way.y) * 0.25f;
        }
        const float hollow = round - Height(x, z);
        const float white = Smooth(0.55f, 0.8f, std::min({ground.r, ground.g, ground.b}));
        const float damp = Smooth(0.15f, 1.0f, hollow) * (1.0f - white);
        const float dry = Smooth(0.2f, 1.2f, -hollow) * (1.0f - white);
        soil *= glm::mix(1.0f, 0.78f, damp);
        if (grown != nullptr)
        {
            soil = glm::mix(soil, *grown * 0.9f, damp * 0.3f);
        }
        soil = glm::mix(soil, soil * 1.12f + glm::vec3(0.02f, 0.015f, 0.0f), dry * 0.6f);
        // The trails worn bare by people going to and fro
        soil = glm::mix(soil, glm::mix(ground * 0.72f, rock * 0.85f, 0.3f) * glm::vec3(1.04f, 0.97f, 0.88f), Worn(x, z) * 0.95f);
        soil = glm::mix(soil, glm::mix(ground * 0.8f, rock * 0.9f, 0.45f) + glm::vec3(0.03f), Road(x, z));
        if (!m_burns.empty())
        {
            // The earth under it turned over, and what burnt
            soil = glm::mix(soil, glm::mix(ground, rock, 0.35f) * glm::vec3(0.5f, 0.45f, 0.4f), Ploughed(x, z) * 0.9f);
            soil = glm::mix(soil, glm::vec3(0.018f, 0.017f, 0.016f), Burnt(x, z));
        }
    }
    if (m_crusted && HasWater())
    {
        const float up = Height(x, z) - m_waterLevel + 0.35f * Fbm(x, z, 7.0f, 2, m_seed + 131u);
        const float band = Smooth(-0.6f, -0.1f, up) * (1.0f - Smooth(0.35f, 0.8f, up));
        const float stained = Smooth(0.2f, 0.7f, up) * (1.0f - Smooth(0.7f, 1.3f, up));
        const float tone = 0.5f + 0.5f * Fbm(x, z, 5.0f, 2, m_seed + 132u);
        soil = glm::mix(soil, glm::vec3(0.5f, 0.27f, 0.09f), stained * 0.55f);
        soil = glm::mix(soil, glm::mix(glm::vec3(0.78f, 0.6f, 0.12f), glm::vec3(0.82f, 0.78f, 0.55f), tone), band * 0.85f);
    }
    return glm::min(glm::mix(soil, rock, Rockiness(normal)) / Paint(ground, rock), glm::vec3(1.0f));
}

} // namespace pred
