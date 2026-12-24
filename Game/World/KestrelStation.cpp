#include "Game/World/KestrelStation.h"

#include "Game/World/Cargo.h"
#include "Game/World/Lettering.h"
#include "Game/World/PartBuilder.h"
#include "Game/World/ShipMap.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <cmath>

namespace pred
{
namespace KestrelStation
{
namespace
{
const glm::vec3 kHazard{0.80f, 0.62f, 0.12f};
} // namespace

void Supply(PartBuilder& b)
{
    // The ground supply the ship is plugged into while it stands here
    b.Box("bay_supply", {-12.6f, kSlabTop, 3.0f}, {-10.8f, kSlabTop + 1.1f, 4.6f}, kHazard * 0.85f, 0.6f, 0.3f);
}

void DrawLogo(ScreenCanvas& canvas, float x, float y, float width, float height, Rgb letters, Rgb bar)
{
    // Five squared letters, as the mark has them
    const float h = height;
    const float t = h * 0.17f;            // a stroke
    const float w = h * 0.86f;            // a letter's width
    const float gap = h * 0.16f;
    const float total = w * 3.0f + t + w * 1.25f + gap * 4.0f;
    const float scale = std::min(1.0f, width / total);
    const float hh = h * scale;
    const float tt = t * scale;
    const float ww = w * scale;
    const float gg = gap * scale;
    float cx = x + (width - (ww * 3.0f + tt + ww * 1.25f + gg * 4.0f)) * 0.5f;
    const float top = y + (height - hh) * 0.5f;
    const float bottom = top + hh;
    const float r = tt * 0.9f; // the corners' rounding
    const auto rounded = [&](float x0, float y0, float x1, float y1)
    {
        canvas.Fill(x0 + r, y0, x1 - r, y1, letters);
        canvas.Fill(x0, y0 + r, x1, y1 - r, letters);
        canvas.Dot(x0 + r, y0 + r, r, letters);
        canvas.Dot(x1 - r, y0 + r, r, letters);
        canvas.Dot(x0 + r, y1 - r, r, letters);
        canvas.Dot(x1 - r, y1 - r, r, letters);
    };
    // C: a rounded bar down the left, bars across the top and bottom
    rounded(cx, top, cx + tt * 1.6f, bottom);
    canvas.Fill(cx + tt, top, cx + ww, top + tt, letters);
    canvas.Fill(cx + tt, bottom - tt, cx + ww, bottom, letters);
    cx += ww + gg;
    canvas.Fill(cx, top, cx + tt, bottom, letters);
    cx += tt + gg;
    // R, twice: the stem, the bowl (top, right side, middle)
    for (int i = 0; i < 2; ++i)
    {
        const float mid = top + hh * 0.56f;
        canvas.Fill(cx, top, cx + tt, bottom, letters);
        canvas.Fill(cx, top, cx + ww - r, top + tt, letters);
        rounded(cx + ww - tt * 1.6f, top, cx + ww, mid);
        canvas.Fill(cx, mid - tt, cx + ww - r, mid, letters);
        canvas.FillQuad({cx + ww * 0.32f, mid - tt}, {cx + ww * 0.32f + tt * 1.3f, mid - tt}, {cx + ww + tt * 0.2f, bottom}, {cx + ww - tt * 1.1f, bottom},
                        letters);
        cx += ww + gg;
    }
    // A: two legs meeting at the top
    const float aw = ww * 1.25f;
    const glm::vec2 apex{cx + aw * 0.5f, top};
    canvas.FillQuad({apex.x - tt * 0.6f, apex.y}, {apex.x + tt * 0.6f, apex.y}, {cx + tt * 1.3f, bottom}, {cx, bottom}, letters);
    canvas.FillQuad({apex.x - tt * 0.6f, apex.y}, {apex.x + tt * 0.6f, apex.y}, {cx + aw, bottom}, {cx + aw - tt * 1.3f, bottom}, letters);
    const float barTop = top + hh * 0.72f;
    const float barBottom = top + hh * 0.86f;
    const auto inner = [&](float yy, bool left)
    {
        const float along = (yy - top) / hh;
        return left ? apex.x - (apex.x - cx - tt * 1.3f) * along + tt * 0.2f : apex.x + (cx + aw - tt * 1.3f - apex.x) * along - tt * 0.2f;
    };
    canvas.FillQuad({inner(barTop, true), barTop}, {inner(barTop, false), barTop}, {inner(barBottom, false), barBottom}, {inner(barBottom, true), barBottom},
                    bar);
}

void Draw(ScreenCanvas& canvas, const Sign& sign)
{
    const Rgb light{226, 228, 224};
    const Rgb orange{238, 116, 30};
    if (sign.style == Sign::Style::Logo)
    {
        canvas.Clear({22, 24, 26});
        canvas.Box(2.0f, 2.0f, static_cast<float>(canvas.width - 3), static_cast<float>(canvas.height - 3), {60, 62, 64});
        DrawLogo(canvas, canvas.width * 0.06f, canvas.height * 0.18f, canvas.width * 0.88f, canvas.height * 0.64f, light, orange);
        return;
    }
    const bool painted = sign.style == Sign::Style::Painted;
    const bool floor = sign.style == Sign::Style::Floor;
    // Painted on the floor
    canvas.Clear(painted ? Rgb{148, 146, 140} : floor ? Rgb{132, 132, 132} : Rgb{18, 20, 22});
    const Rgb ink = painted ? Rgb{34, 34, 34} : floor ? Rgb{236, 236, 226} : light;
    if (!painted && !floor)
    {
        canvas.Box(3.0f, 3.0f, static_cast<float>(canvas.width - 4), static_cast<float>(canvas.height - 4), {80, 78, 70});
        canvas.Fill(6.0f, static_cast<float>(canvas.height) - 12.0f, 46.0f, static_cast<float>(canvas.height) - 8.0f, orange);
    }
    // As big as fits
    const int lines = static_cast<int>(sign.lines.size());
    if (lines == 0)
    {
        return;
    }
    size_t longest = 1;
    for (const std::string& line : sign.lines)
    {
        longest = std::max(longest, line.size());
    }
    const float byWidth = static_cast<float>(canvas.width) * 0.86f / (static_cast<float>(longest) * 6.0f);
    const float byHeight = static_cast<float>(canvas.height) * 0.74f / (static_cast<float>(lines) * 9.0f);
    const float dot = std::min(byWidth, byHeight);
    float y = (static_cast<float>(canvas.height) - 9.0f * dot * static_cast<float>(lines)) * 0.5f + dot;
    for (const std::string& line : sign.lines)
    {
        Lettering::Paint(canvas, line, (static_cast<float>(canvas.width) - Lettering::Width(line, 7.0f * dot)) * 0.5f, y, 7.0f * dot, ink);
        y += 9.0f * dot;
    }
}

glm::vec3 Spawn(int player)
{
    // On the walkway beside the stair's foot, two by two, looking at the ship
    const float x = -11.0f - static_cast<float>((player / 2) % 4) * 1.2f;
    const float z = (kCrossFrom + kCrossTo) * 0.5f + (static_cast<float>(player % 2) - 0.5f) * 1.1f;
    return ShipMap::ToWorld({x, kSlabTop + 0.1f, z});
}

float SpawnYaw()
{
    // Facing +x, at the ship
    return 1.5707963f;
}

} // namespace KestrelStation

} // namespace pred
