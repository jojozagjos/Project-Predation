// The title's campaign pages

#include "Game/MenuKit.h"
#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <string>
#include <utility>

namespace pred
{
namespace
{
constexpr ImVec4 kWarningText{0.90f, 0.55f, 0.35f, 1.0f};

std::string PlayedFor(double seconds)
{
    const int minutes = static_cast<int>(seconds / 60.0);
    if (minutes < 60)
    {
        return std::to_string(minutes) + " min";
    }
    return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
}

std::string SavedOn(int64_t savedAt)
{
    const std::time_t when = static_cast<std::time_t>(savedAt);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &when);
#else
    localtime_r(&when, &local);
#endif
    char text[64] = {};
    std::strftime(text, sizeof(text), "%B %d, %Y, %I:%M %p", &local);
    return text;
}

std::string Thousands(int64_t number)
{
    std::string text = std::to_string(number);
    for (int at = static_cast<int>(text.size()) - 3; at > (number < 0 ? 1 : 0); at -= 3)
    {
        text.insert(static_cast<size_t>(at), ",");
    }
    return text;
}

std::string SavedAgo(int64_t savedAt)
{
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const int64_t ago = std::max<int64_t>(now - savedAt, 0);
    if (ago < 60)
    {
        return "just now";
    }
    if (ago < 3600)
    {
        return std::to_string(ago / 60) + " min ago";
    }
    if (ago < 86400)
    {
        return std::to_string(ago / 3600) + " h ago";
    }
    return ago < 172800 ? std::string("yesterday") : std::to_string(ago / 86400) + " days ago";
}

void Label(const char* text)
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", text);
    ImGui::SameLine(110.0f);
}

} // namespace

std::string PredationGame::WhereIs(uint64_t universeSeed, uint64_t system, int body, bool underway, bool landed)
{
    Universe scratch;
    Universe* universe = &m_universe;
    if (universeSeed != m_universe.Seed() || m_universe.Data() == nullptr)
    {
        scratch.Reset(universeSeed, &m_universeData);
        universe = &scratch;
    }
    const StarSystem* found = universe->System(system);
    if (found == nullptr)
    {
        return "Somewhere uncharted";
    }
    const Body* at = found->Find(body);
    if (underway)
    {
        return at != nullptr ? "Under way to " + at->name : "Under way in " + found->name;
    }
    if (at != nullptr && landed)
    {
        return (at->kind == BodyKind::Station ? "Docked at " : "Landed on ") + at->name;
    }
    return at != nullptr ? (at->kind == BodyKind::Station ? "Alongside " : "In orbit of ") + at->name : "Between the planets of " + found->name;
}

void PredationGame::ReadCampaignSlots()
{
    if (m_campaignSlotsRead)
    {
        return;
    }
    m_campaignSlots = m_campaignStore->List();
    m_campaignSlotsRead = true;
    m_campaignChoice = m_campaignSlots.empty() ? -1 : 0;
    m_campaignSlotShown.clear();
    for (const CampaignSlot& slot : m_campaignSlots)
    {
        SlotShown shown;
        shown.where = WhereIs(slot.universeSeed, slot.system, slot.body, slot.underway, slot.landed && !slot.underway);
        Universe theirs;
        theirs.Reset(slot.universeSeed, &m_universeData);
        if (const StarSystem* system = theirs.System(slot.system))
        {
            shown.system = system->name;
        }
        m_campaignSlotShown.push_back(std::move(shown));
    }
}

void PredationGame::DrawHostingChoice()
{
    // Who can come in
    if (m_titleMode == TitleMode::Multiplayer)
    {
        ImGui::TextDisabled("The join code is in the pause menu.");
    }
}

void PredationGame::PlayChosenCampaign()
{
    std::string error;
    if (!OpenChosenCampaign(error))
    {
        m_titleStatus = "That campaign could not be opened: " + error;
        return;
    }
    // Straight in
    StopSession();
    m_campaignSlotsRead = false;
    m_openWhenPlaying = m_titleMode == TitleMode::Multiplayer;
    StartTheGame();
}

void PredationGame::OpenToMultiplayer()
{
    if (m_sessionMode != SessionMode::Offline || m_screen != Screen::Playing)
    {
        return;
    }
    // Hosting, from here
    m_spawnPoint = m_player.State().position;
    StartHosting();
    if (m_sessionMode != SessionMode::Host)
    {
        return;
    }
    m_inLobby = false;
    m_host.SetStarted(true);
    PRED_LOG_INFO(Network, "Opened the game to others, from the pause menu");
}

void PredationGame::DrawTitleNewCampaign()
{
    Menu::Heading("NEW CAMPAIGN");
    Label("Name");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##campaignname", "Campaign", m_newCampaignName, sizeof(m_newCampaignName));
    Label("Seed");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##campaignseed", "random", m_newCampaignSeed, sizeof(m_newCampaignSeed), ImGuiInputTextFlags_CharsDecimal);
    ImGui::SameLine();
    ImGui::Dummy({0.0f, 0.0f});
    DrawHostingChoice();
    ImGui::Spacing();
    if (Menu::Button("Create", true))
    {
        m_campaignChoice = -1;
        PlayChosenCampaign();
    }
}

void PredationGame::DrawTitleCredits()
{
    struct Section
    {
        std::string title;
        std::vector<std::string> lines;
        std::vector<std::string> names; // in columns
    };
    static const std::vector<Section> kSections = []
    {
        std::vector<Section> sections;
        std::ifstream file(Paths::AssetsRoot() / "Data" / "credits.json");
        const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
        if (data.is_discarded() || !data.contains("sections"))
        {
            PRED_LOG_WARN(Gameplay, "No credits to show: Data/credits.json does not read");
            return sections;
        }
        for (const nlohmann::json& each : data["sections"])
        {
            sections.push_back({each.value("title", std::string()), each.value("lines", std::vector<std::string>()), each.value("names", std::vector<std::string>())});
        }
        return sections;
    }();
    Menu::Heading("CREDITS");
    const float foot = ImGui::GetFrameHeightWithSpacing() * 1.7f;
    if (ImGui::BeginChild("##credits", {0.0f, -foot}))
    {
        for (const Section& section : kSections)
        {
            Menu::Section(section.title.c_str());
            for (const std::string& line : section.lines)
            {
                ImGui::TextWrapped("%s", line.c_str());
            }
            constexpr int kColumns = 4;
            if (!section.names.empty() && ImGui::BeginTable(section.title.c_str(), kColumns))
            {
                for (const std::string& name : section.names)
                {
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(name.c_str());
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
        }
    }
    ImGui::EndChild();
    if (Menu::Button("Back"))
    {
        m_titlePage = TitlePage::Root;
    }
}

void PredationGame::DrawTitleLoadCampaign()
{
    ReadCampaignSlots();
    Menu::Heading("LOAD CAMPAIGN");
    constexpr float kFoot = 74.0f;
    const float high = ImGui::GetContentRegionAvail().y - kFoot;
    const float wide = ImGui::GetContentRegionAvail().x;
    if (m_campaignSlots.empty())
    {
        ImGui::TextDisabled("No saved campaigns.");
        ImGui::Dummy({0.0f, high - ImGui::GetTextLineHeightWithSpacing() * 2.0f});
    }
    else
    {
        // All of them down the left
        constexpr float kCard = 92.0f;
        const float left = std::floor(wide * 0.42f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        const bool list = ImGui::BeginChild("##campaigns", {left, high});
        ImGui::PopStyleVar();
        bool play = false;
        for (size_t i = 0; list && i < m_campaignSlots.size(); ++i)
        {
            const CampaignSlot& slot = m_campaignSlots[i];
            const SlotShown& shown = m_campaignSlotShown[i];
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float across = ImGui::GetContentRegionAvail().x - 6.0f;
            if (ImGui::InvisibleButton("##card", {across, kCard}))
            {
                m_campaignChoice = static_cast<int>(i);
            }
            play = play || (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left));
            const bool chosen = m_campaignChoice == static_cast<int>(i);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(at, {at.x + across, at.y + kCard}, chosen ? IM_COL32(78, 54, 26, 220) : ImGui::IsItemHovered() ? IM_COL32(42, 46, 52, 255) : IM_COL32(24, 28, 32, 255));
            if (chosen)
            {
                draw->AddRectFilled(at, {at.x + 3.0f, at.y + kCard}, Menu::kAmber);
            }
            const ImU32 strong = Menu::kPale;
            const ImU32 weak = chosen ? IM_COL32(196, 190, 182, 255) : Menu::kQuiet;
            draw->PushClipRect(at, {at.x + across - 14.0f, at.y + kCard}, true);
            draw->AddText(Menu::Font(), 24.0f, {at.x + 20.0f, at.y + 14.0f}, strong, slot.name.c_str());
            draw->AddText({at.x + 20.0f, at.y + 45.0f}, weak, shown.where.c_str());
            draw->AddText(Menu::Font(), 16.0f, {at.x + 20.0f, at.y + 66.0f}, weak, ("Saved " + SavedAgo(slot.savedAt)).c_str());
            draw->PopClipRect();
            ImGui::PopID();
        }
        ImGui::EndChild();
        if (play)
        {
            PlayChosenCampaign();
            return;
        }
        ImGui::SameLine(0.0f, 24.0f);
        // Everything about the one picked
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(32.0f, 26.0f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(18, 21, 25, 255));
        const bool about = ImGui::BeginChild("##about", {0.0f, high}, ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if (about && m_campaignChoice >= 0 && m_campaignChoice < static_cast<int>(m_campaignSlots.size()))
        {
            const CampaignSlot& slot = m_campaignSlots[static_cast<size_t>(m_campaignChoice)];
            const SlotShown& shown = m_campaignSlotShown[static_cast<size_t>(m_campaignChoice)];
            Menu::Heading(slot.name.c_str());
            const ShipKind* ship = FindShipKind(slot.ship);
            const std::pair<const char*, std::string> facts[] = {
                {"Location", shown.where},
                {"System", shown.system.empty() ? "Unknown" : shown.system},
                {"Ship", ship != nullptr ? std::string(ship->registered) : "Unknown"},
                {"Credits", Thousands(slot.credits)},
                {"Jobs finished", std::to_string(slot.jobs) + (slot.jobsTried > slot.jobs ? " of " + std::to_string(slot.jobsTried) : std::string())},
                {"Time played", PlayedFor(slot.played)},
                {"Last saved", SavedOn(slot.savedAt)},
                {"Save", slot.newestIsAutosave ? "Autosave" : "Saved by hand"},
            };
            if (ImGui::BeginTable("##facts", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX))
            {
                ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch, 0.34f);
                ImGui::TableSetupColumn("is", ImGuiTableColumnFlags_WidthStretch, 0.66f);
                for (const auto& [what, is] : facts)
                {
                    ImGui::TableNextRow(ImGuiTableRowFlags_None, 38.0f);
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%s", what);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(is.c_str());
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();
    }

    // Along the foot: back at the left, what is done with the one picked at the right
    const bool any = m_campaignChoice >= 0 && m_campaignChoice < static_cast<int>(m_campaignSlots.size());
    constexpr float kWide = 200.0f;
    const float start = ImGui::GetCursorPosX();
    ImGui::Dummy({0.0f, 14.0f});
    if (Menu::Button("Back", false, {kWide, 42.0f}))
    {
        m_titlePage = TitlePage::Root;
        m_titleStatus.clear();
        return;
    }
    if (!m_titleStatus.empty())
    {
        ImGui::SameLine();
        ImGui::TextColored(kWarningText, "%s", m_titleStatus.c_str());
    }
    ImGui::BeginDisabled(!any);
    ImGui::SameLine(start + wide - kWide * 2.0f - ImGui::GetStyle().ItemSpacing.x);
    if (Menu::Button("Delete", false, {kWide, 42.0f}))
    {
        ImGui::OpenPopup("##deletecampaign");
    }
    ImGui::SameLine();
    const bool pressed = Menu::Button("Play", true, {kWide, 42.0f});
    ImGui::EndDisabled();
    if (any)
    {
        const CampaignSlot slot = m_campaignSlots[static_cast<size_t>(m_campaignChoice)];
        if (Menu::Confirm("##deletecampaign", ("Delete " + slot.name + "?").c_str(),
                          PlayedFor(slot.played) + " played, " + Thousands(slot.credits) + " credits. Its save and its autosave are both removed, and cannot be brought back.", "Delete") == 1)
        {
            m_campaignStore->Delete(slot.folder);
            m_campaignSlotsRead = false;
            return;
        }
    }
    if (pressed)
    {
        PlayChosenCampaign();
    }
}

void PredationGame::DrawLobby()
{
    if (m_joinTransport != nullptr)
    {
        Menu::Heading("JOINING");
        switch (m_lobby.Status())
        {
        case LobbyClient::State::Punching:
            ImGui::Text("Found \"%s\". Connecting to the host...", m_lobby.LobbyName().c_str());
            break;
        case LobbyClient::State::Failed:
            ImGui::TextColored(kWarningText, "%s", m_lobby.Message().c_str());
            break;
        default:
            ImGui::TextUnformatted("Looking for that game...");
            break;
        }
        ImGui::Spacing();
        if (Menu::Button("Back"))
        {
            StopSession();
        }
        return;
    }

    const bool hosting = m_sessionMode == SessionMode::Host;
    // Whose game, and which campaign
    Menu::Heading("LOBBY");
    if (m_campaignOpen)
    {
        ImGui::TextUnformatted(m_campaign.name.c_str());
        ImGui::TextDisabled("%s   %lld credits   %s", WhereIs(m_campaign.universeSeed, m_campaign.system, m_campaign.travel.underway ? m_campaign.travel.target : m_campaign.body,
                                                              m_campaign.travel.underway, ShipLanded()).c_str(),
                            static_cast<long long>(m_campaign.credits), PlayedFor(m_campaign.played).c_str());
        if (!hosting)
        {
            ImGui::TextDisabled("%s's campaign", m_client.NameOf(0).c_str());
        }
    }
    else if (!hosting)
    {
        ImGui::Text("%s's game", m_client.NameOf(0).c_str());
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::BeginTable("##lobbycolumns", hosting ? 2 : 1, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        DrawLobbyPlayers();
        if (hosting)
        {
            ImGui::TableNextColumn();
            DrawInvite();
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    DrawLobbyRules();
    ImGui::Spacing();

    if (hosting)
    {
        if (Menu::Button("Start", true))
        {
            StartTheGame();
            return;
        }
        ImGui::Spacing();
        if (Menu::Button("Close the lobby"))
        {
            StopSession();
            CloseCampaign();
            m_titlePage = TitlePage::Root;
        }
    }
    else
    {
        ImGui::TextDisabled("Waiting for %s to start the game...", m_client.NameOf(0).c_str());
        ImGui::Spacing();
        if (Menu::Button("Leave"))
        {
            StopSession();
            m_titlePage = TitlePage::Browse;
        }
    }

    if (!m_titleStatus.empty())
    {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kWarningText, "%s", m_titleStatus.c_str());
        ImGui::PopTextWrapPos();
    }
}

void PredationGame::ContinueCampaign()
{
    ReadCampaignSlots();
    if (m_campaignSlots.empty())
    {
        m_titlePage = TitlePage::NewCampaign;
        return;
    }
    m_campaignChoice = 0;
    PlayChosenCampaign();
}

} // namespace pred
