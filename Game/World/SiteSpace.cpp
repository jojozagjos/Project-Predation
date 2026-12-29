// A site in space: a station, or a ship adrift (SitePlan::Hull)
#include "Game/World/SiteMap.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/LevelLights.h"
#include "Game/World/PropKit.h"
#include "Game/World/ShipMap.h"
#include "Game/World/Vehicles.h"

namespace pred
{
void SiteMap::BuildHull(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights)
{
    m_tag = "site";
    m_look.water = SiteTerrain::Water::None;
    m_terrain.Nothing(m_plan);
    // Nothing of a site on the ground before it
    m_waterMesh = MeshHandle{};
    m_windsock = Entity{};
    m_farScatter = Entity{};
    m_vents.clear();
    m_wreckSmoke.clear();
    m_wreckFires.clear();
    m_landmarks.clear();
    m_farLand.clear();
    m_farTrees.clear();
    m_farParts.clear();
    m_cavernOver.clear();
    m_signs.clear();
    m_standing.clear();
    m_oldSteps.clear();
    m_wildlife = Wildlife{};
    m_fauna = SiteFauna::Plan(m_plan, m_look.biome, m_look.signs, seed, m_look.fauna);
    m_signStrength = m_fauna.Any() ? std::clamp(0.45f + 0.55f * m_look.signs, 0.0f, 1.0f) : 0.0f;
    PRED_LOG_INFO(Gameplay, "Site fauna: {}", m_fauna.Describe());
    m_stilts.assign(m_plan.buildings.size(), 0.0f);
    if (lights != nullptr)
    {
        m_firstLight = lights->Count();
        m_hasLights = true;
    }
    const uint32_t ground = physics.NewOverlapGroup();
    if (m_plan.hull.ship != nullptr)
    {
        m_floods.emplace_back(-1, 0.0f);
        const AdriftPlan& ship = *m_plan.hull.ship;
        m_adrift.Build(scene, meshes, physics, lights, ship, m_plan.hull.at, m_plan.hull.turn, ground, SitePlan::Dead(seed), m_plan.buildings.front().lamps.front().circuit);
        m_placements = m_adrift.Placements();
        // What her crew left lying about
        const size_t left = std::min<size_t>(ship.clear.size(), 5u + seed % 4u);
        for (size_t k = 0; k < left; ++k)
        {
            const uint32_t pick = (seed * 2654435761u ^ static_cast<uint32_t>(k) * 40503u) >> 8;
            m_placements.items.push_back({pick % 100u < 45u ? "battery" : pick % 100u < 75u ? "flare" : "medkit", 1, m_plan.hull.at + ship.clear[k] + glm::vec3(0.0f, 0.03f, 0.0f)});
        }
        ++m_seatsMade;
        m_shuttle.Build(scene, meshes, &physics, Vehicles::Load("shuttle"), ShuttleHome(), ground, "site_shuttle_");
        PlaceShuttleLamp(scene, lights);
        m_built = true;
        PRED_LOG_INFO(Gameplay, "Site {}: a ship adrift, {}, {} rooms", seed, kShipKinds[ship.kind].id, ship.rooms.size());
        return;
    }
    for (size_t b = 0; b < m_plan.buildings.size(); ++b)
    {
        FacilityLayout& building = m_plan.buildings[b];
        building.outside.airlocks = true;
        building.outside.sealed = true;
        building.outside.canopies = false;
        m_floods.emplace_back(-1, 0.0f);
        std::future<std::shared_ptr<FacilityMap::Prepared>> drawing = LoadingThread([&building] { return FacilityMap::Prepare(building); });
        const std::shared_ptr<FacilityMap::Prepared> prepared = LoadingAwait(drawing);
        AddBuilding(b, building, Material::Diffuse(glm::vec3(0.1f), 1.0f), prepared, ground, scene, meshes, physics, lights);
    }
    ++m_seatsMade;
    if (lights != nullptr)
    {
        // Low rooms of pale panels, the light thrown about in them
        lights->Soften(m_firstLight, 0.14f);
    }

    // The dock: its deck, walls and roof, and nobody out of its mouth
    const glm::vec3 low = m_plan.hull.dockLow;
    const glm::vec3 high = m_plan.hull.dockHigh;
    const glm::vec3 middle = (low + high) * 0.5f;
    const glm::vec3 half = (high - low) * 0.5f;
    const auto wall = [&](const glm::vec3& at, const glm::vec3& size)
    { m_bodies.push_back(physics.CreateBox(size, Transform{at}, BodyMotion::Static)); };
    constexpr float kThick = 0.5f;
    wall({middle.x, low.y - kThick, middle.z}, {half.x + 1.0f, kThick, half.z + 1.0f});
    wall({middle.x, high.y + kThick, middle.z}, {half.x + 1.0f, kThick, half.z + 1.0f});
    wall({low.x - kThick, middle.y, middle.z}, {kThick, half.y, half.z + 1.0f});
    wall({high.x + kThick, middle.y, middle.z}, {kThick, half.y, half.z + 1.0f});
    wall({middle.x, middle.y, high.z + kThick}, {half.x + 1.0f, half.y, kThick});
    // Its back, either side of the way in and over it
    constexpr float kWay = 2.2f;
    constexpr float kWayHigh = 3.4f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float wide = (half.x - kWay) * 0.5f;
        wall({middle.x + side * (kWay + wide), middle.y, low.z - kThick}, {wide, half.y, kThick});
    }
    wall({middle.x, (low.y + kWayHigh + high.y) * 0.5f, low.z - kThick}, {kWay, (high.y - low.y - kWayHigh) * 0.5f, kThick});
    // The block across it the airlock is in, and the control room on that (stations.py)
    constexpr float kBlock = 3.05f;
    constexpr float kGap = 2.12f;
    for (const float side : {-1.0f, 1.0f})
    {
        const float wide = (half.x - kGap) * 0.5f;
        wall({middle.x + side * (kGap + wide), low.y + 2.4f, low.z + kBlock * 0.5f}, {wide, 2.4f, kBlock * 0.5f});
    }
    wall({middle.x, low.y + 4.05f, low.z + kBlock * 0.5f}, {kGap, 0.75f, kBlock * 0.5f});
    wall({middle.x, low.y + 6.6f, low.z + 1.95f}, {11.6f, 1.8f, 1.95f});

    // Its lamps, down its two sides, and the door across its mouth
    if (lights != nullptr)
    {
        // On a supply of its own, whatever else of it is dead
        constexpr int circuit = 4900;
        // Big ones under its roof, and a row down each wall
        for (int row = 0; row < 3; ++row)
        {
            const float z = low.z + (high.z - low.z) * (static_cast<float>(row) + 0.5f) / 3.0f;
            const auto bounded = [&](int lamp) { lights->Bound(lamp, low - glm::vec3(1.2f, 0.2f, 0.4f), high + glm::vec3(1.2f, 0.9f, 8.0f)); };
            for (const float x : {-8.5f, 8.5f})
            {
                bounded(lights->AddLamp({middle.x + x, high.y - 0.45f, z}, {0.0f, -1.0f, 0.0f}, {0.94f, 0.97f, 1.0f}, 230.0f, 30.0f, 95.0f, 150.0f, circuit));
            }
            for (const float side : {-1.0f, 1.0f})
            {
                bounded(lights->AddLamp({middle.x + side * (half.x - 0.9f), low.y + 3.2f, z}, {-side * 0.8f, -0.45f, 0.0f}, {1.0f, 0.86f, 0.66f}, 26.0f, 16.0f, 95.0f, 150.0f, circuit));
            }
        }
    }
    m_gate.Build(scene, meshes, "st_leaf", {middle.x, low.y, high.z}, 1.0f, 26.0f);

    m_shuttle.Build(scene, meshes, &physics, Vehicles::Load("shuttle"), ShuttleHome(), ground, "site_shuttle_");
    PlaceShuttleLamp(scene, lights);

    // What it is from outside, those of its pieces that stand round the rooms apart from the rest
    Transform where;
    where.position = m_plan.hull.at;
    m_hull.Build(scene, meshes, *m_plan.hull.station, where, !SitePlan::Dead(seed));
    m_hullShown = true;
    m_hull.Regardless(scene, true);
    m_built = true;
    PRED_LOG_INFO(Gameplay, "Site {}: in space, {}x{} cells on {} floors, its way in at {:.1f} {:.1f}", seed, m_plan.buildings.front().width, m_plan.buildings.front().depth,
                  m_plan.buildings.front().floors, m_plan.rampFoot.position.x, m_plan.rampFoot.position.z);
}

void SiteMap::SetGate(Scene& scene, float open)
{
    if (m_built && m_gate.Built())
    {
        m_gate.Set(scene, open);
    }
}

void SiteMap::LightHull(Scene& scene, bool lit)
{
    if (m_built && m_plan.InSpace() && m_plan.hull.ship == nullptr)
    {
        m_hull.Light(scene, lit);
    }
}

bool SiteMap::InHull(const glm::vec3& at) const
{
    if (!m_built || !m_plan.InSpace())
    {
        return false;
    }
    if (m_plan.hull.ship != nullptr)
    {
        return Indoors(at);
    }
    const glm::vec3& low = m_plan.hull.dockLow;
    const glm::vec3& high = m_plan.hull.dockHigh;
    return Indoors(at, 0.6f) || (glm::all(glm::greaterThan(at, low - 1.0f)) && glm::all(glm::lessThan(at, high + 1.0f)));
}

void SiteMap::ShowHull(Scene& scene, const glm::vec3& eye)
{
    if (!m_built || !m_plan.InSpace() || m_plan.hull.ship != nullptr)
    {
        return;
    }
    const bool whole = !InHull(eye);
    if (whole != m_hullShown)
    {
        m_hullShown = whole;
        m_hull.Show(scene, m_plan.hull.round, whole);
        m_hull.Regardless(scene, whole);
    }
}

std::vector<std::pair<glm::vec3, glm::vec3>> SiteMap::BehindHull() const
{
    if (!m_built || !m_plan.InSpace() || m_plan.hull.ship != nullptr || !m_hullShown)
    {
        return {};
    }
    glm::vec3 low;
    glm::vec3 high;
    Bounds(low, high);
    low.y = -1.0e6f;
    high.y = 1.0e6f;
    constexpr float kHub = StationPlan::kHubHalf;
    const StationPlan& station = *m_plan.hull.station;
    const glm::vec3 hub = m_plan.hull.at + station.hubs[static_cast<size_t>(station.front)].at;
    // Either side of the way in too, its wall as long as all the rooms'
    constexpr float kWay = 2.6f;
    const float dock = m_plan.hull.dockLow.z + 0.5f;
    return {{low, {high.x, high.y, hub.z + kHub}}, {low, {hub.x - kWay, high.y, dock}}, {{hub.x + kWay, low.y, low.z}, {high.x, high.y, dock}}};
}
} // namespace pred
