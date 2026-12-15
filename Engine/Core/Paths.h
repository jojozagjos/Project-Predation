#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace pred
{
// Well-known directories and asset path resolution
class Paths
{
public:
    static void Init(const char* argv0, const std::filesystem::path& assetsOverride = {});

    static const std::filesystem::path& ExecutableDir();
    static const std::filesystem::path& AssetsRoot();
    static const std::filesystem::path& UserDataDir();
    // Where the player.s own key bindings live, beside their settings
    static std::filesystem::path UserBindings();
    static const std::vector<std::filesystem::path>& SearchRoots();

    static void AddSearchRoot(const std::filesystem::path& root);

    // Finds the first existing file for an asset-relative path such as "Config/defaults.json"
    static std::optional<std::filesystem::path> Resolve(const std::filesystem::path& relative);

    static std::string Describe();
};

} // namespace pred
