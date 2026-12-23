#include "Game/Player/HandFit.h"

#include "Game/Player/SuitAsset.h"

#include <algorithm>
#include <cmath>

namespace pred
{
void SolidShape::Clear()
{
    m_corners.clear();
    m_solid.clear();
}

void SolidShape::Add(const MeshData& mesh, const glm::mat4& transform)
{
    for (const uint32_t index : mesh.indices)
    {
        m_corners.push_back(glm::vec3(transform * glm::vec4(mesh.vertices[index].position, 1.0f)));
    }
}

void SolidShape::Add(const MeshData& mesh, const glm::mat4& transform, const glm::vec3& low, const glm::vec3& high)
{
    std::vector<glm::vec3> piece;
    std::vector<glm::vec3> next;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        piece.clear();
        for (size_t k = 0; k < 3; ++k)
        {
            piece.push_back(glm::vec3(transform * glm::vec4(mesh.vertices[mesh.indices[i + k]].position, 1.0f)));
        }
        for (int plane = 0; plane < 6 && piece.size() >= 3; ++plane)
        {
            const int axis = plane / 2;
            const bool under = plane % 2 == 0;
            const auto in = [&](const glm::vec3& p) { return under ? high[axis] - p[axis] : p[axis] - low[axis]; };
            next.clear();
            for (size_t k = 0; k < piece.size(); ++k)
            {
                const glm::vec3& a = piece[k];
                const glm::vec3& b = piece[(k + 1) % piece.size()];
                const float da = in(a);
                const float db = in(b);
                if (da >= 0.0f)
                {
                    next.push_back(a);
                }
                if ((da >= 0.0f) != (db >= 0.0f))
                {
                    next.push_back(glm::mix(a, b, da / (da - db)));
                }
            }
            piece.swap(next);
        }
        for (size_t k = 1; k + 1 < piece.size(); ++k)
        {
            m_corners.insert(m_corners.end(), {piece[0], piece[k], piece[k + 1]});
        }
    }
}

void SolidShape::Close()
{
    m_solid.clear();
    if (m_corners.empty())
    {
        return;
    }
    glm::vec3 low = m_corners.front();
    glm::vec3 high = low;
    for (const glm::vec3& corner : m_corners)
    {
        low = glm::min(low, corner);
        high = glm::max(high, corner);
    }
    const glm::vec3 size = high - low;
    m_cell = std::max(std::max({size.x, size.y, size.z}) / 72.0f, 0.0025f);
    // A clear cell all round it
    m_low = low - glm::vec3(m_cell * 1.5f);
    m_cells = glm::ivec3(glm::ceil(size / m_cell)) + 3;
    const auto at = [&](const glm::ivec3& c) { return static_cast<size_t>((c.z * m_cells.y + c.y) * m_cells.x + c.x); };
    m_solid.assign(static_cast<size_t>(m_cells.x) * m_cells.y * m_cells.z, 0);
    for (size_t i = 0; i + 2 < m_corners.size(); i += 3)
    {
        const glm::vec3 a = m_corners[i];
        const glm::vec3 u = m_corners[i + 1] - a;
        const glm::vec3 v = m_corners[i + 2] - a;
        const float longest = std::max({glm::length(u), glm::length(v), glm::length(u - v)});
        const int steps = std::max(static_cast<int>(std::ceil(longest / (m_cell * 0.7f))), 1);
        for (int p = 0; p <= steps; ++p)
        {
            for (int q = 0; p + q <= steps; ++q)
            {
                const glm::vec3 on = a + u * (static_cast<float>(p) / static_cast<float>(steps)) + v * (static_cast<float>(q) / static_cast<float>(steps));
                m_solid[at(glm::clamp(glm::ivec3((on - m_low) / m_cell), glm::ivec3(0), m_cells - 1))] = 1;
            }
        }
    }
    m_corners.clear();
    m_corners.shrink_to_fit();
    // Whatever cannot be come at from outside is inside it
    std::vector<glm::ivec3> open{glm::ivec3(0)};
    m_solid[0] = 2;
    while (!open.empty())
    {
        const glm::ivec3 c = open.back();
        open.pop_back();
        for (int axis = 0; axis < 3; ++axis)
        {
            for (const int way : {-1, 1})
            {
                glm::ivec3 next = c;
                next[axis] += way;
                if (next[axis] >= 0 && next[axis] < m_cells[axis] && m_solid[at(next)] == 0)
                {
                    m_solid[at(next)] = 2;
                    open.push_back(next);
                }
            }
        }
    }
    for (uint8_t& cell : m_solid)
    {
        cell = cell != 2 ? 1 : 0;
    }
}

bool SolidShape::Inside(const glm::vec3& p) const
{
    const glm::vec3 in = (p - m_low) / m_cell;
    if (m_solid.empty() || in.x < 0.0f || in.y < 0.0f || in.z < 0.0f)
    {
        return false;
    }
    const glm::ivec3 c(in);
    return c.x < m_cells.x && c.y < m_cells.y && c.z < m_cells.z && m_solid[static_cast<size_t>((c.z * m_cells.y + c.y) * m_cells.x + c.x)] != 0;
}

FingerClose FitFingers(const SuitAsset& suit, int hand, const glm::mat4& handToShape, const SolidShape& shape, const std::array<float, 5>& rest, float most)
{
    constexpr float kOpenest = -0.35f;
    constexpr float kStep = 0.04f;
    FingerClose fit{};
    for (int digit = 0; digit < 5; ++digit)
    {
        std::array<const SuitJoint*, 3> joints{};
        for (const SuitJoint& joint : suit.joints)
        {
            if (joint.hand == hand && joint.digit == digit && joint.link >= 0 && joint.link < 3)
            {
                joints[static_cast<size_t>(joint.link)] = &joint;
            }
        }
        std::array<float, 3>& close = fit[static_cast<size_t>(digit)];
        const float wanted = rest[static_cast<size_t>(digit)];
        close.fill(wanted);
        if (joints[0] == nullptr || joints[1] == nullptr || joints[2] == nullptr)
        {
            continue;
        }
        const float thick = digit == 0 ? 0.0105f : 0.0088f;
        // Any of it from this link out in the thing
        const auto touches = [&](const std::array<float, 3>& at, size_t from)
        {
            glm::mat4 frame = handToShape;
            for (size_t link = 0; link < 3; ++link)
            {
                frame = frame * joints[link]->Turned(at[link]);
                if (link < from)
                {
                    continue;
                }
                const glm::vec3 a = joints[link]->at;
                const glm::vec3 b = link < 2 ? joints[link + 1]->at : a + (a - joints[1]->at) * 0.8f;
                const glm::vec3 along = glm::normalize(b - a);
                const glm::vec3 side = joints[link]->axis;
                const glm::vec3 face = glm::normalize(glm::cross(along, side));
                for (const float t : {0.3f, 0.65f, 1.0f})
                {
                    // The knuckle itself is against the palm
                    if (link == 0 && t < 0.5f)
                    {
                        continue;
                    }
                    const glm::vec3 middle = glm::mix(a, b, t);
                    for (int k = 0; k < 8; ++k)
                    {
                        const float angle = static_cast<float>(k) * 0.7853982f;
                        const glm::vec3 skin = middle + (side * std::cos(angle) + face * std::sin(angle)) * thick;
                        if (shape.Inside(glm::vec3(frame * glm::vec4(skin, 1.0f))))
                        {
                            return true;
                        }
                    }
                }
            }
            return false;
        };
        // All of it together until something of it meets the thing
        std::array<float, 3> now;
        now.fill(kOpenest);
        bool met = touches(now, 0);
        while (!met && now[0] + kStep <= most)
        {
            std::array<float, 3> next;
            next.fill(now[0] + kStep);
            met = touches(next, 0);
            now = met ? now : next;
        }
        // Then what is past that, on round it
        for (size_t link = 1; met && link < 3; ++link)
        {
            while (now[link] + kStep <= most)
            {
                std::array<float, 3> next = now;
                for (size_t k = link; k < 3; ++k)
                {
                    next[k] += kStep;
                }
                if (touches(next, link))
                {
                    break;
                }
                now = next;
            }
        }
        if (met)
        {
            close = now;
        }
        // Meeting nothing at all, it rests
    }
    return fit;
}

} // namespace pred
