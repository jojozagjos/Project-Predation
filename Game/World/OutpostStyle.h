#pragma once

#include <map>
#include <string>
#include <vector>

namespace pred
{
struct OutpostStyle
{
    bool mark = false;
    bool standard = false;
    bool abandoned = false;
    bool station = false; // out in space (StationPort)
    float lit = 1.0f;
    std::string operations = "OPERATIONS";
    std::vector<std::string> blocks{"STORAGE", "WORKSHOP", "CREW QUARTERS", "MAINTENANCE", "POWER"};
    std::vector<std::string> sheds{"HANGAR", "VEHICLE BAY", "WORKSHOP"};
    std::vector<std::string> habitats{"HABITAT", "CREW QUARTERS"};
    std::vector<std::string> tanks{"FUEL", "WATER"};
    std::string comms = "COMMS";
    std::map<std::string, float> uses;
    bool operator==(const OutpostStyle& other) const = default;
};

} // namespace pred
