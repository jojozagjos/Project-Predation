#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <array>

namespace pred
{
class ShaderLibrary;

// What happens to the picture after the scene is drawn and before it reaches the screen
class PostProcess
{
public:
    struct Settings
    {
        bool enabled = true;
        float exposure = 1.0f;
        float contrast = 1.0f;
        float bloom = 0.6f;          // how much of the glow is added
        float bloomThreshold = 0.9f;
        float saturation = 0.85f;
        float vignette = 0.35f;
        bool antialias = true;
        // Gathered over frames, where the depth can be read (fs_post_resolve)
        bool temporal = true;
        glm::vec3 eye{0.0f};
        float heldNear = 0.0f;    // nearer than this it is in the hands and stays in its place
        float carriedNear = 0.0f; // nearer than this it is carried along with what the eye rides in
        glm::dmat4 carry{1.0};    // from where that has its things to where it had them a frame ago
        float grain = 0.035f;
        float fear = 0.0f;           // 0 to 1, set by the game
        float flash = 0.0f;          // 0 to 1: the picture washed red, for a moment
        // The eye adapting to how bright the picture is (fs_post_adapt)
        float adapt = 0.25f;
        float adaptReference = 0.11f;
        float adaptDarker = 0.7f;
        float adaptBrighter = 1.4f;
        float deltaSeconds = 1.0f / 60.0f;
        float coldShadows = 1.0f;
        float warmHighlights = 1.0f;
        // How much the shut-in parts of the picture are darkened
        float ambientOcclusion = 0.7f;
        float occlusionRadius = 0.6f;
        // Where the fog starts and is all fog (Environment)
        float fogStart = 1.0e9f;
        float fogEnd = 2.0e9f;
        glm::mat4 projection{1.0f};
        // Where the sun is in the picture
        glm::vec3 sunAhead{0.0f};
        float lensFlare = 0.35f;
        // The air thick with weather round the eye
        float air = 0.0f;
        glm::vec3 airColour{0.0f};
        glm::vec3 airAt{0.0f};
        float airOverGround = 1.7f;
        float airFrom = 0.0f; // how far out from the eye it begins
        float cloudBase = 1100.0f;
        float cloudTop = 1700.0f;
        float cloudCover = 0.0f;
        float cloudDensity = 0.004f;
        glm::vec3 cloudSun{0.0f, 1.0f, 0.0f};
        glm::vec3 cloudSunColour{1.0f};
        float cloudSunStrength = 2.0f;
        glm::vec3 cloudAmbient{0.3f};
        glm::vec3 cloudEye{0.0f};
        float cloudGround = 0.0f;
        float cloudDrift = 0.0f;
        // How rough and dark its underside is
        float cloudStorm = 0.0f;
        float cloudRain = 0.0f; // falling from it far off
        // How full of fog or weather the sky is, and how much of that is dust
        float skyBanks = 0.0f;
        float skyDust = 0.0f;
        // Lightning in the deck
        float cloudFlash = 0.0f;
        float cloudBoltYaw = 0.0f;
        // How much of the deck is drawn near to, 0 none of it
        float cloudAmount = 1.0f;
        // The world's radius
        float cloudWorldRadius = 0.0f;
        // The air burning round a craft going into a world's air
        float fire = 0.0f;
        glm::vec3 fireFrom{0.0f, 0.0f, 1.0f};
        // How far the eye is under water (0 to 1)
        float underwater = 0.0f;
        // Water on the lens (0 to 1)
        float wetLens = 0.0f;
        // Through a helmet's visor (fs_post_final)
        float visorRim = 0.0f;
        float visorFrost = 0.0f;
        float visorMist = 0.0f;
        // How far the helmet has shifted across the view behind the head
        glm::vec2 visorShift{0.0f};
        float visorWear = 0.0f;
        float visorView = 1.0f;
        // At the surface of water, the eye neither in it nor out
        glm::vec4 waterline{0.0f};
        glm::vec3 waterlineColour{0.0f};
        float waterlineReach = 20.0f;
        glm::mat4 view{1.0f};
        // Where on the screen the finished picture goes
        int outX = 0;
        int outY = 0;
        int outWidth = 0;
        int outHeight = 0;
    };

    // Weather lying over the land in the distance, as a thing with a front and a height (fs_post_storm)
    struct Storm
    {
        bool on = false;
        std::array<glm::vec4, 16> amounts{};
        glm::vec4 way{1.0f, 0.0f, 0.0f, 80.0f};
        glm::vec4 middle{0.0f};
        glm::vec4 body{300.0f, 0.9f, 150.0f, 0.0f};
        glm::vec4 thick{0.0f};
        float rolled = 0.0f;  // how far its billows have turned over, metres
        float creases = 1.0f; // how dark
        float from = 25.0f;   // how far out from the eye it is drawn
        glm::vec3 eye{0.0f};
        glm::vec3 light{0.5f};
        glm::vec3 toSun{0.0f, 1.0f, 0.0f};
        float sun = 0.0f;
        glm::vec3 haze{0.5f};
        float hazeEnd = 5000.0f;
    };
    // The day coming down a hole into a cave the eye is in, lit up in the air (fs_post_shaft)
    struct DayShaft
    {
        glm::vec3 eye{0.0f};
        glm::vec3 hole{0.0f}; // its middle, at its lower edge
        float radius = 10.0f;
        float floor = 0.0f; // the heights it is lit between
        float top = 0.0f;
        glm::vec3 toSun{0.0f, 1.0f, 0.0f};
        glm::vec3 sun{0.0f};
        float sunShare = 0.0f; // how much of the sun's comes all the way down
        glm::vec3 sky{0.0f};
        float skyThick = 1.0f; // with rain or snow coming down in it, more
        float day = 0.0f;      // 0 at night
        float drift = 0.0f; // the dust in it, metres
    };
    // The last picture, for what is smooth to give back (last_mirror.sh)
    struct Last
    {
        bgfx::TextureHandle picture = BGFX_INVALID_HANDLE;
        glm::mat4 clip{1.0f};
        glm::vec4 eye{0.0f};
        glm::vec4 depth{0.0f};
    };
    Last LastPicture() const;
    // The same for what is carried along (Settings::carry)
    Last Carried(Last last) const;
    // A lamp whose light shows in the air it shines through (beams.sh)
    struct Beam
    {
        glm::vec3 at{0.0f};
        float range = 10.0f;
        glm::vec3 light{0.0f};
        glm::vec3 way{0.0f, -1.0f, 0.0f};
        float cosInner = 0.9f;
        float cosOuter = 0.8f;
        float size = 0.5f;
        glm::vec3 low{-1.0e5f}; // the room it is kept to
        glm::vec3 high{1.0e5f};
    };
    static constexpr size_t kBeams = 8;
    struct Air
    {
        std::vector<Beam> beams;
        glm::vec3 eye{0.0f};
        float thick = 0.0f;
        float drift = 0.0f;      // of the dust in it, metres
        float water = 0.0f;      // 1 with the eye in water
        float waterReach = 8.0f;
    };
    // Whether light can be drawn in the air at all
    bool AirShows() const;
    void SetAir(Air air) { m_air = std::move(air); }
    // That light alone, with no weather to draw it with
    void DrawBeams();
    // As DrawStorm, in its place
    bgfx::TextureHandle DrawDayShaft(const DayShaft& shaft);
    // Over the solid world drawn so far, under what is drawn see-through after it. What it hides, to lay over that: rgb = its light, a = what comes through
    bgfx::TextureHandle DrawStorm(const Storm& storm);

    bool Init(ShaderLibrary& shaders);
    void Shutdown();

    // Makes sure the targets match the window and the multisampling
    // Its targets so big, its picture shown over a window so big
    bgfx::FrameBufferHandle Prepare(int width, int height, int msaa, int windowWidth, int windowHeight);

    // How far aside this frame is drawn (Renderer::SetJitter)
    glm::vec2 NextJitter();

    // Adds the passes that finish the frame onto the screen
    void Apply(float seconds, bool originBottomLeft);

    Settings& GetSettings() { return m_settings; }
    // How bright the picture has been lately, as the eye has adapted to it (linear light)
    float MeasuredLuminance() const { return m_measured; }
    void MeasureLuminance() { m_measureWanted = true; }
    // The world before what is seen through, while there is one drawn (Gathering)
    bgfx::TextureHandle Solid() const { return Gathering() ? m_solidColor : bgfx::TextureHandle BGFX_INVALID_HANDLE; }
    // The picture without its depth to draw into, and that depth to read; neither with multisampling
    bgfx::FrameBufferHandle MarksTarget() const { return m_marks; }
    bgfx::TextureHandle SceneDepth() const { return m_sceneDepth; }
    bool Active() const;

private:
    static constexpr int kBloomLevels = 5;
    bool Gathering() const;
    // This frame with the air in it, gathered with those before. What it is in, or the scene as drawn
    bgfx::TextureHandle Gather(const float (&flip)[4], bool stormy, bool occlusion);
    // The settings of the air and the clouds in the picture, for whichever pass puts them there
    void SetAir(bool stormy, bool occlusion);
    void DestroyTargets();
    void FullScreen(bgfx::ViewId view, bgfx::ProgramHandle program, uint64_t state);

    Settings m_settings;
    bgfx::ProgramHandle m_bright = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_down = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_up = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_final = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_lumProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_avgProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_adaptProgram = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sAdapt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAdapt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAdaptRate = BGFX_INVALID_HANDLE;
    // Ambient occlusion
    bgfx::ProgramHandle m_aoProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_aoBlurProgram = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sAo = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoProj = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoInvProj = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoFog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSun = BGFX_INVALID_HANDLE;
    // The air thick with weather
    bgfx::UniformHandle m_sDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sAirNoise = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_airNoise = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAir = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWaterline = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWaterlineColour = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAirColour = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAirAt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAirView = BGFX_INVALID_HANDLE;
    // The cloud deck's (Settings::cloud...)
    bgfx::UniformHandle m_uCloud = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudSun = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudLight = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudAmbient = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudAt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudRing = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_sceneDepth = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_marks = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_ao = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_aoColor = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_aoBlur = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_aoBlurColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sScene = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sBloom = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTexel = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTone = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLens = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMood = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFlip = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFire = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uVisor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uVisorMove = BGFX_INVALID_HANDLE;
    // Weather in the distance
    bgfx::TextureHandle DrawInAir(bgfx::ProgramHandle program, const glm::vec4 (&values)[8], const std::array<glm::vec4, 16>& amounts, float rolled);
    bgfx::ProgramHandle m_shaftProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_stormProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_stormUpProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_stormSmoothProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_stormOnProgram = BGFX_INVALID_HANDLE;
    std::array<bgfx::UniformHandle, 9> m_uStorm{};
    Air m_air;
    bgfx::ProgramHandle m_beamProgram = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBeams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBeamHow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBeamEye = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_storm = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_stormColor = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_stormSmooth = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_stormSmoothColor = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_stormUp = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_stormUpColor = BGFX_INVALID_HANDLE;
    bool m_stormDrawn = false;
    bgfx::UniformHandle m_sStorm = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uStormOn = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_copyProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_composeProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_resolveProgram = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTaa = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTaaPast = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uTaaCarried = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_solid = BGFX_INVALID_HANDLE; // the scene before what is seen through
    bgfx::TextureHandle m_solidColor = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_composed = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_composedColor = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, 2> m_gathered{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::array<bgfx::TextureHandle, 2> m_gatheredColor{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    int m_gatheredNow = 0;
    bool m_gatheredFresh = true;
    uint32_t m_frame = 0;
    // The last frame's
    glm::mat4 m_wasView{1.0f};
    glm::mat4 m_wasProjection{1.0f};
    glm::vec3 m_wasEye{0.0f};
    bgfx::VertexBufferHandle m_triangle = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout m_layout;

    bgfx::FrameBufferHandle m_scene = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_sceneColor = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, kBloomLevels> m_bloom{};
    std::array<bgfx::TextureHandle, kBloomLevels> m_bloomColor{};
    std::array<int, kBloomLevels> m_bloomWidth{};
    std::array<int, kBloomLevels> m_bloomHeight{};
    int m_windowWidth = 0;
    int m_windowHeight = 0;
    int m_width = 0;
    int m_height = 0;
    int m_msaa = -1;
    bgfx::FrameBufferHandle m_lum = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_lumColor = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_avg = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_avgColor = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, 2> m_adapt{};
    std::array<bgfx::TextureHandle, 2> m_adaptColor{};
    int m_adaptCurrent = 0;
    bool m_adaptFresh = true;
    bgfx::TextureHandle m_readback = BGFX_INVALID_HANDLE;
    float m_readValue = 0.0f;
    int m_readIn = 0;
    bool m_reading = false;
    float m_measured = 0.0f;
    bool m_measureWanted = false;
};

} // namespace pred
