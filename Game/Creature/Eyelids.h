#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace pred
{
// The skin about one eye: one sheet of it all the way round, from the lids' edges on the eye out to the socket's sides
namespace Eyelids
{
constexpr int kAround = 44;
constexpr int kDeep = 9;
constexpr size_t kVertices = static_cast<size_t>((kAround + 1) * (kDeep + 1));
// Where the sheet meets the socket all round, from the middle of the eye
using Rim = std::array<glm::vec3, kAround + 1>;

struct Eye
{
    glm::vec3 middle{0.0f};
    glm::vec3 facing{0.0f, 0.0f, -1.0f};
    glm::vec3 across{1.0f, 0.0f, 0.0f};
    glm::vec3 above{0.0f, 1.0f, 0.0f};
    float size = 0.1f;
};

inline glm::vec3 Way(const Eye& eye, int i)
{
    const float round = static_cast<float>(i) / kAround * glm::two_pi<float>();
    return eye.across * std::cos(round) + eye.above * std::sin(round);
}

// A rim a little way out behind the front of the eye, for one in no socket worth measuring
inline Rim PlainRim(const Eye& eye)
{
    Rim rim;
    for (int i = 0; i <= kAround; ++i)
    {
        rim[static_cast<size_t>(i)] = Way(eye, i) * (eye.size * 1.44f) - eye.facing * (eye.size * 0.4f);
    }
    return rim;
}

// One eye's worth of it, wet and dark at the edge and creased behind it. Placed by Pose
template <typename Colour>
void Add(MeshData& mesh, const Colour& colour)
{
    const auto first = static_cast<uint32_t>(mesh.vertices.size());
    for (int j = 0; j <= kDeep; ++j)
    {
        for (int i = 0; i <= kAround; ++i)
        {
            MeshVertex vertex;
            vertex.color = colour(static_cast<float>(j) / kDeep, static_cast<float>(i) / kAround);
            vertex.uv = {j < 2 ? 0.35f : 1.0f, 0.0f};
            mesh.vertices.push_back(vertex);
        }
    }
    for (int j = 0; j < kDeep; ++j)
    {
        for (int i = 0; i < kAround; ++i)
        {
            const uint32_t a = first + static_cast<uint32_t>(j * (kAround + 1) + i);
            const uint32_t b = a + static_cast<uint32_t>(kAround + 1);
            mesh.indices.insert(mesh.indices.end(), {a, b, a + 1, a + 1, b, b + 1, a, a + 1, b, a + 1, b + 1, b});
        }
    }
}

// Its vertices for lids `closed` from a little past open (below 0) to shut (1), following an eye looking `lift` up
inline void Pose(MeshVertex* out, const Eye& eye, const Rim& rim, float closed, float lift)
{
    const float meet = -0.12f + lift * 0.3f;
    const float upper = glm::mix(0.64f + lift * 0.7f, meet, closed);
    const float lower = glm::mix(-0.6f + lift * 0.4f, meet, closed);
    const auto at = [&](int j, int i) -> MeshVertex& { return out[static_cast<size_t>(j * (kAround + 1) + i)]; };
    for (int i = 0; i <= kAround; ++i)
    {
        const float round = static_cast<float>(i) / kAround * glm::two_pi<float>();
        const bool top = round <= glm::pi<float>();
        const float along = top ? round : glm::two_pi<float>() - round;
        const float high = glm::mix(meet, top ? upper : lower, std::pow(std::max(std::sin(along), 0.0f), 0.75f));
        const float over = glm::mix(0.34f, glm::pi<float>() - 0.34f, along / glm::pi<float>());
        const glm::vec3 edge = eye.across * std::cos(over) + (eye.facing * std::cos(high) + eye.above * std::sin(high)) * std::sin(over);
        const glm::vec3 lip = edge * (eye.size * 1.1f);
        for (int j = 0; j <= kDeep; ++j)
        {
            glm::vec3 p = edge * (eye.size * 1.004f);
            if (j > 0)
            {
                const float t = static_cast<float>(j - 1) / static_cast<float>(kDeep - 1);
                p = glm::mix(lip, rim[static_cast<size_t>(i)], t) + eye.facing * (eye.size * 0.2f * std::sin(t * glm::pi<float>()));
                // Drawn over the ball, in folds
                const float fold = 0.022f * std::sin(t * 19.0f + 0.6f * std::sin(round * 3.0f)) * std::sin(t * glm::pi<float>());
                const float far = glm::length(p);
                p *= std::max(far, eye.size * (1.1f + 0.05f * t)) / std::max(far, 1.0e-5f) * (1.0f + fold);
            }
            at(j, i).position = eye.middle + p;
        }
    }
    for (int j = 0; j <= kDeep; ++j)
    {
        for (int i = 0; i <= kAround; ++i)
        {
            const glm::vec3 on = at(j, i < kAround ? i + 1 : 1).position - at(j, i > 0 ? i - 1 : kAround - 1).position;
            const glm::vec3 back = at(std::min(j + 1, kDeep), i).position - at(std::max(j - 1, 0), i).position;
            glm::vec3 normal = glm::cross(on, back);
            const float length = glm::length(normal);
            normal = length > 1.0e-10f ? normal / length : eye.facing;
            at(j, i).normal = glm::dot(normal, at(j, i).position - eye.middle) < 0.0f ? -normal : normal;
        }
    }
}
} // namespace Eyelids
} // namespace pred
