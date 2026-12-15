// The mission, as the game runs it: planned from the site whenever the site is built, run by the host -- the terminal,
// the breaker, the download, the drive, the launch -- and shown on every machine. The plan and the rules are in
// Game/Mission/Mission.h; the terminal, the panels and the console in the world are MissionProps.

#include "Game/World/ScreenHousing.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/TestMap.h"
#include "Game/World/Vehicles.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

namespace pred
{

namespace
{

using Stage = MissionState::Stage;

// The deployment console aboard, across, high and deep.
constexpr glm::vec3 kDeployConsoleSize{1.2f, 1.05f, 0.6f};

// Where the shuttle's console is, to hear its alarm from.
glm::vec3 ConsoleOf(const VehicleProp& shuttle)
{
    CinePose console;
    return shuttle.Socket("console", console) ? console.position + glm::vec3(0.0f, 0.9f, 0.0f) : shuttle.Home().position;
}

// While the download goes on, the terminal is heard working now and then: not loud, but a room with something in it
// hears it.
constexpr float kHumEvery = 7.0f;
constexpr float kHumReach = 12.0f;
// Power coming back to a building is heard well beyond it.
constexpr float kBreakerReach = 22.0f;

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
    event.reserve = state.found ? 1 : 0; // (and a cut feed's cabinet over it: below)
    // (A secured terminal's keypad: what is typed, how many figures, and whether it has let them in.)
    // (And with it, a faulted terminal's supply and its box, packed.)
    const unsigned box = (state.unlocked ? 1u : 0u) | (state.supplied ? 2u : 0u) | (state.boxIsolator ? 4u : 0u) | (state.boxSpared ? 8u : 0u) |
                         (static_cast<unsigned>(state.boxScrews & 0xFu) << 4) | (static_cast<unsigned>(state.boxFuses & MissionSpec::kFusesAll) << 8);
    event.position = glm::vec3(static_cast<float>(state.typed), static_cast<float>(state.typedCount), static_cast<float>(box));
    // (And a cut feed's cabinet, over the terminal found.)
    event.reserve |= static_cast<uint16_t>(((state.fed ? 1u : 0u) | (state.cabinetOpen ? 2u : 0u) | (state.feedMain ? 4u : 0u) | (state.feedStandby ? 8u : 0u) |
                                        (static_cast<unsigned>(std::min<uint8_t>(state.changeover, 2)) << 4) | (state.changeoverBack ? 64u : 0u)) << 1);
    // (And over that, whether the optional goal's records drive went with the shuttle.)
    event.reserve |= static_cast<uint16_t>(state.extra ? 1u << 8 : 0u);
    // (A plant's chain.)
    // (A beacon's and samples': its parts and switch, its aim; cores, and the cold left, in two seconds.)
    event.packed[1] = (state.beacon & 0xFu) | (static_cast<uint32_t>(state.bearing & 0x1Fu) << 4) | (static_cast<uint32_t>(state.tilt & 0x7u) << 9) |
                      (static_cast<uint32_t>(state.cored & 0x7u) << 12) | (static_cast<uint32_t>(state.cased & 0x7u) << 15) |
                      (static_cast<uint32_t>(std::clamp(state.cold * 0.5f, 0.0f, 255.0f)) << 21);
    event.packed[0] = (state.plant & 0xFu) | (static_cast<uint32_t>(std::min<uint8_t>(state.primed, 15)) << 4) | (static_cast<uint32_t>(state.valves & 0xFu) << 8);
    // (What the crew has seen: FIX 742. And the core drill: where it is set up, how deep and hot, its motor, its bit bound.)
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
    state.cold = static_cast<float>((event.packed[1] >> 21) & 0xFFu) * 2.0f;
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

// Which way, and how far, as a briefing would put it: "140 m north-east". North is -z.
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
    return up == 0 ? "on the ground floor" : up == 1 ? "one floor up" : up > 1 ? std::to_string(up) + " floors up" : up == -1 ? "in the basement" : std::to_string(-up) + " floors down";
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
                                float facing = 0.0f; // as a thing is turned: it faces (-sin, 0, -cos)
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
                                    // In the shuttle, facing its console, which faces down the cabin.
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
                                    // Over the crate the work was brought in, looking down into it.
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
                                // Looking back at it (the way (sin, -cos) is, for a look), from about eye height.
                                m_lookYaw = std::atan2(-out.x, out.z);
                                m_lookPitch = std::atan2(height - 1.6f, 1.1f);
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
                                // On the deck the console stands on.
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
                                // (The records drive with it if somebody aboard has it.)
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
    console.RegisterCommand("mission_closeup", "Bring the camera up to a mission device, as pressing it does: mission_closeup <board|console|transmitter|terminal|workshop|stores|shipyard|fabricator|laboratory|keypad|note|fusebox|cabinet>",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string which = args.size() >= 2 ? args[1] : "";
                                const MissionProps::Device device = which == "board"         ? MissionProps::Device::Board
                                                                    : which == "console"     ? MissionProps::Device::Console
                                                                    : which == "transmitter" ? MissionProps::Device::Transmitter
                                                                    : which == "terminal"    ? MissionProps::Device::ShipTerminal
                                                                    : which == "workshop"    ? MissionProps::Device::Workshop
                                                                    : which == "stores"      ? MissionProps::Device::Stores
                                                                    : which == "shipyard"    ? MissionProps::Device::Shipyard
                                                                    : which == "fabricator"  ? MissionProps::Device::Fabricator
                                                                    : which == "laboratory"  ? MissionProps::Device::Laboratory
                                                                    : which == "keypad"      ? MissionProps::Device::Keypad
                                                                    : which == "note"        ? MissionProps::Device::Note
                                                                    : which == "fusebox"     ? MissionProps::Device::FuseBox
                                                                    : which == "cabinet"     ? MissionProps::Device::Cabinet
                                                                    : which == "rack"        ? MissionProps::Device::Rack
                                                                    : which == "beacon"      ? MissionProps::Device::Beacon
                                                                    : which == "filler"      ? MissionProps::Device::Filler
                                                                    : which == "pump"        ? MissionProps::Device::Pump
                                                                    : which == "valves"      ? MissionProps::Device::Valves
                                                                    : which == "donor"       ? MissionProps::Device::Donor
                                                                    : which == "drill"       ? MissionProps::Device::Drill
                                                                                             : MissionProps::Device::None;
                                glm::vec3 eye;
                                glm::vec3 target;
                                if (device == MissionProps::Device::None || !DeviceView(device, eye, target))
                                {
                                    m_app->GetConsole().PrintError("usage: mission_closeup <board|console|transmitter|terminal|workshop|stores|shipyard|fabricator|laboratory|keypad|note|fusebox|cabinet> (one this site has)");
                                    return;
                                }
                                EnterDevice(device);
                            });
    console.RegisterCommand("give", "Put something in this player's own hands, by its key (solo or the host): give <item key> [count]",
                            [this](const std::vector<std::string>& args)
                            {
                                const ItemId item = args.size() >= 2 ? m_items.IdOf(args[1]) : kInvalidItem;
                                if (item == kInvalidItem || !IsAuthority())
                                {
                                    m_app->GetConsole().PrintError("usage: give <item key> [count] (solo or the host)");
                                    return;
                                }
                                const int count = args.size() >= 3 ? std::max(std::atoi(args[2].c_str()), 1) : 1;
                                m_app->GetConsole().Print("Given " + std::to_string(m_inventory.Add(m_items, item, count)) + " " + args[1]);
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
                                // (A client's press goes to the host, as a click there does: FIX 759, for testing it.)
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
                                    // (Which marker, then which of its controls: mission_work marker <n> <control 0-7>.)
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
    m_deviceHolder.fill(0);
    m_hintRead = false;
    // The last plan's building lit again first: a circuit left off stays off, whatever is built next.
    for (const int circuit : m_missionPlan.circuits)
    {
        m_levelLights.SetPowered(circuit, true);
    }
    m_missionPlan = m_facility.Built() ? MissionPlan::Generate(m_facility.Plan(), m_facility.Seed(), ComplicationBudget()) : MissionPlan{};
    if (m_facility.Built())
    {
        PRED_LOG_INFO(Gameplay, "Mission: complications {:.1f} of a budget {:.1f}", m_missionPlan.Complexity(), ComplicationBudget());
    }
    // Work only where there is a contract for it, or a finding that led here (you, 2026-11-13: missions only on contracts): anywhere
    // else in a campaign, the place is only looked round -- what it has gathered, and back to the shuttle whenever. (Only the
    // campaign's own landing place -- the site built is the one its region is: not test_site's or the facility command's, whose
    // scratch campaign is somewhere else entirely.)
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
    // A beacon's place: the highest ground on the site, from the land as it is made -- the same on every machine.
    if (m_missionPlan.kind == MissionPlan::Kind::Beacon && !m_missionPlan.markers.empty())
    {
        m_missionPlan.markers.front() = HighGround();
    }
    // (A survey's markers stood on the ground where they are: the same ground on every machine. Not one set up indoors: on its floor.)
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
    // Nobody is left up close to a device that is gone.
    if (DeviceOpen())
    {
        m_device = MissionProps::Device::None;
        m_deviceBlend = 0.0f;
        m_deviceLeaving = false;
        m_wantMouseCaptured = true;
        UpdateMouseCapture();
    }
    // (Sensors good enough draw every site's plan from orbit.)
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
    // And what can be taken out of the ground there (Resources).
    BuildDeposits();
    RegisterSeats(1);
    RegisterShuttleDoors(1);
    BuildLifts();
    m_driveItem = m_items.IdOf("data_drive");
    m_recordsItem = m_items.IdOf("records_drive");
    // (Now and then a part for the ship's upgrades instead: Phase 8.)
    if (m_missionPlan.extraPart >= 0 && m_missionPlan.extraPart < static_cast<int>(m_armouryRules.Parts().size()))
    {
        m_recordsItem = m_items.IdOf(m_armouryRules.Parts()[static_cast<size_t>(m_missionPlan.extraPart)].key);
    }
    // (An archive's "drive" is the copy unit it was copied onto.)
    if (m_missionPlan.data == MissionPlan::Data::Archive)
    {
        m_driveItem = m_items.IdOf("archive_unit");
    }
    m_boardItem = m_items.IdOf("controller_board");
    m_copyItem = m_items.IdOf("copy_unit");
    // (A station's chain: a fresh scrubber cartridge where a plant's has its fuel -- FIX 724.)
    m_fuelItem = m_items.IdOf(m_missionPlan.kind == MissionPlan::Kind::Restore ? "scrubber_cartridge" : "fuel_can");
    m_beaconItems = {m_items.IdOf("beacon_mast"), m_items.IdOf("beacon_dish"), m_items.IdOf("beacon_cell")};
    m_drillItem = m_items.IdOf("core_drill");
    m_drillCoolIn = MissionSpec::kDrillCoolSeconds;
    m_markerItem = m_items.IdOf("survey_marker");
    m_surveySent = m_mission;
    m_surveyPingIn = 0.0f;
    // The shuttle's tool case (Phase 5): a multitool and a circuit tester on its right-hand bench, for a crew that came without.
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
        // A signal still sending is tracked down with a direction finder: one in the shuttle's crate.
        if (m_missionPlan.kind == MissionPlan::Kind::Signal && m_items.IdOf("direction_finder") != kInvalidItem)
        {
            PutInCrate(m_items.IdOf("direction_finder"), 0);
        }
        if (m_missionPlan.chain && m_fuelItem != kInvalidItem)
        {
            // (Where it is kept: on a bench in a room of its own.)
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
                      m_missionPlan.kind == MissionPlan::Kind::Restore ? "the station is restarted at" : m_missionPlan.kind == MissionPlan::Kind::Activate ? "the plant is started at" : "the data is on",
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
    // Side by side across the cabin, so four people do not arrive inside one another: a body is 0.64 m across, and
    // four of them this far apart fit the cabin's 3.6 m.
    const glm::vec3 across = arrival.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
    return arrival.position + across * ((static_cast<float>(player) - 1.5f) * 0.7f) + glm::vec3(0.0f, 0.1f, 0.0f);
}

void PredationGame::ShowMission()
{
    m_missionProps.SetColourSafe(cv_colourSafe.Get());
    m_missionProps.Show(m_scene, m_interactions, &m_app->GetTextures(), m_mission, static_cast<float>(m_lightClock));
    // The building's lamps, each circuit through its breaker on the board: lit as each comes back on, all of them lit without a
    // mission.
    for (size_t c = 0; c < m_missionPlan.circuits.size(); ++c)
    {
        const bool powered = m_mission.stage == Stage::None || MissionRules::BreakerLive(m_mission, MissionRules::BreakerOf(m_missionPlan, c));
        const int circuit = m_missionPlan.circuits[c];
        if (m_levelLights.Powered(circuit) != powered)
        {
            m_levelLights.SetPowered(circuit, powered);
        }
    }
}

void PredationGame::PutToolsInShuttle()
{
    // On the tool shelf in its cabin, each on its painted place, a hair above it to settle there: one of each tool the work on a site
    // wants.
    const Entity shelf = m_facility.Shuttle().Part("tool_shelf");
    const Transform* at = shelf.IsValid() ? m_scene.GetTransform(shelf) : nullptr;
    if (at == nullptr)
    {
        return;
    }
    const glm::vec3 along = at->rotation * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 out = at->rotation * glm::vec3(0.01f, 0.0f, 0.0f);
    float offset = -0.18f;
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
        // (Lying along its place, as it was put there.)
        if (WorldObjects::Pickup* placed = index >= 0 ? m_world.GetPickup(index) : nullptr; placed != nullptr && placed->body.IsValid())
        {
            Transform lying;
            lying.position = where;
            lying.rotation = at->rotation;
            m_app->GetPhysics().SetTransform(placed->body, lying);
        }
        if (m_sessionMode == SessionMode::Host && index >= 0)
        {
            m_host.Broadcast(PickupSpawnedEvent(static_cast<uint8_t>(index), static_cast<uint16_t>(item), 1, LoadToWire(-1), LoadToWire(-1), where, glm::vec3(0.0f)));
        }
    }
    PRED_LOG_INFO(Gameplay, "The shuttle's tools: on its shelf at {:.1f} {:.1f} {:.1f}", at->position.x, at->position.y, at->position.z);
}

void PredationGame::PutRecordsOnSite()
{
    if (!m_missionPlan.HasExtra() || m_recordsItem == kInvalidItem)
    {
        return;
    }
    // Lying on its bench, a hair above it to settle there -- quietly: nothing hears it put down.
    const int index = m_world.SpawnPickup(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, m_recordsItem, 1, m_missionPlan.extra,
                                          glm::vec3(0.0f), -1, -1);
    if (m_sessionMode == SessionMode::Host && index >= 0)
    {
        m_host.Broadcast(PickupSpawnedEvent(static_cast<uint8_t>(index), static_cast<uint16_t>(m_recordsItem), 1, LoadToWire(-1), LoadToWire(-1),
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
    // What a circuit tester held to it reads (Phase 5, diagnosis): a breaker's circuit tested for a short to earth -- the faulted one
    // found before it is thrown, not by its bang -- and a supply box's fuses for continuity, its supply for voltage.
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

bool PredationGame::CarriesDrive(uint8_t player) const
{
    if (m_driveItem == kInvalidItem)
    {
        return false;
    }
    if (player == LocalPlayerId())
    {
        return m_inventory.CountOf(m_driveItem) > 0;
    }
    return m_sessionMode == SessionMode::Host && m_host.CarriedCount(player, static_cast<uint16_t>(m_driveItem)) > 0;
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
    if (!m_missionPlan.Valid())
    {
        return false;
    }
    return BreakerPanel(m_facility.Plan().buildings[static_cast<size_t>(m_missionPlan.building)], at, yaw);
}

void PredationGame::ApplyMissionEvent(const WorldEventMessage& event)
{
    const MissionState was = m_mission;
    m_mission = MissionFrom(event);
    // (A survey's markers come on their own: WorldEventKind::Survey.)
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
            PlayNamed("World/shuttle_alarm", ConsoleOf(m_facility.Shuttle()), 0.25f); // (a square wave: loud for its peak)
        }
    }
    if (was.stage != Stage::Over && m_mission.stage == Stage::Over)
    {
        OnMissionOver();
    }
    ShowMission();
}

void PredationGame::OnMissionOver()
{
    m_missionOverFor = 0.0f;
    m_missionDocked = false;
    // The host: what it came to, in the ship's log -- the debrief, the contract there paid, sometimes a lead.
    RecordExpedition();
    // What was taken out of the ground, carried aboard: into the hold (PredationGameResources.cpp).
    StowSamples(m_mission.aboard);
    // The drive (and the records drive) is the Company's now, or lost with the site: nobody still has it.
    for (const ItemId handedIn : {m_driveItem, m_recordsItem, m_markerItem, m_boardItem, m_copyItem, m_fuelItem, m_items.IdOf("direction_finder"), m_beaconItems[0],
                                  m_beaconItems[1], m_beaconItems[2], m_drillItem})
    {
        if (handedIn == kInvalidItem)
        {
            continue;
        }
        for (int slot = 0; slot < m_inventory.SlotCount(); ++slot)
        {
            if (m_inventory.At(slot).item == handedIn)
            {
                m_inventory.RemoveFromSlot(slot, m_inventory.At(slot).count);
            }
        }
        if (m_sessionMode == SessionMode::Host)
        {
            for (const RemotePlayerView& remote : RemotePlayers())
            {
                const int carried = m_host.CarriedCount(remote.id, static_cast<uint16_t>(handedIn));
                if (carried > 0)
                {
                    m_host.TakeCarried(remote.id, static_cast<uint16_t>(handedIn), carried);
                }
            }
        }
    }
    PRED_LOG_INFO(Gameplay, "The shuttle has gone{}, {} aboard", m_mission.recovered ? " with the data" : " without the data",
                  std::popcount(static_cast<unsigned>(m_mission.aboard)));
    // And it leaves: the ramp up and the shuttle off the pad. The host starts it, for
    // everybody; its last marker takes everybody back aboard the ship.
    if (IsAuthority() && m_map == MapChoice::Facility && HasCinematic("surface_extraction") && !m_missionLeaving)
    {
        m_missionLeaving = true;
        PlayCinematic("surface_extraction");
    }
}

bool PredationGame::SharedDevice(MissionProps::Device device)
{
    // (And any stand's or bench's: each player has their own view of one.)
    return device == MissionProps::Device::ShipTerminal || device == MissionProps::Device::Note || device == MissionProps::Device::Workshop || device >= MissionProps::Device::Stores;
}

void PredationGame::HoldDevice(int device, uint8_t player, bool hold)
{
    if (!IsAuthority() || device < 0 || device >= static_cast<int>(m_deviceHolder.size()))
    {
        return;
    }
    uint8_t& holder = m_deviceHolder[static_cast<size_t>(device)];
    const uint8_t mine = static_cast<uint8_t>(player + 1);
    if (hold ? (holder != 0 && holder != mine) : holder != mine)
    {
        SendDeviceHolder(device, -1); // (the answer all the same: whoever asked is told who has it)
        return;
    }
    holder = hold ? mine : 0;
    SendDeviceHolder(device, -1);
}

void PredationGame::SendDeviceHolder(int device, int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    const uint8_t holder = m_deviceHolder[static_cast<size_t>(device)];
    WorldEventMessage event;
    event.kind = WorldEventKind::DeviceHeld;
    event.index = static_cast<uint8_t>(device);
    event.player = holder == 0 ? 15 : static_cast<uint8_t>(holder - 1);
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

void PredationGame::ApplyDeviceHeld(int device, uint8_t player)
{
    if (device < 0 || device >= static_cast<int>(m_deviceHolder.size()))
    {
        return;
    }
    m_deviceHolder[static_cast<size_t>(device)] = player >= kMaxPlayers ? 0 : static_cast<uint8_t>(player + 1);
    // Somebody else got to it first: stepped back from it.
    if (DeviceOpen() && !m_deviceLeaving && static_cast<int>(m_device) == device && player < kMaxPlayers && player != LocalPlayerId())
    {
        LeaveDevice();
        PRED_LOG_INFO(Gameplay, "Device {}: {} is working it", device, NameOfPlayer(player));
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
    // One at a time (FIX 759): somebody else at it already, and it is theirs.
    const size_t which = static_cast<size_t>(device);
    if (!SharedDevice(device) && which < m_deviceHolder.size())
    {
        const uint8_t holder = m_deviceHolder[which];
        if (holder != 0 && holder != LocalPlayerId() + 1)
        {
            PRED_LOG_INFO(Gameplay, "Device {}: {} is working it", static_cast<int>(device), NameOfPlayer(static_cast<uint8_t>(holder - 1)));
            return;
        }
        if (IsAuthority())
        {
            HoldDevice(static_cast<int>(device), LocalPlayerId(), true);
        }
        else
        {
            m_client.SendInteract(static_cast<uint8_t>(InteractionKind::Device), static_cast<uint8_t>(device));
        }
    }
    // Hands free to work it: what was held put away, and back in hand on stepping away (FIX 759).
    if (m_deviceStowedSlot == Inventory::kNoSlot)
    {
        m_deviceStowedSlot = m_inventory.SelectedSlot();
        m_inventory.SelectSlot(Inventory::kNoSlot);
    }
    m_device = device;
    m_deviceOpenFor = 0.0f;
    m_deviceLeaving = false;
    m_deviceDoneFor = 0.0f;
    // The pointer, to work it with by hand.
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
}

void PredationGame::LeaveDevice()
{
    if (!DeviceOpen() || m_deviceLeaving)
    {
        return;
    }
    m_deviceLeaving = true;
    // Stepped away: free for somebody else.
    if (!SharedDevice(m_device))
    {
        if (IsAuthority())
        {
            HoldDevice(static_cast<int>(m_device), LocalPlayerId(), false);
        }
        else
        {
            m_client.SendInteract(static_cast<uint8_t>(InteractionKind::Device), static_cast<uint8_t>(static_cast<unsigned>(m_device) | 0x40u));
        }
    }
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
    // The host: a device left held by somebody gone or dead is free again.
    if (IsAuthority())
    {
        for (size_t device = 0; device < m_deviceHolder.size(); ++device)
        {
            const uint8_t holder = m_deviceHolder[device];
            if (holder == 0 || holder - 1 == LocalPlayerId())
            {
                continue;
            }
            const std::vector<RemotePlayerView>& remotes = RemotePlayers();
            // (Nor by somebody who has walked away from it: their letting go can reach here before their taking hold did, and it was
            // theirs for good -- you, 2026-11-30: left the code terminal and the others thought I was still at it; FIX 823.)
            glm::vec3 eye{0.0f};
            glm::vec3 target{0.0f};
            const bool placed = DeviceView(static_cast<MissionProps::Device>(device), eye, target);
            const bool there = std::any_of(remotes.begin(), remotes.end(), [&](const RemotePlayerView& remote)
                                           { return remote.id == holder - 1 && remote.alive && (!placed || glm::distance(remote.position, target) < 4.0f); });
            if (!there)
            {
                m_deviceHolder[device] = 0;
                SendDeviceHolder(static_cast<int>(device), -1);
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
    // Up to it in half a second, and back as easily.
    m_deviceBlend = m_deviceLeaving ? std::max(m_deviceBlend - dt / 0.5f, 0.0f) : std::min(m_deviceBlend + dt / 0.5f, 1.0f);
    // Once there, what there is to work at it shown: each of its controls glowing, pulsing twice or so and fading over a couple of
    // seconds (you, 2026-11-30: hard finding where to click; FIX 792).
    m_deviceOpenFor += dt;
    if (!m_deviceLeaving)
    {
        const float shown = m_deviceBlend >= 1.0f ? std::clamp(1.0f - (m_deviceOpenFor - 0.5f) / 2.5f, 0.0f, 1.0f) : 0.0f;
        m_missionProps.ShowControls(m_scene, m_device, shown * (0.55f + 0.45f * std::sin(m_deviceOpenFor * 6.0f)));
    }
    if (m_deviceLeaving)
    {
        if (m_deviceBlend <= 0.0f)
        {
            m_device = MissionProps::Device::None;
            m_deviceLeaving = false;
            // (What was in the hand, back in it -- if nothing else has been taken up meanwhile.)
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
    if (!DeviceView(m_device, eye, target) || !m_player.State().alive || HeldLocally() || m_hidingSpot >= 0 || m_screen != Screen::Playing)
    {
        LeaveDevice();
        return;
    }
    // Stepping away, or looking away (the sights' button), is leaving it.
    Input& input = m_app->GetInput();
    for (const char* action : {"move_forward", "move_back", "move_left", "move_right", "jump", "aim"})
    {
        if (input.WasActionPressed(action))
        {
            LeaveDevice();
            return;
        }
    }
    // Nothing left to do at it -- the power back, the transmitter down, the station running: a moment to see it, and back.
    const bool terminal = m_device == MissionProps::Device::ShipTerminal;
    const bool stand = StandOf(m_device) != nullptr;
    if (stand ? !StandUsable(m_device) : terminal ? !(m_campaignOpen && m_map == MapChoice::Ship) : !m_missionProps.Workable(m_device, m_mission))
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
    // From the eye through the pointer, in the lens the frame is drawn with: whatever of it is nearest that line is under the pointer.
    Renderer& renderer = m_app->GetRenderer();
    const float width = static_cast<float>(std::max<int>(renderer.Width(), 1));
    const float height = static_cast<float>(std::max<int>(renderer.Height(), 1));
    const glm::vec2 pointer = input.MousePosition();
    const float halfHorizontal = std::tan(glm::radians(cv_fov.Get()) * 0.5f);
    const float halfVertical = halfHorizontal / (width / height);
    const float x = (pointer.x / width) * 2.0f - 1.0f;
    const float y = 1.0f - (pointer.y / height) * 2.0f;
    const glm::quat turn = glm::quatLookAtRH(glm::normalize(target - eye), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 direction = glm::normalize(turn * glm::vec3(x * halfHorizontal, y * halfVertical, -1.0f));
    // The ship's terminal: a point on its screen, not a thing on it.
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
    // Nothing right under the pointer: the control nearest it on the screen, if it is near enough -- a few percent of the screen's
    // height -- so a switch or a lid is not to be hit to the pixel (you, 2026-11-30: very precise where I click; FIX 799).
    if (!on)
    {
        const glm::quat into = glm::inverse(turn);
        float best = 0.07f; // (of the screen's height, from the pointer)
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
    m_testerReading = on && Carries(LocalPlayerId(), m_items.IdOf("circuit_tester")) ? TesterReading(kind, payload) : std::string();
    if (on && input.WasActionPressed("fire"))
    {
        WorkControl(kind, payload);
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
    // Stood back far enough that every one of its controls is in the picture, well in from its edges, whatever the screen's shape
    // (you, 2026-11-30: sometimes stuff is off screen; FIX 792) -- never nearer than it was set.
    const std::vector<glm::vec3> points = m_missionProps.ControlPoints(device, m_scene, m_interactions);
    if (points.empty())
    {
        return true;
    }
    const Renderer& renderer = m_app->GetRenderer();
    const float aspect = static_cast<float>(std::max<int>(renderer.Width(), 1)) / static_cast<float>(std::max<int>(renderer.Height(), 1));
    constexpr float kKeepIn = 0.8f; // (of the way out to the edge)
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

void PredationGame::DeviceCamera(glm::mat4& view, glm::vec3& eye) const
{
    glm::vec3 to;
    glm::vec3 target;
    if (!DeviceOpen() || m_deviceBlend <= 0.0f || !DeviceView(m_device, to, target))
    {
        return;
    }
    // Eased from wherever the eye is to the device and back, turning as it goes.
    const float blend = m_deviceBlend * m_deviceBlend * (3.0f - 2.0f * m_deviceBlend);
    const glm::mat4 world = glm::inverse(view);
    const glm::quat from = glm::normalize(glm::quat_cast(glm::mat3(world)));
    const glm::quat toTurn = glm::quatLookAtRH(glm::normalize(target - to), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 at = glm::mix(glm::vec3(world[3]), to, blend);
    const glm::quat turn = glm::slerp(from, toTurn, blend);
    view = glm::inverse(glm::translate(glm::mat4(1.0f), at) * glm::mat4_cast(turn));
    eye = at;
}

void PredationGame::WorkControl(InteractionKind kind, int payload)
{
    // A plant's filler with no fuel carried, or its console before the chain is done: nothing to ask the host.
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
    // A rack's controls wanting something carried, without it: nothing to ask the host.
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
    // A supply box's screws, with no multitool to take them out with: nothing to ask the host.
    const int boxControl = payload - MissionRules::kBoxPayload;
    if (kind == InteractionKind::Terminal && boxControl >= MissionRules::kBoxScrew && boxControl < MissionRules::kBoxIsolator &&
        !Carries(LocalPlayerId(), m_items.IdOf("multitool")))
    {
        PlayNamed("World/door_locked", m_missionPlan.fuseBox, 0.5f);
        return;
    }
    // A station's console with no power: its switches only click, and the objective says what to do about it. (Not the supply
    // box's controls, or the keypad's: they are worked with the terminal dead.)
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
    // Heard by everybody near it (ShareSound), and by whatever listens: a switch is a click, a door or a lid a creak, and
    // something thrown wrongly a bang and a crack heard well beyond the room.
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
        // A survey's marker (Phase 6): planted at its point, or one of its controls worked.
        if (m_missionPlan.kind == MissionPlan::Kind::Survey)
        {
            return PerformSurveyInteraction(index, player);
        }
        if (m_missionPlan.AtTransmitter())
        {
            // A signal's transmitter (its one marker), worked by hand: its payload which of its controls.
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
        // A beacon put together and aimed; a core drilled (Phase 6).
        if (index >= MissionRules::kBeaconPayload && index < MissionRules::kBeaconPayload + MissionRules::kBeaconControls)
        {
            return PerformBeaconInteraction(index - MissionRules::kBeaconPayload, player);
        }
        if (index >= MissionRules::kSamplePayload && index < MissionRules::kSamplePayload + MissionRules::kSampleControls)
        {
            return PerformSampleInteraction(index - MissionRules::kSamplePayload, player);
        }
        // A plant's chain (Phase 6): its filler, its pump, its valves.
        if (index >= MissionRules::kPlantPayload && index < MissionRules::kPlantPayload + MissionRules::kPlantControls)
        {
            return PerformPlantInteraction(index - MissionRules::kPlantPayload, player);
        }
        // A server rack's drive bay (Phase 6): its cover, its drive, its port, the copy unit; and the other rack's hatch and board.
        if (index >= MissionRules::kRackPayload && index < MissionRules::kRackPayload + MissionRules::kRackControls)
        {
            return PerformRackInteraction(index - MissionRules::kRackPayload, player);
        }
        if (index >= MissionRules::kCabinetPayload)
        {
            // A cut feed's cabinet: its door, its two feeds' switches and its changeover.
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
            // A faulted terminal's supply box: its cover's screws (only with a multitool), its isolator, its fuse holders.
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
            // A secured terminal's keypad: a key's beep, a refusal's buzz, and the chime of being let in.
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
            // A station's console: one of its life-support switches (the payload, from 1).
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
        // The board of the building whose power is out: its door, its main switch, or one of its breakers (the payload).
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
        // Anybody: at either of the briefing room's screens (1 and 2) the orders in are played; at the console (0), once briefed, everybody
        // goes. Not while under way or over a site already.
        (void)player;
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
        // (The Shuttle upgrade's: 30 s as built, 20 and then 10 -- Phase 8.)
        const float countdown = MissionSpec::kLaunchSeconds - 10.0f * static_cast<float>(std::clamp(m_campaignOpen ? m_campaign.Upgrade("shuttle") : 0, 0, 2));
        // Not with the ramp down (holding a launch already counting is always allowed).
        if (!m_mission.Launching() && !ShuttleShut(1))
        {
            // (Refused with the console's dead buzz, nothing written.)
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
            PlayNamed("World/shuttle_alarm", ConsoleOf(m_facility.Shuttle()), 0.25f); // (a square wave: loud for its peak)
            // Its engines turning over: heard across the site by anything that listens (you, 2026-12-14) -- less far from a ship with
            // a quiet one, and with its last refit.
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
    m_downFor += AtSite() && !m_cine.Active() ? dt : 0.0f;
    // A signal's transmitter, while it sends: a beep with each flash of its lamp, to be heard from near it (on every machine, off the
    // same clock as the lamp) -- and by whatever lives there: a thing that beeps on and on draws them to it, and wakes them (you,
    // 2026-11-30; FIX 801). One failing (a signal to bring back) is never quite silent (you: the transmitter should never be silent): a
    // faint beep now and then, its carrier coming and going -- what the direction finder picks up, and something near may hear.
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
        // The result on screen for a while, and then everybody is back aboard the ship -- the testing area, until
        // there is a ship.
        // (Back aboard -- docked, or brought there with no shuttle to fly: the result is up from now.)
        if (!m_missionDocked && m_map == MapChoice::Ship && !m_cine.Active())
        {
            m_missionDocked = true;
            // Patched up in the medical bay (Phase 8's upgrade): everybody aboard back to full.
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
            // (That site is done with: the shuttle does not set out for it again because somebody is still sitting in it.)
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

    // Everybody who is up, and where.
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

    // Once started, a download, a restart or a copy goes on by itself (you, 2026-11-23: having to stand next to them made no sense) --
    // heard as it works, so whatever is about may come to see. (A survey's readings go on by themselves too, its markers working.)
    const bool attended = true;
    const glm::vec3 attendAt = m_missionPlan.terminal;
    UpdateSurvey(dt);
    const MissionState was = m_mission;
    const MissionRules::Ticked ticked = MissionRules::Tick(m_mission, m_missionPlan, dt, attended);
    bool changed = was.attended != m_mission.attended || was.stage != m_mission.stage;
    // Where there was no map, the terminal is found once somebody has been in the room with it: the tracker points at it after.
    // (And a signal still sending, once somebody has tracked it down to its transmitter: the tracker knows where it is after.)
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
        // (Where each was taken: the marker's lamp gone green -- ShowMission.)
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
            // (On the copy unit, still connected: disconnected, it is carried back.)
            ShareSound("World/terminal_done", m_missionProps.UnitAt(), 0.8f);
            PRED_LOG_INFO(Gameplay, "The archive is copied onto the unit");
        }
        else
        {
            // Out onto the bench in front of it, for whoever is to carry it.
            DropIntoWorld(m_driveItem, 1, -1, -1, m_missionPlan.driveAt, glm::vec3(0.0f));
            PRED_LOG_INFO(Gameplay, "The download is done: the drive is on the bench");
        }
    }
    if (ticked.launched)
    {
        // Who is aboard, and whether the drive is: carried by somebody aboard, or lying in the cabin. (And the records drive, likewise.)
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
        // (Nothing to carry but the download's drive: a survey's readings, a station restored or a signal shut down are done once
        // done, and go with whoever is aboard.)
        // (Samples likewise: the cores in the cold case, which is the shuttle's.)
        if (m_missionPlan.kind != MissionPlan::Kind::Download)
        {
            drive = m_mission.stage == Stage::Carry && aboard != 0;
        }
        // Everybody aboard into a seat for the flight up.
        SeatAboard(aboard);
        MissionRules::Finish(m_mission, drive, aboard, records);
        changed = true;
        OnMissionOver();
    }

    m_missionSendIn -= dt;
    UpdateSamples(dt);
    // (And a survey's readings coming in: its progress the objective shows -- left at 0% for everybody but the host: FIX 759.)
    const bool counting = m_mission.stage == Stage::Downloading || m_mission.Launching() || (m_missionPlan.kind == MissionPlan::Kind::Samples && MissionRules::LooseCores(m_mission) != 0u) ||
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
    // A site that has been done is gone back to as it was; another is planned.
    if (site != m_facility.Seed() || m_mission.stage == MissionState::Stage::Over)
    {
        ChangeFacility(site);
    }
    // Aboard, the ship burns for it; anywhere else (the testing area), straight there.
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
    // Over, the result stays up until a little after everybody is back aboard, and then it is gone.
    if ((!over && !AtSite()) || (over && (!m_missionDocked || m_missionOverFor > MissionSpec::kResultSeconds + 5.0f)))
    {
        return;
    }
    constexpr ImGuiWindowFlags kHud = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoBackground;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec4 heading{0.62f, 0.66f, 0.7f, 1.0f};
    const ImVec4 text{0.86f, 0.88f, 0.9f, 1.0f};
    const ImVec4 warning{0.92f, 0.52f, 0.36f, 1.0f};

    if (over)
    {
        const bool mine = (m_mission.aboard >> LocalPlayerId()) & 1u;
        const int everybody = 1 + static_cast<int>(RemotePlayers().size());
        ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.3f}, ImGuiCond_Always,
                                {0.5f, 0.5f});
        if (ImGui::Begin("##MissionOver", nullptr, kHud))
        {
            ImGui::SetWindowFontScale(1.6f);
            // (Headed as the mission kind's template has it: missions.json.)
            const Objectives::Template* kind = m_objectives.source;
            const std::string title = kind == nullptr ? std::string(m_mission.recovered ? "MISSION COMPLETE" : "MISSION FAILED") : m_mission.recovered ? kind->done : kind->failed;
            ImGui::TextColored(m_mission.recovered ? ImVec4{0.5f, 0.85f, 0.6f, 1.0f} : warning, "%s", title.c_str());
            ImGui::SetWindowFontScale(1.0f);
            ImGui::TextColored(text, "%s", mine ? "You made it out." : m_mission.aboard == 0 ? "Nobody made it out." : "You were left behind.");
            ImGui::TextDisabled("%d of %d aboard", std::popcount(static_cast<unsigned>(m_mission.aboard)), everybody);
            if (m_mission.extra)
            {
                const ItemDefinition* found = m_items.Get(m_recordsItem);
                ImGui::TextColored(text, "The %s came back too.", found != nullptr ? found->name.c_str() : "records drive");
            }
        }
        ImGui::End();
        return;
    }

    // Up close to a device: what a circuit tester reads off the part under the pointer, and anything wanted to work it.
    m_deviceNoteFor = std::max(m_deviceNoteFor - ImGui::GetIO().DeltaTime, 0.0f);
    if ((DeviceOpen() && !m_testerReading.empty()) || m_deviceNoteFor > 0.0f)
    {
        ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.8f}, ImGuiCond_Always, {0.5f, 0.5f});
        if (ImGui::Begin("##DeviceReading", nullptr, kHud & ~ImGuiWindowFlags_NoBackground))
        {
            if (!m_testerReading.empty())
            {
                ImGui::TextColored(heading, "CIRCUIT TESTER");
                ImGui::SetWindowFontScale(1.4f);
                ImGui::TextColored({1.0f, 0.78f, 0.3f, 1.0f}, "%s", m_testerReading.c_str());
                ImGui::SetWindowFontScale(1.0f);
            }
            if (m_deviceNoteFor > 0.0f)
            {
                ImGui::TextColored(warning, "%s", m_deviceNote.c_str());
            }
        }
        ImGui::End();
    }

    // The objective, top left, under the microphone meter when there is one -- not while the shuttle flies (coming down, going
    // back up): the flight is to be watched.
    if (ShuttleFlying())
    {
        Objectives::Update(m_objectives, m_mission, m_missionFoundNoPower);
        return;
    }
    ImGui::SetNextWindowPos({viewport->Pos.x + 16.0f, viewport->Pos.y + 44.0f}, ImGuiCond_Always);
    if (ImGui::Begin("##Mission", nullptr, kHud))
    {
        ImGui::TextColored(heading, "OBJECTIVE");
        // What there is to do now, as the mission's steps have it (Objectives): those open, each with the line under it -- and
        // how a step under way is going (a download's progress, whether anybody is at it; whether this player has the drive).
        // Not where: finding it is the searching, the map and the tracker's.
        Objectives::Update(m_objectives, m_mission, m_missionFoundNoPower);
        // (Small: the one thing in hand now, without its notes -- you, 2026-11-24: not the big list. The whole of it, every step known,
        // is in the Tab screen beside the belt: DrawMissionNotes. FIX 744.)
        const std::vector<int> open = m_objectives.Open();
        bool first = true;
        for (const int index : open)
        {
            if (!first)
            {
                ImGui::TextDisabled("+ %d more (Tab)", static_cast<int>(open.size()) - 1);
                break;
            }
            first = false;
            const Objectives::Step& step = m_objectives.steps[static_cast<size_t>(index)];
            // One worked at something while somebody stays there: a download or a restart at the terminal, a reading at a marker,
            // a transmitter shut down. (Counted where there is more than one of them: a survey's markers.)
            const bool readings = step.def->kind == Objectives::Kind::Readings;
            const bool worked = readings || step.def->kind == Objectives::Kind::Download;
            const int all = static_cast<int>(m_missionPlan.markers.size());
            const std::string count =
                readings && all > 1 ? "  (" + std::to_string(std::popcount(static_cast<unsigned>(m_mission.readings))) + " of " + std::to_string(all) + " taken)"
                                    : std::string();
            // A survey's readings: how many markers are working, and how far the readings have got.
            if (readings && m_missionPlan.kind == MissionPlan::Kind::Survey && m_mission.stage == Stage::Find)
            {
                const int working = MissionRules::MarkersWorking(m_mission);
                std::string label = m_mission.attended ? step.def->working : Objectives::TextOf(step);
                if (!label.empty() && label.back() == '.')
                {
                    label.pop_back();
                }
                ImGui::TextColored(text, "%s: %d%%%s", label.c_str(), static_cast<int>(m_mission.progress * 100.0f), count.c_str());
                ImGui::TextDisabled("%d of %d markers working.", working, all);
                if (!m_mission.attended && !step.def->paused.empty())
                {
                    ImGui::TextColored(warning, "%s", step.def->paused.c_str());
                }
                continue;
            }
            if (worked && m_mission.stage == Stage::Downloading)
            {
                const std::string& working = step.def->working.empty() ? step.def->text : step.def->working;
                ImGui::TextColored(text, "%s: %d%%%s", working.c_str(), static_cast<int>(m_mission.progress * 100.0f), count.c_str());
                // (Going on by itself: held only while it has no power.)
                if (!(m_mission.powered && m_mission.supplied && m_mission.fed) && !step.def->paused.empty())
                {
                    ImGui::TextColored(warning, "%s", step.def->paused.c_str());
                }
                continue;
            }
            ImGui::TextColored(text, "%s%s", Objectives::TextOf(step).c_str(), count.c_str());
            // A secured terminal's code: not where it is (you, 2026-11-30: it told you just where; FIX 797) -- whoever worked here left
            // word of it by the terminal, on a note (FIX 824).
            // Once read, what it says, beside the objective (you, 2026-12-06: tell me there, "left the code in this building, on this floor").
            if (step.def->kind == Objectives::Kind::Code && m_mission.found)
            {
                if (m_hintRead && !m_missionProps.HintText().empty())
                {
                    ImGui::TextDisabled("The note by the terminal: \"%s\"", m_missionProps.HintText().c_str());
                }
                else
                {
                    ImGui::TextDisabled("There is a note stuck on the bench by the terminal: where they left the code.");
                }
            }
            if (step.def->kind == Objectives::Kind::Carry && m_driveItem != kInvalidItem && m_inventory.CountOf(m_driveItem) > 0)
            {
                ImGui::TextDisabled("You have the drive.");
            }
        }
        // The optional goal (MissionPlan::extra): never needed to finish, and said so -- once it has been come across (Section B of the
        // gameplay review: found, not handed out; FIX 744).
        if (m_missionPlan.HasExtra() && ((m_mission.seen & MissionState::kSeenExtra) != 0u || (m_recordsItem != kInvalidItem && m_inventory.CountOf(m_recordsItem) > 0)))
        {
            ImGui::Spacing();
            ImGui::TextColored(heading, "OPTIONAL");
            const bool mine = m_recordsItem != kInvalidItem && m_inventory.CountOf(m_recordsItem) > 0;
            const bool lying = RecordsLying();
            // (A records drive, or a part for the ship: Phase 8.)
            const ItemDefinition* found = m_items.Get(m_recordsItem);
            const std::string what = found != nullptr ? found->name : std::string("Records Drive");
            const bool part = m_missionPlan.extraPart >= 0;
            ImGui::TextColored(text, "%s", (lying || mine ? "Bring the " + what + " aboard the shuttle" : "The " + what + ": aboard the shuttle, or carried").c_str());
            // ("Another" building where the mission is in one of them; a survey's or a signal's is out on the ground.)
            const char* where = m_missionPlan.building >= 0 && !m_missionPlan.AtMarkers() ? "On a bench in another building." : "On a bench in one of the buildings.";
            if (part)
            {
                ImGui::TextDisabled("%s For the ship's upgrades.", mine ? "You have it." : lying ? where : "");
            }
            else
            {
                ImGui::TextDisabled("%s Pays %lld credits.", mine ? "You have it." : lying ? where : "",
                                    static_cast<long long>(m_contractRules.extraReward));
            }
        }
        // Samples: the cores in the cold case, and those in the drill's rack and how long they keep cold yet.
        if (m_missionPlan.kind == MissionPlan::Kind::Samples && m_mission.cored != 0 && m_mission.stage == Stage::Find)
        {
            const int loose = std::popcount(static_cast<unsigned>(MissionRules::LooseCores(m_mission)));
            ImGui::TextColored(text, "Cold case: %d of %d cores", std::popcount(static_cast<unsigned>(m_mission.cased)), MissionSpec::kSampleSites);
            if (loose > 0)
            {
                const int left = static_cast<int>(std::ceil(m_mission.cold));
                ImGui::TextColored(left < 60 ? warning : text, "In the drill's rack: %d, cold for %d:%02d more", loose, left / 60, left % 60);
            }
        }
        // A survey's markers: left where they stand, or packed up and brought back aboard -- each one back pays. (Once the readings are
        // in: until then the markers are the work.)
        if (m_missionPlan.kind == MissionPlan::Kind::Survey && m_markerItem != kInvalidItem && m_mission.stage != Stage::Find)
        {
            ImGui::Spacing();
            ImGui::TextColored(heading, "OPTIONAL");
            ImGui::TextColored(text, "Bring the markers back aboard (%lld credits each)", static_cast<long long>(m_contractRules.markerReward));
        }
        if (m_mission.Launching())
        {
            ImGui::TextColored(warning, "The shuttle leaves in %d. Anybody not aboard is left behind.",
                               static_cast<int>(std::ceil(m_mission.launchIn)));
        }
    }
    ImGui::End();
}


// --- Arriving, the intercom, and deploying -------------------------------------------------------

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
    // What missions are for, step by step: laid over the mission there is again whenever it is read (its steps point into it).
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
    // What contracts there are and pay (Assets/Data/contracts.json).
    LoadContractRules();
    LoadResourceRules();
    LoadArmouryRules();
    // All of them are written by hand while the game is running, so all are read again when they change.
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
    // Behind the pilots' seats, its front towards the room: the navigation table is the ship's own fitting (its model, solid), so
    // this is only the console to look at and press (its picture: DrawChart).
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
    // And the briefing room's two screens, pressed to play the orders that are in.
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
}

void PredationGame::BuildHatchControls()
{
    // Inside by her way in and outside by it: the controls are the ship's own (ShipMap::BuildFittings), this is what is pressed.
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
    // A panel on the helm's top, between the two seats, where the course is set out on: its screen lying in it, the top of
    // its picture away from the seats (DrawHelmScreen).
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
        // Facing up, the picture's top towards the bow, and tipped up towards the seats as the screens either side of it are
        // (ShipMap::Panels): lying flat it showed the pilots the windscreen's daylight. Raised so its near edge sits on the panel.
        constexpr float kTilt = 25.0f;
        screen.position += glm::vec3(0.0f, 0.017f + h * std::sin(glm::radians(kTilt)), 0.0f);
        screen.rotation = transform.rotation * glm::angleAxis(glm::radians(kTilt - 90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        Material glass = Material::Diffuse(glm::vec3(1.0f), 0.3f);
        glass.baseColorTexture = m_helmTexture;
        glass.emissive = glm::vec3(1.2f);
        glass.emissiveTextured = true;
        MakeScreenGlass(glass, 0.3f); // (face up under the windscreen: see DrawShipPanels' console screens)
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
    // Arriving: the site the moment this player is on it, whoever brought them.
    const bool atSite = m_screen == Screen::Playing && m_mission.stage != Stage::None && m_mission.stage != Stage::Over && AtSite();
    // Arriving without a cinematic to show it (one says its own first line). (What the site is, is on the shuttle's screen.)
    if (atSite && !m_wasAtSite && !m_cine.Active())
    {
        Say(m_missionPlan.mapGiven ? "arrival" : "arrival_no_map", 2.0f);
    }
    m_wasAtSite = atSite;

    // What has just happened, which the intercom has something to say about. Every machine sees the same changes,
    // so every machine says the same things.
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

    // One line at a time: the next waits for the last to finish.
    m_subtitleLeft = std::max(m_subtitleLeft - dt, 0.0f);
    for (auto& [moment, delay] : m_intercomQueue)
    {
        delay -= dt;
    }
    // (The ship's own announcements wait for a cutscene to be over, and are not heard at all by somebody no longer aboard: you, 2026-12-14,
    // the briefing announced over the launch.)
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
            // (The chime, and a moment before what it is about.)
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
    else if (const std::vector<int> open = m_objectives.Open(); !open.empty())
    {
        lines.push_back(m_objectives.steps[static_cast<size_t>(open.front())].def->text);
    }
    if (!m_missionPlan.mapGiven)
    {
        lines.push_back("No map data for this site.");
    }
    return lines;
}


void PredationGame::DrawSubtitle()
{
    if (m_subtitleLeft <= 0.0f || m_subtitle.empty() || m_screen != Screen::Playing)
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y - 150.0f}, ImGuiCond_Always, {0.5f, 1.0f});
    ImGui::SetNextWindowBgAlpha(0.45f);
    ImGui::SetNextWindowSizeConstraints({0.0f, 0.0f}, {viewport->Size.x * 0.6f, viewport->Size.y});
    // (The box fades out with its words, not left behind empty -- FIX 755.)
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::min(m_subtitleLeft * 2.0f, 1.0f));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##Subtitle", nullptr, kFlags))
    {
        ImGui::PushTextWrapPos(viewport->Size.x * 0.58f);
        ImGui::TextColored({0.88f, 0.9f, 0.92f, 1.0f}, "%s", m_subtitle.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace pred
