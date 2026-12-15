#pragma once

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <string_view>

namespace pred
{
// Layered configuration on top of the cvar registry
class Config
{
public:
    struct LoadResult
    {
        bool fileFound = false;
        int applied = 0;
        int pending = 0; // cvar not registered yet
        int errors = 0;  // parse errors or read-only violations
    };

    static LoadResult LoadFile(const std::filesystem::path& file);
    static LoadResult ApplyJson(const nlohmann::json& json, std::string_view sourceName);
    static bool ApplyOverride(std::string_view name, std::string_view value, std::string_view sourceName);

    // Writes every Archive-flagged cvar to the file as nested JSON
    static bool SaveArchive(const std::filesystem::path& file);
    static nlohmann::json ArchiveToJson();
};

} // namespace pred
