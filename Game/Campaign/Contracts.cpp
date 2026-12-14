#include "Game/Campaign/Contracts.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>

namespace pred
{
namespace Contracts
{
namespace
{

std::string Replace(std::string text, const std::string& key, const std::string& with)
{
    for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + with.size()))
    {
        text.replace(at, key.size(), with);
    }
    return text;
}

void ReadLines(const nlohmann::json& root, const char* name, std::map<std::string, std::string>& into)
{
    if (const auto lines = root.find(name); lines != root.end() && lines->is_object())
    {
        for (const auto& [kind, line] : lines->items())
        {
            if (line.is_string())
            {
                into[kind] = line.get<std::string>();
            }
        }
    }
}

} // namespace

bool Rules::LoadFromFile(const std::filesystem::path& file, std::string* error)
{
    std::ifstream in(file);
    if (!in)
    {
        if (error != nullptr)
        {
            *error = "cannot open " + file.string();
        }
        return false;
    }
    nlohmann::json root;
    try
    {
        in >> root;
    }
    catch (const std::exception& e)
    {
        if (error != nullptr)
        {
            *error = e.what();
        }
        return false;
    }
    if (!root.is_object())
    {
        if (error != nullptr)
        {
            *error = "not an object";
        }
        return false;
    }
    Rules loaded = Default();
    loaded.set.clear();
    for (const auto& entry : root.value("set", nlohmann::json::array()))
    {
        if (entry.is_object())
        {
            loaded.set.push_back({entry.value("area", std::string()), entry.value("reward", int64_t{0})});
        }
    }
    if (const auto amounts = root.find("rewards"); amounts != root.end() && amounts->is_object())
    {
        for (const auto& [kind, amount] : amounts->items())
        {
            if (amount.is_number())
            {
                loaded.rewards[kind] = amount.get<int64_t>();
            }
        }
    }
    loaded.rewardPerLightYear = root.value("reward_per_light_year", loaded.rewardPerLightYear);
    loaded.riskPay = root.value("risk_pay", loaded.riskPay);
    if (const auto every = root.find("offer_every"); every != root.end() && every->is_array() && every->size() == 2 && (*every)[0].is_number() &&
                                                     (*every)[1].is_number())
    {
        loaded.offerEvery[0] = (*every)[0].get<float>();
        loaded.offerEvery[1] = std::max((*every)[1].get<float>(), loaded.offerEvery[0]);
    }
    loaded.maxOffered = std::max(root.value("max_offered", loaded.maxOffered), 1);
    loaded.maxTaken = std::max(root.value("max_taken", loaded.maxTaken), 1);
    loaded.takenEarly = std::clamp(root.value("taken_early", loaded.takenEarly), 1, loaded.maxTaken);
    loaded.setAlone = std::max(root.value("set_alone", loaded.setAlone), 0);
    if (const auto stands = root.find("offer_stands"); stands != root.end() && stands->is_array() && stands->size() == 2 &&
                                                       (*stands)[0].is_number() && (*stands)[1].is_number())
    {
        loaded.offerStands[0] = (*stands)[0].get<float>();
        loaded.offerStands[1] = std::max((*stands)[1].get<float>(), loaded.offerStands[0]);
    }
    if (const auto terms = root.find("bonuses"); terms != root.end() && terms->is_array())
    {
        loaded.bonuses.clear();
        for (const auto& entry : *terms)
        {
            if (entry.is_object())
            {
                loaded.bonuses.push_back({entry.value("key", std::string()), entry.value("share", 0.25f), entry.value("says", std::string())});
            }
        }
    }
    loaded.bonusChance = std::clamp(root.value("bonus_chance", loaded.bonusChance), 0.0f, 1.0f);
    loaded.quickSeconds = std::max(root.value("quick_seconds", loaded.quickSeconds), 60.0f);
    loaded.thingChance = std::clamp(root.value("thing_chance", loaded.thingChance), 0.0f, 1.0f);
    loaded.thingRisk = root.value("thing_risk", loaded.thingRisk);
    loaded.thingMoney = std::clamp(root.value("thing_money", loaded.thingMoney), 0.0f, 1.0f);
    loaded.moduleFrom = root.value("module_from", loaded.moduleFrom);
    loaded.leadPay = std::max(root.value("lead_pay", loaded.leadPay), 1.0f);
    loaded.standingPay = root.value("standing_pay", loaded.standingPay);
    loaded.leadChance = std::clamp(root.value("lead_chance", loaded.leadChance), 0.0f, 1.0f);
    loaded.extraReward = std::max<int64_t>(root.value("extra_reward", loaded.extraReward), 0);
    loaded.markerReward = std::max<int64_t>(root.value("marker_reward", loaded.markerReward), 0);
    ReadLines(root, "wanted", loaded.wanted);
    ReadLines(root, "leads", loaded.leads);
    *this = loaded;
    return true;
}

Rules Rules::Default()
{
    Rules rules;
    rules.rewards = {{"download_data", 600}, {"restore", 800}, {"survey", 450}, {"signal", 550}};
    return rules;
}

std::string Rules::Wanted(const std::string& kind) const
{
    const auto found = wanted.find(kind);
    return found != wanted.end() ? found->second : std::string();
}

std::string Rules::LeadNote(const std::string& kind, const std::string& place, const std::string& body) const
{
    const auto found = leads.find(kind);
    const std::string note = found != leads.end() ? found->second : std::string("{place}, {body}.");
    return Replace(Replace(note, "{place}", place), "{body}", body);
}

const Rules::Bonus* Rules::FindBonus(const std::string& key) const
{
    const auto found = std::find_if(bonuses.begin(), bonuses.end(), [&](const Bonus& bonus) { return bonus.key == key; });
    return found != bonuses.end() ? &*found : nullptr;
}

int64_t Rules::Reward(const std::string& kind, float lightYearsFromHome, int risk) const
{
    const auto found = rewards.find(kind);
    const double base = found != rewards.end() ? static_cast<double>(found->second) : 500.0;
    const double more = 1.0 + static_cast<double>(rewardPerLightYear) * std::max(static_cast<double>(lightYearsFromHome), 0.0);
    const double times = riskPay.empty() ? 1.0 : static_cast<double>(riskPay[static_cast<size_t>(std::clamp(risk, 1, static_cast<int>(riskPay.size())) - 1)]);
    return static_cast<int64_t>(std::llround(base * more * times / 10.0)) * 10;
}

Terms Draw(const Rules& rules, const std::function<float()>& dice, const std::string& kind, float lightYearsFromHome, int risk,
           const std::vector<std::string>& wants, bool lead, int standing)
{
    // (Every throw made whatever comes of the others: what one is does not hang on another.)
    const float thingThrow = dice();
    const float whichThing = dice();
    const float bonusThrow = dice();
    const float whichBonus = dice();
    const float give = dice();
    const float stands = dice();
    const auto tens = [](double amount) { return static_cast<int64_t>(std::llround(amount / 10.0)) * 10; };

    Terms terms;
    double pay = static_cast<double>(rules.Reward(kind, lightYearsFromHome, risk)) * (0.9 + 0.2 * static_cast<double>(give));
    pay *= lead ? static_cast<double>(rules.leadPay) : 1.0;
    if (!rules.standingPay.empty())
    {
        pay *= static_cast<double>(rules.standingPay[static_cast<size_t>(std::clamp(standing, 0, static_cast<int>(rules.standingPay.size()) - 1))]);
    }
    std::vector<std::string> may;
    for (const std::string& want : wants)
    {
        if (want.rfind("module:", 0) != 0 || lightYearsFromHome >= rules.moduleFrom)
        {
            may.push_back(want);
        }
    }
    if (risk >= rules.thingRisk && !may.empty() && thingThrow < rules.thingChance)
    {
        terms.thing = may[std::min(static_cast<size_t>(whichThing * static_cast<float>(may.size())), may.size() - 1)];
        pay *= static_cast<double>(rules.thingMoney);
    }
    terms.reward = std::max<int64_t>(tens(pay), 50);
    if (!rules.bonuses.empty() && bonusThrow < rules.bonusChance)
    {
        const Rules::Bonus& bonus = rules.bonuses[std::min(static_cast<size_t>(whichBonus * static_cast<float>(rules.bonuses.size())), rules.bonuses.size() - 1)];
        terms.bonus = bonus.key;
        terms.bonusPay = std::max<int64_t>(tens(static_cast<double>(rules.Reward(kind, lightYearsFromHome, risk)) * static_cast<double>(bonus.share)), 10);
    }
    terms.stands = static_cast<double>(rules.offerStands[0] + (rules.offerStands[1] - rules.offerStands[0]) * stands);
    return terms;
}

CampaignState::Contract& Offer(CampaignState& campaign, uint64_t system, int body, int region, const std::string& kind, int64_t reward, int set)
{
    CampaignState::Contract contract;
    contract.id = campaign.nextContractId++;
    contract.system = system;
    contract.body = body;
    contract.region = region;
    contract.kind = kind;
    contract.reward = reward;
    contract.offered = campaign.clock;
    contract.set = set;
    campaign.contracts.push_back(contract);
    return campaign.contracts.back();
}

bool SetsDone(const CampaignState& campaign, const Rules& rules)
{
    return campaign.setContractsDone >= static_cast<int>(rules.set.size());
}

bool BoardOpen(const CampaignState& campaign, const Rules& rules)
{
    return campaign.setContractsDone >= std::min(rules.setAlone, static_cast<int>(rules.set.size()));
}

int AtOnce(const CampaignState& campaign, const Rules& rules)
{
    return SetsDone(campaign, rules) ? rules.maxTaken : BoardOpen(campaign, rules) ? rules.takenEarly : 1;
}

int Taken(const CampaignState& campaign)
{
    return static_cast<int>(std::count_if(campaign.contracts.begin(), campaign.contracts.end(), [](const CampaignState::Contract& contract)
                                          { return contract.status == CampaignState::Contract::Status::Accepted; }));
}

bool GiveUp(CampaignState& campaign, uint32_t id)
{
    CampaignState::Contract* contract = campaign.FindContract(id);
    if (contract == nullptr || contract->status != CampaignState::Contract::Status::Accepted || contract->set >= 0)
    {
        return false;
    }
    contract->status = CampaignState::Contract::Status::Failed;
    contract->done = campaign.clock;
    return true;
}

bool Accept(CampaignState& campaign, uint32_t id, const Rules& rules)
{
    CampaignState::Contract* contract = campaign.FindContract(id);
    if (contract == nullptr || contract->status != CampaignState::Contract::Status::Offered || Taken(campaign) >= AtOnce(campaign, rules))
    {
        return false;
    }
    contract->status = CampaignState::Contract::Status::Accepted;
    return true;
}

CampaignState::Contract* OpenAt(CampaignState& campaign, uint64_t system, int body, int region)
{
    // (One taken on before one only offered, should there be both.)
    CampaignState::Contract* offered = nullptr;
    for (CampaignState::Contract& contract : campaign.contracts)
    {
        if (contract.system != system || contract.body != body || contract.region != region || contract.Closed())
        {
            continue;
        }
        if (contract.status == CampaignState::Contract::Status::Accepted)
        {
            return &contract;
        }
        offered = offered != nullptr ? offered : &contract;
    }
    return offered;
}

CampaignState::Contract* Complete(CampaignState& campaign, uint64_t system, int body, int region, bool kept)
{
    CampaignState::Contract* contract = OpenAt(campaign, system, body, region);
    if (contract == nullptr)
    {
        return nullptr;
    }
    contract->status = CampaignState::Contract::Status::Done;
    contract->done = campaign.clock;
    campaign.credits += contract->reward + (kept && !contract->bonus.empty() ? contract->bonusPay : 0);
    if (contract->thing.rfind("part:", 0) == 0)
    {
        ++campaign.components[contract->thing.substr(5)];
    }
    else if (contract->thing.rfind("module:", 0) == 0)
    {
        ++campaign.ownedModules[contract->thing.substr(7)];
    }
    ++campaign.jobs;
    if (contract->set >= 0)
    {
        campaign.setContractsDone = std::max(campaign.setContractsDone, contract->set + 1);
    }
    return contract;
}

CampaignState::Contract* Fail(CampaignState& campaign, uint64_t system, int body, int region)
{
    CampaignState::Contract* contract = OpenAt(campaign, system, body, region);
    if (contract == nullptr || contract->status != CampaignState::Contract::Status::Accepted)
    {
        return nullptr;
    }
    contract->status = CampaignState::Contract::Status::Failed;
    contract->done = campaign.clock;
    return contract;
}

int Offered(const CampaignState& campaign)
{
    return static_cast<int>(std::count_if(campaign.contracts.begin(), campaign.contracts.end(), [](const CampaignState::Contract& contract)
                                          { return contract.status == CampaignState::Contract::Status::Offered; }));
}

bool Clear(CampaignState& campaign)
{
    const size_t before = campaign.contracts.size();
    std::erase_if(campaign.contracts, [&](const CampaignState::Contract& contract)
                  { return contract.status == CampaignState::Contract::Status::Offered && contract.until > 0.0 && campaign.clock >= contract.until; });
    constexpr size_t kKept = 6;
    size_t over = static_cast<size_t>(std::count_if(campaign.contracts.begin(), campaign.contracts.end(), [](const CampaignState::Contract& contract) { return contract.Closed(); }));
    std::erase_if(campaign.contracts, [&](const CampaignState::Contract& contract)
                  {
                      const bool forget = contract.Closed() && over > kKept && contract.id != campaign.debrief.contract;
                      over -= forget ? 1 : 0;
                      return forget;
                  });
    return campaign.contracts.size() != before;
}

} // namespace Contracts
} // namespace pred
