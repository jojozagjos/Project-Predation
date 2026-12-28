#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace pred
{
struct SuitAsset;

// The space a held thing takes up, in its own frame
class SolidShape
{
public:
    void Clear();
    // Called for every part of it, then Close once
    void Add(const MeshData& mesh, const glm::mat4& transform);
    // Only what of it is in a box
    void Add(const MeshData& mesh, const glm::mat4& transform, const glm::vec3& low, const glm::vec3& high);
    void Close();
    bool Empty() const { return m_solid.empty(); }
    bool Inside(const glm::vec3& p) const;
    glm::vec3 Middle() const { return m_low + glm::vec3(m_cells) * (m_cell * 0.5f); }
    glm::vec3 Half() const { return glm::vec3(m_cells) * (m_cell * 0.5f); }

private:
    std::vector<glm::vec3> m_corners; // three to a triangle, until it is closed
    std::vector<uint8_t> m_solid;
    glm::ivec3 m_cells{0};
    glm::vec3 m_low{0.0f};
    float m_cell = 0.0f;
};

// As far open as a finger goes; one at it still touches the thing
inline constexpr float kFingerOpenest = -0.35f;
// How far each joint of a hand closes: by digit from the thumb, then by link from the knuckle
using FingerClose = std::array<std::array<float, 3>, 5>;

// Every finger closed until it touches. `hand` takes the suit as modelled into the thing's own frame;
// a finger that meets nothing closes as far as `rest` says, and none closes further than `most`
FingerClose FitFingers(const SuitAsset& suit, int hand, const glm::mat4& handToShape, const SolidShape& shape, const std::array<float, 5>& rest, float most);

} // namespace pred
