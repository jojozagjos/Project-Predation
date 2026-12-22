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

// The clear dark of its top, and its broken sides, white with the cracks in them
constexpr uint32_t kClear = 0xFF211A0Eu;
constexpr uint32_t kBroken = 0xFFBDA880u;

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

MeshData ThinIce::Rim(float level) const
{
    MeshData mesh;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 91.0f) + std::abs(at.y * 57.0f)) + 11u);
    // Broken unevenly, with teeth of it left standing out over the water
    std::vector<glm::vec3> edges;
    std::vector<glm::vec3> top;
    std::vector<glm::vec3> under;
    std::vector<glm::vec3> back;
    for (size_t k = 0; k < edge.size(); ++k)
    {
        const glm::vec2 a = edge[k];
        const glm::vec2 b = edge[(k + 1) % edge.size()];
        const int steps = std::max(static_cast<int>(glm::distance(a, b) / 0.22f), 1);
        for (int s = 0; s < steps; ++s)
        {
            const glm::vec2 p = glm::mix(a, b, static_cast<float>(s) / static_cast<float>(steps));
            const glm::vec2 inward = glm::normalize(at - p);
            const float thick = glm::mix(kThin, kThick, random.Range(0.25f, 0.8f));
            const float tooth = random.Unit();
            const glm::vec2 lip = p + inward * (0.03f + 0.38f * tooth * tooth * tooth + random.Range(0.0f, 0.07f));
            const glm::vec2 foot = lip + inward * random.Range(-0.1f, 0.05f);
            edges.push_back({p.x, level + 0.012f, p.y});
            top.push_back({lip.x, level + 0.012f, lip.y});
            under.push_back({foot.x, level - thick, foot.y});
            back.push_back({p.x - inward.x * 0.25f, level - kThin, p.y - inward.y * 0.25f});
        }
    }
    for (size_t k = 0; k < top.size(); ++k)
    {
        const size_t n = (k + 1) % top.size();
        const glm::vec3 inward = glm::normalize(glm::vec3(at.x, level, at.y) - top[k]);
        Face(mesh, {edges[k], edges[n], top[n], top[k]}, {0.0f, 1.0f, 0.0f}, kClear);
        Face(mesh, {top[k], top[n], under[n], under[k]}, inward, kBroken);
        Face(mesh, {under[k], under[n], back[n], back[k]}, {0.0f, -1.0f, 0.0f}, kBroken);
    }
    return mesh;
}

std::vector<ThinIce::Slab> ThinIce::Slabs(float level) const
{
    std::vector<Slab> slabs;
    SeededRandom random(static_cast<uint64_t>(std::abs(at.x * 37.0f) + std::abs(at.y * 113.0f)) + 5u);
    const glm::vec2 heart = at + glm::vec2(random.Range(-0.2f, 0.2f), random.Range(-0.2f, 0.2f)) * reach;
    const auto slab = [&](const std::vector<glm::vec2>& corners, bool inner)
    {
        // Its sides broken, not cut
        std::vector<glm::vec2> outline;
        for (size_t k = 0; k < corners.size(); ++k)
        {
            const glm::vec2 a = corners[k];
            const glm::vec2 b = corners[(k + 1) % corners.size()];
            const float length = glm::distance(a, b);
            const int steps = std::clamp(static_cast<int>(length / 0.35f), 1, 6);
            const glm::vec2 side = length > 1.0e-3f ? glm::vec2(-(b.y - a.y), b.x - a.x) / length : glm::vec2(0.0f);
            for (int s = 0; s < steps; ++s)
            {
                outline.push_back(glm::mix(a, b, static_cast<float>(s) / static_cast<float>(steps)) + side * (s > 0 ? random.Range(0.0f, 0.13f) : 0.0f));
            }
        }
        glm::vec2 middle{0.0f};
        for (const glm::vec2& p : outline)
        {
            middle += p / static_cast<float>(outline.size());
        }
        Slab made;
        made.sinks = random.Unit() < (inner ? 0.75f : 0.3f);
        made.lean = {random.Range(-0.2f, 0.2f), random.Range(-0.2f, 0.2f)};
        const float thick = random.Range(0.8f, 1.5f) * kThin;
        // A tenth of it over the water, with a gap round it
        const float top = thick * 0.12f;
        made.at = {middle.x, level + 0.01f, middle.y};
        std::vector<glm::vec3> over;
        std::vector<glm::vec3> under;
        for (const glm::vec2& p : outline)
        {
            const glm::vec2 q = (p - middle) * random.Range(0.86f, 0.92f);
            over.push_back({q.x, top, q.y});
            under.push_back({q.x * 0.94f, top - thick, q.y * 0.94f});
        }
        for (size_t k = 0; k < over.size(); ++k)
        {
            const size_t n = (k + 1) % over.size();
            Face(made.mesh, {glm::vec3(0.0f, top, 0.0f), over[k], over[n]}, {0.0f, 1.0f, 0.0f}, kClear);
            Face(made.mesh, {glm::vec3(0.0f, top - thick, 0.0f), under[k], under[n]}, {0.0f, -1.0f, 0.0f}, kBroken);
            Face(made.mesh, {over[k], over[n], under[n], under[k]}, over[k] + over[n], kBroken);
        }
        slabs.push_back(std::move(made));
    };
    for (size_t k = 0; k < edge.size(); ++k)
    {
        const glm::vec2 a = edge[k];
        const glm::vec2 b = edge[(k + 1) % edge.size()];
        const float in = random.Range(0.45f, 0.62f);
        const glm::vec2 ia = glm::mix(heart, a, 0.53f);
        const glm::vec2 ib = glm::mix(heart, b, 0.53f);
        slab({a, b, glm::mix(ib, b, in * 0.2f), glm::mix(ia, a, in * 0.2f)}, false);
        slab({ia, ib, heart}, true);
    }
    return slabs;
}

} // namespace pred
