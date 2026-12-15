#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Engine/Render/Material.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace pred
{
// Cargo, made of shaped parts
namespace Cargo
{
// A steel drum, its paint `colour`, worn
ModelAsset Drum(const glm::vec3& colour);
// A wooden pallet with a load on it `high`, wrapped in film and strapped down
ModelAsset WrappedPallet(float high);
// A freight container `length` long, its paint `colour`, faded and worn
ModelAsset ShippingContainer(float length, const glm::vec3& colour);

// `prop`'s parts into `into`, stood at `at` and turned `yawDegrees` about up
void Place(ModelAsset& into, const ModelAsset& prop, const glm::vec3& at, float yawDegrees, const std::string& prefix = "cargo_");
// What a prop is drawn as, placed by its own parts
std::vector<std::pair<Material, MeshData>> Drawn(const ModelAsset& prop);
// The box round a prop as built
void Bounds(const ModelAsset& prop, glm::vec3& lo, glm::vec3& hi);

} // namespace Cargo

} // namespace pred
