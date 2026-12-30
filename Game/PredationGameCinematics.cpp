// Cinematics as the game plays them

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"
#include "Game/OverlayLayer.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/World/TestMap.h"
#include "Game/World/Vehicles.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pred
{
namespace
{
// Far enough to see a planet from orbit, near enough that nothing close fights over its depth
constexpr float kCinematicFar = 20000.0f;

glm::mat4 ViewOf(const CameraState& camera)
{
    return glm::inverse(glm::translate(glm::mat4(1.0f), camera.position) * glm::mat4_cast(camera.rotation));
}

CameraState CameraOf(const glm::mat4& view, float fov)
{
    const glm::mat4 world = glm::inverse(view);
    CameraState camera;
    camera.position = glm::vec3(world[3]);
    camera.rotation = glm::normalize(glm::quat_cast(glm::mat3(world)));
    camera.fov = fov;
    return camera;
}

std::string TwoFigures(int value)
{
    char text[8];
    std::snprintf(text, sizeof(text), "%02d", value);
    return text;
}

// A title card, low on the left of the picture (`min` to `max`), typed out like a terminal's
void TitleCard(ImDrawList* draw, const ImVec2& min, const ImVec2& max, float scale, const std::vector<std::string>& full, const std::vector<std::string>& shown,
               float alpha, float time)
{
    ImFont* font = ImGui::GetFont();
    constexpr float kReadingsGap = 12.0f;
    float y = max.y - (60.0f + static_cast<float>(full.size()) * 26.0f + (full.size() > 2 ? kReadingsGap : 0.0f)) * scale;
    const float x = min.x + (max.x - min.x) * 0.06f;
    bool typing = false;
    for (size_t i = 0; i < full.size() && i < shown.size(); ++i)
    {
        if (i == 2)
        {
            y += kReadingsGap * scale;
        }
        const float fontSize = ImGui::GetFontSize() * (i == 0 ? 1.45f : 1.0f) * scale;
        const ImU32 colour = i == 0 ? IM_COL32(226, 230, 234, static_cast<int>(255 * alpha)) : IM_COL32(150, 158, 166, static_cast<int>(255 * alpha));
        // A shadow under it
        draw->AddText(font, fontSize, {x + 1.5f * scale, y + 1.5f * scale}, IM_COL32(0, 0, 0, static_cast<int>(200 * alpha)), shown[i].c_str());
        draw->AddText(font, fontSize, {x, y}, colour, shown[i].c_str());
        // The cursor, at the end of the line being typed, blinking
        if (!typing && shown[i].size() < full[i].size() && !shown[i].empty())
        {
            typing = true;
            const float width = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, shown[i].c_str()).x;
            if (std::fmod(time, 0.5f) < 0.3f)
            {
                draw->AddRectFilled({x + width + 2.0f, y + 2.0f}, {x + width + 2.0f + fontSize * 0.5f, y + fontSize}, colour);
            }
        }
        y += fontSize + 8.0f * scale;
    }
}

} // namespace

void PredationGame::LoadCinematics()
{
    m_cinematics.clear();
    const std::filesystem::path folder = Paths::AssetsRoot() / "Cinematics";
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".json")
        {
            continue;
        }
        Cinematic cinematic;
        std::string error;
        if (!cinematic.LoadFromFile(entry.path(), &error))
        {
            PRED_LOG_WARN(Gameplay, "Cinematic not read: {}", error);
            continue;
        }
        m_cinematics[cinematic.name] = std::move(cinematic);
    }
    PRED_LOG_INFO(Gameplay, "{} cinematic(s) in {}", m_cinematics.size(), folder.string());
}

CinematicBindings PredationGame::CinematicBindingsNow() const
{
    CinematicBindings bindings;
    // The ship: itself, its hangar, its cockpit, its briefing room
    m_ship.Anchors(bindings.anchors);
    // This player's own eyes, for a shot that begins or ends in them
    const glm::vec3 eye = m_cineEditor.IsOpen() ? m_player.View().eyePosition : m_renderEye;
    bindings.anchors["player"] = {eye, TurnFromDegrees({glm::degrees(m_lookPitch), glm::degrees(m_lookYaw), 0.0f})};
    // Where this player fell (or stands), turned only the way they faced
    bindings.anchors["fallen"] = {m_player.State().position, TurnFromDegrees({0.0f, glm::degrees(m_lookYaw), 0.0f})};

    // At the foot of the ship's way in, facing it
    if (ShipLanded())
    {
        // Where this player stands, the way they face: by its way in, if they were moved there for it
        bindings.anchors["boarding"] = {m_player.State().position, TurnFromDegrees({0.0f, glm::degrees(m_lookYaw), 0.0f})};
    }

    if (!m_facility.Built())
    {
        return bindings;
    }
    const SitePlan& site = m_facility.Plan();
    bindings.anchors["pad"] = {site.ShuttleBase(), TurnFromDegrees({0.0f, glm::degrees(site.landingYaw), 0.0f})};
    bindings.anchors["site"] = {site.origin + glm::vec3(site.size * 0.5f, 0.0f, site.size * 0.5f), {}};
    if (m_missionPlan.building >= 0) // A terminal's building
    {
        const FacilityLayout& building = site.buildings[static_cast<size_t>(m_missionPlan.building)];
        glm::vec2 lo;
        glm::vec2 hi;
        SitePlan::Footprint(building, 0.0f, lo, hi);
        const glm::vec2 middle = (lo + hi) * 0.5f;
        bindings.anchors["facility"] = {{middle.x, building.GroundLevel(), middle.y}, {}};
        bindings.anchors["terminal"] = {m_missionPlan.terminal, m_missionPlan.lean * glm::angleAxis(m_missionPlan.terminalYaw, glm::vec3(0.0f, 1.0f, 0.0f))};
        if (!building.exits.empty())
        {
            // A few metres out from its first way in, facing it
            const FacilityLayout::Exit& exit = building.exits.front();
            const glm::vec3 outside = FacilityMap::ExitOutside(building, exit, 6.0f);
            const glm::vec3 door = FacilityMap::ExitOutside(building, exit, 0.0f);
            const glm::vec3 in = door - outside;
            bindings.anchors["facility_entrance"] = {outside, TurnFromDegrees({0.0f, glm::degrees(std::atan2(in.x, -in.z)), 0.0f})};
            // From just off the foot of the shuttle's ramp to the way in
            const glm::vec3 ramp = site.ShuttleBase() + glm::vec3(std::sin(site.landingYaw), 0.0f, -std::cos(site.landingYaw)) * 8.0f;
            bindings.paths["pad_to_facility"] = {ramp, outside + (ramp - outside) * 0.5f, outside};

            // Somewhere to see the building from, arriving
            const glm::vec3 out = glm::normalize(glm::vec3(outside.x - door.x, 0.0f, outside.z - door.z));
            const glm::vec3 target = door + glm::vec3(0.0f, 2.0f, 0.0f);
            const PhysicsWorld& physics = m_app->GetPhysics();
            glm::vec3 chosen = outside + out * 50.0f + glm::vec3(0.0f, 16.0f, 0.0f);
            bool found = false;
            for (const float distance : {55.0f, 45.0f, 65.0f, 38.0f})
            {
                for (const float degrees : {25.0f, -25.0f, 40.0f, -40.0f, 10.0f, -10.0f, 55.0f, -55.0f})
                {
                    for (const float height : {16.0f, 12.0f, 22.0f})
                    {
                        if (found)
                        {
                            break;
                        }
                        const glm::quat turn = glm::angleAxis(glm::radians(degrees), glm::vec3(0.0f, 1.0f, 0.0f));
                        const glm::vec3 p = door + (turn * out) * distance + glm::vec3(0.0f, height, 0.0f);
                        const glm::vec3 to = target - p;
                        const float length = glm::length(to);
                        // On the site, over open ground, and a clear line to the door
                        const RayHit ground = physics.RayCastStatic(p, {0.0f, -1.0f, 0.0f}, height + 2.0f);
                        if (!m_facility.Contains(p) || !ground || ground.distance < height - 1.5f ||
                            physics.RayCastStatic(p, to / length, length - 2.0f).hit)
                        {
                            continue;
                        }
                        chosen = p;
                        found = true;
                    }
                }
            }
            const glm::vec3 look = target - chosen;
            bindings.anchors["reveal_point"] = {chosen, TurnFromDegrees({glm::degrees(std::asin(std::clamp(look.y / glm::length(look), -1.0f, 1.0f))),
                                                                         glm::degrees(std::atan2(look.x, -look.z)), 0.0f})};
        }
    }
    // Where the shuttle rests
    bindings.anchors["shuttle_home"] = m_facility.ShuttleHome();
    // What a title card fills in
    const SiteStats stats = const_cast<PredationGame*>(this)->SiteStatsNow();
    bindings.words["site"] = stats.site;
    bindings.words["planet"] = stats.planet;
    const size_t comma = stats.site.find(", ");
    bindings.words["region"] = comma == std::string::npos ? std::string() : stats.site.substr(comma + 2);
    bindings.words["local_time"] = stats.localTime;
    bindings.words["temperature"] = stats.temperature;
    bindings.words["wind"] = stats.wind;
    bindings.words["visibility"] = stats.visibility;
    return bindings;
}

PredationGame::SiteStats PredationGame::SiteStatsNow()
{
    SiteStats stats;
    const SiteTitle title = PlaceTitle();
    stats.site = title.site;
    stats.planet = title.planet;
    if (m_facility.Plan().InSpace())
    {
        // Neither a day nor weather there
        stats.wind = "NO ATMOSPHERE";
        return stats;
    }
    const uint32_t seed = m_facility.Seed();
    // The hour there, by where its star stands over it
    std::string hour = TwoFigures(static_cast<int>((seed * 7u) % 24u)) + ":" + TwoFigures(static_cast<int>((seed * 13u) % 60u));
    const StarSystem* system = CurrentSystem();
    if (const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr; body != nullptr && m_campaign.travel.region >= 0)
    {
        const float local = LocalHour(*system, *body, m_campaign.travel.region);
        const int minutes = static_cast<int>(local * 60.0f) % (24 * 60);
        hour = TwoFigures(minutes / 60) + ":" + TwoFigures(minutes % 60);
    }
    stats.localTime = "LOCAL " + hour;
    SiteConditions weather = PlaceConditions(m_facility.Plan().sky.fogEnd);
    // Through what is falling there now
    if (const SiteMap::Look& look = m_facility.GetLook(); weather.seen > 0 && look.weatherAmount > 0.0f)
    {
        const float through = Weather::SeenThrough(Weather::KindOf(look.weather), look.weatherAmount, static_cast<float>(weather.seen));
        weather.seen = std::max(static_cast<int>(std::round(through / 10.0f)) * 10, 10);
    }
    stats.temperature = "TEMPERATURE " + std::to_string(weather.temperature) + " C";
    stats.wind = weather.air ? "WIND " + std::to_string(weather.wind) + " M/S" : "NO ATMOSPHERE";
    stats.visibility = "VISIBILITY " + SeenText(weather);
    return stats;
}

bool PredationGame::PlayCinematic(const std::string& name, float from, bool film)
{
    if (m_cinematics.find(name) == m_cinematics.end())
    {
        m_app->GetConsole().PrintError("No cinematic called '" + name + "' (cine_list says which there are).");
        return false;
    }
    StartCinematic(name, from, film);
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::Cinematic;
        event.item = SoundKey(name);
        event.flag = true;
        event.flag2 = film;
        event.amount = from;
        event.index = static_cast<uint16_t>(FindShipKind(m_campaign.ship) != nullptr ? FindShipKind(m_campaign.ship) - kShipKinds : 0);
        m_host.Broadcast(event);
    }
    return true;
}

std::string PredationGame::SiteFlight(const char* flight) const
{
    if (!m_facility.Built())
    {
        return flight;
    }
    const std::string own = std::string(flight) + (m_facility.Plan().InSpace() ? "_hull" : "_cavern");
    return (m_facility.Plan().InSpace() || m_facility.Plan().cavern.There()) && HasCinematic(own) ? own : flight;
}

void PredationGame::StartCinematic(const std::string& name, float from, bool film)
{
    // Started here or told of by the host, the same way
    const auto found = m_cinematics.find(name);
    if (found == m_cinematics.end())
    {
        return;
    }
    // One taking over from another finds everything where it rests
    ResetSprung();
    ParkVehicles();
    // Filmed, nothing is left open over it
    m_cineFilm = film;
    m_wayInShown = false;
    if (film)
    {
        CloseOverlays();
    }
    // Taking off, the ship starts on its gear with its stair out
    const bool leaving = name == "ship_takeoff" || name == "ship_undock";
    const bool stands = leaving || name == "ship_new_drive";
    m_stageGear = stands;
    m_stageStair = stands;
    const bool standing = ShipLanded() || leaving;
    m_ship.SetGear(standing, m_stageGear);
    m_ship.SetStair(standing, m_stageStair);
    // A new launch chooses its own heading in (DiveApproach)
    if (name.starts_with("ship_launch"))
    {
        m_diveApproach = 0.0f;
        m_diveApproachSet = false;
    }
    // The shuttle flies with its ramp up
    if (name.starts_with("ship_launch") || name.starts_with("surface_insertion") || name.starts_with("surface_extraction") || name.starts_with("ship_docking") || name == "ship_return_empty")
    {
        const int which = name.starts_with("ship_") ? 0 : 1;
        ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(which)];
        doors.shut = true;
        doors.at = std::max(doors.at, Shuttle::kRampShut);
    }
    if (name == "site_lost")
    {
        m_shuttleDoors[1].shut = true;
    }
    // Taking off and setting down are filmed where the ship stands
    m_ship.SetStageAtShip(leaving || name == "ship_land" || name == "ship_dock" || name.starts_with("ship_arrive_") || name.starts_with("ship_new"));
    m_ship.SnapStage();
    m_cine.Play(found->second, CinematicBindingsNow(), m_scene, m_app->GetMeshes(), *this, from);
    m_cineHandBack = 0.0f;
}

void PredationGame::StopCinematic(bool handBack)
{
    if (!m_cine.Active())
    {
        return;
    }
    // Only one that had the picture has it to hand back
    if (handBack && m_cineFilm)
    {
        m_cineHandBackFrom = m_cine.Picture();
        m_cineHandBackTotal = std::max(m_cine.Playing().blendOut, 0.0f);
        m_cineHandBack = m_cineHandBackTotal;
    }
    if (m_cineFilm && m_cine.Sampler().Fade(m_cine.Time()) > 0.5f)
    {
        m_cineFadeIn = 1.0f;
    }
    m_cine.Stop(m_scene);
    m_cineHolds = false;
    m_cineFilm = false;
    ParkVehicles();
    // Stopped here, stopped everywhere
    if (m_sessionMode == SessionMode::Host)
    {
        WorldEventMessage event;
        event.kind = WorldEventKind::Cinematic;
        event.flag = false;
        m_host.Broadcast(event);
    }
}

void PredationGame::ShowPlaceCard(std::vector<std::string> lines, float delay)
{
    m_placeCard = std::move(lines);
    m_placeCardAge = -delay;
}

void PredationGame::CloseOverlays()
{
    m_paused = false;
    m_settingsOpen = false;
    m_inventoryOpen = false;
    m_loadoutOpen = false;
    m_suitLockerOpen = false;
    m_mapOpen = false;
    m_wantMouseCaptured = !m_cineEditor.IsOpen();
}

VehicleProp* PredationGame::Sprung(size_t which)
{
    VehicleProp& vehicle = which == 0 ? m_facility.Shuttle() : which == 1 ? m_ship.Shuttle() : m_ship.StageHull();
    return vehicle.Built() ? &vehicle : nullptr;
}

void PredationGame::ResetSprung()
{
    m_sprung = {};
    // The ship: longer legs, and more on them
    m_sprung[2].travel = ShipMap::kGearTravel;
    m_sprung[2].stiffness = 4.6f;
    m_sprung[2].give = 0.9f;
    m_sprungAt = {};
}

void PredationGame::ShowSprung(size_t which, const CinePose& pose, float dt)
{
    VehicleProp* vehicle = Sprung(which);
    if (vehicle == nullptr)
    {
        return;
    }
    Suspension& legs = m_sprung[which];
    const float stands = which == 2 && dt > 0.0f ? m_ship.StageStands() : vehicle->Home().position.y;
    const float sag = legs.Step(pose.position.y - stands, dt);
    if (which == 2)
    {
        m_ship.SetGearReach(legs.reach);
    }
    else
    {
        vehicle->SetDrop("gear_", legs.reach);
    }
    vehicle->Show(m_scene, {pose.position + glm::vec3(0.0f, sag, 0.0f), pose.rotation});
}

void PredationGame::ParkVehicles()
{
    m_cineLift = 0.0f;
    if (m_facility.Shuttle().Built())
    {
        ShowSprung(0, m_facility.Shuttle().Home(), 0.0f);
    }
    if (m_ship.Built())
    {
        ShowSprung(1, m_ship.Shuttle().Home(), 0.0f);
        m_ship.BayDoors().GoHome(m_scene);
        m_ship.Hull().GoHome(m_scene);
        ShowSprung(2, m_ship.StageHull().Home(), 0.0f);
        m_ship.SetEngines(m_scene, 0.0f);
        m_ship.SetLift(m_scene, 0.0f);
    }
    UpdateVehicleLamps();
}

bool PredationGame::CinematicHoldsPlayers() const
{
    // Editing one, nobody moves
    return m_cineHolds || m_cineEditor.IsOpen();
}

bool PredationGame::CinematicHoldsWorld() const
{
    return m_cineHolds || m_cineEditor.IsOpen();
}

void PredationGame::AttachVehicleLamps()
{
    if (m_vehicleLampsOf != m_levelLights.Generation() || m_vehicleLamps.empty())
    {
        m_vehicleLamps.clear();
        // The shuttle's cabin lamp is the site's own
        if (m_facility.Shuttle().Built())
        {
            if (m_facility.ShuttleLamp() >= 0)
            {
                m_vehicleLamps.push_back({"site_shuttle", "lamp", m_facility.ShuttleLamp()});
            }
            for (const ModelSocket& socket : m_facility.Shuttle().Model()->sockets)
            {
                if (socket.name.rfind("light_", 0) == 0)
                {
                    CinePose at;
                    m_facility.Shuttle().Socket(socket.name, at);
                    const int light = m_levelLights.Add(m_scene, m_app->GetMeshes(), LightKind::Flood, LightMood::Steady, at.position,
                                                        at.rotation * glm::vec3(0.0f, 0.0f, -1.0f), 0, 0, 24.0f);
                    m_vehicleLamps.push_back({"site_shuttle", socket.name, light});
                }
            }
        }
        m_vehicleLampsOf = m_levelLights.Generation();
    }
    UpdateVehicleLamps();
}

void PredationGame::UpdateVehicleLamps()
{
    if (m_ship.Built() && m_ship.ShuttleLamp() >= 0 && static_cast<size_t>(m_ship.ShuttleLamp()) < m_levelLights.Count())
    {
        CinePose cabin;
        const LevelLights::Light& lamp = m_levelLights.Lights()[static_cast<size_t>(m_ship.ShuttleLamp())];
        if (m_ship.Shuttle().SocketShown("lamp", cabin) && glm::distance(cabin.position - glm::vec3(0.0f, 0.12f, 0.0f), lamp.position) > 0.01f &&
            glm::distance(cabin.position, lamp.position) > 0.01f)
        {
            m_levelLights.Place(m_scene, m_ship.ShuttleLamp(), cabin.position, glm::vec3(0.0f, -1.0f, 0.0f));
            glm::vec3 low;
            glm::vec3 high;
            ShipSpec::ShuttleCabinBounds(cabin, low, high);
            m_levelLights.Bound(m_ship.ShuttleLamp(), low, high);
        }
    }
    for (const VehicleLamp& lamp : m_vehicleLamps)
    {
        const VehicleProp* vehicle = &m_facility.Shuttle();
        CinePose at;
        if (vehicle->Built() && vehicle->SocketShown(lamp.socket, at))
        {
            if (lamp.socket == "lamp")
            {
                if (static_cast<size_t>(lamp.light) < m_levelLights.Count() &&
                    glm::distance(at.position, m_levelLights.Lights()[static_cast<size_t>(lamp.light)].position) > 0.01f &&
                    glm::distance(at.position - glm::vec3(0.0f, 0.12f, 0.0f), m_levelLights.Lights()[static_cast<size_t>(lamp.light)].position) > 0.01f)
                {
                    m_levelLights.Place(m_scene, lamp.light, at.position, glm::vec3(0.0f, -1.0f, 0.0f));
                    glm::vec3 low;
                    glm::vec3 high;
                    ShipSpec::ShuttleCabinBounds(at, low, high);
                    m_levelLights.Bound(lamp.light, low, high);
                }
                continue;
            }
            m_levelLights.Place(m_scene, lamp.light, at.position, at.rotation * glm::vec3(0.0f, 0.0f, -1.0f));
        }
    }
}

void PredationGame::UpdateCinematic(float dt)
{
    m_cineFadeIn = std::max(m_cineFadeIn - dt / 1.2f, 0.0f);
    // Joined and waiting on the host, the world loading in behind the title is not seen
    if (m_screen == Screen::Title && m_sessionMode == SessionMode::Client && m_client.Connected())
    {
        m_joinVeil = std::min(m_joinVeil, -1.0f);
    }
    m_joinVeil = m_joinVeil < 0.0f ? std::min(m_joinVeil + dt, 0.0f) : std::max(m_joinVeil - dt / 0.8f, 0.0f);
    // A world just come into is not seen until all of it has been drawn once and it runs evenly
    if (m_settling > 0.0f && m_screen == Screen::Playing && m_joinVeil >= 0.0f)
    {
        constexpr int kEven = 12;
        m_settling = std::max(m_settling - m_lastFrameSeconds, 0.0f);
        m_evenFrames = m_lastFrameSeconds < 0.045f ? m_evenFrames + 1 : 0;
        // The bar runs to its end only once there is nothing left to wait for
        m_worldEven = m_worldEven || m_evenFrames >= kEven || m_settling < 0.8f;
        if (m_app->RunLoading(m_lastFrameSeconds, m_worldEven) && m_worldEven)
        {
            m_settling = 0.0f;
        }
    }
    // Nor heard: everything already going there would start at once
    m_app->GetAudio().SetHush(m_joinVeil < 0.0f || m_settling > 0.0f ? 0.0f : 1.0f - std::min(m_joinVeil, 1.0f));
    // Nobody's body
    const auto inShuttle = [&](const glm::vec3& at)
    { return (m_facility.Shuttle().Built() && m_facility.Shuttle().Within(at, 0.3f)) || (m_ship.Shuttle().Built() && m_ship.Shuttle().Within(at, 0.3f)); };
    const auto hidden = [&](uint8_t id)
    {
        if (!CinematicFilmed() || Seated(id))
        {
            return false;
        }
        // Nor anybody dead
        if (id == LocalPlayerId())
        {
            return m_player.State().alive && !inShuttle(m_player.State().position);
        }
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id == id)
            {
                return remote.alive && !inShuttle(remote.position);
            }
        }
        return true;
    };
    if (const bool mine = hidden(LocalPlayerId()); mine != m_cineHidBodies)
    {
        m_cineHidBodies = mine;
        m_body.SetVisible(m_scene, !mine);
    }
    for (const std::unique_ptr<RemoteAvatar>& avatar : m_avatars)
    {
        if (avatar != nullptr && avatar->built && hidden(avatar->id) != avatar->cineHidden)
        {
            avatar->cineHidden = hidden(avatar->id);
            avatar->body.SetVisible(m_scene, !avatar->cineHidden);
        }
    }
    if (!m_cine.Active())
    {
        m_cineHolds = false;
        // Still settling on its legs
        for (size_t which = 0; which < m_sprung.size(); ++which)
        {
            if (m_sprung[which].Moving() && Sprung(which) != nullptr)
            {
                ShowSprung(which, Sprung(which)->Home(), dt);
            }
        }
        return;
    }
    m_cine.Update(dt, m_scene, *this);
    if (m_cineGoTo.has_value())
    {
        const MapChoice map = *m_cineGoTo;
        m_cineGoTo.reset();
        GoToMap(map);
        m_dockingReturn = false;
        // What is seen of getting there
        if (!m_cineThen.empty())
        {
            const std::string next = m_cineThen;
            m_cineThen.clear();
            if (HasCinematic(next))
            {
                // The shuttle home without anybody is watched, from the ship
                PlayCinematic(next, 0.0f, next == "ship_return_empty");
            }
        }
        if (!m_cine.Active())
        {
            return;
        }
    }
    BlowLiftDust(dt);
    UpdateVehicleLamps();
    {
        AudioEngine& audio = m_app->GetAudio();
        const CinematicSampler sampler = m_cine.Sampler();
        for (size_t i = 0; i < m_cineVoices.size();)
        {
            if (!audio.IsPlaying(m_cineVoices[i].voice))
            {
                m_cineVoices.erase(m_cineVoices.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            glm::vec3 at;
            if (sampler.Where(m_cineVoices[i].at, m_cine.Time(), at))
            {
                audio.SetVoicePosition(m_cineVoices[i].voice, at);
            }
            ++i;
        }
    }
    // Only filmed does it stop the players and the world
    m_cineHolds = m_cineFilm && m_cine.Playing().pausesGameplay;
    if (m_cine.GetState() == CinematicPlayer::State::Finished)
    {
        if (m_cineEditor.IsOpen())
        {
            CinematicEditor::Context context = CinematicEditorContext();
            m_cineEditor.AtEnd(context);
        }
        else
        {
            StopCinematic(true);
            if (!m_cineAfter.empty())
            {
                const std::string next = m_cineAfter;
                m_cineAfter.clear();
                if (HasCinematic(next))
                {
                    PlayCinematic(next, 0.0f, next == "ship_land" || next == "ship_dock" || next == "ship_takeoff" || next == "ship_undock");
                }
            }
        }
    }
}

bool PredationGame::CinematicCamera(glm::mat4& view, glm::vec3& eye, float dt, float gameplayFov)
{
    m_cineFov = 0.0f;
    m_cineFar = 0.0f;
    // Editing, looking round freely
    if (m_cineEditor.IsOpen() && (!m_cineEditor.ThroughCinematic() || !m_cine.Active()))
    {
        const FlyCamera& free = m_cineEditor.View();
        view = free.View();
        eye = free.position;
        m_cineFov = free.fovDegrees;
        m_cineFar = kCinematicFar;
        return true;
    }
    if (CinematicFilmed())
    {
        CameraState picture = m_cine.Picture();
        const CinematicSampler sampler = m_cine.Sampler();
        const float shake = sampler.Shake(m_cine.Time());
        if (shake > 0.0f)
        {
            const glm::vec3 jolt = Shaking(m_cine.Time(), sampler.ShakeSpeed(m_cine.Time())) * shake;
            // Only a jolt of where the camera is, never a turn
            picture.position += picture.rotation * (jolt * 0.035f);
        }
        view = ViewOf(picture);
        eye = picture.position;
        m_cineFov = picture.fov;
        m_cineFar = kCinematicFar;
        return true;
    }
    // Eyes somewhere else altogether
    if (m_cineHandBack > 0.0f && glm::distance(m_cineHandBackFrom.position, CameraOf(view, gameplayFov).position) > 40.0f)
    {
        m_cineHandBack = 0.0f;
    }
    if (m_cineHandBack > 0.0f)
    {
        // From the last picture back to the player's eyes
        m_cineHandBack = std::max(m_cineHandBack - dt, 0.0f);
        Ease ease;
        const float t = ease.Apply(1.0f - m_cineHandBack / std::max(m_cineHandBackTotal, 1.0e-3f));
        const CameraState blended = LerpCamera(m_cineHandBackFrom, CameraOf(view, gameplayFov), t);
        view = ViewOf(blended);
        eye = blended.position;
        m_cineFov = blended.fov;
        m_cineFar = m_cineHandBack > 0.0f ? kCinematicFar : 0.0f;
        return true;
    }
    return false;
}

// What happens in one

namespace
{
// The vehicles a cinematic can bind to by name
VehicleProp* Bound(const std::string& bind, SiteMap& site, MissionProps& props, ShipMap& ship)
{
    if (bind == "ship_shuttle")
    {
        return ship.Shuttle().Built() ? &ship.Shuttle() : nullptr;
    }
    if (bind == "ship_bay_doors")
    {
        return ship.BayDoors().Built() ? &ship.BayDoors() : nullptr;
    }
    if (bind == "ship_hull")
    {
        return ship.Hull().Built() ? &ship.Hull() : nullptr;
    }
    if (bind == "ship_stage")
    {
        return ship.StageHull().Built() ? &ship.StageHull() : nullptr;
    }
    if (bind == "site_shuttle")
    {
        return site.Shuttle().Built() ? &site.Shuttle() : nullptr;
    }
    return nullptr;
}

} // namespace

bool PredationGame::CineFindBound(const std::string& bind, CinePose& where)
{
    const VehicleProp* vehicle = Bound(bind, m_facility, m_missionProps, m_ship);
    if (vehicle == nullptr)
    {
        return false;
    }
    where = vehicle->Home();
    return true;
}

void PredationGame::CineMoveBound(const std::string& bind, const CinePose& pose)
{
    if (VehicleProp* vehicle = Bound(bind, m_facility, m_missionProps, m_ship))
    {
        const int which = bind == "site_shuttle" ? 0 : bind == "ship_shuttle" ? 1 : bind == "ship_stage" ? 2 : -1;
        float dt = 0.0f;
        if (which >= 0)
        {
            // Wound on or back, it is not bounced about by it
            float& last = m_sprungAt[static_cast<size_t>(which)];
            dt = m_cine.Time() - last;
            dt = dt > 0.0f && dt < 0.5f ? dt : 0.0f;
            last = m_cine.Time();
        }
        // Coming in to a site, on the heading it dived on (DiveApproach)
        if (bind == "site_shuttle" && m_cine.Active() && m_cine.Playing().name.starts_with("surface_insertion") && m_diveApproach != 0.0f && m_facility.Built())
        {
            const glm::vec3 pad = m_facility.Plan().ShuttleBase();
            const glm::quat turn = DiveApproach(m_cine.Time());
            ShowSprung(0, {pad + turn * (pose.position - pad), glm::normalize(turn * pose.rotation)}, dt);
            return;
        }
        if (which >= 0)
        {
            ShowSprung(static_cast<size_t>(which), pose, dt);
            return;
        }
        vehicle->Show(m_scene, pose);
    }
}

void PredationGame::CinePoseBound(const std::string& bind, const std::string& clip, float clipTime)
{
    if (VehicleProp* vehicle = Bound(bind, m_facility, m_missionProps, m_ship))
    {
        vehicle->ShowClip(m_scene, clip, clipTime);
    }
}

void PredationGame::CineSound(const SoundEvent& sound, const glm::vec3* at)
{
    if (at != nullptr && !sound.music)
    {
        // Kept at what made it while it sounds (UpdateCinematic)
        if (const VoiceId voice = PlayNamed(sound.sound, *at, sound.volume, 1.0f, true); voice != kInvalidVoice && !sound.at.empty())
        {
            m_cineVoices.push_back({voice, sound.at});
        }
    }
    else
    {
        PlayNamed(sound.sound, m_renderEye, sound.volume, 1.0f, false);
    }
}

void PredationGame::CineMarker(const pred::Marker& marker)
{
    PRED_LOG_INFO(Gameplay, "Cinematic marker '{}'{}", marker.name, marker.value.empty() ? "" : " " + marker.value);
    if (m_cineEditor.IsOpen() && marker.name != "say")
    {
        return;
    }
    if (marker.name == "hold")
    {
        m_cineHolds = m_cineFilm;
    }
    else if (marker.name == "release")
    {
        m_cineHolds = false;
    }
    else if (marker.name == "say")
    {
        if (m_campaignOpen && marker.value == "orbit")
        {
            return;
        }
        Say(marker.value == "arrival" && !m_missionPlan.mapGiven ? "arrival_no_map" : marker.value);
    }
    else if (marker.name == "go_to_ship")
    {
        // Everybody back aboard, for the debrief
        m_missionOverFor = 0.0f;
        if (IsAuthority() && m_screen == Screen::Playing && m_map == MapChoice::Facility)
        {
            // The ones who made it aboard come back in the shuttle
            m_cineGoTo = MapChoice::Ship;
            m_cineThen = SiteFlight("ship_docking");
            m_dockingReturn = true;
        }
    }
    else if (marker.name == "lost_to_ship")
    {
        // Everybody lost down there (site_lost)
        if (IsAuthority() && m_screen == Screen::Playing && m_map == MapChoice::Facility)
        {
            m_cineGoTo = MapChoice::Ship;
            m_cineThen = HasCinematic("ship_return_empty") ? "ship_return_empty" : std::string();
        }
    }
    else if (marker.name == "docked")
    {
        // Back aboard
        m_missionOverFor = 0.0f;
        m_missionDocked = true;
        m_shipReady = false;
    }
    else if (marker.name == "bay")
    {
        // The shuttle bay sealed and pumped (ShipMap::SealBay)
        const std::string what = marker.value.substr(0, marker.value.find(' '));
        const size_t space = marker.value.find(' ');
        const float seconds = space != std::string::npos ? std::strtof(marker.value.c_str() + space + 1, nullptr) : 5.0f;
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
    }
    else if (marker.name == "gear")
    {
        m_stageGear = marker.value == "down";
    }
    else if (marker.name == "stair")
    {
        // Its boarding stair, in or out
        m_stageStair = marker.value == "down";
    }
    else if (marker.name == "hangar")
    {
        // A gate of the station's hangar: "stern" or "bow", and "open", "shut" or "ajar" for open already
        PortGate(marker.value);
    }
    else if (marker.name == "way_in")
    {
        m_wayInShown = true;
    }
    else if (marker.name == "arrive")
    {
        // The burn is over
        if (!m_campaignOpen)
        {
            ArriveOverSite();
        }
    }
    else if (marker.name == "go_to_site")
    {
        // The shuttle has dropped out of the hangar
        m_shipReady = false;
        if (IsAuthority() && m_screen == Screen::Playing && m_map == MapChoice::Ship)
        {
            m_cineGoTo = MapChoice::Facility;
            m_arriveFlying = true;
        }
    }
}

void PredationGame::UpdatePlasma(float dt)
{
    // The heat of going into the air
    float heat = m_cine.Active() ? m_cine.Sampler().Heat(m_cine.Time()) : 0.0f;
    const StarSystem* system = CurrentSystem();
    const Body* world = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    heat *= world != nullptr ? std::clamp((world->air - 0.015f) * 6.0f, 0.0f, 1.0f) : 1.0f;
    VehicleProp& shuttle = m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle();
    const Transform* riser = heat > 0.001f && shuttle.Built() ? m_scene.GetTransform(shuttle.Part("seat_riser")) : nullptr;
    m_plasmaClock += dt;
    m_plasmaFlying = glm::vec3(0.0f);
    if (riser != nullptr)
    {
        const glm::vec3 root = riser->position - riser->rotation * glm::vec3(0.0f, 0.875f, -3.3f);
        m_plasmaGlowAt = root + riser->rotation * glm::vec3(0.0f, 1.7f, -5.0f); // Behind the windscreen, inside
        // The way it flies
        m_plasmaFlying = riser->rotation * glm::normalize(glm::vec3(0.0f, -0.35f, -1.0f));
        m_plasmaHeat = heat;
    }
    else
    {
        m_plasmaHeat = 0.0f;
    }
}

void PredationGame::BlowLiftDust(float dt)
{
    // Dust driven out along the ground from under each jet, more the lower she is
    constexpr float kEvery = 0.05f;
    constexpr float kReach = 22.0f;
    if (!GroundCinematic() || m_groundStation || m_cineLift < 0.3f)
    {
        return;
    }
    m_liftDustIn = std::min(m_liftDustIn + dt, 0.25f);
    if (m_liftDustIn < kEvery)
    {
        return;
    }
    const std::vector<glm::vec3> jets = m_ship.LiftJets(m_scene);
    // The pad's, and not a ray down to it: the ship's own rooms stand on it all the while
    const float ground = ShipMap::ToWorld({0.0f, KestrelStation::kSlabTop, 0.0f}).y;
    ParticleLook haze = Particles::PadGrit({0.33f, 0.32f, 0.3f});
    for (; m_liftDustIn >= kEvery; m_liftDustIn -= kEvery)
    {
        for (const glm::vec3& jet : jets)
        {
            const float near = 1.0f - std::clamp((jet.y - ground) / kReach, 0.0f, 1.0f);
            if (near <= 0.0f)
            {
                continue;
            }
            const float angle = 2.399963f * static_cast<float>(m_liftDust++);
            const glm::vec3 out{std::cos(angle), 0.05f, std::sin(angle)};
            haze.alpha = 0.42f * near * std::min(m_cineLift * 1.4f, 1.0f);
            haze.speed = 6.0f + 9.0f * near;
            haze.size = 0.9f;
            haze.endSize = 4.2f;
            haze.firstFrame = 0.35f; // Past its lumps
            m_particles.Emit(glm::vec3(jet.x, ground + 0.3f, jet.z) + glm::vec3(out.x, 0.0f, out.z) * 0.6f, glm::normalize(out), 1, haze, ground + 0.01f);
        }
    }
}

void PredationGame::CineParticle(const ParticleEvent& particle, const glm::vec3& at)
{
    // By the kind of effect
    const bool exhaust = particle.effect.find("exhaust") != std::string::npos || particle.effect.find("thrust") != std::string::npos;
    const int bursts = std::max(1, static_cast<int>(particle.duration * 4.0f));
    if (particle.effect.find("dust") != std::string::npos)
    {
        constexpr float kReach = 20.0f;
        const RayHit ground = m_app->GetPhysics().RayCastStatic(at, {0.0f, -1.0f, 0.0f}, kReach);
        if (!ground)
        {
            return;
        }
        const float near = 1.0f - std::clamp((at.y - ground.position.y) / kReach, 0.0f, 1.0f);
        const int each = static_cast<int>(std::round(2.0f * near * static_cast<float>(bursts)));
        ParticleLook grit = Particles::PadGrit({0.33f, 0.32f, 0.3f});
        for (int k = 0; k < 8 && each > 0; ++k)
        {
            const float angle = glm::two_pi<float>() * (static_cast<float>(k) + 0.5f) / 8.0f;
            const glm::vec3 out{std::cos(angle), 0.12f, std::sin(angle)};
            Burst(ground.position + glm::vec3(0.0f, 0.12f, 0.0f) + glm::vec3(out.x, 0.0f, out.z) * 0.8f, glm::normalize(out), each, grit);
        }
        return;
    }
    if (exhaust)
    {
        ParticleLook look = Particles::Exhaust();
        Burst(at, {0.0f, -1.0f, 0.0f}, 8 * bursts, look);
    }
    else
    {
        ParticleLook look = Particles::SnowSpray();
        Burst(at, {0.0f, 1.0f, 0.0f}, 14 * bursts, look);
    }
}

void PredationGame::Burst(const glm::vec3& at, const glm::vec3& direction, int count, const ParticleLook& look)
{
    float floor = -1.0e9f;
    if (const RayHit ground = m_app->GetPhysics().RayCastStatic(at + glm::vec3(0.0f, 0.2f, 0.0f), {0.0f, -1.0f, 0.0f}, 30.0f))
    {
        floor = ground.position.y + 0.005f;
    }
    m_particles.Emit(at, direction, count, look, floor);
}

void PredationGame::CineLight(const std::string& light, float intensity)
{
    // The ship's engines, burning
    if (light == "ship_engines")
    {
        m_ship.SetEngines(m_scene, intensity);
    }
    else if (light == "ship_lift")
    {
        m_ship.SetLift(m_scene, intensity);
        m_cineLift = intensity;
    }
}

// Over the picture

void PredationGame::DrawCinematicOverlay()
{
    // Over the picture and the HUD, under the developer's windows
    OverlayLayer layer("##cinematic");
    if (m_cineFadeIn > 0.0f && !m_cine.Active())
    {
        const ImGuiViewport* view = ImGui::GetMainViewport();
        layer.Draw()->AddRectFilled(view->Pos, {view->Pos.x + view->Size.x, view->Pos.y + view->Size.y},
                                                       IM_COL32(0, 0, 0, static_cast<int>(255 * m_cineFadeIn)));
    }
    if (m_loadingPreview >= 0.0f)
    {
        m_app->PaintLoading(layer.Draw(), "Shaping the ground", m_loadingPreview);
    }
    else if (m_settling > 0.0f && m_screen == Screen::Playing)
    {
        m_app->PaintLoading(layer.Draw());
    }
    else if (m_joinVeil != 0.0f)
    {
        if (m_joinVeil < 0.0f)
        {
            m_app->RunLoading(m_lastFrameSeconds, false);
            m_app->PaintLoading(layer.Draw(), "Joining the crew");
        }
        else
        {
            const ImGuiViewport* view = ImGui::GetMainViewport();
            layer.Draw()->AddRectFilled(view->Pos, {view->Pos.x + view->Size.x, view->Pos.y + view->Size.y}, IM_COL32(0, 0, 0, static_cast<int>(255 * std::min(m_joinVeil, 1.0f))));
        }
    }
    // A place's card (ShowPlaceCard)
    if (!m_placeCard.empty() && m_screen == Screen::Playing)
    {
        constexpr float kShown = 6.6f;
        constexpr float kTyped = 28.0f;
        m_placeCardAge += ImGui::GetIO().DeltaTime;
        if (m_placeCardAge >= kShown)
        {
            m_placeCard.clear();
        }
        else if (m_placeCardAge > 0.0f)
        {
            const ImGuiViewport* view = ImGui::GetMainViewport();
            std::vector<std::string> shown;
            float typed = m_placeCardAge * kTyped;
            for (const std::string& line : m_placeCard)
            {
                shown.push_back(line.substr(0, std::min(line.size(), static_cast<size_t>(std::max(typed, 0.0f) + 1.0e-3f))));
                typed -= static_cast<float>(line.size()) + 6.0f;
            }
            TitleCard(layer.Draw(), view->Pos, {view->Pos.x + view->Size.x, view->Pos.y + view->Size.y}, 1.0f, m_placeCard, shown,
                      std::clamp((kShown - m_placeCardAge) / 0.8f, 0.0f, 1.0f), m_placeCardAge);
        }
    }
    if (!m_cine.Active() || m_screen != Screen::Playing)
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImVec2 min = viewport->Pos;
    ImVec2 max{viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y};
    glm::vec2 previewMin;
    glm::vec2 previewMax;
    if (m_cineEditor.Preview(previewMin, previewMax))
    {
        min = {previewMin.x, previewMin.y};
        max = {previewMax.x, previewMax.y};
    }
    const float scale = (max.x - min.x) / std::max(viewport->Size.x, 1.0f);
    if (m_cineEditor.IsOpen() && !m_cineEditor.ThroughCinematic())
    {
        layer.Draw()->AddText({min.x + 10.0f, min.y + 8.0f}, IM_COL32(255, 210, 120, 255), "FREE CAMERA  (C: through the cinematic's)");
        return;
    }
    ImDrawList* draw = m_cineEditor.IsOpen() ? ImGui::GetBackgroundDrawList() : layer.Draw();
    const CinematicSampler sampler = m_cine.Sampler();
    const float time = m_cine.Time();

    // Words: a title card typed out low on the left like a terminal's
    for (const TextItem& item : m_cine.Playing().texts)
    {
        if (time < item.time || time > item.time + item.duration)
        {
            continue;
        }
        const float left = item.time + item.duration - time;
        const float alpha = std::clamp(left / 0.8f, 0.0f, 1.0f);
        if (item.style == "caption")
        {
            std::string text;
            for (size_t i = 0; i < item.lines.size(); ++i)
            {
                text += (i > 0 ? "\n" : "") + sampler.Text(item, i, time);
            }
            const float fontSize = ImGui::GetFontSize() * scale;
            const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str());
            const ImVec2 at{(min.x + max.x - size.x) * 0.5f, max.y - size.y - 36.0f * scale};
            draw->AddText(ImGui::GetFont(), fontSize, at, IM_COL32(230, 232, 236, static_cast<int>(255 * alpha)), text.c_str());
            continue;
        }
        std::vector<std::string> full;
        std::vector<std::string> shown;
        for (size_t i = 0; i < item.lines.size(); ++i)
        {
            full.push_back(sampler.Fill(item.lines[i]));
            shown.push_back(sampler.Text(item, i, time));
        }
        TitleCard(draw, min, max, scale, full, shown, alpha, time);
    }

    // Black over all of it last
    const float fade = m_cineFilm ? sampler.Fade(time) : 0.0f;
    if (fade > 0.001f)
    {
        draw->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(255 * fade)));
    }
}

void PredationGame::DrawCinematicDebug()
{
    if (!m_cineDebug)
    {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(12.0f, 120.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(420.0f, 460.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Cinematic", &m_cineDebug))
    {
        ImGui::End();
        return;
    }
    if (!m_cine.Active())
    {
        ImGui::TextDisabled("None playing.%s", m_cineHandBack > 0.0f ? " Handing the picture back." : "");
        ImGui::TextDisabled("%zu in Assets/Cinematics", m_cinematics.size());
        for (const auto& [name, cinematic] : m_cinematics)
        {
            if (ImGui::SmallButton(("Play##" + name).c_str()))
            {
                PlayCinematic(name, 0.0f, true);
            }
            ImGui::SameLine();
            ImGui::Text("%s  (%.1f s)", name.c_str(), cinematic.duration);
        }
        ImGui::End();
        return;
    }
    const Cinematic& cinematic = m_cine.Playing();
    static const char* const kStates[] = {"stopped", "playing", "paused", "finished"};
    ImGui::Text("%s -- %s", cinematic.name.c_str(), kStates[static_cast<int>(m_cine.GetState())]);
    float time = m_cine.Time();
    if (ImGui::SliderFloat("time", &time, 0.0f, cinematic.duration, "%.2f s"))
    {
        m_cine.Seek(time, m_scene, *this);
    }
    std::string shot;
    float blend = 1.0f;
    const CameraState picture = m_cine.Picture(&shot, &blend);
    ImGui::Text("shot %s%s", shot.c_str(), blend < 1.0f ? (" (blending " + std::to_string(static_cast<int>(blend * 100.0f)) + "%)").c_str() : "");
    const glm::vec3 degrees = DegreesFromTurn(picture.rotation);
    ImGui::Text("camera %.1f %.1f %.1f  turn %.0f %.0f %.0f  fov %.0f", picture.position.x, picture.position.y, picture.position.z, degrees.x, degrees.y,
                degrees.z, picture.fov);
    const CinematicSampler sampler = m_cine.Sampler();
    ImGui::Text("shake %.2f  fade %.2f  heat %.2f  holds %s", sampler.Shake(time), sampler.Fade(time), sampler.Heat(time), m_cineHolds ? "yes" : "no");
    if (ImGui::CollapsingHeader("Actors", ImGuiTreeNodeFlags_DefaultOpen))
    {
        for (const ActorDef& actor : cinematic.actors)
        {
            const CinePose pose = sampler.Actor(actor.name, time);
            ImGui::Text("%s (%s)  %.1f %.1f %.1f", actor.name.c_str(), actor.bind.empty() ? actor.model.c_str() : ("bound " + actor.bind).c_str(),
                        pose.position.x, pose.position.y, pose.position.z);
        }
    }
    if (ImGui::CollapsingHeader("Tracks"))
    {
        ImGui::Text("%zu camera(s), %zu shot(s), %zu actor track(s), %zu path(s)", cinematic.cameras.size(), cinematic.shots.size(),
                    cinematic.actorTracks.size(), cinematic.paths.size());
        ImGui::Text("%zu sound(s), %zu marker(s), %zu text(s), %zu clip(s), %zu particle(s)", cinematic.sounds.size(), cinematic.markers.size(),
                    cinematic.texts.size(), cinematic.clips.size(), cinematic.particles.size());
    }
    if (ImGui::CollapsingHeader("Coming", ImGuiTreeNodeFlags_DefaultOpen))
    {
        int shown = 0;
        for (const CinematicHappening& happening : HappeningsBetween(cinematic, time, cinematic.duration))
        {
            if (shown++ >= 8)
            {
                break;
            }
            const char* kinds[] = {"marker", "sound", "clip", "particles", "text"};
            ImGui::TextDisabled("%6.2f  %s", happening.time, kinds[static_cast<int>(happening.kind)]);
        }
    }
    if (ImGui::CollapsingHeader("Happened", ImGuiTreeNodeFlags_DefaultOpen))
    {
        const auto& history = m_cine.History();
        for (size_t i = history.size() > 10 ? history.size() - 10 : 0; i < history.size(); ++i)
        {
            ImGui::TextDisabled("%6.2f  %s", history[i].first, history[i].second.c_str());
        }
    }
    if (ImGui::CollapsingHeader("Anchors"))
    {
        for (const auto& [name, pose] : m_cine.Bindings().anchors)
        {
            ImGui::TextDisabled("%s  %.1f %.1f %.1f", name.c_str(), pose.position.x, pose.position.y, pose.position.z);
        }
    }
    ImGui::End();
}

void PredationGame::DrawCinematicPaths(DebugDraw& draw)
{
    const bool editing = m_cineEditor.IsOpen() && !m_cineEditor.ThroughCinematic();
    if ((!m_cineDebug && !editing) || !m_cine.Active())
    {
        return;
    }
    const Cinematic& cinematic = m_cine.Playing();
    const CinematicSampler sampler = m_cine.Sampler();
    const float step = std::max(cinematic.duration / 160.0f, 0.05f);
    // Every camera's path, and where it is now
    std::string shot;
    m_cine.Picture(&shot);
    const std::string selected = m_cineEditor.IsOpen() ? m_cineEditor.SelectedCamera(cinematic) : std::string();
    for (const CameraTrack& camera : cinematic.cameras)
    {
        const bool picked = camera.name == selected;
        const uint32_t colour = picked ? Color::kWhite : camera.name == shot ? Color::kYellow : Color::kGrey;
        glm::vec3 last = sampler.Camera(camera, 0.0f).position;
        for (float t = step; t <= cinematic.duration; t += step)
        {
            const glm::vec3 now = sampler.Camera(camera, t).position;
            draw.Line(last, now, colour);
            last = now;
        }
        const CameraState state = sampler.Camera(camera, m_cine.Time());
        draw.Sphere(state.position, 0.4f, colour);
        draw.Line(state.position, state.position + state.rotation * glm::vec3(0.0f, 0.0f, -3.0f), colour);
        if (picked)
        {
            for (const CameraKey& key : camera.keys)
            {
                draw.Sphere(sampler.Camera(camera, key.time).position, 0.25f, Color::kYellow);
            }
            // What it sees, four metres out, at the picture's shape
            const float half = std::tan(glm::radians(state.fov) * 0.5f) * 4.0f;
            const float aspect = static_cast<float>(std::max<int>(m_app->GetRenderer().Width(), 1)) /
                                 static_cast<float>(std::max<int>(m_app->GetRenderer().Height(), 1));
            glm::vec3 corners[4];
            for (int i = 0; i < 4; ++i)
            {
                const glm::vec3 local{(i == 0 || i == 3 ? -half : half), (i < 2 ? half : -half) / aspect, -4.0f};
                corners[i] = state.position + state.rotation * local;
                draw.Line(state.position, corners[i], Color::kWhite);
            }
            for (int i = 0; i < 4; ++i)
            {
                draw.Line(corners[i], corners[(i + 1) % 4], Color::kWhite);
            }
        }
    }
    // Every actor's, and the paths the game supplied
    for (const ActorDef& actor : cinematic.actors)
    {
        glm::vec3 last = sampler.Actor(actor.name, 0.0f).position;
        for (float t = step; t <= cinematic.duration; t += step)
        {
            const glm::vec3 now = sampler.Actor(actor.name, t).position;
            draw.Line(last, now, Color::kCyan);
            last = now;
        }
    }
    for (const auto& [name, path] : m_cine.Bindings().paths)
    {
        for (size_t i = 1; i < path.size(); ++i)
        {
            draw.Line(path[i - 1] + glm::vec3(0.0f, 0.2f, 0.0f), path[i] + glm::vec3(0.0f, 0.2f, 0.0f), Color::kMagenta);
        }
    }
    for (const auto& [name, pose] : m_cine.Bindings().anchors)
    {
        draw.Line(pose.position, pose.position + glm::vec3(0.0f, 2.0f, 0.0f), Color::kGreen);
        draw.Line(pose.position + glm::vec3(0.0f, 2.0f, 0.0f), pose.position + glm::vec3(0.0f, 2.0f, 0.0f) + pose.rotation * glm::vec3(0.0f, 0.0f, -1.5f),
                  Color::kGreen);
    }
}

// The editor

void PredationGame::PlayForEditing(const Cinematic& cinematic, float from)
{
    ParkVehicles();
    m_cineFilm = true;
    m_cine.Play(cinematic, CinematicBindingsNow(), m_scene, m_app->GetMeshes(), *this, from);
    m_cineHandBack = 0.0f;
    UpdateVehicleLamps();
}

CinematicEditor::Context PredationGame::CinematicEditorContext()
{
    CinematicEditor::Context context;
    context.player = &m_cine;
    context.scene = &m_scene;
    context.host = this;
    context.library = &m_cinematics;
    context.folder = Paths::AssetsRoot() / "Cinematics";
    for (const auto& [name, variants] : m_soundBank)
    {
        context.sounds.push_back(name);
    }
    context.replay = [this](const Cinematic& cinematic, float from) { PlayForEditing(cinematic, from); };
    context.hear = [this](const std::string& sound) { PlayNamed(sound, m_renderEye, 1.0f, 1.0f, false); };
    context.pick = [this](glm::vec3& at)
    {
        const FlyCamera& view = m_cineEditor.View();
        const RayHit hit = m_app->GetPhysics().RayCastStatic(view.position, view.Forward(), 1000.0f);
        if (hit)
        {
            at = hit.position;
        }
        return hit.hit;
    };
    context.clipsOf = [this](const std::string& actor)
    {
        std::vector<std::string> names;
        const ActorDef* def = m_cine.Playing().FindActor(actor);
        if (def == nullptr)
        {
            return names;
        }
        const ModelAsset* model = nullptr;
        if (const VehicleProp* vehicle = Bound(def->bind, m_facility, m_missionProps, m_ship))
        {
            model = vehicle->Model();
        }
        else if (!def->model.empty())
        {
            // Read once, then remembered
            const auto known = m_cineClipNames.find(def->model);
            if (known != m_cineClipNames.end())
            {
                return known->second;
            }
            ModelAsset loaded;
            if (loaded.LoadFromFile(ModelPath(def->model)))
            {
                for (const AnimationClip& clip : loaded.clips)
                {
                    names.push_back(clip.name);
                }
            }
            m_cineClipNames[def->model] = names;
            return names;
        }
        if (model != nullptr)
        {
            for (const AnimationClip& clip : model->clips)
            {
                names.push_back(clip.name);
            }
        }
        return names;
    };
    return context;
}

void PredationGame::OpenCinematicEditor(const std::string& name)
{
    if (m_screen != Screen::Playing)
    {
        m_app->GetConsole().PrintError("The cinematic editor works in the world: be somewhere first.");
        return;
    }
    const std::string which = !name.empty() ? name : m_cine.Active() ? m_cine.Playing().name : std::string();
    if (!which.empty())
    {
        const auto found = m_cinematics.find(which);
        if (found == m_cinematics.end())
        {
            m_app->GetConsole().PrintError("No cinematic called '" + which + "' (cine_list says which there are).");
            return;
        }
        const float from = m_cine.Active() && m_cine.Playing().name == which ? m_cine.Time() : 0.0f;
        PlayForEditing(found->second, from);
        m_cine.SetPaused(true);
    }
    FlyCamera& view = m_cineEditor.View();
    view.position = m_renderEye;
    view.yaw = m_lookYaw;
    view.pitch = m_lookPitch;
    view.fovDegrees = 60.0f;
    m_cineEditor.Open();
    m_cineEditorLooking = false;
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
}

void PredationGame::CloseCinematicEditor()
{
    if (!m_cineEditor.IsOpen())
    {
        return;
    }
    if (m_cineEditor.Unsaved())
    {
        m_app->GetConsole().Print("Cinematic editor closed with changes not saved: they are gone.");
    }
    m_cineEditor.Close();
    m_cineEditorLooking = false;
    StopCinematic(false);
    m_wantMouseCaptured = true;
    UpdateMouseCapture();
}

void PredationGame::UpdateCinematicEditor(float dt)
{
    if (!m_cineEditor.IsOpen())
    {
        return;
    }
    if (m_screen != Screen::Playing)
    {
        m_cineEditor.Close();
        return;
    }
    Input& input = m_app->GetInput();
    const ImGuiIO& io = ImGui::GetIO();
    if (!m_app->IsConsoleOpen() && !io.WantTextInput && !m_cineEditorLooking && input.WasActionPressed("quit_capture") && m_cineEditor.MayClose())
    {
        CloseCinematicEditor();
        return;
    }
    // As in the model editor
    const bool wantLook = input.IsMouseDown(MouseButton::Right) && (m_cineEditorLooking || !m_app->IsUiCapturingMouse());
    if (wantLook != m_cineEditorLooking)
    {
        m_cineEditorLooking = wantLook;
        m_wantMouseCaptured = wantLook;
        UpdateMouseCapture();
        if (wantLook && m_cine.Active())
        {
            m_cineEditor.LookFreely(m_cine.Picture());
        }
    }
    FlyCamera& view = m_cineEditor.View();
    if (m_cineEditorLooking && !m_discardNextMouseDelta)
    {
        const glm::vec2 delta = input.MouseDelta();
        const float sensitivity = glm::radians(view.mouseSensitivity);
        view.yaw += delta.x * sensitivity;
        view.pitch = std::clamp(view.pitch - delta.y * sensitivity, glm::radians(-89.0f), glm::radians(89.0f));
    }
    m_discardNextMouseDelta = false;
    // Flying: WASD, Q and E down and up, Shift faster
    if (!m_cineEditor.ThroughCinematic() && !io.WantTextInput && !io.KeyCtrl)
    {
        const float speed = 12.0f * (io.KeyShift ? 5.0f : 1.0f) * (io.KeyAlt ? 0.2f : 1.0f);
        glm::vec3 move{0.0f};
        move += view.Forward() * ((input.IsActionDown("move_forward") ? 1.0f : 0.0f) - (input.IsActionDown("move_back") ? 1.0f : 0.0f));
        move += view.Right() * ((input.IsActionDown("move_right") ? 1.0f : 0.0f) - (input.IsActionDown("move_left") ? 1.0f : 0.0f));
        move.y += (input.IsActionDown("lean_right") ? 1.0f : 0.0f) - (input.IsActionDown("lean_left") ? 1.0f : 0.0f);
        view.position += move * speed * dt;
    }
}

void PredationGame::DrawCinematicEditor()
{
    if (!m_cineEditor.IsOpen())
    {
        return;
    }
    CinematicEditor::Context context = CinematicEditorContext();
    m_cineEditor.Draw(context);
    // Black round the preview, under the windows
    glm::vec2 min;
    glm::vec2 max;
    if (m_cineEditor.Preview(min, max))
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImDrawList* draw = ImGui::GetBackgroundDrawList();
        const ImVec2 a = viewport->Pos;
        const ImVec2 b{viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y};
        const ImU32 black = IM_COL32(8, 9, 11, 255);
        draw->AddRectFilled(a, {b.x, min.y}, black);
        draw->AddRectFilled({a.x, max.y}, b, black);
        draw->AddRectFilled({a.x, min.y}, {min.x, max.y}, black);
        draw->AddRectFilled({max.x, min.y}, {b.x, max.y}, black);
        draw->AddRect({min.x - 1.0f, min.y - 1.0f}, {max.x + 1.0f, max.y + 1.0f}, IM_COL32(70, 74, 82, 255));
    }
}

// Commands

void PredationGame::RegisterCinematicCommands()
{
    Console& console = m_app->GetConsole();
    console.RegisterCommand("cine_list", "List the cinematics in Assets/Cinematics", [this](const std::vector<std::string>&)
                            {
                                for (const auto& [name, cinematic] : m_cinematics)
                                {
                                    char line[160];
                                    std::snprintf(line, sizeof(line), "%s  %.1f s, %zu camera(s), %zu actor(s)", name.c_str(), cinematic.duration,
                                                  cinematic.cameras.size(), cinematic.actors.size());
                                    m_app->GetConsole().Print(line);
                                }
                            });
#if PRED_DEV_TOOLS
    // Nobody playing the game can skip, pause, hurry or start a cinematic
    console.RegisterCommand("cine_play", "Play a cinematic: cine_play <name> [from seconds] [live: as the game plays it]", [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("usage: cine_play <name> [from seconds]");
                                    return;
                                }
                                PlayCinematic(args[1], args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 0.0f, args.size() < 4 || args[3] != "live");
                            });
    console.RegisterCommand("cine_restart", "Play the cinematic playing again from its start", [this](const std::vector<std::string>&)
                            {
                                if (m_cine.Active())
                                {
                                    PlayCinematic(m_cine.Playing().name, 0.0f, m_cineFilm);
                                }
                            });
    console.RegisterCommand("cine_skip", "Skip to the end of the cinematic playing, as if it had played", [this](const std::vector<std::string>&)
                            {
                                if (m_cine.Active())
                                {
                                    // Everything it would have made happen on the way still happens
                                    const float end = m_cine.Playing().duration;
                                    m_cine.SetPaused(false);
                                    m_cine.Update(end - m_cine.Time() + 1.0e-3f, m_scene, *this);
                                    StopCinematic(false);
                                }
                            });
    console.RegisterCommand("cine_seek", "Go to a moment of the cinematic playing: cine_seek <seconds>", [this](const std::vector<std::string>& args)
                            {
                                if (m_cine.Active() && args.size() >= 2)
                                {
                                    m_cine.Seek(std::strtof(args[1].c_str(), nullptr), m_scene, *this);
                                }
                            });
    console.RegisterCommand("cine_pause", "Pause the cinematic playing", [this](const std::vector<std::string>&) { m_cine.SetPaused(true); });
    console.RegisterCommand("cine_resume", "Carry on with the cinematic paused", [this](const std::vector<std::string>&) { m_cine.SetPaused(false); });
    console.RegisterCommand("cine_speed", "Play cinematics faster or slower: cine_speed <times>", [this](const std::vector<std::string>& args)
                            {
                                if (args.size() >= 2)
                                {
                                    m_cine.SetSpeed(std::clamp(std::strtof(args[1].c_str(), nullptr), 0.05f, 8.0f));
                                }
                            });
    console.RegisterCommand("cine_stop", "Stop the cinematic playing, handing the picture back", [this](const std::vector<std::string>&)
                            { StopCinematic(true); });
    console.RegisterCommand("cine_reload", "Read Assets/Cinematics again", [this](const std::vector<std::string>&)
                            {
                                LoadCinematics();
                                m_app->GetConsole().Print(std::to_string(m_cinematics.size()) + " cinematic(s)");
                            });
    console.RegisterCommand("cine_debug", "Show or hide the cinematic panel and paths", [this](const std::vector<std::string>&)
                            { m_cineDebug = !m_cineDebug; });
    console.RegisterCommand("cine_edit", "Open the cinematic editor: cine_edit [name]; again with no name closes it",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_cineEditor.IsOpen() && args.size() < 2)
                                {
                                    CloseCinematicEditor();
                                    return;
                                }
                                OpenCinematicEditor(args.size() >= 2 ? args[1] : std::string());
                            });
#endif
}

} // namespace pred
