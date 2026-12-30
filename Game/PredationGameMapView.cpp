// The navigation map

#include "Game/PredationGame.h"

#include "Engine/Core/Log.h"
#include "Engine/Debug/ImGuiLayer.h"
#include "Engine/Render/Renderer.h"

#include <imgui.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace pred
{
namespace
{
constexpr float kTau = 6.28318530718f;
constexpr float kDegrees = 0.0174532925f;

constexpr float kGalaxyNearest = 6.0f;
constexpr float kGalaxyFurthest = 150.0f;
constexpr float kSystemNearest = 0.6f;
constexpr float kBodyNearest = 1.8f;
constexpr float kBodyFurthest = 5.0f;
// A press that moves less than this many pixels is a click
constexpr float kClickSlop = 4.0f;

constexpr ImU32 kAmber = IM_COL32(236, 156, 64, 255);
constexpr ImU32 kText = IM_COL32(220, 226, 230, 255);
constexpr ImU32 kDim = IM_COL32(130, 138, 146, 255);
constexpr ImU32 kShipColour = IM_COL32(255, 236, 200, 240);
constexpr ImU32 kStation = IM_COL32(168, 214, 196, 255);
constexpr ImU32 kNight = IM_COL32(130, 160, 230, 255);
constexpr ImU32 kGo = IM_COL32(120, 220, 140, 255);
constexpr ImU32 kHub = IM_COL32(150, 220, 255, 255);
constexpr ImVec4 kAmberText{0.93f, 0.61f, 0.25f, 1.0f};
constexpr ImVec4 kDimText{0.55f, 0.58f, 0.62f, 1.0f};
constexpr ImVec4 kGoText{0.47f, 0.86f, 0.55f, 1.0f};

// The panels over the map: how far in from its edges, how far down under the top bar, and how wide each is
constexpr float kEdge = 16.0f;
constexpr float kUnder = 74.0f;
constexpr float kLeftWide = 320.0f;
constexpr float kRightWide = 340.0f;

constexpr ImGuiWindowFlags kPanel = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;

uint32_t Abgr(int r, int g, int b, int a)
{
    return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(r);
}

int Byte(float value)
{
    return static_cast<int>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

uint32_t AbgrOf(const glm::vec3& colour, float alpha)
{
    return Abgr(Byte(colour.r), Byte(colour.g), Byte(colour.b), Byte(alpha));
}

ImU32 Colour(const glm::vec3& colour, float alpha)
{
    return IM_COL32(Byte(colour.r), Byte(colour.g), Byte(colour.b), Byte(alpha));
}

ImU32 Faded(ImU32 colour, float alpha)
{
    const float a = static_cast<float>((colour >> IM_COL32_A_SHIFT) & 0xFFu) * std::clamp(alpha, 0.0f, 1.0f);
    return (colour & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT);
}

std::string About(float seconds)
{
    if (seconds < 50.0f)
    {
        return "under a minute";
    }
    const int minutes = static_cast<int>(std::round(seconds / 60.0f));
    return "about " + std::to_string(std::max(minutes, 1)) + " min";
}

std::string Number(float value, int places)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.*f", places, static_cast<double>(value));
    return text;
}

bool Contains(const std::string& text, const char* search)
{
    std::string a = text;
    std::string b = search;
    for (char& c : a)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    for (char& c : b)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return a.find(b) != std::string::npos;
}

// How the panels look
struct MapStyle
{
    MapStyle()
    {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.03f, 0.04f, 0.05f, 0.86f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.93f, 0.61f, 0.25f, 0.30f));
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.93f, 0.61f, 0.25f, 0.24f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.93f, 0.61f, 0.25f, 0.13f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0.93f, 0.61f, 0.25f, 0.32f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.93f, 0.61f, 0.25f, 0.20f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.93f, 0.61f, 0.25f, 0.38f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.93f, 0.61f, 0.25f, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1.0f, 1.0f, 1.0f, 0.06f));
        ImGui::PushStyleColor(ImGuiCol_Separator, ImVec4(0.93f, 0.61f, 0.25f, 0.25f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 3.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 5.0f));
    }
    ~MapStyle()
    {
        ImGui::PopStyleVar(5);
        ImGui::PopStyleColor(11);
    }
    MapStyle(const MapStyle&) = delete;
    MapStyle& operator=(const MapStyle&) = delete;
};

// The box of what the marks are, in the bottom corner
float LegendHigh(size_t marks)
{
    return 2.0f * ImGui::GetStyle().WindowPadding.y + static_cast<float>(marks) * (ImGui::GetTextLineHeight() + 7.0f) - 7.0f;
}

// The next panel is down the left, or in the top right corner and as tall as what is in it
void Column(bool right)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (!right)
    {
        ImGui::SetNextWindowPos({viewport->Pos.x + kEdge, viewport->Pos.y + kUnder});
        ImGui::SetNextWindowSize({kLeftWide, viewport->Size.y - kUnder - kEdge});
        return;
    }
    ImGui::SetNextWindowPos({viewport->Pos.x + viewport->Size.x - kEdge - kRightWide, viewport->Pos.y + kUnder});
    ImGui::SetNextWindowSizeConstraints({kRightWide, 0.0f}, {kRightWide, viewport->Size.y - kUnder - LegendHigh(6) - kEdge - 12.0f});
}

// A panel's section
void Section(const char* title)
{
    ImGui::Dummy({0.0f, 5.0f});
    ImGui::TextColored(kAmberText, "%s", title);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine({at.x, at.y - 1.0f}, {at.x + ImGui::GetContentRegionAvail().x, at.y - 1.0f}, IM_COL32(236, 156, 64, 70));
    ImGui::Spacing();
}

// Words in a colour, wrapped at the panel's edge
void Wrapped(const ImVec4& colour, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextWrappedV(format, args);
    ImGui::PopStyleColor();
    va_end(args);
}

// A panel's title
void Title(const std::string& title, const std::string& under)
{
    ImGui::SetWindowFontScale(1.45f);
    ImGui::TextWrapped("%s", title.c_str());
    ImGui::SetWindowFontScale(1.0f);
    if (!under.empty())
    {
        Wrapped(kDimText, "%s", under.c_str());
    }
}

// A name and its value on one line, the values lined up
void Row(const char* what, const std::string& value, bool known = true)
{
    ImGui::TextColored(kDimText, "%s", what);
    ImGui::SameLine(std::max(132.0f, ImGui::CalcTextSize(what).x + 32.0f));
    if (known)
    {
        ImGui::TextWrapped("%s", value.c_str());
    }
    else
    {
        ImGui::TextColored(kDimText, "Unknown");
    }
}

// A tag to the right of a list's line
void Tag(const char* text, ImU32 colour)
{
    const float width = ImGui::CalcTextSize(text).x;
    ImGui::SameLine(std::max(ImGui::GetWindowContentRegionMax().x - width - 4.0f, 120.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

ImVec2 TextSize(const char* text, float size)
{
    return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
}

// Words on the picture, shadowed so they read over anything
void Label(ImDrawList* draw, const ImVec2& at, ImU32 colour, const char* text, float size)
{
    ImFont* font = ImGui::GetFont();
    draw->AddText(font, size, {at.x + 1.0f, at.y + 1.0f}, Faded(IM_COL32(0, 0, 0, 210), static_cast<float>((colour >> IM_COL32_A_SHIFT) & 0xFFu) / 255.0f), text);
    draw->AddText(font, size, at, colour, text);
}

void Diamond(ImDrawList* draw, const ImVec2& at, float r, ImU32 colour, bool filled)
{
    const ImVec2 points[4] = {{at.x, at.y - r}, {at.x + r, at.y}, {at.x, at.y + r}, {at.x - r, at.y}};
    if (filled)
    {
        draw->AddConvexPolyFilled(points, 4, colour);
    }
    else
    {
        draw->AddPolyline(points, 4, colour, ImDrawFlags_Closed, 1.5f);
    }
}

// A landing area's mark by what the orbit scan makes of it (RegionKindDef::category), on a dark plate so it reads over the globe
void CategoryMark(ImDrawList* draw, const ImVec2& at, const std::string& category, float r, ImU32 colour)
{
    const float alpha = static_cast<float>((colour >> IM_COL32_A_SHIFT) & 0xFFu) / 255.0f;
    draw->AddCircleFilled(at, r * 1.5f, Faded(IM_COL32(6, 9, 13, 215), alpha), 24);
    draw->AddCircle(at, r * 1.5f, colour, 24, 1.3f);
    const float line = std::max(r * 0.2f, 1.2f);
    if (category == "structure")
    {
        // Two blocks of building, the taller with a mast
        draw->AddRectFilled({at.x - r * 0.85f, at.y - r * 0.35f}, {at.x - r * 0.05f, at.y + r * 0.7f}, colour);
        draw->AddRectFilled({at.x + r * 0.1f, at.y - r * 0.75f}, {at.x + r * 0.8f, at.y + r * 0.7f}, colour);
        draw->AddLine({at.x + r * 0.45f, at.y - r * 0.75f}, {at.x + r * 0.45f, at.y - r * 1.05f}, colour, line);
    }
    else if (category == "port")
    {
        // A station with a ship at its side
        draw->AddRectFilled({at.x - r * 0.75f, at.y - r * 0.95f}, {at.x - r * 0.35f, at.y + r * 0.95f}, colour);
        draw->AddRectFilled({at.x - r * 0.35f, at.y - r * 0.14f}, {at.x + r * 0.25f, at.y + r * 0.14f}, colour);
        const ImVec2 hull[4] = {{at.x + r * 0.55f, at.y - r * 0.75f}, {at.x + r * 0.88f, at.y - r * 0.1f}, {at.x + r * 0.88f, at.y + r * 0.7f}, {at.x + r * 0.25f, at.y + r * 0.7f}};
        draw->AddConvexPolyFilled(hull, 4, colour);
    }
    else if (category == "station")
    {
        // A spine with modules across it
        draw->AddRectFilled({at.x - r * 0.16f, at.y - r * 1.0f}, {at.x + r * 0.16f, at.y + r * 1.0f}, colour);
        for (const float across : {-0.62f, 0.02f, 0.62f})
        {
            const float wide = across == 0.02f ? 0.95f : 0.6f;
            draw->AddRectFilled({at.x - r * wide, at.y + r * (across - 0.17f)}, {at.x + r * wide, at.y + r * (across + 0.17f)}, colour);
        }
    }
    else if (category == "drifter")
    {
        // A ship from above, canted over
        const auto turned = [&](float x, float y) { return ImVec2{at.x + r * (x * 0.82f - y * 0.57f), at.y + r * (x * 0.57f + y * 0.82f)}; };
        const ImVec2 hull[5] = {turned(0.0f, -1.05f), turned(0.34f, -0.35f), turned(0.34f, 0.7f), turned(-0.34f, 0.7f), turned(-0.34f, -0.35f)};
        draw->AddConvexPolyFilled(hull, 5, colour);
        for (const float side : {-1.0f, 1.0f})
        {
            draw->AddLine(turned(side * 0.62f, 0.1f), turned(side * 0.62f, 0.95f), colour, line * 1.4f);
        }
    }
    else if (category == "wreck")
    {
        // A hull broken in two, a piece off it
        const ImVec2 bow[4] = {{at.x - r * 0.95f, at.y + r * 0.1f}, {at.x - r * 0.15f, at.y - r * 0.55f}, {at.x - r * 0.05f, at.y - r * 0.1f}, {at.x - r * 0.75f, at.y + r * 0.5f}};
        const ImVec2 stern[4] = {{at.x + r * 0.15f, at.y + r * 0.05f}, {at.x + r * 0.55f, at.y - r * 0.2f}, {at.x + r * 0.95f, at.y + r * 0.45f}, {at.x + r * 0.35f, at.y + r * 0.7f}};
        draw->AddConvexPolyFilled(bow, 4, colour);
        draw->AddConvexPolyFilled(stern, 4, colour);
        draw->AddCircleFilled({at.x + r * 0.05f, at.y - r * 0.7f}, r * 0.14f, colour);
    }
    else if (category == "signal")
    {
        // A mast sending
        draw->AddLine({at.x, at.y - r * 0.2f}, {at.x, at.y + r * 0.8f}, colour, line);
        draw->AddLine({at.x - r * 0.35f, at.y + r * 0.8f}, {at.x + r * 0.35f, at.y + r * 0.8f}, colour, line);
        draw->AddCircleFilled({at.x, at.y - r * 0.3f}, r * 0.2f, colour);
        for (const float side : {-1.0f, 1.0f})
        {
            const float middle = side > 0.0f ? 0.0f : 3.14159265f;
            for (const float reach : {0.55f, 0.95f})
            {
                draw->PathArcTo({at.x, at.y - r * 0.3f}, r * reach, middle - 0.6f, middle + 0.6f, 10);
                draw->PathStroke(colour, 0, line);
            }
        }
    }
    else if (category == "survey")
    {
        // A marker flag in the ground
        draw->AddLine({at.x - r * 0.45f, at.y - r * 0.85f}, {at.x - r * 0.45f, at.y + r * 0.85f}, colour, line);
        const ImVec2 flag[3] = {{at.x - r * 0.45f, at.y - r * 0.85f}, {at.x + r * 0.8f, at.y - r * 0.45f}, {at.x - r * 0.45f, at.y - r * 0.05f}};
        draw->AddConvexPolyFilled(flag, 3, colour);
        draw->AddLine({at.x - r * 0.85f, at.y + r * 0.85f}, {at.x + r * 0.2f, at.y + r * 0.85f}, colour, line);
    }
    else if (category == "anomaly")
    {
        draw->AddCircle(at, r * 0.85f, colour, 0, line);
        draw->AddCircleFilled(at, r * 0.3f, colour);
    }
    else
    {
        draw->AddCircleFilled(at, r * 0.45f, colour);
    }
}

// What is under the pointer, on a plate by it
void HoverCard(const ImVec2& mouse, const std::string& title, const std::vector<std::pair<std::string, ImU32>>& lines, const std::string& category, ImU32 accent)
{
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float big = ImGui::GetFontSize() * 1.15f;
    const float body = ImGui::GetFontSize();
    const float pad = 12.0f;
    const float icon = category.empty() ? 0.0f : 30.0f;
    float wide = TextSize(title.c_str(), big).x + icon;
    for (const auto& [text, colour] : lines)
    {
        wide = std::max(wide, TextSize(text.c_str(), body).x);
    }
    const float high = pad * 2.0f + big + 6.0f + static_cast<float>(lines.size()) * (body + 3.0f);
    const ImVec2 view = ImGui::GetMainViewport()->Size;
    ImVec2 min{mouse.x + 22.0f, mouse.y + 18.0f};
    if (min.x + wide + pad * 2.0f > view.x - 8.0f)
    {
        min.x = mouse.x - 22.0f - wide - pad * 2.0f;
    }
    if (min.y + high > view.y - 70.0f)
    {
        min.y = mouse.y - 18.0f - high;
    }
    const ImVec2 max{min.x + wide + pad * 2.0f, min.y + high};
    draw->AddRectFilled(min, max, IM_COL32(8, 11, 15, 238), 3.0f);
    draw->AddRect(min, max, IM_COL32(70, 78, 88, 255), 3.0f);
    draw->AddRectFilled(min, {min.x + 3.0f, max.y}, accent, 3.0f, ImDrawFlags_RoundCornersLeft);
    float y = min.y + pad;
    if (!category.empty())
    {
        CategoryMark(draw, {min.x + pad + 10.0f, y + big * 0.5f}, category, 6.5f, accent);
    }
    draw->AddText(ImGui::GetFont(), big, {min.x + pad + icon, y}, kText, title.c_str());
    y += big + 6.0f;
    draw->AddLine({min.x + pad, y - 3.0f}, {max.x - pad, y - 3.0f}, IM_COL32(52, 58, 66, 255));
    for (const auto& [text, colour] : lines)
    {
        draw->AddText(ImGui::GetFont(), body, {min.x + pad, y + 2.0f}, colour, text.c_str());
        y += body + 3.0f;
    }
}

// The time of day at a place, from where its sun is
std::string LocalTime(const glm::vec3& sun, const LandingRegion& region)
{
    const float sunLon = std::atan2(sun.z, sun.x);
    const float hourAngle = std::remainder(region.latLon.y * kDegrees - sunLon, kTau);
    float hours = 12.0f - hourAngle / kTau * 24.0f;
    hours = std::fmod(hours + 24.0f, 24.0f);
    char text[16];
    std::snprintf(text, sizeof(text), "%02d:%02d", static_cast<int>(hours), static_cast<int>(std::fmod(hours, 1.0f) * 60.0f));
    return std::string(text);
}

void Brackets(ImDrawList* draw, const ImVec2& at, float r, ImU32 colour)
{
    const float arm = r * 0.45f;
    for (int i = 0; i < 4; ++i)
    {
        const float sx = (i & 1) != 0 ? 1.0f : -1.0f;
        const float sy = (i & 2) != 0 ? 1.0f : -1.0f;
        const ImVec2 corner{at.x + sx * r, at.y + sy * r};
        draw->AddLine(corner, {corner.x - sx * arm, corner.y}, colour, 1.6f);
        draw->AddLine(corner, {corner.x, corner.y - sy * arm}, colour, 1.6f);
    }
}

constexpr ImU32 kJob = IM_COL32(255, 112, 48, 255);
void JobMark(ImDrawList* draw, const ImVec2& at, float r, float fade)
{
    const float beat = static_cast<float>(std::fmod(ImGui::GetTime(), 1.4) / 1.4);
    draw->AddCircle(at, r, Faded(kJob, fade), 0, 2.0f);
    draw->AddCircle(at, r + beat * 14.0f, Faded(kJob, fade * (1.0f - beat) * 0.8f), 0, 2.0f);
    const float tip = at.y - r - 4.0f - 3.0f * std::sin(beat * kTau);
    draw->AddTriangleFilled({at.x, tip}, {at.x - 7.0f, tip - 12.0f}, {at.x + 7.0f, tip - 12.0f}, Faded(kJob, fade));
}

// A label under a point, centred on it
void LabelUnder(ImDrawList* draw, const ImVec2& at, float gap, ImU32 colour, const std::string& first, ImU32 quiet, const std::string& second, float size,
                float smaller)
{
    const ImVec2 one = TextSize(first.c_str(), size);
    Label(draw, {at.x - one.x * 0.5f, at.y + gap}, colour, first.c_str(), size);
    if (!second.empty())
    {
        const ImVec2 two = TextSize(second.c_str(), smaller);
        Label(draw, {at.x - two.x * 0.5f, at.y + gap + one.y}, quiet, second.c_str(), smaller);
    }
}

glm::vec3 Globe(const glm::vec2& latLon)
{
    const float lat = latLon.x * kDegrees;
    const float lon = latLon.y * kDegrees;
    return {std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon)};
}

std::string LatLonText(const glm::vec2& latLon)
{
    return Number(std::abs(latLon.x), 1) + (latLon.x >= 0.0f ? " N   " : " S   ") + Number(std::abs(latLon.y), 1) + (latLon.y >= 0.0f ? " E" : " W");
}

} // namespace

// Opening and closing

void PredationGame::OpenSystemMap()
{
    if (CurrentSystem() == nullptr)
    {
        return;
    }
    m_mapOpen = true;
    // Asked of the host
    AskCampaign(CampaignAction::HoldMap, 1);
    m_inventoryOpen = false;
    CloseLoadout();
    CloseSuitLocker();
    m_wantMouseCaptured = false;
    UpdateMouseCapture();
    m_mapDragButton = -1;
    // One taken on since it was last open
    const CampaignState::Contract* fresh = nullptr;
    for (const CampaignState::Contract& contract : m_campaign.contracts)
    {
        if (contract.status == CampaignState::Contract::Status::Accepted && m_mapJobsSeen.insert(contract.id).second)
        {
            fresh = &contract;
        }
    }
    if (fresh != nullptr)
    {
        m_mapFramed = true;
        ApplyMapSystem(fresh->system, -1);
        ApplyMapBody(fresh->body, fresh->region);
    }
    else if (!m_mapFramed)
    {
        m_mapFramed = true;
        if (m_campaign.travel.interstellar)
        {
            ApplyMapGalaxy(Travel::GalaxyPosition(m_campaign, m_universe), 60.0f);
        }
        else
        {
            // The whole system, with where the ship is (or is going) picked out
            ApplyMapSystem(m_campaign.system, -1);
            m_mapSelected = m_campaign.travel.underway ? m_campaign.travel.target : m_campaign.body;
        }
    }
    PlayNamed("UI/confirm", m_renderEye, 0.5f, 1.0f, false);
}

void PredationGame::CloseSystemMap()
{
    if (!m_mapOpen)
    {
        return;
    }
    m_mapOpen = false;
    AskCampaign(CampaignAction::HoldMap, 0);
    m_mapHovered = -1;
    m_mapDragButton = -1;
    m_wantMouseCaptured = !m_paused;
    UpdateMouseCapture();
    PlayNamed("UI/back", m_renderEye, 0.5f, 1.0f, false);
}

bool PredationGame::MapWatched() const
{
    return m_sessionMode != SessionMode::Offline && m_mapHolder != kNobody && m_mapHolder != LocalPlayerId();
}

bool PredationGame::OnFile(const StarSystem& system, const Body& body) const
{
    // A picture of it in the records, or taken when the crew was there
    return (m_campaign.Known(system.id.Packed(), body.index) & (CampaignState::kKnownRecords | CampaignState::kKnownVisited)) != 0;
}

namespace
{
// How bright the map's worlds are shown
constexpr float kMapExposure = 0.55f;
constexpr uint16_t kPhotoSize = 320;
} // namespace

void PredationGame::RenderPlanetShot()
{
    // The last one read back, onto the page it was for
    if (m_shotReadIn > 0 && --m_shotReadIn == 0)
    {
        if (const auto found = m_screenPictures.find(m_shotFor); found != m_screenPictures.end())
        {
            found->second->SetShot(kPhotoSize, m_shotPixels);
        }
    }
    if (m_shotWanted.empty() || m_shotWantedFor <= 0 || m_mapOpen || (m_loadoutOpen && m_loadoutGuns))
    {
        return;
    }
    --m_shotWantedFor;
    constexpr uint64_t kNeeds = BGFX_CAPS_TEXTURE_BLIT | BGFX_CAPS_TEXTURE_READ_BACK;
    if (m_shotReadIn > 0 || (bgfx::getCaps()->supported & kNeeds) != kNeeds)
    {
        return;
    }
    const auto take = [this](bgfx::TextureHandle picture)
    {
        if (!bgfx::isValid(m_shotRead))
        {
            m_shotRead = bgfx::createTexture2D(kPhotoSize, kPhotoSize, false, 1, bgfx::TextureFormat::BGRA8, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
            m_shotPixels.resize(static_cast<size_t>(kPhotoSize) * kPhotoSize * 4);
        }
        bgfx::blit(Renderer::kViewMapPhoto + 1, m_shotRead, 0, 0, picture);
        bgfx::readTexture(m_shotRead, m_shotPixels.data());
        m_shotFor = m_shotWanted;
        m_shotReadIn = 3;
    };
    if (m_shotWanted.rfind("good:", 0) == 0)
    {
        // Something of the stores
        static_assert(ItemIcons::kTurnSize == kPhotoSize);
        const std::string key = m_shotWanted.substr(m_shotWanted.rfind("part:") != std::string::npos ? m_shotWanted.rfind("part:") + 5 : 5);
        if (m_itemIcons.Turning(key, Renderer::kViewMapPhoto, static_cast<float>(m_campaign.clock - m_shotFrom) * 0.7f + 0.6f, m_app->GetSceneRenderer(), m_app->GetMeshes()))
        {
            take(m_itemIcons.TurningTexture());
        }
        return;
    }
    unsigned long long in = 0;
    int which = -1;
    int region = -1;
    const bool read = std::sscanf(m_shotWanted.c_str(), "planet:%llu:%d:%d", &in, &which, &region) == 3;
    const StarSystem* system = read ? m_universe.System(SystemId::Unpack(in)) : nullptr;
    if (system == nullptr || !m_planets.IsValid() || which < 0 || which >= static_cast<int>(system->bodies.size()))
    {
        return;
    }
    const Body& body = system->bodies[static_cast<size_t>(which)];
    // The work's side of it round to the front first
    float turn = static_cast<float>(m_campaign.clock - m_shotFrom) * 0.12f;
    if (region >= 0 && region < static_cast<int>(body.regions.size()))
    {
        const glm::vec3 site = Globe(body.regions[static_cast<size_t>(region)].latLon);
        turn -= std::atan2(site.x, site.z);
    }
    RenderMapPhoto(*system, body, turn);
    if (!m_photoReady)
    {
        return;
    }
    m_photoReady = false;
    take(m_photoTexture);
}

std::string PredationGame::StationWhere(const StarSystem& system, const Body& body)
{
    const Body* planet = system.Find(body.parent);
    return planet != nullptr ? "near " + planet->name : "alone, " + Number(body.orbit, 2) + " AU from the star";
}

void PredationGame::RenderMapPhoto(const StarSystem& system, const Body& ofBody, float turn)
{
    constexpr uint16_t kSize = kPhotoSize;
    // A station has the world it keeps by, or its star
    const bool alone = ofBody.kind == BodyKind::Station && ofBody.parent < 0;
    const Body& body = ofBody.kind == BodyKind::Station && !alone ? system.bodies[static_cast<size_t>(ofBody.parent)] : ofBody;
    if (!bgfx::isValid(m_photoBuffer))
    {
        const uint64_t flags = BGFX_TEXTURE_RT_MSAA_X4 | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
        bgfx::TextureHandle attachments[2] = {bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::BGRA8, flags),
                                              bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::D24S8,
                                                                    BGFX_TEXTURE_RT_MSAA_X4 | BGFX_TEXTURE_RT_WRITE_ONLY)};
        if (!bgfx::isValid(attachments[0]) || !bgfx::isValid(attachments[1]))
        {
            return;
        }
        m_photoBuffer = bgfx::createFrameBuffer(2, attachments, true);
        m_photoTexture = attachments[0];
    }
    // All of it in the frame, its rings too, a little off square
    const Renderer& renderer = m_app->GetRenderer();
    const PlanetLook look = LookNow(body);
    const float across = alone ? 1.0f : std::max(1.0f, look.rings.y);
    const glm::vec3 eye = glm::normalize(glm::vec3(0.0f, 0.35f, 2.9f)) * (3.15f * across);
    const glm::mat4 view = glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    const float fov = glm::radians(40.0f);
    const glm::mat4 projection = renderer.HomogeneousDepth() ? glm::perspectiveRH_NO(fov, 1.0f, 0.05f, 50.0f) : glm::perspectiveRH_ZO(fov, 1.0f, 0.05f, 50.0f);
    const bgfx::ViewId id = Renderer::kViewMapPhoto;
    bgfx::setViewFrameBuffer(id, m_photoBuffer);
    bgfx::setViewRect(id, 0, 0, kSize, kSize);
    bgfx::setViewTransform(id, glm::value_ptr(view), glm::value_ptr(projection));
    bgfx::setViewClear(id, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x090d10ff, 1.0f, 0);
    bgfx::touch(id);
    m_planets.SetCamera(eye, kMapExposure, static_cast<float>(kSize) / fov);
    m_planets.SetOutput(false, BGFX_STATE_DEPTH_TEST_LESS);
    const float time = static_cast<float>(std::fmod(m_campaign.clock, 100000.0));
    if (alone)
    {
        m_planets.Star(id, id, glm::vec3(0.0f), 0.62f, system.starColor, glm::vec3(1.0f, 0.0f, 0.0f), glm::normalize(glm::cross(eye, glm::vec3(1.0f, 0.0f, 0.0f))), time);
        m_photoReady = true;
        return;
    }
    glm::mat4 model = glm::rotate(glm::mat4(1.0f), body.tilt, glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::rotate(model, turn, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 towardsStar = glm::normalize(glm::vec3(-0.75f, 0.25f, 0.6f));
    const glm::vec3 light = glm::mix(system.starColor, glm::vec3(1.0f), 0.3f) * 1.15f;
    m_planets.SetFromMaps(false);
    m_planets.Body(id, model, look, towardsStar, light, time * 0.02f);
    m_planets.SetFromMaps(true);
    m_planets.Rings(id, model, look, towardsStar, light);
    m_photoReady = true;
}

void PredationGame::DestroySystemMapTarget()
{
    if (bgfx::isValid(m_mapBuffer))
    {
        bgfx::destroy(m_mapBuffer);
    }
    m_mapBuffer = BGFX_INVALID_HANDLE;
    m_mapTexture = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_photoBuffer))
    {
        bgfx::destroy(m_photoBuffer);
    }
    if (bgfx::isValid(m_shotRead))
    {
        bgfx::destroy(m_shotRead);
    }
    m_shotRead = BGFX_INVALID_HANDLE;
    m_shotReadIn = 0;
    m_photoBuffer = BGFX_INVALID_HANDLE;
    m_photoTexture = BGFX_INVALID_HANDLE;
    if (m_shipMarkMaking.valid())
    {
        m_shipMarkMaking.wait();
    }
    if (bgfx::isValid(m_shipMark))
    {
        bgfx::destroy(m_shipMark);
    }
    m_shipMark = BGFX_INVALID_HANDLE;
    m_shipMarkKind.clear();
    m_photoReady = false;
    m_mapWidth = 0;
    m_mapHeight = 0;
}

std::string PredationGame::MapRecordsText(uint64_t system)
{
    if (system == m_universe.Home().Packed())
    {
        return "Surveyed: all of it on file";
    }
    return (m_campaign.Known(system, -1) & CampaignState::kKnownRecords) != 0 ? "On file" : "Nothing on file";
}

// The map everybody shares

MapViewMessage PredationGame::MapSnapshot() const
{
    MapViewMessage view;
    view.level = m_mapLevel == MapLevel::Galaxy ? 0 : m_mapLevel == MapLevel::System ? 1 : 2;
    view.system = m_mapSystem;
    view.selected = static_cast<int8_t>(std::clamp(m_mapSelected, -1, 127));
    view.region = static_cast<int8_t>(std::clamp(m_mapRegion, -1, 127));
    view.hasPickedSystem = m_mapHasPickedSystem;
    view.pickedSystem = m_mapPickedSystem;
    const SystemMapView::Wanted wanted = m_mapView.GetWanted();
    view.focus = wanted.focus;
    view.distance = wanted.distance;
    view.yaw = wanted.yaw;
    view.pitch = wanted.pitch;
    return view;
}

namespace
{
bool MapMoved(const MapViewMessage& a, const MapViewMessage& b)
{
    if (a.level != b.level || a.system != b.system || a.selected != b.selected || a.region != b.region || a.hasPickedSystem != b.hasPickedSystem ||
        a.pickedSystem != b.pickedSystem)
    {
        return true;
    }
    const float scale = std::max(std::min(a.distance, b.distance), 1.0e-3f);
    return glm::length(a.focus - b.focus) > scale * 1.0e-3f || std::abs(a.distance - b.distance) > scale * 1.0e-3f ||
           std::abs(std::remainder(a.yaw - b.yaw, kTau)) > 1.0e-3f || std::abs(a.pitch - b.pitch) > 1.0e-3f;
}

} // namespace

void PredationGame::ApplyMapShared(const MapViewMessage& view)
{
    // To the scale and the place it is at, at once (under a fade)
    const MapLevel level = view.level == 0 ? MapLevel::Galaxy : view.level == 1 ? MapLevel::System : MapLevel::Body;
    m_mapTransition.active = false;
    const bool rescaled = level != m_mapLevel || view.system != m_mapSystem || (level == MapLevel::Body && view.selected != m_mapSelected);
    if (level == MapLevel::Galaxy && m_mapLevel != MapLevel::Galaxy)
    {
        ApplyMapGalaxy(view.focus, view.distance);
    }
    else if (level == MapLevel::System && (m_mapLevel != MapLevel::System || view.system != m_mapSystem))
    {
        ApplyMapSystem(view.system, view.selected);
    }
    else if (level == MapLevel::Body && rescaled)
    {
        m_mapSystem = view.system;
        ApplyMapBody(view.selected);
    }
    if (rescaled && m_mapOpen)
    {
        m_mapFadeIn = 1.0f;
    }
    m_mapSystem = view.system;
    m_mapSelected = view.selected;
    m_mapRegion = view.region;
    m_mapHasPickedSystem = view.hasPickedSystem;
    m_mapPickedSystem = view.pickedSystem;
    m_mapView.SetWanted({view.focus, view.distance, view.yaw, view.pitch});
    m_mapFramed = true;
    m_mapMovedBy = view.driver;
    m_mapMovedFor = 2.0f;
    m_mapShared = MapSnapshot();
    m_mapSharedSet = true;
}

void PredationGame::UpdateSharedMap(float dt)
{
    m_mapMovedFor = std::max(m_mapMovedFor - dt, 0.0f);
    if (!m_campaignOpen || m_sessionMode == SessionMode::Offline)
    {
        return;
    }
    // Moved by somebody else
    const std::vector<MapViewMessage> moves = m_sessionMode == SessionMode::Host ? m_host.TakeMapViews() : m_client.TakeMapViews();
    for (const MapViewMessage& move : moves)
    {
        // Only from whoever has it
        if (move.driver == LocalPlayerId() || move.driver >= kMaxPlayers || move.driver != m_mapHolder)
        {
            continue;
        }
        int& seen = m_mapSerialSeen[move.driver];
        if (seen >= 0 && static_cast<int16_t>(move.serial - static_cast<uint16_t>(seen)) <= 0)
        {
            continue;
        }
        seen = move.serial;
        ApplyMapShared(move);
        if (m_sessionMode == SessionMode::Host)
        {
            m_host.SendMapView(move);
        }
    }
    // Moved here
    if (m_mapOpen && !m_mapTransition.active && m_mapHolder == LocalPlayerId())
    {
        const MapViewMessage now = MapSnapshot();
        if (!m_mapSharedSet || MapMoved(now, m_mapShared))
        {
            m_mapShared = now;
            m_mapSharedSet = true;
            m_mapSendPending = true;
        }
    }
    m_mapSendIn -= dt;
    if (m_mapSendPending && m_mapSendIn <= 0.0f)
    {
        m_mapSendIn = 0.1f;
        m_mapSendPending = false;
        MapViewMessage move = m_mapShared;
        move.driver = LocalPlayerId();
        move.serial = ++m_mapSerial;
        if (m_sessionMode == SessionMode::Host)
        {
            m_host.SendMapView(move);
        }
        else
        {
            m_client.SendMapView(move);
        }
    }
}

// The three scales

glm::vec3 PredationGame::ShipOverGlobe(const Body& body)
{
    // Where it really is round the world (Travel::OrbitFrame)
    const StarSystem* system = CurrentSystem();
    if (system == nullptr)
    {
        return glm::vec3(0.0f, 1.2f, 0.0f);
    }
    glm::vec3 out;
    glm::vec3 along;
    Travel::OrbitFrame(m_campaign, *system, body.index, m_campaign.clock, out, along);
    const glm::vec3 over = system->Over(body.index, out, m_campaign.clock);
    return (glm::length(over) > 1.0e-6f ? glm::normalize(over) : glm::vec3(0.0f, 1.0f, 0.0f)) * 1.2f;
}

void PredationGame::ShowMapGalaxy(const glm::vec3& focus, float distance)
{
    QueueMap(MapLevel::Galaxy, 0, -1, focus, distance, m_mapView.FocusPoint(), false);
}

void PredationGame::ShowMapSystem(uint64_t system, int body)
{
    // From the galaxy, into the star
    const bool fromGalaxy = m_mapLevel == MapLevel::Galaxy;
    const glm::vec3 dive = fromGalaxy ? m_universe.Glance(SystemId::Unpack(system)).position : m_mapView.FocusPoint();
    QueueMap(MapLevel::System, system, body, glm::vec3(0.0f), 0.0f, dive, fromGalaxy);
}

void PredationGame::ShowMapBody(int body)
{
    glm::vec3 dive = m_mapView.FocusPoint();
    if (const StarSystem* shown = m_universe.System(m_mapSystem); shown != nullptr && shown->Find(body) != nullptr)
    {
        dive = SystemMapView::Layout(*shown, m_campaign.clock)[static_cast<size_t>(body)].at;
    }
    QueueMap(MapLevel::Body, m_mapSystem, body, glm::vec3(0.0f), 0.0f, dive, true);
}

void PredationGame::ShowMapPlace(uint64_t system, int body, int region)
{
    QueueMap(MapLevel::Body, system, body, glm::vec3(0.0f), 0.0f, m_mapView.FocusPoint(), true, region);
}

void PredationGame::QueueMap(MapLevel level, uint64_t system, int body, const glm::vec3& focus, float distance, const glm::vec3& dive,
                             bool inward, int region)
{
    // A station has no surface to look at: picked out where it is in its system
    if (const StarSystem* in = level == MapLevel::Body ? m_universe.System(system) : nullptr; in != nullptr && in->Find(body) != nullptr && in->Find(body)->kind == BodyKind::Station)
    {
        level = MapLevel::System;
        if (m_mapOpen && m_mapLevel == MapLevel::System && m_mapSystem == system)
        {
            m_mapSelected = body;
            const SystemMapView::Drawn at = SystemMapView::Layout(*in, m_campaign.clock)[static_cast<size_t>(body)];
            m_mapView.Focus(at.at, at.radius * (in->Find(body)->parent >= 0 ? 80.0f : 40.0f));
            return;
        }
    }
    // Not open yet, or nothing on the screen to move
    if (!m_mapOpen || !bgfx::isValid(m_mapTexture))
    {
        if (level == MapLevel::Galaxy)
        {
            ApplyMapGalaxy(focus, distance);
        }
        else if (level == MapLevel::System)
        {
            ApplyMapSystem(system, body);
        }
        else
        {
            if (system != m_mapSystem)
            {
                ApplyMapSystem(system, -1);
            }
            ApplyMapBody(body, region);
        }
        return;
    }
    m_mapTransition.active = true;
    m_mapTransition.time = 0.0f;
    m_mapTransition.to = level;
    m_mapTransition.system = system;
    m_mapTransition.body = body;
    m_mapTransition.region = region;
    m_mapTransition.focus = focus;
    m_mapTransition.distance = distance;
    m_mapTransition.dive = dive;
    m_mapTransition.inward = inward;
    m_mapDragButton = -1;
    // Free to go as close or as far as the dive takes it
    m_mapView.SetLimits(0.0005f, 1.0e7f);
    PlayNamed("UI/click", m_renderEye, 0.3f, inward ? 0.85f : 0.7f, false);
}

void PredationGame::ApplyMapGalaxy(const glm::vec3& focus, float distance)
{
    const bool fromSystem = m_mapLevel != MapLevel::Galaxy;
    m_mapLevel = MapLevel::Galaxy;
    m_mapHovered = -1;
    m_mapHoverRegion = -1;
    m_mapHasHoverSystem = false;
    m_mapView.SetLimits(kGalaxyNearest, kGalaxyFurthest);
    // Out of a system
    m_mapView.Jump(focus, fromSystem ? kGalaxyNearest : distance);
    m_mapView.Focus(focus, distance);
    if (fromSystem)
    {
        m_mapView.FaceFrom(glm::vec3(0.35f, 1.1f, 0.6f));
    }
}

void PredationGame::ApplyMapSystem(uint64_t system, int body)
{
    const StarSystem* shown = m_universe.System(system);
    if (shown == nullptr)
    {
        return;
    }
    const MapLevel from = m_mapLevel;
    m_mapLevel = MapLevel::System;
    if (system != m_mapSystem)
    {
        m_mapSelected = -1;
    }
    m_mapSystem = system;
    m_mapPickedSystem = system;
    m_mapHasPickedSystem = true;
    m_mapHoverRegion = -1;
    const std::vector<SystemMapView::Drawn> drawn = SystemMapView::Layout(*shown, m_campaign.clock);
    float outermost = 10.0f;
    for (const SystemMapView::Drawn& at : drawn)
    {
        outermost = std::max(outermost, glm::length(at.at));
    }
    m_mapView.SetLimits(kSystemNearest, outermost * 3.0f);
    if (const Body* picked = shown->Find(body))
    {
        m_mapSelected = body;
        const SystemMapView::Drawn& at = drawn[picked->index];
        // Back out of a body
        const float wide = picked->kind == BodyKind::Station ? at.radius * 3.0f : at.radius;
        m_mapView.Jump(at.at, from == MapLevel::Body ? wide * 4.0f : wide * 22.0f);
        m_mapView.Focus(at.at, wide * 12.0f);
    }
    else
    {
        // Into a system from the galaxy
        m_mapView.Jump(glm::vec3(0.0f), from == MapLevel::Galaxy ? outermost * 3.0f : outermost * 2.2f);
        m_mapView.Focus(glm::vec3(0.0f), outermost * 2.35f);
    }
}

void PredationGame::ApplyMapBody(int body, int region)
{
    const StarSystem* shown = m_universe.System(m_mapSystem);
    const Body* picked = shown != nullptr ? shown->Find(body) : nullptr;
    if (picked == nullptr)
    {
        return;
    }
    if (picked->kind == BodyKind::Station)
    {
        ApplyMapSystem(m_mapSystem, body);
        return;
    }
    m_mapLevel = MapLevel::Body;
    m_mapSelected = body;
    m_mapHoverRegion = -1;
    // The place the ship is going down to, if it is this body's
    m_mapRegion = -1;
    const bool ours = m_mapSystem == m_campaign.system &&
                      (m_campaign.travel.underway ? m_campaign.travel.target == body : m_campaign.body == body);
    if (ours && m_campaign.travel.region >= 0 && RegionKnown(*picked, m_campaign.travel.region))
    {
        m_mapRegion = m_campaign.travel.region;
    }
    if (region >= 0 && region < static_cast<int>(picked->regions.size()) && RegionKnown(*picked, region))
    {
        m_mapRegion = region;
    }
    // Far enough off for its rings
    const float across = std::max(1.0f, LookNow(*picked).rings.y);
    m_mapView.SetLimits(kBodyNearest, kBodyFurthest * across);
    m_mapView.Jump(glm::vec3(0.0f), kBodyFurthest * across);
    m_mapView.Focus(glm::vec3(0.0f), 3.5f * across);
    // Looking at the place picked out, or at the day side
    const glm::vec3 sun = SunOverBody(*shown, *picked);
    const glm::vec3 face = m_mapRegion >= 0 ? Globe(picked->regions[static_cast<size_t>(m_mapRegion)].latLon)
                                            : glm::vec3(glm::rotate(glm::mat4(1.0f), 0.75f, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec4(sun, 0.0f));
    m_mapView.FaceFrom(face + glm::vec3(0.0f, 0.3f, 0.0f));
}

void PredationGame::UpdateShipMark()
{
    constexpr int kSize = 96;
    if (m_shipMarkMaking.valid())
    {
        if (m_shipMarkMaking.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }
        const std::vector<uint8_t> picture = m_shipMarkMaking.get();
        if (bgfx::isValid(m_shipMark))
        {
            bgfx::destroy(m_shipMark);
        }
        m_shipMark = bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP,
                                           bgfx::copy(picture.data(), static_cast<uint32_t>(picture.size())));
    }
    if (m_shipMarkKind == ShipMap::Kind().id && m_shipMarkLook == m_ship.Look())
    {
        return;
    }
    m_shipMarkKind = ShipMap::Kind().id;
    m_shipMarkLook = m_ship.Look();
    m_shipMarkMaking = std::async(std::launch::async, [hull = ShipMap::HullModel(m_shipMarkLook, true)] { return ShipMap::TopView(hull, kSize); });
}

void PredationGame::ShipMark(ImDrawList* draw, const ImVec2& at, const glm::vec2& way, float length, float fade)
{
    if (!bgfx::isValid(m_shipMark))
    {
        return;
    }
    const glm::vec2 side{-way.y, way.x};
    const auto corners = [&](float half, ImVec2 (&out)[4])
    {
        const glm::vec2 signs[4] = {{-1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}};
        for (int k = 0; k < 4; ++k)
        {
            const glm::vec2 p = side * signs[k].x * half + way * signs[k].y * half;
            out[k] = {at.x + p.x, at.y + p.y};
        }
    };
    const auto texture = static_cast<ImTextureID>(ImGuiLayer::TextureId(m_shipMark));
    const auto put = [&](const ImVec2 (&p)[4], const ImVec2& shift, ImU32 colour)
    {
        const auto moved = [&](int k) { return ImVec2{p[k].x + shift.x, p[k].y + shift.y}; };
        draw->AddImageQuad(texture, moved(0), moved(1), moved(2), moved(3), {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}, colour);
    };
    ImVec2 p[4];
    corners(length * 0.5f, p);
    // Dark round it, to stand off whatever is behind
    for (const ImVec2& shift : {ImVec2{-1.2f, 0.0f}, ImVec2{1.2f, 0.0f}, ImVec2{0.0f, -1.2f}, ImVec2{0.0f, 1.2f}})
    {
        put(p, shift, IM_COL32(0, 0, 0, static_cast<int>(200.0f * fade)));
    }
    put(p, {0.0f, 0.0f}, IM_COL32(255, 255, 255, static_cast<int>(255.0f * fade)));
}

glm::vec3 PredationGame::AreaOnGlobe(const LandingRegion& region)
{
    return Globe(region.latLon);
}

glm::vec3 PredationGame::SunOverBody(const StarSystem& system, const Body& body)
{
    return glm::normalize(system.SunOver(body.index, m_campaign.clock));
}

bool PredationGame::SystemCharted(uint64_t system)
{
    if (m_mapChartKnown != m_campaign.known.size() || m_mapChartCentres.empty())
    {
        m_mapChartKnown = m_campaign.known.size();
        m_mapChartCentres.clear();
        for (const auto& [key, bits] : m_campaign.known)
        {
            const size_t colon = key.find(':');
            if (colon != std::string::npos && key.compare(colon, std::string::npos, ":-1") == 0 && (bits & CampaignState::kKnownVisited) != 0)
            {
                m_mapChartCentres.push_back(m_universe.SystemPosition(SystemId::Unpack(std::stoull(key.substr(0, colon)))));
            }
        }
        m_mapChartCentres.push_back(m_universe.SystemPosition(SystemId::Unpack(m_campaign.system)));
    }
    const glm::vec3 at = m_universe.Glance(SystemId::Unpack(system)).position;
    const float reach = Travel::ChartRange(SensorTier());
    for (const glm::vec3& centre : m_mapChartCentres)
    {
        if (glm::length(at - centre) <= reach)
        {
            return true;
        }
    }
    return system == m_campaign.system || (m_campaign.travel.interstellar && system == m_campaign.travel.toSystem);
}

void PredationGame::AskSystemCourse(uint64_t system)
{
    AskCampaign(CampaignAction::PlotSystem, static_cast<int>(static_cast<uint32_t>(system & 0xFFFFFFFFu)),
                static_cast<int>(static_cast<uint32_t>(system >> 32)));
    PlayNamed("UI/confirm", m_renderEye, 0.6f, 1.0f, false);
}

std::string PredationGame::ShipStatus()
{
    const StarSystem* system = CurrentSystem();
    if (system == nullptr)
    {
        return "";
    }
    if (m_campaign.travel.interstellar)
    {
        const SystemGlance& to = m_universe.Glance(SystemId::Unpack(m_campaign.travel.toSystem));
        const float done = Travel::CrossingDone(m_campaign);
        const float left = (1.0f - done) * m_campaign.travel.duration;
        return "Crossing to " + to.name + "   " + std::to_string(static_cast<int>(done * 100.0f)) + "%, " + About(left) + " left";
    }
    const Body* target = system->Find(m_campaign.travel.target);
    const Body* at = system->Find(m_campaign.body);
    if (m_campaign.travel.underway && target != nullptr)
    {
        return "Under way to " + target->name + ", " + About(TravelTimeLeft());
    }
    if (m_campaign.travel.underway)
    {
        return "Coming to a stop";
    }
    if (at != nullptr && ShipLanded())
    {
        const int region = m_campaign.travel.region;
        if (at->kind == BodyKind::Station)
        {
            return "Docked at " + at->name;
        }
        return "Landed on " + at->name +
               (region >= 0 && region < static_cast<int>(at->regions.size()) ? ", " + at->regions[static_cast<size_t>(region)].designation : std::string());
    }
    if (at != nullptr && at->kind == BodyKind::Station)
    {
        return "Alongside " + at->name;
    }
    if (at != nullptr)
    {
        const int region = m_campaign.travel.region;
        if (region >= 0 && region < static_cast<int>(at->regions.size()))
        {
            return "In orbit of " + at->name + "   Going down to " + at->regions[static_cast<size_t>(region)].designation;
        }
        return "In orbit of " + at->name;
    }
    return "Holding position in " + system->name;
}

// The picture

void PredationGame::RenderSystemMap()
{
    if (!m_mapOpen || !m_campaignOpen)
    {
        return;
    }
    // The camera moved here, before the picture is taken
    {
        std::vector<glm::vec4> spheres;
        if (const StarSystem* system = m_mapLevel == MapLevel::Galaxy ? nullptr : m_universe.System(m_mapSystem))
        {
            for (const SystemMapView::Drawn& body : SystemMapView::Layout(*system, m_campaign.clock))
            {
                spheres.emplace_back(body.at, body.radius);
            }
        }
        m_mapView.SetObstacles(std::move(spheres));
    }
    m_mapView.Update(ImGui::GetIO().DeltaTime);
    if (!m_planets.IsValid())
    {
        return;
    }
    const Renderer& renderer = m_app->GetRenderer();
    const auto width = static_cast<uint16_t>(std::max(renderer.Width(), 16));
    const auto height = static_cast<uint16_t>(std::max(renderer.Height(), 16));
    if (width != m_mapWidth || height != m_mapHeight)
    {
        DestroySystemMapTarget();
    }
    if (!bgfx::isValid(m_mapBuffer))
    {
        const uint64_t flags = BGFX_TEXTURE_RT_MSAA_X4 | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
        bgfx::TextureHandle attachments[2] = {
            bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::BGRA8, flags),
            bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT_MSAA_X4 | BGFX_TEXTURE_RT_WRITE_ONLY)};
        if (!bgfx::isValid(attachments[0]) || !bgfx::isValid(attachments[1]))
        {
            PRED_LOG_ERROR(Render, "System map: could not create its render target");
            return;
        }
        m_mapBuffer = bgfx::createFrameBuffer(2, attachments, true);
        m_mapTexture = attachments[0];
        m_mapWidth = width;
        m_mapHeight = height;
    }

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const bool homogeneous = renderer.HomogeneousDepth();
    const glm::mat4 view = m_mapView.View();
    const glm::mat4 projection = m_mapView.Projection(aspect, homogeneous);
    const bgfx::ViewId sky = Renderer::kViewMapFirst;
    const bgfx::ViewId bodies = static_cast<bgfx::ViewId>(sky + 1);
    const bgfx::ViewId glow = static_cast<bgfx::ViewId>(sky + 2);
    const bgfx::ViewId lines = static_cast<bgfx::ViewId>(sky + 3);
    for (bgfx::ViewId id = sky; id <= lines; ++id)
    {
        bgfx::setViewFrameBuffer(id, m_mapBuffer);
        bgfx::setViewRect(id, 0, 0, width, height);
        bgfx::setViewTransform(id, glm::value_ptr(view), glm::value_ptr(projection));
        bgfx::setViewClear(id, id == sky ? (BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH) : BGFX_CLEAR_NONE, 0x000000ff, 1.0f, 0);
        bgfx::touch(id);
    }
    m_planets.SetCamera(m_mapView.Eye(), kMapExposure, static_cast<float>(height) / SystemMapView::kFieldOfView);
    m_planets.SetOutput(false, BGFX_STATE_DEPTH_TEST_LESS);
    const StarSystem* shown = m_mapLevel == MapLevel::Galaxy ? nullptr : m_universe.System(m_mapSystem);
    if (m_mapLevel == MapLevel::Galaxy || shown == nullptr)
    {
        RenderMapGalaxy(sky, lines, view, projection);
    }
    else if (m_mapLevel == MapLevel::System)
    {
        RenderMapSystem(*shown, sky, bodies, glow, lines, view, projection);
    }
    else
    {
        RenderMapBody(*shown, sky, bodies, glow, view, projection);
    }
    m_planets.FlushLines(lines);
    // The picture on file of the world picked out (its panel shows it)
    m_photoReady = false;
    if (const Body* picked = shown != nullptr && m_mapLevel == MapLevel::System ? shown->Find(m_mapSelected) : nullptr; picked != nullptr && OnFile(*shown, *picked))
    {
        RenderMapPhoto(*shown, *picked, static_cast<float>(std::fmod(m_campaign.clock, 100000.0)) * 0.02f);
    }
}

void PredationGame::RenderMapGalaxy(bgfx::ViewId sky, bgfx::ViewId lines, const glm::mat4& view, const glm::mat4& projection)
{
    (void)lines;
    // The far stars behind, faint
    Environment space;
    space.stars = 2.4f;
    space.planetRadius = 0.0f;
    space.sunDirection = glm::vec3(0.0f, -1.0f, 0.0f);
    space.sunColor = glm::vec3(1.0f);
    space.fogColor = glm::vec3(0.0f);
    space.skySun = 0.0f;
    m_app->GetSkyRenderer().Draw(sky, space, view, projection);

    const glm::vec3 focus = m_mapView.FocusPoint();
    const float reach = std::clamp(m_mapView.Distance() * 1.3f, 30.0f, 180.0f);

    const float spacing = m_mapView.Distance() < 70.0f ? Universe::kCellSize : Universe::kCellSize * 5.0f;
    const int count = static_cast<int>(std::ceil(reach / spacing));
    const float baseX = std::round(focus.x / spacing) * spacing;
    const float baseZ = std::round(focus.z / spacing) * spacing;
    const auto fade = [&](const glm::vec3& at)
    {
        const float t = 1.0f - glm::length(glm::vec2(at.x - focus.x, at.z - focus.z)) / reach;
        return t <= 0.0f ? 0.0f : t * t;
    };
    for (int i = -count; i <= count; ++i)
    {
        for (int j = -count; j < count; ++j)
        {
            const float line = static_cast<float>(i) * spacing;
            const float a0 = static_cast<float>(j) * spacing;
            const float a1 = a0 + spacing;
            const glm::vec3 p0{baseX + line, 0.0f, baseZ + a0};
            const glm::vec3 p1{baseX + line, 0.0f, baseZ + a1};
            const glm::vec3 q0{baseX + a0, 0.0f, baseZ + line};
            const glm::vec3 q1{baseX + a1, 0.0f, baseZ + line};
            const float fp = fade((p0 + p1) * 0.5f);
            const float fq = fade((q0 + q1) * 0.5f);
            if (fp > 0.01f)
            {
                m_planets.Line(p0, p1, AbgrOf({0.45f, 0.55f, 0.7f}, 0.16f * fp));
            }
            if (fq > 0.01f)
            {
                m_planets.Line(q0, q1, AbgrOf({0.45f, 0.55f, 0.7f}, 0.16f * fq));
            }
        }
    }

    // Each star's line down to the plane
    for (const SystemId& id : m_mapNearSystems)
    {
        const SystemGlance& glance = m_universe.Glance(id);
        const float f = fade(glance.position);
        if (f > 0.3f && std::abs(glance.position.y) > 0.2f)
        {
            m_planets.Line(glance.position, {glance.position.x, 0.0f, glance.position.z}, AbgrOf(glance.starColor, 0.14f * f * f));
        }
    }

    // Rings: how far one crossing can go from the ship, bright
    const glm::vec3 ship = Travel::GalaxyPosition(m_campaign, m_universe);
    const auto ring = [&](const glm::vec3& centre, float radius, uint32_t colour, bool dashed)
    {
        constexpr int kSegments = 144;
        for (int i = 0; i < kSegments; i += dashed ? 2 : 1)
        {
            const float a0 = kTau * static_cast<float>(i) / kSegments;
            const float a1 = kTau * static_cast<float>(i + 1) / kSegments;
            m_planets.Line({centre.x + std::cos(a0) * radius, 0.0f, centre.z + std::sin(a0) * radius},
                           {centre.x + std::cos(a1) * radius, 0.0f, centre.z + std::sin(a1) * radius}, colour);
        }
    };
    if (const float crossing = Travel::CrossingRange(DriveTier()); crossing > 0.0f)
    {
        ring(ship, crossing, Abgr(236, 156, 64, 110), false);
    }
    for (const glm::vec3& centre : m_mapChartCentres)
    {
        ring(centre, Travel::ChartRange(SensorTier()), Abgr(120, 170, 220, 45), true);
    }

    // The crossing under way
    const auto dashed = [&](const glm::vec3& a, const glm::vec3& b, uint32_t colour)
    {
        const int dashes = std::clamp(static_cast<int>(glm::length(b - a) / 1.2f), 4, 200) & ~1;
        for (int i = 0; i < dashes; i += 2)
        {
            m_planets.Line(glm::mix(a, b, static_cast<float>(i) / static_cast<float>(dashes)),
                           glm::mix(a, b, static_cast<float>(i + 1) / static_cast<float>(dashes)), colour);
        }
    };
    if (m_campaign.travel.interstellar)
    {
        m_planets.Line(m_campaign.travel.fromGalaxy, ship, Abgr(236, 156, 64, 120));
        dashed(ship, m_campaign.travel.toGalaxy, Abgr(236, 156, 64, 230));
    }
    if (m_mapHasPickedSystem && m_mapPickedSystem != m_campaign.system &&
        !(m_campaign.travel.interstellar && m_mapPickedSystem == m_campaign.travel.toSystem))
    {
        dashed(ship, m_universe.Glance(SystemId::Unpack(m_mapPickedSystem)).position, Abgr(220, 226, 230, 90));
    }
}

SkySight PredationGame::SightOf(uint64_t packed, uint64_t seed) const
{
    if (m_sightTest >= 0)
    {
        return SkySight::Make(static_cast<SkySight::Kind>(m_sightTest), seed);
    }
    return packed != 0x5EEDull && packed != m_universe.Home().Packed() ? SkySight::Of(seed) : SkySight{};
}

void PredationGame::MapSky(Environment& space, const StarSystem& system) const
{
    const SkySight sight = SightOf(system.id.Packed(), system.seed);
    // Low enough to be in the picture, looking down on the system
    const float round = std::atan2(sight.towards.x, -sight.towards.z) - 0.6f;
    constexpr float kDown = 0.36f;
    space.sight = glm::vec4(std::sin(round) * std::cos(kDown), -std::sin(kDown), -std::cos(round) * std::cos(kDown), sight.size);
    space.sightLook = {static_cast<float>(sight.kind), sight.turn, static_cast<float>(std::fmod(m_campaign.clock, 7200.0)), sight.own};
}

void PredationGame::RenderMapSystem(const StarSystem& system, bgfx::ViewId sky, bgfx::ViewId bodies, bgfx::ViewId glow, bgfx::ViewId lines,
                                    const glm::mat4& view, const glm::mat4& projection)
{
    (void)lines;
    const glm::vec3 eye = m_mapView.Eye();
    Environment space;
    space.stars = 4.0f;
    space.planetRadius = 0.0f;
    space.sunDirection = glm::length(eye) > 1.0e-3f ? glm::normalize(eye) : glm::vec3(0.0f, -1.0f, 0.0f);
    space.sunColor = system.starColor;
    space.fogColor = glm::vec3(0.0f);
    space.skySun = 0.0f;
    MapSky(space, system);
    m_app->GetSkyRenderer().Draw(sky, space, view, projection);

    const float time = static_cast<float>(std::fmod(m_campaign.clock, 100000.0));
    const std::vector<SystemMapView::Sun> suns = SystemMapView::Suns(system, m_campaign.clock);
    for (size_t i = 0; i < suns.size(); ++i)
    {
        m_planets.Star(bodies, glow, suns[i].at, suns[i].radius, i == 0 ? system.starColor : system.companionColor, m_mapView.Right(), m_mapView.Up(),
                       time + 17.0f * static_cast<float>(i));
    }

    // Distance rings, faint, at so many astronomical units
    float outermost = 1.0f;
    for (const Body& body : system.bodies)
    {
        outermost = body.kind == BodyKind::Planet ? std::max(outermost, body.orbit) : outermost;
    }
    for (const float au : {1.0f, 5.0f, 20.0f, 50.0f})
    {
        if (au > outermost * 1.4f)
        {
            break;
        }
        const float radius = glm::length(SystemMapView::Place(system, {au, 0.0f, 0.0f}));
        constexpr int kSegments = 160;
        for (int i = 0; i < kSegments; i += 2)
        {
            const float a0 = kTau * static_cast<float>(i) / kSegments;
            const float a1 = kTau * static_cast<float>(i + 1) / kSegments;
            m_planets.Line({std::cos(a0) * radius, 0.0f, std::sin(a0) * radius}, {std::cos(a1) * radius, 0.0f, std::sin(a1) * radius},
                           Abgr(150, 160, 180, 26));
        }
    }

    const std::vector<SystemMapView::Drawn> drawn = SystemMapView::Layout(system, m_campaign.clock);
    const bool ours = system.id.Packed() == m_campaign.system && !m_campaign.travel.interstellar;
    const glm::vec3 sunlight = system.LightColor();
    for (const Body& body : system.bodies)
    {
        const SystemMapView::Drawn& at = drawn[body.index];
        if (body.kind == BodyKind::Station)
        {
            // Marked over the picture; its way round only while it is picked out
            if (body.index == m_mapSelected)
            {
                const std::vector<glm::vec3> loop = SystemMapView::Orbit(system, body.index, drawn, m_campaign.clock, body.parent < 0 ? 180 : 48);
                for (size_t i = 1; i < loop.size(); ++i)
                {
                    m_planets.Line(loop[i - 1], loop[i], Abgr(236, 156, 64, 110));
                }
            }
            continue;
        }
        // Turned on its axis as the day goes round, the axis tipped by its tilt
        glm::mat4 model = glm::translate(glm::mat4(1.0f), at.at);
        model = glm::rotate(model, body.tilt, glm::vec3(0.0f, 0.0f, 1.0f));
        const glm::mat4 ringModel = glm::scale(model, glm::vec3(at.radius));
        float spin = 0.0f;
        system.SunOver(body.index, m_campaign.clock, &spin);
        model = glm::rotate(model, spin, glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::scale(model, glm::vec3(at.radius));
        const glm::vec3 towardsStar = glm::length(at.at) > 1.0e-4f ? -glm::normalize(at.at) : glm::vec3(0.0f, 1.0f, 0.0f);
        const PlanetLook look = LookNow(body);
        m_planets.Body(bodies, model, look, towardsStar, sunlight, time * 0.02f);
        m_planets.Rings(glow, ringModel, look, towardsStar, sunlight);

        // Its orbit: faint, brighter for the one picked out
        const bool picked = body.index == m_mapSelected;
        const std::vector<glm::vec3> loop = SystemMapView::Orbit(system, body.index, drawn, m_campaign.clock, body.kind == BodyKind::Planet ? 180 : 48);
        const uint32_t colour = picked ? Abgr(236, 156, 64, 170) : body.kind == BodyKind::Planet ? Abgr(120, 140, 170, 70) : Abgr(120, 140, 170, 35);
        for (size_t i = 1; i < loop.size(); ++i)
        {
            m_planets.Line(loop[i - 1], loop[i], colour);
        }
    }

    // The ship's course, if it is in this system
    if (ours && m_campaign.travel.underway && m_campaign.travel.target >= 0)
    {
        const std::vector<glm::vec3> path = Travel::Preview(m_campaign, system, ShipDrive(), 48);
        const auto drawnAt = [&](const glm::vec3& au) { return SystemMapView::ShipAt(system, drawn, m_campaign.clock, au); };
        for (size_t i = 1; i < path.size(); i += 2)
        {
            m_planets.Line(drawnAt(path[i - 1]), drawnAt(path[i]), Abgr(236, 156, 64, 220));
        }
        if (!path.empty())
        {
            m_planets.Line(drawnAt(path.back()), drawn[static_cast<size_t>(m_campaign.travel.target)].at, Abgr(236, 156, 64, 220));
        }
    }
}

void PredationGame::RenderMapBody(const StarSystem& system, bgfx::ViewId sky, bgfx::ViewId bodies, bgfx::ViewId glow, const glm::mat4& view,
                                  const glm::mat4& projection)
{
    const Body* body = system.Find(m_mapSelected);
    if (body == nullptr)
    {
        return;
    }
    const glm::vec3 sun = SunOverBody(system, *body);
    Environment space;
    space.stars = 4.0f;
    space.planetRadius = 0.0f;
    space.sunDirection = -sun;
    space.sunColor = system.starColor;
    space.fogColor = glm::vec3(0.0f);
    space.skySun = 1.0f;
    MapSky(space, system);
    m_app->GetSkyRenderer().Draw(sky, space, view, projection);

    // The globe in its own frame, still
    const PlanetLook look = LookNow(*body);
    const float time = static_cast<float>(std::fmod(m_campaign.clock, 100000.0));
    m_planets.Body(bodies, glm::mat4(1.0f), look, sun, system.starColor, time * 0.02f);
    m_planets.Rings(glow, glm::mat4(1.0f), look, sun, system.starColor);
}

void PredationGame::DrawSystemMap()
{
    if (!m_mapOpen || CurrentSystem() == nullptr)
    {
        return;
    }
    UpdateShipMark();
    const StarSystem* shown = m_mapLevel == MapLevel::Galaxy ? nullptr : m_universe.System(m_mapSystem);
    if (m_mapLevel != MapLevel::Galaxy && shown == nullptr)
    {
        ShowMapGalaxy(Travel::GalaxyPosition(m_campaign, m_universe), 60.0f);
        return;
    }
    if (m_mapLevel == MapLevel::Body && shown->Find(m_mapSelected) == nullptr)
    {
        ShowMapSystem(m_mapSystem, -1);
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const float aspect = size.x / std::max(size.y, 1.0f);
    const bool homogeneous = m_app->GetRenderer().HomogeneousDepth();
    ImGuiIO& io = ImGui::GetIO();
    // The camera as the picture was taken with it this frame
    const SystemMapView shot = m_mapView;
    // Part way to another scale
    if (m_mapTransition.active)
    {
        m_mapTransition.time += io.DeltaTime;
        const float factor = m_mapTransition.inward ? std::exp(-io.DeltaTime * 9.0f) : std::exp(io.DeltaTime * 4.0f);
        m_mapView.Focus(m_mapTransition.dive, m_mapView.Distance() * factor);
        if (m_mapTransition.time >= 0.28f)
        {
            m_mapTransition.active = false;
            m_mapFadeIn = 1.0f;
            if (m_mapTransition.to == MapLevel::Galaxy)
            {
                ApplyMapGalaxy(m_mapTransition.focus, m_mapTransition.distance);
            }
            else if (m_mapTransition.to == MapLevel::System)
            {
                ApplyMapSystem(m_mapTransition.system, m_mapTransition.body);
            }
            else
            {
                if (m_mapTransition.system != m_mapSystem)
                {
                    ApplyMapSystem(m_mapTransition.system, -1);
                }
                ApplyMapBody(m_mapTransition.body, m_mapTransition.region);
            }
            // Drawn on at once, under the fade
            shown = m_mapLevel == MapLevel::Galaxy ? nullptr : m_universe.System(m_mapSystem);
            if (m_mapLevel != MapLevel::Galaxy && shown == nullptr)
            {
                return;
            }
        }
    }
    m_mapFadeIn = std::max(m_mapFadeIn - io.DeltaTime / 0.4f, 0.0f);
    const bool interactive = !m_mapTransition.active;
    const std::vector<SystemMapView::Drawn> drawn = shown != nullptr ? SystemMapView::Layout(*shown, m_campaign.clock) : std::vector<SystemMapView::Drawn>{};
    const bool ours = shown != nullptr && m_mapSystem == m_campaign.system && !m_campaign.travel.interstellar;

    // The galaxy's systems near what the camera looks at
    if (m_mapLevel == MapLevel::Galaxy)
    {
        const float reach = std::clamp(m_mapView.Distance() * 1.3f, 30.0f, 180.0f);
        if (glm::length(m_mapView.FocusPoint() - m_mapNearFrom) > m_mapNearRadius * 0.15f || reach > m_mapNearRadius * 0.95f || reach < m_mapNearRadius * 0.45f)
        {
            m_mapNearRadius = reach * 1.2f;
            m_mapNearFrom = m_mapView.FocusPoint();
            m_mapNearSystems.clear();
            for (const SystemId& id : m_universe.Near(m_mapNearFrom, m_mapNearRadius))
            {
                if (SystemCharted(id.Packed()))
                {
                    m_mapNearSystems.push_back(id);
                }
            }
        }
    }

    MapStyle style;
    // The picture, and the whole of it a surface to drag, zoom and point at
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(size);
    constexpr ImGuiWindowFlags kBack = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##systemmap", nullptr, kBack);
    ImGui::PopStyleVar(2);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (bgfx::isValid(m_mapTexture))
    {
        draw->AddImage(static_cast<ImTextureID>(ImGuiLayer::TextureId(m_mapTexture)), origin, {origin.x + size.x, origin.y + size.y});
    }
    else
    {
        draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, 255));
    }
    // A soft darkening at the edges
    draw->AddRectFilledMultiColor(origin, {origin.x + 360.0f, origin.y + size.y}, IM_COL32(0, 0, 0, 120), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                  IM_COL32(0, 0, 0, 120));
    draw->AddRectFilledMultiColor({origin.x + size.x - 380.0f, origin.y}, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, 0),
                                  IM_COL32(0, 0, 0, 120), IM_COL32(0, 0, 0, 120), IM_COL32(0, 0, 0, 0));
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##mapsurface", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered() && interactive;
    const glm::vec2 mouse{(io.MousePos.x - origin.x) / size.x, (io.MousePos.y - origin.y) / size.y};
    const auto toScreen = [&](const glm::vec3& at, ImVec2& out)
    {
        glm::vec2 point;
        if (!shot.OnScreen(at, aspect, homogeneous, point) || point.x < -0.1f || point.x > 1.1f || point.y < -0.1f || point.y > 1.1f)
        {
            return false;
        }
        out = {origin.x + point.x * size.x, origin.y + point.y * size.y};
        return true;
    };
    // Where the mouse points on the flat of the map
    const auto onPlane = [&](glm::vec3& out)
    {
        const glm::mat4 inverse = glm::inverse(shot.Projection(aspect, homogeneous) * shot.View());
        const glm::vec2 ndc{mouse.x * 2.0f - 1.0f, 1.0f - mouse.y * 2.0f};
        const glm::vec4 nearPoint = inverse * glm::vec4(ndc, homogeneous ? -1.0f : 0.0f, 1.0f);
        const glm::vec4 farPoint = inverse * glm::vec4(ndc, 1.0f, 1.0f);
        const glm::vec3 a = glm::vec3(nearPoint) / nearPoint.w;
        const glm::vec3 b = glm::vec3(farPoint) / farPoint.w;
        const glm::vec3 way = b - a;
        if (std::abs(way.y) < 1.0e-6f)
        {
            return false;
        }
        const float t = -a.y / way.y;
        if (t <= 0.0f)
        {
            return false;
        }
        out = a + way * t;
        return true;
    };

    // What is under the mouse
    m_mapHovered = -1;
    m_mapHasHoverSystem = false;
    m_mapHoverRegion = -1;
    const Body* globe = m_mapLevel == MapLevel::Body ? shown->Find(m_mapSelected) : nullptr;
    // Through a press too
    if (hovered && (m_mapDragButton < 0 || m_mapDragged <= kClickSlop))
    {
        if (m_mapLevel == MapLevel::Galaxy)
        {
            float best = 16.0f;
            for (const SystemId& id : m_mapNearSystems)
            {
                ImVec2 point;
                if (!toScreen(m_universe.Glance(id).position, point))
                {
                    continue;
                }
                const float apart = std::hypot(point.x - io.MousePos.x, point.y - io.MousePos.y);
                if (apart < best)
                {
                    best = apart;
                    m_mapHoverSystem = id.Packed();
                    m_mapHasHoverSystem = true;
                }
            }
        }
        else if (m_mapLevel == MapLevel::System)
        {
            m_mapHovered = shot.Pick(mouse, drawn, aspect, homogeneous);
        }
        else if (globe != nullptr)
        {
            const glm::vec3 eye = glm::normalize(shot.Eye());
            const float nameSize = ImGui::GetFontSize() * 1.05f;
            float best = 18.0f;
            for (int i = 0; i < static_cast<int>(globe->regions.size()); ++i)
            {
                const glm::vec3 at = AreaOnGlobe(globe->regions[static_cast<size_t>(i)]);
                ImVec2 point;
                if (!RegionKnown(*globe, i) || glm::dot(at, eye) < 0.05f || !toScreen(at * 1.01f, point))
                {
                    continue;
                }
                float apart = std::hypot(point.x - io.MousePos.x, point.y - io.MousePos.y);
                // Its name beside it as good as the mark
                const float nameWide = TextSize(globe->regions[static_cast<size_t>(i)].designation.c_str(), nameSize).x;
                if (io.MousePos.x > point.x && io.MousePos.x < point.x + 30.0f + nameWide && std::abs(io.MousePos.y - point.y) < nameSize * 1.2f)
                {
                    apart = std::min(apart, 10.0f);
                }
                if (apart < best)
                {
                    best = apart;
                    m_mapHoverRegion = i;
                }
            }
        }
    }

    // The mouse: drag, click, double-click, wheel
    bool clicked = false;
    // Only for whoever has the map
    const bool watching = MapWatched();
    if (m_mapDragButton < 0 && hovered && !watching)
    {
        for (const int button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right, ImGuiMouseButton_Middle})
        {
            if (ImGui::IsMouseClicked(button))
            {
                m_mapDragButton = button;
                m_mapDragged = 0.0f;
                break;
            }
        }
    }
    if (m_mapDragButton >= 0)
    {
        if (ImGui::IsMouseDown(m_mapDragButton))
        {
            m_mapDragged += std::abs(io.MouseDelta.x) + std::abs(io.MouseDelta.y);
            if (m_mapDragged > kClickSlop)
            {
                // Right-drag slides the map along under the mouse
                const bool slide = m_mapDragButton == ImGuiMouseButton_Right && !io.KeyShift && !io.KeyAlt && m_mapLevel != MapLevel::Body;
                if (slide)
                {
                    const float pixel = m_mapView.PixelSize(size.y);
                    const float stretch = 1.0f / std::max(std::sin(std::abs(m_mapView.Pitch())), 0.3f);
                    m_mapView.Slide(-io.MouseDelta.x * pixel, io.MouseDelta.y * pixel * stretch);
                }
                else
                {
                    // Left-drag turns gently
                    const float rate = m_mapDragButton == ImGuiMouseButton_Left ? 0.0022f : 0.0038f;
                    m_mapView.Turn(-io.MouseDelta.x * rate, io.MouseDelta.y * rate);
                }
            }
        }
        else
        {
            clicked = m_mapDragButton == ImGuiMouseButton_Left && m_mapDragged <= kClickSlop && hovered;
            m_mapDragButton = -1;
        }
    }
    const bool doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    if (clicked)
    {
        // Picking something out
        if (m_mapLevel == MapLevel::Galaxy && m_mapHasHoverSystem)
        {
            m_mapHasPickedSystem = true;
            m_mapPickedSystem = m_mapHoverSystem;
        }
        else if (m_mapLevel == MapLevel::System && m_mapHovered >= 0)
        {
            m_mapSelected = m_mapHovered;
        }
        else if (m_mapHoverRegion >= 0)
        {
            m_mapRegion = m_mapHoverRegion;
        }
        if (m_mapHasHoverSystem || m_mapHovered >= 0 || m_mapHoverRegion >= 0)
        {
            PlayNamed("UI/click", m_renderEye, 0.5f, 1.0f, false);
        }
    }
    if (doubleClicked)
    {
        if (m_mapLevel == MapLevel::Galaxy && m_mapHasHoverSystem)
        {
            ShowMapSystem(m_mapHoverSystem, -1);
        }
        else if (m_mapLevel == MapLevel::System && m_mapHovered >= 0)
        {
            ShowMapBody(m_mapHovered);
        }
        else if (m_mapLevel == MapLevel::Body && m_mapHoverRegion >= 0)
        {
            m_mapView.FaceFrom(AreaOnGlobe(globe->regions[static_cast<size_t>(m_mapHoverRegion)]) + glm::vec3(0.0f, 0.2f, 0.0f));
        }
        // The level may have changed under us
        ImGui::End();
        return;
    }
    if (hovered && !watching && io.MouseWheel != 0.0f)
    {
        const float factor = std::pow(0.85f, io.MouseWheel);
        const float before = m_mapView.WantedDistance();
        m_mapView.Zoom(factor);
        const float after = m_mapView.WantedDistance();
        glm::vec3 towards;
        if (after < before && m_mapLevel != MapLevel::Body && onPlane(towards))
        {
            glm::vec3 offset = towards - m_mapView.FocusPoint();
            const float most = before * 1.2f;
            if (glm::length(offset) > most)
            {
                offset *= most / glm::length(offset);
            }
            m_mapView.Shift(offset * (1.0f - after / before) * 0.9f);
        }
    }

    // Keys, while nothing is being typed
    if (!io.WantTextInput && interactive)
    {
        const float dt = io.DeltaTime;
        const float speed = m_mapView.Distance() * 0.9f * dt;
        if (m_mapLevel != MapLevel::Body)
        {
            const float right = (ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.0f : 0.0f) -
                                (ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_LeftArrow) ? 1.0f : 0.0f);
            const float away = (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_UpArrow) ? 1.0f : 0.0f) -
                               (ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_DownArrow) ? 1.0f : 0.0f);
            m_mapView.Slide(right * speed, away * speed);
        }
        else
        {
            const float turn = (ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ? 1.0f : 0.0f) -
                               (ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_LeftArrow) ? 1.0f : 0.0f);
            const float tip = (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_UpArrow) ? 1.0f : 0.0f) -
                              (ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_DownArrow) ? 1.0f : 0.0f);
            if (turn != 0.0f || tip != 0.0f)
            {
                m_mapView.Turn(turn * 1.4f * dt, tip * 1.2f * dt);
            }
        }
        const float spin = (ImGui::IsKeyDown(ImGuiKey_E) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_Q) ? 1.0f : 0.0f);
        if (spin != 0.0f)
        {
            m_mapView.Turn(spin * 1.4f * dt, 0.0f);
        }
        if (ImGui::IsKeyDown(ImGuiKey_Equal) || ImGui::IsKeyDown(ImGuiKey_KeypadAdd) || ImGui::IsKeyDown(ImGuiKey_PageUp))
        {
            m_mapView.Zoom(std::pow(0.85f, dt * 8.0f));
        }
        if (ImGui::IsKeyDown(ImGuiKey_Minus) || ImGui::IsKeyDown(ImGuiKey_KeypadSubtract) || ImGui::IsKeyDown(ImGuiKey_PageDown))
        {
            m_mapView.Zoom(std::pow(0.85f, -dt * 8.0f));
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F, false))
        {
            // Focus on what is picked out
            if (m_mapLevel == MapLevel::Galaxy && m_mapHasPickedSystem)
            {
                m_mapView.Focus(m_universe.Glance(SystemId::Unpack(m_mapPickedSystem)).position, 20.0f);
            }
            else if (m_mapLevel == MapLevel::System && m_mapSelected >= 0)
            {
                m_mapView.Focus(drawn[static_cast<size_t>(m_mapSelected)].at, drawn[static_cast<size_t>(m_mapSelected)].radius * 12.0f);
            }
            else if (m_mapLevel == MapLevel::Body && globe != nullptr && m_mapRegion >= 0)
            {
                m_mapView.FaceFrom(AreaOnGlobe(globe->regions[static_cast<size_t>(m_mapRegion)]) + glm::vec3(0.0f, 0.2f, 0.0f));
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_H, false))
        {
            // Back to the ship
            if (m_campaign.travel.interstellar || m_mapLevel == MapLevel::Galaxy)
            {
                if (m_mapLevel != MapLevel::Galaxy)
                {
                    ShowMapGalaxy(Travel::GalaxyPosition(m_campaign, m_universe), 40.0f);
                }
                m_mapView.Focus(Travel::GalaxyPosition(m_campaign, m_universe), 40.0f);
            }
            else
            {
                ShowMapSystem(m_campaign.system, m_campaign.travel.underway ? -1 : m_campaign.body);
            }
            ImGui::End();
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false) && m_mapLevel != MapLevel::Galaxy)
        {
            if (m_mapLevel == MapLevel::Body)
            {
                ShowMapSystem(m_mapSystem, m_mapSelected);
            }
            else
            {
                ShowMapGalaxy(shown->galaxy, 30.0f);
            }
            ImGui::End();
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
        {
            if (m_mapLevel == MapLevel::Galaxy && m_mapHasPickedSystem)
            {
                ShowMapSystem(m_mapPickedSystem, -1);
                ImGui::End();
                return;
            }
            if (m_mapLevel == MapLevel::System && m_mapSelected >= 0)
            {
                ShowMapBody(m_mapSelected);
                ImGui::End();
                return;
            }
        }
    }

    // Zoomed past the nearest or furthest
    if (const int past = m_mapView.TakePastLimit(); past != 0 && interactive)
    {
        bool changed = false;
        if (m_mapLevel == MapLevel::Galaxy && past < 0)
        {
            // Into the system under the mouse, or picked out, or nearest the middle
            uint64_t into = 0;
            bool found = false;
            if (m_mapHasHoverSystem)
            {
                into = m_mapHoverSystem;
                found = true;
            }
            else
            {
                float best = 14.0f;
                for (const SystemId& id : m_mapNearSystems)
                {
                    const float apart = glm::length(m_universe.Glance(id).position - m_mapView.FocusPoint());
                    if (apart < best)
                    {
                        best = apart;
                        into = id.Packed();
                        found = true;
                    }
                }
            }
            if (found)
            {
                ShowMapSystem(into, -1);
                changed = true;
            }
        }
        else if (m_mapLevel == MapLevel::System && past > 0)
        {
            ShowMapGalaxy(shown->galaxy, 30.0f);
            changed = true;
        }
        else if (m_mapLevel == MapLevel::System && past < 0)
        {
            // Into the body under the mouse or picked out, if the camera is on it
            const int body = m_mapHovered >= 0 ? m_mapHovered : m_mapSelected;
            if (shown->Find(body) != nullptr)
            {
                ShowMapBody(body);
                changed = true;
            }
        }
        else if (m_mapLevel == MapLevel::Body && past > 0)
        {
            ShowMapSystem(m_mapSystem, m_mapSelected);
            changed = true;
        }
        if (changed)
        {
            PlayNamed("UI/click", m_renderEye, 0.35f, 0.8f, false);
            ImGui::End();
            return;
        }
    }

    // Over the picture
    ImFont* font = ImGui::GetFont();
    (void)font;
    const float small = ImGui::GetFontSize() * 1.05f;
    const float tiny = ImGui::GetFontSize() * 0.85f;
    if (m_mapLevel == MapLevel::Galaxy)
    {
        const glm::vec3 focus = m_mapView.FocusPoint();
        const float reach = std::clamp(m_mapView.Distance() * 1.3f, 30.0f, 180.0f);
        const float closeness = std::pow(40.0f / std::max(m_mapView.Distance(), 1.0f), 0.35f);
        const glm::vec3 ship = Travel::GalaxyPosition(m_campaign, m_universe);
        int labels = 0;
        int drawnStars = 0;
        for (const SystemId& id : m_mapNearSystems)
        {
            const SystemGlance& glance = m_universe.Glance(id);
            const float t = 1.0f - glm::length(glm::vec2(glance.position.x - focus.x, glance.position.z - focus.z)) / reach;
            ImVec2 point;
            if (t <= 0.0f || !toScreen(glance.position, point))
            {
                continue;
            }
            const uint64_t packed = id.Packed();
            const float fade = std::min(1.0f, t * 1.8f);
            const float radius = std::clamp(2.6f * closeness * std::pow(std::max(glance.luminosity, 0.01f), 0.12f), 1.2f, 7.0f);
            const glm::vec3 tint = glm::mix(glance.starColor, glm::vec3(1.0f), 0.25f);
            // Far out there are thousands
            if (++drawnStars > 2500)
            {
                break;
            }
            if (radius < 2.2f)
            {
                draw->AddCircleFilled(point, radius + 0.3f, Colour(tint, 0.95f * fade), 6);
            }
            else
            {
                draw->AddCircleFilled(point, radius * 2.6f, Colour(tint, 0.12f * fade), 12);
                draw->AddCircleFilled(point, radius, Colour(tint, 0.95f * fade), 10);
                draw->AddCircleFilled(point, radius * 0.45f, IM_COL32(255, 255, 255, static_cast<int>(230.0f * fade)), 6);
            }

            const bool here = packed == m_campaign.system && !m_campaign.travel.interstellar;
            const bool course = (m_campaign.plan.set && m_campaign.plan.toSystem && packed == m_campaign.plan.system) ||
                                (!m_campaign.plan.set && m_campaign.travel.interstellar && packed == m_campaign.travel.toSystem);
            const bool picked = m_mapHasPickedSystem && packed == m_mapPickedSystem;
            const bool hover = m_mapHasHoverSystem && packed == m_mapHoverSystem;
            const bool visited = (m_campaign.Known(packed, -1) & CampaignState::kKnownVisited) != 0;
            if (Job(packed) != nullptr)
            {
                JobMark(draw, point, radius + 8.0f, 1.0f);
            }
            if (visited)
            {
                draw->AddCircle(point, radius + 5.0f, Faded(IM_COL32(220, 226, 230, 150), fade), 20, 1.0f);
            }
            if (course)
            {
                Diamond(draw, point, radius + 12.0f, kGo, false);
                LabelUnder(draw, point, radius + 14.0f, kGo, "DESTINATION", kDim, "", tiny, tiny);
            }
            if (picked)
            {
                Brackets(draw, point, radius + 11.0f, kAmber);
            }
            else if (hover)
            {
                Brackets(draw, point, radius + 9.0f, IM_COL32(255, 255, 255, 200));
            }
            const bool named = here || course || picked || hover || (labels < 30 && fade > 0.6f && m_mapView.Distance() < 55.0f);
            if (named)
            {
                ++labels;
                const ImU32 colour = picked || course ? kAmber : hover ? IM_COL32(255, 255, 255, 255) : Faded(visited ? kText : kDim, fade);
                Label(draw, {point.x + radius + 7.0f, point.y - small * 0.55f}, colour, glance.name.c_str(), small);
                if (packed == SystemId{}.Packed())
                {
                    Label(draw, {point.x + radius + 7.0f, point.y + small * 0.45f}, Faded(kDim, fade), "HOME", tiny);
                }
            }
        }
        ImVec2 at;
        if (toScreen(ship, at))
        {
            ImVec2 ahead;
            glm::vec2 way{0.0f, -1.0f};
            if (m_campaign.travel.interstellar && toScreen(m_campaign.travel.toGalaxy, ahead) && std::hypot(ahead.x - at.x, ahead.y - at.y) > 1.0f)
            {
                way = glm::normalize(glm::vec2(ahead.x - at.x, ahead.y - at.y));
            }
            const ImVec2 mark = m_campaign.travel.interstellar ? at : ImVec2{at.x - 16.0f, at.y};
            ShipMark(draw, mark, way, 26.0f);
            LabelUnder(draw, at, 16.0f, kShipColour, "YOUR SHIP", kDim, m_campaign.travel.interstellar ? "crossing" : "", tiny, tiny);
        }
        // The drive's reach, marked on its ring
        if (const float crossing = Travel::CrossingRange(DriveTier()); crossing > 0.0f)
        {
            ImVec2 point;
            if (toScreen({ship.x + crossing, 0.0f, ship.z}, point))
            {
                Label(draw, {point.x + 4.0f, point.y - tiny}, IM_COL32(236, 156, 64, 170), ("DRIVE REACH " + std::to_string(static_cast<int>(crossing)) + " LY").c_str(),
                      tiny);
            }
        }
    }
    else if (m_mapLevel == MapLevel::System)
    {
        // Names clear of each other: worlds first, then stations and ships where there is room beside them
        std::vector<const Body*> order;
        for (const bool stations : {false, true})
        {
            for (const Body& body : shown->bodies)
            {
                if ((body.kind == BodyKind::Station) == stations)
                {
                    order.push_back(&body);
                }
            }
        }
        std::vector<ImVec4> taken;
        const auto room = [&](std::initializer_list<ImVec2> corners, const ImVec2& extent)
        {
            ImVec2 best = *corners.begin();
            for (const ImVec2& corner : corners)
            {
                if (std::none_of(taken.begin(), taken.end(), [&](const ImVec4& box)
                                 { return corner.x < box.z && corner.x + extent.x > box.x && corner.y < box.w && corner.y + extent.y > box.y; }))
                {
                    best = corner;
                    break;
                }
            }
            taken.emplace_back(best.x, best.y, best.x + extent.x, best.y + extent.y);
            return best;
        };
        for (const Body* each : order)
        {
            const Body& body = *each;
            const SystemMapView::Drawn& at = drawn[body.index];
            const bool picked = body.index == m_mapSelected;
            const bool hover = body.index == m_mapHovered;
            ImVec2 centre;
            if (!toScreen(at.at, centre))
            {
                continue;
            }
            if (picked || hover)
            {
                ImVec2 edge;
                const float r = toScreen(at.at + shot.Up() * at.radius, edge) ? std::max(std::hypot(edge.x - centre.x, edge.y - centre.y), 6.0f) : 10.0f;
                Brackets(draw, centre, r + 6.0f, picked ? kAmber : IM_COL32(255, 255, 255, 190));
            }
            const bool job = Job(shown->id.Packed(), body.index) != nullptr;
            if (body.kind == BodyKind::Station)
            {
                const RegionKindDef* kind = m_universeData.RegionKind(body.regions.front().kind);
                const CampaignState::Contract* contract = ContractAt(shown->id.Packed(), body.index, 0);
                const ImU32 colour = picked ? kAmber : hover ? IM_COL32(255, 255, 255, 255) : contract != nullptr ? (job ? kJob : kAmber) : RegionIsPort(body, 0) ? kHub : kStation;
                const bool port = RegionIsPort(body, 0);
                CategoryMark(draw, centre, kind != nullptr ? kind->category : std::string(), port ? 8.0f : 6.5f, colour);
                if (port)
                {
                    // One with stores and a yard, marked over it as a world with an outpost is
                    const ImVec2 word = TextSize("RESTOCK", tiny);
                    const ImVec2 wide{word.x + 12.0f, word.y};
                    const ImVec2 tag = room({{centre.x - wide.x * 0.5f, centre.y - (job ? 36.0f : 17.0f) - word.y}, {centre.x - wide.x * 0.5f, centre.y + 13.0f}}, wide);
                    const float left = tag.x;
                    const float over = tag.y;
                    Diamond(draw, {left + 4.0f, over + word.y * 0.5f}, 3.5f, kHub, true);
                    Label(draw, {left + 12.0f, over}, kHub, "RESTOCK", tiny);
                }
                if (job)
                {
                    JobMark(draw, centre, 15.0f, 1.0f);
                }
                const ImVec2 named = TextSize(body.name.c_str(), tiny);
                const ImVec2 corner = room({{centre.x + 15.0f, centre.y - tiny * 0.55f}, {centre.x - 15.0f - named.x, centre.y - tiny * 0.55f},
                                            {centre.x - named.x * 0.5f, centre.y + 11.0f}, {centre.x - named.x * 0.5f, centre.y - 15.0f - named.y}}, named);
                Label(draw, corner, colour, body.name.c_str(), tiny);
                if (contract != nullptr)
                {
                    Label(draw, {corner.x, corner.y + tiny * 1.15f}, job ? kJob : kAmber, job ? "CONTRACT ACCEPTED" : "CONTRACT", tiny);
                }
                continue;
            }
            if (job)
            {
                ImVec2 edge;
                const float r = toScreen(at.at + shot.Up() * at.radius, edge) ? std::max(std::hypot(edge.x - centre.x, edge.y - centre.y), 6.0f) : 10.0f;
                JobMark(draw, centre, r + 9.0f, 1.0f);
            }
            // A planet's name over it
            if (body.kind != BodyKind::Planet && !picked && !hover && !job && m_mapView.Distance() > 11.0f)
            {
                continue;
            }
            ImVec2 point;
            const bool beside = body.kind != BodyKind::Planet;
            if (!toScreen(beside ? at.at : at.at + shot.Up() * (at.radius * 1.35f), point))
            {
                continue;
            }
            const uint8_t known = m_campaign.Known(m_mapSystem, body.index);
            const ImU32 colour = picked ? kAmber : hover ? IM_COL32(255, 255, 255, 255) : known != 0 ? kText : kDim;
            const ImVec2 extent = TextSize(body.name.c_str(), small);
            ImVec2 rim;
            const float across = toScreen(at.at + shot.Right() * at.radius, rim) ? std::abs(rim.x - point.x) : 0.0f;
            // Clear of the pointer down at a contract's
            const ImVec2 over{point.x - extent.x * 0.5f, point.y - extent.y - (job ? 32.0f : 0.0f)};
            const ImVec2 corner = beside ? room({{point.x + across + 10.0f + (job ? 14.0f : 0.0f), point.y - extent.y * 0.5f}}, extent)
                                  : job || body.index == shown->hub ? room({over}, extent)
                                                                   : room({over, {over.x, 2.0f * centre.y - over.y - extent.y}}, extent);
            Label(draw, corner, colour, body.name.c_str(), small);
            // The world with an outpost on it
            if (body.index == shown->hub)
            {
                const ImVec2 word = TextSize("OUTPOST", tiny);
                const float left = corner.x + extent.x * 0.5f - (word.x + 12.0f) * 0.5f;
                Diamond(draw, {left + 4.0f, corner.y - word.y * 0.5f - 2.0f}, 3.5f, kHub, true);
                Label(draw, {left + 12.0f, corner.y - word.y - 2.0f}, kHub, "OUTPOST", tiny);
            }
            bool contract = false;
            for (int r = 0; r < static_cast<int>(body.regions.size()); ++r)
            {
                contract = contract || ContractAt(shown->id.Packed(), body.index, r) != nullptr;
            }
            if (contract)
            {
                const char* work = job ? "CONTRACT ACCEPTED" : "CONTRACT";
                const ImVec2 word = TextSize(work, tiny);
                const float lift = body.index == shown->hub ? word.y + 4.0f : 0.0f;
                Label(draw, {corner.x + extent.x * 0.5f - word.x * 0.5f, corner.y - word.y - 2.0f - lift}, job ? kJob : kAmber, work, tiny);
            }
        }
        // The distance rings' marks
        for (const float au : {1.0f, 5.0f, 20.0f, 50.0f})
        {
            ImVec2 point;
            const glm::vec3 at = SystemMapView::Place(*shown, {au, 0.0f, 0.0f});
            if (glm::length(at) < glm::length(drawn.empty() ? glm::vec3(0.0f) : drawn.back().at) * 1.6f && toScreen(at, point))
            {
                Label(draw, {point.x + 4.0f, point.y}, IM_COL32(150, 160, 180, 110), (Number(au, 0) + " AU").c_str(), tiny);
            }
        }
        if (ours)
        {
            // The one place the ship is going
            const int destination = m_campaign.plan.set && !m_campaign.plan.toSystem ? m_campaign.plan.body
                                    : m_campaign.travel.underway                     ? m_campaign.travel.target
                                                                                     : -1;
            ImVec2 point;
            if (destination >= 0 && destination < static_cast<int>(drawn.size()) && toScreen(drawn[static_cast<size_t>(destination)].at, point))
            {
                ImVec2 edge;
                const SystemMapView::Drawn& at = drawn[static_cast<size_t>(destination)];
                const float r = toScreen(at.at + shot.Up() * at.radius, edge) ? std::max(std::hypot(edge.x - point.x, edge.y - point.y), 6.0f) : 10.0f;
                Diamond(draw, point, r + 12.0f, kGo, false);
                LabelUnder(draw, point, r + 14.0f, kGo, m_campaign.travel.underway && !m_campaign.plan.set ? "COURSE" : "DESTINATION", kDim,
                           m_campaign.plan.set && !m_campaign.travel.underway ? "plotted: set out at the helm" : "", tiny, tiny);
            }
            const Body* at = m_campaign.travel.underway ? nullptr : shown->Find(m_campaign.body);
            if (at != nullptr && toScreen(drawn[static_cast<size_t>(at->index)].at, point))
            {
                ImVec2 edge;
                const SystemMapView::Drawn& body = drawn[static_cast<size_t>(at->index)];
                const float r = toScreen(body.at + shot.Up() * body.radius, edge) ? std::max(std::hypot(edge.x - point.x, edge.y - point.y), 6.0f) : 10.0f;
                const ImVec2 beside{point.x - r - (at->kind == BodyKind::Station ? 24.0f : 16.0f), point.y};
                ShipMark(draw, beside, {0.0f, -1.0f}, 28.0f);
                const int region = m_campaign.travel.region;
                const std::string doing = ShipLanded() && region >= 0 && region < static_cast<int>(at->regions.size())
                                              ? (at->kind == BodyKind::Station ? "docked at " : "landed at ") + at->regions[static_cast<size_t>(region)].designation
                                          : at->kind == BodyKind::Station ? "alongside"
                                                                          : "in orbit";
                LabelUnder(draw, point, r + 8.0f, kShipColour, "YOUR SHIP", kDim, doing, tiny, tiny);
            }
            const glm::vec3 ship = SystemMapView::ShipAt(*shown, drawn, m_campaign.clock, Travel::ShipPosition(m_campaign, *shown));
            if (at == nullptr && toScreen(ship, point))
            {
                glm::vec2 way{0.0f, -1.0f};
                ImVec2 ahead;
                if (m_campaign.travel.underway && m_campaign.travel.target >= 0 && toScreen(drawn[static_cast<size_t>(m_campaign.travel.target)].at, ahead) &&
                    std::hypot(ahead.x - point.x, ahead.y - point.y) > 1.0f)
                {
                    way = glm::normalize(glm::vec2(ahead.x - point.x, ahead.y - point.y));
                }
                ShipMark(draw, point, way, 36.0f);
                LabelUnder(draw, point, 21.0f, kShipColour, "YOUR SHIP", kDim, m_campaign.travel.underway ? "under way" : "holding", small, tiny);
            }
        }
        else
        {
            // Another system
            const int destination = m_campaign.plan.set && m_campaign.plan.toSystem && m_campaign.plan.system == m_mapSystem ? m_campaign.plan.body
                                    : m_campaign.travel.interstellar && m_campaign.travel.toSystem == m_mapSystem          ? m_campaign.travel.onward
                                                                                                                           : -1;
            ImVec2 point;
            if (destination >= 0 && destination < static_cast<int>(drawn.size()) && toScreen(drawn[static_cast<size_t>(destination)].at, point))
            {
                ImVec2 edge;
                const SystemMapView::Drawn& at = drawn[static_cast<size_t>(destination)];
                const float r = toScreen(at.at + shot.Up() * at.radius, edge) ? std::max(std::hypot(edge.x - point.x, edge.y - point.y), 6.0f) : 10.0f;
                Diamond(draw, point, r + 12.0f, kGo, false);
                LabelUnder(draw, point, r + 14.0f, kGo, "DESTINATION", kDim, m_campaign.travel.interstellar ? "on course" : "plotted: set out at the helm",
                           tiny, tiny);
            }
        }
    }
    else if (globe != nullptr)
    {
        const glm::vec3 eye = glm::normalize(shot.Eye());
        const glm::vec3 sun = SunOverBody(*shown, *globe);
        const bool heading = ours && (m_campaign.travel.underway ? m_campaign.travel.target == globe->index : m_campaign.body == globe->index);
        for (int i = 0; i < static_cast<int>(globe->regions.size()); ++i)
        {
            if (!RegionKnown(*globe, i))
            {
                continue;
            }
            const LandingRegion& region = globe->regions[static_cast<size_t>(i)];
            const glm::vec3 at = AreaOnGlobe(region);
            const float facing = glm::dot(at, eye);
            ImVec2 point;
            if (facing < 0.05f || !toScreen(at * 1.01f, point))
            {
                continue;
            }
            const float fade = std::clamp((facing - 0.05f) * 5.0f, 0.0f, 1.0f);
            const bool day = glm::dot(at, sun) > 0.0f;
            const bool picked = i == m_mapRegion;
            const bool hover = i == m_mapHoverRegion;
            const bool chosen = heading && m_campaign.travel.region == i;
            const bool port = RegionIsPort(*globe, i);
            const ImU32 colour = Faded(chosen ? kGo : picked ? kAmber : port ? kHub : day ? kText : kNight, fade);
            if (port)
            {
                // A hub: where the ship itself sets down
                Diamond(draw, point, 5.0f, colour, true);
                Diamond(draw, point, 9.0f, colour, false);
            }
            else
            {
                // Marked by what the scan makes of it
                const RegionKindDef* kind = m_universeData.RegionKind(region.kind);
                CategoryMark(draw, point, kind != nullptr ? kind->category : std::string(), 7.5f, colour);
            }
            if (picked || hover)
            {
                Brackets(draw, point, 16.0f, Faded(picked ? kAmber : IM_COL32(255, 255, 255, 200), fade));
            }
            // On a plate of its own where there is a contract taken on
            const CampaignState::Contract* contract = ContractAt(shown->id.Packed(), globe->index, i);
            const bool job = contract != nullptr && contract->status == CampaignState::Contract::Status::Accepted;
            const std::string work = contract == nullptr ? std::string() : (job ? "CONTRACT ACCEPTED   " : "CONTRACT   ") + PayText(*contract);
            const float beside = job ? 28.0f : 18.0f;
            if (job)
            {
                const float wide = std::max(TextSize(region.designation.c_str(), small).x, TextSize(work.c_str(), tiny).x);
                draw->AddRectFilled({point.x + beside - 6.0f, point.y - small * 0.55f - 4.0f},
                                    {point.x + beside + wide + 6.0f, point.y + small * 0.45f + tiny * 2.4f + 3.0f}, Faded(IM_COL32(8, 11, 15, 215), fade), 2.0f);
                JobMark(draw, point, 17.0f, fade);
            }
            Label(draw, {point.x + beside, point.y - small * 0.55f}, job && !chosen ? Faded(kText, fade) : colour, region.designation.c_str(), small);
            const bool shipHere = chosen && port && ShipLanded();
            const std::string under =
                std::string(shipHere ? "YOUR SHIP IS HERE   " : chosen ? (port ? "LANDING HERE   " : "GOING DOWN HERE   ") : port ? OutpostTag(region) : "") +
                (day ? "DAY" : "NIGHT");
            if (shipHere)
            {
                ShipMark(draw, {point.x - 22.0f, point.y}, {0.0f, -1.0f}, 24.0f, fade);
            }
            Label(draw, {point.x + beside, point.y + small * 0.45f}, Faded(chosen ? kGo : kDim, fade), under.c_str(), tiny);
            // Work there
            if (contract != nullptr)
            {
                Label(draw, {point.x + beside, point.y + small * 0.45f + tiny * 1.25f}, Faded(job ? kJob : kAmber, fade), work.c_str(), tiny);
            }
        }
        // The ship going round
        if (ours && !m_campaign.travel.underway && m_campaign.body == globe->index && !ShipLanded())
        {
            const glm::vec3 at = ShipOverGlobe(*globe);
            // Hidden behind the globe when it is round the far side
            const glm::vec3 eyeAt = shot.Eye();
            const glm::vec3 toShip = at - eyeAt;
            const float along = -glm::dot(eyeAt, glm::normalize(toShip));
            const bool behind = along > 0.0f && along < glm::length(toShip) && glm::length(eyeAt + glm::normalize(toShip) * along) < 1.0f;
            ImVec2 point;
            if (!behind && toScreen(at, point))
            {
                ShipMark(draw, point, {0.0f, -1.0f}, 36.0f);
                LabelUnder(draw, point, 21.0f, kShipColour, "YOUR SHIP", kDim, "in orbit", small, tiny);
            }
        }
    }
    // What is under the pointer, on a card by it
    if (hovered && m_mapDragButton < 0)
    {
        const ImVec2 pointer = ImGui::GetIO().MousePos;
        if (m_mapLevel == MapLevel::Galaxy && m_mapHasHoverSystem)
        {
            const SystemGlance& glance = m_universe.Glance(SystemId::Unpack(m_mapHoverSystem));
            const float lightYears = glm::length(glance.position - Travel::GalaxyPosition(m_campaign, m_universe));
            std::vector<std::pair<std::string, ImU32>> lines{{Number(lightYears, 1) + " light years away", kText}};
            lines.emplace_back(m_mapHoverSystem == m_campaign.system ? "The ship is here" : "Crossing " + About(Travel::InterstellarSeconds(lightYears, ShipDrive())),
                               m_mapHoverSystem == m_campaign.system ? kShipColour : kDim);
            HoverCard(pointer, glance.name, lines, "", kAmber);
        }
        else if (m_mapLevel == MapLevel::System && m_mapHovered >= 0)
        {
            const Body& body = shown->bodies[static_cast<size_t>(m_mapHovered)];
            std::vector<std::pair<std::string, ImU32>> lines{{body.kind == BodyKind::Moon ? "Moon" : body.gas ? "Gas giant" : "Planet", kText}};
            const RegionKindDef* station = body.kind == BodyKind::Station ? m_universeData.RegionKind(body.regions.front().kind) : nullptr;
            if (body.kind == BodyKind::Station)
            {
                lines.front().first = (station != nullptr ? station->name : body.regions.front().kind) + ", " + StationWhere(*shown, body);
            }
            if (ours && m_campaign.body == body.index && !m_campaign.travel.underway)
            {
                lines.emplace_back("The ship is here", kShipColour);
            }
            else if (ours)
            {
                const float distance = glm::length(shown->Position(body.index, m_campaign.clock) - Travel::ShipPosition(m_campaign, *shown));
                lines.emplace_back(Number(distance, 2) + " AU away, " + About(Travel::Seconds(distance * 1.15f, ShipDrive())) + " flying", kDim);
            }
            int areas = 0;
            for (int i = 0; i < static_cast<int>(body.regions.size()); ++i)
            {
                areas += RegionKnown(body, i) ? 1 : 0;
            }
            if (body.kind != BodyKind::Station && (areas > 0 || body.Landable()))
            {
                lines.emplace_back(areas == 1 ? "1 landing area" : std::to_string(areas) + " landing areas", kDim);
            }
            if (Job(shown->id.Packed(), body.index) != nullptr)
            {
                lines.emplace_back("Contract taken on here", kJob);
            }
            HoverCard(pointer, body.name, lines, station != nullptr ? station->category : std::string(), kAmber);
        }
        else if (m_mapLevel == MapLevel::Body && globe != nullptr && m_mapHoverRegion >= 0)
        {
            const LandingRegion& region = globe->regions[static_cast<size_t>(m_mapHoverRegion)];
            const RegionKindDef* kind = m_universeData.RegionKind(region.kind);
            const glm::vec3 sun = SunOverBody(*shown, *globe);
            const bool day = glm::dot(AreaOnGlobe(region), sun) > 0.0f;
            const bool port = RegionIsPort(*globe, m_mapHoverRegion);
            std::vector<std::pair<std::string, ImU32>> lines{{kind != nullptr ? kind->name : region.kind, kText}};
            lines.emplace_back((day ? "Day, " : "Night, ") + LocalTime(sun, region) + " there", day ? kText : kNight);
            if (port)
            {
                lines.emplace_back("Outpost: the ship lands here", kHub);
            }
            if (const CampaignState::Contract* contract = ContractAt(shown->id.Packed(), globe->index, m_mapHoverRegion))
            {
                const bool taken = contract->status == CampaignState::Contract::Status::Accepted;
                lines.emplace_back((taken ? "Contract taken on, " : "Contract, ") + PayText(*contract), taken ? kJob : kAmber);
            }
            else if (LeadAt(shown->id.Packed(), globe->index, m_mapHoverRegion) != nullptr)
            {
                lines.emplace_back("Finding", kAmber);
            }
            HoverCard(pointer, region.designation, lines, port ? std::string() : kind != nullptr ? kind->category : std::string(), port ? kHub : day ? kAmber : kNight);
        }
    }
    // The fade between scales
    {
        const float dark = m_mapTransition.active ? glm::smoothstep(0.05f, 0.28f, m_mapTransition.time) : glm::smoothstep(0.0f, 1.0f, m_mapFadeIn);
        if (dark > 0.001f)
        {
            draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, static_cast<int>(dark * 235.0f)));
        }
    }
    ImGui::End();

    // Watched, its buttons only to look at
    ImGui::BeginDisabled(watching);
    DrawMapBars(shown);
    if (m_mapLevel == MapLevel::Galaxy)
    {
        DrawMapGalaxyPanels();
    }
    else if (m_mapLevel == MapLevel::System)
    {
        DrawMapSystemPanels(*shown);
    }
    else
    {
        DrawMapBodyPanels(*shown);
    }
    DrawMapJobs();
    ImGui::EndDisabled();
    if (watching)
    {
        const std::string who = "Watching " + NameOfPlayer(m_mapHolder) + " at the map";
        const ImVec2 wide = ImGui::CalcTextSize(who.c_str());
        ImGui::GetForegroundDrawList()->AddText({origin.x + (size.x - wide.x) * 0.5f, origin.y + 48.0f}, IM_COL32(236, 156, 64, 230), who.c_str());
    }
}

// The panels

void PredationGame::DrawMapBars(const StarSystem* shown)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;

    // Along the top
    ImGui::SetNextWindowPos({origin.x + kEdge, origin.y + 14.0f});
    ImGui::SetNextWindowSize({size.x - 2.0f * kEdge, 48.0f});
    if (ImGui::Begin("##mapbar", nullptr, kPanel | ImGuiWindowFlags_NoScrollbar))
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kAmberText, "NAVIGATION");
        ImGui::SameLine(0.0f, 18.0f);
        const auto crumb = [&](const std::string& text, bool current)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, current ? kAmberText : ImVec4(0.85f, 0.88f, 0.9f, 1.0f));
            const bool pressed = ImGui::Button(text.c_str()) && !current;
            ImGui::PopStyleColor(2);
            return pressed;
        };
        if (crumb("GALAXY", m_mapLevel == MapLevel::Galaxy))
        {
            ShowMapGalaxy(shown != nullptr ? shown->galaxy : Travel::GalaxyPosition(m_campaign, m_universe), 30.0f);
        }
        if (shown != nullptr)
        {
            ImGui::SameLine(0.0f, 2.0f);
            ImGui::TextColored(kDimText, ">");
            ImGui::SameLine(0.0f, 2.0f);
            if (crumb(shown->name, m_mapLevel == MapLevel::System))
            {
                ShowMapSystem(m_mapSystem, m_mapSelected);
            }
            if (m_mapLevel == MapLevel::Body)
            {
                if (const Body* body = shown->Find(m_mapSelected))
                {
                    ImGui::SameLine(0.0f, 2.0f);
                    ImGui::TextColored(kDimText, ">");
                    ImGui::SameLine(0.0f, 2.0f);
                    crumb(body->name, true);
                }
            }
        }
        // The ship, and the course
        const std::string status = ShipStatus();
        const bool canCancel = m_campaign.travel.underway && !m_campaign.travel.interstellar && m_campaign.travel.target >= 0;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float wide = 26.0f + ImGui::CalcTextSize(status.c_str()).x + (m_campaign.plan.set ? 36.0f + ImGui::CalcTextSize(("Course plotted" + PlanName()).c_str()).x : 0.0f);
        ImGui::SameLine(0.0f, 40.0f);
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), (size.x - 2.0f * kEdge - wide) * 0.5f));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ShipMark(draw, {at.x + 8.0f, at.y + ImGui::GetFrameHeight() * 0.5f}, {0.0f, -1.0f}, 19.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 26.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(m_campaign.travel.underway ? kAmberText : ImVec4(0.85f, 0.88f, 0.9f, 1.0f), "%s", status.c_str());
        if (m_campaign.plan.set)
        {
            ImGui::SameLine(0.0f, 26.0f);
            ImGui::TextColored(kDimText, "Course plotted");
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::TextColored(kGoText, "%s", PlanName().c_str());
        }
        // The map is everybody's
        if (m_mapMovedFor > 0.0f && m_mapMovedBy >= 0)
        {
            std::string name = "Player " + std::to_string(m_mapMovedBy + 1);
            for (const RemotePlayerView& remote : RemotePlayers())
            {
                name = remote.id == m_mapMovedBy ? remote.name : name;
            }
            ImGui::SameLine(0.0f, 26.0f);
            ImGui::TextColored(ImVec4(0.55f, 0.58f, 0.62f, std::min(m_mapMovedFor, 1.0f)), "moved by %s", name.c_str());
        }
        ImGui::SameLine(size.x - 2.0f * kEdge - 96.0f - 18.0f - (canCancel ? 158.0f : 0.0f));
        if (canCancel)
        {
            if (ImGui::Button("Call off course", {150.0f, 0.0f}))
            {
                AskCampaign(CampaignAction::CancelCourse);
            }
            ImGui::SameLine();
        }
        if (ImGui::Button("Close", {96.0f, 0.0f}))
        {
            CloseSystemMap();
        }
        if (m_campaign.travel.underway)
        {
            // How far along she is
            const float whole = std::max(m_campaign.travel.duration, 1.0f);
            const float done = m_campaign.travel.interstellar ? Travel::CrossingDone(m_campaign) : std::clamp(1.0f - TravelTimeLeft() / whole, 0.0f, 1.0f);
            const ImVec2 low = ImGui::GetWindowPos();
            const ImVec2 box = ImGui::GetWindowSize();
            draw->AddRectFilled({low.x, low.y + box.y - 3.0f}, {low.x + box.x * done, low.y + box.y}, kAmber);
        }
    }
    ImGui::End();

    // What the marks are, down in the corner
    struct Key
    {
        int mark;
        const char* words;
    };
    std::vector<Key> keys;
    if (m_mapLevel == MapLevel::Galaxy)
    {
        keys = {{1, "Your ship"}, {3, "Been there"}, {5, "Drive's reach"}, {6, "Charted"}};
    }
    else if (m_mapLevel == MapLevel::System)
    {
        keys = {{1, "Your ship"}, {0, "Restock"}, {11, "Station"}, {12, "Abandoned ship"}};
    }
    else
    {
        keys = {{1, "Your ship"}, {0, "Outpost"}, {7, "Structure"}, {8, "Wreck"}, {9, "Signal"}, {10, "Survey"}};
    }
    ImGui::SetNextWindowPos({origin.x + size.x - kEdge, origin.y + size.y - kEdge}, ImGuiCond_Always, {1.0f, 1.0f});
    if (!ImGui::Begin("##maplegend", nullptr, kPanel | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs))
    {
        ImGui::End();
        return;
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (const Key& key : keys)
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 middle{at.x + 11.0f, at.y + ImGui::GetTextLineHeight() * 0.5f};
        switch (key.mark)
        {
        case 0: Diamond(draw, middle, 4.5f, kHub, true); break;
        case 1: ShipMark(draw, middle, {0.0f, -1.0f}, 17.0f); break;
        case 3: draw->AddCircle(middle, 5.5f, IM_COL32(220, 226, 230, 150), 16, 1.0f); break;
        case 5: draw->AddLine({middle.x - 7.0f, middle.y}, {middle.x + 7.0f, middle.y}, IM_COL32(236, 156, 64, 200), 1.5f); break;
        case 7: CategoryMark(draw, middle, "structure", 6.0f, kText); break;
        case 8: CategoryMark(draw, middle, "wreck", 6.0f, kText); break;
        case 9: CategoryMark(draw, middle, "signal", 6.0f, kText); break;
        case 10: CategoryMark(draw, middle, "survey", 6.0f, kText); break;
        case 11: CategoryMark(draw, middle, "station", 6.0f, kStation); break;
        case 12: CategoryMark(draw, middle, "drifter", 6.0f, kStation); break;
        default:
            draw->AddLine({middle.x - 7.0f, middle.y}, {middle.x - 2.0f, middle.y}, IM_COL32(120, 170, 220, 160), 1.5f);
            draw->AddLine({middle.x + 2.0f, middle.y}, {middle.x + 7.0f, middle.y}, IM_COL32(120, 170, 220, 160), 1.5f);
            break;
        }
        ImGui::SetCursorScreenPos({at.x + 28.0f, at.y});
        ImGui::TextColored(kDimText, "%s", key.words);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
    }
    ImGui::Dummy({0.0f, 0.0f});
    ImGui::End();
}

const CampaignState::Contract* PredationGame::Job(uint64_t system, int body) const
{
    for (const CampaignState::Contract& contract : m_campaign.contracts)
    {
        if (contract.status == CampaignState::Contract::Status::Accepted && contract.system == system && (body < 0 || contract.body == body))
        {
            return &contract;
        }
    }
    return nullptr;
}

void PredationGame::DrawMapJobs()
{
    // Beside the panel down the left
    if (Contracts::Taken(m_campaign) == 0)
    {
        return;
    }
    const ImVec2 origin = ImGui::GetMainViewport()->Pos;
    ImGui::SetNextWindowPos({origin.x + kEdge + kLeftWide + 12.0f, origin.y + kUnder});
    ImGui::SetNextWindowSizeConstraints({270.0f, 0.0f}, {270.0f, 400.0f});
    if (ImGui::Begin("##mapjobs", nullptr, kPanel | ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kJob), "ACCEPTED CONTRACTS");
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float line = ImGui::GetTextLineHeight();
        for (const CampaignState::Contract& contract : m_campaign.contracts)
        {
            if (contract.status != CampaignState::Contract::Status::Accepted)
            {
                continue;
            }
            const StarSystem* system = m_universe.System(contract.system);
            const Body* body = system != nullptr ? system->Find(contract.body) : nullptr;
            if (body == nullptr || contract.region < 0 || contract.region >= static_cast<int>(body->regions.size()))
            {
                continue;
            }
            ImGui::PushID(static_cast<int>(contract.id));
            const ImVec2 corner = ImGui::GetCursorScreenPos();
            const bool station = body->kind == BodyKind::Station;
            const bool shown = m_mapSystem == contract.system && m_mapSelected == contract.body &&
                               (station ? m_mapLevel == MapLevel::System : m_mapLevel == MapLevel::Body && m_mapRegion == contract.region);
            if (ImGui::Selectable("##job", shown, ImGuiSelectableFlags_None, {0.0f, line * 2.0f + 6.0f}) && !m_mapTransition.active)
            {
                if (m_mapLevel == MapLevel::Body && m_mapSystem == contract.system && m_mapSelected == contract.body)
                {
                    m_mapRegion = contract.region;
                    m_mapView.FaceFrom(AreaOnGlobe(body->regions[static_cast<size_t>(contract.region)]) + glm::vec3(0.0f, 0.2f, 0.0f));
                }
                else
                {
                    ShowMapPlace(contract.system, contract.body, contract.region);
                }
            }
            draw->AddText({corner.x + 2.0f, corner.y + 2.0f}, shown ? kAmber : kText, body->regions[static_cast<size_t>(contract.region)].designation.c_str());
            const std::string where = (station ? StationWhere(*system, *body) : body->name) + (contract.system != m_campaign.system ? ", " + system->name : "");
            draw->AddText({corner.x + 2.0f, corner.y + line + 3.0f}, kDim, where.c_str());
            ImGui::PopID();
        }
    }
    ImGui::End();
}

void PredationGame::DrawMapGalaxyPanels()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const glm::vec3 ship = Travel::GalaxyPosition(m_campaign, m_universe);
    const bool aboard = m_map == MapChoice::Ship;

    // Down the left
    Column(false);
    if (ImGui::Begin("##mapgalaxylist", nullptr, kPanel))
    {
        Title("Galaxy", "The ship's charts, as far as they go");
        ImGui::Spacing();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##find", "Find a system by name", m_mapSearch, sizeof(m_mapSearch));
        const std::string search = m_mapSearch;
        if (glm::length(ship - m_mapListedFrom) > 2.0f || search != m_mapListedFor)
        {
            m_mapListedFrom = ship;
            m_mapListedFor = search;
            m_mapListed.clear();
            for (const SystemId& id : m_universe.Near(ship, search.empty() ? 45.0f : 160.0f))
            {
                if (SystemCharted(id.Packed()) && (search.empty() || Contains(m_universe.Glance(id).name, search.c_str())))
                {
                    m_mapListed.push_back(id);
                }
                if (m_mapListed.size() >= 60)
                {
                    break;
                }
            }
        }
        Section(search.empty() ? "NEAREST" : "FOUND");
        if (ImGui::BeginChild("##systems", {0.0f, -150.0f}))
        {
            if (m_mapListed.empty())
            {
                Wrapped(kDimText, "Nothing by that name within 160 light years.");
            }
            for (const SystemId& id : m_mapListed)
            {
                const SystemGlance& glance = m_universe.Glance(id);
                const uint64_t packed = id.Packed();
                ImGui::PushID(std::to_string(packed).c_str());
                const bool picked = m_mapHasPickedSystem && m_mapPickedSystem == packed;
                const ImVec2 corner{ImGui::GetCursorScreenPos().x + 4.0f, ImGui::GetCursorScreenPos().y + 2.0f};
                if (ImGui::Selectable("##system", picked, ImGuiSelectableFlags_AllowDoubleClick, {0.0f, ImGui::GetTextLineHeight() + 4.0f}))
                {
                    m_mapPickedSystem = packed;
                    m_mapHasPickedSystem = true;
                    m_mapView.Focus(glance.position, std::min(m_mapView.Distance(), 40.0f));
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    {
                        ShowMapSystem(packed, -1);
                        ImGui::PopID();
                        break;
                    }
                }
                const bool hover = ImGui::IsItemHovered();
                if (hover)
                {
                    m_mapHoverSystem = packed;
                    m_mapHasHoverSystem = true;
                }
                ImDrawList* draw = ImGui::GetWindowDrawList();
                const float line = ImGui::GetTextLineHeight();
                draw->AddCircleFilled({corner.x + 7.0f, corner.y + line * 0.5f}, 4.0f, Colour(glm::mix(glance.starColor, glm::vec3(1.0f), 0.2f), 1.0f));
                draw->AddText({corner.x + 20.0f, corner.y}, picked ? kAmber : kText, glance.name.c_str());
                std::string tag;
                if (packed == m_campaign.system && !m_campaign.travel.interstellar)
                {
                    tag = "HERE";
                }
                else if (m_campaign.travel.interstellar && packed == m_campaign.travel.toSystem)
                {
                    tag = "COURSE";
                }
                else
                {
                    tag = Number(glm::length(glance.position - ship), 1) + " LY";
                }
                const ImVec2 tagSize = ImGui::CalcTextSize(tag.c_str());
                const float right = corner.x + ImGui::GetContentRegionAvail().x - 4.0f;
                draw->AddText({right - tagSize.x - 4.0f, corner.y}, tag == "HERE" || tag == "COURSE" ? kAmber : kDim, tag.c_str());
                const uint8_t known = m_campaign.Known(packed, -1);
                if ((known & (CampaignState::kKnownVisited | CampaignState::kKnownRecords)) != 0)
                {
                    const char* word = (known & CampaignState::kKnownVisited) != 0 ? "visited" : "on file";
                    draw->AddText({right - tagSize.x - 4.0f - ImGui::CalcTextSize(word).x - 10.0f, corner.y}, kDim, word);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        Section("BEEN TO");
        if (ImGui::BeginChild("##visited", {0.0f, 0.0f}))
        {
            for (const auto& [key, bits] : m_campaign.known)
            {
                const size_t colon = key.find(':');
                if (colon == std::string::npos || key.compare(colon, std::string::npos, ":-1") != 0 || (bits & CampaignState::kKnownVisited) == 0)
                {
                    continue;
                }
                const uint64_t packed = std::stoull(key.substr(0, colon));
                const SystemGlance& glance = m_universe.Glance(SystemId::Unpack(packed));
                ImGui::PushID(key.c_str());
                if (ImGui::Selectable(glance.name.c_str(), m_mapHasPickedSystem && m_mapPickedSystem == packed))
                {
                    m_mapPickedSystem = packed;
                    m_mapHasPickedSystem = true;
                    m_mapView.Focus(glance.position, std::min(m_mapView.Distance(), 40.0f));
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();

    // Down the right
    if (!m_mapHasPickedSystem)
    {
        return;
    }
    const SystemGlance& glance = m_universe.Glance(SystemId::Unpack(m_mapPickedSystem));
    Column(true);
    if (ImGui::Begin("##mapgalaxyinfo", nullptr, kPanel | ImGuiWindowFlags_AlwaysAutoResize))
    {
        const StarDef* star = nullptr;
        for (const StarDef& def : m_universeData.stars)
        {
            star = def.id == glance.star ? &def : star;
        }
        Title(glance.name, star != nullptr ? star->name : glance.star);
        const bool here = m_mapPickedSystem == m_campaign.system && !m_campaign.travel.interstellar;
        const bool course = m_campaign.travel.interstellar && m_mapPickedSystem == m_campaign.travel.toSystem;
        const bool visited = (m_campaign.Known(m_mapPickedSystem, -1) & CampaignState::kKnownVisited) != 0;
        Section("SYSTEM");
        const float distance = glm::length(glance.position - ship);
        Row("Status", here ? "The ship is here" : course ? "On course" : visited ? "Been here" : "Not been here");
        if (!here)
        {
            Row("Distance", Number(distance, 1) + " light years");
            Row("Crossing", About(Travel::InterstellarSeconds(distance, ShipDrive())));
        }
        if (visited || here)
        {
            if (const StarSystem* system = m_universe.System(m_mapPickedSystem))
            {
                int planets = 0;
                int moons = 0;
                int stations = 0;
                int adrift = 0;
                for (const Body& body : system->bodies)
                {
                    if (body.kind == BodyKind::Station)
                    {
                        const RegionKindDef* kind = m_universeData.RegionKind(body.regions.front().kind);
                        (kind != nullptr && kind->category == "drifter" ? adrift : stations) += 1;
                    }
                    planets += body.kind == BodyKind::Planet ? 1 : 0;
                    moons += body.kind == BodyKind::Moon ? 1 : 0;
                }
                Row("Bodies", std::to_string(planets) + " planets, " + std::to_string(moons) + " moons");
                if (stations > 0)
                {
                    Row("Stations", std::to_string(stations));
                }
                if (adrift > 0)
                {
                    Row("Abandoned ships", std::to_string(adrift));
                }
                if (const SkySight sight = SightOf(m_mapPickedSystem, system->seed); sight.kind != SkySight::Kind::None)
                {
                    Row("In view", SkySight::Title(sight.kind));
                }
                const Body* hubWorld = system->Find(system->hub);
                const bool hasHub = hubWorld != nullptr && system->hubRegion >= 0 && system->hubRegion < static_cast<int>(hubWorld->regions.size());
                Row("Outpost", hasHub ? "Yes: ships land there" : "None", true);
                if (hasHub)
                {
                    Row("Run by", OperatorOf(hubWorld->regions[static_cast<size_t>(system->hubRegion)]), true);
                }
            }
        }
        else if ((m_campaign.Known(m_mapPickedSystem, -1) & CampaignState::kKnownRecords) != 0)
        {
            if (const StarSystem* system = m_universe.System(m_mapPickedSystem))
            {
                Row("Bodies", std::to_string(system->bodies.size()) + " on CIRRA's records");
            }
        }
        else
        {
            Row("Bodies", "", false);
        }
        Row("CIRRA", MapRecordsText(m_mapPickedSystem), true);
        ImGui::Dummy({0.0f, 6.0f});
        if (ImGui::Button("Open the system", {-1.0f, 34.0f}))
        {
            ShowMapSystem(m_mapPickedSystem, -1);
        }
        if (course)
        {
            Wrapped(kAmberText, "On course. %s left.", About((1.0f - Travel::CrossingDone(m_campaign)) * m_campaign.travel.duration).c_str());
        }
        else if (!here)
        {
            const float reach = Travel::CrossingRange(DriveTier());
            const bool canCross = reach > 0.0f && distance <= reach;
            const bool plotted = m_campaign.plan.set && m_campaign.plan.toSystem && m_campaign.plan.system == m_mapPickedSystem;
            ImGui::BeginDisabled(!aboard || m_cine.Active() || !canCross || plotted);
            if (ImGui::Button(plotted ? "Plotted. Set out from the helm" : "Plot course for this system", {-1.0f, 32.0f}))
            {
                AskSystemCourse(m_mapPickedSystem);
            }
            ImGui::EndDisabled();
            if (reach <= 0.0f)
            {
                Wrapped(kDimText, "Crossing between the stars needs an upgraded drive.");
            }
            else if (!canCross)
            {
                Wrapped(kDimText, "Beyond the drive's reach of %d light years. A better drive goes further.", static_cast<int>(reach));
            }
            if (!aboard)
            {
                Wrapped(kDimText, "Courses are set aboard the ship.");
            }
        }
    }
    ImGui::End();
}

void PredationGame::DrawMapSystemPanels(const StarSystem& system)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const std::vector<SystemMapView::Drawn> drawn = SystemMapView::Layout(system, m_campaign.clock);
    const bool ours = m_mapSystem == m_campaign.system && !m_campaign.travel.interstellar;
    const bool aboard = m_map == MapChoice::Ship;
    const StarDef* star = nullptr;
    for (const StarDef& def : m_universeData.stars)
    {
        star = def.id == system.star ? &def : star;
    }

    // Down the left
    Column(false);
    if (ImGui::Begin("##mapbodies", nullptr, kPanel))
    {
        Title(system.name, star != nullptr ? star->name : system.star);
        if (const SkySight sight = SightOf(system.id.Packed(), system.seed); sight.kind != SkySight::Kind::None)
        {
            Section("IN VIEW");
            ImGui::TextUnformatted(SkySight::Title(sight.kind));
        }
        Section("BODIES");
        if (ImGui::BeginChild("##bodylist", {0.0f, -40.0f}))
        {
            bool stations = false;
            for (const Body& body : system.bodies)
            {
                const bool station = body.kind == BodyKind::Station;
                if (station && !stations)
                {
                    stations = true;
                    Section("STATIONS AND SHIPS");
                }
                ImGui::PushID(body.index);
                const bool picked = body.index == m_mapSelected;
                const ImVec2 corner{ImGui::GetCursorScreenPos().x + 4.0f, ImGui::GetCursorScreenPos().y + 2.0f};
                if (ImGui::Selectable("##body", picked, ImGuiSelectableFlags_AllowDoubleClick, {0.0f, ImGui::GetTextLineHeight() + 4.0f}))
                {
                    m_mapSelected = body.index;
                    m_mapView.Focus(drawn[body.index].at, drawn[body.index].radius * (station ? body.parent >= 0 ? 80.0f : 40.0f : 12.0f));
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    {
                        ShowMapBody(body.index);
                        ImGui::PopID();
                        break;
                    }
                }
                if (ImGui::IsItemHovered())
                {
                    m_mapHovered = body.index;
                }
                ImDrawList* draw = ImGui::GetWindowDrawList();
                const float line = ImGui::GetTextLineHeight();
                const float indent = body.kind == BodyKind::Moon ? 16.0f : 0.0f;
                const ImVec2 icon{corner.x + indent + 7.0f, corner.y + line * 0.5f};
                if (station)
                {
                    const RegionKindDef* kind = m_universeData.RegionKind(body.regions.front().kind);
                    CategoryMark(draw, icon, kind != nullptr ? kind->category : std::string(), 4.8f, picked ? kAmber : RegionIsPort(body, 0) ? kHub : kStation);
                }
                else
                {
                    const glm::vec3 tint = body.gas ? glm::mix(body.groundA, body.groundB, 0.5f) : glm::mix(body.groundA, body.ocean, body.oceanAmount * 0.6f);
                    draw->AddCircleFilled(icon, body.kind == BodyKind::Moon ? 3.5f : 5.0f, Colour(tint, 1.0f));
                    if (body.index == system.hub)
                    {
                        draw->AddCircle(icon, 8.0f, IM_COL32(150, 220, 255, 200), 0, 1.2f);
                    }
                }
                const uint8_t known = m_campaign.Known(m_mapSystem, body.index);
                // Dim where there is nowhere to go down
                draw->AddText({corner.x + indent + 20.0f, corner.y}, picked ? kAmber : known != 0 && !body.regions.empty() ? kText : kDim, body.name.c_str());
                // Work there
                bool contractHere = false;
                for (int r = 0; r < static_cast<int>(body.regions.size()); ++r)
                {
                    contractHere = contractHere || ContractAt(system.id.Packed(), body.index, r) != nullptr;
                }
                const char* tag = nullptr;
                ImU32 tagColour = kAmber;
                if (ours && !m_campaign.travel.underway && body.index == m_campaign.body)
                {
                    tag = Docked() ? "DOCKED" : ShipLanded() ? "LANDED" : "HERE";
                }
                else if (ours && m_campaign.travel.underway && body.index == m_campaign.travel.target)
                {
                    tag = "COURSE";
                }
                else if (contractHere)
                {
                    tag = "CONTRACT";
                }
                else if (station ? RegionIsPort(body, 0) : body.index == system.hub)
                {
                    tag = station ? "RESTOCK" : "OUTPOST";
                    tagColour = kHub;
                }
                else if ((known & CampaignState::kKnownVisited) != 0)
                {
                    tag = "visited";
                    tagColour = kDim;
                }
                if (tag != nullptr)
                {
                    const float right = corner.x + ImGui::GetContentRegionAvail().x - 4.0f;
                    draw->AddText({right - ImGui::CalcTextSize(tag).x - 4.0f, corner.y}, tagColour, tag);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        if (ImGui::Button("Whole system", {150.0f, 0.0f}))
        {
            float outermost = 10.0f;
            for (const SystemMapView::Drawn& at : drawn)
            {
                outermost = std::max(outermost, glm::length(at.at));
            }
            m_mapView.Focus(glm::vec3(0.0f), outermost * 2.35f);
        }
        ImGui::SameLine();
        if (ImGui::Button("Galaxy", {-1.0f, 0.0f}))
        {
            ShowMapGalaxy(system.galaxy, 30.0f);
        }
    }
    ImGui::End();

    // Down the right
    const Body* picked = system.Find(m_mapSelected);
    if (picked == nullptr)
    {
        return;
    }
    Column(true);
    if (ImGui::Begin("##mapinfo", nullptr, kPanel | ImGuiWindowFlags_AlwaysAutoResize))
    {
        std::string what;
        const bool station = picked->kind == BodyKind::Station;
        const RegionKindDef* kind = station ? m_universeData.RegionKind(picked->regions.front().kind) : nullptr;
        if (station)
        {
            what = (kind != nullptr ? kind->name : picked->regions.front().kind) + ", " + StationWhere(system, *picked);
        }
        else if (picked->kind == BodyKind::Moon)
        {
            what = "Moon of " + system.bodies[static_cast<size_t>(picked->parent)].name;
        }
        else
        {
            what = (picked->gas ? "Gas giant, " : "Planet, ") + Number(picked->orbit, 2) + " AU from the star";
        }
        Title(picked->name, what);
        // Its picture, when there is one on file
        if (station)
        {
            if (const CampaignState::Contract* contract = ContractAt(system.id.Packed(), picked->index, 0))
            {
                Section("CONTRACT");
                Wrapped(kAmberText, "%s", m_contractRules.Wanted(contract->kind).c_str());
                Row("Pays", PayText(*contract), true);
                Row("Status", contract->status == CampaignState::Contract::Status::Accepted ? "Accepted" : "Offered", true);
            }
            if (const std::string read = RegionRead(picked->regions.front()); !read.empty())
            {
                Section("SCAN");
                Wrapped(kDimText, "%s", read.c_str());
            }
            if (RegionIsPort(*picked, 0))
            {
                Wrapped(kDimText, "The ship docks here.");
                if (const std::string runs = OperatorOf(picked->regions.front()); !runs.empty())
                {
                    Row("Run by", runs, true);
                }
            }
            else
            {
                Row("Hazard class", std::to_string(RegionRisk(system, picked->index, 0)), true);
            }
        }
        else if (m_photoReady && bgfx::isValid(m_photoTexture))
        {
            const float wide = ImGui::GetContentRegionAvail().x;
            const float side = std::min(wide, 210.0f);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (wide - side) * 0.5f);
            ImGui::Image(static_cast<ImTextureID>(ImGuiLayer::TextureId(m_photoTexture)), {side, side});
            Wrapped(kDimText, "%s", (m_campaign.Known(system.id.Packed(), picked->index) & CampaignState::kKnownVisited) != 0 ? "Picture on file: taken by the crew." : "Picture on file: from the records.");
        }
        else if (!picked->gas)
        {
            Wrapped(kDimText, "No picture on file.");
        }
        if (!station)
        {
            Section("SURVEY");
            const BiomeDef* biome = m_universeData.Biome(picked->biome);
            Row("Type", biome != nullptr ? biome->name : picked->biome, true);
            if (!picked->gas)
            {
                const AtmosphereDef* air = m_universeData.Atmosphere(picked->atmosphere);
                Row("Atmosphere", air != nullptr ? air->name : picked->atmosphere, true);
                Row("Temperature", std::to_string(static_cast<int>(std::round(picked->temperature))) + " C", true);
                const WeatherDef* weather = m_universeData.Weather(picked->weather);
                // No air, no weather
                Row("Weather", picked->air <= 0.015f ? std::string("None") : weather != nullptr ? weather->name : picked->weather, true);
                const CivilizationDef* civ = m_universeData.Civilization(picked->civilization);
                if (civ != nullptr && civ->id != "none")
                {
                    Row("Settlement", civ->name, true);
                }
                // What can be taken out of its ground (Resources)
                std::vector<std::pair<float, std::string>> found;
                for (const ResourceDef& def : m_resourceRules.All())
                {
                    if (const auto it = def.biomes.find(picked->biome); it != def.biomes.end() && it->second > 0.0f)
                    {
                        found.push_back({it->second, def.name});
                    }
                }
                std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                std::string resources;
                for (size_t i = 0; i < found.size() && i < 3; ++i)
                {
                    resources += (i > 0 ? ", " : "") + found[i].second;
                }
                if (!resources.empty() && picked->Landable())
                {
                    Row("Resources", resources, true);
                }
            }
            std::string traits;
            for (const std::string& id : picked->specials)
            {
                const SpecialDef* special = m_universeData.Special(id);
                traits += (traits.empty() ? "" : ", ") + (special != nullptr ? special->name : id);
            }
            if (!traits.empty())
            {
                Row("Notable", traits, true);
            }
        }

        const bool here = ours && !m_campaign.travel.underway && picked->index == m_campaign.body;
        const bool heading = ours && m_campaign.travel.underway && m_campaign.travel.target == picked->index;
        if (ours && !here)
        {
            const float distance = glm::length(system.Position(picked->index, m_campaign.clock) - Travel::ShipPosition(m_campaign, system));
            Section("FROM THE SHIP");
            Row("Distance", Number(distance, 2) + " AU");
            Row("Flight", About(Travel::Seconds(distance * 1.15f, ShipDrive())));
        }

        // Places to go down
        if (!station && (picked->Landable() || !picked->regions.empty()))
        {
            const int areas = static_cast<int>(picked->regions.size());
            Section("LANDING AREAS");
            Wrapped(areas > 0 ? ImVec4(0.85f, 0.88f, 0.9f, 1.0f) : kDimText, "%s",
                    areas > 0 ? (std::to_string(areas) + (areas == 1 ? " area" : " areas")).c_str() : "None.");
        }

        ImGui::Dummy({0.0f, 6.0f});
        if (!station && ImGui::Button(picked->Landable() ? "View the surface" : "View it closer", {-1.0f, 34.0f}))
        {
            ShowMapBody(picked->index);
            ImGui::End();
            return;
        }
        if (!ours)
        {
            Wrapped(kDimText, "The ship is not in this system.");
            if (!(m_campaign.travel.interstellar && m_campaign.travel.toSystem == m_mapSystem))
            {
                const float reach = Travel::CrossingRange(DriveTier());
                const float lightYears = glm::length(system.galaxy - Travel::GalaxyPosition(m_campaign, m_universe));
                const bool canCross = reach > 0.0f && lightYears <= reach;
                // Straight to this world
                const bool plotted = m_campaign.plan.set && m_campaign.plan.toSystem && m_campaign.plan.system == m_mapSystem &&
                                     m_campaign.plan.body == picked->index;
                if (plotted)
                {
                    Wrapped(kGoText, "Course plotted, across the stars and on to here. Set out from the helm in the cockpit.");
                }
                ImGui::BeginDisabled(!aboard || m_cine.Active() || !canCross || plotted);
                if (ImGui::Button(plotted ? "Plotted" : "Plot course straight here", {-1.0f, 32.0f}))
                {
                    AskSystemCourse(m_mapSystem);
                    AskCampaign(CampaignAction::PlotOnward, picked->index, 0);
                }
                ImGui::EndDisabled();
                if (reach <= 0.0f)
                {
                    Wrapped(kDimText, "Crossing between the stars needs an upgraded drive.");
                }
                else if (!canCross)
                {
                    Wrapped(kDimText, "Beyond the drive's reach of %d light years.", static_cast<int>(reach));
                }
            }
        }
        else if (here)
        {
            const float toOver = Travel::SecondsToOver(m_campaign);
            const std::string moving = "In orbit, going round to be over where the shuttle goes down: " +
                                       std::to_string(static_cast<int>(std::ceil(toOver))) + " s.";
            Wrapped(kAmberText, "%s", station && m_shipReady && toOver <= 0.0f ? "Alongside. The shuttle is ready in the hangar to go across."
                                      : station                       ? "Coming alongside."
                                      : ShipLanded()                  ? "The ship is landed here. Pick a place on the surface to take the shuttle down."
                                      : m_shipReady && toOver > 0.0f ? moving.c_str()
                                      : m_shipReady                   ? "In orbit, over where the shuttle goes down. The shuttle is ready in the hangar."
                                                                      : "In orbit.");
        }
        else if (heading)
        {
            Wrapped(kAmberText, "On course.");
        }
        else
        {
            const bool plotted = m_campaign.plan.set && !m_campaign.plan.toSystem && m_campaign.plan.body == picked->index;
            if (plotted)
            {
                Wrapped(kGoText, "Course plotted. Set out from the helm in the cockpit.");
            }
            ImGui::BeginDisabled(!aboard || m_cine.Active() || plotted || m_campaign.travel.interstellar);
            if (ImGui::Button(plotted ? "Plotted" : "Plot course", {-1.0f, 32.0f}))
            {
                // To the planet, nowhere on it yet
                AskCampaign(CampaignAction::PlotCourse, picked->index, station ? 0 : -1);
                PlayNamed("UI/confirm", m_renderEye, 0.6f, 1.0f, false);
            }
            ImGui::EndDisabled();
            if (!aboard)
            {
                Wrapped(kDimText, "Courses are set aboard the ship.");
            }
        }
    }
    ImGui::End();
}

void PredationGame::DrawMapBodyPanels(const StarSystem& system)
{
    const Body* body = system.Find(m_mapSelected);
    if (body == nullptr)
    {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const bool ours = m_mapSystem == m_campaign.system && !m_campaign.travel.interstellar;
    const bool aboard = m_map == MapChoice::Ship;
    const bool here = ours && !m_campaign.travel.underway && m_campaign.body == body->index;
    const bool heading = ours && m_campaign.travel.underway && m_campaign.travel.target == body->index;
    const glm::vec3 sun = SunOverBody(system, *body);

    const auto localTime = [&](const LandingRegion& region) { return LocalTime(sun, region); };

    // Down the left
    Column(false);
    if (ImGui::Begin("##mapareas", nullptr, kPanel))
    {
        Title(body->name, body->kind == BodyKind::Moon ? "Moon of " + system.bodies[static_cast<size_t>(body->parent)].name : system.name);
        Section("LANDING AREAS");
        int known = 0;
        int hidden = 0;
        for (int i = 0; i < static_cast<int>(body->regions.size()); ++i)
        {
            if (!RegionKnown(*body, i))
            {
                ++hidden;
                continue;
            }
            ++known;
            const LandingRegion& region = body->regions[static_cast<size_t>(i)];
            ImGui::PushID(i);
            const ImVec2 corner = ImGui::GetCursorScreenPos();
            const float line = ImGui::GetTextLineHeight();
            const char* work = ContractAt(system.id.Packed(), body->index, i) != nullptr ? "CONTRACT" : LeadAt(system.id.Packed(), body->index, i) != nullptr ? "FINDING" : nullptr;
            if (ImGui::Selectable("##area", i == m_mapRegion, ImGuiSelectableFlags_None, {0.0f, line * (work != nullptr ? 3.0f : 2.0f) + 2.0f}))
            {
                m_mapRegion = i;
                m_mapView.FaceFrom(AreaOnGlobe(region) + glm::vec3(0.0f, 0.2f, 0.0f));
            }
            if (ImGui::IsItemHovered())
            {
                m_mapHoverRegion = i;
            }
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const bool day = glm::dot(AreaOnGlobe(region), sun) > 0.0f;
            const bool chosen = (here || heading) && m_campaign.travel.region == i;
            {
                const RegionKindDef* mark = m_universeData.RegionKind(region.kind);
                const ImU32 colour = chosen ? kGo : day ? kText : kNight;
                const ImVec2 middle{corner.x + 10.0f, corner.y + line + 1.0f};
                if (RegionIsPort(*body, i))
                {
                    Diamond(draw, middle, 6.0f, colour, true);
                }
                else
                {
                    CategoryMark(draw, middle, mark != nullptr ? mark->category : std::string(), 6.5f, colour);
                }
            }
            draw->AddText({corner.x + 26.0f, corner.y}, i == m_mapRegion ? kAmber : kText, region.designation.c_str());
            const RegionKindDef* kind = m_universeData.RegionKind(region.kind);
            const std::string under = (kind != nullptr ? kind->name : region.kind) + "   " + (day ? "day " : "night ") + localTime(region);
            draw->AddText({corner.x + 26.0f, corner.y + line + 1.0f}, kDim, under.c_str());
            // Work there, under it
            if (work != nullptr)
            {
                draw->AddText({corner.x + 26.0f, corner.y + line * 2.0f + 2.0f}, kAmber, work);
            }
            ImGui::PopID();
        }
        if (!body->Landable() && known == 0)
        {
            Wrapped(kDimText, "%s", body->gas ? "A gas giant: nothing to land on." : "Nothing to land on.");
        }
        else if (known == 0)
        {
            ImGui::TextWrapped("The scan finds nothing here worth going down to.");
        }
        if (hidden > 0 && known > 0)
        {
            ImGui::Spacing();
            Wrapped(kDimText, "There may be more. Better sensors find more from orbit.");
        }
        ImGui::Spacing();
        if (ImGui::Button("Back to the system", {-1.0f, 0.0f}))
        {
            ShowMapSystem(m_mapSystem, body->index);
        }
    }
    ImGui::End();

    // Down the right
    if (m_mapRegion < 0 || m_mapRegion >= static_cast<int>(body->regions.size()) || !RegionKnown(*body, m_mapRegion))
    {
        return;
    }
    const LandingRegion& region = body->regions[static_cast<size_t>(m_mapRegion)];
    Column(true);
    if (ImGui::Begin("##maparea", nullptr, kPanel | ImGuiWindowFlags_AlwaysAutoResize))
    {
        const RegionKindDef* kind = m_universeData.RegionKind(region.kind);
        Title(region.designation, kind != nullptr ? kind->name : region.kind);
        // Work there
        if (const CampaignState::Contract* contract = ContractAt(system.id.Packed(), body->index, m_mapRegion))
        {
            Section("CONTRACT");
            Wrapped(kAmberText, "%s", m_contractRules.Wanted(contract->kind).c_str());
            Row("Pays", PayText(*contract), true);
            Row("Status", contract->status == CampaignState::Contract::Status::Accepted ? "Accepted" : "Offered", true);
        }
        // What its ground holds, of what has been studied
        if (!RegionIsPort(*body, m_mapRegion))
        {
            Section("DEPOSITS");
            const std::vector<std::string> found = StudiedFoundOn(body->biome);
            std::string list;
            for (const std::string& name : found)
            {
                list += (list.empty() ? "" : ", ") + name;
            }
            Wrapped(found.empty() ? kDimText : kGoText, "%s",
                    found.empty() ? (m_campaign.studied.empty() ? "No samples analyzed."
                                                                : "No known deposits.")
                                  : list.c_str());
        }
        // What the orbit scan makes of it
        if (const std::string read = RegionRead(region); !read.empty())
        {
            Section("SCAN");
            Wrapped(kDimText, "%s", read.c_str());
        }
        // The Company's hazard class for it
        if (!RegionIsPort(*body, m_mapRegion))
        {
            Row("Hazard class", std::to_string(RegionRisk(system, body->index, m_mapRegion)), true);
        }
        Section("THE AREA");
        Row("Location", LatLonText(region.latLon));
        const bool day = glm::dot(AreaOnGlobe(region), sun) > 0.0f;
        Row("Local time", localTime(region) + (day ? "   daylight" : "   night"));
        const WeatherDef* weather = m_universeData.Weather(body->weather);
        Row("Weather", body->air <= 0.015f ? std::string("None") : weather != nullptr ? weather->name : body->weather, true);
        Row("Temperature", std::to_string(static_cast<int>(std::round(RegionTemperature(*body, region)))) + " C",
            true);
        ImGui::Dummy({0.0f, 6.0f});
        const bool chosen = (here || heading) && m_campaign.travel.region == m_mapRegion;
        const bool port = RegionIsPort(*body, m_mapRegion);
        if (port)
        {
            Wrapped(kDimText, "An outpost: the ship itself lands here.");
            if (const std::string runs = OperatorOf(region); !runs.empty())
            {
                Row("Run by", runs, true);
            }
        }
        if (!ours)
        {
            Wrapped(kDimText, "The ship is not in this system. Cross to it first.");
        }
        else if (chosen && port)
        {
            const float toOver = Travel::SecondsToOver(m_campaign);
            const std::string moving = "The ship sets down here once it is over it: " + std::to_string(static_cast<int>(std::ceil(toOver))) + " s.";
            Wrapped(kGoText, "%s", ShipLanded()                     ? "The ship is landed here."
                                   : here && toOver > 0.0f          ? moving.c_str()
                                                                    : "The ship lands here when it arrives.");
        }
        else if (chosen)
        {
            const float toOver = Travel::SecondsToOver(m_campaign);
            const std::string moving = "The shuttle goes down here, once the ship is over it: " + std::to_string(static_cast<int>(std::ceil(toOver))) + " s.";
            Wrapped(kGoText, "%s", !here                         ? "The shuttle goes down here when the ship arrives."
                                   : m_shipReady && toOver > 0.0f ? moving.c_str()
                                   : m_shipReady                 ? "The shuttle goes down here. It is ready in the hangar."
                                                                 : "The shuttle goes down here.");
        }
        else
        {
            ImGui::BeginDisabled(!aboard || m_cine.Active() || !RegionLandable(*body, m_mapRegion) || m_campaign.travel.interstellar);
            const bool plotted = m_campaign.plan.set && !m_campaign.plan.toSystem && m_campaign.plan.body == body->index && m_campaign.plan.region == m_mapRegion;
            // In orbit, or on the way, straight there
            const bool direct = (here || heading) && !ShipLanded();
            const char* go = port ? (direct ? "Land the ship here" : plotted ? "Plotted" : "Plot course to land here")
                                  : (direct ? "Go down here" : plotted ? "Plotted" : "Plot course to go down here");
            if (ImGui::Button(go, {-1.0f, 32.0f}) && !plotted)
            {
                AskCampaign(direct ? CampaignAction::SetCourse : CampaignAction::PlotCourse, body->index, m_mapRegion);
                PlayNamed("UI/confirm", m_renderEye, 0.6f, 1.0f, false);
            }
            if (plotted)
            {
                Wrapped(kGoText, "Course plotted. Set out from the helm in the cockpit.");
            }
            ImGui::EndDisabled();
            // Going down from the pad
            if (!port && here && ShipLanded())
            {
                Wrapped(kDimText, "The ship lifts off to orbit first. The shuttle goes down from there.");
            }
            if (!aboard)
            {
                Wrapped(kDimText, "Courses are set aboard the ship.");
            }
        }
    }
    ImGui::End();
}

} // namespace pred
