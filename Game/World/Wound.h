#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/glm.hpp>

#include <cstdint>

namespace pred
{

struct Bite
{
    glm::vec3 at{0.0f}; // on the surface
    float radius = 0.07f;
    float deepest = 0.055f;
    uint32_t seed = 1;
};

// The corner of a mesh nearest a point that looks no further down than `lowest` along `up`
struct NearestCorner
{
    glm::vec3 at{0.0f};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    float away = 1.0e9f;
};
NearestCorner FindCorner(const MeshData& mesh, const glm::vec3& near, const glm::vec3& up, float lowest);

// A mouthful out of a closed skin of cloth: a ragged hole torn in it and soaked round about, and the flesh that shows through it
MeshData TakeBite(MeshData& mesh, const Bite& bite);

} // namespace pred
