#pragma once

#include "Engine/Render/TextureLibrary.h"

#include <glm/common.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace pred
{
struct Rgb
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

// Five by seven letters, a row a byte, the high five bits the columns
inline const std::array<uint8_t, 7>* Glyph(char c)
{
    static const std::array<std::array<uint8_t, 7>, 49> kFont = {{
        {0x70, 0x88, 0x98, 0xA8, 0xC8, 0x88, 0x70},
        {0x20, 0x60, 0x20, 0x20, 0x20, 0x20, 0x70},
        {0x70, 0x88, 0x08, 0x10, 0x20, 0x40, 0xF8},
        {0xF8, 0x10, 0x20, 0x10, 0x08, 0x88, 0x70},
        {0x10, 0x30, 0x50, 0x90, 0xF8, 0x10, 0x10},
        {0xF8, 0x80, 0xF0, 0x08, 0x08, 0x88, 0x70},
        {0x30, 0x40, 0x80, 0xF0, 0x88, 0x88, 0x70},
        {0xF8, 0x08, 0x10, 0x20, 0x40, 0x40, 0x40},
        {0x70, 0x88, 0x88, 0x70, 0x88, 0x88, 0x70},
        {0x70, 0x88, 0x88, 0x78, 0x08, 0x10, 0x60},
        {0x70, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x88},
        {0xF0, 0x88, 0x88, 0xF0, 0x88, 0x88, 0xF0},
        {0x70, 0x88, 0x80, 0x80, 0x80, 0x88, 0x70},
        {0xE0, 0x90, 0x88, 0x88, 0x88, 0x90, 0xE0},
        {0xF8, 0x80, 0x80, 0xF0, 0x80, 0x80, 0xF8},
        {0xF8, 0x80, 0x80, 0xF0, 0x80, 0x80, 0x80},
        {0x70, 0x88, 0x80, 0xB8, 0x88, 0x88, 0x78},
        {0x88, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x88},
        {0x70, 0x20, 0x20, 0x20, 0x20, 0x20, 0x70},
        {0x38, 0x10, 0x10, 0x10, 0x10, 0x90, 0x60},
        {0x88, 0x90, 0xA0, 0xC0, 0xA0, 0x90, 0x88},
        {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0xF8},
        {0x88, 0xD8, 0xA8, 0xA8, 0x88, 0x88, 0x88},
        {0x88, 0x88, 0xC8, 0xA8, 0x98, 0x88, 0x88},
        {0x70, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70},
        {0xF0, 0x88, 0x88, 0xF0, 0x80, 0x80, 0x80},
        {0x70, 0x88, 0x88, 0x88, 0xA8, 0x90, 0x68},
        {0xF0, 0x88, 0x88, 0xF0, 0xA0, 0x90, 0x88},
        {0x78, 0x80, 0x80, 0x70, 0x08, 0x08, 0xF0},
        {0xF8, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20},
        {0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70},
        {0x88, 0x88, 0x88, 0x88, 0x88, 0x50, 0x20},
        {0x88, 0x88, 0x88, 0xA8, 0xA8, 0xA8, 0x50},
        {0x88, 0x88, 0x50, 0x20, 0x50, 0x88, 0x88},
        {0x88, 0x88, 0x50, 0x20, 0x20, 0x20, 0x20},
        {0xF8, 0x08, 0x10, 0x20, 0x40, 0x80, 0xF8},
        {0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x60},
        {0x00, 0x00, 0x00, 0xF8, 0x00, 0x00, 0x00},
        {0x00, 0x60, 0x60, 0x00, 0x60, 0x60, 0x00},
        {0x00, 0x00, 0x00, 0x00, 0x60, 0x20, 0x40},
        {0x08, 0x08, 0x10, 0x20, 0x40, 0x80, 0x80},
        {0xC8, 0xC8, 0x10, 0x20, 0x40, 0x98, 0x98},
        {0x00, 0x20, 0x20, 0xF8, 0x20, 0x20, 0x00},
        {0x20, 0x20, 0x40, 0x00, 0x00, 0x00, 0x00},
        {0x10, 0x20, 0x40, 0x40, 0x40, 0x20, 0x10},
        {0x40, 0x20, 0x10, 0x10, 0x10, 0x20, 0x40},
        {0x00, 0x60, 0x60, 0x00, 0x60, 0x20, 0x40},
        {0x70, 0x88, 0x08, 0x10, 0x20, 0x00, 0x20},
        {0x40, 0x20, 0x10, 0x08, 0x10, 0x20, 0x40},
    }};
    if (c >= '0' && c <= '9')
    {
        return &kFont[static_cast<size_t>(c - '0')];
    }
    if (c >= 'A' && c <= 'Z')
    {
        return &kFont[static_cast<size_t>(10 + c - 'A')];
    }
    if (c == '.')
    {
        return &kFont[36];
    }
    if (c == '-')
    {
        return &kFont[37];
    }
    if (c == ':')
    {
        return &kFont[38];
    }
    if (c == ',')
    {
        return &kFont[39];
    }
    if (c == '/')
    {
        return &kFont[40];
    }
    if (c == '%')
    {
        return &kFont[41];
    }
    if (c == '+')
    {
        return &kFont[42];
    }
    if (c == '\'')
    {
        return &kFont[43];
    }
    if (c == '(')
    {
        return &kFont[44];
    }
    if (c == ')')
    {
        return &kFont[45];
    }
    if (c == ';')
    {
        return &kFont[46];
    }
    if (c == '?')
    {
        return &kFont[47];
    }
    if (c == '>')
    {
        return &kFont[48];
    }
    return nullptr;
}

// A screen's picture, drawn in by hand
struct ScreenCanvas
{
    ImageData image;
    int width = 0;
    int height = 0;

    ScreenCanvas(int w, int h) : width(w), height(h)
    {
        image.width = w;
        image.height = h;
        image.pixels.assign(static_cast<size_t>(w * h * 4), 255);
    }
    void Clear(Rgb colour)
    {
        Row(0, 0, width, colour);
        const size_t row = static_cast<size_t>(width) * 4;
        for (int y = 1; y < height; ++y)
        {
            std::memcpy(image.pixels.data() + static_cast<size_t>(y) * row, image.pixels.data(), row);
        }
    }
    // A run of one row in one colour
    void Row(int y, int x0, int x1, Rgb colour)
    {
        const std::array<uint8_t, 4> pixel{colour.r, colour.g, colour.b, 255};
        uint8_t* at = &image.pixels[static_cast<size_t>((y * width + x0) * 4)];
        for (int x = x0; x < x1; ++x, at += 4)
        {
            std::memcpy(at, pixel.data(), 4);
        }
    }
    void Put(int x, int y, Rgb colour)
    {
        if (x < 0 || y < 0 || x >= width || y >= height)
        {
            return;
        }
        uint8_t* p = &image.pixels[static_cast<size_t>((y * width + x) * 4)];
        p[0] = colour.r;
        p[1] = colour.g;
        p[2] = colour.b;
    }
    void Fill(float x0, float y0, float x1, float y1, Rgb colour)
    {
        const int ax = static_cast<int>(std::floor(std::min(x0, x1)));
        const int bx = static_cast<int>(std::ceil(std::max(x0, x1)));
        const int ay = static_cast<int>(std::floor(std::min(y0, y1)));
        const int by = static_cast<int>(std::ceil(std::max(y0, y1)));
        const int left = std::max(ax, 0);
        const int right = std::min(bx, width);
        for (int y = std::max(ay, 0); left < right && y < std::min(by, height); ++y)
        {
            Row(y, left, right, colour);
        }
    }
    void Line(float x0, float y0, float x1, float y1, Rgb colour, int thick = 1)
    {
        const float length = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
        const int steps = std::max(1, static_cast<int>(length));
        for (int i = 0; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const int x = static_cast<int>(x0 + (x1 - x0) * t);
            const int y = static_cast<int>(y0 + (y1 - y0) * t);
            for (int dy = 0; dy < thick; ++dy)
            {
                for (int dx = 0; dx < thick; ++dx)
                {
                    Put(x + dx - thick / 2, y + dy - thick / 2, colour);
                }
            }
        }
    }
    // Four corners in order round, filled, as wide on each row as they reach
    void FillQuad(const glm::vec2& a, const glm::vec2& b, const glm::vec2& c, const glm::vec2& d, Rgb colour)
    {
        const std::array<glm::vec2, 4> corners{a, b, c, d};
        const float low = std::min({a.y, b.y, c.y, d.y});
        const float high = std::max({a.y, b.y, c.y, d.y});
        for (int y = std::max(static_cast<int>(std::floor(low)), 0); y <= std::min(static_cast<int>(std::ceil(high)), height - 1); ++y)
        {
            const float row = std::clamp(static_cast<float>(y) + 0.5f, low, high);
            float from = 1.0e6f;
            float to = -1.0e6f;
            for (size_t i = 0; i < 4; ++i)
            {
                const glm::vec2& p = corners[i];
                const glm::vec2& q = corners[(i + 1) % 4];
                if (row < std::min(p.y, q.y) || row > std::max(p.y, q.y))
                {
                    continue;
                }
                const bool level = std::abs(q.y - p.y) < 1.0e-4f;
                const float x = level ? p.x : p.x + (q.x - p.x) * (row - p.y) / (q.y - p.y);
                from = std::min({from, x, level ? q.x : x});
                to = std::max({to, x, level ? q.x : x});
            }
            const int left = std::clamp(static_cast<int>(std::lround(from)), 0, width);
            const int right = std::clamp(static_cast<int>(std::lround(to)), 0, width);
            if (left < right)
            {
                Row(y, left, right, colour);
            }
        }
    }
    void Box(float x0, float y0, float x1, float y1, Rgb colour)
    {
        Line(x0, y0, x1, y0, colour);
        Line(x1, y0, x1, y1, colour);
        Line(x1, y1, x0, y1, colour);
        Line(x0, y1, x0, y0, colour);
    }
    void Dot(float cx, float cy, float radius, Rgb colour)
    {
        for (int y = static_cast<int>(cy - radius); y <= static_cast<int>(cy + radius); ++y)
        {
            for (int x = static_cast<int>(cx - radius); x <= static_cast<int>(cx + radius); ++x)
            {
                if ((static_cast<float>(x) - cx) * (static_cast<float>(x) - cx) + (static_cast<float>(y) - cy) * (static_cast<float>(y) - cy) <= radius * radius)
                {
                    Put(x, y, colour);
                }
            }
        }
    }
    void Arc(float cx, float cy, float radius, float from, float to, Rgb colour)
    {
        const int steps = std::max(8, static_cast<int>(radius * (to - from)));
        for (int i = 0; i <= steps; ++i)
        {
            const float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
            Put(static_cast<int>(cx + std::sin(a) * radius), static_cast<int>(cy - std::cos(a) * radius), colour);
        }
    }
    void Text(int x, int y, const char* text, Rgb colour, int scale = 2)
    {
        for (const char* c = text; *c != '\0'; ++c, x += 6 * scale)
        {
            const std::array<uint8_t, 7>* glyph = Glyph(*c);
            if (glyph == nullptr)
            {
                continue;
            }
            for (int row = 0; row < 7; ++row)
            {
                for (int column = 0; column < 5; ++column)
                {
                    if (((*glyph)[static_cast<size_t>(row)] >> (7 - column)) & 1u)
                    {
                        Fill(static_cast<float>(x + column * scale), static_cast<float>(y + row * scale), static_cast<float>(x + (column + 1) * scale),
                             static_cast<float>(y + (row + 1) * scale), colour);
                    }
                }
            }
        }
    }
    int TextWidth(const char* text, int scale = 2) const { return static_cast<int>(std::strlen(text)) * 6 * scale - scale; }
    // Laid over what is there, `alpha` of it
    void Mix(int x, int y, Rgb colour, float alpha)
    {
        if (x < 0 || y < 0 || x >= width || y >= height || alpha <= 0.0f)
        {
            return;
        }
        uint8_t* p = &image.pixels[static_cast<size_t>((y * width + x) * 4)];
        const int share = static_cast<int>(std::min(alpha, 1.0f) * 256.0f);
        p[0] = static_cast<uint8_t>(p[0] + ((colour.r - p[0]) * share >> 8));
        p[1] = static_cast<uint8_t>(p[1] + ((colour.g - p[1]) * share >> 8));
        p[2] = static_cast<uint8_t>(p[2] + ((colour.b - p[2]) * share >> 8));
    }
    // A smooth line, round at its ends
    void Stroke(const glm::vec2& a, const glm::vec2& b, float wide, Rgb colour, float alpha = 1.0f)
    {
        const float half = wide * 0.5f;
        const glm::vec2 lo = glm::min(a, b) - glm::vec2(half + 1.0f);
        const glm::vec2 hi = glm::max(a, b) + glm::vec2(half + 1.0f);
        const glm::vec2 along = b - a;
        const float squared = std::max(along.x * along.x + along.y * along.y, 1.0e-6f);
        const float length = std::sqrt(squared);
        for (int y = std::max(static_cast<int>(lo.y), 0); y <= std::min(static_cast<int>(hi.y), height - 1); ++y)
        {
            // Only as much of the row as is near it
            int from = std::max(static_cast<int>(lo.x), 0);
            int to = std::min(static_cast<int>(hi.x), width - 1);
            if (std::abs(along.y) > 0.01f)
            {
                const float middle = a.x + along.x * (static_cast<float>(y) + 0.5f - a.y) / along.y;
                const float reach = (half + 1.5f) * length / std::abs(along.y) + 1.0f;
                from = std::max(from, static_cast<int>(std::max(middle - reach, -1.0e6f)));
                to = std::min(to, static_cast<int>(std::min(middle + reach, 1.0e6f)) + 1);
            }
            for (int x = from; x <= to; ++x)
            {
                const glm::vec2 p{static_cast<float>(x) + 0.5f - a.x, static_cast<float>(y) + 0.5f - a.y};
                const float t = std::clamp((p.x * along.x + p.y * along.y) / squared, 0.0f, 1.0f);
                const float dx = p.x - along.x * t;
                const float dy = p.y - along.y * t;
                Mix(x, y, colour, std::clamp(half + 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f) * alpha);
            }
        }
    }
    // A smooth disc, and one fading out from its middle
    void Disc(const glm::vec2& c, float radius, Rgb colour, float alpha = 1.0f, bool fading = false)
    {
        for (int y = std::max(static_cast<int>(c.y - radius - 1.0f), 0); y <= std::min(static_cast<int>(c.y + radius + 1.0f), height - 1); ++y)
        {
            for (int x = std::max(static_cast<int>(c.x - radius - 1.0f), 0); x <= std::min(static_cast<int>(c.x + radius + 1.0f), width - 1); ++x)
            {
                const float dx = static_cast<float>(x) + 0.5f - c.x;
                const float dy = static_cast<float>(y) + 0.5f - c.y;
                const float off = std::sqrt(dx * dx + dy * dy);
                const float in = fading ? std::clamp(1.0f - off / radius, 0.0f, 1.0f) : std::clamp(radius + 0.5f - off, 0.0f, 1.0f);
                Mix(x, y, colour, (fading ? in * in : in) * alpha);
            }
        }
    }
    // A smooth arc, its angles from straight up, clockwise
    void Ring(const glm::vec2& c, float radius, float wide, Rgb colour, float alpha = 1.0f, float from = -3.1415927f, float to = 3.1415927f)
    {
        const int steps = std::max(static_cast<int>(radius * (to - from) / 5.0f), 6);
        glm::vec2 last{c.x + std::sin(from) * radius, c.y - std::cos(from) * radius};
        for (int i = 1; i <= steps; ++i)
        {
            const float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
            const glm::vec2 next{c.x + std::sin(a) * radius, c.y - std::cos(a) * radius};
            Stroke(last, next, wide, colour, alpha);
            last = next;
        }
    }
    // Scan lines, for the look of an old tube, and the picture falling off a little towards its edges
    void Lines()
    {
        const float bandX = std::max(static_cast<float>(width) * 0.035f, 3.0f);
        const float bandY = std::max(static_cast<float>(height) * 0.05f, 3.0f);
        const int side = std::min(static_cast<int>(bandX) + 1, width / 2);
        const auto share = [](float line, float edge) { return static_cast<uint32_t>(line * (0.6f + 0.4f * edge * (2.0f - edge)) * 256.0f); };
        const auto shade = [](uint8_t* p, uint32_t scale)
        {
            p[0] = static_cast<uint8_t>(p[0] * scale >> 8);
            p[1] = static_cast<uint8_t>(p[1] * scale >> 8);
            p[2] = static_cast<uint8_t>(p[2] * scale >> 8);
        };
        for (int y = 0; y < height; ++y)
        {
            const float line = y % 3 == 0 ? 0.7f : 1.0f;
            const float edgeY = std::min(static_cast<float>(std::min(y, height - 1 - y)) / bandY, 1.0f);
            uint8_t* row = &image.pixels[static_cast<size_t>(y * width * 4)];
            for (int x = 0; x < side; ++x)
            {
                const uint32_t scale = share(line, std::min(static_cast<float>(x) / bandX, edgeY));
                shade(row + x * 4, scale);
                shade(row + (width - 1 - x) * 4, scale);
            }
            if (const uint32_t scale = share(line, edgeY); scale < 256)
            {
                for (int x = side; x < width - side; ++x)
                {
                    shade(row + x * 4, scale);
                }
            }
        }
    }
};

} // namespace pred
