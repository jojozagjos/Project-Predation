// Contracts, leads, the debrief and the ship's terminal (Phase 4). The host offers contracts -- the set ones of the home system
// first, then others every few minutes -- and, when the shuttle has gone from a site, writes the debrief: the contract there paid,
// sometimes a lead to somewhere else, all in the ship's log. Everybody sees them on the terminal in the ops room, worked up close
// with the pointer (the camera brought to it as to a site's devices), and on the map. What they say and pay is data
// (Assets/Data/contracts.json); the rules are Game/Campaign/Contracts, the screen Game/Campaign/ShipTerminal.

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

// A flat picture facing -z, its top up and its left the viewer's (as MissionProps' screens).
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

// How far back from the screen the camera stands to work it.
constexpr float kTerminalStandOff = 1.15f;

// The terminal's own frame, its screen's face along -z: the ship's poses face along +z (CinePose), so turned about.
glm::quat TerminalTurn(const CinePose& at)
{
    return at.rotation * glm::angleAxis(glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
}

} // namespace

// --- Places, by system, body and area ------------------------------------------------------------------------------------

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
    return system == m_campaign.system ? world->name : world->name + ", " + found->name;
}

std::string PredationGame::MissionTemplateOf(const LandingRegion& region, bool submerged)
{
    // What the place's mission will be, from what kind of place it is and its seed (MissionPlan::KindFor, as Generate has it): a station
    // restored, a facility's data recovered or its plant got running, survey ground read, a signal shut down or brought back. A wreck
    // has none yet (Phase 11B).
    const SitePlan::SiteKind kind = SiteKindOf(region);
    if (kind == SitePlan::SiteKind::Wreck)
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

// --- Offering them ----------------------------------------------------------------------------------------------------------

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
    // The host's own throw for what to offer: what it comes to is in the campaign, sent to everybody.
    m_contractDice = m_contractDice * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<float>(m_contractDice >> 40) / static_cast<float>(1ull << 24);
}

bool PredationGame::PickArea(uint64_t& system, int& body, int& region, bool forLead)
{
    // Somewhere there is work: an area with a mission (not an outpost, not a wreck), not been to, with nothing on it already --
    // in the ship's system, or any the drive reaches across to. The nearer the likelier, half of it or so where the ship is (you,
    // 2026-12-14: the whole reach of the drive alike, nearly everything offered was a long crossing away), and a kind of work already
    // waiting on the terminal less likely than another.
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
            if (!world.Landable())
            {
                continue;
            }
            for (int r = 0; r < static_cast<int>(world.regions.size()); ++r)
            {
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
        // (A system's share of the chance, between all it has: one with many places is no likelier for it.)
        float all = 0.0f;
        for (size_t i = first; i < candidates.size(); ++i)
        {
            all += candidates[i].weight;
        }
        const float away = glm::distance(Travel::GalaxyPosition(m_campaign, m_universe), m_universe.SystemPosition(SystemId::Unpack(id)));
        const float share = id == m_campaign.system ? 1.0f : 1.0f / (1.0f + std::pow(away / 5.0f, 2.0f)) / std::max(static_cast<float>(systems.size()) * 0.2f, 1.0f);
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

void PredationGame::OfferContract(uint64_t system, int body, int region, int set, int64_t reward)
{
    const LandingRegion* area = FindArea(system, body, region);
    if (area == nullptr)
    {
        return;
    }
    const std::string kind = MissionTemplateOf(*area, SeaFloorWorld(system, body));
    const CampaignState::Contract& contract = Contracts::Offer(m_campaign, system, body, region, kind, reward, set);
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
    // Heard aboard: the chime, and the intercom saying there is work on the terminal.
    if (m_screen == Screen::Playing && m_map == MapChoice::Ship)
    {
        PlayNamed("World/transmission", m_renderEye, 0.7f, 1.0f, false);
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
    // The set ones first, one at a time: the next as soon as the last is done, and nothing else until they all are.
    if (!Contracts::SetsDone(m_campaign, m_contractRules))
    {
        const int next = m_campaign.setContractsDone;
        const bool open = std::any_of(m_campaign.contracts.begin(), m_campaign.contracts.end(), [next](const CampaignState::Contract& contract)
                                      { return contract.set == next && !contract.Closed(); });
        if (open)
        {
            return;
        }
        const StarSystem* home = m_universe.System(m_universe.Home());
        const Contracts::Rules::Set& wanted = m_contractRules.set[static_cast<size_t>(next)];
        for (const Body& world : home != nullptr ? home->bodies : std::vector<Body>{})
        {
            for (int r = 0; r < static_cast<int>(world.regions.size()); ++r)
            {
                if (world.regions[static_cast<size_t>(r)].designation == wanted.area)
                {
                    OfferContract(home->id.Packed(), world.index, r, next, wanted.reward);
                    return;
                }
            }
        }
        // (Not there: passed over rather than holding everything else up for good.)
        PRED_LOG_WARN(Gameplay, "Contracts: the set one '{}' is not in the home system -- passed over", wanted.area);
        m_campaign.setContractsDone = next + 1;
        CampaignChanged();
        return;
    }
    // Then others: a choice of them as soon as the last set one is done, and one more every few minutes, a few waiting at most.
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
        const int rating = in != nullptr ? RegionDifficulty(*in, body, region).rating : 1;
        OfferContract(system, body, region, -1, m_contractRules.Reward(MissionTemplateOf(*area, SeaFloorWorld(system, body)), fromHome, rating));
    }
    CampaignChanged();
}

// --- When the shuttle has gone: the debrief ----------------------------------------------------------------------------------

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
    const int crew = std::popcount(static_cast<unsigned>(debrief.crew));
    const int back = std::popcount(static_cast<unsigned>(debrief.aboard & debrief.crew));
    CampaignState::LogEntry& report = m_campaign.AddLog("expedition", key, area->designation,
                                                        result + ". " + std::to_string(back) + " of " + std::to_string(crew) + " back aboard.");
    report.time = m_campaign.clock;
    debrief.entries.push_back(report.id);
    // What was done there, step by step, as the objective had it (Phase 6: a short debrief of what was done).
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

    // The optional find brought back: a part for the ship's upgrades, kept aboard (Phase 8) --
    const ArmouryRules::Part* part = m_missionPlan.extraPart >= 0 && m_missionPlan.extraPart < static_cast<int>(m_armouryRules.Parts().size())
                                         ? &m_armouryRules.Parts()[static_cast<size_t>(m_missionPlan.extraPart)]
                                         : nullptr;
    if (m_mission.extra && part != nullptr)
    {
        ++m_campaign.components[part->key];
        debrief.part = part->key;
        CampaignState::LogEntry& found = m_campaign.AddLog("part", key, area->designation,
                                                           "A " + part->name + " brought back: kept aboard, for the ship's upgrades (fitted at an outpost's workshop).");
        found.time = m_campaign.clock;
        debrief.entries.push_back(found.id);
        PRED_LOG_INFO(Gameplay, "A part came back: {}", part->key);
    }
    // -- or a records drive, paid for whether the mission itself was done or not.
    else if (m_mission.extra && m_contractRules.extraReward > 0)
    {
        debrief.extra = m_contractRules.extraReward;
        m_campaign.credits += debrief.extra;
        CampaignState::LogEntry& records = m_campaign.AddLog("contract", key, area->designation,
                                                             "Records drive recovered. Paid " + std::to_string(debrief.extra) + " credits.");
        records.time = m_campaign.clock;
        debrief.entries.push_back(records.id);
        PRED_LOG_INFO(Gameplay, "The records drive came back: {} credits", debrief.extra);
    }
    // A survey's markers packed up and brought back aboard rather than left: each pays.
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
        if (const CampaignState::Contract* contract = Contracts::Complete(m_campaign, system, body, region))
        {
            debrief.paid = contract->reward;
            debrief.contract = contract->id;
            CampaignState::LogEntry& paid = m_campaign.AddLog("contract", key, area->designation,
                                                              "Done. Paid " + std::to_string(contract->reward) + " credits.");
            paid.time = m_campaign.clock;
            debrief.entries.push_back(paid.id);
            PRED_LOG_INFO(Gameplay, "Contract {} done: {} credits", contract->id, contract->reward);
        }
        // A lead now and then -- and always at the end of the set ones, so there is somewhere to go next.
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
        }
    }
    // Everybody lost down there: a contract taken on for it failed, unpaid (a set one is offered again: UpdateContracts). (Coming
    // back up without it done, alive, is not failing it: it can be gone back for.)
    else if (const CampaignState::Contract* contract = back == 0 ? Contracts::Fail(m_campaign, system, body, region) : nullptr)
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
    m_campaign.debrief = debrief;
    // The terminal opens on it, for whoever looks next.
    m_terminalView = {ShipTerminal::Page::Debrief, 0, 0};
    BroadcastTerminal();
    m_terminalDirty = true;
    CampaignChanged();
}

// --- Plotting a course to one -------------------------------------------------------------------------------------------------

bool PredationGame::PlotTo(uint64_t system, int body, int region)
{
    if (m_campaign.travel.interstellar)
    {
        return false;
    }
    if (system == m_campaign.system)
    {
        const StarSystem* here = CurrentSystem();
        if (here == nullptr || here->Find(body) == nullptr)
        {
            return false;
        }
        m_campaign.plan = {true, false, 0, body, region};
    }
    else
    {
        // Across to another system: only as far as the drive reaches, and on to the world there.
        const float distance = glm::length(m_universe.Glance(SystemId::Unpack(system)).position - Travel::GalaxyPosition(m_campaign, m_universe));
        if (m_universe.System(system) == nullptr || distance > Travel::CrossingRange(DriveTier()))
        {
            return false;
        }
        m_campaign.plan = {true, true, system, body, region};
    }
    CampaignChanged();
    return true;
}

bool PredationGame::Plotted(uint64_t system, int body, int region) const
{
    // Plotted -- or already set out on, or over it: the course plotted is used up at the helm, and the contract it was for read as
    // dropped from then on, though that is where the ship was going.
    const CampaignState::Travel& travel = m_campaign.travel;
    if (system == m_campaign.system && !travel.interstellar && travel.region == region &&
        (travel.underway ? travel.target == body : m_campaign.body == body))
    {
        return true;
    }
    const CampaignState::Plan& plan = m_campaign.plan;
    if (!plan.set)
    {
        return false;
    }
    return plan.toSystem ? plan.system == system && plan.body == body : system == m_campaign.system && plan.body == body && plan.region == region;
}

// --- The terminal ------------------------------------------------------------------------------------------------------------

void PredationGame::BuildShipTerminal()
{
    MeshLibrary& meshes = m_app->GetMeshes();
    const CinePose at = m_ship.OpsTerminal();
    // (Its stores and refit at an outpost's workshop out on the landing field now -- BuildWorkshop, FIX 769.)
    m_shipTerminal.SetPages({ShipTerminal::Page::Contracts, ShipTerminal::Page::Leads, ShipTerminal::Page::Debrief, ShipTerminal::Page::Cargo}, "SHIP TERMINAL");
    if (!m_terminalTexture.IsValid())
    {
        m_terminalTexture = m_app->GetTextures().CreateDynamic(ShipTerminal::kWide, ShipTerminal::kHigh, "ship_terminal");
    }
    // The screen standing off the wall, in its housing (ScreenHousing: the same case as every screen's).
    Transform screen;
    screen.rotation = TerminalTurn(at);
    screen.position = at.position + TerminalTurn(at) * glm::vec3(0.0f, 0.0f, -0.027f);
    Transform housing = screen;
    housing.rotation = at.rotation; // (the housing faces +z; the terminal's own frame faces -z)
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

ShipTerminal::Words PredationGame::TerminalWords()
{
    ShipTerminal::Words words;
    words.area = [this](uint64_t system, int body, int region) { return AreaName(system, body, region); };
    words.world = [this](uint64_t system, int body) { return WorldName(system, body); };
    words.atOnce = Contracts::AtOnce(m_campaign, m_contractRules);
    words.wanted = [this](const std::string& kind) { return m_contractRules.Wanted(kind); };
    words.read = [this](uint64_t system, int body, int region)
    {
        const LandingRegion* area = FindArea(system, body, region);
        return area != nullptr ? RegionRead(*area) : std::string();
    };
    words.difficulty = [this](uint64_t system, int body, int region)
    {
        const StarSystem* in = m_universe.System(system);
        const Body* world = in != nullptr ? in->Find(body) : nullptr;
        return world != nullptr && !RegionIsPort(*world, region) ? Difficulty::Line(RegionDifficulty(*in, body, region)) : std::string();
    };
    words.difficultyWhy = [this](uint64_t system, int body, int region)
    {
        const StarSystem* in = m_universe.System(system);
        return in != nullptr ? RegionDifficulty(*in, body, region).why : std::vector<std::string>{};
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
    words.plotted = [this](uint64_t system, int body, int region) { return Plotted(system, body, region); };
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
    words.canSell = [this] { return CanSellCargo(); };
    words.stockName = [this](const std::string& key) { return StockName(key); };
    words.picture = [this](const std::string& what) { return ScreenPicture(what); };
    // (By the campaign's clock, the same on every machine: by each one's own, the thing turning on STORES or REFIT was turned another
    // way on everybody's screen -- you, 2026-11-30: the screens should be the same; FIX 839.)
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
    // Drawn a few times a second while anybody here could see it (the campaign changing under it), at once when its page or
    // what is under the pointer changes.
    m_terminalRedrawIn -= dt;
    const bool near = m_map == MapChoice::Ship && glm::distance(m_renderEye, m_ship.OpsTerminal().position) < 25.0f;
    if (!m_campaignOpen || !near || (!m_terminalDirty && m_terminalRedrawIn > 0.0f) || !ScreensTurn())
    {
        return;
    }
    m_terminalDirty = false;
    ScreenCanvas canvas(ShipTerminal::kWide, ShipTerminal::kHigh);
    const bool mine = m_device == MissionProps::Device::ShipTerminal && !m_deviceLeaving;
    m_shipTerminal.Draw(canvas, m_campaign, m_terminalView, TerminalWords(), mine ? m_terminalHover.x : -1, mine ? m_terminalHover.y : -1);
    m_terminalRedrawIn = m_shipTerminal.PictureComing() ? 0.0f : !mine ? 1.0f : m_shipTerminal.Moving() ? 1.0f / 40.0f : 0.3f;
    m_app->GetTextures().Update(m_terminalTexture, canvas.image);
}

void PredationGame::TerminalPointer(const glm::vec3& eye, const glm::vec3& direction, bool clicked, float wheel)
{
    // Where the pointer's line meets the screen, as a point on its picture.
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
    if (clicked && hover.x >= 0)
    {
        PressTerminal(m_shipTerminal.Hit(hover.x, hover.y));
    }
    // The wheel goes a row at a time down whatever list the page has, the list following (FIX 712: on a list short enough to show
    // whole it did nothing, so it seemed not to work at all).
    if (std::abs(wheel) > 0.01f)
    {
        PressTerminal({ShipTerminal::Press::Kind::Select, std::max(m_terminalView.selected + (wheel > 0.0f ? -1 : 1), 0)});
    }
}

void PredationGame::PressTerminal(const ShipTerminal::Press& press)
{
    using Kind = ShipTerminal::Press::Kind;
    ShipTerminal::View view = m_terminalView;
    switch (press.kind)
    {
    case Kind::None: return;
    case Kind::Page: view = {static_cast<ShipTerminal::Page>(press.value), 0, 0}; break;
    case Kind::Select:
        view.selected = press.value;
        view.scroll = std::clamp(view.scroll, view.selected - ShipTerminal::kRows + 1, view.selected);
        break;
    case Kind::Scroll:
        view.scroll += press.value * (ShipTerminal::kRows / 2);
        view.selected = std::clamp(view.selected, view.scroll, view.scroll + ShipTerminal::kRows - 1);
        break;
    case Kind::Accept: AskCampaign(CampaignAction::AcceptContract, press.value); break;
    case Kind::GiveUp: AskCampaign(CampaignAction::GiveUpContract, press.value); break;
    case Kind::Plot: AskCampaign(CampaignAction::PlotContract, press.value); break;
    case Kind::Sell: AskCampaign(CampaignAction::SellCargo, 0); break;
    case Kind::Buy: AskCampaign(CampaignAction::BuyGood, press.value); break;
    case Kind::Fit: AskCampaign(CampaignAction::FitUpgrade, press.value); break;
    case Kind::Study: AskCampaign(CampaignAction::StudySample, press.value); break;
    case Kind::Make: AskCampaign(CampaignAction::MakeSupply, press.value); break;
    }
    PlayNamed("UI/confirm", m_renderEye, 0.45f, press.kind == Kind::Accept || press.kind == Kind::Plot ? 1.0f : 1.25f, false);
    view = m_shipTerminal.Clamped(m_campaign, view);
    if (!(view == m_terminalView))
    {
        AskCampaign(CampaignAction::TerminalView, static_cast<int>(view.page) | (view.selected << 4), view.scroll);
    }
}

bool PredationGame::DoTerminalAction(uint8_t player, CampaignAction action, int a, int b)
{
    // The host: the terminal's page for everybody, a contract taken on, a course plotted from it.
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
        PlotTo(contract->system, contract->body, contract->region);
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

    case CampaignAction::PlotContract:
    {
        const CampaignState::Contract* contract = m_campaign.FindContract(static_cast<uint32_t>(a));
        m_terminalDirty = true;
        return contract != nullptr && PlotTo(contract->system, contract->body, contract->region);
    }

    case CampaignAction::SellCargo:
        SellCargo();
        m_terminalDirty = true;
        return true;

    case CampaignAction::BuyGood:
        m_terminalDirty = true;
        return BuyGood(player, a);

    case CampaignAction::FitUpgrade:
        m_terminalDirty = true;
        return FitUpgrade(player, a);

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

void PredationGame::ApplyTerminalEvent(const WorldEventMessage& event)
{
    m_terminalView = {static_cast<ShipTerminal::Page>(std::min<int>(event.index, static_cast<int>(ShipTerminal::Page::Count) - 1)), event.item, event.rounds};
    m_terminalDirty = true;
}

// --- The shuttle's screen ---------------------------------------------------------------------------------------------------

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
    // In the bezel on each shuttle's dash, facing the seats: followed as the shuttle moves.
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
            placed->position = at->position + at->rotation * glm::vec3(0.0f, 0.044f, 0.02f);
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

    // What it shows: on the left the site gone to, or about to be, its weather and what is wanted there; on the right only what
    // decides whether the shuttle goes -- its ramp, the crew, and the launch. (Nothing more: you, 2026-12-07.)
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
    canvas.Text(10, 4, "SHUTTLE - FLIGHT DECK", ink, 2);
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
    // Words wrapped to a width in letters, down from y while there is room.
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

    // The left: where to.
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
            canvas.Text(10, y, up(row).substr(0, 24).c_str(), ink, 2);
            y += 18;
        }
        y += 6;
        for (const std::string& brief : LandingBrief())
        {
            wrapped(up(brief), 10, y, 48, amber);
        }
    }

    // The right: this shuttle -- the site's when on a site, the ship's aboard it.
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
    // The crew: seated, aboard the ship (where everybody sits to go); aboard, on a site.
    int everybody = m_player.State().alive ? 1 : 0;
    int counted = m_player.State().alive && (which == 0 ? Seated(LocalPlayerId()) : here.Aboard(m_player.State().position)) ? 1 : 0;
    for (const RemotePlayerView& remote : RemotePlayers())
    {
        everybody += remote.alive ? 1 : 0;
        counted += remote.alive && (which == 0 ? Seated(remote.id) : here.Aboard(PlayerPosition(remote.id))) ? 1 : 0;
    }
    row(which == 0 ? "CREW SEATED" : "CREW ABOARD", std::to_string(counted) + " OF " + std::to_string(everybody), counted == everybody ? good : amber);
    // Whether it may go, and why not.
    if (which == 1)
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
                      : m_ship.BayPressure() < 1.0f                ? "BAY EMPTYING"
                                                                   : "READY",
            ReadyToLaunch() ? good : amber);
    }
    canvas.Lines();
    m_app->GetTextures().Update(m_shuttleScreenTexture, canvas.image);
}

// --- F3: the Mission tab ------------------------------------------------------------------------------------------------------

void PredationGame::DrawMissionPanel()
{
    ImGui::PushTextWrapPos(0.0f);
    // (Every name there is -- and a name looked up only if it is one: an explore, past the end of a list that had not been given it,
    // read off the end and took the game down with F3 -- you, 2026-11-22.)
    static const char* const kStageNames[] = {"none", "find", "working", "carry", "over"};
    static const char* const kKindNames[] = {"download", "restore", "survey", "signal", "activate", "revive", "explore"};
    static const char* const kSiteKindNames[] = {"facility", "station", "survey", "wreck", "signal"};
    static const char* const kDeviceNames[] = {"none", "board", "console", "transmitter", "ship terminal", "keypad", "note", "fuse box", "cabinet"};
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
        static const char* const kPages[] = {"contracts", "findings", "debrief", "cargo"};
        ImGui::Text("Terminal page %s, row %d, scroll %d", kPages[static_cast<int>(m_terminalView.page) % 4], m_terminalView.selected,
                    m_terminalView.scroll);
        if (IsAuthority() && ImGui::Button("Offer a contract now"))
        {
            m_campaign.nextOfferAt = m_campaign.clock;
        }
    }
    ImGui::PopTextWrapPos();
}

} // namespace pred
