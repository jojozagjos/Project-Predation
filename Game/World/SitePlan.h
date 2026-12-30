#pragma once

#include "Engine/Assets/ModelAsset.h"
#include "Game/World/FacilityLayout.h"
#include "Game/World/SiteCavern.h"
#include "Game/World/SitePads.h"
#include "Game/World/Station.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pred
{
struct AdriftPlan;

namespace SiteSpec
{
// The corner of the site's open ground
inline constexpr glm::vec3 kOrigin{100.0f, 0.0f, 6000.0f};
// How much open ground there is, each way
inline constexpr float kSize = 300.0f;
// How far past the open ground anybody may go, at the narrowest round it (SiteTerrain::PastRoam)
inline constexpr float kRoam = 60.0f;
// The site every machine builds until the host says otherwise
inline constexpr uint16_t kDefaultSeed = 1;
} // namespace SiteSpec

// A mission site, planned from a seed
struct SitePlan
{
    // What kind of place it is, which decides how much is built there and what lies about it
    enum class SiteKind : uint8_t
    {
        Facility = 0,
        Station,
        Survey,
        Wreck,
        Signal,
        Hulk,      // a space station nobody keeps
        Drifter,   // a small ship adrift
        Freighter  // a big one
    };
    // Whether it hangs in space, with no ground under it
    static bool InSpace(SiteKind kind) { return kind >= SiteKind::Hulk; }
    bool InSpace() const { return InSpace(kind); }
    static uint16_t SeedFor(uint16_t seed, SiteKind kind);
    static SiteKind KindOf(uint32_t seed);
    // Which way a facility's or a signal's mission goes (MissionPlan::KindFor)
    static bool OtherWay(uint32_t seed);
    // Whether the site's mission is to get something running there
    static bool RunsSomething(uint32_t seed)
    {
        const SiteKind kind = KindOf(seed);
        return kind == SiteKind::Station || (kind == SiteKind::Facility && OtherWay(seed)) || (InSpace(kind) && Dead(seed));
    }
    // A place in space with nothing running: no light, no air and no weight till its power is back
    static bool Dead(uint32_t seed);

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
    // Whether all of it is under the ground, only its ways in showing
    static bool Underground(uint32_t seed);
    // Whether it stands on the floor of one huge cave (SiteCavern)
    static bool Caverned(uint32_t seed);

    enum class BlockKind : uint8_t
    {
        Rock,      // a boulder: cover
        Container, // a freight container
        Pad,       // where the craft sets down
        PipeX,     // an overhead pipe, running along x
        PipeZ,     // and along z
        Support,   // what holds a pipe up
        Elbow,     // where a pipe turns
        Collar,
        Tank,      // a fuel tank, standing on end
        Mast,      // a radio mast
        Debris,    // a piece of something broken
        // What stands round the buildings by what the place is (SiteStructures)
        Headframe,     // a mine's, over its shaft
        SpoilHeap,     // what came up the shaft
        PipeRack,
        FlareStack,    // a refinery's stack, its flame at its top
        Bund,          // a low concrete wall round a tank farm
        Gantry,        // a crane on legs over the containers
        SolarArray,
        Dish,
        Fence,
        WeatherStation // a mast of instruments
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
        Beacon,
        Mast    // a tall one, its light at its top
    };

    // How the way in from where the shuttle sets down to each building's main door is marked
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
        float yaw = 0.0f;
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

    // What it is like outside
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
    // Now and then two buildings joined under the ground
    struct Tunnel
    {
        int from = -1;
        int to = -1;
        float floor = 0.0f; // the height of its floor
        std::vector<glm::ivec2> cells;
    };
    std::vector<Tunnel> tunnels;
    // A cave, come into from under a building (FacilityLayout::caves)
    struct Cave
    {
        int building = -1;
        glm::vec3 mouth{0.0f}; // the middle of the doorway out of the building
        glm::vec3 out{0.0f};   // which way the adit runs from it, flat
        float adit = 3.0f;
        struct Passage
        {
            glm::vec3 a{0.0f};
            glm::vec3 b{0.0f};
            float radius = 2.0f;
        };
        std::vector<Passage> passages;
        std::vector<glm::vec4> chambers;
        // Another building's way into it
        struct Adit
        {
            int building = -1;
            glm::vec3 mouth{0.0f};
            glm::vec3 out{0.0f};
            float length = 3.0f;
        };
        std::vector<Adit> joins;
        // An adit inside
        static constexpr float kAditHalf = 1.1f;
        static constexpr float kAditHigh = 2.6f;
        static constexpr float kAditSpring = 1.46f;
        // How an adit is kept up, each by the cave's seed and its building's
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
        // Its lowest floor
        float bottom = 0.0f;
        float water = -1.0e9f;
        // How far a point is from the open space of it
        float Distance(const glm::vec3& at) const;
        // Its floor under a point inside it, to stand something on
        float FloorUnder(const glm::vec3& at) const;
        // Each of its adits, the first and every other building's, as one
        Adit First() const { return {building, mouth, out, adit}; }
        // How many of its passages, from the first on, were dug: propped, railed and lit (CaveWorks)
        int worked = 0;
        // Its way up to the open, where it has one
        std::vector<int> opening;
        // Where its roof has fallen in, open to the sky: the middle of the hole, the top of what fell, and how wide (0: nowhere)
        glm::vec4 sink{0.0f};
        // The heap under it, at a place (world y)
        float HeapAt(float x, float z) const;
        static constexpr float kSinkDrop = 4.3f; // down from the ground on to the heap
    };
    std::vector<Cave> caves;
    std::vector<Block> blocks;
    std::vector<Lamp> lamps;
    WayIn wayIn = WayIn::LitEntrance;
    std::vector<Signpost> signposts;
    // The worn paths, each from the landing to a door, as points along it over the ground
    std::vector<std::vector<glm::vec2>> paths;
    // The middle of the landing pad, half a metre over it, and which way the shuttle standing there faces
    glm::vec3 landing{0.0f};
    float landingYaw = 0.0f;
    // Where the shuttle stands
    glm::vec3 ShuttleBase() const { return landing - glm::vec3(0.0f, 0.5f, 0.0f); }
    // What the pad is there
    SitePads::Layout pad;
    glm::vec2 PadWay() const { return {std::sin(landingYaw), -std::cos(landingYaw)}; } // the way the ramp comes down
    glm::vec2 OnPad(const glm::vec2& at) const;                                        // a place on the ground, in the pad's terms
    glm::vec2 OffPad(const glm::vec2& at) const;                                       // and back

    struct Spot
    {
        glm::vec3 position{0.0f};
        float yaw = 0.0f;
    };
    // Off the foot of the shuttle's ramp, facing into the site
    Spot rampFoot;
    Sky sky;
    // The valleys out into the land from the site's open ground
    struct Valley
    {
        std::vector<glm::vec2> line;
        float halfWidth = 20.0f;
        glm::vec2 end{0.0f};
        float bowl = 26.0f;
        glm::vec2 way{0.0f};  // where a road out along it stops: its end, or the front of what is built there
        bool built = false;   // a yard at its end
    };
    std::vector<Valley> valleys;
    // Nothing built at the valleys' ends (an island's are under the sea)
    void ClearValleys();
    // A windsock by the pad, where it stands
    glm::vec3 windsock{0.0f};
    std::vector<glm::vec4> keepLow;
    // Ground levelled at the plan's height, the land blending into it round about
    std::vector<glm::vec4> levelled;
    // A covered way between two buildings: a closed tube on a cold world or the sea's floor, else a roof on posts
    struct Tube
    {
        std::vector<glm::vec3> points;
        int buildingA = -1;
        int exitA = -1;
        int buildingB = -1;
        int exitB = -1;
        bool open = false;
    };
    std::vector<Tube> tubes;
    // What stands out on the land round an outpost, each where the ground is there (SiteMap)
    struct Outlying
    {
        glm::vec2 at{0.0f};
        float reach = 0.5f;
        std::vector<ModelPart> solid;
        std::vector<ModelPart> dressing;
    };
    std::vector<Outlying> outlying;
    // A yard off by itself, the like of an outpost's (OutpostAreas): its front's middle, turned so many degrees about up
    struct Yard
    {
        int kind = 0;
        glm::vec2 at{0.0f};
        float yaw = 0.0f;
        uint32_t seed = 0;
        bool valley = false; // at a valley's end, with something left there to find
    };
    std::vector<Yard> yards;
    // Fences across the land, a post at each point of the line
    struct Fence
    {
        std::vector<glm::vec2> line;
        std::string kind = "fence_tall_";
    };
    std::vector<Fence> fences;
    // The lowest ground under one of those, where its foot is
    template <typename Height> static float Foot(const Height& height, const glm::vec2& at, float reach)
    {
        float low = height(at.x, at.y);
        for (int k = 0; k < 16; ++k)
        {
            // Its edges and corners, then halfway
            const float a = 0.7853982f * static_cast<float>(k);
            const float out = reach * (k % 2 == 1 ? 1.4142f : 1.0f) * (k < 8 ? 1.0f : 0.5f);
            low = std::min(low, height(at.x + std::cos(a) * out, at.y + std::sin(a) * out));
        }
        return low;
    }
    // Roads out across the land (an outpost's road in, a site's: SiteRoad)
    struct Road
    {
        std::vector<glm::vec2> line;
        float width = 8.0f;
        float made = 0.9f; // how much of the ground is laid gravel
        bool rutted = false; // worn in two by what drives along it
    };
    std::vector<Road> roads;
    // No cliffs or ravines round where anybody may go, only the soft limit
    bool openEdge = false;

    // The cave it stands in, where it does
    SiteCavern cavern;
    // A place in space, as it is seen from outside: its own frame's middle in the world, and which of its pieces stand round the rooms
    struct Hull
    {
        std::shared_ptr<const StationPlan> station;
        glm::vec3 at{0.0f};
        std::vector<int> round;
        // The hall the shuttle sets down in, in the world: its deck's corners, and its height over it
        glm::vec3 dockLow{0.0f};
        glm::vec3 dockHigh{0.0f};
        // Where nothing has any weight, in the world: the low and high corners of a dead station's insides, or of all round a ship
        std::vector<std::pair<glm::vec3, glm::vec3>> adrift;
        // Rooms in those that have kept it, and those it comes back to with the power
        std::vector<std::pair<glm::vec3, glm::vec3>> held;
        std::vector<std::pair<glm::vec3, glm::vec3>> restored;
        bool Adrift(const glm::vec3& point, bool back = false, bool cabin = true) const;
        // A ship left drifting, or one come down on the land, her frame's middle at `at` and turned so (ShipAdrift)
        std::shared_ptr<const AdriftPlan> ship;
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 World(const glm::vec3& local) const { return at + turn * local; }
        glm::vec3 Local(const glm::vec3& world) const { return glm::conjugate(turn) * (world - at); }
        float Facing(float yaw) const;
        // What takes a thing facing that way from upright to standing on her decks
        glm::quat Lean(float yaw) const;
        // Whether a point on the ground is under a ship or within `margin` of her
        bool Over(const glm::vec2& xz, float margin) const;
    };
    Hull hull;
    bool ShipDown() const { return hull.ship != nullptr && !InSpace(); }
    // Part of a station come down: a building inside, `hull.station` only what is left round it, its dock's hub first
    bool StationDown() const { return hull.station != nullptr && !InSpace(); }
    // What a ship coming down tore out of the ground behind her
    struct Furrow
    {
        glm::vec2 from{0.0f};
        glm::vec2 to{0.0f};
        float half = 0.0f;
        bool There() const { return half > 0.0f; }
    };
    Furrow furrow;
    // What came off a station whole and lies about it: the first of its debris
    struct FallenPiece
    {
        const char* model;
        glm::vec3 size;
        float broken = 0.0f; // snapped off this far along its own z, 0 if it is whole
    };
    static constexpr FallenPiece kFallenOff[5] = {{"st_hab_low", {14.2f, 4.0f, 11.0f}, 1.4f},
                                                  {"st_spine_a", {8.2f, 3.5f, 8.0f}, 1.9f},
                                                  {"st_tanks", {7.0f, 3.0f, 12.0f}},
                                                  {"st_truss", {6.0f, 3.0f, 12.0f}},
                                                  {"st_radiator", {8.6f, 1.0f, 16.0f}}};
    // Ground burnt where it came down: how far across, how black, and whether it still smokes
    struct Burn
    {
        glm::vec2 at{0.0f};
        float radius = 4.0f;
        float black = 0.8f;
        bool smokes = false;
    };
    std::vector<Burn> burns;
    // `submerged`
    bool submerged = false;
    static SitePlan Generate(uint32_t seed, bool submerged = false);
    // One in space
    static SitePlan GenerateHull(uint32_t seed);
    // What Generate does to a plan on the sea's floor once it is made
    static void Submerge(SitePlan& plan);
    // On the sea's floor, how high every building stands on its legs over it
    static constexpr float kSeabedLift = 2.4f;
    static int StoreysUnder(float depth);

    // The ground a building stands on, in the world, grown by `margin` metres all round
    static void Footprint(const FacilityLayout& building, float margin, glm::vec2& min, glm::vec2& max);
    // The same, of what of it stands above the ground only
    static bool StandingFootprint(const FacilityLayout& building, float margin, glm::vec2& min, glm::vec2& max);
    // Whether a point on the ground is on or within `margin` of what of a building stands above the ground
    bool OnBuilding(glm::vec2 xz, float margin, bool buried = false) const;
    // Whether a point on the ground is under a building or on what is poured (levelled)
    bool InBuilding(glm::vec2 xz, float margin) const;
    // Whether a point is inside one
    bool Indoors(const glm::vec3& at, float margin = 0.0f) const;
    // The ground plan of the building it is in or over
    bool BoxRound(const glm::vec3& at, glm::vec2& low, glm::vec2& high) const;
    // The highest roof within `margin` of a place, going by the shape of the building and not the box round it; far below everything with none
    float RoofOver(const glm::vec2& at, float margin = 0.0f, bool fallen = true) const;
};

} // namespace pred
