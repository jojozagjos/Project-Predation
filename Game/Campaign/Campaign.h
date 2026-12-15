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

// Everything a campaign has that is not made from a seed: what the crew has, has found and has done.
//
// The universe is not in it (Universe makes that again from `universeSeed`), and neither is any landing region as
// built -- only what has been changed in one, by the region's key. So a save is small however far the crew has been,
// and the host sends this, not a world.
//
// Kept as plain data with a JSON form, and the JSON form is the save file. Anything a newer game wrote that this one
// does not know is kept in `extra` and written back, so a save is never quietly cut down by an older game; a version
// number lets a newer game bring an older save up to date.
struct CampaignState
{
    static constexpr int kVersion = 1;

    // What is known about a body, a bit each; more bits are knowing more.
    enum Knowledge : uint8_t
    {
        kKnownRecords = 1 << 0, // the Company's or others' records of it
        kKnownVisited = 1 << 3  // somebody has stood on it
    };

    // The ship's colours: its main hull, the trim, and the small accents.
    struct Colors
    {
        glm::vec3 primary{0.26f, 0.27f, 0.285f};
        glm::vec3 secondary{0.09f, 0.095f, 0.1f};
        glm::vec3 accent{0.92f, 0.52f, 0.14f};
    };

    // An entry in the ship's log: something found or learnt, kept so nobody has to write it down.
    struct LogEntry
    {
        uint32_t id = 0;
        std::string kind;      // "planet", "region", "poi", "signal", "clue", "record", "lead", ...
        std::string subject;   // what it is about: a body or region key (BodyKey, RegionKey), or empty
        std::string title;
        std::string text;
        double time = 0.0;     // on the campaign's clock
        bool important = false;
        bool pinned = false;
        std::vector<uint32_t> links; // other entries it is connected to
    };

    // A contract (Phase 4): work at a landing area -- its mission -- and what it pays, offered at the ship's terminal, taken on
    // there (which plots the course) and paid once done. The first few are set ones in the home system, the same in every
    // campaign (Contracts::Rules::set; `set` is its place in that list, -1 for any other).
    struct Contract
    {
        enum class Status : uint8_t
        {
            Offered,
            Accepted,
            Done,
            Failed // taken on and the crew wiped out (or left without it done): over, unpaid
        };
        bool Closed() const { return status == Status::Done || status == Status::Failed; }
        uint32_t id = 0;
        uint64_t system = 0;
        int body = -1;
        int region = -1;
        std::string kind; // its mission's template (Objectives::TemplateFor): "download_data", "restore", "survey", "signal"
        int64_t reward = 0;
        double offered = 0.0; // on the campaign's clock
        double done = 0.0;
        Status status = Status::Offered;
        int set = -1;
        // When the offer is taken down, not taken on by then (the campaign's clock; 0: never).
        double until = 0.0;
        // Paid in kind besides the credits: "part:<key>" (components) or "module:<key>" (ownedModules). Empty: credits only.
        std::string thing;
        // A term to it, paid on top when kept: "quick", "quiet" or "unhurt" (Contracts::Rules::bonuses), and what it pays.
        std::string bonus;
        int64_t bonusPay = 0;
        // The area whose work it came out of (its designation), where it did: a lead with money on it.
        std::string after;
    };

    // What the last expedition came to, for the debrief: where it went and its mission, whether that was done, who went down and
    // who came back, what was paid and for which contract, and what it added to the log (leads among them).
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
        int64_t extra = 0; // and what the optional goal paid (MissionPlan::extra), on top
        int64_t kit = 0;   // and what a survey's markers brought back aboard paid (Phase 6), on top
        int kitBack = 0;   // (how many)
        int64_t fee = 0;   // what losing everybody down there cost (Phase 8)
        std::string part;  // a part for the ship's upgrades found and brought back (Phase 8), by key
        int64_t bonus = 0; // what the contract's term paid, kept (in `paid` as well)
        std::string term;  // and which term it was, kept or not
        std::string thing; // what the contract paid in kind (Contract::thing)
        std::vector<std::string> firsts; // the milestones it reached (Firsts), by key
        uint32_t contract = 0;
        std::vector<uint32_t> entries;
        double time = 0.0;
    };

    // Where the ship is going, while it is under way: where it is now in the system (astronomical units from the
    // star), how fast and which way, and what it is heading for.
    struct Travel
    {
        bool underway = false;
        // Where it is, in astronomical units from the star: in double, since closing the last of the way to a small moon an
        // astronomical unit out is a step a float there cannot take.
        glm::dvec3 position{0.0};
        glm::vec3 velocity{0.0f};
        int target = -1; // a body of the current system
        // Where to go down on the body it is at or heading for: one of its landing regions, or -1 for none chosen.
        int region = -1;
        // Between the stars: the system it is heading for, where in the galaxy it set out from and where that is (light
        // years), and when it set out and how long the crossing takes (the campaign's clock).
        bool interstellar = false;
        uint64_t toSystem = 0;
        // And a body of it to fly on to once there, without stopping at its edge (-1, none: the ship waits there).
        int onward = -1;
        glm::vec3 fromGalaxy{0.0f};
        glm::vec3 toGalaxy{0.0f};
        double departed = 0.0;
        float duration = 0.0f;
        // Setting out from orbit (Travel::AlignSeconds): the body it left, when, and the way from it to where it is going;
        // -1 once it is clear of it.
        int from = -1;
        double setOut = 0.0;
        glm::vec3 departWay{0.0f};
        // The orbit it is in at a body: out from the body's middle when it came into orbit, and when (none set: the day
        // side, from then). The same on every machine, so everybody sees the same world below.
        glm::vec3 orbitOut{0.0f};
        double orbitSince = 0.0;
        // Gone round the orbit to be over where the shuttle is to go down, and held over it as the world turns: where over the
        // globe it set off from and where it is going (unit, in the body's own frame; `overAt` none, nought), when, and how long
        // the move takes (Travel::MoveOver).
        glm::vec3 overFrom{0.0f};
        glm::vec3 overAt{0.0f};
        // And which way it was going as it set off (along the globe at overFrom), so it goes on that way and turns towards the
        // place as it goes, not round to face it first (nought: straight for it).
        glm::vec3 overVia{0.0f};
        double overSince = 0.0;
        float overSeconds = 0.0f;
    };

    int version = kVersion;
    std::string name;
    uint64_t universeSeed = 0;
    double clock = 0.0;      // the campaign's own clock, seconds: what the planets turn by
    double played = 0.0;     // seconds actually played
    int64_t credits = 0;
    std::string ship = "promise"; // which ship the crew has (ShipKind::id: the starter until another is bought at a yard)
    // What is fitted in each of her slots, in order (ArmouryRules::Module::key; empty: nothing, the compartment sealed). Never longer
    // than she has slots.
    std::vector<std::string> modules;
    // How many of a module are fitted.
    int Modules(const std::string& key) const;
    // Every other ship that is theirs, and what was left in her slots: one bought is kept (you, 2026-12-14), and taken out again at any
    // yard as she was.
    std::map<std::string, std::vector<std::string>> ships;
    // The modules they have bought, by key, and how many of each, fitted or not. Fitting one and taking it out again costs nothing, and
    // one does for every ship: whichever is flown has it.
    std::map<std::string, int> ownedModules;
    // The suit parts, patterns and visors they have bought (SuitChoice's things: "helmet:1"), everybody's to wear.
    std::vector<std::string> suitParts;
    // How many contracts they have finished near each outpost (by its RegionKey), and in all: what an outpost makes of them
    // (ArmouryRules::Standing).
    std::map<std::string, int> standing;
    int jobs = 0;
    // The milestones reached (Firsts), by key, in the order they were.
    std::vector<std::string> firsts;
    bool HasFirst(const std::string& key) const;
    // Whether a ship is theirs; and how many of a module they have that are in none of her slots.
    bool Owns(const std::string& kind) const;
    int Spare(const std::string& module) const;
    static constexpr int64_t kStartingCredits = 500;
    std::map<std::string, int> components;     // special parts, by id, and how many
    std::map<std::string, int> upgrades;       // ship upgrades, by category, at which tier
    Colors colors;
    // Where the ship is: its system and the body it is at (-1: out between them), and, landed, which region.
    uint64_t system = 0;
    int body = -1;
    int region = -1;
    // The ship itself on the ground, at the body's landing region travel.region (a hub's landing field), rather than in
    // orbit over it.
    bool landed = false;
    // The boarding door, standing at a hub: open or shut. Shut whenever the ship leaves.
    bool doorOpen = false;
    Travel travel;
    // A course plotted on the map and not yet flown: a body of this system (and where on it to go down), or another
    // system. Set out on from the helm (or the map); plotting again replaces it.
    struct Plan
    {
        bool set = false;
        bool toSystem = false;
        uint64_t system = 0;
        int body = -1;
        int region = -1;
    };
    Plan plan;
    std::map<std::string, uint8_t> known;                // by BodyKey: Knowledge bits
    std::map<std::string, nlohmann::json> regionChanges; // by RegionKey: what has been changed there
    std::vector<LogEntry> log;
    std::vector<Contract> contracts;
    uint32_t nextContractId = 1;
    // How many of the set contracts are done, and when the next other one is to be offered (the campaign's clock).
    int setContractsDone = 0;
    double nextOfferAt = 0.0;
    Debrief debrief;
    Contract* FindContract(uint32_t id);
    uint32_t nextLogId = 1;
    nlohmann::json story = nlohmann::json::object(); // story flags and progress, by name
    bool storyComplete = false;
    // What is kept aboard between expeditions: items by id and count.
    std::map<std::string, int> cargo;
    // The armoury (Phase 8, Armoury.h): how many of each thing the crew draws at the locker are in it, by item key, and rounds by
    // "ammo:<weapon item key>". Not yet set in a campaign begun before there was one (`stocked` false): it is given a new one's.
    std::map<std::string, int> stock;
    bool stocked = false;
    // Whether the crew have put their suits on yet: a new one begins in work clothes, the suits in their locker. (One begun before there
    // were any: suited.)
    bool suited = true;
    // Research (Phase 8, FIX 739): the kinds of sample studied (a unit out of the hold each time), by resource key, and how many of
    // each -- once one has been, the charts show which worlds it is found on.
    std::map<std::string, int> studied;
    // What the creatures have learnt of the crew, over the whole campaign (TacticLearner::ToJson): every creature, every kind, every
    // site -- what one finds out, the next uses.
    nlohmann::json learned = nlohmann::json::object();
    nlohmann::json extra = nlohmann::json::object();

    // A body's and a region's key: "system:body" and "system:body:region", the system as its packed number.
    static std::string BodyKey(uint64_t system, int body);
    static std::string RegionKey(uint64_t system, int body, int region);
    // And a key's area again; false where it is not one.
    static bool SplitRegionKey(const std::string& key, uint64_t& system, int& body, int& region);

    uint8_t Known(uint64_t system, int body) const;
    // Adds to what is known; true when that was news.
    bool Learn(uint64_t system, int body, uint8_t bits);
    int Upgrade(const std::string& category) const;
    int Components(const std::string& id) const;

    // A new entry in the log, numbered; returns it. An entry with the same kind and subject and title as one already
    // there is not added again: the one there is returned.
    LogEntry& AddLog(const std::string& kind, const std::string& subject, const std::string& title, const std::string& text);
    LogEntry* FindLog(uint32_t id);

    nlohmann::json ToJson() const;
    // False, with why, when it cannot be read at all; a field it does not have keeps its default.
    static bool FromJson(const nlohmann::json& json, CampaignState& out, std::string* error = nullptr);

    // A campaign begun: its name and seed, the ship landed at home, at the settled world's hub, with what a crew starts
    // with, and what is on the charts known.
    static CampaignState Begin(const std::string& name, uint64_t seed, Universe& universe);
    // How far round home CIRRA's records go when a campaign begins (light years): the systems nearest home are on file.
    static constexpr float kRecordsReach = 15.0f;
};

} // namespace pred
