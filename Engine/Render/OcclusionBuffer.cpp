#include "Engine/Render/OcclusionBuffer.h"

#include "Engine/Core/Math.h"

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
constexpr float kNearest = 0.05f;
} // namespace

void OcclusionBuffer::Begin(const glm::mat4& view, const glm::mat4& projection)
{
    const glm::mat4 own = glm::inverse(view);
    m_right = glm::vec3(own[0]);
    m_up = glm::vec3(own[1]);
    m_forward = -glm::vec3(own[2]);
    m_eye = glm::vec3(own[3]);
    m_wide = 1.0f / projection[0][0];
    m_tall = 1.0f / projection[1][1];
    m_faces = 0;
    m_near.fill(0.0f);
}

void OcclusionBuffer::Add(const glm::vec3& low, const glm::vec3& high)
{
    // The eye in it: nothing of it is seen
    if (glm::all(glm::greaterThan(m_eye, low)) && glm::all(glm::lessThan(m_eye, high)))
    {
        return;
    }
    for (int axis = 0; axis < 3; ++axis)
    {
        const bool above = m_eye[axis] > high[axis];
        if (!above && m_eye[axis] >= low[axis])
        {
            continue;
        }
        const int a = (axis + 1) % 3;
        const int b = (axis + 2) % 3;
        std::array<glm::vec3, 4> corners;
        for (int k = 0; k < 4; ++k)
        {
            corners[static_cast<size_t>(k)][axis] = above ? high[axis] : low[axis];
            corners[static_cast<size_t>(k)][a] = k == 0 || k == 3 ? low[a] : high[a];
            corners[static_cast<size_t>(k)][b] = k < 2 ? low[b] : high[b];
        }
        glm::vec3 normal{0.0f};
        normal[axis] = 1.0f;
        Face(corners, normal);
    }
}

void OcclusionBuffer::Open(const glm::vec3& low, const glm::vec3& high)
{
    float x0 = 1.0e9f;
    float x1 = -1.0e9f;
    float y0 = 1.0e9f;
    float y1 = -1.0e9f;
    float nearest = 1.0e9f;
    for (int k = 0; k < 8; ++k)
    {
        const glm::vec3 from = glm::vec3((k & 1) != 0 ? high.x : low.x, (k & 2) != 0 ? high.y : low.y, (k & 4) != 0 ? high.z : low.z) - m_eye;
        const float ahead = glm::dot(from, m_forward);
        // Near enough to have pixels of its own
        if (ahead < 4.0f)
        {
            return;
        }
        const float x = (glm::dot(from, m_right) / (ahead * m_wide) * 0.5f + 0.5f) * kWidth;
        const float y = (0.5f - glm::dot(from, m_up) / (ahead * m_tall) * 0.5f) * kHeight;
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
        nearest = std::min(nearest, ahead);
    }
    constexpr float kEnough = 1.5f;
    if ((x1 - x0 > kEnough && y1 - y0 > kEnough) || x1 < 0.0f || y1 < 0.0f || x0 >= kWidth || y0 >= kHeight)
    {
        return;
    }
    // Not where something stands well before it
    const float before = 1.0f / std::max(nearest - 1.0f, kNearest);
    for (int y = std::max(static_cast<int>(y0), 0); y <= std::min(static_cast<int>(y1), kHeight - 1); ++y)
    {
        float* row = &m_near[static_cast<size_t>(y) * kWidth];
        for (int x = std::max(static_cast<int>(x0), 0); x <= std::min(static_cast<int>(x1), kWidth - 1); ++x)
        {
            row[x] = row[x] <= before ? 0.0f : row[x];
        }
    }
}

void OcclusionBuffer::Face(const std::array<glm::vec3, 4>& corners, const glm::vec3& normal)
{
    // Seen from the eye: across, up and ahead, cut off just before it
    std::array<glm::vec3, 4> seen;
    for (size_t k = 0; k < 4; ++k)
    {
        const glm::vec3 from = corners[k] - m_eye;
        seen[k] = {glm::dot(from, m_right), glm::dot(from, m_up), glm::dot(from, m_forward)};
    }
    std::array<glm::vec2, 8> points;
    size_t count = 0;
    for (size_t k = 0; k < 4; ++k)
    {
        const glm::vec3& p = seen[k];
        const glm::vec3& q = seen[(k + 1) % 4];
        const auto put = [&](const glm::vec3& v)
        {
            points[count++] = {(v.x / (v.z * m_wide) * 0.5f + 0.5f) * kWidth, (0.5f - v.y / (v.z * m_tall) * 0.5f) * kHeight};
        };
        if (p.z >= kNearest)
        {
            put(p);
        }
        if ((p.z >= kNearest) != (q.z >= kNearest))
        {
            put(p + (q - p) * ((kNearest - p.z) / (q.z - p.z)));
        }
    }
    if (count < 3)
    {
        return;
    }
    const float off = glm::dot(normal, corners[0] - m_eye);
    if (std::abs(off) < 1.0e-4f)
    {
        return;
    }
    // One over how far ahead it is, which goes evenly across the picture
    const float acrossX = glm::dot(normal, m_right) * m_wide * 2.0f / kWidth / off;
    const float acrossY = -glm::dot(normal, m_up) * m_tall * 2.0f / kHeight / off;
    const float corner = (glm::dot(normal, m_forward) - glm::dot(normal, m_right) * m_wide + glm::dot(normal, m_up) * m_tall) / off;

    float top = 1.0e9f;
    float bottom = -1.0e9f;
    for (size_t k = 0; k < count; ++k)
    {
        top = std::min(top, points[k].y);
        bottom = std::max(bottom, points[k].y);
    }
    const int from = std::max(static_cast<int>(std::ceil(std::max(top, -1.0f) - 0.5f)), 0);
    const int to = std::min(static_cast<int>(std::floor(std::min(bottom, kHeight + 1.0f) - 0.5f)), kHeight - 1);
    bool any = false;
    for (int y = from; y <= to; ++y)
    {
        const float at = static_cast<float>(y) + 0.5f;
        float left = 1.0e9f;
        float right = -1.0e9f;
        for (size_t k = 0; k < count; ++k)
        {
            const glm::vec2& p = points[k];
            const glm::vec2& q = points[(k + 1) % count];
            if ((p.y <= at) != (q.y <= at))
            {
                const float x = p.x + (q.x - p.x) * ((at - p.y) / (q.y - p.y));
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
        const int x0 = std::max(static_cast<int>(std::ceil(std::clamp(left, -1.0f, kWidth + 1.0f) - 0.5f)), 0);
        const int x1 = std::min(static_cast<int>(std::floor(std::clamp(right, -1.0f, kWidth + 1.0f) - 0.5f)), kWidth - 1);
        float* row = &m_near[static_cast<size_t>(y) * kWidth];
        const float start = corner + acrossY * at + acrossX * 0.5f;
        for (int x = x0; x <= x1; ++x)
        {
            row[x] = std::max(row[x], start + acrossX * static_cast<float>(x));
        }
        any = any || x1 >= x0;
    }
    m_faces += any ? 1 : 0;
}

bool OcclusionBuffer::Covered(float x0, float x1, float y0, float y1, float nearest) const
{
    // A pixel more each way
    const int left = std::max(static_cast<int>(std::floor(std::max(x0, -2.0f))) - 1, 0);
    const int right = std::min(static_cast<int>(std::floor(std::min(x1, kWidth + 2.0f))) + 1, kWidth - 1);
    const int top = std::max(static_cast<int>(std::floor(std::max(y0, -2.0f))) - 1, 0);
    const int bottom = std::min(static_cast<int>(std::floor(std::min(y1, kHeight + 2.0f))) + 1, kHeight - 1);
    if (left > right || top > bottom)
    {
        return false;
    }
    const float behind = 1.0f / nearest;
    for (int y = top; y <= bottom; ++y)
    {
        const float* row = &m_near[static_cast<size_t>(y) * kWidth];
        for (int x = left; x <= right; ++x)
        {
            if (row[x] <= behind)
            {
                return false;
            }
        }
    }
    return true;
}

float OcclusionBuffer::Deepest(float x0, float x1, float y0, float y1) const
{
    // A pixel more each way
    const int left = std::clamp(static_cast<int>(std::floor(x0 * kWidth)) - 1, 0, kWidth - 1);
    const int right = std::clamp(static_cast<int>(std::ceil(x1 * kWidth)), 0, kWidth - 1);
    const int top = std::clamp(static_cast<int>(std::floor(y0 * kHeight)) - 1, 0, kHeight - 1);
    const int bottom = std::clamp(static_cast<int>(std::ceil(y1 * kHeight)), 0, kHeight - 1);
    float least = 1.0e9f;
    for (int y = top; y <= bottom; ++y)
    {
        const float* row = &m_near[static_cast<size_t>(y) * kWidth];
        least = std::min(least, *std::min_element(row + left, row + right + 1));
    }
    return m_faces == 0 || least <= 1.0e-6f ? 1.0e9f : 1.0f / least;
}

bool OcclusionBuffer::Hides(const glm::vec3& centre, float radius) const
{
    if (m_faces == 0)
    {
        return false;
    }
    const glm::vec3 from = centre - m_eye;
    const float ahead = glm::dot(from, m_forward);
    const float nearest = ahead - radius - 0.05f;
    if (nearest < kNearest)
    {
        return false;
    }
    const float x = glm::dot(from, m_right);
    const float y = glm::dot(from, m_up);
    // Each side by whichever end of it spreads the further
    const auto least = [&](float v) { return std::min((v - radius) / nearest, (v - radius) / (ahead + radius)); };
    const auto most = [&](float v) { return std::max((v + radius) / nearest, (v + radius) / (ahead + radius)); };
    return Covered((least(x) / m_wide * 0.5f + 0.5f) * kWidth, (most(x) / m_wide * 0.5f + 0.5f) * kWidth, (0.5f - most(y) / m_tall * 0.5f) * kHeight,
                   (0.5f - least(y) / m_tall * 0.5f) * kHeight, nearest);
}

bool OcclusionBuffer::Hides(const AABB& bounds, const glm::mat4& model) const
{
    if (m_faces == 0)
    {
        return false;
    }
    float x0 = 1.0e9f;
    float x1 = -1.0e9f;
    float y0 = 1.0e9f;
    float y1 = -1.0e9f;
    float nearest = 1.0e9f;
    for (int k = 0; k < 8; ++k)
    {
        const glm::vec3 corner{(k & 1) != 0 ? bounds.max.x : bounds.min.x, (k & 2) != 0 ? bounds.max.y : bounds.min.y, (k & 4) != 0 ? bounds.max.z : bounds.min.z};
        const glm::vec3 from = glm::vec3(model * glm::vec4(corner, 1.0f)) - m_eye;
        const float ahead = glm::dot(from, m_forward);
        if (ahead < kNearest * 2.0f)
        {
            return false;
        }
        const float x = glm::dot(from, m_right) / (ahead * m_wide);
        const float y = glm::dot(from, m_up) / (ahead * m_tall);
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
        nearest = std::min(nearest, ahead);
    }
    return Covered((x0 * 0.5f + 0.5f) * kWidth, (x1 * 0.5f + 0.5f) * kWidth, (0.5f - y1 * 0.5f) * kHeight, (0.5f - y0 * 0.5f) * kHeight, std::max(nearest - 0.05f, kNearest));
}

} // namespace pred
