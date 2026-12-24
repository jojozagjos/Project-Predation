#include "Game/World/OutpostGround.h"

#include "Engine/Core/ParallelFor.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <utility>

namespace pred
{
namespace
{
constexpr float kCell = 2.0f;
constexpr int kFine = 4; // a cell on a bend is cut this many ways each side
constexpr float kBin = 16.0f;
constexpr float kKerbSlope = 1.6f;
constexpr float kChunk = 64.0f;
// How far round a junction's corners are cut
constexpr float kFillet = 7.0f;
constexpr float kLineIn = 0.42f;
constexpr float kLineWide = 0.16f;

float Cross(const glm::vec2& a, const glm::vec2& b) { return a.x * b.y - a.y * b.x; }

float Blend(float a, float b)
{
    const float h = std::max(kFillet - std::abs(a - b), 0.0f) / kFillet;
    return std::min(a, b) - h * h * kFillet * 0.25f;
}

float ToLine(const glm::vec2& p, const std::vector<glm::vec2>& line)
{
    float nearest = 1.0e9f;
    for (size_t k = 0; k + 1 < line.size(); ++k)
    {
        const glm::vec2 ab = line[k + 1] - line[k];
        const float t = std::clamp(glm::dot(p - line[k], ab) / std::max(glm::dot(ab, ab), 1.0e-4f), 0.0f, 1.0f);
        const glm::vec2 off = p - line[k] - ab * t;
        nearest = std::min(nearest, glm::dot(off, off));
    }
    return std::sqrt(nearest);
}

using Poly = std::vector<glm::vec2>;

float Area(const Poly& poly)
{
    float area = 0.0f;
    for (size_t i = 0; i < poly.size(); ++i)
    {
        area += Cross(poly[i], poly[(i + 1) % poly.size()]);
    }
    return area * 0.5f;
}

// Cut in two where `value` passes nothing: what is below it, and what is not
template <typename Value> void Cut(const Poly& poly, Value value, Poly& below, Poly& above)
{
    below.clear();
    above.clear();
    const size_t n = poly.size();
    std::array<float, 32> at{};
    for (size_t i = 0; i < n; ++i)
    {
        at[i] = value(poly[i]);
        if (std::abs(at[i]) < 1.0e-4f)
        {
            at[i] = 0.0f;
        }
    }
    for (size_t i = 0; i < n; ++i)
    {
        const size_t j = (i + 1) % n;
        if (at[i] <= 0.0f)
        {
            below.push_back(poly[i]);
        }
        if (at[i] >= 0.0f)
        {
            above.push_back(poly[i]);
        }
        if ((at[i] < 0.0f && at[j] > 0.0f) || (at[i] > 0.0f && at[j] < 0.0f))
        {
            // The same point whichever way along the edge
            const bool turned = poly[i].x > poly[j].x || (poly[i].x == poly[j].x && poly[i].y > poly[j].y);
            const glm::vec2& a = turned ? poly[j] : poly[i];
            const glm::vec2& b = turned ? poly[i] : poly[j];
            const float va = turned ? at[j] : at[i];
            const float vb = turned ? at[i] : at[j];
            const glm::vec2 cross = a + (b - a) * (va / (va - vb));
            below.push_back(cross);
            above.push_back(cross);
        }
    }
    if (below.size() < 3 || std::abs(Area(below)) < 1.0e-5f)
    {
        below.clear();
    }
    if (above.size() < 3 || std::abs(Area(above)) < 1.0e-5f)
    {
        above.clear();
    }
}

// How far each square is from the nearest one that is `what`, in squares (Felzenszwalb and Huttenlocher's)
std::vector<float> Nearest(const std::vector<uint8_t>& on, int wide, int deep, uint8_t what)
{
    constexpr float kFar = 1.0e8f;
    std::vector<float> squared(on.size());
    for (size_t i = 0; i < on.size(); ++i)
    {
        squared[i] = on[i] == what ? 0.0f : kFar;
    }
    const size_t most = static_cast<size_t>(std::max(wide, deep));
    std::vector<float> line(most);
    std::vector<int> root(most);
    std::vector<float> edge(most + 1);
    const auto sweep = [&](size_t first, size_t step, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            line[static_cast<size_t>(i)] = squared[first + step * static_cast<size_t>(i)];
        }
        int last = 0;
        root[0] = 0;
        edge[0] = -kFar;
        edge[1] = kFar;
        for (int i = 1; i < count; ++i)
        {
            const auto meets = [&](int with)
            {
                const auto a = static_cast<float>(i);
                const auto b = static_cast<float>(with);
                return ((line[static_cast<size_t>(i)] + a * a) - (line[static_cast<size_t>(with)] + b * b)) / (2.0f * (a - b));
            };
            float at = meets(root[static_cast<size_t>(last)]);
            while (last > 0 && at <= edge[static_cast<size_t>(last)])
            {
                --last;
                at = meets(root[static_cast<size_t>(last)]);
            }
            ++last;
            root[static_cast<size_t>(last)] = i;
            edge[static_cast<size_t>(last)] = at;
            edge[static_cast<size_t>(last) + 1] = kFar;
        }
        int k = 0;
        for (int i = 0; i < count; ++i)
        {
            while (edge[static_cast<size_t>(k) + 1] < static_cast<float>(i))
            {
                ++k;
            }
            const auto away = static_cast<float>(i - root[static_cast<size_t>(k)]);
            squared[first + step * static_cast<size_t>(i)] = away * away + line[static_cast<size_t>(root[static_cast<size_t>(k)])];
        }
    };
    for (int x = 0; x < wide; ++x)
    {
        sweep(static_cast<size_t>(x), static_cast<size_t>(wide), deep);
    }
    for (int z = 0; z < deep; ++z)
    {
        sweep(static_cast<size_t>(z) * static_cast<size_t>(wide), 1, wide);
    }
    for (float& each : squared)
    {
        each = std::sqrt(each);
    }
    return squared;
}

} // namespace

OutpostGround::Look OutpostGround::LookOf(Kind kind) const
{
    const float paint = 0.35f + 0.65f * worn;
    switch (kind)
    {
    case Kind::White: return {"ground_white", "concrete_slab", 6.0f, 0.12f, glm::vec3(0.74f, 0.74f, 0.70f) * paint, 0.75f, 0.13f};
    case Kind::Warning: return {"ground_warning", "concrete_slab", 6.0f, 0.12f, warning * paint, 0.75f, 0.13f};
    case Kind::Dark: return {"ground_dark", "concrete_slab", 6.0f, 0.2f, glm::vec3(0.10f), 0.85f, 0.13f};
    case Kind::Road: return {"ground_road", "asphalt", 6.0f, 0.3f, {0.12f, 0.12f, 0.13f}, 0.95f, 0.24f};
    case Kind::Kerb: return {"ground_kerb", "concrete_slab", 6.0f, 0.3f, concrete * 1.08f, 0.9f, 0.34f};
    case Kind::Pavement: return {"ground_pavement", "pavement", 3.0f, 0.3f, concrete * 0.86f, 0.9f, 0.32f};
    case Kind::Plaza: return {"ground_plaza", "concrete_slab", 6.0f, 0.3f, concrete * 1.02f, 0.88f, 0.3f};
    case Kind::Path: return {"ground_path", "pavement", 3.0f, 0.3f, concrete * 0.9f, 0.9f, 0.4f};
    case Kind::Pad: return {"ground_pad", "concrete_slab", 6.0f, 0.3f, {0.23f, 0.23f, 0.23f}, 0.85f, 0.13f};
    case Kind::Apron: return {"ground_apron", "concrete_slab", 6.0f, 0.3f, concrete, 0.9f, 0.24f};
    case Kind::Yard: return {"ground_yard", "concrete_slab", 6.0f, 0.3f, concrete * 0.9f, 0.9f, 0.42f};
    default: return {"ground_gravel", "regolith", 4.0f, 0.5f, {0.34f, 0.32f, 0.29f}, 0.95f, 0.8f};
    }
}

void OutpostGround::Put(Kind kind, std::vector<glm::vec2> convex)
{
    if (convex.size() < 3 || std::abs(Area(convex)) < 1.0e-4f)
    {
        return;
    }
    if (Area(convex) < 0.0f)
    {
        std::reverse(convex.begin(), convex.end());
    }
    Piece piece;
    piece.kind = kind;
    piece.lo = glm::vec2(1.0e9f);
    piece.hi = glm::vec2(-1.0e9f);
    for (const glm::vec2& p : convex)
    {
        piece.lo = glm::min(piece.lo, p);
        piece.hi = glm::max(piece.hi, p);
    }
    piece.points = std::move(convex);
    m_pieces.push_back(std::move(piece));
    m_sorted = false;
}

void OutpostGround::Rect(Kind kind, const glm::vec4& r)
{
    Put(kind, {{r.x, r.y}, {r.z, r.y}, {r.z, r.w}, {r.x, r.w}});
}

void OutpostGround::Bar(Kind kind, const glm::vec2& a, const glm::vec2& b, float wide)
{
    const float length = glm::distance(a, b);
    if (length < 0.01f)
    {
        return;
    }
    const glm::vec2 way = (b - a) / length;
    const glm::vec2 side = glm::vec2(-way.y, way.x) * (wide * 0.5f);
    Put(kind, {a - side, b - side, b + side, a + side});
}

void OutpostGround::Disc(Kind kind, const glm::vec2& at, float radius, int sides)
{
    std::vector<glm::vec2> points;
    for (int i = 0; i < sides; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
        points.push_back(at + glm::vec2(std::cos(a), std::sin(a)) * radius);
    }
    Put(kind, std::move(points));
}

void OutpostGround::Ring(Kind kind, const glm::vec2& at, float radius, float wide, int sides)
{
    for (int i = 0; i < sides; ++i)
    {
        const float a = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
        const float b = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(sides);
        const glm::vec2 from{std::cos(a), std::sin(a)};
        const glm::vec2 to{std::cos(b), std::sin(b)};
        Put(kind, {at + from * (radius - wide), at + from * radius, at + to * radius, at + to * (radius - wide)});
    }
}

void OutpostGround::Way(Kind kind, const std::vector<glm::vec2>& line, float wide, bool round)
{
    for (size_t i = 0; i + 1 < line.size(); ++i)
    {
        Bar(kind, line[i], line[i + 1], wide);
        if (i == 0)
        {
            continue;
        }
        const glm::vec2 in = glm::normalize(line[i] - line[i - 1]);
        const glm::vec2 on = glm::normalize(line[i + 1] - line[i]);
        if (round || glm::dot(in, on) < -0.2f)
        {
            Disc(kind, line[i], wide * 0.5f, 24);
            continue;
        }
        // The corner outside the bend, out to a point
        const float side = Cross(in, on) > 0.0f ? 1.0f : -1.0f;
        const glm::vec2 a = glm::vec2(in.y, -in.x) * (side * wide * 0.5f);
        const glm::vec2 b = glm::vec2(on.y, -on.x) * (side * wide * 0.5f);
        const glm::vec2 out = (a + b) / (1.0f + glm::dot(in, on));
        Put(kind, {line[i], line[i] + a, line[i] + out, line[i] + b});
    }
}

void OutpostGround::Carriageways()
{
    Piece piece;
    piece.what = What::Carriageway;
    piece.kind = Kind::Road;
    m_pieces.push_back(piece);
    m_sorted = false;
}

void OutpostGround::Pavements()
{
    Piece piece;
    piece.what = What::Pavement;
    piece.kind = Kind::Pavement;
    m_pieces.push_back(piece);
    m_sorted = false;
}

float OutpostGround::ToRoad(const glm::vec2& at) const
{
    float nearest = 1.0e9f;
    for (const Road& road : roads)
    {
        nearest = Blend(nearest, ToLine(at, road.line) - road.half);
    }
    for (const Turn& turn : turns)
    {
        nearest = Blend(nearest, glm::distance(at, turn.at) - turn.radius);
    }
    return nearest;
}

float OutpostGround::PavementAt(const glm::vec2& at) const
{
    // By how near each road is
    float sum = 0.0f;
    float weight = 0.0f;
    const auto add = [&](float away, float pavement)
    {
        const float w = 1.0f / (0.05f + std::max(away, 0.0f) * std::max(away, 0.0f));
        sum += pavement * w;
        weight += w;
    };
    for (const Road& road : roads)
    {
        add(ToLine(at, road.line) - road.half, road.pavement);
    }
    for (const Turn& turn : turns)
    {
        add(glm::distance(at, turn.at) - turn.radius, turn.pavement);
    }
    return weight > 0.0f ? sum / weight : 0.0f;
}

glm::vec4 OutpostGround::Bounds() const
{
    glm::vec2 lo{1.0e9f};
    glm::vec2 hi{-1.0e9f};
    for (const Piece& piece : m_pieces)
    {
        if (piece.what == What::Convex)
        {
            lo = glm::min(lo, piece.lo);
            hi = glm::max(hi, piece.hi);
        }
    }
    for (const Road& road : roads)
    {
        for (const glm::vec2& p : road.line)
        {
            lo = glm::min(lo, p - glm::vec2(road.half + road.pavement + kFillet));
            hi = glm::max(hi, p + glm::vec2(road.half + road.pavement + kFillet));
        }
    }
    for (const Turn& turn : turns)
    {
        lo = glm::min(lo, turn.at - glm::vec2(turn.radius + turn.pavement + kFillet));
        hi = glm::max(hi, turn.at + glm::vec2(turn.radius + turn.pavement + kFillet));
    }
    return {lo.x, lo.y, hi.x, hi.y};
}

void OutpostGround::Move(const glm::vec2& by)
{
    for (Piece& piece : m_pieces)
    {
        for (glm::vec2& p : piece.points)
        {
            p += by;
        }
        piece.lo += by;
        piece.hi += by;
    }
    for (Road& road : roads)
    {
        for (glm::vec2& p : road.line)
        {
            p += by;
        }
    }
    for (Turn& turn : turns)
    {
        turn.at += by;
    }
    m_sorted = false;
}

void OutpostGround::Sort() const
{
    if (m_sorted)
    {
        return;
    }
    m_sorted = true;
    const glm::vec4 all = Bounds();
    m_binLow = glm::floor(glm::vec2(all.x, all.y) / kBin) * kBin - glm::vec2(kBin);
    m_binsWide = std::max(1, static_cast<int>(std::ceil((all.z - m_binLow.x) / kBin)) + 1);
    m_binsDeep = std::max(1, static_cast<int>(std::ceil((all.w - m_binLow.y) / kBin)) + 1);
    m_bins.assign(static_cast<size_t>(m_binsWide) * static_cast<size_t>(m_binsDeep), {});
    for (size_t i = 0; i < m_pieces.size(); ++i)
    {
        const Piece& piece = m_pieces[i];
        for (int z = 0; z < m_binsDeep; ++z)
        {
            for (int x = 0; x < m_binsWide; ++x)
            {
                const glm::vec2 lo = m_binLow + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * kBin;
                bool in = false;
                if (piece.what == What::Convex)
                {
                    in = piece.lo.x <= lo.x + kBin + kKerbSlope && piece.hi.x >= lo.x - kKerbSlope && piece.lo.y <= lo.y + kBin + kKerbSlope && piece.hi.y >= lo.y - kKerbSlope;
                }
                else
                {
                    in = ToRoad(lo + glm::vec2(kBin * 0.5f)) < kBin * 0.75f + 8.0f;
                }
                if (in)
                {
                    m_bins[static_cast<size_t>(z * m_binsWide + x)].push_back(static_cast<uint32_t>(i));
                }
            }
        }
    }
}

const std::vector<uint32_t>* OutpostGround::Near(const glm::vec2& at) const
{
    Sort();
    const glm::ivec2 bin(glm::floor((at - m_binLow) / kBin));
    if (bin.x < 0 || bin.y < 0 || bin.x >= m_binsWide || bin.y >= m_binsDeep)
    {
        return nullptr;
    }
    return &m_bins[static_cast<size_t>(bin.y * m_binsWide + bin.x)];
}

OutpostGround::Kind OutpostGround::At(const glm::vec2& at) const
{
    const std::vector<uint32_t>* near = Near(at);
    if (near == nullptr)
    {
        return kBare;
    }
    for (const uint32_t i : *near)
    {
        const Piece& piece = m_pieces[i];
        if (piece.what != What::Convex)
        {
            const float road = ToRoad(at);
            if (piece.what == What::Carriageway ? road < 0.0f : (road >= 0.0f && road < PavementAt(at)))
            {
                return piece.what == What::Carriageway ? Kind::Road : road < kKerbWide ? Kind::Kerb : Kind::Pavement;
            }
            continue;
        }
        if (at.x < piece.lo.x || at.y < piece.lo.y || at.x > piece.hi.x || at.y > piece.hi.y)
        {
            continue;
        }
        bool in = true;
        for (size_t k = 0; in && k < piece.points.size(); ++k)
        {
            const glm::vec2& a = piece.points[k];
            in = Cross(piece.points[(k + 1) % piece.points.size()] - a, at - a) >= 0.0f;
        }
        if (in)
        {
            return piece.kind;
        }
    }
    return kBare;
}

bool OutpostGround::Made(const glm::vec2& at, float margin) const
{
    if (At(at) != kBare)
    {
        return true;
    }
    for (int k = 0; margin > 0.0f && k < 8; ++k)
    {
        const float a = 0.7853982f * static_cast<float>(k);
        if (At(at + glm::vec2(std::cos(a), std::sin(a)) * margin) != kBare)
        {
            return true;
        }
    }
    return false;
}

void OutpostGround::Fill(Kind kind, float gap, const std::function<bool(const glm::vec2&)>& leave)
{
    constexpr float kStep = 0.25f;
    const glm::vec4 all = Bounds() + glm::vec4(-gap, -gap, gap, gap);
    const glm::vec2 lo = glm::floor(glm::vec2(all.x, all.y) / kStep) * kStep;
    const int wide = static_cast<int>(std::ceil((all.z - lo.x) / kStep));
    const int deep = static_cast<int>(std::ceil((all.w - lo.y) / kStep));
    const auto at = [&](int x, int z) { return lo + (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + 0.5f) * kStep; };
    std::vector<uint8_t> made(static_cast<size_t>(std::max(wide * deep, 0)), 0);
    for (int z = 0; z < deep; ++z)
    {
        for (int x = 0; x < wide; ++x)
        {
            made[static_cast<size_t>(z * wide + x)] = At(at(x, z)) != kBare ? 1 : 0;
        }
    }
    // Grown by half the gap and shrunk by it again: narrow gaps are shut, and corners between pieces are left round
    const float half = gap * 0.5f / kStep;
    std::vector<float> field = Nearest(made, wide, deep, 1);
    std::vector<uint8_t> grown(field.size());
    for (size_t i = 0; i < field.size(); ++i)
    {
        grown[i] = field[i] < half ? 1 : 0;
    }
    field = Nearest(grown, wide, deep, 0);
    // Smooth, as it is only known to the nearest square
    std::vector<float> smooth = field;
    for (int pass = 0; pass < 3; ++pass)
    {
        const int across = pass % 2 == 0 ? 1 : wide;
        for (size_t i = static_cast<size_t>(wide); i + static_cast<size_t>(wide) < field.size(); ++i)
        {
            smooth[i] = (field[i - static_cast<size_t>(across)] + field[i] * 2.0f + field[i + static_cast<size_t>(across)]) * 0.25f;
        }
        field = smooth;
    }
    // Inside by a little, or every straight edge would have a sliver along it
    const auto left = [&](int x, int z) { return half + 0.55f - field[static_cast<size_t>(z * wide + x)]; };
    std::vector<Poly> pieces;
    Poly below;
    Poly above;
    for (int z = 0; z + 1 < deep; ++z)
    {
        int from = -1;
        const auto shut = [&](int x)
        {
            if (from >= 0)
            {
                const glm::vec2 a = at(from, z);
                const glm::vec2 b = at(x, z + 1);
                pieces.push_back({a, {b.x, a.y}, b, {a.x, b.y}});
                from = -1;
            }
        };
        for (int x = 0; x + 1 < wide; ++x)
        {
            const size_t i = static_cast<size_t>(z * wide + x);
            const float v[4] = {left(x, z), left(x + 1, z), left(x + 1, z + 1), left(x, z + 1)};
            const bool kept = leave && leave(at(x, z));
            const bool bare = !kept && (made[i] == 0 || made[i + 1] == 0 || made[i + static_cast<size_t>(wide)] == 0 || made[i + static_cast<size_t>(wide) + 1] == 0);
            const int in = (v[0] < 0.0f) + (v[1] < 0.0f) + (v[2] < 0.0f) + (v[3] < 0.0f);
            if (bare && in == 4)
            {
                from = from < 0 ? x : from;
                continue;
            }
            shut(x);
            if (!bare || in == 0)
            {
                continue;
            }
            const glm::vec2 a = at(x, z);
            const glm::vec2 b = at(x + 1, z + 1);
            for (const std::array<int, 3>& corner : {std::array<int, 3>{0, 1, 2}, std::array<int, 3>{0, 2, 3}})
            {
                const glm::vec2 corners[4] = {a, {b.x, a.y}, b, {a.x, b.y}};
                const Poly triangle{corners[corner[0]], corners[corner[1]], corners[corner[2]]};
                Cut(triangle, [&](const glm::vec2& p)
                    {
                        for (int k = 0; k < 4; ++k)
                        {
                            if (p == corners[k])
                            {
                                return v[k];
                            }
                        }
                        return 0.0f;
                    }, below, above);
                if (!below.empty())
                {
                    pieces.push_back(below);
                }
            }
        }
        shut(wide - 1);
    }
    for (Poly& piece : pieces)
    {
        Put(kind, std::move(piece));
    }
}

float OutpostGround::KerbLeft(const glm::vec2& at) const
{
    const std::vector<uint32_t>* near = Near(at);
    float nearest = kKerbSlope;
    for (size_t n = 0; near != nullptr && n < near->size(); ++n)
    {
        const Piece& piece = m_pieces[(*near)[n]];
        // Only what lies over the pavement crosses it
        if (piece.what == What::Pavement)
        {
            break;
        }
        if (piece.what != What::Convex || piece.kind < Kind::Road || piece.lo.x > at.x + nearest || piece.hi.x < at.x - nearest || piece.lo.y > at.y + nearest ||
            piece.hi.y < at.y - nearest)
        {
            continue;
        }
        bool in = true;
        float away = 1.0e9f;
        for (size_t k = 0; k < piece.points.size(); ++k)
        {
            const glm::vec2& a = piece.points[k];
            const glm::vec2 along = piece.points[(k + 1) % piece.points.size()] - a;
            in = in && Cross(along, at - a) >= 0.0f;
            const float t = std::clamp(glm::dot(at - a, along) / std::max(glm::dot(along, along), 1.0e-6f), 0.0f, 1.0f);
            away = std::min(away, glm::distance(at, a + along * t));
        }
        nearest = in ? 0.0f : std::min(nearest, away);
    }
    return nearest / kKerbSlope;
}

float OutpostGround::Height(Kind kind, const glm::vec2& at) const
{
    if (kind == Kind::Kerb)
    {
        return kKerbHigh * KerbLeft(at);
    }
    if (kind == Kind::Pavement)
    {
        // Down to what is beside it, over its width
        const float wide = std::max(PavementAt(at) - kKerbWide, 0.1f);
        return kKerbHigh * KerbLeft(at) * std::clamp(1.0f - (ToRoad(at) - kKerbWide) / wide, 0.0f, 1.0f);
    }
    return 0.0f;
}

std::vector<glm::vec4> OutpostGround::Rects(float cell) const
{
    const glm::vec4 all = Bounds();
    const glm::vec2 lo = glm::floor(glm::vec2(all.x, all.y) / cell) * cell;
    const int wide = static_cast<int>(std::ceil((all.z - lo.x) / cell));
    const int deep = static_cast<int>(std::ceil((all.w - lo.y) / cell));
    std::vector<uint8_t> on(static_cast<size_t>(std::max(wide * deep, 0)), 0);
    for (int z = 0; z < deep; ++z)
    {
        for (int x = 0; x < wide; ++x)
        {
            const glm::vec2 corner = lo + glm::vec2(static_cast<float>(x), static_cast<float>(z)) * cell;
            bool made = false;
            for (int k = 0; !made && k < 9; ++k)
            {
                made = At(corner + glm::vec2(static_cast<float>(k % 3), static_cast<float>(k / 3)) * (cell * 0.5f)) != kBare;
            }
            on[static_cast<size_t>(z * wide + x)] = made ? 1 : 0;
        }
    }
    std::vector<glm::vec4> rects;
    for (int z = 0; z < deep; ++z)
    {
        for (int x = 0; x < wide; ++x)
        {
            if (on[static_cast<size_t>(z * wide + x)] == 0)
            {
                continue;
            }
            int x1 = x;
            while (x1 < wide && on[static_cast<size_t>(z * wide + x1)] != 0)
            {
                ++x1;
            }
            int z1 = z + 1;
            for (bool whole = true; whole && z1 < deep; z1 += whole ? 1 : 0)
            {
                for (int k = x; whole && k < x1; ++k)
                {
                    whole = on[static_cast<size_t>(z1 * wide + k)] != 0;
                }
            }
            for (int b = z; b < z1; ++b)
            {
                std::fill(on.begin() + b * wide + x, on.begin() + b * wide + x1, static_cast<uint8_t>(0));
            }
            rects.emplace_back(lo.x + static_cast<float>(x) * cell, lo.y + static_cast<float>(z) * cell, lo.x + static_cast<float>(x1) * cell, lo.y + static_cast<float>(z1) * cell);
        }
    }
    return rects;
}

void OutpostGround::Draw(float top, float bare, ModelAsset& out)
{
    Sort();
    struct Chunk
    {
        Kind kind = Kind::Yard;
        MeshData mesh;
    };
    using Chunks = std::map<std::array<int, 3>, Chunk>;
    const auto emitTo = [&](Chunks& chunks, const Poly& poly, Kind kind, const glm::vec2& cell)
    {
        Chunk& chunk = chunks[{static_cast<int>(kind), static_cast<int>(std::floor(cell.x / kChunk)), static_cast<int>(std::floor(cell.y / kChunk))}];
        chunk.kind = kind;
        MeshData& mesh = chunk.mesh;
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec2& p : poly)
        {
            MeshVertex vertex{{p.x, top + Height(kind, p), p.y}, {0.0f, 1.0f, 0.0f}, {p.x, p.y}};
            mesh.vertices.push_back(vertex);
        }
        // Counter-clockwise seen from over it
        for (uint32_t k = 1; k + 1 < static_cast<uint32_t>(poly.size()); ++k)
        {
            mesh.indices.insert(mesh.indices.end(), {first, first + k + 1, first + k});
        }
        // Its sides, wherever what is past them is lower
        for (size_t k = 0; k < poly.size(); ++k)
        {
            const glm::vec2 a = poly[k];
            const glm::vec2 b = poly[(k + 1) % poly.size()];
            const glm::vec2 along = b - a;
            const float length = glm::length(along);
            if (length < 0.002f)
            {
                continue;
            }
            const glm::vec2 outward = glm::vec2(along.y, -along.x) / length;
            // How far down it is just past a part of the edge, or nothing where the ground there is level with it
            const auto drop = [&](float t)
            {
                const glm::vec2 at = a + along * t;
                const glm::vec2 past = at + outward * 0.02f;
                // A sliver along another's edge: that one has the side
                if (const Kind behind = At(at - outward * 0.02f); behind != kind && behind != kBare)
                {
                    return 1.0f;
                }
                const Kind other = At(past);
                const float there = other == kBare ? bare - top - 0.5f : Height(other, past);
                return Height(kind, at) - there < 0.012f ? 1.0f : there;
            };
            const auto side = [&](float from, float to, float there)
            {
                const auto base = static_cast<uint32_t>(mesh.vertices.size());
                const glm::vec3 normal{outward.x, 0.0f, outward.y};
                const float low = top + there - 0.03f;
                const glm::vec2 p = a + along * from;
                const glm::vec2 q = a + along * to;
                for (const glm::vec3& at : {glm::vec3(p.x, top + Height(kind, p), p.y), glm::vec3(q.x, top + Height(kind, q), q.y), glm::vec3(q.x, low, q.y), glm::vec3(p.x, low, p.y)})
                {
                    MeshVertex vertex{at, normal, {at.x + at.z, at.y}};
                    mesh.vertices.push_back(vertex);
                }
                mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            };
            // Looked at every hand's breadth or two along it
            const int looks = std::max(3, static_cast<int>(std::ceil(length / 0.2f)));
            const float inset = std::min(0.02f / length, 0.25f);
            int level = 0;
            float lowest = 1.0f;
            for (int n = 0; n < looks; ++n)
            {
                const float there = drop(glm::mix(inset, 1.0f - inset, static_cast<float>(n) / static_cast<float>(looks - 1)));
                level += there == 1.0f ? 1 : 0;
                lowest = std::min(lowest, there);
            }
            if (level == looks)
            {
                continue;
            }
            if (level == 0)
            {
                side(0.0f, 1.0f, lowest);
                continue;
            }
            // Covered along only part of it
            const int parts = std::max(2, static_cast<int>(std::ceil(length / 0.1f)));
            for (int n = 0; n < parts; ++n)
            {
                const float there = drop((static_cast<float>(n) + 0.5f) / static_cast<float>(parts));
                if (there != 1.0f)
                {
                    side(static_cast<float>(n) / static_cast<float>(parts), static_cast<float>(n + 1) / static_cast<float>(parts), there);
                }
            }
        }
    };
    const glm::vec4 all = Bounds();
    const glm::ivec2 from(glm::floor(glm::vec2(all.x, all.y) / kCell));
    const glm::ivec2 to(glm::ceil(glm::vec2(all.z, all.w) / kCell));
    std::vector<glm::vec3> cells; // its corner, and how wide
    for (int z = from.y; z < to.y; ++z)
    {
        for (int x = from.x; x < to.x; ++x)
        {
            const glm::vec2 lo = glm::vec2(static_cast<float>(x), static_cast<float>(z)) * kCell;
            const std::vector<uint32_t>* near = Near(lo + glm::vec2(kCell * 0.5f));
            if (near == nullptr || near->empty())
            {
                continue;
            }
            const float middle = ToRoad(lo + glm::vec2(kCell * 0.5f));
            const float ends = (ToRoad(lo) + ToRoad(lo + glm::vec2(kCell)) + ToRoad(lo + glm::vec2(kCell, 0.0f)) + ToRoad(lo + glm::vec2(0.0f, kCell))) * 0.25f;
            const bool bends = middle > -2.5f && middle < 6.0f && std::abs(ends - middle) > 0.01f;
            const int cut = bends ? kFine : 1;
            const float wide = kCell / static_cast<float>(cut);
            for (int k = 0; k < cut * cut; ++k)
            {
                cells.emplace_back(lo.x + wide * static_cast<float>(k % cut), lo.y + wide * static_cast<float>(k / cut), wide);
            }
        }
    }
    // Shared out between the processors, and put together in the same order every time
    constexpr int kJobs = 24;
    std::vector<Chunks> parts(kJobs);
    const auto lay = [&](int job)
    {
        const auto emit = [&](const Poly& poly, Kind kind, const glm::vec2& cell) { emitTo(parts[static_cast<size_t>(job)], poly, kind, cell); };
        std::vector<Poly> rest;
        std::vector<Poly> next;
        Poly below;
        Poly above;
        for (size_t n = cells.size() * static_cast<size_t>(job) / kJobs; n < cells.size() * static_cast<size_t>(job + 1) / kJobs; ++n)
        {
            const glm::vec3& square = cells[n];
            const glm::vec2 lo{square.x, square.y};
            const glm::vec2 hi = lo + glm::vec2(square.z);
            const glm::vec2 cell = (lo + hi) * 0.5f;
            const std::vector<uint32_t>* near = Near(cell);
            if (near == nullptr || near->empty())
            {
                continue;
            }
            rest.assign(1, Poly{{lo.x, lo.y}, {hi.x, lo.y}, {hi.x, hi.y}, {lo.x, hi.y}});
            for (const uint32_t i : *near)
            {
                const Piece& piece = m_pieces[i];
                if (rest.empty())
                {
                    break;
                }
                if (piece.what == What::Convex)
                {
                    if (piece.lo.x >= hi.x || piece.hi.x <= lo.x || piece.lo.y >= hi.y || piece.hi.y <= lo.y)
                    {
                        continue;
                    }
                    next.clear();
                    for (Poly& each : rest)
                    {
                        // What is past any of its sides is left for the next piece
                        Poly in = each;
                        std::vector<Poly> left;
                        for (size_t k = 0; !in.empty() && k < piece.points.size(); ++k)
                        {
                            const glm::vec2 a = piece.points[k];
                            const glm::vec2 way = glm::normalize(piece.points[(k + 1) % piece.points.size()] - a);
                            Cut(in, [&](const glm::vec2& p) { return -Cross(way, p - a); }, below, above);
                            if (!above.empty())
                            {
                                left.push_back(above);
                            }
                            in = below;
                        }
                        if (in.empty())
                        {
                            next.push_back(std::move(each));
                            continue;
                        }
                        emit(in, piece.kind, cell);
                        next.insert(next.end(), std::make_move_iterator(left.begin()), std::make_move_iterator(left.end()));
                    }
                    rest.swap(next);
                    continue;
                }
                const float road = ToRoad(cell);
                if (piece.what == What::Carriageway ? road > kCell : (road > 14.0f || road < -kCell))
                {
                    continue;
                }
                next.clear();
                // From the middle out: road, its edge line, road, kerb, pavement
                struct Band
                {
                    float to;
                    Kind kind;
                };
                static constexpr Band kRoadBands[] = {{-kLineIn - kLineWide, Kind::Road}, {-kLineIn, Kind::White}, {0.0f, Kind::Road}};
                static constexpr Band kPavementBands[] = {{kKerbWide, Kind::Kerb}};
                for (Poly& each : rest)
                {
                    Poly left = each;
                    if (piece.what == What::Carriageway)
                    {
                        for (const Band& band : kRoadBands)
                        {
                            if (left.empty())
                            {
                                break;
                            }
                            Cut(left, [&](const glm::vec2& p) { return ToRoad(p) - band.to; }, below, above);
                            if (!below.empty())
                            {
                                emit(below, band.kind, cell);
                            }
                            left = above;
                        }
                    }
                    else
                    {
                        // What is still on the road was covered by something else: nothing of it here
                        Cut(left, [&](const glm::vec2& p) { return ToRoad(p); }, below, above);
                        if (!below.empty())
                        {
                            next.push_back(below);
                        }
                        left = above;
                        for (const Band& band : kPavementBands)
                        {
                            if (left.empty())
                            {
                                break;
                            }
                            Cut(left, [&](const glm::vec2& p) { return ToRoad(p) - band.to; }, below, above);
                            if (!below.empty())
                            {
                                emit(below, band.kind, cell);
                            }
                            left = above;
                        }
                        if (!left.empty())
                        {
                            Cut(left, [&](const glm::vec2& p) { return ToRoad(p) - PavementAt(p); }, below, above);
                            if (!below.empty())
                            {
                                emit(below, Kind::Pavement, cell);
                            }
                            left = above;
                        }
                    }
                    if (!left.empty())
                    {
                        next.push_back(std::move(left));
                    }
                }
                rest.swap(next);
            }
        }
    };
    ParallelFor(
        kJobs,
        [&](size_t begin, size_t end)
        {
            for (size_t job = begin; job < end; ++job)
            {
                lay(static_cast<int>(job));
            }
        },
        1);
    Chunks chunks;
    for (Chunks& part : parts)
    {
        for (auto& [key, chunk] : part)
        {
            Chunk& whole = chunks[key];
            whole.kind = chunk.kind;
            const auto base = static_cast<uint32_t>(whole.mesh.vertices.size());
            whole.mesh.vertices.insert(whole.mesh.vertices.end(), chunk.mesh.vertices.begin(), chunk.mesh.vertices.end());
            for (const uint32_t index : chunk.mesh.indices)
            {
                whole.mesh.indices.push_back(base + index);
            }
        }
    }
    int count = 0;
    for (auto& [key, chunk] : chunks)
    {
        const Look look = LookOf(chunk.kind);
        ModelPart part;
        part.name = std::string(look.name) + "_" + std::to_string(count++);
        part.shape = PartShape::Mesh;
        part.solidMesh = true;
        part.size = glm::vec3(1.0f);
        part.color = look.colour;
        part.roughness = look.roughness;
        part.surface = look.surface;
        part.surfaceScale = look.metres;
        part.surfaceKeep = look.keep;
        part.keepsFall = look.keepsFall;
        part.mesh = std::move(chunk.mesh);
        out.parts.push_back(std::move(part));
    }
}

} // namespace pred
