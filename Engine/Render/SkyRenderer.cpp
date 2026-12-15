#include "Engine/Render/SkyRenderer.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"
#include "Engine/Scene/Scene.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>

namespace pred
{

bool SkyRenderer::Init(ShaderLibrary& shaders)
{
    m_program = shaders.LoadProgram("vs_sky", "fs_sky");
    if (!bgfx::isValid(m_program))
    {
        PRED_LOG_WARN(Render, "SkyRenderer: no sky program; the background stays flat");
        return false;
    }

    m_layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    // One triangle rather than two, covering the screen twice over. A quad has a seam down its
    // diagonal where the two triangles meet, and every pixel along it is shaded twice.
    static const float kCorners[] = {-1.0f, -1.0f, 0.0f, 3.0f, -1.0f, 0.0f, -1.0f, 3.0f, 0.0f};
    m_triangle = bgfx::createVertexBuffer(bgfx::makeRef(kCorners, sizeof(kCorners)), m_layout);

    m_uRays = bgfx::createUniform("u_skyRays", bgfx::UniformType::Mat4);
    m_uDepth = bgfx::createUniform("u_skyDepth", bgfx::UniformType::Vec4);
    m_uZenith = bgfx::createUniform("u_skyZenith", bgfx::UniformType::Vec4);
    m_uHorizon = bgfx::createUniform("u_skyHorizon", bgfx::UniformType::Vec4);
    m_uGround = bgfx::createUniform("u_skyGround", bgfx::UniformType::Vec4);
    m_uSun = bgfx::createUniform("u_skySun", bgfx::UniformType::Vec4);
    m_uSun2 = bgfx::createUniform("u_skySun2", bgfx::UniformType::Vec4);
    m_uSun2Color = bgfx::createUniform("u_skySun2Color", bgfx::UniformType::Vec4);
    m_uSunColor = bgfx::createUniform("u_skySunColor", bgfx::UniformType::Vec4);
    m_uGrade = bgfx::createUniform("u_skyGrade", bgfx::UniformType::Vec4);
    m_uSpace = bgfx::createUniform("u_skySpace", bgfx::UniformType::Vec4);
    m_uPlanet = bgfx::createUniform("u_skyPlanet", bgfx::UniformType::Vec4);
    m_uPlanetA = bgfx::createUniform("u_planetA", bgfx::UniformType::Vec4);
    m_uPlanetB = bgfx::createUniform("u_planetB", bgfx::UniformType::Vec4);
    m_uPlanetC = bgfx::createUniform("u_planetC", bgfx::UniformType::Vec4);
    m_uPlanetD = bgfx::createUniform("u_planetD", bgfx::UniformType::Vec4);
    m_uPlanetE = bgfx::createUniform("u_planetE", bgfx::UniformType::Vec4);
    m_uBodies = bgfx::createUniform("u_skyBodies", bgfx::UniformType::Vec4, Environment::kSkyBodies * 2);
    m_uRings = bgfx::createUniform("u_skyRings", bgfx::UniformType::Vec4);
    m_uRingColor = bgfx::createUniform("u_skyRingColor", bgfx::UniformType::Vec4);
    m_uAir = bgfx::createUniform("u_skyAir", bgfx::UniformType::Vec4);
    m_uClouds = bgfx::createUniform("u_skyClouds", bgfx::UniformType::Vec4);
    m_uBolt = bgfx::createUniform("u_skyBolt", bgfx::UniformType::Vec4);
    m_uNebula = bgfx::createUniform("u_skyNebula", bgfx::UniformType::Vec4);
    m_uStarTurn = bgfx::createUniform("u_skyStarTurn", bgfx::UniformType::Mat4);
    m_uTorch = bgfx::createUniform("u_skyTorch", bgfx::UniformType::Vec4, 4);
    m_uFog = bgfx::createUniform("u_skyFog", bgfx::UniformType::Vec4);
    m_uOwnRings = bgfx::createUniform("u_skyOwnRings", bgfx::UniformType::Vec4);
    m_uUp = bgfx::createUniform("u_skyUp", bgfx::UniformType::Vec4);
    return true;
}

void SkyRenderer::Shutdown()
{
    const bgfx::UniformHandle uniforms[] = {m_uRays, m_uDepth, m_uZenith, m_uHorizon, m_uGround, m_uSun, m_uSunColor, m_uSun2, m_uSun2Color,
                                            m_uGrade, m_uSpace, m_uPlanet, m_uPlanetA, m_uPlanetB, m_uPlanetC, m_uPlanetD, m_uPlanetE, m_uBodies, m_uRings, m_uRingColor, m_uAir, m_uClouds, m_uBolt, m_uNebula, m_uStarTurn, m_uTorch, m_uFog, m_uOwnRings, m_uUp};
    for (const bgfx::UniformHandle handle : uniforms)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
    }
    m_uRays = m_uDepth = m_uZenith = m_uHorizon = m_uGround = BGFX_INVALID_HANDLE;
    m_uSun = m_uSunColor = m_uSun2 = m_uSun2Color = m_uGrade = BGFX_INVALID_HANDLE;
    m_uSpace = m_uPlanet = BGFX_INVALID_HANDLE;
    m_uPlanetA = m_uPlanetB = m_uPlanetC = m_uPlanetD = m_uPlanetE = BGFX_INVALID_HANDLE;
    m_uBodies = BGFX_INVALID_HANDLE;
    m_uRings = m_uRingColor = m_uAir = m_uClouds = m_uBolt = m_uNebula = m_uStarTurn = m_uTorch = m_uFog = m_uOwnRings = m_uUp = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_triangle))
    {
        bgfx::destroy(m_triangle);
    }
    m_triangle = BGFX_INVALID_HANDLE;
    m_program = BGFX_INVALID_HANDLE; // owned by the ShaderLibrary
}

namespace
{
// The sky low over the horizon, and how far the fog has closed in on it (Draw), before it is turned down as a whole by `dim`.
// (A little paler than the fog low in the sky -- the air seen through edge on -- not a glare: at two and a half times it, a hard white
// band stood along every horizon: you, 2026-11-17.)
glm::vec3 Hazed(const Environment& environment, float dim, float close)
{
    return glm::mix(environment.fogColor * 2.1f + glm::vec3(0.04f, 0.05f, 0.06f), environment.fogColor / std::max(dim, 0.05f), close);
}
float ClosedIn(const Environment& environment)
{
    return 1.0f - glm::smoothstep(250.0f, 2500.0f, environment.fogEnd);
}
} // namespace

glm::vec3 SkyRenderer::Horizon(const Environment& environment) const
{
    const float dim = std::clamp(m_brightness, 0.0f, 2.0f);
    return Hazed(environment, dim, ClosedIn(environment)) * dim;
}

void SkyRenderer::Draw(bgfx::ViewId view, const Environment& environment, const glm::mat4& viewMatrix,
                       const glm::mat4& projection, bool behind)
{
    if (!IsValid())
    {
        return;
    }

    // Clip space back to a world direction, with the camera's position taken out of the view first.
    // Leaving it in makes the sky a thing at the origin that the player can walk towards.
    //
    // Built from the projection's across and up alone -- a point on the screen to a direction one unit in front of the
    // camera, then turned by the view -- rather than by inverting the whole projection: that inverse's last row nearly
    // cancels at the far plane (a ten-thousandth left of two terms near one), so each corner of the screen came out with
    // its own rounding error, the directions between them were bent by a pixel or two, and which way they were bent
    // changed as the camera moved -- the stars shook whenever the view slid or zoomed.
    glm::mat4 toView(0.0f);
    toView[0][0] = 1.0f / projection[0][0];
    toView[1][1] = 1.0f / projection[1][1];
    toView[3] = glm::vec4(projection[2][0] / projection[0][0], projection[2][1] / projection[1][1], -1.0f, 1.0f);
    const glm::mat4 rays = glm::mat4(glm::transpose(glm::mat3(viewMatrix))) * toView;
    bgfx::setUniform(m_uRays, glm::value_ptr(rays));

    const glm::vec3 towardsSun = glm::normalize(-(glm::length(environment.skySunDirection) > 1.0e-6f ? environment.skySunDirection : environment.sunDirection));
    // The sky is lit by the same numbers the surfaces are, so the two cannot drift apart: the zenith
    // is the ambient sky colour opened up, the horizon sits between that and the fog the distance
    // fades into, and below it is the ground's own bounce.
    // In a storm the whole sky is the haze: the zenith drawn towards the horizon's colour as the air thickens (w: how thick,
    // for the sun, the stars and the bodies behind it).
    // Where the fog closes in near -- a few hundred metres or less: a blizzard, a night's mist -- everything past it is the fog
    // itself, the sky over the horizon as well: drawn the very colour the land fades into (the sky is turned down as a whole by
    // dim, below, the fog is not), so nothing past it stands black against a sky glowing brighter behind it. Thick enough, the
    // sky overhead is lost in it too.
    const float dim = std::clamp(m_brightness, 0.0f, 2.0f);
    const float close = ClosedIn(environment);
    const glm::vec3 lost = environment.fogColor / std::max(dim, 0.05f);
    // (High over the weather, the weather is under the eye, not between it and the sky.)
    const float above = std::clamp(environment.skyAbove, 0.0f, 1.0f);
    const float haze = std::max(std::clamp(environment.skyHaze, 0.0f, 1.0f), close * close) * std::sqrt(above);
    const glm::vec3 open{environment.ambientSky.r * 1.9f, environment.ambientSky.g * 1.9f, environment.ambientSky.b * 2.1f};
    const glm::vec3 hazed = Hazed(environment, dim, close);
    // (High up, the air under the eye, not over it: the sky overhead going dark towards space, the horizon's glow staying.)
    const float thin = 1.0f - above;
    const glm::vec3 overhead = glm::mix(open, hazed * glm::mix(0.92f, 1.0f, close), haze) * glm::mix(1.0f, 0.05f, thin);
    const float zenith[4] = {overhead.r, overhead.g, overhead.b, haze};
    const float horizon[4] = {hazed.r, hazed.g, hazed.b, thin};
    // Below the horizon -- what shows past the land's far edge -- lost in the fog with everything else when the fog closes in, and in
    // a thick haze: left the ground's own dark, it stood as a blue band along the horizon in a blizzard (you, 2026-11-17).
    // (And high over a site, as its land fades away at its rim (Environment::fogFrom), what shows past it is what the land fades
    // into: left the ground's own colour, the land stood as a square with a pale plain round it to the horizon -- you, 2026-11-17: you
    // can see the edge of the world.)
    const glm::vec3 below = glm::mix(glm::mix(environment.ambientGround * 1.2f, lost, std::max(close, std::clamp(environment.skyHaze, 0.0f, 1.0f)) * std::sqrt(above)), lost,
                                     std::clamp(environment.fogFromAmount, 0.0f, 1.0f));
    const float ground[4] = {below.r, below.g, below.b, std::clamp(environment.fogFromAmount, 0.0f, 1.0f)};
    // The glow round it as tight as the star is small on the sky: a big red sun a broad soft one, a small white one a pinpoint.
    const float discRatio = 0.0047f / std::max(environment.sunDisc, 0.0005f);
    const float sun[4] = {towardsSun.x, towardsSun.y, towardsSun.z, std::clamp(220.0f * discRatio * discRatio, 25.0f, 3000.0f)};
    const float sunColor[4] = {environment.sunColor.r, environment.sunColor.g, environment.sunColor.b,
                               0.55f * std::clamp(environment.skySun, 0.0f, 1.0f)};
    // Turned down as a whole. The gradient and the sun glow are the same shape; this is the lamp
    // behind them, and a horror game wants a sky that is present rather than cheerful.
    const float zenithDim[4] = {zenith[0] * dim, zenith[1] * dim, zenith[2] * dim, 0.0f};
    const float horizonDim[4] = {horizon[0] * dim, horizon[1] * dim, horizon[2] * dim, horizon[3]};
    const float groundDim[4] = {ground[0] * dim, ground[1] * dim, ground[2] * dim, ground[3]};
    bgfx::setUniform(m_uZenith, zenithDim);
    bgfx::setUniform(m_uHorizon, horizonDim);
    bgfx::setUniform(m_uGround, groundDim);
    bgfx::setUniform(m_uSun, sun);
    bgfx::setUniform(m_uSun2, glm::value_ptr(environment.secondSun));
    bgfx::setUniform(m_uSun2Color, glm::value_ptr(environment.secondSunColor));
    bgfx::setUniform(m_uSunColor, sunColor);
    const float grade[4] = {environment.exposure, environment.contrast, std::max(environment.horizonDip, 0.0f),
                            m_linear && view < Renderer::kViewOffscreenFirst ? 1.0f : 0.0f};
    bgfx::setUniform(m_uGrade, grade);
    // Space: the stars and a planet, turned down with the rest.
    const glm::vec3 towardsPlanet = glm::normalize(environment.planetDirection);
    const PlanetLook& look = environment.planet;
    const float space[4] = {std::max(environment.stars, thin), environment.planetRadius, look.air, dim};
    const float planet[4] = {towardsPlanet.x, towardsPlanet.y, towardsPlanet.z, std::clamp(environment.planetAirWarm, 0.0f, 1.0f)};
    const float a[4] = {look.groundA.r, look.groundA.g, look.groundA.b, look.oceanAmount};
    const float b[4] = {look.groundB.r, look.groundB.g, look.groundB.b, look.ice};
    const float c[4] = {look.ocean.r, look.ocean.g, look.ocean.b, look.clouds};
    const float d[4] = {look.cloudColor.r, look.cloudColor.g, look.cloudColor.b, look.gas ? 1.0f : -std::clamp(look.storms, 0.0f, 1.0f)};
    const float e[4] = {look.airColor.r, look.airColor.g, look.airColor.b, look.seed};
    bgfx::setUniform(m_uSpace, space);
    bgfx::setUniform(m_uPlanet, planet);
    bgfx::setUniform(m_uPlanetA, a);
    bgfx::setUniform(m_uPlanetB, b);
    bgfx::setUniform(m_uPlanetC, c);
    bgfx::setUniform(m_uPlanetD, d);
    bgfx::setUniform(m_uPlanetE, e);
    bgfx::setUniform(m_uBodies, environment.skyBodies, Environment::kSkyBodies * 2);
    // The planet's rings (inside and outside, in its radii) and how big the sun's disc is (radians, its edge from its middle).
    const float rings[4] = {look.rings.x, look.rings.y, std::max(environment.sunDisc, 0.0005f), environment.nebulaSeed};
    const float ringColor[4] = {look.ringColor.r, look.ringColor.g, look.ringColor.b, 0.0f};
    bgfx::setUniform(m_uRings, rings);
    bgfx::setUniform(m_uRingColor, ringColor);
    bgfx::setUniform(m_uOwnRings, glm::value_ptr(environment.ownRings));
    bgfx::setUniform(m_uUp, glm::value_ptr(glm::vec4(glm::normalize(environment.skyUp), 0.0f)));
    const float air[4] = {environment.skyAirColor.r, environment.skyAirColor.g, environment.skyAirColor.b, std::clamp(environment.skyAir, 0.0f, 1.0f) * (1.0f - 0.75f * thin)};
    bgfx::setUniform(m_uAir, air);
    // The clouds: how much they cover and how heavy, the clock they drift by and the lightning in them; the wind they drift
    // on (high up, faster than the ground's); and the bolt.
    const float clouds[4] = {std::clamp(environment.cloudCover, 0.0f, 1.0f), std::clamp(environment.cloudDark, 0.0f, 1.0f), environment.windClock,
                             std::max(environment.lightning, 0.0f)};
    bgfx::setUniform(m_uClouds, clouds);
    bgfx::setUniform(m_uBolt, glm::value_ptr(environment.bolt));
    // The nebula over the stars: its colour, how much, and (in the rings' spare place) its seed.
    const float nebula[4] = {environment.nebulaColor.r, environment.nebulaColor.g, environment.nebulaColor.b, std::max(environment.nebula, 0.0f)};
    bgfx::setUniform(m_uNebula, nebula);
    // Which way the stars lie (Environment::starTurn).
    const glm::mat4 starTurn(environment.starTurn);
    bgfx::setUniform(m_uStarTurn, glm::value_ptr(starTurn));
    // The fog the ground fades into, as the meshes draw it (not turned down as the sky is): a storm's rain haze is this.
    // (w: nothing but it behind everything -- under water, or from a room on the sea's floor: Environment::fogBehind.)
    const float fog[4] = {environment.fogColor.r, environment.fogColor.g, environment.fogColor.b, environment.fogBehind ? 1.0f : 0.0f};
    bgfx::setUniform(m_uFog, fog);
    // The torch (the first light, when it is a cone), from the eye, for its beam in the hazy air (as SceneRenderer packs it).
    {
        float torch[16] = {};
        const PunctualLight& light = environment.lights[0];
        if (light.intensity > 0.0f && light.range > 0.0f && light.outerAngle < 89.0f && environment.airHaze > 0.001f)
        {
            const glm::vec3 eye = glm::vec3(glm::inverse(viewMatrix)[3]);
            const glm::vec3 from = light.position - eye;
            const glm::vec3 aim = glm::length(light.direction) > 1e-4f ? glm::normalize(light.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
            const float inner = std::cos(glm::radians(std::clamp(light.innerAngle, 0.0f, 180.0f)));
            const float outer = std::cos(glm::radians(std::clamp(std::max(light.outerAngle, light.innerAngle + 0.5f), 0.0f, 180.0f)));
            const float values[16] = {from.x, from.y, from.z, light.range,
                                      light.color.r * light.intensity, light.color.g * light.intensity, light.color.b * light.intensity,
                                      std::clamp(environment.airHaze, 0.0f, 1.5f),
                                      aim.x, aim.y, aim.z, inner,
                                      outer, 1.0f, environment.eyeInMedium, environment.waterReach};
            std::copy(values, values + 16, torch);
        }
        bgfx::setUniform(m_uTorch, torch, 4);
    }

    bgfx::setVertexBuffer(0, m_triangle);
    // Behind a picture already drawn: at the far end of its depth, and only where it is still clear -- so the sky's stars and
    // glow are worked out for what shows of it, not for the whole picture and then covered. Otherwise drawn first with no
    // depth at all, and everything else covers it.
    const float depth[4] = {behind && Depth::Reversed() ? 0.0f : 1.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uDepth, depth);
    const uint64_t test = !behind ? 0 : Depth::Reversed() ? BGFX_STATE_DEPTH_TEST_GEQUAL : BGFX_STATE_DEPTH_TEST_LEQUAL;
    bgfx::setState(BGFX_STATE_WRITE_RGB | test);
    bgfx::submit(view, m_program);
}

} // namespace pred
