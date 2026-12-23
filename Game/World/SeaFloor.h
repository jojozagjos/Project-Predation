#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{

// What grows on the floor of a sea: kelp, grass, corals, sponges, urchins
namespace SeaFloor
{
// All of it in one square of the floor, about its own corner
struct Cell
{
    glm::vec3 at{0.0f};
    MeshData mesh;
    std::vector<glm::vec4> solid; // what is big enough to walk into, each as a ball: where, and how wide
};

struct Ground
{
    glm::vec2 middle{0.0f};
    float reach = 0.0f; // how far out from the middle it grows, each way
    std::vector<glm::vec3> round; // what it grows thickest round: where (x, z), and how wide
    std::function<bool(const glm::vec2&)> clear;
    std::function<float(float, float)> height;
    float surface = 0.0f;
};

std::vector<Cell> Grow(uint32_t seed, const Ground& ground);
} // namespace SeaFloor

} // namespace pred
