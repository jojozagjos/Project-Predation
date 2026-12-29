// A ship or part of a station come down on the land (SitePlan::ShipDown, StationDown)
#include "Game/World/SiteMap.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/HullTear.h"
#include "Game/World/LevelLights.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/PropKit.h"
#include "Game/World/ShipMap.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <limits>
#include <map>

namespace pred
{
namespace
{
uint32_t RollOf(uint16_t seed, uint32_t k)
{
    uint32_t x = (static_cast<uint32_t>(seed) + 1u) * 2654435761u ^ k * 40503u;
    x ^= x >> 13;
    return (x * 2246822519u) >> 9;
}

std::vector<const SitePlan::Block*> DebrisOf(const SitePlan& plan)
{
    std::vector<const SitePlan::Block*> lying;
    for (const SitePlan::Block& block : plan.blocks)
    {
        if (block.kind == SitePlan::BlockKind::Debris)
        {
            lying.push_back(&block);
        }
    }
    return lying;
}

// Which whole piece of a station a block of debris is, or null for a torn plate
const SitePlan::FallenPiece* FallenOf(const SitePlan& plan, const SitePlan::Block& block)
{
    if (!plan.StationDown())
    {
        return nullptr;
    }
    const auto found = std::find_if(std::begin(SitePlan::kFallenOff), std::end(SitePlan::kFallenOff), [&](const SitePlan::FallenPiece& piece) { return piece.size == block.size; });
    return found != std::end(SitePlan::kFallenOff) ? &*found : nullptr;
}

// Where the hull itself burnt, for its soot
std::vector<glm::vec4> SootFrom(const SitePlan& plan)
{
    std::vector<glm::vec4> from{{plan.hull.dockLow + glm::vec3(0.0f, 1.6f, 0.0f), 7.0f}};
    if (plan.furrow.There())
    {
        from.push_back({plan.furrow.from.x, plan.hull.at.y + 1.0f, plan.furrow.from.y, 13.0f});
    }
    return from;
}
} // namespace

void SiteMap::LayDebris(uint16_t seed, const std::vector<MeshData>& pieces, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, uint32_t ground)
{
    const auto roll = [&](uint32_t k) { return RollOf(seed, k); };
    const std::vector<const SitePlan::Block*> lying = DebrisOf(m_plan);
    MapBuilder builder(scene, meshes, &physics, m_tag + "_wreck_");
    builder.Track(&m_entities, &m_bodies, &m_meshHandles);
    builder.SetStructure(ground);
    builder.BeginBatching(24.0f, true);
    const Material skin = Material::Diffuse(glm::vec3(1.0f), 0.55f);
    for (size_t k = 0; k < pieces.size(); ++k)
    {
        if (pieces[k].indices.empty())
        {
            continue;
        }
        const SitePlan::Block& block = *lying[k];
        const SitePlan::FallenPiece* whole = FallenOf(m_plan, block);
        const bool snapped = whole != nullptr && whole->broken > 0.0f;
        Transform lies;
        lies.rotation = snapped ? glm::angleAxis(block.yaw * 2.0f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-std::abs(block.tip) * 0.62f, glm::vec3(1.0f, 0.0f, 0.0f)) *
                                      glm::angleAxis((block.tip > 0.0f ? 0.45f : -0.45f), glm::vec3(0.0f, 0.0f, 1.0f))
                                : glm::angleAxis(block.yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(block.tip * 0.8f + (roll(static_cast<uint32_t>(k) + 60u) % 3u == 0u ? glm::pi<float>() : 0.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        lies.position = {block.centre.x, 0.0f, block.centre.z};
        // Down till the most of it that is under the ground is a little of how high it stands
        float lowest = std::numeric_limits<float>::max();
        float highest = std::numeric_limits<float>::lowest();
        for (const MeshVertex& vertex : pieces[k].vertices)
        {
            const glm::vec3 at = lies.position + lies.rotation * vertex.position;
            const float over = at.y - m_terrain.Height(at.x, at.z);
            lowest = std::min(lowest, over);
            highest = std::max(highest, over);
        }
        // One snapped off dug its whole end in
        lies.position.y = -lowest - 0.05f - (snapped ? 0.3f : 0.22f) * (highest - lowest);
        builder.AddMesh("wreck_skin", lies, pieces[k], skin);
    }
    // Scraps of it all about, thickest along the furrow and by the hull
    std::vector<size_t> plates;
    for (size_t k = 0; k < pieces.size(); ++k)
    {
        if (!pieces[k].indices.empty() && FallenOf(m_plan, *lying[k]) == nullptr)
        {
            plates.push_back(k);
        }
    }
    const SitePlan::Furrow& furrow = m_plan.furrow;
    if (plates.empty() || !furrow.There())
    {
        return;
    }
    const auto unit = [&](uint32_t k) { return static_cast<float>(roll(k) % 10000u) / 10000.0f; };
    const glm::vec2 way = furrow.to - furrow.from;
    const glm::vec2 side = glm::normalize(glm::vec2(way.y, -way.x));
    const glm::vec2 landing{m_plan.landing.x, m_plan.landing.z};
    constexpr uint32_t kScraps = 90;
    for (uint32_t k = 0; k < kScraps; ++k)
    {
        const uint32_t own = 700u + k * 8u;
        const float along = unit(own) * unit(own + 1u) * 1.35f - 0.28f;
        const float off = (unit(own + 2u) - 0.5f) * 2.0f;
        const glm::vec2 at = furrow.from + way * along + side * (off * std::abs(off) * 24.0f);
        if (m_plan.OnBuilding(at, m_plan.StationDown() ? 3.5f : 0.5f, true) || (m_plan.ShipDown() && m_plan.hull.Over(at, 0.8f)) || glm::distance(at, landing) < 16.0f ||
            glm::distance(at, glm::vec2(m_plan.hull.dockLow.x, m_plan.hull.dockLow.z)) < 2.6f || !m_terrain.OnField(at.x, at.y))
        {
            continue;
        }
        const size_t which = plates[static_cast<size_t>(roll(own + 3u)) % plates.size()];
        const SitePlan::Block& block = *lying[which];
        const float size = (0.25f + 0.85f * unit(own + 4u) * unit(own + 5u)) / std::max(block.size.x, block.size.z);
        const glm::vec3 slope = m_terrain.Normal(at.x, at.y);
        Transform lies;
        lies.scale = glm::vec3(size, size * 2.0f, size);
        lies.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), slope) * glm::angleAxis(unit(own + 6u) * 6.2831853f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                        glm::angleAxis((unit(own + 7u) - 0.5f) * 0.9f, glm::vec3(1.0f, 0.0f, 0.0f));
        lies.position = {at.x, m_terrain.Height(at.x, at.y) + 0.03f, at.y};
        builder.AddMesh("wreck_scrap", lies, pieces[which], skin, false);
    }
}

// Bits of it on the deck just inside where it is torn open
void SiteMap::LayScraps(uint16_t seed, const std::vector<MeshData>& pieces, const glm::vec3& way, const glm::vec3& inward, const glm::vec3& up, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics)
{
    const std::vector<const SitePlan::Block*> lying = DebrisOf(m_plan);
    std::vector<size_t> plates;
    for (size_t k = 0; k < pieces.size(); ++k)
    {
        if (!pieces[k].indices.empty() && FallenOf(m_plan, *lying[k]) == nullptr)
        {
            plates.push_back(k);
        }
    }
    if (plates.empty())
    {
        return;
    }
    MapBuilder builder(scene, meshes, &physics, m_tag + "_scraps_");
    builder.Track(&m_entities, &m_bodies, &m_meshHandles);
    const auto unit = [&](uint32_t k) { return static_cast<float>(RollOf(seed, 2000u + k) % 10000u) / 10000.0f; };
    const glm::vec3 side = glm::normalize(glm::cross(up, inward));
    const Material skin = Material::Diffuse(glm::vec3(0.6f), 0.6f);
    for (uint32_t k = 0; k < 16u; ++k)
    {
        const uint32_t own = k * 8u;
        const size_t which = plates[RollOf(seed, 2000u + own) % plates.size()];
        const SitePlan::Block& block = *lying[which];
        const float size = 0.1f + 0.32f * unit(own + 1u) * unit(own + 2u);
        const float scale = size / std::max(block.size.x, block.size.z);
        Transform lies;
        lies.scale = glm::vec3(scale, scale * 2.0f, scale);
        lies.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), up) * glm::angleAxis(unit(own + 3u) * 6.2831853f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                        glm::angleAxis((unit(own + 4u) - 0.5f) * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
        // Its lowest corner on the deck
        float low = 1.0e9f;
        for (const MeshVertex& vertex : pieces[which].vertices)
        {
            low = std::min(low, glm::dot(lies.rotation * (vertex.position * lies.scale), up));
        }
        lies.position = way + inward * (0.2f + 2.4f * unit(own + 5u) * unit(own + 5u)) + side * (2.0f * unit(own + 6u) - 1.0f) + up * (0.016f - low);
        builder.AddMesh("wreck_scrap", lies, pieces[which], skin, false);
    }
}

// What of it is still burning, where there is air for it to
void SiteMap::SetAlight(uint16_t seed)
{
    m_wreckSmoke.clear();
    m_wreckFires.clear();
    if (m_look.airless || m_terrain.Submerged() || m_plan.burns.empty())
    {
        return;
    }
    const auto unit = [&](uint32_t k) { return static_cast<float>(RollOf(seed, k) % 10000u) / 10000.0f; };
    uint32_t next = 400u;
    for (const SitePlan::Burn& burn : m_plan.burns)
    {
        if (!burn.smokes || m_terrain.WaterDepth(burn.at.x, burn.at.y) > -0.1f)
        {
            continue;
        }
        const glm::vec3 at{burn.at.x, m_terrain.Height(burn.at.x, burn.at.y), burn.at.y};
        m_wreckSmoke.push_back({at, 1.1f + 0.12f * std::min(burn.radius, 12.0f)});
        const uint32_t fires = 1u + RollOf(seed, next++) % 3u;
        for (uint32_t k = 0; k < fires; ++k)
        {
            const float round = unit(next++) * 6.2831853f;
            const glm::vec2 on = burn.at + glm::vec2(std::cos(round), std::sin(round)) * (burn.radius * (0.15f + 0.45f * unit(next++)));
            m_wreckFires.push_back({on.x, m_terrain.Height(on.x, on.y), on.y});
        }
    }
}

namespace
{
// All the room there is inside a building, as holes to cut from whatever runs through it
std::vector<HullTear> RoomInside(const FacilityLayout& layout)
{
    const auto in = [&](int x, int z)
    {
        const FacilityLayout::Cell cell = layout.At(layout.ground, x, z);
        return cell != FacilityLayout::Cell::Outside && cell != FacilityLayout::Cell::Solid;
    };
    std::vector<bool> taken(static_cast<size_t>(layout.width * layout.depth), false);
    const auto free = [&](int x, int z) { return in(x, z) && !taken[static_cast<size_t>(z * layout.width + x)]; };
    std::vector<HullTear> holes;
    for (int z = 0; z < layout.depth; ++z)
    {
        for (int x = 0; x < layout.width; ++x)
        {
            if (!free(x, z))
            {
                continue;
            }
            int wide = 1;
            while (x + wide < layout.width && free(x + wide, z))
            {
                ++wide;
            }
            int deep = 1;
            const auto row = [&](int at)
            {
                for (int k = 0; k < wide; ++k)
                {
                    if (!free(x + k, at))
                    {
                        return false;
                    }
                }
                return true;
            };
            while (z + deep < layout.depth && row(z + deep))
            {
                ++deep;
            }
            for (int k = 0; k < wide * deep; ++k)
            {
                taken[static_cast<size_t>((z + k / wide) * layout.width + x + k % wide)] = true;
            }
            const float low = layout.GroundLevel() - 0.02f;
            const float high = layout.origin.y + static_cast<float>(layout.floors - 1) * FacilityLayout::kStorey + FacilityLayout::kClearHeight + 0.05f;
            const glm::vec2 half{static_cast<float>(wide) * FacilityLayout::kCell * 0.5f, (high - low) * 0.5f};
            HullTear hole;
            hole.at = {layout.origin.x + (static_cast<float>(x) + static_cast<float>(wide) * 0.5f) * FacilityLayout::kCell, (low + high) * 0.5f, layout.origin.z + static_cast<float>(z) * FacilityLayout::kCell};
            hole.edge = {{-half.x, -half.y}, {half.x, -half.y}, half, {-half.x, half.y}};
            hole.from = 0.0f;
            hole.to = static_cast<float>(deep) * FacilityLayout::kCell;
            holes.push_back(std::move(hole));
        }
    }
    return holes;
}
} // namespace

void SiteMap::BuildStationWreck(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, uint32_t ground)
{
    using Kind = FacilityMap::Piece::Kind;
    const SitePlan::Hull& hull = m_plan.hull;
    const FacilityLayout& inside = m_plan.buildings.front();
    constexpr float kPlate = 0.17f; // its paint without its texture
    // The hole through the rooms' own wall, and the wider one in the skin past it
    const HullTear wall = FacilityMap::TornWay(inside, inside.exits.front());
    HullTear tear = wall;
    tear.edge = HullTear::Ragged({2.05f, 1.72f}, wall.at.y - inside.GroundLevel() - 0.012f, 34, 0.24f, inside.seed);
    // Its skin is in the wall's own thickness in places
    tear.from = -0.3f;
    tear.to = 3.0f;
    constexpr float kBuckled = 0.42f;

    const uint32_t paint = glm::packUnorm4x8(glm::vec4(glm::vec3(FacilityMap::PartMaterial(Kind::Enamel).baseColor) * kPlate, 1.0f));

    // Each kind of plating in one, nothing on it lit
    std::map<Kind, MeshData> skins;
    MeshData skin;
    std::vector<float> reach;
    MeshData gashes;
    MeshData bent;
    LoadingAside([&]
    {
        MeshData front;
        const std::vector<HullTear> rooms = RoomInside(inside);
        for (size_t k = 0; k < hull.station->pieces.size(); ++k)
        {
            const StationPlan::Piece& piece = hull.station->pieces[k];
            const glm::mat4 where = glm::scale(glm::translate(glm::mat4(1.0f), hull.at + piece.at) * glm::mat4_cast(piece.turn), piece.scale);
            AABB size;
            for (const PropKit::Part& part : PropKit::Find(piece.model))
            {
                const AABB one = part.mesh.ComputeBounds();
                size.Expand(one.min);
                size.Expand(one.max);
            }
            const glm::vec3 half = glm::max((size.max - size.min) * 0.5f, glm::vec3(0.5f));
            for (const PropKit::Part& part : PropKit::Find(piece.model))
            {
                const Kind kind = part.kind == Kind::LitLetters || part.kind == Kind::Beacon ? Kind::Glazing : part.kind;
                MeshData stands;
                stands.Append(part.mesh, where);
                Crumple(stands, hull.at + piece.at, half * piece.scale, piece.turn, kBuckled, glm::vec4(tear.at, 2.6f), seed);
                for (const HullTear& hole : rooms)
                {
                    if (hole.Touches(stands.ComputeBounds()))
                    {
                        stands = hole.Without(stands, glm::mat4(1.0f));
                    }
                }
                if (k == 0)
                {
                    front.Append(stands, glm::mat4(1.0f));
                    stands = tear.Without(stands, glm::mat4(1.0f));
                }
                skins[kind].Append(stands, glm::mat4(1.0f));
            }
        }
        reach = tear.Reach(front, 0.65f);
        const std::vector<glm::vec4> fires = SootFrom(m_plan);
        // Torn open in other places too, through its skin alone
        const auto unit = [&](uint32_t k) { return static_cast<float>(RollOf(seed, k) % 10000u) / 10000.0f; };
        MeshData all;
        for (const auto& [kind, mesh] : skins)
        {
            all.Append(mesh, glm::mat4(1.0f));
        }
        std::vector<glm::vec3> gashed{tear.at};
        const std::vector<FacilityLayout::OuterWall> walls = inside.OuterWalls();
        for (uint32_t k = 0; k < 40u && gashed.size() < 6 && !walls.empty(); ++k)
        {
            const uint32_t own = 900u + k * 8u;
            const FacilityLayout::OuterWall& on = walls[RollOf(seed, own) % walls.size()];
            const float line = static_cast<float>(on.line) * FacilityLayout::kCell;
            const float beside = glm::mix(static_cast<float>(on.from), static_cast<float>(on.to), unit(own + 1u)) * FacilityLayout::kCell;
            HullTear gash;
            gash.out = on.side < 2 ? glm::vec3(on.side == 0 ? -1.0f : 1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, on.side == 2 ? -1.0f : 1.0f);
            gash.along = glm::cross(gash.up, gash.out);
            gash.at = inside.origin + (on.side < 2 ? glm::vec3(line, 0.0f, beside) : glm::vec3(beside, 0.0f, line)) + gash.out * 0.35f;
            gash.at.y = inside.GroundLevel() + 1.2f + 1.5f * unit(own + 2u);
            gash.to = 6.0f;
            const glm::vec2 wide{0.9f + 1.3f * unit(own + 3u), 0.45f + 0.65f * unit(own + 4u)};
            gash.edge = HullTear::Ragged(wide, wide.y + 1.0f, 26, 0.4f, seed + own);
            if (std::any_of(gashed.begin(), gashed.end(), [&](const glm::vec3& other) { return glm::distance(other, gash.at) < 6.5f; }))
            {
                continue;
            }
            const std::vector<float> skinAt = gash.Fit(all);
            if (skinAt.empty())
            {
                continue;
            }
            for (auto& [kind, mesh] : skins)
            {
                mesh = gash.Without(mesh, glm::mat4(1.0f));
            }
            gashes.Append(gash.Pit(skinAt, 0.3f, seed + own), glm::mat4(1.0f));
            bent.Append(gash.Shards(skinAt, 0.6f, paint, seed + own), glm::mat4(1.0f));
            gashed.push_back(gash.at);
        }
        for (auto& [kind, mesh] : skins)
        {
            Soot(mesh, glm::mat4(1.0f), fires);
        }
        for (const auto& [kind, mesh] : skins)
        {
            if (kind == Kind::Glazing)
            {
                continue;
            }
            const auto base = skin.vertices.size();
            skin.Append(mesh, glm::mat4(1.0f));
            const uint32_t colour = glm::packUnorm4x8(glm::vec4(glm::vec3(FacilityMap::PartMaterial(kind).baseColor) * kPlate, 1.0f));
            for (size_t v = base; v < skin.vertices.size(); ++v)
            {
                skin.vertices[v].color = colour;
            }
        }
        return 0;
    });
    MapBuilder builder(scene, meshes, &physics, m_tag + "_station_");
    builder.Track(&m_entities, &m_bodies, &m_meshHandles);
    builder.SetStructure(ground);
    for (const auto& [kind, mesh] : skins)
    {
        builder.AddMesh("wreck_station", Transform{}, mesh, FacilityMap::PartMaterial(kind), kind != Kind::Glazing);
    }
    // Its own colours in all of these
    const Material scorched = Material::Diffuse(glm::vec3(1.0f), 0.75f);
    const float near = -(FacilitySpec::kShellThickness + FacilitySpec::kCladding);
    builder.AddMesh("wreck_tear", Transform{}, tear.Throat(wall.edge, near, 0.0f, reach, seed), scorched);
    builder.AddMesh("wreck_loose", Transform{}, tear.Loose(wall.edge, near, 0.0f, reach, seed), scorched, false);
    bent.Append(tear.Shards(reach, 0.9f, paint, seed + 3u), glm::mat4(1.0f));
    builder.AddMesh("wreck_gash", Transform{}, gashes, scorched, false);
    builder.AddMesh("wreck_bent", Transform{}, bent, Material::Diffuse(glm::vec3(1.0f), 0.55f), false);
    LoadingRest();

    // What came off it: some of it whole or snapped in two, the rest torn plates
    const std::vector<const SitePlan::Block*> lying = DebrisOf(m_plan);
    std::vector<float> across;
    for (const SitePlan::Block* block : lying)
    {
        if (FallenOf(m_plan, *block) == nullptr)
        {
            across.push_back(std::max(block->size.x, block->size.z));
        }
    }
    const std::vector<MeshData> pieces = LoadingAside([&]
    {
        std::vector<MeshData> plates = TornOff(skin, across, seed);
        std::vector<MeshData> made;
        size_t next = 0;
        for (const SitePlan::Block* block : lying)
        {
            const SitePlan::FallenPiece* fallen = FallenOf(m_plan, *block);
            if (fallen == nullptr)
            {
                made.push_back(std::move(plates[next++]));
                continue;
            }
            MeshData whole;
            for (const PropKit::Part& part : PropKit::Find(fallen->model))
            {
                const size_t base = whole.vertices.size();
                whole.Append(part.mesh, glm::mat4(1.0f));
                const uint32_t colour = glm::packUnorm4x8(glm::vec4(glm::vec3(FacilityMap::PartMaterial(part.kind).baseColor) * kPlate, 1.0f));
                for (size_t v = base; v < whole.vertices.size(); ++v)
                {
                    whole.vertices[v].color = colour;
                }
            }
            whole = fallen->broken > 0.0f ? BrokenOff(whole, fallen->broken, seed + static_cast<uint32_t>(made.size())) : whole;
            const AABB box = whole.ComputeBounds();
            for (MeshVertex& vertex : whole.vertices)
            {
                vertex.position -= (box.min + box.max) * 0.5f;
            }
            made.push_back(std::move(whole));
        }
        return made;
    });
    LayDebris(seed, pieces, scene, meshes, physics, ground);
    LayScraps(seed, pieces, {hull.dockLow.x, inside.GroundLevel(), hull.dockLow.z}, -tear.out, tear.up, scene, meshes, physics);
    PRED_LOG_INFO(Gameplay, "Site: part of a station come down, {} pieces of it, {}x{} cells, torn open at {:.1f} {:.1f} {:.1f}, {} pieces off it", hull.station->pieces.size(), inside.width,
                  inside.depth, hull.dockLow.x, hull.dockLow.y, hull.dockLow.z, pieces.size());
}

void SiteMap::BuildWreck(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, uint32_t ground)
{
    const SitePlan::Hull& hull = m_plan.hull;
    const AdriftPlan& ship = *hull.ship;
    m_adrift.Build(scene, meshes, physics, lights, ship, hull.at, hull.turn, ground, true, m_plan.buildings.front().lamps.front().circuit, SootFrom(m_plan));
    const auto roll = [&](uint32_t k) { return RollOf(seed, k); };
    WorldObjects::Placements& things = m_placements;
    const WorldObjects::Placements& aboard = m_adrift.Placements();
    things.lockers.insert(things.lockers.end(), aboard.lockers.begin(), aboard.lockers.end());
    things.ammoCrates.insert(things.ammoCrates.end(), aboard.ammoCrates.begin(), aboard.ammoCrates.end());
    // Some of them gone through already
    const bool picked = ship.condition == AdriftPlan::Condition::PickedOver;
    const size_t left = std::min<size_t>(ship.clear.size(), picked ? 1u + roll(1u) % 2u : 4u + roll(1u) % 4u);
    for (size_t k = 0; k < left; ++k)
    {
        const uint32_t pick = roll(static_cast<uint32_t>(k) + 7u) % 100u;
        things.items.push_back({pick < 45u ? "battery" : pick < 75u ? "flare" : "medkit", 1, hull.World(ship.clear[ship.clear.size() - 1u - k]) + glm::vec3(0.0f, 0.03f, 0.0f)});
    }

    // What came off her on the way down
    std::vector<float> across;
    for (const SitePlan::Block* block : DebrisOf(m_plan))
    {
        across.push_back(std::max(block->size.x, block->size.z));
    }
    const std::vector<MeshData> pieces = LoadingAside([&] { return ship.Torn(across, seed); });
    LayDebris(seed, pieces, scene, meshes, physics, ground);
    LayScraps(seed, pieces, hull.dockLow, hull.turn * glm::vec3(-ship.breach.side, 0.0f, 0.0f), hull.turn * glm::vec3(0.0f, 1.0f, 0.0f), scene, meshes, physics);
    PRED_LOG_INFO(Gameplay, "Site: a ship come down, {}, her middle at {:.0f} {:.1f} {:.0f}, torn open at {:.1f} {:.1f} {:.1f}, {} pieces off her", kShipKinds[ship.kind].id, hull.at.x,
                  hull.at.y, hull.at.z, hull.dockLow.x, hull.dockLow.y, hull.dockLow.z, pieces.size());
}
} // namespace pred
