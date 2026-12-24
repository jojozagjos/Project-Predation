#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/OutpostProps.h"
#include "Game/World/PropKit.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pred
{
// A box turned any way, for what touches what
struct TurnedBox
{
    std::string name;
    glm::vec3 centre{0.0f};
    glm::vec3 half{0.0f};
    glm::mat3 axes{1.0f};
    glm::vec3 lo{0.0f};
    glm::vec3 hi{0.0f};

    static TurnedBox Of(std::string name, const glm::mat4& local, const glm::vec3& low, const glm::vec3& high)
    {
        TurnedBox box;
        box.name = std::move(name);
        box.centre = glm::vec3(local * glm::vec4((low + high) * 0.5f, 1.0f));
        glm::vec3 reach{0.0f};
        for (int k = 0; k < 3; ++k)
        {
            const glm::vec3 axis{local[k]};
            const float length = std::max(glm::length(axis), 1.0e-6f);
            box.axes[k] = axis / length;
            box.half[k] = (high[k] - low[k]) * 0.5f * length;
            reach += glm::abs(box.axes[k]) * box.half[k];
        }
        box.lo = box.centre - reach;
        box.hi = box.centre + reach;
        return box;
    }
};

inline bool Touch(const TurnedBox& a, const TurnedBox& b, float slack)
{
    const auto apart = [&](const glm::vec3& axis)
    {
        const float length = glm::length(axis);
        if (length < 1.0e-4f)
        {
            return false;
        }
        const glm::vec3 n = axis / length;
        float reach = slack;
        for (int k = 0; k < 3; ++k)
        {
            reach += std::abs(glm::dot(n, a.axes[k])) * a.half[k] + std::abs(glm::dot(n, b.axes[k])) * b.half[k];
        }
        return std::abs(glm::dot(n, b.centre - a.centre)) > reach;
    };
    for (int i = 0; i < 3; ++i)
    {
        if (apart(a.axes[i]) || apart(b.axes[i]))
        {
            return false;
        }
        for (int j = 0; j < 3; ++j)
        {
            if (apart(glm::cross(a.axes[i], b.axes[j])))
            {
                return false;
            }
        }
    }
    return true;
}

inline void AddBoxes(const std::vector<ModelPart>& parts, const ModelAsset& model, std::vector<TurnedBox>& boxes)
{
    for (const ModelPart& part : parts)
    {
        if (part.name.rfind("solid_", 0) == 0)
        {
            continue;
        }
        glm::vec3 low{1.0e9f};
        glm::vec3 high{-1.0e9f};
        for (const MeshVertex& vertex : model.BuildPartMesh(part).vertices)
        {
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
        if (low.x <= high.x)
        {
            boxes.push_back(TurnedBox::Of(part.name, part.LocalMatrix(), low, high));
        }
    }
}

inline void AddProps(const std::vector<Outpost::Standing>& props, std::vector<TurnedBox>& boxes)
{
    for (const Outpost::Standing& thing : props)
    {
        glm::vec3 low{1.0e9f};
        glm::vec3 high{-1.0e9f};
        for (const PropKit::Part& part : PropKit::Find(thing.name))
        {
            for (const MeshVertex& vertex : part.mesh.vertices)
            {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
        }
        if (low.x > high.x)
        {
            continue;
        }
        glm::mat4 local = glm::rotate(glm::translate(glm::mat4(1.0f), thing.at), glm::radians(thing.yaw), glm::vec3(0.0f, 1.0f, 0.0f));
        local = glm::scale(glm::rotate(local, glm::radians(thing.tip), glm::vec3(1.0f, 0.0f, 0.0f)), glm::vec3(thing.along, 1.0f, 1.0f) * thing.size);
        boxes.push_back(TurnedBox::Of(thing.name, local, low, high));
    }
}

// What nothing holds up: not on the ground, nor touching anything that is
inline std::vector<std::string> FloatingParts(const std::vector<TurnedBox>& boxes, float ground, float slack = 0.03f)
{
    std::vector<size_t> order(boxes.size());
    for (size_t i = 0; i < order.size(); ++i)
    {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return boxes[a].lo.x < boxes[b].lo.x; });
    float widest = 0.0f;
    for (const TurnedBox& box : boxes)
    {
        widest = std::max(widest, box.hi.x - box.lo.x);
    }
    std::vector<uint8_t> held(boxes.size(), 0);
    std::vector<size_t> todo;
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        if (boxes[i].lo.y <= ground + 0.04f)
        {
            held[i] = 1;
            todo.push_back(i);
        }
    }
    while (!todo.empty())
    {
        const TurnedBox& by = boxes[todo.back()];
        todo.pop_back();
        auto at = std::lower_bound(order.begin(), order.end(), by.lo.x - widest - slack, [&](size_t i, float x) { return boxes[i].lo.x < x; });
        for (; at != order.end() && boxes[*at].lo.x <= by.hi.x + slack; ++at)
        {
            const TurnedBox& box = boxes[*at];
            if (held[*at] == 0 && glm::all(glm::lessThanEqual(box.lo, by.hi + slack)) && glm::all(glm::greaterThanEqual(box.hi, by.lo - slack)) && Touch(by, box, slack))
            {
                held[*at] = 1;
                todo.push_back(*at);
            }
        }
    }
    std::vector<std::string> found;
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        if (held[i] == 0)
        {
            const TurnedBox& box = boxes[i];
            char line[200];
            std::snprintf(line, sizeof(line), "%s hangs in the air: %.2f %.2f %.2f to %.2f %.2f %.2f", box.name.c_str(), static_cast<double>(box.lo.x), static_cast<double>(box.lo.y), static_cast<double>(box.lo.z),
                          static_cast<double>(box.hi.x), static_cast<double>(box.hi.y), static_cast<double>(box.hi.z));
            found.emplace_back(line);
        }
    }
    return found;
}
} // namespace pred
