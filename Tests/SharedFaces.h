#pragma once

#include "Engine/Assets/ModelAsset.h"

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace pred
{
// A box drawn square to the world
struct FaceBox
{
    std::string name;
    glm::vec3 position{0.0f};
    glm::vec3 size{0.0f};
};

// Every pair of boxes with a face within a few millimetres of one of the other's
inline std::vector<std::string> SharedFacesOf(std::vector<FaceBox> parts, float ground = -1.0e9f)
{
    std::vector<std::string> found;
    // In order across, so each only meets those near it
    const auto low = [](const FaceBox& box) { return box.position.x - box.size.x * 0.5f; };
    std::sort(parts.begin(), parts.end(), [&](const FaceBox& a, const FaceBox& b) { return low(a) < low(b); });
    float widest = 0.0f;
    for (const FaceBox& part : parts)
    {
        widest = std::max(widest, part.size.x);
    }
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const FaceBox& a = parts[i];
        const float end = a.position.x + a.size.x * 0.5f + 0.02f;
        for (size_t j = i + 1; j < parts.size() && low(parts[j]) < end; ++j)
        {
            const FaceBox& b = parts[j];
            if (glm::any(glm::greaterThan(glm::abs(a.position - b.position), (a.size + b.size) * 0.5f + glm::vec3(0.01f))))
            {
                continue;
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                const int u = (axis + 1) % 3;
                const int v = (axis + 2) % 3;
                const float lowU = std::max(a.position[u] - a.size[u] * 0.5f, b.position[u] - b.size[u] * 0.5f);
                const float highU = std::min(a.position[u] + a.size[u] * 0.5f, b.position[u] + b.size[u] * 0.5f);
                const float lowV = std::max(a.position[v] - a.size[v] * 0.5f, b.position[v] - b.size[v] * 0.5f);
                const float highV = std::min(a.position[v] + a.size[v] * 0.5f, b.position[v] + b.size[v] * 0.5f);
                if (highU - lowU < 0.01f || highV - lowV < 0.01f)
                {
                    continue;
                }
                for (const float side : {-0.5f, 0.5f})
                {
                    const float faceA = a.position[axis] + a.size[axis] * side;
                    const float faceB = b.position[axis] + b.size[axis] * side;
                    if (std::abs(faceA - faceB) > 0.005f || (axis == 1 && side < 0.0f && faceA <= ground))
                    {
                        continue;
                    }
                    // Buried: just outside the shared face is inside some other part
                    bool seen = false;
                    for (const glm::vec2 at : {glm::vec2{0.5f, 0.5f}, glm::vec2{0.1f, 0.1f}, glm::vec2{0.9f, 0.1f}, glm::vec2{0.1f, 0.9f}, glm::vec2{0.9f, 0.9f}})
                    {
                        glm::vec3 outside;
                        outside[axis] = std::max(faceA, faceB) * (side > 0.0f ? 1.0f : 0.0f) + std::min(faceA, faceB) * (side > 0.0f ? 0.0f : 1.0f) +
                                        (side > 0.0f ? 0.004f : -0.004f);
                        outside[u] = lowU + (highU - lowU) * at.x;
                        outside[v] = lowV + (highV - lowV) * at.y;
                        const auto first = std::lower_bound(parts.begin(), parts.end(), outside.x - widest - 0.02f, [&](const FaceBox& c, float x) { return low(c) < x; });
                        const auto last = std::upper_bound(parts.begin(), parts.end(), outside.x + 0.02f, [&](float x, const FaceBox& c) { return x < low(c); });
                        const bool buried = std::any_of(first, last, [&](const FaceBox& c)
                                                        { return glm::all(glm::lessThanEqual(glm::abs(outside - c.position), c.size * 0.5f + glm::vec3(1.0e-4f))); });
                        seen = seen || !buried;
                    }
                    if (seen)
                    {
                        const auto extent = [](const FaceBox& box)
                        {
                            char text[160];
                            std::snprintf(text, sizeof(text), "(%.2f %.2f %.2f to %.2f %.2f %.2f)", box.position.x - box.size.x * 0.5f,
                                          box.position.y - box.size.y * 0.5f, box.position.z - box.size.z * 0.5f, box.position.x + box.size.x * 0.5f,
                                          box.position.y + box.size.y * 0.5f, box.position.z + box.size.z * 0.5f);
                            return std::string(text);
                        };
                        found.push_back(a.name + " " + extent(a) + " and " + b.name + " " + extent(b) + " on axis " + std::to_string(axis));
                    }
                }
            }
        }
    }
    return found;
}

// The same, of the parts of models
inline std::vector<std::string> SharedFaces(const std::vector<const ModelAsset*>& models, float ground = -1.0e9f)
{
    std::vector<FaceBox> parts;
    for (const ModelAsset* model : models)
    {
        for (const ModelPart& part : model->parts)
        {
            // A solid_ part is never drawn
            if (part.shape == PartShape::Box && part.rotation == glm::vec3(0.0f) && part.parent.empty() && part.name.rfind("solid_", 0) != 0)
            {
                parts.push_back({part.name, part.position, part.size});
            }
        }
    }
    return SharedFacesOf(parts, ground);
}


} // namespace pred
