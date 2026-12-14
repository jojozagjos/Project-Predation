// PredationGame: the F3 menu -- one window of tabs, for looking at the game and turning things on, off, up and down while it runs (you,
// 2026-12-14: five windows lying over each other, some out of the picture once it was resized). For development builds only.

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include "Engine/Core/CVar.h"
#include "Engine/Debug/DebugCategories.h"
#include "Engine/Render/SceneRenderer.h"
#include "Game/World/ShipMap.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace pred
{

#if PRED_DEV_TOOLS
namespace
{
constexpr ImVec4 kChanged{0.98f, 0.72f, 0.28f, 1.0f};

// One setting's row: its name, the thing to set it with, and a button putting it back once it is not as it comes.
void Row(const char* name, const char* label, float low = 0.0f, float high = 1.0f, const char* format = "%.2f")
{
    CVarBase* var = CVarRegistry::Instance().Find(name);
    if (var == nullptr)
    {
        return;
    }
    ImGui::PushID(name);
    const bool changed = !var->IsDefault();
    const float wide = ImGui::GetContentRegionAvail().x;
    const float back = ImGui::GetFrameHeight();
    ImGui::AlignTextToFramePadding();
    if (changed)
    {
        ImGui::TextColored(kChanged, "%s", label);
    }
    else
    {
        ImGui::TextUnformatted(label);
    }
    ImGui::SetItemTooltip("%s\n%s (usually %s)", var->Description().c_str(), name, var->GetDefaultString().c_str());
    ImGui::SameLine(wide * 0.45f);
    ImGui::SetNextItemWidth(std::max(wide * 0.55f - back - ImGui::GetStyle().ItemSpacing.x, 40.0f));
    if (auto* on = dynamic_cast<CVar<bool>*>(var))
    {
        bool value = on->Get();
        if (ImGui::Checkbox("##v", &value))
        {
            on->Set(value);
        }
    }
    else if (auto* whole = dynamic_cast<CVar<int>*>(var))
    {
        int value = whole->Get();
        if (ImGui::SliderInt("##v", &value, static_cast<int>(low), static_cast<int>(high)))
        {
            whole->Set(value);
        }
    }
    else if (auto* number = dynamic_cast<CVar<float>*>(var))
    {
        float value = number->Get();
        if (ImGui::SliderFloat("##v", &value, low, high, format))
        {
            number->Set(value);
        }
    }
    else
    {
        char text[160];
        std::snprintf(text, sizeof(text), "%s", var->GetString().c_str());
        if (ImGui::InputText("##v", text, sizeof(text), ImGuiInputTextFlags_EnterReturnsTrue))
        {
            var->SetFromString(text);
        }
    }
    if (changed)
    {
        ImGui::SameLine(wide - back);
        if (ImGui::Button("x", {back, 0.0f}))
        {
            var->ResetToDefault();
        }
        ImGui::SetItemTooltip("Back to %s", var->GetDefaultString().c_str());
    }
    ImGui::PopID();
}

// Several put back at once.
void PutBack(const char* label, std::initializer_list<const char*> names)
{
    const bool any = std::any_of(names.begin(), names.end(),
                                 [](const char* name)
                                 {
                                     const CVarBase* var = CVarRegistry::Instance().Find(name);
                                     return var != nullptr && !var->IsDefault();
                                 });
    ImGui::Spacing();
    ImGui::BeginDisabled(!any);
    if (ImGui::Button(label))
    {
        for (const char* name : names)
        {
            if (CVarBase* var = CVarRegistry::Instance().Find(name))
            {
                var->ResetToDefault();
            }
        }
    }
    ImGui::EndDisabled();
}

// Whether the next of a row of buttons goes on this line, or has to start another.
void NextTo(const char* next)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const float edge = ImGui::GetItemRectMax().x + style.ItemSpacing.x + ImGui::CalcTextSize(next).x + style.FramePadding.x * 2.0f;
    if (edge < ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
    {
        ImGui::SameLine();
    }
}

bool Holds(const std::string& text, const std::string& wanted)
{
    return std::search(text.begin(), text.end(), wanted.begin(), wanted.end(),
                       [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }) != text.end();
}

// A button for each, running a console line.
struct Press
{
    std::string label;
    std::string line;
};
void Buttons(Console& console, const std::vector<Press>& presses)
{
    for (size_t i = 0; i < presses.size(); ++i)
    {
        if (i > 0)
        {
            NextTo(presses[i].label.c_str());
        }
        if (ImGui::Button(presses[i].label.c_str()))
        {
            console.Execute(presses[i].line);
        }
    }
}
} // namespace

void PredationGame::FitToolWindows()
{
    // Where each was put, as parts of the picture: the game's window resized, it is the same part of it still -- worked out from where
    // it was put, not from where the last size left it, so that small and large again it is back where it was -- and is never outside it.
    const ImVec2 now = ImGui::GetMainViewport()->Size;
    if (now.x < 64.0f || now.y < 64.0f)
    {
        return;
    }
    const bool resized = std::abs(m_toolsView.x - now.x) > 0.5f || std::abs(m_toolsView.y - now.y) > 0.5f;
    m_toolsView = {now.x, now.y};
    for (const char* name : {"Tools", "Hold it", "First person", "Cinematic", "Creature brain"})
    {
        ImGuiWindow* window = ImGui::FindWindowByName(name);
        if (window == nullptr)
        {
            continue;
        }
        const bool held = !resized && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if (held || m_toolsHomes.find(name) == m_toolsHomes.end())
        {
            // (Its middle, and how big it is.)
            m_toolsHomes[name] = {(window->Pos.x + window->SizeFull.x * 0.5f) / now.x, (window->Pos.y + window->SizeFull.y * 0.5f) / now.y,
                                  window->SizeFull.x / now.x, window->SizeFull.y / now.y};
        }
        const glm::vec4 put = m_toolsHomes[name];
        const ImVec2 size{std::clamp(put.z * now.x, std::min(400.0f, now.x), now.x), std::clamp(put.w * now.y, std::min(160.0f, now.y), now.y)};
        const float high = window->Collapsed ? window->Size.y : size.y;
        const ImVec2 at{std::clamp(put.x * now.x - size.x * 0.5f, 0.0f, std::max(now.x - size.x, 0.0f)),
                        std::clamp(put.y * now.y - size.y * 0.5f, 0.0f, std::max(now.y - high, 0.0f))};
        // (Only let go of: pulled about by its edge or its bar, it is where it is being put.)
        if (held)
        {
            continue;
        }
        if (std::abs(size.x - window->SizeFull.x) > 0.5f || std::abs(size.y - window->SizeFull.y) > 0.5f)
        {
            ImGui::SetWindowSize(window, size);
        }
        if (std::abs(at.x - window->Pos.x) > 0.5f || std::abs(at.y - window->Pos.y) > 0.5f)
        {
            ImGui::SetWindowPos(window, at);
        }
    }
}

void PredationGame::DrawToolsWindow()
{
    const ImVec2 view = ImGui::GetMainViewport()->Size;
    const float wide = std::clamp(view.x * 0.27f, 400.0f, 560.0f);
    ImGui::SetNextWindowPos({view.x - wide - 12.0f, 12.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({wide, view.y - 24.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.93f);
    if (!ImGui::Begin("Tools", nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
    {
        ImGui::End();
        return;
    }
    if (m_screen == Screen::Playing)
    {
        ImGui::TextDisabled("%s", m_mouseCaptured ? "F4: use the mouse here" : "F4, or click the world: back to looking round");
    }
    // Every page there is always in sight, six to a line.
    struct Page
    {
        const char* name;
        void (PredationGame::*draw)();
    };
    static constexpr Page kPages[] = {{"Light", &PredationGame::DrawLightTools},         {"Picture", &PredationGame::DrawPictureTools},
                                      {"World", &PredationGame::DrawWorldTools},         {"Cheats", &PredationGame::DrawCheatTools},
                                      {"Creatures", &PredationGame::DrawCreatureTools},  {"Mission", &PredationGame::DrawMissionPanel},
                                      {"Player", &PredationGame::DrawPlayerPanel},       {"Sound", &PredationGame::DrawSoundPanel},
                                      {"Network", &PredationGame::DrawNetworkPanel},     {"Show", &PredationGame::DrawShowTools},
                                      {"Speed", &PredationGame::DrawSpeedTools},         {"Settings", &PredationGame::DrawEverySetting}};
    constexpr int kAcross = 6;
    const float gap = 3.0f;
    const float each = (ImGui::GetContentRegionAvail().x - gap * (kAcross - 1)) / kAcross;
    for (int i = 0; i < static_cast<int>(std::size(kPages)); ++i)
    {
        if (!m_toolsAsked.empty() && Holds(kPages[i].name, m_toolsAsked))
        {
            m_toolsPage = i;
            m_toolsAsked.clear();
        }
        if (i % kAcross != 0)
        {
            ImGui::SameLine(0.0f, gap);
        }
        const bool on = i == m_toolsPage;
        ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.26f, 0.59f, 0.98f, 0.75f) : ImVec4(0.16f, 0.2f, 0.26f, 0.8f));
        if (ImGui::Button(kPages[i].name, {each, 0.0f}))
        {
            m_toolsPage = i;
        }
        ImGui::PopStyleColor();
    }
    ImGui::Separator();
    if (ImGui::BeginChild("##page"))
    {
        ImGui::PushID(m_toolsPage);
        (this->*kPages[std::clamp(m_toolsPage, 0, static_cast<int>(std::size(kPages)) - 1)].draw)();
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::End();
}

void PredationGame::DrawLightTools()
{
    Console& console = m_app->GetConsole();
    if (IsAuthority() && m_screen == Screen::Playing)
    {
        ImGui::SeparatorText("Time of day");
        Buttons(console, {{"Dawn", "day_hour 6"}, {"Morning", "day_hour 9"}, {"Noon", "day_hour 12"}, {"Dusk", "day_hour 18"}, {"Night", "day_hour 23"}});
        ImGui::SetNextItemWidth(-60.0f);
        ImGui::SliderFloat("Hour", &m_toolsHour, 0.0f, 24.0f, "%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            console.Execute("day_hour " + std::to_string(m_toolsHour));
        }
    }
    ImGui::SeparatorText("Outside");
    Row("r.sun_scale", "Sun", 0.0f, 4.0f, "%.2f x");
    Row("r.sky_light_scale", "Light from the sky", 0.0f, 4.0f, "%.2f x");
    Row("r.sky_brightness", "Sky itself", 0.0f, 2.0f);
    Row("r.clouds", "Clouds in depth");
    ImGui::SeparatorText("Inside");
    Row("r.lamp_scale", "Lamps", 0.0f, 4.0f, "%.2f x");
    Row("r.indoor_light", "Light in the dark", 0.0f, 0.5f, "%.3f");
    Row("r.clustered_lights", "Lamps by the pixel");
    ImGui::SeparatorText("Torch");
    Row("r.torch_intensity", "Brightness", 0.0f, 120.0f, "%.0f");
    Row("r.torch_range", "Range", 2.0f, 80.0f, "%.0f m");
    Row("r.torch_inner", "Bright cone", 1.0f, 45.0f, "%.0f deg");
    Row("r.torch_outer", "Whole cone", 2.0f, 60.0f, "%.0f deg");
    ImGui::SeparatorText("Gun flash");
    Row("r.muzzle_flash_intensity", "Brightness", 0.0f, 60.0f, "%.0f");
    Row("r.muzzle_flash_range", "Range", 1.0f, 40.0f, "%.0f m");
    ImGui::SeparatorText("Shadows");
    Row("r.shadows", "From the sun");
    Row("r.sky_occlusion", "From the sky (roofs)");
    Row("r.lamp_shadows", "From lamps");
    Row("r.torch_shadows", "From the torch");
    Row("r.shadow_distance", "How far", 16.0f, 160.0f, "%.0f m");
    Row("r.shadow_bias", "Sun's slack", 0.0f, 0.4f, "%.3f m");
    Row("r.sky_bias", "Sky's slack", 0.0f, 0.6f, "%.3f m");
    ImGui::SeparatorText("Fog");
    Row("r.site_fog", "How foggy (-1 its own)", -1.0f, 1.0f);
    Row("r.site_fog_scale", "Pushed out", 0.1f, 10.0f, "%.1f x");
    Row("r.fog_start", "Starts at (-1 its own)", -1.0f, 500.0f, "%.0f m");
    Row("r.fog_end", "Ends at (-1 its own)", -1.0f, 5000.0f, "%.0f m");
    PutBack("Put all the light back",
            {"r.sun_scale", "r.sky_light_scale", "r.sky_brightness", "r.clouds", "r.lamp_scale", "r.indoor_light", "r.clustered_lights", "r.torch_intensity",
             "r.torch_range", "r.torch_inner", "r.torch_outer", "r.muzzle_flash_intensity", "r.muzzle_flash_range", "r.shadows", "r.sky_occlusion",
             "r.lamp_shadows", "r.torch_shadows", "r.shadow_distance", "r.shadow_bias", "r.sky_bias", "r.site_fog", "r.site_fog_scale", "r.fog_start", "r.fog_end"});
    if (ImGui::TreeNode("The light as it is drawn now"))
    {
        const Environment& e = m_scene.GetEnvironment();
        ImGui::Text("Sun %.2f, %.0f deg up", e.sunIntensity, glm::degrees(std::asin(std::clamp(-e.sunDirection.y, -1.0f, 1.0f))));
        for (const auto& [name, colour] : {std::pair{"Sun's colour", e.sunColor}, std::pair{"From the sky", e.ambientSky}, std::pair{"Off the ground", e.ambientGround},
                                           std::pair{"Fog", e.fogColor}})
        {
            ImGui::ColorButton(name, {colour.r, colour.g, colour.b, 1.0f});
            ImGui::SameLine();
            ImGui::Text("%s  %.3f %.3f %.3f", name, colour.r, colour.g, colour.b);
        }
        ImGui::Text("Fog from %.0f to %.0f m   cloud %.2f", e.fogStart, e.fogEnd, std::max(e.cloudCover, e.deckCover));
        ImGui::TreePop();
    }
}

void PredationGame::DrawPictureTools()
{
    ImGui::SeparatorText("Camera");
    Buttons(m_app->GetConsole(), {{"First person", "camera first"}, {"Third person", "camera third"}, {"Free", "camera fly"}});
    Row("r.fov", "Field of view", 60.0f, 120.0f, "%.0f deg");
    Row("cam.third_distance", "Third person's distance", 1.0f, 10.0f, "%.1f m");
    Row("cam.fly_speed", "Free camera's speed", 0.5f, 120.0f, "%.1f m/s");
    Row("cam.shake", "Shake");
    Row("cam.head_bob", "Head bob");
    ImGui::SeparatorText("Finish");
    Row("r.post", "Finishing pass");
    Row("r.exposure", "Exposure", 0.2f, 4.0f);
    Row("r.contrast", "Contrast", 0.7f, 1.6f);
    Row("r.adapt", "Eyes adapt", 0.0f, 1.0f);
    Row("r.adapt_reference", "Adapt towards", 0.01f, 0.5f, "%.3f");
    Row("r.bloom", "Glow", 0.0f, 2.0f);
    Row("r.flare", "Sun's flare", 0.0f, 1.5f);
    Row("r.vignette", "Dark edges", 0.0f, 1.0f);
    Row("r.film_grain", "Grain");
    Row("r.fxaa", "Smooth edges (FXAA)");
    Row("r.ao", "Dark corners (AO)", 0.0f, 1.5f);
    ImGui::SeparatorText("Detail");
    Row("r.grass", "Grass", 0.0f, 1.5f);
    Row("r.weather", "Falling weather", 0.3f, 1.0f);
    Row("r.weather_air", "Blown dust and snow", 0.0f, 2.0f);
    Row("r.reflections", "Mirrors");
    Row("r.vsync", "Vertical sync");
    Row("r.max_fps", "Most FPS (0: any)", 0.0f, 360.0f);
    ImGui::SeparatorText("Over the view");
    Row("hud.visor", "Helmet's visor");
    Row("hud.crosshair", "Crosshair");
    Row("hud.show_fps", "Frame rate");
    Row("ui.scale", "Interface size", 0.5f, 2.0f);
    PutBack("Put the whole picture back",
            {"r.fov", "cam.third_distance", "cam.fly_speed", "cam.shake", "cam.head_bob", "r.post", "r.exposure", "r.contrast", "r.adapt", "r.adapt_reference", "r.bloom",
             "r.flare", "r.vignette", "r.film_grain", "r.fxaa", "r.ao", "r.grass", "r.weather", "r.weather_air", "r.reflections"});
}

void PredationGame::DrawWorldTools()
{
    Console& console = m_app->GetConsole();
    ImGui::SeparatorText("Go to");
    Buttons(console, {{"Ship", "ship"}, {"Test area", "testmap"}, {"Creature lab", "lab"}});
    if (m_campaignOpen)
    {
        Buttons(console, {{"Cockpit", "ship_goto cockpit"}, {"Briefing", "ship_goto briefing"}, {"Loadout", "ship_goto loadout"}, {"Gear", "ship_goto gear"},
                          {"Hangar", "ship_goto hangar"}, {"Shuttle", "ship_goto shuttle"}});
        if (IsAuthority())
        {
            Buttons(console, {{"Finish this journey", "travel_now"}, {"Deploy on a site", "deploy"}});
        }
    }
    ImGui::SeparatorText("A test site");
    ImGui::Combo("Biome", &m_toolsBiome, "temperate\0jungle\0desert\0frozen\0oceanic\0toxic\0volcanic\0barren\0stormworld\0");
    ImGui::Combo("Ground", &m_toolsGround, "flat\0rolling\0mountainous\0canyons\0cratered\0dunes\0icesheet\0glacial\0");
    ImGui::Combo("Water", &m_toolsWater, "none\0lakes\0coast\0island\0seabed\0");
    if (ImGui::Button("Build it"))
    {
        static const char* const kBiomes[] = {"temperate", "jungle", "desert", "frozen", "oceanic", "toxic", "volcanic", "barren", "stormworld"};
        static const char* const kGrounds[] = {"flat", "rolling", "mountainous", "canyons", "cratered", "dunes", "icesheet", "glacial"};
        static const char* const kWaters[] = {"none", "lakes", "coast", "island", "seabed"};
        console.Execute(std::string("test_site ") + kBiomes[m_toolsBiome] + " " + kGrounds[m_toolsGround] + " " + kWaters[m_toolsWater]);
    }
    ImGui::SeparatorText("Weather");
    ImGui::SetNextItemWidth(-90.0f);
    ImGui::SliderFloat("How much", &m_toolsWeather, 0.1f, 1.0f, "%.1f");
    const std::string much = " " + std::to_string(m_toolsWeather);
    Buttons(console, {{"Clear", "site_weather none"}, {"Rain", "site_weather rain" + much}, {"Snow", "site_weather snow" + much}, {"Dust", "site_weather dust" + much},
                      {"Ash", "site_weather ash" + much}, {"Lightning", "lightning_now"}});
    ImGui::SeparatorText("Time and physics");
    Row("app.time_scale", "Time runs at", 0.05f, 4.0f, "%.2f x");
    Row("physics.enabled", "Physics runs");
    ImGui::Text("Loose things %zu", m_props.size());
    ImGui::SameLine();
    Buttons(console, {{"Clear them", "phys_clear"}});
}

void PredationGame::DrawCheatTools()
{
    Console& console = m_app->GetConsole();
    ImGui::SeparatorText("You");
    Row("debug.god", "Creatures cannot hurt you");
    if (ImGui::Button("Mend"))
    {
        m_player.Heal(1000.0f);
        console.Execute("suit 1 0 1 0");
        console.Execute("torch_charge 1");
    }
    ImGui::SetItemTooltip("Health, the suit and its air, and the torch's cell, all full");
    NextTo("Back to the start");
    Buttons(console, {{"Back to the start", "respawn"}, {"Suit on", "suit on"}, {"Suit off", "suit off"}});
    Row("game.friendly_fire", "Rounds hurt each other");
    Row("game.torch_minutes", "A torch cell lasts", 1.0f, 60.0f, "%.0f min");

    ImGui::SeparatorText("In your hands");
    const std::vector<ItemDefinition>& items = m_items.All();
    m_toolsItem = std::clamp(m_toolsItem, 1, std::max(static_cast<int>(items.size()) - 1, 1));
    if (static_cast<size_t>(m_toolsItem) < items.size())
    {
        const ItemDefinition& chosen = items[static_cast<size_t>(m_toolsItem)];
        if (ImGui::BeginCombo("Item", chosen.name.c_str(), ImGuiComboFlags_HeightLarge))
        {
            for (size_t i = 1; i < items.size(); ++i)
            {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(items[i].name.c_str(), static_cast<int>(i) == m_toolsItem))
                {
                    m_toolsItem = static_cast<int>(i);
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        Buttons(console, {{"Give one", "give " + chosen.key}, {"Give five", "give " + chosen.key + " 5"}});
    }

    if (!m_campaignOpen || !IsAuthority())
    {
        return;
    }
    ImGui::SeparatorText("The crew");
    ImGui::Text("Credits %lld", static_cast<long long>(m_campaign.credits));
    Buttons(console, {{"+500", "credits " + std::to_string(m_campaign.credits + 500)},
                      {"+5000", "credits " + std::to_string(m_campaign.credits + 5000)},
                      {"+50000", "credits " + std::to_string(m_campaign.credits + 50000)}});
    ImGui::SeparatorText("The ship");
    std::vector<Press> ships;
    for (const ShipKind& kind : kShipKinds)
    {
        ships.push_back({kind.nickname, std::string("ship_kind ") + kind.id});
    }
    Buttons(console, ships);
    for (int part = 0; part < ShipTerminal::kPainted; ++part)
    {
        static constexpr const char* kParts[ShipTerminal::kPainted] = {"Hull", "Trim", "Accents"};
        if (part > 0)
        {
            ImGui::SameLine();
        }
        if (ImGui::ColorEdit3(kParts[part], &ShipTerminal::PaintOf(m_campaign.colors, part).r, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_Float))
        {
            CampaignChanged();
        }
    }
    if (ImGui::TreeNode("Refits"))
    {
        for (const ArmouryRules::Upgrade& upgrade : m_armouryRules.Upgrades())
        {
            int tier = m_campaign.Upgrade(upgrade.key);
            ImGui::PushID(upgrade.key.c_str());
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.4f);
            if (ImGui::SliderInt(upgrade.name.c_str(), &tier, 0, static_cast<int>(upgrade.tiers.size())))
            {
                console.Execute("upgrade " + upgrade.key + " " + std::to_string(tier));
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    if (ImGui::TreeNode("Modules"))
    {
        for (const ArmouryRules::Module& module : m_armouryRules.Modules())
        {
            const auto owned = m_campaign.ownedModules.find(module.key);
            ImGui::PushID(module.key.c_str());
            ImGui::Text("%s: %d", module.name.c_str(), owned != m_campaign.ownedModules.end() ? owned->second : 0);
            ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.7f);
            if (ImGui::SmallButton("One more"))
            {
                ++m_campaign.ownedModules[module.key];
                CampaignChanged();
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
}

void PredationGame::DrawCreatureTools()
{
    static const char* const kSizes[] = {"any", "tiny", "small", "usual", "big", "giant", "leviathan"};
    static const char* const kBodies[] = {"any", "four", "six", "two", "crawler"};
    static const char* const kTempers[] = {"any", "predator", "territorial", "timid", "curious"};
    static const char* const kMoods[] = {"awake", "asleep", "hungry", "tired"};
    Console& console = m_app->GetConsole();
    ImGui::SeparatorText("Make one");
    ImGui::Combo("Size", &m_toolsSize, kSizes, static_cast<int>(std::size(kSizes)));
    ImGui::Combo("Legs", &m_toolsBody, kBodies, static_cast<int>(std::size(kBodies)));
    ImGui::Combo("Temper", &m_toolsTemper, kTempers, static_cast<int>(std::size(kTempers)));
    ImGui::Combo("Starts", &m_toolsMood, kMoods, static_cast<int>(std::size(kMoods)));
    ImGui::SliderInt("How many", &m_toolsPack, 1, 5);
    std::string line = "spawn_creature ahead 9";
    line += m_toolsSize > 0 ? std::string(" ") + kSizes[m_toolsSize] : "";
    line += m_toolsBody > 0 ? std::string(" ") + kBodies[m_toolsBody] : "";
    line += m_toolsTemper > 0 ? std::string(" ") + kTempers[m_toolsTemper] : "";
    line += m_toolsMood > 0 ? std::string(" ") + kMoods[m_toolsMood] : "";
    line += m_toolsPack > 1 ? " pack " + std::to_string(m_toolsPack) : "";
    Buttons(console, {{"Make it ahead of me", line}, {"Remove them all", "creature_clear"}});
    ImGui::SeparatorText("How they behave");
    Row("ai.freeze", "Stand still");
    Row("debug.god", "Cannot hurt you");
    Row("ai.director", "Director paces them");
    Row("ai.mimic", "Say back what you said");
    Row("ai.creatures", "Arrive on their own", 0.0f, 4.0f);
    Row("ai.arrival_seconds", "First arrives after", 0.0f, 300.0f, "%.0f s");
    Row("ai.arrive_indoors", "Chance of indoors");
    Row("ai.health_scale", "Health", 0.1f, 5.0f, "%.1f x");
    ImGui::SeparatorText("Look into one");
    ImGui::Checkbox("Its mind (a window of its own)", &m_showBrain);
}

void PredationGame::DrawShowTools()
{
    ImGui::SeparatorText("Drawn over the world");
    DebugCategories::DrawImGui();
    Row("debug.show_grid", "Grid on the ground");
    ImGui::SeparatorText("How the world is drawn");
    Row("r.wireframe", "As wires");
    Row("r.fullbright", "Unlit");
    Row("r.show_occlusion", "Shadow map (1 sun, 2 sky)", 0.0f, 2.0f);
    ImGui::SeparatorText("Numbers");
    Row("r.bgfx_stats", "Renderer's own");
    Row("debug.eye_log", "Log the eye's height");
    ImGui::Text("Camera %.1f %.1f %.1f", m_camera.position.x, m_camera.position.y, m_camera.position.z);
}

void PredationGame::DrawSpeedTools()
{
    m_app->GetOverlay().DrawDetails();
}

void PredationGame::DrawEverySetting()
{
    // Every setting there is, by any part of its name or what it does.
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##find", "Find a setting", m_toolsFind, sizeof(m_toolsFind));
    ImGui::Checkbox("Only those changed", &m_toolsOnlyChanged);
    const std::string wanted = m_toolsFind;
    std::string group;
    for (const CVarBase* var : CVarRegistry::Instance().All())
    {
        if (var->HasFlag(CVarFlags::ReadOnly) || (m_toolsOnlyChanged && var->IsDefault()) ||
            (!wanted.empty() && !Holds(var->Name(), wanted) && !Holds(var->Description(), wanted)))
        {
            continue;
        }
        const size_t dot = var->Name().find('.');
        const std::string in = var->Name().substr(0, dot);
        if (in != group)
        {
            group = in;
            ImGui::SeparatorText(group.c_str());
        }
        // (How far each goes nothing says: some way past what it usually is.)
        const bool number = var->Type() == CVarType::Float || var->Type() == CVarType::Int;
        const float usual = number ? std::strtof(var->GetDefaultString().c_str(), nullptr) : 0.0f;
        const float reach = std::max(std::abs(usual) * 4.0f, var->Type() == CVarType::Int ? 10.0f : 1.0f);
        Row(var->Name().c_str(), var->Name().c_str() + (dot == std::string::npos ? 0 : dot + 1), usual < 0.0f ? -reach : 0.0f, reach, "%.3f");
    }
}
#endif

} // namespace pred
