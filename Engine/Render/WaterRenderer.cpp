#include "Engine/Render/WaterRenderer.h"

#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"
#include "Engine/Render/SkyRenderer.h"
#include "Engine/Scene/Scene.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
bool WaterRenderer::Init(ShaderLibrary& shaders)
{
    m_program = shaders.LoadProgram("vs_water", "fs_water");
    m_uEye = bgfx::createUniform("u_waterEye", bgfx::UniformType::Vec4);
    m_uSky = bgfx::createUniform("u_waterSky", bgfx::UniformType::Vec4);
    m_uHorizon = bgfx::createUniform("u_waterHorizon", bgfx::UniformType::Vec4);
    m_uSun = bgfx::createUniform("u_waterSun", bgfx::UniformType::Vec4);
    m_uSunColor = bgfx::createUniform("u_waterSunColor", bgfx::UniformType::Vec4);
    m_uSecondSun = bgfx::createUniform("u_waterSecondSun", bgfx::UniformType::Vec4);
    m_uSecondShare = bgfx::createUniform("u_waterSecondShare", bgfx::UniformType::Vec4);
    m_uAmbient = bgfx::createUniform("u_waterAmbient", bgfx::UniformType::Vec4);
    m_uFog = bgfx::createUniform("u_waterFog", bgfx::UniformType::Vec4);
    m_uFogParams = bgfx::createUniform("u_waterFogParams", bgfx::UniformType::Vec4);
    m_uRim = bgfx::createUniform("u_waterRim", bgfx::UniformType::Vec4);
    m_uHaze = bgfx::createUniform("u_waterHaze", bgfx::UniformType::Vec4);
    m_uFarHaze = bgfx::createUniform("u_waterFarHaze", bgfx::UniformType::Vec4);
    m_uTint = bgfx::createUniform("u_waterTint", bgfx::UniformType::Vec4);
    m_uTorchAt = bgfx::createUniform("u_waterTorchAt", bgfx::UniformType::Vec4);
    m_uTorchAim = bgfx::createUniform("u_waterTorchAim", bgfx::UniformType::Vec4);
    m_uTorchLight = bgfx::createUniform("u_waterTorchLight", bgfx::UniformType::Vec4);
    m_uKind = bgfx::createUniform("u_waterKind", bgfx::UniformType::Vec4);
    m_uLift = bgfx::createUniform("u_waterLift", bgfx::UniformType::Vec4);
    m_uWaves = bgfx::createUniform("u_waves", bgfx::UniformType::Vec4, Waves::kMost);
    m_uWaveParams = bgfx::createUniform("u_waveParams", bgfx::UniformType::Vec4);
    m_uRipples = bgfx::createUniform("u_waterRipples", bgfx::UniformType::Vec4, kMostRipples);
    m_uPosts = bgfx::createUniform("u_waterPosts", bgfx::UniformType::Vec4, kMostPosts);
    m_uLamps = bgfx::createUniform("u_waterLamps", bgfx::UniformType::Vec4, kMostLamps * 2);
    m_uPass = bgfx::createUniform("u_waterPass", bgfx::UniformType::Vec4);
    m_uViewOrigin = bgfx::createUniform("u_viewOrigin", bgfx::UniformType::Vec4);
    m_sStorm = bgfx::createUniform("s_waterStorm", bgfx::UniformType::Sampler);
    m_uStorm = bgfx::createUniform("u_waterStorm", bgfx::UniformType::Vec4);
    m_sLast = bgfx::createUniform("s_waterLast", bgfx::UniformType::Sampler);
    m_uWasClip = bgfx::createUniform("u_wasClip", bgfx::UniformType::Mat4);
    m_uWasEye = bgfx::createUniform("u_wasEye", bgfx::UniformType::Vec4);
    m_uWasDepth = bgfx::createUniform("u_wasDepth", bgfx::UniformType::Vec4);
    return bgfx::isValid(m_program);
}

void WaterRenderer::Shutdown()
{
    for (bgfx::UniformHandle* handle : {&m_uEye, &m_uSky, &m_uHorizon, &m_uSun, &m_uSunColor, &m_uSecondSun, &m_uSecondShare, &m_uAmbient, &m_uFog, &m_uFogParams, &m_uRim, &m_uHaze, &m_uFarHaze, &m_uTint, &m_uTorchAt, &m_uTorchAim, &m_uTorchLight, &m_uKind, &m_uLift, &m_uWaves, &m_uWaveParams, &m_uRipples, &m_uPosts, &m_uLamps, &m_uPass, &m_uViewOrigin, &m_sStorm, &m_uStorm, &m_sLast, &m_uWasClip, &m_uWasEye, &m_uWasDepth})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    // The program belongs to the shader library
    m_program = BGFX_INVALID_HANDLE;
}

void WaterRenderer::Draw(bgfx::ViewId view, uint64_t depthTest, const Mesh& mesh, const Environment& environment, const glm::vec3& eye,
                         const Look& look)
{
    if (!bgfx::isValid(m_program) || !mesh.IsValid() || (!mesh.IsDynamic() && !bgfx::isValid(mesh.vertexBuffer)))
    {
        return;
    }
    const glm::vec4 from(view == Renderer::kViewTranslucent ? eye : glm::vec3(0.0f), 0.0f);
    bgfx::setUniform(m_uViewOrigin, glm::value_ptr(from));
    const float haze = std::clamp(environment.skyHaze, 0.0f, 1.0f);
    const glm::vec3 open = SkyRenderer::Overhead(environment);
    const glm::vec3 hazed = environment.fogColor * 2.6f + glm::vec3(0.06f, 0.07f, 0.08f);
    const float roof = look.roofed ? 0.02f : 1.0f;
    const glm::vec3 zenith = glm::mix(open, hazed * 0.92f, haze) * look.skyBrightness * roof;
    const float overcast = look.below || look.roofed ? 0.0f : std::clamp(look.overcastShare, 0.0f, 1.0f);
    const glm::vec3 horizon = glm::mix(hazed * look.skyBrightness, look.overcast, overcast) * roof;
    const glm::vec3 towardsSun = glm::normalize(-environment.sunDirection);
    // How much of the sun reaches the water
    const float sunReach = std::clamp(environment.sunIntensity, 0.0f, 2.0f) * glm::smoothstep(-0.02f, 0.08f, towardsSun.y) *
                           (1.0f - 0.8f * environment.deckCover * std::clamp(environment.cloudDark + 0.4f, 0.0f, 1.0f)) * (look.roofed ? 0.0f : 1.0f);
    const float eyeAt[4] = {eye.x, eye.y, eye.z, look.seconds};
    const float sky[4] = {zenith.r, zenith.g, zenith.b, std::clamp(look.rain, 0.0f, 1.0f)};
    const float horizonUniform[4] = {horizon.r, horizon.g, horizon.b, std::max(look.wind, 0.0f)};
    const float sun[4] = {towardsSun.x, towardsSun.y, towardsSun.z, sunReach};
    const float sunColor[4] = {environment.sunColor.r, environment.sunColor.g, environment.sunColor.b, look.linear ? 1.0f : 0.0f};
    const glm::vec3 ambient = (environment.ambientSky * 0.8f + environment.ambientGround * 0.2f) * (look.roofed ? 0.05f : 1.0f);
    const float ambientUniform[4] = {ambient.r, ambient.g, ambient.b, environment.exposure};
    const float indoorAir = look.roofed ? (1.0f - std::clamp(environment.eyeOutdoors, 0.0f, 1.0f)) * (1.0f - std::clamp(environment.eyeInMedium, 0.0f, 1.0f)) : 0.0f;
    // In thick weather the sky down there is the fog itself, as it is on the land
    const glm::vec3 fogColor = (glm::mix(environment.fogColor, look.overcast, overcast * (1.0f - SkyRenderer::ClosedIn(environment))) + glm::vec3(0.75f, 0.8f, 1.0f) * (0.12f * std::max(environment.lightning, 0.0f))) * glm::mix(1.0f, 0.06f, indoorAir); // Not with the eye under water
    const float fog[4] = {fogColor.r, fogColor.g, fogColor.b, environment.eyeOutdoors};
    const int ripples = std::min(static_cast<int>(look.ripples.size()), kMostRipples);
    const float fogParams[4] = {environment.fogStart, environment.fogEnd, look.roofed ? 0.0f : std::max(environment.lightning, 0.0f), static_cast<float>(ripples)};
    const float tint[4] = {look.tint.r, look.tint.g, look.tint.b, look.clarity};
    bgfx::setUniform(m_uEye, eyeAt);
    bgfx::setUniform(m_uSky, sky);
    bgfx::setUniform(m_uHorizon, horizonUniform);
    bgfx::setUniform(m_uSun, sun);
    bgfx::setUniform(m_uSunColor, sunColor);
    const float second[4] = {environment.secondSun.x, environment.secondSun.y, environment.secondSun.z, environment.secondSun.w > 0.0f ? 1.0f : 0.0f};
    const float share[4] = {environment.secondSunShare.r * second[3], environment.secondSunShare.g * second[3], environment.secondSunShare.b * second[3], 0.0f};
    bgfx::setUniform(m_uSecondSun, second);
    bgfx::setUniform(m_uSecondShare, share);
    bgfx::setUniform(m_uAmbient, ambientUniform);
    bgfx::setUniform(m_uFog, fog);
    bgfx::setUniform(m_uFogParams, fogParams);
    const float rim[4] = {environment.fogFrom.x, environment.fogFrom.z, std::clamp(environment.fogFromAmount, 0.0f, 1.0f), std::max(environment.fogFromReach, 1.0f)};
    bgfx::setUniform(m_uRim, rim);
    const float hazeHeight[4] = {environment.fogHeight > 1.0f ? 1.0f / environment.fogHeight : 0.0f, environment.farColor.r, environment.farColor.g, environment.farColor.b};
    const glm::vec4 farHaze(glm::mix(glm::vec3(environment.farHaze), look.overcast, overcast), environment.farHaze.w);
    bgfx::setUniform(m_uFarHaze, glm::value_ptr(farHaze));
    bgfx::setUniform(m_uHaze, hazeHeight);
    bgfx::setUniform(m_uTint, tint);
    const float kind[4] = {static_cast<float>(look.kind), look.below ? 1.0f : 0.0f, look.fineReach, look.roofed ? 1.0f : 0.0f};
    bgfx::setUniform(m_uKind, kind);
    const float lift[4] = {look.lift, environment.waterReach, std::clamp(environment.airHaze, 0.0f, 1.5f), environment.eyeInMedium};
    bgfx::setUniform(m_uLift, lift);
    // The waves (vs_water), only on water
    const int waves = look.kind == 0 ? std::clamp(look.waves.count, 0, Waves::kMost) : 0;
    bgfx::setUniform(m_uWaves, look.waves.waves.data(), static_cast<uint16_t>(Waves::kMost));
    const float waveParams[4] = {static_cast<float>(waves), look.waves.steepness, look.fineMiddle.x, look.fineMiddle.y};
    bgfx::setUniform(m_uWaveParams, waveParams);
    {
        // From the lights that move
        const PunctualLight& first = environment.lights[0];
        const bool torchFirst = first.intensity > 0.0f && first.range > 0.0f && first.outerAngle < 89.0f;
        std::vector<std::pair<float, const PunctualLight*>> near;
        const auto consider = [&](const PunctualLight& lamp)
        {
            if (lamp.intensity <= 0.0f || lamp.range <= 0.0f)
            {
                return;
            }
            const float away = glm::length(lamp.position - eye);
            if (away < lamp.range * 4.0f)
            {
                near.emplace_back(lamp.intensity / std::max(away * away, 1.0f), &lamp);
            }
        };
        for (size_t i = torchFirst ? 1 : 0; i < kMaxPunctualLights; ++i)
        {
            consider(environment.lights[i]);
        }
        for (const PunctualLight& lamp : environment.sceneLights)
        {
            consider(lamp);
        }
        const size_t kept = std::min(near.size(), static_cast<size_t>(kMostLamps));
        std::partial_sort(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(kept), near.end(),
                          [](const auto& a, const auto& b) { return a.first > b.first; });
        glm::vec4 lamps[kMostLamps * 2] = {};
        for (size_t count = 0; count < kept; ++count)
        {
            const PunctualLight& lamp = *near[count].second;
            lamps[count * 2] = glm::vec4(lamp.position, lamp.range);
            lamps[count * 2 + 1] = glm::vec4(lamp.color * lamp.intensity, std::max(lamp.sourceRadius, 0.05f));
        }
        bgfx::setUniform(m_uLamps, lamps, static_cast<uint16_t>(kMostLamps * 2));
    }
    {
        glm::vec4 rings[kMostRipples] = {};
        std::copy(look.ripples.begin(), look.ripples.begin() + ripples, rings);
        bgfx::setUniform(m_uRipples, rings, static_cast<uint16_t>(kMostRipples));
        float posts[kMostPosts * 4] = {};
        for (size_t k = 0; k < look.posts.size() && k < static_cast<size_t>(kMostPosts); ++k)
        {
            posts[k * 4 + 0] = look.posts[k].x;
            posts[k * 4 + 1] = look.posts[k].y;
            posts[k * 4 + 2] = look.posts[k].z;
            posts[k * 4 + 3] = 1.0f;
        }
        bgfx::setUniform(m_uPosts, posts, static_cast<uint16_t>(kMostPosts));
    }
    // The torch, when it is one, as SceneRenderer packs it
    {
        float at[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float aim[4] = {0.0f, -1.0f, 0.0f, 1.0f};
        float light[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        const PunctualLight& torch = environment.lights[0];
        if (torch.intensity > 0.0f && torch.range > 0.0f && torch.outerAngle < 89.0f)
        {
            const glm::vec3 way = glm::length(torch.direction) > 1.0e-4f ? glm::normalize(torch.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
            at[0] = torch.position.x;
            at[1] = torch.position.y;
            at[2] = torch.position.z;
            at[3] = torch.range;
            aim[0] = way.x;
            aim[1] = way.y;
            aim[2] = way.z;
            aim[3] = std::cos(glm::radians(std::clamp(std::max(torch.outerAngle, torch.innerAngle + 0.5f), 0.0f, 180.0f)));
            light[0] = torch.color.r * torch.intensity;
            light[1] = torch.color.g * torch.intensity;
            light[2] = torch.color.b * torch.intensity;
            light[3] = std::cos(glm::radians(std::clamp(torch.innerAngle, 0.0f, 180.0f)));
        }
        bgfx::setUniform(m_uTorchAt, at);
        bgfx::setUniform(m_uTorchAim, aim);
        bgfx::setUniform(m_uTorchLight, light);
    }
    const bool stormy = bgfx::isValid(look.storm);
    const float storm[4] = {look.pixel.x, look.pixel.y, stormy ? 1.0f : 0.0f, 0.0f};
    bgfx::setUniform(m_uStorm, storm);
    if (stormy)
    {
        bgfx::setTexture(0, m_sStorm, look.storm);
    }
    const bool gives = bgfx::isValid(look.last) && !look.below;
    const glm::vec4 lastEye{glm::vec3(look.lastEye), gives ? 1.0f : 0.0f};
    bgfx::setUniform(m_uWasEye, glm::value_ptr(lastEye));
    if (gives)
    {
        bgfx::setTexture(1, m_sLast, look.last, BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
        bgfx::setUniform(m_uWasClip, glm::value_ptr(look.lastClip));
        bgfx::setUniform(m_uWasDepth, glm::value_ptr(look.lastDepth));
    }
    // The open water's waves, seen from over them, and acid, which is not seen through
    const bool nearestOnly = (waves > 0 || look.kind == 2) && !look.below;
    const auto shape = [&mesh]
    {
        if (mesh.IsDynamic())
        {
            bgfx::setVertexBuffer(0, mesh.dynamicVertexBuffer);
        }
        else
        {
            bgfx::setVertexBuffer(0, mesh.vertexBuffer);
        }
    };
    if (nearestOnly)
    {
        const float depthOnly[4] = {1.0f, 0.0f, 0.0f, 0.0f};
        bgfx::setUniform(m_uPass, depthOnly);
        shape();
        bgfx::setIndexBuffer(mesh.indexBuffer, 0, mesh.indexCount);
        bgfx::setState(BGFX_STATE_WRITE_Z | depthTest | BGFX_STATE_MSAA);
        bgfx::submit(view, m_program, 0, BGFX_DISCARD_STATE | BGFX_DISCARD_TRANSFORM | BGFX_DISCARD_INDEX_BUFFER | BGFX_DISCARD_VERTEX_STREAMS);
    }
    const float colourPass[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(m_uPass, colourPass);
    const uint64_t asNear = depthTest == BGFX_STATE_DEPTH_TEST_GREATER ? BGFX_STATE_DEPTH_TEST_GEQUAL : BGFX_STATE_DEPTH_TEST_LEQUAL;
    shape();
    bgfx::setIndexBuffer(mesh.indexBuffer, 0, mesh.indexCount);
    bgfx::setState(BGFX_STATE_WRITE_RGB | (nearestOnly ? asNear : depthTest) | BGFX_STATE_BLEND_ALPHA | BGFX_STATE_MSAA);
    bgfx::submit(view, m_program);
}

} // namespace pred
