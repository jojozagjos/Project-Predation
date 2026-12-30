// The console commands that go to a place on a site to look at it

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Game/World/CaveWorks.h"
#include "Game/World/FacilityOutside.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <set>

namespace pred
{
std::vector<const FacilityLayout*> PredationGame::StandingBuildings() const
{
    std::vector<const FacilityLayout*> buildings;
    if (m_map == MapChoice::Ship)
    {
        for (size_t i = 0; i < m_outpostInteriors.Count(); ++i)
        {
            buildings.push_back(&m_outpostInteriors.Layout(i));
        }
        return buildings;
    }
    for (const FacilityLayout& building : m_facility.Plan().buildings)
    {
        buildings.push_back(&building);
    }
    return buildings;
}

void PredationGame::RegisterSiteCommands()
{
#if PRED_DEV_TOOLS
    Console& console = m_app->GetConsole();
    console.RegisterCommand("site_stairs", "Stand at the foot of a stairwell of one of the site's buildings, facing up it: "
                            "site_stairs <building> <stairwell>",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::vector<const FacilityLayout*> buildings = StandingBuildings();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                const size_t w = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= buildings.size() || w >= buildings[b]->stairwells.size())
                                {
                                    m_app->GetConsole().PrintError("No such building or stairwell.");
                                    return;
                                }
                                const FacilityLayout& building = *buildings[b];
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
    console.RegisterCommand("site_room", "Go to the middle of a room of one of the site's or the outpost's buildings: site_room <building> <room> [corner] (corner: the free camera in it; with nothing, a list of them)",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::vector<const FacilityLayout*> buildings = StandingBuildings();
                                if (args.size() < 2)
                                {
                                    for (size_t i = 0; i < buildings.size(); ++i)
                                    {
                                        for (size_t k = 0; k < buildings[i]->rooms.size(); ++k)
                                        {
                                            const FacilityLayout::Room& one = buildings[i]->rooms[k];
                                            const glm::ivec2 cells = one.max - one.min + glm::ivec2(1);
                                            const auto in = [&](const FacilityLayout::Fitted& each) { return each.floor == one.floor && buildings[i]->RoomAt(each.floor, static_cast<int>(each.at.x), static_cast<int>(each.at.y)) == static_cast<int>(k); };
                                            PRED_LOG_INFO(Gameplay, "site_room {} {}: {}, floor {}, {} by {} m, {} fittings", i, k, FacilityMap::RoomName(one), one.floor, cells.x * 3, cells.y * 3,
                                                          std::count_if(buildings[i]->fittings.begin(), buildings[i]->fittings.end(), in));
                                        }
                                    }
                                    return;
                                }
                                const size_t b = std::strtoul(args[1].c_str(), nullptr, 10);
                                const size_t r = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= buildings.size() || r >= buildings[b]->rooms.size())
                                {
                                    m_app->GetConsole().PrintError("No such building or room.");
                                    return;
                                }
                                const FacilityLayout& building = *buildings[b];
                                const FacilityLayout::Room& room = building.rooms[r];
                                const glm::vec3 at = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.min + room.max + glm::ivec2(1)) * 0.5f);
                                const glm::vec3 lo = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.min));
                                const glm::vec3 hi = FacilityMap::ToWorld(building, room.floor, glm::vec2(room.max + glm::ivec2(1)));
                                if (args.size() >= 4)
                                {
                                    m_cameraMode = CameraMode::Fly;
                                    m_camera.position = {lo.x + 0.5f, lo.y + 2.3f, lo.z + 0.5f};
                                    const glm::vec3 way = glm::normalize(at + glm::vec3(0.0f, 0.9f, 0.0f) - m_camera.position);
                                    m_lookYaw = std::atan2(way.x, -way.z);
                                    m_lookPitch = std::asin(way.y);
                                }
                                else
                                {
                                    m_player.Teleport(at + glm::vec3(0.0f, 0.1f, 0.0f));
                                }
                                glm::vec2 outerMin;
                                glm::vec2 outerMax;
                                SitePlan::Footprint(building, 0.0f, outerMin, outerMax);
                                char corners[160];
                                std::snprintf(corners, sizeof(corners), ", from %.1f %.1f to %.1f %.1f (the building %.1f %.1f to %.1f %.1f)", lo.x, lo.z,
                                              hi.x, hi.z, outerMin.x, outerMin.y, outerMax.x, outerMax.y);
                                m_app->GetConsole().Print("Room " + std::to_string(r) + " of building " + std::to_string(b) + ", floor " +
                                                          std::to_string(room.floor) + (room.dark ? ", dark" : "") + corners);
                                PRED_LOG_INFO(Gameplay, "site_room: building {} room {} floor {}{}", b, r, room.floor, corners);
                                for (const FacilityLayout::Fitted& fitted : building.fittings)
                                {
                                    if (fitted.floor == room.floor && building.RoomAt(fitted.floor, static_cast<int>(fitted.at.x), static_cast<int>(fitted.at.y)) == static_cast<int>(r))
                                    {
                                        const glm::vec3 stands = FacilityMap::ToWorld(building, fitted.floor, fitted.at);
                                        PRED_LOG_INFO(Gameplay, "  fitting {} at {:.1f} {:.1f}, turned {:.0f}{}", static_cast<int>(fitted.kind), stands.x, stands.z, glm::degrees(fitted.yaw), fitted.wall ? ", against a wall" : "");
                                    }
                                }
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
    console.RegisterCommand("airlock", "Stand in the nearest airlock and open one of its doors, or in the room before it: airlock [inner|outer|room [metres]|<degrees turned>]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::vector<WorldObjects::Chamber>& all = m_world.Chambers();
                                const auto away = [&](const WorldObjects::Chamber& each) { return glm::distance(each.middle, m_player.State().position); };
                                const auto nearest = std::min_element(all.begin(), all.end(), [&](const auto& a, const auto& b) { return away(a) < away(b); });
                                if (nearest == all.end())
                                {
                                    m_app->GetConsole().PrintError("No airlock here.");
                                    return;
                                }
                                if (args.size() >= 2 && (args[1] == "outer" || args[1] == "inner"))
                                {
                                    m_world.SetDoorOpen(args[1] == "outer" ? nearest->outer : nearest->inner, true, m_interactions);
                                    return;
                                }
                                const glm::vec3 through{-nearest->across.z, 0.0f, nearest->across.x};
                                if (args.size() >= 2 && args[1] == "room")
                                {
                                    m_player.Teleport(nearest->middle - through * (args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 5.0f));
                                    m_lookYaw = std::atan2(through.x, -through.z);
                                    m_lookPitch = 0.45f;
                                    return;
                                }
                                m_player.Teleport(nearest->middle - through * 1.5f + nearest->across * 0.5f);
                                m_lookYaw = std::atan2(through.x, -through.z) + glm::radians(args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 0.0f);
                                m_lookPitch = -0.12f;
                            });
    console.RegisterCommand("ammo_find", "Stand before an ammunition box, the n-th there is, and take from it so many times: ammo_find [n] [times]",
                            [this](const std::vector<std::string>& args)
                            {
                                const size_t n = args.size() >= 2 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) : 0;
                                if (n >= m_world.AmmoCrates().size())
                                {
                                    m_app->GetConsole().PrintError("There are " + std::to_string(m_world.AmmoCrates().size()) + ".");
                                    return;
                                }
                                const WorldObjects::AmmoCrate& crate = m_world.AmmoCrates()[n];
                                const Transform* at = m_scene.GetTransform(crate.entity);
                                if (at == nullptr)
                                {
                                    return;
                                }
                                const glm::vec3 out = at->rotation * glm::vec3(0.0f, 0.0f, -1.0f);
                                m_player.Teleport(glm::vec3(at->position.x, at->position.y - 0.2f, at->position.z) + out * 1.0f);
                                m_lookYaw = std::atan2(-out.x, out.z);
                                m_lookPitch = -0.95f;
                                for (int i = args.size() >= 3 ? std::atoi(args[2].c_str()) : 0; i > 0; --i)
                                {
                                    m_world.DrawFromAmmoCrate(static_cast<int>(n), 1, m_interactions, m_scene);
                                }
                                PRED_LOG_INFO(Gameplay, "ammo_find: {} has {} left", n, m_world.AmmoCrates()[n].loads);
                            });
    console.RegisterCommand("cam_light", "A lamp on the camera, so bright (0 off): cam_light <0-100>",
                            [this](const std::vector<std::string>& args) { m_cameraLight = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 10.0f; });
    console.RegisterCommand("site_find", "Put the free camera before something in the site's buildings, the n-th there is: site_find <window|catwalk|torn|a prop's name> [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2)
                                {
                                    return;
                                }
                                int n = args.size() >= 3 ? std::atoi(args[2].c_str()) : 0;
                                int count = 0;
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
                                // A wreck's way in, from well off, near by, along its edge, and out of it
                                const auto torn = [&](const glm::vec3& at, const glm::vec3& out)
                                {
                                    const glm::vec3 across = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), out);
                                    look(at + out * 14.0f + across * 5.0f + glm::vec3(0.0f, 2.0f, 0.0f), at);
                                    look(at + out * 4.0f, at);
                                    look(at + out * 1.6f + across * 1.2f, at - across * 1.6f);
                                    look(at + out * 1.6f - across * 1.2f, at + across * 1.6f + glm::vec3(0.0f, 1.0f, 0.0f));
                                    look(at - out * 3.0f, at);
                                };
                                if (const SitePlan::Hull& hull = m_facility.Plan().hull; args[1] == "torn" && hull.ship != nullptr)
                                {
                                    torn(hull.World(hull.ship->breach.at + glm::vec3(0.0f, 1.3f, 0.0f)), hull.turn * glm::vec3(hull.ship->breach.side, 0.0f, 0.0f));
                                }
                                for (const FacilityLayout& building : m_facility.Plan().buildings)
                                {
                                    const FacilityMap::Blueprint drawn = FacilityMap::Draw(building);
                                    if (args[1] == "torn")
                                    {
                                        for (const FacilityLayout::Exit& exit : building.exits)
                                        {
                                            const HullTear hole = FacilityMap::TornWay(building, exit);
                                            torn(hole.at, hole.out);
                                        }
                                        continue;
                                    }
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
    console.RegisterCommand("site_slope", "Stand on open ground here that leans about this much, looking up it: site_slope [degrees] [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_map != MapChoice::Facility || !m_facility.Built())
                                {
                                    return;
                                }
                                const float wanted = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 20.0f;
                                int left = args.size() >= 3 ? std::max(std::atoi(args[2].c_str()), 1) : 1;
                                const auto high = [this](float x, float z) { return m_facility.Terrain().Height(x, z); };
                                constexpr float kReach = 6.0f; // even over a big creature's length
                                const glm::vec3 middle = m_facility.Plan().landing;
                                for (float out = 40.0f; out < 220.0f; out += 6.0f)
                                {
                                    for (float turn = 0.0f; turn < 6.28f; turn += 6.0f / out)
                                    {
                                        const float x = middle.x + out * std::cos(turn);
                                        const float z = middle.z + out * std::sin(turn);
                                        const glm::vec2 near{high(x + 1.5f, z) - high(x - 1.5f, z), high(x, z + 1.5f) - high(x, z - 1.5f)};
                                        const glm::vec2 far{high(x + kReach, z) - high(x - kReach, z), high(x, z + kReach) - high(x, z - kReach)};
                                        const float nearLean = glm::degrees(std::atan(glm::length(near) / 3.0f));
                                        const float farLean = glm::degrees(std::atan(glm::length(far) / (kReach * 2.0f)));
                                        if (std::abs(nearLean - wanted) > 3.0f || std::abs(farLean - wanted) > 4.0f || --left > 0)
                                        {
                                            continue;
                                        }
                                        const glm::vec3 at{x, high(x, z) + 0.05f, z};
                                        m_player.Teleport(at);
                                        m_lookYaw = std::atan2(far.x, -far.y);
                                        m_lookPitch = 0.0f;
                                        PRED_LOG_INFO(Gameplay, "site_slope: {:.0f} degrees at {:.1f} {:.1f} {:.1f}, up it is {:.0f}", farLean, at.x, at.y, at.z, glm::degrees(m_lookYaw));
                                        return;
                                    }
                                }
                                m_app->GetConsole().PrintError("No open ground that leans that much here.");
                            });
    console.RegisterCommand("planet_weather", "See every world under one weather from space and in the navigation: planet_weather <clear|snow|heavy_snow|blizzard|fog|rain|storm|dust|sandstorm|ash|ash_storm|off>",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string wanted = args.size() >= 2 ? args[1] : std::string("off");
                                if (wanted != "off" && m_universeData.Weather(wanted) == nullptr)
                                {
                                    m_app->GetConsole().PrintError("No weather called " + wanted + ".");
                                    return;
                                }
                                m_debugPlanetWeather = wanted == "off" ? std::string() : wanted;
                            });
    console.RegisterCommand("sky_companion", "See a second sun in the sky here, as a binary system has one: sky_companion <close|far|none>",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string kind = args.size() >= 2 ? args[1] : std::string("close");
                                m_debugCompanion = kind == "close" ? 1 : kind == "far" ? 2 : 0;
                            });
    console.RegisterCommand("sky_eclipse", "Put a moon over the sun here, to look at: sky_eclipse <0-1>",
                            [this](const std::vector<std::string>& args)
                            {
                                m_debugEclipse = args.size() >= 2 ? std::clamp(std::strtof(args[1].c_str(), nullptr), 0.0f, 1.0f) : 1.0f;
                                const Environment& now = m_scene.GetEnvironment();
                                const glm::vec3 way = -(glm::length(now.skySunDirection) > 1.0e-6f ? now.skySunDirection : now.sunDirection);
                                if (m_cameraMode == CameraMode::Fly && glm::length(way) > 1.0e-6f)
                                {
                                    m_lookYaw = std::atan2(way.x, -way.z);
                                    m_lookPitch = std::asin(std::clamp(way.y / glm::length(way), -1.0f, 1.0f));
                                }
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
                                    for (const glm::ivec3& down : building.ruin.blocked)
                                    {
                                        const glm::vec3 at = FacilityMap::ToWorld(building, down.y, glm::vec2(down.x, down.z) + glm::vec2(0.5f));
                                        std::snprintf(where, sizeof(where), "Building %zu: corridor down at %.1f %.1f %.1f", b, at.x, at.y, at.z);
                                        m_app->GetConsole().Print(where);
                                        PRED_LOG_INFO(Gameplay, "site_ruin: {}", where);
                                    }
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
                                const std::vector<const FacilityLayout*> buildings = StandingBuildings();
                                const size_t b = args.size() >= 2 ? std::strtoul(args[1].c_str(), nullptr, 10) : 0;
                                size_t n = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                                if (b >= buildings.size())
                                {
                                    m_app->GetConsole().PrintError("No such building.");
                                    return;
                                }
                                const FacilityLayout& building = *buildings[b];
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
                            "site_cave [n] water: over the water in its lowest chamber, if it is flooded; site_cave [n] dug <0 to 1>: so far along its track; site_cave [n] cart [n]: behind one of its mine carts; site_cave [n] sink: beside where its roof has fallen in",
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
                                if (args.size() >= 3 && args[2] == "cart")
                                {
                                    const std::vector<CaveWorks::Cart> carts = CaveWorks::Of(cave).carts;
                                    const size_t n = args.size() >= 4 ? std::strtoul(args[3].c_str(), nullptr, 10) : 0;
                                    if (n >= carts.size())
                                    {
                                        m_app->GetConsole().PrintError("No such cart: that cave has " + std::to_string(carts.size()) + ".");
                                        return;
                                    }
                                    const glm::vec3 way = glm::normalize(glm::vec3(carts[n].way.x, 0.0f, carts[n].way.z));
                                    m_player.Teleport(carts[n].at - way * 2.4f + glm::vec3(0.0f, 0.3f, 0.0f));
                                    m_lookYaw = std::atan2(way.x, -way.z);
                                    m_lookPitch = -0.35f;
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
#endif
}
} // namespace pred
