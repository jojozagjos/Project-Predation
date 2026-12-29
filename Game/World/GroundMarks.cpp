#include "Game/World/GroundMarks.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <climits>

namespace pred
{
namespace
{
constexpr float kCell = 4.0f;
// Tiles drawn at most in one go
constexpr int kAtOnce = 10;
// How often a tile with something in it is drawn again as that fills in
constexpr double kAgain = 40.0;

uint64_t CellKey(int x, int z) { return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z); }

float Bump(float x, float at, float wide)
{
    const float d = (x - at) / wide;
    return std::exp(-d * d);
}

float Step(float low, float high, float x) { return glm::smoothstep(low, high, x); }

float Hash(float x)
{
    const float s = std::sin(x * 127.1f + 11.7f) * 43758.547f;
    return s - std::floor(s);
}
} // namespace

float GroundMarks::Fresh(const Mark& mark, double now) const
{
    const float lies = mark.fallen > 0.0f ? std::clamp(m_fallen / (mark.fallen * 0.7f), 0.0f, 1.0f) : 1.0f;
    return lies * (1.0f - glm::smoothstep(0.15f, 1.0f, static_cast<float>((now - mark.made) / std::max(mark.lasts, 1.0))));
}

void GroundMarks::SetFallen(float share)
{
    m_fallen = share;
    const bool none = share < 0.02f;
    if (std::abs(share - m_fallenDrawn) < 0.05f && !(none && m_fallenDrawn >= 0.02f))
    {
        return;
    }
    m_fallenDrawn = share;
    for (Kept& kept : m_marks)
    {
        if (kept.mark.fallen <= 0.0f || kept.serial == 0)
        {
            continue;
        }
        Touch(kept.mark);
        // Gone for good, whatever comes down after
        kept.serial = none ? 0 : kept.serial;
    }
}

glm::vec2 GroundMarks::Heap(float depth, float moves, float spare)
{
    // As steep on its outer side as loose ground lies, and as much in it as came out
    constexpr float kLies = 0.6f;
    const float across = std::max(moves * depth * spare, 1.0e-7f);
    const float high = std::min(std::sqrt(2.0f * across * kLies), depth * 0.7f);
    return {high, std::min(2.0f * across / high, 1.2f)};
}

glm::vec2 GroundMarks::Reach(const Mark& mark)
{
    // What it throws up lies outside it
    const float out = mark.shape == Shape::Crater ? 1.7f : 1.0f;
    const bool whole = mark.shape == Shape::Crater || mark.shape == Shape::Sole;
    const glm::vec2 half = mark.half * out + glm::vec2(whole ? 0.0f : 0.012f + Heap(mark.depth, mark.moves, mark.spare).y);
    const glm::vec2 across{std::abs(mark.way.y), std::abs(mark.way.x)};
    const glm::vec2 along = glm::abs(mark.way);
    return across * half.x + along * half.y;
}

void GroundMarks::Leave(const Mark& given)
{
    if (given.depth <= 0.0005f || given.half.x <= 0.0f || given.half.y <= 0.0f)
    {
        return;
    }
    Mark mark = given;
    mark.depth = std::min(mark.depth, kDeepest);
    const float length = glm::length(mark.way);
    mark.way = length > 1.0e-5f ? mark.way / length : glm::vec2(0.0f, -1.0f);
    if (mark.spare <= 0.0f)
    {
        const bool long_ = mark.shape == Shape::Tyre || mark.shape == Shape::Drag;
        mark.spare = long_ ? mark.half.x * 0.7f : 0.75f * mark.half.x * mark.half.y / (mark.half.x + mark.half.y) * (mark.shape == Shape::Paw ? 0.5f : 1.0f);
    }
    if (m_marks.size() < kMost)
    {
        m_marks.push_back({mark, m_serial});
        m_next = m_marks.size() - 1;
        ++m_live;
    }
    else
    {
        // The oldest goes for it
        m_next = (m_next + 1) % kMost;
        m_marks[m_next] = {mark, m_serial};
    }
    const glm::vec2 reach = Reach(mark);
    const glm::ivec2 low(glm::floor((mark.at - reach) / kCell));
    const glm::ivec2 high(glm::floor((mark.at + reach) / kCell));
    for (int z = low.y; z <= high.y; ++z)
    {
        for (int x = low.x; x <= high.x; ++x)
        {
            std::vector<Entry>& cell = m_cells[CellKey(x, z)];
            if (cell.size() >= 64 && cell.size() % 64 == 0)
            {
                std::erase_if(cell, [&](const Entry& each)
                              { return m_marks[each.slot].serial != each.serial || mark.made - m_marks[each.slot].mark.made > m_marks[each.slot].mark.lasts; });
            }
            cell.push_back({static_cast<uint32_t>(m_next), m_serial});
        }
    }
    ++m_serial;
    Touch(mark);
}

bool GroundMarks::Under(const std::vector<MeshVertex>& skin, const std::vector<uint32_t>& triangles, const Transform& placed, const glm::vec3& at, float reach, float depth, Mark& out, bool keep, float moves, float steep)
{
    struct Face
    {
        glm::vec3 a, b, c;
    };
    static thread_local std::vector<glm::vec3> points;
    static thread_local std::vector<Face> faces;
    points.resize(skin.size());
    for (size_t i = 0; i < skin.size(); ++i)
    {
        points[i] = placed.position + placed.rotation * (placed.scale * skin[i].position) - at;
    }
    // Its lowest there, which stands on the ground whatever its pose says
    float lowest = 1.0e9f;
    faces.clear();
    for (size_t t = 0; t + 2 < triangles.size(); t += 3)
    {
        const Face face{points[triangles[t]], points[triangles[t + 1]], points[triangles[t + 2]]};
        const float low = std::min({face.a.y, face.b.y, face.c.y});
        if (low > depth * 1.5f || std::min({std::abs(face.a.x), std::abs(face.b.x), std::abs(face.c.x)}) > reach ||
            std::min({std::abs(face.a.z), std::abs(face.b.z), std::abs(face.c.z)}) > reach)
        {
            continue;
        }
        faces.push_back(face);
        lowest = std::min(lowest, low);
    }
    if (faces.empty() || depth <= 0.0f)
    {
        return false;
    }
    const float stands = std::clamp(lowest, -depth, depth * 0.5f);
    constexpr size_t kAll = static_cast<size_t>(kStamp) * kStamp;
    std::array<float, kAll> down;
    glm::vec2 middle(0.0f);
    float half = reach;
    // Once to find where it is, and again as close in as it fits
    for (int pass = 0; pass < 2; ++pass)
    {
        down.fill(0.0f);
        const float cell = 2.0f * half / static_cast<float>(kStamp);
        const auto put = [&](int x, int z, float y)
        {
            if (x >= 0 && z >= 0 && x < kStamp && z < kStamp)
            {
                float& here = down[static_cast<size_t>(z) * kStamp + static_cast<size_t>(x)];
                here = std::max(here, std::clamp(1.0f - (y - stands) / depth, 0.0f, 1.0f));
            }
        };
        for (const Face& face : faces)
        {
            const auto on = [&](const glm::vec3& p) { return (glm::vec2(p.x, p.z) - middle + half) / cell; };
            const glm::vec2 a = on(face.a);
            const glm::vec2 b = on(face.b);
            const glm::vec2 c = on(face.c);
            for (const auto& [p, y] : {std::pair{a, face.a.y}, std::pair{b, face.b.y}, std::pair{c, face.c.y}})
            {
                put(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)), y);
            }
            const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            if (std::abs(area) < 1.0e-6f)
            {
                continue;
            }
            const int x0 = std::max(static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))), 0);
            const int x1 = std::min(static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))), kStamp - 1);
            const int z0 = std::max(static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))), 0);
            const int z1 = std::min(static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))), kStamp - 1);
            for (int z = z0; z <= z1; ++z)
            {
                for (int x = x0; x <= x1; ++x)
                {
                    const glm::vec2 p{static_cast<float>(x) + 0.5f, static_cast<float>(z) + 0.5f};
                    const float wb = ((p.x - a.x) * (c.y - a.y) - (p.y - a.y) * (c.x - a.x)) / area;
                    const float wc = ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / area;
                    if (wb >= -0.001f && wc >= -0.001f && wb + wc <= 1.001f)
                    {
                        put(x, z, face.a.y + (face.b.y - face.a.y) * wb + (face.c.y - face.a.y) * wc);
                    }
                }
            }
        }
        glm::ivec2 low(kStamp);
        glm::ivec2 high(-1);
        for (int z = 0; z < kStamp; ++z)
        {
            for (int x = 0; x < kStamp; ++x)
            {
                if (down[static_cast<size_t>(z) * kStamp + static_cast<size_t>(x)] > 0.0f)
                {
                    low = glm::min(low, glm::ivec2(x, z));
                    high = glm::max(high, glm::ivec2(x, z));
                }
            }
        }
        if (high.x < 0)
        {
            return false;
        }
        if (pass == 0)
        {
            const glm::vec2 from = middle - half + glm::vec2(low) * cell;
            const glm::vec2 to = middle - half + glm::vec2(high + 1) * cell;
            middle = (from + to) * 0.5f;
            // How much comes out of it to a metre of its edge, and room round it for that
            float taken = 0.0f;
            int edges = 0;
            for (int z = 0; z < kStamp; ++z)
            {
                for (int x = 0; x < kStamp; ++x)
                {
                    const auto in = [&](int i, int j) { return i >= 0 && j >= 0 && i < kStamp && j < kStamp ? down[static_cast<size_t>(j) * kStamp + static_cast<size_t>(i)] : 0.0f; };
                    taken += in(x, z);
                    edges += in(x, z) > 0.0f ? (in(x - 1, z) <= 0.0f) + (in(x + 1, z) <= 0.0f) + (in(x, z - 1) <= 0.0f) + (in(x, z + 1) <= 0.0f) : 0;
                }
            }
            out.spare = taken * cell / (0.8f * static_cast<float>(std::max(edges, 1)));
            half = std::max(to.x - from.x, to.y - from.y) * 0.5f * 1.08f + 0.02f + Heap(depth, moves, out.spare).y * 1.1f;
        }
    }
    // How far each square outside it is from it, and each inside it from its edge
    const auto spread = [&](std::array<float, kAll>& off, bool inside)
    {
        for (size_t i = 0; i < kAll; ++i)
        {
            off[i] = (down[i] > 0.0f) != inside ? 0.0f : 1.0e6f;
        }
        const auto nearer = [&](int x, int z, int dx, int dz)
        {
            if (x + dx >= 0 && x + dx < kStamp && z + dz >= 0 && z + dz < kStamp)
            {
                float& here = off[static_cast<size_t>(z) * kStamp + static_cast<size_t>(x)];
                here = std::min(here, off[static_cast<size_t>(z + dz) * kStamp + static_cast<size_t>(x + dx)] + (dx != 0 && dz != 0 ? 1.4142f : 1.0f));
            }
        };
        for (int z = 0; z < kStamp; ++z)
        {
            for (int x = 0; x < kStamp; ++x)
            {
                nearer(x, z, -1, 0);
                nearer(x, z, -1, -1);
                nearer(x, z, 0, -1);
                nearer(x, z, 1, -1);
            }
        }
        for (int z = kStamp - 1; z >= 0; --z)
        {
            for (int x = kStamp - 1; x >= 0; --x)
            {
                nearer(x, z, 1, 0);
                nearer(x, z, 1, 1);
                nearer(x, z, 0, 1);
                nearer(x, z, -1, 1);
            }
        }
    };
    std::array<float, kAll> off;
    std::array<float, kAll> within;
    spread(off, false);
    spread(within, true);
    // Its sides fall in a little way
    const float cell = 2.0f * half / static_cast<float>(kStamp);
    // But never so far that something narrow does not get to the bottom
    const float middling = *std::max_element(within.begin(), within.end()) * cell;
    const float run = std::max(std::min({depth / std::max(steep, 0.2f), 0.2f, middling * 0.6f}), cell * 1.5f);
    if (m_stamps.empty())
    {
        m_stamps.resize(kStamps);
    }
    if (keep)
    {
        m_keptStamps.emplace_back();
    }
    else
    {
        ++m_stamped;
    }
    Stamp& stamp = keep ? m_keptStamps.back() : m_stamps[m_stamped % kStamps];
    for (size_t i = 0; i < kAll; ++i)
    {
        const float value = down[i] > 0.0f ? 0.5f + 0.5f * down[i] * std::min((within[i] - 0.5f) * cell / run, 1.0f)
                                           : 0.5f - 0.5f * std::min(off[i] / (static_cast<float>(kStamp) * 0.5f), 1.0f);
        stamp[i] = static_cast<uint16_t>(std::lround(value * 65535.0f));
    }
    out.shape = Shape::Sole;
    out.stamp = keep ? kKeptStamp | static_cast<uint32_t>(m_keptStamps.size() - 1) : m_stamped;
    out.at = glm::vec2(at.x, at.z) + middle;
    out.way = {0.0f, 1.0f};
    out.half = glm::vec2(half);
    out.depth = depth;
    out.moves = moves;
    out.steep = steep;
    return true;
}

void GroundMarks::Touch(const Mark& mark)
{
    const glm::vec2 reach = Reach(mark);
    for (int level = 0; level < 2; ++level)
    {
        const float tile = (level == 0 ? kNear : kFar) * kTile;
        // A texel over, for what is smoothed across its edge
        const glm::ivec2 low(glm::floor((mark.at - reach) / tile - 0.02f));
        const glm::ivec2 high(glm::floor((mark.at + reach) / tile + 0.02f));
        for (int z = low.y; z <= high.y; ++z)
        {
            for (int x = low.x; x <= high.x; ++x)
            {
                Tile& each = m_tiles[static_cast<size_t>(level)][static_cast<size_t>((z & (kTiles - 1)) * kTiles + (x & (kTiles - 1)))];
                each.due = each.due || each.where == glm::ivec2(x, z);
            }
        }
    }
}

void GroundMarks::Clear()
{
    m_marks.clear();
    m_keptStamps.clear();
    m_cells.clear();
    m_next = 0;
    m_live = 0;
    for (std::array<Tile, kTiles * kTiles>& level : m_tiles)
    {
        for (Tile& tile : level)
        {
            tile.where = glm::ivec2(INT32_MIN);
        }
    }
}

void GroundMarks::Gather(const glm::vec2& low, const glm::vec2& high, double now, std::vector<const Mark*>& out) const
{
    out.clear();
    const glm::ivec2 from(glm::floor(low / kCell));
    const glm::ivec2 to(glm::floor(high / kCell));
    for (int z = from.y; z <= to.y; ++z)
    {
        for (int x = from.x; x <= to.x; ++x)
        {
            const auto found = m_cells.find(CellKey(x, z));
            if (found == m_cells.end())
            {
                continue;
            }
            for (const Entry& each : found->second)
            {
                const Kept& kept = m_marks[each.slot];
                if (kept.serial != each.serial || now - kept.mark.made > kept.mark.lasts)
                {
                    continue;
                }
                const glm::vec2 reach = Reach(kept.mark);
                if (kept.mark.at.x + reach.x >= low.x && kept.mark.at.x - reach.x <= high.x && kept.mark.at.y + reach.y >= low.y && kept.mark.at.y - reach.y <= high.y)
                {
                    out.push_back(&kept.mark);
                }
            }
        }
    }
    if (from != to)
    {
        // In more than one square
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
}

void GroundMarks::Press(const Mark& mark, const glm::vec2& at, float texel, float fresh, Sample& sample) const
{
    const glm::vec2 apart = at - mark.at;
    // Never thinner than a texel is wide
    const glm::vec2 half = glm::max(mark.half, glm::vec2(texel * 0.75f));
    const float thinned = (mark.half.x / half.x) * (mark.half.y / half.y);
    const float x = glm::dot(apart, glm::vec2(-mark.way.y, mark.way.x));
    const float y = glm::dot(apart, mark.way);
    const float u = x / half.x;
    const float v = y / half.y;
    const float soft = std::min(std::max({texel, 0.012f, 0.5f * mark.depth / std::max(mark.steep, 0.2f)}) / std::min(half.x, half.y), 0.6f);
    // How far inside it (1) or outside it (0), and how much of the heap's height lies there
    float in = 0.0f;
    float lip = 0.0f;
    float deep = 1.0f;
    const glm::vec2 heap = Heap(mark.depth, mark.moves, mark.spare);
    const float wide = std::max(heap.y, texel);
    // Up at once from its edge and down slowly away from it, nowhere quite even
    const float uneven = 1.0f + 0.3f * std::sin(at.x * 5.1f / wide + 2.0f * std::sin(at.y * 3.3f / wide)) * std::sin(at.y * 4.3f / wide + 1.7f * std::sin(at.x * 2.9f / wide));
    const auto lipped = [&](float outside)
    {
        const float t = outside / (wide * (0.85f + 0.15f * uneven));
        return t <= 0.0f || t >= 1.0f ? 0.0f : uneven * (t < 0.3f ? Step(0.0f, 0.3f, t) : Step(1.0f, 0.3f, t));
    };
    switch (mark.shape)
    {
    case Shape::Boot:
    {
        // The sole's outline: narrowed at the arch, on the inside, with a heel and a ball
        const float arch = Bump(v, -0.18f, 0.34f);
        const float inside = (mark.left ? u : -u) > 0.0f ? 0.24f : 0.06f;
        const float across = 0.78f + 0.22f * Step(-0.1f, 0.55f, v) - inside * arch;
        const float d = std::sqrt((u / across) * (u / across) + v * v * v * v);
        in = 1.0f - Step(1.0f - soft, 1.0f + soft * 0.4f, d);
        // Kicked back as it pushes off
        lip = lipped((d - 1.0f) * half.x) * (0.9f - 0.4f * std::clamp(v, -1.0f, 1.0f));
        // Its heel and ball the deepest, its tread standing up between
        const float tread = std::abs(v) < 0.86f && std::abs(u) < across * 0.8f ? Step(0.15f, 0.55f, std::sin((v * half.y + std::abs(x) * 0.35f) * 260.0f)) : 0.0f;
        deep = 0.62f + 0.38f * std::max(Bump(v, -0.68f, 0.3f), Bump(v, 0.42f, 0.36f)) - 0.2f * arch - 0.3f * tread * (texel < 0.03f ? 1.0f : 0.4f);
        break;
    }
    case Shape::Tyre:
    {
        in = (1.0f - Step(1.0f - soft, 1.0f + soft * 0.3f, std::abs(u))) * (1.0f - Step(1.0f, 1.0f + 0.01f / half.y, std::abs(v)));
        lip = std::abs(v) <= 1.0f ? lipped((std::abs(u) - 1.0f) * half.x) : 0.0f;
        // Its lugs, slanting in from each side to a rib
        const float run = (mark.phase + y) / 0.034f + std::abs(u) * 0.9f + (u > 0.0f ? 0.5f : 0.0f);
        const float lug = std::abs(run - std::floor(run) - 0.5f) * 2.0f;
        deep = std::abs(u) < 0.16f ? 0.55f : texel < 0.03f ? 0.55f + 0.45f * Step(0.3f, 0.6f, lug) : 0.8f;
        break;
    }
    case Shape::Paw:
    {
        // A pad behind, its toes spread ahead of it, a claw's nick before each
        const float pad = glm::length(glm::vec2(u / 0.6f, (v + 0.42f) / 0.44f));
        in = 1.0f - Step(0.86f, 1.08f, pad);
        float nearest = (pad - 1.0f) * half.x * 0.6f;
        const int toes = std::clamp<int>(mark.toes, 2, 6);
        for (int i = 0; i < toes; ++i)
        {
            const float spread = toes > 1 ? static_cast<float>(i) / static_cast<float>(toes - 1) * 2.0f - 1.0f : 0.0f;
            const float a = spread * 0.85f + 0.08f * (Hash(static_cast<float>(i) + mark.phase) - 0.5f);
            const glm::vec2 way{std::sin(a), std::cos(a)};
            const glm::vec2 from = glm::vec2(u, v + 0.42f) - way * 0.82f;
            const float along = glm::dot(from, way);
            const float off = glm::dot(from, glm::vec2(way.y, -way.x));
            const float toe = glm::length(glm::vec2(off / (0.62f / static_cast<float>(toes)), along / 0.23f));
            in = std::max(in, 0.9f * (1.0f - Step(0.8f, 1.1f, toe)));
            const float claw = glm::length(glm::vec2(off / 0.045f, (along - 0.36f) / 0.09f));
            in = std::max(in, 1.0f - Step(0.6f, 1.1f, claw));
            nearest = std::min(nearest, (toe - 1.0f) * half.x * 0.25f);
        }
        lip = in > 0.05f ? 0.0f : lipped(nearest);
        break;
    }
    case Shape::Pad:
    {
        const float d = glm::length(glm::vec2(u, v));
        in = 1.0f - Step(1.0f - std::max(soft, 0.25f), 1.05f, d);
        lip = lipped((d - 1.0f) * half.x);
        break;
    }
    case Shape::Drag:
    {
        // A trough, deepest down its middle, running out at its ends
        const float end = 1.0f - Step(0.92f, 1.08f, std::abs(v));
        in = std::max(1.0f - u * u, 0.0f) * end;
        // Pushed out to each side, and most of all before it
        lip = lipped((std::abs(u) - 1.0f) * half.x) * end;
        if (v > 0.92f && std::abs(u) < 1.0f)
        {
            lip = std::max(lip, 1.5f * (1.0f - 0.6f * u * u) * lipped((v - 0.92f) * half.y * 0.6f));
        }
        deep = 0.94f + 0.04f * std::sin(x * 73.0f + Hash(mark.phase) * 6.0f) + 0.03f * std::sin(x * 141.0f);
        break;
    }
    case Shape::Block:
    {
        const float d = std::max(std::abs(u), std::abs(v));
        in = 1.0f - Step(1.0f - soft, 1.0f + soft * 0.4f, d);
        lip = lipped((d - 1.0f) * std::min(half.x, half.y));
        break;
    }
    case Shape::Sole:
    {
        const bool kept = (mark.stamp & kKeptStamp) != 0;
        const uint32_t which = mark.stamp & ~kKeptStamp;
        if (std::max(std::abs(u), std::abs(v)) >= 1.0f || (kept ? which >= m_keptStamps.size() : which == 0 || which + kStamps <= m_stamped))
        {
            break;
        }
        const Stamp& stamp = kept ? m_keptStamps[which] : m_stamps[which % kStamps];
        const glm::vec2 where = glm::clamp((glm::vec2(-u, v) * 0.5f + 0.5f) * static_cast<float>(kStamp) - 0.5f, glm::vec2(0.0f), glm::vec2(kStamp - 1.001f));
        const glm::ivec2 cell(where);
        const glm::vec2 part = where - glm::vec2(cell);
        const auto look = [&](int i, int j) { return static_cast<float>(stamp[static_cast<size_t>(cell.y + j) * kStamp + static_cast<size_t>(cell.x + i)]) / 65535.0f; };
        const float value = glm::mix(glm::mix(look(0, 0), look(1, 0), part.x), glm::mix(look(0, 1), look(1, 1), part.x), part.y);
        in = std::max(value * 2.0f - 1.0f, 0.0f);
        // Level again by the edge of its square
        lip = lipped((0.5f - value) * 2.0f * half.x) * Step(1.0f, 0.94f, std::max(std::abs(u), std::abs(v)));
        break;
    }
    case Shape::Crater:
    {
        const float a = std::atan2(v, u);
        const float ragged = 1.0f + 0.09f * std::sin(a * 5.0f + mark.phase) + 0.06f * std::sin(a * 11.0f + mark.phase * 2.3f);
        const float d = glm::length(glm::vec2(u, v)) / ragged;
        in = std::max(1.0f - d * d, 0.0f);
        // What came out of it, thrown up round its rim and thinning away in streaks
        lip = d > 0.8f ? Bump(d, 1.06f, 0.16f) * 1.2f + 0.35f * Step(1.7f, 1.0f, d) * (0.5f + 0.5f * std::sin(a * 17.0f + mark.phase)) : 0.0f;
        break;
    }
    }
    const float depth = mark.depth * fresh * thinned;
    sample.down = std::max(sample.down, depth * in * deep);
    const float high = mark.shape == Shape::Crater ? 0.3f * mark.depth * std::clamp(mark.moves / 0.4f, 0.3f, 1.6f) : heap.x;
    sample.up = std::max(sample.up, high * fresh * thinned * lip * (1.0f - std::min(in, 1.0f)));
    sample.pressed = std::max(sample.pressed, std::min(in, 1.0f) * fresh * thinned);
}

float GroundMarks::HeightAt(const glm::vec2& at, double now) const
{
    std::vector<const Mark*> near;
    Gather(at, at, now, near);
    Sample sample;
    for (const Mark* mark : near)
    {
        Press(*mark, at, kNear, Fresh(*mark, now), sample);
    }
    return sample.up * (1.0f - std::min(sample.down / std::max(sample.up, 1.0e-4f), 1.0f)) - sample.down;
}

const GroundMarks::Mark* GroundMarks::Newest(const glm::vec2& at, float reach, double since, const std::function<bool(const Mark&)>& wanted) const
{
    const Mark* best = nullptr;
    const glm::ivec2 low(glm::floor((at - reach) / kCell));
    const glm::ivec2 high(glm::floor((at + reach) / kCell));
    for (int z = low.y; z <= high.y; ++z)
    {
        for (int x = low.x; x <= high.x; ++x)
        {
            const auto found = m_cells.find(CellKey(x, z));
            if (found == m_cells.end())
            {
                continue;
            }
            for (const Entry& each : found->second)
            {
                const Kept& kept = m_marks[each.slot];
                if (kept.serial == each.serial && kept.mark.when > since && (best == nullptr || kept.mark.when > best->when) &&
                    glm::distance(kept.mark.at, at) <= reach && wanted(kept.mark))
                {
                    best = &kept.mark;
                }
            }
        }
    }
    return best;
}

void GroundMarks::Draw(int level, int index, double now, const Give& give)
{
    Tile& tile = m_tiles[static_cast<size_t>(level)][static_cast<size_t>(index)];
    const float texel = level == 0 ? kNear : kFar;
    const glm::vec2 corner = glm::vec2(tile.where) * (texel * kTile);
    std::vector<const Mark*> here;
    Gather(corner - texel, corner + texel * (kTile + 1), now, here);
    tile.due = false;
    tile.drawn = now;
    const bool fills = !here.empty();
    if (!fills && !tile.filled)
    {
        return;
    }
    m_filled += (fills ? 1 : 0) - (tile.filled ? 1 : 0);
    tile.filled = fills;

    static thread_local std::vector<Sample> samples;
    samples.assign(static_cast<size_t>(kTile) * kTile, {});
    for (const Mark* mark : here)
    {
        const float fresh = Fresh(*mark, now);
        const glm::vec2 reach = Reach(*mark) + texel;
        const glm::ivec2 low = glm::max(glm::ivec2(glm::floor((mark->at - reach - corner) / texel)), glm::ivec2(0));
        const glm::ivec2 high = glm::min(glm::ivec2(glm::ceil((mark->at + reach - corner) / texel)), glm::ivec2(kTile - 1));
        for (int z = low.y; z <= high.y; ++z)
        {
            for (int x = low.x; x <= high.x; ++x)
            {
                Press(*mark, corner + (glm::vec2(x, z) + 0.5f) * texel, texel, fresh, samples[static_cast<size_t>(z * kTile + x)]);
            }
        }
    }
    const int left = (index % kTiles) * kTile;
    const int top = (index / kTiles) * kTile;
    std::vector<uint16_t> out(static_cast<size_t>(kTile) * kTile * 4);
    for (int z = 0; z < kTile; ++z)
    {
        for (int x = 0; x < kTile; ++x)
        {
            const Sample& s = samples[static_cast<size_t>(z * kTile + x)];
            uint16_t* kept = &m_texels[(static_cast<size_t>(top + z) * kSize + static_cast<size_t>(left + x)) * 4];
            const float raised = s.up > 0.0f ? s.up * std::max(1.0f - s.down / s.up, 0.0f) : 0.0f;
            kept[level * 2] = glm::packHalf1x16(raised - s.down);
            kept[level * 2 + 1] = glm::packHalf1x16(s.pressed);
            std::copy(kept, kept + 4, &out[static_cast<size_t>(z * kTile + x) * 4]);
        }
    }
    give(left, top, out.data());
}

void GroundMarks::Update(const glm::vec3& eye, double now, const Give& give)
{
    if (m_texels.empty())
    {
        m_texels.assign(static_cast<size_t>(kSize) * kSize * 4, 0);
    }
    if (m_live == 0 && m_filled == 0)
    {
        return;
    }
    struct Due
    {
        float order;
        int level;
        int index;
    };
    static thread_local std::vector<Due> due;
    due.clear();
    for (int level = 0; level < 2; ++level)
    {
        const float size = (level == 0 ? kNear : kFar) * kTile;
        const glm::ivec2 first = glm::ivec2(glm::floor(glm::vec2(eye.x, eye.z) / size)) - kTiles / 2;
        for (int z = first.y; z < first.y + kTiles; ++z)
        {
            for (int x = first.x; x < first.x + kTiles; ++x)
            {
                const int index = (z & (kTiles - 1)) * kTiles + (x & (kTiles - 1));
                Tile& tile = m_tiles[static_cast<size_t>(level)][static_cast<size_t>(index)];
                const bool moved = tile.where != glm::ivec2(x, z);
                if (moved)
                {
                    tile.where = {x, z};
                    tile.due = true;
                }
                const double since = now - tile.drawn;
                if (!tile.due && !(tile.filled && (since > kAgain || since < 0.0)))
                {
                    continue;
                }
                // What is wrong before what is only old, the nearest first
                const glm::vec2 middle = (glm::vec2(x, z) + 0.5f) * size;
                due.push_back({glm::distance(middle, glm::vec2(eye.x, eye.z)) + (tile.due ? 0.0f : 1000.0f), level, index});
            }
        }
    }
    std::sort(due.begin(), due.end(), [](const Due& a, const Due& b) { return a.order < b.order; });
    int drawn = 0;
    int again = 0;
    // The rest wait for the next frame once it has taken this long
    const auto began = std::chrono::steady_clock::now();
    for (const Due& each : due)
    {
        const bool old = each.order >= 1000.0f;
        if (drawn >= kAtOnce || (old && again >= 2) || (drawn > 0 && std::chrono::steady_clock::now() - began > std::chrono::microseconds(1200)))
        {
            break;
        }
        int given = 0;
        Draw(each.level, each.index, now, [&](int x, int y, const uint16_t* texels) { ++given; give(x, y, texels); });
        drawn += given;
        again += old ? given : 0;
    }
}

} // namespace pred
