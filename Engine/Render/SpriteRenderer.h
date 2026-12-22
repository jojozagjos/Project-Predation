#pragma once

#include <bgfx/bgfx.h>
#include <glm/vec3.hpp>

#include <vector>

namespace pred
{
class ShaderLibrary;

// One soft blot of colour in the air
struct Sprite
{
    glm::vec3 at{0.0f};
    glm::vec3 colour{1.0f}; // linear light, lit and fogged already
    float alpha = 1.0f;
    float size = 0.05f;     // across, metres
    float length = 0.0f;    // along `along`, metres, for a streak
    glm::vec3 along{0.0f, -1.0f, 0.0f};
    // Torn into tongues, 0 to 1 (a flame), and which tearing
    float torn = 0.0f;
    float seed = 0.0f;
};

// Sprites drawn over the picture already there, blended, farthest first
class SpriteRenderer
{
public:
    bool Init(ShaderLibrary& shaders);
    void Shutdown();

    // Into `view`, in `depthTest`'s convention
    void Draw(bgfx::ViewId view, uint64_t depthTest, const glm::vec3& eye, std::vector<Sprite>& sprites);

private:
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout m_layout;
};

} // namespace pred
