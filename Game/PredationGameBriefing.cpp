// Orders, and the briefing

#include "Game/PredationGame.h"

#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Render/TextureLibrary.h"
#include "Game/Campaign/Travel.h"
#include "Game/World/BriefingPicture.h"
#include "Game/World/ScreenCanvas.h"
#include "Game/World/ScreenHousing.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/common.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pred
{
namespace
{
constexpr std::array<float, 3> kRedrawEvery{1.0f / 25.0f, 1.0f / 25.0f, 0.25f}; // The helm's is words
// Heard and subtitled within this of the screens
constexpr float kBriefingHeard = 30.0f;

using BriefingPicture::kAccent;
using BriefingPicture::kBack;
using BriefingPicture::kFaintLine;
using BriefingPicture::kHigh;
using BriefingPicture::kSoft;
using BriefingPicture::kText;
using BriefingPicture::kWarn;
using BriefingPicture::kWide;
static_assert(ShipMap::kBriefingAspect == static_cast<float>(BriefingPicture::kHigh) / static_cast<float>(BriefingPicture::kWide));

float RandomBetween(float lo, float hi)
{
    const auto now = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    const float unit = static_cast<float>((now * 6364136223846793005ull + 1442695040888963407ull) >> 40) / static_cast<float>(1ull << 24);
    return lo + (hi - lo) * unit;
}

std::string Upper(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

// A flat panel facing +z, its picture the whole of a texture
MeshData ScreenQuad(float width, float height)
{
    MeshData mesh;
    const float w = width * 0.5f;
    const float h = height * 0.5f;
    const glm::vec3 normal{0.0f, 0.0f, 1.0f};
    mesh.vertices.push_back(MeshVertex{{-w, h, 0.0f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{w, h, 0.0f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{w, -h, 0.0f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{-w, -h, 0.0f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 3, 2, 0, 2, 1, 0, 1, 2, 0, 2, 3};
    return mesh;
}

} // namespace

void PredationGame::LoadBriefing()
{
    std::string error;
    if (!m_briefingScript.LoadFromFile(Paths::AssetsRoot() / "Data" / "briefing.json", &error))
    {
        PRED_LOG_WARN(Gameplay, "Briefing script: {} (the built-in one is used)", error);
    }
}

void PredationGame::BuildBriefingScreens()
{
    // One screen in two halves, each its own picture
    MeshLibrary& meshes = m_app->GetMeshes();
    float width = 2.4f;
    m_ship.BriefingScreen(0, width);
    const float height = width * static_cast<float>(kHigh) / static_cast<float>(kWide);
    const MeshHandle quad = meshes.Upload(ScreenQuad(width, height), "briefing_screen");
    TextureLibrary& textures = m_app->GetTextures();
    for (int i = 0; i < 2; ++i)
    {
        m_briefingTextures[i] = textures.CreateDynamic(kWide, kHigh, "briefing_screen_" + std::to_string(i));
        Transform at;
        const CinePose pose = m_ship.BriefingScreen(i, width);
        at.position = pose.position;
        at.rotation = pose.rotation;
        Material material = Material::Diffuse(glm::vec3(1.0f), 0.3f);
        material.baseColorTexture = m_briefingTextures[i];
        material.emissive = glm::vec3(1.25f);
        material.emissiveTextured = true;
        MakeScreenGlass(material);
        m_briefingScreens[i] = m_scene.CreateMeshEntity("briefing_screen", at, quad, material);
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_briefingScreens[i]))
        {
            renderer->castsShadow = false;
        }
    }
    Transform whole;
    whole.position = (m_ship.BriefingScreen(0, width).position + m_ship.BriefingScreen(1, width).position) * 0.5f;
    whole.rotation = m_ship.BriefingScreen(0, width).rotation;
    AddScreenHousing(m_scene, meshes, whole, {width, height * 2.0f}, ScreenHousingStyle{0.06f, 0.085f, 0.045f, true});
    m_briefingDrawnAt.fill(-10.0f);
}

void PredationGame::ClearOrders()
{
    m_order = OrderState::None;
    m_orderSite = 0;
    m_briefingAt = 0.0f;
    m_briefingCue = 0;
}

void PredationGame::PrepareBriefing(uint16_t site)
{
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    const Body* world = system != nullptr ? system->Find(m_campaign.body) : nullptr;
    // The host's word on it, for a client whose campaign may not have caught up
    const int hazard = m_sessionMode == SessionMode::Client && m_hostHazard > 0 ? m_hostHazard : world != nullptr ? RegionRisk(*system, m_campaign.body, m_campaign.travel.region) : 1;
    const SiteTerrain::Water water = SiteLookHere().water;
    // Made again when anything it is made from has changed
    const std::string made = std::to_string(site) + "|" + CampaignState::RegionKey(m_campaign.system, m_campaign.body, m_campaign.travel.region) + "|" + std::to_string(hazard) + "|" +
                             std::to_string(ComplicationBudget()) + "|" + std::to_string(SensorTier()) + "|" + std::to_string(static_cast<int>(water)) + (world != nullptr ? "|" : "");
    if (site == 0 || (site == m_briefingFor && made == m_briefingMade))
    {
        return;
    }
    const bool again = site == m_briefingFor;
    m_briefingFor = site;
    m_briefingMade = made;
    m_briefingPlan = SitePlan::Generate(site, water == SiteTerrain::Water::Seabed); // On the sea's floor as it will be built
    m_briefingFacts = BriefingFacts{};
    // In a campaign, the place by its own names and weather
    if (m_campaignOpen)
    {
        const SiteTitle place = PlaceTitle();
        m_briefingFacts.title = TitleFrom(place.planet, place.site);
        m_briefingFacts.conditions = PlaceConditions(m_briefingPlan.sky.fogEnd);
    }
    else
    {
        m_briefingFacts.title = m_siteNames.For(site);
        m_briefingFacts.conditions = ConditionsFor(site, m_briefingPlan.sky.fogEnd);
    }
    MissionPlan briefed = MissionPlan::Generate(m_briefingPlan, site, ComplicationBudget());
    briefed.mapGiven = briefed.mapGiven || SensorTier() >= 3;
    m_briefingFacts.mapGiven = briefed.mapGiven;
    m_briefingFacts.mission = Objectives::TemplateFor(briefed.kind);
    m_briefingFacts.variant = Objectives::VariantOf(briefed);
    m_briefingFacts.kit = briefed.KitWanted();
    m_briefingFacts.hazard = hazard;
    m_briefingFacts.space = m_briefingPlan.InSpace();
    if (world != nullptr)
    {
        const BiomeDef* biome = m_universeData.Biome(world->biome);
        const AtmosphereDef* air = m_universeData.Atmosphere(world->atmosphere);
        m_briefingFacts.climate = Upper((biome != nullptr ? biome->name : std::string()) + (air != nullptr ? ", " + air->name + " atmosphere" : std::string()));
    }
    m_briefingTimeline = BuildBriefing(m_briefingScript, m_briefingFacts, [this](const std::string& clip)
                                       {
                                           const SoundVariants& sound = Sounds(clip);
                                           return sound.ids.empty() ? -1.0f : m_app->GetAudio().SecondsOf(sound.ids.front());
                                       });
    // Under way already: on from the same moment
    if (again && m_order == OrderState::Briefing)
    {
        m_briefingCue = 0;
        while (m_briefingCue < m_briefingTimeline.cues.size() && m_briefingTimeline.cues[m_briefingCue].at < m_briefingAt)
        {
            ++m_briefingCue;
        }
    }
}

void PredationGame::IssueOrder(uint16_t site)
{
    if (site == 0)
    {
        site = static_cast<uint16_t>(1 + static_cast<int>(RandomBetween(0.0f, 65534.0f)));
    }
    m_orderSite = site;
    m_order = OrderState::Incoming;
    PrepareBriefing(site);
    PRED_LOG_INFO(Gameplay, "Orders in: site {}", site);
}

void PredationGame::StartBriefing(int part)
{
    if (m_order != OrderState::Incoming && m_order != OrderState::Ready && m_order != OrderState::Briefing)
    {
        return;
    }
    PrepareBriefing(m_orderSite);
    m_order = OrderState::Briefing;
    m_briefingShown = {};
    const auto& parts = m_briefingTimeline.parts;
    JumpBriefing(part > 0 && part < static_cast<int>(parts.size()) ? parts[static_cast<size_t>(part)].from : 0.0f);
    PRED_LOG_INFO(Gameplay, "Briefing for site {}: {:.0f} s, from {:.0f} s", m_orderSite, m_briefingTimeline.length, m_briefingAt);
}

void PredationGame::JumpBriefing(float to)
{
    m_app->GetAudio().Stop(m_briefingVoice);
    m_briefingVoice = kInvalidVoice;
    m_briefingAt = to;
    m_briefingCue = 0;
    while (m_briefingCue < m_briefingTimeline.cues.size() && m_briefingTimeline.cues[m_briefingCue].at < to - 0.05f)
    {
        ++m_briefingCue;
    }
}

void PredationGame::UpdateCampaignBriefing()
{
    // The host: orders come in once the ship is over an area with work
    if (!m_campaignOpen || !IsAuthority())
    {
        return;
    }
    const bool work = m_shipReady && m_shipOrbiting != 0 && m_campaign.travel.region >= 0 &&
                      (ContractAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) != nullptr ||
                       LeadAt(m_campaign.system, m_campaign.body, m_campaign.travel.region) != nullptr);
    if (work && m_orderSite != m_shipOrbiting)
    {
        m_orderSite = m_shipOrbiting;
        m_order = OrderState::Incoming;
        m_briefingAt = 0.0f;
        m_briefingCue = 0;
        PRED_LOG_INFO(Gameplay, "Orders in for site {}: the briefing waits in the briefing room", m_orderSite);
        SendShipState();
    }
    else if (!work && m_order != OrderState::None && m_shipTravel <= 0.0f)
    {
        ClearOrders();
        SendShipState();
    }
}

void PredationGame::UpdateOrders(float dt)
{
    if (m_order != OrderState::None && std::fmod(m_orderClock, 0.5f) + dt >= 0.5f)
    {
        PrepareBriefing(m_orderSite);
    }
    m_orderClock += dt;
    UpdateCampaignBriefing();
    const bool aboard = m_screen == Screen::Playing && m_map == MapChoice::Ship;
    // The chime, wherever anybody is aboard, as soon as orders come in
    if (m_order == OrderState::Incoming && m_orderHeard != m_orderSite)
    {
        m_orderHeard = m_orderSite;
        if (aboard)
        {
            Say("transmission");
            Say("orders", 1.6f);
        }
    }
    float screenWidth = 0.0f;
    const glm::vec3 screensAt = (m_ship.BriefingScreen(0, screenWidth).position + m_ship.BriefingScreen(1, screenWidth).position) * 0.5f;
    if (m_order == OrderState::Briefing)
    {
        PrepareBriefing(m_orderSite);
        const BriefingTimeline::Part* before = m_briefingAt > 0.0f ? m_briefingTimeline.PartAt(m_briefingAt) : nullptr;
        m_briefingAt += dt;
        const bool heard = aboard && !m_cine.Active();
        if (heard && m_briefingTimeline.PartAt(m_briefingAt) != before)
        {
            PlayNamed("World/terminal_beep", screensAt, 0.5f, 0.8f, true);
        }
        // The voice from the screens, each recording as its moment comes
        while (m_briefingCue < m_briefingTimeline.cues.size() && m_briefingTimeline.cues[m_briefingCue].at <= m_briefingAt)
        {
            const std::string& clip = m_briefingTimeline.cues[m_briefingCue].clip;
            const SoundVariants& sound = Sounds(clip);
            // Late by more than a moment
            if (heard && !sound.ids.empty() && m_briefingAt - m_briefingTimeline.cues[m_briefingCue].at < 0.3f)
            {
                m_briefingVoice = PlaySound(sound.ids.front(), screensAt, 1.0f, 1.0f, true);
            }
            ++m_briefingCue;
        }
        const bool near = heard && glm::distance(m_renderEye, screensAt) < kBriefingHeard;
        if (const BriefingTimeline::Caption* caption = m_briefingTimeline.CaptionAt(m_briefingAt); caption != nullptr && near)
        {
            m_subtitle = caption->text;
            m_subtitleLeft = std::max(caption->to - m_briefingAt, 0.1f);
        }
        if (m_briefingAt >= m_briefingTimeline.length)
        {
            // The host says when it is over
            if (m_sessionMode == SessionMode::Client)
            {
                m_briefingAt = std::max(m_briefingTimeline.length - 0.01f, 0.0f);
            }
            else
            {
                m_order = OrderState::Ready;
                SendShipState();
            }
        }
    }
    // The room's lamps turned down while it plays
    m_briefingDim = glm::mix(m_briefingDim, m_order == OrderState::Briefing && aboard ? 0.3f : 1.0f, 1.0f - std::exp(-2.5f * dt));
    m_ship.DimBriefing(m_briefingDim);
    // The briefing is played where it is watched
    for (const Entity screen : m_briefingPlay)
    {
        if (Interactable* play = m_interactions.Find(screen))
        {
            play->enabled = aboard && !m_cine.Active() && m_order == OrderState::Incoming;
        }
    }
    // Its parts, but for its last
    const int parts = std::clamp(static_cast<int>(m_briefingTimeline.parts.size()) - 1, 0, kBriefingParts);
    const bool pick = aboard && !m_cine.Active() && m_briefingFor == m_orderSite && (m_order == OrderState::Briefing || m_order == OrderState::Ready);
    for (int i = 0; i < kBriefingParts; ++i)
    {
        Interactable* part = m_interactions.Find(m_briefingParts[static_cast<size_t>(i)]);
        if (part == nullptr)
        {
            continue;
        }
        part->enabled = pick && i < parts;
        if (part->enabled)
        {
            const glm::vec4 box = BriefingPicture::PartBox(i, parts);
            const float metres = screenWidth / static_cast<float>(kWide);
            part->boxMin = {(box.x - kWide * 0.5f) * metres, (kHigh * 0.5f - box.w) * metres, -0.05f};
            part->boxMax = {(box.z - kWide * 0.5f) * metres, (kHigh * 0.5f - box.y) * metres, 0.02f};
            part->focusOffset = (part->boxMin + part->boxMax) * 0.5f;
            std::string name = BriefingPicture::PartName(m_briefingTimeline.parts[static_cast<size_t>(i)].show);
            std::transform(name.begin() + 1, name.end(), name.begin() + 1, [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            part->name = std::move(name);
        }
    }
    // The console
    if (Interactable* console = m_interactions.Find(m_deployConsole))
    {
        const bool ready = m_order == OrderState::Ready && m_shipTravel <= 0.0f && !m_shipReady;
        if (m_campaignOpen)
        {
            console->enabled = aboard && !m_cine.Active();
            const bool theirs = m_mapHolder != kNobody && m_mapHolder != LocalPlayerId();
            console->verb = theirs ? "Watch" : "Open map";
            console->name = theirs ? NameOfPlayer(m_mapHolder) : std::string();
        }
        else
        {
            console->enabled = aboard && ready;
            console->verb = "Deploy";
            console->name = "";
        }
    }
    DrawShipPanels();
    DrawBriefingScreens();
    DrawLoadoutFront();
}

// The ship's screens are drawn only while somebody could be looking at them
bool PredationGame::ShipScreensSeen() const
{
    constexpr float kRead = 40.0f;
    return ShipMap::Aboard(m_renderEye) || glm::distance(m_renderEye, ShipSpec::kOrigin) < kRead;
}

bool PredationGame::ScreensTurn()
{
    const uint64_t frame = FrameStats::Instance().FrameIndex();
    if (m_screenDrawnFrame == frame)
    {
        return false;
    }
    m_screenDrawnFrame = frame;
    return true;
}

void PredationGame::DrawBriefingScreens()
{
    // Only while there is somebody to see them
    if (m_screen != Screen::Playing || !m_briefingTextures[0].IsValid() || !ShipScreensSeen())
    {
        return;
    }
    float most = 1.0f;
    int turn = -1;
    for (int i = 0; i < 3; ++i)
    {
        const float late = (m_orderClock - m_briefingDrawnAt[static_cast<size_t>(i)]) / kRedrawEvery[static_cast<size_t>(i)];
        if (late >= most)
        {
            most = late;
            turn = i;
        }
    }
    if (turn < 0 || !ScreensTurn())
    {
        return;
    }
    m_briefingDrawnAt[static_cast<size_t>(turn)] = m_orderClock;
    const bool flash = std::fmod(m_orderClock, 1.0f) < 0.6f;
    const auto seconds = [](float s)
    {
        char text[16];
        const int whole = std::max(static_cast<int>(std::ceil(s)), 0);
        std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
        return std::string(text);
    };
    char clock[24];
    // The same on every screen aboard
    const double shared = m_sessionMode == SessionMode::Host     ? static_cast<double>(m_host.CurrentTick()) / 60.0
                          : m_sessionMode == SessionMode::Client ? static_cast<double>(m_client.RenderTick()) / 60.0
                                                                 : static_cast<double>(m_orderClock);
    const int shipTime = static_cast<int>(shared);
    std::snprintf(clock, sizeof(clock), "%02d:%02d:%02d", (shipTime / 3600) % 24, (shipTime / 60) % 60, shipTime % 60);
    const BriefingFacts& facts = m_briefingFacts;
    const std::string planet = Upper(facts.title.planet);
    const std::string site = Upper(facts.title.site);

    if (turn == 2)
    {
        DrawHelmScreen(clock);
        return;
    }
    {
        const int screen = turn;
        ScreenCanvas canvas(kWide, kHigh);
        canvas.Clear(kBack);
        const bool left = screen == 0;
        const auto centred = [&](const std::string& text, int y, Rgb colour, int scale) { BriefingPicture::Centred(canvas, text, y, colour, scale); };
        using BriefingPicture::Frame;
        const SiteTitle place = m_campaignOpen ? PlaceTitle() : SiteTitle{};
        const bool briefing = m_order == OrderState::Briefing || m_order == OrderState::Incoming;
        const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
        const Body* at = system != nullptr && !m_campaign.travel.underway ? system->Find(m_campaign.body) : nullptr;
        if (!briefing && m_campaignOpen && m_campaign.travel.interstellar)
        {
            // Between the stars
            const float done = Travel::CrossingDone(m_campaign);
            Frame(canvas, left, "CROSSING", clock, done);
            centred(left ? "CROSSING" : Upper(m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem)).name), 132, kText, left ? 6 : 5);
            centred(left ? std::to_string(static_cast<int>(done * 100.0f)) + "% OF THE WAY"
                         : "ARRIVING IN " + seconds((1.0f - done) * m_campaign.travel.duration),
                    224, kSoft, 3);
        }
        else if (!briefing && m_campaignOpen && m_campaign.travel.underway && system != nullptr)
        {
            const Body* target = system->Find(m_campaign.travel.target);
            Frame(canvas, left, "UNDER WAY", clock, -1.0f);
            centred(left ? "UNDER WAY" : Upper(target != nullptr ? target->name : std::string("COMING TO A STOP")), 132, kText, left ? 6 : 4);
            std::string below = left ? "NAVIGATION MAP AT THE TABLE" : "DESTINATION";
            if (!left && target != nullptr)
            {
                below = "ARRIVING IN " + seconds(TravelTimeLeft());
            }
            centred(below, 224, kSoft, 3);
        }
        else if (!briefing && at != nullptr && ShipLanded())
        {
            const int region = m_campaign.travel.region;
            const char* landed = GroundCinematic() ? (m_groundStation ? "DOCKING" : "SETTING DOWN") : Docked() ? "DOCKED" : "LANDED";
            Frame(canvas, left, landed, clock, -1.0f);
            centred(left ? Upper(at->name) : landed, 132, kText, left ? 4 : 6);
            centred(left ? (region >= 0 && region < static_cast<int>(at->regions.size()) ? Upper(at->regions[static_cast<size_t>(region)].designation)
                                                                                          : std::string("ON THE GROUND"))
                         : "CHOOSE A DESTINATION AT THE TABLE",
                    224, kSoft, 3);
        }
        else if (!briefing && m_campaignOpen && !m_campaign.landed && !m_campaign.travel.underway && Travel::SecondsToOver(m_campaign) > 0.0f)
        {
            // Going round to be over the site, or over the field it sets down on
            Frame(canvas, left, "IN ORBIT", clock, -1.0f);
            centred(Upper(left ? place.planet : place.site), 132, kText, left ? 6 : 4);
            centred((m_shipReady ? "OVER THE SITE IN " : "SETTING DOWN IN ") + seconds(Travel::SecondsToOver(m_campaign)), 224, kSoft, 4);
        }
        else if (!briefing && m_campaignOpen && m_shipReady)
        {
            Frame(canvas, left, "IN ORBIT", clock, -1.0f);
            centred(Upper(left ? place.planet : place.site), 132, kText, left ? 6 : 4);
            centred("SHUTTLE READY IN THE HANGAR", 224, kAccent, 3);
        }
        else if (!briefing && m_campaignOpen)
        {
            Frame(canvas, left, "NAVIGATION", clock, -1.0f);
            centred(left ? Upper(place.planet.empty() ? std::string("BETWEEN THE PLANETS") : place.planet) : "NO DESTINATION", 132, kText,
                    left ? 5 : 4);
            centred(left ? "" : "CHOOSE ONE AT THE NAVIGATION TABLE", 224, kSoft, 3);
        }
        else if (!briefing && m_shipTravel > 0.0f)
        {
            Frame(canvas, left, "UNDER WAY", clock, -1.0f);
            centred(left ? "UNDER WAY" : site, 132, kText, left ? 6 : 4);
            centred("ARRIVING IN " + seconds(m_shipTravel), 224, kSoft, 4);
        }
        else if (!briefing && m_shipReady)
        {
            Frame(canvas, left, "IN ORBIT", clock, -1.0f);
            centred(left ? planet : site, 132, kText, left ? 6 : 4);
            centred("SHUTTLE READY IN THE HANGAR", 224, kAccent, 3);
        }
        else if (m_order == OrderState::Incoming)
        {
            Frame(canvas, left, "BRIEFING", clock, -1.0f);
            if (left && flash)
            {
                centred("INCOMING TRANSMISSION", 160, kWarn, 6);
            }
            else if (!left)
            {
                constexpr float middle = kWide * 0.5f;
                canvas.Fill(middle - 92.0f, 166.0f, middle + 92.0f, 224.0f, kAccent);
                centred("PLAY", 181, Rgb{8, 12, 14}, 4);
            }
        }
        else if (m_order == OrderState::Briefing || m_order == OrderState::Ready)
        {
            const float progress = m_order == OrderState::Ready ? 1.0f : m_briefingAt / std::max(m_briefingTimeline.length, 0.1f);
            Frame(canvas, left, "DEPLOYMENT BRIEFING", "T+" + seconds(m_briefingAt), progress);
            const BriefingTimeline::Part* part = m_order == OrderState::Briefing ? m_briefingTimeline.PartAt(m_briefingAt) : nullptr;
            BriefingPicture::Moment moment;
            moment.facts = &facts;
            moment.plan = m_briefingFor == m_orderSite ? &m_briefingPlan : nullptr;
            moment.planet = planet;
            moment.site = site;
            moment.finished = m_order == OrderState::Ready;
            moment.show = part != nullptr ? part->show : "end";
            moment.since = part != nullptr ? m_briefingAt - part->from : 10.0f;
            moment.clock = static_cast<float>(std::fmod(shared, 3600.0));
            moment.hazard = facts.hazard;
            moment.climate = facts.climate;
            const std::string hour = SiteStatsNow().localTime;
            moment.hour = hour.size() > 6 ? hour.substr(6) : std::string();
            const StarSystem* here = m_campaignOpen ? CurrentSystem() : nullptr;
            const Body* world = here != nullptr ? here->Find(m_campaign.body) : nullptr;
            if (const BiomeDef* biome = world != nullptr ? m_universeData.Biome(world->biome) : nullptr)
            {
                BriefingPicture::Globe& globe = moment.globe;
                globe.groundA = biome->groundA;
                globe.groundB = biome->groundB;
                globe.ocean = biome->ocean;
                globe.sea = (biome->oceanAmount.x + biome->oceanAmount.y) * 0.5f;
                globe.ice = (biome->ice.x + biome->ice.y) * 0.5f;
                globe.cloud = (biome->clouds.x + biome->clouds.y) * 0.5f;
                globe.cloudColour = biome->cloudColor;
                globe.gas = biome->gas;
                globe.air = world->air > 0.0f;
                globe.seed = static_cast<float>(world->index % 97) * 0.37f;
            }
            if (const int region = m_campaign.travel.region; world != nullptr && region >= 0 && region < static_cast<int>(world->regions.size()))
            {
                moment.latLon = world->regions[static_cast<size_t>(region)].latLon;
                const CampaignState::Contract* contract = ContractAt(m_campaign.system, m_campaign.body, region);
                moment.pay = contract != nullptr ? static_cast<int>(contract->reward) : 0;
            }
            if (const Objectives::Template* mission = m_objectiveLibrary.Find(facts.mission))
            {
                moment.objective = Objectives::BriefFor(*mission, facts.variant);
            }
            for (const std::string& key : facts.kit)
            {
                const ItemDefinition* item = m_items.Find(key);
                moment.kit.push_back(Upper(item != nullptr ? item->name : key));
            }
            BriefingPicture::Draw(canvas, left, moment);
            // Each slide wipes in over the one before
            if (m_briefingShown[screen] != moment.show)
            {
                m_briefingShown[screen] = moment.show;
                m_briefingBefore[screen] = m_briefingLast[screen];
            }
            BriefingPicture::Wipe(canvas, m_briefingBefore[screen], moment.since / BriefingPicture::kWipeSeconds);
            m_briefingLast[screen] = canvas.image;
        }
        else
        {
            Frame(canvas, left, "BRIEFING", clock, -1.0f);
            centred("STANDING BY", 148, kSoft, 5);
            centred("NO ORDERS", 224, kSoft, 3);
        }
        // Its parts to pick from, once it has played or while one is pointed at
        const InteractionSystem::Focus& focus = m_interactions.CurrentFocus();
        const int pointed = focus.valid && focus.kind == InteractionKind::Deploy && focus.payload >= kBriefingPartPayload ? focus.payload - kBriefingPartPayload : -1;
        if (!left && m_briefingFor == m_orderSite && m_briefingTimeline.parts.size() > 1 && (m_order == OrderState::Ready || (m_order == OrderState::Briefing && pointed >= 0)))
        {
            std::vector<std::string> shows;
            int playing = -1;
            for (size_t i = 0; i + 1 < m_briefingTimeline.parts.size() && i < static_cast<size_t>(kBriefingParts); ++i)
            {
                const BriefingTimeline::Part& part = m_briefingTimeline.parts[i];
                playing = m_order == OrderState::Briefing && m_briefingAt >= part.from && m_briefingAt < part.to ? static_cast<int>(i) : playing;
                shows.push_back(part.show);
            }
            BriefingPicture::Parts(canvas, shows, playing, pointed);
        }
        canvas.Lines();
        m_app->GetTextures().Update(m_briefingTextures[screen], canvas.image);
    }
}

void PredationGame::DrawHelmScreen(const std::string& clock)
{
    if (!m_helmTexture.IsValid())
    {
        return;
    }
    constexpr int kHelmWide = 512;
    constexpr int kHelmHigh = 192;
    ScreenCanvas canvas(kHelmWide, kHelmHigh);
    canvas.Clear(kBack);
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kHelmWide), 26.0f, {10, 18, 26});
    canvas.Text(12, 7, "HELM", kAccent);
    canvas.Text(kHelmWide - 12 - canvas.TextWidth(clock.c_str()), 7, clock.c_str(), kSoft);
    const auto centred = [&](const std::string& text, int y, Rgb colour, int scale)
    {
        canvas.Text(kHelmWide / 2 - canvas.TextWidth(text.c_str(), scale) / 2, y, text.c_str(), colour, scale);
    };
    const auto seconds = [](float s)
    {
        char text[16];
        const int whole = std::max(static_cast<int>(std::ceil(s)), 0);
        std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
        return std::string(text);
    };
    const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
    std::string first;
    std::string second;
    std::string third;
    Rgb tone = kText;
    bool warn = false;
    float progress = -1.0f;
    if (system == nullptr)
    {
        first = "STANDING BY";
    }
    else if (m_campaign.travel.interstellar)
    {
        const float done = Travel::CrossingDone(m_campaign);
        first = "CROSSING";
        second = Upper(m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem)).name);
        third = "ARRIVING IN " + seconds((1.0f - done) * m_campaign.travel.duration);
        progress = done;
    }
    else if (m_campaign.travel.underway)
    {
        const Body* target = system->Find(m_campaign.travel.target);
        first = "UNDER WAY";
        second = target != nullptr ? Upper(target->name) : "COMING TO A STOP";
        if (target != nullptr)
        {
            third = "ARRIVING IN " + seconds(TravelTimeLeft());
        }
    }
    if (m_campaign.plan.set && system != nullptr)
    {
        // A course plotted waits here to be set out on
        const bool flash = std::fmod(m_orderClock, 1.2f) < 0.8f;
        if (first.empty())
        {
            first = "COURSE PLOTTED";
            second = Upper(PlanName());
            third = flash ? "PRESS TO SET OUT" : "";
            tone = kWarn;
            warn = true;
        }
        else
        {
            third = "NEW COURSE: " + Upper(PlanName());
        }
    }
    else if (first.empty() && system != nullptr)
    {
        first = GroundCinematic() ? (m_cine.Playing().name == "ship_land" ? "SETTING DOWN" : m_cine.Playing().name == "ship_dock" ? "DOCKING" : m_groundStation ? "UNDOCKING" : "LIFTING OFF") : Docked() ? "DOCKED" : ShipLanded() ? "LANDED" : "HOLDING";
        second = "NO COURSE";
        third = "PLOT ONE AT THE NAVIGATION TABLE";
        tone = kSoft;
    }
    centred(first, 42, tone, 3);
    centred(second, 86, kText, 2);
    centred(third, 128, warn ? kWarn : kSoft, 2);
    if (progress >= 0.0f)
    {
        canvas.Fill(12.0f, kHelmHigh - 14.0f, kHelmWide - 12.0f, kHelmHigh - 11.0f, kFaintLine);
        canvas.Fill(12.0f, kHelmHigh - 14.0f, 12.0f + (kHelmWide - 24.0f) * std::clamp(progress, 0.0f, 1.0f), kHelmHigh - 11.0f, kAccent);
    }
    canvas.Lines();
    m_app->GetTextures().Update(m_helmTexture, canvas.image);
}

} // namespace pred
