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
// Only the frames of them, for a building inside a hull
void Glaze(const FacilityLayout& layout, FacilityMap::Blueprint& out);
// How wide a window's frame is all round
inline constexpr float kWindowFrame = 0.08f;
inline constexpr float kWindowBar = 0.68f; // how far up a tall one its bar goes across

// A canopy over a way out
inline constexpr float kCanopyUnder = 2.95f;
inline constexpr float kCanopyThick = 0.12f;
inline constexpr float kCanopyOut = 1.4f;
inline constexpr float kCanopyWidth = 2.6f;

// The round forms' meshes (FacilityMap::Dressing::Form)
MeshData Dish(float radius, float depth, int segments = 24);
// A pipe's bend
MeshData PipeBend(float radius, float thick, float turn = 1.0f);
// A window's glass
MeshData Pane(float wide, float high);

} // namespace FacilityOutside

} // namespace pred
