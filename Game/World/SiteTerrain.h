#pragma once

#include "Engine/Render/Mesh.h"
#include "Game/World/Falls.h"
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
// The ground of a site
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
        IceSheet,
        Glacial,
        LavaPlain,
        Karst,
        Highlands,
        Mesas,     // mesa country
        Pillars,
        Crystals   // a crystal field
    };
    // What water lies on the ground
    enum class Water : uint8_t
    {
        None,
        Lakes,
        Coast,
        Island,
        Seabed
    };
    // How deep the sea is over a site on its floor, from the site's seed
    static float SeabedDepth(uint32_t seed);
    bool Submerged() const { return m_water == Water::Seabed; }

    // A world's terrain id ("mountainous", ...)
    static Shape ShapeOf(const std::string& terrain);
    Shape GetShape() const { return m_shape; }

    void Plan(const SitePlan& plan, Shape shape, bool dunes, Water water = Water::None, bool stream = false);

    // No ground at all, in space: far down under everything
    void Nothing(const SitePlan& plan);

    // Its water: whether it has a sea or a lake, the level of that (world y)
    bool HasWater() const { return m_water != Water::None; }
    // Whether something can stand at a place
    bool Dry(float x, float z) const { return (m_water == Water::None && m_streams.empty()) || WaterDepth(x, z) < -0.4f; }
    // The lake's middle and about how far it reaches, nothing where there is no room for one
    float WaterLevel() const { return m_waterLevel; }
    float WaterDepth(float x, float z) const;
    // A stream or a river across the site's land, if it has one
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
    // A deep crack across the site's land, and the rock left standing over it to cross by
    struct Span
    {
        glm::vec2 a{0.0f};
        glm::vec2 b{0.0f};
        float half = 1.5f;
    };
    struct Ravine
    {
        std::vector<glm::vec2> line;
        std::vector<float> half;
        std::vector<float> depth;
        std::vector<Span> spans;
    };
    const Ravine& GetRavine() const { return m_ravine; }
    // An arch of it, the land's own ground over its top
    static constexpr uint32_t kSpanRound = 30;
    MeshData SpanMesh(size_t span, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const;
    // Whether a place is on top of one, clear of its edges, and how high that is
    bool OnSpan(float x, float z, float& top) const;
    // A rutted road lying on the land
    MeshData RoadMesh(const SitePlan::Road& road, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const;
    // The cave the site stands in, where it does
    const SiteCavern& Cavern() const { return m_cavern; }
    // How high the land is over it, in the world
    float LandOver(float x, float z) const;
    // Whether a place is in the rock round the cave, where nothing may stand
    bool InRock(float x, float z) const;
    // How much of the day a place gets: all of it anywhere but in the cave
    float Daylight(float x, float z) const;
    bool HasStreams() const { return !m_streams.empty(); }
    const std::vector<Stream>& Streams() const { return m_streams; }
    // Where they go over an edge, and the sheet of each worked out against the rock
    void FindFalls();
    // Its falls are frozen, and drawn as ice of their own (Fall::Frozen)
    void FreezeFalls(bool frozen) { m_frozenFalls = frozen; }
    const std::vector<Fall>& Falls() const { return m_falls; }
    // Which way and how fast a stream runs at a place, metres a second
    glm::vec2 Current(float x, float z) const;
    // The water's surface at a place (world y)
    float WaterSurface(float x, float z) const;
    // How much of the ground at a place is a stream's bed (0 to 1)
    float BedAt(float x, float z) const;
    // The surface of it over the site and the land round it, to the horizon
    MeshData WaterMesh() const;
    // Where that grid is finest and how far out from it every way its lines stay a few metres apart
    glm::vec2 WaterMiddle() const { return m_origin + glm::vec2(m_size * 0.5f); }
    float WaterFineReach() const { return Extent() * 0.5f; }
    float WaterLineSpacing(float x, float z) const;

    // How high the ground is at a place (world x, z), and which way it faces
    float Height(float x, float z) const;
    glm::vec3 Normal(float x, float z) const;
    // As the drawn ground has it, between its corners
    glm::vec3 DrawnNormal(float x, float z) const;
    glm::vec3 DrawnColour(float x, float z, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const;
    // The levelled ground's height
    float Base() const { return m_base; }
    // As drawn anywhere out to the horizon
    float GroundHeight(float x, float z) const;
    glm::vec3 GroundNormal(float x, float z) const;
    // Whether a place is on the height field
    bool OnField(float x, float z) const;
    // How a place lies, -1 a hollow to 1 a crest or a bare slope
    float Lie(float x, float z) const;
    // Which of those the second ground keeps to
    void SetSecondLow(bool low) { m_secondLow = low; }
    // Crusted with what an acid lake leaves as it dries back
    void SetCrusted(bool crusted) { m_crusted = crusted; }
    float SecondLean(float x, float z) const { return m_secondLow ? -Lie(x, z) : Lie(x, z); }
    // How far a place is from being levelled ground
    float Wildness(float x, float z) const;

    // The ground drawn and stood on, in pieces of so many cells a side
    static constexpr int kChunkCells = 30;
    int Chunks() const { return (m_cells + kChunkCells - 1) / kChunkCells; }
    // `grown`, when given
    MeshData Mesh(int chunkX, int chunkZ, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown = nullptr) const;
    // The bank of earth against a building set into a hillside (FacilityLayout::Bank)
    MeshData Bank(const FacilityLayout& building, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown = nullptr) const;
    static constexpr float kBankOut = 5.5f;
    // Whether anybody could ever stand on a piece
    bool InReach(int chunkX, int chunkZ) const;
    // Whether a cell of the ground (column, row) is left out
    bool LeftOut(int i, int j) const;
    // Whether a point (x, z) is over a hole left in the ground
    bool Holed(const glm::vec2& at) const;
    // Whether a point is over a cave's mouth in the open
    bool NearOpening(float x, float z, float pad) const;
    // Where the ground is left out over each cave's mouth in the open
    const std::vector<std::pair<glm::vec2, glm::vec2>>& CaveOpenings() const { return m_openings; }
    // How worn a place is by people going to and fro, 0 to 1
    float Worn(float x, float z) const;
    // How burnt a place is where something came down (SitePlan::burns), 0 to 1
    float Burnt(float x, float z) const;
    // How much of a place is torn up by it, 0 to 1
    float Ploughed(float x, float z) const;
    // How far past the edge of what it tore up a place is, and the way anything there was pushed over
    float PastFurrow(const glm::vec2& at, glm::vec2& pushed) const;
    // How much of a place is road (SitePlan::roads), 0 to 1
    float Road(float x, float z) const;
    // The land round the site out to the horizon, drawn only
    MeshData FarMesh(const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown = nullptr) const;
    static constexpr float kFar = 12000.0f;
    // Either of them in squares, each drawn only where it is looked at
    static std::vector<MeshData> InSquares(const MeshData& mesh);
    // The high ground on the skyline, drawn only; snow on it above `snowLine` metres
    MeshData RangeMesh(const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown, float snowLine) const;
    static constexpr float kRangeFrom = 3600.0f;
    static constexpr float kRangeTo = 11200.0f;
    // What RangeMesh's colours are painted over
    static glm::vec3 RangePaint(const glm::vec3& ground, const glm::vec3& rock) { return glm::max(Paint(ground, rock), glm::vec3(0.86f, 0.88f, 0.92f)); }
    // How far anybody may go
    float PastRoam(float x, float z) const { return PastRoam(x, z, 0.0f); }
    // The corners where a valley leaves it rounded off over so far
    float PastRoam(float x, float z, float rounded) const;
    // What a way out of the site is, as the land has it
    enum class Passage : uint8_t
    {
        Canyon,
        Pass,
        Riverbed,
        Ridge
    };
    // A way out from the site's open ground
    struct Arm
    {
        std::vector<glm::vec2> line;
        float halfWidth = 20.0f;
        glm::vec2 end{0.0f};
        float bowl = 26.0f;
        Passage kind = Passage::Canyon;
    };
    const std::vector<Arm>& Arms() const { return m_arms; }
    // The band round the square, at its narrowest a little less
    static constexpr float kRoam = 60.0f;
    static glm::vec3 Paint(const glm::vec3& ground, const glm::vec3& rock) { return glm::max(glm::max(ground, rock), glm::vec3(1.0e-3f)); }
    // The colour painted on the ground at a point and facing (Mesh's, over Paint's)
    glm::vec3 Colour(float x, float z, const glm::vec3& normal, const glm::vec3& ground, const glm::vec3& rock, const glm::vec3* grown) const;
    // How much of a place facing this way is rock, 0 to 1
    static float Rockiness(const glm::vec3& normal);
    // How steep a slope is steep
    static constexpr float kSteepCosine = 0.78f;
    // A stream dropping more than this in one length of it is falling
    static constexpr float kFalls = 1.2f;

    bool Planned() const { return !m_heights.empty(); }
    // The corner the field starts at and how far it reaches (world x, z), for the tests
    glm::vec2 Min() const { return m_min; }
    float Extent() const { return static_cast<float>(m_cells) * kCell; }
    static constexpr float kCell = 2.0f;
    // How far past the site's open ground the field reaches, every way
    static constexpr float kMargin = 260.0f;
    // How far in from the field's edge it is eased into the land round it as that is drawn
    static constexpr float kEdgeEase = 60.0f;
    // What a ground mesh's v says when its u is its SecondLean
    static constexpr float kLeanKnown = -8191.0f;

private:
    // Which way a cell is cut in two: along whichever corners are nearest level, so a wall aslant the grid has no teeth
    bool OtherWay(int i, int j) const;
    float At(int i, int j) const { return m_heights[static_cast<size_t>(j) * static_cast<size_t>(m_cells + 1) + static_cast<size_t>(i)]; }
    // The normal the drawn ground has at a corner of its grid
    glm::vec3 VertexNormal(int i, int j) const;
    void DrawnCorners(float x, float z, int (&i)[3], int (&j)[3], float (&weight)[3]) const;
    float Natural(float x, float z) const;
    // The far land's lines out from the middle each way (offsets, metres), and its height at a place
    std::vector<float> FarLines() const;
    float FarHeight(float x, float z) const;
    // The land far off itself, and as it is drawn
    float FarSurface(float x, float z) const;
    float DrawnFar(float x, float z, bool lowered = false) const;
    // The world's landforms at their own size, for the land round the site
    float Macro(float x, float z) const;
    // How far the high ground on the skyline stands over that
    float RangeRise(float x, float z) const;
    // Where the land stops anybody going further, past the site's own ground
    float Edge(float x, float z) const;
    // What the ways out of the site that are not canyons do to the land along them (Arm::kind)
    float Passages(float x, float z, float* openness = nullptr) const;
    void PlanStream(const SitePlan& plan, uint64_t seed);
    // A lake on the site's own ground, in the roomiest place clear of what is built there and the ways between
    void PlanLake(const SitePlan& plan, const std::vector<std::pair<glm::vec2, glm::vec2>>& built, uint64_t seed);

    void PlanRavine(const SitePlan& plan, const std::vector<std::pair<glm::vec2, glm::vec2>>& built, uint64_t seed);
    // How far a place is from the middle of it, and how wide and deep it is there
    float FromRavine(const glm::vec2& p, float& wide, float& down) const;
    // The ground round a ship come down on it, heaped against her and torn up behind her
    void LayFurrow(const SitePlan& plan);
    // Along the furrow from the hull, and how far off the middle of it
    glm::vec2 OnFurrow(const glm::vec2& at) const;
    float FurrowHalf(float along) const;
    float FurrowDepth(float along) const;
    void HeapEarth(const SitePlan& plan);
    // The middle of one so far over it, how far that is out from the crack's own middle (1 at its rim), and half how wide it is there
    glm::vec2 SpanMiddle(const Span& span, float t, float& out, float& wide) const;
    // The top of it `side` (-1 to 1) across it there
    float SpanTop(const Span& span, float t, float side) const;
    void LayShip(const SitePlan& plan);
    // How far a place is from all that is built, dug or levelled, and the ways between if `trails`
    float Clearance(const SitePlan& plan, const std::vector<std::pair<glm::vec2, glm::vec2>>& built, const glm::vec2& p, bool trails) const;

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
    std::vector<float> m_lie;
    bool m_secondLow = false;
    bool m_crusted = false;
    // How much of each corner of it is a stream's bed (0 to 1)
    std::vector<float> m_bed;
    std::vector<float> m_farLines; // FarLines, kept for GroundHeight
    std::vector<Crater> m_craters;
    std::vector<Stream> m_streams;
    std::vector<Fall> m_falls;
    bool m_frozenFalls = false;
    Ravine m_ravine;
    // Where the ground is left out, under buildings with basements
    std::vector<std::pair<glm::vec2, glm::vec2>> m_holes;
    // Over a cave's mouth in the open (SitePlan::Cave::opening)
    std::vector<std::pair<glm::vec2, glm::vec2>> m_openings;
    // The trails worn in the ground, each a straight stretch (Worn)
    std::vector<std::pair<glm::vec2, glm::vec2>> m_trails;
    // The roads, each a run of straight stretches and how wide (Road)
    std::vector<SitePlan::Road> m_roads;
    std::vector<SitePlan::Burn> m_burns;
    SitePlan::Furrow m_furrow;
    // How far a place is from the middle of the nearest road
    float FromRoad(float x, float z, float* made = nullptr) const;
    float m_duneAngle = 0.0f;
    float m_macroHere = 0.0f; // Macro at the site's middle
    Water m_water = Water::None;
    float m_waterLevel = -1.0e9f;
    glm::vec3 m_lake{0.0f};
    glm::vec2 m_coastWay{1.0f, 0.0f}; // which way the sea is, at a coast
    std::array<glm::vec2, 3> m_edgeWaves{}; // how Edge goes round the site
    std::vector<Arm> m_arms;
    std::vector<glm::vec4> m_keepLow; // SitePlan::keepLow
    bool m_openEdge = false;          // SitePlan::openEdge
    SiteCavern m_cavern;
};

} // namespace pred
