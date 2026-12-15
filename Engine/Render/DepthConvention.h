#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>

#include <cstdint>

namespace pred
{
// Which way depth runs in the world's pictures
namespace Depth
{
// Set once, when the renderer starts
void Configure(bool homogeneous, bool floatTargets);
bool Reversed();
// The test that keeps the nearer
uint64_t Test();
float Clear();
// The format of a depth target
bgfx::TextureFormat::Enum Format();
// A perspective projection in this convention, right-handed, looking down -z
glm::mat4 Perspective(float verticalFov, float aspect, float nearPlane, float farPlane);

} // namespace Depth

} // namespace pred
