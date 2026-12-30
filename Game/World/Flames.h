#pragma once

#include "Engine/Render/SpriteRenderer.h"

#include <cstdint>
#include <vector>

#include <glm/vec3.hpp>

namespace pred
{

// Burning fuel: the stream out of a burner, and what it leaves alight
class Flames
{
public:
    // A place left burning
    struct Patch
    {
        glm::vec3 at{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        float left = 0.0f; // seconds
        float age = 0.0f;
        uint32_t seed = 0;
    };
    static constexpr size_t kMostPatches = 96;
    static constexpr float kPatchRadius = 0.7f;

    // A tenth of a second of the stream, from `from` as far as `to`, where it splashes if it `lands`
    void Puff(const glm::vec3& from, const glm::vec3& to, bool lands, const glm::vec3& normal);
    // Leaves a surface burning, or feeds the fire already there
    void Light(const glm::vec3& at, const glm::vec3& normal, float seconds);
    // One tongue of flame, from something alight known as `burning`, leaning back as it moves at `carried`
    void Lick(const glm::vec3& at, float size, const glm::vec3& carried = glm::vec3(0.0f), uint32_t burning = 0);
    // What burns has moved, and most of each tongue on it with it
    void Carry(uint32_t burning, const glm::vec3& moved);

    void Update(float dt);
    void Sprites(std::vector<Sprite>& out) const;
    void Clear();

    const std::vector<Patch>& Patches() const { return m_patches; }
    // The patch burning at a place somebody stands, or null
    const Patch* Under(const glm::vec3& feet, float radius) const;

private:
    struct Gout
    {
        glm::vec3 at{0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 carried{0.0f};
        uint32_t burning = 0;
        glm::vec3 normal{0.0f};
        float reach = 0.0f; // metres left before it meets something
        float age = 0.0f;   // below nought until it leaves
        float life = 0.5f;
        float size = 0.2f;  // across, at its end
        bool lands = false;
        bool stream = false;
        bool landed = false;
        float seed = 0.0f;
    };
    struct Group
    {
        glm::vec3 middle{0.0f};
        float size = 0.0f;  // 0 on its own, 1 one of several
        float heart = 1.0f; // 1 in the midst of them
    };
    Group GroupOf(const Patch& patch) const;
    // `fewer`: 0 to 1, of the flames it would have on its own
    void Standing(std::vector<Sprite>& out, const Patch& patch, const Group& group, float strength, float fewer) const;
    void UnderCeiling(std::vector<Sprite>& out, const Patch& patch, const Group& group, float strength) const;
    float Random();
    std::vector<Gout> m_gouts;
    std::vector<Patch> m_patches;
    uint32_t m_seed = 0x51F15EEDu;
    float m_clock = 0.0f;
};

} // namespace pred
