#include "Game/World/Lettering.h"

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace pred
{
namespace Lettering
{
namespace
{
// Each glyph seven rows of five dots, the top row first, the leftmost dot the highest bit
struct Glyph
{
    char c;
    std::array<uint8_t, 7> rows;
};

constexpr Glyph kGlyphs[] = {
    {'A', {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'B', {0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110}},
    {'C', {0b01110, 0b10001, 0b10000, 0b10000, 0b10000, 0b10001, 0b01110}},
    {'D', {0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110}},
    {'E', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111}},
    {'F', {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'G', {0b01110, 0b10001, 0b10000, 0b10111, 0b10001, 0b10001, 0b01111}},
    {'H', {0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001}},
    {'I', {0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'J', {0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100}},
    {'K', {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001}},
    {'L', {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111}},
    {'M', {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001}},
    {'N', {0b10001, 0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001}},
    {'O', {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'P', {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000}},
    {'Q', {0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101}},
    {'R', {0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001}},
    {'S', {0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110}},
    {'T', {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'U', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110}},
    {'V', {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100}},
    {'W', {0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b10101, 0b01010}},
    {'X', {0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001}},
    {'Y', {0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'Z', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111}},
    {'0', {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}},
    {'1', {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}},
    {'2', {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111}},
    {'3', {0b11111, 0b00010, 0b00100, 0b00010, 0b00001, 0b10001, 0b01110}},
    {'4', {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}},
    {'5', {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}},
    {'6', {0b00110, 0b01000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110}},
    {'7', {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}},
    {'8', {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}},
    {'9', {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00010, 0b01100}},
    {'-', {0b00000, 0b00000, 0b00000, 0b11111, 0b00000, 0b00000, 0b00000}},
    {'.', {0b00000, 0b00000, 0b00000, 0b00000, 0b00000, 0b01100, 0b01100}},
    {'/', {0b00001, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b10000}},
    {'<', {0b00010, 0b00100, 0b01000, 0b10000, 0b01000, 0b00100, 0b00010}},
    {'>', {0b01000, 0b00100, 0b00010, 0b00001, 0b00010, 0b00100, 0b01000}},
    {'&', {0b01100, 0b10010, 0b10100, 0b01000, 0b10101, 0b10010, 0b01101}},
    // Up and down arrows (a lift's, going), for ^ and ~
    {'^', {0b00100, 0b01110, 0b10101, 0b00100, 0b00100, 0b00100, 0b00100}},
    {'~', {0b00100, 0b00100, 0b00100, 0b00100, 0b10101, 0b01110, 0b00100}},
};

const Glyph* Find(char c)
{
    const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const Glyph& glyph : kGlyphs)
    {
        if (glyph.c == upper)
        {
            return &glyph;
        }
    }
    return nullptr;
}

// On a display, five dots and one between letters
constexpr int kAdvance = 6;

// A letter by its strokes, one dot wide, in a box of five by seven, up from its foot
struct Stroke
{
    std::vector<glm::vec2> line;
    float round = 0.0f; // its corners
    bool closed = false;
};

const std::vector<Stroke>& StrokesOf(char c)
{
    static const std::vector<Stroke> kNone;
    static const Stroke kSpine{{{0.5f, 0.0f}, {0.5f, 7.0f}}};
    static const std::vector<std::pair<char, std::vector<Stroke>>> kLetters = {
        {'A', {{{{0.5f, 0.0f}, {2.2f, 7.0f}}}, {{{4.5f, 0.0f}, {2.8f, 7.0f}}}, {{{1.0f, 2.1f}, {4.0f, 2.1f}}}}},
        {'B', {kSpine, {{{0.5f, 6.5f}, {4.2f, 6.5f}, {4.2f, 3.7f}, {0.5f, 3.7f}}, 1.4f}, {{{0.5f, 3.7f}, {4.5f, 3.7f}, {4.5f, 0.5f}, {0.5f, 0.5f}}, 1.6f}}},
        {'C', {{{{4.5f, 5.0f}, {4.5f, 6.5f}, {0.5f, 6.5f}, {0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 2.0f}}, 1.9f}}},
        {'D', {kSpine, {{{0.5f, 6.5f}, {4.5f, 6.5f}, {4.5f, 0.5f}, {0.5f, 0.5f}}, 2.2f}}},
        {'E', {kSpine, {{{0.5f, 6.5f}, {4.6f, 6.5f}}}, {{{0.5f, 3.6f}, {4.1f, 3.6f}}}, {{{0.5f, 0.5f}, {4.6f, 0.5f}}}}},
        {'F', {kSpine, {{{0.5f, 6.5f}, {4.6f, 6.5f}}}, {{{0.5f, 3.5f}, {4.1f, 3.5f}}}}},
        {'G', {{{{4.5f, 5.0f}, {4.5f, 6.5f}, {0.5f, 6.5f}, {0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 3.3f}}, 1.9f}, {{{2.7f, 3.3f}, {5.0f, 3.3f}}}}},
        {'H', {kSpine, {{{4.5f, 0.0f}, {4.5f, 7.0f}}}, {{{0.5f, 3.6f}, {4.5f, 3.6f}}}}},
        {'I', {{{{2.5f, 0.0f}, {2.5f, 7.0f}}}}},
        {'J', {{{{4.0f, 7.0f}, {4.0f, 0.5f}, {0.6f, 0.5f}, {0.6f, 2.2f}}, 1.7f}}},
        {'K', {kSpine, {{{4.4f, 7.0f}, {0.7f, 2.6f}}}, {{{1.9f, 4.1f}, {4.5f, 0.0f}}}}},
        {'L', {kSpine, {{{0.5f, 0.5f}, {4.6f, 0.5f}}}}},
        {'M', {kSpine, {{{4.5f, 0.0f}, {4.5f, 7.0f}}}, {{{0.6f, 7.0f}, {2.4f, 2.6f}}}, {{{4.4f, 7.0f}, {2.6f, 2.6f}}}}},
        {'N', {kSpine, {{{4.5f, 0.0f}, {4.5f, 7.0f}}}, {{{0.6f, 7.0f}, {4.4f, 0.0f}}}}},
        {'O', {{{{0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 6.5f}, {0.5f, 6.5f}}, 1.95f, true}}},
        {'P', {kSpine, {{{0.5f, 6.5f}, {4.5f, 6.5f}, {4.5f, 3.0f}, {0.5f, 3.0f}}, 1.7f}}},
        {'Q', {{{{0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 6.5f}, {0.5f, 6.5f}}, 1.95f, true}, {{{2.8f, 2.2f}, {4.8f, 0.0f}}}}},
        {'R', {kSpine, {{{0.5f, 6.5f}, {4.5f, 6.5f}, {4.5f, 3.1f}, {0.5f, 3.1f}}, 1.65f}, {{{2.6f, 3.1f}, {4.5f, 0.0f}}}}},
        {'S', {{{{4.4f, 5.2f}, {4.4f, 6.5f}, {0.5f, 6.5f}, {0.5f, 3.6f}, {4.5f, 3.6f}, {4.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 1.8f}}, 1.5f}}},
        {'T', {{{{0.1f, 6.5f}, {4.9f, 6.5f}}}, {{{2.5f, 0.0f}, {2.5f, 6.5f}}}}},
        {'U', {{{{0.5f, 7.0f}, {0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 7.0f}}, 1.95f}}},
        {'V', {{{{0.5f, 7.0f}, {2.2f, 0.0f}}}, {{{4.5f, 7.0f}, {2.8f, 0.0f}}}}},
        {'W', {{{{0.4f, 7.0f}, {1.3f, 0.0f}}}, {{{2.4f, 5.4f}, {1.5f, 0.0f}}}, {{{2.6f, 5.4f}, {3.5f, 0.0f}}}, {{{4.6f, 7.0f}, {3.7f, 0.0f}}}}},
        {'X', {{{{0.5f, 7.0f}, {4.5f, 0.0f}}}, {{{4.5f, 7.0f}, {0.5f, 0.0f}}}}},
        {'Y', {{{{0.5f, 7.0f}, {2.5f, 3.2f}}}, {{{4.5f, 7.0f}, {2.5f, 3.2f}}}, {{{2.5f, 0.0f}, {2.5f, 3.6f}}}}},
        {'Z', {{{{0.4f, 6.5f}, {4.6f, 6.5f}}}, {{{4.0f, 6.4f}, {1.0f, 0.6f}}}, {{{0.4f, 0.5f}, {4.6f, 0.5f}}}}},
        {'0', {{{{0.7f, 0.5f}, {4.3f, 0.5f}, {4.3f, 6.5f}, {0.7f, 6.5f}}, 1.75f, true}}},
        {'1', {{{{2.9f, 0.0f}, {2.9f, 7.0f}}}, {{{2.9f, 6.4f}, {1.1f, 5.0f}}}}},
        {'2', {{{{0.7f, 5.1f}, {0.7f, 6.5f}, {4.3f, 6.5f}, {4.3f, 4.2f}, {1.1f, 0.7f}}, 1.7f}, {{{0.5f, 0.5f}, {4.6f, 0.5f}}}}},
        {'3', {{{{0.7f, 5.3f}, {0.7f, 6.5f}, {4.2f, 6.5f}, {4.2f, 3.7f}, {1.8f, 3.7f}}, 1.4f}, {{{1.8f, 3.7f}, {4.5f, 3.7f}, {4.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 1.8f}}, 1.5f}}},
        {'4', {{{{3.6f, 0.0f}, {3.6f, 7.0f}}}, {{{3.3f, 7.0f}, {0.7f, 2.0f}}}, {{{0.2f, 1.9f}, {4.9f, 1.9f}}}}},
        {'5', {{{{0.4f, 6.5f}, {4.3f, 6.5f}}}, {{{0.9f, 6.9f}, {0.9f, 3.6f}}}, {{{0.6f, 4.1f}, {4.5f, 4.1f}, {4.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 1.8f}}, 1.7f}}},
        {'6', {{{{0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 4.1f}, {0.5f, 4.1f}}, 1.7f, true}, {{{4.2f, 5.3f}, {4.2f, 6.5f}, {0.5f, 6.5f}, {0.5f, 2.2f}}, 1.8f}}},
        {'7', {{{{0.4f, 6.5f}, {4.6f, 6.5f}}}, {{{4.1f, 6.4f}, {1.8f, 0.0f}}}}},
        {'8', {{{{0.7f, 3.7f}, {4.3f, 3.7f}, {4.3f, 6.5f}, {0.7f, 6.5f}}, 1.35f, true}, {{{0.5f, 0.5f}, {4.5f, 0.5f}, {4.5f, 3.7f}, {0.5f, 3.7f}}, 1.55f, true}}},
        {'9', {{{{0.5f, 2.9f}, {4.5f, 2.9f}, {4.5f, 6.5f}, {0.5f, 6.5f}}, 1.7f, true}, {{{0.8f, 1.7f}, {0.8f, 0.5f}, {4.5f, 0.5f}, {4.5f, 4.8f}}, 1.8f}}},
        {'-', {{{{0.9f, 3.5f}, {4.1f, 3.5f}}}}},
        {'+', {{{{0.6f, 3.5f}, {4.4f, 3.5f}}}, {{{2.5f, 1.6f}, {2.5f, 5.4f}}}}},
        {'.', {{{{2.5f, 0.0f}, {2.5f, 1.1f}}}}},
        {',', {{{{2.7f, 1.1f}, {2.1f, -0.9f}}}}},
        {':', {{{{2.5f, 0.6f}, {2.5f, 1.7f}}}, {{{2.5f, 4.2f}, {2.5f, 5.3f}}}}},
        {'\'', {{{{2.5f, 5.0f}, {2.5f, 7.0f}}}}},
        {'/', {{{{0.6f, 0.0f}, {4.4f, 7.0f}}}}},
        {'<', {{{{4.2f, 6.2f}, {1.2f, 3.5f}, {4.2f, 0.8f}}}}},
        {'>', {{{{0.8f, 6.2f}, {3.8f, 3.5f}, {0.8f, 0.8f}}}}},
        {'&', {{{{4.7f, 0.2f}, {1.1f, 4.7f}, {1.1f, 6.5f}, {3.5f, 6.5f}, {3.5f, 4.6f}, {0.5f, 2.9f}, {0.5f, 0.5f}, {3.4f, 0.5f}, {4.6f, 3.2f}}, 1.1f}}},
        {'^', {{{{2.5f, 0.0f}, {2.5f, 6.2f}}}, {{{0.4f, 4.2f}, {2.5f, 6.5f}, {4.6f, 4.2f}}}}},
        {'~', {{{{2.5f, 0.8f}, {2.5f, 7.0f}}}, {{{0.4f, 2.8f}, {2.5f, 0.5f}, {4.6f, 2.8f}}}}},
    };
    const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& [letter, strokes] : kLetters)
    {
        if (letter == upper)
        {
            return strokes;
        }
    }
    return kNone;
}

// The stroke's line with its corners rounded
std::vector<glm::vec2> Rounded(const Stroke& stroke)
{
    const std::vector<glm::vec2>& line = stroke.line;
    const size_t count = line.size();
    if (stroke.round <= 0.0f)
    {
        return line;
    }
    std::vector<glm::vec2> out;
    for (size_t i = 0; i < count; ++i)
    {
        if (!stroke.closed && (i == 0 || i + 1 == count))
        {
            if (out.empty() || glm::distance(out.back(), line[i]) > 0.01f)
            {
                out.push_back(line[i]);
            }
            continue;
        }
        const size_t before = (i + count - 1) % count;
        const size_t after = (i + 1) % count;
        // Half of what lies between two corners, or up to where it ends
        const auto room = [&](size_t other) { return glm::distance(line[i], line[other]) * (!stroke.closed && (other == 0 || other + 1 == count) ? 1.0f : 0.5f); };
        const float r = std::min({stroke.round, room(before), room(after)});
        const glm::vec2 a = line[i] + glm::normalize(line[before] - line[i]) * r;
        const glm::vec2 d = line[i] + glm::normalize(line[after] - line[i]) * r;
        const glm::vec2 b = a + (line[i] - a) * 0.5523f;
        const glm::vec2 c = d + (line[i] - d) * 0.5523f;
        constexpr int kSteps = 6;
        for (int k = 0; k <= kSteps; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(kSteps);
            const float u = 1.0f - t;
            const glm::vec2 p = a * (u * u * u) + b * (3.0f * u * u * t) + c * (3.0f * u * t * t) + d * (t * t * t);
            if (out.empty() || glm::distance(out.back(), p) > 0.01f)
            {
                out.push_back(p);
            }
        }
    }
    if (stroke.closed && glm::distance(out.front(), out.back()) < 0.01f)
    {
        out.pop_back();
    }
    return out;
}

// What the letter covers, four corners at a time, anticlockwise
std::vector<std::array<glm::vec2, 4>> Pieces(char letter)
{
    constexpr float kHalf = 0.5f;
    std::vector<std::array<glm::vec2, 4>> pieces;
    for (const Stroke& stroke : StrokesOf(letter))
    {
        const std::vector<glm::vec2> line = Rounded(stroke);
        const size_t count = line.size();
        std::vector<std::pair<glm::vec2, glm::vec2>> sides;
        for (size_t i = 0; i < count; ++i)
        {
            const bool first = !stroke.closed && i == 0;
            const bool last = !stroke.closed && i + 1 == count;
            const glm::vec2 in = first ? glm::vec2(0.0f) : glm::normalize(line[i] - line[(i + count - 1) % count]);
            const glm::vec2 on = last ? glm::vec2(0.0f) : glm::normalize(line[(i + 1) % count] - line[i]);
            const glm::vec2 way = glm::normalize(in + on);
            glm::vec2 across{-way.y, way.x};
            if (!first && !last)
            {
                across /= std::max(glm::dot(across, glm::vec2(-on.y, on.x)), 0.4f);
            }
            else if (std::abs(way.y) > 0.5f && (line[i].y <= 0.001f || line[i].y >= 6.999f))
            {
                // Cut off level at the letter's head and foot
                across = glm::vec2(way.y > 0.0f ? -1.0f : 1.0f, 0.0f) / std::abs(way.y);
            }
            sides.emplace_back(line[i] + across * kHalf, line[i] - across * kHalf);
        }
        for (size_t i = 0; i + (stroke.closed ? 0 : 1) < count; ++i)
        {
            const auto& [leftFrom, rightFrom] = sides[i];
            const auto& [leftTo, rightTo] = sides[(i + 1) % count];
            pieces.push_back({rightFrom, rightTo, leftTo, leftFrom});
        }
    }
    // Wider than the rest
    if (const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(letter))); upper == 'M' || upper == 'W')
    {
        for (std::array<glm::vec2, 4>& piece : pieces)
        {
            for (glm::vec2& p : piece)
            {
                p.x = 2.5f + (p.x - 2.5f) * 1.15f;
            }
        }
    }
    return pieces;
}

// Where each letter's box starts along the line, in dots, by how wide it is itself; and how long the whole line is
struct Line
{
    std::vector<float> starts;
    float length = 0.0f;
};
Line Set(const std::string& text)
{
    static const std::array<std::pair<float, float>, 128> kReach = []
    {
        std::array<std::pair<float, float>, 128> reach{};
        for (size_t c = 0; c < reach.size(); ++c)
        {
            float low = 1.0e6f;
            float high = -1.0e6f;
            for (const std::array<glm::vec2, 4>& piece : Pieces(static_cast<char>(c)))
            {
                for (const glm::vec2& p : piece)
                {
                    low = std::min(low, p.x);
                    high = std::max(high, p.x);
                }
            }
            reach[c] = low > high ? std::pair{0.0f, 0.0f} : std::pair{low, high};
        }
        return reach;
    }();
    // Pairs that would stand too far apart
    static const std::string kClose = "AV VA AY YA AT TA AW WA LT LY LV LW TJ FA PA TO OT ";
    constexpr float kBetween = 1.15f;
    constexpr float kSpace = 3.0f;
    Line line;
    float pen = 0.0f;
    char last = ' ';
    for (const char c : text)
    {
        const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const auto& [low, high] = kReach[static_cast<unsigned char>(upper) & 127u];
        if (high <= low)
        {
            line.starts.push_back(pen);
            pen += kSpace;
            last = ' ';
            continue;
        }
        if (last != ' ' && kClose.find(std::string{last, upper, ' '}) != std::string::npos)
        {
            pen -= last == 'O' || upper == 'O' ? 0.35f : 0.8f;
        }
        line.starts.push_back(pen - low);
        pen += high - low;
        line.length = pen;
        pen += kBetween;
        last = upper;
    }
    return line;
}

} // namespace

float Width(const std::string& text, float height)
{
    return Set(text).length * height / 7.0f;
}

MeshData Mesh(const std::string& text, float height)
{
    MeshData mesh;
    const float dot = height / 7.0f;
    const Line line = Set(text);
    for (size_t i = 0; i < text.size(); ++i)
    {
        const float start = (line.length * 0.5f - line.starts[i]) * dot;
        for (const std::array<glm::vec2, 4>& piece : Pieces(text[i]))
        {
            const auto base = static_cast<uint32_t>(mesh.vertices.size());
            for (const glm::vec2& p : piece)
            {
                // Read by somebody in front of it, facing its +z
                mesh.vertices.push_back(MeshVertex{{start - p.x * dot, p.y * dot - height * 0.5f, 0.0f}, {0.0f, 0.0f, -1.0f}, {p.x / 5.0f, p.y / 7.0f}});
            }
            mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
    }
    return mesh;
}

MeshData Raised(const std::string& text, float height, float deep)
{
    MeshData mesh;
    const float dot = height / 7.0f;
    const Line line = Set(text);
    const auto face = [&](const std::array<glm::vec3, 4>& corners, const glm::vec3& normal)
    {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec3& corner : corners)
        {
            mesh.vertices.push_back(MeshVertex{corner, normal, {corner.x, corner.y}});
        }
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    for (size_t i = 0; i < text.size(); ++i)
    {
        const float start = (line.starts[i] - line.length * 0.5f) * dot;
        for (const std::array<glm::vec2, 4>& piece : Pieces(text[i]))
        {
            std::array<glm::vec2, 4> flat{};
            for (size_t k = 0; k < 4; ++k)
            {
                flat[k] = {start + piece[k].x * dot, piece[k].y * dot - height * 0.5f};
            }
            face({glm::vec3(flat[0], deep), glm::vec3(flat[1], deep), glm::vec3(flat[2], deep), glm::vec3(flat[3], deep)}, {0.0f, 0.0f, 1.0f});
            for (size_t k = 0; k < 4; ++k)
            {
                const glm::vec2 a = flat[k];
                const glm::vec2 b = flat[(k + 1) % 4];
                if (glm::distance(a, b) < 1.0e-5f)
                {
                    continue;
                }
                const glm::vec2 way = glm::normalize(b - a);
                face({glm::vec3(a, 0.0f), glm::vec3(b, 0.0f), glm::vec3(b, deep), glm::vec3(a, deep)}, {way.y, -way.x, 0.0f});
            }
        }
    }
    return mesh;
}

void Paint(ScreenCanvas& canvas, const std::string& text, float left, float top, float height, Rgb colour)
{
    const float dot = height / 7.0f;
    // How much of each pixel is covered, by points in it
    constexpr int kPoints = 4;
    const Line line = Set(text);
    for (size_t i = 0; i < text.size(); ++i)
    {
        const float start = left + line.starts[i] * dot;
        const int x0 = std::max(static_cast<int>(std::floor(start - dot)), 0);
        const int x1 = std::min(static_cast<int>(std::ceil(start + 6.0f * dot)), canvas.width - 1);
        const int y0 = std::max(static_cast<int>(std::floor(top - dot)), 0);
        const int y1 = std::min(static_cast<int>(std::ceil(top + 9.0f * dot)), canvas.height - 1);
        if (x0 > x1 || y0 > y1)
        {
            continue;
        }
        const int wide = x1 - x0 + 1;
        std::vector<uint16_t> covered(static_cast<size_t>(wide * (y1 - y0 + 1)), 0);
        for (const std::array<glm::vec2, 4>& piece : Pieces(text[i]))
        {
            std::array<glm::vec2, 4> corners{};
            glm::vec2 low{1.0e6f};
            glm::vec2 high{-1.0e6f};
            for (size_t k = 0; k < 4; ++k)
            {
                corners[k] = {start + piece[k].x * dot, top + height - piece[k].y * dot};
                low = glm::min(low, corners[k]);
                high = glm::max(high, corners[k]);
            }
            for (int y = std::max(static_cast<int>(std::floor(low.y)), y0); y <= std::min(static_cast<int>(high.y), y1); ++y)
            {
                for (int x = std::max(static_cast<int>(std::floor(low.x)), x0); x <= std::min(static_cast<int>(high.x), x1); ++x)
                {
                    uint16_t& mask = covered[static_cast<size_t>((y - y0) * wide + x - x0)];
                    for (int n = 0; n < kPoints * kPoints; ++n)
                    {
                        const glm::vec2 p{static_cast<float>(x) + (static_cast<float>(n % kPoints) + 0.5f) / kPoints, static_cast<float>(y) + (static_cast<float>(n / kPoints) + 0.5f) / kPoints};
                        bool inside = true;
                        for (size_t k = 0; k < 4 && inside; ++k)
                        {
                            const glm::vec2 side = corners[(k + 1) % 4] - corners[k];
                            const glm::vec2 to = p - corners[k];
                            inside = side.x * to.y - side.y * to.x <= 1.0e-4f;
                        }
                        mask = static_cast<uint16_t>(mask | (inside ? 1u << n : 0u));
                    }
                }
            }
        }
        for (int y = y0; y <= y1; ++y)
        {
            for (int x = x0; x <= x1; ++x)
            {
                const int share = std::popcount(covered[static_cast<size_t>((y - y0) * wide + x - x0)]);
                if (share == 0)
                {
                    continue;
                }
                const uint8_t* under = &canvas.image.pixels[static_cast<size_t>((y * canvas.width + x) * 4)];
                const auto mix = [share](uint8_t from, uint8_t to) { return static_cast<uint8_t>(from + (to - from) * share / (kPoints * kPoints)); };
                canvas.Put(x, y, {mix(under[0], colour.r), mix(under[1], colour.g), mix(under[2], colour.b)});
            }
        }
    }
}

MeshData Dots(const std::string& text, float height)
{
    MeshData mesh;
    const float dot = height / 7.0f;
    // Read by somebody in front of it, facing its +z
    const float left = text.empty() ? 0.0f : (static_cast<float>(text.size() * kAdvance) - 1.0f) * dot * 0.5f;
    const glm::vec3 normal{0.0f, 0.0f, -1.0f};
    for (size_t i = 0; i < text.size(); ++i)
    {
        const Glyph* glyph = Find(text[i]);
        if (glyph == nullptr)
        {
            continue;
        }
        const float start = left - static_cast<float>(i * kAdvance) * dot;
        for (int row = 0; row < 7; ++row)
        {
            const uint8_t bits = glyph->rows[static_cast<size_t>(row)];
            const float top = height * 0.5f - static_cast<float>(row) * dot;
            // Each run of dots along the row one piece
            for (int col = 0; col < 5;)
            {
                if ((bits & (1u << (4 - col))) == 0)
                {
                    ++col;
                    continue;
                }
                int end = col;
                while (end < 5 && (bits & (1u << (4 - end))) != 0)
                {
                    ++end;
                }
                const float x0 = start - static_cast<float>(col) * dot;
                const float x1 = start - static_cast<float>(end) * dot;
                const auto base = static_cast<uint32_t>(mesh.vertices.size());
                // Wound to face -z
                mesh.vertices.push_back(MeshVertex{{x0, top - dot, 0.0f}, normal, {0.0f, 0.0f}});
                mesh.vertices.push_back(MeshVertex{{x1, top - dot, 0.0f}, normal, {1.0f, 0.0f}});
                mesh.vertices.push_back(MeshVertex{{x1, top, 0.0f}, normal, {1.0f, 1.0f}});
                mesh.vertices.push_back(MeshVertex{{x0, top, 0.0f}, normal, {0.0f, 1.0f}});
                mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
                col = end;
            }
        }
    }
    return mesh;
}

} // namespace Lettering

} // namespace pred
