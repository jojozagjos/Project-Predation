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

// Drawn geometry attached to an entity.
struct MeshRenderer
{
    MeshHandle mesh;
    Material material;
    bool visible = true;
    bool castsShadow = true;
    // And in the sun's far map, coarse as it is: not a craft in flight, a great dark blot on the land under it.
    bool castsFarShadow = true;
    // In the world, but not to be drawn from the camera's own point of view.
    //
    // This is the player's head in first person. It is not absent -- it is over the eye, and its
    // shadow on the ground in front of you is the only part of your own head you can ever see. Made
    // invisible instead, the head vanishes from that shadow and the character is decapitated in the
    // one view where anybody would notice.
    bool hiddenFromCamera = false;
    // Whether this blocks the sky, as opposed to the sun.
    //
    // The sky map answers "is there a roof over this", which is a question about the building. A
    // person standing on open ground does block the sky above the patch they are standing on, and
    // putting them in the map is therefore correct and looks wrong: they get a soft round shadow
    // underneath them as well as the sharp one the sun casts, and two shadows from one body reads
    // as a fault however defensible it is. Static level geometry blocks the sky; things that walk
    // about do not.
    bool blocksSky = true;
    // Part of the level: walls, floors, doors, fixtures -- what a lamp's shadow, drawn once and kept, is
    // drawn from. Not people, creatures, the gun in somebody's hands or anything dropped: their shadows
    // would be left behind on the floor when they moved on.
    bool levelGeometry = false;
    // Drawn however far off it is, past the draw region (SceneRenderer::SetDrawRegion): a ship flying off into the distance.
    bool farVisible = false;
    // Drawn even inside a place not drawn (SceneRenderer::SetHiddenRegions): the ship's outside, filmed standing where its inside is
    // and its inside hidden.
    bool ignoresHiddenRegions = false;
    // Not drawn past this far from the camera (0: however far): the pebbles on the ground, each a few centimetres, which past a
    // few tens of metres are under a pixel and were half a million triangles drawn every frame.
    float drawDistance = 0.0f;
};

// A light that has a place, as opposed to the sun, which only has a direction.
//
// One shape covers both a bulb and a torch: a point light is a spot whose cone is the whole sphere.
// Two kinds would mean two loops in the shader and two lists here, to say the same thing twice.
struct PunctualLight
{
    glm::vec3 position{0.0f};
    // Where it points. Ignored when the cone is wide open.
    glm::vec3 direction{0.0f, -1.0f, 0.0f};
    glm::vec3 color{1.0f};
    // Brightness at the source. Falls off with the square of the distance, cut off at `range`.
    float intensity = 0.0f;
    float range = 10.0f;
    // The cone, in degrees from the axis. Full brightness within the inner angle, fading to nothing
    // at the outer one. 180 makes it a bulb.
    float innerAngle = 18.0f;
    float outerAngle = 30.0f;
    // How big the source is, in metres.
    //
    // Nothing is a mathematical point, and treating a light as one is what blows out everything near
    // it: the inverse square of a tenth of a metre is a hundred. Inside this radius the brightness
    // stops climbing, which is what a source of a real size does. It is the difference between a
    // torch and a flashbulb pressed against whatever is in front of it -- and with the torch on the
    // eye, what is in front of it is the player's own weapon.
    float sourceRadius = 0.6f;
    // The room it is in, when it has one: nothing outside this box is lit by it. Lamps cast no shadows,
    // so without it a lamp lights the far side of every wall within its range -- the next room, the
    // floor above. A box is exact for a room that is a box, which most are.
    bool bounded = false;
    glm::vec3 boundsMin{0.0f};
    glm::vec3 boundsMax{0.0f};
    // A lamp that stays where it is, and so can have a shadow of its own drawn once and kept (see
    // LampShadows): which lamp, as a number that is the same from frame to frame. None is zero. With its
    // shadow ready, the box above is not needed and is ignored.
    uint32_t shadowKey = 0;
    // Light standing in for part of another lamp's -- its share through a doorway, round a corner --
    // while that lamp has no shadow. Dropped once the lamp it stands in for has one.
    uint32_t fallbackFor = 0;
    // How much of its light has bounced round its room before it arrives, lighting from every direction what the fitting does not
    // face (the ceiling over a downlight, a corner behind it). Out of doors there is no room to bounce it back: none.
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
    // The haze thinning with height (a scale height, metres; 0 the same at every height): from up high the air between the eye and
    // the ground below is thinner than along the ground, so it is seen much further -- a site from a shuttle coming down to it.
    float fogHeight = 0.0f;
    // Mist lying in the low ground: the height of its top (world y) and how thick it is (0: none). What lies under its top is lost
    // in it the further off it is, the deeper under it and the more of the way to it runs through it.
    float mistTop = -1.0e9f;
    float mistAmount = 0.0f;
    // The wind where the eye is, metres a second along x and z, and a clock it gusts by: what plants sway with (leaves,
    // grass -- anything cut out, Material::cutout).
    glm::vec2 wind{0.0f};
    // How far the eye is out in the open air (0 in a building or a cabin, 1 outside, between in a doorway): the distance fog
    // then fogs everything, roofed or not, since the air between is the open air's.
    float eyeOutdoors = 1.0f;
    // How far the eye is in something thicker than air -- under water (0 to 1): what lies between it and anything is that, and
    // fogs everything in the distance fog's colour whatever is over it, in a building as much as out of one.
    float eyeInMedium = 0.0f;
    // And whether what is behind everything is that fog, not a sky: under water, or looking out of a room on the sea's floor.
    bool fogBehind = false;
    // How thick the air is with what the weather fills it with (0 to 1): the sky drawn as the haze, its sun, stars and the
    // bodies in it dimmed behind it.
    float skyHaze = 0.0f;
    // How much of the air is still over the eye (1 on the ground, 0 out in space): high over a world -- the shuttle coming down
    // or going back up -- the sky overhead darkening towards space, its stars, its sun's disc and the worlds in it showing.
    float skyAbove = 1.0f;
    // How wet what is out under the sky is (0 to 1) -- darker, glossier, puddles on the flat -- and how much snow lies on
    // what faces up (0 to 1). Only where the sky reaches it.
    float wetness = 0.0f;
    float snowCover = 0.0f;
    // And a shelter that came down after the weather had begun -- the shuttle: where (x and z) and how far round it reaches
    // (radius 0: none), and how wet and snowed on the ground under it was when it came down, which it has kept since.
    glm::vec3 shelter{0.0f};
    float shelterWet = 0.0f;
    float shelterSnow = 0.0f;
    // The level of open water at the site (none: far below), for the ground along its edge wet and under it darkened.
    float waterLevel = -1.0e9f;
    // And its clock, seconds (the campaign's, so everybody's waves are the same): the wash running up a shore and back.
    float waterClock = 0.0f;
    // Whether it wets what is along it (water, acid: 1; lava: 0), and washes up it as well (the sea: 2; a lake lies still).
    float waterWets = 1.0f;
    // How far the day's light reaches down through it, metres for it to fall to a third: a lake's, murky, a couple; the open sea's far further.
    float waterReach = 2.0f;
    // The prints pressed into soft ground near the eye, for the ground to be drawn with them (Footprints), the nearest
    // first: two to each -- where its middle is (xyz) and how plain it still is (w, 0 to 1, as it fills in); then which way
    // its toe points (x, z on the ground) and 1 for a left foot, -1 for a right (z).
    static constexpr int kPrints = 96;
    glm::vec4 prints[kPrints * 2]{};
    int printCount = 0;
    // The sky's clouds over a world with air: how much of it they cover (0 clear, 1 overcast) and how dark and heavy they are
    // (0 white, 1 a storm's); drifting with `wind` by `windClock`.
    // How hazy the air the eye is in is, for light to show in it (the torch's beam): clean air nought, a sandstorm or a fog
    // over one.
    float airHaze = 0.03f;
    float cloudCover = 0.0f;
    float cloudDark = 0.0f;
    // A deck of 3D cloud over a site (drawn by the post pass through the depth: PostProcess::Settings::cloud...): its underside
    // and top (heights), how much of the sky it covers (0: none) and how thick it is.
    float deckBase = 1100.0f;
    float deckTop = 1900.0f;
    float deckCover = 0.0f;
    float deckDensity = 0.006f;
    // The shadow of the deck drawn over the place, on whatever is under it (cloud_deck.sh): x its underside, y its top (world heights),
    // z how much of the sky it covers (0: no deck drawn, no shadow), w how far the wind has carried it (metres).
    glm::vec4 deckShadow{0.0f};
    // Lightning this frame: how bright its flash is (0 none; above 1 near and at its peak), lighting everything under the
    // sky and the clouds from inside; and the bolt itself, which way round the horizon it is (radians, as yaw), how high it
    // reaches up the sky (the sine of its top's elevation), its own seed for its shape, and how bright it is now.
    float lightning = 0.0f;
    glm::vec4 bolt{0.0f};
    float windClock = 0.0f;

    // Out in space: how many of the stars show (0 none, 1 all), and a planet hung in the sky -- which way its middle
    // is, how big it looks (radians from its middle to its edge; 0 for none), and how it looks (its ground, seas,
    // ice, cloud and air, as the system map draws it). Drawn in the sky, so it is infinitely far away: it never meets
    // the far plane and nothing can walk towards it.
    float stars = 0.0f;
    // How the stars (and the galaxy and the nebula behind them) lie from here: a world direction turned into the sky's own. Out in
    // space, the ship's attitude in its system -- so as the ship turns, going round an orbit or setting out, the stars go round
    // the windows with the worlds and the sun rather than staying painted on the glass. Unturned on the ground.
    glm::mat3 starTurn{1.0f};
    // A point on the ground the land fades away round, this much (0 to 1): the land made round a site fading at its rim -- left out
    // more and more, so the world it sits on is seen through it -- seen from high up coming down to it.
    glm::vec3 fogFrom{0.0f};
    float fogFromAmount = 0.0f;
    // And how far out from that point the land is all gone (begun at three fifths of it).
    float fogFromReach = 11000.0f;
    // The land the site's comes round to at its rim, and the world under it (DrawSiteGlobe) goes on with to the horizon (far_land.sh):
    // how much of its pattern of woods, open and bare ground there is (0: none -- the sea, or no land made round the eye), and the
    // site's own offset into that pattern (x, z).
    float farLand = 0.0f;
    glm::vec2 farOffset{0.0f};
    // That land's own colour on average, lit, before the air it is seen through; and that air's, as bright as the sky is low over the
    // horizon, which all of it goes to with the distance (w: how much there is -- none without air). One horizon: the land, the world
    // past it and the sky meet in the same colour.
    glm::vec3 farColor{0.1f};
    glm::vec4 farHaze{0.0f};
    // And a nebula of the system's own over its stars, faint: its colour, how much of it there is (0 none), and where it lies
    // (a seed for its shape).
    glm::vec3 nebulaColor{0.5f, 0.3f, 0.6f};
    float nebula = 0.0f;
    float nebulaSeed = 0.0f;
    // How much of the sun the sky itself draws (its glow, or out in space its disc and rays): 0 when something else
    // draws it, as the system map draws its star.
    float skySun = 1.0f;
    // A second sun (a system's companion star: StarSystem::companion): which way it is (xyz) and how big on the sky (w, radians; 0
    // none); its colour (rgb) and how bright against the first (w).
    glm::vec4 secondSun{0.0f};
    glm::vec4 secondSunColor{0.0f};
    // How big the sun's disc is, radians from its middle to its edge: from how big the star is and how far (the Sun's from
    // the Earth, 0.0047, where nothing says): its disc in space, and how tight its glow is through air.
    float sunDisc = 0.0047f;
    // Where the sky draws its star, and lights the worlds hung in it, from -- when that is not where the light on the ground
    // comes from (at night a moon or a planet overhead lights it, the star below the horizon): zero for the same.
    glm::vec3 skySunDirection{0.0f};
    // The air the sky is seen through, on a world (0 none: space, or a world without any) and its colour. With air, a night
    // sky is still a sky -- dark blue, a faint glow along the horizon, its stars dimmed low down -- not space.
    float skyAir = 0.0f;
    glm::vec3 skyAirColor{0.35f, 0.55f, 0.95f};
    glm::vec3 planetDirection{0.0f, -1.0f, 0.0f};
    float planetRadius = 0.0f;
    // How far under the level the horizon is from where the eye is (the sine of the angle): over a world's ground, the higher the
    // further, as it curves away. The sky's own horizon put there, where its ground ends.
    float horizonDip = 0.0f;
    // Which way is up in it, for its horizon: the world's, but coming down to a world in a craft turned some way of its own.
    glm::vec3 skyUp{0.0f, 1.0f, 0.0f};
    // The rings of the world underfoot, seen from its ground: xyz = its pole over the place (the sky's frame), w = 1 when it has
    // rings to see (their size and colour in `planet`, as a near planet's are).
    glm::vec4 ownRings{0.0f};
    PlanetLook planet = PlanetLook::Plain({0.8f, 0.84f, 0.9f}, 0.0f);
    // And the rest of a system, further off: up to kSkyBodies more planets and moons, each a lit disc -- which way it is
    // and how big it looks (xyz, w radians; 0 for none), then its colour and how much air glows at its edge.
    static constexpr int kSkyBodies = 12;
    glm::vec4 skyBodies[kSkyBodies * 2]{};
    // And how warm that glow is: 0 the blue of daylight scattered, 1 the amber of a sun low behind it.
    float planetAirWarm = 0.0f;

    // The lights of the moment -- a torch, a muzzle flash -- which every surface considers. The first
    // is the one with a shadow map, and the game puts whichever matters most at the eye there.
    std::array<PunctualLight, kMaxPunctualLights> lights{};
    // And the lights that belong to the place: lamps, fittings, the red of an emergency light. Any
    // number of them. Each surface is lit by the ones that reach it, the strongest first, up to the
    // slots left after the lights above -- which is what lets a building have a lamp in every room.
    std::vector<PunctualLight> sceneLights;

    // How the picture is developed, rather than what is in it.
    //
    // Both belong to the viewer rather than the scene: a monitor that crushes its low end makes a
    // dark game unplayable, and the answer to that is not to light the game brighter for everybody.
    float exposure = 1.0f;
    float contrast = 1.0f;
};

// Entity storage plus the components the renderer needs.
//
// Components live in arrays indexed by the entity's slot, using std::optional for presence. That is
// deliberately simple rather than a packed archetype store: at the scale this game runs (hundreds of
// entities, one creature) it is fast enough, trivially debuggable, and easy to replace later without
// changing this interface.
class Scene
{
public:
    Entity Create(std::string name = {});
    // Every entity made from here on also written into this list, until it is set back to nothing: what a caller makes in a
    // run of calls it did not write, to be destroyed together later (PredationGame::BuildShipControls).
    void Record(std::vector<Entity>* into) { m_record = into; }
    void Destroy(Entity entity);
    void Clear();

    bool IsAlive(Entity entity) const;
    size_t EntityCount() const { return m_aliveCount; }
    size_t Capacity() const { return m_slots.size(); }

    const std::string& Name(Entity entity) const;
    void SetName(Entity entity, std::string name);

    Transform* GetTransform(Entity entity);
    const Transform* GetTransform(Entity entity) const;

    void SetMeshRenderer(Entity entity, const MeshRenderer& renderer);
    MeshRenderer* GetMeshRenderer(Entity entity);
    const MeshRenderer* GetMeshRenderer(Entity entity) const;
    void RemoveMeshRenderer(Entity entity);

    // Convenience: create an entity with a transform and a mesh in one call.
    Entity CreateMeshEntity(std::string name, const Transform& transform, MeshHandle mesh,
                            const Material& material);

    // Which of three sets to walk. They differ only in what they leave out, but they leave out
    // different things and getting one of them wrong is invisible in a still and obvious in motion.
    enum class Pass : uint8_t
    {
        Camera,     // what the player sees directly: everything but their own head
        Shadow,     // what blocks light: everything that casts, head included
        Reflection  // what a mirror sees: everything, because a mirror is not the camera
    };

    // Visits every alive entity the camera should draw.
    template <typename Fn>
    void ForEachMeshRenderer(Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Camera);
    }

    // And every one that should be in a shadow map, which is not the same set: a thing can be kept
    // out of the camera's view and still block light. See MeshRenderer::hiddenFromCamera.
    template <typename Fn>
    void ForEachShadowCaster(Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Shadow);
    }

    // And every one a mirror should show, which is a third set again.
    //
    // `hiddenFromCamera` means "not from the camera's own point of view", and a mirror is precisely
    // not that point of view: it is looking back at the player from across the room. Using the
    // camera's set here decapitates anybody who looks in a mirror, which is the same bug the head
    // has already had once in its shadow and would read as the reflection being broken.
    template <typename Fn>
    void ForEachReflected(Fn&& fn) const
    {
        ForEachRenderable(std::forward<Fn>(fn), Pass::Reflection);
    }

    Environment& GetEnvironment() { return m_environment; }
    const Environment& GetEnvironment() const { return m_environment; }

private:
    template <typename Fn>
    void ForEachRenderable(Fn&& fn, Pass pass) const
    {
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_slots.size()); ++i)
        {
            if (!m_slots[i].alive || !m_meshRenderers[i].has_value())
            {
                continue;
            }
            const MeshRenderer& renderer = *m_meshRenderers[i];
            if (!renderer.visible)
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
