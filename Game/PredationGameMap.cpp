// The system map and the ship's travel

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Loading.h"
#include "Engine/Core/Paths.h"
#include "Engine/Core/Log.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/Campaign/PlanetLand.h"
#include "Game/World/Lettering.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Outpost.h"
#include "Game/World/ScreenCanvas.h"

#include <imgui.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace pred
{
namespace
{
constexpr float kTravelSendEvery = 0.1f;

// Colder than this (degrees Celsius), a site's water is ice and its rain falls as snow
constexpr float kFreezes = -2.0f;
// When the shuttle, dropped out of the bay, starts down at the world (ship_launch's clock)
constexpr float kDiveFrom = 11.5f;

// A region's seed as the site builder takes it
uint16_t SiteSeed(uint32_t seed)
{
    const auto folded = static_cast<uint16_t>((seed ^ (seed >> 16)) & 0xFFFFu);
    return folded == 0 ? uint16_t{1} : folded;
}

} // namespace

std::filesystem::path PredationGame::LastLoadingPlace()
{
    return Paths::UserDataDir() / "Cache" / "loading_place.txt";
}

LoadingPlace PredationGame::PlaceToLoad()
{
    LoadingPlace place;
    place.title = "Predation";
    const StarSystem* system = m_campaignOpen ? m_universe.System(m_campaign.system) : nullptr;
    const Body* world = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    if (system == nullptr)
    {
        return place;
    }
    if (world == nullptr)
    {
        place.title = system->name;
        return place;
    }
    place.title = world->name;
    place.look = LookOf(*world);
    place.starColor = system->starColor;
    const bool air = world->air > 0.015f;
    const WeatherDef* weather = air ? m_universeData.Weather(world->weather) : nullptr;
    place.under.emplace_back(m_campaign.travel.underway ? "Under way" : m_campaign.landed ? (world->kind == BodyKind::Station ? "Docked" : "Landed") : world->kind == BodyKind::Station ? "Alongside" : "In orbit");
    place.under.push_back(std::to_string(static_cast<int>(std::round(world->temperature))) + " C, " + (!air ? std::string("no air") : weather != nullptr ? weather->name : std::string("clear")));
    return place;
}

PlanetLook PredationGame::LookOf(const Body& body)
{
    PlanetLook look;
    look.groundA = body.groundA;
    look.groundB = body.groundB;
    look.ocean = body.ocean;
    look.oceanAmount = body.oceanAmount;
    look.ice = body.ice;
    look.clouds = body.clouds;
    look.cloudColor = body.cloudColor;
    look.airColor = body.airColor;
    look.air = body.air;
    // Its air's height against its size
    look.airHeight = body.gas ? 2.2f : std::clamp(1.0f / std::sqrt(std::max(body.radius, 0.05f)), 0.6f, 2.6f);
    look.gas = body.gas;
    look.seed = static_cast<float>(body.seed % 997u) * 0.37f;
    look.rings = body.rings;
    look.ringColor = body.ringColor;
    // Its weather, seen from space as it is felt on the ground
    if (!body.gas && body.air >= 0.015f)
    {
        const std::string& w = body.weather;
        // Open sea between the clouds of a sea world with clear skies
        const float open = body.oceanAmount > 0.8f && body.clouds < 0.3f ? 0.7f : 1.0f;
        const auto more = [&](float clouds, float storms) {
            look.clouds = std::max(look.clouds, clouds * open);
            look.storms = std::max(look.storms, storms);
        };
        if (w == "rain")
        {
            more(0.6f, 0.25f);
        }
        else if (w == "storm")
        {
            more(0.75f, 1.0f);
            look.cloudColor *= 0.88f;
        }
        else if (w == "snow" || w == "heavy_snow" || w == "blizzard")
        {
            more(w == "snow" ? 0.6f : 0.75f, w == "blizzard" ? 0.58f : w == "heavy_snow" ? 0.45f : 0.2f);
        }
        else if (w == "fog")
        {
            more(0.65f, 0.0f);
            look.cloudColor = glm::mix(look.cloudColor, glm::vec3(0.78f, 0.8f, 0.82f), 0.5f);
        }
        else if (w == "dust" || w == "sandstorm")
        {
            more(w == "dust" ? 0.25f : 0.38f, w == "sandstorm" ? 0.55f : 0.2f);
            look.cloudColor = glm::mix(body.groundA, glm::vec3(0.85f, 0.72f, 0.55f), 0.4f);
        }
        else if (w == "ash" || w == "ash_storm")
        {
            more(w == "ash" ? 0.55f : 0.75f, w == "ash_storm" ? 0.85f : 0.3f);
            look.cloudColor = glm::vec3(0.32f, 0.29f, 0.27f);
        }
    }
    return look;
}

PlanetLook PredationGame::LookNow(const Body& body) const
{
    if (!m_debugPlanetWeather.empty() && body.weather != m_debugPlanetWeather)
    {
        Body shown = body;
        shown.weather = m_debugPlanetWeather;
        return LookNow(shown);
    }
    PlanetLook look = LookOf(body);
    const WeatherDef* weather = m_universeData.Weather(body.weather);
    if (body.gas || body.air <= 0.015f || weather == nullptr || Weather::KindOf(weather->particles) == Weather::Kind::None)
    {
        return look;
    }
    const double clock = m_campaign.clock;
    const float begun = FirstDaysClear(clock);
    for (size_t r = 0; r < body.regions.size(); ++r)
    {
        const LandingRegion& region = body.regions[r];
        if (RegionInSpace(body, static_cast<int>(r)))
        {
            continue;
        }
        const uint16_t seed = SiteSeedOf(region);
        const Weather::Kind kind = Weather::KindOf(weather->particles);
        const glm::vec3 pale = glm::mix(look.cloudColor, glm::vec3(0.9f), 0.5f);
        const glm::vec3 colour = kind == Weather::Kind::Dust  ? glm::mix(body.groundA * 1.25f, glm::vec3(0.72f, 0.55f, 0.36f), 0.45f)
                                 : kind == Weather::Kind::Ash ? glm::vec3(0.2f, 0.185f, 0.18f)
                                                              : pale;
        const glm::vec3 over = AreaOnGlobe(region);
        const auto add = [&](const glm::vec3& at, float amount, float wide, bool storm)
        {
            if (amount > 0.02f && look.weatherCount < PlanetLook::kMostWeather)
            {
                look.weather[static_cast<size_t>(look.weatherCount++)] = {glm::vec4(glm::normalize(at), std::min(amount, 1.0f)), glm::vec4(colour * (storm ? 0.88f : 1.0f), wide), storm};
            }
        };
        // The one that is on its way there, from where it is now
        const Weather::Front front = weather->intensity >= 0.15f && begun >= 0.5f ? Weather::FrontAt(seed, clock) : Weather::Front{};
        constexpr float kSeenComing = 1200.0f;
        const float coming = front.due > 0.0f ? 1.0f - glm::smoothstep(kSeenComing * 0.6f, kSeenComing, front.due) : front.strength;
        if (coming > 0.0f)
        {
            const float way = static_cast<float>((seed * 2654435761u) >> 20) / 4096.0f * glm::two_pi<float>();
            const glm::vec3 east = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), over) + glm::vec3(1.0e-4f, 0.0f, 0.0f));
            const glm::vec3 from = east * std::cos(way) + glm::cross(over, east) * std::sin(way);
            const float apart = 0.16f + std::max(front.due, 0.0f) / kSeenComing * 0.55f;
            add(over * std::cos(apart) + from * std::sin(apart), coming, 0.24f, true);
        }
        add(over, 0.85f * glm::smoothstep(0.05f, 0.6f, weather->intensity * Weather::ShowerAt(seed, clock) * begun), 0.13f, false);
    }
    return look;
}

const StarSystem* PredationGame::CurrentSystem()
{
    return m_campaignOpen ? m_universe.System(m_campaign.system) : nullptr;
}

int PredationGame::DriveTier() const
{
    return ShipLevel("travel");
}

int PredationGame::SensorTier() const
{
    return ShipLevel("sensors");
}

bool PredationGame::RegionKnown(const Body& body, int region) const
{
    return region >= 0 && region < static_cast<int>(body.regions.size());
}

bool PredationGame::RegionInSpace(const Body& body, int region) const
{
    if (region < 0 || region >= static_cast<int>(body.regions.size()))
    {
        return false;
    }
    const RegionKindDef* kind = m_universeData.RegionKind(body.regions[static_cast<size_t>(region)].kind);
    return kind != nullptr && kind->space;
}

bool PredationGame::RegionLandable(const Body& body, int region) const
{
    return RegionKnown(body, region) && (body.Landable() || RegionInSpace(body, region));
}

// What is asked of the campaign

void PredationGame::AskCampaign(CampaignAction action, int a, int b, const std::string& text)
{
    if ((action == CampaignAction::BuyModule || action == CampaignAction::FitUpgrade) && !m_refitFrom && ShipLanded())
    {
        m_refitFrom = m_ship.Look();
    }
    if (m_sessionMode == SessionMode::Client)
    {
        CampaignRequest request;
        request.action = static_cast<uint8_t>(action);
        request.a = a;
        request.b = b;
        request.text = text;
        m_client.SendCampaignRequest(request);
        return;
    }
    DoCampaignAction(LocalPlayerId(), action, a, b, text);
}

bool PredationGame::DoCampaignAction(uint8_t player, CampaignAction action, int a, int b, const std::string& text)
{
    // The ship's terminal's
    switch (action)
    {
    case CampaignAction::WearSuit: WearSuit(player, static_cast<uint32_t>(a) | (static_cast<uint64_t>(static_cast<uint32_t>(b)) << 32)); return true;
    case CampaignAction::StandView:
        if (a >= 0 && a < static_cast<int>(m_stands.size()))
        {
            const ShipTerminal::View view = UnpackView(b);
            if (player != LocalPlayerId())
            {
                m_stands[static_cast<size_t>(a)].screen.SetSearch(text, false);
                m_stands[static_cast<size_t>(a)].view = view;
                m_stands[static_cast<size_t>(a)].dirty = true;
            }
            BroadcastStand(static_cast<size_t>(a));
        }
        return true;
    case CampaignAction::TerminalView:
    case CampaignAction::AcceptContract:
    case CampaignAction::GiveUpContract:
    case CampaignAction::SellCargo:
    case CampaignAction::BuyGood:
    case CampaignAction::FitUpgrade:
    case CampaignAction::BuySuit:
    case CampaignAction::BuyGun:
    case CampaignAction::FitGun:
    case CampaignAction::StudySample:
    case CampaignAction::MakeSupply:
    case CampaignAction::TakeShip:
    case CampaignAction::BuyModule:
    case CampaignAction::PaintShip:
    case CampaignAction::InstallModule:
    case CampaignAction::RemoveModule: return DoTerminalAction(player, action, a, b);
    default: break;
    }
    const StarSystem* system = CurrentSystem();
    if (system == nullptr)
    {
        return false;
    }
    switch (action)
    {
    case CampaignAction::SetCourse:
    {
        if (m_map != MapChoice::Ship || m_cine.Active() || system->Find(a) == nullptr)
        {
            return false;
        }
        if (!m_campaign.travel.underway && a == m_campaign.body)
        {
            ChooseLandingRegion(b);
            return true;
        }
        const bool leaving = !m_campaign.travel.underway;
        const bool fromGround = ShipLanded();
        if (const std::string why = leaving ? LeavingBlocked() : std::string(); !why.empty())
        {
            m_app->GetConsole().Print(why + ".");
            PRED_LOG_INFO(Gameplay, "Course refused: {}", why);
            return false;
        }
        if (!Travel::SetCourse(m_campaign, *system, a))
        {
            return false;
        }
        m_campaign.travel.region = b;
        m_shipReady = false;
        m_shipOrbiting = 0;
        PRED_LOG_INFO(Gameplay, "Player {} set a course for {}", player, system->bodies[static_cast<size_t>(a)].name);
        if (leaving)
        {
            PlayLeaving(fromGround);
        }
        CampaignChanged();
        return true;
    }

    case CampaignAction::SetSystemCourse:
    {
        if (m_map != MapChoice::Ship || m_cine.Active())
        {
            return false;
        }
        const uint64_t to = static_cast<uint64_t>(static_cast<uint32_t>(a)) | (static_cast<uint64_t>(static_cast<uint32_t>(b)) << 32);
        const bool leaving = !m_campaign.travel.underway;
        const bool fromGround = ShipLanded();
        if (const std::string why = leaving ? LeavingBlocked() : std::string(); !why.empty())
        {
            m_app->GetConsole().Print(why + ".");
            PRED_LOG_INFO(Gameplay, "Course refused: {}", why);
            return false;
        }
        if (!Travel::SetSystemCourse(m_campaign, m_universe, to, ShipDrive()))
        {
            return false;
        }
        m_shipReady = false;
        m_shipOrbiting = 0;
        PRED_LOG_INFO(Gameplay, "Player {} set a course for {}", player, m_universe.Glance(SystemId::Unpack(to)).name);
        if (leaving)
        {
            PlayLeaving(fromGround);
        }
        CampaignChanged();
        return true;
    }

    case CampaignAction::PlotCourse:
        if (system->Find(a) == nullptr || m_campaign.travel.interstellar)
        {
            return false;
        }
        m_campaign.plan = {true, false, 0, a, b};
        CampaignChanged();
        return true;

    case CampaignAction::PlotSystem:
    {
        const uint64_t to = static_cast<uint64_t>(static_cast<uint32_t>(a)) | (static_cast<uint64_t>(static_cast<uint32_t>(b)) << 32);
        const float distance = glm::length(m_universe.Glance(SystemId::Unpack(to)).position - Travel::GalaxyPosition(m_campaign, m_universe));
        if (m_universe.System(to) == nullptr || to == m_campaign.system || distance > Travel::CrossingRange(DriveTier()))
        {
            return false;
        }
        m_campaign.plan = {true, true, to, -1, -1};
        CampaignChanged();
        return true;
    }

    case CampaignAction::Door:
        // Only on the ground does it open
        if (a != 0 && !ShipLanded())
        {
            return false;
        }
        m_campaign.doorOpen = a != 0;
        CampaignChanged();
        return true;

    case CampaignAction::PlotOnward:
    {
        // A world of the system just plotted for, to fly on to once there
        const StarSystem* to = m_campaign.plan.set && m_campaign.plan.toSystem ? m_universe.System(m_campaign.plan.system) : nullptr;
        if (to == nullptr || to->Find(a) == nullptr)
        {
            return false;
        }
        m_campaign.plan.body = a;
        CampaignChanged();
        return true;
    }

    case CampaignAction::HoldMap:
        // The first at it steers; when they go, whoever came next
        if (a != 0)
        {
            if (std::find(m_mapAt.begin(), m_mapAt.end(), player) == m_mapAt.end())
            {
                m_mapAt.push_back(player);
            }
            m_mapHolder = m_mapAt.front();
            SendMapHolder();
            return true;
        }
        LeaveMap(player);
        return true;

    case CampaignAction::Depart:
    {
        // Off the ground only with everybody aboard
        if (!m_campaign.plan.set || !LeavingBlocked().empty())
        {
            return false;
        }
        const CampaignState::Plan plan = m_campaign.plan;
        m_campaign.plan = {};
        const bool done = plan.toSystem ? DoCampaignAction(player, CampaignAction::SetSystemCourse, static_cast<int>(static_cast<uint32_t>(plan.system & 0xFFFFFFFFu)),
                                                           static_cast<int>(static_cast<uint32_t>(plan.system >> 32)))
                                        : DoCampaignAction(player, CampaignAction::SetCourse, plan.body, plan.region);
        // Across the stars and on to a world there, if one was picked
        if (done && plan.toSystem)
        {
            m_campaign.travel.onward = plan.body;
        }
        if (!done)
        {
            m_campaign.plan = plan;
        }
        CampaignChanged();
        return done;
    }

    case CampaignAction::CancelCourse:
        if (!m_campaign.travel.underway || m_campaign.travel.target < 0)
        {
            return false;
        }
        Travel::SetCourse(m_campaign, *system, -1);
        PRED_LOG_INFO(Gameplay, "Player {} called off the course: coming to a stop", player);
        CampaignChanged();
        return true;

    case CampaignAction::SetRegion:
        if (m_campaign.travel.underway)
        {
            m_campaign.travel.region = a;
            CampaignChanged();
            return true;
        }
        if (m_map != MapChoice::Ship || m_cine.Active())
        {
            return false;
        }
        ChooseLandingRegion(a);
        return true;

    case CampaignAction::None:
        break;
    }
    return false;
}

void PredationGame::LandAtPort(const Body& body, int region)
{
    const bool already = m_campaign.landed;
    if (!already && (m_padRegion != region || PadTaken(body.index, region)))
    {
        m_campaign.pad = OpenPad(CurrentSystem(), body.index, region);
    }
    m_padRegion = -1;
    m_portToLand = -1;
    m_campaign.travel.region = region;
    m_campaign.landed = true;
    m_shipReady = false;
    m_shipOrbiting = 0;
    m_groundBody = body.index;
    m_groundRegion = region;
    m_groundStation = body.kind == BodyKind::Station;
    // Setting down
    const char* film = m_groundStation ? "ship_dock" : "ship_land";
    if (!already && m_map == MapChoice::Ship && HasCinematic(film))
    {
        if (m_cine.Active())
        {
            m_cineAfter = film;
        }
        else
        {
            PlayCinematic(film, 0.0f, true);
        }
    }
    if (!already)
    {
        m_campaign.Learn(m_campaign.system, body.index, CampaignState::kKnownVisited);
        m_campaign.AddLog("region", CampaignState::RegionKey(m_campaign.system, body.index, region),
                          body.regions[static_cast<size_t>(region)].designation, m_groundStation ? "The ship docked." : "The ship set down on " + body.name + ".");
        PRED_LOG_INFO(Gameplay, "{} at {} on {}", m_groundStation ? "Docked" : "Landed", body.regions[static_cast<size_t>(region)].designation, body.name);
    }
    CampaignChanged();
}

void PredationGame::ChooseLandingRegion(int region)
{
    const StarSystem* system = CurrentSystem();
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    if (body == nullptr || m_campaign.travel.underway)
    {
        m_shipReady = false;
        return;
    }
    if (!RegionLandable(*body, region))
    {
        // Nowhere chosen
        region = -1;
    }
    m_portToLand = -1;
    // A hub's field: round the orbit to be over it first, then down
    if (RegionIsPort(*body, region) && !m_campaign.landed && m_map == MapChoice::Ship)
    {
        m_campaign.travel.region = region;
        m_shipReady = false;
        m_shipOrbiting = 0;
        m_portToLand = region;
        m_campaign.pad = OpenPad(system, body->index, region);
        m_padRegion = region;
        const glm::vec3 over = AreaOnGlobe(body->regions[static_cast<size_t>(region)]);
        if (body->kind == BodyKind::Station)
        {
            // Nothing to go round: straight up to it
            Travel::MoveOver(m_campaign, *system, body->index, over, ShipDrive());
            m_campaign.travel.overSeconds = kPortApproach;
        }
        else if (glm::length(m_campaign.travel.overAt) < 0.5f || glm::dot(glm::normalize(m_campaign.travel.overAt), glm::normalize(over)) < 0.9999f)
        {
            Travel::MoveOver(m_campaign, *system, body->index, over, ShipDrive());
            if (m_cine.Active() && m_cine.Playing().name == "ship_arrive")
            {
                m_campaign.travel.overSince += std::max(m_cine.Playing().duration - m_cine.Time(), 0.0f);
            }
        }
        CampaignChanged();
        return;
    }
    if (RegionIsPort(*body, region))
    {
        LandAtPort(*body, region);
        return;
    }
    // Anywhere else the ship stays up, in orbit, and the shuttle goes down
    if (m_campaign.landed && m_map == MapChoice::Ship && !m_cine.Active())
    {
        Travel::Lift(m_campaign);
        PlayLeaving(true);
    }
    Travel::Lift(m_campaign);
    m_campaign.travel.region = region;
    CampaignChanged();
    if (region < 0)
    {
        m_shipReady = false;
        m_shipOrbiting = 0;
        return;
    }
    // The kind of place it is decides what is there (SitePlan::SiteKind)
    const uint16_t seed = SitePlan::SeedFor(SiteSeed(body->regions[static_cast<size_t>(region)].seed), SiteKindOf(body->regions[static_cast<size_t>(region)]));
    // A real place
    const bool tested = !m_siteBiomePreview.empty() || !m_siteTerrainPreview.empty() || !m_siteWaterPreview.empty() || !std::isnan(m_siteTemperaturePreview);
    m_siteBiomePreview.clear();
    m_siteTerrainPreview.clear();
    m_siteWaterPreview.clear();
    m_outpostTest = {};
    m_siteTemperaturePreview = std::numeric_limits<float>::quiet_NaN();
    if (tested)
    {
        SendSiteChoices();
    }
    // Made once the ship is over it, before anybody launches for it (OnUpdate)
    m_siteToBuild = m_facility.Seed() != seed || m_mission.stage == MissionState::Stage::Over || tested ? seed : 0;
    m_shipOrbiting = seed;
    m_shipReady = true;
    // Round the orbit to be over it
    const glm::vec3 over = AreaOnGlobe(body->regions[static_cast<size_t>(region)]);
    if (body->kind == BodyKind::Station)
    {
        // Nothing to go round
        Travel::MoveOver(m_campaign, *system, body->index, over, ShipDrive());
        m_campaign.travel.overSeconds = 0.0f;
    }
    else if (glm::length(m_campaign.travel.overAt) < 0.5f || glm::dot(glm::normalize(m_campaign.travel.overAt), glm::normalize(over)) < 0.9999f)
    {
        Travel::MoveOver(m_campaign, *system, body->index, over, ShipDrive());
        // Not while its coming into orbit is filmed
        if (m_cine.Active() && m_cine.Playing().name == "ship_arrive")
        {
            m_campaign.travel.overSince += std::max(m_cine.Playing().duration - m_cine.Time(), 0.0f);
        }
        CampaignChanged();
    }
    PRED_LOG_INFO(Gameplay, "Going down to {} on {}", body->regions[static_cast<size_t>(region)].designation, body->name);
}

std::string PredationGame::SummaryOf(const Body& body) const
{
    // What is known of it, in a line
    std::string text;
    if (body.kind == BodyKind::Station)
    {
        return body.regions.empty() ? std::string() : RegionRead(body.regions.front());
    }
    const auto add = [&text](const std::string& part)
    {
        if (!part.empty())
        {
            text += (text.empty() ? "" : ", ") + part;
        }
    };
    if (const BiomeDef* biome = m_universeData.Biome(body.biome))
    {
        add(biome->name);
    }
    if (const AtmosphereDef* air = m_universeData.Atmosphere(body.atmosphere))
    {
        add(air->name + " atmosphere");
    }
    if (!body.gas)
    {
        add(std::to_string(static_cast<int>(std::round(body.temperature))) + " C");
    }
    return text.empty() ? std::string("Nothing known") : text + ".";
}

SiteTitle PredationGame::PlaceTitle()
{
    if (const StarSystem* system = CurrentSystem())
    {
        const Body* body = system->Find(m_campaign.travel.underway ? m_campaign.travel.target : m_campaign.body);
        if (body != nullptr)
        {
            SiteTitle title;
            title.planet = body->kind == BodyKind::Station ? WorldName(m_campaign.system, body->index) : body->name;
            // On the site, the one stood on
            const int region = m_map == MapChoice::Facility && m_campaign.region >= 0 ? m_campaign.region
                               : m_campaign.travel.region >= 0                       ? m_campaign.travel.region
                                                                                     : m_campaign.region;
            if (region >= 0 && region < static_cast<int>(body->regions.size()))
            {
                title.site = body->regions[static_cast<size_t>(region)].designation;
            }
            return title;
        }
    }
    return m_siteNames.For(m_facility.Seed());
}

SiteConditions PredationGame::PlaceConditions(float fogEnd)
{
    const StarSystem* system = CurrentSystem();
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    if (body == nullptr)
    {
        return ConditionsFor(m_facility.Seed(), fogEnd);
    }
    // The planet's own
    SiteConditions conditions;
    conditions.temperature = static_cast<int>(std::round(body->temperature));
    const WeatherDef* weather = m_universeData.Weather(body->weather);
    const AtmosphereDef* air = m_universeData.Atmosphere(body->atmosphere);
    const float spread = static_cast<float>(m_facility.Seed() % 101u) / 100.0f;
    conditions.wind = weather != nullptr ? static_cast<int>(std::round(weather->wind.x + (weather->wind.y - weather->wind.x) * spread)) : 0;
    const float seeing = (weather != nullptr ? weather->visibility : 1.0f) * (air != nullptr ? air->visibility : 1.0f);
    // As far as its fog lets them see there (UpdateEnvironment)
    conditions.seen = static_cast<int>(std::round(std::clamp(4500.0f * seeing, 800.0f, 6500.0f) / 100.0f)) * 100;
    // No air: nothing to blow, nothing in the way
    conditions.air = body->air > 0.015f;
    if (!conditions.air)
    {
        conditions.wind = 0;
        conditions.seen = 0;
    }
    return conditions;
}

void PredationGame::ArriveAtBody(bool arriving)
{
    const StarSystem* system = CurrentSystem();
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    if (body == nullptr || !IsAuthority())
    {
        return;
    }
    const bool station = body->kind == BodyKind::Station;
    m_campaign.AddLog("planet", CampaignState::BodyKey(m_campaign.system, body->index), body->name, (station ? "Alongside. " : "In orbit. ") + SummaryOf(*body));
    // Coming into orbit. A station that is docked at is come up to in play and then filmed going into
    // One nobody is at is filmed once it is there to be seen (m_arriveBeside)
    m_arriveBeside = arriving && station && !RegionIsPort(*body, 0);
    if (arriving && !station && m_map == MapChoice::Ship && m_screen == Screen::Playing && !m_campaign.landed && HasCinematic("ship_arrive") && !m_cine.Active())
    {
        PlayCinematic("ship_arrive", 0.0f, true);
    }
    ChooseLandingRegion(station ? 0 : m_campaign.travel.region);
    CampaignChanged();
    PRED_LOG_INFO(Gameplay, "{} {}", station ? "Alongside" : "In orbit of", body->name);
}

// Under way

void PredationGame::UpdateTravel(float dt)
{
    const StarSystem* system = CurrentSystem();
    if (system == nullptr || m_screen != Screen::Playing)
    {
        return;
    }
    // The map, shared with everybody
    UpdateSharedMap(dt);
    if (m_sessionMode == SessionMode::Client)
    {
        if (m_client.TravelsReceived() != m_appliedTravels)
        {
            m_appliedTravels = m_client.TravelsReceived();
            const TravelMessage& travel = m_client.LatestTravel();
            m_campaign.clock = travel.clock;
            m_campaign.system = travel.system;
            m_campaign.travel.underway = travel.underway;
            m_campaign.landed = travel.landed;
            m_campaign.pad = travel.pad;
            m_campaign.travel.target = travel.target;
            m_campaign.travel.position = travel.position;
            m_campaign.travel.velocity = travel.velocity;
            m_campaign.travel.region = travel.region;
            m_campaign.travel.from = travel.from;
            m_campaign.travel.setOut = travel.setOut;
            m_campaign.travel.departWay = travel.departWay;
            m_campaign.travel.orbitOut = travel.orbitOut;
            m_campaign.travel.orbitSince = travel.orbitSince;
            m_campaign.travel.overFrom = travel.overFrom;
            m_campaign.travel.overAt = travel.overAt;
            m_campaign.travel.overVia = travel.overVia;
            m_campaign.travel.overSince = travel.overSince;
            m_campaign.travel.overSeconds = travel.overSeconds;
            m_campaign.body = travel.body;
        }
        else if (m_campaign.travel.underway && !m_campaign.travel.interstellar)
        {
            // Between the host's words, flown the same way here
            Travel::Step(m_campaign, *system, dt, ShipDrive());
        }
    }
    else
    {
        if (m_campaign.travel.interstellar)
        {
            // Between the stars
            if (!CinematicHoldsWorld() && Travel::StepInterstellar(m_campaign, m_universe))
            {
                const StarSystem* arrived = CurrentSystem();
                m_campaign.Learn(m_campaign.system, -1, CampaignState::kKnownVisited);
                if (arrived != nullptr)
                {
                    m_campaign.AddLog("system", CampaignState::BodyKey(m_campaign.system, -1), arrived->name,
                                      "Arrived from across the stars. " + std::to_string(arrived->bodies.size()) + " bodies.");
                    PRED_LOG_INFO(Gameplay, "Arrived in {}", arrived->name);
                }
                CampaignChanged();
                // At the system's edge there is nothing to be shown arriving at
                const int onward = m_campaign.travel.onward;
                m_campaign.travel.onward = -1;
                if (arrived != nullptr && onward >= 0 && arrived->Find(onward) != nullptr)
                {
                    DoCampaignAction(LocalPlayerId(), CampaignAction::SetCourse, onward, -1);
                }
            }
        }
        else if (m_campaign.travel.underway && !CinematicHoldsWorld())
        {
            if (Travel::Step(m_campaign, *system, dt, ShipDrive()))
            {
                CampaignChanged();
                if (m_campaign.body >= 0)
                {
                    ArriveAtBody(true);
                }
                else
                {
                    PRED_LOG_INFO(Gameplay, "The ship has come to rest between the planets");
                }
            }
        }
        if (m_sessionMode == SessionMode::Host)
        {
            m_travelSendIn -= dt;
            if (m_travelSendIn <= 0.0f)
            {
                m_travelSendIn = kTravelSendEvery;
                TravelMessage travel;
                travel.clock = m_campaign.clock;
                travel.system = m_campaign.system;
                travel.underway = m_campaign.travel.underway;
                travel.landed = m_campaign.landed;
                travel.pad = static_cast<uint8_t>(std::clamp(m_campaign.pad, 0, 63));
                travel.target = static_cast<int8_t>(std::clamp(m_campaign.travel.target, -1, 127));
                travel.body = static_cast<int8_t>(std::clamp(m_campaign.body, -1, 127));
                travel.region = static_cast<int8_t>(std::clamp(m_campaign.travel.region, -1, 127));
                travel.position = m_campaign.travel.position;
                travel.velocity = m_campaign.travel.velocity;
                travel.from = static_cast<int8_t>(std::clamp(m_campaign.travel.from, -1, 127));
                travel.setOut = m_campaign.travel.setOut;
                travel.departWay = m_campaign.travel.departWay;
                travel.orbitOut = m_campaign.travel.orbitOut;
                travel.orbitSince = m_campaign.travel.orbitSince;
                travel.overFrom = m_campaign.travel.overFrom;
                travel.overAt = m_campaign.travel.overAt;
                travel.overVia = m_campaign.travel.overVia;
                travel.overSince = m_campaign.travel.overSince;
                travel.overSeconds = m_campaign.travel.overSeconds;
                m_host.SendTravel(travel);
            }
        }
    }
    // The intercom, on every machine alike, from what it sees change
    {
        const bool underway = m_campaign.travel.underway;
        const int target = m_campaign.travel.target;
        if (m_travelSeen)
        {
            if (underway && !m_travelSeenUnderway)
            {
                Say("course_set", 1.0f);
            }
            else if (underway && target != m_travelSeenTarget)
            {
                Say(target >= 0 ? "course_changed" : "course_stopped", 0.3f);
            }
            else if (const Body* reached = !underway && m_travelSeenUnderway && !m_campaign.landed ? system->Find(m_campaign.body) : nullptr)
            {
                // Come into orbit of a world, named in the film of it if there is one
                if (!CinematicFilmed())
                {
                    ShowPlaceCard({reached->name}, 0.6f);
                    if (reached->kind != BodyKind::Station)
                    {
                        Say("orbit", 1.6f);
                    }
                }
            }
        }
        m_travelSeenUnderway = underway;
        m_travelSeenTarget = target;
        m_travelSeen = true;
    }
    LapTimer laps;
    UpdateShipGround();
    laps.Mark("Travel: ground");
    m_ship.UpdateHatch(m_scene, m_app->GetMeshes(), dt, DoorwayBlocked());
    // Her way in heard as it works
    for (const WayIn::Cue& cue : m_ship.TakeWayCues())
    {
        PlayNamed(cue.sound, cue.at, cue.gain, cue.pitch);
    }
    // What the lamps round it can see changes with it
    const bool wayMoving = m_ship.WayInMoving();
    if (wayMoving || m_wayWasMoving)
    {
        m_app->GetSceneRenderer().InvalidateLampShadows(m_ship.HatchControl(1).position, 3.0f);
    }
    m_wayWasMoving = wayMoving;
    m_ship.UpdateFittings(m_scene, m_app->GetMeshes(), dt);
    // Off the ground it is shut, whichever way she left it
    if (IsAuthority() && !m_campaign.landed && m_campaign.doorOpen)
    {
        m_campaign.doorOpen = false;
        CampaignChanged();
    }
    // The hatch's controls, inside and out, on the ground
    for (const Entity control : m_hatchControls)
    {
        if (Interactable* door = m_interactions.Find(control))
        {
            door->enabled = m_map == MapChoice::Ship && !m_cine.Active() && WayInMeets();
            door->verb = m_campaign.doorOpen ? "Close" : "Open";
        }
    }
    for (int which = 0; which < ShipMap::kHatchControls; ++which)
    {
        const bool locked = m_cine.Active() || !WayInMeets();
        LightDoorControl(m_ship.HatchControlPart(which, "fx_door_lamp"), m_ship.HatchControlPart(which, "fx_door_open"),
                         m_ship.HatchControlPart(which, "fx_door_shut"), m_ship.WayInMoving(), locked, !m_campaign.doorOpen);
    }
    if (Interactable* helm = m_interactions.Find(m_helm))
    {
        helm->enabled = m_campaign.plan.set && m_map == MapChoice::Ship && !m_cine.Active();
        helm->verb = m_campaign.travel.underway ? "Change course" : "Set out";
        helm->name = PlanName();
    }
    // The ship as the campaign has it
    ShipHullLook look;
    look.primary = m_campaign.colors.primary;
    look.secondary = m_campaign.colors.secondary;
    look.accent = m_campaign.colors.accent;
    look.pattern = m_campaign.colors.pattern;
    look.drive = std::min(m_campaign.Upgrade("travel"), m_armouryRules.Hull(m_campaign.ship, "travel"));
    look.sensors = std::min(m_campaign.Upgrade("sensors"), m_armouryRules.Hull(m_campaign.ship, "sensors"));
    look.modules = m_campaign.modules;
    laps.Mark("Travel: hatch, fittings");
    // Worked on, she is changed once they are done with her
    const size_t yard = static_cast<size_t>(MissionProps::Device::Shipyard);
    const bool worked = m_device == MissionProps::Device::Shipyard || m_deviceUsers[yard] != 0;
    const bool settled = m_screen == Screen::Playing && !m_cine.Active() && m_shipLookFor > 2.0f;
    m_shipLookFor = m_screen == Screen::Playing && m_map == MapChoice::Ship ? m_shipLookFor + dt : 0.0f;
    if (!worked || !settled)
    {
        m_ship.SetLook(m_scene, m_app->GetMeshes(), look, settled);
    }
    // More thrusters on her, tried where she stands
    if (m_refitFrom && settled && m_device == MissionProps::Device::None && m_ship.Look() == look)
    {
        const auto drives = [](const ShipHullLook& of) { return of.drive + static_cast<int>(std::count(of.modules.begin(), of.modules.end(), "drive")); };
        const bool more = drives(look) > drives(*m_refitFrom);
        m_refitFrom.reset();
        if (more && ShipLanded() && !m_ship.InHangar(m_player.State().position) && !ShipMap::Aboard(m_player.State().position))
        {
            StartCinematic("ship_new_drive", 0.0f, true);
        }
    }
    laps.Mark("Travel: look");
    // The shuttle goes with her, in her own paint
    for (VehicleProp* shuttle : {&m_ship.Shuttle(), &m_facility.Shuttle()})
    {
        if (!worked || !settled)
        {
            shuttle->Repaint(m_scene, Shuttle::kPaint, m_campaign.colors.shuttleHull);
            shuttle->Repaint(m_scene, Shuttle::kTrim, m_campaign.colors.shuttleTrim);
        }
        // Her locker, once it is fitted
        const bool fitted = m_campaign.Upgrade("shuttle") >= 1;
        shuttle->SetPartsHidden(m_scene, "supply_", !fitted);
        shuttle->SetPartsHidden(m_scene, "fx_supply_", !fitted);
        shuttle->SetPartSolid(m_app->GetPhysics(), "solid_supply", fitted);
        if (Interactable* locker = m_interactions.Find(shuttle->Part(Shuttle::kLocker)))
        {
            locker->enabled = fitted && !CinematicFilmed();
        }
    }
    laps.Mark("Travel: shuttles");
    ShowFitting(dt);
    laps.Mark("Travel: slots");
    m_shipTravel = m_campaign.travel.underway ? 1.0f : 0.0f;
    m_shipTravelTotal = m_shipTravel;
}

void PredationGame::ShowFitting(float dt)
{
    // A module just put in a slot, for everybody
    if (m_fitShip != m_campaign.ship || m_fitSeen.size() != m_campaign.modules.size())
    {
        m_fitShip = m_campaign.ship;
        m_fitSeen = m_ship.Look().modules;
        m_fitSeen.resize(m_campaign.modules.size());
        m_fitLeft = 0.0f;
    }
    const std::vector<glm::vec3> slots = ShipMap::SlotPlaces();
    // As she stands
    const std::vector<std::string>& fitted = m_ship.Look().modules;
    for (size_t i = 0; i < m_fitSeen.size() && i < slots.size() && i < fitted.size(); ++i)
    {
        if (m_fitSeen[i] == fitted[i])
        {
            continue;
        }
        m_fitSeen[i] = fitted[i];
        if (m_map == MapChoice::Ship && m_screen == Screen::Playing && ShipLanded())
        {
            const float out = slots[i].x < 0.0f ? -1.0f : 1.0f;
            m_fitAt = ShipMap::ToWorld({slots[i].x + out * 3.2f, slots[i].y - 0.6f, slots[i].z});
            m_fitLeft = m_fitSeen[i].empty() ? 0.0f : 1.5f;
            PlayNamed("World/airlock_cycle", m_fitAt, 0.8f, m_fitSeen[i].empty() ? 1.2f : 0.9f);
        }
    }
    if (m_fitLeft <= 0.0f)
    {
        return;
    }
    const float before = m_fitLeft;
    m_fitLeft -= dt;
    if (std::floor(before * 7.0f) != std::floor(m_fitLeft * 7.0f))
    {
        const glm::vec3 at = m_fitAt + glm::vec3(0.0f, (Random01() - 0.5f) * 1.2f, (Random01() - 0.5f) * 2.4f);
        Burst(at, glm::normalize(glm::vec3(m_fitAt.x < ShipMap::ToWorld({0.0f, 0.0f, 0.0f}).x ? -1.0f : 1.0f, 0.3f, 0.0f)), 14, Particles::Sparks());
        PlayNamed("World/spark", at, 0.6f, 0.8f + 0.3f * Random01(), true);
    }
    if (m_fitLeft <= 0.0f)
    {
        PlayNamed("World/door_slam", m_fitAt, 0.9f, 0.6f);
    }
}

// Space out of the windows

void PredationGame::ClearOutpostInteriors()
{
    StopOutpost();
    if (m_interiorDoorsFrom != SIZE_MAX)
    {
        m_world.RemoveDoorsFrom(m_scene, m_app->GetPhysics(), m_interactions, m_interiorDoorsFrom);
    }
    m_interiorDoorsFrom = SIZE_MAX;
    const bool lifts = !m_outpostInteriors.Lifts().empty();
    if (m_outpostInteriors.Planned())
    {
        ClearWindowAir();
        m_panesToBreak.clear();
    }
    m_outpostInteriors.Clear(m_scene, m_app->GetPhysics(), &m_levelLights);
    if (lifts)
    {
        BuildLifts();
    }
}

void PredationGame::UpdateOutpostLife(float dt)
{
    if (!m_outpostLife.Built())
    {
        return;
    }
    const bool shown = m_map == MapChoice::Ship && (ShipLanded() || GroundCinematic()) && (!m_portMade || m_portOff == glm::vec3(0.0f));
    m_outpostLife.Update(m_scene, m_app->GetPhysics(), m_campaign.clock + m_outpostLifeShift, m_player.State().position, !shown);
    if (!shown || m_outpostLife.Blasts().empty())
    {
        m_visitorDustIn = 0.0f;
        return;
    }
    // Dust driven out along the pad from under its jets
    constexpr float kEvery = 0.06f;
    ParticleLook haze = Particles::PadGrit({0.33f, 0.32f, 0.3f});
    for (m_visitorDustIn = std::min(m_visitorDustIn + dt, 0.25f); m_visitorDustIn >= kEvery; m_visitorDustIn -= kEvery)
    {
        for (const OutpostLife::Blast& blast : m_outpostLife.Blasts())
        {
            const float angle = 2.399963f * static_cast<float>(m_visitorDust++);
            const glm::vec3 out{std::cos(angle), 0.05f, std::sin(angle)};
            haze.alpha = 0.42f * blast.force;
            haze.speed = 6.0f + 9.0f * blast.force;
            haze.size = 0.9f;
            haze.endSize = 4.2f;
            haze.firstFrame = 0.35f;
            m_particles.Emit(blast.at + glm::vec3(out.x * 0.6f, 0.3f, out.z * 0.6f), glm::normalize(out), 1, haze, blast.at.y + 0.01f);
        }
    }
}

std::vector<Outpost::Layout::Place> PredationGame::OutpostPlaces() const
{
    if (!OutpostStanding() || m_map != MapChoice::Ship)
    {
        return {};
    }
    const FieldLook& field = m_outpostGroundLook;
    const std::shared_ptr<const Outpost::Layout> layout = Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth);
    std::vector<Outpost::Layout::Place> places = layout->places;
    for (const Outpost::Layout::Spinner& spinner : layout->spinners)
    {
        const bool turbine = spinner.kind == Outpost::Layout::Spinner::Kind::Turbine;
        places.push_back({turbine ? "windmill" : "radar", spinner.at, {0.0f, turbine ? -1.0f : 1.0f}, turbine ? 40.0f : 14.0f});
    }
    for (const FacilityMap::Lift& lift : m_outpostInteriors.Lifts())
    {
        places.push_back({"lift", glm::vec2(lift.centre.x - ShipSpec::kOrigin.x, lift.centre.z - ShipSpec::kOrigin.z), {lift.out.x, lift.out.z}, 3.0f, lift.stops.front() + 1.0f});
    }
    for (const Outpost::Layout::Berth& berth : layout->berths)
    {
        places.push_back({"pad", {berth.at.x, berth.at.z}, {-1.0f, 0.0f}, berth.half.x + 3.0f});
    }
    for (const KestrelStation::Sign& sign : layout->signs)
    {
        if (sign.id == "outpost_name")
        {
            const float yaw = glm::radians(sign.yaw);
            places.push_back({"name", {sign.at.x, sign.at.z}, {std::sin(yaw), std::cos(yaw)}, 12.0f});
        }
    }
    return places;
}

void PredationGame::MakeOutpost(const FieldLook& field, const std::vector<std::string>& name)
{
    LoadingAside([field] { return Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth); });
    m_ship.MakeField(m_scene, m_app->GetMeshes(), field);
    LoadingRest();
    if (!m_outpostStop && field.style.station)
    {
        // No land round one, whatever was stood on last
        if (m_outpostGround.Built())
        {
            m_outpostGround.Clear(m_scene, m_app->GetPhysics(), nullptr);
            m_outpostLife.Clear(m_scene, m_app->GetPhysics());
        }
        MakePort(field);
        m_outpostGroundLook = field;
        m_outpostGroundMade = true;
        LoadingRest();
    }
    else if (!m_outpostStop && !(m_outpostGroundMade && m_outpostGroundLook == field))
    {
        m_outpostGroundMade = false;
        BuildOutpostGround(field);
        m_outpostGroundMade = true;
        LoadingRest();
    }
    if (!m_outpostStop)
    {
        MakeHubSigns(field, name);
    }
    // Its buildings to go into (OutpostInteriors)
    m_interiorsLook = field;
    m_outpostInteriors.Set(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), &m_levelLights, Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth)->buildings,
                           ShipSpec::kOrigin, m_ship.FieldGroup());
    while (!m_outpostInteriors.Done() && !m_outpostStop)
    {
        WorldObjects::Placements doors;
        m_outpostInteriors.BuildNext(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), &m_levelLights, doors);
        if (m_interiorDoorsFrom == SIZE_MAX)
        {
            m_interiorDoorsFrom = m_world.DoorCount();
        }
        m_world.AddFacility(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), m_interactions, m_items, doors);
        std::erase_if(m_panesToBreak,
                      [this](const WorldEventMessage& event) { return event.index < PaneCount() && (ShowWindowBroken(event.index, event.position, event.direction, true), true); });
        LoadingRest();
    }
    if (!m_outpostStop && !m_outpostInteriors.Lifts().empty())
    {
        BuildLifts();
    }
}

void PredationGame::StepOutpost(double milliseconds)
{
    if (!m_outpostWork.Running())
    {
        return;
    }
    // What it makes written down, not to be seen before it is come to
    m_scene.Record(&m_outpostMade);
    if (milliseconds <= 0.0)
    {
        m_outpostWork.Finish();
    }
    else
    {
        m_outpostWork.Step(milliseconds);
    }
    m_scene.Record(nullptr);
    if (m_outpostHeld)
    {
        for (const Entity entity : m_outpostMade)
        {
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
            {
                renderer->held = true;
            }
        }
    }
    if (!m_outpostWork.Running() && !m_outpostStop)
    {
        PRED_LOG_INFO(Gameplay, "Outpost {} made: {} buildings, {} pieces, {:.0f} ms at the longest", m_outpostMaking.seed, m_outpostInteriors.Count(), m_outpostMade.size(), m_outpostWork.Longest());
        if (const std::string slow = m_outpostWork.Slowest(); !slow.empty())
        {
            PRED_LOG_DEBUG(Gameplay, "Outpost: without a rest {}", slow);
        }
    }
}

void PredationGame::StopOutpost()
{
    if (m_outpostWork.Running())
    {
        m_outpostStop = true;
        StepOutpost(0.0);
        m_outpostStop = false;
    }
}

void PredationGame::ShowOutpost()
{
    m_outpostHeld = false;
    for (const Entity entity : m_outpostMade)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->held = false;
        }
    }
    // A station's kept, to be put away as it is left
    if (!m_outpostWork.Running() && !m_outpostGroundLook.style.station)
    {
        m_outpostMade.clear();
    }
}

void PredationGame::ClearOutpost()
{
    StopOutpost();
    ClearPort();
    if (m_outpostInteriors.Planned())
    {
        ClearOutpostInteriors();
    }
    if (m_outpostGround.Built())
    {
        m_outpostGround.Clear(m_scene, m_app->GetPhysics(), nullptr);
        m_outpostLife.Clear(m_scene, m_app->GetPhysics());
    }
    m_ship.DropField();
    m_outpostGroundMade = false;
    m_outpostHeld = false;
    m_outpostMade.clear();
}

void PredationGame::BuildOutpostGround(const FieldLook& field)
{
    const std::shared_ptr<const Outpost::Layout> planned = Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth);
    const Outpost::Layout& layout = *planned;
    const glm::vec3 origin = ShipSpec::kOrigin;
    const float ground = origin.y + ShipSpec::kFieldGround;
    const glm::vec2 lo{layout.slab.x, layout.slab.y};
    const glm::vec2 hi{layout.slab.z, layout.slab.w};
    const glm::vec2 middle = (lo + hi) * 0.5f;
    SitePlan plan;
    plan.seed = field.seed;
    plan.size = std::max(hi.x - lo.x, hi.y - lo.y) + 20.0f;
    plan.origin = {origin.x + middle.x - plan.size * 0.5f, ground, origin.z + middle.y - plan.size * 0.5f};
    plan.landing = {origin.x, ground + 0.5f, origin.z};
    for (const glm::vec4& rect : layout.levelled)
    {
        plan.levelled.push_back(rect + glm::vec4(origin.x, origin.z, origin.x, origin.z));
    }
    for (SitePlan::Road road : layout.roads)
    {
        for (glm::vec2& point : road.line)
        {
            point += glm::vec2(origin.x, origin.z);
        }
        plan.roads.push_back(std::move(road));
    }
    if (glm::length(layout.windsock) > 0.0f)
    {
        plan.windsock = layout.windsock + origin;
    }
    for (SitePlan::Outlying piece : layout.outlying)
    {
        piece.at += glm::vec2(origin.x, origin.z);
        plan.outlying.push_back(std::move(piece));
    }
    for (SitePlan::Fence fence : layout.fences)
    {
        for (glm::vec2& point : fence.line)
        {
            point += glm::vec2(origin.x, origin.z);
        }
        plan.fences.push_back(std::move(fence));
    }
    // Every pad's way in
    for (const Outpost::Layout::Berth& berth : layout.berths)
    {
        const glm::vec2 at = berth.ship + glm::vec2(origin.x, origin.z);
        plan.keepLow.push_back({at.x - 80.0f, at.y - 3000.0f, at.x + 80.0f, at.y});
    }
    plan.openEdge = true;
    // Its world's own ground, weather and all
    SiteMap::Look look = SiteLookHere();
    // The sea on one side of it at most
    look.water = look.water == SiteTerrain::Water::Island || look.water == SiteTerrain::Water::Seabed ? SiteTerrain::Water::Coast : look.water;
    look.signs = 0.0f;
    m_fumesFound = false;
    m_fumeCells.clear();
    m_outpostGround.SetLook(look);
    m_outpostGround.BuildFrom(plan, static_cast<uint16_t>(plan.seed & 0xFFFFu), true, m_scene, m_app->GetMeshes(), m_app->GetPhysics(), nullptr);
    m_outpostGroundLook = field;
    m_outpostLife.Build(m_scene, m_app->GetMeshes(), m_app->GetPhysics(), layout, field.seed, field.style.abandoned, origin,
                        [this](float x, float z) { return m_outpostGround.Terrain().GroundHeight(x, z); }, [this](float x, float z) { return m_outpostGround.Terrain().Dry(x, z); });
    // Its smoke and steam, by where they rise
    m_outpostSmoke.clear();
    m_outpostSteam.clear();
    for (const glm::vec4& plume : layout.plumes)
    {
        (plume.w <= 0.0f ? m_outpostSmoke : m_outpostSteam).push_back({glm::vec3(plume) + origin, plume.w <= 0.0f ? 0.8f : plume.w});
    }
    // Its roofs, where no weather falls
    m_outpostRoofs.clear();
    for (const Outpost::Layout::Roof& roof : layout.roofs)
    {
        m_outpostRoofs.push_back({roof.rect + glm::vec4(origin.x, origin.z, origin.x, origin.z), origin.y + roof.top, roof.open});
    }
    PRED_LOG_INFO(Gameplay, "Outpost ground made round outpost {}: {:.0f} m across, the road out to {:.0f} {:.0f}", field.seed, plan.size, origin.x + layout.far.x, origin.z + layout.far.y);
}

void PredationGame::UpdateWater()
{
    // A site's water when it is water, its surface where the site has it
    const auto siteWater = [this]
    {
        const SiteMap::Look::Liquid liquid = WaterLand().GetLook().liquid;
        return (liquid == SiteMap::Look::Liquid::Water || (liquid == SiteMap::Look::Liquid::Ice && WaterLand().IceOpen())) && (WaterLand().Terrain().HasWater() || WaterLand().Terrain().HasStreams());
    };
    const bool swimmable = WaterLand().Built() && (m_map == MapChoice::Facility || &WaterLand() == &m_outpostGround) && (siteWater() || WaterLand().Flooded());
    if (swimmable != m_swimWaterSet)
    {
        m_swimWaterSet = swimmable;
        m_swimWater = WaterQuery{};
        if (swimmable)
        {
            m_swimWater.depth = [this, siteWater](const glm::vec3& at)
            {
                float surface = 0.0f;
                bool standing = false;
                const float depth = WaterLand().WaterAt(at, surface, &standing);
                return standing || siteWater() ? depth : -1.0f;
            };
            // A stream's surface where one runs
            m_swimWater.surface = [this](const glm::vec3& at)
            {
                float surface = WaterLand().Terrain().WaterLevel();
                WaterLand().WaterAt(at, surface);
                return surface;
            };
            m_swimWater.current = [this, siteWater](const glm::vec3& at, float tall)
            {
                const SiteTerrain& terrain = WaterLand().Terrain();
                glm::vec3 carried{0.0f};
                if (!terrain.HasStreams() || !siteWater() || WaterLand().GetLook().liquid != SiteMap::Look::Liquid::Water)
                {
                    return carried;
                }
                for (const Fall& fall : terrain.Falls())
                {
                    if (const float on = fall.On(at, tall); on > 0.0f)
                    {
                        const float hard = on * (0.35f + 0.65f * fall.Power());
                        return glm::vec3(fall.way.x * 1.6f, -3.0f, fall.way.y * 1.6f) * hard;
                    }
                }
                // By how much of the body is in it
                const float deep = std::clamp((terrain.WaterSurface(at.x, at.z) - at.y - 0.25f) / 0.9f, 0.0f, 1.0f);
                if (deep > 0.0f)
                {
                    const glm::vec2 current = terrain.Current(at.x, at.z);
                    carried = glm::vec3(current.x, 0.0f, current.y) * deep;
                }
                return carried;
            };
            // The waves only on the sea or a lake
            m_swimWater.rise = [this](float x, float z)
            {
                const SiteTerrain& terrain = WaterLand().Terrain();
                float flooded = 0.0f;
                // Nor in a moon pool, under a building on the sea's floor
                if (!terrain.HasWater() || terrain.WaterSurface(x, z) > terrain.WaterLevel() + 0.01f || WaterLand().Flood(x, z, flooded) > 0.0f ||
                    WaterLand().UnderBuilding(x, z))
                {
                    return 0.0f;
                }
                return m_seaWaves.Rise({x, z}, m_waveClock, terrain.WaterDepth(x, z), terrain.WaterLineSpacing(x, z));
            };
        }
    }
    if (swimmable)
    {
        m_swimWater.level = WaterLand().Terrain().WaterLevel();
        if (WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Ice)
        {
            m_seaWaves = Waves{};
            m_waveClock = 0.0f;
            return;
        }
        // The waves its wind raises
        const SiteMap::Look& look = WaterLand().GetLook();
        const Weather::Kind kind = Weather::KindOf(look.weather);
        const float storm = kind == Weather::Kind::Rain || kind == Weather::Kind::Snow ? glm::smoothstep(0.55f, 1.0f, look.weatherAmount) : 0.0f;
        const bool openSea = look.water == SiteTerrain::Water::Coast || look.water == SiteTerrain::Water::Island || look.water == SiteTerrain::Water::Seabed;
        m_seaWaves = Waves::Raised(static_cast<float>(PlaceConditions(WaterLand().Plan().sky.fogEnd).wind), SiteMap::WindAngle(WaterLand().Seed()),
                                   storm, openSea, WaterLand().Seed(), look.water == SiteTerrain::Water::Seabed);
        m_waveClock = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
    }
    else
    {
        m_seaWaves = Waves{};
    }
}

void PredationGame::UpdateLockouts()
{
    // Each lockout as full of the sea as its doors have it (SiteMap::Lockout)
    const std::vector<SiteMap::Lockout>& lockouts = m_facility.Lockouts();
    const std::vector<WorldObjects::Door>& doors = m_world.Doors();
    for (size_t k = 0; k < lockouts.size(); ++k)
    {
        const SiteMap::Lockout& lockout = lockouts[k];
        const size_t inner = m_facilityDoorsFirst + lockout.inner;
        const size_t outer = m_facilityDoorsFirst + lockout.outer;
        if (inner >= doors.size() || outer >= doors.size())
        {
            continue;
        }
        m_facility.SetLockoutLevel(k, doors[outer].air);
    }
}

void PredationGame::SetShutRoom()
{
    // No daylight into the nearest airlock but by its outer door
    const std::vector<WorldObjects::Door>& doors = m_world.Doors();
    Environment& environment = m_scene.GetEnvironment();
    environment.shutRoom = 0.0f;
    environment.shutRoomLight = 0.0f;
    // The shuttle's cabin with its doors shut, by its own lamps
    for (int which = 0; which < 2; ++which)
    {
        const VehicleProp& shuttle = which == 0 ? m_ship.Shuttle() : m_facility.Shuttle();
        if (InShuttle(shuttle, m_renderEye))
        {
            CinePose cabin;
            shuttle.SocketShown("lamp", cabin);
            ShipSpec::ShuttleCabinBounds(cabin, environment.shutRoomLow, environment.shutRoomHigh);
            environment.shutRoom = std::clamp(m_shuttleDoors[which].at / Shuttle::kRampShut, 0.0f, 1.0f);
            environment.shutRoomLight = 0.3f;
            return;
        }
    }
    float nearest = 30.0f;
    for (const SiteMap::Lockout& room : m_facility.Airlocks())
    {
        const size_t outer = m_facilityDoorsFirst + room.outer;
        const float away = glm::distance(m_renderEye, glm::clamp(m_renderEye, room.min, room.max));
        if (outer >= doors.size() || away >= nearest)
        {
            continue;
        }
        nearest = away;
        const WorldObjects::Door& door = doors[outer];
        environment.shutRoomLow = room.min - glm::vec3(0.12f);
        environment.shutRoomHigh = room.max + glm::vec3(0.12f);
        environment.shutRoom = 1.0f - std::clamp(std::abs(door.angle - door.closedYaw) / std::max(std::abs(door.openYaw - door.closedYaw), 1e-3f), 0.0f, 1.0f);
    }
}

void PredationGame::UpdateAirlocks(float dt)
{
    // An airlock shuts the door behind whoever has come in by it or gone away from it
    const std::vector<WorldObjects::Chamber>& airlocks = m_world.Chambers();
    m_airlockHeld.resize(airlocks.size(), 0.0f);
    m_airlockOpen.resize(airlocks.size(), 0);
    if (m_sessionMode == SessionMode::Client || airlocks.empty())
    {
        return;
    }
    std::vector<glm::vec3> people;
    if (m_player.State().alive)
    {
        people.push_back(m_player.State().position);
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.alive)
        {
            people.push_back(remote.position);
        }
    }
    std::vector<glm::vec3> creatures;
    for (const std::unique_ptr<Creature>& creature : m_creatures)
    {
        creatures.push_back(creature->Position());
    }
    const std::vector<WorldObjects::Door>& doors = m_world.Doors();
    for (size_t k = 0; k < airlocks.size(); ++k)
    {
        const WorldObjects::Chamber& airlock = airlocks[k];
        const WorldObjects::Door& in = doors[static_cast<size_t>(airlock.inner)];
        const WorldObjects::Door& out = doors[static_cast<size_t>(airlock.outer)];
        const bool inOpen = std::abs(in.target - in.closedYaw) > 1e-3f;
        const bool outOpen = std::abs(out.target - out.closedYaw) > 1e-3f;
        // Exactly one open and nothing cycling
        if (inOpen == outOpen || in.openIn >= 0.0f || out.openIn >= 0.0f)
        {
            m_airlockHeld[k] = 0.0f;
            m_airlockOpen[k] = 0;
            continue;
        }
        const WorldObjects::Door& open = inOpen ? in : out;
        const glm::vec3 along{std::cos(open.closedYaw), 0.0f, -std::sin(open.closedYaw)};
        const glm::vec3 doorway = open.hinge + along * open.panelOffset.x;
        const glm::vec2 through = glm::normalize(glm::vec2(-airlock.across.z, airlock.across.x));
        const float halfDeep = std::abs(glm::dot(glm::vec2(doorway.x - airlock.middle.x, doorway.z - airlock.middle.z), through));
        const float halfWide = glm::distance(airlock.vents[0], airlock.vents[1]) * 0.5f;
        const glm::vec3 vents = (airlock.vents[0] + airlock.vents[1]) * 0.5f;
        bool inside = false;
        bool near = false;
        bool about = false;
        for (const glm::vec3& at : people)
        {
            const glm::vec2 off{at.x - vents.x, at.z - vents.z};
            inside = inside || (std::abs(glm::dot(off, through)) < halfDeep - 0.2f && std::abs(glm::dot(off, glm::vec2(airlock.across.x, airlock.across.z))) < halfWide - 0.1f &&
                                at.y > airlock.middle.y - 0.5f && at.y < airlock.middle.y + 3.0f);
            const float away = glm::distance(glm::vec2(at.x, at.z), glm::vec2(doorway.x, doorway.z));
            near = near || (away < 1.35f && std::abs(at.y - doorway.y) < 2.5f);
            about = about || (away < 5.0f && std::abs(at.y - doorway.y) < 3.0f);
        }
        for (const glm::vec3& at : creatures)
        {
            near = near || (glm::distance(glm::vec2(at.x, at.z), glm::vec2(doorway.x, doorway.z)) < 2.0f && std::abs(at.y - doorway.y) < 2.5f);
        }
        // Which way it was opened
        if (m_airlockOpen[k] == 0)
        {
            m_airlockOpen[k] = inside ? 2 : 1;
        }
        const bool cameIn = m_airlockOpen[k] == 1 && inside;
        const bool left = !inside && !about;
        m_airlockHeld[k] = (cameIn || left) && !near ? m_airlockHeld[k] + dt : 0.0f;
        if (m_airlockHeld[k] < (cameIn ? 1.0f : 4.0f))
        {
            continue;
        }
        m_airlockHeld[k] = 0.0f;
        const int index = inOpen ? airlock.inner : airlock.outer;
        m_world.SetDoorOpen(index, false, m_interactions);
        if (m_sessionMode == SessionMode::Host)
        {
            WorldEventMessage event;
            event.kind = WorldEventKind::DoorMoved;
            event.index = static_cast<uint16_t>(index);
            event.flag = false;
            m_host.Broadcast(event);
        }
    }
}

float PredationGame::AirlockEmptied(const glm::vec3& at) const
{
    for (const SiteMap::Lockout& airlock : m_facility.Airlocks())
    {
        if (glm::all(glm::greaterThan(at, airlock.min)) && glm::all(glm::lessThan(at, airlock.max)))
        {
            const WorldObjects::Door* outer = m_facilityDoorsFirst + airlock.outer < m_world.Doors().size() ? &m_world.Doors()[m_facilityDoorsFirst + airlock.outer] : nullptr;
            return outer != nullptr ? outer->air : 0.0f;
        }
    }
    return 0.0f;
}

void PredationGame::AirlockLights(std::vector<PunctualLight>& lights) const
{
    for (const WorldObjects::Chamber& airlock : m_world.Chambers())
    {
        if (airlock.turning < 0.01f || glm::distance(airlock.beacon, m_renderEye) > 40.0f)
        {
            continue;
        }
        // Two beams of it, turning
        const float turn = static_cast<float>(m_lightClock) * 4.4f;
        for (const float half : {0.0f, glm::pi<float>()})
        {
            PunctualLight beam;
            beam.position = airlock.beacon - glm::vec3(0.0f, 0.13f, 0.0f);
            beam.direction = glm::normalize(glm::vec3(std::cos(turn + half), -0.42f, std::sin(turn + half)));
            beam.color = glm::vec3(1.0f, 0.46f, 0.07f);
            beam.intensity = 9.0f * airlock.turning;
            beam.range = 8.0f;
            beam.innerAngle = 14.0f;
            beam.outerAngle = 42.0f;
            beam.sourceRadius = 0.06f;
            beam.bounce = 0.15f;
            lights.push_back(beam);
        }
    }
}

void PredationGame::AirlockSteam(std::vector<Sprite>& out) const
{
    const Environment& sky = m_scene.GetEnvironment();
    for (const WorldObjects::Chamber& airlock : m_world.Chambers())
    {
        if (glm::distance(airlock.middle, m_renderEye) > 25.0f)
        {
            continue;
        }
        const float through = airlock.Cycling(m_world.Doors());
        // Full of the sea instead
        if (through < 0.0f || (m_facility.Built() && m_facility.Terrain().Submerged() && airlock.middle.y < m_facility.Terrain().WaterLevel()))
        {
            continue;
        }
        const bool filling = airlock.Filling(m_world.Doors());
        const glm::vec3 lit = glm::vec3(0.3f, 0.305f, 0.31f) + sky.ambientSky * 0.1f + glm::vec3(0.3f, 0.14f, 0.02f) * airlock.turning;
        const float at = through * WorldObjects::kAirlockCycle;
        constexpr int kPuffs = 110;
        for (int s = 0; s < 2; ++s)
        {
            const glm::vec3 way = airlock.across * (s == 0 ? 1.0f : -1.0f);
            const glm::vec3 side = glm::vec3(-way.z, 0.0f, way.x);
            for (int p = 0; p < kPuffs; ++p)
            {
                // Each let go at its own moment, most of them early
                const float n = static_cast<float>(p) + 0.5f * static_cast<float>(s);
                const float born = (WorldObjects::kAirlockCycle - 0.9f) * std::pow(n / static_cast<float>(kPuffs), 1.25f);
                float age = (at - born) / (0.75f + 0.45f * std::fmod(n * 0.618f, 1.0f));
                if (age <= 0.0f || age >= 1.0f)
                {
                    continue;
                }
                const float fade = glm::smoothstep(0.0f, 0.12f, age) * (1.0f - age) * (1.0f - age);
                // Drawn back in as it goes out
                const float reach = filling ? 1.0f - std::exp(-3.0f * age) : std::exp(-2.2f * age);
                const float round = std::fmod(n * 0.7548f, 1.0f) - 0.5f;
                const float lift = std::fmod(n * 0.5698f, 1.0f);
                Sprite puff;
                puff.at = airlock.vents[s] + way * (0.1f + reach * (0.9f + 0.6f * lift)) + side * (round * (0.75f + 0.5f * reach)) +
                          glm::vec3(0.0f, -0.12f + 0.24f * lift + (filling ? 0.5f * age * age : 0.55f * reach * lift), 0.0f);
                puff.look = Sprite::Look::Puff;
                puff.frame = 0.1f + 0.85f * age;
                puff.turn = n * 2.4f;
                puff.size = 0.18f + 0.85f * reach;
                puff.alpha = 0.32f * fade * (1.0f - 0.5f * through);
                puff.colour = lit;
                out.push_back(puff);
            }
        }
    }
}

void PredationGame::MarineSnow(std::vector<Sprite>& out) const
{
    // Under water, what the water carries
    const Environment& lit = m_scene.GetEnvironment();
    const glm::vec3 eye = m_renderEye;
    constexpr float kCell = 1.25f;
    constexpr int kReach = 4;
    const float t = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
    const glm::vec3 shift = glm::vec3(0.05f, -0.03f, 0.035f) * t;
    const glm::ivec3 centre = glm::ivec3(glm::floor((eye - shift) / kCell));
    const PunctualLight& torch = lit.lights[0];
    const bool torchOn = torch.intensity > 0.0f && torch.range > 0.0f && torch.outerAngle < 89.0f;
    const glm::vec3 aim = torchOn && glm::length(torch.direction) > 1.0e-4f ? glm::normalize(torch.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
    const float outer = std::cos(glm::radians(std::max(torch.outerAngle, 1.0f)));
    const float inner = std::cos(glm::radians(std::max(torch.innerAngle, 0.5f)));
    const float soak = std::max(SiteLightReach() * 0.5f, 0.8f);
    const auto hash = [](glm::ivec3 c, uint32_t salt)
    {
        uint32_t h = static_cast<uint32_t>(c.x) * 0x8DA6B343u ^ static_cast<uint32_t>(c.y) * 0xD8163841u ^ static_cast<uint32_t>(c.z) * 0xCB1AB31Fu ^ salt * 0x9E3779B9u;
        h ^= h >> 15;
        h *= 0x2C1B3C6Du;
        h ^= h >> 12;
        return static_cast<float>(h & 0xFFFFu) / 65535.0f;
    };
    const float most = kCell * static_cast<float>(kReach);
    for (int z = -kReach; z <= kReach; ++z)
    {
        for (int y = -kReach; y <= kReach; ++y)
        {
            for (int x = -kReach; x <= kReach; ++x)
            {
                const glm::ivec3 cell = centre + glm::ivec3(x, y, z);
                if (hash(cell, 1u) > 0.55f)
                {
                    continue;
                }
                glm::vec3 at = (glm::vec3(cell) + glm::vec3(hash(cell, 2u), hash(cell, 3u), hash(cell, 4u))) * kCell + shift;
                const float phase = hash(cell, 5u) * 6.2831853f;
                at += glm::vec3(std::sin(t * 0.37f + phase), std::sin(t * 0.23f + phase * 1.7f) * 0.5f, std::cos(t * 0.31f + phase)) * 0.07f;
                const float away = glm::length(at - eye);
                if (away > most || away < 0.2f || m_swimWater.depth(at) <= 0.0f || at.y > m_swimWater.SurfaceAt(at) - 0.05f)
                {
                    continue;
                }
                glm::vec3 colour = lit.fogColor * 1.7f;
                float alpha = 0.22f;
                if (torchOn)
                {
                    const glm::vec3 from = at - torch.position;
                    const float d = glm::length(from);
                    const float cone = glm::smoothstep(outer, inner, glm::dot(from / std::max(d, 1.0e-3f), aim));
                    const float light = torch.intensity * cone / std::max(d * d, 0.6f) * std::exp(-2.0f * d / soak) * 0.04f;
                    colour += torch.color * light * glm::vec3(0.6f, 0.85f, 1.0f);
                    alpha += std::min(cone * 0.5f, 0.45f) * std::exp(-d / soak);
                }
                const float fade = 1.0f - glm::smoothstep(most * 0.6f, most, away);
                const float fogged = std::clamp((away - lit.fogStart) / std::max(lit.fogEnd - lit.fogStart, 1.0e-3f), 0.0f, 1.0f);
                Sprite fleck;
                fleck.at = at;
                fleck.colour = glm::mix(colour, lit.fogColor, fogged);
                fleck.alpha = alpha * fade;
                fleck.size = 0.012f + 0.022f * hash(cell, 6u);
                out.push_back(fleck);
            }
        }
    }
}

float PredationGame::SiteLightReach() const
{
    // The open sea, clear, lets the day down tens of metres
    const SiteTerrain::Water water = WaterLand().GetLook().water;
    const bool sea = water == SiteTerrain::Water::Coast || water == SiteTerrain::Water::Island || water == SiteTerrain::Water::Seabed;
    glm::vec3 tint;
    float clarity = 1.0f;
    SiteWaterLook(tint, clarity);
    return sea && WaterLand().GetLook().liquid == SiteMap::Look::Liquid::Water ? clarity * 3.0f : 2.0f;
}

void PredationGame::SiteWaterLook(glm::vec3& tint, float& clarity) const
{
    const SiteMap::Look& look = WaterLand().GetLook();
    if (look.liquid == SiteMap::Look::Liquid::Acid)
    {
        tint = {0.16f, 0.21f, 0.02f};
        clarity = 0.6f;
    }
    else if (look.biome == "jungle")
    {
        tint = {0.035f, 0.045f, 0.02f};
        clarity = 1.0f;
    }
    else if (look.water == SiteTerrain::Water::Lakes)
    {
        tint = {0.03f, 0.045f, 0.035f};
        clarity = 2.0f;
    }
    else
    {
        tint = {0.02f, 0.055f, 0.07f};
        clarity = 4.0f;
    }
}

FieldLook PredationGame::FieldAt(const StarSystem* system, int body, int region, std::vector<std::string>* name)
{
    FieldLook field;
    const Body* at = system != nullptr ? system->Find(body) : nullptr;
    const BiomeDef* biome = m_outpostTest.seed != 0 && !m_siteBiomePreview.empty() ? m_universeData.Biome(m_siteBiomePreview) : at != nullptr ? m_universeData.Biome(at->biome) : nullptr;
    field.ground = biome != nullptr ? biome->siteGround : glm::vec3(0.4f);
    field.rock = biome != nullptr ? biome->siteRock : glm::vec3(0.3f);
    field.berth = m_campaign.pad;
    field.land = m_outpostTest.seed != 0 ? m_siteTerrainPreview + " " + m_siteWaterPreview : std::string();
    if (biome != nullptr)
    {
        using Trees = Outpost::Trees;
        field.trees = biome->id == "frozen" ? Trees::Firs
                      : biome->id == "desert" || biome->id == "jungle" || biome->id == "oceanic" ? Trees::Broadleaf
                      : biome->id == "temperate" || biome->id == "stormworld" ? Trees::Any
                                                                             : Trees::None;
    }
    std::vector<std::string> called;
    const auto is = [&](const LandingRegion& there)
    {
        field.seed = there.seed;
        field.style = StyleOf(there);
        field.style.station = there.kind == "port";
        called = {there.designation};
        if (const std::string number = OperatorNumber(there); !number.empty())
        {
            called.push_back("OPERATOR " + number);
        }
    };
    if (at != nullptr && region >= 0 && region < static_cast<int>(at->regions.size()))
    {
        is(at->regions[static_cast<size_t>(region)]);
    }
    if (const StarSystem* home = m_universe.System(m_universe.Home()); home != nullptr && system != nullptr && system->id.Packed() == home->id.Packed() && body == home->hub)
    {
        // The same in every campaign, and CIRRA's
        LandingRegion kestrel;
        kestrel.owner = "cirra";
        field.seed = Outpost::kKestrelSeed;
        field.style = StyleOf(kestrel);
        called = {m_universeData.homeHubName};
    }
    if (const uint32_t seed = m_outpostTest.seed; seed != 0)
    {
        LandingRegion test;
        test.seed = seed;
        test.designation = "OUTPOST " + std::to_string(10 + seed % 90u);
        test.operatorNumber = static_cast<int>(100 + seed % 9900u);
        test.owner = m_outpostTest.owner;
        is(test);
        field.berth = m_outpostTest.pad;
    }
    if (name != nullptr)
    {
        *name = std::move(called);
    }
    return field;
}

bool PredationGame::PadTaken(int body, int region)
{
    const FieldLook field = FieldAt(CurrentSystem(), body, region);
    const size_t pads = Outpost::Generate(field.seed, field.ground, field.rock, field.style, 0)->berths.size();
    return OutpostLife::Taken(field.seed, static_cast<size_t>(m_campaign.pad) % pads, pads, field.style.abandoned, m_campaign.clock);
}

int PredationGame::OpenPad(const StarSystem* system, int body, int region)
{
    const FieldLook field = FieldAt(system, body, region);
    const std::shared_ptr<const Outpost::Layout> layout = Outpost::Generate(field.seed, field.ground, field.rock, field.style, 0);
    const auto pads = static_cast<int>(layout->berths.size());
    const int last = m_campaign.pad % pads;
    std::vector<int> open;
    for (int pad = 0; pad < pads; ++pad)
    {
        if (pad != last && !OutpostLife::Taken(field.seed, static_cast<size_t>(pad), layout->berths.size(), field.style.abandoned, m_campaign.clock))
        {
            open.push_back(pad);
        }
    }
    if (open.empty())
    {
        return last;
    }
    const auto when = static_cast<uint32_t>(std::max(m_campaign.clock, 0.0) * 0.1);
    return open[((when * 2654435761u ^ field.seed) >> 7) % open.size()];
}

void PredationGame::UpdateShipGround()
{
    const StarSystem* system = CurrentSystem();
    if (system == nullptr)
    {
        return;
    }
    // Standing at a hub
    {
        // Not begun from a site
        const Body* at = system->Find(m_campaign.body);
        const bool down = ShipLanded() && (m_map == MapChoice::Ship || m_outpostGround.Built()) && at != nullptr;
        if (down)
        {
            m_groundStation = at->kind == BodyKind::Station;
            m_groundBody = m_campaign.body;
            m_groundRegion = m_campaign.travel.region;
        }
        const bool landed = down || (GroundCinematic() && system->Find(m_groundBody) != nullptr);
        std::vector<std::string> name;
        const FieldLook field = FieldAt(system, m_groundBody, m_groundRegion, &name);
        // On its way down to one
        const Body* below = !landed && m_campaignOpen && m_map == MapChoice::Ship && !m_campaign.travel.underway ? system->Find(m_campaign.body) : nullptr;
        const bool alongside = below != nullptr && below->kind == BodyKind::Station;
        const bool coming = below != nullptr && RegionIsPort(*below, m_campaign.travel.region) &&
                            (m_portToLand == m_campaign.travel.region || (m_outpostHeld && !alongside) || Travel::SecondsToOver(m_campaign) > 0.0f);
        const bool station = m_outpostGroundMade && m_outpostGroundLook.style.station;
        if (!landed && !coming && station && m_portMade && m_portNear > 0.0f && m_map == MapChoice::Ship)
        {
            // Left behind, what is in it put away
            if (!m_outpostHeld)
            {
                m_outpostHeld = true;
                for (const Entity entity : m_outpostMade)
                {
                    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
                    {
                        renderer->held = true;
                    }
                }
            }
        }
        else if (!landed && !coming)
        {
            if (m_outpostGround.Built() || m_portMade || m_outpostInteriors.Planned() || m_outpostWork.Running())
            {
                ClearOutpost();
            }
        }
        else
        {
            std::vector<std::string> called = name;
            const FieldLook wanted = coming ? FieldAt(system, m_campaign.body, m_campaign.travel.region, &called) : field;
            if (m_outpostWork.Running() && !(m_outpostMaking == wanted))
            {
                StopOutpost();
            }
            const bool made = m_outpostGroundMade && m_outpostGroundLook == wanted && m_outpostInteriors.Planned() && m_interiorsLook == wanted;
            if (!m_outpostWork.Running() && !made)
            {
                if (m_outpostInteriors.Planned())
                {
                    ClearOutpostInteriors();
                }
                m_outpostHeld = coming;
                m_outpostMade.clear();
                m_outpostMaking = wanted;
                m_outpostWork.Start([this, wanted, called] { MakeOutpost(wanted, called); });
            }
            if (landed && m_outpostHeld)
            {
                ShowOutpost();
            }
            // With nothing to stand on yet, sooner
            StepOutpost(m_outpostAtOnce ? 0.0 : coming ? 2.0 : m_outpostGroundMade ? 3.0 : 30.0);
            m_outpostAtOnce = false;
        }
        const bool port = m_portMade && m_outpostGroundLook.style.station && (landed || coming || m_portNear > 0.0f);
        UpdatePort(m_lastFrameSeconds, landed, coming && alongside);
        m_ship.SetField(m_scene, m_app->GetMeshes(), landed || port, port ? m_outpostGroundLook : field);
        // The stage ship's gear and stair as the cutscene has them
        m_ship.SetStageAtShip(StageAtShip());
        m_ship.SetGear(landed, GroundCinematic() && m_stageGear);
        m_ship.SetStair(landed, GroundCinematic() && m_stageStair);
        // A new ship's way in opens once she is down
        m_ship.SetHatchOpen(landed && m_campaign.doorOpen && (m_wayInShown || !GroundCinematic() || !m_cine.Playing().name.starts_with("ship_new")));
        UpdateHubSigns(landed, field, name);
    }
}

void PredationGame::MakeSign(const KestrelStation::Sign& sign, const std::string& name)
{
    using Style = KestrelStation::Sign::Style;
    Transform at;
    at.position = ShipMap::ToWorld(sign.at);
    at.rotation = glm::angleAxis(glm::radians(sign.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
    const bool floor = sign.style == Style::Floor;
    if (floor)
    {
        // Paint on the ground lies flat, its top where it faces
        at.rotation = at.rotation * glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    }
    const float w = sign.width * 0.5f;
    const float h = sign.height * 0.5f;
    const auto add = [&](const MeshData& data, const char* part, const Material& material)
    {
        const MeshHandle mesh = m_app->GetMeshes().Upload(data, name + part);
        m_outpostSignMeshes.push_back(mesh);
        const Entity entity = m_scene.CreateMeshEntity("sign_" + sign.id, at, mesh, material);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->castsShadow = false;
        }
        m_outpostSigns.push_back(entity);
    };
    // Faces seen from the front, and the sides of a box from `back` to `front`
    const auto face = [](MeshData& data, const std::array<glm::vec3, 4>& corners, const glm::vec3& normal)
    {
        const auto base = static_cast<uint32_t>(data.vertices.size());
        const std::array<glm::vec2, 4> uv{glm::vec2(0.0f, 1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 0.0f)};
        for (size_t k = 0; k < 4; ++k)
        {
            data.vertices.push_back(MeshVertex{corners[k], normal, uv[k]});
        }
        data.indices.insert(data.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    const auto box = [&](MeshData& data, const glm::vec3& low, const glm::vec3& high)
    {
        face(data, {glm::vec3(low.x, low.y, high.z), glm::vec3(high.x, low.y, high.z), glm::vec3(high.x, high.y, high.z), glm::vec3(low.x, high.y, high.z)}, {0.0f, 0.0f, 1.0f});
        face(data, {glm::vec3(low.x, high.y, high.z), glm::vec3(high.x, high.y, high.z), glm::vec3(high.x, high.y, low.z), glm::vec3(low.x, high.y, low.z)}, {0.0f, 1.0f, 0.0f});
        face(data, {glm::vec3(low.x, low.y, low.z), glm::vec3(high.x, low.y, low.z), glm::vec3(high.x, low.y, high.z), glm::vec3(low.x, low.y, high.z)}, {0.0f, -1.0f, 0.0f});
        face(data, {glm::vec3(high.x, low.y, high.z), glm::vec3(high.x, low.y, low.z), glm::vec3(high.x, high.y, low.z), glm::vec3(high.x, high.y, high.z)}, {1.0f, 0.0f, 0.0f});
        face(data, {glm::vec3(low.x, low.y, low.z), glm::vec3(low.x, low.y, high.z), glm::vec3(low.x, high.y, high.z), glm::vec3(low.x, high.y, low.z)}, {-1.0f, 0.0f, 0.0f});
    };
    constexpr float kProud = 0.035f; // how far its plate stands off where it is put
    constexpr float kInto = 0.05f;
    if (floor || sign.style == Style::Logo)
    {
        constexpr int kHigh = 192;
        const int wide = std::clamp(static_cast<int>(static_cast<float>(kHigh) * sign.width / std::max(sign.height, 0.1f)), 64, 1536);
        ScreenCanvas canvas(wide, kHigh);
        KestrelStation::Draw(canvas, sign);
        const TextureHandle texture = m_app->GetTextures().CreateDynamic(wide, kHigh, name);
        m_app->GetTextures().Update(texture, canvas.image);
        Material material = Material::Diffuse(glm::vec3(1.0f), floor ? 0.9f : 0.4f);
        material.baseColorTexture = texture;
        material.emissive = floor ? glm::vec3(0.0f) : glm::vec3(1.4f);
        material.emissiveTextured = !floor;
        const float out = floor ? 0.0f : kProud;
        MeshData quad;
        face(quad, {glm::vec3(-w, -h, out), glm::vec3(w, -h, out), glm::vec3(w, h, out), glm::vec3(-w, h, out)}, {0.0f, 0.0f, 1.0f});
        add(quad, "_face", material);
        if (floor)
        {
            return;
        }
    }
    const bool painted = sign.style == Style::Painted;
    const glm::vec3 plate = glm::pow(glm::vec3(sign.plate.r, sign.plate.g, sign.plate.b) / 255.0f, glm::vec3(2.2f));
    const bool pale = painted && sign.plate.r * 0.3f + sign.plate.g * 0.59f + sign.plate.b * 0.11f > 130.0f;
    // Its frame, standing a little further out than what it holds
    const float rim = std::clamp(sign.height * 0.045f, 0.012f, 0.045f);
    MeshData frame;
    const float edge = kProud + 0.016f;
    box(frame, {-w - rim, h, -kInto}, {w + rim, h + rim, edge});
    box(frame, {-w - rim, -h - rim, -kInto}, {w + rim, -h, edge});
    box(frame, {-w - rim, -h, -kInto}, {-w, h, edge});
    box(frame, {w, -h, -kInto}, {w + rim, h, edge});
    add(frame, "_frame", Material::Metal({0.2f, 0.21f, 0.22f}, 0.45f));
    if (sign.style == Style::Logo)
    {
        return;
    }
    MeshData back;
    face(back, {glm::vec3(-w, -h, kProud), glm::vec3(w, -h, kProud), glm::vec3(w, h, kProud), glm::vec3(-w, h, kProud)}, {0.0f, 0.0f, 1.0f});
    add(back, "_plate", Material::Diffuse(painted ? plate : plate * 0.45f, 0.5f));
    if (sign.lines.empty())
    {
        return;
    }
    // Its letters cut out and set on it, as big as fit
    const auto lines = static_cast<float>(sign.lines.size());
    float longest = 0.1f;
    for (const std::string& line : sign.lines)
    {
        longest = std::max(longest, Lettering::Width(line, 7.0f));
    }
    const float dot = std::min((sign.width - sign.height * 0.36f) / longest, sign.height * 0.64f / (lines * 9.0f - 2.0f));
    MeshData letters;
    float y = (9.0f * lines - 2.0f) * dot * 0.5f - 3.5f * dot;
    for (const std::string& line : sign.lines)
    {
        const MeshData row = Lettering::Raised(line, 7.0f * dot, std::clamp(dot * 0.45f, 0.006f, 0.05f));
        const auto base = static_cast<uint32_t>(letters.vertices.size());
        for (MeshVertex vertex : row.vertices)
        {
            vertex.position += glm::vec3(0.0f, y, kProud - 0.001f);
            letters.vertices.push_back(vertex);
        }
        for (const uint32_t index : row.indices)
        {
            letters.indices.push_back(base + index);
        }
        y -= 9.0f * dot;
    }
    Material ink = Material::Diffuse(pale ? glm::vec3(0.012f) : glm::vec3(0.82f, 0.84f, 0.8f), 0.45f);
    if (!painted && !sign.dark)
    {
        ink.emissive = glm::vec3(1.0f, 0.97f, 0.9f) * 1.5f;
    }
    else if (!pale && !sign.dark && sign.id == "outpost_name")
    {
        ink.emissive = glm::vec3(1.0f, 0.95f, 0.86f) * 0.55f;
    }
    add(letters, "_letters", ink);
}

OutpostStyle PredationGame::StyleOf(const LandingRegion& region) const
{
    OutpostStyle style;
    const OwnerDef* owner = m_universeData.Owner(region.owner);
    if (owner == nullptr)
    {
        return style;
    }
    style.mark = owner->mark;
    style.standard = owner->standard;
    style.abandoned = owner->abandoned;
    style.lit = owner->lit;
    style.operations = owner->operations;
    style.blocks = owner->blocks;
    style.sheds = owner->sheds;
    style.habitats = owner->habitats;
    style.tanks = owner->tanks;
    style.comms = owner->comms;
    style.uses = owner->uses;
    return style;
}

std::string PredationGame::OperatorNumber(const LandingRegion& region) const
{
    const OwnerDef* owner = m_universeData.Owner(region.owner);
    if (owner == nullptr || !owner->operatorNumber)
    {
        return {};
    }
    std::string number = std::to_string(std::clamp(region.operatorNumber, 0, 9999));
    return std::string(4 - std::min<size_t>(number.size(), 4), '0') + number;
}

std::string PredationGame::OperatorOf(const LandingRegion& region) const
{
    const OwnerDef* owner = m_universeData.Owner(region.owner);
    if (owner == nullptr)
    {
        return {};
    }
    std::string text = owner->map;
    if (const size_t at = text.find("{operator}"); at != std::string::npos)
    {
        text.replace(at, 10, OperatorNumber(region));
    }
    return text;
}

std::string PredationGame::OutpostTag(const LandingRegion& region) const
{
    std::string tag = region.kind == "port" ? "RESTOCK STATION" : "OUTPOST";
    if (const OwnerDef* owner = m_universeData.Owner(region.owner))
    {
        std::string name = owner->name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        tag += ", " + name;
    }
    return tag + "   ";
}

void PredationGame::MakeHubSigns(const FieldLook& field, const std::vector<std::string>& name)
{
    // Made again whenever it is another outpost
    if ((!m_outpostSignsBuilt || !(m_outpostSignsField == field) || m_outpostSignsName != name))
    {
        for (const Entity entity : m_outpostSigns)
        {
            m_scene.Destroy(entity);
        }
        for (const MeshHandle mesh : m_outpostSignMeshes)
        {
            m_app->GetMeshes().Release(mesh);
        }
        m_outpostSigns.clear();
        m_outpostSignMeshes.clear();
        m_outpostSignsBuilt = true;
        m_outpostSignsField = field;
        m_outpostSignsName = name;
        std::vector<KestrelStation::Sign> signs = Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth)->signs;
        for (KestrelStation::Sign& sign : signs)
        {
            LoadingRest();
            if (sign.id == "outpost_name")
            {
                sign.lines = name;
            }
            MakeSign(sign, "outpost_sign_" + std::to_string(field.seed) + "_" + sign.id);
        }
    }
}

void PredationGame::UpdateHubSigns(bool shown, const FieldLook& field, const std::vector<std::string>& name)
{
    if (shown && !m_outpostWork.Running())
    {
        MakeHubSigns(field, name);
    }
    for (const Entity entity : m_outpostSigns)
    {
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(entity))
        {
            renderer->visible = shown;
        }
    }
}

std::string PredationGame::LeavingBlocked() const
{
    // Nobody is left behind
    int outside = m_player.State().alive && !ShipMap::Aboard(m_player.State().position) ? 1 : 0;
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        outside += remote.alive && !ShipMap::Aboard(remote.position) ? 1 : 0;
    }
    if (outside == 0)
    {
        return {};
    }
    return outside == 1 ? "Not everybody is aboard: one of the crew is still outside" : "Not everybody is aboard: " + std::to_string(outside) + " of the crew are outside";
}

bool PredationGame::DoorwayBlocked(bool (*inDoorway)(const glm::vec3&)) const
{
    if (m_player.State().alive && inDoorway(m_player.State().position))
    {
        return true;
    }
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        if (remote.alive && inDoorway(remote.position))
        {
            return true;
        }
    }
    return false;
}

bool PredationGame::ShipLanded() const
{
    return m_campaignOpen && m_campaign.landed && !m_campaign.travel.underway && m_campaign.body >= 0 &&
           !(m_cine.Active() && m_cine.Playing().name == "ship_arrive");
}

bool PredationGame::GroundCinematic() const
{
    if (!m_cine.Active())
    {
        return false;
    }
    const std::string& name = m_cine.Playing().name;
    return name == "ship_takeoff" || name == "ship_land" || name == "ship_dock" || name == "ship_undock" || name.starts_with("ship_new");
}

bool PredationGame::StageAtShip() const
{
    return (GroundCinematic() && !m_wayInShown) || ComingAlongside();
}

bool PredationGame::ShuttleFlying() const
{
    if (!m_cine.Active())
    {
        return false;
    }
    const std::string& name = m_cine.Playing().name;
    return name.starts_with("ship_launch") || name.starts_with("surface_insertion") || name.starts_with("surface_extraction") || name.starts_with("ship_docking");
}

float PredationGame::LaunchDiveSeconds() const
{
    return std::max(m_cine.Playing().duration - 0.3f - kDiveFrom, 1.0f);
}

float PredationGame::LaunchDive() const
{
    if (!m_cine.Active())
    {
        return 0.0f;
    }
    // From the nose going down at it, after the drop out of the bay
    const std::string& name = m_cine.Playing().name;
    if (name == "ship_launch")
    {
        return std::clamp((m_cine.Time() - kDiveFrom) / LaunchDiveSeconds(), 0.0f, 1.0f);
    }
    if (name == "ship_docking")
    {
        return 1.0f - glm::smoothstep(0.0f, 10.0f, m_cine.Time());
    }
    return 0.0f;
}

void PredationGame::PlayLeaving(bool fromGround)
{
    // Up off a hub's pad
    PRED_LOG_INFO(Gameplay, "The ship leaves {}", fromGround ? "where she stood" : "orbit");
    const bool docked = m_outpostGroundMade && m_outpostGroundLook.style.station;
    const char* film = docked ? "ship_undock" : "ship_takeoff";
    if (fromGround && m_map == MapChoice::Ship && HasCinematic(film))
    {
        PlayCinematic(film, 0.0f, true);
    }
    else if (m_map == MapChoice::Ship)
    {
        PlayNamed("World/shuttle_launch", ShipMap::ToWorld({0.0f, 1.0f, 22.0f}), 0.8f, 0.55f, false);
    }
}

void PredationGame::SendMapHolder(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::MapHeld;
    event.player = m_mapHolder;
    if (player < 0)
    {
        m_host.Broadcast(event);
    }
    else
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
}

std::string PredationGame::NameOfPlayer(uint8_t player) const
{
    if (player == LocalPlayerId())
    {
        return PlayerName();
    }
    if (m_sessionMode == SessionMode::Host)
    {
        for (const RemotePlayerView& other : m_host.Remotes())
        {
            if (other.id == player)
            {
                return other.name;
            }
        }
    }
    else
    {
        for (const NetClient::KnownPeer& peer : m_client.Peers())
        {
            if (peer.id == player)
            {
                return peer.name;
            }
        }
    }
    return "Somebody";
}

float PredationGame::TravelTimeLeft()
{
    // Flown ahead twice a second of the campaign's clock
    const StarSystem* system = CurrentSystem();
    if (system == nullptr || !m_campaign.travel.underway)
    {
        return 0.0f;
    }
    if (m_timeLeftAt < 0.0 || m_campaign.clock < m_timeLeftAt || m_campaign.clock - m_timeLeftAt > 0.5)
    {
        m_timeLeft = Travel::TimeLeft(m_campaign, *system, ShipDrive());
        m_timeLeftAt = m_campaign.clock;
    }
    return std::max(m_timeLeft - static_cast<float>(m_campaign.clock - m_timeLeftAt), 0.0f);
}

std::string PredationGame::PlanName()
{
    const CampaignState::Plan& plan = m_campaign.plan;
    if (!plan.set)
    {
        return {};
    }
    if (plan.toSystem)
    {
        const StarSystem* to = m_universe.System(plan.system);
        const Body* onward = to != nullptr ? to->Find(plan.body) : nullptr;
        return onward != nullptr ? onward->name : m_universe.Glance(SystemId::Unpack(plan.system)).name;
    }
    const StarSystem* system = CurrentSystem();
    const Body* body = system != nullptr ? system->Find(plan.body) : nullptr;
    if (body == nullptr)
    {
        return {};
    }
    if (body->kind != BodyKind::Station && plan.region >= 0 && plan.region < static_cast<int>(body->regions.size()))
    {
        return body->name + ", " + body->regions[static_cast<size_t>(plan.region)].designation;
    }
    return body->name;
}

bool PredationGame::RegionIsPort(const Body& body, int region) const
{
    if (region < 0 || region >= static_cast<int>(body.regions.size()))
    {
        return false;
    }
    const RegionKindDef* kind = m_universeData.RegionKind(body.regions[static_cast<size_t>(region)].kind);
    return kind != nullptr && kind->ship;
}

PredationGame::SkyState PredationGame::SkyState::Of(const Environment& environment)
{
    SkyState state;
    state.sunDirection = environment.sunDirection;
    state.skySunDirection = glm::length(environment.skySunDirection) > 1.0e-6f ? environment.skySunDirection : environment.sunDirection;
    state.sunColor = environment.sunColor;
    state.sunIntensity = environment.sunIntensity;
    state.ambientSky = environment.ambientSky;
    state.ambientGround = environment.ambientGround;
    state.fogColor = environment.fogColor;
    state.fogStart = environment.fogStart;
    state.fogEnd = environment.fogEnd;
    state.stars = environment.stars;
    state.skyAir = environment.skyAir;
    state.skyAirColor = environment.skyAirColor;
    state.sunDisc = environment.sunDisc;
    state.skySun = environment.skySun;
    state.planetRadius = environment.planetRadius;
    state.planetDirection = environment.planetDirection;
    return state;
}

void PredationGame::SetGroundSky(Environment& environment)
{
    // Under a sky, not in space
    m_spaceBodies.clear();
    const StarSystem* system = CurrentSystem();
    if (const Body* body = system != nullptr ? system->Find(m_groundBody) : nullptr)
    {
        SetSkyOver(*system, *body, m_groundRegion, environment);
    }
}

float PredationGame::RegionTemperature(const Body& body, const LandingRegion& region)
{
    // Far towards a pole, a good deal colder
    return body.temperature + (std::abs(region.latLon.x) > 55.0f ? -25.0f : 0.0f);
}

SiteMap::Look PredationGame::SiteLookHere(uint16_t seed)
{
    // The site the shuttle goes down to is on the body the ship is over
    SiteMap::Look look;
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    const std::string terrain = !m_siteTerrainPreview.empty() ? m_siteTerrainPreview : body != nullptr ? body->terrain : std::string();
    look.terrain = SiteTerrain::ShapeOf(terrain);
    look.dunes = terrain == "dunes";
    look.fauna = m_siteFaunaPreview;
    // Where there is work
    look.fauna.work = m_campaignOpen && m_campaign.travel.region >= 0 &&
                      (ContractAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) != nullptr ||
                       LeadAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) != nullptr);
    // Nothing lives on the settled world everyone starts from
    if (system != nullptr && StartingWorld(*system, m_campaign.body))
    {
        look.fauna.work = false;
        look.fauna.presence = look.fauna.presence < 0 ? 0 : look.fauna.presence;
        look.fauna.giant = look.fauna.giant < 0 ? 0 : look.fauna.giant;
    }
    look.flood = m_siteFloodPreview;
    look.floodLevel = m_siteFloodLevelPreview;
    if (SitePlan::InSpace(SitePlan::KindOf(seed)))
    {
        look.weather = "clear";
        look.weatherAmount = 0.0f;
        look.biome = "barren";
        look.airless = true;
        look.air = "none";
        look.temperature = -20.0f;
        look.water = SiteTerrain::Water::None;
        look.liquid = SiteMap::Look::Liquid::Water;
        return look;
    }
    const std::string biomeId = !m_siteBiomePreview.empty() ? m_siteBiomePreview : body != nullptr ? body->biome : std::string();
    if (biomeId.empty())
    {
        return look;
    }
    if (const BiomeDef* biome = m_universeData.Biome(biomeId))
    {
        look.ground = biome->siteGround;
        look.rock = biome->siteRock;
        look.surface = biome->surface;
        look.steep = biome->steepSurface;
        look.blend = biome->blendSurface;
        look.blendColour = biome->blendColour;
        look.blendShare = biome->blendShare;
        look.biome = biomeId;
        // A test's site, by its biome
        const bool neverAir = std::all_of(biome->atmospheres.begin(), biome->atmospheres.end(), [](const auto& kind) { return kind.first == "none"; });
        look.airless = m_siteBiomePreview.empty() ? body != nullptr && body->air <= 0.0f : neverAir;
        // Its air as the world has it
        if (m_siteBiomePreview.empty() && body != nullptr)
        {
            look.air = body->atmosphere;
        }
        else if (!biome->atmospheres.empty())
        {
            look.air = std::max_element(biome->atmospheres.begin(), biome->atmospheres.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
        }
    }
    // How warm it is there
    float temperature = body != nullptr ? body->temperature : 15.0f;
    if (body != nullptr && m_campaign.travel.region >= 0 && m_campaign.travel.region < static_cast<int>(body->regions.size()))
    {
        temperature = RegionTemperature(*body, body->regions[static_cast<size_t>(m_campaign.travel.region)]);
    }
    if (!m_siteBiomePreview.empty())
    {
        if (const BiomeDef* biome = m_universeData.Biome(m_siteBiomePreview))
        {
            temperature = std::clamp((biome->temperature.x + biome->temperature.y) * 0.5f, -80.0f, 80.0f);
        }
    }
    if (!std::isnan(m_siteTemperaturePreview))
    {
        temperature = m_siteTemperaturePreview;
    }
    // Its water: the sea over all of it on an ocean world
    {
        const bool coast = body != nullptr && m_campaign.travel.region >= 0 && m_campaign.travel.region < static_cast<int>(body->regions.size()) &&
                           body->regions[static_cast<size_t>(m_campaign.travel.region)].designation.find("COAST") != std::string::npos;
        look.water = look.biome == "oceanic"                 ? SiteTerrain::Water::Seabed
                     : terrain == "islands"                  ? SiteTerrain::Water::Island
                     : coast                                 ? SiteTerrain::Water::Coast
                     : look.biome == "temperate" || look.biome == "jungle" || look.biome == "volcanic" || look.biome == "toxic" || look.biome == "frozen"
                         ? SiteTerrain::Water::Lakes
                                                             : SiteTerrain::Water::None;
        // No lakes nor sea on an airless world
        if (look.airless)
        {
            look.water = SiteTerrain::Water::None;
        }
        if (m_siteWaterPreview == "none" || m_siteWaterPreview == "lakes" || m_siteWaterPreview == "coast" || m_siteWaterPreview == "island" ||
            m_siteWaterPreview == "seabed")
        {
            look.water = m_siteWaterPreview == "lakes"    ? SiteTerrain::Water::Lakes
                         : m_siteWaterPreview == "coast"  ? SiteTerrain::Water::Coast
                         : m_siteWaterPreview == "island" ? SiteTerrain::Water::Island
                         : m_siteWaterPreview == "seabed" ? SiteTerrain::Water::Seabed
                                                          : SiteTerrain::Water::None;
        }
        const bool lakes = look.water == SiteTerrain::Water::Lakes;
        const bool seabed = look.water == SiteTerrain::Water::Seabed;
        look.temperature = temperature;
        look.liquid = lakes && look.biome == "volcanic" ? SiteMap::Look::Liquid::Lava
                      : lakes && look.biome == "toxic"  ? SiteMap::Look::Liquid::Acid
                      : !seabed && (look.biome == "frozen" || temperature < kFreezes) ? SiteMap::Look::Liquid::Ice
                                                                                       : SiteMap::Look::Liquid::Water;
        // Along the sea, a beach
        const bool sea = look.water == SiteTerrain::Water::Coast || look.water == SiteTerrain::Water::Island || seabed;
        if (sea && look.surface != "sand" && look.surface != "snow_02")
        {
            if (look.blend != "sand")
            {
                look.blend = "sand";
                // Black sand on a volcanic world's shore
                look.blendColour = look.biome == "volcanic" ? glm::vec3(0.07f, 0.065f, 0.06f) : glm::vec3(0.36f, 0.31f, 0.22f);
                look.blendShare = 0.14f;
            }
            look.blendShore = 1.4f;
        }
        else if (look.water == SiteTerrain::Water::Lakes)
        {
            look.blendShore = 1.0f;
        }
    }
    if (system != nullptr && body != nullptr)
    {
        look.signs = RegionSigns(*system, m_campaign.body, m_campaign.travel.region);
    }
    if (m_siteSignsPreview >= 0.0f)
    {
        look.signs = m_siteSignsPreview;
    }
    look.weather = "none";
    look.weatherAmount = 0.0f;
    // Its weather
    std::string weatherId = body != nullptr ? body->weather : std::string();
    bool air = body != nullptr && body->air > 0.015f;
    if (!m_siteBiomePreview.empty())
    {
        if (const BiomeDef* biome = m_universeData.Biome(m_siteBiomePreview))
        {
            float most = 0.0f;
            for (const auto& [id, weight] : biome->weathers)
            {
                if (weight > most)
                {
                    most = weight;
                    weatherId = id;
                }
            }
            air = air || !biome->weathers.empty();
        }
    }
    if (const WeatherDef* weather = m_universeData.Weather(weatherId); weather != nullptr && air)
    {
        look.weather = weather->particles;
        look.weatherAmount = weather->intensity;
        if (look.weather == "rain" && temperature < kFreezes)
        {
            look.weather = "snow";
        }
        else if (look.weather == "snow" && temperature > 3.0f)
        {
            look.weather = "rain";
        }
    }
    return look;
}

uint16_t PredationGame::SiteSeedOf(const LandingRegion& region)
{
    return SitePlan::SeedFor(SiteSeed(region.seed), SiteKindOf(region));
}

std::string PredationGame::RegionRead(const LandingRegion& region) const
{
    const RegionKindDef* kind = m_universeData.RegionKind(region.kind);
    const uint16_t seed = SiteSeedOf(region);
    const MissionPlan::Kind mission = MissionPlan::KindFor(seed);
    const bool other = mission == MissionPlan::Kind::Activate || mission == MissionPlan::Kind::Revive;
    std::string read = kind != nullptr ? (other ? kind->readOther : kind->read) : std::string();
    // What the place is for, from its seed alone
    const std::string key = "{type}";
    if (const size_t at = read.find(key); at != std::string::npos)
    {
        read.replace(at, key.size(), std::string(SitePlan::TypeName(SitePlan::TypeOf(seed, SitePlan::KindOf(seed)))) + (SitePlan::Underground(seed) ? ", underground" : ""));
    }
    return read;
}

bool PredationGame::StartingWorld(const StarSystem& system, int body) const
{
    return system.id == m_universe.Home() && body == system.hub;
}

float PredationGame::RegionSigns(const StarSystem& system, int body, int region) const
{
    if (StartingWorld(system, body))
    {
        return 0.0f;
    }
    // By the place, so the same for everyone and every visit
    uint64_t h = system.id.Packed() * 0x9E3779B97F4A7C15ull ^ static_cast<uint64_t>(body + 1) * 0xBF58476D1CE4E5B9ull ^
                 static_cast<uint64_t>(region + 7) * 0x94D049BB133111EBull;
    h ^= h >> 31;
    h *= 0xD6E8FEB86659FD93ull;
    h ^= h >> 29;
    const float spread = static_cast<float>((h >> 24) & 0xFFFFull) / 65536.0f;
    const float out = glm::distance(m_universe.SystemPosition(system.id), m_universe.SystemPosition(m_universe.Home()));
    return std::clamp(0.12f + 0.8f * out / std::max(m_universeData.signFullDistance, 1.0f) + (spread - 0.5f) * 0.15f, 0.08f, 1.0f);
}

float PredationGame::ComplicationBudget()
{
    if (m_sessionMode == SessionMode::Client && m_hostBudgetSet)
    {
        return m_hostBudget;
    }
    if (!m_campaignOpen || m_campaign.body < 0 || m_campaign.travel.region < 0 || !m_siteBiomePreview.empty())
    {
        return -1.0f;
    }
    const StarSystem* system = m_universe.System(m_campaign.system);
    const Body* world = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    if (world == nullptr || m_campaign.travel.region >= static_cast<int>(world->regions.size()) ||
        (SiteSeedOf(world->regions[static_cast<size_t>(m_campaign.travel.region)]) != m_facility.Seed() && SiteSeedOf(world->regions[static_cast<size_t>(m_campaign.travel.region)]) != m_shipOrbiting))
    {
        return -1.0f;
    }
    // The set contracts that begin a campaign
    const CampaignState::Contract* contract = ContractAt(m_campaign.system, m_campaign.body, m_campaign.travel.region);
    if (contract != nullptr && contract->set >= 0)
    {
        return 1.0f;
    }
    // Further out, more
    return 1.5f + 4.0f * RegionSigns(*system, m_campaign.body, m_campaign.travel.region);
}

int PredationGame::RegionRisk(const StarSystem& system, int body, int region) const
{
    const Body* world = system.Find(body);
    if (world == nullptr || region < 0 || region >= static_cast<int>(world->regions.size()))
    {
        return 1;
    }
    const LandingRegion& area = world->regions[static_cast<size_t>(region)];
    Difficulty::Inputs in;
    in.kind = SiteKindOf(area);
    in.charted = area.charted;
    in.signs = RegionSigns(system, body, region);
    in.air = world->air > 0.015f;
    if (const WeatherDef* weather = in.air ? m_universeData.Weather(world->weather) : nullptr)
    {
        const std::string& w = world->weather;
        const bool storm = w == "storm" || w == "blizzard" || w == "sandstorm" || w == "ash_storm";
        in.weather = std::clamp(std::max({weather->intensity, 1.0f - weather->visibility, storm ? 0.8f : 0.0f}), 0.0f, 1.0f);
    }
    in.temperature = RegionTemperature(*world, area);
    in.night = system.SunHeight(body, area.latLon, m_campaign.clock) < 0.0f;
    if (RegionInSpace(*world, region))
    {
        // Indoors, wherever it is going round
        in.air = !SitePlan::Dead(SiteSeedOf(area));
        in.weather = 0.0f;
        in.temperature = 15.0f;
        in.night = false;
    }
    // Work there only with a contract or a finding
    in.work = !m_campaignOpen || ContractAt(system.id.Packed(), body, region) != nullptr || LeadAt(system.id.Packed(), body, region) != nullptr;
    return Difficulty::Rate(in);
}

SitePlan::SiteKind PredationGame::SiteKindOf(const LandingRegion& region)
{
    return region.kind == "outpost"   ? SitePlan::SiteKind::Station
           : region.kind == "survey"  ? SitePlan::SiteKind::Survey
           : region.kind == "wreck"   ? SitePlan::SiteKind::Wreck
           : region.kind == "signal"  ? SitePlan::SiteKind::Signal
           : region.kind == "hulk"      ? SitePlan::SiteKind::Hulk
           : region.kind == "drifter"   ? SitePlan::SiteKind::Drifter
           : region.kind == "freighter" ? SitePlan::SiteKind::Freighter
                                      : SitePlan::SiteKind::Facility;
}

float PredationGame::LocalHour(const StarSystem& system, const Body& body, int region)
{
    if (region < 0 || region >= static_cast<int>(body.regions.size()))
    {
        return 12.0f;
    }
    // As SetSkyOver
    const glm::vec3 up = AreaOnGlobe(body.regions[static_cast<size_t>(region)]);
    glm::vec3 east = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), up);
    east = glm::length(east) > 1.0e-4f ? glm::normalize(east) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 sun = SunOverBody(system, body);
    const float angle = std::atan2(glm::dot(sun, east), glm::dot(sun, up));
    return std::fmod(12.0f - angle / glm::two_pi<float>() * 24.0f + 24.0f, 24.0f);
}

void PredationGame::SetSkyOver(const StarSystem& system, const Body& body, int region, Environment& environment)
{
    if (region < 0 || region >= static_cast<int>(body.regions.size()))
    {
        return;
    }
    // Where the star is from the place
    const glm::vec3 up = AreaOnGlobe(body.regions[static_cast<size_t>(region)]);
    glm::vec3 east = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), up);
    east = glm::length(east) > 1.0e-4f ? glm::normalize(east) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 north = glm::cross(up, east);
    // A direction in the body's frame, over the place
    const auto overHere = [&](const glm::vec3& d) { return glm::normalize(glm::vec3(glm::dot(d, east), glm::dot(d, up), -glm::dot(d, north))); };
    const glm::vec3 towardsSun = overHere(SunOverBody(system, body));
    const float height = towardsSun.y;
    const float low = 1.0f - glm::smoothstep(0.04f, 0.4f, height);
    const float air = std::clamp(body.air, 0.0f, 1.0f);
    glm::vec3 ground{0.4f};
    if (const BiomeDef* biome = m_universeData.Biome(body.biome))
    {
        ground = biome->siteGround;
    }

    for (glm::vec4& other : environment.skyBodies)
    {
        other = glm::vec4(0.0f);
    }
    environment.planetRadius = 0.0f;
    environment.skySun = 1.0f;
    // Its own star's light
    const glm::vec3 starLight = glm::mix(m_debugCompanion == 1 ? glm::vec3(1.0f, 0.81f, 0.71f) : system.LightColor(), glm::vec3(1.0f), 0.08f);

    // A ringed world's own rings, over its ground
    environment.ownRings = glm::vec4(0.0f);
    if (body.rings.y > 0.0f && body.parent < 0)
    {
        environment.planet = LookOf(body);
        environment.ownRings = glm::vec4(overHere(glm::vec3(0.0f, 1.0f, 0.0f)), 1.0f);
    }

    constexpr float kEarthRadiusAu = 4.26e-5f;
    const double clock = m_campaign.clock;
    const glm::dvec3 here = system.PositionD(body.index, clock);
    const double fromStar = std::max(glm::length(here), 1.0e-4);
    environment.sunDisc = std::clamp(static_cast<float>(0.00465 * static_cast<double>(std::max(system.starRadius, 0.05f)) / fromStar), 0.0012f, 0.06f);
    environment.eclipse = 0.0f;
    environment.sunHider = glm::vec4(0.0f);
    const auto hides = [&](const glm::vec3& way, float angle)
    {
        const float hidden = PlanetLand::SunHidden(environment.sunDisc, angle, std::acos(std::clamp(glm::dot(way, towardsSun), -1.0f, 1.0f)));
        if (hidden > environment.eclipse)
        {
            environment.eclipse = hidden;
            environment.sunHider = glm::vec4(way, angle);
        }
    };
    // A second sun, where the system has a companion star
    environment.secondSun = glm::vec4(0.0f);
    environment.secondSunColor = glm::vec4(0.0f);
    environment.secondSunShare = glm::vec3(0.0f);
    float farLight = 0.0f; // what a far one gives the night
    if (system.HasCompanion() && m_debugCompanion == 0)
    {
        const glm::dvec3 apart = glm::dvec3(system.CompanionAt(clock)) - here;
        const double distance = std::max(glm::length(apart), 1.0e-4);
        const glm::vec3 way = overHere(system.Over(body.index, glm::vec3(apart / distance), clock));
        constexpr float kSunRadiusAu = 0.00465f;
        const bool close = system.companionApart < 1.0f;
        const float first = std::max(system.luminosity - (close ? system.companionLuminosity : 0.0f), 0.001f);
        const double fromFirst = std::max(glm::length(here), 1.0e-4);
        const float ratio = system.companionLuminosity / first * static_cast<float>((fromFirst * fromFirst) / (distance * distance));
        environment.secondSun = glm::vec4(way, std::max(system.companionRadius * kSunRadiusAu / static_cast<float>(distance), 0.0006f));
        environment.secondSunColor = glm::vec4(glm::mix(system.companionColor, glm::vec3(1.0f), 0.08f), 0.55f * std::clamp(ratio, 0.012f, 1.0f));
        farLight = close ? 0.0f : 0.9f * std::pow(std::min(ratio, 1.0f), 0.25f);
        environment.secondSunShare = glm::mix(system.companionColor, glm::vec3(1.0f), 0.08f) * system.SecondShare() / starLight;
    }
    // Or, to look at
    if (m_debugCompanion != 0)
    {
        PreviewCompanion(environment, overHere(SunOverBody(system, body)), starLight);
        farLight = m_debugCompanion == 1 ? 0.0f : 0.25f;
    }
    glm::vec3 nightWay = glm::normalize(glm::vec3(0.25f, 1.0f, 0.15f));
    float nightLight = 0.05f;
    glm::vec3 nightColour = glm::vec3(0.62f, 0.72f, 1.0f);
    int discs = 0;
    for (const Body& other : system.bodies)
    {
        if (other.index == body.index || (other.parent != body.index && body.parent != other.index &&
                                          !(body.parent >= 0 && other.parent == body.parent)) ||
            other.kind == BodyKind::Station)
        {
            continue;
        }
        const glm::dvec3 there = system.PositionD(other.index, clock);
        const glm::dvec3 apart = there - here;
        const double distance = glm::length(apart);
        if (distance < 1.0e-12)
        {
            continue;
        }
        const float angle = static_cast<float>(std::asin(std::min(static_cast<double>(std::max(other.radius, 0.02f) * kEarthRadiusAu) / distance, 0.95)));
        const glm::vec3 way = overHere(system.Over(body.index, glm::vec3(apart / distance), clock));
        // How much of its face is lit, seen from here
        const glm::vec3 fromItToStar = glm::normalize(glm::vec3(-there));
        const float lit = 0.5f * (1.0f + glm::dot(fromItToStar, glm::vec3(-apart / distance)));
        const glm::vec3 colour = glm::mix(other.groundA, other.cloudColor, other.clouds * 0.6f);
        if (other.index == body.parent && angle > 0.01f)
        {
            environment.planetDirection = way;
            environment.planetRadius = angle;
            environment.planet = LookOf(other);
            environment.planetAirWarm = 0.0f;
        }
        else if (discs < Environment::kSkyBodies)
        {
            environment.skyBodies[discs * 2] = glm::vec4(way, angle);
            environment.skyBodies[discs * 2 + 1] = glm::vec4(colour, other.air);
            ++discs;
        }
        hides(way, angle);
        const float light = 0.9f * lit * glm::smoothstep(0.002f, 0.14f, angle) * glm::smoothstep(-0.02f, 0.12f, way.y);
        if (light > nightLight)
        {
            nightLight = light;
            nightWay = way;
            nightColour = glm::mix(glm::vec3(0.62f, 0.72f, 1.0f), colour, 0.35f);
        }
    }
    // One to look at
    if (m_debugEclipse > 0.0f)
    {
        const glm::vec3 aside = glm::normalize(glm::cross(towardsSun, glm::vec3(0.0f, 1.0f, 0.01f)));
        const float angle = environment.sunDisc * 1.06f;
        const glm::vec3 way = glm::normalize(towardsSun + aside * ((1.0f - m_debugEclipse) * 2.06f * environment.sunDisc));
        const int slot = std::min(discs, Environment::kSkyBodies - 1);
        environment.skyBodies[slot * 2] = glm::vec4(way, angle);
        environment.skyBodies[slot * 2 + 1] = glm::vec4(0.4f, 0.38f, 0.36f, 0.0f);
        discs = slot + 1;
        hides(way, angle);
    }
    // Under another world's shadow day falls away almost to night
    const float day = glm::smoothstep(-0.12f, 0.2f, height) * glm::mix(0.035f, 1.0f, std::sqrt(1.0f - environment.eclipse));
    // By the light of a far second sun, once this one is down
    farLight *= glm::smoothstep(-0.02f, 0.12f, environment.secondSun.y);
    if (farLight > nightLight)
    {
        nightLight = farLight;
        nightWay = glm::vec3(environment.secondSun);
        nightColour = glm::mix(glm::vec3(environment.secondSunColor), glm::vec3(1.0f), 0.2f);
    }
    nightLight = std::min(nightLight, 0.5f) * (1.0f - 0.7f * body.clouds);

    // The ship, in orbit of this world
    if (discs < Environment::kSkyBodies && m_campaign.body == body.index && !m_campaign.travel.underway && !m_campaign.landed)
    {
        glm::vec3 out;
        glm::vec3 along;
        Travel::OrbitFrame(m_campaign, system, body.index, clock, out, along);
        const float orbitUp = Travel::OrbitRadius(body) / (std::max(body.radius, 0.02f) * kEarthRadiusAu);
        const glm::vec3 apart = system.Over(body.index, out, clock) * orbitUp - up;
        const glm::vec3 way = overHere(apart);
        if (way.y > 0.0f)
        {
            // Its distance in kilometres
            const float distance = glm::length(apart) * std::max(body.radius, 0.02f) * 6371.0f;
            const float bright = std::clamp(1500.0f / std::max(distance, 1.0f), 0.25f, 2.0f);
            environment.skyBodies[discs * 2] = glm::vec4(way * bright, 1.0e-6f);
            environment.skyBodies[discs * 2 + 1] = glm::vec4(0.9f, 0.92f, 0.95f, 0.0f);
            ++discs;
        }
    }

    // The light on the ground
    const float sunUp = glm::smoothstep(-0.1f, 0.12f, height);
    // The sun's light through the air, low down
    const float elevation = glm::degrees(std::asin(std::clamp(height, -1.0f, 1.0f)));
    const float mass = 1.0f / (std::max(height, 0.0f) + 0.50572f * std::pow(std::max(elevation + 6.07995f, 0.5f), -1.6364f));
    // Its sky's colour is a soft one
    glm::vec3 scattered = glm::pow(glm::max(body.airColor, glm::vec3(0.02f)), glm::vec3(2.5f));
    scattered /= (scattered.r + scattered.g + scattered.b) / 3.0f;
    const glm::vec3 through = glm::exp(-scattered * (0.16f * std::clamp(air, 0.0f, 3.0f) * std::min(mass, 40.0f)));
    const float throughMost = std::max(std::max(through.r, through.g), std::max(through.b, 1.0e-4f));
    const glm::vec3 sunColour = starLight * (through / throughMost);
    // Bright, not blinding
    const float reaching = static_cast<float>(static_cast<double>(std::max(system.luminosity, 0.001f)) / (fromStar * fromStar));
    // Dimmer the more air it comes through
    const float sunLight = 3.6f * day * glm::mix(1.0f, std::sqrt(throughMost), 0.6f) * (1.0f - 0.35f * body.clouds) * (1.0f - 0.2f * glm::smoothstep(0.2f, 1.0f, air)) *
                           std::clamp(std::pow(reaching, 0.2f), 0.7f, 1.35f);
    const glm::vec3 between = nightWay * (1.0f - sunUp) + towardsSun * sunUp + glm::vec3(0.0f, 1.2f * sunUp * (1.0f - sunUp), 0.0f);
    environment.sunDirection = -glm::normalize(between);
    environment.skySunDirection = -towardsSun;
    environment.sunColor = glm::mix(nightColour * starLight, sunColour, sunUp);
    environment.sunIntensity = glm::mix(nightLight, sunLight, sunUp);
    environment.secondSunShare = glm::clamp(environment.secondSunShare * sunUp, glm::vec3(0.0f), glm::vec3(1.0f));
    const float nightGlow = nightLight * (1.0f - sunUp);

    if (air < 0.015f)
    {
        // No air at all
        environment.sunIntensity *= 0.8f;
        environment.stars = 1.0f;
        environment.ambientSky = glm::vec3(0.022f, 0.025f, 0.034f) + ground * sunLight * 0.03f + nightColour * nightGlow * 0.12f;
        environment.ambientGround = ground * (0.05f * sunLight + 0.1f * nightGlow) + glm::vec3(0.01f);
        environment.fogColor = glm::vec3(0.0f);
        environment.fogStart = 3000.0f;
        environment.fogEnd = 9000.0f;
        return;
    }
    // Any air at all lights the sky by day
    const float thick = glm::smoothstep(0.015f, 0.2f, air);
    environment.skyAir = std::max(thick, 0.25f);
    environment.skyAirColor = body.airColor;
    // Through air, not until the sun is well down
    const float dark = std::max(glm::mix(1.0f - day * 0.6f, glm::smoothstep(-0.06f, -0.27f, height), thick), 0.35f * glm::smoothstep(0.96f, 1.0f, environment.eclipse));
    environment.stars = std::clamp(dark * (1.0f - 0.8f * body.clouds), 0.0f, 1.0f);
    // Night not black
    const glm::vec3 night = glm::vec3(0.045f, 0.054f, 0.078f) + nightColour * nightGlow * 0.12f;
    glm::vec3 daySky = body.airColor * (0.3f + 0.25f * air) * glm::mix(0.55f, 1.0f, thick);
    // White ground throws the sun back up, and the shade on it is paler
    const float white = glm::smoothstep(0.55f, 0.75f, std::min({ground.r, ground.g, ground.b}));
    daySky = glm::mix(daySky, glm::vec3(glm::dot(daySky, glm::vec3(0.2126f, 0.7152f, 0.0722f))) * sunColour * 1.1f, 0.4f * white);
    environment.ambientSky = glm::mix(night, daySky, day);
    const glm::vec3 haze = glm::mix(body.airColor, ground, 0.2f) * glm::mix(0.6f, 0.42f, low);
    // The haze round the horizon in the low sun's light
    environment.fogColor = glm::mix(night * 0.8f, glm::mix(haze, haze * glm::mix(glm::vec3(1.0f), 1.6f * through / throughMost, 0.75f), low), day);
    environment.ambientGround = ground * (0.12f * day + 0.05f * sunLight + 0.1f * nightGlow) + glm::vec3(0.018f, 0.02f, 0.026f);
    // How far anybody can see
    float visibility = 1.0f;
    if (const WeatherDef* weather = m_universeData.Weather(body.weather))
    {
        visibility *= weather->visibility;
    }
    if (const AtmosphereDef* atmosphere = m_universeData.Atmosphere(body.atmosphere))
    {
        visibility *= atmosphere->visibility;
    }
    // As far as a site's
    environment.fogStart = 60.0f * visibility;
    environment.fogEnd = std::clamp(4500.0f * visibility, 800.0f, 6500.0f);
}

} // namespace pred
