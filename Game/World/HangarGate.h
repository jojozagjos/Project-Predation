#pragma once

#include "Engine/Scene/Scene.h"

#include <glm/vec3.hpp>

#include <string>
#include <vector>

namespace pred
{
class MeshLibrary;

// The solid gate across a hangar's mouth: two leaves to a side, sliding away into the wall behind one another (stations.glb)
class HangarGate
{
public:
    // `sill`: the middle of the mouth on the deck. `out`: +1 where it opens to +z, -1 to -z. `wide`: the mouth, across
    void Build(Scene& scene, MeshLibrary& meshes, const std::string& model, const glm::vec3& sill, float out, float wide);
    void Clear(Scene& scene);
    bool Built() const { return !m_leaves.empty(); }
    // Open so much, all of it moved by `off`
    void Set(Scene& scene, float open, const glm::vec3& off = glm::vec3(0.0f));
    void SetHeld(Scene& scene, bool held);
    float Open() const { return m_open; }

private:
    struct Leaf
    {
        Entity entity;
        int side = 1;
        int place = 0; // 0 in the middle, 1 beside it
    };
    std::vector<Leaf> m_leaves;
    glm::vec3 m_sill{0.0f};
    glm::vec3 m_off{0.0f};
    float m_out = 1.0f;
    float m_wide = 1.0f;
    float m_open = -1.0f;
};
} // namespace pred
