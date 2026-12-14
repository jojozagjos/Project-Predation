// What the suit shows its wearer, thrown up on the inside of the visor (you, 2026-12-13: the suit's display to look better): how they are
// and how the suit is, low on the left, following the glass as it curves up round the cheek; the belt along the bottom; the weapon's
// rounds low on the right. It moves with the helmet, which lags a little behind the head.
//
// Only what is worth a look is there: health always, and each of the rest while it is not as it should be, coming and going softly. No
// numbers on them: how much is left is a thing to glance at.

#include "Game/PredationGame.h"
#include "Game/PredationGameShared.h"

#include <imgui.h>

#include <glm/common.hpp>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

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

// Everything on it sized to the window it is in.
float HudScale()
{
    return std::clamp(ImGui::GetMainViewport()->Size.y / 960.0f, 0.85f, 2.2f);
}

// The little drawings beside the gauges, each in a box `r` either way of its middle.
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
    // (In pixels: the helmet's shift, which what is shown on its glass goes with.)
    const ImVec2 size = ImGui::GetMainViewport()->Size;
    return {m_visorShift.x * size.x * 0.5f, -m_visorShift.y * size.y * 0.5f};
}

void PredationGame::DrawCondition()
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float s = HudScale();
    const glm::vec2 drift = VisorDrift();
    const float dt = std::min(m_lastFrameSeconds, 0.1f);
    const PlayerState& state = m_player.State();
    const auto found = m_suits.find(LocalPlayerId());
    const SuitState suit = found != m_suits.end() ? found->second : SuitState{};
    const bool leaking = suit.breach > 0.04f && !m_suitOutside.breathable && !m_suitOutside.sheltered;
    const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(m_time * 6.5));

    const float wide = 176.0f * s;
    const ImVec2 origin{viewport->Pos.x + 74.0f * s + drift.x, viewport->Pos.y + viewport->Size.y - 40.0f * s + drift.y};
    // A point of the display: so far along a row and so far up, on the glass's curve -- up towards the left, the higher rows more.
    const auto on = [&](float along, float up)
    {
        const float back = 1.0f - along / wide;
        return ImVec2{origin.x + along + up * 0.1f * (1.0f - back), origin.y - up - back * back * (13.0f * s + up * 0.1f)};
    };
    float up = 0.0f;
    // One gauge: its drawing, then how full it is in short strokes. What it has just lost stays a moment, paler, and runs down after it.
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

    // The hairline under it all, with the glass's curve.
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
    // The torch's cell, while it is on and whenever it is getting low.
    gauge(m_hudGauges[2], Icon::Lamp, m_torchOn || m_torchCharge < 0.5f, m_torchCharge, 5.0f, 20, level(m_torchCharge, 0.3f, 0.12f, {0.98f, 0.92f, 0.68f}),
          m_torchCharge < 0.12f, nullptr);
    // The suit's: its air, torn or short; how far the cold or the heat has got into it; the radiation it has let through.
    gauge(m_hudGauges[3], Icon::Air, suit.air < 0.999f || leaking, suit.air, 5.0f, 20, level(suit.air, 0.4f, 0.2f, {0.6f, 0.9f, 0.96f}), leaking || suit.air < 0.2f,
          leaking ? "LEAK" : nullptr);
    const float strain = std::abs(suit.warmth);
    const bool cold = suit.warmth < 0.0f;
    gauge(m_hudGauges[4], cold ? Icon::Cold : Icon::Heat, strain > 0.3f, strain, 5.0f, 20,
          strain > 0.8f ? kRed : strain > 0.6f ? kAmber : cold ? glm::vec3(0.6f, 0.78f, 1.0f) : glm::vec3(1.0f, 0.78f, 0.5f), strain > 0.8f, cold ? "COLD" : "HEAT");
    gauge(m_hudGauges[5], Icon::Dose, suit.dose > 0.1f, suit.dose, 5.0f, 20, suit.dose > 0.6f ? kRed : suit.dose > 0.35f ? kAmber : glm::vec3(0.85f, 0.92f, 0.5f),
          suit.dose > 0.6f, "DOSE");
}

void PredationGame::DrawBelt()
{
    // The belt: a place for each slot along the bottom, following the glass's lower edge, the one in hand picked out and lifted.
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float s = HudScale();
    const glm::vec2 drift = VisorDrift();
    const int count = m_inventory.SlotCount();
    const float size = 46.0f * s;
    const float gap = 7.0f * s;
    const float wide = static_cast<float>(count) * size + static_cast<float>(count - 1) * gap;
    const float left = viewport->Pos.x + (viewport->Size.x - wide) * 0.5f + drift.x;
    const float bottom = viewport->Pos.y + viewport->Size.y - 20.0f * s + drift.y;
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
        // Two of its corners cut, as a plate's.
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

void PredationGame::DrawRounds(const WeaponDefinition& weapon)
{
    // What is in the weapon, large, and what is left for it; a stroke for each round under them while there are few enough to count.
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float s = HudScale();
    const glm::vec2 drift = VisorDrift();
    ImFont* font = ImGui::GetFont();
    const float right = viewport->Pos.x + viewport->Size.x - 62.0f * s + drift.x;
    const float bottom = viewport->Pos.y + viewport->Size.y - 48.0f * s + drift.y;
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
    // The magazine, a stroke a round (or a share of it each, where it holds more than there is room for), filled from the right.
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
