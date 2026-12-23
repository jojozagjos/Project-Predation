#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <glm/vec2.hpp>
#include "Engine/Render/Mesh.h"

#include <glm/vec3.hpp>

#include <cstddef>
#include <vector>

namespace pred
{
struct Environment;

// Where a stream goes over an edge: the sheet of water down the rock
struct Fall
{
    // Across it, edge to edge
    static constexpr int kLanes = 13;

    // The run of its stream's line it falls over
    size_t stream = 0;
    size_t from = 0;
    size_t to = 0;
    glm::vec3 lip{0.0f};
    glm::vec3 foot{0.0f};
    glm::vec2 way{0.0f, 1.0f};
    float half = 1.0f;
    float halfFoot = 1.0f;
    int steps = 1;
    // How far out from the lip it is, by height then lane
    std::vector<float> out;

    float Drop() const { return lip.y - foot.y; }
    // How hard it lands, 0 to 1
    float Power() const;
    glm::vec3 At(int step, int lane) const;
    // How much of its water comes down on something `tall` metres high standing at `at`, 0 to 1
    float On(const glm::vec3& at, float tall) const;
    // Frozen as it fell: columns of ice run together down the rock, icicles off its lip, heaped at its foot
    MeshData Frozen(uint32_t seed) const;
    // The spray and the mist off its foot
    void Spray(double seconds, const glm::vec3& wind, const Environment& light, const glm::vec3& eye, std::vector<Sprite>& into) const;
};

} // namespace pred
