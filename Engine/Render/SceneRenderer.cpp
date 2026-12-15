#include "Engine/Render/SceneRenderer.h"

#include "Engine/Core/Log.h"
#include "Engine/Debug/FrameStats.h"
#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"
#include "Engine/Render/SkyRenderer.h"
#include "Engine/Scene/Scene.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
// The sun's map is the one whose edges are looked at directly, so it gets the resolution. The sky's
// is only ever asked "is there a roof over this", an answer that changes over metres rather than
// centimetres, and a coarse map is also a softer one: its texels are 18 cm of world, which is the
// width of the fade at a doorway rather than a hard line across the floor.
// The near map does not need to be as big as the far one: it covers a fifth of the distance, so even
// at half the resolution its texels are a quarter the size.
// Four thousand and ninety-six, not two, and the reason is arithmetic rather than taste.
//
// The map covers a circle of `distance` around the player, so a texel is (2 * distance) / size of
// world. At 2048 over a 16 m radius that is 1.56 cm, and a shadow's silhouette is a staircase at
// texel scale whatever the filter does -- each texel either holds the occluder or does not. At the
// distance a player looks at their own shadow, 1.56 cm is about three pixels a step, which is
// exactly the "my shadow is pixelated" that keeps being reported.
//
// Doubling the side halves the step to 0.78 cm and, just as usefully, buys the range back: the map
// now reaches 24 m instead of 16 and the texel is still 1.17 cm, finer than it used to be at
// two-thirds the distance. 64 MB of the card, which is a fair price for the one effect in this game
// that is looked at closely from a metre away.
constexpr uint16_t kSunShadowSize = 4096;
// The sky map is read close up on walls, where a coarse texel shows as a square patch of dimmer
// ambient a hand span across -- reported as "big pixelated squares" next to a wall. It is not the
// resolution the occlusion needs, it is the resolution the eye needs at arm.s length.
// Deliberately very coarse, and the coarseness is the whole design.
//
// The sky term is not asking "what is directly over this point" -- that question has no good answer
// for the side of anything, whose own top is directly over it -- but "how much of the neighbourhood
// can see sky". So what matters is the size of the neighbourhood, and it has to sit between the two
// scales the answer differs at: wider than the things a surface belongs to, narrower than a room.
//
// At a quarter of a metre it was too narrow, and the way that showed was crates with one side dark
// and the top lit: a face of a metre-wide box never found open sky within reach of itself. Sixty
// centimetres clears a crate, a bench and a wall, and is still nothing against a room four metres
// across. Over a forty metre map that is a hundred and twenty-eight texels, which sounds absurd for
// a shadow map and is exactly right for this one.
constexpr uint16_t kSkyShadowSize = 512;
// The near sun map: the same sun over only the ground round the player, twelve metres out, which is
// where a shadow is looked at closely -- your own, the creature's across a room. 2048 texels over
// twenty-four metres is about a centimetre each, whatever the shadow distance is set to, so turning
// that up for the far shadows no longer coarsens the near ones. That is what made them pixelated again.
constexpr uint16_t kSunNearShadowSize = 2048;
// And over a whole site: 2048 texels across 720 m, a texel a third of a metre -- coarse, but what it is for is the
// shadow of a building, a ridge or the ship two hundred metres off, which ended at a line where the main map ran out
// (r.shadow_distance). Only things big enough for a shadow that size to show go into it.
constexpr uint16_t kSunFarShadowSize = 2048;
constexpr float kSunFarDistance = 360.0f;
constexpr float kSunFarDepthRange = 1500.0f;
constexpr float kSunFarSmallest = 1.5f;
constexpr float kSunNearDistance = 12.0f;
// The torch's. Smaller than the sun's, because a cone covers far less world: a 70 degree beam at 14
// metres is about 20 m across at the far end, so 1024 texels is 2 cm there and finer everywhere
// nearer. It is also redrawn every frame from a light that moves with the player's head, so it is
// the one map whose cost is paid continuously.
constexpr uint16_t kSpotShadowSize = 1024;
// How far the maps reach along their own axis, half of it towards the light from the player. Deep enough that nothing in a
// level stands outside it and gets quietly clipped out of its shadow -- a tall building or the rock round a site with the sun
// low, three hundred metres off along the light. (Metres in a float, so depth costs nothing in precision.)
constexpr float kShadowDepthRange = 600.0f;
// Too small to be worth a draw: anything under this radius (metres) that is smaller than this fraction of its distance -- about two
// pixels across on a 1080-line picture with the usual field of view. (Only the small: what is merged into a building or a site
// stands however far off it is, and is a draw either way.)
constexpr float kTinyCullRadius = 3.0f;
constexpr float kTinyCullRatio = 0.004f;
// And too small to be worth drawing its depth first (SceneRenderer::DepthFirst), by the same measure.
constexpr float kDepthFirstRatio = 0.03f;

// How the shaders are told a material is cut out (u_materialParams.w): not at all, a card that sways, one held still, or ground cover.
float CutoutKind(const Material& material)
{
    return !material.cutout ? 0.0f : material.cover ? 2.0f : material.still ? 1.25f : 1.0f;
}

// A mesh as a sphere in the world: its box's middle and the distance to its farthest corner, grown by
// however much the transform scales it. False when it has no box to go by.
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

bool SceneRenderer::InHiddenRegion(const Mesh& mesh, const glm::mat4& model) const
{
    if (m_hiddenRegions.empty())
    {
        return false;
    }
    // By the middle of its bounds (a merged piece is placed at the origin, its vertices where they are); a mesh that moves, by
    // where it is.
    glm::vec3 centre = glm::vec3(model[3]);
    float radius = 0.0f;
    if (!mesh.IsDynamic())
    {
        WorldSphere(mesh, model, centre, radius);
    }
    return std::any_of(m_hiddenRegions.begin(), m_hiddenRegions.end(), [&](const std::pair<glm::vec3, glm::vec3>& box)
                       { return glm::all(glm::greaterThanEqual(centre, box.first)) && glm::all(glm::lessThanEqual(centre, box.second)); });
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
    m_uAmbientSky = bgfx::createUniform("u_ambientSky", bgfx::UniformType::Vec4);
    m_uAmbientGround = bgfx::createUniform("u_ambientGround", bgfx::UniformType::Vec4);
    m_uFogColor = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
    m_uFogParams = bgfx::createUniform("u_fogParams", bgfx::UniformType::Vec4);
    m_uMist = bgfx::createUniform("u_mist", bgfx::UniformType::Vec4);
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
    m_uPrints = bgfx::createUniform("u_prints", bgfx::UniformType::Vec4, Environment::kPrints * 2);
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
    m_sLampShadow = bgfx::createUniform("s_lampShadow", bgfx::UniformType::Sampler);
    m_uLampShadowParams = bgfx::createUniform("u_lampShadowParams", bgfx::UniformType::Vec4);
    m_uOrganic = bgfx::createUniform("u_organic", bgfx::UniformType::Vec4);
    m_uOrganicBeat = bgfx::createUniform("u_organicBeat", bgfx::UniformType::Vec4);

    // The clustered lamps' three textures: read a texel at a time, never filtered.
    const uint64_t exact = BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP;
    m_lightData = bgfx::createTexture2D(6, kClusterMostLights, false, 1, bgfx::TextureFormat::RGBA32F, exact);
    m_clusterGrid = bgfx::createTexture2D(kClusterAcross * kClusterUp, kClusterSlices, false, 1, bgfx::TextureFormat::RG32F, exact);
    m_lightIndex = bgfx::createTexture2D(kClusterIndexRow, kClusterIndexRows, false, 1, bgfx::TextureFormat::R32F, exact);
    m_sLightData = bgfx::createUniform("s_lightData", bgfx::UniformType::Sampler);
    m_sClusterGrid = bgfx::createUniform("s_clusterGrid", bgfx::UniformType::Sampler);
    m_sLightIndex = bgfx::createUniform("s_lightIndex", bgfx::UniformType::Sampler);
    m_uClusterParams = bgfx::createUniform("u_clusterParams", bgfx::UniformType::Vec4);
    m_uClusterDepth = bgfx::createUniform("u_clusterDepth", bgfx::UniformType::Vec4);
    m_uClusterForward = bgfx::createUniform("u_clusterForward", bgfx::UniformType::Vec4);
    m_uFullbright = bgfx::createUniform("u_fullbright", bgfx::UniformType::Vec4);
    m_cellLights.resize(static_cast<size_t>(kClusterAcross * kClusterUp * kClusterSlices));

    // Occlusion is not required for a picture. If the depth program or the float target is missing
    // the game still runs, unshadowed, and says so once rather than every frame.
    const bgfx::ProgramHandle depthProgram = shaders.LoadProgram("vs_shadow", "fs_shadow");
    m_shadowCutProgram = shaders.LoadProgram("vs_shadow_cut", "fs_shadow_cut");
    m_decalProgram = shaders.LoadProgram("vs_decal", "fs_decal");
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

void SceneRenderer::Shutdown()
{
    for (bgfx::TextureHandle* texture : {&m_lightData, &m_clusterGrid, &m_lightIndex})
    {
        if (bgfx::isValid(*texture))
        {
            bgfx::destroy(*texture);
            *texture = BGFX_INVALID_HANDLE;
        }
    }
    for (bgfx::UniformHandle* handle : {&m_sLightData, &m_sClusterGrid, &m_sLightIndex, &m_uClusterParams, &m_uClusterDepth,
                                        &m_uClusterForward, &m_uFullbright})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
            *handle = BGFX_INVALID_HANDLE;
        }
    }
    m_lampShadows.Shutdown();
    for (bgfx::UniformHandle* handle : {&m_sLampShadow, &m_uLampShadowParams, &m_uOrganic, &m_uOrganicBeat})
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
        m_uLightColor,     m_uAmbientSky,      m_uAmbientGround,   m_uFogColor,
        m_uFogParams,      m_uMist,            m_uFogFrom,         m_uFarLand,         m_uFarColor,        m_uFarHaze,         m_uDeck,            m_uCameraPosition,  m_uGrade,           m_uLights,
        m_uSunShadowMtx,   m_uSunShadowAxis,   m_uSunShadowParams, m_uSkyShadowMtx,
        m_uSkyShadowAxis,  m_uSkyShadowParams, m_sBaseColor,       m_sSunShadow,
        m_sSkyShadow,      m_uClipPlane,       m_uReflectParams,   m_sReflection,      m_uMirrorPlane,
        m_uSpotShadowMtx,  m_uSpotShadowAxis,  m_uSpotShadowParams, m_sSpotShadow,
        m_uShadowTexelWorld, m_uSunNearShadowMtx, m_uSunNearShadowAxis, m_uSunNearShadowParams,
        m_sSunNearShadow, m_sNormalMap, m_sBlendColor, m_uSurfaceParams,
        m_sSteepColor, m_sSteepNormal, m_sBlendNormal, m_uBlendParams, m_uBlendShape, m_uSteepParams, m_uWearParams, m_uWind, m_uSurfaceWeather, m_uShelter, m_uPrints, m_uGroundParams, m_uSunFarShadowMtx, m_uSunFarShadowAxis,
        m_uSunFarShadowParams, m_uSunFarShadowTexel, m_sSunFarShadow};
    for (const bgfx::UniformHandle handle : uniforms)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
    }
    m_uBaseColor = m_uMaterialParams = m_uEmissive = BGFX_INVALID_HANDLE;
    m_uLightDirection = m_uLightColor = m_uAmbientSky = m_uAmbientGround = BGFX_INVALID_HANDLE;
    m_uFogColor = m_uFogParams = m_uMist = m_uFogFrom = m_uFarLand = m_uFarColor = m_uFarHaze = m_uDeck = m_uCameraPosition = BGFX_INVALID_HANDLE;
    m_uGrade = m_uLights = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_uOutput))
    {
        bgfx::destroy(m_uOutput);
    }
    m_uOutput = BGFX_INVALID_HANDLE;
    m_uSunShadowMtx = m_uSunShadowAxis = m_uSunShadowParams = BGFX_INVALID_HANDLE;
    m_uSkyShadowMtx = m_uSkyShadowAxis = m_uSkyShadowParams = BGFX_INVALID_HANDLE;
    m_sBaseColor = m_sSunShadow = m_sSkyShadow = BGFX_INVALID_HANDLE;
    m_uClipPlane = m_uReflectParams = m_sReflection = m_uMirrorPlane = BGFX_INVALID_HANDLE;
    m_uSpotShadowMtx = m_uSpotShadowAxis = m_uSpotShadowParams = m_sSpotShadow = BGFX_INVALID_HANDLE;
    m_uShadowTexelWorld = BGFX_INVALID_HANDLE;
    m_uSunNearShadowMtx = m_uSunNearShadowAxis = m_uSunNearShadowParams = m_sSunNearShadow = BGFX_INVALID_HANDLE;
    m_uSunFarShadowMtx = m_uSunFarShadowAxis = m_uSunFarShadowParams = m_uSunFarShadowTexel = m_sSunFarShadow = BGFX_INVALID_HANDLE;
    m_sNormalMap = m_sBlendColor = m_uSurfaceParams = BGFX_INVALID_HANDLE;
    m_sSteepColor = m_sSteepNormal = m_sBlendNormal = m_uBlendParams = m_uBlendShape = m_uSteepParams = m_uWearParams = m_uWind = m_uSurfaceWeather = m_uShelter = m_uPrints = m_uGroundParams = BGFX_INVALID_HANDLE;

    if (bgfx::isValid(m_reflectionTarget))
    {
        bgfx::destroy(m_reflectionTarget); // takes its colour and depth attachments with it
    }
    m_reflectionTarget = BGFX_INVALID_HANDLE;
    m_reflectionTexture = BGFX_INVALID_HANDLE;
    m_reflectionWidth = m_reflectionHeight = 0;
    m_reflectionReady = false;

    // The programs themselves are owned by the ShaderLibrary.
    m_program = BGFX_INVALID_HANDLE;
    m_shadowCutProgram = BGFX_INVALID_HANDLE;
    m_decalProgram = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_sCutout))
    {
        bgfx::destroy(m_sCutout);
    }
    m_sCutout = BGFX_INVALID_HANDLE;
}

// Uniforms that are the same for every mesh in a pass. Split out so the item icon atlas can draw
// single meshes through the same shader the world uses, rather than approximating them in 2D.
void SceneRenderer::SetEnvironmentUniforms(const Environment& environment,
                                           const glm::vec3& cameraPosition, bool withShadows)
{
    // Shader wants the direction *towards* the light, which is the opposite of travel direction.
    const glm::vec3 towardsLight = glm::normalize(-environment.sunDirection);
    const float lightDirection[4] = {towardsLight.x, towardsLight.y, towardsLight.z, 0.0f};
    const float lightColor[4] = {environment.sunColor.r, environment.sunColor.g, environment.sunColor.b,
                                 environment.sunIntensity};
    // Lightning (Environment::lightning) is the sky lighting up: cold white light from above for the moment it lasts, only
    // where the sky itself reaches (sent apart from the sky's own light, in its w, for the shader to keep out from under a
    // roof entirely -- the sky's own leaves a little in every room), a little of it back from the ground, and the air lit.
    const glm::vec3 flash = glm::vec3(0.75f, 0.8f, 1.0f) * std::max(environment.lightning, 0.0f);
    const glm::vec3 fog = environment.fogColor + flash * 0.12f;
    const float ambientSky[4] = {environment.ambientSky.r, environment.ambientSky.g, environment.ambientSky.b, std::max(environment.lightning, 0.0f)};
    const float ambientGround[4] = {environment.ambientGround.r, environment.ambientGround.g, environment.ambientGround.b, 0.0f};
    // (w: the haze thinning with height -- one over its scale height, nought for none.)
    const float fogColor[4] = {fog.r, fog.g, fog.b, environment.fogHeight > 1.0f ? 1.0f / environment.fogHeight : 0.0f};
    // (w: how hazy the air is, for light to show in it -- the torch's beam: thick in a sandstorm or a fog, a little on a clear
    // day, a little in a dusty room.)
    const float haze = std::clamp(environment.airHaze, 0.0f, 1.5f);
    const float fogParams[4] = {environment.fogStart, environment.fogEnd, environment.eyeOutdoors, haze};
    const float cameraPos[4] = {cameraPosition.x, cameraPosition.y, cameraPosition.z, 0.0f};

    bgfx::setUniform(m_uLightDirection, lightDirection);
    bgfx::setUniform(m_uLightColor, lightColor);
    bgfx::setUniform(m_uAmbientSky, ambientSky);
    bgfx::setUniform(m_uAmbientGround, ambientGround);
    bgfx::setUniform(m_uFogColor, fogColor);
    bgfx::setUniform(m_uFogParams, fogParams);
    // (z: the eye in water, Environment::eyeInMedium.)
    const float mist[4] = {environment.mistTop, std::clamp(environment.mistAmount, 0.0f, 1.0f), std::clamp(environment.eyeInMedium, 0.0f, 1.0f), 0.0f};
    bgfx::setUniform(m_uMist, mist);
    // (The fog measured from a point on the ground, so much: Environment::fogFrom.)
    const float fogFrom[4] = {environment.fogFrom.x, environment.fogFrom.z, std::clamp(environment.fogFromAmount, 0.0f, 1.0f), std::max(environment.fogFromReach, 1.0f)};
    bgfx::setUniform(m_uFogFrom, fogFrom);
    // (And what it comes round to there: Environment::farLand.)
    const float farLand[4] = {std::clamp(environment.farLand, 0.0f, 1.0f), environment.farOffset.x, environment.farOffset.y, environment.fogFrom.y};
    bgfx::setUniform(m_uFarLand, farLand);
    const float farColor[4] = {environment.farColor.r, environment.farColor.g, environment.farColor.b, 0.0f};
    bgfx::setUniform(m_uFarColor, farColor);
    bgfx::setUniform(m_uFarHaze, glm::value_ptr(environment.farHaze));
    // (And the cloud deck's shadow: Environment::deckShadow.)
    bgfx::setUniform(m_uDeck, glm::value_ptr(environment.deckShadow));
    bgfx::setUniform(m_uCameraPosition, cameraPos);
    const float wind[4] = {environment.wind.x, environment.wind.y, environment.windClock, 0.0f};
    bgfx::setUniform(m_uWind, wind);
    m_windNow = glm::make_vec4(wind);
    m_cameraNow = glm::make_vec4(cameraPos);
    const float surfaceWeather[4] = {std::clamp(environment.wetness, 0.0f, 1.0f), std::clamp(environment.snowCover, 0.0f, 1.0f),
                                     std::clamp(environment.shelterWet, 0.0f, 1.0f), std::clamp(environment.shelterSnow, 0.0f, 1.0f)};
    const float shelter[4] = {environment.shelter.x, environment.shelter.y, environment.shelter.z, environment.waterLevel};
    bgfx::setUniform(m_uShelter, shelter);
    const int prints = std::clamp(environment.printCount, 0, Environment::kPrints);
    const float groundParams[4] = {static_cast<float>(prints), environment.waterClock, environment.waterWets, environment.waterReach};
    bgfx::setUniform(m_uGroundParams, groundParams);
    if (prints > 0)
    {
        bgfx::setUniform(m_uPrints, environment.prints, static_cast<uint16_t>(prints * 2));
    }
    bgfx::setUniform(m_uSurfaceWeather, surfaceWeather);
    m_surfaceWeatherNow = glm::make_vec4(surfaceWeather);

    const float grade[4] = {environment.exposure, environment.contrast, m_shadowSettings.indoorLight,
                            withShadows ? static_cast<float>(m_shadowSettings.debugView) : 0.0f};
    bgfx::setUniform(m_uGrade, grade);

    // The lights are chosen per surface rather than here (see UploadLightsFor), unless the Draw is clustered.
    PackLights(environment);
    const float listed[4] = {static_cast<float>(kClusterAcross), static_cast<float>(kClusterUp), static_cast<float>(kClusterSlices), 0.0f};
    bgfx::setUniform(m_uClusterParams, listed);
    const float fullbright[4] = {m_fullbright && withShadows ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uFullbright, fullbright);

    // The occlusion maps. Both samplers are bound whatever happens: a sampler a shader declares and
    // nobody fills reads whatever was last in that slot, which is a picture that changes depending
    // on what else drew this frame. When a map is off, the flag below stops the shader looking at
    // it, and what is bound there does not matter.
    const bool sun = withShadows && m_shadowsReady && m_shadowSettings.sunEnabled;
    const bool sky = withShadows && m_shadowsReady && m_shadowSettings.skyEnabled;

    bgfx::setUniform(m_uSunShadowMtx, glm::value_ptr(m_sunShadow.TextureMatrix()));
    bgfx::setUniform(m_uSkyShadowMtx, glm::value_ptr(m_skyShadow.TextureMatrix()));
    bgfx::setUniform(m_uSunShadowAxis, glm::value_ptr(m_sunShadow.Axis()));
    bgfx::setUniform(m_uSkyShadowAxis, glm::value_ptr(m_skyShadow.Axis()));

    const float sunParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_sunShadow.Resolution(), 1)),
                                m_shadowSettings.sunBias, sun ? 1.0f : 0.0f,
                                m_shadowSettings.sunNormalOffset};
    const float skyParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_skyShadow.Resolution(), 1)),
                                m_shadowSettings.skyBias, sky ? 1.0f : 0.0f,
                                m_shadowSettings.skyNormalOffset};
    bgfx::setUniform(m_uSunNearShadowMtx, glm::value_ptr(m_sunNearShadow.TextureMatrix()));
    bgfx::setUniform(m_uSunNearShadowAxis, glm::value_ptr(m_sunNearShadow.Axis()));
    const float nearParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_sunNearShadow.Resolution(), 1)),
                                 m_shadowSettings.sunBias, sun ? 1.0f : 0.0f, m_shadowSettings.sunNormalOffset};
    bgfx::setUniform(m_uSunNearShadowParams, nearParams);
    bgfx::setUniform(m_uSunFarShadowMtx, glm::value_ptr(m_sunFarShadow.TextureMatrix()));
    bgfx::setUniform(m_uSunFarShadowAxis, glm::value_ptr(m_sunFarShadow.Axis()));
    const float farParams[4] = {1.0f / static_cast<float>(std::max<uint16_t>(m_sunFarShadow.Resolution(), 1)),
                                m_shadowSettings.sunBias, sun ? 1.0f : 0.0f, m_shadowSettings.sunNormalOffset};
    bgfx::setUniform(m_uSunFarShadowParams, farParams);
    const float farTexel[4] = {m_sunFarShadow.TexelSize(), 0.0f, 0.0f, 0.0f};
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

    // How much world one texel of each map covers. The slack every one of them needs is a distance
    // in the world, so it is worked out from this rather than being a constant somebody has to
    // remember to re-tune: raising the shadow distance from 16 m to 24 m made a sky texel half again
    // as wide and put the banding back on the ramps, and nothing in the code said it would.
    //
    // The torch's map is a cone, so its texels grow with distance and there is no single figure. The
    // one here is what a texel covers at the far end of the beam, which is the worst case and the
    // only place it matters.
    const float spotFar = m_spotShadow.Resolution() > 0
                              ? (2.0f * m_shadowSettings.spotRange) /
                                    static_cast<float>(m_spotShadow.Resolution())
                              : 0.0f;
    const float texelWorld[4] = {m_sunShadow.TexelSize(), m_skyShadow.TexelSize(), spotFar,
                                 m_sunNearShadow.TexelSize()};
    bgfx::setUniform(m_uShadowTexelWorld, texelWorld);
    const glm::vec4 lampParams = m_lampShadows.Params();
    bgfx::setUniform(m_uLampShadowParams, glm::value_ptr(lampParams));

    // No clip, and the mirror on if there is one to sample. Both are overridden immediately after
    // this by the reflection pass itself, which needs the opposite of each.
    //
    // These have to be set for every pass rather than once, because a uniform bgfx never sees set
    // holds whatever the last pass put there. Left alone, the icon atlas would inherit the world's
    // reflection and paint a slice of the level onto every metal item in the inventory.
    const float noClip[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float reflect[4] = {(withShadows && m_reflectionReady) ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uClipPlane, noClip);
    bgfx::setUniform(m_uReflectParams, reflect);
    bgfx::setUniform(m_uMirrorPlane, glm::value_ptr(m_reflectionPlane));
}

uint64_t SceneRenderer::DrawState() const
{
    // Primitives are wound counter-clockwise when seen from outside (the glTF convention). A
    // right-handed projection flips that to clockwise in screen space, so the winding to discard is
    // CW. Getting this backwards renders the *insides* of objects: surfaces lit by ambient only and
    // single-sided geometry such as the ground plane disappearing entirely.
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

void SceneRenderer::SubmitDepthFirst(const Mesh& mesh, const Material& material, const glm::mat4& model, float distance)
{
    // (What vs_mesh places a point by: nothing but the model and how much nearer it is drawn, for what comes here.)
    const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float nearer[4] = {0.0f, 0.0f, 0.0f, material.drawnNearer};
    const float cut[4] = {0.0f, 0.0f, 0.0f, CutoutKind(material)};
    bgfx::setUniform(m_uMaterialParams, cut);
    bgfx::setUniform(m_uOrganic, none);
    if (material.cutout && m_textures != nullptr)
    {
        // (What bends it and cuts it out, set with each: what is set once for all of them goes with the first handed over, which is not
        // the first drawn here -- and bent by the last picture's wind, its depth would not be the one it is shaded at.)
        bgfx::setTexture(0, m_sBaseColor, m_textures->Get(material.baseColorTexture));
        bgfx::setUniform(m_uWind, glm::value_ptr(m_windNow));
        bgfx::setUniform(m_uSurfaceWeather, glm::value_ptr(m_surfaceWeatherNow));
        bgfx::setUniform(m_uCameraPosition, glm::value_ptr(m_cameraNow));
    }
    bgfx::setUniform(m_uOrganicBeat, nearer);
    bgfx::setTransform(glm::value_ptr(model));
    if (mesh.IsDynamic())
    {
        bgfx::setVertexBuffer(0, mesh.dynamicVertexBuffer);
    }
    else
    {
        bgfx::setVertexBuffer(0, mesh.vertexBuffer);
    }
    bgfx::setIndexBuffer(mesh.indexBuffer);
    // (A card is seen from both sides.)
    bgfx::setState(BGFX_STATE_WRITE_Z | Depth::Test() | (material.cutout ? 0 : BGFX_STATE_CULL_CW) | BGFX_STATE_MSAA);
    // (The nearest first.)
    bgfx::submit(Renderer::kViewDepth, material.cutout ? m_depthCutProgram : m_depthProgram, static_cast<uint32_t>(std::clamp(distance, 0.0f, 60000.0f) * 64.0f));
}

void SceneRenderer::SubmitMesh(bgfx::ViewId view, const Mesh& mesh, const Material& material,
                               const glm::mat4& model, uint64_t state)
{
    const float baseColor[4] = {material.baseColor.r, material.baseColor.g, material.baseColor.b, std::clamp(material.weathering, 0.0f, 1.0f)};
    const float materialParams[4] = {material.metallic, material.roughness, material.reflectivity,
                                     material.glass > 0.0f ? -1.0f - std::clamp(material.glass, 0.0f, 1.0f) : CutoutKind(material)};
    // A card is seen from both sides.
    if (material.cutout)
    {
        state &= ~BGFX_STATE_CULL_MASK;
    }
    const float emissive[4] = {material.emissive.r, material.emissive.g, material.emissive.b, material.emissiveTextured ? 1.0f : material.emissiveByColour ? 2.0f : 0.0f};

    bgfx::setUniform(m_uBaseColor, baseColor);
    bgfx::setUniform(m_uMaterialParams, materialParams);
    bgfx::setUniform(m_uEmissive, emissive);
    bgfx::setUniform(m_uOrganic, glm::value_ptr(material.organic));
    const glm::vec4 organicBeat(glm::vec3(material.organicBeat), material.drawnNearer);
    bgfx::setUniform(m_uOrganicBeat, glm::value_ptr(organicBeat));
    const bool onScreen = view < Renderer::kViewOffscreenFirst;
    const float output[4] = {m_linearOutput && onScreen ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uOutput, output);

    // Always bound. A material with no texture of its own gets the library's white pixel, so the
    // shader multiplies by one and there is no second program and no branch per fragment.
    if (bgfx::isValid(m_sBaseColor) && m_textures != nullptr)
    {
        bgfx::setTexture(0, m_sBaseColor, m_textures->Get(material.baseColorTexture));
        // The surface maps, always bound like the colour (flat and white when there are none), and the scale they repeat
        // at, set on every draw: bgfx keeps a uniform from one draw to the next.
        // (A set's roughness is in its colour map's alpha: TextureLibrary::LoadSurfaceColour.)
        const TextureHandle normal = material.normalTexture.IsValid() ? material.normalTexture : m_textures->FlatNormal();
        bgfx::setTexture(10, m_sNormalMap, m_textures->Get(normal));
        const glm::vec4 surface{material.surfaceScale > 0.0f ? 1.0f / material.surfaceScale : 0.0f, std::clamp(material.surfaceKeep, 0.0f, 1.0f),
                                material.surfaceNatural ? 1.0f : 0.0f, material.surfaceOnThing ? 1.0f : 0.0f};
        bgfx::setUniform(m_uSurfaceParams, glm::value_ptr(surface));
        // The steep set, the same way.
        const bool steep = material.surfaceScale > 0.0f && material.steepScale > 0.0f && material.steepColorTexture.IsValid();
        bgfx::setTexture(12, m_sSteepColor, m_textures->Get(steep ? material.steepColorTexture : m_textures->White()));
        bgfx::setTexture(13, m_sSteepNormal, m_textures->Get(steep && material.steepNormalTexture.IsValid() ? material.steepNormalTexture : m_textures->FlatNormal()));
        const glm::vec4 steepParams{material.steepTint, steep ? 1.0f / material.steepScale : 0.0f};
        bgfx::setUniform(m_uSteepParams, glm::value_ptr(steepParams));
        // And the second ground set, in patches across the first.
        const bool blended = material.surfaceScale > 0.0f && material.blendScale > 0.0f && material.blendColorTexture.IsValid();
        bgfx::setTexture(11, m_sBlendColor, m_textures->Get(blended ? material.blendColorTexture : m_textures->White()));
        bgfx::setTexture(14, m_sBlendNormal,
                         m_textures->Get(blended && material.blendNormalTexture.IsValid() ? material.blendNormalTexture : m_textures->FlatNormal()));
        const glm::vec4 blendParams{material.blendTint, blended ? 1.0f / material.blendScale : 0.0f};
        // (z: the normal map by the mesh's own coordinates -- Material::normalByUV.)
        const glm::vec4 blendShape{std::clamp(material.blendShare, 0.0f, 1.0f), std::max(material.blendShore, 0.0f),
                                   material.normalByUV && material.surfaceScale <= 0.0f && material.normalTexture.IsValid() ? 1.0f : 0.0f, 0.0f};
        bgfx::setUniform(m_uBlendParams, glm::value_ptr(blendParams));
        bgfx::setUniform(m_uBlendShape, glm::value_ptr(blendShape));
        // Worn paint, the same way: off unless the set is laid on.
        const glm::vec4 wearParams{material.bareMetal, material.surfaceScale > 0.0f ? material.surfaceWear : 0.0f};
        bgfx::setUniform(m_uWearParams, glm::value_ptr(wearParams));
    }

    // And the two occlusion maps, here rather than once per pass with the rest of the environment.
    //
    // bgfx keeps uniform values between draws but does not keep texture bindings: a submit consumes
    // them, and the next draw starts with those sampler slots empty. Bound once before the loop, the
    // first mesh submitted reads the maps correctly and every mesh after it samples nothing -- which
    // is a bug that looks exactly like the maps being wrong rather than like a binding being lost,
    // because the first mesh is usually the ground and the ground is the one thing that came out
    // right.
    if (m_textures != nullptr)
    {
        const bgfx::TextureHandle white = m_textures->Get({});
        bgfx::setTexture(1, m_sSunShadow, m_shadowsReady ? m_sunShadow.Texture() : white);
        bgfx::setTexture(5, m_sSunNearShadow, m_shadowsReady ? m_sunNearShadow.Texture() : white);
        bgfx::setTexture(15, m_sSunFarShadow, m_shadowsReady ? m_sunFarShadow.Texture() : white);
        bgfx::setTexture(2, m_sSkyShadow, m_shadowsReady ? m_skyShadow.Texture() : white);
        bgfx::setTexture(3, m_sSpotShadow, m_shadowsReady ? m_spotShadow.Texture() : white);
        bgfx::setTexture(6, m_sLampShadow, m_lampShadows.Ready() ? m_lampShadows.Texture() : white);
        // And the mirror, for the same reason: a sampler the shader declares and nobody fills reads
        // whatever was last in that slot.
        bgfx::setTexture(4, m_sReflection,
                         bgfx::isValid(m_reflectionTexture) ? m_reflectionTexture : white);
    }

    // Clustered, the lamps are in the textures and only the torch is in the list, set once for the Draw.
    BindClusterTextures();
    if (!m_clustered)
    {
        UploadLightsFor(mesh, model);
    }
    bgfx::setTransform(glm::value_ptr(model));
    if (mesh.IsDynamic())
    {
        bgfx::setVertexBuffer(0, mesh.dynamicVertexBuffer);
    }
    else
    {
        bgfx::setVertexBuffer(0, mesh.vertexBuffer);
    }
    bgfx::setIndexBuffer(mesh.indexBuffer);
    bgfx::setState(state);
    bgfx::submit(view, m_program);

    ++m_stats.meshesSubmitted;
    m_stats.trianglesSubmitted += mesh.indexCount / 3;
}

void SceneRenderer::SubmitDepth(bgfx::ViewId view, const Mesh& mesh, const glm::mat4& model,
                                const ShadowMap& map, const Material* cutout)
{
    const bool cut = cutout != nullptr && cutout->cutout && bgfx::isValid(m_shadowCutProgram) && m_textures != nullptr;
    // This map's range, immediately before this draw. The uniform is shared between all three maps
    // and captured at submit, so it cannot be set once when the view starts: see ShadowMap::BindRange.
    map.BindRange();
    bgfx::setTransform(glm::value_ptr(model));
    if (mesh.IsDynamic())
    {
        bgfx::setVertexBuffer(0, mesh.dynamicVertexBuffer);
    }
    else
    {
        bgfx::setVertexBuffer(0, mesh.vertexBuffer);
    }
    bgfx::setIndexBuffer(mesh.indexBuffer);
    // Red and depth only: no colour to blend, no alpha, and the same winding discarded as the main
    // pass so a light sees the same faces the camera does. Wireframe is deliberately not honoured
    // here -- a wireframe world should still cast solid shadows, or turning it on to look at
    // geometry changes the lighting of everything.
    if (cut)
    {
        // Both sides, and only where the leaf is.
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

    // Which maps this frame, in turn -- so no frame has two of them to draw, as long as the eye goes no further than walking takes it:
    // the near one every second frame, the main one every third, the sky's and the far one between them.
    const auto due = [&](MapDrawn& map, bool turn, const glm::vec3& direction, float moved)
    {
        // (Carried along by something that has moved at all since: the map stands still in the world and the cabin does not, and every
        // shadow in it slid and jumped back every second frame coming in to land -- you, 2026-12-14.)
        const bool carried = glm::distance(map.anchor, m_shadowAnchor) > 0.001f;
        if (!turn && !carried && map.drawn && map.distance == settings.distance && glm::distance(map.focus, focus) < moved &&
            glm::dot(map.direction, direction) > 0.999999f * glm::length(map.direction) * glm::length(direction))
        {
            return false;
        }
        map = {focus, direction, m_shadowAnchor, settings.distance, true};
        return true;
    };
    const uint32_t turn = m_shadowTurn++ % 12;
    const glm::vec3 down{0.0f, -1.0f, 0.0f};
    const bool sunDue = settings.sunEnabled && due(m_sunDrawn, turn % 6 == 1 || turn % 6 == 3, environment.sunDirection, 1.5f);
    const bool sunNearDue = settings.sunEnabled && due(m_sunNearDrawn, turn % 2 == 0, environment.sunDirection, 0.5f);
    const bool skyDue = settings.skyEnabled && due(m_skyDrawn, turn == 5, down, 1.5f);
    const bool sunFarDue = settings.sunEnabled && due(m_sunFarDrawn, turn == 11, environment.sunDirection, 12.0f);

    // Both maps are fitted around the player rather than around the level. A level is bigger than a
    // map can be at any useful resolution, and the only part of it whose shadows anybody can see is
    if (sunDue)
    {
        m_sunShadow.Fit(focus, environment.sunDirection, settings.distance, kShadowDepthRange, m_shadowAnchor);
        m_sunShadow.Begin(sunView);
    }
    if (sunNearDue)
    {
        m_sunNearShadow.Fit(focus, environment.sunDirection, std::min(kSunNearDistance, settings.distance), kShadowDepthRange, m_shadowAnchor);
        m_sunNearShadow.Begin(sunNearView);
    }
    if (sunFarDue)
    {
        m_sunFarShadow.Fit(focus, environment.sunDirection, std::max(kSunFarDistance, settings.distance), kSunFarDepthRange);
        m_sunFarShadow.Begin(sunFarView);
    }
    // Straight down. The sky is not a direction but a hemisphere, and the honest version of this
    // would gather visibility over all of it; one look straight down is the cheapest approximation
    // that gets the thing that matters right, which is that a roof is between the room and the sky.
    if (skyDue)
    {
        m_skyShadow.Fit(focus, down, settings.distance, kShadowDepthRange, m_shadowAnchor);
        m_skyShadow.Begin(skyView);
    }

    // And the torch, which is whatever is in the first light slot if it is a cone.
    //
    // One shadowed punctual light rather than all four. Each one is a whole extra pass over the
    // scene, and the game already sorts the slots by what each light actually contributes at the
    // eye -- so slot zero is the brightest thing near the player, which is the one whose leaking
    // through a wall anybody would notice. A muzzle flash lands there for the frames it exists and
    // gets shadowed too, which is a bonus rather than the point.
    //
    // Only a cone. A bulb throws light in every direction and one square map cannot see all of it;
    // that wants a cube map and a much larger change.
    const PunctualLight& first = environment.lights[0];
    const bool coneLight = first.intensity > 0.0f && first.range > 0.0f && first.outerAngle < 89.0f;
    if (settings.spotEnabled && coneLight)
    {
        // Remembered so the shading pass can work out what one of the cone.s texels covers at the far
        // end of the beam, which is the worst case for its slack.
        m_shadowSettings.spotRange = first.range;
        m_spotShadow.FitSpot(first.position, first.direction, first.outerAngle, first.range);
        m_spotShadow.Begin(spotView);
        m_spotShadowLit = true;
    }

    // And the lamps', drawn a few at a time and kept.
    if (LampShadowsEnabled())
    {
        PRED_PROFILE_SCOPE("Render: lamp shadows");
        m_lampShadows.Update(environment.sceneLights, focus, m_clusterForward, Renderer::kViewLampShadowFirst, scene, meshes);
    }

    m_stats.shadowsByName.clear();
    scene.ForEachShadowCaster(
        [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
        {
            if (!renderer.castsShadow)
            {
                return;
            }
            const Mesh* mesh = meshes.Get(renderer.mesh);
            if (mesh == nullptr || !mesh->IsValid())
            {
                return;
            }
            const glm::mat4 model = transform.Matrix();
            if (!renderer.ignoresHiddenRegions && InHiddenRegion(*mesh, model))
            {
                return;
            }
            // Each map only what can fall inside it: the sun's and the sky's cover the shadow distance
            // round the player, the torch's its beam. Everything in the world went into all four.
            glm::vec3 centre{0.0f};
            float radius = 1.0e9f;
            const bool sized = !mesh->IsDynamic() && WorldSphere(*mesh, model, centre, radius);
            const auto into = [&](bgfx::ViewId view, const ShadowMap& map, const Material* cutout)
            {
                SubmitDepth(view, *mesh, model, map, cutout);
                if (m_byName)
                {
                    auto& [draws, triangles] = m_stats.shadowsByName[scene.Name(entity)];
                    ++draws;
                    triangles += mesh->indexCount / 3;
                }
            };
            // In a map when its shadow can fall inside it -- along the light, not by how far it is from the player: a tall
            // building some way off throws its shadow right to the player's feet with the sun low, and measured by distance
            // it went in and out of the map as the player walked, its shadow with it.
            if (sunDue && (!sized || m_sunShadow.Covers(centre, radius)))
            {
                into(sunView, m_sunShadow, &renderer.material);
            }
            if (sunNearDue && (!sized || m_sunNearShadow.Covers(centre, radius)))
            {
                into(sunNearView, m_sunNearShadow, &renderer.material);
            }
            if (sunFarDue && renderer.castsFarShadow && sized && radius >= kSunFarSmallest && m_sunFarShadow.Covers(centre, radius))
            {
                into(sunFarView, m_sunFarShadow, &renderer.material);
            }
            if (skyDue && renderer.blocksSky && (!sized || m_skyShadow.Covers(centre, radius)))
            {
                into(skyView, m_skyShadow, nullptr);
            }
            if (m_spotShadowLit && (!sized || glm::distance(centre, first.position) < first.range + radius))
            {
                into(spotView, m_spotShadow, &renderer.material);
            }
        });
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

    // The target follows the window at half its width and height.
    //
    // A mirror is looked at through a surface, from a distance, and at an angle; half resolution
    // there is very hard to see and is a quarter of the pixels of a second full pass. The cost of
    // this feature is a whole extra draw of the scene, so the place to spend care is on not making
    // it two full ones.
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
        // The frame buffer owns both from here: destroying it destroys them.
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

    // The camera, reflected across the mirror's plane.
    //
    // Reflecting the world instead would do equally well and would mean moving every object;
    // reflecting the camera moves one matrix. Householder: P' = P - 2(N.P + d)N, written out as a
    // matrix so it can be composed with the view in one multiply.
    //
    // What this costs is that the reflection turns every triangle inside out, so the winding to
    // discard is the opposite one for this pass. Miss that and the mirror shows the insides of
    // everything -- ambient-lit shells with the ground missing, which reads as the reflection being
    // broken rather than as a culling mistake.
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

    // Two views into the one target, the same way the world is drawn: the sky clears the colour and
    // the world clears only the depth over the top of it. One view would not do, because bgfx sorts
    // the draws inside a view and the sky writes no depth -- sorted after the world it would paint
    // straight over it.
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

    // Lit as the world is, from the reflected eye, with the mirror term off so a mirror cannot
    // appear inside its own reflection, and with everything behind the plane clipped away.
    SetEnvironmentUniforms(scene.GetEnvironment(), reflectedEye, true);
    const float noReflection[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uReflectParams, noReflection);
    bgfx::setUniform(m_uClipPlane, glm::value_ptr(plane));

    const uint64_t state = (DrawState() & ~BGFX_STATE_CULL_MASK) | BGFX_STATE_CULL_CCW;
    m_lightsNearSet = true;
    m_lightsNear = cameraPosition;
    // Only what the mirror can show (FIX 502): what is in the reflected camera's view -- and, given a reach (a mirror in a room), what is
    // near enough, and none of the great outdoor meshes (the land, its grass, its far scenery) the room's walls hide anyway. Drawing
    // the whole world again behind a bathroom mirror took a frame from 4 ms to 50.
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
    scene.ForEachReflected(
        [&](Entity, const Transform& transform, const MeshRenderer& renderer)
        {
            const Mesh* mesh = meshes.Get(renderer.mesh);
            if (mesh == nullptr || !mesh->IsValid())
            {
                return;
            }
            glm::vec3 centre;
            float radius = 0.0f;
            if (!mesh->IsDynamic() && WorldSphere(*mesh, transform.Matrix(), centre, radius) && !seen(centre, radius))
            {
                return;
            }
            if (!renderer.ignoresHiddenRegions && InHiddenRegion(*mesh, transform.Matrix()))
            {
                return;
            }
            SubmitMesh(worldView, *mesh, renderer.material, transform.Matrix(), state);
        });

    // Whatever this pass drew is not part of the frame's count: those are the meshes the player can
    // see, and doubling them because the scene was drawn twice makes the number mean nothing.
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
        // Standing in for a lamp that has its own shadow now: that lamp does this itself.
        if (light.fallbackFor != 0 && LampSlot(light.fallbackFor) >= 0)
        {
            return;
        }
        PackedLight packed;
        const glm::vec3 direction = glm::length(light.direction) > 1e-4f ? glm::normalize(light.direction)
                                                                         : glm::vec3(0.0f, -1.0f, 0.0f);
        // Cones are authored in degrees from the axis and compared as cosines, so the conversion happens
        // once here rather than per pixel. The outer is forced a shade wider than the inner, or the divide
        // between them in the shader is by zero.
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
        // Its shadow's slot in the lamps' atlas, or -1: with one, it is not kept in its box -- the walls
        // keep it in its room, and it comes through a doorway as far as it would.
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
    // And only lights that can reach something in view: the rest of the level's lamps were weighed for
    // every piece drawn, hundreds of them, every frame.
    if (m_cullEnabled)
    {
        m_packed.erase(std::remove_if(m_packed.begin(), m_packed.end(),
                                      [this](const PackedLight& light) { return !light.pinned && !InView(light.position, light.range); }),
                       m_packed.end());
    }
}

void SceneRenderer::UploadLightsFor(const Mesh& mesh, const glm::mat4& model)
{
    // The surface as a sphere in the world: its box's middle and the distance to its farthest corner,
    // grown by however much the transform scales it.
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
    // (In a mirror: the part of a big surface round the eye.)
    if (m_lightsNearSet && glm::distance(m_lightsNear, centre) < radius)
    {
        centre = m_lightsNear;
        radius = std::min(radius, 8.0f);
    }

    // Whatever reaches it, strongest at its nearest point first. The shadowed slot keeps its place: its
    // shadow map was drawn for it, and only slot nought reads one.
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
        // Kept in its room: a surface wholly outside the box cannot be lit by it, and should not spend one
        // of its few slots on it.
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
        // By how near it is to the surface, and among those touching it by how near to its middle: with
        // only the first ranking every lamp touching a long wall tied, the choice between them was
        // arbitrary, and two pieces of one wall side by side chose differently -- a hard line down the
        // wall where one piece had a lamp the next did not.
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
    // The four sides and the far end, straight out of the matrix (Gribb and Hartmann). Not the near end,
    // whose form depends on the backend's depth range, and which culls nothing the sides do not.
    const glm::vec4 row0{m[0][0], m[1][0], m[2][0], m[3][0]};
    const glm::vec4 row1{m[0][1], m[1][1], m[2][1], m[3][1]};
    const glm::vec4 row2{m[0][2], m[1][2], m[2][2], m[3][2]};
    const glm::vec4 row3{m[0][3], m[1][3], m[2][3], m[3][3]};
    // The far end is where depth is 1, or with depth reversed where it is 0.
    const glm::vec4 planes[5] = {row3 + row0, row3 - row0, row3 + row1, row3 - row1, Depth::Reversed() ? row2 : row3 - row2};
    for (int i = 0; i < 5; ++i)
    {
        const float length = glm::length(glm::vec3(planes[i]));
        m_cullPlanes[i] = length > 1e-6f ? planes[i] / length : planes[i];
    }
    m_cullEnabled = true;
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
    // Only what can be seen. Everything in the world was drawn every frame -- every room of every map,
    // every patch of a nest behind the player -- and each piece weighed every light in the level.
    scene.ForEachMeshRenderer(
        [&](Entity entity, const Transform& transform, const MeshRenderer& renderer)
        {
            const Mesh* mesh = meshes.Get(renderer.mesh);
            if (mesh == nullptr || !mesh->IsValid())
            {
                return;
            }
            const glm::mat4 model = transform.Matrix();
            if (!renderer.ignoresHiddenRegions && InHiddenRegion(*mesh, model))
            {
                return;
            }
            glm::vec3 centre;
            float radius = 0.0f;
            // Not a mesh whose vertices move (a skinned body): its box is its rest pose, not where it is.
            if (m_cullEnabled && !mesh->IsDynamic() && WorldSphere(*mesh, model, centre, radius) && !InView(centre, radius))
            {
                return;
            }
            // Nor what is too small at its distance to be seen: under a couple of pixels across, a ceiling lamp's housing across the
            // site, a door three buildings off. A draw each all the same -- a thousand of the lamps' alone, every frame, at a site.
            if (m_cullEnabled && !mesh->IsDynamic() && radius > 0.0f && radius < kTinyCullRadius &&
                radius < glm::distance(centre, cameraPosition) * kTinyCullRatio)
            {
                return;
            }
            if (m_cullEnabled && renderer.drawDistance > 0.0f && radius > 0.0f &&
                glm::distance(centre, cameraPosition) - radius > renderer.drawDistance)
            {
                return;
            }
            if (m_regionEnabled && !renderer.farVisible && WorldSphere(*mesh, model, centre, radius) &&
                glm::distance(centre, m_regionCentre) - radius > m_regionRadius)
            {
                return;
            }
            // (Glass after the world, through it: DrawGlass.)
            if (renderer.material.glass > 0.0f)
            {
                m_glassDraws.push_back({mesh, model, renderer.material});
                return;
            }
            // (A mark on a surface after the world, over it: DrawDecals.)
            if (renderer.material.decal)
            {
                m_decals.push_back({mesh, model});
                return;
            }
            // In the picture its depth first, then shaded only where it is what is seen. (Not what is small where it stands: a draw
            // more each, for a few pixels.)
            const float away = radius > 0.0f ? std::max(glm::distance(centre, cameraPosition) - radius, 0.0f) : 0.0f;
            const bool first = view == Renderer::kViewMain && DepthFirst(renderer.material, radius > 0.0f && radius < away * kDepthFirstRatio);
            if (first)
            {
                SubmitDepthFirst(*mesh, renderer.material, model, away);
            }
            SubmitMesh(view, *mesh, renderer.material, model, first ? (state & ~(BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_MASK)) | BGFX_STATE_DEPTH_TEST_EQUAL : state);
            if (m_byName)
            {
                auto& [draws, triangles] = m_stats.byName[scene.Name(entity)];
                ++draws;
                triangles += mesh->indexCount / 3;
            }
        });
    m_cullEnabled = false;
    m_regionEnabled = false;
    m_clustered = false;
}

void SceneRenderer::DrawDecals(bgfx::ViewId view)
{
    if (!bgfx::isValid(m_decalProgram))
    {
        return;
    }
    // Multiplied into what is there (BLEND_MULTIPLY: the picture's colour times its own), on the surface under it -- tested against
    // the world's depth, a few millimetres in front of what it lies on -- and writing none.
    const uint64_t state = BGFX_STATE_WRITE_RGB | Depth::Test() | BGFX_STATE_CULL_CW | BGFX_STATE_MSAA | BGFX_STATE_BLEND_MULTIPLY;
    for (const auto& [mesh, model] : m_decals)
    {
        bgfx::setTransform(glm::value_ptr(model));
        bgfx::setVertexBuffer(0, mesh->vertexBuffer);
        bgfx::setIndexBuffer(mesh->indexBuffer);
        bgfx::setState(state);
        bgfx::submit(view, m_decalProgram);
    }
    m_decals.clear();
}

void SceneRenderer::DrawGlass(bgfx::ViewId view)
{
    // Over what is behind it, blended by how much of it there is, seen from both sides, writing no depth (so glass behind glass
    // still shows): the mesh's own shading -- the sky's reflection and the sun's highlight -- with its alpha (fs_mesh).
    const uint64_t state = BGFX_STATE_WRITE_RGB | Depth::Test() | BGFX_STATE_MSAA | BGFX_STATE_BLEND_ALPHA;
    for (const GlassDraw& glass : m_glassDraws)
    {
        SubmitMesh(view, *glass.mesh, glass.material, glass.model, glass.material.glassDepth ? state | BGFX_STATE_WRITE_Z : state);
    }
    m_glassDraws.clear();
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
    // Bound for every draw, clustered or not: bgfx forgets bindings after a submit, and a sampler the shader
    // declares and nobody fills reads whatever was last there.
    bgfx::setTexture(7, m_sLightData, m_lightData);
    bgfx::setTexture(8, m_sClusterGrid, m_clusterGrid);
    bgfx::setTexture(9, m_sLightIndex, m_lightIndex);
}

void SceneRenderer::ClusterCells(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& centre, float radius,
                                 bool bounded, const glm::vec3& boxLo, const glm::vec3& boxHi, std::vector<int>& cells)
{
    cells.clear();
    // In view space the camera looks down -z, and a point's depth is -z.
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
    if (farthest < kClusterNear || nearest > kClusterFar)
    {
        return;
    }
    nearest = std::max(nearest, kClusterNear);
    farthest = std::min(farthest, kClusterFar);

    // Which cells across and up: the box's corners, at its nearest and farthest depth in front of the camera.
    // A perspective with its middle in the middle: ndc x = fx * x / depth.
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
    const auto sliceStart = [&](int index) { return kClusterNear * std::exp(static_cast<float>(index) / perLog); };
    const int x0 = column(ndcLoX, kClusterAcross), x1 = column(ndcHiX, kClusterAcross);
    const int y0 = column(ndcLoY, kClusterUp), y1 = column(ndcHiY, kClusterUp);
    const int s0 = slice(nearest), s1 = slice(farthest);

    // And of those, the ones the sphere itself reaches: the cell as a box in view space, and whether the
    // nearest point of it to the lamp is within its reach. A sphere is round, and a box round it put a lamp
    // beside the camera in every cell of the picture.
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
                const float nx0 = -1.0f + 2.0f * static_cast<float>(x) / static_cast<float>(kClusterAcross);
                const float nx1 = -1.0f + 2.0f * static_cast<float>(x + 1) / static_cast<float>(kClusterAcross);
                const float cellLoX = std::min(nx0 * d0, nx0 * d1) / fx;
                const float cellHiX = std::max(nx1 * d0, nx1 * d1) / fx;
                const float dx = std::max({cellLoX - c.x, 0.0f, c.x - cellHiX});
                if (dx * dx + dy * dy + dz * dz <= reach2)
                {
                    cells.push_back((s * kClusterUp + y) * kClusterAcross + x);
                }
            }
        }
    }
}

void SceneRenderer::BuildClusters()
{
    m_clusterStats = ClusterStats{};
    for (std::vector<uint16_t>& cell : m_cellLights)
    {
        cell.clear();
    }

    // The lamps, strongest at the eye first, so that if a cell has more than it can take the ones it drops
    // are the ones that matter least. The torch is not among them: it is in the list, with its shadow.
    std::vector<size_t> order;
    order.reserve(m_packed.size());
    for (size_t i = 0; i < m_packed.size(); ++i)
    {
        if (!m_packed[i].pinned)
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

    m_lightRows.assign(static_cast<size_t>(kClusterMostLights) * kLightStride, 0.0f);
    for (size_t row = 0; row < order.size(); ++row)
    {
        const PackedLight& light = m_packed[order[row]];
        std::copy(light.data, light.data + kLightStride, m_lightRows.begin() + static_cast<ptrdiff_t>(row * kLightStride));
        // Every cell it reaches: its sphere, cut to its room's box when it is kept in one.
        ClusterCells(m_clusterView, m_clusterProjection, light.position, light.range, light.bounded, light.boundsMin,
                     light.boundsMax, m_lightCells);
        for (const int index : m_lightCells)
        {
            std::vector<uint16_t>& cell = m_cellLights[static_cast<size_t>(index)];
            if (cell.size() < static_cast<size_t>(kClusterMostPerCell))
            {
                cell.push_back(static_cast<uint16_t>(row));
            }
            else
            {
                m_clusterStats.truncated = true;
            }
        }
    }

    // The cells' lists end to end, and each cell told where its own begins and how long it is.
    const size_t cells = m_cellLights.size();
    const size_t most = static_cast<size_t>(kClusterIndexRow) * kClusterIndexRows;
    m_gridTexels.assign(cells * 2, 0.0f);
    m_indexTexels.assign(most, 0.0f);
    size_t next = 0;
    for (size_t c = 0; c < cells; ++c)
    {
        const std::vector<uint16_t>& list = m_cellLights[c];
        const size_t count = std::min(list.size(), most - next);
        if (count < list.size())
        {
            m_clusterStats.truncated = true;
        }
        m_gridTexels[c * 2 + 0] = static_cast<float>(next);
        m_gridTexels[c * 2 + 1] = static_cast<float>(count);
        for (size_t k = 0; k < count; ++k)
        {
            m_indexTexels[next + k] = static_cast<float>(list[k]);
        }
        next += count;
        m_clusterStats.busiestCell = std::max(m_clusterStats.busiestCell, list.size());
    }
    m_clusterStats.lights = order.size();
    m_clusterStats.references = next;

    const uint16_t rows = static_cast<uint16_t>(std::max<size_t>(order.size(), 1));
    bgfx::updateTexture2D(m_lightData, 0, 0, 0, 0, 6, rows, bgfx::copy(m_lightRows.data(), static_cast<uint32_t>(rows) * 6u * 16u));
    bgfx::updateTexture2D(m_clusterGrid, 0, 0, 0, 0, static_cast<uint16_t>(kClusterAcross * kClusterUp),
                          static_cast<uint16_t>(kClusterSlices), bgfx::copy(m_gridTexels.data(), static_cast<uint32_t>(cells * 2 * 4)));
    const uint16_t indexRows = static_cast<uint16_t>(std::max<size_t>((next + kClusterIndexRow - 1) / kClusterIndexRow, 1));
    bgfx::updateTexture2D(m_lightIndex, 0, 0, 0, 0, static_cast<uint16_t>(kClusterIndexRow), indexRows,
                          bgfx::copy(m_indexTexels.data(), static_cast<uint32_t>(indexRows) * kClusterIndexRow * 4u));

    // The shader told it is clustered, where the slices are, and which way the camera looks; and the list
    // holding only the torch, once for the whole Draw.
    const float params[4] = {static_cast<float>(kClusterAcross), static_cast<float>(kClusterUp), static_cast<float>(kClusterSlices), 1.0f};
    const float depth[4] = {kClusterNear, static_cast<float>(kClusterSlices) / std::log(kClusterFar / kClusterNear), 0.0f, 0.0f};
    const float forward[4] = {m_clusterForward.x, m_clusterForward.y, m_clusterForward.z, 0.0f};
    bgfx::setUniform(m_uClusterParams, params);
    bgfx::setUniform(m_uClusterDepth, depth);
    bgfx::setUniform(m_uClusterForward, forward);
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
