#pragma once

#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// What a building with a concourse has that others do not (FacilityLayout::House::Mall): its galleries' rails and columns, its glazed
// roof, its shop fronts' boards and its way in
namespace FacilityMall
{
// The glass over the concourse: ridges side by side over all of it, one to a cell, a gutter between each and the next
struct Ridges
{
    bool alongX = true;
    float rise = 0.8f;

    // How high it is over a point of the plan, in cells, over the top floor's roof
    float Over(const glm::vec2& at) const;
};
Ridges RidgesOf(const FacilityLayout& layout);

void Draw(const FacilityLayout& layout, FacilityMap::Blueprint& out);

// The board over the main way in, for the outpost's name: the middle of its face, how wide and high it is, and the way it faces
struct Board
{
    bool there = false;
    glm::vec3 at{0.0f};
    glm::vec2 size{0.0f};
    glm::vec3 facing{0.0f, 0.0f, 1.0f};
};
Board NameBoard(const FacilityLayout& layout);
// What is out over the way in under it: its rectangle on the ground and how high its underside is. Not there with none
struct Canopy
{
    bool there = false;
    glm::vec4 rect{0.0f};
    float under = 0.0f;
};
Canopy FrontCanopy(const FacilityLayout& layout);

// The parts of it at one height each, as rectangles in cells (x0, z0, x1, z1), the far edges past the last cell
struct Part
{
    glm::ivec4 cells{0};
    int storeys = 0;
};
std::vector<Part> Parts(const FacilityLayout& layout);
} // namespace FacilityMall
} // namespace pred
