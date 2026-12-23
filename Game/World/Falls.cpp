#include "Game/World/Falls.h"

#include "Engine/Scene/Scene.h"
#include "Game/World/Landmark.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pred
{
namespace
{
float Hash(uint32_t a, uint32_t b)
{
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777216.0f;
}
} // namespace

float Fall::Power() const
{
    return std::clamp(Drop() / 14.0f, 0.15f, 1.0f) * std::clamp(half / 3.0f, 0.4f, 1.0f);
}

glm::vec3 Fall::At(int step, int lane) const
{
    const float down = static_cast<float>(step) / static_cast<float>(steps);
    const float across = (static_cast<float>(lane) / static_cast<float>(kLanes - 1) * 2.0f - 1.0f) * glm::mix(half, halfFoot, down);
    const glm::vec2 at = glm::vec2(lip.x, lip.z) + way * out[static_cast<size_t>(step * kLanes + lane)] + glm::vec2(-way.y, way.x) * across;
    return {at.x, glm::mix(lip.y, foot.y, down), at.y};
}

float Fall::On(const glm::vec3& at, float tall) const
{
    if (at.y > lip.y || at.y + tall < foot.y)
    {
        return 0.0f;
    }
    const glm::vec2 off = glm::vec2(at.x, at.z) - glm::vec2(lip.x, lip.z);
    const float across = glm::dot(off, glm::vec2(-way.y, way.x));
    const float along = glm::dot(off, way);
    const float y = std::clamp(at.y + tall * 0.7f, foot.y, lip.y);
    const float down = (lip.y - y) / std::max(Drop(), 0.01f);
    const float wide = glm::mix(half, halfFoot, down);
    if (std::abs(across) > wide + 0.4f)
    {
        return 0.0f;
    }
    const float step = down * static_cast<float>(steps);
    const int row = std::clamp(static_cast<int>(step), 0, steps - 1);
    const int lane = std::clamp(static_cast<int>(std::lround((across / std::max(wide, 0.01f) * 0.5f + 0.5f) * static_cast<float>(kLanes - 1))), 0, kLanes - 1);
    const float sheet = glm::mix(out[static_cast<size_t>(row * kLanes + lane)], out[static_cast<size_t>((row + 1) * kLanes + lane)], step - static_cast<float>(row));
    const float side = 1.0f - glm::smoothstep(wide - 0.3f, wide + 0.4f, std::abs(across));
    return side * (1.0f - glm::smoothstep(0.35f, 1.1f, std::abs(along - sheet)));
}

MeshData Fall::Frozen(uint32_t seed) const
{
    MeshData mesh;
    const glm::vec3 outward{way.x, 0.0f, way.y};
    const glm::vec3 sideways{-way.y, 0.0f, way.x};
    // On the sheet, `across` it from -1 to 1 and `down` it from 0 to 1
    const auto on = [&](float across, float down)
    {
        const float lane = (std::clamp(across, -1.0f, 1.0f) * 0.5f + 0.5f) * static_cast<float>(kLanes - 1);
        const float step = std::clamp(down, 0.0f, 1.0f) * static_cast<float>(steps);
        const int l = std::min(static_cast<int>(lane), kLanes - 2);
        const int s = std::min(static_cast<int>(step), steps - 1);
        return glm::mix(glm::mix(At(s, l), At(s, l + 1), lane - static_cast<float>(l)), glm::mix(At(s + 1, l), At(s + 1, l + 1), lane - static_cast<float>(l)),
                        step - static_cast<float>(s));
    };
    const float drop = Drop();
    const float full = std::clamp(0.24f + drop * 0.022f, 0.28f, 0.75f);
    const int columns = std::clamp(static_cast<int>(std::ceil(half * 2.0f / (full * 1.05f))), 5, 40);
    const int rings = std::clamp(static_cast<int>(drop / 0.45f), 7, 48);
    for (int c = 0; c < columns; ++c)
    {
        const auto own = static_cast<uint32_t>(c);
        const float across = (static_cast<float>(c) + 0.5f + (Hash(own, seed) - 0.5f) * 0.6f) / static_cast<float>(columns) * 2.0f - 1.0f;
        const float r = full * (0.75f + 0.75f * Hash(own, seed + 1u)) * (1.0f - 0.35f * across * across);
        std::vector<glm::vec3> path;
        std::vector<float> radii;
        // From back in the ice of the stream over it
        const glm::vec3 top = on(across, 0.0f);
        path.push_back(top - outward * (r + 1.3f) - glm::vec3(0.0f, r * 1.5f, 0.0f));
        radii.push_back(r * 0.8f);
        path.push_back(top - outward * r - glm::vec3(0.0f, r * 0.75f, 0.0f));
        radii.push_back(r * 0.9f);
        for (int k = 1; k <= rings; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(rings);
            const float sway = (std::sin(t * 9.0f + Hash(own, seed + 2u) * 6.28f) + 0.5f * std::sin(t * 23.0f + Hash(own, seed + 3u) * 6.28f)) * 0.12f * r;
            // Built up layer over layer as it ran, wider where it lands
            const float swell = 1.0f + 0.16f * std::sin(t * drop * 1.7f + Hash(own, seed + 4u) * 6.28f) + 0.1f * std::sin(t * drop * 4.1f + Hash(own, seed + 5u) * 6.28f);
            path.push_back(on(across, t) + sideways * sway - outward * (r * 0.25f) - glm::vec3(0.0f, t >= 1.0f ? 0.5f : 0.0f, 0.0f));
            radii.push_back(r * swell * (1.0f + 1.1f * glm::smoothstep(0.82f, 1.0f, t)));
        }
        Landmark::Sweep(mesh, path, radii, 14, sideways, 0.02f, 0.0f, seed + own, true, true, 0.12f);
    }
    // Icicles hung in front of it, off its lip and off its ledges
    const int icicles = columns * 2;
    for (int c = 0; c < icicles; ++c)
    {
        const uint32_t own = static_cast<uint32_t>(c) + 700u;
        const float across = Hash(own, seed) * 1.9f - 0.95f;
        const float down = 0.02f + 0.6f * Hash(own, seed + 1u) * Hash(own, seed + 6u);
        const float r = full * (0.16f + 0.24f * Hash(own, seed + 2u));
        const float length = std::min(r * (7.0f + 11.0f * Hash(own, seed + 3u)), drop * (0.9f - down));
        const glm::vec3 root = on(across, down) + outward * (full * (0.55f + 0.35f * Hash(own, seed + 4u)));
        std::vector<glm::vec3> path{root - outward * (full * 0.9f) + glm::vec3(0.0f, r, 0.0f)};
        std::vector<float> radii{r * 1.4f};
        constexpr int kAlong = 6;
        for (int k = 0; k <= kAlong; ++k)
        {
            const float t = static_cast<float>(k) / kAlong;
            path.push_back(root - glm::vec3(0.0f, length * t, 0.0f) + sideways * (std::sin(t * 5.0f + Hash(own, seed + 5u) * 6.0f) * r * 0.25f));
            radii.push_back(std::max(r * std::pow(1.0f - t, 0.8f) * (1.0f + 0.15f * std::sin(t * 17.0f)), 0.012f));
        }
        Landmark::Sweep(mesh, path, radii, 7, sideways, 0.0f, 0.0f, seed + own);
    }
    // Frozen where it splashed: low domes run into one another
    const int domes = 4 + static_cast<int>(halfFoot * 1.5f);
    for (int c = 0; c < domes; ++c)
    {
        const uint32_t own = static_cast<uint32_t>(c) + 1900u;
        const float across = (static_cast<float>(c) + 0.5f) / static_cast<float>(domes) * 2.0f - 1.0f;
        const float wide = std::clamp(halfFoot * 0.45f, 0.7f, 2.6f) * (0.8f + 0.5f * Hash(own, seed));
        const float high = wide * (0.32f + 0.25f * Hash(own, seed + 1u));
        const glm::vec3 at = on(across, 1.0f) + outward * (wide * 0.35f * Hash(own, seed + 2u));
        // Down into the ground, however it falls away there
        std::vector<glm::vec3> path{at - glm::vec3(0.0f, 4.0f, 0.0f), at - glm::vec3(0.0f, 2.0f, 0.0f)};
        std::vector<float> radii{wide * 1.5f, wide * 1.22f};
        constexpr int kUp = 12;
        for (int k = 0; k <= kUp; ++k)
        {
            const float t = static_cast<float>(k) / kUp;
            path.push_back(at + glm::vec3(0.0f, -0.5f + (high + 0.5f) * std::sin(t * 1.5708f), 0.0f));
            radii.push_back(std::max(wide * std::cos(t * 1.5708f), 0.05f));
        }
        Landmark::Sweep(mesh, path, radii, 26, sideways, 0.02f, 0.0f, seed + own, true, true, 0.1f);
    }
    Landmark::SmoothNormals(mesh);
    return mesh;
}

void Fall::Spray(double seconds, const glm::vec3& wind, const Environment& light, const glm::vec3& eye, std::vector<Sprite>& into) const
{
    const float distance = glm::distance(eye, foot);
    if (distance > 320.0f || Drop() < 1.5f)
    {
        return;
    }
    const float power = Power();
    const glm::vec3 lit = light.ambientSky * 1.1f + light.ambientGround * 0.3f + light.sunColor * std::max(light.sunIntensity, 0.0f) * 0.3f;
    const float fog = std::clamp((distance - light.fogStart) / std::max(light.fogEnd - light.fogStart, 1.0f), 0.0f, 1.0f);
    const auto key = static_cast<uint32_t>(std::abs(foot.x) * 7.0f + std::abs(foot.z) * 131.0f);
    // Where a drop of it lands, and when it did
    const auto landing = [&](uint32_t which, float life, float& age, uint32_t& round)
    {
        const double cycle = seconds / static_cast<double>(life) + Hash(which, key);
        age = static_cast<float>(cycle - std::floor(cycle));
        round = static_cast<uint32_t>(static_cast<uint64_t>(std::floor(cycle)) & 0xFFFFFFu) * 31u + which;
        return At(steps, static_cast<int>(Hash(round, key + 1u) * static_cast<float>(kLanes)));
    };
    const glm::vec3 outward{way.x, 0.0f, way.y};
    const glm::vec3 sideways{-way.y, 0.0f, way.x};
    const int mist = 14 + static_cast<int>(16.0f * power);
    for (int p = 0; p < mist; ++p)
    {
        constexpr float kLife = 4.2f;
        float age = 0.0f;
        uint32_t round = 0;
        const glm::vec3 landed = landing(static_cast<uint32_t>(p), kLife, age, round);
        const float t = age * kLife;
        const float lean = Hash(round, key + 2u) * 2.0f - 1.0f;
        Sprite sprite;
        sprite.at = landed + outward * (0.3f + (1.0f - std::exp(-t * 0.9f)) * (1.2f + 2.6f * power * Hash(round, key + 3u))) + sideways * (lean * t * 0.5f) +
                    wind * (t * 0.12f) + glm::vec3(0.0f, 0.25f + (1.0f - std::exp(-t * 0.8f)) * (0.6f + 2.4f * power * Hash(round, key + 4u)), 0.0f);
        sprite.look = Sprite::Look::Puff;
        sprite.frame = 0.12f + 0.75f * age;
        sprite.turn = lean * 3.0f + age * lean;
        sprite.size = (0.9f + 3.4f * age) * (0.6f + 0.9f * power);
        sprite.alpha = 0.22f * glm::smoothstep(0.0f, 0.12f, age) * (1.0f - glm::smoothstep(0.35f, 1.0f, age));
        sprite.colour = glm::mix(lit * 0.82f, light.fogColor, fog);
        into.push_back(sprite);
    }
    if (distance > 70.0f)
    {
        return;
    }
    const int drops = 40 + static_cast<int>(90.0f * power);
    for (int p = 0; p < drops; ++p)
    {
        constexpr float kLife = 0.75f;
        float age = 0.0f;
        uint32_t round = 0;
        const glm::vec3 landed = landing(static_cast<uint32_t>(p) + 500u, kLife, age, round);
        const float t = age * kLife;
        const glm::vec3 thrown = outward * (0.3f + 2.2f * Hash(round, key + 5u)) + sideways * ((Hash(round, key + 6u) - 0.5f) * 3.0f) +
                                 glm::vec3(0.0f, 1.0f + 3.2f * power * Hash(round, key + 7u), 0.0f);
        const glm::vec3 going = thrown - glm::vec3(0.0f, 9.81f * t, 0.0f);
        Sprite sprite;
        sprite.at = landed + thrown * t - glm::vec3(0.0f, 4.905f * t * t, 0.0f);
        if (sprite.at.y < foot.y - 0.05f)
        {
            continue;
        }
        const float speed = std::max(glm::length(going), 0.1f);
        sprite.look = Sprite::Look::Drop;
        sprite.clear = 1.0f;
        sprite.size = 0.012f + 0.022f * Hash(round, key + 8u);
        sprite.length = std::min(speed * 0.03f, 0.2f);
        sprite.along = going / speed;
        sprite.alpha = 0.8f * (1.0f - age * age);
        sprite.colour = glm::mix(lit, light.fogColor, fog);
        into.push_back(sprite);
    }
}

} // namespace pred
