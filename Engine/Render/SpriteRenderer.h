#pragma once

#include <bgfx/bgfx.h>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace pred
{
class ShaderLibrary;

// One soft blot of colour in the air
struct Sprite
{
    enum class Look : uint8_t
    {
        Soft,     // a round blot, fading out to its edge
        Flame,    // burning on and on, its foot at the bottom
        Fireball, // a gout of fire, over its frame from alight to smoke
        Puff,     // smoke or dust, over its frame from thrown to thinned
        Spray,    // liquid thrown up out of the bottom of it, over its frame from thick to gone
        Drop,
        Glass,    // a broken piece
        Spark,
        Chip,     // a broken piece of something solid
        Bubble    // of air, under water
    };
    glm::vec3 at{0.0f};
    glm::vec3 colour{1.0f}; // linear light, lit and fogged already
    float alpha = 1.0f;
    float size = 0.05f;     // across, metres
    float length = 0.0f;    // along `along`, metres, for a streak
    glm::vec3 along{0.0f, -1.0f, 0.0f};
    // With `along`, the way across it: laid flat so rather than turned to the eye
    glm::vec3 across{0.0f};
    Look look = Look::Soft;
    float frame = 0.0f;     // how far through its look, 0 to 1
    float seed = 0.0f;      // which of many
    float turn = 0.0f;      // radians, one turned to the eye
    float glow = 0.0f;      // 1: light laid over what is behind it
    float clear = 0.0f;     // 1: water and not blood; for fire, how much smoke it gives
};

// Sprites drawn over the picture already there, blended, farthest first
class SpriteRenderer
{
public:
    bool Init(ShaderLibrary& shaders);
    void Shutdown();
    // Assets/Textures/effects: flame, fireball, puff, spray
    void SetSheets(const std::array<bgfx::TextureHandle, 4>& sheets) { m_sheets = sheets; }

    // Into `view`, in `depthTest`'s convention
    void Draw(bgfx::ViewId view, uint64_t depthTest, const glm::vec3& eye, std::vector<Sprite>& sprites);

private:
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    std::vector<std::pair<float, uint32_t>> m_order; // how far off squared, and which
    std::array<bgfx::UniformHandle, 4> m_samplers{bgfx::UniformHandle{bgfx::kInvalidHandle}, {bgfx::kInvalidHandle}, {bgfx::kInvalidHandle}, {bgfx::kInvalidHandle}};
    std::array<bgfx::TextureHandle, 4> m_sheets{bgfx::TextureHandle{bgfx::kInvalidHandle}, {bgfx::kInvalidHandle}, {bgfx::kInvalidHandle}, {bgfx::kInvalidHandle}};
    bgfx::VertexLayout m_layout;
};

} // namespace pred
