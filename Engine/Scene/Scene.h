#pragma once

#include "Engine/Render/PlanetLook.h"

#include "Engine/Core/Math.h"
#include "Engine/Render/Material.h"
#include "Engine/Render/Mesh.h"
#include "Engine/Scene/Entity.h"

#include <glm/mat3x3.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace pred
{
// Drawn geometry attached to an entity
struct MeshRenderer
{
    MeshHandle mesh;
    Material material;
    bool visible = true;
    // Made ahead of time: not drawn until the place it is part of is come to
    bool held = false;
    bool castsShadow = true;
    bool castsFarShadow = true;
    // In the sun's finest map, and in the wider one round it
    bool castsNearShadow = true;
    bool castsWideShadow = true;
    // In the world, but not to be drawn from the camera's own point of view
    bool hiddenFromCamera = false;
    // Whether this blocks the sky, as opposed to the sun
    bool blocksSky = true;
    // How much of its width does, about a place: something high up shades little of the ground under it
    float skyWidth = 1.0f;
    glm::vec3 skyAbout{0.0f};
    // Part of the level
    bool levelGeometry = false;
    // Drawn however far off it is, past the draw region (SceneRenderer::SetDrawRegion)
    bool farVisible = false;
    // Drawn even inside a place not drawn (SceneRenderer::SetHiddenRegions)
    bool ignoresHiddenRegions = false;
    // Not drawn past this far from the camera
    float drawDistance = 0.0f;
    // Indoors: not drawn past this far from an eye out of doors (SceneRenderer::SetOutOfDoors), 0 for any distance
    float outdoorDistance = 0.0f;
    // Drawn however small it looks
    bool keepSmall = false;
};

// A light that has a place, as opposed to the sun, which only has a direction
struct PunctualLight
{
    glm::vec3 position{0.0f};
    // Where it points
    glm::vec3 direction{0.0f, -1.0f, 0.0f};
    glm::vec3 color{1.0f};
    // Brightness at the source
    float intensity = 0.0f;
    float range = 10.0f;
    // The cone, in degrees from the axis
    float innerAngle = 18.0f;
    float outerAngle = 30.0f;
    // How big the source is, in metres
    float sourceRadius = 0.6f;
    // The room it is in, when it has one
    bool bounded = false;
    glm::vec3 boundsMin{0.0f};
    glm::vec3 boundsMax{0.0f};
    uint32_t shadowKey = 0;
    // A beam whose shadow has everything in it, not the level alone, from this far out of it on; nought, the level alone
    float shadowsAllFrom = 0.0f;
    // Light standing in for part of another lamp's
    uint32_t fallbackFor = 0;
    // How much of its light has bounced round its room before it arrives
    float bounce = 0.05f;
};

inline constexpr size_t kMaxPunctualLights = 12;

struct Environment
{
    glm::vec3 sunDirection{-0.35f, -0.85f, -0.4f}; // direction the light travels
    glm::vec3 sunColor{1.0f, 0.96f, 0.9f};
    float sunIntensity = 2.2f;

    glm::vec3 ambientSky{0.16f, 0.19f, 0.26f};
    glm::vec3 ambientGround{0.05f, 0.05f, 0.06f};

    glm::vec3 fogColor{0.06f, 0.07f, 0.09f};
    float fogStart = 12.0f;
    float fogEnd = 90.0f;
    // The haze thinning with height
    float fogHeight = 0.0f;
    // Mist lying in the low ground
    float mistTop = -1.0e9f;
    float mistAmount = 0.0f;
    glm::vec2 wind{0.0f};
    // How far the eye is out in the open air
    float eyeOutdoors = 1.0f;
    // How far the eye is in something thicker than air
    float eyeInMedium = 0.0f;
    // Whether what is behind everything is that fog
    bool fogBehind = false;
    // A room no daylight gets into, and how far it is shut
    glm::vec3 shutRoomLow{0.0f};
    glm::vec3 shutRoomHigh{0.0f};
    float shutRoom = 0.0f;
    // How light its walls are to what is mirrored in there
    float shutRoomLight = 0.0f;
    // How thick the air is with what the weather fills it with (0 to 1)
    float skyHaze = 0.0f;
    // How much of the air is still over the eye
    float skyAbove = 1.0f;
    // How wet what is out under the sky is (0 to 1)
    float wetness = 0.0f;
    float snowCover = 0.0f;
    // What that is made of: its colour, and 1 for snow, 0 for sand or ash
    glm::vec4 cover{0.78f, 0.8f, 0.84f, 1.0f};
    // A shelter that came down after the weather had begun
    glm::vec3 shelter{0.0f};
    float shelterWet = 0.0f;
    float shelterSnow = 0.0f;
    // What has blown in through doors and windows, in pairs: where on the floor and how much (below nothing for rain),
    // then which way in, half how wide, and how far
    static constexpr size_t kMostBlownIn = 6;
    std::array<glm::vec4, kMostBlownIn * 2> blownIn{};
    // The level of open water at the site
    float waterLevel = -1.0e9f;
    // Its clock, seconds
    float waterClock = 0.0f;
    // Whether it wets what is along it, and washes up it as well
    float waterWets = 1.0f;
    // How far the day's light reaches down through it, metres for it to fall to a third
    float waterReach = 2.0f;
    // What is pressed into soft ground (GroundMarks), if anything is: u_marks as the shader has it
    bool marked = false;
    glm::vec4 marks{0.0f};
    glm::vec4 marksTint{1.0f};
    // Who is walking through what grows: where, and how far about them it is pushed aside
    static constexpr size_t kMostWalkers = 12;
    std::array<glm::vec4, kMostWalkers> walkers{};
    size_t walkerCount = 0;
    // Whether what grows is drawn as shapes close by
    bool shapedCover = false;
    // The sky's clouds over a world with air
    float airHaze = 0.03f;
    // The light in it drawn by itself (PostProcess::DrawBeams), not with each thing it lies in front of
    bool airApart = false;
    float cloudCover = 0.0f; // how far the sky is closed over
    float cloudDark = 0.0f;
    float cloudStorm = 0.0f; // how rough and dark it is underneath
    float highCloud = 0.0f;  // the ice cloud far over all of it
    // A deck of 3D cloud over a site
    float deckBase = 1100.0f;
    float deckTop = 1900.0f;
    float deckCover = 0.0f;
    float deckDensity = 0.006f;
    // The shadow of the deck drawn over the place, on whatever is under it (cloud_deck.sh)
    glm::vec4 deckShadow{0.0f};
    // Lightning this frame
    float lightning = 0.0f;
    glm::vec4 bolt{0.0f};
    float windClock = 0.0f;
    float stormWind = 0.0f; // metres a second more, on what bends

    // Out in space
    float stars = 0.0f;
    // How the stars lie from here
    glm::mat3 starTurn{1.0f};
    // A point on the ground the land fades away round, this much (0 to 1)
    glm::vec3 fogFrom{0.0f};
    float fogFromAmount = 0.0f;
    // How far out from that point the land is all gone
    float fogFromReach = 11000.0f;
    // The land the site's comes round to at its rim
    float farLand = 0.0f;
    glm::vec2 farOffset{0.0f};
    // That land's own colour on average, lit, before the air it is seen through
    glm::vec3 farColor{0.1f};
    glm::vec4 farHaze{0.0f};
    // A nebula of the system's own over its stars, faint
    glm::vec3 nebulaColor{0.5f, 0.3f, 0.6f};
    float nebula = 0.0f;
    float nebulaSeed = 0.0f;
    // One great thing far off among them (Shaders/sky/sky_sights.sh): which way, among the stars, and how big in radians
    glm::vec4 sight{0.0f, 0.0f, -1.0f, 0.03f};
    // Which (0 none), how it is turned, a clock, its own number
    glm::vec4 sightLook{0.0f};
    // How much of the sun the sky itself draws
    float skySun = 1.0f;
    // A second sun
    glm::vec4 secondSun{0.0f};
    glm::vec4 secondSunColor{0.0f};
    // How much of the sun's light comes from the second one, by its red, green and blue
    glm::vec3 secondSunShare{0.0f};
    // How big the sun's disc is, radians from its middle to its edge
    float sunDisc = 0.0047f;
    // How much of the sun is hidden behind another world
    float eclipse = 0.0f;
    // The world over it: which way, and how big in radians, 0 with none
    glm::vec4 sunHider{0.0f};
    glm::vec3 skySunDirection{0.0f};
    // The air the sky is seen through, on a world and its colour
    float skyAir = 0.0f;
    glm::vec3 skyAirColor{0.35f, 0.55f, 0.95f};
    glm::vec3 planetDirection{0.0f, -1.0f, 0.0f};
    float planetRadius = 0.0f;
    float horizonDip = 0.0f;
    // Which way is up in it, for its horizon
    glm::vec3 skyUp{0.0f, 1.0f, 0.0f};
    // The rings of the world underfoot, seen from its ground
    glm::vec4 ownRings{0.0f};
    PlanetLook planet = PlanetLook::Plain({0.8f, 0.84f, 0.9f}, 0.0f);
    // The rest of a system, further off
    static constexpr int kSkyBodies = 12;
    glm::vec4 skyBodies[kSkyBodies * 2]{};
    float planetAirWarm = 0.0f;

    // The lights of the moment
    std::array<PunctualLight, kMaxPunctualLights> lights{};
    // The lights that belong to the place
    std::vector<PunctualLight> sceneLights;

    // How the picture is developed
    float exposure = 1.0f;
    float contrast = 1.0f;
};

// Entity storage plus the components the renderer needs
class Scene
{
public:
    Entity Create(std::string name = {});
    // Every entity made from here on also written into this list, until it is set back to nothing
    void Record(std::vector<Entity>* into) { m_record = into; }
    void Destroy(Entity entity);
    void Clear();

    bool IsAlive(Entity entity) const;
    size_t EntityCount() const { return m_aliveCount; }

    const std::string& Name(Entity entity) const;

    Transform* GetTransform(Entity entity);
    const Transform* GetTransform(Entity entity) const;

    void SetMeshRenderer(Entity entity, const MeshRenderer& renderer);
    MeshRenderer* GetMeshRenderer(Entity entity);
    const MeshRenderer* GetMeshRenderer(Entity entity) const;
    void RemoveMeshRenderer(Entity entity);

    // Convenience
    Entity CreateMeshEntity(std::string name, const Transform& transform, MeshHandle mesh,
                            const Material& material);

    // Which of three sets to walk
    enum class Pass : uint8_t
    {
        Camera,     // what the player sees directly
        Shadow,     // what blocks light
        Reflection  // what a mirror sees
    };

    // Visits every alive entity the camera should draw
    template <typename Fn>
    void ForEachMeshRenderer(Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Camera, 0, SlotCount());
    }

    // The same split up: only those in slots `begin` up to `end`, of SlotCount()
    uint32_t SlotCount() const { return static_cast<uint32_t>(m_slots.size()); }
    template <typename Fn>
    void ForEachMeshRenderer(uint32_t begin, uint32_t end, Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Camera, begin, std::min(end, SlotCount()));
    }
    template <typename Fn>
    void ForEachShadowCaster(uint32_t begin, uint32_t end, Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Shadow, begin, std::min(end, SlotCount()));
    }

    // Every one that should be in a shadow map
    template <typename Fn>
    void ForEachShadowCaster(Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Shadow, 0, SlotCount());
    }

    // Every one a mirror should show
    template <typename Fn>
    void ForEachReflected(Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Reflection, 0, SlotCount());
    }

    Environment& GetEnvironment() { return m_environment; }
    const Environment& GetEnvironment() const { return m_environment; }

private:
    template <typename Fn>
    void ForEachRenderable(Fn&& fn, Pass pass, uint32_t begin, uint32_t end) const
    {
        for (uint32_t i = begin; i < end; ++i)
        {
            if (!m_slots[i].alive || !m_meshRenderers[i].has_value())
            {
                continue;
            }
            const MeshRenderer& renderer = *m_meshRenderers[i];
            if (!renderer.visible || renderer.held)
            {
                continue;
            }
            if (pass == Pass::Shadow ? !renderer.castsShadow
                                     : pass == Pass::Camera && renderer.hiddenFromCamera)
            {
                continue;
            }
            fn(Entity{i, m_slots[i].generation}, m_transforms[i], renderer);
        }
    }

    struct Slot
    {
        uint32_t generation = 0;
        bool alive = false;
    };

    bool ResolveIndex(Entity entity, uint32_t& outIndex) const;

    std::vector<Slot> m_slots;
    std::vector<uint32_t> m_freeList;
    std::vector<Transform> m_transforms;
    std::vector<std::optional<MeshRenderer>> m_meshRenderers;
    std::vector<std::string> m_names;
    size_t m_aliveCount = 0;
    std::vector<Entity>* m_record = nullptr;

    Environment m_environment;
};

} // namespace pred
