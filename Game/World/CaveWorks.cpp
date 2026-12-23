#include "Game/World/CaveWorks.h"

#include "Engine/Core/Math.h"
#include "Engine/Render/Primitives.h"
#include "Game/Creature/CreatureTraits.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr float kStep = 0.5f;
constexpr float kGauge = 0.38f; // each rail out from the middle
constexpr float kStretch = 10.0f;
// The timber set's own size: out to the outside of its posts, and up to the top of its cap
constexpr float kSetHalf = 1.07f;
constexpr float kSetHigh = 2.52f;
constexpr float kSetUnder = 2.28f;

void Append(MeshData& mesh, MeshData part, const Transform& where)
{
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (MeshVertex& vertex : part.vertices)
    {
        vertex.position = where.position + where.rotation * vertex.position;
        vertex.normal = where.rotation * vertex.normal;
        mesh.vertices.push_back(vertex);
    }
    for (const uint32_t index : part.indices)
    {
        mesh.indices.push_back(base + index);
    }
}

// A bar from one point to another
void Bar(MeshData& mesh, const glm::vec3& a, const glm::vec3& b, float wide, float high)
{
    const glm::vec3 run = b - a;
    const float length = glm::length(run);
    if (length < 1.0e-3f)
    {
        return;
    }
    Transform where;
    where.position = (a + b) * 0.5f;
    const float flat = std::hypot(run.x, run.z);
    where.rotation = glm::angleAxis(std::atan2(run.x, run.z), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(-std::atan2(run.y, flat), glm::vec3(1.0f, 0.0f, 0.0f));
    Append(mesh, Primitives::Box({wide, high, length}), where);
}
} // namespace

CaveWorks CaveWorks::Of(const SitePlan::Cave& cave)
{
    CaveWorks works;
    const size_t worked = std::min(static_cast<size_t>(std::max(cave.worked, 0)), cave.passages.size());
    if (worked == 0)
    {
        return works;
    }
    // From the doorway on through each passage, its corners cut round
    std::vector<glm::vec3> rough{cave.mouth + cave.out * 0.5f, cave.mouth + cave.out * cave.adit};
    for (size_t p = 0; p < worked; ++p)
    {
        const SitePlan::Cave::Passage& passage = cave.passages[p];
        rough.push_back(passage.b - glm::vec3(0.0f, passage.radius * 0.55f, 0.0f));
    }
    for (int pass = 0; pass < 3; ++pass)
    {
        std::vector<glm::vec3> cut{rough.front()};
        for (size_t i = 0; i + 1 < rough.size(); ++i)
        {
            cut.push_back(glm::mix(rough[i], rough[i + 1], i == 0 ? 0.0f : 0.25f));
            cut.push_back(glm::mix(rough[i], rough[i + 1], i + 2 == rough.size() ? 1.0f : 0.75f));
        }
        rough = std::move(cut);
    }
    {
        float carry = 0.0f;
        for (size_t i = 0; i + 1 < rough.size(); ++i)
        {
            const float length = glm::distance(rough[i], rough[i + 1]);
            float t = carry;
            for (; t < length; t += kStep)
            {
                works.line.push_back(glm::mix(rough[i], rough[i + 1], t / length));
            }
            carry = t - length;
        }
        for (glm::vec3& at : works.line)
        {
            at.y = cave.FloorUnder(at + glm::vec3(0.0f, 0.3f, 0.0f));
        }
        // Laid even over the small rises
        const std::vector<glm::vec3> floor = works.line;
        for (size_t i = 0; i < floor.size(); ++i)
        {
            const size_t low = i >= 2 ? i - 2 : 0;
            const size_t high = std::min(i + 2, floor.size() - 1);
            float sum = 0.0f;
            for (size_t k = low; k <= high; ++k)
            {
                sum += floor[k].y;
            }
            works.line[i].y = std::max(sum / static_cast<float>(high - low + 1), floor[i].y - 0.02f);
        }
    }
    const std::vector<glm::vec3>& line = works.line;
    if (line.size() < 8)
    {
        return works;
    }
    const auto wayAt = [&](size_t i)
    {
        glm::vec3 run = line[std::min(i + 1, line.size() - 1)] - line[i > 0 ? i - 1 : 0];
        run.y = 0.0f;
        return glm::length(run) > 1.0e-4f ? glm::normalize(run) : cave.out;
    };
    SeededRandom random(static_cast<uint64_t>(cave.seed) ^ 0x3A1ull);

    // The sets, each to the walls and roof where it stands
    const size_t from = static_cast<size_t>((cave.adit + 1.5f) / kStep);
    struct Hang
    {
        glm::vec3 at;
        bool lamp;
        size_t along; // of the line
        float side;
    };
    std::vector<Hang> hangs;
    int stood = 0;
    size_t next = from;
    for (size_t i = from; i + 2 < line.size(); ++i)
    {
        if (i < next)
        {
            continue;
        }
        const glm::vec3 way = wayAt(i);
        const glm::vec3 across{way.z, 0.0f, -way.x};
        const auto reach = [&](float side)
        {
            float least = 4.0f;
            for (const float up : {0.7f, 1.5f, 2.2f})
            {
                float out = 0.3f;
                while (out < 4.0f && cave.Distance(line[i] + across * (side * out) + glm::vec3(0.0f, up, 0.0f)) < -0.05f)
                {
                    out += 0.1f;
                }
                least = std::min(least, out);
            }
            return least;
        };
        const float right = reach(1.0f);
        const float left = reach(-1.0f);
        const float half = (right + left) * 0.5f - 0.12f;
        float roof = 1.5f;
        while (roof < 5.0f && cave.Distance(line[i] + glm::vec3(0.0f, roof, 0.0f)) < -0.05f)
        {
            roof += 0.1f;
        }
        const float middle = (right - left) * 0.5f;
        // Not where it opens out, nor where the track would run into a post
        if (half > 2.3f || half - std::abs(middle) < 0.95f || roof < 2.35f)
        {
            next = i + 2;
            continue;
        }
        Set set;
        set.at = line[i] + across * middle;
        set.at.y = cave.FloorUnder(set.at + glm::vec3(0.0f, 0.3f, 0.0f));
        set.way = way;
        set.wide = half / kSetHalf;
        set.high = std::clamp(roof - 0.12f, 2.3f, 3.0f) / kSetHigh;
        works.sets.push_back(set);
        hangs.push_back({set.at + across * (half * 0.55f) + glm::vec3(0.0f, kSetUnder * set.high, 0.0f), stood % 3 == 0, i, middle + half * 0.8f});
        ++stood;
        next = i + static_cast<size_t>(random.Range(2.6f, 3.4f) / kStep);
    }

    // Its track, to the end of the dug part
    MeshData rails;
    MeshData sleepers;
    float since = 0.0f;
    float laid = 0.0f;
    const auto finish = [&]()
    {
        if (!rails.indices.empty())
        {
            Stretch stretch;
            stretch.rails = std::move(rails);
            stretch.sleepers = std::move(sleepers);
            works.stretches.push_back(std::move(stretch));
        }
        rails = {};
        sleepers = {};
        laid = 0.0f;
    };
    for (size_t i = 0; i + 1 < line.size(); ++i)
    {
        const glm::vec3 wayA = wayAt(i);
        const glm::vec3 wayB = wayAt(i + 1);
        for (const float s : {-1.0f, 1.0f})
        {
            const glm::vec3 up{0.0f, 0.1f, 0.0f};
            const glm::vec3 a = line[i] + glm::vec3(wayA.z, 0.0f, -wayA.x) * (s * kGauge) + up;
            const glm::vec3 b = line[i + 1] + glm::vec3(wayB.z, 0.0f, -wayB.x) * (s * kGauge) + up;
            const glm::vec3 lap = glm::normalize(b - a) * 0.005f;
            Bar(rails, a - lap, b + lap, 0.022f, 0.065f);
            Bar(rails, a - lap + glm::vec3(0.0f, 0.036f, 0.0f), b + lap + glm::vec3(0.0f, 0.036f, 0.0f), 0.045f, 0.016f);
            Bar(rails, a - lap - glm::vec3(0.0f, 0.032f, 0.0f), b + lap - glm::vec3(0.0f, 0.032f, 0.0f), 0.075f, 0.01f);
        }
        const float length = glm::distance(line[i], line[i + 1]);
        since += length;
        laid += length;
        if (since >= 0.65f)
        {
            since -= 0.65f;
            const glm::vec3 across{wayA.z, 0.0f, -wayA.x};
            const glm::vec3 off = wayA * random.Range(-0.03f, 0.03f);
            const float half = 0.62f + random.Range(-0.05f, 0.05f);
            const float lean = random.Range(-0.03f, 0.03f);
            Bar(sleepers, line[i] + off - across * half + wayA * lean + glm::vec3(0.0f, -0.03f, 0.0f), line[i] + off + across * half - wayA * lean + glm::vec3(0.0f, -0.03f, 0.0f), 0.17f, 0.19f);
        }
        if (laid >= kStretch)
        {
            finish();
        }
    }
    // The stop at its end
    {
        const glm::vec3 way = wayAt(line.size() - 1);
        const glm::vec3 across{way.z, 0.0f, -way.x};
        const glm::vec3 end = line.back() - way * 0.4f;
        for (const float s : {-1.0f, 1.0f})
        {
            Bar(sleepers, end + across * (s * kGauge) + glm::vec3(0.0f, 0.08f, 0.0f) - way * 0.7f, end + across * (s * kGauge) + glm::vec3(0.0f, 0.62f, 0.0f), 0.12f, 0.12f);
        }
        Bar(sleepers, end - across * 0.6f + glm::vec3(0.0f, 0.55f, 0.0f), end + across * 0.6f + glm::vec3(0.0f, 0.55f, 0.0f), 0.2f, 0.2f);
    }
    finish();

    // Carts, where the track runs straight and there is room to walk by
    {
        const float railTop = 0.144f;
        const auto room = [&](size_t i, float side)
        {
            float least = 4.0f;
            for (const int step : {-2, 0, 2})
            {
                const size_t k = static_cast<size_t>(static_cast<int>(i) + step);
                const glm::vec3 way = wayAt(k);
                const glm::vec3 across{way.z, 0.0f, -way.x};
                for (const float up : {0.5f, 1.2f, 1.8f})
                {
                    float out = 0.4f;
                    while (out < least && cave.Distance(line[k] + across * (side * out) + glm::vec3(0.0f, up, 0.0f)) < -0.05f)
                    {
                        out += 0.1f;
                    }
                    least = std::min(least, out);
                }
            }
            for (const Set& set : works.sets)
            {
                if (glm::distance(set.at, line[i]) < 1.6f)
                {
                    least -= 0.3f;
                    break;
                }
            }
            return least;
        };
        SeededRandom pick(static_cast<uint64_t>(cave.seed) ^ 0xCA27ull);
        const int most = 2 + static_cast<int>(pick.Range(0.0f, 1.99f));
        size_t first = from + 4 + static_cast<size_t>(pick.Range(0.0f, 8.0f));
        for (size_t i = first; i + 6 < line.size() && static_cast<int>(works.carts.size()) < most; ++i)
        {
            const glm::vec3 way = glm::normalize(line[i + 2] - line[i - 2]);
            const glm::vec3 flat = wayAt(i);
            const bool straight = glm::dot(wayAt(i - 2), flat) > 0.985f && glm::dot(wayAt(i + 2), flat) > 0.985f && std::abs(way.y) < 0.2f;
            const float bend = std::abs(line[i].y - (line[i - 1].y + line[i + 1].y) * 0.5f);
            if (!straight || bend > 0.03f || line[i].y < cave.water + 0.1f)
            {
                continue;
            }
            // Not in the middle of a chamber
            if (std::any_of(cave.chambers.begin(), cave.chambers.end(), [&](const glm::vec4& c) { return glm::distance(glm::vec2(c.x, c.z), glm::vec2(line[i].x, line[i].z)) < 1.6f; }))
            {
                continue;
            }
            const float right = room(i, 1.0f);
            const float left = room(i, -1.0f);
            const float wider = std::max(right, left);
            if (wider < kCartWide + 1.25f)
            {
                continue;
            }
            Cart cart;
            cart.way = way;
            const float side = right > left ? 1.0f : -1.0f;
            // Gone over the wider side, the track left clear to walk
            if (wider > 2.6f && !works.carts.empty() && std::none_of(works.carts.begin(), works.carts.end(), [](const Cart& c) { return c.over != 0.0f; }))
            {
                cart.over = side;
                cart.way = flat;
                cart.at = line[i] + glm::vec3(flat.z, 0.0f, -flat.x) * (side * 0.95f);
                cart.at.y = cave.FloorUnder(cart.at + glm::vec3(0.0f, 0.4f, 0.0f));
            }
            else
            {
                cart.at = line[i] + glm::vec3(0.0f, railTop, 0.0f);
                cart.loaded = pick.Range(0.0f, 1.0f) < 0.6f;
            }
            works.carts.push_back(cart);
            i += static_cast<size_t>(pick.Range(8.0f, 16.0f) / kStep);
        }
    }

    // Its end at a lamp
    if (!hangs.empty())
    {
        hangs.back().lamp = true;
    }
    const auto strung = [&](size_t h, const glm::vec3& a, const glm::vec3& b, float slack = 0.035f)
    {
        const float sag = slack * glm::distance(a, b);
        MeshData cable;
        constexpr int kPieces = 8;
        glm::vec3 last = a;
        for (int k = 1; k <= kPieces; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(kPieces);
            const glm::vec3 at = glm::mix(a, b, t) - glm::vec3(0.0f, sag * 4.0f * t * (1.0f - t), 0.0f);
            Bar(cable, last, at, 0.02f, 0.02f);
            last = at;
        }
        // Into the stretch nearest it, for its lights
        if (!works.stretches.empty())
        {
            const size_t stretch = std::min(static_cast<size_t>(static_cast<float>(h) / static_cast<float>(hangs.size()) * static_cast<float>(works.stretches.size())),
                                            works.stretches.size() - 1);
            Append(works.stretches[stretch].cable, cable, Transform{});
        }
    };
    // Out of the building over the doorway, along the adit to the first of them
    if (!hangs.empty())
    {
        const glm::vec3 across{cave.out.z, 0.0f, -cave.out.x};
        glm::vec3 last = cave.mouth + across * 0.7f + glm::vec3(0.0f, 2.2f, 0.0f) - cave.out * 0.3f;
        const int spans = std::max(static_cast<int>(cave.adit / 2.5f), 1);
        for (int k = 1; k <= spans; ++k)
        {
            const glm::vec3 at = cave.mouth + across * 0.7f + glm::vec3(0.0f, 2.2f, 0.0f) + cave.out * (cave.adit * static_cast<float>(k) / static_cast<float>(spans));
            strung(0, last, at);
            last = at;
        }
        strung(0, last, hangs.front().at);
    }
    // The cable from one set to the next, a lamp at every third
    for (size_t h = 0; h < hangs.size(); ++h)
    {
        if (hangs[h].lamp)
        {
            Lamp lamp;
            lamp.at = hangs[h].at - glm::vec3(0.0f, 0.1f, 0.0f);
            lamp.along = static_cast<float>(h) / static_cast<float>(hangs.size());
            lamp.drowned = lamp.at.y < cave.water + 0.1f;
            works.lamps.push_back(lamp);
        }
        if (h + 1 == hangs.size())
        {
            continue;
        }
        if (glm::distance(hangs[h].at, hangs[h + 1].at) <= 9.0f)
        {
            strung(h, hangs[h].at, hangs[h + 1].at);
            continue;
        }
        // Where it opens out and there is nothing to hang it from, down the last post, over the floor beside the track, and up the next
        glm::vec3 last = hangs[h].at;
        const size_t first = hangs[h].along;
        const size_t end = hangs[h + 1].along;
        for (size_t i = first; i <= end; ++i)
        {
            if ((i - first) % 4 != 0 && i != end)
            {
                continue;
            }
            const glm::vec3 way = wayAt(i);
            const float t = static_cast<float>(i - first) / static_cast<float>(std::max<size_t>(end - first, 1));
            const float ends = glm::smoothstep(0.0f, 0.15f, std::min(t, 1.0f - t));
            const float out = glm::mix(glm::mix(hangs[h].side, hangs[h + 1].side, t), 0.8f, ends);
            glm::vec3 at = line[i] + glm::vec3(way.z, 0.0f, -way.x) * out;
            at.y = cave.FloorUnder(at + glm::vec3(0.0f, 0.4f, 0.0f)) + 0.02f;
            strung(h, last, at, 0.0f);
            last = at;
        }
        strung(h, last, hangs[h + 1].at, 0.0f);
    }
    return works;
}
} // namespace pred
