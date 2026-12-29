#pragma once

#include "Game/Campaign/Campaign.h"

#include <cstdint>
#include <filesystem>
#include <future>
#include <string>
#include <vector>

namespace pred
{
// One campaign on disk, as the title lists it
struct CampaignSlot
{
    std::string folder; // its folder's name, under the store's root
    std::string name;
    double played = 0.0;
    int64_t credits = 0;
    std::string ship; // its kind
    int jobs = 0;     // finished, and all there have been
    int jobsTried = 0;
    int64_t savedAt = 0; // seconds since 1970, of its newest save
    bool newestIsAutosave = false;
    uint64_t universeSeed = 0;
    uint64_t system = 0;
    int body = -1;
    bool underway = false;
    bool landed = false; // the ship itself on the ground, at a hub
};

// Where campaigns are kept
class CampaignStore
{
public:
    // The default root is Campaigns in the player's own data folder
    explicit CampaignStore(std::filesystem::path root = {});
    ~CampaignStore();

    const std::filesystem::path& Root() const { return m_root; }
    // Every campaign there is, the most recently saved first
    std::vector<CampaignSlot> List() const;
    // A folder name for a new campaign called `name`
    std::string NewFolder(const std::string& name) const;
    // The newest good save of a campaign
    bool Load(const std::string& folder, CampaignState& out, std::string* error = nullptr) const;
    // Saves it, by hand or on the game's own account, without waiting for the disk
    void Save(const std::string& folder, const CampaignState& state, bool autosave);
    bool Saving() const;
    // Waits for any save being written
    std::string Finish();
    // Gone for good
    bool Delete(const std::string& folder) const;

    std::filesystem::path FileFor(const std::string& folder, bool autosave) const;

private:
    std::filesystem::path m_root;
    std::future<std::string> m_pending;
    std::string m_lastError;
};

// Writes `text` to `file` safely
std::string WriteFileSafely(const std::filesystem::path& file, const std::string& text);

} // namespace pred
