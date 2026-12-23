#include "Game/Creature/CreatureSkin.h"

#include "Game/World/Surfaces.h"

#include "Engine/Animation/IK.h"
#include "Engine/Core/ParallelFor.h"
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

// The sculpture

struct Shape
{
    bool cone = true;
    glm::vec3 a{0.0f};
    glm::vec3 b{0.0f};
    float ra = 0.0f;
    float rb = 0.0f;
    glm::vec3 centre{0.0f};
    glm::vec3 radii{0.1f};
    glm::mat3 toLocal{1.0f};
    float blend = 0.02f; // how far it blends into what is already there
    int bone = 0;
    Zone zone = Zone::Skin;
    bool cut = false; // carved out rather than added
    glm::vec3 lo{0.0f};
    glm::vec3 hi{0.0f};

    float Distance(const glm::vec3& p) const
    {
        return cone ? RoundCone(p, a, b, ra, rb) : Ellipsoid(toLocal * (p - centre), radii);
    }
};

class Sculpture
{
public:
    std::vector<Shape> shapes;

    void Finish(float cell)
    {
        glm::vec3 lo(std::numeric_limits<float>::max());
        glm::vec3 hi(-std::numeric_limits<float>::max());
        for (Shape& shape : shapes)
        {
            glm::vec3 slo;
            glm::vec3 shi;
            if (shape.cone)
            {
                slo = glm::min(shape.a - glm::vec3(shape.ra), shape.b - glm::vec3(shape.rb));
                shi = glm::max(shape.a + glm::vec3(shape.ra), shape.b + glm::vec3(shape.rb));
            }
            else
            {
                const float r = std::max({shape.radii.x, shape.radii.y, shape.radii.z});
                slo = shape.centre - glm::vec3(r);
                shi = shape.centre + glm::vec3(r);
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
        for (size_t i = 0; i < shapes.size(); ++i)
        {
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

    // Of the parts on one bone alone
    float DistanceOf(int bone, const glm::vec3& p) const
    {
        float d = 1.0e6f;
        for (const Shape& shape : shapes)
        {
            if (!shape.cut && shape.bone == bone)
            {
                const float here = shape.Distance(p);
                d = d > 1.0e5f ? here : SmoothUnion(d, here, shape.blend);
            }
        }
        for (const Shape& shape : shapes)
        {
            if (shape.cut && d < 1.0e5f)
            {
                d = SmoothCut(d, shape.Distance(p), shape.blend);
            }
        }
        return d;
    }

    float Distance(const glm::vec3& p) const
    {
        const std::vector<uint16_t>* near = Near(p);
        if (near == nullptr || near->empty())
        {
            return m_far;
        }
        float d = m_far;
        bool any = false;
        for (const uint16_t index : *near)
        {
            const Shape& shape = shapes[index];
            if (shape.cut || p.x < shape.lo.x || p.y < shape.lo.y || p.z < shape.lo.z || p.x > shape.hi.x ||
                p.y > shape.hi.y || p.z > shape.hi.z)
            {
                continue;
            }
            const float here = shape.Distance(p);
            d = any ? SmoothUnion(d, here, shape.blend) : here;
            any = true;
        }
        for (const uint16_t index : *near)
        {
            const Shape& shape = shapes[index];
            if (shape.cut)
            {
                d = SmoothCut(d, shape.Distance(p), shape.blend);
            }
        }
        return d;
    }

    glm::vec3 Gradient(const glm::vec3& p, float step) const
    {
        // Four samples on a tetrahedron
        const glm::vec3 k0{1.0f, -1.0f, -1.0f};
        const glm::vec3 k1{-1.0f, -1.0f, 1.0f};
        const glm::vec3 k2{-1.0f, 1.0f, -1.0f};
        const glm::vec3 k3{1.0f, 1.0f, 1.0f};
        const glm::vec3 g = k0 * Distance(p + k0 * step) + k1 * Distance(p + k1 * step) +
                            k2 * Distance(p + k2 * step) + k3 * Distance(p + k3 * step);
        const float length = glm::length(g);
        return length > 1e-8f ? g / length : glm::vec3(0.0f, 1.0f, 0.0f);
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
MeshData CurvedTooth(const glm::vec3& root, const glm::vec3& tip, const glm::vec3& hook, float radius, float flat)
{
    constexpr int kSides = 10;
    constexpr int kRings = 7;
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
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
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
    const glm::vec3 rumpEnd = pose.rump + back * (a.length * (crawler ? 0.1f : 0.14f));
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
    const float snout = a.snout;
    const glm::vec3 headBack = pose.head + glm::vec3(0.0f, -hd * 0.12f, hl * 0.28f);
    const glm::vec3 neckMid = (pose.neckBase + headBack) * 0.5f + glm::vec3(0.0f, a.neckLength * 0.05f, 0.0f);
    const float neckRoot = std::max(a.neckThickness * 0.55f, hw * 0.32f);
    const float neckTop = std::max(a.neckThickness * 0.42f, hw * 0.27f);
    const int neckLow = addBone(BoneKind::Neck, skin.chest, pose.neckBase, neckMid, up, neckRoot);
    const int neckHigh = addBone(BoneKind::Neck, neckLow, neckMid, headBack, up, neckTop);
    skin.neck = {neckLow, neckHigh};
    const glm::vec3 headFront = pose.head + glm::vec3(0.0f, -hd * 0.1f, -hl * 0.5f * std::max(snout, 0.8f));
    skin.head = addBone(BoneKind::Head, neckHigh, headBack, headFront, up, std::max(hw, hd) * 0.5f);
    // The face, measured from the middle of the head
    const float faceLength = hl * 0.55f * snout;
    const float faceTipZ = -faceLength;
    const float mouthCornerZ = hl * 0.02f;
    const float gumLine = -hd * 0.3f;
    const float jawGap = hd * 0.015f;
    const glm::vec3 hinge = pose.head + glm::vec3(0.0f, gumLine + hd * 0.02f, hl * 0.1f);
    const float jawLength = hinge.z - (pose.head.z + faceTipZ + hl * 0.04f);
    // A maw hangs a little open
    const float restGape = glm::radians(a.headShape == HeadShape::Maw ? 8.0f : 4.0f);
    skin.restGape = restGape;
    const glm::mat4 jawTurn = glm::translate(identity, hinge) *
                              glm::mat4_cast(glm::angleAxis(-restGape, glm::vec3(1.0f, 0.0f, 0.0f))) *
                              glm::translate(identity, -hinge);
    const auto onJaw = [&](const glm::vec3& p) { return glm::vec3(jawTurn * glm::vec4(p, 1.0f)); };
    const glm::vec3 chin = onJaw(hinge + glm::vec3(0.0f, -hd * 0.1f, -jawLength));
    skin.jaw = addBone(BoneKind::Jaw, skin.head, hinge, chin, up, hw * 0.25f);
    // A face that splits open (HeadShape::Petals)
    const bool petalled = a.headShape == HeadShape::Petals;
    const int petalCount = 2;
    const float petalRoot = std::max(hw * 0.3f, hd * 0.28f);
    // Level with the middle of the face
    const glm::vec3 petalBack = pose.head + glm::vec3(0.0f, gumLine * 0.15f, mouthCornerZ + hl * 0.06f);
    const glm::vec3 petalFront = pose.head + glm::vec3(0.0f, gumLine * 0.15f, faceTipZ);
    const auto petalWay = [&](int i)
    {
        // One straight down
        return glm::vec3(i == 0 ? -1.0f : 1.0f, 0.0f, 0.0f);
    };
    if (petalled)
    {
        skin.petalAxisBack = petalBack;
        skin.petalAxisFront = petalFront;
        for (int i = 0; i < petalCount; ++i)
        {
            const glm::vec3 way = petalWay(i);
            skin.petals.push_back(addBone(BoneKind::Jaw, skin.head, petalBack + way * (petalRoot * 0.8f), petalFront + way * (petalRoot * 0.2f), way,
                                          petalRoot * 0.4f));
        }
    }

    struct JawRod
    {
        float out = 0.0f;
        float radius = 0.0f;
    };
    // Narrower than it is deep, a muzzle and not a bill
    const auto upperRod = [&](float t) { return JawRod{hw * (0.045f + 0.085f * t), hd * (0.1f + 0.1f * t)}; };
    const auto lowerRod = [&](float t) { return JawRod{hw * (0.065f * t), hd * (0.062f + 0.075f * t)}; };
    const auto alongFace = [&](float t) { return faceTipZ + (mouthCornerZ - faceTipZ) * t; };
    const float lowerGum = gumLine - jawGap;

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
        const int parent = pair.arm || pair.along < 0.34f ? skin.chest : (pair.along > 0.66f ? skin.pelvis : midSpine);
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
    const auto cone = [&](const glm::vec3& from, const glm::vec3& to, float r0, float r1, int bone, float blend,
                          Zone zone = Zone::Skin)
    {
        Shape shape;
        shape.cone = true;
        shape.a = from;
        shape.b = to;
        shape.ra = r0;
        shape.rb = r1;
        shape.bone = bone;
        shape.blend = blend;
        shape.zone = zone;
        sculpture.shapes.push_back(shape);
    };
    const auto blob = [&](const glm::vec3& centre, const glm::vec3& radii, const glm::quat& turn, int bone, float blend,
                          Zone zone = Zone::Skin, bool cut = false)
    {
        Shape shape;
        shape.cone = false;
        shape.centre = centre;
        shape.radii = glm::max(radii, glm::vec3(1e-3f));
        shape.toLocal = glm::transpose(glm::mat3_cast(turn));
        shape.bone = bone;
        shape.blend = blend;
        shape.zone = zone;
        shape.cut = cut;
        sculpture.shapes.push_back(shape);
    };
    const glm::quat noTurn(1.0f, 0.0f, 0.0f, 0.0f);

    // The torso: a row of ellipsoids along the spine
    std::vector<ProfileKey> keys;
    if (crawler)
    {
        keys = {{0.0f, 0.3f, 0.35f, 0.35f},  {0.06f, 0.55f, 0.66f, 0.66f}, {0.15f, 0.66f, 0.8f, 0.86f},
                {0.28f, 0.5f, 0.72f, 0.6f},  {0.4f, 0.4f, 0.66f, 0.44f},   {0.55f, 0.56f, 0.82f, 0.86f},
                {0.72f, 0.64f, 0.9f, 1.0f},  {0.86f, 0.8f, 0.88f, 0.86f},  {0.94f, 0.9f, 0.78f, 0.62f},
                {1.0f, 0.55f, 0.5f, 0.42f}};
    }
    else
    {
        const float rear = 1.0f - a.taper;
        // Deep in the chest and drawn up at the belly, the leaner the more
        const float tuck = a.belly > 0.0f ? 0.0f : a.build == BodyBuild::Heavy ? 0.35f : 1.0f;
        keys = {{0.0f, 0.35f * rear, 0.35f, 0.35f}, {0.08f, 0.8f * rear, 0.78f, 0.74f},
                {0.3f, (0.92f - 0.16f * tuck) * rear + 0.08f, 0.88f, 0.9f - 0.28f * tuck}, {0.5f, 0.94f - 0.06f * tuck, 0.93f, 0.95f - 0.12f * tuck},
                {0.72f, 1.0f, 0.98f, 1.0f + 0.08f * tuck}, {0.93f, 0.93f, 0.92f, 0.9f}, {1.0f, 0.5f, 0.48f, 0.45f}};
    }
    const float torsoBlend = 0.05f * scale;
    const int torsoCount = std::max(9, static_cast<int>(a.length / (0.07f * scale)));
    for (int i = 0; i < torsoCount; ++i)
    {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(torsoCount);
        const glm::vec3 size = Profile(keys, t);
        const glm::vec3 here = spineAt(t);
        const glm::vec3 ahead = spineAt(std::min(t + 0.02f, 1.0f)) - spineAt(std::max(t - 0.02f, 0.0f));
        const glm::quat turn = TurnBetween(glm::vec3(0.0f, 0.0f, -1.0f), glm::normalize(ahead));
        const float over = halfDepth * size.y;
        const float under = halfDepth * size.z;
        const float spacing = glm::length(shoulderEnd - rumpEnd) / static_cast<float>(torsoCount);
        blob(here + turn * glm::vec3(0.0f, (over - under) * 0.5f, 0.0f),
             {halfWidth * size.x, (over + under) * 0.5f, spacing * 1.25f}, turn, spineBoneAt(t), torsoBlend);
    }
    // Where the surface of the torso is at a point along it
    const auto onTorso = [&](float t, float angle, float outwards)
    {
        const glm::vec3 size = Profile(keys, t);
        const glm::vec3 ahead = glm::normalize(spineAt(std::min(t + 0.02f, 1.0f)) - spineAt(std::max(t - 0.02f, 0.0f)));
        const glm::quat turn = TurnBetween(glm::vec3(0.0f, 0.0f, -1.0f), ahead);
        const float vertical = std::cos(angle);
        const glm::vec3 local{std::sin(angle) * halfWidth * size.x,
                              vertical * halfDepth * (vertical > 0.0f ? size.y : size.z), 0.0f};
        return spineAt(t) + turn * (local * outwards);
    };

    // The spine showing down the back, a knob for every vertebra
    const float ribs = std::max(a.ribs, a.build == BodyBuild::Heavy ? 0.1f : 0.35f);
    const float vertebra = skin.cell * (1.2f + 1.3f * ribs) * std::sqrt(scale);
    const int vertebrae = std::max(8, static_cast<int>(glm::length(shoulderEnd - rumpEnd) / (vertebra * 2.4f)));
    for (int i = 0; i < vertebrae; ++i)
    {
        const float t = 0.04f + 0.92f * (static_cast<float>(i) + 0.5f) / static_cast<float>(vertebrae);
        blob(onTorso(t, 0.0f, 0.97f), glm::vec3(vertebra * 0.8f, vertebra, vertebra * 0.7f), noTurn, spineBoneAt(t),
             vertebra * 0.9f, Zone::Skin);
    }
    // Ribs standing out of the chest
    const int ribCount = crawler ? 7 : 4 + static_cast<int>(ribs * 5.0f);
    const float ribFrom = crawler ? 0.5f : 0.4f;
    const float ribTo = crawler ? 0.88f : 0.88f;
    const float ribRadius = skin.cell * (1.0f + 1.1f * ribs) * std::sqrt(scale);
    if (ribs > 0.15f)
    {
        for (int r = 0; r < ribCount; ++r)
        {
            const float t = ribFrom + (ribTo - ribFrom) * (static_cast<float>(r) + 0.5f) / static_cast<float>(ribCount);
            for (const float side : {-1.0f, 1.0f})
            {
                glm::vec3 previous{0.0f};
                constexpr int kPieces = 4;
                for (int k = 0; k <= kPieces; ++k)
                {
                    const float angle = side * glm::radians(20.0f + 125.0f * static_cast<float>(k) / static_cast<float>(kPieces));
                    // Sloping back towards the pelvis as they come round
                    const float slope = -0.05f * static_cast<float>(k) / static_cast<float>(kPieces);
                    const glm::vec3 point = onTorso(std::max(t + slope, 0.0f), angle, 0.99f);
                    if (k > 0)
                    {
                        cone(previous, point, ribRadius, ribRadius, skin.chest, ribRadius * 1.2f);
                    }
                    previous = point;
                }
            }
        }
    }
    // Shoulder blades standing up either side of the spine, and hip bones
    for (const float side : {-1.0f, 1.0f})
    {
        const float bony = crawler ? 1.0f : 0.5f + 0.5f * ribs;
        const glm::vec3 blade = onTorso(crawler ? 0.84f : 0.8f, side * 0.75f, 0.92f);
        blob(blade, glm::vec3(0.075f * (crawler ? 1.0f : a.width / 0.5f), (0.015f + 0.012f * ribs) * bony, 0.09f * (crawler ? 1.0f : a.length / 1.3f)) * scale,
             glm::angleAxis(side * 0.6f, glm::vec3(0.0f, 0.0f, 1.0f)), skin.chest, 0.035f * scale);
        const glm::vec3 hipBone = onTorso(0.14f, side * 1.1f, 0.95f);
        blob(hipBone, glm::vec3(0.03f, 0.05f, 0.06f) * scale * (0.6f + 0.4f * bony), noTurn, skin.pelvis, 0.03f * scale);
    }
    // The muscle over its chest and down its flanks
    if (!crawler)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            blob(onTorso(0.84f, side * 2.35f, 0.9f), glm::vec3(halfWidth * 0.42f, halfDepth * 0.3f, a.length * 0.11f), noTurn, skin.chest, 0.03f * scale);
            cone(onTorso(0.36f, side * 1.0f, 0.9f), onTorso(0.78f, side * 1.45f, 0.93f), halfDepth * 0.1f, halfDepth * 0.2f, midSpine, 0.03f * scale);
        }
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
    // Plates of bone grown in the skin of the back, rows of them, each keeled and laid over the next
    const int plateRows = a.plates > 0 ? a.plates * 2 + 2 : 0;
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

    cone(pose.neckBase, neckMid, neckRoot, (neckRoot + neckTop) * 0.5f, neckLow, 0.05f * scale);
    cone(neckMid, headBack, (neckRoot + neckTop) * 0.5f, neckTop, neckHigh, 0.03f * scale);
    // Its tendons, from behind the jaw down to the breastbone, its windpipe between them, and the nape
    {
        const float cord = std::max(neckTop * 0.17f, skin.cell * 1.1f);
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 behindJaw = headBack + glm::vec3(side * neckTop * 0.85f, -neckTop * 0.2f, -neckTop * 0.3f);
            const glm::vec3 halfway = neckMid + glm::vec3(side * neckTop * 0.8f, -neckTop * 0.62f, 0.0f);
            const glm::vec3 collar = pose.neckBase + glm::vec3(side * neckRoot * 0.4f, -neckRoot * 0.92f, 0.0f);
            cone(behindJaw, halfway, cord, cord * 1.1f, neckHigh, cord * 1.2f);
            cone(halfway, collar, cord * 1.1f, cord * 1.4f, neckLow, cord * 1.2f);
            cone(headBack + glm::vec3(side * neckTop * 0.4f, neckTop * 0.75f, 0.0f), pose.neckBase + glm::vec3(side * neckRoot * 0.5f, neckRoot * 0.75f, neckRoot * 0.4f), cord,
                 cord * 1.8f, neckLow, cord * 1.6f);
        }
        const glm::vec3 throatTop = headBack + glm::vec3(0.0f, -neckTop * 0.82f, -neckTop * 0.2f);
        const glm::vec3 throatMid = neckMid + glm::vec3(0.0f, -(neckRoot + neckTop) * 0.46f, 0.0f);
        cone(throatTop, throatMid, neckTop * 0.24f, neckTop * 0.26f, neckHigh, cord);
        cone(throatMid, pose.neckBase + glm::vec3(0.0f, -neckRoot * 0.85f, 0.0f), neckTop * 0.26f, neckTop * 0.3f, neckLow, cord);
    }

    const float domed = std::clamp(a.cranium, 0.85f, 1.05f);
    // Long and low, but for a person's skull
    const bool person = a.headShape == HeadShape::Skull;
    const glm::vec3 craniumRadii{hw * (person ? 0.4f : 0.36f) * domed, hd * (person ? 0.45f : 0.35f) * domed, hl * 0.46f * domed};
    const glm::vec3 craniumCentre = pose.head + glm::vec3(0.0f, hd * (person ? 0.16f : 0.12f), hl * 0.12f + hl * 0.1f * (domed - 1.0f));
    // Joined with a small blend
    const float skullBlend = 0.014f * std::sqrt(scale);
    blob(craniumCentre, craniumRadii, noTurn, skin.head, skullBlend, Zone::Skin);
    for (const float side : {-1.0f, 1.0f})
    {
        if (petalled)
        {
            break; // Its snout is its petals, below
        }
        const JawRod rear = upperRod(1.0f);
        const JawRod tip = upperRod(0.0f);
        cone(pose.head + glm::vec3(side * rear.out, gumLine + rear.radius, mouthCornerZ),
             pose.head + glm::vec3(side * tip.out, gumLine + tip.radius, faceTipZ + tip.radius), rear.radius, tip.radius, skin.head,
             skullBlend, Zone::Skin);
    }
    // The bridge of the face, from the brow down to the tip
    if (!petalled)
    {
        cone(pose.head + glm::vec3(0.0f, hd * 0.14f, -hl * 0.14f),
             pose.head + glm::vec3(0.0f, gumLine + upperRod(0.0f).radius * 1.6f, faceTipZ + upperRod(0.0f).radius * 1.4f),
             hw * 0.17f, upperRod(0.0f).radius * 0.8f, skin.head, skullBlend * 1.2f, Zone::Skin);
    }
    const auto cut = [&](const glm::vec3& centre, const glm::vec3& radii)
    { blob(centre, radii, noTurn, skin.head, fine * 1.2f, Zone::Skin, true); };
    // Cheekbones
    for (const float side : {-1.0f, 1.0f})
    {
        const JawRod mid = upperRod(0.7f);
        cone(pose.head + glm::vec3(side * (mid.out + mid.radius * 0.9f), gumLine + mid.radius * 2.1f, alongFace(0.62f)),
             pose.head + glm::vec3(side * hw * 0.34f, gumLine + hd * 0.2f, hinge.z - pose.head.z - hl * 0.04f), hw * 0.045f, hw * 0.06f,
             skin.head, fine * 1.2f, Zone::Skin);
        // The cheek sunk in under it, in front of the hinge
        cut(pose.head + glm::vec3(side * hw * 0.37f, gumLine + hd * 0.1f, (mouthCornerZ + hinge.z - pose.head.z) * 0.5f),
            {hw * 0.08f, hd * 0.08f, hl * 0.11f});
    }
    // A low crest down the middle of the skull from the brow back
    cone(craniumCentre + glm::vec3(0.0f, craniumRadii.y * 0.9f, -craniumRadii.z * 0.35f),
         craniumCentre + glm::vec3(0.0f, craniumRadii.y * 0.72f, craniumRadii.z * 0.85f), hw * 0.035f, hw * 0.05f, skin.head,
         fine * 1.5f, Zone::Skin);
    if (!petalled)
    {
        // The lower jaw
        for (const float side : {-1.0f, 1.0f})
        {
            const JawRod rear = lowerRod(1.0f);
            const JawRod tip = lowerRod(0.0f);
            cone(onJaw(pose.head + glm::vec3(side * rear.out, lowerGum - rear.radius, hinge.z - pose.head.z - hl * 0.02f)),
                 onJaw(pose.head + glm::vec3(side * tip.out, lowerGum - tip.radius, faceTipZ + hl * 0.04f + tip.radius)), rear.radius,
                 tip.radius, skin.jaw, skullBlend, Zone::Skin);
            blob(onJaw(hinge + glm::vec3(side * (rear.out + rear.radius * 0.6f), -hd * 0.08f, -hl * 0.06f)),
                 {hw * 0.05f, hd * 0.07f, hl * 0.08f}, noTurn, skin.jaw, fine * 2.0f);
            // Its corner, up to the joint beside the skull
            cone(onJaw(pose.head + glm::vec3(side * (rear.out + rear.radius * 0.35f), lowerGum - rear.radius * 0.95f, hinge.z - pose.head.z - hl * 0.01f)),
                 hinge + glm::vec3(side * hw * 0.22f, hd * 0.1f, hl * 0.06f), rear.radius * 0.95f, hd * 0.11f, skin.jaw, skullBlend, Zone::Skin);
            // The cheek hung over it
            cone(hinge + glm::vec3(side * hw * 0.25f, hd * 0.2f, -hl * 0.03f), hinge + glm::vec3(side * hw * 0.17f, -hd * 0.1f, hl * 0.06f), hd * 0.12f,
                 hd * 0.1f, skin.head, skullBlend * 1.2f, Zone::Skin);
        }
        // The inside of the mouth
        blob(pose.head + glm::vec3(0.0f, gumLine + hd * 0.055f, alongFace(0.58f)),
             {upperRod(0.5f).out + upperRod(0.5f).radius * 0.4f, hd * 0.085f, (mouthCornerZ - faceTipZ) * 0.42f}, noTurn, skin.head, fine * 0.8f, Zone::Gums, true);
        blob(onJaw(pose.head + glm::vec3(0.0f, lowerGum, alongFace(0.6f) + hl * 0.03f)),
             {std::max(lowerRod(0.5f).out + lowerRod(0.5f).radius * 0.3f, fine * 1.2f), hd * 0.045f, (mouthCornerZ - faceTipZ) * 0.35f}, noTurn, skin.jaw, fine * 0.8f,
             Zone::Gums, true);
        // Its throat, going down behind
        blob(pose.head + glm::vec3(0.0f, gumLine + hd * 0.015f, mouthCornerZ - hl * 0.015f), {hw * 0.1f, hd * 0.085f, hl * 0.13f}, noTurn, skin.head, fine * 0.8f, Zone::Hollow,
             true);
        // The line of the mouth along each side, from the corner forward
        for (const float side : {-1.0f, 1.0f})
        {
            const JawRod mid = upperRod(0.55f);
            blob(pose.head + glm::vec3(side * (mid.out + mid.radius * 0.8f), (gumLine + lowerGum) * 0.5f, alongFace(0.55f)),
                 {mid.radius * 0.7f, std::max(hd * 0.012f, fine * 0.45f), (mouthCornerZ - faceTipZ) * 0.5f}, noTurn, skin.head,
                 fine * 0.5f, Zone::Hollow, true);
        }
        // Gums: a ridge of wet flesh along the edge of each jaw
        for (const float side : {-1.0f, 1.0f})
        {
            const auto upperEdge = [&](float t)
            {
                const JawRod rod = upperRod(t);
                return pose.head + glm::vec3(side * (rod.out + rod.radius * 0.22f), gumLine + rod.radius * 0.13f, alongFace(t));
            };
            const auto lowerEdge = [&](float t)
            {
                const JawRod rod = lowerRod(t);
                return onJaw(pose.head + glm::vec3(side * (rod.out + rod.radius * 0.2f), lowerGum - rod.radius * 0.1f, alongFace(t) + hl * 0.03f));
            };
            // Stopping short of the tip
            cone(upperEdge(0.95f), upperEdge(0.22f), std::max(upperRod(0.95f).radius * 0.22f, fine * 0.8f),
                 std::max(upperRod(0.22f).radius * 0.22f, fine * 0.7f), skin.head, fine * 0.6f, Zone::Gums);
            cone(lowerEdge(0.95f), lowerEdge(0.25f), std::max(lowerRod(0.95f).radius * 0.25f, fine * 0.8f),
                 std::max(lowerRod(0.25f).radius * 0.25f, fine * 0.7f), skin.jaw, fine * 0.6f, Zone::Gums);
        }
    }
    else
    {
        // The petals
        const glm::vec3 snoutAxis = glm::normalize(petalFront - petalBack);
        const float snoutLength = glm::distance(petalBack, petalFront);
        const float spread = glm::pi<float>() / static_cast<float>(petalCount);
        const auto petalTurn = [&](const glm::vec3& way)
        {
            const glm::vec3 out = glm::normalize(way - snoutAxis * glm::dot(way, snoutAxis));
            const glm::vec3 across = glm::normalize(glm::cross(out, snoutAxis));
            return glm::quat_cast(glm::mat3(across, out, snoutAxis));
        };
        (void)spread;
        for (int i = 0; i < petalCount; ++i)
        {
            const glm::vec3 way = petalWay(i);
            const glm::quat turn = petalTurn(way);
            const int bone = skin.petals[static_cast<size_t>(i)];
            // A mandible
            blob(glm::mix(petalBack, petalFront, 0.3f) + way * (petalRoot * 0.6f), {petalRoot * 0.5f, petalRoot * 0.3f, snoutLength * 0.42f}, turn, bone, skullBlend);
            blob(glm::mix(petalBack, petalFront, 0.68f) + way * (petalRoot * 0.42f), {petalRoot * 0.34f, petalRoot * 0.22f, snoutLength * 0.3f}, turn, bone,
                 skullBlend * 0.8f);
            const glm::vec3 hookUp{0.0f, (i == 0 ? 1.0f : -1.0f) * petalRoot * 0.07f, 0.0f};
            cone(glm::mix(petalBack, petalFront, 0.84f) + way * (petalRoot * 0.3f), petalFront + way * (petalRoot * 0.09f) + hookUp, petalRoot * 0.16f,
                 petalRoot * 0.03f, bone, fine * 1.2f);
            // A ridge down its back
            cone(glm::mix(petalBack, petalFront, 0.12f) + way * (petalRoot * 0.92f), glm::mix(petalBack, petalFront, 0.85f) + way * (petalRoot * 0.5f),
                 petalRoot * 0.09f, petalRoot * 0.03f, bone, fine * 1.2f, Zone::Plate);
        }
        for (int i = 0; i < petalCount; ++i)
        {
            const glm::vec3 sum = petalWay(i) + petalWay((i + 1) % petalCount);
            // Two facing each other
            const glm::vec3 between = glm::length(sum) > 0.1f ? glm::normalize(sum) : glm::normalize(glm::cross(snoutAxis, petalWay(i)));
            blob(glm::mix(petalBack, petalFront, 0.62f) + between * (petalRoot * 0.24f), {std::max(fine * 0.55f, hw * 0.01f), petalRoot * 0.42f, snoutLength * 0.46f},
                 petalTurn(between), skin.head, fine * 0.4f, Zone::Hollow, true);
        }
        // The hollow inside, its throat
        blob(glm::mix(petalBack, petalFront, 0.45f), {petalRoot * 0.26f, petalRoot * 0.26f, snoutLength * 0.46f}, petalTurn(petalWay(0)), skin.head,
             fine * 0.8f, Zone::Gums, true);
    }

    if (a.headShape == HeadShape::Hammer)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            blob(pose.head + glm::vec3(side * hw * 0.34f, hd * 0.05f, -hl * 0.15f), {hw * 0.18f, hd * 0.26f, hl * 0.2f}, noTurn, skin.head,
                 fine * 2.0f);
        }
    }

    // Where the outside of the head is, out through `wanted` from the middle of it
    struct Seat
    {
        glm::vec3 at;
        glm::vec3 normal;
    };
    const auto onHead = [&](const glm::vec3& wanted)
    {
        glm::vec3 from = craniumCentre;
        if (a.headShape == HeadShape::Hammer)
        {
            from = pose.head + glm::vec3((wanted.x > pose.head.x ? 1.0f : -1.0f) * hw * 0.3f, hd * 0.05f, -hl * 0.05f);
        }
        const glm::vec3 way = glm::normalize(wanted - from + glm::vec3(1e-6f));
        float far = std::max({hw, hd, hl});
        for (int i = 0; i < 48; ++i)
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
    const float eyeWide = std::min(hw, hl * 0.75f) * 0.07f * std::clamp(a.eyeSize / std::max(hw * 0.12f, 1e-3f), 0.8f, 1.25f);
    for (size_t e = 0; e < pose.eyes.size(); ++e)
    {
        Socket one;
        one.row = static_cast<float>(e / 2);
        one.side = pose.eyes[e].x > pose.head.x ? 1.0f : -1.0f;
        one.seat = onHead(pose.eyes[e]);
        one.radius = std::max(eyeWide * (one.row < 0.5f ? 1.0f : 0.62f), fine * 2.2f);
        one.above = glm::vec3(0.0f, 1.0f, 0.0f) - one.seat.normal * one.seat.normal.y;
        one.above = glm::length(one.above) > 1e-3f ? glm::normalize(one.above) : glm::vec3(0.0f, 0.0f, 1.0f);
        one.outward = glm::cross(one.above, one.seat.normal);
        one.outward *= glm::dot(one.outward, glm::vec3(one.side, 0.0f, 0.3f)) > 0.0f ? 1.0f : -1.0f;
        sockets.push_back(one);
    }
    // The bone round its eyes: a ridge from the root of the nose out over each, low at the middle, and the cheek under it
    for (const Socket& eye : sockets)
    {
        const float r = eye.radius;
        const glm::vec3 ball = eye.seat.at - eye.seat.normal * (r * 0.5f);
        blob(ball, glm::vec3(r * 1.62f, r * 1.5f, r * 1.5f), noTurn, skin.head, r * 0.9f);
        if (eye.row > 0.5f)
        {
            continue;
        }
        const float thick = r * (0.55f + 0.4f * a.brow);
        const glm::vec3 over = eye.seat.at + eye.above * (r * 1.15f) + eye.seat.normal * (r * 0.25f);
        const glm::vec3 inner = eye.seat.at - eye.outward * (r * 1.7f) + eye.above * (r * 0.45f) + eye.seat.normal * (r * 0.1f);
        const glm::vec3 outer = eye.seat.at + eye.outward * (r * 1.9f) + eye.above * (r * 1.15f) - eye.seat.normal * (r * 0.5f);
        cone(inner, over, thick * 0.8f, thick, skin.head, r * 0.5f);
        cone(over, outer, thick, thick * 0.7f, skin.head, r * 0.5f);
        cone(eye.seat.at - eye.outward * (r * 1.3f) - eye.above * (r * 1.3f), eye.seat.at + eye.outward * (r * 1.6f) - eye.above * (r * 1.0f) - eye.seat.normal * (r * 0.4f),
             r * 0.4f, r * 0.5f, skin.head, r * 0.5f);
        // The temple sunk in behind it
        const Seat temple = onHead(eye.seat.at + glm::vec3(eye.side * hw * 0.06f, hd * 0.02f, hl * 0.2f));
        blob(temple.at + temple.normal * (hw * 0.035f), {hw * 0.07f, hd * 0.13f, hl * 0.12f}, noTurn, skin.head, hw * 0.05f, Zone::Skin, true);
    }
    // Skin rucked up along the snout, as in a snarl
    if (!petalled)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            for (int k = 0; k < 3; ++k)
            {
                const float t = 0.3f + 0.17f * static_cast<float>(k);
                const Seat low = onHead(pose.head + glm::vec3(side * (upperRod(t).out + upperRod(t).radius), gumLine + upperRod(t).radius * 1.3f, alongFace(t)));
                const Seat high = onHead(pose.head + glm::vec3(side * hw * 0.05f, gumLine + hd * 0.34f, alongFace(t) + hl * 0.1f));
                const Seat middle = onHead((low.at + high.at) * 0.5f + glm::vec3(side * hw * 0.03f, 0.0f, 0.0f));
                const float fold = std::max(hw * 0.016f, fine * 0.9f);
                cone(low.at, middle.at, fold * 0.7f, fold, skin.head, fold * 1.2f);
                cone(middle.at, high.at, fold, fold * 0.7f, skin.head, fold * 1.2f);
            }
        }
    }
    // The muscle that shuts its jaw
    for (const float side : {-1.0f, 1.0f})
    {
        if (petalled)
        {
            break;
        }
        blob(pose.head + glm::vec3(side * hw * 0.25f, gumLine + hd * 0.16f, hinge.z - pose.head.z - hl * 0.02f), {hw * 0.09f, hd * 0.17f, hl * 0.13f},
             glm::angleAxis(glm::radians(-24.0f), glm::vec3(1.0f, 0.0f, 0.0f)), skin.head, hw * 0.05f);
    }
    // An eyeless, pitted face
    if (a.headShape == HeadShape::Pitted)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            for (int row = 0; row < 3; ++row)
            {
                for (int k = 0; k < 4; ++k)
                {
                    const float along = static_cast<float>(k) / 3.0f;
                    const glm::vec3 wanted = pose.head + glm::vec3(side * hw * (0.16f + 0.07f * static_cast<float>(row)),
                                                                   hd * (0.12f - 0.1f * static_cast<float>(row)),
                                                                   -hl * (0.12f + 0.3f * along * snout));
                    const Seat seat = onHead(wanted);
                    const float size = hw * (0.035f - 0.006f * static_cast<float>(row)) * (1.0f - 0.25f * along);
                    blob(seat.at - seat.normal * (size * 0.2f), glm::vec3(std::max(size, fine * 0.9f)), noTurn, skin.head,
                         fine * 0.6f, Zone::Hollow, true);
                }
            }
        }
    }
    // The slits between its lids, and in each its eye, sunk back behind them
    for (const Socket& eye : sockets)
    {
        const float r = eye.radius;
        const glm::vec3 n = eye.seat.normal;
        const glm::vec3 ball = eye.seat.at - n * (r * 0.5f);
        // Its outer corner the higher
        const float slant = glm::radians(eye.row < 0.5f ? 20.0f : 8.0f);
        const glm::vec3 across = eye.outward * std::cos(slant) + eye.above * std::sin(slant);
        const glm::vec3 up_ = glm::normalize(glm::cross(n, across));
        blob(ball + n * (r * 1.05f), {r * 1.02f, r * (eye.row < 0.5f ? 0.58f : 0.7f), r * 1.3f}, glm::quat_cast(glm::mat3(across, up_, glm::cross(across, up_))), skin.head,
             fine * 0.9f, Zone::Hollow, true);
        eyeballs.push_back({ball, r});
        // Looking more ahead than its skull does
        const glm::vec3 looks = glm::normalize(n + glm::vec3(0.0f, 0.0f, -0.45f));
        skin.glints.push_back(ball + looks * (r * 0.93f));
        skin.glintFacing.push_back(looks);
        skin.glintSizes.push_back(r);
        skin.glintAcross.push_back(across);
    }
    skin.glintRadius = eyeWide * 0.32f;
    // Two slits for nostrils on top of the tip of the face
    {
        const JawRod tip = upperRod(0.1f);
        for (const float side : {-1.0f, 1.0f})
        {
            blob(pose.head + glm::vec3(side * hw * 0.04f, gumLine + tip.radius * 1.9f, alongFace(0.1f)),
                 {hw * 0.02f, hd * 0.03f, hl * 0.05f}, glm::angleAxis(side * glm::radians(-15.0f), glm::vec3(0.0f, 1.0f, 0.0f)),
                 skin.head, fine * 0.6f, Zone::Hollow, true);
        }
    }

    // The limbs
    for (size_t i = 0; i < limbShapes.size(); ++i)
    {
        const LimbShape& shape = limbShapes[i];
        const Limb& limb = skin.limbs[i];
        const bool arm = pose.legs[i].pair->arm;
        const float t = pose.legs[i].pair->thickness;
        // How much muscle
        const float meat = std::clamp(crawler ? (arm ? 0.45f : 0.6f) : 1.05f - 0.55f * ribs, 0.35f, 1.05f);
        const glm::vec3 upperAlong = glm::normalize(shape.knee - shape.hip);
        const glm::vec3 lowerAlong = glm::normalize(shape.ankle - shape.knee);
        const float upperLength = glm::distance(shape.hip, shape.knee);
        const float lowerLength = glm::distance(shape.knee, shape.ankle);
        glm::vec3 outside = upperAlong - lowerAlong;
        outside = glm::length(outside) > 1e-4f ? glm::normalize(outside) : glm::normalize(glm::cross(limb.bend, upperAlong));
        const glm::vec3 jointAxis = limb.bend;

        // From the backbone out to its joint, and the bones
        cone(glm::vec3(0.0f, glm::mix(shape.hip.y, spineAt(0.5f).y, 0.5f), shape.hip.z), shape.hip, shape.radius.x * 1.1f, shape.radius.x, skin.bones[static_cast<size_t>(limb.upper)].parent, 0.05f * scale);
        cone(shape.hip, shape.knee, shape.radius.x * 0.8f, shape.radius.y, limb.upper, 0.04f * scale);
        cone(shape.knee, shape.ankle, shape.radius.y, shape.radius.z, limb.lower, skin.cell * 1.5f);
        cone(shape.ankle, shape.toe, shape.radius.z, shape.radius.w, limb.end, skin.cell * 1.5f);

        // Shoulder or haunch
        {
            const glm::vec3 root = shape.hip + upperAlong * (upperLength * 0.12f);
            const glm::vec3 inwards = glm::normalize(glm::vec3(-shape.hip.x, 0.0f, 0.0f) + glm::vec3(0.0f, 0.35f, 0.0f));
            const glm::quat along = TurnBetween(glm::vec3(0.0f, 1.0f, 0.0f), upperAlong);
            blob(root + inwards * (t * 0.35f), glm::vec3(t * (1.35f + 0.25f * meat), upperLength * 0.26f, t * (1.25f + 0.2f * meat)),
                 along, limb.upper, 0.05f * scale);
        }
        // Upper segment
        const glm::quat upperTurn = TurnBetween(glm::vec3(0.0f, 1.0f, 0.0f), upperAlong);
        for (const float face : {1.0f, -1.0f})
        {
            const float at = face > 0.0f ? 0.36f : 0.44f;
            const glm::vec3 centre = glm::mix(shape.hip, shape.knee, at) + outside * (face * t * 0.32f);
            const float girth = t * (face > 0.0f ? 0.78f : 0.66f) * (0.75f + 0.3f * meat);
            blob(centre, {girth, upperLength * (face > 0.0f ? 0.3f : 0.26f), girth * 0.9f}, upperTurn, limb.upper, skin.cell * 2.2f);
        }
        // The joint
        for (const float side : {-1.0f, 1.0f})
        {
            blob(shape.knee + jointAxis * (side * shape.radius.y * 0.55f) - upperAlong * (shape.radius.y * 0.2f),
                 glm::vec3(shape.radius.y * 0.62f), noTurn, limb.lower, skin.cell * 1.3f, Zone::Bone);
        }
        blob(shape.knee + outside * (shape.radius.y * 0.7f), glm::vec3(shape.radius.y * 0.5f, shape.radius.y * 0.6f, shape.radius.y * 0.5f),
             upperTurn, limb.lower, skin.cell * 1.2f, Zone::Bone);
        // Lower segment
        const glm::quat lowerTurn = TurnBetween(glm::vec3(0.0f, 1.0f, 0.0f), lowerAlong);
        {
            const glm::vec3 belly = glm::mix(shape.knee, shape.ankle, 0.3f) - outside * (t * 0.22f);
            const float girth = t * 0.6f * (0.7f + 0.35f * meat);
            blob(belly, {girth, lowerLength * 0.24f, girth * 0.95f}, lowerTurn, limb.lower, skin.cell * 2.2f);
        }
        for (const float side : {-1.0f, 1.0f})
        {
            const glm::vec3 from = glm::mix(shape.knee, shape.ankle, 0.45f) + jointAxis * (side * t * 0.2f) - outside * (t * 0.12f);
            const glm::vec3 to = shape.ankle + jointAxis * (side * shape.radius.z * 0.55f) - outside * (shape.radius.z * 0.3f);
            cone(from, to, std::max(t * 0.14f, skin.cell * 0.9f), std::max(t * 0.1f, skin.cell * 0.85f), limb.lower, skin.cell * 1.1f);
        }
        // The far joint
        for (const float side : {-1.0f, 1.0f})
        {
            blob(shape.ankle + jointAxis * (side * shape.radius.z * 0.6f), glm::vec3(shape.radius.z * 0.55f), noTurn, limb.end,
                 skin.cell * 1.1f, Zone::Bone);
        }
        // The palm or the sole
        const glm::vec3 palm = glm::mix(shape.ankle, shape.toe, 0.7f) + glm::vec3(0.0f, -shape.radius.w * 0.2f, 0.0f);
        blob(palm, {std::max(shape.radius.w * 2.1f, skin.cell * 1.4f), std::max(shape.radius.w * 0.8f, skin.cell * 1.05f),
                    glm::distance(shape.ankle, shape.toe) * 0.4f},
             noTurn, limb.end, skin.cell * 1.5f);
        const glm::vec3 toward = glm::normalize(shape.toe - shape.ankle);
        for (int k = -1; k <= 1; ++k)
        {
            const glm::vec3 across = glm::normalize(glm::cross(toward, glm::vec3(0.0f, 1.0f, 0.0f)));
            const glm::vec3 base = shape.ankle + across * (static_cast<float>(k) * shape.radius.w * 0.7f) + glm::vec3(0.0f, shape.radius.w * 0.35f, 0.0f);
            cone(base, base + toward * glm::distance(shape.ankle, shape.toe) * 0.8f, std::max(shape.radius.w * 0.28f, skin.cell * 0.85f),
                 std::max(shape.radius.w * 0.22f, skin.cell * 0.8f), limb.end, skin.cell * 0.9f, Zone::Bone);
        }
        (void)arm;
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
    // A bony club at the end of the tail
    if (a.tailEnd == TailEnd::Club && !skin.tail.empty())
    {
        const float knot = std::max(a.tailThickness * 1.6f, skin.cell * 2.5f);
        blob(tailPoints.back() - glm::normalize(tailPoints.back() - tailPoints[tailPoints.size() - 2]) * knot * 0.4f, {knot * 1.1f, knot * 0.85f, knot * 1.3f},
             noTurn, skin.tail.back(), knot * 0.5f);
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
    const glm::vec3 faceLo = pose.head + glm::vec3(-hw * 0.62f, -hd * 0.85f, -std::max(faceLength * 1.06f, hl * 0.5f));
    const glm::vec3 faceHi = pose.head + glm::vec3(hw * 0.62f, hd * 0.62f, hl * 0.42f);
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

    // The colours it is painted in, before shading
    const glm::vec3 skinColour = a.skin;
    const glm::vec3 boneColour = glm::mix(a.skin, glm::vec3(0.72f, 0.68f, 0.58f), 0.3f + 0.25f * ribs);
    std::array<glm::vec3, static_cast<size_t>(Zone::Count)> palette{};
    palette[static_cast<size_t>(Zone::Skin)] = skinColour;
    palette[static_cast<size_t>(Zone::Bone)] = boneColour;
    palette[static_cast<size_t>(Zone::Hollow)] = glm::vec3(0.01f, 0.008f, 0.008f);
    palette[static_cast<size_t>(Zone::Gums)] = glm::vec3(0.25f, 0.045f, 0.05f);
    palette[static_cast<size_t>(Zone::Tongue)] = glm::vec3(0.36f, 0.1f, 0.1f);
    palette[static_cast<size_t>(Zone::Teeth)] = glm::vec3(0.5f, 0.42f, 0.28f);
    palette[static_cast<size_t>(Zone::Claw)] = glm::mix(glm::vec3(0.07f, 0.06f, 0.055f), a.markings, 0.35f);
    palette[static_cast<size_t>(Zone::Plate)] = glm::mix(a.skin, a.markings, 0.45f) * 0.75f;
    palette[static_cast<size_t>(Zone::Membrane)] = a.accent;
    palette[static_cast<size_t>(Zone::Eye)] = glm::vec3(0.02f, 0.017f, 0.015f);
    std::array<float, static_cast<size_t>(Zone::Count)> wetness{};
    wetness.fill(1.0f);
    wetness[static_cast<size_t>(Zone::Gums)] = 0.38f;
    wetness[static_cast<size_t>(Zone::Tongue)] = 0.32f;
    wetness[static_cast<size_t>(Zone::Teeth)] = 0.6f;
    wetness[static_cast<size_t>(Zone::Claw)] = 0.45f;
    wetness[static_cast<size_t>(Zone::Hollow)] = 0.7f;
    wetness[static_cast<size_t>(Zone::Bone)] = 0.85f;
    wetness[static_cast<size_t>(Zone::Eye)] = 0.1f;

    const size_t boneCount = skin.bones.size();
    const float weightSpread = std::max(0.018f * scale, skin.cell * 1.3f);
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
        std::vector<std::pair<float, Zone>> zones;
        if (near != nullptr)
        {
            for (const uint16_t index : *near)
            {
                const Shape& shape = sculpture.shapes[index];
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
                boneDistance[static_cast<size_t>(shape.bone)] = std::min(boneDistance[static_cast<size_t>(shape.bone)], d);
                nearest = std::min(nearest, d);
                zones.emplace_back(d, shape.zone);
            }
        }
        for (const auto& [d, zone] : zones)
        {
            zoneWeight[static_cast<size_t>(zone)] += std::exp(-(d - nearest) / colourSpread);
        }

        // With one mandible or the other, never both: they part
        int petal = -1;
        for (const int b : skin.petals)
        {
            float& d = boneDistance[static_cast<size_t>(b)];
            if (petal >= 0 && d < boneDistance[static_cast<size_t>(petal)])
            {
                boneDistance[static_cast<size_t>(petal)] = std::numeric_limits<float>::max();
                petal = b;
            }
            else if (petal >= 0)
            {
                d = std::numeric_limits<float>::max();
            }
            else
            {
                petal = b;
            }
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
            if (!petalled && onFace(p))
            {
                const float t = std::clamp((p.z - pose.head.z - faceTipZ) / std::max(mouthCornerZ - faceTipZ, 1e-3f), 0.0f, 1.0f);
                const float off = std::abs(p.y - (pose.head.y + (gumLine + lowerGum) * 0.5f));
                raw = std::max(raw, 0.55f * (1.0f - glm::smoothstep(hd * 0.04f, hd * 0.14f, off)) * (1.0f - glm::smoothstep(0.9f, 1.0f, t)));
            }
            colour = glm::mix(colour, colour * glm::vec3(0.5f, 0.3f, 0.3f) + glm::vec3(0.03f, 0.004f, 0.004f), raw);
        }
        // Darker in the creases
        float occlusion = 0.0f;
        float weight = 1.0f;
        for (const float step : {near_ * 1.5f, near_ * 3.5f, near_ * 7.0f})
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

    // Far fewer triangles for nearly the same shape
    {
        const size_t target = static_cast<size_t>(std::clamp(15000.0f * scale, 13000.0f, 19000.0f));
        std::vector<uint32_t> kept;
        MeshData simple = SimplifyMesh(surface, target, 0.0022f, kept);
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
        ball.Append(Primitives::Sphere(eye.radius, 12, 9), glm::translate(identity, eye.at));
        attach(std::move(ball), skin.head, Zone::Eye);
    }

    // Teeth: no two alike, and every one sized to where it closes
    if (!petalled)
    {
        const int perSide = std::clamp(a.teeth / 2 + 2, 4, 9);
        MeshData upper;
        MeshData lower;
        std::vector<glm::vec3> upperRoots;
        std::vector<glm::vec3> lowerRoots;
        for (const float side : {-1.0f, 1.0f})
        {
            for (int k = 0; k < perSide; ++k)
            {
                const uint32_t id = static_cast<uint32_t>(k) + (side > 0.0f ? 100u : 0u);
                // From just behind the tip (0) back towards the corner of the mouth
                const float t = 0.06f + 0.84f * (static_cast<float>(k) + 0.5f * Detail(a.seed, 400u + id)) / static_cast<float>(perSide);
                const float z = alongFace(t);
                const float fang = std::exp(-std::pow((t - 0.2f) / 0.08f, 2.0f));
                const JawRod upperJaw = upperRod(t);
                const JawRod lowerJaw = lowerRod(std::clamp((z - hl * 0.03f - faceTipZ) / (mouthCornerZ - faceTipZ), 0.0f, 1.0f));

                // Upper: rooted in the gum on the underside of the rod
                const float radius = std::max(std::min(hw, hl * 0.8f) * (0.026f + 0.026f * fang) * (1.0f - 0.3f * t) * (0.8f + 0.4f * Detail(a.seed, 340u + id)), 0.003f);
                const float x = upperJaw.out + upperJaw.radius * 0.72f;
                const float rootY = gumLine + upperJaw.radius * (1.0f - std::sqrt(1.0f - 0.72f * 0.72f));
                // The lower jaw beside it, shut
                const float clear = x - radius - lowerJaw.out;
                float reach = lowerJaw.radius * 1.7f; // past it altogether, to just above the chin
                if (clear < lowerJaw.radius)
                {
                    reach = lowerJaw.radius - std::sqrt(std::max(lowerJaw.radius * lowerJaw.radius - clear * clear, 0.0f));
                }
                float length = hd * a.toothLength * (0.075f + 0.04f * Detail(a.seed, id) + 0.1f * fang);
                length = std::min(length, (rootY - lowerGum) + reach);
                if (Detail(a.seed, 320u + id) < 0.1f)
                {
                    length *= 0.55f; // broken
                }
                if (length > radius * 1.5f)
                {
                    const glm::vec3 root = pose.head + glm::vec3(side * x, rootY + radius, z);
                    const glm::vec3 tip = pose.head + glm::vec3(side * (x - radius * 0.3f), rootY - length, z + length * 0.12f);
                    const glm::vec3 in = sunk(root, radius * 0.9f, skin.head);
                    upper.Append(CurvedTooth(root + in, tip + in, glm::normalize(glm::vec3(-side * 0.6f, 0.0f, 0.5f)), radius, 0.7f), identity);
                    upperRoots.resize(upper.vertices.size(), root + in);
                }

                // Lower: between the upper ones, inside them, up into the palate
                if (k == perSide - 1)
                {
                    continue;
                }
                const float lowerRadius = std::max(radius * 0.8f, 0.0028f);
                const float lx = lowerJaw.out + lowerJaw.radius * 0.35f;
                const float palate = hd * 0.05f * 0.8f;
                float lowerLength = hd * a.toothLength * (0.035f + 0.025f * Detail(a.seed, 50u + id));
                lowerLength = std::min(lowerLength, jawGap + palate);
                if (lowerLength > lowerRadius * 1.5f && lx + lowerRadius < x - radius)
                {
                    const float lz = alongFace(t + 0.42f / static_cast<float>(perSide)) + hl * 0.03f;
                    const glm::vec3 root = onJaw(pose.head + glm::vec3(side * lx, lowerGum - lowerRadius * 1.2f, lz));
                    const glm::vec3 tip = onJaw(pose.head + glm::vec3(side * lx, lowerGum + lowerLength, lz - lowerLength * 0.1f));
                    const glm::vec3 in = sunk(root, lowerRadius * 0.9f, skin.jaw);
                    lower.Append(CurvedTooth(root + in, tip + in, glm::normalize(glm::vec3(-side * 0.5f, 0.0f, 0.5f)), lowerRadius, 0.7f), identity);
                    lowerRoots.resize(lower.vertices.size(), root + in);
                }
            }
        }
        // Its tongue, lying in the jaw, a crease down it and its tip up a little
        {
            constexpr int kRings = 14;
            constexpr int kRound = 14;
            MeshData tongue;
            const auto point = [&](int ring, int k)
            {
                const float t = static_cast<float>(ring) / kRings; // from its root to its tip
                const float along = glm::mix(1.02f, 0.2f, t);
                const JawRod rod = lowerRod(std::clamp(along, 0.0f, 1.0f));
                const float drawn = std::sqrt(std::max(1.0f - std::pow(t, 5.0f), 0.0f)) * (0.86f + 0.14f * std::sin(t * 3.0f));
                const float wide = std::max(rod.out + rod.radius * 0.42f, fine) * drawn;
                const float thick = hd * 0.034f * (1.15f - 0.5f * t) * drawn;
                const float turned = static_cast<float>(k) / kRound * glm::two_pi<float>();
                const float x = std::cos(turned);
                const float y = std::sin(turned);
                const float crease = y > 0.0f ? 0.5f * std::exp(-x * x * 14.0f) : 0.0f;
                return onJaw(pose.head + glm::vec3(x * wide, lowerGum + hd * (0.004f + 0.022f * t * t) + thick * (y - crease), alongFace(along) + hl * 0.03f));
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
            attach(std::move(tongue), skin.jaw, Zone::Tongue);
        }
        attach(std::move(upper), skin.head, Zone::Teeth, std::move(upperRoots));
        if (!lower.vertices.empty())
        {
            attach(std::move(lower), skin.jaw, Zone::Teeth, std::move(lowerRoots));
        }
    }
    else
    {
        const glm::vec3 snoutAxis = glm::normalize(petalFront - petalBack);
        const int perPetal = std::clamp(a.teeth / petalCount + 2, 4, 8);
        for (int i = 0; i < petalCount; ++i)
        {
            MeshData row;
            std::vector<glm::vec3> rowRoots;
            const glm::vec3 way = petalWay(i);
            const glm::vec3 across = glm::normalize(glm::cross(way, snoutAxis));
            for (int k = 0; k < perPetal * 2; ++k)
            {
                const uint32_t id = static_cast<uint32_t>(k) + static_cast<uint32_t>(i) * 31u;
                // Two rows, either side of the petal's middle, staggered
                const float side = (k % 2 == 0 ? -1.0f : 1.0f) * petalRoot * 0.14f;
                const float t = 0.14f + 0.72f * (static_cast<float>(k / 2) + 0.5f * static_cast<float>(k % 2) + 0.3f * Detail(a.seed, 700u + id)) /
                                            static_cast<float>(perPetal);
                const glm::vec3 axisAt = glm::mix(petalBack, petalFront, t);
                const glm::vec3 tip = axisAt + way * (petalRoot * 0.02f) + across * side * 0.3f + snoutAxis * (petalRoot * 0.05f);
                const float radius = std::max(hw * 0.034f * (1.0f - 0.45f * t) * (0.8f + 0.4f * Detail(a.seed, 760u + id)), 0.003f);
                // Rooted well into the mandible, wherever its flesh starts there
                glm::vec3 root = tip;
                bool set = false;
                for (float out = 0.04f; out < 1.0f && !set; out += 0.02f)
                {
                    root = axisAt + way * (petalRoot * out) + across * side * (0.7f - 0.4f * t);
                    set = surfaceAt(root) < -std::max(radius * 1.8f, fine * 1.4f);
                }
                if (!set)
                {
                    continue;
                }
                if (glm::distance(root, tip) > radius * 2.0f)
                {
                    row.Append(CurvedTooth(root, tip, snoutAxis, radius, 0.6f), identity);
                    rowRoots.resize(row.vertices.size(), root);
                }
            }
            if (!row.vertices.empty())
            {
                attach(std::move(row), skin.petals[static_cast<size_t>(i)], Zone::Teeth, std::move(rowRoots));
                attached.back().about = petalRoot * 0.1f;
            }
        }
    }

    // Fingers and toes, and the claws on them
    for (size_t i = 0; i < limbShapes.size(); ++i)
    {
        const LimbShape& shape = limbShapes[i];
        const LegPair& pair = *pose.legs[i].pair;
        const int bone = skin.limbs[i].end;
        MeshData fingers;
        MeshData claws;
        const int digits = std::max(a.fingers - (pair.arm ? 0 : 1), 2);
        const float groundBelow = shape.toe.y;
        // Long enough on a foot to read as toes
        const float fingerLength = pair.arm ? pair.foot * 0.75f : (crawler ? pair.foot * 0.5f : pair.foot * 0.5f);
        const float clawLength = pair.foot * (pair.arm ? 0.35f : 0.3f) * a.clawLength;
        const float fingerRadius = std::max(shape.radius.w * (pair.arm ? 0.42f : 0.5f), 0.005f);
        for (int f = 0; f < digits; ++f)
        {
            const float u = static_cast<float>(f) / static_cast<float>(digits - 1) - 0.5f;
            const float splay = u * (pair.arm ? 1.1f : 0.8f) +
                                (Detail(a.seed, 200u + static_cast<uint32_t>(i * 8 + static_cast<size_t>(f))) - 0.5f) * 0.2f;
            const glm::vec3 flat{std::sin(splay), 0.0f, -std::cos(splay)};
            const glm::vec3 base = shape.toe + flat * shape.radius.w * 0.4f;
            const float length = fingerLength * (1.0f - 0.3f * std::abs(u) * 2.0f);
            glm::vec3 knuckle = base;
            if (length > 0.005f)
            {
                // Two joints, the second curling down to the floor
                const glm::vec3 middle = base + glm::normalize(flat + glm::vec3(0.0f, 0.05f, 0.0f)) * (length * 0.55f);
                knuckle = middle + glm::normalize(flat + glm::vec3(0.0f, -0.35f, 0.0f)) * (length * 0.45f);
                const auto segment = [&](const glm::vec3& from, const glm::vec3& to, float r0, float r1)
                {
                    MeshData piece = Primitives::Frustum(r0, r1, glm::distance(from, to), 8);
                    piece.Append(Primitives::Sphere(r1 * 1.15f, 8, 6), glm::translate(identity, glm::vec3(0.0f, glm::distance(from, to) * 0.5f, 0.0f)));
                    fingers.Append(piece, Between(from, to));
                };
                segment(base, middle, fingerRadius, fingerRadius * 0.85f);
                segment(middle, knuckle, fingerRadius * 0.85f, fingerRadius * 0.7f);
            }
            const float drop = std::clamp((-groundBelow * 0.95f - (knuckle.y - shape.toe.y)) / std::max(clawLength, 1e-3f), -0.95f, 0.3f);
            const glm::vec3 tip = knuckle + (flat * std::sqrt(1.0f - drop * drop) + glm::vec3(0.0f, drop, 0.0f)) * clawLength;
            claws.Append(Primitives::Frustum(fingerRadius * 0.75f, 0.0f, glm::distance(knuckle, tip), 7), Between(knuckle, tip));
        }
        if (!fingers.vertices.empty())
        {
            attach(std::move(fingers), bone, Zone::Skin, {shape.toe});
        }
        attach(std::move(claws), bone, Zone::Claw, {shape.toe});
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
                const float length = a.hornLength * hl * (1.5f - 0.5f * k);
                const glm::vec3 tip = rootAt + glm::normalize(glm::vec3(side * 0.35f, 0.5f - 0.1f * k, 1.0f)) * length;
                horns.Append(CurvedTooth(rootAt, tip, glm::normalize(glm::vec3(side * 0.2f, -0.5f, 0.3f)), hw * (0.07f - 0.015f * k), 0.25f), identity);
            }
        }
        attach(std::move(horns), skin.head, Zone::Plate);
    }
    // A sail of skin along the back, highest over the middle
    if (a.crest > 0.0f)
    {
        constexpr int kStrips = 18;
        const float height = a.crest * (a.depth + a.width) * 0.5f;
        for (int piece = 0; piece < 3; ++piece)
        {
            MeshData sail;
            std::vector<glm::vec3> feet;
            const float from = 0.06f + 0.86f * static_cast<float>(piece) / 3.0f;
            const float to = 0.06f + 0.86f * static_cast<float>(piece + 1) / 3.0f;
            for (int i = 0; i < kStrips / 3; ++i)
            {
                const float t0 = glm::mix(from, to, static_cast<float>(i) / (kStrips / 3));
                const float t1 = glm::mix(from, to, static_cast<float>(i + 1) / (kStrips / 3));
                const auto rise = [&](float t) { return height * std::pow(std::sin(3.14159f * std::clamp((t - 0.06f) / 0.86f, 0.0f, 1.0f)), 0.6f) *
                                                         (0.82f + 0.18f * std::sin(t * 40.0f)); };
                const glm::vec3 b0 = onTorso(t0, 0.0f, 0.86f);
                const glm::vec3 b1 = onTorso(t1, 0.0f, 0.86f);
                const glm::vec3 c0 = b0 + glm::vec3(0.0f, rise(t0), height * 0.15f);
                const glm::vec3 c1 = b1 + glm::vec3(0.0f, rise(t1), height * 0.15f);
                // Both faces
                for (const float face : {-1.0f, 1.0f})
                {
                    const uint32_t first = static_cast<uint32_t>(sail.vertices.size());
                    feet.insert(feet.end(), {b0, b1, b1, b0});
                    for (const glm::vec3& corner : {b0, b1, c1, c0})
                    {
                        MeshVertex vertex;
                        vertex.position = corner + glm::vec3(face * 0.002f, 0.0f, 0.0f);
                        vertex.normal = glm::vec3(face, 0.0f, 0.0f);
                        sail.vertices.push_back(vertex);
                    }
                    const uint32_t order[6] = {0, 1, 2, 0, 2, 3};
                    for (int j = 0; j < 6; ++j)
                    {
                        sail.indices.push_back(first + (face > 0.0f ? order[j] : order[5 - j]));
                    }
                }
            }
            attach(std::move(sail), spineBoneAt((from + to) * 0.5f), Zone::Membrane, std::move(feet));
        }
    }
    // Tusks up out of the lower jaw near its front, curving up and back
    if (a.tusks > 0)
    {
        MeshData tusks;
        for (const float side : {-1.0f, 1.0f})
        {
            // Out of the side of the lower jaw, sunk into it
            const float along = faceTipZ * 0.4f;
            const float t = std::clamp((along - faceTipZ) / std::max(mouthCornerZ - faceTipZ, 1.0e-3f), 0.0f, 1.0f);
            const glm::vec3 seat = onJaw(pose.head + glm::vec3(side * lowerRod(t).out * 0.9f, lowerGum - lowerRod(t).radius * 0.4f, along));
            const glm::vec3 rootAt = seat + sunk(seat, lowerRod(t).radius * 0.4f, petalled ? -1 : skin.jaw);
            const float length = a.tuskLength * hl * 0.7f;
            const glm::vec3 tip = rootAt + glm::normalize(glm::vec3(side * 0.75f, 0.5f, -0.25f)) * length;
            tusks.Append(CurvedTooth(rootAt, tip, glm::normalize(glm::vec3(-side * 0.3f, 0.2f, 1.0f)), std::max(hw * 0.05f, lowerRod(t).radius * 0.6f), 0.85f), identity);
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
    // A thin sheet of skin both ways round, from three corners
    const auto webbing = [&](const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, MeshData& into)
    {
        glm::vec3 normal = glm::cross(p1 - p0, p2 - p0);
        normal = glm::length(normal) > 1e-8f ? glm::normalize(normal) : glm::vec3(1.0f, 0.0f, 0.0f);
        for (const float face : {-1.0f, 1.0f})
        {
            const uint32_t first = static_cast<uint32_t>(into.vertices.size());
            for (const glm::vec3& corner : {p0, p1, p2})
            {
                MeshVertex vertex;
                vertex.position = corner + normal * (face * 0.002f);
                vertex.normal = normal * face;
                into.vertices.push_back(vertex);
            }
            into.indices.push_back(first);
            into.indices.push_back(face > 0.0f ? first + 1 : first + 2);
            into.indices.push_back(face > 0.0f ? first + 2 : first + 1);
        }
    };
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
            MeshData fin;
            webbing(rear, front, peak, fin);
            fin.Append(CurvedTooth(front, peak, glm::vec3(0.0f, 0.0f, 1.0f), std::max(tall * 0.03f, 0.004f), 1.0f), identity);
            std::vector<glm::vec3> feet(fin.vertices.size(), front);
            for (size_t v = 0; v < 6; ++v)
            {
                feet[v] = v % 3 == 0 ? rear : v % 3 == 1 ? front : glm::mix(front, rear, 0.75f);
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
            constexpr int kRays = 5;
            const float length = thick * 5.0f;
            glm::vec3 last{0.0f};
            for (int r = 0; r < kRays; ++r)
            {
                const float angle = glm::radians(-55.0f + 110.0f * static_cast<float>(r) / static_cast<float>(kRays - 1));
                const glm::vec3 tip = end + (way * std::cos(angle) + across * std::sin(angle) + upWay * 0.15f) * length;
                piece.Append(CurvedTooth(end, tip, upWay, thick * 0.12f, 1.0f), identity);
                if (r > 0)
                {
                    webbing(end, last, tip, piece);
                }
                last = tip;
            }
            zone = Zone::Membrane;
            break;
        }
        case TailEnd::Spikes:
        case TailEnd::Club:
        {
            // On a club, round the knot of it
            const bool club = a.tailEnd == TailEnd::Club;
            const float length = thick * (club ? 1.6f : 3.2f);
            for (int k = 0; k < 4; ++k)
            {
                const float side = (k % 2 == 0) ? -1.0f : 1.0f;
                const float upTail = club ? 0.4f : (k < 2 ? 0.0f : 1.6f);
                // As thick as the tail is there
                const float here = std::max(thick * (0.15f + 0.85f * std::min(thick * upTail / std::max(a.tailLength, 0.1f), 1.0f)), skin.cell * 1.5f);
                const glm::vec3 seat = end - way * (thick * upTail + here * 0.5f) + (across * side * (club ? thick * 1.2f : here * 0.3f)) + upWay * (club ? thick * 0.3f : here * 0.3f);
                const glm::vec3 rootAt = seat + sunk(seat, thick * 0.12f, bone);
                const glm::vec3 tip = rootAt + glm::normalize(across * side + upWay * (club ? 0.4f : 0.9f) + way * 0.35f) * length;
                piece.Append(CurvedTooth(rootAt, tip, way, club ? thick * 0.35f : here * 0.75f, 1.0f), identity);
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
        // Not the mandible across from it, whose skin it touches shut
        const auto across = [&](const SkinWeights& w)
        {
            for (size_t k = 0; k < 4; ++k)
            {
                if (w.weight[k] > 0.05f && w.bone[k] != bone && std::find(skin.petals.begin(), skin.petals.end(), static_cast<int>(w.bone[k])) != skin.petals.end())
                {
                    return true;
                }
            }
            return false;
        };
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
            if (about > 0.0f && across(w))
            {
                continue;
            }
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
            if (about > 0.0f && across(w))
            {
                continue;
            }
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
        const bool torso = held == BoneKind::Pelvis || held == BoneKind::Spine || held == BoneKind::Chest || held == BoneKind::Neck;
        for (const glm::vec3& root : piece.roots)
        {
            if (std::none_of(rooted.begin(), rooted.end(), [&](const auto& known) { return known.first == root; }))
            {
                rooted.emplace_back(root, weightsAt(root, piece.bone, torso, piece.about));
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
            vertex.color = PackColour(colour * glm::vec3(stain, stain * stain, stain * stain), wet);
            vertex.uv = {piece.zone == Zone::Skin ? 1.0f : 0.0f, 0.0f};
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

void SkinMesh(const MeshData& mesh, const std::vector<SkinWeights>& skinWeights, const std::vector<glm::mat4>& skinning,
              std::vector<MeshVertex>& out, AABB& bounds)
{
    const size_t count = mesh.vertices.size();
    out.resize(count);
    glm::vec3 lo(std::numeric_limits<float>::max());
    glm::vec3 hi(-std::numeric_limits<float>::max());
    for (size_t v = 0; v < count; ++v)
    {
        const MeshVertex& source = mesh.vertices[v];
        const SkinWeights& weights = skinWeights[v];
        glm::mat4 blended = skinning[weights.bone[0]] * weights.weight[0];
        for (size_t k = 1; k < 4; ++k)
        {
            if (weights.weight[k] > 0.0f)
            {
                blended += skinning[weights.bone[k]] * weights.weight[k];
            }
        }
        MeshVertex& vertex = out[v];
        vertex.position = glm::vec3(blended * glm::vec4(source.position, 1.0f));
        const glm::vec3 normal = glm::mat3(blended) * source.normal;
        const float length = glm::length(normal);
        vertex.normal = length > 1e-8f ? normal / length : source.normal;
        vertex.uv = source.uv;
        vertex.color = source.color;
        lo = glm::min(lo, vertex.position);
        hi = glm::max(hi, vertex.position);
    }
    bounds.min = lo;
    bounds.max = hi;
}

float SkinMarkingAt(const CreatureAnatomy& anatomy, const glm::vec3& p, const glm::vec3& n, float unit)
{
    return Marking(anatomy, p, n, unit);
}

Material SkinMaterial(const CreatureAnatomy& anatomy, float metres)
{
    const char* set = "skin_hide";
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
    return Surfaces::Apply(material, set, metres);
}

uint32_t SkinColour(const glm::vec3& colour, float wet)
{
    return PackColour(colour, wet);
}

} // namespace pred
