// The support drone a dead player drives, as the game uses it

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Debug/FrameStats.h"
#include "Game/World/CaveWorks.h"
#include "Game/World/FacilityOutside.h"

#include <bgfx/bgfx.h>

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
    console.RegisterCommand("perf_report", "Average the frame's timings over some frames and log them: perf_report [frames] [plain: without timing the card view by view, which costs a little itself]",
                            [this](const std::vector<std::string>& args)
                            {
                                m_perfFramesLeft = args.size() >= 2 ? std::max(std::atoi(args[1].c_str()), 1) : 300;
                                m_perfFrames = 0;
                                m_perfTimings.clear();
                                m_perfTimingsWorst.clear();
                                m_perfGpuViews.clear();
                                m_perfFrameTimes.clear();
                                m_perfGpuTimes.clear();
                                m_perfGpuWorst.clear();
                                m_perfGpuWorstFrame = 0.0;
                                m_app->GetRenderer().SetProfiling(args.size() < 3 || args[2] != "plain");
                                m_perfHandOver = m_perfHandIdle = 0.0;
                                m_perfFrameMs = m_perfWorstMs = m_perfGpuMs = m_perfDraws = 0.0;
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
    console.RegisterCommand("site_stairs", "Stand at the foot of a stairwell of one of the site's buildings, facing up it: "
                            "site_stairs <building> <stairwell>",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                const size_t w = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= plan.buildings.size() || w >= plan.buildings[b].stairwells.size())
                                {
                                    m_app->GetConsole().PrintError("No such building or stairwell.");
                                    return;
                                }
                                const FacilityLayout& building = plan.buildings[b];
                                const FacilityLayout::Stairwell& well = building.stairwells[w];
                                const glm::vec2 low = well.alongX ? glm::vec2(well.rising ? well.min.x : well.max.x + 1, well.min.y + 0.5f)
                                                                  : glm::vec2(well.min.x + 0.5f, well.rising ? well.min.y : well.max.y + 1);
                                const glm::vec2 climb = well.alongX ? glm::vec2(well.rising ? 1.0f : -1.0f, 0.0f)
                                                                    : glm::vec2(0.0f, well.rising ? 1.0f : -1.0f);
                                const glm::vec3 at = FacilityMap::ToWorld(building, well.floor, low + climb * 0.2f);
                                m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                m_lookYaw = std::atan2(climb.x, -climb.y);
                                m_lookPitch = glm::radians(15.0f);
                            });
    console.RegisterCommand("site_ladder", "Stand in front of one of the site's ladders, facing it: site_ladder <ladder> [top]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::vector<Ladder>& ladders = m_facility.Ladders();
                                const size_t l = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                if (l >= ladders.size())
                                {
                                    m_app->GetConsole().PrintError("No such ladder: the site has " + std::to_string(ladders.size()) + ".");
                                    return;
                                }
                                const Ladder& ladder = ladders[l];
                                // At its foot, or on the floor it reaches where a climber steps off
                                const bool top = args.size() >= 3 && args[2] == "top";
                                const glm::vec3 at = top ? ladder.foot + ladder.out * (ladder.topOut + 0.3f) + glm::vec3(0.0f, ladder.height, 0.0f)
                                                         : ladder.foot + ladder.out * 1.6f;
                                m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                // Facing the wall it is on
                                m_lookYaw = std::atan2(-ladder.out.x, ladder.out.z);
                                PRED_LOG_INFO(Gameplay, "Ladder {} at {:.2f} {:.2f} {:.2f}, out {:.2f} {:.2f}", l, ladder.foot.x, ladder.foot.y, ladder.foot.z, ladder.out.x, ladder.out.z);
                                m_lookPitch = glm::radians(top ? -35.0f : 20.0f);
                            });
    console.RegisterCommand("site_lift", "Stand on the landing in front of one of the site's lifts at a stop, facing its doors: site_lift <lift> [stop] [in]",
                            [this](const std::vector<std::string>& args)
                            {
                                const size_t l = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                if (l >= m_lifts.Count())
                                {
                                    m_app->GetConsole().PrintError("No such lift: the site has " + std::to_string(m_lifts.Count()) + ".");
                                    return;
                                }
                                const FacilityMap::Lift& lift = m_lifts.Def(l);
                                const int stop = std::clamp(args.size() >= 3 ? std::atoi(args[2].c_str()) : 0, 0, static_cast<int>(lift.stops.size()) - 1);
                                // On the landing facing its doors
                                const bool in = args.size() >= 4 && args[3] == "in";
                                if (in)
                                {
                                    m_player.Teleport(m_lifts.CarFloor(l) + lift.out * 0.4f + glm::vec3(0.0f, 0.1f, 0.0f));
                                    m_lookYaw = std::atan2(lift.out.x, -lift.out.z);
                                }
                                else
                                {
                                    m_player.Teleport(m_lifts.Doorway(l, stop) + lift.out * 1.8f + glm::vec3(0.0f, 0.1f, 0.0f));
                                    m_lookYaw = std::atan2(-lift.out.x, lift.out.z);
                                }
                                m_lookPitch = glm::radians(5.0f);
                                PRED_LOG_INFO(Gameplay, "Lift {} ({} stops, building {}): at {}", l, lift.stops.size(), lift.building, m_lifts.StopName(l, stop));
                            });
    console.RegisterCommand("lift_call", "Press one of a site's lift's buttons for a stop, as if from inside it or at its call button: lift_call <lift> <stop>",
                            [this](const std::vector<std::string>& args)
                            {
                                const size_t l = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                if (!IsAuthority() || l >= m_lifts.Count() || args.size() < 3)
                                {
                                    m_app->GetConsole().PrintError("lift_call <lift> <stop>, on the host.");
                                    return;
                                }
                                PerformLiftInteraction(Lifts::Payload(l, std::atoi(args[2].c_str())), LocalPlayerId());
                            });
    console.RegisterCommand("site_room", "Go to the middle of a room of one of the site's buildings: site_room <building> <room>",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                const size_t r = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= plan.buildings.size() || r >= plan.buildings[b].rooms.size())
                                {
                                    m_app->GetConsole().PrintError("No such building or room.");
                                    return;
                                }
                                const FacilityLayout& building = plan.buildings[b];
                                const FacilityLayout::Room& room = building.rooms[r];
                                const glm::vec3 at = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f);
                                m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                const glm::vec3 lo = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.min));
                                const glm::vec3 hi = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.max + glm::ivec2(1)));
                                glm::vec2 outerMin;
                                glm::vec2 outerMax;
                                SitePlan::Footprint(building, 0.0f, outerMin, outerMax);
                                char corners[160];
                                std::snprintf(corners, sizeof(corners), ", from %.1f %.1f to %.1f %.1f (the building %.1f %.1f to %.1f %.1f)", lo.x, lo.z,
                                              hi.x, hi.z, outerMin.x, outerMin.y, outerMax.x, outerMax.y);
                                m_app->GetConsole().Print("Room " + std::to_string(r) + " of building " + std::to_string(b) + ", floor " +
                                                          std::to_string(room.floor) + (room.dark ? ", dark" : "") + corners);
                                PRED_LOG_INFO(Gameplay, "site_room: building {} room {} floor {}{}", b, r, room.floor, corners);
                            });
    console.RegisterCommand("site_door", "Put the free camera before a door, the n-th of its kind, and open or shut it: site_door <swing|slide|roll|airlock|stall|shower> [n] [open|shut] [back]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string kind = args.size() >= 2 ? args[1] : "swing";
                                int left = args.size() >= 3 ? std::atoi(args[2].c_str()) : 0;
                                for (size_t i = 0; i < m_world.DoorCount(); ++i)
                                {
                                    const WorldObjects::Door& door = m_world.Doors()[i];
                                    const std::string is = door.partner >= 0 ? "airlock" : door.slides ? "slide" : door.rollUp ? "roll" : door.panelOffset.x < 0.5f && std::none_of(m_world.HidingSpots().begin(), m_world.HidingSpots().end(), [&](const WorldObjects::HidingSpot& spot) { return spot.doorIndex == static_cast<int>(i); })
                                                             ? (door.panelOffset.x < 0.4f ? "stall" : "shower") : "swing";
                                    if (is != kind || door.panelOffset.y < 0.8f || left-- > 0)
                                    {
                                        continue;
                                    }
                                    const glm::quat turn = glm::angleAxis(door.closedYaw, glm::vec3(0.0f, 1.0f, 0.0f));
                                    const glm::vec3 middle = door.hinge + turn * door.panelOffset;
                                    const float side = args.size() >= 5 ? -1.0f : 1.0f;
                                    m_camera.position = middle + turn * glm::vec3(0.5f, 0.45f, side * (door.rollUp ? 6.0f : 2.3f));
                                    const glm::vec3 way = glm::normalize(middle - m_camera.position);
                                    m_cameraMode = CameraMode::Fly;
                                    m_lookYaw = std::atan2(way.x, -way.z);
                                    m_lookPitch = std::asin(way.y);
                                    PRED_LOG_INFO(Gameplay, "site_door: {} at {:.2f} {:.2f} {:.2f}, seen from {:.2f} {:.2f}", i, middle.x, middle.y, middle.z, m_camera.position.x, m_camera.position.z);
                                    if (args.size() >= 4)
                                    {
                                        m_world.GetDoor(static_cast<int>(i))->locked = false;
                                        m_world.SetDoorOpen(static_cast<int>(i), args[3] == "open", m_interactions);
                                    }
                                    return;
                                }
                                m_app->GetConsole().PrintError("No such door.");
                            });
    console.RegisterCommand("cam_light", "A lamp on the camera, so bright (0 off): cam_light <0-100>",
                            [this](const std::vector<std::string>& args) { m_cameraLight = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 10.0f; });
    console.RegisterCommand("site_find", "Put the free camera before something in the site's buildings, the n-th there is: site_find <window|catwalk|a prop's name> [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2)
                                {
                                    return;
                                }
                                int n = args.size() >= 3 ? std::atoi(args[2].c_str()) : 0;
                                int count = 0;
                                for (const FacilityLayout& building : m_facility.Plan().buildings)
                                {
                                    const FacilityMap::Blueprint drawn = FacilityMap::Draw(building);
                                    const auto look = [&](const glm::vec3& from, const glm::vec3& at)
                                    {
                                        if (count++ != n)
                                        {
                                            return;
                                        }
                                        const glm::vec3 way = glm::normalize(at - from);
                                        m_camera.position = from;
                                        m_cameraMode = CameraMode::Fly;
                                        m_lookYaw = std::atan2(way.x, -way.z);
                                        m_lookPitch = std::asin(way.y);
                                        PRED_LOG_INFO(Gameplay, "site_find: {} {} at {:.1f} {:.1f} {:.1f}", args[1], n, at.x, at.y, at.z);
                                    };
                                    if (args[1] == "window")
                                    {
                                        for (const FacilityMap::Piece& pane : drawn.indoorPanes)
                                        {
                                            const glm::vec3 out = pane.size.x < pane.size.z ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
                                            const glm::vec3 along{out.z, 0.0f, out.x};
                                            look(pane.centre + out * 1.2f - along * 1.6f, pane.centre);
                                            look(pane.centre - out * 1.2f - along * 1.6f, pane.centre);
                                        }
                                        continue;
                                    }
                                    for (const FacilityMap::Dressing& each : drawn.furnishing)
                                    {
                                        if (each.form == FacilityMap::Dressing::Form::Model && each.text == args[1])
                                        {
                                            const bool hung = each.centre.y - building.origin.y - FacilityLayout::kStorey * std::floor((each.centre.y - building.origin.y) / FacilityLayout::kStorey) > 1.2f;
                                            look(each.centre + each.rotation * glm::vec3(0.7f, hung ? -0.3f : 1.6f, -1.9f), each.centre + glm::vec3(0.0f, hung ? -0.4f : 0.5f, 0.0f));
                                        }
                                    }
                                    if (args[1] == "catwalk")
                                    {
                                        for (const Ladder& ladder : drawn.ladders)
                                        {
                                            look(ladder.foot + ladder.out * 5.0f + glm::vec3(0.0f, ladder.height + 1.6f, 0.0f), ladder.foot + glm::vec3(0.0f, ladder.height + 0.6f, 0.0f));
                                        }
                                    }
                                }
                                m_app->GetConsole().Print(args[1] + ": " + std::to_string(count));
                                PRED_LOG_INFO(Gameplay, "site_find: {} of {}", count, args[1]);
                            });
    console.RegisterCommand("site_flooded", "Go to the biggest room standing in water in a flooded building of the site (site_flood on builds one): site_flooded [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                size_t n = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                for (size_t b = 0; b < plan.buildings.size(); ++b)
                                {
                                    const FacilityLayout& building = plan.buildings[b];
                                    if (building.flooded < 0 || n-- > 0)
                                    {
                                        continue;
                                    }
                                    // The biggest room on the floor the water stands on
                                    const FacilityLayout::Room* best = nullptr;
                                    for (const FacilityLayout::Room& room : building.rooms)
                                    {
                                        const glm::ivec2 size = room.max - room.min + glm::ivec2(1);
                                        if (room.floor == building.flooded && (best == nullptr || size.x * size.y > (best->max.x - best->min.x + 1) * (best->max.y - best->min.y + 1)))
                                        {
                                            best = &room;
                                        }
                                    }
                                    if (best == nullptr)
                                    {
                                        break;
                                    }
                                    const glm::vec3 at = FacilityMap::ToWorld(building, best->floor, glm::vec2(best->min + best->max + glm::ivec2(1)) * 0.5f);
                                    m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                    char where[120];
                                    std::snprintf(where, sizeof(where), "Building %zu, floor %d, water %.2f m deep; the room's middle %.1f %.1f %.1f", b, building.flooded,
                                                  building.floodDepth, at.x, at.y, at.z);
                                    m_app->GetConsole().Print(where);
                                    PRED_LOG_INFO(Gameplay, "site_flooded: {}", where);
                                    return;
                                }
                                m_app->GetConsole().PrintError("No flooded building here (site_flood on, then test_site, builds one).");
                            });
    console.RegisterCommand("sky_companion", "See a second sun in the sky here, as a binary system has one: sky_companion <close|far|none>",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string kind = args.size() >= 2 ? args[1] : std::string("close");
                                m_debugCompanion = kind == "close" ? 1 : kind == "far" ? 2 : 0;
                            });
    console.RegisterCommand("site_ruin", "Print where the half-fallen buildings of the site broke, for cam_pos: site_ruin",
                            [this](const std::vector<std::string>&)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                bool any = false;
                                for (size_t b = 0; b < plan.buildings.size(); ++b)
                                {
                                    const FacilityLayout& building = plan.buildings[b];
                                    if (!building.ruin.Has())
                                    {
                                        continue;
                                    }
                                    const glm::vec3 lo = FacilityMap::ToWorld(building, building.ground, glm::vec2(building.ruin.min));
                                    const glm::vec3 hi = FacilityMap::ToWorld(building, building.ground, glm::vec2(building.ruin.max + glm::ivec2(1)));
                                    const glm::vec3 mid = FacilityMap::ToWorld(building, building.ground, glm::vec2(building.width, building.depth) * 0.5f);
                                    char where[200];
                                    std::snprintf(where, sizeof(where), "Building %zu: ruin %.1f %.1f %.1f to %.1f %.1f; building middle %.1f %.1f", b, lo.x, lo.y, lo.z, hi.x, hi.z, mid.x, mid.z);
                                    m_app->GetConsole().Print(where);
                                    PRED_LOG_INFO(Gameplay, "site_ruin: {}", where);
                                    any = true;
                                }
                                if (!any)
                                {
                                    m_app->GetConsole().PrintError("No half-fallen building here (test_site ... ruin builds one).");
                                }
                            });
    console.RegisterCommand("site_corridor","Stand in a corridor of one of the site's buildings, looking down its longest way: site_corridor <building> [n] [junction] (junction: only where three or four ways meet)",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                size_t n = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= plan.buildings.size())
                                {
                                    m_app->GetConsole().PrintError("No such building.");
                                    return;
                                }
                                const FacilityLayout& building = plan.buildings[b];
                                const auto corridor = [&](int f, glm::ivec2 c)
                                {
                                    return c.x >= 0 && c.y >= 0 && c.x < building.width && c.y < building.depth &&
                                           building.At(f, c.x, c.y) == FacilityLayout::Cell::Corridor;
                                };
                                for (int f = 0; f < building.floors; ++f)
                                {
                                    for (int z = 0; z < building.depth; ++z)
                                    {
                                        for (int x = 0; x < building.width; ++x)
                                        {
                                            const bool junction = args.size() >= 4 && args[3] == "junction";
                                            const int meets = corridor(f, {x + 1, z}) + corridor(f, {x - 1, z}) + corridor(f, {x, z + 1}) + corridor(f, {x, z - 1});
                                            if (!corridor(f, {x, z}) || (junction && meets < 3) || n-- > 0)
                                            {
                                                continue;
                                            }
                                            // Which way the most of it runs on from here
                                            const glm::ivec2 ways[] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
                                            int best = 0;
                                            int longest = -1;
                                            for (int w = 0; w < 4; ++w)
                                            {
                                                int run = 0;
                                                while (corridor(f, glm::ivec2(x, z) + ways[w] * (run + 1)))
                                                {
                                                    ++run;
                                                }
                                                if (run > longest)
                                                {
                                                    longest = run;
                                                    best = w;
                                                }
                                            }
                                            const glm::vec3 at = FacilityMap::ToWorld(building, f, glm::vec2(x, z) + glm::vec2(0.5f));
                                            m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                            m_lookYaw = glm::radians(90.0f * static_cast<float>(best));
                                            m_lookPitch = 0.0f;
                                            PRED_LOG_INFO(Gameplay, "site_corridor: building {} floor {} cell {} {}, looking down {} cells", b, f, x, z, longest);
                                            return;
                                        }
                                    }
                                }
                                m_app->GetConsole().PrintError("It has no corridor that far on.");
                            });
    console.RegisterCommand("site_vent", "Stand in front of a mouth of one of the site's buildings' crawlspaces, facing its hatch: site_vent <building> [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                size_t n = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= plan.buildings.size())
                                {
                                    m_app->GetConsole().PrintError("No such building.");
                                    return;
                                }
                                const FacilityLayout& building = plan.buildings[b];
                                for (const FacilityLayout::Duct& duct : building.ducts)
                                {
                                    for (const FacilityLayout::Mouth& mouth : duct.mouths)
                                    {
                                        if (n-- > 0)
                                        {
                                            continue;
                                        }
                                        // A couple of metres out from it into the room, looking back at it
                                        const glm::vec2 out = glm::vec2(mouth.open - mouth.duct);
                                        const glm::vec3 at = FacilityMap::ToWorld(building, duct.floor, glm::vec2(mouth.open) + glm::vec2(0.5f) + out * 0.3f);
                                        m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                        m_lookYaw = std::atan2(-out.x, out.y);
                                        m_lookPitch = glm::radians(-15.0f);
                                        const glm::vec3 inside = FacilityMap::ToWorld(building, duct.floor, glm::vec2(mouth.duct) + glm::vec2(0.5f));
                                        PRED_LOG_INFO(Gameplay, "site_vent: building {} floor {} mouth at cell {} {}, the duct behind it at {:.2f} {:.2f} {:.2f}", b,
                                                      duct.floor, mouth.open.x, mouth.open.y, inside.x, inside.y, inside.z);
                                        return;
                                    }
                                }
                                m_app->GetConsole().PrintError("It has no crawlspace mouth that far on.");
                            });
    console.RegisterCommand("site_drop", "Stand under one of the site's ceiling vents (FacilityLayout::drops), looking up at it -- or in the duct over it: site_drop [n] [top]",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                size_t n = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                const bool top = args.size() >= 3 && args[2] == "top";
                                for (size_t b = 0; b < plan.buildings.size(); ++b)
                                {
                                    for (const FacilityLayout::Drop& drop : plan.buildings[b].drops)
                                    {
                                        if (n-- > 0)
                                        {
                                            continue;
                                        }
                                        const glm::vec2 middle = glm::vec2(drop.cell) + glm::vec2(0.5f);
                                        const glm::vec3 over = FacilityMap::ToWorld(plan.buildings[b], drop.floor, middle);
                                        const glm::vec3 under = FacilityMap::ToWorld(plan.buildings[b], drop.floor - 1, middle);
                                        // Under it, a step to one side, looking up at it
                                        m_player.Teleport((top ? over + glm::vec3(0.0f, 0.05f, 0.9f) : under + glm::vec3(0.0f, 0.1f, 0.9f)));
                                        m_lookYaw = 0.0f;
                                        m_lookPitch = glm::radians(top ? -45.0f : 60.0f);
                                        PRED_LOG_INFO(Gameplay, "site_drop: building {} from floor {} at {:.1f} {:.1f} {:.1f} down to {:.1f}", b, drop.floor, over.x, over.y, over.z, under.y);
                                        return;
                                    }
                                }
                                m_app->GetConsole().PrintError("No ceiling vent that far on.");
                            });
    console.RegisterCommand("site_fitting", "Look at a piece of furniture in one of the site's buildings, the free camera in front of it: site_fitting <kind> [n] [metres out] [pitch] -- "
                            "reception, seat, plantpot, noticeboard, desk, cabinet, console, wallscreen, labbench, fumehood, bed, bunk, table, counter, "
                            "cooker, fridge, basin, toilet, shower, medbed, shelving, pallet, workbench, drum, generator, pump, rack, racking, terminal, mirror, "
                            "suitrack, chamber, tank",
                            [this](const std::vector<std::string>& args)
                            {
                                // In the order of FacilityLayout::Fitting
                                static const char* const kKinds[] = {"reception", "seat",     "plantpot",  "noticeboard", "desk",   "cabinet",
                                                                     "console",   "wallscreen", "labbench", "fumehood",    "bed",    "bunk",
                                                                     "table",     "counter",  "cooker",    "fridge",      "basin",  "toilet",
                                                                     "shower",    "medbed",   "shelving",  "pallet",      "workbench", "drum",
                                                                     "generator", "pump",     "rack",      "racking",     "terminal", "mirror",
                                                                     "suitrack",  "chamber",  "tank"};
                                const std::string wanted = args.size() >= 2 ? args[1] : std::string();
                                const auto kind = std::find(std::begin(kKinds), std::end(kKinds), wanted);
                                if (kind == std::end(kKinds))
                                {
                                    m_app->GetConsole().PrintError("No such kind of furniture.");
                                    return;
                                }
                                const auto fitting = static_cast<FacilityLayout::Fitting>(kind - std::begin(kKinds));
                                size_t n = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                const SitePlan& plan = m_facility.Plan();
                                for (size_t b = 0; b < plan.buildings.size(); ++b)
                                {
                                    for (const FacilityLayout::Fitted& fitted : plan.buildings[b].fittings)
                                    {
                                        if (fitted.kind != fitting || n-- > 0)
                                        {
                                            continue;
                                        }
                                        // Over two metres out in front of it, at eye height, looking down at it
                                        const glm::vec3 at = FacilityMap::ToWorld(plan.buildings[b], fitted.floor, fitted.at);
                                        const glm::vec3 facing{-std::sin(fitted.yaw), 0.0f, -std::cos(fitted.yaw)};
                                        const float out = args.size() >= 4 ? std::strtof(args[3].c_str(), nullptr) : 2.4f;
                                        m_camera.position = at + facing * out + glm::vec3(0.0f, 1.7f, 0.0f);
                                        m_cameraMode = CameraMode::Fly;
                                        m_lookYaw = glm::pi<float>() - fitted.yaw;
                                        m_lookPitch = glm::radians(args.size() >= 5 ? std::strtof(args[4].c_str(), nullptr) : -25.0f);
                                        PRED_LOG_INFO(Gameplay, "site_fitting: {} in building {} floor {} at {:.1f} {:.1f} {:.1f}, {}", wanted, b, fitted.floor, at.x,
                                                      at.y, at.z, fitted.wall ? "against a wall" : "out in the room");
                                        return;
                                    }
                                }
                                m_app->GetConsole().PrintError("The site has no more of those.");
                            });
    console.RegisterCommand("look_lamp", "Look at a lit lamp of a kind, the free camera a little way off it and below: look_lamp <ceiling|wall|emergency|flood|area> [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string wanted = args.size() >= 2 ? args[1] : "ceiling";
                                int n = args.size() >= 3 ? std::max(std::atoi(args[2].c_str()), 0) : 0;
                                for (const LevelLights::Light& light : m_levelLights.Lights())
                                {
                                    if (light.spill || light.parent >= 0 || light.level <= 0.05f || wanted != LightKindName(light.kind) || n-- > 0)
                                    {
                                        continue;
                                    }
                                    // Out along where it shines and a little to the side
                                    const glm::vec3 side = glm::normalize(glm::cross(light.direction, std::abs(light.direction.y) > 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f)
                                                                                                                                        : glm::vec3(0.0f, 1.0f, 0.0f)));
                                    m_camera.position = light.position + light.direction * 1.4f + side * 0.9f;
                                    const glm::vec3 back = glm::normalize(light.position - m_camera.position);
                                    m_cameraMode = CameraMode::Fly;
                                    m_lookYaw = std::atan2(back.x, -back.z);
                                    m_lookPitch = std::asin(std::clamp(back.y, -1.0f, 1.0f));
                                    PRED_LOG_INFO(Gameplay, "look_lamp: {} at {:.1f} {:.1f} {:.1f}", wanted, light.position.x, light.position.y, light.position.z);
                                    return;
                                }
                                m_app->GetConsole().PrintError("No more lit lamps of that kind.");
                            });
    console.RegisterCommand("lamps_near", "List the lit lamps within a distance of where you stand (what kind, how lit, how far), and log what they light: lamps_near [metres]",
                            [this](const std::vector<std::string>& args)
                            {
                                const float reach = args.size() >= 2 ? std::max(std::strtof(args[1].c_str(), nullptr), 1.0f) : 12.0f;
                                const glm::vec3 here = m_player.State().position;
                                int count = 0;
                                for (const LevelLights::Light& light : m_levelLights.Lights())
                                {
                                    if (light.level <= 0.01f || glm::distance(light.position, here) > reach)
                                    {
                                        continue;
                                    }
                                    ++count;
                                    char line[160];
                                    std::snprintf(line, sizeof(line), "%-9s %-8s circuit %d  lit %.2f  %.1f m", LightKindName(light.kind), LightMoodName(light.mood),
                                                  light.circuit, light.level, glm::distance(light.position, here));
                                    m_app->GetConsole().Print(line);
                                    PRED_LOG_INFO(Gameplay, "lamps_near: {} at {:.1f} {:.1f} {:.1f} range {:.1f} lit {:.2f} bounce {:.2f} circuit {}{}{} bounds {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f}",
                                                  LightKindName(light.kind), light.position.x, light.position.y, light.position.z, light.range, light.level, light.bounce,
                                                  light.circuit, light.spill ? " spill" : "", light.bounded ? " bounded" : "", light.boundsMin.x, light.boundsMin.y, light.boundsMin.z,
                                                  light.boundsMax.x, light.boundsMax.y, light.boundsMax.z);
                                }
                                PRED_LOG_INFO(Gameplay, "lamps_near: {} within {:.0f} m of {:.1f} {:.1f} {:.1f}, the ground there {:.2f}", count, reach, here.x, here.y, here.z,
                                              m_facility.Built() ? m_facility.Terrain().Height(here.x, here.z) : 0.0f);
                            });
    console.RegisterCommand("site_exit", "Stand just inside a way out of one of the site's buildings, facing out: site_exit <building> [exit]",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                const size_t e = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= plan.buildings.size() || e >= plan.buildings[b].exits.size())
                                {
                                    m_app->GetConsole().PrintError("No such building or way out.");
                                    return;
                                }
                                const FacilityLayout& building = plan.buildings[b];
                                const FacilityLayout::Exit& exit = building.exits[e];
                                // Sides: 0 the -x wall, 1 the +x, 2 the -z, 3 the +z
                                const float yaw = exit.side == 0 ? 270.0f : exit.side == 1 ? 90.0f : exit.side == 2 ? 0.0f : 180.0f;
                                const glm::vec3 at = FacilityMap::ToWorld(building, building.ground, glm::vec2(exit.cell) + glm::vec2(0.5f));
                                m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                m_lookYaw = glm::radians(yaw);
                                m_lookPitch = 0.0f;
                                PRED_LOG_INFO(Gameplay, "site_exit: building {} exit {} at {:.1f} {:.1f} {:.1f}, facing yaw {:.0f}", b, e, at.x, at.y, at.z,
                                              yaw);
                            });
    console.RegisterCommand("site_window", "Stand in the room behind one of the site's windows, looking out of it: site_window [n] [break]",
                            [this](const std::vector<std::string>& args)
                            {
                                const size_t wanted = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                size_t n = 0;
                                for (const FacilityLayout& building : m_facility.Plan().buildings)
                                {
                                    for (const FacilityOutside::Window& window : FacilityOutside::Windows(building))
                                    {
                                        if (!window.open || n++ != wanted)
                                        {
                                            continue;
                                        }
                                        // Sides: 0 the -x wall, 1 the +x, 2 the -z, 3 the +z
                                        const bool alongX = window.side >= 2;
                                        const float line = (alongX ? building.origin.z : building.origin.x) + static_cast<float>(window.line) * FacilityLayout::kCell;
                                        const float along = (window.a + window.b) * 0.5f;
                                        const glm::vec3 out = window.side == 0 ? glm::vec3(-1, 0, 0) : window.side == 1 ? glm::vec3(1, 0, 0) : window.side == 2 ? glm::vec3(0, 0, -1) : glm::vec3(0, 0, 1);
                                        const glm::vec3 wall = alongX ? glm::vec3(along, 0.0f, line) : glm::vec3(line, 0.0f, along);
                                        const float floorY = building.origin.y + static_cast<float>(window.floor) * FacilityLayout::kStorey;
                                        const glm::vec3 at = glm::vec3(wall.x, floorY + 0.1f, wall.z) - out * 2.0f;
                                        m_player.Teleport(at);
                                        m_lookYaw = std::atan2(out.x, -out.z);
                                        m_lookPitch = 0.0f;
                                        if (args.size() >= 3 && args[2] == "break" && IsAuthority())
                                        {
                                            const glm::vec3 pane = wall + glm::vec3(0.0f, floorY + 1.4f, 0.0f);
                                            BreakWindow(WindowNear(pane, 2.0f, true, true), pane, -out * 5.0f, -1);
                                        }
                                        PRED_LOG_INFO(Gameplay, "site_window {}: at {:.1f} {:.1f} {:.1f}, looking out of the {} wall", wanted, at.x, at.y, at.z, window.side);
                                        return;
                                    }
                                }
                                m_app->GetConsole().PrintError("No such window: the site has " + std::to_string(n) + " that look out.");
                            });
    console.RegisterCommand("site_windsock", "Stand a little way off the site's windsock, looking up at it: site_windsock",
                            [this](const std::vector<std::string>&)
                            {
                                const glm::vec3 pivot = m_facility.WindsockPivot();
                                if (glm::length(pivot) <= 0.0f)
                                {
                                    m_app->GetConsole().PrintError("The site has no windsock.");
                                    return;
                                }
                                // From the pad's side
                                const glm::vec3 pad = m_facility.Plan().landing;
                                const glm::vec3 at = pivot + glm::normalize(glm::vec3(pad.x - pivot.x, 0.0f, pad.z - pivot.z) + glm::vec3(1.0e-4f, 0.0f, 0.0f)) * 8.0f;
                                m_player.Teleport(glm::vec3(at.x, m_facility.Terrain().Height(at.x, at.z) + 0.1f, at.z));
                                // The free camera there too, where it is in use
                                const glm::vec3 eye{at.x, m_facility.Terrain().Height(at.x, at.z) + 1.7f, at.z};
                                const glm::vec3 way = glm::normalize(pivot - eye);
                                if (m_cameraMode == CameraMode::Fly)
                                {
                                    m_camera.position = eye;
                                }
                                m_lookYaw = std::atan2(way.x, -way.z);
                                m_lookPitch = std::asin(way.y);
                            });
    console.RegisterCommand("site_ice", "Stand on the sound ice beside one of the site's thin places, facing it: site_ice [n]; site_ice [n] <0 to 1>: cracked that far, 1 gone",
                            [this](const std::vector<std::string>& args)
                            {
                                std::vector<SiteMap::IcePlace>& places = m_facility.Ice();
                                if (places.empty())
                                {
                                    m_app->GetConsole().PrintError("No thin ice here.");
                                    return;
                                }
                                const size_t k = args.size() > 1 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) % places.size() : 0;
                                if (args.size() > 2 && IsAuthority())
                                {
                                    places[k].ice.strain = std::clamp(static_cast<float>(std::atof(args[2].c_str())), 0.0f, 1.0f);
                                    ShareIce(static_cast<int>(k), -1, false);
                                    return;
                                }
                                const ThinIce& ice = places[k].ice;
                                const glm::vec2 bank = ice.Bank(ice.at + glm::vec2(0.0f, 1.0f), 2.0f);
                                m_player.Teleport({bank.x, m_facility.Terrain().WaterLevel() + 0.05f, bank.y});
                                m_lookYaw = std::atan2(ice.at.x - bank.x, -(ice.at.y - bank.y));
                                m_lookPitch = -0.35f;
                                PRED_LOG_INFO(Gameplay, "site_ice: place {} of {} at {:.1f} {:.1f}, {:.1f} across, holds {:.2f}", k, places.size(), ice.at.x, ice.at.y, ice.reach * 2.0f, ice.holds);
                            });
    console.RegisterCommand("site_ravine", "Stand at a way over the site's ravine: site_ravine [n]; site_ravine <n> down: in it, looking along; site_ravine <n> by: at its edge, seeing the way over",
                            [this](const std::vector<std::string>& args)
                            {
                                const SiteTerrain::Ravine& ravine = m_facility.Terrain().GetRavine();
                                if (ravine.spans.empty())
                                {
                                    m_app->GetConsole().PrintError("No ravine here.");
                                    return;
                                }
                                const SiteTerrain::Span& span = ravine.spans[(args.size() > 1 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) : 0) % ravine.spans.size()];
                                const glm::vec2 over = glm::normalize(span.b - span.a);
                                const glm::vec2 along{-over.y, over.x};
                                const std::string how = args.size() > 2 ? args[2] : "";
                                const glm::vec2 middle = (span.a + span.b) * 0.5f;
                                const glm::vec2 at = how == "down" ? middle - along * 16.0f : how == "by" ? span.a - along * 14.0f : span.a - over * 2.0f;
                                const glm::vec2 to = (how.empty() ? span.b : middle) - at;
                                m_player.Teleport({at.x, m_facility.Terrain().Height(at.x, at.y) + 0.3f, at.y});
                                m_lookYaw = std::atan2(to.x, -to.y);
                                m_lookPitch = how == "down" ? 0.25f : how == "by" ? -0.3f : -0.25f;
                            });
    console.RegisterCommand("site_ore", "Stand so far from an outcrop of ore, facing it: site_ore [n] [metres]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_deposits.empty())
                                {
                                    m_app->GetConsole().PrintError("No ore here.");
                                    return;
                                }
                                const size_t k = args.size() > 1 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) % m_deposits.size() : 0;
                                const float off = args.size() > 2 ? static_cast<float>(std::atof(args[2].c_str())) : 6.0f;
                                const glm::vec3& at = m_deposits[k].at;
                                m_player.Teleport({at.x, m_facility.Terrain().GroundHeight(at.x, at.z + off) + 0.1f, at.z + off});
                                m_lookYaw = 0.0f;
                                m_lookPitch = -0.1f;
                                PRED_LOG_INFO(Gameplay, "Ore {}: {}, {} left", k, m_deposits[k].key, m_deposits[k].units);
                            });
    console.RegisterCommand("site_gas", "Stand in a room with gas leaking: site_gas [n]; site_gas <n> light: and it is lit",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_gas.empty())
                                {
                                    m_app->GetConsole().PrintError("No gas leaking here.");
                                    return;
                                }
                                const size_t k = args.size() > 1 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) % m_gas.size() : 0;
                                if (args.size() > 2)
                                {
                                    LightGas(static_cast<int>(k), -1);
                                    return;
                                }
                                const GasLeak& leak = m_gas[k].leak;
                                const glm::vec3 middle = leak.Middle();
                                m_player.Teleport({middle.x, leak.min.y + 0.05f, middle.z});
                                m_lookYaw = std::atan2(leak.at.x - middle.x, -(leak.at.z - middle.z));
                                m_lookPitch = -0.15f;
                            });
    console.RegisterCommand("site_geyser", "Stand by one of the site's vents or geysers: site_geyser [n]; site_geyser <n> <metres>: so far off; a geyser is put on to where it is about to go up",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::vector<Vents::Vent>& vents = m_facility.GetVents();
                                if (vents.empty())
                                {
                                    m_app->GetConsole().PrintError("No vents here.");
                                    return;
                                }
                                const size_t k = args.size() > 1 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) % vents.size() : 0;
                                const Vents::Vent& vent = vents[k];
                                const float off = args.size() > 2 ? static_cast<float>(std::atof(args[2].c_str())) : 7.0f;
                                const glm::vec2 at{vent.at.x, vent.at.z + off};
                                m_player.Teleport({at.x, m_facility.Terrain().GroundHeight(at.x, at.y) + 0.1f, at.y});
                                m_lookYaw = 0.0f;
                                m_lookPitch = 0.1f;
                                if (vent.every > 0.0f && IsAuthority())
                                {
                                    m_campaign.clock += vent.every - Vents::Blowing(vent, m_campaign.clock).age - 1.0;
                                }
                                PRED_LOG_INFO(Gameplay, "site_vent: {} of {} at {:.1f} {:.1f}, strength {:.2f}, goes up every {:.0f} s", k, vents.size(), vent.at.x, vent.at.z, vent.strength, vent.every);
                            });
    console.RegisterCommand("site_cave", "Stand at the end of an adit out to one of the site's caves, facing into the cave: site_cave [n] [adit] [back] (adit 0 the mine's, 1 on another building's joined to it; back: from the cave); "
                            "site_cave [n] water: over the water in its lowest chamber, if it is flooded; site_cave [n] dug <0 to 1>: so far along its track; site_cave [n] sink: beside where its roof has fallen in",
                            [this](const std::vector<std::string>& args)
                            {
                                const SitePlan& plan = m_facility.Plan();
                                const size_t c = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                if (c >= plan.caves.size())
                                {
                                    m_app->GetConsole().PrintError("No such cave: the site has " + std::to_string(plan.caves.size()) + ".");
                                    return;
                                }
                                const SitePlan::Cave& cave = plan.caves[c];
                                if (args.size() >= 3 && args[2] == "water")
                                {
                                    const glm::vec4* lowest = nullptr;
                                    for (const glm::vec4& chamber : cave.chambers)
                                    {
                                        lowest = lowest == nullptr || chamber.y - chamber.w * 0.45f < lowest->y - lowest->w * 0.45f ? &chamber : lowest;
                                    }
                                    if (lowest == nullptr || cave.water < cave.bottom)
                                    {
                                        m_app->GetConsole().PrintError("That cave is not flooded.");
                                        return;
                                    }
                                    const glm::vec3 at{lowest->x, std::min(cave.water + 0.6f, lowest->y), lowest->z}; // In it, where it is far under
                                    m_player.Teleport(at);
                                    m_lookPitch = -0.2f;
                                    PRED_LOG_INFO(Gameplay, "site_cave: cave {} over its water at {:.1f} {:.1f} {:.1f} (a chamber {:.1f} across)", c, at.x, at.y, at.z, lowest->w);
                                    return;
                                }
                                if (args.size() >= 3 && args[2] == "sink")
                                {
                                    if (cave.sink.w <= 0.0f)
                                    {
                                        m_app->GetConsole().PrintError("That cave's roof is whole.");
                                        return;
                                    }
                                    const glm::vec2 at{cave.sink.x, cave.sink.z + cave.sink.w + 5.0f};
                                    m_player.Teleport({at.x, m_facility.Terrain().Height(at.x, at.y) + 0.3f, at.y});
                                    m_lookYaw = 0.0f;
                                    m_lookPitch = -0.7f;
                                    return;
                                }
                                if (args.size() >= 3 && args[2] == "dug")
                                {
                                    const std::vector<glm::vec3> line = CaveWorks::Of(cave).line;
                                    if (line.size() < 4)
                                    {
                                        m_app->GetConsole().PrintError("Nobody has dug in that cave.");
                                        return;
                                    }
                                    const float share = args.size() >= 4 ? std::clamp(std::strtof(args[3].c_str(), nullptr), 0.0f, 1.0f) : 0.0f;
                                    const size_t i = static_cast<size_t>(share * static_cast<float>(line.size() - 3));
                                    const glm::vec3 on = line[i + 2] - line[i];
                                    m_player.Teleport(line[i] + glm::vec3(0.0f, 0.15f, 0.0f));
                                    m_lookYaw = std::atan2(on.x, -on.z);
                                    m_lookPitch = std::atan2(on.y, std::hypot(on.x, on.z));
                                    return;
                                }
                                const size_t a = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (a > cave.joins.size())
                                {
                                    m_app->GetConsole().PrintError("No such adit: that cave has " + std::to_string(cave.joins.size() + 1) + ".");
                                    return;
                                }
                                const SitePlan::Cave::Adit adit = a == 0 ? cave.First() : cave.joins[a - 1];
                                const bool back = args.size() >= 4 && args[3] == "back"; // Out in the cave, looking back at the way in
                                const glm::vec3 at = adit.mouth + adit.out * (adit.length + (back ? 3.0f : -0.8f));
                                m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                // Yaw 0 looks along -z, a quarter turn along +x
                                m_lookYaw = std::atan2(adit.out.x, -adit.out.z) + (back ? glm::pi<float>() : 0.0f);
                                m_lookPitch = 0.0f;
                                PRED_LOG_INFO(Gameplay, "site_cave: cave {} adit {} of building {}, at {:.1f} {:.1f} {:.1f} facing {:.0f} {:.0f}, {} passages, {} chambers, {} adits, lined {}", c, a,
                                              adit.building, at.x, at.y, at.z, adit.out.x, adit.out.z, cave.passages.size(), cave.chambers.size(), cave.joins.size() + 1, static_cast<int>(cave.LiningOf(adit)));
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

void PredationGame::UpdatePerfReport()
{
    if (m_perfFramesLeft <= 0)
    {
        return;
    }
    const FrameStats& stats = FrameStats::Instance();
    for (const FrameStats::Timing& timing : stats.Timings())
    {
        m_perfTimings[timing.name] += timing.milliseconds;
        double& worst = m_perfTimingsWorst[timing.name];
        worst = std::max(worst, timing.milliseconds);
    }
    m_perfFrameMs += stats.FrameMs();
    m_perfFrameTimes.push_back(static_cast<float>(stats.FrameMs()));
    m_perfWorstMs = std::max(m_perfWorstMs, static_cast<double>(stats.FrameMs()));
    if (const bgfx::Stats* gpu = m_app->GetRenderer().Stats())
    {
        m_perfDraws += gpu->numDraw;
        if (gpu->cpuTimerFreq > 0)
        {
            m_perfHandOver += 1000.0 * static_cast<double>(gpu->cpuTimeEnd - gpu->cpuTimeBegin) / static_cast<double>(gpu->cpuTimerFreq);
            m_perfHandIdle += 1000.0 * static_cast<double>(gpu->waitSubmit) / static_cast<double>(gpu->cpuTimerFreq);
        }
        if (gpu->gpuTimerFreq > 0)
        {
            const double frameGpu = 1000.0 * static_cast<double>(gpu->gpuTimeEnd - gpu->gpuTimeBegin) / static_cast<double>(gpu->gpuTimerFreq);
            m_perfGpuMs += frameGpu;
            m_perfGpuTimes.push_back(static_cast<float>(frameGpu));
            m_perfGpuWorstFrame = std::max(m_perfGpuWorstFrame, frameGpu);
            std::map<std::string, double> thisFrame;
            // By view, as far as the GPU says
            for (uint16_t v = 0; v < gpu->numViews; ++v)
            {
                const bgfx::ViewStats& view = gpu->viewStats[v];
                const bgfx::ViewId id = view.view;
                const char* group = id == Renderer::kViewSunShadow                                             ? "sun shadow"
                                    : id == Renderer::kViewSunNearShadow                                       ? "sun shadow near"
                                    : id == Renderer::kViewSunFarShadow                                        ? "sun shadow far"
                                    : id == Renderer::kViewSkyShadow                                           ? "sky shadow"
                                    : id == Renderer::kViewSpotShadow                                          ? "torch shadow"
                                    : id == Renderer::kViewReflectionSky || id == Renderer::kViewReflection    ? "reflection"
                                    : id == Renderer::kViewDepth                                               ? "world depth"
                                    : id == Renderer::kViewMain                                                ? "world"
                                    : id == Renderer::kViewSky                                                 ? "sky"
                                    : id == Renderer::kViewSkyBodies                                           ? "globe, bodies"
                                    : id == Renderer::kViewTranslucent                                         ? "water, sprites"
                                    : id >= Renderer::kViewPostFirst && id < Renderer::kViewAdaptFirst         ? "glow"
                                    : id >= Renderer::kViewAdaptFirst && id < Renderer::kViewOcclusionFirst    ? "adapting"
                                    : id >= Renderer::kViewOcclusionFirst && id < Renderer::kViewPost          ? "occlusion"
                                    : id == Renderer::kViewPost                                                ? "finish"
                                    : id >= Renderer::kViewLampShadowFirst && id < Renderer::kViewOffscreenFirst ? "lamp shadows"
                                    : id == Renderer::kViewUI                                                  ? "interface"
                                                                                                               : "other";
                const double ms = 1000.0 * static_cast<double>(view.gpuTimeEnd - view.gpuTimeBegin) / static_cast<double>(gpu->gpuTimerFreq);
                thisFrame[group] += ms;
            }
            for (const auto& [group, ms] : thisFrame)
            {
                m_perfGpuWorst[group] = std::max(m_perfGpuWorst[group], ms);
                m_perfGpuViews[group].push_back(static_cast<float>(ms));
            }
        }
    }
    ++m_perfFrames;
    if (--m_perfFramesLeft > 0)
    {
        return;
    }
    const double n = std::max(m_perfFrames, 1);
    // Far up a run of times, shortest first
    const auto at = [](std::vector<float>& times, double share)
    {
        if (times.empty())
        {
            return 0.0;
        }
        std::sort(times.begin(), times.end());
        return static_cast<double>(times[std::min(static_cast<size_t>(static_cast<double>(times.size()) * share), times.size() - 1)]);
    };
    const double middle = at(m_perfFrameTimes, 0.5);
    const double slowest = at(m_perfFrameTimes, 0.99);
    PRED_LOG_INFO(Gameplay, "perf middle frame {:.2f} ms ({:.0f} fps), slowest hundredth {:.2f} ms ({:.0f} fps); GPU middle {:.2f} ms", middle,
                  1000.0 / std::max(middle, 1.0e-3), slowest, 1000.0 / std::max(slowest, 1.0e-3), at(m_perfGpuTimes, 0.5));
    PRED_LOG_INFO(Gameplay, "perf over {} frames: {:.2f} ms a frame ({:.0f} fps), worst {:.1f} ms; GPU {:.2f} ms; {:.0f} draw calls",
                  m_perfFrames, m_perfFrameMs / n, 1000.0 * n / std::max(m_perfFrameMs, 1.0e-3), m_perfWorstMs, m_perfGpuMs / n,
                  m_perfDraws / n);
    PRED_LOG_INFO(Gameplay, "perf   handed to the card in {:.2f} ms on its own thread, which waited {:.2f} ms for the game", m_perfHandOver / n, m_perfHandIdle / n);
    for (const auto& [name, total] : m_perfTimings)
    {
        PRED_LOG_INFO(Gameplay, "perf   {:<26} {:.2f} ms, worst {:.1f} ms", name, total / n, m_perfTimingsWorst[name]);
    }
    for (auto& [group, times] : m_perfGpuViews)
    {
        PRED_LOG_INFO(Gameplay, "perf   GPU {:<20} {:.2f} ms, worst {:.1f} ms", group, at(times, 0.5), m_perfGpuWorst[group]);
    }
    PRED_LOG_INFO(Gameplay, "perf   GPU worst frame {:.1f} ms", m_perfGpuWorstFrame);
    m_app->GetRenderer().SetProfiling(false);
    size_t lamps = m_scene.GetEnvironment().sceneLights.size();
    size_t entities = m_scene.EntityCount();
    PRED_LOG_INFO(Gameplay, "perf   {} lamps gathered, {} entities", lamps, entities);
    const SceneRenderer::ClusterStats& clusters = m_app->GetSceneRenderer().LastClusterStats();
    PRED_LOG_INFO(Gameplay, "perf   clusters: {} lamps, {} references, busiest cell {}{}", clusters.lights, clusters.references,
                  clusters.busiestCell, clusters.truncated ? ", SOME LEFT OUT" : "");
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
