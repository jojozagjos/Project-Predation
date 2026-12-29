#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/ScreenCanvas.h"

#include <string>

namespace pred
{
// Words drawn on things
namespace Lettering
{
// Painted or cut. `height`: a capital's, in metres
MeshData Mesh(const std::string& text, float height);
// Cut out of plate `deep` thick, its back at nothing, read by somebody in front of it on its +z
MeshData Raised(const std::string& text, float height, float deep);
// In lamps, as a display shows them, of the same size
MeshData Dots(const std::string& text, float height);
// Into a picture, its top left corner there and its capitals so many pixels high
void Paint(ScreenCanvas& canvas, const std::string& text, float left, float top, float height, Rgb colour);
float Width(const std::string& text, float height);

} // namespace Lettering

} // namespace pred
