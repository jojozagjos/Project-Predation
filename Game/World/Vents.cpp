#include "Game/World/Vents.h"

#include "Engine/Scene/Scene.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace Vents
{
namespace
{
constexpr float kTau = 6.28318530718f;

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

float Hash(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x8DA6B343u ^ b * 0xD8163841u;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

uint32_t Paint(const glm::vec3& c)
{
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(c.r) | (byte(c.g) << 8) | (byte(c.b) << 16) | (255u << 24);
}

} // namespace

bool Has(const std::string& biome)
{
    return biome == "volcanic" || biome == "toxic" || biome == "frozen";
}

Blow Blowing(const Vent& vent, double clock)
{
    Blow blow;
    if (vent.every <= 0.0f)
    {
        return blow;
    }
    const double cycle = (clock - vent.first) / vent.every;
    const double round = std::floor(cycle);
    blow.round = static_cast<int>(round);
    blow.age = static_cast<float>((cycle - round) * vent.every);
    const float t = blow.age - kBoil;
    blow.boil = t < 0.0f ? blow.age / kBoil : 0.0f;
    if (t >= 0.0f && t < kBlow)
    {
        // Up in a rush, surging, then failing
        const float surge = 0.86f + 0.14f * std::sin(t * 5.1f + 2.0f * std::sin(t * 1.7f));
        blow.jet = glm::smoothstep(0.0f, 0.7f, t) * (1.0f - glm::smoothstep(kBlow - 4.0f, kBlow, t)) * surge;
    }
    return blow;
}

float JetHeight(const Vent& vent)
{
    return 13.0f * vent.strength;
}

float JetReach(const Vent& vent)
{
    return 0.7f + 0.5f * vent.strength;
}

std::vector<Vent> Plan(uint32_t seed, const std::string& biome, const SitePlan& plan, const SiteTerrain& terrain)
{
    std::vector<Vent> vents;
    if (!Has(biome))
    {
        return vents;
    }
    Random random((static_cast<uint64_t>(seed) << 27) ^ 0x7E47ull);
    // Over the site's ground and as far round it as anybody may go
    const float reach = SiteTerrain::kRoam + 30.0f;
    const bool frozen = biome == "frozen";
    const int wanted = (frozen ? 5 : 8) + static_cast<int>(random.Unit() * (frozen ? 5.0f : 7.0f));
    // Water under the ground blows; gas only seeps
    const float blows = frozen ? 0.7f : biome == "volcanic" ? 0.35f : 0.0f;
    for (int tries = 0; tries < wanted * 12 && static_cast<int>(vents.size()) < wanted; ++tries)
    {
        const glm::vec2 at{plan.origin.x - reach + random.Range(0.0f, plan.size + reach * 2.0f),
                           plan.origin.z - reach + random.Range(0.0f, plan.size + reach * 2.0f)};
        const float strength = random.Range(0.6f, 1.3f);
        if (terrain.Wildness(at.x, at.y) < 0.85f || terrain.GroundNormal(at.x, at.y).y < 0.85f || terrain.WaterDepth(at.x, at.y) > -0.4f || terrain.NearOpening(at.x, at.y, 4.0f) ||
            terrain.PastRoam(at.x, at.y) > 15.0f)
        {
            continue;
        }
        bool clear = true;
        for (const Vent& other : vents)
        {
            clear = clear && glm::distance(glm::vec2(other.at.x, other.at.z), at) > 14.0f;
        }
        if (!clear)
        {
            continue;
        }
        Vent vent{{at.x, terrain.GroundHeight(at.x, at.y), at.y}, strength};
        if (random.Unit() < blows)
        {
            vent.every = random.Range(55.0f, 170.0f);
            vent.first = random.Range(0.0f, vent.every);
        }
        vents.push_back(vent);
    }
    return vents;
}

MeshData Mound(const Vent& vent, const std::string& biome, uint32_t seed, const SiteTerrain& terrain)
{
    // A low cone of rock round a mouth, its rim broken
    MeshData mesh;
    const bool toxic = biome == "toxic";
    const bool frozen = biome == "frozen";
    // A geyser's: what its water leaves behind, spread low and wide, stained at the mouth
    const bool geyser = vent.every > 0.0f;
    const glm::vec3 crust = toxic ? glm::vec3(0.95f, 0.8f, 0.18f) : frozen ? glm::vec3(0.62f, 0.76f, 0.82f) : geyser ? glm::vec3(0.9f, 0.68f, 0.42f) : glm::vec3(0.85f, 0.83f, 0.78f);
    const glm::vec3 rock = frozen ? glm::vec3(1.0f) : geyser ? glm::vec3(0.8f, 0.77f, 0.71f) : glm::vec3(0.55f, 0.53f, 0.5f);
    const float wide = (geyser ? 2.6f : 1.6f) + 1.2f * vent.strength;
    const float high = (geyser ? 0.3f : 0.5f) + (geyser ? 0.35f : 0.6f) * vent.strength;
    constexpr int kSides = 30;
    constexpr int kRings = 11;
    const uint32_t key = seed ^ static_cast<uint32_t>(vent.at.x * 13.0f) ^ (static_cast<uint32_t>(vent.at.z * 7.0f) << 8);
    const float turnA = Hash(key, 1u) * kTau;
    const float turnB = Hash(key, 2u) * kTau;
    const auto at = [&](int r, int s)
    {
        const float t = static_cast<float>(r) / kRings; // 0 at the foot, 1 at the mouth
        const float a = kTau * static_cast<float>(s) / kSides;
        // Lobes where it has run down, terraced as it built up
        const float lobes = 1.0f + (0.16f * std::sin(a * 3.0f + turnA) + 0.1f * std::sin(a * 7.0f + turnB)) * (1.0f - t);
        const float radius = wide * (1.0f - 0.82f * t) * lobes;
        const float up = r == kRings ? 0.55f : std::pow(std::sin(t * 1.5708f), 1.5f) + 0.05f * std::sin(t * 22.0f + a * 2.0f + turnB) * t;
        const float rough = 0.05f * (Hash(key + static_cast<uint32_t>(r), static_cast<uint32_t>(s % kSides)) - 0.5f) * glm::smoothstep(0.1f, 0.5f, t);
        const glm::vec2 p = glm::vec2(vent.at.x, vent.at.z) + glm::vec2(std::cos(a), std::sin(a)) * radius;
        // Its foot under the ground it lies on, all the way round
        const float ground = glm::mix(terrain.GroundHeight(p.x, p.y), vent.at.y, t);
        return glm::vec3(p.x, ground - 0.14f * (1.0f - glm::smoothstep(0.0f, 0.25f, t)) + high * (up + rough), p.y);
    };
    for (int r = 0; r <= kRings; ++r)
    {
        const float t = static_cast<float>(r) / kRings;
        for (int s = 0; s < kSides; ++s)
        {
            MeshVertex vertex;
            vertex.position = at(r, s);
            const float streak = 0.5f + 0.5f * std::sin(kTau * static_cast<float>(s) / kSides * 9.0f + turnA + t * 3.0f);
            const float crusted = glm::smoothstep(0.35f, 0.95f, t + 0.25f * streak * t);
            vertex.color = Paint(glm::mix(rock, crust, std::min(crusted, 1.0f)));
            const glm::vec3 round = at(r, s + 1) - at(r, s == 0 ? kSides - 1 : s - 1);
            const glm::vec3 in = at(std::min(r + 1, kRings), s) - at(std::max(r - 1, 0), s);
            const glm::vec3 normal = glm::cross(in, round);
            vertex.normal = glm::normalize(normal.y < 0.0f ? -normal : normal);
            mesh.vertices.push_back(vertex);
        }
    }
    for (uint32_t r = 0; r < kRings; ++r)
    {
        for (uint32_t s = 0; s < kSides; ++s)
        {
            const uint32_t n = (s + 1) % kSides;
            const uint32_t a = r * kSides;
            const uint32_t b = a + kSides;
            mesh.indices.insert(mesh.indices.end(), {a + s, b + s, a + n, a + n, b + s, b + n});
        }
    }
    // Its throat
    {
        const auto mouth = static_cast<uint32_t>(kRings * kSides);
        const auto throat = static_cast<uint32_t>(mesh.vertices.size());
        const glm::vec3 dark = toxic ? glm::vec3(0.06f, 0.05f, 0.01f) : glm::vec3(0.04f, 0.035f, 0.03f);
        for (int s = 0; s < kSides; ++s)
        {
            const float a = kTau * static_cast<float>(s) / kSides;
            MeshVertex vertex;
            vertex.position = vent.at + glm::vec3(std::cos(a) * wide * 0.1f, 0.06f, std::sin(a) * wide * 0.1f);
            vertex.color = Paint(dark);
            vertex.normal = glm::normalize(glm::vec3(-std::cos(a), 0.3f, -std::sin(a)));
            mesh.vertices.push_back(vertex);
        }
        MeshVertex bottom;
        bottom.position = vent.at + glm::vec3(0.0f, 0.03f, 0.0f);
        bottom.color = Paint(dark);
        bottom.normal = {0.0f, 1.0f, 0.0f};
        mesh.vertices.push_back(bottom);
        const auto end = static_cast<uint32_t>(mesh.vertices.size() - 1);
        for (uint32_t s = 0; s < kSides; ++s)
        {
            const uint32_t n = (s + 1) % kSides;
            // Facing in and up, to an eye looking down into it
            mesh.indices.insert(mesh.indices.end(), {mouth + s, throat + s, mouth + n, mouth + n, throat + s, throat + n});
            mesh.indices.insert(mesh.indices.end(), {throat + s, end, throat + n});
        }
    }
    return mesh;
}

void Plumes(const std::vector<Vent>& vents, const glm::vec3& own, float thick, double seconds, const glm::vec3& wind, const Environment& light,
            const glm::vec3& eye, std::vector<Sprite>& out)
{
    if (vents.empty())
    {
        return;
    }
    // Lit by the sky and a little by the sun, which it scatters
    const glm::vec3 lit = light.ambientSky * 0.9f + light.ambientGround * 0.3f + light.sunColor * std::max(light.sunIntensity, 0.0f) * 0.35f;
    constexpr int kPuffs = 44;
    constexpr float kLife = 12.0f; // seconds from the mouth to gone
    for (size_t v = 0; v < vents.size(); ++v)
    {
        const Vent& vent = vents[v];
        const float distance = glm::distance(eye, vent.at);
        if (distance > 450.0f)
        {
            continue;
        }
        const float fog = std::clamp((distance - light.fogStart) / std::max(light.fogEnd - light.fogStart, 1.0f), 0.0f, 1.0f);
        for (int p = 0; p < kPuffs; ++p)
        {
            const float offset = Hash(static_cast<uint32_t>(v) * 977u, static_cast<uint32_t>(p));
            const double cycle = seconds / kLife + offset;
            const float age = static_cast<float>(cycle - std::floor(cycle));
            const auto round = static_cast<uint32_t>(std::floor(cycle));
            const float side = Hash(static_cast<uint32_t>(p) * 31u + round, static_cast<uint32_t>(v)) * kTau;
            const float breath = 0.7f + 0.3f * std::sin(static_cast<float>(seconds) * 0.6f + static_cast<float>(v));
            const float rise = (1.0f - std::exp(-age * 2.2f)) * 20.0f * vent.strength;
            Sprite sprite;
            sprite.at = vent.at + glm::vec3(0.0f, 0.6f + rise, 0.0f) + wind * (age * kLife * 0.12f) +
                        glm::vec3(std::cos(side), 0.0f, std::sin(side)) * (0.3f + age * 3.5f);
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.08f + 0.9f * age;
            sprite.turn = side + age * (offset - 0.5f) * 2.0f;
            sprite.size = (1.6f + age * 13.0f) * vent.strength;
            sprite.alpha = 1.5f * thick * breath * glm::smoothstep(0.0f, 0.08f, age) * (1.0f - glm::smoothstep(0.45f, 1.0f, age));
            sprite.colour = glm::mix(own * lit * 0.75f, light.fogColor, fog);
            out.push_back(sprite);
        }
    }
}

void Jets(const std::vector<Vent>& vents, double clock, const glm::vec3& wind, const Environment& light, const glm::vec3& eye, std::vector<Sprite>& out)
{
    const glm::vec3 lit = light.ambientSky * 1.1f + light.ambientGround * 0.3f + light.sunColor * std::max(light.sunIntensity, 0.0f) * 0.45f;
    constexpr float kGravity = 9.81f;
    for (size_t v = 0; v < vents.size(); ++v)
    {
        const Vent& vent = vents[v];
        const Blow blow = Blowing(vent, clock);
        const float distance = glm::distance(eye, vent.at);
        if (vent.every <= 0.0f || blow.age > kBoil + kBlow + 9.0f || distance > 500.0f)
        {
            continue;
        }
        const float fog = std::clamp((distance - light.fogStart) / std::max(light.fogEnd - light.fogStart, 1.0f), 0.0f, 1.0f);
        const auto emit = [&](Sprite& sprite, const glm::vec3& own)
        {
            sprite.colour = glm::mix(own * lit, light.fogColor, fog);
            out.push_back(sprite);
        };
        const auto key = static_cast<uint32_t>(v) * 7919u + static_cast<uint32_t>(blow.round) * 104729u;
        const float t = blow.age - kBoil;
        const glm::vec3 mouth = vent.at + glm::vec3(0.0f, 0.3f, 0.0f);
        // Water knocked out of the mouth before it goes
        constexpr int kSpits = 40;
        for (int p = 0; p < kSpits; ++p)
        {
            const float born = kBoil * std::sqrt((static_cast<float>(p) + 0.5f) / kSpits);
            const float age = blow.age - born;
            const float quick = 1.5f + 3.0f * born / kBoil * Hash(key + 1u, static_cast<uint32_t>(p));
            if (age < 0.0f || age > 2.0f * quick / kGravity)
            {
                continue;
            }
            const float side = Hash(key + 2u, static_cast<uint32_t>(p)) * kTau;
            const glm::vec3 velocity = glm::vec3(std::cos(side) * 0.8f, quick, std::sin(side) * 0.8f);
            Sprite sprite;
            sprite.at = mouth + velocity * age - glm::vec3(0.0f, 0.5f * kGravity * age * age, 0.0f);
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.15f + 0.4f * age;
            sprite.turn = side;
            sprite.size = 0.35f + 0.7f * age;
            sprite.alpha = 0.6f;
            emit(sprite, glm::vec3(0.8f));
        }
        if (t < 0.0f)
        {
            continue;
        }
        const float up = std::sqrt(2.0f * kGravity * JetHeight(vent));
        // Solid at the foot, where there is most of it
        for (int k = 0; k < 3 && blow.jet > 0.03f; ++k)
        {
            const float shake = std::sin(t * (17.0f + 6.0f * static_cast<float>(k)) + static_cast<float>(k) * 2.0f);
            Sprite sprite;
            sprite.look = Sprite::Look::Soft;
            sprite.length = JetHeight(vent) * blow.jet * (0.45f + 0.22f * static_cast<float>(k)) * (1.0f + 0.08f * shake);
            sprite.along = glm::normalize(glm::vec3(0.02f * shake, 1.0f, 0.015f * shake));
            sprite.at = mouth + sprite.along * (sprite.length * 0.36f);
            sprite.size = (0.75f + 0.35f * static_cast<float>(k)) * vent.strength * (0.5f + 0.5f * blow.jet);
            sprite.alpha = 0.75f - 0.2f * static_cast<float>(k);
            emit(sprite, glm::vec3(0.88f, 0.92f, 0.95f));
        }
        // The column: white water, wide and thin by the top, and falling back round itself
        constexpr int kGouts = 210;
        for (int p = 0; p < kGouts; ++p)
        {
            const float born = kBlow * (static_cast<float>(p) + Hash(key + 3u, static_cast<uint32_t>(p))) / kGouts;
            const float age = t - born;
            Vent then = vent;
            const float jet = Blowing(then, clock - age).jet;
            const float quick = up * std::sqrt(std::max(jet, 0.0f)) * (0.72f + 0.28f * Hash(key + 4u, static_cast<uint32_t>(p)));
            const float life = 1.75f * quick / kGravity;
            if (age < 0.0f || age > life || quick < 1.0f)
            {
                continue;
            }
            const float part = age / life;
            const float side = Hash(key + 5u, static_cast<uint32_t>(p)) * kTau;
            const float lean = Hash(key + 6u, static_cast<uint32_t>(p));
            glm::vec3 velocity = glm::vec3(std::cos(side), 0.0f, std::sin(side)) * (0.25f + 1.1f * lean * lean) + glm::vec3(0.0f, quick, 0.0f);
            Sprite sprite;
            sprite.at = mouth + velocity * age - glm::vec3(0.0f, 0.5f * kGravity * age * age, 0.0f) + wind * (0.06f * age * age);
            velocity.y -= kGravity * age;
            if (p % 3 == 0)
            {
                // Strings of drops off it
                sprite.look = Sprite::Look::Drop;
                sprite.clear = 1.0f;
                sprite.size = 0.05f + 0.05f * lean;
                sprite.length = std::clamp(glm::length(velocity) * 0.05f, 0.1f, 0.7f);
                sprite.along = glm::normalize(velocity);
                sprite.alpha = 0.9f * (1.0f - part * part);
                emit(sprite, glm::vec3(0.85f, 0.9f, 0.95f));
                continue;
            }
            // Drawn out along its flight while it is quick
            const float drawn = glm::length(velocity) * 0.17f;
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.24f + 0.62f * part;
            sprite.turn = side + part * (lean - 0.5f) * 3.0f;
            sprite.size = (0.95f + 2.9f * part) * vent.strength;
            if (drawn > sprite.size * 1.15f)
            {
                sprite.length = drawn + sprite.size * 0.5f;
                sprite.along = glm::normalize(velocity);
            }
            sprite.alpha = 0.75f * glm::smoothstep(0.0f, 0.04f, part) * (1.0f - glm::smoothstep(0.55f, 1.0f, part));
            emit(sprite, glm::vec3(0.9f, 0.93f, 0.96f));
        }
        // Steam off all of it, blown away after
        constexpr int kClouds = 46;
        constexpr float kLast = 9.0f;
        for (int p = 0; p < kClouds; ++p)
        {
            const float born = kBlow * (static_cast<float>(p) + 0.5f) / kClouds;
            const float age = t - born;
            if (age < 0.0f || age > kLast)
            {
                continue;
            }
            const float part = age / kLast;
            const float jet = Blowing(vent, clock - age).jet;
            const float side = Hash(key + 7u, static_cast<uint32_t>(p)) * kTau;
            const float from = (0.25f + 0.65f * Hash(key + 8u, static_cast<uint32_t>(p))) * JetHeight(vent) * jet;
            Sprite sprite;
            sprite.at = mouth + glm::vec3(std::cos(side) * (0.4f + 2.5f * part), from + 5.0f * part, std::sin(side) * (0.4f + 2.5f * part)) + wind * (age * 0.35f);
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.12f + 0.86f * part;
            sprite.turn = side + part;
            sprite.size = (2.2f + 11.0f * part) * vent.strength;
            sprite.alpha = 0.42f * jet * glm::smoothstep(0.0f, 0.1f, part) * (1.0f - glm::smoothstep(0.3f, 1.0f, part));
            emit(sprite, glm::vec3(0.82f));
        }
    }
}

void Plumes(const std::vector<Vent>& vents, const std::string& biome, double seconds, const glm::vec3& wind, const Environment& light,
            const glm::vec3& eye, std::vector<Sprite>& out)
{
    // Steam white, gas a sickly yellow-green, and thicker
    const bool toxic = biome == "toxic";
    Plumes(vents, toxic ? glm::vec3(0.62f, 0.68f, 0.18f) : glm::vec3(0.86f, 0.86f, 0.86f), toxic ? 0.3f : 0.16f, seconds, wind, light, eye, out);
}

} // namespace Vents

} // namespace pred
