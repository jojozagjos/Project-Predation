// Contracts, leads, the debrief and the ship's terminal

#include "Game/World/ScreenHousing.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/Primitives.h"

#include <imgui.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace pred
{
namespace
{
// A flat picture facing -z, its top up and its left the viewer's (as MissionProps' screens)
MeshData TerminalQuad(float w, float h)
{
    MeshData mesh;
    const glm::vec3 normal{0.0f, 0.0f, -1.0f};
    mesh.vertices.push_back(MeshVertex{{w * 0.5f, h * 0.5f, 0.0f}, normal, {0.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-w * 0.5f, h * 0.5f, 0.0f}, normal, {1.0f, 0.0f}});
    mesh.vertices.push_back(MeshVertex{{-w * 0.5f, -h * 0.5f, 0.0f}, normal, {1.0f, 1.0f}});
    mesh.vertices.push_back(MeshVertex{{w * 0.5f, -h * 0.5f, 0.0f}, normal, {0.0f, 1.0f}});
    mesh.indices = {0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2};
    return mesh;
}

// How far back from the screen the camera stands to work it
constexpr float kTerminalStandOff = 1.15f;

// The terminal's own frame, its screen's face along -z
glm::quat TerminalTurn(const CinePose& at)
{
    return at.rotation * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
}

} // namespace

// Places, by system, body and area

const LandingRegion* PredationGame::FindArea(uint64_t system, int body, int region)
{
    const StarSystem* found = m_universe.System(system);
    const Body* world = found != nullptr ? found->Find(body) : nullptr;
    return world != nullptr && region >= 0 && region < static_cast<int>(world->regions.size()) ? &world->regions[static_cast<size_t>(region)]
                                                                                                : nullptr;
}

std::string PredationGame::AreaName(uint64_t system, int body, int region)
{
    const LandingRegion* area = FindArea(system, body, region);
    return area != nullptr ? area->designation : std::string("UNKNOWN AREA");
}

bool PredationGame::SeaFloorWorld(uint64_t system, int body)
{
    const StarSystem* found = m_universe.System(system);
    const Body* world = found != nullptr ? found->Find(body) : nullptr;
    return world != nullptr && world->biome == "oceanic";
}

std::string PredationGame::WorldName(uint64_t system, int body)
{
    const StarSystem* found = m_universe.System(system);
    const Body* world = found != nullptr ? found->Find(body) : nullptr;
    if (world == nullptr)
    {
        return std::string();
    }
    if (world->kind == BodyKind::Station)
    {
        // By which planet, or only which star
        const Body* planet = found->Find(world->parent);
        return planet == nullptr ? found->name : system == m_campaign.system ? planet->name : planet->name + ", " + found->name;
    }
    return system == m_campaign.system ? world->name : world->name + ", " + found->name;
}

std::string PredationGame::MissionTemplateOf(const LandingRegion& region, bool submerged)
{
    const SitePlan::SiteKind kind = SiteKindOf(region);
    if (kind == SitePlan::SiteKind::Wreck && submerged)
    {
        return std::string();
    }
    return Objectives::TemplateFor(MissionPlan::KindFor(SiteSeedOf(region), submerged));
}

const CampaignState::Contract* PredationGame::ContractAt(uint64_t system, int body, int region) const
{
    for (const CampaignState::Contract& contract : m_campaign.contracts)
    {
        if (contract.system == system && contract.body == body && contract.region == region && !contract.Closed())
        {
            return &contract;
        }
    }
    return nullptr;
}

const CampaignState::LogEntry* PredationGame::LeadAt(uint64_t system, int body, int region) const
{
    const std::string key = CampaignState::RegionKey(system, body, region);
    const auto visited = m_campaign.regionChanges.find(key);
    if (visited != m_campaign.regionChanges.end() && visited->second.is_object() && visited->second.value("visited", false))
    {
        return nullptr;
    }
    for (const CampaignState::LogEntry& entry : m_campaign.log)
    {
        if (entry.kind == "lead" && entry.subject == key)
        {
            return &entry;
        }
    }
    return nullptr;
}

// Offering them

void PredationGame::LoadContractRules()
{
    const std::filesystem::path file = Paths::AssetsRoot() / "Data" / "contracts.json";
    std::string error;
    if (!m_contractRules.LoadFromFile(file, &error))
    {
        m_contractRules = Contracts::Rules::Default();
        PRED_LOG_WARN(Gameplay, "Contracts: {} -- none set, the rewards built in", error);
    }
    m_app->GetFileWatcher().Watch(file, [this](const std::filesystem::path& path)
                                  {
                                      std::string why;
                                      if (!m_contractRules.LoadFromFile(path, &why))
                                      {
                                          PRED_LOG_WARN(Gameplay, "Contracts: {}", why);
                                      }
                                  });
}

float PredationGame::ContractDice()
{
    // The host's own throw for what to offer
    m_contractDice = m_contractDice * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<float>(m_contractDice >> 40) / static_cast<float>(1ull << 24);
}

bool PredationGame::PickArea(uint64_t& system, int& body, int& region, bool forLead)
{
    // Somewhere there is work
    struct Candidate
    {
        uint64_t system;
        int body;
        int region;
        float weight;
    };
    std::vector<Candidate> candidates;
    std::vector<uint64_t> systems{m_campaign.system};
    if (DriveTier() >= 1)
    {
        for (const SystemId& id : m_universe.Near(Travel::GalaxyPosition(m_campaign, m_universe), Travel::CrossingRange(DriveTier())))
        {
            if (id.Packed() != m_campaign.system)
            {
                systems.push_back(id.Packed());
            }
        }
    }
    for (const uint64_t id : systems)
    {
        const StarSystem* at = m_universe.System(id);
        if (at == nullptr)
        {
            continue;
        }
        const size_t first = candidates.size();
        for (const Body& world : at->bodies)
        {
            for (int r = 0; r < static_cast<int>(world.regions.size()); ++r)
            {
                if (!RegionLandable(world, r))
                {
                    continue;
                }
                const LandingRegion& area = world.regions[static_cast<size_t>(r)];
                const std::string key = CampaignState::RegionKey(id, world.index, r);
                const auto changes = m_campaign.regionChanges.find(key);
                const bool visited = changes != m_campaign.regionChanges.end() && changes->second.is_object() && changes->second.value("visited", false);
                const std::string kind = MissionTemplateOf(area, world.biome == "oceanic");
                if (RegionIsPort(world, r) || kind.empty() || visited || ContractAt(id, world.index, r) != nullptr ||
                    (forLead && LeadAt(id, world.index, r) != nullptr) ||
                    (id == m_campaign.system && world.index == m_campaign.body && r == m_campaign.travel.region))
                {
                    continue;
                }
                const bool waiting = std::any_of(m_campaign.contracts.begin(), m_campaign.contracts.end(), [&](const CampaignState::Contract& contract)
                                                 { return contract.status == CampaignState::Contract::Status::Offered && contract.kind == kind; });
                candidates.push_back({id, world.index, r, waiting ? 0.3f : 1.0f});
            }
        }
        float all = 0.0f;
        for (size_t i = first; i < candidates.size(); ++i)
        {
            all += candidates[i].weight;
        }
        const float away = glm::distance(Travel::GalaxyPosition(m_campaign, m_universe), m_universe.SystemPosition(SystemId::Unpack(id)));
        // One in four or so where she is, the rest from every star she can reach, the far ones a little rarer
        const float share = id == m_campaign.system ? 1.0f : 3.0f / static_cast<float>(systems.size() - 1) / (1.0f + away / 40.0f);
        for (size_t i = first; i < candidates.size(); ++i)
        {
            candidates[i].weight *= share / std::max(all, 0.001f);
        }
    }
    if (candidates.empty())
    {
        return false;
    }
    float total = 0.0f;
    for (const Candidate& candidate : candidates)
    {
        total += candidate.weight;
    }
    float drawn = ContractDice() * total;
    size_t chosen = 0;
    while (chosen + 1 < candidates.size() && drawn >= candidates[chosen].weight)
    {
        drawn -= candidates[chosen].weight;
        ++chosen;
    }
    system = candidates[chosen].system;
    body = candidates[chosen].body;
    region = candidates[chosen].region;
    return true;
}

bool PredationGame::TermKept(const std::string& term) const
{
    return term == "quick" ? m_downFor <= m_contractRules.quickSeconds : term == "quiet" ? !m_downShot : term == "unhurt" ? !m_downHurt : false;
}

std::string PredationGame::PayName(const std::string& thing) const
{
    const std::string key = thing.substr(std::min(thing.find(':') + 1, thing.size()));
    if (const ArmouryRules::Module* module = m_armouryRules.FindModule(key); module != nullptr && thing.rfind("module:", 0) == 0)
    {
        return module->name + " module";
    }
    const ArmouryRules::Part* part = m_armouryRules.FindPart(key);
    return part != nullptr ? part->name : key;
}

std::string PredationGame::PayText(const CampaignState::Contract& contract) const
{
    const std::string credits = contract.reward > 0 ? std::to_string(contract.reward) + " credits" : std::string();
    const std::string thing = contract.thing.empty() ? std::string() : PayName(contract.thing);
    return credits.empty() ? thing : thing.empty() ? credits : credits + ", " + thing;
}

void PredationGame::OfferContract(uint64_t system, int body, int region, int set, const Contracts::Terms& terms, const std::string& after)
{
    const LandingRegion* area = FindArea(system, body, region);
    if (area == nullptr)
    {
        return;
    }
    const std::string kind = MissionTemplateOf(*area, SeaFloorWorld(system, body));
    CampaignState::Contract& contract = Contracts::Offer(m_campaign, system, body, region, kind, terms.reward, set);
    contract.thing = terms.thing;
    contract.bonus = terms.bonus;
    contract.bonusPay = terms.bonusPay;
    contract.until = terms.stands > 0.0 ? m_campaign.clock + terms.stands : 0.0;
    contract.after = after;
    CampaignState::LogEntry& entry = m_campaign.AddLog("contract", CampaignState::RegionKey(system, body, region), area->designation,
                                                       "Offered: " + m_contractRules.Wanted(kind) + " " + WorldName(system, body) + ". Pays " +
                                                           std::to_string(contract.reward) + " credits.");
    entry.time = m_campaign.clock;
    PRED_LOG_INFO(Gameplay, "Contract {} offered: {} on {}, {} credits", contract.id, area->designation, WorldName(system, body), contract.reward);
    CampaignChanged();
    AnnounceContract();
}

void PredationGame::AnnounceContract()
{
    // Heard aboard
    if (m_screen == Screen::Playing && m_map == MapChoice::Ship)
    {
        Say("transmission");
        Say("contract", 1.4f);
    }
}

void PredationGame::UpdateContracts(float dt)
{
    (void)dt;
    if (!m_campaignOpen || !IsAuthority())
    {
        return;
    }
    // Offers nobody took up are taken down, and those long over forgotten
    if (Contracts::Clear(m_campaign))
    {
        m_terminalDirty = true;
        CampaignChanged();
    }
    // One for a place there is not any more
    if (std::erase_if(m_campaign.contracts, [this](const CampaignState::Contract& contract)
                      {
                          const StarSystem* system = contract.Closed() ? nullptr : m_universe.System(contract.system);
                          const Body* world = system != nullptr ? system->Find(contract.body) : nullptr;
                          return system != nullptr && (world == nullptr || contract.region >= static_cast<int>(world->regions.size()));
                      }) > 0)
    {
        m_terminalDirty = true;
        CampaignChanged();
    }
    // The set ones, one at a time
    const auto setWaiting = [&]
    {
        const int next = m_campaign.setContractsDone;
        return std::any_of(m_campaign.contracts.begin(), m_campaign.contracts.end(), [next](const CampaignState::Contract& contract)
                           { return contract.set == next && !contract.Closed(); });
    };
    if (!Contracts::SetsDone(m_campaign, m_contractRules) && !setWaiting())
    {
        const int next = m_campaign.setContractsDone;
        const StarSystem* home = m_universe.System(m_universe.Home());
        const Contracts::Rules::Set& wanted = m_contractRules.set[static_cast<size_t>(next)];
        for (const Body& world : home != nullptr ? home->bodies : std::vector<Body>{})
        {
            for (int r = 0; r < static_cast<int>(world.regions.size()); ++r)
            {
                if (world.regions[static_cast<size_t>(r)].designation == wanted.area)
                {
                    Contracts::Terms terms;
                    terms.reward = wanted.reward;
                    OfferContract(home->id.Packed(), world.index, r, next, terms);
                    return;
                }
            }
        }
        // Not there: passed over
        PRED_LOG_WARN(Gameplay, "Contracts: the set one '{}' is not in the home system -- passed over", wanted.area);
        m_campaign.setContractsDone = next + 1;
        CampaignChanged();
        return;
    }
    if (!Contracts::BoardOpen(m_campaign, m_contractRules))
    {
        return;
    }
    // The others
    const bool opening = m_campaign.nextOfferAt <= 0.0;
    if (!opening && m_campaign.clock < m_campaign.nextOfferAt)
    {
        return;
    }
    m_campaign.nextOfferAt = m_campaign.clock + static_cast<double>(m_contractRules.offerEvery[0] +
                                                                    (m_contractRules.offerEvery[1] - m_contractRules.offerEvery[0]) * ContractDice());
    for (int i = 0; i < (opening ? m_contractRules.maxOffered : 1); ++i)
    {
        uint64_t system = 0;
        int body = -1;
        int region = -1;
        if (Contracts::Offered(m_campaign) >= m_contractRules.maxOffered || !PickArea(system, body, region, false))
        {
            break;
        }
        const LandingRegion* area = FindArea(system, body, region);
        const float fromHome = glm::distance(m_universe.SystemPosition(SystemId::Unpack(system)), m_universe.SystemPosition(m_universe.Home()));
        const StarSystem* in = m_universe.System(system);
        const int risk = in != nullptr ? RegionRisk(*in, body, region) : 1;
        OfferContract(system, body, region, -1,
                      Contracts::Draw(m_contractRules, [this] { return ContractDice(); }, MissionTemplateOf(*area, SeaFloorWorld(system, body)), fromHome, risk,
                                      Armoury::Wants(m_campaign, m_armouryRules), false));
    }
    CampaignChanged();
}

// When the shuttle has gone

void PredationGame::RecordExpedition()
{
    if (!m_campaignOpen || !IsAuthority() || m_campaign.travel.region < 0 || m_campaign.body < 0)
    {
        return;
    }
    const uint64_t system = m_campaign.system;
    const int body = m_campaign.body;
    const int region = m_campaign.travel.region;
    const LandingRegion* area = FindArea(system, body, region);
    if (area == nullptr)
    {
        return;
    }
    const std::string key = CampaignState::RegionKey(system, body, region);
    nlohmann::json& changes = m_campaign.regionChanges[key];
    if (!changes.is_object())
    {
        changes = nlohmann::json::object();
    }
    changes["visited"] = true;

    CampaignState::Debrief debrief;
    debrief.any = true;
    debrief.system = system;
    debrief.body = body;
    debrief.region = region;
    debrief.kind = Objectives::TemplateFor(m_missionPlan.kind);
    debrief.success = m_mission.recovered;
    debrief.crew = static_cast<uint8_t>(1u << LocalPlayerId());
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        debrief.crew = static_cast<uint8_t>(debrief.crew | (1u << remote.id));
    }
    debrief.aboard = m_mission.aboard;
    debrief.time = m_campaign.clock;

    const Objectives::Template* kind = m_objectiveLibrary.Find(debrief.kind);
    const std::string result = kind != nullptr ? (debrief.success ? kind->done : kind->failed) : (debrief.success ? "COMPLETE" : "NOT COMPLETED");
    const bool job = ContractAt(system, body, region) != nullptr || debrief.success;
    const int crew = std::popcount(static_cast<unsigned>(debrief.crew));
    const int back = std::popcount(static_cast<unsigned>(debrief.aboard & debrief.crew));
    CampaignState::LogEntry& report = m_campaign.AddLog("expedition", key, area->designation,
                                                        result + ". " + std::to_string(back) + " of " + std::to_string(crew) + " back aboard.");
    report.time = m_campaign.clock;
    debrief.entries.push_back(report.id);
    // What was done there, step by step, as the objective had it
    {
        Objectives::Update(m_objectives, m_mission, m_missionFoundNoPower);
        std::string done;
        for (const Objectives::Step& step : m_objectives.steps)
        {
            if (step.done && step.def != nullptr && step.def->kind != Objectives::Kind::Carry)
            {
                std::string line = step.def->text;
                const size_t stop = line.find_first_of(".:");
                line = line.substr(0, stop);
                done += (done.empty() ? "" : "; ") + line;
            }
        }
        if (!done.empty())
        {
            CampaignState::LogEntry& work = m_campaign.AddLog("expedition", key, area->designation, "Done: " + done + ".");
            work.time = m_campaign.clock;
            debrief.entries.push_back(work.id);
        }
    }

    // The optional find brought back
    if (m_mission.extra && m_contractRules.extraReward > 0)
    {
        debrief.extra = m_contractRules.extraReward;
        m_campaign.credits += debrief.extra;
        CampaignState::LogEntry& records = m_campaign.AddLog("contract", key, area->designation,
                                                             "Records drive recovered. Paid " + std::to_string(debrief.extra) + " credits.");
        records.time = m_campaign.clock;
        debrief.entries.push_back(records.id);
        PRED_LOG_INFO(Gameplay, "The records drive came back: {} credits", debrief.extra);
    }
    // A survey's markers packed up and brought back aboard
    if (m_missionPlan.kind == MissionPlan::Kind::Survey && m_contractRules.markerReward > 0)
    {
        debrief.kitBack = CountAboard(m_markerItem, m_mission.aboard);
        debrief.kit = m_contractRules.markerReward * debrief.kitBack;
        if (debrief.kit > 0)
        {
            m_campaign.credits += debrief.kit;
            CampaignState::LogEntry& kit = m_campaign.AddLog("contract", key, area->designation,
                                                             std::to_string(debrief.kitBack) + " survey markers brought back. Paid " + std::to_string(debrief.kit) + " credits.");
            kit.time = m_campaign.clock;
            debrief.entries.push_back(kit.id);
        }
        PRED_LOG_INFO(Gameplay, "Survey markers brought back: {} ({} credits)", debrief.kitBack, debrief.kit);
    }
    if (debrief.success)
    {
        changes["done"] = true;
        const int setsBefore = m_campaign.setContractsDone;
        const CampaignState::Contract* open = ContractAt(system, body, region);
        const bool kept = open != nullptr && TermKept(open->bonus) && (open->bonus != "unhurt" || back == crew);
        if (const CampaignState::Contract* contract = Contracts::Complete(m_campaign, system, body, region, kept))
        {
            debrief.term = contract->bonus;
            debrief.bonus = kept ? contract->bonusPay : 0;
            debrief.thing = contract->thing;
            debrief.paid = contract->reward + debrief.bonus;
            debrief.contract = contract->id;
            // A Gun Room aboard
            if (ShipLevel("armoury") > 0)
            {
                std::map<std::string, int>& stock = Stock();
                stock["medkit"] += 1;
                stock["battery"] += 2;
                stock["ammo:sidearm"] += 24;
                stock["ammo:carbine"] += 30;
            }
            const std::string what = contract->thing.empty() ? std::string() : " " + PayName(contract->thing) + " delivered.";
            CampaignState::LogEntry& paid = m_campaign.AddLog("contract", key, area->designation,
                                                              "Done. Paid " + std::to_string(debrief.paid) + " credits." + what);
            paid.time = m_campaign.clock;
            debrief.entries.push_back(paid.id);
            PRED_LOG_INFO(Gameplay, "Contract {} done: {} credits{}{}", contract->id, debrief.paid, kept ? ", its term kept" : "",
                          contract->thing.empty() ? std::string() : ", and " + contract->thing);
        }
        // A lead now and then
        const bool lastSet = setsBefore < static_cast<int>(m_contractRules.set.size()) &&
                             m_campaign.setContractsDone >= static_cast<int>(m_contractRules.set.size());
        uint64_t leadSystem = 0;
        int leadBody = -1;
        int leadRegion = -1;
        if ((lastSet || ContractDice() < m_contractRules.leadChance) && PickArea(leadSystem, leadBody, leadRegion, true))
        {
            const std::string place = AreaName(leadSystem, leadBody, leadRegion);
            CampaignState::LogEntry& lead = m_campaign.AddLog("lead", CampaignState::RegionKey(leadSystem, leadBody, leadRegion), place,
                                                              m_contractRules.LeadNote(debrief.kind, place, WorldName(leadSystem, leadBody)));
            lead.time = m_campaign.clock;
            lead.important = true;
            lead.links.push_back(report.id);
            debrief.entries.push_back(lead.id);
            PRED_LOG_INFO(Gameplay, "A lead: {} on {}", place, WorldName(leadSystem, leadBody));
            // Found out about, there is money in it
            if (Contracts::BoardOpen(m_campaign, m_contractRules))
            {
                const StarSystem* in = m_universe.System(leadSystem);
                const LandingRegion* there = FindArea(leadSystem, leadBody, leadRegion);
                const float fromHome = glm::distance(m_universe.SystemPosition(SystemId::Unpack(leadSystem)), m_universe.SystemPosition(m_universe.Home()));
                OfferContract(leadSystem, leadBody, leadRegion, -1,
                              Contracts::Draw(m_contractRules, [this] { return ContractDice(); }, MissionTemplateOf(*there, SeaFloorWorld(leadSystem, leadBody)), fromHome,
                                              in != nullptr ? RegionRisk(*in, leadBody, leadRegion) : 1, Armoury::Wants(m_campaign, m_armouryRules), true),
                              area->designation);
            }
        }
    }
    // Everybody lost down there
    else if (const CampaignState::Contract* contract = back == 0 && !ShipMap::Kind().rescue ? Contracts::Fail(m_campaign, system, body, region) : nullptr)
    {
        debrief.contract = contract->id;
        CampaignState::LogEntry& failed = m_campaign.AddLog("contract", key, area->designation, "Failed. Not paid.");
        failed.time = m_campaign.clock;
        debrief.entries.push_back(failed.id);
        PRED_LOG_INFO(Gameplay, "Contract {} failed", contract->id);
    }
    if (back == 0)
    {
        ChargeWipe(debrief, area->designation, key);
    }
    else
    {
        StowSalvage(key);
    }
    m_campaign.debrief = debrief;
    if (job)
    {
        m_campaign.history.push_back({m_campaign.clock, area->designation, WorldName(system, body), kind != nullptr ? kind->name : std::string(), debrief.success, crew, back,
                                      debrief.paid + debrief.extra + debrief.kit});
    }
    // The terminal opens on it, for whoever looks next
    m_terminalView = {ShipTerminal::Page::Debrief, 0, 0};
    BroadcastTerminal();
    m_terminalDirty = true;
    CampaignChanged();
}

// The terminal

void PredationGame::BuildShipTerminal()
{
    MeshLibrary& meshes = m_app->GetMeshes();
    const CinePose at = m_ship.OpsTerminal();
    using Page = ShipTerminal::Page;
    m_shipTerminal.SetPages({Page::Contracts, Page::Leads, Page::Debrief, Page::Cargo, Page::Ship, Page::Fitting, Page::Record}, "SHIP TERMINAL");
    if (!m_terminalTexture.IsValid())
    {
        m_terminalTexture = m_app->GetTextures().CreateDynamic(ShipTerminal::kWide, ShipTerminal::kHigh, "ship_terminal");
    }
    // The screen standing off the wall, in its housing
    Transform screen;
    screen.rotation = TerminalTurn(at);
    screen.position = at.position + TerminalTurn(at) * glm::vec3(0.0f, 0.0f, -0.027f);
    Transform housing = screen;
    housing.rotation = at.rotation; // The housing faces +z
    m_terminalFrame = AddScreenHousing(m_scene, meshes, housing, {ShipMap::kTerminalWide, ShipMap::kTerminalHigh},
                                       ScreenHousingStyle{0.05f, 0.07f, 0.04f, true});
    Material picture = Material::Diffuse(glm::vec3(1.0f), 0.35f);
    picture.baseColorTexture = m_terminalTexture;
    picture.emissive = glm::vec3(1.1f);
    picture.emissiveTextured = true;
    MakeScreenGlass(picture);
    m_terminalScreen = m_scene.CreateMeshEntity("ship_terminal_screen", screen,
                                                meshes.Upload(TerminalQuad(ShipMap::kTerminalWide, ShipMap::kTerminalHigh), "ship_terminal_screen"), picture);
    if (MeshRenderer* renderer = m_scene.GetMeshRenderer(m_terminalScreen))
    {
        renderer->castsShadow = false;
    }
    Interactable interactable;
    interactable.entity = m_terminalScreen;
    interactable.kind = InteractionKind::Device;
    interactable.payload = static_cast<int>(MissionProps::Device::ShipTerminal);
    interactable.verb = "Use";
    interactable.name = "terminal";
    interactable.focusOffset = glm::vec3(0.0f, -0.25f, 0.0f);
    interactable.range = 2.6f;
    m_interactions.Register(interactable);
    m_terminalDirty = true;
}

bool PredationGame::TerminalPose(glm::vec3& eye, glm::vec3& target) const
{
    if (!m_terminalScreen.IsValid())
    {
        return false;
    }
    const CinePose at = m_ship.OpsTerminal();
    target = at.position;
    eye = at.position + TerminalTurn(at) * glm::vec3(0.0f, 0.0f, -kTerminalStandOff);
    return true;
}

std::pair<std::string, std::string> PredationGame::Journey(uint64_t system, int body)
{
    const Travel::Drive drive{DriveTier(), Travel::Pace(m_campaign)};
    const auto time = [](float seconds)
    {
        const int minutes = std::max(static_cast<int>(std::lround(seconds / 60.0f)), 1);
        return std::to_string(minutes) + (minutes == 1 ? " MINUTE" : " MINUTES");
    };
    const StarSystem* to = m_universe.System(SystemId::Unpack(system));
    if (to == nullptr || body < 0 || body >= static_cast<int>(to->bodies.size()))
    {
        return {"UNKNOWN", "UNKNOWN"};
    }
    char far[48];
    if (system == m_campaign.system && !m_campaign.travel.interstellar)
    {
        if (!m_campaign.travel.underway && body == m_campaign.body)
        {
            return {"HERE", "NONE"};
        }
        const float away = glm::distance(Travel::ShipPosition(m_campaign, *to), to->Position(body, m_campaign.clock));
        std::snprintf(far, sizeof(far), "%.2f AU", away);
        return {far, time(Travel::Seconds(away, drive))};
    }
    const float away = glm::distance(Travel::GalaxyPosition(m_campaign, m_universe), m_universe.SystemPosition(SystemId::Unpack(system)));
    std::snprintf(far, sizeof(far), "%.1f LIGHT YEARS", away);
    if (away > Travel::CrossingRange(drive.tier))
    {
        return {far, "OUT OF RANGE"};
    }
    const Body& at = to->bodies[static_cast<size_t>(body)];
    return {far, time(Travel::InterstellarSeconds(away, drive) + Travel::Seconds(at.parent >= 0 ? to->bodies[static_cast<size_t>(at.parent)].orbit : at.orbit, drive))};
}

ShipTerminal::Words PredationGame::TerminalWords()
{
    ShipTerminal::Words words;
    words.area = [this](uint64_t system, int body, int region) { return AreaName(system, body, region); };
    words.world = [this](uint64_t system, int body) { return WorldName(system, body); };
    words.atOnce = Contracts::AtOnce(m_campaign, m_contractRules);
    words.wanted = [this](const std::string& kind) { return m_contractRules.Wanted(kind); };
    words.risk = [this](uint64_t system, int body, int region)
    {
        const StarSystem* in = m_universe.System(system);
        return in != nullptr ? RegionRisk(*in, body, region) : 1;
    };
    words.facts = [this](uint64_t system, int body, int region)
    {
        std::vector<std::pair<std::string, std::string>> facts;
        const StarSystem* in = m_universe.System(system);
        const Body* world = in != nullptr ? in->Find(body) : nullptr;
        if (world == nullptr || region < 0 || region >= static_cast<int>(world->regions.size()))
        {
            return facts;
        }
        const bool air = world->air > 0.015f;
        const WeatherDef* weather = air ? m_universeData.Weather(world->weather) : nullptr;
        facts.emplace_back("AIR", air ? "YES" : "NONE");
        facts.emplace_back("TEMPERATURE", std::to_string(static_cast<int>(std::round(RegionTemperature(*world, world->regions[static_cast<size_t>(region)])))) + " C");
        facts.emplace_back("WEATHER", weather != nullptr ? weather->name : std::string("NONE"));
        return facts;
    };
    words.thingName = [this](const std::string& thing) { return PayName(thing); };
    words.term = [this](const std::string& term)
    {
        const Contracts::Rules::Bonus* bonus = m_contractRules.FindBonus(term);
        return bonus != nullptr ? bonus->says : term;
    };
    words.result = [this](const std::string& kind, bool success)
    {
        const Objectives::Template* found = m_objectiveLibrary.Find(kind);
        return found != nullptr ? (success ? found->done : found->failed) : std::string(success ? "COMPLETE" : "NOT COMPLETED");
    };
    words.player = [this](int id)
    {
        if (id == LocalPlayerId())
        {
            return PlayerName();
        }
        for (const RemotePlayerView& remote : RemotePlayers())
        {
            if (remote.id == id)
            {
                return remote.name;
            }
        }
        return "Crew " + std::to_string(id + 1);
    };
    words.resourceName = [this](const std::string& key)
    {
        const ResourceDef* def = m_resourceRules.Find(key);
        return def != nullptr ? def->name : key;
    };
    words.resourceValue = [this](const std::string& key)
    {
        const ResourceDef* def = m_resourceRules.Find(key);
        return def != nullptr ? def->value : 0;
    };
    words.resourceUse = [this](const std::string& key)
    {
        const ResourceDef* def = m_resourceRules.Find(key);
        return def != nullptr ? def->use : std::string();
    };
    words.foundOn = [this](const std::string& key)
    {
        const ResourceDef* def = m_resourceRules.Find(key);
        return def != nullptr ? FoundOn(*def) : std::string();
    };
    words.stockName = [this](const std::string& key) { return StockName(key); };
    words.stockBlurb = [this](const std::string& key)
    {
        const ItemDefinition* item = m_items.Find(key.rfind("part:", 0) == 0 ? key.substr(5) : key);
        return item != nullptr ? item->blurb : std::string();
    };
    words.picture = [this](const std::string& what) { return ScreenPicture(what); };
    words.journey = [this](uint64_t system, int body) { return Journey(system, body); };
    words.seconds = static_cast<float>(std::fmod(m_campaign.clock, 3600.0));
    words.slots = ShipMap::SlotPlaces();
    words.outpost = OutpostHere();
    Stock();
    return words;
}

void PredationGame::UpdateShipTerminal(float dt)
{
    if (!m_terminalScreen.IsValid())
    {
        return;
    }
    if (const Interactable* interactable = m_interactions.Find(m_terminalScreen))
    {
        const bool usable = m_campaignOpen && m_map == MapChoice::Ship && !m_cine.Active();
        if (interactable->enabled != usable)
        {
            m_interactions.SetEnabled(m_terminalScreen, usable);
        }
    }
    // Awake while somebody is at it, showing everybody what they see
    m_terminalRedrawIn -= dt;
    const bool mine = m_device == MissionProps::Device::ShipTerminal;
    const bool used = mine || m_deviceUsers[static_cast<size_t>(MissionProps::Device::ShipTerminal)] != 0;
    if (mine != m_terminalMine || used != m_terminalUsed)
    {
        m_terminalMine = mine;
        m_terminalUsed = used;
        m_terminalDirty = true;
    }
    const int open = m_shipTerminal.RowCount(m_campaign, ShipTerminal::Page::Contracts);
    m_terminalDirty = m_terminalDirty || open != m_terminalOpen;
    const bool near = m_map == MapChoice::Ship && glm::distance(m_renderEye, m_ship.OpsTerminal().position) < 25.0f;
    if (!m_campaignOpen || !near || (!m_terminalDirty && (!used || m_terminalRedrawIn > 0.0f)) || !ScreensTurn())
    {
        return;
    }
    m_terminalDirty = false;
    m_terminalOpen = open;
    ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
    if (used)
    {
        const bool pointing = mine && !m_deviceLeaving;
        m_shipTerminal.Draw(canvas, m_campaign, m_terminalView, TerminalWords(), pointing ? m_terminalHover.x : -1, pointing ? m_terminalHover.y : -1);
        m_terminalRedrawIn = m_shipTerminal.PictureComing() ? 0.0f : m_shipTerminal.Moving() ? 1.0f / 40.0f : 0.3f;
    }
    else
    {
        m_shipTerminal.DrawIdle(canvas, open > 0 ? std::to_string(open) + (open == 1 ? " CONTRACT" : " CONTRACTS") : "");
    }
    m_app->GetTextures().Update(m_terminalTexture, canvas.image);
}

void PredationGame::TerminalPointer(const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel)
{
    // Where the pointer's line meets the screen, as a point on its picture
    const CinePose at = m_ship.OpsTerminal();
    const glm::vec3 out = TerminalTurn(at) * glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 face = at.position + out * 0.028f;
    const float facing = glm::dot(direction, out);
    glm::ivec2 hover{-1, -1};
    if (facing < -1e-4f)
    {
        const float along = glm::dot(face - eye, out) / facing;
        const glm::vec3 local = glm::inverse(TerminalTurn(at)) * (eye + direction * along - face);
        const float u = (ShipMap::kTerminalWide * 0.5f - local.x) / ShipMap::kTerminalWide;
        const float v = (ShipMap::kTerminalHigh * 0.5f - local.y) / ShipMap::kTerminalHigh;
        if (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f)
        {
            hover = {static_cast<int>(u * static_cast<float>(ShipTerminal::kWide)), static_cast<int>(v * static_cast<float>(ShipTerminal::kHigh))};
        }
    }
    if (hover != m_terminalHover)
    {
        m_terminalHover = hover;
        m_terminalDirty = true;
    }
    if (DragScreenBar(m_shipTerminal, hover, clicked))
    {
        if (hover.y >= 0)
        {
            PressTerminal(m_shipTerminal.DragBar(hover.y));
        }
        return;
    }
    if (clicked && hover.x >= 0)
    {
        PressTerminal(m_shipTerminal.Hit(hover.x, hover.y));
    }
    if (std::abs(wheel) > 0.01f)
    {
        PressTerminal(m_shipTerminal.WheelPress(m_campaign, m_terminalView, hover.y, wheel > 0.0f));
    }
}

void PredationGame::PressTerminal(const ShipTerminal::Press& press)
{
    if (press.kind == ShipTerminal::Press::Kind::None)
    {
        return;
    }
    const ShipTerminal::View view = m_shipTerminal.Clamped(m_campaign, PressScreen(m_terminalView, press));
    if (!(view == m_terminalView))
    {
        AskCampaign(CampaignAction::TerminalView, static_cast<int>(view.page) | (view.selected << 4), view.scroll);
    }
}

bool PredationGame::DoTerminalAction(uint8_t player, CampaignAction action, int a, int b)
{
    // The host: the terminal's page for everybody, a contract taken on
    switch (action)
    {
    case CampaignAction::TerminalView:
        m_terminalView = m_shipTerminal.Clamped(m_campaign, {static_cast<ShipTerminal::Page>(a & 0xF), a >> 4, b});
        BroadcastTerminal();
        m_terminalDirty = true;
        return true;

    case CampaignAction::AcceptContract:
    {
        if (!Contracts::Accept(m_campaign, static_cast<uint32_t>(a), m_contractRules))
        {
            return false;
        }
        const CampaignState::Contract* contract = m_campaign.FindContract(static_cast<uint32_t>(a));
        PRED_LOG_INFO(Gameplay, "Player {} took on contract {}", player, a);
        PRED_LOG_INFO(Gameplay, "It pays {} credits{}", contract->reward, contract->thing.empty() ? std::string() : " and " + contract->thing);
        m_terminalDirty = true;
        CampaignChanged();
        return true;
    }

    case CampaignAction::GiveUpContract:
        if (!Contracts::GiveUp(m_campaign, static_cast<uint32_t>(a)))
        {
            return false;
        }
        PRED_LOG_INFO(Gameplay, "Player {} gave up contract {}", player, a);
        m_terminalDirty = true;
        CampaignChanged();
        return true;

    case CampaignAction::SellCargo:
        SellCargo();
        m_terminalDirty = true;
        return true;

    case CampaignAction::BuyGood:
        m_terminalDirty = true;
        return BuyGood(player, a, b);

    case CampaignAction::FitUpgrade:
        m_terminalDirty = true;
        return FitUpgrade(player, a);

    case CampaignAction::BuySuit:
        m_terminalDirty = true;
        return BuySuit(player, a);

    case CampaignAction::BuyGun:
    case CampaignAction::FitGun:
        m_terminalDirty = true;
        return BuyGun(player, a, action == CampaignAction::FitGun);

    case CampaignAction::MakeSupply:
        return MakeSupply(player, a);
    case CampaignAction::TakeShip:
        m_terminalDirty = true;
        return TakeShip(player, a);
    case CampaignAction::BuyModule:
        m_terminalDirty = true;
        return BuyModule(player, a);
    case CampaignAction::PaintShip:
        m_terminalDirty = true;
        return PaintShip(player, a, b);
    case CampaignAction::InstallModule:
        m_terminalDirty = true;
        return InstallModule(player, a, b);
    case CampaignAction::RemoveModule:
        m_terminalDirty = true;
        return RemoveModule(player, a);
    case CampaignAction::StudySample:
        m_terminalDirty = true;
        return StudySample(player, a);

    default: return false;
    }
}

void PredationGame::BroadcastTerminal(int player)
{
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    WorldEventMessage event;
    event.kind = WorldEventKind::Terminal;
    event.other = 0;
    event.index = static_cast<uint8_t>(m_terminalView.page);
    event.item = static_cast<uint16_t>(std::clamp(m_terminalView.selected, 0, 4095));
    event.rounds = static_cast<uint16_t>(std::clamp(m_terminalView.scroll, 0, 4095));
    event.quiet = player >= 0;
    if (player >= 0)
    {
        m_host.SendTo(static_cast<uint8_t>(player), event);
    }
    else
    {
        m_host.Broadcast(event);
    }
}

void PredationGame::BroadcastStand(size_t stand)
{
    if (m_sessionMode != SessionMode::Host || stand >= m_stands.size())
    {
        return;
    }
    const ShipTerminal::View& view = m_stands[stand].view;
    WorldEventMessage event;
    event.kind = WorldEventKind::Terminal;
    event.other = static_cast<uint8_t>(stand + 1);
    event.index = static_cast<uint8_t>(view.page);
    event.item = static_cast<uint16_t>(std::clamp(view.selected, 0, 4095));
    event.rounds = static_cast<uint16_t>(std::clamp(view.scroll, 0, 1023) | (std::clamp(view.count, 1, 63) << 10));
    const std::string& search = m_stands[stand].screen.Search();
    for (size_t i = 0; i < std::min(search.size(), ShipTerminal::kSearchLetters); ++i)
    {
        event.packed[i / 4] |= static_cast<uint32_t>(static_cast<uint8_t>(search[i])) << (i % 4 * 8);
    }
    event.quiet = true;
    m_host.Broadcast(event);
}

void PredationGame::ApplyTerminalEvent(const WorldEventMessage& event)
{
    const ShipTerminal::View view{static_cast<ShipTerminal::Page>(std::min<int>(event.index, static_cast<int>(ShipTerminal::Page::Count) - 1)), event.item, event.other == 0 ? event.rounds : event.rounds & 1023,
                                  event.other == 0 ? 1 : event.rounds >> 10};
    if (event.other == 0)
    {
        m_terminalView = view;
        m_terminalDirty = true;
        return;
    }
    // A stand: not over what this player has only just pressed on it
    const size_t stand = event.other - 1u;
    if (stand < m_stands.size() && (!m_stands[stand].mine || m_orderClock - m_stands[stand].pressedAt > 0.6f))
    {
        std::string search;
        for (size_t i = 0; i < ShipTerminal::kSearchLetters; ++i)
        {
            if (const char letter = static_cast<char>((event.packed[i / 4] >> (i % 4 * 8)) & 0xFFu); letter != 0)
            {
                search.push_back(letter);
            }
        }
        m_stands[stand].screen.SetSearch(search, false);
        m_stands[stand].view = view;
        m_stands[stand].dirty = true;
    }
}

// The shuttle's screen

void PredationGame::CarryInShuttles()
{
    // What lies in a shuttle stays where it stands; only drawn where it is flying
    for (int i = 0; i < 2; ++i)
    {
        const VehicleProp& shuttle = i == 0 ? m_ship.Shuttle() : m_facility.Shuttle();
        const CinePose& home = shuttle.Home();
        const CinePose& now = shuttle.Shown();
        const bool away = shuttle.Built() && (shuttle.Hidden() || glm::distance(home.position, now.position) > 1.0e-3f || std::abs(glm::dot(home.rotation, now.rotation)) < 0.999999f);
        bool& was = m_shuttleAway[static_cast<size_t>(i)];
        if (!away && !was)
        {
            continue;
        }
        was = away;
        if (!shuttle.Built())
        {
            continue;
        }
        const glm::mat4 moved = glm::translate(glm::mat4(1.0f), now.position) * glm::mat4_cast(now.rotation * glm::inverse(home.rotation)) *
                                glm::translate(glm::mat4(1.0f), -home.position);
        for (const WorldObjects::Pickup& pickup : m_world.Pickups())
        {
            if (!pickup.alive || !pickup.body.IsValid())
            {
                continue;
            }
            const Transform body = m_app->GetPhysics().GetTransform(pickup.body);
            if (!shuttle.WithinHome(body.position, 0.0f))
            {
                continue;
            }
            const glm::mat4 lying = moved * glm::translate(glm::mat4(1.0f), body.position) * glm::mat4_cast(body.rotation);
            for (size_t part = 0; part < pickup.parts.size() && part < pickup.partRest.size(); ++part)
            {
                const glm::mat4 world = lying * pickup.partRest[part];
                if (Transform* transform = m_scene.GetTransform(pickup.parts[part]))
                {
                    transform->position = glm::vec3(world[3]);
                    transform->rotation = glm::quat_cast(glm::mat3(world));
                }
                if (MeshRenderer* renderer = m_scene.GetMeshRenderer(pickup.parts[part]))
                {
                    renderer->visible = !shuttle.Hidden();
                }
            }
        }
        if (i == 1)
        {
            m_missionProps.CarryCrate(m_scene, now, shuttle.Hidden());
            const auto ride = [&](SupportDrone& drone)
            {
                if (away && drone.Active() && shuttle.WithinHome(drone.Position(), 0.0f))
                {
                    drone.Ride(m_scene, moved);
                }
            };
            ride(m_supportDrone);
            for (auto& [owner, drone] : m_remoteDrones)
            {
                ride(drone);
            }
        }
    }
}

void PredationGame::UpdateShuttleScreens(float dt)
{
    constexpr int kWide = 512;
    constexpr int kHigh = 232;
    constexpr float kScreenWide = 0.92f;
    constexpr float kScreenHigh = kScreenWide * static_cast<float>(kHigh) / static_cast<float>(kWide);
    if (!m_shuttleScreenTexture.IsValid())
    {
        m_shuttleScreenTexture = m_app->GetTextures().CreateDynamic(kWide, kHigh, "shuttle_site_screen");
    }
    // In the bezel on each shuttle's dash, facing the seats
    bool near = false;
    for (int i = 0; i < 2; ++i)
    {
        const VehicleProp& shuttle = i == 0 ? m_ship.Shuttle() : m_facility.Shuttle();
        const Entity console = shuttle.Part("dash_top");
        const Transform* at = console.IsValid() ? m_scene.GetTransform(console) : nullptr;
        Entity& screen = m_shuttleScreens[i];
        if (at == nullptr)
        {
            if (MeshRenderer* renderer = screen.IsValid() ? m_scene.GetMeshRenderer(screen) : nullptr)
            {
                renderer->visible = false;
            }
            continue;
        }
        if (!screen.IsValid() || m_scene.GetTransform(screen) == nullptr)
        {
            Material picture = Material::Diffuse(glm::vec3(1.0f), 0.35f);
            picture.baseColorTexture = m_shuttleScreenTexture;
            picture.emissive = glm::vec3(1.05f);
            picture.emissiveTextured = true;
            MakeScreenGlass(picture);
            screen = m_scene.CreateMeshEntity("shuttle_site_screen", Transform{}, m_app->GetMeshes().Upload(TerminalQuad(kScreenWide, kScreenHigh), "shuttle_site_screen"),
                                              picture);
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(screen))
            {
                renderer->castsShadow = false;
            }
        }
        if (Transform* placed = m_scene.GetTransform(screen))
        {
            placed->rotation = at->rotation * glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
            // Further off its top the higher up
            placed->position = at->position + at->rotation * glm::vec3(0.0f, 0.044f + std::min(std::abs(at->position.y) * 4.0e-7f, 0.02f), -0.08f);
        }
        if (MeshRenderer* renderer = m_scene.GetMeshRenderer(screen))
        {
            renderer->visible = true;
        }
        near = near || glm::distance(m_renderEye, at->position) < 30.0f;
    }
    m_shuttleScreenIn -= dt;
    if (!near || m_shuttleScreenIn > 0.0f)
    {
        return;
    }
    m_shuttleScreenIn = 0.5f;

    // What it shows
    ScreenCanvas canvas(kWide, kHigh);
    const Rgb back{6, 12, 16};
    const Rgb ink{214, 226, 232};
    const Rgb dim{104, 124, 134};
    const Rgb amber{255, 176, 64};
    const Rgb good{110, 220, 150};
    const Rgb bad{255, 96, 72};
    const Rgb line{36, 60, 72};
    canvas.Clear(back);
    canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 22.0f, {16, 30, 38});
    canvas.Text(10, 4, "SHUTTLE FLIGHT DECK", ink, 2);
    constexpr int kSplit = 312;
    canvas.Line(static_cast<float>(kSplit - 8), 30.0f, static_cast<float>(kSplit - 8), static_cast<float>(kHigh - 8), line);
    const auto up = [](std::string text)
    {
        std::string out;
        for (const char c : text)
        {
            const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (Glyph(u) != nullptr || u == ' ')
            {
                out.push_back(u);
            }
        }
        return out;
    };
    // Words wrapped to a width in letters, down from y while there is room
    const auto wrapped = [&](std::string rest, int x, int& y, size_t letters, Rgb colour)
    {
        while (!rest.empty() && y < kHigh - 9)
        {
            size_t cut = rest.size() <= letters ? rest.size() : rest.rfind(' ', letters);
            cut = cut == std::string::npos || cut == 0 ? std::min(letters, rest.size()) : cut;
            canvas.Text(x, y, rest.substr(0, cut).c_str(), colour, 1);
            rest = cut < rest.size() ? rest.substr(cut + 1) : std::string();
            y += 10;
        }
    };

    const bool going = m_facility.Built() && (m_map == MapChoice::Facility || m_shipReady || m_shipOrbiting != 0);
    canvas.Text(10, 32, "DESTINATION", dim, 1);
    if (!going)
    {
        canvas.Text(10, 44, "NONE SET", dim, 2);
    }
    else
    {
        const SiteStats stats = SiteStatsNow();
        canvas.Text(10, 44, up(stats.site).substr(0, 24).c_str(), amber, 2);
        canvas.Line(10.0f, 64.0f, static_cast<float>(kSplit - 18), 64.0f, line);
        int y = 72;
        for (const std::string& row : {stats.localTime, stats.temperature, stats.wind, stats.visibility})
        {
            if (row.empty())
            {
                continue;
            }
            canvas.Text(10, y, up(row).substr(0, 24).c_str(), ink, 2);
            y += 18;
        }
        y += 6;
        for (const std::string& brief : LandingBrief())
        {
            wrapped(up(brief), 10, y, 48, amber);
        }
    }

    // The right: this shuttle
    const int which = m_map == MapChoice::Facility ? 1 : 0;
    const ShuttleDoors& doors = m_shuttleDoors[static_cast<size_t>(which)];
    const VehicleProp& here = DoorShuttle(which);
    int ry = 32;
    const auto row = [&](const char* label, const std::string& value, Rgb colour)
    {
        canvas.Text(kSplit, ry, label, dim, 1);
        canvas.Text(kSplit, ry + 10, value.substr(0, 16).c_str(), colour, 2);
        ry += 58;
    };
    const bool moving = doors.at != doors.was;
    row("RAMP", doors.at <= 0.0f ? "OPEN" : doors.at >= Shuttle::kRampShut ? "SHUT" : moving ? "MOVING" : "PART OPEN",
        doors.at >= Shuttle::kRampShut ? good : amber);
    // The crew: seated, aboard the ship
    int everybody = m_player.State().alive ? 1 : 0;
    int counted = m_player.State().alive && (Seated(LocalPlayerId()) || (which == 1 && here.Aboard(m_player.State().position))) ? 1 : 0;
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        everybody += remote.alive ? 1 : 0;
        counted += remote.alive && (Seated(remote.id) || (which == 1 && here.Aboard(PlayerPosition(remote.id)))) ? 1 : 0;
    }
    row(which == 0 ? "CREW SEATED" : "CREW ABOARD", std::to_string(counted) + " OF " + std::to_string(everybody), counted == everybody ? good : amber);
    const std::string flight = m_cine.Active() ? m_cine.Playing().name : std::string();
    if (flight.starts_with("ship_launch") || flight.starts_with("surface_") || flight.starts_with("ship_docking"))
    {
        const bool alongside = flight == "surface_insertion_hull" && m_facility.Plan().hull.ship != nullptr;
        row("FLIGHT", alongside ? "ALONGSIDE"
                      : flight.starts_with("ship_docking") || flight == "surface_insertion_hull" ? "DOCKING"
                      : flight.starts_with("surface_extraction") ? (flight.ends_with("_hull") ? "LEAVING" : "CLIMBING")
                      : which == 0 && m_cine.Time() < 12.0f      ? "LAUNCHING"
                      : flight.ends_with("_hull")                ? "CROSSING"
                                                                 : "DESCENDING", good);
    }
    else if (which == 1)
    {
        row("DEPARTURE", m_mission.Launching() ? "T-" + std::to_string(static_cast<int>(std::ceil(m_mission.launchIn))) + " S"
                         : !ShuttleShut(1)      ? "RAMP OPEN"
                                                : "READY",
            m_mission.Launching() ? amber : ShuttleShut(1) ? good : bad);
    }
    else
    {
        row("LAUNCH", !going                                       ? "NO COURSE"
                      : Travel::SecondsToOver(m_campaign) > 0.0f   ? "IN TRANSIT"
                      : !ShuttleShut(0)                            ? "RAMP OPEN"
                      : counted < everybody                        ? "CREW STANDING"
                      : !m_launchAsked                             ? "STANDING BY"
                      : m_ship.BayPressure() < 1.0f                ? "BAY EMPTYING"
                                                                   : "READY",
            ReadyToLaunch() ? good : amber);
    }
    canvas.Lines();
    m_app->GetTextures().Update(m_shuttleScreenTexture, canvas.image);
}

void PredationGame::UpdateAirScreens()
{
    constexpr int kWide = 192;
    constexpr int kHigh = 128;
    constexpr float kScreenWide = 0.3f;
    constexpr float kScreenHigh = kScreenWide * static_cast<float>(kHigh) / static_cast<float>(kWide);
    constexpr glm::vec3 kAirScreen{-2.213f, 2.52f, 2.0f};
    for (size_t i = 0; i < 2; ++i)
    {
        const VehicleProp& shuttle = i == 0 ? m_ship.Shuttle() : m_facility.Shuttle();
        const bool there = shuttle.Built() && !shuttle.Hidden();
        Entity& screen = m_airScreens[i];
        if (!there)
        {
            if (MeshRenderer* renderer = screen.IsValid() ? m_scene.GetMeshRenderer(screen) : nullptr)
            {
                renderer->visible = false;
            }
            continue;
        }
        if (!m_airScreenTextures[i].IsValid())
        {
            m_airScreenTextures[i] = m_app->GetTextures().CreateDynamic(kWide, kHigh, "shuttle_air_screen_" + std::to_string(i));
        }
        if (!screen.IsValid() || m_scene.GetTransform(screen) == nullptr)
        {
            Material picture = Material::Diffuse(glm::vec3(1.0f), 0.35f);
            picture.baseColorTexture = m_airScreenTextures[i];
            picture.emissive = glm::vec3(1.05f);
            picture.emissiveTextured = true;
            MakeScreenGlass(picture);
            // Glass and case as one, so they ride together
            const ScreenHousingStyle style{0.02f, 0.03f, 0.03f, false};
            screen = m_scene.CreateMeshEntity("shuttle_air_screen", Transform{}, m_app->GetMeshes().Upload(TerminalQuad(kScreenWide, kScreenHigh), "shuttle_air_screen"), picture);
            m_airCases[i] = m_scene.CreateMeshEntity("shuttle_air_case", Transform{}, m_app->GetMeshes().Upload(ScreenBezelMesh({kScreenWide, kScreenHigh}, style), "shuttle_air_case"),
                                                     ScreenBezelMaterial());
        }
        const CinePose& at = shuttle.Shown();
        for (const Entity part : {screen, m_airCases[i]})
        {
            if (Transform* placed = m_scene.GetTransform(part))
            {
                // Off the port wall; the picture looks along its -z and its case along +z
                placed->rotation = at.rotation * glm::angleAxis(part == screen ? -glm::half_pi<float>() : glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
                placed->position = at.Apply(kAirScreen);
            }
            if (MeshRenderer* renderer = m_scene.GetMeshRenderer(part))
            {
                renderer->visible = true;
            }
        }

        const float air = m_shuttleDoors[i].air;
        const bool vacuum = i == 1 && m_facility.GetLook().airless;
        const bool open = m_shuttleDoors[i].at < Shuttle::kRampShut;
        const bool moving = air > 0.0f && air < 1.0f;
        const int kpa = static_cast<int>(std::lround(101.0f * air));
        const int shows = kpa * 8 + (vacuum ? 4 : 0) + (open ? 2 : 0) + (m_shuttleDoors[i].shut ? 1 : 0);
        if (shows == m_airScreenShows[i])
        {
            continue;
        }
        m_airScreenShows[i] = shows;
        ScreenCanvas canvas(kWide, kHigh);
        const Rgb ink{214, 226, 232};
        const Rgb dim{104, 124, 134};
        const Rgb state = air < 0.05f ? Rgb{255, 96, 72} : moving ? Rgb{255, 176, 64} : Rgb{110, 220, 150};
        canvas.Clear({6, 12, 16});
        canvas.Fill(0.0f, 0.0f, static_cast<float>(kWide), 20.0f, {16, 30, 38});
        canvas.Text(8, 3, "CABIN AIR", ink, 2);
        const std::string figure = std::to_string(kpa);
        canvas.Text(10, 32, figure.c_str(), state, 5);
        canvas.Text(130, 52, "KPA", dim, 2);
        // How full
        for (int cell = 0; cell < 12; ++cell)
        {
            const float x = 10.0f + 14.5f * static_cast<float>(cell);
            canvas.Fill(x, 78.0f, x + 11.0f, 92.0f, (static_cast<float>(cell) + 0.5f) / 12.0f < air ? state : Rgb{24, 40, 48});
        }
        canvas.Text(10, 104, air < 0.05f ? "NO AIR" : moving ? (m_shuttleDoors[i].shut ? "FILLING" : "EMPTYING") : "NORMAL", state, 2);
        canvas.Lines();
        m_app->GetTextures().Update(m_airScreenTextures[i], canvas.image);
    }
}

// F3: the Mission tab

void PredationGame::DrawMissionPanel()
{
    ImGui::PushTextWrapPos(0.0f);
    static const char* const kStageNames[] = {"none", "find", "working", "carry", "over"};
    static const char* const kKindNames[] = {"download", "restore", "survey", "signal", "activate", "revive", "explore"};
    static const char* const kSiteKindNames[] = {"facility", "station", "survey", "wreck", "signal", "hulk", "drifter", "freighter"};
    static const char* const kDeviceNames[] = {"none", "board", "console", "transmitter", "ship terminal", "keypad", "note", "fuse box", "cabinet",
                                              "rack", "donor", "filler", "pump", "valves", "beacon", "workshop", "drill", "stores", "shipyard", "fabricator", "laboratory",
                                              "marker 1", "marker 2", "marker 3", "marker 4", "marker 5", "marker 6", "cold case"};
    const auto named = [](const char* const* names, size_t count, int index) { return index >= 0 && static_cast<size_t>(index) < count ? names[index] : "?"; };
    const auto kStages = [&](int i) { return named(kStageNames, std::size(kStageNames), i); };
    const auto kKinds = [&](int i) { return named(kKindNames, std::size(kKindNames), i); };
    const auto kSiteKinds = [&](int i) { return named(kSiteKindNames, std::size(kSiteKindNames), i); };
    const auto kDevices = [&](int i) { return named(kDeviceNames, std::size(kDeviceNames), i); };
    if (m_facility.Built())
    {
        const uint32_t seed = m_facility.Seed();
        const SitePlan::SiteKind kind = SitePlan::KindOf(seed);
        ImGui::Text("Site %u: %s, %s", seed, kSiteKinds(static_cast<int>(kind)), SitePlan::TypeName(SitePlan::TypeOf(seed, kind)));
    }
    if (m_missionPlan.Valid())
    {
        const MissionState& s = m_mission;
        ImGui::Text("Mission %s   stage %s   %s   map %s", kKinds(static_cast<int>(m_missionPlan.kind)), kStages(static_cast<int>(s.stage)),
                    s.powered ? "powered" : "POWER OUT", m_missionPlan.mapGiven ? "given" : (s.found ? "none, terminal found" : "none"));
        ImGui::Text("Progress %.0f%%   %s   launch %s", s.progress * 100.0f, s.attended ? "attended" : "unattended",
                    s.Launching() ? std::to_string(static_cast<int>(s.launchIn)).c_str() : "-");
        if (m_missionPlan.powerOut)
        {
            ImGui::Text("Board: door %s, main %s, on %02X (tripped %02X, fault %d)", s.boardOpen ? "open" : "shut", s.boardMain ? "on" : "off",
                        s.boardOn, m_missionPlan.boardTripped, m_missionPlan.boardFault);
        }
        if (m_missionPlan.AtMarkers())
        {
            ImGui::Text("Readings %02X of %zu   working %d", s.readings, m_missionPlan.markers.size(), MissionRules::MarkersWorking(s));
        }
        ImGui::Text("Device bits %X", s.device);
        for (const int open : m_objectives.Open())
        {
            ImGui::BulletText("%s", m_objectives.steps[static_cast<size_t>(open)].def->text.c_str());
        }
        if (IsAuthority())
        {
            if (ImGui::Button("Finish (all aboard)") && s.stage != MissionState::Stage::Over)
            {
                m_app->GetConsole().Execute("mission_finish all");
            }
            ImGui::SameLine();
            if (ImGui::Button("Skip work") && s.stage == MissionState::Stage::Downloading)
            {
                m_mission.progress = 0.999f;
            }
        }
    }
    else
    {
        ImGui::TextDisabled("No mission here.");
    }
    if (DeviceOpen())
    {
        ImGui::Text("Up close: %s (%.0f%%)%s", kDevices(static_cast<int>(m_device)), m_deviceBlend * 100.0f, m_deviceLeaving ? ", leaving" : "");
    }
    if (m_campaignOpen)
    {
        ImGui::Separator();
        int offered = 0;
        int taken = 0;
        int done = 0;
        for (const CampaignState::Contract& contract : m_campaign.contracts)
        {
            offered += contract.status == CampaignState::Contract::Status::Offered ? 1 : 0;
            taken += contract.status == CampaignState::Contract::Status::Accepted ? 1 : 0;
            done += contract.status == CampaignState::Contract::Status::Done ? 1 : 0;
        }
        const int leads = static_cast<int>(ShipTerminal::LeadRows(m_campaign).size());
        ImGui::Text("Credits %lld   contracts %d offered, %d taken on, %d done   findings %d", static_cast<long long>(m_campaign.credits), offered, taken,
                    done, leads);
        ImGui::Text("Set contracts done %d of %zu   next offer in %.0f s", m_campaign.setContractsDone, m_contractRules.set.size(),
                    std::max(m_campaign.nextOfferAt - m_campaign.clock, 0.0));
        ImGui::Text("Terminal page %d, row %d, scroll %d", static_cast<int>(m_terminalView.page), m_terminalView.selected, m_terminalView.scroll);
        if (IsAuthority() && ImGui::Button("Offer a contract now"))
        {
            m_campaign.nextOfferAt = m_campaign.clock;
        }
    }
    ImGui::PopTextWrapPos();
}

} // namespace pred
