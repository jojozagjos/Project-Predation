#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/SitePads.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace pred
{

namespace SiteSpec
{
// The corner of the site's open ground: kilometres from the testing area, the lab and the ship (round x 0, z 0 and
// x -1500), so the land round a site (SiteTerrain::FarMesh, out to its horizon) reaches none of them, and none of them is
// seen from it.
inline constexpr glm::vec3 kOrigin{100.0f, 0.0f, 6000.0f};
// How much open ground there is, each way.
inline constexpr float kSize = 300.0f;
// How far past the open ground anybody may go, at the narrowest round it (SiteTerrain::PastRoam), and where the valleys
// out into the land (SitePlan::valleys) start from.
inline constexpr float kRoam = 60.0f;
// The site every machine builds until the host says otherwise.
inline constexpr uint16_t kDefaultSeed = 1;
} // namespace SiteSpec

// A mission site, planned from a seed: a few buildings standing on open ground, closed in by rock, with a
// place to land, the routes between them and things along the way to get behind.
//
// Only a plan, like each of its buildings (a FacilityLayout apiece): SiteMap builds it, and every machine
// plans the same site from the same seed, so only the seed is ever sent.
//
// The shape of it, by design:
// - more than one building, so a mission can send people across open ground and a creature can come from
//   outside as well as through the ducts;
// - each with more than one way in, so there is always another route;
// - closed in by rock rather than by anything invisible: the edge of the site is a thing you can see;
// - lit badly outside, by floodlights over the doors and the landing and a few along the way, some of
//   them not working.
struct SitePlan
{
    // What kind of place it is, which decides how much is built there and what lies about it -- a research facility (the
    // most: several buildings, pipes between them), a remote station (two, a radio mast, tanks), a survey site (a field
    // shelter in open, broken ground), a wreck (what is left standing, and a field of debris round it), a signal source (a
    // mast, and what is beside it). Carried in the seed's top three bits, so the one number sent plans the same place
    // everywhere.
    enum class SiteKind : uint8_t
    {
        Facility = 0,
        Station,
        Survey,
        Wreck,
        Signal
    };
    static uint16_t SeedFor(uint16_t seed, SiteKind kind);
    static SiteKind KindOf(uint32_t seed);
    // Which way a facility's or a signal's mission goes (MissionPlan::KindFor), on a draw of its own from the site's seed: a facility's
    // plant to be started rather than its data recovered, a signal brought back rather than shut down.
    static bool OtherWay(uint32_t seed);
    // Whether the site's mission is to get something running there: a station's life support, a facility's plant.
    static bool RunsSomething(uint32_t seed) { return KindOf(seed) == SiteKind::Station || (KindOf(seed) == SiteKind::Facility && OtherWay(seed)); }

    // What the place is for, one per site by what kind of place it is (a research facility may be any of the first five; a
    // station a habitat, a relay or an observatory; a survey a camp or an observatory; a signal a relay): it sets how its
    // buildings look from outside (FacilityLayout::Outside) -- and, to come, what is in them. None for a wreck.
    enum class FacilityType : uint8_t
    {
        None,
        ResearchLab,
        Mining,
        Refinery,
        CargoDepot,
        Habitat,
        CommsRelay,
        Observatory,
        SurveyCamp
    };
    static FacilityType TypeOf(uint32_t seed, SiteKind kind);
    static const char* TypeName(FacilityType type);

    enum class BlockKind : uint8_t
    {
        Rock,      // a boulder: cover
        Container, // a freight container: cover, and a landmark
        Pad,       // where the craft sets down
        PipeX,     // an overhead pipe, running along x
        PipeZ,     // and along z
        Support,   // what holds a pipe up: a post, a saddle across its top (turned by yaw: 0 under a pipe along x)
        Elbow,     // where a pipe turns: a ball as thick as the pipe and a little more
        Collar,    // a ring round a pipe where it meets a wall, or a joint along it: its length along x, turned by yaw
        Tank,      // a fuel tank, standing on end
        Mast,      // a radio mast: a tall lattice, its foot on the ground
        Debris,    // a piece of something broken: a plate of hull, half buried, tipped
        // What stands round the buildings by what the place is (SiteStructures), each its size across (x), high and deep (z),
        // turned by its yaw:
        Headframe,     // a mine's, over its shaft: a lattice tower, its wheels at its top, its winder house behind it (-z)
        SpoilHeap,     // what came up the shaft: a heap of broken rock
        PipeRack,      // a rack of pipes on bents, two levels, running along x
        FlareStack,    // a refinery's stack, its flame at its top
        Bund,          // a low concrete wall round a tank farm
        Gantry,        // a crane on legs over the containers: its span along x, its legs at either end
        SolarArray,    // rows of panels on posts, running along x, tilted to the sky
        Dish,          // a dish antenna on its pedestal, turned up towards the sky along its yaw
        Fence,         // a fence round something, a gate in its -z side
        WeatherStation // a mast of instruments: a wind vane and cups, a box, a panel
    };

    struct Block
    {
        BlockKind kind = BlockKind::Rock;
        glm::vec3 centre{0.0f};
        glm::vec3 size{1.0f};
        float yaw = 0.0f;
        float tip = 0.0f; // tipped over about its own x (debris), radians
    };

    enum class LampKind : uint8_t
    {
        Pole,  // on a pole, over the ground
        Flood, // over a door, on the wall
        Beacon, // a short post at the pad's edge, a red light pulsing slowly
        Mast    // a tall one, its light at its top (the way in, marked by a beacon)
    };

    // How the way in from where the shuttle sets down to each building's main door is marked -- one way to a site, from its seed:
    // its doors lit and their names over them lit too; signposts along the way, each with the name of where it goes; a path worn
    // in the ground; or a beacon on a mast by the main building's door, seen from anywhere.
    enum class WayIn : uint8_t
    {
        LitEntrance,
        Signposts,
        Path,
        Beacon
    };
    struct Signpost
    {
        glm::vec3 foot{0.0f};
        float yaw = 0.0f; // its board's front its -z turned so: towards whoever comes from the landing
        std::string text;
    };

    struct Lamp
    {
        LampKind kind = LampKind::Pole;
        glm::vec3 position{0.0f};
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
        float range = 16.0f;
        FacilityLayout::LampMood mood = FacilityLayout::LampMood::Steady;
    };

    // What it is like outside: the light there is (a low moon, or none), and how far you can see.
    struct Sky
    {
        glm::vec3 sunDirection{-0.3f, -0.6f, -0.4f};
        glm::vec3 sunColor{0.55f, 0.62f, 0.8f};
        float sunIntensity = 0.12f;
        glm::vec3 ambientSky{0.02f, 0.025f, 0.035f};
        glm::vec3 ambientGround{0.01f, 0.01f, 0.012f};
        glm::vec3 fogColor{0.02f, 0.025f, 0.03f};
        float fogStart = 6.0f;
        float fogEnd = 60.0f;
    };

    uint32_t seed = 0;
    SiteKind kind = SiteKind::Facility;
    FacilityType type = FacilityType::None;
    glm::vec3 origin = SiteSpec::kOrigin;
    float size = SiteSpec::kSize;
    std::vector<FacilityLayout> buildings;
    // Now and then two buildings joined under the ground (you, 2026-10-26: sometimes, not often): a passage a floor under the
    // ground between doorways in their walls (FacilityLayout::tunnels), through the cells of the site's three-metre grid from
    // its origin, in order from the first building's doorway to the second's.
    struct Tunnel
    {
        int from = -1;
        int to = -1;
        float floor = 0.0f; // the height of its floor: theirs, a floor under the ground
        std::vector<glm::ivec2> cells;
    };
    std::vector<Tunnel> tunnels;
    // A cave (you, 2026-10-20: reached from workings), broken into from a mine's workings (FacilityLayout::workings): an adit out
    // through the building's outside wall from its doorway there (FacilityLayout::caves), then passages and chambers cut through
    // the rock under the ground, winding, branching, opening out. Where they run, by the site's seed (so the same everywhere);
    // drawn and felt by SiteMap.
    struct Cave
    {
        int building = -1;
        glm::vec3 mouth{0.0f}; // the middle of the doorway out of the building, at its floor, on its outside face
        glm::vec3 out{0.0f};   // which way the adit runs from it, flat
        float adit = 3.0f;     // how long the adit is, from the mouth to where the cave opens
        struct Passage
        {
            glm::vec3 a{0.0f};
            glm::vec3 b{0.0f};
            float radius = 2.0f;
        };
        std::vector<Passage> passages;
        std::vector<glm::vec4> chambers; // a chamber's middle, and how far it reaches across (it is lower than it is wide)
        // Another building's way into it: an adit out of its lowest floor (as the first is out of the mine's workings), and passages
        // of its own on from that into the cave (among `passages`).
        struct Adit
        {
            int building = -1;
            glm::vec3 mouth{0.0f};
            glm::vec3 out{0.0f};
            float length = 3.0f;
        };
        std::vector<Adit> joins;
        // An adit inside: from its middle to its walls, and from its floor to its roof.
        static constexpr float kAditHalf = 1.1f;
        static constexpr float kAditHigh = 2.6f;
        static constexpr float kAditSpring = 1.46f; // how high its walls go up straight before its roof arches over
        // How an adit is kept up, each by the cave's seed and its building's.
        enum class Lining
        {
            Timber,
            Steel,
            Concrete,
            None, // broken through and left
        };
        Lining LiningOf(const Adit& drift) const;
        glm::vec3 min{0.0f};
        glm::vec3 max{0.0f};
        uint32_t seed = 0;
        // Its lowest floor; and, where it is flooded (you: a cave to be swum through), the level the water stands at in it -- under
        // the adit's floor always, so the way back is dry (none: far under it).
        float bottom = 0.0f;
        float water = -1.0e9f;
        // How far a point is from the open space of it: less than nought inside, the rock past its surface more.
        float Distance(const glm::vec3& at) const;
        // Its floor under a point inside it (where the open space meets the rock under it, as the cave's surface is made from it),
        // to stand something on; `at`'s own height where there is none within a few metres.
        float FloorUnder(const glm::vec3& at) const;
        // Each of its adits, the first and every other building's, as one.
        Adit First() const { return {building, mouth, out, adit}; }
        // Its way up to the open, where it has one (you, 2026-11-29: caves should connect to the surface): the passages (indices into
        // `passages`) climbing from it on up past the ground, at a slope anybody can walk -- where they come out, a cave's mouth in the
        // open (SiteTerrain leaves the ground out over it, SiteMap makes the rock round it). Empty for none.
        std::vector<int> opening;
    };
    std::vector<Cave> caves;
    std::vector<Block> blocks;
    std::vector<Lamp> lamps;
    WayIn wayIn = WayIn::LitEntrance;
    std::vector<Signpost> signposts;
    // The worn paths, each from the landing to a door, as points along it over the ground.
    std::vector<std::vector<glm::vec2>> paths;
    // The middle of the landing pad, half a metre over it, and which way the shuttle standing there faces: its ramp
    // towards the middle of the site.
    glm::vec3 landing{0.0f};
    float landingYaw = 0.0f;
    // Where the shuttle stands: the middle of the pad, on its surface.
    glm::vec3 ShuttleBase() const { return landing - glm::vec3(0.0f, 0.5f, 0.0f); }
    // What the pad is there -- its outline, what is built on to it and stands on it (SitePads), in its own terms -- and a place in those
    // terms on the ground.
    SitePads::Layout pad;
    glm::vec2 PadWay() const { return {std::sin(landingYaw), -std::cos(landingYaw)}; } // the way the ramp comes down
    glm::vec2 OnPad(const glm::vec2& at) const;                                        // a place on the ground, in the pad's terms
    glm::vec2 OffPad(const glm::vec2& at) const;                                       // and back

    // A place on the ground and which way something standing there faces, turned as a look is: (sin, 0, -cos).
    struct Spot
    {
        glm::vec3 position{0.0f};
        float yaw = 0.0f;
    };
    // Off the foot of the shuttle's ramp, facing into the site: where somebody put on the site with nothing to bring them
    // stands. Kept clear.
    Spot rampFoot;
    Sky sky;
    // The valleys out into the land from the site's open ground (SiteTerrain shapes the ground to them): each a line from the
    // side of the open ground out (a few bends), how wide it is either side of that, and the bowl at its end (its middle,
    // how far round). Two or three, spread round the site.
    struct Valley
    {
        std::vector<glm::vec2> line;
        float halfWidth = 20.0f;
        glm::vec2 end{0.0f};
        float bowl = 26.0f;
    };
    std::vector<Valley> valleys;
    // A windsock by the pad, where it stands (on the ground there; nought: none): swung and filled by the wind (SiteMap).
    glm::vec3 windsock{0.0f};
    // Ground kept low, whatever the land round it does (world x0, z0, x1, z1): the way a ship comes in at an outpost.
    std::vector<glm::vec4> keepLow;
    // Ground levelled at the plan's height (world x0, z0, x1, z1), the land blending into it round about: what an outpost has
    // poured.
    std::vector<glm::vec4> levelled;
    // A covered way between two buildings on a cold world (you, 2026-11-09: tunnels between the facilities above ground, insulated
    // tubes): from just outside one's door out straight from its wall, turning a corner or two, and on straight into the other's door
    // -- each run along x or z, all at the first's floor: its points, door to door. Which building and way out each end is at.
    struct Tube
    {
        std::vector<glm::vec3> points;
        int buildingA = -1;
        int exitA = -1;
        int buildingB = -1;
        int exitB = -1;
    };
    std::vector<Tube> tubes;
    // What stands out on the land round an outpost, each where the ground is there (SiteMap): its parts about its foot (up from
    // the ground), solid and only to be seen, stood on the lowest of the ground within `reach` of its foot (world x, z).
    struct Outlying
    {
        glm::vec2 at{0.0f};
        float reach = 0.5f;
        std::vector<ModelPart> solid;
        std::vector<ModelPart> dressing;
    };
    std::vector<Outlying> outlying;
    // Roads out across the land (an outpost's road in): along these points (world x, z), so wide -- the ground graded along
    // them, worn to gravel, nothing growing on them (SiteTerrain).
    struct Road
    {
        std::vector<glm::vec2> line;
        float width = 8.0f;
    };
    std::vector<Road> roads;
    // No cliffs or ravines round where anybody may go, only the soft limit, the land running on (an outpost).
    bool openEdge = false;

    // `submerged`: on the sea's floor (a water world's site): its buildings sealed, each come into by a moon pool from the sea under it
    // (FacilityLayout::moonPool) and lit outside by lamps on their walls; nothing standing about that would not be there under the sea
    // (no lamp posts, signposts or paths, masts, panels, dishes, fences, stacks, cranes); no basements, bunkers, caves, passages or
    // ruins.
    bool submerged = false;
    static SitePlan Generate(uint32_t seed, bool submerged = false);
    // What Generate does to a plan on the sea's floor once it is made: what stood about cleared, the buildings lit from their walls.
    static void Submerge(SitePlan& plan);
    // On the sea's floor, how high every building stands on its legs over it (room to swim in under it, up into its moon pool); and
    // how many storeys fit under the sea there, `depth` metres deep, with a couple of metres of water over the roof.
    static constexpr float kSeabedLift = 2.4f;
    static int StoreysUnder(float depth);

    // The ground a building stands on, in the world, grown by `margin` metres all round.
    static void Footprint(const FacilityLayout& building, float margin, glm::vec2& min, glm::vec2& max);
    // The same, of what of it stands above the ground only (a buried bunker's floors, the ground lying over them, left out). False
    // where nothing of it does.
    static bool StandingFootprint(const FacilityLayout& building, float margin, glm::vec2& min, glm::vec2& max);
    // Whether a point on the ground is on or within `margin` of what of a building stands above the ground, cell by cell, or of
    // what is poured: where nothing grows or lies about. (Over a buried part the land runs on, grown over as anywhere.)
    bool OnBuilding(glm::vec2 xz, float margin) const;
    // Whether a point on the ground is under a building or on what is poured (levelled), or within `margin` of one.
    bool InBuilding(glm::vec2 xz, float margin) const;
    // Whether a point is inside one: within its outer wall and under its roof -- or, with a `margin`, that close to being.
    bool Indoors(const glm::vec3& at, float margin = 0.0f) const;
};

} // namespace pred
