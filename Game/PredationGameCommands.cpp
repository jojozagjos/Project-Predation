#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/SystemInfo.h"
#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/ModelYard.h"
#include "Game/World/TestMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Surfaces.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Platform/Window.h"
#include "Engine/Audio/SoundDesign.h"

#include <bgfx/bgfx.h>
#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

// The console commands

namespace pred
{
std::string PredationGame::DescribeBody(BodyHandle body) const
{
    if (m_app == nullptr || !m_app->GetPhysics().IsValid(body))
    {
        return "<unknown>";
    }
    const glm::vec3 position = m_app->GetPhysics().GetTransform(body).position;

    std::string best = "<unnamed>";
    float bestDistance = std::numeric_limits<float>::max();
    m_scene.ForEachMeshRenderer([&](Entity entity, const Transform& transform, const MeshRenderer&) {
        const float distance = glm::distance(transform.position, position);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = m_scene.Name(entity);
        }
    });
    return bestDistance > 1.5f ? best + "?" : best;
}

void PredationGame::ReportMapOverlaps(float minPenetration)
{
    if (m_app == nullptr)
    {
        return;
    }
    const std::vector<PhysicsWorld::StaticOverlap> overlaps =
        m_app->GetPhysics().FindStaticOverlaps(minPenetration);
    if (overlaps.empty())
    {
        PRED_LOG_INFO(Gameplay, "Map geometry check: no static solids overlap by more than {:.0f} mm",
                      minPenetration * 1000.0f);
        return;
    }

    PRED_LOG_WARN(Gameplay, "Map geometry check: {} overlapping pairs of static solids", overlaps.size());
    for (const PhysicsWorld::StaticOverlap& overlap : overlaps)
    {
        PRED_LOG_WARN(Gameplay, "  {} into {}, {:.0f} mm deep at ({:.2f}, {:.2f}, {:.2f})",
                      DescribeBody(overlap.a), DescribeBody(overlap.b), overlap.penetration * 1000.0f,
                      overlap.position.x, overlap.position.y, overlap.position.z);
    }
}

void PredationGame::RegisterCommands()
{
    Console& console = m_app->GetConsole();

    console.RegisterCommand("respawn", "Return the player to the spawn point with full health",
                            [this](const std::vector<std::string>&) { RespawnLocalPlayer(m_spawnPoint); });

    console.RegisterCommand("where", "Print where the player's feet are, and whether they are standing on something",
                            [this](const std::vector<std::string>&)
                            {
                                const PlayerState& state = m_player.State();
                                char line[128];
                                const int surface = SurfaceIndexAt(state.position);
                                const char* underfoot = surface >= 0 && surface < static_cast<int>(m_footsteps.size()) ? m_footsteps[static_cast<size_t>(surface)].name.c_str() : "?";
                                std::snprintf(line, sizeof(line), "at %.2f %.2f %.2f, %s, on %s", state.position.x, state.position.y,
                                              state.position.z, state.swimming ? "swimming" : state.grounded ? "standing" : "in the air", underfoot);
                                m_app->GetConsole().Print(line);
                                PRED_LOG_INFO(Gameplay, "Player {}; looking {:.0f} deg, {:.0f} deg up; the eye at {:.2f}, {:.0f}% under water; the water's surface there {:.2f} ({} waves, the highest {:.2f} m, at {:.1f} s; {:.1f} m deep, lines {:.1f} m apart)", line,
                                              glm::degrees(m_lookYaw), glm::degrees(m_lookPitch), m_renderEye.y, m_underwater * 100.0f, m_swimWaterSet ? m_swimWater.SurfaceAt(m_renderEye) : 0.0f,
                                              m_seaWaves.count, m_seaWaves.Highest(), m_waveClock, m_facility.Built() ? m_facility.Terrain().WaterDepth(m_renderEye.x, m_renderEye.z) : 0.0f,
                                              m_facility.Built() ? m_facility.Terrain().WaterLineSpacing(m_renderEye.x, m_renderEye.z) : 0.0f);
                                PRED_LOG_INFO(Gameplay, "The eye {}in a dry room under the sea", m_eyeSealed ? "" : "not ");
                                if (m_supportDrone.Active())
                                {
                                    const glm::vec3 drone = m_supportDrone.Position();
                                    PRED_LOG_INFO(Gameplay, "Drone at {:.2f} {:.2f} {:.2f}{}", drone.x, drone.y, drone.z, m_supportDrone.Swimming() ? ", swimming" : "");
                                }
                            });
    // For looking at what the player's own torch and body do somewhere
    console.RegisterCommand("bring", "Hosting, put another player in front of you: bring <player> [metres]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_sessionMode != SessionMode::Host || args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("Only a host brings anybody: bring <player> [metres]");
                                    return;
                                }
                                const float ahead = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 2.0f;
                                const glm::vec3 way = m_player.View().Forward();
                                WorldEventMessage event;
                                event.kind = WorldEventKind::PlayerRespawned;
                                event.player = static_cast<uint8_t>(std::atoi(args[1].c_str()));
                                event.position = m_player.State().position + glm::vec3(way.x, 0.0f, way.z) * ahead + glm::vec3(0.0f, 0.1f, 0.0f);
                                m_host.RespawnPlayer(event.player, event.position);
                                m_host.Broadcast(event);
                            });
    console.RegisterCommand("yard", "Stand in front of a model in the test map's yard: yard <part of its name|#n> [n] [round it from the air, degrees]",
                            [this](const std::vector<std::string>& args)
                            {
                                int skip = args.size() >= 3 ? std::atoi(args[2].c_str()) : 0;
                                const auto lower = [](std::string text)
                                {
                                    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                                    return text;
                                };
                                const bool numbered = args.size() >= 2 && args[1].front() == '#';
                                skip = numbered ? std::atoi(args[1].c_str() + 1) : skip;
                                for (const ModelYard::Place& place : ModelYard::Places())
                                {
                                    if (args.size() >= 2 && (numbered || lower(place.name).find(lower(args[1])) != std::string::npos) && skip-- == 0)
                                    {
                                        if (args.size() >= 4)
                                        {
                                            // All of it in the picture, from over it a little
                                            const float round = glm::radians(static_cast<float>(std::atof(args[3].c_str())));
                                            const glm::vec3 middle = place.at + glm::vec3(0.0f, place.size.y * 0.5f, 0.0f);
                                            const float off = std::max(glm::length(place.size) * 0.95f, 0.35f);
                                            const glm::vec3 way{std::sin(round) * 0.9f, 0.42f, std::cos(round) * 0.9f};
                                            m_camera.position = middle + way * off;
                                            m_cameraMode = CameraMode::Fly;
                                            m_editor.Camera().position = m_camera.position;
                                            m_lookYaw = -round;
                                            m_lookPitch = -std::atan2(0.42f, 0.9f);
                                            PRED_LOG_INFO(Gameplay, "yard {}: {}", args[1], place.name);
                                            return;
                                        }
                                        const float back = place.size.z * 0.5f + std::clamp(std::max(place.size.x, place.size.y) * 1.1f, 1.3f, 60.0f);
                                        const glm::vec3 at{place.at.x, 0.05f, place.at.z + back};
                                        m_player.Teleport(at);
                                        m_lookYaw = 0.0f;
                                        m_lookPitch = std::atan2(place.at.y + place.size.y * 0.5f - 1.65f, back);
                                        m_app->GetConsole().Print(place.name + " at " + std::to_string(place.at.x) + " " + std::to_string(place.at.z));
                                        return;
                                    }
                                }
                                m_app->GetConsole().PrintError("No such model in the yard (it is built on going to the test map: testmap).");
                            });
    console.SetCompleter("yard",
                         [](size_t argument)
                         {
                             std::vector<std::string> names;
                             for (const ModelYard::Place& place : ModelYard::Places())
                             {
                                 if (argument == 1)
                                 {
                                     names.push_back(place.name);
                                 }
                             }
                             return names;
                         });
    console.RegisterCommand("mirrors", "Where the site's or the outpost's mirrors are and the way each faces",
                            [this](const std::vector<std::string>&)
                            {
                                for (const auto& [centre, out] : m_map == MapChoice::Ship ? m_outpostInteriors.Mirrors() : m_facility.Mirrors())
                                {
                                    PRED_LOG_INFO(Gameplay, "mirror {:.2f} {:.2f} {:.2f} facing {:.2f} {:.2f}", centre.x, centre.y, centre.z, out.x, out.z);
                                }
                            });
    console.RegisterCommand("uses", "Where the lifts, ladders and seats of the site's or the outpost's buildings are",
                            [this](const std::vector<std::string>&)
                            {
                                const bool outpost = m_map == MapChoice::Ship;
                                for (const FacilityMap::Lift& lift : outpost ? m_outpostInteriors.Lifts() : m_facility.Lifts())
                                {
                                    PRED_LOG_INFO(Gameplay, "lift {:.2f} {:.2f} {:.2f} opening {:.2f} {:.2f}, {} stops", lift.centre.x, lift.stops.front(), lift.centre.z, lift.out.x, lift.out.z, lift.stops.size());
                                }
                                for (const Ladder& ladder : outpost ? m_outpostInteriors.Ladders() : m_facility.Ladders())
                                {
                                    PRED_LOG_INFO(Gameplay, "ladder {:.2f} {:.2f} {:.2f} to {:.2f}", ladder.foot.x, ladder.foot.y, ladder.foot.z, ladder.foot.y + ladder.height);
                                }
                                for (const FacilityMap::Blueprint::Seat& seat : outpost ? m_outpostInteriors.Seats() : m_facility.Seats())
                                {
                                    PRED_LOG_INFO(Gameplay, "seat {:.2f} {:.2f} {:.2f}", seat.at.x, seat.at.y, seat.at.z);
                                }
                            });
    console.RegisterCommand("windows", "Where the site's or the outpost's biggest windows are: windows [how many]",
                            [this](const std::vector<std::string>& args)
                            {
                                std::vector<FacilityMap::Glass> panes;
                                for (int i = 0; const FacilityMap::Glass* pane = m_map == MapChoice::Ship ? m_outpostInteriors.Window(i) : m_facility.Window(i); ++i)
                                {
                                    panes.push_back(*pane);
                                }
                                std::sort(panes.begin(), panes.end(), [](const FacilityMap::Glass& a, const FacilityMap::Glass& b) { return a.size.y * std::max(a.size.x, a.size.z) > b.size.y * std::max(b.size.x, b.size.z); });
                                panes.resize(std::min<size_t>(panes.size(), args.size() > 1 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 1)) : 10));
                                for (const FacilityMap::Glass& pane : panes)
                                {
                                    PRED_LOG_INFO(Gameplay, "window {:.2f} {:.2f} {:.2f} size {:.2f} {:.2f} through {:.0f} {:.0f}{}{}", pane.centre.x, pane.centre.y, pane.centre.z,
                                                  std::max(pane.size.x, pane.size.z), pane.size.y, pane.Through().x, pane.Through().z, pane.indoor ? " indoor" : "", pane.tough ? " tough" : "");
                                }
                            });
    console.RegisterCommand("window_shoot", "As the host, a round straight ahead from the eye, through any glass in its way",
                            [this](const std::vector<std::string>&)
                            {
                                FireEvent shot;
                                shot.origin = m_renderEye;
                                shot.direction = -glm::transpose(glm::mat3(m_app->GetRenderer().ViewMatrix()))[2];
                                shot.range = 60.0f;
                                shot.damage = 30.0f;
                                ShootStandingGlass(shot.origin, shot.origin + shot.direction * shot.range);
                                ShotThroughGlass(shot, -1);
                            });
    console.RegisterCommand("creature_take", "Have the nearest creature pick a thing up and keep it, or put down what it has: creature_take [item]",
                            [this](const std::vector<std::string>& args)
                            {
                                Creature* nearest = nullptr;
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    if (creature->Alive() && (nearest == nullptr || glm::distance(creature->Position(), m_player.State().position) < glm::distance(nearest->Position(), m_player.State().position)))
                                    {
                                        nearest = creature.get();
                                    }
                                }
                                const ItemDefinition* item = args.size() > 1 ? m_items.Find(args[1]) : nullptr;
                                if (nearest == nullptr || !IsAuthority() || (args.size() > 1 && item == nullptr))
                                {
                                    m_app->GetConsole().PrintError(nearest == nullptr ? "No creature about" : "No such item");
                                    return;
                                }
                                if (item == nullptr)
                                {
                                    if (const auto has = m_taken.find(nearest->NetId()); has != m_taken.end() && !has->second.layingDown)
                                    {
                                        has->second.layingDown = true;
                                        nearest->Reach(nearest->Before());
                                    }
                                    return;
                                }
                                const glm::vec3 at = nearest->Before() + glm::vec3(0.0f, item->size.y * 0.5f + 0.02f, 0.0f);
                                Taken taken;
                                taken.pickup = DropIntoWorld(item->id, 1, -1, -1, at, glm::vec3(0.0f));
                                taken.kept = true;
                                if (taken.pickup >= 0)
                                {
                                    m_taken[nearest->NetId()] = taken;
                                    nearest->Reach(at);
                                }
                            });
    console.RegisterCommand("creature_fidget", "Have the nearest creature move a certain way for a moment: creature_fidget <stagger|rear|shake|scratch|paw|stretch|tend|listen|cast|rock|start>",
                            [this](const std::vector<std::string>& args)
                            {
                                Creature* nearest = nullptr;
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    if (nearest == nullptr || glm::distance(creature->Position(), m_player.State().position) < glm::distance(nearest->Position(), m_player.State().position))
                                    {
                                        nearest = creature.get();
                                    }
                                }
                                if (nearest != nullptr && args.size() > 1 && args[1] == "start")
                                {
                                    nearest->Start(m_player.State().position, 1.0f);
                                }
                                for (int kind = static_cast<int>(RigAction::Stagger); nearest != nullptr && args.size() > 1 && kind < static_cast<int>(RigAction::Count); ++kind)
                                {
                                    if (args[1] == RigActionName(static_cast<RigAction>(kind)))
                                    {
                                        nearest->Show(static_cast<RigAction>(kind));
                                    }
                                }
                            });
    console.RegisterCommand("creature_view", "Put the free camera by the nearest creature: creature_view <face|mouth|side|quarter|body|back|whole>",
                            [this](const std::vector<std::string>& args)
                            {
                                const Creature* nearest = nullptr;
                                for (const std::unique_ptr<Creature>& creature : m_creatures)
                                {
                                    if (nearest == nullptr || glm::distance(creature->Position(), m_player.State().position) < glm::distance(nearest->Position(), m_player.State().position))
                                    {
                                        nearest = creature.get();
                                    }
                                }
                                if (nearest == nullptr)
                                {
                                    return;
                                }
                                const std::string from = args.size() > 1 ? args[1] : "face";
                                const CreatureAnatomy& anatomy = nearest->Anatomy();
                                const bool whole = from == "body" || from == "back" || from == "whole";
                                const float turn = glm::radians(from == "side" ? 90.0f : from == "quarter" ? 38.0f : from == "mouth" ? 16.0f : from == "body" ? 50.0f : from == "back" ? 140.0f : from == "whole" ? 62.0f : from == "held" ? 55.0f : 0.0f);
                                const float far = whole ? std::max(anatomy.OverallLength() * (from == "whole" ? 0.8f : 1.0f), anatomy.TopHeight()) * (from == "whole" ? 1.7f : 1.05f) : std::max(anatomy.headLength, anatomy.headWidth) * (from == "mouth" ? 1.05f : 1.35f) + (from == "held" ? 0.5f : 0.0f);
                                const glm::vec3 middle = whole ? nearest->Position() + glm::vec3(0.0f, anatomy.TopHeight() * 0.5f, 0.0f) : from == "held" ? nearest->Held(glm::vec3(0.1f), std::nullopt).position : nearest->HeadAt();
                                const glm::vec3 way = glm::normalize(glm::angleAxis(turn, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(nearest->Forward().x, 0.0f, nearest->Forward().z) + glm::vec3(0.0f, whole ? 0.22f : from == "mouth" ? -0.12f : 0.08f, 0.0f));
                                m_camera.position = middle + way * far;
                                m_cameraMode = CameraMode::Fly;
                                m_editor.Camera().position = m_camera.position;
                                m_lookYaw = std::atan2(-way.x, way.z);
                                m_lookPitch = std::asin(std::clamp(-way.y, -1.0f, 1.0f));
                            });
    console.RegisterCommand("goto", "Put the player's feet at a place, looking a way: goto <x> <y|g> <z> [yaw degrees] [pitch degrees] (g: on the site's ground there)",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 4)
                                {
                                    m_app->GetConsole().PrintError("Usage: goto <x> <y> <z> [yaw] [pitch]");
                                    return;
                                }
                                glm::vec3 at{std::strtof(args[1].c_str(), nullptr), std::strtof(args[2].c_str(), nullptr), std::strtof(args[3].c_str(), nullptr)};
                                if (args[2] == "g" && m_map == MapChoice::Facility)
                                {
                                    at.y = m_facility.Terrain().Height(at.x, at.z) + 0.05f;
                                }
                                m_player.Teleport(at);
                                if (args.size() >= 5)
                                {
                                    m_lookYaw = glm::radians(std::strtof(args[4].c_str(), nullptr));
                                }
                                if (args.size() >= 6)
                                {
                                    m_lookPitch = glm::radians(std::strtof(args[5].c_str(), nullptr));
                                }
                                PRED_LOG_INFO(Gameplay, "goto {:.2f} {:.2f} {:.2f}", at.x, at.y, at.z);
                                // The host takes everybody with it, a step apart
                                if (args.back() == "all" && m_sessionMode == SessionMode::Host)
                                {
                                    float side = 0.0f;
                                    for (const RemotePlayerView& remote : m_host.Remotes())
                                    {
                                        side += 0.8f;
                                        const glm::vec3 place = at + glm::vec3(side, 0.0f, 0.0f);
                                        m_host.RespawnPlayer(remote.id, place);
                                        WorldEventMessage event;
                                        event.kind = WorldEventKind::PlayerRespawned;
                                        event.player = remote.id;
                                        event.position = place;
                                        m_host.Broadcast(event);
                                    }
                                }
                            });

    console.RegisterCommand(
        "camera", "Switch camera: camera <first|third|fly>",
        [this](const std::vector<std::string>& args)
        {
            const std::string which = args.size() > 1 ? args[1] : "first";
            if (which == "first")
            {
                SetCameraMode(CameraMode::FirstPerson);
            }
            else if (which == "third")
            {
                SetCameraMode(CameraMode::ThirdPerson);
            }
            else if (which == "fly")
            {
                SetCameraMode(CameraMode::Fly);
            }
            else
            {
                m_app->GetConsole().PrintError("usage: camera <first|third|fly>");
            }
        },
        "camera <first|third|fly>");


    console.RegisterCommand(
        "cam_orbit", "Set the third-person orbit offset: cam_orbit <yaw> <pitch>",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 3)
            {
                m_app->GetConsole().PrintError("usage: cam_orbit <yaw> <pitch>");
                return;
            }
            m_orbitYaw = glm::radians(std::strtof(args[1].c_str(), nullptr));
            m_orbitPitch = glm::radians(std::strtof(args[2].c_str(), nullptr));
        },
        "cam_orbit <yaw> <pitch>");

    console.RegisterCommand(
        "stance", "Hold a stance for inspection: stance <stand|crouch|prone|auto>",
        [this](const std::vector<std::string>& args)
        {
            const std::string which = args.size() > 1 ? args[1] : "auto";
            m_forceCrouch = which == "crouch";
            m_forceProne = which == "prone";
            // The toggles with them
            m_crouchToggleState = m_forceCrouch;
            m_proneToggleState = m_forceProne;
            if (which != "stand" && which != "crouch" && which != "prone" && which != "auto")
            {
                m_app->GetConsole().PrintError("usage: stance <stand|crouch|prone|auto>");
                return;
            }
            m_app->GetConsole().Print("Stance override: " + which);
        },
        "stance <stand|crouch|prone|auto>");

    console.RegisterCommand(
        "lean", "Hold a lean for testing (-1 left, 1 right, 'off' to let go), or report it: lean [amount|off]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() > 1)
            {
                m_forceLeanOn = args[1] != "off";
                m_forceLean = m_forceLeanOn ? std::clamp(std::strtof(args[1].c_str(), nullptr), -1.0f, 1.0f) : 0.0f;
            }
            // How far the eye actually sits out to the side of the body
            const PlayerView& view = m_player.View();
            const glm::vec3 fromBody = view.eyePosition - m_player.View().renderPosition;
            const float sideways = glm::dot(fromBody, view.Right());
            char line[200];
            std::snprintf(line, sizeof(line),
                          "lean %.2f  roll %.1f deg  eye %.3f m to the side%s  keys to the game: %s  mouse captured: %s",
                          m_player.State().leanAmount, glm::degrees(view.leanRoll), sideways,
                          m_forceLeanOn ? "  (held)" : "", m_app->IsUiCapturingKeyboard() ? "no" : "yes",
                          m_app->GetWindow().IsRelativeMouse() ? "yes" : "no");
            m_app->GetConsole().Print(line);
            PRED_LOG_INFO(Gameplay, "{}", line);
        },
        "lean [amount|off]");

#if PRED_DEV_TOOLS
    console.RegisterCommand(
        "sim_input",
        "Inject input: sim_input key <name> <down|up> | mouse <x> <y> | button <left|right> <down|up> | focus",
        [this](const std::vector<std::string>& args)
        {
            const SDL_WindowID window = SDL_GetWindowID(m_app->GetWindow().Handle());
            SDL_Event event{};
            if (args.size() >= 4 && args[1] == "key")
            {
                const SDL_Scancode code = SDL_GetScancodeFromName(args[2].c_str());
                if (code == SDL_SCANCODE_UNKNOWN)
                {
                    m_app->GetConsole().PrintError("No key called " + args[2]);
                    return;
                }
                const bool down = args[3] == "down";
                event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                event.key.windowID = window;
                event.key.scancode = code;
                event.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
                event.key.down = down;
            }
            else if (args.size() >= 2 && args[1] == "focus")
            {
                event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
                event.window.windowID = window;
            }
            else if (args.size() >= 4 && args[1] == "mouse")
            {
                event.type = SDL_EVENT_MOUSE_MOTION;
                event.motion.windowID = window;
                event.motion.x = std::strtof(args[2].c_str(), nullptr);
                event.motion.y = std::strtof(args[3].c_str(), nullptr);
            }
            else if (args.size() >= 4 && args[1] == "button")
            {
                const bool down = args[3] == "down";
                event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                event.button.windowID = window;
                event.button.button = args[2] == "right" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
                event.button.down = down;
                event.button.clicks = 1;
                SDL_GetMouseState(&event.button.x, &event.button.y);
            }
            else
            {
                m_app->GetConsole().PrintError(
                    "usage: sim_input key <name> <down|up> | mouse <x> <y> | button <left|right> <down|up>");
                return;
            }
            SDL_PushEvent(&event);
        },
        "sim_input key <name> <down|up> | mouse <x> <y> | button <left|right> <down|up>");
#endif

    console.RegisterCommand(
        "player_yaw", "Face the player in a given direction, for inspection: player_yaw <degrees>",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                m_app->GetConsole().PrintError("usage: player_yaw <degrees>");
                return;
            }
            m_player.State().yaw = glm::radians(std::strtof(args[1].c_str(), nullptr));
            m_app->GetConsole().Print("Player yaw set");
        },
        "player_yaw <degrees>");

    console.RegisterCommand("player_reload", "Reload player.json from disk",
                            [this](const std::vector<std::string>&) { ReloadPlayerConfig(); });

    console.RegisterCommand("player_save", "Write the current player tuning back to player.json",
                            [this](const std::vector<std::string>&)
                            {
                                if (m_player.Config().SaveToFile(PlayerConfigPath()))
                                {
                                    m_app->GetConsole().Print("Saved " + PlayerConfigPath().string());
                                }
                            });

    console.RegisterCommand("player_state", "Print the player's simulation state",
                            [this](const std::vector<std::string>&)
                            {
                                const PlayerState& state = m_player.State();
                                char buffer[256];
                                std::snprintf(buffer, sizeof(buffer),
                                              "pos %.2f %.2f %.2f  speed %.2f m/s  %s  %s  health %.0f",
                                              state.position.x, state.position.y, state.position.z,
                                              state.HorizontalSpeed(), PlayerStanceName(state.stance),
                                              state.grounded ? "grounded" : "airborne", state.health);
                                m_app->GetConsole().Print(buffer);
                                PRED_LOG_INFO(Gameplay, "{}; eye {:.1f} {:.1f} {:.1f}; map {}; aboard {}; camera mode {}", buffer, m_renderEye.x, m_renderEye.y, m_renderEye.z,
                                              static_cast<int>(m_map), m_ship.Contains(state.position), static_cast<int>(m_cameraMode));
                            });

    console.RegisterCommand("eye_measure", "Log how bright the picture has been lately, as the eye adapted to it (for r.adapt_reference): measured now, logged a few frames on",
                            [this](const std::vector<std::string>&)
                            {
                                m_app->GetPostProcess().MeasureLuminance();
                                const Environment& air = m_scene.GetEnvironment();
                                PRED_LOG_INFO(Render, "eye_measure: last measured {:.4f} (r.adapt_reference {:.4f}); air haze {:.3f}, fog {:.0f} to {:.0f} m",
                                              m_app->GetPostProcess().MeasuredLuminance(), cv_eyeReference.Get(), air.airHaze, air.fogStart, air.fogEnd);
                            });
    console.RegisterCommand("interact_report", "List what can be used near the view, and why each is or is not offered",
                            [this](const std::vector<std::string>&)
                            {
                                for (const std::string& line : m_interactions.Report(m_scene, m_app->GetPhysics(), m_player.View().eyePosition,
                                                                                      m_player.View().Forward()))
                                {
                                    m_app->GetConsole().Print(line);
                                    PRED_LOG_INFO(Gameplay, "interact: {}", line);
                                }
                            });
    console.RegisterCommand("boot", "Show the boot screen again, and then the title's press-any-key",
                            [this](const std::vector<std::string>&)
                            {
                                m_bootDone = false;
                                m_bootForced = true;
                                m_bootClock = 0.0f;
                                m_bootCard = 0;
                                m_titleAwake = false;
                                m_titleShownFor = 0.0f;
                                m_titleClock = 0.0f;
                            });

    console.RegisterCommand(
        "cam_pos", "Print or set the fly camera position, and optionally its yaw and pitch",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 4)
            {
                m_camera.position = glm::vec3(std::strtof(args[1].c_str(), nullptr),
                                              std::strtof(args[2].c_str(), nullptr),
                                              std::strtof(args[3].c_str(), nullptr));
                m_cameraMode = CameraMode::Fly;
                m_editor.Camera().position = m_camera.position;
            }
            if (args.size() >= 6)
            {
                m_lookYaw = glm::radians(std::strtof(args[4].c_str(), nullptr));
                m_lookPitch = glm::radians(std::strtof(args[5].c_str(), nullptr));
            }
            char buffer[160];
            std::snprintf(buffer, sizeof(buffer), "camera %.2f %.2f %.2f  yaw %.1f pitch %.1f",
                          m_camera.position.x, m_camera.position.y, m_camera.position.z,
                          glm::degrees(m_lookYaw), glm::degrees(m_lookPitch));
            m_app->GetConsole().Print(buffer);
            PRED_LOG_INFO(Gameplay, "{}", buffer);
        },
        "cam_pos [x y z [yaw pitch]]");

    console.RegisterCommand(
        "cam_near", "Put the free camera near the player and look at them: cam_near <right> <up> <forward> [look at height] [look at forward] (metres, by the player's view)",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 4)
            {
                m_app->GetConsole().PrintError("Usage: cam_near <right> <up> <forward> [look at height] [look at forward]");
                return;
            }
            const PlayerView& view = m_player.View();
            const glm::vec3 forward{std::sin(view.yaw), 0.0f, -std::cos(view.yaw)};
            const glm::vec3 right{std::cos(view.yaw), 0.0f, std::sin(view.yaw)};
            const glm::vec3 feet = view.renderPosition;
            const glm::vec3 from = feet + right * std::strtof(args[1].c_str(), nullptr) + glm::vec3(0.0f, std::strtof(args[2].c_str(), nullptr), 0.0f) +
                                   forward * std::strtof(args[3].c_str(), nullptr);
            const float height = args.size() >= 5 ? std::strtof(args[4].c_str(), nullptr) : 1.2f;
            const float ahead = args.size() >= 6 ? std::strtof(args[5].c_str(), nullptr) : 0.0f;
            const glm::vec3 to = feet + glm::vec3(0.0f, height, 0.0f) + forward * ahead - from;
            m_camera.position = from;
            m_cameraMode = CameraMode::Fly;
            m_lookYaw = std::atan2(to.x, -to.z);
            m_lookPitch = std::atan2(to.y, std::max(glm::length(glm::vec2(to.x, to.z)), 1e-4f));
        },
        "cam_near <right> <up> <forward> [height] [ahead]");

    console.RegisterCommand(
        "wildlife_view","Follow one of the site's flocks of birds with the free camera, looking at it: wildlife_view [flock] [metres] (wildlife_view off to stop)",
        [this](const std::vector<std::string>& args)
        {
            const std::vector<glm::vec3>& flocks = m_facility.Animals().FlockCentres();
            if (flocks.empty())
            {
                m_app->GetConsole().PrintError("No birds here.");
                return;
            }
            if (args.size() >= 2 && args[1] == "off")
            {
                m_wildlifeFollow = -1;
                return;
            }
            const size_t which = std::min(static_cast<size_t>(args.size() >= 2 ? std::max(std::atoi(args[1].c_str()), 0) : 0), flocks.size() - 1);
            const float metres = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 25.0f;
            m_wildlifeFollow = static_cast<int>(which);
            m_wildlifeFollowMetres = metres;
            const glm::vec3 at = flocks[which];
            m_camera.position = at + glm::vec3(metres * 0.7f, metres * 0.2f, metres * 0.7f);
            m_cameraMode = CameraMode::Fly;
            m_editor.Camera().position = m_camera.position;
            const glm::vec3 look = glm::normalize(at - m_camera.position);
            m_lookYaw = std::atan2(look.x, -look.z);
            m_lookPitch = std::asin(std::clamp(look.y, -1.0f, 1.0f));
            char line[160];
            std::snprintf(line, sizeof(line), "%s; flock %zu at %.1f %.1f %.1f; %s", m_facility.Animals().Describe().c_str(), which, at.x, at.y, at.z, m_facility.Animals().BirdsOut() ? "out" : "roosting");
            m_app->GetConsole().Print(line);
            PRED_LOG_INFO(Gameplay, "{}", line);
        },
        "wildlife_view [flock] [metres]");

    console.RegisterCommand(
        "what_is","Name the drawn things along the middle of the view, nearest first: what_is [how many]",
        [this](const std::vector<std::string>& args)
        {
            // Along the view from the eye, through every drawn thing's box
            const glm::vec3 from = m_cameraMode == CameraMode::Fly ? m_camera.position : m_player.View().eyePosition;
            const glm::vec3 way = glm::normalize(m_cameraMode == CameraMode::Fly ? m_camera.Forward() : m_player.View().Forward());
            std::vector<std::pair<float, std::string>> hits;
            m_scene.ForEachMeshRenderer(
                [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
                {
                    const Mesh* mesh = m_app->GetMeshes().Get(renderer.mesh);
                    if (mesh == nullptr || !mesh->bounds.IsValid())
                    {
                        return;
                    }
                    // Into the thing's own frame, where its box is square to the axes
                    const glm::mat4 toThing = glm::inverse(transform.Matrix());
                    const glm::vec3 o = glm::vec3(toThing * glm::vec4(from, 1.0f));
                    const glm::vec3 d = glm::vec3(toThing * glm::vec4(way, 0.0f));
                    float near = 0.0f;
                    float far = 1.0e9f;
                    for (int axis = 0; axis < 3; ++axis)
                    {
                        if (std::abs(d[axis]) < 1.0e-9f)
                        {
                            if (o[axis] < mesh->bounds.min[axis] || o[axis] > mesh->bounds.max[axis])
                            {
                                return;
                            }
                            continue;
                        }
                        float t0 = (mesh->bounds.min[axis] - o[axis]) / d[axis];
                        float t1 = (mesh->bounds.max[axis] - o[axis]) / d[axis];
                        if (t0 > t1)
                        {
                            std::swap(t0, t1);
                        }
                        near = std::max(near, t0);
                        far = std::min(far, t1);
                    }
                    if (near <= far)
                    {
                        // Back in metres along the view
                        const glm::vec3 at = glm::vec3(transform.Matrix() * glm::vec4(o + d * near, 1.0f));
                        hits.emplace_back(glm::length(at - from), m_scene.Name(entity) + " (" + mesh->name + ")");
                    }
                });
            std::sort(hits.begin(), hits.end());
            const size_t count = args.size() >= 2 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 1)) : 6;
            for (size_t i = 0; i < hits.size() && i < count; ++i)
            {
                char line[256];
                std::snprintf(line, sizeof(line), "%6.2f m  %s", hits[i].first, hits[i].second.c_str());
                m_app->GetConsole().Print(line);
                PRED_LOG_INFO(Gameplay, "what_is: {}", line);
            }
            if (hits.empty())
            {
                m_app->GetConsole().Print("Nothing drawn along the view.");
            }
        },
        "what_is [how many]");

    console.RegisterCommand(
        "hold", "Take an item from the inventory into the hand, or put away what is in it: hold <key|nothing>",
        [this](const std::vector<std::string>& args)
        {
            const bool nothing = args.size() >= 2 && args[1] == "nothing";
            const ItemId id = args.size() >= 2 ? m_items.Called(args[1]) : kInvalidItem;
            for (int slot = 0; slot < m_inventory.SlotCount(); ++slot)
            {
                if (nothing ? m_inventory.At(slot).IsEmpty() : !m_inventory.At(slot).IsEmpty() && m_inventory.At(slot).item == id)
                {
                    m_inventory.SelectSlot(slot);
                    return;
                }
            }
            m_app->GetConsole().PrintError("not carrying that");
        },
        "hold <key|nothing>");
    console.RegisterCommand(
        "use_item", "Use what is in the hand, as fire would: use_item",
        [this](const std::vector<std::string>&)
        {
            const ItemDefinition* held = m_items.Get(m_heldItem);
            if (held == nullptr || held->use.kind == ItemUseKind::None || m_itemUse.active)
            {
                m_app->GetConsole().PrintError("nothing in the hand to use");
                return;
            }
            StartItemUse(*held);
        });
    console.RegisterCommand(
        "hold_use", "Hold the use of what is in the hand still at a moment of it, 0 to 1, for looking at: hold_use [at|off]",
        [this](const std::vector<std::string>& args)
        { m_holdUse = args.size() >= 2 && args[1] != "off" ? std::clamp(std::strtof(args[1].c_str(), nullptr), 0.0f, 1.0f) : -1.0f; },
        "hold_use [at|off]");
    console.RegisterCommand(
        "item_state", "What the hands and the torch are doing: item_state",
        [this](const std::vector<std::string>&)
        {
            char line[200];
            std::snprintf(line, sizeof(line), "held %s, using %s %.2f/%.2f s, torch %.0f%%, flare %.1f s, %zu burning",
                          m_items.Get(m_heldItem) != nullptr ? m_items.Get(m_heldItem)->key.c_str() : "nothing",
                          m_itemUse.active ? "yes" : "no", m_itemUse.time, m_itemUse.seconds, m_torchCharge * 100.0f,
                          m_flareBurn, m_burningFlares.size());
            m_app->GetConsole().Print(line);
            PRED_LOG_INFO(Gameplay, "{} (health {:.0f})", line, m_player.State().health);
        });
    console.RegisterCommand(
        "hurt_me", "Take some damage, to try something that mends it: hurt_me [amount]",
        [this](const std::vector<std::string>& args)
        {
            const float amount = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 40.0f;
            ApplyPlayerDamage(LocalPlayerId(), amount, kNoKiller, glm::vec3(0.0f, 0.0f, 1.0f), "console");
        });
    console.RegisterCommand(
        "torch_charge", "Set the torch's cell, 0 to 1: torch_charge <fraction>",
        [this](const std::vector<std::string>& args)
        {
            m_torchCharge = args.size() >= 2 ? std::clamp(std::strtof(args[1].c_str(), nullptr), 0.0f, 1.0f) : 1.0f;
        });

    console.RegisterCommand(
        "jump", "Jump (or climb what is ahead) as the key does, for inspecting animation: jump",
        [this](const std::vector<std::string>&) { m_jumpLatch = true; }, "jump");


    console.RegisterCommand(
        "move", "Drive the player from the console, for inspecting animation: move <x> <y> (-1..1)",
        [this](const std::vector<std::string>& args)
        {
            m_debugMove = args.size() >= 3 ? glm::vec2(std::strtof(args[1].c_str(), nullptr),
                                                       std::strtof(args[2].c_str(), nullptr))
                                           : glm::vec2(0.0f);
        },
        "move <x> <y>");

    console.RegisterCommand(
        "give_weapon", "Put a weapon in the inventory and select it: give_weapon <key>",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                m_app->GetConsole().PrintError("usage: give_weapon <key>");
                return;
            }
            const WeaponDefinition* weapon = m_weaponData.Find(args[1]);
            if (const ItemDefinition* item = m_items.Get(m_items.Called(args[1])); weapon == nullptr && item != nullptr)
            {
                weapon = m_weaponData.Find(item->key);
            }
            if (weapon == nullptr)
            {
                m_app->GetConsole().PrintError("no such weapon: " + args[1]);
                return;
            }
            const ItemId id = m_items.IdOf(weapon->item);
            if (id == kInvalidItem || m_inventory.Add(m_items, id, 1) <= 0)
            {
                m_app->GetConsole().PrintError("no room for " + weapon->name);
                return;
            }
            for (int i = 0; i < m_inventory.SlotCount(); ++i)
            {
                if (m_inventory.At(i).item == id)
                {
                    m_inventory.SelectSlot(i);
                    break;
                }
            }
            SyncEquippedWeapon();
            m_app->GetConsole().Print("Equipped " + weapon->name);
        },
        "give_weapon <key>");
    console.SetCompleter("give_weapon",
                         [this](size_t argument)
                         {
                             std::vector<std::string> names;
                             for (const ItemDefinition& item : m_items.All())
                             {
                                 if (argument == 1 && m_weaponData.Find(item.key) != nullptr)
                                 {
                                     names.push_back(m_items.CalledBy(item.id));
                                 }
                             }
                             return names;
                         });
    console.SetCompleter("hold",
                         [this](size_t argument)
                         {
                             std::vector<std::string> names;
                             for (int slot = 0; argument == 1 && slot < m_inventory.SlotCount(); ++slot)
                             {
                                 if (!m_inventory.At(slot).IsEmpty())
                                 {
                                     names.push_back(m_items.CalledBy(m_inventory.At(slot).item));
                                 }
                             }
                             return names;
                         });

    console.RegisterCommand(
        "weapon_rounds", "Set how many rounds are in the magazine, for trying the empty states: weapon_rounds <n> [reserve]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 2)
            {
                m_weapon.rounds = std::max(std::atoi(args[1].c_str()), 0);
            }
            if (args.size() >= 3)
            {
                m_weapon.reserve = std::max(std::atoi(args[2].c_str()), 0);
                m_weapon.side = std::min(m_weapon.side, m_weapon.reserve);
            }
            m_app->GetConsole().Print("rounds " + std::to_string(m_weapon.rounds) + ", reserve " + std::to_string(m_weapon.reserve));
        },
        "weapon_rounds <n> [reserve]");

    console.RegisterCommand(
        "fire", "Hold the trigger for a number of ticks, for testing without a mouse: fire [ticks]",
        [this](const std::vector<std::string>& args)
        { m_debugTriggerTicks = args.size() >= 2 ? std::atoi(args[1].c_str()) : 1; }, "fire [ticks]");


    console.RegisterCommand("weapon_state", "Print the equipped weapon's simulation state",
                            [this](const std::vector<std::string>&)
                            {
                                const WeaponDefinition* weapon = EquippedWeapon();
                                if (weapon == nullptr)
                                {
                                    m_app->GetConsole().Print("Unarmed");
                                    return;
                                }
                                char buffer[224];
                                std::snprintf(buffer, sizeof(buffer),
                                              "%s  %d/%d  %s  aim %.2f  spread %.2f deg  shots %u",
                                              weapon->name.c_str(), m_weapon.rounds, m_weapon.reserve,
                                              m_weapon.IsReloading() ? "reloading" : "ready", m_weapon.aim,
                                              WeaponSim::CurrentSpread(*weapon, m_weapon),
                                              m_weapon.shotCount);
                                m_app->GetConsole().Print(buffer);
                            });

    console.RegisterCommand(
        "aim", "Hold or release the sights, for inspecting the hold without a mouse: aim [0|1]",
        [this](const std::vector<std::string>& args)
        { m_debugAim = args.size() < 2 || std::atoi(args[1].c_str()) != 0; }, "aim [0|1]");

    console.RegisterCommand("reload", "Start a reload",
                            [this](const std::vector<std::string>&) { m_reloadLatch = 30; });

#if PRED_DEV_TOOLS
    console.RegisterCommand(
        "editor", "Open the model and animation editor, a place of its own (the game is left for it); in it, with no name, leave it for the title: editor [model name]",
        [this](const std::vector<std::string>& args)
        {
            // It said "open or close" and only ever opened, again
            if (m_screen == Screen::Editor && args.size() < 2)
            {
                ReturnToTitle();
                return;
            }
            EnterEditor(args.size() >= 2 ? args[1] : std::string());
        },
        "editor [model]");

    console.RegisterCommand(
        "editor_reload",
        "Make a reload from a template in the open model, and put the playhead somewhere: "
        "editor_reload <reload|empty|double> [seconds]",
        [this](const std::vector<std::string>& args)
        {
            if (!m_editor.IsOpen() || args.size() < 2)
            {
                m_app->GetConsole().PrintError("Open a model in the editor first: editor_reload <reload|empty|double> [seconds]");
                return;
            }
            const ModelEditor::ReloadTemplate kind = args[1] == "empty"    ? ModelEditor::ReloadTemplate::Empty
                                                     : args[1] == "double" ? ModelEditor::ReloadTemplate::DoubleMagazine
                                                                           : ModelEditor::ReloadTemplate::Tactical;
            m_editor.MakeReloadTemplate(kind);
            if (args.size() > 2)
            {
                m_editor.SetPlayhead(static_cast<float>(std::atof(args[2].c_str())));
            }
            PRED_LOG_INFO(Asset, "editor_reload {}: {}", args[1], m_editor.Status());
        },
        "editor_reload <reload|empty|double> [seconds]");

    console.RegisterCommand("editor_save", "Save the model open in the editor, as its Save button does",
                            [this](const std::vector<std::string>&)
                            {
                                const bool saved = m_editor.IsOpen() && m_editor.Save();
                                PRED_LOG_INFO(Asset, "editor_save: {}", saved ? "saved" : "nothing saved");
                            });
    console.RegisterCommand("editor_clip", "Hold the editor's body at a clip, as its Play button and scrubber do: editor_clip <clip> [0..1], or editor_clip off",
                            [this](const std::vector<std::string>& args)
                            {
                                m_editorClip = args.size() >= 2 && args[1] != "off" ? args[1] : std::string();
                                m_editorClipTime = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f;
                                m_editorClipPlaying = false;
                            });



    console.RegisterCommand("hold_clip", "Hold the weapon's clip part of the way through, or let it go: hold_clip [name] [0-1]",
                            [this](const std::vector<std::string>& args)
                            {
                                m_heldClip = args.size() >= 2 ? args[1] : "";
                                m_heldClipAt = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f;
                            });
    console.RegisterCommand("lab", "Go to the creature lab: everybody in the game",
                            [this](const std::vector<std::string>&) { GoToMap(MapChoice::Lab); });
    console.RegisterCommand("blood", "Blood where you look, as off something shot: blood [times]",
                            [this](const std::vector<std::string>& args)
                            {
                                const glm::vec3 way = -glm::transpose(glm::mat3(m_app->GetRenderer().ViewMatrix()))[2];
                                const int times = args.size() >= 2 ? std::clamp(std::atoi(args[1].c_str()), 1, 40) : 1;
                                for (int i = 0; i < times; ++i)
                                {
                                    if (const RayHit hit = m_app->GetPhysics().RayCastStatic(m_renderEye, way, 30.0f))
                                    {
                                        Bleed(hit.position - way * 0.5f, way, -way);
                                    }
                                }
                            });
    console.RegisterCommand("testmap", "Go to the testing area: everybody in the game",
                            [this](const std::vector<std::string>&) { GoToMap(MapChoice::TestMap); });
    console.RegisterCommand("ship", "Go aboard the ship: everybody in the game",
                            [this](const std::vector<std::string>&) { GoToMap(MapChoice::Ship); });
#if PRED_DEV_TOOLS
    console.RegisterCommand("ship_orbit", "Put the ship over a site's planet, or out in space with 0: ship_orbit <seed>",
                            [this](const std::vector<std::string>& args)
                            { m_shipOrbiting = static_cast<uint16_t>(args.size() >= 2 ? std::clamp(std::atoi(args[1].c_str()), 0, 65535) : m_facility.Seed()); });
#endif

    console.RegisterCommand("station_show", "From the ship in space, look at a station: station_show <seed> [spine|cross|works|any|freighter|drifter] [round it, degrees] [up, degrees] [how far off, 1 all of it] [dark]",
                            [this](const std::vector<std::string>& args)
                            {
                                const uint32_t seed = args.size() >= 2 ? static_cast<uint32_t>(std::max(std::atoi(args[1].c_str()), 0)) : 1u;
                                StationPlan plan = StationPlan::Make(seed);
                                for (int form = 0; args.size() >= 3 && form < static_cast<int>(StationPlan::Form::Count); ++form)
                                {
                                    if (args[2] == StationPlan::FormName(static_cast<StationPlan::Form>(form)))
                                    {
                                        plan = StationPlan::Make(seed, static_cast<StationPlan::Form>(form));
                                    }
                                }
                                if (args.size() >= 3 && (args[2] == "freighter" || args[2] == "drifter"))
                                {
                                    plan = StationPlan::Drifting(std::make_shared<const AdriftPlan>(AdriftPlan::Of(args[2] == "freighter" ? 3 + static_cast<int>(seed % 2u) : static_cast<int>(seed % 3u), seed)));
                                }
                                else
                                {
                                    plan.Unstick();
                                }
                                const auto number = [&](size_t which, float otherwise) { return args.size() > which ? std::strtof(args[which].c_str(), nullptr) : otherwise; };
                                Transform where;
                                where.position = {-6000.0f, 0.0f, 0.0f};
                                m_stationSeed = 0;
                                m_stationShown.Build(m_scene, m_app->GetMeshes(), plan, where, args.size() < 7);
                                const glm::vec3 middle = where.position + (plan.lo + plan.hi) * 0.5f;
                                const float round = glm::radians(number(3, 40.0f));
                                const float up = glm::radians(number(4, 15.0f));
                                const glm::vec3 way{std::sin(round) * std::cos(up), std::sin(up), std::cos(round) * std::cos(up)};
                                SetCameraMode(CameraMode::Fly);
                                m_camera.position = middle + way * (glm::length(plan.hi - plan.lo) * 0.62f * number(5, 1.0f));
                                m_editor.Camera().position = m_camera.position;
                                m_lookYaw = -round;
                                m_lookPitch = -up;
                                PRED_LOG_INFO(Gameplay, "Station {}: {}, its hangar's mouth at {:.0f} {:.0f} {:.0f}, {} pieces, {:.0f} by {:.0f} by {:.0f} m", seed, StationPlan::FormName(plan.form),
                                              where.position.x + plan.dock.x, where.position.y + plan.dock.y, where.position.z + plan.dock.z, plan.pieces.size(),
                                              plan.hi.x - plan.lo.x, plan.hi.y - plan.lo.y, plan.hi.z - plan.lo.z);
                            });

    // On your own
    console.RegisterCommand("solo", "Leave the title screen and play on your own: your most recent campaign, or with none a world kept in memory only",
                            [this](const std::vector<std::string>&)
                            {
                                if (m_screen != Screen::Title)
                                {
                                    return;
                                }
                                m_titleMode = TitleMode::Solo;
                                ReadCampaignSlots();
                                if (!m_campaignSlots.empty())
                                {
                                    ContinueCampaign();
                                    return;
                                }
                                StopSession();
                                const uint64_t world = 0x5173u;
                                m_universe.Reset(world, &m_universeData);
                                m_campaign = CampaignState::Begin("Solo", world, m_universe);
                                m_campaignFolder.clear();
                                m_campaignOpen = true;
                                EnterWorld();
                                m_app->GetConsole().Print("No campaign to carry on: a world kept in memory only. New Campaign on the title screen to keep one.");
                            });

    console.RegisterCommand(
        "model_import",
        "Import a glTF binary as an editable model: model_import <file.glb> <name> [size] [turn x y z] "
        "[skip=part,part]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 3)
            {
                m_app->GetConsole().PrintError(
                    "usage: model_import <file.glb> <name> [size] [turn x y z] [skip=part,part]");
                return;
            }
            GltfImportOptions options;
            // Images inside the file are written out beside the model
            options.textureDirectory = ModelDirectory() / "Textures";
            options.texturePrefix = args[2];
            if (args.size() >= 4)
            {
                options.targetSize = static_cast<float>(std::atof(args[3].c_str()));
            }
            if (args.size() >= 7)
            {
                options.rotationDegrees = {static_cast<float>(std::atof(args[4].c_str())),
                                           static_cast<float>(std::atof(args[5].c_str())),
                                           static_cast<float>(std::atof(args[6].c_str()))};
            }
            // Display props to leave behind
            for (const std::string& arg : args)
            {
                if (arg.rfind("skip=", 0) != 0)
                {
                    continue;
                }
                std::string list = arg.substr(5);
                size_t start = 0;
                while (start <= list.size())
                {
                    const size_t comma = list.find(',', start);
                    const std::string name = list.substr(start, comma - start);
                    if (!name.empty())
                    {
                        options.skipParts.push_back(name);
                    }
                    if (comma == std::string::npos)
                    {
                        break;
                    }
                    start = comma + 1;
                }
            }
            ModelAsset imported;
            std::string error;
            if (!LoadGlbModel(args[1], options, imported, &error))
            {
                m_app->GetConsole().PrintError("import failed: " + error);
                return;
            }
            imported.name = args[2];
            if (!imported.SaveToFile(ModelPathFor(args[2], "Weapons")))
            {
                m_app->GetConsole().PrintError("could not write the model");
                return;
            }
            ForgetWeaponModels();
            RescanModels();
            m_app->GetConsole().Print("Imported " + std::to_string(imported.parts.size()) +
                                      " parts as " + args[2] +
                                      ". Open it with: editor " + args[2]);
        },
        "model_import <file.glb> <name> [size] [turn x y z]");

    console.RegisterCommand(
        "model_info", "Print a model's extents and sockets: model_info <name>",
        [this](const std::vector<std::string>& args)
        {
            Console& out = m_app->GetConsole();
            if (args.size() < 2)
            {
                out.PrintError("usage: model_info <name>");
                return;
            }
            ModelAsset model;
            const std::filesystem::path file = ModelPath(args[1]);
            if (file.empty() || !model.LoadFromFile(file))
            {
                out.PrintError("no model called " + args[1]);
                return;
            }
            glm::vec3 low{std::numeric_limits<float>::max()};
            glm::vec3 high{std::numeric_limits<float>::lowest()};
            size_t vertices = 0;
            for (const ModelPart& part : model.parts)
            {
                const glm::mat4 rest = part.LocalMatrix();
                for (const MeshVertex& vertex : part.mesh.vertices)
                {
                    const glm::vec3 at = glm::vec3(rest * glm::vec4(vertex.position, 1.0f));
                    low = glm::min(low, at);
                    high = glm::max(high, at);
                    ++vertices;
                }
            }
            char buffer[220];
            if (vertices == 0)
            {
                out.Print("no geometry");
            }
            else
            {
                std::snprintf(buffer, sizeof(buffer),
                              "%zu parts, %zu vertices, extents x %.3f..%.3f  y %.3f..%.3f  z "
                              "%.3f..%.3f  (size %.3f x %.3f x %.3f)",
                              model.parts.size(), vertices, low.x, high.x, low.y, high.y, low.z,
                              high.z, high.x - low.x, high.y - low.y, high.z - low.z);
                out.Print(buffer);
                PRED_LOG_INFO(Asset, "{}: {}", args[1], buffer);
            }
            for (const ModelSocket& socket : model.sockets)
            {
                std::snprintf(buffer, sizeof(buffer), "  socket %-10s %7.3f %7.3f %7.3f",
                              socket.name.c_str(), socket.position.x, socket.position.y,
                              socket.position.z);
                out.Print(buffer);
                PRED_LOG_INFO(Asset, "{}", buffer);
            }
        },
        "model_info <name>");

    console.RegisterCommand(
        "model_export",
        "Write a weapon's built-in shape out as an editable model: model_export <weapon> [model name]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                m_app->GetConsole().PrintError("usage: model_export <weapon> [model name]");
                return;
            }
            const WeaponDefinition* weapon = m_weaponData.Find(args[1]);
            if (weapon == nullptr)
            {
                m_app->GetConsole().PrintError("no such weapon: " + args[1]);
                return;
            }
            const std::string modelName = args.size() >= 3 ? args[2] : weapon->key;
            if (ExportWeaponModel(*weapon, modelName))
            {
                m_app->GetConsole().Print("Wrote model '" + modelName +
                                          "'. Open it with: editor " + modelName);
                m_app->GetConsole().Print("Add \"model\": \"" + modelName +
                                          "\" to the weapon in weapons.json to use it in the game.");
            }
        },
        "model_export <weapon> [model]");
#endif // PRED_DEV_TOOLS

    console.RegisterCommand(
        "look", "Point the view, for inspecting poses without a mouse: look <yaw> [pitch]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                m_app->GetConsole().PrintError("usage: look <yaw> [pitch]");
                return;
            }
            m_lookYaw = glm::radians(std::strtof(args[1].c_str(), nullptr));
            if (args.size() >= 3)
            {
                m_lookPitch = glm::radians(std::strtof(args[2].c_str(), nullptr));
            }
        },
        "look <yaw> [pitch]");

    // There were three of these, each registered over the last
    console.RegisterCommand("look_sun", "Point the view at the sun (its flare, its glow), or so many degrees right and up of it: look_sun [yaw] [pitch]",
                            [this](const std::vector<std::string>& args)
                            {
                                const Environment& environment = m_scene.GetEnvironment();
                                const glm::vec3 towards = -glm::normalize(glm::length(environment.skySunDirection) > 1.0e-6f ? environment.skySunDirection : environment.sunDirection);
                                const float up = std::asin(std::clamp(towards.y, -0.99f, 0.99f));
                                m_lookYaw = std::atan2(towards.x, -towards.z) + glm::radians(args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 0.0f);
                                m_lookPitch = up + glm::radians(args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f);
                                m_app->GetConsole().Print("The sun is " + std::to_string(static_cast<int>(glm::degrees(up))) + " degrees up");
                                for (size_t i = 0; i + 1 < std::size(environment.skyBodies); i += 2)
                                {
                                    const glm::vec4 place = environment.skyBodies[i];
                                    if (place.w <= 0.0f)
                                    {
                                        continue;
                                    }
                                    const float apart = glm::degrees(std::acos(std::clamp(glm::dot(glm::normalize(glm::vec3(place)), towards), -1.0f, 1.0f)));
                                    PRED_LOG_INFO(Gameplay, "look_sun: body {}: {:.1f} deg from the sun, {:.3f} deg across, brightness {:.2f}", i / 2, apart,
                                                  glm::degrees(place.w), glm::length(glm::vec3(place)));
                                }
                            });

    console.RegisterCommand("interact", "Press the interact key: use whatever the player is looking at",
                            [this](const std::vector<std::string>&) { PressInteract(); });

    console.RegisterCommand("voice_show", "Hold yourself as if talking, with no microphone: voice_show [seconds]",
                            [this](const std::vector<std::string>& args)
                            { m_voiceSendingFor = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 4.0f; });

    console.RegisterCommand("drop", "Drop the selected item in front of the player",
                            [this](const std::vector<std::string>&) { DropSelected(); });

    console.RegisterCommand("inventory", "Open or close the inventory panel",
                            [this](const std::vector<std::string>&)
                            {
                                m_inventoryOpen = !m_inventoryOpen && !DeviceOpen();
                                UpdateMouseCapture();
                            });

    console.RegisterCommand("audio_capture", "Keep what comes out of the speakers as wavs in Captures: audio_capture <seconds> [name]",
                            [this](const std::vector<std::string>& args)
                            {
                                m_audioCaptureName = args.size() >= 3 ? args[2] : "sound";
                                m_app->GetAudio().Capture(args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 5.0f);
                            });
    console.RegisterCommand("audio_voices", "Every sound playing now, and how the mix is doing",
                            [this](const std::vector<std::string>&)
                            {
                                Console& out = m_app->GetConsole();
                                const AudioEngine::Stats stats = m_app->GetAudio().GetStats();
                                std::vector<std::string> lines = m_app->GetAudio().Sounding();
                                lines.push_back(fmt::format("{} voices; ran dry {}, started afresh {}, cut short {}, limited {}", stats.voices,
                                                            stats.starved, stats.recovered, stats.stolen, stats.clipped));
                                for (const std::string& line : lines)
                                {
                                    out.Print(line);
                                    PRED_LOG_INFO(Audio, "{}", line);
                                }
                            });

    console.RegisterCommand(
        "sound_bake",
        "Render the placeholder sound library (Assets/Data/Sounds) into wavs in Assets/Audio: sound_bake [name]",
        [this](const std::vector<std::string>& args)
        {
            // Turns the designed sounds into files somebody can replace
            Console& out = m_app->GetConsole();
            const std::filesystem::path design = Paths::AssetsRoot() / "Data" / "Sounds";
            std::vector<std::string> problems;
            const std::vector<SoundPatch> patches = LoadSoundLibrary(design.string(), &problems);
            for (const std::string& problem : problems)
            {
                out.PrintError(problem);
            }
            const std::string only = args.size() >= 2 ? args[1] : std::string();

            int sounds = 0;
            int takes = 0;
            for (const SoundPatch& patch : patches)
            {
                if (!only.empty() && patch.name != only)
                {
                    continue;
                }
                const std::filesystem::path folder = Paths::AssetsRoot() / "Audio" / patch.name;
                std::error_code ec;
                std::filesystem::create_directories(folder, ec);
                for (int take = 0; take < 12; ++take)
                {
                    // Named for the sound itself
                    const std::string leaf = patch.name.substr(patch.name.find_last_of('/') + 1);
                    const std::filesystem::path target = folder / (leaf + "_" + std::to_string(take + 1) + ".wav");
                    if (take >= patch.variants)
                    {
                        std::filesystem::remove(target, ec);
                        continue;
                    }
                    const std::vector<uint8_t> bytes = SaveWav(RenderPatch(patch, take, 48000));
                    std::ofstream wav(target, std::ios::binary | std::ios::trunc);
                    if (!wav)
                    {
                        out.PrintError("Could not write " + target.string());
                        continue;
                    }
                    wav.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                    ++takes;
                }
                ++sounds;
            }
            out.Print(std::to_string(sounds) + " sound(s), " + std::to_string(takes) +
                      " take(s) written to Assets/Audio. They are loaded at the next start.");
        });

    console.RegisterCommand(
        "mic_probe", "List the recording devices and try to open the chosen one",
        [this](const std::vector<std::string>&)
        {
            // The settings panel says "microphone shut" when the device will not open
            Console& out = m_app->GetConsole();
            const std::vector<VoiceCapture::Device> devices = VoiceCapture::Devices();
            if (devices.empty())
            {
                out.PrintError("No recording devices at all. Windows may be denying microphone "
                               "access to this application: Settings > Privacy > Microphone.");
            }
            for (const VoiceCapture::Device& device : devices)
            {
                out.Print("  " + std::to_string(device.id) + "  " + device.name +
                          (static_cast<int>(device.id) == cv_voiceDevice.Get() ? "   <- chosen"
                                                                              : ""));
            }

            VoiceCapture probe;
            VoiceCapture::Settings settings;
            settings.sampleRate = 48000;
            settings.deviceId = static_cast<uint32_t>(std::max(cv_voiceDevice.Get(), 0));
            if (!probe.Start(settings))
            {
                out.PrintError("Could not open it: " + probe.Message());
                return;
            }
            out.Print("Opened. Say something and run this again to see whether it heard you.");
            probe.Stop();
        });

    console.RegisterCommand(
        "lobby_host", "Host a game and open its lobby, as the Start button does: lobby_host [name]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 2)
            {
                std::string name = args[1];
                for (size_t i = 2; i < args.size(); ++i)
                {
                    name += " " + args[i];
                }
                std::snprintf(m_lobbyName, sizeof(m_lobbyName), "%s", name.c_str());
            }
            StartHosting();
            PRED_LOG_INFO(Network, "lobby_host: {}", m_sessionMode == SessionMode::Host ? "hosting" : m_titleStatus);
        },
        "lobby_host [name]");

    console.RegisterCommand(
        "lobby_join", "Join a game by its code: lobby_join <code>",
        [this](const std::vector<std::string>& args)
        {
            uint32_t code = 0;
            if (args.size() < 2 || !EncodeLobbyCode(args[1], code))
            {
                m_app->GetConsole().PrintError("usage: lobby_join <six character code>");
                return;
            }
            JoinCode(code);
            PRED_LOG_INFO(Network, "lobby_join: {}", args[1]);
        },
        "lobby_join <code>");

    console.RegisterCommand(
        "lobby_start", "Leave the lobby for the game, as the host's Start button does",
        [this](const std::vector<std::string>&)
        {
            if (m_sessionMode == SessionMode::Host && m_inLobby)
            {
                StartTheGame();
            }
        });

    console.RegisterCommand(
        "lobby_state", "Say what the lobby is doing",
        [this](const std::vector<std::string>&)
        {
            const char* role = "none";
            switch (m_lobby.GetRole())
            {
            case LobbyClient::Role::Host: role = "host"; break;
            case LobbyClient::Role::Guest: role = "guest"; break;
            case LobbyClient::Role::None: break;
            }
            const char* state = "idle";
            switch (m_lobby.Status())
            {
            case LobbyClient::State::Resolving: state = "looking up the server"; break;
            case LobbyClient::State::Contacting: state = "asking the server"; break;
            case LobbyClient::State::Open: state = "open"; break;
            case LobbyClient::State::Punching: state = "punching through"; break;
            case LobbyClient::State::Reached: state = "reached the host"; break;
            case LobbyClient::State::Failed: state = "failed"; break;
            case LobbyClient::State::Idle: break;
            }
            const std::string line =
                std::string("lobby: ") + role + ", " + state + ", code " +
                (m_lobby.CodeText().empty() ? std::string("-") : m_lobby.CodeText()) + ", seen as " +
                m_lobby.SeenAs().ToString() + ", in lobby " + (m_inLobby ? "yes" : "no") + ", started " +
                (m_sessionMode == SessionMode::Host ? (m_host.Started() ? "yes" : "no")
                                                    : (m_client.HostStarted() ? "yes" : "no")) +
                (m_lobby.Message().empty() ? std::string() : " -- " + m_lobby.Message());
            m_app->GetConsole().Print(line);
            PRED_LOG_INFO(Network, "{}", line);
        });

    console.RegisterCommand(
        "lobby_use", "Use a lobby server for this run only, without saving it: lobby_use <web address> [stun host:port]",
        [](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                return;
            }
            g_lobbyOverride = args[1];
            g_stunOverride = args.size() > 2 ? args[2] : std::string();
            PRED_LOG_INFO(Network, "lobby_use: {} (STUN {})", g_lobbyOverride,
                          g_stunOverride.empty() ? std::string("the public ones") : g_stunOverride);
        },
        "lobby_use <web address> [stun host:port]");

    console.RegisterCommand("held", "Log all that is held now, to see that nothing builds up over a long session",
                            [this](const std::vector<std::string>&)
                            {
                                const bgfx::Stats* card = bgfx::getStats();
                                constexpr double kMb = 1024.0 * 1024.0;
                                const HeapUse heaps = SystemInfo::QueryHeaps();
                                PRED_LOG_INFO(Engine, "Held: {:.0f} MB private, {:.0f} MB in heaps, {:.0f} MB of it in use, {} meshes to be simplified",
                                              static_cast<double>(SystemInfo::QueryProcessMemory().privateBytes) / kMb,
                                              static_cast<double>(heaps.committedBytes) / kMb, static_cast<double>(heaps.heldBytes) / kMb, m_app->GetMeshes().LevelsWaiting());
                                PRED_LOG_INFO(Engine, "Held: {:.0f} MB, {} entities, {} meshes, {} bodies, buffers {} and {}, {} textures ({:.0f} MB), {} targets",
                                              static_cast<double>(SystemInfo::QueryProcessMemory().workingSetBytes) / kMb, m_scene.EntityCount(), m_app->GetMeshes().Count(),
                                              m_app->GetPhysics().GetStats().bodyCount, card->numVertexBuffers, card->numIndexBuffers, card->numTextures,
                                              static_cast<double>(card->textureMemoryUsed) / kMb, card->numFrameBuffers);
                            });
    console.RegisterCommand("scene_stats", "Print scene and mesh statistics",
                            [this](const std::vector<std::string>&)
                            {
                                const SceneRenderer::Stats& stats = m_app->GetSceneRenderer().LastStats();
                                char buffer[220];
                                std::snprintf(buffer, sizeof(buffer),
                                              "entities %zu   meshes %zu   submitted %zu   triangles %zu",
                                              m_scene.EntityCount(), m_app->GetMeshes().Count(),
                                              stats.meshesSubmitted, stats.trianglesSubmitted);
                                m_app->GetConsole().Print(buffer);
                                // By what drew them, the most first
                                PRED_LOG_INFO(Render, "{}", buffer);
                                const auto most = [&](const char* heading, const std::map<std::string, std::pair<size_t, size_t>>& byName, bool draws)
                                {
                                    std::vector<std::pair<std::string, std::pair<size_t, size_t>>> named(byName.begin(), byName.end());
                                    std::sort(named.begin(), named.end(), [draws](const auto& a, const auto& b)
                                              { return draws ? a.second.first > b.second.first : a.second.second > b.second.second; });
                                    size_t allDraws = 0;
                                    size_t allTriangles = 0;
                                    for (const auto& [name, count] : named)
                                    {
                                        allDraws += count.first;
                                        allTriangles += count.second;
                                    }
                                    std::snprintf(buffer, sizeof(buffer), "%s: %zu draws, %zu triangles", heading, allDraws, allTriangles);
                                    m_app->GetConsole().Print(buffer);
                                    PRED_LOG_INFO(Render, "{}", buffer);
                                    for (size_t i = 0; i < std::min<size_t>(named.size(), 14); ++i)
                                    {
                                        std::snprintf(buffer, sizeof(buffer), "  %-28s %6zu draws %9zu triangles", named[i].first.c_str(),
                                                      named[i].second.first, named[i].second.second);
                                        m_app->GetConsole().Print(buffer);
                                        PRED_LOG_INFO(Render, "{}", buffer);
                                    }
                                };
                                most("the picture, by triangles", stats.byName, false);
                                most("the picture, by draws", stats.byName, true);
                                most("shadows, by triangles", stats.shadowsByName, false);
                                most("shadows, by draws", stats.shadowsByName, true);
                                m_app->GetSceneRenderer().TrianglesByName(true);
                            });

    console.RegisterCommand("scene_look", "Name what is in the middle of the picture, the nearest first, by its box: scene_look [how far, metres]",
                            [this](const std::vector<std::string>& args)
                            {
                                const float far = args.size() > 1 ? std::strtof(args[1].c_str(), nullptr) : 60.0f;
                                const glm::vec3 way = -glm::transpose(glm::mat3(m_app->GetRenderer().ViewMatrix()))[2];
                                std::vector<std::pair<float, std::string>> found;
                                m_scene.ForEachMeshRenderer(
                                    [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
                                    {
                                        const Mesh* mesh = m_app->GetMeshes().Get(renderer.mesh);
                                        if (mesh == nullptr || !mesh->bounds.IsValid())
                                        {
                                            return;
                                        }
                                        const glm::quat turn = glm::inverse(transform.rotation);
                                        const glm::vec3 from = turn * (m_renderEye - transform.position);
                                        const glm::vec3 along = turn * way;
                                        const glm::vec3 a = (mesh->bounds.min * transform.scale - from) / (along + glm::vec3(1.0e-7f));
                                        const glm::vec3 b = (mesh->bounds.max * transform.scale - from) / (along + glm::vec3(1.0e-7f));
                                        const glm::vec3 lo = glm::min(a, b);
                                        const glm::vec3 hi = glm::max(a, b);
                                        const float in = std::max({lo.x, lo.y, lo.z});
                                        const float out = std::min({hi.x, hi.y, hi.z});
                                        if (in > 0.0f && in < out && in < far)
                                        {
                                            const glm::vec3 size = (mesh->bounds.max - mesh->bounds.min) * transform.scale;
                                            char line[260];
                                            std::snprintf(line, sizeof(line), "%6.2f m  %s  %.2f x %.2f x %.2f  at %.2f %.2f %.2f", in, m_scene.Name(entity).c_str(), size.x, size.y, size.z,
                                                          transform.position.x, transform.position.y, transform.position.z);
                                            found.emplace_back(in, line);
                                        }
                                    });
                                std::sort(found.begin(), found.end());
                                for (size_t i = 0; i < found.size() && i < 14; ++i)
                                {
                                    m_app->GetConsole().Print(found[i].second);
                                }
                            });
    console.RegisterCommand("scene_hide", "Leave out everything drawn whose name starts so, to see what it costs: scene_hide <start of a name> [0 to show it again]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2)
                                {
                                    return;
                                }
                                const bool show = args.size() > 2 && args[2] == "0";
                                int changed = 0;
                                m_scene.ForEachMeshRenderer(
                                    [&](Entity entity, const Transform&, const MeshRenderer&)
                                    {
                                        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity); renderer != nullptr && m_scene.Name(entity).rfind(args[1], 0) == 0)
                                        {
                                            // By its range, which nothing changes
                                            renderer->drawDistance = show ? 0.0f : 0.001f;
                                            ++changed;
                                        }
                                    });
                                m_app->GetConsole().Print(std::to_string(changed) + (show ? " shown" : " left out"));
                            });


}

void PredationGame::RegisterNetCommands()
{
    Console& console = m_app->GetConsole();

    console.RegisterCommand(
        "play", "Enter the world on your own, without a session",
        [this](const std::vector<std::string>&)
        {
            // The menu has no solo button any more, on purpose
            if (m_screen != Screen::Playing)
            {
                m_sessionMode = SessionMode::Offline;
                EnterWorld();
            }
        });

    console.RegisterCommand(
        "torch", "Switch the flashlight on or off",
        [this](const std::vector<std::string>&)
        {
            // Or, dead, the lamp on the drone
            if (m_supportDrone.Active())
            {
                m_supportDrone.lightOn = !m_supportDrone.lightOn;
                return;
            }
            m_torchOn = !m_torchOn && SuitWorn(LocalPlayerId());
        });

    console.RegisterCommand(
        "menu", "Show a page of the title screen: menu <root|browse|host|settings>",
        [this](const std::vector<std::string>& args)
        {
            // A menu page can be looked at without clicking through to it
            const std::string page = args.size() >= 2 ? args[1] : "root";
            // The pause menu is over the world
            if (page == "pause")
            {
                m_paused = true;
                m_wantMouseCaptured = false;
                m_settingsOpen = args.size() >= 3;
                m_settingsTab = args.size() >= 3 ? args[2] : std::string();
                return;
            }
            if (page == "root" || page == "solo" || page == "multiplayer")
            {
                m_titlePage = TitlePage::Root;
                m_titleMode = page == "solo" ? TitleMode::Solo : page == "multiplayer" ? TitleMode::Multiplayer : TitleMode::Choose;
            }
            else if (page == "browse")
            {
                m_titlePage = TitlePage::Browse;
            }
            else if (page == "host" || page == "new")
            {
                m_titlePage = TitlePage::NewCampaign;
            }
            else if (page == "load")
            {
                m_titlePage = TitlePage::LoadCampaign;
                m_campaignSlotsRead = false;
            }
            else if (page == "settings")
            {
                m_settingsOpen = true;
                // Which tab, capitalised the way the tab reads
                m_settingsTab = args.size() >= 3 ? args[2] : std::string();
            }
            else
            {
                m_app->GetConsole().PrintError("Unknown page. Try root, solo, multiplayer, browse, host or settings.");
                return;
            }
            m_screen = Screen::Title;
            m_titleStatus.clear();
        },
        "menu <root|solo|multiplayer|browse|host|settings [tab]|pause [settings tab]>");

    console.RegisterCommand("mp_open", "Open the game being played on your own to others (as one begun from MULTIPLAYER is)",
                            [this](const std::vector<std::string>&) { OpenToMultiplayer(); });
    console.RegisterCommand("lobby_open", "Open a game and wait in its lobby, as the host page's Host button does",
                            [this](const std::vector<std::string>&) { StartHosting(); });

    console.RegisterCommand(
        "host_lan", "Open a game on this network and go in, as the host page's Start button does",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() >= 2)
            {
                // Everything after the command
                std::string name = args[1];
                for (size_t i = 2; i < args.size(); ++i)
                {
                    name += " " + args[i];
                }
                std::snprintf(m_lobbyName, sizeof(m_lobbyName), "%s", name.c_str());
            }
            StartHosting();
            if (m_sessionMode != SessionMode::Host)
            {
                m_app->GetConsole().PrintError(m_titleStatus);
                return;
            }
            StartTheGame();
            m_app->GetConsole().Print("Hosting \"" + LobbyName() + "\" on port " +
                                      std::to_string(m_hostPort) +
                                      (m_beacon.Running() ? ", announced on this network"
                                                          : ", NOT announced: " + m_beacon.Message()));
            // The console's own output does not reach the log file
            PRED_LOG_INFO(Network, "host_lan: hosting \"{}\" on {}, announcing {}", LobbyName(),
                          m_hostPort, m_beacon.Running());
        },
        "host_lan [name]");

    console.RegisterCommand(
        "games", "List the games this machine can currently see",
        [this](const std::vector<std::string>&)
        {
            StartBrowsing();
            Console& out = m_app->GetConsole();
            const std::vector<LanLobby>& local = m_browser.Lobbies();
            out.Print("On this network: " + std::to_string(local.size()));
            for (const LanLobby& lobby : local)
            {
                const std::string line = "  " + lobby.name + "  " + lobby.address + ":" +
                                         std::to_string(lobby.port) + "  " +
                                         std::to_string(lobby.players) + "/" +
                                         std::to_string(lobby.maxPlayers);
                out.Print(line);
                PRED_LOG_INFO(Network, "games lan:{}", line);
            }
        });

    console.RegisterCommand(
        "snd", "Play a sound by name (Creature/growl, a take of it at random; or one file's), to hear it without making it happen: snd <name> [gain] [pitch]",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 2)
            {
                m_app->GetConsole().PrintError("snd <name> [gain] [pitch]");
                return;
            }
            AudioEngine& audio = m_app->GetAudio();
            SoundId sound = Sounds(args[1]).Pick();
            if (sound == kInvalidSound)
            {
                sound = audio.Find(args[1]);
            }
            if (sound == kInvalidSound)
            {
                m_app->GetConsole().PrintError("No sound called '" + args[1] + "'");
                return;
            }
            const float gain = args.size() > 2 ? std::strtof(args[2].c_str(), nullptr) : 1.0f;
            const float pitch = args.size() > 3 ? std::max(std::strtof(args[3].c_str(), nullptr), 0.05f) : 1.0f;
            PlaySound(sound, m_camera.position, gain, pitch, false);
            m_app->GetConsole().Print("Played " + args[1] +
                                      (audio.HasDevice() ? "" : " (no audio device, so silently)"));
        },
        "snd <name> [gain] [pitch]");

    console.RegisterCommand(
        "net_host", "Start hosting on a UDP port: net_host [port]",
        [this](const std::vector<std::string>& args)
        {
            StopSession();
            NetHost::Config config;
            config.port = args.size() > 1 ? static_cast<uint16_t>(std::strtoul(args[1].c_str(), nullptr, 10))
                                          : kDefaultPort;
            config.name = PlayerName();
            auto transport = CreateUdpTransport();
            transport->SetConditions(m_simulatedConditions);
            if (!m_host.Start(std::move(transport), config, m_app->GetPhysics(), m_player.Config(),
                              m_spawnPoint))
            {
                m_app->GetConsole().PrintError("Could not open UDP port " + std::to_string(config.port));
                return;
            }
            m_sessionMode = SessionMode::Host;
            // Hosting from the console at the menu should put you in the game
            m_host.SetStarted(true);
            EnterWorld();
            m_app->GetConsole().Print("Hosting on port " + std::to_string(config.port) + " for up to " +
                                      std::to_string(kMaxPlayers) + " players");
        });

    console.RegisterCommand(
        "net_join", "Join a host: net_join [address] [port]",
        [this](const std::vector<std::string>& args)
        {
            StopSession();
            const std::string address = args.size() > 1 ? args[1] : "127.0.0.1";
            const auto port = args.size() > 2
                                  ? static_cast<uint16_t>(std::strtoul(args[2].c_str(), nullptr, 10))
                                  : kDefaultPort;
            auto transport = CreateUdpTransport();
            transport->SetConditions(m_simulatedConditions);
            NetClient::Config config;
            if (!m_client.Connect(std::move(transport), address, port, PlayerName(), config, MyKey()))
            {
                m_app->GetConsole().PrintError("Could not reach " + address);
                return;
            }
            m_sessionMode = SessionMode::Client;
            m_player.SetDecidesDamage(false);
            m_app->GetConsole().Print("Joining " + address + ":" + std::to_string(port));
        });

    console.RegisterCommand("title", "Leave the game for the title screen, as the pause menu's quit does, or open its credits: title [credits]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() >= 2 && args[1] == "credits")
                                {
                                    m_titlePage = TitlePage::Credits;
                                    return;
                                }
                                ReturnToTitle();
                            });
    console.RegisterCommand("net_leave", "Leave the session, or stop hosting",
                            [this](const std::vector<std::string>&)
                            {
                                StopSession();
                                m_app->GetConsole().Print("Back to single player");
                            });

    console.RegisterCommand(
        "net_sim", "Simulate a bad connection: net_sim <latency ms> <jitter ms> <loss %>",
        [this](const std::vector<std::string>& args)
        {
            if (args.size() < 4)
            {
                m_app->GetConsole().PrintError("usage: net_sim <latency ms> <jitter ms> <loss %>");
                return;
            }
            m_simulatedConditions.latencyMs = std::strtof(args[1].c_str(), nullptr);
            m_simulatedConditions.jitterMs = std::strtof(args[2].c_str(), nullptr);
            m_simulatedConditions.lossPercent = std::strtof(args[3].c_str(), nullptr);

            Transport* transport = m_sessionMode == SessionMode::Host   ? m_host.GetTransport()
                                   : m_sessionMode == SessionMode::Client ? m_client.GetTransport()
                                                                          : nullptr;
            if (transport != nullptr)
            {
                transport->SetConditions(m_simulatedConditions);
            }
            m_app->GetConsole().Print("Simulating " + args[1] + " ms latency, " + args[2] +
                                      " ms jitter, " + args[3] + "% loss");
        });

    // For testing a game played together
    console.RegisterCommand(
        "mp_state", "What this machine thinks is shared: the map, the ship and its course, the site and its weather, the cinematic, the seats",
        [this](const std::vector<std::string>&)
        {
            const PlayerState& state = m_player.State();
            char line[600];
            std::snprintf(line, sizeof(line),
                          "mp_state %s: map %d (nav map held by %d, open %d); campaign %s body %d region %d landed %d underway %d target %d; ship orbiting %u ready %d travel %.1f; site %u built %d biome %s weather %s %.2f; cine %s %.1f; seat %d; me at %.1f %.1f %.1f %s; clock %.0f",
                          m_sessionMode == SessionMode::Host ? "host" : m_sessionMode == SessionMode::Client ? "client" : "solo", static_cast<int>(m_map), m_mapHolder == kNobody ? -1 : static_cast<int>(m_mapHolder), m_mapOpen ? 1 : 0,
                          m_campaignOpen ? "open" : "none", m_campaign.body, m_campaign.travel.region, m_campaign.landed ? 1 : 0,
                          m_campaign.travel.underway ? 1 : 0, m_campaign.travel.target, m_shipOrbiting, m_shipReady ? 1 : 0, m_shipTravel,
                          m_facility.Built() ? m_facility.Seed() : 0u, m_facility.Built() ? 1 : 0, m_facility.Built() ? m_facility.GetLook().biome.c_str() : "-",
                          m_facility.Built() ? m_facility.GetLook().weather.c_str() : "-", m_facility.Built() ? m_facility.GetLook().weatherAmount : 0.0f,
                          m_cine.Active() ? m_cine.Playing().name.c_str() : "-", m_cine.Active() ? m_cine.Time() : 0.0f, m_mySeat, state.position.x,
                          state.position.y, state.position.z, state.alive ? "alive" : "dead", m_campaign.clock);
            std::string all = line;
            all += fmt::format("; launch asked {} ramp shut {} over it in {:.0f} s, bay air {:.2f}", m_launchAsked ? 1 : 0, ShuttleShut(0) ? 1 : 0, Travel::SecondsToOver(m_campaign), m_ship.BayPressure());
            all += "; loose aboard";
            for (size_t i = 0; i < m_world.Pickups().size(); ++i)
            {
                const WorldObjects::Pickup& pickup = m_world.Pickups()[i];
                const Transform* where = pickup.alive ? m_scene.GetTransform(pickup.entity) : nullptr;
                const ItemDefinition* item = m_items.Get(pickup.item);
                if (where != nullptr && item != nullptr && ShipMap::Aboard(where->position))
                {
                    all += " " + std::to_string(i) + ":" + item->key + "x" + std::to_string(pickup.count);
                }
            }
            all += "; belt";
            for (int i = 0; i < m_inventory.SlotCount(); ++i)
            {
                const ItemDefinition* item = m_items.Get(m_inventory.At(i).item);
                all += m_inventory.At(i).IsEmpty() || item == nullptr ? std::string() : " " + item->key + "x" + std::to_string(m_inventory.At(i).count);
            }
            if (m_facility.Built())
            {
                std::map<std::string, int> kit;
                for (const WorldObjects::Pickup& pickup : m_world.Pickups())
                {
                    const Transform* where = pickup.alive ? m_scene.GetTransform(pickup.entity) : nullptr;
                    const ItemDefinition* item = m_items.Get(pickup.item);
                    if (where != nullptr && item != nullptr && m_facility.Shuttle().Aboard(where->position))
                    {
                        kit[item->key] += std::max(pickup.count, 1);
                    }
                }
                all += "; shuttle kit";
                for (const auto& [key, count] : kit)
                {
                    all += " " + key + ":" + std::to_string(count);
                }
                all += "; mission stage " + std::to_string(static_cast<int>(m_mission.stage)) + " progress " + std::to_string(m_mission.progress) +
                       " markers " + std::to_string(m_mission.markers) + " readings " + std::to_string(m_mission.readings);
                for (int m = 0; m < m_mission.markers; ++m)
                {
                    all += " m" + std::to_string(m) + "=" + std::to_string(m_mission.survey[static_cast<size_t>(m)].setup) + "/" +
                           std::to_string(m_mission.survey[static_cast<size_t>(m)].read);
                }
            }
            for (const LimpKind kind : {LimpKind::Player, LimpKind::Creature, LimpKind::Giant})
            {
                for (int id = 0; id < (kind == LimpKind::Giant ? 1 : 16); ++id)
                {
                    const LimpBody* body = LimpFor(kind, static_cast<uint8_t>(id));
                    if (body == nullptr)
                    {
                        continue;
                    }
                    const LimpPose pose = body->Pose(m_app->GetPhysics());
                    char limp[160];
                    const glm::vec3 last = pose.Valid() ? pose.at + pose.off.back() : pose.at;
                    std::snprintf(limp, sizeof(limp), "; limp %d-%d %.2f %.2f %.2f end %.2f %.2f %.2f", static_cast<int>(kind), id, pose.at.x, pose.at.y, pose.at.z, last.x, last.y, last.z);
                    all += limp;
                }
            }
            {
                int broken = 0;
                for (int w = 0; const FacilityMap::Glass* glass = m_facility.Window(w); ++w)
                {
                    broken += glass->broken ? 1 : 0;
                }
                all += "; windows broken " + std::to_string(broken) +
                       " air rushing " + std::to_string(m_airRushes.size());
            }
            // The giant, as drawn here
            if (m_giant)
            {
                const glm::vec3 at = m_giant->Position();
                const glm::vec3 head = m_giant->Head();
                char giant[200];
                std::snprintf(giant, sizeof(giant), "; giant %s at %.1f %.1f %.1f head %.1f %.1f %.1f", Giant::ModeName(m_giant->CurrentMode()), at.x, at.y, at.z,
                              head.x, head.y, head.z);
                all += giant;
                const std::vector<glm::vec3> strands = m_giant->StrandPoints();
                if (!strands.empty())
                {
                    const glm::vec3 tip = strands.back();
                    std::snprintf(giant, sizeof(giant), " strand tip %.1f %.1f %.1f", tip.x, tip.y, tip.z);
                    all += giant;
                }
            }
            m_app->GetConsole().Print(all);
            PRED_LOG_INFO(Network, "{}", all);
        });

    console.RegisterCommand(
        "net_status", "Print the state of the session",
        [this](const std::vector<std::string>&)
        {
            Console& out = m_app->GetConsole();
            out.Print(std::string("Session: ") + SessionModeName(m_sessionMode));
            if (m_sessionMode == SessionMode::Host)
            {
                out.Print("Clients: " + std::to_string(m_host.ConnectedCount()));
                out.Print("Starved ticks: " + std::to_string(m_host.StarvedTicks()));
            }
            else if (m_sessionMode == SessionMode::Client)
            {
                out.Print(m_client.Connected() ? "Connected as player " + std::to_string(m_client.PlayerId())
                                               : "Still trying to join");
                out.Print("Corrections: " + std::to_string(m_client.CorrectionCount()));
                out.Print("Ping: " + std::to_string(m_client.PingMs()) + " ms");
            }
        });
}

} // namespace pred
