#pragma once

#include "Game/Mission/Mission.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace pred
{
// What a deployment is for, as data (Assets/Data/missions.json)
namespace Objectives
{
enum class Kind : uint8_t
{
    RestorePower,
    Download,     // work the terminal
    Carry,        // back to the shuttle with it or with it done
    Readings,     // work each of the mission's markers
    Code,
    Repair,       // a faulted terminal's supply box mended
    Route,
    Setup,
    Board,
    Unit,
    Fuel,
    Prime,        // its pump primed by hand
    Valves,       // its valves set to the line-up on their plate
    Parts,
    Aim,          // and aimed as its plate says and switched on
    Cores
};

struct StepDef
{
    std::string id;
    Kind kind = Kind::Download;
    std::vector<std::string> after; // the steps done before it opens
    std::string text;
    std::string hint;               // a line under it while it is open
    std::string hintNoMap;
    bool onlyWhenPowerOut = false;
    bool onlyWhenSecured = false;
    bool onlyWhenFaulted = false;
    bool onlyWhenFeedCut = false;
    bool onlyAtTerminal = false;
    bool onlyWhenPull = false;
    bool onlyWhenDamaged = false;
    bool onlyWhenArchive = false;
    bool notWhenArchive = false;
    bool notAtPulledRack = false;
    bool onlyWhenChain = false;
    bool learntAtTerminal = false;
    // While it is under way
    std::string working;
    std::string paused;
};

struct Template
{
    std::string id;
    std::string name;
    std::vector<StepDef> steps;
    // What the briefing's screen lists as the objective, a line a step
    std::vector<std::string> brief;
    // In place of those where the mission is done another way
    std::map<std::string, std::vector<std::string>> briefVariants;
    std::string done;
    std::string failed;
};

struct Library
{
    std::vector<Template> templates;

    bool LoadFromFile(const std::filesystem::path& file, std::string* error = nullptr);
    bool LoadFromString(const std::string& text, std::string* error = nullptr);
    const Template* Find(const std::string& id) const;
};

// A template laid over one mission
struct Step
{
    const StepDef* def = nullptr;
    std::vector<int> after;
    bool done = false;
    bool known = true;
};

struct Graph
{
    const Template* source = nullptr;
    std::vector<Step> steps;

    // The steps open now, in the template's order
    std::vector<int> Open() const;
    bool Complete() const;
};

// Its steps for this mission
Graph Lay(const Template& source, const MissionPlan& plan);
void Update(Graph& graph, const MissionState& state, bool foundNoPower);
// What the crew is told for a step, and the line under it
std::string TextOf(const Step& step);
std::string HintOf(const Step& step, const MissionPlan& plan);
// The template a mission of this kind is laid from (its id in missions.json)
const char* TemplateFor(MissionPlan::Kind kind);
// How this mission is done, where its kind is done more than one way
std::string VariantOf(const MissionPlan& plan);
// The lines the briefing shows for it
const std::vector<std::string>& BriefFor(const Template& source, const std::string& variant);

} // namespace Objectives

} // namespace pred
