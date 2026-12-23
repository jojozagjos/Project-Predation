#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
// Water thrown up where something breaks its surface
class Splashes
{
public:
    // At `at` on the surface, as hard as `strength`, the water's own colour `tint`
    void Emit(const glm::vec3& at, float strength, const glm::vec3& tint);
    // A great body coming up through it or going down: `across` metres of it thrown up
    void Heave(const glm::vec3& at, float across, float strength, const glm::vec3& tint);
    void Update(float dt);
    void Sprites(std::vector<Sprite>& out, const glm::vec3& light, const glm::vec3& fog, float fogStart, float fogEnd, const glm::vec3& eye) const;
    void Clear() { m_drops.clear(); }

private:
    struct Drop
    {
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 tint{1.0f};
        float level = 0.0f;
        float age = 0.0f;
        float life = 1.0f;
        float size = 0.03f;
        bool foam = false;  // the puff where it broke
    };
    float Random();

    std::vector<Drop> m_drops;
    uint32_t m_state = 0x51A5Bu;
};

} // namespace pred
