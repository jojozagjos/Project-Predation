#include "Game/World/Meadow.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace Meadow
{
namespace
{
constexpr float kTau = glm::two_pi<float>();
const glm::vec3 kUp{0.0f, 1.0f, 0.0f};

struct Dice
{
    uint32_t state;
    float Unit()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    }
    float Range(float a, float b) { return a + (b - a) * Unit(); }
};

uint32_t Paint(const glm::vec3& c)
{
    const auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return channel(c.r) | (channel(c.g) << 8) | (channel(c.b) << 16) | 0xFF000000u;
}

struct Maker
{
    MeshData mesh;

    // `across` a leaf from one edge to the other, 0 to 1
    uint32_t Point(const glm::vec3& at, const glm::vec3& normal, const glm::vec3& colour, float across = 0.5f)
    {
        // Lit mostly as the ground it stands on is
        const glm::vec3 n = glm::normalize(normal + kUp * 0.8f);
        const float down = 1.0f - std::clamp(at.y, 0.0f, 1.0f);
        mesh.vertices.push_back(MeshVertex{at, n, {across, down * 0.499f}, Paint(colour)});
        return static_cast<uint32_t>(mesh.vertices.size() - 1);
    }
    void Triangle(uint32_t a, uint32_t b, uint32_t c) { mesh.indices.insert(mesh.indices.end(), {a, b, c}); }

    // A leaf or a petal: narrow at its foot, widest `belly` along, to a point
    void Leaf(const glm::vec3& foot, const glm::vec3& middle, const glm::vec3& tip, const glm::vec3& side, float wide, const glm::vec3& low, const glm::vec3& high, bool blunt = false)
    {
        const glm::vec3 normal = glm::normalize(glm::cross(side, tip - foot) + glm::vec3(0.0f, 1.0e-4f, 0.0f));
        const uint32_t a = Point(foot - side * wide * 0.3f, normal, low, 0.0f);
        const uint32_t b = Point(foot + side * wide * 0.3f, normal, low, 1.0f);
        const uint32_t c = Point(middle - side * wide * 0.5f, normal, glm::mix(low, high, 0.6f), 0.0f);
        const uint32_t d = Point(middle + side * wide * 0.5f, normal, glm::mix(low, high, 0.6f), 1.0f);
        Triangle(a, b, c);
        Triangle(b, d, c);
        if (blunt)
        {
            const uint32_t e = Point(tip - side * wide * 0.3f, normal, high, 0.0f);
            const uint32_t f = Point(tip + side * wide * 0.3f, normal, high, 1.0f);
            Triangle(c, d, e);
            Triangle(d, f, e);
            return;
        }
        Triangle(c, d, Point(tip, normal, high));
    }

    // Three-sided, from one place to another through a bow
    glm::vec3 Stem(const glm::vec3& foot, const glm::vec3& top, const glm::vec3& bow, float thick, const glm::vec3& colour, int steps = 3)
    {
        uint32_t before[3]{};
        for (int s = 0; s <= steps; ++s)
        {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            const glm::vec3 at = glm::mix(foot, top, t) + bow * (4.0f * t * (1.0f - t));
            uint32_t ring[3];
            for (int k = 0; k < 3; ++k)
            {
                const float a = kTau * static_cast<float>(k) / 3.0f;
                const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
                ring[k] = Point(at + out * thick * (1.0f - 0.35f * t), out, colour);
            }
            for (int k = 0; s > 0 && k < 3; ++k)
            {
                const int n = (k + 1) % 3;
                Triangle(before[k], before[n], ring[k]);
                Triangle(before[n], ring[n], ring[k]);
            }
            std::copy(std::begin(ring), std::end(ring), std::begin(before));
        }
        return glm::normalize(top - foot - bow * 2.0f);
    }

    // A small dome, `sides` round it
    void Dome(const glm::vec3& at, const glm::vec3& along, float wide, float high, int sides, const glm::vec3& rim, const glm::vec3& crown)
    {
        const glm::vec3 side = glm::normalize(glm::cross(along, std::abs(along.y) < 0.9f ? kUp : glm::vec3(1.0f, 0.0f, 0.0f)));
        const glm::vec3 other = glm::cross(side, along);
        const uint32_t top = Point(at + along * high, along, crown);
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (int k = 0; k < sides; ++k)
        {
            const float a = kTau * static_cast<float>(k) / static_cast<float>(sides);
            const glm::vec3 out = side * std::cos(a) + other * std::sin(a);
            Point(at + out * wide, out + along * 0.5f, rim);
        }
        for (int k = 0; k < sides; ++k)
        {
            Triangle(top, first + static_cast<uint32_t>(k), first + static_cast<uint32_t>((k + 1) % sides));
        }
    }
};

const glm::vec3 kStalk{0.13f, 0.26f, 0.07f};
const glm::vec3 kLeafLow{0.07f, 0.17f, 0.035f};
const glm::vec3 kLeafHigh{0.17f, 0.33f, 0.09f};

void Leaves(Maker& m, Dice& dice, int count, float reach, float high, float wide)
{
    for (int i = 0; i < count; ++i)
    {
        const float a = kTau * (static_cast<float>(i) + dice.Unit() * 0.7f) / static_cast<float>(count);
        const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
        const glm::vec3 side{-out.z, 0.0f, out.x};
        const float r = reach * dice.Range(0.7f, 1.1f);
        const float h = high * dice.Range(0.6f, 1.1f);
        m.Leaf(out * 0.02f, out * r * 0.45f + kUp * h * 0.8f, out * r + kUp * h * dice.Range(0.5f, 1.0f), side, wide, kLeafLow, kLeafHigh);
    }
}
} // namespace

MeshData Tuft(uint32_t seed)
{
    Maker m;
    Dice dice{seed * 2654435761u + 0x51F3u};
    constexpr int kBlades = 32;
    for (int i = 0; i < kBlades; ++i)
    {
        const float a = dice.Unit() * kTau;
        const float r = std::sqrt(dice.Unit()) * 0.46f;
        const glm::vec3 foot{std::cos(a) * r, 0.0f, std::sin(a) * r};
        const float high = dice.Range(0.32f, 1.0f) * (1.0f - 0.35f * r);
        const float over = a + dice.Range(-0.9f, 0.9f);
        const glm::vec3 lean = glm::vec3(std::cos(over), 0.0f, std::sin(over)) * (high * dice.Range(0.12f, 0.55f));
        const float turn = over + glm::half_pi<float>() + dice.Range(-0.7f, 0.7f);
        const glm::vec3 side{std::cos(turn), 0.0f, std::sin(turn)};
        m.Leaf(foot, foot + kUp * high * 0.56f + lean * 0.32f, foot + kUp * high + lean, side, dice.Range(0.016f, 0.031f),
               glm::vec3(0.0f, 0.0f, dice.Range(0.25f, 0.75f)), glm::vec3(0.0f, 0.0f, 0.6f));
    }
    return std::move(m.mesh);
}

MeshData Flower(int kind, uint32_t seed)
{
    Maker m;
    Dice dice{seed * 2654435761u + static_cast<uint32_t>(kind) * 0x9E37u + 0x77A1u};
    const auto stems = [&](int count, float spread, float low, float high, auto&& head)
    {
        for (int i = 0; i < count; ++i)
        {
            const float a = kTau * (static_cast<float>(i) + dice.Unit() * 0.6f) / static_cast<float>(count);
            const glm::vec3 out{std::cos(a), 0.0f, std::sin(a)};
            const float h = dice.Range(low, high);
            const float r = spread * dice.Range(0.35f, 1.0f);
            const glm::vec3 top = out * r + kUp * h;
            const glm::vec3 along = m.Stem(out * 0.03f, top, out * (-0.14f * r), 0.009f, kStalk);
            head(top, along, out);
        }
    };
    if (kind == 0) // Daisies
    {
        Leaves(m, dice, 6, 0.2f, 0.26f, 0.07f);
        stems(4, 0.36f, 0.6f, 0.95f, [&](const glm::vec3& top, const glm::vec3& along, const glm::vec3& out)
        {
            const glm::vec3 face = glm::normalize(along + out * 0.35f);
            const glm::vec3 u = glm::normalize(glm::cross(face, glm::vec3(out.z, 0.0f, -out.x) + kUp * 0.01f));
            const glm::vec3 v = glm::cross(face, u);
            const float wide = dice.Range(0.075f, 0.095f);
            constexpr int kPetals = 11;
            for (int p = 0; p < kPetals; ++p)
            {
                const float a = kTau * static_cast<float>(p) / static_cast<float>(kPetals);
                const glm::vec3 way = u * std::cos(a) + v * std::sin(a);
                const glm::vec3 side = glm::cross(face, way);
                m.Leaf(top + way * 0.016f, top + way * wide * 0.65f + face * 0.008f, top + way * wide - face * 0.004f, side, wide * 0.46f, {0.62f, 0.63f, 0.58f}, {0.84f, 0.84f, 0.81f}, true);
            }
            m.Dome(top + face * 0.002f, face, 0.028f, 0.018f, 7, {0.62f, 0.34f, 0.02f}, {0.85f, 0.55f, 0.05f});
        });
    }
    else if (kind == 1) // Lupins
    {
        Leaves(m, dice, 9, 0.3f, 0.34f, 0.075f);
        stems(3, 0.2f, 0.75f, 1.0f, [&](const glm::vec3& top, const glm::vec3& along, const glm::vec3&)
        {
            // Florets up the spike, each ring smaller and paler than the one under it
            constexpr int kRings = 9;
            for (int r = 0; r < kRings; ++r)
            {
                const float t = static_cast<float>(r) / static_cast<float>(kRings - 1);
                const glm::vec3 at = top - along * (0.5f * (1.0f - t));
                const float out = glm::mix(0.062f, 0.016f, t);
                const glm::vec3 low = glm::mix(glm::vec3(0.23f, 0.13f, 0.5f), glm::vec3(0.22f, 0.24f, 0.3f), t * t);
                for (int k = 0; k < 5; ++k)
                {
                    const float a = kTau * (static_cast<float>(k) + (r % 2 == 0 ? 0.0f : 0.5f)) / 5.0f;
                    const glm::vec3 way{std::cos(a), 0.0f, std::sin(a)};
                    const glm::vec3 side{-way.z, 0.0f, way.x};
                    m.Leaf(at + way * 0.006f, at + way * out * 0.7f + kUp * 0.018f, at + way * out - kUp * 0.012f, side, out * 0.85f, low, low * 1.6f, true);
                }
            }
        });
    }
    else if (kind == 2) // Cow parsley
    {
        Leaves(m, dice, 10, 0.34f, 0.22f, 0.05f);
        stems(3, 0.26f, 0.62f, 0.88f, [&](const glm::vec3& top, const glm::vec3&, const glm::vec3&)
        {
            constexpr int kRays = 8;
            const float wide = dice.Range(0.1f, 0.14f);
            for (int r = 0; r < kRays; ++r)
            {
                const float a = kTau * static_cast<float>(r) / static_cast<float>(kRays - 1);
                const float far = r == kRays - 1 ? 0.0f : wide;
                const glm::vec3 end = top + glm::vec3(std::cos(a) * far, 0.1f - 0.1f * far, std::sin(a) * far);
                m.Stem(top, end, -kUp * 0.012f, 0.0035f, kStalk, 1);
                for (int f = 0; f < 4; ++f)
                {
                    const float b = kTau * (static_cast<float>(f) + dice.Unit() * 0.5f) / 4.0f;
                    const float away = f == 0 ? 0.0f : 0.026f;
                    m.Dome(end + glm::vec3(std::cos(b) * away, 0.0f, std::sin(b) * away), kUp, 0.016f, 0.012f, 5, {0.55f, 0.55f, 0.44f}, {0.82f, 0.82f, 0.72f});
                }
            }
        });
    }
    else // Poppies
    {
        Leaves(m, dice, 9, 0.26f, 0.3f, 0.045f);
        stems(4, 0.34f, 0.55f, 0.95f, [&](const glm::vec3& top, const glm::vec3& along, const glm::vec3& out)
        {
            if (dice.Unit() < 0.22f)
            {
                m.Dome(top - along * 0.01f, along, 0.02f, 0.045f, 6, {0.13f, 0.24f, 0.09f}, {0.2f, 0.32f, 0.13f});
                m.Dome(top - along * 0.01f, -along, 0.02f, 0.02f, 6, {0.13f, 0.24f, 0.09f}, {0.1f, 0.2f, 0.07f});
                return;
            }
            const glm::vec3 face = glm::normalize(along + out * 0.2f);
            const glm::vec3 u = glm::normalize(glm::cross(face, glm::vec3(out.z, 0.0f, -out.x) + kUp * 0.01f));
            const glm::vec3 v = glm::cross(face, u);
            const float wide = dice.Range(0.075f, 0.1f);
            constexpr int kPetals = 6;
            for (int p = 0; p < kPetals; ++p)
            {
                const float a = kTau * static_cast<float>(p) / static_cast<float>(kPetals);
                const glm::vec3 way = u * std::cos(a) + v * std::sin(a);
                const glm::vec3 side = glm::cross(face, way);
                const float cup = p % 2 == 0 ? 0.075f : 0.06f;
                m.Leaf(top, top + way * wide * 0.75f + face * cup * 0.45f, top + way * wide * 0.92f + face * cup, side, wide * 1.15f, {0.2f, 0.02f, 0.01f}, {0.72f, 0.11f, 0.03f}, true);
            }
            m.Dome(top + face * 0.012f, face, 0.018f, 0.022f, 6, {0.03f, 0.03f, 0.025f}, {0.12f, 0.16f, 0.07f});
        });
    }
    return std::move(m.mesh);
}

} // namespace Meadow

} // namespace pred
