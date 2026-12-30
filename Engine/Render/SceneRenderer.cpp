#include "Engine/Render/SceneRenderer.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Workers.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"
#include "Engine/Render/SkyRenderer.h"
#include "Engine/Scene/Scene.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/vector_relational.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>

namespace pred
{
namespace
{
// The sun's map is the one whose edges are looked at directly
constexpr uint16_t kSunShadowSize = 4096;
constexpr uint16_t kSunShadowSmall = 2048;
constexpr uint16_t kSkyShadowSize = 512;
// The near sun map
constexpr uint16_t kSunNearShadowSize = 2048;
// Over a whole site
constexpr uint16_t kSunFarShadowSize = 4096;
constexpr uint16_t kSunFarShadowSmall = 2048;
constexpr float kSunFarSmallUnder = 50.0f; // a shorter shadow distance than this has the small one
// The main sun map's reach beside the shadow distance
constexpr float kSunReach = 1.5f;
constexpr float kSunFarDepthRange = 4.2f; // of how far it reaches
constexpr float kSunFarSmallest = 0.75f;
constexpr float kSunNearDistance = 12.0f;
// Not drawn into the wide map: smaller than the first from past the near one, than a door from past its reach, or indoors from past the last
constexpr float kSmallCaster = 0.3f;
constexpr float kDoorCaster = 1.45f;
constexpr float kDoorCasterReach = 34.0f;
constexpr float kIndoorCasterReach = 20.0f;
// The shadow distance all of these are for; a shorter one brings them in
constexpr float kUsualDistance = 64.0f;
// How far off a lamp in a room lights it, seen from out of doors
constexpr float kRoomLampReach = 80.0f;
// The torch's
constexpr uint16_t kSpotShadowSize = 1024;
// How far the maps reach along their own axis, half of it towards the light from the player
constexpr float kShadowDepthRange = 600.0f;
// Too small to be worth a draw
constexpr float kTinyCullRadius = 3.0f;
constexpr float kTinyCullRatio = 0.0022f;
// Readied out of sight each frame (SceneRenderer::FirstDraw)
constexpr int kReadiedMost = 32;
// Bigger than this, a thing is tried by the box round it as well as the ball
constexpr float kBoxedRadius = 0.6f;
constexpr size_t kReadiedTriangles = 150000;
// Slots of the scene a worker looks through at a time
constexpr uint32_t kSlotsEach = 1024;
// Too small to be worth drawing its depth first (SceneRenderer::DepthFirst), by the same measure
constexpr float kDepthFirstRatio = 0.03f;

// How the shaders are told a material is cut out (u_materialParams.w)
float CutoutKind(const Material& material)
{
    return !material.cutout ? material.bends ? 0.3f : 0.0f : material.cover ? 2.0f + (material.shaped ? 1.0f : 0.0f) + (material.bloom ? 2.0f : 0.0f) : material.undersea ? 1.4f : material.still ? 1.25f : 1.0f;
}

// A mesh as a sphere in the world
bool WorldSphere(const Mesh& mesh, const glm::mat4& model, glm::vec3& centre, float& radius)
{
    if (!mesh.bounds.IsValid())
    {
        return false;
    }
    centre = glm::vec3(model * glm::vec4((mesh.bounds.min + mesh.bounds.max) * 0.5f, 1.0f));
    const float scale = std::max({glm::length(glm::vec3(model[0])), glm::length(glm::vec3(model[1])), glm::length(glm::vec3(model[2]))});
    radius = glm::length(mesh.bounds.max - mesh.bounds.min) * 0.5f * scale;
    return true;
}
} // namespace

const SceneRenderer::Placed& SceneRenderer::PlacedOf(Entity entity, const Transform& transform, const Mesh& mesh)
{
    if (m_placed.size() <= entity.index)
    {
        m_placed.resize(entity.index + 1024u);
    }
    Placed& placed = m_placed[entity.index];
    if (!placed.known || placed.at.position != transform.position || placed.at.rotation != transform.rotation || placed.at.scale != transform.scale ||
        placed.bounds.min != mesh.bounds.min || placed.bounds.max != mesh.bounds.max)
    {
        placed.at = transform;
        placed.bounds = mesh.bounds;
        placed.centre = transform.position;
        placed.radius = 0.0f;
        placed.sized = WorldSphere(mesh, transform.Matrix(), placed.centre, placed.radius);
        placed.known = true;
    }
    return placed;
}

bool SceneRenderer::InHiddenRegion(const glm::vec3& centre, float radius) const
{
    // By the middle of its bounds
    const auto in = [&](const std::pair<glm::vec3, glm::vec3>& box)
    { return glm::all(glm::greaterThanEqual(centre, box.first)) && glm::all(glm::lessThanEqual(centre, box.second)); };
    return (in(m_hiddenRooms) && radius * 2.0f <= glm::distance(m_hiddenRooms.first, m_hiddenRooms.second)) || std::any_of(m_hiddenRegions.begin(), m_hiddenRegions.end(), in);
}

float SceneRenderer::Reach() const
{
    return std::clamp(m_shadowSettings.distance / kUsualDistance, 0.4f, 1.0f);
}

bool SceneRenderer::TooFarIndoors(const MeshRenderer& renderer, const glm::vec3& centre, float radius, const glm::vec3& eye) const
{
    const bool another = m_outOfDoors || centre.x < m_ownLow.x || centre.x > m_ownHigh.x || centre.z < m_ownLow.y || centre.z > m_ownHigh.y;
    return another && renderer.outdoorDistance > 0.0f && glm::distance(centre, eye) - radius > renderer.outdoorDistance * Reach();
}

bool SceneRenderer::OutOfReach(const glm::vec3& centre) const
{
    return m_onlyNear.w > 0.0f && glm::distance(centre, glm::vec3(m_onlyNear)) > m_onlyNear.w;
}

bool SceneRenderer::Init(ShaderLibrary& shaders)
{
    m_program = shaders.LoadProgram("vs_mesh", "fs_mesh");
    if (!bgfx::isValid(m_program))
    {
        PRED_LOG_ERROR(Render, "SceneRenderer: failed to load the mesh program");
        return false;
    }

    m_depthProgram = shaders.LoadProgram("vs_mesh", "fs_mesh_depth");
    m_depthCutProgram = shaders.LoadProgram("vs_mesh", "fs_mesh_depth_cut");

    m_uBaseColor = bgfx::createUniform("u_baseColor", bgfx::UniformType::Vec4);
    m_uMaterialParams = bgfx::createUniform("u_materialParams", bgfx::UniformType::Vec4);
    m_uEmissive = bgfx::createUniform("u_emissive", bgfx::UniformType::Vec4);
    m_uLightDirection = bgfx::createUniform("u_lightDirection", bgfx::UniformType::Vec4);
    m_uLightColor = bgfx::createUniform("u_lightColor", bgfx::UniformType::Vec4);
    m_uSecondSun = bgfx::createUniform("u_secondSun", bgfx::UniformType::Vec4);
    m_uSecondShare = bgfx::createUniform("u_secondShare", bgfx::UniformType::Vec4);
    m_uAmbientSky = bgfx::createUniform("u_ambientSky", bgfx::UniformType::Vec4);
    m_uAmbientGround = bgfx::createUniform("u_ambientGround", bgfx::UniformType::Vec4);
    m_uFogColor = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    m_uFogParams = bgfx::createUniform("u_fogParams", bgfx::UniformType::Vec4);
    m_uMist = bgfx::createUniform("u_mist", bgfx::UniformType::Vec4);
    m_uShutRoom = bgfx::createUniform("u_shutRoom", bgfx::UniformType::Vec4, 2);
    m_uOwnBuilding = bgfx::createUniform("u_ownBuilding", bgfx::UniformType::Vec4);
    m_uFogFrom = bgfx::createUniform("u_fogFrom", bgfx::UniformType::Vec4);
    m_uFarLand = bgfx::createUniform("u_farLand", bgfx::UniformType::Vec4);
    m_uFarColor = bgfx::createUniform("u_farColor", bgfx::UniformType::Vec4);
    m_uFarHaze = bgfx::createUniform("u_farHaze", bgfx::UniformType::Vec4);
    m_uDeck = bgfx::createUniform("u_deck", bgfx::UniformType::Vec4);
    m_uCameraPosition = bgfx::createUniform("u_cameraPosition", bgfx::UniformType::Vec4);
    m_uGrade = bgfx::createUniform("u_grade", bgfx::UniformType::Vec4);
    m_uOutput = bgfx::createUniform("u_output", bgfx::UniformType::Vec4);
    m_uLights = bgfx::createUniform("u_lights", bgfx::UniformType::Vec4,
                                    static_cast<uint16_t>(kMaxPunctualLights * kLightStride / 4));
    m_uSunShadowMtx = bgfx::createUniform("u_sunShadowMtx", bgfx::UniformType::Mat4);
    m_uSunShadowAxis = bgfx::createUniform("u_sunShadowAxis", bgfx::UniformType::Vec4);
    m_uSunShadowParams = bgfx::createUniform("u_sunShadowParams", bgfx::UniformType::Vec4);
    m_uSkyShadowMtx = bgfx::createUniform("u_skyShadowMtx", bgfx::UniformType::Mat4);
    m_uSkyShadowAxis = bgfx::createUniform("u_skyShadowAxis", bgfx::UniformType::Vec4);
    m_uSkyShadowParams = bgfx::createUniform("u_skyShadowParams", bgfx::UniformType::Vec4);
    m_sBaseColor = bgfx::createUniform("s_baseColor", bgfx::UniformType::Sampler);
    m_sNormalMap = bgfx::createUniform("s_normalMap", bgfx::UniformType::Sampler);
    m_sBlendColor = bgfx::createUniform("s_blendColor", bgfx::UniformType::Sampler);
    m_uSurfaceParams = bgfx::createUniform("u_surfaceParams", bgfx::UniformType::Vec4);
    m_sSteepColor = bgfx::createUniform("s_steepColor", bgfx::UniformType::Sampler);
    m_sSteepNormal = bgfx::createUniform("s_steepNormal", bgfx::UniformType::Sampler);
    m_sBlendNormal = bgfx::createUniform("s_blendNormal", bgfx::UniformType::Sampler);
    m_uBlendParams = bgfx::createUniform("u_blendParams", bgfx::UniformType::Vec4);
    m_uBlendShape = bgfx::createUniform("u_blendShape", bgfx::UniformType::Vec4);
    m_uSteepParams = bgfx::createUniform("u_steepParams", bgfx::UniformType::Vec4);
    m_uWearParams = bgfx::createUniform("u_wearParams", bgfx::UniformType::Vec4);
    m_uWind = bgfx::createUniform("u_wind", bgfx::UniformType::Vec4);
    m_uSurfaceWeather = bgfx::createUniform("u_surfaceWeather", bgfx::UniformType::Vec4);
    m_uShelter = bgfx::createUniform("u_shelter", bgfx::UniformType::Vec4);
    m_uBlown = bgfx::createUniform("u_blown", bgfx::UniformType::Vec4, static_cast<uint16_t>(Environment::kMostBlownIn * 2));
    m_uMarks = bgfx::createUniform("u_marks", bgfx::UniformType::Vec4, 3);
    m_uWalkers = bgfx::createUniform("u_walkers", bgfx::UniformType::Vec4, static_cast<uint16_t>(m_walkersNow.size()));
    m_uGroundParams = bgfx::createUniform("u_groundParams", bgfx::UniformType::Vec4);
    m_sSunShadow = bgfx::createUniform("s_sunShadow", bgfx::UniformType::Sampler);
    m_uSunNearShadowMtx = bgfx::createUniform("u_sunNearShadowMtx", bgfx::UniformType::Mat4);
    m_uSunNearShadowAxis = bgfx::createUniform("u_sunNearShadowAxis", bgfx::UniformType::Vec4);
    m_uSunNearShadowParams = bgfx::createUniform("u_sunNearShadowParams", bgfx::UniformType::Vec4);
    m_sSunNearShadow = bgfx::createUniform("s_sunNearShadow", bgfx::UniformType::Sampler);
    m_uSunFarShadowMtx = bgfx::createUniform("u_sunFarShadowMtx", bgfx::UniformType::Mat4);
    m_uSunFarShadowAxis = bgfx::createUniform("u_sunFarShadowAxis", bgfx::UniformType::Vec4);
    m_uSunFarShadowParams = bgfx::createUniform("u_sunFarShadowParams", bgfx::UniformType::Vec4);
    m_uSunFarShadowTexel = bgfx::createUniform("u_sunFarShadowTexel", bgfx::UniformType::Vec4);
    m_sSunFarShadow = bgfx::createUniform("s_sunFarShadow", bgfx::UniformType::Sampler);
    m_sSkyShadow = bgfx::createUniform("s_skyShadow", bgfx::UniformType::Sampler);
    m_uSpotShadowMtx = bgfx::createUniform("u_spotShadowMtx", bgfx::UniformType::Mat4);
    m_uSpotShadowAxis = bgfx::createUniform("u_spotShadowAxis", bgfx::UniformType::Vec4);
    m_uSpotShadowParams = bgfx::createUniform("u_spotShadowParams", bgfx::UniformType::Vec4);
    m_uShadowTexelWorld = bgfx::createUniform("u_shadowTexelWorld", bgfx::UniformType::Vec4);
    m_sSpotShadow = bgfx::createUniform("s_spotShadow", bgfx::UniformType::Sampler);
    m_uClipPlane = bgfx::createUniform("u_clipPlane", bgfx::UniformType::Vec4);
    m_uReflectParams = bgfx::createUniform("u_reflectParams", bgfx::UniformType::Vec4);
    m_uMirrorPlane = bgfx::createUniform("u_mirrorPlane", bgfx::UniformType::Vec4);
    m_sReflection = bgfx::createUniform("s_reflection", bgfx::UniformType::Sampler);
    m_uWasClip = bgfx::createUniform("u_wasClip", bgfx::UniformType::Mat4);
    m_uWasEye = bgfx::createUniform("u_wasEye", bgfx::UniformType::Vec4);
    m_uWasDepth = bgfx::createUniform("u_wasDepth", bgfx::UniformType::Vec4);
    m_sLampShadow = bgfx::createUniform("s_lampShadow", bgfx::UniformType::Sampler);
    m_uLampShadowParams = bgfx::createUniform("u_lampShadowParams", bgfx::UniformType::Vec4);
    m_uOrganic = bgfx::createUniform("u_organic", bgfx::UniformType::Vec4);
    m_uOrganicBeat = bgfx::createUniform("u_organicBeat", bgfx::UniformType::Vec4);
    m_uViewOrigin = bgfx::createUniform("u_viewOrigin", bgfx::UniformType::Vec4);

    // The clustered lamps' three textures
    const uint64_t exact = BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP;
    m_lightData = bgfx::createTexture2D(kClusterLightTexels, kClusterMostLights, false, 1, bgfx::TextureFormat::RGBA32F, exact);
    m_clusterGrid = bgfx::createTexture2D(kClusterAcross * kClusterUp, kClusterSlices, false, 1, bgfx::TextureFormat::RG32F, exact);
    m_lightIndex = bgfx::createTexture2D(kClusterIndexRow, kClusterIndexRows, false, 1, bgfx::TextureFormat::RGBA16, exact);
    m_sLightData = bgfx::createUniform("s_lightData", bgfx::UniformType::Sampler);
    m_sClusterGrid = bgfx::createUniform("s_clusterGrid", bgfx::UniformType::Sampler);
    m_sLightIndex = bgfx::createUniform("s_lightIndex", bgfx::UniformType::Sampler);
    m_uClusterParams = bgfx::createUniform("u_clusterParams", bgfx::UniformType::Vec4);
    m_uClusterDepth = bgfx::createUniform("u_clusterDepth", bgfx::UniformType::Vec4);
    m_uClusterForward = bgfx::createUniform("u_clusterForward", bgfx::UniformType::Vec4);
    m_uClusterViewProj = bgfx::createUniform("u_clusterViewProj", bgfx::UniformType::Mat4);
    m_uThing = bgfx::createUniform("u_thing", bgfx::UniformType::Mat4);
    m_uFullbright = bgfx::createUniform("u_fullbright", bgfx::UniformType::Vec4);

    // Occlusion is not required for a picture
    const bgfx::ProgramHandle depthProgram = shaders.LoadProgram("vs_shadow", "fs_shadow");
    m_shadowCutProgram = shaders.LoadProgram("vs_shadow_cut", "fs_shadow_cut");
    m_decalProgram = shaders.LoadProgram("vs_decal", "fs_decal");
    m_markProgram = shaders.LoadProgram("vs_mark", "fs_mark");
    m_uMark = bgfx::createUniform("u_mark", bgfx::UniformType::Vec4, 5);
    m_sMarkDepth = bgfx::createUniform("s_markDepth", bgfx::UniformType::Sampler);
    m_sCutout = bgfx::createUniform("s_cutout", bgfx::UniformType::Sampler);
    m_shadowsReady = bgfx::isValid(depthProgram) &&
                     m_sunShadow.Init(kSunShadowSize, depthProgram) &&
                     m_sunNearShadow.Init(kSunNearShadowSize, depthProgram) &&
                     m_sunFarShadow.Init(kSunFarShadowSize, depthProgram) &&
                     m_skyShadow.Init(kSkyShadowSize, depthProgram) &&
                     m_spotShadow.Init(kSpotShadowSize, depthProgram);
    if (!m_shadowsReady)
    {
        PRED_LOG_WARN(Render, "SceneRenderer: no shadow maps; the sun and sky reach everywhere");
    }
    m_lampShadows.Init(depthProgram);

    PRED_LOG_INFO(Render, "SceneRenderer initialized");
    return true;
}

void SceneRenderer::UpdateGroundMap(int size, int x, int y, int across, const uint16_t* texels)
{
    if (!bgfx::isValid(m_marksTexture))
    {
        m_marksTexture = bgfx::createTexture2D(static_cast<uint16_t>(size), static_cast<uint16_t>(size), false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_NONE);
        const bgfx::Memory* none = bgfx::alloc(static_cast<uint32_t>(size) * static_cast<uint32_t>(size) * 8u);
        std::memset(none->data, 0, none->size);
        bgfx::updateTexture2D(m_marksTexture, 0, 0, 0, 0, static_cast<uint16_t>(size), static_cast<uint16_t>(size), none);
    }
    bgfx::updateTexture2D(m_marksTexture, 0, 0, static_cast<uint16_t>(x), static_cast<uint16_t>(y), static_cast<uint16_t>(across), static_cast<uint16_t>(across),
                          bgfx::copy(texels, static_cast<uint32_t>(across) * static_cast<uint32_t>(across) * 8u));
}

void SceneRenderer::Shutdown()
{
    if (bgfx::isValid(m_marksTexture))
    {
        bgfx::destroy(m_marksTexture);
        m_marksTexture = BGFX_INVALID_HANDLE;
    }
    for (bgfx::TextureHandle* texture : {&m_lightData, &m_clusterGrid, &m_lightIndex})
    {
        if (bgfx::isValid(*texture))
        {
            bgfx::destroy(*texture);
            *texture = BGFX_INVALID_HANDLE;
        }
    }
    for (bgfx::UniformHandle* handle : {&m_sLightData, &m_sClusterGrid, &m_sLightIndex, &m_uClusterParams, &m_uClusterDepth,
                                        &m_uClusterForward, &m_uClusterViewProj, &m_uThing, &m_uFullbright})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
            *handle = BGFX_INVALID_HANDLE;
        }
    }
    m_lampShadows.Shutdown();
    for (bgfx::UniformHandle* handle : {&m_sLampShadow, &m_uLampShadowParams, &m_uOrganic, &m_uOrganicBeat, &m_uViewOrigin})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    m_sunShadow.Shutdown();
    m_sunNearShadow.Shutdown();
    m_sunFarShadow.Shutdown();
    m_skyShadow.Shutdown();
    m_spotShadow.Shutdown();
    m_shadowsReady = false;

    const bgfx::UniformHandle uniforms[] = {
        m_uBaseColor,      m_uMaterialParams,  m_uEmissive,        m_uLightDirection,
        m_uLightColor,     m_uSecondSun,       m_uSecondShare,     m_uAmbientSky,      m_uAmbientGround,   m_uFogColor,
        m_uFogParams,      m_uMist,            m_uShutRoom,        m_uOwnBuilding,        m_uFogFrom,         m_uFarLand,         m_uFarColor,        m_uFarHaze,         m_uDeck,            m_uCameraPosition,  m_uGrade,           m_uLights,
        m_uSunShadowMtx,   m_uSunShadowAxis,   m_uSunShadowParams, m_uSkyShadowMtx,
        m_uSkyShadowAxis,  m_uSkyShadowParams, m_sBaseColor,       m_sSunShadow,
        m_sSkyShadow,      m_uClipPlane,       m_uReflectParams,   m_sReflection,      m_uMirrorPlane, m_uWasClip, m_uWasEye, m_uWasDepth,
        m_uSpotShadowMtx,  m_uSpotShadowAxis,  m_uSpotShadowParams, m_sSpotShadow,
        m_uShadowTexelWorld, m_uSunNearShadowMtx, m_uSunNearShadowAxis, m_uSunNearShadowParams,
        m_sSunNearShadow, m_sNormalMap, m_sBlendColor, m_uSurfaceParams,
        m_sSteepColor, m_sSteepNormal, m_sBlendNormal, m_uBlendParams, m_uBlendShape, m_uSteepParams, m_uWearParams, m_uWind, m_uSurfaceWeather, m_uShelter, m_uBlown, m_uMark, m_sMarkDepth, m_uMarks, m_uWalkers, m_uGroundParams, m_uSunFarShadowMtx, m_uSunFarShadowAxis,
        m_uSunFarShadowParams, m_uSunFarShadowTexel, m_sSunFarShadow};
    for (const bgfx::UniformHandle handle : uniforms)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
    }
    m_uBaseColor = m_uMaterialParams = m_uEmissive = BGFX_INVALID_HANDLE;
    m_uLightDirection = m_uLightColor = m_uSecondSun = m_uSecondShare = m_uAmbientSky = m_uAmbientGround = BGFX_INVALID_HANDLE;
    m_uFogColor = m_uFogParams = m_uMist = m_uShutRoom = m_uOwnBuilding = m_uFogFrom = m_uFarLand = m_uFarColor = m_uFarHaze = m_uDeck = m_uCameraPosition = BGFX_INVALID_HANDLE;
    m_uGrade = m_uLights = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_uOutput))
    {
        bgfx::destroy(m_uOutput);
    }
    m_uOutput = BGFX_INVALID_HANDLE;
    m_uSunShadowMtx = m_uSunShadowAxis = m_uSunShadowParams = BGFX_INVALID_HANDLE;
    m_uSkyShadowMtx = m_uSkyShadowAxis = m_uSkyShadowParams = BGFX_INVALID_HANDLE;
    m_sBaseColor = m_sSunShadow = m_sSkyShadow = BGFX_INVALID_HANDLE;
    m_uWasClip = m_uWasEye = m_uWasDepth = BGFX_INVALID_HANDLE;
    m_uClipPlane = m_uReflectParams = m_sReflection = m_uMirrorPlane = BGFX_INVALID_HANDLE;
    m_uSpotShadowMtx = m_uSpotShadowAxis = m_uSpotShadowParams = m_sSpotShadow = BGFX_INVALID_HANDLE;
    m_uShadowTexelWorld = BGFX_INVALID_HANDLE;
    m_uSunNearShadowMtx = m_uSunNearShadowAxis = m_uSunNearShadowParams = m_sSunNearShadow = BGFX_INVALID_HANDLE;
    m_uSunFarShadowMtx = m_uSunFarShadowAxis = m_uSunFarShadowParams = m_uSunFarShadowTexel = m_sSunFarShadow = BGFX_INVALID_HANDLE;
    m_sNormalMap = m_sBlendColor = m_uSurfaceParams = BGFX_INVALID_HANDLE;
    m_sSteepColor = m_sSteepNormal = m_sBlendNormal = m_uBlendParams = m_uBlendShape = m_uSteepParams = m_uWearParams = m_uWind = m_uSurfaceWeather = m_uShelter = m_uBlown = m_uMark = m_sMarkDepth = m_uMarks = m_uWalkers = m_uGroundParams = BGFX_INVALID_HANDLE;

    if (bgfx::isValid(m_reflectionTarget))
    {
        bgfx::destroy(m_reflectionTarget);
    }
    m_reflectionTarget = BGFX_INVALID_HANDLE;
    m_reflectionTexture = BGFX_INVALID_HANDLE;
    m_reflectionWidth = m_reflectionHeight = 0;
    m_reflectionReady = false;

    // The programs themselves are owned by the ShaderLibrary
    m_program = BGFX_INVALID_HANDLE;
    m_shadowCutProgram = BGFX_INVALID_HANDLE;
    m_decalProgram = m_markProgram = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_sCutout))
    {
        bgfx::destroy(m_sCutout);
    }
    m_sCutout = BGFX_INVALID_HANDLE;
}

// Uniforms that are the same for every mesh in a pass
void SceneRenderer::SetEnvironmentUniforms(const Environment& environment,
                                           const glm::vec3& cameraPosition, bool withShadows)
{
    // Shader wants the direction *towards* the light
    const glm::vec3 towardsLight = glm::normalize(-environment.sunDirection);
    const float lightDirection[4] = {towardsLight.x, towardsLight.y, towardsLight.z, 0.0f};
    const float lightColor[4] = {environment.sunColor.r, environment.sunColor.g, environment.sunColor.b,
                                 environment.sunIntensity};
    // Lightning (Environment::lightning) is the sky lighting up
    const glm::vec3 flash = glm::vec3(0.75f, 0.8f, 1.0f) * std::max(environment.lightning, 0.0f);
    const glm::vec3 fog = environment.fogColor + flash * 0.12f;
    const float ambientSky[4] = {environment.ambientSky.r, environment.ambientSky.g, environment.ambientSky.b, std::max(environment.lightning, 0.0f)};
    const float ambientGround[4] = {environment.ambientGround.r, environment.ambientGround.g, environment.ambientGround.b, 0.0f};
    // w: the haze thinning with height
    const float fogColor[4] = {fog.r, fog.g, fog.b, environment.fogHeight > 1.0f ? 1.0f / environment.fogHeight : 0.0f};
    // w: how hazy the air is, for light to show in it
    const float haze = environment.airApart ? 0.0f : std::clamp(environment.airHaze, 0.0f, 1.5f);
    const float fogParams[4] = {environment.fogStart, environment.fogEnd, environment.eyeOutdoors, haze};
    const float cameraPos[4] = {cameraPosition.x, cameraPosition.y, cameraPosition.z, 0.0f};

    bgfx::setUniform(m_uLightDirection, lightDirection);
    bgfx::setUniform(m_uLightColor, lightColor);
    const glm::vec3 share = environment.secondSunShare;
    const glm::vec4 second{glm::vec3(environment.secondSun), share.r + share.g + share.b > 1.0e-3f && environment.secondSun.w > 0.0f ? 1.0f : 0.0f};
    const glm::vec4 secondShare{share * second.w, 0.0f};
    bgfx::setUniform(m_uSecondSun, glm::value_ptr(second));
    bgfx::setUniform(m_uSecondShare, glm::value_ptr(secondShare));
    bgfx::setUniform(m_uAmbientSky, ambientSky);
    bgfx::setUniform(m_uAmbientGround, ambientGround);
    bgfx::setUniform(m_uFogColor, fogColor);
    bgfx::setUniform(m_uFogParams, fogParams);
    // z: the eye in water, Environment::eyeInMedium
    const float mist[4] = {environment.mistTop, std::clamp(environment.mistAmount, 0.0f, 1.0f), std::clamp(environment.eyeInMedium, 0.0f, 1.0f), 0.0f};
    bgfx::setUniform(m_uMist, mist);
    const glm::vec4 shutRoom[2] = {glm::vec4(environment.shutRoomLow, std::clamp(environment.shutRoom, 0.0f, 1.0f)), glm::vec4(environment.shutRoomHigh, environment.shutRoomLight)};
    bgfx::setUniform(m_uShutRoom, glm::value_ptr(shutRoom[0]), 2);
    const glm::vec4 ownBuilding = !m_outOfDoors && m_ownLow.x > -1.0e8f ? glm::vec4(m_ownLow + 0.6f, m_ownHigh - 0.6f) : glm::vec4(0.0f);
    bgfx::setUniform(m_uOwnBuilding, glm::value_ptr(ownBuilding));
    // The fog measured from a point on the ground
    const float fogFrom[4] = {environment.fogFrom.x, environment.fogFrom.z, std::clamp(environment.fogFromAmount, 0.0f, 1.0f), std::max(environment.fogFromReach, 1.0f)};
    bgfx::setUniform(m_uFogFrom, fogFrom);
    // What it comes round to there
    const float farLand[4] = {std::clamp(environment.farLand, 0.0f, 1.0f), environment.farOffset.x, environment.farOffset.y, environment.fogFrom.y};
    bgfx::setUniform(m_uFarLand, farLand);
    const float farColor[4] = {environment.farColor.r, environment.farColor.g, environment.farColor.b, 0.0f};
    bgfx::setUniform(m_uFarColor, farColor);
    bgfx::setUniform(m_uFarHaze, glm::value_ptr(environment.farHaze));
    // The cloud deck's shadow
    bgfx::setUniform(m_uDeck, glm::value_ptr(environment.deckShadow));
    bgfx::setUniform(m_uCameraPosition, cameraPos);
    const float wind[4] = {environment.wind.x, environment.wind.y, environment.windClock, environment.stormWind};
    bgfx::setUniform(m_uWind, wind);
    m_windNow = glm::make_vec4(wind);
    m_cameraNow = glm::make_vec4(cameraPos);
    const float surfaceWeather[4] = {std::clamp(environment.wetness, 0.0f, 1.0f), std::clamp(environment.snowCover, 0.0f, 1.0f),
                                     std::clamp(environment.shelterWet, 0.0f, 1.0f), std::clamp(environment.shelterSnow, 0.0f, 1.0f)};
    const float shelter[4] = {environment.shelter.x, environment.shelter.y, environment.shelter.z, environment.waterLevel};
    bgfx::setUniform(m_uShelter, shelter);
    bgfx::setUniform(m_uBlown, environment.blownIn.data(), static_cast<uint16_t>(environment.blownIn.size()));
    const bool marked = environment.marked && bgfx::isValid(m_marksTexture);
    const float groundParams[4] = {marked ? 1.0f : 0.0f, environment.waterClock, environment.waterWets, environment.waterReach};
    bgfx::setUniform(m_uGroundParams, groundParams);
    m_groundParamsNow = glm::make_vec4(groundParams);
    m_marksNow = {environment.marks, environment.marksTint, environment.cover};
    bgfx::setUniform(m_uMarks, m_marksNow.data(), 3);
    m_walkersNow[0] = {static_cast<float>(environment.walkerCount), environment.shapedCover ? 1.0f : 0.0f, 0.0f, 0.0f};
    std::copy(environment.walkers.begin(), environment.walkers.end(), m_walkersNow.begin() + 1);
    bgfx::setUniform(m_uWalkers, m_walkersNow.data(), static_cast<uint16_t>(m_walkersNow.size()));
    bgfx::setUniform(m_uSurfaceWeather, surfaceWeather);
    m_surfaceWeatherNow = glm::make_vec4(surfaceWeather);

    const float grade[4] = {environment.exposure, environment.contrast, m_shadowSettings.indoorLight,
                            withShadows ? static_cast<float>(m_shadowSettings.debugView) : 0.0f};
    bgfx::setUniform(m_uGrade, grade);

    // The lights are chosen per surface
    PackLights(environment);
    const float listed[4] = {static_cast<float>(kClusterAcross), static_cast<float>(kClusterUp), static_cast<float>(kClusterSlices), 0.0f};
    bgfx::setUniform(m_uClusterParams, listed);
    const float fullbright[4] = {m_fullbright && withShadows ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uFullbright, fullbright);

    // The occlusion maps
    const bool sun = withShadows && m_shadowsReady && m_shadowSettings.sunEnabled;
    const bool sky = withShadows && m_shadowsReady && m_shadowSettings.skyEnabled;

    bgfx::setUniform(m_uSunShadowMtx, glm::value_ptr(m_sunShadow.TextureMatrix()));
    bgfx::setUniform(m_uSkyShadowMtx, glm::value_ptr(m_skyShadow.TextureMatrix()));
    bgfx::setUniform(m_uSunShadowAxis, glm::value_ptr(m_sunShadow.Axis()));
    bgfx::setUniform(m_uSkyShadowAxis, glm::value_ptr(m_skyShadow.Axis()));

    const float sunParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_sunShadow.Resolution(), 1)),
                                m_shadowSettings.sunBias, sun && m_shadowSettings.sunFar > 0.0f ? 0.5f + 0.5f * m_shadowSettings.sunFar : 0.0f,
                                m_shadowSettings.sunNormalOffset};
    const float skyParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_skyShadow.Resolution(), 1)),
                                m_shadowSettings.skyBias, sky ? 1.0f - m_shadowSettings.skyOpen : 0.0f,
                                m_shadowSettings.skyNormalOffset};
    bgfx::setUniform(m_uSunNearShadowMtx, glm::value_ptr(m_sunNearShadow.TextureMatrix()));
    bgfx::setUniform(m_uSunNearShadowAxis, glm::value_ptr(m_sunNearShadow.Axis()));
    const float nearParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_sunNearShadow.Resolution(), 1)),
                                 m_shadowSettings.sunBias, sun ? 1.0f : 0.0f, m_shadowSettings.sunNormalOffset};
    bgfx::setUniform(m_uSunNearShadowParams, nearParams);
    bgfx::setUniform(m_uSunFarShadowMtx, glm::value_ptr(m_sunFarShadow.TextureMatrix()));
    bgfx::setUniform(m_uSunFarShadowAxis, glm::value_ptr(m_sunFarShadow.Axis()));
    const float farParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_sunFarShadow.Resolution(), 1)),
                                m_shadowSettings.sunBias, sun && m_shadowSettings.sunFar > 0.0f ? 0.5f + 0.5f * m_shadowSettings.sunFar : 0.0f, m_shadowSettings.sunNormalOffset};
    bgfx::setUniform(m_uSunFarShadowParams, farParams);
    const float farTexel[4] = {m_sunFarShadow.TexelSize(), m_shadowSettings.skyOnlyAt.x, m_shadowSettings.skyOnlyAt.y, m_shadowSettings.skyOnlyAt.z};
    bgfx::setUniform(m_uSunFarShadowTexel, farTexel);
    bgfx::setUniform(m_uSunShadowParams, sunParams);
    bgfx::setUniform(m_uSkyShadowParams, skyParams);

    const bool spot = withShadows && m_shadowsReady && m_spotShadowLit;
    bgfx::setUniform(m_uSpotShadowMtx, glm::value_ptr(m_spotShadow.TextureMatrix()));
    bgfx::setUniform(m_uSpotShadowAxis, glm::value_ptr(m_spotShadow.Axis()));
    const float spotParams[4] = {
        1.0f / static_cast<float>(std::max<uint16_t>(m_spotShadow.Resolution(), 1)),
        m_shadowSettings.spotBias, spot ? 1.0f : 0.0f, m_shadowSettings.spotNormalOffset};
    bgfx::setUniform(m_uSpotShadowParams, spotParams);

    // How much world one texel of each map covers
    const float spotFar = m_spotShadow.Resolution() > 0
                              ? (2.0f * m_shadowSettings.spotRange) /
                                    static_cast<float>(m_spotShadow.Resolution())
                              : 0.0f;
    const float texelWorld[4] = {m_sunShadow.TexelSize(), m_skyShadow.TexelSize(), spotFar,
                                 m_sunNearShadow.TexelSize()};
    bgfx::setUniform(m_uShadowTexelWorld, texelWorld);
    const glm::vec4 lampParams = m_lampShadows.Params();
    bgfx::setUniform(m_uLampShadowParams, glm::value_ptr(lampParams));

    // No clip, and the mirror on if there is one to sample
    const float noClip[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const bool mirror = withShadows && m_reflectionReady;
    const bool last = withShadows && bgfx::isValid(m_lastPicture);
    m_reflectNow = {mirror ? 1.0f : 0.0f, last ? 1.0f : 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uClipPlane, noClip);
    bgfx::setUniform(m_uReflectParams, glm::value_ptr(m_reflectNow));
    if (last)
    {
        bgfx::setUniform(m_uWasClip, glm::value_ptr(m_lastClip));
        bgfx::setUniform(m_uWasEye, glm::value_ptr(m_lastEye));
        bgfx::setUniform(m_uWasDepth, glm::value_ptr(m_lastDepth));
    }
    bgfx::setUniform(m_uMirrorPlane, glm::value_ptr(m_reflectionPlane));
}

uint64_t SceneRenderer::DrawState() const
{
    uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z |

                   Depth::Test() | BGFX_STATE_CULL_CW | BGFX_STATE_MSAA;
    if (m_wireframe)
    {
        state |= BGFX_STATE_PT_LINES;
    }
    return state;
}

bool SceneRenderer::DepthFirst(const Material& material, bool small) const
{
    return !small && !m_wireframe && bgfx::isValid(m_depthProgram) && bgfx::isValid(m_depthCutProgram) && material.organic.x <= 0.5f && material.glass <= 0.0f;
}

void SceneRenderer::PlaceFrom(bgfx::ViewId view, const glm::mat4& model)
{
    const bool world = view == Renderer::kViewDepth || view == Renderer::kViewMain || view == Renderer::kViewTranslucent || view == Renderer::kViewDecals;
    const glm::vec4 from(world ? m_eye : glm::vec3(0.0f), 0.0f);
    glm::mat4 placed = model;
    placed[3] -= from;
    bgfx::setTransform(glm::value_ptr(placed));
    bgfx::setUniform(m_uViewOrigin, glm::value_ptr(from));
}

void SceneRenderer::SubmitDepthFirst(const Mesh& mesh, const Material& material, const glm::mat4& model, uint32_t order, int level, bool plainAgain)
{
    if (plainAgain)
    {
        // Nothing but where it is differs from the one before it
        glm::mat4 placed = model;
        placed[3] -= glm::vec4(m_eye, 0.0f);
        bgfx::setTransform(glm::value_ptr(placed));
        mesh.Bind(level);
        bgfx::setState(BGFX_STATE_WRITE_Z | Depth::Test() | BGFX_STATE_CULL_CW | BGFX_STATE_MSAA);
        bgfx::submit(Renderer::kViewDepth, m_depthProgram, order);
        return;
    }
    const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float nearer[4] = {0.0f, 0.0f, 0.0f, material.drawnNearer};
    const float cut[4] = {0.0f, 0.0f, material.soft ? -1.0f : 0.0f, CutoutKind(material)};
    bgfx::setUniform(m_uMaterialParams, cut);
    bgfx::setUniform(m_uOrganic, none);
    if (material.bends)
    {
        bgfx::setUniform(m_uWind, glm::value_ptr(m_windNow));
    }
    if (material.cutout && m_textures != nullptr)
    {
        // What bends it and cuts it out, set with each
        bgfx::setTexture(0, m_sBaseColor, m_textures->Get(material.baseColorTexture));
        bgfx::setUniform(m_uWind, glm::value_ptr(m_windNow));
        bgfx::setUniform(m_uWalkers, m_walkersNow.data(), static_cast<uint16_t>(m_walkersNow.size()));
        bgfx::setUniform(m_uSurfaceWeather, glm::value_ptr(m_surfaceWeatherNow));
        bgfx::setUniform(m_uCameraPosition, glm::value_ptr(m_cameraNow));
        bgfx::setUniform(m_uGroundParams, glm::value_ptr(m_groundParamsNow));
        if (material.soft && m_groundParamsNow.x > 0.5f)
        {
            bgfx::setUniform(m_uMarks, m_marksNow.data(), 3);
            bgfx::setTexture(4, m_sReflection, m_marksTexture);
        }
    }
    bgfx::setUniform(m_uOrganicBeat, nearer);
    PlaceFrom(Renderer::kViewDepth, model);
    mesh.Bind(level);
    // A card is seen from both sides
    bgfx::setState(BGFX_STATE_WRITE_Z | Depth::Test() | (material.cutout ? 0 : BGFX_STATE_CULL_CW) | BGFX_STATE_MSAA);
    bgfx::submit(Renderer::kViewDepth, material.cutout ? m_depthCutProgram : m_depthProgram, order);
}

uint64_t SceneRenderer::Look::Key() const
{
    // By its pictures first
    uint64_t key = 1469598103934665603ull;
    const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    for (const glm::vec4& value : values)
    {
        for (int i = 0; i < 4; ++i)
        {
            mix(std::bit_cast<uint32_t>(value[i]));
        }
    }
    return (static_cast<uint64_t>(pictures[0]) << 48) | (static_cast<uint64_t>(pictures[1]) << 32) | ((key ^ (key >> 32)) & 0xffffffffull);
}

SceneRenderer::Look SceneRenderer::LookOf(const Mesh& mesh, const Material& material) const
{
    Look look;
    look.values[0] = {material.baseColor, std::clamp(material.weathering, 0.0f, 1.0f)};
    look.values[1] = {material.metallic, material.roughness, material.soft ? -1.0f : material.reflectivity,
                      material.glass > 0.0f ? -1.0f - std::clamp(material.glass, 0.0f, 1.0f) : CutoutKind(material)};
    look.values[2] = {material.emissive, material.emissiveTextured ? 1.0f : material.emissiveByColour ? 2.0f : 0.0f};
    const bool soiled = material.organic.x <= 0.5f && (material.soil.w > 0.0f || material.soilOver > 0.0f);
    look.values[3] = soiled ? glm::vec4(0.0f, glm::vec3(material.soil)) : material.organic;
    if (material.glass > 0.0f)
    {
        look.values[3] = {0.0f, material.slid};
    }
    else if (material.organic.x <= 0.5f && material.drenched > 0.0f)
    {
        look.values[3].x = -std::min(material.drenched, 1.998f) - 2.0f * std::round(std::clamp(material.drenchedUp, 0.0f, 2.0f) * 50.0f);
    }
    look.values[4] = {soiled ? glm::vec3(material.soil.w, material.soilFrom, material.soilOver) : material.glass > 0.0f ? material.slides
                      : material.drenched > 0.0f ? glm::vec3(0.0f, material.soilFrom, 0.0f) : glm::vec3(material.organicBeat), material.drawnNearer};
    look.values[5] = {material.surfaceScale > 0.0f ? 1.0f / material.surfaceScale : 0.0f, std::clamp(material.surfaceKeep, 0.0f, 1.0f),
                      material.surfaceNatural ? 1.0f : 0.0f, material.surfaceOnRest && bgfx::isValid(mesh.restBuffer) ? 2.0f : material.surfaceOnThing ? (material.surfaceOnRest ? 1.25f : 1.0f) : 0.0f};
    // The steep set
    const bool steep = material.surfaceScale > 0.0f && material.steepScale > 0.0f && material.steepColorTexture.IsValid();
    look.values[6] = {material.steepTint, steep ? 1.0f / material.steepScale : material.overGround ? -1.0f : 0.0f};
    // The second ground set, in patches across the first
    const bool blended = material.surfaceScale > 0.0f && material.blendScale > 0.0f && material.blendColorTexture.IsValid();
    look.values[7] = {material.blendTint, blended ? 1.0f / material.blendScale : 0.0f};
    // z: the normal map by the mesh's own coordinates
    look.values[8] = {std::clamp(material.blendShare, 0.0f, 1.0f), std::max(material.blendShore, 0.0f),
                      material.normalByUV && material.surfaceScale <= 0.0f && material.normalTexture.IsValid() ? (material.normalPacked ? 2.0f : 1.0f) : 0.0f, std::max(material.weave, 0.0f)};
    // Worn paint
    look.values[9] = {material.bareMetal, material.surfaceScale > 0.0f ? material.surfaceWear : 0.0f};
    look.soft = material.soft;
    if (m_textures != nullptr)
    {
        const auto at = [this](TextureHandle texture) { return m_textures->Get(texture).idx; };
        const TextureHandle flat = m_textures->FlatNormal();
        look.pictures = {at(material.baseColorTexture),
                         at(material.normalTexture.IsValid() ? material.normalTexture : flat),
                         at(steep ? material.steepColorTexture : m_textures->White()),
                         at(steep && material.steepNormalTexture.IsValid() ? material.steepNormalTexture : flat),
                         at(blended ? material.blendColorTexture : m_textures->White()),
                         at(blended && material.blendNormalTexture.IsValid() ? material.blendNormalTexture : flat)};
        if (material.glass > 0.0f && bgfx::isValid(m_behindGlass))
        {
            look.pictures[4] = m_behindGlass.idx;
        }
    }
    return look;
}

void SceneRenderer::SetLook(const Look& look)
{
    const bgfx::UniformHandle uniforms[] = {m_uBaseColor, m_uMaterialParams, m_uEmissive, m_uOrganic, m_uOrganicBeat,
                                            m_uSurfaceParams, m_uSteepParams, m_uBlendParams, m_uBlendShape, m_uWearParams};
    for (size_t i = 0; i < std::size(uniforms); ++i)
    {
        bgfx::setUniform(uniforms[i], glm::value_ptr(look.values[i]));
    }
    if (m_textures == nullptr)
    {
        return;
    }
    // Always bound, whether or not it has them
    const std::pair<uint8_t, bgfx::UniformHandle> samplers[] = {{uint8_t{0}, m_sBaseColor},  {uint8_t{10}, m_sNormalMap},  {uint8_t{12}, m_sSteepColor},
                                                                {uint8_t{13}, m_sSteepNormal}, {uint8_t{11}, m_sBlendColor}, {uint8_t{14}, m_sBlendNormal}};
    for (size_t i = 0; i < std::size(samplers); ++i)
    {
        bgfx::setTexture(samplers[i].first, samplers[i].second, bgfx::TextureHandle{look.pictures[i]});
    }
    const bgfx::TextureHandle white = m_textures->Get({});
    const bool marked = look.soft && bgfx::isValid(m_marksTexture);
    // The mirror's own picture on the mirror alone, the last frame's on everything else
    const bool mirror = !marked && m_reflectNow.x > 0.5f && look.values[1].z > 0.0f;
    const bool last = !marked && !mirror && m_reflectNow.y > 0.5f;
    bgfx::setTexture(4, m_sReflection, marked ? m_marksTexture : last ? m_lastPicture : bgfx::isValid(m_reflectionTexture) ? m_reflectionTexture : white);
    const glm::vec4 reflect{mirror ? 1.0f : 0.0f, last ? 1.0f : 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uReflectParams, glm::value_ptr(reflect));
}

void SceneRenderer::BindShared()
{
    if (m_textures != nullptr)
    {
        const bgfx::TextureHandle white = m_textures->Get({});
        bgfx::setTexture(1, m_sSunShadow, m_shadowsReady ? m_sunShadow.Texture() : white);
        bgfx::setTexture(5, m_sSunNearShadow, m_shadowsReady ? m_sunNearShadow.Texture() : white);
        bgfx::setTexture(15, m_sSunFarShadow, m_shadowsReady ? m_sunFarShadow.Texture() : white);
        bgfx::setTexture(2, m_sSkyShadow, m_shadowsReady ? m_skyShadow.Texture() : white);
        bgfx::setTexture(3, m_sSpotShadow, m_shadowsReady ? m_spotShadow.Texture() : white);
        bgfx::setTexture(6, m_sLampShadow, m_lampShadows.Ready() ? m_lampShadows.Texture() : white);
    }
    BindClusterTextures();
}

void SceneRenderer::SetOutput(bool onScreen)
{
    const float output[4] = {m_linearOutput && onScreen ? 1.0f : 0.0f, onScreen && bgfx::isValid(m_behindGlass) ? 1.0f : 0.0f, 1.0f / static_cast<float>(m_outputSize.x), 1.0f / static_cast<float>(m_outputSize.y)};
    bgfx::setUniform(m_uOutput, output);
}

void SceneRenderer::SetThing(const Look& look, const glm::mat4& model)
{
    // Only where the shader asks for it: set, it is sent
    if (look.values[5].x > 0.0f && look.values[5].w > 0.5f && look.values[5].w < 1.5f)
    {
        bgfx::setUniform(m_uThing, glm::value_ptr(model));
    }
}

uint64_t SceneRenderer::StateFor(const Material& material, uint64_t state)
{
    // A card is seen from both sides
    return material.cutout ? state & ~BGFX_STATE_CULL_MASK : state;
}

void SceneRenderer::SubmitMesh(bgfx::ViewId view, const Mesh& mesh, const Material& material,
                               const glm::mat4& model, uint64_t state, int level)
{
    const Look look = LookOf(mesh, material);
    SetLook(look);
    SetThing(look, model);
    const bool onScreen = view < Renderer::kViewOffscreenFirst;
    SetOutput(onScreen);
    BindShared();
    if (!m_clustered)
    {
        UploadLightsFor(mesh, model);
    }
    PlaceFrom(view, model);
    mesh.Bind(level);
    if (mesh.IsDynamic() && bgfx::isValid(mesh.restBuffer))
    {
        bgfx::setVertexBuffer(1, mesh.restBuffer);
    }
    bgfx::setState(StateFor(material, state));
    bgfx::submit(view, m_program);

    ++m_stats.meshesSubmitted;
    m_stats.trianglesSubmitted += mesh.TrianglesAt(level);
}

void SceneRenderer::SubmitSeen(bgfx::ViewId view, uint64_t state)
{
    // Their depth: plain things the nearest first, then what is cut out or drawn some way of its own
    m_order.clear();
    for (uint32_t i = 0; i < static_cast<uint32_t>(m_seen.size()); ++i)
    {
        if (m_seen[i].depthFirst)
        {
            m_order.push_back(i);
        }
    }
    const auto plain = [](const Seen& seen) { return !seen.material->cutout && !seen.material->bends && !seen.material->soft && seen.material->drawnNearer <= 0.0f; };
    std::sort(m_order.begin(), m_order.end(),
              [&](uint32_t a, uint32_t b)
              {
                  const bool first = plain(m_seen[a]);
                  const bool second = plain(m_seen[b]);
                  return first != second ? first : m_seen[a].away < m_seen[b].away;
              });
    bool after = false;
    for (uint32_t i = 0; i < static_cast<uint32_t>(m_order.size()); ++i)
    {
        const Seen& seen = m_seen[m_order[i]];
        const bool here = plain(seen);
        SubmitDepthFirst(*seen.mesh, *seen.material, seen.model, i, seen.level, here && after);
        after = here;
    }

    // Then themselves, those alike together, each setting only what is not as it was
    m_order.resize(m_seen.size());
    for (uint32_t i = 0; i < static_cast<uint32_t>(m_order.size()); ++i)
    {
        m_order[i] = i;
    }
    std::sort(m_order.begin(), m_order.end(), [&](uint32_t a, uint32_t b) { return m_seen[a].key != m_seen[b].key ? m_seen[a].key < m_seen[b].key : a < b; });
    const uint64_t covered = (state & ~(BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_MASK)) | BGFX_STATE_DEPTH_TEST_EQUAL;
    const Look* before = nullptr;
    for (const uint32_t i : m_order)
    {
        const Seen& seen = m_seen[i];
        if (before == nullptr)
        {
            const bool onScreen = view < Renderer::kViewOffscreenFirst;
            SetOutput(onScreen);
            BindShared();
        }
        if (before == nullptr || !(*before == seen.look))
        {
            SetLook(seen.look);
        }
        SetThing(seen.look, seen.model);
        if (!m_clustered)
        {
            UploadLightsFor(*seen.mesh, seen.model);
        }
        if (before == nullptr)
        {
            PlaceFrom(view, seen.model);
        }
        else
        {
            const bool world = view == Renderer::kViewMain;
            glm::mat4 placed = seen.model;
            placed[3] -= glm::vec4(world ? m_eye : glm::vec3(0.0f), 0.0f);
            bgfx::setTransform(glm::value_ptr(placed));
        }
        before = &seen.look;
        seen.mesh->Bind(seen.level);
        if (seen.mesh->IsDynamic() && bgfx::isValid(seen.mesh->restBuffer))
        {
            bgfx::setVertexBuffer(1, seen.mesh->restBuffer);
        }
        bgfx::setState(StateFor(*seen.material, seen.depthFirst ? covered : state));
        bgfx::submit(view, m_program, 0, static_cast<uint8_t>(BGFX_DISCARD_ALL & ~BGFX_DISCARD_BINDINGS));
        ++m_stats.meshesSubmitted;
        m_stats.trianglesSubmitted += seen.mesh->TrianglesAt(seen.level);
    }
    bgfx::discard(BGFX_DISCARD_ALL);
    m_seen.clear();
}

void SceneRenderer::SubmitDepth(bgfx::ViewId view, const Mesh& mesh, const glm::mat4& model,
                                const ShadowMap& map, const Material* cutout, int level)
{
    const bool cut = cutout != nullptr && cutout->cutout && bgfx::isValid(m_shadowCutProgram) && m_textures != nullptr;
    // This map's range, immediately before this draw
    map.BindRange();
    bgfx::setTransform(glm::value_ptr(model));
    mesh.Bind(level);
    // Red and depth only
    if (cut)
    {
        bgfx::setTexture(0, m_sCutout, m_textures->Get(cutout->baseColorTexture));
        bgfx::setState(BGFX_STATE_WRITE_R | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS);
        bgfx::submit(view, m_shadowCutProgram);
        return;
    }
    bgfx::setState(BGFX_STATE_WRITE_R | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS |
                   BGFX_STATE_CULL_CW);
    bgfx::submit(view, map.Program());
}

void SceneRenderer::RenderShadows(bgfx::ViewId sunView, bgfx::ViewId sunNearView, bgfx::ViewId sunFarView, bgfx::ViewId skyView,
                                  bgfx::ViewId spotView, const Scene& scene, const MeshLibrary& meshes,
                                  const glm::vec3& focus)
{
    m_spotShadowLit = false;
    if (!m_shadowsReady)
    {
        return;
    }
    const Environment& environment = scene.GetEnvironment();
    const ShadowSettings& settings = m_shadowSettings;

    // Which maps this frame, in turn
    const auto due = [&](MapDrawn& map, const ShadowMap& shadow, bool turn, const glm::vec3& direction, float moved, bool moverTurn)
    {
        const bool carried = glm::distance(map.anchor, m_shadowAnchor) > 0.001f;
        // Something moving over it carries its own shadow on it: the finer maps every frame, the coarse ones now and then
        const bool crossed = moverTurn && std::any_of(m_shadowMovers.begin(), m_shadowMovers.end(),
                                         [&](const glm::vec4& mover) { return shadow.Covers(glm::vec3(mover), mover.w); });
        if (!turn && !carried && !crossed && !m_shadowsMoving && map.drawn && map.distance == settings.distance && glm::distance(map.focus, focus) < moved &&
            glm::dot(map.direction, direction) > 0.999999f * glm::length(map.direction) * glm::length(direction))
        {
            return false;
        }
        map = {focus, direction, m_shadowAnchor, settings.distance, true};
        return true;
    };
    const uint32_t turn = m_shadowTurn++ % 12;
    const glm::vec3 down{0.0f, -1.0f, 0.0f};
    const bool sunFar = settings.sunEnabled && settings.sunFar > 0.0f;
    bool sunDue = sunFar && due(m_sunDrawn, m_sunShadow, turn % 6 == 1 || turn % 6 == 3, environment.sunDirection, 1.5f, true);
    const bool sunNearDue = settings.sunEnabled && due(m_sunNearDrawn, m_sunNearShadow, turn % (m_outOfDoors ? 2 : 4) == 0, environment.sunDirection, 0.5f, true);
    const bool skyDue = settings.skyEnabled && due(m_skyDrawn, m_skyShadow, turn == 5, down, 1.5f, turn % 4 == 1);
    bool sunFarDue = sunFar && due(m_sunFarDrawn, m_sunFarShadow, turn == 11, environment.sunDirection, 12.0f, turn % 4 == 2);

    if (const uint16_t size = settings.distance < kSunFarSmallUnder ? kSunFarShadowSmall : kSunFarShadowSize; m_sunFarShadow.Resolution() != size)
    {
        if (!m_sunFarShadow.Resize(size))
        {
            m_shadowsReady = false;
            return;
        }
        sunFarDue = sunFar;
    }

    if (const uint16_t size = settings.distance < kSunFarSmallUnder ? kSunShadowSmall : kSunShadowSize; m_sunShadow.Resolution() != size)
    {
        if (!m_sunShadow.Resize(size))
        {
            m_shadowsReady = false;
            return;
        }
        sunDue = sunFar;
    }

    // Both maps are fitted around the player
    if (sunDue)
    {
        m_sunShadow.Fit(focus, environment.sunDirection, settings.distance * kSunReach, kShadowDepthRange, m_shadowAnchor);
        m_sunShadow.Begin(sunView);
    }
    if (sunNearDue)
    {
        m_sunNearShadow.Fit(focus, environment.sunDirection, std::min(kSunNearDistance, settings.distance), kShadowDepthRange, m_shadowAnchor);
        m_sunNearShadow.Begin(sunNearView);
    }
    if (sunFarDue)
    {
        m_sunFarShadow.Fit(focus, environment.sunDirection, std::max(settings.farReach, settings.distance), std::max(settings.farReach, settings.distance) * kSunFarDepthRange, m_shadowAnchor);
        m_sunFarShadow.Begin(sunFarView);
    }
    // Straight down
    if (skyDue)
    {
        m_skyShadow.Fit(focus, down, settings.distance, kShadowDepthRange, m_shadowAnchor);
        m_skyShadow.Begin(skyView);
    }

    const PunctualLight& first = environment.lights[0];
    const bool coneLight = first.intensity > 0.0f && first.range > 0.0f && first.outerAngle < 89.0f;
    if (settings.spotEnabled && coneLight)
    {
        m_shadowSettings.spotRange = first.range;
        m_spotShadow.FitSpot(first.position, first.direction, first.outerAngle, first.range);
        m_spotShadow.Begin(spotView);
        m_spotShadowLit = true;
    }

    // The lamps', drawn a few at a time and kept
    if (LampShadowsEnabled())
    {
        PRED_PROFILE_SCOPE("Render: lamp shadows");
        m_lampShadows.Update(environment.sceneLights, focus, Renderer::kViewLampShadowFirst, scene, meshes);
    }

    m_stats.shadowsByName.clear();
    PRED_PROFILE_SCOPE("Render: shadows");
    enum : uint8_t
    {
        kSunMap = 1,
        kNearMap = 2,
        kFarMap = 4,
        kSkyMap = 8,
        kSpotMap = 16
    };
    if (!sunDue && !sunNearDue && !sunFarDue && !skyDue && !m_spotShadowLit)
    {
        return;
    }
    const uint32_t slots = scene.SlotCount();
    if (m_placed.size() < slots)
    {
        m_placed.resize(slots + 1024u);
    }
    const float reach = Reach();
    const int jobs = static_cast<int>((slots + kSlotsEach - 1) / kSlotsEach);
    m_casters.resize(std::max(m_casters.size(), static_cast<size_t>(jobs)));
    Workers::Get().Run(jobs,
        [&](int job)
        {
            std::vector<Caster>& out = m_casters[static_cast<size_t>(job)];
            out.clear();
            const uint32_t begin = static_cast<uint32_t>(job) * kSlotsEach;
            scene.ForEachShadowCaster(begin, begin + kSlotsEach,
                [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
                {
                    const Mesh* mesh = meshes.Get(renderer.mesh);
                    if (mesh == nullptr || !mesh->IsValid())
                    {
                        return;
                    }
                    const Placed& placed = PlacedOf(entity, transform, *mesh);
                    if ((!renderer.ignoresHiddenRegions && InHiddenRegion(placed.centre, placed.radius)) || OutOfReach(placed.centre))
                    {
                        return;
                    }
                    // Each map only what can fall inside it
                    const glm::vec3 centre = placed.centre;
                    const bool sized = !mesh->IsDynamic() && placed.sized;
                    const float radius = sized ? placed.radius : 1.0e9f;
                    // What is small, or stands in a building, throws none anybody sees from far off
                    const float away = sized ? glm::distance(centre, focus) - radius : 0.0f;
                    const bool lost = (radius < kSmallCaster && away > kSunNearDistance) || (radius < kDoorCaster && away > kDoorCasterReach * reach) ||
                                      (renderer.outdoorDistance > 0.0f && away > kIndoorCasterReach * reach);
                    uint8_t maps = 0;
                    maps |= sunDue && !lost && renderer.castsWideShadow && (!sized || m_sunShadow.Covers(centre, radius)) ? kSunMap : 0;
                    maps |= sunNearDue && renderer.castsNearShadow && (!sized || m_sunNearShadow.Covers(centre, radius)) ? kNearMap : 0;
                    maps |= sunFarDue && renderer.castsFarShadow && renderer.outdoorDistance <= 0.0f && sized && radius >= kSunFarSmallest &&
                                    m_sunFarShadow.Covers(centre, radius)
                                ? kFarMap
                                : 0;
                    maps |= skyDue && renderer.blocksSky && renderer.skyWidth > 0.01f && (!sized || m_skyShadow.Covers(centre, radius)) ? kSkyMap : 0;
                    maps |= m_spotShadowLit && (!sized || glm::distance(centre, first.position) < first.range + radius) ? kSpotMap : 0;
                    if (maps != 0)
                    {
                        const float scale = std::max({std::abs(transform.scale.x), std::abs(transform.scale.y), std::abs(transform.scale.z), 1.0e-4f});
                        out.push_back({mesh, &renderer, transform.Matrix(), scale, entity, maps});
                    }
                });
        });
    // As fine as each map can show
    struct Into
    {
        uint8_t which;
        bgfx::ViewId view;
        const ShadowMap& map;
        bool cut;
        float error;
    };
    const Into intos[] = {{kSunMap, sunView, m_sunShadow, true, 0.03f},
                          {kNearMap, sunNearView, m_sunNearShadow, true, 0.004f},
                          {kFarMap, sunFarView, m_sunFarShadow, true, 0.2f},
                          {kSkyMap, skyView, m_skyShadow, false, 0.06f},
                          {kSpotMap, spotView, m_spotShadow, true, 0.0f}};
    for (int job = 0; job < jobs; ++job)
    {
        for (const Caster& caster : m_casters[static_cast<size_t>(job)])
        {
            for (const Into& into : intos)
            {
                if ((caster.maps & into.which) == 0)
                {
                    continue;
                }
                const int level = caster.mesh->LevelWithin(into.error / caster.scale);
                glm::mat4 model = caster.model;
                if (into.which == kSkyMap && caster.renderer->skyWidth < 1.0f)
                {
                    const glm::vec3 about = caster.renderer->skyAbout;
                    const float wide = caster.renderer->skyWidth;
                    model = glm::translate(glm::mat4(1.0f), about) * glm::scale(glm::mat4(1.0f), glm::vec3(wide, 1.0f, wide)) *
                            glm::translate(glm::mat4(1.0f), -about) * model;
                }
                SubmitDepth(into.view, *caster.mesh, model, into.map, into.cut ? &caster.renderer->material : nullptr, level);
                if (m_byName)
                {
                    auto& [draws, triangles] = m_stats.shadowsByName[scene.Name(caster.entity)];
                    ++draws;
                    triangles += caster.mesh->TrianglesAt(level);
                }
            }
        }
    }
}

void SceneRenderer::RenderReflection(bgfx::ViewId skyView, bgfx::ViewId worldView, const Scene& scene,
                                     const MeshLibrary& meshes, const glm::vec4& plane,
                                     const glm::mat4& cameraView, const glm::mat4& projection,
                                     const glm::vec3& cameraPosition, float reach)
{
    m_reflectionReady = false;
    if (!m_reflections || !bgfx::isValid(m_program))
    {
        return;
    }
    const glm::vec3 normal = glm::vec3(plane);
    if (glm::length(normal) < 0.9f)
    {
        return; // not a plane
    }

    // The target follows the window at half its width and height
    const bgfx::Stats* stats = bgfx::getStats();
    const auto wantWidth = static_cast<uint16_t>(std::max<uint32_t>(stats->width / 2, 64));
    const auto wantHeight = static_cast<uint16_t>(std::max<uint32_t>(stats->height / 2, 64));
    if (wantWidth != m_reflectionWidth || wantHeight != m_reflectionHeight ||
        !bgfx::isValid(m_reflectionTarget) || m_reflectionLinear != m_linearOutput)
    {
        m_reflectionLinear = m_linearOutput;
        if (bgfx::isValid(m_reflectionTarget))
        {
            bgfx::destroy(m_reflectionTarget);
        }
        m_reflectionTexture =
            bgfx::createTexture2D(wantWidth, wantHeight, false, 1,
                                  m_linearOutput ? bgfx::TextureFormat::RGBA16F : bgfx::TextureFormat::RGBA8,
                                  BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
        const bgfx::TextureHandle depth = bgfx::createTexture2D(
            wantWidth, wantHeight, false, 1, Depth::Format(), BGFX_TEXTURE_RT_WRITE_ONLY);
        const bgfx::TextureHandle attachments[] = {m_reflectionTexture, depth};
        // The frame buffer owns both from here
        m_reflectionTarget = bgfx::createFrameBuffer(2, attachments, true);
        m_reflectionWidth = wantWidth;
        m_reflectionHeight = wantHeight;
        if (!bgfx::isValid(m_reflectionTarget))
        {
            PRED_LOG_WARN(Render, "SceneRenderer: no reflection target; mirrors stay flat");
            m_reflections = false;
            return;
        }
    }

    // The camera, reflected across the mirror's plane
    glm::mat4 mirror(1.0f);
    mirror[0][0] = 1.0f - 2.0f * normal.x * normal.x;
    mirror[1][0] = -2.0f * normal.x * normal.y;
    mirror[2][0] = -2.0f * normal.x * normal.z;
    mirror[3][0] = -2.0f * normal.x * plane.w;
    mirror[0][1] = -2.0f * normal.y * normal.x;
    mirror[1][1] = 1.0f - 2.0f * normal.y * normal.y;
    mirror[2][1] = -2.0f * normal.y * normal.z;
    mirror[3][1] = -2.0f * normal.y * plane.w;
    mirror[0][2] = -2.0f * normal.z * normal.x;
    mirror[1][2] = -2.0f * normal.z * normal.y;
    mirror[2][2] = 1.0f - 2.0f * normal.z * normal.z;
    mirror[3][2] = -2.0f * normal.z * plane.w;
    const glm::mat4 reflectedView = cameraView * mirror;
    const glm::vec3 reflectedEye = glm::vec3(mirror * glm::vec4(cameraPosition, 1.0f));

    // Two views into the one target, the same way the world is drawn
    bgfx::setViewFrameBuffer(skyView, m_reflectionTarget);
    bgfx::setViewRect(skyView, 0, 0, m_reflectionWidth, m_reflectionHeight);
    bgfx::setViewClear(skyView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x00000000, Depth::Clear(), 0);
    bgfx::setViewTransform(skyView, glm::value_ptr(reflectedView), glm::value_ptr(projection));
    bgfx::touch(skyView);
    if (m_sky != nullptr)
    {
        m_sky->Draw(skyView, scene.GetEnvironment(), reflectedView, projection);
    }

    bgfx::setViewFrameBuffer(worldView, m_reflectionTarget);
    bgfx::setViewRect(worldView, 0, 0, m_reflectionWidth, m_reflectionHeight);
    bgfx::setViewClear(worldView, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
    bgfx::setViewTransform(worldView, glm::value_ptr(reflectedView), glm::value_ptr(projection));
    bgfx::touch(worldView);

    // It shows what is behind the eye, so the lamps there light it too
    const bool culled = std::exchange(m_cullEnabled, false);
    SetEnvironmentUniforms(scene.GetEnvironment(), reflectedEye, true);
    m_cullEnabled = culled;
    const float noReflection[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uReflectParams, noReflection);
    bgfx::setUniform(m_uClipPlane, glm::value_ptr(plane));

    const uint64_t state = (DrawState() & ~BGFX_STATE_CULL_MASK) | BGFX_STATE_CULL_CCW;
    m_lightsNearSet = true;
    m_lightsNear = cameraPosition;
    // Only what the mirror can show
    const glm::mat4 m = projection * reflectedView;
    const glm::vec4 row0{m[0][0], m[1][0], m[2][0], m[3][0]};
    const glm::vec4 row1{m[0][1], m[1][1], m[2][1], m[3][1]};
    const glm::vec4 row3{m[0][3], m[1][3], m[2][3], m[3][3]};
    glm::vec4 sides[4] = {row3 + row0, row3 - row0, row3 + row1, row3 - row1};
    for (glm::vec4& side : sides)
    {
        const float length = glm::length(glm::vec3(side));
        side = length > 1e-6f ? side / length : side;
    }
    const auto seen = [&](const glm::vec3& centre, float radius)
    {
        for (const glm::vec4& side : sides)
        {
            if (glm::dot(glm::vec3(side), centre) + side.w < -radius)
            {
                return false;
            }
        }
        return reach <= 0.0f || (glm::distance(centre, cameraPosition) - radius < reach && radius < reach * 4.0f);
    };
    std::vector<GlassDraw> clear;
    scene.ForEachReflected(
        [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
        {
            const Mesh* mesh = meshes.Get(renderer.mesh);
            if (mesh == nullptr || !mesh->IsValid())
            {
                return;
            }
            const Placed& placed = PlacedOf(entity, transform, *mesh);
            const glm::vec3 centre = placed.centre;
            const float radius = placed.radius;
            if (!mesh->IsDynamic() && placed.sized && (!seen(centre, radius) || TooFarIndoors(renderer, centre, radius, cameraPosition)))
            {
                return;
            }
            if ((!renderer.ignoresHiddenRegions && InHiddenRegion(centre, placed.radius)) || OutOfReach(centre))
            {
                return;
            }
            // Marks are left out, and what is seen through comes after the rest
            if (renderer.material.decal)
            {
                return;
            }
            if (renderer.material.glass > 0.0f)
            {
                clear.push_back({mesh, transform.Matrix(), renderer.material, centre});
                return;
            }
            SubmitMesh(worldView, *mesh, renderer.material, transform.Matrix(), state);
        });
    for (const GlassDraw& glass : clear)
    {
        SubmitMesh(worldView, *glass.mesh, glass.material, glass.model, BGFX_STATE_WRITE_RGB | Depth::Test() | BGFX_STATE_BLEND_ALPHA);
    }

    // Whatever this pass drew is not part of the frame's count
    m_lightsNearSet = false;
    m_stats = Stats{};
    m_reflectionReady = true;
    m_reflectionPlane = plane;
}

void SceneRenderer::PackLights(const Environment& environment)
{
    m_packed.clear();
    const auto pack = [this](const PunctualLight& light, bool pinned)
    {
        if (light.intensity <= 0.0f || light.range <= 0.0f)
        {
            return;
        }
        // Standing in for a lamp that has its own shadow now
        if (light.fallbackFor != 0 && LampSlot(light.fallbackFor) >= 0)
        {
            return;
        }
        PackedLight packed;
        const glm::vec3 direction = glm::length(light.direction) > 1e-4f ? glm::normalize(light.direction)
                                                                         : glm::vec3(0.0f, -1.0f, 0.0f);
        // Cones are authored in degrees from the axis and compared as cosines
        const float inner = std::cos(glm::radians(std::clamp(light.innerAngle, 0.0f, 180.0f)));
        const float outer =
            std::cos(glm::radians(std::clamp(std::max(light.outerAngle, light.innerAngle + 0.5f), 0.0f, 180.0f)));
        float* entry = packed.data;
        entry[0] = light.position.x;
        entry[1] = light.position.y;
        entry[2] = light.position.z;
        entry[3] = light.range;
        entry[4] = light.color.r;
        entry[5] = light.color.g;
        entry[6] = light.color.b;
        entry[7] = light.intensity;
        entry[8] = direction.x;
        entry[9] = direction.y;
        entry[10] = direction.z;
        entry[11] = inner;
        entry[12] = outer;
        entry[13] = 1.0f;
        entry[14] = std::max(light.sourceRadius, 0.01f);
        // Its shadow's slot in the lamps' atlas, or -1
        const int lampSlot = LampSlot(light.shadowKey);
        entry[15] = static_cast<float>(lampSlot);
        entry[16] = light.boundsMin.x;
        entry[17] = light.boundsMin.y;
        entry[18] = light.boundsMin.z;
        entry[19] = light.bounded && lampSlot < 0 ? 1.0f : 0.0f;
        entry[20] = light.boundsMax.x;
        entry[21] = light.boundsMax.y;
        entry[22] = light.boundsMax.z;
        entry[23] = light.bounce;
        packed.bounded = light.bounded && lampSlot < 0;
        packed.boundsMin = light.boundsMin;
        packed.boundsMax = light.boundsMax;
        packed.position = light.position;
        packed.range = light.range;
        packed.intensity = light.intensity;
        packed.pinned = pinned;
        m_packed.push_back(packed);
    };
    for (size_t i = 0; i < kMaxPunctualLights; ++i)
    {
        pack(environment.lights[i], i == 0);
    }
    for (const PunctualLight& light : environment.sceneLights)
    {
        pack(light, false);
    }
    // Only lights that can reach something in view
    if (m_cullEnabled)
    {
        m_packed.erase(std::remove_if(m_packed.begin(), m_packed.end(),
                                      [this](const PackedLight& light) { return !light.pinned && !InView(light.position, light.range); }),
                       m_packed.end());
    }
}

void SceneRenderer::UploadLightsFor(const Mesh& mesh, const glm::mat4& model)
{
    // The surface as a sphere in the world
    glm::vec3 centre = glm::vec3(model[3]);
    float radius = 1.0e6f;
    if (mesh.bounds.IsValid())
    {
        const glm::vec3 local = (mesh.bounds.min + mesh.bounds.max) * 0.5f;
        centre = glm::vec3(model * glm::vec4(local, 1.0f));
        const float scale = std::max({glm::length(glm::vec3(model[0])), glm::length(glm::vec3(model[1])),
                                      glm::length(glm::vec3(model[2]))});
        radius = glm::length(mesh.bounds.max - mesh.bounds.min) * 0.5f * scale;
    }
    // In a mirror
    if (m_lightsNearSet && glm::distance(m_lightsNear, centre) < radius)
    {
        centre = m_lightsNear;
        radius = std::min(radius, 8.0f);
    }

    // Whatever reaches it, strongest at its nearest point first
    m_choice.clear();
    int pinned = -1;
    for (size_t i = 0; i < m_packed.size(); ++i)
    {
        const PackedLight& light = m_packed[i];
        const float gap = glm::length(light.position - centre) - radius;
        if (gap > light.range)
        {
            continue;
        }
        // Kept in its room
        if (light.bounded)
        {
            const glm::vec3 nearest = glm::clamp(centre, light.boundsMin, light.boundsMax);
            if (glm::length(nearest - centre) > radius)
            {
                continue;
            }
        }
        if (light.pinned)
        {
            pinned = static_cast<int>(i);
            continue;
        }
        const float near = std::max(gap, 0.5f) + 0.25f * glm::length(light.position - centre);
        m_choice.emplace_back(light.intensity / (near * near), i);
    }
    const size_t room = kMaxPunctualLights - 1;
    if (m_choice.size() > room)
    {
        std::partial_sort(m_choice.begin(), m_choice.begin() + static_cast<ptrdiff_t>(room), m_choice.end(),
                          [](const auto& a, const auto& b) { return a.first > b.first; });
        m_choice.resize(room);
    }

    float lights[kMaxPunctualLights * kLightStride] = {};
    if (pinned >= 0)
    {
        std::copy(m_packed[static_cast<size_t>(pinned)].data, m_packed[static_cast<size_t>(pinned)].data + kLightStride, lights);
    }
    for (size_t slot = 0; slot < m_choice.size(); ++slot)
    {
        const float* data = m_packed[m_choice[slot].second].data;
        std::copy(data, data + kLightStride, lights + (slot + 1) * kLightStride);
    }
    bgfx::setUniform(m_uLights, lights, static_cast<uint16_t>(kMaxPunctualLights * kLightStride / 4));
}

void SceneRenderer::SetCullFrustum(const glm::mat4& m)
{
    const glm::vec4 row0{m[0][0], m[1][0], m[2][0], m[3][0]};
    const glm::vec4 row1{m[0][1], m[1][1], m[2][1], m[3][1]};
    const glm::vec4 row2{m[0][2], m[1][2], m[2][2], m[3][2]};
    const glm::vec4 row3{m[0][3], m[1][3], m[2][3], m[3][3]};
    // The far end is where depth is 1, or with depth reversed where it is 0
    const glm::vec4 planes[5] = {row3 + row0, row3 - row0, row3 + row1, row3 - row1, Depth::Reversed() ? row2 : row3 - row2};
    for (int i = 0; i < 5; ++i)
    {
        const float length = glm::length(glm::vec3(planes[i]));
        m_cullPlanes[i] = length > 1e-6f ? planes[i] / length : planes[i];
    }
    m_cullEnabled = true;
    m_pixelsARadian = glm::length(glm::vec3(row1)) * static_cast<float>(bgfx::getStats()->height) * 0.5f;
}

void SceneRenderer::SetDrawRegion(const glm::vec3& centre, float radius)
{
    m_regionEnabled = true;
    m_regionCentre = centre;
    m_regionRadius = radius;
}

bool SceneRenderer::InView(const glm::vec3& centre, float radius) const
{
    if (!m_cullEnabled)
    {
        return true;
    }
    for (const glm::vec4& plane : m_cullPlanes)
    {
        if (glm::dot(glm::vec3(plane), centre) + plane.w < -radius)
        {
            return false;
        }
    }
    return true;
}

bool SceneRenderer::FirstDraw(const Mesh& mesh, TextureHandle texture)
{
    bool first = !mesh.drawn;
    mesh.drawn = true;
    if (texture.IsValid())
    {
        if (m_textureDrawn.size() <= texture.index)
        {
            m_textureDrawn.resize(texture.index + 256u, false);
        }
        first = first || !m_textureDrawn[texture.index];
        m_textureDrawn[texture.index] = true;
    }
    return first;
}

bool SceneRenderer::Drawn(const Mesh& mesh, TextureHandle texture) const
{
    return mesh.drawn && (!texture.IsValid() || (texture.index < m_textureDrawn.size() && m_textureDrawn[texture.index]));
}

void SceneRenderer::Find(const Scene& scene, const MeshLibrary& meshes, const glm::vec3& eye, bool main, uint32_t begin, uint32_t end, Found& out)
{
    out.seen.clear();
    out.unready.clear();
    out.glass.clear();
    out.marks.clear();
    out.occluded = 0;
    scene.ForEachMeshRenderer(begin, end,
        [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
        {
            const Mesh* mesh = meshes.Get(renderer.mesh);
            if (mesh == nullptr || !mesh->IsValid())
            {
                return;
            }
            const auto unseen = [&]
            {
                if (main && !mesh->IsDynamic() && !Drawn(*mesh, renderer.material.baseColorTexture))
                {
                    out.unready.emplace_back(mesh, &renderer.material);
                }
            };
            const Placed& placed = PlacedOf(entity, transform, *mesh);
            const glm::vec3 centre = placed.centre;
            // Not a mesh whose vertices move (a skinned body)
            const bool still = m_cullEnabled && !mesh->IsDynamic() && placed.sized;
            const float radius = still ? placed.radius : 0.0f;
            const float apart = glm::distance(centre, eye);
            // Out of the picture, or too small at its distance to be seen in it
            if ((still && !InView(centre, radius)) || (!renderer.ignoresHiddenRegions && InHiddenRegion(centre, placed.radius)) || OutOfReach(centre) ||
                (still && TooFarIndoors(renderer, centre, radius, eye)) ||
                (radius > 0.0f && !renderer.keepSmall && radius < kTinyCullRadius && radius < apart * kTinyCullRatio / m_detail) ||
                (radius > 0.0f && renderer.drawDistance > 0.0f && apart - radius > renderer.drawDistance) ||
                (m_regionEnabled && !renderer.farVisible && placed.sized && glm::distance(centre, m_regionCentre) - placed.radius > m_regionRadius))
            {
                unseen();
                return;
            }
            const glm::mat4 model = transform.Matrix();
            // Nor what is wholly behind walls and floors
            if (m_occlusionSet && radius > 0.0f && (m_occlusion.Hides(centre, radius) || (radius > kBoxedRadius && m_occlusion.Hides(mesh->bounds, model))))
            {
                ++out.occluded;
                unseen();
                return;
            }
            // Glass after the world, through it
            if (renderer.material.glass > 0.0f)
            {
                out.glass.push_back({mesh, model, renderer.material, glm::vec3(model * glm::vec4((mesh->bounds.min + mesh->bounds.max) * 0.5f, 1.0f))});
                return;
            }
            // A mark on a surface after the world, over it
            if (renderer.material.decal)
            {
                out.marks.push_back({mesh, model, renderer.material.mark});
                return;
            }
            const float away = radius > 0.0f ? std::max(apart - radius, 0.0f) : 0.0f;
            // Fewer triangles where none of the difference would show
            constexpr float kPixelsOut = 1.0f;
            const float scale = std::max({std::abs(transform.scale.x), std::abs(transform.scale.y), std::abs(transform.scale.z), 1.0e-4f});
            Seen& seen = out.seen.emplace_back();
            seen.entity = entity;
            seen.mesh = mesh;
            seen.material = &renderer.material;
            seen.model = model;
            seen.away = away;
            seen.level = radius > 0.0f && mesh->levelCount > 0 ? mesh->LevelWithin(away * kPixelsOut / (std::max(m_pixelsARadian, 1.0f) * m_detail) / scale) : 0;
            seen.depthFirst = main && DepthFirst(renderer.material, radius > 0.0f && radius < away * kDepthFirstRatio);
            seen.look = LookOf(*mesh, renderer.material);
            seen.key = seen.look.Key();
        });
}

void SceneRenderer::Draw(bgfx::ViewId view, const Scene& scene, const MeshLibrary& meshes,
                         const glm::vec3& cameraPosition)
{
    m_stats.meshesSubmitted = m_stats.trianglesSubmitted = 0;
    m_stats.byName.clear();
    if (!bgfx::isValid(m_program))
    {
        m_cullEnabled = false;
        return;
    }

    SetEnvironmentUniforms(scene.GetEnvironment(), cameraPosition, true);
    const uint64_t state = DrawState();
    m_clustered = m_clusterCamera && bgfx::isValid(m_lightData) && bgfx::isValid(m_clusterGrid) && bgfx::isValid(m_lightIndex);
    m_clusterCamera = false;
    if (m_clustered)
    {
        BuildClusters();
    }

    m_decals.clear();
    m_occluded = 0;
    const bool main = view == Renderer::kViewMain;
    // Only what can be seen
    const uint32_t slots = scene.SlotCount();
    if (m_placed.size() < slots)
    {
        m_placed.resize(slots + 1024u);
    }
    const int jobs = static_cast<int>((slots + kSlotsEach - 1) / kSlotsEach);
    m_found.resize(std::max(m_found.size(), static_cast<size_t>(jobs)));
    {
        PRED_PROFILE_SCOPE("Render: what is seen");
        Workers::Get().Run(jobs,
            [&](int job)
            {
                const uint32_t begin = static_cast<uint32_t>(job) * kSlotsEach;
                Find(scene, meshes, cameraPosition, main, begin, begin + kSlotsEach, m_found[static_cast<size_t>(job)]);
            });
    }
    PRED_PROFILE_SCOPE("Render: drawing it");
    int readied = 0;
    size_t readiedTriangles = 0;
    for (int job = 0; job < jobs; ++job)
    {
        Found& found = m_found[static_cast<size_t>(job)];
        // Never drawn: drawn at no size, so many a frame
        for (const auto& [mesh, material] : found.unready)
        {
            if (readied >= kReadiedMost || readiedTriangles >= kReadiedTriangles)
            {
                break;
            }
            if (FirstDraw(*mesh, material->baseColorTexture))
            {
                ++readied;
                readiedTriangles += mesh->indexCount / 3;
                SubmitMesh(view, *mesh, *material, glm::scale(glm::mat4(1.0f), glm::vec3(0.0f)), state);
            }
        }
        for (const Seen& seen : found.seen)
        {
            if (main)
            {
                FirstDraw(*seen.mesh, seen.material->baseColorTexture);
            }
            if (m_byName)
            {
                auto& [draws, triangles] = m_stats.byName[scene.Name(seen.entity)];
                ++draws;
                triangles += seen.mesh->TrianglesAt(seen.level);
            }
        }
        m_seen.insert(m_seen.end(), found.seen.begin(), found.seen.end());
        m_glassDraws.insert(m_glassDraws.end(), found.glass.begin(), found.glass.end());
        m_decals.insert(m_decals.end(), found.marks.begin(), found.marks.end());
        m_occluded += found.occluded;
    }
    SubmitSeen(view, state);
    m_cullEnabled = false;
    m_regionEnabled = false;
    m_clustered = false;
    m_occlusionSet = false;
}

void SceneRenderer::DrawDecals(bgfx::ViewId view)
{
    if (!bgfx::isValid(m_decalProgram))
    {
        return;
    }
    // Multiplied into what is there, on the surface under it
    const uint64_t state = BGFX_STATE_WRITE_RGB | Depth::Test() | BGFX_STATE_CULL_CW | BGFX_STATE_MSAA | BGFX_STATE_BLEND_MULTIPLY;
    const bool throws = ThrowsMarks();
    if (throws)
    {
        bgfx::setViewFrameBuffer(Renderer::kViewMarks, m_marksTarget);
    }
    for (const auto& [mesh, model, mark] : m_decals)
    {
        if (throws && mark.x > 0.5f)
        {
            ThrowMark(model, mark);
            continue;
        }
        PlaceFrom(view, model);
        bgfx::setVertexBuffer(0, mesh->vertexBuffer);
        bgfx::setIndexBuffer(mesh->indexBuffer, 0, mesh->indexCount);
        bgfx::setState(state);
        bgfx::submit(view, m_decalProgram);
    }
    m_decals.clear();
}

void SceneRenderer::ThrowMark(const glm::mat4& model, const glm::vec4& mark)
{
    static constexpr glm::vec3 kCorners[8] = {{-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f},
                                              {-0.5f, -0.5f, 0.5f},  {0.5f, -0.5f, 0.5f},  {-0.5f, 0.5f, 0.5f},  {0.5f, 0.5f, 0.5f}};
    static constexpr uint16_t kFaces[36] = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true).end();
    if (bgfx::getAvailTransientVertexBuffer(8, layout) < 8 || bgfx::getAvailTransientIndexBuffer(36) < 36)
    {
        return;
    }
    const float size = std::max(mark.z, 0.01f);
    // Only as deep as something it could have run round
    const float deep = std::clamp(size * 0.3f, 0.035f, 0.22f);
    const glm::vec3 x = glm::normalize(glm::vec3(model[0]));
    const glm::vec3 y = glm::normalize(glm::vec3(model[1]));
    const glm::vec3 z = glm::normalize(glm::vec3(model[2]));
    const glm::vec3 at = glm::vec3(model[3]) - m_eye;
    struct Corner
    {
        glm::vec3 position;
        uint32_t colour;
    };
    bgfx::TransientVertexBuffer vertices;
    bgfx::TransientIndexBuffer indices;
    bgfx::allocTransientVertexBuffer(&vertices, 8, layout);
    bgfx::allocTransientIndexBuffer(&indices, 36);
    auto* corners = reinterpret_cast<Corner*>(vertices.data);
    for (size_t i = 0; i < 8; ++i)
    {
        corners[i] = {at + x * (kCorners[i].x * size) + y * (kCorners[i].y * 2.0f * deep) + z * (kCorners[i].z * size), 0xffffffffu};
    }
    std::memcpy(indices.data, kFaces, sizeof(kFaces));
    const glm::vec3 down{0.0f, -1.0f, 0.0f};
    const glm::vec4 values[5] = {{x, size}, {y, deep}, {z, mark.y}, {at, mark.x}, {mark.w, glm::dot(down, x), glm::dot(down, z), bgfx::getCaps()->homogeneousDepth ? 1.0f : 0.0f}};
    const glm::mat4 placed{1.0f};
    bgfx::setTransform(glm::value_ptr(placed));
    bgfx::setUniform(m_uMark, glm::value_ptr(values[0]), 5);
    bgfx::setTexture(0, m_sMarkDepth, m_marksDepth);
    bgfx::setVertexBuffer(0, &vertices);
    bgfx::setIndexBuffer(&indices);
    // Its far sides, so it is there with the eye inside it
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_CULL_CCW | BGFX_STATE_BLEND_MULTIPLY);
    bgfx::submit(Renderer::kViewMarks, m_markProgram);
}

void SceneRenderer::DrawGlass(bgfx::ViewId view, const glm::vec3& eye, float water, bool before)
{
    std::stable_sort(m_glassDraws.begin(), m_glassDraws.end(), [&](const GlassDraw& a, const GlassDraw& b) { return glm::distance(a.centre, eye) > glm::distance(b.centre, eye); });
    const auto past = [&](const GlassDraw& glass) { return glass.material.glassDepth || (glass.centre.y < water) != (eye.y < water); };
    std::vector<GlassDraw> kept;
    const uint64_t state = BGFX_STATE_WRITE_RGB | Depth::Test() | BGFX_STATE_MSAA | BGFX_STATE_BLEND_ALPHA;
    for (const GlassDraw& glass : m_glassDraws)
    {
        if (before && !past(glass))
        {
            kept.push_back(glass);
            continue;
        }
        SubmitMesh(view, *glass.mesh, glass.material, glass.model, glass.material.glassDepth ? state | BGFX_STATE_WRITE_Z : state);
    }
    m_glassDraws = std::move(kept);
}

void SceneRenderer::SetClusterCamera(const glm::mat4& view, const glm::mat4& projection)
{
    m_clusterView = view;
    m_clusterProjection = projection;
    const glm::mat4 world = glm::inverse(view);
    m_clusterEye = glm::vec3(world[3]);
    m_clusterForward = -glm::normalize(glm::vec3(world[2]));
    m_clusterCamera = true;
}

void SceneRenderer::BindClusterTextures()
{
    if (!bgfx::isValid(m_lightData))
    {
        return;
    }
    bgfx::setTexture(7, m_sLightData, m_lightData);
    bgfx::setTexture(8, m_sClusterGrid, m_clusterGrid);
    bgfx::setTexture(9, m_sLightIndex, m_lightIndex);
}

namespace
{
// Where each slice of the clusters starts, in metres from the eye, and the end of the last
const std::array<float, SceneRenderer::kClusterSlices + 1>& SliceStarts()
{
    static const std::array<float, SceneRenderer::kClusterSlices + 1> starts = []
    {
        std::array<float, SceneRenderer::kClusterSlices + 1> made{};
        const float perLog = static_cast<float>(SceneRenderer::kClusterSlices) / std::log(SceneRenderer::kClusterFar / SceneRenderer::kClusterNear);
        for (size_t i = 0; i < made.size(); ++i)
        {
            made[i] = i == 0 ? 0.02f : SceneRenderer::kClusterNear * std::exp(static_cast<float>(i) / perLog);
        }
        return made;
    }();
    return starts;
}
} // namespace

void SceneRenderer::ClusterCells(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& centre, float radius,
                                 bool bounded, const glm::vec3& boxLo, const glm::vec3& boxHi, std::vector<int>& cells, int from, int to,
                                 const ClusterDepths* deepest, const Beam& beam)
{
    cells.clear();
    const bool narrow = beam.cosine > 0.05f;
    const glm::vec3 way = narrow ? glm::normalize(glm::mat3(view) * beam.way) : glm::vec3(0.0f);
    const float sine = std::sqrt(std::max(1.0f - beam.cosine * beam.cosine, 0.0f));
    // In view space the camera looks down -z, and a point's depth is -z
    const glm::vec3 c = glm::vec3(view * glm::vec4(centre, 1.0f));
    glm::vec3 lo = c - glm::vec3(radius);
    glm::vec3 hi = c + glm::vec3(radius);
    if (bounded)
    {
        glm::vec3 boxViewLo{1.0e9f};
        glm::vec3 boxViewHi{-1.0e9f};
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 p{(corner & 1) ? boxHi.x : boxLo.x, (corner & 2) ? boxHi.y : boxLo.y, (corner & 4) ? boxHi.z : boxLo.z};
            const glm::vec3 v = glm::vec3(view * glm::vec4(p, 1.0f));
            boxViewLo = glm::min(boxViewLo, v);
            boxViewHi = glm::max(boxViewHi, v);
        }
        lo = glm::max(lo, boxViewLo);
        hi = glm::min(hi, boxViewHi);
        if (lo.x > hi.x || lo.y > hi.y || lo.z > hi.z)
        {
            return;
        }
    }
    float nearest = -hi.z;
    float farthest = -lo.z;
    constexpr float kEye = 0.02f;
    if (farthest < kEye || nearest > kClusterFar)
    {
        return;
    }
    nearest = std::max(nearest, kEye);
    farthest = std::min(farthest, kClusterFar);

    // Which cells across and up
    const float fx = projection[0][0];
    const float fy = projection[1][1];
    float ndcLoX = 1.0e9f, ndcHiX = -1.0e9f, ndcLoY = 1.0e9f, ndcHiY = -1.0e9f;
    for (const float depth : {nearest, farthest})
    {
        for (const float x : {lo.x, hi.x})
        {
            ndcLoX = std::min(ndcLoX, fx * x / depth);
            ndcHiX = std::max(ndcHiX, fx * x / depth);
        }
        for (const float y : {lo.y, hi.y})
        {
            ndcLoY = std::min(ndcLoY, fy * y / depth);
            ndcHiY = std::max(ndcHiY, fy * y / depth);
        }
    }
    if (ndcHiX < -1.0f || ndcLoX > 1.0f || ndcHiY < -1.0f || ndcLoY > 1.0f)
    {
        return;
    }
    const auto column = [](float ndc, int cells)
    { return std::clamp(static_cast<int>(std::floor((ndc * 0.5f + 0.5f) * static_cast<float>(cells))), 0, cells - 1); };
    const float perLog = static_cast<float>(kClusterSlices) / std::log(kClusterFar / kClusterNear);
    const auto slice = [&](float depth)
    { return std::clamp(static_cast<int>(std::floor(std::log(depth / kClusterNear) * perLog)), 0, kClusterSlices - 1); };
    const auto sliceStart = [](int index) { return SliceStarts()[static_cast<size_t>(index)]; };
    const int x0 = column(ndcLoX, kClusterAcross), x1 = column(ndcHiX, kClusterAcross);
    const int y0 = column(ndcLoY, kClusterUp), y1 = column(ndcHiY, kClusterUp);
    const int s0 = std::max(slice(nearest), from), s1 = std::min(slice(farthest), to - 1);
    if (s0 > s1)
    {
        return;
    }
    // Its room, looked at from each cell
    const glm::mat3 turned = glm::transpose(glm::mat3(view));
    const glm::vec3 eye = -(turned * glm::vec3(view[3]));
    const glm::mat3 across{glm::abs(turned[0]), glm::abs(turned[1]), glm::abs(turned[2])};

    // Of those, the ones the sphere itself reaches
    const float reach2 = radius * radius;
    for (int s = s0; s <= s1; ++s)
    {
        const float d0 = sliceStart(s);
        const float d1 = sliceStart(s + 1);
        for (int y = y0; y <= y1; ++y)
        {
            const float ny0 = -1.0f + 2.0f * static_cast<float>(y) / static_cast<float>(kClusterUp);
            const float ny1 = -1.0f + 2.0f * static_cast<float>(y + 1) / static_cast<float>(kClusterUp);
            const float cellLoY = std::min(ny0 * d0, ny0 * d1) / fy;
            const float cellHiY = std::max(ny1 * d0, ny1 * d1) / fy;
            const float dy = std::max({cellLoY - c.y, 0.0f, c.y - cellHiY});
            const float dz = std::max({-d1 - c.z, 0.0f, c.z + d0});
            if (dy * dy + dz * dz > reach2)
            {
                continue;
            }
            for (int x = x0; x <= x1; ++x)
            {
                // Behind a wall
                if (deepest != nullptr && d0 > (*deepest)[static_cast<size_t>(y * kClusterAcross + x)])
                {
                    continue;
                }
                const float nx0 = -1.0f + 2.0f * static_cast<float>(x) / static_cast<float>(kClusterAcross);
                const float nx1 = -1.0f + 2.0f * static_cast<float>(x + 1) / static_cast<float>(kClusterAcross);
                const float cellLoX = std::min(nx0 * d0, nx0 * d1) / fx;
                const float cellHiX = std::max(nx1 * d0, nx1 * d1) / fx;
                const float dx = std::max({cellLoX - c.x, 0.0f, c.x - cellHiX});
                if (dx * dx + dy * dy + dz * dz <= reach2)
                {
                    if (bounded)
                    {
                        const glm::vec3 middle = eye + turned * glm::vec3((cellLoX + cellHiX) * 0.5f, (cellLoY + cellHiY) * 0.5f, -(d0 + d1) * 0.5f);
                        const glm::vec3 half = across * glm::vec3((cellHiX - cellLoX) * 0.5f, (cellHiY - cellLoY) * 0.5f, (d1 - d0) * 0.5f);
                        if (glm::any(glm::greaterThan(middle - half, boxHi)) || glm::any(glm::lessThan(middle + half, boxLo)))
                        {
                            continue;
                        }
                    }
                    // Outside its beam, as a ball round the cell
                    if (narrow)
                    {
                        const glm::vec3 half{(cellHiX - cellLoX) * 0.5f, (cellHiY - cellLoY) * 0.5f, (d1 - d0) * 0.5f};
                        const glm::vec3 apart = glm::vec3((cellLoX + cellHiX) * 0.5f, (cellLoY + cellHiY) * 0.5f, -(d0 + d1) * 0.5f) - c;
                        const float ahead = glm::dot(apart, way);
                        const float aside = std::sqrt(std::max(glm::dot(apart, apart) - ahead * ahead, 0.0f));
                        if (aside * beam.cosine - ahead * sine > glm::length(half))
                        {
                            continue;
                        }
                    }
                    cells.push_back((s * kClusterUp + y) * kClusterAcross + x);
                }
            }
        }
    }
}

std::array<uint16_t, 4> SceneRenderer::PackReference(const glm::vec3& fromEye, float range, size_t row)
{
    std::array<uint16_t, 4> out{};
    float further = 0.05f; // what the rounding could have moved it
    for (int c = 0; c < 3; ++c)
    {
        const float at = std::clamp(fromEye[c], -511.0f, 511.0f);
        further += std::abs(at - fromEye[c]);
        out[static_cast<size_t>(c)] = static_cast<uint16_t>(std::round((at / 1024.0f + 0.5f) * 65535.0f));
    }
    // The longest stands for any reach at all
    const int reach = std::clamp(static_cast<int>(std::ceil((range + further) * 4.0f)), 0, 127);
    out[3] = static_cast<uint16_t>(row * 128u + static_cast<size_t>(reach));
    return out;
}

void SceneRenderer::BuildClusters()
{
    PRED_PROFILE_SCOPE("Render: clusters");
    m_clusterStats = ClusterStats{};
    std::vector<size_t> order;
    order.reserve(m_packed.size());
    const float roomReach = kRoomLampReach * Reach();
    for (size_t i = 0; i < m_packed.size(); ++i)
    {
        // Nor one that lights only what is behind walls, or a room far off
        const bool far = m_outOfDoors && m_packed[i].bounded && glm::distance(m_packed[i].position, m_clusterEye) - m_packed[i].range > roomReach;
        if (!m_packed[i].pinned && !far && !(m_occlusionSet && m_occlusion.Hides(m_packed[i].position, m_packed[i].range)))
        {
            order.push_back(i);
        }
    }
    const auto weight = [&](size_t i)
    {
        const float d = std::max(glm::length(m_packed[i].position - m_clusterEye) - m_packed[i].range * 0.5f, 1.0f);
        return m_packed[i].intensity / (d * d);
    };
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return weight(a) > weight(b); });
    if (order.size() > static_cast<size_t>(kClusterMostLights))
    {
        order.resize(static_cast<size_t>(kClusterMostLights));
        m_clusterStats.truncated = true;
    }

    constexpr size_t kRowFloats = static_cast<size_t>(kClusterLightTexels) * 4u;
    m_lightRows.assign(static_cast<size_t>(kClusterMostLights) * kRowFloats, 0.0f);
    m_rowReferences.resize(order.size());
    for (size_t row = 0; row < order.size(); ++row)
    {
        const PackedLight& light = m_packed[order[row]];
        m_rowReferences[row] = PackReference(light.position - m_clusterEye, light.range, row);
        const float* from = light.data;
        float* const texels = m_lightRows.data() + row * kRowFloats;
        // Its place, its reach below nought where it is kept in a room
        std::copy(from, from + 3, texels);
        texels[3] = light.bounded ? -light.range : light.range;
        // Its colour as bright as it is, and in one number its shadow's slot, its bounce and its size
        for (int c = 0; c < 3; ++c)
        {
            texels[4 + c] = from[4 + c] * from[7];
        }
        const float bounce = std::clamp(std::round(from[23] * 200.0f), 0.0f, 63.0f);
        const float size = std::clamp(std::round(from[14] * 50.0f) - 1.0f, 0.0f, 63.0f);
        texels[7] = (from[15] + 1.0f) * 4096.0f + bounce * 64.0f + size;
        // Its way folded into two numbers (an octahedron laid flat), and the cosines of its beam
        const glm::vec3 way = glm::vec3(from[8], from[9], from[10]) / (std::abs(from[8]) + std::abs(from[9]) + std::abs(from[10]));
        const auto fold = [&](float a, float b) { return way.z >= 0.0f ? a : (1.0f - std::abs(b)) * (a >= 0.0f ? 1.0f : -1.0f); };
        texels[8] = fold(way.x, way.y);
        texels[9] = fold(way.y, way.x);
        texels[10] = from[11];
        texels[11] = from[12];
        std::copy(from + 16, from + 19, texels + 12);
        std::copy(from + 20, from + 23, texels + 16);
    }
    ClusterDepths deepest;
    deepest.fill(1.0e9f);
    if (m_occlusionSet)
    {
        constexpr float kPast = 0.5f; // what stands out from a wall's far side by less is lit all the same
        for (int y = 0; y < kClusterUp; ++y)
        {
            for (int x = 0; x < kClusterAcross; ++x)
            {
                const float left = static_cast<float>(x) / kClusterAcross;
                const float top = 1.0f - static_cast<float>(y + 1) / kClusterUp;
                deepest[static_cast<size_t>(y * kClusterAcross + x)] = m_occlusion.Deepest(left, left + 1.0f / kClusterAcross, top, top + 1.0f / kClusterUp) + kPast;
            }
        }
    }
    // Every cell each reaches, a few slices to a thread
    constexpr int kSlicesEach = 4;
    constexpr int kLots = (kClusterSlices + kSlicesEach - 1) / kSlicesEach;
    constexpr size_t kEach = static_cast<size_t>(kClusterAcross) * kClusterUp * kSlicesEach;
    m_lots.resize(kLots);
    std::vector<float> away(order.size());
    for (size_t row = 0; row < order.size(); ++row)
    {
        away[row] = -(m_clusterView * glm::vec4(m_packed[order[row]].position, 1.0f)).z;
    }
    Workers::Get().Run(kLots, [&](int which)
    {
        ClusterLot& lot = m_lots[static_cast<size_t>(which)];
        const int first = which * kSlicesEach;
        lot.pairs.clear();
        lot.counts.assign(kEach, 0);
        lot.starts.resize(kEach);
        lot.busiest = 0;
        lot.full = false;
        const float from = SliceStarts()[static_cast<size_t>(first)];
        const float to = first + kSlicesEach >= kClusterSlices ? 1.0e9f : SliceStarts()[static_cast<size_t>(first + kSlicesEach)];
        for (size_t row = 0; row < order.size(); ++row)
        {
            const PackedLight& light = m_packed[order[row]];
            // Wholly nearer or further than these slices
            if (away[row] + light.range < from || away[row] - light.range > to)
            {
                continue;
            }
            ClusterCells(m_clusterView, m_clusterProjection, light.position, light.range, light.bounded, light.boundsMin, light.boundsMax, lot.found, first,
                         std::min(first + kSlicesEach, kClusterSlices), &deepest,
                         light.data[23] <= 0.0f ? Beam{{light.data[8], light.data[9], light.data[10]}, light.data[12]} : Beam{});
            for (const int index : lot.found)
            {
                const size_t cell = static_cast<size_t>(index) - static_cast<size_t>(first) * kClusterAcross * kClusterUp;
                if (lot.counts[cell] >= kClusterMostPerCell)
                {
                    lot.full = true;
                    continue;
                }
                lot.busiest = std::max(lot.busiest, ++lot.counts[cell]);
                lot.pairs.emplace_back(static_cast<uint16_t>(cell), static_cast<uint16_t>(row));
            }
        }
        // Each cell's together, the brightest first as they came
        uint32_t next = 0;
        for (size_t cell = 0; cell < kEach; ++cell)
        {
            lot.starts[cell] = next;
            next += lot.counts[cell];
        }
        lot.references.resize(lot.pairs.size());
        for (const auto& [cell, row] : lot.pairs)
        {
            lot.references[lot.starts[cell]++] = m_rowReferences[row];
        }
    });

    constexpr size_t cells = static_cast<size_t>(kClusterAcross) * kClusterUp * kClusterSlices;
    constexpr size_t most = static_cast<size_t>(kClusterIndexRow) * kClusterIndexRows;
    m_gridTexels.assign(cells * 2, 0.0f);
    m_indexTexels.resize(most);
    size_t next = 0;
    for (size_t which = 0; which < m_lots.size(); ++which)
    {
        const ClusterLot& lot = m_lots[which];
        m_clusterStats.truncated = m_clusterStats.truncated || lot.full;
        m_clusterStats.busiestCell = std::max<size_t>(m_clusterStats.busiestCell, lot.busiest);
        if (next + lot.references.size() > most)
        {
            m_clusterStats.truncated = true;
            break;
        }
        std::copy(lot.references.begin(), lot.references.end(), m_indexTexels.begin() + static_cast<ptrdiff_t>(next));
        for (size_t cell = 0; cell < std::min(kEach, cells - which * kEach); ++cell)
        {
            float* const texel = &m_gridTexels[(which * kEach + cell) * 2];
            texel[0] = static_cast<float>(next + lot.starts[cell] - lot.counts[cell]);
            texel[1] = static_cast<float>(lot.counts[cell]);
        }
        next += lot.references.size();
    }
    m_clusterStats.lights = order.size();
    m_clusterStats.references = next;

    const uint16_t rows = static_cast<uint16_t>(std::max<size_t>(order.size(), 1));
    bgfx::updateTexture2D(m_lightData, 0, 0, 0, 0, kClusterLightTexels, rows, bgfx::copy(m_lightRows.data(), static_cast<uint32_t>(rows) * kClusterLightTexels * 16u));
    bgfx::updateTexture2D(m_clusterGrid, 0, 0, 0, 0, static_cast<uint16_t>(kClusterAcross * kClusterUp),
                          static_cast<uint16_t>(kClusterSlices), bgfx::copy(m_gridTexels.data(), static_cast<uint32_t>(cells * 2 * 4)));
    const uint16_t indexRows = static_cast<uint16_t>(std::max<size_t>((next + kClusterIndexRow - 1) / kClusterIndexRow, 1));
    bgfx::updateTexture2D(m_lightIndex, 0, 0, 0, 0, static_cast<uint16_t>(kClusterIndexRow), indexRows,
                          bgfx::copy(m_indexTexels.data(), static_cast<uint32_t>(indexRows) * kClusterIndexRow * 8u));

    const float params[4] = {static_cast<float>(kClusterAcross), static_cast<float>(kClusterUp), static_cast<float>(kClusterSlices), 1.0f};
    const float depth[4] = {kClusterNear, static_cast<float>(kClusterSlices) / std::log(kClusterFar / kClusterNear), 0.0f, 0.0f};
    const float forward[4] = {m_clusterForward.x, m_clusterForward.y, m_clusterForward.z, 0.0f};
    bgfx::setUniform(m_uClusterParams, params);
    bgfx::setUniform(m_uClusterDepth, depth);
    bgfx::setUniform(m_uClusterForward, forward);
    const glm::mat4 fromEye = m_clusterProjection * glm::mat4(glm::mat3(m_clusterView));
    bgfx::setUniform(m_uClusterViewProj, glm::value_ptr(fromEye));
    float torch[kMaxPunctualLights * kLightStride] = {};
    for (const PackedLight& light : m_packed)
    {
        if (light.pinned)
        {
            std::copy(light.data, light.data + kLightStride, torch);
            break;
        }
    }
    bgfx::setUniform(m_uLights, torch, static_cast<uint16_t>(kMaxPunctualLights * kLightStride / 4));
}

void SceneRenderer::DrawOne(bgfx::ViewId view, const Mesh& mesh, const Material& material,
                            const glm::mat4& model, const Environment& environment,
                            const glm::vec3& cameraPosition)
{
    if (!bgfx::isValid(m_program) || !mesh.IsValid())
    {
        return;
    }
    SetEnvironmentUniforms(environment, cameraPosition, false);
    SubmitMesh(view, mesh, material, model, DrawState());
}

} // namespace pred
