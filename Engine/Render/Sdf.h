#pragma once

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

// Signed distances to simple shapes, the ways of blending them, and a little noise
namespace pred::Sdf
{
inline float SignOf(float value)
{
    return value > 0.0f ? 1.0f : (value < 0.0f ? -1.0f : 0.0f);
}

// A cone with rounded ends
inline float RoundCone(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, float r1, float r2)
{
    const glm::vec3 ba = b - a;
    const float l2 = glm::dot(ba, ba);
    if (l2 < 1e-10f)
    {
        return glm::length(p - a) - std::max(r1, r2);
    }
    const float rr = r1 - r2;
    const float a2 = l2 - rr * rr;
    const float il2 = 1.0f / l2;
    const glm::vec3 pa = p - a;
    const float y = glm::dot(pa, ba);
    const float z = y - l2;
    const glm::vec3 xv = pa * l2 - ba * y;
    const float x2 = glm::dot(xv, xv);
    const float y2 = y * y * l2;
    const float z2 = z * z * l2;
    const float k = SignOf(rr) * rr * rr * x2;
    if (SignOf(z) * a2 * z2 > k)
    {
        return std::sqrt(x2 + z2) * il2 - r2;
    }
    if (SignOf(y) * a2 * y2 < k)
    {
        return std::sqrt(x2 + y2) * il2 - r1;
    }
    return (std::sqrt(std::max(x2 * a2 * il2, 0.0f)) + y * rr) * il2 - r1;
}

// An ellipsoid's distance, near enough
inline float Ellipsoid(const glm::vec3& local, const glm::vec3& radii)
{
    const float k0 = glm::length(local / radii);
    const float k1 = glm::length(local / (radii * radii));
    if (k1 < 1e-8f)
    {
        return -std::min({radii.x, radii.y, radii.z});
    }
    return k0 * (k0 - 1.0f) / k1;
}

// Blends two shapes into one over a distance k
inline float SmoothUnion(float a, float b, float k)
{
    if (k <= 0.0f)
    {
        return std::min(a, b);
    }
    const float h = std::max(k - std::abs(a - b), 0.0f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}

inline float SmoothCut(float body, float cut, float k)
{
    return -SmoothUnion(-body, cut, k);
}

// A body drawn through slices across it, each its own width, height above and below its widest, and squareness (2 an ellipse)
struct Loft
{
    struct Slice
    {
        glm::vec3 centre{0.0f};
        float wide = 0.1f;
        float over = 0.1f;
        float under = 0.1f;
        float square = 2.0f;
    };
    std::vector<Slice> slices;
    // How far its rounded ends stand out past the first and the last
    float capStart = 0.0f;
    float capEnd = 0.0f;

    void Add(const glm::vec3& centre, float wide, float over, float under, float square = 2.0f)
    {
        slices.push_back({centre, std::max(wide, 1e-4f), std::max(over, 1e-4f), std::max(under, 1e-4f), square});
    }

    // `axis`: every slice square to it, for one that runs straight. Nought, each square to the way it runs there
    void Finish(const glm::vec3& upHint, const glm::vec3& axis = glm::vec3(0.0f))
    {
        const size_t n = slices.size();
        m_along.resize(n);
        m_up.resize(n);
        m_side.resize(n);
        m_run.resize(n);
        m_rate.resize(n);
        m_steep.resize(n);
        for (size_t i = 0; i < n; ++i)
        {
            const size_t before = i > 0 ? i - 1 : 0;
            const size_t after = std::min(i + 1, n - 1);
            m_run[i] = (slices[after].centre - slices[before].centre) / static_cast<float>(std::max<size_t>(after - before, 1));
            glm::vec3 along = glm::length(axis) > 0.5f ? axis : m_run[i];
            along = glm::length(along) > 1e-7f ? glm::normalize(along) : glm::vec3(0.0f, 0.0f, 1.0f);
            glm::vec3 up = upHint - along * glm::dot(upHint, along);
            up = glm::length(up) > 1e-4f ? glm::normalize(up)
                                         : glm::normalize(glm::cross(along, std::abs(along.x) < 0.8f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f)));
            m_along[i] = along;
            m_up[i] = up;
            m_side[i] = glm::cross(up, along);
            const auto eased = [&](float Slice::*of)
            {
                const float a = slices[i].*of - slices[before].*of;
                const float b = slices[after].*of - slices[i].*of;
                return i == 0 || i + 1 == n || a * b <= 0.0f ? 0.0f : 2.0f * a * b / (a + b);
            };
            m_rate[i] = {eased(&Slice::wide), eased(&Slice::over), eased(&Slice::under), eased(&Slice::square)};
        }
        for (size_t i = 0; i < n; ++i)
        {
            const size_t before = i > 0 ? i - 1 : 0;
            const size_t after = std::min(i + 1, n - 1);
            const float length = std::max(glm::distance(slices[after].centre, slices[before].centre), 1e-5f);
            const float change = std::max({std::abs(slices[after].wide - slices[before].wide), std::abs(slices[after].over - slices[before].over),
                                           std::abs(slices[after].under - slices[before].under)});
            const float slope = std::min(change / length, 2.0f);
            m_steep[i] = 1.0f / std::sqrt(1.0f + slope * slope);
        }
    }

    // Where along it a point is, in slices (0 the first). Below nought or past the last, off its end by `past`
    float Where(const glm::vec3& p, float& past) const
    {
        past = 0.0f;
        const size_t n = slices.size();
        float d = glm::dot(p - slices[0].centre, m_along[0]);
        if (d < 0.0f)
        {
            past = -d;
            return 0.0f;
        }
        for (size_t i = 0; i + 1 < n; ++i)
        {
            const float next = glm::dot(p - slices[i + 1].centre, m_along[i + 1]);
            if (next < 0.0f)
            {
                return static_cast<float>(i) + d / std::max(d - next, 1e-7f);
            }
            d = next;
        }
        past = d;
        return static_cast<float>(n - 1);
    }

    // Its slice there, drawn smoothly through those either side
    Slice At(float where) const
    {
        const size_t n = slices.size();
        const size_t i = std::min(static_cast<size_t>(std::max(where, 0.0f)), n - 1);
        if (i + 1 >= n)
        {
            return slices[n - 1];
        }
        const float t = where - static_cast<float>(i);
        const float h01 = t * t * (3.0f - 2.0f * t);
        const float h00 = 1.0f - h01;
        const float h10 = t * (1.0f - t) * (1.0f - t);
        const float h11 = t * t * (t - 1.0f);
        const Slice& a = slices[i];
        const Slice& b = slices[i + 1];
        const std::array<float, 4>& ra = m_rate[i];
        const std::array<float, 4>& rb = m_rate[i + 1];
        Slice s;
        s.centre = a.centre * h00 + b.centre * h01 + m_run[i] * h10 + m_run[i + 1] * h11;
        s.wide = a.wide * h00 + b.wide * h01 + ra[0] * h10 + rb[0] * h11;
        s.over = a.over * h00 + b.over * h01 + ra[1] * h10 + rb[1] * h11;
        s.under = a.under * h00 + b.under * h01 + ra[2] * h10 + rb[2] * h11;
        s.square = a.square * h00 + b.square * h01 + ra[3] * h10 + rb[3] * h11;
        return s;
    }

    // A point on its outside there, `round` from the top (0) to the underside (pi), `out` of the way out to it
    glm::vec3 On(float where, float round, float out = 1.0f) const
    {
        const Slice s = At(where);
        glm::vec3 side;
        glm::vec3 up;
        Frame(where, side, up);
        const float high = std::cos(round);
        return s.centre + side * (std::sin(round) * s.wide * out) + up * (high * (high > 0.0f ? s.over : s.under) * out);
    }

    float Distance(const glm::vec3& p) const
    {
        float past = 0.0f;
        const float where = Where(p, past);
        const Slice s = At(where);
        glm::vec3 side;
        glm::vec3 up;
        Frame(where, side, up);
        const glm::vec3 off = p - s.centre;
        const float x = std::abs(glm::dot(off, side));
        const float high = glm::dot(off, up);
        const float ry = high > 0.0f ? s.over : s.under;
        const float a = x / s.wide;
        const float b = std::abs(high) / ry;
        float q;
        float gx;
        float gy;
        if (std::abs(s.square - 2.0f) < 1e-3f)
        {
            q = std::sqrt(a * a + b * b);
            const float by = 1.0f / std::max(q, 1e-5f);
            gx = a * by / s.wide;
            gy = b * by / ry;
        }
        else
        {
            const float e = s.square;
            const float ae = std::pow(std::max(a, 1e-6f), e - 1.0f);
            const float be = std::pow(std::max(b, 1e-6f), e - 1.0f);
            q = std::pow(ae * a + be * b, 1.0f / e);
            const float by = std::pow(std::max(q, 1e-5f), 1.0f - e);
            gx = ae * by / s.wide;
            gy = be * by / ry;
        }
        const float least = std::min({s.wide, s.over, s.under});
        if (q < 0.02f && past <= 0.0f)
        {
            return -least;
        }
        const size_t i = std::min(static_cast<size_t>(where), slices.size() - 1);
        const size_t j = std::min(i + 1, slices.size() - 1);
        const float steep = m_steep[i] + (m_steep[j] - m_steep[i]) * (where - static_cast<float>(i));
        if (past <= 0.0f)
        {
            return (q - 1.0f) / std::max(std::sqrt(gx * gx + gy * gy), 1e-5f) * steep;
        }
        const float cap = where <= 0.0f ? capStart : capEnd;
        if (cap <= 1e-5f)
        {
            const float out = (q - 1.0f) / std::max(std::sqrt(gx * gx + gy * gy), 1e-5f);
            return out > 0.0f ? std::sqrt(out * out + past * past) : past;
        }
        const float z = past / cap;
        const float k = std::sqrt(q * q + z * z);
        const float gz = z / (k * cap);
        const float across = q / k;
        return (k - 1.0f) / std::max(std::sqrt((gx * gx + gy * gy) * across * across + gz * gz), 1e-5f) * steep;
    }

private:
    void Frame(float where, glm::vec3& side, glm::vec3& up) const
    {
        const size_t i = std::min(static_cast<size_t>(std::max(where, 0.0f)), slices.size() - 1);
        const size_t j = std::min(i + 1, slices.size() - 1);
        const float t = where - static_cast<float>(i);
        side = m_side[i] + (m_side[j] - m_side[i]) * t;
        up = m_up[i] + (m_up[j] - m_up[i]) * t;
        side /= std::max(glm::length(side), 1e-6f);
        up /= std::max(glm::length(up), 1e-6f);
    }

    std::vector<glm::vec3> m_along;
    std::vector<glm::vec3> m_up;
    std::vector<glm::vec3> m_side;
    std::vector<glm::vec3> m_run;
    std::vector<std::array<float, 4>> m_rate;
    std::vector<float> m_steep;
};

inline float Hash(int x, int y, int z, uint32_t seed)
{
    uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u ^
                 static_cast<uint32_t>(z) * 83492791u ^ seed * 2654435761u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
}

inline float ValueNoise(const glm::vec3& p, uint32_t seed)
{
    const glm::vec3 f = glm::floor(p);
    const glm::vec3 t = p - f;
    const glm::vec3 u = t * t * (3.0f - 2.0f * t);
    const int x = static_cast<int>(f.x);
    const int y = static_cast<int>(f.y);
    const int z = static_cast<int>(f.z);
    const auto lerp = [](float a, float b, float s) { return a + (b - a) * s; };
    const float x00 = lerp(Hash(x, y, z, seed), Hash(x + 1, y, z, seed), u.x);
    const float x10 = lerp(Hash(x, y + 1, z, seed), Hash(x + 1, y + 1, z, seed), u.x);
    const float x01 = lerp(Hash(x, y, z + 1, seed), Hash(x + 1, y, z + 1, seed), u.x);
    const float x11 = lerp(Hash(x, y + 1, z + 1, seed), Hash(x + 1, y + 1, z + 1, seed), u.x);
    return lerp(lerp(x00, x10, u.y), lerp(x01, x11, u.y), u.z);
}

inline float Fbm(const glm::vec3& p, uint32_t seed, int octaves)
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    float total = 0.0f;
    glm::vec3 q = p;
    for (int i = 0; i < octaves; ++i)
    {
        sum += ValueNoise(q, seed + static_cast<uint32_t>(i) * 101u) * amplitude;
        total += amplitude;
        amplitude *= 0.5f;
        q *= 2.07f;
    }
    return sum / total;
}

} // namespace pred::Sdf
