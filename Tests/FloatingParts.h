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
    // What it is drawn as, three corners a triangle; none: all of the box
    std::vector<glm::vec3> drawn;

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

// How far apart two triangles are, squared
inline float ApartSquared(const glm::vec3* a, const glm::vec3* b)
{
    const auto toTriangle = [](const glm::vec3& p, const glm::vec3* t)
    {
        const glm::vec3 ab = t[1] - t[0];
        const glm::vec3 ac = t[2] - t[0];
        const glm::vec3 n = glm::cross(ab, ac);
        const float nn = glm::dot(n, n);
        const glm::vec3 ap = p - t[0];
        if (nn > 1.0e-14f)
        {
            const float v = glm::dot(glm::cross(ap, ac), n) / nn;
            const float w = glm::dot(glm::cross(ab, ap), n) / nn;
            if (v >= 0.0f && w >= 0.0f && v + w <= 1.0f)
            {
                const float off = glm::dot(ap, n);
                return off * off / nn;
            }
        }
        return 1.0e9f;
    };
    float best = 1.0e9f;
    for (int i = 0; i < 3; ++i)
    {
        best = std::min({best, toTriangle(a[i], b), toTriangle(b[i], a)});
    }
    const auto pierces = [](const glm::vec3& p, const glm::vec3& q, const glm::vec3* t)
    {
        const glm::vec3 d = q - p;
        const glm::vec3 e1 = t[1] - t[0];
        const glm::vec3 e2 = t[2] - t[0];
        const glm::vec3 h = glm::cross(d, e2);
        const float det = glm::dot(e1, h);
        if (std::abs(det) < 1.0e-12f)
        {
            return false;
        }
        const glm::vec3 s = p - t[0];
        const float u = glm::dot(s, h) / det;
        const glm::vec3 c = glm::cross(s, e1);
        const float v = glm::dot(d, c) / det;
        const float k = glm::dot(e2, c) / det;
        return u >= 0.0f && v >= 0.0f && u + v <= 1.0f && k >= 0.0f && k <= 1.0f;
    };
    for (int i = 0; i < 3; ++i)
    {
        if (pierces(a[i], a[(i + 1) % 3], b) || pierces(b[i], b[(i + 1) % 3], a))
        {
            return 0.0f;
        }
        for (int j = 0; j < 3; ++j)
        {
            const glm::vec3 d1 = a[(i + 1) % 3] - a[i];
            const glm::vec3 d2 = b[(j + 1) % 3] - b[j];
            const glm::vec3 r = a[i] - b[j];
            const float aa = std::max(glm::dot(d1, d1), 1.0e-12f);
            const float ee = std::max(glm::dot(d2, d2), 1.0e-12f);
            const float f = glm::dot(d2, r);
            const float c = glm::dot(d1, r);
            const float bb = glm::dot(d1, d2);
            const float den = aa * ee - bb * bb;
            float s = den > 1.0e-12f ? std::clamp((bb * f - c * ee) / den, 0.0f, 1.0f) : 0.0f;
            const float t = std::clamp((bb * s + f) / ee, 0.0f, 1.0f);
            s = std::clamp((bb * t - c) / aa, 0.0f, 1.0f);
            const glm::vec3 gap = r + d1 * s - d2 * t;
            best = std::min(best, glm::dot(gap, gap));
        }
    }
    return best;
}

// Whether what is drawn of two things meets, and not only the boxes round them
inline bool Meet(const TurnedBox& a, const TurnedBox& b, float slack)
{
    if (a.drawn.empty() || b.drawn.empty())
    {
        return true;
    }
    const auto close = [slack](const TurnedBox& of, const glm::vec3& lo, const glm::vec3& hi)
    {
        std::vector<const glm::vec3*> found;
        for (size_t i = 0; i + 2 < of.drawn.size(); i += 3)
        {
            const glm::vec3* t = &of.drawn[i];
            if (glm::all(glm::lessThanEqual(glm::min(t[0], glm::min(t[1], t[2])), hi + slack)) && glm::all(glm::greaterThanEqual(glm::max(t[0], glm::max(t[1], t[2])), lo - slack)))
            {
                found.push_back(t);
            }
        }
        return found;
    };
    const std::vector<const glm::vec3*> mine = close(a, b.lo, b.hi);
    const std::vector<const glm::vec3*> theirs = close(b, a.lo, a.hi);
    for (const glm::vec3* s : mine)
    {
        const glm::vec3 lo = glm::min(s[0], glm::min(s[1], s[2])) - slack;
        const glm::vec3 hi = glm::max(s[0], glm::max(s[1], s[2])) + slack;
        for (const glm::vec3* t : theirs)
        {
            if (glm::all(glm::lessThanEqual(glm::min(t[0], glm::min(t[1], t[2])), hi)) && glm::all(glm::greaterThanEqual(glm::max(t[0], glm::max(t[1], t[2])), lo)) &&
                ApartSquared(s, t) <= slack * slack)
            {
                return true;
            }
        }
    }
    // Sunk whole in something thick
    const auto within = [](const TurnedBox& small, const TurnedBox& big)
    {
        int crossed = 0;
        const glm::vec3 p = small.drawn[0];
        const glm::vec3 d{0.137f, 1.0f, 0.211f};
        for (size_t i = 0; i + 2 < big.drawn.size(); i += 3)
        {
            const glm::vec3* t = &big.drawn[i];
            const glm::vec3 e1 = t[1] - t[0];
            const glm::vec3 e2 = t[2] - t[0];
            const glm::vec3 h = glm::cross(d, e2);
            const float det = glm::dot(e1, h);
            if (std::abs(det) < 1.0e-12f)
            {
                continue;
            }
            const glm::vec3 s = p - t[0];
            const float u = glm::dot(s, h) / det;
            const glm::vec3 c = glm::cross(s, e1);
            const float v = glm::dot(d, c) / det;
            crossed += u >= 0.0f && v >= 0.0f && u + v <= 1.0f && glm::dot(e2, c) / det > 0.0f ? 1 : 0;
        }
        return crossed % 2 == 1;
    };
    return within(a, b) || within(b, a);
}

inline void AddDrawn(TurnedBox& box, const MeshData& mesh, const glm::mat4& place)
{
    for (const uint32_t index : mesh.indices)
    {
        box.drawn.push_back(glm::vec3(place * glm::vec4(mesh.vertices[index].position, 1.0f)));
    }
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
        const MeshData mesh = model.BuildPartMesh(part);
        for (const MeshVertex& vertex : mesh.vertices)
        {
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
        if (low.x <= high.x)
        {
            boxes.push_back(TurnedBox::Of(part.name, part.LocalMatrix(), low, high));
            AddDrawn(boxes.back(), mesh, part.LocalMatrix());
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
        for (const PropKit::Part& part : PropKit::Find(thing.name))
        {
            AddDrawn(boxes.back(), part.mesh, local);
        }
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
            if (held[*at] == 0 && glm::all(glm::lessThanEqual(box.lo, by.hi + slack)) && glm::all(glm::greaterThanEqual(box.hi, by.lo - slack)) && Touch(by, box, slack) && Meet(by, box, slack))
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
