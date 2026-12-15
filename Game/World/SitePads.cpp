#include "Game/World/SitePads.h"

#include "Engine/Render/Primitives.h"
#include "Game/World/MapBuilder.h"
#include "Game/World/PropKit.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred::SitePads
{

namespace
{

constexpr float kRise = 0.18f; // a step's, at most
constexpr float kRun = 0.28f;
constexpr float kRailHigh = 1.05f;
constexpr float kLadderGap = 0.48f; // half the opening at the head of a ladder, its stiles joined to the rail either side (sea_ladder_head)

// The pad's own draws: the same numbers on every machine for a seed.
class Draw
{
public:
    explicit Draw(uint32_t seed) : m_state((static_cast<uint64_t>(seed) << 17) ^ 0x9AD5EED5ull) {}

    float Unit()
    {
        m_state += 0x9E3779B97F4A7C15ull;
        uint64_t z = m_state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<float>(z >> 40) / static_cast<float>(1u << 24);
    }
    float Range(float low, float high) { return low + (high - low) * Unit(); }
    int Pick(int count) { return std::min(static_cast<int>(Unit() * static_cast<float>(count)), count - 1); }
    bool Chance(float chance) { return Unit() < chance; }

private:
    uint64_t m_state;
};

// Kept clear: where the shuttle stands, and the way off its ramp and a few metres on.
bool InTheWay(const glm::vec2& at, float radius)
{
    const bool craft = std::abs(at.x) < 6.2f + radius && std::abs(at.y) < 8.2f + radius;
    const bool ramp = std::abs(at.x) < 3.2f + radius && at.y > 0.0f && at.y < kRampFoot + 7.0f + radius;
    return craft || ramp;
}

// How much room a thing wants round its middle.
float RoomOf(const std::string& model)
{
    float reach = 0.3f;
    for (const PropKit::Part& part : PropKit::Find(model))
    {
        for (const MeshVertex& vertex : part.mesh.vertices)
        {
            reach = std::max(reach, glm::length(glm::vec2(vertex.position.x, vertex.position.z)));
        }
    }
    return reach;
}

// Rails round a deck, but for gaps along its edges (each a place on an edge and half its width).
void RailRound(Layout& layout, const Deck& deck, const std::vector<std::pair<glm::vec2, float>>& gaps)
{
    constexpr float kIn = 0.08f;
    const glm::vec2 lo = deck.lo + glm::vec2(kIn);
    const glm::vec2 hi = deck.hi - glm::vec2(kIn);
    const glm::vec2 corners[5] = {lo, {hi.x, lo.y}, hi, {lo.x, hi.y}, lo};
    for (int side = 0; side < 4; ++side)
    {
        const glm::vec2 a = corners[side];
        const glm::vec2 b = corners[side + 1];
        const float length = glm::distance(a, b);
        const glm::vec2 way = (b - a) / length;
        std::vector<glm::vec2> open;
        for (const auto& [at, half] : gaps)
        {
            const float s = glm::dot(at - a, way);
            if (glm::distance(a + way * s, at) < 0.3f && s > -half && s < length + half)
            {
                open.emplace_back(std::max(s - half, 0.0f), std::min(s + half, length));
            }
        }
        std::sort(open.begin(), open.end(), [](const glm::vec2& p, const glm::vec2& q) { return p.x < q.x; });
        float from = 0.0f;
        for (const glm::vec2& gap : open)
        {
            if (gap.x - from > 0.25f)
            {
                layout.rails.push_back({a + way * from, a + way * gap.x, deck.top});
            }
            from = std::max(from, gap.y);
        }
        if (length - from > 0.25f)
        {
            layout.rails.push_back({a + way * from, b, deck.top});
        }
    }
}

// Things put about on a deck, against its edges, clear of one another, of the stairs and of the ways to them.
void Furnish(Layout& layout, Draw& draw, const Deck& deck, int count, const std::vector<const char*>& kinds, bool open, std::vector<glm::vec3>& taken)
{
    std::vector<const char*> left = kinds;
    for (int placed = 0, attempt = 0; placed < count && attempt < 60 && !left.empty(); ++attempt)
    {
        const size_t which = static_cast<size_t>(draw.Pick(static_cast<int>(left.size())));
        const std::string model = left[which];
        const float room = RoomOf(model);
        const int side = draw.Pick(4);
        const float in = room * 0.75f + 0.25f;
        const glm::vec2 lo = deck.lo + glm::vec2(in);
        const glm::vec2 hi = deck.hi - glm::vec2(in);
        if (lo.x > hi.x || lo.y > hi.y)
        {
            continue;
        }
        glm::vec2 at{draw.Range(lo.x, hi.x), draw.Range(lo.y, hi.y)};
        (side < 2 ? at.x : at.y) = side == 0 ? lo.x : side == 1 ? hi.x : side == 2 ? lo.y : hi.y;
        // (Its back to the edge it is by: its front is its -z.)
        const glm::vec2 front = side == 0 ? glm::vec2(1.0f, 0.0f) : side == 1 ? glm::vec2(-1.0f, 0.0f) : side == 2 ? glm::vec2(0.0f, 1.0f) : glm::vec2(0.0f, -1.0f);
        bool fits = !open || !InTheWay(at, room);
        for (const glm::vec3& each : taken)
        {
            fits = fits && glm::distance(at, glm::vec2(each)) > room + each.z;
        }
        if (!fits)
        {
            continue;
        }
        layout.props.push_back({model, at, deck.top, std::atan2(-front.x, -front.y) + draw.Range(-0.16f, 0.16f)});
        taken.emplace_back(at, room * 0.95f);
        left.erase(left.begin() + static_cast<std::ptrdiff_t>(which));
        ++placed;
    }
}

// Both ends of some stairs kept clear to walk on and off, and the stairs themselves.
void KeepClear(std::vector<glm::vec3>& taken, const Stair& stair)
{
    for (float s = -1.0f; s < stair.Length() + 1.2f; s += 0.7f)
    {
        taken.emplace_back(stair.foot + stair.up * s, stair.width * 0.5f);
    }
}

} // namespace

int Stair::Steps() const
{
    return std::max(1, static_cast<int>(std::ceil((high - low) / kRise - 0.001f)));
}

float Stair::Length() const
{
    return static_cast<float>(Steps() - 1) * kRun;
}

bool Layout::Covers(const glm::vec2& at, float radius) const
{
    if (!outline.empty() && std::abs(at.x) < half.x + radius && std::abs(at.y) < half.y + radius)
    {
        return true;
    }
    for (const Deck& deck : decks)
    {
        if (at.x > deck.lo.x - radius && at.x < deck.hi.x + radius && at.y > deck.lo.y - radius && at.y < deck.hi.y + radius)
        {
            return true;
        }
    }
    for (const Stair& stair : stairs)
    {
        if (glm::distance(at, stair.foot + stair.up * stair.Length() * 0.5f) < radius + stair.Length() * 0.5f + 1.0f)
        {
            return true;
        }
    }
    return false;
}

Layout Plan(uint32_t seed, const std::function<bool(const glm::vec2&, float)>& free)
{
    Draw draw(seed);
    Layout layout;
    // Its outline: square, its corners cut, long with the ramp coming down on it, broad, or round.
    const int shape = draw.Pick(5);
    glm::vec2& half = layout.half;
    half = shape == 0 ? glm::vec2(8.5f, 9.5f) : shape == 1 ? glm::vec2(9.5f, 9.5f) : shape == 2 ? glm::vec2(7.5f, 13.0f) : shape == 3 ? glm::vec2(11.5f, 8.5f) : glm::vec2(10.5f, 10.5f);
    if (shape == 4)
    {
        for (int k = 0; k < 28; ++k)
        {
            const float a = glm::two_pi<float>() * static_cast<float>(k) / 28.0f;
            layout.outline.emplace_back(std::cos(a) * half.x, std::sin(a) * half.y);
        }
    }
    else
    {
        const float cut = shape == 0 ? 0.0f : shape == 1 ? 3.2f : shape == 2 ? 2.0f : 1.4f;
        for (const glm::vec2 corner : {glm::vec2(1.0f, -1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(-1.0f, -1.0f)})
        {
            const glm::vec2 at = corner * half;
            if (cut <= 0.0f)
            {
                layout.outline.push_back(at);
                continue;
            }
            const glm::vec2 alongX{-corner.x * cut, 0.0f};
            const glm::vec2 alongZ{0.0f, -corner.y * cut};
            const bool xFirst = corner.x * corner.y < 0.0f;
            layout.outline.push_back(at + (xFirst ? alongX : alongZ));
            layout.outline.push_back(at + (xFirst ? alongZ : alongX));
        }
    }

    // A cargo deck built on to one side of it, up a few steps, and perhaps a smaller one higher again off its end.
    std::vector<glm::vec3> taken;
    const float first = draw.Chance(0.5f) ? 1.0f : -1.0f;
    const float deep = draw.Range(4.4f, 6.0f);
    const float wide = draw.Range(7.0f, 9.5f);
    const float high = kTop + kRise * static_cast<float>(4 + draw.Pick(3));
    const float shift = draw.Range(-2.5f, 0.5f);
    const bool second = draw.Chance(0.6f);
    const float highest = high + kRise * static_cast<float>(4 + draw.Pick(3));
    for (const float s : {first, -first})
    {
        Deck deck;
        const float x0 = half.x - (shape == 4 ? 0.4f : 0.0f);
        deck.lo = {s > 0.0f ? x0 : -x0 - deep, shift - wide * 0.5f};
        deck.hi = {s > 0.0f ? x0 + deep : -x0, shift + wide * 0.5f};
        deck.top = high;
        const auto roomFor = [&](const Deck& each)
        {
            bool fits = true;
            for (float z = each.lo.y; z <= each.hi.y + 0.01f; z += (each.hi.y - each.lo.y) * 0.25f)
            {
                for (float x = each.lo.x; x <= each.hi.x + 0.01f; x += (each.hi.x - each.lo.x) * 0.5f)
                {
                    fits = fits && free({x, z}, 2.0f);
                }
            }
            return fits;
        };
        if (!roomFor(deck))
        {
            continue;
        }
        layout.decks.push_back(deck);
        // Its stairs, on the pad, up against its face near one end.
        Stair up;
        up.width = 1.8f;
        up.low = kTop;
        up.high = high;
        up.up = {s, 0.0f};
        const float stairZ = draw.Chance(0.5f) ? deck.lo.y + 1.4f : deck.hi.y - 1.4f;
        up.foot = {s * (x0 - up.Length()), stairZ};
        layout.stairs.push_back(up);
        KeepClear(taken, up);
        std::vector<std::pair<glm::vec2, float>> gaps{{{s * (x0 + 0.08f), stairZ}, up.width * 0.5f}};
        if (second)
        {
            // Off the end away from the stairs, its own stairs up along the first one's outer edge.
            const float e = stairZ < shift ? 1.0f : -1.0f;
            const float edge = e > 0.0f ? deck.hi.y : deck.lo.y;
            Deck top;
            const float long2 = draw.Range(3.4f, 4.6f);
            top.lo = {deck.lo.x, e > 0.0f ? edge : edge - long2};
            top.hi = {deck.hi.x, e > 0.0f ? edge + long2 : edge};
            top.top = highest;
            if (roomFor(top))
            {
                layout.decks.push_back(top);
                Stair on;
                on.width = 1.5f;
                on.low = high;
                on.high = highest;
                on.up = {0.0f, e};
                const float stairX = (s > 0.0f ? deck.hi.x : deck.lo.x) - s * 1.05f;
                on.foot = {stairX, edge - e * on.Length()};
                layout.stairs.push_back(on);
                KeepClear(taken, on);
                RailRound(layout, top, {{{stairX, edge + e * 0.08f}, on.width * 0.5f}});
                // (Nothing to fall off where the second stands against the first.)
                gaps.emplace_back(glm::vec2((deck.lo.x + deck.hi.x) * 0.5f, edge - e * 0.08f), deep);
                Furnish(layout, draw, top, 2, {"pad_gas_rack", "pad_drum", "pad_case", "pad_tool_chest", "pad_pallet_drums"}, false, taken);
            }
        }
        RailRound(layout, deck, gaps);
        Furnish(layout, draw, deck, 3 + draw.Pick(3), {"pad_pallet_cartons", "pad_pallet_drums", "pad_case", "pad_case", "pad_trolley", "pad_drum", "pad_gas_rack"}, false, taken);
        break;
    }

    // On the pad itself, round its edges: what looks after the shuttle.
    const Deck pad{glm::vec2(-half.x, -half.y) * (shape == 1 || shape == 4 ? 0.8f : 0.97f), half * (shape == 1 || shape == 4 ? 0.8f : 0.97f), kTop};
    layout.props.push_back({"pad_chocks", {draw.Chance(0.5f) ? 3.6f : -3.6f, -draw.Range(2.0f, 4.5f)}, kTop, draw.Range(-0.6f, 0.6f)});
    Furnish(layout, draw, pad, 3 + draw.Pick(2), {"pad_power_cart", "pad_bowser", "pad_fire_point", "pad_hose_reel", "pad_tool_chest", "pad_trolley"}, true, taken);

    // Low lamps round its edge, not on the way off the ramp nor where something is built against it.
    float round = 0.0f;
    for (size_t k = 0; k < layout.outline.size(); ++k)
    {
        const glm::vec2 a = layout.outline[k];
        const glm::vec2 b = layout.outline[(k + 1) % layout.outline.size()];
        const float length = glm::distance(a, b);
        for (float s = 3.4f - round; s < length; s += 3.4f)
        {
            const glm::vec2 at = (a + (b - a) * (s / length)) * ((glm::length(half) - 0.35f) / glm::length(half));
            bool fits = !(std::abs(at.x) < 3.0f && at.y > 0.0f);
            for (const Deck& deck : layout.decks)
            {
                fits = fits && !(at.x > deck.lo.x - 0.6f && at.x < deck.hi.x + 0.6f && at.y > deck.lo.y - 0.6f && at.y < deck.hi.y + 0.6f);
            }
            for (const glm::vec3& each : taken)
            {
                fits = fits && glm::distance(at, glm::vec2(each)) > each.z + 0.2f;
            }
            if (fits)
            {
                layout.lamps.push_back(at);
            }
        }
        round = std::fmod(round + length, 3.4f);
    }
    return layout;
}

Layout PlanAtSea(uint32_t seed, float halfDeck, float sea)
{
    Draw draw(seed);
    Layout layout;
    layout.half = glm::vec2(halfDeck);
    std::vector<glm::vec3> taken;
    const float s = draw.Chance(0.5f) ? 1.0f : -1.0f;
    // (Its rail open at its three ladders, and where the stairs are.)
    std::vector<std::pair<glm::vec2, float>> open{{{-halfDeck, 0.0f}, kLadderGap}, {{halfDeck, 0.0f}, kLadderGap}, {{0.0f, -halfDeck}, kLadderGap}, {{s * 2.5f, -halfDeck}, 0.7f}};
    // A lower deck off its back, down a flight along its edge: nearer the water, a ladder up onto it out of the sea.
    {
        Deck low;
        const float far = draw.Range(5.0f, 6.5f);
        low.lo = {s > 0.0f ? 1.8f : -halfDeck + 0.8f, -halfDeck - far};
        low.hi = {s > 0.0f ? halfDeck - 0.8f : -1.8f, -halfDeck - 0.05f};
        low.top = -(sea - 3.3f);
        // The head of the flight, level with the platform, and the flight down along the edge from it.
        constexpr float kWide = 1.5f;
        Deck head;
        head.lo = {s > 0.0f ? 1.8f : -3.2f, -halfDeck - kWide - 0.05f};
        head.hi = {s > 0.0f ? 3.2f : -1.8f, -halfDeck - 0.0f};
        head.top = 0.0f;
        layout.decks.push_back(low);
        layout.decks.push_back(head);
        Stair down;
        down.width = kWide - 0.1f;
        down.low = low.top;
        down.high = 0.0f;
        down.up = {-s, 0.0f};
        const float z = (head.lo.y + head.hi.y) * 0.5f;
        down.foot = {s * (3.2f + down.Length()), z};
        layout.stairs.push_back(down);
        KeepClear(taken, down);
        taken.emplace_back(s * 2.5f, z, 1.6f);
        RailRound(layout, head, {{{s * 2.5f, -halfDeck - 0.08f}, 2.0f}, {{s * (3.2f - 0.08f), z}, kWide}});
        const glm::vec2 ladder{s * (halfDeck - 3.5f), low.lo.y};
        layout.climbs.push_back({ladder, {0.0f, -1.0f}, low.top});
        taken.emplace_back(ladder, 1.3f);
        RailRound(layout, low, {{{ladder.x, ladder.y + 0.08f}, kLadderGap}});
        Furnish(layout, draw, low, 3 + draw.Pick(2), {"pad_life_ring", "pad_drum", "pad_case", "pad_gas_rack", "pad_hose_reel", "pad_trolley"}, false, taken);
    }
    // And a deck up over one side of it, for its stores.
    {
        Deck up;
        const float t = draw.Chance(0.5f) ? 1.0f : -1.0f;
        const float out = draw.Range(4.5f, 6.0f);
        up.lo = {t > 0.0f ? halfDeck + 0.05f : -halfDeck - out, -halfDeck + 0.6f};
        up.hi = {t > 0.0f ? halfDeck + out : -halfDeck - 0.05f, -1.6f};
        up.top = kRise * static_cast<float>(6 + draw.Pick(4));
        layout.decks.push_back(up);
        Stair on;
        on.width = 1.5f;
        on.low = 0.0f;
        on.high = up.top;
        on.up = {t, 0.0f};
        const float z = draw.Chance(0.5f) ? up.hi.y - 1.2f : up.lo.y + 3.0f;
        on.foot = {t * (halfDeck + 0.05f - on.Length()), z};
        layout.stairs.push_back(on);
        KeepClear(taken, on);
        open.emplace_back(glm::vec2(t * halfDeck, z), on.width * 0.5f);
        RailRound(layout, up, {{{t * (halfDeck + 0.13f), z}, on.width * 0.5f}});
        Furnish(layout, draw, up, 4 + draw.Pick(3), {"pad_pallet_cartons", "pad_pallet_drums", "pad_case", "pad_case", "pad_drum", "pad_gas_rack", "pad_tool_chest"}, false, taken);
    }
    // On the platform: clear of its ladders, its lamps' posts at its corners and the head of the flight down.
    for (const glm::vec2 each : {glm::vec2(-halfDeck, 0.0f), glm::vec2(halfDeck, 0.0f), glm::vec2(0.0f, -halfDeck), glm::vec2(s * 2.5f, -halfDeck)})
    {
        taken.emplace_back(each, 1.4f);
    }
    for (const float x : {-halfDeck, halfDeck})
    {
        for (const float z : {-halfDeck, halfDeck})
        {
            taken.emplace_back(x, z, 1.0f);
        }
    }
    layout.props.push_back({"pad_chocks", {-s * 3.6f, -draw.Range(2.0f, 4.5f)}, 0.0f, draw.Range(-0.6f, 0.6f)});
    const Deck platform{glm::vec2(-halfDeck + 0.2f), glm::vec2(halfDeck - 0.2f), 0.0f};
    RailRound(layout, {glm::vec2(-halfDeck), glm::vec2(halfDeck), 0.0f}, open);
    Furnish(layout, draw, platform, 5 + draw.Pick(2), {"pad_power_cart", "pad_bowser", "pad_fire_point", "pad_hose_reel", "pad_life_ring", "pad_tool_chest", "pad_trolley"}, true, taken);
    return layout;
}

void Build(const Layout& layout, const glm::vec3& origin, const glm::vec2& along, float legs, MapBuilder& builder, const Materials& materials)
{
    const glm::vec3 fwd = glm::normalize(glm::vec3(along.x, 0.0f, along.y));
    const glm::vec3 right = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), fwd);
    const glm::quat turn = glm::angleAxis(std::atan2(fwd.x, fwd.z), glm::vec3(0.0f, 1.0f, 0.0f));
    const auto at = [&](const glm::vec2& p, float y) { return origin + right * p.x + fwd * p.y + glm::vec3(0.0f, y, 0.0f); };
    const auto box = [&](const char* name, const glm::vec3& a, const glm::vec3& b, const Material& material, bool felt)
    {
        const glm::vec3 lo = glm::min(a, b);
        const glm::vec3 hi = glm::max(a, b);
        Transform where;
        where.position = at({(lo.x + hi.x) * 0.5f, (lo.z + hi.z) * 0.5f}, (lo.y + hi.y) * 0.5f);
        where.rotation = turn;
        if (felt)
        {
            builder.AddBox(name, where, hi - lo, material);
        }
        else
        {
            builder.AddMesh(name, where, Primitives::Box(hi - lo), material, false);
        }
    };
    const auto rod = [&](const glm::vec3& a, const glm::vec3& b, float radius)
    {
        Transform where;
        where.position = (a + b) * 0.5f;
        where.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(b - a));
        builder.AddMesh("site_pad_rail", where, Primitives::Cylinder(radius, glm::length(b - a), 10), materials.steel, false);
    };
    const bool sea = layout.outline.empty();
    Transform placed;
    placed.position = origin;
    placed.rotation = turn;

    // Its slab, set into the ground, and the marks on it: a line in from its edge all round, and a square where the shuttle stands.
    if (!sea)
    {
        MeshData slab;
        const uint32_t count = static_cast<uint32_t>(layout.outline.size());
        const auto face = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d)
        {
            const glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
            const uint32_t first = static_cast<uint32_t>(slab.vertices.size());
            for (const glm::vec3& p : {a, b, c, d})
            {
                slab.vertices.push_back(MeshVertex{p, normal, {p.x + p.z, p.y}});
            }
            for (const uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u})
            {
                slab.indices.push_back(first + i);
            }
        };
        constexpr float kLip = 0.04f; // (its edge taken off, so light finds it)
        const auto in = [&](const glm::vec2& p) { return p * (1.0f - kLip / glm::length(layout.half)); };
        slab.vertices.push_back(MeshVertex{{0.0f, kTop, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}});
        for (const glm::vec2& p : layout.outline)
        {
            slab.vertices.push_back(MeshVertex{{in(p).x, kTop, in(p).y}, {0.0f, 1.0f, 0.0f}, {p.x, p.y}});
        }
        for (uint32_t k = 0; k < count; ++k)
        {
            const uint32_t next = (k + 1) % count;
            for (const uint32_t i : {0u, next + 1, k + 1})
            {
                slab.indices.push_back(i);
            }
            const glm::vec2 p = layout.outline[k];
            const glm::vec2 q = layout.outline[next];
            face({in(p).x, kTop, in(p).y}, {in(q).x, kTop, in(q).y}, {q.x, kTop - kLip, q.y}, {p.x, kTop - kLip, p.y});
            face({p.x, kTop - kLip, p.y}, {q.x, kTop - kLip, q.y}, {q.x, -0.5f, q.y}, {p.x, -0.5f, p.y});
        }
        builder.AddMesh("site_pad", placed, slab, materials.slab, true);

        builder.SetShadows(false);
        MeshData marks;
        const auto line = [&](const glm::vec2& a, const glm::vec2& b, float wide)
        {
            const glm::vec2 way = glm::normalize(b - a);
            const glm::vec2 side{-way.y * wide * 0.5f, way.x * wide * 0.5f};
            const uint32_t first = static_cast<uint32_t>(marks.vertices.size());
            for (const glm::vec2& p : {a - side, b - side, b + side, a + side})
            {
                marks.vertices.push_back(MeshVertex{{p.x, kTop + 0.006f, p.y}, {0.0f, 1.0f, 0.0f}, p});
            }
            for (const uint32_t i : {0u, 2u, 1u, 0u, 3u, 2u})
            {
                marks.indices.push_back(first + i);
            }
        };
        for (uint32_t k = 0; k < count; ++k)
        {
            const float scale = 1.0f - 0.75f / std::min(layout.half.x, layout.half.y);
            line(layout.outline[k] * scale, layout.outline[(k + 1) % count] * scale, 0.12f);
        }
        for (const float sx : {-1.0f, 1.0f})
        {
            for (const float sz : {-1.0f, 1.0f})
            {
                // (The corners of the square only.)
                const glm::vec2 corner{sx * 5.2f, sz * 6.6f};
                line(corner + glm::vec2(sx * 0.1f, 0.0f), corner - glm::vec2(sx * 1.8f, 0.0f), 0.2f);
                line(corner, corner - glm::vec2(0.0f, sz * 1.8f), 0.2f);
            }
        }
        builder.AddMesh("site_pad_mark", placed, marks, materials.paint, false);
        builder.SetShadows(true);
    }

    for (const Deck& deck : layout.decks)
    {
        const glm::vec2 size = deck.hi - deck.lo;
        if (sea)
        {
            // Plate over beams, on posts down into the sea and braced back under the platform.
            box("site_pad_deck", {deck.lo.x, deck.top - 0.12f, deck.lo.y}, {deck.hi.x, deck.top, deck.hi.y}, materials.deck, true);
            for (const float z : {deck.lo.y + 0.15f, (deck.lo.y + deck.hi.y) * 0.5f, deck.hi.y - 0.15f})
            {
                box("site_pad_beam", {deck.lo.x + 0.05f, deck.top - 0.42f, z - 0.09f}, {deck.hi.x - 0.05f, deck.top - 0.12f, z + 0.09f}, materials.steel, false);
            }
            if (size.x * size.y > 6.0f)
            {
                for (const float x : {deck.lo.x + 0.5f, deck.hi.x - 0.5f})
                {
                    for (const float z : {deck.lo.y + 0.5f, deck.hi.y - 0.5f})
                    {
                        Transform post;
                        const float high = deck.top - 0.42f + legs;
                        post.position = at({x, z}, (deck.top - 0.42f - legs) * 0.5f);
                        builder.AddMesh("site_pad_post", post, Primitives::Cylinder(0.16f, high, 14), materials.steel, true);
                    }
                }
            }
        }
        else
        {
            // Poured, its edge bound in steel.
            box("site_pad_deck", {deck.lo.x, -0.5f, deck.lo.y}, {deck.hi.x, deck.top, deck.hi.y}, materials.slab, true);
            for (const float z : {deck.lo.y, deck.hi.y})
            {
                const float s = z == deck.lo.y ? -1.0f : 1.0f;
                box("site_pad_edge", {deck.lo.x - 0.015f, deck.top - 0.14f, z - s * 0.06f}, {deck.hi.x + 0.015f, deck.top + 0.008f, z + s * 0.015f}, materials.steel, false);
            }
            for (const float x : {deck.lo.x, deck.hi.x})
            {
                const float s = x == deck.lo.x ? -1.0f : 1.0f;
                box("site_pad_edge", {x - s * 0.06f, deck.top - 0.138f, deck.lo.y}, {x + s * 0.014f, deck.top + 0.007f, deck.hi.y}, materials.steel, false);
            }
        }
    }

    for (const Stair& stair : layout.stairs)
    {
        const int steps = stair.Steps();
        const float rise = (stair.high - stair.low) / static_cast<float>(steps);
        const glm::vec2 across{-stair.up.y, stair.up.x};
        const auto span = [&](const char* name, float s0, float s1, float a0, float a1, float y0, float y1, const Material& material, bool felt)
        {
            const glm::vec2 p = stair.foot + stair.up * s0 + across * a0;
            const glm::vec2 q = stair.foot + stair.up * s1 + across * a1;
            box(name, {p.x, y0, p.y}, {q.x, y1, q.y}, material, felt);
        };
        const float half = stair.width * 0.5f;
        for (int k = 0; k + 1 < steps; ++k)
        {
            const float top = stair.low + rise * static_cast<float>(k + 1);
            const float s = kRun * static_cast<float>(k);
            if (sea)
            {
                span("site_pad_tread", s, s + kRun + 0.02f, -half, half, top - 0.05f, top, materials.deck, true);
            }
            else
            {
                span("site_pad_step", s, stair.Length(), -half, half, top - rise - (k == 0 ? 0.05f : 0.0f), top, materials.slab, true);
                span("site_pad_nosing", s - 0.004f, s + 0.05f, -half, half, top - 0.02f, top + 0.004f, materials.steel, false);
            }
        }
        // A stringer either side of steel ones, and a rail up each side on its two posts.
        const glm::vec2 low = stair.foot;
        const glm::vec2 high = stair.foot + stair.up * stair.Length();
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec2 off = across * side * (half + (sea ? 0.0f : -0.05f));
            const glm::vec3 a = at(low + off, stair.low + rise);
            const glm::vec3 b = at(high + off, stair.high);
            if (sea)
            {
                Transform where;
                where.position = (a + b) * 0.5f - glm::vec3(0.0f, 0.14f, 0.0f);
                where.rotation = glm::rotation(glm::vec3(0.0f, 1.0f, 0.0f), glm::normalize(b - a));
                builder.AddMesh("site_pad_stringer", where, Primitives::Cylinder(0.055f, glm::length(b - a) + 0.1f, 10), materials.steel, false);
            }
            const glm::vec3 hand{0.0f, kRailHigh - 0.1f, 0.0f};
            rod(a, a + hand, 0.024f);
            rod(b - glm::vec3(0.0f, 0.1f, 0.0f), b + hand, 0.024f);
            rod(a + hand, b + hand, 0.024f);
            rod(a + hand * 0.5f, b + hand * 0.5f, 0.016f);
            // (Felt: nobody steps off its side.)
            Transform felt;
            felt.position = (a + b) * 0.5f + hand * 0.5f;
            felt.rotation = turn * glm::angleAxis(std::atan2(stair.up.x, stair.up.y), glm::vec3(0.0f, 1.0f, 0.0f));
            builder.AddSolid(felt, {0.06f, hand.y + (stair.high - stair.low) * 0.5f, stair.Length()});
        }
    }

    for (const Rail& rail : layout.rails)
    {
        const float length = glm::distance(rail.a, rail.b);
        const int bays = std::max(1, static_cast<int>(std::ceil(length / 1.8f)));
        for (int k = 0; k <= bays; ++k)
        {
            const glm::vec2 p = glm::mix(rail.a, rail.b, static_cast<float>(k) / static_cast<float>(bays));
            rod(at(p, rail.y - 0.02f), at(p, rail.y + kRailHigh), 0.024f);
        }
        rod(at(rail.a, rail.y + kRailHigh), at(rail.b, rail.y + kRailHigh), 0.024f);
        rod(at(rail.a, rail.y + kRailHigh * 0.52f), at(rail.b, rail.y + kRailHigh * 0.52f), 0.016f);
        const glm::vec2 way = rail.b - rail.a;
        Transform felt;
        felt.position = at((rail.a + rail.b) * 0.5f, rail.y + kRailHigh * 0.5f);
        felt.rotation = turn * glm::angleAxis(std::atan2(way.x, way.y), glm::vec3(0.0f, 1.0f, 0.0f));
        builder.AddSolid(felt, {0.06f, kRailHigh, length});
    }

    const auto stand = [&](const std::string& model, const glm::vec2& p, float y, float yaw)
    {
        Transform where;
        where.position = at(p, y);
        where.rotation = turn * glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::vec3 lo{0.0f};
        glm::vec3 hi{0.0f};
        for (const PropKit::Part& part : PropKit::Find(model))
        {
            builder.AddMesh(model, where, part.mesh, part.kind == FacilityMap::Piece::Kind::Own ? materials.lens : FacilityMap::PartMaterial(part.kind), false);
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                lo = glm::min(lo, vertex.position);
                hi = glm::max(hi, vertex.position);
            }
        }
        // (A little inside all it reaches: a tow bar or a hose's end is stepped over.)
        if (hi.y > 0.25f)
        {
            Transform felt = where;
            const glm::vec3 size = (hi - lo) * glm::vec3(0.92f, 1.0f, 0.86f);
            felt.position = where.position + where.rotation * ((lo + hi) * 0.5f);
            builder.AddSolid(felt, size);
        }
    };
    builder.SetDrawDistance(220.0f);
    for (const Prop& prop : layout.props)
    {
        stand(prop.model, prop.at, prop.y, prop.yaw);
    }
    for (const glm::vec2& lamp : layout.lamps)
    {
        stand("pad_edge_lamp", lamp, kTop, 0.0f);
    }
    builder.SetDrawDistance(0.0f);
}

} // namespace pred::SitePads
