#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/FacilityMap.h"

#include <vector>

namespace pred
{
// A building's outside, dressed as its plan says (FacilityLayout::Outside)
namespace FacilityOutside
{
void Dress(const FacilityLayout& layout, FacilityMap::Blueprint& out);

// One of a building's windows (FacilityLayout::Outside)
struct Window
{
    int side = 0;
    int line = 0;
    int bay = 0;
    int floor = 0;
    float a = 0.0f;
    float b = 0.0f;
    float low = 0.0f;
    float high = 0.0f;
    bool open = false;
    bool tall = false; // a bar across it, two thirds up
};
std::vector<Window> Windows(const FacilityLayout& layout);
// How wide a window's frame is all round
inline constexpr float kWindowFrame = 0.08f;

// The round forms' meshes (FacilityMap::Dressing::Form)
MeshData Dome(float radius, float height, int segments = 32);
MeshData Dish(float radius, float depth, int segments = 24);
// A pipe's bend
MeshData PipeBend(float radius, float thick, float turn = 1.0f);
// A window's glass
MeshData Pane(float wide, float high);

} // namespace FacilityOutside

} // namespace pred
