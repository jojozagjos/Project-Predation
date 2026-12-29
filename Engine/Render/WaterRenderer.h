#pragma once

#include "Engine/Render/Mesh.h"
#include "Engine/Render/Waves.h"

#include <bgfx/bgfx.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <vector>

namespace pred
{
class ShaderLibrary;
struct Environment;

// Open water
class WaterRenderer
{
public:
    static constexpr int kMostRipples = 16;
    static constexpr int kMostLamps = 8; // the lamps given back by it

    bool Init(ShaderLibrary& shaders);
    void Shutdown();

    // How it looks this frame
    struct Look
    {
        glm::vec3 tint{0.03f, 0.06f, 0.07f}; // its own colour, deep
        float clarity = 2.5f;
        float rain = 0.0f;                   // how hard it rains on it, 0 to 1
        float wind = 3.0f;                   // metres a second
        float seconds = 0.0f;                // the waves' clock
        float skyBrightness = 1.0f;
        bool linear = true;
        int kind = 0;
        bool below = false;                  // seen from under it
        Waves waves;                         // what moves its surface (water only)
        // Where its mesh is finest (SiteTerrain::WaterMesh)
        glm::vec2 fineMiddle{0.0f};
        float fineReach = 0.0f;
        // Under a roof (a flooded building's)
        bool roofed = false;
        // Rings going out on it from where something moved in it
        std::vector<glm::vec4> ripples;
        // How far its mesh is raised as it is drawn, metres
        float lift = 0.0f;
        // What stands up through it
        std::vector<glm::vec3> posts;
        // The low cloud along the horizon, and how much of the horizon it is
        glm::vec3 overcast{0.0f};
        float overcastShare = 0.0f;
        // Weather between it and the eye (PostProcess::DrawStorm), with one pixel of the picture
        bgfx::TextureHandle storm = BGFX_INVALID_HANDLE;
        glm::vec2 pixel{0.0f};
        // The last picture (PostProcess::LastPicture)
        bgfx::TextureHandle last = BGFX_INVALID_HANDLE;
        glm::mat4 lastClip{1.0f};
        glm::vec4 lastEye{0.0f};
        glm::vec4 lastDepth{0.0f};
    };

    // Into `view`, tested against the world's depth in `depthTest`'s convention and writing none
    void Draw(bgfx::ViewId view, uint64_t depthTest, const Mesh& mesh, const Environment& environment, const glm::vec3& eye, const Look& look);

private:
    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uEye = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSky = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uHorizon = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSun = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSecondSun = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSecondShare = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAmbient = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFogParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRim = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uHaze = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFarHaze = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTint = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTorchAt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTorchAim = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTorchLight = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uKind = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLift = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWaves = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWaveParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRipples = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPosts = BGFX_INVALID_HANDLE;
    static constexpr int kMostPosts = 8;
    bgfx::UniformHandle m_sStorm = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sLast = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWasClip = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWasEye = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWasDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uStorm = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLamps = BGFX_INVALID_HANDLE;
    // x = 1 drawing its depth alone, 0 its colour
    bgfx::UniformHandle m_uViewOrigin = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uPass = BGFX_INVALID_HANDLE;
};

} // namespace pred
