#pragma once

#include "Engine/Render/Mesh.h"

#include <cstdint>

namespace pred
{
// Grass and flowers as shapes, for close by: a unit high, about the middle of their foot.
// Each point's v says how far up it is, as vs_mesh.sc bends it by.
namespace Meadow
{
inline constexpr int kFlowerKinds = 4;

// A tuft of blades, its colours as the grass's cards have them (r left for the caller, b the blade's own shade)
MeshData Tuft(uint32_t seed);
// The kinds as they are in the flowers' picture: daisies, lupins, cow parsley, poppies
MeshData Flower(int kind, uint32_t seed);

} // namespace Meadow

} // namespace pred
