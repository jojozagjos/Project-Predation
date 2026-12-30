#pragma once

#include "Engine/Render/PlanetLook.h"

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <vector>

namespace pred
{
class ShaderLibrary;

// Planets, stars and rings, drawn as they look from space (Shaders/planet)
class PlanetRenderer
{
public:
    bool Init(ShaderLibrary& shaders);
    void Shutdown();
    bool IsValid() const { return bgfx::isValid(m_program); }

    // Where the camera is, how bright the picture is, and how many pixels a radian of view is across
    void SetCamera(const glm::vec3& eye, float exposure, float pixelsPerRadian);
    // Once a frame, before anything is drawn
    void NewFrame();
    // Its maps made and kept though it is not drawn, once a frame after NewFrame
    void Keep(const PlanetLook& look);
    // A new body's face all made in the frame it is first drawn, not a little each frame
    void SetAtOnce(bool atOnce) { m_atOnce = atOnce; }
    // Off, a body is worked out as it is drawn and never changes over to its maps
    void SetFromMaps(bool fromMaps) { m_useMaps = fromMaps; }
    void SetOutput(bool linear, uint64_t depthTest);
    // A planet or moon
    void Body(bgfx::ViewId view, const glm::mat4& model, const PlanetLook& look, const glm::vec3& towardsLight,
              const glm::vec3& lightColor, float drift);
    // A place on the next bodies drawn being come down to (until ClearSite)
    void SetSite(const glm::vec3& middle, const glm::vec3& colour, float all, float gone);
    void ClearSite();
    // Whether the next bodies drawn are behind everything else in the picture, whatever their depth
    void SetBehind(bool behind, float depth, const glm::vec4& fog = glm::vec4(0.0f), float everywhere = 0.0f, float space = 0.0f);
    void SetFarLand(const glm::vec4& eye, const glm::vec4& fog, const glm::vec4& haze, const glm::vec3& fogColor, const glm::mat3& turn);
    // The cloud over the site in place of the world's own (cloud_deck.sh)
    void SetFarDeck(const glm::vec4& deck, const glm::vec4& lie, const glm::vec3& lit, float all, float gone);
    // A star, and the glow round it
    void Star(bgfx::ViewId view, bgfx::ViewId glowView, const glm::vec3& at, float radius, const glm::vec3& color,
              const glm::vec3& cameraRight, const glm::vec3& cameraUp, float time);
    // A planet's rings
    void Rings(bgfx::ViewId view, const glm::mat4& model, const PlanetLook& look, const glm::vec3& towardsLight,
               const glm::vec3& lightColor);
    // Lines: an orbit, a route
    void Line(const glm::vec3& a, const glm::vec3& b, uint32_t abgr);
    void FlushLines(bgfx::ViewId view);

private:
    void SetLook(const PlanetLook& look, const glm::vec3& towardsLight, const glm::vec3& lightColor, float mode, float drift);
    // A body's baked face
    struct Baked
    {
        uint64_t key = 0;
        bgfx::TextureHandle surface = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle detail = BGFX_INVALID_HANDLE;
        bgfx::FrameBufferHandle target = BGFX_INVALID_HANDLE;
        int rows = 0;
        uint64_t doneFrame = 0;
        uint64_t wanted = 0;
    };
    // The baked face of a body that looks like this
    Baked* BakedFor(const PlanetLook& look);
    void BakeStrip(Baked& baked, const PlanetLook& look);
    void Forget(Baked& baked);

    struct Vertex
    {
        float x, y, z;
        float nx, ny, nz;
        float u, v;
    };
    struct LineVertex
    {
        float x, y, z;
        uint32_t abgr;
    };

    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_behindProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_lineProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_bakeProgram = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSurface = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sDetail = BGFX_INVALID_HANDLE;
    std::vector<Baked> m_baked;
    uint64_t m_frame = 1;
    bool m_bakedThisFrame = false;
    bool m_atOnce = false;
    bool m_useMaps = true;
    float m_pixelsPerRadian = 0.0f;
    bgfx::VertexLayout m_layout;
    bgfx::VertexLayout m_lineLayout;
    bgfx::VertexBufferHandle m_sphereVertices = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle m_sphereIndices = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uA = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uB = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uC = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uD = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uE = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLight = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLightColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMode = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uEye = BGFX_INVALID_HANDLE;
    // A body's rings for the shadow they cast on it
    bgfx::UniformHandle m_uRingPole = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uRingSize = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTrace = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSite = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSiteColor = BGFX_INVALID_HANDLE;
    glm::vec4 m_site{0.0f};
    bgfx::UniformHandle m_uBehind = BGFX_INVALID_HANDLE;
    glm::vec4 m_behind{0.0f};
    bgfx::UniformHandle m_uBehindFog = BGFX_INVALID_HANDLE;
    glm::vec4 m_behindFog{0.0f};
    bgfx::UniformHandle m_uTowns = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWeather = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFar = BGFX_INVALID_HANDLE;
    glm::vec4 m_far[7]{};
    bgfx::UniformHandle m_uFarTurn = BGFX_INVALID_HANDLE;
    glm::mat4 m_farTurn{1.0f};
    glm::vec4 m_siteColor{0.0f};
    glm::vec3 m_eye{0.0f};
    float m_exposure = 1.0f;
    bool m_linear = false;
    uint64_t m_depthTest = BGFX_STATE_DEPTH_TEST_LESS;
    std::vector<LineVertex> m_lines;
};

} // namespace pred
