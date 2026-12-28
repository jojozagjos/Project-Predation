#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>

namespace pred
{
// Where a shadow map stands and what it looks at, worked out without touching the graphics device
struct ShadowFit
{
    glm::mat4 view{1.0f};
    glm::mat4 projection{1.0f};
    float texelSize = 0.0f;
};

// `homogeneousDepth` is the backend's clip convention
ShadowFit FitShadowMap(const glm::vec3& centre, const glm::vec3& direction, float radius, float depth,
                       uint16_t resolution, bool homogeneousDepth, const glm::vec3& anchor = glm::vec3(0.0f));

// An orthographic depth render of the world from one direction
class ShadowMap
{
public:
    // `resolution` is the square texture's size
    bool Init(uint16_t resolution, bgfx::ProgramHandle program);
    // The same map with another grain, empty until it is next drawn
    bool Resize(uint16_t resolution);
    void Shutdown();
    bool IsValid() const { return bgfx::isValid(m_frameBuffer); }

    // Aims the map along `direction` at a box `radius` metres across, centred on `centre`
    void Fit(const glm::vec3& centre, const glm::vec3& direction, float radius, float depth, const glm::vec3& anchor = glm::vec3(0.0f));

    // The same map aimed as a cone, for a light that has a place
    void FitSpot(const glm::vec3& position, const glm::vec3& direction, float outerDegrees,
                 float range);

    // Points a view at this map, ready for meshes to be submitted to it
    void BindRange() const;
    void Begin(bgfx::ViewId view) const;

    bgfx::ProgramHandle Program() const { return m_program; }
    bgfx::TextureHandle Texture() const { return m_texture; }

    // World position -> this map's texture coordinates
    const glm::mat4& TextureMatrix() const { return m_textureMatrix; }

    // Distance in metres from the light along its axis, for a world position P, is dot
    const glm::vec4& Axis() const { return m_axis; }

    float TexelSize() const { return m_texelSize; }
    // Whether anything in a sphere can throw a shadow into what this map covers (Fit)
    bool Covers(const glm::vec3& centre, float radius) const;
    uint16_t Resolution() const { return m_resolution; }

private:
    bgfx::FrameBufferHandle m_frameBuffer = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_texture = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE; // owned by the ShaderLibrary
    uint16_t m_resolution = 0;
    float m_texelSize = 0.0f;
    float m_depthRange = 0.0f;
    float m_radius = 0.0f;
    bgfx::UniformHandle m_uRange = BGFX_INVALID_HANDLE;

    glm::mat4 m_view{1.0f};
    glm::mat4 m_projection{1.0f};
    glm::mat4 m_textureMatrix{1.0f};
    glm::vec4 m_axis{0.0f, -1.0f, 0.0f, 0.0f};
};

} // namespace pred
