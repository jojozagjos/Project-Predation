#pragma once

#include "Game/Campaign/Universe.h"

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pred
{
// Everything a campaign has that is not made from a seed
struct CampaignState
{
    static constexpr int kVersion = 1;

    // What is known about a body, a bit each
    enum Knowledge : uint8_t
    {
        kKnownRecords = 1 << 0, // the Company's or others' records of it
        kKnownVisited = 1 << 3  // somebody has stood on it
    };

    // The ship's colours
    struct Colors
    {
        glm::vec3 primary{0.26f, 0.27f, 0.285f};
        glm::vec3 secondary{0.09f, 0.095f, 0.1f};
        glm::vec3 accent{0.92f, 0.52f, 0.14f};
        int pattern = 0; // how they lie on the ship (HullPattern::kNames)
        // The shuttle's own
        glm::vec3 shuttleHull{0.26f, 0.27f, 0.285f};
        glm::vec3 shuttleTrim{0.09f, 0.095f, 0.1f};
    };

    // An entry in the ship's log
    struct LogEntry
    {
        uint32_t id = 0;
        std::string kind;
        std::string subject;   // what it is about
        std::string title;
        std::string text;
        double time = 0.0;     // on the campaign's clock
        bool important = false;
        bool pinned = false;
        std::vector<uint32_t> links;
    };

    // A contract
    struct Contract
    {
        enum class Status : uint8_t
        {
            Offered,
            Accepted,
            Done,
            Failed // taken on and the crew wiped out
        };
        bool Closed() const { return status == Status::Done || status == Status::Failed; }
        uint32_t id = 0;
        uint64_t system = 0;
        int body = -1;
        int region = -1;
        std::string kind;
        int64_t reward = 0;
        double offered = 0.0; // on the campaign's clock
        double done = 0.0;
        Status status = Status::Offered;
        int set = -1;
        // When the offer is taken down
        double until = 0.0;
        // Paid in kind besides the credits
        std::string thing;
        // A term to it, paid on top when kept
        std::string bonus;
        int64_t bonusPay = 0;
        // The area whose work it came out of (its designation), where it did
        std::string after;
    };

    // What the last expedition came to, for the debrief
    struct Debrief
    {
        bool any = false;
        uint64_t system = 0;
        int body = -1;
        int region = -1;
        std::string kind;
        bool success = false;
        uint8_t crew = 0;   // who went down, a bit a player
        uint8_t aboard = 0; // and who came back up
        int64_t paid = 0;
        int64_t extra = 0;
        int64_t kit = 0;
        int kitBack = 0;   // How many
        int64_t fee = 0;   // what losing everybody down there cost
        std::string part;
        int64_t bonus = 0;
        std::string term;
        std::string thing;
        uint32_t contract = 0;
        std::vector<uint32_t> entries;
        double time = 0.0;
    };

    // Where the ship is going, while it is under way
    struct Travel
    {
        bool underway = false;
        // Where it is, in astronomical units from the star
        glm::dvec3 position{0.0};
        glm::vec3 velocity{0.0f};
        int target = -1; // a body of the current system
        int region = -1;
        // Between the stars
        bool interstellar = false;
        uint64_t toSystem = 0;
        // A body of it to fly on to once there, without stopping at its edge
        int onward = -1;
        glm::vec3 fromGalaxy{0.0f};
        glm::vec3 toGalaxy{0.0f};
        double departed = 0.0;
        float duration = 0.0f;
        // Setting out from orbit (Travel::AlignSeconds)
        int from = -1;
        double setOut = 0.0;
        glm::vec3 departWay{0.0f};
        // The orbit it is in at a body
        glm::vec3 orbitOut{0.0f};
        double orbitSince = 0.0;
        // Gone round the orbit to be over where the shuttle is to go down
        glm::vec3 overFrom{0.0f};
        glm::vec3 overAt{0.0f};
        glm::vec3 overVia{0.0f};
        double overSince = 0.0;
        float overSeconds = 0.0f;
    };

    int version = kVersion;
    std::string name;
    uint64_t universeSeed = 0;
    double clock = 0.0;      // the campaign's own clock, seconds
    double played = 0.0;     // seconds actually played
    int64_t credits = 0;
    std::string ship = "promise";
    // What is fitted in each of her slots, in order
    std::vector<std::string> modules;
    // How many of a module are fitted
    int Modules(const std::string& key) const;
    // Every other ship that is theirs, and what was left in her slots
    std::map<std::string, std::vector<std::string>> ships;
    std::map<std::string, int> ownedModules;
    // The suit parts, patterns and visors they have bought
    std::vector<std::string> suitParts;
    // Fittings bought for the guns ("suppressor:sidearm"), and which gun has which on
    std::vector<std::string> gunParts;
    std::map<std::string, std::string> gunsFitted;
    // What is in the shuttle's own locker, a space each
    static constexpr int kShuttleSpaces = 8;
    struct Kept
    {
        std::string item;
        int count = 0;
        // A gun's, as it was put away (Inventory::Slot)
        int rounds = -1;
        int reserve = -1;
        int side = -1;
    };
    std::vector<Kept> shuttleKit;
    // A job they went down to, however it went
    struct Job
    {
        double time = 0.0;
        std::string place;
        std::string world;
        std::string work;
        bool done = false;
        int crew = 0;
        int back = 0;
        int64_t paid = 0;
    };
    std::vector<Job> history; // oldest first
    // Whether a ship is theirs
    bool Owns(const std::string& kind) const;
    int Spare(const std::string& module) const;
    static constexpr int64_t kStartingCredits = 500;
    std::map<std::string, int> components;     // special parts, by id, and how many
    std::map<std::string, int> upgrades;       // ship upgrades, by category, at which tier
    Colors colors;
    uint64_t system = 0;
    int body = -1;
    int region = -1;
    // The ship itself on the ground, at the body's landing region travel.region (a hub's landing field)
    bool landed = false;
    // On which of its pads
    int pad = 0;
    // The boarding door, standing at a hub
    bool doorOpen = false;
    Travel travel;
    // A course plotted on the map and not yet flown
    struct Plan
    {
        bool set = false;
        bool toSystem = false;
        uint64_t system = 0;
        int body = -1;
        int region = -1;
    };
    Plan plan;
    std::map<std::string, uint8_t> known;                // by BodyKey
    std::map<std::string, nlohmann::json> regionChanges; // by RegionKey
    std::vector<LogEntry> log;
    std::vector<Contract> contracts;
    uint32_t nextContractId = 1;
    int setContractsDone = 0;
    double nextOfferAt = 0.0;
    Debrief debrief;
    Contract* FindContract(uint32_t id);
    uint32_t nextLogId = 1;
    nlohmann::json story = nlohmann::json::object(); // story flags and progress, by name
    bool storyComplete = false;
    // What is kept aboard between expeditions
    std::map<std::string, int> cargo;
    // The armoury
    std::map<std::string, int> stock;
    bool stocked = false;
    // Whether the crew have put their suits on yet
    bool suited = true;
    // Research: the kinds of sample studied, by resource key, and how many of each
    std::map<std::string, int> studied;
    // What the creatures have learnt of the crew, over the whole campaign (TacticLearner::ToJson)
    nlohmann::json learned = nlohmann::json::object();
    // The moment it was saved at: who was where with what, and the site as far as the work there had got (PredationGameMoment)
    nlohmann::json moment = nlohmann::json::object();
    nlohmann::json extra = nlohmann::json::object();

    // A body's and a region's key
    static std::string BodyKey(uint64_t system, int body);
    static std::string RegionKey(uint64_t system, int body, int region);

    uint8_t Known(uint64_t system, int body) const;
    // Adds to what is known
    bool Learn(uint64_t system, int body, uint8_t bits);
    int Upgrade(const std::string& category) const;
    int Components(const std::string& id) const;

    // A new entry in the log, numbered
    LogEntry& AddLog(const std::string& kind, const std::string& subject, const std::string& title, const std::string& text);

    nlohmann::json ToJson() const;
    // False, with why, when it cannot be read at all
    static bool FromJson(const nlohmann::json& json, CampaignState& out, std::string* error = nullptr);

    // A campaign begun
    static CampaignState Begin(const std::string& name, uint64_t seed, Universe& universe);
    // How far round home CIRRA's records go when a campaign begins (light years)
    static constexpr float kRecordsReach = 15.0f;
};

} // namespace pred
