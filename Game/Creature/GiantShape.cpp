#include "Game/Creature/GiantShape.h"

#include "Game/Creature/CreatureTraits.h"
#include "Engine/Render/Sdf.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{

// A chain of cones
template <size_t N>
float Chain(const glm::vec3& p, const glm::vec3 (&at)[N], const float (&radius)[N], float blend)
{
    float d = 1.0e9f;
    for (size_t k = 0; k + 1 < N; ++k)
    {
        const float piece = Sdf::RoundCone(p, at[k], at[k + 1], radius[k], radius[k + 1]);
        d = k == 0 ? piece : Sdf::SmoothUnion(d, piece, blend);
    }
    return d;
}

} // namespace

const char* GiantTrunk::Name(Kind kind)
{
    switch (kind)
    {
    case Kind::Hull:
        return "heavy";
    case Kind::Torso:
        return "starved";
    case Kind::Husk:
        return "open-ribbed";
    case Kind::Sacs:
        return "swollen";
    case Kind::Column:
        return "upright";
    case Kind::Long:
        return "long";
    case Kind::Count:
        break;
    }
    return "?";
}

GiantTrunk::GiantTrunk(uint32_t seed, float height) : m_seed(seed * 31u + 7u), m_height(height)
{
    SeededRandom random(static_cast<uint64_t>(seed) * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull);
    const float pick = random.Unit();
    m_kind = pick < 0.24f ? Kind::Hull : pick < 0.42f ? Kind::Torso : pick < 0.58f ? Kind::Husk : pick < 0.72f ? Kind::Sacs : pick < 0.86f ? Kind::Column : Kind::Long;
    const float h = height;
    m_cell = std::max(h * 0.0125f, 0.18f);
    m_bend = random.Range(-1.0f, 1.0f);
    m_pinch = random.Range(0.24f, 0.38f);
    m_ribs = 5 + static_cast<int>(random.Unit() * 2.99f);
    switch (m_kind)
    {
    case Kind::Torso:
        m_radii = h * glm::vec3(random.Range(0.1f, 0.14f), random.Range(0.08f, 0.115f), random.Range(0.21f, 0.31f));
        break;
    case Kind::Husk:
        m_radii = h * glm::vec3(random.Range(0.11f, 0.15f), random.Range(0.11f, 0.15f), random.Range(0.2f, 0.28f));
        m_cell = std::max(h * 0.0085f, 0.14f);
        break;
    case Kind::Sacs:
    {
        m_radii = h * glm::vec3(random.Range(0.13f, 0.17f), random.Range(0.11f, 0.16f), random.Range(0.17f, 0.25f));
        const int count = 6 + static_cast<int>(random.Unit() * 4.0f);
        for (int k = 0; k < count; ++k)
        {
            const float along = (static_cast<float>(k) + 0.5f) / static_cast<float>(count) * 1.7f - 0.85f;
            const float size = random.Range(0.34f, 0.68f) * std::min(m_radii.x, m_radii.y) * (1.15f - 0.4f * std::abs(along));
            const float around = random.Range(0.0f, glm::two_pi<float>());
            Bag bag;
            bag.at = {std::sin(around) * m_radii.x * 0.5f, std::cos(around) * m_radii.y * 0.42f - m_radii.y * 0.12f, along * m_radii.z};
            bag.radii = size * glm::vec3(random.Range(0.9f, 1.15f), random.Range(0.9f, 1.3f), random.Range(0.9f, 1.2f));
            m_bags.push_back(bag);
        }
        break;
    }
    case Kind::Column:
        m_radii = h * glm::vec3(random.Range(0.075f, 0.1f), random.Range(0.17f, 0.25f), random.Range(0.08f, 0.11f));
        break;
    case Kind::Long:
        m_radii = h * glm::vec3(random.Range(0.06f, 0.08f), random.Range(0.05f, 0.068f), random.Range(0.36f, 0.46f));
        break;
    default:
        m_radii = h * glm::vec3(random.Range(0.08f, 0.17f), random.Range(0.05f, 0.11f), random.Range(0.13f, 0.3f));
        break;
    }
}

glm::vec3 GiantTrunk::Core(float z) const
{
    const glm::vec3& r = m_radii;
    const float t = std::clamp(z / r.z, -0.8f, 0.8f);
    switch (m_kind)
    {
    case Kind::Torso:
        return {0.0f, r.y * 0.28f, t * r.z};
    case Kind::Husk:
        return {0.0f, r.y * (0.82f - 0.3f * t * t), t * r.z};
    case Kind::Column:
        return {0.0f, -r.y * 0.45f, 0.0f};
    case Kind::Sacs:
        return {0.0f, r.y * 0.1f, t * r.z};
    default:
        return {0.0f, 0.0f, t * r.z};
    }
}

glm::vec3 GiantTrunk::Within(const glm::vec3& wish) const
{
    const glm::vec3 core = Core(wish.z);
    for (int k = 0; k <= 12; ++k)
    {
        const glm::vec3 p = glm::mix(wish, core, static_cast<float>(k) / 12.0f);
        if (Distance(p) < -m_cell * 0.6f)
        {
            return p;
        }
    }
    return core;
}

glm::vec3 GiantTrunk::NeckRoot() const
{
    const glm::vec3& r = m_radii;
    switch (m_kind)
    {
    case Kind::Torso:
        return {0.0f, r.y * 0.35f, -r.z * 0.72f};
    case Kind::Husk:
        return {0.0f, r.y * 0.6f, -r.z * 0.8f};
    case Kind::Column:
        return {0.0f, r.y * 0.72f, -r.z * 0.35f};
    default:
        return {0.0f, -r.y * 0.05f, -r.z * 0.75f};
    }
}

float GiantTrunk::Torso(const glm::vec3& p) const
{
    const glm::vec3& r = m_radii;
    const glm::vec3 m{std::abs(p.x), p.y, p.z};
    // The chest, deep in front and drawn in under
    float d = Sdf::Ellipsoid(p - glm::vec3(0.0f, 0.0f, -r.z * 0.42f), {r.x * 0.92f, r.y, r.z * 0.5f});
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(m - glm::vec3(r.x * 0.62f, r.y * 0.4f, -r.z * 0.52f), {r.x * 0.42f, r.y * 0.5f, r.z * 0.26f}), r.y * 0.3f);
    // What is left between it and the hips
    const float waist = std::min(r.x, r.y) * m_pinch;
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, {0.0f, r.y * 0.3f, -r.z * 0.15f}, {0.0f, r.y * 0.36f, r.z * 0.6f}, waist * 1.25f, waist), r.y * 0.22f);
    // The hips: a ring of bone with the skin hung on it
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, r.y * 0.1f, r.z * 0.72f), {r.x * 0.62f, r.y * 0.46f, r.z * 0.2f}), r.y * 0.2f);
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(m, {r.x * 0.2f, r.y * 0.35f, r.z * 0.78f}, {r.x * 0.78f, r.y * 0.62f, r.z * 0.56f}, r.y * 0.17f, r.y * 0.13f), r.y * 0.16f);
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(m, {r.x * 0.78f, r.y * 0.6f, r.z * 0.56f}, {r.x * 0.6f, -r.y * 0.1f, r.z * 0.72f}, r.y * 0.13f, r.y * 0.2f), r.y * 0.16f);
    // Its shoulder blades
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(m, {r.x * 0.3f, r.y * 0.92f, -r.z * 0.62f}, {r.x * 0.62f, r.y * 0.74f, -r.z * 0.28f}, r.y * 0.13f, r.y * 0.2f), r.y * 0.12f);
    // Each bone of its back
    for (int k = 0; k < 13; ++k)
    {
        const float t = static_cast<float>(k) / 12.0f;
        const float z = glm::mix(-0.8f, 0.86f, t);
        const float chest = std::sqrt(std::max(1.0f - std::pow((z + 0.42f) / 0.52f, 2.0f), 0.0f));
        const float high = std::max({chest * 0.98f, 0.36f + waist / r.y, z > 0.5f ? 0.56f : 0.0f});
        const float size = r.y * (0.09f + 0.03f * std::sin(t * 9.0f + 1.0f));
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, {0.0f, r.y * (high - 0.08f), z * r.z}, {0.0f, r.y * (high + 0.1f), z * r.z + r.z * 0.03f}, size, size * 0.65f), r.y * 0.07f);
    }
    // Ribs, the skin fallen in between them
    const float on = glm::smoothstep(-0.98f, -0.8f, p.z / r.z) * (1.0f - glm::smoothstep(-0.02f, 0.12f, p.z / r.z)) * glm::smoothstep(0.25f, 0.6f, m.x / r.x) *
                     (1.0f - glm::smoothstep(0.45f, 0.85f, p.y / r.y));
    const float bone = std::cos((p.z / r.z + 0.22f * p.y / r.y) / 0.13f * glm::two_pi<float>());
    d -= on * bone * r.y * 0.055f;
    // The breastbone's keel
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, {0.0f, -r.y * 0.82f, -r.z * 0.68f}, {0.0f, -r.y * 0.72f, -r.z * 0.1f}, r.y * 0.1f, r.y * 0.07f), r.y * 0.12f);
    return d;
}

float GiantTrunk::Organs(const glm::vec3& p) const
{
    const glm::vec3& r = m_radii;
    // Two long lungs, a heart between and below them, and a gut behind, all hung from the back
    const glm::vec3 m{std::abs(p.x), p.y, p.z};
    float d = Sdf::Ellipsoid(m - glm::vec3(r.x * 0.27f, r.y * 0.12f, -r.z * 0.3f), {r.x * 0.27f, r.y * 0.42f, r.z * 0.36f});
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(r.x * 0.06f, -r.y * 0.35f, -r.z * 0.18f), {r.x * 0.24f, r.y * 0.26f, r.z * 0.17f}), r.y * 0.05f);
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(-r.x * 0.05f, -r.y * 0.1f, r.z * 0.3f), {r.x * 0.4f, r.y * 0.36f, r.z * 0.28f}), r.y * 0.06f);
    const float coils = std::sin(p.x / r.x * 11.0f + 2.0f * std::sin(p.z / r.z * 9.0f)) * std::sin(p.z / r.z * 17.0f + p.y / r.y * 6.0f);
    d += glm::smoothstep(0.05f, 0.2f, p.z / r.z) * coils * r.y * 0.035f;
    for (const float z : {-0.42f, -0.1f, 0.28f})
    {
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, {0.0f, r.y * 0.78f, z * r.z}, {r.x * 0.1f * std::sin(z * 9.0f), r.y * 0.2f, z * r.z}, r.y * 0.09f, r.y * 0.12f), r.y * 0.1f);
    }
    return d;
}

float GiantTrunk::Husk(const glm::vec3& p) const
{
    const glm::vec3& r = m_radii;
    const glm::vec3 m{std::abs(p.x), p.y, p.z};
    // Its back, with a knob for every bone in it
    const float t = std::clamp(p.z / r.z, -0.95f, 1.0f);
    const float rib = 1.0f / static_cast<float>(m_ribs);
    float d = 1.0e9f;
    constexpr int kBack = 6;
    for (int k = 0; k < kBack; ++k)
    {
        const float a = glm::mix(-0.9f, 1.0f, static_cast<float>(k) / kBack);
        const float b = glm::mix(-0.9f, 1.0f, static_cast<float>(k + 1) / kBack);
        const auto at = [&](float z) { return glm::vec3(0.0f, r.y * (0.82f - 0.3f * z * z), z * r.z); };
        d = std::min(d, Sdf::RoundCone(p, at(a), at(b), r.y * (0.2f - 0.05f * std::max(a, 0.0f)), r.y * (0.2f - 0.05f * std::max(b, 0.0f))));
    }
    d -= glm::smoothstep(0.75f, 0.95f, p.y / (r.y * (1.0f - 0.3f * t * t))) * (0.5f + 0.5f * std::cos(t / (0.75f * rib) * glm::pi<float>())) * r.y * 0.09f;
    // Ribs, each its own length, out from it and round and under, the front ones meeting
    for (int k = 0; k < m_ribs; ++k)
    {
        const float u = (static_cast<float>(k) + 0.5f) * rib;
        const float z = glm::mix(-0.74f, 0.62f, u);
        const float size = std::sin(glm::mix(0.75f, 2.5f, u));
        const float thick = std::max(r.y * 0.085f, m_cell * 1.7f);
        const float lean = r.z * 0.2f;
        const float close = u < 0.62f ? 0.1f : glm::mix(0.35f, 0.75f, (u - 0.62f) / 0.38f);
        const float low = u < 0.62f ? -0.88f : glm::mix(-0.75f, -0.35f, (u - 0.62f) / 0.38f);
        const glm::vec3 at[] = {{0.0f, r.y * (0.8f - 0.3f * z * z), z * r.z},
                                {r.x * 0.62f * size, r.y * 0.72f, z * r.z + lean * 0.1f},
                                {r.x * 1.02f * size, r.y * 0.2f, z * r.z + lean * 0.4f},
                                {r.x * 0.88f * size, -r.y * 0.45f * size, z * r.z + lean * 0.75f},
                                {r.x * close * size, r.y * low * size, z * r.z + lean}};
        const float radius[] = {thick * 1.3f, thick * 1.05f, thick, thick * 0.95f, thick * (u < 0.62f ? 0.9f : 0.62f)};
        d = Sdf::SmoothUnion(d, Chain(m, at, radius, thick * 0.4f), thick * 0.5f);
    }
    // The breastbone they meet at
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, {0.0f, -r.y * 0.62f, -r.z * 0.62f}, {0.0f, -r.y * 0.9f, r.z * 0.12f}, r.y * 0.13f, r.y * 0.1f), r.y * 0.08f);
    // Its hips
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, r.y * 0.42f, r.z * 0.88f), {r.x * 0.55f, r.y * 0.34f, r.z * 0.17f}), r.y * 0.12f);
    // Skin still stretched between a few of them, up by its back
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - glm::vec3(0.0f, r.y * 0.62f, -r.z * 0.45f), {r.x * 0.72f, r.y * 0.2f, r.z * 0.42f}), r.y * 0.1f);
    return std::min(d, Organs(p));
}

float GiantTrunk::Sacs(const glm::vec3& p) const
{
    const glm::vec3& r = m_radii;
    float d = Sdf::RoundCone(p, {0.0f, r.y * 0.15f, -r.z * 0.8f}, {0.0f, r.y * 0.1f, r.z * 0.75f}, r.y * 0.36f, r.y * 0.28f);
    float veins = 0.0f;
    for (const Bag& bag : m_bags)
    {
        // Tight, and hardly joined, a crease between any two
        d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(p - bag.at, bag.radii), r.y * 0.07f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, bag.at, {0.0f, r.y * 0.12f, bag.at.z}, bag.radii.x * 0.5f, r.y * 0.2f), r.y * 0.1f);
    }
    // Vessels standing up on them
    const float n = Sdf::Fbm(p / (r.y * 0.42f), m_seed + 3u, 2) - 0.5f;
    veins = std::exp(-n * n * 900.0f);
    d -= veins * r.y * 0.035f;
    // Teats of it hanging
    for (size_t k = 0; k < m_bags.size(); k += 2)
    {
        const Bag& bag = m_bags[k];
        const glm::vec3 root = bag.at - glm::vec3(0.0f, bag.radii.y * 0.7f, 0.0f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, root, root - glm::vec3(bag.radii.x * 0.1f, bag.radii.y * 0.9f, 0.0f), bag.radii.x * 0.4f, std::max(bag.radii.x * 0.14f, m_cell * 1.4f)), r.y * 0.12f);
    }
    return d;
}

float GiantTrunk::Column(const glm::vec3& p) const
{
    const glm::vec3& r = m_radii;
    const glm::vec3 m{std::abs(p.x), p.y, p.z};
    // Hips, a long belly fallen in, and a chest bowed forward over it
    const glm::vec3 at[] = {{0.0f, -r.y * 0.66f, r.z * 0.05f}, {0.0f, -r.y * 0.28f, r.z * 0.2f}, {0.0f, r.y * 0.12f, r.z * 0.22f}, {0.0f, r.y * 0.5f, -r.z * 0.02f}, {0.0f, r.y * 0.78f, -r.z * 0.3f}};
    const float radius[] = {r.x * 0.86f, r.x * 0.6f, r.x * 0.62f, r.x * 0.98f, r.x * 0.62f};
    float d = Chain(p, at, radius, r.x * 0.4f);
    d = Sdf::SmoothUnion(d, Sdf::Ellipsoid(m - glm::vec3(r.x * 0.72f, r.y * 0.68f, 0.0f), {r.x * 0.46f, r.y * 0.15f, r.x * 0.46f}), r.x * 0.3f);
    // Its back's bones, from the hips to the neck
    for (int k = 0; k < 12; ++k)
    {
        const float t = static_cast<float>(k) / 11.0f;
        const float y = glm::mix(-0.6f, 0.86f, t);
        const float out = glm::mix(0.85f, 0.55f, std::exp(-std::pow((y + 0.05f) * 3.2f, 2.0f))) * r.x + (y > 0.3f ? (y - 0.3f) * -0.35f * r.z : r.z * 0.15f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, {0.0f, y * r.y, out}, {0.0f, y * r.y - r.x * 0.05f, out + r.x * 0.22f}, r.x * 0.16f, r.x * 0.08f), r.x * 0.1f);
    }
    // Ribs down the front and sides of the chest
    const float on = glm::smoothstep(0.12f, 0.3f, p.y / r.y) * (1.0f - glm::smoothstep(0.62f, 0.8f, p.y / r.y)) * glm::smoothstep(0.1f, 0.35f, m.x / r.x);
    d -= on * std::cos((p.y - 0.35f * m.x) / (r.y * 0.085f) * glm::two_pi<float>()) * r.x * 0.05f;
    // Skin hanging in folds from the hips
    const float angle = std::atan2(p.x, p.z);
    d -= (1.0f - glm::smoothstep(-0.8f, -0.45f, p.y / r.y)) * std::cos(angle * 11.0f + 2.0f * std::sin(angle * 3.0f)) * r.x * 0.05f;
    return d;
}

float GiantTrunk::Long(const glm::vec3& p) const
{
    const glm::vec3& r = m_radii;
    constexpr int kPlates = 9;
    float d = 1.0e9f;
    const auto middle = [&](float z) { return glm::vec3(0.0f, r.y * 0.35f * m_bend * std::cos(z * 2.4f), z * r.z); };
    for (int k = 0; k < kPlates; ++k)
    {
        const float z = (static_cast<float>(k) + 0.5f) / kPlates * 1.84f - 0.92f;
        const float size = 0.72f + 0.3f * std::sin((z + 1.0f) * 1.35f);
        const glm::vec3 c = middle(z);
        const float body = Sdf::Ellipsoid(p - c, {r.x * size, r.y * size, r.z * 0.15f});
        d = k == 0 ? body : Sdf::SmoothUnion(d, body, r.y * 0.12f);
        // A plate over the back of each, its edge standing out behind over the next
        const glm::vec3 m{std::abs(p.x), p.y, p.z};
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(m, c + glm::vec3(0.0f, r.y * 0.72f * size, r.z * 0.02f), c + glm::vec3(r.x * 0.95f * size, r.y * 0.25f * size, r.z * 0.1f), r.y * 0.24f, r.y * 0.17f), r.y * 0.1f);
    }
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, middle(-0.9f), middle(0.9f), r.y * 0.5f, r.y * 0.45f), r.y * 0.15f);
    // Two long tails
    const glm::vec3 m{std::abs(p.x), p.y, p.z};
    const glm::vec3 end = middle(0.9f);
    const glm::vec3 at[] = {end, end + glm::vec3(r.x * 0.7f, r.y * 0.9f, r.z * 0.22f), end + glm::vec3(r.x * 1.1f, r.y * 0.2f, r.z * 0.5f)};
    const float radius[] = {r.y * 0.36f, r.y * 0.24f, std::max(r.y * 0.09f, m_cell * 1.1f)};
    return Sdf::SmoothUnion(d, Chain(m, at, radius, r.y * 0.1f), r.y * 0.15f);
}

float GiantTrunk::Distance(const glm::vec3& p) const
{
    switch (m_kind)
    {
    case Kind::Torso:
        return Torso(p);
    case Kind::Husk:
        return Husk(p);
    case Kind::Sacs:
        return Sacs(p);
    case Kind::Column:
        return Column(p);
    case Kind::Long:
        return Long(p);
    default:
        return Sdf::Ellipsoid(p, m_radii);
    }
}

float GiantTrunk::Raw(const glm::vec3& p) const
{
    if (m_kind != Kind::Husk)
    {
        return 0.0f;
    }
    return 1.0f - glm::smoothstep(m_cell * 0.4f, m_cell * 2.2f, std::abs(Organs(p)));
}

GiantArm::GiantArm(const glm::vec3& at, const glm::vec3& in, float side, float length, float thickness, uint32_t seed) : inside(in), shoulder(at), thick(thickness)
{
    SeededRandom random(static_cast<uint64_t>(seed) * 0x9E3779B97F4A7C15ull + 77u);
    const float upper = length * random.Range(0.42f, 0.5f);
    const float fore = length * random.Range(0.42f, 0.5f);
    // Out and down and back to the elbow, in again to the wrist before its chest, and the hand let fall
    elbow = shoulder + glm::normalize(glm::vec3(side * random.Range(0.35f, 0.7f), -1.0f, random.Range(0.1f, 0.6f))) * upper;
    wrist = elbow + glm::normalize(glm::vec3(-side * random.Range(0.35f, 0.75f), random.Range(-0.35f, 0.25f), -1.0f)) * fore;
    const glm::vec3 down = glm::normalize(glm::vec3(-side * 0.15f, -1.0f, -0.3f));
    const glm::vec3 across = glm::normalize(glm::cross(down, glm::vec3(0.0f, 0.0f, 1.0f)));
    const float finger = length * random.Range(0.2f, 0.3f);
    for (int k = 0; k < 4; ++k)
    {
        const float spread = (static_cast<float>(k) - 1.5f) / 1.5f;
        Finger f;
        f.knuckle = wrist + down * thick * 2.2f + across * (spread * thick * 1.35f);
        f.joint = f.knuckle + glm::normalize(down + across * spread * 0.3f + glm::vec3(0.0f, 0.0f, -0.5f)) * finger * (0.5f - 0.06f * std::abs(spread));
        f.tip = f.joint + glm::normalize(down + glm::vec3(0.0f, 0.0f, 0.35f + 0.2f * random.Unit())) * finger * 0.55f;
        fingers.push_back(f);
    }
    Finger thumb;
    thumb.knuckle = wrist + down * thick * 0.8f + across * (side * thick * 1.2f);
    thumb.joint = thumb.knuckle + glm::normalize(down + across * side * 0.9f) * finger * 0.35f;
    thumb.tip = thumb.joint + down * finger * 0.35f;
    fingers.push_back(thumb);
    low = glm::min(glm::min(inside, shoulder), glm::min(elbow, wrist));
    high = glm::max(glm::max(inside, shoulder), glm::max(elbow, wrist));
    for (const Finger& f : fingers)
    {
        low = glm::min(low, glm::min(f.joint, f.tip));
        high = glm::max(high, glm::max(f.joint, f.tip));
    }
    low -= glm::vec3(thick * 2.6f);
    high += glm::vec3(thick * 2.6f);
}

float GiantArm::Distance(const glm::vec3& p) const
{
    float d = Sdf::RoundCone(p, inside, shoulder, thick * 1.7f, thick * 1.35f);
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, shoulder, glm::mix(shoulder, elbow, 0.55f), thick * 1.3f, thick * 0.78f), thick * 0.3f);
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::mix(shoulder, elbow, 0.5f), elbow, thick * 0.78f, thick * 0.82f), thick * 0.3f);
    d = Sdf::SmoothUnion(d, glm::length(p - elbow) - thick * 1.05f, thick * 0.25f);
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, elbow, glm::mix(elbow, wrist, 0.3f), thick * 0.85f, thick * 0.95f), thick * 0.2f);
    d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, glm::mix(elbow, wrist, 0.3f), wrist, thick * 0.95f, thick * 0.55f), thick * 0.3f);
    for (const Finger& f : fingers)
    {
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, wrist, f.knuckle, thick * 0.55f, thick * 0.42f), thick * 0.25f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, f.knuckle, f.joint, thick * 0.44f, thick * 0.35f), thick * 0.1f);
        d = Sdf::SmoothUnion(d, glm::length(p - f.joint) - thick * 0.42f, thick * 0.1f);
        d = Sdf::SmoothUnion(d, Sdf::RoundCone(p, f.joint, f.tip, thick * 0.35f, thick * 0.2f), thick * 0.08f);
    }
    return d;
}

} // namespace pred
