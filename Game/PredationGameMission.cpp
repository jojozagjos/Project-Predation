// The mission, as the game runs it

#include "Game/World/ScreenHousing.h"
#include "Game/MenuKit.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/FacilityFurniture.h"
#include "Game/World/TestMap.h"
#include "Game/World/Vehicles.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

namespace pred
{
namespace
{
using Stage = MissionState::Stage;

// The deployment console aboard, across, high and deep
constexpr glm::vec3 kDeployConsoleSize{1.2f, 1.05f, 0.6f};

glm::vec3 ConsoleOf(const VehicleProp& shuttle)
{
    CinePose console;
    return shuttle.Socket("console", console) ? console.position + glm::vec3(0.0f, 0.9f, 0.0f) : shuttle.Home().position;
}

// While the download goes on, the terminal is heard working now and then
constexpr float kHumEvery = 7.0f;
constexpr float kHumReach = 12.0f;
// Power coming back to a building is heard well beyond it
constexpr float kBreakerReach = 22.0f;
constexpr int kDeviceTryCover = 1000; // mission_hand: its door or lid, wherever that is among them

const char* WorkedName(MissionRules::Worked worked)
{
    switch (worked)
    {
    case MissionRules::Worked::Opened: return "opened";
    case MissionRules::Worked::Switched: return "switched";
    case MissionRules::Worked::Tripped: return "tripped";
    case MissionRules::Worked::Done: return "done";
    case MissionRules::Worked::Nothing: break;
    }
    return "nothing";
}

WorldEventMessage MissionEvent(const MissionState& state)
{
    WorldEventMessage event;
    event.kind = WorldEventKind::Mission;
    event.index = static_cast<uint8_t>(state.stage);
    event.flag = state.powered;
    event.flag2 = state.attended;
    event.amount = state.progress;
    event.item = state.Launching() ? static_cast<uint16_t>(std::ceil(state.launchIn * 10.0f)) + 1u : 0u;
    event.rounds = state.recovered ? 1 : 0;
    event.other = state.aboard;
    const unsigned hands = (state.boardOpen ? 1u : 0u) | (state.boardMain ? 2u : 0u) | (static_cast<unsigned>(state.boardOn & MissionSpec::kBoardAll) << 2) |
                           (static_cast<unsigned>(state.device & 0xFu) << 8);
    event.direction = glm::vec3(static_cast<float>(state.readings), static_cast<float>(state.rack), static_cast<float>(hands));
    event.reserve = state.found ? 1 : 0; // And a cut feed's cabinet over it
    // A secured terminal's keypad
    const unsigned box = (state.unlocked ? 1u : 0u) | (state.supplied ? 2u : 0u) | (state.boxIsolator ? 4u : 0u) | (state.boxSpared ? 8u : 0u) |
                         (static_cast<unsigned>(state.boxScrews & 0xFu) << 4) | (static_cast<unsigned>(state.boxFuses & MissionSpec::kFusesAll) << 8);
    event.position = glm::vec3(static_cast<float>(state.typed), static_cast<float>(state.typedCount), static_cast<float>(box));
    // A cut feed's cabinet, over the terminal found
    event.reserve |= static_cast<uint16_t>(((state.fed ? 1u : 0u) | (state.cabinetOpen ? 2u : 0u) | (state.feedMain ? 4u : 0u) | (state.feedStandby ? 8u : 0u) |
                                        (static_cast<unsigned>(std::min<uint8_t>(state.changeover, 2)) << 4) | (state.changeoverBack ? 64u : 0u)) << 1);
    event.reserve |= static_cast<uint16_t>(state.extra ? 1u << 8 : 0u);
    // (A plant's chain.)
    event.packed[1] = (state.beacon & 0xFu) | (static_cast<uint32_t>(state.bearing & 0x1Fu) << 4) | (static_cast<uint32_t>(state.tilt & 0x7u) << 9) |
                      (static_cast<uint32_t>(state.cored & 0x7u) << 12) | (static_cast<uint32_t>(state.cased & 0x7u) << 15);
    event.packed[0] = (state.plant & 0xFu) | (static_cast<uint32_t>(std::min<uint8_t>(state.primed, 15)) << 4) | (static_cast<uint32_t>(state.valves & 0xFu) << 8);
    event.packed[2] = (state.seen & 0xFFFu) | (static_cast<uint32_t>(state.drillAt & 0x3u) << 12) | (static_cast<uint32_t>(state.depth & 0x7u) << 14) |
                      (static_cast<uint32_t>(state.heat & 0x3u) << 17) | (state.motor ? 1u << 19 : 0u) | (state.bound ? 1u << 20 : 0u);
    return event;
}

MissionState MissionFrom(const WorldEventMessage& event)
{
    MissionState state;
    state.stage = static_cast<Stage>(std::min<uint16_t>(event.index, static_cast<uint16_t>(Stage::Over)));
    state.powered = event.flag;
    state.attended = event.flag2;
    state.progress = event.amount;
    state.launchIn = event.item == 0 ? -1.0f : static_cast<float>(event.item - 1u) * 0.1f;
    state.recovered = event.rounds != 0;
    state.aboard = event.other;
    state.readings = static_cast<uint8_t>(event.direction.x);
    state.rack = static_cast<uint8_t>(event.direction.y);
    state.plant = static_cast<uint8_t>(event.packed[0] & 0xFu);
    state.beacon = static_cast<uint8_t>(event.packed[1] & 0xFu);
    state.bearing = static_cast<uint8_t>((event.packed[1] >> 4) & 0x1Fu);
    state.tilt = static_cast<uint8_t>((event.packed[1] >> 9) & 0x7u);
    state.cored = static_cast<uint8_t>((event.packed[1] >> 12) & 0x7u);
    state.cased = static_cast<uint8_t>((event.packed[1] >> 15) & 0x7u);
    state.drillAt = static_cast<uint8_t>((event.packed[2] >> 12) & 0x3u);
    state.depth = static_cast<uint8_t>((event.packed[2] >> 14) & 0x7u);
    state.heat = static_cast<uint8_t>((event.packed[2] >> 17) & 0x3u);
    state.motor = ((event.packed[2] >> 19) & 1u) != 0u;
    state.bound = ((event.packed[2] >> 20) & 1u) != 0u;
    state.primed = static_cast<uint8_t>((event.packed[0] >> 4) & 0xFu);
    state.valves = static_cast<uint8_t>((event.packed[0] >> 8) & 0xFu);
    state.seen = static_cast<uint16_t>(event.packed[2] & 0xFFFu);
    const unsigned hands = static_cast<unsigned>(event.direction.z);
    state.boardOpen = (hands & 1u) != 0u;
    state.boardMain = (hands & 2u) != 0u;
    state.boardOn = static_cast<uint8_t>((hands >> 2) & MissionSpec::kBoardAll);
    state.device = static_cast<uint8_t>((hands >> 8) & 0xFu);
    state.found = (event.reserve & 1u) != 0u;
    const unsigned cabinet = static_cast<unsigned>(event.reserve >> 1);
    state.typed = static_cast<uint16_t>(std::clamp(event.position.x, 0.0f, 9999.0f));
    state.typedCount = static_cast<uint8_t>(std::clamp(event.position.y, 0.0f, 4.0f));
    const unsigned box = static_cast<unsigned>(std::clamp(event.position.z, 0.0f, 65535.0f));
    state.unlocked = (box & 1u) != 0u;
    state.supplied = (box & 2u) != 0u;
    state.boxIsolator = (box & 4u) != 0u;
    state.boxSpared = (box & 8u) != 0u;
    state.boxScrews = static_cast<uint8_t>((box >> 4) & 0xFu);
    state.boxFuses = static_cast<uint8_t>((box >> 8) & MissionSpec::kFusesAll);
    state.fed = (cabinet & 1u) != 0u;
    state.cabinetOpen = (cabinet & 2u) != 0u;
    state.feedMain = (cabinet & 4u) != 0u;
    state.feedStandby = (cabinet & 8u) != 0u;
    state.changeover = static_cast<uint8_t>(std::min((cabinet >> 4) & 3u, 2u));
    state.changeoverBack = (cabinet & 64u) != 0u;
    state.extra = (event.reserve & (1u << 8)) != 0u;
    return state;
}

// Which way, and how far, as a briefing would put it
std::string Bearing(const glm::vec3& from, const glm::vec3& to)
{
    const glm::vec2 offset{to.x - from.x, to.z - from.z};
    const float distance = glm::length(offset);
    if (distance < 6.0f)
    {
        return "close by";
    }
    static const char* const kNames[] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    const float degrees = glm::degrees(std::atan2(offset.x, -offset.y)) + 360.0f + 22.5f;
    const int sector = static_cast<int>(degrees / 45.0f) % 8;
    const int rounded = static_cast<int>(std::round(distance / 10.0f)) * 10;
    return std::to_string(std::max(rounded, 10)) + " m " + kNames[sector];
}

std::string FloorName(int floor, int ground)
{
    const int up = floor - ground;
    return up == 0 ? "on the first floor" : up == 1 ? "one floor up" : up > 1 ? std::to_string(up) + " floors up" : up == -1 ? "in the basement" : std::to_string(-up) + " floors down";
}

} // namespace

void PredationGame::RegisterMissionCommands()
{
    Console& console = m_app->GetConsole();
    console.RegisterCommand("mission", "Say where the mission's terminal is and how the mission stands",
                            [this](const std::vector<std::string>&)
                            {
                                if (!m_missionPlan.Valid())
                                {
                                    m_app->GetConsole().Print("No mission: no site, or nowhere on it for a terminal.");
                                    return;
                                }
                                if (m_missionPlan.kind == MissionPlan::Kind::Explore)
                                {
                                    m_app->GetConsole().Print("No contract here: only looking round. The shuttle may go whenever.");
                                    return;
                                }
                                static const char* const kStages[] = {"none", "find the terminal", "downloading", "carry the drive", "over"};
                                char line[256];
                                std::snprintf(line, sizeof(line), "Terminal in building %d, %s; power %s; map %s; %.0f s to copy. Now: %s, %.0f%%%s",
                                              m_missionPlan.building, FloorName(m_missionPlan.floor, (m_missionPlan.building >= 0 && m_missionPlan.building < static_cast<int>(m_facility.Plan().buildings.size()) ? m_facility.Plan().buildings[static_cast<size_t>(m_missionPlan.building)].ground : 0)).c_str(), m_mission.powered ? "on" : "OUT",
                                              m_missionPlan.mapGiven ? "given" : "NOT given", m_missionPlan.downloadSeconds,
                                              kStages[static_cast<int>(m_mission.stage)], m_mission.progress * 100.0f,
                                              m_mission.Launching() ? ", launching" : "");
                                m_app->GetConsole().Print(line);
                            });
#if PRED_DEV_TOOLS
    console.RegisterCommand("mission_goto", "Stand in front of the mission's terminal, its building's breaker, or the shuttle's console: "
                            "mission_goto <terminal|breaker|shuttle>",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string where = args.size() >= 2 ? args[1] : "terminal";
                                glm::vec3 at{0.0f};
                                float facing = 0.0f; // as a thing is turned
                                float height = 0.0f; // how far its middle is over the floor
                                if (where == "terminal" && m_missionPlan.Valid())
                                {
                                    at = m_missionPlan.terminal;
                                    facing = m_missionPlan.terminalYaw;
                                    height = 0.92f + MissionSpec::kTerminalSize.y * 0.5f;
                                }
                                else if (where == "breaker" && MissionBreakerAt(at, facing))
                                {
                                    height = MissionSpec::kBreakerHeight;
                                }
                                else if (where == "shuttle")
                                {
                                    // In the shuttle, facing its console, which faces down the cabin
                                    CinePose console;
                                    if (!m_facility.Shuttle().Socket("console", console))
                                    {
                                        return;
                                    }
                                    at = console.position + glm::vec3(0.0f, 0.475f, 0.0f);
                                    const glm::vec3 faces = console.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
                                    facing = std::atan2(-faces.x, -faces.z);
                                    height = 0.475f;
                                }
                                else if (where == "crate" && !m_missionProps.CrateSlots().empty() && m_facility.Shuttle().Built())
                                {
                                    // Over the crate the work was brought in, looking down into it
                                    const CinePose& home = m_facility.Shuttle().Home();
                                    m_cameraMode = CameraMode::Fly;
                                    m_camera.position = home.Apply({0.55f, 2.1f, 0.56f});
                                    const glm::vec3 way = glm::normalize(home.Apply({1.62f, 0.85f, 0.56f}) - m_camera.position);
                                    m_lookYaw = std::atan2(way.x, -way.z);
                                    m_lookPitch = std::asin(way.y);
                                    return;
                                }
                                else
                                {
                                    m_app->GetConsole().PrintError("usage: mission_goto <terminal|breaker|shuttle|crate>");
                                    return;
                                }
                                const glm::vec3 out{-std::sin(facing), 0.0f, -std::cos(facing)};
                                m_player.Teleport(at + out * 1.1f - glm::vec3(0.0f, height - 0.1f, 0.0f));
                                // Looking back at it (the way (sin, -cos) is, for a look)
                                m_lookYaw = std::atan2(-out.x, out.z);
                                m_lookPitch = std::atan2(height - 1.6f, 1.1f);
                            });
    console.RegisterCommand("site_power", "Stand at a building's power switch, and as the host put its power out: site_power [n] [out]",
                            [this](const std::vector<std::string>& args)
                            {
                                const size_t n = args.size() >= 2 ? static_cast<size_t>(std::max(std::atoi(args[1].c_str()), 0)) : 0;
                                if (n >= m_switches.size())
                                {
                                    m_app->GetConsole().PrintError("There are " + std::to_string(m_switches.size()) + " switches here.");
                                    return;
                                }
                                const PowerSwitch& one = m_switches[n];
                                if (args.size() >= 3 && IsAuthority())
                                {
                                    m_nextPowerCut = 0.0f;
                                    CutPower(one.building, -1);
                                }
                                const glm::vec3 out{-std::sin(one.yaw), 0.0f, -std::cos(one.yaw)};
                                m_player.Teleport(one.at + out * 1.1f - glm::vec3(0.0f, MissionSpec::kBreakerHeight - 0.1f, 0.0f));
                                m_lookYaw = std::atan2(-out.x, out.z);
                                m_lookPitch = std::atan2(MissionSpec::kBreakerHeight - 1.6f, 1.1f);
                                m_app->GetConsole().Print("Building " + std::to_string(one.building) + (one.board ? ", a breaker board" : ", a switch") + (one.off ? ", out" : ", on"));
                            });
    console.RegisterCommand("briefing", "As the host, have orders come in now and stand at the console: briefing [site seed | play]",
                            [this](const std::vector<std::string>& args)
                            {
                                const Transform* console = m_scene.GetTransform(m_deployConsole);
                                if (console == nullptr || !IsAuthority())
                                {
                                    return;
                                }
                                const glm::vec3 front = console->rotation * glm::vec3(0.0f, 0.0f, -1.0f);
                                // On the deck the console stands on
                                m_player.Teleport(glm::vec3(console->position.x, console->position.y - kDeployConsoleSize.y * 0.5f + 0.1f, console->position.z) + front * 1.2f);
                                m_lookYaw = std::atan2(-front.x, front.z);
                                if (args.size() >= 2 && args[1] == "play")
                                {
                                    StartBriefing();
                                    return;
                                }
                                const int seed = args.size() >= 2 ? std::atoi(args[1].c_str()) : 0;
                                ClearOrders();
                                IssueOrder(static_cast<uint16_t>(std::clamp(seed, 0, 65535)));
                            });
    console.RegisterCommand("deploy", "As the host, press Deploy on a site without the briefing: deploy [site seed]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!IsAuthority() || m_screen != Screen::Playing)
                                {
                                    return;
                                }
                                const int seed = args.size() >= 2 ? std::atoi(args[1].c_str()) : 0;
                                DeployTo(static_cast<uint16_t>(std::clamp(seed > 0 ? seed : static_cast<int>(m_facility.Seed()) + 1, 1, 65535)));
                            });
    console.RegisterCommand("mission_finish", "As the host, end the deployment with the drive aboard the shuttle: mission_finish [all|host] (who is aboard)",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!IsAuthority() || m_map != MapChoice::Facility || m_mission.stage == Stage::Over || m_mission.stage == Stage::None)
                                {
                                    m_app->GetConsole().PrintError("No mission under way here to finish (or not the host).");
                                    return;
                                }
                                uint8_t aboard = static_cast<uint8_t>(1u << LocalPlayerId());
                                if (args.size() < 2 || args[1] != "host")
                                {
                                    for (const RemotePlayerView& remote : RemotePlayers())
                                    {
                                        aboard = static_cast<uint8_t>(aboard | (1u << remote.id));
                                    }
                                }
                                SeatAboard(aboard);
                                // The records drive with it if somebody aboard has it
                                MissionRules::Finish(m_mission, true, aboard, m_missionPlan.HasExtra() && AboardShuttle(m_recordsItem, aboard));
                                OnMissionOver();
                                BroadcastMission();
                            });
    console.RegisterCommand("mission_skip", "As the host, finish the download at once", [this](const std::vector<std::string>&)
                            {
                                if (IsAuthority() && m_mission.stage == Stage::Downloading)
                                {
                                    m_mission.progress = 0.999f;
                                    return;
                                }
                                m_app->GetConsole().PrintError("Nothing downloading to finish (or not the host).");
                            });
    console.RegisterCommand("mission_report", "Show the suit's report of the last mission again, as back aboard: mission_report [failed]",
                            [this](const std::vector<std::string>& args)
                            {
                                m_mission.stage = Stage::Over;
                                m_mission.recovered = args.size() < 2;
                                m_mission.aboard = m_mission.recovered ? 1 : 0;
                                m_missionDocked = true;
                                m_missionOverFor = 0.0f;
                                m_downFor = std::max(m_downFor, 872.0f);
                            });
    using Close = MissionProps::Device;
    static constexpr std::pair<const char*, Close> kCloseups[] = {
        {"board", Close::Board}, {"console", Close::Console}, {"transmitter", Close::Transmitter}, {"keypad", Close::Keypad}, {"note", Close::Note},
        {"fusebox", Close::FuseBox}, {"cabinet", Close::Cabinet}, {"rack", Close::Rack}, {"donor", Close::Donor}, {"filler", Close::Filler},
        {"pump", Close::Pump}, {"valves", Close::Valves}, {"beacon", Close::Beacon}, {"drill", Close::Drill}, {"terminal", Close::ShipTerminal},
        {"workshop", Close::Workshop}, {"stores", Close::Stores}, {"shipyard", Close::Shipyard}, {"fabricator", Close::Fabricator}, {"laboratory", Close::Laboratory},
        {"marker", Close::Marker}, {"coldcase", Close::ColdCase}};
    console.RegisterCommand("loading_preview", "Hold the loading screen up for where this is, to look at: loading_preview <0-1|off>",
                            [this](const std::vector<std::string>& args)
                            {
                                m_loadingPreview = args.size() < 2 || args[1] == "off" ? -1.0f : std::strtof(args[1].c_str(), nullptr);
                                if (m_loadingPreview >= 0.0f)
                                {
                                    m_app->SetLoadingPlace(PlaceToLoad());
                                }
                            });
    console.RegisterCommand("mission_closeup", "Bring the camera up to a mission device, as pressing it does, or say which there are here: mission_closeup [device|leave]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string which = args.size() >= 2 ? args[1] : "";
                                if (which == "leave")
                                {
                                    LeaveDevice();
                                    return;
                                }
                                if (which == "marker" && args.size() >= 3)
                                {
                                    EnterDevice(static_cast<MissionProps::Device>(static_cast<int>(MissionProps::Device::Marker) + std::atoi(args[2].c_str())));
                                    return;
                                }
                                std::string here;
                                for (const auto& [name, device] : kCloseups)
                                {
                                    glm::vec3 eye;
                                    glm::vec3 target;
                                    if (!DeviceView(device, eye, target))
                                    {
                                        continue;
                                    }
                                    if (which == name)
                                    {
                                        EnterDevice(device);
                                        return;
                                    }
                                    here += std::string(here.empty() ? "" : ", ") + name;
                                }
                                m_app->GetConsole().Print("Here: " + (here.empty() ? "none" : here));
                            });
    console.SetCompleter("mission_closeup",
                         [](size_t argument)
                         {
                             std::vector<std::string> names;
                             for (const auto& [name, device] : kCloseups)
                             {
                                 if (argument == 1)
                                 {
                                     names.push_back(name);
                                 }
                             }
                             return names;
                         });
    console.RegisterCommand("give", "Put something in this player's own hands, by its key (solo or the host): give <item key> [count]",
                            [this](const std::vector<std::string>& args)
                            {
                                const ItemId item = args.size() >= 2 ? m_items.Called(args[1]) : kInvalidItem;
                                if (item == kInvalidItem || !IsAuthority())
                                {
                                    m_app->GetConsole().PrintError("usage: give <item key> [count] (solo or the host)");
                                    return;
                                }
                                const int count = args.size() >= 3 ? std::max(std::atoi(args[2].c_str()), 1) : 1;
                                m_app->GetConsole().Print("Given " + std::to_string(m_inventory.Add(m_items, item, count)) + " " + args[1]);
                            });
    console.SetCompleter("give",
                         [this](size_t argument)
                         {
                             std::vector<std::string> names;
                             for (const ItemDefinition& item : m_items.All())
                             {
                                 if (argument == 1)
                                 {
                                     names.push_back(m_items.CalledBy(item.id));
                                 }
                             }
                             std::sort(names.begin(), names.end());
                             return names;
                         });
    console.RegisterCommand("finder_read", "What a direction finder held here reads: how strong the signal is and which way it seems (degrees, 0 ahead, 90 right)",
                            [this](const std::vector<std::string>&)
                            {
                                float seems = 0.0f;
                                const float strength = SignalStrength(m_player.State().position, m_lookYaw, seems);
                                char line[128];
                                std::snprintf(line, sizeof(line), "finder: strength %.2f, seems %.0f deg (looking %.0f deg)", strength, glm::degrees(seems), glm::degrees(m_lookYaw));
                                m_app->GetConsole().Print(line);
                                PRED_LOG_INFO(Gameplay, "{}", line);
                            });
    console.RegisterCommand("survey_set", "As the host, set a survey's marker up as if by hand -- planted, legs out, level, on: survey_set <n|all> | survey_set knock <n>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!IsAuthority() || m_missionPlan.kind != MissionPlan::Kind::Survey || args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("usage: survey_set <n|all> | survey_set knock <n> (the host, at a survey)");
                                    return;
                                }
                                if (args[1] == "knock" && args.size() >= 3)
                                {
                                    MissionRules::KnockMarker(m_mission, std::atoi(args[2].c_str()));
                                    BroadcastSurvey(false, -1);
                                    return;
                                }
                                for (int m = 0; m < m_mission.markers; ++m)
                                {
                                    if (args[1] != "all" && std::atoi(args[1].c_str()) != m)
                                    {
                                        continue;
                                    }
                                    MissionState::Marker& one = m_mission.survey[static_cast<size_t>(m)];
                                    one.ground = DealGround();
                                    one.legs = 0;
                                    for (int leg = 0; leg < MissionSpec::kMarkerLegs; ++leg)
                                    {
                                        one.legs = static_cast<uint8_t>(one.legs | ((MissionRules::GroundUnder(one, leg) + 1) << (leg * 2)));
                                    }
                                    one.setup = static_cast<uint8_t>(MissionState::kPlanted | MissionState::kLegOut * 7u | MissionState::kOn);
                                }
                                BroadcastSurvey(false, -1);
                            });
    console.RegisterCommand("terminal_press", "Press a point on the ship's terminal's screen, as a click there does, or a stand's: terminal_press <x> <y> [workshop|stores|shipyard|fabricator|laboratory] (0-1023, 0-607)",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 3)
                                {
                                    m_app->GetConsole().PrintError("usage: terminal_press <x> <y> [workshop|stores|shipyard|fabricator|laboratory]");
                                    return;
                                }
                                static const std::map<std::string, MissionProps::Device> kStands{{"workshop", MissionProps::Device::Workshop},
                                                                                                {"stores", MissionProps::Device::Stores},
                                                                                                {"shipyard", MissionProps::Device::Shipyard},
                                                                                                {"fabricator", MissionProps::Device::Fabricator},
                                                                                                {"laboratory", MissionProps::Device::Laboratory}};
                                const auto which = args.size() > 3 ? kStands.find(args[3]) : kStands.end();
                                if (Stand* stand = which != kStands.end() ? StandOf(which->second) : nullptr)
                                {
                                    PressStand(which->second, stand->screen.Hit(std::atoi(args[1].c_str()), std::atoi(args[2].c_str())));
                                    return;
                                }
                                PressTerminal(m_shipTerminal.Hit(std::atoi(args[1].c_str()), std::atoi(args[2].c_str())));
                            });
    console.RegisterCommand("mission_hand", "Up close to a device, put the pointer on one of its controls, and press it: mission_hand <control|cover> [press] (-1: the mouse again)",
                            [this](const std::vector<std::string>& args)
                            {
                                m_deviceTry = args.size() >= 2 ? (args[1] == "cover" ? kDeviceTryCover : std::atoi(args[1].c_str())) : -1;
                                m_deviceTryPress = args.size() >= 3;
                            });
    console.RegisterCommand("mission_work",
                            "Work a mission thing as if pressed (a client asks the host, as a click does): mission_work <board 0-7|console 0-3|transmitter 0-2|marker n c|rack 0-6|plant 0-6|beacon 0-3|sample 0-7 (set 0-2, motor 3, feed 4, core 5, pack 6, cold case 7)|keypad 0-11|fusebox 0-8|cabinet 0-3>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 3)
                                {
                                    m_app->GetConsole().PrintError("usage: mission_work <board|console|transmitter|marker> <control>");
                                    return;
                                }
                                const int control = std::atoi(args[2].c_str());
                                bool done = false;
                                const auto work = [this](InteractionKind kind, int payload)
                                {
                                    if (IsAuthority())
                                    {
                                        return PerformMissionInteraction(kind, payload, LocalPlayerId());
                                    }
                                    WorkControl(kind, payload);
                                    return true;
                                };
                                if (args[1] == "board")
                                {
                                    done = work(InteractionKind::Breaker, control);
                                }
                                else if (args[1] == "console" || args[1] == "transmitter")
                                {
                                    done = work(InteractionKind::Terminal, control);
                                }
                                else if (args[1] == "cabinet")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kCabinetPayload + control);
                                }
                                else if (args[1] == "fusebox")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kBoxPayload + control);
                                }
                                else if (args[1] == "beacon")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kBeaconPayload + control);
                                }
                                else if (args[1] == "sample")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kSamplePayload + control);
                                }
                                else if (args[1] == "plant")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kPlantPayload + control);
                                }
                                else if (args[1] == "rack")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kRackPayload + control);
                                }
                                else if (args[1] == "keypad")
                                {
                                    done = work(InteractionKind::Terminal, MissionRules::kKeyPayload + control);
                                }
                                else if (args[1] == "marker")
                                {
                                    // Which marker, then which of its controls
                                    const int which = args.size() >= 4 ? std::atoi(args[3].c_str()) : 0;
                                    done = work(InteractionKind::Terminal, control * MissionRules::kMarkerControls + which);
                                }
                                if (!done)
                                {
                                    m_app->GetConsole().Print("Nothing came of it");
                                }
                            });
#endif
}

void PredationGame::ResetMission()
{
    m_deviceUsers.fill(0);
    m_hintRead = false;
    // The last plan's building lit again first
    for (const int circuit : m_missionPlan.circuits)
    {
        m_levelLights.SetPowered(circuit, true);
    }
    m_missionPlan = m_facility.Built() ? MissionPlan::Generate(m_facility.Plan(), m_facility.Seed(), ComplicationBudget()) : MissionPlan{};
    if (m_facility.Built())
    {
        PRED_LOG_INFO(Gameplay, "Mission: complications {:.1f} of a budget {:.1f}", m_missionPlan.Complexity(), ComplicationBudget());
    }
    // Work only where there is a contract for it, or a finding that led here
    const StarSystem* here = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* world = here != nullptr ? here->Find(m_campaign.body) : nullptr;
    const bool landingSite = world != nullptr && m_campaign.travel.region >= 0 && m_campaign.travel.region < static_cast<int>(world->regions.size()) &&
                             SiteSeedOf(world->regions[static_cast<size_t>(m_campaign.travel.region)]) == m_facility.Seed();
    if (m_facility.Built() && landingSite && ContractAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) == nullptr &&
        LeadAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) == nullptr)
    {
        m_missionPlan = MissionPlan::Exploring(m_facility.Seed());
        PRED_LOG_INFO(Gameplay, "Mission: none here (no contract, no finding): looking round");
    }
    // A beacon's place
    if (m_missionPlan.kind == MissionPlan::Kind::Beacon && !m_missionPlan.markers.empty())
    {
        m_missionPlan.markers.front() = HighGround();
    }
    for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
    {
        if (((m_missionPlan.heightSet >> m) & 1u) == 0u)
        {
            m_missionPlan.markers[m].y = m_facility.Terrain().Height(m_missionPlan.markers[m].x, m_missionPlan.markers[m].z);
        }
    }
    if (m_missionPlan.feedCut)
    {
        m_missionPlan.cabinet.y = m_facility.Terrain().Height(m_missionPlan.cabinet.x, m_missionPlan.cabinet.z);
    }
    // Nobody is left up close to a device that is gone
    if (DeviceOpen())
    {
        m_device = MissionProps::Device::None;
        m_deviceBlend = 0.0f;
        m_devicePace = 0.0f;
        m_deviceLeaving = false;
        m_wantMouseCaptured = true;
        UpdateMouseCapture();
    }
    // Sensors good enough draw every site's plan from orbit
    m_missionPlan.mapGiven = m_missionPlan.mapGiven || (m_facility.Built() && SensorTier() >= 3);
    m_mission = MissionRules::Start(m_missionPlan);
    m_downFor = 0.0f;
    m_downShot = false;
    m_downHurt = false;
    for (auto& [player, suit] : m_suits)
    {
        suit.bottled = suit.saved = false;
    }
    LayObjectives();
    m_missionProps.Build(m_scene, m_app->GetMeshes(), &m_app->GetTextures(), m_app->GetPhysics(), m_interactions, m_facility.Plan(), m_missionPlan, m_facility.Shuttle());
    m_facility.KeepCoverOff(m_missionPlan.markers);
    // What can be taken out of the ground there (Resources)
    BuildDeposits();
    BuildGas();
    BuildPower();
    RegisterSeats(1);
    RegisterShuttleDoors(1);
    BuildLifts();
    m_driveItem = m_items.IdOf("data_drive");
    m_recordsItem = m_items.IdOf("records_drive");
    // An archive's "drive" is the copy unit it was copied onto
    if (m_missionPlan.data == MissionPlan::Data::Archive)
    {
        m_driveItem = m_items.IdOf("archive_unit");
    }
    m_boardItem = m_items.IdOf("controller_board");
    m_copyItem = m_items.IdOf("copy_unit");
    m_hotItem = m_items.IdOf("salvage_core");
    m_hotDrums.clear();
    for (const FacilityLayout& building : m_facility.Plan().buildings)
    {
        for (size_t f = 0; f < building.fittings.size(); ++f)
        {
            if (FacilityFurniture::HotDrum(building, f))
            {
                const FacilityLayout::Fitted& drum = building.fittings[f];
                m_hotDrums.emplace_back(building.origin.x + drum.at.x * FacilityLayout::kCell,
                                        building.origin.y + static_cast<float>(drum.floor) * FacilityLayout::kStorey + 0.6f,
                                        building.origin.z + drum.at.y * FacilityLayout::kCell);
                PRED_LOG_INFO(Gameplay, "A drum giving off radiation at {:.1f} {:.1f} {:.1f}", m_hotDrums.back().x, m_hotDrums.back().y, m_hotDrums.back().z);
            }
        }
    }
    m_fuelItem = m_items.IdOf(m_missionPlan.kind == MissionPlan::Kind::Restore ? "scrubber_cartridge" : "fuel_can");
    m_beaconItems = {m_items.IdOf("beacon_mast"), m_items.IdOf("beacon_dish"), m_items.IdOf("beacon_cell")};
    m_drillItem = m_items.IdOf("core_drill");
    m_coreItem = m_items.IdOf("rock_core");
    m_drillCoolIn = MissionSpec::kDrillCoolSeconds;
    m_markerItem = m_items.IdOf("survey_marker");
    m_surveySent = m_mission;
    m_surveyPingIn = 0.0f;
    // The shuttle's tool case
    if (IsAuthority() && m_missionPlan.Valid())
    {
        PutToolsInShuttle();
        PutRecordsOnSite();
        PutSalvageOnSite();
        PutMarkersInShuttle();
        PutCopyUnitInShuttle();
        PutBeaconParts();
        if (m_missionPlan.kind == MissionPlan::Kind::Samples && m_drillItem != kInvalidItem)
        {
            PutInCrate(m_drillItem, 0);
        }
        // A signal still sending is tracked down with a direction finder
        if (m_missionPlan.kind == MissionPlan::Kind::Signal && m_items.IdOf("direction_finder") != kInvalidItem)
        {
            PutInCrate(m_items.IdOf("direction_finder"), 0);
        }
        if (m_missionPlan.chain && m_fuelItem != kInvalidItem)
        {
            // Where it is kept
            DropIntoWorld(m_fuelItem, 1, -1, -1, m_missionPlan.fuelCan, glm::vec3(0.0f));
        }
    }
    m_missionSendIn = 0.0f;
    m_missionHumIn = kHumEvery;
    m_missionOverFor = 0.0f;
    m_missionDocked = false;
    m_missionFoundNoPower = false;
    m_missionSeen = m_mission;
    m_foundNoPowerSeen = false;
    m_missionLeaving = false;
    AttachVehicleLamps();
    ShowMission();
    if (m_missionPlan.kind == MissionPlan::Kind::Survey)
    {
        PRED_LOG_INFO(Gameplay, "Mission: a survey, {} markers", m_missionPlan.markers.size());
        for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
        {
            PRED_LOG_INFO(Gameplay, "Mission: survey point {} at {:.1f} {:.1f} {:.1f}", m, m_missionPlan.markers[m].x, m_missionPlan.markers[m].y, m_missionPlan.markers[m].z);
        }
    }
    else if (m_missionPlan.AtTransmitter())
    {
        PRED_LOG_INFO(Gameplay, "Mission: a signal{}, its transmitter at {:.1f} {:.1f} {:.1f}", m_missionPlan.kind == MissionPlan::Kind::Revive ? " gone silent, to bring back" : ", to shut down", m_missionPlan.markers.front().x, m_missionPlan.markers.front().y,
                      m_missionPlan.markers.front().z);
    }
    else if (m_missionPlan.kind == MissionPlan::Kind::Samples)
    {
        for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
        {
            PRED_LOG_INFO(Gameplay, "Mission: samples -- outcrop {} at {:.1f} {:.1f} {:.1f}", m, m_missionPlan.markers[m].x, m_missionPlan.markers[m].y, m_missionPlan.markers[m].z);
        }
        const glm::vec3 cold = m_missionProps.ColdCaseAt();
        PRED_LOG_INFO(Gameplay, "Mission: samples -- the core drill on the shuttle's bench, the cold case at {:.2f} {:.2f} {:.2f}", cold.x, cold.y, cold.z);
    }
    else if (m_missionPlan.AtRack())
    {
        const char* kinds[] = {"", "to be pulled", "damaged", "an archive (the copy unit is in the shuttle)"};
        PRED_LOG_INFO(Gameplay, "Mission: the data is in a server rack in building {}, {}; its bay at {:.1f} {:.1f} {:.1f} facing {:.0f} deg{}{}", m_missionPlan.building,
                      kinds[static_cast<int>(m_missionPlan.data)], m_missionPlan.terminal.x, m_missionPlan.terminal.y, m_missionPlan.terminal.z, glm::degrees(m_missionPlan.terminalYaw),
                      m_missionPlan.powerOut ? ", its power out" : "",
                      m_missionPlan.data == MissionPlan::Data::Damaged ? fmt::format(", the other rack's hatch at {:.1f} {:.1f} {:.1f}", m_missionPlan.donor.x, m_missionPlan.donor.y, m_missionPlan.donor.z) : std::string());
    }
    else if (m_missionPlan.Valid() && m_missionPlan.kind != MissionPlan::Kind::Explore)
    {
        PRED_LOG_INFO(Gameplay, "Mission: {} a terminal in building {}, {}, at {:.1f} {:.1f} {:.1f}{}{}; {:.0f} s at it",
                      m_missionPlan.kind == MissionPlan::Kind::Recorder ? "the flight recorder is read at" : m_missionPlan.kind == MissionPlan::Kind::Restore ? "the station is restarted at" : m_missionPlan.kind == MissionPlan::Kind::Activate ? "the plant is started at" : "the data is on",
                      m_missionPlan.building, FloorName(m_missionPlan.floor, (m_missionPlan.building >= 0 && m_missionPlan.building < static_cast<int>(m_facility.Plan().buildings.size()) ? m_facility.Plan().buildings[static_cast<size_t>(m_missionPlan.building)].ground : 0)), m_missionPlan.terminal.x, m_missionPlan.terminal.y,
                      m_missionPlan.terminal.z, m_missionPlan.powerOut ? ", its power out" : "", m_missionPlan.mapGiven ? "" : ", no map",
                      m_missionPlan.downloadSeconds);
        if (m_missionPlan.chain)
        {
            PRED_LOG_INFO(Gameplay, "Mission: the plant is a chain -- filler at {:.1f} {:.1f} {:.1f} ({:.0f} deg), pump at {:.1f} {:.1f} {:.1f} ({:.0f} deg), valves at {:.1f} {:.1f} {:.1f} ({:.0f} deg), fuel at {:.1f} {:.1f} {:.1f}",
                          m_missionPlan.filler.x, m_missionPlan.filler.y, m_missionPlan.filler.z, glm::degrees(m_missionPlan.fillerYaw), m_missionPlan.pump.x, m_missionPlan.pump.y,
                          m_missionPlan.pump.z, glm::degrees(m_missionPlan.pumpYaw), m_missionPlan.valves.x, m_missionPlan.valves.y, m_missionPlan.valves.z,
                          glm::degrees(m_missionPlan.valvesYaw), m_missionPlan.fuelCan.x, m_missionPlan.fuelCan.y, m_missionPlan.fuelCan.z);
        }
        if (m_missionPlan.Secured())
        {
            PRED_LOG_INFO(Gameplay, "Mission: the terminal is secured, its code on a note at {:.1f} {:.1f} {:.1f}", m_missionPlan.clue.x, m_missionPlan.clue.y, m_missionPlan.clue.z);
        }
        if (m_missionPlan.feedCut)
        {
            PRED_LOG_INFO(Gameplay, "Mission: its feed is cut, the feeder cabinet at {:.1f} {:.1f} {:.1f}", m_missionPlan.cabinet.x, m_missionPlan.cabinet.y, m_missionPlan.cabinet.z);
        }
        if (m_missionPlan.Faulted())
        {
            PRED_LOG_INFO(Gameplay, "Mission: its supply is faulted, fuse F{} blown in the box at {:.1f} {:.1f} {:.1f}", m_missionPlan.blownFuse + 1, m_missionPlan.fuseBox.x, m_missionPlan.fuseBox.y, m_missionPlan.fuseBox.z);
        }
    }
}

void PredationGame::LayObjectives()
{
    const Objectives::Template* source = m_objectiveLibrary.Find(Objectives::TemplateFor(m_missionPlan.kind));
    m_objectives = source != nullptr && m_missionPlan.Valid() ? Objectives::Lay(*source, m_missionPlan) : Objectives::Graph{};
}

glm::vec3 PredationGame::MissionArrival(uint8_t player) const
{
    CinePose arrival;
    if (!m_facility.Shuttle().Socket("arrival", arrival))
    {
        return m_facility.Spawn();
    }
    const glm::vec3 across = arrival.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
    return arrival.position + across * ((static_cast<float>(player) - 1.5f) * 0.7f) + glm::vec3(0.0f, 0.1f, 0.0f);
}

void PredationGame::ShowMission()
{
    m_missionProps.SetColourSafe(cv_colourSafe.Get());
    const int part = MissionRules::NextBeaconPart(m_mission);
    m_missionProps.SetCarried(Carries(LocalPlayerId(), m_drillItem), Carries(LocalPlayerId(), m_coreItem),
                              part < MissionSpec::kBeaconParts && Carries(LocalPlayerId(), m_beaconItems[static_cast<size_t>(part)]));
    m_missionProps.SetWorked(m_deviceLeaving ? MissionProps::Device::None : m_device, m_deviceUsers[static_cast<size_t>(MissionProps::Device::ColdCase)] != 0);
    m_missionProps.Show(m_scene, m_interactions, &m_app->GetTextures(), m_mission, static_cast<float>(m_lightClock));
    // The building's lamps, each circuit through its breaker on the board
    for (size_t c = 0; c < m_missionPlan.circuits.size(); ++c)
    {
        const bool powered = m_mission.stage == Stage::None || (MissionRules::BreakerLive(m_mission, MissionRules::BreakerOf(m_missionPlan, c)) && !PowerCut(m_missionPlan.building));
        const int circuit = m_missionPlan.circuits[c];
        if (m_levelLights.Powered(circuit) != powered)
        {
            m_levelLights.SetPowered(circuit, powered);
        }
    }
    m_facility.ShowPower(m_scene, m_levelLights);
}

void PredationGame::PutToolsInShuttle()
{
    // On the tool shelf in its cabin, each on its painted place
    const Entity shelf = m_facility.Shuttle().Part("tool_shelf");
    const Transform* at = shelf.IsValid() ? m_scene.GetTransform(shelf) : nullptr;
    if (at == nullptr)
    {
        return;
    }
    const glm::vec3 along = at->rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 out = at->rotation * glm::vec3(-0.015f, 0.0f, 0.0f);
    float offset = -0.25f;
    for (const char* key : {"multitool", "circuit_tester"})
    {
        const ItemId item = m_items.IdOf(key);
        if (item == kInvalidItem)
        {
            continue;
        }
        const glm::vec3 where = at->position + out + glm::vec3(0.0f, 0.02f + m_items.Get(item)->size.y * 0.5f + 0.01f, 0.0f) + along * offset;
        offset += 0.33f;
        const int index = m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, item, 1, where, glm::vec3(0.0f), -1, -1);
        LayAlongShelf(index);
        if (m_sessionMode == SessionMode::Host && index >= 0)
        {
            m_host.Broadcast(PickupSpawnedEvent(static_cast<uint16_t>(index), static_cast<uint16_t>(item), 1, LoadToWire(-1), LoadToWire(-1), where, glm::vec3(0.0f)));
        }
    }
    PRED_LOG_INFO(Gameplay, "The shuttle's tools: on its shelf at {:.1f} {:.1f} {:.1f}", at->position.x, at->position.y, at->position.z);
}

void PredationGame::LayAlongShelf(int pickup)
{
    const Entity shelf = m_facility.Shuttle().Part("tool_shelf");
    const Transform* at = shelf.IsValid() ? m_scene.GetTransform(shelf) : nullptr;
    const WorldObjects::Pickup* placed = m_world.GetPickup(pickup);
    const Transform* where = placed != nullptr && placed->body.IsValid() ? m_scene.GetTransform(placed->entity) : nullptr;
    if (at == nullptr || where == nullptr || glm::distance(where->position, at->position) > 0.6f)
    {
        return;
    }
    Transform lying;
    lying.position = where->position;
    lying.rotation = at->rotation;
    m_app->GetPhysics().SetTransform(placed->body, lying);
}

void PredationGame::TakeBackTools()
{
    // The shelf's own pair go back on it, whoever has them; any others are theirs
    for (const char* key : {"multitool", "circuit_tester"})
    {
        const ItemId item = m_items.IdOf(key);
        if (item == kInvalidItem)
        {
            continue;
        }
        const bool left = std::any_of(m_world.Pickups().begin(), m_world.Pickups().end(), [&](const WorldObjects::Pickup& pickup) { return pickup.alive && pickup.item == item; });
        if (left || !IsAuthority())
        {
            continue;
        }
        for (uint8_t player = 0; player < kMaxPlayers; ++player)
        {
            if (Carries(player, item))
            {
                SpendItem(player, item);
                break;
            }
        }
    }
}

void PredationGame::PutRecordsOnSite()
{
    if (!m_missionPlan.HasExtra() || m_recordsItem == kInvalidItem)
    {
        return;
    }
    // Lying on its bench, a hair above it to settle there
    const int index = m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, m_recordsItem, 1, m_missionPlan.extra,
                                          glm::vec3(0.0f), -1, -1);
    if (m_sessionMode == SessionMode::Host && index >= 0)
    {
        m_host.Broadcast(PickupSpawnedEvent(static_cast<uint16_t>(index), static_cast<uint16_t>(m_recordsItem), 1, LoadToWire(-1), LoadToWire(-1),
                                            m_missionPlan.extra, glm::vec3(0.0f)));
    }
    PRED_LOG_INFO(Gameplay, "A records drive: in building {} at {:.1f} {:.1f} {:.1f}", m_missionPlan.extraBuilding, m_missionPlan.extra.x,
                  m_missionPlan.extra.y, m_missionPlan.extra.z);
}

bool PredationGame::AboardShuttle(ItemId item, uint8_t aboard) const
{
    if (item == kInvalidItem)
    {
        return false;
    }
    for (uint8_t player = 0; player < kMaxPlayers; ++player)
    {
        if (((aboard >> player) & 1u) != 0u && Carries(player, item))
        {
            return true;
        }
    }
    for (const WorldObjects::Pickup& pickup : m_world.Pickups())
    {
        if (pickup.alive && pickup.item == item)
        {
            if (const Transform* where = m_scene.GetTransform(pickup.entity); where != nullptr && m_facility.Shuttle().Aboard(where->position))
            {
                return true;
            }
        }
    }
    return false;
}

bool PredationGame::RecordsLying(glm::vec3* at) const
{
    if (m_recordsItem == kInvalidItem)
    {
        return false;
    }
    for (const WorldObjects::Pickup& pickup : m_world.Pickups())
    {
        if (pickup.alive && pickup.item == m_recordsItem)
        {
            if (at != nullptr)
            {
                if (const Transform* where = m_scene.GetTransform(pickup.entity))
                {
                    *at = where->position;
                }
            }
            return true;
        }
    }
    return false;
}

bool PredationGame::Carries(uint8_t player, ItemId item) const
{
    if (item == kInvalidItem)
    {
        return false;
    }
    if (player == LocalPlayerId())
    {
        return m_inventory.CountOf(item) > 0;
    }
    return m_sessionMode == SessionMode::Host && m_host.CarriedCount(player, static_cast<uint16_t>(item)) > 0;
}

std::string PredationGame::TesterReading(InteractionKind kind, int payload) const
{
    // What a circuit tester held to it reads
    char line[64];
    if (kind == InteractionKind::Breaker)
    {
        const int breaker = payload - MissionRules::kBoardBreaker;
        if (payload == MissionRules::kBoardMain)
        {
            if (!m_mission.fed)
            {
                return "INCOMING 0 V  NO SUPPLY";
            }
            return m_mission.boardMain ? "INCOMING 400 V  MAIN ON" : "INCOMING 400 V  MAIN OFF";
        }
        if (breaker >= 0 && breaker < MissionSpec::kBoardBreakers)
        {
            std::snprintf(line, sizeof(line), "CIRCUIT %d  %s", breaker + 1, breaker == m_missionPlan.boardFault ? "SHORT TO EARTH" : "INSULATION OK");
            return line;
        }
        return {};
    }
    if (kind == InteractionKind::Terminal && payload >= MissionRules::kCabinetPayload)
    {
        switch (payload - MissionRules::kCabinetPayload)
        {
        case MissionRules::kCabinetMain: return "FEED A  0 V  CABLE FAULT";
        case MissionRules::kCabinetStandby: return "FEED B  400 V";
        case MissionRules::kCabinetChangeover: return m_mission.fed ? "BUS  400 V" : "BUS  0 V";
        default: return {};
        }
    }
    if (kind == InteractionKind::Terminal && payload >= MissionRules::kBoxPayload)
    {
        const int control = payload - MissionRules::kBoxPayload;
        if (control < MissionRules::kBoxFuse)
        {
            return m_mission.boxIsolator ? "SUPPLY LIVE  230 V" : "ISOLATED  0 V";
        }
        const int fuse = control - MissionRules::kBoxFuse;
        const bool in = ((m_mission.boxFuses >> fuse) & 1u) != 0u;
        const bool blown = fuse == m_missionPlan.blownFuse && !m_mission.boxSpared;
        std::snprintf(line, sizeof(line), "F%d  %s", fuse + 1, !in ? "HOLDER OPEN" : blown ? "OPEN CIRCUIT - BLOWN" : "CONTINUITY OK");
        return line;
    }
    return {};
}

bool PredationGame::CrewCarries(ItemId item) const
{
    if (item == kInvalidItem)
    {
        return false;
    }
    if (m_inventory.CountOf(item) > 0)
    {
        return true;
    }
    if (m_sessionMode == SessionMode::Host)
    {
        const std::vector<RemotePlayerView>& others = RemotePlayers();
        return std::any_of(others.begin(), others.end(), [&](const RemotePlayerView& other) { return Carries(other.id, item); });
    }
    if (m_sessionMode != SessionMode::Client)
    {
        return false;
    }
    return std::none_of(m_world.Pickups().begin(), m_world.Pickups().end(),
                        [&](const WorldObjects::Pickup& pickup) { return pickup.alive && pickup.item == item; });
}

void PredationGame::BroadcastMission(bool quiet, int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event = MissionEvent(m_mission);
    event.quiet = quiet;
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

bool PredationGame::MissionBreakerAt(glm::vec3& at, float& yaw) const
{
    if (!m_missionPlan.Valid() || m_missionPlan.building < 0 || static_cast<size_t>(m_missionPlan.building) >= m_facility.Plan().buildings.size())
    {
        return false;
    }
    return BreakerPanel(m_facility.Plan().buildings[static_cast<size_t>(m_missionPlan.building)], at, yaw);
}

void PredationGame::ApplyMissionEvent(const WorldEventMessage& event)
{
    const MissionState was = m_mission;
    m_mission = MissionFrom(event);
    // A survey's markers come on their own
    m_mission.survey = was.survey;
    m_mission.markers = was.markers;
    if (!event.quiet)
    {
        if (was.stage == Stage::Find && m_mission.stage == Stage::Downloading)
        {
            PlayNamed("World/terminal_beep", m_missionPlan.terminal, 0.7f);
        }
        if (was.stage == Stage::Downloading && m_mission.stage == Stage::Carry)
        {
            PlayNamed("World/terminal_done", m_missionPlan.terminal, 0.8f);
        }
        if (!was.Launching() && m_mission.Launching())
        {
            PlayNamed("World/shuttle_alarm", ConsoleOf(m_facility.Shuttle()), 0.25f); // A square wave
        }
    }
    if (was.stage != Stage::Over && m_mission.stage == Stage::Over)
    {
        OnMissionOver();
    }
    ShowMission();
}

void PredationGame::HandInJobThings()
{
    // The drive and whatever else belongs to the job is the Company's
    for (const ItemDefinition& def : m_items.All())
    {
        if (!def.job)
        {
            continue;
        }
        for (int slot = 0; slot < m_inventory.SlotCount(); ++slot)
        {
            if (m_inventory.At(slot).item == def.id && !m_inventory.At(slot).IsEmpty())
            {
                m_inventory.RemoveFromSlot(slot, m_inventory.At(slot).count);
            }
        }
        if (m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : RemotePlayers())
            {
                if (const int carried = m_host.CarriedCount(remote.id, static_cast<uint16_t>(def.id)); carried > 0)
                {
                    m_host.TakeCarried(remote.id, static_cast<uint16_t>(def.id), carried);
                }
            }
        }
    }
}

void PredationGame::OnMissionOver()
{
    m_missionOverFor = 0.0f;
    m_missionDocked = false;
    // The host: what it came to, in the ship's log
    RecordExpedition();
    // What was taken out of the ground, carried aboard
    StowSamples(m_mission.aboard);
    HandInJobThings();
    TakeBackTools();
    PRED_LOG_INFO(Gameplay, "The shuttle has gone{}, {} aboard", m_mission.recovered ? " with the data" : " without the data",
                  std::popcount(static_cast<unsigned>(m_mission.aboard)));
    // It leaves
    if (IsAuthority() && m_map == MapChoice::Facility && HasCinematic(SiteFlight("surface_extraction")) && !m_missionLeaving)
    {
        m_missionLeaving = true;
        PlayCinematic(SiteFlight("surface_extraction"));
    }
}

void PredationGame::HoldDevice(int device, uint8_t player, bool hold)
{
    if (!IsAuthority() || device < 0 || device >= static_cast<int>(m_deviceUsers.size()) || player >= kMaxPlayers)
    {
        return;
    }
    uint8_t& users = m_deviceUsers[static_cast<size_t>(device)];
    const uint8_t was = users;
    const uint8_t bit = static_cast<uint8_t>(1u << player);
    users = static_cast<uint8_t>(hold ? users | bit : users & ~bit);
    if (users != was)
    {
        SendDeviceHolder(device, -1);
    }
}

void PredationGame::SendDeviceHolder(int device, int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::DeviceHeld;
    event.index = static_cast<uint8_t>(device);
    event.player = m_deviceUsers[static_cast<size_t>(device)];
    event.quiet = true;
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::TellDevice(MissionProps::Device device, bool at)
{
    // Several may work one device together
    if (IsAuthority())
    {
        HoldDevice(static_cast<int>(device), LocalPlayerId(), at);
    }
    else
    {
        m_client.SendInteract(static_cast<uint8_t>(InteractionKind::Device), static_cast<uint16_t>(static_cast<unsigned>(device) | (at ? 0u : 0x40u)));
    }
}

void PredationGame::EnterDevice(MissionProps::Device device)
{
    glm::vec3 eye;
    glm::vec3 target;
    if (!DeviceView(device, eye, target))
    {
        return;
    }
    TellDevice(device, true);
    // Hands free to work it
    if (m_deviceStowedSlot == Inventory::kNoSlot)
    {
        m_deviceStowedSlot = m_inventory.SelectedSlot();
        m_inventory.SelectSlot(Inventory::kNoSlot);
    }
    if (!DeviceOpen() || m_device != device)
    {
        m_deviceEye = eye;
        m_deviceTarget = target;
        m_deviceLean = glm::vec3(0.0f);
        m_deviceCoverSeen = 0.0f;
    }
    m_device = device;
    m_deviceOpenFor = 0.0f;
    m_deviceLeaving = false;
    m_deviceDoneFor = 0.0f;
    m_deviceForDoor = !m_missionProps.Workable(device, m_mission) && m_missionProps.Openable(device, m_mission);
    m_inventoryOpen = false;
    // The pointer, to work it with by hand
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
}

void PredationGame::LeaveDevice()
{
    if (!DeviceOpen() || m_deviceLeaving)
    {
        return;
    }
    DoDeviceWork();
    m_deviceLeaving = true;
    TellDevice(m_device, false);
    m_missionProps.Hover(m_scene, Entity{});
    m_missionProps.ShowControls(m_scene, m_device, 0.0f);
    m_terminalHover = {-1, -1};
    m_terminalDirty = true;
    DirtyStands();
    m_wantMouseCaptured = true;
    UpdateMouseCapture();
}

void PredationGame::UpdateDevice(float dt)
{
    // The host: a device left held by somebody gone or dead is free again
    if (IsAuthority())
    {
        for (size_t device = 0; device < m_deviceUsers.size(); ++device)
        {
            if (m_deviceUsers[device] == 0)
            {
                continue;
            }
            const std::vector<RemotePlayerView>& remotes = RemotePlayers();
            glm::vec3 eye{0.0f};
            glm::vec3 target{0.0f};
            const bool placed = DeviceView(static_cast<MissionProps::Device>(device), eye, target);
            for (uint8_t player = 0; player < kMaxPlayers; ++player)
            {
                const bool there = player == LocalPlayerId()
                                       ? static_cast<size_t>(m_device) == device && !m_deviceLeaving
                                       : std::any_of(remotes.begin(), remotes.end(), [&](const RemotePlayerView& remote)
                                                     { return remote.id == player && (remote.alive || remote.drone.active) &&
                                                              (!placed || glm::distance(remote.alive ? remote.position : remote.drone.position, target) < 4.0f); });
                if (!there)
                {
                    HoldDevice(static_cast<int>(device), player, false);
                }
            }
        }
    }
    if (!DeviceOpen() || m_deviceBlend < 1.0f)
    {
        m_testerReading.clear();
    }
    if (!DeviceOpen())
    {
        return;
    }
    // Up to it, and a little slower back; turned round half way it slows first
    constexpr float kGoing = 0.6f;
    constexpr float kComing = 0.85f;
    const float pace = m_deviceLeaving ? -1.0f / kComing : 1.0f / kGoing;
    m_devicePace += (pace - m_devicePace) * (1.0f - std::exp(-14.0f * dt));
    m_deviceBlend = std::clamp(m_deviceBlend + m_devicePace * dt, 0.0f, 1.0f);
    if ((m_deviceBlend >= 1.0f && m_devicePace > 0.0f) || (m_deviceBlend <= 0.0f && m_devicePace < 0.0f))
    {
        m_devicePace = 0.0f;
    }
    // What is worked there may change what the picture has to take in: followed, not jumped to
    if (glm::vec3 seenFrom, seen; !m_deviceLeaving && DeviceView(m_device, seenFrom, seen))
    {
        const float follow = 1.0f - std::exp(-6.0f * dt);
        m_deviceEye = glm::mix(m_deviceEye, seenFrom, follow);
        if (m_deviceCoverSeen > 0.001f)
        {
            const float away = glm::distance(seenFrom, seen);
            const float near = std::clamp(0.85f - glm::distance(m_deviceCover, seenFrom), 0.0f, 0.5f);
            seenFrom -= glm::normalize(seen - seenFrom) * near * m_deviceCoverSeen;
            const glm::vec3 round = glm::normalize(m_deviceCover - seenFrom + glm::vec3(1e-6f));
            seen = seenFrom + glm::normalize(glm::mix(glm::normalize(seen - seenFrom), round, 0.7f * m_deviceCoverSeen) + glm::vec3(1e-6f)) * away;
        }
        m_deviceTarget = glm::mix(m_deviceTarget, seen, follow);
    }
    // Once there, what there is to work at it shown
    m_deviceOpenFor += dt;
    if (!m_deviceLeaving)
    {
        const float shown = m_deviceBlend >= 1.0f ? std::clamp(1.0f - (m_deviceOpenFor - kGoing) / 2.5f, 0.0f, 1.0f) : 0.0f;
        m_missionProps.ShowControls(m_scene, m_device, shown * (0.55f + 0.45f * std::sin(m_deviceOpenFor * 6.0f)));
    }
    if (m_deviceLeaving)
    {
        if (m_deviceBlend <= 0.0f)
        {
            m_device = MissionProps::Device::None;
            m_deviceLeaving = false;
            // What was in the hand, back in it
            if (m_deviceStowedSlot != Inventory::kNoSlot && m_inventory.SelectedSlot() == Inventory::kNoSlot && !m_inventory.At(m_deviceStowedSlot).IsEmpty())
            {
                m_inventory.SelectSlot(m_deviceStowedSlot);
            }
            m_deviceStowedSlot = Inventory::kNoSlot;
        }
        return;
    }
    glm::vec3 eye;
    glm::vec3 target;
    if (!DeviceView(m_device, eye, target) || !Hands() || HeldLocally() || m_hidingSpot >= 0 || m_screen != Screen::Playing)
    {
        LeaveDevice();
        return;
    }
    // Stepping away, or looking away (the sights' button), is leaving it
    Input& input = m_app->GetInput();
    for (const char* action : {"move_forward", "move_back", "move_left", "move_right", "jump", "aim"})
    {
        if (input.WasActionPressed(action))
        {
            LeaveDevice();
            return;
        }
    }
    // Nothing left to do at it
    const bool terminal = m_device == MissionProps::Device::ShipTerminal;
    const bool stand = StandOf(m_device) != nullptr;
    const bool usable = m_missionProps.Workable(m_device, m_mission) || (m_deviceForDoor && m_missionProps.Openable(m_device, m_mission));
    if (stand ? !StandUsable(m_device) : terminal ? !(m_campaignOpen && m_map == MapChoice::Ship) : !usable)
    {
        m_missionProps.Hover(m_scene, Entity{});
        m_deviceDoneFor += dt;
        if (m_deviceDoneFor > 1.4f)
        {
            LeaveDevice();
        }
        return;
    }
    m_deviceDoneFor = 0.0f;
    if (m_deviceBlend < 1.0f || m_paused || m_app->IsConsoleOpen() || ImGui::GetIO().WantCaptureMouse)
    {
        m_missionProps.Hover(m_scene, Entity{});
        return;
    }
    Renderer& renderer = m_app->GetRenderer();
    const float width = static_cast<float>(std::max<int>(renderer.Width(), 1));
    const float height = static_cast<float>(std::max<int>(renderer.Height(), 1));
    const glm::vec2 pointer = input.MousePosition();
    const float halfHorizontal = std::tan(glm::radians(cv_fov.Get()) * 0.5f);
    const float halfVertical = halfHorizontal / (width / height);
    float x = (pointer.x / width) * 2.0f - 1.0f;
    float y = 1.0f - (pointer.y / height) * 2.0f;
    const glm::quat turn = glm::quatLookAtRH(glm::normalize(target - eye), glm::vec3(0.0f, 1.0f, 0.0f));
    if (const auto controls = m_deviceTry >= 0 ? m_missionProps.Controls(m_device, m_scene, m_interactions, true) : std::vector<std::pair<Entity, glm::vec3>>{};
        !controls.empty())
    {
        const auto cover = std::find_if(controls.begin(), controls.end(), [&](const auto& control) { return m_missionProps.EdgeOf(m_scene, control.first).has_value(); });
        const glm::vec3 local = glm::inverse(turn) * ((m_deviceTry == kDeviceTryCover && cover != controls.end() ? *cover : controls[static_cast<size_t>(m_deviceTry) % controls.size()]).second - eye);
        x = local.x / (std::max(-local.z, 0.05f) * halfHorizontal);
        y = local.y / (std::max(-local.z, 0.05f) * halfVertical);
    }
    const glm::vec3 direction = glm::normalize(turn * glm::vec3(x * halfHorizontal, y * halfVertical, -1.0f));
    const bool worked = input.WasActionPressed("fire") || std::exchange(m_deviceTryPress, false);
    // The ship's terminal
    if (terminal)
    {
        TerminalPointer(eye, direction, input.WasActionPressed("fire"), input.WheelDelta());
        return;
    }
    if (stand)
    {
        StandPointer(m_device, eye, direction, input.WasActionPressed("fire"), input.WheelDelta());
        return;
    }
    const InteractionSystem::Focus& focus = m_interactions.UpdateFocus(m_scene, m_app->GetPhysics(), eye, direction, 5.0f, true);
    bool on = focus.valid && m_missionProps.DeviceOf(focus.entity) == m_device;
    Entity under = on ? focus.entity : Entity{};
    InteractionKind kind = focus.kind;
    int payload = focus.payload;
    // Nothing right under the pointer
    if (!on)
    {
        const glm::quat into = glm::inverse(turn);
        float best = 0.07f; // Of the screen's height, from the pointer
        for (const auto& [entity, at] : m_missionProps.Controls(m_device, m_scene, m_interactions, true))
        {
            const glm::vec3 local = into * (at - eye);
            if (-local.z < 0.05f)
            {
                continue;
            }
            const glm::vec2 seen{local.x / (-local.z * halfHorizontal), local.y / (-local.z * halfVertical)};
            const float off = glm::length(glm::vec2((seen.x - x) * (width / height), seen.y - y)) * 0.5f;
            if (off < best)
            {
                if (const Interactable* interactable = m_interactions.Find(entity))
                {
                    best = off;
                    under = entity;
                    kind = interactable->kind;
                    payload = interactable->payload;
                    on = true;
                }
            }
        }
    }
    m_missionProps.Hover(m_scene, under);
    const Interactable* hovered = on ? m_interactions.Find(under) : nullptr;
    // A hand to what is worked, and away again
    const glm::vec3 ahead = glm::normalize(target - eye);
    if (hovered != nullptr && worked)
    {
        DoDeviceWork();
        m_deviceSide = x < -0.12f ? 0 : x > 0.12f ? 1 : m_deviceSide;
        // A door by the hand whose palm goes flat on it: on its front to shut it, on its edge to open it
        if (const std::optional<MissionProps::Edge> door = m_missionProps.EdgeOf(m_scene, under); door.has_value() && glm::length(door->face) > 0.5f)
        {
            const float faces = glm::dot(glm::cross(ahead, glm::vec3(0.0f, 1.0f, 0.0f)), door->open > 0.5f ? door->face : door->away);
            m_deviceSide = faces < -0.35f ? 0 : faces > 0.35f ? 1 : m_deviceSide;
        }
        m_deviceWorked = under;
        m_deviceGrip = m_missionProps.GripOf(under);
        m_devicePress = 1.0f;
        m_deviceHold = nullptr;
        m_deviceHoldShut = false;
        const glm::vec3 across = glm::normalize(glm::cross(ahead, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-6f));
        const glm::vec3 from = across * (m_deviceSide == 0 ? -0.85f : 0.85f) - glm::vec3(0.0f, 0.5f, 0.0f) - ahead * 0.3f;
        m_deviceBar = m_deviceGrip == WorkGrip::Fist ? m_missionProps.BarOf(m_scene, m_missionProps.HandleOf(under), hovered->focusOffset, from) : std::nullopt;
        const Transform* control = m_scene.GetTransform(m_missionProps.HandleOf(under));
        m_deviceTurned = control != nullptr ? control->rotation : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
    m_testerReading = on && Carries(LocalPlayerId(), m_items.IdOf("circuit_tester")) ? TesterReading(kind, payload) : std::string();
    if (on && worked)
    {
        if (hovered != nullptr && m_sessionMode == SessionMode::Host)
        {
            ShareReach(LocalPlayerId(), m_interactions.FocusPoint(m_scene, *hovered), m_deviceGrip);
        }
        m_deviceWork = DeviceWork{kind, payload};
        if (hovered == nullptr)
        {
            DoDeviceWork();
        }
    }
}

void PredationGame::FollowDevice(float dt)
{
    // After whatever it has hold of has moved
    glm::vec3 eye;
    glm::vec3 target;
    if (!DeviceOpen() || m_deviceBlend < 1.0f || m_deviceLeaving || !DeviceView(m_device, eye, target))
    {
        return;
    }
    const glm::vec3 ahead = glm::normalize(target - eye);
    const std::optional<MissionProps::Edge> edge = m_devicePress > 0.0f ? m_missionProps.EdgeOf(m_scene, m_deviceWorked) : std::nullopt;
    // Leaning to what is out of an arm's reach
    const Transform* worked = m_devicePress > 0.0f ? m_scene.GetTransform(m_deviceWorked) : nullptr;
    glm::vec3 lean(0.0f);
    if (worked != nullptr)
    {
        const glm::vec3 chest = eye - glm::vec3(0.0f, 0.25f, 0.0f) + ahead * std::clamp(glm::distance(eye, target) - 0.6f, 0.0f, 0.5f);
        glm::vec3 to = (edge.has_value() ? edge->at : worked->position) - chest;
        const float beyond = std::clamp(glm::length(to) - 0.6f, 0.0f, 0.4f);
        to.y = 0.0f;
        lean = glm::normalize(to + glm::vec3(1e-6f)) * beyond;
        // Round to the side of a bar that points at the chest
        if (m_deviceBar.has_value() && !m_deviceBar->rim && std::abs(glm::dot(worked->rotation * m_deviceBar->axis, ahead)) > 0.7f)
        {
            const glm::vec3 across = glm::normalize(glm::cross(ahead, glm::vec3(0.0f, 1.0f, 0.0f)) + glm::vec3(1e-6f));
            lean += across * (m_deviceSide == 0 ? -0.22f : 0.22f);
        }
    }
    m_deviceLean += (lean - m_deviceLean) * (1.0f - std::exp(-9.0f * dt));
    // Looking round to a cover as it is shut
    const bool shutting = edge.has_value() && (m_deviceWork.has_value() ? edge->open > 0.5f : !m_deviceOpening && edge->open > 0.1f);
    if (shutting)
    {
        m_deviceCover = edge->at;
    }
    m_deviceCoverSeen += ((shutting ? 1.0f : 0.0f) - m_deviceCoverSeen) * (1.0f - std::exp(-6.0f * dt));
    if (edge.has_value())
    {
        // A door or a lid round its free edge: all the way shut, and let go of once it is well open
        if (m_deviceWork.has_value())
        {
            m_deviceOpening = edge->open < 0.5f;
        }
        const bool swinging = edge->moving && !m_deviceWork.has_value();
        m_devicePress = !swinging ? std::max(m_devicePress - dt / 0.45f, 0.0f) : m_deviceOpening && edge->open > 0.4f ? 0.0f : 0.35f;
        const bool pushed = !m_deviceOpening && glm::length(edge->face) > 0.5f;
        m_body.ReachWith(m_deviceSide, pushed ? edge->faceAt + edge->face * (0.2f * glm::smoothstep(0.55f, 0.95f, m_devicePress)) : edge->at, pushed ? -edge->face : glm::length(edge->top) > 0.5f ? -edge->top : -edge->away, WorkGrip::Side);
        const bool shut = edge->open <= 0.02f;
        if (m_deviceHold == nullptr || shut != m_deviceHoldShut)
        {
            m_deviceHold = std::make_shared<SolidShape>(m_missionProps.HoldOf(m_scene, m_deviceWorked, edge->at, eye, shut));
            m_deviceHoldShut = shut;
        }
        m_body.ReachRound(m_deviceSide, m_deviceHold, m_scene.GetTransform(m_deviceWorked)->Matrix());
        if (m_devicePress <= 0.5f)
        {
            DoDeviceWork();
        }
    }
    else if (const Interactable* taken = m_devicePress > 0.0f ? m_interactions.Find(m_deviceWorked) : nullptr)
    {
        const Transform* control = m_scene.GetTransform(m_missionProps.HandleOf(m_deviceWorked));
        m_devicePress = std::max(m_devicePress - dt / (m_deviceBar.has_value() ? 0.6f : 0.45f), 0.0f);
        if (m_devicePress <= 0.62f)
        {
            DoDeviceWork();
        }
        // On it, and moving with it: a button pushed in, a switch thrown, a lever where it goes
        const float done = 1.0f - m_devicePress;
        const float onto = glm::smoothstep(0.0f, 0.4f, done);
        const float thrown = glm::smoothstep(0.4f, 0.75f, done);
        const glm::quat turned = control != nullptr ? control->rotation * glm::inverse(m_deviceTurned) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        if (m_deviceBar.has_value() && control != nullptr)
        {
            // Round the bar or the rim, and let go once the arm can follow it no further
            const glm::vec3 axis = control->rotation * m_deviceBar->axis;
            const glm::vec3 at = control->position + control->rotation * m_deviceBar->at - ahead * (0.05f * (1.0f - onto));
            // Kept hold of for as long as it is on the move
            const glm::quat was = std::exchange(m_deviceTurnWas, control->rotation);
            if (glm::length(glm::vec4(was.x, was.y, was.z, was.w) - glm::vec4(control->rotation.x, control->rotation.y, control->rotation.z, control->rotation.w)) > 1e-4f)
            {
                m_devicePress = std::max(m_devicePress, 0.2f);
            }
            const float most = m_deviceBar->rim ? 0.95f : m_deviceBar->swung ? 3.0f : 1.4f;
            if (glm::angle(turned) > most && glm::angle(turned) < glm::two_pi<float>() - most)
            {
                m_devicePress = 0.0f;
                DoDeviceWork();
            }
            // A rim from outside it, the fingers over its edge to the back; a bar from the front, the hand turning with it
            const glm::vec3 against = glm::normalize(ahead * 0.85f - glm::vec3(0.0f, 0.5f, 0.0f));
            const glm::vec3 onBar = m_deviceBar->swung ? ahead : control->rotation * (glm::inverse(m_deviceTurned) * against);
            const glm::vec3 outward = glm::normalize(control->rotation * glm::cross(m_deviceBar->axis, glm::inverse(control->rotation) * ahead) + glm::vec3(1e-6f));
            const glm::vec3 rimward = glm::dot(outward, at - control->position) > 0.0f ? -outward : outward;
            m_body.ReachWith(m_deviceSide, at, m_deviceBar->rim ? glm::normalize(ahead * 0.5f + rimward * 0.87f) : onBar, m_deviceGrip);
            m_body.ReachAlong(m_deviceSide, axis);
            if (m_deviceHold == nullptr)
            {
                m_deviceHold = std::make_shared<SolidShape>(MissionProps::ShapeOf(*m_deviceBar));
            }
            m_body.ReachRound(m_deviceSide, m_deviceHold, control->Matrix());
        }
        else
        {
            const bool turns = std::abs(turned.w) < 0.9998f;
            glm::vec3 at = m_interactions.FocusPoint(m_scene, *taken) - ahead * (0.05f * (1.0f - onto));
            at -= m_deviceGrip == WorkGrip::Pinch && !turns ? glm::vec3(0.0f, 0.03f * thrown, 0.0f) : m_deviceGrip == WorkGrip::Point ? ahead * (0.03f * thrown) : glm::vec3(0.0f);
            m_body.ReachWith(m_deviceSide, at, ahead, m_deviceGrip);
            // A knob rolls the hand over with it
            const float roll = 2.0f * std::atan2(glm::dot(glm::vec3(turned.x, turned.y, turned.z), ahead), turned.w);
            m_body.ReachRoll(m_deviceSide, std::clamp(std::remainder(roll, glm::two_pi<float>()), -0.9f, 0.9f));
            if (control != nullptr && m_deviceGrip != WorkGrip::Point)
            {
                if (m_deviceHold == nullptr)
                {
                    m_deviceHold = std::make_shared<SolidShape>(m_missionProps.HoldOf(m_scene, m_deviceWorked, m_interactions.FocusPoint(m_scene, *taken), eye, false));
                }
                m_body.ReachRound(m_deviceSide, m_deviceHold, control->Matrix());
            }
        }
    }
    else
    {
        m_devicePress = 0.0f;
        DoDeviceWork();
    }
}

void PredationGame::DoDeviceWork()
{
    if (const std::optional<DeviceWork> work = std::exchange(m_deviceWork, std::nullopt))
    {
        // As it gives: a cover pulled, a button pushed, a lever thrown
        if (DeviceOpen())
        {
            const float side = m_deviceSide == 0 ? -1.0f : 1.0f;
            m_viewMotion.Punch(m_deviceHoldShut ? glm::vec3(0.0f, -0.12f * side, 0.2f * side)
                                                : m_deviceGrip == WorkGrip::Point ? glm::vec3(0.1f, 0.0f, 0.0f) : glm::vec3(-0.25f, 0.0f, 0.1f * side));
        }
        WorkControl(work->kind, work->payload);
    }
}

bool PredationGame::DeviceView(MissionProps::Device device, glm::vec3& eye, glm::vec3& target) const
{
    if (device == MissionProps::Device::ShipTerminal)
    {
        return TerminalPose(eye, target);
    }
    if (StandOf(device) != nullptr)
    {
        return StandView(device, eye, target);
    }
    if (!m_missionProps.View(device, eye, target))
    {
        return false;
    }
    // Stood back far enough that every one of its controls is in the picture
    const std::vector<glm::vec3> points = m_missionProps.ControlPoints(device, m_scene, m_interactions);
    if (points.empty())
    {
        return true;
    }
    const Renderer& renderer = m_app->GetRenderer();
    const float aspect = static_cast<float>(std::max<int>(renderer.Width(), 1)) / static_cast<float>(std::max<int>(renderer.Height(), 1));
    constexpr float kKeepIn = 0.8f; // Of the way out to the edge
    const float halfHorizontal = std::tan(glm::radians(cv_fov.Get()) * 0.5f) * kKeepIn;
    const float halfVertical = halfHorizontal / std::max(aspect, 0.1f);
    const glm::vec3 back = eye - target;
    for (int step = 0; step < 24; ++step)
    {
        const glm::quat turn = glm::quatLookAtRH(glm::normalize(target - eye), glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::quat into = glm::inverse(turn);
        bool fits = true;
        for (const glm::vec3& point : points)
        {
            const glm::vec3 local = into * (point - eye);
            const float depth = -local.z;
            fits = fits && depth > 0.12f && std::abs(local.x) <= depth * halfHorizontal && std::abs(local.y) <= depth * halfVertical;
        }
        if (fits)
        {
            break;
        }
        eye = target + back * std::pow(1.08f, static_cast<float>(step + 1));
    }
    return true;
}

float PredationGame::DeviceEase() const
{
    // Starts and stops with no jerk at either end
    const float t = m_deviceBlend;
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

void PredationGame::DeviceCamera(glm::mat4& view, glm::vec3& eye) const
{
    if (!DeviceOpen() || m_deviceBlend <= 0.0f)
    {
        return;
    }
    // Eased from wherever the eye is to the device and back
    const float blend = DeviceEase();
    const glm::mat4 world = glm::inverse(view);
    const glm::vec3 at = glm::mix(glm::vec3(world[3]), m_deviceEye, blend);
    // Turned and tipped apart, so the picture never leans on the way
    const glm::vec3 ahead = -glm::vec3(world[2]);
    const glm::vec3 there = glm::normalize(m_deviceTarget - m_deviceEye);
    const auto yawOf = [](const glm::vec3& way) { return std::atan2(-way.x, -way.z); };
    const auto pitchOf = [](const glm::vec3& way) { return std::asin(std::clamp(way.y, -1.0f, 1.0f)); };
    const glm::quat upright = glm::angleAxis(yawOf(ahead), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(pitchOf(ahead), glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::quat lean = glm::inverse(upright) * glm::normalize(glm::quat_cast(glm::mat3(world)));
    const float yaw = yawOf(ahead) + std::remainder(yawOf(there) - yawOf(ahead), glm::two_pi<float>()) * blend;
    const glm::quat turn = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f)) *
                           glm::angleAxis(glm::mix(pitchOf(ahead), pitchOf(there), blend), glm::vec3(1.0f, 0.0f, 0.0f)) *
                           glm::slerp(lean, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), blend);
    view = glm::inverse(glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn));
    eye = at;
}

void PredationGame::WorkControl(InteractionKind kind, int payload)
{
    if (kind == InteractionKind::Terminal && payload == MissionRules::kPlantPayload + MissionRules::kFillerPour && !Carries(LocalPlayerId(), m_fuelItem) &&
        (m_missionPlan.kind != MissionPlan::Kind::Restore || (m_mission.plant & MissionState::kSpentOut) != 0u))
    {
        return;
    }
    if (kind == InteractionKind::Terminal && payload == MissionRules::kPlantPayload + MissionRules::kFillerPour && Carries(LocalPlayerId(), m_fuelItem) &&
        m_missionPlan.kind == MissionPlan::Kind::Restore && (m_mission.plant & MissionState::kSpentOut) == 0u)
    {
        return;
    }
    if (kind == InteractionKind::Terminal && m_missionPlan.AtConsole() && payload >= 1 && payload <= MissionRules::kConsoleSystems &&
        !MissionRules::PlantReady(m_mission, m_missionPlan))
    {
        PlayNamed("World/terminal_dead", m_missionPlan.terminal, 0.6f);
        return;
    }
    // A rack's controls wanting something carried, without it
    if (kind == InteractionKind::Terminal && payload >= MissionRules::kRackPayload && payload < MissionRules::kRackPayload + MissionRules::kRackControls)
    {
        const int control = payload - MissionRules::kRackPayload;
        const bool wanting = (control == MissionRules::kRackSlot && !Carries(LocalPlayerId(), m_boardItem)) ||
                             (control == MissionRules::kRackPort && !Carries(LocalPlayerId(), m_copyItem)) ||
                             (control == MissionRules::kDonorBoard && !Carries(LocalPlayerId(), m_items.IdOf("multitool"))) ||
                             (control == MissionRules::kRackSled && m_missionPlan.data == MissionPlan::Data::Archive);
        if (wanting)
        {
            PlayNamed("World/door_locked", m_missionPlan.terminal, 0.4f);
            return;
        }
    }
    const int boxControl = payload - MissionRules::kBoxPayload;
    if (kind == InteractionKind::Terminal && boxControl >= MissionRules::kBoxScrew && boxControl < MissionRules::kBoxIsolator &&
        !Carries(LocalPlayerId(), m_items.IdOf("multitool")))
    {
        PlayNamed("World/door_locked", m_missionPlan.fuseBox, 0.5f);
        return;
    }
    // A station's console with no power
    if (kind == InteractionKind::Terminal && payload < MissionRules::kKeyPayload && !(m_mission.powered && m_mission.supplied) && !m_missionPlan.AtMarkers())
    {
        m_missionFoundNoPower = true;
        PlayNamed("World/terminal_dead", m_missionPlan.terminal, 0.7f);
        return;
    }
    if (m_sessionMode == SessionMode::Client)
    {
        m_client.SendInteract(static_cast<uint8_t>(kind), static_cast<uint16_t>(payload));
        return;
    }
    PerformInteraction(kind, payload, LocalPlayerId());
}

bool PredationGame::SoundWorked(MissionRules::Worked worked, const glm::vec3& at, uint8_t player, const char* opened)
{
    // Heard by everybody near it (ShareSound), and by whatever listens
    switch (worked)
    {
    case MissionRules::Worked::Nothing: return false;
    case MissionRules::Worked::Opened:
        ShareSound(opened, at, 0.8f);
        MakeNoise(NoiseKind::Item, at, kHumReach, player);
        break;
    case MissionRules::Worked::Switched: ShareSound("World/switch", at, 0.7f); break;
    case MissionRules::Worked::Tripped:
        ShareSound("World/spark", at, 1.0f);
        ShareSound("World/breaker", at, 0.8f);
        MakeNoise(NoiseKind::Door, at, kBreakerReach, player);
        break;
    case MissionRules::Worked::Done:
        ShareSound("World/switch", at, 0.7f);
        ShareSound("World/breaker", at, 1.0f);
        MakeNoise(NoiseKind::Door, at, kBreakerReach, player);
        break;
    }
    return true;
}

bool PredationGame::PerformMissionInteraction(InteractionKind kind, int index, uint8_t player)
{
    if (!IsAuthority())
    {
        return false;
    }
    switch (kind)
    {
    case InteractionKind::Terminal:
        // A survey's marker
        if (m_missionPlan.kind == MissionPlan::Kind::Survey)
        {
            return PerformSurveyInteraction(index, player);
        }
        if (m_missionPlan.AtTransmitter())
        {
            // A signal's transmitter (its one marker), worked by hand
            if (m_missionPlan.markers.empty() || index < 0 || index >= 4)
            {
                return false;
            }
            const glm::vec3 foot = m_missionPlan.markers.front();
            const MissionRules::Worked worked = MissionRules::WorkTransmitter(m_mission, m_missionPlan, index);
            if (!SoundWorked(worked, foot + glm::vec3(0.0f, 0.35f, 0.0f), player, "World/crate_open"))
            {
                return false;
            }
            PRED_LOG_INFO(Gameplay, "Player {} worked the transmitter ({}): {}", player, index, WorkedName(worked));
            break;
        }
        // A beacon put together and aimed
        if (index >= MissionRules::kBeaconPayload && index < MissionRules::kBeaconPayload + MissionRules::kBeaconControls)
        {
            return PerformBeaconInteraction(index - MissionRules::kBeaconPayload, player);
        }
        if (index >= MissionRules::kSamplePayload && index < MissionRules::kSamplePayload + MissionRules::kSampleControls)
        {
            return PerformSampleInteraction(index - MissionRules::kSamplePayload, player);
        }
        // A plant's chain
        if (index >= MissionRules::kPlantPayload && index < MissionRules::kPlantPayload + MissionRules::kPlantControls)
        {
            return PerformPlantInteraction(index - MissionRules::kPlantPayload, player);
        }
        // A server rack's drive bay
        if (index >= MissionRules::kRackPayload && index < MissionRules::kRackPayload + MissionRules::kRackControls)
        {
            return PerformRackInteraction(index - MissionRules::kRackPayload, player);
        }
        if (index >= MissionRules::kCabinetPayload)
        {
            // A cut feed's cabinet
            const MissionRules::Worked worked = MissionRules::WorkCabinet(m_mission, m_missionPlan, index - MissionRules::kCabinetPayload);
            if (!SoundWorked(worked, m_missionPlan.cabinet + glm::vec3(0.0f, 0.9f, 0.0f), player, "World/locker"))
            {
                return false;
            }
            PRED_LOG_INFO(Gameplay, "Player {} worked the feeder cabinet ({}): {}{}", player, index - MissionRules::kCabinetPayload, WorkedName(worked),
                          worked == MissionRules::Worked::Done ? (m_mission.powered ? ", the building is fed and its power back" : ", the building is fed") : "");
            break;
        }
        if (index >= MissionRules::kBoxPayload)
        {
            // A faulted terminal's supply box
            const bool tool = Carries(player, m_items.IdOf("multitool"));
            const MissionRules::Worked worked = MissionRules::WorkBox(m_mission, m_missionPlan, index - MissionRules::kBoxPayload, tool);
            if (!SoundWorked(worked, m_missionPlan.fuseBox, player, "World/crate_open"))
            {
                return false;
            }
            PRED_LOG_INFO(Gameplay, "Player {} worked the supply box ({}): {}{}", player, index - MissionRules::kBoxPayload, WorkedName(worked),
                          worked == MissionRules::Worked::Done ? ", the terminal has its supply" : "");
            break;
        }
        if (index >= MissionRules::kKeyPayload)
        {
            // A secured terminal's keypad
            const MissionRules::Worked worked = MissionRules::WorkKeypad(m_mission, m_missionPlan, index - MissionRules::kKeyPayload);
            switch (worked)
            {
            case MissionRules::Worked::Nothing: return false;
            case MissionRules::Worked::Tripped: ShareSound("World/terminal_dead", m_missionPlan.terminal, 0.8f); break;
            case MissionRules::Worked::Done: ShareSound("World/terminal_done", m_missionPlan.terminal, 0.8f); break;
            case MissionRules::Worked::Opened:
            case MissionRules::Worked::Switched: ShareSound("World/terminal_beep", m_missionPlan.terminal, 0.35f); break;
            }
            PRED_LOG_INFO(Gameplay, "Player {} pressed the keypad's {}: {}", player, index - MissionRules::kKeyPayload,
                          worked == MissionRules::Worked::Done ? "let in" : worked == MissionRules::Worked::Tripped ? "refused" : "typed");
            break;
        }
        if (index > 0)
        {
            // A station's console
            const MissionRules::Worked worked = MissionRules::WorkConsole(m_mission, m_missionPlan, index - 1);
            if (!SoundWorked(worked, m_missionPlan.terminal, player, ""))
            {
                return false;
            }
            m_missionHumIn = kHumEvery;
            PRED_LOG_INFO(Gameplay, "Player {} worked the console's switch {}: {}", player, index, WorkedName(worked));
            break;
        }
        if (!MissionRules::StartDownload(m_mission))
        {
            return false;
        }
        PlayNamed("World/terminal_beep", m_missionPlan.terminal, 0.7f);
        MakeNoise(NoiseKind::Item, m_missionPlan.terminal, kHumReach, player);
        m_missionHumIn = kHumEvery;
        PRED_LOG_INFO(Gameplay, "Player {} started the download", player);
        break;

    case InteractionKind::Breaker:
    {
        if (index >= kSwitchPayload)
        {
            return RestorePower(index - kSwitchPayload, player);
        }
        // The board of the building whose power is out
        glm::vec3 panel;
        float yaw = 0.0f;
        if (!MissionBreakerAt(panel, yaw))
        {
            return false;
        }
        const MissionRules::Worked worked = MissionRules::WorkBoard(m_mission, m_missionPlan, index);
        if (!SoundWorked(worked, panel, player, "World/locker"))
        {
            return false;
        }
        PRED_LOG_INFO(Gameplay, "Player {} worked the breaker board ({}): {}{}", player, index, WorkedName(worked),
                      worked == MissionRules::Worked::Done ? ", the power is back" : "");
        break;
    }

    case InteractionKind::Deploy:
        (void)player;
        if (index >= kBriefingPartPayload)
        {
            if (m_order != OrderState::Briefing && m_order != OrderState::Ready)
            {
                return false;
            }
            StartBriefing(index - kBriefingPartPayload);
            SendShipState();
            return true;
        }
        if (index > 0)
        {
            if (m_order != OrderState::Incoming && m_order != OrderState::Ready)
            {
                return false;
            }
            StartBriefing();
            SendShipState();
            return true;
        }
        if (m_shipTravel > 0.0f || m_shipReady)
        {
            return false;
        }
        if (m_order == OrderState::Ready)
        {
            const uint16_t site = m_orderSite;
            ClearOrders();
            DeployTo(site);
            return true;
        }
        return false;

    case InteractionKind::Launch:
    {
        if (index != 0)
        {
            return PressShipLaunch(player);
        }
        const float countdown = MissionSpec::kLaunchSeconds - 10.0f * static_cast<float>(std::clamp(m_campaignOpen ? m_campaign.Upgrade("shuttle") : 0, 0, 2));
        // Not with the ramp down
        if (!m_mission.Launching() && !ShuttleShut(1))
        {
            // Refused with the console's dead buzz, nothing written
            if (const Transform* console = m_scene.GetTransform(m_facility.Shuttle().Part("console")); console != nullptr && player == LocalPlayerId())
            {
                PlayNamed("World/terminal_dead", console->position, 0.5f);
            }
            return false;
        }
        if (!MissionRules::ToggleLaunch(m_mission, countdown))
        {
            return false;
        }
        if (m_mission.Launching())
        {
            PlayNamed("World/shuttle_alarm", ConsoleOf(m_facility.Shuttle()), 0.25f); // A square wave
            // Its engines turning over
            const bool quiet = m_campaignOpen && m_campaign.Upgrade("shuttle") >= 2;
            MakeNoise(NoiseKind::Door, ConsoleOf(m_facility.Shuttle()),
                      MissionSpec::kLaunchReach * (quiet ? 0.5f : 1.0f) * (m_campaignOpen ? ShipMap::Kind().launchNoise : 1.0f), -1);
        }
        PRED_LOG_INFO(Gameplay, "Player {} {} the launch", player, m_mission.Launching() ? "started" : "held");
        break;
    }

    default:
        return false;
    }
    ShowMission();
    BroadcastMission();
    return true;
}

void PredationGame::UpdateMission(float dt)
{
    UpdateArrivalAndIntercom(dt);
    ShowMission();
    UpdatePower(dt);
    m_downFor += AtSite() && !m_cine.Active() ? dt : 0.0f;
    // A signal's transmitter, while it sends
    if (m_missionPlan.AtTransmitter() && m_mission.stage != Stage::Over && !m_missionPlan.markers.empty() && AtSite())
    {
        const bool sending = (m_mission.device & MissionState::kSenderOff) == 0;
        const bool failing = !sending && m_missionPlan.kind == MissionPlan::Kind::Revive;
        const double every = sending ? 1.6 : 4.8;
        if ((sending || failing) && std::fmod(m_lightClock, every) < static_cast<double>(dt))
        {
            const glm::vec3 at = m_missionPlan.markers.front() + glm::vec3(0.0f, 0.5f, 0.0f);
            PlayNamed("World/terminal_beep", at, sending ? 0.3f : 0.12f);
            if (IsAuthority())
            {
                MakeNoise(NoiseKind::Item, at, sending ? 20.0f : 9.0f, -1);
            }
        }
    }
    if (m_mission.stage == Stage::Over)
    {
        if (!m_missionDocked && m_map == MapChoice::Ship && !m_cine.Active())
        {
            m_missionDocked = true;
            // Patched up in the medical bay
            if (ShipLevel("medbay") > 0 && IsAuthority())
            {
                ApplyHeal(LocalPlayerId(), LocalPlayerId(), 1000.0f);
                if (m_sessionMode == SessionMode::Host)
                {
                    for (const RemotePlayerView& remote : RemotePlayers())
                    {
                        ApplyHeal(LocalPlayerId(), remote.id, 1000.0f);
                    }
                }
            }
            m_missionOverFor = 0.0f;
            m_shipReady = false;
        }
        const bool wasShowing = m_missionOverFor < MissionSpec::kResultSeconds;
        m_missionOverFor += dt;
        if (wasShowing && m_missionOverFor >= MissionSpec::kResultSeconds && IsAuthority() && m_screen == Screen::Playing &&
            m_map == MapChoice::Facility && !m_missionLeaving && !m_cine.Active())
        {
            GoToMap(MapChoice::Ship);
        }
        return;
    }
    if (!IsAuthority() || m_mission.stage == Stage::None)
    {
        return;
    }

    std::vector<std::pair<uint8_t, glm::vec3>> living;
    if (m_player.State().alive)
    {
        living.emplace_back(LocalPlayerId(), m_player.State().position);
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.alive)
        {
            living.emplace_back(remote.id, remote.position);
        }
    }

    // Once started, a download, a restart or a copy goes on by itself
    const bool attended = true;
    const glm::vec3 attendAt = m_missionPlan.terminal;
    UpdateSurvey(dt);
    const MissionState was = m_mission;
    const MissionRules::Ticked ticked = MissionRules::Tick(m_mission, m_missionPlan, dt, attended);
    bool changed = was.attended != m_mission.attended || was.stage != m_mission.stage;
    if (!m_mission.found && m_missionPlan.AtTransmitter() && !m_missionPlan.markers.empty())
    {
        for (const auto& [id, at] : living)
        {
            if (glm::distance(at, m_missionPlan.markers.front()) < 8.0f)
            {
                m_mission.found = true;
                changed = true;
                PRED_LOG_INFO(Gameplay, "The transmitter is found");
            }
        }
    }
    if (!m_mission.found && !m_missionPlan.AtMarkers() && m_missionPlan.building >= 0)
    {
        for (const auto& [id, at] : living)
        {
            const glm::vec2 apart{at.x - m_missionPlan.terminal.x, at.z - m_missionPlan.terminal.z};
            if (glm::length(apart) < 6.0f && std::abs(at.y - m_missionPlan.terminal.y) < 2.5f)
            {
                m_mission.found = true;
                changed = true;
            }
        }
    }

    if (m_mission.stage == Stage::Downloading && m_mission.attended)
    {
        m_missionHumIn -= dt;
        if (m_missionHumIn <= 0.0f)
        {
            m_missionHumIn = kHumEvery;
            ShareSound("World/terminal_working", attendAt, 0.6f);
            MakeNoise(NoiseKind::Item, attendAt, m_missionPlan.data == MissionPlan::Data::Archive ? kHumReach * 2.5f : kHumReach, -1);
        }
    }
    if (ticked.read)
    {
        // Where each was taken
        for (size_t m = 0; m < m_missionPlan.markers.size(); ++m)
        {
            if (((m_mission.readings & ~was.readings) >> m) & 1u)
            {
                ShareSound("World/terminal_done", m_missionPlan.markers[m] + glm::vec3(0.0f, 1.1f, 0.0f), 0.8f);
            }
        }
        PRED_LOG_INFO(Gameplay, "A reading is taken: {} of {}", std::popcount(static_cast<unsigned>(m_mission.readings)), m_missionPlan.markers.size());
        BroadcastSurvey(false, -1);
    }
    if (ticked.downloaded)
    {
        PlayNamed("World/terminal_done", m_missionPlan.terminal, 0.8f);
        if (m_missionPlan.AtConsole())
        {
            PRED_LOG_INFO(Gameplay, "{}", m_missionPlan.kind == MissionPlan::Kind::Restore ? "The station's life support is restarted" : "The facility's plant is running");
        }
        else if (m_missionPlan.AtRack())
        {
            // On the copy unit, still connected
            ShareSound("World/terminal_done", m_missionProps.UnitAt(), 0.8f);
            PRED_LOG_INFO(Gameplay, "The archive is copied onto the unit");
        }
        else
        {
            // Out of its slot, for whoever is to carry it
            const glm::vec3 out = m_missionPlan.lean * glm::vec3(-std::sin(m_missionPlan.terminalYaw), 0.0f, -std::cos(m_missionPlan.terminalYaw));
            const glm::vec3 inside = m_missionPlan.driveAt + out * (MissionSpec::kDriveIn - MissionSpec::kDriveOut);
            SettleDrive(DropIntoWorld(m_driveItem, 1, -1, -1, inside, glm::vec3(0.0f)), inside);
            ShareSound("World/crate_open", m_missionPlan.driveAt, 0.4f);
            PRED_LOG_INFO(Gameplay, "The download is done: the drive is out of its slot");
        }
    }
    if (ticked.launched)
    {
        uint8_t aboard = 0;
        for (const auto& [id, at] : living)
        {
            if (m_facility.Shuttle().Aboard(at))
            {
                aboard = static_cast<uint8_t>(aboard | (1u << id));
            }
        }
        bool drive = AboardShuttle(m_driveItem, aboard);
        const bool records = m_missionPlan.HasExtra() && AboardShuttle(m_recordsItem, aboard);
        // Nothing to carry but a drive
        if (!m_missionPlan.HasDrive())
        {
            drive = m_mission.stage == Stage::Carry && aboard != 0;
        }
        // Everybody aboard into a seat for the flight up
        SeatAboard(aboard);
        MissionRules::Finish(m_mission, drive, aboard, records);
        changed = true;
        OnMissionOver();
    }

    m_missionSendIn -= dt;
    UpdateSamples(dt);
    const bool counting = m_mission.stage == Stage::Downloading || m_mission.Launching() ||
                          (m_missionPlan.kind == MissionPlan::Kind::Survey && m_mission.attended);
    if (changed || (counting && m_missionSendIn <= 0.0f))
    {
        BroadcastMission();
        m_missionSendIn = 0.5f;
    }
}

void PredationGame::DeployTo(uint16_t site)
{
    if (m_shipTravel > 0.0f)
    {
        return;
    }
    if (site != m_facility.Seed() || m_mission.stage == MissionState::Stage::Over)
    {
        ChangeFacility(site);
    }
    // Aboard, the ship burns for it
    if (m_map == MapChoice::Ship)
    {
        BeginTransit();
    }
    else
    {
        GoToMap(MapChoice::Facility);
    }
}

void PredationGame::DrawMissionHud()
{
    if (m_screen != Screen::Playing || m_mission.stage == Stage::None)
    {
        return;
    }
    const bool over = m_mission.stage == Stage::Over;
    // Over, the result stays up until a little after everybody is back aboard
    if ((!over && !AtSite()) || (over && (!m_missionDocked || m_missionOverFor > MissionSpec::kReportSeconds)))
    {
        return;
    }
    constexpr ImGuiWindowFlags kHud = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoBackground;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec4 warning{0.92f, 0.52f, 0.36f, 1.0f};

    if (over)
    {
        DrawReport();
        return;
    }
    Objectives::Update(m_objectives, m_mission, m_missionFoundNoPower);

    // Up close to a device
    m_deviceNoteFor = std::max(m_deviceNoteFor - ImGui::GetIO().DeltaTime, 0.0f);
    if (DeviceOpen() && !m_testerReading.empty())
    {
        // The circuit tester's own little screen
        ImDrawList* draw = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        const float s = std::clamp(viewport->Size.y / 900.0f, 0.85f, 2.2f);
        const float size = 26.0f * s;
        const ImVec2 room = font->CalcTextSizeA(size, FLT_MAX, 0.0f, m_testerReading.c_str());
        const float wide = std::max(room.x + 48.0f * s, 240.0f * s);
        const ImVec2 min{viewport->Pos.x + (viewport->Size.x - wide) * 0.5f, viewport->Pos.y + viewport->Size.y * 0.78f};
        const ImVec2 max{min.x + wide, min.y + 78.0f * s};
        draw->AddRectFilled({min.x - 10.0f * s, min.y - 10.0f * s}, {max.x + 10.0f * s, max.y + 10.0f * s}, IM_COL32(206, 166, 34, 255), 8.0f * s);
        draw->AddRectFilled({min.x - 4.0f * s, min.y - 4.0f * s}, {max.x + 4.0f * s, max.y + 4.0f * s}, IM_COL32(22, 23, 24, 255), 4.0f * s);
        draw->AddRectFilled(min, max, IM_COL32(3, 12, 7, 255), 2.0f * s);
        draw->AddText(font, 13.0f * s, {min.x + 12.0f * s, min.y + 9.0f * s}, IM_COL32(42, 104, 64, 255), "CIRCUIT TESTER");
        draw->AddLine({min.x + 12.0f * s, min.y + 28.0f * s}, {max.x - 12.0f * s, min.y + 28.0f * s}, IM_COL32(24, 62, 38, 255), 1.0f);
        draw->AddText(font, size, {min.x + (wide - room.x) * 0.5f, min.y + 37.0f * s}, IM_COL32(112, 238, 152, 255), m_testerReading.c_str());
    }
    if (m_deviceNoteFor > 0.0f)
    {
        ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.8f}, ImGuiCond_Always, {0.5f, 0.5f});
        if (ImGui::Begin("##DeviceReading", nullptr, kHud & ~ImGuiWindowFlags_NoBackground))
        {
            ImGui::TextColored(warning, "%s", m_deviceNote.c_str());
        }
        ImGui::End();
    }
}

bool PredationGame::MissionNotesShown() const
{
    return m_mission.stage != Stage::None && m_mission.stage != Stage::Over && AtSite() && !ShuttleFlying();
}

void PredationGame::CoreNotes(std::vector<ObjectiveNote>& notes) const
{
    // What to do next with the core drill
    using Look = ObjectiveNote::Look;
    const int cored = std::popcount(static_cast<unsigned>(m_mission.cored));
    const int cased = std::popcount(static_cast<unsigned>(m_mission.cased));
    const int carried = m_coreItem != kInvalidItem ? m_inventory.CountOf(m_coreItem) : 0;
    const bool more = cored < MissionSpec::kSampleSites;
    std::string now;
    if (MissionRules::CoreUp(m_mission))
    {
        now = "Take the core out of the drill.";
    }
    else if (m_mission.drillAt != 0 && ((m_mission.cored >> (m_mission.drillAt - 1)) & 1u) != 0u)
    {
        now = "Pack up the drill.";
    }
    else if (m_mission.drillAt != 0)
    {
        now = m_mission.bound                                 ? "The drill has jammed. Wait for it to cool."
              : !m_mission.motor                              ? "Switch the drill on."
              : m_mission.depth >= MissionSpec::kCoreDepth    ? "Switch the drill off."
                                                              : "Pull the lever to drill down.";
    }
    else if (more && !CrewCarries(m_drillItem))
    {
        now = cored == 0 ? "Get the core drill from the crate in the shuttle." : "Pick the core drill back up.";
    }
    else if (more)
    {
        now = "Set the drill up on the rock at a blue flag.";
    }
    else
    {
        now = carried > 0 ? "Put the cores in the cold case in the shuttle." : "Get all the cores into the cold case in the shuttle.";
    }
    notes.push_back({Look::Now, now});
    notes.push_back({Look::Small, std::to_string(cored) + " of " + std::to_string(MissionSpec::kSampleSites) + " cores drilled, " + std::to_string(cased) + " in the cold case."});
}

void PredationGame::MissionNotes(std::vector<ObjectiveNote>& notes, bool all) const
{
    using Look = ObjectiveNote::Look;
    const auto add = [&notes](Look look, std::string text) { notes.push_back({look, std::move(text)}); };
    const std::vector<int> open = m_objectives.Open();
    const auto inHand = [&](const Objectives::Step& step)
    {
        // One worked at something while somebody stays there
        const bool readings = step.def->kind == Objectives::Kind::Readings;
        const bool worked = readings || step.def->kind == Objectives::Kind::Download;
        const int markers = static_cast<int>(m_missionPlan.markers.size());
        const std::string count = readings && markers > 1 ? "  (" + std::to_string(std::popcount(static_cast<unsigned>(m_mission.readings))) + " of " +
                                                                std::to_string(markers) + " taken)"
                                                          : std::string();
        const std::string percent = ": " + std::to_string(static_cast<int>(m_mission.progress * 100.0f)) + "%";
        // A survey's points, those with a marker counted
        if (step.def->kind == Objectives::Kind::Setup && markers > 0)
        {
            int up = 0;
            for (int m = 0; m < std::min<int>(markers, m_mission.markers); ++m)
            {
                up += (m_mission.survey[static_cast<size_t>(m)].setup & (MissionState::kPlanted | MissionState::kPacked)) != 0u ? 1 : 0;
            }
            add(Look::Now, Objectives::TextOf(step) + "  (" + std::to_string(up) + " of " + std::to_string(markers) + ")");
            return;
        }
        // A survey's readings
        if (readings && m_missionPlan.kind == MissionPlan::Kind::Survey && m_mission.stage == Stage::Find)
        {
            const bool begun = m_mission.progress > 0.0f;
            std::string label = m_mission.attended ? step.def->working : Objectives::TextOf(step);
            if (begun && !label.empty() && label.back() == '.')
            {
                label.pop_back();
            }
            add(Look::Now, begun ? label + percent + count : label);
            if (const int working = MissionRules::MarkersWorking(m_mission); working > 0 || begun)
            {
                add(Look::Small, std::to_string(working) + " of " + std::to_string(markers) + " markers working.");
            }
            if (begun && !m_mission.attended && !step.def->paused.empty())
            {
                add(Look::Warning, step.def->paused);
            }
            return;
        }
        if (worked && m_mission.stage == Stage::Downloading)
        {
            add(Look::Now, (step.def->working.empty() ? step.def->text : step.def->working) + percent + count);
            // Going on by itself
            if (!(m_mission.powered && m_mission.supplied && m_mission.fed) && !step.def->paused.empty())
            {
                add(Look::Warning, step.def->paused);
            }
            return;
        }
        if (step.def->kind == Objectives::Kind::Cores)
        {
            CoreNotes(notes);
            return;
        }
        add(Look::Now, Objectives::TextOf(step) + count);
        // A secured terminal's code
        if (step.def->kind == Objectives::Kind::Code && m_mission.found)
        {
            add(Look::Small, m_hintRead && !m_missionProps.HintText().empty()
                                 ? "The note says: \"" + m_missionProps.HintText() + "\""
                                 : std::string("There is a note about the code by the terminal."));
        }
        if (step.def->kind == Objectives::Kind::Carry && m_driveItem != kInvalidItem && m_inventory.CountOf(m_driveItem) > 0)
        {
            add(Look::Small, "You have the drive.");
        }
    };
    if (all)
    {
        for (size_t i = 0; i < m_objectives.steps.size(); ++i)
        {
            const Objectives::Step& step = m_objectives.steps[i];
            if (!step.known || step.def == nullptr)
            {
                continue;
            }
            if (step.done)
            {
                add(Look::Done, Objectives::TextOf(step));
            }
            else if (std::find(open.begin(), open.end(), static_cast<int>(i)) != open.end())
            {
                inHand(step);
                if (const std::string hint = Objectives::HintOf(step, m_missionPlan); !hint.empty())
                {
                    add(Look::Small, hint);
                }
            }
            else
            {
                add(Look::Later, Objectives::TextOf(step));
            }
        }
    }
    else if (!open.empty())
    {
        inHand(m_objectives.steps[static_cast<size_t>(open.front())]);
        if (open.size() > 1)
        {
            add(Look::Small, "+ " + std::to_string(open.size() - 1) + " more (" + KeyFor(m_app->GetInput(), "inventory") + ")");
        }
    }
    // The optional goal (MissionPlan::extra)
    const bool mine = m_recordsItem != kInvalidItem && m_inventory.CountOf(m_recordsItem) > 0;
    if (m_missionPlan.HasExtra() && ((m_mission.seen & MissionState::kSeenExtra) != 0u || mine))
    {
        const bool lying = RecordsLying();
        const ItemDefinition* found = m_items.Get(m_recordsItem);
        const std::string what = found != nullptr ? found->name : std::string("Records Drive");
        add(Look::Heading, "OPTIONAL");
        const bool stowed = lying && AboardShuttle(m_recordsItem, 0);
        add(stowed ? Look::Done : Look::Now, stowed ? "The " + what + " is in the shuttle" : lying || mine ? "Bring the " + what + " aboard the shuttle" : "Somebody has the " + what);
        // "Another" building where the mission is in one of them
        const std::string where = m_missionPlan.building >= 0 && !m_missionPlan.AtMarkers() ? "On a bench in another building. " : "On a bench in one of the buildings. ";
        add(Look::Small, (mine ? "You have it. " : lying && !stowed ? where : std::string()) + "Pays " + std::to_string(m_contractRules.extraReward) + " credits.");
    }
    // A survey's markers
    if (m_missionPlan.kind == MissionPlan::Kind::Survey && m_markerItem != kInvalidItem && m_mission.stage != Stage::Find)
    {
        int out = 0;
        for (size_t m = 0; m < m_mission.markers; ++m)
        {
            out += (m_mission.survey[m].setup & MissionState::kPlanted) != 0u ? 1 : 0;
        }
        for (const WorldObjects::Pickup& pickup : m_world.Pickups())
        {
            const Transform* at = pickup.alive && pickup.item == m_markerItem ? m_scene.GetTransform(pickup.entity) : nullptr;
            out += at != nullptr && !m_facility.Shuttle().Aboard(at->position) ? 1 : 0;
        }
        add(Look::Heading, "OPTIONAL");
        add(out > 0 ? Look::Now : Look::Done, "Bring the markers back aboard (" + std::to_string(m_contractRules.markerReward) + " credits each)");
        if (out > 0)
        {
            add(Look::Small, std::to_string(out) + " still out there.");
        }
    }
    if (m_mission.Launching())
    {
        add(Look::Warning, "The shuttle leaves in " + std::to_string(static_cast<int>(std::ceil(m_mission.launchIn))) + ". Anybody not aboard is left behind.");
    }
}

// Arriving, the intercom, and deploying

void PredationGame::LoadMissionData()
{
    std::string error;
    const std::filesystem::path sites = Paths::AssetsRoot() / "Data" / "sites.json";
    if (!m_siteNames.LoadFromFile(sites, &error))
    {
        PRED_LOG_WARN(Gameplay, "Site names: {} -- using the examples built in", error);
    }
    const std::filesystem::path intercom = Paths::AssetsRoot() / "Data" / "intercom.json";
    if (!m_intercom.LoadFromFile(intercom, &error))
    {
        PRED_LOG_WARN(Gameplay, "Intercom lines: {}", error);
    }
    PRED_LOG_INFO(Gameplay, "The intercom has {} line(s)", m_intercom.Count());
    // What missions are for, step by step
    const std::filesystem::path missions = Paths::AssetsRoot() / "Data" / "missions.json";
    if (!m_objectiveLibrary.LoadFromFile(missions, &error))
    {
        PRED_LOG_WARN(Gameplay, "Missions: {}", error);
    }
    m_app->GetFileWatcher().Watch(missions, [this](const std::filesystem::path& path)
                                  {
                                      std::string why;
                                      if (m_objectiveLibrary.LoadFromFile(path, &why))
                                      {
                                          LayObjectives();
                                      }
                                      else
                                      {
                                          PRED_LOG_WARN(Gameplay, "Missions: {}", why);
                                      }
                                  });
    // What contracts there are and pay (Assets/Data/contracts.json)
    LoadContractRules();
    LoadResourceRules();
    LoadArmouryRules();
    // All of them are written by hand while the game is running
    m_app->GetFileWatcher().Watch(sites, [this](const std::filesystem::path& path) { m_siteNames.LoadFromFile(path); });
    m_app->GetFileWatcher().Watch(intercom, [this](const std::filesystem::path& path)
                                  {
                                      m_intercom.LoadFromFile(path);
                                      PRED_LOG_INFO(Gameplay, "The intercom has {} line(s)", m_intercom.Count());
                                  });
}

void PredationGame::BuildDeployConsole()
{
    MeshLibrary& meshes = m_app->GetMeshes();
    // Behind the pilots' seats, its front towards the room
    const CinePose at = m_ship.BriefingConsole();
    Transform transform;
    transform.position = at.position + glm::vec3(0.0f, kDeployConsoleSize.y * 0.5f, 0.0f);
    transform.rotation = at.rotation;
    m_deployConsole = m_scene.CreateMeshEntity("deploy_console", transform, meshes.Upload(Primitives::Box(kDeployConsoleSize), "deploy_console"),
                                               Material::Metal({0.22f, 0.23f, 0.25f}, 0.5f));
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_deployConsole))
    {
        renderer->visible = false;
        renderer->castsShadow = false;
    }
    Interactable interactable;
    interactable.entity = m_deployConsole;
    interactable.kind = InteractionKind::Deploy;
    interactable.verb = "Use";
    interactable.name = "";
    interactable.focusOffset = glm::vec3(0.0f, kDeployConsoleSize.y * 0.5f, -0.1f);
    interactable.range = 2.2f;
    m_interactions.Register(interactable);
    for (int i = 0; i < 2; ++i)
    {
        float width = 0.0f;
        const CinePose screen = m_ship.BriefingScreen(i, width);
        m_briefingPlay[i] = m_scene.Create("briefing_play_" + std::to_string(i));
        if (Transform* place = m_scene.GetTransform(m_briefingPlay[i]))
        {
            place->position = screen.Apply({0.0f, 0.0f, 0.08f});
            place->rotation = screen.rotation;
        }
        Interactable play;
        play.entity = m_briefingPlay[i];
        play.kind = InteractionKind::Deploy;
        play.payload = 1 + i;
        play.verb = "Play briefing";
        play.range = 2.8f;
        play.enabled = false;
        m_interactions.Register(play);
    }
    for (int i = 0; i < kBriefingParts; ++i)
    {
        float width = 0.0f;
        const CinePose screen = m_ship.BriefingScreen(1, width);
        m_briefingParts[i] = m_scene.Create("briefing_part_" + std::to_string(i));
        if (Transform* place = m_scene.GetTransform(m_briefingParts[i]))
        {
            place->position = screen.Apply({0.0f, 0.0f, 0.05f});
            place->rotation = screen.rotation;
        }
        Interactable part;
        part.entity = m_briefingParts[i];
        part.kind = InteractionKind::Deploy;
        part.payload = kBriefingPartPayload + i;
        part.verb = "Play from";
        part.exact = true;
        part.range = 3.2f;
        part.enabled = false;
        m_interactions.Register(part);
    }
}

void PredationGame::BuildHatchControls()
{
    // Inside by her way in and outside by it
    for (int i = 0; i < ShipMap::kHatchControls; ++i)
    {
        const CinePose at = m_ship.HatchControl(i);
        m_hatchControls[i] = m_scene.Create(i == 0 ? "hatch_control_in" : "hatch_control_out");
        if (Transform* transform = m_scene.GetTransform(m_hatchControls[i]))
        {
            transform->position = at.Apply({0.0f, 0.0f, 0.05f});
            transform->rotation = at.rotation;
        }
        Interactable interactable;
        interactable.entity = m_hatchControls[i];
        interactable.kind = InteractionKind::Hatch;
        interactable.verb = "Open";
        interactable.name = "";
        interactable.range = 1.8f;
        interactable.enabled = false;
        m_interactions.Register(interactable);
    }
}

void PredationGame::BuildHelm()
{
    // A panel on the helm's top, between the two seats
    const CinePose at = m_ship.Helm();
    Transform transform;
    transform.position = at.position;
    transform.rotation = at.rotation;
    MeshLibrary& meshes = m_app->GetMeshes();
    m_helm = m_scene.CreateMeshEntity("helm_panel", transform, meshes.Upload(Primitives::Box({1.24f, 0.03f, 0.5f}), "helm_panel"),
                                      Material::Metal({0.1f, 0.1f, 0.11f}, 0.5f));
    m_helmTexture = m_app->GetTextures().CreateDynamic(512, 192, "helm_screen");
    {
        MeshData quad;
        const float w = 0.56f;
        const float h = 0.21f;
        const glm::vec3 normal{0.0f, 0.0f, 1.0f};
        quad.vertices.push_back(MeshVertex{{-w, h, 0.0f}, normal, {0.0f, 0.0f}});
        quad.vertices.push_back(MeshVertex{{w, h, 0.0f}, normal, {1.0f, 0.0f}});
        quad.vertices.push_back(MeshVertex{{w, -h, 0.0f}, normal, {1.0f, 1.0f}});
        quad.vertices.push_back(MeshVertex{{-w, -h, 0.0f}, normal, {0.0f, 1.0f}});
        quad.indices = {0, 3, 2, 0, 2, 1};
        Transform screen = transform;
        constexpr float kTilt = 25.0f;
        screen.position += glm::vec3(0.0f, 0.017f + h * std::sin(glm::radians(kTilt)), 0.0f);
        screen.rotation = transform.rotation * glm::angleAxis(glm::radians(kTilt - 90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        Material glass = Material::Diffuse(glm::vec3(1.0f), 0.3f);
        glass.baseColorTexture = m_helmTexture;
        glass.emissive = glm::vec3(1.2f);
        glass.emissiveTextured = true;
        MakeScreenGlass(glass, 0.6f); // Matt: it lies face up under the windscreen
        AddScreenHousing(m_scene, meshes, screen, {2.0f * w, 2.0f * h}, ScreenHousingStyle{0.035f, 0.05f, 0.03f + h * 0.84f, true});
        m_helmScreen = m_scene.CreateMeshEntity("helm_screen", screen, meshes.Upload(quad, "helm_screen"), glass);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_helmScreen))
        {
            renderer->castsShadow = false;
        }
    }
    Interactable interactable;
    interactable.entity = m_helm;
    interactable.kind = InteractionKind::Helm;
    interactable.verb = "Set out";
    interactable.name = "";
    interactable.range = 2.0f;
    interactable.enabled = false;
    m_interactions.Register(interactable);
}

void PredationGame::Say(const std::string& moment, float delay)
{
    m_intercomQueue.emplace_back(moment, delay);
}

void PredationGame::UpdateArrivalAndIntercom(float dt)
{
    // Arriving: the site the moment this player is on it
    const bool atSite = m_screen == Screen::Playing && m_mission.stage != Stage::None && m_mission.stage != Stage::Over && AtSite();
    // Arriving without a cinematic to show it
    if (atSite && !m_wasAtSite && !m_cine.Active())
    {
        Say(m_missionPlan.mapGiven ? "arrival" : "arrival_no_map", 2.0f);
    }
    m_wasAtSite = atSite;

    // What has just happened, which the intercom has something to say about
    const MissionState& now = m_mission;
    const MissionState& was = m_missionSeen;
    if (now.stage != was.stage || now.Launching() != was.Launching())
    {
        if (was.stage == Stage::Find && now.stage == Stage::Downloading)
        {
            Say("download_started");
        }
        if (was.stage == Stage::Downloading && now.stage == Stage::Carry)
        {
            Say("download_done", 1.0f);
        }
        if (!was.Launching() && now.Launching())
        {
            Say("launch", 0.5f);
        }
        if (was.stage != Stage::Over && now.stage == Stage::Over)
        {
            const bool mine = (now.aboard >> LocalPlayerId()) & 1u;
            Say(now.recovered ? "recovered" : "not_recovered", 1.5f);
            if (!mine)
            {
                Say("left_behind");
            }
        }
    }
    if (m_missionFoundNoPower && !m_foundNoPowerSeen)
    {
        Say("power_out", 0.5f);
    }
    m_foundNoPowerSeen = m_missionFoundNoPower;
    m_missionSeen = m_mission;

    // One line at a time
    m_subtitleLeft = std::max(m_subtitleLeft - dt, 0.0f);
    for (auto& [moment, delay] : m_intercomQueue)
    {
        delay -= dt;
    }
    const auto ships = [](const std::string& moment)
    {
        static const std::set<std::string> kShips{"transmission", "orders", "contract", "orbit", "course_set", "course_changed", "course_stopped"};
        return kShips.count(moment) != 0;
    };
    if (m_map != MapChoice::Ship)
    {
        std::erase_if(m_intercomQueue, [&](const auto& line) { return ships(line.first); });
    }
    const auto next = std::find_if(m_intercomQueue.begin(), m_intercomQueue.end(), [&](const auto& line) { return !m_cine.Active() || !ships(line.first); });
    if (m_subtitleLeft <= 0.0f && next != m_intercomQueue.end() && next->second <= 0.0f)
    {
        const std::string moment = next->first;
        m_intercomQueue.erase(next);
        if (moment == "transmission")
        {
            // The chime, and a moment before what it is about
            PlayNamed("World/transmission", m_renderEye, 0.8f, 1.0f, false);
            m_subtitle.clear();
            m_subtitleLeft = 1.4f;
            return;
        }
        const IntercomLine* line = m_intercom.Pick(moment, m_missionPlan.seed);
        if (line == nullptr && moment == "arrival_no_map")
        {
            line = m_intercom.Pick("arrival", m_missionPlan.seed);
        }
        if (line != nullptr)
        {
            if (!line->sound.empty())
            {
                PlayNamed(line->sound, m_renderEye, 1.0f, 1.0f, false);
            }
            m_subtitle = line->subtitle;
            m_subtitleLeft = IntercomLines::SecondsFor(*line);
        }
    }
    if (m_screen != Screen::Playing)
    {
        m_intercomQueue.clear();
        m_subtitleLeft = 0.0f;
    }
}

std::vector<std::string> PredationGame::LandingBrief() const
{
    std::vector<std::string> lines;
    const CampaignState::Contract* contract =
        m_campaignOpen && m_campaign.travel.region >= 0 ? ContractAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) : nullptr;
    if (contract != nullptr)
    {
        lines.push_back("CONTRACT: " + m_contractRules.Wanted(contract->kind) + " Pays " + PayText(*contract) + ".");
    }
    // How the work stands, as the objective list has it
    if (MissionNotesShown())
    {
        std::vector<ObjectiveNote> notes;
        MissionNotes(notes, false);
        for (const ObjectiveNote& note : notes)
        {
            if (note.look == ObjectiveNote::Look::Heading)
            {
                break;
            }
            if (!note.text.empty() && note.text.front() != '+')
            {
                lines.push_back(note.text);
            }
        }
    }
    else if (const std::vector<int> open = m_objectives.Open(); contract == nullptr && !open.empty())
    {
        lines.push_back(m_objectives.steps[static_cast<size_t>(open.front())].def->text);
    }
    if (!m_missionPlan.mapGiven)
    {
        lines.push_back(m_missionPlan.TrackerWorks() ? "Site network is down. No map of this site."
                                                     : "Site network is down. No map or tracker until its terminal is found.");
    }
    return lines;
}

void PredationGame::DrawSubtitle()
{
    if (m_subtitleLeft <= 0.0f || m_subtitle.empty() || m_screen != Screen::Playing || !cv_subtitles.Get())
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y - 150.0f}, ImGuiCond_Always, {0.5f, 1.0f});
    ImGui::SetNextWindowBgAlpha(0.45f);
    ImGui::SetNextWindowSizeConstraints({0.0f, 0.0f}, {viewport->Size.x * 0.6f, viewport->Size.y});
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::min(m_subtitleLeft * 2.0f, 1.0f));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##Subtitle", nullptr, kFlags))
    {
        ImGui::PushTextWrapPos(viewport->Size.x * 0.58f);
        constexpr float kSizes[] = {17.0f, 22.0f, 28.0f};
        ImGui::PushFont(Menu::Font(), kSizes[std::clamp(cv_subtitleSize.Get(), 0, 2)]);
        ImGui::TextColored({0.9f, 0.92f, 0.94f, 1.0f}, "%s", m_subtitle.c_str());
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace pred
