// The shuttles' back doors

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Game/World/Exhaust.h"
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
// What stands in the ramp's way, in the shuttle's own frame (Assets/Models/Source/Ships/shuttle.py)
constexpr glm::vec3 kRampSweepLow{-1.9f, -0.5f, 3.3f};
constexpr glm::vec3 kRampSweepHigh{1.9f, 2.6f, 6.2f};
constexpr glm::vec3 kRampHeard{0.0f, 1.5f, 3.6f};
// How near a control's button has to be to press it, inside or out
constexpr float kControlRange = 1.8f;
// Where its end comes down
constexpr glm::vec3 kRampFoot{0.0f, 0.03f, 6.2f};
// How long air goes on blowing out round it
constexpr float kHissSeconds = 1.9f;
// Its cabin's air let out before the ramp is, where there is none outside, or let back in after it is up
constexpr float kPumpSeconds = 3.0f;

bool Inside(const glm::vec3& p, const glm::vec3& low, const glm::vec3& high)
{
    return glm::all(glm::greaterThan(p, low)) && glm::all(glm::lessThan(p, high));
}

} // namespace

bool PredationGame::InMovingShuttle() const
{
    return m_cine.Active() && (m_map == MapChoice::Facility ? m_facility.Built() && m_facility.Shuttle().Aboard(m_renderEye) : m_ship.Built() && m_ship.Shuttle().Aboard(m_renderEye));
}

void PredationGame::ExhaustSprites(std::vector<Sprite>& sprites) const
{
    const double seconds = std::fmod(m_campaign.clock, 86400.0);
    const Environment& sky = m_scene.GetEnvironment();
    const glm::vec3 smoke = (sky.ambientSky * 0.8f + sky.sunColor * std::max(sky.sunIntensity, 0.0f) * 0.25f) * 0.55f + glm::vec3(0.02f);
    m_ship.Plumes(m_scene, seconds, GroundCinematic() ? 0.8f : 0.0f, smoke, GroundCinematic() ? ShipMap::ToWorld({0.0f, KestrelStation::kSlabTop, 0.0f}).y : -1.0e9f, sprites);
    m_outpostLife.Plumes(m_scene, seconds, smoke, sprites);
    const VehicleProp& shuttle = m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle();
    if (m_shuttleEngineLevel < 0.03f || shuttle.Hidden())
    {
        return;
    }
    Exhaust::Look look;
    look.core = {2.0f, 1.3f, 0.7f};
    look.edge = {1.0f, 0.36f, 0.08f};
    look.reach = 7.0f;
    look.air = m_map == MapChoice::Facility && !m_facility.GetLook().airless ? 1.0f : 0.0f;
    look.smoke = smoke;
    for (const Exhaust::Jet& jet : Exhaust::Jets(m_scene, shuttle, "fx_engine_glow", {0.0f, 0.0f, 1.0f}))
    {
        Exhaust::Plume(jet, look, m_shuttleEngineLevel * 1.4f, seconds, sprites);
    }
}

void PredationGame::RampSteam(std::vector<Sprite>& out) const
{
    for (int s = 0; s < 2; ++s)
    {
        const ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(s)];
        const VehicleProp& prop = s == 0 ? m_ship.Shuttle() : m_facility.Shuttle();
        // Nothing to blow about where there is no air
        if ((doors.hiss < 0.0f && doors.landed < 0.0f) || !prop.Built() || (s == 1 && m_facility.GetLook().airless))
        {
            continue;
        }
        const Environment& sky = m_scene.GetEnvironment();
        const glm::vec3 lit = s == 0 ? glm::vec3(0.2f, 0.215f, 0.23f)
                                     : sky.ambientSky * 0.9f + sky.ambientGround * 0.3f + sky.sunColor * std::max(sky.sunIntensity, 0.0f) * 0.3f + glm::vec3(0.03f);
        const CinePose& home = prop.Home();
        constexpr int kPuffs = 210;
        for (int p = 0; p < kPuffs && doors.hiss >= 0.0f; ++p)
        {
            // Each let go at its own moment, along the edge of the ramp: both sides and the top
            const float n = static_cast<float>(p);
            const float born = kHissSeconds * std::pow(n / kPuffs, 1.5f);
            const float age = (doors.hiss - born) / (0.7f + 0.5f * std::fmod(n * 0.618f, 1.0f));
            if (age <= 0.0f || age >= 1.0f)
            {
                continue;
            }
            const float round = std::fmod(n * 0.7548f, 1.0f);
            const float lift = std::fmod(n * 0.5698f, 1.0f);
            const int edge = p % 3;
            const float side = edge == 0 ? -1.0f : 1.0f;
            glm::vec3 at = edge == 2 ? glm::vec3(-1.7f + 3.4f * round, 3.25f, 3.75f) : glm::vec3(side * 1.75f, 0.75f + 2.5f * round, 3.75f);
            const glm::vec3 way = edge == 2 ? glm::vec3(0.0f, 0.5f, 1.0f) : glm::vec3(side * 0.75f, 0.12f, 1.0f);
            const float out1 = 1.0f - std::exp(-3.2f * age);
            at += way * (out1 * (1.0f + 0.5f * lift)) + glm::vec3(0.0f, 0.25f * age * age, 0.0f);
            Sprite sprite;
            sprite.at = home.Apply(at);
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.1f + 0.85f * age;
            sprite.turn = n * 2.4f;
            sprite.size = 0.45f + 1.9f * out1;
            sprite.alpha = 0.15f * glm::smoothstep(0.0f, 0.1f, age) * (1.0f - age) * (1.0f - age);
            sprite.colour = lit;
            out.push_back(sprite);
        }
        // Dust pushed out from under its end
        constexpr int kDust = 60;
        for (int p = 0; p < kDust && doors.landed >= 0.0f; ++p)
        {
            const float n = static_cast<float>(p);
            const float age = doors.landed / (1.1f + 0.8f * std::fmod(n * 0.618f, 1.0f));
            if (age >= 1.0f)
            {
                continue;
            }
            const float round = std::fmod(n * 0.7548f, 1.0f) * 2.0f - 1.0f;
            const float out1 = 1.0f - std::exp(-3.0f * age);
            const glm::vec3 way{round * 0.7f, 0.12f + 0.2f * std::fmod(n * 0.5698f, 1.0f), 1.0f};
            Sprite sprite;
            sprite.at = home.Apply(kRampFoot + glm::vec3(round * 1.7f, 0.05f, 0.0f) + way * (out1 * (0.5f + 0.9f * std::fmod(n * 0.3247f, 1.0f))));
            sprite.look = Sprite::Look::Puff;
            sprite.frame = 0.05f + 0.9f * age;
            sprite.turn = n * 2.4f;
            sprite.size = 0.4f + 1.6f * out1;
            sprite.alpha = 0.22f * (1.0f - age) * (1.0f - age);
            sprite.colour = lit * glm::vec3(0.75f, 0.7f, 0.62f);
            out.push_back(sprite);
        }
    }
}

void PredationGame::RampLights(std::vector<PunctualLight>& lights)
{
    for (int s = 0; s < 2; ++s)
    {
        const ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(s)];
        const VehicleProp& prop = DoorShuttle(s);
        if (!prop.Built() || prop.Hidden() || m_cine.Active() || (s == 0) != (m_map == MapChoice::Ship))
        {
            continue;
        }
        const CinePose& home = prop.Home();
        // The cabin's light falling out over the ramp
        if (const float down = Shuttle::RampDown(doors.at); down > 0.01f)
        {
            PunctualLight spill;
            spill.position = home.Apply({0.0f, 2.9f, 1.2f});
            spill.direction = home.rotation * glm::normalize(glm::vec3(0.0f, -0.42f, 1.0f));
            spill.color = glm::vec3(1.0f, 0.93f, 0.82f);
            spill.intensity = (s == 0 ? 10.0f : 38.0f) * std::min(down * 1.6f, 1.0f);
            spill.range = 15.0f;
            spill.innerAngle = 16.0f;
            spill.outerAngle = 38.0f;
            spill.sourceRadius = 0.4f;
            spill.bounce = 0.0f;
            lights.push_back(spill);
        }
        // Amber either side while it moves
        if (doors.turning > 0.01f)
        {
            for (const float side : {-1.0f, 1.0f})
            {
                PunctualLight warn;
                warn.position = home.Apply({side * 1.95f, 3.1f, 4.05f});
                warn.color = glm::vec3(1.0f, 0.5f, 0.1f);
                const float beat = std::sin(static_cast<float>(m_lightClock) * 7.0f + side * 1.5708f);
                warn.intensity = 5.0f * doors.turning * std::max(beat, 0.0f);
                warn.range = 7.0f;
                warn.innerAngle = 180.0f;
                warn.outerAngle = 180.0f;
                warn.sourceRadius = 0.1f;
                warn.bounce = 0.1f;
                lights.push_back(warn);
            }
        }
    }
}

void PredationGame::RegisterShuttleDoors(int shuttle)
{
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
    // The site's own console is the mission's
    if (shuttle == 0)
    {
        if (m_shipLaunch.IsValid())
        {
            m_interactions.Unregister(m_shipLaunch);
        }
        m_shipLaunch = prop.Part("console");
        if (m_shipLaunch.IsValid())
        {
            Interactable interactable;
            interactable.entity = m_shipLaunch;
            interactable.kind = InteractionKind::Launch;
            interactable.payload = 1;
            interactable.verb = "Launch";
            interactable.range = 2.2f;
            m_interactions.Register(interactable);
        }
    }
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
    // Never open to the bay while it has no air in it
    if (!shut && shuttle == 0 && m_ship.BayPressure() < 1.0f)
    {
        // Its lamp red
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
        doors.air = shut ? 1.0f : 0.0f;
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
    // Caught up (joining), or put there at once by a cinematic
    if (event.flag2)
    {
        doors.at = std::clamp(event.amount, 0.0f, Shuttle::kRampShut);
        doors.was = doors.at;
        doors.air = doors.shut ? 1.0f : 0.0f;
    }
}

void PredationGame::UpdateShuttleDoors(float dt)
{
    // Who could be in a door's way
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
    // Come home with nobody at its controls, it lets its own ramp down
    if (IsAuthority() && m_cine.Active() && m_cine.Playing().name == "ship_return_empty" && m_cine.Time() > 15.0f && m_shuttleDoors[0].shut)
    {
        m_shuttleDoors[0].shut = false;
        BroadcastShuttleDoors(0);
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
        // Its cabin is its own airlock where there is no air outside
        const bool vacuum = s == 1 && m_facility.GetLook().airless;
        const bool sealed = doors.at >= Shuttle::kRampShut;
        const float held = doors.air;
        doors.air = !vacuum ? 1.0f : !sealed ? 0.0f : std::clamp(doors.air + (doors.shut ? dt : -dt) / kPumpSeconds, 0.0f, 1.0f);
        if (vacuum && sealed && !m_cine.Active() && ((held >= 1.0f && doors.air < 1.0f) || (held <= 0.0f && doors.air > 0.0f)))
        {
            PlayNamed(doors.shut ? "World/airlock_fill" : "World/airlock_drain", home.Apply({0.0f, 2.4f, 0.5f}), 0.75f, 1.35f);
        }
        const bool pumping = vacuum && sealed && doors.air > 0.0f && doors.air < 1.0f;
        // Towards where it is wanted
        const float target = doors.shut || (sealed && vacuum && doors.air > 0.0f) ? Shuttle::kRampShut : 0.0f;
        float way = target > doors.at ? 1.0f : target < doors.at ? -1.0f : 0.0f;
        if (way > 0.0f && onRamp)
        {
            way = doors.at > 0.0f ? -1.0f : 0.0f;
        }
        const float next = std::clamp(doors.at + way * dt, std::min(doors.at, target), std::max(doors.at, target));
        doors.was = doors.at;
        doors.at = way == 0.0f ? doors.at : next;

        // Its latches, its seal let go, its motors, and it coming down on the ground or home
        const auto crossed = [&](float mark, bool up) { return up ? (doors.was <= mark && doors.at > mark) : (doors.was >= mark && doors.at < mark); };
        const glm::vec3 heard = home.Apply(kRampHeard);
        if (crossed(Shuttle::kRampShut, false))
        {
            PlayNamed("World/breaker", heard, 0.7f, 0.8f);
        }
        if (crossed(Shuttle::kRampLatched, false))
        {
            PlayNamed("World/airlock_open", heard, 1.0f, 0.85f);
            doors.hiss = 0.0f;
        }
        if (crossed(Shuttle::kRampCracked, false) || crossed(0.0f, true))
        {
            PlayNamed("World/ramp", heard, 1.0f, 0.85f);
        }
        if (doors.was > 0.0f && doors.at <= 0.0f)
        {
            const glm::vec3 foot = home.Apply(kRampFoot);
            PlayNamed("World/door_slam", foot, 0.7f, 0.55f);
            m_tremor = std::max(m_tremor, 0.45f * std::clamp(1.0f - glm::distance(m_player.State().position, foot) / 9.0f, 0.0f, 1.0f));
            doors.landed = 0.0f;
        }
        if (doors.was < Shuttle::kRampLatched && doors.at >= Shuttle::kRampLatched)
        {
            PlayNamed("World/door_slam", heard, 0.55f, 0.75f);
        }
        if (doors.was < Shuttle::kRampShut && doors.at >= Shuttle::kRampShut)
        {
            PlayNamed("World/breaker", heard, 0.6f, 1.0f);
        }
        doors.hiss = doors.hiss >= 0.0f && doors.hiss < kHissSeconds + 2.0f ? doors.hiss + dt : -1.0f;
        doors.landed = doors.landed >= 0.0f && doors.landed < 2.0f ? doors.landed + dt : -1.0f;
        doors.turning = doors.at != target || pumping ? std::min(doors.turning + dt * 4.0f, 1.0f) : std::max(doors.turning - dt * 2.0f, 0.0f);

        // Solid as it stands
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

        // The controls
        const bool moving = doors.at != target || pumping;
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

    if (Interactable* launch = m_shipLaunch.IsValid() ? m_interactions.Find(m_shipLaunch) : nullptr)
    {
        launch->enabled = m_map == MapChoice::Ship && !m_cine.Active();
        launch->verb = m_launchAsked ? "Hold departure" : "Launch";
    }

    // On a site, the ramp opened while the launch counts down holds it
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
