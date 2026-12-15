#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>

#include <functional>
#include <vector>

namespace pred
{
// A signed distance sampled on a regular grid
struct DistanceGrid
{
    glm::vec3 origin{0.0f};
    float cell = 0.02f;     // the spacing between corners
    int nx = 0;
    int ny = 0;
    int nz = 0;
    std::vector<float> values;

    size_t Index(int x, int y, int z) const
    {
        return static_cast<size_t>(x) + static_cast<size_t>(nx) * (static_cast<size_t>(y) + static_cast<size_t>(ny) * static_cast<size_t>(z));
    }
    glm::vec3 Corner(int x, int y, int z) const
    {
        return origin + glm::vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)) * cell;
    }
};

// Fills a grid covering `min` to `max` from a distance function
DistanceGrid SampleDistance(const glm::vec3& min, const glm::vec3& max, float cell,
                            const std::function<float(const glm::vec3&)>& distance);

// The surface through a distance grid, as triangles
MeshData SurfaceNets(const DistanceGrid& grid);

} // namespace pred
