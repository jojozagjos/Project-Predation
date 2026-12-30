#include "Game/PredationGame.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/StationPort.h"

#include <algorithm>
#include <memory>

namespace pred
{
namespace
{
constexpr float kLeaves = 18.0f; // seconds, falling behind
constexpr float kRolls = 4.5f;   // a gate, from one end of its way to the other
// Where the ship is from it before she is brought in, and once she is out (ship_dock and ship_undock in ship_flights.js)
constexpr glm::vec3 kWaits{267.6f, 168.4f, 846.8f};
constexpr glm::vec3 kGone{0.0f, 4.0f, -290.0f};
// Where it is come up to from: ahead, and to port of the bow
constexpr glm::vec3 kFrom{-0.22f, 0.05f, -1.0f};

// The middle of one of the airlock's doors, shut: 0 off the ship's hangar, 1 off the one beside it
glm::vec3 BayDoorAt(size_t door)
{
    const float x = door == 0 ? StationPort::kFront + 0.25f : StationPort::kFront + 0.75f + StationPort::kLockDeep;
    return ShipMap::ToWorld({x, KestrelStation::kSlabTop + StationPort::kLockHigh * 0.5f, StationPort::kLock});
}
} // namespace

void PredationGame::MakePort(const FieldLook& field)
{
    ClearPort();
    const std::shared_ptr<const Outpost::Layout> layout = Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth);
    const std::shared_ptr<const StationPlan> round = LoadingAside([&] { return std::make_shared<const StationPlan>(StationPort::Round(field.seed, *layout)); });
    Transform at;
    at.position = ShipSpec::kOrigin;
    m_portRound.Build(m_scene, m_app->GetMeshes(), *round, at, true);
    m_portRound.SeenFar(m_scene);
    LoadingRest();
    m_portShell.SetMerged(true);
    m_portShell.Build(m_scene, m_app->GetMeshes(), nullptr, std::make_shared<ModelAsset>(layout->shell), CinePose{ShipSpec::kOrigin}, 0, "station_shell_");
    m_portShell.SetFarVisible(m_scene);
    LoadingRest();
    for (size_t end = 0; end < m_portGates.size(); ++end)
    {
        const bool stern = end == 0;
        m_portGates[end].Build(m_scene, m_app->GetMeshes(), "st_leaf_tall",
                               ShipMap::ToWorld({0.0f, KestrelStation::kSlabTop, stern ? StationPort::kStern : StationPort::kBow}), stern ? 1.0f : -1.0f, StationPort::kMouth);
    }
    const float sill = KestrelStation::kSlabTop;
    m_bayGates[0].Build(m_scene, m_app->GetMeshes(), "st_leaf_tall", ShipMap::ToWorld({StationPort::kBeside, sill, StationPort::kStern}), 1.0f, StationPort::kMouth);
    m_bayGates[1].Build(m_scene, m_app->GetMeshes(), "st_leaf_tall", ShipMap::ToWorld({StationPort::kBeside, sill, StationPort::kBow}), -1.0f, StationPort::kMouth);
    const glm::vec3 half{0.08f, StationPort::kLockHigh * 0.5f + 0.05f, StationPort::kLockHalf + 0.1f};
    for (size_t i = 0; i < 2; ++i)
    {
        const Transform stands{BayDoorAt(i)};
        m_bayDoors[i] = m_scene.CreateMeshEntity("bay_door", stands, m_app->GetMeshes().Upload(Primitives::Box(half * 2.0f), "bay_door"), Material::Diffuse(glm::vec3(0.42f, 0.4f, 0.36f), 0.55f));
        m_bayLamps[i] = m_scene.CreateMeshEntity("bay_lamp", stands, m_app->GetMeshes().Upload(Primitives::Box({0.08f, 0.14f, 0.7f}), "bay_lamp"), Material::Diffuse(glm::vec3(0.05f), 0.4f));
        m_bayDoorBodies[i] = m_app->GetPhysics().CreateBox(half, stands, BodyMotion::Static);
    }
    m_bayDoorAt = {};
    m_bayAir = m_bayLockAir = 1.0f;
    m_portGateAt = m_portGateWants = {};
    m_portOff = glm::vec3(1.0e9f);
    m_portLayout = layout;
    m_outpostLife.Build(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), *layout, field.seed, false, ShipSpec::kOrigin, [](float, float) { return 0.0f; }, [](float, float) { return false; });
    m_portMade = true;
    PRED_LOG_INFO(Gameplay, "Station {} made: {} pieces round it", field.seed, round->pieces.size());
}

void PredationGame::PortGate(const std::string& what)
{
    const size_t end = what.starts_with("bow") ? 1 : 0;
    if (what.ends_with("ajar"))
    {
        m_portGateAt[end] = m_portGateWants[end] = 1.0f;
        return;
    }
    m_portGateWants[end] = what.ends_with("open") ? 1.0f : 0.0f;
}

void PredationGame::UpdatePort(float dt, bool landed, bool coming)
{
    if (!m_portMade)
    {
        m_portNear = 0.0f;
        return;
    }
    if (landed)
    {
        m_portNear = 1.0f;
        m_portLeft = true;
    }
    else if (coming)
    {
        m_portLeft = m_portLeft && m_portNear > 0.0f && Travel::SecondsToOver(m_campaign) <= 0.0f;
        m_portNear = std::max(m_portLeft ? 0.0f : m_portNear, 1.0f - std::clamp(Travel::SecondsToOver(m_campaign) / kPortApproach, 0.0f, 1.0f));
    }
    else
    {
        m_portNear = std::max(m_portNear - dt / kLeaves, 0.0f);
        m_portLeft = m_portLeft && m_portNear > 0.0f;
    }
    if (!GroundCinematic())
    {
        m_portGateWants = {};
    }
    for (size_t end = 0; end < m_portGates.size(); ++end)
    {
        const float wants = m_portGateWants[end];
        m_portGateAt[end] = wants > m_portGateAt[end] ? std::min(m_portGateAt[end] + dt / kRolls, wants) : std::max(m_portGateAt[end] - dt / kRolls, wants);
    }
    // The outside of it seen all the way in, what is inside only once it is come to
    if (m_outpostHeld || m_outpostWork.Running())
    {
        m_portRound.SetHeld(m_scene, false);
        m_portShell.SetHeld(m_scene, false);
        m_ship.SetFieldHeld(m_scene, false);
        for (HangarGate& gate : m_portGates)
        {
            gate.SetHeld(m_scene, false);
        }
        for (HangarGate& gate : m_bayGates)
        {
            gate.SetHeld(m_scene, false);
        }
    }
    const float left = 1.0f - m_portNear;
    const glm::vec3 off = landed       ? glm::vec3(0.0f)
                          : m_portLeft ? -kGone + glm::vec3(0.0f, -0.04f, 1.0f) * (left * 40.0f * kLeaves + left * left * left * 9000.0f)
                                       : -kWaits + kFrom * (left * left * left * 9000.0f);
    if (off != m_portOff)
    {
        m_portOff = off;
        Transform at;
        at.position = ShipSpec::kOrigin + off;
        m_portRound.Move(m_scene, at);
        m_portShell.Show(m_scene, CinePose{at.position});
    }
    m_ship.MoveField(m_scene, off);
    m_portShell.SetHidden(m_scene, landed && StationPort::Inside(*m_portLayout, m_renderEye - ShipSpec::kOrigin));
    for (size_t end = 0; end < m_portGates.size(); ++end)
    {
        m_portGates[end].Set(m_scene, glm::smoothstep(0.0f, 1.0f, m_portGateAt[end]), off);
    }
    UpdateBay(dt, off, landed);
}

void PredationGame::UpdateBay(float dt, const glm::vec3& off, bool landed)
{
    const OutpostLife::Bay bay = landed ? m_outpostLife.BayNow() : OutpostLife::Bay{};
    m_bayAir = bay.air;
    m_bayGates[0].Set(m_scene, bay.stern, off);
    m_bayGates[1].Set(m_scene, bay.bow, off);
    // Who is at each of its doors, or between them
    std::array<bool, 2> waits{};
    bool within = false;
    const auto look = [&](const glm::vec3& world)
    {
        const glm::vec3 at = world - ShipMap::ToWorld({StationPort::kFront + 0.5f, KestrelStation::kSlabTop, StationPort::kLock});
        if (!landed || std::abs(at.z) > 1.9f || at.y < -1.0f || at.y > 3.0f)
        {
            return;
        }
        within = within || (at.x > -0.3f && at.x < StationPort::kLockDeep + 0.3f);
        waits[0] = waits[0] || (at.x > -2.8f && at.x <= -0.3f);
        waits[1] = waits[1] || (at.x >= StationPort::kLockDeep + 0.3f && at.x < StationPort::kLockDeep + 3.3f);
    };
    look(m_player.State().position);
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        look(avatar->drawn);
    }
    // Whoever is between them goes on to the other one, and it stays open until they are out
    for (size_t i = 0; i < 2 && !within; ++i)
    {
        if (m_bayDoorAt[i] > 0.0f)
        {
            m_bayDoorLast = static_cast<int>(i);
        }
    }
    int wants = -1;
    if (within)
    {
        wants = 1 - m_bayDoorLast;
    }
    else if (waits[0] || waits[1])
    {
        wants = waits[static_cast<size_t>(m_bayDoorLast)] ? m_bayDoorLast : 1 - m_bayDoorLast;
    }
    // Somebody on the way in or out keeps the door they came by until they are clear of it
    const glm::vec3 mine = m_player.State().position;
    for (size_t i = 0; i < 2; ++i)
    {
        const auto stood = [&](const glm::vec3& at) { return std::abs(at.x - BayDoorAt(i).x) < 0.75f && std::abs(at.z - BayDoorAt(i).z) < 1.6f && std::abs(at.y - BayDoorAt(i).y) < 2.5f; };
        bool blocked = stood(mine);
        for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
        {
            blocked = blocked || stood(avatar->drawn);
        }
        if (blocked && m_bayDoorAt[i] > 0.0f)
        {
            wants = static_cast<int>(i);
        }
    }
    const bool shut = m_bayDoorAt[0] <= 0.0f && m_bayDoorAt[1] <= 0.0f;
    // Pumped to match the side it opens on, with both shut
    const float beyond = wants == 1 ? m_bayAir : 1.0f;
    if (wants >= 0 && shut)
    {
        m_bayLockAir += std::clamp(beyond - m_bayLockAir, -dt / 2.5f, dt / 2.5f);
    }
    for (size_t i = 0; i < 2; ++i)
    {
        const bool open = wants == static_cast<int>(i) && m_bayDoorAt[1 - i] <= 0.0f && std::abs(m_bayLockAir - beyond) < 0.05f;
        const float before = m_bayDoorAt[i];
        m_bayDoorAt[i] = std::clamp(before + (open ? dt : -dt) / 0.9f, 0.0f, 1.0f);
        if (open && before <= 0.0f)
        {
            PlayNamed("World/airlock_open", BayDoorAt(i), 0.7f, 1.0f, false);
        }
        else if (!open && before >= 1.0f)
        {
            PlayNamed("World/airlock_shut", BayDoorAt(i), 0.7f, 1.0f, false);
        }
        Transform at{BayDoorAt(i)};
        at.position.y += glm::smoothstep(0.0f, 1.0f, m_bayDoorAt[i]) * StationPort::kLockHigh;
        if (m_bayDoorAt[i] != before)
        {
            m_app->GetPhysics().SetTransform(m_bayDoorBodies[i], at);
        }
        at.position += off;
        if (Transform* drawn = m_scene.GetTransform(m_bayDoors[i]))
        {
            *drawn = at;
        }
        // Green with air on the far side of it, red with none
        if (Transform* drawn = m_scene.GetTransform(m_bayLamps[i]))
        {
            drawn->position = BayDoorAt(i) + off + glm::vec3(i == 0 ? -0.32f : 0.32f, StationPort::kLockHigh * 0.5f + 0.36f, 0.0f);
        }
        if (MeshRenderer* lamp = m_scene.GetMeshRenderer(m_bayLamps[i]))
        {
            lamp->material.emissive = m_bayAir > 0.95f ? glm::vec3(0.25f, 1.6f, 0.6f) : glm::vec3(2.0f, 0.22f, 0.12f);
        }
    }
}

void PredationGame::ClearPort()
{
    for (size_t i = 0; i < 2; ++i)
    {
        m_bayGates[i].Clear(m_scene);
        if (m_portMade)
        {
            m_scene.Destroy(m_bayDoors[i]);
            m_scene.Destroy(m_bayLamps[i]);
            m_app->GetPhysics().DestroyBody(m_bayDoorBodies[i]);
        }
        m_bayDoors[i] = m_bayLamps[i] = Entity{};
        m_bayDoorBodies[i] = BodyHandle{};
    }
    m_portRound.Clear(m_scene);
    m_portShell.Clear(m_scene, nullptr);
    for (HangarGate& gate : m_portGates)
    {
        gate.Clear(m_scene);
    }
    m_ship.MoveField(m_scene, glm::vec3(0.0f));
    if (m_portMade)
    {
        m_outpostLife.Clear(m_scene, m_app->GetPhysics());
    }
    m_portLayout.reset();
    m_portMade = false;
    m_portNear = 0.0f;
}
} // namespace pred
