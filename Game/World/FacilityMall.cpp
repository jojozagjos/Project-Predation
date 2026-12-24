#include "Game/World/FacilityMall.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/Lettering.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace pred
{
namespace FacilityMall
{
namespace
{
using Kind = FacilityMap::Piece::Kind;
using Form = FacilityMap::Dressing::Form;
using Cell = FacilityLayout::Cell;
constexpr float kCell = FacilityLayout::kCell;
constexpr float kStorey = FacilityLayout::kStorey;
constexpr float kClear = FacilityLayout::kClearHeight;
constexpr float kSlab = FacilityLayout::kSlab;

// The upstand the glass sits on, over the roof
constexpr float kKerbHigh = 0.55f;
// How far out the roof on columns comes over the way in, and the canopy on rods
constexpr float kPorchOut = 4.2f;
constexpr float kHungOut = 3.4f;
constexpr float kKerbWide = 0.2f;
// Half a cell to a pane
constexpr float kPane = kCell * 0.5f;
constexpr float kRailHigh = 1.08f;
// How far in from the galleries' edge the columns stand
constexpr float kColumnIn = 0.42f;
constexpr float kColumnWide = 0.32f;

uint32_t Mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0xC2B2AE3Du;
    return h ^ (h >> 13);
}

// How the main way in is made: 0 a roof on columns, 1 a frame round it, 2 a canopy on rods
int FrontOf(const FacilityLayout& layout) { return static_cast<int>(Mix(layout.seed, 0xF407u) % 3u); }

// An edge of the concourse's opening, `along` it from `from` to `to` in cells, its outside `side` of it
struct Edge
{
    bool alongX = false;
    int line = 0;
    int from = 0;
    int to = 0;
    int outside = 1;
    // Whether the opening goes on round the corner at each end (its edge turning away from it)
    bool roundFrom = false;
    bool roundTo = false;
};

template <typename In> std::vector<Edge> EdgesOf(int w, int d, In in)
{
    std::vector<Edge> edges;
    for (const bool alongX : {true, false})
    {
        const int lines = alongX ? d : w;
        const int length = alongX ? w : d;
        const auto at = [&](int i, int line) { return alongX ? in(i, line) : in(line, i); };
        for (int line = 0; line <= lines; ++line)
        {
            for (const int outside : {-1, 1})
            {
                // Open on the one side of the line, and not on the other
                const int open = outside > 0 ? line - 1 : line;
                const int shut = outside > 0 ? line : line - 1;
                int from = -1;
                for (int i = 0; i <= length; ++i)
                {
                    const bool here = i < length && at(i, open) && !at(i, shut);
                    if (here && from < 0)
                    {
                        from = i;
                    }
                    if (!here && from >= 0)
                    {
                        edges.push_back({alongX, line, from, i, outside, at(from - 1, shut), at(i, shut)});
                        from = -1;
                    }
                }
            }
        }
    }
    return edges;
}

struct Fitter
{
    const FacilityLayout& layout;
    FacilityMap::Blueprint& out;

    float Base(int floor) const { return layout.origin.y + static_cast<float>(floor) * kStorey; }
    float X(float cells) const { return layout.origin.x + cells * kCell; }
    float Z(float cells) const { return layout.origin.z + cells * kCell; }

    FacilityMap::Dressing& Put(Form form, Kind kind, const glm::vec3& centre, const glm::vec3& size, const glm::quat& turn = glm::quat(1.0f, 0.0f, 0.0f, 0.0f))
    {
        FacilityMap::Dressing dressing;
        dressing.form = form;
        dressing.kind = kind;
        dressing.centre = centre;
        dressing.size = size;
        dressing.rotation = turn;
        out.dressing.push_back(dressing);
        return out.dressing.back();
    }
    void Box(Kind kind, const glm::vec3& a, const glm::vec3& b)
    {
        Put(Form::Box, kind, (a + b) * 0.5f, glm::abs(b - a));
    }
    // A bar from one point to another
    void Rod(Kind kind, const glm::vec3& a, const glm::vec3& b, float thick)
    {
        const glm::vec3 way = b - a;
        const float length = glm::length(way);
        if (length < 0.01f)
        {
            return;
        }
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        const glm::vec3 to = way / length;
        const glm::vec3 axis = glm::cross(up, to);
        const float sine = glm::length(axis);
        const glm::quat turn = sine < 1.0e-4f ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f) : glm::angleAxis(std::atan2(sine, glm::dot(up, to)), axis / sine);
        Put(Form::Cylinder, kind, (a + b) * 0.5f, {thick, length, thick}, turn);
    }
    void Solid(const glm::vec3& a, const glm::vec3& b)
    {
        FacilityMap::Piece piece;
        piece.kind = Kind::Furniture;
        piece.centre = (a + b) * 0.5f;
        piece.size = glm::abs(b - a);
        out.pieces.push_back(piece);
    }

    bool Hole(int floor, int x, int z) const { return layout.Concourse(x, z) && layout.At(floor, x, z) == Cell::Void; }

    // A point by an edge: `a` along it in metres from the plan's corner, `away` out from the opening
    glm::vec3 By(const Edge& edge, float a, float y, float away) const
    {
        const float across = static_cast<float>(edge.line) * kCell + static_cast<float>(edge.outside) * away;
        return edge.alongX ? glm::vec3(layout.origin.x + a, y, layout.origin.z + across) : glm::vec3(layout.origin.x + across, y, layout.origin.z + a);
    }

    // The edges of the galleries and the bridges: what covers the slab's edge, and a rail
    void Galleries()
    {
        const int style = static_cast<int>(Mix(layout.seed, 0x5A11u) % 3u);
        for (int f = 1; f < layout.floors; ++f)
        {
            for (const Edge& edge : EdgesOf(layout.width, layout.depth, [&](int x, int z) { return Hole(f, x, z); }))
            {
                // None along the building's own wall
                const int past = edge.outside > 0 ? edge.line : edge.line - 1;
                const auto walked = [&](int i) { return edge.alongX ? layout.At(f, i, past) == Cell::Corridor : layout.At(f, past, i) == Cell::Corridor; };
                for (int i = edge.from; i < edge.to;)
                {
                    if (!walked(i))
                    {
                        ++i;
                        continue;
                    }
                    int end = i;
                    while (end < edge.to && walked(end))
                    {
                        ++end;
                    }
                    Rail(edge, f, i, end, style);
                    i = end;
                }
            }
        }
    }

    void Rail(const Edge& edge, int f, int from, int to, int style)
    {
        const float base = Base(f);
        const float a0 = static_cast<float>(from) * kCell;
        const float a1 = static_cast<float>(to) * kCell;
        const float drop = edge.alongX ? 0.0f : 0.004f;
        // Over the edge of the slab, standing up a hand's breadth from the floor
        const float trim = 0.03f;
        const float in0 = a0 + (edge.alongX || from != edge.from || edge.roundFrom ? 0.0f : trim);
        const float in1 = a1 - (edge.alongX || to != edge.to || edge.roundTo ? 0.0f : trim);
        const float out0 = in0 - (edge.alongX && from == edge.from && edge.roundFrom ? trim : 0.0f);
        const float out1 = in1 + (edge.alongX && to == edge.to && edge.roundTo ? trim : 0.0f);
        Box(Kind::Trim, By(edge, out0, base - kSlab - 0.03f + drop, -trim), By(edge, out1, base + 0.11f - drop, 0.0f));
        // The rail, in a little from the edge
        constexpr float kIn = 0.09f;
        const float b0 = a0 + (from == edge.from ? (edge.roundFrom ? -kIn : 0.0f) : 0.0f);
        const float b1 = a1 + (to == edge.to ? (edge.roundTo ? kIn : 0.0f) : 0.0f);
        const float turned0 = from == edge.from && !edge.roundFrom ? a0 - kIn : b0;
        const float turned1 = to == edge.to && !edge.roundTo ? a1 + kIn : b1;
        const float low0 = std::min(turned0, turned1);
        const float low1 = std::max(turned0, turned1);
        const int bays = std::max(1, static_cast<int>(std::round((low1 - low0) / 1.5f)));
        const auto at = [&](int k) { return low0 + (low1 - low0) * static_cast<float>(k) / static_cast<float>(bays); };
        for (int k = 0; k <= bays; ++k)
        {
            // The post at a corner is the one along x's
            if (!edge.alongX && ((k == 0 && from == edge.from) || (k == bays && to == edge.to)))
            {
                continue;
            }
            const float a = at(k);
            Box(Kind::DarkSteel, By(edge, a - 0.025f, base, kIn - 0.025f), By(edge, a + 0.025f, base + kRailHigh - 0.02f, kIn + 0.025f));
        }
        Rod(Kind::Steel, By(edge, low0, base + kRailHigh, kIn), By(edge, low1, base + kRailHigh, kIn), 0.055f);
        for (const float a : {low0, low1})
        {
            Put(Form::Ball, Kind::Steel, By(edge, a, base + kRailHigh, kIn), glm::vec3(0.064f));
        }
        if (style == 0)
        {
            for (int k = 1; k <= 4; ++k)
            {
                const float y = base + 0.1f + static_cast<float>(k) * 0.185f;
                Rod(Kind::Steel, By(edge, low0, y, kIn), By(edge, low1, y, kIn), 0.018f);
            }
        }
        else
        {
            for (int k = 0; k < bays; ++k)
            {
                const float p0 = at(k) + 0.06f;
                const float p1 = at(k + 1) - 0.06f;
                if (style == 1)
                {
                    Glass(By(edge, p0, base + 0.16f, kIn), By(edge, p1, base + 0.98f, kIn), edge.alongX, 0.014f);
                    continue;
                }
                // Sheet steel
                Box(Kind::Accent, By(edge, p0, base + 0.16f, kIn - 0.012f), By(edge, p1, base + 0.94f, kIn + 0.012f));
            }
        }
        Solid(By(edge, low0, base, kIn - 0.04f), By(edge, low1, base + kRailHigh + 0.02f, kIn + 0.04f));
    }

    MeshData m_glass;
    void Quad(MeshData& mesh, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, bool alongAc)
    {
        const auto face = [&](const glm::vec3& p, const glm::vec3& q, const glm::vec3& r)
        {
            const glm::vec3 normal = glm::normalize(glm::cross(q - p, r - p));
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (const glm::vec3& v : {p, q, r})
            {
                mesh.vertices.push_back(MeshVertex{v, normal, {v.x, v.z}});
            }
            mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
        };
        if (alongAc)
        {
            face(a, b, c);
            face(a, c, d);
            return;
        }
        face(a, b, d);
        face(b, c, d);
    }
    // An upright sheet, both its faces
    void Glass(const glm::vec3& lo, const glm::vec3& hi, bool alongX, float thick)
    {
        const glm::vec3 half = (alongX ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f)) * (thick * 0.5f);
        const glm::vec3 a{lo.x, lo.y, lo.z};
        const glm::vec3 b{hi.x, lo.y, hi.z};
        const glm::vec3 c{hi.x, hi.y, hi.z};
        const glm::vec3 d{lo.x, hi.y, lo.z};
        const float way = glm::dot(glm::cross(b - a, c - a), half) > 0.0f ? 1.0f : -1.0f;
        Quad(m_glass, a + half * way, b + half * way, c + half * way, d + half * way, true);
        Quad(m_glass, d - half * way, c - half * way, b - half * way, a - half * way, true);
    }

    // Under the galleries' edges, from the ground to the roof
    void Columns()
    {
        const auto gallery = [&](int x, int z)
        {
            for (int f = 0; f < layout.floors; ++f)
            {
                if (!layout.Concourse(x, z) || layout.At(f, x, z) != Cell::Corridor)
                {
                    return false;
                }
            }
            return true;
        };
        const auto put = [&](const glm::vec2& at)
        {
            const glm::vec2 cells = (at - glm::vec2(layout.origin.x, layout.origin.z)) / kCell;
            // None in a doorway's way
            const bool blocks = std::any_of(layout.exits.begin(), layout.exits.end(), [&](const FacilityLayout::Exit& exit)
                                            { return glm::distance(glm::vec2(exit.cell) + glm::vec2(0.5f), cells) < 1.2f; });
            if (blocks || std::any_of(m_columns.begin(), m_columns.end(), [&](const glm::vec2& other) { return glm::distance(other, at) < 4.5f; }))
            {
                return;
            }
            m_columns.push_back(at);
            for (int f = 0; f < layout.floors; ++f)
            {
                const glm::vec3 foot{at.x, Base(f), at.y};
                Put(Form::Cylinder, Kind::Kit, foot + glm::vec3(0.0f, kClear * 0.5f, 0.0f), {kColumnWide, kClear, kColumnWide});
                Put(Form::Cylinder, Kind::DarkSteel, foot + glm::vec3(0.0f, 0.06f, 0.0f), {kColumnWide + 0.12f, 0.12f, kColumnWide + 0.12f});
                Put(Form::Cylinder, Kind::DarkSteel, foot + glm::vec3(0.0f, kClear - 0.05f, 0.0f), {kColumnWide + 0.16f, 0.1f, kColumnWide + 0.16f});
                Solid(foot - glm::vec3(0.14f, 0.0f, 0.14f), foot + glm::vec3(0.14f, kClear, 0.14f));
            }
        };
        const std::vector<Edge> edges = EdgesOf(layout.width, layout.depth, [&](int x, int z) { return layout.Skylit(x, z); });
        for (const Edge& edge : edges)
        {
            const int past = edge.outside > 0 ? edge.line : edge.line - 1;
            for (int i = edge.from; i <= edge.to; i += 3)
            {
                const auto on = [&](int c) { return edge.alongX ? gallery(c, past) : gallery(past, c); };
                if (on(i) && on(i - 1))
                {
                    const glm::vec3 at = By(edge, static_cast<float>(i) * kCell, 0.0f, kColumnIn);
                    put({at.x, at.z});
                }
            }
        }
    }
    std::vector<glm::vec2> m_columns;

    // The glass over it all, its bars and the upstand round it
    void Roof()
    {
        const float roof = Base(layout.floors);
        const auto lit = [&](int x, int z) { return layout.Skylit(x, z); };
        for (const Edge& edge : EdgesOf(layout.width, layout.depth, lit))
        {
            const float a0 = static_cast<float>(edge.from) * kCell;
            const float a1 = static_cast<float>(edge.to) * kCell;
            const float drop = edge.alongX ? 0.0f : 0.005f;
            const float b0 = edge.roundFrom ? (edge.alongX ? a0 - 0.01f : a0 + kKerbWide) : (edge.alongX ? a0 - kKerbWide : a0);
            const float b1 = edge.roundTo ? (edge.alongX ? a1 + 0.01f : a1 - kKerbWide) : (edge.alongX ? a1 + kKerbWide : a1);
            FacilityMap::Piece kerb;
            kerb.kind = Kind::Cladding;
            // Out past the edge of what it stands on
            const glm::vec3 a = By(edge, b0, roof - kSlab - 0.012f + drop, -0.015f - drop);
            const glm::vec3 b = By(edge, b1, roof + kKerbHigh - drop, kKerbWide);
            kerb.centre = (a + b) * 0.5f;
            kerb.size = glm::abs(b - a);
            out.pieces.push_back(kerb);
        }
        const int w = layout.width * 2;
        const int d = layout.depth * 2;
        MeshData& glass = m_glass;
        MeshData bars;
        const Ridges ridges = RidgesOf(layout);
        const auto point = [&](int i, int j)
        {
            return glm::vec3(layout.origin.x + static_cast<float>(i) * kPane, roof + ridges.Over({static_cast<float>(i) * 0.5f, static_cast<float>(j) * 0.5f}), layout.origin.z + static_cast<float>(j) * kPane);
        };
        const auto pane = [&](int i, int j) { return i >= 0 && j >= 0 && i < w && j < d && lit(i / 2, j / 2); };
        const auto bar = [&](const glm::vec3& a, const glm::vec3& b, float wide, float deep)
        {
            const glm::vec3 way = b - a;
            const float length = glm::length(way);
            const glm::vec3 y = way / length;
            const glm::vec3 x = glm::normalize(glm::cross(y, glm::vec3(0.0f, 1.0f, 0.0f)));
            const glm::vec3 z = glm::cross(x, y);
            glm::mat4 turn(1.0f);
            turn[0] = glm::vec4(x, 0.0f);
            turn[1] = glm::vec4(y, 0.0f);
            turn[2] = glm::vec4(z, 0.0f);
            // Under the glass, a little of it over
            turn[3] = glm::vec4((a + b) * 0.5f - glm::vec3(0.0f, deep * 0.5f - 0.025f, 0.0f), 1.0f);
            bars.Append(Primitives::Box({wide, length + 0.02f, deep}), turn);
        };
        for (int j = 0; j <= d; ++j)
        {
            for (int i = 0; i <= w; ++i)
            {
                if (pane(i, j))
                {
                    const glm::vec3 p00 = point(i, j);
                    const glm::vec3 p10 = point(i + 1, j);
                    const glm::vec3 p11 = point(i + 1, j + 1);
                    const glm::vec3 p01 = point(i, j + 1);
                    const bool along = std::abs(p00.y - p11.y) >= std::abs(p10.y - p01.y);
                    Quad(glass, p00, p01, p11, p10, along);
                    const glm::vec3 under{0.0f, 0.012f, 0.0f};
                    Quad(glass, p00 - under, p10 - under, p11 - under, p01 - under, along);
                }
                // Along the gutters and the ridges, and down the slopes between them
                const auto gutter = [](int line) { return line % 2 == 0; };
                if (pane(i, j) && (ridges.alongX ? pane(i, j - 1) : pane(i - 1, j)))
                {
                    const bool low = gutter(ridges.alongX ? j : i);
                    bar(point(i, j), ridges.alongX ? point(i + 1, j) : point(i, j + 1), low ? 0.12f : 0.07f, low ? 0.2f : 0.1f);
                }
                const glm::ivec2 before = ridges.alongX ? glm::ivec2(i - 1, j) : glm::ivec2(i, j - 1);
                const bool here = pane(i, j);
                const bool there = pane(before.x, before.y);
                if (here || there)
                {
                    const glm::vec3 a = point(i, j);
                    const glm::vec3 b = ridges.alongX ? point(i, j + 1) : point(i + 1, j);
                    bar(a, b, here && there ? 0.05f : 0.07f, 0.08f);
                    if (here != there)
                    {
                        // Its end closed with an upright pane
                        const glm::vec3 foot = a.y < b.y ? glm::vec3(b.x, a.y, b.z) : glm::vec3(a.x, b.y, a.z);
                        for (const float side : {-0.006f, 0.006f})
                        {
                            const glm::vec3 off = (ridges.alongX ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f)) * side;
                            const bool turn = glm::dot(glm::cross(b - a, foot - a), off) < 0.0f;
                            const auto first = static_cast<uint32_t>(glass.vertices.size());
                            for (const glm::vec3& v : {a + off, turn ? foot + off : b + off, turn ? b + off : foot + off})
                            {
                                glass.vertices.push_back(MeshVertex{v, off / 0.006f, {v.x + v.z, v.y}});
                            }
                            glass.indices.insert(glass.indices.end(), {first, first + 1, first + 2});
                        }
                    }
                }
            }
        }
        out.shapes.push_back({Kind::Glass, std::move(m_glass), true});
        m_glass = {};
        out.shapes.push_back({Kind::Trim, std::move(bars), false});
    }

    // The boards over the units' doors onto the concourse
    void Boards()
    {
        using P = FacilityLayout::Purpose;
        for (const FacilityLayout::Door& door : layout.doors)
        {
            if (door.room < 0)
            {
                continue;
            }
            const glm::ivec2 a = door.cell;
            const glm::ivec2 b = a + (door.side == 0 ? glm::ivec2(1, 0) : glm::ivec2(0, 1));
            const bool fromA = layout.RoomAt(door.floor, b.x, b.y) == door.room;
            const glm::ivec2 near = fromA ? a : b;
            if (!layout.Concourse(near.x, near.y))
            {
                continue;
            }
            const FacilityLayout::Room& room = layout.rooms[static_cast<size_t>(door.room)];
            if (room.purpose == P::Washroom || room.purpose == P::Plant || room.purpose == P::Quarters || room.purpose == P::Servers)
            {
                continue;
            }
            std::string text = room.purpose == P::Shop ? "STORES" : room.purpose == P::Assembly ? "SHIPYARD" : FacilityMap::RoomName(room);
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            const glm::vec3 facing = (door.side == 0 ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f)) * (fromA ? -1.0f : 1.0f);
            const glm::vec3 middle = door.side == 0 ? glm::vec3(X(static_cast<float>(a.x + 1)), Base(door.floor), Z(static_cast<float>(a.y) + 0.5f))
                                                    : glm::vec3(X(static_cast<float>(a.x) + 0.5f), Base(door.floor), Z(static_cast<float>(a.y + 1)));
            const glm::quat turn = glm::angleAxis(std::atan2(-facing.x, -facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
            constexpr float kLetters = 0.3f;
            const float wide = std::clamp(Lettering::Width(text, kLetters) + 0.5f, 2.2f, 4.6f);
            const glm::vec3 at = middle + facing * (FacilitySpec::kHalfWall + 0.03f) + glm::vec3(0.0f, 2.67f, 0.0f);
            Put(Form::Box, Kind::DarkPlastic, at, {wide, 0.5f, 0.058f}, turn);
            for (const float edge : {-0.262f, 0.262f})
            {
                Put(Form::Box, Kind::Accent, at + glm::vec3(0.0f, edge, 0.0f), {wide, 0.024f, 0.074f}, turn);
            }
            FacilityMap::Dressing& words = Put(Form::Text, Kind::LitLetters, at + facing * 0.031f, {Lettering::Width(text, kLetters), kLetters, 0.0f}, turn);
            words.text = text;
        }
    }

    // What holds the lamps up under the glass
    void Pendants()
    {
        const Ridges ridges = RidgesOf(layout);
        for (const FacilityLayout::Lamp& lamp : layout.lamps)
        {
            const glm::ivec2 cell(glm::floor(lamp.at));
            if (lamp.floor + 1 != layout.floors || !layout.Skylit(cell.x, cell.y))
            {
                continue;
            }
            const float low = Base(lamp.floor) + kClear - 0.05f;
            const float high = Base(layout.floors) + ridges.Over(lamp.at) - 0.06f;
            for (const float side : {-0.4f, 0.4f})
            {
                Rod(Kind::DarkSteel, {X(lamp.at.x) + side, low, Z(lamp.at.y)}, {X(lamp.at.x) + side * 0.02f, high, Z(lamp.at.y)}, 0.016f);
            }
        }
    }

    // Round the main way in, up the whole front
    void WayIn()
    {
        const Board board = NameBoard(layout);
        if (!board.there)
        {
            return;
        }
        const glm::vec3 along{board.facing.z, 0.0f, -board.facing.x};
        const float ground = Base(layout.ground);
        const float roof = Base(layout.floors);
        const glm::vec3 foot = board.at - board.facing * 0.32f - glm::vec3(0.0f, board.at.y - ground, 0.0f);
        const float half = board.size.x * 0.5f + 0.5f;
        const glm::quat turn = glm::angleAxis(std::atan2(-board.facing.x, -board.facing.z), glm::vec3(0.0f, 1.0f, 0.0f));
        const auto box = [&](Kind kind, float a0, float a1, float y0, float y1, float out0, float out1, bool solid)
        {
            const glm::vec3 at = foot + along * ((a0 + a1) * 0.5f) + board.facing * ((out0 + out1) * 0.5f) + glm::vec3(0.0f, (y0 + y1) * 0.5f, 0.0f);
            const glm::vec3 size{a1 - a0, y1 - y0, out1 - out0};
            Put(Form::Box, kind, at, size, turn);
            if (solid)
            {
                const glm::vec3 reach = glm::abs(along) * size.x + glm::abs(board.facing) * size.z + glm::vec3(0.0f, size.y, 0.0f);
                Solid(at - reach * 0.5f, at + reach * 0.5f);
            }
        };
        const float top = roof - ground;
        // The board
        box(Kind::Trim, -half, half, board.at.y - ground - board.size.y * 0.5f - 0.15f, board.at.y - ground + board.size.y * 0.5f + 0.15f, -0.02f, 0.3f, true);
        const int style = FrontOf(layout);
        if (style == 0)
        {
            // Tall columns, a roof out over the way in
            constexpr float kOut = kPorchOut - 0.5f;
            box(Kind::Kit, -half - 0.6f, half + 0.6f, top - 1.0f, top - 0.62f, 0.01f, kPorchOut, true);
            box(Kind::Accent, -half - 0.62f, half + 0.62f, top - 1.06f, top - 0.56f, kOut + 0.5f, kOut + 0.56f, false);
            const int count = std::max(4, static_cast<int>(std::round(half * 2.0f / 3.6f)) + 1) & ~1;
            for (int k = 0; k < count; ++k)
            {
                const float a = glm::mix(-half, half, static_cast<float>(k) / static_cast<float>(count - 1));
                const glm::vec3 at = foot + along * a + board.facing * kOut;
                const float high = top - 1.0f;
                Put(Form::Cylinder, Kind::Kit, at + glm::vec3(0.0f, high * 0.5f, 0.0f), {0.5f, high, 0.5f});
                Put(Form::Cylinder, Kind::Trim, at + glm::vec3(0.0f, 0.2f, 0.0f), {0.72f, 0.4f, 0.72f});
                Solid(at - glm::vec3(0.23f, 0.0f, 0.23f), at + glm::vec3(0.23f, high, 0.23f));
            }
        }
        else if (style == 1)
        {
            // A frame standing out round the glass
            const float deep = 1.6f;
            box(Kind::Accent, -half - 0.7f, -half, -0.1f, top + 0.05f, 0.01f, deep, true);
            box(Kind::Accent, half, half + 0.7f, -0.1f, top + 0.05f, 0.01f, deep, true);
            box(Kind::Accent, -half, half, top - 0.65f, top + 0.045f, 0.01f, deep - 0.005f, true);
        }
        else
        {
            // A deep canopy hung on rods, the doors under it
            constexpr float kOut = kHungOut;
            box(Kind::Trim, -half, half, 3.0f, 3.25f, 0.01f, kOut, true);
            box(Kind::Accent, -half - 0.02f, half + 0.02f, 2.94f, 3.31f, kOut, kOut + 0.05f, false);
            for (const float a : {-half + 0.6f, 0.0f, half - 0.6f})
            {
                const glm::vec3 at = foot + along * a;
                Rod(Kind::Trim, at + board.facing * (kOut - 0.3f) + glm::vec3(0.0f, 3.25f, 0.0f), at + board.facing * 0.02f + glm::vec3(0.0f, 5.6f, 0.0f), 0.07f);
            }
        }
    }
};

} // namespace

Canopy FrontCanopy(const FacilityLayout& layout)
{
    Canopy canopy;
    const Board board = NameBoard(layout);
    const int style = FrontOf(layout);
    if (!board.there || style == 1)
    {
        return canopy;
    }
    canopy.there = true;
    const float half = board.size.x * 0.5f + (style == 0 ? 1.1f : 0.5f);
    const glm::vec2 out{board.facing.x, board.facing.z};
    const glm::vec2 along{out.y, -out.x};
    const glm::vec2 foot = glm::vec2(board.at.x, board.at.z) - out * 0.32f;
    const glm::vec2 a = foot - along * half;
    const glm::vec2 b = foot + along * half + out * (style == 0 ? kPorchOut : kHungOut);
    canopy.rect = {glm::min(a, b), glm::max(a, b)};
    canopy.under = style == 0 ? static_cast<float>(layout.floors - layout.ground) * FacilityLayout::kStorey - 1.0f : 3.0f;
    return canopy;
}

float Ridges::Over(const glm::vec2& at) const
{
    const float across = alongX ? at.y : at.x;
    return kKerbHigh + rise * (1.0f - std::abs(2.0f * (across - std::floor(across)) - 1.0f));
}

Ridges RidgesOf(const FacilityLayout& layout)
{
    glm::ivec2 lo{layout.width, layout.depth};
    glm::ivec2 hi{-1};
    for (int z = 0; z < layout.depth; ++z)
    {
        for (int x = 0; x < layout.width; ++x)
        {
            if (layout.Skylit(x, z))
            {
                lo = glm::min(lo, glm::ivec2(x, z));
                hi = glm::max(hi, glm::ivec2(x, z));
            }
        }
    }
    static constexpr float kRises[] = {0.55f, 0.85f, 1.2f};
    // Across the shorter way of it
    return {hi.x - lo.x < hi.y - lo.y, kRises[Mix(layout.seed, 0x7A41u) % 3u]};
}

Board NameBoard(const FacilityLayout& layout)
{
    Board board;
    if (layout.concourse.empty() || layout.exits.empty())
    {
        return board;
    }
    const FacilityLayout::Exit& exit = layout.exits.front();
    const bool alongX = exit.side >= 2;
    const auto hall = [&](int i) { return alongX ? layout.Concourse(i, exit.cell.y) : layout.Concourse(exit.cell.x, i); };
    int from = alongX ? exit.cell.x : exit.cell.y;
    int to = from;
    if (!hall(from))
    {
        return board;
    }
    while (hall(from - 1))
    {
        --from;
    }
    while (hall(to + 1))
    {
        ++to;
    }
    constexpr float kPast = FacilitySpec::kShellThickness + FacilitySpec::kCladding - FacilitySpec::kHalfWall;
    const float out = exit.side % 2 == 0 ? -1.0f : 1.0f;
    const float line = static_cast<float>((alongX ? exit.cell.y : exit.cell.x) + (exit.side % 2)) * kCell + out * (kPast + 0.32f);
    const float middle = static_cast<float>(from + to + 1) * 0.5f * kCell;
    board.there = true;
    board.facing = alongX ? glm::vec3(0.0f, 0.0f, out) : glm::vec3(out, 0.0f, 0.0f);
    board.size = {static_cast<float>(to - from + 1) * kCell - 1.0f, 1.5f};
    const float y = layout.origin.y + static_cast<float>(layout.floors) * kStorey + 1.05f;
    board.at = alongX ? glm::vec3(layout.origin.x + middle, y, layout.origin.z + line) : glm::vec3(layout.origin.x + line, y, layout.origin.z + middle);
    return board;
}

std::vector<Part> Parts(const FacilityLayout& layout)
{
    std::vector<Part> parts;
    std::vector<uint8_t> used(static_cast<size_t>(layout.width * layout.depth), 0);
    for (int z = 0; z < layout.depth; ++z)
    {
        for (int x = 0; x < layout.width; ++x)
        {
            const int high = layout.Height(x, z);
            const auto free = [&](int cx, int cz) { return cx < layout.width && cz < layout.depth && layout.Height(cx, cz) == high && used[static_cast<size_t>(cz * layout.width + cx)] == 0; };
            if (high <= 0 || !free(x, z))
            {
                continue;
            }
            int x1 = x;
            while (free(x1 + 1, z))
            {
                ++x1;
            }
            int z1 = z;
            const auto row = [&](int cz)
            {
                for (int cx = x; cx <= x1; ++cx)
                {
                    if (!free(cx, cz))
                    {
                        return false;
                    }
                }
                return true;
            };
            while (row(z1 + 1))
            {
                ++z1;
            }
            for (int cz = z; cz <= z1; ++cz)
            {
                for (int cx = x; cx <= x1; ++cx)
                {
                    used[static_cast<size_t>(cz * layout.width + cx)] = 1;
                }
            }
            parts.push_back({{x, z, x1 + 1, z1 + 1}, high});
        }
    }
    return parts;
}

void Draw(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    if (layout.concourse.empty())
    {
        return;
    }
    Fitter fitter{layout, out, {}, {}};
    fitter.Galleries();
    fitter.Columns();
    fitter.Roof();
    fitter.Boards();
    fitter.Pendants();
    fitter.WayIn();
}

} // namespace FacilityMall
} // namespace pred
