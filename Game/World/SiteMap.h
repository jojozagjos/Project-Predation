#pragma once

#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Render/Material.h"
#include "Engine/Scene/Scene.h"
#include "Engine/Render/OcclusionBuffer.h"
#include "Game/World/FacilityMap.h"
#include "Game/World/HangarGate.h"
#include "Game/World/ShipAdrift.h"
#include "Game/World/Landmark.h"
#include "Game/World/OutpostProps.h"
#include "Game/World/Vents.h"
#include "Game/World/Signs.h"
#include "Game/World/LevelLights.h"
#include "Game/World/Vehicles.h"
#include "Game/World/SiteFauna.h"
#include "Game/World/SitePlan.h"
#include "Game/World/SiteTerrain.h"
#include "Game/World/Spoor.h"
#include "Game/World/ThinIce.h"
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

// A mission site, built
class SiteMap
{
public:
    // How the place's outside looks
    struct Look
    {
        glm::vec3 ground{0.72f, 0.74f, 0.78f};
        glm::vec3 rock{0.21f, 0.2f, 0.18f};
        // What the wind lifts off it: the ground itself, or sand where that is green
        glm::vec3 Dust() const;
        // What falls and how much of it, 0 to 1
        std::string weather = "snow";
        float weatherAmount = 0.6f;
        SiteTerrain::Shape terrain = SiteTerrain::Shape::Flat;
        bool dunes = false;
        // What water lies on it
        SiteTerrain::Water water = SiteTerrain::Water::None;
        enum class Liquid : uint8_t
        {
            Water,
            Lava,
            Acid,
            Ice
        };
        Liquid liquid = Liquid::Water;
        float signs = 0.0f;
        SiteFauna::Wanted fauna;
        std::string surface = "snow_02";
        // Where it is steep
        std::string steep = "rock_cliff";
        // A second set across the ground in patches
        std::string blend;
        glm::vec3 blendColour{0.5f};
        float blendShare = 0.0f;
        float blendShore = 0.0f;
        std::string biome = "frozen";
        // Whether its world has no air
        bool airless = false;
        // A test's: its first building with a basement flooded whatever its world
        bool flood = false;
        float floodLevel = -1.0f;
        // How warm it is there, degrees
        float temperature = 15.0f;
        std::string air = "breathable";
    };
    // A place where its ice is thin
    struct IcePlace
    {
        ThinIce ice;
        float shown = 0.0f; // its cracks as they are seen
        BodyHandle body;
        float drawn = 0.0f; // how much of its cracking shows, running after `shown`
        std::vector<Entity> slabs;
        std::vector<ThinIce::Slab> afloat;
        float since = 0.0f; // seconds since it went
        // How far each has been pushed from where it came to float
        struct Adrift
        {
            glm::vec2 off{0.0f};
            glm::vec2 vel{0.0f};
            glm::vec2 tip{0.0f};
            glm::vec2 tipping{0.0f};
            float turn = 0.0f;
            float spin = 0.0f;
            bool loose = false;
        };
        std::vector<Adrift> adrift;
        MeshHandle topMesh;
        bool shot = false;  // made by gunfire in ice that was sound
        // Its cracks, drawn as far as `cracked`
        ThinIce::Shatter shatter;
        MeshHandle crackMesh;
        float cracked = 0.0f;
    };
    void SetLook(const Look& look) { m_look = look; }
    // How far in the cave the site stands in a point is, 0 to 1
    float InCavern(const glm::vec3& at) const;
    // How much of its weather is coming down just now (Look::weatherAmount)
    void SetWeatherAmount(float amount) { m_look.weatherAmount = amount; }
    const Look& GetLook() const { return m_look; }

    void Build(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    // Or only the world's own ground round what `plan` has standing on it
    void BuildFrom(const SitePlan& plan, uint16_t seed, bool groundOnly, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    void Clear(Scene& scene, PhysicsWorld& physics, LevelLights* lights);
    // All of it drawn shifted by `shift` from where it was made

    bool Built() const { return m_built; }
    uint16_t Seed() const { return m_seed; }
    const SitePlan& Plan() const { return m_plan; }
    // The land made round the site at its edge (SiteTerrain::FarMesh)
    float FarRimHeight() const { return m_farRimHeight; }
    float FarRimReach() const { return m_farRimReach; }
    // The colour the land round it is painted on average
    glm::vec3 FarAverage() const { return m_farAverage; }
    const SiteTerrain& Terrain() const { return m_terrain; }
    // Whether a place is in the rooms or the dock of a site in space
    bool InHull(const glm::vec3& at) const;
    // The outside of one, less what stands round the rooms while the eye is in them
    void ShowHull(Scene& scene, const glm::vec3& eye);
    // While it is seen from outside, the rooms the hull stands round: all of them, up to the way in from its dock
    std::vector<std::pair<glm::vec3, glm::vec3>> BehindHull() const;
    // The grille across its dock, 0 down and 1 drawn up
    void SetGate(Scene& scene, float open);
    // Its windows and lamps outside, lit or not
    void LightHull(Scene& scene, bool lit);
    const std::vector<Landmark::Placed>& Landmarks() const { return m_landmarks; }
    const std::vector<Vents::Vent>& GetVents() const { return m_vents; }
    // What still smokes where something came down, and the small fires left there
    const std::vector<Vents::Vent>& WreckSmoke() const { return m_wreckSmoke; }
    const std::vector<glm::vec3>& WreckFires() const { return m_wreckFires; }
    // Every building's ladders, in the world
    const std::vector<Ladder>& Ladders() const { return m_ladders; }
    // Their lifts, each with its building (Lifts runs them)
    const std::vector<FacilityMap::Lift>& Lifts() const { return m_lifts; }
    // The walls and floors that hide the most from the eye
    void FillOccluders(OcclusionBuffer& into, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye) const;
    static void FillOccludersOf(const std::vector<const FacilityMap*>& buildings, OcclusionBuffer& into, const glm::mat4& view, const glm::mat4& projection, const glm::vec3& eye);
    // The light in a lift's car, among the lights. Its number, -1 for none
    static int AddLiftLamp(const FacilityMap::Lift& shaft, LevelLights* lights);
    // Everywhere in its buildings to sit, and how many times they have been made
    const std::vector<FacilityMap::Blueprint::Seat>& Seats() const { return m_seats; }
    int SeatsMade() const { return m_seatsMade; }
    const std::vector<Entity>& SignEntities() const { return m_signs; }
    // What lives here (SiteFauna)
    const SiteFauna& Fauna() const { return m_fauna; }
    // Where it has walked before anybody came
    const std::vector<Spoor::Marks::Step>& OldSteps() const { return m_oldSteps; }
    float SignStrength() const { return m_signStrength; }
    // Which way the wind blows at a site (radians about up, from +x towards +z), from its seed
    static float WindAngle(uint32_t seed);
    glm::vec3 GroundTint(float x, float z) const
    {
        // The land's colours are over its paint's
        return m_terrain.DrawnColour(x, z, m_look.ground, m_cliffColour, m_grassy ? &m_grownOver : nullptr) * SiteTerrain::Paint(m_look.ground, m_cliffColour);
    }
    const WorldObjects::Placements& Placements() const { return m_placements; }
    // Where somebody put on the site with nothing to bring them stands
    glm::vec3 Spawn() const { return m_plan.rampFoot.position + glm::vec3(0.0f, 0.5f, 0.0f); }
    float SpawnYaw() const { return m_plan.rampFoot.yaw; }
    // The shuttle on the pad
    VehicleProp& Shuttle() { return m_shuttle; }
    const VehicleProp& Shuttle() const { return m_shuttle; }
    CinePose ShuttleHome() const;
    // Its cabin lamp, among the site's lights
    int ShuttleLamp() const { return m_shuttleLamp; }
    // All of it, rock included
    void Bounds(glm::vec3& min, glm::vec3& max) const;
    // Whether a point is on the site
    bool Contains(const glm::vec3& at) const;
    // Over the site, the land made round it or the world past that, at any height up to space
    bool Overhead(const glm::vec3& at) const;
    // Whether anything could walk there
    bool InReach(const glm::vec3& at) const;
    static bool InReachOf(const glm::vec3& origin, float size, const glm::vec3& at);
    // A place on the ground kept within how far round the site anybody may go (SiteTerrain::kRoam)
    glm::vec3 WithinRoam(const glm::vec3& at) const;
    // The windsock by the pad turned and filled by the wind
    void PoseWindsock(Scene& scene, MeshLibrary& meshes, float angle, float strength, float seconds);
    // Each building's screens lit or dark by its power (FacilityMap::ShowPower)
    void ShowPower(Scene& scene, const LevelLights& lights);
    glm::vec3 WindsockPivot() const { return m_windsockPivot; }
    // The land round the site to the horizon shown only on its own map (`there`)
    void ShowFarLand(Scene& scene, const glm::vec3& eye, bool there);
    // Its water's surface
    MeshHandle WaterMesh() const { return m_built ? m_waterMesh : MeshHandle{}; }
    // The water standing in its flooded buildings (FacilityLayout::flooded)
    MeshHandle IndoorWaterMesh() const { return m_built ? m_indoorWater : MeshHandle{}; }
    bool Flooded() const { return m_built && m_indoorWater.IsValid(); }
    // How deep the water standing in a flooded building is at (x, z), over the lowest floor there
    float Flood(float x, float z, float& surface, const float* y = nullptr) const;
    // The water at a point, whatever it is in
    float WaterAt(const glm::vec3& at, float& surface, bool* standing = nullptr) const;
    // Whether a point is inside a building on the sea's floor, out of the sea
    bool Sealed(const glm::vec3& at) const;
    // Whether a point is inside a half-fallen building (FacilityLayout::Ruin)
    bool InRuin(const glm::vec3& at) const;
    // Whether a place is under (or in) a building on the sea's floor, at any height
    bool UnderBuilding(float x, float z) const;
    // The grass round the eye, where the world grows it
    void UpdateCover(Scene& scene, MeshLibrary& meshes, const glm::vec3& eye, float detail);
    // None of it growing up through what stands at these places
    void KeepCoverOff(std::vector<glm::vec3> places);
    // Whether grass grows about here, and the foot of a tuft of it
    bool GrassAt(float x, float z, glm::vec3& foot) const;
    // The nearest machine to a place that runs, and the building it is in
    const FacilityMap::Machine* MachineNear(const glm::vec3& at, float reach, const std::function<bool(int building)>& powered) const;
    // Its birds and fish (Wildlife), where they are now
    void UpdateWildlife(Scene& scene, MeshLibrary& meshes, double clock, float dt, const glm::vec3& eye, float daylight, float storm,
                        const std::vector<Wildlife::Shot>& shots, const std::vector<glm::vec4>& threats)
    {
        if (m_built)
        {
            m_wildlife.Update(scene, meshes, clock, dt, eye, daylight, storm, shots, threats);
        }
    }
    const Wildlife& Animals() const { return m_wildlife; }
    std::vector<Wildlife::Struck> TakeWildlifeStruck() { return m_wildlife.TakeStruck(); }

private:
    Look m_look;
    SitePlan m_plan;
    SiteTerrain m_terrain;
    std::vector<std::unique_ptr<FacilityMap>> m_buildings;
    // One of them put up, and all it brings with it kept
    void AddBuilding(size_t b, FacilityLayout layout, const Material& earth, const std::shared_ptr<FacilityMap::Prepared>& prepared, uint32_t ground, Scene& scene, MeshLibrary& meshes,
                     PhysicsWorld& physics, LevelLights* lights);
    void PlaceShuttleLamp(Scene& scene, LevelLights* lights);
    // A site in space (SiteSpace.cpp)
    void BuildHull(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights);
    StationOutside m_hull;
    bool m_hullShown = true;
    HangarGate m_gate;
    ShipAdrift m_adrift;
    // A ship come down on the land (SiteWreck.cpp)
    // What is left round part of a station come down, torn open where it is gone into
    void BuildStationWreck(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, uint32_t ground);
    void LayDebris(uint16_t seed, const std::vector<MeshData>& pieces, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, uint32_t ground);
    void LayScraps(uint16_t seed, const std::vector<MeshData>& pieces, const glm::vec3& way, const glm::vec3& inward, const glm::vec3& up, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics);
    void BuildWreck(uint16_t seed, Scene& scene, MeshLibrary& meshes, PhysicsWorld& physics, LevelLights* lights, uint32_t ground);
    VehicleProp m_shuttle;
    int m_shuttleLamp = -1;
    // What stands out on the land round it (SitePlan::outlying), solid and only to be seen
    VehicleProp m_outlying;
    VehicleProp m_outlyingDressing;
    // Its yards (SitePlan::yards), and what stands about in them
    struct Yard
    {
        VehicleProp solid;
        VehicleProp dressing;
        OutpostProps things;
    };
    std::vector<std::unique_ptr<Yard>> m_yards;
    // What is kept against its buildings outside (SiteStanding)
    std::vector<Outpost::Standing> m_standing;
    OutpostProps m_standingProps;
    WorldObjects::Placements m_placements;
    std::vector<Entity> m_entities;
    // The meshes it uploaded, given back when it is taken away (MeshLibrary::Release)
    std::vector<MeshHandle> m_meshHandles;
    MeshLibrary* m_meshLibrary = nullptr;
    std::vector<Entity> m_farLand; // the land round it and the high ground on its skyline, in squares
    std::vector<Entity> m_cavernOver; // the land over the cave the site stands in
    SiteFauna m_fauna;
    std::vector<Spoor::Marks::Step> m_oldSteps;
    Wildlife m_wildlife;
    float m_signStrength = 0.0f;
    float m_farRimHeight = 0.0f;
    float m_farRimReach = 0.0f;
    glm::vec3 m_farAverage{0.3f};
    std::vector<Entity> m_farTrees; // in blocks, each left out when out of sight
    Entity m_farScatter;
    std::vector<Entity> m_farParts; // landmarks, animals and their marks: spread wide, seen only from the place itself
    // The landmarks of the land round it (Landmark)
    std::vector<Landmark::Placed> m_landmarks;
    // Its vents, if its world has any (Vents)
    std::vector<Vents::Vent> m_vents;
    std::vector<Vents::Vent> m_wreckSmoke;
    std::vector<glm::vec3> m_wreckFires;
    void SetAlight(uint16_t seed);
    std::vector<Ladder> m_ladders;
    std::vector<FacilityMap::Lift> m_lifts;
    std::vector<FacilityMap::Blueprint::Seat> m_seats;
    int m_seatsMade = 0;
    // The organism's signs in it, each its own entity (Signs), for the rhythm's glow
    std::vector<Entity> m_signs;
    bool m_groundOnly = false; // BuildFrom
    std::string m_tag = "site";
    Entity m_windsock;
    glm::vec3 m_windsockPivot{0.0f};
    MeshHandle m_windsockMesh;
    float m_windsockTurn = 0.0f;
    MeshHandle m_waterMesh;
    std::vector<IcePlace> m_ice;
    MeshData m_iceSheet;
    // The sound of it that can be walked on, whole, and what of it stands now
    MeshData m_iceWalked;
    BodyHandle m_iceBody;
    MeshHandle m_iceHoles;
    // The sheet being cut round the place that has gone last
    struct IceCut;
    std::future<std::shared_ptr<IceCut>> m_iceCut;
    PhysicsWorld* m_iceCutFor = nullptr;
    void FinishIce(Scene& scene);
    MeshHandle m_indoorWater;
    // Each building's flood, as SiteMap made it (FacilityLayout::flooded, floodDepth)
    std::vector<std::pair<int, float>> m_floods;
    // The moon pools of its buildings on the sea's floor (FacilityLayout::moonPool)
    struct Pool
    {
        glm::vec2 min{0.0f};
        glm::vec2 max{0.0f};
        float surface = 0.0f;
        int building = -1;
    };
    std::vector<Pool> m_pools;
public:
    // A lockout: the box inside it, its two doors
    struct Lockout
    {
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        size_t inner = 0;
        size_t outer = 0;
        float level = 1.0f;
        glm::vec2 inward{0.0f};
        MeshHandle water;
    };
    const std::vector<Lockout>& Lockouts() const { return m_lockouts; }
    const std::vector<Lockout>& Airlocks() const { return m_airlocks; }
    // Under a roof
    bool Indoors(const glm::vec3& at, float margin = 0.0f) const;
    // Under a roof with no air of its own: a winder house
    bool InShed(const glm::vec3& at, float margin = 0.0f) const;
    void SetClocks(Scene& scene, float hour) const
    {
        for (const auto& building : m_buildings)
        {
            building->SetClocks(scene, hour);
        }
    }
    // Whether this is a window's pane, which light goes through
    bool IsGlass(BodyHandle body) const { return WindowOf(body) >= 0; }
    // Its buildings' windows, counted through all of them
    int WindowCount() const;
    const FacilityMap::Glass* Window(int window) const;
    // Which window a body is the glass of, -1 for none
    int WindowOf(BodyHandle body) const;
    bool BreakWindow(Scene& scene, PhysicsWorld& physics, int window, const glm::vec3& push);
    void ShowGlassDown(Scene& scene, int window, float share, bool teeth = true);
    // Under the deck of the landing platform over the sea
    bool UnderDeck(const glm::vec3& at, float margin = 0.0f) const;
    // What stands up through the sea
    const std::vector<glm::vec3>& SeaPosts() const { return m_seaPosts; }
    // Where the ice on it is thin
    std::vector<IcePlace>& Ice() { return m_ice; }
    const std::vector<IcePlace>& Ice() const { return m_ice; }
    bool IceOpen() const { return m_iceHoles.IsValid(); }
    // The water in the holes through it
    MeshHandle IceHoles() const { return m_built ? m_iceHoles : MeshHandle{}; }
    // One given way, its slabs still moving unless `settled`. `aside` cuts the sheet on another thread, and UpdateIce opens it once that is done
    void OpenIce(Scene& scene, PhysicsWorld& physics, int place, bool settled, bool aside = false);
    // Another place in it that can go, where it has been shot. Its number
    int ShootIce(const glm::vec2& at, float reach);
    // Whether a body is the ice
    bool IsIce(BodyHandle body) const;
    void UpdateIce(Scene& scene, float dt, const std::vector<glm::vec3>& feet);
    // What floats in its holes knocked at a place, `way` along the water
    void ShoveIce(const glm::vec3& at, const glm::vec2& way, float hard);
    void DriftIce(IcePlace& place, float dt, const std::vector<glm::vec3>& feet);
    // Every mirror in its buildings (FacilityMap::Mirrors)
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
    // The landing platform's deck
    bool m_haveDeck = false;
    glm::vec3 m_deckMiddle{0.0f};
    glm::vec2 m_deckAlong{0.0f, 1.0f};
    float m_deckTop = 0.0f;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_mirrors;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_tubeInsides;
    std::vector<std::pair<glm::vec3, glm::vec3>> m_sheds;
    // Each passage joining two of them under the ground (SitePlan::tunnels)
    std::vector<float> m_tunnelFloods;
    // How far each building stands raised on stilts over the ground (BuildFrom)
    std::vector<float> m_stilts;
    // How high the water stands in each building, the world's height of its surface
    std::vector<float> FloodTops(uint32_t seed, bool cold) const;
    std::vector<BodyHandle> m_bodies;
    size_t m_firstLight = 0;
    bool m_hasLights = false;
    bool m_built = false;
    uint16_t m_seed = 0;
    // The grass round the eye (UpdateCover)
    static constexpr float kCoverTile = 32.0f;
    // Where one tuft of it stands
    struct Tuft
    {
        glm::vec3 foot{0.0f};
        float size = 0.0f;
        float yaw = 0.0f;
        size_t pick = 0;
    };
    // The `i`th tuft of a patch two metres across, where it could grow; `spread` how wide it is drawn
    bool TuftAt(int px, int pz, int i, float spread, Tuft& out) const;
    struct Bloom
    {
        glm::vec3 foot{0.0f};
        float size = 0.0f;
        float turn = 0.0f;
        float shade = 1.0f;
        int kind = 0;
        uint32_t pick = 0;
    };
    // The `k`th flower of a patch a metre across, if it has one
    bool BloomAt(int px, int pz, uint32_t k, float detail, Bloom& out) const;
    // The same tufts and flowers as shapes, in smaller squares close round the eye
    static constexpr float kBladeTile = 8.0f;
    struct BladeTile
    {
        glm::ivec2 key{0};
        Entity entity;
        MeshHandle mesh;
        Entity blooms;
        MeshHandle bloomMesh;
    };
    struct BladePiece
    {
        glm::ivec2 key{0};
        MeshData mesh;
        MeshData blooms;
    };
    std::vector<BladeTile> m_bladeTiles;
    std::future<std::vector<BladePiece>> m_bladeBuild;
    std::vector<BladePiece> m_bladeReady;
    float m_bladeDetail = -1.0f;
    std::vector<MeshData> m_bladeTufts;
    std::vector<MeshData> m_flowerShapes; // Meadow::kFlowerKinds to a variant
    Material m_bladeMaterial;
    Material m_flowerMaterial;
    BladePiece BladesIn(glm::ivec2 key, float detail) const;
    void UpdateBlades(Scene& scene, MeshLibrary& meshes, const glm::vec2& here, float detail);
    void DropBlades(Scene& scene, BladeTile& tile);
    void ClearBlades(Scene& scene);
    struct CoverTile
    {
        glm::ivec2 key{0};
        Entity entity;
        MeshHandle mesh;
        // The flowers in it
        Entity blooms;
        MeshHandle bloomMesh;
        glm::vec2 madeAt{-1.0e9f};
        float margin = 0.0f;
    };
    struct CoverPiece
    {
        glm::ivec2 key{0};
        MeshData mesh;
        MeshData blooms;
    };
    float m_coverDensity = 0.0f;
    std::vector<MeshData> m_tufts;
    Material m_coverMaterial;
    Material m_bloomMaterial;
    std::vector<CoverTile> m_coverTiles;
    // The next few squares, being made on another thread
    std::future<std::vector<CoverPiece>> m_coverBuild;
    std::vector<CoverPiece> m_coverReady;
    std::vector<glm::vec3> m_coverOff;
    bool CoverOff(float x, float z, float reach) const;
    MeshData CoverTileAround(glm::ivec2 key, const glm::vec2& eye, float margin, float detail) const;
    // Flowers in drifts through the grass, two kinds to a world, round the eye
    MeshData BloomsAround(glm::ivec2 key, const glm::vec2& eye, float margin, float detail) const;
    void DropCoverTile(Scene& scene, CoverTile& tile);
    float m_coverDetail = -1.0f;
    glm::vec2 m_coverSettledAt{1.0e9f}; // where the eye was when no square wanted making
    Material m_groundMaterial;
    glm::vec3 m_cliffColour{0.3f};
    glm::vec3 m_grownOver{0.3f};
    bool m_grassy = false;
};

} // namespace pred
