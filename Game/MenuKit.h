#pragma once

#include <imgui.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace pred
{
// What the title, the pause screen, the lobby and the settings are drawn with
namespace Menu
{
constexpr ImU32 kAmber = IM_COL32(232, 152, 62, 255);
constexpr ImU32 kPale = IM_COL32(236, 240, 242, 255);
constexpr ImU32 kQuiet = IM_COL32(146, 154, 160, 255);
constexpr ImU32 kInk = IM_COL32(16, 12, 8, 255);
constexpr ImU32 kWarn = IM_COL32(214, 108, 84, 255);

// The menus' font and colors, for as long as this lives
struct Look
{
    Look();
    ~Look();
    Look(const Look&) = delete;
    Look& operator=(const Look&) = delete;
};

ImFont* Font();

// The game's name, its top left at a place. Returns how tall it is
float Name(ImDrawList* draw, const ImVec2& at, float alpha);
ImVec2 NameSize();

// The picture behind a menu darkened, most at the left
void Shade(ImDrawList* draw, float amount);

// A panel in the middle of the window; closed again by ImGui::End
bool Panel(const char* id, const ImVec2& size);
// The same over the whole of it
bool Page(const char* id);
struct Entry
{
    const char* label = "";
    int action = 0;
    std::string under; // said below it, small
};
// A column of choices. The action of the one clicked, or -1
int List(const std::vector<Entry>& entries, const ImVec2& at, std::map<std::string, float>& hover, std::string& hovered, const std::function<void()>& tick);

// The pages of a screen, down its left. The one clicked, or -1
int Tabs(const char* const* names, int count, int now);

void Heading(const char* text);
void Section(const char* text);

// A button across the panel; `main` for the one most come for
bool Button(const char* label, bool main = false, const ImVec2& size = {-1.0f, 0.0f});
bool Switch(const char* id, bool& on);
bool Slider(const char* id, float& value, float low, float high, const char* format);
// One of several, from a list that drops down. Which was chosen, or -1
int Pick(const char* id, const std::string& shown, const std::vector<std::string>& choices, int now);

// How much a setting costs the frame rate
enum class Cost
{
    None,
    Little,
    Some,
    Much,
    Most
};
// A question mark to point at, for what a setting does
void Help(const char* text, Cost cost);

// Asked before something that cannot be taken back, opened by ImGui::OpenPopup(id). 1 for yes, -1 for no, 0 while it waits
int Confirm(const char* id, const char* title, const std::string& said, const char* yes);

// A code to read out or copy, as large as its box lets it be. Whether its button was pressed
bool Code(const char* id, const std::string& code, const char* waiting, const char* button);

} // namespace Menu
} // namespace pred
