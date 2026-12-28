#include "Engine/Render/ShadowMap.h"

#include "Engine/Core/Log.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
bool ShadowMap::Init(uint16_t resolution, bgfx::ProgramHandle program)
{
    if (!bgfx::isValid(program))
    {
        PRED_LOG_ERROR(Render, "ShadowMap: no depth program");
        return false;
    }
    const uint32_t caps = bgfx::getCaps()->formats[bgfx::TextureFormat::R32F];
    if ((caps & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) == 0)
    {
        PRED_LOG_WARN(Render, "ShadowMap: this GPU cannot render to R32F; shadows are off");
        return false;
    }

    m_program = program;
    m_uRange = bgfx::createUniform("u_shadowRange", bgfx::UniformType::Vec4);
    return Resize(resolution);
}

bool ShadowMap::Resize(uint16_t resolution)
{
    if (bgfx::isValid(m_frameBuffer))
    {
        bgfx::destroy(m_frameBuffer);
        m_frameBuffer = BGFX_INVALID_HANDLE;
    }
    m_resolution = resolution;

    // Point sampling and clamped edges
    m_texture = bgfx::createTexture2D(resolution, resolution, false, 1, bgfx::TextureFormat::R32F,
                                      BGFX_TEXTURE_RT | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT |
                                          BGFX_SAMPLER_MIP_POINT | BGFX_SAMPLER_U_CLAMP |
                                          BGFX_SAMPLER_V_CLAMP);
    if (!bgfx::isValid(m_texture))
    {
        PRED_LOG_ERROR(Render, "ShadowMap: could not create a {}x{} target", resolution, resolution);
        return false;
    }

    const bgfx::TextureHandle depth =
        bgfx::createTexture2D(resolution, resolution, false, 1, bgfx::TextureFormat::D24S8,
                              BGFX_TEXTURE_RT_WRITE_ONLY);
    const bgfx::TextureHandle attachments[] = {m_texture, depth};
    // The frame buffer owns both textures from here
    m_frameBuffer = bgfx::createFrameBuffer(2, attachments, true);
    if (!bgfx::isValid(m_frameBuffer))
    {
        PRED_LOG_ERROR(Render, "ShadowMap: could not create the frame buffer");
        return false;
    }

    PRED_LOG_INFO(Render, "Shadow map ready: {}x{}", resolution, resolution);
    return true;
}

void ShadowMap::Shutdown()
{
    if (bgfx::isValid(m_frameBuffer))
    {
        bgfx::destroy(m_frameBuffer); // takes its attachments with it
    }
    m_frameBuffer = BGFX_INVALID_HANDLE;
    m_texture = BGFX_INVALID_HANDLE;
    m_program = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_uRange))
    {
        bgfx::destroy(m_uRange);
    }
    m_uRange = BGFX_INVALID_HANDLE;
}

ShadowFit FitShadowMap(const glm::vec3& centre, const glm::vec3& direction, float radius, float depth,
                       uint16_t resolution, bool homogeneousDepth, const glm::vec3& anchor)
{
    ShadowFit fit;
    if (resolution == 0)
    {
        return fit;
    }
    radius = std::max(radius, 1.0f);
    fit.texelSize = (radius * 2.0f) / static_cast<float>(resolution);

    glm::vec3 forward = direction;
    if (glm::length(forward) < 1e-4f)
    {
        forward = glm::vec3(0.0f, -1.0f, 0.0f);
    }
    forward = glm::normalize(forward);
    // Any up vector will do as long as it is not the direction itself
    const glm::vec3 up =
        std::abs(forward.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);

    // Quantise where the map stands, in the light's own frame
    const glm::mat4 lightRotation = glm::lookAtRH(glm::vec3(0.0f), forward, up);
    // From the anchor
    glm::vec3 inLight = glm::vec3(lightRotation * glm::vec4(centre - anchor, 1.0f));
    inLight.x = std::round(inLight.x / fit.texelSize) * fit.texelSize;
    inLight.y = std::round(inLight.y / fit.texelSize) * fit.texelSize;
    const glm::vec3 snappedCentre =
        anchor + glm::vec3(glm::inverse(lightRotation) * glm::vec4(inLight, 1.0f));

    const glm::vec3 eye = snappedCentre - forward * (depth * 0.5f);
    fit.view = glm::lookAtRH(eye, eye + forward, up);
    fit.projection = homogeneousDepth
                         ? glm::orthoRH_NO(-radius, radius, -radius, radius, 0.0f, depth)
                         : glm::orthoRH_ZO(-radius, radius, -radius, radius, 0.0f, depth);
    return fit;
}

void ShadowMap::Fit(const glm::vec3& centre, const glm::vec3& direction, float radius, float depth, const glm::vec3& anchor)
{
    if (m_resolution == 0)
    {
        return;
    }
    const bgfx::Caps* caps = bgfx::getCaps();
    const ShadowFit fit =
        FitShadowMap(centre, direction, radius, depth, m_resolution, caps->homogeneousDepth, anchor);
    m_texelSize = fit.texelSize;
    m_radius = radius;
    m_view = fit.view;
    m_projection = fit.projection;

    // World -> texture coordinates
    const float flipY = caps->originBottomLeft ? 0.5f : -0.5f;
    glm::mat4 toTexture(1.0f);
    toTexture[0][0] = 0.5f;
    toTexture[1][1] = flipY;
    toTexture[3][0] = 0.5f;
    toTexture[3][1] = 0.5f;
    m_textureMatrix = toTexture * m_projection * m_view;

    // Distance from the *back* of the map for a world point
    m_depthRange = depth;
    m_axis = glm::vec4(m_view[0][2], m_view[1][2], m_view[2][2], depth + m_view[3][2]);
}

bool ShadowMap::Covers(const glm::vec3& centre, float radius) const
{
    // In the light's view the map is a box
    const glm::vec3 inLight = glm::vec3(m_view * glm::vec4(centre, 1.0f));
    return std::abs(inLight.x) <= m_radius + radius && std::abs(inLight.y) <= m_radius + radius && inLight.z <= radius;
}

void ShadowMap::FitSpot(const glm::vec3& position, const glm::vec3& direction, float outerDegrees,
                        float range)
{
    if (m_resolution == 0)
    {
        return;
    }
    const bgfx::Caps* caps = bgfx::getCaps();

    glm::vec3 forward = direction;
    if (glm::length(forward) < 1e-4f)
    {
        forward = glm::vec3(0.0f, -1.0f, 0.0f);
    }
    forward = glm::normalize(forward);
    const glm::vec3 up =
        std::abs(forward.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);

    const float fov = glm::radians(std::clamp(outerDegrees * 2.0f + 12.0f, 10.0f, 170.0f));
    const float nearPlane = 0.08f;
    m_depthRange = std::max(range, nearPlane + 0.5f);

    m_texelSize = 0.0f;
    m_view = glm::lookAtRH(position, position + forward, up);
    m_projection = caps->homogeneousDepth ? glm::perspectiveRH_NO(fov, 1.0f, nearPlane, m_depthRange)
                                          : glm::perspectiveRH_ZO(fov, 1.0f, nearPlane, m_depthRange);

    const float flipY = caps->originBottomLeft ? 0.5f : -0.5f;
    glm::mat4 toTexture(1.0f);
    toTexture[0][0] = 0.5f;
    toTexture[1][1] = flipY;
    toTexture[3][0] = 0.5f;
    toTexture[3][1] = 0.5f;
    m_textureMatrix = toTexture * m_projection * m_view;

    // The same plane equation as the orthographic case
    m_axis = glm::vec4(m_view[0][2], m_view[1][2], m_view[2][2], m_depthRange + m_view[3][2]);
}

void ShadowMap::BindRange() const
{
    // Set per draw, not once per map, and the reason is worth the four lines
    const float range[4] = {m_depthRange, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uRange, range);
}

void ShadowMap::Begin(bgfx::ViewId view) const
{
    if (!IsValid())
    {
        return;
    }
    bgfx::setViewFrameBuffer(view, m_frameBuffer);
    bgfx::setViewRect(view, 0, 0, m_resolution, m_resolution);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, 1.0f, 0);
    bgfx::setViewTransform(view, glm::value_ptr(m_view), glm::value_ptr(m_projection));
    bgfx::touch(view);
}

} // namespace pred
