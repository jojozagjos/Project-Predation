#include "Game/MenuKit.h"
#include "Game/PredationGame.h"
#include "Game/OverlayLayer.h"
#include "Game/PredationGameShared.h"

#include "Engine/Render/DepthConvention.h"
#include "Game/Creature/CreatureTuning.h"

#include "Engine/Core/BuildInfo.h"
#include "Engine/Core/CVar.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Paths.h"
#include "Engine/Core/SystemInfo.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Assets/GltfImport.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/DebugDraw.h"
#include "Engine/Render/Primitives.h"
#include "Game/Weapons/WeaponAppearance.h"
#include "Game/World/TestMap.h"
#include "Game/World/KestrelStation.h"
#include "Game/World/Surfaces.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Platform/Window.h"
#include "Engine/Audio/SoundDesign.h"

#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdlib>
#include <limits>
#include <string>

// The menus: title, pause, settings, key bindings, the lobby's screens and the boot cards

namespace pred
{
namespace
{
// Puts every setting back the way it shipped
void ResetSettingsToDefaults()
{
    for (CVarBase* cvar : CVarRegistry::Instance().All())
    {
        if (cvar != nullptr && cvar->HasFlag(CVarFlags::Archive) && !cvar->HasFlag(CVarFlags::ReadOnly))
        {
            cvar->ResetToDefault();
        }
    }
}

} // namespace

namespace
{
// A settings row
bool BeginSettingsTable(const char* id)
{
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH))
    {
        return false;
    }
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.44f);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 0.56f);
    return true;
}

// What each of the settings a quality sets would be at the one chosen, empty for any other
std::string PresetValue(const char* setting);
float SettingNow(const char* setting);

// What each setting does, in a few plain words, and what it costs
struct SettingHelp
{
    const char* setting;
    const char* text;
    Menu::Cost cost;
};
constexpr SettingHelp kHelp[] = {
    {"r.fullscreen", "Fullscreen fills the screen without a border, so switching to other programs is quick.", Menu::Cost::None},
    {"Window size", "How big the game's window is. The bigger it is, the more there is to draw.", Menu::Cost::Much},
    {"r.vsync", "Waits for the screen before showing each frame. Stops tearing, but holds the frame rate to the screen's own and adds a little delay.", Menu::Cost::None},
    {"r.max_fps", "The most frames drawn in a second. A limit keeps the computer cooler and quieter.", Menu::Cost::None},
    {"r.fov", "How much you see to either side. Wider draws more of the world.", Menu::Cost::Little},
    {"r.exposure", "How bright the picture is.", Menu::Cost::None},
    {"r.contrast", "How far apart dark and light are.", Menu::Cost::None},
    {"Interface size", "How big menus and on-screen text are.", Menu::Cost::None},
    {"ui.colour_safe", "Blue and orange lights in place of green and red.", Menu::Cost::None},
    {"hud.show_fps", "Shows the frame rate in the corner.", Menu::Cost::None},
    {"Quality", "Sets everything below at once.", Menu::Cost::Most},
    {"3D resolution", "How sharp the world is drawn. Menus and text stay sharp. The first thing to lower if the game runs slowly.", Menu::Cost::Most},
    {"Anti-aliasing", "Smooths jagged edges. TAA looks best for its cost. FXAA is cheaper and softer. MSAA is the most expensive, and turns ambient occlusion off.", Menu::Cost::Some},
    {"r.shadow_distance", "How far away things still cast sun shadows.", Menu::Cost::Much},
    {"r.lamp_shadows", "Lights cast shadows indoors.", Menu::Cost::Some},
    {"r.ao", "Darkens corners and the gaps between things.", Menu::Cost::Some},
    {"r.grass", "How thick grass and flowers grow around you.", Menu::Cost::Much},
    {"r.detail", "How much detail far-off things keep.", Menu::Cost::Some},
    {"r.weather", "How many raindrops, snowflakes and dust are drawn.", Menu::Cost::Little},
    {"r.clouds", "Clouds with real depth in place of flat ones.", Menu::Cost::Some},
    {"r.mirrored", "Wet ground, polished floors and metal reflect what is around them.", Menu::Cost::Much},
    {"r.reflections", "Mirrors show the room. Only costs anything near one.", Menu::Cost::Some},
    {"r.beams", "Light shows in dusty or foggy air.", Menu::Cost::Some},
    {"r.bloom", "Bright lights glow at their edges.", Menu::Cost::Little},
    {"r.flare", "The sun flares in the lens when you look at it.", Menu::Cost::None},
    {"r.film_grain", "A fine grain over the picture.", Menu::Cost::None},
    {"audio.volume", "Everything together.", Menu::Cost::None},
    {"audio.effects", "Footsteps, doors, tools, weapons and creatures.", Menu::Cost::None},
    {"audio.ambience", "Wind, rain, machines and rooms.", Menu::Cost::None},
    {"audio.music", "Music.", Menu::Cost::None},
    {"audio.mute_unfocused", "Silent while another window is in front.", Menu::Cost::None},
    {"hud.subtitles", "Shows what is said as text.", Menu::Cost::None},
    {"hud.subtitle_size", "How big that text is.", Menu::Cost::None},
    {"audio.voice", "Crewmates hear you by how near they are.", Menu::Cost::None},
    {"audio.voice_volume", "How loud crewmates are.", Menu::Cost::None},
    {"audio.voice_open_mic", "Talk without holding a key.", Menu::Cost::None},
    {"audio.voice_alone", "Creatures hear your microphone when you play alone. Nothing is recorded or sent.", Menu::Cost::None},
    {"audio.voice_threshold", "How loud you have to be before the microphone opens. The mark on the meter shows where it is.", Menu::Cost::None},
    {"audio.mic_meter", "Shows your microphone's level while you play.", Menu::Cost::None},
    {"audio.voice_device", "Which microphone is used.", Menu::Cost::None},
    {"input.mouse_sensitivity", "How fast the view turns.", Menu::Cost::None},
    {"input.aim_sensitivity", "How fast it turns while aiming, compared to normal.", Menu::Cost::None},
    {"input.invert_y", "Moving the mouse up looks down.", Menu::Cost::None},
    {"input.aim_toggle", "Press once to aim and again to stop.", Menu::Cost::None},
    {"input.sprint_toggle", "Press once to sprint and again to stop.", Menu::Cost::None},
    {"input.crouch_toggle", "Press once to go down and again to get up.", Menu::Cost::None},
    {"input.lean_toggle", "Press once to lean and again to straighten.", Menu::Cost::None},
    {"cam.shake", "How much the view jolts from shots, landings and blasts.", Menu::Cost::None},
    {"cam.head_bob", "How much the view moves with each step.", Menu::Cost::None},
    {"r.calm_flashes", "Steadies failing lights, and softens lightning and muzzle flashes.", Menu::Cost::None},
    {"hud.visor", "The edge of the helmet around the view.", Menu::Cost::None},
    {"hud.crosshair", "The dot in the middle of the screen.", Menu::Cost::None},
    {"game.friendly_fire", "Whether crewmates can hurt each other. The host decides.", Menu::Cost::None},
};

// A setting's row
bool SettingsRow(const char* name, const char* setting = nullptr)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    const char* const key = setting != nullptr ? setting : name;
    if (const auto* help = std::find_if(std::begin(kHelp), std::end(kHelp), [&](const SettingHelp& one) { return std::strcmp(one.setting, key) == 0; }); help != std::end(kHelp))
    {
        ImGui::SameLine();
        Menu::Help(help->text, help->cost);
    }
    bool reset = false;
    if (CVarBase* cvar = setting != nullptr ? CVarRegistry::Instance().Find(setting) : nullptr; cvar != nullptr)
    {
        // Back to what the quality chosen has it at, where that sets it
        const std::string chosen = PresetValue(setting);
        const std::string usual = chosen.empty() ? cvar->GetDefaultString() : chosen;
        const bool moved = chosen.empty() ? !cvar->IsDefault() : std::abs(std::strtof(chosen.c_str(), nullptr) - SettingNow(setting)) > 0.004f;
        if (moved)
        {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, Menu::kAmber);
            const bool back = ImGui::SmallButton("Default");
            ImGui::PopStyleColor();
            if (back)
            {
                SetSetting(setting, usual);
                reset = true;
            }
        }
    }
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1.0f);
    return reset;
}

struct QualityPreset
{
    const char* name;
    float scale; // how big the world is drawn (r.scale)
    float shadowDistance;
    float grass;   // how thick the grass is drawn (r.grass)
    float weather; // how much of what falls is drawn (r.weather)
    bool reflections;
    float reflectionDistance;
    int msaa;
    float ambientOcclusion;
    bool clouds; // whether they are drawn in three dimensions (r.clouds)
    float detail; // how much things further off keep of theirs (r.detail)
    bool mirrored; // smooth floors, metal and water giving back what is round them (r.mirrored)
    bool beams;    // light seen in the air (r.beams)
};

// What each word means, in the settings it sets
constexpr QualityPreset kPresets[] = {
    {"Very low", 0.6f, 24.0f, 0.2f, 0.3f, false, 10.0f, 0, 0.0f, false, 0.5f, false, false},
    {"Low", 0.8f, 40.0f, 0.45f, 0.5f, false, 10.0f, 0, 0.0f, false, 0.65f, false, false},
    {"Medium", 1.0f, 52.0f, 0.7f, 0.75f, true, 18.0f, 0, 0.7f, true, 0.8f, true, false},
    {"High", 1.0f, 64.0f, 1.0f, 1.0f, true, 30.0f, 0, 0.7f, true, 1.0f, true, true},
    {"Ultra", 1.0f, 96.0f, 1.3f, 1.0f, true, 50.0f, 0, 0.7f, true, 1.0f, true, true},
};

struct PresetSetting
{
    const char* setting;
    float value;
};
std::array<PresetSetting, 12> SettingsOf(const QualityPreset& preset)
{
    return {{{"r.scale", preset.scale}, {"r.shadow_distance", preset.shadowDistance}, {"r.grass", preset.grass}, {"r.weather", preset.weather}, {"r.reflections", preset.reflections ? 1.0f : 0.0f},
             {"r.reflection_distance", preset.reflectionDistance}, {"r.msaa", static_cast<float>(preset.msaa)}, {"r.ao", preset.ambientOcclusion}, {"r.clouds", preset.clouds ? 1.0f : 0.0f},
             {"r.detail", preset.detail}, {"r.mirrored", preset.mirrored ? 1.0f : 0.0f}, {"r.beams", preset.beams ? 1.0f : 0.0f}}};
}

std::string SettingText(float value)
{
    return value == std::round(value) ? std::to_string(static_cast<int>(value)) : std::to_string(value);
}

float SettingNow(const char* setting)
{
    const CVarBase* cvar = CVarRegistry::Instance().Find(setting);
    if (cvar == nullptr)
    {
        return 0.0f;
    }
    const std::string text = cvar->GetString();
    return text == "true" ? 1.0f : text == "false" ? 0.0f : std::strtof(text.c_str(), nullptr);
}

// The one the settings are nearest to
const QualityPreset& NearestPreset(bool& exactly)
{
    const QualityPreset* best = &kPresets[3];
    int least = 1000;
    for (const QualityPreset& preset : kPresets)
    {
        int off = 0;
        for (const PresetSetting& one : SettingsOf(preset))
        {
            off += std::abs(SettingNow(one.setting) - one.value) > 0.006f ? 1 : 0;
        }
        if (off < least)
        {
            least = off;
            best = &preset;
        }
    }
    exactly = least == 0;
    return *best;
}

std::string PresetValue(const char* setting)
{
    bool exactly = false;
    for (const PresetSetting& one : SettingsOf(NearestPreset(exactly)))
    {
        if (std::strcmp(one.setting, setting) == 0)
        {
            return SettingText(one.value);
        }
    }
    return {};
}

// Which quality suits this computer's graphics card and the size of its picture
int RecommendedPreset(const SystemInfo::GraphicsCard& card, int high)
{
    const double memory = static_cast<double>(card.memory) / (1024.0 * 1024.0 * 1024.0);
    int best = memory < 1.4 ? 0 : memory < 3.5 ? 1 : memory < 5.5 ? 2 : memory < 11.0 ? 3 : 4;
    // Twice the picture is a step down
    best -= high > 1500 ? (high > 2000 ? 2 : 1) : 0;
    return std::clamp(best, 0, static_cast<int>(std::size(kPresets)) - 1);
}

void ApplyPreset(const QualityPreset& preset)
{
    for (const PresetSetting& one : SettingsOf(preset))
    {
        SetSetting(one.setting, SettingText(one.value));
    }
}

int GetSettingInt(const char* name, int fallback)
{
    return static_cast<int>(GetSettingFloat(name, static_cast<float>(fallback)));
}

} // namespace

namespace
{
// Any key or button, this frame
bool AnyKeyPressed()
{
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key)
    {
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false))
        {
            return true;
        }
    }
    return ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
}

} // namespace

void PredationGame::DrawTitleBrowse()
{
    Menu::Heading("JOIN A GAME");
    ImGui::TextDisabled("Code");
    constexpr float kPaste = 84.0f;
    constexpr float kHigh = 52.0f;
    // As large as the code is where it is given out
    ImGui::PushFont(nullptr, 28.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, (kHigh - 28.0f) * 0.5f));
    ImGui::SetNextItemWidth(-(kPaste + ImGui::GetStyle().ItemSpacing.x));
    const bool entered = ImGui::InputText("##joinwhatever", m_joinInput, sizeof(m_joinInput), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::SameLine();
    if (Menu::Button("Paste", false, {kPaste, kHigh}))
    {
        if (const char* clip = ImGui::GetClipboardText(); clip != nullptr)
        {
            std::string text = clip;
            text.erase(0, text.find_first_not_of(" \t\r\n"));
            text.erase(text.find_last_not_of(" \t\r\n") + 1);
            std::snprintf(m_joinInput, sizeof(m_joinInput), "%s", text.c_str());
        }
    }
    ImGui::TextDisabled("Or the host's address, on the same network.");
    ImGui::Dummy({0.0f, 4.0f});
    const bool ready = m_joinInput[0] != '\0';
    ImGui::BeginDisabled(!ready);
    const bool pressed = Menu::Button("Join", true);
    ImGui::EndDisabled();
    if (ready && (pressed || entered))
    {
        JoinTyped(m_joinInput);
        return;
    }
    if (!m_titleStatus.empty())
    {
        ImGui::TextColored(kWarning, "%s", m_titleStatus.c_str());
    }
}

void PredationGame::DrawInvite()
{
    ImGui::PushTextWrapPos(0.0f);
    Menu::Section("JOIN CODE");
    if (!LobbyServerConfigured())
    {
        ImGui::TextUnformatted("Friends on your network can join with your address, below.");
    }
    else if (m_lobby.Status() == LobbyClient::State::Failed && m_lobby.CodeText().empty())
    {
        ImGui::TextColored(kWarning, "%s", m_lobby.Message().c_str());
    }
    else
    {
        // The whole of the invitation
        m_codeCopiedFor = std::max(m_codeCopiedFor - ImGui::GetIO().DeltaTime, 0.0f);
        if (Menu::Code("##invitecode", m_lobby.CodeText(), "Getting a code...", m_codeCopiedFor > 0.0f ? "Copied" : "Copy"))
        {
            ImGui::SetClipboardText(m_lobby.CodeText().c_str());
            m_codeCopiedFor = 1.5f;
        }
        if (m_lobby.Arriving() > 0)
        {
            ImGui::TextColored({0.90f, 0.80f, 0.45f, 1.0f}, "Somebody is connecting...");
        }
        // Said up front rather than discovered by a friend who cannot get in
        if (!m_lobby.CodeText().empty() && m_lobby.StrictRouter() && m_ports.Status() != PortMapper::State::Open)
        {
            ImGui::TextColored(kWarning, "Your router is strict: some friends may not get through. If so, let one of them host.");
        }
    }

    // The other ways in, folded away
    if (ImGui::TreeNode("Other ways to join"))
    {
        const std::string port = std::to_string(m_hostPort);
        static const std::vector<std::string> here = LocalNetworkAddresses();
        std::string addresses;
        for (const std::string& address : here)
        {
            addresses += (addresses.empty() ? "" : ", ") + address + ":" + port;
        }
        ImGui::TextDisabled("Same network: type %s into the join box.",
                            addresses.empty() ? ("this PC's address:" + port).c_str() : addresses.c_str());
        const std::string outside = m_ports.ExternalAddress();
        if (m_ports.Status() == PortMapper::State::Open && !outside.empty() && !IsInsideAddress(outside))
        {
            ImGui::TextDisabled("Anywhere: %s:%s (your router let the game in).", outside.c_str(), port.c_str());
        }
        ImGui::TreePop();
    }
    ImGui::PopTextWrapPos();
}

void PredationGame::DrawLobbyPlayers()
{
    struct Row
    {
        std::string name;
        bool host = false;
        bool you = false;
    };
    std::vector<Row> rows;
    if (m_sessionMode == SessionMode::Host)
    {
        rows.push_back({PlayerName(), true, true});
        for (const RemotePlayerView& other : m_host.Remotes())
        {
            rows.push_back({other.name, false, false});
        }
    }
    else
    {
        for (const NetClient::KnownPeer& peer : m_client.Peers())
        {
            rows.push_back({peer.name, peer.id == 0, peer.id == LocalPlayerId()});
        }
    }

    Menu::Section(("CREW, " + std::to_string(rows.size()) + " OF " + std::to_string(kMaxPlayers)).c_str());
    // A place for each there can be
    constexpr float kPlace = 32.0f;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < std::max(rows.size(), static_cast<size_t>(kMaxPlayers)); ++i)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x;
        const bool taken = i < rows.size();
        draw->AddRectFilled(at, {at.x + wide, at.y + kPlace}, taken ? IM_COL32(48, 51, 52, 255) : IM_COL32(28, 30, 31, 255));
        const float y = at.y + (kPlace - ImGui::GetFontSize()) * 0.5f;
        if (taken)
        {
            draw->AddRectFilled(at, {at.x + 3.0f, at.y + kPlace}, rows[i].you ? Menu::kAmber : IM_COL32(86, 96, 102, 255));
            draw->AddText({at.x + 14.0f, y}, Menu::kPale, rows[i].name.empty() ? "someone" : rows[i].name.c_str());
            const char* const role = rows[i].host ? "Host" : "";
            draw->AddText({at.x + wide - ImGui::CalcTextSize(role).x - 12.0f, y}, Menu::kQuiet, role);
        }
        else
        {
            draw->AddText({at.x + 14.0f, y}, IM_COL32(84, 92, 98, 255), "Empty");
        }
        ImGui::Dummy({wide, kPlace - 5.0f});
    }
}

// The key list, and the whole of rebinding
void PredationGame::DrawKeyBindings()
{
    struct Row
    {
        const char* action;
        const char* label;
    };
    static constexpr Row kRows[] = {
        {nullptr, "MOVING"},
        {"move_forward", "Forward"},
        {"move_back", "Back"},
        {"move_left", "Left"},
        {"move_right", "Right"},
        {"jump", "Jump"},
        {"sprint", "Sprint"},
        {"walk", "Walk"},
        {"crouch", "Crouch"},
        {"prone", "Go prone"},
        {"lean_left", "Lean left"},
        {"lean_right", "Lean right"},
        {nullptr, "FIGHTING"},
        {"fire", "Fire"},
        {"aim", "Aim"},
        {"reload", "Reload"},
        {nullptr, "CARRYING"},
        {"interact", "Interact"},
        {"drop", "Drop"},
        {"inventory", "Inventory"},
        {"slot_1", "Slot 1"},
        {"slot_2", "Slot 2"},
        {"slot_3", "Slot 3"},
        {"slot_4", "Slot 4"},
        {"slot_5", "Slot 5"},
        {"slot_6", "Slot 6"},
        {"slot_7", "Slot 7 (webbing)"},
        {"slot_8", "Slot 8 (webbing)"},
        {nullptr, "OTHER"},
        {"voice", "Talk"},
        {"flashlight", "Flashlight"},
#if PRED_DEV_TOOLS
        // Developer keys
        {"toggle_camera", "Change camera"},
        {"respawn", "Respawn"},
#endif
    };

    Input& input = m_app->GetInput();
    // What each shipped as, for putting one key back on its own
    static Input shipped;
    static bool shippedRead = shipped.LoadBindings(Paths::AssetsRoot() / "Config" / "input.json");
    const std::vector<std::string> changed = shippedRead ? ChangedActions() : std::vector<std::string>{};

    if (!m_rebinding.empty())
    {
        ImGui::TextUnformatted("Press a key or a mouse button. Escape cancels, Backspace leaves it unbound.");
    }

    if (ImGui::BeginTable("##bindings", 3, ImGuiTableFlags_SizingStretchProp))
    {
        // As the rows over them are laid out
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.3f);
        ImGui::TableSetupColumn("default", ImGuiTableColumnFlags_WidthStretch, 0.14f);
        ImGui::TableSetupColumn("key", ImGuiTableColumnFlags_WidthStretch, 0.56f);
        for (const Row& row : kRows)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (row.action == nullptr)
            {
                Menu::Section(row.label);
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                continue;
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(row.label);
            ImGui::PushID(row.action);
            // This one key back as it shipped, when it has been changed
            ImGui::TableNextColumn();
            const auto original = shipped.Bindings().find(row.action);
            if (original != shipped.Bindings().end() && std::find(changed.begin(), changed.end(), row.action) != changed.end())
            {
                ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_Text, Menu::kQuiet);
                const bool back = ImGui::Button("Default");
                ImGui::PopStyleColor(2);
                std::string was;
                for (const Input::Binding& binding : original->second)
                {
                    was += (was.empty() ? "" : " / ") + Input::BindingName(binding);
                }
                ImGui::SetItemTooltip("Put it back on %s", was.c_str());
                if (back)
                {
                    input.SetAction(row.action, original->second);
                    input.SaveBindings(Paths::UserBindings(), ChangedActions());
                    m_rebinding.clear();
                }
            }
            ImGui::TableNextColumn();

            // Every key on the action
            std::string shown;
            const auto found = input.Bindings().find(row.action);
            if (found != input.Bindings().end())
            {
                for (const Input::Binding& binding : found->second)
                {
                    if (!shown.empty())
                    {
                        shown += " / ";
                    }
                    shown += Input::BindingName(binding);
                }
            }
            if (shown.empty())
            {
                shown = "--";
            }

            const bool waiting = m_rebinding == row.action;
            if (waiting)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, Menu::kAmber);
                ImGui::PushStyleColor(ImGuiCol_Text, Menu::kInk);
            }
            if (ImGui::Button(waiting ? "press a key..." : shown.c_str(), {-1.0f, 0.0f}))
            {
                m_rebinding = waiting ? std::string() : row.action;
            }
            if (waiting)
            {
                ImGui::PopStyleColor(2);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::Spacing();
    if (Menu::Button("Reset all keys", false, {190.0f, 0.0f}))
    {
        std::error_code ec;
        std::filesystem::remove(Paths::UserBindings(), ec);
        input.LoadBindings(Paths::AssetsRoot() / "Config" / "input.json");
        m_rebinding.clear();
    }
}

// Takes the next key or button pressed and gives it to whatever action is waiting for one
void PredationGame::UpdateRebinding()
{
    if (m_rebinding.empty())
    {
        return;
    }
    Input& input = m_app->GetInput();

    if (input.WasKeyPressedRaw(SDL_SCANCODE_ESCAPE))
    {
        m_rebinding.clear();
        return;
    }
    if (input.WasKeyPressedRaw(SDL_SCANCODE_BACKSPACE))
    {
        input.SetAction(m_rebinding, {});
        input.SaveBindings(Paths::UserBindings(), ChangedActions());
        m_rebinding.clear();
        return;
    }

    Input::Binding chosen;
    bool got = false;
    // From 4, which is where SDL's usable scancodes start
    for (int code = 4; code < SDL_SCANCODE_COUNT && !got; ++code)
    {
        if (input.WasKeyPressedRaw(static_cast<SDL_Scancode>(code)))
        {
            chosen.kind = Input::Binding::Kind::Key;
            chosen.code = code;
            got = true;
        }
    }
    // The mouse too
    for (int button = 0; button < static_cast<int>(MouseButton::Count) && !got; ++button)
    {
        if (input.WasMousePressedRaw(static_cast<MouseButton>(button)))
        {
            chosen.kind = Input::Binding::Kind::Mouse;
            chosen.code = button;
            got = true;
        }
    }
    if (!got)
    {
        return;
    }

    input.SetAction(m_rebinding, {chosen});
    input.SaveBindings(Paths::UserBindings(), ChangedActions());
    m_rebinding.clear();
}

// Which actions differ from the shipped file
std::vector<std::string> PredationGame::ChangedActions() const
{
    // Read once: the key list asks every frame it is open
    static Input shipped;
    static const bool read = shipped.LoadBindings(Paths::AssetsRoot() / "Config" / "input.json");
    if (!read)
    {
        return {};
    }
    std::vector<std::string> changed;
    for (const auto& [action, bindings] : m_app->GetInput().Bindings())
    {
        const auto other = shipped.Bindings().find(action);
        const bool same =
            other != shipped.Bindings().end() && other->second.size() == bindings.size() &&
            std::equal(bindings.begin(), bindings.end(), other->second.begin(),
                       [](const Input::Binding& a, const Input::Binding& b)
                       { return a.kind == b.kind && a.code == b.code; });
        if (!same)
        {
            changed.push_back(action);
        }
    }
    return changed;
}

void PredationGame::DrawLobbyRules()
{
    // The few things about a game that are the host's to choose
    const bool hosting = m_sessionMode == SessionMode::Host;
    Menu::Section(hosting ? "GAME RULES" : "GAME RULES, SET BY THE HOST");
    bool changed = false;
    if (BeginSettingsTable("##rules"))
    {
        ImGui::BeginDisabled(!hosting);

        ImGui::PushID("ff");
        SettingsRow("Friendly fire", hosting ? "game.friendly_fire" : nullptr);
        bool friendly = GetSettingBool("game.friendly_fire", true);
        if (Menu::Switch("##v", friendly))
        {
            SetSetting("game.friendly_fire", friendly ? "true" : "false");
            changed = true;
        }
        ImGui::PopID();

        ImGui::EndDisabled();
        ImGui::EndTable();
    }
    if (changed && hosting)
    {
        SendRules();
    }
}

void PredationGame::DrawSettings()
{
    // One panel, drawn from the menu and from the pause screen alike
    static constexpr const char* kTabs[] = {"Display", "Graphics", "Audio", "Controls", "Gameplay", "Multiplayer"};
    // A tab can be asked for from outside
    for (int i = 0; i < static_cast<int>(std::size(kTabs)); ++i)
    {
        if (m_settingsTab == kTabs[i])
        {
            m_settingsPage = i;
            m_settingsTab.clear();
        }
    }

    const auto row = [](const char* name, const char* setting) { return SettingsRow(name, setting); };
    const auto flip = [&](const char* name, const char* setting, bool usual)
    {
        ImGui::PushID(setting);
        row(name, setting);
        bool on = GetSettingBool(setting, usual);
        const bool changed = Menu::Switch("##v", on);
        if (changed)
        {
            SetSetting(setting, on ? "true" : "false");
        }
        ImGui::PopID();
        return changed;
    };
    // `as` is what one of the setting is shown as: a hundred for a share in percent
    const auto slide = [&](const char* name, const char* setting, float usual, float low, float high, const char* format, float as = 1.0f)
    {
        ImGui::PushID(setting);
        bool changed = row(name, setting);
        float value = GetSettingFloat(setting, usual) * as;
        if (Menu::Slider("##v", value, low * as, high * as, format))
        {
            SetSetting(setting, std::to_string(value / as));
            changed = true;
        }
        ImGui::PopID();
        return changed;
    };
    struct Choice
    {
        std::string label;
        std::string value;
    };
    const auto pick = [&](const char* name, const char* setting, const std::string& now, const std::vector<Choice>& choices) -> int
    {
        ImGui::PushID(name);
        row(name, setting);
        int chosen = -1;
        std::string shown = now;
        for (const Choice& choice : choices)
        {
            shown = choice.value == now ? choice.label : shown;
        }
        std::vector<std::string> labels;
        int at = -1;
        for (size_t i = 0; i < choices.size(); ++i)
        {
            labels.push_back(choices[i].label);
            at = choices[i].value == now ? static_cast<int>(i) : at;
        }
        chosen = Menu::Pick("##v", shown, labels, at);
        if (chosen >= 0 && setting != nullptr)
        {
            SetSetting(setting, choices[static_cast<size_t>(chosen)].value);
        }
        ImGui::PopID();
        return chosen;
    };
    constexpr const char* kPercent = "%.0f%%";

    const float foot = ImGui::GetFrameHeight() + 26.0f;
    ImGui::BeginChild("##settingspages", {190.0f, -foot});
    Menu::Heading("SETTINGS");
    if (const int tab = Menu::Tabs(kTabs, static_cast<int>(std::size(kTabs)), m_settingsPage); tab >= 0)
    {
        m_settingsPage = tab;
        m_rebinding.clear();
        PlayUiTick("UI/hover", 0.5f, 1.0f);
    }
    ImGui::EndChild();
    // Room between the rows and the bar they are scrolled by
    constexpr float kClear = 20.0f;
    ImGui::SameLine(0.0f, 28.0f - kClear);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kClear, 0.0f));
    ImGui::BeginChild("##settingsbody", {ImGui::GetContentRegionAvail().x + 12.0f, -foot}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const std::string_view page = kTabs[m_settingsPage];
    // Larger than the menus' own, with room between the rows
    ImGui::PushFont(nullptr, 21.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.0f, 8.0f));
    if (page == "Display" && BeginSettingsTable("##displaytable"))
    {
        const bool fullscreen = GetSettingBool("r.fullscreen", false);
        pick("Window", "r.fullscreen", fullscreen ? "true" : "false", {{"Borderless fullscreen", "true"}, {"Windowed", "false"}});

        ImGui::BeginDisabled(fullscreen);
        std::vector<Choice> sizes;
        for (const auto& [w, h] : m_app->GetWindow().DisplaySizes())
        {
            const std::string label = std::to_string(w) + " x " + std::to_string(h);
            sizes.push_back({label, label});
        }
        const std::string size = std::to_string(GetSettingInt("r.width", 1600)) + " x " + std::to_string(GetSettingInt("r.height", 900));
        if (const int chosen = pick("Window size", nullptr, size, sizes); chosen >= 0)
        {
            const auto& [w, h] = m_app->GetWindow().DisplaySizes()[static_cast<size_t>(chosen)];
            SetSetting("r.width", std::to_string(w));
            SetSetting("r.height", std::to_string(h));
        }
        ImGui::EndDisabled();

        flip("V-Sync", "r.vsync", true);
        std::vector<Choice> limits{{"Unlimited", "0"}};
        for (const int limit : {30, 40, 60, 75, 90, 120, 144, 165, 240})
        {
            limits.push_back({std::to_string(limit) + " fps", std::to_string(limit)});
        }
        pick("Frame limit", "r.max_fps", std::to_string(std::max(GetSettingInt("r.max_fps", 0), 0)), limits);
        slide("Field of view", "r.fov", 90.0f, 70.0f, 120.0f, "%.0f");
        slide("Brightness", "r.exposure", 1.0f, 0.4f, 2.5f, "%.2f");
        slide("Contrast", "r.contrast", 1.05f, 0.6f, 1.8f, "%.2f");
        // By steps: it moves under the pointer that sets it
        std::vector<Choice> scales;
        for (const int share : {75, 90, 100, 110, 125, 150})
        {
            scales.push_back({std::to_string(share) + "%", std::to_string(share)});
        }
        const int uiScale = static_cast<int>(std::round(GetSettingFloat("ui.scale", 1.0f) * 100.0f));
        if (const int chosen = pick("Interface size", nullptr, std::to_string(uiScale), scales); chosen >= 0)
        {
            SetSetting("ui.scale", std::to_string(std::strtof(scales[static_cast<size_t>(chosen)].value.c_str(), nullptr) / 100.0f));
        }
        flip("Colorblind lamps", "ui.colour_safe", false);
        flip("Show frame rate", "hud.show_fps", false);
        ImGui::EndTable();
    }
    else if (page == "Graphics" && BeginSettingsTable("##graphicstable"))
    {
        // The preset the settings amount to right now, or Custom
        bool exactly = false;
        const QualityPreset& nearest = NearestPreset(exactly);
        std::vector<Choice> presets;
        for (const QualityPreset& preset : kPresets)
        {
            presets.push_back({preset.name, preset.name});
        }
        const int suits = RecommendedPreset(Card(), static_cast<int>(m_app->GetRenderer().Height()));
        presets[static_cast<size_t>(suits)].label += " (recommended)";
        if (const int chosen = pick("Quality", nullptr, exactly ? nearest.name : "Custom", presets); chosen >= 0)
        {
            ApplyPreset(kPresets[chosen]);
        }
        std::vector<Choice> shares;
        const int share = static_cast<int>(std::round(GetSettingFloat("r.scale", 1.0f) * 100.0f));
        for (int one = 100; one >= 40; one -= 10)
        {
            shares.push_back({std::to_string(one) + "%", std::to_string(one)});
        }
        if (const int chosen = pick("3D resolution", nullptr, std::to_string(share), shares); chosen >= 0)
        {
            SetSetting("r.scale", std::to_string(std::strtof(shares[static_cast<size_t>(chosen)].value.c_str(), nullptr) / 100.0f));
        }

        // One choice of the three ways there are
        struct Smoothing
        {
            const char* label;
            int samples;
            bool overFrames;
            bool edges;
        };
        static constexpr Smoothing kSmoothing[] = {{"Off", 0, false, false}, {"FXAA", 0, false, true},  {"TAA", 0, true, true},
                                                   {"MSAA 2x", 2, false, false}, {"MSAA 4x", 4, false, false}, {"MSAA 8x", 8, false, false}};
        std::vector<Choice> ways;
        std::string way = "Custom";
        for (const Smoothing& one : kSmoothing)
        {
            ways.push_back({one.label, one.label});
            const bool same = GetSettingInt("r.msaa", 0) == one.samples && (one.samples > 0 || (GetSettingBool("r.taa", true) == one.overFrames && GetSettingBool("r.fxaa", true) == one.edges));
            way = same ? one.label : way;
        }
        if (const int chosen = pick("Anti-aliasing", nullptr, way, ways); chosen >= 0)
        {
            SetSetting("r.msaa", std::to_string(kSmoothing[chosen].samples));
            SetSetting("r.taa", kSmoothing[chosen].overFrames ? "true" : "false");
            SetSetting("r.fxaa", kSmoothing[chosen].edges ? "true" : "false");
        }
        slide("Shadow distance", "r.shadow_distance", 64.0f, 20.0f, 128.0f, "%.0f m");
        flip("Lamp shadows", "r.lamp_shadows", true);
        slide("Ambient occlusion", "r.ao", 0.7f, 0.0f, 1.0f, kPercent, 100.0f);
        slide("Grass", "r.grass", 1.0f, 0.0f, 1.5f, kPercent, 100.0f);
        slide("Distant detail", "r.detail", 1.0f, 0.5f, 1.0f, kPercent, 100.0f);
        slide("Weather detail", "r.weather", 1.0f, 0.3f, 1.0f, kPercent, 100.0f);
        flip("Detailed clouds", "r.clouds", true);
        flip("Reflections", "r.mirrored", true);
        flip("Mirrors", "r.reflections", true);
        flip("Light beams", "r.beams", true);
        slide("Bloom", "r.bloom", 0.6f, 0.0f, 1.2f, kPercent, 100.0f);
        slide("Lens flare", "r.flare", 0.35f, 0.0f, 1.0f, kPercent, 100.0f);
        flip("Film grain", "r.film_grain", true);
#if PRED_DEV_TOOLS
        flip("Fullbright (dev)", "r.fullbright", false);
#endif
        ImGui::EndTable();
    }
    else if (page == "Audio")
    {
        AudioEngine& audio = m_app->GetAudio();
        if (BeginSettingsTable("##audiotable"))
        {
            if (slide("Master volume", "audio.volume", 0.8f, 0.0f, 1.5f, kPercent, 100.0f))
            {
                audio.SetMasterGain(GetSettingFloat("audio.volume", 0.8f));
            }
            slide("Effects", "audio.effects", 1.0f, 0.0f, 1.5f, kPercent, 100.0f);
            slide("Ambience", "audio.ambience", 1.0f, 0.0f, 2.0f, kPercent, 100.0f);
            slide("Music", "audio.music", 0.7f, 0.0f, 2.0f, kPercent, 100.0f);
            flip("Mute in background", "audio.mute_unfocused", false);
            flip("Subtitles", "hud.subtitles", true);
            ImGui::BeginDisabled(!GetSettingBool("hud.subtitles", true));
            pick("Subtitle size", "hud.subtitle_size", std::to_string(GetSettingInt("hud.subtitle_size", 0)), {{"Small", "0"}, {"Medium", "1"}, {"Large", "2"}});
            ImGui::EndDisabled();
            ImGui::EndTable();
        }
        if (!audio.HasDevice())
        {
            ImGui::TextColored(kWarning, "No sound device found.");
        }

        Menu::Section("VOICE");
        const bool voice = cv_voiceEnabled.Get();
        if (BeginSettingsTable("##voicetable"))
        {
            if (flip("Proximity voice", "audio.voice", true) && voice)
            {
                StopTalking();
            }
            ImGui::BeginDisabled(!voice);
            slide("Voice volume", "audio.voice_volume", 1.0f, 0.0f, 2.0f, kPercent, 100.0f);
            flip("Open mic", "audio.voice_open_mic", false);
            flip("Creatures hear you when alone", "audio.voice_alone", true);
            ImGui::BeginDisabled(!cv_voiceOpenMic.Get() && !cv_voiceAlone.Get());
            slide("Open mic sensitivity", "audio.voice_threshold", 0.04f, 0.005f, 0.30f, kPercent, 100.0f);
            ImGui::EndDisabled();
            flip("Show microphone level", "audio.mic_meter", true);

            // Which microphone, listed fresh
            std::vector<Choice> devices{{"System default", "0"}};
            for (const VoiceCapture::Device& device : VoiceCapture::Devices())
            {
                devices.push_back({device.name, std::to_string(device.id)});
            }
            const std::string now = std::to_string(cv_voiceDevice.Get());
            const bool there = std::any_of(devices.begin(), devices.end(), [&](const Choice& device) { return device.value == now; });
            pick("Microphone", "audio.voice_device", there ? now : "0", devices);
            ImGui::EndDisabled();
            ImGui::EndTable();
        }

        // The level meter, with the threshold drawn on it
        ImGui::BeginDisabled(!voice);
        ImGui::Dummy({0.0f, 4.0f});
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18.0f);
        ImGui::ProgressBar(std::clamp(m_voiceLevel, 0.0f, 1.0f), ImVec2(-18.0f, 10.0f), "");
        if (cv_voiceOpenMic.Get())
        {
            const ImVec2 bar = ImGui::GetItemRectMin();
            const ImVec2 far = ImGui::GetItemRectMax();
            const float x = bar.x + (far.x - bar.x) * std::clamp(cv_voiceThreshold.Get(), 0.0f, 1.0f);
            ImGui::GetWindowDrawList()->AddLine({x, bar.y - 3.0f}, {x, far.y + 3.0f}, Menu::kPale, 2.0f);
        }
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18.0f);
        if (Menu::Button(m_micTest ? "Stop test" : "Test microphone", false, {190.0f, 0.0f}))
        {
            m_micTest = !m_micTest;
        }
        ImGui::EndDisabled();
        m_micTest = m_micTest && voice;
    }
    else if (page == "Controls")
    {
        if (BeginSettingsTable("##controlstable"))
        {
            slide("Mouse sensitivity", "input.mouse_sensitivity", 0.12f, 0.02f, 0.60f, "%.3f");
            slide("Aiming sensitivity", "input.aim_sensitivity", 0.75f, 0.2f, 1.5f, "%.2fx");
            flip("Invert up and down", "input.invert_y", false);
            flip("Toggle aim", "input.aim_toggle", false);
            flip("Toggle sprint", "input.sprint_toggle", false);
            flip("Toggle crouch and prone", "input.crouch_toggle", true);
            flip("Toggle lean", "input.lean_toggle", false);
            ImGui::EndTable();
        }
        DrawKeyBindings();
    }
    else if (page == "Gameplay" && BeginSettingsTable("##gameplaytable"))
    {
        slide("Camera shake", "cam.shake", 1.0f, 0.0f, 1.0f, kPercent, 100.0f);
        slide("Head bob", "cam.head_bob", 1.0f, 0.0f, 1.0f, kPercent, 100.0f);
        flip("Reduce flashing lights", "r.calm_flashes", false);
        flip("Helmet visor", "hud.visor", true);
        flip("Crosshair", "hud.crosshair", true);
        ImGui::EndTable();
    }
    else if (page == "Multiplayer")
    {
        // Not once a game is running, for the same reason the title screen refuses
        if (BeginSettingsTable("##multiplayertable"))
        {
            ImGui::PushID("name");
            row("Your name", nullptr);
            ImGui::BeginDisabled(m_sessionMode != SessionMode::Offline);
            if (ImGui::InputText("##v", m_playerName, sizeof(m_playerName)))
            {
                cv_playerName.Set(m_playerName);
            }
            ImGui::EndDisabled();
            ImGui::PopID();
            ImGui::EndTable();
        }
        // The lobby server is net.lobby_server, from the console
        DrawLobbyRules();
    }
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::EndChild();

    ImGui::Dummy({0.0f, 4.0f});
    if (Menu::Button("Back", true, {190.0f, 0.0f}))
    {
        m_settingsOpen = false;
        m_rebinding.clear();
    }
    ImGui::SameLine(0.0f, 28.0f);
    if (Menu::Button("Reset to defaults", false, {190.0f, 0.0f}))
    {
        ImGui::OpenPopup("##resetsettings");
    }
    if (page == "Graphics")
    {
        ImGui::SameLine();
        if (Menu::Button("Use recommended", false, {190.0f, 0.0f}))
        {
            UseRecommendedGraphics();
        }
        if (!Card().name.empty() && ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("For your %s", Card().name.c_str());
        }
    }
    if (Menu::Confirm("##resetsettings", "Reset all settings?", "Everything on every page goes back to how the game came, with the graphics set to what suits this computer. Your keys and your campaigns are not touched.", "Reset") == 1)
    {
        ResetSettingsToDefaults();
        UseRecommendedGraphics();
        m_app->GetAudio().SetMasterGain(GetSettingFloat("audio.volume", 1.0f));
        std::snprintf(m_playerName, sizeof(m_playerName), "%s", cv_playerName.Get().c_str());
    }
}

const SystemInfo::GraphicsCard& PredationGame::Card()
{
    if (!m_card.asked)
    {
        m_card = SystemInfo::Graphics(m_app->GetRenderer().CardVendor(), m_app->GetRenderer().CardDevice());
        PRED_LOG_INFO(Gameplay, "Graphics card: {}, {:.1f} GB", m_card.name.empty() ? "unknown" : m_card.name, static_cast<double>(m_card.memory) / (1024.0 * 1024.0 * 1024.0));
    }
    return m_card;
}

void PredationGame::UseRecommendedGraphics()
{
    const QualityPreset& preset = kPresets[RecommendedPreset(Card(), static_cast<int>(m_app->GetRenderer().Height()))];
    ApplyPreset(preset);
    PRED_LOG_INFO(Gameplay, "Graphics set to {}", preset.name);
}

void PredationGame::DrawPauseMenu()
{
    const Menu::Look look;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    // The world behind it dimmed, and its choices where the title has its own
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    constexpr ImGuiWindowFlags kFull = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse;
    const bool open = ImGui::Begin("##pause", nullptr, kFull);
    int chosen = -1;
    if (open)
    {
        Menu::Shade(ImGui::GetWindowDrawList(), 1.0f);
        if (!m_settingsOpen)
        {
            const float x = viewport->WorkPos.x + viewport->WorkSize.x * 0.07f;
            float y = viewport->WorkPos.y + viewport->WorkSize.y * 0.28f;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            draw->AddText(Menu::Font(), 46.0f, {x, y}, Menu::kPale, "PAUSED");
            draw->AddRectFilled({x + 2.0f, y + 56.0f}, {x + 60.0f, y + 59.0f}, Menu::kAmber);
            y += 92.0f;
            std::vector<Menu::Entry> entries{{"RESUME", 1, {}}, {"SETTINGS", 2, {}}};
            if (m_campaignOpen && !m_campaignFolder.empty())
            {
                entries.push_back({"SAVE", 3, {}});
            }
            entries.push_back({"LEAVE TO MENU", 4, m_sessionMode == SessionMode::Host ? "Ends the game for everyone" : ""});
            entries.push_back({"QUIT TO DESKTOP", 5, {}});
            chosen = Menu::List(entries, {x, y}, m_titleHover, m_titleHoveredEntry, [this] { PlayUiTick("UI/hover", 0.5f, 1.0f); });
        }
    }
    ImGui::End();

    if (m_settingsOpen)
    {
        if (Menu::Page("##pausesettings"))
        {
            DrawSettings();
        }
        ImGui::End();
        return;
    }

    // Who is in it and how others come in, at the right
    if (m_sessionMode != SessionMode::Offline)
    {
        ImGui::SetNextWindowPos({viewport->WorkPos.x + viewport->WorkSize.x * 0.93f, viewport->WorkPos.y + viewport->WorkSize.y * 0.28f}, ImGuiCond_Always, {1.0f, 0.0f});
        ImGui::SetNextWindowSize({430.0f, 0.0f}, ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.88f);
        if (ImGui::Begin("##pausecrew", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
        {
            ImGui::PushTextWrapPos(0.0f);
            if (m_sessionMode == SessionMode::Host)
            {
                DrawInvite();
            }
            DrawLobbyPlayers();
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    }
    ActOnPause(chosen);
}

void PredationGame::ActOnPause(int chosen)
{
    switch (chosen)
    {
    case 1:
        m_paused = false;
        m_wantMouseCaptured = true;
        break;
    case 2:
        m_settingsOpen = true;
        break;
    case 3:
        SaveCampaign(false, "from the pause menu");
        break;
    case 4:
        m_paused = false;
        ReturnToTitle();
        break;
    case 5:
        m_app->RequestQuit();
        break;
    default:
        break;
    }
}

void PredationGame::ReturnToTitle()
{
    PRED_LOG_INFO(Gameplay, "Back to the title screen");
    m_cineAfter.clear();
    StopCinematic(false);
    ClearOrders();
    m_intercomQueue.clear();
    m_subtitle.clear();
    m_subtitleLeft = 0.0f;
    CloseCampaign();
    // Nothing of where the ship stood is left round the title's shot
    m_ship.SetField(m_scene, m_app->GetMeshes(), false, FieldLook{});
    ClearOutpost();
    StopSession();
    ClearCreatures();
    m_voiceMemory.Clear();
    m_overheard.clear();
    RemoveAllDrones();
    ClearWindowAir();
    m_app->GetAudio().StopAll();
    // Back to the first choice
    m_titlePage = TitlePage::Root;
    m_titleMode = TitleMode::Choose;
    m_openWhenPlaying = false;
    m_settingsOpen = false;
    if (m_editor.IsOpen())
    {
        m_editor.SetOpen(m_editorScene, false);
        // Whatever was saved in there is what the game uses now
        ForgetWeaponModels();
        ApplyWeaponClipTimings();
    }
    m_screen = Screen::Title;
    m_paused = false;
    m_titleStatus.clear();
    m_wantMouseCaptured = false;
    m_inventoryOpen = false;
    m_loadoutOpen = false;
    m_suitLockerOpen = false;
    if (m_hidingSpot >= 0)
    {
        LeaveHidingSpot();
    }
    SetCameraMode(CameraMode::Fly);
}

void PredationGame::UpdateTitleCamera(float frameDeltaSeconds)
{
    // On a clock that runs evenly
    m_titleStep = m_titleStep <= 0.0f ? frameDeltaSeconds : glm::mix(m_titleStep, std::min(frameDeltaSeconds, 0.05f), 0.02f);
    m_titleClock += m_titleStep;

    // Out in orbit, swinging slowly
    const glm::vec3 centre = ShipSpec::kStage + glm::vec3(0.0f, 2.5f, 4.0f);
    const float angle = kTitleAngle + 0.32f * std::sin(m_titleClock * 0.018f);
    const float lift = 11.0f + 3.5f * std::sin(m_titleClock * 0.013f + 0.7f);
    m_camera.position = centre + glm::vec3(std::sin(angle), 0.0f, std::cos(angle)) * 66.0f + glm::vec3(0.0f, lift, 0.0f);
    const glm::vec3 toCentre = glm::normalize(centre - m_camera.position);
    const glm::vec3 across = glm::normalize(glm::cross(toCentre, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 look = glm::normalize(centre - across * 19.0f + glm::vec3(0.0f, -6.5f, 0.0f) - m_camera.position);
    m_camera.yaw = std::atan2(look.x, -look.z);
    m_camera.pitch = std::asin(glm::clamp(look.y, -1.0f, 1.0f));
}

void PredationGame::DrawTitleScreen()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 size = viewport->WorkSize;

    ImDrawList* backdrop = ImGui::GetBackgroundDrawList();
    const ImVec2 topLeft = viewport->WorkPos;
    m_titleShownFor += ImGui::GetIO().DeltaTime;
    const float titleFade = glm::smoothstep(0.0f, 1.2f, m_titleShownFor);
    const int shade = static_cast<int>(200.0f * titleFade);
    backdrop->AddRectFilledMultiColor(topLeft, {topLeft.x + size.x * 0.55f, topLeft.y + size.y}, IM_COL32(0, 0, 0, shade),
                                      IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, shade));
    // Who made it and which version, in the corner, on every page of it
    {
        std::string foot = std::string("made by jojozagjos  |  ") + BuildInfo::Label();
#if PRED_DEV_TOOLS
        foot += "  |  developer build";
#endif
        constexpr float footSize = 14.0f;
        OverlayLayer("##titlefoot").Draw()->AddText(Menu::Font(), footSize, {topLeft.x + 18.0f, topLeft.y + size.y - footSize - 14.0f},
                                                IM_COL32(150, 158, 164, static_cast<int>(255.0f * titleFade)), foot.c_str());
    }

    // First the name and "press any key"
    if (!m_titleAwake)
    {
        DrawTitleSplash();
        return;
    }

    // The first page is the title's own menu, over the stars
    const bool waitingForHost =
        m_sessionMode == SessionMode::Client && m_client.Connected() && !m_client.HostStarted();
    const bool joining = m_sessionMode == SessionMode::Client && !m_client.Connected();
    if (!m_inLobby && m_joinTransport == nullptr && !waitingForHost && !m_settingsOpen && !joining && m_titlePage == TitlePage::Root)
    {
        DrawTitleMenu();
        return;
    }
    const Menu::Look look;

    const bool lobby = m_inLobby || m_joinTransport != nullptr || waitingForHost;
    // Its own window each, so none starts at another's size
    const bool loading = !m_settingsOpen && m_titlePage == TitlePage::LoadCampaign;
    const bool credits = !m_settingsOpen && m_titlePage == TitlePage::Credits;
    if (!(!lobby && m_settingsOpen ? Menu::Page("##titlesettings")
          : !lobby && credits      ? Menu::Panel("##titlecredits", {1100.0f, 760.0f})
          : !lobby && loading      ? Menu::Panel("##titleload", {1100.0f, 660.0f})
                                   : Menu::Panel(lobby ? "##titlelobby" : "##title", lobby ? ImVec2(860.0f, 0.0f) : ImVec2(560.0f, 0.0f))))
    {
        ImGui::End();
        return;
    }
    const WrapText wrap;

    if (lobby)
    {
        DrawLobby();
        return;
    }

    if (m_settingsOpen)
    {
        DrawSettings();
        return;
    }

    if (m_sessionMode == SessionMode::Client && !m_client.Connected())
    {
        Menu::Heading("JOINING");
        if (m_client.Rejection() == JoinRejection::ServerFull)
        {
            ImGui::TextColored({0.90f, 0.55f, 0.35f, 1.0f}, "That game is full.");
        }
        else if (m_client.Rejection() == JoinRejection::VersionMismatch)
        {
            ImGui::TextColored({0.90f, 0.55f, 0.35f, 1.0f}, "That host is running a different version.");
        }
        else if (m_client.Unanswered())
        {
            ImGui::TextColored({0.90f, 0.55f, 0.35f, 1.0f}, "No answer from that game.");
        }
        if (Menu::Button("Cancel"))
        {
            StopSession();
        }
        return;
    }

    if (credits)
    {
        DrawTitleCredits();
        return;
    }
    if (m_titlePage == TitlePage::Browse || m_titlePage == TitlePage::NewCampaign || m_titlePage == TitlePage::LoadCampaign)
    {
        if (m_titlePage == TitlePage::NewCampaign)
        {
            DrawTitleNewCampaign();
        }
        else if (m_titlePage == TitlePage::LoadCampaign)
        {
            DrawTitleLoadCampaign();
            return;
        }
        else
        {
            DrawTitleBrowse();
        }
        if (!m_titleStatus.empty() && m_titlePage != TitlePage::Browse)
        {
            ImGui::Spacing();
            ImGui::TextColored(kWarning, "%s", m_titleStatus.c_str());
        }
        if (Menu::Button("Back"))
        {
            // Nothing to listen for from the root menu
            StopBrowsing();
            m_titlePage = TitlePage::Root;
            m_titleStatus.clear();
        }
        return;
    }

    // The first page
}

bool PredationGame::DrawBootScreen()
{
    static constexpr float kCards[] = {2.8f, 2.8f, 3.0f};
    constexpr int kCount = static_cast<int>(sizeof(kCards) / sizeof(kCards[0]));
    // A scripted run goes straight in
    if (m_app->IsScripted() && !m_bootForced)
    {
        m_bootDone = true;
        m_titleAwake = true;
        return false;
    }
    const float dt = ImGui::GetIO().DeltaTime;
    m_bootClock += dt;
    if (m_bootCard < kCount && m_bootClock > 0.4f && AnyKeyPressed())
    {
        ++m_bootCard;
        m_bootClock = 0.0f;
    }
    if (m_bootCard < kCount && m_bootClock >= kCards[m_bootCard])
    {
        ++m_bootCard;
        m_bootClock = 0.0f;
    }
    // After the last card, the black itself lifts off the stars
    constexpr float kLift = 1.2f;
    if (m_bootCard >= kCount && m_bootClock >= kLift)
    {
        m_bootDone = true;
        return false;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const OverlayLayer layer("##boot");
    ImDrawList* draw = layer.Draw();
    const auto alpha = [](float a) { return static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f); };

    const float lifted = m_bootCard >= kCount ? std::clamp(m_bootClock / kLift, 0.0f, 1.0f) : 0.0f;
    const float black = m_bootCard >= kCount ? 1.0f - glm::smoothstep(0.0f, 1.0f, lifted) : 1.0f;
    draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, alpha(black)));
    if (m_bootCard >= kCount)
    {
        m_titleShownFor = 0.0f;
        return true;
    }
    const float t = m_bootClock;
    const float length = kCards[m_bootCard];
    // Each card up out of the black and back into it
    const float shown = std::min(std::clamp(t / 0.6f, 0.0f, 1.0f), std::clamp((length - t) / 0.6f, 0.0f, 1.0f));
    ImFont* font = Menu::Font();
    const ImVec2 centre{origin.x + size.x * 0.5f, origin.y + size.y * 0.5f};
    const auto text = [&](const std::string& words, float y, float scale, float fade)
    {
        const float fontSize = 16.0f * scale;
        const ImVec2 extent = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, words.c_str());
        draw->AddText(font, fontSize, {centre.x - extent.x * 0.5f, y - extent.y * 0.5f}, IM_COL32(236, 236, 236, alpha(fade)), words.c_str());
    };
    switch (m_bootCard)
    {
    case 0:
        text("made by", centre.y - 26.0f, 1.0f, shown * 0.6f);
        text("jojozagjos", centre.y + 12.0f, 2.6f, shown);
        break;
    case 1:
    {
        // Headphones
        const float r = 34.0f;
        const ImVec2 at{centre.x, centre.y - 40.0f};
        const ImU32 white = IM_COL32(236, 236, 236, alpha(shown));
        draw->PathArcTo(at, r, glm::pi<float>() * 1.05f, glm::pi<float>() * 1.95f, 24);
        draw->PathStroke(white, ImDrawFlags_None, 4.0f);
        draw->AddRectFilled({at.x - r - 8.0f, at.y - 2.0f}, {at.x - r + 6.0f, at.y + 26.0f}, white, 4.0f);
        draw->AddRectFilled({at.x + r - 6.0f, at.y - 2.0f}, {at.x + r + 8.0f, at.y + 26.0f}, white, 4.0f);
        text(std::string("BEST PLAYED WITH HEADPHONES"), centre.y + 40.0f, 1.05f, shown);
        break;
    }
    default:
        Menu::Name(draw, {centre.x - Menu::NameSize().x * 0.5f, centre.y - Menu::NameSize().y * 0.5f}, shown);
        break;
    }
    return true;
}

void PredationGame::DrawTitleMenu()
{
    // The name top left, as the splash had it
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->WorkPos;
    const ImVec2 size = viewport->WorkSize;
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(size);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                        ImGuiWindowFlags_NoScrollWithMouse;
    if (!ImGui::Begin("##titlemenu", nullptr, kFlags))
    {
        ImGui::End();
        return;
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float x = origin.x + size.x * 0.07f;
    Menu::Name(draw, {x, origin.y + size.y * 0.14f}, 1.0f);

    // First, on your own or with others
    ReadCampaignSlots();
    std::vector<Menu::Entry> entries;
    if (m_titleMode == TitleMode::Choose)
    {
        entries.push_back({"SOLO", 7, {}});
        entries.push_back({"MULTIPLAYER", 8, {}});
        entries.push_back({"SETTINGS", 1, {}});
#if PRED_DEV_TOOLS
        entries.push_back({"MODEL EDITOR", 2, {}});
#endif
        entries.push_back({"CREDITS", 10, {}});
        entries.push_back({"QUIT", 3, {}});
    }
    else
    {
        if (!m_campaignSlots.empty())
        {
            entries.push_back({"CONTINUE", 4, m_campaignSlots.front().name + (m_campaignSlotShown.empty() ? std::string() : "   " + m_campaignSlotShown.front().where)});
        }
        entries.push_back({"NEW CAMPAIGN", 5, {}});
        if (!m_campaignSlots.empty())
        {
            entries.push_back({"LOAD CAMPAIGN", 6, {}});
        }
        if (m_titleMode == TitleMode::Multiplayer)
        {
            entries.push_back({"JOIN A GAME", 0, {}});
        }
        entries.push_back({"BACK", 9, {}});
    }

    const float y = origin.y + size.y * 0.44f;
    // Which it is, over its choices
    if (m_titleMode != TitleMode::Choose)
    {
        draw->AddText(Menu::Font(), 16.0f, {x, y - 30.0f}, Menu::kAmber, m_titleMode == TitleMode::Solo ? "SOLO" : "MULTIPLAYER");
    }
    const int chosen = Menu::List(entries, {x, y}, m_titleHover, m_titleHoveredEntry, [this] { PlayUiTick("UI/hover", 0.5f, 1.0f); });

    ImGui::End();

    switch (chosen)
    {
    case 7:
        m_titleMode = TitleMode::Solo;
        m_titleHover.clear();
        break;
    case 8:
        m_titleMode = TitleMode::Multiplayer;
        m_titleHover.clear();
        break;
    case 9:
        m_titleMode = TitleMode::Choose;
        m_titleHover.clear();
        break;
    case 0:
        m_titlePage = TitlePage::Browse;
        m_titleStatus.clear();
        break;
    case 4:
        m_titleStatus.clear();
        ContinueCampaign();
        break;
    case 5:
        m_titlePage = TitlePage::NewCampaign;
        m_titleStatus.clear();
        break;
    case 6:
        m_titlePage = TitlePage::LoadCampaign;
        m_campaignSlotsRead = false;
        m_titleStatus.clear();
        break;
    case 10:
        m_titlePage = TitlePage::Credits;
        break;
    case 1:
        m_settingsOpen = true;
        break;
    case 2:
        EnterEditor(std::string());
        break;
    case 3:
        m_app->RequestQuit();
        break;
    default:
        break;
    }
}

void PredationGame::DrawTitleSplash()
{
    // The name to the left over the planet, and a prompt, breathing
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->WorkPos;
    const ImVec2 size = viewport->WorkSize;
    const OverlayLayer layer("##splash");
    ImDrawList* draw = layer.Draw();
    const float appear = glm::smoothstep(0.0f, 1.2f, m_titleShownFor);
    Menu::Name(draw, {origin.x + size.x * 0.07f, origin.y + size.y * 0.14f}, appear);
    const float breathe = 0.45f + 0.55f * (0.5f + 0.5f * std::sin(m_titleClock * 2.4f));
    constexpr const char* kPrompt = "PRESS ANY KEY";
    constexpr float kPromptSize = 18.0f;
    const ImVec2 extent = Menu::Font()->CalcTextSizeA(kPromptSize, FLT_MAX, 0.0f, kPrompt);
    draw->AddText(Menu::Font(), kPromptSize, {origin.x + (size.x - extent.x) * 0.5f, origin.y + size.y * 0.84f},
                  IM_COL32(224, 230, 234, static_cast<int>(255.0f * std::clamp(appear * breathe, 0.0f, 1.0f))), kPrompt);

    if (m_titleClock > 0.6f && AnyKeyPressed())
    {
        m_titleAwake = true;
    }
}

void PredationGame::DrawSoundPanel()
{
    AudioEngine& audio = m_app->GetAudio();
    if (!audio.HasDevice())
    {
        ImGui::TextColored({0.90f, 0.55f, 0.35f, 1.0f}, "No audio device. Nothing will be heard.");
    }

    float master = audio.MasterGain();
    if (ImGui::SliderFloat("Master", &master, 0.0f, 1.0f, "%.2f"))
    {
        audio.SetMasterGain(master);
    }

    const AudioEngine::Stats stats = audio.GetStats();
    ImGui::Text("%d voices, %u started, %u stolen, %u clipped", stats.voices, stats.started,
                stats.stolen, stats.clipped);

    ImGui::Spacing();
    ImGui::SeparatorText("Voice");
    if (m_sessionMode == SessionMode::Offline)
    {
        ImGui::TextDisabled("Nobody to talk to. Voice needs a game with somebody else in it.");
    }
    else
    {
        ImGui::Text("%s (hold %s)", m_talking ? "Talking" : "Not talking",
                    KeyFor(m_app->GetInput(), "voice").c_str());
        ImGui::ProgressBar(std::clamp(m_voiceLevel, 0.0f, 1.0f), ImVec2(-1.0f, 10.0f), "");
        ImGui::SetItemTooltip("How loud the microphone is hearing you. If this stays flat while you "
                              "talk, Windows is not letting the game hear it.");
        ImGui::Text("%d %s speaking", static_cast<int>(m_speakers.size()),
                    m_speakers.size() == 1 ? "person" : "people");
        if (!m_microphone.Message().empty() && !m_talking)
        {
            ImGui::TextDisabled("%s", m_microphone.Message().c_str());
        }
    }

    ImGui::Spacing();
    ImGui::SeparatorText("Footsteps");

    if (m_footsteps.empty())
    {
        ImGui::TextDisabled("No clips loaded. Falling back to Assets/Audio/step_hard.");
        if (ImGui::Button("Play the fallback step"))
        {
            PlaySound(m_sounds.step.Pick(), m_camera.position, 0.30f, 1.0f, false);
        }
    }
    else
    {
        // The surface the whole world walks on, for now
        std::string current = m_footsteps[static_cast<size_t>(m_footstepSurface)].name;
        if (ImGui::BeginCombo("Surface", current.c_str()))
        {
            for (int i = 0; i < static_cast<int>(m_footsteps.size()); ++i)
            {
                const bool selected = i == m_footstepSurface;
                if (ImGui::Selectable(m_footsteps[static_cast<size_t>(i)].name.c_str(), selected))
                {
                    m_footstepSurface = i;
                }
                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        if (const char* underfoot = SurfaceUnderfoot(m_player.State().position.x,
                                                     m_player.State().position.z))
        {
            ImGui::TextColored({0.70f, 0.95f, 0.75f, 1.0f}, "standing on %s", underfoot);
        }
        else
        {
            ImGui::TextDisabled("off the surface row: using the choice above");
        }

        FootstepSurface& surface = m_footsteps[static_cast<size_t>(m_footstepSurface)];
        ImGui::SliderFloat("Surface gain", &surface.gain, 0.0f, 3.0f, "%.2f");
        ImGui::SetItemTooltip("Levels this surface against the others. Not saved: when it sounds "
                              "right, put the number in Assets/Data/footsteps.json.");

        if (ImGui::Button("One step"))
        {
            float gain = 0.30f;
            const SoundId clip = PickFootstep(gain, m_footstepSurface);
            PlaySound(clip, m_camera.position, gain, 1.0f, false);
        }
        ImGui::SameLine();
        if (ImGui::Button(m_footstepAudition > 0.0f ? "Stop walking" : "Walk on the spot"))
        {
            m_footstepAudition = m_footstepAudition > 0.0f ? 0.0f : 0.001f;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90.0f);
        ImGui::SliderFloat("##cadence", &m_footstepCadence, 0.20f, 1.00f, "%.2f s");
        ImGui::SetItemTooltip("Seconds between steps. About 0.55 is a walk and 0.30 a sprint.");

        ImGui::Spacing();
        ImGui::TextDisabled("Clips in this surface");
        for (size_t i = 0; i < surface.clips.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::SmallButton("Play"))
            {
                PlaySound(surface.clips[i], m_camera.position, 0.30f * surface.gain, 1.0f, false);
            }
            ImGui::SameLine();
            ImGui::Text("%zu", i + 1);
            ImGui::PopID();
        }
    }
}

} // namespace pred
