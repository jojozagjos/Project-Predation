#include "Game/Campaign/Campaign.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cstdio>
#include <set>

namespace pred
{
namespace
{
nlohmann::json Vec3(const glm::vec3& v)
{
    return nlohmann::json::array({v.x, v.y, v.z});
}

glm::vec3 ReadVec3(const nlohmann::json& object, const char* key, glm::vec3 fallback)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_array() || it->size() < 3 || !(*it)[0].is_number())
    {
        return fallback;
    }
    return {(*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>()};
}

nlohmann::json Vec3D(const glm::dvec3& v)
{
    return nlohmann::json::array({v.x, v.y, v.z});
}

glm::dvec3 ReadVec3D(const nlohmann::json& object, const char* key, glm::dvec3 fallback)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_array() || it->size() < 3 || !(*it)[0].is_number())
    {
        return fallback;
    }
    return {(*it)[0].get<double>(), (*it)[1].get<double>(), (*it)[2].get<double>()};
}

template <typename T>
std::map<std::string, T> ReadMap(const nlohmann::json& object, const char* key)
{
    std::map<std::string, T> out;
    const auto it = object.find(key);
    if (it != object.end() && it->is_object())
    {
        for (const auto& [name, value] : it->items())
        {
            try
            {
                out[name] = value.get<T>();
            }
            catch (const std::exception&)
            {
                // One bad value is skipped
            }
        }
    }
    return out;
}

std::vector<std::string> ReadStrings(const nlohmann::json& object, const char* key)
{
    std::vector<std::string> out;
    const auto it = object.find(key);
    if (it != object.end() && it->is_array())
    {
        for (const auto& value : *it)
        {
            if (value.is_string())
            {
                out.push_back(value.get<std::string>());
            }
        }
    }
    return out;
}

// The keys this version reads
const std::set<std::string>& KnownKeys()
{
    static const std::set<std::string> kKeys{"version", "name",     "universeSeed",  "clock", "played",   "credits", "ship", "modules", "ships", "ownedModules", "suitParts", "gunParts", "gunsFitted", "shuttleKit", "components",
                                             "upgrades", "colors",  "location",      "travel", "known",   "regionChanges",
                                             "log",     "nextLogId", "story",        "storyComplete", "cargo",     "stock",  "studied", "plan",
                                             "contracts", "nextContractId", "setContractsDone", "nextOfferAt", "debrief", "learned", "suited", "standing", "jobs", "firsts", "history"};
    return kKeys;
}

} // namespace

std::string CampaignState::BodyKey(uint64_t system, int body)
{
    return std::to_string(system) + ":" + std::to_string(body);
}

std::string CampaignState::RegionKey(uint64_t system, int body, int region)
{
    return BodyKey(system, body) + ":" + std::to_string(region);
}

uint8_t CampaignState::Known(uint64_t systemId, int bodyIndex) const
{
    const auto it = known.find(BodyKey(systemId, bodyIndex));
    return it == known.end() ? 0 : it->second;
}

bool CampaignState::Learn(uint64_t systemId, int bodyIndex, uint8_t bits)
{
    uint8_t& had = known[BodyKey(systemId, bodyIndex)];
    const uint8_t now = static_cast<uint8_t>(had | bits);
    const bool news = now != had;
    had = now;
    return news;
}

int CampaignState::Upgrade(const std::string& category) const
{
    const auto it = upgrades.find(category);
    return it == upgrades.end() ? 0 : it->second;
}

int CampaignState::Components(const std::string& id) const
{
    const auto it = components.find(id);
    return it == components.end() ? 0 : it->second;
}

CampaignState::LogEntry& CampaignState::AddLog(const std::string& kind, const std::string& subject, const std::string& title,
                                               const std::string& text)
{
    for (LogEntry& entry : log)
    {
        if (entry.kind == kind && entry.subject == subject && entry.title == title)
        {
            return entry;
        }
    }
    LogEntry entry;
    entry.id = nextLogId++;
    entry.kind = kind;
    entry.subject = subject;
    entry.title = title;
    entry.text = text;
    entry.time = clock;
    log.push_back(entry);
    return log.back();
}

CampaignState::Contract* CampaignState::FindContract(uint32_t id)
{
    for (Contract& contract : contracts)
    {
        if (contract.id == id)
        {
            return &contract;
        }
    }
    return nullptr;
}

int CampaignState::Modules(const std::string& key) const
{
    return static_cast<int>(std::count(modules.begin(), modules.end(), key));
}

bool CampaignState::Owns(const std::string& kind) const
{
    return kind == ship || kind == "promise" || ships.count(kind) != 0;
}

int CampaignState::Spare(const std::string& module) const
{
    const auto owned = ownedModules.find(module);
    return owned == ownedModules.end() ? 0 : std::max(owned->second - Modules(module), 0);
}

nlohmann::json CampaignState::ToJson() const
{
    nlohmann::json out = extra.is_object() ? extra : nlohmann::json::object();
    out["version"] = version;
    out["name"] = name;
    out["universeSeed"] = universeSeed;
    out["clock"] = clock;
    out["learned"] = learned;
    if (!moment.empty())
    {
        out["moment"] = moment;
    }
    out["played"] = played;
    out["credits"] = credits;
    out["ship"] = ship;
    out["modules"] = modules;
    out["ships"] = ships;
    out["ownedModules"] = ownedModules;
    out["suitParts"] = suitParts;
    out["gunParts"] = gunParts;
    out["gunsFitted"] = gunsFitted;
    out["shuttleKit"] = nlohmann::json::array();
    for (const Kept& kept : shuttleKit)
    {
        out["shuttleKit"].push_back({{"item", kept.item}, {"count", kept.count}, {"rounds", kept.rounds}, {"reserve", kept.reserve}, {"side", kept.side}});
    }
    out["history"] = nlohmann::json::array();
    for (const Job& job : history)
    {
        out["history"].push_back({{"time", job.time}, {"place", job.place}, {"world", job.world}, {"work", job.work}, {"done", job.done}, {"crew", job.crew}, {"back", job.back}, {"paid", job.paid}});
    }
    out["components"] = components;
    out["stock"] = stock;
    out["suited"] = suited;
    out["studied"] = studied;
    out["upgrades"] = upgrades;
    out["colors"] = {{"pattern", colors.pattern}, {"primary", Vec3(colors.primary)}, {"secondary", Vec3(colors.secondary)}, {"accent", Vec3(colors.accent)}, {"shuttleHull", Vec3(colors.shuttleHull)}, {"shuttleTrim", Vec3(colors.shuttleTrim)}};
    out["location"] = {{"system", system}, {"body", body}, {"region", region}, {"landed", landed}, {"pad", pad}, {"doorOpen", doorOpen}};
    out["plan"] = {{"set", plan.set}, {"toSystem", plan.toSystem}, {"system", plan.system}, {"body", plan.body}, {"region", plan.region}};
    out["travel"] = {{"underway", travel.underway}, {"position", Vec3D(travel.position)}, {"velocity", Vec3(travel.velocity)},
                     {"target", travel.target}, {"region", travel.region},
                     {"interstellar", travel.interstellar}, {"toSystem", travel.toSystem}, {"onward", travel.onward}, {"fromGalaxy", Vec3(travel.fromGalaxy)},
                     {"toGalaxy", Vec3(travel.toGalaxy)}, {"departed", travel.departed}, {"duration", travel.duration},
                     {"from", travel.from}, {"setOut", travel.setOut}, {"departWay", Vec3(travel.departWay)},
                     {"orbitOut", Vec3(travel.orbitOut)}, {"orbitSince", travel.orbitSince}, {"overFrom", Vec3(travel.overFrom)},
                     {"overAt", Vec3(travel.overAt)}, {"overVia", Vec3(travel.overVia)}, {"overSince", travel.overSince}, {"overSeconds", travel.overSeconds}};
    nlohmann::json knownJson = nlohmann::json::object();
    for (const auto& [key, bits] : known)
    {
        knownJson[key] = bits;
    }
    out["known"] = knownJson;
    nlohmann::json changes = nlohmann::json::object();
    for (const auto& [key, change] : regionChanges)
    {
        changes[key] = change;
    }
    out["regionChanges"] = changes;
    nlohmann::json entries = nlohmann::json::array();
    for (const LogEntry& entry : log)
    {
        entries.push_back({{"id", entry.id},           {"kind", entry.kind},     {"subject", entry.subject}, {"title", entry.title},
                           {"text", entry.text},       {"time", entry.time},     {"important", entry.important},
                           {"pinned", entry.pinned},   {"links", entry.links}});
    }
    out["log"] = entries;
    out["nextLogId"] = nextLogId;
    out["story"] = story;
    out["storyComplete"] = storyComplete;
    out["cargo"] = cargo;
    nlohmann::json contractsJson = nlohmann::json::array();
    for (const Contract& contract : contracts)
    {
        contractsJson.push_back({{"id", contract.id},         {"system", contract.system}, {"body", contract.body},
                                 {"region", contract.region}, {"kind", contract.kind},     {"reward", contract.reward},
                                 {"offered", contract.offered}, {"done", contract.done},   {"status", static_cast<int>(contract.status)},
                                 {"set", contract.set},       {"until", contract.until},   {"thing", contract.thing},
                                 {"bonus", contract.bonus},   {"bonusPay", contract.bonusPay}, {"after", contract.after}});
    }
    out["contracts"] = contractsJson;
    out["nextContractId"] = nextContractId;
    out["setContractsDone"] = setContractsDone;
    out["nextOfferAt"] = nextOfferAt;
    out["debrief"] = {{"any", debrief.any},       {"system", debrief.system}, {"body", debrief.body},       {"region", debrief.region},
                      {"kind", debrief.kind},     {"success", debrief.success}, {"crew", debrief.crew},   {"aboard", debrief.aboard},
                      {"paid", debrief.paid},     {"extra", debrief.extra}, {"kit", debrief.kit}, {"kitBack", debrief.kitBack}, {"fee", debrief.fee}, {"part", debrief.part}, {"bonus", debrief.bonus}, {"term", debrief.term}, {"thing", debrief.thing}, {"contract", debrief.contract}, {"entries", debrief.entries}, {"time", debrief.time}};
    return out;
}

bool CampaignState::FromJson(const nlohmann::json& json, CampaignState& out, std::string* error)
{
    if (!json.is_object())
    {
        if (error != nullptr)
        {
            *error = "a campaign is an object";
        }
        return false;
    }
    CampaignState state;
    try
    {
        state.version = json.value("version", kVersion);
        if (state.version > kVersion)
        {
            // Newer than this game
            if (error != nullptr)
            {
                *error = "made by a newer version (" + std::to_string(state.version) + ")";
            }
        }
        state.name = json.value("name", std::string("Campaign"));
        state.universeSeed = json.value("universeSeed", uint64_t{0});
        state.clock = json.value("clock", 0.0);
        state.learned = json.contains("learned") && json["learned"].is_object() ? json["learned"] : nlohmann::json::object();
        state.moment = json.contains("moment") && json["moment"].is_object() ? json["moment"] : nlohmann::json::object();
        state.played = json.value("played", 0.0);
        state.credits = json.value("credits", int64_t{0});
        state.ship = json.value("ship", std::string("promise"));
        if (json.contains("modules") && json["modules"].is_array())
        {
            for (const nlohmann::json& module : json["modules"])
            {
                state.modules.push_back(module.is_string() ? module.get<std::string>() : std::string());
            }
        }
        state.components = ReadMap<int>(json, "components");
        state.stock = ReadMap<int>(json, "stock");
        state.studied = ReadMap<int>(json, "studied");
        state.stocked = json.contains("stock");
        state.upgrades = ReadMap<int>(json, "upgrades");
        state.suited = json.value("suited", true);
        // The lamp's head and its cell were two upgrades for a while
        for (const char* half : {"lamp_head", "lamp_cell"})
        {
            if (const auto old = state.upgrades.find(half); old != state.upgrades.end())
            {
                state.upgrades["lamp"] = std::max(state.Upgrade("lamp"), old->second);
                state.upgrades.erase(old);
            }
        }
        // The trackers were upgrades, and are sold in the stores now
        if (state.upgrades.erase("tracker") > 0)
        {
            state.stock["wide_tracker"] += 2;
        }
        state.upgrades.erase("motion");
        if (state.upgrades.erase("locker") > 0)
        {
            state.upgrades["shuttle"] = std::max(state.Upgrade("shuttle"), 1);
        }
        for (const nlohmann::json& each : json.value("history", nlohmann::json::array()))
        {
            if (each.is_object())
            {
                state.history.push_back({each.value("time", 0.0), each.value("place", std::string()), each.value("world", std::string()), each.value("work", std::string()),
                                         each.value("done", false), each.value("crew", 0), each.value("back", 0), each.value("paid", int64_t{0})});
            }
        }
        if (const auto others = json.find("ships"); others != json.end() && others->is_object())
        {
            for (const auto& [kind, fitted] : others->items())
            {
                std::vector<std::string>& slots = state.ships[kind];
                for (const nlohmann::json& module : fitted.is_array() ? fitted : nlohmann::json::array())
                {
                    slots.push_back(module.is_string() ? module.get<std::string>() : std::string());
                }
            }
        }
        state.suitParts = ReadStrings(json, "suitParts");
        state.gunParts = ReadStrings(json, "gunParts");
        state.gunsFitted = ReadMap<std::string>(json, "gunsFitted");
        for (const nlohmann::json& each : json.value("shuttleKit", nlohmann::json::array()))
        {
            if (each.is_object() && each.value("count", 0) > 0 && state.shuttleKit.size() < static_cast<size_t>(CampaignState::kShuttleSpaces))
            {
                state.shuttleKit.push_back({each.value("item", std::string()), each.value("count", 0), each.value("rounds", -1), each.value("reserve", -1), each.value("side", -1)});
            }
        }
        state.ownedModules = ReadMap<int>(json, "ownedModules");
        if (!json.contains("ownedModules"))
        {
            // Before modules were owned and did something by themselves
            for (const std::string& module : state.modules)
            {
                if (!module.empty())
                {
                    ++state.ownedModules[module];
                }
            }
            for (const char* upgrade : {"medbay", "fabricator"})
            {
                if (const auto fitted = state.upgrades.find(upgrade); fitted != state.upgrades.end() && --fitted->second <= 0)
                {
                    state.upgrades.erase(fitted);
                }
            }
        }
        if (const auto colors = json.find("colors"); colors != json.end() && colors->is_object())
        {
            const auto pattern = colors->find("pattern");
            state.colors.pattern = pattern != colors->end() && pattern->is_number_integer() ? pattern->get<int>() : 0;
            state.colors.primary = ReadVec3(*colors, "primary", state.colors.primary);
            state.colors.secondary = ReadVec3(*colors, "secondary", state.colors.secondary);
            state.colors.accent = ReadVec3(*colors, "accent", state.colors.accent);
            // Saved with an earlier default that nobody chose
            const Colors defaults;
            const bool oldLight = glm::distance(state.colors.primary, glm::vec3(0.78f, 0.78f, 0.76f)) < 0.01f &&
                                  glm::distance(state.colors.secondary, glm::vec3(0.16f, 0.17f, 0.18f)) < 0.01f;
            const bool oldDark = glm::distance(state.colors.primary, glm::vec3(0.14f, 0.145f, 0.15f)) < 0.01f &&
                                 glm::distance(state.colors.secondary, glm::vec3(0.06f, 0.065f, 0.07f)) < 0.01f;
            if (oldLight || oldDark)
            {
                state.colors.primary = defaults.primary;
                state.colors.secondary = defaults.secondary;
            }
            // The ship's, where she had none of her own yet
            state.colors.shuttleHull = ReadVec3(*colors, "shuttleHull", state.colors.primary);
            state.colors.shuttleTrim = ReadVec3(*colors, "shuttleTrim", state.colors.secondary);
        }
        if (const auto plan = json.find("plan"); plan != json.end() && plan->is_object())
        {
            state.plan.set = plan->value("set", false);
            state.plan.toSystem = plan->value("toSystem", false);
            state.plan.system = plan->value("system", uint64_t{0});
            state.plan.body = plan->value("body", -1);
            state.plan.region = plan->value("region", -1);
        }
        if (const auto location = json.find("location"); location != json.end() && location->is_object())
        {
            state.system = location->value("system", uint64_t{0});
            state.body = location->value("body", -1);
            state.region = location->value("region", -1);
            state.landed = location->value("landed", false);
            state.pad = std::clamp(location->value("pad", 0), 0, 63);
            state.doorOpen = location->value("doorOpen", false);
        }
        if (const auto travel = json.find("travel"); travel != json.end() && travel->is_object())
        {
            state.travel.underway = travel->value("underway", false);
            state.travel.position = ReadVec3D(*travel, "position", glm::dvec3(0.0));
            state.travel.velocity = ReadVec3(*travel, "velocity", glm::vec3(0.0f));
            state.travel.target = travel->value("target", -1);
            state.travel.region = travel->value("region", -1);
            state.travel.interstellar = travel->value("interstellar", false);
            state.travel.toSystem = travel->value("toSystem", uint64_t{0});
            state.travel.onward = travel->value("onward", -1);
            state.travel.fromGalaxy = ReadVec3(*travel, "fromGalaxy", glm::vec3(0.0f));
            state.travel.toGalaxy = ReadVec3(*travel, "toGalaxy", glm::vec3(0.0f));
            state.travel.departed = travel->value("departed", 0.0);
            state.travel.duration = travel->value("duration", 0.0f);
            state.travel.from = travel->value("from", -1);
            state.travel.setOut = travel->value("setOut", 0.0);
            state.travel.departWay = ReadVec3(*travel, "departWay", glm::vec3(0.0f));
            state.travel.orbitOut = ReadVec3(*travel, "orbitOut", glm::vec3(0.0f));
            state.travel.orbitSince = travel->value("orbitSince", 0.0);
            state.travel.overFrom = ReadVec3(*travel, "overFrom", glm::vec3(0.0f));
            state.travel.overAt = ReadVec3(*travel, "overAt", glm::vec3(0.0f));
            state.travel.overVia = ReadVec3(*travel, "overVia", glm::vec3(0.0f));
            state.travel.overSince = travel->value("overSince", 0.0);
            state.travel.overSeconds = travel->value("overSeconds", 0.0f);
        }
        for (const auto& [key, bits] : ReadMap<int>(json, "known"))
        {
            state.known[key] = static_cast<uint8_t>(bits);
        }
        if (const auto changes = json.find("regionChanges"); changes != json.end() && changes->is_object())
        {
            for (const auto& [key, change] : changes->items())
            {
                state.regionChanges[key] = change;
            }
        }
        if (const auto entries = json.find("log"); entries != json.end() && entries->is_array())
        {
            for (const auto& item : *entries)
            {
                if (!item.is_object())
                {
                    continue;
                }
                LogEntry entry;
                entry.id = item.value("id", 0u);
                entry.kind = item.value("kind", std::string());
                entry.subject = item.value("subject", std::string());
                entry.title = item.value("title", std::string());
                entry.text = item.value("text", std::string());
                entry.time = item.value("time", 0.0);
                entry.important = item.value("important", false);
                entry.pinned = item.value("pinned", false);
                if (const auto links = item.find("links"); links != item.end() && links->is_array())
                {
                    for (const auto& link : *links)
                    {
                        if (link.is_number_unsigned())
                        {
                            entry.links.push_back(link.get<uint32_t>());
                        }
                    }
                }
                state.log.push_back(entry);
            }
        }
        state.nextLogId = json.value("nextLogId", 1u);
        for (const LogEntry& entry : state.log)
        {
            state.nextLogId = std::max(state.nextLogId, entry.id + 1);
        }
        if (const auto story = json.find("story"); story != json.end() && story->is_object())
        {
            state.story = *story;
        }
        state.storyComplete = json.value("storyComplete", false);
        state.cargo = ReadMap<int>(json, "cargo");
        for (const auto& [gone, value] : {std::pair{"res_ice", 12}, std::pair{"res_salts", 15}, std::pair{"res_sulfur", 22}, std::pair{"res_rare_earth", 52}})
        {
            if (const auto held = state.cargo.find(gone); held != state.cargo.end())
            {
                state.credits += static_cast<int64_t>(value) * std::max(held->second, 0);
                state.cargo.erase(held);
            }
            state.studied.erase(gone);
        }
        if (const auto held = state.stock.find("air_canister"); held != state.stock.end())
        {
            state.credits += static_cast<int64_t>(80) * std::max(held->second, 0);
            state.stock.erase(held);
        }
        if (const auto list = json.find("contracts"); list != json.end() && list->is_array())
        {
            for (const auto& item : *list)
            {
                if (!item.is_object())
                {
                    continue;
                }
                Contract contract;
                contract.id = item.value("id", 0u);
                contract.system = item.value("system", uint64_t{0});
                contract.body = item.value("body", -1);
                contract.region = item.value("region", -1);
                contract.kind = item.value("kind", std::string());
                contract.reward = item.value("reward", int64_t{0});
                contract.offered = item.value("offered", 0.0);
                contract.done = item.value("done", 0.0);
                contract.status = static_cast<Contract::Status>(std::clamp(item.value("status", 0), 0, 3));
                contract.set = item.value("set", -1);
                contract.until = item.value("until", 0.0);
                contract.thing = item.value("thing", std::string());
                contract.bonus = item.value("bonus", std::string());
                contract.bonusPay = item.value("bonusPay", int64_t{0});
                contract.after = item.value("after", std::string());
                state.contracts.push_back(contract);
            }
        }
        state.nextContractId = json.value("nextContractId", 1u);
        for (const Contract& contract : state.contracts)
        {
            state.nextContractId = std::max(state.nextContractId, contract.id + 1);
        }
        state.setContractsDone = json.value("setContractsDone", 0);
        state.nextOfferAt = json.value("nextOfferAt", 0.0);
        if (const auto report = json.find("debrief"); report != json.end() && report->is_object())
        {
            Debrief& d = state.debrief;
            d.any = report->value("any", false);
            d.system = report->value("system", uint64_t{0});
            d.body = report->value("body", -1);
            d.region = report->value("region", -1);
            d.kind = report->value("kind", std::string());
            d.success = report->value("success", false);
            d.crew = report->value("crew", uint8_t{0});
            d.aboard = report->value("aboard", uint8_t{0});
            d.paid = report->value("paid", int64_t{0});
            d.extra = report->value("extra", int64_t{0});
            d.kit = report->value("kit", int64_t{0});
            d.kitBack = report->value("kitBack", 0);
            d.fee = report->value("fee", int64_t{0});
            d.part = report->value("part", std::string());
            d.bonus = report->value("bonus", int64_t{0});
            d.term = report->value("term", std::string());
            d.thing = report->value("thing", std::string());
            d.contract = report->value("contract", 0u);
            d.time = report->value("time", 0.0);
            if (const auto entries = report->find("entries"); entries != report->end() && entries->is_array())
            {
                for (const auto& entry : *entries)
                {
                    if (entry.is_number_unsigned())
                    {
                        d.entries.push_back(entry.get<uint32_t>());
                    }
                }
            }
        }
        for (const auto& [key, value] : json.items())
        {
            if (KnownKeys().count(key) == 0)
            {
                state.extra[key] = value;
            }
        }
    }
    catch (const std::exception& exception)
    {
        if (error != nullptr)
        {
            *error = exception.what();
        }
        return false;
    }
    // Saved before jobs were kept: what its log says of them
    if (!json.contains("history"))
    {
        for (const LogEntry& entry : state.log)
        {
            const size_t count = entry.text.rfind(". ");
            Job job{entry.time, entry.title};
            if (entry.kind != "expedition" || count == std::string::npos || std::sscanf(entry.text.c_str() + count, ". %d of %d back aboard", &job.back, &job.crew) != 2)
            {
                continue;
            }
            for (const LogEntry& other : state.log)
            {
                long long paid = 0;
                if (other.kind == "contract" && other.subject == entry.subject && other.time == entry.time && std::sscanf(other.text.c_str(), "Done. Paid %lld", &paid) == 1)
                {
                    job.done = true;
                    job.paid = paid;
                }
            }
            state.history.push_back(job);
        }
    }
    out = std::move(state);
    return true;
}

CampaignState CampaignState::Begin(const std::string& campaignName, uint64_t seed, Universe& universe)
{
    CampaignState state;
    state.name = campaignName;
    state.universeSeed = seed;
    state.credits = kStartingCredits;
    state.system = universe.Home().Packed();
    const StarSystem* home = universe.System(universe.Home());
    if (home == nullptr)
    {
        return state;
    }
    // Landed at the settled world's hub
    state.body = home->hub;
    state.region = -1;
    state.travel.region = home->hubRegion;
    state.landed = home->hubRegion >= 0;
    state.pad = static_cast<int>((state.universeSeed ^ state.universeSeed >> 17) % 12u);
    // Its door open
    state.doorOpen = state.landed;
    // It is morning there
    if (state.landed)
    {
        const Body& world = home->bodies[static_cast<size_t>(home->hub)];
        const glm::vec2 place = world.regions[static_cast<size_t>(home->hubRegion)].latLon;
        float bestScore = 1.0e9f;
        for (int i = 0; i < 120; ++i)
        {
            const double t = static_cast<double>(world.day) * static_cast<double>(i) / 120.0;
            const float height = home->SunHeight(world.index, place, t);
            const bool rising = home->SunHeight(world.index, place, t + world.day * 0.01) > height;
            const float score = std::abs(height - 0.4f) + (rising ? 0.0f : 1.0f);
            if (score < bestScore)
            {
                bestScore = score;
                state.clock = t;
            }
        }
    }
    state.Learn(home->id.Packed(), -1, kKnownVisited);
    // What CIRRA already has on file
    for (const Body& body : home->bodies)
    {
        uint8_t bits = kKnownRecords;
        if (body.index == home->hub)
        {
            bits |= kKnownVisited;
        }
        state.Learn(home->id.Packed(), body.index, bits);
    }
    // The systems round it, within reach of the first upgraded drive
    for (const SystemId& id : universe.Near(universe.SystemPosition(universe.Home()), kRecordsReach))
    {
        const StarSystem* near = universe.System(id);
        if (near == nullptr || id.Packed() == home->id.Packed())
        {
            continue;
        }
        state.Learn(id.Packed(), -1, kKnownRecords);
        for (const Body& body : near->bodies)
        {
            state.Learn(id.Packed(), body.index, kKnownRecords);
        }
    }
    return state;
}

} // namespace pred
