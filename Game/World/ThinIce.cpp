#include "Game/World/ThinIce.h"

#include "Game/Creature/CreatureTraits.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
// How far over the line from a to b a place is, inside to the left
float Over(const glm::vec2& a, const glm::vec2& b, const glm::vec2& p)
{
    const glm::vec2 ab = glm::normalize(b - a);
    return ab.x * (p.y - a.y) - ab.y * (p.x - a.x);
}

MeshVertex Between(const MeshVertex& a, const MeshVertex& b, float t)
{
    MeshVertex v = a;
    v.position = glm::mix(a.position, b.position, t);
    v.normal = glm::mix(a.normal, b.normal, t);
    v.uv = glm::mix(a.uv, b.uv, t);
    return v;
}

using Piece = std::vector<MeshVertex>;

// A convex piece cut by a line, what is to its left and to its right
void Split(const Piece& piece, const glm::vec2& a, const glm::vec2& b, Piece& in, Piece& out)
{
    in.clear();
    out.clear();
    for (size_t k = 0; k < piece.size(); ++k)
    {
        const MeshVertex& p = piece[k];
        const MeshVertex& q = piece[(k + 1) % piece.size()];
        const float dp = Over(a, b, {p.position.x, p.position.z});
        const float dq = Over(a, b, {q.position.x, q.position.z});
        (dp >= 0.0f ? in : out).push_back(p);
        if ((dp >= 0.0f) != (dq >= 0.0f))
        {
            const MeshVertex cut = Between(p, q, dp / (dp - dq));
            in.push_back(cut);
            out.push_back(cut);
        }
    }
}

void Add(MeshData& mesh, const Piece& piece)
{
    if (piece.size() < 3)
    {
        return;
    }
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), piece.begin(), piece.end());
    for (uint32_t k = 1; k + 1 < static_cast<uint32_t>(piece.size()); ++k)
    {
        mesh.indices.insert(mesh.indices.end(), {first, first + k, first + k + 1});
    }
}

// Its broken sides, white with the cracks in them
constexpr uint32_t kBroken = 0xFF6E5E42u;
constexpr uint32_t kCrushed = 0xFFC2B29Cu;
constexpr uint32_t kSnowed = 0xFFB8AA98u;

void Face(MeshData& mesh, std::initializer_list<glm::vec3> corners, const glm::vec3& towards, uint32_t colour)
{
    std::vector<glm::vec3> at(corners);
    glm::vec3 normal = glm::cross(at[1] - at[0], at[2] - at[0]);
    normal = glm::length(normal) > 1.0e-8f ? glm::normalize(normal) : towards;
    if (glm::dot(normal, towards) < 0.0f)
    {
        std::reverse(at.begin(), at.end());
        normal = -normal;
    }
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (const glm::vec3& p : at)
    {
        MeshVertex v;
        v.position = p;
        v.normal = normal;
        v.uv = (std::abs(normal.y) > 0.6f ? glm::vec2(p.x, p.z) : glm::vec2(p.x + p.z, p.y)) * 0.35f;
        v.color = colour;
        mesh.vertices.push_back(v);
    }
    for (uint32_t k = 1; k + 1 < static_cast<uint32_t>(at.size()); ++k)
    {
        mesh.indices.insert(mesh.indices.end(), {first, first + k, first + k + 1});
    }
}

// A broken bit of it, about `size` across, lying any way
void Chunk(MeshData& mesh, const glm::vec3& at, float size, SeededRandom& random)
{
    const int sides = 4 + static_cast<int>(random.Unit() * 2.99f);
    const float turn = random.Range(0.0f, glm::two_pi<float>());
    const float thick = size * random.Range(0.35f, 0.9f);
    const glm::vec2 lean{random.Range(-0.35f, 0.35f), random.Range(-0.35f, 0.35f)};
    std::vector<glm::vec3> over;
    std::vector<glm::vec3> under;
    for (int k = 0; k < sides; ++k)
    {
        const float a = turn + glm::two_pi<float>() * (static_cast<float>(k) + random.Range(-0.3f, 0.3f)) / static_cast<float>(sides);
        const glm::vec2 p = glm::vec2(std::cos(a), std::sin(a)) * size * random.Range(0.35f, 0.6f);
        const float up = glm::dot(p, lean);
        over.push_back(at + glm::vec3(p.x, up + thick * 0.4f, p.y));
        under.push_back(at + glm::vec3(p.x * 0.8f, up - thick * 0.6f, p.y * 0.8f));
    }
    const uint32_t colour = random.Unit() < 0.45f ? kSnowed : kCrushed;
    const glm::vec3 top = at + glm::vec3(0.0f, thick * 0.46f, 0.0f);
    for (size_t k = 0; k < over.size(); ++k)
    {
        const size_t n = (k + 1) % over.size();
        Face(mesh, {top, over[k], over[n]}, {0.0f, 1.0f, 0.0f}, colour);
        Face(mesh, {over[k], over[n], under[n], under[k]}, over[k] + over[n] - at * 2.0f, kBroken);
    }
}
}

bool ThinIce::Inside(const glm::vec2& p, float margin) const
{
    if (glm::distance(p, at) > reach)
    {
        return false;
    }
    for (size_t k = 0; k < edge.size(); ++k)
    {
        if (Over(edge[k], edge[(k + 1) % edge.size()], p) < margin)
        {
            return false;
        }
    }
    return true;
}

glm::vec2 ThinIce::Bank(const glm::vec2& p, float out) const
{
    glm::vec2 best = at;
    float nearest = 1.0e9f;
    for (size_t k = 0; k < edge.size(); ++k)
    {
        const glm::vec2 a = edge[k];
        const glm::vec2 ab = edge[(k + 1) % edge.size()] - a;
        const glm::vec2 on = a + ab * std::clamp(glm::dot(p - a, ab) / std::max(glm::dot(ab, ab), 1.0e-6f), 0.0f, 1.0f);
        if (glm::distance(on, p) < nearest)
        {
            nearest = glm::distance(on, p);
            best = on;
        }
    }
    return best + glm::normalize(best - at) * out;
}

bool ThinIce::Bear(float load, float seconds)
{
    // Somebody standing on it has about five seconds, and it never heals
    constexpr float kSeconds = 5.0f;
    if (Open() || load <= 0.0f)
    {
        return false;
    }
    strain = std::min(strain + load * seconds / (kSeconds * std::max(holds, 0.1f)), 1.0f);
    return Open();
}

ThinIce ThinIce::Shot(const glm::vec2& at, float reach)
{
    ThinIce place;
    place.at = at;
    place.reach = reach;
    // Sound but for that: a long while before anybody's weight takes it
    place.holds = 25.0f;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 8.0f) + std::abs(at.y * 8.0f) * 4099.0f) + 29u);
    const int corners = static_cast<int>(random.Range(7.0f, 10.99f));
    const float turn = random.Range(0.0f, glm::two_pi<float>());
    const float narrow = random.Range(0.62f, 1.0f);
    for (int k = 0; k < corners; ++k)
    {
        const float a = glm::two_pi<float>() * (static_cast<float>(k) + random.Range(-0.32f, 0.32f)) / static_cast<float>(corners);
        const glm::vec2 on{std::cos(a) * reach * 0.995f, std::sin(a) * reach * 0.995f * narrow};
        place.edge.push_back(at + glm::vec2(on.x * std::cos(turn) - on.y * std::sin(turn), on.x * std::sin(turn) + on.y * std::cos(turn)));
    }
    return place;
}

std::vector<ThinIce> ThinIce::Plan(const SitePlan& plan, const SiteTerrain& terrain, uint32_t seed)
{
    std::vector<ThinIce> places;
    if (!terrain.HasWater() || terrain.Submerged())
    {
        return places;
    }
    SeededRandom random(static_cast<uint64_t>(seed) * 1409u + 0x1CEu);
    const float level = terrain.WaterLevel();
    const glm::vec2 origin{plan.origin.x, plan.origin.z};
    const glm::vec2 landing{plan.landing.x, plan.landing.z};
    const auto deep = [&](const glm::vec2& p, float by) { return level - terrain.Height(p.x, p.y) > by; };
    constexpr size_t kMost = 9;
    for (int attempt = 0; attempt < 9000 && places.size() < kMost; ++attempt)
    {
        ThinIce place;
        place.at = origin + glm::vec2(random.Range(-0.1f, 1.1f), random.Range(-0.1f, 1.1f)) * plan.size;
        place.reach = random.Range(2.4f, 4.6f);
        place.holds = random.Range(0.7f, 1.4f);
        if (!deep(place.at, 1.9f) || glm::distance(place.at, landing) < 26.0f || plan.InBuilding(place.at, place.reach + 5.0f) ||
            terrain.Road(place.at.x, place.at.y) > 0.0f || terrain.PastRoam(place.at.x, place.at.y) > 0.0f)
        {
            continue;
        }
        if (std::any_of(places.begin(), places.end(), [&](const ThinIce& other) { return glm::distance(other.at, place.at) < other.reach + place.reach + 10.0f; }))
        {
            continue;
        }
        // Its outline: corners on an ellipse, which keeps it convex
        const int corners = static_cast<int>(random.Range(9.0f, 13.99f));
        const float turn = random.Range(0.0f, glm::two_pi<float>());
        const float narrow = random.Range(0.72f, 1.0f);
        bool over = true;
        for (int k = 0; k < corners; ++k)
        {
            const float a = glm::two_pi<float>() * (static_cast<float>(k) + random.Range(-0.32f, 0.32f)) / static_cast<float>(corners);
            const glm::vec2 on{std::cos(a) * place.reach * 0.995f, std::sin(a) * place.reach * 0.995f * narrow};
            const glm::vec2 corner = place.at + glm::vec2(on.x * std::cos(turn) - on.y * std::sin(turn), on.x * std::sin(turn) + on.y * std::cos(turn));
            over = over && deep(corner, 1.5f) && deep(place.at + (corner - place.at) * 1.35f, 0.4f);
            place.edge.push_back(corner);
        }
        if (over)
        {
            places.push_back(std::move(place));
        }
    }
    return places;
}

void ThinIce::Cut(const MeshData& sheet, const std::vector<ThinIce>& places, MeshData& left, std::vector<MeshData>& pieces)
{
    left = MeshData{};
    pieces.assign(places.size(), MeshData{});
    left.vertices = sheet.vertices;
    left.indices.reserve(sheet.indices.size());
    Piece in;
    Piece out;
    std::vector<Piece> kept;
    std::vector<Piece> next;
    std::vector<Piece> offcuts;
    for (size_t t = 0; t + 2 < sheet.indices.size(); t += 3)
    {
        const uint32_t corner[3] = {sheet.indices[t], sheet.indices[t + 1], sheet.indices[t + 2]};
        const glm::vec3& a = sheet.vertices[corner[0]].position;
        const glm::vec3& b = sheet.vertices[corner[1]].position;
        const glm::vec3& c = sheet.vertices[corner[2]].position;
        const glm::vec3 low = glm::min(a, glm::min(b, c));
        const glm::vec3 high = glm::max(a, glm::max(b, c));
        kept.assign(1, Piece{sheet.vertices[corner[0]], sheet.vertices[corner[1]], sheet.vertices[corner[2]]});
        bool cut = false;
        for (size_t p = 0; p < places.size(); ++p)
        {
            const ThinIce& place = places[p];
            if (high.x < place.at.x - place.reach || low.x > place.at.x + place.reach || high.z < place.at.y - place.reach || low.z > place.at.y + place.reach)
            {
                continue;
            }
            next.clear();
            for (const Piece& piece : kept)
            {
                offcuts.clear();
                Piece within = piece;
                for (size_t k = 0; k < place.edge.size() && within.size() >= 3; ++k)
                {
                    Split(within, place.edge[k], place.edge[(k + 1) % place.edge.size()], in, out);
                    if (out.size() >= 3)
                    {
                        offcuts.push_back(out);
                    }
                    within = in;
                }
                if (within.size() < 3)
                {
                    next.push_back(piece);
                    continue;
                }
                cut = true;
                Add(pieces[p], within);
                next.insert(next.end(), offcuts.begin(), offcuts.end());
            }
            kept.swap(next);
        }
        if (!cut)
        {
            left.indices.insert(left.indices.end(), std::begin(corner), std::end(corner));
            continue;
        }
        for (const Piece& piece : kept)
        {
            Add(left, piece);
        }
    }
}

std::vector<ThinIce::Tooth> ThinIce::Teeth() const
{
    std::vector<Tooth> teeth;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 91.0f) + std::abs(at.y * 57.0f)) + 11u);
    // Long shallow bites, and shards of it between
    const float turnA = random.Range(0.0f, glm::two_pi<float>());
    const float turnB = random.Range(0.0f, glm::two_pi<float>());
    float shard = 0.0f;
    for (size_t k = 0; k < edge.size(); ++k)
    {
        const glm::vec2 a = edge[k];
        const glm::vec2 b = edge[(k + 1) % edge.size()];
        const int steps = std::max(static_cast<int>(glm::distance(a, b) / 0.13f), 1);
        for (int s = 0; s < steps; ++s)
        {
            Tooth tooth;
            tooth.edge = glm::mix(a, b, static_cast<float>(s) / static_cast<float>(steps));
            const glm::vec2 inward = glm::normalize(at - tooth.edge);
            const float angle = std::atan2(-inward.y, -inward.x);
            const float bite = 0.5f + 0.3f * std::sin(angle * 5.0f + turnA) + 0.2f * std::sin(angle * 11.0f + turnB);
            // A shard drops away sharply on one side
            shard = shard <= 0.0f || random.Unit() < 0.2f ? random.Range(0.3f, 1.0f) : shard - random.Range(0.12f, 0.4f);
            const float out = 0.05f + 0.3f * bite * bite + 0.16f * std::max(shard, 0.0f) + random.Range(0.0f, 0.04f);
            tooth.lip = tooth.edge + inward * std::min(out, 0.12f * reach + 0.12f);
            tooth.thick = glm::mix(kThin, kThick, random.Range(0.3f, 0.75f));
            teeth.push_back(tooth);
        }
    }
    return teeth;
}

void ThinIce::Fringe(MeshData& sheet) const
{
    if (sheet.indices.size() < 3)
    {
        return;
    }
    // As the sheet nearest it is
    const auto near = [&](const glm::vec2& p)
    {
        size_t best = 0;
        float nearest = 1.0e9f;
        for (size_t v = 0; v < sheet.vertices.size(); ++v)
        {
            const glm::vec2 off = glm::vec2(sheet.vertices[v].position.x, sheet.vertices[v].position.z) - p;
            const float d = glm::dot(off, off);
            if (d < nearest)
            {
                nearest = d;
                best = v;
            }
        }
        return sheet.vertices[best];
    };
    const glm::vec3 one = sheet.vertices[sheet.indices[0]].position;
    const glm::vec3 up = glm::cross(sheet.vertices[sheet.indices[1]].position - one, sheet.vertices[sheet.indices[2]].position - one);
    std::vector<MeshVertex> corners;
    for (const glm::vec2& corner : edge)
    {
        corners.push_back(near(corner));
    }
    const std::vector<Tooth> teeth = Teeth();
    const auto first = static_cast<uint32_t>(sheet.vertices.size());
    for (const Tooth& tooth : teeth)
    {
        const auto closest = std::min_element(corners.begin(), corners.end(), [&](const MeshVertex& p, const MeshVertex& q)
                                              { return glm::distance(glm::vec2(p.position.x, p.position.z), tooth.edge) < glm::distance(glm::vec2(q.position.x, q.position.z), tooth.edge); });
        MeshVertex v = *closest;
        v.position.x = tooth.edge.x;
        v.position.z = tooth.edge.y;
        sheet.vertices.push_back(v);
        v.position.x = tooth.lip.x;
        v.position.z = tooth.lip.y;
        sheet.vertices.push_back(v);
    }
    const auto count = static_cast<uint32_t>(teeth.size());
    for (uint32_t k = 0; k < count; ++k)
    {
        const uint32_t a = first + k * 2;
        const uint32_t b = first + ((k + 1) % count) * 2;
        const glm::vec3 p = sheet.vertices[a].position;
        const bool same = glm::cross(sheet.vertices[b].position - p, sheet.vertices[b + 1].position - p).y * up.y > 0.0f;
        for (const std::initializer_list<uint32_t>& t : {std::initializer_list<uint32_t>{a, b, b + 1}, std::initializer_list<uint32_t>{a, b + 1, a + 1}})
        {
            const uint32_t* v = t.begin();
            sheet.indices.insert(sheet.indices.end(), {v[0], same ? v[1] : v[2], same ? v[2] : v[1]});
        }
    }
}

MeshData ThinIce::Rim(float level) const
{
    MeshData mesh;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 23.0f) + std::abs(at.y * 71.0f)) + 3u);
    const std::vector<Tooth> teeth = Teeth();
    // Its face: crushed white along the top, blue under that, broken in and out
    std::vector<glm::vec3> top;
    std::vector<glm::vec3> waist;
    std::vector<glm::vec3> under;
    std::vector<glm::vec3> back;
    for (const Tooth& tooth : teeth)
    {
        const glm::vec2 inward = glm::normalize(at - tooth.edge);
        const glm::vec2 mid = tooth.lip + inward * random.Range(-0.05f, 0.03f);
        const glm::vec2 foot = tooth.lip + inward * random.Range(-0.12f, 0.02f);
        const glm::vec2 far = tooth.edge - inward * 0.3f;
        top.push_back({tooth.lip.x, level, tooth.lip.y});
        waist.push_back({mid.x, level - tooth.thick * random.Range(0.25f, 0.45f), mid.y});
        under.push_back({foot.x, level - tooth.thick, foot.y});
        back.push_back({far.x, level - kThin, far.y});
    }
    for (size_t k = 0; k < top.size(); ++k)
    {
        const size_t n = (k + 1) % top.size();
        const glm::vec3 inward = glm::normalize(glm::vec3(at.x, level, at.y) - top[k]);
        Face(mesh, {top[k], top[n], waist[n], waist[k]}, inward, kCrushed);
        Face(mesh, {waist[k], waist[n], under[n], under[k]}, inward, kBroken);
        Face(mesh, {under[k], under[n], back[n], back[k]}, {0.0f, -1.0f, 0.0f}, kBroken);
    }
    // What was thrown up on to the ice round it
    const int thrown = static_cast<int>(reach * 9.0f);
    for (int k = 0; k < thrown; ++k)
    {
        const Tooth& tooth = teeth[static_cast<size_t>(random.Unit() * 0.999f * static_cast<float>(teeth.size()))];
        const float r = random.Unit();
        const glm::vec2 p = tooth.edge + glm::normalize(tooth.edge - at) * (0.02f + 1.3f * r * r);
        const float size = random.Range(0.02f, 0.1f) * (1.2f - 0.7f * r);
        Chunk(mesh, {p.x, level + size * 0.18f, p.y}, size, random);
    }
    return mesh;
}

void ThinIce::Strike(const glm::vec2& p)
{
    if (strain > 0.0f)
    {
        return;
    }
    struck = glm::round((p - at) * 8.0f) / 8.0f;
    for (int k = 0; k < 12 && !Inside(at + struck, reach * 0.22f); ++k)
    {
        struck *= 0.8f;
    }
}

ThinIce::Shatter ThinIce::Broken() const
{
    Shatter broken;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 37.0f) + std::abs(at.y * 113.0f)) + 5u);
    const glm::vec2 from = at + struck;
    const int spokes = 6 + static_cast<int>(random.Unit() * 2.0f + std::min(reach, 4.0f) * 0.9f);
    const auto count = static_cast<size_t>(spokes);
    const float most = reach * 2.2f;
    std::vector<float> rings{0.0f};
    for (float r = std::max(reach * random.Range(0.15f, 0.23f), 0.12f); r < most; r *= random.Range(1.5f, 1.95f))
    {
        rings.push_back(r);
    }
    rings.push_back(most * 1.5f);
    std::vector<float> ways;
    for (size_t k = 0; k < count; ++k)
    {
        ways.push_back(glm::two_pi<float>() * (static_cast<float>(k) + random.Range(-0.34f, 0.34f)) / static_cast<float>(spokes));
    }
    std::vector<std::vector<glm::vec2>> meet(rings.size(), std::vector<glm::vec2>(count, from));
    for (size_t r = 1; r < rings.size(); ++r)
    {
        for (size_t k = 0; k < count; ++k)
        {
            ways[k] += random.Range(-0.1f, 0.1f);
            meet[r][k] = from + glm::vec2(std::cos(ways[k]), std::sin(ways[k])) * rings[r] * random.Range(0.84f, 1.16f);
        }
    }
    // A break between two places, never straight
    using Line = std::vector<glm::vec2>;
    const auto jagged = [&](const glm::vec2& a, const glm::vec2& b)
    {
        const glm::vec2 ab = b - a;
        const float length = glm::length(ab);
        const int steps = std::clamp(static_cast<int>(length / 0.13f), 1, 16);
        const glm::vec2 aside = glm::vec2(-ab.y, ab.x) / std::max(length, 1.0e-4f) * std::min(length * 0.06f, 0.09f);
        Line line{a};
        float off = 0.0f;
        for (int k = 1; k < steps; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(steps);
            off = std::clamp(off + random.Range(-0.75f, 0.75f), -1.0f, 1.0f);
            line.push_back(glm::mix(a, b, t + random.Range(-0.25f, 0.25f) / static_cast<float>(steps)) + aside * off * std::min(1.0f, 4.0f * std::min(t, 1.0f - t)));
        }
        line.push_back(b);
        return line;
    };
    std::vector<std::vector<Line>> out(count);
    std::vector<std::vector<Line>> round(rings.size(), std::vector<Line>(count));
    for (size_t k = 0; k < count; ++k)
    {
        for (size_t r = 0; r + 1 < rings.size(); ++r)
        {
            out[k].push_back(jagged(meet[r][k], meet[r + 1][k]));
            if (r > 0)
            {
                round[r][k] = jagged(meet[r][k], meet[r][(k + 1) % count]);
            }
        }
        round[rings.size() - 1][k] = {meet[rings.size() - 1][k], meet[rings.size() - 1][(k + 1) % count]};
    }
    // The first of them run at once, the rest as it is loaded further
    std::vector<float> starts(count);
    std::vector<float> ends(count);
    for (size_t k = 0; k < count; ++k)
    {
        starts[k] = random.Unit() < 0.4f ? random.Range(0.0f, 0.06f) : random.Range(0.06f, 0.46f);
        ends[k] = std::min(starts[k] + random.Range(0.3f, 0.46f), 0.9f);
        Crack spoke;
        spoke.from = starts[k];
        spoke.to = ends[k];
        spoke.wide = random.Range(0.006f, 0.011f) * std::clamp(reach / 2.4f, 0.55f, 1.0f);
        // On past the hole into the sound ice, and stopping there
        const float length = reach * random.Range(1.15f, 1.9f);
        float run = 0.0f;
        for (const Line& part : out[k])
        {
            for (size_t p = spoke.line.empty() ? 0 : 1; p < part.size() && run < length; ++p)
            {
                run += spoke.line.empty() ? 0.0f : glm::distance(spoke.line.back(), part[p]);
                spoke.line.push_back(part[p]);
            }
        }
        // Hairs off the side of it
        float at2 = 0.0f;
        for (size_t p = 1; p + 1 < spoke.line.size(); ++p)
        {
            at2 += glm::distance(spoke.line[p - 1], spoke.line[p]);
            if (random.Unit() > 0.3f)
            {
                continue;
            }
            const glm::vec2 way = glm::normalize(spoke.line[p + 1] - spoke.line[p] + glm::vec2(1.0e-5f));
            const float turn = random.Range(0.4f, 1.1f) * (random.Unit() < 0.5f ? 1.0f : -1.0f);
            const glm::vec2 off{way.x * std::cos(turn) - way.y * std::sin(turn), way.x * std::sin(turn) + way.y * std::cos(turn)};
            Crack hair;
            hair.line = jagged(spoke.line[p], spoke.line[p] + off * random.Range(0.12f, 0.5f) * std::clamp(reach / 2.4f, 0.3f, 1.0f));
            hair.from = glm::mix(spoke.from, spoke.to, std::min(at2 / std::max(run, 0.01f), 1.0f)) + 0.02f;
            hair.to = hair.from + 0.08f;
            hair.wide = spoke.wide * 0.4f;
            broken.cracks.push_back(std::move(hair));
        }
        broken.cracks.push_back(std::move(spoke));
    }
    const auto ringed = [&](size_t r, const Line& line, float late)
    {
        const glm::vec2 middle = (line.front() + line.back()) * 0.5f;
        if (!Inside(middle, -0.25f * reach))
        {
            return;
        }
        Crack crack;
        crack.line = random.Unit() < 0.5f ? line : Line(line.rbegin(), line.rend());
        crack.from = std::clamp(0.22f + 0.5f * rings[r] / (reach * 1.3f) + late + random.Range(0.0f, 0.12f), 0.2f, 0.88f);
        crack.to = std::min(crack.from + 0.1f, 0.97f);
        crack.wide = random.Range(0.004f, 0.008f) * std::clamp(reach / 2.4f, 0.55f, 1.0f);
        broken.cracks.push_back(std::move(crack));
    };
    // What lies between them, as much of it as is over the hole
    const auto piece = [&](Line shape)
    {
        for (size_t k = 0; k < edge.size() && shape.size() >= 3; ++k)
        {
            const glm::vec2 a = glm::mix(at, edge[k], 0.92f);
            const glm::vec2 b = glm::mix(at, edge[(k + 1) % edge.size()], 0.92f);
            Line kept;
            for (size_t p = 0; p < shape.size(); ++p)
            {
                const glm::vec2& one = shape[p];
                const glm::vec2& two = shape[(p + 1) % shape.size()];
                const float d1 = Over(a, b, one);
                const float d2 = Over(a, b, two);
                if (d1 >= 0.0f)
                {
                    kept.push_back(one);
                }
                if ((d1 >= 0.0f) != (d2 >= 0.0f))
                {
                    kept.push_back(glm::mix(one, two, d1 / (d1 - d2)));
                }
            }
            shape.swap(kept);
        }
        if (shape.size() >= 3)
        {
            broken.pieces.push_back(std::move(shape));
        }
    };
    const auto join = [](std::initializer_list<std::pair<const Line*, bool>> parts)
    {
        Line shape;
        for (const auto& [part, back] : parts)
        {
            // Without its last, which the next begins with
            for (size_t p = 0; p + 1 < part->size(); ++p)
            {
                shape.push_back((*part)[back ? part->size() - 1 - p : p]);
            }
        }
        return shape;
    };
    for (size_t k = 0; k < count; ++k)
    {
        const size_t n = (k + 1) % count;
        piece(join({{&out[k][0], false}, {&round[1][k], false}, {&out[n][0], true}}));
        ringed(1, round[1][k], 0.0f);
        for (size_t r = 1; r + 1 < rings.size(); ++r)
        {
            if (r + 2 < rings.size())
            {
                ringed(r + 1, round[r + 1][k], 0.0f);
            }
            // The big ones break across
            if (rings[r + 1] - rings[r] > 0.55f && random.Unit() < 0.55f)
            {
                const Line across = jagged(meet[r][k], meet[r + 1][n]);
                ringed(r, across, 0.12f);
                piece(join({{&out[k][r], false}, {&round[r + 1][k], false}, {&across, true}}));
                piece(join({{&across, false}, {&out[n][r], true}, {&round[r][k], true}}));
            }
            else
            {
                piece(join({{&out[k][r], false}, {&round[r + 1][k], false}, {&out[n][r], true}, {&round[r][k], true}}));
            }
        }
    }
    return broken;
}

MeshData ThinIce::Cracks(const Shatter& broken, float gone, float level) const
{
    MeshData mesh;
    for (size_t c = 0; c < broken.cracks.size(); ++c)
    {
        const Crack& crack = broken.cracks[c];
        float length = 0.0f;
        for (size_t p = 1; p < crack.line.size(); ++p)
        {
            length += glm::distance(crack.line[p - 1], crack.line[p]);
        }
        const float tip = length * std::clamp((gone - crack.from) / std::max(crack.to - crack.from, 0.01f), 0.0f, 1.0f);
        // Opening as more comes on it
        const float opened = crack.wide * (0.6f + 0.6f * std::clamp((gone - crack.from) * 1.6f, 0.0f, 1.0f));
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        float run = 0.0f;
        for (size_t p = 0; p < crack.line.size(); ++p)
        {
            const float before = run;
            run += p > 0 ? glm::distance(crack.line[p - 1], crack.line[p]) : 0.0f;
            glm::vec2 on = crack.line[p];
            if (run > tip)
            {
                on = before >= tip || p == 0 ? on : glm::mix(crack.line[p - 1], crack.line[p], (tip - before) / std::max(run - before, 1.0e-4f));
            }
            const glm::vec2 way = glm::normalize(crack.line[std::min(p + 1, crack.line.size() - 1)] - crack.line[p > 0 ? p - 1 : 0] + glm::vec2(1.0e-6f));
            const uint32_t h = static_cast<uint32_t>(c * 131u + p * 17u) * 2654435761u;
            const float uneven = 0.55f + 0.9f * static_cast<float>(h >> 22) / 1023.0f;
            const bool shows = tip > 0.0f && run < tip + 0.001f && !(gone >= 1.0f && Inside(on, 0.02f));
            const float half = shows ? opened * uneven * std::sqrt(std::clamp(1.0f - run / std::max(tip, 0.01f), 0.0f, 1.0f) * 0.9f + 0.1f) : 0.0f;
            for (const float side : {1.0f, -1.0f})
            {
                MeshVertex v;
                const glm::vec2 at2 = on + glm::vec2(-way.y, way.x) * (half * side);
                v.position = {at2.x, level + 0.006f, at2.y};
                v.normal = {0.0f, 1.0f, 0.0f};
                v.uv = at2 * 0.35f;
                v.color = 0xFFFFFFFFu;
                mesh.vertices.push_back(v);
            }
        }
        for (uint32_t p = 0; p + 1 < static_cast<uint32_t>(crack.line.size()); ++p)
        {
            const uint32_t v = first + p * 2;
            mesh.indices.insert(mesh.indices.end(), {v, v + 1, v + 2, v + 1, v + 3, v + 2, v, v + 2, v + 1, v + 1, v + 2, v + 3});
        }
    }
    return mesh;
}

std::vector<ThinIce::Slab> ThinIce::Slabs(float level) const
{
    std::vector<Slab> slabs;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 71.0f) + std::abs(at.y * 53.0f)) + 9u);
    const float water = level - kFreeboard;
    const glm::vec2 heart = at + struck;
    for (const std::vector<glm::vec2>& outline : Broken().pieces)
    {
        glm::vec2 middle{0.0f};
        for (const glm::vec2& p : outline)
        {
            middle += p / static_cast<float>(outline.size());
        }
        float across = 0.0f;
        for (const glm::vec2& p : outline)
        {
            across = std::max(across, glm::distance(p, middle));
        }
        if (across < 0.045f)
        {
            continue;
        }
        Slab made;
        const float out = glm::distance(middle, at) / reach;
        made.sinks = random.Unit() < (out < 0.4f ? 0.55f : 0.22f);
        // From where it was struck outwards, one after another
        made.lets = 0.42f * glm::distance(middle, heart) / std::max(reach, 0.1f) + 0.5f * random.Unit() * random.Unit() * std::min(reach, 1.5f);
        // The small ones ride up on one another
        const float tip = 0.05f + 0.16f / (0.5f + across);
        made.lean = {random.Range(-tip, tip), random.Range(-tip, tip)};
        const float thick = random.Range(1.0f, 1.7f) * kThin;
        const float top = thick * random.Range(0.18f, 0.32f);
        made.at = {middle.x, water, middle.y};
        made.whole = kFreeboard - top;
        std::vector<glm::vec3> over;
        std::vector<glm::vec3> inner;
        std::vector<glm::vec3> waist;
        std::vector<glm::vec3> under;
        for (const glm::vec2& p : outline)
        {
            const glm::vec2 way = p - middle;
            const float length = std::max(glm::length(way), 1.0e-3f);
            const glm::vec2 dir = way / length;
            const glm::vec2 q = dir * std::max(length * 0.985f - random.Range(0.0f, 0.03f), length * 0.75f);
            const float bevel = random.Range(0.01f, 0.05f);
            over.push_back({q.x, top - random.Range(0.0f, 0.012f), q.y});
            const glm::vec2 in = q - dir * std::min(bevel, length * 0.35f);
            inner.push_back({in.x, top, in.y});
            const glm::vec2 wide = q + dir * random.Range(-0.02f, 0.035f);
            waist.push_back({wide.x, top - thick * random.Range(0.3f, 0.5f), wide.y});
            const glm::vec2 low = q - dir * random.Range(0.0f, 0.08f);
            under.push_back({low.x, top - thick, low.y});
        }
        made.across = across;
        made.face.push_back({0.0f, top + 0.004f, 0.0f});
        made.face.insert(made.face.end(), inner.begin(), inner.end());
        for (size_t k = 0; k < over.size(); ++k)
        {
            const size_t n = (k + 1) % over.size();
            Face(made.mesh, {inner[k], inner[n], over[n], over[k]}, {0.0f, 1.0f, 0.0f}, kCrushed);
            Face(made.mesh, {over[k], over[n], waist[n], waist[k]}, over[k] + over[n], kCrushed);
            Face(made.mesh, {waist[k], waist[n], under[n], under[k]}, over[k] + over[n], kBroken);
            Face(made.mesh, {glm::vec3(0.0f, top - thick, 0.0f), under[k], under[n]}, {0.0f, -1.0f, 0.0f}, kBroken);
        }
        slabs.push_back(std::move(made));
    }
    // And the small stuff between, afloat in rafts
    const int rafts = reach < 1.0f ? 1 : 4 + static_cast<int>(reach);
    const float spread = std::min(1.1f, reach * 0.55f);
    for (int r = 0; r < rafts; ++r)
    {
        const float a = random.Range(0.0f, glm::two_pi<float>());
        const glm::vec2 middle = heart + glm::vec2(std::cos(a), std::sin(a)) * reach * std::sqrt(random.Unit()) * 0.8f;
        Slab raft;
        raft.at = {middle.x, water, middle.y};
        raft.lets = 0.25f;
        raft.whole = -0.3f;
        for (int k = 0; k < 26; ++k)
        {
            const float b = random.Range(0.0f, glm::two_pi<float>());
            const glm::vec2 p = middle + glm::vec2(std::cos(b), std::sin(b)) * spread * std::sqrt(random.Unit());
            if (!Inside(p, std::min(0.3f, reach * 0.2f)))
            {
                continue;
            }
            const float roll = random.Unit();
            Chunk(raft.mesh, {p.x - middle.x, 0.0f, p.y - middle.y}, 0.025f + 0.11f * roll * roll, random);
        }
        if (!raft.mesh.indices.empty())
        {
            slabs.push_back(std::move(raft));
        }
    }
    return slabs;
}

} // namespace pred
