#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace pred
{

class ShaderLibrary;
struct Environment;

// The sky, drawn as one triangle behind everything else.
//
// Not a box and not a sphere. Either would need geometry, a size chosen against the far plane, and
// care that the player never reaches the edge of it; a triangle at the far plane needs none of that,
// because the sky is not a thing in the world -- it is what is left where nothing in the world was
// drawn. The colours come from the same Environment the lighting uses, so the sky a player sees and
// the sky the surfaces reflect are the same sky rather than two things that have to be kept in step.
class SkyRenderer
{
public:
    bool Init(ShaderLibrary& shaders);
    void Shutdown();
    bool IsValid() const { return bgfx::isValid(m_program); }

    // `view` and `projection` are the camera's. The translation is taken out of the view: the sky is
    // infinitely far away, so walking must not move it. Behind a picture already drawn (`behind`), only where nothing of it
    // was -- at the far end of the depth, tested against it; otherwise over everything, first.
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
    bgfx::UniformHandle m_uStarTurn = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTorch = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOwnRings = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uUp = BGFX_INVALID_HANDLE;

public:
    // How bright the sky is drawn, as a multiplier. The lighting is not changed by it -- this is the
    // backdrop, not the ambient the world is lit by, and the two are separate on purpose.
    void SetBrightness(float brightness) { m_brightness = brightness; }
    // The sky's colour low over the horizon in these, as it is drawn: what the land far off goes to with the air (Environment::farHaze).
    glm::vec3 Horizon(const Environment& environment) const;
    // As the world: linear light for post-processing, on the views that feed the screen.
    void SetLinearOutput(bool linear) { m_linear = linear; }

private:
    float m_brightness = 1.0f;
    bool m_linear = false;
};

} // namespace pred
