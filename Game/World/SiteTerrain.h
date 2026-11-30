#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/SitePlan.h"

#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace pred
{

// The ground of a site: not a flat plain but its world's own -- rolling, mountainous, cut by canyons, cratered, rippled
// into dunes -- planned from the site's seed and the kind of ground its world has (universe.json, a body's "terrain").
//
// Where people built (the buildings, the pad, the yards, and the ways between them) it is levelled: cut and filled to the
// buildings' floor, blending out into the natural ground over the next twenty metres or so. Round it the land goes on to
// the horizon: the world's landforms at their own size coming in with distance (a range of mountains, mesas, great
// craters), drawn out to a few kilometres (FarMesh); how far anybody may go is kRoam past the open ground, no wall of rock.
// Everything outside the levelled ground -- boulders, debris, lamp poles -- stands on it where it is.
//
// A height field, two metres a cell, over the site and well past its edge. Every machine plans the same ground from the
// same seed and world, so only the seed is ever sent.
class SiteTerrain
{
public:
    enum class Shape : uint8_t
    {
        Flat,
        Rolling,
        Mountainous,
        Canyons,
        Cratered,
        IceSheet,  // flat ice: pressure ridges, shallow crevasses, the odd peak standing out of it far off
        Glacial,   // the floor of a broad U-shaped valley, mountain walls either side
        LavaPlain, // old flows: low hummocks and blisters, a volcano's cone far off
        Karst,     // rolling ground pitted with sinkholes, limestone towers standing out of the land round it
        Highlands, // a high plateau of rolling moor and rock tors, the land falling away past its edge
        Mesas,     // mesa country: benches stepping down the land, flat-topped mesas and buttes standing round it
        Pillars,   // badlands cut by gullies, and a field of rock pillars standing over them
        Crystals   // a crystal field: clusters of crystal grown thick over low ground, great ones further off
    };
    // What water lies on the ground: none; lakes in its low ground (a level a few metres under the site's); the sea along one
    // side, the land going down into it past the site (a coast); all round it (an island); or over all of it, the site on the sea's
    // floor (a water world's: you, 2026-11-03), some sites shallow and some deep (SeabedDepth).
    enum class Water : uint8_t
    {
        None,
        Lakes,
        Coast,
        Island,
        Seabed
    };
    // How deep the sea is over a site on its floor, from the site's seed: half of them shallow enough for the day to reach down
    // (twelve to twenty-five metres), half deep and dark (forty to fifty-five).
    static float SeabedDepth(uint32_t seed);
    bool Submerged() const { return m_water == Water::Seabed; }

    // A world's terrain id ("mountainous", ...); flat for anything not known ("dunes" is flat ground drifted over: see Plan).
    static Shape ShapeOf(const std::string& terrain);
    // The shape it was planned with.
    Shape GetShape() const { return m_shape; }

    // `dunes`: the ground drifted into long ridges across the wind, over whatever shape it has. `stream`: maybe a stream across
    // it (by its seed: not every site has one), where the world's water runs.
    void Plan(const SitePlan& plan, Shape shape, bool dunes, Water water = Water::None, bool stream = false);

    // Its water: whether it has a sea or a lake, the level of that (world y), and how deep the water is at a place (nought or
    // less: dry ground) -- the sea's, a lake's, or a stream's.
    bool HasWater() const { return m_water != Water::None; }
    float WaterLevel() const { return m_waterLevel; }
    float WaterDepth(float x, float z) const;
    // A stream or a river across the site's land, if it has one: in from the land far off, across the site's ground and on out of
    // it again far off, or into the sea or a lake. Its line over the site's ground downstream, and along it how wide (half,
    // metres) and its water's surface (world y, falling as it goes); how deep it is at its middle, and how high its banks over its
    // bed; and its way on over the land far off, where it is only seen (upstream to where it comes in, downstream from where it
    // leaves, each in the order it runs; none downstream where it ends in the sea or a lake).
    struct Stream
    {
        std::vector<glm::vec2> line;
        std::vector<float> half;
        std::vector<float> surface;
        float water = 0.45f;
        float bank = 1.1f;
        std::vector<glm::vec2> upstream;
        std::vector<glm::vec2> downstream;
    };
    bool HasStreams() const { return !m_streams.empty(); }
    const std::vector<Stream>& Streams() const { return m_streams; }
    // The water's surface at a place (world y): a stream's where one runs, else the sea's or a lake's level; far under
    // everything where there is none.
    float WaterSurface(float x, float z) const;
    // How much of the ground at a place is a stream's bed (0 to 1): stones and gravel, where nothing grows.
    float BedAt(float x, float z) const;
    // The surface of it over the site and the land round it, to the horizon: a grid, finer near, its corners' uv.x how deep
    // the water is under each (for its colour and its shore), only where there is water under some of a square -- and each
    // stream a ribbon down its line, its uv.y the way it flows (radians, and a hundred: a stream's, unmoved by the waves).
    MeshData WaterMesh() const;
    // Where that grid is finest (its middle, x and z) and how far out from it every way its lines stay a few metres apart; and
    // how far apart they are at a place -- for the waves on it, which let go of what is too short for the lines (Waves).
    glm::vec2 WaterMiddle() const { return m_origin + glm::vec2(m_size * 0.5f); }
    float WaterFineReach() const { return Extent() * 0.5f; }
    float WaterLineSpacing(float x, float z) const;

    // How high the ground is at a place (world x, z), and which way it faces.
    float Height(float x, float z) const;
    glm::vec3 Normal(float x, float z) const;
    // As the drawn ground has it, between its corners: the corners' own normals and colours blended across each of the two
    // triangles a cell is drawn as. What is laid flat on the ground and painted to match it -- a footprint -- takes these,
    // not Normal's and Colour's at the place itself, or it is shaded and coloured a little differently and shows as a patch.
    glm::vec3 DrawnNormal(float x, float z) const;
    glm::vec3 DrawnColour(float x, float z, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const;
    // The levelled ground's height: the buildings' floors, a hand under them.
    float Base() const { return m_base; }
    // And as drawn anywhere out to the horizon: the field's where it reaches, the land round it (FarMesh) past that.
    float GroundHeight(float x, float z) const;
    glm::vec3 GroundNormal(float x, float z) const;
    // Whether a place is on the height field (what can be walked on and a margin round it).
    bool OnField(float x, float z) const;
    // How far a place is from being levelled ground: 0 where it is, 1 where the ground is the world's own.
    float Wildness(float x, float z) const;

    // The ground drawn and stood on, in pieces of so many cells a side: the world's ground on the gentle, rock showing through
    // as it steepens (painted per vertex, as a share of Paint's colour, which is the material's).
    static constexpr int kChunkCells = 30;
    int Chunks() const { return (m_cells + kChunkCells - 1) / kChunkCells; }
    // `grown`, when given: the colour of the grass over the world's own ground, laid over it there (and thinning out towards
    // what was levelled) so the ground reads as grown over far off, past where tufts of it are drawn.
    MeshData Mesh(int chunkX, int chunkZ, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown = nullptr) const;
    // The bank of earth against a building set into a hillside (FacilityLayout::Bank), drawn as the ground is (by Mesh's colours, for
    // the same material) and stood on: from inside its walls at the bank's height, curving down to the land its rise has lifted
    // kBankOut metres out, meeting it there and wherever the land is as high (the land under it is kept down). Empty for any other.
    MeshData Bank(const FacilityLayout& building, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown = nullptr) const;
    static constexpr float kBankOut = 5.5f;
    // Whether anybody could ever stand on a piece: the pieces wholly up the rock round the edge are drawn but need nothing
    // to stand on.
    bool InReach(int chunkX, int chunkZ) const;
    // Whether a cell of the ground (column, row) is left out: under a building with basements (see m_holes).
    bool LeftOut(int i, int j) const;
    // Whether a point (x, z) is over a hole left in the ground: no ground is drawn or stood on there (FIX 763).
    bool Holed(const glm::vec2& at) const;
    // Whether a point is over a cave's mouth in the open, or within `pad` of where the ground is left out round it: nothing
    // scattered there -- it would stand over the hole (FIX 772; not by Wildness, which colours the ground too).
    bool NearOpening(float x, float z, float pad) const;
    // Where the ground is left out over each cave's mouth in the open, for its rock to be made there instead (FIX 768): by cave, its
    // lowest and highest corner; nought to nought where it has none.
    const std::vector<std::pair<glm::vec2, glm::vec2>>& CaveOpenings() const { return m_openings; }
    // How worn a place is by people going to and fro, 0 to 1: the trails from the pad to each building's door, and out along
    // each valley to its bowl -- bare ground, grass not growing on it.
    float Worn(float x, float z) const;
    // How much of a place is road (SitePlan::roads), 0 to 1: gravel in its middle, its edges ragged.
    float Road(float x, float z) const;
    // The land round the site out to the horizon, drawn only: coarser the further it is, from just inside the edge of the
    // height field (under it there, so no gap shows where the two meet) out to kFar from the site's middle every way.
    MeshData FarMesh(const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown = nullptr) const;
    static constexpr float kFar = 12000.0f;
    // How far anybody may go (the shuttle's comms; the game turns them back there): a shape round the site's open ground --
    // its square widened by kRoam every way, the outline wandering in bays and headlands -- and valleys reaching out from it
    // into the land (Arms), each ending in a wider bowl, somewhere to go to. How far past that shape a place is, metres
    // (less than nought: inside it).
    float PastRoam(float x, float z) const;
    // What a way out of the site is, as the land has it: a canyon floor between cliffs; a pass between hills; a dry riverbed
    // sunk into the ground, banks either side; a path along the top of a ridge, the land falling away either side.
    enum class Passage : uint8_t
    {
        Canyon,
        Pass,
        Riverbed,
        Ridge
    };
    // A way out from the site's open ground: its line from the side of the square out (a few bends), how wide it is either
    // side of that, the bowl at its end (its middle, how far round) -- where something out in the land can stand -- and what
    // kind of way it is.
    struct Arm
    {
        std::vector<glm::vec2> line;
        float halfWidth = 20.0f;
        glm::vec2 end{0.0f};
        float bowl = 26.0f;
        Passage kind = Passage::Canyon;
    };
    const std::vector<Arm>& Arms() const { return m_arms; }
    // (The band round the square, at its narrowest a little less: see PastRoam.)
    static constexpr float kRoam = 60.0f;
    static glm::vec3 Paint(const glm::vec3& ground, const glm::vec3& rock) { return glm::max(glm::max(ground, rock), glm::vec3(1.0e-3f)); }
    // The colour painted on the ground at a point and facing (Mesh's, over Paint's): its own, grown over where it is wild
    // when `grown` is given, the rock's where it is steep.
    glm::vec3 Colour(float x, float z, const glm::vec3& normal, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const;
    // How much of a place facing this way is rock, 0 to 1.
    static float Rockiness(const glm::vec3& normal);
    // How steep a slope is steep: about as steep as anybody can walk up (all rock from here on).
    static constexpr float kSteepCosine = 0.78f;

    bool Planned() const { return !m_heights.empty(); }
    // The corner the field starts at and how far it reaches (world x, z), for the tests.
    glm::vec2 Min() const { return m_min; }
    float Extent() const { return static_cast<float>(m_cells) * kCell; }
    static constexpr float kCell = 2.0f;
    // How far past the site's open ground the field reaches, every way.
    // (Past the band and the valleys out of it, with the cliffs round them.)
    static constexpr float kMargin = 260.0f;
    // How far in from the field's edge it is eased into the land round it as that is drawn (Plan, and a stream's water with it).
    static constexpr float kEdgeEase = 60.0f;

private:
    float At(int i, int j) const { return m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)]; }
    // The normal the drawn ground has at a corner of its grid; and the corners of the triangle a place is drawn in, how much of
    // each (DrawnNormal, DrawnColour).
    glm::vec3 VertexNormal(int i, int j) const;
    void DrawnCorners(float x, float z, int (&i)[3], int (&j)[3], float (&weight)[3]) const;
    float Natural(float x, float z) const;
    // The far land's lines out from the middle each way (offsets, metres), and its height at a place.
    std::vector<float> FarLines() const;
    float FarHeight(float x, float z) const;
    // The land far off itself (FarHeight but for where it is lowered under the field), and as it is drawn -- its corners'
    // heights and the two triangles each square of it is -- at any place, under the field too: what the field's edge is
    // eased into, so the two meet without a step.
    float FarSurface(float x, float z) const;
    float DrawnFar(float x, float z, bool lowered = false) const;
    // The world's landforms at their own size (a range, mesas, great craters, swells), for the land round the site.
    float Macro(float x, float z) const;
    // Where the land stops anybody going further, past the site's own ground: cliffs too steep to climb, ravines on canyon and
    // mountain worlds, nothing on the sea's side (the deep water is the edge there). Part of Natural.
    float Edge(float x, float z) const;
    // What the ways out of the site that are not canyons do to the land along them (Arm::kind): hills either side of a pass, a
    // riverbed sunk, a ridge raised; and how near a place is to one of them, 0 to 1, for the cliffs to give way there.
    float Passages(float x, float z, float* openness = nullptr) const;
    // A stream's course over the height field as it is, in from the land far off and downhill across the site round anything
    // levelled, on out or into the sea or a lake; its bed carved into the ground (m_streams). By the plan's seed.
    void PlanStream(const SitePlan& plan, uint64_t seed);

    struct Crater
    {
        glm::vec2 at;
        float radius;
    };

    Shape m_shape = Shape::Flat;
    bool m_dunes = false;
    uint32_t m_seed = 0;
    float m_base = 0.0f;
    glm::vec2 m_origin{0.0f};
    float m_size = 300.0f;
    glm::vec2 m_min{0.0f};
    int m_cells = 0;
    std::vector<float> m_heights;
    std::vector<float> m_wild;
    // How much of each corner of it is a stream's bed (0 to 1): its stones and gravel (Mesh, fs_mesh).
    std::vector<float> m_bed;
    std::vector<float> m_farLines; // FarLines, kept for GroundHeight
    std::vector<Crater> m_craters;
    std::vector<Stream> m_streams;
    // Where the ground is left out, under buildings with basements (their own floors cover it, and stairs go down through
    // where it would be): each a building's footprint, a little in from its walls.
    std::vector<std::pair<glm::vec2, glm::vec2>> m_holes;
    // Over a cave's mouth in the open (SitePlan::Cave::opening): where the ground is left out for the cave's own rock, one a cave.
    std::vector<std::pair<glm::vec2, glm::vec2>> m_openings;
    // The trails worn in the ground, each a straight stretch (Worn).
    std::vector<std::pair<glm::vec2, glm::vec2>> m_trails;
    // The roads, each a run of straight stretches and how wide (Road).
    std::vector<SitePlan::Road> m_roads;
    // How far a place is from the middle of the nearest road (metres, beyond its half width: 0 on it): Road, and kept clear.
    float FromRoad(float x, float z) const;
    float m_duneAngle = 0.0f;
    float m_macroHere = 0.0f; // Macro at the site's middle: the land round it is measured from it
    Water m_water = Water::None;
    float m_waterLevel = -1.0e9f;
    glm::vec2 m_coastWay{1.0f, 0.0f}; // which way the sea is, at a coast
    std::array<glm::vec2, 3> m_edgeWaves{}; // how Edge goes round the site: each wave's weight and phase
    std::vector<Arm> m_arms;
    std::vector<glm::vec4> m_keepLow; // SitePlan::keepLow
    bool m_openEdge = false;          // SitePlan::openEdge
};

} // namespace pred
