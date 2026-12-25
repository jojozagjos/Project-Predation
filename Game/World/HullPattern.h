#pragma once

#include "Engine/Assets/ModelAsset.h"

#include <array>

namespace pred
{

// How a ship's paints lie on her hull: the painted parts cut along straight lines, and what falls in a pattern's
// place renamed for the other paint
namespace HullPattern
{
inline constexpr std::array<const char*, 5> kNames{"PLAIN", "BAND", "BELLY", "NOSE", "STRIPES"};
inline constexpr int kCount = static_cast<int>(kNames.size());

// Her bow is toward -z
void Lay(ModelAsset& hull, int pattern);
} // namespace HullPattern

} // namespace pred
