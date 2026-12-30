#include "Game/World/SiteStanding.h"

#include "Game/World/FacilityMap.h"
#include "Game/World/PropKit.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

namespace pred
{
namespace
{
using Group = std::vector<const char*>;

const Group kFreight{"pad_pallet_cartons", "pallet_a", "pad_trolley", "pad_case"};
const Group kSacks{"pallet_c", "pallet_c", "pad_trolley"};
const Group kDrums{"pad_pallet_drums", "pad_drum", "pad_drum"};
const Group kGas{"pad_gas_rack", "pad_gas_rack", "pad_trolley"};
const Group kRepairs{"pad_tool_chest", "cable_reel", "pad_power_cart"};
const Group kFuel{"pad_bowser", "jerrycan", "jerrycan", "pad_fire_point"};
const Group kBins{"street_bin", "street_bin", "tote"};
const Group kWater{"tank", "pad_hose_reel"};
const Group kCases{"pad_case", "pad_case", "tote"};

std::vector<const Group*> GroupsOf(SitePlan::FacilityType type)
{
    using Type = SitePlan::FacilityType;
    switch (type)
    {
    case Type::Mining: return {&kDrums, &kRepairs, &kFuel, &kSacks};
    case Type::Refinery: return {&kDrums, &kGas, &kWater, &kFuel};
    case Type::CargoDepot: return {&kFreight, &kCases, &kRepairs, &kBins};
    case Type::Habitat: return {&kBins, &kWater, &kGas, &kCases};
    case Type::ResearchLab: return {&kGas, &kCases, &kBins, &kDrums};
    case Type::CommsRelay: return {&kRepairs, &kFuel, &kCases};
    case Type::Observatory: return {&kCases, &kRepairs, &kBins, &kGas};
    case Type::SurveyCamp: return {&kCases, &kFuel, &kDrums, &kWater};
    case Type::None: break;
    }
    return {};
}

// How far a model reaches about its foot
struct Extent
{
    glm::vec3 lo{std::numeric_limits<float>::max()};
    glm::vec3 hi{std::numeric_limits<float>::lowest()};
};

Extent ExtentOf(const std::string& model)
{
    Extent extent;
    for (const PropKit::Part& part : PropKit::Find(model))
    {
        for (const MeshVertex& vertex : part.mesh.vertices)
        {
            extent.lo = glm::min(extent.lo, vertex.position);
            extent.hi = glm::max(extent.hi, vertex.position);
        }
    }
    return extent;
}

float FromLine(const glm::vec2& at, const glm::vec2& a, const glm::vec2& b)
{
    const glm::vec2 d = b - a;
    const float t = std::clamp(glm::dot(at - a, d) / std::max(glm::dot(d, d), 1.0e-4f), 0.0f, 1.0f);
    return glm::distance(at, a + d * t);
}

// Whether the ground is open there: nothing built on it, and nobody's way over it
bool Open(const SitePlan& plan, const glm::vec2& at, float room)
{
    for (const SitePlan::Block& block : plan.blocks)
    {
        if (glm::distance(at, glm::vec2(block.centre.x, block.centre.z)) < room + 0.4f + glm::length(glm::vec2(block.size.x, block.size.z)) * 0.5f)
        {
            return false;
        }
    }
    for (const SitePlan::Lamp& lamp : plan.lamps)
    {
        if (lamp.kind != SitePlan::LampKind::Flood && glm::distance(at, glm::vec2(lamp.position.x, lamp.position.z)) < room + 0.6f)
        {
            return false;
        }
    }
    for (const SitePlan::Signpost& sign : plan.signposts)
    {
        if (glm::distance(at, glm::vec2(sign.foot.x, sign.foot.z)) < room + 1.2f)
        {
            return false;
        }
    }
    for (const std::vector<glm::vec2>& path : plan.paths)
    {
        for (const glm::vec2& point : path)
        {
            if (glm::distance(at, point) < room + 1.6f)
            {
                return false;
            }
        }
    }
    for (const SitePlan::Road& road : plan.roads)
    {
        for (size_t k = 0; k + 1 < road.line.size(); ++k)
        {
            if (FromLine(at, road.line[k], road.line[k + 1]) < room + road.width * 0.5f + 0.5f)
            {
                return false;
            }
        }
    }
    for (const SitePlan::Tube& tube : plan.tubes)
    {
        for (size_t k = 0; k + 1 < tube.points.size(); ++k)
        {
            if (FromLine(at, {tube.points[k].x, tube.points[k].z}, {tube.points[k + 1].x, tube.points[k + 1].z}) < room + 2.4f)
            {
                return false;
            }
        }
    }
    for (const SitePlan::Fence& fence : plan.fences)
    {
        for (size_t k = 0; k + 1 < fence.line.size(); ++k)
        {
            if (FromLine(at, fence.line[k], fence.line[k + 1]) < room + 0.4f)
            {
                return false;
            }
        }
    }
    for (const glm::vec4& rect : plan.levelled)
    {
        if (at.x > rect.x - room && at.x < rect.z + room && at.y > rect.y - room && at.y < rect.w + room)
        {
            return false;
        }
    }
    for (const SitePlan::Cave& cave : plan.caves)
    {
        if (glm::distance(at, glm::vec2(cave.mouth.x, cave.mouth.z)) < room + 5.0f)
        {
            return false;
        }
    }
    return !plan.pad.Covers(plan.OnPad(at), room + 1.0f) && glm::distance(at, glm::vec2(plan.rampFoot.position.x, plan.rampFoot.position.z)) > room + 3.5f &&
           glm::distance(at, glm::vec2(plan.windsock.x, plan.windsock.z)) > room + 0.8f;
}

// Clear of every building, its own wall `skin` off
bool OffWalls(const SitePlan& plan, const glm::vec2& lo, const glm::vec2& hi, float skin)
{
    for (const FacilityLayout& building : plan.buildings)
    {
        const glm::vec2 origin{building.origin.x, building.origin.z};
        const glm::ivec2 a = glm::ivec2(glm::floor((lo - glm::vec2(skin) - origin) / FacilityLayout::kCell));
        const glm::ivec2 b = glm::ivec2(glm::floor((hi + glm::vec2(skin) - origin) / FacilityLayout::kCell));
        for (int x = std::max(a.x, 0); x <= std::min(b.x, building.width - 1); ++x)
        {
            for (int z = std::max(a.y, 0); z <= std::min(b.y, building.depth - 1); ++z)
            {
                if (building.Height(x, z) > 0)
                {
                    return false;
                }
            }
        }
    }
    return true;
}
} // namespace

std::vector<Outpost::Standing> SiteStanding::About(const SitePlan& plan, uint32_t seed)
{
    std::vector<Outpost::Standing> things;
    const std::vector<const Group*> groups = GroupsOf(plan.type);
    if (groups.empty() || plan.cavern.There() || plan.ShipDown() || plan.StationDown())
    {
        return things;
    }
    constexpr float kOff = 0.62f; // from the wall's line, clear of its cladding and what is fixed to it
    std::mt19937 random(seed * 2654435761u + 0x51A9Du);
    const auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.0f; };
    size_t next = random() % groups.size();
    for (const FacilityLayout& building : plan.buildings)
    {
        if (building.ruin.Has() || building.ground > 0 || building.origin.y > plan.origin.y + 0.3f)
        {
            continue;
        }
        const std::vector<FacilityMap::WindowSpan> windows = FacilityMap::WindowSpans(building);
        std::vector<FacilityLayout::OuterWall> walls;
        for (const FacilityLayout::OuterWall& wall : building.OuterWalls())
        {
            if (wall.low <= 0 && wall.high > 0 && building.outside.drifted[static_cast<size_t>(wall.side)] <= 0.0f && wall.to - wall.from >= 2)
            {
                walls.push_back(wall);
            }
        }
        if (walls.empty())
        {
            continue;
        }
        const int wanted = std::clamp(static_cast<int>(walls.size()) / 2 + static_cast<int>(random() % 2u), 2, 5);
        for (int group = 0, attempt = 0; group < wanted && attempt < 40; ++attempt)
        {
            const FacilityLayout::OuterWall& wall = walls[random() % walls.size()];
            const bool alongX = wall.side >= 2;
            const float outward = wall.side == 0 || wall.side == 2 ? -1.0f : 1.0f;
            const float base = alongX ? building.origin.x : building.origin.z;
            const float plane = (alongX ? building.origin.z : building.origin.x) + static_cast<float>(wall.line) * FacilityLayout::kCell;
            const float from = base + static_cast<float>(wall.from) * FacilityLayout::kCell + 0.9f;
            const float to = base + static_cast<float>(wall.to) * FacilityLayout::kCell - 0.9f;
            const Group& kinds = *groups[next % groups.size()];
            std::vector<Outpost::Standing> row;
            float along = glm::mix(from, to, unit() * 0.8f);
            for (const char* model : kinds)
            {
                const Extent extent = ExtentOf(model);
                const float half = std::max(-extent.lo.x, extent.hi.x);
                const float middle = along + half;
                const float turn = (unit() - 0.5f) * 0.14f;
                const float sway = half * std::abs(std::sin(turn));
                const float across = plane + outward * (kOff + extent.hi.z + sway);
                const float low = std::min(plane + outward * kOff, across + outward * (sway - extent.lo.z));
                const float high = std::max(plane + outward * kOff, across + outward * (sway - extent.lo.z));
                const glm::vec2 at = alongX ? glm::vec2(middle, across) : glm::vec2(across, middle);
                const glm::vec2 lo = alongX ? glm::vec2(middle - half, low) : glm::vec2(low, middle - half);
                const glm::vec2 hi = alongX ? glm::vec2(middle + half, high) : glm::vec2(high, middle + half);
                const float room = glm::length(hi - lo) * 0.5f;
                bool fits = middle + half < to && Open(plan, (lo + hi) * 0.5f, room) && OffWalls(plan, lo, hi, 0.5f);
                for (const FacilityLayout::Exit& exit : building.exits)
                {
                    const glm::vec3 door = FacilityMap::ExitOutside(building, exit, 1.5f);
                    fits = fits && glm::distance(at, glm::vec2(door.x, door.z)) > (exit.bay ? 6.5f : 3.4f) + room;
                }
                for (const FacilityMap::WindowSpan& window : windows)
                {
                    fits = fits && !(window.alongX == alongX && std::abs(window.plane - plane) < 0.5f && middle + half > window.a - 0.1f && middle - half < window.b + 0.1f &&
                                     building.origin.y + extent.hi.y > window.low - 0.05f && window.low < building.origin.y + FacilityLayout::kStorey);
                }
                if (fits)
                {
                    Outpost::Standing thing;
                    thing.name = model;
                    thing.at = {at.x, 0.0f, at.y};
                    // Its front away from the wall
                    const glm::vec2 front = alongX ? glm::vec2(0.0f, outward) : glm::vec2(outward, 0.0f);
                    thing.yaw = glm::degrees(std::atan2(-front.x, -front.y) + turn);
                    row.push_back(std::move(thing));
                }
                along = middle + half + 0.25f + 0.5f * unit();
            }
            const bool crowded = std::any_of(things.begin(), things.end(), [&](const Outpost::Standing& other)
                                             { return std::any_of(row.begin(), row.end(), [&](const Outpost::Standing& thing) { return glm::distance(thing.at, other.at) < 7.0f; }); });
            if (row.size() < 2 || crowded)
            {
                continue;
            }
            things.insert(things.end(), row.begin(), row.end());
            ++next;
            ++group;
        }
    }
    return things;
}

} // namespace pred
