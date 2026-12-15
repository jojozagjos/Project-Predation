#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/FacilityMap.h"

#include <string>
#include <vector>

namespace pred
{

// The props that furnish a building and the things worked on a job, modelled in Blender (Assets/Models/Source/Props: furniture.py, clutter.py, mission.py, items.py, rocks.py, outside.py, scenes.py, doors.py, caves.py) and kept
// together in a file or two: each model a few parts, each part in one of the kinds a building's pieces are made of, tinted on its
// corners where it is another colour of the same thing. In a fitting's frame: its foot's middle at the origin, across along x, its
// front towards -z.
namespace PropKit
{

struct Part
{
    FacilityMap::Piece::Kind kind = FacilityMap::Piece::Kind::Steel;
    MeshData mesh;
};

// The parts of the model called `name`; none if there is no such model (said once, in the log).
const std::vector<Part>& Find(const std::string& name);

// Whether there is one of that name.
bool Has(const std::string& name);

// Every model there is, by name.
std::vector<std::string> Names();

} // namespace PropKit

} // namespace pred
