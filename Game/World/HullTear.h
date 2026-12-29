#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
// A ragged hole torn through plating, and what is torn out of it: an outline on a plane, and how far through it goes
struct HullTear
{
    glm::vec3 at{0.0f}; // the middle of it, on the plane
    glm::vec3 along{1.0f, 0.0f, 0.0f};
    glm::vec3 up{0.0f, 1.0f, 0.0f};
    glm::vec3 out{0.0f, 0.0f, 1.0f};
    std::vector<glm::vec2> edge; // along and up from the middle, once round it
    float from = 0.0f;           // along `out`
    float to = 1.0f;

    // An outline so wide and high, no lower than `foot` under its middle
    static std::vector<glm::vec2> Ragged(const glm::vec2& half, float foot, int points, float rough, uint32_t seed);

    // A mesh standing at `where`, in its own frame, with the hole cut out of it, or only what was in the hole
    MeshData Without(const MeshData& mesh, const glm::mat4& where) const;
    MeshData Within(const MeshData& mesh, const glm::mat4& where) const;
    bool Touches(const AABB& box) const;

    // How far out along each point of the edge the mesh goes, or `none`
    std::vector<float> Reach(const MeshData& mesh, float none) const;
    // The hole's own sides, from the plane out to there
    MeshData Sides(const std::vector<float>& reach, uint32_t seed) const;
    // Through a wall, from its inside face at `near` with a smaller hole in it to its outside at `far`, on to there: what it was built of, in torn layers
    MeshData Throat(const std::vector<glm::vec2>& inner, float near, float far, const std::vector<float>& reach, uint32_t seed) const;
    // Frames broken off in it, pipes snapped short, and cables hanging clear of whoever walks through
    MeshData Loose(const std::vector<glm::vec2>& inner, float near, float far, const std::vector<float>& reach, uint32_t seed) const;
    // How far out the skin is all round the edge, and the cut set to go through only that; empty where it isn't one skin
    std::vector<float> Fit(const MeshData& skin);
    // A hole through the skin alone, closed so far behind it, its ribs across it
    MeshData Pit(const std::vector<float>& reach, float depth, uint32_t seed) const;
    // Plating bent out round the edge of it
    MeshData Shards(const std::vector<float>& reach, float longest, uint32_t colour, uint32_t seed) const;

private:
    MeshData Cut(const MeshData& mesh, const glm::mat4& where, bool keepInside) const;
    glm::vec3 At(const glm::vec2& p, float deep) const { return at + along * p.x + up * p.y + out * deep; }
};

// What is left of a hollow thing below `at` along its z, snapped off there: the end of it ragged, its inside dark and closed off further in
MeshData BrokenOff(const MeshData& mesh, float at, uint32_t seed);
// Plating buckled outwards by up to `most` from the middle of a box so big, but not within w of `keep`
void Crumple(MeshData& mesh, const glm::vec3& middle, const glm::vec3& half, const glm::quat& turn, float most, const glm::vec4& keep, uint32_t seed);
// Soot on a mesh standing at `where`, round each place (xyz, and how far w), going up from it further than down
void Soot(MeshData& mesh, const glm::mat4& where, const std::vector<glm::vec4>& from);
} // namespace pred
