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
constexpr int kPerPuff = 9;
constexpr int kTongues = 18;

// Colour over a flame's life: white-yellow, orange, dark red, soot
glm::vec3 Heat(float t)
{
    const glm::vec3 hot{5.2f, 2.3f, 0.5f};
    const glm::vec3 warm{3.4f, 0.88f, 0.1f};
    const glm::vec3 low{1.1f, 0.18f, 0.03f};
    const glm::vec3 soot{0.03f, 0.028f, 0.026f};
    if (t < 0.35f)
    {
        return glm::mix(hot, warm, t / 0.35f);
    }
    if (t < 0.75f)
    {
        return glm::mix(warm, low, (t - 0.35f) / 0.4f);
    }
    return glm::mix(low, soot, (t - 0.75f) / 0.25f);
}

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
    Patch patch;
    patch.at = at;
    patch.normal = glm::length(normal) > 0.5f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
    patch.left = seconds;
    patch.seed = static_cast<uint32_t>(Random() * 65535.0f);
    m_patches.push_back(patch);
}

void Flames::Lick(const glm::vec3& at, float size)
{
    if (m_gouts.size() >= kMostGouts)
    {
        return;
    }
    Gout gout;
    gout.at = at;
    gout.velocity = {(Random() - 0.5f) * 0.6f, 1.1f + 1.1f * Random(), (Random() - 0.5f) * 0.6f};
    gout.reach = 1000.0f;
    gout.life = 0.35f + 0.3f * Random();
    gout.size = size;
    gout.seed = Random() * 40.0f;
    m_gouts.push_back(gout);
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
        sprite.colour = Heat(gout.stream ? t : 0.12f + 0.5f * t);
        sprite.size = gout.stream ? 0.05f + gout.size * std::pow(t, 0.8f) : gout.size * (1.0f - 0.5f * t);
        sprite.alpha = (gout.stream ? 0.75f : 0.8f) * (1.0f - t) * glm::smoothstep(0.0f, 0.06f, t);
        if (gout.landed)
        {
            sprite.at += gout.normal * (sprite.size * 0.4f);
        }
        if (!gout.stream)
        {
            sprite.along = {0.0f, 1.0f, 0.0f};
            sprite.length = sprite.size * 2.0f;
        }
        sprite.torn = std::min(t * 3.0f, 1.0f);
        sprite.seed = gout.seed + gout.age * 0.35f;
        out.push_back(sprite);
    }
    for (const Patch& patch : m_patches)
    {
        const float strength = std::min(patch.left / 1.5f, 1.0f) * std::min(patch.age / 0.3f, 1.0f);
        const glm::vec3 side = std::abs(patch.normal.y) > 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::normalize(glm::cross(patch.normal, glm::vec3(0.0f, 1.0f, 0.0f)));
        const glm::vec3 other = glm::cross(patch.normal, side);
        for (int i = 0; i < kTongues; ++i)
        {
            const float n = static_cast<float>(i) + static_cast<float>(patch.seed % 97u) * 0.37f;
            const float cycle = 0.55f + 0.4f * std::fmod(n * 0.618f, 1.0f);
            const float turn = m_clock / cycle + std::fmod(n * 0.7548f, 1.0f);
            const float t = turn - std::floor(turn);
            // A new place each time round
            const float again = n + std::floor(turn) * 1.7f;
            const float round = std::fmod(again * 0.618034f, 1.0f) * 6.2831853f;
            const float far = kPatchRadius * std::sqrt(std::fmod(again * 0.754878f, 1.0f));
            Sprite sprite;
            sprite.at = patch.at + (side * std::cos(round) + other * std::sin(round)) * far + patch.normal * 0.05f +
                        glm::vec3(std::sin(m_clock * 5.0f + n) * 0.05f * t, (0.75f - 0.55f * far) * t * strength, std::cos(m_clock * 4.0f + n) * 0.05f * t);
            sprite.size = (0.5f - 0.26f * t) * (0.5f + 0.5f * strength);
            sprite.length = sprite.size * 1.8f;
            sprite.at += patch.normal * (sprite.size * 0.35f) + glm::vec3(0.0f, patch.normal.y * sprite.length * 0.2f, 0.0f);
            sprite.torn = 1.0f;
            sprite.seed = again * 0.31f + t * 0.5f;
            sprite.along = {0.0f, 1.0f, 0.0f};
            sprite.colour = Heat(0.15f + 0.6f * t);
            sprite.alpha = 0.7f * strength * (1.0f - t) * glm::smoothstep(0.0f, 0.12f, t);
            out.push_back(sprite);
        }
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
