#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace pred
{
struct RendererDesc
{
    void* nativeWindowHandle = nullptr;
    void* nativeDisplay = nullptr;
    int width = 0;
    int height = 0;
    bool vsync = true;
    int msaa = 0;                 // 0, 2, 4, 8, 16
    std::string backend = "auto"; // auto | dx11 | dx12 | vulkan | opengl
    bool debug = false;           // backend validation layers where available
};

// Thin owner of the bgfx device
class Renderer
{
public:
    static constexpr bgfx::ViewId kViewSunShadow = 0;
    // The sun again, over only the few metres round the player
    static constexpr bgfx::ViewId kViewSunNearShadow = 1;
    // Once more, coarse, over the whole of a site
    static constexpr bgfx::ViewId kViewSunFarShadow = 2;
    static constexpr bgfx::ViewId kViewSkyShadow = 3;
    // The torch's own depth map
    static constexpr bgfx::ViewId kViewSpotShadow = 4;
    // The sky gets a view of its own
    static constexpr bgfx::ViewId kViewReflectionSky = 5;
    static constexpr bgfx::ViewId kViewReflection = 6;
    // The world first, then the sky only where none of it was drawn, then
    static constexpr bgfx::ViewId kViewMain = 7;
    // The world's depth on its own, just before it
    static constexpr bgfx::ViewId kViewDepth = 118;
    // Weather in the distance, before what is see-through (two)
    static constexpr bgfx::ViewId kViewStorm = 116;
    // Between the two
    static constexpr bgfx::ViewId kViewStormSmooth = 111;
    // The marks on its surfaces, over the solid world and under the weather
    static constexpr bgfx::ViewId kViewDecals = 115;
    // Those thrown onto it by its depth, which is only read there
    static constexpr bgfx::ViewId kViewMarks = 110;
    // The air put into the picture, then the frames gathered (PostProcess)
    static constexpr bgfx::ViewId kViewResolve = 113;
    // The solid world kept, before anything seen through is drawn over it
    static constexpr bgfx::ViewId kViewSolid = 112;
    static constexpr bgfx::ViewId kViewSky = 8;
    static constexpr bgfx::ViewId kViewSkyBodies = 9;
    static constexpr bgfx::ViewId kViewDebug = 10;
    // What is see-through
    static constexpr bgfx::ViewId kViewTranslucent = kViewDebug;
    // Post-processing (PostProcess)
    static constexpr bgfx::ViewId kViewPostFirst = 11;
    // The eye adapting to the picture's brightness
    static constexpr bgfx::ViewId kViewAdaptFirst = 20;
    // How shut in each point of the picture is (ambient occlusion)
    static constexpr bgfx::ViewId kViewOcclusionFirst = 24;
    static constexpr bgfx::ViewId kViewPost = 26;
    // The lamps' shadows, a few faces a frame into their atlas
    static constexpr bgfx::ViewId kViewLampShadowFirst = 120;
    static constexpr bgfx::ViewId kViewLampShadowCount = 48;
    // A planet's face baked into its maps (PlanetRenderer), a strip a frame
    static constexpr bgfx::ViewId kViewPlanetBake = 119;
    // A block reserved for rendering into offscreen targets, such as the inventory icon atlas
    static constexpr bgfx::ViewId kViewOffscreenFirst = 200;
    static constexpr bgfx::ViewId kViewOffscreenCount = 44;
    // The system map's picture
    static constexpr bgfx::ViewId kViewMapFirst = 244;
    // One more offscreen view, redrawn every frame
    static constexpr bgfx::ViewId kViewMapPhoto = 248;
    static constexpr bgfx::ViewId kViewOffscreenLive = 249;
    static constexpr bgfx::ViewId kViewUI = 250;

    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Init(const RendererDesc& desc);
    void Shutdown();
    bool IsInitialized() const;

    void Resize(int width, int height);
    void SetVSync(bool enabled);
    // Multisampling, 0 for none
    void SetMsaa(int samples);
    int Msaa() const;
    // Where the sky, the world and the debug lines are drawn
    void SetSceneTarget(bgfx::FrameBufferHandle target, int width = 0, int height = 0);
    // How big the world is drawn, which may be smaller than the window
    int SceneWidth() const;
    int SceneHeight() const;
    void SetClearColor(uint32_t rgba);
    // The world is drawn as seen from `eye`: far from the world's origin nothing shakes
    void SetCamera(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye);
    // The whole picture drawn this much aside, a part of a pixel (in clip space)
    void SetJitter(const glm::vec2& aside);
    const glm::vec3& Eye() const;
    // What a view's vertices are drawn from: the eye in the world's own views, nothing in the rest
    glm::vec3 DrawnFrom(bgfx::ViewId view) const;
    // What was last set, for passes that need the camera again after it was handed over
    const glm::mat4& ViewMatrix() const;
    const glm::mat4& ProjectionMatrix() const;
    void SetBgfxStatsOverlay(bool enabled);
    // Each view's own time on the GPU, in Stats().viewStats (perf_report)
    void SetProfiling(bool enabled);

    void BeginFrame();
    void EndFrame();
    // The last picture shown again, if none has been for a while
    void ShowAgain();

    // The screenshot is written as PNG by the bgfx callback when the frame completes
    void RequestScreenshot(const std::filesystem::path& pngPath);

    int Width() const;
    int Height() const;
    // The graphics card drawn with, by its maker's number and its own
    uint32_t CardVendor() const;
    uint32_t CardDevice() const;
    bool VSync() const;
    bool HomogeneousDepth() const; // true for OpenGL-style [-1,1] clip depth
    bool OriginBottomLeft() const;
    const char* BackendName() const;
    std::string ShaderProfileDir() const; // "dx11", "spirv", 
    const bgfx::Stats* Stats() const;
    double GpuFrameMs() const;
    double BgfxCpuFrameMs() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace pred
