#pragma once

#include "Engine/Render/LampShadows.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/ShadowMap.h"
#include "Engine/Render/TextureLibrary.h"

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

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

// How much occlusion costs and how forgiving it is. Everything here is in metres, because the maps
// hold metres: a bias somebody has to tune by watching for stripes is a bias nobody can reason
// about, and these are all distances with a physical meaning.
struct ShadowSettings
{
    bool sunEnabled = true;
    bool skyEnabled = true;
    // The radius around the player that the maps cover. Past it there is no occlusion at all, so
    // this is the distance at which a building stops being dark inside, and it trades directly
    // against how much world each texel is responsible for.
    float distance = 32.0f;
    // And the radius of the near one, which is where the shadows anybody looks closely at are: your
    // own, and whatever you are standing next to.
    // belongs to, or every outside wall stands in the shade of its own roof.
    float sunBias = 0.05f;
    float sunNormalOffset = 0.06f;
    float skyBias = 0.16f;
    float skyNormalOffset = 0.05f;
    // The torch. A cone light gets its own map, because it is the light the player actually aims
    // and the one whose leaking through a wall is most obvious.
    bool spotEnabled = true;
    float spotBias = 0.035f;
    float spotNormalOffset = 0.03f;
    // How wide the torch.s cone is at its far end, for working out what one of its texels covers.
    // Set when the map is fitted.
    float spotRange = 14.0f;
    // What is left of the ambient where the sky cannot reach, standing in for light that bounced
    // its way in. Zero is a void rather than a dark room: geometry outside the torch beam stops
    // existing rather than being hard to see.
    float indoorLight = 0.06f;
    // 0 draws the scene, 1 draws the sun's occlusion on its own, 2 the sky's. A debug view rather
    // than a setting: when the lighting is wrong the first question is which map is saying what.
    int debugView = 0;
};

// Draws the scene's mesh renderers with a single forward lit pass.
//
// One directional light, four punctual ones, hemispheric ambient and distance fog, with the sun and
// the sky each occluded by a depth map rendered beforehand. Post-processing beyond a tone curve
// arrives in a later milestone.
class SceneRenderer
{
public:
    struct Stats
    {
        size_t meshesSubmitted = 0;
        size_t trianglesSubmitted = 0;
        // What drew them, by its entity's name: kept only while asked for (TrianglesByName), for finding what costs the most.
        std::map<std::string, std::pair<size_t, size_t>> byName; // draws, triangles
        std::map<std::string, std::pair<size_t, size_t>> shadowsByName; // the same, into the sun's, the sky's and the torch's maps
    };
    void TrianglesByName(bool keep) { m_byName = keep; }

    bool Init(ShaderLibrary& shaders);
    // Whether the world is drawn as linear light for post-processing to finish, rather than as a
    // finished picture. Only the views that feed the screen; offscreen ones -- icons, the editor's
    // panel -- are always finished pictures.
    void SetLinearOutput(bool linear) { m_linearOutput = linear; }
    // How much dirt on the level's plain surfaces, 0 for none.
    void Shutdown();

    // Renders both depth maps, fitted around `focus`. Has to run before Draw, into lower view ids,
    // because bgfx submits views in the order of their ids and Draw reads what this writes.
    void RenderShadows(bgfx::ViewId sunView, bgfx::ViewId sunNearView, bgfx::ViewId sunFarView, bgfx::ViewId skyView, bgfx::ViewId spotView,
                       const Scene& scene, const MeshLibrary& meshes, const glm::vec3& focus);

    // Renders the world again from a camera reflected across `plane`, into a texture the mirror
    // samples. `plane` is xyz = normal, w = offset, in world space, pointing out of the mirror.
    //
    // One plane, not one per mirror. Several mirrors lying in the same plane share a reflection for
    // nothing, which is how the three panels in the test map work; mirrors in different planes need
    // a pass each and this renderer has room for one. That is a deliberate limit rather than an
    // oversight: a second pass over the whole scene is the most expensive thing in this renderer.
    void RenderReflection(bgfx::ViewId skyView, bgfx::ViewId worldView, const Scene& scene,
                          const MeshLibrary& meshes, const glm::vec4& plane,
                          const glm::mat4& cameraView, const glm::mat4& projection,
                          const glm::vec3& cameraPosition, float reach = 0.0f);
    // Turns it off for a frame, so nothing samples a stale or absent reflection.
    void NoReflection() { m_reflectionReady = false; }
    bool ReflectionAvailable() const { return m_reflectionReady; }
    // Live, so the graphics page can turn the second pass off on a machine that cannot afford it.
    bool ReflectionsEnabled() const { return m_reflections; }
    void SetReflectionsEnabled(bool enabled) { m_reflections = enabled; }
    // The sky, so the reflection pass can draw the same backdrop behind itself that the world has.
    // Held rather than passed, for the same reason the texture library is.
    void SetSky(SkyRenderer& sky) { m_sky = &sky; }

    // What the next Draw can see, as a projection times a view: anything wholly outside it is not drawn,
    // and no light that cannot reach inside it is weighed for anything that is. For the next Draw only.
    void SetCullFrustum(const glm::mat4& viewProjection);
    // For the next draw only: nothing further than `radius` from `centre` but what is marked farVisible. Out in space,
    // where the camera can see for kilometres, the places everybody else is are not in the picture.
    void SetDrawRegion(const glm::vec3& centre, float radius);
    // Places not drawn at all -- by the camera, into the shadows or a mirror -- until set again: whatever lies in these boxes
    // (min, max), each piece by the middle of its bounds. The places nobody is near: a site from the ship, an outpost from a
    // site; each with its ground, trees, grass and buildings.
    void SetHiddenRegions(std::vector<std::pair<glm::vec3, glm::vec3>> regions) { m_hiddenRegions = std::move(regions); }
    bool InHiddenRegion(const Mesh& mesh, const glm::mat4& model) const;
    // And the camera the next Draw is seen from, which lights it with clustered lamps: each surface by
    // exactly the lamps that reach its part of the view. Without it a Draw lights each piece by the dozen
    // lamps nearest that piece. For the next Draw only, like the frustum.
    void SetClusterCamera(const glm::mat4& view, const glm::mat4& projection);
    // Everything its own colour, unlit: for looking at a level rather than at its lighting.
    void SetFullbright(bool on) { m_fullbright = on; }

    // How the lamps were shared out the last clustered Draw, for the tests and the overlay.
    struct ClusterStats
    {
        size_t lights = 0;
        size_t references = 0;
        size_t busiestCell = 0;
        bool truncated = false;
    };
    const ClusterStats& LastClusterStats() const { return m_clusterStats; }

    // The grid, for the tests: cells across, cells up, depth slices, and where the slices begin and end.
    static constexpr int kClusterAcross = 16;
    static constexpr int kClusterUp = 9;
    static constexpr int kClusterSlices = 24;
    static constexpr float kClusterNear = 0.1f;
    // (Out to half a kilometre: a lit doorway seen from across a site went dark past two hundred metres -- you, 2026-11-23; FIX 725.)
    static constexpr float kClusterFar = 500.0f;
    // How many lamps the textures hold, how many references to them, and how many one cell may have.
    static constexpr int kClusterMostLights = 512;
    static constexpr int kClusterIndexRow = 256;
    static constexpr int kClusterIndexRows = 256;
    static constexpr int kClusterMostPerCell = 48;

    void Draw(bgfx::ViewId view, const Scene& scene, const MeshLibrary& meshes, const glm::vec3& cameraPosition);
    // And the marks laid on what Draw drew (Material::decal), which it leaves: over the world, into `view` (one drawn after it into the
    // same picture, its depth tested and not written, in the order things are sent to it).
    void DrawDecals(bgfx::ViewId view);
    // The glass gathered by the last Draw (Material::glass), over everything drawn before it.
    void DrawGlass(bgfx::ViewId view);

    // Draws one mesh on its own, with an environment supplied by the caller rather than a scene.
    // The item icon atlas uses this so inventory icons are the real geometry under the real shader,
    // instead of a hand-drawn 2D stand-in that has to be redrawn for every new item.
    void DrawOne(bgfx::ViewId view, const Mesh& mesh, const Material& material, const glm::mat4& model,
                 const Environment& environment, const glm::vec3& cameraPosition);

    const Stats& LastStats() const { return m_stats; }
    bool WireframeEnabled() const { return m_wireframe; }
    void SetWireframe(bool enabled) { m_wireframe = enabled; }
    // Where the textures materials name actually live. Held rather than passed to every draw call,
    // because it is one object for the life of the renderer and threading it through would touch
    // every call site to say the same thing.
    void SetTextures(const TextureLibrary& textures) { m_textures = &textures; }

    // Live, because the graphics settings reach these and the player is meant to be able to see
    // what moving them does.
    ShadowSettings& Shadows() { return m_shadowSettings; }
    // What the eye is being carried in, as it moves (nought: nothing, it stands in the world): the shadows round it go with that -- their
    // maps drawn again every frame it has moved at all, and laid out from it.
    void SetShadowAnchor(const glm::vec3& anchor) { m_shadowAnchor = anchor; }
    const ShadowSettings& Shadows() const { return m_shadowSettings; }
    bool ShadowsAvailable() const { return m_shadowsReady; }

    // The lamps' own shadows (see LampShadows): on or off, and what to draw again when something in the
    // level moves -- a door near a lamp -- or all of it changes.
    void SetLampShadowsEnabled(bool enabled) { m_lampShadowsEnabled = enabled; }
    bool LampShadowsEnabled() const { return m_lampShadowsEnabled && m_lampShadows.Ready(); }
    void InvalidateLampShadows(const glm::vec3& at, float radius) { m_lampShadows.Invalidate(at, radius); }
    void InvalidateAllLampShadows() { m_lampShadows.InvalidateAll(); }

private:
    // `withShadows` is false for the icon atlas, which draws one mesh with an environment of its
    // own and has no maps fitted to it: leaving them on would light icons through the world.
    void SetEnvironmentUniforms(const Environment& environment, const glm::vec3& cameraPosition,
                                bool withShadows);
    // `cutout`: the material, when it is cut out by its texture (Material::cutout), for its shadow to be.
    void SubmitDepth(bgfx::ViewId view, const Mesh& mesh, const glm::mat4& model,
                     const ShadowMap& map, const Material* cutout = nullptr);
    uint64_t DrawState() const;
    void SubmitMesh(bgfx::ViewId view, const Mesh& mesh, const Material& material, const glm::mat4& model,
                    uint64_t state);

    // The world's depth on its own (Renderer::kViewDepth): whether a piece is drawn there first, and drawing it. Not what is cut out
    // of its picture or grows, whose points are only known when they are shaded, nor what is a few pixels across.
    bool DepthFirst(const Material& material, bool small) const;
    void SubmitDepthFirst(const Mesh& mesh, const Material& material, const glm::mat4& model, float distance);

    bgfx::ProgramHandle m_program = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_depthProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_depthCutProgram = BGFX_INVALID_HANDLE; // the same for plants' cards (Material::cutout), cut out as they are shaded
    glm::vec4 m_windNow{0.0f};           // this picture's u_wind, u_surfaceWeather and u_cameraPosition (SubmitDepthFirst)
    glm::vec4 m_surfaceWeatherNow{0.0f};
    glm::vec4 m_cameraNow{0.0f};
    bgfx::ProgramHandle m_shadowCutProgram = BGFX_INVALID_HANDLE;
    bgfx::ProgramHandle m_decalProgram = BGFX_INVALID_HANDLE;
    // The decals Draw left for DrawDecals, and where.
    std::vector<std::pair<const Mesh*, glm::mat4>> m_decals;
    struct GlassDraw
    {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        Material material;
    };
    std::vector<GlassDraw> m_glassDraws;
    bgfx::UniformHandle m_sCutout = BGFX_INVALID_HANDLE;

    bgfx::UniformHandle m_uBaseColor = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMaterialParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uEmissive = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLightDirection = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLightColor = BGFX_INVALID_HANDLE;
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
    bgfx::UniformHandle m_uCameraPosition = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uGrade = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOutput = BGFX_INVALID_HANDLE;
    bool m_linearOutput = false;
    bool m_reflectionLinear = false;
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
    // The base colour texture. Always bound, because a material with none samples the library's
    // single white pixel and the shader then needs no branch.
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
    bgfx::UniformHandle m_uPrints = BGFX_INVALID_HANDLE;      // the footprints near the eye (Environment::prints)
    bgfx::UniformHandle m_uGroundParams = BGFX_INVALID_HANDLE; // x = how many prints; y = the water's clock (Environment::waterClock)
    const TextureLibrary* m_textures = nullptr;

    Stats m_stats;
    bool m_wireframe = false;

    // The two depth maps, and whether they could be created at all. A machine that cannot render to
    // a float target still gets a picture; it gets one with no occlusion in it.
    ShadowMap m_sunShadow;
    ShadowMap m_sunNearShadow;
    ShadowMap m_sunFarShadow;
    ShadowMap m_skyShadow;
    // And one for the brightest cone light there is, which in this game is the torch. Without it a
    // punctual light has no occlusion at all and shines through walls.
    ShadowMap m_spotShadow;
    bool m_spotShadowLit = false;
    LampShadows m_lampShadows;
    bool m_lampShadowsEnabled = true;
    bgfx::UniformHandle m_sLampShadow = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uLampShadowParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOrganic = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uOrganicBeat = BGFX_INVALID_HANDLE;
    int LampSlot(uint32_t key) const { return LampShadowsEnabled() ? m_lampShadows.SlotFor(key) : -1; }

    // The planar reflection target, and whether this frame has one in it.
    bgfx::FrameBufferHandle m_reflectionTarget = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle m_reflectionTexture = BGFX_INVALID_HANDLE;
    uint16_t m_reflectionWidth = 0;
    uint16_t m_reflectionHeight = 0;
    bool m_reflectionReady = false;
    bgfx::UniformHandle m_uClipPlane = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uReflectParams = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_sReflection = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle m_uMirrorPlane = BGFX_INVALID_HANDLE;
    glm::vec4 m_reflectionPlane{0.0f}; // the plane the reflection was drawn across: only what lies in it shows it
    bool m_reflections = true;
    SkyRenderer* m_sky = nullptr;
    ShadowSettings m_shadowSettings;
    bool m_shadowsReady = false;
    // The maps are drawn in turn, a frame each (RenderShadows), every one used as it was fitted when it was
    // last drawn -- and at once when the eye or the sun has moved far from that (a step through a hatch, a flight).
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

    // Every light that could reach something this pass, packed as the shader wants it, and chosen from
    // for each surface in SubmitMesh.
    // Floats per light as the shader reads them: six four-vectors.
    static constexpr size_t kLightStride = 24;
    struct PackedLight
    {
        float data[kLightStride] = {};
        glm::vec3 position{0.0f};
        float range = 0.0f;
        float intensity = 0.0f;
        bool pinned = false; // the shadowed slot: always first, whatever else is near
        bool bounded = false;
        glm::vec3 boundsMin{0.0f};
        glm::vec3 boundsMax{0.0f};
    };
    std::vector<PackedLight> m_packed;
    // The sides of the view the next Draw culls against (see SetCullFrustum), as planes facing in.
    glm::vec4 m_cullPlanes[5]{};
    bool m_cullEnabled = false;
    bool m_byName = false;
    bool m_regionEnabled = false;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_hiddenRegions;
    glm::vec3 m_regionCentre{0.0f};
    float m_regionRadius = 0.0f;
    bool InView(const glm::vec3& centre, float radius) const;
    std::vector<std::pair<float, size_t>> m_choice;
    // Drawing a mirror's reflection: the lamps chosen for a surface as for the part of it near the eye (the mirror shows what is
    // round the one looking in it), not for its middle -- a whole storey's floor or ceiling, one piece, had its lamps chosen for
    // the middle of the building and was left black in the mirror. (Not clustered: the grid is the camera's, not the mirror's.)
    bool m_lightsNearSet = false;
    glm::vec3 m_lightsNear{0.0f};
    void PackLights(const Environment& environment);
    void UploadLightsFor(const Mesh& mesh, const glm::mat4& model);

    // Clustered lamps (see SetClusterCamera): the camera for the next Draw, whether it has one, the three
    // textures the shader reads them from, and what is built into them each frame.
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
    bgfx::UniformHandle m_uFullbright = BGFX_INVALID_HANDLE;
    bool m_fullbright = false;
    std::vector<std::vector<uint16_t>> m_cellLights;
    std::vector<int> m_lightCells;
    std::vector<float> m_lightRows;
    std::vector<float> m_gridTexels;
    std::vector<float> m_indexTexels;
    ClusterStats m_clusterStats;
    // Shares the packed lamps out among the cells of the camera's view, and uploads it.
    void BuildClusters();
    void BindClusterTextures();

public:
    // The cells a lamp is put in: every one its sphere reaches, and, when it is kept in a box, that the box
    // reaches too. Each cell as (slice * up + row) * across + column. Static, for the tests, which check the
    // sharing out without a graphics card.
    static void ClusterCells(const glm::mat4& view, const glm::mat4& projection, const glm::vec3& centre, float radius,
                             bool bounded, const glm::vec3& boxLo, const glm::vec3& boxHi, std::vector<int>& cells);
};

} // namespace pred
