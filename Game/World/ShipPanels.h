#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
// The panelling of a ship's rooms: frames, panels and a cable strip up their walls, a slope where wall meets ceiling, beams over them.
// Drawn only, in the ship's frame, and clear of whatever hangs on a wall or in front of a doorway
namespace ShipPanels
{
enum class Kind : uint8_t
{
    Frame,
    Lower,
    Upper,
    Strip,
    Slope,
    Beam
};
constexpr int kKinds = 6;

struct Box
{
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
};

struct Piece
{
    Kind kind = Kind::Frame;
    MeshData mesh;
};

struct Plan
{
    std::vector<Box> walls; // as they stand, a doorway being where there is none
    std::vector<Box> rooms; // from its floor to its ceiling
    std::vector<Box> bare;  // left with nothing but the slope
    std::vector<Box> clear; // nothing laid in here
    bool uppers = true;     // the upper panels
};

// A room's own by kind. `fittings` is what is in the rooms, its sockets too
std::vector<Piece> Lay(const Plan& plan, const ModelAsset* fittings);
} // namespace ShipPanels
} // namespace pred
