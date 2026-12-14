// The ship as the game plays it: the part of a deployment spent aboard -- the burn to the site, arriving over it, and
// the shuttle dropping out of the hangar -- the shuttle's launch controls, and what everybody aboard is to do next. The
// ship itself is Game/World/ShipMap.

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

// How long the burn to a site takes, walking about the ship, between the ship leaving and it arriving.
CVar<float> cv_shipTravelSeconds{"game.ship_travel_seconds", 90.0f, "Seconds the ship takes to reach a site once it has left, aboard"};
// How fast the dust goes past the windows, under way.
constexpr float kDustSpeed = 140.0f;

void PredationGame::RegisterShipCommands()
{
#if PRED_DEV_TOOLS
    // Somewhere aboard at once, for trying things: ship_goto shuttle|hangar|briefing|gear|cockpit.
    m_app->GetConsole().RegisterCommand(
        "ship_goto", "Go straight to somewhere aboard: ship_goto <shuttle|hangar|briefing|gear|loadout|cockpit>",
        [this](const std::vector<std::string>& args)
        {
            const std::string where = args.size() >= 2 ? args[1] : "briefing";
            glm::vec3 at = m_ship.Spawn(LocalPlayerId());
            float yaw = 0.0f;
            if (where == "shuttle")
            {
                // In its cabin, at the front, facing the controls.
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
            // A ship laid out by its model (ShipLayout): any of its rooms by name, in the middle of its floor, facing the bow.
            if (const ShipLayout* layout = ShipMap::Layout(); layout != nullptr && where != "shuttle" && where != "hangar" && where != "bay")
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
            // (Out of any close-up first: it is left by stepping away anyway.)
            LeaveDevice();
            m_player.Teleport(at);
            m_lookYaw = yaw;
            m_lookPitch = 0.0f;
            m_player.State().yaw = yaw;
            // "all": the host takes everybody, side by side -- a player's place is the host's to say.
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
    // The campaign's ship changed by hand, as buying one at a yard does: ship_kind <promise|lantern|galloway|longwatch|atlas>.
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
    // A module put in a slot by hand, as a yard fits one: ship_module <slot, from 1> <key|empty>.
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
    // The way in opened or shut, as its control does (on the ground only): ship_door <0|1>.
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
    m_app->GetConsole().RegisterCommand("vehicle_rebuild_part", "Make one part of a vehicle model's file again from the code (its shape): vehicle_rebuild_part <model> <part>",
                                        [this](const std::vector<std::string>& args)
                                        {
                                            if (args.size() < 3 || !Vehicles::RebuildPart(args[1], args[2]))
                                            {
                                                m_app->GetConsole().PrintError("usage: vehicle_rebuild_part <model> <part> (one the model and its code both have)");
                                                return;
                                            }
                                            m_app->GetConsole().Print("Rebuilt " + args[2] + " in " + args[1] + "; it shows from the next build of it.");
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
                                            const int seat = std::clamp(args.size() >= 2 ? std::atoi(args[1].c_str()) : 0, -1, kChairs + static_cast<int>(m_ship.Chairs().size()) - 1);
                                            if (IsAuthority())
                                            {
                                                SeatPlayer(LocalPlayerId(), seat);
                                                return;
                                            }
                                            // (A client: getting up is using its own seat again; sitting, using that one.)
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
    // Everybody who is up, and how many of them are in the ship's shuttle.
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
        // Side by side across the cabin, facing its ramp.
        const glm::vec3 faces = cabin.rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        yaw = std::atan2(faces.x, -faces.z);
        const glm::vec3 across = cabin.rotation * glm::vec3(1.0f, 0.0f, 0.0f);
        return cabin.position + across * ((static_cast<float>(player % kMaxPlayers) - 1.5f) * 0.7f) + glm::vec3(0.0f, 0.1f, 0.0f);
    }
    // The ship standing at an outpost: outside, by its way in -- everybody, whoever joins and whenever. The Promise's stair comes
    // down onto the walkway; every later ship has its own way in, its control on a post beside it facing whoever comes to it.
    if (ShipLanded())
    {
        if (ShipMap::Kind().starter)
        {
            yaw = KestrelStation::SpawnYaw();
            return KestrelStation::Spawn(player);
        }
        const CinePose control = m_ship.HatchControl(1);
        const glm::vec3 out = m_ship.WayOut();
        const glm::vec3 across{-out.z, 0.0f, out.x};
        const float row = static_cast<float>(player / 4);
        const float place = static_cast<float>(player % 4) - 1.5f;
        glm::vec3 at = control.position + out * (3.0f + row * 1.1f) + across * (place * 1.1f);
        at.y = ShipMap::ToWorld({0.0f, KestrelStation::kSlabTop + 0.1f, 0.0f}).y;
        yaw = std::atan2(-out.x, out.z);
        return at;
    }
    yaw = m_ship.SpawnYaw();
    return m_ship.Spawn(player);
}

void PredationGame::BeginTransit()
{
    // The site is chosen: the ship leaves where it was (ship_depart), and is under way to it for the length of the burn,
    // aboard, everybody free to walk about it; at the end of that it arrives (UpdateShipTravel). Not aboard, it is simply
    // there.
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
    // Only aboard, and only while playing: the menu's backdrop goes nowhere.
    const bool underWay = m_shipTravel > 0.0f && m_screen == Screen::Playing && m_map == MapChoice::Ship;
    if (m_shipTravel > 0.0f && m_map != MapChoice::Ship)
    {
        m_shipTravel = 0.0f;
    }
    // The dust past the windows, and the engines burning -- the picture, not the cinematic's, while one has it.
    // As fast past the windows as the ship is going against the world it is leaving or coming to: none at all in orbit or
    // while it turns to set out, gathering as it burns away, streaming in the middle of a trip, and fastest between the stars.
    float pace = 1.0f;
    bool burning = underWay;
    if (m_campaignOpen && m_campaign.travel.underway)
    {
        const StarSystem* system = CurrentSystem();
        const float speed = system != nullptr ? Travel::RelativeSpeed(m_campaign, *system) : 0.0f;
        burning = (m_campaign.travel.interstellar && Travel::LeavingDone(m_campaign) > 0.2f) || (!m_campaign.travel.interstellar && system != nullptr && Travel::Burning(m_campaign, *system));
        // (Across the stars at full pace only once out of the system it left, gathering it as it leaves.)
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
    // The clock runs once the leaving has been seen, and the arriving is shown when it runs out -- the host's call. In a
    // campaign the ship is flown instead (UpdateTravel), and arrives when it gets there.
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
        // Held at the last moment until the host says it is there.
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
    // Still out on a hub's pad -- by the stair, a crewmate not yet in -- when the ship lifts off it: taken aboard as it goes, into
    // the briefing room, rather than left standing on the pad until the pad was gone from under them and they fell forty metres
    // through the sky to be put back aboard by the rule below.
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
    // Out of the bottom of wherever this is -- through a gap, off an edge -- and falling for ever: put back where
    // everybody arrives here. Nothing is below any floor by forty metres. (Not anybody in a seat: carried out of the ship in the
    // shuttle as it drops from the bay, and falling with it, a passenger was "put back" every frame for the length of the drop.)
    if (m_screen == Screen::Playing && m_player.State().alive && !CinematicHoldsPlayers() && !Seated(LocalPlayerId()) && m_player.State().position.y < -40.0f)
    {
        PRED_LOG_INFO(Gameplay, "Fell out of the world at {:.1f} {:.1f} {:.1f}: back to where this place is arrived at", m_player.State().position.x,
                      m_player.State().position.y, m_player.State().position.z);
        RespawnLocalPlayer(ArrivalFor(LocalPlayerId()));
        m_player.State().velocity = glm::vec3(0.0f);
    }
    // And everybody else, as the host -- whose word is where each of them is. (Only its own player was ever taken aboard or put back:
    // a crewmate by the stair as the ship lifted off was left there on the host, fell, and fell for ever -- their own game putting them
    // back aboard every frame and the host's putting them back where they were falling: 2026-11-17, played together.)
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
    return m_map == MapChoice::Facility ? MissionArrival(player) : m_map == MapChoice::Ship ? ShipArrival(player, ignored) : m_spawnPoint;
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
    // The host says so whenever where everybody is, or how the ship stands, changes.
    if (m_sessionMode == SessionMode::Host && m_screen == Screen::Playing)
    {
        // Under way counts as a change of its own; the seconds left are counted down on each machine from there.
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
    // Aboard, nobody tires and no torch runs down.
    if (m_ship.Contains(m_player.State().position))
    {
        m_player.State().stamina = 1.0f;
        m_player.State().winded = false;
        m_torchCharge = 1.0f;
    }
    // The console in the briefing room is the navigation console in a campaign.
    if (Interactable* console = m_interactions.Find(m_deployConsole))
    {
        console->verb = m_campaignOpen ? "Open map" : "Use";
        console->name = "";
    }
}

bool PredationGame::LaunchFromShip(uint8_t player)
{
    // Everybody goes down together: nobody is left aboard the ship while the rest are on a site.
    int aboard = 0;
    int everybody = 0;
    ShuttleAboard(aboard, everybody);
    if (!IsAuthority() || !m_shipReady || m_cine.Active() || aboard < everybody || !HasCinematic("ship_launch") ||
        Travel::SecondsToOver(m_campaign) > 0.0f)
    {
        return false;
    }
    PRED_LOG_INFO(Gameplay, "Player {} launched the shuttle for site {}, {} aboard", player, m_siteToBuild != 0 ? m_siteToBuild : m_facility.Seed(), aboard);
    PlayCinematic("ship_launch");
    // The site it goes down to, made a couple of frames into the launch, if it was not made before.
    if (m_siteToBuild != 0)
    {
        m_siteBuildIn = 2;
    }
    return true;
}

void PredationGame::DrawShipHud()
{
    if (m_screen != Screen::Playing || !m_ship.Contains(m_player.State().position) || !m_player.State().alive)
    {
        return;
    }
    // The last deployment's result has the screen for a while first.
    // (And nothing of the ship's own while the shuttle is still on its way back to it.)
    if (m_mission.stage == MissionState::Stage::Over && (!m_missionDocked || m_missionOverFor <= MissionSpec::kResultSeconds + 5.0f))
    {
        return;
    }
    // (Nor while the shuttle is on its way down: the flight is to be watched, not read over -- you, 2026-11-12.)
    if (m_seatLaunchIn >= 0.0f || ShuttleFlying())
    {
        return;
    }
    constexpr ImGuiWindowFlags kHud = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoBackground;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + 16.0f, viewport->Pos.y + 44.0f}, ImGuiCond_Always);
    if (ImGui::Begin("##Ship", nullptr, kHud))
    {
        const ImVec4 heading{0.62f, 0.66f, 0.7f, 1.0f};
        const ImVec4 text{0.86f, 0.88f, 0.9f, 1.0f};
        ImGui::TextColored(heading, "OBJECTIVE");
        const StarSystem* system = CurrentSystem();
        const Body* heading_ = system != nullptr ? system->Find(m_campaign.travel.target) : nullptr;
        // Under way, only where to: how long is left is on the ship's own screens (the helm's, the ops room's), not here.
        if (system != nullptr && m_campaign.travel.interstellar)
        {
            const std::string to = m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem)).name;
            ImGui::TextColored(text, "%s", ("Crossing to " + to + ".").c_str());
        }
        else if (system != nullptr && m_campaign.travel.underway)
        {
            ImGui::TextColored(text, "%s", heading_ != nullptr ? ("Under way to " + heading_->name + ".").c_str() : "Coming to a stop.");
        }
        else if (m_shipTravel > 0.0f)
        {
            ImGui::TextColored(text, "Under way to the site.");
        }
        else if (m_shipReady && Travel::SecondsToOver(m_campaign) > 0.0f)
        {
            const Body* over = system != nullptr ? system->Find(m_campaign.body) : nullptr;
            const int region = m_campaign.travel.region;
            const std::string place = over != nullptr && region >= 0 && region < static_cast<int>(over->regions.size())
                                          ? over->regions[static_cast<size_t>(region)].designation
                                          : std::string("the site");
            ImGui::TextColored(text, "%s", ("Going round the orbit to be over " + place + ".").c_str());
            ImGui::TextDisabled("The shuttle can go down once the ship is over it.");
        }
        else if (m_shipReady)
        {
            // Who is sitting yet: it sets out on its own once everybody is.
            int seated = 0;
            int everybody = 0;
            for (uint8_t player = 0; player < kMaxPlayers; ++player)
            {
                seated += Seated(player) ? 1 : 0;
            }
            everybody = m_player.State().alive ? 1 : 0;
            for (const RemotePlayerView& remote : RemotePlayers())
            {
                everybody += remote.alive ? 1 : 0;
            }
            // (The briefing is there to be watched, not waited on: you, 2026-12-07.)
            if (m_order == OrderState::Briefing || m_order == OrderState::Incoming)
            {
                ImGui::TextColored(text, "%s", m_order == OrderState::Briefing ? "The briefing is playing in the briefing room."
                                                                               : "Orders are in: the briefing is in the briefing room.");
            }
            ImGui::TextColored(text, "%s", m_bayLaunching ? "Everybody is seated: the bay is being pumped down."
                                           : m_seatLaunchIn >= 0.0f || (seated >= everybody && everybody > 0) ? "Everybody is seated: setting out."
                                                                                                              : "Board the shuttle in the hangar and take a seat.");
            ImGui::TextDisabled("%d of %d seated. It sets out on its own once everybody is.", seated, everybody);
        }
        else if (m_order == OrderState::Incoming && !m_campaignOpen)
        {
            ImGui::TextColored(text, "Orders have come in.");
            ImGui::TextDisabled("Play the briefing at the console in the briefing room.");
        }
        else if (m_order == OrderState::Briefing && !m_campaignOpen)
        {
            ImGui::TextColored(text, "Briefing in the briefing room.");
        }
        else if (m_order == OrderState::Ready && !m_campaignOpen)
        {
            ImGui::TextColored(text, "Deploy from the console in the briefing room.");
        }
        else if (system != nullptr && m_campaign.body >= 0 && !m_campaign.landed && m_campaign.travel.region < 0 && !m_campaign.plan.set)
        {
            const Body* over = system->Find(m_campaign.body);
            ImGui::TextColored(text, "%s", ("In orbit of " + (over != nullptr ? over->name : std::string("the planet")) + ".").c_str());
            ImGui::TextDisabled("Choose where to land on the navigation map, at the table behind the cockpit.");
        }
        else if (system != nullptr && m_campaign.plan.set)
        {
            ImGui::TextColored(text, "%s", ("Course plotted for " + PlanName() + ".").c_str());
            ImGui::TextDisabled("Set out from the helm in the cockpit.");
        }
        else if (system != nullptr)
        {
            ImGui::TextColored(text, "Choose where to go.");
            // (Contracts waiting: where they are.)
            ImGui::TextDisabled("%s", Contracts::Offered(m_campaign) > 0 ? "Contracts are on the ship's terminal in the ops room, or take the navigation map at the table."
                                                                          : "The navigation map is at the table behind the cockpit.");
        }
        else
        {
            ImGui::TextColored(text, "Waiting for orders.");
        }
    }
    ImGui::End();
}

} // namespace pred
