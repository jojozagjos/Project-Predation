#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/FacilityMap.h"

#include <string>
#include <vector>

namespace pred
{
// The props that furnish a building and the things worked on a job
namespace PropKit
{
struct Part
{
    FacilityMap::Piece::Kind kind = FacilityMap::Piece::Kind::Steel;
    MeshData mesh;
    // What it moves as, about where; empty for what never moves
    std::string moves;
    glm::vec3 pivot{0.0f};
};

// The parts of the model called `name`
const std::vector<Part>& Find(const std::string& name);

// Whether there is one of that name
bool Has(const std::string& name);

// Every model there is, by name
std::vector<std::string> Names();

// What is pinned to a noticeboard, about the board's own foot
struct Pin
{
    const char* name = "";
    glm::vec3 at{0.0f};
};
std::vector<Pin> Pins(uint64_t seed);

} // namespace PropKit

} // namespace pred
