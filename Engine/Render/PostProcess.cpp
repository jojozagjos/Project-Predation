#include "Engine/Render/PostProcess.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/DepthConvention.h"
#include "Engine/Render/Renderer.h"
#include "Engine/Render/ShaderLibrary.h"

#include <glm/gtc/matrix_access.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <cmath>

namespace pred
{
namespace
{
uint64_t MsaaTextureFlag(int msaa)
{
    switch (msaa)
    {
    case 2:
        return BGFX_TEXTURE_RT_MSAA_X2;
    case 4:
        return BGFX_TEXTURE_RT_MSAA_X4;
    case 8:
        return BGFX_TEXTURE_RT_MSAA_X8;
    case 16:
        return BGFX_TEXTURE_RT_MSAA_X16;
    default:
        return BGFX_TEXTURE_RT;
    }
}

// The numbers AirNoise (cloud_deck.sh) is made from, one to a texel
bgfx::TextureHandle MakeAirNoise()
{
    constexpr int kPeriod = 64;
    const bgfx::Memory* numbers = bgfx::alloc(kPeriod * kPeriod * kPeriod);
    const auto fract = [](float x) { return x - std::floor(x); };
    for (int z = 0; z < kPeriod; ++z)
    {
        for (int y = 0; y < kPeriod; ++y)
        {
            for (int x = 0; x < kPeriod; ++x)
            {
                glm::vec3 p{fract(static_cast<float>(x) * 0.1031f), fract(static_cast<float>(y) * 0.1031f), fract(static_cast<float>(z) * 0.1031f)};
                p += glm::vec3(glm::dot(p, glm::vec3(p.z, p.y, p.x) + 31.32f));
                numbers->data[(z * kPeriod + y) * kPeriod + x] = static_cast<uint8_t>(fract((p.x + p.y) * p.z) * 255.0f + 0.5f);
            }
        }
    }
    return bgfx::createTexture3D(kPeriod, kPeriod, kPeriod, false, bgfx::TextureFormat::R8, BGFX_TEXTURE_NONE, numbers);
}

} // namespace

bool PostProcess::Init(ShaderLibrary& shaders)
{
    m_bright = shaders.LoadProgram("vs_post", "fs_post_bright");
    m_down = shaders.LoadProgram("vs_post", "fs_post_down");
    m_up = shaders.LoadProgram("vs_post", "fs_post_up");
    m_final = shaders.LoadProgram("vs_post", "fs_post_final");
    if (!bgfx::isValid(m_bright) || !bgfx::isValid(m_down) || !bgfx::isValid(m_up) || !bgfx::isValid(m_final))
    {
        PRED_LOG_WARN(Render, "PostProcess: its shaders are missing; the scene goes straight to the screen");
        return false;
    }
    if ((bgfx::getCaps()->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) == 0)
    {
        PRED_LOG_WARN(Render, "PostProcess: this device cannot render to half floats; the scene goes straight to the screen");
        return false;
    }
    m_layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    static const float kCorners[] = {-1.0f, -1.0f, 0.0f, 3.0f, -1.0f, 0.0f, -1.0f, 3.0f, 0.0f};
    m_triangle = bgfx::createVertexBuffer(bgfx::makeRef(kCorners, sizeof(kCorners)), m_layout);
    m_sScene = bgfx::createUniform("s_scene", bgfx::UniformType::Sampler);
    m_sBloom = bgfx::createUniform("s_bloom", bgfx::UniformType::Sampler);
    m_uTexel = bgfx::createUniform("u_postTexel", bgfx::UniformType::Vec4);
    m_uFire = bgfx::createUniform("u_postFire", bgfx::UniformType::Vec4);
    m_uVisor = bgfx::createUniform("u_postVisor", bgfx::UniformType::Vec4);
    m_uVisorMove = bgfx::createUniform("u_postVisorMove", bgfx::UniformType::Vec4);
    m_uTone = bgfx::createUniform("u_postTone", bgfx::UniformType::Vec4);
    m_uLens = bgfx::createUniform("u_postLens", bgfx::UniformType::Vec4);
    m_uMood = bgfx::createUniform("u_postMood", bgfx::UniformType::Vec4);
    m_uFlip = bgfx::createUniform("u_postFlip", bgfx::UniformType::Vec4);
    for (size_t i = 0; i < m_bloom.size(); ++i)
    {
        m_bloom[i] = BGFX_INVALID_HANDLE;
        m_bloomColor[i] = BGFX_INVALID_HANDLE;
    }

    // The eye: its own small targets, the same whatever the screen
    for (size_t i = 0; i < m_adapt.size(); ++i)
    {
        m_adapt[i] = BGFX_INVALID_HANDLE;
        m_adaptColor[i] = BGFX_INVALID_HANDLE;
    }
    m_lumProgram = shaders.LoadProgram("vs_post", "fs_post_lum");
    m_avgProgram = shaders.LoadProgram("vs_post", "fs_post_avg");
    m_adaptProgram = shaders.LoadProgram("vs_post", "fs_post_adapt");
    m_sAdapt = bgfx::createUniform("s_adapt", bgfx::UniformType::Sampler);
    m_uAdapt = bgfx::createUniform("u_postAdapt", bgfx::UniformType::Vec4);
    m_uAdaptRate = bgfx::createUniform("u_postAdaptRate", bgfx::UniformType::Vec4);
    m_aoProgram = shaders.LoadProgram("vs_post", "fs_post_ao");
    m_aoBlurProgram = shaders.LoadProgram("vs_post", "fs_post_aoblur");
    m_copyProgram = shaders.LoadProgram("vs_post", "fs_post_copy");
    m_composeProgram = shaders.LoadProgram("vs_post", "fs_post_compose");
    m_resolveProgram = shaders.LoadProgram("vs_post", "fs_post_resolve");
    m_uTaa = bgfx::createUniform("u_taa", bgfx::UniformType::Vec4);
    m_uTaaPast = bgfx::createUniform("u_taaPast", bgfx::UniformType::Mat4);
    m_uTaaCarried = bgfx::createUniform("u_taaCarried", bgfx::UniformType::Mat4);
    m_sAo = bgfx::createUniform("s_ao", bgfx::UniformType::Sampler);
    m_uAoProj = bgfx::createUniform("u_aoProj", bgfx::UniformType::Mat4);
    m_uAoInvProj = bgfx::createUniform("u_aoInvProj", bgfx::UniformType::Mat4);
    m_uAoParams = bgfx::createUniform("u_aoParams", bgfx::UniformType::Vec4);
    m_uAoFog = bgfx::createUniform("u_aoFog", bgfx::UniformType::Vec4);
    m_uSun = bgfx::createUniform("u_postSun", bgfx::UniformType::Vec4);
    m_sDepth = bgfx::createUniform("s_depth", bgfx::UniformType::Sampler);
    m_sAirNoise = bgfx::createUniform("s_airNoise", bgfx::UniformType::Sampler);
    m_airNoise = MakeAirNoise();
    m_stormProgram = shaders.LoadProgram("vs_post", "fs_post_storm");
    m_shaftProgram = shaders.LoadProgram("vs_post", "fs_post_shaft");
    m_beamProgram = shaders.LoadProgram("vs_post", "fs_post_beams");
    m_uBeams = bgfx::createUniform("u_beams", bgfx::UniformType::Vec4, kBeams * 5);
    m_uBeamHow = bgfx::createUniform("u_beamHow", bgfx::UniformType::Vec4);
    m_uBeamEye = bgfx::createUniform("u_beamEye", bgfx::UniformType::Vec4);
    m_stormUpProgram = shaders.LoadProgram("vs_post", "fs_post_stormup");
    m_stormSmoothProgram = shaders.LoadProgram("vs_post", "fs_post_stormsmooth");
    m_stormOnProgram = shaders.LoadProgram("vs_post", "fs_post_stormon");
    {
        constexpr std::array<const char*, 9> kNames{"u_stormAmounts", "u_stormWay", "u_stormMiddle", "u_stormAt", "u_stormBody", "u_stormThick", "u_stormLight", "u_stormSun", "u_stormHaze"};
        for (size_t i = 0; i < kNames.size(); ++i)
        {
            m_uStorm[i] = bgfx::createUniform(kNames[i], bgfx::UniformType::Vec4, i == 0 ? 16 : 1);
        }
    }
    m_sStorm = bgfx::createUniform("s_storm", bgfx::UniformType::Sampler);
    m_uStormOn = bgfx::createUniform("u_stormOn", bgfx::UniformType::Vec4);
    m_uAir = bgfx::createUniform("u_air", bgfx::UniformType::Vec4);
    m_uWaterline = bgfx::createUniform("u_waterline", bgfx::UniformType::Vec4);
    m_uWaterlineColour = bgfx::createUniform("u_waterlineColour", bgfx::UniformType::Vec4);
    m_uAirColour = bgfx::createUniform("u_airColour", bgfx::UniformType::Vec4);
    m_uAirAt = bgfx::createUniform("u_airAt", bgfx::UniformType::Vec4);
    m_uAirView = bgfx::createUniform("u_airView", bgfx::UniformType::Mat4);
    m_uCloud = bgfx::createUniform("u_cloud", bgfx::UniformType::Vec4);
    m_uCloudSun = bgfx::createUniform("u_cloudSun", bgfx::UniformType::Vec4);
    m_uCloudLight = bgfx::createUniform("u_cloudLight", bgfx::UniformType::Vec4);
    m_uCloudAmbient = bgfx::createUniform("u_cloudAmbient", bgfx::UniformType::Vec4);
    m_uCloudAt = bgfx::createUniform("u_cloudAt", bgfx::UniformType::Vec4);
    m_uCloudRing = bgfx::createUniform("u_cloudRing", bgfx::UniformType::Vec4);
    const bool floats = (bgfx::getCaps()->formats[bgfx::TextureFormat::R32F] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) != 0;
    if (floats && bgfx::isValid(m_lumProgram) && bgfx::isValid(m_avgProgram) && bgfx::isValid(m_adaptProgram))
    {
        const uint64_t point = BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
        m_lumColor = bgfx::createTexture2D(64, 64, false, 1, bgfx::TextureFormat::R32F, point);
        m_lum = bgfx::createFrameBuffer(1, &m_lumColor, true);
        m_avgColor = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R32F, point | BGFX_SAMPLER_POINT);
        m_avg = bgfx::createFrameBuffer(1, &m_avgColor, true);
        for (size_t i = 0; i < m_adapt.size(); ++i)
        {
            m_adaptColor[i] = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R32F, point | BGFX_SAMPLER_POINT);
            m_adapt[i] = bgfx::createFrameBuffer(1, &m_adaptColor[i], true);
        }
        if ((bgfx::getCaps()->supported & (BGFX_CAPS_TEXTURE_BLIT | BGFX_CAPS_TEXTURE_READ_BACK)) == (BGFX_CAPS_TEXTURE_BLIT | BGFX_CAPS_TEXTURE_READ_BACK))
        {
            m_readback = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R32F, BGFX_TEXTURE_BLIT_DST | BGFX_TEXTURE_READ_BACK);
        }
    }
    return true;
}

void PostProcess::DestroyTargets()
{
    if (bgfx::isValid(m_scene))
    {
        bgfx::destroy(m_scene);
    }
    m_scene = BGFX_INVALID_HANDLE;
    m_sceneColor = BGFX_INVALID_HANDLE;
    m_sceneDepth = BGFX_INVALID_HANDLE;
    for (bgfx::FrameBufferHandle* handle : {&m_ao, &m_aoBlur})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    m_aoColor = m_aoBlurColor = BGFX_INVALID_HANDLE;
    for (bgfx::FrameBufferHandle* handle : {&m_storm, &m_stormSmooth, &m_stormUp})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    m_stormColor = m_stormSmoothColor = m_stormUpColor = BGFX_INVALID_HANDLE;
    for (bgfx::FrameBufferHandle* handle : {&m_marks, &m_solid, &m_composed, &m_gathered[0], &m_gathered[1]})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    m_solidColor = m_composedColor = m_gatheredColor[0] = m_gatheredColor[1] = BGFX_INVALID_HANDLE;
    m_gatheredFresh = true;
    for (size_t i = 0; i < m_bloom.size(); ++i)
    {
        if (bgfx::isValid(m_bloom[i]))
        {
            bgfx::destroy(m_bloom[i]);
        }
        m_bloom[i] = BGFX_INVALID_HANDLE;
        m_bloomColor[i] = BGFX_INVALID_HANDLE;
    }
    m_width = 0;
    m_height = 0;
}

void PostProcess::Shutdown()
{
    DestroyTargets();
    const bgfx::FrameBufferHandle eye[] = {m_lum, m_avg, m_adapt[0], m_adapt[1]};
    for (const bgfx::FrameBufferHandle handle : eye)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle); // its texture with it
        }
    }
    m_lum = m_avg = m_adapt[0] = m_adapt[1] = BGFX_INVALID_HANDLE;
    m_lumColor = m_avgColor = m_adaptColor[0] = m_adaptColor[1] = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_readback))
    {
        bgfx::destroy(m_readback);
    }
    m_readback = BGFX_INVALID_HANDLE;
    const bgfx::UniformHandle eyeUniforms[] = {m_sAdapt, m_uAdapt, m_uAdaptRate, m_sAo, m_uAoProj, m_uAoInvProj, m_uAoParams,
                                               m_uAoFog, m_uSun, m_sDepth, m_uAir, m_uAirColour, m_uAirAt, m_uAirView,
                                               m_uCloud, m_uCloudSun, m_uCloudLight, m_uCloudAmbient, m_uCloudAt, m_uCloudRing, m_uWaterline, m_uWaterlineColour};
    for (const bgfx::UniformHandle handle : eyeUniforms)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
    }
    m_sAdapt = m_uAdapt = m_uAdaptRate = m_sAo = m_uAoProj = m_uAoInvProj = m_uAoParams = m_uAoFog = m_uSun = BGFX_INVALID_HANDLE;
    m_sDepth = m_uAir = m_uAirColour = m_uAirAt = m_uAirView = BGFX_INVALID_HANDLE;
    m_uCloud = m_uCloudSun = m_uCloudLight = m_uCloudAmbient = m_uCloudAt = m_uCloudRing = m_uWaterline = m_uWaterlineColour = BGFX_INVALID_HANDLE;
    m_lumProgram = m_avgProgram = m_adaptProgram = m_aoProgram = m_aoBlurProgram = BGFX_INVALID_HANDLE;
    const bgfx::UniformHandle uniforms[] = {m_sScene, m_sBloom, m_uTexel, m_uTone, m_uLens, m_uMood, m_uFlip};
    for (const bgfx::UniformHandle handle : uniforms)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
    }
    if (bgfx::isValid(m_airNoise))
    {
        bgfx::destroy(m_airNoise);
    }
    m_airNoise = BGFX_INVALID_HANDLE;
    for (bgfx::UniformHandle& handle : m_uStorm)
    {
        if (bgfx::isValid(handle))
        {
            bgfx::destroy(handle);
        }
        handle = BGFX_INVALID_HANDLE;
    }
    for (bgfx::UniformHandle* handle : {&m_uBeams, &m_uBeamHow, &m_uBeamEye})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    m_beamProgram = m_shaftProgram = m_stormProgram = m_stormUpProgram = m_stormSmoothProgram = m_stormOnProgram = BGFX_INVALID_HANDLE;
    m_copyProgram = m_composeProgram = m_resolveProgram = BGFX_INVALID_HANDLE;
    for (bgfx::UniformHandle* handle : {&m_uFire, &m_sAirNoise, &m_sStorm, &m_uStormOn, &m_uTaa, &m_uTaaPast, &m_uTaaCarried})
    {
        if (bgfx::isValid(*handle))
        {
            bgfx::destroy(*handle);
        }
        *handle = BGFX_INVALID_HANDLE;
    }
    m_sScene = m_sBloom = m_uTexel = m_uTone = m_uLens = m_uMood = m_uFlip = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(m_triangle))
    {
        bgfx::destroy(m_triangle);
    }
    m_triangle = BGFX_INVALID_HANDLE;
    // The programs belong to the shader library
    m_bright = m_down = m_up = m_final = BGFX_INVALID_HANDLE;
}

bool PostProcess::Active() const
{
    return m_settings.enabled && bgfx::isValid(m_final) && bgfx::isValid(m_scene);
}

bgfx::FrameBufferHandle PostProcess::Prepare(int width, int height, int msaa, int windowWidth, int windowHeight)
{
    m_windowWidth = windowWidth;
    m_windowHeight = windowHeight;
    if (!m_settings.enabled || !bgfx::isValid(m_final) || width <= 0 || height <= 0)
    {
        DestroyTargets();
        return BGFX_INVALID_HANDLE;
    }
    if (width == m_width && height == m_height && msaa == m_msaa && bgfx::isValid(m_scene))
    {
        return m_scene;
    }
    DestroyTargets();
    m_width = width;
    m_height = height;
    m_msaa = msaa;
    const auto w = static_cast<uint16_t>(width);
    const auto h = static_cast<uint16_t>(height);
    const uint64_t sampling = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
    m_sceneColor = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA16F, MsaaTextureFlag(msaa) | sampling);
    const bool readable = msaa <= 0 && bgfx::isValid(m_aoProgram) && bgfx::isValid(m_aoBlurProgram);
    const bgfx::TextureHandle depth =
        bgfx::createTexture2D(w, h, false, 1, Depth::Format(), readable ? BGFX_TEXTURE_RT | sampling | BGFX_SAMPLER_POINT : MsaaTextureFlag(msaa) | BGFX_TEXTURE_RT_WRITE_ONLY);
    if (readable)
    {
        m_sceneDepth = depth;
    }
    const bgfx::TextureHandle attachments[] = {m_sceneColor, depth};
    m_scene = bgfx::createFrameBuffer(2, attachments, true);
    if (readable)
    {
        m_marks = bgfx::createFrameBuffer(1, &m_sceneColor, false);
    }
    if (readable)
    {
        const bgfx::TextureFormat::Enum format =
            (bgfx::getCaps()->formats[bgfx::TextureFormat::R8] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) != 0 ? bgfx::TextureFormat::R8 : bgfx::TextureFormat::RGBA8;
        m_aoColor = bgfx::createTexture2D(static_cast<uint16_t>((width + 1) / 2), static_cast<uint16_t>((height + 1) / 2), false, 1, bgfx::TextureFormat::RG16F,
                                          BGFX_TEXTURE_RT | sampling | BGFX_SAMPLER_POINT);
        m_ao = bgfx::createFrameBuffer(1, &m_aoColor, true);
        m_aoBlurColor = bgfx::createTexture2D(w, h, false, 1, format, BGFX_TEXTURE_RT | sampling);
        m_aoBlur = bgfx::createFrameBuffer(1, &m_aoBlurColor, true);
        m_stormColor = bgfx::createTexture2D(static_cast<uint16_t>((width + 1) / 2), static_cast<uint16_t>((height + 1) / 2), false, 1, bgfx::TextureFormat::RGBA16F,
                                             BGFX_TEXTURE_RT | sampling | BGFX_SAMPLER_POINT);
        m_storm = bgfx::createFrameBuffer(1, &m_stormColor, true);
        m_stormSmoothColor = bgfx::createTexture2D(static_cast<uint16_t>((width + 1) / 2), static_cast<uint16_t>((height + 1) / 2), false, 1, bgfx::TextureFormat::RGBA16F,
                                                   BGFX_TEXTURE_RT | sampling | BGFX_SAMPLER_POINT);
        m_stormSmooth = bgfx::createFrameBuffer(1, &m_stormSmoothColor, true);
        m_stormUpColor = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_RT | sampling);
        m_stormUp = bgfx::createFrameBuffer(1, &m_stormUpColor, true);
        if (bgfx::isValid(m_copyProgram) && bgfx::isValid(m_composeProgram) && bgfx::isValid(m_resolveProgram))
        {
            m_solidColor = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_RT | sampling | BGFX_SAMPLER_POINT);
            m_solid = bgfx::createFrameBuffer(1, &m_solidColor, true);
            m_composedColor = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_RT | sampling);
            m_composed = bgfx::createFrameBuffer(1, &m_composedColor, true);
            for (size_t i = 0; i < m_gathered.size(); ++i)
            {
                m_gatheredColor[i] = bgfx::createTexture2D(w, h, false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_RT | sampling);
                m_gathered[i] = bgfx::createFrameBuffer(1, &m_gatheredColor[i], true);
            }
            m_gatheredFresh = true;
        }
    }
    int levelWidth = width;
    int levelHeight = height;
    for (int i = 0; i < kBloomLevels; ++i)
    {
        levelWidth = std::max(levelWidth / 2, 1);
        levelHeight = std::max(levelHeight / 2, 1);
        m_bloomWidth[static_cast<size_t>(i)] = levelWidth;
        m_bloomHeight[static_cast<size_t>(i)] = levelHeight;
        m_bloomColor[static_cast<size_t>(i)] =
            bgfx::createTexture2D(static_cast<uint16_t>(levelWidth), static_cast<uint16_t>(levelHeight), false, 1,
                                  bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_RT | sampling);
        m_bloom[static_cast<size_t>(i)] = bgfx::createFrameBuffer(1, &m_bloomColor[static_cast<size_t>(i)], true);
    }
    if (!bgfx::isValid(m_scene))
    {
        PRED_LOG_WARN(Render, "PostProcess: could not make a {}x{} target; the scene goes straight to the screen", width, height);
        DestroyTargets();
        return BGFX_INVALID_HANDLE;
    }
    PRED_LOG_INFO(Render, "PostProcess: {}x{} target, msaa {}, {} glow levels", width, height, msaa, kBloomLevels);
    return m_scene;
}

void PostProcess::FullScreen(bgfx::ViewId view, bgfx::ProgramHandle program, uint64_t state)
{
    bgfx::setVertexBuffer(0, m_triangle);
    bgfx::setState(state);
    bgfx::submit(view, program);
}

bgfx::TextureHandle PostProcess::DrawStorm(const Storm& storm)
{
    if (!storm.on)
    {
        return BGFX_INVALID_HANDLE;
    }
    const glm::vec4 values[] = {storm.way,
                                storm.middle,
                                glm::vec4(storm.eye, storm.from),
                                storm.body,
                                storm.thick,
                                glm::vec4(storm.light, storm.creases),
                                glm::vec4(glm::normalize(storm.toSun + glm::vec3(0.0f, 1.0e-4f, 0.0f)), storm.sun),
                                glm::vec4(storm.haze, std::max(storm.hazeEnd, 10.0f))};
    return DrawInAir(m_stormProgram, values, storm.amounts, storm.rolled);
}

bgfx::TextureHandle PostProcess::DrawDayShaft(const DayShaft& shaft)
{
    const glm::vec4 values[] = {glm::vec4(0.0f),
                                glm::vec4(shaft.hole, shaft.radius),
                                glm::vec4(shaft.eye, 0.0f),
                                glm::vec4(shaft.floor, shaft.top, shaft.sunShare, shaft.skyThick),
                                glm::vec4(0.0f),
                                glm::vec4(shaft.sun, 0.0f),
                                glm::vec4(glm::normalize(shaft.toSun + glm::vec3(0.0f, 1.0e-4f, 0.0f)), 0.0f),
                                glm::vec4(shaft.sky, shaft.day)};
    return DrawInAir(m_shaftProgram, values, {}, shaft.drift);
}

bool PostProcess::AirShows() const
{
    return Active() && bgfx::isValid(m_sceneDepth) && bgfx::isValid(m_storm) && bgfx::isValid(m_stormUp) && bgfx::isValid(m_stormUpProgram) &&
           bgfx::isValid(m_stormSmoothProgram) && bgfx::isValid(m_stormSmooth) && bgfx::isValid(m_stormOnProgram) && bgfx::isValid(m_beamProgram);
}

void PostProcess::DrawBeams()
{
    if (!m_air.beams.empty())
    {
        DrawInAir(m_beamProgram, {}, {}, 0.0f);
    }
}

bgfx::TextureHandle PostProcess::DrawInAir(bgfx::ProgramHandle program, const glm::vec4 (&values)[8], const std::array<glm::vec4, 16>& amounts, float rolled)
{
    if (!AirShows() || !bgfx::isValid(program))
    {
        return BGFX_INVALID_HANDLE;
    }
    m_stormDrawn = true;
    const Settings& s = m_settings;
    const float flip[4] = {bgfx::getCaps()->originBottomLeft ? 1.0f : 0.0f, 0.0f, 0.0f, rolled};
    const float texel[4] = {1.0f / static_cast<float>(m_width), 1.0f / static_cast<float>(m_height), static_cast<float>(m_width), static_cast<float>(m_height)};
    const float depth[4] = {0.0f, 0.0f, Depth::Clear(), bgfx::getCaps()->homogeneousDepth ? 1.0f : 0.0f};
    const glm::mat4 unturn = glm::transpose(glm::mat4(glm::mat3(s.view)));
    const glm::mat4 inverse = glm::inverse(s.projection);
    const uint64_t write = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
    const auto frame = [&]
    {
        bgfx::setUniform(m_uFlip, flip);
        bgfx::setUniform(m_uTexel, texel);
        bgfx::setUniform(m_uAoParams, depth);
        bgfx::setUniform(m_uAirView, glm::value_ptr(unturn));
        bgfx::setUniform(m_uAoInvProj, glm::value_ptr(inverse));
        bgfx::setTexture(4, m_sDepth, m_sceneDepth);
    };
    bgfx::setViewFrameBuffer(Renderer::kViewStorm, m_storm);
    bgfx::setViewRect(Renderer::kViewStorm, 0, 0, static_cast<uint16_t>((m_width + 1) / 2), static_cast<uint16_t>((m_height + 1) / 2));
    bgfx::setViewClear(Renderer::kViewStorm, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
    frame();
    bgfx::setUniform(m_uStorm[0], amounts.data(), 16);
    for (size_t i = 0; i < std::size(values); ++i)
    {
        bgfx::setUniform(m_uStorm[i + 1], glm::value_ptr(values[i]));
    }
    {
        std::array<glm::vec4, kBeams * 5> beams{};
        const size_t count = std::min(m_air.beams.size(), kBeams);
        for (size_t i = 0; i < count; ++i)
        {
            const Beam& beam = m_air.beams[i];
            beams[i * 5] = glm::vec4(beam.at, beam.range);
            beams[i * 5 + 1] = glm::vec4(beam.light, beam.cosInner);
            beams[i * 5 + 2] = glm::vec4(beam.way, beam.cosOuter);
            beams[i * 5 + 3] = glm::vec4(beam.low, beam.size);
            beams[i * 5 + 4] = glm::vec4(beam.high, 0.0f);
        }
        const glm::vec4 how{static_cast<float>(count), m_air.thick, m_air.drift, m_air.water};
        const glm::vec4 eye{m_air.eye, m_air.waterReach};
        bgfx::setUniform(m_uBeams, beams.data(), static_cast<uint16_t>(beams.size()));
        bgfx::setUniform(m_uBeamHow, glm::value_ptr(how));
        bgfx::setUniform(m_uBeamEye, glm::value_ptr(eye));
    }
    bgfx::setTexture(5, m_sAirNoise, m_airNoise);
    FullScreen(Renderer::kViewStorm, program, write);

    const auto after = [&](bgfx::ViewId id, bgfx::FrameBufferHandle into, int width, int height, bgfx::TextureHandle from, bgfx::ProgramHandle with)
    {
        bgfx::setViewFrameBuffer(id, into);
        bgfx::setViewRect(id, 0, 0, static_cast<uint16_t>(width), static_cast<uint16_t>(height));
        bgfx::setViewClear(id, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
        frame();
        bgfx::setTexture(0, m_sScene, from);
        FullScreen(id, with, write);
    };
    after(Renderer::kViewStormSmooth, m_stormSmooth, (m_width + 1) / 2, (m_height + 1) / 2, m_stormColor, m_stormSmoothProgram);
    after(Renderer::kViewStorm + 1, m_stormUp, m_width, m_height, m_stormSmoothColor, m_stormUpProgram);

    bgfx::setUniform(m_uFlip, flip);
    bgfx::setTexture(0, m_sScene, m_stormUpColor);
    FullScreen(Renderer::kViewTranslucent, m_stormOnProgram, BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_SRC_ALPHA));
    return m_stormUpColor;
}

bool PostProcess::Gathering() const
{
    return Active() && m_settings.temporal && bgfx::isValid(m_sceneDepth) && bgfx::isValid(m_solid) && bgfx::isValid(m_composed) && bgfx::isValid(m_gathered[0]) &&
           bgfx::isValid(m_gathered[1]);
}

PostProcess::Last PostProcess::LastPicture() const
{
    Last last;
    if (!Gathering() || m_gatheredFresh)
    {
        return last;
    }
    last.picture = m_gatheredColor[static_cast<size_t>(m_gatheredNow)];
    last.clip = m_wasProjection * m_wasView;
    last.eye = glm::vec4(m_wasEye, 1.0f);
    const float a = m_wasProjection[2][2];
    const float b = m_wasProjection[3][2];
    last.depth = bgfx::getCaps()->homogeneousDepth ? glm::vec4(b * 0.5f, (1.0f - a) * 0.5f, 0.0f, 0.0f) : glm::vec4(b, -a, 0.0f, 0.0f);
    last.depth.z = bgfx::getCaps()->originBottomLeft ? 1.0f : 0.0f;
    last.depth.w = static_cast<float>(m_frame % 8u) * 0.618034f;
    return last;
}

PostProcess::Last PostProcess::Carried(Last last) const
{
    const glm::dmat3 turned{m_settings.carry};
    last.clip = glm::mat4(glm::dmat4(last.clip) * glm::dmat4(turned));
    last.eye = glm::vec4(glm::vec3(glm::transpose(turned) * (glm::dvec3(last.eye) - glm::dvec3(m_settings.carry[3]))), last.eye.w);
    return last;
}

glm::vec2 PostProcess::NextJitter()
{
    if (!Gathering())
    {
        m_gatheredFresh = true;
        return glm::vec2(0.0f);
    }
    // Halton's, by twos and threes
    const auto part = [](uint32_t i, uint32_t base)
    {
        float f = 1.0f;
        float r = 0.0f;
        for (; i > 0; i /= base)
        {
            f /= static_cast<float>(base);
            r += f * static_cast<float>(i % base);
        }
        return r - 0.5f;
    };
    const uint32_t step = ++m_frame % 8u + 1u;
    return glm::vec2(part(step, 2), part(step, 3)) * 2.0f / glm::vec2(static_cast<float>(m_width), static_cast<float>(m_height));
}

void PostProcess::SetAir(bool stormy, bool occlusion)
{
    const Settings& s = m_settings;
    const float aoParams[4] = {occlusion ? std::clamp(s.ambientOcclusion, 0.0f, 1.0f) : 0.0f, std::max(s.occlusionRadius, 0.05f), Depth::Clear(),
                               bgfx::getCaps()->homogeneousDepth ? 1.0f : 0.0f};
    bgfx::setUniform(m_uAoParams, aoParams);
    if (occlusion)
    {
        bgfx::setTexture(3, m_sAo, m_aoBlurColor);
    }
    // Back from the picture to the world's directions
    const glm::mat4 unturn = glm::transpose(glm::mat4(glm::mat3(s.view)));
    const glm::mat4 inverse = glm::inverse(s.projection);
    bgfx::setUniform(m_uAirView, glm::value_ptr(unturn));
    bgfx::setUniform(m_uAoInvProj, glm::value_ptr(inverse));
    if (bgfx::isValid(m_sceneDepth))
    {
        bgfx::setTexture(4, m_sDepth, m_sceneDepth);
    }
    bgfx::setTexture(5, m_sAirNoise, m_airNoise);
    // What of the clouds the weather in front of them hides
    const float stormOn[4] = {stormy ? 1.0f : 0.0f, std::clamp(s.cloudRain, 0.0f, 1.0f), std::clamp(s.skyBanks, 0.0f, 1.0f), std::clamp(s.skyDust, 0.0f, 1.0f)};
    bgfx::setUniform(m_uStormOn, stormOn);
    if (stormy)
    {
        bgfx::setTexture(6, m_sStorm, m_stormUpColor);
    }
    // The air thick with weather, drawn through the depth
    const bool air = bgfx::isValid(m_sceneDepth) && s.air > 0.0f;
    const float airParams[4] = {air ? s.air : 0.0f, 40.0f, std::max(s.airOverGround, 0.0f), std::clamp(s.underwater, 0.0f, 1.0f)};
    bgfx::setUniform(m_uAir, airParams);
    const float fogFar[4] = {s.fogStart, s.fogEnd, 0.0f, 0.0f};
    bgfx::setUniform(m_uAoFog, fogFar);
    if (air)
    {
        const float colour[4] = {s.airColour.x, s.airColour.y, s.airColour.z, 0.0f};
        const float at[4] = {s.airAt.x, s.airAt.y, s.airAt.z, std::max(s.airFrom, 0.0f)};
        bgfx::setUniform(m_uAirColour, colour);
        bgfx::setUniform(m_uAirAt, at);
    }
    // The cloud deck, through the same depth
    const bool clouds = bgfx::isValid(m_sceneDepth) && s.cloudCover > 0.0f;
    const float cloud[4] = {s.cloudBase, std::max(s.cloudTop, s.cloudBase + 10.0f), clouds ? std::clamp(s.cloudCover, 0.0f, 1.0f) : 0.0f,
                            std::max(s.cloudDensity, 0.0f)};
    bgfx::setUniform(m_uCloud, cloud);
    if (clouds)
    {
        const glm::vec3 toSun = glm::length(s.cloudSun) > 1.0e-4f ? glm::normalize(s.cloudSun) : glm::vec3(0.0f, 1.0f, 0.0f);
        const float sunWay[4] = {toSun.x, toSun.y, toSun.z, s.cloudSunStrength};
        const float light[4] = {s.cloudSunColour.x, s.cloudSunColour.y, s.cloudSunColour.z, s.cloudDrift};
        const float ambient[4] = {s.cloudAmbient.x, s.cloudAmbient.y, s.cloudAmbient.z, s.cloudGround};
        const float at[4] = {s.cloudEye.x, s.cloudEye.y, s.cloudEye.z, std::max(s.cloudFlash, 0.0f)};
        const float middle[4] = {std::clamp(s.cloudAmount, 0.0f, 1.0f), std::clamp(s.cloudStorm, 0.0f, 1.0f), s.cloudBoltYaw, std::max(s.cloudWorldRadius, 0.0f)};
        bgfx::setUniform(m_uCloudSun, sunWay);
        bgfx::setUniform(m_uCloudLight, light);
        bgfx::setUniform(m_uCloudAmbient, ambient);
        bgfx::setUniform(m_uCloudAt, at);
        bgfx::setUniform(m_uCloudRing, middle);
    }
}

bgfx::TextureHandle PostProcess::Gather(const float (&flip)[4], bool stormy, bool occlusion)
{
    const Settings& s = m_settings;
    const uint64_t write = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
    const float texel[4] = {1.0f / static_cast<float>(m_width), 1.0f / static_cast<float>(m_height), static_cast<float>(m_width), static_cast<float>(m_height)};
    const auto into = [&](bgfx::ViewId view, bgfx::FrameBufferHandle target)
    {
        bgfx::setViewFrameBuffer(view, target);
        bgfx::setViewRect(view, 0, 0, static_cast<uint16_t>(m_width), static_cast<uint16_t>(m_height));
        bgfx::setViewClear(view, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
        bgfx::setUniform(m_uTexel, texel);
    };
    into(Renderer::kViewSolid, m_solid);
    bgfx::setTexture(0, m_sScene, m_sceneColor);
    FullScreen(Renderer::kViewSolid, m_copyProgram, write);

    into(Renderer::kViewResolve, m_composed);
    const float turning[4] = {flip[0], 0.0f, 0.0f, static_cast<float>(m_frame % 8u) * 0.618034f};
    bgfx::setUniform(m_uFlip, turning);
    SetAir(stormy, occlusion);
    const float adapt[4] = {std::max(s.adaptReference, 1.0e-4f), 0.0f, s.adaptDarker, s.adaptBrighter};
    bgfx::setUniform(m_uAdapt, adapt);
    bgfx::setTexture(0, m_sScene, m_sceneColor);
    bgfx::setTexture(1, m_sBloom, m_solidColor);
    FullScreen(Renderer::kViewResolve, m_composeProgram, write);

    // Nothing kept over a cut
    const glm::mat4 turned{glm::mat3(s.view)};
    const float turnedBy = glm::dot(glm::vec3(glm::row(turned, 2)), glm::vec3(glm::row(m_wasView, 2)));
    const bool cut = m_gatheredFresh || turnedBy < 0.8f || glm::distance(s.eye, m_wasEye) > 12.0f || std::abs(s.projection[1][1] / std::max(m_wasProjection[1][1], 1.0e-4f) - 1.0f) > 0.35f;
    const glm::dmat4 back = glm::inverse(glm::dmat4(s.projection) * glm::dmat4(turned));
    const glm::dmat4 was = glm::dmat4(m_wasProjection) * glm::dmat4(m_wasView);
    const glm::mat4 past{was * glm::translate(glm::dmat4(1.0), glm::dvec3(s.eye - m_wasEye)) * back};
    const glm::dvec3 cameFrom = glm::dvec3(s.carry * glm::dvec4(glm::dvec3(s.eye), 1.0)) - glm::dvec3(m_wasEye);
    const glm::mat4 carried{was * glm::translate(glm::dmat4(1.0), cameFrom) * glm::dmat4(glm::dmat3(s.carry)) * back};
    const auto depthAt = [&](float reach)
    {
        // Nearer than which there is nothing, for none
        const glm::vec4 clip = s.projection * glm::vec4(0.0f, 0.0f, -reach, 1.0f);
        const float ndc = clip.z / clip.w;
        const float depth = bgfx::getCaps()->homogeneousDepth ? ndc * 0.5f + 0.5f : ndc;
        return reach > 0.0f ? depth : Depth::Clear() < 0.5f ? 2.0f : -1.0f;
    };
    const int before = m_gatheredNow;
    m_gatheredNow = 1 - m_gatheredNow;
    into(Renderer::kViewResolve + 1, m_gathered[static_cast<size_t>(m_gatheredNow)]);
    const float taa[4] = {cut ? 1.0f : 0.09f, depthAt(s.heldNear), depthAt(s.carriedNear), 0.0f};
    const float depth[4] = {0.0f, 0.0f, Depth::Clear(), bgfx::getCaps()->homogeneousDepth ? 1.0f : 0.0f};
    bgfx::setUniform(m_uFlip, flip);
    bgfx::setUniform(m_uAoParams, depth);
    bgfx::setUniform(m_uTaa, taa);
    bgfx::setUniform(m_uTaaPast, glm::value_ptr(past));
    bgfx::setUniform(m_uTaaCarried, glm::value_ptr(carried));
    bgfx::setTexture(0, m_sScene, m_composedColor);
    bgfx::setTexture(1, m_sBloom, m_gatheredColor[static_cast<size_t>(before)]);
    bgfx::setTexture(4, m_sDepth, m_sceneDepth);
    FullScreen(Renderer::kViewResolve + 1, m_resolveProgram, write);
    m_gatheredFresh = false;
    m_wasView = turned;
    m_wasProjection = s.projection;
    m_wasEye = s.eye;
    return m_gatheredColor[static_cast<size_t>(m_gatheredNow)];
}

void PostProcess::Apply(float seconds, bool originBottomLeft)
{
    const bool stormy = m_stormDrawn;
    m_stormDrawn = false;
    if (!Active())
    {
        return;
    }
    const Settings& s = m_settings;
    const bool gathering = Gathering();
    const float flip[4] = {originBottomLeft ? 1.0f : 0.0f, gathering ? 2.0f : m_settings.antialias ? 1.0f : 0.0f, gathering ? 1.0f : 0.0f, 0.0f};
    const float tone[4] = {s.exposure, s.contrast, s.bloom, s.bloomThreshold};
    const uint64_t write = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
    const auto texel = [&](int w, int h)
    {
        const float value[4] = {1.0f / static_cast<float>(std::max(w, 1)), 1.0f / static_cast<float>(std::max(h, 1)),
                                static_cast<float>(m_width), static_cast<float>(m_height)};
        bgfx::setUniform(m_uTexel, value);
    };
    const auto target = [&](bgfx::ViewId view, int level, bool clear)
    {
        bgfx::setViewFrameBuffer(view, m_bloom[static_cast<size_t>(level)]);
        bgfx::setViewRect(view, 0, 0, static_cast<uint16_t>(m_bloomWidth[static_cast<size_t>(level)]),
                          static_cast<uint16_t>(m_bloomHeight[static_cast<size_t>(level)]));
        bgfx::setViewClear(view, clear ? BGFX_CLEAR_COLOR : BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
    };

    // How shut in each point is, from the depth, then smoothed
    const bool occlusion = bgfx::isValid(m_sceneDepth) && bgfx::isValid(m_ao) && bgfx::isValid(m_aoBlur) && s.ambientOcclusion > 0.0f;
    const float aoParams[4] = {occlusion ? std::clamp(s.ambientOcclusion, 0.0f, 1.0f) : 0.0f, std::max(s.occlusionRadius, 0.05f), Depth::Clear(),
                               bgfx::getCaps()->homogeneousDepth ? 1.0f : 0.0f};
    if (occlusion)
    {
        const glm::mat4 inverse = glm::inverse(s.projection);
        for (int pass = 0; pass < 2; ++pass)
        {
            const bgfx::ViewId at = static_cast<bgfx::ViewId>(Renderer::kViewOcclusionFirst + pass);
            bgfx::setViewFrameBuffer(at, pass == 0 ? m_ao : m_aoBlur);
            // The first at half the size each way
            bgfx::setViewRect(at, 0, 0, static_cast<uint16_t>(pass == 0 ? (m_width + 1) / 2 : m_width), static_cast<uint16_t>(pass == 0 ? (m_height + 1) / 2 : m_height));
            bgfx::setViewClear(at, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
            bgfx::setUniform(m_uFlip, flip);
            texel(m_width, m_height);
            bgfx::setUniform(m_uAoProj, glm::value_ptr(s.projection));
            bgfx::setUniform(m_uAoInvProj, glm::value_ptr(inverse));
            bgfx::setUniform(m_uAoParams, aoParams);
            const float aoFog[4] = {s.fogStart, s.fogEnd, 0.0f, 0.0f};
            bgfx::setUniform(m_uAoFog, aoFog);
            if (pass == 0)
            {
                bgfx::setTexture(0, m_sScene, m_sceneDepth);
                FullScreen(at, m_aoProgram, write);
            }
            else
            {
                bgfx::setTexture(0, m_sScene, m_aoColor);
                bgfx::setTexture(1, m_sBloom, m_sceneDepth);
                FullScreen(at, m_aoBlurProgram, write);
            }
        }
    }

    const bgfx::TextureHandle picture = gathering ? Gather(flip, stormy, occlusion) : m_sceneColor;

    // The glow: the bright parts at half size, then smaller and smaller
    bgfx::ViewId view = Renderer::kViewPostFirst;
    target(view, 0, true);
    bgfx::setUniform(m_uFlip, flip);
    bgfx::setUniform(m_uTone, tone);
    texel(m_width, m_height);
    bgfx::setTexture(0, m_sScene, picture);
    FullScreen(view, m_bright, write);
    ++view;
    for (int level = 1; level < kBloomLevels; ++level, ++view)
    {
        target(view, level, true);
        bgfx::setUniform(m_uFlip, flip);
        texel(m_bloomWidth[static_cast<size_t>(level - 1)], m_bloomHeight[static_cast<size_t>(level - 1)]);
        bgfx::setTexture(0, m_sScene, m_bloomColor[static_cast<size_t>(level - 1)]);
        FullScreen(view, m_down, write);
    }
    for (int level = kBloomLevels - 2; level >= 0; --level, ++view)
    {
        target(view, level, false);
        bgfx::setUniform(m_uFlip, flip);
        texel(m_bloomWidth[static_cast<size_t>(level + 1)], m_bloomHeight[static_cast<size_t>(level + 1)]);
        bgfx::setTexture(0, m_sScene, m_bloomColor[static_cast<size_t>(level + 1)]);
        FullScreen(view, m_up, write | BGFX_STATE_BLEND_ADD);
    }

    // The eye: how bright the picture is, in one number
    const bool eye = bgfx::isValid(m_lum) && bgfx::isValid(m_avg) && bgfx::isValid(m_adapt[0]) && bgfx::isValid(m_adapt[1]);
    if (eye)
    {
        const auto small = [&](bgfx::ViewId at, bgfx::FrameBufferHandle into, int size)
        {
            bgfx::setViewFrameBuffer(at, into);
            bgfx::setViewRect(at, 0, 0, static_cast<uint16_t>(size), static_cast<uint16_t>(size));
            bgfx::setViewClear(at, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
        };
        small(Renderer::kViewAdaptFirst, m_lum, 64);
        bgfx::setUniform(m_uFlip, flip);
        texel(m_width, m_height);
        bgfx::setTexture(0, m_sScene, picture);
        FullScreen(Renderer::kViewAdaptFirst, m_lumProgram, write);
        small(Renderer::kViewAdaptFirst + 1, m_avg, 1);
        bgfx::setUniform(m_uFlip, flip);
        bgfx::setTexture(0, m_sScene, m_lumColor);
        FullScreen(Renderer::kViewAdaptFirst + 1, m_avgProgram, write);
        const int before = m_adaptCurrent;
        m_adaptCurrent = 1 - m_adaptCurrent;
        small(Renderer::kViewAdaptFirst + 2, m_adapt[static_cast<size_t>(m_adaptCurrent)], 1);
        // To brighter over a second or so, to darker over four or five
        const float rate[4] = {std::clamp(s.deltaSeconds, 0.0f, 0.25f), 1.4f, 0.55f, m_adaptFresh ? 1.0f : 0.0f};
        bgfx::setUniform(m_uFlip, flip);
        bgfx::setUniform(m_uAdaptRate, rate);
        bgfx::setTexture(0, m_sScene, m_avgColor);
        bgfx::setTexture(1, m_sBloom, m_adaptColor[static_cast<size_t>(before)]);
        FullScreen(Renderer::kViewAdaptFirst + 2, m_adaptProgram, write);
        m_adaptFresh = false;
        if (bgfx::isValid(m_readback))
        {
            if (m_reading && --m_readIn <= 0)
            {
                m_measured = std::exp(m_readValue);
                m_reading = false;
                PRED_LOG_INFO(Render, "The picture's brightness lately: {:.4f}", m_measured);
            }
            if (!m_reading && m_measureWanted)
            {
                bgfx::blit(Renderer::kViewAdaptFirst + 3, m_readback, 0, 0, m_adaptColor[static_cast<size_t>(m_adaptCurrent)]);
                bgfx::readTexture(m_readback, &m_readValue);
                m_reading = true;
                m_measureWanted = false;
                m_readIn = 3;
            }
        }
    }

    // The picture, onto the screen
    const bgfx::ViewId last = Renderer::kViewPost;
    bgfx::setViewFrameBuffer(last, BGFX_INVALID_HANDLE);
    if (s.outWidth > 0 && s.outHeight > 0)
    {
        bgfx::setViewRect(last, static_cast<uint16_t>(std::max(s.outX, 0)), static_cast<uint16_t>(std::max(s.outY, 0)), static_cast<uint16_t>(s.outWidth),
                          static_cast<uint16_t>(s.outHeight));
    }
    else
    {
        bgfx::setViewRect(last, 0, 0, static_cast<uint16_t>(m_windowWidth), static_cast<uint16_t>(m_windowHeight));
    }
    bgfx::setViewClear(last, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
    const float lens[4] = {s.vignette, s.grain, std::clamp(s.wetLens, 0.0f, 1.0f), seconds};
    const float mood[4] = {s.fear, s.coldShadows, s.warmHighlights, s.flash};
    const float finalTone[4] = {s.exposure, s.contrast, s.bloom, s.saturation};
    bgfx::setUniform(m_uFlip, flip);
    texel(m_width, m_height);
    bgfx::setUniform(m_uTone, finalTone);
    bgfx::setUniform(m_uLens, lens);
    bgfx::setUniform(m_uMood, mood);
    bgfx::setTexture(0, m_sScene, picture);
    // The sun, where it is in the picture as its texture runs
    const float sun[4] = {s.sunAhead.x * 0.5f + 0.5f, originBottomLeft ? s.sunAhead.y * 0.5f + 0.5f : 0.5f - s.sunAhead.y * 0.5f, s.sunAhead.z,
                          std::max(s.lensFlare, 0.0f)};
    bgfx::setUniform(m_uSun, sun);
    SetAir(stormy, occlusion);
    // The water's line across the picture, at the surface
    const bool waterline = bgfx::isValid(m_sceneDepth) && s.waterline.w > 0.0f;
    const float line[4] = {s.waterline.x, s.waterline.y, s.waterline.z, waterline ? std::clamp(s.waterline.w, 0.0f, 1.0f) : 0.0f};
    bgfx::setUniform(m_uWaterline, line);
    if (waterline)
    {
        const float colour[4] = {s.waterlineColour.x, s.waterlineColour.y, s.waterlineColour.z, std::max(s.waterlineReach, 1.0f)};
        bgfx::setUniform(m_uWaterlineColour, colour);
    }
    // The air burning round the craft, through the same depth
    const bool fire = bgfx::isValid(m_sceneDepth) && s.fire > 0.0f;
    const float fireFrom[2] = {s.fireFrom.x * 0.5f + 0.5f, originBottomLeft ? s.fireFrom.y * 0.5f + 0.5f : 0.5f - s.fireFrom.y * 0.5f};
    const float fireParams[4] = {fire ? std::clamp(s.fire, 0.0f, 1.0f) : 0.0f, 0.0f,
                                 s.fireFrom.z > 0.5f ? fireFrom[0] : 0.5f, s.fireFrom.z > 0.5f ? fireFrom[1] : 0.75f};
    bgfx::setUniform(m_uFire, fireParams);
    const float visor[4] = {std::clamp(s.visorRim, 0.0f, 1.0f), std::clamp(s.visorFrost, 0.0f, 1.0f), std::clamp(s.visorMist, 0.0f, 1.0f), 0.0f};
    bgfx::setUniform(m_uVisor, visor);
    const float visorMove[4] = {s.visorShift.x, s.visorShift.y, std::clamp(s.visorWear, 0.0f, 1.0f), 1.0f / std::clamp(s.visorView, 0.5f, 1.5f)};
    bgfx::setUniform(m_uVisorMove, visorMove);
    bgfx::setTexture(1, m_sBloom, m_bloomColor[0]);
    const float adapt[4] = {std::max(s.adaptReference, 1.0e-4f), eye ? s.adapt : 0.0f, s.adaptDarker, s.adaptBrighter};
    bgfx::setUniform(m_uAdapt, adapt);
    if (eye)
    {
        bgfx::setTexture(2, m_sAdapt, m_adaptColor[static_cast<size_t>(m_adaptCurrent)]);
    }
    FullScreen(last, m_final, write);
}

} // namespace pred
