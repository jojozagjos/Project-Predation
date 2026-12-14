// The shuttles' back doors. Each shuttle has one: the ramp at its back, hinged at its foot (no airlock -- you, 2026-12-07). It is
// worked by hand -- the control inside by it, or from outside the ramp itself (nothing drawn there) -- and a shuttle does not fly
// until its ramp is up.
//
// Which way each is wanted is the host's, told everybody (WorldEventKind::ShuttleDoors); every machine moves them there alike,
// and none shuts on anybody standing in its way.

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Game/World/Surfaces.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace pred
{
namespace
{

// What stands in the ramp's way, in the shuttle's own frame (Assets/Models/Source/Ships/shuttle.py): behind the stern, where it
// swings; and where it is heard from. It goes up (or down) over kRampShut seconds.
constexpr glm::vec3 kRampSweepLow{-1.9f, -0.5f, 3.3f};
constexpr glm::vec3 kRampSweepHigh{1.9f, 2.6f, 6.2f};
constexpr glm::vec3 kRampHeard{0.0f, 1.5f, 3.6f};
// How near a control's button has to be to press it, inside or out.
constexpr float kControlRange = 1.8f;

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
        interactable.range = kControlRange;
        m_interactions.Register(interactable);
    }
    // Her locker (the refit's), opened as the ship's is. PredationGameMap.cpp shows it, and lets it be used, once it is fitted.
    Entity& locker = m_shuttleLockers[static_cast<size_t>(shuttle)];
    if (locker.IsValid())
    {
        m_interactions.Unregister(locker);
    }
    locker = prop.Part(Shuttle::kLocker);
    if (locker.IsValid())
    {
        Interactable interactable;
        interactable.entity = locker;
        interactable.kind = InteractionKind::Loadout;
        interactable.verb = "Choose";
        interactable.name = "loadout";
        interactable.range = 2.2f;
        interactable.enabled = false;
        m_interactions.Register(interactable);
    }
    doors.shut = shuttle != 0;
    doors.at = doors.shut ? Shuttle::kRampShut : 0.0f;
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

void PredationGame::LightDoorControl(Entity lamp, Entity open, Entity shut, bool moving, bool locked, bool isShut)
{
    const auto light = [&](Entity part, const glm::vec3& glow)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(part))
        {
            renderer->material.emissive = glow;
        }
    };
    const float flash = 0.55f + 0.45f * std::sin(static_cast<float>(m_lightClock) * 9.0f);
    light(lamp, moving ? glm::vec3(1.0f, 0.55f, 0.12f) * 2.2f * flash : locked ? glm::vec3(1.0f, 0.12f, 0.08f) * 1.6f : glm::vec3(0.15f, 1.0f, 0.3f) * 1.6f);
    light(open, glm::vec3(0.1f, 0.9f, 0.25f) * (isShut && !locked ? 0.55f : 0.02f));
    light(shut, glm::vec3(1.0f, 0.15f, 0.08f) * (!isShut && !locked ? 0.6f : 0.02f));
}

void PredationGame::SetShuttleDoors(int shuttle, bool shut, bool atOnce)
{
    ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(shuttle)];
    doors.shut = shut;
    if (atOnce)
    {
        doors.at = shut ? Shuttle::kRampShut : 0.0f;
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
        doors.at = std::clamp(event.amount, 0.0f, Shuttle::kRampShut);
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
    PhysicsWorld& physics = m_app->GetPhysics();
    for (int s = 0; s < 2; ++s)
    {
        VehicleProp& prop = DoorShuttle(s);
        ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(s)];
        if (!prop.Built())
        {
            if (doors.swinging.IsValid())
            {
                physics.DestroyBody(doors.swinging);
                doors.swinging = BodyHandle{};
            }
            continue;
        }
        const CinePose& home = prop.Home();
        bool onRamp = false;
        for (const glm::vec3& body : bodies)
        {
            const glm::vec3 local = glm::inverse(home.rotation) * (body - home.position);
            onRamp = onRamp || Inside(local, kRampSweepLow, kRampSweepHigh);
        }
        // Towards where it is wanted -- but never swinging up on somebody on the ramp: back down until they are clear.
        const float target = doors.shut ? Shuttle::kRampShut : 0.0f;
        float way = target > doors.at ? 1.0f : target < doors.at ? -1.0f : 0.0f;
        if (way > 0.0f && onRamp)
        {
            way = doors.at > 0.0f ? -1.0f : 0.0f;
        }
        const float next = std::clamp(doors.at + way * dt, std::min(doors.at, target), std::max(doors.at, target));
        doors.was = doors.at;
        doors.at = way == 0.0f ? doors.at : next;

        // Heard as it starts to move, and shutting home.
        const auto crossed = [&](float mark, bool up) { return up ? (doors.was <= mark && doors.at > mark) : (doors.was >= mark && doors.at < mark); };
        if (crossed(0.0f, true) || crossed(Shuttle::kRampShut, false))
        {
            PlayNamed("World/door", home.Apply(kRampHeard), 1.0f, 0.7f);
        }
        if (doors.was < Shuttle::kRampShut && doors.at >= Shuttle::kRampShut)
        {
            PlayNamed("World/door_slam", home.Apply(kRampHeard), 0.45f, 0.8f);
        }

        // Solid as it stands: a floor down to the ground, or a wall across the back -- and all the way between (you, 2026-12-13: it had
        // nothing to it while it swung), a slab of its own going with the picture of it.
        prop.SetRest(m_scene, Shuttle::kDoorsClip, doors.at);
        const bool down = doors.at <= 0.0f;
        const bool up = doors.at >= Shuttle::kRampShut;
        prop.SetPartSolid(physics, "solid_ramp", down);
        prop.SetPartSolid(physics, "solid_ramp_shut", up);
        const Transform* hinge = down || up || m_cine.Active() ? nullptr : m_scene.GetTransform(prop.Part("fx_ramp_hinge"));
        if (hinge != nullptr)
        {
            Transform slab;
            slab.rotation = hinge->rotation;
            slab.position = hinge->position + hinge->rotation * glm::vec3(0.0f, Shuttle::kRampSlab.y * 0.5f, Shuttle::kRampSlab.z * 0.5f);
            if (!doors.swinging.IsValid())
            {
                doors.swinging = physics.CreateBox(Shuttle::kRampSlab * 0.5f, slab, BodyMotion::Kinematic);
                physics.SetTag(doors.swinging, Surfaces::StepOfSet("deck_plate", true));
            }
            physics.SetTransform(doors.swinging, slab);
        }
        else if (doors.swinging.IsValid())
        {
            physics.DestroyBody(doors.swinging);
            doors.swinging = BodyHandle{};
        }

        // The controls: what pressing does, and each lit by it (locked while it flies, or the bay is without its air).
        const bool moving = doors.at != target;
        const bool locked = m_cine.Active() || (s == 0 && m_ship.BayPressure() < 1.0f);
        for (int i = 0; i < Shuttle::kDoorControls; ++i)
        {
            const std::string which = "_" + std::to_string(i);
            LightDoorControl(prop.Part("fx_door_lamp" + which), prop.Part("fx_door_open" + which), prop.Part("fx_door_shut" + which), moving, locked, doors.shut);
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
