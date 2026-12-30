#include "Engine/Render/Renderer.h"

#include "Engine/Core/Log.h"
#include "Engine/Render/DepthConvention.h"

#include <bgfx/platform.h>
#include <bx/bx.h>
#include <bx/debug.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <stb_image_write.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

namespace pred
{
namespace
{
bgfx::RendererType::Enum ParseBackend(const std::string& name)
{
    if (name == "dx11" || name == "d3d11")
    {
        return bgfx::RendererType::Direct3D11;
    }
    if (name == "dx12" || name == "d3d12")
    {
        return bgfx::RendererType::Direct3D12;
    }
    if (name == "vulkan" || name == "vk")
    {
        return bgfx::RendererType::Vulkan;
    }
    if (name == "opengl" || name == "gl")
    {
        return bgfx::RendererType::OpenGL;
    }
    if (name != "auto")
    {
        PRED_LOG_WARN(Render, "Unknown backend '{}', using automatic selection", name);
    }
    return bgfx::RendererType::Count;
}

uint32_t MsaaFlag(int samples)
{
    switch (samples)
    {
    case 2:
        return BGFX_RESET_MSAA_X2;
    case 4:
        return BGFX_RESET_MSAA_X4;
    case 8:
        return BGFX_RESET_MSAA_X8;
    case 16:
        return BGFX_RESET_MSAA_X16;
    default:
        return 0;
    }
}

// Routes bgfx diagnostics into our log and writes screenshots as PNG
class BgfxCallback final : public bgfx::CallbackI
{
public:
    void fatal(const char* filePath, uint16_t line, bgfx::Fatal::Enum code, const char* str) override
    {
        PRED_LOG_CRITICAL(Render, "bgfx fatal ({}:{}) code {}: {}", filePath ? filePath : "?", line,
                          static_cast<int>(code), str ? str : "");
        Log::Flush();
        if (code == bgfx::Fatal::DebugCheck)
        {
            bx::debugBreak();
        }
        else
        {
            std::abort();
        }
    }

    void traceVargs(const char* filePath, uint16_t line, const char* format, va_list argList) override
    {
        char buffer[2048];
        std::vsnprintf(buffer, sizeof(buffer), format, argList);
        std::string text(buffer);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
        {
            text.pop_back();
        }
        PRED_LOG_DEBUG(Render, "bgfx: {}", text);
        BX_UNUSED(filePath, line);
    }

    void profilerBegin(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerBeginLiteral(const char*, uint32_t, const char*, uint16_t) override {}
    void profilerEnd() override {}

    uint32_t cacheReadSize(uint64_t) override { return 0; }
    bool cacheRead(uint64_t, void*, uint32_t) override { return false; }
    void cacheWrite(uint64_t, const void*, uint32_t) override {}

    // bgfx changed this callback's signature between releases
    void screenShot(const char* filePath, uint32_t width, uint32_t height, uint32_t pitch, const void* data,
                    uint32_t size, bool yflip)
    {
        WriteScreenshotPng(filePath, width, height, pitch, data, size, yflip);
    }

    void screenShot(const char* filePath, uint32_t width, uint32_t height, uint32_t pitch,
                    bgfx::TextureFormat::Enum format, const void* data, uint32_t size, bool yflip)
    {
        if (format != bgfx::TextureFormat::BGRA8 && format != bgfx::TextureFormat::RGBA8)
        {
            PRED_LOG_WARN(Render, "Screenshot format {} is not BGRA8/RGBA8; colors may be wrong",
                          static_cast<int>(format));
        }
        WriteScreenshotPng(filePath, width, height, pitch, data, size, yflip);
    }

    static void WriteScreenshotPng(const char* filePath, uint32_t width, uint32_t height, uint32_t pitch,
                                   const void* data, uint32_t size, bool yflip)
    {
        BX_UNUSED(size);
        // bgfx hands us BGRA8
        std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
        const auto* src = static_cast<const uint8_t*>(data);
        for (uint32_t y = 0; y < height; ++y)
        {
            const uint32_t srcRow = yflip ? (height - 1 - y) : y;
            const uint8_t* row = src + static_cast<size_t>(srcRow) * pitch;
            uint8_t* dst = rgba.data() + static_cast<size_t>(y) * width * 4;
            for (uint32_t x = 0; x < width; ++x)
            {
                dst[x * 4 + 0] = row[x * 4 + 2];
                dst[x * 4 + 1] = row[x * 4 + 1];
                dst[x * 4 + 2] = row[x * 4 + 0];
                dst[x * 4 + 3] = 255;
            }
        }
        if (stbi_write_png(filePath, static_cast<int>(width), static_cast<int>(height), 4, rgba.data(),
                           static_cast<int>(width * 4)) != 0)
        {
            PRED_LOG_INFO(Render, "Screenshot saved: {} ({}x{})", filePath, width, height);
        }
        else
        {
            PRED_LOG_ERROR(Render, "Failed to write screenshot: {}", filePath);
        }
    }

    void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override {}
    void captureEnd() override {}
    void captureFrame(const void*, uint32_t) override {}
};

} // namespace

struct Renderer::Impl
{
    BgfxCallback callback;
    bool initialized = false;
    int width = 0;
    int height = 0;
    bool vsync = true;
    int msaa = 0;
    uint32_t clearColor = 0x1a1a20ff;
    uint32_t debugFlags = BGFX_DEBUG_NONE;
    glm::mat4 view{1.0f};
    glm::mat4 turned{1.0f}; // the same, from the eye
    glm::vec3 eye{0.0f};
    glm::mat4 projection{1.0f};
    glm::vec2 aside{0.0f}; // SetJitter
    std::string pendingScreenshot;
    uint32_t frameNumber = 0;
    bool drawing = false;
    std::chrono::steady_clock::time_point shownAt{};

    bgfx::FrameBufferHandle sceneTarget = BGFX_INVALID_HANDLE;
    int sceneWidth = 0;
    int sceneHeight = 0;
    uint32_t ResetFlags() const
    {
        // Shown as soon as it is drawn
        return (vsync ? BGFX_RESET_VSYNC : BGFX_RESET_NONE) | BGFX_RESET_FLIP_AFTER_RENDER | (bgfx::isValid(sceneTarget) ? 0u : MsaaFlag(msaa));
    }
};

Renderer::Renderer() : m_impl(std::make_unique<Impl>()) {}

Renderer::~Renderer()
{
    Shutdown();
}

namespace
{
// Never a picture past 4K's size, whatever the window
void FitPictureSize(int& width, int& height)
{
    constexpr int kMostWide = 3840;
    constexpr int kMostHigh = 2160;
    if (width > kMostWide || height > kMostHigh)
    {
        const float fit = std::min(static_cast<float>(kMostWide) / static_cast<float>(width), static_cast<float>(kMostHigh) / static_cast<float>(height));
        width = std::max(1, static_cast<int>(static_cast<float>(width) * fit));
        height = std::max(1, static_cast<int>(static_cast<float>(height) * fit));
    }
}

} // namespace

bool Renderer::Init(const RendererDesc& desc)
{
    Impl& impl = *m_impl;
    int width = desc.width;
    int height = desc.height;
    FitPictureSize(width, height);
    impl.width = width;
    impl.height = height;
    impl.vsync = desc.vsync;
    impl.msaa = desc.msaa;

    bgfx::Init init;
    init.type = ParseBackend(desc.backend);
    init.vendorId = BGFX_PCI_ID_NONE;
    init.platformData.nwh = desc.nativeWindowHandle;
    init.platformData.ndt = desc.nativeDisplay;
    init.resolution.width = static_cast<uint32_t>(width);
    init.resolution.height = static_cast<uint32_t>(height);
    init.resolution.reset = impl.ResetFlags();
    // Two pictures waiting for the screen at most (three, left to itself)
    init.resolution.maxFrameLatency = 2;
    init.callback = &impl.callback;
    init.debug = desc.debug;
    init.profile = true;

    if (!bgfx::init(init))
    {
        PRED_LOG_ERROR(Render, "bgfx::init failed (backend '{}')", desc.backend);
        return false;
    }
    impl.initialized = true;

    const bgfx::Caps* caps = bgfx::getCaps();
    PRED_LOG_INFO(Render, "Renderer: {} | {}x{} | vsync {} | msaa {} | homogeneousDepth {} | maxTexture {}",
                  bgfx::getRendererName(caps->rendererType), width, height, desc.vsync, desc.msaa,
                  caps->homogeneousDepth, caps->limits.maxTextureSize);
    PRED_LOG_INFO(Render, "Graphics card: {}", caps->vendorId == BGFX_PCI_ID_NVIDIA  ? "NVIDIA"
                                               : caps->vendorId == BGFX_PCI_ID_AMD   ? "AMD"
                                               : caps->vendorId == BGFX_PCI_ID_INTEL ? "Intel"
                                                                                     : "other");
    // How many of each it can hold
    PRED_LOG_INFO(Render, "Renderer limits: {} vertex buffers, {} index buffers, {} dynamic vertex buffers, {} textures, {} draw calls a frame",
                  caps->limits.maxVertexBuffers, caps->limits.maxIndexBuffers, caps->limits.maxDynamicVertexBuffers, caps->limits.maxTextures,
                  caps->limits.maxDrawCalls);
    // Depth reversed into floats where the backend can draw to them
    const uint16_t needed = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER | BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER_MSAA;
    Depth::Configure(caps->homogeneousDepth, (caps->formats[bgfx::TextureFormat::D32F] & needed) == needed);
    PRED_LOG_INFO(Render, "Depth: {}", Depth::Reversed() ? "reversed, 32-bit float" : "standard, 24-bit");

    bgfx::setDebug(impl.debugFlags);
    bgfx::setViewName(kViewMain, "Main");
    bgfx::setViewName(kViewDepth, "Depth");
    bgfx::setViewName(kViewDebug, "DebugDraw");
    // In the order things are sent to it
    bgfx::setViewMode(kViewDebug, bgfx::ViewMode::Sequential);
    bgfx::setViewMode(kViewDecals, bgfx::ViewMode::Sequential);
    bgfx::setViewMode(kViewMarks, bgfx::ViewMode::Sequential);
    // The lamps' shadows run first, before anything that is lit by them
    {
        std::vector<bgfx::ViewId> order;
        for (bgfx::ViewId v = kViewLampShadowFirst; v < kViewLampShadowFirst + kViewLampShadowCount; ++v)
        {
            order.push_back(v);
        }
        for (uint32_t v = 0; v < bgfx::getCaps()->limits.maxViews; ++v)
        {
            if (v == kViewMain)
            {
                order.push_back(kViewDepth);
            }
            if (v == kViewTranslucent)
            {
                order.push_back(kViewDecals);
                order.push_back(kViewMarks);
                order.push_back(kViewStorm);
                order.push_back(kViewStormSmooth);
                order.push_back(kViewStorm + 1);
                order.push_back(kViewSolid);
            }
            if (v == kViewPostFirst)
            {
                order.insert(order.end(), {kViewOcclusionFirst, kViewOcclusionFirst + 1, kViewResolve, kViewResolve + 1});
            }
            if (v != kViewDepth && v != kViewStorm && v != kViewStormSmooth && v != kViewStorm + 1 && v != kViewDecals && v != kViewMarks && v != kViewSolid && v != kViewResolve && v != kViewResolve + 1 && v != kViewOcclusionFirst &&
                v != kViewOcclusionFirst + 1 && (v < kViewLampShadowFirst || v >= kViewLampShadowFirst + kViewLampShadowCount))
            {
                order.push_back(static_cast<bgfx::ViewId>(v));
            }
        }
        bgfx::setViewOrder(0, static_cast<uint16_t>(order.size()), order.data());
    }
    return true;
}

void Renderer::Shutdown()
{
    if (m_impl && m_impl->initialized)
    {
        bgfx::shutdown();
        m_impl->initialized = false;
        PRED_LOG_INFO(Render, "Renderer shut down");
    }
}

bool Renderer::IsInitialized() const
{
    return m_impl->initialized;
}

void Renderer::Resize(int width, int height)
{
    Impl& impl = *m_impl;
    FitPictureSize(width, height);
    if (width <= 0 || height <= 0 || (width == impl.width && height == impl.height))
    {
        return;
    }
    impl.width = width;
    impl.height = height;
    if (impl.initialized)
    {
        bgfx::reset(static_cast<uint32_t>(width), static_cast<uint32_t>(height), impl.ResetFlags());
        PRED_LOG_DEBUG(Render, "Renderer resized to {}x{}", width, height);
    }
}

void Renderer::SetVSync(bool enabled)
{
    Impl& impl = *m_impl;
    if (impl.vsync == enabled)
    {
        return;
    }
    impl.vsync = enabled;
    if (impl.initialized)
    {
        bgfx::reset(static_cast<uint32_t>(impl.width), static_cast<uint32_t>(impl.height), impl.ResetFlags());
    }
}

void Renderer::SetMsaa(int samples)
{
    Impl& impl = *m_impl;
    if (impl.msaa == samples)
    {
        return;
    }
    impl.msaa = samples;
    if (impl.initialized)
    {
        bgfx::reset(static_cast<uint32_t>(impl.width), static_cast<uint32_t>(impl.height), impl.ResetFlags());
    }
}

void Renderer::SetClearColor(uint32_t rgba)
{
    m_impl->clearColor = rgba;
}

void Renderer::SetCamera(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye)
{
    m_impl->view = view;
    m_impl->projection = projection;
    m_impl->eye = eye;
    m_impl->turned = view;
    const glm::vec3 off = glm::vec3(view * glm::vec4(eye, 1.0f));
    // Only rounding, this small
    m_impl->turned[3] = glm::vec4(glm::length(off) < 0.01f ? glm::vec3(0.0f) : off, 1.0f);
}

void Renderer::SetJitter(const glm::vec2& aside)
{
    m_impl->aside = aside;
}

const glm::vec3& Renderer::Eye() const
{
    return m_impl->eye;
}

glm::vec3 Renderer::DrawnFrom(bgfx::ViewId view) const
{
    return view == kViewDepth || view == kViewMain || view == kViewTranslucent || view == kViewDecals ? m_impl->eye : glm::vec3(0.0f);
}

const glm::mat4& Renderer::ViewMatrix() const
{
    return m_impl->view;
}

const glm::mat4& Renderer::ProjectionMatrix() const
{
    return m_impl->projection;
}

void Renderer::SetBgfxStatsOverlay(bool enabled)
{
    m_impl->debugFlags = (m_impl->debugFlags & ~BGFX_DEBUG_STATS) | (enabled ? BGFX_DEBUG_STATS : BGFX_DEBUG_NONE);
    if (m_impl->initialized)
    {
        bgfx::setDebug(m_impl->debugFlags);
    }
}

void Renderer::SetProfiling(bool enabled)
{
    m_impl->debugFlags = (m_impl->debugFlags & ~BGFX_DEBUG_PROFILER) | (enabled ? BGFX_DEBUG_PROFILER : BGFX_DEBUG_NONE);
    if (m_impl->initialized)
    {
        bgfx::setDebug(m_impl->debugFlags);
    }
}

int Renderer::Msaa() const
{
    return m_impl->msaa;
}

void Renderer::SetSceneTarget(bgfx::FrameBufferHandle target, int width, int height)
{
    Impl& impl = *m_impl;
    impl.sceneWidth = bgfx::isValid(target) ? width : 0;
    impl.sceneHeight = bgfx::isValid(target) ? height : 0;
    const bool changed = bgfx::isValid(target) != bgfx::isValid(impl.sceneTarget);
    impl.sceneTarget = target;
    if (changed && impl.initialized)
    {
        bgfx::reset(static_cast<uint32_t>(impl.width), static_cast<uint32_t>(impl.height), impl.ResetFlags());
    }
}

void Renderer::BeginFrame()
{
    Impl& impl = *m_impl;
    impl.drawing = true;
    bgfx::setViewFrameBuffer(kViewSky, impl.sceneTarget);
    bgfx::setViewFrameBuffer(kViewSkyBodies, impl.sceneTarget);
    bgfx::setViewFrameBuffer(kViewDepth, impl.sceneTarget);
    bgfx::setViewFrameBuffer(kViewMain, impl.sceneTarget);
    bgfx::setViewFrameBuffer(kViewDebug, impl.sceneTarget);
    bgfx::setViewFrameBuffer(kViewDecals, impl.sceneTarget);
    const auto w = static_cast<uint16_t>(SceneWidth());
    const auto h = static_cast<uint16_t>(SceneHeight());
    const glm::mat4 projection = glm::translate(glm::mat4(1.0f), glm::vec3(impl.aside, 0.0f)) * impl.projection;

    // The world's depth clears the colour and the depth and is drawn first
    bgfx::setViewRect(kViewDepth, 0, 0, w, h);
    bgfx::setViewClear(kViewDepth, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, impl.clearColor, Depth::Clear(), 0);
    bgfx::setViewTransform(kViewDepth, glm::value_ptr(impl.turned), glm::value_ptr(projection));
    bgfx::touch(kViewDepth);
    bgfx::setViewRect(kViewMain, 0, 0, w, h);
    bgfx::setViewClear(kViewMain, BGFX_CLEAR_NONE, impl.clearColor, Depth::Clear(), 0);
    bgfx::setViewTransform(kViewMain, glm::value_ptr(impl.turned), glm::value_ptr(projection));
    bgfx::touch(kViewMain);
    bgfx::setViewRect(kViewSky, 0, 0, w, h);
    bgfx::setViewClear(kViewSky, BGFX_CLEAR_NONE, impl.clearColor, Depth::Clear(), 0);
    bgfx::setViewRect(kViewSkyBodies, 0, 0, w, h);
    bgfx::setViewClear(kViewSkyBodies, BGFX_CLEAR_NONE, impl.clearColor, Depth::Clear(), 0);

    bgfx::setViewRect(kViewDecals, 0, 0, w, h);
    bgfx::setViewTransform(kViewDecals, glm::value_ptr(impl.turned), glm::value_ptr(projection));
    bgfx::setViewRect(kViewMarks, 0, 0, w, h);
    bgfx::setViewTransform(kViewMarks, glm::value_ptr(impl.turned), glm::value_ptr(projection));
    bgfx::setViewRect(kViewDebug, 0, 0, w, h);
    bgfx::setViewTransform(kViewDebug, glm::value_ptr(impl.turned), glm::value_ptr(projection));
}

void Renderer::EndFrame()
{
    Impl& impl = *m_impl;
    if (!impl.pendingScreenshot.empty())
    {
        bgfx::requestScreenShot(BGFX_INVALID_HANDLE, impl.pendingScreenshot.c_str());
        impl.pendingScreenshot.clear();
    }
    // Long enough without a picture and a second graphics chip goes to sleep, and is slow to wake
    if (const std::chrono::duration<double> gap = std::chrono::steady_clock::now() - impl.shownAt; gap.count() > 1.0 && impl.frameNumber > 0)
    {
        PRED_LOG_INFO(Render, "{:.1f} s without a picture", gap.count());
    }
    impl.frameNumber = bgfx::frame();
    impl.drawing = false;
    impl.shownAt = std::chrono::steady_clock::now();
}

void Renderer::ShowAgain()
{
    Impl& impl = *m_impl;
    constexpr std::chrono::milliseconds kEvery{400};
    if (!impl.initialized || impl.drawing || std::chrono::steady_clock::now() - impl.shownAt < kEvery)
    {
        return;
    }
    // The interface's view goes onto the screen itself, last
    bgfx::touch(kViewUI);
    EndFrame();
}

void Renderer::RequestScreenshot(const std::filesystem::path& pngPath)
{
    std::error_code ec;
    std::filesystem::create_directories(pngPath.parent_path(), ec);
    m_impl->pendingScreenshot = pngPath.string();
}

int Renderer::Width() const
{
    return m_impl->width;
}

uint32_t Renderer::CardVendor() const
{
    return bgfx::getCaps()->vendorId;
}

uint32_t Renderer::CardDevice() const
{
    return bgfx::getCaps()->deviceId;
}

int Renderer::Height() const
{
    return m_impl->height;
}

int Renderer::SceneWidth() const
{
    return m_impl->sceneWidth > 0 ? m_impl->sceneWidth : m_impl->width;
}

int Renderer::SceneHeight() const
{
    return m_impl->sceneHeight > 0 ? m_impl->sceneHeight : m_impl->height;
}

bool Renderer::VSync() const
{
    return m_impl->vsync;
}

bool Renderer::HomogeneousDepth() const
{
    return m_impl->initialized ? bgfx::getCaps()->homogeneousDepth : false;
}

bool Renderer::OriginBottomLeft() const
{
    return m_impl->initialized ? bgfx::getCaps()->originBottomLeft : false;
}

const char* Renderer::BackendName() const
{
    return m_impl->initialized ? bgfx::getRendererName(bgfx::getRendererType()) : "none";
}

std::string Renderer::ShaderProfileDir() const
{
    if (!m_impl->initialized)
    {
        return "dx11";
    }
    switch (bgfx::getRendererType())
    {
    case bgfx::RendererType::Direct3D11:
    case bgfx::RendererType::Direct3D12:
        return "dx11";
    case bgfx::RendererType::Vulkan:
        return "spirv";
    case bgfx::RendererType::Metal:
        return "metal";
    case bgfx::RendererType::OpenGL:
    case bgfx::RendererType::OpenGLES:
        return "glsl";
    default:
        return "dx11";
    }
}

const bgfx::Stats* Renderer::Stats() const
{
    return m_impl->initialized ? bgfx::getStats() : nullptr;
}

double Renderer::GpuFrameMs() const
{
    const bgfx::Stats* stats = Stats();
    if (stats == nullptr || stats->gpuTimerFreq == 0)
    {
        return 0.0;
    }
    return static_cast<double>(stats->gpuTimeEnd - stats->gpuTimeBegin) * 1000.0 /
           static_cast<double>(stats->gpuTimerFreq);
}

double Renderer::BgfxCpuFrameMs() const
{
    const bgfx::Stats* stats = Stats();
    if (stats == nullptr || stats->cpuTimerFreq == 0)
    {
        return 0.0;
    }
    return static_cast<double>(stats->cpuTimeFrame) * 1000.0 / static_cast<double>(stats->cpuTimerFreq);
}

} // namespace pred
