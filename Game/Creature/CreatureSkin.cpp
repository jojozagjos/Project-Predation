#include "Game/Creature/CreatureSkin.h"

#include "Game/World/Surfaces.h"

#include "Engine/Animation/IK.h"
#include "Engine/Core/ParallelFor.h"
#include "Engine/Core/Workers.h"
#include "Engine/Render/MeshSimplify.h"
#include "Engine/Render/Primitives.h"
#include "Engine/Render/Sdf.h"
#include "Engine/Render/SurfaceNets.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <unordered_map>

namespace pred
{
namespace
{
using namespace Sdf;

// What a part of the surface is made of, for painting it
enum class Zone : uint8_t
{
    Skin,
    Bone,
    Hollow, // eye sockets and nostrils
    Gums,   // the inside of the mouth
    Tongue,
    Teeth,
    Claw,
    Plate,
    Membrane,
    Eye,    // the eyeball
    Count
};

// Its parts that open against one another: each is joined and carved on its own, then met with the rest
constexpr size_t kGroups = 3; // the body, the skull and the jaw

struct Shape
{
    enum class Kind : uint8_t
    {
        Cone,
        Ellipsoid,
        Loft
    };
    Kind kind = Kind::Cone;
    glm::vec3 a{0.0f};
    glm::vec3 b{0.0f};
    float ra = 0.0f;
    float rb = 0.0f;
    glm::vec3 centre{0.0f};
    glm::vec3 radii{0.1f};
    glm::mat3 toLocal{1.0f};
    std::shared_ptr<const Loft> loft;
    // Of a loft on more than one bone: each bone, and the slices it has
    struct Stretch
    {
        int bone = 0;
        float from = 0.0f;
        float to = 0.0f;
        float metres = 0.1f; // from one slice to the next
    };
    std::vector<Stretch> stretches;
    float blend = 0.02f; // how far it blends into what is already there
    int bone = 0;
    uint8_t group = 0;
    Zone zone = Zone::Skin;
    bool cut = false; // carved out rather than added
    glm::vec3 lo{0.0f};
    glm::vec3 hi{0.0f};

    float Distance(const glm::vec3& p) const
    {
        switch (kind)
        {
        case Kind::Cone:
            return RoundCone(p, a, b, ra, rb);
        case Kind::Ellipsoid:
            return Ellipsoid(toLocal * (p - centre), radii);
        default:
            return loft->Distance(p);
        }
    }
};

class Sculpture
{
public:
    std::vector<Shape> shapes;
    // How softly each group meets the ones before it
    std::array<float, kGroups> joins{0.02f, 0.02f, 0.005f};

    void Finish(float cell)
    {
        glm::vec3 lo(std::numeric_limits<float>::max());
        glm::vec3 hi(-std::numeric_limits<float>::max());
        for (Shape& shape : shapes)
        {
            glm::vec3 slo;
            glm::vec3 shi;
            if (shape.kind == Shape::Kind::Cone)
            {
                slo = glm::min(shape.a - glm::vec3(shape.ra), shape.b - glm::vec3(shape.rb));
                shi = glm::max(shape.a + glm::vec3(shape.ra), shape.b + glm::vec3(shape.rb));
            }
            else if (shape.kind == Shape::Kind::Ellipsoid)
            {
                const float r = std::max({shape.radii.x, shape.radii.y, shape.radii.z});
                slo = shape.centre - glm::vec3(r);
                shi = shape.centre + glm::vec3(r);
            }
            else
            {
                slo = glm::vec3(std::numeric_limits<float>::max());
                shi = -slo;
                const float cap = std::max(shape.loft->capStart, shape.loft->capEnd);
                for (const Loft::Slice& slice : shape.loft->slices)
                {
                    const float r = std::max({slice.wide, slice.over, slice.under, cap}) * (slice.square > 2.01f ? 1.3f : 1.05f);
                    slo = glm::min(slo, slice.centre - glm::vec3(r));
                    shi = glm::max(shi, slice.centre + glm::vec3(r));
                }
            }
            // Known at least as far off as the coarse sampling looks (SampleDistance)
            const float margin = shape.blend + cell * 8.0f;
            shape.lo = slo - glm::vec3(margin);
            shape.hi = shi + glm::vec3(margin);
            lo = glm::min(lo, shape.lo);
            hi = glm::max(hi, shape.hi);
        }
        m_lo = lo;
        m_hi = hi;
        m_bin = cell * 4.0f;
        m_far = cell * 8.0f;
        const glm::vec3 extent = hi - lo;
        m_nx = std::max(1, static_cast<int>(std::ceil(extent.x / m_bin)));
        m_ny = std::max(1, static_cast<int>(std::ceil(extent.y / m_bin)));
        m_nz = std::max(1, static_cast<int>(std::ceil(extent.z / m_bin)));
        m_bins.assign(static_cast<size_t>(m_nx) * static_cast<size_t>(m_ny) * static_cast<size_t>(m_nz), {});
        // Group by group, so each is done with in turn
        for (size_t group = 0; group < kGroups; ++group)
        {
            for (size_t i = 0; i < shapes.size(); ++i)
            {
                if (shapes[i].group != group)
                {
                    continue;
                }
                const glm::ivec3 from = BinOf(shapes[i].lo);
                const glm::ivec3 to = BinOf(shapes[i].hi);
                for (int z = from.z; z <= to.z; ++z)
                {
                    for (int y = from.y; y <= to.y; ++y)
                    {
                        for (int x = from.x; x <= to.x; ++x)
                        {
                            m_bins[BinIndex(x, y, z)].push_back(static_cast<uint16_t>(i));
                        }
                    }
                }
            }
        }
    }

    glm::vec3 Lo() const { return m_lo; }
    glm::vec3 Hi() const { return m_hi; }

    const std::vector<uint16_t>* Near(const glm::vec3& p) const
    {
        if (p.x < m_lo.x || p.y < m_lo.y || p.z < m_lo.z || p.x >= m_hi.x || p.y >= m_hi.y || p.z >= m_hi.z)
        {
            return nullptr;
        }
        const glm::ivec3 bin = BinOf(p);
        return &m_bins[BinIndex(bin.x, bin.y, bin.z)];
    }

    // Of the parts on one bone alone, as they are carved
    float DistanceOf(int bone, const glm::vec3& p) const
    {
        float d = 1.0e6f;
        uint8_t group = 0;
        for (const Shape& shape : shapes)
        {
            if (!shape.cut && shape.bone == bone)
            {
                const float here = shape.Distance(p);
                d = d > 1.0e5f ? here : SmoothUnion(d, here, shape.blend);
                group = shape.group;
            }
        }
        for (const Shape& shape : shapes)
        {
            if (shape.cut && shape.group == group && d < 1.0e5f)
            {
                d = SmoothCut(d, shape.Distance(p), shape.blend);
            }
        }
        return d;
    }

    // Each group's own, 1e6 where there is none of it near
    std::array<float, kGroups> Groups(const glm::vec3& p) const
    {
        std::array<float, kGroups> d;
        d.fill(1.0e6f);
        const std::vector<uint16_t>* near = Near(p);
        if (near == nullptr)
        {
            return d;
        }
        for (const uint16_t index : *near)
        {
            const Shape& shape = shapes[index];
            if (shape.cut || glm::any(glm::lessThan(p, shape.lo)) || glm::any(glm::greaterThan(p, shape.hi)))
            {
                continue;
            }
            const float here = shape.Distance(p);
            float& own = d[shape.group];
            own = own < 1.0e5f ? SmoothUnion(own, here, shape.blend) : here;
        }
        for (const uint16_t index : *near)
        {
            const Shape& shape = shapes[index];
            if (shape.cut && d[shape.group] < 1.0e5f)
            {
                d[shape.group] = SmoothCut(d[shape.group], shape.Distance(p), shape.blend);
            }
        }
        return d;
    }

    float Distance(const glm::vec3& p) const
    {
        const std::array<float, kGroups> groups = Groups(p);
        float d = m_far;
        bool any = false;
        for (size_t g = 0; g < kGroups; ++g)
        {
            if (groups[g] < 1.0e5f)
            {
                d = any ? SmoothUnion(d, groups[g], joins[g]) : groups[g];
                any = true;
            }
        }
        return d;
    }

private:
    glm::ivec3 BinOf(const glm::vec3& p) const
    {
        const glm::vec3 f = (p - m_lo) / m_bin;
        return {std::clamp(static_cast<int>(f.x), 0, m_nx - 1), std::clamp(static_cast<int>(f.y), 0, m_ny - 1),
                std::clamp(static_cast<int>(f.z), 0, m_nz - 1)};
    }
    size_t BinIndex(int x, int y, int z) const
    {
        return static_cast<size_t>(x) + static_cast<size_t>(m_nx) * (static_cast<size_t>(y) + static_cast<size_t>(m_ny) * static_cast<size_t>(z));
    }

    glm::vec3 m_lo{0.0f};
    glm::vec3 m_hi{0.0f};
    float m_bin = 0.1f;
    float m_far = 0.1f; // what is said of anywhere further off than that
    int m_nx = 1;
    int m_ny = 1;
    int m_nz = 1;
    std::vector<std::vector<uint16_t>> m_bins;
};

// The shortest turn from one direction to another
glm::quat TurnBetween(const glm::vec3& from, const glm::vec3& to)
{
    const float cosine = glm::dot(from, to);
    if (cosine < -0.9999f)
    {
        const glm::vec3 axis = std::abs(from.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        return glm::angleAxis(glm::pi<float>(), glm::normalize(glm::cross(from, axis)));
    }
    const glm::vec3 axis = glm::cross(from, to);
    return glm::normalize(glm::quat(1.0f + cosine, axis.x, axis.y, axis.z));
}

// A piece of fixed geometry, such as a tooth, placed from a mesh built along Y and centred
// A sheet of flesh stood on a line: both faces of it, thickest at its foot, ribbed by what holds it up and drawn in between the ribs.
// `foot` and `top` give its foot and its edge from one end (0) to the other (1), `flat` which way is out from its face
template <typename Foot, typename Top>
MeshData FleshSheet(const Foot& foot, const Top& top, const glm::vec3& flat, float thick, int ribs, int columns, int rows)
{
    MeshData mesh;
    const auto rib = [&](float u) { return 0.5f + 0.5f * std::cos(u * static_cast<float>(ribs) * glm::two_pi<float>()); };
    const auto at = [&](float u, float v, float face)
    {
        const glm::vec3 low = foot(u);
        // Between its ribs the edge falls short of them
        const glm::vec3 high = glm::mix(low, top(u), 0.86f + 0.14f * std::sqrt(rib(u)));
        // Bellied, and bent back a little towards its edge
        const float half = thick * (1.0f - 0.9f * std::pow(v, 0.7f)) * (0.55f + 0.45f * rib(u)) * std::pow(std::max(std::sin(glm::pi<float>() * std::clamp(0.03f + 0.94f * u, 0.0f, 1.0f)), 0.0f), 0.35f);
        const float wave = 0.35f * thick * std::sin(u * 5.0f + v * 2.0f) * v;
        return glm::mix(low, high, v) + flat * (face * half + wave);
    };
    for (const float face : {-1.0f, 1.0f})
    {
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (int j = 0; j <= rows; ++j)
        {
            for (int i = 0; i <= columns; ++i)
            {
                const float u = static_cast<float>(i) / static_cast<float>(columns);
                const float v = static_cast<float>(j) / static_cast<float>(rows);
                MeshVertex vertex;
                vertex.position = at(u, v, face);
                const glm::vec3 on = at(std::min(u + 0.01f, 1.0f), v, face) - at(std::max(u - 0.01f, 0.0f), v, face);
                const glm::vec3 up = at(u, std::min(v + 0.02f, 1.0f), face) - at(u, std::max(v - 0.02f, 0.0f), face);
                glm::vec3 normal = glm::cross(on, up);
                const float length = glm::length(normal);
                normal = length > 1.0e-12f ? normal / length : flat * face;
                vertex.normal = glm::dot(normal, flat * face) < 0.0f ? -normal : normal;
                vertex.uv = {rib(u), v};
                mesh.vertices.push_back(vertex);
            }
        }
        for (int j = 0; j < rows; ++j)
        {
            for (int i = 0; i < columns; ++i)
            {
                const uint32_t a = first + static_cast<uint32_t>(j * (columns + 1) + i);
                const uint32_t b = a + static_cast<uint32_t>(columns + 1);
                for (const std::array<uint32_t, 3>& corners : {std::array<uint32_t, 3>{a, a + 1, b}, std::array<uint32_t, 3>{a + 1, b + 1, b}})
                {
                    const glm::vec3 p = mesh.vertices[corners[0]].position;
                    const bool out = glm::dot(glm::cross(mesh.vertices[corners[1]].position - p, mesh.vertices[corners[2]].position - p), flat * face) > 0.0f;
                    mesh.indices.insert(mesh.indices.end(), {corners[0], out ? corners[1] : corners[2], out ? corners[2] : corners[1]});
                }
            }
        }
    }
    return mesh;
}

MeshData CurvedTooth(const glm::vec3& root, const glm::vec3& tip, const glm::vec3& hook, float radius, float flat)
{
    constexpr int kSides = 10;
    constexpr int kRings = 6;
    MeshData mesh;
    const float length = glm::distance(root, tip);
    const glm::vec3 bend = glm::mix(root, tip, 0.55f) + hook * (length * 0.28f);
    const auto at = [&](float t)
    { return (1.0f - t) * (1.0f - t) * root + 2.0f * (1.0f - t) * t * bend + t * t * tip; };
    const auto along = [&](float t)
    {
        const glm::vec3 d = 2.0f * (1.0f - t) * (bend - root) + 2.0f * t * (tip - bend);
        return glm::length(d) > 1e-6f ? glm::normalize(d) : glm::vec3(0.0f, -1.0f, 0.0f);
    };
    // Its frame across
    const glm::vec3 first = along(0.0f);
    glm::vec3 side = glm::cross(first, hook);
    side = glm::length(side) > 1e-4f ? glm::normalize(side) : glm::normalize(glm::cross(first, glm::vec3(1.0f, 0.0f, 0.0f)));
    for (int r = 0; r <= kRings; ++r)
    {
        const float t = static_cast<float>(r) / static_cast<float>(kRings);
        const glm::vec3 centre = at(t);
        const glm::vec3 forward = along(t);
        const glm::vec3 x = glm::normalize(side - forward * glm::dot(side, forward));
        const glm::vec3 y = glm::cross(forward, x);
        const float swell = t < 0.2f ? 0.85f + 0.75f * t : 1.0f - (t - 0.2f) / 0.8f;
        const float here = radius * std::pow(std::max(swell, 0.0f), 0.85f);
        for (int k = 0; k < kSides; ++k)
        {
            const float angle = static_cast<float>(k) / static_cast<float>(kSides) * glm::two_pi<float>();
            const glm::vec3 out = x * std::cos(angle) * flat + y * std::sin(angle);
            MeshVertex vertex;
            vertex.position = centre + out * here;
            vertex.normal = glm::normalize(x * std::cos(angle) / std::max(flat, 0.2f) + y * std::sin(angle) + forward * 0.25f);
            vertex.uv = {0.0f, t}; // how far out it is, for its paint
            mesh.vertices.push_back(vertex);
        }
    }
    for (int r = 0; r < kRings; ++r)
    {
        for (int k = 0; k < kSides; ++k)
        {
            const uint32_t a = static_cast<uint32_t>(r * kSides + k);
            const uint32_t b = static_cast<uint32_t>(r * kSides + (k + 1) % kSides);
            const uint32_t c = a + kSides;
            const uint32_t d = b + kSides;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, b, d, c});
        }
    }
    // Closed at the root
    MeshVertex foot;
    foot.position = root - first * (radius * 0.3f);
    foot.normal = -first;
    foot.uv = {0.0f, 0.0f};
    const uint32_t closing = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back(foot);
    for (int k = 0; k < kSides; ++k)
    {
        mesh.indices.insert(mesh.indices.end(), {closing, static_cast<uint32_t>((k + 1) % kSides), static_cast<uint32_t>(k)});
    }
    return mesh;
}

glm::mat4 Between(const glm::vec3& a, const glm::vec3& b)
{
    const glm::vec3 along = b - a;
    const float length = glm::length(along);
    const glm::quat turn = length > 1e-5f ? TurnBetween(glm::vec3(0.0f, 1.0f, 0.0f), along / length)
                                          : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return glm::translate(glm::mat4(1.0f), (a + b) * 0.5f) * glm::mat4_cast(turn);
}

float Detail(uint32_t seed, uint32_t n)
{
    uint32_t h = seed * 747796405u + n * 2891336453u + 0x9E3779B9u;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

// The markings' noise, in the creature's own frame at rest
float Lattice(const glm::ivec3& c, uint32_t seed)
{
    uint32_t h = static_cast<uint32_t>(c.x) * 73856093u ^ static_cast<uint32_t>(c.y) * 19349663u ^ static_cast<uint32_t>(c.z) * 83492791u ^ seed * 2654435761u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
}

float SmoothNoise(const glm::vec3& p, uint32_t seed)
{
    const glm::vec3 floorP = glm::floor(p);
    const glm::ivec3 c(floorP);
    glm::vec3 f = p - floorP;
    f = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const auto at = [&](int x, int y, int z) { return Lattice(c + glm::ivec3(x, y, z), seed); };
    const float x00 = glm::mix(at(0, 0, 0), at(1, 0, 0), f.x);
    const float x10 = glm::mix(at(0, 1, 0), at(1, 1, 0), f.x);
    const float x01 = glm::mix(at(0, 0, 1), at(1, 0, 1), f.x);
    const float x11 = glm::mix(at(0, 1, 1), at(1, 1, 1), f.x);
    return glm::mix(glm::mix(x00, x10, f.y), glm::mix(x01, x11, f.y), f.z);
}

float Octaves(glm::vec3 p, uint32_t seed, int octaves)
{
    float value = 0.0f;
    float amount = 0.5f;
    float total = 0.0f;
    for (int o = 0; o < octaves; ++o)
    {
        value += amount * SmoothNoise(p, seed + static_cast<uint32_t>(o) * 101u);
        total += amount;
        p = glm::vec3(p.y * 1.6f + p.z * 1.2f, p.z * 1.6f - p.x * 1.2f, p.x * 1.6f + p.y * 1.2f) * 1.05f + glm::vec3(3.1f, 1.7f, 4.3f);
        amount *= 0.5f;
    }
    return value / total;
}

float NearestPoint(const glm::vec3& p, uint32_t seed)
{
    const glm::vec3 floorP = glm::floor(p);
    const glm::ivec3 c(floorP);
    float nearest = 10.0f;
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            for (int z = -1; z <= 1; ++z)
            {
                const glm::ivec3 cell = c + glm::ivec3(x, y, z);
                const glm::vec3 point = glm::vec3(cell) + glm::vec3(Lattice(cell, seed), Lattice(cell, seed + 7u), Lattice(cell, seed + 13u)) * 0.8f + 0.1f;
                nearest = std::min(nearest, glm::distance(p, point));
            }
        }
    }
    return nearest;
}

// How much of a creature's markings lie at a point on it at rest (0 none, 1 all), by its pattern
float Marking(const CreatureAnatomy& a, const glm::vec3& p, const glm::vec3& n, float unit)
{
    const glm::vec3 q = p / unit;
    const uint32_t seed = a.seed * 31u + 17u;
    // How much of the top of it this is, and of its flanks
    const float top = glm::smoothstep(-0.45f, 0.35f, n.y);
    float m = 0.0f;
    switch (a.pattern)
    {
    case SkinPattern::Mottled:
        m = glm::smoothstep(0.5f, 0.6f, Octaves(q * 0.6f, seed, 4)) * (0.35f + 0.65f * top);
        break;
    case SkinPattern::Spotted:
        m = (1.0f - glm::smoothstep(0.2f, 0.3f, NearestPoint(q, seed))) * (0.25f + 0.75f * top);
        break;
    case SkinPattern::Rosettes:
    {
        const float d = NearestPoint(q * 0.75f, seed);
        m = glm::smoothstep(0.17f, 0.23f, d) * (1.0f - glm::smoothstep(0.3f, 0.37f, d)) * (0.2f + 0.8f * top);
        break;
    }
    case SkinPattern::Striped:
    {
        const float wave = std::sin((p.z / (unit * 1.4f)) * 3.14159f + Octaves(q * 0.35f, seed, 3) * 5.0f);
        m = glm::smoothstep(0.45f, 0.75f, wave) * glm::smoothstep(-0.2f, 0.25f, n.y + 0.15f);
        break;
    }
    case SkinPattern::Banded:
    {
        // Rings round it
        const float wave = std::sin((p.z / (unit * 2.2f)) * 3.14159f + Octaves(q * 0.25f, seed, 2) * 2.0f);
        m = glm::smoothstep(0.35f, 0.6f, wave);
        break;
    }
    case SkinPattern::Saddle:
    {
        const float edge = (Octaves(q * 0.5f, seed, 3) - 0.5f) * 0.35f;
        m = glm::smoothstep(0.25f, 0.55f, n.y + edge) * glm::smoothstep(0.15f, 0.45f, p.y / std::max(a.TopHeight(), 0.1f) + edge);
        break;
    }
    case SkinPattern::Veined:
    {
        const float ridge = 1.0f - std::abs(Octaves(q * 0.7f, seed, 4) * 2.0f - 1.0f);
        m = glm::smoothstep(0.86f, 0.95f, ridge) * (0.5f + 0.5f * top);
        break;
    }
    default:
        break;
    }
    return std::clamp(m * a.patternContrast, 0.0f, 1.0f);
}

// A slice across a head: along it (minus one the tip of the face, nought the middle, then in head lengths behind it), its half
// width in head widths, and its top, its widest and its underside in head depths
struct HeadSlice
{
    float z;
    float wide;
    float top;
    float middle;
    float bottom;
};

struct HeadForm
{
    std::vector<HeadSlice> slices;
    float reach = 1.0f;     // how far the face stands out
    float bow = 0.0f;       // turned down at the tip (less than nought) or up
    float jawShare = 0.75f; // how wide the lower jaw is of the upper
    float jawDeep = 0.15f;
    float eyeZ = -0.2f;
    float eyeRound = 60.0f; // round from the top, degrees
    float eyeSize = 1.0f;
    float beak = 0.0f;
    float teeth = 1.0f;     // how long they are
};

constexpr float kGum = -0.17f;

HeadForm FormOf(const CreatureAnatomy& a)
{
    HeadForm f;
    const float g = kGum;
    const uint32_t kind = static_cast<uint32_t>(Detail(a.seed & ~CreatureSeed::kVariantBits, 5100u) * 2.999f);
    switch (a.headShape)
    {
    case HeadShape::Snout:
        // Long and narrow, a swelling at its tip
        f.slices = {{-1.0f, 0.12f, 0.0f, -0.08f, g},   {-0.86f, 0.14f, 0.03f, -0.07f, g}, {-0.66f, 0.1f, 0.0f, -0.07f, g}, {-0.4f, 0.125f, 0.05f, -0.06f, g}, {-0.2f, 0.2f, 0.19f, -0.04f, g},
                    {-0.05f, 0.31f, 0.33f, 0.0f, g},   {0.1f, 0.41f, 0.36f, 0.0f, -0.3f}, {0.28f, 0.33f, 0.32f, 0.0f, -0.32f}, {0.46f, 0.2f, 0.18f, -0.03f, -0.26f}};
        f.reach = 1.5f;
        f.eyeZ = -0.08f;
        f.eyeRound = 50.0f;
        f.jawDeep = 0.11f;
        f.teeth = 0.8f;
        break;
    case HeadShape::Skull:
        // Gaunt and long behind, the lips drawn off its teeth
        f.slices = {{-1.0f, 0.16f, 0.02f, -0.06f, g}, {-0.72f, 0.2f, 0.1f, -0.03f, g},   {-0.45f, 0.23f, 0.22f, 0.0f, g},    {-0.22f, 0.29f, 0.4f, 0.08f, g},   {0.0f, 0.34f, 0.52f, 0.12f, g},
                    {0.12f, 0.35f, 0.57f, 0.12f, -0.26f}, {0.36f, 0.33f, 0.58f, 0.16f, -0.2f}, {0.62f, 0.27f, 0.52f, 0.16f, -0.08f}, {0.86f, 0.15f, 0.38f, 0.14f, 0.0f}};
        f.reach = 0.95f;
        f.eyeZ = -0.26f;
        f.eyeRound = 66.0f;
        f.eyeSize = 0.85f;
        f.jawDeep = 0.12f;
        f.teeth = 1.25f;
        break;
    case HeadShape::Pitted:
        // A viper's: broad at the back, flat on top
        f.slices = {{-1.0f, 0.16f, 0.05f, -0.06f, g}, {-0.72f, 0.21f, 0.12f, -0.05f, g}, {-0.44f, 0.27f, 0.18f, -0.04f, g}, {-0.22f, 0.33f, 0.26f, -0.02f, g}, {-0.02f, 0.43f, 0.3f, -0.02f, g},
                    {0.13f, 0.5f, 0.29f, -0.02f, -0.3f}, {0.28f, 0.42f, 0.26f, -0.02f, -0.3f}, {0.42f, 0.22f, 0.18f, -0.04f, -0.25f}};
        f.reach = 1.05f;
        f.eyeZ = -0.3f;
        f.eyeRound = 58.0f;
        f.eyeSize = 0.8f;
        f.jawDeep = 0.12f;
        f.teeth = 1.1f;
        break;
    case HeadShape::Beak:
        f.slices = {{-1.0f, 0.06f, 0.02f, -0.07f, g}, {-0.76f, 0.1f, 0.15f, -0.04f, g}, {-0.48f, 0.15f, 0.27f, 0.0f, g}, {-0.22f, 0.24f, 0.4f, 0.04f, g}, {0.0f, 0.33f, 0.44f, 0.04f, g},
                    {0.12f, 0.38f, 0.42f, 0.02f, -0.32f}, {0.3f, 0.31f, 0.38f, 0.02f, -0.3f}, {0.47f, 0.18f, 0.25f, 0.0f, -0.24f}};
        f.reach = 1.1f;
        f.bow = -0.1f;
        f.eyeZ = -0.16f;
        f.eyeRound = 62.0f;
        f.beak = kind == 0u ? 0.7f : 1.0f;
        f.jawDeep = 0.13f;
        break;
    case HeadShape::Maw:
        // Wide as its shoulders, split almost to the back
        f.slices = {{-1.0f, 0.3f, 0.05f, -0.08f, g}, {-0.72f, 0.38f, 0.14f, -0.06f, g}, {-0.44f, 0.43f, 0.23f, -0.04f, g}, {-0.18f, 0.46f, 0.33f, 0.0f, g}, {0.02f, 0.47f, 0.39f, 0.02f, g},
                    {0.17f, 0.47f, 0.4f, 0.02f, -0.36f}, {0.32f, 0.39f, 0.34f, 0.0f, -0.36f}, {0.48f, 0.24f, 0.22f, -0.04f, -0.28f}};
        f.reach = 0.95f;
        f.eyeZ = -0.42f;
        f.eyeRound = 46.0f;
        f.eyeSize = 0.8f;
        f.jawShare = 0.78f;
        f.jawDeep = 0.15f;
        f.teeth = 1.5f;
        break;
    default:
        if (kind == 0u)
        {
            // A hound's
            f.slices = {{-1.0f, 0.13f, 0.1f, -0.06f, g}, {-0.74f, 0.16f, 0.14f, -0.05f, g}, {-0.45f, 0.2f, 0.2f, -0.04f, g}, {-0.21f, 0.28f, 0.35f, 0.0f, g}, {0.0f, 0.37f, 0.43f, 0.02f, g},
                        {0.12f, 0.42f, 0.45f, 0.04f, -0.33f}, {0.3f, 0.34f, 0.42f, 0.04f, -0.33f}, {0.5f, 0.19f, 0.28f, 0.0f, -0.25f}};
            f.eyeZ = -0.2f;
        }
        else if (kind == 1u)
        {
            // Tall and narrow, ridged over the eyes
            f.slices = {{-1.0f, 0.12f, 0.17f, -0.02f, g}, {-0.76f, 0.15f, 0.28f, 0.0f, g}, {-0.46f, 0.17f, 0.32f, 0.02f, g}, {-0.21f, 0.25f, 0.45f, 0.06f, g}, {0.0f, 0.33f, 0.46f, 0.06f, g},
                        {0.12f, 0.38f, 0.42f, 0.02f, -0.36f}, {0.3f, 0.31f, 0.34f, 0.0f, -0.34f}, {0.46f, 0.18f, 0.22f, -0.02f, -0.26f}};
            f.reach = 1.08f;
            f.eyeZ = -0.17f;
            f.eyeRound = 58.0f;
            f.jawDeep = 0.18f;
        }
        else
        {
            // Broad and flat
            f.slices = {{-1.0f, 0.24f, 0.02f, -0.08f, g}, {-0.72f, 0.32f, 0.08f, -0.07f, g}, {-0.42f, 0.37f, 0.15f, -0.06f, g}, {-0.16f, 0.42f, 0.24f, -0.04f, g}, {0.02f, 0.46f, 0.28f, -0.03f, g},
                        {0.14f, 0.46f, 0.27f, -0.03f, -0.28f}, {0.3f, 0.37f, 0.23f, -0.04f, -0.28f}, {0.46f, 0.21f, 0.14f, -0.06f, -0.24f}};
            f.eyeZ = -0.26f;
            f.eyeRound = 42.0f;
            f.jawShare = 0.78f;
            f.jawDeep = 0.12f;
        }
        break;
    }
    // No two of a kind drawn quite alike
    const auto vary = [&](uint32_t n, float by) { return 1.0f + by * (Detail(a.seed & ~CreatureSeed::kVariantBits, n) * 2.0f - 1.0f); };
    const float muzzle = vary(5101u, 0.16f);
    const float crown = vary(5102u, 0.14f);
    const float cheeks = vary(5103u, 0.1f);
    f.reach *= vary(5104u, 0.14f) * std::clamp(a.snout, 0.8f, 1.25f);
    f.bow += 0.06f * (Detail(a.seed & ~CreatureSeed::kVariantBits, 5105u) * 2.0f - 1.0f);
    f.jawDeep *= vary(5106u, 0.12f);
    for (HeadSlice& slice : f.slices)
    {
        slice.wide *= slice.z < -0.3f ? muzzle : cheeks;
        slice.top *= slice.z < -0.3f ? 1.0f : crown;
    }
    return f;
}

// A finger or a toe, or anything drawn out along a bend: smooth from end to end, swelling at its joints
MeshData Digit(const std::array<glm::vec3, 4>& joints, float r0, float r1, float flat, const glm::vec3& upHint, int kSides = 10, int kRings = 15)
{
    MeshData mesh;
    const auto at = [&](float t)
    {
        // Through every joint
        const float s = std::clamp(t, 0.0f, 1.0f) * 3.0f;
        const int i = std::min(static_cast<int>(s), 2);
        const float u = s - static_cast<float>(i);
        const glm::vec3& b = joints[static_cast<size_t>(i)];
        const glm::vec3& c = joints[static_cast<size_t>(i + 1)];
        const glm::vec3 a_ = i > 0 ? joints[static_cast<size_t>(i - 1)] : b * 2.0f - c;
        const glm::vec3 d = i < 2 ? joints[static_cast<size_t>(i + 2)] : c * 2.0f - b;
        return 0.5f * (2.0f * b + (c - a_) * u + (2.0f * a_ - 5.0f * b + 4.0f * c - d) * u * u + (3.0f * b - a_ - 3.0f * c + d) * u * u * u);
    };
    const auto radius = [&](float t)
    {
        const float knuckle = std::exp(-std::pow((t - 0.333f) / 0.075f, 2.0f)) + 0.8f * std::exp(-std::pow((t - 0.667f) / 0.07f, 2.0f));
        return glm::mix(r0, r1, t) * (0.88f + 0.22f * knuckle);
    };
    for (int r = 0; r <= kRings; ++r)
    {
        const float t = static_cast<float>(r) / kRings;
        const glm::vec3 centre = at(t);
        const glm::vec3 along = glm::normalize(at(t + 0.02f) - at(t - 0.02f) + glm::vec3(1e-7f));
        const glm::vec3 side = glm::normalize(glm::cross(along, upHint));
        const glm::vec3 over = glm::cross(side, along);
        const float slope = (radius(t + 0.02f) - radius(t - 0.02f)) / std::max(glm::distance(at(t + 0.02f), at(t - 0.02f)), 1e-5f);
        for (int k = 0; k < kSides; ++k)
        {
            const float angle = static_cast<float>(k) / kSides * glm::two_pi<float>();
            const glm::vec3 out = side * std::cos(angle) + over * (std::sin(angle) * flat);
            MeshVertex vertex;
            vertex.position = centre + out * radius(t);
            vertex.normal = glm::normalize(side * std::cos(angle) + over * (std::sin(angle) / flat) - along * slope);
            mesh.vertices.push_back(vertex);
        }
    }
    for (int r = 0; r < kRings; ++r)
    {
        for (int k = 0; k < kSides; ++k)
        {
            const uint32_t a = static_cast<uint32_t>(r * kSides + k);
            const uint32_t b = static_cast<uint32_t>(r * kSides + (k + 1) % kSides);
            mesh.indices.insert(mesh.indices.end(), {a, a + kSides, b, b, a + kSides, b + kSides});
        }
    }
    return mesh;
}

struct ProfileKey
{
    float t;
    float side;
    float over;
    float under;
};

glm::vec3 Profile(const std::vector<ProfileKey>& keys, float t)
{
    if (t <= keys.front().t)
    {
        return {keys.front().side, keys.front().over, keys.front().under};
    }
    for (size_t i = 0; i + 1 < keys.size(); ++i)
    {
        if (t <= keys[i + 1].t)
        {
            float u = (t - keys[i].t) / std::max(keys[i + 1].t - keys[i].t, 1e-5f);
            u = u * u * (3.0f - 2.0f * u);
            const glm::vec3 a{keys[i].side, keys[i].over, keys[i].under};
            const glm::vec3 b{keys[i + 1].side, keys[i + 1].over, keys[i + 1].under};
            return a + (b - a) * u;
        }
    }
    return {keys.back().side, keys.back().over, keys.back().under};
}

uint32_t PackColour(const glm::vec3& colour, float roughnessScale)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    // Little-endian RGBA8
    return channel(colour.r) | (channel(colour.g) << 8) | (channel(colour.b) << 16) | (channel(roughnessScale) << 24);
}

// Fixed geometry that is not part of the sculpted surface
struct Attached
{
    MeshData mesh;
    int bone = 0;
    Zone zone = Zone::Skin;
    // Where it grows from: one place for all of it, or one for each vertex. It moves as the skin there does
    std::vector<glm::vec3> roots;
    // More than nothing: it moves as all the skin this close about its root does, whichever bones that is on
    float about = 0.0f;
};

} // namespace

const char* BoneKindName(BoneKind kind)
{
    switch (kind)
    {
    case BoneKind::Pelvis:
        return "pelvis";
    case BoneKind::Spine:
        return "spine";
    case BoneKind::Chest:
        return "chest";
    case BoneKind::Neck:
        return "neck";
    case BoneKind::Head:
        return "head";
    case BoneKind::Jaw:
        return "jaw";
    case BoneKind::Upper:
        return "upper limb";
    case BoneKind::Lower:
        return "lower limb";
    case BoneKind::End:
        return "hand or foot";
    case BoneKind::Tail:
        return "tail";
    }
    return "?";
}

std::vector<std::vector<glm::vec3>> HitPieces(const MeshData& mesh, const std::vector<SkinWeights>& weights, int bone, int pieces)
{
    // Where two bones share it, both have it
    constexpr float kShared = 0.3f;
    std::vector<glm::vec3> on;
    glm::vec3 low(1.0e9f);
    glm::vec3 high(-1.0e9f);
    for (size_t v = 0; v < mesh.vertices.size() && v < weights.size(); ++v)
    {
        float share = 0.0f;
        for (size_t k = 0; k < 4; ++k)
        {
            share += weights[v].bone[k] == bone ? weights[v].weight[k] : 0.0f;
        }
        if (share >= kShared)
        {
            on.push_back(mesh.vertices[v].position);
            low = glm::min(low, on.back());
            high = glm::max(high, on.back());
        }
    }
    std::vector<std::vector<glm::vec3>> found(static_cast<size_t>(std::max(pieces, 1)));
    if (on.empty() || pieces <= 1)
    {
        found.front() = std::move(on);
        return found;
    }
    const glm::vec3 size = high - low;
    const int axis = size.x > size.y && size.x > size.z ? 0 : size.y > size.z ? 1 : 2;
    const float thick = size[axis] / static_cast<float>(pieces);
    for (size_t p = 0; p < found.size(); ++p)
    {
        const float from = low[axis] + thick * (static_cast<float>(p) - 0.12f);
        const float to = low[axis] + thick * (static_cast<float>(p) + 1.12f);
        std::copy_if(on.begin(), on.end(), std::back_inserter(found[p]), [&](const glm::vec3& at) { return at[axis] >= from && at[axis] <= to; });
    }
    return found;
}

glm::mat4 BoneFrame(const glm::vec3& head, const glm::vec3& tail, const glm::vec3& up)
{
    const glm::vec3 along = tail - head;
    const glm::vec3 y = glm::length(along) > 1e-6f ? glm::normalize(along) : glm::vec3(0.0f, 1.0f, 0.0f);
    glm::vec3 z = up - y * glm::dot(up, y);
    if (glm::length(z) < 1e-4f)
    {
        const glm::vec3 other = std::abs(y.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        z = other - y * glm::dot(other, y);
    }
    z = glm::normalize(z);
    const glm::vec3 x = glm::cross(y, z);
    glm::mat4 frame(1.0f);
    frame[0] = glm::vec4(x, 0.0f);
    frame[1] = glm::vec4(y, 0.0f);
    frame[2] = glm::vec4(z, 0.0f);
    frame[3] = glm::vec4(head, 1.0f);
    return frame;
}

glm::vec3 LimbPole(const CreatureAnatomy& anatomy, const CreatureAnatomy::Leg& leg)
{
    const LegPair& pair = *leg.pair;
    if (pair.held)
    {
        return glm::normalize(glm::vec3(leg.side * 0.5f, -0.6f, 0.75f));
    }
    if (anatomy.build == BodyBuild::Sprawling && anatomy.plan == BodyPlan::Quadruped)
    {
        return glm::normalize(glm::vec3(leg.side, 0.75f, pair.along < 0.5f ? 0.35f : -0.35f));
    }
    if (anatomy.plan == BodyPlan::Hexapod)
    {
        return glm::normalize(glm::vec3(leg.side, 1.0f, 0.0f));
    }
    if (anatomy.plan == BodyPlan::Crawler)
    {
        // Elbows up and out above the back, like a spider's knees
        return glm::normalize(pair.arm ? glm::vec3(leg.side * 0.55f, 0.8f, 0.6f) : glm::vec3(leg.side * 0.45f, 0.2f, -1.0f));
    }
    return glm::normalize(pair.backwardKnee ? glm::vec3(0.0f, 0.2f, 1.0f) : glm::vec3(0.0f, 0.2f, -1.0f));
}

CreatureSkin CreatureSkin::Build(const CreatureAnatomy& a)
{
    CreatureSkin skin;
    const CreatureAnatomy::RestPose pose = a.Rest();
    const bool crawler = a.plan == BodyPlan::Crawler;
    const glm::mat4 identity(1.0f);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};

    const float scale = std::clamp(std::cbrt(a.length * a.width * a.depth / (0.72f * 0.44f * 0.26f)), 0.25f, 3.5f);
    // Fine enough for a face
    skin.cell = std::clamp(a.OverallLength() * 0.0066f, 0.0075f, 0.015f * std::max(1.0f, a.OverallLength() / 4.0f));
    // Its face finer than the rest of it
    const float fine = std::clamp(std::min(a.headWidth, a.headLength) * 0.018f, skin.cell * 0.38f, skin.cell);

    // The skeleton
    const auto addBone = [&](BoneKind kind, int parent, const glm::vec3& from, const glm::vec3& to, const glm::vec3& boneUp,
                             float radius, int limb = -1)
    {
        SkinBone bone;
        bone.kind = kind;
        bone.parent = parent;
        bone.limb = limb;
        bone.head = from;
        bone.tail = to;
        bone.radius = radius;
        bone.rest = BoneFrame(from, to, boneUp);
        bone.restInverse = glm::inverse(bone.rest);
        skin.bones.push_back(bone);
        return static_cast<int>(skin.bones.size()) - 1;
    };

    // The spine: from behind the rump to in front of the shoulders
    const float halfWidth = a.width * 0.5f;
    const float halfDepth = a.depth * 0.5f;
    const glm::vec3 back = glm::normalize(pose.rump - pose.shoulders);
    const glm::vec3 rumpEnd = pose.rump + back * (a.length * (a.person ? 0.04f : crawler ? 0.1f : 0.14f));
    const glm::vec3 shoulderEnd = pose.shoulders - back * (a.length * (crawler ? 0.1f : 0.08f));
    const float arch = a.depth * (crawler ? 0.28f : 0.1f);
    const auto spineAt = [&](float t)
    { return rumpEnd + (shoulderEnd - rumpEnd) * t + glm::vec3(0.0f, arch * std::sin(glm::pi<float>() * t), 0.0f); };
    const std::array<float, 4> spineT{0.1f, 0.42f, 0.72f, 0.97f};
    skin.pelvis = addBone(BoneKind::Pelvis, -1, spineAt(spineT[0]), spineAt(spineT[1]), up, halfDepth);
    const int midSpine = addBone(BoneKind::Spine, skin.pelvis, spineAt(spineT[1]), spineAt(spineT[2]), up, halfDepth * 0.8f);
    skin.chest = addBone(BoneKind::Chest, midSpine, spineAt(spineT[2]), spineAt(spineT[3]), up, halfDepth);
    skin.spine = {skin.pelvis, midSpine, skin.chest};
    const auto spineBoneAt = [&](float t) { return t < 0.42f ? skin.pelvis : (t < 0.72f ? midSpine : skin.chest); };

    // The neck, the skull and the jaw
    const float hl = a.headLength;
    const float hw = a.headWidth;
    const float hd = a.headDepth;
    const glm::vec3 headBack = pose.head + glm::vec3(0.0f, -hd * (a.person ? 0.2f : 0.12f), hl * (a.person ? 0.22f : 0.28f));
    const glm::vec3 neckMid = (pose.neckBase + headBack) * 0.5f + glm::vec3(0.0f, a.neckLength * 0.05f, 0.0f);
    const float neckRoot = std::max(a.neckThickness * 0.55f, hw * 0.32f);
    const float neckTop = std::max(a.neckThickness * 0.42f, hw * 0.27f);
    const int neckLow = addBone(BoneKind::Neck, skin.chest, pose.neckBase, neckMid, up, neckRoot);
    const int neckHigh = addBone(BoneKind::Neck, neckLow, neckMid, headBack, up, neckTop);
    skin.neck = {neckLow, neckHigh};
    const glm::vec3 headFront = pose.head + glm::vec3(0.0f, -hd * 0.08f, -hl * 0.5f);
    skin.head = addBone(BoneKind::Head, neckHigh, headBack, headFront, up, std::max(hw, hd) * 0.5f);
    // The face, measured from the middle of the head
    const HeadForm head = FormOf(a);
    const float faceLength = hl * 0.62f * head.reach;
    const float faceTipZ = -faceLength;
    const float gumLine = hd * kGum;
    const float tipCap = std::min(head.slices.front().wide * hw * 0.85f, faceLength * 0.3f);
    // From a head's slices (HeadSlice) to metres: the tip's rounded end within its length
    const auto headZ = [&](float z) { return z < 0.0f ? z * (faceLength - tipCap) : z * hl; };
    // How far along the face towards its tip
    const auto faceShare = [](float z) { return std::clamp(-z, 0.0f, 1.0f); };
    const glm::vec3 hinge = pose.head + glm::vec3(0.0f, gumLine + hd * 0.03f, hl * 0.13f);
    // Shaped with its mouth a little open, so its lips and teeth are apart
    const float restGape = glm::radians(a.headShape == HeadShape::Maw ? 15.0f : 11.0f);
    skin.restGape = restGape;
    const glm::mat4 jawTurn = glm::translate(identity, hinge) *
                              glm::mat4_cast(glm::angleAxis(-restGape, glm::vec3(1.0f, 0.0f, 0.0f))) *
                              glm::translate(identity, -hinge);
    const auto onJaw = [&](const glm::vec3& p) { return glm::vec3(jawTurn * glm::vec4(p, 1.0f)); };
    const glm::vec3 chin = onJaw(pose.head + glm::vec3(0.0f, gumLine - hd * head.jawDeep * 0.5f, faceTipZ + hl * 0.02f));
    skin.jaw = addBone(BoneKind::Jaw, skin.head, hinge, chin, up, hw * 0.25f);
    // The tail: a chain drooping more the further it goes
    std::vector<glm::vec3> tailPoints;
    if (a.tailLength > 0.05f)
    {
        glm::vec3 at = pose.tailBase - pose.tailDirection * (a.tailThickness * 1.2f);
        glm::vec3 direction = pose.tailDirection;
        const int count = std::max(a.tailSegments, 3);
        const float step = (a.tailLength + a.tailThickness * 1.2f) / static_cast<float>(count);
        tailPoints.push_back(at);
        int parent = skin.pelvis;
        for (int i = 0; i < count; ++i)
        {
            const glm::vec3 next = at + direction * step;
            const float u = static_cast<float>(i) / static_cast<float>(count);
            parent = addBone(BoneKind::Tail, parent, at, next, up, a.tailThickness * (1.0f - 0.8f * u));
            skin.tail.push_back(parent);
            tailPoints.push_back(next);
            at = next;
            direction = glm::normalize(direction + glm::vec3(0.0f, -0.12f, 0.0f));
        }
    }

    // The limbs, solved to stand exactly as they will on the first frame
    struct LimbShape
    {
        glm::vec3 hip, knee, ankle, toe;
        glm::vec4 radius;
    };
    std::vector<LimbShape> limbShapes;
    for (size_t i = 0; i < pose.legs.size(); ++i)
    {
        const CreatureAnatomy::Leg& leg = pose.legs[i];
        const LegPair& pair = *leg.pair;
        const glm::vec3 ankleTarget = leg.foot + glm::vec3(0.0f, pair.thickness, 0.0f);
        const TwoBoneIKResult ik = SolveTwoBoneIK(leg.hip, ankleTarget, LimbPole(a, leg), pair.upper, pair.lower);
        LimbShape shape;
        shape.hip = leg.hip;
        shape.knee = ik.jointPosition;
        shape.ankle = ik.endPosition;
        shape.toe = shape.ankle + glm::vec3(0.0f, -pair.thickness * 0.5f, -pair.foot);
        const float t = pair.thickness;
        shape.radius = pair.arm ? glm::vec4(1.05f, 0.5f, 0.36f, 0.3f) * t
                       : crawler ? glm::vec4(1.15f, 0.56f, 0.38f, 0.3f) * t
                                 : glm::vec4(1.2f, 0.66f, 0.46f, 0.38f) * t;
        // Never thinner than the skin can be drawn at
        shape.radius = glm::max(shape.radius, glm::vec4(skin.cell * 1.35f));
        limbShapes.push_back(shape);

        glm::vec3 bend = glm::cross(shape.knee - shape.hip, shape.ankle - shape.knee);
        bend = glm::length(bend) > 1e-6f ? glm::normalize(bend) : glm::vec3(leg.side, 0.0f, 0.0f);
        const int parent = (pair.arm && !(pair.held && pair.along > 0.34f)) || pair.along < 0.34f ? skin.chest : (pair.along > 0.66f ? skin.pelvis : midSpine);
        Limb limb;
        limb.arm = pair.arm;
        limb.bend = bend;
        const int limbIndex = static_cast<int>(i);
        limb.upper = addBone(BoneKind::Upper, parent, shape.hip, shape.knee, bend, shape.radius.x, limbIndex);
        limb.lower = addBone(BoneKind::Lower, limb.upper, shape.knee, shape.ankle, bend, shape.radius.y, limbIndex);
        limb.end = addBone(BoneKind::End, limb.lower, shape.ankle, shape.toe, bend, shape.radius.z, limbIndex);
        skin.limbs.push_back(limb);
    }

    // The sculpture
    Sculpture sculpture;
    sculpture.joins = {0.03f * scale, 0.03f * scale, fine * 0.8f};
    const auto cone = [&](const glm::vec3& from, const glm::vec3& to, float r0, float r1, int bone, float blend, Zone zone = Zone::Skin, uint8_t group = 0)
    {
        Shape shape;
        shape.kind = Shape::Kind::Cone;
        shape.a = from;
        shape.b = to;
        shape.ra = r0;
        shape.rb = r1;
        shape.bone = bone;
        shape.blend = blend;
        shape.zone = zone;
        shape.group = group;
        sculpture.shapes.push_back(shape);
    };
    const auto blob = [&](const glm::vec3& centre, const glm::vec3& radii, const glm::quat& turn, int bone, float blend, Zone zone = Zone::Skin, bool cut = false,
                          uint8_t group = 0)
    {
        Shape shape;
        shape.kind = Shape::Kind::Ellipsoid;
        shape.centre = centre;
        shape.radii = glm::max(radii, glm::vec3(1e-3f));
        shape.toLocal = glm::transpose(glm::mat3_cast(turn));
        shape.bone = bone;
        shape.blend = blend;
        shape.zone = zone;
        shape.cut = cut;
        shape.group = group;
        sculpture.shapes.push_back(shape);
    };
    const auto loft = [&](std::shared_ptr<const Loft> drawn, int bone, float blend, Zone zone = Zone::Skin, uint8_t group = 0, bool cut = false)
    {
        Shape shape;
        shape.kind = Shape::Kind::Loft;
        shape.loft = std::move(drawn);
        shape.bone = bone;
        shape.blend = blend;
        shape.zone = zone;
        shape.group = group;
        shape.cut = cut;
        sculpture.shapes.push_back(shape);
    };
    const glm::quat noTurn(1.0f, 0.0f, 0.0f, 0.0f);

    // The torso, drawn through slices from the rump to the shoulders
    std::vector<ProfileKey> keys;
    const float behind = 1.0f - a.taper * 0.6f;
    if (crawler || a.person)
    {
        keys = {{0.0f, 0.26f, 0.3f, 0.32f},  {0.08f, 0.48f, 0.54f, 0.56f}, {0.16f, 0.54f, 0.62f, 0.64f},
                {0.28f, 0.48f, 0.62f, 0.52f}, {0.4f, 0.42f, 0.64f, 0.4f},  {0.55f, 0.6f, 0.8f, 0.84f},
                {0.72f, 0.7f, 0.9f, 1.02f},  {0.86f, 0.86f, 0.86f, 0.84f}, {0.95f, 0.8f, 0.7f, 0.56f}, {1.0f, 0.42f, 0.42f, 0.36f}};
        if (a.build == BodyBuild::Hulking)
        {
            keys = {{0.0f, 0.26f, 0.3f, 0.3f},  {0.1f, 0.5f, 0.6f, 0.52f},   {0.26f, 0.5f, 0.64f, 0.5f}, {0.45f, 0.72f, 0.84f, 0.76f},
                    {0.66f, 1.04f, 1.1f, 1.08f}, {0.84f, 1.2f, 1.14f, 1.0f}, {0.95f, 1.0f, 0.96f, 0.7f}, {1.0f, 0.5f, 0.6f, 0.44f}};
        }
    }
    else
    {
        switch (a.build)
        {
        case BodyBuild::Heavy:
            keys = {{0.0f, 0.46f, 0.46f, 0.46f}, {0.1f, 0.88f, 0.84f, 0.84f}, {0.3f, 0.96f, 0.92f, 1.04f}, {0.55f, 1.0f, 0.96f, 1.1f},
                    {0.75f, 1.05f, 1.04f, 1.1f}, {0.92f, 0.92f, 0.98f, 0.86f}, {1.0f, 0.5f, 0.6f, 0.48f}};
            break;
        case BodyBuild::Hulking:
            keys = {{0.0f, 0.26f, 0.3f, 0.3f},   {0.1f, 0.54f, 0.6f, 0.52f},   {0.28f, 0.56f, 0.7f, 0.5f}, {0.48f, 0.82f, 0.94f, 0.82f},
                    {0.7f, 1.12f, 1.16f, 1.12f}, {0.86f, 1.12f, 1.22f, 1.02f}, {0.95f, 0.9f, 1.02f, 0.74f}, {1.0f, 0.55f, 0.7f, 0.5f}};
            break;
        case BodyBuild::Waisted:
            keys = {{0.0f, 0.12f, 0.14f, 0.16f}, {0.08f, 0.56f, 0.54f, 0.64f}, {0.22f, 0.96f, 0.94f, 1.02f}, {0.36f, 0.84f, 0.84f, 0.86f},
                    {0.47f, 0.4f, 0.52f, 0.38f}, {0.56f, 0.38f, 0.52f, 0.36f}, {0.7f, 0.84f, 0.92f, 0.94f},  {0.86f, 0.9f, 0.94f, 0.9f},
                    {0.95f, 0.7f, 0.74f, 0.62f}, {1.0f, 0.4f, 0.46f, 0.4f}};
            break;
        case BodyBuild::Shelled:
            keys = {{0.0f, 0.42f, 0.36f, 0.34f}, {0.1f, 0.86f, 0.78f, 0.6f},  {0.32f, 1.06f, 1.08f, 0.76f}, {0.58f, 1.08f, 1.12f, 0.8f},
                    {0.82f, 0.94f, 0.92f, 0.76f}, {0.94f, 0.74f, 0.7f, 0.6f}, {1.0f, 0.44f, 0.46f, 0.42f}};
            break;
        case BodyBuild::Sprawling:
            keys = {{0.0f, 0.4f, 0.36f, 0.34f}, {0.1f, 0.82f, 0.66f, 0.56f}, {0.24f, 0.88f, 0.72f, 0.62f}, {0.45f, 1.04f, 0.8f, 0.78f},
                    {0.66f, 1.06f, 0.82f, 0.84f}, {0.84f, 0.96f, 0.8f, 0.76f}, {0.95f, 0.76f, 0.7f, 0.6f}, {1.0f, 0.46f, 0.46f, 0.42f}};
            break;
        default:
            // Deep in the chest and drawn up at the belly
            keys = {{0.0f, 0.34f * behind, 0.36f, 0.34f}, {0.09f, 0.66f * behind, 0.7f, 0.64f}, {0.2f, 0.72f * behind, 0.78f, 0.68f}, {0.36f, 0.72f, 0.8f, 0.56f},
                    {0.55f, 0.86f, 0.9f, 0.86f},        {0.74f, 0.98f, 1.0f, 1.12f},         {0.89f, 0.88f, 0.96f, 0.94f},        {0.96f, 0.7f, 0.78f, 0.68f},
                    {1.0f, 0.44f, 0.54f, 0.46f}};
            break;
        }
        // Slack-bellied, not drawn up
        if (a.belly > 0.0f)
        {
            for (ProfileKey& key : keys)
            {
                key.under = glm::mix(key.under, std::max(key.under, 0.9f), glm::smoothstep(0.05f, 0.2f, key.t) * glm::smoothstep(0.85f, 0.6f, key.t));
            }
        }
    }
    const bool swollen = a.deformity == Deformity::Swollen;
    if (swollen)
    {
        // Out to the sides, and down as far as leaves it clear of the ground
        const float down = std::min(1.75f, 1.0f + a.hipHeight * 0.4f / std::max(halfDepth, 0.01f));
        for (ProfileKey& key : keys)
        {
            const float here = glm::smoothstep(0.02f, 0.26f, key.t) * glm::smoothstep(0.92f, 0.5f, key.t);
            key.side = glm::mix(key.side, 1.5f, here);
            key.under = glm::mix(key.under, down, here);
            key.over = glm::mix(key.over, 1.12f, here);
        }
    }
    const float torsoBlend = 0.05f * scale;
    const float spineLength = glm::length(shoulderEnd - rumpEnd);
    const auto torso = std::make_shared<Loft>();
    constexpr int kTorsoSlices = 16;
    const float squarish = a.build == BodyBuild::Shelled || a.build == BodyBuild::Sprawling ? 2.4f : 2.12f;
    for (int i = 0; i <= kTorsoSlices; ++i)
    {
        const float t = static_cast<float>(i) / kTorsoSlices;
        const glm::vec3 size = Profile(keys, t);
        torso->Add(spineAt(t), halfWidth * size.x, halfDepth * size.y, halfDepth * size.z, squarish);
    }
    torso->capStart = halfDepth * 0.3f;
    torso->capEnd = halfDepth * 0.3f;
    torso->Finish(up);
    {
        const float metres = spineLength / kTorsoSlices;
        loft(torso, skin.pelvis, torsoBlend);
        sculpture.shapes.back().stretches = {{skin.pelvis, 0.0f, 0.36f * kTorsoSlices, metres},
                                             {midSpine, 0.42f * kTorsoSlices, 0.68f * kTorsoSlices, metres},
                                             {skin.chest, 0.74f * kTorsoSlices, static_cast<float>(kTorsoSlices), metres}};
    }
    // Where the surface of the torso is at a point along it
    const auto onTorso = [&](float t, float angle, float outwards) { return torso->On(std::clamp(t, 0.0f, 1.0f) * kTorsoSlices, angle, outwards); };

    // A muscle from one place to another over what is under it: `out` the way it faces, thickest a `belly` of the way along.
    // On two bones, it goes over from the first to the second
    const auto muscle = [&](const glm::vec3& from, const glm::vec3& to, const glm::vec3& out, float wide, float thick, int bone, int onto, float blend, float belly = 0.45f)
    {
        const auto shape = std::make_shared<Loft>();
        const float ends = 0.34f;
        shape->Add(from, wide * ends, thick * ends, thick * ends);
        shape->Add(glm::mix(from, to, belly * 0.5f), wide * 0.84f, thick * 0.82f, thick * 0.6f);
        shape->Add(glm::mix(from, to, belly) + out * (thick * 0.12f), wide, thick, thick * 0.6f);
        shape->Add(glm::mix(from, to, (1.0f + belly) * 0.5f), wide * 0.7f, thick * 0.7f, thick * 0.5f);
        shape->Add(to, wide * 0.26f, thick * 0.3f, thick * 0.3f);
        shape->capStart = thick * 0.3f;
        shape->capEnd = thick * 0.3f;
        shape->Finish(out);
        loft(shape, bone, blend);
        if (onto != bone)
        {
            const float metres = glm::distance(from, to) * 0.25f;
            sculpture.shapes.back().stretches = {{bone, 0.0f, 1.6f, metres}, {onto, 2.4f, 4.0f, metres}};
        }
    };

    // The spine showing down the back, a long low knob for every vertebra
    const bool shelled = a.build == BodyBuild::Shelled && !crawler;
    const float ribs = std::max(a.ribs, a.build == BodyBuild::Heavy || a.build == BodyBuild::Hulking ? 0.1f : 0.35f);
    const float vertebra = skin.cell * (1.1f + 1.0f * ribs) * std::sqrt(scale);
    const int vertebrae = std::max(8, static_cast<int>(spineLength / (vertebra * 3.4f)));
    for (int i = 0; i < vertebrae && !shelled; ++i)
    {
        const float t = 0.05f + 0.9f * (static_cast<float>(i) + 0.5f) / static_cast<float>(vertebrae);
        blob(onTorso(t, 0.0f, 0.97f), glm::vec3(vertebra * 0.75f, vertebra * 1.15f, vertebra * 1.2f),
             glm::angleAxis(glm::radians(-16.0f), glm::vec3(1.0f, 0.0f, 0.0f)), spineBoneAt(t), vertebra * 1.6f);
    }
    // Ribs under the skin of the chest, sloping back as they come round
    const int ribCount = crawler ? 7 : 5 + static_cast<int>(ribs * 4.0f);
    const float ribFrom = a.build == BodyBuild::Waisted ? 0.62f : 0.46f;
    const float ribTo = 0.88f;
    const float ribRadius = skin.cell * (0.9f + 0.9f * ribs) * std::sqrt(scale);
    for (int r = 0; r < ribCount && ribs > 0.3f && !shelled; ++r)
    {
        const float t = ribFrom + (ribTo - ribFrom) * (static_cast<float>(r) + 0.5f) / static_cast<float>(ribCount);
        for (const float side : {-1.0f, 1.0f})
        {
            glm::vec3 previous{0.0f};
            constexpr int kPieces = 8;
            for (int k = 0; k <= kPieces; ++k)
            {
                const float u = static_cast<float>(k) / kPieces;
                const float angle = side * glm::radians(24.0f + 122.0f * u);
                const glm::vec3 point = onTorso(std::max(t - 0.075f * std::sin(u * 2.4f), 0.0f), angle, 0.975f);
                if (k > 0)
                {
                    const float thin = ribRadius * (0.75f + 0.35f * std::sin(u * 2.6f));
                    cone(previous, point, thin, thin, skin.chest, ribRadius * 2.4f);
                }
                previous = point;
            }
        }
    }
    if (swollen)
    {
        // Great soft swellings pushing out of it, no two alike
        const int lumps = 3 + static_cast<int>(Detail(a.seed, 660u) * 3.99f);
        for (int k = 0; k < lumps; ++k)
        {
            const uint32_t n = 662u + static_cast<uint32_t>(k) * 5u;
            const float side = (k % 2 == 0) == ((a.seed & 1u) != 0u) ? 1.0f : -1.0f;
            const float t = 0.2f + 0.55f * (static_cast<float>(k) + 0.6f * Detail(a.seed, n)) / static_cast<float>(lumps);
            const float big = std::min(halfWidth, halfDepth) * (0.42f + 0.4f * Detail(a.seed, n + 1u));
            const glm::vec3 at = onTorso(t, side * glm::radians(34.0f + 72.0f * Detail(a.seed, n + 2u)), 0.86f);
            blob(at, {big, big * 0.92f, big * (1.0f + 0.35f * Detail(a.seed, n + 3u))}, noTurn, spineBoneAt(t), big * 0.42f);
        }
    }
    // Hip bones either side
    for (const float side : {-1.0f, 1.0f})
    {
        const float bony = crawler ? 1.0f : 0.5f + 0.5f * ribs;
        const glm::vec3 hipFront = onTorso(0.24f, side * 0.95f, 0.95f);
        const glm::vec3 hipBack = onTorso(0.08f, side * 0.8f, 0.92f);
        cone(hipFront, hipBack, 0.026f * scale * bony, 0.02f * scale * bony, skin.pelvis, 0.05f * scale);
    }
    if (crawler)
    {
        // A collarbone from the top of the breastbone out to each shoulder
        const glm::vec3 sternum = onTorso(0.93f, glm::pi<float>() * 0.82f, 0.95f);
        for (size_t i = 0; i < pose.legs.size(); ++i)
        {
            if (pose.legs[i].pair->arm && pose.legs[i].pair->along < 0.1f)
            {
                cone(sternum, limbShapes[i].hip, skin.cell * 1.0f, skin.cell * 1.1f, skin.chest, skin.cell * 1.6f);
            }
        }
    }
    // A shell over the back, its plates laid one over the next with a keel down each side of the middle
    if (shelled)
    {
        constexpr int kPlates = 6;
        for (int p = 0; p < kPlates; ++p)
        {
            const float from = 0.03f + 0.86f * static_cast<float>(p) / kPlates;
            const float to = from + 0.86f / kPlates * 1.32f;
            const auto plate = std::make_shared<Loft>();
            for (int k = 0; k <= 3; ++k)
            {
                const float t = glm::mix(from, to, static_cast<float>(k) / 3.0f);
                const glm::vec3 size = Profile(keys, std::min(t, 1.0f));
                // Each one's back edge standing over the front of the one behind it
                const float proud = glm::mix(1.13f, 1.03f, static_cast<float>(k) / 3.0f);
                plate->Add(spineAt(t) - glm::vec3(0.0f, halfDepth * 0.1f, 0.0f), halfWidth * size.x * proud * 1.05f, halfDepth * (size.y * proud + 0.1f), halfDepth * 0.14f, 2.3f);
            }
            plate->capStart = skin.cell;
            plate->capEnd = skin.cell;
            plate->Finish(up);
            const float middle = (from + to) * 0.5f;
            loft(plate, spineBoneAt(middle), skin.cell * 0.8f, Zone::Plate);
            for (const float side : {-1.0f, 0.0f, 1.0f})
            {
                const float high = skin.cell * (1.3f + 0.7f * (side == 0.0f ? 1.0f : 0.4f));
                cone(plate->On(2.6f, side * 0.75f), plate->On(0.2f, side * 0.75f, 1.02f), high * 0.5f, high, spineBoneAt(middle), high * 1.6f, Zone::Plate);
            }
        }
    }
    // Plates of bone grown in the skin of the back, rows of them, each keeled and laid over the next
    const int plateRows = a.plates > 0 && !shelled ? a.plates * 2 + 2 : 0;
    for (int p = 0; p < plateRows; ++p)
    {
        const float t = 0.12f + 0.8f * (static_cast<float>(p) + 0.5f) / static_cast<float>(plateRows);
        const float long_ = a.length / static_cast<float>(plateRows) * 0.52f;
        for (int k = -1; k <= 1; ++k)
        {
            const float round = static_cast<float>(k) * 0.62f;
            const float across = halfWidth * (k == 0 ? 0.3f : 0.24f);
            const glm::vec3 at = onTorso(t + (k == 0 ? 0.0f : 0.02f), round, 0.97f);
            const glm::vec3 out = glm::normalize(at - onTorso(t, round, 0.6f));
            const glm::quat turn = glm::angleAxis(glm::radians(-7.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            blob(at, {across, std::max(halfDepth * 0.09f, skin.cell * 1.3f), long_}, TurnBetween(glm::vec3(0.0f, 1.0f, 0.0f), out) * turn, spineBoneAt(t),
                 skin.cell * 1.3f, Zone::Plate);
            const glm::vec3 lift = out * std::max(halfDepth * 0.07f, skin.cell);
            cone(at + lift + glm::vec3(0.0f, 0.0f, -long_ * 0.6f), at + lift * 1.7f + glm::vec3(0.0f, 0.0f, long_ * 0.7f), skin.cell * 1.0f, skin.cell * 1.4f, spineBoneAt(t),
                 skin.cell * 1.6f, Zone::Plate);
        }
    }
    // Flesh drawn up round the foot of each spine
    const auto spineLong = [&](int k) { return a.spineLength * (0.7f + 0.6f * Detail(a.seed, 100u + static_cast<uint32_t>(k))); };
    const auto spineWhere = [&](int k) { return 0.12f + 0.8f * (static_cast<float>(k) + 0.5f) / static_cast<float>(std::max(a.spines, 1)); };
    for (int k = 0; k < a.spines; ++k)
    {
        const float wide = std::max(spineLong(k) * 0.2f, skin.cell * 1.6f);
        blob(onTorso(spineWhere(k), 0.0f, 0.98f), {wide, wide * 0.8f, wide * 1.4f}, noTurn, spineBoneAt(spineWhere(k)), wide);
    }

    // The neck: one tapering column out of the shoulders, deeper than it is wide
    {
        const auto neck = std::make_shared<Loft>();
        const glm::vec3 within = glm::mix(spineAt(0.86f), pose.neckBase, 0.25f);
        const glm::vec3 shoulders = Profile(keys, 0.93f);
        neck->Add(within, std::max(neckRoot * 1.25f, halfWidth * shoulders.x * 0.62f), std::max(neckRoot, halfDepth * 0.62f), std::max(neckRoot, halfDepth * 0.6f));
        neck->Add(pose.neckBase, std::max(neckRoot * 1.08f, halfWidth * 0.4f), std::max(neckRoot * 1.1f, halfDepth * 0.42f), std::max(neckRoot * 1.1f, halfDepth * 0.42f));
        neck->Add(neckMid, (neckRoot + neckTop) * 0.46f, (neckRoot + neckTop) * 0.55f, (neckRoot + neckTop) * 0.52f);
        neck->Add(headBack, neckTop * 1.02f, neckTop * 1.1f, neckTop * 0.95f);
        neck->capStart = neckRoot * 0.5f;
        neck->capEnd = neckTop * 0.5f;
        neck->Finish(up);
        loft(neck, neckLow, 0.06f * scale);
        const float metres = std::max(glm::distance(pose.neckBase, headBack) * 0.5f, 0.02f);
        sculpture.shapes.back().stretches = {{skin.chest, 0.0f, 0.4f, metres}, {neckLow, 0.8f, 1.8f, metres}, {neckHigh, 2.2f, 3.0f, metres}};

        // Its cords, from behind the jaw down to the breastbone, and the nape
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 out = glm::normalize(glm::vec3(side, -0.35f, 0.0f));
            const glm::vec3 jaw = headBack + glm::vec3(side * neckTop * 0.8f, -neckTop * 0.05f, -neckTop * 0.2f);
            const glm::vec3 breast = pose.neckBase + glm::vec3(side * neckRoot * 0.35f, -neckRoot * 1.0f, -neckRoot * 0.1f);
            const glm::vec3 nape = headBack + glm::vec3(side * neckTop * 0.35f, neckTop * 0.8f, 0.0f);
            const glm::vec3 withers = onTorso(0.84f, side * 0.5f, 0.9f);
            const glm::vec3 upOut = glm::normalize(glm::vec3(side * 0.4f, 1.0f, 0.0f));
            muscle(jaw, breast, out, neckTop * 0.34f, neckTop * 0.3f, neckHigh, neckLow, neckTop * 0.24f, 0.55f);
            muscle(nape, withers, upOut, neckRoot * 0.46f, neckRoot * 0.34f, neckHigh, neckLow, neckTop * 0.4f, 0.6f);
        }
        // Its windpipe
        const float pipe = neckTop * 0.24f;
        cone(headBack + glm::vec3(0.0f, -neckTop * 0.78f, -neckTop * 0.1f), neckMid + glm::vec3(0.0f, -(neckRoot + neckTop) * 0.47f, 0.0f), pipe, pipe, neckHigh, pipe * 1.2f);
        cone(neckMid + glm::vec3(0.0f, -(neckRoot + neckTop) * 0.47f, 0.0f), pose.neckBase + glm::vec3(0.0f, -neckRoot * 1.0f, 0.0f), pipe, pipe * 1.1f, neckLow, pipe * 1.2f);
    }

    // The skull, drawn through its slices from the tip of the face to the back of the head
    const auto skull = std::make_shared<Loft>();
    for (const HeadSlice& slice : head.slices)
    {
        skull->Add(pose.head + glm::vec3(0.0f, (slice.middle + head.bow * faceShare(slice.z) * faceShare(slice.z)) * hd, headZ(slice.z)), slice.wide * hw,
                   (slice.top - slice.middle) * hd, (slice.middle - slice.bottom) * hd, slice.z < 0.05f ? 2.7f : 2.15f);
    }
    skull->capStart = tipCap;
    skull->capEnd = hl * 0.14f;
    skull->Finish(up, glm::vec3(0.0f, 0.0f, 1.0f));
    const float skullBlend = 0.012f * std::sqrt(scale);
    loft(skull, skin.head, skullBlend, Zone::Skin, 1);
    const auto skullAt = [&](float z)
    {
        float past = 0.0f;
        return skull->Where(pose.head + glm::vec3(0.0f, 0.0f, headZ(z)), past);
    };
    const auto onSkull = [&](float z, float degrees, float out = 1.0f) { return skull->On(skullAt(z), glm::radians(degrees), out); };
    const float headThick = std::min(hw, hl * 0.8f);
    const auto cut = [&](const glm::vec3& centre, const glm::vec3& radii, float blend, Zone zone = Zone::Skin)
    { blob(centre, radii, noTurn, skin.head, blend, zone, true, 1); };

    // Its lower jaw, narrower than the upper and shallow to the chin, up behind to the joint
    const auto jawWide = [&](float z) { return skull->At(skullAt(z)).wide * head.jawShare; };
    const auto lipLine = [&](float z) { return (gumLine + head.bow * faceShare(z) * faceShare(z) * hd); };
    // The line its teeth stand on, from the middle of the front (0) round to the corner (1), a side at a time
    std::array<std::vector<glm::vec3>, 2> archLine;
    std::array<std::vector<float>, 2> archRun;
    for (size_t which = 0; which < 2; ++which)
    {
        const bool under = which == 1;
        const auto wideAt = [&](float z) { return (under ? jawWide(z) : skull->At(skullAt(z)).wide) * (under ? 0.76f : 0.85f); };
        const float front = under ? -0.95f : -1.0f;
        const auto put = [&](float x, float z, float share)
        {
            const float line = lipLine(-share) + hd * (under ? -0.035f : 0.04f);
            const glm::vec3 at = pose.head + glm::vec3(x, line, z);
            archLine[which].push_back(under ? onJaw(at) : at);
        };
        for (int k = 0; k < 8; ++k)
        {
            const float round = glm::half_pi<float>() * static_cast<float>(k) / 8.0f;
            put(wideAt(front) * std::sin(round), headZ(front) - tipCap * (under ? 0.76f : 0.85f) * std::cos(round), 1.0f);
        }
        for (int k = 0; k <= 20; ++k)
        {
            const float z = glm::mix(front, -0.02f, static_cast<float>(k) / 20.0f);
            put(wideAt(z), headZ(z), -z);
        }
        archRun[which].push_back(0.0f);
        for (size_t k = 1; k < archLine[which].size(); ++k)
        {
            archRun[which].push_back(archRun[which].back() + glm::distance(archLine[which][k], archLine[which][k - 1]));
        }
    }
    const auto onArch = [&](bool under, float t, float side)
    {
        const std::vector<glm::vec3>& line = archLine[under ? 1 : 0];
        const std::vector<float>& run = archRun[under ? 1 : 0];
        const float wanted = std::clamp(t, 0.0f, 1.0f) * run.back();
        size_t k = 1;
        while (k + 1 < run.size() && run[k] < wanted)
        {
            ++k;
        }
        glm::vec3 p = glm::mix(line[k - 1], line[k], std::clamp((wanted - run[k - 1]) / std::max(run[k] - run[k - 1], 1e-6f), 0.0f, 1.0f));
        p.x = pose.head.x + (p.x - pose.head.x) * side;
        return p;
    };
    {
        const auto lower = std::make_shared<Loft>();
        for (const float z : {-0.95f, -0.74f, -0.48f, -0.24f, -0.06f})
        {
            const float deep = hd * glm::mix(head.jawDeep * 1.5f, head.jawDeep * 0.95f, faceShare(z));
            const float line = lipLine(z) - hd * 0.012f;
            lower->Add(onJaw(pose.head + glm::vec3(0.0f, line - deep * 0.32f, headZ(z))), jawWide(z), deep * 0.32f, deep * 0.68f, 2.6f);
        }
        const float ramus = hinge.z - pose.head.z;
        lower->Add(onJaw(pose.head + glm::vec3(0.0f, gumLine - hd * 0.02f, ramus * 0.55f)), jawWide(0.03f), hd * 0.1f, hd * head.jawDeep * 1.55f, 2.4f);
        lower->Add(onJaw(hinge + glm::vec3(0.0f, hd * 0.02f, hl * 0.035f)), jawWide(0.12f) * 1.02f, hd * 0.12f, hd * head.jawDeep * 1.0f, 2.2f);
        lower->capStart = tipCap * 0.9f;
        lower->capEnd = hl * 0.05f;
        lower->Finish(up, glm::normalize(glm::vec3(jawTurn * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f))));
        loft(lower, skin.jaw, skullBlend, Zone::Skin, 2);

        // The inside of its mouth: a high palate, a trough for the tongue, and the throat behind
        const auto palate = std::make_shared<Loft>();
        const auto trough = std::make_shared<Loft>();
        for (const float z : {-0.86f, -0.6f, -0.34f, -0.1f})
        {
            const float share = 1.0f - faceShare(z);
            palate->Add(pose.head + glm::vec3(0.0f, lipLine(z) - hd * 0.03f, headZ(z)), skull->At(skullAt(z)).wide * 0.6f, hd * (0.13f + 0.05f * share), hd * 0.12f, 2.4f);
            trough->Add(onJaw(pose.head + glm::vec3(0.0f, lipLine(z) + hd * 0.02f, headZ(z))), jawWide(z) * 0.6f, hd * 0.12f, hd * head.jawDeep * (0.42f + 0.25f * share), 2.3f);
        }
        palate->Add(pose.head + glm::vec3(0.0f, gumLine - hd * 0.03f, ramus * 0.7f), skull->At(skullAt(0.0f)).wide * 0.5f, hd * 0.15f, hd * 0.12f, 2.1f);
        trough->Add(onJaw(pose.head + glm::vec3(0.0f, gumLine + hd * 0.02f, ramus * 0.7f)), jawWide(0.0f) * 0.5f, hd * 0.12f, hd * head.jawDeep * 0.6f, 2.1f);
        for (const auto& hollow : {palate, trough})
        {
            hollow->capStart = tipCap * 0.55f;
            hollow->capEnd = hl * 0.04f;
            hollow->Finish(up, glm::vec3(0.0f, 0.0f, 1.0f));
        }
        loft(palate, skin.head, fine * 0.9f, Zone::Gums, 1, true);
        loft(trough, skin.jaw, fine * 0.9f, Zone::Gums, 2, true);
        for (const uint8_t group : {uint8_t{1}, uint8_t{2}})
        {
            blob(pose.head + glm::vec3(0.0f, gumLine - hd * 0.04f, ramus + hl * 0.03f), {hw * 0.13f, hd * 0.14f, hl * 0.12f}, noTurn, group == 1 ? skin.head : skin.jaw, fine * 1.2f,
                 Zone::Hollow, true, group);
        }
        // Gums: a wet ridge that the teeth stand in, right round the front
        const auto ridge = [&](bool under)
        {
            constexpr int kSteps = 9;
            for (const float side : {-1.0f, 1.0f})
            {
                glm::vec3 last{0.0f};
                for (int k = 0; k <= kSteps; ++k)
                {
                    const glm::vec3 point = onArch(under, 0.96f * static_cast<float>(k) / kSteps, side);
                    if (k > 0)
                    {
                        const float r = std::max(headThick * (0.02f + 0.008f * static_cast<float>(k) / kSteps), fine * 0.8f);
                        cone(last, point, r, r, under ? skin.jaw : skin.head, fine * 1.1f, Zone::Gums, under ? 2 : 1);
                    }
                    last = point;
                }
            }
        };
        ridge(false);
        ridge(true);

        // The muscle that shuts it, over the joint and down onto the back of the jaw
        for (const float side : {-1.0f, 1.0f})
        {
            const float wide = skull->At(skullAt(0.1f)).wide;
            muscle(pose.head + glm::vec3(side * wide * 0.84f, hd * 0.12f, hl * 0.04f), onJaw(pose.head + glm::vec3(side * wide * 0.76f, gumLine - hd * head.jawDeep * 1.1f, hl * 0.02f)),
                   glm::vec3(side, 0.0f, 0.0f), hl * 0.1f, hw * 0.075f, skin.head, skin.jaw, hw * 0.05f);
            sculpture.shapes.back().group = 1;
        }
    }

    // The bone of the face: the cheekbone back from under the eye to the joint, and the muscle over the temple
    for (const float side : {-1.0f, 1.0f})
    {
        const glm::vec3 front = onSkull(head.eyeZ - 0.12f, side * (head.eyeRound + 32.0f), 0.97f);
        const glm::vec3 middle = onSkull(-0.04f, side * 92.0f, 1.0f);
        const glm::vec3 rear = onSkull(0.13f, side * 98.0f, 1.0f);
        cone(front, middle, headThick * 0.036f, headThick * 0.05f, skin.head, headThick * 0.05f, Zone::Skin, 1);
        cone(middle, rear, headThick * 0.05f, headThick * 0.045f, skin.head, headThick * 0.05f, Zone::Skin, 1);
        // Sunk in under it, the leaner the deeper
        cut(onSkull(-0.1f, side * 112.0f, 1.02f), {hw * 0.05f, hd * 0.07f, hl * 0.1f}, hw * 0.05f);
        muscle(onSkull(head.eyeZ + 0.16f, side * 48.0f, 0.92f), onSkull(0.3f, side * 40.0f, 0.94f), glm::normalize(glm::vec3(side, 0.8f, 0.0f)), hd * 0.16f, hw * 0.06f, skin.head,
               skin.head, hw * 0.06f);
        sculpture.shapes.back().group = 1;
    }
    // The ridge down the middle of the skull, and the bridge of the nose
    cone(onSkull(head.eyeZ + 0.12f, 0.0f, 0.99f), onSkull(0.34f, 0.0f, 0.98f), headThick * 0.035f, headThick * 0.05f, skin.head, headThick * 0.06f, Zone::Skin, 1);
    if (a.headShape != HeadShape::Maw && head.beak <= 0.0f)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            constexpr int kSteps = 7;
            for (int k = 0; k < kSteps; ++k)
            {
                const float u0 = static_cast<float>(k) / kSteps;
                const float u1 = static_cast<float>(k + 1) / kSteps;
                const auto on = [&](float u) { return onSkull(glm::mix(head.eyeZ - 0.06f, -0.8f, u), side * glm::mix(26.0f, 34.0f, u), 0.93f); };
                cone(on(u0), on(u1), headThick * glm::mix(0.034f, 0.022f, u0), headThick * glm::mix(0.034f, 0.022f, u1), skin.head, headThick * 0.05f, Zone::Skin, 1);
            }
        }
    }
    // A beak: horn over the front of both jaws, the upper hooked down past the lower
    if (head.beak > 0.0f)
    {
        const auto horn = std::make_shared<Loft>();
        for (const float z : {-0.96f, -0.8f, -0.62f, -0.46f})
        {
            const Loft::Slice s = skull->At(skullAt(z));
            horn->Add(s.centre, s.wide + hw * 0.014f, s.over + hd * 0.02f, s.under * 0.96f, 2.3f);
        }
        horn->capStart = tipCap;
        horn->capEnd = hl * 0.02f;
        horn->Finish(up, glm::vec3(0.0f, 0.0f, 1.0f));
        loft(horn, skin.head, fine * 1.0f, Zone::Claw, 1);
        const glm::vec3 tip = onSkull(-1.0f, 0.0f, 0.0f) + glm::vec3(0.0f, 0.0f, -tipCap * 0.4f);
        const glm::vec3 hook = tip + glm::vec3(0.0f, -hd * 0.3f * head.beak, -hl * 0.05f);
        cone(tip + glm::vec3(0.0f, hd * 0.03f, hl * 0.05f), glm::mix(tip, hook, 0.4f) + glm::vec3(0.0f, 0.0f, -hl * 0.025f), headThick * 0.085f, headThick * 0.055f, skin.head, headThick * 0.06f, Zone::Claw, 1);
        cone(glm::mix(tip, hook, 0.4f) + glm::vec3(0.0f, 0.0f, -hl * 0.025f), hook, headThick * 0.055f, fine * 0.8f, skin.head, headThick * 0.03f, Zone::Claw, 1);
        const auto under = std::make_shared<Loft>();
        for (const float z : {-0.92f, -0.76f, -0.6f, -0.48f})
        {
            const float deep = hd * glm::mix(head.jawDeep * 1.5f, head.jawDeep * 0.95f, faceShare(z));
            under->Add(onJaw(pose.head + glm::vec3(0.0f, lipLine(z) - hd * 0.012f - deep * 0.3f, headZ(z))), jawWide(z) + hw * 0.012f, deep * 0.3f, deep * 0.72f, 2.4f);
        }
        under->capStart = tipCap * 1.1f;
        under->capEnd = hl * 0.02f;
        under->Finish(up, glm::normalize(glm::vec3(jawTurn * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f))));
        loft(under, skin.jaw, fine * 1.0f, Zone::Claw, 2);
    }
    // Where the outside of the head is, out through `wanted` from the middle of it
    struct Seat
    {
        glm::vec3 at;
        glm::vec3 normal;
    };
    const auto onHead = [&](const glm::vec3& wanted)
    {
        float past = 0.0f;
        const glm::vec3 from = skull->At(skull->Where(wanted + glm::vec3(0.0f, 0.0f, hl * 0.05f), past)).centre;
        const glm::vec3 way = glm::normalize(wanted - from + glm::vec3(1e-6f));
        float far = std::max({hw, hd, hl});
        for (int i = 0; i < 60; ++i)
        {
            const float d = sculpture.DistanceOf(skin.head, from + way * far);
            if (d < fine * 0.05f)
            {
                break;
            }
            far -= d * 0.6f;
        }
        const glm::vec3 at = from + way * std::max(far, fine);
        const float h = hw * 0.05f;
        const auto along = [&](const glm::vec3& step) { return sculpture.DistanceOf(skin.head, at + step) - sculpture.DistanceOf(skin.head, at - step); };
        const glm::vec3 slope{along({h, 0.0f, 0.0f}), along({0.0f, h, 0.0f}), along({0.0f, 0.0f, h})};
        return Seat{at, glm::length(slope) > 1e-7f ? glm::normalize(slope) : way};
    };
    struct Eyeball
    {
        glm::vec3 at;
        float radius = 0.0f;
    };
    std::vector<Eyeball> eyeballs;
    struct Socket
    {
        Seat seat;
        glm::vec3 above;
        glm::vec3 outward;
        float radius;
        float row;
        float side;
    };
    std::vector<Socket> sockets;
    const float eyeWide = headThick * 0.062f * head.eyeSize * std::clamp(a.eyeSize / std::max(hw * 0.12f, 1e-3f), 0.85f, 1.2f);
    for (size_t e = 0; e < pose.eyes.size(); ++e)
    {
        Socket one;
        one.row = static_cast<float>(e / 2);
        one.side = pose.eyes[e].x > pose.head.x ? 1.0f : -1.0f;
        one.seat = onHead(onSkull(head.eyeZ + 0.19f * one.row, one.side * (head.eyeRound - 9.0f * one.row)));
        one.radius = std::max(eyeWide * (one.row < 0.5f ? 1.0f : 0.6f), fine * 2.2f);
        one.above = glm::vec3(0.0f, 1.0f, 0.0f) - one.seat.normal * one.seat.normal.y;
        one.above = glm::length(one.above) > 1e-3f ? glm::normalize(one.above) : glm::vec3(0.0f, 0.0f, 1.0f);
        one.outward = glm::cross(one.above, one.seat.normal);
        one.outward *= glm::dot(one.outward, glm::vec3(one.side * 0.4f, 0.0f, 1.0f)) > 0.0f ? 1.0f : -1.0f;
        sockets.push_back(one);
    }
    // The bone round its eyes: the hollow they are set in, a heavy ridge out over each, and the rim under it
    for (const Socket& eye : sockets)
    {
        const float r = eye.radius;
        const glm::vec3 ball = eye.seat.at - eye.seat.normal * (r * 0.95f);
        cut(eye.seat.at + eye.seat.normal * (r * 1.1f), glm::vec3(r * 1.75f), r * 1.1f);
        blob(ball, glm::vec3(r * 1.34f, r * 1.3f, r * 1.3f), noTurn, skin.head, r * 0.7f, Zone::Skin, false, 1);
        if (eye.row > 0.5f)
        {
            continue;
        }
        const float thick = r * (0.5f + 0.42f * a.brow);
        const glm::vec3 over = eye.seat.at + eye.above * (r * 1.3f) - eye.seat.normal * (r * 0.02f);
        const glm::vec3 inner = eye.seat.at - eye.outward * (r * 2.3f) + eye.above * (r * 0.5f) - eye.seat.normal * (r * 0.3f);
        const glm::vec3 outer = eye.seat.at + eye.outward * (r * 2.7f) + eye.above * (r * 1.0f) - eye.seat.normal * (r * 0.85f);
        cone(inner, over, thick * 0.6f, thick, skin.head, r * 0.95f, Zone::Skin, 1);
        cone(over, outer, thick, thick * 0.55f, skin.head, r * 0.95f, Zone::Skin, 1);
        cone(eye.seat.at - eye.outward * (r * 1.4f) - eye.above * (r * 1.3f), eye.seat.at + eye.outward * (r * 1.7f) - eye.above * (r * 1.05f) - eye.seat.normal * (r * 0.35f), r * 0.34f, r * 0.42f,
             skin.head, r * 0.5f, Zone::Skin, 1);
    }
    // Skin rucked up along the snout, as in a snarl
    if (head.beak <= 0.0f)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            for (int k = 0; k < 4; ++k)
            {
                const float z = -0.72f + 0.13f * static_cast<float>(k);
                const float fold = std::max(headThick * 0.013f, fine * 0.8f);
                glm::vec3 last = onSkull(z - 0.03f, side * 112.0f, 0.985f);
                for (int j = 1; j <= 4; ++j)
                {
                    const float u = static_cast<float>(j) / 4.0f;
                    const glm::vec3 point = onSkull(z + 0.1f * u, side * glm::mix(112.0f, 30.0f, u), 0.985f);
                    const float thin = fold * (0.55f + 0.6f * std::sin(u * 2.7f));
                    cone(last, point, thin, thin, skin.head, fold * 2.0f, Zone::Skin, 1);
                    last = point;
                }
            }
        }
    }
    // Pits along its lip that feel for warmth
    if (a.headShape == HeadShape::Pitted)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            for (int k = 0; k < 6; ++k)
            {
                const float along = static_cast<float>(k) / 5.0f;
                const Seat seat = onHead(onSkull(-0.88f + 0.66f * along, side * (101.0f - 3.0f * along)));
                const float size = std::max(headThick * (0.034f - 0.008f * std::abs(along - 0.4f)), fine * 1.3f);
                blob(seat.at, {size * 0.9f, size * 1.25f, size * 1.0f}, noTurn, skin.head, fine * 1.3f, Zone::Hollow, true, 1);
            }
            // And a deep one before the eye
            const Seat loreal = onHead(onSkull(head.eyeZ - 0.26f, side * 74.0f));
            blob(loreal.at, glm::vec3(headThick * 0.045f), noTurn, skin.head, fine * 1.8f, Zone::Hollow, true, 1);
        }
    }
    // The slits between its lids, and in each its eye, sunk back behind them
    for (const Socket& eye : sockets)
    {
        const float r = eye.radius;
        const glm::vec3 n = eye.seat.normal;
        const glm::vec3 ball = eye.seat.at - n * (r * 0.95f);
        // Its outer corner the higher
        const float slant = glm::radians(eye.row < 0.5f ? 20.0f : 8.0f);
        const glm::vec3 across = eye.outward * std::cos(slant) + eye.above * std::sin(slant);
        const glm::vec3 up_ = glm::normalize(glm::cross(n, across));
        blob(ball + n * (r * 1.05f), {r * 1.08f, r * (eye.row < 0.5f ? 0.6f : 0.72f), r * 1.3f}, glm::quat_cast(glm::mat3(across, up_, glm::cross(across, up_))), skin.head, fine * 0.9f,
             Zone::Hollow, true, 1);
        eyeballs.push_back({ball, r});
        // Looking more ahead than its skull does
        const glm::vec3 looks = glm::normalize(n + glm::vec3(0.0f, 0.0f, -0.45f));
        skin.glints.push_back(ball + looks * (r * 0.93f));
        skin.glintFacing.push_back(looks);
        skin.glintSizes.push_back(r);
        skin.glintAcross.push_back(across);
    }
    skin.glintRadius = eyeWide * 0.32f;
    // Nostrils: a flare of flesh round each, either side of the tip
    for (const float side : {-1.0f, 1.0f})
    {
        const Seat seat = onHead(onSkull(-0.93f, side * 48.0f));
        const float size = headThick * 0.03f;
        blob(seat.at - seat.normal * (size * 0.4f), glm::vec3(size * 1.5f, size * 1.3f, size * 1.8f), noTurn, skin.head, size * 1.0f, Zone::Skin, false, 1);
        blob(seat.at + seat.normal * (size * 0.7f), {std::max(size * 0.5f, fine), std::max(size * 0.75f, fine), size * 1.5f}, glm::angleAxis(side * glm::radians(-24.0f), up), skin.head, fine * 1.0f,
             Zone::Hollow, true, 1);
    }

    // The limbs
    for (size_t i = 0; i < limbShapes.size(); ++i)
    {
        const LimbShape& shape = limbShapes[i];
        const Limb& limb = skin.limbs[i];
        const LegPair& pair = *pose.legs[i].pair;
        const float t = std::max(pair.thickness, skin.cell * 2.6f);
        const float haunch = a.plan == BodyPlan::Biped && !pair.held ? 1.04f : 1.0f;
        // How much muscle
        const float meat = std::clamp(crawler ? (pair.arm ? 0.7f : 0.75f) : 1.05f - 0.55f * ribs, 0.35f, 1.05f) * (a.build == BodyBuild::Hulking && pair.along < 0.3f ? 1.35f : 1.0f);
        const glm::vec3 upperAlong = glm::normalize(shape.knee - shape.hip);
        const glm::vec3 lowerAlong = glm::normalize(shape.ankle - shape.knee);
        const float upperLength = glm::distance(shape.hip, shape.knee);
        const float lowerLength = glm::distance(shape.knee, shape.ankle);
        // The way its knee points
        glm::vec3 outside = upperAlong - lowerAlong;
        outside = glm::length(outside) > 1e-4f ? glm::normalize(outside) : glm::normalize(glm::cross(limb.bend, upperAlong));
        const int trunk = skin.bones[static_cast<size_t>(limb.upper)].parent;
        const float body = std::min(1.0f, upperLength / (t * 4.0f));

        // From the backbone out to its joint
        cone(glm::vec3(shape.hip.x * 0.35f, glm::mix(shape.hip.y, spineAt(0.5f).y, 0.4f), shape.hip.z), shape.hip, t * 1.0f, t * 0.95f, trunk, 0.06f * scale);

        // Thigh or upper arm: deep and flat at the top, drawn in above the knee
        {
            const auto thigh = std::make_shared<Loft>();
            const float swell = (0.92f + 0.2f * meat) * haunch * (pair.arm ? 0.84f : 1.0f);
            thigh->Add(shape.hip - upperAlong * (t * 0.5f), t * 0.95f * swell, t * 1.15f * swell, t * 1.15f * swell);
            thigh->Add(glm::mix(shape.hip, shape.knee, 0.16f), t * 1.02f * swell, t * 1.2f * swell * body + t * 0.1f, t * 1.3f * swell);
            thigh->Add(glm::mix(shape.hip, shape.knee, 0.4f), t * 0.76f * swell, t * 0.9f * swell, t * 0.94f * swell);
            thigh->Add(glm::mix(shape.hip, shape.knee, 0.68f), t * 0.54f * (1.0f + 0.15f * meat), t * 0.64f, t * 0.6f);
            thigh->Add(glm::mix(shape.hip, shape.knee, 0.9f), t * 0.56f, t * 0.62f, t * 0.56f);
            thigh->Add(shape.knee + upperAlong * (t * 0.12f), t * 0.52f, t * 0.54f, t * 0.48f);
            thigh->capStart = t * 0.7f;
            thigh->capEnd = t * 0.35f;
            thigh->Finish(outside);
            loft(thigh, limb.upper, 0.045f * scale);
        }
        // Its two big muscles, before and behind, and one over the hip onto the body
        const glm::vec3 sideways = glm::normalize(glm::vec3(pose.legs[i].side, 0.15f, 0.0f));
        muscle(glm::mix(shape.hip, shape.knee, 0.02f) + outside * (t * 0.75f) + sideways * (t * 0.25f), glm::mix(shape.hip, shape.knee, 0.86f) + outside * (t * 0.42f), outside, t * 0.62f, t * 0.62f * meat,
               limb.upper, limb.upper, t * 0.16f, 0.5f);
        muscle(glm::mix(shape.hip, shape.knee, 0.05f) - outside * (t * 0.8f), glm::mix(shape.hip, shape.knee, 0.94f) - outside * (t * 0.3f) + sideways * (t * 0.22f), -outside, t * 0.54f,
               t * 0.6f * meat, limb.upper, limb.upper, t * 0.16f, 0.36f);
        {
            const float at = std::clamp(1.0f - pair.along, 0.1f, 0.92f);
            const float towards = at > 0.5f ? at - 0.13f : at + 0.14f;
            muscle(onTorso(towards, pose.legs[i].side * 0.75f, 0.95f), glm::mix(shape.hip, shape.knee, 0.36f) + sideways * (t * 0.7f), sideways, t * 1.0f, t * 0.38f * meat, trunk, limb.upper, t * 0.3f, 0.55f);
        }
        // Shin or forearm: the calf high at the back, drawn out to a thin wrist
        {
            const auto shin = std::make_shared<Loft>();
            shin->Add(shape.knee - lowerAlong * (t * 0.1f), t * 0.52f, t * 0.55f, t * 0.5f);
            shin->Add(glm::mix(shape.knee, shape.ankle, 0.12f), t * 0.55f, t * 0.5f, t * (0.58f + 0.1f * meat));
            shin->Add(glm::mix(shape.knee, shape.ankle, 0.3f), t * (0.5f + 0.1f * meat), t * 0.44f, t * (0.6f + 0.22f * meat));
            shin->Add(glm::mix(shape.knee, shape.ankle, 0.56f), t * 0.4f, t * 0.38f, t * 0.44f);
            shin->Add(glm::mix(shape.knee, shape.ankle, 0.82f), std::max(t * 0.33f, skin.cell * 1.3f), std::max(t * 0.33f, skin.cell * 1.3f), std::max(t * 0.36f, skin.cell * 1.3f));
            shin->Add(shape.ankle, std::max(t * 0.37f, skin.cell * 1.4f), std::max(t * 0.37f, skin.cell * 1.4f), std::max(t * 0.4f, skin.cell * 1.4f));
            shin->capStart = t * 0.35f;
            shin->capEnd = t * 0.3f;
            shin->Finish(outside);
            loft(shin, limb.lower, t * 0.3f);
        }
        // The kneecap, the bone down the front of the shin, and the cord down to the heel
        blob(shape.knee + outside * (t * 0.42f), glm::vec3(t * 0.34f, t * 0.42f, t * 0.34f), TurnBetween(up, upperAlong), limb.lower, t * 0.2f, Zone::Bone);
        cone(glm::mix(shape.knee, shape.ankle, 0.1f) + outside * (t * 0.36f), glm::mix(shape.knee, shape.ankle, 0.9f) + outside * (t * 0.22f), t * 0.13f, t * 0.09f, limb.lower, t * 0.2f);
        cone(glm::mix(shape.knee, shape.ankle, 0.42f) - outside * (t * 0.46f), shape.ankle - outside * (t * 0.34f), std::max(t * 0.12f, skin.cell * 0.8f), std::max(t * 0.12f, skin.cell * 0.8f), limb.lower,
             t * 0.16f);
        if (a.build == BodyBuild::Shelled || a.plates > 0)
        {
            // Horny scutes down the outside of it
            for (int k = 0; k < 3; ++k)
            {
                const float at = 0.16f + 0.22f * static_cast<float>(k);
                blob(glm::mix(shape.knee, shape.ankle, at) + outside * (t * (0.5f - 0.06f * static_cast<float>(k))), {t * 0.42f, lowerLength * 0.12f, t * 0.16f},
                     glm::quat_cast(glm::mat3(glm::normalize(glm::cross(lowerAlong, outside)), lowerAlong, glm::normalize(glm::cross(glm::cross(lowerAlong, outside), lowerAlong)))), limb.lower,
                     skin.cell * 1.2f, Zone::Plate);
            }
        }
        if (pair.blade)
        {
            continue;
        }
        // The foot or the hand: wide across the toes, thin at the wrist
        const glm::vec3 toward = glm::normalize(shape.toe - shape.ankle);
        const glm::vec3 acrossFoot = glm::normalize(glm::cross(toward, up));
        const float palm = std::max(t * (pair.arm ? 0.62f : 0.74f), skin.cell * 1.6f);
        const float flat = std::max(t * 0.32f, skin.cell * 1.15f);
        {
            const auto foot = std::make_shared<Loft>();
            // Its sole down on the ground
            const auto sole = [&](const glm::vec3& at, float thin) { return pair.held ? thin : std::max(at.y - 0.004f, thin); };
            const glm::vec3 heel = shape.ankle - toward * (t * 0.3f);
            const glm::vec3 instep = glm::mix(shape.ankle, shape.toe, 0.25f);
            const glm::vec3 ball = glm::mix(shape.ankle, shape.toe, 0.65f);
            foot->Add(heel, palm * 0.55f, flat * 1.3f, sole(heel, flat) * 0.8f);
            foot->Add(instep, palm * 0.66f, flat * 1.3f, sole(instep, flat) * 0.9f);
            foot->Add(ball, palm * 0.95f, flat * 1.05f, sole(ball, flat));
            foot->Add(shape.toe, palm * 1.02f, flat * 0.9f, sole(shape.toe, flat));
            foot->capStart = t * 0.3f;
            foot->capEnd = palm * 0.5f;
            foot->Finish(up);
            loft(foot, limb.end, t * 0.22f);
        }
        const int digits = a.deformity == Deformity::ManyArms && pair.held && pair.along > 0.05f ? 3 : std::max(a.fingers - (pair.arm ? 0 : 1), 2);
        for (int f = 0; f < digits; ++f)
        {
            const float u = (static_cast<float>(f) / static_cast<float>(digits - 1) - 0.5f) * 1.5f;
            const float cord = std::max(flat * 0.3f, skin.cell * 0.75f);
            cone(shape.ankle + acrossFoot * (u * palm * 0.45f) + up * (flat * 0.95f), shape.toe + acrossFoot * (u * palm * 1.02f) + up * (flat * 0.68f), cord, cord, limb.end, cord * 1.6f);
        }
    }

    // Across the top of the shoulders on a crawler
    if (crawler)
    {
        for (size_t i = 0; i < pose.legs.size(); ++i)
        {
            if (pose.legs[i].pair->arm && pose.legs[i].pair->along < 0.1f)
            {
                const glm::vec3 shoulder = limbShapes[i].hip + glm::vec3(0.0f, pose.legs[i].pair->thickness * 0.6f, 0.0f);
                cone(pose.neckBase + glm::vec3(0.0f, neckRoot * 0.2f, neckRoot * 0.3f), shoulder, neckRoot * 0.55f,
                     pose.legs[i].pair->thickness * 0.9f, skin.chest, 0.05f * scale);
            }
        }
    }

    if (a.growths > 0.0f)
    {
        const int count = 4 + static_cast<int>(a.growths * 16.0f);
        for (int g = 0; g < count; ++g)
        {
            const float pick = Detail(a.seed, 900u + static_cast<uint32_t>(g) * 4u);
            const float size = (0.018f + 0.05f * Detail(a.seed, 901u + static_cast<uint32_t>(g) * 4u) * Detail(a.seed, 903u + static_cast<uint32_t>(g) * 4u)) *
                               scale * (0.6f + 0.6f * a.growths);
            if (pick < 0.7f || limbShapes.empty())
            {
                const float along = 0.12f + 0.8f * Detail(a.seed, 902u + static_cast<uint32_t>(g) * 4u);
                const float round = (Detail(a.seed, 905u + static_cast<uint32_t>(g) * 4u) - 0.5f) * glm::pi<float>() * 1.6f;
                blob(onTorso(along, round, 0.95f), glm::vec3(size), noTurn, spineBoneAt(along), size * 1.3f);
            }
            else
            {
                const size_t limb = static_cast<size_t>(Detail(a.seed, 906u + static_cast<uint32_t>(g) * 4u) * static_cast<float>(limbShapes.size())) %
                                    limbShapes.size();
                const LimbShape& shape = limbShapes[limb];
                const glm::vec3 at = glm::mix(shape.hip, shape.knee, 0.2f + 0.5f * Detail(a.seed, 907u + static_cast<uint32_t>(g) * 4u));
                blob(at + glm::vec3(0.0f, shape.radius.x * 0.7f, 0.0f), glm::vec3(size * 0.8f), noTurn, skin.limbs[limb].upper, size * 1.1f);
            }
        }
    }
    // The tail
    for (size_t i = 0; i < skin.tail.size(); ++i)
    {
        const float u0 = static_cast<float>(i) / static_cast<float>(skin.tail.size());
        const float u1 = static_cast<float>(i + 1) / static_cast<float>(skin.tail.size());
        cone(tailPoints[i], tailPoints[i + 1], std::max(a.tailThickness * (1.0f - 0.85f * u0), skin.cell * 1.5f),
             std::max(a.tailThickness * (1.0f - 0.85f * u1), skin.cell * 1.5f), skin.tail[i],
             i == 0 ? 0.05f * scale : skin.cell * 1.5f);
    }
    // A swollen belly hanging under the middle of it
    if (a.belly > 0.0f)
    {
        const float sag = std::min(halfDepth * 0.55f * a.belly, a.hipHeight * 0.45f);
        const glm::vec3 under = onTorso(0.45f, glm::pi<float>(), 0.7f) - glm::vec3(0.0f, sag * 0.5f, 0.0f);
        blob(under, {halfWidth * (0.85f + 0.3f * a.belly), halfDepth * 0.45f + sag * 0.5f, a.length * (0.22f + 0.08f * a.belly)}, noTurn, midSpine,
             torsoBlend * 3.0f);
    }

    // Flesh round the foot of each horn
    const auto hornRoot = [&](int pair, float side)
    { return pose.head + glm::vec3(side * hw * (0.2f + 0.08f * static_cast<float>(pair)), hd * (0.34f - 0.06f * static_cast<float>(pair)), hl * (0.08f + 0.2f * static_cast<float>(pair))); };
    std::vector<glm::vec3> hornRoots;
    for (int pair = 0; pair < a.horns / 2; ++pair)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            const Seat seat = onHead(hornRoot(pair, side));
            hornRoots.push_back(seat.at);
        }
    }
    for (const glm::vec3& at : hornRoots)
    {
        const float wide = std::min(hw, hl * 0.8f) * 0.1f;
        blob(at, {wide, wide * 0.6f, wide}, noTurn, skin.head, wide);
    }

    sculpture.Finish(skin.cell);

    // The fine detail of the skin is its texture's
    glm::vec3 faceLo = pose.head + glm::vec3(-hw * 0.56f, -hd * 0.42f, faceTipZ - hl * 0.04f);
    glm::vec3 faceHi = pose.head + glm::vec3(hw * 0.56f, hd * 0.66f, hl * 0.34f);
    faceLo.y = std::min(faceLo.y, chin.y - hd * head.jawDeep * 1.6f);
    faceLo.z -= head.beak > 0.0f ? hl * 0.06f : 0.0f;
    const auto onFace = [&](const glm::vec3& p) { return glm::all(glm::greaterThan(p, faceLo)) && glm::all(glm::lessThan(p, faceHi)); };
    const auto surfaceAt = [&](const glm::vec3& p) { return sculpture.Distance(p); };
    const auto surfaceNormal = [&](const glm::vec3& p, float h)
    {
        const glm::vec3 g{surfaceAt(p + glm::vec3(h, 0.0f, 0.0f)) - surfaceAt(p - glm::vec3(h, 0.0f, 0.0f)),
                          surfaceAt(p + glm::vec3(0.0f, h, 0.0f)) - surfaceAt(p - glm::vec3(0.0f, h, 0.0f)),
                          surfaceAt(p + glm::vec3(0.0f, 0.0f, h)) - surfaceAt(p - glm::vec3(0.0f, 0.0f, h))};
        const float length = glm::length(g);
        return length > 1e-8f ? g / length : glm::vec3(0.0f, 1.0f, 0.0f);
    };
    // Sampled closer together over its face, on a grid stretched there
    const float shrink = fine / skin.cell;
    const glm::vec3 wide = (faceHi - faceLo) / shrink;
    const auto unstretched = [&](const glm::vec3& u)
    {
        glm::vec3 p;
        for (int axis = 0; axis < 3; ++axis)
        {
            const float in = u[axis] - faceLo[axis];
            p[axis] = in <= 0.0f ? u[axis] : in < wide[axis] ? faceLo[axis] + in * shrink : faceHi[axis] + in - wide[axis];
        }
        return p;
    };
    const DistanceGrid grid = SampleDistance(sculpture.Lo(), glm::max(sculpture.Hi(), faceHi) + wide - (faceHi - faceLo), skin.cell,
                                             [&](const glm::vec3& u) { return surfaceAt(unstretched(u)); });
    MeshData surface = LargestPiece(SurfaceNets(grid));
    for (MeshVertex& vertex : surface.vertices)
    {
        vertex.position = unstretched(vertex.position);
    }
    // Evened out along the surface: every point to the middle of those round it, and back onto the shape
    {
        std::vector<glm::vec3> middle(surface.vertices.size());
        std::vector<float> count(surface.vertices.size());
        for (int pass = 0; pass < 2; ++pass)
        {
            std::fill(middle.begin(), middle.end(), glm::vec3(0.0f));
            std::fill(count.begin(), count.end(), 0.0f);
            for (size_t i = 0; i + 2 < surface.indices.size(); i += 3)
            {
                for (size_t k = 0; k < 3; ++k)
                {
                    const uint32_t from = surface.indices[i + k];
                    const uint32_t to = surface.indices[i + (k + 1) % 3];
                    middle[from] += surface.vertices[to].position;
                    middle[to] += surface.vertices[from].position;
                    count[from] += 1.0f;
                    count[to] += 1.0f;
                }
            }
            ParallelFor(surface.vertices.size(), [&](size_t first, size_t last)
            {
                for (size_t v = first; v < last; ++v)
                {
                    glm::vec3& p = surface.vertices[v].position;
                    p = glm::mix(p, middle[v] / std::max(count[v], 1.0f), 0.6f);
                    p -= surfaceNormal(p, (onFace(p) ? fine : skin.cell) * 0.5f) * surfaceAt(p);
                }
            }, 128);
        }
    }

    // The colours it is painted in, before shading
    const glm::vec3 skinColour = a.skin;
    const glm::vec3 boneColour = glm::mix(a.skin, glm::vec3(0.72f, 0.68f, 0.58f), 0.3f + 0.25f * ribs);
    std::array<glm::vec3, static_cast<size_t>(Zone::Count)> palette{};
    palette[static_cast<size_t>(Zone::Skin)] = skinColour;
    palette[static_cast<size_t>(Zone::Bone)] = boneColour;
    palette[static_cast<size_t>(Zone::Hollow)] = glm::vec3(0.01f, 0.008f, 0.008f);
    palette[static_cast<size_t>(Zone::Gums)] = glm::mix(glm::vec3(0.17f, 0.035f, 0.038f), a.skin * 0.35f, 0.25f);
    palette[static_cast<size_t>(Zone::Tongue)] = glm::vec3(0.36f, 0.1f, 0.1f);
    palette[static_cast<size_t>(Zone::Teeth)] = glm::vec3(0.5f, 0.42f, 0.28f);
    palette[static_cast<size_t>(Zone::Claw)] = glm::mix(glm::vec3(0.07f, 0.06f, 0.055f), a.markings, 0.35f);
    palette[static_cast<size_t>(Zone::Plate)] = glm::mix(a.skin, a.markings, 0.45f) * 0.75f;
    palette[static_cast<size_t>(Zone::Membrane)] = a.accent;
    palette[static_cast<size_t>(Zone::Eye)] = glm::vec3(0.02f, 0.017f, 0.015f);
    std::array<float, static_cast<size_t>(Zone::Count)> wetness{};
    wetness.fill(1.0f);
    wetness[static_cast<size_t>(Zone::Gums)] = 0.38f;
    wetness[static_cast<size_t>(Zone::Tongue)] = 0.55f;
    wetness[static_cast<size_t>(Zone::Teeth)] = 0.6f;
    wetness[static_cast<size_t>(Zone::Claw)] = 0.45f;
    wetness[static_cast<size_t>(Zone::Hollow)] = 0.7f;
    wetness[static_cast<size_t>(Zone::Bone)] = 0.85f;
    wetness[static_cast<size_t>(Zone::Eye)] = 0.1f;

    const size_t boneCount = skin.bones.size();
    const float weightSpread = std::max(0.022f * scale, skin.cell * 1.4f);
    const float colourSpread = fine * 1.2f;

    skin.weights.resize(surface.vertices.size());
    ParallelFor(surface.vertices.size(), [&](size_t first, size_t last) {
    std::vector<float> boneDistance(boneCount);
    for (size_t v = first; v < last; ++v)
    {
        MeshVertex& vertex = surface.vertices[v];
        // Onto the surface itself, from where the grid put it
        glm::vec3 p = vertex.position;
        const float near_ = onFace(p) ? fine : skin.cell;
        glm::vec3 normal = surfaceNormal(p, near_ * 0.5f);
        p -= normal * surfaceAt(p);
        normal = surfaceNormal(p, near_ * 0.4f);
        vertex.position = p;
        vertex.normal = normal;

        std::fill(boneDistance.begin(), boneDistance.end(), std::numeric_limits<float>::max());
        std::array<float, static_cast<size_t>(Zone::Count)> zoneWeight{};
        float nearest = std::numeric_limits<float>::max();
        const std::vector<uint16_t>* near = sculpture.Near(p);
        const std::array<float, kGroups> groups = sculpture.Groups(p);
        const size_t of = static_cast<size_t>(std::min_element(groups.begin(), groups.end()) - groups.begin());
        // In front of the joint, the jaw and the skull are each their own
        const bool apart = of > 0 && p.z < pose.head.z - hl * 0.03f;
        std::vector<std::pair<float, Zone>> zones;
        if (near != nullptr)
        {
            for (const uint16_t index : *near)
            {
                const Shape& shape = sculpture.shapes[index];
                if ((apart && shape.group > 0 && shape.group != of) || (shape.cut && shape.group != of))
                {
                    continue;
                }
                const float d = shape.Distance(p);
                if (shape.cut)
                {
                    // On the wall of something carved out, it is painted as what was carved
                    const float onWall = 1.0f - std::abs(d) / (fine * 1.6f);
                    if (onWall > 0.0f)
                    {
                        zoneWeight[static_cast<size_t>(shape.zone)] += onWall * 4.0f;
                    }
                    continue;
                }
                if (shape.stretches.empty())
                {
                    boneDistance[static_cast<size_t>(shape.bone)] = std::min(boneDistance[static_cast<size_t>(shape.bone)], d);
                }
                else
                {
                    float past = 0.0f;
                    const float where = shape.loft->Where(p, past);
                    for (const Shape::Stretch& stretch : shape.stretches)
                    {
                        const float off = std::max({stretch.from - where, where - stretch.to, 0.0f}) * stretch.metres;
                        boneDistance[static_cast<size_t>(stretch.bone)] = std::min(boneDistance[static_cast<size_t>(stretch.bone)], d + off * 0.6f);
                    }
                }
                nearest = std::min(nearest, d);
                zones.emplace_back(d, shape.zone);
            }
        }
        for (const auto& [d, zone] : zones)
        {
            zoneWeight[static_cast<size_t>(zone)] += std::exp(-(d - nearest) / colourSpread);
        }

        // The four nearest bones, weighted by how near
        std::array<std::pair<float, int>, 4> best{};
        best.fill({std::numeric_limits<float>::max(), 0});
        for (size_t b = 0; b < boneCount; ++b)
        {
            const float d = boneDistance[b];
            if (d >= best[3].first)
            {
                continue;
            }
            best[3] = {d, static_cast<int>(b)};
            std::sort(best.begin(), best.end());
        }
        SkinWeights& weights = skin.weights[v];
        float total = 0.0f;
        for (size_t k = 0; k < 4; ++k)
        {
            const float w = best[k].first < std::numeric_limits<float>::max()
                                ? std::exp(-(best[k].first - best[0].first) / weightSpread)
                                : 0.0f;
            weights.bone[k] = static_cast<uint8_t>(best[k].second);
            weights.weight[k] = w < 0.02f ? 0.0f : w;
            total += weights.weight[k];
        }
        if (total <= 0.0f)
        {
            weights.bone = {static_cast<uint8_t>(skin.pelvis), 0, 0, 0};
            weights.weight = {1.0f, 0.0f, 0.0f, 0.0f};
        }
        else
        {
            for (float& w : weights.weight)
            {
                w /= total;
            }
        }

        // The paint
        glm::vec3 colour{0.0f};
        float wet = 0.0f;
        float zoneTotal = 0.0f;
        for (size_t z = 0; z < zoneWeight.size(); ++z)
        {
            colour += palette[z] * zoneWeight[z];
            wet += wetness[z] * zoneWeight[z];
            zoneTotal += zoneWeight[z];
        }
        if (zoneTotal > 0.0f)
        {
            colour /= zoneTotal;
            wet /= zoneTotal;
        }
        else
        {
            colour = skinColour;
            wet = 1.0f;
        }
        if (zoneTotal > 0.0f)
        {
            const float skinShare = zoneWeight[static_cast<size_t>(Zone::Skin)] / zoneTotal;
            if (skinShare > 0.01f)
            {
                const float back = glm::smoothstep(-0.4f, 0.5f, normal.y);
                const glm::vec3 shaded = glm::mix(a.underside, a.skin, back);
                const float mark = Marking(a, p, normal, 0.14f * a.patternScale * std::max(scale, 0.35f));
                const glm::vec3 painted = glm::mix(shaded, a.markings, mark);
                colour = glm::mix(colour, painted, skinShare);
            }
        }
        // Its hands, feet and the end of its tail darker, and raw round the eyes and the mouth
        {
            float ends = 0.0f;
            for (size_t k = 0; k < 4; ++k)
            {
                const BoneKind kind = skin.bones[weights.bone[k]].kind;
                ends += weights.weight[k] * (kind == BoneKind::End ? 1.0f : kind == BoneKind::Lower ? 0.55f : kind == BoneKind::Tail ? 0.45f : 0.0f);
            }
            colour *= 1.0f - 0.42f * ends;
            float raw = 0.0f;
            for (const Eyeball& eye : eyeballs)
            {
                raw = std::max(raw, 0.7f * (1.0f - glm::smoothstep(eye.radius * 1.2f, eye.radius * 2.6f, glm::distance(p, eye.at))));
            }
            if ((of == 1 || of == 2) && groups[1] < 1.0e5f && groups[2] < 1.0e5f)
            {
                // Its lips
                const float line = std::abs(p.y - (of == 2 ? onJaw(glm::vec3(p.x, pose.head.y + gumLine, p.z)).y : pose.head.y + gumLine));
                raw = std::max(raw, 0.45f * (1.0f - glm::smoothstep(hd * 0.02f, hd * 0.1f, line)) * (1.0f - glm::smoothstep(-hl * 0.02f, hl * 0.04f, p.z - pose.head.z)));
            }
            colour = glm::mix(colour, colour * glm::vec3(0.42f, 0.33f, 0.33f) + glm::vec3(0.012f, 0.003f, 0.003f), raw);
        }
        // Darker in the creases
        float occlusion = 0.0f;
        float weight = 1.0f;
        for (const float step : {near_ * 1.5f, near_ * 3.5f, near_ * 7.5f})
        {
            occlusion += weight * std::max(0.0f, step - sculpture.Distance(p + normal * step)) / step;
            weight *= 0.5f;
        }
        colour *= std::clamp(1.0f - occlusion * 0.75f, 0.3f, 1.0f);
        vertex.color = PackColour(colour, wet);
        // How much of it is skin (Material::surfaceOnRest)
        const float covered = zoneTotal > 0.0f ? (zoneWeight[static_cast<size_t>(Zone::Skin)] + 0.7f * zoneWeight[static_cast<size_t>(Zone::Plate)]) / zoneTotal : 1.0f;
        vertex.uv = {std::clamp(covered, 0.0f, 1.0f), 0.0f};
    }
    }, 128);

    // How it follows its bones, evened out over the skin, so a joint creases as skin does
    {
        std::vector<uint32_t> starts(surface.vertices.size() + 1, 0);
        for (const uint32_t index : surface.indices)
        {
            ++starts[index + 1];
        }
        for (size_t v = 0; v + 1 < starts.size(); ++v)
        {
            starts[v + 1] += starts[v];
        }
        std::vector<uint32_t> beside(surface.indices.size());
        std::vector<uint32_t> filled(starts.begin(), starts.end() - 1);
        for (size_t i = 0; i < surface.indices.size(); ++i)
        {
            const size_t next = i % 3 == 2 ? i - 2 : i + 1;
            beside[filled[surface.indices[i]]++] = surface.indices[next];
        }
        std::vector<SkinWeights> smoothed(skin.weights.size());
        for (int pass = 0; pass < 6; ++pass)
        {
            ParallelFor(skin.weights.size(), [&](size_t first, size_t last)
            {
                std::vector<std::pair<uint8_t, float>> sum;
                for (size_t v = first; v < last; ++v)
                {
                    sum.clear();
                    const auto add = [&](const SkinWeights& w, float share)
                    {
                        for (size_t k = 0; k < 4; ++k)
                        {
                            if (w.weight[k] <= 0.0f)
                            {
                                continue;
                            }
                            const auto known = std::find_if(sum.begin(), sum.end(), [&](const auto& one) { return one.first == w.bone[k]; });
                            if (known != sum.end())
                            {
                                known->second += w.weight[k] * share;
                            }
                            else
                            {
                                sum.emplace_back(w.bone[k], w.weight[k] * share);
                            }
                        }
                    };
                    const uint32_t from = starts[v];
                    const uint32_t to = starts[v + 1];
                    add(skin.weights[v], to > from ? 0.4f : 1.0f);
                    for (uint32_t b = from; b < to; ++b)
                    {
                        add(skin.weights[beside[b]], 0.6f / static_cast<float>(to - from));
                    }
                    std::sort(sum.begin(), sum.end(), [](const auto& x, const auto& y) { return x.second > y.second || (x.second == y.second && x.first < y.first); });
                    SkinWeights& out = smoothed[v];
                    out = {};
                    float total = 0.0f;
                    for (size_t k = 0; k < std::min<size_t>(sum.size(), 4); ++k)
                    {
                        out.bone[k] = sum[k].first;
                        out.weight[k] = sum[k].second;
                        total += sum[k].second;
                    }
                    for (float& w : out.weight)
                    {
                        w /= std::max(total, 1e-6f);
                    }
                }
            }, 512);
            skin.weights.swap(smoothed);
        }
    }

    // Far fewer triangles for nearly the same shape
    {
        // Less for the skin the more teeth and fingers go on after it
        const float after = 440.0f * static_cast<float>(skin.limbs.size()) * static_cast<float>(a.fingers) + 560.0f * static_cast<float>(a.teeth);
        const size_t target = static_cast<size_t>(std::max(std::clamp(24000.0f * scale, 21000.0f, 25000.0f) - std::max(after - 11000.0f, 0.0f), 17000.0f));
        std::vector<uint32_t> kept;
        MeshData simple = SimplifyMesh(surface, target, 0.0012f, kept);
        if (simple.TriangleCount() > target + target / 8)
        {
            simple = SimplifyMesh(surface, target, 0.002f, kept);
        }
        std::vector<SkinWeights> weights(kept.size());
        for (size_t v = 0; v < kept.size(); ++v)
        {
            weights[v] = skin.weights[kept[v]];
        }
        skin.weights = std::move(weights);
        surface = std::move(simple);
    }
    skin.mesh = std::move(surface);
    if (skin.head >= 0)
    {
        for (size_t v = 0; v < skin.mesh.vertices.size() && v < skin.weights.size(); ++v)
        {
            float pull = 0.0f;
            for (const Eyeball& eye : eyeballs)
            {
                const float away = glm::distance(skin.mesh.vertices[v].position, eye.at);
                pull = std::max(pull, 1.0f - glm::smoothstep(eye.radius * 2.4f, eye.radius * 4.0f, away));
            }
            if (pull <= 0.0f)
            {
                continue;
            }
            SkinWeights& w = skin.weights[v];
            float headShare = 0.0f;
            for (size_t k = 0; k < w.bone.size(); ++k)
            {
                w.weight[k] *= 1.0f - pull;
                headShare += w.bone[k] == static_cast<uint8_t>(skin.head) ? w.weight[k] : 0.0f;
            }
            // Into the head's place among its four, or the smallest's
            size_t slot = 0;
            for (size_t k = 0; k < w.bone.size(); ++k)
            {
                if (w.bone[k] == static_cast<uint8_t>(skin.head))
                {
                    slot = k;
                    break;
                }
                if (w.weight[k] < w.weight[slot])
                {
                    slot = k;
                }
            }
            if (w.bone[slot] != static_cast<uint8_t>(skin.head))
            {
                w.weight[slot] = 0.0f;
                headShare = 0.0f;
            }
            w.bone[slot] = static_cast<uint8_t>(skin.head);
            w.weight[slot] = headShare + pull;
            float total = 0.0f;
            for (const float share : w.weight)
            {
                total += share;
            }
            for (float& share : w.weight)
            {
                share /= std::max(total, 1e-6f);
            }
        }
    }

    // Things fixed to the bones
    std::vector<Attached> attached;
    const auto attach = [&](MeshData mesh, int bone, Zone zone, std::vector<glm::vec3> roots = {})
    { attached.push_back({std::move(mesh), bone, zone, std::move(roots)}); };
    // How far to move something so its root is `depth` into the flesh (of one bone, or of any)
    const auto sunk = [&](const glm::vec3& root, float depth, int bone)
    {
        const auto at = [&](const glm::vec3& p) { return bone >= 0 ? sculpture.DistanceOf(bone, p) : sculpture.Distance(p); };
        glm::vec3 p = root;
        for (int i = 0; i < 24; ++i)
        {
            const float d = at(p) + depth;
            if (d <= 0.0f)
            {
                break;
            }
            const float h = std::max(depth * 0.5f, fine * 0.4f);
            const glm::vec3 slope{at(p + glm::vec3(h, 0.0f, 0.0f)) - at(p - glm::vec3(h, 0.0f, 0.0f)), at(p + glm::vec3(0.0f, h, 0.0f)) - at(p - glm::vec3(0.0f, h, 0.0f)),
                                  at(p + glm::vec3(0.0f, 0.0f, h)) - at(p - glm::vec3(0.0f, 0.0f, h))};
            if (glm::length(slope) < 1e-7f)
            {
                break;
            }
            p -= glm::normalize(slope) * std::min(d, depth + fine * 6.0f) * 0.8f;
        }
        return p - root;
    };

    for (const Eyeball& eye : eyeballs)
    {
        MeshData ball;
        // Well inside the living eye, which is drawn over it
        ball.Append(Primitives::Sphere(eye.radius * 0.8f, 12, 9), glm::translate(identity, eye.at));
        attach(std::move(ball), skin.head, Zone::Eye);
    }

    // Teeth, right round the front of each jaw: small ones there, a long pair either side, and shorter to the corner
    {
        // How far a tooth is into the other jaw with the mouth this far open
        const auto intoOther = [&](bool under, const glm::vec3& root, const glm::vec3& tip, float thick, float gape)
        {
            const glm::mat4 shut = glm::translate(identity, hinge) *
                                   glm::mat4_cast(glm::angleAxis((under ? 1.0f : -1.0f) * (restGape - gape), glm::vec3(1.0f, 0.0f, 0.0f))) * glm::translate(identity, -hinge);
            float in = 0.0f;
            for (const float along : {0.5f, 0.75f, 0.97f})
            {
                const glm::vec3 p = glm::vec3(shut * glm::vec4(glm::mix(root, tip, along), 1.0f));
                in = std::max(in, thick * (1.0f - along) - sculpture.DistanceOf(under ? skin.head : skin.jaw, p));
            }
            return in;
        };
        // They are cut to fit it a little open, and it never shuts further than the longest of them lets it
        const float fits = glm::radians(5.0f);
        struct Placed
        {
            glm::vec3 root;
            glm::vec3 tip;
            float radius;
            bool under;
        };
        std::vector<Placed> placed;
        const glm::mat4 closing = glm::translate(identity, hinge) * glm::mat4_cast(glm::angleAxis(restGape - fits, glm::vec3(1.0f, 0.0f, 0.0f))) * glm::translate(identity, -hinge);
        // Whether a tooth would stand through one already in, its mouth as shut as it goes
        const auto intoTeeth = [&](const Placed& tooth)
        {
            for (const Placed& other : placed)
            {
                const bool across = other.under != tooth.under;
                if (!across && glm::distance(other.root, tooth.root) > other.radius + tooth.radius + 0.5f * (glm::distance(other.root, other.tip) + glm::distance(tooth.root, tooth.tip)))
                {
                    continue;
                }
                for (int i = across ? 1 : 3; i <= 6; ++i)
                {
                    const float mine = static_cast<float>(i) / 6.0f;
                    glm::vec3 p = glm::mix(tooth.root, tooth.tip, mine);
                    p = across ? glm::vec3(closing * glm::vec4(p, 1.0f)) : p;
                    const glm::vec3 line = other.tip - other.root;
                    const float theirs = std::clamp(glm::dot(p - other.root, line) / std::max(glm::dot(line, line), 1e-8f), 0.0f, 1.0f);
                    if (glm::distance(p, other.root + line * theirs) < 0.85f * (tooth.radius * (1.0f - mine) + other.radius * (1.0f - theirs)))
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        const float most = glm::radians(13.0f);
        const float needle = a.headShape == HeadShape::Maw ? 0.62f : 1.0f;
        for (const bool under : {false, true})
        {
            if (head.beak > 0.0f)
            {
                break;
            }
            MeshData teeth;
            std::vector<glm::vec3> roots;
            const float run = archRun[under ? 1 : 0].back();
            const float typical = headThick * 0.036f * (0.8f + 0.3f * std::min(a.toothLength, 1.6f)) * needle;
            const int perSide = std::clamp(static_cast<int>(run * 0.92f / std::max(typical * (3.0f - 0.07f * static_cast<float>(a.teeth)), 0.008f)), 5, 13);
            const float spacing = run * 0.92f / static_cast<float>(perSide);
            for (const float side : {-1.0f, 1.0f})
            {
                for (int k = 0; k < perSide; ++k)
                {
                    const uint32_t id = static_cast<uint32_t>(k) + (side > 0.0f ? 100u : 0u) + (under ? 40u : 0u);
                    const float t = (static_cast<float>(k) + (under ? 0.95f : 0.45f) + 0.22f * (Detail(a.seed, 400u + id) - 0.5f)) * spacing / run;
                    if (t > 0.95f)
                    {
                        continue;
                    }
                    const float fang = std::exp(-std::pow((t - (under ? 0.2f : 0.27f)) / 0.075f, 2.0f));
                    float length = headThick * head.teeth * std::clamp(a.toothLength, 0.7f, 1.7f) * (0.075f + 0.045f * Detail(a.seed, id) + 0.13f * fang) * (1.0f - 0.5f * t) * (under ? 0.72f : 1.0f);
                    if (Detail(a.seed, 320u + id) < 0.07f)
                    {
                        length *= 0.5f; // broken
                    }
                    const float radius = std::max(std::min({spacing * 0.46f, length * 0.26f * needle + headThick * 0.006f, headThick * 0.05f}), 0.0026f);
                    const glm::vec3 at = onArch(under, t, side);
                    glm::vec3 along = onArch(under, t + 0.02f, side) - onArch(under, t - 0.02f, side);
                    along = t < 0.03f ? glm::vec3(side, 0.0f, 0.0f) : glm::normalize(along + glm::vec3(1e-7f));
                    const glm::vec3 out = glm::normalize(glm::cross(along, up) * side + glm::vec3(0.0f, 0.0f, 1e-6f));
                    const float down = under ? 1.0f : -1.0f;
                    const glm::vec3 lean = glm::vec3(0.0f, 0.0f, 0.22f + 0.2f * t) + glm::vec3(Detail(a.seed, 500u + id) - 0.5f, 0.0f, Detail(a.seed, 540u + id) - 0.5f) * std::min(0.24f, 0.5f * spacing / std::max(length, 1e-4f));
                    const glm::vec3 root = at - glm::vec3(0.0f, down * radius * 0.6f, 0.0f);
                    const glm::vec3 in = sunk(root, radius * 0.7f, under ? skin.jaw : skin.head);
                    glm::vec3 tip{0.0f};
                    bool clear = false;
                    for (const float share : {1.0f, 0.82f, 0.66f, 0.5f, 0.36f})
                    {
                        for (const float splay : {0.08f, 0.26f, 0.44f})
                        {
                            tip = root + glm::normalize(glm::vec3(0.0f, down, 0.0f) + out * splay + lean) * (length * share + radius * 0.6f);
                            clear = intoOther(under, root + in, tip + in, radius, fits) <= 0.0f && !intoTeeth({root + in, tip + in, radius, under});
                            if (clear)
                            {
                                break;
                            }
                        }
                        if (clear)
                        {
                            break;
                        }
                    }
                    for (skin.leastGape = std::max(skin.leastGape, clear ? fits : 0.0f);
                         skin.leastGape < most && intoOther(under, root + in, tip + in, radius, skin.leastGape) > 0.0f;)
                    {
                        skin.leastGape += glm::radians(1.0f);
                    }
                    placed.push_back({root + in, tip + in, radius, under});
                    teeth.Append(CurvedTooth(root + in, tip + in, glm::normalize(out * 0.8f - glm::vec3(0.0f, 0.0f, 0.5f)), radius, 0.78f), identity);
                    roots.resize(teeth.vertices.size(), root + in);
                }
            }
            if (!teeth.vertices.empty())
            {
                attach(std::move(teeth), under ? skin.jaw : skin.head, Zone::Teeth, std::move(roots));
            }
        }
        // Its tongue, lying in the jaw, a crease down it and its tip up a little
        {
            constexpr int kRings = 16;
            constexpr int kRound = 14;
            MeshData tongue;
            const auto point = [&](int ring, int k)
            {
                const float t = static_cast<float>(ring) / kRings; // from its root to its tip
                const float z = glm::mix(0.02f, -0.8f, t);
                const float drawn = std::sqrt(std::max(1.0f - std::pow(t, 4.0f), 0.0f)) * (0.84f + 0.16f * std::sin(t * 3.0f));
                const float wide = std::max(jawWide(z) * 0.5f, fine) * drawn;
                const float thick = hd * 0.05f * (1.2f - 0.55f * t) * drawn;
                const float turned = static_cast<float>(k) / kRound * glm::two_pi<float>();
                const float x = std::cos(turned);
                const float y = std::sin(turned);
                const float crease = y > 0.0f ? 0.45f * std::exp(-x * x * 14.0f) : 0.0f;
                const float bed = hd * (head.jawDeep * -0.36f + 0.02f * std::sin(t * 5.0f) + 0.05f * t * t);
                return onJaw(pose.head + glm::vec3(x * wide, lipLine(z) + bed + thick * (y - crease), headZ(z)));
            };
            for (int ring = 0; ring <= kRings; ++ring)
            {
                for (int k = 0; k < kRound; ++k)
                {
                    const glm::vec3 round = point(ring, (k + 1) % kRound) - point(ring, (k + kRound - 1) % kRound);
                    const glm::vec3 onward = point(std::min(ring + 1, kRings), k) - point(std::max(ring - 1, 0), k);
                    MeshVertex vertex;
                    vertex.position = point(ring, k);
                    const glm::vec3 normal = glm::cross(onward, round);
                    vertex.normal = glm::length(normal) > 1.0e-9f ? glm::normalize(normal) : glm::vec3(0.0f, 0.0f, -1.0f);
                    tongue.vertices.push_back(vertex);
                }
            }
            for (int ring = 0; ring < kRings; ++ring)
            {
                for (int k = 0; k < kRound; ++k)
                {
                    const uint32_t p0 = static_cast<uint32_t>(ring * kRound + k);
                    const uint32_t p1 = static_cast<uint32_t>(ring * kRound + (k + 1) % kRound);
                    tongue.indices.insert(tongue.indices.end(), {p0, p0 + kRound, p1, p1, p0 + kRound, p1 + kRound});
                }
            }
            for (uint32_t k = 1; k + 1 < static_cast<uint32_t>(kRound); ++k)
            {
                tongue.indices.insert(tongue.indices.end(), {0u, k + 1, k});
            }
            attach(std::move(tongue), skin.jaw, Zone::Tongue);
        }
    }
    // Fingers and toes, and the claws on them
    for (size_t i = 0; i < limbShapes.size(); ++i)
    {
        const LimbShape& shape = limbShapes[i];
        const LegPair& pair = *pose.legs[i].pair;
        const int bone = skin.limbs[i].end;
        const float t = std::max(pair.thickness, skin.cell * 2.6f);
        const glm::vec3 toward = glm::normalize(shape.toe - shape.ankle);
        const glm::vec3 acrossFoot = glm::normalize(glm::cross(toward, up));
        if (pair.blade)
        {
            // A scythe of horn where a hand would be
            const glm::vec3 outWay = glm::normalize(toward + glm::vec3(0.0f, 0.16f, 0.0f));
            MeshData blade;
            const glm::vec3 root = shape.ankle - outWay * (t * 0.35f);
            blade.Append(CurvedTooth(root, shape.ankle + outWay * pair.foot + glm::vec3(0.0f, -pair.foot * 0.5f, 0.0f), up, t * 0.5f, 0.42f), identity);
            attach(std::move(blade), bone, Zone::Claw);
            continue;
        }
        MeshData fingers;
        MeshData claws;
        // One of rows of them: small, and its fingers only skin
        const bool small = a.deformity == Deformity::ManyArms && pair.held && pair.along > 0.05f;
        const int digits = small ? 3 : std::max(a.fingers - (pair.arm ? 0 : 1), 2);
        const float palm = std::max(t * (pair.arm ? 0.62f : 0.74f), skin.cell * 1.6f);
        const float thick = std::max({palm / static_cast<float>(digits) * 0.95f, t * 0.15f, 0.005f});
        const bool grips = pair.held;
        const float floor = grips ? -1.0e3f : 0.0f;
        const float fingerLength = pair.foot * (grips ? 1.05f : pair.arm ? 0.8f : 0.62f);
        const float clawLength = pair.foot * (pair.arm ? 0.4f : 0.36f) * a.clawLength;
        for (int f = 0; f < digits; ++f)
        {
            const float u = static_cast<float>(f) / static_cast<float>(digits - 1) - 0.5f;
            const float splay = u * (pair.arm ? 1.1f : 0.85f) + (Detail(a.seed, 200u + static_cast<uint32_t>(i * 8 + static_cast<size_t>(f))) - 0.5f) * 0.18f;
            const glm::vec3 flatWay = glm::normalize(glm::vec3(toward.x, 0.0f, toward.z) * std::cos(splay) + acrossFoot * std::sin(splay));
            const float length = fingerLength * (1.0f - 0.32f * std::abs(u) * 2.0f);
            const float curl = grips ? 0.5f : 0.0f;
            std::array<glm::vec3, 4> joints;
            joints[0] = shape.toe + acrossFoot * (u * (small ? 1.1f : 1.55f) * palm) - toward * (t * (small ? 0.9f : 0.3f));
            joints[1] = joints[0] + flatWay * (length * 0.42f + t * 0.3f) + up * (grips ? -length * 0.05f : length * 0.1f);
            joints[2] = joints[1] + glm::normalize(flatWay - up * (0.25f + curl)) * (length * 0.34f);
            joints[3] = joints[2] + glm::normalize(flatWay - up * (0.55f + curl * 1.6f)) * (length * 0.26f);
            const float r0 = thick;
            const float r1 = thick * 0.62f;
            for (size_t k = 1; k < 4; ++k)
            {
                joints[k].y = std::max(joints[k].y, floor + glm::mix(r0, r1, static_cast<float>(k) / 3.0f) * 0.95f);
            }
            fingers.Append(small ? Digit(joints, r0, r1 * 0.7f, 0.92f, up, 6, 9) : Digit(joints, r0, r1, 0.92f, up), identity);
            if (small)
            {
                continue;
            }
            // The claw: out over the end of it and hooked down
            const glm::vec3 last = glm::normalize(joints[3] - joints[2]);
            const glm::vec3 seat = joints[3] - last * (r1 * 0.7f) + up * (r1 * 0.2f);
            glm::vec3 tip = joints[3] + glm::normalize(last + flatWay * 0.6f - up * 0.15f) * clawLength;
            tip.y = std::max(tip.y - clawLength * 0.25f, floor + 0.002f);
            claws.Append(CurvedTooth(seat, tip, up, r1 * 0.86f, 0.75f), identity);
        }
        attach(std::move(fingers), bone, Zone::Skin, {shape.toe});
        if (!claws.vertices.empty())
        {
            attach(std::move(claws), bone, Zone::Claw, {shape.toe});
        }
    }

    // Spurs along the spine, and the frills that catch sound
    if (a.spines > 0)
    {
        for (int s = 0; s < a.spines; ++s)
        {
            const float t = spineWhere(s);
            const float length = spineLong(s);
            const float radius = std::max(length * 0.13f, skin.cell);
            const glm::vec3 from = onTorso(t, 0.0f, 0.95f);
            const glm::vec3 base = from + sunk(from, radius * 1.2f, -1);
            const glm::vec3 tip = base + glm::normalize(glm::vec3(0.12f * (Detail(a.seed, 140u + static_cast<uint32_t>(s)) - 0.5f), 1.0f, 0.75f)) * (length + radius);
            MeshData placed;
            placed.Append(CurvedTooth(base, tip, glm::normalize(glm::vec3(0.0f, 0.6f, -1.0f)), radius, 0.35f), identity);
            attach(std::move(placed), spineBoneAt(t), Zone::Plate, {base});
        }
    }

    // Horns, swept back and up off the top of the skull
    if (a.horns > 0)
    {
        MeshData horns;
        for (int pair = 0; pair < a.horns / 2; ++pair)
        {
            const float k = static_cast<float>(pair);
            for (const float side : {-1.0f, 1.0f})
            {
                const glm::vec3 seat = hornRoots[static_cast<size_t>(pair * 2 + (side > 0.0f ? 1 : 0))];
                const glm::vec3 rootAt = seat + sunk(seat, hw * 0.03f, skin.head);
                const float length = a.hornLength * hl * (0.95f - 0.3f * k);
                const glm::vec3 tip = rootAt + glm::normalize(glm::vec3(side * 0.35f, 0.5f - 0.1f * k, 1.0f)) * length;
                horns.Append(CurvedTooth(rootAt, tip, glm::normalize(glm::vec3(side * 0.2f, -0.5f, 0.3f)), headThick * (0.075f - 0.015f * k), 0.82f), identity);
            }
        }
        attach(std::move(horns), skin.head, Zone::Plate);
    }
    // A sail of skin along the back, highest over the middle
    if (a.crest > 0.0f)
    {
        const float height = a.crest * (a.depth + a.width) * 0.5f;
        for (int piece = 0; piece < 3; ++piece)
        {
            constexpr int kColumns = 12;
            const float from = 0.06f + 0.86f * static_cast<float>(piece) / 3.0f;
            const float to = 0.06f + 0.86f * static_cast<float>(piece + 1) / 3.0f;
            const auto rise = [&](float t) { return height * std::pow(std::sin(glm::pi<float>() * std::clamp((t - 0.06f) / 0.86f, 0.0f, 1.0f)), 0.6f) * (0.9f + 0.1f * std::sin(t * 23.0f)); };
            const auto foot = [&](float u) { return onTorso(glm::mix(from, to, u), 0.0f, 0.82f); };
            const auto top = [&](float u) { return foot(u) + glm::vec3(0.0f, rise(glm::mix(from, to, u)), height * 0.15f); };
            MeshData sail = FleshSheet(foot, top, {1.0f, 0.0f, 0.0f}, std::max(height * 0.07f, fine), 3, kColumns, 5);
            std::vector<glm::vec3> feet;
            feet.reserve(sail.vertices.size());
            for (size_t v = 0; v < sail.vertices.size(); ++v)
            {
                feet.push_back(foot(static_cast<float>(v % static_cast<size_t>(kColumns + 1)) / kColumns));
            }
            attach(std::move(sail), spineBoneAt((from + to) * 0.5f), Zone::Membrane, std::move(feet));
        }
    }
    // Tusks up out of the lower jaw near its front, curving up and back
    if (a.tusks > 0 && head.beak <= 0.0f)
    {
        MeshData tusks;
        for (const float side : {-1.0f, 1.0f})
        {
            // Out of the side of the lower jaw, sunk into it
            const float thick = headThick * 0.055f;
            const glm::vec3 seat = onArch(true, 0.4f, side) + glm::vec3(side * hw * 0.03f, -hd * 0.02f, 0.0f);
            const glm::vec3 rootAt = seat + sunk(seat, thick * 0.9f, skin.jaw);
            const float length = a.tuskLength * hl * 0.6f;
            const glm::vec3 tip = rootAt + glm::normalize(glm::vec3(side * 0.6f, 0.6f, -0.3f)) * length;
            tusks.Append(CurvedTooth(rootAt, tip, glm::normalize(glm::vec3(side * 0.6f, -0.2f, -0.6f)), thick, 0.85f), identity);
        }
        attach(std::move(tusks), skin.jaw, Zone::Teeth);
    }
    // A mane of quills down the back of the neck and over the shoulders
    if (a.quills > 0)
    {
        const float reach = a.quillLength * (a.depth + a.width) * 0.5f;
        for (int k = 0; k < a.quills; ++k)
        {
            const float u = (static_cast<float>(k) + 0.5f) / static_cast<float>(a.quills);
            const float fan = (Detail(a.seed, 1100u + static_cast<uint32_t>(k)) - 0.5f) * 1.6f; // Round the top, either side
            const float length = reach * (0.6f + 0.6f * Detail(a.seed, 1200u + static_cast<uint32_t>(k))) * (u < 0.6f ? 1.0f : 1.25f);
            glm::vec3 rootAt;
            int bone;
            if (u < 0.6f)
            {
                // Down the neck, from behind the head to its root
                const float n = u / 0.6f;
                const glm::vec3 along = glm::mix(headBack, pose.neckBase, n);
                const float radius = glm::mix(neckTop, neckRoot, n);
                rootAt = along + glm::vec3(std::sin(fan) * radius * 0.8f, std::cos(fan) * radius * 0.8f, 0.0f);
                bone = n < 0.5f ? neckHigh : neckLow;
            }
            else
            {
                // Over the shoulders
                const float t = 1.0f - (u - 0.6f) / 0.4f * 0.25f;
                rootAt = onTorso(t, fan, 0.92f);
                bone = skin.chest;
            }
            rootAt += sunk(rootAt, std::max(length * 0.05f, 0.004f), -1);
            const glm::vec3 tip = rootAt + glm::normalize(glm::vec3(std::sin(fan) * 0.6f, 0.75f, 1.0f)) * length;
            MeshData quill;
            quill.Append(CurvedTooth(rootAt, tip, glm::vec3(0.0f, -1.0f, 0.0f), std::max(length * 0.05f, 0.004f), 1.0f), identity);
            attach(std::move(quill), bone, Zone::Plate, {rootAt});
        }
    }
    // Spurs out of the backs of the front legs' elbows or knees
    if (a.spurs)
    {
        for (size_t i = 0; i < skin.limbs.size() && i < limbShapes.size(); ++i)
        {
            const LegPair& pair = *pose.legs[i].pair;
            if (!pair.arm && pair.along > 0.34f)
            {
                continue;
            }
            const LimbShape& shape = limbShapes[i];
            const float side = pose.legs[i].side;
            const float length = pair.thickness * (2.5f + 1.5f * Detail(a.seed, 1300u + static_cast<uint32_t>(i)));
            const glm::vec3 tip = shape.knee + glm::normalize(glm::vec3(side * 0.35f, 0.15f, 1.0f)) * length;
            MeshData spur;
            spur.Append(CurvedTooth(shape.knee, tip, glm::vec3(0.0f, 1.0f, 0.0f), pair.thickness * 0.35f, 0.7f), identity);
            attach(std::move(spur), skin.limbs[i].upper, Zone::Claw, {shape.knee});
        }
    }
    // Tall fins along the back, each its own, raked back
    if (a.fins > 0)
    {
        const float height = a.finHeight * (a.depth + a.width) * 0.5f;
        for (int k = 0; k < a.fins; ++k)
        {
            const float middle = 0.2f + 0.65f * (static_cast<float>(k) + 0.5f) / static_cast<float>(a.fins);
            const float half = 0.3f / static_cast<float>(a.fins);
            const float tall = height * (0.75f + 0.5f * Detail(a.seed, 1400u + static_cast<uint32_t>(k)));
            const glm::vec3 front = onTorso(middle + half, 0.0f, 0.84f);
            const glm::vec3 rear = onTorso(middle - half, 0.0f, 0.84f);
            const glm::vec3 peak = glm::mix(front, rear, 0.75f) + glm::vec3(0.0f, tall, tall * 0.35f);
            // Its edge bowed out up its front, and drawn in down behind its point
            const auto foot = [&](float u) { return glm::mix(front, rear, u); };
            const auto top = [&](float u)
            {
                const bool leading = u < 0.62f;
                const float t = leading ? u / 0.62f : (u - 0.62f) / 0.38f;
                const glm::vec3 a0 = leading ? front : peak;
                const glm::vec3 a2 = leading ? peak : rear + glm::vec3(0.0f, tall * 0.12f, 0.0f);
                const glm::vec3 a1 = leading ? glm::mix(front, peak, 0.5f) + glm::vec3(0.0f, tall * 0.2f, -tall * 0.08f) : glm::mix(peak, a2, 0.55f) - glm::vec3(0.0f, tall * 0.12f, tall * 0.14f);
                return (1.0f - t) * (1.0f - t) * a0 + 2.0f * (1.0f - t) * t * a1 + t * t * a2;
            };
            constexpr int kColumns = 12;
            MeshData fin = FleshSheet(foot, top, {1.0f, 0.0f, 0.0f}, std::max(tall * 0.08f, fine), 4, kColumns, 5);
            std::vector<glm::vec3> feet;
            feet.reserve(fin.vertices.size());
            for (size_t v = 0; v < fin.vertices.size(); ++v)
            {
                feet.push_back(foot(static_cast<float>(v % static_cast<size_t>(kColumns + 1)) / kColumns));
            }
            attach(std::move(fin), spineBoneAt(middle), Zone::Membrane, std::move(feet));
        }
    }
    // The tail's end
    if (a.tailEnd != TailEnd::Plain && tailPoints.size() >= 2)
    {
        const glm::vec3 end = tailPoints.back();
        const glm::vec3 way = glm::normalize(end - tailPoints[tailPoints.size() - 2]);
        glm::vec3 across = glm::cross(way, glm::vec3(0.0f, 1.0f, 0.0f));
        across = glm::length(across) > 1e-4f ? glm::normalize(across) : glm::vec3(1.0f, 0.0f, 0.0f);
        const glm::vec3 upWay = glm::normalize(glm::cross(across, way));
        const float thick = std::max(a.tailThickness, 0.02f);
        const int bone = skin.tail.back();
        MeshData piece;
        Zone zone = Zone::Plate;
        switch (a.tailEnd)
        {
        case TailEnd::Fan:
        {
            const float length = thick * 5.0f;
            const auto fanned = [&](float u) { return glm::radians(glm::mix(-55.0f, 55.0f, u)); };
            const auto foot = [&](float u) { return end - way * (thick * 0.6f) + across * (std::sin(fanned(u)) * thick * 0.3f); };
            const auto top = [&](float u) { return end + (way * std::cos(fanned(u)) + across * std::sin(fanned(u)) + upWay * 0.15f) * length; };
            piece = FleshSheet(foot, top, upWay, std::max(thick * 0.24f, fine), 4, 16, 5);
            zone = Zone::Membrane;
            break;
        }
        case TailEnd::Spikes:
        {
            const float length = thick * 3.2f;
            for (int k = 0; k < 4; ++k)
            {
                const float side = (k % 2 == 0) ? -1.0f : 1.0f;
                const float upTail = k < 2 ? 0.0f : 1.6f;
                // As thick as the tail is there
                const float here = std::max(thick * (0.15f + 0.85f * std::min(thick * upTail / std::max(a.tailLength, 0.1f), 1.0f)), skin.cell * 1.5f);
                const glm::vec3 seat = end - way * (thick * upTail + here * 0.5f) + (across * side + upWay) * (here * 0.3f);
                const glm::vec3 rootAt = seat + sunk(seat, thick * 0.12f, bone);
                const glm::vec3 tip = rootAt + glm::normalize(across * side + upWay * 0.9f + way * 0.35f) * length;
                piece.Append(CurvedTooth(rootAt, tip, way, here * 0.75f, 1.0f), identity);
            }
            break;
        }
        default:
            break;
        }
        if (!piece.vertices.empty())
        {
            attach(std::move(piece), bone, zone);
        }
    }

    // The skin's own weights where something grows from it
    const size_t fleshCount = skin.mesh.vertices.size();
    const auto weightsAt = [&](const glm::vec3& root, int bone, bool torso, float about)
    {
        float nearest = std::numeric_limits<float>::max();
        SkinWeights found;
        found.bone = {static_cast<uint8_t>(bone), 0, 0, 0};
        found.weight = {1.0f, 0.0f, 0.0f, 0.0f};
        for (size_t v = 0; v < fleshCount; ++v)
        {
            const float d = glm::distance(skin.mesh.vertices[v].position, root);
            if (d >= nearest)
            {
                continue;
            }
            const SkinWeights& w = skin.weights[v];
            float own = torso || about > 0.0f ? 1.0f : 0.0f;
            for (size_t k = 0; k < 4; ++k)
            {
                own += w.bone[k] == static_cast<uint8_t>(bone) ? w.weight[k] : 0.0f;
            }
            if (own >= 0.5f)
            {
                nearest = d;
                found = w;
            }
        }
        if (torso || nearest > 1.0e6f)
        {
            return found;
        }
        // Of all its own skin close round there, not one point of it
        std::array<float, 256> share{};
        for (size_t v = 0; v < fleshCount; ++v)
        {
            const float d = glm::distance(skin.mesh.vertices[v].position, root);
            if (d > nearest * 1.5f + fine * 2.0f + about)
            {
                continue;
            }
            const SkinWeights& w = skin.weights[v];
            float own = about > 0.0f ? 1.0f : 0.0f;
            for (size_t k = 0; k < 4; ++k)
            {
                own += w.bone[k] == static_cast<uint8_t>(bone) ? w.weight[k] : 0.0f;
            }
            for (size_t k = 0; k < 4 && own >= 0.5f; ++k)
            {
                share[w.bone[k]] += w.weight[k] / (d + fine);
            }
        }
        float total = 0.0f;
        for (size_t k = 0; k < 4; ++k)
        {
            const size_t most = static_cast<size_t>(std::max_element(share.begin(), share.end()) - share.begin());
            found.bone[k] = static_cast<uint8_t>(most);
            found.weight[k] = share[most];
            total += share[most];
            share[most] = 0.0f;
        }
        for (float& w : found.weight)
        {
            w /= std::max(total, 1e-6f);
        }
        return found;
    };
    for (Attached& piece : attached)
    {
        const size_t first = skin.mesh.vertices.size();
        std::vector<std::pair<glm::vec3, SkinWeights>> rooted;
        const BoneKind held = skin.bones[static_cast<size_t>(piece.bone)].kind;
        const bool trunk = held == BoneKind::Pelvis || held == BoneKind::Spine || held == BoneKind::Chest || held == BoneKind::Neck;
        for (const glm::vec3& root : piece.roots)
        {
            if (std::none_of(rooted.begin(), rooted.end(), [&](const auto& known) { return known.first == root; }))
            {
                rooted.emplace_back(root, weightsAt(root, piece.bone, trunk, piece.about));
            }
        }
        const glm::vec3 base = palette[static_cast<size_t>(piece.zone)];
        const float wet = wetness[static_cast<size_t>(piece.zone)];
        size_t each = 0;
        for (MeshVertex& vertex : piece.mesh.vertices)
        {
            const glm::vec3 colour = piece.zone == Zone::Skin ? glm::mix(a.underside, skinColour, glm::smoothstep(-0.4f, 0.5f, vertex.normal.y)) : base;
            float stain = 1.0f;
            if (piece.zone == Zone::Teeth && each < piece.roots.size())
            {
                stain = glm::mix(0.4f, 1.0f, glm::smoothstep(0.0f, hd * 0.13f, glm::distance(vertex.position, piece.roots[each])));
            }
            ++each;
            glm::vec3 painted = colour * glm::vec3(stain, stain * stain, stain * stain);
            float covered = piece.zone == Zone::Skin ? 1.0f : 0.0f;
            if (piece.zone == Zone::Membrane || piece.zone == Zone::Plate || piece.zone == Zone::Claw)
            {
                // Out of its skin, and more its own the further out: skin over ribs, or horn with its growth in rings
                const float out = vertex.uv.y;
                const glm::vec3 hide = glm::mix(skinColour, a.markings, Marking(a, vertex.position, vertex.normal, 0.14f * a.patternScale * std::max(scale, 0.35f)));
                if (piece.zone == Zone::Membrane)
                {
                    painted = glm::mix(hide, base, 0.85f * glm::smoothstep(0.12f, 0.8f, out)) * (0.55f + 0.45f * vertex.uv.x) * glm::mix(1.0f, 0.6f, glm::smoothstep(0.82f, 1.0f, out));
                    covered = 1.0f;
                }
                else
                {
                    const float ring = std::pow(0.5f + 0.5f * std::sin(out * 46.0f), 3.0f);
                    painted = glm::mix(hide * 0.8f, base, glm::smoothstep(0.02f, 0.4f, out)) * (1.0f - 0.3f * ring * (1.0f - out)) * glm::mix(1.0f, 1.35f, glm::smoothstep(0.6f, 1.0f, out));
                    covered = piece.zone == Zone::Plate ? glm::mix(1.0f, 0.65f, out) : glm::mix(0.8f, 0.3f, out);
                }
            }
            vertex.color = PackColour(painted, wet);
            vertex.uv = {covered, 0.0f};
        }
        skin.mesh.Append(piece.mesh, identity);
        for (size_t v = first; v < skin.mesh.vertices.size(); ++v)
        {
            SkinWeights weights;
            weights.bone = {static_cast<uint8_t>(piece.bone), 0, 0, 0};
            weights.weight = {1.0f, 0.0f, 0.0f, 0.0f};
            if (!rooted.empty())
            {
                const glm::vec3& root = piece.roots[piece.roots.size() == 1 ? 0 : std::min(v - first, piece.roots.size() - 1)];
                weights = std::find_if(rooted.begin(), rooted.end(), [&](const auto& known) { return known.first == root; })->second;
            }
            skin.weights.push_back(weights);
        }
    }

    return skin;
}

void SkinVertices(const CreatureSkin& skin, const std::vector<glm::mat4>& skinning, std::vector<MeshVertex>& out,
                  AABB& bounds)
{
    SkinMesh(skin.mesh, skin.weights, skinning, out, bounds);
}

void SkinRange(const MeshData& mesh, const std::vector<SkinWeights>& skinWeights, const std::vector<glm::mat4>& skinning, const glm::vec3& origin,
               size_t first, size_t count, MeshVertex* out, AABB& box)
{
    glm::vec3 lo(std::numeric_limits<float>::max());
    glm::vec3 hi(-std::numeric_limits<float>::max());
    for (size_t v = first; v < first + count; ++v)
    {
        const MeshVertex& source = mesh.vertices[v];
        const SkinWeights& weights = skinWeights[v];
        // Its three rows are all it takes
        const glm::mat4& own = skinning[weights.bone[0]];
        const float by = weights.weight[0];
        glm::vec3 x = glm::vec3(own[0]) * by;
        glm::vec3 y = glm::vec3(own[1]) * by;
        glm::vec3 z = glm::vec3(own[2]) * by;
        glm::vec3 w = glm::vec3(own[3]) * by;
        for (size_t k = 1; k < 4; ++k)
        {
            if (const float more = weights.weight[k]; more > 0.0f)
            {
                const glm::mat4& other = skinning[weights.bone[k]];
                x += glm::vec3(other[0]) * more;
                y += glm::vec3(other[1]) * more;
                z += glm::vec3(other[2]) * more;
                w += glm::vec3(other[3]) * more;
            }
        }
        MeshVertex& vertex = out[v];
        const glm::vec3& p = source.position;
        const glm::vec3& n = source.normal;
        vertex.position = x * p.x + y * p.y + z * p.z + w - origin;
        const glm::vec3 normal = x * n.x + y * n.y + z * n.z;
        const float length = glm::length(normal);
        vertex.normal = length > 1e-8f ? normal / length : n;
        vertex.uv = source.uv;
        vertex.color = source.color;
        lo = glm::min(lo, vertex.position);
        hi = glm::max(hi, vertex.position);
    }
    box = {lo, hi};
}

void SkinMesh(const MeshData& mesh, const std::vector<SkinWeights>& skinWeights, const std::vector<glm::mat4>& skinning,
              std::vector<MeshVertex>& out, AABB& bounds)
{
    const size_t count = mesh.vertices.size();
    out.resize(count);
    // A piece at a time, on several threads
    constexpr size_t kAtOnce = 1024;
    const size_t jobs = (count + kAtOnce - 1) / kAtOnce;
    std::vector<AABB> boxes(jobs);
    const auto skin = [&](int job)
    {
        const size_t first = static_cast<size_t>(job) * kAtOnce;
        SkinRange(mesh, skinWeights, skinning, glm::vec3(0.0f), first, std::min(kAtOnce, count - first), out.data(), boxes[static_cast<size_t>(job)]);
    };
    if (jobs > 1)
    {
        Workers::Get().Run(static_cast<int>(jobs), skin);
    }
    else if (jobs == 1)
    {
        skin(0);
    }
    bounds = AABB{};
    for (const AABB& box : boxes)
    {
        bounds.Expand(box);
    }
}

float SkinMarkingAt(const CreatureAnatomy& anatomy, const glm::vec3& p, const glm::vec3& n, float unit)
{
    return Marking(anatomy, p, n, unit);
}

Material SkinMaterial(const CreatureAnatomy& anatomy, float metres, const char* hide)
{
    const char* set = "skin_hide";
    if (anatomy.person)
    {
        Material bare = Material::Diffuse(glm::vec3(1.0f), std::clamp(0.5f + anatomy.roughness * 0.6f, 0.7f, 0.95f));
        bare.weathering = 0.0f;
        bare.surfaceOnRest = true;
        return Surfaces::Apply(bare, "skin_person", metres);
    }
    switch (anatomy.family)
    {
    case ColourFamily::Ember:
    case ColourFamily::BoneRust:
    case ColourFamily::Amber:
    case ColourFamily::Obsidian:
        set = "skin_shell";
        break;
    case ColourFamily::Violet:
    case ColourFamily::Sand:
    case ColourFamily::Iridescent:
    case ColourFamily::Jungle:
        set = "skin_scales";
        break;
    case ColourFamily::Abyss:
    case ColourFamily::Moss:
    case ColourFamily::Toxic:
        set = "skin_beads";
        break;
    case ColourFamily::Blood:
    case ColourFamily::Flesh:
        set = "skin_sinew";
        break;
    default:
        break;
    }
    // Now and then its own kind of skin, whatever its colours
    constexpr std::array<const char*, 4> kAny{"skin_hide", "skin_scales", "skin_beads", "skin_shell"};
    const uint32_t draw = (anatomy.seed * 2654435761u) >> 16;
    if (draw % 4u == 0u)
    {
        set = kAny[(draw >> 4) % kAny.size()];
    }
    Material material = Material::Diffuse(glm::vec3(1.0f), std::clamp(0.55f + anatomy.roughness * 0.7f, 0.78f, 1.0f));
    material.weathering = 0.0f;
    material.surfaceOnRest = true;
    return Surfaces::Apply(material, hide != nullptr ? hide : set, metres);
}

uint32_t SkinColour(const glm::vec3& colour, float wet)
{
    return PackColour(colour, wet);
}

uint32_t LidColour(const CreatureAnatomy& anatomy, float back, float round)
{
    // Its own skin, raw and wet at the edge, dark in its folds and down in the socket
    const glm::vec3 skin = glm::mix(anatomy.underside, anatomy.skin, 0.4f + 0.6f * glm::smoothstep(0.1f, 0.5f, back)) * (round < 0.5f ? 1.0f : 0.88f);
    const float fold = 0.5f + 0.5f * std::sin(back * 19.0f + 0.6f * std::sin(round * glm::two_pi<float>() * 3.0f));
    const glm::vec3 creased = skin * (0.62f + 0.38f * fold) * glm::mix(1.0f, 0.55f, glm::smoothstep(0.55f, 1.0f, back));
    const float raw = 1.0f - glm::smoothstep(0.06f, 0.26f, back);
    return PackColour(glm::mix(creased, skin * glm::vec3(0.42f, 0.24f, 0.24f) + glm::vec3(0.03f, 0.008f, 0.008f), raw), glm::mix(0.9f, 0.35f, raw));
}

} // namespace pred
