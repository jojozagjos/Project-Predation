#pragma once

#include "Engine/Render/TextureLibrary.h"

#include <glm/vec4.hpp>

#include <cstdint>

namespace pred
{
// Leaves and grass for things that grow, drawn here
namespace Foliage
{
enum Cell : int
{
    kBroad = 0,
    kBroadDense = 1,
    kNeedles = 2,
    kGrass = 3
};

// The picture
ImageData Atlas();
// Where a cell is in it, as (u0, v0, u1, v1)
glm::vec4 Cell(int cell);

} // namespace Foliage

} // namespace pred
