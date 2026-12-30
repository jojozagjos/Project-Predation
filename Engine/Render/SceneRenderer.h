#pragma once

#include "Engine/Render/LampShadows.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/OcclusionBuffer.h"
#include "Engine/Render/ShadowMap.h"
#include "Engine/Render/TextureLibrary.h"
#include "Engine/Scene/Entity.h"

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <map>
#include <string>
#include <vector>

namespace pred
{
class Scene;
class MeshLibrary;
class ShaderLibrary;
class SkyRenderer;
struct Environment;
struct Material;
struct Mesh;

struct ShadowSettings
{
    bool sunEnabled = true;
    bool skyEnabled = true;
    // The radius around the player that the maps cover
    float distance = 32.0f;
    // The radius of the near one
    float sunBias = 0.05f;
    float sunNormalOffset = 0.06f;
    float skyBias = 0.16f;
    float skyNormalOffset = 0.05f;
    // The torch
    bool spotEnabled = true;
    float spotBias = 0.035f;
    float spotNormalOffset = 0.03f;
    // How wide the torch.s cone is at its far end, for working out what one of its texels covers
    float spotRange = 14.0f;
    // What is left of the ambient where the sky cannot reach
    float indoorLight = 0.06f;
    // Only the map close round the eye: from high over land the far ones' edges are seen on it
    float sunFar = 1.0f;
    // Under a roof wider than the map: where the sky comes in, x and z and how far round, nowhere past the map else
    glm::vec3 skyOnlyAt{0.0f};
    // How far the sky reaches everything, whatever its map has over it (0 to 1)
    float skyOpen = 0.0f;
    float farReach = 360.0f; // how far round the widest sun map goes, metres
    // 0 draws the scene, 1 draws the sun's occlusion on its own, 2 the sky's
    int debugView = 0;
};

// Draws the scene's mesh renderers with a single forward lit pass
class SceneRenderer
{
public:
    struct Stats
    {
        size_t meshesSubmitted = 0;
        size_t trianglesSubmitted = 0;
        // What drew them, by its entity's name
        std::map<std::string, std::pair<size_t, size_t>> byName; // draws, triangles
        std::map<std::string, std::pair<size_t, size_t>> shadowsByName;
    };
    void TrianglesByName(bool keep) { m_byName = keep; }

    bool Init(ShaderLibrary& shaders);
    // Whether the world is drawn as linear light for post-processing to finish
    void SetLinearOutput(bool linear) { m_linearOutput = linear; }
    // How big what it is drawn into is
    void SetOutputSize(int width, int height) { m_outputSize = {std::max(width, 1), std::max(height, 1)}; }
    void Shutdown();
    // A square of the map of what is pressed into soft ground (GroundMarks), `size` texels across in all
    void UpdateGroundMap(int size, int x, int y, int across, const uint16_t* texels);

    // Renders both depth maps, fitted around `focus`
    void RenderShadows(bgfx::ViewId sunView, bgfx::ViewId sunNearView, bgfx::ViewId sunFarView, bgfx::ViewId skyView, bgfx::ViewId spotView,
                       const Scene& scene, const MeshLibrary& meshes, const glm::vec3& focus);

    // Renders the world again from a camera reflected across `plane`, into a texture the mirror samples
    void RenderReflection(bgfx::ViewId skyView, bgfx::ViewId worldView, const Scene& scene,
                          const MeshLibrary& meshes, const glm::vec4& plane,
                          const glm::mat4& cameraView, const glm::mat4& projection,
                          const glm::vec3& cameraPosition, float reach = 0.0f);
    // Turns it off for a frame
    void NoReflection() { m_reflectionReady = false; }
    // Live, so the graphics page can turn the second pass off on a machine that cannot afford it
    void SetSky(SkyRenderer& sky) { m_sky = &sky; }

    // What the next Draw can see, as a projection times a view
    void SetCullFrustum(const glm::mat4& viewProjection);
    // What hides things from the next draw: filled in by the caller after its Begin
    OcclusionBuffer& Occluders()
    {
        m_occlusionSet = true;
        return m_occlusion;
    }
    // For the next draw only
    void SetDrawRegion(const glm::vec3& centre, float radius);
    // Places not drawn at all
    void SetHiddenRegions(std::vector<std::pair<glm::vec3, glm::vec3>> regions) { m_hiddenRegions = std::move(regions); }
    // Rooms not drawn, but whatever is bigger than all of them is
    void SetHiddenRooms(const glm::vec3& low, const glm::vec3& high) { m_hiddenRooms = {low, high}; }
    void ShowRooms() { m_hiddenRooms = {glm::vec3(1.0f), glm::vec3(0.0f)}; }
    bool InHiddenRegion(const glm::vec3& centre, float radius) const;
    // Nothing drawn but what stands within `radius` of here; 0 for everything
    bool OutOfReach(const glm::vec3& centre) const;
    void SetOnlyNear(const glm::vec3& centre, float radius) { m_onlyNear = glm::vec4(centre, radius); }
    // Whether the eye is out of doors, where little of a far building's inside shows (MeshRenderer::outdoorDistance)
    void SetOutOfDoors(bool out) { m_outOfDoors = out; }
    // The ground plan of the building the eye is in: another's inside shows as little as from out of doors
    void SetOwnBuilding(const glm::vec2& low, const glm::vec2& high)
    {
        m_ownLow = low;
        m_ownHigh = high;
    }
    // The camera the next Draw is seen from, which lights it with clustered lamps
    void SetClusterCamera(const glm::mat4& view, const glm::mat4& projection);
    // Everything its own colour, unlit
    void SetFullbright(bool on) { m_fullbright = on; }
    // The last picture, given back by what is smooth; invalid, none
    void SetLastPicture(bgfx::TextureHandle picture, const glm::mat4& clip, const glm::vec4& eye, const glm::vec4& depth)
    {
        m_lastPicture = picture;
        m_lastClip = clip;
        m_lastEye = eye;
        m_lastDepth = depth;
    }

    // How the lamps were shared out the last clustered Draw, for the tests and the overlay
    struct ClusterStats
    {
        size_t lights = 0;
        size_t references = 0;
        size_t busiestCell = 0;
        bool truncated = false;
    };
    const ClusterStats& LastClusterStats() const { return m_clusterStats; }

    // The grid, for the tests
    static constexpr int kClusterAcross = 24;
    static constexpr int kClusterUp = 14;
    static constexpr int kClusterSlices = 40;
    static constexpr float kClusterNear = 1.0f; // where the first slice, from the eye out, gives way to the rest
    static constexpr float kClusterFar = 500.0f;
    static constexpr int kClusterMostLights = 512;
    static constexpr int kClusterIndexRow = 256;
    static constexpr int kClusterIndexRows = 1024;
    static constexpr int kClusterMostPerCell = 160;
    static constexpr int kClusterLightTexels = 5; // what the shader reads of a lamp

    // Where the world's own views are drawn from (Renderer::DrawnFrom)
    void SetEye(const glm::vec3& eye) { m_eye = eye; }
    void Draw(bgfx::ViewId view, const Scene& scene, const MeshLibrary& meshes, const glm::vec3& cameraPosition);
    // The marks laid on what Draw drew (Material::decal), which it leaves
    void DrawDecals(bgfx::ViewId view);
    // Where marks are thrown by the picture's depth (Material::mark), or invalid and they are drawn as their meshes
    void SetMarksTarget(bgfx::FrameBufferHandle target, bgfx::TextureHandle depth)
    {
        m_marksTarget = target;
        m_marksDepth = depth;
    }
    bool ThrowsMarks() const { return bgfx::isValid(m_marksTarget) && bgfx::isValid(m_marksDepth) && bgfx::isValid(m_markProgram); }
    // The glass gathered by the last Draw (Material::glass), over everything drawn before it
    // The farthest of it first. `before`: only what has water at `water` between it and the eye, to be drawn before that water
    void DrawGlass(bgfx::ViewId view, const glm::vec3& eye, float water = -1.0e9f, bool before = false);

    // Draws one mesh on its own, with an environment supplied by the caller
    void DrawOne(bgfx::ViewId view, const Mesh& mesh, const Material& material, const glm::mat4& model,
                 const Environment& environment, const glm::vec3& cameraPosition);

    const Stats& LastStats() const { return m_stats; }
    void SetWireframe(bool enabled) { m_wireframe = enabled; }
    // How much of their detail things keep further off, 1 all that would show
    void SetDetail(float detail) { m_detail = std::clamp(detail, 0.5f, 1.0f); }
    // Where the textures materials name actually live
    void SetTextures(const TextureLibrary& textures) { m_textures = &textures; }

    ShadowSettings& Shadows() { return m_shadowSettings; }
    // What the eye is being carried in, as it moves
    void SetShadowAnchor(const glm::vec3& anchor) { m_shadowAnchor = anchor; }
    // Something as big as a ship is moving in view: every map every frame, so it is never shaded by where it was
    void SetShadowsMoving(bool moving) { m_shadowsMoving = moving; }
    // Ships flying where somebody stands, middle and radius: only the maps they are in, every frame
    void SetShadowMovers(const std::vector<glm::vec4>& movers) { m_shadowMovers = movers; }
    // The world as it is before anything seen through is drawn, for the drops on glass to bend; none for invalid
    void SetBehindGlass(bgfx::TextureHandle picture) { m_behindGlass = picture; }
    const ShadowSettings& Shadows() const { return m_shadowSettings; }

    // The lamps' own shadows (see LampShadows)
    void SetLampShadowsEnabled(bool enabled) { m_lampShadowsEnabled = enabled; }
    bool LampShadowsEnabled() const { return m_lampShadowsEnabled && m_lampShadows.Ready(); }
    void InvalidateLampShadows(const glm::vec3& at, float radius) { m_lampShadows.Invalidate(at, radius); }

private:
    void SetEnvironmentUniforms(const Environment& environment, const glm::vec3& cameraPosition,
                                bool withShadows);
    void SubmitDepth(bgfx::ViewId view, const Mesh& mesh, const glm::mat4& model,
                     const ShadowMap& map, const Material* cutout = nullptr, int level = 0);
    uint64_t DrawState() const;
    void SubmitMesh(bgfx::ViewId view, const Mesh& mesh, const Material& material, const glm::mat4& model,
                    uint64_t state, int level = 0);

    // A material as the shader is given it
    struct Look
    {
        std::array<glm::vec4, 10> values{};
        std::array<uint16_t, 6> pictures{};
        bool soft = false;
        bool operator==(const Look& other) const = default;
        uint64_t Key() const;
    };
    Look LookOf(const Mesh& mesh, const Material& material) const;
    void SetLook(const Look& look);
    void SetOutput(bool onScreen);
    void SetThing(const Look& look, const glm::mat4& model);
    // What is the same for all of them: the shadow maps, the lamps
    void BindShared();
    static uint64_t StateFor(const Material& material, uint64_t state);

    // A pane, drawn after everything solid
    struct GlassDraw
    {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        Material material;
        glm::vec3 centre{0.0f};
    };

    // One thing in view
    struct Seen
    {
        Entity entity;
        const Mesh* mesh = nullptr;
        const Material* material = nullptr;
        glm::mat4 model{1.0f};
        float away = 0.0f;
        int level = 0;
        bool depthFirst = false;
        Look look;
        uint64_t key = 0;
    };
    std::vector<Seen> m_seen;
    std::vector<uint32_t> m_order;
    void ThrowMark(const glm::mat4& model, const glm::vec4& mark);
    struct Decal
    {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        glm::vec4 mark{0.0f}; // Material::mark
    };
    // What a worker finds among its share of the scene (Draw)
    struct Found
    {
        std::vector<Seen> seen;
        // Out of sight, and never drawn yet
        std::vector<std::pair<const Mesh*, const Material*>> unready;
        std::vector<GlassDraw> glass;
        std::vector<Decal> marks;
        size_t occluded = 0;
    };
    std::vector<Found> m_found;
    void Find(const Scene& scene, const MeshLibrary& meshes, const glm::vec3& eye, bool main, uint32_t begin, uint32_t end, Found& out);
    // What casts a shadow this frame, and into which of the maps
    struct Caster
    {
        const Mesh* mesh = nullptr;
        const MeshRenderer* renderer = nullptr;
        glm::mat4 model{1.0f};
        float scale = 1.0f;
        Entity entity;
        uint8_t maps = 0;
    };
    std::vector<std::vector<Caster>> m_casters;
    void SubmitSeen(bgfx::ViewId view, uint64_t state);

    // The world's depth on its own (Renderer::kViewDepth)
    bool DepthFirst(const Material& material, bool small) const;
    void SubmitDepthFirst(const Mesh& mesh, const Material& material, const glm::mat4& model, uint32_t order, int level, bool plainAgain);

    OcclusionBuffer m_occlusion;
    bool m_occlusionSet = false;
    size_t m_occluded = 0;

    // Meshes and textures drawn once already: the graphics card takes a thing in the first time it is drawn, so what is out of sight is
    // drawn at no size a few at a time before it is seen
    bool FirstDraw(const Mesh& mesh, TextureHandle texture);
    bool Drawn(const Mesh& mesh, TextureHandle texture) const;
    std::vector<bool> m_textureDrawn;

    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_depthProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_depthCutProgram = BGFX_INVALID_HANDLE; // the same for plants' cards (Material::cutout)
    glm::vec4 m_windNow{0.0f};
    glm::vec4 m_surfaceWeatherNow{0.0f};
    glm::vec4 m_cameraNow{0.0f};
    bgfx::ProgramHandle m_shadowCutProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_decalProgram = BGFX_INVALID_HANDLE;
    std::vector<Decal> m_decals;
    bgfx::ProgramHandle m_markProgram = BGFX_INVALID_HANDLE;
    bgfx::FrameBufferHandle m_marksTarget = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_marksDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMark = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sMarkDepth = BGFX_INVALID_HANDLE;
    std::vector<GlassDraw> m_glassDraws;
    bgfx::UniformHandle m_sCutout = BGFX_INVALID_HANDLE;

    bgfx::UniformHandle m_uBaseColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMaterialParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uEmissive = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLightDirection = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLightColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSecondSun = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSecondShare = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAmbientSky = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uAmbientGround = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFogColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFogFrom = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFarLand = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFarColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFarHaze = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uDeck = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFogParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMist = BGFX_INVALID_HANDLE;       // Environment::mistTop, mistAmount
    bgfx::UniformHandle m_uOwnBuilding = BGFX_INVALID_HANDLE; // SetOwnBuilding
    bgfx::UniformHandle m_uShutRoom = BGFX_INVALID_HANDLE;   // Environment::shutRoom
    bgfx::UniformHandle m_uCameraPosition = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uGrade = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOutput = BGFX_INVALID_HANDLE;
    bool m_linearOutput = false;
    glm::ivec2 m_outputSize{1, 1};
    bool m_reflectionLinear = false;
    bgfx::TextureHandle m_lastPicture = BGFX_INVALID_HANDLE;
    glm::mat4 m_lastClip{1.0f};
    glm::vec4 m_lastEye{0.0f};
    glm::vec4 m_lastDepth{0.0f};
    glm::vec4 m_reflectNow{0.0f};
    bgfx::UniformHandle m_uWasClip = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWasEye = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWasDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLights = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunShadowMtx = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunShadowAxis = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSkyShadowMtx = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSkyShadowAxis = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSkyShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSpotShadowMtx = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSpotShadowAxis = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSpotShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uShadowTexelWorld = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSunShadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunNearShadowMtx = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunNearShadowAxis = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunNearShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSunNearShadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunFarShadowMtx = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunFarShadowAxis = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunFarShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSunFarShadowTexel = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSunFarShadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSkyShadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSpotShadow = BGFX_INVALID_HANDLE;
    // The base colour texture
    bgfx::UniformHandle m_sBaseColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sNormalMap = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSurfaceParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSteepColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sSteepNormal = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sBlendColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sBlendNormal = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBlendParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBlendShape = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSteepParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWearParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWind = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uSurfaceWeather = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uShelter = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uBlown = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMarks = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uWalkers = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uGroundParams = BGFX_INVALID_HANDLE; // x = 1 with anything pressed into the ground
    bgfx::TextureHandle m_marksTexture = BGFX_INVALID_HANDLE;
    std::array<glm::vec4, 3> m_marksNow{};
    std::array<glm::vec4, 1 + Environment::kMostWalkers> m_walkersNow{};
    glm::vec4 m_groundParamsNow{0.0f};
    const TextureLibrary* m_textures = nullptr;

    Stats m_stats;
    bool m_wireframe = false;

    // The two depth maps, and whether they could be created at all
    ShadowMap m_sunShadow;
    ShadowMap m_sunNearShadow;
    ShadowMap m_sunFarShadow;
    ShadowMap m_skyShadow;
    // One for the brightest cone light there is, which in this game is the torch
    ShadowMap m_spotShadow;
    bool m_spotShadowLit = false;
    LampShadows m_lampShadows;
    bool m_lampShadowsEnabled = true;
    bgfx::UniformHandle m_sLampShadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLampShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOrganic = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOrganicBeat = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uViewOrigin = BGFX_INVALID_HANDLE;
    glm::vec3 m_eye{0.0f};
    // A thing's place, for a view drawn from the eye
    void PlaceFrom(bgfx::ViewId view, const glm::mat4& model);
    int LampSlot(uint32_t key) const { return LampShadowsEnabled() ? m_lampShadows.SlotFor(key) : -1; }

    // The planar reflection target, and whether this frame has one in it
    bgfx::FrameBufferHandle m_reflectionTarget = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_reflectionTexture = BGFX_INVALID_HANDLE;
    uint16_t m_reflectionWidth = 0;
    uint16_t m_reflectionHeight = 0;
    bool m_reflectionReady = false;
    bgfx::UniformHandle m_uClipPlane = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uReflectParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sReflection = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMirrorPlane = BGFX_INVALID_HANDLE;
    glm::vec4 m_reflectionPlane{0.0f}; // the plane the reflection was drawn across
    bool m_reflections = true;
    SkyRenderer* m_sky = nullptr;
    ShadowSettings m_shadowSettings;
    bool m_shadowsReady = false;
    // The maps are drawn in turn, a frame each (RenderShadows)
    struct MapDrawn
    {
        glm::vec3 focus{0.0f};
        glm::vec3 direction{0.0f};
        glm::vec3 anchor{0.0f};
        float distance = 0.0f;
        bool drawn = false;
    };
    MapDrawn m_sunDrawn;
    MapDrawn m_sunNearDrawn;
    MapDrawn m_sunFarDrawn;
    MapDrawn m_skyDrawn;
    uint32_t m_shadowTurn = 0;
    glm::vec3 m_shadowAnchor{0.0f};
    bool m_shadowsMoving = false;
    std::vector<glm::vec4> m_shadowMovers;
    bgfx::TextureHandle m_behindGlass = BGFX_INVALID_HANDLE;

    // Every light that could reach something this pass, packed as the shader wants it
    static constexpr size_t kLightStride = 24;
    struct PackedLight
    {
        float data[kLightStride] = {};
        glm::vec3 position{0.0f};
        float range = 0.0f;
        float intensity = 0.0f;
        bool pinned = false; // the shadowed slot
        bool bounded = false;
        glm::vec3 boundsMin{0.0f};
        glm::vec3 boundsMax{0.0f};
    };
    std::vector<PackedLight> m_packed;
    // The sides of the view the next Draw culls against (see SetCullFrustum), as planes facing in
    glm::vec4 m_cullPlanes[5]{};
    bool m_cullEnabled = false;
    bool m_byName = false;
    bool m_regionEnabled = false;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_hiddenRegions;
    std::pair<glm::vec3, glm::vec3> m_hiddenRooms{glm::vec3(1.0f), glm::vec3(0.0f)};
    glm::vec4 m_onlyNear{0.0f};
    bool m_outOfDoors = false;
    glm::vec2 m_ownLow{-1.0e9f};
    glm::vec2 m_ownHigh{1.0e9f};
    float m_pixelsARadian = 0.0f; // of the picture, up its middle
    float m_detail = 1.0f;
    // How much of the usual distances the settings leave
    float Reach() const;
    bool TooFarIndoors(const MeshRenderer& renderer, const glm::vec3& centre, float radius, const glm::vec3& eye) const;
    // Where each entity is as a sphere, worked out again when it moves or its mesh changes
    struct Placed
    {
        Transform at;
        AABB bounds;
        glm::vec3 centre{0.0f};
        float radius = 0.0f;
        bool sized = false;
        bool known = false;
    };
    const Placed& PlacedOf(Entity entity, const Transform& transform, const Mesh& mesh);
    std::vector<Placed> m_placed;
    glm::vec3 m_regionCentre{0.0f};
    float m_regionRadius = 0.0f;
    bool InView(const glm::vec3& centre, float radius) const;
    std::vector<std::pair<float, size_t>> m_choice;
    // Drawing a mirror's reflection
    bool m_lightsNearSet = false;
    glm::vec3 m_lightsNear{0.0f};
    void PackLights(const Environment& environment);
    void UploadLightsFor(const Mesh& mesh, const glm::mat4& model);

    // Clustered lamps (see SetClusterCamera)
    glm::mat4 m_clusterView{1.0f};
    glm::mat4 m_clusterProjection{1.0f};
    glm::vec3 m_clusterEye{0.0f};
    glm::vec3 m_clusterForward{0.0f, 0.0f, -1.0f};
    bool m_clusterCamera = false;
    bool m_clustered = false; // the Draw in progress is lit this way
    bgfx::TextureHandle m_lightData = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_clusterGrid = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_lightIndex = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sLightData = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sClusterGrid = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sLightIndex = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uClusterParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uClusterDepth = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uClusterForward = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uClusterViewProj = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uThing = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uFullbright = BGFX_INVALID_HANDLE;
    bool m_fullbright = false;
    // The cells of a few slices, filled on one thread
    struct ClusterLot
    {
        std::vector<int> found;
        std::vector<std::pair<uint16_t, uint16_t>> pairs; // a cell of the lot, and the row of a lamp in it
        std::vector<uint16_t> counts;                     // for each cell
        std::vector<uint32_t> starts;
        std::vector<std::array<uint16_t, 4>> references;
        uint16_t busiest = 0;
        bool full = false;
    };
    std::vector<ClusterLot> m_lots;
    std::vector<float> m_lightRows;
    std::vector<float> m_gridTexels;
    std::vector<std::array<uint16_t, 4>> m_rowReferences; // each lamp's, by its row
    std::vector<std::array<uint16_t, 4>> m_indexTexels;
    ClusterStats m_clusterStats;
    // Shares the packed lamps out among the cells of the camera's view, and uploads it
    void BuildClusters();
    void BindClusterTextures();

public:
    // A lamp as a cell lists it: where it is from the eye within 512 m to 2 cm, and which row it is with its reach rounded up
    static std::array<uint16_t, 4> PackReference(const glm::vec3& fromEye, float range, size_t row);
    // How far ahead each strip of cells can be seen, by strip
    // Which way a lamp shines and the cosine of how wide, for one that lights nothing outside its beam
    struct Beam
    {
        glm::vec3 way{0.0f, -1.0f, 0.0f};
        float cosine = -1.0f;
    };
    using ClusterDepths = std::array<float, static_cast<size_t>(kClusterAcross) * kClusterUp>;
    // The cells a lamp is put in
    static void ClusterCells(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& centre, float radius,
                             bool bounded, const glm::vec3& boxLo, const glm::vec3& boxHi, std::vector<int>& cells, int from = 0,
                             int to = kClusterSlices, const ClusterDepths* deepest = nullptr, const Beam& beam = {});
};

} // namespace pred
