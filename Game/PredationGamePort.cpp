#include "Game/PredationGame.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Log.h"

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
    m_portGateAt = m_portGateWants = {};
    m_portOff = glm::vec3(1.0e9f);
    m_portLayout = layout;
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
}

void PredationGame::ClearPort()
{
    m_portRound.Clear(m_scene);
    m_portShell.Clear(m_scene, nullptr);
    for (HangarGate& gate : m_portGates)
    {
        gate.Clear(m_scene);
    }
    m_ship.MoveField(m_scene, glm::vec3(0.0f));
    m_portLayout.reset();
    m_portMade = false;
    m_portNear = 0.0f;
}
} // namespace pred
