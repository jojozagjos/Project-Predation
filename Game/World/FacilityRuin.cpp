#include "Game/World/FacilityRuin.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace pred
{
namespace FacilityRuin
{
namespace
{
using Kind = FacilityMap::Piece::Kind;
constexpr float kCell = FacilityLayout::kCell;
constexpr float kStorey = FacilityLayout::kStorey;
constexpr float kSlab = FacilityLayout::kSlab;
// Where the outside wall stands about the line of its cells
constexpr float kHalfWall = FacilitySpec::kHalfWall;
constexpr float kShell = FacilitySpec::kShellThickness;
constexpr float kCladding = FacilitySpec::kCladding;
constexpr float kReach = kShell + kCladding - kHalfWall;

uint32_t Mix(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2));
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return h;
}

float Hash01(uint32_t seed, uint32_t n)
{
    return static_cast<float>(Mix(seed, n) & 0xFFFFFFu) / static_cast<float>(0x1000000u);
}

// Smooth noise along a line, 0 to 1
float Noise(uint32_t seed, float x)
{
    const float f = std::floor(x);
    const float t = x - f;
    const auto i = static_cast<uint32_t>(static_cast<int32_t>(f) + 0x40000000);
    return glm::mix(Hash01(seed, i), Hash01(seed, i + 1u), t * t * (3.0f - 2.0f * t));
}

// As concrete breaks along a line: straight from one place to the next, 0 to 1
float Jag(uint32_t seed, float x)
{
    const float f = std::floor(x);
    const auto i = static_cast<uint32_t>(static_cast<int32_t>(f) + 0x40000000);
    // Not evenly apart
    const auto at = [&](uint32_t n) { return 0.7f * (Hash01(seed + 5u, n) - 0.5f); };
    const float t = x - f;
    const uint32_t from = t < at(i) + 0.5f ? i - 1u : i;
    const float a = (from == i ? 0.5f : -0.5f) + at(from);
    const float b = (from == i ? 1.5f : 0.5f) + at(from + 1u);
    return glm::mix(Hash01(seed, from), Hash01(seed, from + 1u), std::clamp((t - a) / std::max(b - a, 0.05f), 0.0f, 1.0f));
}

// Over a plane
float Noise(uint32_t seed, glm::vec2 p)
{
    const glm::vec2 f = glm::floor(p);
    const glm::vec2 t = p - f;
    const glm::vec2 s = t * t * (3.0f - 2.0f * t);
    const auto ix = static_cast<uint32_t>(static_cast<int32_t>(f.x) + 0x40000000);
    const auto iz = static_cast<uint32_t>(static_cast<int32_t>(f.y) + 0x40000000);
    const auto at = [&](uint32_t x, uint32_t z) { return Hash01(Mix(seed, x), z); };
    return glm::mix(glm::mix(at(ix, iz), at(ix + 1u, iz), s.x), glm::mix(at(ix, iz + 1u), at(ix + 1u, iz + 1u), s.x), s.y);
}

// A triangle facing `outward`
void Tri(MeshData& mesh, glm::vec3 a, glm::vec3 b, glm::vec3 c, const glm::vec3& outward, uint32_t colour = 0xffffffffu)
{
    glm::vec3 n = glm::cross(b - a, c - a);
    const float length = glm::length(n);
    if (length < 1.0e-7f)
    {
        return;
    }
    n /= length;
    if (glm::dot(n, outward) < 0.0f)
    {
        std::swap(b, c);
        n = -n;
    }
    const glm::vec3 m = glm::abs(n);
    const auto uv = [&](const glm::vec3& p) { return m.y >= m.x && m.y >= m.z ? glm::vec2(p.x, p.z) : m.x >= m.z ? glm::vec2(p.z, p.y) : glm::vec2(p.x, p.y); };
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& p : {a, b, c})
    {
        MeshVertex vertex;
        vertex.position = p;
        vertex.normal = n;
        vertex.uv = uv(p);
        vertex.color = colour;
        mesh.vertices.push_back(vertex);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1u, base + 2u});
}

void Quad(MeshData& mesh, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, const glm::vec3& outward, uint32_t colour = 0xffffffffu)
{
    Tri(mesh, a, b, c, outward, colour);
    Tri(mesh, a, c, d, outward, colour);
}

// The rooms' old paint, room by room
uint32_t Painted(uint32_t key)
{
    static constexpr uint32_t kPaints[6] = {0xffc6d2d6u, 0xffb0c2aau, 0xffc4b49au, 0xff9cbcccu, 0xffdadcdcu, 0xffa8aeb8u};
    return kPaints[Mix(key, 77u) % 6u];
}

// Broken faces: every edge longer than `fine` split, and what is split pushed about, the same at the same place so that nothing opens
void Fracture(MeshData& mesh, uint32_t seed, float fine, float rough)
{
    std::vector<glm::vec3> corners;
    std::vector<uint32_t> colours;
    corners.reserve(mesh.indices.size());
    for (const uint32_t index : mesh.indices)
    {
        corners.push_back(mesh.vertices[index].position);
        colours.push_back(mesh.vertices[index].color);
    }
    for (int pass = 0; pass < 5; ++pass)
    {
        std::vector<glm::vec3> next;
        std::vector<uint32_t> paint;
        next.reserve(corners.size() * 2);
        bool split = false;
        for (size_t i = 0; i + 2 < corners.size(); i += 3)
        {
            const glm::vec3 p[3] = {corners[i], corners[i + 1], corners[i + 2]};
            const auto add = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c)
            {
                next.insert(next.end(), {a, b, c});
                paint.insert(paint.end(), 3, colours[i]);
            };
            // Its longest edge, halved
            int longest = 0;
            float most = 0.0f;
            for (int e = 0; e < 3; ++e)
            {
                const float length = glm::distance(p[e], p[(e + 1) % 3]);
                if (length > most + 1.0e-5f)
                {
                    most = length;
                    longest = e;
                }
            }
            bool cut[3];
            int cuts = 0;
            for (int e = 0; e < 3; ++e)
            {
                cut[e] = glm::distance(p[e], p[(e + 1) % 3]) > fine;
                cuts += cut[e] ? 1 : 0;
            }
            if (cuts == 0)
            {
                add(p[0], p[1], p[2]);
                continue;
            }
            split = true;
            const auto middle = [&](int e) { return (p[e] + p[(e + 1) % 3]) * 0.5f; };
            if (cuts == 3)
            {
                add(p[0], middle(0), middle(2));
                add(middle(0), p[1], middle(1));
                add(middle(2), middle(1), p[2]);
                add(middle(0), middle(1), middle(2));
                continue;
            }
            const glm::vec3 a = p[longest];
            const glm::vec3 b = p[(longest + 1) % 3];
            const glm::vec3 c = p[(longest + 2) % 3];
            const glm::vec3 ab = (a + b) * 0.5f;
            const bool bc = cut[(longest + 1) % 3];
            const bool ca = cut[(longest + 2) % 3];
            if (bc)
            {
                const glm::vec3 m = (b + c) * 0.5f;
                add(ab, b, m);
                add(ab, m, c);
            }
            else
            {
                add(ab, b, c);
            }
            if (ca)
            {
                const glm::vec3 m = (c + a) * 0.5f;
                add(ab, c, m);
                add(ab, m, a);
            }
            else
            {
                add(ab, c, a);
            }
        }
        corners.swap(next);
        colours.swap(paint);
        if (!split)
        {
            break;
        }
    }
    const auto push = [&](const glm::vec3& at)
    {
        glm::vec3 off{0.0f};
        for (int octave = 0; octave < 2; ++octave)
        {
            const float often = octave == 0 ? 5.0f : 14.0f;
            const float much = octave == 0 ? 1.0f : 0.55f;
            const auto part = [&](uint32_t n) { return Noise(seed + n, {at.x * often + at.y * often * 0.83f, at.z * often - at.y * often * 0.61f}) - 0.5f; };
            off += glm::vec3(part(1u), part(2u), part(3u)) * (2.0f * much);
        }
        return at + off * rough;
    };
    mesh.vertices.clear();
    mesh.indices.clear();
    for (size_t i = 0; i + 2 < corners.size(); i += 3)
    {
        const glm::vec3 a = push(corners[i]);
        const glm::vec3 b = push(corners[i + 1]);
        const glm::vec3 c = push(corners[i + 2]);
        const glm::vec3 across = glm::cross(b - a, c - a);
        if (glm::length(across) < 1.0e-8f)
        {
            continue;
        }
        const glm::vec3 normal = glm::normalize(across);
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const glm::vec3& p : {a, b, c})
        {
            MeshVertex vertex;
            vertex.position = p;
            vertex.normal = normal;
            vertex.color = colours[i];
            mesh.vertices.push_back(vertex);
        }
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2});
    }
}

struct Builder
{
    const FacilityLayout& layout;
    FacilityMap::Blueprint& out;
    const FacilityLayout::Ruin& ruin;
    uint32_t seed = 0;
    float ground = 0.0f;
    MeshData concrete; // what broke
    MeshData inside;   // the stumps' inside faces, in the walls' paint
    MeshData skin;     // their cladding
    MeshData floor;
    MeshData roofs;
    MeshData under;    // the undersides of those
    MeshData heaps;    // the rubble heaped up
    MeshData chunks;   // and lying about
    MeshData shards;   // cladding torn off
    MeshData grit;     // the smallest of it
    MeshData bare;     // the wall under its plaster
    MeshData beams;
    std::vector<glm::vec2> doors;
    uint32_t draws = 0;

    float Roll(float low, float high) { return low + (high - low) * Hash01(seed ^ 0x52D1u, draws++); }
    float X(float cells) const { return layout.origin.x + cells * kCell; }
    float Z(float cells) const { return layout.origin.z + cells * kCell; }
    bool Ruined(int x, int z) const { return ruin.Height(x, z) > 0; }
    bool Standing(int x, int z) const { return layout.Height(x, z) > 0; }
    bool Open(int x, int z) const { return !Ruined(x, z) && !Standing(x, z); }
    static glm::vec3 At(bool alongX, float along, float y, float across) { return alongX ? glm::vec3(along, y, across) : glm::vec3(across, y, along); }

    // How far a place is from what still stands, in cells (to four)
    float FromStanding(glm::vec2 cells) const
    {
        float nearest = 4.0f;
        for (int z = ruin.min.y - 4; z <= ruin.max.y + 4; ++z)
        {
            for (int x = ruin.min.x - 4; x <= ruin.max.x + 4; ++x)
            {
                if (Standing(x, z))
                {
                    const glm::vec2 lo{static_cast<float>(x), static_cast<float>(z)};
                    nearest = std::min(nearest, glm::distance(cells, glm::clamp(cells, lo, lo + glm::vec2(1.0f))));
                }
            }
        }
        return nearest;
    }
    float FromDoor(glm::vec2 at) const
    {
        float nearest = 1.0e9f;
        for (const glm::vec2& door : doors)
        {
            nearest = std::min(nearest, glm::distance(door, at));
        }
        return nearest;
    }

    // A steel bar out of what broke
    void Bar(const glm::vec3& foot, const glm::vec3& way, float length)
    {
        FacilityMap::Dressing bar;
        bar.form = FacilityMap::Dressing::Form::Cylinder;
        bar.kind = Kind::DarkSteel;
        bar.centre = foot + way * (length * 0.5f);
        bar.size = {0.018f, length, 0.018f};
        bar.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(way));
        out.dressing.push_back(bar);
    }

    // A chunk of broken concrete, about `size` across, flattish
    void Chunk(MeshData& mesh, const glm::vec3& at, const glm::vec3& size)
    {
        Chunk(mesh, at, size, glm::angleAxis(Roll(0.0f, glm::two_pi<float>()), glm::vec3(0.0f, 1.0f, 0.0f)) *
                                  glm::angleAxis(Roll(-0.25f, 0.25f), glm::vec3(1.0f, 0.0f, 0.0f)) * glm::angleAxis(Roll(-0.2f, 0.2f), glm::vec3(0.0f, 0.0f, 1.0f)));
    }

    void Chunk(MeshData& mesh, const glm::vec3& at, const glm::vec3& size, const glm::quat& turn)
    {
        glm::vec3 corner[8];
        float lowest = 1.0e9f;
        for (int i = 0; i < 8; ++i)
        {
            const glm::vec3 sign{(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f};
            const glm::vec3 pushed = sign * size * 0.5f * glm::vec3(Roll(0.55f, 1.2f), Roll(0.5f, 1.2f), Roll(0.55f, 1.2f));
            corner[i] = turn * pushed;
            lowest = std::min(lowest, corner[i].y);
        }
        for (glm::vec3& c : corner)
        {
            c += at - glm::vec3(0.0f, lowest + std::min(0.03f, size.y * 0.25f), 0.0f);
        }
        const int faces[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        const glm::vec3 normals[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
        for (int f = 0; f < 6; ++f)
        {
            Quad(mesh, corner[faces[f][0]], corner[faces[f][1]], corner[faces[f][2]], corner[faces[f][3]], turn * normals[f]);
        }
    }

    // A straight run of edges of the ruin's cells, all of one kind
    struct Run
    {
        int side = 0;
        int line = 0;
        int from = 0;
        int to = 0;
    };
    glm::ivec2 Cell(const Run& run, int along) const { return run.side >= 2 ? glm::ivec2(along, run.line) : glm::ivec2(run.line, along); }
    glm::ivec2 Past(const Run& run, int along) const
    {
        static const glm::ivec2 steps[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        return Cell(run, along) + steps[run.side];
    }
    std::vector<Run> Runs(bool free) const
    {
        std::vector<Run> runs;
        for (int side = 0; side < 4; ++side)
        {
            const bool alongX = side >= 2;
            const int lines0 = alongX ? ruin.min.y : ruin.min.x;
            const int lines1 = alongX ? ruin.max.y : ruin.max.x;
            const int along0 = alongX ? ruin.min.x : ruin.min.y;
            const int along1 = alongX ? ruin.max.x : ruin.max.y;
            for (int line = lines0; line <= lines1; ++line)
            {
                Run run{side, line, -1, -1};
                for (int along = along0; along <= along1 + 1; ++along)
                {
                    bool is = false;
                    if (along <= along1)
                    {
                        const glm::ivec2 c = Cell(run, along);
                        const glm::ivec2 p = Past(run, along);
                        is = Ruined(c.x, c.y) && !Ruined(p.x, p.y) && (free ? !Standing(p.x, p.y) : Standing(p.x, p.y));
                    }
                    if (is && run.from < 0)
                    {
                        run.from = along;
                    }
                    if (!is && run.from >= 0)
                    {
                        run.to = along;
                        runs.push_back(run);
                        run.from = -1;
                    }
                }
            }
        }
        return runs;
    }

    void Frame(const Run& run, float& line, glm::vec3& away, float& from, float& to) const
    {
        const bool alongX = run.side >= 2;
        const float sign = run.side == 0 || run.side == 2 ? -1.0f : 1.0f;
        line = alongX ? Z(static_cast<float>(run.line + (run.side == 3 ? 1 : 0))) : X(static_cast<float>(run.line + (run.side == 1 ? 1 : 0)));
        away = alongX ? glm::vec3(0.0f, 0.0f, sign) : glm::vec3(sign, 0.0f, 0.0f);
        from = alongX ? X(static_cast<float>(run.from)) : Z(static_cast<float>(run.from));
        to = alongX ? X(static_cast<float>(run.to)) : Z(static_cast<float>(run.to));
    }

    // How many storeys the ruin had over a place along a run
    float Full(const Run& run, float along) const
    {
        const float origin = run.side >= 2 ? layout.origin.x : layout.origin.z;
        const int cell = std::clamp(static_cast<int>(std::floor((along - origin) / kCell)), run.from, run.to - 1);
        const glm::ivec2 c = Cell(run, cell);
        return static_cast<float>(ruin.Height(c.x, c.y) - layout.ground) * kStorey;
    }

    // How high rubble heaped along a wall is against it
    template <typename High>
    float HeapTop(bool alongX, float start, float from, float to, const High& high, uint32_t key, float s) const
    {
        const glm::vec3 p = At(alongX, s, 0.0f, start);
        const float h = high(s) * glm::smoothstep(0.0f, 0.9f, std::min(s - from, to - s)) * glm::smoothstep(1.2f, 2.8f, FromDoor({p.x, p.z}));
        return ground - 0.04f + h * (1.0f + (Noise(key, glm::vec2(p.x, p.z) * 1.7f) - 0.5f) * 0.35f);
    }

    // Rubble heaped along a wall, from `start`
    template <typename High>
    void Heap(bool alongX, float start, float way, float from, float to, float wide, const High& high, uint32_t key)
    {
        constexpr int kAcross = 6;
        const int along = std::max(2, static_cast<int>(std::ceil((to - from) / 0.3f)));
        const auto height = [&](float s, float u)
        {
            const glm::vec3 p = At(alongX, s, 0.0f, start + way * u * wide);
            const float ends = glm::smoothstep(0.0f, 0.9f, std::min(s - from, to - s));
            const float h = high(s) * ends * glm::smoothstep(1.2f, 2.8f, FromDoor({p.x, p.z}));
            const float bump = (Noise(key, glm::vec2(p.x, p.z) * 1.7f) - 0.5f) * 0.35f * h;
            return ground - 0.04f + (h + bump) * std::pow(1.0f - u, 1.4f);
        };
        const auto point = [&](float s, float u) { return At(alongX, s, height(s, u), start + way * u * wide); };
        for (int i = 0; i < along; ++i)
        {
            const float s0 = from + (to - from) * static_cast<float>(i) / static_cast<float>(along);
            const float s1 = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(along);
            for (int k = 0; k < kAcross; ++k)
            {
                const float u0 = static_cast<float>(k) / static_cast<float>(kAcross);
                const float u1 = static_cast<float>(k + 1) / static_cast<float>(kAcross);
                Quad(heaps, point(s0, u0), point(s1, u0), point(s1, u1), point(s0, u1), {0.0f, 1.0f, 0.0f});
            }
        }
        const int count = static_cast<int>((to - from) * wide * Roll(1.6f, 3.0f));
        for (int c = 0; c < count; ++c)
        {
            const float s = Roll(from + 0.3f, to - 0.3f);
            const float u = Roll(0.05f, 0.85f);
            const float size = Roll(0.12f, 0.5f);
            const glm::vec3 p = point(s, u);
            if (Roll(0.0f, 1.0f) < 0.12f)
            {
                Chunk(shards, p, {Roll(0.4f, 1.0f), 0.035f, Roll(0.3f, 0.7f)});
                continue;
            }
            Chunk(chunks, p, {size, size * Roll(0.4f, 0.8f), size * Roll(0.6f, 1.1f)});
        }
    }

    // The stump of an outside wall along a free run
    void Stump(const Run& run)
    {
        const bool alongX = run.side >= 2;
        float line = 0.0f;
        float from = 0.0f;
        float to = 0.0f;
        glm::vec3 away{0.0f};
        Frame(run, line, away, from, to);
        const float sign = alongX ? away.z : away.x;
        const float inner = line - sign * kHalfWall;
        const float outer = inner + sign * kShell;
        const float clad = outer + sign * kCladding;
        const glm::ivec2 before = Cell(run, run.from - 1);
        const glm::ivec2 after = Cell(run, run.to);
        if (Open(before.x, before.y))
        {
            from += alongX ? -(kReach + 0.005f) : kHalfWall - 0.01f;
        }
        if (Open(after.x, after.y))
        {
            to += alongX ? kReach + 0.005f : -(kHalfWall - 0.01f);
        }
        const uint32_t key = Mix(seed, static_cast<uint32_t>(run.side * 7919 + run.line * 131 + run.from));
        struct Notch
        {
            float at;
            float wide;
            float deep;
        };
        std::vector<Notch> notches;
        for (int n = static_cast<int>(Roll(0.0f, 2.99f)); n > 0; --n)
        {
            notches.push_back({Roll(from, to), Roll(0.4f, 1.3f), Roll(0.4f, 1.6f)});
        }
        const auto high = [&](float s)
        {
            const glm::vec3 p = At(alongX, s, 0.0f, line);
            const glm::vec2 cells = (glm::vec2(p.x, p.z) - glm::vec2(layout.origin.x, layout.origin.z)) / kCell;
            const float full = Full(run, s);
            const float near = FromStanding(cells);
            // Lower away from what stands, but not on a straight slope
            const float lump = s / 0.85f;
            const float edge = glm::smoothstep(0.0f, 0.12f, lump - std::floor(lump)) * glm::smoothstep(1.0f, 0.88f, lump - std::floor(lump));
            const float lumps = glm::mix(Hash01(key + 9u, static_cast<uint32_t>(static_cast<int32_t>(std::floor(lump)) + 0x40000000)), 0.5f, 1.0f - edge);
            float h = full * std::pow(std::clamp(1.0f - near / 3.0f, 0.08f, 0.96f), 0.75f) *
                          (0.2f + 0.5f * Noise(key, s / 1.6f) + 0.3f * Noise(key + 1u, s / 0.55f) + 0.45f * (lumps - 0.5f)) +
                      0.22f * (Noise(key + 2u, s / 0.2f) - 0.5f);
            for (const Notch& notch : notches)
            {
                h -= notch.deep * std::max(0.0f, 1.0f - std::abs(s - notch.at) / notch.wide);
            }
            return std::clamp(h, 0.1f, std::max(full, 0.1f));
        };
        const float bottom = ground - 0.29f;
        const int steps = std::max(2, static_cast<int>(std::ceil((to - from) / 0.22f)));
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        const glm::vec3 along = alongX ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        const auto tops = [&](float s, float& hi, float& ho, float& k)
        {
            const float h = high(s);
            hi = ground + h + 0.08f * (Noise(key + 3u, s / 0.3f) - 0.5f);
            ho = ground + h + 0.08f * (Noise(key + 4u, s / 0.3f) - 0.5f);
            k = std::min(ground + std::max(0.05f, h - (0.04f + 0.5f * Noise(key + 5u, s / 0.45f))), ho - 0.02f);
        };
        for (int i = 0; i < steps; ++i)
        {
            const float a = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
            const float b = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(steps);
            float hiA = 0.0f, hoA = 0.0f, kA = 0.0f, hiB = 0.0f, hoB = 0.0f, kB = 0.0f;
            tops(a, hiA, hoA, kA);
            tops(b, hiB, hoB, kB);
            // Its inside face, its broken top, the concrete over the torn cladding
            Quad(inside, At(alongX, a, bottom, inner), At(alongX, b, bottom, inner), At(alongX, b, hiB, inner), At(alongX, a, hiA, inner), -away);
            Quad(concrete, At(alongX, a, hiA, inner), At(alongX, b, hiB, inner), At(alongX, b, hoB, outer), At(alongX, a, hoA, outer), up);
            Quad(concrete, At(alongX, a, kA, outer), At(alongX, b, kB, outer), At(alongX, b, hoB, outer), At(alongX, a, hoA, outer), away);
            Quad(skin, At(alongX, a, ground - 0.27f, clad), At(alongX, b, ground - 0.27f, clad), At(alongX, b, kB, clad), At(alongX, a, kA, clad), away);
            Quad(skin, At(alongX, a, kA, outer), At(alongX, b, kB, outer), At(alongX, b, kB, clad), At(alongX, a, kA, clad), up);
        }
        // Its ends, where they stand free
        for (const bool start : {true, false})
        {
            const float s = start ? from : to;
            float hi = 0.0f, ho = 0.0f, k = 0.0f;
            tops(s, hi, ho, k);
            const glm::vec3 way = start ? -along : along;
            Quad(concrete, At(alongX, s, bottom, inner), At(alongX, s, bottom, outer), At(alongX, s, ho, outer), At(alongX, s, hi, inner), way);
            Quad(skin, At(alongX, s, ground - 0.27f, outer), At(alongX, s, ground - 0.27f, clad), At(alongX, s, k, clad), At(alongX, s, k, outer), way);
        }
        for (float s = from + Roll(0.2f, 0.8f); s < to - 0.15f; s += Roll(0.5f, 1.2f))
        {
            if (Roll(0.0f, 1.0f) < 0.5f)
            {
                continue;
            }
            const float h = ground + high(s) - 0.05f;
            const glm::vec3 lean = glm::normalize(up + along * Roll(-0.8f, 0.8f) + away * Roll(-0.7f, 0.7f));
            Bar(At(alongX, s, h, (inner + outer) * 0.5f), lean, Roll(0.25f, 0.9f));
        }
        // The rubble along its foot, inside, and spilt out past it
        const auto heaped = [&](float scale) { return [&, scale](float s) { return std::min(Full(run, s) * 0.18f + 0.25f, 1.15f) * scale * (0.3f + 0.9f * Noise(key + 6u, s / 1.3f)); }; };
        Heap(alongX, inner + sign * 0.05f, -sign, from, to, Roll(1.3f, 2.6f), heaped(1.0f), key + 7u);
        Heap(alongX, clad - sign * 0.05f, sign, from, to, Roll(0.8f, 1.8f), heaped(0.7f), key + 8u);
        // Over the stump between the two, where it broke off lower than they lie
        const int over = std::max(2, static_cast<int>(std::ceil((to - from) / 0.3f)));
        const auto lies = [&](int i, bool in)
        {
            const float s = from + (to - from) * static_cast<float>(i) / static_cast<float>(over);
            const float across = in ? inner + sign * 0.05f : clad - sign * 0.05f;
            return At(alongX, s, HeapTop(alongX, across, from, to, heaped(in ? 1.0f : 0.7f), key + (in ? 7u : 8u), s), across);
        };
        for (int i = 0; i < over; ++i)
        {
            Quad(heaps, lies(i, true), lies(i + 1, true), lies(i + 1, false), lies(i, false), up);
        }
    }

    // What is left of the floors that were over the ruin
    void Stubs(const Run& run)
    {
        const bool alongX = run.side >= 2;
        float line = 0.0f;
        float from = 0.0f;
        float to = 0.0f;
        glm::vec3 away{0.0f};
        Frame(run, line, away, from, to);
        const float sign = alongX ? away.z : away.x;
        const float face = line - sign * kReach; // the standing wall's face
        const float in = -sign;
        const uint32_t key = Mix(seed ^ 0x57B5u, static_cast<uint32_t>(run.side * 7919 + run.line * 131 + run.from));
        const float origin = alongX ? layout.origin.x : layout.origin.z;
        const auto cellOf = [&](float s) { return std::clamp(static_cast<int>(std::floor((s - origin) / kCell)), run.from, run.to - 1); };
        const auto storeysAt = [&](float s)
        {
            const int along = cellOf(s);
            const glm::ivec2 c = Cell(run, along);
            const glm::ivec2 p = Past(run, along);
            return std::min(ruin.Height(c.x, c.y), layout.Height(p.x, p.y)) - layout.ground;
        };
        const auto doorAt = [&](float s)
        {
            const glm::ivec2 p = Past(run, cellOf(s));
            return std::any_of(layout.exits.begin(), layout.exits.end(),
                               [&](const FacilityLayout::Exit& exit) { return exit.cell == p && exit.side == (run.side ^ 1); });
        };
        int tallest = 0;
        for (int along = run.from; along < run.to; ++along)
        {
            const glm::ivec2 c = Cell(run, along);
            const glm::ivec2 p = Past(run, along);
            tallest = std::max(tallest, std::min(ruin.Height(c.x, c.y), layout.Height(p.x, p.y)) - layout.ground);
        }
        const glm::vec3 up{0.0f, 1.0f, 0.0f};
        const glm::vec3 along = alongX ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        for (int f = 1; f <= tallest; ++f)
        {
            const float top = ground + static_cast<float>(f) * kStorey;
            const uint32_t floorKey = key + static_cast<uint32_t>(f) * 977u;
            const auto jut = [&](float s)
            {
                if (f > storeysAt(s) || (f == 1 && doorAt(s)))
                {
                    return 0.0f;
                }
                const float broad = Noise(floorKey, s / 3.7f);
                return 1.7f * std::max(0.03f, broad * broad * 0.9f + 0.45f * (Jag(floorKey + 1u, s / 0.75f) - 0.35f) + 0.14f * (Jag(floorKey + 6u, s / 0.27f) - 0.5f));
            };
            // At the standing part's roof, the roof itself broken off
            const auto roofAt = [&](float s)
            {
                const glm::ivec2 p = Past(run, cellOf(s));
                return layout.Height(p.x, p.y) - layout.ground == f;
            };
            const auto edge = [&](float s, glm::vec3& wallTop, glm::vec3& wallBottom, glm::vec3& tipTop, glm::vec3& tipBottom)
            {
                const bool roof = roofAt(s) && f <= storeysAt(s);
                const float j = roof ? std::max(jut(s), 0.08f + 0.3f * Jag(floorKey + 5u, s / 0.3f)) : jut(s);
                const float sag = j * (0.05f + 0.35f * Noise(floorKey + 2u, s / 0.7f));
                const float thin = kSlab * (0.35f + 0.55f * Noise(floorKey + 3u, s / 0.35f));
                const float wall = roof ? line : face - in * 0.03f; // A little into the wall
                const float reach = roof ? kReach + j : j;
                // Just over the roof
                const float lift = roof ? 0.004f : 0.0f;
                wallTop = At(alongX, s, top + lift, wall);
                wallBottom = At(alongX, s, top - kSlab, wall);
                tipTop = At(alongX, s, top + lift - sag, wall + in * reach);
                tipBottom = At(alongX, s, top - sag - (j > 0.0f ? thin : kSlab), wall + in * reach);
            };
            for (int cell = run.from; cell < run.to;)
            {
                const float start = origin + static_cast<float>(cell) * kCell;
                const bool roof = roofAt(start + 0.5f * kCell);
                const bool there = f <= storeysAt(start + 0.5f * kCell);
                int end = cell + 1;
                while (end < run.to && roofAt(origin + (static_cast<float>(end) + 0.5f) * kCell) == roof &&
                       (f <= storeysAt(origin + (static_cast<float>(end) + 0.5f) * kCell)) == there)
                {
                    ++end;
                }
                const float a0 = start + 0.001f;
                const float a1 = origin + static_cast<float>(end) * kCell - 0.001f;
                cell = end;
                if (!there)
                {
                    continue;
                }
                const int steps = std::max(2, static_cast<int>(std::ceil((a1 - a0) / 0.2f)));
                for (int i = 0; i < steps; ++i)
                {
                    glm::vec3 wtA, wbA, ttA, tbA, wtB, wbB, ttB, tbB;
                    edge(a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(steps), wtA, wbA, ttA, tbA);
                    edge(a0 + (a1 - a0) * static_cast<float>(i + 1) / static_cast<float>(steps), wtB, wbB, ttB, tbB);
                    Quad(roof ? roofs : floor, wtA, wtB, ttB, ttA, up);
                    Quad(under, wbA, wbB, tbB, tbA, -up);
                    Quad(concrete, ttA, ttB, tbB, tbA, -away);
                }
                for (const bool first : {true, false})
                {
                    glm::vec3 wt, wb, tt, tb;
                    edge(first ? a0 : a1, wt, wb, tt, tb);
                    Quad(concrete, wt, tt, tb, wb, first ? -along : along);
                }
            }
            for (float s = from + Roll(0.2f, 0.6f); s < to - 0.15f; s += Roll(0.35f, 0.9f))
            {
                glm::vec3 wt, wb, tt, tb;
                edge(s, wt, wb, tt, tb);
                if (jut(s) < 0.3f || Roll(0.0f, 1.0f) < 0.45f)
                {
                    continue;
                }
                const float droop = Roll(0.15f, 1.3f);
                Bar(glm::mix(tt, tb, Roll(0.3f, 0.7f)) - away * 0.02f, glm::normalize(-away * std::cos(droop) - up * std::sin(droop)), Roll(0.3f, 1.0f));
            }
        }
        Section(run, face, in, storeysAt);
    }

    // A steel joist along a line, `tall` deep
    void Beam(const std::vector<glm::vec3>& line, float tall)
    {
        constexpr uint32_t kRust = 0xff4a6890u;
        const float w = tall * 0.3f;
        const float t = tall * 0.06f;
        const float h = tall * 0.5f;
        const glm::vec2 outline[12] = {{-w, -h}, {w, -h}, {w, -h + 2.0f * t}, {t, -h + 2.0f * t}, {t, h - 2.0f * t}, {w, h - 2.0f * t},
                                       {w, h},   {-w, h}, {-w, h - 2.0f * t}, {-t, h - 2.0f * t}, {-t, -h + 2.0f * t}, {-w, -h + 2.0f * t}};
        std::vector<std::array<glm::vec3, 12>> rings;
        for (size_t i = 0; i < line.size(); ++i)
        {
            const glm::vec3 way = glm::normalize(line[std::min(i + 1, line.size() - 1)] - line[i > 0 ? i - 1 : 0]);
            const glm::vec3 across = glm::normalize(glm::cross(std::abs(way.y) > 0.95f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f), way));
            const glm::vec3 top = glm::cross(way, across);
            std::array<glm::vec3, 12> ring;
            for (size_t k = 0; k < 12; ++k)
            {
                ring[k] = line[i] + across * outline[k].x + top * outline[k].y;
            }
            rings.push_back(ring);
        }
        for (size_t i = 0; i + 1 < rings.size(); ++i)
        {
            const glm::vec3 way = line[i + 1] - line[i];
            for (size_t k = 0; k < 12; ++k)
            {
                const size_t n = (k + 1) % 12;
                Quad(beams, rings[i][k], rings[i][n], rings[i + 1][n], rings[i + 1][k], glm::cross(rings[i][n] - rings[i][k], way), kRust);
            }
        }
        for (const bool first : {true, false})
        {
            const std::array<glm::vec3, 12>& r = first ? rings.front() : rings.back();
            const glm::vec3 way = first ? line[0] - line[1] : line.back() - line[line.size() - 2];
            Quad(beams, r[0], r[1], r[2], r[11], way, kRust);
            Quad(beams, r[10], r[3], r[4], r[9], way, kRust);
            Quad(beams, r[8], r[5], r[6], r[7], way, kRust);
        }
    }

    // What of a triangle has `field` over nothing, its cut edge going back `deep` to what it was on
    void Keep(MeshData& mesh, const std::array<glm::vec3, 3>& p, const std::array<float, 3>& field, const glm::vec3& outward, uint32_t colour, float deep)
    {
        std::vector<glm::vec3> kept;
        std::vector<glm::vec3> cut;
        for (size_t i = 0; i < 3; ++i)
        {
            const size_t n = (i + 1) % 3;
            if (field[i] >= 0.0f)
            {
                kept.push_back(p[i]);
            }
            if ((field[i] >= 0.0f) != (field[n] >= 0.0f))
            {
                kept.push_back(glm::mix(p[i], p[n], field[i] / (field[i] - field[n])));
                cut.push_back(kept.back());
            }
        }
        for (size_t i = 1; i + 1 < kept.size(); ++i)
        {
            Tri(mesh, kept[0], kept[i], kept[i + 1], outward, colour);
        }
        if (cut.size() == 2 && deep > 0.0f)
        {
            glm::vec3 middle{0.0f};
            for (const glm::vec3& k : kept)
            {
                middle += k / static_cast<float>(kept.size());
            }
            const glm::vec3 back = outward * -deep;
            Quad(mesh, cut[0], cut[1], cut[1] + back, cut[0] + back, (cut[0] + cut[1]) * 0.5f - middle, 0xffc8d0d4u);
        }
    }

    // The standing wall where the building tore from it: the insides of the rooms that were there, their plaster coming away, and what is left of
    // the walls between them and the steel over them
    template <typename Storeys>
    void Section(const Run& run, float face, float in, const Storeys& storeysAt)
    {
        const bool alongX = run.side >= 2;
        const float origin = alongX ? layout.origin.x : layout.origin.z;
        const uint32_t key = Mix(seed ^ 0x5EC7u, static_cast<uint32_t>(run.side * 7919 + run.line * 131 + run.from));
        const glm::vec3 outward = alongX ? glm::vec3(0.0f, 0.0f, in) : glm::vec3(in, 0.0f, 0.0f);
        const glm::vec3 along = alongX ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        std::vector<glm::vec4> holes; // from, to, low, high
        for (int c = run.from; c < run.to; ++c)
        {
            const glm::ivec2 p = Past(run, c);
            const float start = origin + static_cast<float>(c) * kCell;
            for (const FacilityLayout::Ruin::Breach& breach : ruin.breaches)
            {
                if (breach.cell == p && breach.side == (run.side ^ 1))
                {
                    holes.emplace_back(start + breach.from, start + breach.to, Base(breach.floor) + (breach.low > 0.1f ? breach.low : -1.0f), Base(breach.floor) + breach.high);
                }
            }
            for (const FacilityLayout::Exit& exit : layout.exits)
            {
                if (exit.cell == p && exit.side == (run.side ^ 1))
                {
                    const float half = FacilitySpec::ExitWidth(exit) * 0.5f + 0.15f;
                    holes.emplace_back(start + 0.5f * kCell - half, start + 0.5f * kCell + half, ground - 1.0f, ground + FacilitySpec::ExitHeight(exit) + 0.15f);
                }
            }
        }
        const auto clear = [&](float s, float y)
        {
            float nearest = 10.0f;
            for (const glm::vec4& hole : holes)
            {
                nearest = std::min(nearest, std::max({hole.x - s, s - hole.y, hole.z - y, y - hole.w}));
            }
            return nearest;
        };
        const auto parted = [&](int line, int f) { return line <= run.from || line >= run.to || Hash01(key + 3u, static_cast<uint32_t>(line * 37 + f)) < 0.5f; };
        const auto paint = [&](int cell, int f)
        {
            while (!parted(cell, f))
            {
                --cell;
            }
            return Painted(Mix(key + 5u, static_cast<uint32_t>(cell * 41 + f)));
        };
        const auto grid = [&](MeshData& mesh, float s0, float s1, float y0, float y1, float proud, uint32_t colour, float deep, const auto& field)
        {
            const int across = static_cast<int>(std::ceil((s1 - s0) / 0.25f));
            const int up = static_cast<int>(std::ceil((y1 - y0) / 0.25f));
            for (int j = 0; j < up; ++j)
            {
                for (int i = 0; i < across; ++i)
                {
                    glm::vec3 p[4];
                    float v[4];
                    for (int k = 0; k < 4; ++k)
                    {
                        const float s = s0 + (s1 - s0) * static_cast<float>(i + (k == 1 || k == 2 ? 1 : 0)) / static_cast<float>(across);
                        const float y = y0 + (y1 - y0) * static_cast<float>(j + (k >= 2 ? 1 : 0)) / static_cast<float>(up);
                        p[k] = At(alongX, s, y, face + in * proud);
                        v[k] = field(s, y);
                    }
                    Keep(mesh, {p[0], p[1], p[2]}, {v[0], v[1], v[2]}, outward, colour, deep);
                    Keep(mesh, {p[0], p[2], p[3]}, {v[0], v[2], v[3]}, outward, colour, deep);
                }
            }
        };
        for (int c = run.from; c < run.to; ++c)
        {
            const float s0 = origin + static_cast<float>(c) * kCell;
            const float s1 = s0 + kCell;
            const int storeys = storeysAt(s0 + 0.5f * kCell);
            for (int f = 0; f < storeys; ++f)
            {
                const float level = ground + static_cast<float>(f) * kStorey;
                const float over = level + kStorey - (f + 1 == storeys ? 0.09f : 0.0f);
                const bool holed = std::any_of(holes.begin(), holes.end(), [&](const glm::vec4& h) { return h.x < s1 && h.y > s0 && h.z < over && h.w > level; });
                if (holed)
                {
                    grid(bare, s0, s1, level, over, 0.015f, 0xffffffffu, 0.0f, clear);
                }
                else
                {
                    Quad(bare, At(alongX, s0, level, face + in * 0.015f), At(alongX, s1, level, face + in * 0.015f), At(alongX, s1, over, face + in * 0.015f),
                         At(alongX, s0, over, face + in * 0.015f), outward);
                }
                const float gone = 0.36f + 0.16f * Hash01(key + 8u, static_cast<uint32_t>(c * 5 + f));
                const auto plaster = [&](float s, float y)
                {
                    const glm::vec2 at{s, y + static_cast<float>(f) * 17.0f};
                    const float n = 0.6f * Noise(key + 11u, at * 0.8f) + 0.28f * Noise(key + 12u, at * 2.4f) + 0.12f * Noise(key + 13u, at * 6.5f);
                    const float open = clear(s, y);
                    return std::min(n - gone - 0.3f * (1.0f - glm::smoothstep(0.05f, 0.7f, open)), open - 0.06f);
                };
                grid(inside, s0, s1, level, level + kStorey - kSlab, 0.035f, paint(c, f), 0.025f, plaster);
                // The wall that was between two rooms, torn off short
                if (c > run.from && f < storeysAt(s0 - 0.5f * kCell) && parted(c, f))
                {
                    constexpr float kHalf = 0.08f;
                    constexpr int kUp = 12;
                    const uint32_t own = Mix(key + 21u, static_cast<uint32_t>(c * 53 + f));
                    const auto out_ = [&](float y)
                    {
                        const float n = 0.65f * Noise(own, y / 0.9f) + 0.35f * Noise(own + 1u, y / 0.33f);
                        return 0.1f + (0.35f + 1.1f * Hash01(own, 2u)) * n * n * 1.6f;
                    };
                    const auto point = [&](float side, float y, float out) { return At(alongX, s0 + side, y, face + in * out); };
                    for (int k = 0; k < kUp; ++k)
                    {
                        const float y0 = level + (kStorey - kSlab) * static_cast<float>(k) / static_cast<float>(kUp);
                        const float y1 = level + (kStorey - kSlab) * static_cast<float>(k + 1) / static_cast<float>(kUp);
                        const float o0 = out_(y0);
                        const float o1 = out_(y1);
                        Quad(inside, point(-kHalf, y0, -0.02f), point(-kHalf, y0, o0), point(-kHalf, y1, o1), point(-kHalf, y1, -0.02f), -along, paint(c - 1, f));
                        Quad(inside, point(kHalf, y0, -0.02f), point(kHalf, y0, o0), point(kHalf, y1, o1), point(kHalf, y1, -0.02f), along, paint(c, f));
                        Quad(concrete, point(-kHalf, y0, o0), point(kHalf, y0, o0), point(kHalf, y1, o1), point(-kHalf, y1, o1), outward);
                    }
                    for (const bool top : {false, true})
                    {
                        const float y = top ? level + kStorey - kSlab : level;
                        const float o = out_(y);
                        Quad(concrete, point(-kHalf, y, -0.02f), point(kHalf, y, -0.02f), point(kHalf, y, o), point(-kHalf, y, o), {0.0f, top ? 1.0f : -1.0f, 0.0f});
                    }
                }
                // A joist still held in the wall
                if (!holed && Hash01(key + 31u, static_cast<uint32_t>(c * 61 + f)) < 0.5f)
                {
                    const float s = s0 + kCell * Roll(0.25f, 0.75f);
                    glm::vec3 at = At(alongX, s, level + kStorey - kSlab - 0.13f, face - in * 0.05f);
                    std::vector<glm::vec3> line{at};
                    if (f == 0 && Roll(0.0f, 1.0f) < 0.4f)
                    {
                        // Its other end down in what fell
                        const float lean = Roll(-0.8f, 0.8f);
                        const float far = Roll(2.0f, 3.0f);
                        glm::vec3 foot = At(alongX, s + lean, ground, face + in * far);
                        if (FromDoor({foot.x, foot.z}) > 2.5f && Ruined(static_cast<int>(std::floor((foot.x - layout.origin.x) / kCell)), static_cast<int>(std::floor((foot.z - layout.origin.z) / kCell))))
                        {
                            foot.y += std::max(Rubble({foot.x, foot.z}), 0.0f) - 0.12f;
                            line.push_back(glm::mix(at, foot, 0.45f) + glm::vec3(0.0f, 0.12f, 0.0f));
                            line.push_back(foot);
                            Beam(line, 0.2f);
                            continue;
                        }
                    }
                    const float length = Roll(0.6f, 2.2f);
                    const float bend = Roll(0.05f, 1.1f);
                    const float twist = Roll(-0.35f, 0.35f);
                    for (int k = 1; k <= 5; ++k)
                    {
                        const float t = static_cast<float>(k) / 5.0f;
                        at += (outward * std::cos(bend * t * t) - glm::vec3(0.0f, 1.0f, 0.0f) * std::sin(bend * t * t) + along * (twist * t)) * (length / 5.0f);
                        line.push_back(at);
                    }
                    Beam(line, 0.2f);
                }
            }
        }
    }

    // How deep what came down lies at a place in the ruin, over its floor
    float Rubble(glm::vec2 at) const
    {
        const glm::vec2 cells = (at - glm::vec2(layout.origin.x, layout.origin.z)) / kCell;
        const glm::ivec2 c{static_cast<int>(std::floor(cells.x)), static_cast<int>(std::floor(cells.y))};
        float edge = 4.0f;
        for (int z = c.y - 1; z <= c.y + 1; ++z)
        {
            for (int x = c.x - 1; x <= c.x + 1; ++x)
            {
                if (Open(x, z))
                {
                    const glm::vec2 lo{static_cast<float>(x), static_cast<float>(z)};
                    edge = std::min(edge, glm::distance(cells, glm::clamp(cells, lo, lo + glm::vec2(1.0f))) * kCell);
                }
            }
        }
        const float tall = std::clamp(static_cast<float>(ruin.Height(c.x, c.y) - layout.ground), 1.0f, 3.0f);
        const float lumps = 0.75f * Noise(seed + 301u, at / 2.4f) + 0.25f * Noise(seed + 302u, at / 1.1f);
        const float near = 0.55f + 0.75f * std::exp(-FromStanding(cells) * kCell / 1.8f);
        const float high = 1.05f * std::sqrt(tall) * near * lumps - 0.2f;
        return std::max(high, -0.1f) * glm::smoothstep(0.0f, 1.0f, edge) * glm::smoothstep(1.3f, 3.0f, FromDoor(at)) - 0.03f;
    }

    // Everything that came down, over the ruin's floor
    void Rubbled()
    {
        constexpr int kAcross = 10;
        for (int z = ruin.min.y; z <= ruin.max.y; ++z)
        {
            for (int x = ruin.min.x; x <= ruin.max.x; ++x)
            {
                if (!Ruined(x, z))
                {
                    continue;
                }
                const glm::vec2 lo{X(static_cast<float>(x)), Z(static_cast<float>(z))};
                glm::vec3 points[kAcross + 1][kAcross + 1];
                for (int j = 0; j <= kAcross; ++j)
                {
                    for (int i = 0; i <= kAcross; ++i)
                    {
                        const glm::vec2 p = lo + glm::vec2(static_cast<float>(i), static_cast<float>(j)) * (kCell / static_cast<float>(kAcross));
                        points[j][i] = {p.x, ground + Rubble(p), p.y};
                    }
                }
                for (int j = 0; j < kAcross; ++j)
                {
                    for (int i = 0; i < kAcross; ++i)
                    {
                        const glm::vec3& a = points[j][i];
                        const glm::vec3& b = points[j][i + 1];
                        const glm::vec3& c = points[j + 1][i + 1];
                        const glm::vec3& d = points[j + 1][i];
                        if (std::max({a.y, b.y, c.y, d.y}) > ground)
                        {
                            Quad(heaps, a, b, c, d, {0.0f, 1.0f, 0.0f});
                        }
                    }
                }
                for (int n = 0; n < 60; ++n)
                {
                    const glm::vec2 at = lo + glm::vec2(Roll(0.0f, kCell), Roll(0.0f, kCell));
                    const float deep = Rubble(at);
                    if (Roll(0.0f, 1.0f) > (deep > 0.0f ? 0.95f : 0.35f) || FromDoor(at) < 1.4f)
                    {
                        continue;
                    }
                    const glm::vec3 p{at.x, ground + std::max(deep, 0.0f), at.y};
                    const float kind = Roll(0.0f, 1.0f);
                    const float size = kind < 0.8f ? Roll(0.04f, 0.13f) : kind < 0.97f || deep < 0.1f ? Roll(0.14f, 0.32f) : Roll(0.4f, 0.8f);
                    Chunk(kind < 0.8f ? grit : chunks, p, {size, size * Roll(0.4f, 0.8f), size * Roll(0.6f, 1.1f)});
                }
                if (Roll(0.0f, 1.0f) < 0.4f)
                {
                    Sheet(lo + glm::vec2(Roll(0.6f, kCell - 0.6f), Roll(0.6f, kCell - 0.6f)));
                }
            }
        }
    }

    // A sheet of the cladding come down on the rubble, one end curled up off it
    void Sheet(glm::vec2 middle)
    {
        constexpr int kLong = 8;
        constexpr int kWide = 16;
        const float turn = Roll(0.0f, glm::two_pi<float>());
        const glm::vec2 u{std::cos(turn), std::sin(turn)};
        const glm::vec2 v{-u.y, u.x};
        const float length = Roll(1.0f, 2.2f);
        const float width = Roll(0.6f, 1.0f);
        const float curl = Roll(0.05f, 0.7f);
        glm::vec3 points[kLong + 1][kWide + 1];
        for (int i = 0; i <= kLong; ++i)
        {
            for (int k = 0; k <= kWide; ++k)
            {
                const float t = static_cast<float>(i) / kLong;
                const glm::vec2 p = middle + u * ((t - 0.5f) * length) + v * ((static_cast<float>(k) / kWide - 0.5f) * width);
                const glm::ivec2 c{static_cast<int>(std::floor((p.x - layout.origin.x) / kCell)), static_cast<int>(std::floor((p.y - layout.origin.z) / kCell))};
                if (!Ruined(c.x, c.y) || FromDoor(p) < 1.6f)
                {
                    return;
                }
                points[i][k] = {p.x, ground + std::max(Rubble(p), 0.0f) + 0.035f + ((k / 2) % 2 == 0 ? 0.0f : 0.022f) + curl * t * t * t, p.y};
            }
        }
        const glm::vec3 under_{0.0f, -0.003f, 0.0f};
        for (int i = 0; i < kLong; ++i)
        {
            for (int k = 0; k < kWide; ++k)
            {
                const glm::vec3& a = points[i][k];
                const glm::vec3& b = points[i][k + 1];
                const glm::vec3& c = points[i + 1][k + 1];
                const glm::vec3& d = points[i + 1][k];
                Quad(shards, a, b, c, d, {0.0f, 1.0f, 0.0f});
                Quad(shards, a + under_, b + under_, c + under_, d + under_, {0.0f, -1.0f, 0.0f});
            }
        }
    }

    // A slab come down from over the ruin, lying tipped across the floor
    void Fallen(const glm::vec3& at, float scale = 1.0f)
    {
        constexpr int kSides = 7;
        const float thick = Roll(0.18f, 0.28f);
        const glm::vec2 radius = glm::vec2(Roll(1.2f, 2.0f), Roll(0.9f, 1.5f)) * scale;
        const glm::quat turn = glm::angleAxis(Roll(0.0f, glm::two_pi<float>()), glm::vec3(0.0f, 1.0f, 0.0f)) *
                               glm::angleAxis(Roll(0.15f, 0.45f), glm::vec3(1.0f, 0.0f, 0.0f));
        std::vector<glm::vec3> rim;
        for (int i = 0; i < kSides; ++i)
        {
            const float angle = glm::two_pi<float>() * (static_cast<float>(i) + Roll(-0.3f, 0.3f)) / static_cast<float>(kSides);
            rim.push_back({std::cos(angle) * radius.x * Roll(0.55f, 1.15f), 0.0f, std::sin(angle) * radius.y * Roll(0.55f, 1.15f)});
        }
        const glm::vec3 half{0.0f, thick * 0.5f, 0.0f};
        float lowest = 1.0e9f;
        for (const glm::vec3& p : rim)
        {
            lowest = std::min(lowest, (turn * (p - half)).y);
        }
        const glm::vec3 centre{at.x, at.y - 0.03f - lowest, at.z};
        const auto world = [&](const glm::vec3& p) { return centre + turn * p; };
        const glm::vec3 up = turn * glm::vec3(0.0f, 1.0f, 0.0f);
        MeshData top;
        MeshData bottom;
        for (int i = 0; i < kSides; ++i)
        {
            const glm::vec3& p = rim[static_cast<size_t>(i)];
            const glm::vec3& q = rim[static_cast<size_t>((i + 1) % kSides)];
            Tri(top, world(half), world(p + half), world(q + half), up);
            Tri(bottom, world(-half), world(p - half), world(q - half), -up);
            const glm::vec3 side = turn * glm::normalize(glm::vec3((p + q).x, 0.0f, (p + q).z));
            Quad(concrete, world(p - half), world(q - half), world(q + half), world(p + half), side);
        }
        out.shapes.push_back({Kind::Floor, std::move(top), true});
        out.shapes.push_back({Kind::Ceiling, std::move(bottom), true});
        // Its raised end resting on something
        glm::vec3 raised = world(rim.front() - half);
        for (const glm::vec3& p : rim)
        {
            raised = world(p - half).y > raised.y ? world(p - half) : raised;
        }
        if (raised.y - at.y > 0.15f)
        {
            Mound({raised.x, at.y, raised.z}, 0.8f + 0.4f * scale, raised.y - at.y + 0.08f, Mix(seed, static_cast<uint32_t>(draws++)));
        }
        for (int b = static_cast<int>(Roll(0.0f, 2.99f)); b > 0; --b)
        {
            const glm::vec3& p = rim[static_cast<size_t>(Roll(0.0f, static_cast<float>(kSides) - 0.01f))];
            const glm::vec3 way = turn * glm::normalize(glm::vec3(p.x, Roll(-0.3f, 0.4f), p.z));
            Bar(world(p), way, Roll(0.3f, 0.8f));
        }
    }

    float Base(int storey) const { return layout.origin.y + static_cast<float>(storey) * kStorey; }

    // A ragged edge along one side of a hole through a wall
    template <typename Reach>
    void Ragged(MeshData& outerFace, MeshData& innerFace, bool alongX, float inner, float outer, glm::vec2 from, glm::vec2 to, glm::vec2 into, const Reach& reach)
    {
        const float length = glm::distance(from, to);
        const int steps = std::max(2, static_cast<int>(std::ceil(length / 0.18f)));
        const glm::vec3 across = alongX ? glm::vec3(0.0f, 0.0f, outer > inner ? 1.0f : -1.0f) : glm::vec3(outer > inner ? 1.0f : -1.0f, 0.0f, 0.0f);
        const glm::vec3 hole = alongX ? glm::vec3(into.x, into.y, 0.0f) : glm::vec3(0.0f, into.y, into.x);
        const auto at = [&](glm::vec2 p, float n) { return At(alongX, p.x, p.y, n); };
        for (int i = 0; i < steps; ++i)
        {
            const float t0 = static_cast<float>(i) / static_cast<float>(steps);
            const float t1 = static_cast<float>(i + 1) / static_cast<float>(steps);
            const glm::vec2 b0 = glm::mix(from, to, t0) - into * 0.05f;
            const glm::vec2 b1 = glm::mix(from, to, t1) - into * 0.05f;
            const glm::vec2 e0 = b0 + into * (0.05f + reach(t0));
            const glm::vec2 e1 = b1 + into * (0.05f + reach(t1));
            Quad(outerFace, at(b0, outer), at(b1, outer), at(e1, outer), at(e0, outer), across);
            Quad(innerFace, at(b0, inner), at(b1, inner), at(e1, inner), at(e0, inner), -across);
            Quad(concrete, at(e0, inner), at(e1, inner), at(e1, outer), at(e0, outer), hole);
        }
    }

    // Where it broke through into what stands (FacilityLayout::Ruin::breaches)
    void Breaches()
    {
        for (const FacilityLayout::Ruin::Breach& breach : ruin.breaches)
        {
            const glm::ivec2 c = breach.cell;
            const bool alongX = breach.side >= 2;
            const float sign = breach.side == 0 || breach.side == 2 ? -1.0f : 1.0f; // out, towards the ruin
            const float line = alongX ? Z(static_cast<float>(breach.side == 3 ? c.y + 1 : c.y)) : X(static_cast<float>(breach.side == 1 ? c.x + 1 : c.x));
            const float inner = line - sign * kHalfWall;
            const float outer = inner + sign * (kShell + kCladding);
            const float start = alongX ? X(static_cast<float>(c.x)) : Z(static_cast<float>(c.y));
            const float a0 = start + breach.from;
            const float a1 = start + breach.to;
            const float y0 = Base(breach.floor) + std::max(breach.low, 0.02f);
            const float y1 = Base(breach.floor) + breach.high;
            const uint32_t key = Mix(seed ^ 0xB4EAu, static_cast<uint32_t>(c.x * 977 + c.y * 31 + breach.floor * 7 + breach.side));
            // Rounded off at its corners
            const bool sill = breach.low > 0.1f;
            const auto ragged = [&](uint32_t n, float most, bool roundFrom, bool roundTo, float lumps, float tilt)
            {
                glm::vec3 bites[3];
                for (uint32_t i = 0; i < 3; ++i)
                {
                    bites[i] = {Hash01(key + n * 31u, i * 3u), 0.06f + 0.16f * Hash01(key + n * 31u, i * 3u + 1u), lumps * (0.3f + 0.7f * Hash01(key + n * 31u, i * 3u + 2u))};
                }
                return [=](float t)
                {
                    const float c0 = roundFrom ? std::pow(std::max(1.0f - t * 2.2f, 0.0f), 2.0f) : 0.0f;
                    const float c1 = roundTo ? std::pow(std::max(t * 2.2f - 1.2f, 0.0f), 2.0f) : 0.0f;
                    float bite = 0.0f;
                    for (const glm::vec3& b : bites)
                    {
                        bite = std::max(bite, b.z * std::max(0.0f, 1.0f - std::abs(t - b.x) / b.y));
                    }
                    return most * (0.2f + 0.45f * Noise(key + n, t * 6.0f) + 0.25f * Noise(key + n + 50u, t * 17.0f)) + 0.55f * std::max(c0, c1) + bite +
                           std::max(tilt * (tilt > 0.0f ? t : t - 1.0f), 0.0f) + 0.02f;
                };
            };
            const float span = std::min(a1 - a0, y1 - y0);
            const float lumps = sill ? std::clamp(0.25f * span - 0.15f, 0.05f, 0.45f) : 0.0f;
            const float tilt = sill ? (Hash01(key, 99u) - 0.5f) * std::min(1.0f, span - 0.8f) : 0.0f;
            Ragged(bare, inside, alongX, inner, outer, {a0, y0}, {a0, y1}, {1.0f, 0.0f}, ragged(1u, sill ? 0.4f : 0.25f, sill, true, lumps, 0.0f));
            Ragged(bare, inside, alongX, inner, outer, {a1, y0}, {a1, y1}, {-1.0f, 0.0f}, ragged(2u, sill ? 0.4f : 0.25f, sill, true, lumps, 0.0f));
            Ragged(bare, inside, alongX, inner, outer, {a0, y1}, {a1, y1}, {0.0f, -1.0f}, ragged(3u, sill ? 0.45f : 0.3f, true, true, lumps, tilt));
            if (sill)
            {
                Ragged(bare, inside, alongX, inner, outer, {a0, y0}, {a1, y0}, {0.0f, 1.0f}, ragged(4u, 0.3f, true, true, lumps * 0.6f, 0.0f));
                // The steel through the wall still across it here and there
                for (int b = static_cast<int>(Roll(1.0f, 3.99f)); b > 0; --b)
                {
                    const float y = Roll(y0 + 0.35f, y1 - 0.35f);
                    const float bow = Roll(0.1f, 0.45f) * -sign;
                    const float across = (inner + outer) * 0.5f;
                    const glm::vec3 left = At(alongX, a0 + 0.02f, y, across);
                    const glm::vec3 middle = At(alongX, (a0 + a1) * 0.5f + Roll(-0.2f, 0.2f), y - Roll(0.0f, 0.25f), across + bow);
                    const glm::vec3 right = At(alongX, a1 - 0.02f, y + Roll(-0.1f, 0.1f), across);
                    const bool snapped = Roll(0.0f, 1.0f) < 0.45f;
                    Bar(left, glm::normalize(middle - left), glm::distance(left, middle) * (snapped ? Roll(0.4f, 0.9f) : 1.0f));
                    if (!snapped)
                    {
                        Bar(right, glm::normalize(middle - right), glm::distance(right, middle));
                    }
                }
            }
            for (int b = static_cast<int>(Roll(1.0f, 4.0f)); b > 0; --b)
            {
                const bool top = Roll(0.0f, 1.0f) < 0.6f;
                const float along = Roll(a0 + 0.2f, a1 - 0.2f);
                const glm::vec3 foot = At(alongX, top ? along : (Roll(0.0f, 1.0f) < 0.5f ? a0 : a1), top ? y1 : Roll(y0 + 0.3f, y1 - 0.3f), (inner + outer) * 0.5f);
                const glm::vec3 way = top ? glm::vec3(0.0f, -1.0f, 0.0f) : (alongX ? glm::vec3(foot.x < (a0 + a1) * 0.5f ? 1.0f : -1.0f, 0.0f, 0.0f)
                                                                                    : glm::vec3(0.0f, 0.0f, foot.z < (a0 + a1) * 0.5f ? 1.0f : -1.0f));
                Bar(foot, glm::normalize(way + glm::vec3(Roll(-0.4f, 0.4f), Roll(-0.3f, 0.3f), Roll(-0.4f, 0.4f))), Roll(0.25f, 0.7f));
            }
            // Inside: rubble heaped low along the wall's foot
            const float level = Base(breach.floor);
            const float saved = ground;
            ground = level;
            Heap(alongX, inner - sign * 0.05f, -sign, a0 - 0.2f, a1 + 0.2f, Roll(0.9f, 1.6f), [&](float s) { return (sill ? 0.22f : 0.08f) + (sill ? 0.3f : 0.15f) * Noise(key + 5u, s); }, key + 6u);
            ground = saved;
            const glm::vec2 middle = glm::vec2(c) + glm::vec2(0.5f);
            for (int k = static_cast<int>(Roll(3.0f, 8.0f)); k > 0; --k)
            {
                const glm::vec2 cells = middle + glm::vec2(Roll(-0.45f, 0.45f), Roll(-0.45f, 0.45f));
                const float size = Roll(0.08f, 0.3f);
                Chunk(chunks, {X(cells.x), level, Z(cells.y)}, {size, size * Roll(0.35f, 0.7f), size * Roll(0.6f, 1.1f)});
            }
        }
    }

    // The walls inside broken through near it (FacilityLayout::Ruin::broken)
    void BrokenWalls()
    {
        for (const FacilityLayout::Ruin::Broken& wall : ruin.broken)
        {
            const glm::ivec2 c = wall.cell;
            const bool alongX = wall.side == 1; // The edge to the cell at +z runs along x
            const float line = alongX ? Z(static_cast<float>(c.y + 1)) : X(static_cast<float>(c.x + 1));
            const float a0 = (alongX ? X(static_cast<float>(c.x)) : Z(static_cast<float>(c.y))) + wall.from;
            const float a1 = a0 + (wall.to - wall.from);
            const float level = Base(wall.floor);
            const float y0 = level + wall.low; // The hole's foot
            const float y1 = level + wall.high;
            const bool sill = wall.low > 0.1f;
            const uint32_t key = Mix(seed ^ 0xB60Cu, static_cast<uint32_t>(c.x * 977 + c.y * 31 + wall.floor * 7 + wall.side));
            const auto ragged = [&](uint32_t n, float most, bool roundFrom, bool roundTo)
            {
                return [=](float t)
                {
                    const float c0 = roundFrom ? std::pow(std::max(1.0f - t * 2.2f, 0.0f), 2.0f) : 0.0f;
                    const float c1 = roundTo ? std::pow(std::max(t * 2.2f - 1.2f, 0.0f), 2.0f) : 0.0f;
                    return most * (0.2f + 0.45f * Noise(key + n, t * 6.0f) + 0.25f * Noise(key + n + 50u, t * 17.0f)) + 0.4f * std::max(c0, c1) + 0.02f;
                };
            };
            const float inner = line - kHalfWall;
            const float outer = line + kHalfWall;
            Ragged(inside, inside, alongX, inner, outer, {a0, y0}, {a0, y1}, {1.0f, 0.0f}, ragged(1u, 0.22f, sill, true));
            Ragged(inside, inside, alongX, inner, outer, {a1, y0}, {a1, y1}, {-1.0f, 0.0f}, ragged(2u, 0.22f, sill, true));
            Ragged(inside, inside, alongX, inner, outer, {a0, y1}, {a1, y1}, {0.0f, -1.0f}, ragged(3u, 0.35f, true, true));
            // Over what is left standing under it, that broken unevenly too
            if (sill)
            {
                Ragged(inside, inside, alongX, inner, outer, {a0, y0}, {a1, y0}, {0.0f, 1.0f}, ragged(4u, 0.3f, true, true));
            }
            if (Roll(0.0f, 1.0f) < 0.6f)
            {
                Bar(At(alongX, Roll(a0 + 0.3f, a1 - 0.3f), y1, line), glm::normalize(glm::vec3(Roll(-0.4f, 0.4f), -1.0f, Roll(-0.4f, 0.4f))), Roll(0.2f, 0.6f));
            }
            for (int k = static_cast<int>(Roll(3.0f, 7.0f)); k > 0; --k)
            {
                const float size = Roll(0.08f, 0.28f);
                const glm::vec3 at = At(alongX, Roll(a0, a1), level, line + Roll(-1.0f, 1.0f));
                Chunk(chunks, at, {size, size * Roll(0.35f, 0.7f), size * Roll(0.6f, 1.1f)});
            }
        }
    }

    // A mound of rubble on a floor
    void Mound(const glm::vec3& middle, float radius, float high, uint32_t key)
    {
        constexpr int kRings = 6;
        constexpr int kRound = 14;
        const auto point = [&](int ring, int k)
        {
            const float r = radius * static_cast<float>(ring) / static_cast<float>(kRings);
            const float a = glm::two_pi<float>() * static_cast<float>(k) / static_cast<float>(kRound);
            const glm::vec2 p = glm::vec2(middle.x, middle.z) + glm::vec2(std::cos(a), std::sin(a)) * r;
            const float u = static_cast<float>(ring) / static_cast<float>(kRings);
            const float h = high * (1.0f - u * u) * (0.75f + 0.5f * Noise(key, p * 1.8f));
            return glm::vec3(p.x, middle.y - 0.03f + h * (1.0f - u * 0.15f), p.y);
        };
        for (int ring = 0; ring < kRings; ++ring)
        {
            for (int k = 0; k < kRound; ++k)
            {
                Quad(heaps, point(ring, k), point(ring + 1, k), point(ring + 1, k + 1), point(ring, k + 1), {0.0f, 1.0f, 0.0f});
            }
        }
        for (int c = static_cast<int>(radius * radius * Roll(2.0f, 4.0f)); c > 0; --c)
        {
            const glm::vec3 p = point(static_cast<int>(Roll(0.0f, 4.99f)), static_cast<int>(Roll(0.0f, 13.99f)));
            const float size = Roll(0.1f, 0.4f);
            Chunk(chunks, p, {size, size * Roll(0.35f, 0.7f), size * Roll(0.6f, 1.1f)});
        }
    }

    // A floor fallen through (FacilityLayout::Ruin::fallen)
    void Holes()
    {
        const glm::ivec2 steps[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        for (const glm::ivec3& hole : ruin.fallen)
        {
            const int f = hole.y;
            const glm::ivec2 c{hole.x, hole.z};
            const float top = Base(f);
            const uint32_t key = Mix(seed ^ 0x40E5u, static_cast<uint32_t>(c.x * 977 + c.y * 31 + f * 7));
            for (int e = 0; e < 4; ++e)
            {
                const glm::ivec2 n = c + steps[e];
                const FacilityLayout::Cell beside = layout.At(f, n.x, n.y);
                if (beside != FacilityLayout::Cell::Room && beside != FacilityLayout::Cell::Corridor)
                {
                    continue; // A wall there, or another hole
                }
                // Along the edge between the two, the broken floor jutting into the hole
                const bool alongX = e >= 2;
                const float edge = alongX ? Z(static_cast<float>(e == 2 ? c.y : c.y + 1)) : X(static_cast<float>(e == 0 ? c.x : c.x + 1));
                const float into = e == 0 || e == 2 ? 1.0f : -1.0f;
                const float a0 = (alongX ? X(static_cast<float>(c.x)) : Z(static_cast<float>(c.y))) + kHalfWall;
                const float a1 = a0 + kCell - 2.0f * kHalfWall;
                const int count = std::max(2, static_cast<int>(std::ceil((a1 - a0) / 0.2f)));
                const auto lip = [&](float s, glm::vec3& wt, glm::vec3& wb, glm::vec3& tt, glm::vec3& tb)
                {
                    const float j = 0.1f + 0.6f * Noise(key + static_cast<uint32_t>(e), s / 0.6f);
                    const float sag = j * (0.05f + 0.4f * Noise(key + 7u + static_cast<uint32_t>(e), s / 0.8f));
                    wt = At(alongX, s, top, edge - into * 0.03f);
                    wb = At(alongX, s, top - kSlab, edge - into * 0.03f);
                    tt = At(alongX, s, top - sag, edge + into * j);
                    tb = At(alongX, s, top - sag - kSlab * (0.35f + 0.5f * Noise(key + 13u, s / 0.4f)), edge + into * j);
                };
                const glm::vec3 up{0.0f, 1.0f, 0.0f};
                const glm::vec3 inward = alongX ? glm::vec3(0.0f, 0.0f, into) : glm::vec3(into, 0.0f, 0.0f);
                for (int i = 0; i < count; ++i)
                {
                    const float s0 = a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(count);
                    const float s1 = a0 + (a1 - a0) * static_cast<float>(i + 1) / static_cast<float>(count);
                    glm::vec3 wtA, wbA, ttA, tbA, wtB, wbB, ttB, tbB;
                    lip(s0, wtA, wbA, ttA, tbA);
                    lip(s1, wtB, wbB, ttB, tbB);
                    Quad(floor, wtA, wtB, ttB, ttA, up);
                    Quad(under, wbA, wbB, tbB, tbA, -up);
                    Quad(concrete, ttA, ttB, tbB, tbA, inward);
                }
                for (const float s : {a0, a1})
                {
                    glm::vec3 wt, wb, tt, tb;
                    lip(s, wt, wb, tt, tb);
                    Quad(concrete, wt, tt, tb, wb, alongX ? glm::vec3(s == a0 ? -1.0f : 1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, s == a0 ? -1.0f : 1.0f));
                }
                for (int b = static_cast<int>(Roll(0.0f, 3.0f)); b > 0; --b)
                {
                    glm::vec3 wt, wb, tt, tb;
                    lip(Roll(a0 + 0.2f, a1 - 0.2f), wt, wb, tt, tb);
                    const float droop = Roll(0.5f, 1.4f);
                    Bar(glm::mix(tt, tb, 0.5f), glm::normalize(inward * std::cos(droop) - up * std::sin(droop)), Roll(0.3f, 0.9f));
                }
            }
            // Under it: what came down, heaped, a piece of the slab tipped on it
            const glm::vec3 below{X(static_cast<float>(c.x) + 0.5f), Base(f - 1), Z(static_cast<float>(c.y) + 0.5f)};
            Mound(below, 1.3f, Roll(0.45f, 0.85f), key + 21u);
            Fallen(below + glm::vec3(Roll(-0.3f, 0.3f), 0.25f, Roll(-0.3f, 0.3f)), 0.6f);
        }
    }

    // Its ceiling down across a corridor, heaped from wall to wall up to where it hung (FacilityLayout::Ruin::blocked)
    void Blocked()
    {
        for (const glm::ivec3& down : ruin.blocked)
        {
            const bool alongX = layout.At(down.y, down.x - 1, down.z) == FacilityLayout::Cell::Corridor && layout.At(down.y, down.x + 1, down.z) == FacilityLayout::Cell::Corridor;
            const uint32_t key = Mix(seed ^ 0xB10Cu, static_cast<uint32_t>(down.x * 977 + down.z * 31 + down.y * 7));
            const float level = Base(down.y);
            const float middle = alongX ? X(static_cast<float>(down.x) + 0.5f) : Z(static_cast<float>(down.z) + 0.5f);
            const float side = alongX ? Z(static_cast<float>(down.z) + 0.5f) : X(static_cast<float>(down.x) + 0.5f);
            constexpr float kLong = 2.1f; // each way from the middle of it
            constexpr float kWide = FacilityLayout::kCell * 0.5f - 0.05f;
            constexpr float kFull = FacilityLayout::kClearHeight - 0.01f;
            constexpr int kAlong = 34;
            constexpr int kAcross = 20;
            const auto point = [&](int i, int k)
            {
                const float s = kLong * (2.0f * static_cast<float>(i) / kAlong - 1.0f);
                const float u = kWide * (2.0f * static_cast<float>(k) / kAcross - 1.0f);
                const float foot = kLong - 0.55f * Noise(key + (s < 0.0f ? 1u : 2u), u * 1.3f + 7.0f);
                const float up = std::clamp((foot - std::abs(s)) / (foot * 0.62f), 0.0f, 1.0f);
                const float rough = 0.8f * (Noise(key + 3u, glm::vec2(s, u) * 1.5f) - 0.5f) + 0.45f * (Noise(key + 4u, glm::vec2(s, u) * 3.7f) - 0.5f) + 0.12f * (Noise(key + 5u, glm::vec2(s, u) * 9.0f) - 0.5f);
                const float h = std::clamp(kFull * std::pow(up, 0.8f) + rough * std::min(up * 5.0f, 1.0f) * (up < 1.0f ? 1.0f : 0.0f), up > 0.0f ? 0.0f : -0.03f, kFull);
                return At(alongX, middle + s, level + (up > 0.0f ? h : -0.03f), side + u);
            };
            for (int i = 0; i < kAlong; ++i)
            {
                for (int k = 0; k < kAcross; ++k)
                {
                    Quad(heaps, point(i, k), point(i + 1, k), point(i + 1, k + 1), point(i, k + 1), {0.0f, 1.0f, 0.0f});
                }
            }
            // Neither into the walls either side nor up through the ceiling
            const auto fits = [&](const glm::vec3& at, float size)
            { return std::abs((alongX ? at.z : at.x) - side) + size * 0.75f < kWide && at.y - level + size * 0.75f < kFull; };
            for (int c = 0; c < 110; ++c)
            {
                const glm::vec3 at = point(static_cast<int>(Roll(1.0f, kAlong - 1.01f)), static_cast<int>(Roll(1.0f, kAcross - 1.01f)));
                const float size = c < 30 ? Roll(0.4f, 0.9f) : Roll(0.1f, 0.4f);
                if (fits(at, size))
                {
                    Chunk(chunks, at, {size, size * Roll(0.35f, 0.7f), size * Roll(0.6f, 1.1f)});
                }
            }
            for (const float way : {-1.0f, 1.0f})
            {
                // Pieces of the slab slid down it, and the steel that was in it
                for (int n = 0; n < 5; ++n)
                {
                    const glm::vec3 at = point(static_cast<int>(static_cast<float>(kAlong) * (0.5f + way * Roll(0.2f, 0.42f))), static_cast<int>(Roll(4.0f, 15.99f)));
                    const float size = Roll(0.9f, 1.4f);
                    if (fits(at, size))
                    {
                        const glm::quat slope = glm::angleAxis((alongX ? -way : way) * Roll(0.5f, 0.95f), alongX ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f));
                        Chunk(concrete, at, {size, Roll(0.16f, 0.24f), size * Roll(0.7f, 1.0f)}, slope * glm::angleAxis(Roll(-0.5f, 0.5f), glm::vec3(0.0f, 1.0f, 0.0f)));
                    }
                }
                for (int b = static_cast<int>(Roll(5.0f, 10.0f)); b > 0; --b)
                {
                    const glm::vec3 ahead = alongX ? glm::vec3(way, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, way);
                    Bar(point(static_cast<int>(static_cast<float>(kAlong) * (0.5f + way * Roll(0.12f, 0.34f))), static_cast<int>(Roll(1.0f, kAcross - 1.01f))),
                        glm::normalize(ahead + glm::vec3(Roll(-0.4f, 0.4f), Roll(0.0f, 0.7f), Roll(-0.4f, 0.4f))), Roll(0.3f, 0.9f));
                }
            }
        }
    }

    void Draw()
    {
        for (const FacilityLayout::Exit& exit : layout.exits)
        {
            const glm::vec3 at = FacilityMap::ExitOutside(layout, exit, 0.5f);
            doors.emplace_back(at.x, at.z);
        }
        for (const FacilityLayout::Ruin::Breach& breach : ruin.breaches)
        {
            if (breach.floor == layout.ground && breach.low < 0.2f)
            {
                static const glm::vec2 steps[4] = {{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}};
                const glm::vec2 cells = glm::vec2(breach.cell) + glm::vec2(0.5f) + steps[breach.side] * 0.8f;
                doors.emplace_back(X(cells.x), Z(cells.y));
            }
        }
        // The floor: whole, at the ground floor's level
        for (int z = ruin.min.y; z <= ruin.max.y; ++z)
        {
            for (int x = ruin.min.x; x <= ruin.max.x; ++x)
            {
                if (!Ruined(x, z))
                {
                    continue;
                }
                const float x0 = X(static_cast<float>(x));
                const float x1 = X(static_cast<float>(x + 1));
                const float z0 = Z(static_cast<float>(z));
                const float z1 = Z(static_cast<float>(z + 1));
                Quad(floor, {x0, ground, z0}, {x1, ground, z0}, {x1, ground, z1}, {x0, ground, z1}, {0.0f, 1.0f, 0.0f});
                // Its edge down into the ground where it meets the open
                {
                    constexpr float kFooting = 2.5f;
                    const glm::vec3 down{0.0f, -kFooting, 0.0f};
                    if (Open(x, z - 1))
                    {
                        Quad(concrete, {x0, ground, z0}, {x1, ground, z0}, glm::vec3(x1, ground, z0) + down, glm::vec3(x0, ground, z0) + down, {0.0f, 0.0f, -1.0f});
                    }
                    if (Open(x, z + 1))
                    {
                        Quad(concrete, {x0, ground, z1}, {x1, ground, z1}, glm::vec3(x1, ground, z1) + down, glm::vec3(x0, ground, z1) + down, {0.0f, 0.0f, 1.0f});
                    }
                    if (Open(x - 1, z))
                    {
                        Quad(concrete, {x0, ground, z0}, {x0, ground, z1}, glm::vec3(x0, ground, z1) + down, glm::vec3(x0, ground, z0) + down, {-1.0f, 0.0f, 0.0f});
                    }
                    if (Open(x + 1, z))
                    {
                        Quad(concrete, {x1, ground, z0}, {x1, ground, z1}, glm::vec3(x1, ground, z1) + down, glm::vec3(x1, ground, z0) + down, {1.0f, 0.0f, 0.0f});
                    }
                }
            }
        }
        Rubbled();
        for (const Run& run : Runs(true))
        {
            Stump(run);
        }
        for (const Run& run : Runs(false))
        {
            Stubs(run);
        }
        // Where it broke into what stands, and the floors fallen through there
        Breaches();
        Holes();
        Blocked();
        BrokenWalls();
        // A slab or two come down, out of the way of the doors
        const int cells = (ruin.max.x - ruin.min.x + 1) * (ruin.max.y - ruin.min.y + 1);
        for (int s = std::clamp(cells / 4, 2, 6); s > 0; --s)
        {
            const glm::vec3 at{X(Roll(static_cast<float>(ruin.min.x) + 0.6f, static_cast<float>(ruin.max.x) + 0.4f)), ground,
                               Z(Roll(static_cast<float>(ruin.min.y) + 0.6f, static_cast<float>(ruin.max.y) + 0.4f))};
            const glm::vec2 cell = (glm::vec2(at.x, at.z) - glm::vec2(layout.origin.x, layout.origin.z)) / kCell;
            if (Ruined(static_cast<int>(cell.x), static_cast<int>(cell.y)) && FromDoor({at.x, at.z}) > 3.5f && Roll(0.0f, 1.0f) < 0.7f)
            {
                float lowest = 1.0e9f;
                for (const glm::vec2 off : {glm::vec2(0.0f), glm::vec2(0.8f, 0.0f), glm::vec2(-0.8f, 0.0f), glm::vec2(0.0f, 0.8f), glm::vec2(0.0f, -0.8f)})
                {
                    lowest = std::min(lowest, std::max(Rubble(glm::vec2(at.x, at.z) + off), 0.0f));
                }
                Fallen(at + glm::vec3(0.0f, lowest, 0.0f));
            }
        }
        Fracture(concrete, seed, 0.16f, 0.018f);
        Fracture(chunks, seed + 7u, 0.09f, 0.022f);
        out.shapes.push_back({Kind::Floor, std::move(floor), true});
        out.shapes.push_back({layout.outside.roofing ? Kind::Roofing : Kind::Floor, std::move(roofs), true});
        out.shapes.push_back({Kind::Ceiling, std::move(under), true});
        out.shapes.push_back({Kind::Wall, std::move(inside), true});
        out.shapes.push_back({Kind::Cladding, std::move(skin), true});
        out.shapes.push_back({Kind::Rubble, std::move(concrete), true});
        out.shapes.push_back({Kind::RockFloor, std::move(heaps), true}); // gravelly: what was crushed
        out.shapes.push_back({Kind::Rubble, std::move(chunks), false});
        out.shapes.push_back({Kind::Rubble, std::move(grit), false});
        out.shapes.push_back({Kind::Rubble, std::move(bare), true});
        out.shapes.push_back({Kind::Steel, std::move(beams), true});
        out.shapes.push_back({Kind::Cladding, std::move(shards), false});
    }
};

} // namespace

void Draw(const FacilityLayout& layout, FacilityMap::Blueprint& out)
{
    if (!layout.ruin.Has())
    {
        return;
    }
    Builder builder{layout, out, layout.ruin};
    builder.seed = Mix(layout.seed, 0x2F11u);
    builder.ground = layout.GroundLevel();
    builder.Draw();
}

} // namespace FacilityRuin

} // namespace pred
