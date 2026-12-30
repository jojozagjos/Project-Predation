#include "Game/World/Flames.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr size_t kMostGouts = 700;
constexpr float kStreamSpeed = 24.0f;
constexpr float kStreamDrag = 2.4f;
constexpr int kPerPuff = 7;
constexpr int kTongues = 7;
constexpr int kSmokes = 5;
constexpr float kFlameLoop = 1.9f; // seconds round the flame's sheet
// How much of its sheet's width a flame fills, and how far up it its foot is
constexpr float kFlameFoot = 0.1f;
constexpr float kGroupReach = 1.7f;
// Past this many the one nearest out dies down early
constexpr size_t kManyPatches = 80;
constexpr float kDiesDown = 1.5f; // seconds

} // namespace

float Flames::Random()
{
    m_seed = m_seed * 1664525u + 1013904223u;
    return static_cast<float>(m_seed >> 8) / static_cast<float>(1u << 24);
}

void Flames::Puff(const glm::vec3& from, const glm::vec3& to, bool lands, const glm::vec3& normal)
{
    const glm::vec3 way = to - from;
    const float reach = glm::length(way);
    if (reach < 0.05f)
    {
        return;
    }
    const glm::vec3 along = way / reach;
    for (int i = 0; i < kPerPuff && m_gouts.size() < kMostGouts; ++i)
    {
        const glm::vec3 stray{Random() - 0.5f, Random() - 0.5f, Random() - 0.5f};
        Gout gout;
        gout.at = from + along * 0.02f;
        gout.velocity = glm::normalize(along + stray * 0.09f) * kStreamSpeed * (0.85f + 0.3f * Random());
        gout.normal = normal;
        gout.reach = reach;
        gout.age = -0.1f * (static_cast<float>(i) + Random()) / kPerPuff;
        gout.life = 0.5f + 0.35f * Random();
        gout.size = 0.75f + 0.55f * Random();
        gout.lands = lands;
        gout.stream = true;
        gout.seed = Random() * 40.0f;
        m_gouts.push_back(gout);
    }
}

void Flames::Light(const glm::vec3& at, const glm::vec3& normal, float seconds)
{
    for (Patch& patch : m_patches)
    {
        if (glm::distance(patch.at, at) < kPatchRadius * 0.7f)
        {
            patch.left = std::max(patch.left, seconds);
            return;
        }
    }
    if (m_patches.size() >= kMostPatches)
    {
        m_patches.erase(std::min_element(m_patches.begin(), m_patches.end(), [](const Patch& a, const Patch& b) { return a.left < b.left; }));
    }
    if (m_patches.size() >= kManyPatches)
    {
        Patch* next = nullptr;
        for (Patch& each : m_patches)
        {
            next = each.left > kDiesDown && (next == nullptr || each.left < next->left) ? &each : next;
        }
        if (next != nullptr)
        {
            next->left = kDiesDown;
        }
    }
    Patch patch;
    patch.at = at;
    patch.normal = glm::length(normal) > 0.5f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
    patch.left = seconds;
    patch.seed = static_cast<uint32_t>(Random() * 65535.0f);
    m_patches.push_back(patch);
}

void Flames::Lick(const glm::vec3& at, float size, const glm::vec3& carried, uint32_t burning)
{
    if (m_gouts.size() >= kMostGouts)
    {
        return;
    }
    Gout gout;
    gout.at = at;
    // Held to what burns, and torn off it only at the end
    gout.velocity = glm::vec3((Random() - 0.5f) * 0.4f, 0.35f + 0.5f * Random(), (Random() - 0.5f) * 0.4f);
    gout.carried = carried;
    gout.burning = burning;
    gout.reach = 1000.0f;
    gout.life = 0.28f + 0.22f * Random();
    gout.size = size;
    gout.seed = Random() * 40.0f;
    m_gouts.push_back(gout);
}

void Flames::Carry(uint32_t burning, const glm::vec3& moved)
{
    for (Gout& gout : m_gouts)
    {
        if (gout.burning == burning)
        {
            gout.at += moved * (1.0f - 0.35f * std::clamp(gout.age / gout.life, 0.0f, 1.0f));
        }
    }
}

void Flames::Update(float dt)
{
    m_clock = std::fmod(m_clock + dt, 3600.0f);
    for (Gout& gout : m_gouts)
    {
        gout.age += dt;
        const float moved = std::min(gout.age, dt);
        if (moved <= 0.0f)
        {
            continue;
        }
        if (gout.stream)
        {
            gout.velocity *= std::exp(-kStreamDrag * moved);
            // Falls a little as fuel, then rises as it burns off
            gout.velocity.y += (gout.age < gout.life * 0.5f ? -1.5f : 5.0f) * moved;
            // Never into what it has met: along under a ceiling, up a wall
            if (gout.landed)
            {
                gout.velocity -= gout.normal * std::min(glm::dot(gout.velocity, gout.normal), 0.0f);
            }
        }
        const float step = glm::length(gout.velocity) * moved;
        if (step >= gout.reach)
        {
            gout.at += gout.velocity * (moved * gout.reach / std::max(step, 1.0e-4f));
            gout.reach = 1000.0f;
            if (!gout.lands)
            {
                gout.age = std::max(gout.age, gout.life * 0.8f);
                gout.velocity *= 0.3f;
                continue;
            }
            // Spread along what it met
            glm::vec3 out{Random() - 0.5f, Random() - 0.5f, Random() - 0.5f};
            out -= gout.normal * glm::dot(out, gout.normal);
            gout.at += gout.normal * 0.08f;
            gout.velocity = out * 6.0f + gout.normal * 0.5f;
            gout.age = std::min(gout.age, gout.life * 0.45f);
            gout.landed = true;
            continue;
        }
        gout.reach -= step;
        gout.at += gout.velocity * moved;
    }
    std::erase_if(m_gouts, [](const Gout& gout) { return gout.age >= gout.life; });
    for (Patch& patch : m_patches)
    {
        patch.left -= dt;
        patch.age += dt;
    }
    std::erase_if(m_patches, [](const Patch& patch) { return patch.left <= 0.0f; });
}

void Flames::Sprites(std::vector<Sprite>& out) const
{
    for (const Gout& gout : m_gouts)
    {
        if (gout.age <= 0.0f)
        {
            continue;
        }
        const float t = gout.age / gout.life;
        Sprite sprite;
        sprite.at = gout.at;
        sprite.clear = 1.0f;
        if (gout.stream)
        {
            // Out as a jet of fuel, rolling up into a gout of flame and then its smoke
            sprite.look = Sprite::Look::Fireball;
            sprite.frame = 0.02f + 0.8f * t;
            sprite.size = 0.1f + gout.size * 1.9f * std::pow(t, 0.75f);
            sprite.turn = gout.seed + t * (gout.seed > 20.0f ? 0.8f : -0.8f);
            sprite.colour = glm::vec3(0.45f);
            sprite.alpha = 0.8f * (1.0f - glm::smoothstep(0.75f, 1.0f, t));
            if (const float speed = glm::length(gout.velocity); t < 0.3f && speed > 1.0f)
            {
                sprite.along = gout.velocity / speed;
                sprite.length = sprite.size * glm::mix(3.2f, 1.0f, t / 0.3f);
            }
            if (gout.landed)
            {
                sprite.size *= gout.normal.y < -0.5f ? 0.7f : 1.0f;
                sprite.at += gout.normal * (sprite.size * (gout.normal.y < -0.5f ? 0.46f : 0.3f));
            }
        }
        else
        {
            sprite.look = Sprite::Look::Flame;
            sprite.frame = gout.seed * 0.618f + gout.age / kFlameLoop;
            sprite.along = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) - glm::vec3(gout.carried.x, 0.0f, gout.carried.z) * 0.22f);
            sprite.size = gout.size * 2.6f * (1.0f - 0.55f * t);
            sprite.length = sprite.size * 1.25f;
            sprite.at += sprite.along * (sprite.length * (0.5f - kFlameFoot));
            sprite.colour = glm::vec3(0.5f);
            sprite.alpha = 0.85f * glm::smoothstep(0.0f, 0.2f, t) * (1.0f - glm::smoothstep(0.4f, 1.0f, t));
        }
        out.push_back(sprite);
    }
    // Many of them cover one another
    const float fewer = std::clamp(1.0f - (static_cast<float>(m_patches.size()) - 20.0f) / 60.0f, 0.35f, 1.0f);
    for (const Patch& patch : m_patches)
    {
        const float strength = std::min(patch.left / 1.5f, 1.0f) * std::min(patch.age / 0.3f, 1.0f);
        const Group group = GroupOf(patch);
        if (patch.normal.y < -0.5f)
        {
            UnderCeiling(out, patch, group, strength);
        }
        else
        {
            Standing(out, patch, group, strength, fewer);
        }
    }
}

// The fires burning into one with it
Flames::Group Flames::GroupOf(const Patch& patch) const
{
    Group group;
    glm::vec3 sum{0.0f};
    float weight = 0.0f;
    for (const Patch& other : m_patches)
    {
        const float apart = glm::distance(other.at, patch.at);
        if (apart < kGroupReach && glm::dot(other.normal, patch.normal) > 0.6f)
        {
            const float share = std::min(other.left / 1.5f, 1.0f) * std::min(other.age / 0.6f, 1.0f) * (1.0f - 0.5f * apart / kGroupReach);
            sum += other.at * share;
            weight += share;
        }
    }
    group.middle = weight > 1.0e-3f ? sum / weight : patch.at;
    group.size = std::clamp((weight - 1.0f) / 3.5f, 0.0f, 1.0f);
    group.heart = 1.0f - glm::smoothstep(0.2f, 1.3f, glm::distance(group.middle, patch.at));
    return group;
}

// On a floor or up a wall
void Flames::Standing(std::vector<Sprite>& out, const Patch& patch, const Group& group, float strength, float fewer) const
{
    const glm::vec3 side = std::abs(patch.normal.y) > 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::normalize(glm::cross(patch.normal, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 other = glm::cross(patch.normal, side);
    // Several together are one fire: tall over its middle, low at its edges and drawn in towards it
    const float tall = glm::mix(1.0f, glm::mix(0.72f, 1.75f, group.heart), group.size);
    const glm::vec3 in = (group.middle - patch.at) * (0.35f * group.size);
    const int tongues = std::max(static_cast<int>(std::lround(static_cast<float>(group.size > 0.5f ? kTongues - 2 : kTongues) * fewer)), 3);
    for (int i = 0; i < tongues; ++i)
    {
        const float n = static_cast<float>(i) + static_cast<float>(patch.seed % 97u) * 0.37f;
        const float cycle = 1.5f + 1.1f * std::fmod(n * 0.618f, 1.0f);
        const float turn = m_clock / cycle + std::fmod(n * 0.7548f, 1.0f);
        const float t = turn - std::floor(turn);
        // A new place each time round
        const float again = n + std::floor(turn) * 1.7f;
        const float round = std::fmod(again * 0.618034f, 1.0f) * 6.2831853f;
        // The tallest in its middle
        const float far = kPatchRadius * (0.85f + 0.35f * group.size) * (static_cast<float>(i) + 0.3f) / static_cast<float>(tongues);
        Sprite sprite;
        sprite.look = Sprite::Look::Flame;
        sprite.frame = again * 0.37f + m_clock / kFlameLoop * (0.9f + 0.3f * std::fmod(n * 0.5698f, 1.0f));
        sprite.size = (1.25f - 0.75f * far / kPatchRadius) * (0.45f + 0.55f * strength) * glm::mix(1.0f, tall, 0.7f);
        sprite.length = sprite.size * (1.05f + 0.35f * std::fmod(again * 0.3247f, 1.0f)) * glm::mix(1.0f, tall, 0.3f);
        // Up, whatever it burns on, leaning a little in what air there is
        sprite.along = glm::normalize(glm::vec3(0.09f * std::sin(m_clock * 1.1f + n), 1.0f, 0.09f * std::cos(m_clock * 0.9f + n)) + patch.normal * 0.12f + in);
        sprite.at = patch.at + (side * std::cos(round) + other * std::sin(round)) * far + patch.normal * (patch.normal.y > 0.5f ? 0.06f : 0.16f) + sprite.along * (sprite.length * (0.5f - kFlameFoot));
        sprite.colour = glm::vec3(0.3f);
        sprite.clear = 0.6f;
        sprite.alpha = 0.8f * strength * glm::smoothstep(0.0f, 0.18f, t) * (1.0f - glm::smoothstep(0.75f, 1.0f, t));
        out.push_back(sprite);
    }
    // And across the gap to each fire by it, so that they burn as one
    const int across = fewer > 0.7f ? 3 : fewer > 0.45f ? 2 : 1;
    for (const Patch& near : m_patches)
    {
        const float apart = glm::distance(near.at, patch.at);
        if (near.seed <= patch.seed || apart > kGroupReach || glm::dot(near.normal, patch.normal) < 0.6f)
        {
            continue;
        }
        const float both = strength * std::min(near.left / 1.5f, 1.0f) * std::min(near.age / 0.3f, 1.0f);
        for (int i = 0; i < across; ++i)
        {
            const float n = static_cast<float>(i) + static_cast<float>((patch.seed ^ near.seed) % 91u) * 0.43f;
            const float turn = m_clock / (1.3f + 0.7f * std::fmod(n * 0.618f, 1.0f)) + std::fmod(n * 0.7548f, 1.0f);
            const float t = turn - std::floor(turn);
            const float again = n + std::floor(turn) * 1.7f;
            Sprite sprite;
            sprite.look = Sprite::Look::Flame;
            sprite.frame = again * 0.37f + m_clock / kFlameLoop;
            sprite.size = (0.85f + 0.35f * std::fmod(again * 0.3247f, 1.0f)) * (0.45f + 0.55f * both) * glm::mix(1.0f, tall, 0.6f);
            sprite.length = sprite.size * 1.1f;
            sprite.along = glm::normalize(glm::vec3(0.0f, 1.0f, 0.0f) + patch.normal * 0.12f + in);
            sprite.at = glm::mix(patch.at, near.at, (static_cast<float>(i) + std::fmod(again * 0.618f, 1.0f)) / static_cast<float>(across)) + side * (0.3f * std::sin(again * 4.1f)) + patch.normal * (patch.normal.y > 0.5f ? 0.06f : 0.16f) +
                        sprite.along * (sprite.length * (0.5f - kFlameFoot));
            sprite.colour = glm::vec3(0.3f);
            sprite.clear = 0.6f;
            sprite.alpha = 0.75f * both * glm::smoothstep(0.0f, 0.18f, t) * (1.0f - glm::smoothstep(0.75f, 1.0f, t));
            out.push_back(sprite);
        }
    }
    // The smoke off it, dark, going up and spreading; one column off a big one
    const int smokes = group.size > 0.4f && group.heart < 0.5f ? 1 : std::max(static_cast<int>(std::lround(kSmokes * fewer)), 2);
    for (int i = 0; i < smokes; ++i)
    {
        const float n = static_cast<float>(i) + static_cast<float>(patch.seed % 89u) * 0.53f;
        const float turn = m_clock / 2.8f + static_cast<float>(i) / static_cast<float>(smokes);
        const float t = turn - std::floor(turn);
        const float again = n + std::floor(turn) * 1.7f;
        Sprite sprite;
        sprite.look = Sprite::Look::Puff;
        sprite.frame = 0.1f + 0.85f * t;
        sprite.turn = again * 2.4f + t * 0.5f;
        sprite.size = (0.7f + 1.9f * t) * tall;
        sprite.at = patch.at + patch.normal * 0.2f + glm::vec3(0.25f * std::sin(again * 3.1f + t), (0.75f + 2.1f * t) * tall, 0.25f * std::cos(again * 2.3f + t));
        sprite.colour = glm::mix(glm::vec3(0.1f, 0.05f, 0.025f), glm::vec3(0.028f), glm::smoothstep(0.0f, 0.35f, t));
        sprite.alpha = 0.34f * strength * glm::smoothstep(0.0f, 0.25f, t) * (1.0f - t);
        out.push_back(sprite);
    }
}

// Under a ceiling fire can't rise: it runs out along it every way, rolling, and what burns drips off it
void Flames::UnderCeiling(std::vector<Sprite>& out, const Patch& patch, const Group& group, float strength) const
{
    const glm::vec3 down = patch.normal;
    glm::vec3 apart = patch.at - group.middle;
    apart -= down * glm::dot(apart, down);
    const float spread = 0.55f + 0.35f * group.size;
    constexpr int kRollers = 9;
    for (int i = 0; i < kRollers; ++i)
    {
        const float n = static_cast<float>(i) + static_cast<float>(patch.seed % 97u) * 0.37f;
        const float turn = m_clock / (1.0f + 0.6f * std::fmod(n * 0.618f, 1.0f)) + std::fmod(n * 0.7548f, 1.0f);
        const float t = turn - std::floor(turn);
        const float again = n + std::floor(turn) * 1.7f;
        const float round = std::fmod(again * 0.618034f, 1.0f) * 6.2831853f;
        // Out from the middle of the whole fire
        const glm::vec3 way = glm::normalize(glm::vec3(std::cos(round), 0.0f, std::sin(round)) + apart * (1.4f * group.size) + glm::vec3(1.0e-4f, 0.0f, 0.0f));
        Sprite sprite;
        sprite.look = Sprite::Look::Flame;
        sprite.frame = again * 0.37f + m_clock / kFlameLoop * 1.1f;
        sprite.size = (0.42f + 0.16f * std::fmod(again * 0.3247f, 1.0f)) * (0.5f + 0.5f * strength);
        sprite.length = sprite.size * (1.5f + 0.7f * t);
        sprite.along = glm::normalize(way + down * (0.1f - 0.05f * t));
        // Clear of it by half a flame's width, for seen from the side it stands across
        sprite.at = patch.at + way * (spread * (0.15f + 0.85f * t)) + down * (sprite.size * 0.42f + 0.03f);
        sprite.colour = glm::vec3(0.3f);
        sprite.clear = 0.6f;
        sprite.alpha = 0.85f * strength * glm::smoothstep(0.0f, 0.2f, t) * (1.0f - glm::smoothstep(0.6f, 1.0f, t));
        out.push_back(sprite);
    }
    for (int i = 0; i < 3; ++i)
    {
        const float n = static_cast<float>(i) + static_cast<float>(patch.seed % 83u) * 0.41f;
        const float cycle = 1.7f + 1.3f * std::fmod(n * 0.618f, 1.0f);
        const float turn = m_clock / cycle + std::fmod(n * 0.7548f, 1.0f);
        const float fall = (turn - std::floor(turn)) * cycle;
        const float again = n + std::floor(turn) * 2.3f;
        if (fall > 0.62f)
        {
            continue;
        }
        Sprite drip;
        drip.look = Sprite::Look::Flame;
        drip.frame = again * 0.37f + m_clock / kFlameLoop * 2.0f;
        drip.size = 0.13f * (1.0f - 0.5f * fall / 0.62f);
        drip.length = drip.size * (1.6f + 2.5f * fall);
        drip.along = {0.0f, 1.0f, 0.0f};
        drip.at = patch.at + glm::vec3(std::cos(again * 2.4f), 0.0f, std::sin(again * 2.4f)) * (0.35f * std::fmod(again * 0.7548f, 1.0f)) + down * (0.12f + 4.9f * fall * fall);
        drip.colour = glm::vec3(0.45f);
        drip.alpha = 0.9f * strength * (1.0f - glm::smoothstep(0.4f, 0.62f, fall));
        out.push_back(drip);
    }
    for (int i = 0; i < kSmokes; ++i)
    {
        const float turn = m_clock / 3.2f + static_cast<float>(i) / kSmokes;
        const float t = turn - std::floor(turn);
        const float again = static_cast<float>(i) + static_cast<float>(patch.seed % 89u) * 0.53f + std::floor(turn) * 1.7f;
        const glm::vec3 way{std::cos(again * 2.4f), 0.0f, std::sin(again * 2.4f)};
        Sprite sprite;
        sprite.look = Sprite::Look::Puff;
        sprite.frame = 0.1f + 0.85f * t;
        sprite.turn = again * 2.4f + t * 0.5f;
        sprite.size = 0.6f + 1.0f * t;
        sprite.at = patch.at + way * (0.3f + 1.9f * t) + down * (sprite.size * 0.45f + 0.05f);
        sprite.colour = glm::mix(glm::vec3(0.1f, 0.05f, 0.025f), glm::vec3(0.028f), glm::smoothstep(0.0f, 0.35f, t));
        sprite.alpha = 0.34f * strength * glm::smoothstep(0.0f, 0.25f, t) * (1.0f - t);
        out.push_back(sprite);
    }
}

void Flames::Clear()
{
    m_gouts.clear();
    m_patches.clear();
}

const Flames::Patch* Flames::Under(const glm::vec3& feet, float radius) const
{
    for (const Patch& patch : m_patches)
    {
        const glm::vec3 apart = patch.at - feet;
        if (patch.normal.y > 0.5f && std::abs(apart.y) < 0.8f && apart.x * apart.x + apart.z * apart.z < (kPatchRadius * 0.8f + radius) * (kPatchRadius * 0.8f + radius))
        {
            return &patch;
        }
    }
    return nullptr;
}

} // namespace pred
