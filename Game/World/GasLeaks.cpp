#include "Game/World/GasLeaks.h"

#include "Game/World/FacilityLayout.h"
#include "Game/World/SitePlan.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
float Roll(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0xC2B2AE3Du;
    h ^= h >> 13;
    return static_cast<float>(h & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}
} // namespace

std::vector<GasLeak> GasLeak::Of(const SitePlan& plan)
{
    std::vector<GasLeak> leaks;
    if (plan.type != SitePlan::FacilityType::Refinery || plan.submerged)
    {
        return leaks;
    }
    struct Seal
    {
        GasLeak leak;
        size_t building;
        float order;
    };
    std::vector<Seal> seals;
    for (size_t b = 0; b < plan.buildings.size(); ++b)
    {
        const FacilityLayout& building = plan.buildings[b];
        for (size_t f = 0; f < building.fittings.size(); ++f)
        {
            const FacilityLayout::Fitted& fitting = building.fittings[f];
            if (fitting.kind != FacilityLayout::Fitting::Pump && fitting.kind != FacilityLayout::Fitting::Drum)
            {
                continue;
            }
            const int room = building.RoomAt(fitting.floor, static_cast<int>(fitting.at.x), static_cast<int>(fitting.at.y));
            if (room < 0 || room == building.entranceRoom)
            {
                continue;
            }
            const FacilityLayout::Room& in = building.rooms[static_cast<size_t>(room)];
            if (building.ruin.Has() || (in.max.x - in.min.x + 1) * (in.max.y - in.min.y + 1) < 6)
            {
                continue;
            }
            Seal seal;
            seal.building = b;
            seal.order = Roll(plan.seed + static_cast<uint32_t>(b) * 977u, static_cast<uint32_t>(f)) + (fitting.kind == FacilityLayout::Fitting::Pump ? 0.0f : 0.6f);
            const float floor = building.origin.y + static_cast<float>(fitting.floor) * FacilityLayout::kStorey;
            const float high = in.tall ? FacilityLayout::kStorey + FacilityLayout::kClearHeight : FacilityLayout::kClearHeight;
            seal.leak.at = {building.origin.x + fitting.at.x * FacilityLayout::kCell, floor + 0.75f, building.origin.z + fitting.at.y * FacilityLayout::kCell};
            seal.leak.min = {building.origin.x + static_cast<float>(in.min.x) * FacilityLayout::kCell, floor, building.origin.z + static_cast<float>(in.min.y) * FacilityLayout::kCell};
            seal.leak.max = {building.origin.x + static_cast<float>(in.max.x + 1) * FacilityLayout::kCell, floor + high, building.origin.z + static_cast<float>(in.max.y + 1) * FacilityLayout::kCell};
            seals.push_back(seal);
        }
    }
    std::stable_sort(seals.begin(), seals.end(), [](const Seal& a, const Seal& b) { return a.order < b.order; });
    const size_t most = 2 + (plan.seed % 3u == 0u ? 1 : 0);
    std::vector<int> each(plan.buildings.size(), 0);
    for (const Seal& seal : seals)
    {
        const bool taken = std::any_of(leaks.begin(), leaks.end(), [&](const GasLeak& other) { return other.Inside(seal.leak.at, 0.5f); });
        if (leaks.size() >= most || taken || each[seal.building] >= 2)
        {
            continue;
        }
        ++each[seal.building];
        leaks.push_back(seal.leak);
    }
    return leaks;
}

float GasLeak::Thick(double clock) const
{
    return static_cast<float>(std::clamp((clock - lit) / static_cast<double>(kFills), 0.0, 1.0));
}

bool GasLeak::Inside(const glm::vec3& p, float margin) const
{
    return p.x > min.x - margin && p.x < max.x + margin && p.y > min.y - margin && p.y < max.y + margin && p.z > min.z - margin && p.z < max.z + margin;
}

void GasLeak::Haze(double clock, const glm::vec3& eye, const std::function<glm::vec3(const glm::vec3&)>& light, std::vector<Sprite>& out) const
{
    const float away = glm::distance(eye, Middle());
    if (away > 45.0f)
    {
        return;
    }
    const float thick = Thick(clock);
    const auto t = static_cast<float>(std::fmod(clock, 3600.0));
    const float fade = 1.0f - glm::smoothstep(30.0f, 45.0f, away);
    const auto shade = [&](const glm::vec3& p) { return glm::vec3(0.82f, 0.86f, 0.84f) * (light(p) * 1.7f + glm::vec3(0.015f)); };
    // Cold off the seal, falling as it goes
    const glm::vec3 falls = shade(at);
    const glm::vec3 way = glm::normalize(glm::vec3(Middle().x - at.x + 0.01f, 0.35f, Middle().z - at.z));
    for (int i = 0; i < 16; ++i)
    {
        const float age = std::fmod(t * 1.5f + static_cast<float>(i) / 16.0f, 1.0f);
        Sprite sprite;
        sprite.at = at + way * (0.1f + 1.7f * age) - glm::vec3(0.0f, 0.95f * age * age, 0.0f);
        sprite.look = Sprite::Look::Puff;
        sprite.frame = 0.1f + 0.55f * age;
        sprite.turn = static_cast<float>(i) * 1.7f + age;
        sprite.size = 0.16f + 0.95f * age;
        sprite.colour = falls;
        sprite.alpha = 0.7f * (1.0f - age) * std::min(age * 8.0f, 1.0f) * fade;
        out.push_back(sprite);
    }
    if (thick < 0.05f)
    {
        return;
    }
    // Heavier than the air, lying along the floor
    const glm::vec2 size{max.x - min.x, max.z - min.z};
    const int many = std::clamp(static_cast<int>(size.x * size.y / 2.6f), 12, 80);
    for (int i = 0; i < many; ++i)
    {
        const auto key = static_cast<uint32_t>(i);
        const float drift = t * (0.03f + 0.03f * Roll(key, 1u));
        const float u = Roll(key, 2u) + 0.12f * std::sin(drift + 6.28f * Roll(key, 3u));
        const float v = Roll(key, 4u) + 0.12f * std::cos(drift * 0.8f + 6.28f * Roll(key, 5u));
        Sprite sprite;
        sprite.size = 2.4f + 2.0f * Roll(key, 6u);
        sprite.at = {glm::mix(min.x + 0.7f, max.x - 0.7f, glm::clamp(u, 0.0f, 1.0f)), min.y + 0.15f + 0.95f * thick * Roll(key, 7u) * Roll(key, 11u), glm::mix(min.z + 0.7f, max.z - 0.7f, glm::clamp(v, 0.0f, 1.0f))};
        sprite.look = Sprite::Look::Puff;
        sprite.frame = 0.3f + 0.25f * Roll(key, 8u);
        sprite.turn = 6.28f * Roll(key, 9u) + 0.05f * t * (Roll(key, 10u) - 0.5f);
        sprite.colour = shade(sprite.at);
        sprite.alpha = 0.36f * thick * fade * glm::smoothstep(0.5f, 1.8f, glm::distance(sprite.at, eye));
        out.push_back(sprite);
    }
}

void GasLeak::Burst(float age, float thick, std::vector<Sprite>& out) const
{
    // The flame front runs out through the room in a fifth of a second
    const glm::vec3 half = (max - min) * 0.5f;
    const int gouts = std::clamp(static_cast<int>(half.x * half.z * 1.1f), 50, 130);
    for (int i = 0; i < gouts; ++i)
    {
        const auto key = static_cast<uint32_t>(i) + 71u;
        const glm::vec3 to{glm::mix(min.x + 0.5f, max.x - 0.5f, Roll(key, 1u)), min.y + 0.4f + (max.y - min.y - 0.8f) * Roll(key, 2u) * Roll(key, 3u), glm::mix(min.z + 0.5f, max.z - 0.5f, Roll(key, 4u))};
        const float far = glm::distance(to, at) / std::max(glm::length(half), 1.0f);
        const float own = age - 0.13f * far - 0.05f * Roll(key, 5u);
        const float life = 0.55f + 0.75f * Roll(key, 6u);
        if (own < 0.0f || own > life)
        {
            continue;
        }
        const float share = own / life;
        Sprite sprite;
        sprite.at = glm::mix(glm::mix(at, to, 0.55f), to, 1.0f - std::exp(-own * 9.0f)) + glm::vec3(0.0f, 0.9f * share * share, 0.0f);
        sprite.at.y = std::min(sprite.at.y, max.y - 0.3f);
        sprite.look = Sprite::Look::Fireball;
        sprite.frame = 0.14f + 0.84f * share;
        sprite.seed = Roll(key, 7u);
        sprite.turn = 6.28f * Roll(key, 8u);
        sprite.size = (1.5f + 2.2f * std::sqrt(share)) * (0.8f + 0.6f * thick);
        sprite.clear = 0.5f;
        sprite.colour = glm::vec3(1.0f);
        sprite.alpha = 0.95f * (1.0f - glm::smoothstep(0.7f, 1.0f, share));
        out.push_back(sprite);
    }
}

} // namespace pred
