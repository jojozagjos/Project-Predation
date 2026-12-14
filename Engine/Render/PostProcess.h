#pragma once

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>

namespace pred
{

class ShaderLibrary;

// What happens to the picture after the scene is drawn and before it reaches the screen.
//
// The scene is drawn into a target of its own in linear light, unexposed -- values above one allowed,
// which is what a lamp is -- and this finishes it: the bright parts glow (bloom, from a chain of ever
// smaller copies), then exposure, the filmic curve, gamma and contrast, a colour grade, a vignette, a
// film grain, and, driven by the game, fear: the edges closing in
// and the colour draining, in time with a pulse.
//
// Before this existed all of that but the glow was done at the end of every surface's own shader,
// which left nothing to glow from and no screen to vignette.
class PostProcess
{
public:
    struct Settings
    {
        bool enabled = true;
        float exposure = 1.0f;
        float contrast = 1.0f;
        float bloom = 0.6f;          // how much of the glow is added
        float bloomThreshold = 0.9f; // how bright, once exposed, something has to be to glow
        float saturation = 0.85f;
        float vignette = 0.35f;
        bool antialias = true;       // edges smoothed (FXAA) as the picture is finished
        float grain = 0.035f;
        float fear = 0.0f;           // 0 to 1, set by the game
        float flash = 0.0f;          // 0 to 1: the picture washed red, for a moment
        // The eye adapting to how bright the picture is (fs_post_adapt): how far it brings the picture back towards the
        // brightness it is set for (0 not at all, 1 all the way), that brightness, and how much darker and brighter that can
        // make it at most; and the seconds since last frame, which it adapts over.
        float adapt = 0.25f;
        float adaptReference = 0.11f;
        float adaptDarker = 0.7f;
        float adaptBrighter = 1.4f;
        float deltaSeconds = 1.0f / 60.0f;
        float coldShadows = 1.0f;
        float warmHighlights = 1.0f;
        // How much the shut-in parts of the picture are darkened -- corners, under things, the ground at a boot -- by how much
        // of the open world round them other surfaces take up (ambient occlusion, fs_post_ao; 0 off), out to how far round
        // (metres); and the picture's projection, to find where each of its points is. Only without multisampling.
        float ambientOcclusion = 0.7f;
        float occlusionRadius = 0.6f;
        // Where the fog starts and is all fog (Environment): the occlusion fades into it as the picture does -- laid on after
        // the fog, it showed through it from any distance, under water most of all.
        float fogStart = 1.0e9f;
        float fogEnd = 2.0e9f;
        glm::mat4 projection{1.0f};
        // Where the sun is in the picture (x, y as the projection has it, -1 to 1; z = 1 when it is ahead of the eye) and how
        // much it flares in the lens (fs_post_final; 0 none).
        glm::vec3 sunAhead{0.0f};
        float lensFlare = 0.35f;
        // The air thick with weather round the eye -- a sandstorm's dust, a blizzard's snow (Weather::Air): how thick at the
        // thickest (a share of the light it takes each metre; 0 clear), the colour it is lit, where the eye is in its clouds
        // (where it is, less how far they have rolled), how high the eye is over the ground (thickest low down), and the
        // view's turn (to find which way each point of the picture lies). Drawn through the depth of the picture, so only
        // without multisampling.
        float air = 0.0f;
        glm::vec3 airColour{0.0f};
        glm::vec3 airAt{0.0f};
        float airOverGround = 1.7f;
        float airFrom = 0.0f; // how far out from the eye it begins (from in a cabin looking out: past its walls)
        // A deck of cloud over a site, ray marched through the depth of the picture (fs_post_final): its underside and its top
        // (heights, metres), how much of the sky it covers (0: none, not drawn), how thick it is (a share of the light taken each
        // metre); the sun -- the way towards it, its colour and strength -- and the sky's own light in it; where the eye is, how
        // far the clouds have drifted; and the site's middle and how far its land is made round it (the deck closing over past it,
        // so from above it no edge of the land shows). Only without multisampling, as the air.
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
        // Lightning in the deck: how bright the flash is now (0 none) and which way the bolt is (yaw, radians).
        float cloudFlash = 0.0f;
        float cloudBoltYaw = 0.0f;
        // The world's radius (metres; 0 not known): the deck and the ground both curving away under the horizon, never seen past it.
        float cloudWorldRadius = 0.0f;
        // The air burning round a craft going into a world's air, seen out of its windows (fs_post_final): how hard it burns (0 none),
        // how nearly it is held closed over everything (0 to 1), and the way it flies in the picture (x, y as the projection has it,
        // -1 to 1; z = 1 when ahead of the eye) -- its tongues stream out from there. Drawn only where the picture looks out past
        // what is near the eye (the cabin), through the depth.
        float fire = 0.0f;
        float fireHold = 0.0f;
        glm::vec3 fireFrom{0.0f, 0.0f, 1.0f};
        // How far the eye is under water (0 to 1): the picture wavering a little and softened, as through water (fs_post_final).
        float underwater = 0.0f;
        // Water on the lens (0 to 1): drops bending what is behind them and running down -- coming up out of water, in rain.
        float wetLens = 0.0f;
        // Through a helmet's visor (fs_post_final): the colour of its glass and how much of it there is, how dark its rim is at the very
        // edge of the picture (0: no helmet on), and what is on the glass -- frost growing in from its edges, and its wearer's breath
        // misting it (0 to 1 each).
        glm::vec4 visorTint{1.0f, 1.0f, 1.0f, 0.0f};
        float visorRim = 0.0f;
        float visorFrost = 0.0f;
        float visorMist = 0.0f;
        // How far the helmet has shifted across the view behind the head (across and up, in halves of the picture), and how worn its glass is.
        glm::vec2 visorShift{0.0f};
        float visorWear = 0.0f;
        float visorView = 1.0f; // how wide its opening is, against the suit's own
        // At the surface of water, the eye neither in it nor out: its line across the picture (x the surface over the eye, yz its
        // slope across x and z, w 1 to draw it), the murk below it, and how far one sees in that.
        glm::vec4 waterline{0.0f};
        glm::vec3 waterlineColour{0.0f};
        float waterlineReach = 20.0f;
        glm::mat4 view{1.0f};
        // Where on the screen the finished picture goes, in pixels from the top left: all of it when the width is
        // 0, or a smaller window of it, the whole picture scaled down into it -- an editor's preview, framed exactly
        // as the game frames it.
        int outX = 0;
        int outY = 0;
        int outWidth = 0;
        int outHeight = 0;
    };

    bool Init(ShaderLibrary& shaders);
    void Shutdown();

    // Makes sure the targets match the window and the multisampling, and says where the scene should
    // be drawn: the target, or the screen when post-processing is off or unavailable.
    bgfx::FrameBufferHandle Prepare(int width, int height, int msaa);

    // Adds the passes that finish the frame onto the screen. After the scene and before the interface.
    void Apply(float seconds, bool originBottomLeft);

    Settings& GetSettings() { return m_settings; }
    // How bright the picture has been lately, as the eye has adapted to it (linear light): read back from the graphics card
    // when asked (MeasureLuminance), for tuning `adaptReference` by, and logged when it comes; nought until the first. Only
    // when asked: reading anything back from the card makes the game wait for it to finish all it has been given, and done
    // every thirty frames that was a held frame of tens of milliseconds three or four times a second.
    float MeasuredLuminance() const { return m_measured; }
    void MeasureLuminance() { m_measureWanted = true; }
    bool Active() const;

private:
    static constexpr int kBloomLevels = 5;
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
    // Ambient occlusion: its passes, the scene's depth to work it from, and what it makes, then that smoothed.
    bgfx::ProgramHandle m_aoProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_aoBlurProgram = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sAo = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoProj = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoInvProj = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAoFog = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSun = BGFX_INVALID_HANDLE;
    // The air thick with weather: the depth to draw it through, and where it is and how it looks.
    bgfx::UniformHandle m_sDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sAirNoise = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_airNoise = BGFX_INVALID_HANDLE; // the numbers AirNoise (cloud_deck.sh) is made from: worked out in the shader, a cloudy sky was half the frame
    bgfx::UniformHandle m_uAir = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWaterline = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWaterlineColour = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAirColour = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAirAt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAirView = BGFX_INVALID_HANDLE;
    // The cloud deck's (Settings::cloud...).
    bgfx::UniformHandle m_uCloud = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudSun = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudLight = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudAmbient = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudAt = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uCloudRing = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_sceneDepth = BGFX_INVALID_HANDLE;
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
    bgfx::UniformHandle m_uVisorTint = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uVisorMove = BGFX_INVALID_HANDLE;
    bgfx::VertexBufferHandle m_triangle = BGFX_INVALID_HANDLE;
    bgfx::VertexLayout m_layout;

    bgfx::FrameBufferHandle m_scene = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_sceneColor = BGFX_INVALID_HANDLE;
    std::array<bgfx::FrameBufferHandle, kBloomLevels> m_bloom{};
    std::array<bgfx::TextureHandle, kBloomLevels> m_bloomColor{};
    std::array<int, kBloomLevels> m_bloomWidth{};
    std::array<int, kBloomLevels> m_bloomHeight{};
    int m_width = 0;
    int m_height = 0;
    int m_msaa = -1;
    // The eye: the picture's brightness 64 across, then in one, then adapted to (two, last frame's and this one's, turn and
    // turn about), and somewhere to read it back from.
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
