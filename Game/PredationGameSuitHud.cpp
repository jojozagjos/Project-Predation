// What the suit shows its wearer, thrown up on the inside of the visor

#include "Game/OverlayLayer.h"
#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include <imgui.h>

#include <glm/common.hpp>

#include <algorithm>
#include <utility>
#include <bit>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pred
{
namespace
{
constexpr glm::vec3 kInk{0.8f, 0.9f, 0.92f};
constexpr glm::vec3 kAmber{1.0f, 0.7f, 0.28f};
constexpr glm::vec3 kRed{1.0f, 0.34f, 0.26f};

ImU32 Colour(const glm::vec3& c, float alpha)
{
    const glm::vec3 b = glm::clamp(c, 0.0f, 1.0f) * 255.0f;
    return IM_COL32(static_cast<int>(b.r), static_cast<int>(b.g), static_cast<int>(b.b), static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
}

// Everything on it sized to the window it is in
float HudScale()
{
    return std::clamp(ImGui::GetMainViewport()->Size.y / 960.0f, 0.85f, 2.2f);
}

// The little drawings beside the gauges, each in a box `r` either way of its middle
enum class Icon
{
    Health,
    Stamina,
    Lamp,
    Air,
    Cold,
    Heat,
    Dose,
};

void DrawIcon(ImDrawList* draw, Icon icon, ImVec2 c, float r, ImU32 colour)
{
    const float line = std::max(r * 0.2f, 1.2f);
    switch (icon)
    {
    case Icon::Health:
        draw->AddRectFilled({c.x - r * 0.24f, c.y - r * 0.85f}, {c.x + r * 0.24f, c.y + r * 0.85f}, colour);
        draw->AddRectFilled({c.x - r * 0.85f, c.y - r * 0.24f}, {c.x - r * 0.24f, c.y + r * 0.24f}, colour);
        draw->AddRectFilled({c.x + r * 0.24f, c.y - r * 0.24f}, {c.x + r * 0.85f, c.y + r * 0.24f}, colour);
        break;
    case Icon::Stamina:
        for (const float x : {-0.75f, 0.05f})
        {
            const ImVec2 points[3] = {{c.x + x * r, c.y - r * 0.65f}, {c.x + (x + 0.65f) * r, c.y}, {c.x + x * r, c.y + r * 0.65f}};
            draw->AddPolyline(points, 3, colour, 0, line * 1.3f);
        }
        break;
    case Icon::Lamp:
    {
        const ImVec2 head[4] = {{c.x - r * 0.8f, c.y - r * 0.28f}, {c.x - r * 0.15f, c.y - r * 0.55f}, {c.x - r * 0.15f, c.y + r * 0.55f}, {c.x - r * 0.8f, c.y + r * 0.28f}};
        draw->AddConvexPolyFilled(head, 4, colour);
        for (const float a : {-0.5f, 0.0f, 0.5f})
        {
            draw->AddLine({c.x + r * 0.15f, c.y + a * r * 0.75f}, {c.x + r * 0.9f, c.y + a * r * 1.5f}, colour, line);
        }
        break;
    }
    case Icon::Air:
        draw->AddCircle({c.x - r * 0.25f, c.y - r * 0.1f}, r * 0.55f, colour, 0, line * 1.2f);
        draw->AddText(ImGui::GetFont(), r * 1.25f, {c.x + r * 0.32f, c.y - r * 0.15f}, colour, "2");
        break;
    case Icon::Cold:
        for (int i = 0; i < 3; ++i)
        {
            const float a = 1.0471976f * static_cast<float>(i) + 0.5235988f;
            const ImVec2 d{std::cos(a) * r * 0.85f, std::sin(a) * r * 0.85f};
            draw->AddLine({c.x - d.x, c.y - d.y}, {c.x + d.x, c.y + d.y}, colour, line);
        }
        break;
    case Icon::Heat:
        draw->AddLine({c.x, c.y - r * 0.8f}, {c.x, c.y + r * 0.2f}, colour, line * 1.6f);
        draw->AddCircleFilled({c.x, c.y + r * 0.45f}, r * 0.4f, colour);
        for (const float y : {-0.65f, -0.25f})
        {
            draw->AddLine({c.x + r * 0.35f, c.y + y * r}, {c.x + r * 0.7f, c.y + y * r}, colour, line);
        }
        break;
    case Icon::Dose:
        for (int i = 0; i < 3; ++i)
        {
            const float a = 2.0943951f * static_cast<float>(i) - 1.5707963f;
            draw->PathLineTo({c.x + std::cos(a - 0.5f) * r * 0.3f, c.y + std::sin(a - 0.5f) * r * 0.3f});
            draw->PathArcTo(c, r * 0.9f, a - 0.5f, a + 0.5f, 8);
            draw->PathLineTo({c.x + std::cos(a + 0.5f) * r * 0.3f, c.y + std::sin(a + 0.5f) * r * 0.3f});
            draw->PathFillConvex(colour);
        }
        draw->AddCircleFilled(c, r * 0.18f, colour);
        break;
    }
}

} // namespace

glm::vec2 PredationGame::VisorDrift() const
{
    const ImVec2 size = ImGui::GetMainViewport()->Size;
    return {m_visorShift.x * size.x * 0.5f, -m_visorShift.y * size.y * 0.5f};
}

void PredationGame::DrawCondition()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float s = HudScale();
    const Drifting drifting(draw, VisorDrift());
    const float dt = std::min(m_lastFrameSeconds, 0.1f);
    const PlayerState& state = m_player.State();
    const auto found = m_suits.find(LocalPlayerId());
    const SuitState suit = found != m_suits.end() ? found->second : SuitState{};
    const bool leaking = suit.breach > 0.04f && !m_suitOutside.breathable && !m_suitOutside.sheltered;
    const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(m_time * 6.5));

    const float wide = 176.0f * s;
    const ImVec2 origin{viewport->Pos.x + 74.0f * s, viewport->Pos.y + viewport->Size.y - 40.0f * s};
    // A point of the display
    const auto on = [&](float along, float up)
    {
        const float back = 1.0f - along / wide;
        return ImVec2{origin.x + along + up * 0.1f * (1.0f - back), origin.y - up - back * back * (13.0f * s + up * 0.1f)};
    };
    float up = 0.0f;
    // One gauge: its drawing, then how full it is in short strokes
    const auto gauge = [&](HudGauge& shown, Icon icon, bool wanted, float value, float thick, int strokes, const glm::vec3& colour, bool warn, const char* words)
    {
        value = std::clamp(value, 0.0f, 1.0f);
        shown.there += ((wanted ? 1.0f : 0.0f) - shown.there) * (1.0f - std::exp(-(wanted ? 12.0f : 4.0f) * dt));
        shown.value += (value - shown.value) * (1.0f - std::exp(-16.0f * dt));
        shown.was = value >= shown.was ? shown.value : std::max(shown.was - dt * (shown.was - value > 0.02f ? 0.45f : 0.1f), shown.value);
        if (shown.there < 0.01f)
        {
            return;
        }
        const float alpha = shown.there;
        const float bright = warn ? 0.55f + 0.45f * pulse : 1.0f;
        const float h = thick * s;
        const float middle = up + h * 0.5f;
        const ImVec2 at = on(-19.0f * s, middle);
        DrawIcon(draw, icon, {at.x + 1.0f, at.y + 1.5f}, 8.0f * s, IM_COL32(0, 0, 0, static_cast<int>(120 * alpha)));
        DrawIcon(draw, icon, at, 8.0f * s, Colour(colour, 0.92f * alpha * bright));
        const float each = wide / static_cast<float>(strokes);
        const float gap = std::max(each * 0.2f, 1.5f);
        const float lean = h * 0.38f;
        for (int i = 0; i < strokes; ++i)
        {
            const float from = each * static_cast<float>(i);
            const float to = from + each - gap;
            const auto part = [&](float a, float b, ImU32 fill)
            {
                const ImVec2 corners[4] = {on(a, up), on(a + lean, up + h), on(b + lean, up + h), on(b, up)};
                draw->AddConvexPolyFilled(corners, 4, fill);
            };
            part(from - 1.0f, to + 1.0f, IM_COL32(4, 8, 10, static_cast<int>(105 * alpha)));
            part(from, to, Colour(colour, 0.13f * alpha));
            const float start = static_cast<float>(i) / static_cast<float>(strokes);
            const auto share = [&](float fill) { return std::clamp((fill - start) * static_cast<float>(strokes), 0.0f, 1.0f); };
            const float lost = share(shown.was);
            const float kept = share(shown.value);
            if (lost > kept + 0.01f)
            {
                part(from + (to - from) * kept, from + (to - from) * lost, Colour(glm::mix(kRed, glm::vec3(1.0f), 0.35f), 0.6f * alpha));
            }
            if (kept > 0.01f)
            {
                part(from, from + (to - from) * kept, Colour(colour, 0.9f * alpha * bright));
            }
        }
        if (words != nullptr)
        {
            const ImVec2 w = on(wide + 10.0f * s, middle);
            const float size = 12.5f * s;
            draw->AddText(ImGui::GetFont(), size, {w.x + 1.0f, w.y - size * 0.5f + 1.0f}, IM_COL32(0, 0, 0, static_cast<int>(170 * alpha)), words);
            draw->AddText(ImGui::GetFont(), size, {w.x, w.y - size * 0.5f}, Colour(colour, alpha * bright), words);
        }
        up += (h + 10.0f * s) * alpha;
    };

    // The hairline under it all, with the glass's curve
    {
        constexpr int kSteps = 20;
        ImVec2 line[kSteps + 1];
        for (int i = 0; i <= kSteps; ++i)
        {
            line[i] = on((wide + 34.0f * s) * static_cast<float>(i) / kSteps - 30.0f * s, -7.0f * s);
        }
        draw->AddPolyline(line, kSteps + 1, Colour(kInk, 0.22f), 0, 1.0f);
    }

    const auto level = [](float value, float low, float bad, const glm::vec3& good) { return value > low ? good : value > bad ? kAmber : kRed; };
    const float health = state.health / 100.0f;
    gauge(m_hudGauges[0], Icon::Health, true, health, 9.0f, 10, level(health, 0.5f, 0.25f, kInk), health <= 0.25f, nullptr);
    gauge(m_hudGauges[1], Icon::Stamina, state.stamina < 0.999f, state.stamina, 5.0f, 20,
          state.winded ? kAmber : glm::vec3(0.55f, 0.8f, 0.95f), state.winded, nullptr);
    // The torch's cell, while it is on or not full
    gauge(m_hudGauges[2], Icon::Lamp, m_torchOn || m_torchCharge < 0.995f, m_torchCharge, 5.0f, 20, level(m_torchCharge, 0.3f, 0.12f, {0.98f, 0.92f, 0.68f}),
          m_torchCharge < 0.12f, nullptr);
    // The suit's
    gauge(m_hudGauges[3], Icon::Air, suit.air < 0.999f || leaking, suit.air, 5.0f, 20, level(suit.air, 0.4f, 0.2f, {0.6f, 0.9f, 0.96f}), leaking || suit.air < 0.2f,
          leaking ? "LEAK" : nullptr);
    const float strain = std::abs(suit.warmth);
    const bool cold = suit.warmth < 0.0f;
    gauge(m_hudGauges[4], cold ? Icon::Cold : Icon::Heat, strain > 0.3f, strain, 5.0f, 20,
          strain > 0.8f ? kRed : strain > 0.6f ? kAmber : cold ? glm::vec3(0.6f, 0.78f, 1.0f) : glm::vec3(1.0f, 0.78f, 0.5f), strain > 0.8f, cold ? "COLD" : "HEAT");
    gauge(m_hudGauges[5], Icon::Dose, suit.dose > 0.1f, suit.dose, 5.0f, 20, suit.dose > 0.6f ? kRed : suit.dose > 0.35f ? kAmber : glm::vec3(0.85f, 0.92f, 0.5f),
          suit.dose > 0.6f, "DOSE");
    m_gaugesUp = up;
}

void PredationGame::DrawReport()
{
    // What the mission came to: a line opens across the glass, the result is typed over it and the figures fill in under it
    constexpr float kRowFrom = 1.5f;
    constexpr float kRowEvery = 0.32f;
    const float t = m_missionOverFor;
    const float left = MissionSpec::kReportSeconds - t;
    if (t < 0.0f || left <= 0.0f)
    {
        return;
    }
    const auto ease = [](float x)
    {
        x = std::clamp(x, 0.0f, 1.0f);
        return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x);
    };
    const CampaignState::Debrief& debrief = m_campaign.debrief;
    const bool paidFor = m_campaignOpen && debrief.any;
    const Objectives::Template* kind = m_objectives.source;
    const bool done = m_mission.recovered;
    const int everybody = 1 + static_cast<int>(RemotePlayers().size());
    const int back = std::popcount(static_cast<unsigned>(m_mission.aboard));
    struct Row
    {
        std::string name;
        std::string value;
        int64_t counts = 0; // a sum, counted up to
        glm::vec3 colour = kInk;
        bool total = false;
    };
    std::vector<Row> rows;
    const auto figures = [](int64_t amount)
    {
        std::string text = std::to_string(std::abs(amount));
        for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3)
        {
            text.insert(static_cast<size_t>(at), ",");
        }
        return (amount < 0 ? "-" : "") + text;
    };
    rows.push_back({"CREW BACK ABOARD", std::to_string(back) + " OF " + std::to_string(everybody), 0, back < everybody ? kRed : kInk});
    if (m_downFor > 1.0f)
    {
        const int seconds = static_cast<int>(m_downFor);
        char time[16];
        std::snprintf(time, sizeof(time), "%02d:%02d", seconds / 60, seconds % 60);
        rows.push_back({"TIME ON SITE", time});
    }
    if (paidFor)
    {
        const int64_t total = debrief.paid + debrief.extra + debrief.kit - debrief.fee;
        for (const auto& [name, amount] : {std::pair<const char*, int64_t>{"CONTRACT", debrief.paid - debrief.bonus}, {"BONUS", debrief.bonus}, {"RECORDS DRIVE", debrief.extra},
                                           {"SURVEY MARKERS", debrief.kit}, {"CREW RECOVERY", -debrief.fee}})
        {
            if (amount != 0)
            {
                rows.push_back({name, "", amount, amount < 0 ? kRed : kInk});
            }
        }
        if (total != 0)
        {
            rows.push_back({"CREDITS", "", total, total < 0 ? kRed : kAmber, true});
        }
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float s = HudScale();
    const Drifting drifting(draw, VisorDrift());
    const float fade = std::clamp(left / 0.7f, 0.0f, 1.0f);
    const float half = 250.0f * s;
    const glm::vec2 middle{viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.27f};
    // Everything on it bends with the glass
    const auto bend = [&](float x) { const float off = x / half; return off * off * 9.0f * s; };
    const auto words = [&](const std::string& text, float x, float y, float size, const glm::vec3& colour, float alpha, float spread)
    {
        for (const char letter : text)
        {
            const char one[2] = {letter, '\0'};
            const float wide = font->CalcTextSizeA(size, FLT_MAX, 0.0f, one).x;
            // On whole pixels, so the letters don't shiver as the glass drifts
            const ImVec2 at{std::round(middle.x + x), std::round(middle.y + y + bend(x))};
            draw->AddText(font, size, {at.x + 1.5f, at.y + 1.5f}, IM_COL32(0, 0, 0, static_cast<int>(170.0f * alpha)), one);
            draw->AddText(font, size, at, Colour(colour, alpha), one);
            x += wide + spread;
        }
        return x;
    };
    const auto across = [&](const std::string& text, float size, float spread)
    {
        float wide = -spread;
        for (const char letter : text)
        {
            const char one[2] = {letter, '\0'};
            wide += font->CalcTextSizeA(size, FLT_MAX, 0.0f, one).x + spread;
        }
        return wide;
    };
    const auto line = [&](float from, float to, float y, const glm::vec3& colour, float alpha, float thick)
    {
        constexpr int kSteps = 24;
        ImVec2 points[kSteps + 1];
        for (int i = 0; i <= kSteps; ++i)
        {
            const float x = from + (to - from) * static_cast<float>(i) / kSteps;
            points[i] = {middle.x + x, middle.y + y + bend(x)};
        }
        draw->AddPolyline(points, kSteps + 1, Colour(colour, alpha), 0, thick);
    };

    const glm::vec3 tone = done ? glm::vec3(0.56f, 0.95f, 0.72f) : kRed;
    const float open = ease(t / 0.55f) * half * ease(left / 0.5f);
    // Its dark backing, so it reads over a bright room
    const float down = (38.0f + 25.0f * static_cast<float>(rows.size())) * s * ease((t - kRowFrom + 0.3f) / 0.5f);
    const ImU32 dark = IM_COL32(3, 7, 9, static_cast<int>(150.0f * fade));
    const ImU32 none = IM_COL32(3, 7, 9, 0);
    const float body = open * 0.94f;
    const float edges = open * 1.2f;
    const float top = middle.y - 54.0f * s;
    draw->AddRectFilledMultiColor({middle.x - edges, top}, {middle.x - body, middle.y + down}, none, dark, dark, none);
    draw->AddRectFilled({middle.x - body, top}, {middle.x + body, middle.y + down}, dark);
    draw->AddRectFilledMultiColor({middle.x + body, top}, {middle.x + edges, middle.y + down}, dark, none, none, dark);
    // Bright as it opens, then settling
    const float flare = 1.0f + 1.5f * std::exp(-t * 3.0f);
    line(-open, open, 0.0f, tone, fade * std::min(0.85f * flare, 1.0f), 2.0f * s);
    for (const float end : {-open, open})
    {
        line(end - 2.0f * s, end + 2.0f * s, 0.0f, tone, fade, 6.0f * s);
    }

    std::string title = kind == nullptr ? std::string(done ? "MISSION COMPLETE" : "MISSION FAILED") : done ? kind->done : kind->failed;
    std::transform(title.begin(), title.end(), title.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const float typed = (t - 0.4f) * 30.0f;
    if (typed > 0.0f)
    {
        const float size = 29.0f * s;
        const float from = -across(title, size, 3.0f * s) * 0.5f;
        const std::string shown = title.substr(0, static_cast<size_t>(std::min(typed, static_cast<float>(title.size()))));
        const float end = words(shown, from, -42.0f * s, size, glm::mix(tone, glm::vec3(1.0f), 0.7f * std::exp(-std::max(t - 1.2f, 0.0f) * 2.5f)), fade, 3.0f * s);
        if (shown.size() < title.size())
        {
            const ImVec2 at{middle.x + end, middle.y - 40.0f * s + bend(end)};
            draw->AddRectFilled(at, {at.x + 12.0f * s, at.y + 25.0f * s}, Colour(tone, 0.9f * fade));
        }
    }
    float y = 16.0f * s;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const Row& row = rows[i];
        const float since = t - kRowFrom - kRowEvery * static_cast<float>(i);
        if (since <= 0.0f)
        {
            break;
        }
        const float there = ease(since / 0.35f) * fade;
        const float size = (row.total ? 20.0f : 15.0f) * s;
        const float edge = half - 34.0f * s;
        if (row.total)
        {
            line(-edge, -edge + 2.0f * edge * ease(since / 0.4f), y + 1.0f * s, kAmber, 0.5f * fade, 1.0f);
            y += 10.0f * s;
        }
        // Slid into place from the left
        const float slide = (1.0f - ease(since / 0.35f)) * 24.0f * s;
        const float end = words(row.name, -edge - slide, y, size, row.total ? row.colour : kInk * 0.82f, there, 1.2f * s);
        const std::string value = row.counts == 0 ? row.value : figures(static_cast<int64_t>(std::llround(static_cast<double>(row.counts) * ease((since - 0.1f) / 0.9f))));
        const float start = edge - across(value, size, 1.2f * s);
        words(value, start, y, size, row.colour, there, 1.2f * s);
        line(end + 10.0f * s, end + 10.0f * s + std::max(start - end - 20.0f * s, 0.0f) * ease(since / 0.5f), y + size * 0.62f, kInk, 0.16f * fade, 1.0f);
        y += (row.total ? 30.0f : 25.0f) * s;
    }
    // A tick as each comes up
    const int lit = t < 0.05f ? 0 : 1 + std::clamp(static_cast<int>((t - kRowFrom) / kRowEvery) + (t > kRowFrom ? 1 : 0), 0, static_cast<int>(rows.size()));
    if (lit > m_reportLit)
    {
        const bool last = lit == 1 + static_cast<int>(rows.size());
        PlayNamed(last ? "UI/confirm" : "UI/hover", m_renderEye, last ? 0.4f : 0.3f, lit == 1 ? 0.7f : last ? 0.9f : 1.3f, false);
    }
    m_reportLit = lit;
}

void PredationGame::DrawBelt()
{
    // The belt: a place for each slot along the bottom
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float s = HudScale();
    const Drifting drifting(draw, VisorDrift());
    const int count = m_inventory.SlotCount();
    const float size = 46.0f * s;
    const float gap = 7.0f * s;
    const float wide = static_cast<float>(count) * size + static_cast<float>(count - 1) * gap;
    const float left = viewport->Pos.x + (viewport->Size.x - wide) * 0.5f;
    const float bottom = viewport->Pos.y + viewport->Size.y - 20.0f * s;
    const float half = std::max(wide * 0.5f, 1.0f);
    ImFont* font = ImGui::GetFont();
    for (int i = 0; i < count; ++i)
    {
        const Inventory::Slot& slot = m_inventory.At(i);
        const bool selected = i == m_inventory.SelectedSlot();
        const float x = left + static_cast<float>(i) * (size + gap);
        const float from = (x + size * 0.5f - (left + half)) / half;
        const float lift = from * from * 9.0f * s + (selected ? 4.0f * s : 0.0f);
        const ImVec2 min{x, bottom - size - lift};
        const ImVec2 max{x + size, bottom - lift};
        const bool empty = slot.IsEmpty();
        // Two of its corners cut, as a plate's
        const float cut = 7.0f * s;
        const ImVec2 outline[6] = {{min.x + cut, min.y}, {max.x, min.y}, {max.x, max.y - cut}, {max.x - cut, max.y}, {min.x, max.y}, {min.x, min.y + cut}};
        draw->AddConvexPolyFilled(outline, 6, IM_COL32(6, 10, 13, selected ? 150 : empty ? 62 : 108));
        draw->AddPolyline(outline, 6, Colour(selected ? kAmber : kInk, selected ? 0.9f : empty ? 0.16f : 0.34f), ImDrawFlags_Closed, selected ? 1.6f * s : 1.0f);
        if (selected)
        {
            draw->AddRectFilled({min.x + cut, max.y + 3.0f * s}, {max.x - cut, max.y + 5.0f * s}, Colour(kAmber, 0.9f));
        }
        if (!empty)
        {
            DrawItemIconAt(draw, slot.item, {min.x, min.y}, size, 1.0f);
            if (slot.count > 1)
            {
                const std::string text = std::to_string(slot.count);
                const float letters = 13.0f * s;
                const ImVec2 extent = font->CalcTextSizeA(letters, FLT_MAX, 0.0f, text.c_str());
                const ImVec2 at{max.x - 5.0f * s - extent.x, max.y - 3.0f * s - extent.y};
                draw->AddText(font, letters, {at.x + 1.0f, at.y + 1.0f}, IM_COL32(0, 0, 0, 200), text.c_str());
                draw->AddText(font, letters, at, Colour(kInk, 0.95f), text.c_str());
            }
        }
        const std::string number = std::to_string(i + 1);
        draw->AddText(font, 10.5f * s, {min.x + cut + 1.0f, min.y + 2.0f * s}, Colour(selected ? kAmber : kInk, selected ? 0.95f : empty ? 0.28f : 0.5f), number.c_str());
    }
}

float PredationGame::BeltTop() const
{
    const float s = HudScale();
    return ImGui::GetMainViewport()->Pos.y + ImGui::GetMainViewport()->Size.y - (20.0f + 46.0f + 12.0f) * s;
}

void PredationGame::DrawKeys()
{
    if (!cv_showKeys.Get() || m_screen != Screen::Playing || !m_player.State().alive || m_paused || m_settingsOpen || m_inventoryOpen || m_loadoutOpen || m_mapOpen ||
        LockerOpen() || DeviceOpen() || CinematicFilmed() || m_supportDrone.Active() || ScopeView() > 0.0f)
    {
        return;
    }
    const Input& input = m_app->GetInput();
    // A line of it: what can be done, and the keys for it in the same order
    struct Said
    {
        std::string does;
        std::string keys;
        bool apart = false; // the first of its group
    };
    std::vector<Said> lines;
    bool apart = false;
    const auto named = [&](const char* action)
    {
        const auto bound = input.Bindings().find(action);
        if (bound == input.Bindings().end() || bound->second.empty())
        {
            return std::string();
        }
        std::string name = Input::BindingName(bound->second.front());
        for (const auto& [from, to] : {std::pair{"Mouse1", "LMB"}, std::pair{"Mouse2", "RMB"}, std::pair{"Mouse3", "MMB"}, std::pair{"Left ", ""}, std::pair{"Right ", "R "}})
        {
            if (const size_t at = name.find(from); at == 0)
            {
                name = to + name.substr(std::string(from).size());
            }
        }
        return name;
    };
    const auto add = [&](std::initializer_list<std::pair<const char*, const char*>> actions)
    {
        Said said;
        for (const auto& [action, does] : actions)
        {
            const std::string name = named(action);
            if (name.empty())
            {
                continue;
            }
            said.does += (said.does.empty() ? "" : " / ") + std::string(does);
            said.keys += (said.keys.empty() ? "" : " / ") + name;
        }
        if (!said.keys.empty())
        {
            said.apart = std::exchange(apart, false);
            lines.push_back(std::move(said));
        }
    };
    const auto group = [&] { apart = !lines.empty(); };
    const PlayerState& state = m_player.State();
    if (m_mySeat >= 0)
    {
        add({{"jump", "Get up"}});
        add({{"interact", "Interact"}});
    }
    else
    {
        {
            // The four of them as one word where they are letters
            Said move{"Move", "", false};
            const std::string keys[] = {named("move_forward"), named("move_left"), named("move_back"), named("move_right")};
            const bool letters = std::all_of(std::begin(keys), std::end(keys), [](const std::string& key) { return key.size() == 1; });
            for (const std::string& key : keys)
            {
                move.keys += (letters || move.keys.empty() || key.empty() ? "" : " ") + key;
            }
            if (!move.keys.empty())
            {
                lines.push_back(std::move(move));
            }
        }
        if (state.swimming)
        {
            add({{"jump", "Up"}, {"crouch", "Down"}});
        }
        else
        {
            add({{"sprint", "Sprint"}, {"walk", "Walk"}});
            add({{"crouch", "Crouch"}, {"prone", "Prone"}});
            add({{"jump", "Jump"}});
            add({{"lean_left", "Lean left"}, {"lean_right", "right"}});
        }
        const WeaponDefinition* weapon = EquippedWeapon();
        const ItemDefinition* held = m_items.Get(m_heldItem);
        group();
        if (weapon != nullptr)
        {
            add({{"fire", "Fire"}, {"aim", "Aim"}});
            add({{"reload", "Reload"}});
        }
        else if (held != nullptr)
        {
            switch (held->use.kind)
            {
            case ItemUseKind::Heal: add({{"fire", "Use"}}); break;
            case ItemUseKind::Recharge: add({{"fire", "Change battery"}}); break;
            case ItemUseKind::Flare: add({{"fire", "Light"}}); break;
            case ItemUseKind::Tune: add({{"fire", "Channel"}}); break;
            default: break;
            }
        }
        if (weapon != nullptr || held != nullptr)
        {
            add({{"drop", "Drop"}});
        }
        group();
        add({{"interact", "Interact"}});
    }
    add({{"inventory", "Inventory"}});
    if (SuitWorn(LocalPlayerId()))
    {
        add({{"flashlight", "Torch"}});
    }
    if (m_sessionMode != SessionMode::Offline && cv_voiceEnabled.Get() && !cv_voiceOpenMic.Get())
    {
        add({{"voice", "Talk"}});
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float s = HudScale();
    const Drifting drifting(draw, VisorDrift());
    const float size = 10.0f * s;
    const float tall = 13.0f * s;
    const auto width = [&](const std::string& words) { return font->CalcTextSizeA(size, FLT_MAX, 0.0f, words.c_str()).x; };
    // Two columns, the keys and then what they do, over the gauges
    float widest = 0.0f;
    float high = 0.0f;
    for (const Said& said : lines)
    {
        widest = std::max(widest, width(said.keys));
        high += tall + (said.apart ? 6.0f * s : 0.0f);
    }
    const float keysAt = std::floor(viewport->Pos.x + 46.0f * s);
    float y = viewport->Pos.y + viewport->Size.y - 74.0f * s - m_gaugesUp - high;
    const auto text = [&](float x, const std::string& words, float strength)
    {
        draw->AddText(font, size, {x + 1.0f, y + 1.0f}, IM_COL32(0, 0, 0, 170), words.c_str());
        draw->AddText(font, size, {x, y}, Colour(kInk, strength), words.c_str());
    };
    for (const Said& said : lines)
    {
        y = std::floor(y + (said.apart ? 6.0f * s : 0.0f));
        text(keysAt, said.keys, 0.92f);
        text(std::floor(keysAt + 9.0f * s + widest), said.does, 0.5f);
        y += tall;
    }
}

void PredationGame::DrawRounds(const WeaponDefinition& weapon)
{
    // What is in the weapon, large, and what is left for it
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float s = HudScale();
    const Drifting drifting(draw, VisorDrift());
    ImFont* font = ImGui::GetFont();
    const float right = viewport->Pos.x + viewport->Size.x - 62.0f * s;
    const float bottom = viewport->Pos.y + viewport->Size.y - 48.0f * s;
    const auto text = [&](float size, const ImVec2& at, const glm::vec3& colour, float alpha, const std::string& words)
    {
        draw->AddText(font, size, {at.x + 1.0f, at.y + 1.5f}, IM_COL32(0, 0, 0, static_cast<int>(170 * alpha)), words.c_str());
        draw->AddText(font, size, at, Colour(colour, alpha), words.c_str());
    };
    const auto width = [&](float size, const std::string& words) { return font->CalcTextSizeA(size, FLT_MAX, 0.0f, words.c_str()).x; };
    const int holds = std::max(weapon.magazineSize, 1);
    const float full = std::clamp(static_cast<float>(m_weapon.rounds) / static_cast<float>(holds), 0.0f, 1.0f);
    const bool reloading = m_weapon.IsReloading();
    const glm::vec3 colour = reloading ? kAmber : m_weapon.rounds == 0 ? kRed : full <= 0.25f ? kAmber : kInk;
    const std::string reserve = "/ " + std::to_string(m_weapon.reserve);
    const std::string rounds = reloading ? "--" : std::to_string(m_weapon.rounds);
    const float large = 34.0f * s;
    const float small = 16.0f * s;
    const float reserveAt = right - width(small, reserve);
    text(small, {reserveAt, bottom - small - 17.0f * s}, kInk, 0.7f, reserve);
    text(large, {reserveAt - 8.0f * s - width(large, rounds), bottom - large - 13.0f * s}, colour, 0.96f, rounds);
    // The magazine, a stroke a round, filled from the right
    const float wide = 150.0f * s;
    const int strokes = std::min(holds, 30);
    const float each = wide / static_cast<float>(strokes);
    for (int i = 0; i < strokes; ++i)
    {
        const float x = right - each * static_cast<float>(i + 1);
        const float y = bottom - 9.0f * s;
        const bool there = !reloading && static_cast<float>(i) < full * static_cast<float>(strokes) - 0.01f;
        draw->AddRectFilled({x, y}, {x + each - std::max(each * 0.3f, 1.5f), y + 7.0f * s}, there ? Colour(colour, 0.85f) : Colour(kInk, 0.14f));
    }
    const std::string what = weapon.name + "  " + FireModeName(weapon.mode);
    const float tiny = 12.0f * s;
    text(tiny, {right - width(tiny, what), bottom + 3.0f * s}, kInk, 0.55f, what);
}

} // namespace pred
