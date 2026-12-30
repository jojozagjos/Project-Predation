// The support drone a dead player drives, as the game uses it

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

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
    console.RegisterCommand("drone", "Play as a support drone, out of one of the shuttle's docks or where you stand; again to come back where it is: drone [dock 0-3 | here]",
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
                                if ((args.size() < 2 || args[1] != "here") && DeployDroneFromDock(args.size() >= 2 ? std::clamp(std::atoi(args[1].c_str()), 0, 3) : LocalPlayerId() % 4))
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
    console.RegisterCommand("drone_here", "Move your support drone to where the free camera is looking from, or in front of the nearest shut door: drone_here [door]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_supportDrone.Active())
                                {
                                    return;
                                }
                                Transform at;
                                at.position = m_camera.position;
                                if (args.size() >= 2 && args[1] == "door")
                                {
                                    float nearest = 1.0e9f;
                                    for (int i = 0; const WorldObjects::Door* door = m_world.GetDoor(i); ++i)
                                    {
                                        const glm::quat shut = glm::angleAxis(door->closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
                                        const glm::vec3 out = shut * glm::vec3(0.0f, 0.0f, 1.0f);
                                        const glm::vec3 middle = door->hinge + shut * door->panelOffset;
                                        const float off = glm::distance(middle, m_supportDrone.Position());
                                        if (off < nearest && !door->locked && !door->flat && door->panelOffset.y > 0.9f && std::abs(door->target - door->closedYaw) < 1.0e-3f)
                                        {
                                            nearest = off;
                                            at.position = glm::vec3(middle.x, middle.y - door->panelOffset.y + 0.15f, middle.z) + out * 1.4f;
                                            m_lookYaw = std::atan2(-out.x, out.z);
                                            m_lookPitch = 0.3f;
                                        }
                                    }
                                    PRED_LOG_INFO(Gameplay, "The drone put before a door {:.1f} m off, at {:.1f} {:.1f} {:.1f}", nearest, at.position.x, at.position.y, at.position.z);
                                }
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
        const bool over = (IsAuthority() && m_wipeTimer > 0.0f) || m_everybodyDownFor > 0.0f;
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
    controls.rise = input.jumpHeld;
    controls.sink = input.crouchDown || input.crouchHeld || input.proneHeld;
    controls.fast = input.sprint;
    controls.swimSpeed = m_player.Config().swimSpeed;
    controls.swimFast = m_player.Config().swimSprintSpeed;
    if (m_cameraMode == CameraMode::Fly)
    {
        // The free camera has the keys and the mouse: it stays where it is, looking where it looked
        controls = {};
        controls.lookYaw = m_droneLook.x;
        controls.lookPitch = m_droneLook.y;
    }
    m_droneLook = {controls.lookYaw, controls.lookPitch};
    controls.ladders = &m_facility.Ladders();
    // The water it is in, where the site has any
    m_droneUnderBy = 0.0f;
    if (m_swimWaterSet && m_swimWater.depth)
    {
        const glm::vec3 at = m_supportDrone.Position();
        if (m_swimWater.depth(at) > 0.0f)
        {
            controls.surface = m_swimWater.SurfaceAt(at);
            controls.underBy = controls.surface - at.y;
            controls.inWater = true;
            m_droneUnderBy = std::max(controls.underBy, 0.0f);
        }
    }
    controls.weightless = Adrift(m_supportDrone.Position());
    // The shuttle does not leave without it: aboard, on the cabin's floor, as it goes
    if (CinePose cabin; m_map == MapChoice::Facility && m_cine.Active() && m_cine.Playing().name.starts_with("surface_extraction") && m_facility.Shuttle().Socket("arrival", cabin))
    {
        const glm::vec3 across = cabin.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
        const glm::vec3 up = cabin.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        m_supportDrone.Carry(physics, cabin.position + across * ((static_cast<float>(LocalPlayerId() % 4) - 1.5f) * 0.55f) + up * 0.22f, cabin.rotation, input.yaw, input.pitch);
        return;
    }
    const bool wasDisabled = m_supportDrone.Disabled();
    m_supportDrone.Step(physics, controls, dt);
    if (wasDisabled && !m_supportDrone.Disabled())
    {
        PlayNamed("Drone/wake", m_supportDrone.Position(), 0.4f, 1.0f, true);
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
        const glm::vec3 hinge = local + glm::vec3(side * 0.234f, -0.165f, 0.0f);
        const float when = at[static_cast<size_t>(dock)];
        shuttle.SetMoved("dock_hatch_" + std::to_string(dock), glm::translate(glm::mat4(1.0f), hinge) *
                                                                   glm::rotate(glm::mat4(1.0f), -side * SupportDrone::HatchOpen(when) * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)) *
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
            // The dock's air let out round its hatch
            const glm::vec3 out = drone.Rotation() * glm::vec3((drone.Dock() & 1) ? 1.0f : -1.0f, 0.0f, 0.0f);
            const glm::vec3 along = drone.Rotation() * glm::vec3(0.0f, 0.0f, 1.0f);
            ParticleLook steam = Particles::Dust(glm::vec3(0.8f), 0.5f);
            steam.alpha = 0.28f;
            steam.speed = 1.6f;
            for (int k = -2; k <= 2; ++k)
            {
                m_particles.Emit(drone.Position() + out * 0.26f + along * (0.15f * static_cast<float>(k)) + glm::vec3(0.0f, (k & 1) ? 0.33f : -0.14f, 0.0f),
                                 glm::normalize(out + glm::vec3(0.0f, (k & 1) ? 0.5f : -0.5f, 0.0f)), 2, steam);
            }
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
        PlayNamed("Drone/fold", drone.Position(), 0.7f, 0.85f, true);
    }
    if (passed(SupportDrone::kAwakeAt - 1.3f))
    {
        PlayNamed("Drone/wake", drone.Position(), 0.5f, 1.0f, true);
    }
    // Into another form
    DroneForm& was = m_droneForms.try_emplace(owner, drone.Form()).first->second;
    if (was != drone.Form())
    {
        const DroneForm form = drone.Form();
        if (!drone.Deploying())
        {
            const bool folds = form == DroneForm::Swim || was == DroneForm::Swim || form == DroneForm::Crawl || was == DroneForm::Crawl;
            PlayNamed(folds ? "Drone/fold" : "Drone/servo", drone.Position(), folds ? 0.4f : 0.2f, form == DroneForm::Leap ? 1.2f : 1.0f, true);
        }
        was = form;
    }
    for (int steps = drone.TakeSteps(); steps > 0; --steps)
    {
        PlayNamed("Drone/grip", drone.Position(), 0.24f, 1.0f, true);
        PlayNamed("Drone/servo", drone.Position(), 0.1f, 1.15f, true);
    }
    if (const float knock = drone.TakeKnock(); knock > 0.0f && !drone.Deploying())
    {
        PlayNamed("Drone/knock", drone.Position(), std::clamp(knock * 0.16f, 0.12f, 0.6f), 1.0f, true);
    }
}

void PredationGame::QuietDrone(uint8_t owner)
{
    const auto it = m_droneMotors.find(owner);
    if (it == m_droneMotors.end())
    {
        return;
    }
    for (const VoiceId voice : {it->second.wheels, it->second.roll, it->second.fans, it->second.mast})
    {
        m_app->GetAudio().Stop(voice);
    }
    m_droneMotors.erase(it);
}

void PredationGame::DroneHum(uint8_t owner, SupportDrone& drone, float dt)
{
    AudioEngine& audio = m_app->GetAudio();
    DroneMotors& motors = m_droneMotors[owner];
    const glm::vec3 at = drone.Position();
    if (drone.Disabled() != motors.dead)
    {
        motors.dead = drone.Disabled();
        if (motors.dead)
        {
            PlayNamed("Drone/dead", at, 0.6f, 1.0f, true);
        }
    }
    const DroneTrail& trail = m_droneTrails[owner];
    const bool runs = !drone.Deploying() && !drone.Disabled();
    const DroneForm form = drone.Form();
    const float speed = glm::length(trail.velocity);
    // Its wheels turning, whether it goes along or round on the spot
    const float rim = std::max(speed, std::abs(trail.turning) * 0.18f);
    const float looked = dt > 1.0e-4f ? glm::length(glm::vec2(std::remainder(drone.HeadYaw() - motors.headYaw, glm::two_pi<float>()), drone.HeadPitch() - motors.headPitch)) / dt : 0.0f;
    motors.headYaw = drone.HeadYaw();
    motors.headPitch = drone.HeadPitch();
    const std::array<float, 4> wanted{
        !runs ? 0.0f : form == DroneForm::Drive ? 0.34f * glm::smoothstep(0.05f, 1.6f, rim) : form == DroneForm::Leap ? 0.16f : 0.0f,
        runs && form == DroneForm::Drive ? 0.3f * glm::smoothstep(0.3f, 4.0f, speed) : 0.0f,
        runs && form == DroneForm::Swim ? 0.12f + 0.4f * glm::smoothstep(0.1f, 2.6f, speed) : 0.0f,
        runs ? 0.07f * glm::smoothstep(0.7f, 5.0f, looked) : 0.0f,
    };
    const std::array<float, 4> pitch{0.0f, 0.75f + 0.12f * speed, 0.75f + 0.2f * std::min(speed, 3.5f), 0.8f + 0.08f * std::min(looked, 6.0f)};
    motors.pitch += (0.55f + 0.24f * std::min(rim, 5.0f) - motors.pitch) * (1.0f - std::exp(-9.0f * dt));
    static constexpr const char* kSounds[] = {"Drone/wheels", "Drone/roll", "Drone/fans", "Drone/mast"};
    const std::array<VoiceId*, 4> voices{&motors.wheels, &motors.roll, &motors.fans, &motors.mast};
    for (size_t i = 0; i < voices.size(); ++i)
    {
        VoiceId& voice = *voices[i];
        float& level = motors.level[i];
        level += (wanted[i] - level) * (1.0f - std::exp(-(i == 3 ? 14.0f : 8.0f) * dt));
        const float turns = i == 0 ? motors.pitch : pitch[i];
        if (level < 0.004f)
        {
            if (voice != kInvalidVoice)
            {
                audio.Stop(voice);
                voice = kInvalidVoice;
            }
            continue;
        }
        if (voice == kInvalidVoice || !audio.IsPlaying(voice))
        {
            AudioEngine::PlayDesc desc;
            desc.sound = Sounds(kSounds[i]).Pick();
            desc.position = at;
            desc.loop = true;
            desc.gain = level;
            desc.pitch = turns;
            desc.nearDistance = 1.5f;
            desc.farDistance = 26.0f;
            voice = desc.sound != kInvalidSound ? audio.Play(desc) : kInvalidVoice;
            continue;
        }
        audio.SetVoicePosition(voice, at);
        audio.SetVoiceGain(voice, level);
        audio.SetVoicePitch(voice, turns);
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
        DroneEffects(LocalPlayerId(), m_supportDrone, dt);
        DroneHum(LocalPlayerId(), m_supportDrone, dt);
        m_supportDrone.SetHeadHidden(m_scene, m_cameraMode == CameraMode::FirstPerson && m_supportDrone.InsideShare() > 0.93f);
        // The mouse cannot look further than the mast tips
        if (m_cameraMode != CameraMode::Fly)
        {
            const float most = glm::radians(SupportDrone::kMostPitchDegrees);
            m_lookPitch = std::clamp(m_lookPitch, -most, most);
        }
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
            DroneEffects(remote.id, proxy, dt);
            DroneHum(remote.id, proxy, dt);
        }
    }
    for (auto it = m_remoteDrones.begin(); it != m_remoteDrones.end();)
    {
        if (shown.count(it->first) == 0)
        {
            it->second.Remove(m_scene, physics);
            m_droneWas.erase(it->first);
            m_droneTrails.erase(it->first);
            m_droneLampNear.erase(it->first);
            m_droneForms.erase(it->first);
            QuietDrone(it->first);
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
        m_droneTrails.erase(LocalPlayerId());
        m_droneLampNear.erase(LocalPlayerId());
        m_droneForms.erase(LocalPlayerId());
        QuietDrone(LocalPlayerId());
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
    m_droneTrails.clear();
    m_droneLampNear.clear();
    m_droneForms.clear();
    while (!m_droneMotors.empty())
    {
        QuietDrone(m_droneMotors.begin()->first);
    }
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

bool PredationGame::DroneWorks(InteractionKind kind)
{
    return kind == InteractionKind::Door || kind == InteractionKind::Lift || kind == InteractionKind::ShuttleDoor || kind == InteractionKind::Device;
}

glm::vec3 PredationGame::ReachesFrom(uint8_t player) const
{
    if (player == LocalPlayerId() && m_supportDrone.Active())
    {
        return m_supportDrone.Eye();
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.id == player && !remote.alive && remote.drone.active)
        {
            return remote.drone.position + glm::vec3(0.0f, 0.3f, 0.0f);
        }
    }
    return PlayerPosition(player) + glm::vec3(0.0f, 1.2f, 0.0f);
}

bool PredationGame::DroneLamp(PunctualLight& light)
{
    if (!m_supportDrone.Active() || !m_supportDrone.lightOn || m_supportDrone.Disabled())
    {
        return false;
    }
    DroneLampFor(LocalPlayerId(), m_supportDrone, light);
    return true;
}

void PredationGame::DroneLampFor(uint8_t owner, const SupportDrone& drone, PunctualLight& light)
{
    // The same torch a suit has
    const glm::vec3 forward = drone.LookDirection();
    light.position = drone.Eye() + forward * 0.08f;
    light.direction = forward;
    light.color = glm::vec3(1.0f, 0.97f, 0.88f);
    float& near = m_droneLampNear.try_emplace(owner, TorchRange()).first->second;
    const float reach = TorchRange();
    near = glm::mix(near, std::min(TorchMeets(light.position, forward, reach, true), NearestAvatarAlong(light.position, forward, reach)), std::min(m_lastFrameSeconds * kTorchDims, 1.0f));
    light.intensity = TorchIntensity() * TorchDimmed(near);
    light.range = reach;
    light.innerAngle = TorchInnerAngle();
    light.outerAngle = TorchOuterAngle();
    light.sourceRadius = 0.03f;
}

float PredationGame::TorchMeets(const glm::vec3& from, const glm::vec3& way, float reach, bool still) const
{
    float gone = 0.0f;
    for (int pane = 0; pane < 4 && gone < reach; ++pane)
    {
        const PhysicsWorld& physics = m_app->GetPhysics();
        const RayHit hit = still ? physics.RayCastStatic(from + way * gone, way, reach - gone) : physics.RayCast(from + way * gone, way, reach - gone);
        if (!hit)
        {
            return reach;
        }
        if (!m_facility.IsGlass(hit.body) && m_outpostInteriors.WindowOf(hit.body) < 0)
        {
            return gone + hit.distance;
        }
        gone += hit.distance + 0.03f;
    }
    return std::min(gone, reach);
}

float PredationGame::TorchDimmed(float toLit)
{
    return std::clamp((toLit * toLit) / (1.5f * 1.5f), 0.03f, 1.0f);
}

void PredationGame::DroneEffects(uint8_t owner, const SupportDrone& drone, float dt)
{
    DroneTrail& trail = m_droneTrails[owner];
    const glm::vec3 at = drone.Position();
    if (!trail.known || drone.Deploying() || dt <= 1.0e-5f)
    {
        trail = DroneTrail{};
        trail.known = true;
        trail.at = at;
        trail.faced = drone.Rotation();
        trail.health = drone.Health();
        return;
    }
    const glm::vec3 moved = (at - trail.at) / dt;
    trail.at = at;
    trail.velocity = glm::length(moved) > 40.0f ? glm::vec3(0.0f) : glm::mix(trail.velocity, moved, std::min(dt * 12.0f, 1.0f));
    glm::quat apart = drone.Rotation() * glm::inverse(trail.faced);
    apart = apart.w < 0.0f ? -apart : apart;
    trail.faced = drone.Rotation();
    trail.turning = glm::mix(trail.turning, 2.0f * glm::dot(glm::vec3(apart.x, apart.y, apart.z), drone.Rotation() * glm::vec3(0.0f, 1.0f, 0.0f)) / dt, std::min(dt * 10.0f, 1.0f));
    const float speed = glm::length(trail.velocity);
    const bool struck = drone.Health() < trail.health - 0.5f;
    trail.health = drone.Health();
    float surface = 0.0f;
    const bool water = m_swimWaterSet && m_swimWater.depth && m_swimWater.depth(at) > 0.0f;
    if (water)
    {
        surface = m_swimWater.SurfaceAt(at);
    }
    const bool under = water && surface - at.y > (trail.under ? 0.0f : 0.12f);
    const bool crossed = under != trail.under;
    trail.under = under;
    trail.wet = under ? 5.0f : std::max(trail.wet - dt, 0.0f);
    if (glm::distance(at, m_renderEye) > 45.0f)
    {
        return;
    }
    static std::minstd_rand random(7u);
    const auto unit = [] { return std::uniform_real_distribution<float>(0.0f, 1.0f)(random); };
    const auto round = [&](float wide) { return glm::vec3(unit() - 0.5f, unit() - 0.5f, unit() - 0.5f) * wide; };
    const glm::quat turned = drone.Rotation();
    const glm::vec3 up = turned * glm::vec3(0.0f, 1.0f, 0.0f);
    const glm::vec3 worldUp{0.0f, 1.0f, 0.0f};
    // Rising, and gone before it would be out of the water
    const auto bubbles = [&](const glm::vec3& from, const glm::vec3& way, int count, float size)
    {
        ParticleLook look;
        look.look = Sprite::Look::Bubble;
        look.colour = look.endColour = glm::vec3(0.9f, 0.97f, 1.0f);
        look.alpha = 0.9f;
        look.size = size;
        look.endSize = size * 1.7f;
        look.vary = 0.7f;
        look.life = std::clamp((surface - from.y) / 0.9f, 0.08f, 1.5f);
        look.speed = 0.7f;
        look.spread = 0.7f;
        look.gravity = -1.5f;
        look.drag = 2.2f;
        look.bounce = 0.0f;
        m_particles.Emit(from, way, count, look);
    };
    if (crossed)
    {
        const glm::vec3 top{at.x, surface, at.z};
        const float hard = std::clamp(std::abs(trail.velocity.y) / 4.0f, 0.0f, 1.0f);
        if (water)
        {
            m_splashes.Emit(top, 0.3f + 0.7f * hard, glm::vec3(0.8f, 0.85f, 0.9f));
            AddRipple(top, 0.4f + 0.6f * hard);
            PlayNamed("World/splash", top, 0.3f + 0.5f * hard, 1.25f, true);
        }
        if (under)
        {
            bubbles(at, worldUp, 24 + static_cast<int>(30.0f * hard), 0.026f);
        }
    }
    if (struck)
    {
        m_particles.Emit(at + up * 0.08f, glm::normalize(up + round(1.0f)), under ? 4 : 18, Particles::Sparks());
        m_particles.Emit(at + up * 0.08f, up, 4, Particles::Chips({0.62f, 0.56f, 0.44f}));
    }

    const glm::vec3 tail = at + turned * glm::vec3(0.0f, 0.05f, 0.26f);
    // Shut down, or not far off it: it smokes, and spits sparks
    if (drone.Disabled() || drone.Health() < SupportDrone::kMaxHealth * 0.25f)
    {
        const float often = drone.Disabled() ? 1.0f : 0.35f;
        if (unit() < dt * 2.2f * often)
        {
            m_particles.Emit(at + turned * glm::vec3(0.08f * (unit() - 0.5f), 0.09f, 0.1f), glm::normalize(up + round(1.2f)), 5 + static_cast<int>(unit() * 7.0f), Particles::Sparks());
            PlayNamed("World/spark", at, 0.25f, 1.3f + 0.3f * unit(), true);
        }
        if (unit() < dt * 7.0f * often)
        {
            if (under)
            {
                bubbles(at + round(0.2f), worldUp, 2, 0.012f);
            }
            else
            {
                ParticleLook smoke = Particles::Dust(glm::vec3(0.09f), 0.42f);
                smoke.alpha = 0.3f;
                smoke.life = 1.7f;
                smoke.gravity = -0.7f;
                smoke.drag = 1.4f;
                m_particles.Emit(at + up * 0.1f, worldUp, 1, smoke);
            }
        }
    }

    const bool driving = drone.Form() == DroneForm::Drive;
    const SiteMap* ground = GroundHere(at);
    const float bed = ground != nullptr ? ground->Terrain().Height(at.x, at.z) : 0.0f;
    const bool soft = ground != nullptr && at.y - bed < 0.3f && at.y - bed > -0.2f;
    if (under)
    {
        // Its fans
        const bool swims = drone.Form() == DroneForm::Swim;
        trail.owed += dt * (swims ? 3.0f + 24.0f * std::min(speed, 3.0f) : 3.0f);
        while (trail.owed >= 1.0f)
        {
            trail.owed -= 1.0f;
            bubbles(tail + round(0.12f), turned * glm::vec3(0.0f, 0.15f, 1.0f), 1, 0.012f + 0.02f * unit() * unit());
            if (swims && speed > 0.4f)
            {
                // The wash thrown back off each of them, in streaks
                const glm::vec3 back = -glm::normalize(trail.velocity);
                trail.wheel ^= 1;
                ParticleLook wash;
                wash.look = Sprite::Look::Soft;
                wash.colour = wash.endColour = glm::vec3(0.72f, 0.86f, 0.92f);
                wash.alpha = 0.3f;
                wash.size = 0.03f;
                wash.endSize = 0.12f;
                wash.life = 0.55f;
                wash.speed = 1.2f + 0.7f * speed;
                wash.spread = 0.22f;
                wash.gravity = -0.15f;
                wash.drag = 2.6f;
                wash.bounce = 0.0f;
                wash.smear = 0.16f;
                m_particles.Emit(at + turned * glm::vec3(trail.wheel != 0 ? 0.05f : -0.05f, 0.08f, 0.05f) + back * 0.12f, back, 2, wash);
            }
        }
        // What hangs in the water going by it
        trail.owedMotes += dt * 26.0f * std::clamp(speed - 0.3f, 0.0f, 3.0f);
        while (trail.owedMotes >= 1.0f)
        {
            trail.owedMotes -= 1.0f;
            const glm::vec3 way = glm::normalize(trail.velocity);
            glm::vec3 beside = round(2.2f);
            beside -= way * glm::dot(beside, way);
            if (glm::length(beside) < 0.22f)
            {
                continue;
            }
            const glm::vec3 from = at + way * (1.4f + 1.4f * unit()) + beside;
            if (surface - from.y < 0.1f || (ground != nullptr && from.y < ground->Terrain().Height(from.x, from.z)))
            {
                continue;
            }
            ParticleLook mote;
            mote.look = Sprite::Look::Soft;
            mote.colour = mote.endColour = glm::vec3(0.62f, 0.72f, 0.74f);
            mote.alpha = 0.5f;
            mote.size = mote.endSize = 0.014f;
            mote.vary = 0.8f;
            mote.life = 1.4f;
            mote.speed = 0.05f;
            mote.spread = 3.0f;
            mote.gravity = 0.0f;
            mote.drag = 1.0f;
            mote.bounce = 0.0f;
            m_particles.Emit(from, worldUp, 1, mote);
        }
        // Close under the top it pushes the water up as it goes
        trail.rippled += dt * speed;
        if (surface - at.y < 0.55f && trail.rippled > 0.55f)
        {
            trail.rippled = 0.0f;
            const glm::vec3 top{at.x, surface, at.z};
            AddRipple(top, 0.12f + 0.08f * std::min(speed, 3.0f));
            if (surface - at.y < 0.3f)
            {
                m_splashes.Emit(top + turned * glm::vec3((unit() - 0.5f) * 0.3f, 0.0f, 0.2f), 0.1f + 0.05f * speed, glm::vec3(0.8f, 0.85f, 0.9f));
            }
        }
        // The bed stirred up as it passes over it
        if (ground != nullptr && at.y - bed < 0.7f && speed > 0.6f && unit() < dt * 5.0f)
        {
            ParticleLook silt = Particles::Dust(ground->GroundTint(at.x, at.z) * 0.8f, 0.55f);
            silt.alpha = 0.22f;
            silt.life = 2.6f;
            silt.speed = 0.35f;
            silt.gravity = 0.0f;
            m_particles.Emit(glm::vec3(at.x, bed + 0.06f, at.z), worldUp, 1, silt, bed);
        }
        return;
    }
    if (driving && trail.airFor > 0.25f)
    {
        // Come down
        PlayNamed("Drone/land", at, std::clamp(0.2f + 0.45f * trail.airFor, 0.2f, 0.75f), 1.0f, true);
        if (soft)
        {
            for (int leg = 0; leg < 4; ++leg)
            {
                const glm::vec3 out = turned * glm::vec3((leg & 1) ? 1.0f : -1.0f, 0.0f, (leg & 2) ? 1.0f : -1.0f);
                m_particles.Emit(at + out * 0.18f - up * 0.08f, glm::normalize(out + worldUp * 0.4f), 2, Particles::Dust(ground->GroundTint(at.x, at.z), 0.4f), at.y - 0.1f);
            }
        }
        else
        {
            m_particles.Emit(at - up * 0.08f, worldUp, 5, Particles::Sparks());
        }
    }
    PressDrones(owner, drone);
    trail.airFor = drone.Form() == DroneForm::Leap ? trail.airFor + dt : 0.0f;
    if (driving && speed > 0.9f)
    {
        // Thrown up behind its wheels, a side at a time
        trail.owed += dt * (soft || water ? 4.0f * std::min(speed, 5.0f) : 0.0f);
        while (trail.owed >= 1.0f)
        {
            trail.owed -= 1.0f;
            trail.wheel ^= 1;
            const glm::vec3 behind = -glm::normalize(trail.velocity);
            const glm::vec3 foot = at + turned * glm::vec3(trail.wheel != 0 ? 0.175f : -0.175f, -0.08f, 0.0f) + behind * 0.2f;
            if (water)
            {
                if (unit() < 0.4f)
                {
                    m_splashes.Emit({foot.x, surface, foot.z}, 0.12f + 0.05f * speed, glm::vec3(0.8f, 0.85f, 0.9f));
                }
                continue;
            }
            const glm::vec3 tint = ground->GroundTint(at.x, at.z);
            ParticleLook dust = Particles::Dust(tint, 0.22f + 0.07f * speed);
            dust.alpha = 0.2f + 0.04f * speed;
            m_particles.Emit(foot, glm::normalize(behind + worldUp * 0.5f), 1, dust, foot.y);
            if (speed > 2.2f)
            {
                ParticleLook grit = Particles::Chips(tint * 0.8f);
                grit.size *= 0.5f;
                grit.speed = 1.0f + 0.4f * speed;
                m_particles.Emit(foot, glm::normalize(behind + worldUp * 0.8f), 1, grit, foot.y);
            }
        }
    }
    // Still wet
    if (trail.wet > 0.0f && unit() < dt * 14.0f * trail.wet)
    {
        ParticleLook drip;
        drip.look = Sprite::Look::Drop;
        drip.colour = drip.endColour = glm::vec3(0.7f, 0.78f, 0.82f);
        drip.alpha = 0.55f;
        drip.size = drip.endSize = 0.009f;
        drip.life = 0.7f;
        drip.speed = 0.15f;
        drip.drag = 0.2f;
        drip.smear = 0.02f;
        drip.vanishOnLanding = true;
        const glm::vec3 from = at + turned * glm::vec3((unit() - 0.5f) * 0.4f, -0.07f, (unit() - 0.5f) * 0.5f);
        m_particles.Emit(from, {0.0f, -1.0f, 0.0f}, 1, drip, from.y - 0.5f);
    }
}

namespace
{
// Its picture's own lettering and lines, each with a dark edge so they read on snow
struct DroneOverlay
{
    ImDrawList* draw;
    ImFont* font;
    float unit;
    float size;

    void Line(ImVec2 a, ImVec2 b, ImU32 colour, float thick = 1.5f) const
    {
        draw->AddLine({a.x + 1.0f, a.y + 1.0f}, {b.x + 1.0f, b.y + 1.0f}, IM_COL32(0, 0, 0, 110), thick * unit);
        draw->AddLine(a, b, colour, thick * unit);
    }
    float Wide(const char* text, float scale = 1.0f) const { return font->CalcTextSizeA(size * scale, FLT_MAX, 0.0f, text).x; }
    // `along`: 0 from the left, 0.5 about the middle, 1 from the right
    void Text(ImVec2 at, const char* text, ImU32 colour, float along = 0.0f, float scale = 1.0f) const
    {
        at.x = std::floor(at.x - Wide(text, scale) * along);
        at.y = std::floor(at.y);
        draw->AddText(font, size * scale, {at.x + 1.0f, at.y + 1.0f}, IM_COL32(0, 0, 0, 170), text);
        draw->AddText(font, size * scale, at, colour, text);
    }
};

const char* DroneFormName(DroneForm form)
{
    switch (form)
    {
    case DroneForm::Crawl: return "CLIMB";
    case DroneForm::Swim: return "SWIM";
    case DroneForm::Leap: return "AIR";
    case DroneForm::Drive: return "DRIVE";
    default: return "STOWED";
    }
}
}

void PredationGame::DrawDronePlan(float middleX, float middleY, float u)
{
    // Each piece where it really is, its outline from over its back
    static const std::vector<std::vector<glm::vec3>> kOutlines = []
    {
        std::map<std::string, std::vector<glm::vec3>> made;
        std::vector<std::vector<glm::vec3>> all;
        for (int piece = 0; piece < DroneRig::kPieces; ++piece)
        {
            const std::string model = DroneRig::ModelOf(piece);
            if (made.count(model) == 0)
            {
                made[model] = DroneRig::Outline(model.c_str());
            }
            all.push_back(made[model]);
        }
        return all;
    }();
    static const std::vector<glm::vec3> kHead = DroneRig::Outline("drone_head");
    constexpr float kScale = 176.0f; // to a metre
    constexpr float kRing = 78.0f;
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const ImVec2 plan{middleX, middleY};
    const DroneRig& rig = m_supportDrone.Rig();
    const float yaw = m_supportDrone.HeadYaw();
    const glm::vec3 right{std::cos(yaw), 0.0f, std::sin(yaw)};
    const glm::vec3 ahead{std::sin(yaw), 0.0f, -std::cos(yaw)};
    const auto onPlan = [&](const glm::vec3& way) { return glm::vec2(glm::dot(way, right), glm::dot(way, ahead) + way.y); };
    glm::vec2 way = onPlan(m_supportDrone.Rotation() * glm::vec3(0.0f, 0.0f, -1.0f));
    way = glm::length(way) > 0.05f ? glm::normalize(way) : glm::vec2(0.0f, 1.0f);
    const auto at = [&](const glm::vec3& p)
    { return ImVec2{plan.x + (way.y * p.x - way.x * p.z) * kScale * u, plan.y + (way.x * p.x + way.y * p.z) * kScale * u}; };
    const float health = m_supportDrone.Health() / SupportDrone::kMaxHealth;
    const bool hurt = health <= 0.35f;
    const auto shade = [&](int r, int g, int b, int alpha)
    { return hurt ? IM_COL32(std::min(r + 70, 255), g * 5 / 9, b / 2, alpha) : m_droneJolt > 0.4f ? IM_COL32(240, 92, 70, alpha) : IM_COL32(r, g, b, alpha); };

    // A ground for it, its bearings, and what it sees
    draw->AddCircleFilled(plan, kRing * u, IM_COL32(6, 10, 11, 70), 48);
    draw->AddCircle(plan, kRing * u, IM_COL32(222, 230, 226, 60), 48, 1.2f * u);
    for (int i = 0; i < 24; ++i)
    {
        const float a = glm::radians(15.0f * static_cast<float>(i)) - yaw;
        const float in = kRing - (i % 6 == 0 ? 8.0f : 4.0f);
        draw->AddLine({plan.x + std::sin(a) * in * u, plan.y - std::cos(a) * in * u}, {plan.x + std::sin(a) * kRing * u, plan.y - std::cos(a) * kRing * u},
                      IM_COL32(222, 230, 226, i % 6 == 0 ? 130 : 60), 1.2f * u);
    }
    {
        const glm::vec3 lamp = m_supportDrone.lightOn ? glm::vec3(255.0f, 214.0f, 140.0f) : glm::vec3(200.0f, 216.0f, 214.0f);
        const float far = glm::mix(34.0f, kRing - 9.0f, std::cos(m_supportDrone.HeadPitch()));
        constexpr int kBands = 7;
        constexpr float kHalf = 0.47f;
        for (int i = 0; i < kBands; ++i)
        {
            const float outer = far * (1.0f - 0.105f * static_cast<float>(i));
            draw->PathLineTo(plan);
            draw->PathArcTo(plan, outer * u, -1.5707963f - kHalf, -1.5707963f + kHalf, 14);
            draw->PathFillConvex(IM_COL32(static_cast<int>(lamp.r), static_cast<int>(lamp.g), static_cast<int>(lamp.b), m_supportDrone.lightOn ? 17 : 7));
        }
    }
    // Which way it is going
    const glm::vec3 velocity = m_app->GetPhysics().GetLinearVelocity(m_supportDrone.Body());
    if (const glm::vec2 going = onPlan(velocity); glm::length(going) > 0.25f)
    {
        const glm::vec2 g = glm::normalize(going);
        const ImVec2 tip{plan.x + g.x * (kRing + 1.0f) * u, plan.y - g.y * (kRing + 1.0f) * u};
        const ImVec2 back{plan.x + g.x * (kRing - 9.0f) * u, plan.y - g.y * (kRing - 9.0f) * u};
        const ImVec2 across{g.y * 5.0f * u, g.x * 5.0f * u};
        draw->AddTriangleFilled(tip, {back.x + across.x, back.y + across.y}, {back.x - across.x, back.y - across.y}, IM_COL32(255, 176, 64, 235));
    }

    struct Shape
    {
        float height;
        int kind; // 0 its body, 1 a leg, 2 a wheel or a toe, 3 a fan, 4 its head
        std::vector<ImVec2> points;
    };
    std::vector<Shape> shapes;
    std::vector<ImVec2> flat;
    const auto cross = [](const ImVec2& o, const ImVec2& a, const ImVec2& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
    const auto put = [&](const glm::mat4& place, const std::vector<glm::vec3>& outline, int kind)
    {
        flat.clear();
        float height = 0.0f;
        for (const glm::vec3& p : outline)
        {
            const glm::vec3 local = glm::vec3(place * glm::vec4(p, 1.0f));
            height += local.y;
            flat.push_back(at(local));
        }
        if (flat.size() < 3)
        {
            return;
        }
        // Drawn round
        std::sort(flat.begin(), flat.end(), [](const ImVec2& a, const ImVec2& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
        std::vector<ImVec2> hull;
        for (int side = 0; side < 2; ++side)
        {
            const size_t from = hull.size();
            for (size_t i = 0; i < flat.size(); ++i)
            {
                const ImVec2& p = side == 0 ? flat[i] : flat[flat.size() - 1 - i];
                while (hull.size() >= from + 2 && cross(hull[hull.size() - 2], hull.back(), p) <= 0.0f)
                {
                    hull.pop_back();
                }
                hull.push_back(p);
            }
            hull.pop_back();
        }
        if (hull.size() >= 3)
        {
            shapes.push_back({height / static_cast<float>(outline.size()), kind, std::move(hull)});
        }
    };
    const glm::mat4 home = glm::inverse(rig.Of(DroneRig::Hull));
    for (int piece = 0; piece < DroneRig::kPieces; ++piece)
    {
        const int leg = piece < DroneRig::FirstLeg ? -1 : (piece - DroneRig::FirstLeg) % DroneRig::kPerLeg;
        const int kind = leg < 0 ? (piece >= DroneRig::FanLeft && piece <= DroneRig::ScrewRight ? 3 : 0) : leg >= DroneRig::Fork ? 2 : 1;
        put(home * rig.Of(piece), kOutlines[static_cast<size_t>(piece)], kind);
    }
    // Its head over all of it, facing up the plan
    const glm::mat4 neck = home * rig.Of(DroneRig::Neck);
    const float turned = std::atan2(way.x, way.y);
    put(glm::translate(glm::mat4(1.0f), glm::vec3(neck[3]) + glm::vec3(0.0f, 0.1f, 0.0f)) * glm::rotate(glm::mat4(1.0f), turned, glm::vec3(0.0f, 1.0f, 0.0f)), kHead, 4);
    std::stable_sort(shapes.begin(), shapes.end(), [](const Shape& a, const Shape& b) { return a.height < b.height; });
    for (const Shape& shape : shapes)
    {
        const ImU32 fill = shape.kind == 0   ? shade(58, 66, 66, 235)
                           : shape.kind == 1 ? shade(112, 122, 119, 240)
                           : shape.kind == 2 ? shade(168, 178, 174, 240)
                           : shape.kind == 3 ? shade(86, 128, 140, 235)
                                             : shade(30, 35, 36, 250);
        draw->AddConvexPolyFilled(shape.points.data(), static_cast<int>(shape.points.size()), fill);
        draw->AddPolyline(shape.points.data(), static_cast<int>(shape.points.size()), shade(222, 230, 226, shape.kind == 0 || shape.kind == 4 ? 220 : 130), ImDrawFlags_Closed, 1.1f * u);
    }
    const ImVec2 lens = at(glm::vec3(neck[3]) + glm::vec3(std::sin(-turned), 0.0f, -std::cos(turned)) * 0.05f);
    draw->AddCircleFilled(lens, 3.2f * u, m_supportDrone.lightOn ? IM_COL32(255, 220, 150, 255) : IM_COL32(150, 215, 240, 255), 12);
}

void PredationGame::DrawDroneHud()
{
    if (!m_supportDrone.Active() || m_screen != Screen::Playing || m_cameraMode == CameraMode::Fly || m_supportDrone.InsideShare() < 0.98f)
    {
        m_droneHudHealth = -1.0f;
        m_droneJolt = 0.0f;
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = viewport->Size.x;
    const float height = viewport->Size.y;
    const ImVec2 min = viewport->Pos;
    const ImVec2 max{min.x + width, min.y + height};
    const float u = std::max(height / 1080.0f, 0.6f);
    const DroneOverlay o{ImGui::GetBackgroundDrawList(), ImGui::GetFont(), u, std::max(ImGui::GetFontSize(), 16.0f * u)};
    ImDrawList* draw = o.draw;
    const ImU32 ink = IM_COL32(222, 230, 226, 225);
    const ImU32 dim = IM_COL32(222, 230, 226, 120);
    const ImU32 amber = IM_COL32(255, 176, 64, 235);
    const ImU32 red = IM_COL32(240, 92, 70, 240);
    const bool disabled = m_supportDrone.Disabled();
    std::minstd_rand noise(static_cast<uint32_t>(m_time * 30.0) + 1u);
    std::uniform_real_distribution<float> any(0.0f, 1.0f);

    // Struck, its picture tears for a moment
    const float dt = ImGui::GetIO().DeltaTime;
    if (m_droneHudHealth >= 0.0f && m_supportDrone.Health() < m_droneHudHealth - 0.5f)
    {
        m_droneJolt = 1.0f;
    }
    m_droneHudHealth = m_supportDrone.Health();
    m_droneJolt = std::max(m_droneJolt - dt * 2.2f, 0.0f);

    // The edge of its glass, seen through it
    const bool through = m_cameraMode == CameraMode::FirstPerson;
    const ImU32 dark = IM_COL32(4, 7, 8, through ? 105 : 0);
    const ImU32 clear = IM_COL32(4, 7, 8, 0);
    const float deep = height * 0.2f;
    draw->AddRectFilledMultiColor(min, {max.x, min.y + deep}, dark, dark, clear, clear);
    draw->AddRectFilledMultiColor({min.x, max.y - deep}, max, clear, clear, dark, dark);
    draw->AddRectFilledMultiColor(min, {min.x + deep, max.y}, dark, clear, clear, dark);
    draw->AddRectFilledMultiColor({max.x - deep, min.y}, max, clear, dark, dark, clear);
    for (float y = min.y; through && y < max.y; y += 4.0f)
    {
        draw->AddLine({min.x, y}, {max.x, y}, IM_COL32(0, 0, 0, 18), 1.0f);
    }

    if (disabled)
    {
        draw->AddRectFilled(min, max, IM_COL32(10, 12, 13, 255));
        for (float y = min.y; y < max.y; y += 3.0f)
        {
            const int g = 10 + static_cast<int>(any(noise) * 46.0f);
            draw->AddRectFilled({min.x, y}, {max.x, y + 3.0f}, IM_COL32(g, g + 2, g + 2, 255));
        }
        for (int speck = 0; speck < 500; ++speck)
        {
            const float x = min.x + any(noise) * width;
            const float y = min.y + any(noise) * height;
            const int g = 70 + static_cast<int>(any(noise) * 90.0f);
            draw->AddRectFilled({x, y}, {x + (3.0f + any(noise) * 14.0f) * u, y + 2.0f * u}, IM_COL32(g, g, g, 200));
        }
    }
    else if (m_droneJolt > 0.0f || m_droneHudHealth < SupportDrone::kMaxHealth * 0.25f)
    {
        // Badly broken, it does it now and then by itself
        const float torn = std::max(m_droneJolt, any(noise) > 0.93f ? 0.35f : 0.0f);
        for (int band = 0; band < static_cast<int>(torn * 22.0f); ++band)
        {
            const float y = min.y + any(noise) * height;
            const float x = min.x + (any(noise) - 0.3f) * width;
            const int g = static_cast<int>(any(noise) * 200.0f);
            draw->AddRectFilled({x, y}, {x + width * (0.15f + any(noise) * 0.6f), y + (2.0f + any(noise) * 9.0f) * u}, IM_COL32(g, g, g, static_cast<int>(130.0f * torn)));
        }
    }

    // The corners of the picture
    const float inset = 18.0f * u;
    const float arm = 30.0f * u;
    for (int i = 0; i < 4; ++i)
    {
        const float sx = (i % 2 == 0) ? 1.0f : -1.0f;
        const float sy = (i < 2) ? 1.0f : -1.0f;
        const ImVec2 c{sx > 0.0f ? min.x + inset : max.x - inset, sy > 0.0f ? min.y + inset : max.y - inset};
        o.Line(c, {c.x + arm * sx, c.y}, dim, 2.0f);
        o.Line(c, {c.x, c.y + arm * sy}, dim, 2.0f);
    }

    char text[48];
    const float middle = min.x + width * 0.5f;
    std::snprintf(text, sizeof(text), "SD-4  %02d", LocalPlayerId() + 1);
    o.Text({max.x - inset - 14.0f * u, max.y - inset - 12.0f * u - o.size}, text, ink, 1.0f);

    if (disabled)
    {
        const ImVec2 centre{middle, min.y + height * 0.5f};
        const float half = 150.0f * u;
        draw->AddRectFilled({centre.x - half, centre.y - 52.0f * u}, {centre.x + half, centre.y + 46.0f * u}, IM_COL32(6, 8, 9, 225));
        o.Text({centre.x, centre.y - 40.0f * u}, "NO SIGNAL", red, 0.5f, 1.5f);
        o.Text({centre.x, centre.y - 4.0f * u}, "RESTARTING", dim, 0.5f);
        constexpr int kBlocks = 20;
        const float wide = (half * 2.0f - 40.0f * u) / kBlocks;
        for (int i = 0; i < kBlocks; ++i)
        {
            const float x = centre.x - half + 20.0f * u + wide * static_cast<float>(i);
            const bool full = static_cast<float>(i) < m_supportDrone.RebootProgress() * kBlocks;
            draw->AddRectFilled({x, centre.y + 22.0f * u}, {x + wide - 3.0f * u, centre.y + 32.0f * u}, full ? ink : IM_COL32(222, 230, 226, 40));
        }
        return;
    }

    // Which way it looks, on a tape along the top
    const float heading = glm::degrees(m_supportDrone.HeadYaw());
    const float tape = 250.0f * u;
    const float perDegree = tape / 50.0f;
    const float tapeY = min.y + inset + 16.0f * u;
    for (int mark = static_cast<int>(std::floor((heading - 50.0f) / 5.0f)); mark <= static_cast<int>(std::ceil((heading + 50.0f) / 5.0f)); ++mark)
    {
        const float off = static_cast<float>(mark) * 5.0f - heading;
        const float edge = 1.0f - std::abs(off) / 50.0f;
        if (edge <= 0.0f)
        {
            continue;
        }
        const int alpha = static_cast<int>(std::min(edge * 3.0f, 1.0f) * 210.0f);
        const ImU32 colour = IM_COL32(222, 230, 226, alpha);
        const float x = middle + off * perDegree;
        const bool large = mark % 3 == 0;
        draw->AddLine({x, tapeY}, {x, tapeY + (large ? 11.0f : 6.0f) * u}, colour, 1.5f * u);
        if (large)
        {
            std::snprintf(text, sizeof(text), "%03d", ((mark * 5) % 360 + 360) % 360);
            draw->AddText(o.font, o.size * 0.85f, {std::floor(x - o.Wide(text, 0.85f) * 0.5f), std::floor(tapeY + 14.0f * u)}, colour, text);
        }
    }
    draw->AddTriangleFilled({middle - 6.0f * u, tapeY - 10.0f * u}, {middle + 6.0f * u, tapeY - 10.0f * u}, {middle, tapeY - 2.0f * u}, amber);

    // How far up or down, on a scale at the right
    const float pitch = glm::degrees(m_supportDrone.HeadPitch());
    const float scaleX = max.x - inset - 16.0f * u;
    const float scaleY = min.y + height * 0.5f;
    const float perPitch = height * 0.17f / SupportDrone::kMostPitchDegrees;
    for (int mark = -60; mark <= 60; mark += 15)
    {
        const float y = scaleY - static_cast<float>(mark) * perPitch;
        o.Line({scaleX - (mark == 0 ? 16.0f : 8.0f) * u, y}, {scaleX, y}, dim);
    }
    const float needle = scaleY - pitch * perPitch;
    draw->AddTriangleFilled({scaleX - 30.0f * u, needle - 6.0f * u}, {scaleX - 30.0f * u, needle + 6.0f * u}, {scaleX - 20.0f * u, needle}, amber);

    // Its body seen from over it, the way it looks being up
    const ImVec2 plan{min.x + inset + 92.0f * u, max.y - inset - 92.0f * u};
    DrawDronePlan(plan.x, plan.y, u);

    // What is left of it, what it is doing, and how fast
    const float x = plan.x + 98.0f * u;
    const float step = o.size + 5.0f * u;
    float y = max.y - inset - 12.0f * u - o.size;
    const float left = std::clamp(m_supportDrone.Health() / SupportDrone::kMaxHealth, 0.0f, 1.0f);
    constexpr int kCells = 10;
    for (int i = 0; i < kCells; ++i)
    {
        const float cell = x + static_cast<float>(i) * 13.0f * u;
        const bool full = left * kCells > static_cast<float>(i) + 0.01f;
        const ImVec2 a{cell, y + o.size * 0.5f - 5.0f * u};
        const ImVec2 b{cell + 10.0f * u, a.y + 10.0f * u};
        draw->AddRectFilled({a.x + 1.0f, a.y + 1.0f}, {b.x + 1.0f, b.y + 1.0f}, IM_COL32(0, 0, 0, 120));
        draw->AddRectFilled(a, b, full ? (left > 0.35f ? ink : red) : IM_COL32(222, 230, 226, 45));
    }
    std::snprintf(text, sizeof(text), "%d", static_cast<int>(std::ceil(m_supportDrone.Health())));
    o.Text({x + kCells * 13.0f * u + 8.0f * u, y}, text, left > 0.35f ? ink : red);
    y -= step;
    const float speed = glm::length(m_app->GetPhysics().GetLinearVelocity(m_supportDrone.Body()));
    std::snprintf(text, sizeof(text), "%.1f M/S", speed < 0.05f ? 0.0f : speed);
    o.Text({x, y}, text, ink);
    if (m_droneUnderBy > 0.1f)
    {
        std::snprintf(text, sizeof(text), "DEPTH %.1f M", m_droneUnderBy);
        o.Text({x + 92.0f * u, y}, text, ink);
    }
    y -= step;
    const char* doing = m_supportDrone.Upended() ? "OVERTURNED" : DroneFormName(m_supportDrone.Form());
    o.Text({x, y}, doing, m_supportDrone.Upended() ? red : amber);
    if (m_supportDrone.lightOn)
    {
        o.Text({x + o.Wide(doing) + 16.0f * u, y}, "LAMP", IM_COL32(255, 214, 140, 235));
    }
}

} // namespace pred
