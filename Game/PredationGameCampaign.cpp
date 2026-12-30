// The campaign as the game plays it

#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"

#include <imgui.h>

#include <glm/geometric.hpp>

#include <chrono>
#include <cmath>
#include <ctime>
#include <optional>
#include <random>
#include <string>

namespace pred
{
namespace
{
// The game sends what everybody else has of the campaign this long after it last changed
constexpr float kCampaignSendDelay = 0.25f;
// Keeps the clock in step this often in between
constexpr float kCampaignClockEvery = 10.0f;

// test_site's kinds of place
const char* TestSiteKindName(SitePlan::SiteKind kind)
{
    switch (kind)
    {
    case SitePlan::SiteKind::Facility: return "facility";
    case SitePlan::SiteKind::Station: return "station";
    case SitePlan::SiteKind::Survey: return "survey";
    case SitePlan::SiteKind::Wreck: return "wreck";
    case SitePlan::SiteKind::Signal: return "signal";
    case SitePlan::SiteKind::Hulk: return "hulk";
    case SitePlan::SiteKind::Drifter: return "drifter";
    case SitePlan::SiteKind::Freighter: return "freighter";
    }
    return "facility";
}

struct TestSiteType
{
    const char* word;
    SitePlan::FacilityType type;
};
constexpr TestSiteType kTestSiteTypes[] = {
    {"lab", SitePlan::FacilityType::ResearchLab},    {"mining", SitePlan::FacilityType::Mining},     {"refinery", SitePlan::FacilityType::Refinery},
    {"depot", SitePlan::FacilityType::CargoDepot},   {"habitat", SitePlan::FacilityType::Habitat},   {"relay", SitePlan::FacilityType::CommsRelay},
    {"observatory", SitePlan::FacilityType::Observatory}, {"camp", SitePlan::FacilityType::SurveyCamp}};
constexpr SitePlan::SiteKind kTestSiteKinds[] = {SitePlan::SiteKind::Facility, SitePlan::SiteKind::Station, SitePlan::SiteKind::Survey,
                                                 SitePlan::SiteKind::Wreck, SitePlan::SiteKind::Signal};
// Those in space, for test_station
constexpr SitePlan::SiteKind kTestSpaceKinds[] = {SitePlan::SiteKind::Hulk, SitePlan::SiteKind::Drifter, SitePlan::SiteKind::Freighter};

std::vector<std::string> TestSiteWords()
{
    std::vector<std::string> words{"any"};
    for (const SitePlan::SiteKind kind : kTestSiteKinds)
    {
        words.emplace_back(TestSiteKindName(kind));
    }
    for (const TestSiteType& type : kTestSiteTypes)
    {
        words.emplace_back(type.word);
    }
    for (const char* feature : {"cave", "ruin", "bunker", "cavern"})
    {
        words.emplace_back(feature);
    }
    return words;
}

std::string TestSiteKinds()
{
    std::string all;
    for (const std::string& word : TestSiteWords())
    {
        all += (all.empty() ? "" : " ") + word;
    }
    return all;
}

// The seed of a site of that kind, from `base` on
std::optional<uint16_t> TestSiteSeed(const std::string& word, uint16_t base, bool seedGiven)
{
    if (word == "any")
    {
        return seedGiven ? base : SitePlan::SeedFor(base, kTestSiteKinds[base % std::size(kTestSiteKinds)]);
    }
    for (const SitePlan::SiteKind kind : kTestSiteKinds)
    {
        if (word == TestSiteKindName(kind))
        {
            return SitePlan::SeedFor(base, kind);
        }
    }
    for (const SitePlan::SiteKind kind : kTestSpaceKinds)
    {
        if (word == TestSiteKindName(kind))
        {
            return SitePlan::SeedFor(base, kind);
        }
    }
    for (const TestSiteType& type : kTestSiteTypes)
    {
        if (word == type.word)
        {
            for (uint32_t step = 0; step < 8192u; ++step)
            {
                const auto layout = static_cast<uint16_t>((base + step) & 0x1FFFu);
                for (const SitePlan::SiteKind kind : kTestSiteKinds)
                {
                    const uint16_t seed = SitePlan::SeedFor(layout, kind);
                    if (SitePlan::TypeOf(seed, kind) == type.type)
                    {
                        return seed;
                    }
                }
            }
            return std::nullopt;
        }
    }
    if (word == "cavern")
    {
        for (uint32_t step = 0; step < 8192u; ++step)
        {
            const uint16_t seed = SitePlan::SeedFor(static_cast<uint16_t>((base + step) & 0x1FFFu), SitePlan::SiteKind::Facility);
            if (SitePlan::Caverned(seed))
            {
                return seed;
            }
        }
    }
    if (word == "cave" || word == "ruin" || word == "bunker")
    {
        // A few hundred plans at most
        for (uint32_t step = 0; step < 400u; ++step)
        {
            const uint16_t seed = SitePlan::SeedFor(static_cast<uint16_t>((base + step) & 0x1FFFu), SitePlan::SiteKind::Facility);
            const SitePlan plan = SitePlan::Generate(seed);
            bool has = word == "cave" && !plan.caves.empty();
            for (const FacilityLayout& building : plan.buildings)
            {
                has = has || (word == "ruin" && building.ruin.Has()) || (word == "bunker" && building.ground > 0);
            }
            if (has)
            {
                return seed;
            }
        }
    }
    return std::nullopt;
}

std::string PlayedFor(double seconds)
{
    const int minutes = static_cast<int>(seconds / 60.0);
    if (minutes < 60)
    {
        return std::to_string(minutes) + " min";
    }
    return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
}

std::string SavedAgo(int64_t savedAt)
{
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const int64_t ago = std::max<int64_t>(now - savedAt, 0);
    if (ago < 60)
    {
        return "just now";
    }
    if (ago < 3600)
    {
        return std::to_string(ago / 60) + " min ago";
    }
    if (ago < 86400)
    {
        return std::to_string(ago / 3600) + " h ago";
    }
    return std::to_string(ago / 86400) + " days ago";
}

uint64_t FreshSeed()
{
    std::random_device device;
    const uint64_t high = static_cast<uint64_t>(device()) << 32;
    const uint64_t low = static_cast<uint64_t>(device());
    const uint64_t time = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    // Kept to a number a person can read out and type
    return (MixSeed(high | low, time) % 900000000ull) + 100000000ull;
}

} // namespace

void PredationGame::LoadUniverseData()
{
    m_campaignStore = std::make_unique<CampaignStore>();
    std::string error;
    const auto file = Paths::Resolve("Data/universe.json");
    if (!file || !m_universeData.LoadFromFile(*file, &error))
    {
        PRED_LOG_WARN(Gameplay, "Universe data not read ({}): using the built-in set", file ? error : std::string("no Data/universe.json"));
        m_universeData.UseDefaults();
    }
    else
    {
        PRED_LOG_INFO(Gameplay, "Universe data: {} biomes, {} atmospheres, {} weathers, {} stars", m_universeData.biomes.size(),
                      m_universeData.atmospheres.size(), m_universeData.weathers.size(), m_universeData.stars.size());
    }
    m_universe.Reset(0, &m_universeData);
}

bool PredationGame::OpenCampaign(const std::string& folder, std::string& error)
{
    CampaignState loaded;
    if (!m_campaignStore->Load(folder, loaded, &error))
    {
        return false;
    }
    m_campaign = std::move(loaded);
    ForgetMoment();
    m_campaignFolder = folder;
    m_campaignOpen = true;
    m_workClothes = !m_campaign.suited;
    FitGuns();
    m_universe.Reset(m_campaign.universeSeed, &m_universeData);
    m_campaignDirty = true;
    PRED_LOG_INFO(Gameplay, "Campaign '{}' opened from {} (seed {}, {} played)", m_campaign.name, folder, m_campaign.universeSeed,
                  PlayedFor(m_campaign.played));
    return true;
}

bool PredationGame::BeginCampaign(const std::string& name, uint64_t seed, std::string& error)
{
    const std::string title = name.empty() ? std::string("Campaign") : name;
    m_universe.Reset(seed, &m_universeData);
    m_campaign = CampaignState::Begin(title, seed, m_universe);
    ForgetMoment();
    m_workClothes = false;
    if (m_universe.System(m_universe.Home()) == nullptr)
    {
        error = "the universe could not be made";
        return false;
    }
    m_campaignFolder = m_campaignStore->NewFolder(title);
    m_campaignOpen = true;
    m_campaignDirty = true;
    FitGuns();
    // On disk at once
    m_campaignStore->Save(m_campaignFolder, m_campaign, false);
    m_campaignSlotsRead = false;
    PRED_LOG_INFO(Gameplay, "Campaign '{}' begun in {} from seed {}", title, m_campaignFolder, seed);
    return true;
}

void PredationGame::CloseCampaign()
{
    if (m_campaignOpen && m_sessionMode != SessionMode::Client && !m_campaignFolder.empty())
    {
        SaveCampaign(true, "leaving");
        m_campaignStore->Finish();
    }
    m_campaignOpen = false;
    m_siteKey.clear();
    m_faunaPlaced = false;
    m_portToLand = -1;
    m_arriveBeside = false;
    m_workClothes = false;
    m_campaignFolder.clear();
    m_campaign = CampaignState{};
    FitGuns();
    ForgetMoment();
    m_mapOpen = false;
    m_mapFramed = false;
    m_mapJobsSeen.clear();
    m_mapSelected = -1;
    m_mapSharedSet = false;
    m_mapSerialSeen = {-1, -1, -1, -1};
    m_mapMovedBy = -1;
    m_appliedTravels = 0;
    m_travelSeen = false;
    m_campaignSlotsRead = false;
}

void PredationGame::SaveCampaign(bool autosave, const char* why)
{
    if (!m_campaignOpen || m_sessionMode == SessionMode::Client || m_campaignFolder.empty())
    {
        return;
    }
    KeepSite();
    m_campaignStore->Save(m_campaignFolder, CampaignToSave(), autosave);
    m_campaignNotice = autosave ? "Autosaved" : "Saved";
    m_campaignNoticeFor = 2.5f;
    m_campaignNoticeCentred = false;
    PRED_LOG_INFO(Gameplay, "Campaign {} ({})", autosave ? "autosaved" : "saved", why);
}

void PredationGame::CampaignChanged()
{
    if (!m_campaignDirty)
    {
        m_campaignDirty = true;
        m_campaignSendIn = kCampaignSendDelay;
    }
}

void PredationGame::SendCampaign(int player)
{
    if (m_sessionMode != SessionMode::Host || !m_campaignOpen)
    {
        return;
    }
    nlohmann::json shared = m_campaign.ToJson();
    shared.erase("moment");
    m_host.SendDocument(player, DocumentKind::Campaign, shared.dump());
}

void PredationGame::SendSiteChoices(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    m_host.SendDocument(player, DocumentKind::SiteChoices, m_siteBiomePreview + "\n" + m_siteTerrainPreview + "\n" + m_siteWaterPreview +
                                                            "\n" + (m_outpostTest.seed == 0 ? std::string() : std::to_string(m_outpostTest.seed)) + "\n" + std::to_string(m_outpostTest.pad) + "\n" + m_outpostTest.owner);
}

void PredationGame::EaseHeldWeather(SiteMap& place, float dt) const
{
    constexpr float kComes = 1.0f / 40.0f;
    constexpr float kGoes = 1.0f / 25.0f;
    SiteMap::Look look = place.GetLook();
    const bool same = Weather::KindOf(look.weather) == Weather::KindOf(m_weatherWanted);
    const float to = same ? m_weatherWantedAmount : 0.0f;
    if (same && look.weatherAmount == to)
    {
        return;
    }
    // What falls now is over before the next begins
    look.weatherAmount = to > look.weatherAmount ? std::min(look.weatherAmount + kComes * dt, to) : std::max(look.weatherAmount - kGoes * dt, to);
    if (!same && m_weatherField.Most() <= 0.0f && (look.weatherAmount <= 0.0f || Weather::KindOf(look.weather) == Weather::Kind::None))
    {
        look.weather = m_weatherWanted;
        look.weatherAmount = 0.0f;
        place.SetLook(look);
        return;
    }
    place.SetWeatherAmount(look.weatherAmount);
}

void PredationGame::HoldSiteWeather(const std::string& kind, float amount, bool atOnce)
{
    m_weatherWanted = kind;
    m_weatherWantedAmount = std::clamp(amount, 0.0f, 1.0f);
    if (!atOnce)
    {
        m_weatherHeld = true;
        m_weatherSet = true;
        SendSiteWeather();
        return;
    }
    for (SiteMap* place : {&m_facility, &m_outpostGround})
    {
        SiteMap::Look look = place->GetLook();
        look.weather = kind;
        look.weatherAmount = std::clamp(amount, 0.0f, 1.0f);
        place->SetLook(look);
    }
    m_weatherHeld = true;
    m_weatherSet = true;
    // The ground as wet or snowed on as that weather would leave it, at once
    m_surfaceWeatherSite = 0;
    m_weatherField.Clear();
    SendSiteWeather(-1, true);
}

void PredationGame::SendSiteWeather(int player, bool atOnce)
{
    if (m_sessionMode != SessionMode::Host || !m_weatherSet)
    {
        return;
    }
    m_host.SendDocument(player, DocumentKind::SiteWeather,
                        m_weatherWanted + "\n" + std::to_string(m_weatherHeld ? m_weatherWantedAmount : m_climateAmount) + (!m_weatherHeld ? "\nfronts" : atOnce ? "\nnow" : ""));
}

void PredationGame::LetSiteWeather(const std::string& kind, float climate)
{
    HoldSiteWeather(kind, climate);
    m_weatherHeld = false;
    m_climateAmount = climate;
    SendSiteWeather();
}

void PredationGame::ApplyDocument(DocumentKind kind, const std::string& text)
{
    if (kind == DocumentKind::SiteWeather)
    {
        const size_t split = text.find('\n');
        const float amount = split == std::string::npos ? 0.7f : std::strtof(text.c_str() + split + 1, nullptr);
        if (text.find("\nfronts") != std::string::npos)
        {
            LetSiteWeather(text.substr(0, split), amount);
        }
        else
        {
            HoldSiteWeather(text.substr(0, split), amount, text.find("\nnow") != std::string::npos);
        }
        return;
    }
    if (kind == DocumentKind::Campaign)
    {
        ApplyCampaignDocument(text);
        return;
    }
    if (kind == DocumentKind::Kit)
    {
        // What was on you when you left
        if (const nlohmann::json kit = nlohmann::json::parse(text, nullptr, false); kit.is_object())
        {
            WearKit(kit);
            if (kit.value("there", false))
            {
                m_lookYaw = kit.value("yaw", m_lookYaw);
                m_lookPitch = kit.value("pitch", 0.0f);
                m_player.State().yaw = m_lookYaw;
            }
        }
        return;
    }
    if (kind == DocumentKind::SiteChoices)
    {
        std::vector<std::string> parts(6);
        size_t at = 0;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const size_t end = text.find('\n', at);
            parts[i] = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
            if (end == std::string::npos)
            {
                break;
            }
            at = end + 1;
        }
        m_siteBiomePreview = parts[0];
        m_siteTerrainPreview = parts[1];
        m_siteWaterPreview = parts[2];
        m_outpostTest.seed = static_cast<uint32_t>(std::strtoul(parts[3].c_str(), nullptr, 10));
        m_outpostTest.pad = std::clamp(std::atoi(parts[4].c_str()), 0, 63);
        m_outpostTest.owner = parts[5];
    }
}

void PredationGame::ApplyCampaignDocument(const std::string& text)
{
    CampaignState state;
    std::string error;
    try
    {
        if (!CampaignState::FromJson(nlohmann::json::parse(text), state, &error))
        {
            PRED_LOG_WARN(Network, "The host's campaign could not be read: {}", error);
            return;
        }
    }
    catch (const std::exception& exception)
    {
        PRED_LOG_WARN(Network, "The host's campaign could not be read: {}", exception.what());
        return;
    }
    if (!m_campaignOpen || state.universeSeed != m_campaign.universeSeed || m_universe.Data() == nullptr)
    {
        m_universe.Reset(state.universeSeed, &m_universeData);
    }
    const bool first = !m_campaignOpen;
    if (first)
    {
        m_workClothes = !state.suited;
    }
    m_campaign = std::move(state);
    m_campaignOpen = true;
    FitGuns();
    // Should the site have been made before it came, without it
    if (first && m_sessionMode == SessionMode::Client && m_map == MapChoice::Facility && m_facility.Built() &&
        SiteLookHere(m_facility.Seed()).biome != m_facility.GetLook().biome)
    {
        PRED_LOG_WARN(Network, "The site was made before the campaign came ({} for {}): made again", m_facility.GetLook().biome, SiteLookHere(m_facility.Seed()).biome);
        const uint16_t seed = static_cast<uint16_t>(m_facility.Seed());
        ChangeFacility(seed);
    }
    // Joining while the ship stands at an outpost
    if (first && m_screen == Screen::Playing && m_map == MapChoice::Ship && ShipLanded())
    {
        m_lookYaw = KestrelStation::SpawnYaw();
        m_lookPitch = 0.0f;
        m_player.State().yaw = m_lookYaw;
    }
}

void PredationGame::ServeCampaignRequests()
{
    for (const NetHost::CampaignAsk& ask : m_host.TakeCampaignRequests())
    {
        DoCampaignAction(ask.player, static_cast<CampaignAction>(ask.request.action), ask.request.a, ask.request.b, ask.request.text);
    }
}

void PredationGame::UpdateCampaign(float dt)
{
    // Kept for when the shuttle is down or docked
    if (!ShuttleFlying())
    {
        m_campaignNoticeFor = std::max(m_campaignNoticeFor - dt, 0.0f);
    }
    if (m_sessionMode == SessionMode::Client)
    {
        for (NetClient::Document& document : m_client.TakeDocuments())
        {
            ApplyDocument(document.kind, document.text);
        }
    }
    // Campaign or not: on the test maps too
    else if (m_sessionMode == SessionMode::Host && m_screen == Screen::Playing)
    {
        ServeCampaignRequests();
    }
    UpdateMoment(dt);
    if (!m_campaignOpen || m_screen != Screen::Playing)
    {
        return;
    }
    // Every machine keeps the clock going
    m_campaign.clock += WorldSeconds(dt);
    m_campaign.played += WorldSeconds(dt);
    if (m_sessionMode == SessionMode::Client)
    {
        return;
    }
    if (m_sessionMode != SessionMode::Host)
    {
        m_campaignDirty = false;
        return;
    }
    m_campaignSendIn -= dt;
    m_campaignClockIn -= dt;
    if ((m_campaignDirty && m_campaignSendIn <= 0.0f) || m_campaignClockIn <= 0.0f)
    {
        SendCampaign();
        m_campaignDirty = false;
        m_campaignClockIn = kCampaignClockEvery;
    }
}

void PredationGame::ShowCampaignNotice(const std::string& text)
{
    m_campaignNotice = text;
    m_campaignNoticeFor = 3.0f;
    m_campaignNoticeCentred = true;
}

void PredationGame::SetOut()
{
    if (const std::string why = LeavingBlocked(); !why.empty())
    {
        ShowCampaignNotice(why);
        PlayNamed("UI/back", m_renderEye, 0.5f, 0.8f, false);
        return;
    }
    AskCampaign(CampaignAction::Depart);
    PlayNamed("UI/confirm", m_renderEye, 0.6f, 1.0f, false);
}

void PredationGame::DrawCampaignNotice()
{
    if (m_campaignNoticeFor <= 0.0f || m_campaignNotice.empty() || ShuttleFlying())
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float alpha = std::min(m_campaignNoticeFor / 0.6f, 1.0f);
    const ImVec2 size = ImGui::CalcTextSize(m_campaignNotice.c_str());
    const ImVec2 at = m_campaignNoticeCentred ? ImVec2{viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.62f}
                                              : ImVec2{viewport->WorkPos.x + viewport->WorkSize.x - size.x - 24.0f, viewport->WorkPos.y + 20.0f};
    const OverlayLayer layer("##notice");
    ImDrawList* draw = layer.Draw();
    const Drifting drifting(draw, VisorDrift());
    draw->AddText({at.x + 1.0f, at.y + 1.0f}, IM_COL32(0, 0, 0, static_cast<int>(180.0f * alpha)), m_campaignNotice.c_str());
    draw->AddText(at, IM_COL32(220, 226, 230, static_cast<int>(230.0f * alpha)), m_campaignNotice.c_str());
}

bool PredationGame::OpenChosenCampaign(std::string& error)
{
    if (m_campaignChoice >= 0 && m_campaignChoice < static_cast<int>(m_campaignSlots.size()))
    {
        return OpenCampaign(m_campaignSlots[static_cast<size_t>(m_campaignChoice)].folder, error);
    }
    uint64_t seed = 0;
    if (m_newCampaignSeed[0] != '\0')
    {
        try
        {
            seed = std::stoull(m_newCampaignSeed);
        }
        catch (const std::exception&)
        {
            seed = 0;
        }
    }
    if (seed == 0)
    {
        seed = FreshSeed();
    }
    return BeginCampaign(m_newCampaignName, seed, error);
}

void PredationGame::RegisterCampaignCommands()
{
    Console& console = m_app->GetConsole();
    console.RegisterCommand("campaign", "How the campaign stands: its name, seed, credits and where the ship is",
                            [this](const std::vector<std::string>&)
                            {
                                Console& out = m_app->GetConsole();
                                if (!m_campaignOpen)
                                {
                                    out.Print("No campaign is open.");
                                    return;
                                }
                                const StarSystem* system = m_universe.System(m_campaign.system);
                                const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
                                out.Print("'" + m_campaign.name + "', seed " + std::to_string(m_campaign.universeSeed) + ", " +
                                          std::to_string(m_campaign.credits) + " credits, " + PlayedFor(m_campaign.played) + " played");
                                out.Print("At " + (body != nullptr ? body->name : system != nullptr ? system->name : std::string("nowhere")) +
                                          (m_campaignFolder.empty() ? std::string(" (the host's)") : ", saved in " + m_campaignFolder));
                                out.Print(std::to_string(m_campaign.log.size()) + " log entries, " + std::to_string(m_campaign.known.size()) +
                                          " bodies known about");
                            });
    console.RegisterCommand("campaign_save", "Save the campaign now (the host)",
                            [this](const std::vector<std::string>&)
                            {
                                if (!m_campaignOpen || m_campaignFolder.empty())
                                {
                                    m_app->GetConsole().PrintError("There is no campaign of this machine's to save.");
                                    return;
                                }
                                SaveCampaign(false, "asked for");
                                const std::string error = m_campaignStore->Finish();
                                m_app->GetConsole().Print(error.empty() ? "Saved." : "Not saved: " + error);
                            });
    console.RegisterCommand("universe", "The system the ship is in (or home, or 'universe <seed>' for another universe's home)",
                            [this](const std::vector<std::string>& args)
                            {
                                Console& out = m_app->GetConsole();
                                // In the log as well
                                const auto say = [&out](const std::string& line)
                                {
                                    out.Print(line);
                                    PRED_LOG_INFO(Gameplay, "{}", line);
                                };
                                Universe scratch;
                                Universe* universe = &m_universe;
                                uint64_t systemId = m_campaignOpen ? m_campaign.system : 0;
                                if (args.size() >= 2 && args[1] == "home")
                                {
                                    systemId = 0; // This universe's home system
                                }
                                else if (args.size() >= 2)
                                {
                                    scratch.Reset(std::stoull(args[1]), &m_universeData);
                                    universe = &scratch;
                                    systemId = 0;
                                }
                                const StarSystem* system = universe->System(systemId);
                                if (system == nullptr)
                                {
                                    out.PrintError("No system there.");
                                    return;
                                }
                                const StarDef* star = nullptr;
                                for (const StarDef& def : m_universeData.stars)
                                {
                                    star = def.id == system->star ? &def : star;
                                }
                                say(system->name + ": " + (star != nullptr ? star->name : system->star) + ", " +
                                          std::to_string(system->bodies.size()) + " bodies");
                                for (const Body& body : system->bodies)
                                {
                                    if (body.kind == BodyKind::Station)
                                    {
                                        say("  " + body.name + "  " + body.regions.front().kind + ", " + StationWhere(*system, body));
                                        continue;
                                    }
                                    std::string line = (body.kind == BodyKind::Moon ? "    " : "  ") + body.name + "  " + body.biome;
                                    if (!body.gas)
                                    {
                                        line += ", " + body.atmosphere + " air, " + body.terrain + ", " + body.weather + ", " + body.civilization;
                                    }
                                    line += ", " + std::to_string(static_cast<int>(body.temperature)) + " C";
                                    for (const std::string& special : body.specials)
                                    {
                                        line += ", " + special;
                                    }
                                    if (body.index == system->hub)
                                    {
                                        line += "  [settled, its hub is where the ship lands]";
                                    }
                                    say(line);
                                    for (const LandingRegion& region : body.regions)
                                    {
                                        say("        " + region.designation + " (" + region.kind + (region.charted ? ", charted" : "") + ")");
                                    }
                                }
                            });
#if PRED_DEV_TOOLS
    console.RegisterCommand("gun_fit", "As the host, a fitting on a kind of gun or off it, bought or not: gun_fit <sidearm|carbine|rifle> [suppressor]",
                            [this](const std::vector<std::string>& args)
                            {
                                const auto& things = m_armouryRules.GunThings();
                                const std::string key = args.size() < 2 ? std::string() : (args.size() >= 3 ? args[2] : std::string("suppressor")) + ":" + args[1];
                                const auto thing = std::find_if(things.begin(), things.end(), [&](const ArmouryRules::GunThing& each) { return each.key == key; });
                                if (thing == things.end() || !IsAuthority() || !m_campaignOpen)
                                {
                                    m_app->GetConsole().PrintError("Usage, on the host: gun_fit <sidearm|carbine|rifle> [suppressor]");
                                    return;
                                }
                                if (std::find(m_campaign.gunParts.begin(), m_campaign.gunParts.end(), key) == m_campaign.gunParts.end())
                                {
                                    m_campaign.gunParts.push_back(key);
                                }
                                Armoury::FitGunThing(m_campaign, m_armouryRules, static_cast<int>(thing - things.begin()));
                                FitGuns();
                                CampaignChanged();
                            });
    console.RegisterCommand("credits", "Set the campaign's credits (the host): credits <amount>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_campaignOpen || m_sessionMode == SessionMode::Client || args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("Usage, on the host with a campaign open: credits <amount>");
                                    return;
                                }
                                m_campaign.credits = std::stoll(args[1]);
                                CampaignChanged();
                            });
    console.RegisterCommand("outpost_find", "Stand before something at the outpost, or list what there is: outpost_find [name] [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::vector<Outpost::Layout::Place> places = OutpostPlaces();
                                if (args.size() < 2)
                                {
                                    std::map<std::string, int> counts;
                                    for (const Outpost::Layout::Place& place : places)
                                    {
                                        ++counts[place.name];
                                    }
                                    std::string all;
                                    for (const auto& [name, count] : counts)
                                    {
                                        all += " " + name + (count > 1 ? " (" + std::to_string(count) + ")" : "");
                                    }
                                    m_app->GetConsole().Print(all.empty() ? "You are not at an outpost." : "Here:" + all);
                                    return;
                                }
                                int n = args.size() > 2 ? std::atoi(args[2].c_str()) : 0;
                                for (const Outpost::Layout::Place& place : places)
                                {
                                    if (place.name != args[1] || n-- > 0)
                                    {
                                        continue;
                                    }
                                    const glm::vec2 stand = glm::vec2(ShipSpec::kOrigin.x, ShipSpec::kOrigin.z) + place.at + place.out * place.back;
                                    float foot = place.under.value_or(ShipSpec::kOrigin.y + 60.0f);
                                    if (const RayHit hit = m_app->GetPhysics().RayCastStatic({stand.x, foot, stand.y}, {0.0f, -1.0f, 0.0f}, 120.0f))
                                    {
                                        foot -= hit.distance;
                                    }
                                    m_player.Teleport({stand.x, foot + 0.1f, stand.y});
                                    m_lookYaw = std::atan2(-place.out.x, place.out.y);
                                    m_lookPitch = 0.0f;
                                    return;
                                }
                                m_app->GetConsole().PrintError("There is no such thing here.");
                            });
    console.RegisterCommand("outpost_visit", "Skip to a ship coming in at the outpost's second pad, or leaving: outpost_visit <coming|leaving> [seconds before]",
                            [this](const std::vector<std::string>& args)
                            {
                                const bool leaving = args.size() > 1 && args[1] == "leaving";
                                const double before = args.size() > 2 ? std::atof(args[2].c_str()) : 0.0;
                                if (!m_outpostLife.Skip(leaving, m_campaign.clock, before, m_outpostLifeShift))
                                {
                                    m_app->GetConsole().Print("No ships call here.");
                                }
                            });
    // The site test commands change only the site this machine builds
    const auto soloOnly = [this]
    {
        if (m_sessionMode != SessionMode::Offline)
        {
            m_app->GetConsole().PrintError("Site test commands change only this machine's site: use them in a game on your own.");
            return false;
        }
        return true;
    };
    console.RegisterCommand("site_terrain", "Build the next site on this ground rather than its world's: site_terrain [flat|rolling|mountainous|canyons|cratered|dunes|icesheet|glacial|lavaplain|karst|highlands|mesas|pillars|crystalfields], none for the world's own",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (soloOnly())
                                {
                                    m_siteTerrainPreview = args.size() >= 2 && args[1] != "none" ? args[1] : std::string();
                                }
                            });
    console.RegisterCommand("site_biome", "Build the next site as on another biome: what lies on its ground, its ground and rock: site_biome <id> (universe.json), none for the world's own",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (soloOnly())
                                {
                                    m_siteBiomePreview = args.size() >= 2 && args[1] != "none" ? args[1] : std::string();
                                }
                            });
    console.RegisterCommand("site_signs", "Build the next site with the organism's signs this plain: site_signs <0 to 1>, world for the place's own",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (soloOnly())
                                {
                                    m_siteSignsPreview = args.size() >= 2 && args[1] != "world" ? std::clamp(std::stof(args[1]), 0.0f, 1.0f) : -1.0f;
                                }
                            });
    console.SetCompleter("site_signs", [](size_t argument) { return argument == 1 ? std::vector<std::string>{"0", "0.2", "0.5", "0.8", "1", "world"} : std::vector<std::string>{}; });
    console.RegisterCommand("site_fauna",
                            "Build the next site with this living at it, over what its seed draws: site_fauna <world|none|lives|passing> "
                            "[tiny|small|usual|big] [building|cave|outside] [about|asleep|feeding] | site_fauna giant",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (!soloOnly())
                                {
                                    return;
                                }
                                SiteFauna::Wanted wanted;
                                for (size_t i = 1; i < args.size(); ++i)
                                {
                                    const std::string& word = args[i];
                                    wanted.presence = word == "none" ? 0 : word == "lives" ? 1 : word == "passing" ? 2 : wanted.presence;
                                    wanted.size = word == "tiny" ? 1 : word == "small" ? 2 : word == "usual" ? 3 : word == "big" ? 4 : wanted.size;
                                    wanted.lair = word == "building" ? 1 : word == "cave" ? 2 : word == "outside" ? 3 : wanted.lair;
                                    wanted.doing = word == "about" ? 0 : word == "asleep" ? 1 : word == "feeding" ? 2 : wanted.doing;
                                    wanted.giant = word == "giant" ? 1 : (word == "none" || word == "lives" || word == "passing") ? 0 : wanted.giant;
                                }
                                m_siteFaunaPreview = wanted;
                            });
    console.RegisterCommand("site_water", "Build the next site with this water rather than its world's: site_water <none|lakes|coast|island|seabed>, world for the world's own",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (soloOnly())
                                {
                                    m_siteWaterPreview = args.size() >= 2 && args[1] != "world" ? args[1] : std::string();
                                }
                            });
    console.RegisterCommand("site_temperature", "Build the next site as this warm, degrees Celsius -- its water ice below -2: site_temperature <degrees>, world for the place's own",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (soloOnly())
                                {
                                    m_siteTemperaturePreview = args.size() >= 2 && args[1] != "world" ? std::strtof(args[1].c_str(), nullptr)
                                                                                                      : std::numeric_limits<float>::quiet_NaN();
                                }
                            });
    console.RegisterCommand("site_fog", "How foggy the site is, over its weather and the hour, 0 for clear air whatever it is doing: site_fog <0 to 1> | site_fog world",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2)
                                {
                                    m_app->GetConsole().Print("site_fog " + (cv_siteFog.Get() < 0.0f ? std::string("world") : std::to_string(cv_siteFog.Get())) +
                                                              " (now " + std::to_string(m_fogginess) + "); r.site_fog_scale, r.fog_start and r.fog_end too");
                                    return;
                                }
                                cv_siteFog.Set(args[1] == "world" ? -1.0f : std::clamp(std::strtof(args[1].c_str(), nullptr), 0.0f, 1.0f));
                            });
    console.SetCompleter("site_fog", [](size_t argument) { return argument == 1 ? std::vector<std::string>{"0", "0.3", "0.6", "1", "world"} : std::vector<std::string>{}; });
    console.RegisterCommand("site_deck", "Put a cloud deck over this site whatever its weather, the bare test map too: site_deck <cover 0-1> [base m] [thickness m] [density] | site_deck off",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2 || args[1] == "off")
                                {
                                    m_deckPreview.x = -1.0f;
                                    return;
                                }
                                m_deckPreview = {std::clamp(std::strtof(args[1].c_str(), nullptr), 0.0f, 1.0f), args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : 1150.0f,
                                                 args.size() >= 4 ? std::strtof(args[3].c_str(), nullptr) : 800.0f, args.size() >= 5 ? std::strtof(args[4].c_str(), nullptr) : 0.006f};
                            });
    console.RegisterCommand("site_flood", "Build the next site with a building flooded -- the first with a basement, the water standing somewhere in its basements, or at so many metres over its lowest floor: site_flood <on|off> [metres]",
                            [this, soloOnly](const std::vector<std::string>& args)
                            {
                                if (soloOnly())
                                {
                                    m_siteFloodPreview = args.size() < 2 || args[1] == "on";
                                    m_siteFloodLevelPreview = args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : -1.0f;
                                    m_app->GetConsole().Print(std::string("The next site's first building with a basement ") + (m_siteFloodPreview ? "flooded." : "as it comes."));
                                }
                            });
    // Straight to a new site of any kind, from anywhere (the title screen too)
    console.RegisterCommand(
        "test_site",
        "Go straight to a new site of any kind, no world needed: test_site <biome> [flat|rolling|mountainous|canyons|cratered|dunes|islands|icesheet|glacial|lavaplain|karst|highlands|mesas|pillars|crystalfields|any] "
        "[none|lakes|coast|island|seabed|any] [any|facility|station|survey|wreck|signal|lab|mining|refinery|depot|habitat|relay|observatory|camp|cave|ruin|bunker] [seed]",
        [this, soloOnly](const std::vector<std::string>& args)
        {
            std::string biomes;
            for (const BiomeDef& biome : m_universeData.biomes)
            {
                if (!biome.surface.empty())
                {
                    biomes += (biomes.empty() ? "" : " ") + biome.id;
                }
            }
            if (args.size() < 2 || m_universeData.Biome(args[1]) == nullptr)
            {
                m_app->GetConsole().PrintError("Usage: test_site <biome> [ground] [water] [kind] [seed]. Biomes: " + biomes);
                return;
            }
            m_siteHour = -1.0f; // A new site
            // Played together, the host's to make
            if (m_sessionMode == SessionMode::Client)
            {
                m_app->GetConsole().PrintError("A test site is the host's to make: everybody goes to it together.");
                return;
            }
            m_outpostTest = {};
            m_siteBiomePreview = args[1];
            m_siteTerrainPreview = args.size() >= 3 && args[2] != "any" ? args[2] : std::string();
            m_siteWaterPreview = args.size() >= 4 && args[3] != "any" ? args[3] : std::string();
            // What kind of place
            const auto numeric = [](const std::string& word) { return !word.empty() && word.find_first_not_of("0123456789") == std::string::npos; };
            const bool kindGiven = args.size() >= 5 && !numeric(args[4]);
            const std::string kind = kindGiven ? args[4] : std::string("any");
            const size_t seedAt = kindGiven ? 5 : 4;
            const bool seedGiven = args.size() > seedAt;
            const auto base = static_cast<uint16_t>(seedGiven ? std::clamp(std::atoi(args[seedAt].c_str()), 1, 65535)
                                                              : 1 + ClockDraw() % 65535);
            const std::optional<uint16_t> found = TestSiteSeed(kind, base, seedGiven);
            if (!found)
            {
                m_app->GetConsole().PrintError("No such kind of site, or none found near that seed: " + kind + ". Kinds: " + TestSiteKinds());
                return;
            }
            const uint16_t seed = *found;
            if (m_screen == Screen::Title)
            {
                StopSession();
                EnterWorld();
            }
            // With no campaign open, a world to stand on all the same
            const bool scratch = !m_campaignOpen;
            if (scratch)
            {
                const uint64_t world = 0x5173u;
                m_universe.Reset(world, &m_universeData);
                m_campaign = CampaignState::Begin("Site test", world, m_universe);
                m_campaignFolder.clear();
                m_campaignOpen = true;
            }
            ChangeFacility(seed);
            GoToMap(MapChoice::Facility);
            if (scratch)
            {
                m_app->GetConsole().Execute("day_hour 11");
            }
            const SitePlan& plan = m_facility.Plan();
            const SitePlan::SiteKind siteKind = SitePlan::KindOf(seed);
            int ruins = 0;
            int bunkers = 0;
            int flooded = 0;
            for (const FacilityLayout& building : plan.buildings)
            {
                ruins += building.ruin.Has() ? 1 : 0;
                bunkers += building.ground > 0 ? 1 : 0;
                flooded += building.flooded >= 0 ? 1 : 0;
            }
            std::string has;
            const auto count = [&has](int n, const char* one, const char* many, const char* reach)
            {
                if (n > 0)
                {
                    has += (has.empty() ? "" : ", ") + std::to_string(n) + " " + (n > 1 ? many : one) + (*reach != 0 ? std::string(" (") + reach + ")" : std::string());
                }
            };
            count(static_cast<int>(plan.caves.size()), "cave", "caves", "site_cave");
            count(static_cast<int>(m_facility.Ice().size()), "place with thin ice", "places with thin ice", "site_ice");
            {
                int joined = 0;
                for (const SitePlan::Cave& cave : plan.caves)
                {
                    joined += static_cast<int>(cave.joins.size());
                }
                count(joined, "building joined to a cave", "buildings joined to caves", "site_cave 0 1");
            }
            count(ruins, "half-fallen building", "half-fallen buildings", "");
            count(bunkers, "building with basements", "buildings with basements", "site_stairs");
            count(flooded, "flooded building", "flooded buildings", "site_flooded");
            const SitePlan::FacilityType siteType = SitePlan::TypeOf(seed, siteKind);
            m_app->GetConsole().Print("Site " + std::to_string(seed) + ": " + TestSiteKindName(siteKind) + (siteType == SitePlan::FacilityType::None ? std::string() : std::string(", ") + SitePlan::TypeName(siteType)) +
                                      ", " + args[1] + (m_siteTerrainPreview.empty() ? "" : ", " + m_siteTerrainPreview) +
                                      (m_siteWaterPreview.empty() ? "" : ", water " + m_siteWaterPreview) + (has.empty() ? "" : "; " + has) +
                                      (plan.InSpace() ? ". test_station again for another." : ". site_weather and day_hour set the weather and the time; test_site again for another."));
            PRED_LOG_INFO(Gameplay, "test_site: seed {} {} {}; {}", seed, TestSiteKindName(siteKind), SitePlan::TypeName(siteType), has);
        });
    // Straight to any outpost, the ship down at it
    console.RegisterCommand(
        "test_outpost",
        "Go straight to an outpost on any kind of world, no world needed: test_outpost <biome|any> [owner|any|abandoned] [seed] [pad] [ground|any] [water|any], or test_outpost off for the one that is there",
        [this](const std::vector<std::string>& args)
        {
            const auto refuse = [this](const std::string& why) { m_app->GetConsole().PrintError(why); };
            if (m_sessionMode == SessionMode::Client)
            {
                refuse("A test outpost is the host's to make: everybody goes to it together.");
                return;
            }
            std::vector<std::string> biomes;
            std::string all;
            for (const BiomeDef& biome : m_universeData.biomes)
            {
                // None stand on the sea's floor
                if (!biome.surface.empty() && biome.id != "oceanic")
                {
                    biomes.push_back(biome.id);
                    all += " " + biome.id;
                }
            }
            const std::string biome = args.size() >= 2 ? args[1] : std::string("any");
            const bool off = biome == "off";
            if (!off && biome != "any" && std::find(biomes.begin(), biomes.end(), biome) == biomes.end())
            {
                refuse("Usage: test_outpost <biome|any> [owner|any|abandoned] [seed] [pad]. Biomes:" + all);
                return;
            }
            if (m_campaignOpen && m_screen != Screen::Title && !m_campaign.landed)
            {
                refuse("The ship is in space. Land it at an outpost first, or use this from the title screen.");
                return;
            }
            const auto draw = static_cast<uint32_t>(ClockDraw());
            OutpostTest test;
            std::string world;
            std::string land;
            std::string water;
            if (!off)
            {
                const uint32_t seed = args.size() >= 4 ? static_cast<uint32_t>(std::strtoul(args[3].c_str(), nullptr, 10)) : 0u;
                test.seed = seed != 0 ? seed : 1u + draw % 99999u;
                world = biome != "any" ? biome : biomes[(test.seed * 2654435761u >> 9) % biomes.size()];
                std::vector<std::string> owners;
                std::string owner = args.size() >= 3 ? args[2] : std::string("any");
                std::string known;
                for (const OwnerDef& each : m_universeData.owners)
                {
                    known += " " + each.id;
                    if (owner == "any" ? !each.abandoned : owner == "abandoned" ? each.abandoned : each.id == owner)
                    {
                        owners.push_back(each.id);
                    }
                }
                if (owners.empty())
                {
                    refuse("No such owner: " + owner + ". Owners: any abandoned" + known);
                    return;
                }
                test.owner = owners[(test.seed * 2246822519u >> 7) % owners.size()];
                // The land its world might have
                land = args.size() >= 6 && args[5] != "any" ? args[5] : std::string();
                water = args.size() >= 7 && args[6] != "any" ? args[6] : std::string();
                if (const BiomeDef* kind = m_universeData.Biome(world); kind != nullptr && land.empty())
                {
                    float total = 0.0f;
                    for (const auto& [id, weight] : kind->terrains)
                    {
                        total += weight;
                    }
                    float at = total * static_cast<float>((test.seed * 3266489917u >> 8) & 1023u) / 1024.0f;
                    for (const auto& [id, weight] : kind->terrains)
                    {
                        land = at >= 0.0f ? id : land;
                        at -= weight;
                    }
                }
                test.pad = args.size() >= 5 ? std::clamp(std::atoi(args[4].c_str()) - 1, 0, 63) : static_cast<int>(draw >> 9 & 31u);
            }
            if (m_screen == Screen::Title)
            {
                StopSession();
                EnterWorld();
            }
            const bool scratch = !m_campaignOpen;
            if (scratch)
            {
                const uint64_t universe = 0x5173u;
                m_universe.Reset(universe, &m_universeData);
                m_campaign = CampaignState::Begin("Outpost test", universe, m_universe);
                m_campaignFolder.clear();
                m_campaignOpen = true;
            }
            m_outpostTest = test;
            m_siteBiomePreview = world;
            m_siteTerrainPreview = land;
            m_siteWaterPreview = water;
            SendSiteChoices();
            CampaignChanged();
            m_outpostAtOnce = true;
            GoToMap(MapChoice::Ship);
            if (scratch)
            {
                m_app->GetConsole().Execute("day_hour 11");
            }
            if (off)
            {
                m_app->GetConsole().Print("Back to the outpost that is there.");
                return;
            }
            const StarSystem* system = CurrentSystem();
            const FieldLook field = FieldAt(system, m_campaign.body, m_campaign.travel.region);
            const auto layout = Outpost::Generate(field.seed, field.ground, field.rock, field.style, field.berth);
            const std::string line = "test_outpost " + world + " " + test.owner + " " + std::to_string(test.seed) + " " + std::to_string(layout->berths.front().index + 1) + " " + (land.empty() ? std::string("any") : land) + (water.empty() ? std::string() : " " + water);
            m_app->GetConsole().Print("Outpost " + std::to_string(test.seed) + ": " + world + ", owner " + test.owner + ", " + std::to_string(layout->buildings.size()) + " buildings, on pad " +
                                      std::to_string(layout->berths.front().index + 1) + " of " + std::to_string(layout->berths.size()) + ". Made again by: " + line);
            PRED_LOG_INFO(Gameplay, "test_outpost: {}", line);
        });
    // Where you are, as test_site would make it again
    console.RegisterCommand(
        "site_seed", "The site you are on: its seed, biome, ground and water, and the test_site line that makes it again",
        [this](const std::vector<std::string>&)
        {
            if (m_facility.Seed() == 0)
            {
                m_app->GetConsole().PrintError("Not on a site.");
                return;
            }
            const uint16_t seed = m_facility.Seed();
            const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr;
            const Body* body = system != nullptr ? system->Find(m_campaign.body) : nullptr;
            const SiteMap::Look& look = m_facility.GetLook();
            std::string terrain = !m_siteTerrainPreview.empty() ? m_siteTerrainPreview : body != nullptr ? body->terrain : std::string();
            if (terrain.empty())
            {
                terrain = "any";
            }
            const char* water = look.water == SiteTerrain::Water::Lakes    ? "lakes"
                                : look.water == SiteTerrain::Water::Coast  ? "coast"
                                : look.water == SiteTerrain::Water::Island ? "island"
                                : look.water == SiteTerrain::Water::Seabed ? "seabed"
                                                                           : "none";
            const std::string biome = look.biome.empty() ? std::string("temperate") : look.biome;
            const SitePlan::SiteKind kind = SitePlan::KindOf(seed);
            const SitePlan::FacilityType type = SitePlan::TypeOf(seed, kind);
            const std::string line = "test_site " + biome + " " + terrain + " " + water + " any " + std::to_string(seed);
            m_app->GetConsole().Print("Site " + std::to_string(seed) + ": " + TestSiteKindName(kind) +
                                      (type == SitePlan::FacilityType::None ? std::string() : std::string(", ") + SitePlan::TypeName(type)) + ", " +
                                      biome + ", " + terrain + ", water " + water + (body != nullptr ? ", on " + body->name : std::string()));
            m_app->GetConsole().Print("Made again by: " + line);
            PRED_LOG_INFO(Gameplay, "site_seed: {}", line);
        });
    {
        const auto biomes = [this]
        {
            std::vector<std::string> ids;
            for (const BiomeDef& biome : m_universeData.biomes)
            {
                if (!biome.surface.empty())
                {
                    ids.push_back(biome.id);
                }
            }
            return ids;
        };
        const std::vector<std::string> grounds{"flat", "rolling", "mountainous", "canyons", "cratered", "dunes", "islands", "icesheet", "glacial", "lavaplain", "karst", "highlands", "mesas", "pillars", "crystalfields"};
        const std::vector<std::string> waters{"none", "lakes", "coast", "island", "seabed"};
        const auto with = [](std::vector<std::string> values, const char* extra)
        {
            values.emplace_back(extra);
            return values;
        };
        console.SetCompleter("test_site",
                             [=](size_t argument)
                             {
                                 return argument == 1   ? biomes()
                                        : argument == 2 ? with(grounds, "any")
                                        : argument == 3 ? with(waters, "any")
                                        : argument == 4 ? TestSiteWords()
                                                        : std::vector<std::string>{};
                             });
        console.SetCompleter("test_station",
                             [](size_t argument) { return argument == 1 ? std::vector<std::string>{"any", "dead", "running", "drifter", "freighter", "dock"} : std::vector<std::string>{}; });
        console.SetCompleter("test_outpost",
                             [this, biomes, grounds, with](size_t argument)
                             {
                                 std::vector<std::string> words;
                                 if (argument == 1)
                                 {
                                     words = biomes();
                                     std::erase(words, "oceanic");
                                     words.insert(words.end(), {"any", "off"});
                                 }
                                 else if (argument == 2)
                                 {
                                     words = {"any"};
                                     for (const OwnerDef& owner : m_universeData.owners)
                                     {
                                         words.push_back(owner.id);
                                     }
                                 }
                                 else if (argument == 4)
                                 {
                                     words = {"1", "2", "3", "4"};
                                 }
                                 else if (argument == 5)
                                 {
                                     words = with(grounds, "any");
                                 }
                                 else if (argument == 6)
                                 {
                                     words = {"any", "none", "lakes", "coast"};
                                 }
                                 return words;
                             });
        console.SetCompleter("outpost_find",
                             [this](size_t argument)
                             {
                                 std::set<std::string> names;
                                 for (const Outpost::Layout::Place& place : argument == 1 ? OutpostPlaces() : std::vector<Outpost::Layout::Place>{})
                                 {
                                     names.insert(place.name);
                                 }
                                 return std::vector<std::string>(names.begin(), names.end());
                             });
        console.SetCompleter("outpost_visit", [](size_t argument) { return argument == 1 ? std::vector<std::string>{"coming", "leaving"} : std::vector<std::string>{}; });
        console.SetCompleter("site_biome", [=](size_t argument) { return argument == 1 ? with(biomes(), "none") : std::vector<std::string>{}; });
        console.SetCompleter("site_terrain", [=](size_t argument) { return argument == 1 ? with(grounds, "none") : std::vector<std::string>{}; });
        console.SetCompleter("site_water", [=](size_t argument) { return argument == 1 ? with(waters, "world") : std::vector<std::string>{}; });
        console.SetCompleter("site_weather",
                             [](size_t argument)
                             {
                                 return argument == 1   ? std::vector<std::string>{"none", "snow", "blizzard", "rain", "storm", "dust", "sandstorm", "ash"}
                                        : argument == 2 ? std::vector<std::string>{"0.3", "0.6", "1"}
                                        : argument == 3 ? std::vector<std::string>{"now"}
                                                        : std::vector<std::string>{};
                             });
        console.SetCompleter("day_hour", [](size_t argument)
                             { return argument == 1 ? std::vector<std::string>{"6", "9", "12", "15", "18", "21", "0"} : std::vector<std::string>{}; });
    }
    // Played together, the host's to set and everybody's to see
    console.RegisterCommand("site_weather", "What falls at the site, or round the outpost, you are at, coming on over a while or at once (played together, for everybody): site_weather <none|snow|blizzard|rain|storm|dust|sandstorm|ash> [amount 0-1] [now]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2)
                                {
                                    m_app->GetConsole().PrintError("Usage: site_weather <none|snow|blizzard|rain|storm|dust|sandstorm|ash> [amount 0-1] [now]");
                                    return;
                                }
                                if (ForwardToHost(args))
                                {
                                    return;
                                }
                                const bool now = std::find(args.begin() + 2, args.end(), "now") != args.end();
                                // The heaviest of each by its own name
                                const bool heavy = args[1] == "storm" || args[1] == "blizzard" || args[1] == "sandstorm";
                                const std::string falls = args[1] == "storm" ? "rain" : args[1] == "blizzard" ? "snow" : args[1] == "sandstorm" ? "dust" : args[1];
                                HoldSiteWeather(falls, args.size() >= 3 && args[2] != "now" ? std::strtof(args[2].c_str(), nullptr) : heavy ? 1.0f : 0.7f, now);
                            });
    console.RegisterCommand("site_storm", "A storm on its way to the site you are at: site_storm [seconds until it is here] [dust|snow|rain|ash]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (ForwardToHost(args))
                                {
                                    return;
                                }
                                const float in = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 90.0f;
                                LetSiteWeather(args.size() >= 3 ? args[2] : "dust", 0.3f);
                                // The next to come in good daylight
                                const StarSystem* system = CurrentSystem();
                                const Body* body = system != nullptr && m_campaignOpen ? system->Find(m_campaign.body) : nullptr;
                                const int region = m_campaign.travel.region;
                                const bool onWorld = body != nullptr && region >= 0 && region < static_cast<int>(body->regions.size());
                                double here = std::max(m_campaign.clock, 1900.0) + in;
                                for (int k = 0; k < 4000; ++k)
                                {
                                    here = Weather::NextFront(m_facility.Seed(), here + 1.0);
                                    m_campaign.clock = here - in;
                                    if (!onWorld || glm::dot(AreaOnGlobe(body->regions[static_cast<size_t>(region)]), SunOverBody(*system, *body)) > 0.45f)
                                    {
                                        break;
                                    }
                                }
                                CampaignChanged();
                                // Facing where it comes from
                                const float blows = SiteMap::WindAngle(m_facility.Seed());
                                m_lookYaw = std::atan2(-std::cos(blows), std::sin(blows));
                                m_lookPitch = 0.05f;
                                PRED_LOG_INFO(Gameplay, "site_storm: here in {:.0f} s, from {:.0f} degrees", in, glm::degrees(m_lookYaw));
                            });
    console.RegisterCommand("ground_marks", "Press one of everything into the ground ahead: boots, a tyre, paws, a drag, a box and a crater",
                            [this](const std::vector<std::string>&)
                            {
                                const glm::vec3 ahead{std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)};
                                const glm::vec3 right{std::cos(m_lookYaw), 0.0f, std::sin(m_lookYaw)};
                                const auto at = [&](float along, float across)
                                {
                                    glm::vec3 place = m_player.State().position + ahead * along + right * across;
                                    const SiteMap* ground = GroundHere(place);
                                    place.y = ground != nullptr ? ground->Terrain().Height(place.x, place.z) : place.y;
                                    return place;
                                };
                                for (int i = 0; i < 9; ++i)
                                {
                                    PressFoot(at(1.0f + 0.66f * static_cast<float>(i), i % 2 == 0 ? -0.1f : 0.1f), m_lookYaw, i % 2 == 0, 1.0f);
                                    PressPaw(at(1.2f + 0.8f * static_cast<float>(i), 1.9f + (i % 2 == 0 ? -0.2f : 0.2f)), m_lookYaw, 0.1f, 4, 1.3f);
                                }
                                const glm::vec3 middle = at(3.0f, -0.9f);
                                const Soft soft = SoftAt(middle);
                                GroundMarks::Mark mark;
                                mark.made = m_groundAge;
                                mark.when = m_campaign.clock;
                                soft.Give(mark);
                                mark.way = {ahead.x, ahead.z};
                                for (const float side : {-0.17f, 0.17f})
                                {
                                    const glm::vec3 place = at(3.6f, -0.9f + side);
                                    mark.shape = GroundMarks::Shape::Tyre;
                                    mark.at = {place.x, place.z};
                                    mark.half = {0.021f, 2.6f};
                                    mark.depth = soft.depth * 0.55f;
                                    m_groundMarks.Leave(mark);
                                }
                                const glm::vec3 dragged = at(3.4f, 0.9f);
                                mark.shape = GroundMarks::Shape::Drag;
                                mark.at = {dragged.x, dragged.z};
                                mark.half = {0.2f, 1.2f};
                                mark.depth = soft.depth * 0.7f;
                                m_groundMarks.Leave(mark);
                                const glm::vec3 laid = at(2.4f, -1.7f);
                                mark.shape = GroundMarks::Shape::Block;
                                mark.at = {laid.x, laid.z};
                                mark.half = {0.2f, 0.3f};
                                mark.depth = soft.depth * 0.6f;
                                m_groundMarks.Leave(mark);
                                PressBlow(at(4.6f, -1.9f), 0.5f, 0.11f);
                                PRED_LOG_INFO(Gameplay, "ground_marks: a boot goes {:.3f} m in here; {} marks", soft.depth, m_groundMarks.Count());
                            });
    console.RegisterCommand("ripple_trail", "Leave rings on the water ahead of the eye, as if somebody had just waded across it: ripple_trail [steps]",
                            [this](const std::vector<std::string>& args)
                            {
                                const int steps = args.size() >= 2 ? std::clamp(std::atoi(args[1].c_str()), 1, 16) : 8;
                                const glm::vec3 ahead = glm::normalize(glm::vec3(std::sin(m_lookYaw), 0.0f, -std::cos(m_lookYaw)));
                                for (int i = 0; i < steps; ++i)
                                {
                                    // The furthest first and so the oldest
                                    AddRipple(m_renderEye + ahead * (1.5f + 0.6f * static_cast<float>(steps - i)), 0.7f,
                                              -0.3f * static_cast<float>(steps - i));
                                }
                            });
    console.RegisterCommand("env", "Log the light and the air as they are drawn now: the sun, the sky and ground light, the fog, the cloud",
                            [this](const std::vector<std::string>&)
                            {
                                const Environment& e = m_scene.GetEnvironment();
                                PRED_LOG_INFO(Gameplay, "env: sun {:.3f} x ({:.2f} {:.2f} {:.2f}) from {:.2f} {:.2f} {:.2f}; sky light {:.3f} {:.3f} {:.3f}; ground light {:.3f} {:.3f} {:.3f}",
                                              e.sunIntensity, e.sunColor.x, e.sunColor.y, e.sunColor.z, -e.sunDirection.x, -e.sunDirection.y, -e.sunDirection.z,
                                              e.ambientSky.x, e.ambientSky.y, e.ambientSky.z, e.ambientGround.x, e.ambientGround.y, e.ambientGround.z);
                                PRED_LOG_INFO(Gameplay, "env: fog {:.3f} {:.3f} {:.3f} from {:.0f} to {:.0f} m, {:.0f} m deep, faded at its rim {:.2f}; cloud {:.2f} deck {:.2f} dark {:.2f}; haze {:.2f}",
                                              e.fogColor.x, e.fogColor.y, e.fogColor.z, e.fogStart, e.fogEnd, e.fogHeight, e.fogFromAmount, e.cloudCover, e.deckCover,
                                              e.cloudDark, e.skyHaze);
                                PRED_LOG_INFO(Gameplay, "env: the horizon {:.2f} degrees under the level", glm::degrees(std::asin(std::clamp(e.horizonDip, 0.0f, 1.0f))));
                                const VehicleProp& craft = m_map == MapChoice::Facility ? m_facility.Shuttle() : m_ship.Shuttle();
                                const glm::vec3 across = craft.Built() ? glm::inverse(craft.Shown().rotation) * -e.sunDirection : glm::vec3(0.0f);
                                PRED_LOG_INFO(Gameplay, "env: the sun from the shuttle's own side {:.2f} {:.2f} {:.2f}", across.x, across.y, across.z);
                                PRED_LOG_INFO(Gameplay, "env: weather {} climate {:.2f} spell {:.2f} at clock {:.0f}", m_facility.GetLook().weather,
                                              m_climateAmount, Weather::SpellAt(m_facility.Seed(), m_campaign.clock), m_campaign.clock);
                            });
    console.RegisterCommand("far_things", "Log what is drawn further than this from the eye, by name, with how many and the nearest: far_things [metres]",
                            [this](const std::vector<std::string>& args)
                            {
                                const float beyond = args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : 300.0f;
                                std::map<std::string, std::pair<int, glm::vec3>> found;
                                m_scene.ForEachMeshRenderer([&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
                                {
                                    if (!renderer.visible || glm::distance(transform.position, m_renderEye) < beyond)
                                    {
                                        return;
                                    }
                                    auto& [count, at] = found[m_scene.Name(entity)];
                                    if (count == 0 || glm::distance(transform.position, m_renderEye) < glm::distance(at, m_renderEye))
                                    {
                                        at = transform.position;
                                    }
                                    ++count;
                                });
                                for (const auto& [name, seen] : found)
                                {
                                    PRED_LOG_INFO(Gameplay, "far: {} x{}, nearest at {:.0f} {:.0f} {:.0f}", name, seen.first, seen.second.x, seen.second.y, seen.second.z);
                                }
                            });
    console.RegisterCommand("lightning_now", "In a storm, lightning now, to see it: lightning_now [yaw degrees] [metres off]",
                            [this](const std::vector<std::string>& args)
                            {
                                m_lightningIn = 0.0f;
                                m_lightningAim = {args.size() >= 2 ? std::strtof(args[1].c_str(), nullptr) : -1.0f,
                                                  args.size() >= 3 ? std::strtof(args[2].c_str(), nullptr) : -1.0f};
                            });
    console.RegisterCommand("land_region","Pick where the shuttle goes down on the world the ship is over, as the map does: land_region <region>",
                            [this](const std::vector<std::string>& args) { ChooseLandingRegion(args.size() >= 2 ? std::atoi(args[1].c_str()) : 0); });
    console.RegisterCommand("contract_go", "Take on the first contract offered in this system and put the ship in orbit over it (the host)",
                            [this](const std::vector<std::string>&)
                            {
                                if (!m_campaignOpen || m_sessionMode == SessionMode::Client)
                                {
                                    return;
                                }
                                for (const CampaignState::Contract& offered : m_campaign.contracts)
                                {
                                    if (offered.Closed() || offered.system != m_campaign.system || offered.body != m_campaign.body)
                                    {
                                        continue;
                                    }
                                    const int region = offered.region;
                                    AskCampaign(CampaignAction::AcceptContract, static_cast<int>(offered.id));
                                    Travel::Lift(m_campaign);
                                    m_campaign.doorOpen = false;
                                    CampaignChanged();
                                    ChooseLandingRegion(region);
                                    return;
                                }
                                m_app->GetConsole().PrintError("No contract offered on the world the ship is at");
                            });
    console.RegisterCommand("contracts_skip", "Count the first contracts as done and paid, the first three or as many as given (the host): contracts_skip [how many]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_campaignOpen || m_sessionMode == SessionMode::Client || m_map != MapChoice::Ship)
                                {
                                    m_app->GetConsole().PrintError("Only for the host, aboard the ship in a campaign");
                                    return;
                                }
                                const int all = static_cast<int>(m_contractRules.set.size());
                                const int upTo = std::clamp(args.size() >= 2 ? std::atoi(args[1].c_str()) : m_contractRules.setAlone, 0, all);
                                for (; m_campaign.setContractsDone < upTo; ++m_campaign.setContractsDone)
                                {
                                    m_campaign.credits += m_contractRules.set[static_cast<size_t>(m_campaign.setContractsDone)].reward;
                                }
                                std::erase_if(m_campaign.contracts, [upTo](const CampaignState::Contract& contract) { return contract.set >= 0 && contract.set < upTo && !contract.Closed(); });
                                m_terminalDirty = true;
                                CampaignChanged();
                                m_app->GetConsole().Print(std::to_string(m_campaign.setContractsDone) + " of the first " + std::to_string(all) + " contracts done, " + std::to_string(m_campaign.credits) + " credits");
                            });
    console.RegisterCommand("test_station",
                            "Go straight to a station or an abandoned ship, no world needed: test_station [any|dead|running|drifter|freighter] [seed]. "
                            "Or, aboard the ship in a campaign, have her come in to this system's nth station she docks at (travel_now ends it): test_station dock [n]",
                            [this](const std::vector<std::string>& args)
                            {
                                const std::string kind = args.size() > 1 ? args[1] : std::string("any");
                                if (kind != "dock")
                                {
                                    const bool either = kind == "any";
                                    if (!either && kind != "dead" && kind != "running" && kind != "drifter" && kind != "freighter")
                                    {
                                        m_app->GetConsole().PrintError("Usage: test_station [any|dead|running|drifter|freighter|dock] [seed]");
                                        return;
                                    }
                                    uint32_t seed = args.size() > 2 ? static_cast<uint32_t>(std::max(std::atoi(args[2].c_str()), 0)) : static_cast<uint32_t>(ClockDraw());
                                    const bool ship = kind == "drifter" || kind == "freighter";
                                    while (!ship && !either && SitePlan::Dead(SitePlan::SeedFor(static_cast<uint16_t>(seed & 0x1FFFu), SitePlan::SiteKind::Hulk)) != (kind == "dead"))
                                    {
                                        ++seed;
                                    }
                                    m_app->GetConsole().Execute("test_site barren any any " + (ship ? kind : std::string("hulk")) + " " + std::to_string(std::max(seed & 0x1FFFu, 1u)));
                                    return;
                                }
                                const StarSystem* system = CurrentSystem();
                                if (!m_campaignOpen || system == nullptr || !IsAuthority() || m_map != MapChoice::Ship)
                                {
                                    m_app->GetConsole().PrintError("Only on the host, aboard the ship in a campaign");
                                    return;
                                }
                                int left = args.size() > 2 ? std::max(std::atoi(args[2].c_str()), 1) : 1;
                                for (const Body& body : system->bodies)
                                {
                                    if (body.kind != BodyKind::Station || !RegionIsPort(body, 0) || --left > 0)
                                    {
                                        continue;
                                    }
                                    Travel::Lift(m_campaign);
                                    CampaignState::Travel& travel = m_campaign.travel;
                                    travel.underway = false;
                                    travel.interstellar = false;
                                    travel.target = -1;
                                    travel.from = -1;
                                    travel.region = -1;
                                    travel.overAt = glm::vec3(0.0f);
                                    travel.position = system->PositionD(body.index, m_campaign.clock);
                                    m_campaign.body = body.index;
                                    m_campaign.region = -1;
                                    m_campaign.doorOpen = false;
                                    m_player.Teleport(m_ship.Spawn(LocalPlayerId()));
                                    ArriveAtBody(false);
                                    return;
                                }
                                m_app->GetConsole().PrintError("There is no such station in " + system->name);
                            });
    console.RegisterCommand("sky_sight", "What stands far off in the sky, whatever the system has: sky_sight <none|blackhole|pulsar|shell|galaxy|cluster|system>",
                            [this](const std::vector<std::string>& args)
                            {
                                for (int i = 0; args.size() > 1 && i < SkySight::kKinds; ++i)
                                {
                                    if (args[1] == SkySight::Name(static_cast<SkySight::Kind>(i)))
                                    {
                                        m_sightTest = i;
                                        if (const StarSystem* system = m_campaignOpen ? CurrentSystem() : nullptr; system != nullptr && i > 0)
                                        {
                                            const glm::vec3 way = glm::transpose(m_spaceStarTurn) * SkySight::Make(static_cast<SkySight::Kind>(i), system->seed).towards;
                                            char where[96];
                                            std::snprintf(where, sizeof(where), "It is at yaw %.0f, pitch %.0f", glm::degrees(std::atan2(way.x, -way.z)), glm::degrees(std::asin(std::clamp(way.y, -1.0f, 1.0f))));
                                            m_app->GetConsole().Print(where);
                                            if (m_cameraMode == CameraMode::Fly)
                                            {
                                                m_lookYaw = std::atan2(way.x, -way.z);
                                                m_lookPitch = std::asin(std::clamp(way.y, -1.0f, 1.0f));
                                            }
                                        }
                                        return;
                                    }
                                }
                                m_sightTest = -1;
                            });
    console.RegisterCommand("orbit_here", "Put the ship in orbit of the body it is landed on, without the cinematic (the host)",
                            [this](const std::vector<std::string>&)
                            {
                                if (!m_campaignOpen || m_sessionMode == SessionMode::Client)
                                {
                                    return;
                                }
                                Travel::Lift(m_campaign);
                                m_campaign.doorOpen = false;
                                CampaignChanged();
                            });
    console.RegisterCommand("day_hour", "Move the campaign's clock on to an hour of the day where the ship is (the host): day_hour <0 to 24>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 2 || m_sessionMode == SessionMode::Client)
                                {
                                    m_app->GetConsole().PrintError("Usage, on the host: day_hour <hour>");
                                    return;
                                }
                                const float wanted = std::fmod(std::clamp(std::stof(args[1]), 0.0f, 24.0f), 24.0f);
                                const StarSystem* system = CurrentSystem();
                                const Body* body = system != nullptr && m_campaignOpen ? system->Find(m_campaign.body) : nullptr;
                                const int region = m_campaign.travel.region;
                                // A site that is not a place on a world (test_site, facility)
                                if (body == nullptr || region < 0 || region >= static_cast<int>(body->regions.size()))
                                {
                                    m_siteHour = wanted;
                                    m_app->GetConsole().Print("This site's own sky set to " + std::to_string(static_cast<int>(wanted)) + ":00.");
                                    return;
                                }
                                const float now = LocalHour(*system, *body, region);
                                const float ahead = std::fmod(wanted - now + 48.0f, 24.0f);
                                m_campaign.clock += static_cast<double>(body->day) * static_cast<double>(ahead / 24.0f);
                                const glm::vec3 up = AreaOnGlobe(body->regions[static_cast<size_t>(region)]);
                                const auto sunHeight = [&] { return glm::dot(up, SunOverBody(*system, *body)); };
                                const bool daytime = wanted > 7.0f && wanted < 17.0f;
                                const bool nightTime = wanted < 4.0f || wanted > 20.0f;
                                if ((daytime && sunHeight() < 0.15f) || (nightTime && sunHeight() > -0.05f))
                                {
                                    const double start = m_campaign.clock;
                                    const int days = std::clamp(static_cast<int>(body->period / std::max(body->day, 1.0f)) + 1, 1, 4000);
                                    bool found = false;
                                    for (int d = 1; d <= days && !found; ++d)
                                    {
                                        m_campaign.clock = start + static_cast<double>(body->day) * static_cast<double>(d);
                                        m_campaign.clock += static_cast<double>(body->day) *
                                                            static_cast<double>(std::fmod(wanted - LocalHour(*system, *body, region) + 48.0f + 12.0f, 24.0f) - 12.0f) / 24.0;
                                        found = daytime ? sunHeight() > 0.15f : sunHeight() < -0.05f;
                                    }
                                    if (!found)
                                    {
                                        m_campaign.clock = start;
                                    }
                                    m_app->GetConsole().Print(found ? std::string("Here it is ") + (daytime ? "polar night" : "midnight sun") +
                                                                          " at this time of year: moved on through the year to a day with the sun " +
                                                                          (daytime ? "up." : "down.")
                                                                    : std::string("The sun is never ") + (daytime ? "up" : "down") + " at that hour here.");
                                }
                                PRED_LOG_INFO(Gameplay, "day_hour: local time was {:.1f}, now {:.1f}, the sun {:.2f} high", now, LocalHour(*system, *body, region), sunHeight());
                                CampaignChanged();
                            });
    console.RegisterCommand("map_open",
                            "Open the navigation map, as the console does: map_open [galaxy | <body to pick out> | body <body> [area]]",
                            [this](const std::vector<std::string>& args)
                            {
                                OpenSystemMap();
                                if (!m_mapOpen || args.size() < 2)
                                {
                                    return;
                                }
                                if (args[1] == "galaxy")
                                {
                                    ApplyMapGalaxy(Travel::GalaxyPosition(m_campaign, m_universe), args.size() >= 3 ? std::stof(args[2]) : 60.0f);
                                }
                                else if (args[1] == "body" && args.size() >= 3)
                                {
                                    ApplyMapSystem(m_campaign.system, -1);
                                    ApplyMapBody(std::atoi(args[2].c_str()));
                                    if (args.size() >= 4)
                                    {
                                        m_mapRegion = std::atoi(args[3].c_str());
                                    }
                                }
                                else
                                {
                                    ApplyMapSystem(m_campaign.system, std::atoi(args[1].c_str()));
                                }
                            });
    console.RegisterCommand("depart", "Set out on the course plotted, as the helm does: depart",
                            [this](const std::vector<std::string>&) { AskCampaign(CampaignAction::Depart); });
    console.RegisterCommand("region", "Choose where to go down on the world the ship is at, as the map does: region <area>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() >= 2)
                                {
                                    AskCampaign(CampaignAction::SetRegion, std::atoi(args[1].c_str()));
                                }
                            });
    console.RegisterCommand("course_system", "Set a course for another system, the nth nearest the ship, and a world there to fly on to: course_system [n] [body]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_campaignOpen)
                                {
                                    return;
                                }
                                const int n = args.size() >= 2 ? std::max(std::atoi(args[1].c_str()), 1) : 1;
                                int seen = 0;
                                for (const SystemId& id : m_universe.Near(Travel::GalaxyPosition(m_campaign, m_universe), 80.0f))
                                {
                                    if (id.Packed() != m_campaign.system && ++seen == n)
                                    {
                                        AskSystemCourse(id.Packed());
                                        if (args.size() >= 3)
                                        {
                                            AskCampaign(CampaignAction::PlotOnward, std::atoi(args[2].c_str()), 0);
                                        }
                                        return;
                                    }
                                }
                            });
    console.RegisterCommand("system_areas", "List the landing areas of the system the ship is in: each body's, with its kind and scan read",
                            [this](const std::vector<std::string>&)
                            {
                                const StarSystem* system = CurrentSystem();
                                if (system == nullptr)
                                {
                                    return;
                                }
                                for (const Body& body : system->bodies)
                                {
                                    for (size_t r = 0; r < body.regions.size(); ++r)
                                    {
                                        const LandingRegion& region = body.regions[r];
                                        PRED_LOG_INFO(Gameplay, "Area: body {} ({}, {} {:.0f} C, air {:.2f}) area {}: {} [{}] {}", body.index, body.name, body.biome, body.temperature, body.air, r, region.designation, region.kind,
                                                      RegionRead(region));
                                    }
                                }
                            });
    console.RegisterCommand("map_close", "Close the system map", [this](const std::vector<std::string>&) { CloseSystemMap(); });
    console.RegisterCommand("map_body", "With the map open, look at one of the system's bodies close: map_body <body>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (m_mapOpen && args.size() >= 2)
                                {
                                    ApplyMapBody(std::atoi(args[1].c_str()), -1);
                                }
                            });
    console.RegisterCommand("course", "Set a course for a body of this system, as the map does: course <body> [region]",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() >= 2)
                                {
                                    AskCampaign(CampaignAction::SetCourse, std::atoi(args[1].c_str()), args.size() >= 3 ? std::atoi(args[2].c_str()) : -1);
                                }
                            });
    console.RegisterCommand("travel_now", "Under way, arrive at once: in orbit of where it is going, or at the end of a crossing; or over the site it is going round to (the host)",
                            [this](const std::vector<std::string>&)
                            {
                                const StarSystem* system = CurrentSystem();
                                if (system != nullptr && IsAuthority() && m_campaign.travel.interstellar)
                                {
                                    m_campaign.travel.departed = m_campaign.clock - static_cast<double>(m_campaign.travel.duration);
                                    return;
                                }
                                const Body* target = system != nullptr ? system->Find(m_campaign.travel.target) : nullptr;
                                // Or going round the orbit to be over a site
                                if (IsAuthority() && !m_campaign.travel.underway && Travel::SecondsToOver(m_campaign) > 0.0f)
                                {
                                    m_campaign.travel.overSince = m_campaign.clock - static_cast<double>(m_campaign.travel.overSeconds);
                                    return;
                                }
                                if (target == nullptr || !IsAuthority() || !m_campaign.travel.underway)
                                {
                                    m_app->GetConsole().PrintError("Only on the host, under way to somewhere");
                                    return;
                                }
                                const glm::dvec3 there = system->PositionD(target->index, m_campaign.clock);
                                glm::vec3 out = glm::vec3(m_campaign.travel.position - there);
                                out = glm::length(out) > 1.0e-12f ? glm::normalize(out) : glm::vec3(1.0f, 0.0f, 0.0f);
                                m_campaign.travel.position = there + glm::dvec3(out * Travel::OrbitRadius(*target));
                                m_campaign.travel.from = -1;
                            });
    // The ship's upgrades
    console.RegisterCommand("upgrade", "Set one of the ship's upgrades to a tier (the host): upgrade <travel|sensors|...> <tier>; on its own, list them",
                            [this](const std::vector<std::string>& args)
                            {
                                if (!m_campaignOpen || m_sessionMode == SessionMode::Client)
                                {
                                    m_app->GetConsole().PrintError("Only on the host, with a campaign open");
                                    return;
                                }
                                if (args.size() < 3)
                                {
                                    m_app->GetConsole().Print("travel " + std::to_string(m_campaign.Upgrade("travel")) + ", sensors " +
                                                              std::to_string(m_campaign.Upgrade("sensors")));
                                    for (const auto& [category, tier] : m_campaign.upgrades)
                                    {
                                        if (category != "travel" && category != "sensors")
                                        {
                                            m_app->GetConsole().Print(category + " " + std::to_string(tier));
                                        }
                                    }
                                    return;
                                }
                                m_campaign.upgrades[args[1]] = std::clamp(std::atoi(args[2].c_str()), 0, 12);
                                CampaignChanged();
                            });
    // A campaign to try things in, without the title
    console.RegisterCommand("suit", "Your suit on, or off into work clothes; its air, tear, warmth and dose set; every part at a tier to look at: suit on|off, suit tier <0-3, -1 for your own>, suit <air> <breach> <warmth> <dose>; how it stands",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() == 3 && args[1] == "tier")
                                {
                                    m_suitTierPreview = std::clamp(std::atoi(args[2].c_str()), -1, 3);
                                    return;
                                }
                                if (args.size() == 2)
                                {
                                    PutSuitOn(args[1] != "off");
                                }
                                SuitState& suit = m_suits[LocalPlayerId()];
                                if (args.size() >= 5)
                                {
                                    suit = {std::strtof(args[1].c_str(), nullptr), std::strtof(args[2].c_str(), nullptr), std::strtof(args[3].c_str(), nullptr),
                                            std::strtof(args[4].c_str(), nullptr)};
                                }
                                char text[200];
                                std::snprintf(text, sizeof(text), "suit %s: air %.2f, breach %.2f, warmth %.2f, dose %.2f; outside %s%s%s cold %.2f heat %.2f radiation %.2f",
                                              SuitWorn(LocalPlayerId()) ? "on" : "off", suit.air, suit.breach, suit.warmth, suit.dose,
                                              m_suitOutside.sheltered ? "sheltered" : "open", m_suitOutside.breathable ? " breathable" : "",
                                              m_suitOutside.toxic ? " toxic" : "", m_suitOutside.cold, m_suitOutside.heat, m_suitOutside.radiation);
                                m_app->GetConsole().Print(text);
                                PRED_LOG_INFO(Gameplay, "{}", text);
                            });
    console.RegisterCommand("ship_paint", "As the host, paint part of the ship (0 hull, 1 trim, 2 accents) or the shuttle (3 hull, 4 trim) one of the yard's colours, or lay them in a pattern (5): ship_paint <part> <colour 0-23>",
                            [this](const std::vector<std::string>& args)
                            {
                                if (args.size() < 3 || !IsAuthority() || !m_campaignOpen)
                                {
                                    m_app->GetConsole().PrintError("Usage, on the host: ship_paint <part 0-4> <colour 0-23>");
                                    return;
                                }
                                if (std::atoi(args[1].c_str()) == ShipTerminal::kPattern)
                                {
                                    ShipTerminal::PutPaint(m_campaign.colors, (ShipTerminal::kPattern << 24) | std::clamp(std::atoi(args[2].c_str()), 0, 255));
                                    CampaignChanged();
                                    return;
                                }
                                const int part = std::clamp(std::atoi(args[1].c_str()), 0, ShipTerminal::kPainted - 1);
                                const int colour = std::clamp(std::atoi(args[2].c_str()), 0, static_cast<int>(ShipTerminal::kPaints.size()) - 1);
                                ShipTerminal::PaintOf(m_campaign.colors, part) = ShipTerminal::kPaints[static_cast<size_t>(colour)];
                                CampaignChanged();
                            });
    console.RegisterCommand("tools", "Open the F3 menu at one of its pages: tools <light|picture|world|cheats|creatures|mission|player|sound|network|show|speed|settings>",
                            [this](const std::vector<std::string>& args)
                            {
                                m_app->SetOverlayVisible(true);
                                m_toolsAsked = args.size() >= 2 ? args[1] : std::string();
                            });
    console.RegisterCommand("campaign_new", "Begin a campaign here, without the title: campaign_new [name] [seed]",
                            [this](const std::vector<std::string>& args)
                            {
                                std::string error;
                                const uint64_t seed = args.size() >= 3 ? std::stoull(args[2]) : FreshSeed();
                                if (!BeginCampaign(args.size() >= 2 ? args[1] : std::string("Test"), seed, error))
                                {
                                    m_app->GetConsole().PrintError(error);
                                    return;
                                }
                                // Suited up already
                                PutSuitOn(true);
                                // Into it, from the title
                                if (m_screen == Screen::Title)
                                {
                                    m_titleMode = TitleMode::Solo;
                                    EnterWorld();
                                }
                            });
    console.RegisterCommand("campaign_open", "Carry on a saved campaign by its folder's name, without the title: campaign_open <folder>",
                            [this](const std::vector<std::string>& args)
                            {
                                std::string error;
                                if (args.size() < 2 || !OpenCampaign(args[1], error))
                                {
                                    m_app->GetConsole().PrintError(args.size() < 2 ? "Usage: campaign_open <folder>" : error);
                                    return;
                                }
                                if (m_screen == Screen::Title)
                                {
                                    m_titleMode = TitleMode::Solo;
                                    EnterWorld();
                                }
                            });
#endif
}

} // namespace pred
