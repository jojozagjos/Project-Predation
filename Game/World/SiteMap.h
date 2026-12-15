#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Engine/Scene/Scene.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/Landmark.h"
#include "Game/World/Vents.h"
#include "Game/World/Signs.h"
#include "Game/World/LevelLights.h"
#include "Game/World/Vehicles.h"
#include "Game/World/SiteFauna.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"
#include "Game/World/WorldObjects.h"
#include "Game/World/Wildlife.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace pred
{

class MeshLibrary;

// A mission site, built: SitePlan's buildings (a FacilityMap each), the ground they stand on and the rock that rises
// round it (SiteTerrain, shaped as its world's ground is), the cover and the lamps outside, and the doors, lockers and items of every building together
// for WorldObjects to put in.
//
// Rebuilt in place from a new seed, like a facility was: only the seed is ever sent.
class SiteMap
{
public:
    // How the place's outside looks: its own world's ground and rock and the shape of its ground, and what falls from its
    // sky. Set before building, the same on every machine (it comes from the world the site is on).
    struct Look
    {
        glm::vec3 ground{0.72f, 0.74f, 0.78f};
        glm::vec3 rock{0.21f, 0.2f, 0.18f};
        // What falls (a weather's particles: "snow", "rain", "dust", "ash", or "none") and how much of it, 0 to 1.
        std::string weather = "snow";
        float weatherAmount = 0.6f;
        SiteTerrain::Shape terrain = SiteTerrain::Shape::Flat;
        bool dunes = false;
        // What water lies on it: none, lakes in its low ground, the sea along one side (a coast), or all round (an island).
        SiteTerrain::Water water = SiteTerrain::Water::None;
        // And what its water is: water; lava on a volcanic world, acid on a toxic one, ice on a frozen one (solid, walked on).
        enum class Liquid : uint8_t
        {
            Water,
            Lava,
            Acid,
            Ice
        };
        Liquid liquid = Liquid::Water;
        // How far out the site is, for its organism's signs and how likely something lives here (SiteFauna): 0 home, 1 the far reaches.
        float signs = 0.0f;
        // What a test asks to live here (site_fauna), over what the site's seed draws.
        SiteFauna::Wanted fauna;
        // The texture set its ground is laid with (universe.json, a biome's site surface; Assets/Textures), tinted to its
        // colour: none, a plain colour, until the set is there.
        std::string surface = "snow_02";
        // And where it is steep (empty: the ground set, darkened to the rock's colour).
        std::string steep = "rock_cliff";
        // And a second set across the ground in patches (empty: none; Material::blendShare), coloured `blendColour`, about
        // `blendShare` of it; and all of the ground within `blendShore` metres above open water (a beach).
        std::string blend;
        glm::vec3 blendColour{0.5f};
        float blendShare = 0.0f;
        float blendShore = 0.0f;
        // Its world's biome (universe.json), for what lies about on the ground (SiteScatter).
        std::string biome = "frozen";
        // Whether its world has no air: nothing has worn its ground down, so craters lie everywhere and what weather carves
        // (arches, spires) is not there, and little lies about on it.
        bool airless = false;
        // A test's: its first building with a basement flooded whatever its world, its condition or its luck (site_flood) -- the water
        // so many metres over its lowest floor, or (-1) as it comes.
        bool flood = false;
        float floodLevel = -1.0f;
        // How warm it is there, degrees: on a cold sea (a world's pole), ice floating on it -- floes and bergs (SiteMap, FIX 791).
        float temperature = 15.0f;
        // And what its air is (universe.json atmospheres: none, thin, breathable, dense, toxic): what the suit is up against (Suit).
        std::string air = "breathable";
    };
    void SetLook(const Look& look) { m_look = look; }
    // How much of its weather is coming down just now (Look::weatherAmount): its spells come and go.
    void SetWeatherAmount(float amount) { m_look.weatherAmount = amount; }
    const Look& GetLook() const { return m_look; }

    void Build(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    // Or only the world's own ground round what `plan` has standing on it -- an outpost's, whose buildings are its own: the
    // ground (levelled under its slab, the plan's blocks), its scatter, stones and grass; no buildings, no shuttle, no lamps,
    // and the land round it to the horizon.
    void BuildFrom(const SitePlan& plan, uint16_t seed, bool groundOnly, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    void Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights);
    // All of it drawn shifted by `shift` from where it was made (the ship coming down onto an outpost's land, seen from aboard); none puts
    // it back. Only what is drawn: what is solid stays.

    bool Built() const { return m_built; }
    uint16_t Seed() const { return m_seed; }
    const SitePlan& Plan() const { return m_plan; }
    // The land made round the site at its edge (SiteTerrain::FarMesh): how high its ground is there on average, and how far out from
    // the site's middle -- where the world the site is on carries on from it (PredationGame::SiteGlobe).
    float FarRimHeight() const { return m_farRimHeight; }
    float FarRimReach() const { return m_farRimReach; }
    // The colour the land round it is painted on average (its far land's, grown over where it is): what it comes to seen from high up.
    glm::vec3 FarAverage() const { return m_farAverage; }
    const SiteTerrain& Terrain() const { return m_terrain; }
    const std::vector<Landmark::Placed>& Landmarks() const { return m_landmarks; }
    const std::vector<Vents::Vent>& GetVents() const { return m_vents; }
    // Every building's ladders, in the world: the same on every machine (PlayerController::SetLadders), and the list itself kept
    // in place as sites come and go, for the controllers holding it.
    const std::vector<Ladder>& Ladders() const { return m_ladders; }
    // And their lifts, each with its building (Lifts runs them).
    const std::vector<FacilityMap::Lift>& Lifts() const { return m_lifts; }
    const std::vector<Entity>& SignEntities() const { return m_signs; }
    // What lives here (SiteFauna): planned as the site is built, from its seed, the same on every machine. And its signs: how plain
    // they are (0 none -- nothing lives here -- to 1), and the colour they glow on the rhythm: the creature's own.
    const SiteFauna& Fauna() const { return m_fauna; }
    float SignStrength() const { return m_signStrength; }
    // And where each stands (its foot), for its slow swell with the rhythm.
    // What its ground is drawn in, and the colour painted on it at a point: for what is laid on the ground to match it (a
    // footprint).
    const Material& GroundMaterial() const { return m_groundMaterial; }
    // Which way the wind blows at a site (radians about up, from +x towards +z), from its seed: the same for its weather, its
    // plants and the drifts against its walls, on every machine.
    static float WindAngle(uint32_t seed);
    glm::vec3 GroundTint(float x, float z) const
    {
        return m_terrain.DrawnColour(x, z, m_look.ground, m_cliffColour, m_grassy ? &m_grownOver : nullptr);
    }
    const WorldObjects::Placements& Placements() const { return m_placements; }
    // Where somebody put on the site with nothing to bring them stands: off the foot of the shuttle's ramp, facing in.
    glm::vec3 Spawn() const { return m_plan.rampFoot.position + glm::vec3(0.0f, 0.5f, 0.0f); }
    float SpawnYaw() const { return m_plan.rampFoot.yaw; }
    // The shuttle on the pad: where it rests, its back to the site and its ramp down.
    VehicleProp& Shuttle() { return m_shuttle; }
    const VehicleProp& Shuttle() const { return m_shuttle; }
    CinePose ShuttleHome() const;
    // Its cabin lamp, among the site's lights (-1: none), moved with it while a cinematic flies it in.
    int ShuttleLamp() const { return m_shuttleLamp; }
    // All of it, rock included: for anything that only needs the part of the world the site is in.
    void Bounds(glm::vec3& min, glm::vec3& max) const;
    // Whether a point is on the site.
    bool Contains(const glm::vec3& at) const;
    // Over the site, the land made round it or the world past that, at any height up to space: where its sky is the one seen (a
    // shuttle coming down).
    bool Overhead(const glm::vec3& at) const;
    // Whether anything could walk there: the open ground and the foot of the rock round it, not the heights of the rock
    // (too steep for anybody), which the navigation is not built over.
    bool InReach(const glm::vec3& at) const;
    // A place on the ground kept within how far round the site anybody may go (SiteTerrain::kRoam): itself, inside it.
    glm::vec3 WithinRoam(const glm::vec3& at) const;
    // The windsock by the pad turned and filled by the wind: blowing towards `angle` (radians, from +x towards +z), `strength`
    // 0 (a calm) to 1 (full), by the clock for its twitching.
    void PoseWindsock(Scene& scene, MeshLibrary& meshes, float angle, float strength, float seconds);
    // Where its sock hangs from (nought: the site has none).
    glm::vec3 WindsockPivot() const { return m_windsockPivot; }
    // The land round the site to the horizon shown only on its own map (`there`), to an eye over it or the land round it (at any
    // height: a shuttle coming down), never from anywhere else.
    void ShowFarLand(Scene& scene, const glm::vec3& eye, bool there);
    // Its water's surface (none: no water), for the game to draw (WaterRenderer).
    MeshHandle WaterMesh() const { return m_built ? m_waterMesh : MeshHandle{}; }
    // The water standing in its flooded buildings (FacilityLayout::flooded), for the game to draw as its other water is -- but
    // still, under a roof (none: none flooded).
    MeshHandle IndoorWaterMesh() const { return m_built ? m_indoorWater : MeshHandle{}; }
    bool Flooded() const { return m_built && m_indoorWater.IsValid(); }
    // How deep the water standing in a flooded building is at (x, z), over the lowest floor there, and how high its surface
    // is: nought or less, and `surface` untouched, where there is none.
    // (`y`, where it is known: a flooded cave's water only in the cave -- not in a dry basement over it, where the eye was taken to be
    // under its water.)
    float Flood(float x, float z, float& surface, const float* y = nullptr) const;
    // The water at a point, whatever it is in: what stands in a flooded building, passage or cave (`standing`, when asked), or else the
    // site's own -- its sea, a lake, a stream: how deep it is there over whatever is under it (nought or less: none) and its surface
    // (`surface` untouched where there is none). Asked of a point, as a dry room under the sea has none in it.
    float WaterAt(const glm::vec3& at, float& surface, bool* standing = nullptr) const;
    // Whether a point is inside a building on the sea's floor, out of the sea (from the underside of its lowest floor up over its
    // roof, inside its walls where it stands).
    bool Sealed(const glm::vec3& at) const;
    // Whether a point is inside a half-fallen building (FacilityLayout::Ruin): broken open to whatever is outside -- no air of its own.
    bool InRuin(const glm::vec3& at) const;
    // Whether a place is under (or in) a building on the sea's floor, at any height: its moon pool's water there, not the sea's.
    bool UnderBuilding(float x, float z) const;
    // The grass round the eye, where the world grows it: tufts thick close by and thinner further off, out to some tens of
    // metres, made again as the eye moves on (each tuft where its patch of ground puts it, so they stay put).
    // `detail` scales how thick it is drawn (the r.grass setting: 0 none).
    void UpdateCover(Scene& scene, MeshLibrary& meshes, const glm::vec3& eye, float detail);
    // Its birds and fish (Wildlife), where they are now.
    void UpdateWildlife(Scene& scene, MeshLibrary& meshes, double clock, float dt, const glm::vec3& eye, float daylight, float storm,
                        const std::vector<glm::vec3>& shots)
    {
        if (m_built)
        {
            m_wildlife.Update(scene, meshes, clock, dt, eye, daylight, storm, shots);
        }
    }
    const Wildlife& Animals() const { return m_wildlife; }

private:
    Look m_look;
    SitePlan m_plan;
    SiteTerrain m_terrain;
    std::vector<std::unique_ptr<FacilityMap>> m_buildings;
    VehicleProp m_shuttle;
    int m_shuttleLamp = -1;
    // What stands out on the land round it (SitePlan::outlying), solid and only to be seen.
    VehicleProp m_outlying;
    VehicleProp m_outlyingDressing;
    WorldObjects::Placements m_placements;
    std::vector<Entity> m_entities;
    // The meshes it uploaded, given back when it is taken away (MeshLibrary::Release), and where they were uploaded to.
    std::vector<MeshHandle> m_meshHandles;
    MeshLibrary* m_meshLibrary = nullptr;
    Entity m_farLand;
    SiteFauna m_fauna;
    Wildlife m_wildlife;
    float m_signStrength = 0.0f;
    float m_farRimHeight = 0.0f;
    float m_farRimReach = 0.0f;
    glm::vec3 m_farAverage{0.3f};
    std::vector<Entity> m_farTrees; // in blocks, each left out when out of sight (FIX 775)
    Entity m_farScatter;
    // The landmarks of the land round it (Landmark).
    std::vector<Landmark::Placed> m_landmarks;
    // Its vents, if its world has any (Vents).
    std::vector<Vents::Vent> m_vents;
    std::vector<Ladder> m_ladders;
    std::vector<FacilityMap::Lift> m_lifts;
    // The organism's signs in it, each its own entity (Signs), for the rhythm's glow.
    std::vector<Entity> m_signs;
    bool m_groundOnly = false; // BuildFrom
    // What its meshes are named by: "site", or "outpost_ground" round the ship (BuildFrom).
    std::string m_tag = "site";
    Entity m_windsock;
    glm::vec3 m_windsockPivot{0.0f};
    MeshHandle m_windsockMesh;
    float m_windsockTurn = 0.0f;
    MeshHandle m_waterMesh;
    MeshHandle m_indoorWater;
    // Each building's flood, as SiteMap made it (FacilityLayout::flooded, floodDepth): the storey (-1 dry) and how deep.
    std::vector<std::pair<int, float>> m_floods;
    // The moon pools of its buildings on the sea's floor (FacilityLayout::moonPool): where each is (x, z) and the sea's surface in it.
    struct Pool
    {
        glm::vec2 min{0.0f};
        glm::vec2 max{0.0f};
        float surface = 0.0f;
        int building = -1;
    };
    std::vector<Pool> m_pools;
public:
    // A lockout (on the sea's floor, a way out through an airlock -- FacilityMap's vestibule built out from the wall): the box inside it,
    // its two doors (into Placements().doors: the building's own, inner, and its far one into the sea), and how full of the sea it is
    // now (0 drained, 1 full), as its doors and their cycling have it -- set by the game each frame (SetLockoutLevel); a water surface
    // of its own drawn at that level (LockoutWater, raised to it).
    struct Lockout
    {
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        size_t inner = 0;
        size_t outer = 0;
        float level = 1.0f;
        glm::vec2 inward{0.0f}; // (which way the building is, through its inner door: the doorway through the wall counted in it)
        MeshHandle water;
    };
    const std::vector<Lockout>& Lockouts() const { return m_lockouts; }
    // Every airlock built out from a way out (FacilityMap's vestibules), lockout or not: the box inside it and its two doors.
    const std::vector<Lockout>& Airlocks() const { return m_airlocks; }
    // Under a roof: in a building (SitePlan::Indoors), or in one of the airlocks built out from their walls -- out of the weather.
    bool Indoors(const glm::vec3& at, float margin = 0.0f) const;
    // Whether this is a window's pane, which light goes through.
    bool IsGlass(BodyHandle body) const;
    // Under the deck of the landing platform over the sea (a site on the sea's floor): out of the rain, as indoors is (FIX 732).
    bool UnderDeck(const glm::vec3& at, float margin = 0.0f) const;
    // What stands up through the sea -- the pad's legs: where (x, z) and how wide (radius), for the sea to break white round (fs_water).
    const std::vector<glm::vec3>& SeaPosts() const { return m_seaPosts; }
    // Every mirror in its buildings (FacilityMap::Mirrors): its middle and the way across its face.
    const std::vector<std::pair<glm::vec3, glm::vec3>>& Mirrors() const { return m_mirrors; }
    void SetLockoutLevel(size_t index, float level)
    {
        if (index < m_lockouts.size())
        {
            m_lockouts[index].level = std::clamp(level, 0.0f, 1.0f);
        }
    }

private:
    std::vector<Lockout> m_lockouts;
    std::vector<Lockout> m_airlocks;
    std::vector<glm::vec3> m_seaPosts;
    // The landing platform's deck (a site on the sea's floor): its middle, the way along it, and its top (none: no deck).
    bool m_haveDeck = false;
    glm::vec3 m_deckMiddle{0.0f};
    glm::vec2 m_deckAlong{0.0f, 1.0f};
    float m_deckTop = 0.0f;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_mirrors;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_tubeInsides; // each run's and junction's inside, min and max (Sealed, WaterAt: dry)
    // And each passage joining two of them under the ground (SitePlan::tunnels): how high the water stands in it, if it is over its
    // floor -- the height of the water in the buildings at its ends, which it lets through from one to the other (FloodTops).
    std::vector<float> m_tunnelFloods;
    // How far each building stands raised on stilts over the ground (BuildFrom), nought for one on the ground.
    std::vector<float> m_stilts;
    // How high the water stands in each building, the world's height of its surface (-1e9: dry), settled for them all at once.
    std::vector<float> FloodTops(uint32_t seed, bool cold) const;
    std::vector<BodyHandle> m_bodies;
    size_t m_firstLight = 0;
    bool m_hasLights = false;
    bool m_built = false;
    uint16_t m_seed = 0;
    // The grass round the eye (UpdateCover): tufts a square metre, its tufts' shapes and material, and what it is drawn as -- in
    // squares of ground (kCoverTile on a side), each made again on its own only when the eye has come far enough nearer it for
    // more of its tufts to be wanted, so walking never sends the whole of it to the graphics card at once (it was one mesh of a
    // third of a million corners, sent again every five metres walked: a stutter each time).
    static constexpr float kCoverTile = 32.0f;
    struct CoverTile
    {
        glm::ivec2 key{0};
        Entity entity;
        MeshHandle mesh;
        glm::vec2 madeAt{-1.0e9f}; // where the eye was (x, z) when it was last made
        float margin = 0.0f;      // how far the eye may come before it wants making again
    };
    struct CoverPiece
    {
        glm::ivec2 key{0};
        MeshData mesh;
    };
    float m_coverDensity = 0.0f;
    std::vector<MeshData> m_tufts;
    Material m_coverMaterial;
    std::vector<CoverTile> m_coverTiles;
    // The next few squares, being made on another thread; and those made, sent a couple a frame.
    std::future<std::vector<CoverPiece>> m_coverBuild;
    std::vector<CoverPiece> m_coverReady;
    MeshData CoverTileAround(glm::ivec2 key, const glm::vec2& eye, float margin, float detail) const;
    void DropCoverTile(Scene& scene, CoverTile& tile);
    float m_coverDetail = -1.0f;
    Material m_groundMaterial;
    glm::vec3 m_cliffColour{0.3f};
    glm::vec3 m_grownOver{0.3f};
    bool m_grassy = false;
};

} // namespace pred
