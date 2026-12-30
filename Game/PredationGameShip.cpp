// The ship as the game plays it

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Game/World/KestrelStation.h"

#include <imgui.h>

#include <glm/gtc/constants.hpp>

#include <cmath>
#include <string>

namespace pred
{
// How long the burn to a site takes, walking about the ship, between the ship leaving and it arriving
CVar<float> cv_shipTravelSeconds{"game.ship_travel_seconds", 90.0f, "Seconds the ship takes to reach a site once it has left, aboard"};
// How fast the dust goes past the windows, under way
constexpr float kDustSpeed = 140.0f;

void PredationGame::RegisterShipCommands()
{
#if PRED_DEV_TOOLS
    // Somewhere aboard at once, for trying things
    m_app->GetConsole().RegisterCommand(
        "ship_goto", "Go straight to somewhere aboard: ship_goto <shuttle|hangar|briefing|gear|loadout|cockpit|way|stairs [n]|room name>",
        [this](const std::vector<std::string>& args)
        {
            const std::string where = args.size() >= 2 ? args[1] : "briefing";
            glm::vec3 at = m_ship.Spawn(LocalPlayerId());
            float yaw = 0.0f;
            if (where == "shuttle")
            {
                // In its cabin, at the front, facing the controls
                at = m_ship.Shuttle().Home().position + m_ship.Shuttle().Home().rotation * glm::vec3(0.0f, 0.8f, -3.6f);
            }
            else if (where == "hangar" || where == "bay")
            {
                at = ShipMap::ToWorld({-4.9f, 0.1f, 5.0f});
                yaw = glm::pi<float>();
            }
            else if (where == "gear")
            {
                at = ShipMap::ToWorld({2.0f, 0.1f, 1.0f});
            }
            else if (where == "loadout")
            {
                at = ShipMap::ToWorld({1.6f, 0.1f, -1.0f});
                yaw = glm::half_pi<float>();
            }
            else if (where == "cockpit")
            {
                at = ShipMap::ToWorld({0.0f, ShipSpec::kDeck + 0.1f, -13.8f});
            }
            else if (where == "engines")
            {
                at = ShipMap::ToWorld({0.0f, 0.1f, 20.4f});
                yaw = glm::pi<float>();
            }
            // A ship laid out by its model (ShipLayout)
            const ShipLayout* layout = ShipMap::Layout();
            if (layout != nullptr && where == "stairs")
            {
                const size_t n = args.size() >= 3 ? std::strtoul(args[2].c_str(), nullptr, 10) : 0;
                if (n >= layout->flights.size())
                {
                    m_app->GetConsole().PrintError("Not that many flights of stairs aboard.");
                    return;
                }
                // A step back from its foot, facing up it
                const ShipLayout::Flight& flight = layout->flights[n];
                const glm::vec3 up{std::sin(flight.yaw), 0.0f, std::cos(flight.yaw)};
                at = ShipMap::ToWorld(flight.foot - up * 1.2f + glm::vec3(0.0f, 0.1f, 0.0f));
                yaw = std::atan2(-up.x, -up.z) + glm::pi<float>();
                PRED_LOG_INFO(Gameplay, "ship_goto stairs {}: foot {:.2f} {:.2f} {:.2f}, yaw {:.0f}", n, flight.foot.x, flight.foot.y, flight.foot.z, glm::degrees(flight.yaw));
            }
            else if (layout != nullptr && where == "way" && !layout->ramps.empty())
            {
                // Inside, a step back from the top of its way in, facing out down it
                const ShipLayout::Ramp& ramp = layout->ramps.front();
                at = ShipMap::ToWorld(ramp.hinge - ramp.down * 1.0f + glm::vec3(0.0f, 0.1f, 0.0f));
                yaw = std::atan2(ramp.down.x, -ramp.down.z);
            }
            else if (layout != nullptr && where != "shuttle" && where != "hangar" && where != "bay")
            {
                const std::string room = where == "loadout" || where == "gear" ? "ready" : where;
                const auto found = std::find_if(layout->rooms.begin(), layout->rooms.end(), [&](const ShipLayout::Room& r)
                                                { return r.name == room || (room == "cockpit" && (r.name == "flight" || r.name == "bridge")); });
                if (found == layout->rooms.end())
                {
                    std::string names;
                    for (const ShipLayout::Room& r : layout->rooms)
                    {
                        names += " " + r.name;
                    }
                    m_app->GetConsole().PrintError("No room called that aboard; there are:" + names);
                    return;
                }
                at = ShipMap::ToWorld({(found->min.x + found->max.x) * 0.5f, found->min.y + 0.1f, (found->min.z + found->max.z) * 0.5f});
                yaw = 0.0f;
            }
            if (m_map != MapChoice::Ship)
            {
                m_app->GetConsole().PrintError("Only aboard: go aboard with ship first.");
                return;
            }
            // Out of any close-up first
            LeaveDevice();
            m_player.Teleport(at);
            m_lookYaw = yaw;
            m_lookPitch = 0.0f;
            m_player.State().yaw = yaw;
            // "all": the host takes everybody, side by side
            if (args.size() >= 3 && args[2] == "all" && m_sessionMode == SessionMode::Host)
            {
                float side = 0.0f;
                for (const RemotePlayerView& remote : m_host.Remotes())
                {
                    side += 0.8f;
                    const glm::vec3 place = at + glm::vec3(std::cos(yaw), 0.0f, std::sin(yaw)) * side;
                    m_host.RespawnPlayer(remote.id, place);
                    WorldEventMessage event;
                    event.kind = WorldEventKind::PlayerRespawned;
                    event.player = remote.id;
                    event.position = place;
                    m_host.Broadcast(event);
                }
            }
        });
    m_app->GetConsole().RegisterCommand("ship_kind", "As the host with a campaign open, make the crew's ship another kind: ship_kind <id>",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (args.size() < 2 || FindShipKind(args[1]) == nullptr || !m_campaignOpen || m_sessionMode == SessionMode::Client)
                                            {
                                                std::string ids;
                                                for (const ShipKind& kind : kShipKinds)
                                                {
                                                    ids += std::string(" ") + kind.id;
                                                }
                                                m_app->GetConsole().PrintError("Usage, on the host with a campaign open: ship_kind <id>, one of" + ids);
                                                return;
                                            }
                                            Armoury::TakeShip(m_campaign, args[1], FindShipKind(args[1])->slots);
                                            CampaignChanged();
                                            if (m_map == MapChoice::Ship && ShipLanded())
                                            {
                                                BringShip();
                                            }
                                        });
    m_app->GetConsole().SetCompleter("ship_kind",
                                     [](size_t argument)
                                     {
                                         std::vector<std::string> ids;
                                         for (const ShipKind& kind : kShipKinds)
                                         {
                                             if (argument == 1)
                                             {
                                                 ids.emplace_back(kind.id);
                                             }
                                         }
                                         return ids;
                                     });
    // A module put in a slot by hand, as a yard fits one
    m_app->GetConsole().RegisterCommand("ship_module", "As the host, fit a module in one of the ship's slots: ship_module <slot> <key|empty>",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            const int slots = ShipMap::Kind().slots;
                                            const int slot = args.size() >= 3 ? std::atoi(args[1].c_str()) : 0;
                                            const bool empty = args.size() >= 3 && args[2] == "empty";
                                            if (slot < 1 || slot > slots || (!empty && m_armouryRules.FindModule(args[2]) == nullptr) || !m_campaignOpen ||
                                                m_sessionMode == SessionMode::Client)
                                            {
                                                std::string keys;
                                                for (const ArmouryRules::Module& module : m_armouryRules.Modules())
                                                {
                                                    keys += " " + module.key;
                                                }
                                                m_app->GetConsole().PrintError("Usage, on the host with a campaign open: ship_module <1 to " +
                                                                               std::to_string(slots) + "> <empty or one of" + keys + ">");
                                                return;
                                            }
                                            if (empty)
                                            {
                                                Armoury::TakeOut(m_campaign, slot - 1);
                                            }
                                            else
                                            {
                                                int& owned = m_campaign.ownedModules[args[2]];
                                                owned = std::max(owned, m_campaign.Modules(args[2]) + 1);
                                                Armoury::PutIn(m_campaign, slots, slot - 1, args[2]);
                                            }
                                            CampaignChanged();
                                        });
    // The way in opened or shut, as its control does (on the ground only)
    m_app->GetConsole().RegisterCommand("ship_door", "Open (1) or shut (0) the ship's way in, as its control does, on the ground: ship_door <0|1>",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (args.size() < 2 || !m_campaignOpen)
                                            {
                                                m_app->GetConsole().PrintError("Usage, with a campaign open: ship_door <0|1>");
                                                return;
                                            }
                                            AskCampaign(CampaignAction::Door, args[1] == "0" ? 0 : 1);
                                        });
    m_app->GetConsole().RegisterCommand("ship_travel", "As the host, under way: this many seconds left of the journey: ship_travel <seconds>",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (IsAuthority() && m_shipTravel > 0.0f && args.size() >= 2)
                                            {
                                                m_shipTravel = std::max(static_cast<float>(std::atof(args[1].c_str())), 0.01f);
                                                m_shipStateSent = ~0ull;
                                            }
                                        });
    m_app->GetConsole().RegisterCommand("bay", "The shuttle bay, as the cinematics' markers work it: bay <seal | out <seconds> | in <seconds> | empty>",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            const std::string what = args.size() >= 2 ? args[1] : "";
                                            const float seconds = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 5.0f;
                                            if (what == "seal")
                                            {
                                                m_ship.SealBay();
                                            }
                                            else if (what == "out" || what == "in")
                                            {
                                                m_ship.PumpBay(what == "out", seconds);
                                            }
                                            else if (what == "empty")
                                            {
                                                m_ship.EmptyBay();
                                            }
                                            else
                                            {
                                                m_app->GetConsole().PrintError("Usage: bay <seal | out <seconds> | in <seconds> | empty>");
                                                return;
                                            }
                                            m_app->GetConsole().Print("bay " + what + ": " + std::to_string(static_cast<int>(m_ship.BayPressure() * 101.0f)) + " kPa");
                                        });
    m_app->GetConsole().RegisterCommand("seat_look", "Seated, turn the head as the mouse does: seat_look <yaw degrees, left +> [pitch degrees]",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            m_seatLookYaw = glm::radians(args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 0.0f);
                                            m_seatLookPitch = glm::radians(args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f);
                                        });
    m_app->GetConsole().RegisterCommand("press", "Hold an action down as its key does: press <action> [seconds]",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (args.size() >= 2)
                                            {
                                                m_app->GetInput().HoldAction(args[1], args.size() >= 3 ? static_cast<float>(std::atof(args[2].c_str())) : 0.1f);
                                            }
                                        });
    m_app->GetConsole().RegisterCommand("turn", "Look another way from where you are: turn <yaw degrees> [pitch degrees]",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (args.size() >= 2)
                                            {
                                                m_lookYaw = glm::radians(static_cast<float>(std::atof(args[1].c_str())));
                                                m_lookPitch = args.size() >= 3 ? glm::radians(static_cast<float>(std::atof(args[2].c_str()))) : m_lookPitch;
                                            }
                                        });
    m_app->GetConsole().RegisterCommand("shuttle_launch", "As the host, press the launch control of the shuttle in the ship's bay",
                                        [this](const std::vector<std::string>&)
                                        {
                                            if (IsAuthority() && m_map == MapChoice::Ship)
                                            {
                                                PressShipLaunch(LocalPlayerId());
                                            }
                                        });
    m_app->GetConsole().RegisterCommand("shuttle_doors", "As the host, open or shut a shuttle's ramp as its controls do (0: the ship's, 1: the site's): shuttle_doors <0|1> <open|shut> [now]",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (!IsAuthority() || args.size() < 3)
                                            {
                                                m_app->GetConsole().PrintError("Usage (host): shuttle_doors <0|1> <open|shut> [now]");
                                                return;
                                            }
                                            SetShuttleDoors(std::clamp(std::atoi(args[1].c_str()), 0, 1), args[2] == "shut", args.size() >= 4 && args[3] == "now");
                                        });
    m_app->GetConsole().RegisterCommand("seat", "Sit down in a seat of the shuttle where you are, or one of the ship's, as using it does (stand: seat -1): seat <0-3, or 8 on for the ship's> -- the host at once, a client asking the host as using it does",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            const int seat = std::clamp(args.size() >= 2 ? std::atoi(args[1].c_str()) : 0, -1, kChairs + static_cast<int>(m_chairs.size()) - 1);
                                            if (IsAuthority())
                                            {
                                                m_launchAsked = m_launchAsked || (m_map == MapChoice::Ship && seat >= 0 && seat < kSeats);
                                                SeatPlayer(LocalPlayerId(), seat);
                                                return;
                                            }
                                            // A client: getting up is using its own seat again
                                            if (seat < 0)
                                            {
                                                if (m_mySeat >= 0)
                                                {
                                                    PressInteract();
                                                }
                                                return;
                                            }
                                            m_client.SendInteract(static_cast<uint8_t>(InteractionKind::Seat),
                                                                  static_cast<uint16_t>(seat >= kChairs ? seat : (m_map == MapChoice::Facility ? kSeats : 0) + seat));
                                        });
#endif
}

void PredationGame::ShuttleAboard(int& aboard, int& everybody) const
{
    // Everybody who is up, and how many of them are in the ship's shuttle
    aboard = 0;
    everybody = 0;
    const auto count = [&](bool alive, const glm::vec3& at)
    {
        if (!alive)
        {
            return;
        }
        ++everybody;
        aboard += m_ship.Shuttle().Aboard(at) ? 1 : 0;
    };
    count(m_player.State().alive, m_player.State().position);
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        count(remote.alive, remote.position);
    }
}

glm::vec3 PredationGame::ShipArrival(uint8_t player, float& yaw) const
{
    CinePose cabin;
    const bool cameBack = m_dockingReturn && ((m_mission.aboard >> player) & 1u) != 0;
    if (cameBack && m_ship.Shuttle().Socket("arrival", cabin))
    {
        // Side by side across the cabin, facing its ramp
        const glm::vec3 faces = cabin.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        yaw = std::atan2(faces.x, -faces.z);
        const glm::vec3 across = cabin.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
        return cabin.position + across * ((static_cast<float>(player % kMaxPlayers) - 1.5f) * 0.7f) + glm::vec3(0.0f, 0.1f, 0.0f);
    }
    // The ship standing at an outpost
    if (ShipLanded())
    {
        if (m_groundStation)
        {
            yaw = StationPort::SpawnYaw();
            return StationPort::Spawn(player);
        }
        if (ShipMap::Kind().starter)
        {
            yaw = KestrelStation::SpawnYaw();
            return KestrelStation::Spawn(player);
        }
        const CinePose control = m_ship.HatchControl(1);
        const glm::vec3 out = m_ship.WayOut();
        const glm::vec3 across{-out.z, 0.0f, out.x};
        const float row = static_cast<float>(player / 4);
        // The first in the middle, the rest either side of them
        constexpr float kPlaces[] = {0.0f, 1.0f, -1.0f, 2.0f};
        const float place = kPlaces[player % 4];
        glm::vec3 foot = control.position + out * 1.4f;
        m_ship.WayFoot(foot);
        glm::vec3 at = foot + out * (3.2f + row * 1.1f) + across * (place * 1.1f);
        at.y = ShipMap::ToWorld({0.0f, KestrelStation::kSlabTop + 0.1f, 0.0f}).y;
        yaw = std::atan2(-out.x, out.z);
        return at;
    }
    yaw = m_ship.SpawnYaw();
    return m_ship.Spawn(player);
}

void PredationGame::BeginTransit()
{
    // The site is chosen
    m_shipReady = false;
    if (m_map != MapChoice::Ship)
    {
        ArriveOverSite();
        return;
    }
    m_shipOrbiting = 0;
    m_shipTravelTotal = std::max(cv_shipTravelSeconds.Get(), 1.0f);
    m_shipTravel = m_shipTravelTotal;
    PRED_LOG_INFO(Gameplay, "Under way to site {}: {:.0f} s", m_facility.Seed(), m_shipTravelTotal);
    if (HasCinematic("ship_depart"))
    {
        PlayCinematic("ship_depart");
    }
}

void PredationGame::UpdateShipTravel(float dt)
{
    // Only aboard, and only while playing
    const bool underWay = m_shipTravel > 0.0f && m_screen == Screen::Playing && m_map == MapChoice::Ship;
    if (m_shipTravel > 0.0f && m_map != MapChoice::Ship)
    {
        m_shipTravel = 0.0f;
    }
    // The dust past the windows, and the engines burning
    float pace = 1.0f;
    bool burning = underWay;
    if (m_campaignOpen && m_campaign.travel.underway)
    {
        const StarSystem* system = CurrentSystem();
        const float speed = system != nullptr ? Travel::RelativeSpeed(m_campaign, *system) : 0.0f;
        burning = (m_campaign.travel.interstellar && Travel::LeavingDone(m_campaign) > 0.2f) || (!m_campaign.travel.interstellar && system != nullptr && Travel::Burning(m_campaign, *system));
        // Across the stars at full pace only once out of the system it left
        pace = m_campaign.travel.interstellar ? 1.7f * glm::smoothstep(0.2f, 1.0f, Travel::LeavingDone(m_campaign)) : std::min(std::sqrt(speed / 0.004f), 1.6f) * glm::smoothstep(0.0f, 0.04f, std::sqrt(speed / 0.004f));
    }
    m_ship.UpdateDust(m_scene, m_app->GetMeshes(), underWay ? kDustSpeed * pace : 0.0f, dt);
    if (!m_cine.Active())
    {
        const float burn = underWay && burning ? 0.85f : 0.0f;
        if (std::abs(m_ship.Engines() - burn) > 1e-3f)
        {
            m_ship.SetEngines(m_scene, burn);
        }
    }
    // Its drive lighting and going out, felt through her
    const bool pushing = underWay && burning && !m_cine.Active();
    if (pushing != m_shipBurning)
    {
        m_shipBurning = pushing;
        if (!m_cine.Active() && m_screen == Screen::Playing && ShipMap::Aboard(m_renderEye))
        {
            m_tremor = std::max(m_tremor, pushing ? 0.55f : 0.3f);
            if (pushing)
            {
                PlayNamed("World/shuttle_launch", ShipMap::ToWorld({0.0f, 1.0f, 26.0f}), 0.7f, 0.5f, false);
            }
            QueueSound(pushing ? 0.9f : 0.3f, "Ambience/groan", ShipMap::ToWorld({0.0f, 2.5f, 8.0f}), 0.5f, true);
        }
    }
    m_shipPush += ((pushing ? 1.0f : 0.0f) - m_shipPush) * std::min(dt * 0.8f, 1.0f);
    // The clock runs once the leaving has been seen
    if (!underWay || m_cine.Active() || m_campaignOpen)
    {
        return;
    }
    m_shipTravel = std::max(m_shipTravel - dt, 0.0f);
    if (m_shipTravel > 0.0f)
    {
        return;
    }
    if (!IsAuthority())
    {
        // Held at the last moment until the host says it is there
        m_shipTravel = 0.01f;
        return;
    }
    if (HasCinematic("ship_arrive"))
    {
        PlayCinematic("ship_arrive");
    }
    else
    {
        ArriveOverSite();
    }
}

void PredationGame::ArriveOverSite()
{
    if (m_campaignOpen)
    {
        ArriveAtBody();
        return;
    }
    m_shipOrbiting = m_facility.Seed();
    m_shipReady = true;
    m_shipTravel = 0.0f;
    m_shipTravelTotal = 0.0f;
    PRED_LOG_INFO(Gameplay, "The ship is over site {}", m_shipOrbiting);
}

void PredationGame::RecoverFallen()
{
    // Still out on a hub's pad
    if (m_screen == Screen::Playing && m_map == MapChoice::Ship && m_player.State().alive && !Seated(LocalPlayerId()) && m_cine.Active() &&
        m_cine.Playing().name == "ship_takeoff" && !ShipMap::Aboard(m_player.State().position) && !m_ship.InHangar(m_player.State().position))
    {
        PRED_LOG_INFO(Gameplay, "Outside at {:.1f} {:.1f} {:.1f} as the ship lifted off: taken aboard", m_player.State().position.x,
                      m_player.State().position.y, m_player.State().position.z);
        RespawnLocalPlayer(m_ship.Spawn(LocalPlayerId()));
        m_lookYaw = m_ship.SpawnYaw();
        m_player.State().velocity = glm::vec3(0.0f);
        return;
    }
    if (m_screen == Screen::Playing && m_player.State().alive && !CinematicHoldsPlayers() && !Seated(LocalPlayerId()) && m_player.State().position.y < -40.0f)
    {
        PRED_LOG_INFO(Gameplay, "Fell out of the world at {:.1f} {:.1f} {:.1f}: back to where this place is arrived at", m_player.State().position.x,
                      m_player.State().position.y, m_player.State().position.z);
        RespawnLocalPlayer(ArrivalFor(LocalPlayerId()));
        m_player.State().velocity = glm::vec3(0.0f);
    }
    // Everybody else, as the host
    if (m_sessionMode == SessionMode::Host && m_screen == Screen::Playing)
    {
        for (const RemotePlayerView& remote : m_host.Remotes())
        {
            if (!remote.alive || Seated(remote.id))
            {
                continue;
            }
            glm::vec3 place{0.0f};
            const char* why = nullptr;
            if (m_map == MapChoice::Ship && m_cine.Active() && m_cine.Playing().name == "ship_takeoff" && !ShipMap::Aboard(remote.position) &&
                !m_ship.InHangar(remote.position))
            {
                place = m_ship.Spawn(remote.id);
                why = "outside as the ship lifted off: taken aboard";
            }
            else if (!CinematicHoldsPlayers() && remote.position.y < -40.0f)
            {
                place = ArrivalFor(remote.id);
                why = "fell out of the world: back to where this place is arrived at";
            }
            if (why == nullptr)
            {
                continue;
            }
            PRED_LOG_INFO(Gameplay, "Player {} at {:.1f} {:.1f} {:.1f}, {}", remote.id, remote.position.x, remote.position.y, remote.position.z, why);
            m_host.RespawnPlayer(remote.id, place);
            WorldEventMessage event;
            event.kind = WorldEventKind::PlayerRespawned;
            event.player = remote.id;
            event.position = place;
            m_host.Broadcast(event);
        }
    }
}

glm::vec3 PredationGame::ArrivalFor(uint8_t player) const
{
    float ignored = 0.0f;
    // On the test maps a step apart, either side of the first
    const float side = 0.9f * static_cast<float>((player + 1) / 2) * (player % 2 == 1 ? 1.0f : -1.0f);
    return m_map == MapChoice::Facility ? MissionArrival(player)
           : m_map == MapChoice::Ship   ? ShipArrival(player, ignored)
                                        : m_spawnPoint + glm::vec3(side, 0.0f, 0.0f);
}

void PredationGame::SendShipState(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::ShipState;
    event.index = static_cast<uint8_t>(m_map);
    event.item = m_shipOrbiting;
    event.flag = m_shipReady;
    event.flag2 = m_shipTravel > 0.0f;
    event.amount = m_shipTravel;
    event.direction.x = m_shipTravelTotal;
    event.other = static_cast<uint8_t>(m_order);
    event.rounds = m_orderSite;
    event.direction.y = m_briefingAt;
    event.direction.z = static_cast<float>(std::clamp(m_order != OrderState::None ? m_briefingFacts.hazard : 0, 0, 7) + (m_launchAsked ? 8 : 0));
    event.quiet = true;
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
        return;
    }
    m_host.Broadcast(event);
}

void PredationGame::UpdateShip()
{
    RecoverFallen();
    // The host says so whenever where everybody is, or how the ship stands
    if (m_sessionMode == SessionMode::Host && m_screen == Screen::Playing)
    {
        // Under way counts as a change of its own
        const uint64_t now = static_cast<uint64_t>(m_map) | (static_cast<uint64_t>(m_shipOrbiting) << 2) | (m_shipReady ? 1ull << 18 : 0ull) |
                             (m_shipTravel > 0.0f ? 1ull << 19 : 0ull) | (static_cast<uint64_t>(m_order) << 20) |
                             (static_cast<uint64_t>(m_orderSite) << 22);
        if (now != m_shipStateSent)
        {
            m_shipStateSent = now;
            SendShipState();
        }
    }
    if (!m_ship.Built())
    {
        return;
    }
    // Aboard, no torch runs down
    if (m_ship.Contains(m_player.State().position))
    {
        m_torchCharge = 1.0f;
    }
    if (Interactable* console = m_interactions.Find(m_deployConsole))
    {
        console->verb = m_campaignOpen ? "Open map" : "Use";
        console->name = "";
    }
}

bool PredationGame::LaunchFromShip(uint8_t player)
{
    // Everybody goes down together
    int aboard = 0;
    int everybody = 0;
    ShuttleAboard(aboard, everybody);
    if (!IsAuthority() || !m_shipReady || m_cine.Active() || aboard < everybody || !HasCinematic("ship_launch") ||
        Travel::SecondsToOver(m_campaign) > 0.0f)
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} launched the shuttle for site {}, {} aboard", player, m_siteToBuild != 0 ? m_siteToBuild : m_facility.Seed(), aboard);
    PlayCinematic(SiteFlight("ship_launch"));
    // The site it goes down to, made a couple of frames into the launch
    if (m_siteToBuild != 0)
    {
        m_siteBuildIn = 2;
    }
    return true;
}

std::vector<PredationGame::ObjectiveNote> PredationGame::ShipNotes()
{
    using Look = ObjectiveNote::Look;
    std::vector<ObjectiveNote> notes;
    if (m_screen != Screen::Playing || !m_ship.Contains(m_player.State().position) || !m_player.State().alive)
    {
        return notes;
    }
    // The last deployment's result has the screen for a while first
    if (m_mission.stage == MissionState::Stage::Over && (!m_missionDocked || m_missionOverFor <= MissionSpec::kReportSeconds))
    {
        return notes;
    }
    if (m_seatLaunchIn >= 0.0f || ShuttleFlying())
    {
        return notes;
    }
    const auto say = [&notes](std::string text, Look look = Look::Now) { notes.push_back({look, std::move(text)}); };
    const StarSystem* system = CurrentSystem();
    const Body* target = system != nullptr ? system->Find(m_campaign.travel.target) : nullptr;
    if (system != nullptr && m_campaign.travel.interstellar)
    {
        const std::string to = m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem)).name;
        say("Crossing to " + to + ".");
    }
    else if (system != nullptr && m_campaign.travel.underway)
    {
        say(target != nullptr ? "Under way to " + target->name + "." : "Coming to a stop.");
    }
    else if (m_shipTravel > 0.0f)
    {
        say("Under way to the site.");
    }
    else if (m_shipReady && Travel::SecondsToOver(m_campaign) > 0.0f)
    {
        const Body* over = system != nullptr ? system->Find(m_campaign.body) : nullptr;
        const int region = m_campaign.travel.region;
        const std::string place = over != nullptr && region >= 0 && region < static_cast<int>(over->regions.size())
                                      ? over->regions[static_cast<size_t>(region)].designation
                                      : std::string("the site");
        say("Moving over " + place + ".");
    }
    else if (m_shipReady)
    {
        // Who is sitting yet
        int everybody = m_player.State().alive ? 1 : 0;
        int seated = m_player.State().alive && Seated(LocalPlayerId()) ? 1 : 0;
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            everybody += remote.alive ? 1 : 0;
            seated += remote.alive && Seated(remote.id) ? 1 : 0;
        }
        if (m_order == OrderState::Briefing || m_order == OrderState::Incoming)
        {
            say(m_order == OrderState::Briefing ? "Briefing in progress." : "Orders received.");
        }
        say(m_bayLaunching                                                      ? "Depressurizing the bay."
            : m_launchAsked && seated >= everybody && everybody > 0            ? "Launching."
            : seated >= everybody && everybody > 0                             ? "Launch the shuttle."
                                                                               : "Board the shuttle.");
        say(std::to_string(seated) + " of " + std::to_string(everybody) + " seated", Look::Small);
    }
    else if (m_order == OrderState::Incoming && !m_campaignOpen)
    {
        say("Orders received.");
    }
    else if (m_order == OrderState::Briefing && !m_campaignOpen)
    {
        say("Briefing in progress.");
    }
    else if (m_order == OrderState::Ready && !m_campaignOpen)
    {
        say("Deploy.");
    }
    else if (system != nullptr && m_campaign.body >= 0 && !m_campaign.landed && m_campaign.travel.region < 0 && !m_campaign.plan.set)
    {
        const Body* over = system->Find(m_campaign.body);
        say("In orbit of " + (over != nullptr ? over->name : std::string("the planet")) + ".");
    }
    else if (system != nullptr && m_campaign.body >= 0 && !m_campaign.landed && !m_campaign.plan.set && system->Find(m_campaign.body) != nullptr &&
             RegionIsPort(*system->Find(m_campaign.body), m_campaign.travel.region))
    {
        say((system->Find(m_campaign.body)->kind == BodyKind::Station ? "Docking at " : "Landing at ") + system->Find(m_campaign.body)->regions[static_cast<size_t>(m_campaign.travel.region)].designation + ".");
    }
    else if (system != nullptr && m_campaign.plan.set)
    {
        say("Course plotted for " + PlanName() + ".");
    }
    else if (system != nullptr)
    {
        say(Contracts::Taken(m_campaign) > 0 ? "Plot a course." : "Accept a contract.");
    }
    else
    {
        say("Waiting for orders.");
    }
    return notes;
}

} // namespace pred
