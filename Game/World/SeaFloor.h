#pragma once

#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace pred
{

// What grows on the floor of a sea: kelp, grass, corals, sponges, starfish, urchins
namespace SeaFloor
{
// What each part of it is made of
enum class Stuff : uint8_t
{
    Cups,   // branching and plated coral
    Folds,  // round coral
    Sponge, // sponges, starfish, urchins
    Weed,   // kelp, grass and fronds, on cards
    Count
};
constexpr size_t kStuffs = static_cast<size_t>(Stuff::Count);
using Meshes = std::array<MeshData, kStuffs>;
Material Look(Stuff stuff);

// All of it in one square of the floor, about its own corner
struct Cell
{
    glm::vec3 at{0.0f};
    Meshes meshes;
    std::vector<glm::vec4> solid; // what is big enough to walk into, each as a ball: where, and how wide
};

struct Ground
{
    glm::vec2 middle{0.0f};
    float reach = 0.0f; // how far out from the middle it grows, each way
    std::vector<glm::vec3> round; // what it grows thickest round: where (x, z), and how wide
    // Whether there is nothing built or standing within so far of a place
    std::function<bool(const glm::vec2&, float)> clear;
    std::function<float(float, float)> height;
    float surface = 0.0f;
};

std::vector<Cell> Grow(uint32_t seed, const Ground& ground);
// One of each, to be looked at
std::vector<std::pair<std::string, Meshes>> Shapes();
} // namespace SeaFloor

} // namespace pred
