// The support drone a dead player drives, as the game uses it

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <set>

namespace pred
{
namespace
{
CVar<float> cv_droneSeconds{"game.drone_seconds", 3.0f, "How long after dying the support drone arrives"};
// For trying the drone on your own
CVar<bool> cv_droneWhenAlone{"game.drone_when_alone", false,
                             "Give a player who dies on their own a drone anyway, rather than ending the deployment "
                             "(for trying the drone; come back with the respawn key)"};
CVar<float> cv_wipeSeconds{"game.wipe_seconds", 10.0f,
                           "With everybody down for good, how long before the deployment is over and everybody is back"};

constexpr float kSwatEvery = 1.8f;
constexpr float kSwatReach = 1.6f;
constexpr float kSwatDamage = 34.0f;
// How far a drone has to have moved to have been heard doing it, and how far its motor carries
constexpr float kMotorHeardEvery = 0.6f;
constexpr float kMotorReach = 4.0f;
// A light on a mast
constexpr float kDroneLampStrength = 0.7f;
constexpr float kDroneLampReach = 0.8f;
// Where a timer is parked for a death that is not coming back
constexpr float kForGood = 1.0e9f;
// Dead somewhere that is not a site
constexpr float kBackInSeconds = 3.0f;

} // namespace

void PredationGame::RegisterDroneCommands()
{
#if PRED_DEV_TOOLS
    Console& console = m_app->GetConsole();
    console.RegisterCommand("hurt_drone", "Strike your support drone: hurt_drone <damage> [shove, in kg m/s]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_supportDrone.Active() || !IsAuthority())
                                {
                                    m_app->GetConsole().PrintError("No drone of yours to strike, or not the host.");
                                    return;
                                }
                                const float damage = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 30.0f;
                                const float shove = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f;
                                const glm::vec3 side = m_supportDrone.Rotation() * glm::vec3(1.0f, 0.0f, 0.0f);
                                HitDrone(LocalPlayerId(), side * shove + glm::vec3(0.0f, shove * 0.5f, 0.0f), damage);
                            });
    console.RegisterCommand("drone", "Play as a support drone, from where you stand or out of one of the shuttle's docks; again to come back where it is: drone [dock 0-3]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!IsAuthority() || m_screen != Screen::Playing)
                                {
                                    m_app->GetConsole().PrintError("Only in a game, and only as the host.");
                                    return;
                                }
                                PhysicsWorld& physics = m_app->GetPhysics();
                                if (m_supportDrone.Active())
                                {
                                    const glm::vec3 at = m_supportDrone.Position() + glm::vec3(0.0f, 0.3f, 0.0f);
                                    RespawnLocalPlayer(at);
                                    if (m_sessionMode == SessionMode::Host)
                                    {
                                        WorldEventMessage event;
                                        event.kind = WorldEventKind::PlayerRespawned;
                                        event.player = LocalPlayerId();
                                        event.position = at;
                                        m_host.Broadcast(event);
                                    }
                                    return;
                                }
                                // Out of the body and into a drone at your feet, straight away
                                m_playingDrone = true;
                                const glm::vec3 feet = m_player.State().position;
                                const glm::vec3 ahead{std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)};
                                const float yaw = m_lookYaw;
                                if (m_player.State().alive)
                                {
                                    KillPlayer(LocalPlayerId(), glm::vec3(0.0f));
                                }
                                if (args.size() >= 2 && DeployDroneFromDock(std::clamp(std::atoi(args[1].c_str()), 0, 3)))
                                {
                                    return;
                                }
                                m_supportDrone.Deploy(m_scene, m_app->GetMeshes(), physics, feet + ahead * 0.8f, yaw);
                                m_lookYaw = yaw;
                                m_lookPitch = 0.0f;
                            });
    console.RegisterCommand("hurt_player", "As the host, hurt somebody: hurt_player <id> [amount]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!IsAuthority() || args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("usage, as the host: hurt_player <id> [amount]");
                                    return;
                                }
                                const auto player = static_cast<uint8_t>(std::strtoul(args[1].c_str(), nullptr, 10));
                                const float amount = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 40.0f;
                                ApplyPlayerDamage(player, amount, kNoKiller, glm::vec3(0.0f, 0.0f, 1.0f), "console");
                            });
    console.RegisterCommand("drone_here", "Move your support drone to where the free camera is looking from",
                            [this](const std::vector<std::string>&)
                            {
                                if (!m_supportDrone.Active())
                                {
                                    return;
                                }
                                Transform at;
                                at.position = m_camera.position;
                                m_app->GetPhysics().SetTransform(m_supportDrone.Body(), at);
                            });
#endif
}

bool PredationGame::DeathIsPermanent() const
{
    // On a site: nobody comes back until the deployment is over
    return m_map == MapChoice::Facility;
}

float PredationGame::RespawnSecondsForDeath() const
{
    return DeathIsPermanent() ? kForGood : kBackInSeconds;
}

void PredationGame::UpdateDrone(const PlayerInput& input, float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    m_everybodyDownFor = std::max(m_everybodyDownFor - dt, 0.0f);
    const bool dead = m_screen == Screen::Playing && !m_player.State().alive;
    if (!dead)
    {
        if (m_supportDrone.Active())
        {
            m_supportDrone.Remove(m_scene, physics);
        }
        m_droneArrivesIn = -1.0f;
        return;
    }

    if (!m_supportDrone.Active())
    {
        if (m_droneArrivesIn < 0.0f)
        {
            m_droneArrivesIn = cv_droneSeconds.Get();
        }
        m_droneArrivesIn -= dt;
        // A death that is only a pause is not worth a drone arriving for it
        const bool backSoon = !m_deadForGood;
        // Nor is one sent for nobody
        const bool over = IsAuthority() && m_wipeTimer > 0.0f;
        if (m_droneArrivesIn > 0.0f || backSoon || over)
        {
            return;
        }
        m_spectating = -1;
        m_lookPitch = 0.0f;
        if (DeployDroneFromDock(LocalPlayerId() % 4))
        {
            return;
        }
        // With no shuttle, where they came in
        const bool atSite = m_facility.Built() && m_facility.Contains(m_player.State().position);
        const float yaw = atSite ? m_facility.SpawnYaw() : m_spawnYaw;
        const glm::vec3 across{std::cos(yaw), 0.0f, std::sin(yaw)};
        const glm::vec3 at = (atSite ? m_facility.Spawn() : m_spawnPoint) + across * ((static_cast<float>(LocalPlayerId()) - 1.5f) * 0.7f);
        m_supportDrone.Deploy(m_scene, m_app->GetMeshes(), physics, at, yaw);
        m_lookYaw = yaw;
        PRED_LOG_INFO(Gameplay, "Support drone deployed at {:.1f} {:.1f} {:.1f}", at.x, at.y, at.z);
        return;
    }

    SupportDrone::Controls controls;
    controls.move = input.move;
    controls.lookYaw = input.yaw;
    controls.lookPitch = input.pitch;
    controls.rightItself = input.jump;
    controls.jump = input.jump;
    controls.sink = input.crouchHeld || input.proneHeld;
    controls.fast = input.sprint;
    // The water it is in, where the site has any
    if (m_swimWaterSet && m_swimWater.depth)
    {
        const glm::vec3 at = m_supportDrone.Position();
        if (m_swimWater.depth(at) > 0.0f)
        {
            controls.surface = m_swimWater.SurfaceAt(at);
            controls.underBy = controls.surface - at.y;
        }
    }
    const bool wasDisabled = m_supportDrone.Disabled();
    m_supportDrone.Step(physics, controls, dt);
    if (wasDisabled && !m_supportDrone.Disabled())
    {
        PlayNamed("Items/battery_in", m_supportDrone.Position(), 0.5f, 1.1f, true);
    }
}

bool PredationGame::DeployDroneFromDock(int dock)
{
    CinePose stowed;
    if (m_map != MapChoice::Facility || !m_facility.Shuttle().Built() || m_facility.Shuttle().Hidden() ||
        !m_facility.Shuttle().Socket("drone_dock_" + std::to_string(dock), stowed))
    {
        return false;
    }
    const glm::vec3 ahead = stowed.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
    const float yaw = std::atan2(ahead.x, -ahead.z);
    const glm::vec3 out = stowed.rotation * glm::vec3((dock & 1) ? 1.0f : -1.0f, 0.0f, 0.0f);
    m_supportDrone.DeployFrom(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), stowed.position, yaw, out, dock);
    m_lookYaw = yaw;
    m_lookPitch = 0.0f;
    PRED_LOG_INFO(Gameplay, "Support drone from dock {} at {:.1f} {:.1f} {:.1f}", dock, stowed.position.x, stowed.position.y, stowed.position.z);
    return true;
}

void PredationGame::UpdateDroneDocks()
{
    // Whoever is coming out of one, its hatch and cradle as far as they have got
    std::array<float, 4> at{{99.0f, 99.0f, 99.0f, 99.0f}};
    const auto from = [&at](int dock, float when)
    {
        if (dock >= 0 && dock < 4 && when < SupportDrone::kAwakeAt)
        {
            at[static_cast<size_t>(dock)] = when;
        }
    };
    if (m_supportDrone.Active())
    {
        from(m_supportDrone.Dock(), m_supportDrone.DeployAt());
    }
    for (const auto& [owner, proxy] : m_remoteDrones)
    {
        from(proxy.Dock(), proxy.DeployAt());
    }
    if (at == m_dockAt || !m_facility.Shuttle().Built())
    {
        return;
    }
    m_dockAt = at;
    VehicleProp& shuttle = m_facility.Shuttle();
    for (int dock = 0; dock < 4; ++dock)
    {
        CinePose stowed;
        if (!shuttle.Socket("drone_dock_" + std::to_string(dock), stowed))
        {
            continue;
        }
        const float side = (dock & 1) ? 1.0f : -1.0f;
        const glm::vec3 local = glm::inverse(shuttle.Home().rotation) * (stowed.position - shuttle.Home().position);
        // Swung down about its foot
        const glm::vec3 hinge = local + glm::vec3(side * 0.205f, -0.165f, 0.0f);
        const float when = at[static_cast<size_t>(dock)];
        shuttle.SetMoved("dock_hatch_" + std::to_string(dock), glm::translate(glm::mat4(1.0f), hinge) *
                                                                   glm::rotate(glm::mat4(1.0f), -side * SupportDrone::HatchOpen(when) * glm::radians(100.0f), glm::vec3(0.0f, 0.0f, 1.0f)) *
                                                                   glm::translate(glm::mat4(1.0f), -hinge));
        shuttle.SetMoved("dock_cradle_" + std::to_string(dock),
                         glm::translate(glm::mat4(1.0f), {side * SupportDrone::kCradleReach * SupportDrone::CradleOut(when), 0.0f, 0.0f}));
    }
    shuttle.Show(m_scene, shuttle.Shown());
}

void PredationGame::DroneSounds(uint8_t owner, SupportDrone& drone, float before)
{
    const float at = drone.DeployAt();
    const auto passed = [&](float when) { return before < when && at >= when; };
    if (drone.Dock() >= 0)
    {
        if (passed(SupportDrone::kHatchAt))
        {
            PlayNamed("World/crate_open", drone.Position(), 0.7f, 0.8f, true);
        }
        if (passed(SupportDrone::kCradleAt))
        {
            PlayNamed("Weapons/slide", drone.Position(), 0.8f, 0.45f, true);
        }
        if (passed(SupportDrone::kLetGoAt))
        {
            PlayNamed("World/switch", drone.Position(), 0.8f, 0.7f, true);
        }
        if (passed(SupportDrone::kLetGoAt + 1.3f))
        {
            PlayNamed("World/crate_close", drone.Position(), 0.6f, 0.85f, true);
        }
    }
    if (passed(SupportDrone::kUnfoldAt))
    {
        PlayNamed("Weapons/holster", drone.Position(), 0.7f, 0.7f, true);
    }
    if (passed(SupportDrone::kAwakeAt - 1.2f))
    {
        PlayNamed("Items/battery_in", drone.Position(), 0.6f, 0.9f, true);
    }
    // Into another form
    DroneForm& was = m_droneForms.try_emplace(owner, drone.Form()).first->second;
    if (was != drone.Form())
    {
        const DroneForm form = drone.Form();
        if (!drone.Deploying())
        {
            PlayNamed(form == DroneForm::Swim || was == DroneForm::Swim ? "Weapons/slide" : "Weapons/holster", drone.Position(), form == DroneForm::Leap ? 0.3f : 0.5f, 1.25f, true);
        }
        was = form;
    }
    for (int steps = drone.TakeSteps(); steps > 0; --steps)
    {
        PlayNamed("Footsteps/metal", drone.Position(), 0.16f, 1.9f, true);
    }
}

DroneState PredationGame::LocalDroneState() const
{
    DroneState state;
    if (!m_supportDrone.Active())
    {
        return state;
    }
    state.active = true;
    state.position = m_supportDrone.Position();
    state.rotation = m_supportDrone.Rotation();
    state.headYaw = m_supportDrone.HeadYaw();
    state.headPitch = m_supportDrone.HeadPitch();
    state.health = m_supportDrone.Health();
    state.rebootLeft = m_supportDrone.RebootLeft();
    state.lightOn = m_supportDrone.lightOn;
    state.form = static_cast<uint8_t>(m_supportDrone.Form());
    state.deployAt = m_supportDrone.DeployAt();
    state.dock = m_supportDrone.Dock();
    return state;
}

void PredationGame::UpdateDroneVisuals(float dt)
{
    PhysicsWorld& physics = m_app->GetPhysics();
    if (m_supportDrone.Active())
    {
        m_supportDrone.UpdateVisual(m_scene, physics, dt);
        DroneSounds(LocalPlayerId(), m_supportDrone, m_droneWas[LocalPlayerId()]);
        m_droneWas[LocalPlayerId()] = m_supportDrone.DeployAt();
        m_supportDrone.SetHeadHidden(m_scene, m_cameraMode == CameraMode::FirstPerson && m_supportDrone.InsideShare() > 0.93f);
        // The mouse cannot look further than the mast tips
        const float most = glm::radians(SupportDrone::kMostPitchDegrees);
        m_lookPitch = std::clamp(m_lookPitch, -most, most);
    }

    // Everybody else's, where their machines say, eased between what they say
    std::set<uint8_t> shown;
    if (m_sessionMode != SessionMode::Offline && m_screen == Screen::Playing)
    {
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (!remote.drone.active)
            {
                continue;
            }
            shown.insert(remote.id);
            SupportDrone& proxy = m_remoteDrones[remote.id];
            if (!proxy.Active())
            {
                proxy.DeployProxy(m_scene, m_app->GetMeshes(), physics, remote.drone.position, remote.drone.rotation, static_cast<DroneForm>(remote.drone.form));
            }
            proxy.SetPose(remote.drone.position, remote.drone.rotation, remote.drone.headYaw, remote.drone.headPitch);
            proxy.SetStatus(remote.drone.health, remote.drone.rebootLeft);
            proxy.lightOn = remote.drone.lightOn;
            proxy.SetForm(static_cast<DroneForm>(remote.drone.form), remote.drone.deployAt, remote.drone.dock);
            proxy.UpdateVisual(m_scene, physics, dt);
            DroneSounds(remote.id, proxy, m_droneWas[remote.id]);
            m_droneWas[remote.id] = proxy.DeployAt();
        }
    }
    for (auto it = m_remoteDrones.begin(); it != m_remoteDrones.end();)
    {
        if (shown.count(it->first) == 0)
        {
            it->second.Remove(m_scene, physics);
            m_droneWas.erase(it->first);
            m_droneForms.erase(it->first);
            it = m_remoteDrones.erase(it);
        }
        else
        {
            ++it;
        }
    }
    if (!m_supportDrone.Active())
    {
        m_droneWas.erase(LocalPlayerId());
        m_droneForms.erase(LocalPlayerId());
    }
    UpdateDroneDocks();
}

void PredationGame::RemoveAllDrones()
{
    PhysicsWorld& physics = m_app->GetPhysics();
    m_supportDrone.Remove(m_scene, physics);
    for (auto& [owner, proxy] : m_remoteDrones)
    {
        proxy.Remove(m_scene, physics);
    }
    m_remoteDrones.clear();
    m_droneArrivesIn = -1.0f;
    m_droneWas.clear();
    m_droneForms.clear();
    m_dockAt = {{99.0f, 99.0f, 99.0f, 99.0f}};
    m_droneSwatCooldown.clear();
    m_droneHeardAt.clear();
}

int PredationGame::DroneOwnerOf(BodyHandle body) const
{
    if (!body.IsValid())
    {
        return -1;
    }
    if (m_supportDrone.Active() && m_supportDrone.Body() == body)
    {
        return LocalPlayerId();
    }
    for (const auto& [owner, proxy] : m_remoteDrones)
    {
        if (proxy.Active() && proxy.Body() == body)
        {
            return owner;
        }
    }
    return -1;
}

bool PredationGame::DroneOf(uint8_t player, glm::vec3& eye) const
{
    if (player == LocalPlayerId())
    {
        if (m_supportDrone.Active())
        {
            eye = m_supportDrone.Eye();
            return true;
        }
        return false;
    }
    const auto found = m_remoteDrones.find(player);
    if (found != m_remoteDrones.end() && found->second.Active())
    {
        eye = found->second.Eye();
        return true;
    }
    return false;
}

void PredationGame::HitDrone(uint8_t owner, const glm::vec3& impulse, float damage)
{
    PRED_LOG_INFO(Gameplay, "Player {}'s drone struck: {:.0f} damage, shoved {:.0f}", owner, damage, glm::length(impulse));
    if (owner == LocalPlayerId() && m_supportDrone.Active())
    {
        m_supportDrone.Hit(m_app->GetPhysics(), impulse, damage);
    }
    glm::vec3 at{0.0f};
    if (DroneOf(owner, at))
    {
        PlayNamed("Weapons/impact_hard", at, 0.7f, 1.3f, true);
    }
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::DroneHit;
        event.player = owner;
        event.direction = impulse;
        event.amount = damage;
        m_host.Broadcast(event);
    }
}

void PredationGame::OnDroneHitEvent(const WorldEventMessage& event)
{
    if (event.player == LocalPlayerId() && m_supportDrone.Active())
    {
        m_supportDrone.Hit(m_app->GetPhysics(), event.direction, event.amount);
    }
    glm::vec3 at{0.0f};
    if (DroneOf(event.player, at))
    {
        PlayNamed("Weapons/impact_hard", at, 0.7f, 1.3f, true);
    }
}

void PredationGame::UpdateDroneThreats(float dt)
{
    if (!IsAuthority() || m_screen != Screen::Playing)
    {
        return;
    }
    struct Seen
    {
        uint8_t owner;
        glm::vec3 at;
    };
    std::vector<Seen> drones;
    if (m_supportDrone.Active())
    {
        drones.push_back({LocalPlayerId(), m_supportDrone.Position()});
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.drone.active)
        {
            drones.push_back({remote.id, remote.drone.position});
        }
    }
    for (auto& [owner, left] : m_droneSwatCooldown)
    {
        left = std::max(left - dt, 0.0f);
    }

    for (const Seen& drone : drones)
    {
        // Its motor is heard when it goes anywhere
        const auto heard = m_droneHeardAt.find(drone.owner);
        if (heard == m_droneHeardAt.end())
        {
            m_droneHeardAt[drone.owner] = drone.at;
        }
        else if (glm::distance(heard->second, drone.at) > kMotorHeardEvery)
        {
            MakeNoise(NoiseKind::Footstep, drone.at, kMotorReach, -1);
            heard->second = drone.at;
        }

        if (m_droneSwatCooldown[drone.owner] > 0.0f)
        {
            continue;
        }
        for (const std::unique_ptr<Creature>& creature : m_creatures)
        {
            if (!creature->Alive() || creature->Ragdolled())
            {
                continue;
            }
            const glm::vec3 from = creature->Position();
            glm::vec3 away = drone.at - from;
            away.y = 0.0f;
            const float apart = glm::length(away);
            if (apart > kSwatReach || std::abs(drone.at.y - from.y) > 1.5f)
            {
                continue;
            }
            away = apart > 0.05f ? away / apart : glm::vec3(1.0f, 0.0f, 0.0f);
            HitDrone(drone.owner, away * 38.0f + glm::vec3(0.0f, 22.0f, 0.0f), kSwatDamage);
            PlayNamed("Creature/swipe", drone.at, 0.8f, 1.0f, true);
            m_droneSwatCooldown[drone.owner] = kSwatEvery;
            break;
        }
    }
}

void PredationGame::UpdateWipe(float dt)
{
    // Everybody down is the end of the deployment
    if (!IsAuthority() || m_screen != Screen::Playing || cv_droneWhenAlone.Get() || m_playingDrone || m_map != MapChoice::Facility)
    {
        m_wipeTimer = 0.0f;
        return;
    }
    bool anybodyUp = m_player.State().alive;
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        anybodyUp = anybodyUp || remote.alive;
    }
    if (anybodyUp)
    {
        m_wipeTimer = 0.0f;
        return;
    }
    // At a site, the deployment has failed
    if (m_wipeTimer > 2.5f && m_map == MapChoice::Facility && !m_missionLeaving && m_mission.stage != MissionState::Stage::Over &&
        m_mission.stage != MissionState::Stage::None)
    {
        m_missionLeaving = true;
        MissionRules::Finish(m_mission, false, 0);
        OnMissionOver();
        BroadcastMission();
        m_wipeTimer = 0.0f;
        // Seen happen
        if (HasCinematic("site_lost"))
        {
            PlayCinematic("site_lost", 0.0f, true);
            return;
        }
        GoToMap(MapChoice::Ship);
        if (HasCinematic("ship_return_empty"))
        {
            PlayCinematic("ship_return_empty", 0.0f, true);
        }
        return;
    }
    if (m_missionLeaving && m_map == MapChoice::Facility)
    {
        m_wipeTimer += 1.0e-3f;
        return;
    }
    if (m_wipeTimer <= 0.0f)
    {
        // Said to everybody, and on everybody's screen
        m_everybodyDownFor = cv_wipeSeconds.Get();
        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::EverybodyDown;
            event.amount = m_everybodyDownFor;
            m_host.Broadcast(event);
        }
    }
    m_wipeTimer += dt;
    if (m_wipeTimer < cv_wipeSeconds.Get())
    {
        return;
    }
    m_wipeTimer = 0.0f;
    m_remoteRespawnTimers.clear();
    m_respawnTimer = 0.0f;
    // Back aboard from a site
    GoToMap(m_map == MapChoice::Facility ? MapChoice::Ship : m_map);
}

bool PredationGame::DroneLamp(PunctualLight& light) const
{
    if (!m_supportDrone.Active() || !m_supportDrone.lightOn || m_supportDrone.Disabled())
    {
        return false;
    }
    DroneLampFor(m_supportDrone, light);
    return true;
}

void PredationGame::DroneLampFor(const SupportDrone& drone, PunctualLight& light) const
{
    const glm::vec3 forward = drone.LookDirection();
    light.position = drone.Eye() + forward * 0.08f;
    light.direction = forward;
    light.color = glm::vec3(1.0f, 0.97f, 0.9f);
    light.intensity = TorchIntensity() * kDroneLampStrength;
    light.range = TorchRange() * kDroneLampReach;
    light.innerAngle = TorchInnerAngle();
    light.outerAngle = TorchOuterAngle();
    light.sourceRadius = 0.03f;
}

void PredationGame::DrawDroneHud()
{
    if (!m_supportDrone.Active() || m_screen != Screen::Playing || m_supportDrone.InsideShare() < 0.98f)
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const ImVec2 min = viewport->Pos;
    const ImVec2 max{viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y};
    const float width = viewport->Size.x;
    const float height = viewport->Size.y;

    // A camera's picture
    const ImU32 frame = IM_COL32(210, 215, 220, 150);
    const float inset = 28.0f;
    const float arm = 36.0f;
    const ImVec2 corners[4] = {{min.x + inset, min.y + inset},
                               {max.x - inset, min.y + inset},
                               {min.x + inset, max.y - inset},
                               {max.x - inset, max.y - inset}};
    for (int i = 0; i < 4; ++i)
    {
        const float sx = (i % 2 == 0) ? 1.0f : -1.0f;
        const float sy = (i < 2) ? 1.0f : -1.0f;
        draw->AddLine(corners[i], {corners[i].x + arm * sx, corners[i].y}, frame, 2.0f);
        draw->AddLine(corners[i], {corners[i].x, corners[i].y + arm * sy}, frame, 2.0f);
    }
    for (float y = min.y; y < max.y; y += 4.0f)
    {
        draw->AddLine({min.x, y}, {max.x, y}, IM_COL32(0, 0, 0, 22), 1.0f);
    }

    if (m_supportDrone.Disabled())
    {
        std::minstd_rand noise(static_cast<uint32_t>(m_time * 60.0));
        std::uniform_int_distribution<int> grey(10, 90);
        draw->AddRectFilled(min, max, IM_COL32(12, 12, 14, 255));
        for (float y = min.y; y < max.y; y += 3.0f)
        {
            const int g = grey(noise);
            draw->AddRectFilled({min.x, y}, {max.x, y + 3.0f}, IM_COL32(g, g, g + 4, 255));
        }
        std::uniform_real_distribution<float> along(0.0f, 1.0f);
        for (int speck = 0; speck < 700; ++speck)
        {
            const float x = min.x + along(noise) * width;
            const float y = min.y + along(noise) * height;
            const int g = grey(noise) + 90;
            draw->AddRectFilled({x, y}, {x + 6.0f, y + 2.0f}, IM_COL32(g, g, g, 255));
        }
        const float progress = m_supportDrone.RebootProgress();
        const ImVec2 centre{min.x + width * 0.5f, min.y + height * 0.5f};
        const char* label = "NO SIGNAL";
        const ImVec2 size = ImGui::CalcTextSize(label);
        draw->AddRectFilled({centre.x - 110.0f, centre.y - 34.0f}, {centre.x + 110.0f, centre.y + 30.0f},
                            IM_COL32(0, 0, 0, 200));
        draw->AddText({centre.x - size.x * 0.5f, centre.y - 26.0f}, IM_COL32(230, 230, 230, 255), label);
        const char* rebooting = "Rebooting";
        const ImVec2 rebootSize = ImGui::CalcTextSize(rebooting);
        draw->AddText({centre.x - rebootSize.x * 0.5f, centre.y - 8.0f}, IM_COL32(170, 170, 170, 255), rebooting);
        draw->AddRect({centre.x - 90.0f, centre.y + 12.0f}, {centre.x + 90.0f, centre.y + 20.0f},
                      IM_COL32(170, 170, 170, 255));
        draw->AddRectFilled({centre.x - 88.0f, centre.y + 14.0f},
                            {centre.x - 88.0f + 176.0f * progress, centre.y + 18.0f}, IM_COL32(200, 200, 200, 255));
        return;
    }

    const ImVec2 at{min.x + inset + 12.0f, max.y - inset - 58.0f};
    draw->AddText(at, IM_COL32(220, 225, 230, 230), "DRONE");
    const float health = std::clamp(m_supportDrone.Health() / SupportDrone::kMaxHealth, 0.0f, 1.0f);
    const ImU32 barColour = health > 0.35f ? IM_COL32(200, 205, 210, 220) : IM_COL32(230, 110, 90, 230);
    draw->AddRect({at.x, at.y + 20.0f}, {at.x + 122.0f, at.y + 28.0f}, IM_COL32(200, 205, 210, 160));
    draw->AddRectFilled({at.x + 2.0f, at.y + 22.0f}, {at.x + 2.0f + 118.0f * health, at.y + 26.0f}, barColour);
    if (m_supportDrone.lightOn)
    {
        draw->AddText({at.x, at.y + 36.0f}, IM_COL32(220, 225, 230, 200), "LAMP");
    }
}

} // namespace pred
