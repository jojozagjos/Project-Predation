#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace pred
{
class ShaderLibrary;
struct Environment;

// The sky, drawn as one triangle behind everything else
class SkyRenderer
{
public:
    bool Init(ShaderLibrary& shaders);
    void Shutdown();
    bool IsValid() const { return bgfx::isValid(m_program); }

    // `view` and `projection` are the camera's
    void Draw(bgfx::ViewId view, const Environment& environment, const glm::mat4& viewMatrix,
              const glm::mat4& projection, bool behind = false);

private:
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_triangle = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout m_layout;

    bgfx::UniformHandle m_uRays = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uZenith = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uHorizon = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uGround = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSun = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSun2 = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSun2Color = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uGrade = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSpace = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPlanet = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPlanetA = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPlanetB = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPlanetC = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPlanetD = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPlanetE = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBodies = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRings = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRingColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAir = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uClouds = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBolt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uNebula = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uHider = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSight = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uStarTurn = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTorch = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOwnRings = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uUp = BGFX_INVALID_HANDLE;

public:
    // How bright the sky is drawn, as a multiplier
    void SetBrightness(float brightness) { m_brightness = brightness; }
    // The sky's colour low over the horizon in these, as it is drawn
    glm::vec3 Horizon(const Environment& environment) const;
    // The clear sky straight up, before the haze
    static glm::vec3 Overhead(const Environment& environment);
    // How far the fog has closed in on the sky low down
    static float ClosedIn(const Environment& environment);
    // As the world
    void SetLinearOutput(bool linear) { m_linear = linear; }

private:
    float m_brightness = 1.0f;
    bool m_linear = false;
};

} // namespace pred
