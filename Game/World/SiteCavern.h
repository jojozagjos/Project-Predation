#pragma once

#include "Engine/Render/Mesh.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <vector>

namespace pred
{
// A cave so large that a whole site stands on its floor, open to the sky by one hole over the landing pad
class SiteCavern
{
public:
    // How far the land outside is over its floor, and how high its roof is at most
    static constexpr float kLand = 62.0f;
    static constexpr float kHigh = 46.0f;
    // How far past its wall the rock goes on before the land's own ground takes over
    static constexpr float kRim = 26.0f;
    // How far across the hole is from its middle, more or less
    static constexpr float kHoleAcross = 20.0f;

    struct Pillar
    {
        glm::vec2 at{0.0f};
        float radius = 5.0f; // at its waist
        float high = 0.0f;   // of one standing up from the floor alone, its radius then that of its foot
    };

    void Plan(uint32_t seed, const glm::vec2& middle, float half, const glm::vec2& landing, float floor);
    bool There() const { return m_there; }

    // How far a place is past its wall; less than nought inside
    float Wall(float x, float z) const;
    // How high its roof is over a place, in the world, as the rock is without its small shapes
    float Roof(float x, float z) const;
    // How far a place is outside the hole in the roof at its lower edge; less than nought under it
    float Hole(float x, float z) const;
    // How much daylight reaches the floor there
    float Lit(float x, float z) const;
    // Whether a point is in it, under the rock or under the hole
    bool Inside(const glm::vec3& at) const;
    float Floor() const { return m_floor; }

    void AddPillar(const Pillar& pillar) { m_pillars.push_back(pillar); }
    const std::vector<Pillar>& Pillars() const { return m_pillars; }
    // Whether a place on the floor is within `margin` of a pillar's foot
    bool OnPillar(const glm::vec2& at, float margin) const;

    // Its rock: the walls, the roof and the pillars seen from inside, and the land over them, `land` giving how high the ground is up there
    struct Rock
    {
        MeshData inside;
        MeshData over;
    };
    Rock Build(const std::function<float(float, float)>& land) const;

private:
    bool m_there = false;
    uint32_t m_seed = 0;
    glm::vec2 m_middle{0.0f};
    float m_half = 150.0f;
    glm::vec2 m_landing{0.0f};
    float m_floor = 0.0f;
    std::vector<Pillar> m_pillars;
};
} // namespace pred
