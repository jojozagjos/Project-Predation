// The shuttles' back doors. At the back of each shuttle is a small airlock: the ramp, hinged at its foot, its outer door, and a
// sliding door in the bulkhead between it and the cabin its inner one. They are worked by hand -- a control in the airlock, one
// outside by the ramp, one in the cabin by the inner door (you, 2026-12-07) -- and never stand open together: shutting, the ramp
// swings up, the airlock is sealed (pumped up where the air outside is not breathable) and the inner door slides open; opening,
// the other way round. A shuttle does not fly until its ramp is up and the airlock sealed.
//
// Which way each is wanted is the host's, told everybody (WorldEventKind::ShuttleDoors); every machine moves them there alike,
// and none shuts on anybody standing in its way.

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace pred
{
namespace
{

// How long each stretch takes: the ramp up (or down) over kRampShut seconds and the inner door across over most of a second; the
// seal half a second, or four where the air has to be pumped back in or out.
constexpr float kSealSeconds = 0.5f;
constexpr float kPumpSeconds = 4.0f;
// What stands in the way of each, in the shuttle's own frame (Assets/Models/Source/Ships/shuttle.py): behind the stern, where the
// ramp swings; and the inner door's doorway.
constexpr glm::vec3 kRampSweepLow{-1.9f, -0.5f, 3.3f};
constexpr glm::vec3 kRampSweepHigh{1.9f, 2.6f, 6.2f};
constexpr glm::vec3 kDoorwayLow{-0.75f, -0.5f, 0.8f};
constexpr glm::vec3 kDoorwayHigh{0.75f, 3.0f, 1.3f};
// Where each is heard from, in that frame.
constexpr glm::vec3 kRampHeard{0.0f, 1.5f, 3.6f};
constexpr glm::vec3 kDoorHeard{0.0f, 1.5f, 1.1f};

bool Inside(const glm::vec3& p, const glm::vec3& low, const glm::vec3& high)
{
    return glm::all(glm::greaterThan(p, low)) && glm::all(glm::lessThan(p, high));
}

} // namespace

void PredationGame::RegisterShuttleDoors(int shuttle)
{
    // Each control something to press, its payload which shuttle and which control. The hangar's shuttle stands with its ramp down
    // for the crew to walk up; one set down on a site arrives with it up.
    ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(shuttle)];
    const VehicleProp& prop = DoorShuttle(shuttle);
    for (int i = 0; i < Shuttle::kDoorControls; ++i)
    {
        Entity& registered = doors.controls[i];
        if (registered.IsValid())
        {
            m_interactions.Unregister(registered);
        }
        registered = prop.Part("door_control_" + std::to_string(i));
        if (!registered.IsValid())
        {
            continue;
        }
        Interactable interactable;
        interactable.entity = registered;
        interactable.kind = InteractionKind::ShuttleDoor;
        interactable.payload = shuttle * Shuttle::kDoorControls + i;
        interactable.verb = "Open the ramp";
        interactable.name = "";
        interactable.range = 1.8f;
        m_interactions.Register(interactable);
    }
    doors.shut = shuttle != 0;
    doors.at = doors.shut ? Shuttle::kInnerOpen : 0.0f;
    doors.was = doors.at;
    if (prop.Built())
    {
        const glm::vec3 bow = prop.Home().rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        PRED_LOG_INFO(Gameplay, "The {} shuttle at {:.2f} {:.2f} {:.2f}, its bow {:.0f} deg round, its ramp {}", shuttle == 0 ? "ship's" : "site's",
                      prop.Home().position.x, prop.Home().position.y, prop.Home().position.z, glm::degrees(std::atan2(bow.x, -bow.z)), doors.shut ? "up" : "down");
    }
}

bool PredationGame::PerformShuttleDoorInteraction(int payload, uint8_t player)
{
    const int shuttle = payload / Shuttle::kDoorControls;
    if (shuttle < 0 || shuttle > 1 || !DoorShuttle(shuttle).Built() || m_cine.Active())
    {
        return false;
    }
    const bool shut = !m_shuttleDoors[static_cast<size_t>(shuttle)].shut;
    // Never open to the bay while it has no air in it (the shuttle back aboard, the bay still filling).
    if (!shut && shuttle == 0 && m_ship.BayPressure() < 1.0f)
    {
        // (Its lamp red; pressed, the locked clunk -- nothing written.)
        const Transform* control = m_scene.GetTransform(m_shuttleDoors[0].controls[static_cast<size_t>(payload % Shuttle::kDoorControls)]);
        if (control != nullptr && player == LocalPlayerId())
        {
            PlayNamed("World/door_locked", control->position, 0.5f);
        }
        return false;
    }
    SetShuttleDoors(shuttle, shut, false);
    PRED_LOG_INFO(Gameplay, "Player {} {} the {} shuttle's ramp", player, shut ? "shut" : "opened", shuttle == 0 ? "hangar's" : "site's");
    return true;
}

void PredationGame::SetShuttleDoors(int shuttle, bool shut, bool atOnce)
{
    ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(shuttle)];
    doors.shut = shut;
    if (atOnce)
    {
        doors.at = shut ? Shuttle::kInnerOpen : 0.0f;
        doors.was = doors.at;
    }
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::ShuttleDoors;
        event.index = static_cast<uint16_t>(shuttle);
        event.flag = shut;
        event.flag2 = atOnce;
        event.amount = doors.at;
        m_host.Broadcast(event);
    }
}

void PredationGame::BroadcastShuttleDoors(int shuttle, int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    const ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(shuttle)];
    WorldEventMessage event;
    event.kind = WorldEventKind::ShuttleDoors;
    event.index = static_cast<uint16_t>(shuttle);
    event.flag = doors.shut;
    event.flag2 = true;
    event.amount = doors.at;
    event.quiet = player >= 0;
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::ApplyShuttleDoorsEvent(const WorldEventMessage& event)
{
    if (event.index > 1)
    {
        return;
    }
    ShuttleDoors& doors = m_shuttleDoors[event.index];
    doors.shut = event.flag;
    // Caught up (joining), or put there at once by a cinematic: where they stand, not moved there.
    if (event.flag2)
    {
        doors.at = std::clamp(event.amount, 0.0f, Shuttle::kInnerOpen);
        doors.was = doors.at;
    }
}

void PredationGame::UpdateShuttleDoors(float dt)
{
    // Who could be in a door's way: everybody, where they stand.
    std::vector<glm::vec3> bodies;
    if (m_player.State().alive)
    {
        bodies.push_back(PlayerPosition(LocalPlayerId()));
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.alive)
        {
            bodies.push_back(PlayerPosition(remote.id));
        }
    }
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* world = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    const AtmosphereDef* air = world != nullptr ? m_universeData.Atmosphere(world->atmosphere) : nullptr;
    const bool foul = world != nullptr && (air == nullptr || !air->breathable);
    PhysicsWorld& physics = m_app->GetPhysics();
    for (int s = 0; s < 2; ++s)
    {
        VehicleProp& prop = DoorShuttle(s);
        ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(s)];
        if (!prop.Built())
        {
            continue;
        }
        const CinePose& home = prop.Home();
        bool onRamp = false;
        bool inDoorway = false;
        for (const glm::vec3& body : bodies)
        {
            const glm::vec3 local = glm::inverse(home.rotation) * (body - home.position);
            onRamp = onRamp || Inside(local, kRampSweepLow, kRampSweepHigh);
            inDoorway = inDoorway || Inside(local, kDoorwayLow, kDoorwayHigh);
        }
        // Towards where they are wanted -- but never swinging up on somebody on the ramp, nor sliding shut on somebody in the
        // doorway: back the way they came until they are clear.
        const float target = doors.shut ? Shuttle::kInnerOpen : 0.0f;
        float way = target > doors.at ? 1.0f : target < doors.at ? -1.0f : 0.0f;
        if (way > 0.0f && doors.at < Shuttle::kRampShut && onRamp)
        {
            way = doors.at > 0.0f ? -1.0f : 0.0f;
        }
        if (way < 0.0f && doors.at > Shuttle::kSealed && inDoorway)
        {
            way = doors.at < Shuttle::kInnerOpen ? 1.0f : 0.0f;
        }
        // The seal: pumped where what is outside is not the cabin's air (a world whose air is not breathable; the bay is only
        // opened once it is full).
        const bool sealing = doors.at >= Shuttle::kRampShut && doors.at < Shuttle::kSealed;
        const float rate = sealing ? (Shuttle::kSealed - Shuttle::kRampShut) / (s == 1 && foul ? kPumpSeconds : kSealSeconds) : 1.0f;
        const float next = std::clamp(doors.at + way * rate * dt, std::min(doors.at, target), std::max(doors.at, target));
        doors.was = doors.at;
        doors.at = way == 0.0f ? doors.at : next;

        // Heard as each stretch starts: the ramp's motor, the airlock's hiss, the inner door on its runners.
        const auto crossed = [&](float mark, bool up) { return up ? (doors.was <= mark && doors.at > mark) : (doors.was >= mark && doors.at < mark); };
        if (crossed(0.0f, true) || crossed(Shuttle::kRampShut, false))
        {
            PlayNamed("World/door", home.Apply(kRampHeard), 1.0f, 0.7f);
        }
        if (crossed(Shuttle::kRampShut, true) || crossed(Shuttle::kSealed, false))
        {
            PlayNamed("World/airlock_cycle", home.Apply(kDoorHeard), foul ? 0.9f : 0.5f, foul ? 0.9f : 1.2f);
        }
        if (crossed(Shuttle::kSealed, true) || crossed(Shuttle::kInnerOpen, false))
        {
            PlayNamed("World/door", home.Apply(kDoorHeard), 0.8f, 1.15f);
        }

        // Solid as they stand: the ramp a floor down to the ground or a wall across the back, the inner door across its doorway.
        constexpr float kRampHalfway = Shuttle::kRampShut * 0.5f;
        prop.SetPartSolid(physics, "solid_ramp", doors.at < kRampHalfway);
        prop.SetPartSolid(physics, "solid_ramp_shut", doors.at >= kRampHalfway);
        prop.SetPartSolid(physics, "solid_innerdoor", doors.at < Shuttle::kInnerOpen - 0.4f);
        prop.SetRest(m_scene, Shuttle::kDoorsClip, doors.at);

        // The controls: what pressing does, and their lamps -- amber, flashing, while the doors move; red while they cannot be
        // worked (flying, or the bay without its air); green ready.
        const bool moving = doors.at != target;
        const bool locked = m_cine.Active() || (s == 0 && m_ship.BayPressure() < 1.0f);
        const float flash = 0.55f + 0.45f * std::sin(static_cast<float>(m_lightClock) * 9.0f);
        const glm::vec3 lamp = moving ? glm::vec3(1.0f, 0.55f, 0.12f) * 2.2f * flash : locked ? glm::vec3(1.0f, 0.12f, 0.08f) * 1.6f : glm::vec3(0.15f, 1.0f, 0.3f) * 1.6f;
        for (int i = 0; i < Shuttle::kDoorControls; ++i)
        {
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(prop.Part("fx_door_lamp_" + std::to_string(i))))
            {
                renderer->material.emissive = lamp;
            }
            if (Interactable* control = doors.controls[i].IsValid() ? m_interactions.Find(doors.controls[i]) : nullptr)
            {
                control->enabled = !m_cine.Active();
                const char* verb = doors.shut ? "Open the ramp" : "Shut the ramp";
                if (control->verb != verb)
                {
                    control->verb = verb;
                }
            }
        }
    }

    // On a site, the ramp opened while the launch counts down holds it.
    if (IsAuthority() && m_mission.Launching() && m_facility.Shuttle().Built() && !ShuttleShut(1))
    {
        if (MissionRules::ToggleLaunch(m_mission))
        {
            PRED_LOG_INFO(Gameplay, "The shuttle's ramp is open: the launch is held");
            ShowMission();
            BroadcastMission();
        }
    }
}

} // namespace pred
