#include "Game/MenuKit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace pred
{
namespace Menu
{
namespace
{
constexpr float kText = 18.0f;
constexpr float kRow = 38.0f;

ImU32 Faded(ImU32 color, float alpha)
{
    const float full = static_cast<float>(color >> IM_COL32_A_SHIFT);
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(full * std::clamp(alpha, 0.0f, 1.0f)) << IM_COL32_A_SHIFT);
}

// How far one thing has eased towards being on
float Eased(ImGuiID id, bool on)
{
    float* shown = ImGui::GetStateStorage()->GetFloatRef(id, on ? 1.0f : 0.0f);
    *shown += ((on ? 1.0f : 0.0f) - *shown) * std::min(ImGui::GetIO().DeltaTime * 16.0f, 1.0f);
    return *shown;
}

float Spread(ImFont* font, float size, const char* text, float gap)
{
    float width = 0.0f;
    for (const char* c = text; *c != '\0'; ++c)
    {
        width += font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, c + 1).x + gap;
    }
    return width - gap;
}

} // namespace

ImFont* Font()
{
    static ImFont* font = nullptr;
    if (font == nullptr)
    {
        // The system's own, not shipped with the game
        const char* windows = std::getenv("WINDIR");
        const std::filesystem::path file = std::filesystem::path(windows != nullptr ? windows : "C:/Windows") / "Fonts" / "bahnschrift.ttf";
        std::error_code error;
        if (std::filesystem::exists(file, error))
        {
            font = ImGui::GetIO().Fonts->AddFontFromFileTTF(file.string().c_str(), kText);
        }
        if (font == nullptr)
        {
            font = ImGui::GetIO().Fonts->Fonts[0];
        }
    }
    return font;
}

Look::Look()
{
    ImGui::PushFont(Font(), kText);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(30.0f, 26.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 7.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 9.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 8.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(222, 227, 230, 255));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, kQuiet);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(10, 12, 15, 255));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(20, 23, 27, 252));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(70, 78, 84, 120));
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(34, 38, 43, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(78, 54, 26, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(116, 76, 32, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(30, 34, 39, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(42, 46, 52, 255));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(48, 53, 59, 255));
    ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(78, 54, 26, 220));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(92, 62, 28, 230));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(116, 76, 32, 255));
    ImGui::PushStyleColor(ImGuiCol_Separator, IM_COL32(60, 66, 72, 160));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(64, 70, 76, 200));
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, IM_COL32(56, 62, 68, 90));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(3, 4, 6, 170));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, IM_COL32(120, 80, 34, 180));
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kAmber);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, kAmber);
}

Look::~Look()
{
    ImGui::PopStyleColor(22);
    ImGui::PopStyleVar(11);
    ImGui::PopFont();
}

namespace
{
constexpr float kNameSmall = 24.0f;
constexpr float kNameBig = 74.0f;
} // namespace

ImVec2 NameSize()
{
    return {Font()->CalcTextSizeA(kNameBig, FLT_MAX, 0.0f, "PREDATION").x, kNameSmall + kNameBig + 16.0f};
}

float Name(ImDrawList* draw, const ImVec2& at, float alpha)
{
    ImFont* font = Font();
    const float wide = NameSize().x;
    // The small word spread as wide as the big one, a line after it
    float x = at.x + 4.0f;
    for (const char* c = "PROJECT"; *c != '\0'; ++c)
    {
        draw->AddText(font, kNameSmall, {x, at.y}, Faded(kAmber, alpha), c, c + 1);
        x += font->CalcTextSizeA(kNameSmall, FLT_MAX, 0.0f, c, c + 1).x + 9.0f;
    }
    draw->AddRectFilled({x + 6.0f, at.y + kNameSmall * 0.5f}, {at.x + wide - 3.0f, at.y + kNameSmall * 0.5f + 2.0f}, Faded(kAmber, alpha * 0.55f));
    draw->AddText(font, kNameBig, {at.x + 2.0f, at.y + kNameSmall + 1.0f}, Faded(IM_COL32(0, 0, 0, 150), alpha), "PREDATION");
    draw->AddText(font, kNameBig, {at.x, at.y + kNameSmall - 1.0f}, Faded(kPale, alpha), "PREDATION");
    return NameSize().y;
}

void Shade(ImDrawList* draw, float amount)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 low = viewport->Pos;
    const ImVec2 high{low.x + viewport->Size.x, low.y + viewport->Size.y};
    const ImU32 dark = Faded(IM_COL32(3, 4, 6, 235), amount);
    const ImU32 light = Faded(IM_COL32(3, 4, 6, 120), amount);
    draw->AddRectFilledMultiColor(low, high, dark, light, light, dark);
}

bool Panel(const char* id, const ImVec2& size)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 room = viewport->WorkSize;
    const ImVec2 fitted{std::min(size.x, room.x * 0.96f), size.y > 0.0f ? std::min(size.y, room.y * 0.92f) : 0.0f};
    ImGui::SetNextWindowPos({viewport->WorkPos.x + room.x * 0.5f, viewport->WorkPos.y + room.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize(fitted, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.93f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoSavedSettings;
    if (size.y <= 0.0f)
    {
        flags |= ImGuiWindowFlags_AlwaysAutoResize;
    }
    const bool open = ImGui::Begin(id, nullptr, flags);
    const ImVec2 at = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + ImGui::GetWindowSize().x, at.y + 3.0f}, kAmber);
    return open;
}

bool Page(const char* id)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 room = viewport->WorkSize;
    constexpr float kWidest = 1400.0f;
    ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(room, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.93f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::max(room.x * 0.045f, (room.x - kWidest) * 0.5f), std::max(room.y * 0.055f, 26.0f)));
    const bool open = ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar |
                                                   ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    ImGui::GetWindowDrawList()->AddRectFilled(viewport->WorkPos, {viewport->WorkPos.x + room.x, viewport->WorkPos.y + 3.0f}, kAmber);
    return open;
}

int List(const std::vector<Entry>& entries, const ImVec2& at, std::map<std::string, float>& hover, std::string& hovered, const std::function<void()>& tick)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImFont* font = Font();
    constexpr float kEntry = 27.0f;
    constexpr float kSmall = 15.0f;
    const float ease = std::min(ImGui::GetIO().DeltaTime * 14.0f, 1.0f);
    int chosen = -1;
    bool any = false;
    float y = at.y;
    for (const Entry& entry : entries)
    {
        const float under = entry.under.empty() ? 0.0f : kSmall + 4.0f;
        const float high = kEntry + 20.0f + under;
        const float wide = std::max(300.0f, std::max(font->CalcTextSizeA(kEntry, FLT_MAX, 0.0f, entry.label).x, font->CalcTextSizeA(kSmall, FLT_MAX, 0.0f, entry.under.c_str()).x) + 60.0f);
        ImGui::SetCursorScreenPos({at.x - 18.0f, y});
        if (ImGui::InvisibleButton(entry.label, {wide, high}))
        {
            chosen = entry.action;
        }
        const bool over = ImGui::IsItemHovered();
        any = any || over;
        if (over && hovered != entry.label)
        {
            hovered = entry.label;
            tick();
        }
        float& shown = hover[entry.label];
        shown += ((over ? 1.0f : 0.0f) - shown) * ease;
        draw->AddRectFilledMultiColor({at.x - 18.0f, y}, {at.x - 18.0f + wide, y + high}, Faded(IM_COL32(232, 152, 62, 70), shown), IM_COL32(232, 152, 62, 0), IM_COL32(232, 152, 62, 0),
                                      Faded(IM_COL32(232, 152, 62, 70), shown));
        draw->AddRectFilled({at.x - 18.0f, y}, {at.x - 14.0f, y + high}, Faded(kAmber, shown));
        const float x = at.x + 6.0f * shown;
        draw->AddText(font, kEntry, {x + 1.5f, y + 11.0f}, IM_COL32(0, 0, 0, 170), entry.label);
        draw->AddText(font, kEntry, {x, y + 9.5f}, over ? IM_COL32(255, 250, 244, 255) : IM_COL32(206, 212, 216, 255), entry.label);
        if (under > 0.0f)
        {
            draw->AddText(font, kSmall, {x + 1.0f, y + 11.0f + kEntry}, kQuiet, entry.under.c_str());
        }
        y += high + 11.0f;
    }
    if (!any)
    {
        hovered.clear();
    }
    return chosen;
}

void Heading(const char* text)
{
    ImGui::PushFont(nullptr, 27.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kPale);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy({0.0f, 4.0f});
}

void Section(const char* text)
{
    ImGui::Dummy({0.0f, 4.0f});
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    ImFont* font = Font();
    constexpr float kSize = 14.0f;
    float x = at.x;
    for (const char* c = text; *c != '\0'; ++c)
    {
        ImGui::GetWindowDrawList()->AddText(font, kSize, {x, at.y}, kAmber, c, c + 1);
        x += font->CalcTextSizeA(kSize, FLT_MAX, 0.0f, c, c + 1).x + 1.6f;
    }
    ImGui::GetWindowDrawList()->AddRectFilled({at.x + Spread(font, kSize, text, 1.6f) + 14.0f, at.y + kSize * 0.5f}, {at.x + wide, at.y + kSize * 0.5f + 1.0f}, IM_COL32(70, 76, 82, 140));
    ImGui::Dummy({wide, kSize + 2.0f});
}

bool Button(const char* label, bool main, const ImVec2& size)
{
    if (main)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(190, 118, 40, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(222, 144, 56, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(160, 98, 32, 255));
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(16, 12, 8, 255));
    }
    const bool pressed = ImGui::Button(label, {size.x, size.y > 0.0f ? size.y : kRow});
    if (main)
    {
        ImGui::PopStyleColor(4);
    }
    return pressed;
}

int Tabs(const char* const* names, int count, int now)
{
    int chosen = -1;
    for (int i = 0; i < count; ++i)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool on = i == now;
        ImGui::PushID(i);
        if (ImGui::Selectable("##tab", on, ImGuiSelectableFlags_None, {0.0f, 32.0f}))
        {
            chosen = i;
        }
        ImGui::PopID();
        ImGui::GetWindowDrawList()->AddText({at.x + 14.0f, at.y + (32.0f - ImGui::GetTextLineHeight()) * 0.5f}, on ? kPale : kQuiet, names[i]);
        if (on)
        {
            ImGui::GetWindowDrawList()->AddRectFilled({at.x, at.y - 2.0f}, {at.x + 3.0f, at.y + 34.0f}, kAmber);
        }
    }
    return chosen;
}

bool Switch(const char* id, bool& on)
{
    const float high = ImGui::GetFrameHeight();
    constexpr float kWide = 46.0f;
    constexpr float kHigh = 22.0f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, {kWide, high});
    if (pressed)
    {
        on = !on;
    }
    const float shown = Eased(ImGui::GetItemID(), on);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float top = at.y + (high - kHigh) * 0.5f;
    const float alpha = ImGui::GetStyle().Alpha;
    draw->AddRectFilled({at.x, top}, {at.x + kWide, top + kHigh}, Faded(ImGui::IsItemHovered() ? IM_COL32(58, 64, 70, 255) : IM_COL32(40, 45, 50, 255), alpha), kHigh * 0.5f);
    draw->AddRectFilled({at.x, top}, {at.x + kWide, top + kHigh}, Faded(IM_COL32(206, 130, 46, 255), shown * alpha), kHigh * 0.5f);
    draw->AddCircleFilled({at.x + kHigh * 0.5f + shown * (kWide - kHigh), top + kHigh * 0.5f}, kHigh * 0.5f - 3.0f, Faded(kPale, alpha), 24);
    return pressed;
}

bool Slider(const char* id, float& value, float low, float high, const char* format)
{
    const float tall = ImGui::GetFrameHeight();
    constexpr float kNumber = 74.0f;
    const float wide = std::max(ImGui::GetContentRegionAvail().x - kNumber, 60.0f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, {wide, tall});
    constexpr float kKnob = 8.0f;
    bool changed = false;
    if (ImGui::IsItemActive())
    {
        const float share = std::clamp((ImGui::GetIO().MousePos.x - at.x - kKnob) / (wide - kKnob * 2.0f), 0.0f, 1.0f);
        const float now = low + (high - low) * share;
        changed = std::abs(now - value) > (high - low) * 0.0005f;
        value = changed ? now : value;
    }
    const bool lit = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const float share = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    const float x = at.x + kKnob + share * (wide - kKnob * 2.0f);
    const float y = at.y + tall * 0.5f;
    const float alpha = ImGui::GetStyle().Alpha;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled({at.x, y - 2.0f}, {at.x + wide, y + 2.0f}, Faded(IM_COL32(52, 58, 64, 255), alpha), 2.0f);
    draw->AddRectFilled({at.x, y - 2.0f}, {x, y + 2.0f}, Faded(IM_COL32(206, 130, 46, 255), alpha), 2.0f);
    draw->AddCircleFilled({x, y}, lit ? kKnob : kKnob - 1.5f, Faded(kPale, alpha), 24);
    char number[32];
    std::snprintf(number, sizeof(number), format, static_cast<double>(value));
    const ImVec2 extent = ImGui::CalcTextSize(number);
    draw->AddText({at.x + wide + kNumber - extent.x, y - extent.y * 0.5f}, Faded(kQuiet, alpha), number);
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::Dummy({kNumber, tall});
    return changed;
}

int Pick(const char* id, const std::string& shown, const std::vector<std::string>& choices, int now)
{
    int chosen = -1;
    if (ImGui::BeginCombo(id, shown.c_str(), ImGuiComboFlags_HeightLarge))
    {
        for (int i = 0; i < static_cast<int>(choices.size()); ++i)
        {
            ImGui::PushID(i);
            if (ImGui::Selectable(choices[static_cast<size_t>(i)].c_str(), i == now))
            {
                chosen = i;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return chosen;
}

void Help(const char* text, Cost cost)
{
    constexpr float kRound = 9.0f;
    const float high = ImGui::GetFrameHeight();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy({kRound * 2.0f, high});
    const bool over = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    // The ring round the mark as it is drawn, which is on whole pixels and not in the middle of its line
    ImFont* font = Font();
    constexpr float kMark = 14.0f;
    const ImFontGlyph* mark = font->GetFontBaked(kMark)->FindGlyph('?');
    const ImVec2 within{(mark->X0 + mark->X1) * 0.5f, (mark->Y0 + mark->Y1) * 0.5f};
    const ImVec2 put{std::round(at.x + kRound - within.x), std::round(at.y + high * 0.5f - within.y)};
    const ImVec2 middle{put.x + within.x, put.y + within.y};
    if (over)
    {
        draw->AddCircleFilled(middle, kRound, kAmber, 24);
    }
    else
    {
        draw->AddCircle(middle, kRound - 0.5f, IM_COL32(130, 135, 135, 200), 24, 1.2f);
    }
    draw->AddText(font, kMark, put, over ? kInk : IM_COL32(170, 174, 174, 255), "?");
    if (!over)
    {
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
    if (ImGui::BeginTooltip())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 330.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        if (cost != Cost::None)
        {
            static constexpr const char* kWords[] = {"", "Small", "Medium", "Large", "Very large"};
            ImGui::Dummy({0.0f, 2.0f});
            ImGui::TextDisabled("Frame rate cost");
            ImGui::SameLine();
            const ImVec2 bar = ImGui::GetCursorScreenPos();
            const int full = static_cast<int>(cost);
            for (int i = 0; i < 4; ++i)
            {
                const float x = bar.x + static_cast<float>(i) * 17.0f;
                const float y = bar.y + ImGui::GetTextLineHeight() * 0.5f - 5.0f;
                ImGui::GetWindowDrawList()->AddRectFilled({x, y}, {x + 14.0f, y + 10.0f}, i < full ? (full >= 3 ? kWarn : kAmber) : IM_COL32(70, 74, 75, 255));
            }
            ImGui::Dummy({17.0f * 4.0f, ImGui::GetTextLineHeight()});
            ImGui::SameLine();
            ImGui::TextUnformatted(kWords[full]);
        }
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(2);
}

int Confirm(const char* id, const char* title, const std::string& said, const char* yes)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({520.0f, 0.0f}, ImGuiCond_Always);
    int answer = 0;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36.0f, 30.0f));
    if (ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
    {
        const ImVec2 at = ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + ImGui::GetWindowSize().x, at.y + 3.0f}, kAmber);
        ImGui::PushFont(nullptr, 27.0f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(title);
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(184, 188, 187, 255));
        ImGui::TextUnformatted(said.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::Dummy({0.0f, 12.0f});
        const float each = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (Button("Cancel", false, {each, 42.0f}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            answer = -1;
        }
        ImGui::SameLine();
        if (Button(yes, true, {each, 42.0f}))
        {
            answer = 1;
        }
        if (answer != 0)
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    return answer;
}

bool Code(const char* id, const std::string& code, const char* waiting, const char* button)
{
    constexpr float kHigh = 68.0f;
    constexpr float kButton = 92.0f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(at, {at.x + wide, at.y + kHigh}, IM_COL32(24, 28, 32, 255));
    draw->AddRect(at, {at.x + wide, at.y + kHigh}, IM_COL32(74, 82, 88, 160));
    ImFont* font = Font();
    const std::string& shown = code.empty() ? std::string(waiting) : code;
    const float room = wide - (code.empty() ? 0.0f : kButton) - 32.0f;
    float size = code.empty() ? 18.0f : 42.0f;
    ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, shown.c_str());
    if (extent.x > room)
    {
        size *= room / extent.x;
        extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, shown.c_str());
    }
    draw->AddText(font, size, {at.x + 16.0f + (room - extent.x) * 0.5f, at.y + (kHigh - extent.y) * 0.5f}, code.empty() ? kQuiet : kPale, shown.c_str());
    bool pressed = false;
    if (!code.empty())
    {
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos({at.x + wide - kButton, at.y + 1.0f});
        pressed = Button(button, true, {kButton - 1.0f, kHigh - 2.0f});
        ImGui::PopID();
        ImGui::SetCursorScreenPos({at.x, at.y});
    }
    ImGui::Dummy({wide, kHigh});
    return pressed;
}

} // namespace Menu
} // namespace pred
