#pragma once

#include "Engine/Render/Mesh.h"

#include <string>

namespace pred
{
// Words drawn on things
namespace Lettering
{
// `height`: a capital's, in metres
MeshData Mesh(const std::string& text, float height);
float Width(const std::string& text, float height);

} // namespace Lettering

} // namespace pred
